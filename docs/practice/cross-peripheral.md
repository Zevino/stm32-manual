---
title: 多外设联动：同步采集、缓存与显示
outline: deep
---

# 多外设联动：同步采集、缓存与显示

## 学习目标

读完本章，你应该能够：

- 设计一条"**定时器触发 ADC → DMA 搬运 → 主循环处理 → 屏幕/串口输出**"的联动数据链路，并说出每一环由谁驱动、谁阻塞谁；
- 用 **TIM3 TRGO 触发 ADC1 + DMA 循环双缓冲**实现严格等间隔采样（而不是 `delay` 里采一次）；
- 把 [DMA 章](/core/dma) 的"UART DMA + IDLE"扩展成**可连续收包**的环形设计，并知道为什么"一帧处理完再重开 DMA"会丢帧；
- 让同一根 **I²C** 上的 OLED 与传感器、同一根 **SPI** 上的 Flash 与 TFT **分时复用**而不互相破坏；
- 用 **SPI + DMA** 给 TFT/LVGL 刷屏，并且算清"刷一屏要多少毫秒"；
- 在没有 RTOS 的情况下用**多速率时间片**组织"1 kHz 采样、10 Hz 控制、1 Hz 刷新、0.1 Hz 存盘"；
- 排查"采样间隔抖动""DMA 只搬一次""屏幕和传感器一起用就花屏""刷屏卡住串口"等联动问题。

> 前置：[DMA 深入](/core/dma)、[ADC 模数转换](/peripherals/adc)、[定时器全解](/peripherals/timer)、[I²C 总线](/peripherals/i2c)、[SPI 总线](/peripherals/spi)。
> 本章不重复单个外设的寄存器位，只讲**拼起来之后**的新问题。

---

## 一、为什么要"联动"：四个真实需求

| 需求 | 单外设做法（错） | 联动做法（对） |
|------|----------------|--------------|
| 音频/振动 **等间隔采样** | `while(1){ delay_ms(1); adc_read(); }` —— 间隔被主循环其它任务拉成 1.2~3 ms 不等，频谱上全是假峰 | **TIM3 更新事件触发 ADC**，转换时刻由硬件决定，抖动 ≤ 100 ns |
| 每 1 ms 采一点、主循环还要刷 OLED/收串口 | 主循环里 `delay` 等采样，刷屏时丢 20 个点 | **ADC → DMA 循环缓冲**，主循环只取"半满/全满"的数据块 |
| 传感器和屏共用 I²C | 想读传感器时直接发 START，正好赶上 OLED 的 DMA/中断传输 → 总线锁死 | **一次只允许一个事务**：OLED 与传感器由同一个调度器排队 |
| 采集波形要"边采边画" | 采满 1024 点再刷屏，屏幕 1 秒才动一次 | 双缓冲 + **SPI DMA 刷屏**，CPU 整块搬运送给 DMA，自己继续采 |

共同的关键词：**用硬件外设之间的触发链代替软件延时，用 DMA 缓冲解耦"生产速率"与"消费速率"**。

---

## 二、联动一：TIM 触发 ADC + DMA 循环（等间隔采样）

### 2.1 触发链怎么走

```mermaid
graph LR
    T["TIM3 计数器<br/>PSC=71, ARR=99 → 10 kHz 更新"] -->|"更新事件<br/>CR2.MMS=010 → TRGO"| A["ADC1<br/>CR2.EXTSEL=100 (TIM3_TRGO)<br/>CR2.EXTTRIG=1"]
    A -->|"每次转换完成<br/>DMA 请求"| D["DMA1_Channel1<br/>循环模式, 半字"]
    D -->|"半满 HT 中断"| B0["缓冲前半 [0..N/2)"]
    D -->|"全满 TC 中断"| B1["缓冲后半 [N/2..N)"]
    B0 --> M["主循环 / 中断下半部<br/>滤波、显示、存盘"]
    B1 --> M
```

与"软件触发 + `delay`"的本质区别：

| 项目 | 软件 `delay` | TIM TRGO 触发 |
|------|------------|--------------|
| 采样时刻由谁定 | CPU 循环周期（不确定） | 定时器硬件（确定） |
| 间隔误差来源 | 中断响应、循环分支 | 仅晶振误差 |
| CPU 要不要参与每次采样 | 要（轮询/等 EOC） | 不要（DMA 搬走） |
| 能否与 PWM 同步 | 不能 | 能（`MMS` 选 OC1REF 等） |

### 2.2 关键计算

```
TIM3 在 APB1 = 36 MHz，APB1 预分频 = 2 ≠ 1 → 定时器时钟 = 36 × 2 = 72 MHz
PSC = 72 − 1  → 计数频率 1 MHz（1 µs 一拍）
ARR = 100 − 1 → 更新频率 = 1 MHz / 100 = 10 kHz（采样率）

ADC 时钟：APB2 = 72 MHz，ADCPRE = /6 → 12 MHz（≤ 14 MHz 上限 ✔）
单次转换时间（12 位）= 采样时间 + 12.5 周期。取 71.5 周期 → 84 周期 / 12 MHz = 7 µs
每 100 µs 触发一次，转换只占 7 µs ✔（若采样率 > 1/(7 µs) ≈ 142 kHz 就需缩短采样时间）
```

::: warning 定时器时钟的 ×2 规则
APB1 预分频不为 1 时，挂在 APB1 上的 TIM2~TIM7 时钟是 APB1 的 **2 倍**。F103 配 72 MHz 时 APB1 = 36 MHz，所以 TIM3 输入是 **72 MHz**，不是 36 MHz。漏这条，采样率会差一倍（见 [定时器 · 调试排错](/peripherals/timer)）。
:::

### 2.3 寄存器版（F103）

