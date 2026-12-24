---
title: 以太网：W5500、LAN8720 与 H7 内置 MAC
outline: deep
---

# 以太网：W5500、LAN8720 与 H7 内置 MAC

## 学习目标

读完本章，你应该能够：

- 说清三种"让 STM32 上网"的结构：**SPI 硬件协议栈（W5500）**、**外置 PHY + MCU 内置 MAC（F407/F746/H743）**、**串口网卡模块**；
- 知道 F103 **没有以太网外设**，为什么 W5500 是它最省事的以太网方案；
- 用寄存器版 SPI 完成 W5500 的初始化、开 UDP socket、收发一包数据（不用 LwIP、不用厂商库）；
- 用 HAL 版 + LwIP 跑通 F407 / H743 的 `RMII + LAN8720` 基本流程，并知道 PHY 地址由哪两个引脚决定；
- 排查"网口灯不亮""灯亮但 ping 不通""W5500 读出全 0xFF"等常见问题；
- 估算以太网方案的 BOM 与 RAM 代价。

---

## 一、三条以太网路线

| 方案 | 结构 | MCU 负担 | 能做 TCP/IP 吗 | 代表器件 | 适合 |
|------|------|---------|--------------|---------|------|
| **SPI 硬件协议栈** | 以太网 PHY 与 TCP/IP 全在芯片里，MCU 只走 SPI 读写 socket 寄存器 | 低（CPU 只管收发字节） | ✅ 芯片内置 8 个 socket | **W5500**、W5100S、ENC28J60（老、慢） | F103 / 任何有 SPI 的 MCU |
| **外置 PHY + 内置 MAC** | MCU 内置以太网 MAC；芯片只做模拟收发（RMII/MII） | 高（TCP/IP 跑 LwIP，占 RAM/CPU） | ✅ 软件栈 | **LAN8720A**、LAN8742A、DP83848、KSZ8081 | F407 / F746 / H743 / G4 部分 |
| **串口网卡/模块** | 模块自带 TCP/IP 与协议，MCU 走 UART AT 或透传 | 低 | ✅（模块内） | ESP-01、USR-TCP232、W5500 透传板 | 不想写网络栈的小项目 |

::: warning F103 没有以太网外设
F103 的 RM0008 里根本不存在 `ETH_MAC` 寄存器 —— 只有互连型 F105/F107 才有以太网。所以 F103C8 上做有线以太网**必须外挂**：W5500（SPI）最常用。
F103C8 的 RAM 只有 20 KB，跑 LwIP 很紧（LwIP 的 `MEM_SIZE` 默认 16 KB），这也是选硬件协议栈芯片的重要理由。
:::

### 1.1 结构对比图

```mermaid
graph LR
    subgraph A["方案 A：F103 + W5500（SPI 硬件协议栈）"]
        F1[STM32F103] -->|SPI 4线 + 中断| W["W5500<br/>MAC+PHY+TCP/UDP<br/>8 socket"]
        W -->|差分对 TX/RX| J1[RJ45 + 变压器]
    end
    subgraph B["方案 B：F407/H743 + LAN8720（MCU 内置 MAC）"]
        F2["STM32F4/F7/H7<br/>内置 ETH MAC"] -->|RMII 7线| P["LAN8720<br/>仅 PHY"]
        P -->|差分对| J2[RJ45]
        F2 --- L["LwIP 软件栈<br/>RAM 20~60 KB"]
    end
```

| 选 A 还是 B | 选 A（W5500） | 选 B（内置 MAC） |
|-------------|--------------|------------------|
| 条件 | MCU 无 MAC（F103）；RAM 紧；不想移植 LwIP | MCU 有 ETH（F407/F746/H743）；要吞吐/低延迟 |
| 实测吞吐 | 约 **2~5 Mbit/s**（受 SPI 18 MHz 限制） | 约 **10~40 Mbit/s**（LwIP + 100M 网） |
| 占用 RAM | ~1 KB | LwIP 需 20~60 KB |
| 软件工作量 | 写 ~300 行 socket 驱动 | 移植 LwIP + PHY 驱动 + 内存配置 |
| 特色 | 8 个 socket 硬件并行，不占 CPU | VLAN、硬件校验和卸载、多播过滤 |

