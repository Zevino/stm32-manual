---
title: 电源管理与低功耗
outline: deep
---

# 电源管理与低功耗

## 学习目标

读完本章，你应该能够：

- 理解 STM32 的电源域（VDD/VDDA/VBAT）及各自主送什么；
- 区分 Sleep / Stop / Standby 三种低功耗模式：谁在省电、谁保持内容、如何唤醒；
- 说出 F103/F407/H743 各模式典型电流差异；
- 配置一次"按键唤醒 STOP 模式"；
- 用万用表/电流分析仪正确测量低功耗电流。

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
    AFIO->EXTICR[0] &= ~(0x0FU << 0);       /* EXTI0 映射 PA0 */
    EXTI->FTSR  |= (1U << 0);               /* 下降沿触发 */
    EXTI->IMR   |= (1U << 0);               /* 使能 EXTI0 */
    NVIC_EnableIRQ(EXTI0_IRQn);             /* 使能 NVIC */

    /* 2. 关闭不必要外设时钟以省电（PWR 时钟需开启）*/
    RCC->APB1ENR |= RCC_APB1ENR_PWREN;

    /* 3. 进入 Stop 模式（PDDS=0, LPDS=0 → 常规 Stop）*/
    PWR->CR &= ~PWR_CR_PDDS;                /* 非 Standby */
    PWR->CR &= ~PWR_CR_LPDS;                /* 常规 Stop（非低功耗模式）*/
    /* 需先清 SLEEPDEEP 再执行 WFI */
    SCB->SCR &= ~SCB_SCR_SLEEPONEXIT;
    SCB->SCR |=  SCB_SCR_SLEEPDEEP;         /* 深睡眠 = Stop */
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

## 五、系列差异：低功耗模式

| 模式 | F103 | F407 | H743 |
|------|------|------|------|
| Sleep | ✅ | ✅ | ✅ |
| Stop | 1 种 | STOP + STOP2 | 多个（STOP0/1/2） |
| Standby | ✅ | ✅ | ✅ |
| 电压调节器 | 1 档 | LOW/HIGH 2 档 | scale0~3 |
| VBAT 备份域 | ✅ | ✅ | ✅ |
| 动态调频 | 无 | 有（调节器 scale） | 强（D1/D2/D3 域） |

- F407 的 **STOP2** 比 STOP 更省电（更多外设关）；
- H743 的 **D1/D2/D3 电源域** 可独立降频/关电，配合 DVFS 动态调压，详见 [低功耗产品实战](/practice/low-power)。

---

## 六、功耗测量方法

### 6.1 万用表串入法（最简单）

```
电池/电源 ──► 万用表 μA/mA 档 ──► STM32 VDD
```

- 把万用表串在电源与 VDD 之间，直接读电流；
- 缺点：量程切换麻烦（低功耗 μA 级要换挡）。

### 6.2 串电阻 + 示波器

在电源通路串一个 10Ω 精密电阻，用示波器量两端压差 ÷ 电阻 = 电流。可观察**动态电流波形**（哪些时刻耗电）。

### 6.3 专用电流分析仪

J-Link 的功耗分析、Nordic PPK2、以及专门的功耗分析仪，能精确测量 μA~mA 级，适合产品级优化。

---

## 思考题

1. Stop 与 Standby 最大的区别是什么？数据保存在哪？
2. 从 Stop 唤醒后为什么要重新配置系统时钟？
3. F103 的三种低功耗模式，电流从大到小排序？
4. VDDA 为什么必须接干净电源并加去耦电容？
5. 什么时候该用 RTC 闹钟唤醒而不是外部中断唤醒？

<details>
<summary>参考答案（点击展开）</summary>

1. Stop 保持 SRAM 和寄存器内容，从原处继续运行；Standby 丢失 SRAM/寄存器，从复位流程重新开始。数据要保存就放 SRAM（Stop）或备份域。
2. 因为进入 Stop 后 PLL/HSI 等可能被关，唤醒后系统可能只剩低速时钟或处于未配置状态，必须重新调用时钟配置（SystemClock_Config）恢复 72 MHz。
3. Sleep（mA 级）> Stop（几十 μA）> Standby（~2 μA）。
4. VDDA 供模拟电路（ADC/参考），脏电压会直接造成 ADC 读数抖动、参考不稳定；去耦电容滤除高频噪声。
5. 需要"定时周期唤醒"（如每 10 分钟采集一次）用 RTC 闹钟最合适；"随时按键唤醒"用外部中断。

</details>