```c
/* tim_adc_dma_reg.c —— TIM3 TRGO 触发 ADC1_IN0(PA0) 10 kHz，DMA 循环 512 点，半满/全满各占一半 */
#include "stm32f103xb.h"

#define N 512U
static volatile uint16_t adc_buf[N];
static volatile uint32_t half_ready, block_count;

void adc_dma_init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_IOPAEN | RCC_APB2ENR_ADC1EN;
    RCC->APB1ENR |= RCC_APB1ENR_TIM3EN;
    RCC->AHBENR  |= RCC_AHBENR_DMA1EN;

    /* PA0 = 模拟输入（CNF=00, MODE=00） */
    GPIOA->CRL &= ~0xFU;

    RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_ADCPRE) | RCC_CFGR_ADCPRE_DIV6;   /* ADCCLK = 12 MHz */

    /* ---------------- TIM3：10 kHz 更新事件 → TRGO ---------------- */
    TIM3->PSC  = 72U - 1U;
    TIM3->ARR  = 100U - 1U;
    TIM3->CNT  = 0;
    TIM3->CR2 |= TIM_CR2_MMS_1;            /* MMS = 010：更新事件作为 TRGO 输出 */
    /* 先不启动 TIM3，等 ADC 就绪再开 */

    /* ---------------- ADC1：外部触发 = TIM3_TRGO，单通道，DMA ----------------
     * EXTSEL[2:0] = 100 (TIM3_TRGO)；EXTSEL 在 CR2[19:17]
     * EXTTRIG = 1 (bit20)；DMA = 1 (bit8)；CONT 必须为 0（每次触发只转一次）
     */
    ADC1->CR1  = 0;                        /* 单通道、非扫描、独立模式 */
    ADC1->SQR1 = 0;                        /* L = 0 → 规则序列 1 个转换 */
    ADC1->SQR3 = 0;                        /* SQ1 = 通道 0（PA0） */
    ADC1->SMPR2 = (5UL << 0);              /* SMP0 = 101 → 71.5 周期 */

    ADC1->CR2 = ADC_CR2_ADON;              /* 先上电 */
    for (volatile uint32_t i = 0; i < 1000U; i++) { }

    ADC1->CR2 |= ADC_CR2_RSTCAL;           /* 先复位校准寄存器 */
    while (ADC1->CR2 & ADC_CR2_RSTCAL) { } /* 硬件自动清 */
    ADC1->CR2 |= ADC_CR2_CAL;              /* 开始校准 */
    while (ADC1->CR2 & ADC_CR2_CAL) { }    /* 硬件自动清，校准约 83 个 ADCCLK */

    ADC1->CR2 |= ADC_CR2_EXTSEL_2          /* EXTSEL = 100 → TIM3_TRGO */
              |  ADC_CR2_EXTTRIG           /* 允许外部触发规则组 */
              |  ADC_CR2_DMA;              /* 每次转换完成产生 DMA 请求 */

    /* ---------------- DMA1_Channel1：ADC1_DR → adc_buf，循环，半字 ---------------- */
    DMA1_Channel1->CPAR  = (uint32_t)&ADC1->DR;
    DMA1_Channel1->CMAR  = (uint32_t)adc_buf;
    DMA1_Channel1->CNDTR = N;
    DMA1_Channel1->CCR   = DMA_CCR_MINC          /* 内存地址递增 */
                         | DMA_CCR_PSIZE_0       /* PSIZE=01：外设 16 位（bit8） */
                         | DMA_CCR_MSIZE_0       /* MSIZE=01：内存 16 位（bit10） */
                         | DMA_CCR_CIRC          /* 循环：到 N 后自动回到 0 */
                         | DMA_CCR_HTIE          /* 半传输中断 */
                         | DMA_CCR_TCIE;         /* 传输完成中断 */

    NVIC_SetPriority(DMA1_Channel1_IRQn, 1);
    NVIC_EnableIRQ(DMA1_Channel1_IRQn);

    TIM3->CR1 |= TIM_CR1_CEN;              /* 启动定时器：每 100 µs 一个 TRGO，开始采样 */
}

/* DMA1 通道 1 中断：搬完一半或全部时触发。只做"置标志"，处理交给主循环 */
void DMA1_Channel1_IRQHandler(void)
{
    if (DMA1->ISR & DMA_ISR_HTIF1) {
        DMA1->IFCR = DMA_IFCR_CHTIF1;      /* 写 1 清半满标志 */
        half_ready = 1;
    }
    if (DMA1->ISR & DMA_ISR_TCIF1) {
        DMA1->IFCR = DMA_IFCR_CTCIF1;      /* 写 1 清全满标志 */
        block_count++;
    }
}

/* 主循环：前半块 [0..N/2) 就绪时消费它（half_ready 由中断置位） */
void loop(void)
{
    static uint32_t last_count;
    if (half_ready) {
        half_ready = 0;
        /* 此时另一块 [N/2..N) 正在被 DMA 写，读前半块是安全的 */
        process_block(&adc_buf[0], N / 2);
    }
    if (block_count != last_count) {       /* 后半块满：注意此时 DMA 已回卷到前半块 */
        last_count = block_count;
        process_block(&adc_buf[N / 2], N / 2);
    }
}
```

