---
title: 外设差异与移植要点
outline: deep
---

# 外设差异与移植要点

四代芯片的外设数量、寄存器布局和功能深度差了一个量级。本章把 GPIO、定时器、串口、SPI、I2C、ADC/DAC、CAN、USB、RTC、看门狗、扩展存储逐个横向对比，**每一节最后都给出「移植时代码要改什么」**——这是从 F103 换到 F407 时真正要动手改的地方。如果你还没读过单个外设的原理，先回 [GPIO 详解](/peripherals/gpio) 与 [定时器详解](/peripherals/timer)，再回来看差异会更顺。

::: tip 本章怎么用
按「我要移植的外设」跳着读即可。每节结构固定：**寄存器/功能对照表 → HAL 接口差异 → 移植要改什么**。移植清单式的总流程见 [迁移实战](/compare/migration)。
:::

## 学习目标

- 说出四代芯片在 GPIO、定时器、UART、SPI、I2C、ADC、CAN、USB、RTC 上的数量与能力差异。
- 解释 **I2C v1 → v2** 的寄存器重命名，以及为什么 v2 更适合 DMA。
- 指出 F103 的 **AFIO** 在 F4 之后去了哪里，移植时必须先开哪个时钟。
- 给出每个外设从 F103 迁到 F407/H743 时**真正要改的代码行**。

---

## 外设总览（先看这张表）

| 外设 | F103 | F407 | F746 | H743 |
|---|---|---|---|---|
| GPIO 端口 | 5 组（A–E 部分） | 9 组（A–I） | 9 组 | 11 组（A–K） |
| 定时器 | 3 个通用 + 1 个高级（TIM1） | 14 个 | 15 个 | 22 个（含 HRTIM） |
| USART/UART | 3 × USART + 2 × UART | 4 × USART + 4 × UART | 4 × USART + 4 × UART | 4 × USART + 4 × UART |
| SPI | 2 | 3（+1 简化） | 6 | 6（1–3 为 16 B FIFO） |
| I2C | 2（v1 架构） | 3（v2） | 4（v2） | 4（v2） |
| ADC | 2 × 12 bit，双 ADC 模式 | 3 × 12 bit，三重模式 | 3 × 12 bit，2.4 MSPS | 3 × 16 bit |
| DAC | **无** | 2 × 12 bit | 2 × 12 bit | 2 × 12 bit |
| CAN | 1 × bxCAN | 2 × bxCAN | 2 × bxCAN | 2 × FDCAN |
| USB | 1 × FS 设备（PMA 缓冲） | OTG FS + OTG HS | OTG FS + OTG HS（ULPI） | 2 × OTG（FS/HS 内置 PHY） |
| SDMMC | 无 | 2 × SDMMC | 2 × SDMMC | 2 × SDMMC |
| 以太网 | 无 | 无（F407 无 MAC） | 1 × MAC（IEEE 1588） | 1 × MAC（IEEE 1588） |
| LCD/TFT | 无 | 无 | LTDC + DMA2D | LTDC + DMA2D |
| RTC 备份寄存器 | 10 × 16 bit | 20 × 32 bit | 32 × 32 bit + 4 KB BKP SRAM | 32 × 32 bit + 4 KB BKP SRAM |
| DMA | 7 通道，**固定映射** | 2 × 16 流 + 4 FIFO | 2 × 16 流 + FIFO | MDMA + DMA1/2 + BDMA + **DMAMUX** |

---

## GPIO：CRL/CRH 与 MODER/OTYPER 的两套世界观

### 寄存器布局对比

| 项目 | F103 | F407 / F746 / H743 |
|---|---|---|
| 方向控制 | **CRL + CRH** 两个 32 位寄存器，每 4 bit 管一个引脚（MODE+CNF） | **MODER** 一个 32 位，每 2 bit 一个引脚 |
| 上拉/下拉 | CNF 位内建（01 上拉/10 下拉，写 ODR 选方向） | 独立 **PUPDR**，每 2 bit |
| 输出速度 | CNF/MODE 内的 2 bit（2/10/50 MHz） | 独立 **OSPEEDR**，每 2 bit |
| 复用功能 | **AFIO** 选择（重映射 REMAP） | **AFR[0]/AFR[1]**，每 4 bit 选 AF0–AF15 |
| 复用时钟 | `AFIOEN` 必须开 | `SYSCFG` 时钟（部分重映射/EXTI 用） |
| 端口数量 | A–E（部分型号只有 A–C） | A–I（F746/H743 更多） |

