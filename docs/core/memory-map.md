---
title: 内存映射与启动流程
outline: deep
---

# 内存映射与启动流程

## 学习目标

读完本章，你应该能够：

- 画出 Cortex-M 统一 4 GB 地址空间的六大分区，并说出每区的典型用途；
- 说出 F103 / F407 / H743 的 Flash、SRAM、GPIO、RCC 等关键基地址；
- 解释 BOOT 引脚如何决定 `0x0000_0000` 指向 Flash、系统存储器还是 SRAM；
- 按顺序完整叙述上电启动流程：复位向量 → 取 MSP → 取 PC → `SystemInit` → `main`；
- 解释向量表、`VTOR` 重定位，以及没有 VTOR 时的替代方案；
- 说清 `.isr_vector` / `.text` / `.data` / `.bss` 在 Flash 和 RAM 里的分布，以及 `startup_stm32f103xb.s` 每一段做了什么。

---

## 一、硬件原理

### 1.1 Cortex-M 统一 4 GB 地址空间

Cortex-M 内核不区分"程序地址"和"数据地址"，所有资源（Flash、SRAM、外设、内核寄存器）都被映射进**同一个 4 GB 空间**，CPU 用同一条 `LDR/STR` 指令访问任何地方：

| 地址范围 | 大小 | 分区 | 用途 |
|----------|------|------|------|
| `0x0000_0000 ~ 0x1FFF_FFFF` | 512 MB | **Code（代码区）** | 取指区。`0x0000_0000` 是**别名**，指向 Flash/系统存储器/SRAM（由 BOOT 决定）；真实 Flash 在 `0x0800_0000` |
| `0x2000_0000 ~ 0x3FFF_FFFF` | 512 MB | **SRAM（数据区）** | 片内 SRAM 从 `0x2000_0000` 开始；F4 的 CCM、H7 的 AXI SRAM 也映射在这一带 |
| `0x4000_0000 ~ 0x5FFF_FFFF` | 512 MB | **Peripheral（外设区）** | 所有片上外设寄存器；`0x4000_0000~0x400F_FFFF` 可做位带展开 |
| `0x6000_0000 ~ 0x9FFF_FFFF` | 1 GB | **External RAM** | FSMC/FMC 挂接的外部 SRAM、NOR Flash、LCD |
| `0xA000_0000 ~ 0xDFFF_FFFF` | 1 GB | **External Device** | FSMC 寄存器、NAND 控制器等外部设备 |
| `0xE000_0000 ~ 0xE00F_FFFF` | 1 MB | **PPB（内核私有外设）** | NVIC、SysTick、SCB、MPU、ITM、DWT 等，只有内核能访问 |

PPB 里最常用的几个地址（背下来，调试天天用）：

```text
0xE000_E010  SysTick 控制/重载/当前值寄存器
0xE000_E100  NVIC 中断使能/清除/优先级
0xE000_ED00  SCB（CPUID、ICSR、VTOR、AIRCR、CCR…）
0xE000_ED90  MPU
0xE000_FF00  SWD/JTAG 调试组件（ROM Table 在 0xE00F_F000）
```

### 1.2 三颗主线芯片的具体地址

同样是"GPIOA"，三颗芯片的地址完全不同——这就是迁移时最容易踩的坑：

| 资源 | F103C8T6（M3） | F407VGT6（M4F） | H743VIT6（M7） |
|------|----------------|-----------------|----------------|
| 主 Flash | `0x0800_0000`，64 KB | `0x0800_0000`，1 MB | `0x0800_0000`，2 MB |
| 系统存储器（ST Bootloader） | `0x1FFFF000`，2 KB | `0x1FFF_0000` | `0x1FF0_0000` |
| 选项字节 | `0x1FFFF800` | `0x1FFF_C000` | `0x1FFF_0000` 附近（见 RM0433） |
| 主 SRAM | `0x2000_0000`，20 KB | SRAM1 `0x2000_0000`（112 KB）+ SRAM2 `0x2001_C000`（16 KB） | DTCM `0x2000_0000`（128 KB） |
| 其他 RAM | — | CCM `0x1000_0000`（64 KB，**非位带区**） | ITCM `0x0000_0000`（64 KB）、AXI SRAM `0x2400_0000`（512 KB）、SRAM1/2/3 `0x3000_0000` 起（288 KB） |
| APB1 / APB2 外设 | `0x4000_0000` / `0x4001_0000` | `0x4000_0000` / `0x4001_0000` | `0x4000_0000` / `0x4001_0000` |
| **GPIOA** | `0x4001_0800`（APB2） | `0x4002_0000`（AHB1） | `0x5802_0000`（AHB4） |
| **RCC** | `0x4002_1000`（AHB） | `0x4002_3800`（AHB1） | `0x5802_4400`（AHB4） |
| **USART1** | `0x4001_3800` | `0x4001_1000` | `0x4001_1000` |
| **SPI1** | `0x4001_3000` | `0x4001_3000` | `0x4001_3000` |
| **TIM1** | `0x4001_2C00` | `0x4001_0000` | `0x4001_0000` |
| **ADC1** | `0x4001_2400` | `0x4001_2000` | `0x4002_2000` |
| **I2C1** | `0x4000_5400` | `0x4000_5400` | `0x4000_5400` |
| **DMA1** | `0x4002_0000`（7 通道） | `0x4002_6000`（8 流） | `0x4002_0000`（8 流 + DMAMUX） |
| Flash 接口 | `0x4002_2000` | `0x4002_3C00` | D1 域（见 RM0433） |