```c
/* HAL 版（CubeMX 生成）：关键在"三处配置 + 两个回调" */
/* 1. TIM3：Clock Source = Internal Clock，PSC=71，ARR=99；
 *    Trigger Output (TRGO) Parameters → Trigger Event Selection = Update Event
 * 2. ADC1：PA0 → ADC1_IN0；Clock Prescaler = PCLK2/6；Continuous Conv Mode = Disabled；
 *    External Trigger Conversion Source = Timer 3 Trigger Out event；
 *    DMA Continuous Requests = Enabled；每个通道的 Sampling Time = 71.5 Cycles
 * 3. DMA1_Channel1：Peripheral = ADC1，Memory = adc_buf，Circular，Half Word
 */
#include "main.h"

extern ADC_HandleTypeDef hadc1;
extern DMA_HandleTypeDef hdma_adc1;
extern TIM_HandleTypeDef htim3;

static volatile uint16_t adc_buf[N];

/* DMA 半满/全满回调 —— 与寄存器版的 HTIF/TCIF 一一对应 */
void HAL_ADC_ConvHalfCpltCallback(ADC_HandleTypeDef *hadc)
{
    if (hadc == &hadc1) half_ready = 1;
}
void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *hadc)
{
    if (hadc == &hadc1) block_count++;
}

int main(void)
{
    HAL_Init();
    SystemClock_Config();
    MX_GPIO_Init(); MX_DMA_Init(); MX_ADC1_Init(); MX_TIM3_Init();

    HAL_ADCEx_Calibration_Start(&hadc1);               /* 仅 F103 需要（F4/F7 无硬件校准，H7 用带两参数的版本） */
    HAL_ADC_Start_DMA(&hadc1, (uint32_t *)adc_buf, N); /* 内部把 DMA 开成循环并挂回调 */
    HAL_TIM_Base_Start(&htim3);                        /* 启动 TRGO：开始触发 */

    while (1) {
        if (half_ready) { half_ready = 0; process_block(&adc_buf[0], N / 2); }
        if (block_count != last_count) { last_count = block_count; process_block(&adc_buf[N / 2], N / 2); }
    }
}
```

### 2.4 三个必须知道的坑

| 坑 | 说明 | 对策 |
|----|------|------|
| **只搬一次就停** | 忘了 `DMA_CCR_CIRC`（DMA 默认 Normal 模式，搬完 N 次就停） | 置 `CIRC`；HAL 用 `HAL_ADC_Start_DMA` 且 CubeMX 勾 DMA Continuous Requests |
| **第一次触发时转换没起来** | ADC 上电需等 tSTAB（F103 还要 RSTCAL+CAL），HAL 是 `HAL_ADC_Start_DMA` 内部先使能（H7 还要等 LDO 稳定）；TRGO 已经先跑了 | 先启动 DMA/ADC，再 `TIM3->CR1 \|= CEN`；或丢弃前 2 个触发 |
| **触发后采样率只有目标的一半** | PA0 同时被规则组和注入组？不——通常是 `CONT=1` 时外部触发被忽略而按最快速度连续转，或 TIM 时钟没算 ×2 | 关 `CONT`；用示波器翻一个 GPIO（在 EOC 中断里置位）测实际采样率 |

::: tip 在"中断里翻转 GPIO"度量真实采样率
在 `DMA1_Channel1_IRQHandler` 里翻转 PB0，半满/全满交替，示波器上每半个缓冲的宽度就是 `N/2 × 采样周期`。若配置 10 kHz、N=512，半块应宽 25.6 ms。这是验证"触发链真的在跑"最快的办法。
:::

### 2.5 怎么验证采样间隔是等间隔的

- 最笨但有效：让 ADC 采一个 **1 kHz 方波**（PC13 输出的 PWM 经 RC 滤波或直接分压），对缓冲做 **FFT**（[CMSIS-DSP](/practice/dsp)）：若是等间隔，只有 1 kHz 及其奇次谐波；若被 `delay` 拉过，会出现 50/60 Hz 附近的杂散峰和底噪抬高。
- 用调试器观察 `DMA1_Channel1->CNDTR`：两次暂停之间它均匀递减，说明每次触发都真的搬了一个点。

---

## 三、联动二：UART DMA 接收"连续多帧"而不丢包

[DMA 章](/core/dma) 的写法是：IDLE 中断里读 `CNDTR` 算出长度，然后**关闭 DMA**、主循环处理完再重新开启。这种写法在"两帧之间隔 10 ms"时没问题，但节拍器、Modbus 网关这种**背靠背帧**会丢丝：

- 帧 1 到达 → IDLE → 关 DMA → 主循环还没处理完 → 帧 2 到达 → 此时 DMA 已关，**帧 2 的字节全丢了**。

更稳的联动设计：**DMA 永不关闭（循环模式）+ 环形缓冲 + 主循环只读"写入位置"**。

```mermaid
sequenceDiagram
    participant U as USART1 RX
    participant D as DMA1_CH5 (circular, 256B)
    participant I as IDLE 中断
    participant M as 主循环
    U->>D: 字节流持续写入环
    U->>I: 总线空闲 1 字符时间 → IDLE
    I->>I: 读 SR+DR 清 IDLE
    I->>M: rx_wr = 256 - CNDTR（写指针快照）<br/>把 (last_wr, rx_wr) 段标记为"一帧"
    M->>M: 从环中取出已确认的字节，拼帧/校验/处理
    Note over D: DMA 从未关闭，下一帧继续写
```

