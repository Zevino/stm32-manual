---
title: 内核、时钟与总线差异
outline: deep
---

# 内核、时钟与总线差异

## 学习目标

读完本章，你应该能够：

- 说出 Cortex-M3 / M4 / M7 在流水线、分支预测、Cache、TCM、DSP、FPU 上的具体差异；
- 根据主频算出 Flash 需要的等待周期，并解释 ART / Cache 如何把等待"藏起来"；
- 画出 F1、F4、H7 三套总线结构，说清"某个外设挂在哪条总线上、最高多少 MHz"；
- 区分 F1 的 DMA **通道**、F4 的 DMA **流**、H7 的**流 + DMAMUX**三种模型；
- 解释为什么四代芯片的中断优先级都只有 4 位，以及"M7 是 8 位"这种说法错在哪。

---

## 一、Cortex-M3 / M4 / M7 微架构差异

| 项目 | Cortex-M3（F1） | Cortex-M4（F4） | Cortex-M7（F7 / H7） |
|------|----------------|----------------|---------------------|
| 流水线 | 3 级（取指-译码-执行） | 3 级 | **6 级、双发射**（可并行发射 2 条指令） |
| 分支预测 | 无（靠预取队列） | 无 | **有分支预测器**（动态 + 静态） |
| 哈佛结构 | 指令/数据总线分离 | 同 M3 | 同 M3，且 I/D 各自可挂 Cache |
| 单周期乘法 | 有（32×32 → 32 位） | 有 | 有 |
| 硬件除法 | 有（2~12 周期） | 有 | 有（更快） |
| DSP 指令 | **无**（无 MAC/SIMD/饱和运算） | **有**（16 位 MAC、SIMD、饱和） | **有** |
| FPU | **无**（`float` 走软件库） | **单精度**硬件 FPU | **双精度**硬件 FPU（F746 仅单精度） |
| Cache | 无 | 无（只有 Flash 侧 ART） | **L1 I$ + D$**（F746：4+4 KB；H743：16+16 KB） |
| TCM | 无 | 无（有 64 KB CCM，性质不同） | **ITCM + DTCM**（H743：64 + 128 KB） |
| MPU | 可选，**STM32F1 未配置**（`__MPU_PRESENT = 0`） | 有（F407 实现 8 个 region） | 有（F7/H7 实现） |
| 中断优先级实现位数 | 4 位 | 4 位 | 内核支持 8 位，**ST 只实现 4 位** |
| 外设中断线（IRQn 0 起） | F103 中容量 43 条（0~42） | F407 82 条（0~81，含 FPU_IRQn=81） | F746 98 条（0~97）；H743 150 条（0~149，CMSIS 枚举有 139 个具名项，中间有保留号） |
| 算力 | 1.25 DMIPS/MHz | 1.25 DMIPS/MHz | 2.14 DMIPS/MHz |
| 典型浮点性能 | 软浮点，`sin()` 慢数十倍 | 单精度 ≈ 32 FLOPS/MHz | 双精度也走硬件 |

### 1.1 流水线与分支预测：为什么 M7 能到 2.14 DMIPS/MHz

```text
M3/M4（3 级）:   取指 → 译码 → 执行
                  ↑ 遇到跳转指令，流水线冲刷，空转 1~2 拍

M7（6 级双发射）: 取指 → 预译码 → 译码 → 执行 → 访存 → 写回
                  ├─ 分支预测器提前猜跳转方向，猜对就不用冲刷
                  ├─ 同一拍可发射 2 条互不依赖的指令
                  └─ 配合 I$/D$，避免等 Flash（4~7 个等待周期）
```

**为什么 M3/M4 主频低、效率也低**：72/168 MHz 时流水线短、无预测，靠"简单"换确定性；M7 把频率拉到 480 MHz 后，一次分支误判的代价是 6 拍，所以必须上预测器与 Cache。

### 1.2 FPU：M4 单精度、M7 双精度（F746 例外）

- **F103（M3）**：没有 FPU，`float a = 1.0f / 3.0f;` 会调用 `__aeabi_fdiv` 软件例程，一条除法上百周期；
- **F407（M4）**：单精度 `vadd.f32` 单周期，但 `double` 仍是软浮点——写 `double` 会悄悄变慢；
- **F746（M7）**：注意它是 **SFPU（单精度）**，`double` 依旧软件实现；
- **H743（M7）**：双精度 FPU，`double` 也走硬件。

