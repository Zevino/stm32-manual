---
title: ADC 模数转换
outline: deep
---

# ADC 模数转换

## 学习目标

读完本章，你应该能够：

- 解释逐次逼近（SAR）ADC 的原理；
- 说清 F103/F407/H7 的 ADC 数量与分辨率差异；
- 配置单通道单次采集和多通道 DMA 连续采集；
- 计算采样时间与 ADC 时钟约束；
- 使用内部温度传感器和 VREFINT 校准。

---

## 一、ADC 原理

**ADC（Analog-to-Digital Converter，模数转换器）** 把模拟电压量转换成数字值。STM32 用**逐次逼近（SAR）** 结构：

```
Vin ──► [采样保持] ──► 比较器 ──► 逐步逼近寄存器 → 数字输出
        Vref ──────────► DAC
```

- 12 位分辨率 → 输出 0~4095；
- 满量程 0~3.3V（取决于 VREF+）→ 1 LSB = 3.3V / 4096 ≈ 0.8 mV；
- 数字值 = Vin / VREF × 4096。

## 二、F103 的 ADC 概览

F103 有 **2 个 ADC**（ADC1/ADC2），12 位，可独立或双模式。

| 特性 | F103 | F407 | H743 |
|------|------|------|------|
| ADC 数量 | 2 | 3 | 3 |
| 分辨率 | 12 位 | 12 位 | 16 位（可配 8/10/12/14/16） |
| 通道数 | 16（ADC1）+ 8 | 19 | 多 |
| 转换时钟最大 | 14 MHz | 36 MHz | 可配 |
| 温度传感器 | 有 | 有 | 有 |

## 三、采样时间与时钟约束

ADC 转换时间 = **采样时间 + 12.5 个 ADC 时钟**。

```
F103：ADC 时钟 ≤ 14 MHz（APB2=72MHz 需分频 ≥6，见 CFGR.ADCPRE）
采样周期可配 1.5/7.5/13.5/28.5/41.5/55.5/71.5/239.5 个周期
```

**例**：APB2=72MHz，ADCPRE=8 分频 → ADC 时钟 9MHz，采样 28.5 周期：
- 转换时间 = (28.5 + 12.5) / 9MHz ≈ 4.56 μs

::: warning ADC 时钟超限
若 ADCCLK > 14 MHz（F103），转换结果**不稳定/错误**。高采样率需求要用更高的 ADC 时钟（F4 更大），或分频得当时钟够低。
:::

## 四、寄存器精讲

### 4.1 关键寄存器

| 寄存器 | 作用 |
|--------|------|
| `CR1` | 扫描模式、分辨率、注入通道等 |
| `CR2` | 使能 ADON、转换触发、DMA、校准 CAL |
| `SQR1~3` | 规则序列（转换顺序和通道） |
| `JSQR` | 注入序列 |
| `DR` | 规则转换结果 |
| `CCR` | 多 ADC 模式 |

### 4.2 关键位

```
CR2.ADON   使能 ADC
CR2.CONT   连续转换（1=连续）
CR2.CAL    校准启动
CR2.EXTSEL 外部触发选择
CR2.DMA    DMA 使能
CR2.SWSTART 软件触发转换
SQR1.LEN   序列长度
```

---

## 五、代码实战

### 5.1 单通道单次采集

::: code-group

