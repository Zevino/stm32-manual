---
title: 一页纸速查卡
outline: deep
---

# 一页纸速查卡

> 每章的核心公式与"最小可用配置"压缩到一张表里。写代码时随手翻；按 `Ctrl+P` 可直接打印成一页 A4。
> 详细解释都在各章正文，这里只留**结论与算式**。

---

## 一、时钟（[时钟系统](/core/clocks)）

```
F103 @ 72 MHz（HSE 8 MHz，PLL ×9）：
  HSE 8M → PLL ×9 = 72M (SYSCLK) → AHB ÷1 = 72M (HCLK)
  APB1 ÷2 = 36 MHz（定时器 TIM2~4 时钟 = 36×2 = 72 MHz）
  APB2 ÷1 = 72 MHz（定时器 TIM1 时钟 = 72 MHz）
  ADC 预分频 ÷6 = 12 MHz（上限 14 MHz）
  USB 预分频 ÷1.5 = 48 MHz（USBPRE=0）

Flash 等待周期（F1 2.7~3.6 V）：0~24 MHz→0WS，24~48→1WS，48~72→2WS（HSI 开时还要加 1 个延迟）
```

| 外设 | 备注 |
|------|------|
| F407 | SYSCLK 168 MHz 需 PLL 参数按 CubeMX 自动生成；APB1 ≤ 42 MHz、APB2 ≤ 84 MHz |
| H743 | 480 MHz 需电源电压 scale 0；APB1 ≤ 120 MHz、APB2 ≤ 120 MHz；外设时钟来自 **D2/D3 域**，内核时钟 ≠ 外设时钟 |
| 定时器时钟规则 | 挂 APB 的定时器：APB 分频 ≠ 1 时时钟 = APB × 2（F1/F4/F7/H7 通用） |
| 波特率 | `USART_BRR = f_PCLK / (16 × baud)`（OVER8=0）；F103 用时钟除以波特率取整 |
| WDG | IWDG 时钟 = LSI（约 40 kHz，30~60 kHz），超时 = (RLR+1) × (4 × 2^PR) / f_LSI |

---

## 二、GPIO（[GPIO 详解](/peripherals/gpio)）

| 模式 | F1 `CNF[1:0] | MODE[1:0]` | F4/H7 `MODER` + `PUPDR` | 用途 |
|------|-------------|--------------------------|----------------------|------|
| 模拟输入 | CNF=00, MODE=00 | MODER=11 | ADC/DAC |
| 浮空输入 | CNF=01, MODE=00 | MODER=00, PUPDR=00 | 外部已有上下拉 |
| 上拉/下拉输入 | CNF=10, MODE=00 | MODER=00, PUPDR=01/10 | 按键 |
| 通用推挽输出 | CNF=00, MODE=01/10/11 | MODER=01 | LED |
| 通用开漏输出 | CNF=01 | MODER=01 + OTYPER=1 | I²C |
| 复用推挽 | CNF=10 | MODER=10 | UART TX、SPI SCK/MOSI、PWM |
| 复用开漏 | CNF=11 | MODER=10 + OTYPER=1 | UART RX（单线）、I²C |

```
F1 输出速度：MODE=01 2MHz, 10 10MHz, 11 50MHz
置位/复位：GPIOA->BSRR = 1<<pin（置位）；= 1<<(pin+16)（复位）；BSRR 原子操作不要读改写 ODR
读输入：IDR；读输出：ODR
引脚号 < 8：CRL；>= 8：CRH；每脚占 4 位（CNF 高 2 位、MODE 低 2 位）
F4/H7 MODER 每脚 2 位（00 输入 01 输出 10 复用 11 模拟）；OSPEEDR 每脚 2 位；PUPDR 每脚 2 位；AFR 每脚 4 位（AFRL/H）
```

---

## 三、定时器（[定时器全解](/peripherals/timer)）

```
PWM 频率   f_PWM = f_TIM / ((PSC+1) × (ARR+1))
占空比      = CCR1 / (ARR+1)       （PWM 模式 1，有效电平高）
溢出中断时间 = (PSC+1)×(ARR+1) / f_TIM
```

