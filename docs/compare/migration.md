---
title: 迁移实战：从 F103 移植到 F407 / F746 / H743
outline: deep
---

# 迁移实战：从 F103 移植到 F407 / F746 / H743

这是全书最"动手"的一章。我们假设你有一份能跑的 STM32F103 工程（寄存器或 HAL 皆可），要把它搬到 F407、F746 或 H743 上。内容按真实移植顺序组织：**先过清单 → 再逐项改代码 → 用 CubeMX 兜底 → 编译期宏核对 → 上板测试 → 查故障表**。涉及的差异原理见 [内核、时钟与总线差异](/compare/core-bus) 与 [外设差异与移植要点](/compare/peripherals)。

::: tip 本章怎么用
- 第一次移植：从头到尾走一遍。
- 只改某个外设：跳到对应小节，直接抄 `::: code-group` 里的对照代码。
- 移完不工作：直接跳到**故障排查表**和**测试清单**。
:::

## 学习目标

- 列出 F103 → F407/F746/H743 移植的完整检查清单，知道每项改什么。
- 写出 RCC、GPIO、AFIO→SYSCFG、NVIC、DMA、I2C 六处的**前后对照代码**。
- 说明 Flash 等待周期、擦除粒度、D-Cache 一致性在迁移中的处理方式。
- 用 `STM32F103xB` / `STM32F407xx` 这类编译宏定位条件编译代码。
- 用测试清单和故障排查表把移植后的板子调通。

---

## 迁移总检查清单

| # | 检查项 | F103 做法 | F407 / F746 / H743 做法 | 风险等级 |
|---|---|---|---|---|
| 1 | 工程宏 | `STM32F103xB` | `STM32F407xx` / `STM32F746xx` / `STM32H743xx` | 高 |
| 2 | 启动文件 | `startup_stm32f103xb.s` | 对应系列 `.s`，向量表内容全变 | 高 |
| 3 | 系统时钟 | `SystemClock_Config` 72 MHz | 168 / 216 / 480 MHz 全新配置 | 高 |
| 4 | Flash 等待周期 | 0/1/2 WS | F4 5 WS @168M；H7 4 WS @480M | 高 |
| 5 | GPIO 时钟 | `APB2ENR.IOPxEN` | `AHB1ENR.GPIOxEN`（H7: `AHB4ENR`） | 高 |
| 6 | AFIO | 开 `AFIOEN` + remap | **删除**，改 `AFR` + 开 `SYSCFG` 时钟 | 高 |
| 7 | 中断号 | `IRQn 0–42` | 重新映射（F407 到 81，H743 到 149） | 高 |
| 8 | DMA | 7 通道固定映射 | 16 流 + `CHSEL`；H7 加 DMAMUX | 高 |
| 9 | I2C | v1（SR1/SR2/DR/CCR） | v2（ISR/ICR/RXDR/TXDR/TIMINGR） | 高 |
| 10 | 串口标志 | 读 SR 再读 DR | F7/H7 读 ISR + RDR/TDR | 中 |
| 11 | 中断优先级 | 4 位实现 | 仍 4 位（F7/H7 内核支持 8 位但 ST 实现 4 位） | 中 |
| 12 | 堆栈大小 | 默认 1 KB/1 KB | HAL + RTOS 建议 ≥ 4 KB 栈 | 中 |
| 13 | 链接脚本 | `stm32f103xb_flash.ld` | 对应系列 `.ld`，Flash/RAM 地址和大小变 | 高 |
| 14 | 调试口 | SWD PA13/PA14 | 同名，但引脚图要重核 | 低 |
| 15 | 外设句柄 | `I2C_HandleTypeDef` 等 | 类型名相同，**底层实现按系列选库** | 中 |

::: warning 最容易漏的三项
1. **工程宏**（`STM32F103xB` → `STM32F407xx`）：不改的话 CMSIS 头文件选错，整个工程寄存器定义都是错的。
2. **AFIO 删除**：F4 的头文件里根本没有 `AFIOEN` 位，编译会报错——但如果你用宏封装过 RCC，可能只是静默开错时钟。
3. **链接脚本**：向量表和 RAM 起始地址不对，程序能编译、能下载，但一跑就 HardFault。
:::

---

## 1. 系统时钟：SystemClock_Config 三版对照

时钟是移植第一站，后面所有波特率、定时器周期都挂在它上面。

::: code-group

```c [F103 · 72 MHz]
// HSE 8 MHz → PLL ×9 = 72 MHz
RCC->CR |= RCC_CR_HSEON;
while (!(RCC->CR & RCC_CR_HSERDY));
FLASH->ACR |= FLASH_ACR_LATENCY_2;        // 48–72 MHz 用 2 个等待周期
RCC->CFGR |= RCC_CFGR_PLLSRC_HSE_PREDIV | RCC_CFGR_PLLMULL9;
RCC->CFGR |= RCC_CFGR_PPRE1_DIV2;         // APB1 = 36 MHz
RCC->CR |= RCC_CR_PLLON;
while (!(RCC->CR & RCC_CR_PLLRDY));
RCC->CFGR |= RCC_CFGR_SW_PLL;
while ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_PLL);
SystemCoreClock = 72000000;
```

```c [F407 · 168 MHz]
// HSE 8 MHz → PLLM=8, PLLN=336, PLLP=2 → 168 MHz
RCC->CR |= RCC_CR_HSEON;
while (!(RCC->CR & RCC_CR_HSERDY));
FLASH->ACR |= FLASH_ACR_LATENCY_5WS;      // 168 MHz 需要 5 个等待周期
RCC->PLLCFGR = (8u << 0) | (336u << 6) | (0u << 16) | RCC_PLLCFGR_PLLSRC_HSE;
RCC->CR |= RCC_CR_PLLON;
while (!(RCC->CR & RCC_CR_PLLRDY));
RCC->CFGR |= RCC_CFGR_PPRE1_DIV4;         // APB1 = 42 MHz
RCC->CFGR |= RCC_CFGR_PPRE2_DIV2;         // APB2 = 84 MHz
RCC->CFGR |= RCC_CFGR_SW_PLL;
while ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_PLL);
SystemCoreClock = 168000000;
```

