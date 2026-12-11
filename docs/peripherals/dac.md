---
title: DAC 数模转换
outline: deep
---

# DAC 数模转换

## 学习目标

读完本章，你应该能够：

- 说清 F103 无 DAC、F407 双 12 位 DAC、H7 四 DAC 的差异；
- 解释 DAC 的输出缓冲器与驱动能力；
- 配置输出一个固定电压；
- 用 DMA + 定时器生成正弦波；
- 理解三角波/噪声生成模式。

---

## 一、DAC 是什么

**DAC（Digital-to-Analog Converter，数模转换器）** 把数字量转换成模拟电压。它是 ADC 的逆操作。

| 系列 | DAC 数量 | 分辨率 |
|------|---------|--------|
| **F103** | **无**（大多数型号） | — |
| **F407** | 2 个 | 12 位 |
| **H743** | 4 个（部分型号 2 个） | 12 位 |

::: warning F103 没有 DAC
F103C8 等大多数 F1 型号**没有 DAC 外设**。若需模拟输出，用 PWM + 低通滤波（RC）近似，或用外部 DAC 芯片。F1 里带 DAC 的型号很少（且功能受限）。本手册 DAC 代码以 F407 为主。
:::

## 二、输出缓冲器与驱动能力

- **无缓冲输出**：输出阻抗高，带载能力弱，电压会受负载影响；
- **有缓冲输出（OB）**：输出阻抗低，能驱动负载，但非线性略增（两端会压缩）。

F407 每个 DAC 输出可选缓冲。通常**开启缓冲**以获得稳定输出。

## 三、触发源

DAC 更新输出可由：

1. **软件触发**：直接写数据寄存器，立刻更新；
2. **定时器 TRGO 触发**：每个 PWM 周期自动更新，配合 DMA 生成正弦波；
3. 其它外部触发。

## 四、寄存器精讲

| 寄存器 | 作用 |
|--------|------|
| `CR` | 使能、输出缓冲、触发选择 |
| `DHR12R1` | 通道1 12 位右对齐数据寄存器 |
| `DHR12R2` | 通道2 12 位右对齐 |
| `DHR12RD` | 双通道 12 位 |
| `OR` | 参考电压/其它 |

## 五、代码实战

### 5.1 输出固定电压

::: code-group

```c [寄存器版 · F407]
#include "stm32f407xx.h"

void DAC_Init(void)
{
    RCC->APB1ENR |= RCC_APB1ENR_DACEN;

    /* PA4 = DAC_OUT1 */
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN;
    GPIOA->MODER |= (0x3U << (4*2));   /* PA4 模拟模式 */
    GPIOA->MODER |= (0x3U << (5*2));   /* PA5 模拟模式 */

    DAC->CR |= DAC_CR_EN1;             /* 使能 DAC1 */
    /* 可选：使能输出缓冲 BOFF1=0 */
    DAC->CR &= ~DAC_CR_BOFF1;
}

void dac_set_voltage(float volts)
{
    /* 满量程 3.3V，12 位 */
    uint16_t val = (uint16_t)(volts / 3.3f * 4095);
    DAC->DHR12R1 = val;                /* 软件触发，立即更新 */
}
```

```c [HAL 版 · F407]
DAC_HandleTypeDef hdac;
DAC_ChannelConfTypeDef sConfig;

__HAL_RCC_DAC_CLK_ENABLE();
hdac.Instance = DAC;
HAL_DAC_Init(&hdac);

sConfig.DAC_SampleAndHold = DAC_SAMPLEANDHOLD_DISABLE;
sConfig.DAC_Trigger = DAC_TRIGGER_NONE;
sConfig.DAC_OutputBuffer = DAC_OUTPUTBUFFER_ENABLE;
HAL_DAC_ConfigChannel(&hdac, &sConfig, DAC_CHANNEL_1);
HAL_DAC_Start(&hdac, DAC_CHANNEL_1);

HAL_DAC_SetValue(&hdac, DAC_CHANNEL_1, DAC_ALIGN_12B_R, 2048); /* 1.65V */
```

:::

### 5.2 正弦波：DMA + 定时器触发

用定时器 TRGO 触发 DAC 更新，DMA 从查找表循环搬运，得到正弦波。

::: code-group

