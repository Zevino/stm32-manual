---
title: 内部 Flash 与 Option Bytes
outline: deep
---

# 内部 Flash 与 Option Bytes

## 学习目标

读完本章，你应该能够：

- 说出 F103/F407/H743 的 Flash 页大小与编程单元差异；
- 手写解锁、擦除、编程、锁定的完整流程；
- 理解读保护（RDP）、写保护（WRP）的设置与代价；
- 配置 RDP / WRP / BOR / nBOOT1 / IWDG_SW 等 F103 真实存在的 Option Bytes（并知道 F4/H7 才有的那些）；
- 用 Flash 末尾保存掉电不丢失的参数。

> [Bootloader](/practice/bootloader) 里只用到了 Flash 编程的一部分；这里把整套讲全。

---

## 一、Flash 基本参数

| 项目 | F103 | F407 | H743 |
|------|------|------|------|
| 容量（典型） | 64KB（C8）/128KB（CB） | 1MB | 2MB |
| **页大小** | **1KB** | 16KB/64KB/128KB（分扇区） | 128KB |
| **编程单元** | **半字（16 位）** | 32 位字（或 64/128 位宽编程） | 32 位字 |
| 擦除单位 | 页 | 扇区 | 扇区 |
| 页擦除时间 | 典型 ~20 ms | 数百 ms（大扇区） | 更长 |

::: danger 页大小直接决定代码
擦除必须以**页/扇区**为单位。F103 页 1KB，擦 `0x08001800` 会把整个 `0x08001800~0x08001BFF` 全清成 0xFF。**想只改几个字节，必须先读出整页、改内存、再擦、再写回。**
:::

### 1.1 擦除后的初始值

擦除后 Flash 全为 **0xFF**。这就是为什么未编程区域读出来都是 `0xFF`，也是判断"是否已编程"的依据。

---

## 二、F103 的 Flash 编程（寄存器版）

### 2.1 关键寄存器

| 寄存器 | 作用 |
|--------|------|
| `FLASH->KEYR` | 解锁（两个密钥） |
| `FLASH->OPTKEYR` | Option Bytes 解锁 |
| `FLASH->SR` | 状态：BSY、EOP、PGERR、WRPRTERR |
| `FLASH->CR` | 控制：PG/PER/STRT/LOCK/OPTER/EOP/PGERR |
| `FLASH->AR` | 擦除地址 |
| `FLASH->OBR` | Option Bytes（RDP/WRP） |

### 2.2 解锁序列

```c
/* F103 解锁 Flash：两个固定密钥，必须按顺序 */
FLASH->KEYR = 0x45670123U;
FLASH->KEYR = 0xCDEF89ABU;
/* 解锁后 CR.LOCK 变 0 */
```

::: warning 锁定时写会失败
如果 `FLASH->CR` 的 LOCK 位为 1，任何编程/擦除操作无效并置 PGERR。每次进入擦写流程前都要重新解锁。
:::

### 2.3 页擦除

```c
void flash_erase_page(uint32_t page_addr)
{
    while (FLASH->SR & FLASH_SR_BSY) { }      /* 等待空闲 */
    FLASH->CR |= FLASH_CR_PER;                /* 页擦除模式 */
    FLASH->AR  = page_addr;                   /* 目标页地址 */
    FLASH->CR |= FLASH_CR_STRT;               /* 启动擦除 */
    while (FLASH->SR & FLASH_SR_BSY) { }      /* 等待完成 */
    FLASH->CR &= ~FLASH_CR_PER;               /* 退出擦除模式 */

    if (FLASH->SR & FLASH_SR_EOP) {
        FLASH->SR = FLASH_SR_EOP;             /* 写 1 清除 EOP */
    }
}
```

### 2.4 半字编程

```c
int flash_program_halfwords(uint32_t addr, const uint16_t *data, uint32_t count)
{
    FLASH->CR |= FLASH_CR_PG;                 /* 编程模式 */
    for (uint32_t i = 0; i < count; i++) {
        *(volatile uint16_t*)(addr + i*2) = data[i];

        while (FLASH->SR & FLASH_SR_BSY) { }

        if (FLASH->SR & FLASH_SR_PGERR) {     /* 编程错误 */
            FLASH->SR = FLASH_SR_PGERR;
            FLASH->CR &= ~FLASH_CR_PG;
            return -1;
        }
    }
    FLASH->CR &= ~FLASH_CR_PG;

    /* 校验：回读对比 */
    for (uint32_t i = 0; i < count; i++) {
        if (*(volatile uint16_t*)(addr + i*2) != data[i]) return -2;
    }
    return 0;
}
```