---

## 二、W5500 寄存器体系

### 2.1 与 MCU 的接口

```
W5500 引脚                      STM32F103
SCSn  ── CS   ← PA4            |
SCLK  ── SCK  ← PA5            |
MISO  ── MISO → PA6            |
MOSI  ── MOSI ← PA7            |
INTn  ── 中断 → PB0（可选，也可轮询 Sn_IR） |
RSTn  ── 复位 ← PB1（上电拉低几 ms 更稳）  |
3.3V / GND（100nF + 10µF 去耦）  |
TXP/TXN, RXP/RXN ── 网络变压器 ── RJ45
```

### 2.2 SPI 帧：地址 2 字节 + 控制 1 字节 + 数据

```
┌─────────────┬─────────────┬───────────────┬──────────────┐
│ ADDR[15:8]  │ ADDR[7:0]   │ CONTROL       │ DATA ...     │
└─────────────┴─────────────┴───────────────┴──────────────┘
                                  7   6 5 4 3 2   1 0
                                  BSB[4:0]     RWB  OM[1:0]
                                  ↑块选择      ↑0读1写 ↑00=变长
```

**控制字节 = `(BSB << 3) | (RWB << 2) | OM`**（数据手册 v1.0.2 §2.2.2）：

| 字段 | 位 | 含义 |
|------|----|------|
| `BSB[4:0]` | 7:3 | 块选择：`00000` 通用寄存器；socket n 的寄存器 / TX 缓冲 / RX 缓冲分别是 **`4n+1` / `4n+2` / `4n+3`** |
| `RWB` | 2 | `0` = 读，`1` = 写（注意与 nRF24 的"1 读 0 写"相反） |
| `OM[1:0]` | 1:0 | `00` = 变长数据（以 SCSn 上升沿结束，最常用）；`01/10/11` = 固定 1/2/4 字节 |

| BSB 值 | 块 | BSB 值 | 块 |
|--------|----|--------|----|
| `00000` | 通用寄存器（MR、GAR、SIPR…） | `00111` | socket 1 RX 缓冲 |
| `00001` | socket 0 寄存器 | `01001` | socket 2 寄存器 |
| `00010` | socket 0 TX 缓冲 | `01101` | socket 3 寄存器 |
| `00011` | socket 0 RX 缓冲 | … | socket 4~7 同理，`4n+1` 起 |

> 所以回看我第一版写的 `(bsb << 3) | 0x04` 当写没问题，但读用了 `| 0x0C` 是错的（bit2 变成 1 = 写）；socket 块号也不是 `0x08 | n<<5` 而是 `4n+1`。**这些数字一律以下表为准。**

### 2.3 关键寄存器

通用寄存器（BSB = 0）：

| 偏移 | 名称 | 字段 | 说明 |
|------|------|------|------|
| 0x0000 | `MR` | bit7 `RST` 软复位（自清）；bit4 `PB`（ping 阻塞）；bit0 `AI`（地址自动递增） | 写 0x80 复位，等 bit7 回 0 |
| 0x0001~4 | `GAR` | 网关 IP | 如 192.168.1.1 |
| 0x0005~8 | `SUBR` | 子网掩码 | 255.255.255.0 |
| 0x0009~E | `SHAR` | 本机 MAC | 6 字节；同一局域网内必须唯一 |
| 0x000F~12 | `SIPR` | 本机 IP | |
| 0x0015 / 0x0016 | `IR` / `IMR` | 中断标志 / 屏蔽 | bit n = socket n |
| 0x0017 / 0x0018 | `SIR` / `SIMR` | 各 socket 中断汇总 | 读 `SIR` 定位哪个 socket 有事件 |
| 0x002E | `PHYCFGR` | bit7 `RST`(写 0 复位 PHY，之后必须写回 1)；bit6 `OPMD`；bit5:3 `OPMDC`（`111` = 全部能力 + 自协商）；**bit0 `LNK`（1 = 网线已连）**；bit1 `SPD`（1 = 100M）；bit2 `DPX`（1 = 全双工） | 复位默认 `0b10111xxx` |
| 0x0039 | `VERSIONR` | 固定读 **0x04** | **SPI 通没通，先读它** |

