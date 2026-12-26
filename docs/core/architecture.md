---
title: Cortex-M 内核与总线架构
outline: deep
---

# Cortex-M 内核与总线架构

## 学习目标

读完本章，你应该能够：

- 说出 Cortex-M3 / M4 / M7 在流水线、FPU、DSP 指令、MPU、Cache/TCM 上的差异，并对应到 F103 / F407 / H743；
- 看懂 STM32 内部框图，指出 CPU、SRAM、Flash 控制器、DMA、AHB/APB 桥各自的位置与外设挂载关系；
- 背出 F103 的 AHB / APB1 / APB2 时钟域划分（外设各挂哪条总线、最大频率多少），并知道 F4 / H7 的变化；
- 解释总线矩阵与 DMA 端口：为什么 DMA 搬数据时 CPU 可以不参与，什么时候会"抢总线"；
- 会用位带（bit-band）别名区做单比特原子读写，并知道 F1/F4 有、H7 没有以及替代方案。

---

## 一、硬件原理

### 1.1 三颗主线芯片：同一套指令集，三种内核

本手册主线是 **STM32F103C8T6**（Cortex-M3），进阶参照 **STM32F407VGT6**（Cortex-M4F）与 **STM32H743VIT6**（Cortex-M7）。三者都是 ARMv7-M / ARMv7E-M 架构、都跑 Thumb-2 指令集，但内核微架构差别很大：

| 项目 | F103（Cortex-M3） | F407（Cortex-M4F） | H743（Cortex-M7） |
|------|-------------------|--------------------|--------------------|
| 流水线 | 3 级（取指/译码/执行） | 3 级 | **6 级双发射** + 分支预测 |
| 最高主频 | 72 MHz | 168 MHz | 480 MHz |
| FPU | **无**，浮点全靠软浮点库 | 单精度 `FPv4-SP`，硬件除法/开方 | 单精度 + 双精度 `FPv5-SP/DP` |
| DSP 指令 | 无（只有单周期乘法、硬件除法） | **有**（SIMD、饱和运算、MAC） | 有，且与 FPU 流水线融合 |
| Cache / TCM | 无 | 无 | 16 KB I-Cache + 16 KB D-Cache，ITCM 64 KB / DTCM 128 KB |
| MPU | 未实现（Cortex-M3 的 MPU 是可选件） | 8 区域 | 16 区域（含子区域） |
| 总线出口 | I-Code / D-Code / System 三条 AHB-Lite | 同左 + 64 位总线矩阵 | AXI 64 位矩阵 + AHB/APB |
| 典型 DMIPS | 1.25 DMIPS/MHz | 1.25 DMIPS/MHz（+FPU/DSP） | 2.14 DMIPS/MHz |

**为什么 M7 主频能到 480 MHz？** 关键不在"流水线更长"，而在于：

- **双发射**：一个周期能退休 2 条指令，IPC（每周期指令数）接近 2；
- **分支预测 + 指令预取**：跳转不再整条流水线冲刷，Cortex-M3 上一次条件跳转未命中要停 1~3 个周期；
- **I-Cache / D-Cache**：480 MHz 下从外部总线取指根本喂不饱流水线，必须用片内 Cache 挡住；
- **TCM**：代码放 ITCM、栈和临界数据放 DTCM，访问零等待、且不占用 AXI 总线带宽。

### 1.2 FPU 与 DSP 指令：F4/H7 多出来的两个"硬核"

**FPU（浮点单元）**：F407 起 STM32 才有硬件单精度浮点。没有 FPU 的 F103 上，`float a = 1.0f / 3.0f;` 会链接进软浮点库，一条除法可能变成几十条指令。FPU 有两个工程要点：

- 首次使用浮点前，Cortex-M4/M7 的 `CPACR`（协处理器访问控制寄存器）要放开 CP10/CP11，否则触发 UsageFault——HAL 启动代码里已处理，裸机编程容易漏；
- FPU 采用**惰性入栈（lazy stacking）**：中断发生时不立刻保存浮点寄存器，等中断里真的用了 FPU 才保存，节省中断延迟（`FPCCR.ASPEN/LSPEN` 位控制）。

**DSP 指令**：M4/M7 在普通整数指令之外增加了：