::: warning 移植第一坑：AFIO
F103 里开 AFIO 是**所有重映射和 EXTI 行选择的前置条件**：

```c
RCC->APB2ENR |= RCC_APB2ENR_AFIOEN;   // F103：漏开则 remap/EXTI 全部无效
```

F4/F7/H7 没有 AFIO 这个外设：引脚复用由 `GPIOx->AFR` 直接决定，**重映射概念被 AF 编号取代**；EXTI 的 `SYSCFG_EXTICR` 归 SYSCFG 管。所以移植时这行代码要**删掉**，换成打开 SYSCFG 时钟（HAL 里由 `__HAL_RCC_SYSCFG_CLK_ENABLED()` 完成）。
:::

### HAL 层差异

| HAL 调用 | F103 | F407 / F746 / H743 |
|---|---|---|
| 初始化结构体 | `GPIO_InitTypeDef` + `GPIO_PIN_x` | 同名，但 `Mode` 多出 `GPIO_MODE_AF_PP`、`GPIO_MODE_ANALOG`、`GPIO_MODE_IT_*` |
| 复用选择 | 无 `Alternate` 字段（靠 remap） | `GPIO_InitStruct.Alternate = GPIO_AFx_USART1` |
| 锁 | `HAL_GPIO_LockPin()` | 同名 |

移植要改什么：

1. 删掉所有 `GPIO_PinRemapConfig(...)` 调用，改成设置 `Alternate`。
2. 删掉 `RCC_APB2ENR_AFIOEN`，加上 `__HAL_RCC_SYSCFG_CLK_ENABLED()`。
3. 时钟使能：F103 只有 `APB2ENR` 里的 `IOPxEN`；F4/F7 用 `AHB1ENR.GPIOxEN`；H7 也是 `AHB4ENR`——**端口时钟从 APB2 挪到了 AHB**，照抄旧宏会直接开错位。

❌ 错误写法（把 F1 的 remap 思路带到 F4）：

```c
RCC->APB2ENR |= RCC_APB2ENR_AFIOEN;        // F4 没有 AFIOEN 位，编译报错
GPIO_PinRemapConfig(GPIO_Remap_USART1, ENABLE);   // F4 没有此函数
```

✅ 正确写法（F407 上用 AF 编号）：

```c
RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN;      // F4 的复用/EXTI 走 SYSCFG
GPIOB->MODER |= (2u << 12) | (2u << 14);   // PB6/PB7 复用模式
GPIOB->AFR[0] |= (1u << 24) | (1u << 28);  // AF1 = USART1
```

---

## 定时器：数量、功能与映射

| 项目 | F103 | F407 | F746 | H743 |
|---|---|---|---|---|
| 定时器总数 | 4（TIM1 高级 + TIM2/3/4 通用） | 14 | 15 | 22 |
| 32 位定时器 | 仅 TIM2 为 32 位（TIM1/3/4 为 16 位） | TIM2、TIM5 为 32 位 | TIM2、TIM5 为 32 位 | TIM2、TIM5 为 32 位 |
| 输入捕获 | 2/3/4 通道 | 4 通道 × 多个 | 同左 | 同左 |
| 编码器模式 | TIM2/3/4 支持 | TIM1–5、8–14 多数支持 | 同左 | 同左 |
| 独立看门狗/窗口看门狗 | IWDG + WWDG | 同左 | 同左 | 同左 |
| 高分辨率 PWM（HRTIM） | 无 | 无 | 无 | **有**（6 路，电机/电源用） |

::: warning 移植注意
- F103 的 **TIM2 是 32 位**、TIM3/TIM4 是 16 位；F4 的 TIM2/TIM5 都是 32 位。用 TIM3 做长计时的代码换到 F4 后可以换 TIM2/TIM5 拿到 32 位。
- 高级定时器 TIM1 的**刹车与互补输出**在四代中都存在，但 F4 之后死区/刹车寄存器支持更多（数字滤波）。
- F103 上用 TIM5（32 位）不存在——别把 F4 的移植清单反着抄。
:::

移植要改什么：