| 项 | F103 最小配置（TIMx PWM CH1） |
|----|-----------------------------|
| 时钟 + 引脚 | RCC 使能 TIMx；引脚复用推挽（AF） |
| 时基 | `PSC=72-1; ARR=1000-1;` + `EGR = 1<<0`（产生更新事件） |
| 输出 | `CCMRx` = OC1M=110（PWM1，在 `[6:4]`）+ OC1PE；`CCER` = CC1E（bit0）；`BDTR.MOE=1` 仅高级定时器 TIM1/TIM8 |
| 启动 | `CR1 = CEN (1<<0)`；首次修改 CCR 在更新事件后生效（建议 ARPE=1） |
| 编码器 | `SMCR` = SMS=011（编码器模式 3，在 `[2:0]`）+ `CCMR1` 输入滤波 + `CCER` CC1E/CC2E；`CNT` 读方向计数 |
| 触发 ADC | `CR2.MMS=010`（更新事件→TRGO）+ 更新/比较事件 |

::: tip F1 高级定时器（TIM1/TIM8）
必须 `TIM1->BDTR |= TIM_BDTR_MOE`（bit15）才有 PWM 输出；带死区（`BDTR.DTG`）、刹车（`BKIN`）。TIM2~TIM5 是通用定时器，无 MOE。
:::

---

## 四、UART（[串口 UART/USART](/peripherals/uart)）

```
BRR = f_PCLK / baud（OVER8=0 时 = f/baud；为 16 倍过采样，小数部分在低 4 位 占/16）
115200 @72 MHz: 72000000/115200 = 625 = 0x0271（精确无误差）
8N1: CR1 = UE | TE | RE | M=00(8位) | PCE=0   （M=01 是 9 位数据位，bit12）
发送: while(!(SR & TXE)); DR = c;
接收: if(SR & RXNE) c = DR;  （先读 SR 再读 DR）
中断: CR1 |= RXNEIE; NVIC_EnableIRQ(USARTx_IRQn); 中断里 if(SR & RXNE) 读 DR
DMA  : CR3 |= DMAR/ DMAT; DMA 通道 CPAR = &USART->DR
错误: SR.PE/FE/NE/ORE + SR+DR 序列清; 读出 DR 才能清 RXNE
```

| 系列差异 | 寄存器 |
|---------|--------|
| F1 / F4 | `SR` + `DR` |
| F7 | `ISR` + `RDR` / `TDR`（字段名变了，`DR` 不再存在）；**无 FIFO**、无 `CR1.FIFOEN` |
| H7 | 同 F7 的 `ISR`/`RDR`/`TDR`，另加 `CR1.FIFOEN`（bit29）FIFO 使能、`CR3.RXFTCFG`/`TXFTCFG` 收发 FIFO 阈值、`ISR.RXFNE/TXFNF`（FIFO 非空/非满，FIFOEN=0 时等同 RXNE/TXE） |

---

## 五、I²C（[I²C 总线](/peripherals/i2c)）

```
F1 v1 寄存器：CR1 PE/START/SWRST; CR2 FREQ/ITERREN/ITEVTEN; OAR1/OAR2; DR; SR1; SR2; CCR; TRISE
  FREQ = f_PCLK(MHz)；CCR 标准模式 = f/(2×100k)，快速模式需 DUTY 位
  TRISE = FREQ + 1（标准）/ (FREQ×300ns) +1（快速）
起始: CR1 |= START；等 SR1.SB；写地址(7位<<1 | R/W)；等 ADDR(SR1) 后读 SR2 清 ADDR
数据: 写 DR 后等 TXE/BTF；收: 等 RXNE 读 DR；NACK: SR1.AF；STOP: CR1 |= STOP
```

| 步骤 | v2（F4/F7/H7） |
|------|--------------|
| 时序 | `TIMINGR`（CubeMX 生成，或按 f_PCLK + 速率查 AN4235） |
| START | `CR2 |= START`；地址写 `CR2.SADD`(7位) + RD_WRN + NBYTES |
| 状态 | `ISR`（TXE/RXNE/TC/STOPF/NACKF/BUSY） |
| 清标志 | 写 `ICR`（`ADDRCF`/`NACKCF`/`STOPCF`/`BERRCF`/`ARLOCF`） |
| 卡死恢复 | 软件 9 个 SCL 脉冲 + STOP；然后 SWRST 复位外设（v1：`CR1.SWRST`；v2：先 PE=0 再 PE=1） |

---

## 六、SPI（[SPI 总线](/peripherals/spi)）

