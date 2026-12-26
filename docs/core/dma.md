---
title: DMA 深入
outline: deep
---

# DMA 深入

## 学习目标

读完本章，你应该能够：

- 解释 DMA 为什么能"解放 CPU"，以及它和 CPU 搬数据相比的优势；
- 说清 F103 的"通道（Channel）"与 F4/H7 的"流（Stream）+ 复用器"架构差异；
- 配置一次外设→内存或内存→内存的 DMA 搬运；
- 用 `IDLE` 中断 + DMA 实现"接收一帧串口数据"；
- 处理 DMA 中断标志的清除顺序，以及 H7 的 Cache 一致性问题。

---

## 一、为什么需要 DMA

没有 DMA 时，把 UART 收到的 1000 字节搬到内存，CPU 要一个字节一个字节地：

```
循环：等 RXNE → 读 DR → 存数组[i] → i++
```

每个字节 CPU 都要参与，1000 字节 CPU 就被占用了很久，期间无法做别的事。

**DMA（Direct Memory Access，直接存储器访问）** 是一个独立的搬运引擎：你告诉它"从哪搬到哪、搬多少、什么方式搬"，它自己完成，**不占 CPU**。搬完才通知 CPU 一次。这对高频 ADC 采集、UART 大数据、图像传输尤为重要。

```mermaid
graph LR
    subgraph 无DMA
      A[外设] --每个字节--> C[CPU] --搬运--> B[内存]
    end
    subgraph 有DMA
      D[外设] --批量--> E[DMA控制器] --批量--> F[内存]
      C2[CPU] -.空闲做别的.-> E
    end
```

---

## 二、F103 的 DMA 架构

### 2.1 控制器与通道

- **DMA1**：7 个通道（Channel 1~7），可访问外设（外设地址固定）+ 内存，也支持**内存到内存**（`CCR.MEM2MEM`）；
- **DMA2**：5 个通道（F103 的大容量 / 互联型才有 DMA2，中容量 C8/CB 只有 DMA1），同样支持内存到内存；
- 每个通道有一个对应的外设请求，**通道和请求的映射是固定的**（不是任意分配）。

### 2.2 F103 通道请求映射表（中容量，RM0008 表 78 / 图 50）

| DMA1 通道 | 外设请求（任选其一，不能同时用） |
|----------|---------|
| Channel1 | ADC1、TIM2_CH3、TIM4_CH1 |
| Channel2 | SPI1_RX、USART3_TX、TIM1_CH1、TIM2_UP |
| Channel3 | SPI1_TX、USART3_RX、TIM1_CH2、TIM3_CH3、TIM3_UP |
| Channel4 | SPI2/I2S2_RX、USART1_TX、I2C2_TX、TIM1_CH4、TIM1_TRIG、TIM1_COM、TIM4_CH2 |
| Channel5 | SPI2/I2S2_TX、USART1_RX、I2C2_RX、TIM1_UP、TIM2_CH1、TIM4_CH3 |
| Channel6 | USART2_RX、I2C1_TX、TIM1_CH3、TIM3_CH1、TIM3_TRIG |
| Channel7 | USART2_TX、I2C1_RX、TIM2_CH2、TIM2_CH4、TIM4_UP |

> ADC1 和 ADC2 共用 DMA1_Channel1（不能同时各自 DMA）；SPI1 的 RX/TX 分别在 Channel2/Channel3，SPI2 的 RX/TX 分别在 Channel4/Channel5——所以 SPI 做全双工 DMA 要占两个通道。大容量/互联型（F103xE/HD、F105/107）多一个 DMA2，映射另查表。

::: warning 通道不能随便选
F103 里"UART1_RX"只能配到 DMA1_Channel5，配到别的通道不工作。这与 F4/H7 的"流+DMAMUX 任意映射"完全不同（见下节）。
:::

---

## 三、F4 / H7 的 DMA 架构差异

| 项目 | F103 (F1) | F407 (F4) | H743 (H7) |
|------|-----------|-----------|-----------|
| 结构 | 通道 Channel | 流 Stream（每个控制器 8 流 × 8 通道） | 流 + DMAMUX |
| 请求映射 | 固定 | 每个通道内可选多个请求 | **任意外设可映射任意流**（DMAMUX） |
| 内存到内存 | 仅 DMA2 | 有 | 有 |
| FIFO | 无 | 8 级 FIFO | FIFO + 突发模式 |