- **SIMD**：一条指令同时处理两个 16 位数据（如 `QADD16`、`SADD8`）；
- **饱和运算**：`SSAT`/`USAT`，加减溢出时钳位到边界而不是回绕，音频算法必需；
- **单周期 MAC**：`SMULBB`、`SMLAL` 等 16×16→32 乘加，滤波器一个乘加一条指令；
- **SIMD 与定点 Q 格式**：CMSIS-DSP 库（`arm_math.h`）完全建立在这些指令上——同一段 FIR 滤波，M4 上比 M3 快 3~5 倍。

::: tip 迁移提示
F103 上跑 DSP 算法，要么忍受软浮点，要么手写定点 Q15/Q31。移植到 F407 后只要把 `float` 打开、链接 CMSIS-DSP，性能立刻上一个台阶。详见 [系列迁移指南](/guide/introduction)。
:::

### 1.3 MPU：内核里的"内存围栏"

MPU（Memory Protection Unit）把 4 GB 地址空间切成若干区域，为每块区域指定**权限**（特权/非特权、可读/可写/可执行）和**属性**（Cacheable、Bufferable、Device）。用途：

- 把栈区域设为"非执行"（XN），防止缓冲区溢出后跳进数据区执行 shellcode；
- RTOS 内核区与任务区隔离，任务跑飞时触发 `MemManage Fault` 而不是静默破坏内核数据；
- 统一外设区域为 Device 属性，禁止硬件预取读副作用（读 FIFO 类寄存器会真的弹出数据）。

F103 没有 MPU，F407 有 8 个区域，H743 有 16 个区域（还能再切子区域）。普通裸机程序不开 MPU（`MPU->CTRL = 0` 时行为与无 MPU 完全一致），所以对 F103 用户来说它是个"背景知识"。

### 1.4 STM32 芯片内部框图

以 F103 为例，把数据手册 Figure 1 简化成一张"谁挂在哪"的图：

```mermaid
graph TB
    subgraph CORE["Cortex-M3 内核"]
        CPU["CPU 核心<br/>NVIC / SysTick / 调试接口"]
    end

    CPU -->|"I-Code 取指"| BM["总线矩阵<br/>(Bus Matrix, 64 bit)"]
    CPU -->|"D-Code 读写数据"| BM
    CPU -->|"System 总线"| BM

    BM <--> SRAM["SRAM 20 KB<br/>0x2000_0000"]
    BM <--> FLASHP["Flash 接口 + 预取缓冲<br/>0x0800_0000 (64 KB)"]
    BM <--> AHB["AHB 总线 (HCLK 72 MHz)"]

    AHB --> DMA["DMA1 (7 通道)<br/>DMA2 (5 通道, 大容量)"]
    AHB --> BR1["AHB→APB1 桥<br/>(PCLK1 ≤ 36 MHz)"]
    AHB --> BR2["AHB→APB2 桥<br/>(PCLK2 ≤ 72 MHz)"]

    BR1 --> APB1["APB1: TIM2~5 · USART2/3<br/>I2C1/2 · SPI2 · bxCAN · USB<br/>PWR · BKP · 看门狗"]
    BR2 --> APB2["APB2: AFIO · GPIOA~G<br/>USART1 · TIM1 · SPI1<br/>ADC1/2"]

    DMA -->|"独立 master 端口<br/>不占 CPU 时钟"| AHB
```

几个关键位置关系：

- **Flash 控制器**（`FLASH_R`，`0x4002_2000`）挂在 AHB 上，但 CPU 取指走的是专门的 I-Code 总线——Flash 慢，所以有**预取缓冲 + 等待周期（wait state）**机制，详见 [时钟系统与 RCC](/core/clocks)；
- **SRAM** 直连总线矩阵，CPU 与 DMA 都能访问它——这正是 DMA 能"搬数据"的前提；
- **DMA** 挂在 AHB 上，是一个独立的 bus master（总线主机），它自己发起读写，不需要 CPU 逐字节参与；
- **APB1 / APB2 是两条"低速支路"**，通过 AHB→APB 桥从 AHB 分出来，频率可分别分频。

### 1.5 F103 的时钟域划分：AHB / APB1 / APB2

这是 F1 最常考、也最容易配错的表（主频 72 MHz 时）：

| 总线 | 时钟名 | 最大频率 | 挂载外设 | 使能寄存器 |
|------|--------|---------|----------|-----------|
| **AHB** | HCLK | **72 MHz** | CPU、DMA1/DMA2、SRAM、Flash 接口、CRC、（大容量：FSMC、SDIO） | `RCC->AHBENR` |
| **APB1** | PCLK1 | **36 MHz** | TIM2/3/4/5、USART2/3、I2C1/2、SPI2、bxCAN、USB、PWR、BKP、IWDG、WWDG、（XL：DAC、TIM6/7） | `RCC->APB1ENR` |
| **APB2** | PCLK2 | **72 MHz** | AFIO、GPIOA~GPIOG、USART1、TIM1、SPI1、ADC1/2、（大容量：TIM8） | `RCC->APB2ENR` |

