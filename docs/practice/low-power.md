---
title: 低功耗产品实战
outline: deep
---

# 低功耗产品实战

## 学习目标

读完本章，你应该能够：

- 列出低功耗产品设计的完整检查清单；
- 识别"MCU 在 μA 级但整机在 mA 级"的常见漏电流来源；
- 做一次 STOP 模式 + RTC 定时唤醒的完整工程；
- 正确测量功耗电流。

> 本章偏**产品工程实践**；低功耗模式的原理解释见 [电源管理与低功耗](/core/power)。

---

## 一、为什么"MCU 很低，整机却不低"

很多工程师把 MCU 切到 Stop（μA 级）却发现整机还是几 mA。**漏电流往往不在 MCU，而在外部电路**。

```
整机电流 = MCU + 外设/传感器 + 上拉电阻 + LED 指示 + 稳压器空载 + 引脚浮空
```

### 1.1 常见漏电流来源

| 来源 | 典型漏电流 | 处理 |
|------|-----------|------|
| GPIO 浮空输入 | 每脚几 μA | 设上下拉或输出 |
| 上拉/下拉电阻 | V/I | 大阻值或关断 |
| 传感器空载 | 1~100 μA | 电源可控 + 软件关断 |
| LED 电阻指示 | 1~10 mA | 只测 MCU 时排除 |
| 稳压器静态 | 几 μA~mA | 用超低静态 LDO |
| 去耦电阻漏 | 小 | 检查大阻值路径 |

> 排查经验：**先用"排除法"逐个断开外部电路**，看整机电流下降，定位大漏电流来源。

---

## 二、核心原则（详细清单见第七节）

1. **外部电路才是功耗大头**——先测整机电流，再优化 MCU；
2. **关闭不用的外设时钟**（APB1/APB2/AHB 使能位）；
3. **所有 GPIO 设为确定电平**，避免浮空漏电；
4. **用硬件开关**关断大电流外设（传感器/LED）的电源，而不是只拉使能脚；
5. 选择**合适的低功耗模式**（Sleep / Stop / Standby）—— mA 与 µA 的分水岭；
6. 用 **RTC / LPTIM** 定时唤醒，而非一直醒着；
7. 用**正确的电流档和测量方法**验证，不要相信估算。

---

## 三、各模式的真实电流数量级（规划电池寿命要用）

| 模式 | 典型电流（F103 @25°C，VDD=3.3V） | 保持内容 | 唤醒方式 | 唤醒后主频 |
|------|-----------------------------------|---------|---------|-----------|
| Run（72 MHz，全外设关） | 6~30 mA | 全部 | 任意 | 保持 |
| Run（HSI 16 MHz 降频跑） | 3~8 mA | 全部 | 任意 | 低速 |
| **Sleep** | 2~5 mA | 全部（时钟部分停） | 任意中断 | 立即恢复 |
| **Stop** | **10~40 µA** | SRAM + 备份寄存器 | EXTI / RTC / PDR | **需重新配时钟** |
| **Standby** | **1~5 µA**（VBAT 供电的 RTC 另计） | **只有备份寄存器 + RTC** | WKUP 引脚 / RTC | 相当于复位重启 |
| Shutdown（L 系列） | <1 µA | RTC 等 | 特定引脚 | 复位 |

::: tip 电池寿命粗算（先算再设计）
```
电池 200 mAh（CR2032 约 220 mAh，AA 碱性约 2000 mAh）

方案 A：一直 Run，平均 10 mA
   200 mAh / 10 mA = 20 小时 ❌

方案 B：每 30 s 醒 20 ms，睡眠 15 µA，醒来平均 12 mA
   占空比 = 20/30000 = 0.067%
   平均电流 = 12 mA × 0.00067 + 15 µA × 0.99933 ≈ 8 µA + 15 µA = 23 µA
   200 mAh / 23 µA ≈ 8700 h ≈ 362 天 ✔

结论：Sleep 与 Stop 的差别（mA vs µA）直接决定"几天"还是"一年"。
```
:::

