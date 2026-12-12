---
title: 电机控制实战（互补 PWM + 死区 + 编码器闭环）
outline: deep
---

# 电机控制实战（互补 PWM + 死区 + 编码器闭环）

## 学习目标

读完本章，你应该能够：

- 用高级定时器（TIM1/TIM8）产生**互补 PWM** 并正确配置**死区**；
- 计算 PWM 频率、死区时间对应的实际纳秒数；
- 理解为什么 H 桥上下管同时导通会"直通"烧管，以及死区如何避免；
- 用定时器编码器模式读取正交编码器；
- 写一个可用的**速度闭环（PI 控制器）**；
- 掌握刹车（BRK）保护与电流采样配合的做法；
- 排查电机控制最常见的翻车现象。

> 本章的定时器基础（PSC/ARR/CCR、输出比较）见 [定时器](/peripherals/timer)。

---

## 一、为什么需要互补 PWM 与死区

### 1.1 H 桥与直通短路

驱动直流电机或三相 BLDC 常用半桥结构：

```
        VBUS
         │
    ┌────┴────┐
    │ 上管 QH │  ← PWM_H 控制
    └────┬────┘
         ├───────── 输出到中点（电机/绕组）
    ┌────┴────┐
    │ 下管 QL │  ← PWM_L 控制（通常与上管互补）
    └────┬────┘
         │
        GND
```

如果上管和下管**同时导通**，VBUS 直接通过两个 MOSFET 短到 GND：

```
电流 = VBUS / (R_DS(on)×2 + 走线电阻) ≈ 12V / 0.02Ω = 600 A
```

这就是**直通（shoot-through）**，后果是 MOSFET 瞬间烧毁、驱动芯片炸、PCB 走线烧断。

### 1.2 死区（Dead Time）

死区 = 上管关断到下管开通之间（以及反向）的**强制空闲时间**：

```
理想互补：              带死区：
PWM_H ┐_┌─┐_┌─         PWM_H ┐_┌─┐_┌─
      │ │ │ │               │ │ │ │
PWM_L ┘_└─┘_└─         PWM_L  ┘_└─┘_└─
      ↑同时切换            ↑中间有一段两个都是关断的
                            ↑这段就是死区 DT
```

死区要**足够长**覆盖开关延迟，又**不能太长**否则占空比损失与波形畸变明显。典型值：

| 场景 | 死区典型值 |
|------|-----------|
| 小功率 MOSFET + 低频率（<20 kHz） | 100~200 ns |
| 功率 MOSFET（几十 A） | 200~500 ns |
| IGBT / 大功率 | 500 ns ~ 2 µs |
| SiC / GaN 器件 | 20~100 ns |

::: warning 死区不能凭感觉设
死区太短 → 直通烧毁；死区太长 → 有效占空比损失、低速抖动、电流纹波变大。必须按驱动芯片与 MOSFET 数据手册的开关时间（t_d(on)、t_r、t_f）算，并留裕量。
:::

---

## 二、哪些定时器支持互补输出

| 特性 | TIM1 | TIM8 | TIM9~11 | TIM2~5 | TIM6/7 |
|------|------|------|---------|--------|--------|
| 互补输出（CHN + CHN'） | ✅ | ✅ | ✅（F4/H7） | ❌ | ❌ |
| 死区插入（BDTR.DTS） | ✅ | ✅ | ✅ | ❌ | ❌ |
| 刹车 BRK（外部故障立即关断） | ✅ | ✅ | ❌ | ❌ | ❌ |
| 主输出使能 MOE | ✅ | ✅ | ✅ | ❌ | ❌ |

::: tip F103 只有 TIM1 是高级定时器
F103C8T6 上想用互补 PWM + 死区，只能用 **TIM1**（CH1~CH3 在 PA8~PA11，CH1N~CH3N 在 PB13~PB15）。若需要第二个，只能软件模拟或换 F4（TIM1 + TIM8）。
:::

### 2.1 F103 TIM1 引脚