```c [H743 · 480 MHz]
// HSE 25 MHz → PLL1：M=5, N=192, P=2 → 384? 常见配置 M=5,N=384,P=2 → 480 MHz
RCC->CR |= RCC_CR_HSEON;
while (!(RCC->CR & RCC_CR_HSERDY));
PWR->CR3 |= PWR_CR3_LDOEN;                // LDO 供电
PWR->D3CR |= PWR_D3CR_VOS_1 | PWR_D3CR_VOS_0;   // VOS0/1 等级
FLASH->ACR |= FLASH_ACR_LATENCY_4WS;      // 480 MHz = 4 个等待周期（AN4891）
RCC->PLLCKSELR = (5u << 0) | (2u << 4);   // HSE / M
RCC->PLL1DIVR = (384u - 1) << 0 | (2u - 1) << 9 | (2u - 1) << 16;
RCC->CR |= RCC_CR_PLL1ON;
while (!(RCC->CR & RCC_CR_PLL1RDY));
RCC->CFGR |= RCC_CFGR_SW_PLL1;
while ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_PLL1);
SystemCoreClock = 480000000;
```

:::

::: warning 三处必改
1. **Flash 等待周期**：F103 2 WS → F407 5 WS（168 MHz）→ H743 4 WS（480 MHz，H7 的 WS 数不是单调随主频涨，按 AN4891/datasheet 查）。等待周期不够的典型症状是**随机 HardFault 或取指错误**。
2. **APB 分频**：F103 的 APB1 上限 36 MHz；F407 APB1 42 MHz / APB2 84 MHz；H743 APB ≤120 MHz。旧代码里 `APB1 = 36 MHz` 的波特率计算宏要跟着改。
3. **电压等级**：H743 高主频前必须先配 `PWR` 的 VOS，否则上不了 480 MHz——这是 F103 上不存在的步骤。
:::

---

## 2. RCC：外设时钟使能位搬家

::: code-group

```c [F103]
// GPIO 在 APB2
RCC->APB2ENR |= RCC_APB2ENR_IOPAEN | RCC_APB2ENR_IOPCEN;
// AFIO 必须开（重映射/EXTI 行选择）
RCC->APB2ENR |= RCC_APB2ENR_AFIOEN;
// 串口 1 在 APB2，串口 2 在 APB1
RCC->APB2ENR |= RCC_APB2ENR_USART1EN;
RCC->APB1ENR |= RCC_APB1ENR_USART2EN;
// I2C1/SPI2/TIM2 在 APB1
RCC->APB1ENR |= RCC_APB1ENR_I2C1EN | RCC_APB1ENR_SPI2EN;
```

```c [F407]
// GPIO 全部搬到 AHB1
RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN | RCC_AHB1ENR_GPIOCEN;
// 没有 AFIO，EXTI 复用走 SYSCFG
RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN;
// 串口仍在 APB1/APB2，位名不变
RCC->APB2ENR |= RCC_APB2ENR_USART1EN;
RCC->APB1ENR |= RCC_APB1ENR_USART2EN | RCC_APB1ENR_I2C1EN | RCC_APB1ENR_SPI2EN;
```

```c [H743]
// GPIO 在 AHB4
RCC->AHB4ENR |= RCC_AHB4ENR_GPIOAEN | RCC_AHB4ENR_GPIOCEN;
RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN;
// SPI1/4/5/6 在 APB2，SPI2/3 在 APB1L —— 同名外设换总线
RCC->APB2ENR |= RCC_APB2ENR_SPI1EN;
RCC->APB1LENR |= RCC_APB1LENR_SPI2EN;
// 使能后必须等同步（H7 建议）
(void)RCC->AHB4ENR;
```

:::

移植要点：

- F1 的 `IOPxEN` 位名在 F4 变成 `GPIOxEN`，且**从 APB2 挪到 AHB1**（H7 是 AHB4）。照抄旧宏会编译不过——这是好事，能逼你改对。
- 删掉 `AFIOEN`，加 `SYSCFGEN`。
- H7 上外设时钟**使能后要读回一次寄存器**再访问外设（硬件同步延迟），HAL 的 `__HAL_RCC_*_CLK_ENABLED()` 宏已包含此操作。

---

## 3. GPIO 与引脚复用：CRL → MODER，remap → AFR

::: code-group

```c [F103 · 寄存器]
// PC13 推挽输出 2 MHz
RCC->APB2ENR |= RCC_APB2ENR_IOPCEN;
GPIOC->CRH &= ~(0xFu << 20);
GPIOC->CRH |=  (0x2u << 20);      // MODE=10(2MHz), CNF=00(推挽)
GPIOC->ODR |= GPIO_ODR_ODR13;

// USART1 重映射到 PB6/PB7
GPIO_PinRemapConfig(GPIO_Remap_USART1, ENABLE);
```

```c [F407 · 寄存器]
// PC13 推挽输出
RCC->AHB1ENR |= RCC_AHB1ENR_GPIOCEN;
GPIOC->MODER &= ~(3u << 26);
GPIOC->MODER |=  (1u << 26);      // 通用输出
GPIOC->OTYPER &= ~(1u << 13);     // 推挽
GPIOC->OSPEEDR |= (3u << 26);     // 高速
GPIOC->ODR |= GPIO_ODR_ODR13;

// USART1 在 PB6/PB7：开 AF1（不用 remap，直接选 AF）
RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN;
GPIOB->MODER &= ~((3u << 12) | (3u << 14));
GPIOB->MODER |=  ((2u << 12) | (2u << 14));   // 复用
GPIOB->AFR[0] &= ~((0xFu << 24) | (0xFu << 28));
GPIOB->AFR[0] |=  (1u << 24) | (1u << 28);    // AF1 = USART1
```

:::

HAL 写法对照：

```c [HAL · F103]
GPIO_InitStruct.Pin   = GPIO_PIN_9 | GPIO_PIN_10;
GPIO_InitStruct.Mode  = GPIO_MODE_AF_PP;
GPIO_InitStruct.Pull  = GPIO_PULLUP;
GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
// 没有 Alternate 字段，靠 AFIO remap 决定
HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);
```

```c [HAL · F407/F746/H743]
GPIO_InitStruct.Pin       = GPIO_PIN_9 | GPIO_PIN_10;
GPIO_InitStruct.Mode      = GPIO_MODE_AF_PP;
GPIO_InitStruct.Pull      = GPIO_PULLUP;
GPIO_InitStruct.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
GPIO_InitStruct.Alternate = GPIO_AF7_USART1;   // ← 新增
HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);
```

移植要点：

1. 删 `GPIO_PinRemapConfig()` → 加 `Alternate` 字段。
2. 删 `AFIOEN` → 加 `SYSCFGEN`（HAL 通常自动开）。
3. 时钟位：`APB2ENR.IOPxEN` → `AHB1ENR.GPIOxEN`（H7 `AHB4ENR`）。
4. 速度字段：F1 的 2/10/50 MHz 三档 → F4/F7 的 L/M/H/VH 四档，H7 还有 100 MHz+ 档。

---

## 4. NVIC：中断号与优先级

::: code-group