1. `RCC->APB1ENR |= RCC_APB1EN_TIM2EN` 这类位名在 F1/F4 基本一致，但 **H7 的定时器时钟分布在 `APB1LENR/APB1HENR/APB2ENR`**，大位号的 TIM（如 TIM9–14）在 `APB2ENR`，要按 datasheet 的位表重查。
2. `TIMx->PSC`/`ARR`/`CCR` 命名四代通用，**寄存器级代码几乎可以原样搬**——这是定时器最容易移植的原因。
3. HAL 初始化：`HAL_TIM_PWM_Init`/`HAL_TIM_Encoder_Init` 签名不变，但 F4 之后 `HAL_TIM_Base_Start_IT` 的优先级要与 NVIC 一起重配。

---

## UART/USART：从 SR/DR 到 FIFO

### 寄存器与能力对比

| 项目 | F103 | F407 | F746 | H743 |
|---|---|---|---|---|
| 数量 | 3 × USART + 2 × UART | 4 + 4 | 4 + 4 | 4 + 4 |
| 状态/数据寄存器 | **SR + DR 合一读取**（读 SR 再读 DR） | SR + DR（同样顺序） | **ISR + RDR/TDR** 分离 | ISR + RDR/TDR |
| 数据位 | 8/9 | 8/9（M0/M1 位域更细） | 8/9 | 8/9/7（M0/M1/DEAT） |
| 最高波特率 | ~3.5 Mbit/s（过采样 16） | 10.5 Mbit/s（OVER8=1 时） | 27 Mbit/s（高过采样率） | 同 F7 |
| FIFO | 无 | 无 | **无** | **16 字节 Tx/Rx FIFO**（有 RDR/TDR/RTOR） |
| 硬件流控/RS485 | 部分（DE 无） | 有 | 有 | 有 + 7 bit 数据 |
| 时钟源 | PCLK | PCLK | PCLK | 可独立时钟（`PRESC` 分频） |

::: warning 移植第一坑：读 SR 再读 DR
F103/F4 的经典清标志序列：

```c
if (USART1->SR & USART_SR_RXNE) {
    uint8_t d = USART1->DR;      // 读 DR 自动清 RXNE
}
```

F7/H7 改成读 **ISR**、数据在 **RDR**（读 RDR 清 RXOR/RXNE 相关位），发送写 **TDR**。用宏封装后两套都兼容：

```c
#if defined(USART_ISR_RXNE_RXFNE)
    uint8_t d = (uint8_t)(usartx->RDR & 0xFF);   // F7/H7
#else
    uint8_t d = (uint8_t)(usartx->DR);           // F1/F4
#endif
```

HAL 层则完全屏蔽了差异：`HAL_UART_Receive_IT()` 四代同名，**只换句柄指向的实例即可**。
:::

### FIFO 的实际意义

H7 的 16 字节 FIFO 意味着 115200 波特率下**每 1.4 ms 才需要 CPU 干预一次**（16 字节 ÷ 11520 字节/秒）；F1/F4/F7 没有 FIFO，每个字节都要中断或轮询。移植到 H7 后可以放心提高波特率而不打爆中断。

移植要改什么：

1. 中断服务函数里的标志位判断：`USART_SR_RXNE` → `USART_ISR_RXNE_RXFNE`（HAL 已封装，裸机要改）。
2. `USART1->DR` → `USART1->RDR`（读）/ `TDR`（写）。
3. F1 的 UART4/UART5 挂在 APB1；F4/F7/H7 的 UART7/UART8 也挂 APB1，但**中断号不同**（见 [NVIC 与中断号](/compare/core-bus)）。
4. 波特率公式不变：`PCLK / (16 × BRR)`；H7 若用独立时钟要记得先配 `PRESC`。

---

## SPI：FIFO 从无到有

| 项目 | F103 | F407 | F746 | H743 |
|---|---|---|---|---|
| SPI 数量 | 2（SPI1 在 APB2，SPI2 在 APB1） | 3 + 1 简化 | 6 | 6 |
| FIFO | 无（单缓冲） | **无**（单缓冲） | **4 字节** Tx/Rx FIFO | **16 字节**（SPI1–3）/ 8 字节（SPI4–6） |
| 最高时钟 | f<sub>PCLK</sub>/2 ≈ 18 MHz | f<sub>PCLK</sub>/2 ≈ 42 MHz | 数十 MHz | 数十 MHz |
| 片选管理 | 软件 NSS 或硬件 | 同左 | 同左 + I<sup>2</sup>S 复用 | 同左 + 独立 NSS 输出 |
| TI 模式/CRCL | 部分 | 有 | 有 | 有 |

