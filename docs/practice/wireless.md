---
title: 无线通信：nRF24L01、ESP-01 与 LoRa
outline: deep
---

# 无线通信：nRF24L01、ESP-01 与 LoRa

## 学习目标

读完本章，你应该能够：

- 在"自己写协议栈的 2.4G（nRF24L01）"、"AT 固件的 Wi-Fi（ESP-01/ESP8266）"、"透传 LoRa 模块"三类方案里做选择；
- 用 SPI 驱动 nRF24L01 并完成点对点收发（寄存器版 + HAL 版）；
- 用 UART 状态机解析 ESP8266 的 AT 回显，实现 TCP 透传，并知道常见 AT 坑；
- 设计一条**带序号、CRC 与应答**的无线应用层协议，并给出丢包重传策略；
- 知道 STM32 **自己不带无线**：BLE 选型是 WB/WL 系列，单买模块要查认证与天线；
- 用"丢包率、RSSI、重传次数"设计无线链路的验收方法。

---

## 一、三条技术路线怎么选

STM32F103 本身没有任何无线外设。要联网只有两条路：**MCU + 无线模块（SPI/UART）**，或**换带无线的系列（WB/WL/WBA）**。

| 路线 | 代表模块 | 接口 | 开发难度 | 适合 | 不适合 |
|------|---------|------|---------|------|--------|
| 2.4G 私有协议 | nRF24L01+、XL2400、Si24R1 | SPI | 中（自己写收发包协议） | 点对点、小数据、低成本、几米~几十米 | 穿墙、手机直连 |
| Wi-Fi（AT 固件） | ESP-01S（ESP8266）、ESP-12F、ESP32 | UART（AT 指令） | 低（AT 指令是字符串） | 连路由器、MQTT/HTTP、实验室 | 电池设备（Wi-Fi 功耗高） |
| LoRa | SX1278、Ra-01/02 模块 | SPI（寄存器多）或 UART 透传 | 中 | 几公里、低速率、超低占空比 | 大数据量、实时音频 |
| BLE | 模块（HC-08、JDY-31）或 STM32WB | UART / 内置 | 低（模块）/ 高（WB） | 手机配网、读数 | 大吞吐 |
| NB-IoT / 4G | BC260Y、EC800 等 | UART AT | 低 | 无 Wi-Fi 覆盖的远程抄表 | 功耗与资费 |

::: tip 选型口诀
**短距自己玩 → nRF24；要上互联网 → ESP-01；几百米到几公里 → LoRa；手机要看 → 蓝牙模块。**
凡是"自己定义协议"的，都要多写一层：成帧、序号、ACK、重传、去重（见第五节）。
:::

---

## 二、nRF24L01：SPI 寄存器的 2.4G 收发器

### 2.1 关键引脚与数据通路

```
STM32F103 (SPI1)                      nRF24L01+ 模块（8 脚 2.4G 小板）
PA4 ── CS  (片选)  ───► CSN    [需 10k 上拉到 3.3V？模块自带，无需]
PA5 ── SCK ─────────► SCK
PA6 ── MISO ◄─────── MISO
PA7 ── MOSI ────────► MOSI
PB0 ── IRQ ◄───────── IRQ        （低有效，中断式收包）
3.3V ─────────────── VCC   + 10µF 电容近端
GND ──────────────── GND
```

| 要点 | 说明 |
|------|------|
| **供电** | 模块发射瞬间电流可达十几 mA 且有毛刺，**必须 3.3 V + 10 µF 去耦**；接 5 V 会烧 |
| **SPI 模式** | **模式 0**（CPOL=0, CPHA=0），MSB 先 |
| **SPI 时钟** | 最高 10 MHz（datasheet 8 Mbps SPI 实际），先用 1~2 MHz 稳妥 |
| **命令格式** | 命令字节 + 数据；命令字节低 5 位是寄存器地址，位 7: 0 写 1 读，位 6: 0 寄存器 1 命令 |
| **IRQ** | 低电平有效，**每次收到/发完/重发超限都要写 STATUS 清标志**，否则不会再触发 |

### 2.2 命令集与关键寄存器

