---
title: SPI 总线
outline: deep
---

# SPI 总线

## 学习目标

读完本章，你应该能够：

- 说出 SPI 四根线的作用和全双工特性；
- 理解 CPOL/CPHA 四种模式与时序；
- 配置 F103 SPI1 的主从模式；
- 用寄存器版实现收发一个字节、读写 SPI Flash；
- 用 HAL 与 DMA 高速收发；
- 排查模式不匹配、BUSY 卡死等常见问题。

---

## 一、SPI 概述

**SPI（Serial Peripheral Interface）** 是一种高速、全双工、同步串行总线，广泛用于 Flash、SD 卡、显示屏、传感器。

### 1.1 四根线

| 信号 | 作用 |
|------|------|
| **MOSI** | Master Out Slave In，主机发从机收 |
| **MISO** | Master In Slave Out，主机收从机发 |
| **SCK** | 时钟（由主机产生） |
| **CS/SS** | 片选（低有效，选中从机） |

**全双工**：主机发一个字节的同时，从机也回一个字节，两方向同时进行。

### 1.2 主从模式

- 主机产生 SCK、控制 CS、发起传输；
- 从机被 CS 选中后响应；
- 一次 SPI 只能有一个主机，从机可多个（靠不同 CS）。

```
主机 MOSI ──────────────────────────► 从机
     MISO ◄────────────────────────── 从机
     SCK  ──────────────────────────► 从机
     CS0 ──► 从机0
     CS1 ──► 从机1（另一路 CS）
```

---

## 二、CPOL / CPHA 四种模式

数据在 SCK 的**哪个边沿采样**由 CPOL（极性）和 CPHA（相位）决定：

| 模式 | CPOL | CPHA | 空闲 SCK | 采样边沿 | 常见设备 |
|------|------|------|---------|---------|---------|
| 0 | 0 | 0 | 低 | 上升沿 | W25Q 等多数 Flash |
| 1 | 0 | 1 | 低 | 下降沿 | 部分 |
| 2 | 1 | 0 | 高 | 下降沿 | 部分 |
| 3 | 1 | 1 | 高 | 上升沿 | 部分 |

![SPI 模式 0 时序：NSS、SCK、MOSI 与 MISO](/diagrams/spi-mode0.svg)

*上图：模式 0 下 NSS 拉低选中后，SCK 空闲低；每个 bit 在上升沿采样、下降沿移位。主机 MOSI 发出 0xA5 的同时 MISO 移回从机的字节（全双工）。*

::: warning 模式必须匹配
SPI 主从必须**用相同模式**（CPOL+CPHA），否则读到乱码或错位。查从机数据手册的时序图确定模式。W25Qxx SPI Flash 默认模式 0 或 3 都行（支持），但别的设备不一定。
:::

---

## 三、F103 的 SPI 挂载与时钟

| SPI | 挂载总线 | 最大波特率 |
|-----|---------|-----------|
| **SPI1** | APB2（72 MHz） | 18 MHz |
| **SPI2** | APB1（36 MHz） | 9 MHz |
| **SPI3** | APB1（36 MHz，大容量才有） | 9 MHz |

F407/H7 的 SPI 增加了 FIFO 和 16/32 位数据帧，H7 支持更高频率。

---

## 四、寄存器精讲

### 4.1 CR1 关键位

```
CPHA     bit0   时钟相位
CPOL     bit1   时钟极性
MSTR     bit2   主从（1=主）
BR[2:0]  bit5:3 波特率预分频（影响分频）
SPE      bit6   SPI 使能
LSBFIRST bit7   1=LSB 先行
SSI      bit8   从选择内部（软件 NSS 用）
SSM      bit9   软件从管理（1=用 SSI 软件控制）
```

### 4.2 CR2 关键位

```
RXNEIE  bit6   接收非空中断
TXEIE   bit7   发送空中断
SSOE    bit2   硬件 NSS 输出使能（主多从机时关）
```

