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

    /* 片选 NE1，16 位 SRAM */
    FSMC_Bank1->BTCR[0] = (0x00000010)        /* MTYPE=SRAM */
                        | (0x00000020)        /* 16 位 */
                        | (0x00001000);       /* MBKEN 使能 */
    FSMC_Bank1->BTCR[1] = (3U << 0)           /* ADDSET=3 */
                        | (3U << 8);          /* DATASET=3 */
    /* 片选由 FSMC_NE1 自动控制 */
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

> F1 的 FSMC 直接用 `FSMC_Bank1->BTCR[]`，F4 用 `FMC_Bank1_TypeDef`（寄存器名微调，逻辑相同）。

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

## 八、H7 的 SDRAM

H7 的 FMC 支持 SDRAM，需配置：

1. 时钟频率（H7 的 SDRAM 时钟域）；
2. SDRAM 模式寄存器（列数、行数、突发长度等）；
3. 刷新率、时序参数；
4. 初始化序列（发命令配置 SDRAM 内部寄存器）。

配置较复杂，通常用 CubeMX 生成模板再微调时序。

## 九、调试与排错

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| 读到全 0xFFFF | 片选没使能 / 时序太紧 | 检查 BCR 使能、放宽 DATASET |
| 读到全 0x0000 | 数据线/位宽配置错 | 核对 8/16 位、引脚连接 |
| 随机读错 | 时序不足 | 增加 ADDSET/DATASET |
| 偶尔死机 | 总线冲突/布线 | 示波器看读写脉冲 |
| 只在高速错 | HCLK 高时序没跟上 | 按 HCLK 重算时序 |

---

## 思考题

1. FSMC 和 FMC 有什么不同？
2. SRAM 挂在 NE1，怎么用指针访问？
3. ADDSET/DATASET 设太小会发生什么？
4. 为什么用 FSMC 驱动 LCD 比 GPIO 模拟快？
5. H7 的 SDRAM 相比 F1 的 SRAM 挂载复杂在哪？

<details>
<summary>参考答案（点击展开）</summary>

1. FSMC 是 F1/F4 的静态存储器控制器，FMC 是 F7/H7 的增强版（改名、支持 SDRAM）。
2. SRAM 挂在 NE1 则基地址 0x60000000，`*(volatile uint16_t*)0x60000000` 即可访问第一个字。
3. 时序太紧会导致建立时间不足，读写出错、读到随机数据或 0xFFFF。
4. FSMC 由硬件自动完成地址建立和数据输出，CPU 只写一次；GPIO 模拟要逐脚操作、多步延时。
5. SDRAM 需要配置模式寄存器、刷新、时序参数和初始化命令序列，比 SRAM 复杂得多；SRAM 基本即插即用。

</details>
