---
title: 定时器全解（基本/通用/高级）
outline: deep
---

# 定时器全解（基本/通用/高级）

## 学习目标

读完本章，你应该能够：

- 说清基本/通用/高级三类定时器的区别和典型用途；
- 用 PSC/ARR/CNT 算出一个定时器的溢出频率；
- 写出定时中断、PWM 输出、输入捕获的寄存器版与 HAL 版代码；
- 解释时钟源预分频与"定时器时钟 ×2"的陷阱；
- 理解编码器模式、互补输出与死区、主从触发。

---

## 一、定时器家族

STM32 定时器是**内部计数器**，根据时钟节拍自动计数，数到设定值就做某件事（产生中断、翻转引脚、触发外设），完全不用 CPU 盯着。

F103 家族（大容量）：

| 类型 | 定时器 | 位数 | 通道 | 用途 |
|------|--------|------|------|------|
| **高级** | TIM1 | 16 | 4 + 互补 | PWM/电机/死区 |
| **通用** | TIM2/3/4/5 | 16 | 4 | 通用计数/PWM/输入捕获 |
| **基本** | TIM6/7 | 16 | 无 | 时基、触发 DAC |

F407 增加了 TIM8（高级）、TIM9~14（通用）；H7 有更多且部分 32 位定时器。

> F1 的定时器挂 APB 总线：TIM1 在 APB2，TIM2~7 在 APB1。挂 APB1 的定时器时钟是 APB1×2（当 APB1 预分频≥2 时），详见 [时钟系统](/core/clocks)。

---

## 二、定时器核心：PSC / ARR / CNT

```
时钟 ──► [PSC 预分频] ──► 计数时钟 ──► [CNT 计数器] ──► 到达 ARR 溢出
```

| 寄存器 | 作用 |
|--------|------|
| **PSC** | 预分频器，把输入时钟降频（分频值 = PSC+1） |
| **ARR** | 自动重装载值，CNT 计到 ARR 就溢出/重新从 0 |
| **CNT** | 当前计数值 |

### 2.1 溢出频率公式

```
计数时钟 = 输入时钟 / (PSC + 1)
溢出频率 = 计数时钟 / (ARR + 1)
```

**例**：TIM 输入 72 MHz，PSC = 71（分频 72），ARR = 999：
- 计数时钟 = 72 MHz / 72 = 1 MHz；
- 溢出频率 = 1 MHz / 1000 = **1 kHz**（即每 1 ms 溢出一次，产生中断）。

![PWM 模式 1 时序：CNT 与 CCR 比较决定 CH1 输出](/diagrams/pwm.svg)

*上图：向上计数下 PWM 模式 1 的波形。CNT 从 0 数到 ARR(=999) 溢出并重载；CH1 在 CNT < CCR 时输出高。第一个周期 CCR=300 → 占空比 30%，第二个周期 CCR=700 → 70%。*

### 2.2 最大溢出周期

16 位定时器 ARR 最大 65535。用 1 kHz 溢出时最大周期 = 65535 ms ≈ 65.5 秒。若需要更长时间，用 32 位定时器（TIM2 在 H7 是 32 位）或软件计数器累加。

---

## 三、寄存器精讲（F103 TIM）

核心寄存器：`CR1`、`CR2`、`CNT`、`PSC`、`ARR`、`SR`、`DIER`、`CCMR1/2`、`CCER`、`CCR1~4`。

### 3.1 TIMx->CR1

```
CEN     bit0   使能计数器
UDIS    bit1   更新中断禁止（1=不产生更新事件）
URS     bit2   更新请求源选择（1=仅计数器溢出时更新）
ARPE    bit3   自动重装载预装载使能（1=新 ARR 在更新事件才生效）
CMS[1:0] bit6:5 中央对齐模式
DIR     bit4   计数方向（0=向上, 1=向下）
```

::: tip ARPE（预装载）
设置 `ARPE=1` 后，修改 ARR 不会立刻生效，要等**更新事件**才装载。这样避免在 PWM 运行中"改 ARR 改一半"造成毛刺。CubeMX/HAL 默认开。
:::