### 4.3 SR 关键位

```
RXNE   bit0   接收非空（有数据可读）
TXE    bit1   发送空（可写新数据）
BSY    bit7   忙（正在传输）
```

### 4.4 DR 数据寄存器

`DR` 既用于发送也用于接收：写 DR 发送，读 DR 接收。**收发是一个 DR**，这是全双工的关键。

---

## 五、代码实战

### 5.1 主机收发一个字节

::: code-group

```c [寄存器版 · F103]
#include "stm32f103xb.h"

void SPI1_Master_Init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_SPI1EN | RCC_APB2ENR_IOPAEN;
    /* 常用引脚：PA5=SCK, PA6=MISO, PA7=MOSI（复用推挽）*/
    GPIOA->CRL &= ~(0xFFF0U << 0);
    GPIOA->CRL |=  (0xBB0U << 0);   /* PA5,7 复用推挽; PA6 输入（浮空）*/
    /* 若用软件 NSS，PA4 做 CS 输出：*/
    GPIOA->CRL |=  (0x2U << 16);    /* PA4 通用推挽 */
    GPIOA->BSRR = (1U << 4);        /* CS=1 默认释放 */

    /* 模式0, 主模式, 分频16 → SPI1=72/16=4.5MHz */
    SPI1->CR1 = SPI_CR1_MSTR | (0x4U << 3) | SPI_CR1_SSM | SPI_CR1_SSI;
    SPI1->CR1 |= SPI_CR1_SPE;       /* 使能 SPI */
}

uint8_t spi1_transfer(uint8_t byte)
{
    while (!(SPI1->SR & SPI_SR_TXE)) { }  /* 等发送空 */
    SPI1->DR = byte;                      /* 写 DR 发送 */
    while (!(SPI1->SR & SPI_SR_RXNE)) { } /* 等收到对端回的数据 */
    return (uint8_t)SPI1->DR;             /* 读 DR */
}
```

```c [HAL 版 · F103]
SPI_HandleTypeDef hspi1;
hspi1.Instance = SPI1;
hspi1.Init.Mode = SPI_MODE_MASTER;
hspi1.Init.Direction = SPI_DIRECTION_2LINES;
hspi1.Init.DataSize = SPI_DATASIZE_8BIT;
hspi1.Init.CLKPolarity = SPI_POLARITY_LOW;
hspi1.Init.CLKPhase = SPI_PHASE_1EDGE;      /* 模式0 */
hspi1.Init.NSS = SPI_NSS_SOFT;
hspi1.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_16;
HAL_SPI_Init(&hspi1);

uint8_t rx;
HAL_SPI_TransmitReceive(&hspi1, &tx, &rx, 1, 100);  /* 一个字节 */
```

:::

### 5.2 读写 SPI Flash（W25Q64）

以 W25Q64 为例，读 JEDEC ID：

::: code-group

```c [寄存器版 · F103]
uint8_t spi_flash_read_id(void)
{
    /* CS 拉低 */
    GPIOA->BSRR = (1U << (4+16));   /* PA4=0 */
    /* 命令 0x9F 读 ID：先发命令，再连读 3 字节（可简化读 1 字节）*/
    spi1_transfer(0x9F);            /* 发读 ID 命令 */
    uint8_t mfr = spi1_transfer(0x00);   /* 读到 0xEF */
    GPIOA->BSRR = (1U << 4);        /* CS 拉高 */
    return mfr;
}

void spi_flash_write_byte(uint32_t addr, uint8_t data)
{
    /* 1. 写使能（命令 0x06）*/
    GPIOA->BSRR = (1U << (4+16));
    spi1_transfer(0x06);
    GPIOA->BSRR = (1U << 4);

    /* 2. 页编程 0x02 + 24位地址 + 数据 */
    GPIOA->BSRR = (1U << (4+16));
    spi1_transfer(0x02);
    spi1_transfer((addr>>16)&0xFF);
    spi1_transfer((addr>>8)&0xFF);
    spi1_transfer(addr&0xFF);
    spi1_transfer(data);
    GPIOA->BSRR = (1U << 4);

    /* 3. 等忙（读状态寄存器 0x05 的 WIP 位）*/
    GPIOA->BSRR = (1U << (4+16));
    spi1_transfer(0x05);
    while (spi1_transfer(0x00) & 0x01) { }  /* WIP=1 忙 */
    GPIOA->BSRR = (1U << 4);
}
```

