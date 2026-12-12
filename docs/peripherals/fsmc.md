---
title: FSMC/FMC 与外部存储器
outline: deep
---

# FSMC/FMC 与外部存储器

## 学习目标

读完本章，你应该能够：

- 说清 FSMC（F1/F4）和 FMC（F7/H7）的区别；
- 理解外部存储器的地址映射；
- 根据 SRAM 数据手册计算时序参数；
- 挂载一片 SRAM 并直接读写；
- 用 FSMC 驱动 8080 并口 LCD；
- 了解 H7 的 SDRAM 配置。

---

## 一、为什么需要外部存储器

芯片内部 Flash/SRAM 有限（F103C8 只有 20KB RAM）。某些应用（GUI 显存、大缓存、代码扩容）需要挂**外部存储器**：

- SRAM / PSRAM（并行快速 RAM）；
- NOR Flash（代码/数据）；
- SDRAM（大容量，F4/H7 支持）；
- LCD（8080 并口屏，当作"外部设备"挂在总线上）。

## 二、FSMC vs FMC

| 项目 | FSMC（F1/F4） | FMC（F7/H7） |
|------|--------------|-------------|
| 名称 | Flexible Static Memory Controller | Flexible Memory Controller（改名+增强） |
| SDRAM 支持 | F4 部分型号有 | H7 支持 SDRAM 控制器 |
| 映射 | 4 个片选区（NOR/SRAM） | 更多区域 |

## 三、地址映射

FSMC 把外部存储器映射到 CPU 地址空间，用**内存指针**直接访问：

```
0x60000000  Bank1 片选 NE1（NOR/PSRAM/SRAM）
0x64000000  Bank1 片选 NE2
0x68000000  Bank1 片选 NE3
0x6C000000  Bank1 片选 NE4
0x70000000  Bank2 NAND
0x80000000  Bank3 NAND
0x90000000  Bank4 PC Card
```

**例**：SRAM 挂在 NE1，则 `*(uint16_t*)0x60000000` 访问 SRAM 第一个字。

## 四、SRAM 时序参数精讲

读/写 SRAM 需满足建立/保持时间。FSMC 用 `ADDSET`（地址建立）和 `DATASET`（数据建立）两个参数控制：

```
建立时间 ADDSET + 保持时间 = 满足 SRAM 的 tRC/tDW/tAA
```

根据 SRAM 数据手册时序图，用 `DATASET = 需要的建立时间 / HCLK - 1` 计算（需试调）。

> 时序太紧 → 读错数据（随机错）；太松 → 速度慢。一般从"稍大"开始调试，再收紧。

## 五、寄存器精讲

| 寄存器 | 作用 |
|--------|------|
| `BCR1` | 片选 1 控制（存储器类型、位宽、使能） |
| `BTR1` | 片选 1 时序（ADDSET/DATASET） |
| `BWTR1` | 写时序 |

## 六、代码实战：挂载 SRAM

### 6.1 配置并直接读写

::: code-group

```c [寄存器版 · F103]
#include "stm32f103xb.h"

void FSMC_SRAM_Init(void)
{
    RCC->AHBENR |= RCC_AHBENR_FSMCEN;   /* 使能 FSMC */
    RCC->APB2ENR |= RCC_APB2ENR_IOPDEN | RCC_APB2ENR_IOPEEN;  /* PD/PE 接 SRAM */

    /* PD0-15, PE0-15 配置为复用（GPIO 模式 10）*/
    /* 简写：全部 PD/PE 设复用推挽 */
    GPIOD->CRL = 0xBBBBBBBB;
    GPIOD->CRH = 0xBBBBBBBB;
    GPIOE->CRL = 0xBBBBBBBB;
    GPIOE->CRH = 0xBBBBBBBB;

    /* 片选 NE1，16 位 SRAM
       BCR(BTCR[0]) 关键位：MBKEN=bit12, WREN=bit11, MWID[10:9]=01(16位), MTYP[5:4]=10(SRAM) */
    FSMC_Bank1->BTCR[0] = (1U << 12)          /* MBKEN 使能 NE1 */
                        | (1U << 11)          /* WREN   允许写 */
                        | (1U << 9)           /* MWID = 01 → 16 位数据总线 */
                        | (2U << 4);          /* MTYP = 10 → SRAM（无寻址模式）*/

    /* BTR(BTCR[1])：非扩展模式下读写共用这一组时序
       ADDSET[3:0] = 建立时间（HCLK 周期数），DATAST[11:8] = 数据时间 */
    FSMC_Bank1->BTCR[1] = (3U << 0)           /* ADDSET=3 */
                        | (3U << 8);          /* DATASET=3 */
    /* 片选由 FSMC_NE1 引脚自动控制，不需要软件干预 */
}

void sram_write(uint32_t offset, uint16_t val)
{
    *(volatile uint16_t*)(0x60000000 + offset) = val;
}
uint16_t sram_read(uint32_t offset)
{
    return *(volatile uint16_t*)(0x60000000 + offset);
}
```