::: tip 必须回读校验
Flash 编程可能失败（页未擦、地址未对齐、电源不稳）。**写完后回读比对**是最基本的可靠性手段，本手册所有写 Flash 例程都应带这一步。
:::

### 2.5 半字对齐的坑

```c
/* ❌ 用 uint32_t 写：F103 编程单元是半字，跨半字写会产生 PGERR */
*(volatile uint32_t*)addr = 0x12345678;   /* 若 addr 未按半字规则处理会出错 */

/* ✅ 按半字逐次写 */
*(volatile uint16_t*)(addr)     = 0x5678;
*(volatile uint16_t*)(addr + 2) = 0x1234;
```

---

## 三、F407 的 Flash 编程（差异）

F4 的编程单元是 **32 位字**，且 Flash 分**扇区**（0:16K, 1~3:16K, 4:64K, 5~11:128K）。

```c
/* F407：扇区擦除（要算扇区编号，不是地址）*/
FLASH->KEYR = 0x45670123;
FLASH->KEYR = 0xCDEF89AB;

FLASH->CR  = (FLASH_CR_SER | (sector_number << 3));  /* SER + SNB[5:3] */
FLASH->CR |= FLASH_CR_START;
while (FLASH->SR & FLASH_SR_BSY) { }
FLASH->CR &= ~FLASH_CR_SER;

/* 32 位字编程 */
FLASH->CR |= FLASH_CR_PG;
*(volatile uint32_t*)addr = data;
while (FLASH->SR & FLASH_SR_BSY) { }
FLASH->CR &= ~FLASH_CR_PG;
```

::: warning 1MB 的 F4 擦一个扇区可能几百毫秒
擦 128KB 扇区耗时可达数百 ms，期间 CPU **不能从同一 Bank 取指令**（会 stall）。大擦除要放在不影响实时性的时机，或先拷贝到 RAM 执行擦除代码（IAP 常用手法）。
:::

---

## 四、Option Bytes

Option Bytes 存在 Flash 的专用区域（F103 在 `0x1FFFF800` 起），控制启动与保护行为。

### 4.1 F103 的 Option Bytes 真实布局

F103（中容量）的 Option Bytes 是 `0x1FFFF800` 起的一段独立区域，共 8 个半字：
`RDP`、`USER`、`Data0`、`Data1`、`WRP0~WRP3`（每个都带一份反码，硬件读出时校验）。
HAL 的 `OB_TypeDef` 与此一一对应。**没有** `BOR_LEVEL`、`nBOOT1`、`SDKP` —— 那是 F4/H7 才有的选项。

`USER` 字节（RM0008 / 参考手册"选项字节"一节）：

| 位 | 名称 | 含义 |
|----|------|------|
| 0 | **WDG_SW** | 看门狗选择：`1` = 软件启动 IWDG（复位默认），`0` = **上电硬件自动启动 IWDG** |
| 1 | **nRST_STOP** | 进 Stop 是否复位：`1` = 不复位（保留 SRAM，默认），`0` = 进 Stop 触发复位 |
| 2 | **nRST_STDBY** | 进 Standby 是否复位：`1` = 不复位（默认），`0` = 进 Standby 触发复位 |
| 3~7 | 保留 | HAL 写 USER 时用 `0x88` 置位保留位（`OB->USER = cfg \| 0x88`） |

其余选项：

| 选项 | 位置 | 作用 |
|------|------|------|
| **RDP** | `0x1FFFF800` | 读保护：`0xA5` = 无保护，`0x00` = 读保护（调试器读 Flash 会报错） |
| **WRP0~3** | `0x1FFFF808` 起 | 写保护，每半字管 4 个页（中容量 32 页 → 8 组 × 4 页） |
| **Data0/Data1** | `0x1FFFF804/6` | 用户自由存储的 2 字节（掉电保持，常用来存序列号/版本） |
| **USER** | `0x1FFFF802` | 见上表 |

::: tip README 中"F103 读保护只有 2 级"
F103 的 RDP 是 1 位：`0xA5` 无保护 / 其它值保护（0x00 标准写法）。"级别 2 永久锁死"是 F4/H7 的 RDP2，**F103 没有**。
:::

### 4.2 为什么 nRST_STOP 重要

复位默认 `nRST_STOP=1`：进 Stop 后唤醒时 SRAM 保留、程序从 WFI 后面继续。若被写成 0，进 Stop 的瞬间芯片复位，程序从 Reset 重来 —— 相当于 Standby 的行为，Stop 的低功耗"续跑"优势就没了。低功耗程序进 Stop 后异常重启，先查 `FLASH->OBR` bit3。

