---
title: SD 卡与 FatFS 文件系统
outline: deep
---

# SD 卡与 FatFS 文件系统

## 学习目标

读完本章，你应该能够：

- 用 SPI 模式驱动 microSD 卡并读写扇区；
- 理解 SD 卡的 CMD 命令流程（初始化到传输模式）；
- 挂载 FatFS 文件系统读写文件；
- 处理最典型的坑：上电初始化失败、写不进、速度慢；
- 设计掉电安全的日志写入策略。

> SPI 基础（CPOL/CPHA、CS 时序）见 [SPI 总线](/peripherals/spi)。

---

## 一、SD 卡两种模式

| 模式 | 总线 | 速度 | 复杂度 | 适用 |
|------|------|------|--------|------|
| **SPI 模式** | 4 线 SPI | 低（几 Mbit/s） | 低 | 日志记录、配置存储，学习首选 |
| **SDIO/SDMMC 模式** | 4/8 线 | 高（几十 Mbit/s） | 高 | 高速采集、文件系统大文件 |

本手册走 SPI 模式（F103 即可，无需 SDIO 外设）。

### 1.1 接线与电平

```
STM32 SPI1        microSD 模块（务必用带电平转换的模块）
  SCK  (PA5)  ──────────► CLK
  MOSI (PA7)  ──────────► CMD
  MISO (PA6)  ◄────────── DO
  CS   (PA4)  ──────────► CS
  3.3V        ──────────► VCC
  GND         ──────────► GND
```

::: danger microSD 卡是 3.3V 器件但脆弱
不要用 5V 直连。买带 3.3V 电平转换 + 卡座的模块，通常已含必要的上拉与保护。裸卡直接接 SPI 容易损坏卡。
:::

---

## 二、SD 卡初始化流程（CMD 序列）

SD 卡初始化有严格顺序，**任何一步错都连不上**：

```
1. CS 拉高，发送 ≥80 个时钟（至少 74 个）
   → 卡进入空闲态（SPI 模式识别）
2. CS 拉低，发 CMD0（GO_IDLE_STATE, 参数 0x000001AA, CRC 0x95）
   → 期待响应 0x01（CRC 错但模式对，正常！）
3. 发 CMD8（SEND_IF_CMD，参数 0x000001AA）
   → 若响应 0x01 是 SD 2.0（V2），响应超时是 SD 1.x/MMC
4. 循环发 ACMD41（先 CMD55 再 ACMD41）直到卡就绪（响应 0x00）
5. 发 CMD16 设块大小为 512
6. 进入传输模式，可以读写
```

::: tip CMD0 的响应 0x01 是正常的
CMD0 的 CRC 在 SPI 模式下被卡忽略，卡会回 0x01（CRC 错误标志）。这不是失败，是**预期行为**。很多人误以为连不上。
:::

### 2.1 寄存器版初始化（F103 SPI1）

::: code-group