```
四种模式:  CPOL(空闲电平) / CPHA(第几边沿采样)
  Mode0: CPOL=0, CPHA=0  → 上升沿采样（多数 Flash、W25Q）
  Mode1: 0,1 → 下降沿采样；Mode2: 1,0 → 下降沿采样；Mode3: 1,1 → 上升沿采样
SPI_CR1: MSTR=1, BR[2:0]=000(/2) 001(/4) 010(/8) 011(/16) ... 111(/256), SPE=1
SPI_CR2: TXDMAEN / RXDMAEN  (使用 DMA)
发送: while(!(SR & TXE)); DR = b;
接收: while(!(SR & RXNE)); b = DR;   （全双工：发一个字节同时收一个）
结束: while(SR & BSY);   （BSY=1 表示还在移位，必须等）
```

| 注意 | 说明 |
|------|------|
| 片选 | 每从机一个 GPIO CS，拉低选中，传输期间保持低 |
| F4/H7 软件 NSS | `CR1.SSM=1, SSI=1`（主机），否则 MODF 错误 |
| 模式切换 | 改 CPOL/CPHA/BR 前先 `SPE=0`，改完再开 |
| 用 `HAL_SPI_TransmitReceive` | 全双工只发不收时 `HAL_SPI_Transmit` 会丢 MISO |

---

## 七、ADC（[ADC 模数转换](/peripherals/adc)）

```
ADC 时钟 ≤ 14 MHz（F1）: ADCPRE=/6 @72 MHz → 12 MHz
转换时间 = 采样时间 + 12.5 周期；采样时间选 55.5 / 71.5 周期适合高阻源
电压 = ADC 值 × VREF+ / 4096（12 位）；F1 内部 VREFINT ≈ 1.20 V（测电源电压用）
```

| 步骤 | F103 寄存器 |
|------|------------|
| 上电 | `CR2 |= ADON`，等 ≥ 1 µs（通常几个循环） |
| 校准 | `CR2 |= RSTCAL` 等清 → `CR2 |= CAL` 等清（**仅 F1 这样**；F4/F7 没有校准位） |
| 单次 | 先 `CR2.EXTSEL=111` + `CR2.EXTTRIG=1`，再 `CR2 |= SWSTART`；等 `SR.EOC`、读 `DR` |
| 连续 | `CR2 |= CONT`（bit1）+ SWSTART；每次 EOC 读 DR |
| 扫描 + DMA | `CR1.SCAN=1`、`SQR1.L=通道数-1`、`CR2.DMA=1`、DMA 外设地址 `&ADC1->DR`（16 位） |
| 外部触发 | `CR2.EXTSEL` + `EXTTRIG`；TIM3_TRGO：EXTSEL=100 |
| 校准/偏移 | `CR2.ALIGN`（左/右对齐）；F1 无硬件偏移补偿（软件减） |
| 温度传感器 | `CR2.TSVREFE=1`，通道 16（F103） |
| VREFINT | 通道 17（F103），TSVREFE=1 使能 |

| 系列差异 | 要点 |
|---------|------|
| F4 | **无硬件校准**（没有 `CAL`/`HAL_ADCEx_Calibration_Start`，用零点/增益软件补偿 + `VREFINT_CAL` 校正）；ADC 时钟来自 `ADC123_COMMON->CCR.ADCPRE`（/2/4/6/8，≤ 36 MHz）；多 ADC 同步用 `CCR.MULTI`，结果在 `CDR`（`[15:0]`=ADC1，`[31:16]`=ADC2） |
| H7 | **原生 16 位**（`CFGR.RES`），过采样在 `CFGR2`；校准 `CR.ADCAL`；`SQR1.L[3:0]` 在低位；`CR.ADEN/ADVREGEN`、`LDORDY`；注入仍在（`ADC_JSQR`/`JDR1~4`、`CFGR.JQDIS`）；D-Cache 一致性 |

---

## 八、DMA（[DMA 深入](/core/dma)）