### 3.2 TIMx->DIER 中断与 DMA 使能

```
UIE    bit0   更新中断使能（溢出中断）
CC1IE  bit1   捕获/比较通道 1 中断
CC2IE  bit2   捕获/比较通道 2 中断
CC3IE  bit3   捕获/比较通道 3 中断
CC4IE  bit4   捕获/比较通道 4 中断
COMIE  bit5   换相/COM 事件中断（仅高级定时器 TIM1/TIM8）
TIE    bit6   触发事件中断
BIE    bit7   刹车中断（仅 TIM1/TIM8）
UDE    bit8   更新 DMA 请求使能（DMA 请求源 = 更新事件）
CC1DE  bit9   CC1 DMA 请求使能
CC2DE  bit10  CC2 DMA 请求使能
CC3DE  bit11  CC3 DMA 请求使能
CC4DE  bit12  CC4 DMA 请求使能
COMDE  bit13  COM DMA 请求使能（仅 TIM1/TIM8）
TDE    bit14  触发 DMA 请求使能
```

> 别把 `CC1DE`（bit9）当成"CC1 中断"——bit9 是 DMA 请求使能位，通道 2~4 的中断使能分别是 bit2~4 `CC2IE/CC3IE/CC4IE`。

### 3.3 TIMx->SR 状态

```
UIF     bit0   更新标志（溢出，读后写 0 清除）
CC1IF   bit1   CC1 捕获/比较标志
CC1OF   bit9   CC1 溢出标志（捕获丢失）
```

::: warning 标志清除
TIM 的更新标志 `UIF` 是**读后写 0** 清除（`TIM1->SR &= ~TIM_SR_UIF`）。不要用 `|=` 置位来清（那是置 1），会错误。很多中断 ISR 里第一件事就是清 UIF，再处理。
:::

### 3.4 CCMR/CCER/CCR：PWM 与捕获

- `CCMR1`：通道 1/2 模式（输出比较/PWM/输入捕获，CC1S/OC1M 等位）；
- `CCER`：通道使能 CC1E、极性 CC1P；
- `CCR1`：比较/捕获值（PWM 的占空比）。

---

## 四、代码实战

### 4.1 定时中断（每 1 ms 翻转 LED）

::: code-group

```c [寄存器版 · F103]
#include "stm32f103xb.h"

void TIM2_Init_1kHz(void)
{
    RCC->APB1ENR |= RCC_APB1ENR_TIM2EN;   /* TIM2 在 APB1 */

    /* APB1 时钟=36MHz，分频2后=72MHz 定时器时钟 → PSC=71 → 1MHz 计数 */
    TIM2->PSC = 71;        /* 分频 72，计数时钟=1MHz */
    TIM2->ARR = 999;       /* 每 999 次溢出 → 1kHz */
    TIM2->DIER |= TIM_DIER_UIE;   /* 使能更新中断 */
    TIM2->CR1  |= TIM_CR1_CEN;    /* 启动定时器 */

    NVIC_EnableIRQ(TIM2_IRQn);     /* 使能 NVIC */
}

void TIM2_IRQHandler(void)
{
    if (TIM2->SR & TIM_SR_UIF) {
        TIM2->SR &= ~TIM_SR_UIF;   /* 清溢出标志（写 0）*/
        GPIOC->BSRR = (1U << 13);  /* 翻转 PC13 LED（此处理论要读ODR，示例简写）*/
    }
}
```

```c [HAL 版 · F103]
TIM_HandleTypeDef htim2;

void TIM2_Init_1kHz(void)
{
    __HAL_RCC_TIM2_CLK_ENABLE();
    htim2.Instance = TIM2;
    htim2.Init.Prescaler = 71;         /* 计数时钟 1MHz */
    htim2.Init.CounterMode = TIM_COUNTERMODE_UP;
    htim2.Init.Period = 999;           /* 1kHz 溢出 */
    htim2.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
    HAL_TIM_Base_Init(&htim2);
    HAL_TIM_Base_Start_IT(&htim2);     /* 启动并开中断 */
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if (htim == &htim2) {
        HAL_GPIO_TogglePin(GPIOC, GPIO_PIN_13);
    }
}
```

