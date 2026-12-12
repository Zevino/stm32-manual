---
title: 完整项目实战：温湿度记录仪
outline: deep
---

# 完整项目实战：温湿度记录仪

## 学习目标

读完本章，你应该能够：

- 把全书分散的知识（GPIO / I²C / SPI / ADC / 定时器 / 串口 / DMA / Flash / 低功耗 / 看门狗）**组织成一个能交付的项目**；
- 从需求出发做**选型、硬件设计、软件分层**；
- 写出一条完整的**数据链路**：采样 → 滤波 → 缓存 → 显示 → 通信 → 存储 → 低功耗；
- 设计并实现一个**可用的串口命令协议**（带 CRC 与状态机）；
- 处理**掉电保存**与**重启恢复**（参数区 + 双槽）；
- 用**功耗与可靠性清单**做验收；
- 掌握"先能跑、再稳定、后省电"的工程推进节奏。

> 这是本手册唯一一个**端到端**章节：前面所有章节的代码在这里被组合、被裁剪、被约束。
> 涉及到的细节请回对应章节查阅，本章只讲"怎么把它们拼起来并让它可靠"。

---

## 一、需求分析：把"想要"变成"可验收"

需求不清是嵌入式项目失败的第二大原因（第一大是硬件）。先把模糊描述变成可测指标。

### 1.1 需求原文（甲方/老师/自己）

> 「做一个电池供电的温湿度记录仪，放仓库里。屏幕能看当前温湿度，数据要存下来，电脑上能导出。电池能用半年左右。」

### 1.2 拆解为可验收指标

| 原始说法 | 可验收指标 | 验证方式 |
|---------|-----------|---------|
| 温湿度 | 温度 −20~60 °C ±0.5 °C；湿度 0~100 %RH ±3 %RH | 与校准过的温湿度计对比 |
| 屏幕能看 | 0.96" OLED，显示温度/湿度/电量/时间，1 s 刷新 | 目视 |
| 数据存下来 | 每 60 s 记录一条，保存 ≥ 30 天（43200 条） | 连续跑 24 h 抽检条数与序号连续性 |
| 电脑导出 | 串口命令导出，文本 CSV 格式 | 用任意串口工具接收并解析 |
| 电池用半年 | 18650（2000 mAh）/ CR123A，平均电流 ≤ 450 µA | 电流表长测 24 h 算平均 |
| （隐含）掉电不丢数据 | 记录过程中断电，最多丢 1 条 | 录制中断电测试 ×20 次 |
| （隐含）不会死机 | 连续运行 7×24 h 无复位 | 记录启动次数与看门狗复位计数 |
| （隐含）可升级 | 现场可通过串口升级固件 | 见 [Bootloader](/practice/bootloader) |

::: warning 90% 的项目"难"在需求没写清
"电池能用半年"不算需求。**"平均电流 ≤ 450 µA"** 才是能设计、能验收的需求。把它写下来，后面每个技术决定都可以拿它检验：这个功能值多少 µA？
:::

---

## 二、选型：为什么是 F103C8T6 + SHT30 + SSD1306

| 部件 | 选择 | 理由 | 备选 |
|------|------|------|------|
| MCU | **STM32F103C8T6** | 低价、资料多、20 KB RAM 足够、有 I²C + SPI + RTC | G030（更省电）、L051 |
| 温湿度传感器 | **SHT30**（I²C） | ±0.2 °C / ±2 %RH 出厂校准、单次测量 ~15 ms、休眠 0.2 µA | SHT21、AHT20（更便宜）、HTS221 |
| 显示屏 | **SSD1306 0.96" OLED**（I²C 或 SPI） | 无需背光、对比度高、功耗低、驱动简单 | ST7735（彩色，但耗电高） |
| 存储 | **内部 Flash 页** | 数据量 43200 条 × 6 字节 ≈ 253 KB，需外部存储或高压缩 | **W25Q32 SPI Flash**（4 MB，首选） |
| 时钟 | **LSE 32.768 kHz + 纽扣电池** | 记录时间戳用 | LSI（不准） |
| 电源 | **3.7 V 锂电 + LDO/DC-DC** | 见 [低功耗](/practice/low-power) | 干电池 |

### 2.1 一个真实的资源核算（做设计时必做）

```
Flash 需求（F103C8 只有 64 KB）：
  程序（HAL + 驱动 + 业务）      ≈ 25~30 KB
  Bootloader 预留               8 KB
  → 可用于数据的内部 Flash ≈ 26 KB → 约 4400 条，只够 3 天 ❌

所以这个项目必须外挂 SPI Flash（W25Q32 = 4 MB）→ 可存 70 万条 ✔

RAM 需求（20 KB）：
  栈（主）                      1.5 KB
  堆                            0（不用 malloc）
  OLED 显存                     1 KB（1024 字节）
  传感器/协议缓冲                1 KB
  数据缓存（待写入）             4 KB（4 条 1 KB 扇区缓冲）
  → 合计约 8 KB，余量够 ✔
```

::: danger 先算再选，不要"先画板再说"
上面这个核算 10 分钟就能做完，但它直接决定了：**要不要外挂 Flash**、**要不要上 FreeRTOS**、**要不要换更大 RAM 的芯片**。跳过这一步往往是"板子回来发现内存不够"的根源。
:::

---

## 三、系统架构：一张图看清数据流

