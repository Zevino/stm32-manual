---
title: 串口 UART/USART
outline: deep
---

# 串口 UART/USART

## 学习目标

读完本章，你应该能够：

- 区分 UART / USART / LPUART；
- 画出串口帧格式（起始位/数据位/校验/停止位）并算波特率误差；
- 说清 F103 各 USART 挂在哪条总线及影响；
- 用寄存器版实现轮询收发、中断收发（环形缓冲区）；
- 用 HAL 的 `HAL_UART_Transmit` / `HAL_UART_Receive_IT` 收发；
- 重定向 `printf` 到串口（Keil / GCC 两种写法）。

---

## 一、UART / USART / LPUART

| 名称 | 全称 | 特点 |
|------|------|------|
| **UART** | 通用异步收发 | 只做串口，异步 |
| **USART** | 通用同步/异步收发 | 多了同步模式（可配 SCLK 给外部） |
| **LPUART** | 低功耗 UART | 超低功耗，用于低功耗产品 |

STM32F103 上叫 USART（USART1/2/3）。日常"串口"通常就是指 USART 的异步模式。

## 二、物理层与电平

### 2.1 三种电平对照

| 电平标准 | 逻辑 1 | 逻辑 0 | 说明 |
|----------|--------|--------|------|
| **TTL（3.3V）** | 3.3 V | 0 V | 芯片直接输出，板内/短线用 |
| **RS232** | 负电平（-3~-15V） | 正电平（+3~+15V） | 长距离，需 MAX232 转换 |
| **RS485** | 差分 A/B | 差分 | 多机、抗干扰，半双工 |

- STM32 的串口引脚是 **3.3V TTL**，接电脑 USB 需用 **USB-TTL** 转换器；
- **禁止**直接把 5V 或负电平接到 STM32 引脚（可能损坏）。

### 2.2 帧格式

```
IDLE  [起始位:0] [D0][D1]...[D7] [校验(可选)] [停止位:1]  IDLE
     └─── 位宽 = 1/波特率 ────┘
```

- 起始位：1 位低电平，标志一帧开始；
- 数据位：8 位（常用）或 9 位；
- 校验位：可选（偶校验/奇校验）；
- 停止位：1/1.5/2 位高电平。

### 2.3 波特率

波特率 = 每秒传输的位数。常用 9600、115200。**收发双方波特率必须一致**，误差超过一定范围就乱码。

---

## 三、波特率计算

### 3.1 BRR 分频公式

```
F103：波特率 = PCLK / (16 × USARTDIV)
其中 USARTDIV 是一个可能带小数（<16 部分）的分频值
```

- USART1 挂 **APB2（72 MHz）**；
- USART2/3 挂 **APB1（36 MHz）**。

### 3.2 计算实例：USART1，115200 @ 72 MHz

```
USARTDIV = PCLK / (16 × 波特率) = 72e6 / (16 × 115200) = 39.0625
BRR: 整数部分 39 = 0x27，小数部分 0.0625 × 16 = 1
     BRR = (39 << 4) | 1 = 0x271
```

若用整数除法，`USART1->BRR = 72000000 / 115200` 得到近似值。**误差**：

```
实际波特率 = 72e6 / (16 × (39 + 1/16)) = 72e6/(16×39.0625)=115200（整除，无误差）
```

不同的波特率/时钟组合误差不同，误差 >2% 会乱码。

::: warning 挂在 APB1 的 USART2/3 用 36 MHz 算
同样 115200，USART2 用 APB1=36MHz 算：`USARTDIV = 36e6/(16×115200) ≈ 19.5`，与 USART1 的 39 不同。**算错总线频率是乱码最常见原因**。
:::

---

## 四、F103 寄存器精讲

### 4.1 关键寄存器

| 寄存器 | 作用 |
|--------|------|
| `BRR` | 波特率分频 |
| `CR1` | 使能（UE/TE/RE）、字长、校验、中断源 |
| `CR2` | 停止位、同步 SCLK |
| `CR3` | DMA 使能、流控 |
| `SR` | 状态：TXE/TC/RXNE/ORE/FE |
| `DR` | 数据寄存器（发送写，接收读） |

### 4.2 SR 关键状态位

```
TXE    bit7   发送数据寄存器空（可写下一个字节）
TC     bit6   发送完成（一帧全部发完）
RXNE   bit5   接收数据寄存器非空（有字节可读）
ORE    bit3   溢出错误（数据没来得及读，被覆盖）
FE     bit1   帧错误（帧格式异常）
```

### 4.3 读 DR 自动清 RXNE

- **读 `DR`** 自动清除 RXNE；
- **写 `DR`** 自动清除 TC（读 SR 后写 DR 也清 TC）；
- ORE 溢出：读 SR 再读 DR 清除。

---

## 五、代码实战

### 5.1 轮询发送 + 接收

::: code-group

