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
| 5 | GPIOD |
| 6 | GPIOE |
| 9 | ADC1 |
| 10 | ADC2 |
| 11 | TIM1 |
| 12 | SPI1 |
| 14 | USART1 |
| 15 | ADC3（大封装） |

::: warning 官方 RM0008 的 APB2ENR 位序（以手册为准）
本表按 F103 常见位列；写代码时请以你芯片 RM0008 的 RCC_APB2ENR 一节核对，并用 CMSIS 宏（`RCC_APB2ENR_IOPAEN`、`RCC_APB2ENR_ADC1EN`、`RCC_APB2ENR_TIM1EN`、`RCC_APB2ENR_SPI1EN`、`RCC_APB2ENR_USART1EN`）避免记错位。
:::

### 2.2 F103 APB1ENR

| 位 | 外设 |
|----|------|
| 0 | TIM2 |
| 1 | TIM3 |
| 2 | TIM4 |
| 3 | TIM5（大封装） |
| 4 | TIM6 |
| 5 | TIM7 |
| 11 | WWDG |
| 14 | SPI2 |
| 17 | USART2 |
| 18 | USART3 |
| 21 | I2C1 |
| 22 | I2C2 |
| 23 | USB |
| 25 | CAN1 |
| 28 | PWR |
| 29 | BKP |

::: tip 多个位经常一起使能
```c
RCC->APB2ENR |= RCC_APB2ENR_IOPAEN | RCC_APB2ENR_IOPCEN | RCC_APB2ENR_AFIOEN
              | RCC_APB2ENR_USART1EN;
RCC->APB1ENR |= RCC_APB1ENR_TIM2EN | RCC_APB1ENR_USART2EN | RCC_APB1ENR_PWREN;
```
一次性打开多个比逐条写更清晰，也减少"忘了开某个"的概率。注销（关时钟）时用 `&= ~(...)`。
:::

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

::: category 误区提醒
1. **F1 的复用时"输出速度选最高"并不会更快**：MODE=11（50MHz）带来更陡的上升沿和更大 EMI，信号本身很慢时应选 2MHz 降低噪声与功耗。
2. **F4 的 PUPDR 编码里"01=上拉、10=下拉"**，与很多人直觉（先下后上）相反。
3. **F1 的 CRL/CRH 是"4 位一个脚"**，偏移算错是最常见的"引脚配了但没反应"原因。公式：pin<8 → `CRL` 偏移 `pin*4`；pin≥8 → `CRH` 偏移 `(pin-8)*4`。
:::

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

### 4.6 DMA（F1 流通道寄存器）

```
CCR: EN bit0, TCIE bit1, HTIE bit2, TEIE bit3, DIR bit4(1=存储器→外设),
     CIRC bit5(循环), PINC bit6, MINC bit7, PSIZE bit9:8, MSIZE bit11:10, PL bit13:12
CNDTR: 剩余数据个数（只读，写完到 0）
CPAR:  外设地址；CMAR: 存储器地址
```

### 4.7 EXTI（外部中断）

```
IMR: 中断屏蔽（1=允许）      EMR: 事件屏蔽
RTSR: 上升沿触发             FTSR: 下降沿触发
SWIER: 软件触发              PR: 挂起标志（写 1 清除）
```

### 4.8 看门狗

```
IWDG:  KR(0x5555 允许写 PR/RLR, 0xAAAA 喂狗, 0xCCCC 启动)
       PR(预分频 4/8/32/64/128/256) RLR(重装值) SR(更新标志)
WWDG:  CR(T[6:0] 计数 WDGA 使能)
       CFR(W[6:0] 窗口值 WDGTB 时基 T[6:0] 起始值 EWI 中断使能)
```

### 4.9 关键常量（忘记写时用）