```mermaid
graph TB
    subgraph 采集
        A[SHT30 温湿度<br/>I²C1 · PB6/PB7]
        B[电池电压<br/>ADC1 · PA1 分压]
    end
    subgraph 处理
        C[采样任务<br/>1 s / 60 s]
        D[滤波与校准<br/>滑动平均]
        E[协议解析<br/>串口命令]
    end
    subgraph 输出
        F[OLED SSD1306<br/>I²C1 同总线 · 0x3C]
        G[USART1 日志/命令<br/>PA9/PA10 · DMA]
        H[W25Q32 记录<br/>SPI1 · PA4~PA7]
    end
    subgraph 支撑
        I[RTC + LSE<br/>时间戳]
        J[Flash 参数区<br/>双槽 + CRC]
        K[IWDG<br/>多条件喂狗]
        L[低功耗<br/>采集间 Stop]
    end
    A --> D
    B --> D
    C --> A
    C --> B
    D --> F
    D --> H
    D --> G
    E --> G
    E --> H
    I --> H
    J --> C
    L --> C
    C --> K
```

### 3.1 外设分配表（单一所有权，见 [代码组织](/guide/code-organization)）

| 资源 | 拥有模块 | 说明 |
|------|---------|------|
| I²C1（PB6/PB7） | `bus_i2c.c` | SHT30 + OLED 共用，需处理地址冲突与总线锁 |
| SPI1（PA4~PA7） | `bus_spi.c` | 只给 W25Q32 用，CS 由本模块管 |
| USART1（PA9/PA10） | `link_uart.c` | DMA 发送 + 中断接收环形缓冲 |
| ADC1 / PA1 | `battery.c` | 分压测电池，见 [ADC](/peripherals/adc) |
| TIM2 | `tick.c` | 1 ms 主节拍（不用 SysTick，留给 RTOS 或 HAL） |
| RTC + LSE | `rtc_clock.c` | 时间戳，见 [RTC](/peripherals/rtc) |
| Flash 最后一页 | `param.c` | 配置/偏移量，双槽 + CRC |
| IWDG | `health.c` | 多条件喂狗 |

::: tip 为什么不每个模块各自初始化时钟/引脚
如果 SHT30 模块和 OLED 模块都调用 `i2c_init()`，后初始化的会覆盖前者（时钟、GPIO 模式、时序参数），而且 CubeMX 里两个外设共用一个 I²C 是常态。**按"外设"而不是"器件"划分模块**，同类器件共享一条总线模块。
:::

### 3.2 目录结构

```
project/
├── Core/
│   ├── Inc/  board.h  app_config.h
│   └── Src/  main.c  stm32f1xx_it.c
├── App/
│   ├── app.h             统一调度入口
│   ├── sensor_task.c     采样与滤波
│   ├── record_task.c     记录与批量写
│   ├── display_task.c    刷新 OLED
│   ├── link_task.c       串口命令协议
│   └── health.c          看门狗 + 自检
├── Drivers/              总线与外设驱动（唯一碰寄存器的地方）
│   ├── bus_i2c.c/.h      I²C + 总线恢复
│   ├── sht30.c/.h
│   ├── ssd1306.c/.h      + font6x8
│   ├── bus_spi.c/.h
│   ├── w25q32.c/.h
│   ├── battery.c/.h
│   ├── link_uart.c/.h
│   ├── tick.c/.h
│   ├── rtc_clock.c/.h
│   └── param.c/.h
└── Middleware/
    ├── ringbuf.c/.h
    ├── crc.c/.h
    ├── filter.c/.h       滑动平均 / 中值
    └── protocol.c/.h     纯协议（可在 PC 上测试）
```

---

## 四、硬件设计要点（只列这个项目特有的）

通用最小系统设计见 [最小系统硬件设计](/guide/hardware-minimum)，这里只补本项目的坑。

### 4.1 I²C 总线：两个器件共享

```
VDD ──[4.7k]──┐
              ├── SCL (PB6) ── SHT30 SCL、OLED SCL
VDD ──[4.7k]──┘
              ├── SDA (PB7) ── SHT30 SDA、OLED SDA

SHT30:  地址 0x44（ADDR 接 GND）或 0x45
OLED:   地址 0x3C（部分模块 0x3D）
```

| 要点 | 说明 |
|------|------|
| **上拉电阻** | 4.7 kΩ × 2，且要放在总线上、两端都有；OLED 模块常自带 10 kΩ，**不要叠加成更小**（总电流大、上升沿过冲） |
| **地址检查** | 上电扫描一次 I²C 地址（0x44/0x3C），打印到串口 —— 这是最便宜的"硬件自检" |
| **总线死锁恢复** | SHT30 在传输中被 MCU 复位，可能一直拉住 SDA → 总线死。必须有 [I²C 总线恢复](/peripherals/i2c)：9 个 SCL 时钟 + STOP |
| **长走线** | 若 OLED 单独排线，长线会因电容导致上升沿慢 → 降速到 100 kHz 或用 SPI 版屏 |

::: warning OLED 刷新时 SDA 被拉低会拖慢 SHT30 读数
两个器件在同一总线时，OLED 刷新（几十 ms）期间总线被占用，SHT30 需要排队。若 SHT30 采样期间恰好 OLED 在刷，读数会晚几 ms —— 对温湿度无影响，但**采样周期设计要按总线总占用时间算**，别设计成"每 10 ms 读一次传感器 + 刷屏"，那样完全跑不起来。
:::

### 4.2 SPI Flash 与电池电压的分压

```
W25Q32： 1 CS=PA4  2 DO=PA6  3 WP=3.3V(或GPIO)  4 GND
         5 DI=PA7  6 CLK=PA5 7 HOLD=3.3V         8 VCC+100nF
         → WP/HOLD 必须拉高，否则芯片处于保护/保持状态，读写全失败！

电池电压：  Vbat ──[100k]──┬── PA1 (ADC1_IN1)
                           │
                        [100k]
                           │
                          GND
   3.7V 锂电最高 4.2V → 分压后 2.1V，在 ADC 量程内 ✔
   分压电阻 100k+100k 在待机时产生 3.7V/200k = 18.5 µA 漏电 → 必须用开关控制！
```

::: danger 分压测电压的静态漏电
如果用 100k/100k 分压持续接在电池上，待机电流多 18.5 µA（还不算 ADC 开启时的输入电流）。**低功耗产品必须用 GPIO/MOSFET 控制分压接地端，只在测量时接通几百 µs 再断开**。
:::

