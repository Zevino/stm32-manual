---
title: 电源管理与低功耗
outline: deep
---

# 电源管理与低功耗

## 学习目标

读完本章，你应该能够：

- 理解 STM32 的电源域（VDD/VDDA/VBAT）及各自主送什么；- 区分 Sleep / Stop / Standby 三种低功耗模式（重点：`SLEEPDEEP` + `PDDS` 两位组合），谁保持内容、如何唤醒；
- 说出 F103/F407/H743 各模式典型电流差异；
- 配置一次"按键唤醒 STOP 模式"，并知道睡前必须做的四件事；
- 写一个完整的"采集-睡眠"周期循环，理解占空比与平均电流的关系；
- 用万用表/电流分析仪正确测量低功耗电流，知道为什么"典型值"不可信。

> 本章偏"原理与机制"；产品化的功耗工程实践（逐项电流分解、动态调频）见 [低功耗产品实战](/practice/low-power)。

---

## 一、STM32 的电源域

| 电源 | 作用 |
|------|------|
| **VDD** | 主电源（1.8~3.6 V），供 IO 与内部逻辑 |
| **VDDA** | 模拟电源，供 ADC/DAC/复位电路/内部 PLL，必须**单独接干净电源** |
| **VBAT** | 备份域电源，供 RTC + 备份寄存器，常接纽扣电池（CR2032） |
| **VSS/VSSA** | 地 |
| **VREF** | 参考电压（F4/H7 某些型号可外部接） |

::: warning VDDA 要干净
VDDA 必须接**低噪声电源**并靠近引脚放去耦电容（典型 100nF+1μF）。VDDA 脏会直接导致 ADC 读数跳动、内部参考不稳定。详见 [ADC](/peripherals/adc)。
:::

---

## 二、三种低功耗模式对比

F103 有 **Sleep / Stop / Standby** 三种低功耗模式，逐级省电、逐级减少"保持的内容"。

| 特性 | Sleep（睡眠） | Stop（停止） | Standby（待机） |
|------|--------------|-------------|----------------|
| CPU 时钟 | 关闭 | 关闭 | 关闭 |
| 外设时钟（APB/AHB） | 保留 | 关闭（各域可配） | 关闭 |
| SRAM 内容 | 保持 | 保持 | **丢失**（除备份区） |
| 寄存器内容 | 保持 | 保持 | 复位 |
| 唤醒时间 | 快（~μs） | 中（~μs） | 慢（上电复位流程） |
| 唤醒源 | 任何中断 | 外部中断/RTC/串口等 | RTC/外部复位/WKUP 引脚 |
| F103 典型电流 | ~mA 级 | ~几十 μA | ~2 μA |
| F407 典型电流 | ~mA | ~40 μA | ~2 μA |
| H743 典型电流 | ~mA | ~20 μA（STOP2） | ~2 μA |

### 2.1 Sleep 模式

- CPU 停止，**外设全活**（时钟仍在跑）；
- 用 `__WFI()`（等待中断）或 `__WFE()`（等待事件）进入；
- 任何中断都能唤醒。

```c
__WFI();   // 睡到下一个中断唤醒
```

### 2.2 Stop 模式

- CPU 与外设时钟都停，**SRAM/寄存器保持**；
- 用 `PWR->CR` 的 PDDS/LPDS 进入，需先配置唤醒源；
- 唤醒后要**重新配置系统时钟**（PLL 会关）。

### 2.3 Standby 模式

- 最省电，但 SRAM 与寄存器**全部丢失**，只能从复位/备份流程醒来；
- 唤醒后程序**从头（复位向量）执行**，可通过复位标志判断"从 standby 醒来"；
- 适合"需要长期待机 + 数据不保存在 SRAM"的场景。

---

## 三、进入与唤醒的低功耗例程

### 3.1 按键唤醒 Stop 模式（寄存器版）