三条总线的频率关系（配置好之后）：

```
SYSCLK 72 MHz ──HPRE=/1──> HCLK 72 MHz（AHB）
                              ├──PPRE1=/2──> PCLK1 36 MHz（APB1）
                              └──PPRE2=/1──> PCLK2 72 MHz（APB2）
```

::: warning 为什么 APB1 只有 36 MHz？
这是硅工艺决定的硬限制：APB1 上的外设（UART、I2C、定时器）逻辑更老、最高只到 36 MHz。**把 PCLK1 配到 40 MHz 系统不会报错，但会不稳定**——串口误码、I2C 时序漂移，而且这种错误示波器上很难看出来。配置时 `PPRE1` 必须是 `/2`。
:::

**F4 / H7 的划分变化（先记结论，详见第四节）**：

| 项目 | F103 | F407 | H743 |
|------|------|------|------|
| AHB 高速域 | 1 条（72 MHz） | AHB1（GPIO、DMA、RCC、CRC）/ AHB2（OTG_FS、DCMI、RNG）/ AHB3（FSMC），均 168 MHz | AXI（240 MHz）+ AHB1~AHB4，最高 240 MHz |
| APB 域 | APB1 36 / APB2 72 | APB1 42 / APB2 84 | APB1L、APB1H、APB2、APB3、APB4，均 120 MHz |
| GPIO 时钟 | **APB2** | **AHB1** | **AHB4** |
| 定时器时钟 | APB1/APB2 预分频≠1 时 ×2 | 同 F1（`TIMPRE` 位可改规则） | D1/D2 域规则更复杂 |

### 1.6 总线矩阵与 DMA 端口

**总线矩阵（bus matrix）**是芯片内部的交叉开关：多个 master（CPU 的三条总线、DMA1、DMA2、以太网 DMA 等）可以同时访问不同的 slave（SRAM、Flash、外设），互不阻塞；但如果**两个 master 同时访问同一个 slave**，就要排队仲裁。

F103 的仲裁规则很简单：**CPU 的 D-Code/System 总线优先级高于 DMA**。这意味着：

```text
场景 A：CPU 空转（while 等待），DMA 搬 SRAM → SRAM
        DMA 独占总线，带宽拉满，CPU 几乎不受影响（只占总线周期，不占指令周期）

场景 B：CPU 正在密集读写 SRAM，DMA 同时搬同一块 SRAM
        两者轮流访问，DMA 变慢，CPU 也慢一点 —— 这就是"抢总线"

场景 C：DMA 搬 Flash → 外设，CPU 同时从 Flash 取指
        Flash 控制器同一时刻只能服务一个，互相等待
```

工程结论：

1. **DMA 真正的价值是"省 CPU"而不是"变快"**——CPU 可以去睡（低功态）或算别的；
2. 大块数据优先搬 **SRAM↔SRAM / 外设↔SRAM**，尽量避免让 DMA 和 CPU 抢同一块存储；
3. 搬运期间把源/目的缓冲标记为 `volatile` 或用内存屏障，否则编译器可能把变量缓存在寄存器里，读到旧值。

**DMA 端口与请求映射（F103）**：F103 的 DMA1 有 **7 个通道**，每个通道绑定固定的硬件请求源（**没有 DMAMUX**，想换请求只能换通道）：

| 通道 | 硬件请求（部分） |
|------|-----------------|
| Ch1 | ADC1 |
| Ch4 | USART1_TX |
| Ch5 | USART1_RX |
| Ch6 | USART2_RX、I2C1_RX |
| Ch7 | USART2_TX、I2C1_TX |

（完整表见 RM0008 "DMA1 request mapping"，SPI/TIM 等请求按密度型号不同。）

### 1.7 位带（bit-band）别名区：单比特的原子访问

Cortex-M3/M4 把 SRAM 和外设各划出 1 MB，**为其中每一个比特在别处生成一个 32 位的"别名单元"**：写这个别名单元，硬件直接修改原比特，天然原子，不会被中断打断。