### 4.3 供电与电池选择

```
Li-ion 3.7V ──► DC-DC 降压 3.3V（效率 85%）或 LDO（简单但压差大时发热）
     │
     └─► 分压测电压
     
平均电流 450 µA × 2000 mAh → 约 180 天
```

| 电池 | 容量 | 半年需求（450 µA） | 风险 |
|------|------|-------------------|------|
| CR123A（3 V） | ~1400 mAh | 可（但低温差） | 低温容量骤降 |
| 18650 锂电 | 2000~3500 mAh | 宽松 | 需保护板、充电电路 |
| AA ×2（3 V） | ~2500 mAh | 宽松 | 体积大 |
| CR2032 | ~220 mAh | ❌ 不够 | 只能给 RTC 备份 |

---

## 五、软件分层与主循环

不用 RTOS（20 KB RAM 上跑 FreeRTOS 也不是不行，但这个项目用**时间片轮询 + 低功耗 Stop** 更省电更简单）。想看 RTOS 版本见 [FreeRTOS](/practice/freertos)。

```c
/* App/app.h */
#ifndef APP_H
#define APP_H
void App_Init(void);
void App_Run(void);     /* 主循环体，永不返回 */
#endif
```

```c
/* App/health.c —— 各模块在这里"报到"，全部报到才喂狗 */
#include "health.h"
#include "board.h"

static volatile uint32_t alive_mask = 0;
#define H_SENSOR   (1U << 0)
#define H_RECORD   (1U << 1)
#define H_DISPLAY  (1U << 2)
#define H_LINK     (1U << 3)
#define H_ALL      (H_SENSOR|H_RECORD|H_DISPLAY|H_LINK)

static uint8_t wdg_armed;

void Health_Init(void)
{
    IWDG_Config(/* PR=/64, RLR=4095 → 标称 6.5 s，最坏 4.4 s @60kHz */);
    wdg_armed = 1;
}

void Health_Report(uint32_t mod)
{
    /* 单核 72MHz 下 |= 不是原子指令，但这里各模块来自不同时间点且只在主循环里调用，
       为稳妥仍用关中断保护 */
    __disable_irq();
    alive_mask |= mod;
    __enable_irq();
}

void Health_Feed(void)
{
    if (!wdg_armed) return;
    if (alive_mask == H_ALL) {         /* 全部报到过才喂 */
        IWDG_Feed();
        alive_mask = 0;                /* 清零，等下一轮 */
    }
    /* 否则不喂，等看门狗复位 */
}
```

```c
/* Core/Src/main.c */
#include "stm32f1xx_hal.h"
#include "board.h"

int main(void)
{
    HAL_Init();
    SystemClock_Config();        /* 72 MHz，见 hello-world */
    Health_Init();               /* ★ IWDG 尽早启动，防止启动挂死无人管 */

    Board_Init();                /* GPIO/时钟：LED、按键、电源控制 */
    Tick_Init();                 /* TIM2 1ms 中断 */
    Param_Load();                /* 读参数区（双槽 + CRC）*/
    RtcClock_Init();             /* LSE + RTC */
    BusI2C_Init();               /* PB6/PB7，100/400 kHz */
    BusSPI_Init();               /* SPI1 */
    LinkUart_Init();             /* USART1 + DMA + 环缓 */
    Battery_Init();              /* PA1 ADC */

    /* 上电自检：I²C 扫描 + Flash ID 读取，打印到串口 */
    SelfTest_Report();

    while (1) {
        App_Run();               /* 内部按时间片调度，见下 */
    }
}
```

::: tip 看门狗"尽早启动"的另一种做法
也可以把 `IWDG_SW=0` 写进 Option Bytes，让硬件上电就启动看门狗（见 [内部 Flash 与 Option Bytes](/guide/flash-option-bytes)）。这样连"SystemInit 卡死"都能被复位救回。代价是调试时需要开 DBG 冻结。
:::

### 5.1 时间片调度（不用 RTOS 的"伪多任务"）

```c
/* App/app.c —— 主循环按时间片调用各任务，任务内部不阻塞 */
void App_Run(void)
{
    uint32_t now = Tick_GetMs();

    if ((now - t_sensor)  >= 1000U)  { t_sensor  = now; Sensor_Poll();  Health_Report(H_SENSOR);  }
    if ((now - t_record)  >= 60000U) { t_record  = now; Record_Poll();  Health_Report(H_RECORD);  }
    if ((now - t_display) >= 1000U)  { t_display = now; Display_Poll(); Health_Report(H_DISPLAY); }
    if ((now - t_link)    >= 10U)    { t_link    = now; Link_Poll();    Health_Report(H_LINK);    }
    if ((now - t_health)  >= 100U)   { t_health  = now; Health_Feed();                             }

    /* 所有任务都无事可做 → 进 Sleep 或 Stop 省电 */
    Link_PowerHint();   /* 若串口还在等命令则不休眠 */
    EnterLowPowerIfIdle();
}
```

::: danger 时间片轮询的三个铁律
1. **每个任务的 `xxx_Poll()` 必须不阻塞**：不能 `while (标志)` 死等，也不能调阻塞式 `HAL_Delay`；
2. **用无符号差值比较** `(now - t) >= period`，不要 `now >= t + period` —— 后者在 `Tick_GetMs()` 回绕（49.7 天）时会失效；
3. **每个任务都有自己的周期**，别用全局 1 ms 中断驱动一切（那样功耗高、调度刚性差）。
:::