```c [寄存器版 · F103]
#include "stm32f103xb.h"

void ADC1_Init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_ADC1EN;
    RCC->APB2ENR |= RCC_APB2ENR_IOPAEN;

    /* PA1 = ADC1_IN1 模拟输入 */
    GPIOA->CRL &= ~(0x0FU << 4);
    GPIOA->CRL |=  (0x0U << 4);          /* CNF=00,MODE=00 模拟输入 */

    /* ADC 时钟分频：ADCPRE=2 → 分频6 → 72/6=12MHz（≤14MHz）*/
    RCC->CFGR |= (0x2U << 14);           /* ADCPRE = 2（DIV6）*/

    /* 采样时间 28.5 周期（SMP1 位，通道1）*/
    ADC1->SMPR2 |= (0x7U << 3);          /* SMP1=111 → 239.5 周期（保守）*/
    /* 规则序列长度=1，通道1 */
    ADC1->SQR1  &= ~(0xFU << 20);        /* LEN=0 → 1 次转换 */
    ADC1->SQR3  |= (0x1U << 0);          /* 第1个转换 = 通道1 */

    ADC1->CR2 |= ADC_CR2_ADON;           /* 使能 ADC */
    /* 启动校准 */
    ADC1->CR2 |= ADC_CR2_CAL;
    while (ADC1->CR2 & ADC_CR2_CAL) { }  /* 等校准完成 */
}

uint16_t adc_read(void)
{
    ADC1->CR2 |= ADC_CR2_ADON;           /* 再次上电（或保持）*/
    ADC1->CR2 |= ADC_CR2_SWSTART;        /* 软件触发转换 */
    while (!(ADC1->SR & ADC_SR_EOC)) { } /* 等转换完成 */
    return (uint16_t)ADC1->DR;           /* 读结果 */
}
```

```c [HAL 版 · F103]
ADC_HandleTypeDef hadc1;

hadc1.Instance = ADC1;
hadc1.Init.ClockPrescaler = ADC_CLOCK_SYNC_PCLK_DIV6;   /* 12MHz */
hadc1.Init.Resolution = ADC_RESOLUTION_12B;
hadc1.Init.ScanConvMode = ADC_SCAN_DISABLE;
hadc1.Init.ContinuousConvMode = DISABLE;
hadc1.Init.ExternalTrigConv = ADC_SOFTWARE_START;
HAL_ADC_Init(&hadc1);

ADC_ChannelConfTypeDef s;
s.Channel = ADC_CHANNEL_1;
s.SamplingTime = ADC_SAMPLETIME_239CYCLES_5;
HAL_ADC_ConfigChannel(&hadc1, &s);

HAL_ADC_Start(&hadc1);
HAL_ADC_PollForConversion(&hadc1, 100);
uint16_t v = HAL_ADC_GetValue(&hadc1);
```

:::

### 5.2 多通道 DMA 连续采集

采集多个通道并持续更新，用 DMA + 循环模式：

::: code-group

```c [寄存器版 · F103]
volatile uint16_t adc_vals[3];   /* 3 通道结果 */

void ADC1_MultiDMA_Init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_ADC1EN;
    RCC->APB2ENR |= RCC_APB2ENR_IOPAEN;
    RCC->AHBENR  |= RCC_AHBENR_DMA1EN;

    GPIOA->CRL = 0x00000000;        /* PA0~PA7 全部模拟输入 */

    RCC->CFGR |= (0x2U << 14);      /* ADC 12MHz */

    /* 3 通道：通道0/1/2 */
    ADC1->SQR1 &= ~(0xFU << 20);
    ADC1->SQR1 |= (0x2U << 20);     /* LEN=2 → 3 次转换 */
    ADC1->SQR3 = (0x0U) | (0x1U<<5) | (0x2U<<10);  /* 顺序 0,1,2 */
    ADC1->SMPR2 = 0xFFFFFFFF;       /* 全 239.5 周期（可细分）*/

    /* DMA1_Channel1 搬运 ADC1->DR → adc_vals */
    DMA1_Channel1->CPAR  = (uint32_t)&ADC1->DR;
    DMA1_Channel1->CMAR  = (uint32_t)adc_vals;
    DMA1_Channel1->CNDTR = 3;
    DMA1_Channel1->CCR   = DMA_CCR_MINC | DMA_CCR_CIRC | DMA_CCR_PSIZE_16 | DMA_CCR_MSIZE_16 | DMA_CCR_EN;
    ADC1->CR2 |= ADC_CR2_DMA;       /* 使能 DMA */

    ADC1->CR2 |= ADC_CR2_ADON;
    ADC1->CR2 |= ADC_CR2_CAL;
    while (ADC1->CR2 & ADC_CR2_CAL) { }
    ADC1->CR2 |= ADC_CR2_CONT | ADC_CR2_SWSTART;  /* 连续+触发 */
}
```