:::

### 4.2 PWM 呼吸灯

::: code-group

```c [寄存器版 · F103]
void TIM2_PWM_Init(void)
{
    RCC->APB1ENR |= RCC_APB1ENR_TIM2EN;
    RCC->APB2ENR |= RCC_APB2ENR_IOPAEN;   /* PA1=TIM2_CH2 */

    GPIOA->CRL &= ~(0x0FU << 4);
    GPIOA->CRL |=  (0x0BU << 4);          /* PA1 复用推挽 50MHz */

    TIM2->PSC  = 71;      /* 1MHz 计数 */
    TIM2->ARR  = 100;     /* PWM 周期 100 个计数 */
    TIM2->CCR2 = 50;      /* 初始占空比 50% */
    /* 通道2 设为 PWM 模式1（OC1M=110），CC1S=00 输出 */
    TIM2->CCMR1 |= (0x6U << 12);          /* OC2M = PWM 模式1 */
    TIM2->CCER  |= TIM_CCER_CC2E;         /* 使能通道2 输出 */
    TIM2->CR1   |= TIM_CR1_ARPE | TIM_CR1_CEN;
}

void breathing_loop(void)
{
    for (int i = 0; i < 100; i++) {       /* 呼吸：占空比从 0 增到 100 */
        TIM2->CCR2 = i;
        delay_ms(10);
    }
    for (int i = 100; i > 0; i--) {       /* 再减回 0 */
        TIM2->CCR2 = i;
        delay_ms(10);
    }
}
```

```c [HAL 版 · F103]
TIM_HandleTypeDef htim2;
TIM_OC_InitTypeDef sConfig;

htim2.Instance = TIM2;
htim2.Init.Prescaler = 71;
htim2.Init.Period = 100;
HAL_TIM_PWM_Init(&htim2);

sConfig.OCMode = TIM_OCMODE_PWM1;
sConfig.Pulse  = 50;                      /* 初始占空比 */
HAL_TIM_PWM_ConfigChannel(&htim2, &sConfig, TIM_CHANNEL_2);
HAL_TIM_PWM_Start(&htim2, TIM_CHANNEL_2);

/* 运行时改占空比：*/
__HAL_TIM_SET_COMPARE(&htim2, TIM_CHANNEL_2, 70);
```

:::

> 占空比 = CCR / (ARR+1)。PWM 模式 1：CNT < CCR 输出有效电平，否则相反。

### 4.3 输入捕获测频率

用上升沿捕获测量外部信号频率：每次上升沿把 CNT 值存入 CCR，两次 CCR 之差 × 计数周期 = 周期。

```c
/* 寄存器版要点：通道1 配为输入捕获（CC1S=01），选择上升沿 */
TIM2->CCMR1 |= TIM_CCMR1_CC1S_0;      /* 输入捕获，IC1 接 TI1 */
TIM2->CCMR1 |= (0x1U << 4);           /* IC1 预分频，每次边沿都捕获 */
TIM2->CCER  |= TIM_CCER_CC1E;         /* 使能捕获 */
TIM2->DIER  |= TIM_DIER_CC1IE;        /* 捕获中断 */
```

HAL：`HAL_TIM_IC_Start_IT(&htim2, TIM_CHANNEL_1)` + `HAL_TIM_IC_CaptureCallback`。

---

## 五、高级定时器：互补输出与死区

高级定时器 TIM1 能输出**互补 PWM**（CH1 与 CH1N 反相）并插入**死区时间**（两管不同时导通），用于电机/H 桥驱动防止上下管直通短路。

```c
/* F103 TIM1 互补输出：CH1 + CH1N，插入死区 */
/* BDTR 寄存器设死区 DTG，CCER 使能 CC1NE */
TIM1->BDTR |= (uint16_t)(DTG_VALUE << 0);   /* 死区时间 */
TIM1->CCER |= TIM_CCER_CC1E | TIM_CCER_CC1NE; /* 使能 CH1 和 CH1N */
/* 注意：主输出使能 MOE */
TIM1->BDTR |= TIM_BDTR_MOE;
```

