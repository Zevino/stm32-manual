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
| ADC 数量 | 2（ADC1/ADC2） | 3（ADC1/2/3） | 3（ADC1/2/3，ADC1/2 同一公共块） |
| 分辨率 | 12 位固定 | 12 位（可配 12/10/8/6） | 16 位原生（可配 16/14/12/10/8） |
| 通道数 | 16 外部 + 2 内部（温度、VREFINT） | 16 外部 + 3 内部（温度、VREFINT、VBAT） | 16 外部 + 4 内部（各型号略有差异） |
| 转换时钟最大 | 14 MHz | 36 MHz | 36 MHz（BOOST=1）/ 20 MHz（BOOST=0） |
| 温度传感器 | 有（通道 16） | 有 | 有 |

## 三、采样时间与时钟约束

ADC 转换时间 = **采样时间 + 转换周期**（都以 ADC 时钟计）。转换周期随系列和分辨率不同：

| 系列 | 12 位 | 10 位 | 8 位 | 6 位 | 16 位 | 14 位 |
|------|------|------|------|------|------|------|
| F103 | 12.5 | — | — | — | — | — |
| F407/F7 | 12 | 10 | 8 | 6 | — | — |
| H743 | 6.5 | 5.5 | 4.5 | — | 8.5 | 7.5 |

（F103 手册写 12.5 个周期；F4 手册写整数 12/10/8/6 个周期，只是取整说法，差半个周期。）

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

F103 的 ADC 只有 `CR1/CR2`、`SMPR1/2`、`SQR1/2/3`、`JSQR`、`JDR1~4`、`DR` 这几组寄存器；**F103 没有 `ADC_CCR`**（那是 F4/H7 的公共寄存器），双 ADC 模式在 `CR1.DUALMOD[19:15]` 里配。

| 寄存器（F103） | 作用 |
|--------|------|
| `CR1` | 扫描模式 `SCAN`、双 ADC 模式 `DUALMOD[19:15]`、注入通道长度 `JL`、间断模式 |
| `CR2` | 使能 `ADON`、连续 `CONT`、校准 `CAL/RSTCAL`、触发 `EXTSEL/EXTTRIG/SWSTART`、DMA 使能 |
| `SMPR1/2` | 通道 10~17（SMPR1）/ 通道 0~9（SMPR2）的采样时间，每通道 3 位 |
| `SQR1~3` | 规则序列（`L[23:20]` 序列长度、`SQ1~SQ16` 通道号） |
| `JSQR` | 注入序列（最多 4 个，结果在 `JDR1~4`） |
| `DR` | 规则转换结果（16 位，右对齐/左对齐由 `CR2.ALIGN` 选） |

### 4.2 关键位

```
CR2.ADON     bit0   使能 ADC（首次写 1 上电唤醒，等 tSTAB 约 1 µs）
CR2.CONT     bit1   连续转换（1=连续）
CR2.CAL      bit2   启动校准（硬件完成后自动清 0）
CR2.RSTCAL   bit3   复位校准寄存器（清零校准系数）
CR2.DMA      bit8   DMA 使能
CR2.ALIGN    bit11  数据对齐（0=右对齐，1=左对齐）
CR2.EXTSEL   bit19:17 规则组外部触发源选择
CR2.EXTTRIG  bit20  允许外部触发规则组
CR2.SWSTART  bit22  软件触发规则组转换
SQR1.L[3:0]  bit23:20 规则序列长度（L = 转换个数 − 1）
```