::: warning 移植注意
F103 和 F4 的 SPI **都没有 FIFO**——别把 F7/H7 的 `FTHLV` 阈值代码搬到 F4 上。HAL 里 `HAL_SPI_Transmit()` 在无 FIFO 平台上逐字节推，在 F7/H7 上会自动按阈值批量写，**函数签名相同但内部行为不同**，调试时要注意时序差异。
:::

移植要改什么：

1. 轮询发送的状态位：F1/F4 读 `SPI_SR_TXE/BSY`，F7/H7 有 `FRLVL/FTLVL` 表示 FIFO 占用，判断"发完了"要等 FIFO 空 + BSY 清零。
2. DMA 请求号：SPI1 的 TX/RX DMA 在四代中都存在，但 **H7 引入 DMAMUX**，通道号可以任意映射——见 [DMA 部分](/compare/core-bus)。
3. 时钟使能：F103 `APB1ENR.SPI2EN` / `APB2ENR.SPI1EN`；F4 类似；H7 的 SPI1/4/5/6 在 `APB2ENR`，SPI2/3 在 `APB1LENR`——**同名外设换总线**是常见坑。

---

## I2C：v1 与 v2 是两套寄存器（重点）

这是四代差异**最大**的外设。F103 的 I2C 是 v1 架构，F4 起换用 v2，**寄存器名几乎全部重命名**，不能按位号硬搬。

### 寄存器对照

| v1（F103） | v2（F407 / F746 / H743） | 作用 |
|---|---|---|
| `CR1` | `CR1` | PE、ACK、START/STOP 等（位定义有差异） |
| `CR2` | `CR2` | FREQ 字段 → 时钟源频率字段（F4 仍叫 FREQ，F7/H7 改 `SADD` 等打包在 CR2） |
| `OAR1`/`OAR2` | `OAR1`/`OAR2` | 从机地址 |
| **`DR`** | **`RXDR` / `TXDR`** | 数据寄存器拆成收/发两个 |
| **`SR1`/`SR2`** | **`ISR` + `ICR`** | 状态合并为 ISR，写 ICR 清标志 |
| **`CCR`** | **`TIMINGR`** | 时钟分频：v1 只有分频系数，v2 有 PRESC/SCLL/SCLH/SDADEL/SCLDEL 完整时序 |
| **`TRISE`** | （并入 TIMINGR） | 最大上升时间 |
| — | `TIMEOUTR` | SMBus 超时 |
| — | `PECR` | 预载与包错误计数 |

### 状态机差异

| 行为 | v1（F103） | v2（F407 起） |
|---|---|---|
| 收满一字节 | `SR1.RXNE` → 读 `DR` | `ISR.RXNE` → 读 `RXDR` |
| 发送完成 | `SR1.TXE` → 写 `DR`；总线空闲 `SR2.BUSY` | `ISR.TXE` → 写 `TXDR` |
| 检测从机地址命中 | `SR1.ADDR` → 读 `SR1`+`SR2` 清除 | `ISR.ADDR` → 写 `ICR.ADDRCF` 清除 |
| START 生成 | `CR1.START` | `CR2.START`（START/STOP 在 CR2） |
| 停止条件 | `CR1.STOP` | `CR2.STOP` |
| 错误 | `SR1.AF/BERR/OVR` | `ISR.NACKF/BER/ARLO/OVR` → `ICR` 清 |

::: warning 移植第一坑：START/STOP 换了地方
v1 的 START/STOP 在 `CR1`，v2 挪到 `CR2`。用宏封装的裸机代码最容易在这里翻车——编译能过，总线上什么都没有。
:::

### 时钟配置差异

v1 只需要设 `CCR`（TPR 字段在 CR2.FREQ）：

```c
// F103 @ PCLK1 = 36 MHz, 100 kHz 标准模式
I2C1->CR2 = 36;            // FREQ = 36 MHz
I2C1->CCR = 180;           // 36 MHz / (2 × 100 kHz) = 180
I2C1->TRISE = 37;          // 最大上升时间 1000 ns → 36 + 1
```

v2 要算完整的 `TIMINGR`（PRESC/SCLL/SCLH/SDADEL/SCLDEL），手算极易出错：

```c
// F407 I2C1 @ 100 kHz（常见值，来自 CubeMX）
I2C1->TIMINGR = 0x00C086CF;   // PRESC=0, SCLDEL=12, SDADEL=0, SCLH=135, SCLL=207
```