::: tip 规律记忆
**外设基地址三代不变的**：`0x4000_0000` 起的 APB1、`0x4001_0000` 起的 APB2、`0x0800_0000` 的 Flash、`0x2000_0000` 的主 SRAM、`0xE000_xxxx` 的内核外设。
**变的是 AHB 上的东西**：F1 把 GPIO 放在 `0x4001_0xxx`（APB2），F4 挪到 `0x4002_0000`（AHB1），H7 再挪到 `0x5802_0000`（AHB4）。这也解释了 [总线架构](/core/architecture) 里"GPIO 时钟寄存器换位置"的原因。
:::

### 1.3 Flash 与 SRAM 重映射：BOOT 引脚决定 `0x0000_0000`

复位后内核**只认 `0x0000_0000`**（取指和取初始栈指针都从这里开始）。芯片在复位瞬间采样 BOOT 引脚，决定把哪块存储"别名"到 `0x0000_0000`：

**F103（BOOT0 + BOOT1/PB2 两根脚）：**

| BOOT0 | BOOT1 (PB2) | 启动区域 | `0x0000_0000` 指向 | 用途 |
|-------|-------------|----------|--------------------|------|
| 0 | x | 主 Flash | `0x0800_0000`（Flash 仍可用 `0x0800_0000` 访问） | **正常运行** |
| 1 | 0 | 系统存储器 | `0x1FFFF000` | ST 出厂 Bootloader（串口 ISP 下载） |
| 1 | 1 | 内嵌 SRAM | `0x2000_0000` | 调试/特殊用途（程序需先下载到 RAM） |

**F407**：只有 BOOT0 一根（BOOT1 = PB2）——BOOT0=0 走主 Flash，BOOT0=1 走系统存储器 `0x1FFF_0000`，**没有 SRAM 启动档**。
**H743**：BOOT0=0 走主 Flash，BOOT0=1 走系统存储器 `0x1FF0_0000`；另有 nBOOT0/nBOOT1 选项字节可锁定启动模式。

```text
BOOT0=0 的复位瞬间：

  CPU 从 0x0000_0000 取 MSP ──别名──> 0x0800_0000（Flash 第 1 个字 = _estack）
  CPU 从 0x0000_0004 取 PC  ──别名──> 0x0800_0004（Flash 第 2 个字 = Reset_Handler）

  同一份 Flash 也能用 0x0800_0000 直接访问 —— 两个地址看到的是同一块物理存储
```

::: warning 别把"别名"和"复制"搞混
重映射是**地址译码层面的别名**，不搬任何数据：`0x0000_0000` 和 `0x0800_0000` 读到的是同一块 Flash。所以向量表**只需存一份**在 `0x0800_0000`，不用在 `0x0000_0000` 再写一遍。
:::

### 1.4 上电启动完整流程

```mermaid
graph TD
    A["上电 / 复位"] --> B["采样 BOOT 引脚<br/>0x0000_0000 别名到 Flash/系统存储器/SRAM"]
    B --> C["从 0x0000_0000 读第 1 个字 → 装入 MSP（初始栈指针）"]
    C --> D["从 0x0000_0004 读第 2 个字 → 装入 PC = Reset_Handler"]
    D --> E["Reset_Handler：<br/>搬运 .data（Flash→RAM）、清零 .bss"]
    E --> F["SystemInit()：<br/>把 RCC 恢复到 HSI 8MHz 安全态、设 Flash 等待周期、写 SCB->VTOR"]
    F --> G["C 库初始化（__main / __libc_init_array）：<br/>堆、静态构造函数"]
    G --> H["进入 main()"]
```

逐条拆解（这是面试高频题）：