::: warning SWSTART 不是"置 1 就转"
F103 的 `SWSTART` 只在 `EXTSEL = 111`（软件触发源）且 `EXTTRIG = 1` 时才被接受。复位后 `EXTSEL = 000`（TIM1_CC1），此时只写 `SWSTART` 不会启动任何转换——这是手写寄存器版最常见的"程序卡在等 EOC"原因。HAL 的 `ADC_SOFTWARE_START` 宏值就是 `EXTSEL=111`（`ADC_CR2_EXTSEL` 三位全 1），`HAL_ADC_Start()` 内部再补 `EXTTRIG`。
:::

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

    /* 采样时间 239.5 周期（SMPR2 的 SMP1[5:3] = 111，通道1）*/
    ADC1->SMPR2 |= (0x7U << 3);
    /* 规则序列长度=1，通道1 */
    ADC1->SQR1  &= ~(0xFU << 20);        /* LEN=0 → 1 次转换 */
    ADC1->SQR3  |= (0x1U << 0);          /* 第1个转换 = 通道1 */

    ADC1->CR2 |= ADC_CR2_ADON;           /* 使能 ADC */
    for (volatile uint32_t i = 0; i < 1000U; i++) { }   /* 等 tSTAB */

    /* 启动校准：RSTCAL 清校准寄存器 → CAL 执行校准 */
    ADC1->CR2 |= ADC_CR2_RSTCAL;
    while (ADC1->CR2 & ADC_CR2_RSTCAL) { }
    ADC1->CR2 |= ADC_CR2_CAL;
    while (ADC1->CR2 & ADC_CR2_CAL) { }  /* 硬件校准完自动清 0 */

    /* SWSTART 生效的前提：EXTSEL=111（软件触发源）+ EXTTRIG=1 */
    ADC1->CR2 |= ADC_CR2_EXTSEL_2 | ADC_CR2_EXTSEL_1 | ADC_CR2_EXTSEL_0
               | ADC_CR2_EXTTRIG;
}

uint16_t adc_read(void)
{
    ADC1->CR2 |= ADC_CR2_SWSTART;        /* 软件触发转换 */
    while (!(ADC1->SR & ADC_SR_EOC)) { } /* 等转换完成 */
    return (uint16_t)ADC1->DR;           /* 读结果 */
}
```

```c [HAL 版 · F103]
ADC_HandleTypeDef hadc1;

/* F103 的 ADC 预分频不在 hadc.Init 里，走 RCC 外设时钟配置 */
RCC_PeriphCLKInitTypeDef PeriphClkInit = {0};
PeriphClkInit.PeriphClockSelection = RCC_PERIPHCLK_ADC;
PeriphClkInit.AdcClockSelection    = RCC_ADCPCLK2_DIV6;   /* 72/6 = 12MHz */
HAL_RCCEx_PeriphCLKConfig(&PeriphClkInit);

hadc1.Instance                   = ADC1;
hadc1.Init.DataAlign             = ADC_DATAALIGN_RIGHT;
hadc1.Init.ScanConvMode          = ADC_SCAN_DISABLE;
hadc1.Init.ContinuousConvMode    = DISABLE;
hadc1.Init.DiscontinuousConvMode = DISABLE;
hadc1.Init.NbrOfDiscConversion   = 0;
hadc1.Init.NbrOfConversion       = 1;
hadc1.Init.ExternalTrigConv      = ADC_SOFTWARE_START;   /* 实为 EXTSEL=111 */
HAL_ADC_Init(&hadc1);

/* F103 上电后必须校准（HAL 内部先 RSTCAL 再 CAL） */
HAL_ADCEx_Calibration_Start(&hadc1);

ADC_ChannelConfTypeDef s = {0};
s.Channel      = ADC_CHANNEL_1;
s.Rank         = ADC_REGULAR_RANK_1;
s.SamplingTime = ADC_SAMPLETIME_239CYCLES_5;
HAL_ADC_ConfigChannel(&hadc1, &s);