::: tip 用 CubeMX 生成 TIMINGR
v2 的时序参数用 CubeMX 或 ST 的 `i2c_timing_calc` 工具生成，**不要手算**。同一颗芯片换不同 I2C 时钟源（H7 可选独立 I2C 时钟）时 TIMINGR 必须重算。
:::

### DMA 行为差异

| 项目 | v1（F103） | v2（F407 起） |
|---|---|---|
| DMA 请求 | `I2C1_RX/TX` 固定通道 | 同名请求，但可经 DMAMUX 重映射（H7） |
| 硬件流控 | 无，靠 NACK/STOP | 有 `NBYTES` 字节计数，DMA 传完自动停 |
| 接收 | 收满一字节才触发，**容易丢字节** | `RXFT` FIFO 阈值触发，更平滑 |

移植要改什么：

1. 所有 `SR1/SR2` 判断改成 `ISR`，清除改写 `ICR`。
2. `DR` 拆成 `RXDR/TXDR`。
3. `CCR/TRISE` 换成 `TIMINGR`（用 CubeMX 生成）。
4. START/STOP 从 `CR1` 挪到 `CR2`。
5. HAL 层：`HAL_I2C_Master_Transmit()` 四代同名，**句柄实例换掉即可**；但 v1/v2 的底层 `I2C_TransferConfig` 对 CR2 的写法完全不同，所以必须用对应系列的 HAL 库，不能混用。

---

## ADC / DAC

| 项目 | F103 | F407 | F746 | H743 |
|---|---|---|---|---|
| ADC 数量/分辨率 | 2 × 12 bit | 3 × 12 bit | 3 × 12 bit | 3 × **16 bit** |
| 采样率 | ~1 MSPS/个 | ~2.4 MSPS/个 | **2.4 MSPS** | 高速模式更高（16 位下转换 8.5 周期） |
| 通道数 | 16 外部 + 2 内部 | 16 外部 + 3 内部（依型号） | 16 外部 + 3 内部 | 最多 20 外部 + 4 内部（依型号） |
| 多 ADC 模式 | 双模式（`CR1.DUALMOD[19:15]`） | 双/三重规则同步、交错（`ADC123_COMMON->CCR.MULTI[4:0]`） | 同 F4（`ADC_CCR.MULTI`） | 双/三重（`ADC12_COMMON->CCR.DUAL[4:0]` + `DAMDF` 数据格式 + `DELAY`；HAL 的 `ADC_MultiModeTypeDef` 多一个 `DualModeData` 字段） |
| DMA | ADC1/ADC2 共用 **DMA1_Channel1** 一条请求 | 各自流（`ADC1`→DMA2_Stream0/CH0 等） | 同 F4 | 经 DMAMUX（`ADC_CFGR.DMNGT` 选单次/循环） |
| DAC | **无** | 2 × 12 bit | 2 × 12 bit | 2 × 12 bit |

::: warning 移植第一坑：F103 没有 DAC
需要模拟输出的 F103 项目只能用 PWM + RC 滤波。迁到 F407/F746/H743 后应改用真 DAC（`DAC_HandleTypeDef`，输出通道 PA4/PA5）。反之，从 F4 降到 F103 会**直接缺外设**。
:::

移植要改什么：

1. ADC 时钟：F103 的 ADCCLK 最高 14 MHz（`CFGR.ADCPRE`，APB2/6）；F4/F7 的 ADCCLK 最高 36 MHz（`ADC_CCR.ADCPRE`，PCLK2 分频）；H7 的 `adc_ker_ck` 由 `RCC_D3CCIPR.ADCSEL` 选源再经 `ADC_CCR.PRESC` 分频，上限 36 MHz（BOOST=1）/ 20 MHz（BOOST=0）——**换芯片后采样率和分频系数要重算**。
2. 规则组/注入组寄存器名四代相近（`SQRx`/`JSQR`/`JDRx`/`DR`），但 **F4/F7 的 `CR1.RES`（bits25:24）和 H7 的 `CFGR.RES` 可选分辨率**（F407 12/10/8/6 bit；H743 原生 16 bit 可降到 14/12/10/8 bit 省时间）。
3. 多 ADC 模式别混：**F103 在 `CR1.DUALMOD[19:15]`**（没有 `ADC_CCR`）；**F4/F7 在 `ADC_CCR.MULTI[4:0]`**、结果经 `ADC_CDR`；H7 在 `ADC_CCR.DUAL`（`ADC12_COMMON`/`ADC3_COMMON` 各一份），数据排布查 RM0433。抄位表前务必对对应系列的头文件/参考手册。
4. **硬件校准只有 F103（`CR2.CAL`/`RSTCAL`）和 H7（`CR.ADCAL`）有**，F4/F7 没有校准位、也没有 `HAL_ADCEx_Calibration_Start`；F4/F7 用软件零点/增益补偿 + `VREFINT_CAL`，别照搬 F1 的校准代码。
5. HAL：`HAL_ADC_Start_DMA()` 签名相同，转换完成回调 `CpltCallback` 逻辑不变（H7 的通道配置多了 `Offset`/`OffsetSign` 等字段，CubeMX 生成的按新系列重生成）。

