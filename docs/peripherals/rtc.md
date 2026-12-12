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

## 四、寄存器精讲（F103 的 RTC 是"计数器"结构）

::: warning F103 与 F4/H7 的 RTC 完全是两套东西
本节的寄存器名（`TR/DR/WPR`）是 **F4/H7 的 RTC v2** 结构。**F103 的 RTC 是简单的 32 位秒计数器**，没有 TR/DR。混用会导致代码无法编译或行为完全不同，这是迁移时的高频错误。

| 项目 | F103（计数器） | F407/H743（日历） |
|------|---------------|------------------|
| 核心 | 32 位向上计数器 `CNT` | BCD 日历 `TR`/`DR`/`SSR` |
| 预分频 | `PRL[19:0]` 一个分频 | `PRER` 异步 7 位 + 同步 15 位 |
| 时间设置 | 写 `CNT`（秒数） | 写 `TR`/`DR`/`SSR`（BCD） |
| 写保护 | 无（用 `CRL.CNF` 进入配置模式） | `WPR` 两个密钥 |
| 闹钟 | `ALRH`/`ALRL`（32 位余值） | `ALRMAR`/`ALRMbr` 多字段掩码 |

:::

### 4.1 F103 RTC 寄存器

| 寄存器 | 作用 |
|--------|------|
| `RTC->CRL` | 低：`SECF`（秒标志）、`ALRF`（闹钟标志）、`OWF`；高：`CNF`（配置模式）|
| `RTC->CRH` | `SECIE` 秒中断使能、`ALRIE` 闹钟中断使能、`OWIE` |
| `RTC->PRLL/PRLH` | 20 位预分频（`PRL`）|
| `RTC->DIVH/DIVL` | 分频计数器（只读，运行值）|
| `RTC->CNTH/CNTL` | **32 位秒计数器**（读它得到"从 1970 起的秒数"或任意纪元值）|
| `RTC->ALRH/ALRL` | 闹钟比较值 |

::: tip F103 RTC 为什么只有计数器
它设计成"32 位秒计数器 + 可编程预分频"。所以：
- **它不直接给你年月日**，要自己用软件把 32 位秒数换算成日期（见第六节）；
- 32 位秒在 2106 年溢出（这对产品不是问题，但要知道）；
- 设置时间就是"写 CNT"，没有 BCD 概念。
:::

### 4.2 写保护 / 配置模式（WPR）—— 仅 F4/H7

F4/H7 的 RTC 寄存器有写保护：

```c
RTC->WPR = 0xCA;
RTC->WPR = 0x53;
/* ... 修改 RTC 寄存器 ... */
RTC->WPR = 0xFF;      /* ★ 恢复写保护（0x00 不是标准值，写 0xFF）*/
```

F103 没有 WPR，它用另一种机制：**进入配置模式才能写**：

```c
/* F103：进入配置模式 → 写 CNT/PRL → 退出配置模式 → 等 RSF */
RTC->CRL |= RTC_CRL_CNF;      /* CNF=1 进入配置 */
RTC->CNTH = 0; RTC->CNTL = t;
RTC->CRL &= ~RTC_CRL_CNF;     /* CNF=0 退出，写入生效 */
RTC->CRL &= ~RTC_CRL_RSF;     /* 清 RSF，等它变 1 表示影子寄存器已同步 */
while (!(RTC->CRL & RTC_CRL_RSF)) { }
```

::: danger F1 的"影子寄存器"必须等 RSF
F1 的 CNT 与 PRL 有"影子"副本：写入后要等 **RSF（寄存器同步标志）** 置 1 才真正生效。不等就立刻读 CNT，可能拿到旧值 —— 表现为"设了时间没变"。这段代码几乎每本教程都漏。
:::

### 4.3 F4/H7 寄存器（日历结构）

| 寄存器 | 作用 |
|--------|------|
| `RTC->TR` | 时间（BCD：时/分/秒）|
| `RTC->DR` | 日期（BCD：年/星期/月/日）|
| `RTC->SSR` | 亚秒（0~255）|
| `RTC->CR` / `ISR` | 使能、中断状态 |
| `RTC->ALRMAR` | 闹钟 A 值（每位可单独屏蔽）|
| `RTC->WPR` | 写保护密钥 |