```c
/* uart_ring.c —— 循环 DMA + IDLE 打标记；主循环按"帧尾位置"消费 */
#define RB_SIZE 256U                    /* 必须是 2 的幂，方便取模 */

static volatile uint8_t  rb[RB_SIZE];
static volatile uint16_t rb_wr;         /* 当前 DMA 写指针位置（由 IDLE 快照更新） */
static volatile uint16_t rb_last;       /* 主循环上一次消费到的位置 */
static volatile uint16_t rb_save;       /* IDLE 中断里记录：本帧结束于该位置 */
static volatile uint8_t  rb_frames;     /* 待消费的帧数 */

void uart_dma_rx_start(USART_TypeDef *u, DMA_Channel_TypeDef *ch, IRQn_Type irq)
{
    ch->CCR  &= ~DMA_CCR_EN;
    ch->CPAR  = (uint32_t)&u->DR;
    ch->CMAR  = (uint32_t)rb;
    ch->CNDTR = RB_SIZE;
    ch->CCR   = DMA_CCR_MINC | DMA_CCR_CIRC | DMA_CCR_DIR;   /* PSIZE/MSIZE 留 00 = 8 位 */
    ch->CCR  |= DMA_CCR_EN;
    u->CR3   |= USART_CR3_DMAR | USART_CR3_EIE;   /* DMAR + 错误中断（可选） */
    u->CR1   |= USART_CR1_IDLEIE;
    NVIC_EnableIRQ(irq);
}

/* USART1_IRQHandler —— 只记录"帧结束的写指针" */
void USART1_IRQHandler(void)
{
    (void)USART1->SR;                     /* 先读 SR */
    if (USART1->SR & USART_SR_IDLE) {
        (void)USART1->DR;                 /* 再读 DR：清 IDLE 标志 */
        uint16_t wr = (uint16_t)(RB_SIZE - DMA1_Channel5->CNDTR);   /* 2 的幂可用掩码 */
        rb_save = wr;
        rb_wr   = wr;
        rb_frames++;
    }
}

/* 主循环消费：从 rb_last 到 rb_save 的一段就是一帧（可跨 255→0 回卷） */
int uart_get_frame(uint8_t *out, uint16_t cap)
{
    if (rb_frames == 0) return -1;

    uint16_t start = rb_last;
    uint16_t end   = rb_save;

    if (end == start) { rb_frames = 0; return 0; }    /* 长度 0 的帧 */

    uint16_t len = (uint16_t)((end - start) & (RB_SIZE - 1U));
    if (len > cap) len = cap;

    for (uint16_t i = 0; i < len; i++)
        out[i] = rb[(uint16_t)((start + i) & (RB_SIZE - 1U))];

    rb_last = end;
    rb_frames--;
    return (int)len;
}
```

| 要点 | 说明 |
|------|------|
| DMA 用 `CIRC` 循环 | 永远不关，就不会有"关 DMA 期间丢帧"的窗口 |
| `RB_SIZE` 取 2 的幂 | `& (RB_SIZE-1)` 取模；保证 `RB_SIZE` 不超过 `CNDTR` 最大值 65535 |
| `(end - start) & 掩码` | 处理 255→0 回卷后的长度（无符号减法自然溢出） |
| IDLE 只做快照 | 中断里不拷数据、不解析，一个中断只写几个变量 |
| 主循环处理慢于到达率？ | 环被覆盖前消费不完 → 需要 `rb_frames` 计数溢出检测或改大 `RB_SIZE`（用两倍最大帧长×2） |

::: warning HAL 的 `HAL_UARTEx_ReceiveToIdle_DMA` 也要注意"半传输中断"
CubeMX 生成后 HAL 会在 DMA 半传输时也调用一次 `HAL_UARTEx_RxEventCallback`（回调里的 `Size` 等于 `RX_BUF_SIZE/2`）。别把它当帧尾，否则每帧都会切两半——在 CubeMX 里把 DMA 的 "Half Transfer" 中断禁用，或在回调里判断 `Size == RX_BUF_SIZE` 才当作一次空闲帧。
:::

---

## 四、联动三：同一根 I²C 上的 OLED + 传感器

### 4.1 为什么会冲突

[完整项目实战](/practice/full-project) 里 SHT30（0x44）和 SSD1306（0x3C）共用 I²C1。两件事凑一起就会出事：

| 事件 | 后果 |
|------|------|
| 主循环正在 `i2c_write(0x3C, ...)` 刷 OLED，定时器中断里又去 `i2c_read(0x44)` | 数据线被第二次 START 打断 → 第一次传输 NACK/锁死 |
| 硬件 I²C 用事件标志轮询，A 传输在 `while(!(SR2 & BUSY))` 等，B 传输重新配置 CR2 | 状态机错乱（最典型的是 BERR + AF） |
| 中断里调用 HAL_I2C 的阻塞函数 | 死等，整个系统卡死 |

### 4.2 解法：**总线所有权 + 分时调度**

```c
/* i2c_bus.c —— 一把"锁" + 一个挂起队列（不依赖 RTOS，主循环协程风格） */
typedef struct {
    uint8_t  addr;        /* 7 位地址 */
    uint8_t  wr_len;
    uint8_t  rd_len;
    uint8_t  buf[16];     /* 事务内收发缓冲 */
    volatile uint8_t done;
} i2c_job_t;

static i2c_job_t *g_current;        /* 当前正在总线上的事务 */

/* 唯一允许发起传输的入口：主循环、任何中断只投递任务 */
int i2c_submit(i2c_job_t *job)
{
    if (g_current != 0) return -1;  /* 总线忙：调用者下次再试（或进队列） */
    g_current = job;
    return 0;
}

/* 主循环里调 i2c_poll()：用非阻塞状态机推进当前事务 —— 或者简单起见，
 * 在"确定没人打断"的主循环上下文跑完整个事务，然后释放 */
void i2c_poll(void)
{
    i2c_job_t *j = g_current;
    if (j == 0) return;

    if (i2c_transfer_blocking(j->addr, j->buf, j->wr_len, j->buf, j->rd_len) == 0) {
        j->done = 1;
        g_current = 0;              /* 释放总线：下一笔可以进来 */
    } else {
        i2c_bus_recover();          /* 失败：9 个时钟恢复总线，见 I2C 章 */
        g_current = 0;
        /* 重试计数由调用者管理，避免死循环 */
    }
}
```

更简单的做法（也是 [完整项目](/practice/full-project) 的做法）：**所有 I²C 访问都在主循环里，中断里绝不放 I²C**。调度表如下：

| 周期 | 任务 | 总线 | 耗时预算 |
|------|------|------|---------|
| 1000 ms | 读 SHT30（单次测量） | I²C（0x44） | 写命令 0.2 ms + 等 15 ms（可让出）+ 读 6 字节 0.5 ms |
| 200 ms | 刷 OLED 变化区域 | I²C（0x3C） | 写 1~4 页 × 128 B + 控制字节 ≈ 4~17 ms @400 kHz |
| 60 000 ms | 写 W25Q32 一条记录 | SPI（独立总线） | 0.7 ms（页编程）+ 偶发 40 ms 扇区擦除（提前预擦） |