```text
外设位带别名区：0x4200_0000 ~ 0x43FF_FFFF  ← 映射 0x4000_0000 ~ 0x400F_FFFF 的每一位
SRAM 位带别名区：0x2200_0000 ~ 0x23FF_FFFF  ← 映射 0x2000_0000 ~ 0x200F_FFFF 的每一位

换算公式：
    别名地址 = 基址(0x4200_0000 / 0x2200_0000)
             + (目标字节地址 − 0x4000_0000 或 0x2000_0000) × 32
             + 位号 × 4
```

**计算示例**：`GPIOC->ODR`（`GPIOC` 基址 `0x4001_1000`，`ODR` 偏移 `0x0C`，所以地址是 `0x4001_100C`）的 bit13：

```text
字节偏移 = 0x4001_100C − 0x4000_0000 = 0x1_100C
别名地址 = 0x4200_0000 + 0x1_100C × 32 + 13 × 4
         = 0x4200_0000 + 0x22_0180 + 0x34
         = 0x4222_01B4
```

> 别把 GPIO 基址记混：F103 的 GPIOA 是 `0x4001_0800`、GPIOC 是 `0x4001_1000`，`0x4001_080C`（+ `0x0C`）是 **GPIOA->ODR**。换哪个 GPIO，地址就跟着换。

向 `0x4222_01B4` 写 1 → `GPIOC->ODR.13 = 1`；写 0 → 清零。读它返回 0 或 1（占满整个 32 位字）。**每个比特独占 4 字节别名空间**——1 MB 外设正好展开成 128 MB 别名区，地址不重叠。

**限制（背下来，面试常问）**：

1. 只对 `0x4000_0000~0x400F_FFFF` 和 `0x2000_0000~0x200F_FFFF` 有效，**超出范围写入直接 BusFault**（F4 的 CCM RAM 在 `0x1000_0000`，不在位带区！）；
2. 必须是 **32 位对齐的字访问**，不能拿别名地址当 `uint8_t*` 用；
3. **Cortex-M7（H743）取消了位带**，地址空间被 TCM/Cache 体系取代——`0x42xx_xxxx` 在 H7 上不是合法外设地址。

---

## 二、寄存器精讲：时钟使能寄存器就是"挂载位置"的体现

外设挂在哪条总线上，直接决定它由哪个 `ENR` 位控制。**不开时钟 = 外设的时钟树被门控 = 读它永远是 0、写它没有任何效果**——这是新手第一大坑（GPIO 章的初始化步骤第 1 步就是开时钟，原因在此）。

### 2.1 `RCC->APB2ENR`（F103，偏移 0x18）

| 位 | 位域名 | 复位值 | 含义 |
|----|--------|-------|------|
| 0 | `AFIOEN` | 0 | AFIO 时钟（复用/重映射/事件输出，F1 独有） |
| 2 | `IOPAEN` | 0 | GPIOA |
| 3 | `IOPBEN` | 0 | GPIOB |
| 4 | `IOPCEN` | 0 | GPIOC（Blue Pill 的 PC13 在这） |
| 5 | `IOPDEN` | 0 | GPIOD |
| 6 | `IOPEEN` | 0 | GPIOE |
| 7 | `IOPFEN` | 0 | GPIOF |
| 8 | `IOPGEN` | 0 | GPIOG |
| 9 | `ADC1EN` | 0 | ADC1 |
| 10 | `ADC2EN` | 0 | ADC2 |
| 11 | `TIM1EN` | 0 | TIM1（高级定时器） |
| 12 | `SPI1EN` | 0 | SPI1 |
| 13 | `TIM8EN` | 0 | TIM8（仅大容量） |
| 14 | `USART1EN` | 0 | USART1 |

### 2.2 `RCC->APB1ENR`（F103，偏移 0x1C）

| 位 | 位域名 | 复位值 | 含义 |
|----|--------|-------|------|
| 0 | `TIM2EN` | 0 | TIM2 |
| 1 | `TIM3EN` | 0 | TIM3 |
| 2 | `TIM4EN` | 0 | TIM4 |
| 11 | `WWDGEN` | 0 | 窗口看门狗 |
| 14 | `SPI2EN` | 0 | SPI2（注意：SPI1 在 APB2！） |
| 17 | `USART2EN` | 0 | USART2 |
| 18 | `USART3EN` | 0 | USART3 |
| 21 | `I2C1EN` | 0 | I2C1 |
| 22 | `I2C2EN` | 0 | I2C2 |
| 23 | `USBEN` | 0 | USB 设备 |
| 25 | `CANEN` | 0 | bxCAN |
| 27 | `BKPEN` | 0 | 备份寄存器 |
| 28 | `PWREN` | 0 | 电源控制（`PWR_CR`，进待机/停机必开） |