1. **复位向量在哪**：复位属于系统异常（异常号 15），向量表第 1 项（偏移 0）是**初始 MSP**，第 2 项（偏移 4）才是复位向量。注意顺序：**先装栈，再跳代码**——因为执行 C 代码必须先有栈；
2. **硬件只做两件事**：`MSP = *(0x0000_0000)`、`PC = *(0x0000_0004)`，然后开始取指执行。其余全是软件；
3. **`Reset_Handler` 是启动文件里的汇编函数**，负责 C 运行环境：把有初值的全局变量从 Flash 拷到 RAM（`.data`），把无初值的清零（`.bss`）——所以 C 语言里"未初始化全局变量为 0"是**启动代码保证的，不是硬件保证的**；
4. **`SystemInit()`**（`system_stm32f103.c`）把时钟恢复到复位默认的 HSI 8 MHz、设置 Flash 预取与等待周期、写入 `SCB->VTOR`，**它并不把主频配到 72 MHz**；
5. **真正的 72 MHz 配置**在 `main()` 里由 `SystemClock_Config()` 完成——这就是为什么[时钟系统](/core/clocks)里"没配 PLL"的程序会跑在 8 MHz；
6. **C 库初始化**：MDK 走 `__main`（散载加载 + 堆栈 + 调 `main`），GCC 走 `__libc_init_array`（执行 C++ 静态构造函数）后再 `main`。

### 1.5 向量表与 VTOR 重定位

向量表是一张**按异常号排列的函数指针表**，每项 4 字节、Thumb 位（bit0）必须为 1：

```text
偏移   内容
0x00   初始 MSP（不是函数！是栈顶地址）
0x04   Reset_Handler
0x08   NMI_Handler            (异常号 -14)
0x0C   HardFault_Handler      (异常号 -13)
0x10   MemManage_Handler
0x14   BusFault_Handler
0x18   UsageFault_Handler
0x1C~0x28  保留（4 项）
0x2C   SVC_Handler
0x30   DebugMon_Handler
0x34   保留
0x38   PendSV_Handler
0x3C   SysTick_Handler        (异常号 -1)
0x40   WWDG_IRQHandler        ← 外设中断从这里开始（异常号 0）
0x44   PVD_IRQHandler
...
```

内核发生异常时，用 `异常号 × 4 + VTOR` 算出取址位置，取出函数地址跳过去。**`VTOR`（向量表偏移寄存器）就是那个"基地址"**，默认 0，即取 `0x0000_0000 + 偏移`。

**为什么需要重定位？** Bootloader 和 App 共存时，App 的向量表在 `0x0800_8000`，若 `VTOR` 还是 0，App 里的中断会跑到 bootloader 的向量上去。标准做法：

```text
App 启动早期执行：SCB->VTOR = 0x08008000;   // 基址必须 512 字节(0x200)对齐
                   __DSB(); __ISB();          // 立即生效
```

::: warning F103 的 VTOR：一个必须澄清的误解
网上常见说法"F1 没有 VTOR，只能重映射 SRAM"——**这是错的**。`STM32F103` 的 Cortex-M3 实现了 VTOR：

- ST 官方编程手册 PM0056 明确写有 VTOR，并说明"特权软件可写 VTOR 重定位向量表"；
- ST 的 `system_stm32f1xx.c` 结尾就有 `SCB->VTOR = FLASH_BASE | VECT_TAB_OFFSET;`（`VECT_TAB_OFFSET` 必须是 0x200 的倍数）；
- 真正**没有** VTOR 的是 Cortex-M0 系列（如 STM32F0）。

所以 F103 做 IAP 时直接改 `SCB->VTOR` 即可。下面给出的"复制向量表到 SRAM + 重映射"是**没有 VTOR 的内核（F0/M0）的替代方案**，在 F1/F4 上同样可用，属于"更保险但更费 RAM"的做法。
:::

**替代方案（无 VTOR 时）原理**：

```text
1. 把 App 的向量表复制到 SRAM 起始 0x2000_0000（中断真正查表的位置）
2. 重映射 0x0000_0000 → SRAM：
   F1: AFIO->MAPR 的 MEM_MODE = 10
   F4: SYSCFG->MEMRMP 的 MEM_MODE = 10
   F0: SYSCFG->CFGR1 的 MEM_MODE = 10
3. 之后内核查 (异常号×4 + 0) 就落在 SRAM 上的新表里
```

---

## 二、寄存器精讲

### 2.1 `SCB->VTOR`（`0xE000_ED08`）

| 位 | 位域名 | 含义 |
|----|--------|------|
| 31:29 | 保留 | 读 0 |
| 28:9 | `TBLOFF` | 向量表基地址的 bit[28:9]，**基址必须 0x200（512 B）对齐**，低位被硬件忽略 |
| 8:0 | 保留 | 复位值 0 |