::: warning F4/H7 读时间有"一致性规则"
读 `TR` 后必须再读一次 `DR`（或反过来），否则 `TR` 可能被锁住（硬件防止跨秒读出的不一致）。HAL 的 `HAL_RTC_GetTime` 内部会做这一步，**手写寄存器版时最容易漏**。漏掉的表现：读几分钟后时间突然"卡住"几秒。
:::

## 五、代码实战：读写时间

::: code-group

```c [寄存器版 · F103]
#include "stm32f103xb.h"

/* 使能 LSE 并选为 RTC 时钟；返回 0 成功 */
static int rtc_clock_setup(void)
{
    RCC->APB1ENR |= RCC_APB1ENR_PWREN | RCC_APB1ENR_BKPEN;
    PWR->CR |= PWR_CR_DBP;                  /* 允许访问备份域 */

    RCC->BDCR |= RCC_BDCR_LSEON;
    for (uint32_t i = 0; i < 0xFFFFF; i++) {
        if (RCC->BDCR & RCC_BDCR_LSERDY) break;   /* LSE 起振（可能几秒）*/
        if (i == 0xFFFFE) return -1;
    }

    RCC->BDCR = (RCC->BDCR & ~(RCC_BDCR_RTCSEL))
              | RCC_BDCR_RTCSEL_LSE
              | RCC_BDCR_RTCEN;
    return 0;
}

void RTC_Init(uint32_t start_epoch_sec)
{
    if (rtc_clock_setup() != 0) return;

    /* 备份寄存器判定"已初始化过"：有 VBAT 时不要重设时间 */
    if (BKP->DR1 != 0xA55A) {
        /* 首次初始化：解除备份域复位 + 进入配置模式 */
        RCC->BDCR |= RCC_BDCR_BDRST;
        RCC->BDCR &= ~RCC_BDCR_BDRST;

        RTC->CRL |= RTC_CRL_CNF;            /* CNF = 1，配置模式 */
        RTC->PRLL = 32768 - 1;              /* 20 位预分频 → 1 Hz */
        RTC->PRLH = 0;
        RTC->CNTH = start_epoch_sec >> 16;
        RTC->CNTL = start_epoch_sec & 0xFFFF;
        RTC->CRL &= ~RTC_CRL_CNF;           /* 退出配置模式 */

        RTC->CRL &= ~RTC_CRL_RSF;           /* 清 RSF 并等它置位 */
        while (!(RTC->CRL & RTC_CRL_RSF)) { }

        BKP->DR1 = 0xA55A;                  /* ★ 标记已初始化 */
    }
}

/* 读 32 位秒计数（高/低各读两次防跨越）*/
uint32_t RTC_ReadSec(void)
{
    uint32_t h1, l1, h2;
    do {
        h1 = RTC->CNTH; l1 = RTC->CNTL; h2 = RTC->CNTH;
    } while (h1 != h2);                     /* 读 CNTH 两次，跨越时不一致就重读 */
    return (h1 << 16) | l1;
}

/* 秒中断（可选）*/
void RTC_IRQHandler(void)       /* 注意：F103 的 RTC 秒中断是 RTC_IRQn，闹钟是 RTCAlarm_IRQn */
{
    if (RTC->CRL & RTC_CRL_SECF) {
        RTC->CRL &= ~RTC_CRL_SECF;          /* 写 0 清标志 */
        /* 每秒执行 */
    }
}
```

```c [HAL 版 · F103]
RTC_HandleTypeDef hrtc;
RTC_TimeTypeDef sTime;

hrtc.Instance = RTC;
#if defined(STM32F1)
hrtc.Init.AsynchPrediv = 0xFFFFF;   /* ★ F1：唯一的 20 位预分频 = 32768-1 */
#else
hrtc.Init.AsynchPrediv = 127;       /* F4/H7：两级预分频 */
hrtc.Init.SynchPrediv  = 255;
#endif
hrtc.Init.OutPut = RTC_OUTPUT_DISABLE;
HAL_RTC_Init(&hrtc);

sTime.Hours = h; sTime.Minutes = m; sTime.Seconds = s;
HAL_RTC_SetTime(&hrtc, &sTime, RTC_FORMAT_BIN);

/* 读时间（HAL 内部已处理一致性）*/
HAL_RTC_GetTime(&hrtc, &sTime, RTC_FORMAT_BIN);
uint8_t sec = sTime.Seconds;
```

:::