```c [寄存器版 · F103]
#include "stm32f103xb.h"

void UART1_Init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_IOPAEN | RCC_APB2ENR_USART1EN;

    /* PA9=TX 复用推挽, PA10=RX 输入 */
    GPIOA->CRH &= ~(0xFFU << 4);
    GPIOA->CRH |=  (0x0BU << 4) | (0x4U << 8);

    USART1->BRR = 72000000 / 115200;   /* APB2=72MHz */
    USART1->CR1 = USART_CR1_UE | USART_CR1_TE | USART_CR1_RE;
}

void uart_send_byte(uint8_t c)
{
    while (!(USART1->SR & USART_SR_TXE)) { }  /* 等 TXE */
    USART1->DR = c;                            /* 写 DR 触发发送 */
}

uint8_t uart_recv_byte(void)
{
    while (!(USART1->SR & USART_SR_RXNE)) { }  /* 等 RXNE */
    return (uint8_t)USART1->DR;                /* 读 DR */
}
```

```c [HAL 版 · F103]
UART_HandleTypeDef huart1;

HAL_UART_Transmit(&huart1, (uint8_t*)"Hi\r\n", 4, 100); /* 阻塞发送 */
uint8_t b;
HAL_UART_Receive(&huart1, &b, 1, 100);                  /* 阻塞接收 */
```

:::

### 5.2 中断收发 + 环形缓冲区

接收侧最常用：中断把每个字节存入 ring buffer，主循环取出来处理，互不阻塞。

::: code-group

```c [寄存器版 · F103]
#define RING_SIZE 256
volatile uint8_t ring[RING_SIZE];
volatile uint16_t head = 0, tail = 0;

void USART1_IRQHandler(void)
{
    if (USART1->SR & USART_SR_RXNE) {
        uint8_t d = (uint8_t)USART1->DR;   /* 读 DR 清 RXNE */
        uint16_t next = (head + 1) % RING_SIZE;
        if (next != tail) {                /* 缓冲区未满 */
            ring[head] = d;
            head = next;
        }
        /* 缓冲区满则丢弃（可置溢出标志）*/
    }
}

/* 主循环：检查有无数据 */
int ring_pop(void)
{
    if (head == tail) return -1;
    uint8_t d = ring[tail];
    tail = (tail + 1) % RING_SIZE;
    return d;
}
```

```c [HAL 版 · F103]
HAL_UART_Receive_IT(&huart1, &rx_byte, 1);   /* 每次收 1 字节中断 */

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart == &huart1) {
        /* 把 rx_byte 存入 ring buffer */
        ring_push(rx_byte);
        HAL_UART_Receive_IT(&huart1, &rx_byte, 1);  /* 重新开启下一次 */
    }
}
```

:::

### 5.3 printf 重定向

把 `printf` 输出到串口，需重定向 `fputc`。

::: code-group

```c [Keil（retarget）]
#include <stdio.h>
int fputc(int ch, FILE *f)
{
    while (!(USART1->SR & USART_SR_TXE)) { }
    USART1->DR = (uint8_t)ch;
    return ch;
}
```

```c [GCC（newlib nano）]
#include <stdio.h>
int _write(int file, char *ptr, int len)
{
    int i;
    for (i = 0; i < len; i++) {
        while (!(USART1->SR & USART_SR_TXE)) { }
        USART1->DR = (uint8_t)ptr[i];
    }
    return len;
}
```

```c [HAL 版（两者通用）]
int fputc(int ch, FILE *f)
{
    HAL_UART_Transmit(&huart1, (uint8_t*)&ch, 1, 100);
    return ch;
}
```

:::

---

## 六、DMA 收发

大数据串口收发用 DMA 释放 CPU，配合 IDLE 中断实现不定长一帧接收，见 [DMA 深入](/core/dma)。

---

## 七、系列差异

| 项目 | F103 | F407 | H743 |
|------|------|------|------|
| USART 数量 | 3（USART1/2/3） | 6（USART1/2/3/6 + UART4/5） | 9：USART1/2/3/6 + UART4/5/7/8 + LPUART1 |
| 数据位 | 8/9 | 8/9 | 7/8/9 |
| FIFO | 无 | 无 | **有**（可配 RX/TX FIFO 阈值） |
| 过采样 | 16 倍固定 | 16 / 8 倍可选（8 倍可提波特率上限） | 16 / 8 倍 |
| 单线半双工 | ✅ | ✅ | ✅ |
| Modbus 定时器 | ❌ | ❌（需软件） | ❌（但 LPUART 可挂） |
| 总线 | USART1=APB2，2/3=APB1 | USART1/6=APB2，其余 APB1 | 分属 APB1/APB2/APB4 |
| 最高波特率 | 4.5 Mbit/s（72 MHz ÷ 16，OVER8 不可选） | 5.25 Mbit/s（84 MHz ÷ 16）/ 10.5 Mbit/s（OVER8=1，÷ 8） | 7.5 Mbit/s（120 MHz ÷ 16）/ 15 Mbit/s（OVER8=1） |