::: tip 把"等待传感器测量"变成不阻塞
SHT30 发完测量命令后要等 15 ms 才有数据。正确的联动是：**发命令 → 记下"待读时间" → 调度器去干别的（刷屏、收串口）→ 时间到了回来读结果**。这就是一个协程状态机（`state = WAIT_RESULT`），而不是 `HAL_Delay(15)`。HAL_Delay 一睡，屏刷新和串口都停了。
:::

### 4.3 共享 SPI：Flash + TFT 用不同 CS

SPI 没有"目标地址"，靠各自的 **CS 片选**区分，所以同一根总线可以挂多个器件，但要守三条规矩：

| 规矩 | 原因 |
|------|------|
| **一次只拉低一个 CS** | 两个从机同时被选中会同时在 MISO 上驱动，数据全是乱码 |
| **切换 CS 前确认上一次传输的 BUSY 结束** | 尤其是 TFT 刷屏用 DMA 时：DMA 完 ≠ SPI 完，要等 `SPI_SR_TXE && !SPI_SR_BSY` |
| **每个器件有自己的模式/分频** | W25Q32 支持 Mode 0 到 80 MHz；ILI9341 TFT 通常 Mode 0、最高 40 MHz 但长线降速；切换器件时改 `CR1.BR`/`CPOL/CPHA`，改前先禁用 SPI（`SPE=0`） |

```c
/* spi_bus.c —— 总线互斥（F103 无 DMA 刷屏时也适用） */
static uint8_t spi_busy;

int spi_acquire(uint8_t br_div, uint8_t cpol, uint8_t cpha)
{
    if (spi_busy) return -1;
    spi_busy = 1;
    SPI1->CR1 &= ~SPI_CR1_SPE;                  /* 改配置前先关 */
    SPI1->CR1 = (SPI1->CR1 & ~(SPI_CR1_BR | SPI_CR1_CPOL | SPI_CR1_CPHA))
              | (uint16_t)(br_div << 3) | (uint16_t)((cpol << 1) | cpha)
              | SPI_CR1_MSTR | SPI_CR1_SSM | SPI_CR1_SSI;
    SPI1->CR1 |= SPI_CR1_SPE;
    return 0;
}

void spi_release(void)
{
    while (!(SPI1->SR & SPI_SR_TXE)) { }        /* 最后一字节离开发送缓冲 */
    while (SPI1->SR & SPI_SR_BSY)   { }         /* 最后一个位已经移完 */
    spi_busy = 0;
}
```

---

## 五、联动四：SPI + DMA 刷 TFT（LVGL 风格）

### 5.1 先算时间：到底刷不刷得动

以 240×320 RGB565 的 ILI9341（ST7789 同理）为例：

| 项 | 数值 |
|----|------|
| 一屏像素 | 240 × 320 = 76 800 像素 × 2 字节 = **153 600 字节（150 KB）** |
| F103C8 RAM | 20 KB → **放不下整屏帧缓冲**，只能按行/按块（如 10 行 = 4800 字节）刷 |
| SPI1 @ 18 MHz（F103 上限，实际取 /4 = 18 MHz） | 153 600 × 8 / 18e6 ≈ **68 ms/全屏**（≈ 15 fps 理论上限，算上命令/窗口设置约 10~12 fps） |
| SPI1 @ 36 MHz（F407 APB2=84 MHz / 2） | ≈ 34 ms/全屏 |
| F429/F7 带 LTDC + SDRAM | 硬件刷屏，不占 SPI |

所以：**F103 + SPI TFT 只适合"整屏 2~5 fps、局部区域几十 fps"的界面**，适合做仪表盘/菜单而不适合做动画。这也正是 [选型](/compare/selection) 里"要做 GUI 上 F4/F7"的原因。

### 5.2 用 DMA 刷一个矩形窗口（不发一个字节就等）

```c
/* tft_dma.c —— SPI1_TX 用 DMA1_Channel3；CMD/DATA 用 DC 引脚（PB0）区分 */
#define TFT_CS_LOW()   (GPIOA->BRR  = (1U << 4))
#define TFT_CS_HIGH()  (GPIOA->BSRR = (1U << 4))
#define TFT_DC_CMD()   (GPIOB->BRR  = (1U << 0))
#define TFT_DC_DATA()  (GPIOB->BSRR = (1U << 0))

static volatile uint8_t tft_dma_busy;

static void spi1_tx_dma(const uint8_t *buf, uint16_t len)
{
    DMA1_Channel3->CCR   &= ~DMA_CCR_EN;
    DMA1_Channel3->CPAR   = (uint32_t)&SPI1->DR;
    DMA1_Channel3->CMAR   = (uint32_t)buf;
    DMA1_Channel3->CNDTR  = len;
    DMA1_Channel3->CCR    = DMA_CCR_DIR | DMA_CCR_MINC;  /* PSIZE/MSIZE 留 00 = 8 位 */
    SPI1->CR2 |= SPI_CR2_TXDMAEN;        /* SPI 发送请求使能 DMA */
    tft_dma_busy = 1;
    DMA1_Channel3->CCR |= DMA_CCR_EN;
}

/* DMA 传输完成中断：把"缓冲区还能不能动"的标志清掉 */
void DMA1_Channel3_IRQHandler(void)
{
    if (DMA1->ISR & DMA_ISR_TCIF3) {
        DMA1->IFCR = DMA_IFCR_CTCIF3;     /* 写 1 清 TCIF3 */
        tft_dma_busy = 0;
    }
}

/* 写一个命令（短、单字节，直接轮询即可，不进 DMA） */
static void tft_cmd(uint8_t c)
{
    while (tft_dma_busy) { }
    TFT_CS_LOW(); TFT_DC_CMD();
    while (!(SPI1->SR & SPI_SR_TXE)) { }
    *(volatile uint8_t *)&SPI1->DR = c;
    while (!(SPI1->SR & SPI_SR_TXE)) { }
    while (SPI1->SR & SPI_SR_BSY)   { }
    TFT_CS_HIGH();
}

/* 刷一个 w×h 的矩形（窗口由调用者先用 0x2A/0x2B 设好），像素数据走 DMA */
void tft_flush_rect(const uint8_t *pixels, uint32_t bytes)
{
    /* 65535 是 DMA CNDTR 上限，大块要切；这里 240×10×2 = 4800 不用切 */
    TFT_CS_LOW(); TFT_DC_DATA();
    spi1_tx_dma(pixels, (uint16_t)bytes);

    /* 等 DMA 搬完 + SPI 移位完，才能拉高 CS 并复用总线 */
    while (tft_dma_busy) { }
    while (!(SPI1->SR & SPI_SR_TXE)) { }
    while (SPI1->SR & SPI_SR_BSY) { }
    SPI1->CR2 &= ~SPI_CR2_TXDMAEN;
    TFT_CS_HIGH();
}
```