| 通道 | 正输出 | 互补输出 |
|------|--------|---------|
| CH1 | PA8 | PB13 |
| CH2 | PA9 | PB14 |
| CH3 | PA10 | PB15 |
| CH4 | PA11 | — |
| BKIN（刹车输入） | PB12 | — |
| ETR（外部触发） | PA12 | — |

::: warning TIM1 的 CH2/CH3 与 USART1 冲突
PA9 是 USART1_TX、PA10 是 USART1_RX。如果要用 TIM1_CH2/CH3，就不能同时用 USART1 的默认引脚。规划阶段就要取舍（或者用重映射）。
:::

---

## 三、PWM 频率与死区的计算

### 3.1 PWM 频率

```
f_PWM = f_TIM / ((PSC + 1) × (ARR + 1))

例：TIM1 时钟 72 MHz（F103，APB2 分频=1）
    PSC = 0, ARR = 719  →  f_PWM = 72e6 / (1 × 720) = 100 kHz
    PSC = 0, ARR = 3599 →  f_PWM = 20 kHz
```

### 3.2 死区时间

死区以 **1 个定时器时钟周期（tdt）** 为单位：

```
t_dead = DTS × tdt,   tdt = 1 / f_TIM

F103: f_TIM1 = 72 MHz → tdt ≈ 13.9 ns
      DTS = 14  → 194 ns
      DTS = 36  → 500 ns
```

F407（TIM 时钟 168 MHz）与 H743（TIM 时钟 240 MHz）的 tdt 更短，同样 DTS 值对应的死区更小，**移植时必须重算**。

### 3.3 DTS 编码格式（容易写错）

BDTR.DTS[7:0] 不是简单线性：

```
DTS[7:5] = 0xx : DT = DTS[4:0] × tdt               → 0~31 tdt
DTS[7:5] = 100 : DT = (32 + DTS[4:0]) × 2  × tdt   → 64~94 tdt
DTS[7:5] = 101 : DT = (32 + DTS[4:0]) × 4  × tdt   → 128~190 tdt
DTS[7:5] = 110 : DT = (32 + DTS[4:0]) × 8  × tdt   → 256~382 tdt
```

所以想要 500 ns（F103，需 36 tdt）落在第一段之外：
- 36 > 31 → 用 `100` 段：`DTS = 0b100_0000` → DT = 32×2 = 64 tdt ≈ 889 ns（偏大）
- 想更精细只能改 ARR/提高 f_TIM，或换更快定时器

::: tip 实用建议
如果需要的死区落不到想要的位置，**把定时器频率提高**（提高 ARR 范围）比硬凑 DTS 更靠谱。高 f_TIM 让死区分辨率变细。
:::

---

## 四、代码实战：互补 PWM + 死区

::: code-group

