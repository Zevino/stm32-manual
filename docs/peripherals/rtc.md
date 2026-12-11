---
title: RTC 与备份域
outline: deep
---

# RTC 与备份域

## 学习目标

读完本章，你应该能够：

- 说清 RTC 的时钟源与预分频计算；
- 理解 VBAT 备份域的作用（RTC + 备份寄存器）；
- 配置并读取 RTC 时间；
- 用 RTC 闹钟定时唤醒；
- 把 Unix 时间戳换算成日期时间。

---

## 一、RTC 概述

**RTC（Real-Time Clock，实时时钟）** 是一个即使系统关电也能持续计时的计数器，用于记录"现在几点几分几秒"。它由**备份域供电**（VBAT 接纽扣电池），主电源断开也不停。

```
主电源 VDD ──► RTC ──► 计时
纽扣电池 VBAT ──► 备份域（RTC + 备份寄存器）
```

## 二、时钟源与预分频

### 2.1 时钟源

| 时钟源 | 频率 | 特点 |
|--------|------|------|
| **LSE** | 32.768 kHz 外部晶振 | 最准，走时精确，推荐 |
| **LSI** | 约 40 kHz 内部 RC | 不准（±5%），但无需晶振 |
| **HSE 分频** | 可 | 部分型号 |

### 2.2 预分频计算

RTC 要把时钟降到 **1 Hz**（每秒 +1）：

```
LSE: 32768 / (PREDIV_A+1) / (PREDIV_B+1) = 1 Hz
常用：PREDIV_A = 127, PREDIV_B = 255 → 32768/128/256 = 1 Hz
```

::: tip 走时快慢
- 用 **LSE 晶振** 走时最准；
- 用 **LSI** 会走快/走慢（±5%）；
- 时钟源不匹配或晶振坏 → 秒针不走或乱跳。
:::

## 三、备份域

备份域包含 RTC 和**备份寄存器**（可在系统复位后保留用户数据）。F103 有 BKP 寄存器，F4/H7 用 RTC_BKP0R 等。

- 备份寄存器在 VBAT 供电时保持内容；
- 写备份寄存器前可能需解除写保护。

### 3.1 F1 BKP vs F4/H7

| 项目 | F103（BKP） | F407/H743（RTC_BKP） |
|------|------------|---------------------|
| 备份寄存器 | BKP->DRx | RTC->BKPxR |
| 名称 | BKP 寄存器 | 备份数据寄存器 |

## 四、寄存器精讲

| 寄存器 | 作用 |
|--------|------|
| `RTC->TR` | 时间（时/分/秒） |
| `RTC->DR` | 日期（年/月/日/星期） |
| `RTC->SSR` | 亚秒 |
| `RTC->CR` | 使能、中断 |
| `RTC->ALRMAR` | 闹钟 A 值 |
| `RTC->WPR` | 写保护解除密钥 |

### 4.1 写保护（WPR）

RTC 寄存器有写保护，写入前必须先解除：

```c
/* 解除写保护：依次写两个密钥 */
RTC->WPR = 0xCA;
RTC->WPR = 0x53;
/* ... 修改 RTC 寄存器 ... */
/* 恢复写保护：写第三个值 */
RTC->WPR = 0x00;
```

## 五、代码实战：读写时间

::: code-group

```c [寄存器版 · F103]
#include "stm32f103xb.h"

void RTC_Init(uint8_t h, uint8_t m, uint8_t s)
{
    /* 1. 使能 PWR 时钟，允许访问备份域 */
    RCC->APB1ENR |= RCC_APB1ENR_PWREN;
    PWR->CR |= PWR_CR_DBP;              /* 解除备份域写保护 */

    /* 2. 使能 LSE */
    RCC->BDCR |= RCC_BDCR_LSEON;
    while (!(RCC->BDCR & RCC_BDCR_LSERDY)) { }   /* 等 LSE 稳定 */
    RCC->BDCR |= RCC_BDCR_RTCSEL_LSE;   /* RTC 用 LSE */
    RCC->BDCR |= RCC_BDCR_RTCEN;        /* 使能 RTC */

    /* 3. 配置预分频 → 1Hz */
    RTC->WPR = 0xCA; RTC->WPR = 0x53;   /* 解除写保护 */
    RTC->PRLH = 0;
    RTC->PRLL = 32768 - 1;              /* 预分频 32767 → 1Hz */
    RTC->CRH |= RTC_CRH_SECIE;          /* 秒中断（可选）*/

    /* 4. 设置时间 */
    RTC->CNTL = (s & 0x7F) | ((m & 0x7F) << 8) | ((h & 0x3F) << 16);
}
```