### 5.3 接到 LVGL 的 `flush_cb`

LVGL 本身不关心你怎么发像素，它只要一个回调：**"把这块区域画出来，画完调用 `lv_disp_flush_ready()`"**。把上面的 `tft_flush_rect` 塞进去即可（LVGL 8.x）：

```c
/* lvgl 8.x 的显示驱动：单缓冲 240×10 的局部刷新 */
#define TFT_HOR_RES 240
#define TFT_VER_RES 320
#define DRAW_BUF_LINES 10

static uint8_t draw_buf[TFT_HOR_RES * DRAW_BUF_LINES * 2];   /* 4800 字节 */

static void disp_flush(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *color_p)
{
    uint16_t w = (uint16_t)(area->x2 - area->x1 + 1);
    uint16_t h = (uint16_t)(area->y2 - area->y1 + 1);

    tft_set_window(area->x1, area->y1, area->x2, area->y2);         /* 0x2A/0x2B/0x2C */
    tft_flush_rect((const uint8_t *)color_p, (uint32_t)w * h * 2U); /* 会等 DMA 完成 */

    lv_disp_flush_ready(drv);       /* ★ 必须调用，否则 LVGL 认为屏一直没画完 */
}

void lvgl_port_init(void)
{
    lv_init();

    static lv_disp_draw_buf_t draw_buf_dsc;
    lv_disp_draw_buf_init(&draw_buf_dsc, draw_buf, NULL, TFT_HOR_RES * DRAW_BUF_LINES);

    static lv_disp_drv_t disp_drv;
    lv_disp_drv_init(&disp_drv);
    disp_drv.hor_res = TFT_HOR_RES;
    disp_drv.ver_res = TFT_VER_RES;
    disp_drv.flush_cb = disp_flush;
    disp_drv.draw_buf = &draw_buf_dsc;
    lv_disp_drv_register(&disp_drv);

    /* tick：SysTick 1 ms 中断里调 lv_tick_inc(1)，或者给 disp_drv 提供 custom tick */
}
```

::: warning LVGL 的两个"卡死"来源
1. **在 `flush_cb` 里调用了会阻塞的 DMA 等待**（上面是 `while (tft_dma_busy)`）：这本身没问题，但意味着"刷屏期间主循环停摆"。想真异步，就在 DMA 完成中断里调 `lv_disp_flush_ready()` —— 但那样 `flush_cb` 必须立刻返回，缓冲区在用完前不能改，**需要双缓冲**（`lv_disp_draw_buf_init(&d, buf1, buf2, size)`）。
2. **`lv_timer_handler()` 的周期**：它每 5~30 ms 调一次；F103 刷全屏要 68 ms，所以 LVGL 的 `LV_DISP_DEF_REFR_PERIOD` 设 30 ms 左右即可，不需要太小。
:::

---

## 六、没有 RTOS 时的多速率调度

把上面几种需求放在一个 `main` 里，需要一张**时间片表**，否则就是"哪里想起来了就执行"的烂摊子。

```c
/* scheduler.c —— 单主循环 + 软定时片（无 RTOS）*/
#include "stm32f1xx.h"

extern volatile uint32_t g_ms;              /* SysTick 中断每 1 ms +1 */

typedef struct {
    uint32_t period_ms;                     /* 周期 */
    uint32_t next_ms;                       /* 下次执行时刻 */
    void (*task)(void);                     /* 任务体会在"可以阻塞"的上下文里执行 */
} soft_timer_t;

static void task_control(void);      /* 1 kHz：PD 控制 / 均值滤波 */
static void task_sensor(void);       /* 100 Hz：读 ADC 处理后的数据、状态机 */
static void task_display(void);      /* 10 Hz：LVGL tick / 刷屏 */
static void task_uart(void);         /* 每圈：取一帧命令 */
static void task_store(void);        /* 0.1 Hz：写 Flash */

static soft_timer_t timers[] = {
    {   1, 0, task_control },           /* 1 ms */
    {  10, 0, task_sensor  },           /* 10 ms */
    { 100, 0, task_display },           /* 100 ms */
    { 1000, 0, task_store  },           /* 1 s */
};

int main(void)
{
    clock_init_72m();
    systick_init_1ms();
    adc_dma_init();                     /* 上面的 TIM3_TRGO + DMA 循环 */
    i2c_bus_init();
    uart_dma_rx_start(USART1, DMA1_Channel5, USART1_IRQn);

    uint32_t now = g_ms;
    for (uint32_t i = 0; i < sizeof(timers)/sizeof(timers[0]); i++) timers[i].next_ms = now;

    for (;;) {
        now = g_ms;
        for (uint32_t i = 0; i < sizeof(timers)/sizeof(timers[0]); i++) {
            /* 无符号减法处理 32 位回卷：只要任务没有晚一个周期以上就正确 */
            if ((int32_t)(now - timers[i].next_ms) >= 0) {
                timers[i].next_ms += timers[i].period_ms;
                timers[i].task();
            }
        }
        task_uart();                    /* 非周期：每圈看一眼有没有串口帧 */
        __WFI();                        /* 没事就睡到下一个 SysTick/中断（可选） */
    }
}
```