HAL_ADC_Start(&hadc1);                 /* 内部补 EXTTRIG + SWSTART */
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

    /* 3 通道：通道0/1/2。SQR1.L = 转换个数 − 1 */
    ADC1->SQR1 &= ~(0xFU << 20);
    ADC1->SQR1 |= (0x2U << 20);     /* LEN=2 → 3 次转换 */
    ADC1->SQR3 = (0x0U) | (0x1U<<5) | (0x2U<<10);  /* SQ1=CH0, SQ2=CH1, SQ3=CH2 */
    ADC1->SMPR2 = 0xFFFFFFFF;       /* 全 239.5 周期（实际按需逐通道设）*/
    ADC1->CR1 |= 1UL << 8;          /* SCAN=1 扫描模式，按序列依次转 */

    /* DMA1_Channel1 搬运 ADC1->DR → adc_vals（16 位，PSIZE=01/MSIZE=01） */
    DMA1_Channel1->CPAR  = (uint32_t)&ADC1->DR;
    DMA1_Channel1->CMAR  = (uint32_t)adc_vals;
    DMA1_Channel1->CNDTR = 3;
    DMA1_Channel1->CCR   = DMA_CCR_MINC | DMA_CCR_CIRC | (1UL << 8) | (1UL << 10);

    ADC1->CR2 |= ADC_CR2_ADON;
    for (volatile uint32_t i = 0; i < 1000U; i++) { }
    ADC1->CR2 |= ADC_CR2_RSTCAL;
    while (ADC1->CR2 & ADC_CR2_RSTCAL) { }
    ADC1->CR2 |= ADC_CR2_CAL;
    while (ADC1->CR2 & ADC_CR2_CAL) { }

    ADC1->CR2 |= ADC_CR2_EXTSEL_2 | ADC_CR2_EXTSEL_1 | ADC_CR2_EXTSEL_0
               | ADC_CR2_EXTTRIG;
    ADC1->CR2 |= ADC_CR2_DMA;       /* 使能 DMA */
    DMA1_Channel1->CCR |= DMA_CCR_EN;   /* 配完参数最后再开通道 */
    ADC1->CR2 |= ADC_CR2_CONT | ADC_CR2_SWSTART;  /* 连续 + 软件触发 */
}
```

```c [HAL 版 · F103]
ADC_HandleTypeDef hadc1;

/* 时钟/DataAlign 等同单通道一节，scan 模式改这几项： */
hadc1.Init.ScanConvMode       = ADC_SCAN_ENABLE;   /* 多通道扫描 */
hadc1.Init.ContinuousConvMode = ENABLE;
hadc1.Init.NbrOfConversion    = 3;
hadc1.Init.ExternalTrigConv   = ADC_SOFTWARE_START;
HAL_ADC_Init(&hadc1);
HAL_ADCEx_Calibration_Start(&hadc1);

/* F103 的 ChannelConf 只有 Channel/Rank/SamplingTime 三个有效字段 */
ADC_ChannelConfTypeDef s = {0};
s.Channel = ADC_CHANNEL_0; s.Rank = ADC_REGULAR_RANK_1; s.SamplingTime = ADC_SAMPLETIME_239CYCLES_5;
HAL_ADC_ConfigChannel(&hadc1, &s);
s.Channel = ADC_CHANNEL_1; s.Rank = ADC_REGULAR_RANK_2;
HAL_ADC_ConfigChannel(&hadc1, &s);
s.Channel = ADC_CHANNEL_2; s.Rank = ADC_REGULAR_RANK_3;
HAL_ADC_ConfigChannel(&hadc1, &s);

/* DMA 走 CubeMX 配好的 hadc1.DMA_Handle，HAL 会自动把它设成 CIRC 模式 */
HAL_ADC_Start_DMA(&hadc1, (uint32_t*)adc_vals, 3);
```

:::

---

## 六、内部温度传感器与 VREFINT

### 6.1 温度传感器

F103 有内部温度传感器（接 ADC 通道 16），转换电压 → 温度：

```c
/* 使能温度传感器（CR2.TSVREFE，bit23）*/
ADC1->CR2 |= ADC_CR2_TSVREFE;
/* 读通道16 得到 TSAD_raw（0~4095），先折算回电压：V_sense = TSAD_raw * 3.3 / 4096 */
/* 再用典型公式：T = (V25 - V_sense) / Avg_Slope + 25
   F103 数据手册给的是典型值 V25 ≈ 1.43 V、Avg_Slope ≈ 4.3 mV/°C（每颗芯片有偏差），
   F103 没有出厂写好的校准值，只能把它当粗测（±10 °C 量级）*/