```c [F103]
// USART1 中断号 = 37，NVIC 优先级 4 位实现
NVIC_SetPriority(USART1_IRQn, 2);
NVIC_EnableIRQ(USART1_IRQn);

// 外部中断 0–4，EXTI 行经 AFIO 选择
NVIC_SetPriority(EXTI0_IRQn, 1);
NVIC_EnableIRQ(EXTI0_IRQn);
```

```c [F407]
// USART1 中断号仍是 37（恰好相同），但 EXTI 组变了
NVIC_SetPriority(USART1_IRQn, 2);
NVIC_EnableIRQ(USART1_IRQn);
// EXTI0–4 各自独立 IRQn（F103 上 EXTI0–4 是 5 个独立号，F4 相同）
// 但 DMA、USB、CAN 等 IRQn 编号与 F103 不同，必须查对应头文件
```

:::

::: warning 中断号不能跨系列照抄
F103 的 IRQn 范围是 0–42，F407 到 81，F746 到 97，H743 到 149。**同一个外设在不同系列的 IRQn 往往不同**（例如 `FDCAN1_IRQn` 只存在于 H7）。`startup_*.s` 和 `stm32*_it.c` 里的中断服务函数名必须与新系列的向量表一致，否则中断永远不进。

优先级位数：四代 ST 芯片都**只实现了 4 位**（`__NVIC_PRIO_BITS = 4`），M7 内核本身支持 8 位但 ST 没用满。所以 `NVIC_SetPriority(IRQn, 0–15)` 的写法不变，抢占优先级只有 16 级——移植时优先级分组 `HAL_NVIC_SetPriorityGrouping()` 的配置要重新确认（默认分组 4，F103 老工程常改成组 2，两边要一致）。
:::

---

## 5. DMA：固定通道 → 流 + CHSEL（H7 再加 DMAMUX）

这是移植中**改动最大、最容易翻车**的部分之一。

::: code-group

```c [F103 · 7 通道固定映射]
// DMA1 Channel5 = USART1_RX（硬件固定，不能改）
DMA1_Channel5->CCR &= ~DMA_CCR_EN;
DMA1_Channel5->CMAR = (uint32_t)rx_buf;
DMA1_Channel5->CPAR = (uint32_t)&USART1->DR;
DMA1_Channel5->CNDTR = sizeof(rx_buf);
DMA1_Channel5->CCR = DMA_CCR_TCIE | DMA_CCR_MINC | DMA_CCR_CIRC | DMA_CCR_EN;
// 请求号隐含在"用哪个 Channel"里
```

```c [F407 · 16 流 + CHSEL]
// USART1_RX 可以映射到 DMA2 Stream2/Stream5，通道 CHSEL=4
DMA2_Stream2->CR &= ~DMA_SxCR_EN;
while (DMA2_Stream2->CR & DMA_SxCR_EN);
DMA2_Stream2->PAR  = (uint32_t)&USART1->RDR;
DMA2_Stream2->M0AR = (uint32_t)rx_buf;
DMA2_Stream2->NDTR = sizeof(rx_buf);
DMA2_Stream2->FCR  = DMA_SxFCR_DMDIS | DMA_SxFCR_FTH_0;  // 4 字节 FIFO
DMA2_Stream2->CR   = DMA_SxCR_CHSEL_2 | DMA_SxCR_TCIE
                   | DMA_SxCR_MINC | DMA_SxCR_CIRC | DMA_SxCR_EN;
// CHSEL 决定请求源：同一 Stream 换 CHSEL 就换外设
```

```c [H743 · Stream + DMAMUX]
// DMAMUX 把外设请求任意映射到任意通道
DMAMUX1_Channel6->CCR = DMAMUX_CxCR_MUXID_6;   // 例：UART8_RX → DMA1 Ch6
DMA1_Stream6->PAR  = (uint32_t)&UART8->RDR;
DMA1_Stream6->M0AR = (uint32_t)rx_buf;
DMA1_Stream6->NDTR = sizeof(rx_buf);
DMA1_Stream6->CR   = DMA_SxCR_TCIE | DMA_SxCR_MINC
                   | DMA_SxCR_CIRC | DMA_SxCR_EN;
// 请求号不再由 CHSEL 固定，而是由 DMAMUX 的 MUXID 决定
```

:::

移植要点：

| 项目 | F103 | F407 / F746 | H743 |
|---|---|---|---|
| 通道数 | 7（DMA1） | 2 × 16 流 | DMA1/2 各 8 流 + MDMA 16 + BDMA 8 |
| 请求映射 | **固定**（Channel ↔ 外设） | `SxCR.CHSEL` 4 位可选 | **DMAMUX** 任意映射 |
| FIFO | 无 | 4 字节（`SxFCR`） | 有（深度按流） |
| 优先级 | `CCR.PL` | `SxCR.PL` | 同 F4 |
| 时钟 | `AHBENR.DMA1EN` | `AHB1ENR.DMA1/2EN` | `AHB1ENR.DMA1/2EN` + `DMAMUX1EN` |

1. F1 的"Channel5 = USART1_RX"这条**固定映射**在 F4 上要查 datasheet 的 DMA 请求表，选支持该 `CHSEL` 的 Stream。
2. F4/F7 的 DMA 初始化多了 **FIFO 控制字**（`SxFCR`），不配 FIFO 也能用，但成批传输效率低。
3. H7 要**额外开 DMAMUX 时钟**并配 `MUXID`，漏了就是 DMA 永不触发。
4. HAL：`HAL_UART_Receive_DMA()` 签名不变，但底层 `DMA_Handle` 的 `Instance` 和 `Init.Direction/PeriphInc/MemInc` 要按新芯片的 Stream 重配——**建议直接用 CubeMX 重新生成 DMA 配置**。

---

## 6. I2C：v1 → v2 寄存器重写

寄存器对照的完整表见 [I2C 一节](/compare/peripherals)。这里给可直接替换的代码。

::: code-group

```c [F103 · I2C v1 读写]
// 100 kHz 时序
I2C1->CR2 = 36;                 // PCLK1 = 36 MHz
I2C1->CCR = 180;                // 36M / (2×100k)
I2C1->TRISE = 37;
I2C1->CR1 |= I2C_CR1_PE;

// 写一个字节
I2C1->CR1 |= I2C_CR1_START;
while (!(I2C1->SR1 & I2C_SR1_ADDR));   // 地址命中
(void)I2C1->SR1; (void)I2C1->SR2;      // 读 SR1+SR2 清 ADDR
I2C1->DR = data;
while (!(I2C1->SR1 & I2C_SR1_TXE));
I2C1->CR1 |= I2C_CR1_STOP;
```