| 命令 | 值 | 作用 |
|------|----|------|
| R_REGISTER | `0x00 | reg` | 读寄存器 |
| W_REGISTER | `0x20 | reg` | 写寄存器 |
| R_RX_PAYLOAD | `0x61` | 读接收数据（1~32 字节） |
| W_TX_PAYLOAD | `0xA0` | 写发送数据（1~32 字节） |
| FLUSH_TX | `0xE1` | 清空发送 FIFO |
| FLUSH_RX | `0xE2` | 清空接收 FIFO |
| NOP | `0xFF` | 空操作（读 STATUS 用） |

| 寄存器 | 地址 | 关键位 | 说明 |
|--------|------|--------|------|
| `CONFIG` | 0x00 | bit 1 PWR_UP，bit 0 PRIM_RX | 上电 + 收发角色 |
| `EN_AA` | 0x01 | bit 0/1 | 通道 0/1 自动应答（**两边必须一致**） |
| `EN_RXADDR` | 0x02 | bit 0/1 | 使能接收通道 0/1 |
| `SETUP_RETR` | 0x04 | [7:4] 重发延时，[3:0] 重发次数 | 自动重发；写多少次后放弃 |
| `RF_CH` | 0x05 | [6:0] | 频道 0~125，频率 = 2400 + CH MHz，**两台设备必须相同** |
| `RF_SETUP` | 0x06 | [2:1] 速率（00=1M, 01=2M, 10=250k），bit 3 功率 | 250k 距离更远 |
| `STATUS` | 0x07 | bit 6 RX_DR，bit 5 TX_DS，bit 4 MAX_RT | 中断标志，**写 1 清** |
| `RX_ADDR_P0` | 0x0A | 5 字节地址 | 接收地址；发送时也是通道 0 的应答地址 |
| `TX_ADDR` | 0x10 | 5 字节地址 | 目标地址 |
| `RX_PW_P0` | 0x11 | [5:0] | 通道 0 的固定负载长度（1~32） |
| `FIFO_STATUS` | 0x17 | bit 0 RX_EMPTY，bit 4 TX_EMPTY | 查 FIFO |

### 2.3 地址匹配的坑

**发送方的 `TX_ADDR` 必须等于接收方的 `RX_ADDR_P0`**，同时发送方自己的 `RX_ADDR_P0` 也要设成同样的地址（否则收不到接收方回的 ACK）。auto-ACK 开启时这一点尤其关键。

---

## 三、代码实战：SPI 寄存器访问

::: code-group