```c [寄存器版 · F103 TIM1]
#include "stm32f103xb.h"

#define PWM_ARR   3599U        /* 72MHz / 3600 = 20 kHz */

void TIM1_ComplementaryPWM(void)
{
    /* 1. 时钟 */
    RCC->APB2ENR |= RCC_APB2ENR_TIM1EN | RCC_APB2ENR_IOPAEN | RCC_APB2ENR_IOPBEN;

    /* 2. PA8 = TIM1_CH1 复用推挽；PB13 = TIM1_CH1N 复用推挽 */
    GPIOA->CRL &= ~(0xFU << 0);
    GPIOA->CRL |=  (0xBU << 0);      /* PA8: AF push-pull, 50MHz */
    GPIOB->CRH &= ~(0xFU << 20);
    GPIOB->CRH |=  (0xBU << 20);     /* PB13: AF push-pull */

    /* 3. 时基：中心对齐模式对电机最友好（对称、谐波少）*/
    TIM1->PSC = 0;
    TIM1->ARR = PWM_ARR;
    TIM1->CR1 = TIM_CR1_CMS_CENTER1;     /* 中心对齐 */
    TIM1->CR1 |= TIM_CR1_ARPE;           /* ARR 预装载 */

    /* 4. CH1：PWM 模式1，输出使能，预装载 */
    TIM1->CCR1 = 1800;                   /* 初始 50% */
    TIM1->CCMR1 = (0x6U << 4)            /* OC1M = PWM1 */
                | TIM_CCMR1_OC1PE;       /* 预装载 */
    TIM1->CCER = TIM_CCER_CC1E           /* CH1 使能 */
               | TIM_CCER_CC1NE          /* CH1N 使能 */
               | TIM_CCER_CC1NP;         /* CH1N 极性反（低有效）*/

    /* 5. 死区 + 主输出使能：MOE=1 是必须的一步！ */
    TIM1->BDTR = (36U & 0x7FU)          /* DTS ≈ 500ns @72MHz（见编码说明）*/
               | TIM_BDTR_OSSI           /* 关断时输出：空闲态一致 */
               | TIM_BDTR_OSSR           /* 运行时输出：等待匹配才切换 */
               | TIM_BDTR_LOCK_OFF
               | TIM_BDTR_MOE;           /* ★ 主输出使能 */

    /* 6. BKIN 刹车输入（PB12）：过流保护直接关断输出 */
    GPIOB->CRH &= ~(0xFU << 16);
    GPIOB->CRH |=  (0x4U << 16);         /* PB12 输入 */
    TIM1->BDTR |= TIM_BDTR_BKE;          /* 使能刹车 */
    TIM1->BDTR &= ~TIM_BDTR_BKP;         /* 刹车极性：高有效 → 立即断输出 */

    /* 6b. 刹车中断（可选）*/
    TIM1->DIER |= TIM_DIER_BIE;
    NVIC_EnableIRQ(TIM1_BRK_IRQn);

    /* 7. 启动 */
    TIM1->EGR = TIM_EGR_UG;              /* 产生更新事件，装载影子寄存器 */
    TIM1->CR1 |= TIM_CR1_CEN;
}

/* 设占空比（中心对齐下 0..ARR）*/
void pwm_set_duty(uint16_t duty)
{
    if (duty > PWM_ARR) duty = PWM_ARR;
    TIM1->CCR1 = duty;
}

/* 紧急关断（软件刹车）*/
void pwm_shutdown(void)
{
    TIM1->BDTR &= ~TIM_BDTR_MOE;         /* 立即断所有输出 */
    TIM1->CR1 &= ~TIM_CR1_CEN;
}

void TIM1_BRK_IRQHandler(void)
{
    TIM1->SR = ~TIM_SR_BIF;              /* 清刹车标志 */
    pwm_shutdown();                      /* 外部故障：安全关断 */
}
```