::: warning 用错编译选项的代价
工程里开了 `-mcpu=cortex-m4 -mfpu=fpv4-sp-d16 -mfloat-abi=hard` 却没有对应硬件 FPU（比如误选 M7 的 dp 配置编译 F407），程序会在第一条浮点指令上 **HardFault**。Keil 中 Target 页的 Floating Point Hardware 必须与芯片一致。
:::

### 1.3 CCM、TCM 与 Cache 的区别（最容易混）

| 内存类型 | 出现在 | 谁能访问 | 是否需要软件维护 | 典型用途 |
|----------|--------|----------|------------------|----------|
| 普通 SRAM | 全系列 | CPU + DMA + 总线主设备 | 否 | 数据、栈、DMA 缓冲 |
| **CCM**（64 KB） | F407 | **仅 CPU**（DMA 不可达） | 否 | 关键变量、中断向量表 |
| **ITCM/DTCM** | F7 / H7 | **仅 CPU**（DMA 默认不可达，H7 的 DTCM 也不行） | 否 | 中断服务程序、实时数据 |
| **L1 Cache** | F7 / H7 | CPU | **是**（与 DMA 共享内存时要 Clean/Invalidate） | 提升 Flash/外设访问性能 |
| ART 加速器 | F4 / F7 / H7 | 硬件自动 | 否 | 把 Flash 等待周期藏起来 |

---

## 二、主频与 Flash 等待周期

Flash 的读取周期（典型 30~50 ns）跟不上百 MHz 的总线，只能插入**等待周期（Wait State, WS）**：

| 系列 / 典型型号 | 主频 | Flash 等待周期 | 加速手段 |
|----------------|------|----------------|----------|
| F103 @ 72 MHz | 72 MHz | **2 WS**（≤24 MHz 为 0 WS，24~48 为 1 WS，48~72 为 2 WS） | 预取使能 `PRFTBE` |
| F407 @ 168 MHz | 168 MHz | **5 WS**（0~30 MHz 0 WS，之后每 30 MHz 加 1 WS） | ART + 预取 + I/D 缓存位 |
| F746 @ 216 MHz | 216 MHz | **≈7 WS** | ART + 4/4 KB L1 Cache |
| H743 @ 480 MHz | CPU 480 MHz，AXI/AHB 240 MHz，APB 120 MHz | **4 WS**（AXI 240 MHz 时，VOS0） | ART + 16/16 KB L1 Cache |

### 2.1 代码对照：等待周期怎么配

::: code-group

```c [F103 · 72 MHz = 2 WS]
#include "stm32f103xb.h"

void Flash_Config(void)
{
    /* PRFTBE=1 打开预取；LATENCY=2（0b010）——先设等待周期再提主频 */
    FLASH->ACR |= FLASH_ACR_PRFTBE;        // bit4: 预取缓冲使能
    FLASH->ACR &= ~FLASH_ACR_LATENCY;      // bit[2:0] 清零
    FLASH->ACR |= FLASH_ACR_LATENCY_2;     // 0b010 → 2 个等待周期
}
```

```c [F407 · 168 MHz = 5 WS]
#include "stm32f407xx.h"

void Flash_Config(void)
{
    FLASH->ACR |= FLASH_ACR_ICEN;          // bit9:  指令 Cache 使能
    FLASH->ACR |= FLASH_ACR_DCEN;          // bit10: 数据 Cache 使能
    FLASH->ACR |= FLASH_ACR_PRFTEN;        // bit8:  预取使能
    FLASH->ACR &= ~FLASH_ACR_LATENCY;
    FLASH->ACR |= FLASH_ACR_LATENCY_5WS;   // 0b101 → 5 个等待周期
}
```

```c [H743 · 480 MHz = 4 WS]
#include "stm32h743xx.h"

void Flash_Config(void)
{
    /* H7: Flash 挂在 AXI 上，先配 VOS0 再配等待周期 */
    FLASH->ACR |= FLASH_ACR_PRFTEN | FLASH_ACR_ICEN | FLASH_ACR_DCEN;
    FLASH->ACR &= ~FLASH_ACR_LATENCY;
    FLASH->ACR |= FLASH_ACR_LATENCY_4;     // 0b0100 → 4 个等待周期
}
```

:::