```c [寄存器版 · F103]
#include "stm32f103xb.h"

#define CS_LOW()   GPIOA->BSRR = (1U << (4+16))
#define CS_HIGH()  GPIOA->BSRR = (1U << 4)

static uint8_t spi_xfer(uint8_t b)
{
    while (!(SPI1->SR & SPI_SR_TXE)) { }
    SPI1->DR = b;
    while (!(SPI1->SR & SPI_SR_RXNE)) { }
    return (uint8_t)SPI1->DR;
}

static void spi_dummy_clocks(int n)
{
    CS_HIGH();
    while (n--) spi_xfer(0xFF);
}

/* 发命令并等响应；参数含 CRC（CMD0 的 0x95 必须保留）*/
static uint8_t sd_cmd(uint8_t cmd, uint32_t arg)
{
    uint8_t r, c;
    CS_LOW();
    spi_xfer(0x40 | cmd);
    spi_xfer(arg >> 24); spi_xfer(arg >> 16);
    spi_xfer(arg >> 8);  spi_xfer(arg);
    /* 简单 CRC：SD 协议要求 CRC7，只有 CMD0/CMD8 的 CRC 被校验 */
    spi_xfer(0x95);                     /* CMD0/CMD8 用 0x95，其它命令 CRC 被忽略 */
    for (c = 0; c < 10; c++) {
        r = spi_xfer(0xFF);
        if (!(r & 0x80)) break;         /* bit7=1 表示卡未响应 */
    }
    return r;
}

int sd_init(void)
{
    /* 1. SPI 初始化：模式 0，低速（初始化用 200kHz~400kHz，稳定后可提速）*/
    RCC->APB2ENR |= RCC_APB2ENR_SPI1EN | RCC_APB2ENR_IOPAEN;
    GPIOA->CRL &= ~(0xFFFFU);
    GPIOA->CRL |=  (0x0BU << 4)   /* PA5 SCK 复用推挽 */
                |  (0x4U  << 8)   /* PA6 MISO 输入       */
                |  (0x0BU << 12)  /* PA7 MOSI 复用推挽   */
                |  (0x2U  << 16); /* PA4 CS 推挽输出     */
    GPIOA->BSRR = (1U << 4);

    SPI1->CR1 = SPI_CR1_MSTR | (0x7U << 3) | SPI_CR1_SSM | SPI_CR1_SSI; /* BR=/256 */
    SPI1->CR1 |= SPI_CR1_SPE;

    /* 2. ≥74 个时钟 */
    spi_dummy_clocks(100);

    /* 3. CMD0 */
    if ((sd_cmd(0, 0x000001AA) & 0x01) == 0) { /* 有的卡回 0x01 */ }

    /* 4. CMD8 判断版本 */
    uint8_t v2 = ((sd_cmd(8, 0x000001AA) & 0x01) == 0x01);

    /* 5. ACMD41 循环等就绪（最多试若干次）*/
    for (int i = 0; i < 100; i++) {
        sd_cmd(55, 0);
        uint8_t r = sd_cmd(41, v2 ? 0x40000000 : 0);
        if (r == 0x00) break;
        if (i == 99) { CS_HIGH(); return -1; }   /* 卡未就绪 */
    }

    /* 6. 设块大小 512 */
    if (sd_cmd(16, 512) != 0x00) { CS_HIGH(); return -2; }
    CS_HIGH();

    /* 提速：改为 /8 分频（约 9MHz）用于数据传输 */
    SPI1->CR1 &= ~(0x7U << 3);
    SPI1->CR1 |=  (0x2U << 3);
    return 0;
}
```

```c [HAL 版 · F103]
/* 用 CubeMX 配好 SPI1（模式0、软件 NSS），然后：*/
uint8_t tx[6], rx[6];

static uint8_t sd_cmd(SPI_HandleTypeDef *hspi, uint8_t cmd, uint32_t arg, uint8_t crc)
{
    CS_LOW();
    tx[0] = 0x40 | cmd;
    tx[1] = arg >> 24; tx[2] = arg >> 16; tx[3] = arg >> 8; tx[4] = arg;
    tx[5] = crc;
    HAL_SPI_Transmit(hspi, tx, 6, 100);

    uint8_t r;
    HAL_SPI_Receive(hspi, &r, 1, 100);
    for (int i = 0; i < 9 && (r & 0x80); i++) HAL_SPI_Receive(hspi, &r, 1, 100);
    return r;
}
```

:::

::: warning CRC 不能全省略
SD 卡只校验 **CMD0 和 CMD8** 的 CRC（其它命令的 CRC 字节被忽略）。所以 CMD0 必须发 `0x95`、CMD8 必须发 `0x87`。自己算 CRC7 只对这两条有意义。
:::

---

## 三、读写单块（512 字节）

```c
#define SD_BLOCK_SIZE  512

/* 读一个块 */
int sd_read_block(uint32_t addr, uint8_t *buf)
{
    CS_LOW();
    spi_xfer(0x51);                  /* CMD17 READ_SINGLE_BLOCK（有响应 → 0x40|17）*/
    spi_xfer(addr >> 24); spi_xfer(addr >> 16);
    spi_xfer(addr >> 8);  spi_xfer(addr);
    spi_xfer(0xFF);

    uint8_t token;
    for (int i = 0; i < 100; i++) { token = spi_xfer(0xFF); if (token == 0xFE) break; }
    if (token != 0xFE) { CS_HIGH(); return -1; }   /* 数据令牌没等到 */

    for (int i = 0; i < SD_BLOCK_SIZE; i++) buf[i] = spi_xfer(0xFF);
    spi_xfer(0xFF); spi_xfer(0xFF);                /* 忽略 CRC16 */
    CS_HIGH();
    spi_xfer(0xFF);                                /* 释放总线 */
    return 0;
}

/* 写一个块 */
int sd_write_block(uint32_t addr, const uint8_t *buf)
{
    CS_LOW();
    spi_xfer(0x59);                  /* CMD24 WRITE_BLOCK */
    spi_xfer(addr >> 24); spi_xfer(addr >> 16);
    spi_xfer(addr >> 8);  spi_xfer(addr);
    spi_xfer(0xFF);

    spi_xfer(0xFE);                  /* 写数据令牌 */
    for (int i = 0; i < SD_BLOCK_SIZE; i++) spi_xfer(buf[i]);
    spi_xfer(0x00); spi_xfer(0x00);  /* 假 CRC（多数卡不校验）*/

    uint8_t r = spi_xfer(0xFF);      /* 数据响应：0x05 = 接受 */
    if ((r & 0x1F) != 0x05) { CS_HIGH(); return -2; }

    /* 等卡内部写完成（Busy：数据线上拉低时 MISO=0）*/
    for (int i = 0; i < 100000; i++) { if (spi_xfer(0xFF) != 0x00) break; }

    CS_HIGH();
    spi_xfer(0xFF);
    return 0;
}
```