```c [HAL 版 · F103 TIM1]
TIM_HandleTypeDef htim1;

void TIM1_ComplementaryPWM(void)
{
    __HAL_RCC_TIM1_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();

    GPIO_InitTypeDef g = {0};
    g.Pin  = GPIO_PIN_8;  g.Mode = GPIO_MODE_AF_PP; g.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOA, &g);                      /* TIM1_CH1 */
    g.Pin  = GPIO_PIN_13;
    HAL_GPIO_Init(GPIOB, &g);                      /* TIM1_CH1N */
    g.Pin  = GPIO_PIN_12; g.Mode = GPIO_MODE_INPUT; g.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOB, &g);                      /* BKIN */

    htim1.Instance = TIM1;
    htim1.Init.Prescaler         = 0;
    htim1.Init.CounterMode       = TIM_COUNTERMODE_CENTERALIGNED1;
    htim1.Init.Period            = 3599;           /* 20 kHz @ 72MHz */
    htim1.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;  /* 影响死区单位，勿乱改 */
    htim1.Init.RepetitionCounter = 0;
    htim1.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;
    HAL_TIM_PWM_Init(&htim1);

    TIM_MasterConfigTypeDef mc = {0};
    mc.MasterOutputSource = TIM_MASTER_OK;      /* 不触发其它定时器 */
    HAL_TIMEx_MasterConfigSynchronization(&htim1, &mc);

    TIM_ClockConfigTypeDef clk = {0};
    clk.ClockSource = TIM_CLOCKSOURCE_INTERNAL;
    HAL_TIM_ConfigClockSource(&htim1, &clk);

    /* 刹车与死区配置 */
    TIM_BreakDeadTimeConfigTypeDef bd = {0};
    bd.OffStateRunMode  = TIM_OSSR_ENABLE;
    bd.OffStateIDLEMode = TIM_OSSI_ENABLE;
    bd.LockLevel        = TIM_LOCKLEVEL_OFF;
    bd.DeadTime         = 36;                    /* ≈500 ns @72MHz */
    bd.BreakState       = TIM_BREAK_ENABLE;
    bd.BreakPolarity    = TIM_BREAKPOLARITY_HIGH;
    bd.AutomaticOutput  = TIM_AUTOMATICOUTPUT_DISABLE;  /* 见下方说明 */
    HAL_TIMEx_ConfigBreakDeadTime(&htim1, &bd);

    TIM_OC_InitTypeDef oc = {0};
    oc.OCMode     = TIM_OCMODE_PWM1;
    oc.Pulse      = 1800;
    oc.OCPolarity = TIM_OCPOLARITY_HIGH;
    oc.OCNPolarity = TIM_OCNPOLARITY_HIGH;
    oc.OCFastMode = TIM_OCFAST_DISABLE;
    oc.OCIdleState = TIM_OCIDLESTATE_RESET;
    oc.OCNIdleState = TIM_OCNIDLESTATE_RESET;
    HAL_TIM_PWM_ConfigChannel(&htim1, &oc, TIM_CHANNEL_1);

    HAL_TIM_PWM_Start(&htim1, TIM_CHANNEL_1);    /* 正输出 */
    HAL_TIMEx_PWMN_Start(&htim1, TIM_CHANNEL_1); /* ★ 互补输出：不调用这行 CH1N 无输出 */
}

void pwm_set_duty(uint16_t duty)
{
    __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_1, duty);
}
```

:::

### 4.1 HAL ↔ 寄存器对照

| HAL | 寄存器 | 说明 |
|-----|--------|------|
| `HAL_TIM_PWM_Init` | `PSC/ARR/CR1` | 时基 |
| `CounterMode = CENTERALIGNED1` | `CR1.CMS = 01` | 中心对齐 |
| `ClockDivision = DIV1` | `CR1.CKD = 00` | **决定死区单位 tdt** |
| `HAL_TIM_PWM_ConfigChannel` | `CCR1/CCMR1.OC1M` | 比较模式 |
| `HAL_TIMEx_ConfigBreakDeadTime` | `BDTR` | 死区、刹车、OSSR/OSSI |
| `HAL_TIM_PWM_Start` | `CCER.CC1E` + `BDTR.MOE=1` | MOE 在这里置起 |
| `HAL_TIMEx_PWMN_Start` | `CCER.CC1NE` | 互补通道必须单独使能 |
| `MOE` 由 `BDTR.AOE` 自动置 | `BDTR.AOE` | 更新事件自动置 MOE |

::: warning 两个最常见的"没有输出"原因
1. 忘了调 `HAL_TIMEx_PWMN_Start()` → CH1N 引脚毫无波形；
2. 寄存器版忘了 `BDTR.MOE = 1` → 所有输出恒为无效电平。
这是电机控制第一章第一大坑。
:::

---

## 五、OSSR / OSSI：容易被忽略的两个位

| 位 | 含义 | 为什么重要 |
|----|------|-----------|
| **OSSR**（OffStateRunMode） | 定时器运行时，输出被 MOE 禁止后**等待下一个比较匹配**才切换到空闲电平 | 保证任何时刻都不会出现"半切换"，避免直通 |
| **OSSI**（OffStateIDLEMode） | 定时器空闲（停止）时输出进入空闲电平 | 停止后引脚状态确定，不会悬浮导致误导通 |

::: danger MOE 关断时机不对会直通
如果 MOE 在"上管正在开通"的中间被清掉，而输出直接翻转，可能让一侧瞬间导通。开 OSSR 后硬件会**等到安全时刻**再关断。电机/功率应用建议 OSSR + OSSI 都使能。
:::