Socket n 寄存器（BSB = `4n+1`）：

| 偏移 | 名称 | 说明 |
|------|------|------|
| 0x0000 | `Sn_MR` | 模式：`P[3:0]` = `0001` TCP / `0010` UDP / `0100` MACRAW（仅 socket 0） |
| 0x0001 | `Sn_CR` | 命令：`0x01` OPEN、`0x02` LISTEN、`0x04` CONNECT、`0x08` DISCON、`0x10` CLOSE、`0x20` SEND、`0x40` RECV。**写完自动清零**，自清只代表命令被接收，完成看 `Sn_IR`/`Sn_SR` |
| 0x0002 | `Sn_IR` | 中断：bit0 `CON`、bit1 `DISCON`、bit2 `RECV`、bit3 `TIMEOUT`、bit4 `SEND_OK`；**写 1 清** |
| 0x0003 | `Sn_SR` | 状态：`0x00` CLOSED、`0x13` INIT（TCP 已 OPEN）、`0x14` **LISTEN**、`0x15` SYNSENT、`0x17` **ESTABLISHED**、`0x1C` CLOSE_WAIT、`0x22` **UDP**、`0x42` MACRAW |
| 0x0004~5 | `Sn_PORT` | 源端口（**大端**，先高字节） |
| 0x000C~F | `Sn_DIPR` | 目标 IP（UDP 收包后这里被锁存为**发送方**的 IP） |
| 0x0010~11 | `Sn_DPORT` | 目标端口（UDP 收包后 = 发送方端口） |
| 0x001E / 0x001F | `Sn_RXBUF_SIZE` / `Sn_TXBUF_SIZE` | 该 socket 的缓冲 KB 数（2 KB 为单位，8 个 socket 总和 ≤ 16） |
| 0x0020~21 | `Sn_TX_FSR` | 发送空闲空间（读两次确认没变） |
| 0x0022~23 / 0x0024~25 | `Sn_TX_RD` / `Sn_TX_WR` | 发送缓冲读指针 / 写指针（16 位偏移） |
| 0x0026~27 | `Sn_RX_RSR` | 已收到字节数（读两次确认） |
| 0x0028~29 / 0x002A~2B | `Sn_RX_RD` / `Sn_RX_WR` | 接收缓冲读指针 / 写指针 |

::: warning SPI 写命令后要等 Sn_CR 清零
`Sn_CR` 写入命令后芯片内部执行，**必须等它自动变回 0x00** 才能发下一条命令；然后按命令类型等 `Sn_SR` 到位（OPEN 后 TCP 是 `0x13`、UDP 是 `0x22`，LISTEN 后是 `0x14`，CONNECT 成功后是 `0x17`）。
:::

---

## 三、代码实战（W5500，寄存器版 + HAL 版）

::: code-group