::: warning 顺序错误会当场死机
**提频前先加大等待周期，降频后再减小等待周期**。反了会怎样？CPU 以 0 WS 去读一个需要 4 WS 的 Flash → 取到错误指令 → 随机 HardFault，且现象与温度/电压相关，极难排查。HAL 里 `HAL_RCC_ClockConfig()` 内部已按正确顺序处理，**手写寄存器时必须自己保证**。
:::

### 2.2 主频是谁决定的：PLL 结构三代不同

| 项目 | F1 | F4 / F7 | H7 |
|------|----|---------|----|
| PLL 输入 | HSE（4~25 MHz）经 2 分频 | HSE 经 **M 分频**（2~63） | HSE/HSI 经 **M 分频** |
| 倍频方式 | `PLLMUL`（2~16，整数） | **N 倍频 + P 分频**（N: 50~432；P: 2/4/6/8…） | **N 倍频 + R 分频**（输出 SYSCLK） |
| 额外 PLL | 无（USB 靠 SYSCLK/1.5 得 48 MHz） | PLLI2S（音频）、PLLSAI（RNG/LTDC） | PLL1/PLL2/PLL3（音频、SDMMC、以太网各一个） |
| SYSCLK 上限 | 72 MHz | 168 / 216 MHz | 480 MHz |
| APB1 / APB2 | 36 / 72 MHz | 42 / 84（F4）、54 / 108（F7） | 120 / 120 MHz |
| AHB | 72 MHz | 168 / 216 MHz | 240 MHz |

::: tip 细节见专章
完整时钟树（M/N/P 分频怎么算、USB 48 MHz 从哪来、各外设时钟源选择）见[时钟系统与 RCC](/core/clocks)。
:::

---

## 三、总线矩阵对比

### 3.1 三代结构对照

| 项目 | F103 | F407 | F746 | H743 |
|------|------|------|------|------|
| 总线层次 | 单层 AHB + 2 条 APB 桥 | **3 条 AHB**（AHB1/2/3）+ 2 条 APB | 32 位多层 AHB 矩阵 + **多层 AXI** | **1 个 AXI 矩阵 + 2 个 AHB 矩阵**，5 个 AHB→APB 桥 |
| CPU 内核总线 | I / D / S 三条 | I / D / S + PPB | I / D / S + PPB | I / D / S + PPB |
| 总线主设备 | CPU、DMA1、DMA2 | CPU、DMA1/2、DCMI、ETH | 同 F4 + 更多 | CPU、MDMA、DMA1/2、SDMMC、ETH、GPU 类外设 |
| GPIO 挂在 | APB2（≤72 MHz） | AHB1 | AHB1 | AHB4 |
| 时钟上限 | AHB 72 MHz | AHB 168 MHz | AHB 216 MHz | AXI/AHB 240 MHz |
| 典型瓶颈 | Flash 2 WS | Flash 5 WS + CCM 不可 DMA | Flash 7 WS（靠 Cache 掩盖） | 跨域访问（D1↔D2↔D3）有桥延迟 |

### 3.2 H7 的三电源域（理解 H7 的钥匙）

```mermaid
graph TB
    subgraph D1["D1 高性能域（可独立时钟/供电）"]
        CPU["Cortex-M7 480MHz"] --> AXI["AXI 矩阵 ≤240MHz"]
        AXI --> RAM1["AXI SRAM 512KB"]
        AXI --> FMC["FMC / QSPI / LTDC"]
    end
    subgraph D2["D2 互联域"]
        AHB2["AHB 矩阵 ≤240MHz"]
        AHB2 --> DMA["DMA1/2 + DMAMUX"]
        AHB2 --> PER["USB / ETH / FDCAN / SDMMC"]
        AHB2 --> APB["APB1/APB2 ≤120MHz"]
    end
    subgraph D3["D3 低功耗域（Standby 时仅此域活着）"]
        BDMA["BDMA + DMAMUX2"]
        SRAM4["SRAM4 64KB"]
        RTCX["RTC / 备份SRAM / 唤醒逻辑"]
    end
    AXI -->|桥| AHB2
    AHB2 -->|桥| D3
```

**实际影响**：把 DMA 缓冲、以太网收发区放在 D2 的 SRAM 里可以少开 D1 的时钟省电；把变量塞进 D3 的 SRAM4，D1/D2 全关也能保住——这是 F1/F4 完全没有的自由度，也是 H7 低功耗代码难写的原因。

### 3.3 挂错总线的典型后果