```c
#include "stm32f103xb.h"

/* PA0 外部中断唤醒 + 进入 Stop */
void Enter_Stop_And_Wakeup(void)
{
    /* 1. 配置 PA0 外部中断下降沿唤醒（见 EXTI 章节）*/
    RCC->APB2ENR |= RCC_APB2ENR_AFIOEN | RCC_APB2ENR_IOPAEN;
    GPIOA->CRL  &= ~(0x0FU << 0);
    GPIOA->CRL  |=  (0x08U << 0);           /* PA0 上拉输入 */
    GPIOA->BSRR  =  (1U << 0);              /* 选择上拉 */
    AFIO->EXTICR[0] &= ~(0x0FU << 0);       /* EXTI0 映射 PA0 */
    EXTI->FTSR  |= (1U << 0);               /* 下降沿触发 */
    EXTI->IMR   |= (1U << 0);               /* 使能 EXTI 中断线（wakeup 也需这条）*/
    NVIC_EnableIRQ(EXTI0_IRQn);             /* 使能 NVIC 中断（用于唤醒后进 ISR）*/

    RCC->APB1ENR |= RCC_APB1ENR_PWREN;

    /* 2. 睡觉前清掉挂起，否则 WFI 立即返回 */
    EXTI->PR = (1U << 0);
    NVIC->ICPR[0] = 0xFFFFFFFFU;

    /* 3. 进入 Stop：PDDS=0（非 Standby）+ SLEEPDEEP=1（深睡眠）
       ● 不需要置 LPDS，它只是"低功耗调压器"选项，影响漏电与唤醒时间 */
    PWR->CR &= ~PWR_CR_PDDS;
    SCB->SCR &= ~SCB_SCR_SLEEPONEXIT;       /* 唤醒后继续执行，不是直接再睡 */
    SCB->SCR |=  SCB_SCR_SLEEPDEEP;
    __DSB();
    __WFI();                                /* 睡到 EXTI0 唤醒 */

    /* 4. 唤醒后重新配置系统时钟（PLL 已关）*/
    SystemClock_Init_72MHz();               /* 见时钟章节 */
}

void EXTI0_IRQHandler(void)
{
    if (EXTI->PR & (1U << 0)) {
        EXTI->PR = (1U << 0);               /* 写 1 清挂起位 */
    }
}
```

::: warning 三种模式靠两个位区分（别记反）
```
SCB->SCR.SLEEPDEEP   PWR->CR.PDDS   模式
        0                  x         Sleep（只停 CPU）
        1                  0         Stop（SRAM 保持）
        1                  1         Standby（SRAM 丢）
```
`SLEEPDEEP=0` 且 `PDDS=1` 没意义（PDDS 只在 deep sleep 时有效）。另一个常被忽略的是 `SLEEPONEXIT`：置 1 则从 ISR 返回后**直接再睡**（适合主循环什么都不做、全靠中断驱动的程序），置 0 则继续执行 WFI 后面那句。
:::

### 3.0 睡前必须处理的四件事（漏一件就睡不好）

```
1. 清掉所有已挂起的中断（NVIC->ICPR、外设 SR）        → 否则 WFI 立即返回
2. 停 SysTick（HAL_SuspendTick）                       → Sleep 下 SysTick 会持续唤醒
3. 关不用的外设时钟（RCC->xxxENR &= ~...）              → 减少漏电
4. 未用引脚设为模拟输入或确定电平                        → 引脚浮空最耗电
```

| 唤醒源 | 需要什么配置 |
|--------|-------------|
| EXTI 引脚 | AFIO 映射 + EXTI 边沿 + IMR + NVIC（NVIC 使能不必要也能唤醒，但进 ISR 需要） |
| RTC 闹钟 | RTC 闹钟 + EXTI line 17 + NVIC |
| USART 起始位 | USART CR1 使能 + NVIC（Stop 下 APB1 时钟会停，某些型号需 WKUP 引脚配合） |
| WKUP 引脚（PA0） | 仅 Standby 下有效 |

::: tip 慢时钟唤醒：LSE + RTC
Stop 模式下 HSI/HSE/PLL 全停，但 **LSE 和 LSI 可以继续运行**给 RTC 供时钟。所以"每 30 秒醒来一次"的 Stop 工程必须用 LSE/LSI 作为 RTC 时钟；若 RTC 用 HSE 分频，Stop 下就停了。
:::

### 3.2 HAL 版

```c
/* HAL：进入 STOP 模式 */
HAL_SuspendTick();                          /* 暂停 SysTick 时基（避免唤醒）*/
HAL_PWR_EnterSTOPMode(PWR_LOWPOWERREGULATOR_ON, PWR_STOPENTRY_WFI);
/* 唤醒后需要恢复时钟 */
HAL_PWR_EnableBkUpAccess();
SystemClock_Config();                       /* 重新配置系统时钟 */
HAL_ResumeTick();

/* 唤醒源在 CubeMX 里配为外部中断 */
```