::: warning 三个会让估算全盘失效的因素
1. **自放电**：CR2032 年自放电 1~2%，长寿命项目要计入；
2. **低温**：锂电池低温容量明显下降；
3. **唤醒瞬间的电流尖峰**：外设上电（如 GPS、无线模块）可能几十 ms 内上百 mA，电池内阻大时电压会被拉垮 → MCU 复位。必须实测，不能只算平均值。
:::

---

## 四、F103 进入 Stop（寄存器版）与唤醒

```c
/* --- 进 Stop 前：把所有可关的都关掉 --- */
void prepare_for_stop(void)
{
    /* 1. 关外设时钟（省电 + 避免外设保持活动）*/
    RCC->APB1ENR &= ~(RCC_APB1ENR_USART2EN | RCC_APB1ENR_TIM2EN | RCC_APB1ENR_IWDGEN);
    RCC->APB2ENR &= ~(RCC_APB2ENR_USART1EN | RCC_APB2ENR_ADC1EN);

    /* 2. 未使用引脚配成模拟输入（最省电：输入缓冲关闭）*/
    GPIOA->CRL &= ~(0xFU << 0);   /* MODE=00, CNF=00 → 模拟输入 */

    /* 3. 关 HSI/HSE 由硬件自动做；PLLN 可提前关 PLL */
    RCC->CR &= ~RCC_CR_PLLON;

    /* 4. 使能 PVD（可选：电池低电压预警）*/
    PWR->CR |= PWR_CR_PLS_2V9 | PWR_CR_PVDE;

    /* 5. 关掉 Flash 预取（可选）*/
    FLASH->ACR &= ~FLASH_ACR_PRFTBE;
}

/* --- 进 Stop（WFI 方式）--- */
void enter_stop(void)
{
    /* PDDS=0 → Stop（不是 Standby）；LPDS=1 → 低功耗调压器（更省但唤醒更慢）*/
    PWR->CR = (PWR->CR & ~PWR_CR_PDDS) | PWR_CR_LPDS;

    /* 清唤醒中断的挂起标志，否则 WFI 不会睡 */
    NVIC->ICPR[0] = 0xFFFFFFFFU;

    __DSB();
    __WFI();          /* 等待任意已使能的中断 */
}

/* --- 唤醒后：必须重新配时钟 --- */
void wake_up(void)
{
    SystemClock_Config();       /* ★ 不叫这一句 → 跑在 HSI 8MHz 或时钟异常 */
    /* 重新使能刚才关掉的外设时钟、重新初始化外设 */
}
```

::: danger WFI 前必须清挂起中断
如果某个中断标志已经置位但没处理，`__WFI()` 会**立即返回**（因为有待处理中断），表现为"根本睡不着"。排查低功耗失败时先看 `NVIC->ICPR` 与外设 SR 标志。
:::

### 4.1 Standby（F103）与唤醒源

```c
void enter_standby(void)
{
    PWR->CR  |= PWR_CR_PDDS;          /* ★ PDDS=1 → 进 Standby（不是 Stop）*/
    PWR->CR  |= PWR_CR_CSE;           /* CSE：清事件标志（配 WFE 用）*/
    NVIC->ICPR[0] = 0xFFFFFFFFU;
    __DSB();
    __WFE();                          /* 也可用 __WFI()；WFE 更适合事件唤醒 */

    /* 走到这里说明已被唤醒 */
}
```

唤醒等价于一次复位，程序从 Reset 重新开始。判断"是不是从 Standby 醒的"有两种做法：

```c
/* 做法 A：读 RCC 复位标志（注意：F1 的 RCC_CSR 提供 IWDGRSTF/WWDGRSTF/PINRSTF/OBLRSTF 等；
   Standby 专用标志在不同型号/手册版本里命名不一，务必在你芯片的 RM0008 RCC_CSR 一节确认位名）*/
int woke_from_reset_kind(uint32_t flag)
{
    int r = (RCC->CSR & flag) ? 1 : 0;
    RCC->CSR |= RCC_CSR_RMVF;         /* 必须清标志，否则下次误判 */
    return r;
}

/* 做法 B（跨型号通用、最可靠）：用备份寄存器自己记录 */
int woke_from_standby(void)
{
    /* 进 Standby 前写 RTC->BKP0R = 0xA5A5；Standby 后它仍保持 */
    if (RTC->BKP0R == 0xA5A5U) { RTC->BKP0R = 0; return 1; }   /* 从 Standby 醒，SRAM 已丢 */
    return 0;                                                     /* 冷启动/其它复位 */
}
```