| 设计点 | 原因 |
|--------|------|
| 比较用 `(int32_t)(now - next) >= 0` | 32 位 ms 计数约 49.7 天回卷，直接 `now >= next` 会卡死；差值法安全到回卷点两侧 |
| 任务里**不许死等**（除已知耗时的刷屏等） | 一个任务 `HAL_Delay(15)` 会把 1 ms 任务拖到 16 ms |
| 中断只做"搬数据 + 置标志" | DMA 半满/全满、UART IDLE、EXTI 都是如此；任务体在主循环上下文运行 |
| 若某任务偶尔超时 | `next_ms += period` 不追帧：错过的周期不补跑（追帧会雪崩） |
| 1 kHz 的 `task_control` 来不及怎么办 | 用 10 kHz 的 DMA 块？——块是 51.2 ms（N=512 时），控制环要 1 ms 就把 N 改小（如 N=32 → 3.2 ms），或控制只在半满时跑（降低控制率）。**采样率 ≠ 控制率**：采样可以 10 kHz，控制 1 kHz 用每 10 个点均值一次即可 |

::: tip 什么时候该上 FreeRTOS
当"任务数量 > 6、有优先级抢占需求（如 USB 不能等刷屏）、有阻塞式驱动、需要队列/信号量解耦"时，上 [FreeRTOS](/practice/freertos)。上面这张软调度表在 3~5 个周期任务的项目里比 RTOS 更容易调试、零内存开销，而且不会出现"优先级反转""栈溢出"这类 RTOS 特有 bug。
:::

---

## 七、系列差异：F103 → F407 → H743

| 联动能力 | F103 | F407 | H743 |
|---------|------|------|------|
| 定时器触发 ADC | ✅ `EXTSEL=100` TIM3_TRGO | ✅ EXTSEL 源更多（TIM2/3/4/5/8 的 TRGO/CC） | ✅ 7 位 EXTSEL + 常规/注入/差分 |
| ADC 与 DMA | 单 ADC 共享 1 个 DMA 请求（ADC1/ADC2 二选一） | ADC1/2/3 各有 DMA（DMA2 流） | 3 个 16 位 ADC，各带 DMA（DMAMUX 任意路由），16 位/过采样 |
| DMA 触发源路由 | 固定通道映射（查表） | 流 + CHSEL 选择（4~8 流/控制器 ×2） | **DMAMUX**：任意外设可路由到任意通道，另有请求发生器 |
| 定时器触发 SPI/UART 等 | ❌ 不支持 | ❌ | ✅ TIM → DMAMUX 请求发生器，可"定时自动发串口帧" |
| Cache 一致性 | 无 Cache | F7/H7 才有 | ⚠️ 必须 Clean/Invalidate DMA 缓冲（见 [Cache/MPU](/core/cache-mpu)） |
| 多 ADC 同步采样 | ❌ | ✅ 双/三重规则同步（`ADC1+ADC2` 同一触发） | ✅ |
| 刷屏 | SPI 2~5 fps | LTDC + SDRAM 或 SPI 20~30 fps | LTDC + D2 SRAM/LTDC 层 |

::: tip F407 上 ADC+DMA 的一个变化
F4 的 `ADC_CommonInit` 里可以设 `MultiMode`（`ADC_MODE_TRIPLE_REG_SIMULT` 等），**双/三重同步采样**时 ADC1 作主、ADC2/3 从，只触发主 ADC 即可。这是电机 FOC 里同时采三相电流的标准做法（见 [电机控制](/practice/motor-control)）。F103 没有多 ADC 同步模式。
:::

---

## 八、调试与排错

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| 采样间隔忽长忽短 | 根本没配外部触发，ADC 是 `CONT=1` 最快连续转，或者触发后被高优先级中断压住 | 读 `ADC1->CR2`：CONT 必须为 0、EXTTRIG=1；示波器翻 GPIO 测实际间隔 |
| 采样率只有目标一半 | TIM 时钟漏算 ×2；或 `PSC` 写成了 `72` 不是 `71` | 核对 `PSC`/`ARR`；用 GPIO 翻测 10 kHz 应每 100 µs 翻一次 |
| DMA 只搬一次 | `CCR.CIRC` 没置；HAL 设了 `DMA_ContinuousRequests = DISABLE` | 读 `CCR` 的 bit5；CubeMX 重新勾 DMA Continuous Requests |
| 一半数据是旧的/全 0 | 主循环在 DMA 写前半块时去读了前半块 | 只在 HT 中断里处理前半、TC 里处理后**半**（此时 DMA 已回卷到 0） |
| 串口背靠背帧丢帧 | 用了"IDLE 里关 DMA、处理完再开"的写法 | 改本章的循环 DMA + 写指针快照 |
| 串口每帧被切成两半 | HAL `RxEventCallback` 把半传输也当事件 | 判断 `Size == RX_BUF_SIZE` 或禁用 DMA HT 中断 |
| 共用 I²C 后偶发 NACK/BUSY | 事务被中断里的另一笔访问打断 / 两个任务同时访问 | 加总线所有权；所有 I²C 放主循环；失败走 9 时钟恢复 |
| 共用 SPI 后花屏 | 前一器件传输没结束就切 CS；或两个 CS 同时低 | 切 CS 前等 `TXE && !BSY`；软件互斥 + 每次只拉低一个 CS |
| 刷屏卡住整个系统 | 在 LVGL `flush_cb` 里死等 DMA；或每像素轮询 | DMA 刷块 + 双缓冲，在 DMA TC 中断里 `lv_disp_flush_ready()` |
| 屏幕颜色不对/错位 | 窗口坐标没设或设置顺序错、RGB565 大小端、显存 `uint16_t` 与字节序 | 先只刷 16×16 纯红色块验证；MADCTL 方向位与窗口对应 |
| 任务表时间越走越偏 | 32 位回卷比较写成了 `now >= next`，或任务里 `HAL_Delay` | 用差值法；任务体不死等 |
| H7 上 DMA 收到旧数据 | D-Cache 没 Clean/Invalidate | 发送前 `SCB_CleanDCache_by_Addr`，接收前 `SCB_InvalidateDCache_by_Addr`，或缓冲放 Non-cacheable 区 |