---

## CAN：bxCAN 与 FDCAN

| 项目 | F103 | F407 / F746 | H743 |
|---|---|---|---|
| 控制器 | 1 × bxCAN | 2 × bxCAN | 2 × **FDCAN** |
| 协议 | CAN 2.0B（标准/扩展帧） | 同左 | CAN 2.0B + **CAN FD** |
| 过滤器 | **14 个**（2 × 7 联组） | **28 个**（2 × 14 联组） | 2 × 28 个（FDCAN 过滤器独立） |
| 位时序 | BTR 寄存器 | 同左 | `NBTP/DBTP`（数据段可独立波特率） |
| 时钟源 | PCLK1（≤36 MHz） | PCLK1（≤45 MHz） | 独立内核时钟（可选 HSE） |

::: warning 移植第一坑：过滤器数量
F103 只有 14 个过滤器，F407/F746 有 28 个。过滤器编号 `FilterBank` 超过 13 的代码在 F103 上**直接失效**（HAL 会 assert 或静默不生效）。多节点总线项目从 F4 降到 F103 时，要合并过滤器或改用掩码模式。
:::

移植要改什么：

1. F103 → F407：`FDCAN` 相关 API 不变（bxCAN HAL 同名），只是过滤器上界从 14 变 28。
2. F407 → H743：**bxCAN 换成 FDCAN**，句柄类型 `CAN_HandleTypeDef` → `FDCAN_HandleTypeDef`，初始化结构体字段全换（`Init.BitTiming` → `Init.BitTiming` + `Init.DataBitTiming`），这是真正要重写的移植。
3. 时钟：H7 的 FDCAN 时钟来自 `RCC_FDCANCLKSEL`，可选 HSE/PCLK/HCLK——**位时序按新时钟重算**。
4. 参考 [CAN 详解](/peripherals/can)。

---

## USB：PMA 缓冲与 OTG

| 项目 | F103 | F407 / F746 | H743 |
|---|---|---|---|
| 控制器 | USB FS **设备**（无 Host） | OTG FS + OTG HS | 2 × OTG（FS/HS，内置 HS PHY） |
| 缓冲 | **PMA**：64 字节专用 SRAM，CPU 以 16 位访问 | OTG 内置 FIFO（FS 1.25 KB / HS 4 KB 级） | 内置 FIFO 更大 |
| 主机模式 | 无 | 有（OTG） | 有 |
| HS 支持 | 无 | 外部 ULPI PHY（F407 需外挂） | 内置 PHY |

::: warning 移植第一坑：PMA 访问
F103 的 USB 包缓冲在 PMA，访问必须按 16 位对齐、地址错位（`uint32_t` 写 16 位有效），HAL 用 `USB_SIL_Write()` 之类封装。F4 之后 OTG 有内部 FIFO，**PMA 相关代码全部作废**，改用 `USBD_LL_Transmit()`。ST 的 USB 库（`STM32_USB_Device_Library`）在 F4 上要换 `usbd_conf.c` 的底层实现。
:::

移植要改什么：

1. 设备库的 `usbd_conf.c` / `usbd_desc.c` 底层完全重写（OTG 初始化序列与 PMA 写入不同）。
2. 端点号与 FIFO 大小的映射要按新芯片的 OTG 规格重配。
3. 从 F407 降到 F103：**丢主机模式和 HS**，只能做全速设备，且要换回 PMA 版底层。
4. 参考 [USB 详解](/peripherals/usb)。

---

## RTC 与备份寄存器