```c [F407/F746/H743 · I2C v2 读写]
// 时序整组来自 CubeMX（TIMINGR = 0x00C086CF 例）
I2C1->TIMINGR = 0x00C086CF;
I2C1->CR1 |= I2C_CR1_PE;

// 写一个字节
I2C1->CR2 = (0x50 << 1) | (1 << 16) | I2C_CR2_START;   // 地址 + NBYTES=1 + START
while (!(I2C1->ISR & I2C_ISR_TXIS));
I2C1->TXDR = data;
while (!(I2C1->ISR & I2C_ISR_TC));       // 传输完成
I2C1->CR2 |= I2C_CR2_STOP;

// 出错时清标志
if (I2C1->ISR & I2C_ISR_NACKF) I2C1->ICR = I2C_ICR_NACKCF;
```

:::

::: warning v1 → v2 的五个必改点
1. `START/STOP`：`CR1` → **`CR2`**。
2. 状态：`SR1/SR2` → **`ISR`**，清除写 **`ICR`**。
3. 数据：`DR` → **`RXDR`（收）/ `TXDR`（发）**。
4. 时序：`CCR` + `TRISE` → **`TIMINGR`**（CubeMX 生成，勿手算）。
5. 地址命中清法：v1 读 `SR1`+`SR2` → v2 写 `ICR.ADDRCF`。

HAL 层 `HAL_I2C_Master_Transmit/Receive()` 四代同名，**换句柄实例即可**；但必须用对应系列的 HAL 源文件（`stm32f4xx_hal_i2c.c`），不能把 F1 的 I2C 底层混进 F4 工程。
:::

---

## 7. Flash：等待周期与擦除粒度

| 项目 | F103 | F407 / F746 | H743 |
|---|---|---|---|
| 擦除单位 | **页 1 KB**（XL 密度 2 KB） | **扇区**：4 KB（前 4 个）/ 64 KB / 128 KB | **块 128 KB** |
| 编程单位 | 半字 16 位 | 字 32 位 | 字 32 位（双库可并行） |
| 等待周期 | 0/1/2 WS | F407: 5 WS @168 MHz | 4 WS @480 MHz |
| 寄存器 | `FLASH->ACR/KEYR/CR/SR` | 同名 + `SR` 位定义不同 | `FLASH_KEYR/CR/CCR/SR` 双库 |
| 解锁序列 | `KEY1=0x45670123, KEY2=0xCDEF89AB` | 同左 | 同左（每库一套） |

::: code-group

```c [F103 · 擦除 1 页]
FLASH->KEYR = 0x45670123; FLASH->KEYR = 0xCDEF89AB;
FLASH->CR |= FLASH_CR_PER;                 // 页擦除
FLASH->AR  = page_addr;
FLASH->CR |= FLASH_CR_STRT;
while (FLASH->SR & FLASH_SR_BSY);
FLASH->CR &= ~FLASH_CR_PER;
```

```c [F407 · 擦除 1 个 64 KB 扇区]
FLASH->KEYR = 0x45670123; FLASH->KEYR = 0xCDEF89AB;
FLASH->CR &= ~FLASH_CR_SNB;                // 扇区号 0–11
FLASH->CR |= FLASH_CR_SNB_4 | FLASH_CR_SNB_5;   // 例：扇区 5
FLASH->CR |= FLASH_CR_SER;
FLASH->CR |= FLASH_CR_STRT;
while (FLASH->SR & FLASH_SR_BSY);
FLASH->CR &= ~FLASH_CR_SER;
```

```c [H743 · 擦除 128 KB 块（Bank1）]
FLASH->KEYR1 = 0x45670123; FLASH->KEYR1 = 0xCDEF89AB;
FLASH->CR1 &= ~FLASH_CR_SER;
FLASH->CR1 |= FLASH_CR_SER | (2u << FLASH_CR_SNB_Pos);  // 块号
FLASH->CR1 |= FLASH_CR_START;
while (FLASH->SR1 & FLASH_SR_BSY);
```

:::

移植要点：

1. **擦除粒度变大**：F103 上按 1 KB 页存参数的分区表，到 F407 至少要按 4 KB 扇区对齐，到 H743 要按 128 KB 块规划——**参数区布局要重新设计**，旧的偏移量全作废。
2. **等待周期**：忘改 `LATENCY` 的症状是**跑高主频时随机死机、擦写 Flash 时死机**。
3. H7 有 **Bank1/Bank2 两套寄存器**（`CR1/CR2`），选库时注意目标地址在哪个 bank。
4. HAL：`HAL_FLASH_Program()`/`HAL_FLASHEx_Erase()` 签名相近，但 `FLASH_EraseInitTypeDef` 的 `TypeErase`/`Sector`/`NbSectors`（F4）与 `Block`/`NbBlocks`（H7）字段不同，用 CubeMX 生成的示例代码为准。

---

## 8. D-Cache 与 MPU：F7/H7 新增的坑

F103/F4 **没有数据 Cache**，F746 有 4 KB D-Cache，H743 有 16 KB D-Cache。这意味着**CPU 写进内存的数据可能还没到外设，外设 DMA 读到的是旧数据**。

::: warning 典型症状
"DMA 发送缓冲区改了内容，总线上还是旧数据"——F103 上从不出现，F7/H7 上必现。
:::

处理方式（二选一）：

```c [方案 A · 发送前清 D-Cache]
// CPU 写完 tx_buf 后、启动 DMA 前
SCB_CleanDCache_by_Addr((uint32_t *)tx_buf, sizeof(tx_buf));
HAL_UART_Transmit_DMA(&huart1, tx_buf, sizeof(tx_buf));
```

```c [方案 B · 用 MPU 把缓冲区设为 Device/Non-cacheable]
MPU_InitTypeDef MPU_InitStruct = {0};
MPU_InitStruct.Enable = MPU_REGION_ENABLE;
MPU_InitStruct.BaseAddress = 0x20000000;       // SRAM 区
MPU_InitStruct.Size = MPU_REGION_SIZE_256KB;
MPU_InitStruct.AccessPermission = MPU_REGION_FULL_ACCESS;
MPU_InitStruct.IsBufferable = MPU_ACCESS_BUFFERABLE;
MPU_InitStruct.IsCacheable = MPU_ACCESS_NOT_CACHEABLE;   // 关键
MPU_InitStruct.IsShareable = MPU_ACCESS_SHAREABLE;
HAL_MPU_ConfigRegion(&MPU_InitStruct);
HAL_MPU_Enable(MPU_PRIVILEGED_DEFAULT);
```

❌ 错误写法（F103 上能跑，F7/H7 上发出旧数据）：