### 4.3 用 WDG_SW=0 做安全兜底

`USER.WDG_SW=0` 后，**上电即硬件启动 IWDG**（用最大分频/最大重装），程序必须尽快喂狗才能活下来 —— 连"启动卡在 SystemInit"都能被复位救回。代价是调试时必须在 DBGMCU 里冻结看门狗，否则单步就复位。注意这个位叫 `WDG_SW`（旧版文档里写作 IWDG_SW），不是独立的"IWDG_START"选项。

### 4.4 读写 Option Bytes（F103 寄存器版）

要点：① 先正常解锁 Flash（KEYR），再写 `OPTKEYR` 解锁 Option 区（`CR.OPTWRE` 置位）；② **修改任何 Option 字节都要先整块擦除 Option 区**；③ 编程用 `OPTPG`，写的是 `OB->xxx` 地址；④ 最后软复位让新选项重新加载（`HAL_FLASH_OB_Launch()` 内部就是 `NVIC_SystemReset()`）。

```c
/* 把全部 Option Bytes 改回"无保护 + 默认 USER"：
 * RDP=0xA5, USER=0x3F（WDG_SW=1, nRST_STOP=1, nRST_STDBY=1）*/

#define OB_BASE   0x1FFFF800UL
typedef struct { __IO uint16_t RDP, USER, Data0, Data1, WRP0, WRP1, WRP2, WRP3; } OB_TypeDef;
#define OB  ((OB_TypeDef *)OB_BASE)

static void flash_unlock_all(void)
{
    if (FLASH->CR & (1UL << 7)) {              /* LOCK */
        FLASH->KEYR = 0x45670123UL;
        FLASH->KEYR = 0xCDEF89ABUL;
    }
    FLASH->OPTKEYR = 0x45670123UL;             /* Option 区专用解锁序列 */
    FLASH->OPTKEYR = 0xCDEF89ABUL;
    /* 解锁成功后 CR 的 bit9 OPTWRE 自动置位 */
}

static void flash_wait(void) { while (FLASH->SR & (1UL << 0)) { } }   /* BSY */

void option_bytes_factory_default(void)
{
    flash_unlock_all();
    FLASH->SR = 0x34U;                         /* 清 EOP/PGERR/WRPRTERR */

    /* 1. 擦除整个 Option 区 */
    FLASH->CR |= (1UL << 5);                   /* OPTER */
    FLASH->CR |= (1UL << 6);                   /* STRT */
    flash_wait();
    FLASH->CR &= ~(1UL << 5);

    /* 2. 逐半字编程 8 个 Option 字节 */
    static const uint16_t cfg[8] = {
        0xA5, 0x3F, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF   /* RDP,USER,Data0,Data1,WRP0~3 */
    };
    FLASH->CR |= (1UL << 4);                   /* OPTPG */
    for (uint32_t i = 0; i < 8U; i++)
        ((__IO uint16_t *)OB_BASE)[i] = cfg[i];
    flash_wait();
    FLASH->CR &= ~(1UL << 4);

    /* 3. 锁定并复位，让新 Option 生效 */
    FLASH->CR |= (1UL << 7);
    NVIC_SystemReset();
}
```

::: warning 请不要在量产里直接抄 `option_bytes_factory_default`
上面把 WRP 全写成 0xFF（无写保护）是"恢复出厂"的写法。真要设写保护/读保护时，**只改那一个半字**，其余半字必须保持或写回当前值 —— 因为擦除 Option 区会把整块清空，漏写某一项等于把它改回 0，可能触发意外保护或全片擦除。
:::

::: danger 解除 RDP 会全擦 Flash
F103 把 RDP 从"保护"改回无保护（`0xA5`），**触发整片 Flash 全擦**（代码全部丢失）。这是防固件被读出的安全设计。设置前必须准备好可重新烧录固件。写保护（WRP）则只影响被保护的页，不会全擦。
:::

---

## 五、用 Flash 末尾保存参数

常见需求：保存校准值、配置、运行计数，掉电不丢。

### 5.1 方案

```
F103C8 Flash 布局（1 KB / 页，共 64 页）：
0x08000000 ┌─────────────────┐
           │ 程序代码          │  ← 通常 10~30 KB
           │  ...             │
0x0800F800 ├─────────────────┤  ← 第 62 页（0x0800F800~0x0800FBFF）
           │  参数主槽         │
0x0800FC00 ├─────────────────┤  ← 第 63 页（最后一页，0x0800FC00~0x0800FFFF）
           │  参数备份槽       │
0x0800FFFF └─────────────────┘
```