```
F103: DMA1 有 7 通道；每个通道有 4 个寄存器：CCR, CNDTR, CPAR, CMAR
  CCR 位：EN(0), TCIE(1), HTIE(2), TEIE(3), DIR(4 1=内存→外设), CIRC(5), PINC(6), MINC(7),
          PSIZE(9:8), MSIZE(11:10), PL(13:12), MEM2MEM(14)
  标志：ISR.GIF/TCIF/HTIF/TEIF；清：IFCR 写 1
  请求映射（F103 中容量，RM0008 表 78；ADC1/ADC2 共用 DMA1_CH1）：
    CH1: ADC1, TIM2_CH3, TIM4_CH1
    CH2: SPI1_RX, USART3_TX, TIM1_CH1, TIM2_UP
    CH3: SPI1_TX, USART3_RX, TIM1_CH2, TIM3_CH3, TIM3_UP
    CH4: SPI2/I2S2_RX, USART1_TX, I2C2_TX, TIM1_CH4, TIM1_TRIG, TIM1_COM, TIM4_CH2
    CH5: SPI2/I2S2_TX, USART1_RX, I2C2_RX, TIM1_UP, TIM2_CH1, TIM4_CH3
    CH6: USART2_RX, I2C1_TX, TIM1_CH3, TIM3_CH1, TIM3_TRIG
    CH7: USART2_TX, I2C1_RX, TIM2_CH2, TIM2_CH4, TIM4_UP
F4: DMA1/DMA2 各有 8 流 × 8 通道（CHSEL 选源），有 FIFO
H7: DMAMUX 任意路由 + FIFO + D-Cache 维护（Clean/Invalidate）
```

---

## 九、中断与 NVIC（[中断、NVIC 与异常](/core/interrupts)）

```
F1 优先级：4 位（AIRCR.PRIGROUP 分抢占/子优先级，默认全抢占或 2+2）
  NVIC_SetPriority(IRQn, n); NVIC_EnableIRQ(IRQn);
  HAL_NVIC_SetPriority(IRQn, preempt, sub);
  SysTick 优先级 = 最低建议（0xF0 或 15）
  PendSV = 最低（FreeRTOS 用）、SVC = 次低
  中断向量表：startup 文件；偏移在 SCB->VTOR（bootloader 跳转需重设）
  优先级分组注意：AIRCR.PRIGROUP 只设一次（放在 main 开头）；库函数会覆盖
  中断里只置标志、搬数据、清标志；耗时处理放主循环
  Cortex-M3: 12 个系统异常 + 外设中断（F103 中容量 IRQn 0~42 共 43 条 IRQ 线，向量表 16+43=59 项）
  F4/F7/H7: AIRCR.PRIGROUP 可 4 位抢占+0 位子；H7 有 16 级（4 位）+ 多数外设向量
```

---

## 十、Flash 与 Option Bytes（[内部 Flash 与 Option Bytes](/guide/flash-option-bytes)）

```
F103 解锁: FLASH->KEYR = 0x45670123; FLASH->KEYR = 0xCDEF89AB;
擦页: FLASH->CR |= PER | AR=页地址; FLASH->CR |= STRT; 等 SR.BSY=0; CR &= ~PER
写半字: FLASH->CR |= PG; *(__IO uint16_t*)addr = data; 等 BSY; CR &= ~PG
锁: FLASH->CR |= LOCK
F103 页大小: 中容量 1 KB / 页（C8 共 64 页）；F4 扇区 16K/64K/128K；H7 扇区 128K（分 bank）
Option Bytes F103: 0x1FFFF800: RDP, USER, Data0/1, WRP0~3（各带反码）
  USER: bit0 WDG_SW（0=上电硬件启动 IWDG）, bit1 nRST_STOP, bit2 nRST_STDBY
  解锁 OPTKEYR 0x45670123/0xCDEF89AB → 擦 OPT 区（OPTER+STRT）→ OPTPG 写 → 复位生效
  解除读保护会全片擦除（F103）
```

---

## 十一、看门狗与低功耗（[看门狗](/peripherals/watchdog)、[电源管理](/core/power)）

```
IWDG: KR=0xCCCC 启动（写 0x5555 解锁 PR/RLR）；喂狗 KR=0xAAAA；RLR 最大 0xFFF
  LSI≈40 kHz；超时 = (RLR+1)×(4×2^PR)/f_LSI
  PR：0=/4 0.4 s，1=/8 0.8 s，2=/16 1.6 s，3=/32 3.2 s，4=/64 6.4 s，5=/128 13 s，6=/256 ~26 s（均按 RLR=4095 @40 kHz）
WWDG: 窗口看门狗，喂狗必须落在 0x40 < CNT < T[6:0] 窗口内
Stop: 关 HSE/PLL、关外设时钟；SRAM 保留；唤醒后从 WFI 后继续（需 nRST_STOP=1）
Standby: 整个 1.8V 域掉电；唤醒=复位（除 RTC 备份域）；功耗 ~2 µA
Sleep: 只停内核时钟，外设照跑；WFI/WFE
SLEEPDEEP=1 才进 Stop/Standby；PWR_CR 配置：LPDS（Stop 深度）、PDDS（Standby）、CWUF 清唤醒标志
F4+: PWR_CR1/CSR，有 Over-drive；H7 D3 域可单独保持（Backup SRAM）
```