| 项目 | F103 | F407 | F746 / H743 |
|---|---|---|---|
| RTC 寄存器 | `CRH/CRL/PRER/DIVH/DIVL/ALRH/ALRL`（老式） | `TR/DR/ISR/PRER/ALRMAR`（新式） | 同 F4 |
| 预分频 | PREDIV_A + PREDIV_B | PREDIV（32 位一次算完） | 同左 |
| 日历格式 | 只有 BCD | BCD，ISR 里 FMT 选 12/24 h | 同左 |
| 备份寄存器 | **10 × 16 bit**（BKP_DR1–10） | **20 × 32 bit**（BKP_DR1–20） | **32 × 32 bit** + 4 KB BKP SRAM |
| 唤醒源 | 闹钟 + 引脚 | 闹钟 + 时间戳 + 二级唤醒 | 更多（含 RTC_CALIB） |

::: warning 移植第一坑：老式 RTC 寄存器
F103 的 RTC 初始化要写 `CRL` 的 RTOFF/RSF 位等，`PRER` 分成 `PRERH/PRERL`。F4 起是 `ISR` + `PRER` 单寄存器，**初始化序列完全不同**。HAL 的 `HAL_RTC_Init()` 已屏蔽，但裸机代码要重写。
:::

移植要改什么：

1. 备份寄存器：F103 的 `BKP->DRx` 是 16 位，F4 是 32 位——存 32 位标志的代码要拆两半或换寄存器。
2. 备份域写保护：`RCC->BDCR` 的 DBP 位解锁序列四代类似，但 F7/H7 的备份 SRAM 还要开 `BKPSRAMEN`。
3. HAL：`HAL_RTC_SetTime()/SetDate()` 签名不变，直接可用。
4. 参考 [RTC 详解](/peripherals/rtc)。

---

## 看门狗（IWDG / WWDG）

| 项目 | F103 | F407 / F746 / H743 |
|---|---|---|
| IWDG 寄存器 | `KR/PR/RLR/SR` | **完全相同** |
| WWDG 寄存器 | `CR/CFR/CSR` | **完全相同** |
| 时钟源 | LSI（30–60 kHz，典型 40 kHz） | 同左 |

::: tip 最容易移植的外设
看门狗的寄存器和 HAL 接口（`HAL_IWDG_Start()`/`HAL_WWDG_Start()`）四代**完全一致**，是换芯片时最不用动的部分。唯一要核对的是 LSI 实际频率——F103 典型 40 kHz，H7 也是 40 kHz，超时时间计算公式通用。
:::

移植要改什么：

- 基本不用改。只需确认新芯片的 LSI 典型值（datasheet 的 "LSI frequency"），重算超时时间：

```
t_IWDG ≈ (4 × 2^PR × RLR) / LSI
```

---

## FSMC / FMC / 外部存储