> 这两页必须写进链接脚本的 `MEMORY { FLASH (rx) : LENGTH = 62K }` 里"让出来"，否则程序长到 62 KB 以后会覆盖参数区而不自知（见 [Bootloader 的链接脚本](/practice/bootloader)）。

```c
#define PARAM_PAGE   0x0800FC00U

typedef struct {
    uint16_t magic;        /* 0xA55A，判断是否已初始化 */
    uint16_t version;
    int32_t  calibration;
    uint32_t boot_count;
    uint32_t crc;          /* 前面所有字节的 CRC32 */
} params_t;

int param_save(const params_t *p)
{
    params_t tmp = *p;
    tmp.magic = 0xA55A;
    tmp.crc   = crc32((const uint8_t*)&tmp, offsetof(params_t, crc));

    uint16_t buf[512];
    memcpy(buf, &tmp, sizeof(tmp));

    flash_unlock();
    flash_erase_page(PARAM_PAGE);
    if (flash_program_halfwords(PARAM_PAGE, buf, sizeof(tmp)/2) != 0) return -1;
    flash_lock();
    return 0;
}

int param_load(params_t *out)
{
    const params_t *p = (const params_t*)PARAM_PAGE;
    if (p->magic != 0xA55A) return -1;                    /* 未初始化 */
    if (p->crc != crc32((const uint8_t*)p, offsetof(params_t, crc))) return -2;  /* 数据损坏 */
    *out = *p;
    return 0;
}
```

::: tip 磨损与掉电安全
- 频繁写同一页会磨损（Flash 寿命典型 10k~100k 次），要限流或轮转多页；
- 写入过程中断电会导致数据损坏：**先擦后写、写后校验、用双槽（写新数据前保留旧槽）**才安全；
- 更简单的替代：数据量小可用 **备份寄存器**（掉电由 VBAT 保持，见 [RTC](/peripherals/rtc)），但有容量限制。
:::

---

## 六、System Memory 与 USART ISP

F103 内部有一段 **System Memory**（`0x1FFF0000` 起，只读），BOOT0=1 上电时运行它：

- 通过 USART1（PA9/PA10）提供 **ISP 串口烧录协议**；
- 通过 USB（部分型号）提供 **DFU**；
- 用 STM32CubeProgrammer / Flash Loader Demonstrator 连接。

用途：SWD 被占用、芯片"变砖"时的**唯一可靠救回路径**。所以硬件上必须保留 BOOT0 跳线（见 [硬件设计](/guide/hardware-minimum)）。

---

## 七、调试与排错

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| 编程后回读全 0xFF | 页没擦干净 / 未解锁 | 检查 LOCK 位、执行擦除后验证全 0xFF |
| 置 PGERR | 目标页未擦 / 地址未对齐 / 编程单元错 | 先擦再写；F1 用半字 |
| 卡在 BSY 不返回 | 擦除中读同 Bank 代码 | 把擦除代码放 RAM 执行 |
| 写保护报错 WRPRTERR | 该页被 WRP 保护 | 查 Option Bytes WRP |
| 解除读保护后程序消失 | RDP 降级触发全擦（正常行为） | 备好固件重烧 |
| 进 Stop 后重启 | nRST_STOP=0 | 改 Option Bytes |
| 参数掉电丢失 | CRC 校验失败 / 写时断电 | 双槽 + 写后校验 |

---

## 思考题

1. 为什么改 Flash 里一个字节通常要"读整页→改→擦→写回"？
2. F103 和 F407 的编程单元分别是什么？写错会怎样？
3. 擦除大扇区时 CPU 为什么会 stall？IAP 里怎么规避？
4. 解除 RDP 会发生什么？为什么这是安全设计？
5. 用 Flash 保存参数时，为什么要带 magic + CRC，并且考虑双槽？

<details>
<summary>参考答案（点击展开）</summary>

1. Flash 只能按页/扇区擦除，擦除后全 0xFF，编程只能把 1 变 0（不能 0 变 1）。要改任意字节必须先把整页内容保存、擦除、再写回完整页。
2. F103 半字（16 位），F407 32 位字。用错单元（如 F1 直接写 uint32）会置 PGERR 或写坏数据。
3. 从 Flash 取指令时若正在擦除同一 Bank，总线被 Flash 控制器占用，CPU 停顿。规避：把擦除代码拷到 SRAM 中执行（IAP 常用）。
4. 解除 RDP 会全擦 Flash，防止攻击者先解除保护再读出固件内容。
5. magic 判断"是否已初始化过"，CRC 判断"数据是否完整未损坏"；双槽保证写入过程中断电时至少有一份完好数据可用。

</details>