---

## 六、刹车（BRK）：硬件级过流保护

BKIN 引脚上的电平触发时，硬件**立即**（不用软件、不用中断延迟）断开所有输出，并置 `SR.BIF`：

```
电流采样比较器输出 ──► BKIN (PB12)
                          │
                          ▼ 立即断输出（纳秒级）
                     保护 MOSFET
```

典型接法：采样电阻上的电压送比较器（LM393 / 运放），过阈值时 BKIN 变高。

::: tip 与软件保护配合
- **硬件刹车**处理 µs 级的直通/短路（软件来不及）；
- **软件保护**（电流 ADC + 限流算法）处理 ms 级的过载；
- 两者都要有。只靠软件保护不够安全。
:::

刹车触发后必须软件重新置 MOE 才能恢复输出：

```c
if (TIM1->SR & TIM_SR_BIF) {
    TIM1->SR = ~TIM_SR_BIF;
    /* 排查故障原因后再恢复 */
    TIM1->BDTR |= TIM_BDTR_MOE;
}
```

---

## 七、读取正交编码器（定时器编码器模式）

### 7.1 原理

TIM2/TIM3/TIM4/TIM5 支持**编码器模式**：A、B 两相信号接到 TI1/TI2，硬件自动计数并根据相位关系增减计数：

```
A ──► TI1 (PA0)          硬件解码：
B ──► TI2 (PA1)          上升/下降沿 + 相位判断 → 计数 +1 或 -1
                         → 方向在 CR1.DIR 中体现

C（可选索引脉冲）──► TI3 / TI4（用于找机械零点）
```

四种解码倍率：TI1 单边沿 / TI2 单边沿 / 双边沿 ×2 / **双边沿 ×4**（TI1F_ED 作为计数源，最常用）。

### 7.2 代码

::: code-group

```c [寄存器版 · F103 TIM2 编码器模式]
#define ENC_PP   1024        /* 每转脉冲数（编码器标称，×4 后要乘 4）*/

void TIM2_EncoderMode(void)
{
    RCC->APB1ENR |= RCC_APB1ENR_TIM2EN;
    RCC->APB2ENR |= RCC_APB2ENR_IOPAEN;

    /* PA0 = TIM2_CH1, PA1 = TIM2_CH2：输入（浮空或上拉）*/
    GPIOA->CRL &= ~(0xFFU << 0);
    GPIOA->CRL |=  (0x4U << 0)     /* PA0 输入 */
                |  (0x4U << 4);    /* PA1 输入 */

    /* 输入捕获映射：TI1→IC1(直接), TI2→IC2(直接)，双边沿计数 */
    TIM2->CCMR1 = (1U << 0)          /* CC1S = 01 : IC1 捕获 TI1 */
                | (0x1U << 2)        /* IC1PSC = 0 */
                | (0x7U << 4)        /* IC1FILTER = 1111（强滤波，抗抖动）*/
                | (1U << 8)          /* CC2S = 01 : IC2 捕获 TI2 */
                | (0x7U << 12);      /* IC2FILTER */

    TIM2->CR2 = 0;                   /* 不交换 TI1/TI2，无边沿反极 */

    /* 编码器模式 3：用 TI1F_ED（两个通道双边沿）计数 → 4 倍频 */
    TIM2->SMCR = TIM_SMCR_SMS_1 | TIM_SMCR_SMS_2;   /* SMS = 100 编码器模式3 */

    TIM2->ARR = 0xFFFF;              /* 16 位计数器，自动溢出处理正反 */
    TIM2->CNT = 0;
    TIM2->CR1 |= TIM_CR1_CEN;
}

/* 读相对位移（注意 16 位溢出回绕）*/
int16_t encoder_delta(void)
{
    static uint16_t last = 0;
    uint16_t now = TIM2->CNT;
    int16_t d = (int16_t)(now - last);   /* 有符号差，自动处理绕回 */
    last = now;
    return d;
}

int encoder_direction(void)
{
    return (TIM2->CR1 & TIM_CR1_DIR) ? -1 : +1;
}
```