---

## 四、RTC 定时唤醒

许多产品要"定时醒来采集数据再睡回去"。可用 **RTC 闹钟** 或 **RTC 定时器** 在 Stop 模式下唤醒：

```c
/* 简化：设置 RTC 闹钟 A 在指定时间唤醒（详见 RTC 章节）*/
/* CubeMX/HAL 里：*/
HAL_RTC_SetAlarm_IT(&hrtc, &sAlarm, RTC_ALARMSUBSECONDMASK_NONE);
/* RTC 闹钟事件通过 EXTI 唤醒，然后进 Stop */
HAL_PWR_EnterSTOPMode(PWR_LOWPOWERREGULATOR_ON, PWR_STOPENTRY_WFI);
```

唤醒后再进 Stop 前，记得**重新设置下一次闹钟**。

---

## 四、RTC 定时唤醒

许多产品要"定时醒来采集数据再睡回去"。可用 **RTC 闹钟** 或 **RTC 定时器** 在 Stop 模式下唤醒：

```c
/* 简化：设置 RTC 闹钟 A 在指定时间唤醒（详见 RTC 章节）*/
/* CubeMX/HAL 里：*/
HAL_RTC_SetAlarm_IT(&hrtc, &sAlarm, RTC_ALARMSUBSECONDMASK_NONE);
/* RTC 闹钟事件通过 EXTI 唤醒，然后进 Stop */
HAL_PWR_EnterSTOPMode(PWR_LOWPOWERREGULATOR_ON, PWR_STOPENTRY_WFI);
```

唤醒后再进 Stop 前，记得**重新设置下一次闹钟**。

### 4.1 一次完整的"采集-睡眠"循环（F103 寄存器版）

```c
int main(void)
{
    SystemClock_Init_72MHz();
    rtc_init(1700000000U);            /* LSE + RTC，见 RTC 章 */
    sensor_init();
    uart_init();

    while (1) {
        /* --- 醒来的这一段：短、快、低电流 --- */
        float v = sensor_read();
        log_line("V=%.3f", v);

        /* --- 睡前准备 --- */
        sensor_power_off();           /* 传感器断电 */
        uart_deinit();                /* 串口不用了就关时钟 */
        RCC->APB2ENR &= ~(RCC_APB2ENR_USART1EN | RCC_APB2ENR_ADC1EN);
        RCC->APB1ENR &= ~(RCC_APB1ENR_USART2EN);

        /* --- 设 30 秒后唤醒 --- */
        rtc_set_alarm_in(30);

        /* --- 睡 --- */
        enter_stop();                 /* 内含清挂起 + WFI */

        /* --- 醒：先恢复时钟，再恢复外设 --- */
        SystemClock_Init_72MHz();
        uart_init();
    }
}
```

::: danger 占空比决定一切
上面的循环里，"醒"的那段时间是**mA 级**，"睡"的是 **几十 µA 级**。如果 `sensor_read()` 要 200 ms，而间隔是 30 s，占空比 0.67%，平均电流 ≈ 12 mA × 0.0067 + 30 µA ≈ 110 µA —— 比"睡"的那部分大 3 倍多。**优化功夫应花在缩短醒来的时间上**，而不是只盯睡眠电流。
:::

---

## 五、系列差异：低功耗模式

### 5.1 F103 vs F407 vs H743

| 模式 | F103 | F407 | H743 |
|------|------|------|------|
| Sleep | ✅ | ✅ | ✅ |
| Stop | 1 种 | STOP + STOP2 | **STOP0 / STOP1 / STOP2** |
| Standby | ✅ | ✅ | ✅ |
| Shutdown | ❌ | ❌ | ❌ （L 系列才有） |
| 电压调节器 | 1 档 | LOW/HIGH 2 档 | scale0~3（D1 域） |
| VBAT 备份域 | ✅ | ✅ | ✅ |
| 动态调频 | 无 | 有（调节器 scale） | 强（D1/D2/D3 域） |
| 唤醒后需重配时钟 | ✅ 必须 | ✅ 必须 | ✅ 必须 |