Standby 后**只有备份寄存器（RTC->BKP0R）和 RTC 保持**，SRAM 全丢 —— 唤醒等价于一次复位（`RCC->CSR` 的 `STDBYFLAG` 可判断）。

F103 的 Standby 唤醒源：
| 唤醒源 | 说明 |
|--------|------|
| **WKUP 引脚（PA0）** | 上升沿唤醒；需要外部确定电平 |
| **RTC 闹钟 / 秒中断** | 最常用（配合 LSE 走时） |
| IWDG 复位 | 也算"唤醒"（等价复位） |
| 外部复位 NRST | — |

::: warning Standby 的隐藏成本：外设漏电
如果某个外设（传感器、无线模块）的供电脚在 Standby 时仍然给电，或某引脚通过上拉电阻向外部电路供电，MCU 侧电流可以做到几十 µA 甚至 mA。**Standby 前必须用 GPIO/电源开关把外部器件真正断电。**
:::

---

## 五、Sleep / Stop / Standby 的选择与切换策略

三种模式不是"越深越好"，而是按**唤醒后需要保留什么**来选：

| 你要保留什么 | 选哪个 | 代价 |
|-------------|--------|------|
| 全部运行状态（RTOS 任务、缓冲区、连接） | **Sleep** | 省电最少（mA 级） |
| SRAM 数据 + 需要较快恢复 | **Stop** | µA 级，但唤醒后要重配时钟、重初始化外设 |
| 只需极少量状态（计数、时间戳）+ 最省电 | **Standby** | 最低 µA，SRAM 全丢，唤醒 = 复位（冷启动成本） |

实战混合策略：

```c
/* 短间隔（<100 ms）：Sleep —— 恢复最快，状态全在 */
__WFI();

/* 中等间隔（秒~分钟）：Stop —— 保 SRAM，醒后重配时钟 */
enter_stop();

/* 长间隔（分钟~小时）：Standby —— 关键状态写进备份寄存器，醒后当冷启动重建 */
RTC->BKP0R = saved_state;
enter_standby();
```

::: tip 一个容易被忽略的权衡
Standby 虽然最省电，但**冷启动成本**（重新配时钟、初始化外设、可能等传感器稳定）可能耗几十 ms 的大电流。如果唤醒间隔很短，Standby 的"启动开销"会把省下的电吃回去。**存在一个最佳间隔**：短间隔用 Sleep/Stop，长间隔才用 Standby。
:::

---

## 六、唤醒源审计：为什么"根本睡不着"

进入 Sleep/Stop 靠 `WFI`：它等"任意一个**已使能**的中断"。睡不着 = 有中断在持续触发，或者硬件事件保持总线活动。

```c
/* 睡前的诊断快照：把可疑的都打出来 */
void dump_wakeup_sources(void)
{
    /* 1. NVIC：哪些中断被使能？哪些正挂起？ */
    for (int i = 0; i < 8; i++) {
        log("ISER[%d]=%08X ICPR[%d]=%08X", i, NVIC->ISER[i], i, NVIC->ICPR[i]);
    }

    /* 2. EXTI：哪些线被使能？哪些标志置位？ */
    log("EXTI IMR=%08X PR=%08X", EXTI->IMR, EXTI->PR);

    /* 3. 外设标志：DMA 未完成 / USART 错误标志 / I2C 事件 都会持续产生中断 */
    log("USART1 SR=%04X  TIM2 SR=%04X  DMA1 CNDTR=%d", USART1->SR, TIM2->SR, DMA1_Channel1->CNDTR);

    /* 4. SysTick COUNTFLAG */
    log("SysTick CTRL=%08X VAL=%d", SysTick->CTRL, SysTick->VAL);
}
```