| 现象 | 原因 | 排查方法 |
|------|------|---------|
| F103 上 GPIO 翻转比预期慢 | GPIO 在 APB2，最高 72 MHz，且 APB→AHB 有桥延迟 | 查 `RCC->CFGR` 的 `PPRE2` 分频 |
| H7 上访问 D2 外设偶发取指错误 | 跨域访问时目标域时钟没开 | 查 `RCC->AHBxENR` 各域使能位 |
| H7 上 D3 域的 GPIO 不动 | D3 时钟域未开（`AHB4ENR`） | CubeMX 中该引脚所属域必须勾选时钟 |
| F407 把 DMA 缓冲放 CCM 后数据不更新 | CCM 只有 CPU 能访问 | 改放 `0x2000_0000` 起的主 SRAM |

---

## 四、DMA 架构差异

| 项目 | F103 | F407 / F746 | H743 |
|------|------|-------------|------|
| 结构 | DMA1 **7 个通道** + DMA2 5 个通道 | DMA1/DMA2 各 **8 个流（Stream）** | DMA1/DMA2 各 8 流 + **MDMA 16 通道** + **BDMA 8 通道** |
| 外设映射 | **固定**（如 DMA1 Ch4 = USART1_RX），必须查表 | 每流 8 个通道可选（`SxCR.CHSEL`），较灵活 | **DMAMUX 任意路由**：任意流可接任意请求，还支持触发生成器 |
| FIFO | 无（单字传输） | 有，**4 × 32 位**，支持 Direct/Burst、阈值 | 有（同 F4 结构），另 MDMA 支持 Block/Link 模式 |
| 优先级 | 4 级（软件） | 每流 4 级 + 硬件仲裁 | 同 F4，DMAMUX 可配同步/事件 |
| 中断 | 每通道一个 IRQ（`DMA1_Channel1_IRQHandler`…） | 每流一个 IRQ（`DMA1_Stream0_IRQHandler`…） | 同 F4，另 `DMAMUX1_OVR_IRQn` |
| 双缓冲 | 不支持 | 支持（`SxM1AR`） | 支持 |
| 传输宽度 | 8/16 位 | 8/16/32 位 | 8/16/32/64 位 |

### 4.1 三种 DMA 配置代码对照

::: code-group

```c [F103 · 固定通道]
/* USART1_RX 固定在 DMA1 Channel5 —— 不能换，只能查表用对 */
RCC->AHBENR |= RCC_AHBENR_DMA1EN;            // AHBENR 开 DMA1 时钟
DMA1_Channel5->CCR  &= ~DMA_CCR_EN;          // 先关通道
DMA1_Channel5->CCR  |= DMA_CCR_MINC          // 存储器地址自增
                    |  DMA_CCR_CIRC          // 循环模式
                    |  DMA_CCR_TCIE;         // 传输完成中断
DMA1_Channel5->CPAR  = (uint32_t)&USART1->DR;   // 外设地址（固定映射）
DMA1_Channel5->CMAR  = (uint32_t)rx_buf;        // 内存地址
DMA1_Channel5->CNDTR = sizeof(rx_buf);
DMA1_Channel5->CCR  |= DMA_CCR_EN;
```

```c [F407 · 流 + 通道选择]
/* USART1_RX 在 DMA2 Stream5 Channel 4（可用 CHSEL 改到别的流） */
RCC->AHB1ENR |= RCC_AHB1ENR_DMA2EN;          // DMA 挂在 AHB1！
DMA2_Stream5->CR  &= ~DMA_SxCR_EN;
DMA2_Stream5->CR  |= (4U << DMA_SxCR_CHSEL_Pos)   // CHSEL=4 → USART1_RX
                    | DMA_SxCR_MINC | DMA_SxCR_CIRC
                    | DMA_SxCR_TCIE;
DMA2_Stream5->FCR  = DMA_SxFCR_DMDIS | DMA_SxFCR_FTH_0;  // 4级FIFO，阈值1/2
DMA2_Stream5->PAR  = (uint32_t)&USART1->DR;
DMA2_Stream5->M0AR = (uint32_t)rx_buf;
DMA2_Stream5->NDTR = sizeof(rx_buf);
DMA2_Stream5->CR  |= DMA_SxCR_EN;
```