```c
tx_buf[0] = 0xAA;                        // CPU 写进 D-Cache
HAL_UART_Transmit_DMA(&huart1, tx_buf, 1);   // DMA 从内存读 → 还是旧值
```

✅ 正确写法（发送前把 Cache 刷到内存）：

```c
tx_buf[0] = 0xAA;
SCB_CleanDCache_by_Addr((uint32_t *)tx_buf, 1);   // Cache → 内存
HAL_UART_Transmit_DMA(&huart1, tx_buf, 1);
```

移植要点：

1. 从 F103 迁到 F746/H743：**所有 DMA 缓冲区**要么 `Clean`/`Invalidate`，要么用 MPU 设为 Non-cacheable。
2. 接收方向：DMA 写完内存后 CPU 读之前要 `SCB_InvalidateDCache_by_Addr()`，否则读到 Cache 里的旧值。
3. `SCB_CleanInvalidateDCache_by_Addr()` 是最保险的一次性调用（在 `core_cm7.h` 里，F103 的 `core_cm3.h` 没有此函数——条件编译要用 `#if (__CM7_REV)` 或系列宏判断）。
4. 参考 [Cache 与 MPU](/core/cache-mpu)。

---

## 9. 编译宏：`STM32F103xB` vs `STM32F407xx`

条件编译是移植代码里最隐蔽的雷区。三个系列的宏名**格式都不同**：

| 系列 | 宏名 | 位数含义 |
|---|---|---|
| F103 中容量 | `STM32F103xB` | x = 中容量（64/128 KB） |
| F103 大容量 | `STM32F103xE` | x = 大容量（512 KB） |
| F407 | `STM32F407xx` | xx = 407 全系列 |
| F746 | `STM32F746xx` | 同上 |
| H743 | `STM32H743xx` | 同上 |

::: code-group

```c [F103 条件编译]
#if defined(STM32F103xB)
  #define LED_PORT   GPIOC
  #define LED_PIN    GPIO_PIN_13
  #define UART_DR    USART1->DR          // F1: DR 合一
  #define I2C_CLEAR_ADDR(bus) (void)(bus->SR1); (void)(bus->SR2)
#elif defined(STM32F407xx)
  #define LED_PORT   GPIOD
  #define LED_PIN    GPIO_PIN_12
  #define UART_DR    USART1->RDR         // F7/H7 才有 RDR，F4 仍是 DR
  #define I2C_CLEAR_ADDR(bus) bus->ICR = I2C_ICR_ADDRCF
#endif
```

:::

::: warning 迁移时的宏检查动作
1. 全局搜索 `STM32F103`、`STM32F1`，逐个判断是否要改成新宏。
2. 搜索 `USART1->DR`、`->SR1`、`->SR2`、`CCR`、`TRISE`、`AFIO`、`DMA1_Channel`——这些是 v1/旧架构专属，命中处基本都要改。
3. 搜索 `__disable_irq()`、内联汇编（`__asm`）：Cortex-M3/M4/M7 语法相同，但**位带操作**（`*(vu32*)(x)`）在 M7 上仍可用，不过建议换成 `__IO` 访问。
4. 启动宏变了以后，CMSIS 的 `stm32f4xx.h` 会自动包含正确的器件头文件——**前提是工程里只定义了一个系列宏**。从 CubeMX 生成的工程要注意别同时残留旧宏。
:::

---

## 10. 用 CubeMX 兜底：推荐的重生成流程

寄存器代码可以手工改，但如果原工程是 HAL + CubeMX，**最省事的路线是"重新生成 + 移植应用层"**：

| 步骤 | 操作 | 注意 |
|---|---|---|
| 1 | CubeMX 新建工程，选新芯片（如 F407VGT6） | 引脚图上按旧工程标好每个引脚 |
| 2 | 逐个外设配置成旧工程的参数 | 波特率、I2C 速率、定时器 PSC 按新主频**重算** |
| 3 | 配置时钟树（Clock Configuration 页） | CubeMX 会自动算 PLL 和等待周期 |
| 4 | 配置 NVIC / DMA | 中断号和 DMA 流由 CubeMX 分配，**不要沿用旧编号** |
| 5 | 生成代码，选新工程的工具链 | HAL 库版本选最新支持该系列的 |
| 6 | 把旧工程的 `.c/.h` 应用层拷进来 | 先编译，再逐个解决报错 |
| 7 | 全局搜索旧系列宏和旧寄存器名 | 见第 9 节的搜索清单 |

::: tip CubeMX 会替你做对的事
- Flash 等待周期、PLL 参数、APB 分频——按主频自动算。
- I2C v2 的 `TIMINGR`——按目标速率生成。
- DMA 流与 `CHSEL`、NVIC 中断号——按芯片数据手册分配。
- `SystemClock_Config` 的完整实现——含 H7 的 VOS 电压等级配置。

你只需要保证**应用层逻辑**里没有硬编码的旧系列假设。
:::

---

## 11. 上板测试清单

按顺序执行，**每一步通过再做下一步**：

| # | 测试项 | 通过标准 | 失败先查 |
|---|---|---|---|
| 1 | 下载 + 复位 | 不 HardFault，main 被进入 | 启动文件、链接脚本、工程宏 |
| 2 | LED 翻转（裸 GPIO） | 1 Hz 闪 | GPIO 时钟位（AHB1/AHB4）、MODER |
| 3 | SysTick / HAL_Delay | 1 s 准确 | `SystemCoreClock` 是否更新、时钟树 |
| 4 | 串口输出 | 115200 无乱码 | APB 分频 → 波特率 BRR、TX 引脚 AF |
| 5 | 串口中断收发 | 收到回显 | IRQn 号、NVIC 使能、ISR 里的标志位（SR→ISR） |
| 6 | 定时器中断 | 周期准确 | PSC/ARR 按新主频重算、时钟使能位 |
| 7 | ADC 采样 | 读到合理电压 | ADCCLK 分频、采样时间、通道映射 |
| 8 | I2C 读 ID | 读到器件 WHO_AM_I | TIMINGR、START 在 CR2、ADDR 清法 |
| 9 | SPI 读 Flash ID | 读到 0xEF/0xC8 等 | NSS 软件控制、时钟分频、FIFO 状态位 |
| 10 | DMA 传输 | 缓冲区数据正确 | CHSEL/DMAMUX、Cache Clean/Invalidate |
| 11 | CAN/USB 枚举 | 总线握手/枚举成功 | 过滤器数量、时钟源、PMA→OTG 底层 |
| 12 | 低功耗唤醒 | Stop/Standby 唤醒正常 | 唤醒源配置、电压调节器 |
| 13 | 连续跑 24 h | 无死机、无内存泄漏 | 等待周期、看门狗、栈溢出 |