| 睡不着 / 立刻醒 的原因 | 说明 | 处理 |
|----------------------|------|------|
| SysTick 仍在跑（Sleep 下 SysTick 继续计数） | Sleep 模式 SysTick 时钟不停，每 1 ms 进一次中断 | `HAL_SuspendTick()`；RTOS 下要考虑时基（见 [FreeRTOS](/practice/freertos)） |
| 某中断标志已置位未清 | WFI 立即返回 | 睡前清外设 SR 与 `NVIC->ICPR` |
| DMA 传输没结束 | 传输完成中断仍待触发 | 等完或取消后再睡 |
| 看门狗中断（如配置了） | IWDG 窗口中断使能 | 睡前关闭或重新计窗 |
| EXTI 引脚悬空拾噪声 | 浮空输入随机触发边沿中断 | 该引脚加确定上下拉 |
| **时钟需求型**：某外设要求总线时钟 | 例如某些 DMA/外设配置保持 AHB 活动 | 关掉对应外设时钟再睡 |
| USB 挂起相关事件 | USB 总线活动持续产生中断 | 睡前断开或关 USB 时钟 |

::: tip 逐步逼近法（最有效）
从"什么都不关"开始睡，能睡着说明基础流程对；然后**逐个**打开你要关的东西，找到"一加进去就睡不着"的那一个。比通读代码猜快得多。
:::

---

## 七、低功耗设计完整清单

```
【硬件】
□ 稳压器静态电流（Iq）比 MCU 睡眠电流还大 → 换 LDO（例：几 µA 级）
□ 上拉电阻网络：每个 10k 上拉在引脚为低时漏电 0.33 mA！→ 用软件上拉或改下拉/去掉
□ LED / 指示电路在待机时必须断电
□ 传感器/无线模块用 GPIO 控制的负载开关（或 MOSFET）断电，而不是"只拉低使能脚"
□ 电池选择：自放电、低温容量、脉冲电流能力（内阻）
□ 分压检测电池电压：高阻分压（1MΩ 级）自身漏电要计入
□ 晶振：LSE 走时精度决定长期定时误差（见 [RTC](/peripherals/rtc)）

【软件】
□ 未使用引脚配模拟输入（最省电）或确定输出电平
□ 睡眠前关闭外设时钟（RCC APB1ENR/APB2ENR）
□ 睡眠前处理完所有挂起中断、清标志
□ HAL_SuspendTick() / RTOS 时基安排
□ 降低主频（Run 模式下省电最直接的手段之一）
□ 关掉 ADC、关掉 DAC、关掉不用的运放/参考
□ 看门狗超时与睡眠时长匹配（睡 30 s → IWDG 要 >30 s 或用窗口看门狗策略）
□ 调试暂停时冻结看门狗（DBGMCU）
□ 唤醒后立即 SystemClock_Config()
□ Option Bytes 的 nRST_STOP=1（否则进 Stop 会复位，见 [内部 Flash](/guide/flash-option-bytes)）
□ 记录唤醒原因（备份寄存器）用于统计真实占空比
```

::: warning 上拉电阻是最容易被忽略的毫瓦级漏电
一个 10 kΩ 上拉到 3.3 V，当该引脚被外部拉低时电流 = 3.3 V / 10 kΩ = **330 µA**。板上 10 个这样的网络 = 3.3 mA —— 比 MCU 的 Stop 电流大 100 倍。低功耗设计必须逐个检查上拉网络，考虑：改软件内部上拉、用更大阻值、或改输入方向。
:::

---

## 八、STOP 模式 + RTC 定时唤醒工程

场景：每 30 秒醒来读一次传感器，其余时间进 STOP 省电。