复位值 `0x0000_0000`——即默认查 `0x0000_0000`（别名区）。写 `0x0800_8000` 后，异常查表地址变为 `0x0800_8000 + 异常号×4`。

```c
/* 合法：0x08008000 是 0x200 的倍数 */
SCB->VTOR = 0x08008000UL;
/* 非法：0x08008100 不是 0x200 对齐 → bit[8] 被硬件忽略，实际变成 0x08008000，
   中断会查到错误的表项（静默跑飞，最难查的一类 bug） */
SCB->VTOR = 0x08008100UL;
```

### 2.2 `SCB->AIRCR`（`0xE000_ED0C`）

| 位 | 位域名 | 含义 |
|----|--------|------|
| 31:16 | `VECTKEY` | 写入时必须是 `0x5FA`，否则写操作被忽略（防误改） |
| 15 | `ENDIANNESS` | 只读，0 = 小端 |
| 10:8 | `PRIGROUP` | 优先级分组（抢占优先级/亚优先级各占几位），配合 `NVIC->IPR` 使用 |
| 2 | `SYSRESETREQ` | 置 1 → 请求系统复位（软件复位的正规方式） |
| 0 | `VECTRESET` | 仅内核复位，工程少用 |

软件复位的正确写法：

```c
SCB->AIRCR = (0x5FAUL << 16) | SCB_AIRCR_SYSRESETREQ_Msk;
// 必须带 VECTKEY，否则整条写入无效
```

### 2.3 `0x0000_0000` 重映射寄存器

| 系列 | 寄存器 | 位域 | 常用取值 |
|------|--------|------|---------|
| F1 | `AFIO->MAPR` | `MEM_MODE[1:0]` | `00` 主 Flash（默认）/ `01` 系统存储器 / `10` SRAM |
| F4 | `SYSCFG->MEMRMP` | `MEM_MODE[1:0]` | `00` 主 Flash（默认）/ `01` 系统存储器（其余见 RM0090） |
| H7 | 无软件重映射（`0x0000_0000` 可直接放 ITCM） | — | ITCM 就在 `0x0000_0000`，天然可执行 |

注意 F1 的坑：**读写 `AFIO_MAPR` 前必须先开 AFIO 时钟**（`RCC->APB2ENR.AFIOEN`），否则写不进去——ST 论坛上大量"重映射不生效"都是这个原因。

### 2.4 `FLASH->ACR` 与启动的关系

启动流程里 `SystemInit()` 会写 `FLASH->ACR`，因为**主频一高，Flash 就必须插等待周期**：

| 位 | 位域名 | 含义 |
|----|--------|------|
| 2:0 | `LATENCY` | 等待周期：F103 上 `0` = 0~24 MHz，`1` = 24~48 MHz，`2` = 48~72 MHz |
| 4 | `PRFTBE` | 预取缓冲使能（读 Flash 时预取下一条，隐藏等待） |
| 5 | `PRFTBS` | 预取缓冲状态（只读） |

顺序永远是：**先设 `LATENCY`，再切高主频**；反过来会在切换瞬间因取指超时直接 HardFault。

---

## 三、代码实战

### 3.1 向量表重定位（Bootloader + App）

::: code-group

```c [寄存器版 · F103/F407]
#include "stm32f103xb.h"        /* F407 改为 stm32f407xx.h */

/* App 链接到 0x0800_8000 时，在 App 的 SystemClock_Config 之前调用 */
void VectorTable_Relocate(void)
{
    __disable_irq();                    /* 关中断，防止重定位瞬间来中断 */

    SCB->VTOR = 0x08008000UL;           /* 基址必须 0x200 对齐 */
    __DSB();                            /* 确保前面的写操作完成 */
    __ISB();                            /* 刷流水线，让 VTOR 立即生效 */

    __enable_irq();
}
```

```c [HAL 版 · F103/F407]
#include "stm32f1xx_hal.h"

/* HAL 项目通常在 system_stm32f1xx.c 里用宏控制：
 *   #define VECT_TAB_OFFSET  0x8000U
 * SystemInit() 会自动执行 SCB->VTOR = FLASH_BASE | VECT_TAB_OFFSET; */
void HAL_MspInit(void)
{
    __HAL_RCC_AFIO_CLK_ENABLE();        /* 重映射前必须开 AFIO 时钟(F1) */
    __HAL_RCC_PWR_CLK_ENABLE();

    /* 等价于 system_stm32f1xx.c 中的 VECT_TAB_OFFSET 方案 */
    SCB->VTOR = FLASH_BASE | 0x8000U;
    __DSB();
    __ISB();
}
```

:::

**没有 VTOR 的替代方案（F0/M0，或想更保险时）**：