```c [H743 · 流 + DMAMUX]
/* 通过 DMAMUX 把 USART1_RX 请求路由到 DMA2 Stream5 */
RCC->AHB1ENR |= RCC_AHB1ENR_DMA2EN;
RCC->AHB1ENR |= RCC_AHB1ENR_DMAMUX1EN;       // H7 多了 DMAMUX 时钟
DMAMUX1_Channel5->CCR = DMA_REQUEST_USART1_RX;   // 任意请求 → 任意通道
DMA2_Stream5->CR  &= ~DMA_SxCR_EN;
DMA2_Stream5->CR  |= DMA_SxCR_MINC | DMA_SxCR_CIRC | DMA_SxCR_TCIE;
DMA2_Stream5->FCR  = DMA_SxFCR_DMDIS | DMA_SxFCR_FTH_0;
DMA2_Stream5->PAR  = (uint32_t)&USART1->RDR;   // H7: 数据寄存器叫 RDR
DMA2_Stream5->M0AR = (uint32_t)rx_buf;
DMA2_Stream5->NDTR = sizeof(rx_buf);
DMA2_Stream5->CR  |= DMA_SxCR_EN;
```

:::

::: tip 迁移口诀
F1 → F4：**"通道变流，固定变选择，加 FIFO"**；F4 → H7：**"结构不变，多开一个 DMAMUX 时钟，外设数据寄存器可能改名（DR → RDR/TDR）"**。详见[DMA 深入](/core/dma)。
:::

---

## 五、中断优先级与 NVIC

| 项目 | F1 | F4 | F7 | H7 |
|------|----|----|----|----|
| CMSIS 宏 `__NVIC_PRIO_BITS` | 4 | 4 | 4 | 4 |
| 可用优先级等级 | 0~15（16 级） | 0~15 | 0~15 | 0~15 |
| 优先级字段寄存器宽度 | 8 位（高 4 位有效） | 8 位（高 4 位有效） | 8 位（高 4 位有效） | 8 位（高 4 位有效） |
| 优先级分组 | `NVIC_PriorityGroup_0~4` | 同左 | 同左 | 同左 |

::: warning "M7 是 8 位优先级"的说法错在哪
Cortex-M7 **内核规格**最多支持 8 位优先级字段，但 ST 在 F7/H7 上**只实现了高 4 位**（可在 CMSIS 头文件里看到 `#define __NVIC_PRIO_BITS 4U`）。所以"4/4/8+4"的正确理解是：**F1、F4 实现 4 位；F7/H7 内核支持 8 位、芯片实现 4 位**——迁移时优先级数值范围仍是 0~15，**不用改**。
:::

::: code-group

```c [F103 · 标准外设库写法]
NVIC_PriorityGroupConfig(NVIC_PriorityGroup_4);   // 4 位全做抢占优先级
NVIC_InitTypeDef s = {0};
s.NVIC_IRQChannel                   = USART1_IRQn;
s.NVIC_IRQChannelPreemptionPriority = 2;          // 0~15
s.NVIC_IRQChannelSubPriority       = 0;
s.NVIC_IRQChannelCmd               = ENABLE;
NVIC_Init(&s);
```

```c [F407 / H743 · HAL 写法]
HAL_NVIC_SetPriorityGrouping(NVIC_PRIORITYGROUP_4);
HAL_NVIC_SetPriority(USART1_IRQn, 2, 0);          // 同样 0~15
HAL_NVIC_EnableIRQ(USART1_IRQn);
```

:::

**对迁移的实际意义**：抢占优先级的数值语义完全一致，但要注意 **F1 的 HAL 默认分组与标准外设库不同**——旧工程里 `NVIC_PriorityGroup_4` 换到 HAL 时要显式写 `HAL_NVIC_SetPriorityGrouping(NVIC_PRIORITYGROUP_4)`，否则默认 `GROUP_4` 之外的分组会让"2,0"的含义变成主从两级。

---

## 六、Cache 与 MPU 有无

| 项目 | F1 | F4 | F7 | H7 |
|------|----|----|----|----|
| 指令 Cache | 无 | 无 | 4 KB | 16 KB |
| 数据 Cache | 无 | 无 | 4 KB | 16 KB |
| ART（Flash 加速） | 无（仅预取位） | 有 | 有 | 有 |
| MPU | 无 | 8 region | 8 region | 8 region（还分 Secure/Non-secure） |
| DMA 一致性问题 | 无（无 Cache） | 无（无 Cache） | **有** | **有** |

### 6.1 Cache 一致性：F1/F4 上不会遇到、H7 上必然遇到的坑

