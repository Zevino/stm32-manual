---
title: 寄存器速查表
outline: deep
---

# 寄存器速查表

本附录汇总常用外设的寄存器与位域，供写代码时快速查阅。所有数值以各芯片数据手册为准，这里给出常用值。

## 一、常用外设基地址

| 外设 | F103 | F407 | H743 |
|------|------|------|------|
| GPIOA | 0x40010800 | 0x40020000 | 0x58020000 |
| GPIOB | 0x40010C00 | 0x40020400 | 0x58020400 |
| GPIOC | 0x40011000 | 0x40020800 | 0x58020800 |
| RCC | 0x40021000 | 0x40023800 | 0x58024400 |
| TIM1 | 0x40012C00 | 0x40010000 | 0x40010000 |
| TIM2 | 0x40000000 | 0x40000000 | 0x40000000 |
| USART1 | 0x40013800 | 0x40011000 | 0x40011000 |
| USART2 | 0x40004400 | 0x40004400 | 0x40004400 |
| SPI1 | 0x40013000 | 0x40013000 | 0x40013000 |
| I2C1 | 0x40005400 | 0x40005400 | 0x40005400 |
| ADC1 | 0x40012400 | 0x40012000 | 0x50000000 |
| DAC | — | 0x40007400 | 0x40007400 |

::: tip F4/F7 GPIO 在 AHB1 与 AHB4，地址与 F1 大不相同
从 F1 迁到 F4/H7，GPIO 基地址变了（0x40010800 → 0x40020000），RCC 也变了。靠头文件宏（`GPIOA`、`RCC`）写代码可免于手动改地址。
:::

## 二、RCC 时钟使能位速查

### 2.1 F103 APB2ENR（GPIO 在 APB2）

| 位 | 外设 |
|----|------|
| 0 | AFIO |
| 2 | GPIOA |
| 3 | GPIOB |
| 4 | GPIOC |
| 10 | ADC1 |
| 11 | SPI1 |
| 14 | USART1 |
| 11 | TIM1 |

### 2.2 F103 APB1ENR

| 位 | 外设 |
|----|------|
| 0 | TIM2 |
| 4 | WWDG |
| 14 | SPI2 |
| 17 | USART2 |
| 21 | I2C1 |
| 28 | PWR |

### 2.3 F407 AHB1ENR（GPIO 在 AHB1）

| 位 | 外设 |
|----|------|
| 0 | GPIOA |
| 1 | GPIOB |
| 2 | GPIOC |
| 5 | GPIOF |
| 21 | DMA1 |
| 22 | DMA2 |

## 三、GPIO 配置位速查

### 3.1 F1：CRL/CRH（每引脚 4 位 = CNF[1:0] + MODE[1:0]）

| 模式 | CNF | MODE | 含义 |
|------|-----|------|------|
| 模拟输入 | 00 | 00 | ADC |
| 浮空输入 | 01 | 00 | 默认 |
| 上拉输入 | 10 | 00 | ODR=1 时上拉 |
| 下拉输入 | 11 | 00 | ODR=0 时下拉 |
| 推挽输出 | 00 | 01/10/11 | 10/2/50MHz |
| 开漏输出 | 01 | 01/10/11 | |
| 复用推挽 | 10 | 01/10/11 | |
| 复用开漏 | 11 | 01/10/11 | I2C 等 |

### 3.2 F4/H7：MODER/OTYPER/PUPDR

| 寄存器 | 每引脚位 | 编码 |
|--------|---------|------|
| MODER | 2 | 00输入/01通用输出/10复用/11模拟 |
| OTYPER | 1 | 0推挽/1开漏 |
| PUPDR | 2 | 00无/01上拉/10下拉 |
| OSPEEDR | 2 | 00低速/01中速/10快速/11高速 |
| AFRL/AFRH | 4 | AF0~AF15 复用编号 |

## 四、常用寄存器关键位

### 4.1 TIMx->CR1

```
CEN bit0, UDIS bit1, URS bit2, ARPE bit3, DIR bit4, CMS bit6:5
```

### 4.2 USART_CR1 / USART_SR

```
CR1: UE bit13, M bit12, TE bit3, RE bit2, RXNEIE bit5
SR:  TXE bit7, TC bit6, RXNE bit5, ORE bit3, FE bit1
```

### 4.3 SPI_CR1 / SPI_SR

```
CR1: SPE bit6, MSTR bit2, CPOL bit1, CPHA bit0, BR bit5:3
SR:  RXNE bit0, TXE bit1, BSY bit7
```

### 4.4 I2C_CR1 / I2C_SR1（F1 老版 I2C）

```
CR1: PE bit0, START bit8, ACK bit10, STOP bit9
SR1: SB bit0, ADDR bit1, AF bit2, BERR bit8, ARLO bit9
```

### 4.5 ADC_CR2

```
ADON bit0, CONT bit1, CAL bit2, SWSTART bit22, DMA bit8, EXTSEL bit19:17
```

## 五、NVIC / SCB 关键寄存器

| 寄存器 | 地址 | 作用 |
|--------|------|------|
| NVIC_ISER | 0xE000E100 | 使能中断 |
| NVIC_ICER | 0xE000E180 | 屏蔽中断 |
| NVIC_ISPR | 0xE000E200 | 置挂起 |
| NVIC_IPR | 0xE000E400 | 优先级 |
| SCB->VTOR | 0xE000ED08 | 向量表偏移 |
| SCB->AIRCR | 0xE000ED0C | 优先级分组 + 系统复位 |

## 六、FLASH 等待周期表

| 主频 | F103 | F407 | H743 |
|------|------|------|------|
| ≤24 MHz | 0 | 0 | 0 |
| 24-48 | 1 | 1 | — |
| 48-72 | 2 | — | — |
| ≤168 | — | 5 | — |
| ≤480 | — | — | 8 |

## 七、F103 中断向量表（部分）

| IRQn | 中断 | 用途 |
|------|------|------|
| 0 | WWDG_IRQn | 窗口看门狗 |
| 6 | EXTI0_IRQn | 外部中断 0 |
| 13 | USART1_IRQn | 串口1 |
| 18 | TIM2_IRQn | 定时器2 |
| 24 | ADC1_2_IRQn | ADC |
| 28 | SPI1_IRQn | SPI1 |

> F407/H7 的中断号更多，见各自头文件。写 ISR 时函数名必须与向量表一致（见 [中断、NVIC](/core/interrupts)）。

---

## 思考题

1. F1 和 F4 的 GPIO 基地址为什么不同？
2. F103 的 GPIOC 时钟在哪个寄存器？F407 呢？
3. 为什么写代码用 `GPIOA` 宏而不用裸地址？
4. F103 的 I2C 寄存器名和 F4 的有什么不同？

<details>
<summary>参考答案（点击展开）</summary>

1. F1 的 GPIO 挂 APB2，F4 挂 AHB1，总线不同、地址布局不同（0x40010800 vs 0x40020000）。
2. F103 GPIOC 在 APB2ENR（bit4），F407 GPIOC 在 AHB1ENR（bit2）。
3. 用宏免手动改地址、可读、可维护，且随系列自动匹配。
4. F1 老版 I2C 用 SR1/SR2，F4 的 I2C v2 用 ISR/ICR；两者寄存器结构完全不同，代码需重写。

</details>