::: tip F1 的"时钟显示"问题
F103 的 RTC 只有秒计数器。想知道"现在几点"，用 `unix_to_datetime()`（见第六节）把 CNT 换算成时/分/秒；HAL 的 `HAL_RTC_GetTime` 内部也是做取模换算。**日期不在硬件里**，CNT 本身就是完整的时间戳。
:::

### 6.1 F103 RTC 秒数的 32 位读取

`CNTH`/`CNTL` 是两个 16 位寄存器，读的时候可能正好跨越 0xFFFF→0x0000，所以必须"读两次比较"：

```c
uint32_t rtc_read_sec(void)
{
    uint32_t h1, l1, h2;
    do {
        h1 = RTC->CNTH; l1 = RTC->CNTL; h2 = RTC->CNTH;
    } while (h1 != h2);          /* 两次高 16 位一致才可信 */
    return (h1 << 16) | l1;
}
```

::: warning 直接 `(CNTH<<16)|CNTL` 会偶发错一秒
如果读 CNTH 后、读 CNTL 前发生进位，得到的是"旧的高位 + 新的低位"，结果与真实时间差约 65536 秒（18 小时）。这种 bug 极罕见但一旦出现极其诡异。上面这个 do-while 是 ST 官方推荐写法。
:::

::: danger 上面 HAL 片段的预分频参数是 F4 写法，F103 不能照抄
F103 没有"异步 127 + 同步 255"两级分频，只有一个 20 位 `PRL`。F1 HAL 的 `RTC_HandleTypeDef` 与 F4 **结构不同**：
- F1：`RTC_InitTypeDef` 里是 `RTC_AsynchPrediv`（最大 0xFFFFF）与 `RTC_OutPut`；
- F4/H7：`Init.AsynchPrediv` 7 位、`Init.SynchPrediv` 15 位（127 与 255 是 32.768 kHz 的典型组合）。

**F103 正确做法：`hrtc.Init.AsynchPrediv = 0xFFFFF`（=32767），`SynchPrediv` 不填**（以你用的 F1 HAL 版本的 `stm32f1xx_hal_rtc.h` 定义为准）。直接照抄 F4 代码到 F1 会编译失败或时间走不对。

### 4.4 F103 首次初始化 / 电池保活上电流程

::: tip 核心判断：BKP 标记位
用**备份寄存器**记录"是否已初始化过 RTC"。这样：
- **首次上电**（无电池）：标记为 0 → 执行初始化、写时间、置标记；
- **掉电重启**（有 VBAT 电池）：标记保留 → **不重写 CNT**，保持走时；
- **VBAT 也掉了**：标记丢失 → 重新初始化（时间回到设定位，需要外部校时）。

这个判断比"读 RTC 看时间是否为 0"可靠得多。
:::
:::

::: tip F1 的"时钟显示"问题
F103 的 RTC 只有秒计数器，`HAL_RTC_GetTime` 的 `Hours/Minutes/Seconds` 是把秒数换算出来的（取模 86400）。日期不是 RTC 硬件提供的；要用日期就得自己用软件算（见第六节）。
:::

## 六、Unix 时间戳分段换算（完整实现）

F103 只给秒数，日期要自己算。下面是"分段估算法"（Hinnant 算法），无循环、无闰年查表、可处理 1970 年之后的任意日期：

```c
#include <stdint.h>

typedef struct { int32_t y; uint8_t m, d; uint8_t hh, mm, ss; uint8_t wday; } datetime_t;

void unix_to_datetime(uint32_t t, datetime_t *dt)
{
    uint32_t days = t / 86400U;                 /* 从 1970-01-01 起的天数 */
    uint32_t sod  = t % 86400U;                 /* 一天内的秒数 */

    dt->hh = sod / 3600; dt->mm = (sod / 60) % 60; dt->ss = sod % 60;
    dt->wday = (days + 4) % 7;                  /* 1970-01-01 是星期四 = 4 */

    /* 以 400 年为一个大周期（146097 天）展开 */
    uint32_t z   = days + 719468U;              /* 移到 0000-03-01 纪元 */
    uint32_t era = z / 146097U;
    uint32_t doe = z - era * 146097U;           /* 年内日 */
    uint32_t yoe = (doe - doe/1460U + doe/36524U - doe/146096U) / 365U;
    int32_t  y   = (int32_t)(yoe + era * 400U);
    uint32_t doy = doe - (365U*yoe + yoe/4U - yoe/100U);
    uint32_t mp  = (5U*doy + 2U) / 153U;        /* 0=三月 … 11=二月 */

    dt->d = (uint8_t)(doy - (153U*mp + 2U)/5U + 1U);
    dt->m = (uint8_t)(mp < 10U ? mp + 3U : mp - 9U);
    dt->y = (dt->m <= 2) ? y + 1 : y;
}

uint32_t datetime_to_unix(const datetime_t *dt)
{
    int32_t  y   = dt->y;
    uint8_t  m   = dt->m;
    if (m <= 2) y -= 1;
    int32_t  era = (y >= 0 ? y : y - 399) / 400;
    uint32_t yoe = (uint32_t)(y - era * 400);
    uint32_t mp  = (m + 9) % 12;
    uint32_t doy = (153U*mp + 2U)/5U + dt->d - 1U;
    uint32_t doe = yoe * 365U + yoe/4U - yoe/100U + doy;
    uint32_t days = (uint32_t)era * 146097U + doe - 719468U;
    return days * 86400U + dt->hh*3600U + dt->mm*60U + dt->ss;
}
```