```c [HAL 版 · F103 TIM2 编码器模式]
TIM_HandleTypeDef htim2;

void TIM2_EncoderMode(void)
{
    __HAL_RCC_TIM2_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();

    GPIO_InitTypeDef g = {0};
    g.Pin  = GPIO_PIN_0 | GPIO_PIN_1;
    g.Mode = GPIO_MODE_IT_RISING_FALLING;   /* 双边沿 */
    g.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(GPIOA, &g);

    htim2.Instance = TIM2;
    htim2.Init.Prescaler   = 0;
    htim2.Init.CounterMode = TIM_COUNTERMODE_UP;
    htim2.Init.Period      = 0xFFFF;
    HAL_TIM_Encoder_Init(&htim2, &(TIM_Encoder_InitTypeDef){
        .EncoderMode = TIM_ENCODERMODE_TI12,      /* 双通道双边沿 → 4 倍频 */
        .IC1Polarity = TIM_ICPOLARITY_FALLING,
        .IC1Selection = TIM_ICSELECTION_DIRECTTI,
        .IC1Prescaler = TIM_ICPSC_DIV1,
        .IC1Filter   = 15,                        /* 最大滤波 */
        .IC2Polarity = TIM_ICPOLARITY_FALLING,
        .IC2Selection = TIM_ICSELECTION_DIRECTTI,
        .IC2Prescaler = TIM_ICPSC_DIV1,
        .IC2Filter   = 15,
    });

    HAL_TIM_Encoder_Start(&htim2, TIM_CHANNEL_ALL);
}

int16_t encoder_delta(void)
{
    static uint16_t last = 0;
    uint16_t now = __HAL_TIM_GET_COUNTER(&htim2);
    int16_t d = (int16_t)(now - last);
    last = now;
    return d;
}
```

:::

::: warning 编码器计数溢出必须用"有符号差值"
`CNT` 是 16 位，反转时会绕回 0xFFFF→0。直接读 CNT 会跳变。正确做法：保存上一次值，取 `(int16_t)(now - last)`，绕回自动正确。前提：**采样周期内位移不超过 ±32767 个脉冲**。
:::

---

## 八、速度闭环：PI 控制器

### 8.1 测速方法

| 方法 | 做法 | 适用 |
|------|------|------|
| **M 法**（脉冲计数） | 固定周期 Δt 内数脉冲：`v = Δpulses / (ENC_PP × Δt)` | 中高速 |
| **T 法**（脉冲测周） | 测相邻脉冲间隔时间 | 低速（脉冲稀疏） |
| **MT 法** | 两者结合 | 全速范围，工业常用 |

低速时 M 法分辨率不够（一个周期可能只有 0~1 个脉冲），这是"低速抖、高速稳"的根本原因。

### 8.2 定周期控制环

```c
/* 控制周期 1 ms（用 TIM2 中断或 SysTick 触发）*/
#define CTRL_DT        0.001f     /* s */
#define ENC_PPR        4096.0f    /* 每转脉冲数（含 4 倍频）*/

typedef struct {
    float kp, ki;
    float integ;
    float out_min, out_max;
} pi_t;

static pi_t pi = { .kp = 0.6f, .ki = 40.0f, .integ = 0, .out_min = 0, .out_max = 3599 };

/* 目标转速（转/秒）与实际转速 */
static volatile int16_t  enc_delta;      /* 本周期脉冲增量 */

float speed_rps(void)
{
    return (float)enc_delta / ENC_PPR / CTRL_DT;
}

int speed_loop(float target_rps)
{
    float meas   = speed_rps();
    float err    = target_rps - meas;

    pi.integ += pi.ki * err * CTRL_DT;

    /* 抗积分饱和（anti-windup）：输出到限时停止积分 */
    float out = pi.kp * err + pi.integ;
    if (out > pi.out_max) { out = pi.out_max; pi.integ = pi.out_max; }
    if (out < pi.out_min) { out = pi.out_min; pi.integ = pi.out_min; }

    pwm_set_duty((uint16_t)out);
    return 0;
}

/* 每 1 ms 调用（在中断里只做采集与计算，不做打印）*/
void TIM3_IRQHandler(void)            /* 假设 TIM3 产生 1kHz 控制节拍 */
{
    TIM3->SR = ~TIM_SR_UIF;
    enc_delta = encoder_delta();      /* ★ 必须在控制周期里读，否则位移丢失 */
    speed_loop(g_target_rps);
}
```