```c [寄存器版 · F103]
/* w5500_reg.c —— 只依赖 spi_xfer()（见 [SPI 章]）和两个 GPIO 宏 */
#include "stm32f1xx.h"

#define W_CS_LOW()   (GPIOA->BRR  = (1U << 4))
#define W_CS_HIGH()  (GPIOA->BSRR = (1U << 4))
#define W_RST_LOW()  (GPIOB->BRR  = (1U << 1))
#define W_RST_HIGH() (GPIOB->BSRR = (1U << 1))

/* 控制字节 = BSB[4:0]<<3 | RWB<<2 | OM[1:0]，RWB: 0=读 1=写，OM=00 变长 */
#define BSB_COMMON     0x00U
#define BSB_SREG(n)    ((uint8_t)((n) * 4U + 1U))    /* socket n 寄存器 */
#define BSB_TXBUF(n)   ((uint8_t)((n) * 4U + 2U))    /* socket n TX 缓冲 */
#define BSB_RXBUF(n)   ((uint8_t)((n) * 4U + 3U))    /* socket n RX 缓冲 */

static void w5500_write(uint16_t off, uint8_t bsb, const uint8_t *d, uint16_t len)
{
    W_CS_LOW();
    spi_xfer((uint8_t)(off >> 8));                /* 地址高字节 */
    spi_xfer((uint8_t)(off & 0xFF));              /* 地址低字节 */
    spi_xfer((uint8_t)((bsb << 3) | 0x04U));      /* RWB=1 写, OM=00 */
    while (len--) spi_xfer(*d++);
    W_CS_HIGH();
}

static void w5500_read(uint16_t off, uint8_t bsb, uint8_t *d, uint16_t len)
{
    W_CS_LOW();
    spi_xfer((uint8_t)(off >> 8));
    spi_xfer((uint8_t)(off & 0xFF));
    spi_xfer((uint8_t)(bsb << 3));                /* RWB=0 读, OM=00 */
    while (len--) *d++ = spi_xfer(0xFF);
    W_CS_HIGH();
}

static void    creg_w8(uint16_t off, uint8_t v) { w5500_write(off, BSB_COMMON, &v, 1); }
static uint8_t creg_r8(uint16_t off)            { uint8_t v; w5500_read(off, BSB_COMMON, &v, 1); return v; }

static void     sreg_w8 (uint8_t s, uint16_t off, uint8_t v) { w5500_write(off, BSB_SREG(s), &v, 1); }
static uint8_t  sreg_r8 (uint8_t s, uint16_t off)            { uint8_t v; w5500_read(off, BSB_SREG(s), &v, 1); return v; }
static uint16_t sreg_r16(uint8_t s, uint16_t off)            /* 16 位寄存器是大端：先高字节 */
{
    uint8_t b[2];
    w5500_read(off, BSB_SREG(s), b, 2);
    return (uint16_t)(((uint16_t)b[0] << 8) | b[1]);
}
static void sreg_w16(uint8_t s, uint16_t off, uint16_t v)
{
    uint8_t b[2] = { (uint8_t)(v >> 8), (uint8_t)v };
    w5500_write(off, BSB_SREG(s), b, 2);
}

/* 返回 0 = 成功；非 0 = 读到的 VERSIONR（应为 0x04，不对说明 SPI/供电/复位有问题） */
uint8_t w5500_init(const uint8_t mac[6], const uint8_t ip[4],
                   const uint8_t sn[4],  const uint8_t gw[4])
{
    W_RST_LOW();  delay_ms(2);  W_RST_HIGH();  delay_ms(2);

    creg_w8(0x0000, 0x80);                        /* MR.RST 软复位 */
    delay_ms(2);
    while (creg_r8(0x0000) & 0x80U) { }           /* 等复位位自清 */

    uint8_t ver = creg_r8(0x0039);                /* VERSIONR 恒为 0x04 */
    if (ver != 0x04U) return ver;

    w5500_write(0x0009, BSB_COMMON, mac, 6);      /* SHAR */
    w5500_write(0x0001, BSB_COMMON, gw, 4);       /* GAR */
    w5500_write(0x0005, BSB_COMMON, sn, 4);       /* SUBR */
    w5500_write(0x000F, BSB_COMMON, ip, 4);       /* SIPR */

    for (uint8_t s = 0; s < 8U; s++) {            /* 每个 socket 2 KB（总和 16 KB） */
        sreg_w8(s, 0x001E, 2);                    /* Sn_RXBUF_SIZE (KB) */
        sreg_w8(s, 0x001F, 2);                    /* Sn_TXBUF_SIZE (KB) */
    }
    creg_w8(0x002E, 0xB8);                        /* PHYCFGR: RST=1, OPMDC=111 自协商 */
    return 0;
}

/* 打开 socket 0 为 UDP，本地端口 port */
int udp_open(uint16_t port)
{
    sreg_w8(0, 0x0000, 0x02);                     /* Sn_MR = UDP */
    sreg_w16(0, 0x0004, port);                    /* Sn_PORT */
    sreg_w8(0, 0x0001, 0x01);                     /* Sn_CR = OPEN */
    while (sreg_r8(0, 0x0001) != 0) { }           /* 等命令自清 */

    uint32_t t0 = millis();
    while (sreg_r8(0, 0x0003) != 0x22U) {         /* 等 Sn_SR == SOCK_UDP */
        if ((millis() - t0) > 50U) return -1;
    }
    return 0;
}

/* 发一包 UDP；ip/port 是目的地址 */
int udp_sendto(const uint8_t ip[4], uint16_t port, const uint8_t *data, uint16_t len)
{
    if (len > 1472U) len = 1472U;                 /* MTU 1500 − IP 20 − UDP 8 */

    uint32_t t0 = millis();
    while (sreg_r16(0, 0x0020) < len) {           /* Sn_TX_FSR >= len 才有空间 */
        if ((millis() - t0) > 100U) return -1;
    }

    uint16_t ptr = sreg_r16(0, 0x0024);           /* Sn_TX_WR：当前写指针 */
    w5500_write(ptr, BSB_TXBUF(0), data, len);    /* 数据写进 TX 缓冲的 ptr 处 */
    sreg_w16(0, 0x0024, (uint16_t)(ptr + len));   /* 推进 Sn_TX_WR */

    w5500_write(0x000C, BSB_SREG(0), ip, 4);      /* Sn_DIPR 目的 IP */
    sreg_w16(0, 0x0010, port);                    /* Sn_DPORT 目的端口 */

    sreg_w8(0, 0x0001, 0x20);                     /* Sn_CR = SEND */
    while (sreg_r8(0, 0x0001) != 0) { }

    t0 = millis();                                /* 等 SEND_OK(bit4) 或 TIMEOUT(bit3) */
    while (!(sreg_r8(0, 0x0002) & 0x18U)) {
        if ((millis() - t0) > 100U) return -2;
    }
    sreg_w8(0, 0x0002, 0x18);                     /* 写 1 清标志 */
    return 0;
}

/* 收一包 UDP；返回字节数，*from_ip/*from_port 为发送方地址（收包后芯片锁存在 Sn_DIPR/DPORT） */
int udp_recv(uint8_t *buf, uint16_t cap, uint8_t from_ip[4], uint16_t *from_port)
{
    uint16_t r1 = sreg_r16(0, 0x0026);            /* Sn_RX_RSR 读两次确认稳定 */
    uint16_t r2 = sreg_r16(0, 0x0026);
    if (r1 != r2 || r1 == 0) return 0;

    uint16_t len = (r1 > cap) ? cap : r1;
    uint16_t ptr = sreg_r16(0, 0x0028);           /* Sn_RX_RD */
    w5500_read(ptr, BSB_RXBUF(0), buf, len);

    w5500_read(0x000C, BSB_SREG(0), from_ip, 4);  /* 发送方 IP（收包后锁存） */
    *from_port = sreg_r16(0, 0x0010);             /* 发送方端口 */

    sreg_w16(0, 0x0028, (uint16_t)(ptr + len));   /* 推进 Sn_RX_RD */
    sreg_w8(0, 0x0001, 0x40);                     /* Sn_CR = RECV：提交读取 */
    while (sreg_r8(0, 0x0001) != 0) { }
    return (int)len;
}
```