```c [HAL 版 · F103]
RTC_HandleTypeDef hrtc;
RTC_TimeTypeDef sTime;

hrtc.Instance = RTC;
hrtc.Init.AsynchPrediv = 127;
hrtc.Init.SynchPrediv = 255;
hrtc.Init.OutPut = RTC_OUTPUT_DISABLE;
HAL_RTC_Init(&hrtc);

sTime.Hours = h; sTime.Minutes = m; sTime.Seconds = s;
HAL_RTC_SetTime(&hrtc, &sTime, RTC_FORMAT_BIN);

/* 读时间 */
HAL_RTC_GetTime(&hrtc, &sTime, RTC_FORMAT_BIN);
uint8_t sec = sTime.Seconds;
```

:::

## 六、Unix 时间戳换算

很多系统用 Unix 时间戳（从 1970 起的秒数）。换算需处理闰年：

```c
/* 简单实现：天数 → 年月日（非全部闰年细节的简化）*/
/* 实际建议用现成库或查表；这里给思路 */
```

> 工程上换算用成熟的日期库或 HAL/RTOS 辅助函数，避免手写闰年边界 bug。

## 七、RTC 定时唤醒

用 RTC 闹钟在 Stop 模式下定时唤醒（见 [低功耗](/core/power)）：

```c
RTC_AlarmTypeDef sAlarm;
sAlarm.AlarmTime.Hours = 0;   /* 设唤醒时刻 */
sAlarm.AlarmTime.Minutes = 30;
sAlarm.Alarm = RTC_ALARM_A;
HAL_RTC_SetAlarm_IT(&hrtc, &sAlarm, RTC_ALARMSUBSECONDMASK_NONE);
/* 闹钟事件唤醒，然后进 Stop */
HAL_PWR_EnterSTOPMode(PWR_LOWPOWERREGULATOR_ON, PWR_STOPENTRY_WFI);
/* 唤醒后重新设下一次闹钟 */
```

---

## 八、调试与排错

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| 秒针不走 | LSE 没起振 / 时钟源没配 | 示波器量 LSE 引脚（32.768kHz） |
| 时间丢失 | 备份域没接电池 / 写保护 | 检查 VBAT、DBP |
| 走时快慢 | 用了 LSI / 晶振不准 | 用 LSE、查校准 |
| 读时间错误 | 预分频不对 | 核对 PREDIV → 1Hz |
| 无法写入 | WPR 写保护 | 先写 WPR 密钥 |

---

## 思考题

1. RTC 为什么用 32.768 kHz 晶振？
2. 备份域由什么供电？主电源断了还走时吗？
3. 走时不准通常是哪个时钟源导致的？
4. 为什么要解除写保护才能改 RTC？
5. 如何让 RTC 定时唤醒 MCU？

<details>
<summary>参考答案（点击展开）</summary>

1. 32.768 = 2^15，预分频后正好 1 Hz，方便精确秒计数。
2. 备份域由 VBAT（纽扣电池）供电，主电源断了 RTC 仍走时。
3. 用 LSI（内部 RC）会 ±5% 误差走时不准；用 LSE 晶振最准。
4. 防止误改导致时间/备份数据损坏，RTC 有写保护，需 WPR 密钥解锁。
5. 配置 RTC 闹钟 A/B，闹钟事件通过 EXTI 唤醒 Stop 模式的 MCU，配合在 Stop 下工作。

</details>