### 2.3 `RCC->AHBENR`（F103，偏移 0x14）

| 位 | 位域名 | 复位值 | 含义 |
|----|--------|-------|------|
| 0 | `DMA1EN` | 0 | DMA1 |
| 1 | `DMA2EN` | 0 | DMA2（大容量才有） |
| 2 | `SRAMEN` | 1 | SRAM 时钟（复位默认开） |
| 4 | `FLITFEN` | 1 | Flash 接口（复位默认开） |
| 6 | `CRCEN` | 0 | CRC 计算单元 |
| 8 | `FSMCEN` | 0 | FSMC（大容量/互联型） |
| 10 | `SDIOEN` | 0 | SDIO（大容量） |

::: warning "读回一次"不是玄学
`RCC->APB2ENR |= RCC_APB2ENR_IOPCEN;` 之后立刻配置 `GPIOC->CRH`，在某些流水线/预取配置下可能赶不上时钟生效。加一行 `(void)RCC->APB2ENR;` 强制读回，保证写入已落到总线上——HAL 的 `__HAL_RCC_GPIOC_CLK_ENABLE()` 内部就是这么做的。
:::

### 2.4 位带宏的实现逐行拆解

```c
/* 把 32 位 word 中的第 bit 位映射为一个"可直接读写的 uint32_t 指针" */
#define BITBAND(addr, bit)                                                \
    ((volatile uint32_t *)(0x42000000UL                                  \
        + (((uint32_t)(addr) - 0x40000000UL) << 5)   /* 字节偏移 × 32 */   \
        + ((uint32_t)(bit) << 2)))                   /* 位号 × 4   */

#define SRAM_BITBAND(addr, bit)                                           \
    ((volatile uint32_t *)(0x22000000UL                                  \
        + (((uint32_t)(addr) - 0x20000000UL) << 5)                       \
        + ((uint32_t)(bit) << 2)))
```

- `× 32` 写成 `<< 5`、`× 4` 写成 `<< 2`：编译期常量移位，零开销；
- 返回的是**指针**，所以 `*BITBAND(&GPIOC->ODR, 13) = 1;` 就是一次 32 位写；
- 传入的地址必须是外设/SRAM 区内的**任意字节地址**（不要求对齐到字），硬件取其所在字对齐基址再换算。

---

## 三、代码实战

### 3.1 开时钟：错误示范 vs 正确姿势

```c
#include "stm32f103xb.h"

/* ❌ 错误写法：先配引脚、后开时钟
 *   GPIOC 的 APB2 时钟被门控时，写 CRH 的值会被总线丢弃（写操作无响应），
 *   结果是"代码执行了但配置没生效"，最难查的一类 bug */
void GPIO_Init_Bad(void)
{
    GPIOC->CRH &= ~(0xFU << (13 * 4));
    GPIOC->CRH |=  (0x2U << (13 * 4));   // 时钟没开，这段白写
    RCC->APB2ENR |= RCC_APB2ENR_IOPCEN;  // 太晚了
}

/* ✅ 正确写法：先开时钟 → 读回确认 → 再配寄存器 */
void GPIO_Init_Good(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_IOPCEN;
    (void)RCC->APB2ENR;                  // 读回屏障，确保时钟已生效

    GPIOC->CRH &= ~(0xFU << (13 * 4));
    GPIOC->CRH |=  (0x2U << (13 * 4));
}
```

### 3.2 位带操作（寄存器版 · F103 / F407 通用）

```c
#include "stm32f103xb.h"

#define BITBAND(addr, bit)                                                \
    ((volatile uint32_t *)(0x42000000UL                                  \
        + (((uint32_t)(addr) - 0x40000000UL) << 5)                       \
        + ((uint32_t)(bit) << 2)))

int main(void)
{
    volatile uint32_t *led = BITBAND(&GPIOC->ODR, 13);   // 0x4222_01B4

    RCC->APB2ENR |= RCC_APB2ENR_IOPCEN;
    (void)RCC->APB2ENR;
    GPIOC->CRH &= ~(0xFU << (13 * 4));
    GPIOC->CRH |=  (0x2U << (13 * 4));                  // PC13 推挽输出

    while (1) {
        *led = 0;        // 点亮：一次 32 位写，硬件直接改 ODR.13，原子
        for (volatile uint32_t i = 0; i < 500000U; i++) {}
        *led = 1;        // 熄灭
        for (volatile uint32_t i = 0; i < 500000U; i++) {}
    }
}
```