::: tip 为什么不自己写"逐年减 365/366"
用循环逐年减：
- 对 2024 年的日期要循环 54 次，开销小但代码长；
- 闰年规则（能被 4 整除、但不能被 100 整除、除非被 400 整除）手写最容易在 2000/2100 这类边界上错。

上面这个分段估算法是 C++ 标准库 `std::chrono` 采用的同一算法，几行搞定，且 **2100 年不是闰年** 这类边界自动正确。
:::

### 6.1 实测校验（一定要测）

```
2024-02-29 12:00:00 → 1709208000
2000-02-29 00:00:00 → 951782400
2100-03-01 00:00:00 → 4107542400   ← 2100 非闰年，2/29 不存在
1970-01-01 00:00:00 → 0
```

::: warning 32 位时间戳在 2038 年后仍够用
**无符号** 32 位秒到 2106 年才溢出，F103 的 CNT 也是无符号 32 位，所以除非你用 `int32_t` 存时间戳（2038 年溢出），否则不用担心。**不要在嵌入式里用有符号 32 位存时间戳**。
:::

## 七、RTC 定时唤醒（Stop 模式）

用 RTC 闹钟在 Stop 模式下定时唤醒（详见 [低功耗产品实战](/practice/low-power)）：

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

::: tip 固定周期唤醒的两种做法
1. **秒计数 + 比较**：读 CNT，闹钟设为 `CNT + N`（F103 的 ALR 是 32 位余值，正好这样用）。N 秒后唤醒，没有"整点对齐"问题 —— **F103 推荐这种做法**。
2. **日历闹钟（分/秒字段）**：F4/H7 常用，但对"每 30 秒"这种需求会把闹钟设在 :00/:30 整点，导致第一次唤醒间隔不确定。
:::

```c
/* F103：N 秒后唤醒（不卡死的版本）*/
void rtc_wakeup_in(uint32_t seconds)
{
    /* 读 CNT 等待时可能正好跨秒，最多重试几次 */
    uint32_t t = 0;
    for (int retry = 0; retry < 5; retry++) {
        t = rtc_read_sec() + seconds;
        RTC->CRL |= RTC_CRL_CNF;
        RTC->ALRH = t >> 16;
        RTC->ALRL = t & 0xFFFF;
        RTC->CRL &= ~RTC_CRL_CNF;

        /* ★ 无符号差值：now - t 若 >= 0x80000000，说明 now 还没到 t（未跨过），可以退出 */
        if ((uint32_t)(rtc_read_sec() - t) >= 0x80000000U) break;
    }
    RTC->CRH |= RTC_CRH_ALRIE;      /* 使能闹钟中断 */
    /* 然后进 Stop；闹钟事件会通过 EXTI17 唤醒 */
}
```

::: warning 闹钟设置的"竞争窗口"
设置 `ALR = CNT + N` 时，如果写 ALR 的过程中 CNT 跨过了目标值，闹钟会**永远不触发**（等下一次 32 位溢出 = 130 年）。短间隔（<10 s）时风险不大，但"每 1 秒唤醒"这种必须用上面的重试判断，否则偶发"睡死"。
:::