```c [寄存器版 · F407]
#define LUT_SIZE 256
static const uint16_t sin_lut[LUT_SIZE];  /* 预计算的正弦表 */

void DAC_SineWave_Init(void)
{
    /* 1. DAC 使能（同上）*/
    RCC->APB1ENR |= RCC_APB1ENR_DACEN | RCC_APB1ENR_TIM2EN;
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN | RCC_AHB1ENR_DMA1EN;

    /* 2. TIM2 更新事件 → TRGO 触发 DAC */
    TIM2->PSC = 71;                  /* 1MHz */
    TIM2->ARR = LUT_SIZE - 1;        /* 每个 LUT 值对应一个更新事件 */
    TIM2->CR2 |= TIM_CR2_MMS_1;      /* MMS=更新 → TRGO */

    /* 3. DAC 通道1 定时器触发 */
    DAC->CR = DAC_CR_EN1 | DAC_CR_TEN1 | DAC_CR_TSEL1_0; /* TSEL 选 TIM2 */

    /* 4. DMA1 搬运 sin_lut → DAC->DHR12R1，循环模式 */
    DMA1_Stream6->PAR  = (uint32_t)&DAC->DHR12R1;
    DMA1_Stream6->M0AR = (uint32_t)sin_lut;
    DMA1_Stream6->NDTR = LUT_SIZE;
    DMA1_Stream6->CR   = DMA_MEMORY_TO_PERIPH | DMA_PINC_DISABLE
                       | DMA_MINC_ENABLE | DMA_CIRCULAR | DMA_PSIZE_HALFWORD | DMA_MSIZE_HALFWORD;
    DMA1_Stream6->CR  |= DMA_SxCR_EN;
    DAC->CR |= DAC_CR_DMAEN1;        /* 使能 DAC DMA */

    TIM2->CR1 |= TIM_CR1_CEN;        /* 启动定时器 */
}
```

```c [HAL 版 · F407]
/* 配好 DAC 通道触发 = TIM2，再：*/
HAL_DAC_Start_DMA(&hdac, DAC_CHANNEL_1, (uint32_t*)sin_lut, LUT_SIZE, DAC_ALIGN_12B_R);
/* 定时器配置为触发源，启动 */
HAL_TIM_Base_Start(&htim2);
```

:::

> 正弦波频率 = 定时器更新频率 / LUT_SIZE。调节定时器 PSC/ARR 改变频率，改 LUT 决定波形。

---

## 六、三角波与噪声模式

- DAC 可内置**三角波生成**：设置 MAMP（幅值），DAC 自动在 0~MAMP 间锯齿/三角摆动；
- 噪声生成：伪随机噪声输出，用于音频抖动等。

```c
/* 三角波：CR 的 WAVE 位 + MAMP */
DAC->CR |= DAC_CR_WAVE1_0;        /* 三角波模式 */
DAC->CR |= (7U << 8);             /* MAMP 幅值 */
```

---

## 七、调试与排错

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| 输出恒 0 | 没使能 EN1 / 引脚没配模拟 | 检查 CR 与 GPIO 模式 |
| 输出被压缩 | 缓冲非线性 | 看是否可接受或换无缓冲 |
| 正弦波不平滑 | LUT 太小 / 触发太快 | 增大 LUT、降触发频率 |
| 波形频率不对 | ARR/分频错 | 核对定时器频率 |
| 波形有台阶 | 缓冲 vs 无缓冲输出阻抗 | 加 RC 滤波 |

---

## 思考题

1. F103 有没有 DAC？没有的话怎么办？
2. 为什么要开输出缓冲？
3. 正弦波频率由什么决定？怎么改？
4. 三角波和正弦波生成方式有何不同？
5. DAC 触发源为什么常用定时器而不是软件？

<details>
<summary>参考答案（点击展开）</summary>

1. F103 大多没有 DAC。可用 PWM+RC 低通滤波近似模拟输出，或加外部 DAC 芯片。
2. 缓冲后输出阻抗低，能驱动负载、电压稳定；不缓冲输出阻抗高，带载能力差。
3. 频率 = 定时器触发频率 / LUT_SIZE。改定时器 PSC/ARR 或 LUT 长度。
4. 三角波是 DAC 硬件自动在 0~MAMP 间摆动（WAVE 位）；正弦波需查表 + DMA 逐步输出 LUT 值。
5. 定时器触发让更新间隔精确恒定，配合 DMA 可无 CPU 参与持续输出周期波形，频率可控且稳定。

</details>