```c [寄存器版 · F103]
/* spi.c 基础收发复用 [SPI 章] 的代码；这里聚焦 nRF24 的寄存器访问层 */
#include "stm32f1xx.h"
#include <string.h>

#define NRF_CSN_LOW()   (GPIOA->BRR  = (1U << 4))
#define NRF_CSN_HIGH()  (GPIOA->BSRR = (1U << 4))

uint8_t nrf_cmd(uint8_t cmd, uint8_t *buf, uint8_t len)
{
    uint8_t st;
    NRF_CSN_LOW();
    st = spi_xfer(cmd);                          /* 先发命令，返回值是 STATUS */
    for (uint8_t i = 0; i < len; i++)
        buf[i] = spi_xfer(buf[i]);               /* 读时 buf[i] 被覆盖为读回值 */
    NRF_CSN_HIGH();
    return st;
}

#define NRF_W(reg, v)  do { uint8_t _v = (v); nrf_cmd(0x20 | (reg), &_v, 1); } while (0)

static uint8_t nrf_r(uint8_t reg)          /* 读一个寄存器 */
{
    uint8_t v = 0;
    nrf_cmd(reg, &v, 1);
    return v;
}

void nrf_init(uint8_t channel, const uint8_t addr[5])
{
    NRF_CSN_HIGH();
    nrf_cmd(0xE1, 0, 0);               /* FLUSH_TX */
    nrf_cmd(0xE2, 0, 0);               /* FLUSH_RX */

    NRF_W(0x00, 0x08);                 /* CONFIG: EN_CRC, 上电先置 1，最后再改收发 */
    NRF_W(0x01, 0x3F);                 /* EN_AA: 通道 0~5 自动应答 */
    NRF_W(0x02, 0x03);                 /* EN_RXADDR: 通道 0、1 */
    NRF_W(0x03, 0x03);                 /* SETUP_AW: 5 字节地址 */
    NRF_W(0x04, 0x1F);                 /* SETUP_RETR: 延时 500µs, 重发 15 次（约 7.5ms 放弃） */
    NRF_W(0x05, channel);              /* RF_CH */
    NRF_W(0x06, 0x26);                 /* RF_SETUP: 250k 速率, 0dBm */
    NRF_W(0x11, 32);                   /* RX_PW_P0: 固定 32 字节负载 */

    uint8_t a[5];
    memcpy(a, addr, 5);
    nrf_cmd(0x20 | 0x0A, a, 5);        /* RX_ADDR_P0 */
    nrf_cmd(0x20 | 0x10, a, 5);        /* TX_ADDR = 同一地址 */

    NRF_W(0x07, 0x70);                 /* 清全部中断标志 */
}

void nrf_mode_rx(void)
{
    NRF_W(0x00, 0x0E);                 /* PWR_UP=1, PRIM_RX=0 → 需先进 TX 才能清 FIFO */
    nrf_cmd(0xE2, 0, 0);               /* FLUSH_RX */
    nrf_cmd(0xE1, 0, 0);               /* FLUSH_TX */
    NRF_W(0x00, 0x0F);                 /* PWR_UP=1, PRIM_RX=1, EN_CRC → 进 RX */
    uint32_t t0 = millis();
    while ((millis() - t0) < 2U) { }   /* tpd2stby ~1.5 ms，RX 稳定后再允许收 */
}

/* 发送 32 字节并等待结果：返回 0 成功、-1 重发超限、-2 超时 */
int nrf_send(const uint8_t *payload, uint32_t timeout_ms)
{
    NRF_W(0x00, 0x0E);                 /* PWR_UP=1, PRIM_RX=0 → TX 模式 */
    for (volatile uint32_t i = 0; i < 9000U; i++) { }   /* tpd2stby ~1.5 ms：72M 约 10 万拍 */
    uint8_t st = nrf_cmd(0xA0, (uint8_t *)payload, 32);    /* W_TX_PAYLOAD */
    NRF_W(0x07, st);                   /* 写 1 清 STATUS */
    uint32_t t0 = millis();
    for (;;) {
        st = nrf_cmd(0xFF, 0, 0);      /* NOP 读 STATUS */
        if (st & 0x20) { NRF_W(0x07, 0x20); return 0;  }     /* TX_DS：成功 */
        if (st & 0x10) { NRF_W(0x07, 0x10); nrf_cmd(0xE1, 0, 0); return -1; } /* MAX_RT：清 TX FIFO */
        if ((millis() - t0) > timeout_ms) return -2;
    }
}
```