```c [HAL 版 · F103]
/* 用 HAL 写同一套寄存器访问（CS=PA4，RST=PB1 已在 CubeMX 配成推挽输出） */
extern SPI_HandleTypeDef hspi1;

static void w5500_write(uint16_t off, uint8_t bsb, const uint8_t *d, uint16_t len)
{
    uint8_t hdr[3] = { (uint8_t)(off >> 8), (uint8_t)off, (uint8_t)((bsb << 3) | 0x04U) };
    HAL_GPIO_WritePin(GPIOA, GPIO_PIN_4, GPIO_PIN_RESET);
    HAL_SPI_Transmit(&hspi1, hdr, 3, 10);
    HAL_SPI_Transmit(&hspi1, (uint8_t *)d, len, 100);
    HAL_GPIO_WritePin(GPIOA, GPIO_PIN_4, GPIO_PIN_SET);
}

static void w5500_read(uint16_t off, uint8_t bsb, uint8_t *d, uint16_t len)
{
    uint8_t hdr[3] = { (uint8_t)(off >> 8), (uint8_t)off, (uint8_t)(bsb << 3) };  /* RWB=0 读 */
    HAL_GPIO_WritePin(GPIOA, GPIO_PIN_4, GPIO_PIN_RESET);
    HAL_SPI_Transmit(&hspi1, hdr, 3, 10);
    HAL_SPI_Receive(&hspi1, d, len, 100);         /* 读阶段 MISO 是数据，用 Receive 即可 */
    HAL_GPIO_WritePin(GPIOA, GPIO_PIN_4, GPIO_PIN_SET);
}

/* 短包（≤ 4 字节）想一次 TransmitReceive 也行；但长缓冲用上面"先发头、再 Receive"更省 RAM。
 * 常用写法：creg_r8 / sreg_w8 与寄存器版完全相同；README 里说明了含 W5500 时 SPI 先降到 14 MHz 以下。 */
```