```text
CPU 写 rx_buf → 落在 D-Cache，尚未写回 SRAM
DMA 从外设搬数据写 SRAM → SRAM 更新了，但 Cache 里还是旧值
CPU 读 rx_buf → 读到 Cache 中的旧数据 ❌

正确做法（DMA 接收完成后）：
    SCB_CleanInvalidateDCache_by_Addr(rx_buf, size);   // 丢弃 Cache 中的旧副本
```

或者在初始化时用 MPU 把 DMA 缓冲区划为 **Device / Non-cacheable**，一劳永逸。F7 已有此问题，H7 因主频更高、Cache 更大而更明显。详见[Cache、MPU 与 TrustZone](/core/cache-mpu)。

---

## 七、时钟树差异总述

| 项目 | F1 | F4 | F7 | H7 |
|------|----|----|----|-----|
| 主时钟源 | HSE 4~25 / HSI 8 MHz | HSE 4~26 / HSI 16 MHz | HSE 4~26 / HSI 16 MHz | HSE 4~50 / HSI 64 / CSI 4 MHz |
| PLL 结构 | 整数 MUL | M/N/P + PLLI2S + PLLSAI | 同 F4 | **PLL1/2/3**，各带 R/Q/S 输出 |
| SYSCLK | 72 MHz | 168 / 216 MHz | 216 MHz | 480 MHz |
| 48 MHz USB 时钟 | SYSCLK ÷ 1.5（需 72 MHz） | PLLQ 输出 | PLLQ | HSI48 或 PLLQ |
| ADC 时钟 | PCLK2 ÷ 2/4/6/8（≤14 MHz） | PCLK2 ÷ 2/4/6/8，`ADC_CCR.ADCPRE`（≤36 MHz） | PCLK2 ÷ 2/4/6/8（同 F4，`ADC_CCR.ADCPRE`） | `adc_ker_ck`（`RCC_D3CCIPR.ADCSEL` 选 PLL2P/PLL3R/HSE/APB4）再经 `ADC_CCR.PRESC`（/1~256）；≤36 MHz（BOOST=1）/ 20 MHz（BOOST=0） |
| 外设时钟独立性 | 弱（APB 一刀切） | 中 | 中 | **强**（每个外设可选时钟源，`DCKCFGR` 系列寄存器） |

::: tip
各代 PLL 参数的具体计算、`SystemClock_Config()` 的写法与时钟安全系统（CSS/LSE bypass），见[时钟系统与 RCC](/core/clocks)。
:::

---

## 八、低功耗模式差异

| 模式 | F1 | F4 | F7 | H7 |
|------|----|----|----|-----|
| Sleep | ✅ 停内核，外设继续 | ✅ 同左 | ✅ 同左 | ✅ 可选 D1/D2/D3 分域 Sleep |
| Stop | ✅ 2 档（主调节器工作/低功耗） | ✅ Stop0/1/2 + 调压（VOS） | ✅ 同 F4 + Over-drive | ✅ **Stop1/Stop2**，三域可分别进 Stop |
| Standby | ✅ RAM 丢失 | ✅ + 保留 SRAM 可选 | ✅ + 4 KB 备份 SRAM | ✅ 仅 D3 域活动 |
| 电压调节 | 固定 1.8 V 核压 | VOS1/2/3 + Over-drive（168 MHz 必须） | 同 F4 | **VOS0~VOS3**，480 MHz 需 VOS0 + SMPS/LDO 高性能配置 |
| 典型电流（25 °C，量级） | Stop ≈ 20~100 µA；Standby ≈ 1~5 µA | Stop ≈ 数十 µA；Standby ≈ 1~5 µA | 与 F4 同量级 | Stop2 / Standby 个位数 µA（分域后更省） |
| 唤醒源 | WKUP 脚、RTC、EXTI | 同左 + PVD | 同左 | 同左 + 各域独立唤醒 |

**迁移要点**：F1 的 `PWR->CR` 只有 `LPDS/PDDS/CWUF` 几位；F4 增加 `MRLVDS/ODEN`（调压与 Over-drive）；H7 的电源控制拆成 `PWR->CR1/CSR1/CR2/CSR2` 且要配合 `RCC->CFGR` 的域分频——**低功耗代码是四代差异最大的部分之一**，详见[电源管理与低功耗](/core/power)。

---

## 九、调试与排错