| 常量 | 值 | 用途 |
|------|----|------|
| Flash 解锁密钥 1 | `0x45670123` | `FLASH->KEYR` |
| Flash 解锁密钥 2 | `0xCDEF89AB` | `FLASH->KEYR` |
| IWDG 允许写 | `0x5555` | `IWDG->KR` |
| IWDG 喂狗 | `0xAAAA` | `IWDG->KR` |
| IWDG 启动 | `0xCCCC` | `IWDG->KR` |
| CMD0 CRC | `0x95` | SD 卡 SPI 初始化 |

## 五、NVIC / SCB 关键寄存器

| 寄存器 | 地址 | 作用 |
|--------|------|------|
| NVIC_ISER | 0xE000E100 | 使能中断（ISER[0] 管 IRQ 0~31） |
| NVIC_ICER | 0xE000E180 | 屏蔽中断 |
| NVIC_ISPR | 0xE000E200 | 软件置挂起 |
| NVIC_ICPR | 0xE000E280 | 清挂起 |
| NVIC_IPR | 0xE000E400 | 优先级（每中断 1 字节） |
| SCB->VTOR | 0xE000ED08 | 向量表偏移（bit[31:6]） |
| SCB->AIRCR | 0xE000ED0C | 优先级分组 + 系统复位（写 `SYSRESETREQ`） |
| SCB->SHCSR | 0xE000ED24 | 使能 MemManage/BusFault/UsageFault |
| SCB->HFSR | 0xE000ED2C | HardFault 状态 |
| SCB->CFSR | 0xE000ED28 | 合并的 MemManage/BusFault/UsageFault 状态 |

::: tip 一个常被问的数字
NVIC 优先级寄存器每中断占 **1 字节**，但实际实现只用了高 4 位（或更少，取决于优先级位数）。写优先级时用 `NVIC_SetPriority()` 或左移 4 位（`prio << 4`），不要直接写 `prio` 的低位。`NVIC_SetPriority` 会处理这一差异。
:::

## 六、FLASH 等待周期表

| 主频 | F103 | F407 | H743 |
|------|------|------|------|
| ≤24 MHz | 0 | 0 | 0 |
| 24-48 | 1 | 1 | 1 |
| 48-72 | 2 | 2 | 2 |
| ≤168 | — | **5** | 5 |
| ≤240 | — | — | 5~6（VCORE 决定）|

::: danger 三个必须记住的硬约束
- **F103 @72 MHz → 2 WS**
- **F407 @168 MHz → 5 WS**（且需要开启 ART/预取；否则每 5 周期等一次，性能浪费极大）
- **H743 @480 MHz → 依电压等级在 4~8 WS 之间**，主频与电压必须成对调整（见 [Cache、MPU](/core/cache-mpu) 与 [时钟系统](/core/clocks)）

等待周期设小 → 随机 HardFault；设大 → 白白变慢。**改主频第一件事就是同步改这里。**
:::

## 七、F103 中断向量表（部分，按 RM0008 表 63）