---

## 思考题

1. 为什么"等间隔采样"要用 TIM 的 TRGO 触发 ADC，而不是在 `TIM3_IRQHandler` 里手动 `ADC1->CR2 |= SWSTART`？
2. F103 的 TIM3 挂在 APB1（36 MHz），为什么它的计数时钟是 72 MHz？PSC=71、ARR=99 时采样率是多少？
3. ADC 配置里 `CONT` 位在"外部触发规则组 + DMA"场景下必须为 0，为什么？
4. 循环 DMA 半满/全满双缓冲里，HT 中断到来时主循环读的是哪一块？TC 中断到来时 DMA 正在写哪一块？
5. 为什么循环 DMA + IDLE 快照的串口接收不会丢背靠背帧？它在什么情况下（缓冲区多大才够）仍会丢？
6. 同一根 I²C 上 OLED 和传感器为什么不能"谁想用就用"？给出两种以上的解决方案，并说出各自代价。
7. F103C8 上 LVGL 刷 240×320 全屏理论最短多少毫秒？为什么实际还更长？
8. 定时器每 1 ms 的任务和 10 kHz 采样有什么关系？采样 10 kHz 就必须每 0.1 ms 跑一次控制吗？

<details>
<summary>参考答案（点击展开）</summary>

1. 在中断里写 `SWSTART` 的触发时刻取决于 **中断响应延迟**：进中断可能被高优先级中断或长临界区推迟几微秒到几十微秒（在 72 MHz 下 1 µs = 72 个周期，中断延迟十几到几十周期很常见），采样间隔随之抖动。TIM TRGO 是**芯片内部的硬件连线**：定时器计数器溢出直接送出触发脉冲，不经过 CPU/中断控制器，采样时刻误差只有时钟源误差量级，而且 CPU 忙不忙都不影响。
2. 因为 APB1 预分频 = 2（≠1），STM32 的定时器时钟 = APB1 × 2 = 72 MHz（F1 的规则）。1 MHz 计数，ARR=99 → 100 个计数一个更新 → 10 kHz 采样率（每 100 µs 一次）。
3. CONT=1 表示"转换完自动开始下一次转换"，此时外部触发对**规则组**不起作用或只在首次生效（不同系列细节略有差异，F1 是连续模式与外部触发不能同时用于规则组）；那样采样率取决于 ADC 自身转换时间而不是定时器，TIM 触发形同虚设，且 DMA 会在你不知情时跑飞。必须 CONT=0，由每次 TRGO 触发一次单次转换。
4. HT 中断在 DMA 把前半块 `[0..N/2)` 写满时触发，**此时 DMA 正在写后半块 `[N/2..N)`**，所以主循环安全地读前半块。TC 中断在写完 `[N/2..N)` 后触发，DMA 已经回卷并**继续写前半块的起始处**，所以此时主循环安全地读后半块。关键是"处理那一半，而不是 DMA 正在写的那一半"。
5. DMA 始终处于循环模式、从不关闭，因此无论 CPU 是否在处理上一帧，下一个字节都能被 DMA 立刻写进环里；IDLE 中断只把"帧尾在环中的位置"记下来，主循环从 `rb_last` 消费到 `rb_save`，处理慢一点只是消费得晚，只要环没被覆盖就不丢。仍会丢的条件：**在 CPU 没消费完之前，DMA 写入的新字节追上了 `rb_last`**（`rb_wr` 回卷越过未消费区），即环容量不够或 CPU 处理时间 > 缓冲能撑的时间。所以 `RB_SIZE` 要 ≥ 2 × 最大帧长，并给处理留余量。
6. 因为 I²C 是一条**有状态、无地址 arbitration 的半双工共享总线**：一次事务从 START 到 STOP 必须完整、不被打断；两方交叉访问会让一方的地址/数据字节被另一方当作自己的继续传输（或产生重复 START），导致状态机错乱、NACK/BUSY 卡死甚至总线锁死。方案：① 单一线程/主循环内串行化所有访问（最简单，代价是某次长传输会延后另一设备）；② 用互斥锁/队列 + 非阻塞状态机（代价是代码量大，要处理失败恢复）；③ 把器件拆到不同总线（I²C1/I²C2 或改 SPI），代价是引脚和成本。
7. 153 600 字节 × 8 bit / 18 MHz SPI = **≈ 68 ms** 纯传输时间。实际更长因为：每次区域刷新前要发命令（0x2A/0x2B/0x2C）且每次 CS 拉高拉低有间隔；LVGL 渲染本身要 CPU 时间（F103 72 MHz 无 FPU，画几十个控件可能几十 ms）；DMA 半块/块边界与 CS 切换等待；以及 SPI 实际时钟可能取不到正好 18 MHz（APB2/2 = 36 MHz 超了上限，/4 = 18 MHz）。加起来实测常在 100~150 ms/全屏（7~10 fps）。
8. 采样 10 kHz 只是由 TIM+ADC+DMA 硬件完成，**不占 CPU**；控制算法可以每 1 ms 跑一次（1 kHz），取这 1 ms 内 DMA 采到的 10 个点做均值后再控制——"采样电流/电压"用高采样率换低噪声，"控制频率"按被控对象带宽（电机转速/电流环通常 10~20 kHz，温度环 1~10 Hz）来定。控制环根本没必要和采样率一致；反过来说，若控制需要 10 kHz，就把软件调度改成 DMA 半满中断直接触发控制计算（N 取 32 左右）。

</details>