---

## 十二、CAN（[CAN/CAN-FD](/peripherals/can)）

```
F103 CAN 挂 APB1=36 MHz；BTR: SJW[25:24] TS2[22:20] TS1[19:16] BRP[9:0]
500 kbit/s @36 MHz：BRP=6（写 5），BS1=8 TQ（写 7），BS2=3 TQ（写 2），SJW=1（写 0）
   BTR = 5 | (7<<16) | (2<<20) = 0x00270005  → 36e6/(6×(1+8+3)) = 500000 ✔
  采样点 = (1+BS1)/(1+BS1+BS2) = 9/12 = 75%
模式: INRQ=1 初始化；NART/ABOM；TXFP/RFLM；FMP 过滤；接受过滤器 14/28 组（F103）
发送: TSR/TSR.TXOK 或用状态寄存器；接收: FIFO0/1 的 RF0R.FMP0
```

---

## 十三、RTC / 备份域（[RTC 与备份域](/peripherals/rtc)）

```
F103: RCC_BDCR 中 LSEON→LSERDY，RTCSEL=10，RTCEN=1
  解锁备份域：PWR->CR |= DBP（bit8）
  RTC->CRL |= CNF; 设置 PSC/CNT/ALR; RTC->CRL &= ~CNF
  PRL = f_LSE - 1 = 32768-1（1 Hz）；LSI 40 kHz 时 PRL = 40000-1（注意 LSI 偏差大）
  写后必须等待 RTC->CRL 的 RTOFF 置位再清 CNF
  BKP 寄存器：BKP->DR1~DR10，掉电保持
  F4/H7: RTC 是 APB1 上的普通外设（RTC_APB1），有日历寄存器 TR/DR/PRER，唤醒定时器
```

---

## 十四、电源与时钟快速排查

| 现象 | 先查 |
|------|------|
| 程序根本不跑 | BOOT0 是否拉低、NRST 是否被拉低、VDDA/VDD 电压、HSE 是否起振 |
| 跑得慢一倍 | 是否没配 PLL（HSI 8 MHz 默认）、等待周期不对 |
| 串口乱码 | BRR 用的 PCLK 是否正确（APB1/APB2）、F1 定时器时钟是否按 ×2 |
| ADC 值乱跳 | 采样时间太短、VREF+ 不稳、GPIO 配成数字输入、DMA 覆盖 |
| USB 不枚举 | 48 MHz 时钟（USBPRE）、D+ 1.5 kΩ 上拉、描述符长度 |
| HardFault | 栈溢出、空指针、未对齐访问、中断向量表未映射、除零（不靠硬件） |

---

## 十五、常用宏与头文件（速记）

| 用途 | CMSIS 写法 |
|------|-----------|
| 读改写寄存器位 | `RCC->APB2ENR \|= RCC_APB2ENR_IOPAEN;` |
| 原子置位/复位 | `GPIOA->BSRR = (1U << pin);` / `(1U << (pin+16));` |
| 读 SR 再读 DR 清标志 | `(void)USART1->SR; (void)USART1->DR;` |
| 关中断临界区 | `uint32_t p = __get_PRIMASK(); __disable_irq(); /*...*/ __set_PRIMASK(p);` |
| 内存屏障 | `__DSB(); __ISB();` |
| 等待标志 | `while (!(FLASH->SR & FLASH_SR_EOP)) { }` |
| 复位 | `NVIC_SystemReset();` |
| 位带别名（F1/F4） | `(*((volatile uint32_t *)((PERIPH_BASE + 0x2000000) + (addr*32) + (bit*4))))` |
| 内联汇编读 MSP/PSP | `__get_MSP() / __get_PSP()` |
| 指令缓存/分支预测 | F1 无；M7 有 I-Cache/D-Cache 需使能：`SCB_EnableICache(); SCB_EnableDCache();` |

---

> 想按章节细看点这里：[寄存器速查表](/appendix/registers) · [缩写与术语表](/appendix/glossary) · [示例工程](/practice/examples)