```c [HAL 版 · F103]
ADC_HandleTypeDef hadc1;

hadc1.Init.ScanConvMode = ADC_SCAN_ENABLE;   /* 多通道扫描 */
hadc1.Init.ContinuousConvMode = ENABLE;
hadc1.Init.NbrOfConversion = 3;
HAL_ADC_Init(&hadc1);
/* 配置 3 个通道：0,1,2 */
HAL_ADC_ConfigChannel(&hadc1, &(ADC_ChannelConfTypeDef){ADC_CHANNEL_0,0,ADC_SAMPLETIME_239CYCLES_5,0});
HAL_ADC_ConfigChannel(&hadc1, &(ADC_ChannelConfTypeDef){ADC_CHANNEL_1,1,ADC_SAMPLETIME_239CYCLES_5,0});
HAL_ADC_ConfigChannel(&hadc1, &(ADC_ChannelConfTypeDef){ADC_CHANNEL_2,2,ADC_SAMPLETIME_239CYCLES_5,0});
HAL_ADC_Start_DMA(&hadc1, (uint32_t*)adc_vals, 3);
```

:::

---

## 六、内部温度传感器与 VREFINT

### 6.1 温度传感器

F103 有内部温度传感器（接 ADC 通道 16），转换电压 → 温度：

```c
/* 使能温度传感器（CR2.TSWTRE）*/
ADC1->CR2 |= ADC_CR2_TSVREFE;
/* 读通道16 得到 TSAD_val（约 mV 级）*/
/* 实际温度：T = (V25 - TSAD_val) / Avg_Slope + 25
   V25≈1430mV, Avg_Slope≈4.3mV/°C（见数据手册校准值）*/
```

### 6.2 VREFINT 测电源电压

VREFINT（通道 17）输出约 1.2V 内部参考，可反推 VDD：

```c
/* 读通道17 得到 VREFINT */
float vdd = 3.3f * 4095.0f / (float)vrefint_raw;  /* 比例换算 */
```

> 温度传感器和 VREFINT 的**出厂校准值**存在 Flash 特定地址，HAL 有 `HAL_GetTSensorValue`/`HAL_GetVoltageValue` 等封装。

---

## 七、F407 的 ADC：差异与校准

F4 的 ADC 比 F1 强不少，移植时这几处必须处理：

| 项目 | F103 | F407 | H743 |
|------|------|------|------|
| 分辨率 | 12 位 | 12 位 | **可达 16 位** |
| ADC 时钟上限 | 14 MHz | **72 MHz** | 80 MHz（随时钟域） |
| 采样时间选项 | 1.5 / 7.5 / 13.5 / 28.5 / 41.5 / 55.5 / 71.5 / 239.5 | 3 / 15 / 28 / 56 / 84 / 112 / 144 / 480 | 1~1023（范围更大） |
| 独立 ADC 数 | 1（双注入可用） | **3** | 3 |
| 注入模式 | 有（JSQR） | 有（JSQR，已弱化） | **取消注入模式**，改用规则序列 + 外部触发 |
| 硬件校准 | 无 | **有（ADC_CALIB）** | 有（多步线性校准） |
| DMA 方式 | 通道（固定映射） | **流 + 通道** | AXI DMA + Master DMA，需考虑 Cache |

### 7.1 F4 的硬件校准（不可省略）

F4 的 ADC 出厂存在偏移，**上电后必须校准**，否则读数系统性偏差：