---

## 12. 故障排查表（移植后不工作）

| 症状 | 最可能原因 | 定位方法 / 解决 |
|---|---|---|
| 一上电就 HardFault | 链接脚本/向量表错，或 Flash 等待周期不足 | 看 `LRO`（LR 寄存器）和栈顶；核对 `.ld` 与 `LATENCY` |
| 能跑但 72 MHz 时钟跑成别的频率 | `SystemCoreClock` 没更新，或 PLL 参数照抄 F1 | 打印 `SystemCoreClock`；F4 的 PLLM/N/P 与 F1 的 PLLMULL 完全不同 |
| LED 不亮 | GPIO 时钟开在了 `APB2ENR.IOPxEN`（F4 已挪走） | 改 `AHB1ENR.GPIOxEN`；H7 改 `AHB4ENR` |
| 串口乱码 | 波特率按 36 MHz APB1 算，实际 42 MHz | 重算 BRR；确认 `PPRE1_DIV4` |
| 串口一个字节都收不到 | 还在读 `SR` 再读 `DR`，或 IRQn 号错 | F7/H7 改读 `ISR`+`RDR`；核对 `stm32*_it.c` 函数名 |
| 重映射不生效 / EXTI 不触发 | 忘开 `AFIOEN`（F103）或忘开 `SYSCFGEN`（F4） | F103 开 AFIO；F4/H7 开 SYSCFG |
| I2C 总线无反应 | START 写在 CR1（v2 应写 CR2）；或 TIMINGR 是手算的 | 用 CubeMX 重生成 TIMINGR；核对 `CR2.START` |
| I2C 地址中断不断 | v2 清 ADDR 要写 `ICR.ADDRCF` | 改清除方式 |
| DMA 不搬数据 | F4 忘配 `CHSEL`；H7 忘配 DMAMUX；或没开 DMAMUX 时钟 | 查该外设的 DMA 请求表；`RCC->AHB1ENR.DMAMUX1EN` |
| DMA 数据是旧的（F7/H7） | D-Cache 未同步 | 发送前 `SCB_CleanDCache_by_Addr()`，接收后 `Invalidate` |
| CAN 发不出帧 | 过滤器编号 >13（F103）；或位时序按旧 PCLK 算 | 合并过滤器；按新 APB1 频率重算 BTR |
| USB 枚举失败 | 仍用 F103 的 PMA 写入函数 | 换 OTG 底层 `usbd_conf.c` |
| 跑一阵随机死机 | 等待周期不足、栈溢出、Cache 一致性 | 提高 `LATENCY`；加大栈；MPU 关 Cache |
| 看门狗复位 | IWDG 超时按旧 LSI 算，或忘了喂狗顺序 | 核对 LSI 典型 40 kHz；确认启动阶段先关/喂 IWDG |
| 国产替代（GD/APM）后 USB/I2C 异常 | 外设行为差异 | 见 [选型对比 · 国产替代](/compare/selection) |

---

## 13. 反向索引：功能点 → 改哪几处代码

第 1~12 节按"寄存器类别"组织。这一节反过来：**手里有一段 F103 代码，不知道要改哪里**，按功能查表。每行给出 F103 → F407 → H743 三列"改哪几处"，以及对应详解的章节。

### 13.1 一行一个功能点

