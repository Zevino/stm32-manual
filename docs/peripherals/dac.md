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

- DAC 可内置**三角波生成**：设置 MAMP（幅值），DAC 自动在 0~MAMP 间摆动；
- 噪声生成：伪随机噪声输出，用于音频抖动、自动测试等。

```c
/* 三角波：CR 的 WAVE 位 + MAMP */
DAC->CR |= DAC_CR_WAVE1_0;        /* 三角波模式 */
DAC->CR |= (7U << 8);             /* MAMP 幅值 */
```

### 6.1 三角波的硬件行为与波形精度（很多人以为错了）

```
硬件三角波生成规则：
  计数从 0 升到 2^MAMP - 1（上升），再降回 0（下降），每隔一次触发更新一次计数
  实际输出值 = 计数器值 × (VREF / 4096)

MAMP 越大 → 峰值越高、斜率越小
例：MAMP = 7 → 峰峰 2^7 = 128 LSB = 103 mV
```

::: warning MAMP = 0 是坑
`MAMP = 0` 时 2^0 = 1 LSB，输出几乎不动（"没波形"就出自这里）。**设置 MAMP 1~11**，典型取 10~11 得到接近满量程的三角波。
:::

::: tip 硬件三角波 vs 软件查表三角波
硬件三角波的频率由触发频率决定（每次触发计数值变化 1，周期约等于 2^(MAMP+1) 次触发），幅值由 MAMP 决定，两者绑定；要"频率与幅值独立可调"的三角波，就用软件 LUT + DMA（与正弦波同样的方法，LUT 填三角形状）。
:::

---

## 七、PWM + RC 代替 DAC（F103 的唯一实用方案）

F103 没有 DAC 时，最常见做法是 **PWM 输出 → RC 低通 → 近似模拟电压**。

```
TIMx_CH1 (PWM) ──[R]──┬── 模拟输出
                      │
                    [C]
                      │
                     GND
```

| 参数 | 计算/选择 | 说明 |
|------|----------|------|
| **PWM 分辨率** | ARR + 1 档 | 8 位 ≈ 256 档，10 位 ≈ 1024 档 |
| **PWM 频率** | 远高于 RC 截止频率（一般 20~100 kHz） | 频率太低 → 纹波明显 |
| **RC 截止频率** | `fc = 1/(2πRC)`，取 PWM 频率的 1/20~1/100 | 例：PWM 50 kHz，fc 取 500 Hz |
| **纹波** | 约 `VCC/(2^N)` 的残余锯齿 | 档位越多，纹波越小 |
| **响应时间** | `≈ 2.2RC` | 要响应快就减小 RC，但纹波变大 |

```c
/* 设定"输出电压"：把目标电压换算成占空比 */
void pwm_set_voltage(float v_target)
{
    /* 先测实际 VDD（可用 VREFINT 校准），这里假设 3.3V */
    float vdd = vdd_actual;                         /* 或用常量 3.30f */
    if (v_target < 0.0f) v_target = 0.0f;
    if (v_target > vdd)  v_target = vdd;

    uint32_t arr = TIM3->ARR;                       /* 例：arr = 1023（10 位）*/
    uint32_t ccr = (uint32_t)(v_target / vdd * (arr + 1) + 0.5f);
    if (ccr > arr) ccr = arr;
    TIM3->CCR1 = ccr;
}

/* 例：PWM 50 kHz（72MHz/1440），RC = 22kΩ + 100nF → fc ≈ 72 Hz，纹波很小但响应 ~5 ms */
```

::: danger 三个必须知道的局限
1. **不能精确输出**：档位之间有量化误差，10 位约 3.2 mV/档；
2. **RC 后的输出阻抗高**：带载（尤其接 ADC 或运放输入）时电压会偏，需要**运放缓冲**；
3. **纹波与响应速度的权衡**：RC 越大纹波越小、响应越慢。控制类应用（如模拟设定点）能接受慢响应，测量类不行。
:::

::: tip 什么时候该换成真 DAC
| 需求 | 方案 |
|------|------|
| 粗设定电压（传感器阈值、参考电平） | PWM + RC 足够 |
| 音频 / 正弦 / 精密输出 | 外部 DAC（I2C/SPI 的 MCP4725、DAC8563 等） |
| 高分辨率 + 快响应 | 换带 DAC 的 MCU（F407/H7）或外置高档 DAC |
:::

---

## 八、各系列 DAC 差异对照