```

内部通道（温度、VREFINT）的采样时间要按数据手册的 `tS_temp` / `tS_vrefint` 设得够长：F103 数据手册给 `TS_vrefint` = 5.1~17.1 µs（`TS_temp` 同量级）、`tSTART` = 4~10 µs。按 12 MHz ADCCLK 算，17.1 µs 约 205 个周期，只有 239.5 周期这一档够用——所以 F103 读内部通道几乎都用 239.5 周期，或先把 ADCCLK 降下来再读。

### 6.2 VREFINT 测电源电压

VREFINT（通道 17）输出约 1.2 V 内部参考，可反推 VDD：

```c
/* 读通道17 得到 vrefint_raw（0~4095） */
float vdd = 1.20f * 4096.0f / (float)vrefint_raw;   /* F103：用典型值 1.20 V 反推 */
```

> **F103 没有出厂的 VREFINT / 温度传感器校准值**（1.20 V 和 1.43 V 只是数据手册典型值，1.14~1.31 V 之间逐片不同）。F4/F7/H7 才在系统存储区出厂写入了 `VREFINT_CAL` 与 `TS_CAL1/TS_CAL2`（HAL/LL 宏 `__HAL_ADC_CALC_VREFANALOG_VOLTAGE` / `__HAL_ADC_CALC_TEMPERATURE` 用的就是它们）。要在 F103 上得到准确 VDD，需要先用万用表量一次实际 VDD 反推出本颗芯片的 VREFINT。

---

## 七、F407 的 ADC：差异与校准

F4 的 ADC 比 F1 强不少，移植时这几处必须处理：

| 项目 | F103 | F407 | H743 |
|------|------|------|------|
| 分辨率 | 12 位固定 | 12 位（可配 12/10/8/6，`CR1.RES`） | **原生 16 位**（可配 16/14/12/10/8，`CFGR.RES`） |
| ADC 时钟上限 | 14 MHz | **36 MHz**（`ADC_CCR.ADCPRE`） | 36 MHz（BOOST=1）/ 20 MHz（BOOST=0） |
| 采样时间选项 | 1.5 / 7.5 / 13.5 / 28.5 / 41.5 / 55.5 / 71.5 / 239.5 周期 | 3 / 15 / 28 / 56 / 84 / 112 / 144 / 480 周期 | 1.5 / 2.5 / 8.5 / 16.5 / 32.5 / 64.5 / 387.5 / 810.5 周期 |
| 独立 ADC 数 | 2（ADC1/2，可双模式） | **3**（ADC1/2/3，ADC123_COMMON） | 3（ADC1/2 + ADC3 各自独立公共块） |
| 注入模式 | 有（`JSQR`、`JDR1~4`、`JOFR1~4`） | 有（`JSQR`、`JDR1~4`） | **有**（`JSQR`、`JDR1~4`，`CFGR.JQDIS` 可关闭注入队列） |
| 硬件校准 | **有**（`CR2.RSTCAL` 清系数 + `CR2.CAL` 执行） | **无** | 有（`CR.ADCAL` 偏移校准，`ADCALLIN` 可加线性度校准） |
| DMA 方式 | 通道（固定映射，ADC1/2 → DMA1_CH1） | **流 + 通道**（DMA2 流 0/1/2/3/4） | DMAMUX + 流，`CFGR.DMNGT` 选 DMA 模式，需考虑 Cache |

### 7.1 F4/F7 没有硬件 ADC 校准

和 F1 不同，**F407（以及 F7）的 ADC 没有 `CAL`/`RSTCAL` 校准位，F4 HAL 里也没有 `HAL_ADCEx_Calibration_Start`**。网上很多"F4 上电先调 `HAL_ADCEx_Calibration_Start`"的代码是从 F1 复制来的，在 F4 上根本编译不过（或调的是别的系列函数）。

F4 的 `CR2` 复位值 `0x00000000`，上电后的偏移误差靠以下办法处理：

- **零点偏置**：在已知 0 V 输入时读一次，作为 `offset` 存起来，后续读数 `raw - offset`（注意正负饱和）；
- **多点校准 / 线性拟合**：两点（0 V 和 VREF+）求斜率与截距，或采样电阻用实际阻值修正增益；
- **VREFINT 在线校正**：F4 在系统存储区有出厂 `VREFINT_CAL`，用 `__HAL_ADC_CALC_VREFANALOG_VOLTAGE()` 宏（或读 `0x1FFF7A2A` 的 16 位值）反推真实 VREF+，消掉参考电压误差；
- 纯硬件精度取决于 VDDA 噪声与 PCBLayout，软件补偿只能去系统误差、去不掉随机噪声。

F1 才需要"上电后校准"：`HAL_ADCEx_Calibration_Start(&hadc1)` 内部先 `RSTCAL` 再 `CAL`（寄存器版见第五节）。H7 的流程是：`HAL_ADC_Init()` 先置 `CR.ADVREGEN` 开内部稳压器并等约 10 µs，然后在 **ADC 未使能（`ADEN=0`）时** 调 `HAL_ADCEx_Calibration_Start(&hadc1, ADC_CALIB_OFFSET, ADC_SINGLE_ENDED)`——它写 `CR.ADCAL` 并等该位被硬件清零，校准完 `HAL_ADC_Start()` 才置 `ADEN` 并等 `ISR.ADRDY`。三者的校准机制互不相同，移植时不要照搬。

::: warning F4 读数偏差的典型原因
读数总是偏固定几十个 LSB——在 F4 上先查：VDDA 是否偏、是否用 VREFINT 校正过增益、是否把输入源的内阻（分压电阻）算进去了；**不要**去找不存在的 CAL 位。在 F4 上确实可以用 `ADC_CR1.RES` 降分辨率换速度（12→10→8→6 位，转换时间 15→13→11→9 个 ADCCLK），但那不是校准。
:::

### 7.2 多 ADC 同步（双/三重规则同步模式）

F4 可让 ADC1/2/3 由同一触发**同时**转换三个信号，用于三相电流采样或电机 FOC。关键寄存器在公共块 `ADC123_COMMON->CCR`：

```
CCR.MULTI[4:0]  bit4:0   多 ADC 模式：00000 独立；00011 双规则同步；00111 双交错；10110 三重规则同步；10111 三重交错 …
CCR.DELAY[3:0]  bit11:8  交错模式下的两采样相位延迟（5~20 个 ADCCLK）
CCR.DMA[1:0]    bit15:14 多重模式 DMA 访问：00 关闭；01 模式1；10 模式2；11 模式3（只搬主 ADC 的 CDR）
CCR.ADCPRE[1:0] bit17:16 ADC 预分频：00 /2，01 /4，10 /6，11 /8
```

```c
/* 寄存器版：ADC1/ADC2/ADC3 三重规则同步，结果放在 ADC123_COMMON->CDR */
ADC123_COMMON->CCR &= ~(ADC_CCR_MULTI | ADC_CCR_DMA | ADC_CCR_DELAY);
ADC123_COMMON->CCR |= (0x16UL << 0)          /* MULTI = 10110：三重规则同步 */
                    | (0x01UL << 14)         /* DMA = 01：模式 1 */
                    | (0x02UL << 16);        /* ADCPRE = /6（84 MHz / 6 = 14 MHz ≤ 36 MHz）*/