:::

::: tip 调试第一步永远是读 VERSIONR
`w5500_init()` 失败时返回的不是 0 而是读到的 `VERSIONR` 值（常见 `0xFF` 或 `0x00`）。所以串口把返回值打出来，立刻能区分：
`0xFF` → MISO 一直高（没接/没供电/CS 没拉低）；`0x00` → MISO 一直低或 SPI 没出时钟；`0x04` → 通了。
:::

---

## 四、同一件事的 HAL/LwIP 侧：F407 / H743 内置 MAC + LAN8720

### 4.1 RMII 接线（比 MII 少 9 根线，板子上通常这样接）

| 信号 | F407（举例） | 说明 |
|------|-------------|------|
| `RMII_REF_CLK` | PA1 | 50 MHz 参考时钟（常由 PHY 的 REF_CLK 引脚输出给 MCU） |
| `RMII_MDIO` | PA2 | 管理接口数据（**需要 1.5~2.2 kΩ 上拉到 3.3V**） |
| `RMII_MDC` | PC1 | 管理接口时钟（≤ 2.5 MHz） |
| `RMII_CRS_DV` | PA7 | 载波/数据有效 |
| `RMII_RXD0/RXD1` | PC4/PC5 | 收数据 |
| `RMII_TX_EN` | PB11 | 发送使能 |
| `RMII_TXD0/TXD1` | PB12/PB13 | 发数据 |

### 4.2 LAN8720A 的两个"strap"决定

| 决定 | 怎么定 |
|------|--------|
| **PHY 地址**（5 位） | 上电时 `PHYAD0` 引脚电平被采样（芯片内部有下拉，所以悬空 = 地址 0）。板上一般接 GND → **地址 0**；接 3.3V → 地址 1。验证：`HAL_ETH_ReadPHYRegister(&heth, 0, 0x02)` 读到的 ID1 应为 `0x0007`，ID2 应为 `0xC0F1`（LAN8720A）或 `0xC130/0xC131`（LAN8742A，两者引脚兼容但 ID 不同）。 |
| **REF_CLK** | LAN8720A 需要 25 MHz（晶振，或 MCU 的 MCO1/PA8 输出）。若用 PHY 输出 50 MHz 给 MCU 的 `REF_CLK`，PHY 必须收到稳定 25 MHz —— **从 HSI 分频出来的 MCO 精度不够**（HSI ±1%，以太网要求 ≤50 ppm），要用 HSE 晶振。 |

### 4.3 LwIP 配置里最容易搞错的四个数（F407）