```c
/* F407：每个 ADC 单独校准（ADC时钟已使能、ADC已上电、等待若干周期后执行）*/
HAL_ADCEx_Calibration_Start(&hadc1);          /* 单端校准 */
/* 寄存器版 */
ADC1->CR   |= ADC_CR_ADEN;                    /* 使能 */
while (!(ADC1->LSR & ADC_LSR_READY)) { }      /* 等待就绪 */
ADC1->CR   |= ADC_CR_ADCAL;                   /* 启动校准 */
while (ADC1->CR & ADC_CR_ADCAL) { }           /* 等校准完成 */
```

::: warning 忘记校准的典型症状
读数总是比实际高/低固定几十 LSB，换通道偏移还不一样。很多人以为是"信号源问题"，其实是没校准。F4 校准需要 ADC 时钟运行且耗时约 20~40 µs（12 位）。
:::

### 7.2 三 ADC 并行（同步模式）

F4 可让 ADC1/2/3 **同时**转换同一时刻的三个信号，用于三相电流采样：

```c
/* ADC1 触发，ADC2/3 跟随；三个结果分别进各自 DMA 缓冲区 */
hadc1.Init.Mode = ADC_MODE_ADC;               /* 主 ADC */
hadc1.Init.MultiChannelSampling = ADC_SCAN_ONCE_CPL_HIGH;  /* 与 ADC2 组合 */
HAL_ADCEx_MultiModeConfigChannel(&hadc1, &mm);
/* 读 ADC1->DR 时，DR[31:20]=ADC1，DR[19:8]=ADC2 */
```

---

## 八、H743 的 16 位 ADC 与过采样

H7 的 ADC 支持最高 16 位分辨率，但**不是简单地"16 位一次搞定"**，而是靠**硬件过采样**把 12 位物理精度提升到 16 位有效。

### 8.1 过采样原理

硬件连续采样 N 次并累加，然后自动移位输出，等效于把噪声平均、分辨率提升：

```
过采样倍数 OS = 2^n   （n = 0..10）
每次多 1 位分辨率，噪声约需降低 √2 倍以上才真正有效

12 位 + OS=16（4 次移位）→ 16 位输出
```

::: tip 过采样不是免费精度
物理 ADC 的 INL/DNL、噪声、参考电压误差不会因为过采样消失。过采样主要抑制**随机噪声**，能提升有效位数（ENOB）接近但不超过物理极限。想拿到真正 16 位精度，还要：低噪声基准、干净的模拟布局、低速信号源。
:::

### 8.2 配置要点（H7 与 F1/F4 的最大结构差异）

```c
/* H743：ADC 在 APB1（PERAM 时钟域），先确认 ADC 时钟源（RCC_CDCCIPR / RCC_D2CCIP2R）*/
hadc1.Init.Resolution     = ADC_RESOLUTION_16B;
hadc1.Init.OversamplingMode = ENABLE;
hadc1.Init.Oversampling.Ratio        = ADC_OVERSAMPLING_RATIO_16;  /* 16 倍 */
hadc1.Init.Oversampling.RightBitShift = ADC_RIGHTBITSHIFT_4;       /* 右移 4 位 */
hadc1.Init.Oversampling.Timeout      = ADC_TIMEOUT_256_ADC_CLOCK;
hadc1.Init.Oversampling.NumberOfConversion = ADC_OVERSAMPLING_CONV_NONE; /* 连续 */
hadc1.Init.ContinuousConvMode = ENABLE;
hadc1.Init.LowPowerAutoWait   = DISABLE;
```

寄存器版对应位置：`ADC_CTER`（过采样比率）、`ADC_CIER`/`ADC_CFGR1` 的 `OVRS`、`DEC`（输出格式）等位——**H7 的 ADC 寄存器布局与 F1/F4 完全不同**，务必按 RM0439 对照。

::: warning 注入模式在 H7 消失了
F1/F4 的"注入通道（JSQR）"在 H7 上**不存在**。原来用注入做"PWM 中心点精确采样"的做法，在 H7 上改为：**规则序列 + 外部触发（TIM TRGO）+ 单次转换**，或用 DFSDM。迁移时必须重设计采样触发方案（见 [代码迁移](/compare/migration)）。
:::