ADC123_COMMON->CDR   /* [15:0] = 主 ADC（ADC1）结果，[31:16] = 从 ADC（ADC2）结果 */
```

```c
/* HAL 版（F4）：先各自 HAL_ADC_Init，再用 ADC_MultiModeTypeDef 配公共块 */
ADC_MultiModeTypeDef mm = {0};
mm.Mode             = ADC_TRIPLEMODE_REGSIMULT;   /* 双 ADC 同步用 ADC_DUALMODE_REGSIMULT */
mm.DMAAccessMode    = ADC_DMAACCESSMODE_1;        /* 每个 ADC 一次请求搬一个半字 */
mm.TwoSamplingDelay = ADC_TWOSAMPLINGDELAY_5CYCLES;  /* 仅交错模式有意义，同步模式填最小即可 */
HAL_ADCEx_MultiModeConfigChannel(&hadc1, &mm);

/* 只对主 ADC（ADC1）启动：DMA 源固定为 ADC123_COMMON->CDR */
HAL_ADCEx_MultiModeStart_DMA(&hadc1, (uint32_t *)adc_multi_buf, 3);
```

::: tip CDR 的排列与 DMA 模式
- `ADC_CDR` 的定义：`CDR[15:0]` = 主 ADC（`ADC1`）规则结果，`CDR[31:16]` = 从 ADC（`ADC2`）结果（头文件里 `ADC_CDR_RDATA_MST`/`ADC_CDR_RDATA_SLV` 是这两个字段的别名）；
- 模式 1（`ADC_DMAACCESSMODE_1`）：每个 DMA 请求只搬一个半字（2 个或 3 个半字逐个搬）；
- 模式 2（`ADC_DMAACCESSMODE_2`）：两个半字按对拼成一个字搬走，缓冲区要按 `uint32_t` 开（长度是转换次数的 2 倍）；
- 模式 3（`ADC_DMAACCESSMODE_3`）：把两个字节按对打包成半字（只适合 8 位分辨率）；
- 三重规则同步模式下三次转换结果在 `CDR` 里的先后顺序按 RM0090 的"DMA 模式 1/2/3 存储顺序"表核对一遍再用，别凭猜。
:::

---

## 八、H743 的 16 位 ADC 与过采样

H7 的 ADC 是**原生 16 位逐次逼近型**（`ADC_CFGR.RES` 选 16/14/12/10/8 位），不是"12 位 ADC 靠过采样凑出 16 位"。硬件过采样（`ADC_CFGR2`）在 H7 上仍然可用：它的作用是把**已经采到的 16 位结果**再累加平均、提升信噪比和有效位数（ENOB）。数据宽度上，N=1024 且不移位时累加结果最大到 26 位（2^16 × 2^10 = 2^26）；但有效位能提升多少取决于真实噪声，通常多出 2~4 位就要靠低噪声设计去撑。

### 8.1 过采样原理

硬件连续采样 N 次并累加，然后自动右移输出，等效于把噪声平均：

```
过采样倍数 N = 2^k（k = 1..10，即 2~1024 倍；由 CFGR2.OVSR 写入 N−1）
每次 4 倍过采样 + 右移 2 位，理论上多 1 位有效分辨率（ENOB 提升）
右移位数 OVSS（0..11）决定结果摆到哪几位：结果 = (N 次采样之和) >> OVSS
  典型搭配：N=16（OVSR=15）→ 右移 4 位（OVSS=4）→ 噪声降低、输出仍是 16 位量程
  N=256（OVSR=255）→ 右移 4 位（OVSS=4）→ 20 位结果，要放 uint32_t 里收
  （OVSS 若取 0，累加值可达 24~26 位；右移太多则低位被截掉，白过采样）