```c
/* lwipopts.h —— 只列出会直接导致"不工作"的项 */
#define NO_SYS              0        /* 裸机设为 1；配合 FreeRTOS 设 0 */
#define MEM_SIZE            (16 * 1024)
#define MEMP_NUM_PBUF       8
#define MEMP_NUM_TCP_PCB    8
#define TCP_MSS             1460
#define TCP_SND_BUF         (4 * TCP_MSS)   /* ★ 小于 MSS → tcp_write 一次只收几百字节，大包发不出去 */
#define TCP_WND             (4 * TCP_MSS)   /* ★ 太小 → 对端窗口 0，吞吐极低 */
#define ETH_RX_DESC_CNT     4               /* 与 CubeMX 的 ETH 配置一致；太少 → 高负载丢包 */
#define ETH_TX_DESC_CNT     4
```

| 现象 | 多半是 |
|------|--------|
| `HAL_ETH_Init` 失败 | PHY ID 读不到 → 地址不对 / MDC-MDIO 没上拉 / PHY 没复位 / 25 MHz 没起振 |
| ping 不通但 PHY LINK 亮 | 没调用 `netif_add`/`ethernetif_init`、IP 与 PC 不同网段、`MEM_SIZE` 太小、没开 ICMP |
| ping 通、TCP 连接卡住 | `TCP_SND_BUF/WND` 太小、`tcp_write` 后没 `tcp_output`、PC 防火墙 |
| 大文件传到一半停住 | 没在 `tcp_sent` 回调里释放/重用 pbuf，或没重新 `tcp_output` |
| H7 通一会儿丢包 | D-Cache 与 DMA 描述符/缓冲不一致（见 [Cache/MPU](/core/cache-mpu)）：发送前 `SCB_CleanDCache_by_Addr`，接收前 `SCB_InvalidateDCache_by_Addr` |

---

## 五、系列差异表与选型

| 项目 | F103 | F407 | H743 |
|------|------|------|------|
| 内置以太网 MAC | ❌ | ✅ 10/100 M（部分型号无，如 F401） | ✅ 10/100 M（RMII） |
| 外置 PHY 接口 | 只能 SPI 网卡（W5500/ENC28J60） | RMII / MII | RMII / MII |
| SPI 时钟上限 | SPI1 18 MHz → W5500 吞吐 2~5 Mbit/s | 42 MHz | 更高 |
| RAM 跑 LwIP | ❌ 20 KB 不够 | ✅ 128 KB（常配 16~32 KB 给 LwIP） | ✅ 1 MB（含 D2 域） |
| 硬件校验和 / 多播过滤 | W5500 芯片内 | MAC 内 | MAC 内 |
| 推荐路线 | **W5500（SPI）** | LAN8720A + LwIP（或 W5500） | LAN8720A/LAN8742A + LwIP |

::: tip 选型建议
- **F103 项目要网口**：W5500。别折腾 ENC28J60（SPI 慢、寄存器更古怪、已不推荐新设计）。
- **只是要"把数据发出去"**：ESP-01S 串口模块更便宜，别用网口（见 [无线通信](/practice/wireless)）。
- **要稳定 ping、多连接、跑 MQTT/Modbus TCP**：F407 + LAN8720A 更从容（RAM 是硬门槛）。
:::

---

## 六、调试与排错

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| 网口灯全灭 | RJ45/变压器虚焊；PHY 供电或复位；网线 | 先量 PHY 的 3.3 V 与 nRST；换网线；示波器看 TXP/TXN |
| 灯亮但 ping 不通 | IP 不同网段 / 网关错 / MAC 冲突 | 用 Wireshark 抓包看 ARP 有没有发出；`ipconfig` 对网段 |
| W5500 `VERSIONR` 读回 0xFF | SPI 没通、CS 没拉低、供电不足 | 示波器看 SCSn 在帧内是否为低、SCLK 是否有 16+ 个脉冲 |
| W5500 `VERSIONR` 读回 0x00 | MISO 被拉死 / MOSI-MISO 接反 / SPI 模式不对 | 换 CPOL=0 CPHA=0、MSB first；万用表量 MISO 对地阻值 |
| `Sn_CR` 一直不为 0 | SPI 时序太快、CS 在帧间没拉高、RST 释放时间不够 | SPI 降到 10~14 MHz；确认每帧 `CS 高→低→高`；上电后延 ≥ 1 ms 再访问 |
| UDP 发成功但对方收不到 | 目的 IP/端口写反（大端）；防火墙 | 抓包确认目的地址；确认 `Sn_DPORT` 是 [高字节, 低字节] |
| 收到数据总是旧的 | 读完没更新 `Sn_RX_RD` 或没发 `RECV` | 核对 `udp_recv` 里"推进指针 → Sn_CR=RECV → 等自清"三步 |
| 收到数据长度跟发送的不一致 | 没按 `Sn_RX_RSR` 实际值读，或读时没重读两次确认 | `RX_RSR` 读两次相等再用；`len = min(RSR, cap)` |
| F407 LwIP 开机要等 5 s 才工作 | 开了 DHCP 但网络里没有 DHCP 服务器 | 改静态 IP（`NETINFO_STATIC`）或等 `dhcp_supplied_address` |
| RMII 偶发不通 / 长时间丢包 | REF_CLK 用了 HSI 分频、走线太长、MDIO 缺上拉 | 换 HSE/PHY 的 50 MHz 输出；MDIO 上拉 2.2 kΩ；缩短走线 |