::: warning 位带不是"更快"
位带写和 `GPIOC->BSRR = (1U << 13)` 一样都是**单次原子写**，速度没有优势。它的独特价值在于：**对任意比特做"读-改-写"语义时仍然原子**，比如 `if (*flag_bitband) {...}` 这种读取。能用 `BSRR` 的场合优先用 `BSRR`（见 [GPIO 详解](/peripherals/gpio)）。
:::

### 3.3 DMA 端口实战：Flash → SRAM 搬运 256 字节

::: code-group

```c [寄存器版 · F103]
#include "stm32f103xb.h"

static const uint8_t src[256] = { 0, 1, 2, /* ... 全局常量，实际放在 Flash */ };
static       uint8_t dst[256];                    /* 未初始化 → .bss，放 SRAM */

void DMA_MemCopy_Start(void)
{
    /* 1. DMA 挂在 AHB，开 AHBENR 的 bit0 */
    RCC->AHBENR |= RCC_AHBENR_DMA1EN;
    (void)RCC->AHBENR;

    /* 2. 先关通道再配置（DMA 规定 EN=0 时才允许写 CCR/CMAR/CPAR/CNDTR） */
    DMA1_Channel1->CCR &= ~DMA_CCR_EN;

    DMA1_Channel1->CMAR  = (uint32_t)src;   /* 存储器地址 = 源 */
    DMA1_Channel1->CPAR  = (uint32_t)dst;   /* 外设地址   = 目的（mem2mem 约定） */
    DMA1_Channel1->CNDTR = 256U;            /* 字节数，启动后递减到 0 */

    DMA1_Channel1->CCR = DMA_CCR_MEM2MEM    /* 存储器→存储器模式（不看硬件请求） */
                       | DMA_CCR_DIR        /* DIR=1：从存储器读、写向外设地址 */
                       | DMA_CCR_MINC       /* 源地址自增 */
                       | DMA_CCR_PINC       /* 目的地址自增 */
                       | DMA_CCR_TCIE;      /* 传输完成中断（可选） */

    DMA1_Channel1->CCR |= DMA_CCR_EN;       /* 3. 置 EN 启动，此后 CPU 可去干别的 */

    /* 轮询等待：CNDTR 从 256 递减到 0 即完成 */
    while (DMA1_Channel1->CNDTR != 0U) { }

    DMA1_Channel1->CCR &= ~DMA_CCR_EN;      /* 单次传输后关掉，避免重复触发 */
}
```

```c [HAL 版 · F103]
#include "stm32f1xx_hal.h"

static DMA_HandleTypeDef hdma;
static const uint8_t src[256] = { 0, 1, 2, /* ... */ };
static       uint8_t dst[256];

void DMA_MemCopy_Start(void)
{
    __HAL_RCC_DMA1_CLK_ENABLE();            /* 等价 RCC->AHBENR |= DMA1EN */

    hdma.Instance                 = DMA1_Channel1;
    hdma.Init.Direction           = DMA_MEMORY_TO_MEMORY;  /* 对应 CCR.MEM2MEM */
    hdma.Init.PeriphInc           = DMA_PINC_ENABLE;       /* 对应 CCR.PINC   */
    hdma.Init.MemInc              = DMA_MINC_ENABLE;       /* 对应 CCR.MINC   */
    hdma.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
    hdma.Init.MemDataAlignment    = DMA_MDATAALIGN_BYTE;
    hdma.Init.Mode                = DMA_NORMAL;
    hdma.Init.Priority            = DMA_PRIORITY_HIGH;
    HAL_DMA_Init(&hdma);                   /* 写 CCR 各位 */

    HAL_DMA_Start(&hdma, (uint32_t)src, (uint32_t)dst, 256); /* 写 CMAR/CPAR/CNDTR 并置 EN */

    while (DMA1_Channel1->CNDTR != 0U) { } /* 等传输完成（HAL 未开中断时轮询最直接） */

    HAL_DMA_Stop(&hdma);                   /* 清 EN */
}
```

:::

逐行对照：

| HAL 调用 | 背后的寄存器操作 |
|----------|-----------------|
| `__HAL_RCC_DMA1_CLK_ENABLE()` | `RCC->AHBENR \|= RCC_AHBENR_DMA1EN` + 读回屏障 |
| `hdma.Init.Direction = DMA_MEMORY_TO_MEMORY` | `CCR.MEM2MEM = 1` |
| `hdma.Init.MemInc = DMA_MINC_ENABLE` | `CCR.MINC = 1` |
| `HAL_DMA_Start(...)` | 写 `CMAR`/`CPAR`/`CNDTR`，再 `CCR.EN = 1` |
| `HAL_DMA_Stop(...)` | `CCR.EN = 0` |