```

::: tip 过采样不是免费精度
物理 ADC 的 INL/DNL、噪声、参考电压误差不会因为过采样消失。过采样主要抑制**随机噪声**，能提升有效位数（ENOB）接近但不超过物理极限。想让过采样有效，必须保证被平均的 N 次采样之间输入信号基本不变、噪声互不相关；输入本身有高频成分时，过采样等于把变化平均掉了。想拿到真正 16 位精度，还要：低噪声基准、干净的模拟布局、低速信号源。
:::

### 8.2 配置要点（H7 与 F1/F4 的最大结构差异）

```c
/* H743：ADC1/2 挂在 D2 域 AHB1（RCC_AHB1ENR.ADC12EN），ADC3 挂在 D3 域 AHB4（RCC_AHB4ENR.ADC3EN）
   内核时钟源在 RCC_D3CCIPR.ADCSEL[17:16] 里选：00 = PLL2P，01 = PLL3R，10 = CLKP（HSE/SYSCLK 路径）*/
RCC->AHB1ENR |= RCC_AHB1ENR_ADC12EN;
RCC->D3CCIPR  &= ~RCC_D3CCIPR_ADCSEL;        /* 清零 = 00：选 PLL2P */
/* 若要选别的：PLL3R → |= RCC_D3CCIPR_ADCSEL_0（01）；CLKP → |= RCC_D3CCIPR_ADCSEL_1（10） */

hadc1.Instance                    = ADC1;
hadc1.Init.ClockPrescaler         = ADC_CLOCK_SYNC_PCLK_DIV4;  /* 或 ADC_CLOCK_ASYNC_DIVx */
hadc1.Init.Resolution             = ADC_RESOLUTION_16B;
hadc1.Init.ScanConvMode           = ADC_SCAN_DISABLE;
hadc1.Init.ContinuousConvMode     = DISABLE;
hadc1.Init.DiscontinuousConvMode  = DISABLE;
hadc1.Init.NbrOfConversion        = 1;
hadc1.Init.ExternalTrigConv       = ADC_SOFTWARE_START;
hadc1.Init.ExternalTrigConvEdge   = ADC_EXTERNALTRIGCONVEDGE_NONE;
hadc1.Init.ConversionDataManagement = ADC_CONVERSIONDATA_DR;   /* 结果进 DR；DMA 用 ..._DMA_CIRCULAR */
hadc1.Init.Overrun                = ADC_OVR_DATA_OVERWRITTEN; /* 覆盖旧值（DMA 用 PRESERVED）*/
hadc1.Init.LowPowerAutoWait       = DISABLE;
hadc1.Init.OversamplingMode       = ENABLE;
hadc1.Init.Oversampling.Ratio            = 16U;  /* 2~1024；HAL 内部写 CFGR2.OVSR = Ratio-1 */
hadc1.Init.Oversampling.RightBitShift    = ADC_RIGHTBITSHIFT_4;   /* CFGR2.OVSS = 4 */
hadc1.Init.Oversampling.TriggeredMode    = ADC_TRIGGEREDMODE_SINGLE_TRIGGER;
hadc1.Init.Oversampling.OversamplingStopReset = ADC_REGOVERSAMPLING_CONTINUED_MODE;
HAL_ADC_Init(&hadc1);