- **F4**：DMA1/DMA2 各 8 个流，每个流可绑定 8 个通道请求，通过 `DMA_SxCR.CHSEL` 选择，比 F1 灵活很多；
- **H7**：引入 **DMAMUX**（DMA 请求复用器），彻底解耦"外设 → 流"的绑定，几乎任意外设都能用任意 DMA 流。

> 从 F1 迁到 F4 时，DMA 代码基本要重写（Channel → Stream + CHSEL），详见 [代码迁移](/compare/migration)。

---

## 四、F103 的 DMA 关键寄存器精讲

DMA 通道的主控寄存器是 `DMA_Channelx->CCR`、`CNDTR`、`CPAR`、`CMAR`。

### 4.1 DMA_Channelx->CCR 关键位

```
EN       bit0   使能：配置好所有参数后最后置1
TCIE     bit1   传输完成中断使能
HTIE     bit2   半传输中断使能
TEIE     bit3   传输错误中断使能
DIR      bit4   方向：0=外设→内存, 1=内存→外设
CIRC     bit5   循环模式：1=地址环绕自动重传（ADC 连续采集用）
PINC     bit6   外设地址自增：1=每个字节后外设地址+1（一般不，因外设寄存器固定）
MINC     bit7   内存地址自增：1=内存地址每个字节后+1（搬数组必须）
PSIZE[1:0] bit9:8  外设数据宽度：00=8位, 01=16位, 10=32位
MSIZE[1:0] bit11:10 内存数据宽度
PL[1:0]  bit13:12 优先级
MEM2MEM bit14  内存到内存：1=使能（DMA1/DMA2 都支持；此时不需外设请求，置 EN 即开始搬）
```

### 4.2 其它通道寄存器

| 寄存器 | 作用 |
|--------|------|
| `CNDTR` | 传输字节数（每传一个递减，0 表示传输完成） |
| `CPAR` | 外设地址（如 `&USART1->DR`） |
| `CMAR` | 内存地址（数组首地址） |

### 4.3 传输完成标志

DMA1 中断状态在 `DMA1->ISR`（只读，标志位），清除在 `DMA1->IFCR`（写 1 清除）。

```
DMA1->ISR       // 各通道的 TCIF/HTIF/TEIF/GIF 标志（只读）
DMA1->IFCR      // 写对应位=1 清除标志
```

::: warning 标志清除顺序
建议顺序：**读 ISR 判断 → 先清标志（写 IFCR）→ 再读/用数据**。若先读数据再清标志，可能会因为竞争丢数据或重复触发中断。DMA 传输完成中断里尤其要注意"先清标志再操作"。
:::

---

## 五、代码实战：UART1 接收一帧 + DMA

### 5.1 场景

串口来了"以 0x0A（换行）结尾"的一帧数据，长度不定。用 DMA + 空闲中断（IDLE）来接收：

- DMA 开启后自动把收到的字节搬进缓冲区（不限长度，缓冲区设够大）；
- 检测到**总线空闲**（IDLE）就认为一帧结束，此时 CPU 才接管处理。

::: code-group