::: warning 写完必须等 Busy
SD 卡接受数据后需要内部编程时间。若不等 Busy 就发下一条命令，**写入会失败或数据丢失**。Busy 判据：MISO 为 0 表示卡忙。
:::

---

## 四、FatFS 挂载与读写

FatFS 是通用 FAT16/FAT32 文件系统模块，只需实现两个底层接口：**diskio**（扇区读写）与 RTC 回调。

### 4.1 实现 ffconf / diskio 接口

```c
/* diskio.c —— FatFS 要求的底层接口，对接上面的 sd_read_block/write_block */
#include "ff.h"
#include "diskio.h"

DRESULT disk_status(BYTE pdrv) { return RES_OK; }

DRESULT disk_initialize(BYTE pdrv)
{
    return (sd_init() == 0) ? RES_OK : RES_ERROR;
}

DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count)
{
    for (UINT i = 0; i < count; i++) {
        if (sd_read_block(sector * 512 + i * 512, buff + i * 512) != 0)
            return RES_ERROR;
    }
    return RES_OK;
}

DRESULT disk_write(BYTE pdrv, const BYTE *buff, LBA_t sector, UINT count)
{
    for (UINT i = 0; i < count; i++) {
        if (sd_write_block(sector * 512 + i * 512, buff + i * 512) != 0)
            return RES_ERROR;
    }
    return RES_OK;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff)
{
    switch (cmd) {
        case CTRL_SYNC:        return RES_OK;
        case GET_SECTOR_SIZE:  *(WORD*)buff  = 512;  return RES_OK;
        case GET_SECTOR_COUNT: *(LBA_t*)buff = 0;    return RES_OK; /* 查 CSD */
        case GET_BLOCK_SIZE:   *(DWORD*)buff = 1;    return RES_OK;
    }
    return RES_PARERR;
}
```

### 4.2 读写文件

```c
FATFS  fs;
FIL    file;

int log_write(const char *line)
{
    /* 挂载 */
    if (f_mount(&fs, "0:", 1) != FR_OK) return -1;

    /* 追加写：FA_WRITE|FA_OPEN_ALWAYS|FA_WRITE_APPEND */
    FRESULT fr = f_open(&file, "/data.log", FA_WRITE | FA_OPEN_ALWAYS | FA_WRITE_APPEND);
    if (fr != FR_OK) { f_mount(NULL, "0:", 0); return -2; }

    UINT bw;
    fr = f_write(&file, line, strlen(line), &bw);
    f_sync(&file);          /* 关键：落盘，避免掉电丢数据 */
    f_close(&file);

    f_mount(NULL, "0:", 0); /* 卸载 */
    return (fr == FR_OK && bw == strlen(line)) ? 0 : -3;
}

int log_read_print(void)
{
    if (f_mount(&fs, "0:", 1) != FR_OK) return -1;
    if (f_open(&file, "/data.log", FA_READ) != FR_OK) { f_mount(NULL,"0:",0); return -2; }

    char buf[128];
    while (f_gets(buf, sizeof(buf), &file)) printf("%s", buf);

    f_close(&file);
    f_mount(NULL, "0:", 0);
    return 0;
}
```

::: tip 频繁挂载/卸载的取舍
每次写都 mount→open→write→close→unmount 最安全但最慢。频繁记录时可以保持挂载，但要定期 `f_sync()`，并在可能掉电的时机之前 `f_mount(NULL,...)` 卸载。
:::

---

## 五、掉电安全策略（重点）

FAT 文件系统**不是掉电安全**的：写入过程中断电可能损坏文件表（FAT 表 / 目录项）甚至整个分区。

### 5.1 推荐做法