```c
/* Middleware/ringbuf.c —— 串口接收用，中断写、任务读 */
#include "ringbuf.h"

void rb_init(ringbuf_t *rb, uint8_t *buf, uint16_t size)
{
    rb->buf = buf; rb->size = size; rb->head = 0; rb->tail = 0;
}

/* 中断里调用：写成功返回 1 */
int rb_put_isr(ringbuf_t *rb, uint8_t b)
{
    uint16_t next = (uint16_t)((rb->head + 1U) % rb->size);
    if (next == rb->tail) return 0;      /* 满 */
    rb->buf[rb->head] = b;
    rb->head = next;
    return 1;
}

/* 主循环里调用：空则返回 -1 */
int rb_get(ringbuf_t *rb)
{
    if (rb->head == rb->tail) return -1;
    uint8_t b = rb->buf[rb->tail];
    rb->tail = (uint16_t)((rb->tail + 1U) % rb->size);
    return b;
}

uint16_t rb_used(ringbuf_t *rb)
{
    return (uint16_t)((rb->head + rb->size - rb->tail) % rb->size);
}
```

::: warning 单生产者单消费者的环缓冲可以无锁，但要 `volatile`
`head` 只由中断写，`tail` 只由主循环写。这种"单写者"模式不必关中断，但**两个字段必须 volatile**，否则编译器可能把 `rb->head` 缓存进寄存器，循环里永远看不到更新。
:::

---

## 六、传感器模块：SHT30

### 6.1 SHT30 协议要点

| 项目 | 内容 |
|------|------|
| 地址 | 7 位 0x44（ADDR=GND）/ 0x45（ADDR=VDD） |
| 测量命令 | 单次测量，不带时钟拉伸：`0x24 0x00`（高重复性） |
| 测量时间 | 高重复性典型 15 ms（最大 15 ms），低重复性 4 ms |
| 读结果 | 读 6 字节：温度 MSB/LSB/CRC，湿度 MSB/LSB/CRC |
| CRC | **CRC-8，多项式 0x31，初值 0xFF** |
| 转换 | T = −45 + 175 × S_T/65535；RH = 100 × S_RH/65535 |

```c
/* Drivers/sht30.c */
#include "sht30.h"
#include "bus_i2c.h"

#define SHT30_ADDR    (0x44U << 1)      /* HAL 用 8 位地址 */

static uint8_t crc8_sht(const uint8_t *data, uint8_t len)
{
    uint8_t crc = 0xFFU;
    for (uint8_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (uint8_t b = 0; b < 8U; b++)
            crc = (crc & 0x80U) ? (uint8_t)((crc << 1) ^ 0x31U) : (uint8_t)(crc << 1);
    }
    return crc;
}

int SHT30_Read(float *t_c, float *rh)
{
    /* 1. 发单次测量命令（高重复性、不带时钟拉伸）*/
    uint8_t cmd[2] = {0x24, 0x00};
    if (I2C_Write(SHT30_ADDR, cmd, 2) != 0) return -1;

    /* 2. 等测量完成（高重复性最大 15 ms，留裕量）*/
    Tick_DelayMs(20);

    /* 3. 读 6 字节 */
    uint8_t d[6];
    if (I2C_Read(SHT30_ADDR, d, 6) != 0) return -2;

    /* 4. 校验两段 CRC */
    if (crc8_sht(&d[0], 2) != d[2]) return -3;
    if (crc8_sht(&d[3], 2) != d[5]) return -4;

    uint16_t s_t  = (uint16_t)((d[0] << 8) | d[1]);
    uint16_t s_rh = (uint16_t)((d[3] << 8) | d[4]);

    if (t_c)  *t_c  = -45.0f + 175.0f * (float)s_t  / 65535.0f;
    if (rh)   *rh   = 100.0f * (float)s_rh / 65535.0f;
    return 0;
}
```

::: warning 读失败的两类原因要分开报错
`I2C_Write` 失败（-1）和 CRC 失败（-3/-4）在排错时价值完全不同：
- **-1**：总线问题（器件没接、地址错、总线锁死）；
- **-3/-4**：总线通了但数据错（干扰、时序太快、SHT30 供电不足）。

**返回不同的负数**，统计错误码分布就能定位是硬件还是通信质量问题。不要统一 return -1。
:::

### 6.2 采样与滤波

```c
/* App/sensor_task.c —— 1 s 采样，8 点滑动平均 */
static float t_buf[8], rh_buf[8];
static uint8_t idx, cnt;
static float t_avg = NAN, rh_avg = NAN;
static uint16_t err_cnt;

void Sensor_Poll(void)
{
    float t, rh;
    int err = SHT30_Read(&t, &rh);
    if (err == 0) {
        t_buf[idx] = t;  rh_buf[idx] = rh;
        idx = (uint8_t)((idx + 1U) % 8U);
        if (cnt < 8) cnt++;

        float st = 0, sr = 0;
        for (uint8_t i = 0; i < cnt; i++) { st += t_buf[i]; sr += rh_buf[i]; }
        t_avg  = st / (float)cnt;
        rh_avg = sr / (float)cnt;
    } else {
        err_cnt++;             /* 记录错误次数，供自检/诊断 */
    }
}
```

::: tip 为什么传感器"1 s 采一次"就够
SHT30 单次测量需要 15 ms，8 点滑动平均要 8 s 才"填满"窗口。**温湿度的变化时间常数是分钟级**，1 s 采样完全够用，而且大幅降低功耗（每次测量约 600 µA，持续 15 ms）。把采样周期设成 10 ms 是纯浪费，还会把 I²C 总线占满。
:::

---

## 七、记录模块：写入 W25Q32（掉电安全）

### 7.1 记录格式与存储布局

```
W25Q32（4 MB，512 个 4 KB 扇区，每页 256 字节）

数据记录（每条 6 字节，紧凑存储，越省寿命越长）：
  有效期范围：temp 0.01°C → int16（-20.00~60.00 用 int16 足够）
  一条记录：
    offset 0: int16  temp_x100     (−2000 ~ 6000)
    offset 2: uint16 rh_x100       (0 ~ 10000)
    offset 4: uint32 unix_time     (秒)
                                   = 8 字节（含对齐，简单）
  4 KB 扇区 = 4096/8 = 512 条 / 扇区
  512 扇区 × 512 条 = 262144 条 ≈ 182 天（60 s 一条）✔

环形使用：写到末尾回绕到开头覆盖，同时在参数区保存"当前写入扇区"与"扇区内偏移"
```