| 功能点（在你代码里长这样） | F103 | F407 | H743 | 详解 |
|---|---|---|---|---|
| 进入 `main()` 后系统主频 | HSE×9，`CFGR.PLLMULL=0111`（写 7） | `PLLCFGR`：`PLLM=8, PLLN=336, PLLP=2, PLLQ=7` → 168 MHz | `PLLCKSELR` + `PLLCFGR` + `PLL1DIVR` → 480 MHz；调压 `PWR->CR3` SCALE0；Flash 等待周期 | §1 |
| 开 GPIO 时钟 | `RCC->APB2ENR \|= IOPxEN` | `RCC->AHB1ENR \|= GPIOxEN` | `RCC->AHB4ENR \|= GPIOxEN` | §2、[时钟系统](/core/clocks) |
| 开定时器 / UART / SPI 时钟 | `RCC->APB1ENR` / `APB2ENR` | 同名 | `RCC->APB1LENR`/`APB1HENR`/`APB2ENR`/`APB4ENR`（外设分到不同总线） | §2 |
| 配一个推挽输出引脚 | `CRH/CRL` 4 位：`CNF=00, MODE=10` | `MODER[1:0]=01` + `OTYPER=0` + `OSPEEDR`；无上下拉 `PUPDR=00` | 同 F4（寄存器名一样） | §3、[GPIO](/peripherals/gpio) |
| 配复用推挽（PWM/TX/SCK） | `CNF=10` + `MODE=10` | `MODER=10` + `AFR[x]=AF 号`（查数据手册复用表） | 同 F4，但 **AF 号查 H743 的复用表** | §3 |
| 外部中断引脚映射 PA0→EXTI0 | `AFIO->EXTICR[0] = 0`（开 `AFIOEN`） | `SYSCFG->EXTICR[0] = 0`（开 `SYSCFGEN`） | `SYSCFG->EXTICR[0] = 0`（`SYSCFG` 基址 0x58000400） | [EXTI](/peripherals/exit) |
| 引脚重映射（如 JTAG 脚做 GPIO） | `AFIO->MAPR` | 无"重映射"，靠 AFR 复用表 | 同 F4 | §3 |
| 中断优先级 | `NVIC_SetPriority` 4 位抢占（PRIGROUP 只设一次） | 同 F1（4 位） | 同 F1（4 位，优先级分组只设一次） | [中断](/core/interrupts) |
| 中断服务函数名 | `TIM3_IRQHandler`、`USART1_IRQHandler`、`DMA1_Channel1_IRQHandler` | 外设名同；**DMA 改为 `DMA1_Stream0_IRQHandler`** | 外设名同；DMA 为 `DMA1_Stream0_IRQHandler`；另有 `DMAMUX1_OVR_IRQHandler`、`ADC3_IRQHandler` 等 | §4 |
| 改 1 ms 延时 / `HAL_Delay` | SysTick 时钟 `HCLK/8`，`LOAD=9000-1` | `HAL_InitTick` 用 `HCLK` 分频；`SystemCoreClock` 更新为 168 MHz | 同 F4，`SystemCoreClock` = 480 MHz；HAL 用 `uwTickFreq` | [时钟](/core/clocks) |
| 串口收发 | `SR`/`DR`，`BRR = PCLK/baud` | 同 F1（`SR`/`DR`），`BRR` 按 APB 频率重算 | **`ISR` + `RDR`/`TDR`**，`CR1.FIFOEN`；无 `DR` 字段 | §1、[UART](/peripherals/uart) |
| 串口波特率 | `BRR = 72000000/115200` | `BRR = 84000000/115200`（APB2=84 MHz）或 `42000000/baud`（APB1） | 按 `USARTx` 所在 APB 时钟（APB1/APB2/APB4）算；`BRR` 公式同 F1 | [UART](/peripherals/uart) |
| 定时器 PWM / 定时中断 | `TIMx->PSC/ARR/CCMRx/CCER`，`APB1×2` 时钟 72 MHz | 寄存器同名；按 APB1=42→84 MHz 重算 PSC/ARR | 寄存器同名；按 APB 频率重算；**新外设时钟在 `RCC->APBxENR` 里** | §1、[定时器](/peripherals/timer) |
| 定时器触发 ADC（TRGO） | `TIM3->CR2.MMS=010`；ADC `EXTSEL=100` | 同上，`EXTSEL` 选择更多（TIM2/3/4/5/8 TRGO） | 同上 + 7 位 EXTSEL | [多外设联动](/practice/cross-peripheral) |
| 编码器接口 | `SMCR.SMS=011` | 同 F1 | 同 F1 | [定时器](/peripherals/timer) |
| ADC 读电压 | 先 `CR2.EXTSEL=111` + `EXTTRIG=1`，再 `CR2.SWSTART`；`SR.EOC`；ADCCLK = 72/6；`CR2.RSTCAL`+`CAL` 校准 | `ADC123_COMMON->CCR.ADCPRE` 配分频（/2/4/6/8，≤36 MHz）；**没有 `CAL`**，做软件零点/增益补偿 + `VREFINT_CAL`；`CR1.RES=00` 为 12 位；启动用 `CR2.SWSTART`（`EXTSEL` 也要先选 SWSTART） | `ADC12_COMMON`/`ADC3_COMMON` 配 `PRESC`；**原生 16 位**；`CR.ADCAL` 校准；`ADEN`/`ADVREGEN`、等 `ISR.LDORDY`；DMA 走 DMAMUX | [ADC](/peripherals/adc) |
| ADC 多通道扫描 + DMA | `SQR1.L`（`[23:20]`）/`SQR3` + `CR1.SCAN` + `CR2.DMA` + DMA1_CH1 | `SQR1.L[3:0]`（低位）、`CR2.DMA` + DMA2 流（`ADC1`→DMA2_Stream0/CH0，`ADC2`→Stream2/CH1，`ADC3`→Stream0/CH2） | `SQR1` 的 `L[3:0]` 在低位，`CFGR.DMNGT` 选 DMA 模式，DMA 经 DMAMUX；**Cache 维护** | [ADC](/peripherals/adc) |
| DMA 搬运 | `DMA1_Channelx->CCR/CNDTR/CPAR/CMAR`，固定通道表 | `DMA1_Streamx->CR/NDTR/PAR/M0AR/M1AR`，**`CR.CHSEL[27:25]` 选请求源** | 同 F4 的流寄存器 + **`DMAMUX1_CxCR` 配 `DMAREQ_ID`**；DMA 请求表查 H743 数据手册 | §5、[DMA](/core/dma) |
| I²C 主机读写 | v1：`CR1/CR2/SR1/SR2/DR/CCR/TRISE` | v2：`TIMINGR`、`CR2.START/SADD/NBYTES`、`ISR`、`ICR`、`RXDR/TXDR` | 同 F4（v2） | §6、[I²C](/peripherals/i2c) |
| SPI 收发（W25Q 等） | `CR1/CR2/SR/DR` | 同名（`CR1.DFF` 选帧宽，无 FIFO） | **新 SPI 外设**：`CR1/CR2`、`CFG1/CFG2`、`SR`、`IFCR`、`TXDR/RXDR`；先 `SPI1->CR1 \|= SPE` 并配 `CFG2.MASTER`、`CFG1.MBR`/`DSIZE` | [SPI](/peripherals/spi) |
| 软件片选 CS | 任意 GPIO + BSRR | 同 F1 | 同 F1 | [SPI](/peripherals/spi) |
| 内部 Flash 擦写 | `FLASH->KEYR/CR/SR/AR`，1 KB 页 | 同名寄存器；扇区 16K/64K/128K；`FLASH->CR` 的 `SER/SNB` 位 | `FLASH->KEY1/KEY2`、`CR1/CR2`、`SR1`、`AR1/AR2`、`CCR`；128 KB 块；错误位 `OPERR/INCERR`（`SR1`/`CCR`） | [Flash](/guide/flash-option-bytes)、§7 |
| 参数区大小/对齐 | 1 KB 对齐，页 = 1 KB | 看放哪个扇区（16K 起） | 128 KB 块对齐；**不能和代码同块** | §7 |
| Option Bytes | `FLASH->OBR` 读，`OB->RDP/USER` 写（`0x1FFFF800`），`OPTKEYR` 解锁 | `FLASH->OPTR`、`FLASH->OPTKEYR` | `FLASH->OPTSR_CUR/OPTSR_PRG`、`FLASH->PRGKEYR`（1.2V 域）+ `FLASH->KEY2` | [Flash](/guide/flash-option-bytes) |
| CAN 位时序 | `CAN->BTR = BRP\|TS1\|TS2\|SJW`（36 MHz APB1） | 按 APB1=42 MHz 重算（500k：例如 BRP/TS1/TS2 查 CubeMX） | `FDCAN` 是全新外设：`NBTP` + 消息 RAM（`FDCAN_CFG` 等），不是旧 CAN 寄存器 | [CAN](/peripherals/can) |
| RTC | `RCC_BDCR` + `PWR_CR.DBP` + `RTC->CRL/CNT/PRL/ALR`（F1 老 RTC） | **新 RTC**（APB1 外设，`TR/DR/PRER/CR/WUTR`），时钟来自 LSE/LSI/HSE | 同 F4 的日历 RTC（在 D3 域，配置时钟要选来源） | [RTC](/peripherals/rtc) |
| 看门狗 | `IWDG->KR/PR/RLR`；`WWDG->CR/CFR` | `IWDG->KR/PR/RLR/SR/WINR`（加了窗口）；`WWDG` 多了窗口配置 | 同 F4，另加窗口看门狗 `WWDG->WINR` | [看门狗](/peripherals/watchdog) |
| USB | F1 USB FS（`USB->EPnR`、PMA 0x40006000） | `OTG_FS`（`USB_OTG_FS`、FIFO、`HAL_PCD` 底层） | `OTG_HS`（`USB_OTG_HS`、可选 ULPI）+ Cache 维护 | [USB 外设](/peripherals/usb)、[USB 应用](/practice/usb-apps) |
| 低功耗唤醒 | `PWR->CR` LPDS/PDDS + `WFI` | `PWR->CR1` LPDS/PDDS + `PWR->CSR` | `PWR->CR1` LPMS + `PWR->CPUCR` + D3 域独立控制 | [低功耗](/practice/low-power)、[电源](/core/power) |
| 启动文件向量表 | `startup_stm32f103xb.s` | `startup_stm32f407xx.s` | `startup_stm32h743xx.s`（H7 向量更多，DMA 是 Stream） | [内存映射](/core/memory-map) |
| 链接脚本 | `FLASH 0x08000000 64K / RAM 0x20000000 20K` | `FLASH 0x08000000 512K / RAM 0x20000000 128K`（CCM 另算） | `FLASH 0x08000000 2M / RAM 0x20000000 128K` + `RAM_D2 0x30000000` + `RAM_D1 0x24000000`（DMA 缓冲放 D2） | [内存映射](/core/memory-map) |