```c [HAL 版 · F103]
uint8_t buf[1];
HAL_GPIO_WritePin(FLASH_CS, GPIO_PIN_RESET);   /* CS 拉低 */
buf[0] = 0x9F;
HAL_SPI_TransmitReceive(&hspi1, buf, buf, 1, 100);  /* 发命令 + 同时收到 */
/* 再读 2 字节 ID */
HAL_SPI_Receive(&hspi1, id_buf, 3, 100);
HAL_GPIO_WritePin(FLASH_CS, GPIO_PIN_SET);     /* CS 拉高 */
```

:::

### 5.3 DMA 高速收发

```c
/* HAL：用 DMA 收发（F407，SPI 有 FIFO，更快）*/
HAL_SPI_TransmitReceive_DMA(&hspi1, tx_buf, rx_buf, 1024);
```

> F1 的 SPI 无 FIFO，DMA 提升有限；F4/H7 的 SPI FIFO + DMA 才能发挥高速。

---

## 六、CS 片选：GPIO 手动 vs 硬件 NSS

- **软件 NSS（SSM+SSI）**：CS 用普通 GPIO 手动控制，灵活，可接多个从机——**最常用**；
- **硬件 NSS（SSOE）**：由 SPI 硬件自动控制，但多从机时切换麻烦，用得少。

::: warning 用 GPIO 做 CS 的时机
读写 Flash 这类"命令-响应"协议，CS 的拉低/拉高时机很讲究（先拉低发命令，读完再拉高）。用 GPIO 手动控制最直观，也最不容易错。
:::

---

## 七、调试与排错

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| 读到乱码 | CPOL/CPHA 不匹配 | 核对从机数据手册模式 |
| | 波特率太高 | 降低 BR 预分频 |
| 只发不收（MISO 无数据） | MISO 引脚/复用错 | 查 MISO 配置；从机是否 CS 选中 |
| BUSY 卡死 | 硬件 NSS 配置问题 | 检查 SSM/SSI、CS 时序 |
| 收的字节错位 | LSB/MOST 顺序错 | 核对 LSBFIRST |
| Flash 读全 0xFF | CS 没拉低/命令错 | 检查 CS 引脚和时序 |

---

## 思考题

1. SPI 是全双工，意味着收发同时进行。这有什么实际影响？
2. 四种模式的区别是什么？怎么确定用哪种？
3. 为什么 F1 的 SPI1 比 SPI2 快？
4. 软件 NSS 相比硬件 NSS 的优势？
5. W25Qxx 读 ID 的流程是什么？

<details>
<summary>参考答案（点击展开）</summary>

1. 全双工意味着一次收发完成一次交换，主机发一个字节必收一个字节。所以很多协议"发命令+收响应"是同一时刻完成的，读 DR 得到的是对端回应的数据。
2. 区别在 CPOL（空闲电平）和 CPHA（采样边沿）组合。看从机时序图，选与它一致的 CPOL/CPHA。
3. SPI1 挂 APB2（72MHz），SPI2 挂 APB1（36MHz），所以 SPI1 的波特率上限是 SPI2 的两倍。
4. 软件 NSS 用 GPIO 手动控制，可接任意多个从机、切换灵活、时序可控；硬件 NSS 只适合单一从机或固定时序。
5. CS 拉低 → 发 0x9F → 连读 ID 字节 → CS 拉高。注意要先 CS 拉低再发命令，读完再拉高。

</details>