| IRQn | 中断 | 用途 |
|------|------|------|
| 0 | WWDG_IRQn | 窗口看门狗 |
| 1 | PVD_IRQn | 电压检测 |
| 6 | EXTI0_IRQn | 外部中断线 0 |
| 7~9 | EXTI1_IRQn / EXTI2_IRQn / EXTI3_IRQn | 外部中断线 1~3 |
| 10 | EXTI4_IRQn | 外部中断线 4 |
| 11 | DMA1_Channel1_IRQn | DMA1 通道1 |
| 12 | DMA1_Channel2_IRQn | DMA1 通道2 |
| 13 | DMA1_Channel3_IRQn | DMA1 通道3 |
| 17 | DMA1_Channel7_IRQn | DMA1 通道7 |
| 18 | ADC1_2_IRQn | ADC1/2 |
| 20 | EXTI9_5_IRQn | 外部中断线 5~9 |
| 21 | TIM1_BRK_IRQn | TIM1 刹车 |
| 22 | TIM1_UP_IRQn | TIM1 更新 |
| 23 | TIM1_TRG_COM_IRQn | TIM1 触发/换相 |
| 24 | TIM1_CC_IRQn | TIM1 捕获比较 |
| 25 | TIM2_IRQn | 定时器2 |
| 26 | TIM3_IRQn | 定时器3 |
| 27 | TIM4_IRQn | 定时器4 |
| 28 | I2C1_EV_IRQn | I2C1 事件 |
| 29 | I2C1_ER_IRQn | I2C1 错误 |
| 30 | I2C2_EV_IRQn | I2C2 事件 |
| 31 | I2C2_ER_IRQn | I2C2 错误 |
| 32 | SPI1_IRQn | SPI1 |
| 33 | SPI2_IRQn | SPI2 |
| 35 | USART1_IRQn | 串口1 |
| 36 | USART2_IRQn | 串口2 |
| 37 | USART3_IRQn | 串口3 |
| 38 | EXTI15_10_IRQn | 外部中断线 10~15 |
| 39 | RTCAlarm_IRQn | RTC 闹钟 |
| 40 | USBWakeUp_IRQn | USB 唤醒 |
| 41~44 | TIM8_BRK / TIM8_UP / TIM8_TRG_COM / TIM8_CC | （大封装）|
| 67 | USB_LP_CAN1_RX0_IRQn | USB 低优先级 / CAN1 RX0 |

::: warning 中断号以你的型号头文件为准
不同封装/型号的向量号有差异（例如 F103C8 没有 TIM8）。**永远用 CMSIS 里的枚举名**（`USART1_IRQn`）而不是数字，并用 `NVIC_EnableIRQ(USART1_IRQn)`。想确认：在 `stm32f103xb.h` 的 `IRQn_Type` 里查。
:::

> 写 ISR 时函数名必须与向量表一致（见 [中断、NVIC](/core/interrupts)）。名字拼错不会报编译错误，只会永远不进中断。

---

## 思考题

1. F1 和 F4 的 GPIO 基地址为什么不同？
2. F103 的 GPIOC 时钟在哪个寄存器？F407 呢？
3. 为什么写代码用 `GPIOA` 宏而不用裸地址？
4. F103 的 I2C 寄存器名和 F4 的有什么不同？
5. F103 在 72 MHz 下 Flash 等待周期应该是多少？F407 在 168 MHz 呢？如果设小了会怎样？
6. `NVIC_IPR` 每个中断占几个字节？为什么优先级值通常要左移 4 位？
7. IWDG 的三个 Magic 数分别是什么？为什么要"先 0x5555 再写 PR/RLR"？

<details>
<summary>参考答案（点击展开）</summary>

1. F1 的 GPIO 挂 APB2，F4 挂 AHB1，总线不同、地址布局不同（0x40010800 vs 0x40020000）。
2. F103 GPIOC 在 APB2ENR（IOPCEN 位），F407 GPIOC 在 AHB1ENR（GPIO CEN 位）。
3. 用宏可免手动算地址、可读、可维护，且随系列（F1/F4/H7）自动匹配正确的寄存器结构。
4. F1 老版 I2C 用 SR1/SR2（清标志靠读 SR1 再读 SR2 的序列），F4 的 I2C v2 改用 ISR/ICR（写 ICR 各位清标志）；两者结构完全不同，代码需重写。
5. F103 @72 MHz → 2 WS；F407 @168 MHz → 5 WS。设小了（比如 F407 设 2 WS）Flash 读取来不及 → 取到错误指令或数据 → 随机 HardFault，且降低主频后正常。
6. 占 1 字节，但芯片通常只实现高 4 位（或更少），低位无效。优先级值左移 4 位（或用 `NVIC_SetPriority`）才能落到有效位；直接写低位等于没设。
7. 0x5555（允许写 PR 与 RLR）、0xAAAA（喂狗/重装）、0xCCCC（启动看门狗）。KR 是"写保护"寄存器，必须先写入 0x5555 才能修改 PR/RLR，否则写入被忽略。

</details>