```c
/* 1. 把 App 向量表复制到 SRAM 起始（大小 = 向量表实际长度，F103 至少 0x180 字节） */
memcpy((void *)0x20000000UL, (const void *)0x08008000UL, 0x180U);

/* 2. 重映射 0x0000_0000 → SRAM（F1） */
RCC->APB2ENR |= RCC_APB2ENR_AFIOEN;    /* 先开 AFIO 时钟！ */
AFIO->MAPR = (AFIO->MAPR & ~AFIO_MAPR_MEM_MODE) | (0x2U << 0);  /* MEM_MODE=10 → SRAM */

/* 3. 之后内核查 (异常号×4 + 0) 落在 SRAM 的新表上，App 中断正常 */
```

### 3.2 Bootloader 跳转 App 的完整流程

跳转前必须做四件事：**关中断 → 设置 App 的 `VTOR` → 用 App 的栈顶重设 MSP → 跳到 App 的 Reset_Handler**。

::: code-group

```c [寄存器版 · F103]
#include "stm32f103xb.h"

#define APP_ADDR   0x08008000UL

void Bootloader_JumpToApp(void)
{
    uint32_t app_sp   = *(volatile uint32_t *)APP_ADDR;          /* App 向量表[0] = 初始栈 */
    uint32_t app_pc   = *(volatile uint32_t *)(APP_ADDR + 4U);   /* App 向量表[1] = Reset_Handler */

    /* ① 合法性检查：栈顶应在 SRAM 内，复位向量应在 Flash 内且 Thumb 位为 1 */
    if ((app_sp < 0x20000000UL) || (app_sp > 0x20005000UL) ||
        (app_pc < 0x08000000UL) || ((app_pc & 1U) == 0U)) {
        return;                    /* App 无效，留在 Bootloader 等待升级 */
    }

    __disable_irq();               /* ② 关中断，避免跳转途中被打断 */

    SCB->ICSR  |= SCB_ICSR_PENDSTCLR_Msk;   /* 清挂起的 SysTick */
    SCB->ICSR  |= SCB_ICSR_PENDSVCLR_Msk;   /* 清挂起的 PendSV */
    SysTick->CTRL = 0;                       /* 停掉 SysTick，否则 App 时基会乱 */

    SCB->VTOR = APP_ADDR;          /* ③ 指向 App 向量表 */
    __DSB(); __ISB();

    __set_MSP(app_sp);             /* ④ 换栈顶：必须用 App 的初始 MSP */

    ((void (*)(void))app_pc)();    /* ⑤ 跳转（App 的 Reset_Handler 会重建自己的环境） */
}
```

```c [HAL 版 · F103]
#include "stm32f1xx_hal.h"

#define APP_ADDR   0x08008000UL

void Bootloader_JumpToApp(void)
{
    uint32_t app_sp = *(__IO uint32_t *)APP_ADDR;
    uint32_t app_pc = *(__IO uint32_t *)(APP_ADDR + 4U);

    if ((app_sp < 0x20000000UL) || (app_pc < 0x08000000UL) || ((app_pc & 1U) == 0U)) {
        return;
    }

    __HAL_RCC_SYSCFG_CLK_ENABLE();  /* 重定位前开 SYSCFG 时钟（F4 必需） */

    HAL_DeInit();                    /* 反初始化所有外设、关中断 */
    __disable_irq();

    SCB->VTOR = APP_ADDR;
    __DSB(); __ISB();

    __set_MSP(app_sp);
    ((void (*)(void))app_pc)();
}
```

:::

::: warning 跳转最容易漏的三件事
1. **必须先 `__set_MSP(app_sp)` 再跳转**——否则 App 用 Bootloader 的栈继续跑，两个程序的栈混用，跑几毫秒就 HardFault；
2. **必须停 SysTick、清 NVIC 挂起位**——Bootloader 的 SysTick 若没关，App 里 `HAL_Delay()` 的时基会被两套中断搅乱；
3. **必须关中断后立即跳转**——中间不能调用任何可能触发中断的函数。
:::

### 3.3 启动文件 `startup_stm32f103xb.s` 关键段讲解

::: code-group