::: tip LSE 起振慢要预留时间
LSE 晶振（尤其 6~12 pF 负载电容的）起振可能需要 **1~3 秒**，你的 `while (LSERDY)` 必须留足超时。上面代码用 `0xFFFFF` 循环作粗超时；更严格的做法用 SysTick 计 3 s 超时。**不要用无限等待**——LSE 坏了程序会死在启动阶段，表现为"上电没反应"。
:::

---

## 八、调试与排错

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| 秒针不走 | LSE 没起振 / RTCSEL 没选 LSE / RTCEN 没置 | 示波器量 LSE 引脚（32.768 kHz）；读 `BDCR` 的 `LSERDY`、`RTCSEL`、`RTCEN` |
| 上电卡住不跑 | LSE 起振失败且代码无限等待 | 加超时保护；量 LSE 晶振与负载电容 |
| 时间丢失（掉电后归零） | 备份域没接电池 / VBAT 没电 / 没置 DBP | 量 VBAT；确认 `PWR->CR.DBP=1` |
| 掉电后时间错了 | 每次上电都执行了初始化 | 用 BKP 标记位判断"是否已初始化"（见 4.4） |
| 走时快慢 | 用了 LSI（±5%）/ 晶振负载电容不对 / 晶振不准 | 用 LSE；按晶振手册配负载电容（见 [硬件最小系统](/guide/hardware-minimum)） |
| 设了时间没变 | F1 没等 RSF / 没退出配置模式 | 检查 `CNF` 流程与 `RSF` 等待 |
| 读时间偶发差 18 小时 | CNTH/CNTL 读取跨越进位 | 用"读两次比较"的读法 |
| FLASH 写后写入无效 | 忘了先置 DBP | `PWR->CR |= PWR_CR_DBP` |
| F4/H7 读时间卡住 | 读 TR 后没读 DR | 用 HAL 的 `GetTime` 或手写"读 TR+DR"组合 |
| 闹钟永不触发 | 写入 ALR 时被跨过 / 闹钟中断未使能 | 写后重检并重设；确认 `ALRIE`；中断 EXTI 线使能 |
| Stop 下不醒 | 闹钟中断没进 NVIC / EXTI17 没配 | 检查 EXTI line 17 与 NVIC |

---

## 思考题

1. RTC 为什么用 32.768 kHz 晶振？
2. 备份域由什么供电？主电源断了还走时吗？F1 为什么要置 `DBP`？
3. 走时不准通常是哪个时钟源导致的？怎么改善？
4. F103 的 RTC 与 F407 的 RTC 在结构上有什么根本区别？
5. 如何让 F103 的 RTC 每 N 秒定时唤醒 MCU？为什么"直接 ALR = CNT + N"可能睡死？
6. 为什么读 F103 的 32 位秒数要"读两次比较"？
7. 32 位秒计数在什么年份溢出？用什么类型存时间戳才安全？

<details>
<summary>参考答案（点击展开）</summary>

1. 32.768 kHz = 2^15，经过 15 位预分频正好得到 1 Hz，便于秒计数；同时该频率晶振小、功耗低、成熟易得。
2. 备份域由 VBAT（纽扣电池）供电，主电源断开后 RTC 与备份寄存器继续工作。F1 要通过 PWR 的 DBP 位才能写备份域寄存器（BDCR、BKP），否则写入无效。
3. 用 LSI（内部 RC，约 40 kHz，±5% 甚至更大）会导致走时不准，还会随温度漂移。改善：改用 LSE 晶振、配对的负载电容、保证走线短并远离干扰。
4. F103 是 **32 位向上秒计数器 + 20 位预分频**，没有日历概念，年月日要靠软件换算；F407/H743 是 **BCD 日历结构**（TR/DR/SSR），硬件直接存时/分/秒/年/月/日，用两级预分频，并带写保护（WPR）。
5. 读 `CNT`，把 `ALR` 设为 `CNT + N`，使能闹钟中断后进 Stop。直接写会在"写入过程中 CNT 恰好跨过目标值"时错过触发，且下次要等 32 位溢出，看起来像睡死。写完后重新读 CNT 并判断，若已跨过就重设。
6. CNT 分 CNTH/CNTL 两个 16 位寄存器，读的过程中可能发生进位，导致"旧高位 + 新低位"的组合错误（差 65536 秒）。读两次高位，一致才认为未跨越，否则重读。
7. 无符号 32 位秒在 2106 年溢出。必须用 `uint32_t` 存时间戳；用 `int32_t` 会在 2038 年溢出（常见 bug）。

</details>