/* 校准是 H7 必须做的一步：ADC 尚未使能时调用，内部置 CR.ADCAL 并等它自动清零 */
HAL_ADCEx_Calibration_Start(&hadc1, ADC_CALIB_OFFSET, ADC_SINGLE_ENDED);
```

> 上例的 `Oversampling.Ratio` 在 HAL 里就是数值 2~1024（`IS_ADC_OVERSAMPLING_RATIO` 检查 `1 <= Ratio <= 1024`），并没有 `ADC_OVERSAMPLING_RATIO_16` 这种宏；只有 H72/H73 的 ADC3 才有 `ADC3_OVERSAMPLING_RATIO_x` 具名宏，不要混用。

寄存器版对应位置：`ADC_CFGR2` 的 `ROVSE`（bit0，规则组过采样使能）、`JOVSE`（bit1，注入组）、`OVSS[3:0]`（bit8:5，右移位数）、`TROVS`（bit9，触发模式）、`ROVSM`（bit10，恢复模式）、`OVSR[9:0]`（bit25:16，比率 − 1）；结果仍从 `ADC_DR` 读。**H7 的 ADC 寄存器布局与 F1/F4 完全不同**（`CR`/`CFGR`/`CFGR2`/`SQR1` 低位存 L），务必按 RM0433 对照。

::: warning H7 的“三处不同”比想象中多
- 注入模式**仍然存在**（F1/F4 的 `JSQR`↔H7 的 `ADC_JSQR`，结果仍在 `JDR1~4`），只是多了 `CFGR.JQDIS` 可关闭注入队列；用注入做 PWM 中心点采样在 H7 上照样可以，且是电机控制推荐做法；
- 转换数据管理换成了 `CFGR.DMNGT`：00 放 `DR`、01 DMA 单次、10 DMA 循环、11 仅 DFSO（DFSDM 旁路）；原来 F4 的 `CR2.DMA` 位不存在；
- 使能与校准流程不同：`CR.ADVREGEN` 开内部稳压器（`ISR.LDORDY` 就绪，HAL 用约 10 µs 固定延时）→ `ADEN=0` 时置 `CR.ADCAL` 校准等硬件清零 → 置 `CR.ADEN` 等 `ISR.ADRDY`；没有 `ADON` 这个位名（叫 `CR.ADEN`）。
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
□ ADC 时钟不超过该系列上限（F103 14 MHz / F407 36 MHz / H743 36 MHz）
□ 硬件校准：F103 上电后 RSTCAL+CAL；H743 是 ADCAL；F407/F7 没有校准位，用软件零点/增益补偿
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
/* F103 没有出厂的 VREFINT 校准值：用数据手册典型 1.20 V（1.14~1.31 V）先估，误差可达 ±8% */
#define VREFINT_TYP_MV 1200.0f
float vdd_est = (VREFINT_TYP_MV * 4096.0f) / (float)vrefint_raw;   /* 粗估值 */
float vin     = raw * vdd_est / 4096.0f;

/* 要准：万用表量一次实际 VDD，反解出这颗芯片的 VREFINT 实测值存起来复用
   vrefint_meas_mV = vrefint_raw * VDD_measured / 4096.0f;
   以后 vdd = vrefint_meas_mV * 4096.0f / vrefint_raw; 消除温漂外的偏差
   F4/F7/H7 才可以直接用出厂 VREFINT_CAL（0x1FFF7A2A / 0x1FF1E860 等）+ __HAL_ADC_CALC_VREFANALOG_VOLTAGE */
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