::: danger 三个必踩的坑
1. **编码器读取必须在控制周期内**：两个控制周期之间读太慢会丢脉冲（每周期位移 > 32767 时更糟）；
2. **没有 anti-windup**：目标突变时积分饱和，输出限幅后仍继续积分 → 严重超调、恢复慢；
3. **控制周期里 printf**：串口打印几 ms，直接把控制环周期打乱，环路自激振荡。
:::

### 8.3 调参顺序（实用流程）

```
1. ki = 0，只调 kp：从小到大，直到响应快但不振荡 → 记下 kp0
2. 取 kp ≈ 0.5 × kp0（留稳定裕度）
3. 从小到大加 ki，直到稳态误差消失但不超调太多
4. 需要抑制噪声/抖动再考虑 kd（电机速度环通常不需要 kd，噪声太大）
5. 每次改动都要重新做"阶跃测试"（目标转速 0 → 1000 rpm 看响应）
```

::: tip 用串口输出而不是打印
调试闭环时把 (meas, out, err) 通过 DMA 批量发送或用 SWO/ITM 输出，波特率要足够（见 [串口](/peripherals/uart)）。更好的做法：变量存到数组，控制结束后一次性 dump，用 Python 画图。
:::

---

## 九、三相 BLDC / FOC 的扩展要点

本章的直流电机闭环是基础，三相电机在此基础上增加：

| 主题 | 关键点 |
|------|--------|
| 三路互补 PWM | TIM1 的 CH1~CH3 + CH1N~CH3N 正好驱动一个三相桥 |
| 换相 | 六步换相用换相表；FOC 用 SVPWM 调制三相占空比 |
| 电流采样 | 1~3 个采样电阻 + ADC，**注入通道**在 PWM 中心点触发（TIM 触发 ADC，见 [ADC](/peripherals/adc)） |
| 死区补偿 | 死区造成电压误差（与电流方向相关），需要在算法里补偿 |
| 位置传感器 | 霍尔（粗）/ 编码器（精）/ 无传感器（反电动势观测） |
| 保护 | BKIN 接硬件过流；软件做母线过流、堵转检测 |

::: tip 别自己从零写 FOC
ST 有 **MCSDK（Motor Control SDK）** 与 X-CUBE-MCSDK，提供 FOC 库、调参工具（ST-MCWorkbench）。学习阶段建议：先自己实现直流电机闭环理解原理，再用官方库做三相电机。
:::

---

## 十、调试与排错

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| PWM 完全没有输出 | `BDTR.MOE=0`；或 HAL 没调 `PWMN_Start` | 读 BDTR 值；示波器直接看引脚 |
| 只有正输出，互补输出没有 | `CCER.CC1NE` 未置；引脚 AF 配置错 | 查 CCER；确认 PB13 AF |
| MOSFET 发热/烧毁 | 死区太短导致直通；驱动能力不足 | 双通道示波器看两管 VGS 是否有重叠 |
| 低速抖、高速正常 | 测速分辨率不足（M 法）；死区影响明显 | 改用 T 法 / MT 法；增大控制周期 |
| 闭环振荡（自激） | kp 太大；控制周期里有耗时操作；打印阻塞 | 降 kp；把打印移出控制环 |
| 稳态误差消不掉 | ki 太小或积分被限幅卡住 | 加大 ki；检查 anti-windup |
| 目标突变后严重超调 | 积分饱和（windup） | 输出限幅时同步钳位积分项 |
| 编码器计数方向不对 | 编码器模式或 IC 极性配置 | 交换 A/B 或改 `CR2.CCDS` |
| 编码器读数跳变 | 16 位绕回未用有符号差；滤波不足 | 用 `(int16_t)(now-last)`；加大 IC FILTER |
| 上电瞬间电机猛冲一下 | 初始 CCR 未设/占空比未初始化；MOE 提前使能 | 初始化时先设 CCR=0 再置 MOE |
| 刹车频繁误触发 | BKIN 悬空或极性配错 | BKIN 加下拉/上拉确定电平 |
| F4/H7 死区时间变短 | tdt 变小（168/240 MHz），DTS 值沿用 F1 的 | 按新 f_TIM 重算 DTS |