### 5.2 F407 的 STOP / STOP2

```
STOP    ：更多外设时钟保持（SRAM 全保、部分外设可工作）
STOP2   ：关闭更多东西（部分 SRAM 断电、可用 SRAM 更少、更省电）
```

选择原则：**唤醒后要用的 SRAM 必须是被保留的那部分**。若把大缓冲区放在 STOP2 下会被断电的 SRAM 区，唤醒后数据全丢 —— 表现为"唤醒后程序没崩但数据是乱码"。用链接脚本把 STOP2 也要保留的数据放到"保留区"。

### 5.3 H743 的 STOP0/1/2 与电源域

```
D1 域（CPU、部分外设、AXI SRAM）
D2 域（部分外设、SRAM1/2/3）    ← 可独立断电
D3 域（RTC、备份域、LPUART/LPTIM） ← 常电，用于唤醒
```

```c
/* H7：进 STOP 前可选择关闭 D2 电源域（更省，但 SRAM1/2/3 内容丢失）*/
HAL_PWREx_DisableSRAM3Retention();       /* 不保留 SRAM3 内容，省电 */
HAL_PWREx_EnterSTOPMode(PWR_STOPENTRY_WFI, PWR_REGULATOR_VOLTAGE_SCALE2);
```

::: tip H7 低功耗比 F1 复杂在"要决定哪些部分保留"
H7 每关一个域都能省电，但唤醒后要重新初始化被断电的部分。工程上先列出"唤醒后还必须存在的状态"，其余全关中电，能关多少关多少。
:::

---

## 六、功耗测量方法

### 6.1 万用表串入法（最简单）

```
电池/电源 ──► 万用表 μA/mA 档 ──► STM32 VDD
```

- 把万用表串在电源与 VDD 之间，直接读电流；
- 缺点：量程切换麻烦（低功耗 μA 级要换挡），且 μA 档内阻大，可能压降导致欠压复位。

### 6.2 串电阻 + 示波器

在电源通路串一个 10Ω 精密电阻，用示波器量两端压差 ÷ 电阻 = 电流。可观察**动态电流波形**（哪些时刻耗电）。

### 6.3 专用电流分析仪

J-Link 的功耗分析、Nordic PPK2、以及专门的功耗分析仪，能精确测量 μA~mA 级，适合产品级优化。

::: tip 测量的三个前提
1. **断开调试器**（ST-Link 会注入电流，且可能供 3.3V）；
2. **断开板载稳压器的其它负载**（想测 MCU 就单独给 MCU 供，测整机就全都接上）；
3. **记录测量条件**：温度、电压、固件版本。没有条件的功耗数字没有意义。
:::

### 6.4 一个极易被忽略的漏电真相：芯片的 IO 漏电流 ±1 µA × N

F103 数据手册写"输入漏电流 ±1 µA（最大）"。**每个引脚各 ±1 µA，48 脚封装就有 40 多个 IO** → 理论上限可达 ±40 µA，这比 Stop 模式本身的电流还大。

```
所以你会遇到：
  按数据手册算 Stop 应该是 20 µA，
  实测却是 60 µA，
  → 不是芯片坏，而是引脚漏电流占了大部分。

对策：未用引脚配成模拟输入（关闭输入缓冲，漏电最小），
      已用引脚保证输入电平要么接近 VSS 要么接近 VDD（不要停在中间电平）。
```

::: warning 不要用"数据手册典型值"验收产品
典型值是在 25°C、VDD=3.3V、所有引脚理想接地或接电的条件下测的。实际板子做不到，必须用**整机实测 + 安全系数（1.5~2 倍）** 估算寿命。详细清单见 [低功耗产品实战](/practice/low-power)。
:::

### 6.5 高温下漏电翻倍

漏电随温度指数上升，常温 20 µA 的 Stop 电流在 85°C 可能变成 100~200 µA。电池产品若在高温环境工作（如车载、户外），**必须做高温测试**，否则寿命估算差好几倍。

---

## 七、备份域与 VBAT 的实战设计

```
VDD(3.3V) ──[二极管 1]──┬── VBAT 引脚
                         │
CR2032(+) ──[10k]──[二极管 2]──┘
                         │
CR2032(−) ───────────────┴── GND
```