```c [HAL 版 · F103]
/* CubeMX 配好 SPI1 后，只重写寄存器访问层 —— 其余逻辑与寄存器版相同 */
extern SPI_HandleTypeDef hspi1;

/* CSN=PA4，推挽输出高（CubeMX 配好即可） */
static uint8_t nrf_cmd(uint8_t cmd, uint8_t *buf, uint8_t len)
{
    uint8_t st;
    HAL_GPIO_WritePin(GPIOA, GPIO_PIN_4, GPIO_PIN_RESET);     /* CSN 低 */

    /* ★ 命令字节发出去的同时 MISO 上回来的是 STATUS，必须 TransmitReceive */
    HAL_SPI_TransmitReceive(&hspi1, &cmd, &st, 1, 10);

    if (len) {
        /* 读：发 0xFF 占位、把回包收进来；写：把 buf 发出去，回包丢弃
           （HAL 的 TransmitReceive 需要两个不同指针，这里用一个临时缓冲） */
        uint8_t dummy[32] = {0};
        if (cmd & 0x20) {                                     /* 写：bit5=1 */
            HAL_SPI_TransmitReceive(&hspi1, buf, dummy, len, 100);
        } else {                                              /* 读：bit5=0 */
            for (uint8_t i = 0; i < len; i++) {
                uint8_t tx = 0xFF, rx;
                HAL_SPI_TransmitReceive(&hspi1, &tx, &rx, 1, 10);
                buf[i] = rx;
            }
        }
    }
    HAL_GPIO_WritePin(GPIOA, GPIO_PIN_4, GPIO_PIN_SET);       /* CSN 高 */
    return st;
}

static void nrf_write_reg(uint8_t reg, const uint8_t *val, uint8_t n)
{
    uint8_t cmd = (uint8_t)(0x20 | reg);
    uint8_t dummy;
    HAL_GPIO_WritePin(GPIOA, GPIO_PIN_4, GPIO_PIN_RESET);
    HAL_SPI_TransmitReceive(&hspi1, &cmd, &dummy, 1, 10);
    HAL_SPI_Transmit(&hspi1, (uint8_t *)val, n, 100);
    HAL_GPIO_WritePin(GPIOA, GPIO_PIN_4, GPIO_PIN_SET);
}

static void nrf_init_hal(uint8_t ch, const uint8_t addr[5])
{
    static const uint8_t cfg08 = 0x08, aa = 0x3F, en = 0x03, rf = 0x26, pw = 32;

    nrf_write_reg(0x00, &cfg08, 1);   /* CONFIG */
    nrf_write_reg(0x01, &aa, 1);      /* EN_AA */
    nrf_write_reg(0x02, &en, 1);      /* EN_RXADDR */
    nrf_write_reg(0x05, &ch, 1);      /* RF_CH */
    nrf_write_reg(0x06, &rf, 1);      /* RF_SETUP */
    nrf_write_reg(0x11, &pw, 1);      /* RX_PW_P0 */
    nrf_write_reg(0x0A, addr, 5);     /* RX_ADDR_P0 */
    nrf_write_reg(0x10, addr, 5);     /* TX_ADDR */
    /* ... 与寄存器版完全同序 */
}
```

:::

::: warning HAL_SPI_Transmit 读不到 MISO 的坑
很多人直接用 `HAL_SPI_Transmit` 发完再 `HAL_SPI_Receive` 收，结果收到的全是 0xFF——因为命令字节发出去时 MISO 上回来的 STATUS 已经被丢了。nRF24 的"命令即应答"，**每个字节发射期间都要同步收**，所以用 `HAL_SPI_TransmitReceive`，或像寄存器版那样发一个字节读一个字节。
:::

### 3.1 中断收包（IRQ 接 PB0）

```c
/* PB0 下降沿中断；中断里只清标志 + 置一个"有包"标志，读 payload 放主循环 */
void EXTI0_IRQHandler(void)          /* 若 IRQ 接的是 PB0，则是 EXTI0 */
{
    if (EXTI->PR & 1U) {
        EXTI->PR = 1U;
        uint8_t st = nrf_cmd(0xFF, 0, 0);          /* 读 STATUS */
        if (st & 0x40) {                            /* RX_DR 收到数据 */
            nrf_cmd(0x61, rx_buf, 32);              /* R_RX_PAYLOAD */
            nrf_cmd(0x20 | 0x07, &(uint8_t){0x40}, 1);   /* 清 RX_DR */
            rx_ready = 1;
        }
    }
}
```

---

## 四、ESP-01（ESP8266 AT 固件）：串口 + 字符串状态机

### 4.1 接线与上电顺序

```
ESP-01S 引脚：  VCC(3.3V, 峰值 300mA!)  GND  EN(=CH_PD 拉高)  RST(拉高)  TX→PA10  RX→PA9(GPIO可直连)
```

| 坑 | 说明 |
|----|------|
| **电源** | ESP8266 发射瞬间 300 mA；用 ST-Link 的 3.3 V 供电不足 → 用独立 3.3 V/1 A LDO + 470 µF |
| **EN/CH_PD** | 必须拉高，否则不开机 |
| **启动打印** | 上电会吐乱码（74880 波特率的 ROM log），属正常；**进入 AT 模式后才是 115200** |
| **电平** | ESP 的 RX 耐 5 V，STM32 TX 是 3.3 V 没问题；ESP TX 是 3.3 V，STM32 直连 OK |
| **TX/RX 交叉** | MCU_TX → ESP_RX，MCU_RX ← ESP_TX |