---

## 思考题

1. 为什么 F103C8 上跑 LwIP 不现实？从 RAM、外设两方面说。
2. W5500 的 SPI 帧为什么是"地址高 + 地址低 + 控制 + 数据"？控制字节里 BSB、RWB、OM 各占哪几位？
3. socket 5 的寄存器块 BSB 值是多少？TX 缓冲、RX 缓冲呢？
4. `Sn_SR` 的 LISTEN、ESTABLISHED、UDP 分别是多少？写代码时哪个时刻该等哪个值？
5. 两台设备都配成 `192.168.1.177` 会怎样？为什么现象是"时通时不通"？
6. 什么情况下应该用 ESP-01 串口模块而不是 W5500？

<details>
<summary>参考答案（点击展开）</summary>

1. F103C8 只有 **20 KB SRAM**。LwIP 哪怕关掉 DHCP/多连接，`MEM_SIZE` + pbuf + PCB + 各层头部也要 15 KB 以上，再加上应用缓冲、栈、HAL 缓冲区就爆了。而且 F103 **没有以太网 MAC**（只有 F105/F107 互连型才有），还得外挂 PHY，不如直接用 W5500（SPI 硬件协议栈）——整个 TCP/IP 在芯片里，MCU 侧只占 ~1 KB RAM。
2. W5500 把 16 位偏移地址和"读/写 + 块选择 + 操作模式"打包进 SPI 帧，4 根线就能访问全部寄存器与收发缓冲。控制字节：bit7:3 = BSB[4:0]，bit2 = RWB（0 读 1 写），bit1:0 = OM[1:0]（00 = 变长，以 SCSn 结束）。
3. `4n+1`、`4n+2`、`4n+3`：n=5 → 寄存器 `0b10101`（21），TX `0b10110`（22），RX `0b10111`（23）。
4. LISTEN = `0x14`，ESTABLISHED = `0x17`，UDP = `0x22`（INIT = `0x13`、CLOSE_WAIT = `0x1C`）。TCP 服务器：OPEN 后等 `0x13`，发 LISTEN 后等 `0x14`，收到连接后芯片自己变 `0x17`；TCP 客户端：OPEN 后等 `0x13`，发 CONNECT 后等 `0x17`；UDP：OPEN 后等 `0x22`。
5. IP 冲突。两台机器同时应答 ARP 时，交换机会把请求广播给两者，都回"192.168.1.177 是我的 MAC"；PC 的 ARP 表在两者间来回改写，于是有的包到 A、有的到 B，表现为时通时不通，且 TCP 会大量重传/断开。
6. 只要"偶尔上报一条数据"、不要求稳定 ping/多连接、成本敏感、且能接受 AT 命令调试的：ESP-01（约 ¥10，串口 2 根线，MCU 工作量小）比 W5500（¥15~25 + 4 根 SPI + 变压器/网口座）便宜且接线简单。但若需要稳定多连接、Modbus TCP 服务器、工业现场有线网络，还是网口方案。

</details>