| 要点 | 说明 |
|------|------|
| **倒灌防护** | VBAT 与 VDD 都要防倒灌（否则两电源互相充电）。通常用两个肖特基二极管 + VBAT 检测电路。 |
| **上电顺序** | 首次上电若 VBAT 是空的，可能读 `BDCR` 异常。初始化时检查 `PWR_CR.DBP` 再访问。 |
| **DBP 必须置 1** | 任何写 `RCC->BDCR`（LSE、RTCSEL、BDRST）或 BKP 都要先置 `PWR_CR.DBP`。 |
| **备份寄存器用途** | 存"是否已初始化 RTC"标志、重启计数、校准值等小数据（F103 有 10 个 16 位）。 |
| **离开电池前** | 备份域会被 BDRST 复位，或长时间无电即清空。 |

::: danger 备份域复位（BDRST）是一次性破坏
`RCC->BDCR.BDRST = 1` 会**清掉 RTC 与所有 BKP 寄存器**。很多教程在 RTC 初始化时无条件置 BDRST，结果每次上电都复位 RTC，时间永远丢掉。正确：**只在首次初始化且没有电池保留数据时**才清（用 BKP 标志判断）。

```c
/* 不要这样写 ❌：每次初始化都清 */
RCC->BDCR |= RCC_BDCR_BDRST;
RCC->BDCR &= ~RCC_BDCR_BDRST;

/* 正确 ✅：有标记时跳过 */
if (BKP->DR2 != 0xA55A) { RCC->BDCR |= BDRST; ...; BKP->DR2 = 0xA55A; }
```
:::

---

## 思考题

1. Stop 与 Standby 最大的区别是什么？数据保存在哪？
2. 从 Stop 唤醒后为什么要重新配置系统时钟？
3. F103 的三种低功耗模式，电流从大到小排序？
4. VDDA 为什么必须接干净电源并加去耦电容？
5. 什么时候该用 RTC 闹钟唤醒而不是外部中断唤醒？
6. 三种模式靠 `SLEEPDEEP` 和 `PDDS` 两个位区分，请分别写出 Sleep/Stop/Standby 的两个位值。
7. 为什么 Stop/Standby 下的 RTC 必须用 LSE 或 LSI 作为时钟？
8. 为什么"按数据手册典型值估算的 Stop 电流"经常比实测小很多？
9. 高低温如何影响 Stop 电流？对电池产品意味着什么？

<details>
<summary>参考答案（点击展开）</summary>

1. Stop 保持 SRAM 和寄存器内容，从原处继续运行；Standby 丢失 SRAM/寄存器，从复位流程重新开始。要保留的数据：Stop 放 SRAM，Standby 放备份寄存器。
2. 进入 Stop 后 HSI/HSE/PLL 停止，唤醒后系统时钟回到配置前的状态（通常 HSI），主频不再是 72 MHz。不重配会导致运行变慢、串口乱码、定时器频率全错。
3. Sleep（mA 级）> Stop（几十 µA）> Standby（~2 µA）。
4. VDDA 供模拟电路（ADC/DAC/参考/PLL 等），脏电压会直接造成 ADC 读数抖动、参考不稳定；去耦电容就近滤除高频噪声，不让数字开关噪声进模拟部分。
5. 需要"定时周期唤醒"（如每 10 分钟采集一次）用 RTC 闹钟最合适；"随时按键唤醒"用外部中断。
6. Sleep：SLEEPDEEP=0，PDDS 无关；Stop：SLEEPDEEP=1，PDDS=0；Standby：SLEEPDEEP=1，PDDS=1。
7. Stop/Standby 下 HSI/HSE/PLL 全部停止，只有 LSE（外部 32.768kHz 晶振）和 LSI（内部 RC）可以继续运行。RTC 若选用 HSE 分频作时钟，睡眠后就会停摆。
8. 因为典型值是在理想条件（25°C、所有引脚理想连接）下测的，实际板上有：引脚漏电流（每脚 ±1 µA 累计可达几十 µA）、外部电路漏电、稳压器静态电流、封装差异等。必须整机实测。
9. 漏电随温度指数上升。常温 20 µA 的 Stop 电流在 85~105°C 下可能变成 100~200 µA 甚至更多。电池产品若工作在高温环境，寿命估算要按高温下的电流算，而且必须做高低温实测验证。

</details>