```c
void enter_stop_for_30s(void)
{
    /* 1. 关掉传感器电源（GPIO 控制）*/
    HAL_GPIO_WritePin(SENSOR_PWR, GPIO_PIN_RESET);

    /* 2. 设置 RTC 闹钟 30 秒后唤醒 */
    RTC_AlarmTypeDef sAlarm;
    sAlarm.AlarmTime.Hours = 0;
    sAlarm.AlarmTime.Minutes = 0;
    sAlarm.AlarmTime.Seconds = 30;   /* 30s 后 */
    sAlarm.Alarm = RTC_ALARM_A;
    HAL_RTC_SetAlarm_IT(&hrtc, &sAlarm, RTC_ALARMSUBSECONDMASK_NONE);

    /* 3. 暂停 SysTick，进入 Stop */
    HAL_SuspendTick();
    HAL_PWR_EnterSTOPMode(PWR_LOWPOWERREGULATOR_ON, PWR_STOPENTRY_WFI);

    /* 4. 唤醒后恢复时钟和 SysTick */
    HAL_ResumeTick();
    SystemClock_Config();
}

/* 闹钟回调：唤醒后执行 */
void HAL_RTC_AlarmAEventCallback(RTC_HandleTypeDef *hrtc)
{
    wakeup_flag = 1;   /* 主循环里处理 */
}
```

```c
int main(void)
{
    while (1) {
        if (wakeup_flag) {
            wakeup_flag = 0;
            read_sensor_and_log();       /* 醒来干活 */
        }
        enter_stop_for_30s();            /* 再睡 30s */
    }
}
```

---

## 九、动态调频与降电压（F4/H7）

- **F4**：电压调节器有 LOW/HIGH 两档，`HAL_PWR_ConfigVoltageScaling` 可降档省电；
- **H7**：D1/D2/D3 三个电源域可分别降频或关电，配合 DVFS 动态调压，功耗优化空间大。

```c
/* H7：降低 CPU 主频 + 电压缩放省电 */
HAL_RCC_ClockConfig(&clk_240MHz, FLASH_LATENCY_4);
HAL_PWR_ConfigVoltageScaling(PWR_REGULATOR_VOLTAGE_SCALE2);
```

---

## 十、功耗测量方法

### 10.1 万用表 μA 档（入门）

电源串入万用表电流档。缺点：量程切换、分辨率低、**μA 档内阻大可能影响被测电路**（压降导致 MCU 欠压复位）。测前先确认该档的 burden voltage。

### 10.2 串电阻 + 示波器（观察波形）

串 10 Ω（或 1 Ω）精密电阻，示波器量两端压差 → 电流波形，能看"哪些时刻耗电"。

```
例：串 10 Ω，测得压差 50 mV → I = 5 mA
分辨下限：示波器 1 mV 分辨 → 100 µA（用 100 Ω 可下到 10 µA）
注意：电阻大了会压垮供电，需权衡（10 Ω 在 10 mA 时压降 100 mV）
```

### 10.3 专业电流分析仪（精准）

- J-Link 功耗分析（需专用探针）；
- Nordic **PPK2**（Power Profiler Kit 2）；
- Keysight/是德 的功耗分析仪。

建议在**电流跨度大**（μA ↔ mA）的场合用带"自动量程"的分析仪，避免手动换挡误差。

### 10.4 测量的三个常见自欺

| 错误做法 | 为什么会误判 | 正确做法 |
|---------|-------------|---------|
| 只测"睡着时"的平均电流 | 忽略唤醒占空比与尖峰 | 测**长时间完整波形**，算平均 |
| 用调试器供电测量 | 调试器本身与内部电路注入电流 | 断调试器、纯电池供电测 |
| 拿数据手册的典型值算寿命 | 典型值≠你的板子（漏电、温度、器件差异） | 实测整机平均值 × 1.5 安全系数 |
| 忘了电池检测/上拉网络的持续漏电 | 这部分不在 MCU 上，永远不消失 | 逐项断开外部器件，观察台阶 |

::: tip 定位漏电大头的二分法
1. 测整机电流基线；
2. 一次断开一个外部器件（或去掉一个电阻网络）→ 看电流下降多少；
3. 下降最大的就是大头。用"焊掉 0 Ω 电阻"做可逆开关，比拆器件快。
:::