```asm [Keil MDK 版 · 关键段]
; ---------- ① 栈与堆：只分配空间，不写任何初始化代码 ----------
Stack_Size      EQU     0x00000400          ; 栈 1 KB（局部变量、函数调用）
                AREA    STACK, NOINIT, READWRITE, ALIGN=3
                EXPORT  __initial_sp        ; 栈顶地址（链接脚本用它做 _estack）
Heap_Size       EQU     0x00000200          ; 堆 512 B（malloc 用，不用可设 0）
                AREA    HEAP, NOINIT, READWRITE, ALIGN=3
                EXPORT  __heap_base
                EXPORT  __heap_limit

; ---------- ② 向量表：必须放在 RESET 段，链接到 0x0800_0000 ----------
                AREA    RESET, DATA, READONLY
                EXPORT  __Vectors
                EXPORT  __Vectors_End
__Vectors       DCD     __initial_sp         ; 偏移 0x00：初始 MSP（硬件第一个读的字）
                DCD     Reset_Handler        ; 偏移 0x04：复位向量（硬件第二个读的字）
                DCD     NMI_Handler          ; 0x08
                DCD     HardFault_Handler    ; 0x0C
                ...                          ; MemManage/BusFault/UsageFault/保留/SVC/...
                DCD     SysTick_Handler      ; 0x3C：SysTick（HAL_Delay 靠它）
                DCD     WWDG_IRQHandler      ; 0x40：外设中断从此开始
                ...
__Vectors_End

; ---------- ③ 复位处理：C 运行环境的起点 ----------
                AREA    |.text|, CODE, READONLY
Reset_Handler    PROC
                 EXPORT  Reset_Handler             [WEAK]
     IMPORT  __main
     IMPORT  SystemInit
                 LDR     R0, =SystemInit           ; 时钟回到安全态 + 写 VTOR
                 BLX     R0
                 LDR     R0, =__main               ; C 库：搬 .data、清 .bss、调 main
                 BX      R0
                 ENDP

; ---------- ④ 默认中断处理：死循环，等调试器挂上来 ----------
NMI_Handler     PROC
                 EXPORT  NMI_Handler             [WEAK]
                 B       .                        ; 原地跳转 = 死循环
                 ENDP
```

```asm [GCC 版 · 关键段]
/* ① 向量表放在 .isr_vector 段，由链接脚本 KEEP 到 Flash 起始 */
  .section .isr_vector,"a",%progbits
  .align 2
g_pfnVectors:
  .word  _estack                 /* 栈顶：链接脚本里定义的 RAM 末尾 */
  .word  Reset_Handler
  .word  NMI_Handler
  .word  HardFault_Handler
  ...

/* ② 复位处理：GCC 版自己完成 C 运行环境初始化 */
  .section .text.Reset_Handler
Reset_Handler:
  ldr   r0, =_sdata              /* .data 起始（RAM） */
  ldr   r1, =_edata              /* .data 结束（RAM） */
  ldr   r2, =_sidata             /* .data 初值在 Flash 的存放处 */
CopyDataInit:
  ldr   r3, [r2], #4             /* 从 Flash 取一个字 */
  str   r3, [r0], #4             /* 写入 RAM */
  cmp   r0, r1
  bcc   CopyDataInit

  ldr   r2, =_sbss               /* 清零 .bss */
  ldr   r4, =_ebss
FillZerobss:
  movs  r3, #0
  str   r3, [r2], #4
  cmp   r2, r4
  bcc   FillZerobss

  bl    SystemInit               /* 时钟安全态 + VTOR */
  bl    __libc_init_array        /* C++ 静态构造函数 */
  bl    main                     /* 进入 C 世界 */
  bx    lr
```

:::

对照记忆：

| 段/符号 | 作用 | 谁负责 |
|---------|------|--------|
| `__initial_sp` / `_estack` | 栈顶，出现在向量表第 1 项 | 链接脚本定义，启动文件引用 |
| `__Vectors` / `g_pfnVectors` | 向量表本体，放 `.isr_vector` 段 | 启动文件 |
| `Reset_Handler` | 搬 `.data`、清 `.bss`、调 `SystemInit`、进 `main` | 启动文件（MDK 版把搬运动作交给 `__main`） |
| `[WEAK]` / `.weak` | 弱符号：用户在 C 里定义同名函数即自动覆盖 | 这就是"自己写 `USART1_IRQHandler` 就能生效"的机制 |
| `B .` / `Default_Handler` | 使能了中断却没写 ISR 时的死循环 | 排查"程序卡死"的第一现场 |

### 3.4 Linker 分区：`.isr_vector` / `.text` / `.data` / `.bss`

GCC 链接脚本（`STM32F103C8_FLASH.ld` 精简版）：

```text
MEMORY
{
  FLASH (rx)  : ORIGIN = 0x08000000, LENGTH = 64K   /* F103C8：64 KB Flash */
  RAM   (xrw) : ORIGIN = 0x20000000, LENGTH = 20K   /* 20 KB SRAM */
}

SECTIONS
{
  .isr_vector : { KEEP(*(.isr_vector)) }  > FLASH   /* 向量表，必须在 Flash 最前面 */
  .text       : { *(.text) *(.rodata) }   > FLASH   /* 代码 + 只读常量 */
  .data       : { _sdata = .; *(.data) ; _edata = .; }
                                       > RAM AT> FLASH  /* 运行在 RAM，初值存在 Flash */
  .bss        : { _sbss = .; *(.bss) ; _ebss = .; } > RAM  /* 只占 RAM，不占 Flash */
  ._user_heap_stack : { . = . + 0x400; } > RAM      /* 堆 + 栈的保底空间 */
}
```