---

## 四、系列差异：F1 vs F4 vs H7

| 项目 | F103 (M3) | F407 (M4F) | H743 (M7) |
|------|-----------|------------|-----------|
| 总线结构 | 1×AHB + APB1/APB2 | 3×AHB + APB1/APB2，64 位总线矩阵 | AXI 矩阵 + AHB1~4 + APB1L/1H/2/3/4 |
| HCLK 上限 | 72 MHz | 168 MHz | 240 MHz（SYSCLK 480 MHz） |
| APB1 / APB2 | 36 / 72 MHz | 42 / 84 MHz | 120 / 120 MHz |
| GPIO 时钟门控 | `RCC->APB2ENR.IOPxEN` | `RCC->AHB1ENR.GPIOxEN` | `RCC->AHB4ENR.GPIOxEN` |
| DMA | DMA1 7 通道，请求固定 | DMA1/DMA2 各 8 流，请求固定 | DMA1/DMA2 各 8 流 + **DMAMUX** 可重映射 |
| 位带 | **有** | **有** | **无**（用 `BSRR`/原子指令替代） |
| Cache/TCM | 无 | 无 | I/D-Cache + ITCM/DTCM |
| SRAM | 20 KB 单块 | 112+16 KB + 64 KB CCM（`0x1000_0000`，非位带区） | 约 1 MB 分散在 DTCM/AXI/AHB 多域 |
| FPU | 无 | 单精度 | 单+双精度 |

### 4.1 同一个"开 GPIO 时钟"在三代上的写法

::: code-group

```c [F103 · APB2]
RCC->APB2ENR |= RCC_APB2ENR_IOPCEN;    // bit4
(void)RCC->APB2ENR;
```

```c [F407 · AHB1]
RCC->AHB1ENR |= RCC_AHB1ENR_GPIOCEN;   // bit2
(void)RCC->AHB1ENR;
```

```c [H743 · AHB4]
RCC->AHB4ENR |= RCC_AHB4ENR_GPIOCEN;   // bit2
(void)RCC->AHB4ENR;
```

:::

### 4.2 位带代码的迁移

::: code-group

```c [F103 / F407 · 位带可用]
volatile uint32_t *flag = BITBAND(&GPIOC->ODR, 13);
*flag = 1;                       // 原子置位
```

```c [H743 · 位带已移除]
/* 0x42xx_xxxx 在 M7 上不是合法别名区，写入会 BusFault */
GPIOC->BSRR = (1U << 13);        // 外设寄存器：用 BSRR 原子写

/* SRAM 变量：用 C11 原子操作或编译器内建 */
static _Atomic uint32_t flag;
flag = 1;                        // 编译为 LDREX/STREX 独占访问
```

:::

::: tip 记忆口诀
**F1 记总线（APB2 的 GPIO），F4 记地址（AHB1 `0x4002_xxxx`），H7 记域（AXI/AHB4/APB4）**；位带到 M7 就"毕业"了，改用 `BSRR` 和原子变量。
:::

---

## 五、调试与排错

### 5.1 现象 → 原因 → 排查方法

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| 写了 `GPIOx_CR*` / 外设寄存器完全没反应 | ① 该外设时钟没开 | 调试器读对应 `RCC->xxxENR`，确认目标位为 1 |
| | ② 开错总线的 ENR（F4 GPIO 在 AHB1 却写了 APB2ENR） | 对照 1.5 节挂载表 |
| | ③ 顺序错：先配寄存器后开时钟 | 检查 ENR 写入是否在配置之前 |
| 串口波特率乱、定时器周期不对 | PCLK1/PCLK2 配错（如 APB1 忘了 `/2`） | 读 `RCC->CFGR` 的 `PPRE1/PPRE2`；详见 [时钟系统与 RCC](/core/clocks) |
| DMA 启动后缓冲区没变化 | ① 没开 `DMA1EN`；② `EN` 没置位；③ `CNDTR` 在 `EN` 之后才写（顺序错） | 读 `DMA1_Channelx->CNDTR` 是否递减到 0、`CCR.EN` 是否为 1 |
| DMA 搬完数据 CPU 读到旧值 | 没等传输完成就用缓冲区；或编译器把变量缓存进寄存器 | 轮询 `CNDTR==0`；缓冲区加 `volatile` 或加 `__DMB()` |
| 位带宏写入无效果 / 直接 HardFault | 目标地址不在 `0x4000_0000~0x400F_FFFF`（如写 `0x1FFF_xxxx`、CCM `0x1000_0000`），或芯片是 H7 | 检查基地址范围与芯片型号 |
| 程序"变慢一倍"、串口全乱 | 时钟没配成 72 MHz，跑在复位默认的 HSI 8 MHz | 读 `RCC->CFGR.SWS`，见 [内存映射与启动流程](/core/memory-map) |
| 中断里改的标志位被主循环覆盖 | 用了非原子的 `flag |= 1` | 改位带/`BSRR`，或临界区 `__disable_irq()` |