```c [HAL 版 · F103]
SRAM_HandleTypeDef hsram;
FMC_SDRAM_CommandTypeDef cmd; /* F4/F7 用，F1 无 SDRAM */

SRAM_InitTypeDef init;
init.Controller = FSMC_Bank1_NORSRAM1;
init.MemoryType = FSMC_MEMORY_TYPE_SRAM;
init.DataAddressMux = FSMC_DATA_ADDRESS_MUX_DISABLE;
init.MemoryDataWidth = FSMC_NORSRAM_MEM_BUS_WIDTH_16;
init.WriteOperation = FSMC_WRITE_OPERATION_ENABLE;
init.NSBank = FSMC_NORSRAM_BANK1;
init.ExtendedMode = FSMC_EXTENDED_MODE_DISABLE;
HAL_SRAM_Init(&hsram, &init, &timing);
```

:::

> **F1 与 F4 都用 `FSMC_Bank1->BTCR[]`**（寄存器基本相同，F4 多了 NAND 的 ECC 等位）；**F7 / H7 才改名为 `FMC_Bank1->BTCR[]`**，并新增 SDRAM 支持。从 F4 迁到 H7 时最常见的一步就是全局把 `FSMC_` 前缀换成 `FMC_`。

### 6.2 时序参数怎么算（以 IS62WV51216 为例）

该 SRAM 数据手册给的最小读取时间 **tAVQV = 15 ns**（地址有效到数据有效）。

```
F103: HCLK = 72 MHz → 1 个 HCLK 周期 = 13.9 ns
   需要覆盖 15 ns → ADDSET + DATAST ≥ 2（2×13.9 = 27.8 ns，留裕量）
   工程上先设 ADDSET=1, DATAST=1 试；不稳就升到 2/2、3/3

F407: HCLK = 168 MHz → 1 周期 = 6.0 ns
   15 ns → 至少 3 个周期 → ADDSET+DATAST ≥ 3

换算规则：总访问时间 ≈ (ADDSET + 1) + DATAST 个 HCLK 周期（非扩展模式）
```

::: tip 保守起步再往下调
先设一个宽松值（F103 用 ADDSET=3/DATAST=3）确认功能正确，再逐级减小，每减一级都跑"写图案回读 + 高速循环读写压力测试"确认。**调时序必须配套可靠性测试**，否则会得到"跑一会儿才错"的隐蔽 bug。
:::

::: warning 扩展模式（Extended Mode）
`EXTMODE=1` 时 BTCR[1] 管**写**时序、BTCR[3] 管**读**时序（可分别设不同值）。读可以快、写要慢的存储器（部分 NOR/PSRAM）才需要。用错 bank 索引是最常见的笔误——EXTMODE=0 时 BTCR[3] 完全不起作用。
:::

## 七、用 FSMC 驱动 8080 并口 LCD

很多 TFT 屏（如 ILI9341）用 8080 并口：地址线/数据线接 FSMC，把"数据/命令"用一根地址线（如 A16）区分。

```c
/* LCD 基地址 0x60000000，A16 选择数据/命令：
   写命令时 RS=0（地址 A16=0）
   写数据时 RS=1（地址 A16=1）*/
#define LCD_CMD   (*(volatile uint16_t*)0x60000000)
#define LCD_DATA  (*(volatile uint16_t*)0x60020000)   /* A16=1 */

void lcd_write_cmd(uint16_t cmd)   { LCD_CMD  = cmd; }
void lcd_write_data(uint16_t data) { LCD_DATA = data; }
```