各分区的物理分布：

```text
Flash 0x0800_0000
  ├─ .isr_vector   向量表（几十~几百字节，必须对齐）
  ├─ .text/.rodata 代码与常量
  └─ .data 的初值副本（_sidata）←── Reset_Handler 拷贝 ──┐
                                                          ▼
RAM 0x2000_0000                                     .data（有初值的全局变量）
  ├─ .data                                              ▲
  ├─ .bss（未初始化全局/静态变量，清零后为 0）            │
  └─ 堆（向上长）  ←→ 栈（__initial_sp 向下长）          │
                                                        │
  ★ 若 .data 的 RAM 区与栈重叠 → 启动时全局变量被栈覆盖，偶发跑飞 ★
```

::: tip 判断一个变量在 Flash 还是 RAM
- 局部变量、`static` 无初值、`const` 之外的全局 → **RAM**；
- `const`、字符串字面量、代码 → **Flash**（`.rodata`/`.text`）；
- 有初值的全局变量 → **两处都有**：初值在 Flash，运行时在 RAM（这就是 `.data` 要搬运的原因）。
:::

---

## 四、系列差异：F1 vs F4 vs H7

| 项目 | F103 (F1) | F407 (F4) | H743 (H7) |
|------|-----------|-----------|-----------|
| 代码区别名 | `0x0000_0000` → Flash/系统存储器/SRAM | `0x0000_0000` → Flash/系统存储器 | `0x0000_0000` 即 ITCM（也可别名 Flash） |
| 启动引脚 | BOOT0 + BOOT1(PB2)，**三档**（含 SRAM） | BOOT0，两档 | BOOT0 + nBOOT0/nBOOT1 选项字节 |
| 系统存储器 | `0x1FFFF000` | `0x1FFF_0000` | `0x1FF0_0000` |
| `VTOR` | **有**（PM0056、`system_stm32f1xx.c` 均在用） | 有 | 有 |
| 向量表对齐 | 0x200（512 B） | 0x200 | 0x400（1 KB，M7 要求更高，见 RM0433） |
| 重映射寄存器 | `AFIO_MAPR.MEM_MODE`（需开 AFIO 时钟） | `SYSCFG_MEMRMP.MEM_MODE`（需开 SYSCFG 时钟） | 无需重映射（ITCM 在 0 地址） |
| Flash 等待周期 | 0/1/2 WS（≤24/48/72 MHz） | 0 WS 靠 ART 加速器（≤168 MHz） | 0 WS + I-Cache/D-Cache（≤480 MHz） |
| RAM 起始 | `0x2000_0000`（20 KB） | `0x2000_0000` + CCM `0x1000_0000` | DTCM `0x2000_0000`、AXI `0x2400_0000` |
| 启动文件示例 | `startup_stm32f103xb.s` | `startup_stm32f407xx.s` | `startup_stm32h743xx.s` |

### 4.1 同一段"重定位"代码在三代上的差异

::: code-group

```c [F103]
RCC->APB2ENR |= RCC_APB2ENR_AFIOEN;            /* AFIO 在 APB2 */
(void)RCC->APB2ENR;
SCB->VTOR = 0x08008000UL;
```

```c [F407]
RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN;          /* SYSCFG 在 APB2 */
(void)RCC->APB2ENR;
SCB->VTOR = 0x08008000UL;
```

```c [H743]
RCC->APB4ENR |= RCC_APB4ENR_SYSCFGEN;          /* SYSCFG 挪到 APB4 了 */
(void)RCC->APB4ENR;
SCB->VTOR = 0x08008000UL;                       /* 注意对齐要求变成 0x400 */
```

:::

---

## 五、调试与排错