```c [寄存器版 · F103]
#include "stm32f103xb.h"

#define RX_BUF_SIZE  256
volatile uint8_t rx_buf[RX_BUF_SIZE];
volatile uint32_t rx_len = 0;

void UART1_DMA_RX_Init(void)
{
    /* 1. 时钟：USART1(APB2) + GPIOA + DMA1(AHB) */
    RCC->APB2ENR |= RCC_APB2ENR_IOPAEN | RCC_APB2ENR_USART1EN;
    RCC->AHBENR  |= RCC_AHBENR_DMA1EN;

    /* 2. GPIO PA9=TX, PA10=RX（复用推挽，见 GPIO 章节）*/
    GPIOA->CRH &= ~(0xFFU << 4);
    GPIOA->CRH |=  (0x0BU << 4) | (0x4U << 8);  /* PA9复用推挽50MHz, PA10输入 */

    /* 3. USART1：115200, 8N1, 使能 RXNE 空闲中断 */
    USART1->BRR = 72000000 / 115200;   /* APB2=72MHz */
    USART1->CR1 = USART_CR1_UE | USART_CR1_TE | USART_CR1_RE | USART_CR1_IDLEIE;
    USART1->CR3 = USART_CR3_DMAR;       /* 使能 DMA 接收 */

    /* 4. DMA1_Channel5：外设 USART1->DR → 内存 rx_buf */
    DMA1_Channel5->CPAR  = (uint32_t)&USART1->DR;
    DMA1_Channel5->CMAR  = (uint32_t)rx_buf;
    DMA1_Channel5->CNDTR = RX_BUF_SIZE;           /* 最大搬这么多 */
    DMA1_Channel5->CCR   = DMA_CCR_MINC;         /* 内存自增；DIR=0 即外设→内存 */
                                                 /* PSIZE/MSIZE 留 00 = 8 位，串口字节搬运不用写 */

    /* 5. 使能 DMA 通道 */
    DMA1_Channel5->CCR |= DMA_CCR_EN;

    /* 6. 使能 USART1 空闲中断 + NVIC */
    NVIC_EnableIRQ(USART1_IRQn);
}

void USART1_IRQHandler(void)
{
    if (USART1->SR & USART_SR_IDLE) {
        (void)USART1->DR;           /* 读 DR 清 IDLE 标志 */
        /* 已接收的字节数 = 缓冲区总长 - 剩余待传输数 */
        rx_len = RX_BUF_SIZE - DMA1_Channel5->CNDTR;
        /* 关闭 DMA 接收，避免覆盖；由主循环决定是否重新开启 */
        DMA1_Channel5->CCR &= ~DMA_CCR_EN;
    }
}
```

```c [HAL 版 · F103]
/* CubeMX 配置后，使能 DMA 接收：*/
HAL_UART_Receive_DMA(&huart1, rx_buf, RX_BUF_SIZE);

/* 空闲中断回调：收到一帧时触发 */
void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *huart, uint16_t Size)
{
    if (huart == &huart1) {
        rx_len = Size;                 /* 这一帧的字节数 */
        /* 处理 rx_buf[0..Size-1] */
        HAL_UARTEx_ReceiveToIdle_DMA(&huart1, rx_buf, RX_BUF_SIZE);  /* 重新开启接收 */
    }
}
```

:::

### 5.2 关键点

- **为什么用 IDLE**：DMA 不知道"一帧"在哪结束，IDLE 是 USART 硬件检测到总线空闲就触发，正好表示"帧收完了"；
- **`CNDTR` 算长度**：`rx_len = 总长 - CNDTR` 是"已经搬了几个字节"；
- **HAL 的 `RxEventCallback`** 是 HAL 封装的"空闲+DMA"回调，比手动配简单得多，但要知道它内部也是这么做的。

---

## 六、内存到内存搬运（MEM2MEM）

思路是让源地址当"外设地址"（`CPAR`）、目的地址当"内存地址"（`CMAR`）；`MINC=1` 让目的地址自增，`PINC=0` 让源地址不动。搬运方向不重要，因为两边都是内存：

```c
/* F103 把 src 的 64 个 uint16_t 拷到 dst（CPU 不参与）。中容量只有 DMA1，任选一个空闲通道 */
DMA1_Channel4->CPAR  = (uint32_t)src;        /* 源地址（不自增） */
DMA1_Channel4->CMAR  = (uint32_t)dst;        /* 目的地址 */
DMA1_Channel4->CNDTR = 64;
DMA1_Channel4->CCR   = DMA_CCR_MINC          /* 目的地址自增（PINC 不置：源不动） */
                     | DMA_CCR_PSIZE_0       /* PSIZE=01：源 16 位 */
                     | DMA_CCR_MSIZE_0       /* MSIZE=01：目的 16 位 */
                     | DMA_CCR_MEM2MEM;      /* bit14 */
DMA1_Channel4->CCR  |= DMA_CCR_EN;           /* MEM2MEM 不需外设请求，EN 一置立即开始 */
while (DMA1_Channel4->CNDTR != 0) { }        /* 轮询等完成（或开 TCIE 进中断）*/
```

> 上面演示的是 16 位拷贝；要搬 `uint32_t` 就把 `PSIZE_0`/`MSIZE_0` 换成 `PSIZE_1`/`MSIZE_1`（`10` = 32 位）。MEM2MEM 下 `DIR` 没有意义（硬件固定从 `CPAR` 读、往 `CMAR` 写），`CIRC` 也不要开。