### 8.3 H7 的 ADC + DMA 与 Cache 一致性

H7 的 DMA 缓冲区若在 cacheable 区域，会出现"读到旧数据"：

```c
/* 方案一：缓冲区放 non-cacheable 区（MPU 配置）*/
__attribute__((section(".noncacheable_buffered"))) uint16_t adc_buf[256];

/* 方案二：接收前手动失效对应 cache line（地址要按 32 字节对齐）*/
SCB_InvalidateDCache_by_Addr((uint32_t*)adc_buf, sizeof(adc_buf));
```

详见 [Cache、MPU 与内存保护](/core/cache-mpu)。

---

## 九、提高采样精度的实用清单

```
□ ADC 时钟不超过该系列上限（F103 14MHz / F407 72MHz）
□ F4/H7 上电后执行硬件校准
□ 采样时间按信号源阻抗选（阻抗高 → 采样时间长）
□ VDDA 干净：单独滤波、远离数字回流路径
□ 模拟地与数字地单点连接，ADC 地引脚就近打孔到地平面
□ 采样引脚走线短，下方铺地，避免跨越数字高速线
□ 需要高精度：过采样 + 软件平均（H7 硬件过采样 / F1 多次采样求平均）
□ 多通道扫描时注意"第一个通道偏慢"（采样保持未建立），可丢弃首个样本
□ 外部信号加 RC 低通（截止频率 ≥ 2~5 倍信号带宽）
□ 用 VREFINT 反推实际 VDD，用实测 VDD 而不是 3.3 常数换算
```

最后一项很实用：

```c
/* 用出厂 VREFINT（典型 1.2V，见数据手册范围 1.14~1.31V）校准换算 */
float vdd_actual = (VREFINT_CAL_mV * 4096.0f) / vrefint_raw;   /* 实测 VDD */
float vin = raw * vdd_actual / 4096.0f;                        /* 用实测 VDD 换算 */
```

::: tip 为什么这条能救精度
如果实际 VDD 是 3.24V 而你按 3.30V 换算，所有读数系统性偏高 **1.8%**。用 VREFINT 在线校准可以直接消掉这个误差。
:::

---

## 十、调试与排错

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| 读数恒 0 | 引脚没配模拟输入 | PAx CRL/CRH 设 CNF=00 |
| 读数恒 4095（满量程） | 输入悬空/引脚接 VREF+ | 检查输入源、VREF+ 接法 |
| 读数乱跳 | VDDA 脏 / 采样时间短 / 无去耦 | 采样时间调大、查电源 |
| 与理论值差一截 | VREF 不对 / 输入阻抗过大 | 查参考电压、信号源阻抗 |
| 读数错乱 | ADC 时钟超限 | 分频让 ADCCLK ≤14MHz（F103） |
| 多通道错位 | 序列设置错 | 核对 SQR 顺序与通道号 |

---

## 思考题

1. F103 的 ADC 时钟为什么不能超过 14 MHz？
2. 采样时间 239.5 周期和 1.5 周期，读数哪个更稳？为什么？
3. 连续采集多个通道，为什么常配 DMA + 循环模式？
4. 怎么用 VREFINT 测出 VDD 电压？
5. 温度传感器的读数如何转成摄氏度？

<details>
<summary>参考答案（点击展开）</summary>

1. 因为 F103 内部 ADC 电路设计最大工作时钟 14 MHz，超过会转换错误。
2. 采样时间越长，采样保持电容充电越充分，读数越稳（尤其高阻抗信号源）。短采样快但可能欠采样。
3. DMA 在转换完成自动搬运到数组，循环模式让地址环绕，CPU 不用干预即可持续采样，适合连续采集。
4. VREFINT 是已知约 1.2V 的内部参考，读通道 17 得到计数，按 VDD = VREFINT_ref × 4096 / raw 反推。
5. 读通道 16 电压，套公式 T = (V25 - Vraw) / AvgSlope + 25，其中 V25 和 AvgSlope 取数据手册出厂校准值。

</details>