### 4.2 最小可用 AT 序列（透传）

```
AT                        → OK
AT+CWMODE=1               → OK           // Station 模式
AT+CWJAP="ssid","pass"    → OK / FAIL    // 连接路由器，可能 5~15 s
AT+CIPMUX=0               → OK           // 单连接
AT+CIPSTART="TCP","192.168.1.100",8080 → OK / CONNECT
AT+CIPSEND=10             → >            // 发 "AT+CIPSEND=n\r\n"，等 '>' 再发 n 字节
<10 字节数据>              → SEND OK
AT+CIPCLOSE               → OK
```

### 4.3 解析器：等字符串，不要等固定时间

```c
/* 发送 AT 命令并等待期望的响应串；返回 0 成功，-1 超时，-2 收到 ERROR/FAIL */
int esp_at(const char *cmd, const char *expect, uint32_t timeout_ms)
{
    uart_clear_rx();                       /* 清空环形缓冲，防旧响应干扰 */
    uart_puts(cmd); uart_puts("\r\n");

    char line[128]; uint16_t n = 0;
    uint32_t t0 = millis();
    while ((millis() - t0) < timeout_ms) {
        int c = rb_get(&uart_rx_rb);
        if (c < 0) continue;
        if (n < sizeof(line) - 1) line[n++] = (char)c, line[n] = 0;
        if (strstr(line, expect)) return 0;          /* 命中期望 */
        if (strstr(line, "ERROR") || strstr(line, "FAIL")) return -2;
        if (n >= sizeof(line) - 1) { n = 0; line[0] = 0; }   /* 行太长，丢重来 */
    }
    return -1;
}

/* 用 HAL 的话，串口接收走 HAL_UART_Receive_IT 单字节 + 环形缓冲即可；
 * 若用 DMA 空闲中断（见 [DMA 章]），把 rb_get 换成取 DMA 缓冲区。 */
```

| 调用 | 超时建议 |
|------|---------|
| `AT` | 500 ms |
| `AT+CWJAP=...` | 15000 ms（DNS + 握手） |
| `AT+CIPSTART=...` | 5000 ms |
| `AT+CIPSEND=n` 等 `>` | 2000 ms，超时说明模块忙（上一次 send 没完成） |
| 等 `SEND OK` | 3000 ms |

::: danger AT 解析的三个必做
1. **先清接收缓冲再发命令**：上一次的 `OK` 还在缓冲里，这次直接"命中"→ 假成功；
2. **每条命令都要有 `\r\n` 结尾**，且 `AT+CIPSEND` 之后发的数据是**裸字节**，不要再拼 `\r\n`；
3. **`busy p...`** 出现说明上一条还没处理完，**等它变成 `OK`** 再发下一条；直接重发会被吞掉。
:::

---

## 五、无线应用层：成帧、序号、ACK 与重传

nRF24 的 auto-ACK 只保证"一包到了"，**不保证业务层收到**（对方的 MCU 可能没读 FIFO）。一个可靠的小协议至少要有：

```
┌──────┬──────┬──────┬─────┬─────────┬───────┐
│ 0xAA │ 0x55 │ type │ seq │ payload │ crc16 │
└──────┴──────┴──────┴─────┴─────────┴───────┘
  帧头2B  类型1B  序号1B  n B(≤28)   2B
```

| 机制 | 做法 | 为什么 |
|------|------|--------|
| **序号 seq** | 每发一条 +1；接收方记住 `last_seq` | 重复包（ACK 丢了导致重发）直接丢，不重复执行 |
| **ACK 帧** | 接收方收到后回一个 `type=ACK, seq=同号` | 链路级确认，不依赖 nRF 的 auto-ACK |
| **重传** | 发方等 ACK 超时 20 ms → 重发同一 seq，最多 5 次 | 无线丢包常态；5 次约 100 ms 内判断失败 |
| **CRC** | 覆盖 type~payload | nRF 的 CRC 只保证 2.4G 段，串口/缓冲层面也可能出错（尤其 AT 透传） |