### 7.2 记录写入的三条纪律

```c
/* App/record_task.c */
#define SEC_SIZE      4096U
#define REC_SIZE      8U
#define RECS_PER_SEC  (SEC_SIZE / REC_SIZE)

static uint32_t cur_sec;        /* 当前扇区号（0~511）*/
static uint16_t cur_off;        /* 扇区内偏移（字节）*/

void Record_Poll(void)
{
    if (cnt == 0) return;

    /* 1. 追加数据到扇区缓冲（RAM 里凑满一扇区再写，减少擦除次数）*/
    uint8_t rec[REC_SIZE];
    int16_t  t100  = (int16_t)(t_avg  * 100.0f);
    uint16_t rh100 = (uint16_t)(rh_avg * 100.0f);
    uint32_t ts    = RtcClock_Now();

    rec[0] = (uint8_t)t100;    rec[1] = (uint8_t)(t100 >> 8);
    rec[2] = (uint8_t)rh100;   rec[3] = (uint8_t)(rh100 >> 8);
    rec[4] = (uint8_t)ts;      rec[5] = (uint8_t)(ts >> 8);
    rec[6] = (uint8_t)(ts >> 16); rec[7] = (uint8_t)(ts >> 24);

    memcpy(&sector_buf[cur_off], rec, REC_SIZE);
    cur_off += REC_SIZE;

    /* 2. 扇区写满 → 写 Flash 并推进到下一扇区 */
    if (cur_off >= SEC_SIZE) {
        Record_Flush();           /* 擦 + 用页编程写入 4 KB */
        cur_off = 0;
        cur_sec = (cur_sec + 1U) % SEC_COUNT;

        W25Q32_EraseSector(cur_sec);         /* ★ 先擦后写：写到新扇区前先擦 */
        Param_SaveOffset(cur_sec, cur_off);  /* ★ 落盘前先存好"下一条写哪" */
    }
}
```

| 纪律 | 为什么 |
|------|--------|
| **攒满一扇区再写** | W25Q32 的擦写寿命约 10 万次/扇区。1 条一写会让单一扇区很早就磨损。攒 512 条写一次，寿命 ×512 |
| **写之前先擦** | NOR Flash 只能 1→0 编程，必须先擦（1→0xFF 全 1） |
| **推进偏移量要"先存后写"** | 掉电时"偏移量"必须已经指向下一条要写的地方，否则重启后会覆盖已写好的数据或写进未擦区域 |
| **启动时读回偏移量并校验** | 参数 CRC 不对就用"扫描扇区找最后一条有效记录"的保守恢复 |

::: danger "写偏移量"与"写数据"的顺序是掉电安全的核心
```
正确顺序：
  ① 数据写进新扇区（旧数据仍在）
  ② 参数区更新指针（双槽 + CRC）
  ③ 覆盖旧扇区（若环形回绕）

若在 ② 与 ③ 之间掉电：旧数据仍在，指针指向新扇区 → 重启后可继续 ✔
若在 ① 与 ② 之间掉电：新扇区有半截数据但指针还指旧位置 → 重启后旧指针处的下一条数据会覆盖半截数据 ✔
```
把顺序写反（先改指针再写数据），掉电后指针指向空数据 → **这一段记录全丢**。
:::

```c
/* Drivers/w25q32.c —— 扇区擦除与页编程的关键实现 */
void W25Q32_EraseSector(uint32_t sec)
{
    uint32_t addr = sec * SEC_SIZE;
    SPI_CS_LOW();
    SPI_WriteByte(0x20);                 /* 扇区擦除命令 */
    SPI_WriteByte(addr >> 16);
    SPI_WriteByte(addr >> 8);
    SPI_WriteByte(addr);
    SPI_CS_HIGH();
    W25Q32_WaitBusy();                   /* 典型 45 ms，最大 400 ms */
}

void W25Q32_WritePage(uint32_t addr, const uint8_t *data, uint16_t len)
{
    if (len > 256U) len = 256U;          /* 页大小 256 字节 */
    W25Q32_WriteEnable();                /* 每次写/擦前必须发 0x06 写使能 */
    SPI_CS_LOW();
    SPI_WriteByte(0x02);                 /* 页编程命令 */
    SPI_WriteByte(addr >> 16);
    SPI_WriteByte(addr >> 8);
    SPI_WriteByte(addr);
    for (uint16_t i = 0; i < len; i++) SPI_WriteByte(data[i]);
    SPI_CS_HIGH();
    W25Q32_WaitBusy();                   /* 页编程典型 0.7 ms，最大 3 ms */
}

int W25Q32_WaitBusy(void)
{
    uint32_t t0 = Tick_GetMs();
    do {
        SPI_CS_LOW();
        SPI_WriteByte(0x05);             /* 读状态寄存器 1 */
        uint8_t sr = SPI_ReadByte();
        SPI_CS_HIGH();
        if ((sr & 0x01U) == 0) return 0; /* BUSY=0 → 完成 */
    } while ((Tick_GetMs() - t0) < 1000U);   /* ★ 超时，防止卡死 */
    return -1;
}
```

::: warning 每两次写/擦之间都要"写使能"
W25Q32 的 `0x06` 写使能 **只对下一次写/擦有效**。忘了发，第二次写就静默失败（状态寄存器仍然是 WREN=0，数据没变）。这是 SPI Flash 驱动里最常见的"第一次成功、之后失败"的原因。
:::

---

## 八、显示：SSD1306（I²C，共享总线）