### 13.2 "改哪几处"的通用套路（三步）

拿到任何一段 F103 代码，按这三步扫一遍，基本不会漏：

```
第 1 步 找"时钟使能 + 外设基地址"：凡出现 RCC->xxxENR、外设宏（GPIOA/TIM3/USART1）
       → 查新芯片的 RCC 寄存器名（APB1LENR/AHB4ENR…）与头文件是否还叫这个名字
第 2 步 找"外设寄存器布局"：若外设换了 IP（I2C v1→v2、USB FS→OTG、SPI 旧→新、CAN→FDCAN、
       RTC 老→日历、Flash 新算法），整段驱动重写或直接用 HAL/CubeMX 生成
第 3 步 找"数字"：PSC/ARR/BRR/ADCCLK/等待周期/扇区大小/链接脚本内存大小 —— 全部按新主频与新芯片重算
```

### 13.3 各章"迁移时最容易踩的 1 个坑"（一键跳转）

| 功能 | 一句话坑 | 章 |
|------|---------|----|
| 时钟 | F4 的 PLL 是 M/N/P/Q，不是 `PLLMULL`；`SystemCoreClock` 要更新 | [时钟系统](/core/clocks) |
| GPIO | F4/H7 的 GPIO 在 **AHB1/AHB4**，不是 APB2 | [GPIO](/peripherals/gpio) |
| EXTI | `AFIO` 换成 `SYSCFG`，时钟位也换了 | [EXTI](/peripherals/exit) |
| 定时器 | APB 分频变了，PSC/ARR 要按新的定时器时钟重算 | [定时器](/peripherals/timer) |
| 串口 | F7/H7 是 `ISR` + `RDR/TDR`，没有 `DR` | [UART](/peripherals/uart) |
| ADC | F4 要配 `ADC123_COMMON->CCR`（分频/多模式），但**没有硬件校准**；H7 是原生 16 位 + 独立公共寄存器 + `ADCAL` | [ADC](/peripherals/adc) |
| I²C | v2 的 START 在 `CR2`，ADDR 要写 `ICR.ADDRCF` | [I²C](/peripherals/i2c) |
| SPI | H7 是全新 SPI IP（CFG1/CFG2/TXDR/RXDR/IFCR） | [SPI](/peripherals/spi) |
| DMA | F4 流 + CHSEL；H7 还要 DMAMUX + Cache 维护 | [DMA](/core/dma) |
| Flash | 擦除粒度 1 KB → 扇区/128 KB；参数区分区要重规划 | [Flash](/guide/flash-option-bytes) |
| 低功耗 | PWR 寄存器拆分，H7 有 D1/D2/D3 域独立保持 | [低功耗](/practice/low-power) |
| 看门狗 | LSI 频率与超时公式各系列略有差别，H7 的 IWDG 在 D3 域 | [看门狗](/peripherals/watchdog) |

---

## 思考题

1. 移植时"工程宏不改"会导致什么后果？为什么它排在检查清单第一位？
<details>
<summary>答案</summary>

工程宏决定 CMSIS 包含哪个器件头文件（`stm32f103xb.h` vs `stm32f407xx.h`）。不改的话，所有寄存器结构体、位定义、IRQn 枚举、外设基地址都是 F103 的，编译可能"看似通过"（宏封装处）但运行时访问的地址和位全是错的，或者直接大面积编译报错。它决定后续一切代码的正确性，所以排第一。
</details>

2. 从 F103 迁到 H743，Flash 参数区原来按 1 KB 页存放，现在为什么必须重新规划？
<details>
<summary>答案</summary>

F103 擦除单位是 1 KB 页；F407 是 4/64/128 KB 扇区；H743 是 128 KB 块。H7 上擦一次会连带擦掉 128 KB，若参数区与其他程序代码同块，擦参数会把代码一起擦掉；且旧的 1 KB 对齐偏移在新粒度下无法单独擦写。必须把参数区重新规划到独立的 128 KB 块（或使用双 bank 分区）。
</details>

3. 为什么 F7/H7 上"DMA 发送的数据总线上是旧的"，而 F103 从不出现？
<details>
<summary>答案</summary>

F103/F4 没有数据 Cache，CPU 写内存立即到达总线；F746 有 4 KB、H743 有 16 KB D-Cache，CPU 写缓冲区先落在 Cache，DMA 走总线读到的还是内存里的旧数据。解决：发送前 `SCB_CleanDCache_by_Addr()` 把 Cache 刷到内存，或用 MPU 把该缓冲区设为 Non-cacheable。
</details>

4. 列出 I2C 从 v1 移到 v2 的五个必改点。
<details>
<summary>答案</summary>

1. START/STOP 从 CR1 挪到 CR2；
2. 状态寄存器 SR1/SR2 合并为 ISR，清除改写 ICR；
3. 数据寄存器 DR 拆为 RXDR/TXDR；
4. 时序 CCR+TRISE 换成 TIMINGR（CubeMX 生成）；
5. 地址命中 ADDR 的清除：v1 读 SR1+SR2，v2 写 ICR.ADDRCF。
</details>

5. 串口从 F103 移到 F746 后收不到中断，但 F407 上同一份代码可以——为什么？
<details>
<summary>答案</summary>

F103 和 F4 的 USART 都是 SR+DR 结构，判断 `SR.RXNE`、读 `DR` 的代码在两者上都成立；F7 改为 ISR+RDR/TDR 结构，`USART1->DR` 字段在 F7 的头文件里不存在（或语义不同），中断服务函数里读 SR/DR 的判断永远不成立，所以收不到。改读 `ISR` 与 `RDR` 即可。
</details>