| 项目 | F103 | F407 | H743 |
|------|------|------|------|
| DAC 数量 | **无** | 2 个（通道 2 由两路组合成 12 位） | 2 个（部分型号） |
| 分辨率 | — | 12 位 | 12 位（支持 8 位模式） |
| 硬件波形生成 | — | 三角波 + 噪声 | 三角波 + 噪声 |
| 触发源 | — | 8 个定时器 + EXTI | 多个定时器 + EXTI + LPTIM |
| 数据寄存器 | — | DHR12R1/DHR12L1/DHR8R1… | DH12R1 等 |
| 双通道同步 | — | 双 DAC 通道 1 + 2 可同步更新 | 支持 |
| 输出缓冲 | — | 每通道可配 | 可配 |

::: tip 迁移时的注意点
- F4 → H7：DAC 寄存器名与触发映射有变（H7 的 TSEL 编码与 F4 不同），必须按 RM0439 重查；
- H7 的 DAC 挂在 APB1 时钟域，但时钟使能宏名是 `__HAL_RCC_DAC12_CLK_ENABLE()`（F4 是 `__HAL_RCC_DAC_CLK_ENABLE()`）；
- DAC 输出必须配成"模拟模式"引脚，否则内部缓冲与数字驱动打架。
:::

---

## 九、调试与排错

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| 输出恒 0 | 没使能 EN1 / 引脚没配模拟模式 | 检查 CR 与 GPIO 模式 |
| 输出被压缩 | 缓冲非线性（两端饱和） | 看是否可接受或换无缓冲 |
| 正弦波不平滑 | LUT 太小 / 触发太快 | 增大 LUT、降触发频率 |
| 波形频率不对 | ARR/分频错 | 核对定时器频率 |
| 波形有台阶 | 缓冲 vs 无缓冲输出阻抗 | 加 RC 滤波 |
| 三角波几乎不动 | **MAMP = 0** | MAMP 设 10~11 |
| 三角波幅值不对 | MAMP 含义误解（峰峰 = 2^MAMP LSB） | 按 2^MAMP × VREF/4096 重算 |
| PWM+RC 输出纹波大 | RC 截止太高 / PWM 频率太低 | 降 fc、提 PWM 频率或加档位 |
| PWM+RC 带载后电压偏低 | 输出阻抗高 | 加运放缓冲 |
| H7 上 DAC 初始化失败 | 时钟宏名不同（DAC12） | 用 `__HAL_RCC_DAC12_CLK_ENABLE()` |
| DMA 正弦波"卡在某个值" | DMA 未对齐或地址模式错 | 核对 PSIZE/MSIZE、PAR 指向 DHR12R1 |
| 定时器触发但无输出 | MMS/TSEL 编码错（系列差异） | 对照本系列 RM 的 TSEL 表 |

---

## 思考题

1. F103 有没有 DAC？没有的话怎么办？
2. 为什么要开输出缓冲？
3. 正弦波频率由什么决定？怎么改？
4. 三角波和正弦波生成方式有何不同？
5. DAC 触发源为什么常用定时器而不是软件？
6. 硬件三角波的 `MAMP = 0` 会出什么问题？峰峰值怎么算？
7. PWM + RC 方案能做精密模拟输出吗？需要精密输出时该用什么？

<details>
<summary>参考答案（点击展开）</summary>

1. F103 大多数型号没有 DAC。可用 PWM + RC 低通滤波近似模拟输出，或加外部 DAC 芯片（I2C/SPI 接口）。
2. 缓冲后输出阻抗低，能驱动负载、电压稳定；不缓冲输出阻抗高，带载能力差、容易受负载影响。
3. 频率 = 定时器触发频率 / LUT_SIZE。改定时器 PSC/ARR 改变触发频率，或改 LUT 长度。注意触发频率应满足采样定理以及 DAC 建立时间要求。
4. 三角波是 DAC 硬件自动在 0~MAMP 间摆动（WAVE 位），频率与幅值绑定；正弦波需软件预计算 LUT，靠 DMA + 定时器触发逐步输出。
5. 定时器触发让更新间隔精确恒定，配合 DMA 可无 CPU 参与持续输出周期波形，频率可控且稳定；软件触发间隔不确定，会引入抖动。
6. MAMP=0 时 2^0 = 1 LSB，输出几乎不变（波形"不动"）。硬件三角波的峰峰值约为 2^MAMP × VREF/4096。
7. 不能做精密输出：档位间有量化误差，RC 后输出阻抗高、带载会偏，还有残余纹波。精密输出用外部 DAC 或换带真 DAC 的芯片。

</details>