```c
/* 发送端：带序号与重传，最多 5 次 */
typedef struct __attribute__((packed)) {
    uint8_t  sync[2];      /* 0xAA 0x55，帧头 */
    uint8_t  type;         /* 业务类型：1=数据，2=ACK */
    uint8_t  seq;          /* 序号：每发一条 +1 */
    uint8_t  len;          /* payload 有效字节数（≤ 26） */
    uint8_t  payload[26];
    uint16_t crc;          /* 覆盖 sync..payload 的 CRC-16/CCITT-FALSE */
} frame_t;
_Static_assert(sizeof(frame_t) == 32, "nRF24 一包 = 32 字节");

int send_reliable(uint8_t type, const uint8_t *data, uint8_t len)
{
    static uint8_t seq = 0;
    frame_t f;
    if (len > sizeof(f.payload)) return -1;
    f.sync[0] = 0xAA; f.sync[1] = 0x55;
    f.type = type; f.seq = seq++; f.len = len;
    memcpy(f.payload, data, len);
    f.crc = crc16((const uint8_t *)&f, (uint16_t)offsetof(frame_t, crc));

    for (uint8_t tries = 0; tries < 5; tries++) {
        nrf_send((const uint8_t *)&f, sizeof(f));
        if (wait_ack(f.seq, 20)) return 0;        /* 20 ms 内收到同号 ACK */
        /* 重发同一 frame（seq 不变），接收方会按 seq 去重 */
    }
    return -1;
}
```

::: tip 丢包率的验收方法
连续发 1000 包（每包带序号），对端记录"收到数 / 重复数 / 缺失序号"。指标：
- **丢包率** < 1%（近距离、250k、自动应答）；
- **重复率** < 0.5%（超过说明 ACK 经常丢，重传太频繁）；
- **RTT**（发送到收到 ACK）< 10 ms 为正常，50 ms 说明重传在起作用。
这三项比"看着能通"有说服力得多。
:::

---

## 六、系列差异与选型

| 项目 | F103 | F407 | H743 |
|------|------|------|------|
| SPI 数量 | 2（SPI1 APB2、SPI2 APB1） | 3（SPI1/2/3；SPI4~6 在部分型号） | 6 个 SPI + 4 个 I2S |
| SPI 时钟上限（模块侧） | 18 MHz（SPI1） | 42 MHz | 较高 |
| 是否自带无线 | ❌ | ❌ | ❌（需外接；H7 有以太网 MAC） |
| 更合适的"带无线"系列 | — | — | STM32WB（BLE/Zigbee）、STM32WL（LoRa SoC）、STM32WBA（BLE 5.4） |

| 模块 | 接 F103 的代价 | 最快跑通时间 |
|------|---------------|-------------|
| nRF24 模块（¥10） | SPI + 中断 + 协议层 | 半天 |
| ESP-01S（¥10） | UART + AT 状态机（约 300 行） | 半天 |
| LoRa 透传模块（¥25） | UART，AT 指令（如 Ra-01 透传版） | 1 小时（仅收发） |
| SX1278 模块（SPI 裸驱动） | SPI + 寄存器几十个 | 2~3 天（建议先透传） |

---