::: warning 迁移时的三个坑
1. **8 倍过采样**：F4/H7 的 `CR1.OVER8=1` 时 BRR 计算方式变了（分频变成 `/8`），**BRR 值要重算**。很多迁移代码没改 OVER8 却改了 BRR，结果波特率差一倍。
2. **FIFO 改变"标志含义"**：F7 的 USART 没有 FIFO（`ISR`/`RDR`/`TDR` 只是 F4 那套 `SR`/`DR` 换了名字，`ISR.RXNE`/`TXE` 仍是一字节一个）；**H7 才有 FIFO**（`CR1.FIFOEN=1`）：此时 `ISR.RXFNE`/`TXFNF` 表示"RX FIFO 非空 / TX FIFO 非满"，`CR3.RXFTCFG`/`TXFTCFG` 设中断阈值，一次可连读多个字节——中断里别再假设"一次中断只有一个字节"。FIFOEN=0 时行为与 F7 相同。
3. **引脚 AF 编号**：USART1 的 TX 在 F1 是 PA9（复用推挽）、F4 是 PA9 需 `AFR=7`、H7 是 `AFR=7`（H7 的 AF 编号与 F4 相近但不保证相同），必须查各自 DS 的 AF 表。
:::

### 7.1 波特率计算的完整对照

```c
/* 统一公式：baud = fCK / (8 × (2 − OVER8) × USARTDIV)
   OVER8=0（16 倍）：baud = fCK / (16 × USARTDIV)
   OVER8=1（8 倍） ：baud = fCK / (8  × USARTDIV) */

/* F103：72 MHz，115200 → USARTDIV = 72000000/(16×115200) = 39.0625
        BRR = (39 << 4) | 0x1 = 0x271 （625/16 恰好 = 39.0625，误差 0%）*/
USART1->BRR = 0x271;

/* F407：84 MHz（APB2），115200 → 84e6/(16×115200) = 45.5729
        BRR = (45 << 4) | round(0.5729×16) = 0x2D9 */
USART1->BRR = 0x2D9;

/* F103 挂 APB1 的 USART2：PCLK1 = 36 MHz，9600 → 36e6/(16×9600) = 234.375
        BRR = (234 << 4) | 6 = 0xEA6 */
```

::: danger 验证真实总线频率
`USART1` 在 APB2（F103 是 72 MHz）、`USART2/3` 在 APB1（36 MHz）。**如果 PCLK1 不是 36 MHz，全部 APB1 串口都会乱码**。用 MCO 引脚输出分频后的时钟到示波器测，是最可靠的验证方式（见 [时钟系统](/core/clocks)）。
:::

---

## 八、调试与排错

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| 完全收不到/发不出 | 引脚没配对/复用错 | 查 PA9/PA10 复用配置 |
| | 没开 UE/TE/RE | 检查 CR1 |
| 乱码 | 波特率不符 | 核对收发双方波特率与总线时钟（APB1/APB2） |
| | 主频没配（还跑 8MHz） | 确认 72MHz 时钟已配 |
| 只收一次后续不收 | 中断标志/重新使能漏 | 检查 ISR 是否每次重新开启接收 |
| ORE 溢出 | 处理不及时，缓冲区小 | 加快读取或用 DMA |
| 用 printf 卡住 | TXE 一直为 1 但没发 | 检查 DR 写、TX 引脚 |

---

## 思考题

1. USART1 和 USART2 的 BRR 计算有何不同？为什么？
2. 为什么读 DR 能自动清 RXNE？清除 ORE 需要怎样？
3. ring buffer 满时丢弃数据对不对？为什么有时候宁可丢弃？
4. 波特率误差超过多少会乱码？怎么验证实际波特率？
5. 中断接收里，为什么每次回调后要再次调用 `HAL_UART_Receive_IT`？

<details>
<summary>参考答案（点击展开）</summary>

1. 因为 USART1 挂 APB2（72MHz），USART2/3 挂 APB1（36MHz），BRR=总线/(16×波特率)，总线不同所以 BRR 不同。用错总线频率就乱码。
2. 这是 STM32 硬件设计：读 DR 操作自动清 RXNE。清 ORE 需要先读 SR 再读 DR。
3. 对，常用"满则丢弃"。因为串口是持续流，处理不及时时，丢弃新数据总比用旧数据覆盖/混乱好，且 ring buffer 满本身是"背压"信号。关键是丢之前要有机制知道丢了。
4. 一般超过 2% 就乱码。验证可用逻辑分析仪抓波特率，或连 PC 串口看是否正常。误差来自 PCLK 与 BRR 整除情况。
5. 因为 HAL 每次只收一次中断就停（除非再次调用）。Receive_IT 是一次性请求，回调后必须重新使能下一次接收。

</details>