::: warning 高级定时器容易漏 MOE
TIM1 的**主输出使能位 MOE**（BDTR 寄存器）必须置 1，否则通道不会真正输出。这是高级定时器和通用定时器一个很大的差别。
:::

---

## 六、编码器模式

通用定时器可工作在**编码器接口模式**，直接对旋转编码器/电机 AB 相信号计数，自动得到方向与位置。

```c
/* F103 TIM2 编码器模式（CH1=TI1, CH2=TI2）*/
TIM2->SMCR |= TIM_SMCR_SMS_0 | TIM_SMCR_SMS_1;  /* SMS=3 编码器 */
TIM2->CCMR1 |= TIM_CCMR1_CC1S_0 | TIM_CCMR1_CC2S_0; /* IC 接 TI1/TI2 */
TIM2->ARR = 0xFFFF;
TIM2->CR1 |= TIM_CR1_CEN;
/* 之后读 TIM2->CNT 就是计数值（可正可负方向）*/
```

HAL：`HAL_TIM_Encoder_Start(&htim, TIM_CHANNEL_ALL)`。

---

## 七、从模式与主从触发（TRGO）

定时器可做"从"定时器，被其它定时器/信号触发；也可做"主"定时器，通过 **TRGO** 触发 ADC 采样或 DAC 输出，实现**精准的时序同步**（如"每个 PWM 周期触发一次 ADC"）。

```c
/* F103 TIM1 更新事件 → TRGO，触发 ADC1 */
TIM1->CR2 |= TIM_CR2_MMS_1;           /* MMS=更新事件输出到 TRGO */
/* ADC 侧 CR2 的 EXTSEL 选 TRGO（见 ADC 章节）*/
```

> 定时器主从触发是高阶但非常强大的能力，配合 ADC 可实现"零相位延迟"的同步采样。

---

## 八、调试与排错

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| 定时频率是预期一半 | 漏了 APB 预分频≥2 时定时器×2 | 重算挂 APB1 的定时器时钟 |
| 中断不进 | 三层使能缺一 / 没开 CEN | 检查 DIER/NVIC/CR1.CEN |
| PWM 不出波 | 高级定时器没置 MOE | TIM1 要 BDTR.MOE=1 |
| 占空比不对 | 模式/极性设错 | 查 PWM1/2 与 CCER 极性 |
| 波形有毛刺 | 改 ARR 时未开 ARPE | 设 ARPE=1，更新事件才装载 |
| 频率不准 | PSC/ARR 算错或输入时钟错 | 核对 PSC/ARR/输入时钟 |

---

## 思考题

1. TIM 输入 72 MHz，PSC=71，ARR=999，溢出频率多少？若要把周期改成 100 μs，ARR 设多少？
2. 为什么 TIM1 要置 MOE 才输出，而 TIM2 不用？
3. ARPE 位有什么作用？不设会有什么问题？
4. 输入捕获怎么测量一个脉冲的占空比？
5. 定时器的"×2"规则是什么？在什么条件下生效？

<details>
<summary>参考答案（点击展开）</summary>

1. 计数时钟=72MHz/72=1MHz，溢出=1MHz/1000=1kHz。周期 100μs（=10kHz）时 ARR=1MHz/10kHz-1=99。
2. 高级定时器（TIM1）有互补输出和主输出使能 MOE 保护机制；通用定时器（TIM2）无互补输出，直接用 CEN 启动即可输出。
3. ARPE=1 时修改 ARR 等到更新事件才装载，避免 PWM 运行中改周期产生毛刺/跳变。不设则立即生效，可能出现占空比突变。
4. 用两个通道或同一通道交替捕获上升沿与下降沿，记录两次 CCR 值；周期=两上升沿差，高电平时间=上升沿到下降沿差，占空比=高/周期。
5. 当 APB 预分频≥2 时，定时器时钟 = APB×2。因为预分频后 APB 上的定时器需要更高时钟，硬件自动×2 补偿。若 APB 不分频（=1），定时器时钟=PCLK。

</details>