| 项目 | F103 | F407 | F746 / H743 |
|---|---|---|---|
| 控制器 | **FSMC**（F103C8 等小封装无 FSMC） | FSMC | **FMC**（含 SDRAM） |
| 支持设备 | SRAM/NOR/NAND/PSRAM | 同左 + SDRAM？F407 有 SDRAM 控制器 | SRAM/NOR/NAND/PSRAM/**SDRAM** |
| 片选数量 | 2–4 个存储块 | 同左 | 更多 |
| LCD 接口 | 无（需 GPIO 模拟） | 无专用 | **LTDC** + DMA2D 硬件叠加 |

::: warning 移植注意
- F103C8T6（48 脚）**没有 FSMC 引脚**，用 FSMC 的项目至少要 F103VET6 这类 100 脚型号。
- FSMC → FMC：寄存器名从 `BTCR/BTR/PMEM` 变成 `BCR/BTR/PCR/...` 结构类似但**位定义有差异**，SDRAM 部分是全新的（`SDCR/SDTR/SDCMR`）。
- F746/H743 有 LTDC，可以直接驱动 RGB 屏；F103/F407 只能用 FSMC 模拟 8080 时序或软件 SPI。
:::

移植要改什么：

1. 外扩 SRAM/NOR：时序参数（地址建立/数据建立等待周期）按新总线频率重算——F407 的 HCLK 168 MHz 下等待周期要比 F103 的 72 MHz 多。
2. SDRAM：F103/F407（无 FMC SDRAM）项目换到 F746/H743 后应改用片内 SDRAM 控制器，初始化序列（`SDCMR` 的模式寄存器配置）全新。
3. 参考 [FSMC/FMC 与外部存储](/peripherals/fsmc)。

---

## 调试与排错

| 症状 | 可能原因 | 解决 |
|---|---|---|
| I2C 总线毫无反应 | v2 的 START 写在了 `CR1`（应写 `CR2`） | 改 `CR2.START`；或检查 `TIMINGR` 是否用 CubeMX 生成 |
| I2C 收到数据但地址匹配中断不断 | v2 清 ADDR 要写 `ICR.ADDRCF`，不是读 SR1/SR2 | 写 ICR 清标志 |
| 串口收到乱码/只收到一个字节 | 还在按 F1 读 `SR` 再读 `DR`，F7/H7 上 `DR` 已不存在 | 改读 `ISR` + `RDR` |
| 重映射不生效 | F103 忘开 `AFIOEN`；或把 F1 的 remap 代码带到 F4 | F103 开 AFIO；F4 改用 `AFR` |
| CAN 过滤器编号 >13 无效 | F103 只有 14 个过滤器 | 合并过滤器或换 F407 |
| DAC 无输出 | 用了 F103（无 DAC） | 换 F4/F7/H7 或用 PWM+RC |
| USB 枚举失败 | F407 上仍用 PMA 写入函数 | 换 OTG 底层（`usbd_conf.c`） |
| F4 上 SPI 阈值代码编译不过 | F4 SPI 无 FIFO，HAL 无 `FTHLV` API | 删阈值设置，或换 F7/H7 |
| H7 上 DMA 请求不触发 | 没配 DMAMUX | 配 `DMAMUX1_Channelx->CCR.MUX` |

---

## 思考题

1. 从 F103 移植到 F407，GPIO 初始化代码里**哪三处必须改**？（提示：AFIO、复用选择、时钟位）
<details>
<summary>答案</summary>

1. 删掉 `RCC_APB2ENR_AFIOEN`，改开 `SYSCFG` 时钟；
2. 删掉 `GPIO_PinRemapConfig()`，改设 `GPIO_InitStruct.Alternate = GPIO_AFx_...`；
3. GPIO 时钟从 `APB2ENR.IOPxEN` 改为 `AHB1ENR.GPIOxEN`（F4）。
</details>

2. 为什么 I2C v2 的 `TIMINGR` 不建议手算？
<details>
<summary>答案</summary>

v2 把上升/下降时间（SDADEL/SCLDEL）、同步段、高低电平（SCLH/SCLL）和预分频（PRESC）全部拆成独立字段，还要结合 I2C 内核时钟源频率计算；手算容易漏字段导致总线时序不满足规格（如 SCL 高电平不足）。CubeMX/官方工具按目标速率和时钟源直接生成整组字段，可靠得多。
</details>

3. F103 的备份寄存器是 10 × 16 位，F407 是 20 × 32 位。要在备份域存一个 32 位的设备 ID 和两个 16 位计数器，两代芯片分别怎么存？
<details>
<summary>答案</summary>

F103：设备 ID 拆到两个相邻的 16 位寄存器（如 DR1 高 16 位 + DR2 低 16 位），两个计数器各占一个 DR；共占 3 个寄存器，读写时注意字节序。
F407：设备 ID 占一个 32 位 DR，两个计数器可打包进另一个 32 位 DR（或各占一个）；共 2 个寄存器。
</details>

4. 为什么说看门狗是"最容易移植的外设"？它有没有例外？
<details>
<summary>答案</summary>

因为 IWDG/WWDG 的寄存器（KR/PR/RLR/SR、CR/CFR/CSR）和 HAL 接口在四代中完全一致。例外是超时时间计算依赖 LSI 实际频率，不同批次/系列的 LSI 典型值虽都是 40 kHz，但 datasheet 给出的范围可能不同，量产前应用实际测量的 LSI 校准超时。
</details>

5. 一个 F103 项目用了 15 个 CAN 过滤器，想换到 F407，代码需要改吗？反过来呢？
<details>
<summary>答案</summary>

F103 → F407：不用改逻辑，F407 有 28 个过滤器，15 个都能用（只是 FilterBank 编号在 HAL 里会自动分配到 0–27 范围）。
F407 → F103：必须改，F103 只有 14 个过滤器，第 15 个会失效；要合并过滤器、改用掩码模式，或减少过滤规则。
</details>