## 七、调试与排错

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| nRF24 读寄存器全 0 / 0xFF | MISO 接错、CSN 没拉低、供电不足 | 先读 `STATUS` 应为 `0x0E`；示波器看 CSN/SCK；用 10 µF 去耦 |
| 发出去一直 MAX_RT | 地址/频道不匹配；对方没开 auto-ACK；对方在 TX 不在 RX | 两台都打印 `CONFIG`、`RF_CH`、`RX_ADDR_P0` 对比 |
| 一收就收两次 | 没清 RX_DR；或 RX FIFO 里有两包 | 中断里写 1 清 `STATUS`；每次读后 FLUSH_RX |
| 距离只有几厘米 | 功率没设（RF_SETUP bit 2:1）、天线被 PCB 挡、电源毛刺 | 换 250k 速率；把模块天线伸出板外；示波器看 VCC 跌落 |
| ESP 返回 `busy` | 上条命令未完成 | 等 `OK`；重发前先清缓冲 |
| ESP `CWJAP` 失败 | 路由器是 5G 频段（ESP8266 只支持 **2.4G**）；密码含特殊字符**要转义** | 换 2.4G SSID；`\"` 转义引号 |
| ESP 连接成功但发不出 | `CIPMUX=1` 多连接时 `CIPSEND=<id>,<len>` 要带连接号 | 单连接必须 `CIPMUX=0` |
| AT 命令"成功"但没动作 | 接收缓冲有旧 `OK` | 发命令前清缓冲 |
| LoRa 间歇丢包 | 占空比超规、速率与带宽不匹配 | 查 SF/BW；确认两端参数一致；降低发包频率 |

---

## 思考题

1. nRF24 的 `TX_ADDR` 和 `RX_ADDR_P0` 各是什么用途？为什么发送方也要设自己的 `RX_ADDR_P0`？
2. 为什么说"用 `HAL_SPI_Transmit` 发完再 `HAL_SPI_Receive`"读不对 nRF24 的寄存器？正确做法是什么？
3. ESP-01 的 AT 解析器为什么必须在发命令前清空接收缓冲？不清会出现什么"假成功"？
4. nRF24 本身有 auto-ACK，为什么应用层还要自己做 seq + ACK？分别防的是什么？
5. 要让 100 个 nRF24 节点都不打架，有哪些办法？（提示：频道、地址、时分）
6. 一个仓库温湿度节点用 Wi-Fi 还是 LoRa 上报，各有什么代价？请从功耗与覆盖范围两方面说。

<details>
<summary>参考答案（点击展开）</summary>

1. `TX_ADDR` 是发送时数据包里的目标地址；`RX_ADDR_P0` 是本机通道 0 的接收地址，开启 auto-ACK 时它同时是**接收对方 ACK 的地址**（ACK 包带着原目标地址返回）。所以发送方也要把 `RX_ADDR_P0` 设成与 `TX_ADDR` 相同的目标地址，才能收到对方的 ACK 和重发判定。
2. nRF24 是全双工：发命令字节的同时 MISO 上就在移出 STATUS。`HAL_SPI_Transmit` 只发不收，这个字节丢了；之后的 Receive 没有时钟驱动，读到的是 0xFF。要用 `HAL_SPI_TransmitReceive`（发同时收），或用寄存器版那样逐字节 `spi_xfer`。
3. 环形/UART 缓冲里可能残留上一条命令的 `OK`/`SEND OK`。不先清，发完新命令立刻在缓冲里搜到旧的 `OK`，就"假成功"；实际新命令可能失败或还没执行。
4. nRF 的 auto-ACK 是**射频链路层**确认（包到了对方的收发器 FIFO），不管对方 MCU 有没有读走、业务有没有执行。应用层 seq+ACK 防的是：① RX FIFO 未读导致的下一次覆盖丢失；② 重发造成的重复执行（seq 去重）；③ 业务层超时（对方死机不读）。两者层次不同，互补。
5. ① **频道错开**（RF_CH 0~125 每节点不同）；② **地址错开**（前 2 字节不同，仍是同一个 PAN）；③ **时分**（主机轮询，节点只在被叫到后发，比如每节点分配时隙）；④ 降低发射功率缩小干扰范围；⑤ 加随机退避（发送前随机退 0~20 ms 再听信道）。
6. Wi-Fi（ESP-01）：功耗高（连接时几十~几百 mA 脉冲，平均在 mA 级），要路由器覆盖且 2.4G，但能直接上云，速率高、交互方便；LoRa：待机可 µA 级、星型几百米到几公里，适合低频小数据上报，但速率极低（几十 bps~几 kbps）、需要网关/集中器、占空比受限。仓库这种"每分钟一条温湿度"用 LoRa 或 NB-IoT 更合适；若仓库内有 Wi-Fi 且要实时查，Wi-Fi 更省事。

</details>