```c
/* Drivers/ssd1306.c 核心片段（完整驱动约 200 行）*/
#define SSD1306_ADDR   (0x3CU << 1)

static uint8_t fb[1024];   /* 128×64 / 8 = 1024 字节显存 */

void SSD1306_Init(void)
{
    /* 上电延时 → 关显示 → 设时钟分频 → 设多路复用 → 设对比度 → 开电荷泵 → 反显关 → 清屏 → 开 */
    SSD1306_Cmd(0xAE);  /* 关显示 */
    SSD1306_Cmd(0xD5); SSD1306_Cmd(0x80);
    SSD1306_Cmd(0xA8); SSD1306_Cmd(0x3F);
    SSD1306_Cmd(0x8D); SSD1306_Cmd(0x14);   /* ★ 开内部电荷泵，否则黑屏 */
    SSD1306_Cmd(0x20); SSD1306_Cmd(0x00);   /* 水平寻址模式 */
    SSD1306_Cmd(0xAF);  /* 开显示 */
    SSD1306_Clear();
    SSD1306_Update();
}

/* 只在需要时刷新整屏 1 KB（I²C 400kHz 下约 25 ms）*/
void SSD1306_Update(void)
{
    for (uint8_t page = 0; page < 8; page++) {
        SSD1306_Cmd(0xB0 | page);      /* 页地址 */
        SSD1306_Cmd(0x00);             /* 列低位 */
        SSD1306_Cmd(0x10);             /* 列高位 */
        I2C_Write(SSD1306_ADDR, &fb[page * 128], 128);
    }
}
```

::: danger OLED 黑屏的四个经典原因
1. **忘了开电荷泵**（命令 `0x8D, 0x14`）：没有升压电压，面板不亮；
2. **地址错**：模块 ADDR 焊盘不同可能是 0x3C 或 0x3D；
3. **I²C 速度太快**：便宜的 SSD1306 模块在 400 kHz 下偶发丢包 → 降 100 kHz；
4. **SDA/SCL 接反**或上拉拉得太弱 → 上电扫描地址能直接发现。
:::

::: tip 显示刷新频率不是越高越好
每秒刷一次全屏 1 KB，I²C 400 kHz 下占用 ~25 ms —— 这 25 ms 里总线被占，SHT30 也要排队。**只刷新变的区域**（时间变化时只刷那一行，使用 `SSD1306_SetCursor` 定位）能把占用压低到几 ms。
:::

---

## 九、串口命令协议（状态机 + CRC）

### 9.1 帧格式

```
┌──────┬──────┬──────┬──────────┬────────┬──────┐
│ 0xAA │ 0x55 │ 命令 │ 长度(2B) │ 数据   │ CRC8 │
└──────┴──────┴──────┴──────────┴────────┴──────┘
   帧头1  帧头2   1B     小端        n B    1B（覆盖命令~数据）

命令：
  0x01 INFO     查询状态（返回电量/温度/湿度/记录数/启动次数）
  0x02 DUMP     导出记录（参数：起始序号 4B、条数 2B）
  0x03 SETTIME  设置时间（参数：unix 时间 4B）
  0x04 CFG      设置参数（采样周期、记录周期）
  0x05 ERASE    清空所有记录（需要参数确认）
  0x06 PING     心跳
  0xFF 响应位：返回值里 OR 上 0x80
```

### 9.2 纯协议解析（可 PC 上单测）

```c
/* Middleware/protocol.c —— 不含任何硬件依赖，可在 PC 上测试 */
#include "protocol.h"
#include "crc.h"

enum { ST_HEAD1, ST_HEAD2, ST_CMD, ST_LEN_L, ST_LEN_H, ST_DATA, ST_CRC };

typedef struct {
    uint8_t st;
    uint8_t cmd;
    uint16_t len, idx;
    uint8_t buf[PROTO_MAX_DATA];
    uint8_t crc;
} parser_t;

static parser_t p;

void Proto_Init(void) { p.st = ST_HEAD1; }

/* 每收到一个字节调用一次；返回 1 表示拿到完整帧 */
int Proto_Feed(uint8_t b, frame_t *out)
{
    switch (p.st) {
    case ST_HEAD1: if (b == 0xAA) p.st = ST_HEAD2; break;
    case ST_HEAD2:
        if (b == 0x55) { p.st = ST_CMD; }
        else if (b == 0xAA) { /* 连续 0xAA，继续保持等待 0x55 */ }
        else p.st = ST_HEAD1;
        break;
    case ST_CMD:   p.cmd = b; p.crc = b; p.st = ST_LEN_L; break;
    case ST_LEN_L: p.len_low = b; p.crc = crc8_update(p.crc, b); p.st = ST_LEN_H; break;
    case ST_LEN_H:
        p.len = (uint16_t)(p.len_low | (b << 8));
        p.crc = crc8_update(p.crc, b);
        if (p.len > PROTO_MAX_DATA) { p.st = ST_HEAD1; return 0; }   /* 长度非法，丢弃 */
        p.idx = 0;
        p.st = p.len ? ST_DATA : ST_CRC;
        break;
    case ST_DATA:
        p.buf[p.idx++] = b;
        p.crc = crc8_update(p.crc, b);
        if (p.idx == p.len) p.st = ST_CRC;
        break;
    case ST_CRC:
        p.st = ST_HEAD1;
        if (b != p.crc) return 0;                 /* CRC 错，丢弃整帧 */
        out->cmd  = p.cmd;
        out->len  = p.len;
        memcpy(out->data, p.buf, p.len);
        return 1;
    }
    return 0;
}
```

::: danger 状态机的三个必做防护
1. **长度上限**：收到长过缓冲区的长度必须立刻丢弃，否则 `memcpy` 越界。上面 `len > PROTO_MAX_DATA` 就是这一条；
2. **CRC 校验覆盖"命令~数据"整段**，不能只覆盖数据；帧头不参与（帧头本身就是同步手段）；
3. **收到错帧后必须回到 ST_HEAD1**，不能留在中间状态；否则一帧错会连锁导致后面全错。
:::