### 5.1 现象 → 原因 → 排查方法

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| 上电完全不跑，调试器连不上 | ① BOOT0 被拉高进了系统 Bootloader | 量 BOOT0 电平，应为 0 |
| | ② 向量表第 1 个字不是合法栈顶 | 读 `0x0000_0000`，应等于 `_estack`（约 `0x2000_5000`） |
| | ③ SWD 引脚（PA13/PA14）被重映射成 GPIO | 查 `AFIO->MAPR` 的 `SWJ_CFG` |
| 一进中断就 HardFault | ① `VTOR` 没指向 App 向量表 | 读 `SCB->VTOR`（`0xE000ED08`），确认等于 App 基址 |
| | ② 向量表没按 0x200 对齐 | 检查链接脚本 `.isr_vector` 的对齐 |
| | ③ ISR 函数名拼错，落到 `Default_Handler` 死循环 | 看 PC 是否停在 `B .`，对照向量表项 |
| 全局变量初值不对/为随机值 | `.data` 没搬运（启动文件被删改） | 读 `_sdata` 处内容，应与 Flash 中 `_sidata` 一致 |
| 未初始化全局变量不为 0 | `.bss` 没清零 | 读 `_sbss` 区域 |
| 栈溢出覆盖全局变量 | 栈太小 / 递归过深 | 用调试器在栈底放魔数 `0xDEADBEEF`，定期检查 |
| IAP 跳转后偶发跑飞 | 没 `__set_MSP` / 没停 SysTick / VTOR 未设 | 单步进 App 的 `Reset_Handler` 检查 MSP、VTOR |
| AFIO 重映射写不进去 | 没开 AFIO 时钟 | 读 `RCC->APB2ENR` bit0 |
| 程序能跑但"慢 9 倍" | `SystemInit` 后没配 72 MHz，停在 HSI 8 MHz | 读 `RCC->CFGR` 的 `SWS`，见 [时钟系统与 RCC](/core/clocks) |

### 5.2 调试器快速检查清单

```text
0x00000000        → 应为初始栈顶（= 0x20000xxx 或 0x20004xxx）
0x00000004        → 应为 Reset_Handler 地址（0x08000xxx，bit0=1）
SCB->VTOR         → 复位后 0；App 里应为 0x08008000 等
SCB->AIRCR        → 读出 VECTKEYSTAT = 0xFA05（写入正常）
RCC->CFGR (SWS)   → 00=HSI 8MHz，10=PLL（配合 [时钟章](/core/clocks) 判断）
_estack / _sdata / _sbss  → 链接符号，直接输入可看地址
Flash 0x08008000  → App 向量表是否真的烧进去了
```

### 5.3 硬件该量什么

- **BOOT0 引脚**：万用表量电平，0 V = 从 Flash 启动；接 3.3 V 会进 ST Bootloader（现象：程序像没烧一样）；
- **SWD 两线**（PA13/PA14）：示波器看是否有 SWD 时钟活动，连不上先怀疑引脚被复用；
- **晶振**：若程序"跑得极慢"，量 HSE 晶振是否起振（无晶振的板子只能跑 HSI 8 MHz）。

---

## 思考题

1. 复位后内核执行的第一条指令的地址是从哪里取的？第二个取的值又是什么、装进哪个寄存器？
2. 为什么 `.data` 段需要启动代码搬运，而 `.bss` 只需要清零？如果删掉这两段汇编，C 程序会出现什么现象？
3. App 链接到 `0x0800_8000`，`VTOR` 应该写成什么值？写成 `0x0800_8100` 会有什么后果？
4. Bootloader 跳转 App 时，如果只跳转、不执行 `__set_MSP()`，程序会怎样？
5. F103 的 `0x0000_0000` 别名区在 BOOT0=1、BOOT1=0 时指向哪里？此时想用串口下载程序该怎么做？

<details>
<summary>参考答案（点击展开）</summary>

1. 从 `0x0000_0000` 取第 1 个字装入 **MSP**（初始主栈指针）；再从 `0x0000_0004` 取第 2 个字装入 **PC**（`Reset_Handler`）。先装栈后跳代码，是因为执行任何 C 代码前必须先有有效栈。
2. `.data` 有初值，但初值烧在 Flash 里，运行时必须位于 RAM 才能被改写，所以要"从 Flash 拷到 RAM"；`.bss` 本来就要求为 0，Flash 里不占空间，直接在 RAM 里清零即可。删掉后：全局变量初值缺失、未初始化变量为随机数，程序行为不确定。
3. `0x0800_8000`（0x200 的倍数）。写 `0x0800_8100` 时 bit[8] 被硬件忽略，实际生效为 `0x0800_8000`，若你以为是 `0x8100`，会误判对齐问题；更危险的是若表实际放在 `0x8100`，查表会取到错误函数指针。
4. App 会继续使用 Bootloader 的栈运行，两个程序的栈空间混用、局部变量互相覆盖，通常几毫秒到几秒内 HardFault 或数据错乱。
5. 指向系统存储器 `0x1FFFF000`，即 ST 出厂 Bootloader（USART1 串口 ISP）。此时用串口按 STM32 ISP 协议发送命令即可擦写 Flash；下载完把 BOOT0 拉低复位，程序从 Flash 运行。

</details>