### 5.2 调试器快速检查清单

暂停程序后直接看这些表达式（Keil / VSCode 通用）：

```text
RCC->APB2ENR     // bit0=AFIO, bit2=GPIOA, bit4=GPIOC, bit14=USART1   (F103)
RCC->APB1ENR     // bit17=USART2, bit21=I2C1, bit28=PWR              (F103)
RCC->AHBENR      // bit0=DMA1                                          (F103)
DMA1_Channel1->CCR   // bit0(EN) 应为 1（搬运中）
DMA1_Channel1->CNDTR // 应在递减，到 0 表示完成
*(uint32_t*)0x422201B4  // 位带别名：GPIOC->ODR.13 的值（0/1）
```

### 5.3 为什么"程序能跑"不等于"总线配对了"

CPU 取指走 I-Code 总线、访问外设走 System 总线，**取指永远正常**，所以配错总线的程序看起来"在跑"，只是外设不动。判断口诀：

- **内核相关**（中断、延时、调试）不对 → 查 NVIC/SysTick（内核私有外设，`0xE000_xxxx`）；
- **某个外设不动** → 查它的 `ENR` 位和挂载总线；
- **整体节奏不对**（延时、波特率）→ 查时钟树。

---

## 思考题

1. F103 上 `SPI1` 和 `SPI2` 分别挂在哪条总线？它们的时钟使能位分别在哪个寄存器的第几位？
2. 为什么 DMA 搬运数据时 CPU 可以进入低功耗模式，但"CPU 和 DMA 同时抢同一块 SRAM"时两边都会变慢？
3. 写出 `GPIOA->ODR`（`0x4001_080C`）bit5 的位带别名地址，并说明向它写 1 之后硬件做了什么。
4. 有人把位带宏原样搬到 H743 上，结果一运行就 HardFault，为什么？给出两种替代方案。
5. F407 上 GPIO 时钟在 `RCC->AHB1ENR`，F103 在 `RCC->APB2ENR`——如果把 F1 的代码不改就移植到 F4，现象会是什么？

<details>
<summary>参考答案（点击展开）</summary>

1. **SPI1 挂 APB2**，使能位 `RCC->APB2ENR` 的 bit12（`SPI1EN`）；**SPI2 挂 APB1**，使能位 `RCC->APB1ENR` 的 bit14（`SPI2EN`）。这也是"F1 的 SPI1 比 SPI2 快"的原因：APB2 可到 72 MHz，APB1 只有 36 MHz。
2. DMA 是独立的 bus master，CPU 不发总线请求时它独占带宽，CPU 只需等自己的时钟周期（还可进低功态）；两者同时访问同一 slave 时，总线矩阵仲裁让它们轮流使用，双方都被拖慢。
3. `0x4200_0000 + 0x1_080C×32 + 5×4 = 0x4200_0000 + 0x21_0180 + 0x14 = 0x4221_0194`。写 1 后，位带逻辑在总线上产生一次对 `0x4001_080C` 的**读-改-写原子操作**，把 `ODR.bit5` 置 1——与 `GPIOA->BSRR = (1U << 5)` 等效。
4. Cortex-M7 取消了位带机制，`0x42xx_xxxx` 不再映射到外设，写该地址无设备响应触发 BusFault。替代：① 外设寄存器用 `BSRR` 等硬件原子寄存器；② SRAM 标志用 `_Atomic` / `__atomic_*`（编译为 LDREX/STREX）或临界区。
5. 程序能正常运行（取指不受影响），但 `RCC->APB2ENR` 在 F4 上不再控制 GPIO（F4 该寄存器管 SPI1/USART1/ADC 等），**GPIO 时钟始终关闭，所有 GPIO 写入无效**——LED 不亮、引脚无输出，而调试器里代码看起来在正常执行。

</details>