---

## 十一、调试与排错

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| 进不了低功耗 | 有中断/外设保持唤醒 | 查唤醒源、未屏蔽中断 |
| 唤醒后死机 | 时钟没重新配置 | 唤醒后调 SystemClock_Config |
| 电流比理论大很多 | 外部电路漏电 | 断开外部逐项排查 |
| GPIO 漏电 | 引脚浮空 | 全设上下拉/输出 |
| 唤醒频繁 | 唤醒源配置错误 | 查 EXTI/RTC 触发 |

---

## 思考题

1. Sleep / Stop / Standby 的典型电流数量级分别是多少？为什么 Sleep 与 Stop 的差别会决定"电池用几天还是用一年"？
2. 为什么 MCU 低功耗了整机却不低？
3. 进入 STOP 前 GPIO 为什么不能浮空？模拟输入为什么比"上拉输入"更省电？
4. 唤醒后为什么必须重新配置时钟？不配会出现什么现象？
5. `__WFI()` 调用后立即返回、根本睡不着，列出前三个要查的东西。
6. 一个 10 kΩ 上拉网络在待机时可能漏多少电流？为什么这个数值很危险？
7. Standby 最省电，为什么短间隔唤醒时反而不划算？
8. 怎么定位整机漏电流的大头？
9. 用调试器供电测待机电流为什么不可信？

<details>
<summary>参考答案（点击展开）</summary>

1. Sleep 约 mA 级（2~5 mA），Stop 约 10~40 µA，Standby 约 1~5 µA。差 2~3 个数量级：平均电流从 mA 变 µA，电池寿命直接从"几小时~几天"变成"几个月~一年"（200 mAh / 10 mA ≈ 20 h；200 mAh / 23 µA ≈ 360 天）。
2. 因为漏电流多数来自外部电路（传感器常供电、上拉电阻网络、LED、稳压器静态电流 Iq、GPIO 浮空），这些与 MCU 是否睡眠无关。MCU 睡到 15 µA 也没用，若外部有 3 mA 漏电，整机就是 3 mA。
3. 浮空引脚电平不确定，可能停在中间电平的输入缓冲产生穿透电流，还可能通过外部电路形成漏电路径。模拟输入模式关闭施密特触发器输入缓冲，既无穿透电流也不会因外部电平漏电，所以最省电。
4. 进 Stop 后 PLL 被关闭，唤醒后系统时钟回到 HSI（或低速状态），主频不再是你配置的值。现象：运行变慢、串口乱码、定时器频率全错。必须重新 `SystemClock_Config()`。
5. ① `NVIC->ICPR` 是否有已挂起未处理的中断（WFI 会立即返回）；② SysTick 是否还在跑（Sleep 下 SysTick 时钟不停，每 1 ms 一次中断，需 `HAL_SuspendTick()`）；③ 外设标志是否持续产生中断（DMA 未完成、USART 错误标志、EXTI 悬空拾噪声）。
6. 3.3 V / 10 kΩ = 330 µA（当引脚被外部拉低时）。危险在于：十几个这样的网络就有几 mA，比 MCU 的 Stop 电流大 100 倍，成为待机功耗的真正主因，而且它不在 MCU 数据手册里，最容易被忽略。
7. Standby 后 SRAM 全丢，唤醒等价于复位，需要冷启动成本：重配时钟、重初始化外设、等传感器稳定，可能几十 ms 的 mA 级电流。若唤醒间隔很短，这部分开销会把省下的电吃回去。所以存在最佳间隔：短用 Sleep/Stop，长才用 Standby。
8. 二分/排除法：先测整机基线，然后一次断开一个外部器件或去掉一个电阻网络（可焊 0 Ω 电阻做可逆开关），观察电流下降幅度，下降最大的就是大头。
9. 调试器（ST-Link）本身通过 SWD 与目标板相连，会注入电流、也可能给板子供 3.3 V，测出的数值包含调试器通路的影响。应断开调试器、用纯电池供电测量。

</details>