### 9.3 命令分发（主循环里）

```c
/* App/link_task.c —— 10 ms 周期，从环缓取字节喂协议解析 */
void Link_Poll(void)
{
    int b;
    frame_t f;
    while ((b = rb_get(&uart_rx_rb)) >= 0) {
        if (Proto_Feed((uint8_t)b, &f)) {
            Link_Handle(&f);
        }
    }
}

static void Link_Handle(const frame_t *f)
{
    switch (f->cmd) {
    case 0x01:   /* INFO */
        {
            uint8_t r[16];
            r[0] = 0;                                 /* 状态 */
            r[1] = (uint8_t)(Battery_GetMv() / 10);   /* 电压 0.01V 单位 */
            r[2] = (uint8_t)(t_avg * 2 + 40);         /* 简化编码 */
            r[3] = (uint8_t)rh_avg;
            r[4] = (uint8_t)(Record_Count() & 0xFF);
            r[5] = (uint8_t)(Record_Count() >> 8);
            Link_Send(f->cmd | 0x80, r, 6);
        }
        break;
    case 0x02:   /* DUMP：分批导出，每次 ≤ 32 条，避免超长帧 */
        {
            uint32_t start = (uint32_t)f->data[0] | ((uint32_t)f->data[1] << 8)
                           | ((uint32_t)f->data[2] << 16) | ((uint32_t)f->data[3] << 24);
            uint16_t n = (uint16_t)f->data[4] | ((uint16_t)f->data[5] << 8);
            Link_DumpRecords(start, n > 32 ? 32 : n);
        }
        break;
    case 0x03:   /* SETTIME */
        RtcClock_Set((uint32_t)f->data[0] | ((uint32_t)f->data[1] << 8)
                   | ((uint32_t)f->data[2] << 16) | ((uint32_t)f->data[3] << 24));
        Link_Send(f->cmd | 0x80, NULL, 0);
        break;
    case 0x06:   /* PING */
        Link_Send(0x86, (const uint8_t*)"OK", 2);
        break;
    default:
        Link_Send(0xFF, (const uint8_t*)"BADCMD", 6);
    }
}
```

::: tip 导出为什么要"分批"
W25Q32 一次能读很多，但**串口帧的最大数据长度受缓冲限制**（上面 `PROTO_MAX_DATA` 一般 256）。一次导出全部 26 万条不现实。**设计成分批 + 序号连续**：主机发 start+n，下位机回 n 条，主机记下进度继续请求。中途丢一帧只需重发该批，不用从头来。这比"一次导出全部再校验"可靠得多。
:::

---

## 十、低功耗：让 450 µA 成为现实

```c
/* Core/Src/main.c 补充 */
static void EnterLowPowerIfIdle(void)
{
    /* 只有"没有待发送/待接收/待写入"时才睡 */
    if (Link_HasPending()) return;
    if (Record_HasPending()) return;

    /* 1. 关传感器电源 & 分压开关 */
    Board_SensorPowerOff();
    Battery_DividerOff();

    /* 2. 关外设时钟（I²C、SPI、ADC、USART 时钟）*/
    RCC->APB1ENR &= ~(RCC_APB1ENR_I2C1EN | RCC_APB1ENR_SPI2EN);
    RCC->APB2ENR &= ~(RCC_APB2ENR_SPI1EN | RCC_APB2ENR_ADC1EN | RCC_APB2ENR_USART1EN);

    /* 3. 睡眠直到下一个定时器中断（TIM2 1 ms）或 USART1 起始位 */
    HAL_PWR_EnterSLEEPMode(PWR_MAINREGULATOR_ON, PWR_SLEEPENTRY_WFI);

    /* 4. 醒来：恢复时钟（时间片调度继续）*/
    /* 注：如果选 Stop，必须 SystemClock_Config() 后再恢复，见低功耗章 */
}
```

### 10.1 平均电流估算（设计阶段）

| 模式 | 电流 | 占空比 | 贡献 |
|------|------|--------|------|
| 运行（醒 500 ms @ 12 mA，采样+刷屏+写） | 12 mA | 1% | **120 µA** |
| 运行（醒 500 ms @ 6 mA，仅采样+刷屏） | 6 mA | 1% | **60 µA** |
| Sleep（TIM2 + USART RX 保持） | 约 7 mA | 99% | **6900 µA** ❌ |
| Stop（LSE 保持 + 泄漏） | 20 µA | 99% | **20 µA** ✔ |
| **Stop 方案合计估算** | — | — | **180~260 µA** ✔ |

> 计算方式：`平均 = 运行电流 × 占空比 + 睡眠电流 × (1 − 占空比)`。
> 60 s 记录周期里，每秒醒一次、每次醒 500 ms 是偏保守的估计；实际"醒 50 ms + 逐个任务"可以做到更低。留 2 倍余量后，450 µA 目标可达。

::: danger 结论：必须用 Stop，Sleep 不够
F103 的 Sleep 电流是 mA 级（外设时钟仍在跑），**加上外设时钟也才 ~7 mA**。只有 Stop（µA 级）才能满足"450 µA"的目标。代价是：每次都 Stop，就必须每次醒后重配时钟 + 重新初始化 I²C/SPI/USART。

**这是本项目最大的工程难点**：Stop 与"外设要能持续工作"天然矛盾。解决办法（选一个）：
1. **用 USART 的闲置检测 + 外部中断唤醒**：串口线上有起始位时唤醒（多数实现用 EXTI 接 RX 线并降速）；
2. **用 LPTIM/RTC 定时唤醒 + 醒着时集中处理**：用户交互时保持 Stop，命令靠定时轮询；
3. **降频运行代替 Stop**：HSI 8 MHz 下运行约 3~4 mA，仍不达标；
4. **接受"交互时醒着"**：待机时 Stop，USB-TTL 一插上就唤醒进入交互模式。这是最实用的产品化折中。
:::