> 用 FSMC 驱动 LCD，CPU 只需一条写指令就完成"地址建立+数据输出"，速度远快于 GPIO 模拟 8080 时序。

### 7.1 完整的 LCD 写寄存器 / 写像素函数（ILI9341）

```c
/* ILI9341 通过 8080 并口：A16 = RS（命令/数据）*/
#define LCD_BASE      0x60000000U
#define LCD_CMD       (*(volatile uint16_t*)(LCD_BASE))            /* A16=0 */
#define LCD_DATA      (*(volatile uint16_t*)(LCD_BASE + 0x20000U))  /* A16=1 */

void lcd_cmd(uint8_t c)               { LCD_CMD  = c; }
void lcd_data8(uint8_t d)             { LCD_DATA = d; }
void lcd_data16(uint16_t d)           { LCD_DATA = d; }

/* 写一个寄存器序列（参数个数可变）*/
void lcd_write_cmd_args(uint8_t cmd, const uint8_t *args, uint8_t n)
{
    lcd_cmd(cmd);
    for (uint8_t i = 0; i < n; i++) lcd_data8(args[i]);
}

/* 设置绘制窗口，然后连续填充颜色 */
void lcd_fill_rect(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1, uint16_t color)
{
    uint8_t cas[4] = { (uint8_t)(x0>>8), (uint8_t)x0, (uint8_t)(x1>>8), (uint8_t)x1 };
    lcd_write_cmd_args(0x2A, cas, 4);          /* CASET */

    uint8_t ras[4] = { (uint8_t)(y0>>8), (uint8_t)y0, (uint8_t)(y1>>8), (uint8_t)y1 };
    lcd_write_cmd_args(0x2B, ras, 4);          /* RASET */

    lcd_cmd(0x2C);                              /* RAMWR */
    uint32_t pixels = (uint32_t)(x1-x0+1) * (y1-y0+1);
    volatile uint16_t *port = &LCD_DATA;
    for (uint32_t i = 0; i < pixels; i++) *port = color;   /* 连续写，硬件自动产生 WR 脉冲 */
}
```

### 7.2 速度实测参考（数量级）

同一块 320×240 屏全屏刷一色：

| 驱动方式 | 大致耗时 | 说明 |
|----------|---------|------|
| GPIO 软件模拟 8080 | 30~80 ms | 每字节十几条指令 + 手动延时 |
| SPI（18 MHz，16 bit/像素） | 20~40 ms | 一个像素要 2 次 SPI 传输 + RS 切换 |
| **FSMC/FMC 8080（16 bit，4 套时序约 10 ns 级）** | **2~5 ms** | 连续写，硬件流水 |

::: tip 全屏刷色的正确姿势
不要一个像素一次 `lcd_fill_rect`。窗口设好之后**连续写 240×320 次数据端口**（上面的 `*port = color` 循环）。很多人误以为 FSMC 慢，实际是每次重设窗口命令把时间吃掉了。
:::

---

## 八、挂载并行 NOR Flash

FSMC 也能挂载并行 NOR Flash（如 IS25LP/W25Q 的并行型号、S29GL），把 Flash 当"只读数组"用：

```c
/* NOR 挂 NE1，16 位宽：读 = 直接指针读；写 = 需要先发厂商命令序列 */
#define NOR_BASE   (*(volatile uint16_t*)0x60000000)

/* 读 JEDEC ID（S29GL 系列：三个不同地址读三次）*/
uint16_t id1 = *(volatile uint16_t*)0x60000554;
uint16_t id2 = *(volatile uint16_t*)0x60000556;
uint16_t id3 = *(volatile uint16_t*)0x60000558;

/* 写/擦除必须按芯片手册发命令序列（地址→数据交替写入）*/
void nor_erase_sector(uint32_t addr)
{
    *(volatile uint16_t*)(0x60000000 + 0x55AA) = 0xAA;   /* 典型 unlock 序列 */
    *(volatile uint16_t*)(0x60000000 + 0x5555) = 0x55;
    *(volatile uint16_t*)(0x60000000 + 0x55AA) = 0x80;   /* erase setup */
    *(volatile uint16_t*)(0x60000000 + 0x55AA) = 0xAA;
    *(volatile uint16_t*)(0x60000000 + 0x5555) = 0x55;
    *(volatile uint16_t*)(0x60000000 + addr)     = 0x30;  /* erase confirm */
    /* 轮询该地址直到读出的 bit D7 = 1（完成）*/
    while ((*(volatile uint16_t*)(0x60000000 + addr) & 0x80) == 0) { }
}
```