::: tip 电机调试的第一工具是双通道示波器
调互补 PWM 一定要用**两通道同时看**上管和下管（或两个互补引脚），看：① 频率是否符合计算；② 死区是否真的存在（两段之间是否有空隙）；③ 上升/下降是否畸变（驱动不足）。只看一路等于没看。
:::

---

## 十一、安全清单（动手前必读）

```
□ 死区按 MOSFET/驱动芯片手册算过，并实测两管无重叠
□ BKIN 有确定电平（不悬空），过流保护接好
□ 上电时 CCR 初值 = 0，确认无输出后再给占空比
□ 限流/保险丝存在（调试炸管时不至于烧毁整板）
□ 电机供电与 MCU 供电分开（电机噪声不进 MCU）
□ 电机两端有续流路径（感性反峰会打穿器件）
□ 母线电容足够（电机再生能量要有去处）
□ 软件有堵转/过流检测（长时间堵转 = 大电流 = 烧毁）
```

::: danger 电机实验的电源要有电流限制
第一次跑未调好的闭环，务必用**带限流的电源**（如限到 1~2 A）。直连大电池 + 一个错误的占空比，结果是烧 MOSFET 或烧线。
:::

---

## 思考题

1. 直通（shoot-through）是怎么发生的？为什么软件切换两个 GPIO 无法可靠避免？
2. F103 上 TIM1 时钟 72 MHz，想要 300 ns 死区，DTS 大约取多少？为什么需要查 DTS 编码段？
3. `HAL_TIM_PWM_Start` 之后 CH1N 为什么还没有输出？
4. OSSR 的作用是什么？为什么功率应用建议开启？
5. 编码器模式为什么用"有符号差值"读计数？如果两次采样之间位移超过 32767 会怎样？
6. 闭环控制中断里加了一句 `printf`，环路开始振荡，原因是什么？
7. 为什么低速时 M 法测速不够用？

<details>
<summary>参考答案（点击展开）</summary>

1. 上管与下管同时导通时 VBUS 经两个 MOSFET 直接短路到 GND。软件切换受执行时间、中断延迟影响，切换瞬间存在重叠窗口；定时器硬件插入固定死区才能保证任何时刻都不重叠。
2. 300 ns / 13.9 ns ≈ 22 tdt。DTS[7:5]=0xx 段可直接表示 0~31 tdt，所以 DTS=22 即可。当所需 tdt 数 > 31 时才需要 100/101/110 段（乘 2/4/8），编码非线性所以必须查表段。
3. 互补通道需要单独使能 `CCER.CC1NE`，HAL 里对应 `HAL_TIMEx_PWMN_Start()`。
4. OSSR 让被禁止的输出等到下一个比较匹配才切到空闲电平，避免在开关过程中间强制翻转造成直通。
5. CNT 是 16 位循环计数，直接读会在绕回处跳变；有符号差值自动处理绕回。若单周期位移超过 ±32767，差值本身也会歧义（无法区分正向与反向绕回），必须缩短采样周期或扩大计数器位宽（32 位定时器如 TIM2 在 F4/H7 可 32 位）。
6. printf 耗时几 ms，使实际控制周期远大于设计周期，等效于控制器相位滞后大增，环路增益相位裕度不足而自激。
7. 低速时固定时间窗内脉冲数太少（甚至 0），量化误差占主导，测速分辨率不足。T 法测相邻脉冲间隔在低速时分辨率高。

</details>