> - F103 的 DMA1 和 DMA2 都支持 `MEM2MEM`（只是中容量 Blue Pill 只有 DMA1；大容量/互联型多出 DMA2）。
> - ST 的 CMSIS 头文件里**没有** `DMA_CCR_PSIZE_8/16/32` 这种名字，只有两个位 `DMA_CCR_PSIZE_0`（= 1<<8）和 `DMA_CCR_PSIZE_1`（= 2<<8），MSIZE 同理。`00 = 8 位、01 = 16 位（PSIZE_0）、10 = 32 位（PSIZE_1）、11 保留`。写 16 位就是 `DMA_CCR_PSIZE_0 | DMA_CCR_MSIZE_0`，写 32 位就是 `DMA_CCR_PSIZE_1 | DMA_CCR_MSIZE_1`，写 8 位什么都不用加。

---

## 七、H7 的 Cache 一致性（重点坑）

H7 有 **D-Cache**（数据缓存）。CPU 写 DMA 缓冲区后，数据可能还在 Cache 里没写回内存；DMA 从内存搬走的是**旧的**数据，导致数据不一致。反过来，DMA 写内存后，CPU 读到的可能是 Cache 里的旧值。

```c
/* 场景：CPU 填好要发送的 buffer，再交给 DMA 发送 */
SCB_CleanDCache();           // 发送前：把 Cache 里的数据写回内存
HAL_SPI_Transmit_DMA(&hspi1, tx_buf, len);

/* 场景：DMA 收完数据到 rx_buf，CPU 读取 */
SCB_InvalidateDCache();      // 接收后：使 Cache 失效，强制重新读内存
HAL_SPI_Receive_DMA(&hspi1, rx_buf, len);
```

::: warning 缓存失效 vs 写回
- `CleanDCache()`：把脏数据写回内存（发送方向用）；
- `InvalidateDCache()`：使缓存失效，下次访问重新读内存（接收方向用）；
- 更彻底的做法：用 **MPU 把 DMA 缓冲区配置成 non-cacheable**，彻底避免不一致。详见 [Cache、MPU](/core/cache-mpu)。
:::

---

## 八、调试与排错

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| DMA 不触发 | 通道/请求映射错 | F103 查通道映射表，F4 查 CHSEL |
| | 没开外设侧 DMA 使能位 | 如 USART_CR3.DMAR/DMAT |
| 只搬了一部分 | `CNDTR` 不够 / 缓冲区太小 | 检查 CNDTR 与缓冲区长度 |
| 数据错乱 | 数据宽度 PSIZE/MSIZE 不匹配 | 外设和内存宽度要一致 |
| 地址自增问题 | 漏了 MINC（内存自增） | 搬数组必须 MINC=1 |
| H7 收到错数据 | Cache 一致性问题 | Clean/Invalidate DCache，或用 MPU 非缓存区 |
| 传输完成后死循环 | 标志未清 / CNDTR 未重载 | 写 IFCR 清标志，重新设 CNDTR 并重使能 |

---

## 思考题

1. F103 的 DMA1_Channel5 可以做 USART1_RX、SPI2_TX、I2C2_RX、TIM1_UP、TIM2_CH1、TIM4_CH3，能不能随意改做别的外设？为什么？
2. DMA 传输完成后 `CNDTR` 是多少？
3. 为什么 ADC 连续采集常用 DMA 的循环模式（CIRC）？
4. H7 上 DMA 接收数据后，CPU 读取前为什么要 `InvalidateDCache()`？
5. F1 迁到 F4，DMA 代码的"通道"为什么要改成"流 + CHSEL"？

<details>
<summary>参考答案（点击展开）</summary>

1. 不能。F103 的 DMA 通道与外设请求是**固定映射**（硬件布线决定），配到别的通道无效。这是 F1 的一个限制。
2. 传输完成后 `CNDTR` 归 0。
3. 循环模式（CIRC）让 DMA 地址在到达缓冲区末尾时自动回到开头，无需 CPU 介入即可连续采集、连续覆盖缓冲区。配合半传输/传输完成中断做双缓冲。
4. 因为 D-Cache 里可能是旧数据，`InvalidateDCache()` 使缓存失效，强制 CPU 下次从内存重新读取，保证读到的是 DMA 真正写入的新数据。只清一段用 `SCB_InvalidateDCache_by_Addr((uint32_t*)buf, len)`（地址按 32 字节对齐），别整片失效。
5. F4 的 DMA 改成了"流"结构，每个流有 CHSEL 选择请求源，机制与 F1 的固定通道完全不同，所以要重写。

</details>