::: warning NOR 写入不是"直接写内存"
NOR Flash 的编程/擦除要走**厂商命令序列 + 状态轮询**，直接 `*ptr = value` 无效（或只在已擦区域部分生效）。序列必须查该颗 NOR 的手册，不同厂商完全不同。
:::

::: tip NOR vs 内部 Flash 的取舍
| 需求 | 选择 |
|------|------|
| 存大量只读资源（字库、图片、音频表） | 外部 NOR / QSPI，指针直读最省事 |
| 频繁小量写日志 | 内部 Flash 或 FRAM |
| 大容量可擦写 | 并行 NOR（贵）或 SPI NAND（需文件系统） |
:::

---

## 九、H7 的 FMC：SDRAM 完整配置

H7 的 FMC 支持 SDRAM、NOR、NAND（带 ECC）、SRAM 异步。SDRAM 是这里最复杂的一块。

### 9.1 配置要素

| 要素 | 含义 | 常见错误 |
|------|------|---------|
| `FMC_SDRAMDeviceConfig` | 列数/行数/数据宽度/行内 bank 数/CAS 延迟 | 与实物芯片参数不一致 → 读写错位 |
| `FMC_SDRAMTimings` | LDTR / EXITMR / TATRC / TATRC2 / TRCD / TRP / TWR / TRC | 单位是**内存时钟周期**，需按 FMC 时钟频率换算 |
| Init command（MODE 寄存器） | 突发长度、突发类型、CAS 延迟、写突发 | CAS 写错 → 数据全乱 |
| 刷新计数器 | `SDCR[11:0]` = `(SDRAM 行数 / 刷新间隔)` | 太小浪费带宽，太大数据丢失 |
| 时钟 | H7 的 SDRAM 时钟常 108~168 MHz（受 PLL 与 FMC 时钟域限制） | 超芯片规格 → 不稳 |

### 9.2 刷新计数器计算（最常被跳过的一步）

```
IS42S16000G：16M 位 = 4M 字节，16384 行（14 位行地址），8192 刷新周期 / 64 ms

刷新计数 = 行数 / (刷新周期数每 ms × 64 ms)... 标准算法：
   刷新周期 = 64 ms / 8192 = 7.8125 µs
   FMC 时钟 168 MHz → 每 µs 168 个周期
   计数值 = 7.8125 µs × 168 MHz ≈ 1312.5 → 取 1313
   （注意 FMC 内部还有 +20 周期开销，CubeMX 会算，手动要加）
```

::: warning 刷新计数器错了的表现
- 设太小：刷新过频，带宽被吃，性能明显下降；
- 设太大：数据保持不住，运行几秒后**随机数据丢失**，症状极难定位到刷新。
:::

### 9.3 SDRAM 访问与 Cache

SDRAM 经 AXI 总线，**默认是可缓存的**。若你的 SDRAM 区域被 DMA 使用，同样需要 non-cacheable 或 Clean/Invalidate 处理（见 [Cache、MPU](/core/cache-mpu)）。

::: tip SDRAM 常用来放什么
- 大帧缓冲（LCD 240×320×2 = 150 KB，内部 RAM 放不下）；
- 大日志缓冲、FFT 工作区；
- 把**不缓存的关键 DMA 缓冲**放内部 RAM，SDRAM 放可缓存的大数据，是常见分工。
:::

---

## 十、FSMC / FMC 差异对照

| 项目 | F1 FSMC | F4 FSMC | F7/H7 FMC |
|------|---------|---------|-----------|
| Bank1（NOR/SRAM） | ✅ | ✅ | ✅ |
| Bank2/3 NAND | ✅ | ✅（带 ECC） | ✅ |
| SDRAM | ❌ | ❌ | ✅ |
| 寄存器名前缀 | `FSMC_Bank1->BTCR[]` | `FSMC_Bank1->BTCR[]` | `FMC_Bank1->BTCR[]` |
| 数据宽度 | 8/16 | 8/16 | 8/16/32（部分型号） |
| 时钟上限 | HCLK ≤72 MHz | HCLK ≤168 MHz | 独立时钟域（可更高） |
| 时序参数名 | ADDSET/DATASET | ADDSET/DATASET | ADDSET/DATASET + BUSTURN 等 |

