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

## 七、调试与排错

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