| 策略 | 做法 | 说明 |
|------|------|------|
| **及时同步** | 每写完一条记录 `f_sync()` | 保证数据落盘，但慢 |
| **小文件轮转** | 写 `log0.log`~`logN.log` 循环覆盖 | 单文件损坏影响局部 |
| **裸扇区双槽** | 不用文件系统，直接写两个扇区带 magic+CRC | 最可靠，需自己管理 |
| **超级电容/大电容** | 断电后维持几十 ms 完成写 | 简单有效 |
| **写前检测供电** | 用 PVD 中断预警 | 见 [电源管理](/core/power) |

```c
/* 裸扇区双槽日志（最可靠，不依赖文件系统）*/
#define LOG_SECT_A   100
#define LOG_SECT_B   101

typedef struct {
    uint32_t magic;     /* 0xA5A5A5A5 */
    uint32_t seq;       /* 递增序号 */
    uint32_t crc;
    uint8_t  payload[500];
} logrec_t;

int log_append(const uint8_t *data, uint32_t len)
{
    static uint32_t seq = 0;
    logrec_t r;
    r.magic = 0xA5A5A5A5;
    r.seq   = ++seq;
    memcpy(r.payload, data, len);
    r.crc   = crc32((uint8_t*)&r, offsetof(logrec_t, crc) + len);

    uint8_t blk[512];
    memcpy(blk, &r, 512);

    /* 交替写 A/B：任一时刻至少一份完好 */
    uint32_t tgt = (seq & 1) ? LOG_SECT_A : LOG_SECT_B;
    return sd_write_block(tgt * 512, blk);
}
```

---

## 六、性能优化

| 手段 | 效果 | 注意 |
|------|------|------|
| 提高 SPI 分频（初始化慢、传输快） | 数倍提速 | 有些卡不稳，需实测 |
| 用 **多块写**（CMD25 连续写） | 明显提速 | 需要正确结束（发 0xFD 令牌） |
| 缓冲区加大 + DMA | 减少 SPI 往返开销 | 内存要够 |
| 减少 mount/unmount | 减少初始化开销 | 兼顾掉电安全 |
| 选高速卡（Class 10 / UHS） | 卡本身更快 | 老卡写延迟大 |

::: warning SD 卡写延迟尖峰
SD 卡内部磨损均衡会导致**偶发的长延迟**（几十 ms 甚至更长）。实时任务里不能假设"写一个块总是很快"，要么放到低优先级任务，要么用缓冲队列。
:::

---

## 七、调试与排错

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| 初始化失败（CMD0 无响应） | 未给 ≥74 个时钟；CS/接线错 | 先用逻辑分析仪看 SPI 波形 |
| | 供电不稳（卡峰值电流大） | 卡电源加 10µF+100nF |
| CMD8 超时 | 卡是 SD 1.x 或 MMC | 走 1.x 分支流程 |
| ACMD41 一直不就绪 | 未先发 CMD55；电压窗口不对 | 确认支持电压 |
| 读全 0xFF | 命令/地址错、卡未进入传输模式 | 回读 CSD（CMD9）核对 |
| 写返回非 0x05 | 卡忙 / 写保护开关 | 检查卡侧 WP 开关 |
| 写完数据丢失 | 没等 Busy 就发下一条 | 加 Busy 等待 |
| FatFS 挂载失败 | diskio 未返回正确扇区大小 | 检查 GET_SECTOR_SIZE |
| 慢 | SPI 分频太低 / 单块写 | 提频 + CMD25 |

---

## 思考题

1. 为什么初始化必须先给卡 74 个以上时钟？
2. CMD0 返回 0x01 是失败吗？为什么？
3. 写完块为什么必须等 Busy？
4. FAT 文件系统为什么不掉电安全？你有什么补救手段？
5. 为什么实时任务里不应该直接写 SD 卡？

<details>
<summary>参考答案（点击展开）</summary>

1. SPI 模式下卡需要足够时钟才能识别进入 SPI 接口状态，之后才响应命令。不足 74 个时钟 CMD0 就没有响应。
2. 不是失败。SPI 模式卡的 CRC 校验被忽略但状态位会带 CRC 错误标志，0x01 是预期响应。
3. 卡接受数据（响应 0x05）后仍需内部编程时间，此时发新命令会导致写失败或数据丢失。
4. 一次写涉及数据块 + FAT 表 + 目录项的多次写，断电时机可能落在中间，导致元数据不一致。补救：及时 f_sync、双槽裸扇区、电容维持供电、PVD 预警。
5. SD 卡存在偶发的长写延迟（内部磨损均衡），会阻塞高优先级任务；应缓冲后交给低优先级任务处理。

</details>