---

## 十一、调试与排错

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| 读到全 0xFFFF | 片选没使能 / 时序太紧 | 检查 BCR 使能、放宽 DATASET |
| 读到全 0x0000 | 数据线/位宽配置错 | 核对 8/16 位、引脚连接 |
| 随机读错 | 时序不足 | 增加 ADDSET/DATASET |
| 偶尔死机 | 总线冲突/布线 | 示波器看读写脉冲 |
| 只在高速错 | HCLK 高时序没跟上 | 按 HCLK 重算时序 |
| 读出的数据是"地址的函数"（规律性错） | 地址线/数据线接错或交叉 | 写递增图案回读，逐位对照接线表 |
| 只有低 8 位有效 | 16 位宽配置错（DB[15:8] 未接或未配 MWID） | 核对 BCR 的 MWID 与实接线 |
| LCD 颜色错位/花屏 | A16(RS) 未参与寻址，或地址偏移算错 | 单独测命令与数据写入；确认偏移 = A16 对应位权 |
| LCD 全白/无显示 | 复位线未拉、背光未供电 | 先确认硬件，再查 FSMC |
| 写 NOR 无效 | 未发厂商命令序列，直接当内存写 | 按 NOR 手册实现 unlock/program 序列 + 状态轮询 |
| SDRAM 运行几秒后数据随机丢失 | 刷新计数器太大 | 按行数与 64 ms 重算刷新值 |
| SDRAM 一开始就不对 | 模式寄存器 CAS/突发长度与芯片不符 | 写 0x55/0xAA 图案读回，比对错位形式 |
| SDRAM + DMA 数据错乱 | SDRAM 区域可缓存，未做一致性处理 | MPU 设 non-cacheable 或 Clean/Invalidate |
| 换 F7/H7 后原 F4 代码编译不过 | `FSMC_*` 改名成 `FMC_*` | 全局替换前缀，寄存器逻辑基本相同 |

::: tip FSMC 排错的第一招：写图案回读
挂载任何外部存储器后，第一件事是写一个可预测图案并回读：

```c
for (int i = 0; i < 256; i++) base[i] = (uint16_t)(i ^ 0xA5A5);
for (int i = 0; i < 256; i++) if (base[i] != (uint16_t)(i ^ 0xA5A5)) report(i, base[i]);
```

错位的**形式**能直接告诉你是地址线问题（错位在固定步长）、数据线问题（某些位恒 0/1）还是时序问题（随机且与速度相关）。这比调时序参数有效得多。
:::

---

## 思考题

1. FSMC 和 FMC 有什么不同？
2. SRAM 挂在 NE1，怎么用指针访问？
3. ADDSET/DATASET 设太小会发生什么？
4. 为什么用 FSMC 驱动 LCD 比 GPIO 模拟快？
5. H7 的 SDRAM 相比 F1 的 SRAM 挂载复杂在哪？
6. 为什么直接 `*nor_ptr = value` 写外部 NOR Flash 通常无效？
7. 刷新计数器设得太大会出现什么现象？为什么难定位？
8. 用"写图案回读"如何区分地址线接错与数据线接错？

<details>
<summary>参考答案（点击展开）</summary>

1. FSMC 是 F1/F4 的静态存储器控制器，FMC 是 F7/H7 的增强版（改名、支持 SDRAM）。
2. SRAM 挂在 NE1 则基地址 0x60000000，`*(volatile uint16_t*)0x60000000` 即可访问第一个字。
3. 时序太紧会导致建立时间不足，读写出错、读到随机数据或 0xFFFF。
4. FSMC 由硬件自动完成地址建立和数据输出，CPU 只写一次；GPIO 模拟要逐脚操作、多步延时。
5. SDRAM 需要配置模式寄存器、刷新、时序参数和初始化命令序列，比 SRAM 复杂得多；SRAM 基本即插即用。

</details>