### 9.1 现象 → 原因 → 排查

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| 提高主频后随机 HardFault | Flash 等待周期没同步加大 | 调试器读 `FLASH->ACR & 0x7`，对照主频查表 |
| F407 跑 168 MHz 后 USB 时钟不对 | 没开 Over-drive 或 `PLLQ` 没配成 48 MHz | 查 `RCC->CR` 的 `ODRDY`、`RCC->PLLCFGR` 的 `PLLQ` |
| H743 上 CPU 只跑 240 MHz | SYSCLK 源没切到 PLL1R，或 `D1CPRE` 分频没清 | 读 `RCC->CFGR` 的 `SWS`、`D1CPRE` |
| DMA 搬运数据在 H7 上偶尔是旧值 | D-Cache 未失效 | 调用 `SCB_CleanInvalidateDCache_by_Addr()` 或配 MPU |
| F103 上 DMA 中断不进 | 通道与外设映射搞错（固定映射） | 对照 RM0008 DMA 请求映射表 |
| H7 上 DMA 不动 | 忘开 `DMAMUX1` 时钟 | 检查 `RCC->AHB1ENR.DMAMUX1EN` |
| F407 程序在浮点指令处死机 | 编译选项与 FPU 配置不匹配 | Target 页选 FPv4-SP，宏加 `STM32F407xx` |
| 低功耗进不去 Stop | 某个时钟/外设在 `xxxLPENR` 里仍使能 | 对照 `RCC->AHBxLPENR/APBxLPENR` 逐位检查 |

### 9.2 调试器快速检查清单

```
F103:  FLASH->ACR   → LATENCY 应为 2（72 MHz）
       RCC->CFGR    → SWS 应为 PLL(0b10)，PPRE2=0b100(/2)
F407:  FLASH->ACR   → LATENCY 应为 5，ICEN/DCEN=1
       RCC->CR      → ODRDY=1（Over-drive 就绪）
H743:  FLASH->ACR   → LATENCY 应为 4
       RCC->CFGR    → SWS=PLL1R，HPRE 分频使 HCLK≤240 MHz
       SCB->CCR     → DC[16] / IC[17] 位 = 1 表示 Cache 已开
```

---

## 思考题

1. 同样是 168 MHz，为什么 F407 比一颗"168 MHz 的假想 M3"性能高？请从流水线与 FPU 两方面回答。
2. F103 从 72 MHz 超频到 84 MHz，需要改哪两个寄存器的哪些位？顺序是什么？
3. "H743 的 SPI 跑在 480 MHz"这句话对吗？为什么？
4. 在 F407 上把 DMA 缓冲区放进 CCM 会发生什么？在 H7 上把缓冲放进 DTCM 呢？
5. 迁移代码时，`HAL_NVIC_SetPriority(USART1_IRQn, 2, 0)` 在 F1 与 H7 上的含义一样吗？

<details>
<summary>参考答案（点击展开）</summary>

1. ① F4 的 M4 带单精度硬件 FPU 与 DSP 指令，浮点与乘加从上百周期降到 1 周期；② 虽然 M3/M4 都是 3 级流水线，但 M4 的总线带宽、Cache 缺失时的 ART、以及更大的 SRAM/CCM 让访存冲突更少。同频下主要差距来自 FPU/DSP，而非流水线深度。
2. 改 `FLASH->ACR` 的 `LATENCY`（2 → 3，超频后更保守）与 `RCC->CFGR` 的 `PLLMUL`（9 → 11 或换 HSE 分频）。顺序：**先把 LATENCY 调大 → 再切 PLL 提频**；反过来会取指错误。
3. 不对。H743 的 SPI 挂在 APB1/APB2 上，最高 120 MHz；480 MHz 只是 CPU 主频（AXI/AHB 也只有 240 MHz）。
4. F407：CCM 对 DMA 不可见，DMA 写不进去，现象是数据永远不更新（CPU 写入正常）。H7：DTCM 同样只有 CPU 能访问，DMA 访问会触发 BusFault 或静默失败；DMA 缓冲应放 AXI SRAM（0x2400_0000）或 D2 SRAM。
5. 一样。四代芯片 NVIC 都只实现 4 位优先级，分组 `NVIC_PRIORITYGROUP_4` 下 `2` 就是抢占优先级 2、子优先级 0，对应硬件值 0b0010_0000。唯一要小心的是 F1 旧标准外设库工程的分组初始化写法不同。

</details>