```c
/* 醒后恢复的完整序列（Stop 版）*/
static void WakeFromStop(void)
{
    SystemClock_Config();          /* ★ 先配时钟，否则外设波特率全错 */
    BusI2C_Init();
    BusSPI_Init();
    LinkUart_Init();
    Battery_Init();
    /* RTC 与 IWDG 由备份域/LSI 继续，不需要重配 */
}
```

---

## 十一、验收清单

### 11.1 功能

```
□ 上电 3 s 内出现 OLED 画面与串口启动信息
□ 温湿度读数与实际温湿度计误差在指标内（多点：低温、常温、高湿）
□ 记录写入连续，序号无跳变（跑 24 h 后导出核对）
□ 断电后重启：参数保留、已记录数据不丢（最多丢 1 条）
□ 串口 INFO / SETTIME / DUMP 全部可用
□ 非法帧（错 CRC、超长长度、随机字节）不会死机、不会卡死
```

### 11.2 可靠性

```
□ 连续运行 7×24 h，无异常复位（记录 IWDGRSTF 计数）
□ 反复插拔串口（含热插拔）不死机、总线不锁
□ 电池电压降到 3.3 V（欠压边界）时：正常报警并安全进 Standby，不丢参数
□ 传感器拔掉/短路：只报告错误，不卡死、不影响记录
□ 看门狗：人为死循环能复位；正常运行时永不误复位
□ 高温（50°C）与低温（−10°C）各跑 2 h：时间、读数正常
```

### 11.3 功耗

```
□ 电池供电 24 h 实测平均电流 ≤ 450 µA
□ 断电调试器，用纯电池测
□ 待机（Stop）电流实测 ≤ 50 µA（未接传感器时 ≤ 25 µA）
□ 高低温功耗无显著恶化（LSI/LSE 与漏电）
```

::: tip 验收"失败"时最常查什么
| 不达标项 | 最常见原因 |
|---------|-----------|
| 平均电流超标 | 用了 Sleep 而非 Stop；传感器/OLED 未断电；分压电阻常接 |
| 掉电丢数据 | 写指针顺序反了（见第七节）；没轮到 f_sync 相当操作 |
| 序号跳变 | 断点/擦除多擦了一个扇区；指针没在写数据前落盘 |
| 误复位 | LSI 偏快使超时变短；某个任务超时未报到；栈溢出 |
| 传感器偶发读数错 | I²C 太快/总线锁死未恢复；传感器供电跌落；CRC 未校验 |
:::

---

## 十二、思考题

1. 为什么要先"把需求变成可验收指标"，而不是直接开始画原理图？
2. 这个项目为什么不用内部 Flash 存记录，而非要外挂 W25Q32？
3. I²C 总线上 SHT30 和 OLED 如何避免互相影响？重试和错误码为什么不能统一？
4. "先写数据、后改指针"的顺序为什么是掉电安全的关键？写反了会怎样？
5. SPI Flash 每一次写/擦之前为什么都要发写使能？忘了会有什么现象？
6. 时间片轮询里为什么用 `(now - t) >= period` 而不是 `now >= t + period`？
7. F103 的 Sleep 和 Stop 在功耗上差多少？为什么本项目必须用 Stop？
8. 状态机解析协议时，哪三个防护是必须的？
9. 串口导出记录为什么要分批而不一次导完？

<details>
<summary>参考答案（点击展开）</summary>

1. 因为模糊需求（"电池能用半年"）无法指导设计与验收；量化为"平均电流 ≤ 450 µA"后才能决定用不用 Stop、传感器采样周期、要不要断电外设，并在最后用实测判断是否达标。
2. F103C8 只有 64 KB Flash，程序 + Bootloader 占掉大部分，内部剩余空间远不够 30 天数据（约 250 KB）。W25Q32 有 4 MB，可存约 18 万条；而且可环形复用、独立于固件。
3. 共享总线要：正确上拉（4.7 kΩ 一对）、总线占用时间可控（OLED 只刷变化区、分批刷新），并有总线死锁恢复（9 个时钟 + STOP）。重试要有上限且错误码分类（-1 总线、-2 无应答、-3/-4 CRC），才能用统计定位是硬件还是时序问题。
4. 因为掉电随时可能发生：先写新数据时旧数据仍在，指针未变则重启后继续覆盖半截数据；改指针时数据已落盘，覆盖旧扇区时若掉电，指针已指向新扇区，重启可继续。写反（先改指针）如果掉电发生在写数据前，指针指向空区域，之后写入时旧数据被覆盖而新数据没写 → 该段全丢。
5. W25Q32 的写使能（0x06）只对下一次写/擦操作有效，是硬件安全机制。忘了发，后续写/擦会被忽略，表现为"第一次写成功、后面全失败，读回还是旧数据或 0xFF"。
6. 因为 `Tick_GetMs()` 会回绕（32 位 ms 约 49.7 天）。两数相减再用无符号比较能正确处理回绕；写成 `now >= t + period` 在回绕时 `t + period` 溢出，判断失效导致周期任务停止或一直触发。
7. Sleep 外设时钟仍在跑，约 mA 级（7 mA 左右）；Stop 约 20 µA，相差 300 倍以上。450 µA 的目标不可能在 Sleep 下达到，必须 Stop。
8. ①长度上限（防止越界写）；②CRC 覆盖整段且错帧回同步状态；③帧头同步时能容忍连续 0xAA、非法字节后复位状态机，避免一帧出错连锁污染后续。
9. 因为串口帧长度受固定缓冲限制，一次导出太多数据会超出缓冲且验证困难；分批还能在丢帧时只重发该批，并让主机边收边写文件，降低 RAM/Flash 压力。

</details>
