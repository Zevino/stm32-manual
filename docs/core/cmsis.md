---
title: 寄存器编程与 CMSIS
outline: deep
---

# 寄存器编程与 CMSIS

## 学习目标

读完本章，你应该能够：

- 解释 CMSIS 标准的分层结构（Core / Device / Driver）；
- 说清 `GPIOA`、`RCC` 这些宏是如何从芯片外设基地址一层层推导出来的；
- 看懂 `stm32f103xb.h` 中外设寄存器组用 C 结构体映射的机制；
- 掌握 `SystemInit()`、`__disable_irq()` 等内核函数的作用；
- 用位域封装宏写出可读性好的寄存器操作。

---

## 一、CMSIS 是什么

CMSIS（**C**ortex **M**icrocontroller **S**oftware **I**nterface **S**tandard）是 ARM 为 Cortex-M 内核定义的一套**软件接口标准**。它把"芯片厂家各自为政的寄存器定义"统一成了**一致的头文件风格**，让同一套代码能更容易地在不同厂商（ST/NXP/Nordic…）的 Cortex-M 芯片间移植。

```mermaid
graph TD
    A[应用程序代码] 
    B[CMSIS-Driver 驱动层<br/>user APIs]
    C[CMSIS-Core 内核层<br/>CMSIS-Core header]
    D[设备头文件<br/>stm32f103xb.h / stm32f407xx.h]
    E[启动文件 + SystemInit]
    F[Cortex-M 内核 + 外设]
    A --> B --> C --> D --> E --> F
```

### 1.1 各层职责

| 层 | 内容 | 举例 |
|----|------|------|
| **CMSIS-Core** | 内核寄存器与函数 | `NVIC`、`SysTick`、`__disable_irq()`、`ITM` |
| **CMSIS-Device** | 具体芯片的厂商定义 | `stm32f103xb.h` 定义 `GPIOA`、`RCC` |
| **CMSIS-Driver** | 统一的外设驱动 API | `Driver_GPIO_Init()` 等 |
| **启动/System** | 复位向量、时钟初始化 | `startup_stm32f103xb.s`、`SystemInit()` |

---

## 二、寄存器到底怎么被 C 语言访问

这是理解寄存器编程**最关键**的一步：STM32 外设寄存器本质上就是**内存地址**。芯片把外设寄存器映射到地址空间的 `0x40000000` 区域，CPU 用指针读写这些地址，就是在读写外设寄存器。

### 2.1 从 0 到 GPIOA：地址推导链

ST 的头文件通过层层宏，把一个宏 `GPIOA` 定义成指向 GPIOA 寄存器组基地址的指针。链条如下（F103）：

```c
/* 第一步：总线外设基地址 */
#define PERIPH_BASE        ((uint32_t)0x40000000)

/* 第二步：APB2 外设挂在 PERIPH_BASE 之上（F103 的 GPIO 在 APB2） */
#define APB2PERIPH_BASE    (PERIPH_BASE + 0x10000)      /* 0x40010000 */

/* 第三步：GPIOA 端口基地址（相对 APB2 基址的偏移） */
#define GPIOA_BASE         (APB2PERIPH_BASE + 0x0800)   /* 0x40010800 */
```

验证一下：`0x40000000 + 0x10000 + 0x0800 = 0x40010800`，这正是 GPIOA 的基地址。

### 2.2 用结构体把寄存器组"排开"

光有基地址还不够，GPIO 有 7 个连续寄存器。ST 用一个**结构体**描述这组寄存器，让 `GPIOA->CRL`、`GPIOA->ODR` 这种写法成为可能：

```c
typedef struct
{
  __IO uint32_t CRL;   /* 0x00 配置低寄存器 */
  __IO uint32_t CRH;   /* 0x04 配置高寄存器 */
  __IO uint32_t IDR;   /* 0x08 输入数据寄存器 */
  __IO uint32_t ODR;   /* 0x0C 输出数据寄存器 */
  __IO uint32_t BSRR;  /* 0x10 置位/复位寄存器 */
  __IO uint32_t BRR;   /* 0x14 复位寄存器 */
  __IO uint32_t LCKR;  /* 0x18 锁定寄存器 */
} GPIO_TypeDef;
```

::: tip 结构体成员为什么就是寄存器
结构体成员在内存中是**连续摆放**的，且每个成员 4 字节（`uint32_t`）。所以 `&GPIO_TypeDef` 指向 0x40010800 时，`CRL` 就在 0x40010800、`CRH` 在 0x40010804……恰好与硬件寄存器偏移一一对应。芯片设计者就是按这个结构体布局来安排寄存器的。
:::

### 2.3 把基地址"翻译"成结构体指针

最后一步，用强制类型转换把基地址变成结构体指针：

```c
#define GPIOA              ((GPIO_TypeDef *)GPIOA_BASE)
```

于是 `GPIOA->ODR = (1U << 5)` 等价于往地址 `0x4001080C` 写入一个值——也就是写 ODR 寄存器。

### 2.4 `__IO` 是什么

`__IO` 展开为 `volatile`：

```c
#define __IO volatile
```

`volatile` 告诉编译器"这个变量可能在程序控制之外被硬件修改，**不要优化掉对它的读写**"。这正是 [调试技巧](/practice/debug-skills) 里反复强调的：循环等待寄存器标志时，若去掉 volatile，编译器可能在 -O2 下把"重复读取"优化成"只读一次"，导致死循环。

```c
/* 错误：无 volatile 时，编译器可能只读一次 RCC->CR，导致永远等不到 HSERDY */
while ((RCC->CR & RCC_CR_HSERDY) == 0) { }

/* 正确：stm32 头文件里 RCC->CR 本身就是 volatile 的，不会被优化 */
```

---

## 三、`volatile` 到底防住了什么（以及防不住什么）

这是嵌入式里最具"传说色彩"的关键字。先讲清它做什么，再讲清它不做什么。

### 3.1 volatile 做的三件事

```c
/* 1. 寄存器：每次访问都真正去读写地址 */
while ((RCC->CR & RCC_CR_HSERDY) == 0) { }   /* 必须有 volatile，否则被优化成只读一次 */

/* 2. ISR 与主循环共享的标志 */
volatile uint8_t g_rx_done;
void USART1_IRQHandler(void) { g_rx_done = 1; }

/* 3. 硬件会改写的内存（DMA 目标缓冲区） */
volatile uint16_t adc_dma_buf[8];
```

### 3.2 头文件里的 `__I` / `__O` / `__IO`

```c
/* CMSIS (core_cm3.h / core_cm7.h) 的定义 */
#define __I   volatile const   /* 只读：CPU 只许读 */
#define __O   volatile         /* 只写：CPU 只许写 */
#define __IO  volatile         /* 读写 */

/* ST 头文件里的寄存器成员就用它们声明 */
typedef struct {
    __IO uint32_t CR;       /* 控制寄存器：可读可写 */
    __IO uint32_t SR;       /* 状态：可读（硬件改写） */
    __IO uint32_t DR;       /* 数据寄存器 */
} USART_TypeDef;
```

::: tip 为什么 `__I` 里带 `const`
`__I`（`volatile const`）告诉编译器"这个地址 CPU 只读"，有人写它编译期就能报错 —— 一种免费的防错。注意 `volatile const` 依然**每次真实读取**；`const` 只禁止写。实际 ST 头文件里大部分状态寄存器都声明成 `__IO`（因为要"读它 + 写 1 清"），只有真只读的字段才用 `__I`。
:::

### 3.3 volatile **不**做的事

| 你以为它会做 | 实际上不会 | 正确做法 |
|-------------|-----------|---------|
| 保证读-改-写的原子性 | ❌ `g++` 仍是"读-加-写"三步 | 关中断、或用 `BSRR`、或用原子变量 |
| 保证多核/多 DMA 的**顺序** | ❌ 编译器与 CPU 都可能重排 | 内存屏障 `__DSB()`；外设写入后读回寄存器 |
| 让编译器不做**任何**优化 | ❌ 它只是"不许删除或合并对它的访问" | 需要边界时用 `asm volatile("" ::: "memory")` |

```c
/* ❌ 以为 volatile 能保护计数：中断里 ++，主循环里 --，仍会丢更新 */
volatile uint32_t cnt;
void ISR(void) { cnt++; }            /* 读-加-写三指令 */
/* 若主循环在 ISR 执行期间也改 cnt，其中一个更新会丢 */

/* ✅ 用原子操作 */
__disable_irq();
cnt--;
__enable_irq();
```

### 3.2 volatile **不**做的事

| 你以为它会做 | 实际上不会 | 正确做法 |
|-------------|-----------|---------|
| 保证读-改-写的原子性 | ❌ `g++` 仍是"读-加-写"三步 | 关中断、或用 `BSRR`、或用原子变量 |
| 保证多核/多 DMA 的**顺序** | ❌ 编译器与 CPU 都可能重排 | 内存屏障 `__DSB()`；外设写入后读回寄存器 |
| 让编译器不做**任何**优化 | ❌ 它只是"不许删除或合并对它的访问" | 需要边界时用 `asm volatile("" ::: "memory")` |

```c
/* ❌ 以为 volatile 能保护计数：中断里 ++，主循环里 --，仍会丢更新 */
volatile uint32_t cnt;
void ISR(void) { cnt++; }            /* 读-加-写三指令 */
/* 若主循环在 ISR 执行期间也改 cnt，其中一个更新会丢 */

/* ✅ 用原子操作 */
__disable_irq();
cnt--;
__enable_irq();
```

::: warning "volatile 修好了，但它本来不该 volatile"
典型症状：看到变量不更新就加 `volatile`，加上后"好了"。但有些情况它是**掩盖了真问题**：
- 循环里等的是两个变量的组合 → 单个 volatile 不保证它们顺序一致；
- 多字节（32/64 位）结构体在读的时候被中断改了 → volatile 不保证原子性，可能读到"半新半旧"。

真正的修复是加锁/关中断/使用原子变量，不是"多写几个 volatile"。
:::

### 3.3 硬件层面的顺序：`__DSB` / `__ISB`

```c
/* 外设配置后立刻启用（如关时钟再开时钟、改 MPU 后），加 API 保证顺序 */
RCC->APB2ENR |= RCC_APB2ENR_IOPAEN;
(void)RCC->APB2ENR;      /* 简易"读回"屏障（很多例子这么写）*/
__DSB();                 /* 正式的内存屏障：确保先前的访问完成 */
__ISB();                 /* 清指令流水线，确保后续指令取新的 */
```

| 指令 | 含义 | 典型用途 |
|------|------|---------|
| `__DSB()` | 数据同步：等之前的所有内存访问完成 | 改时钟/MPU/向量表之后 |
| `__ISB()` | 指令同步：清流水线 | 修改代码/向量表/系统控制寄存器之后 |
| `__DMB()` | 数据内存屏障：保证访问顺序，不要求完成 | DMA 描述符更新前后 |
| `__WFI()` / `__WFE()` | 等待中断/事件 | 低功耗睡眠 |

::: danger 忘了 `__DSB` 的典型症状
1. 改完 MPU / 时钟后，某条配置"似乎没生效"；
2. 把代码拷进 RAM 后跳过去，执行的是**旧指令**（I-Cache 或流水线残留）；
3. 在"配置 Flash 等待周期"之后立刻跳到高主频，偶发死机。

这些在 F103 上少出现（写缓冲弱），在 F4/H7 上更明显。**规则：改系统级配置后一律加 `__DSB` + `__ISB`**。
:::

---

## 四、SystemInit 与启动文件

### 4.1 SystemInit() 做什么

每个 STM32 工程都会调用 `SystemInit()`，它做两件事：

1. **设置 Flash 等待周期**（取决于目标主频）；
2. 把系统时钟设置为 HSI 或 HSE/PLL（取决于 `#define` 的 `SYSCLK_FREQ_xx`）。

CubeMX 生成的代码里，`SystemClock_Config()`（见 [时钟系统](/core/clocks)）才是真正把主频配到 72 MHz 的地方；`SystemInit()` 通常只用 HSI 兜底启动。两者的分工要在心里分清。

### 3.2 复位向量与启动流程

芯片上电后 CPU 从**复位向量**处开始执行。Cortex-M 的启动动作很特殊：

```
1. CPU 从地址 0x00000000 读取主堆栈指针 (MSP) 初值
2. CPU 从地址 0x00000004 读取复位向量 (Reset_Handler)
3. 跳转到 Reset_Handler 执行
4. Reset_Handler 调用 SystemInit() → 把 .data 拷贝到 RAM、清 .bss → 调 main()
```

这里的"向量表"（`startup_stm32f103xb.s` 里的 `__Vectors`）是一个地址表，第一个字是 MSP，第二个字是复位函数地址，之后按顺序是各中断服务函数地址。见 [内存映射与启动流程](/core/memory-map)。

---

## 五、CMSIS 提供的内核函数与位操作技巧

### 5.1 常用内核函数

| 函数 | 作用 |
|------|------|
| `__enable_irq()` / `__disable_irq()` | 开/关所有可屏蔽中断（PRIMASK） |
| `__NOP()` | 空操作，用于对齐时序 |
| `__WFI()` / `__WFE()` | 等待中断/等待事件（低功耗用） |
| `__NVIC_EnableIRQ(n)` | 使能某个外设中断 |
| `__NVIC_SetPriority(n, p)` | 设置中断优先级（自动处理位移） |
| `__BKPT()` | 软断点，调试用 |
| `__get_PRIMASK()` / `__set_PRIMASK(x)` | 读/写 PRIMASK |
| `NVIC_SystemReset()` | 软件复位（写 AIRCR.SYSRESETREQ） |
| `__DSB()` / `__ISB()` / `__DMB()` | 内存屏障（见 3.3） |
| `__CLZ(x)` | 前导零个数（求"最高有效位"、快速 log2） |
| `__REV(x)` | 字节序反转（大小端转换） |
| `__RBIT(x)` | 全位反转 |
| `__get_MSP()` / `__set_MSP(x)` | 读/写主栈指针（跳转 Bootloader 用） |

::: tip 系统复位与"复位后判断原因"
`NVIC_SystemReset()` 是干净的软件复位。复位原因要靠 `RCC->CSR` 标志（POR/PIN/IWDG/WWDG/SW...）判断，**且读完必须清**（`RMVF=1`），否则下次读到的还是旧标志。
:::

```c
/* 把 sysclk 频率用 __CLZ 估算，或按频率档位分情况 */
uint32_t approx_log2(uint32_t v)
{
    return 31U - __CLZ(v);
}
```

### 5.2 用宏封装寄存器位操作

裸位操作可读性差，工程上常用宏封装：

```c
/* 单个位封装 */
#define BIT(n)        (1UL << (n))

#define GPIO_PIN_SET(port, pin)   do{ (port)->BSRR = BIT(pin); }while(0)
#define GPIO_PIN_CLR(port, pin)   do{ (port)->BSRR = BIT(pin+16); }while(0)
#define GPIO_PIN_TOGGLE(port,pin) do{ (port)->ODR ^= BIT(pin); }while(0)

/* 使用 */
GPIO_PIN_SET(GPIOC, 13);   // PC13 输出高
GPIO_PIN_CLR(GPIOC, 13);   // PC13 输出低
```

::: warning 为什么用 do{...}while(0)
宏加 `do{}while(0)` 包裹，可以避免 `if` 语句下只执行第一条的经典错误，并且末尾必须有分号。这是嵌入式里封装多条语句宏的标准手法。
:::

::: danger `GPIO_PIN_TOGGLE` 的隐患
`ODR ^= BIT(pin)` 是读-改-写：若中断同时改同一端口的另一个引脚，可能丢更新。对本引脚自身是安全的（最终状态一定翻转），但同端口并发操作时要警惕。要求严格的场合：用临界区包裹，或改用"读 IDR → 写 BSRR 置位/复位"。

宏在 F4/H7 上可以继续沿用：`BSRR` 的高低 16 位语义完全一致（F4 还有只写复位的 `BRR`，等价于 BSRR 高位）。真正需要改的是**配置寄存器**（CRL/CRH → MODER/AFR），而不是输出宏。
:::

### 5.3 位域读写的两种常见风格

```c
/* 风格一：读-改-写（先清后置），保留其它位 */
GPIOA->CRL &= ~(0x0FU << (0*4));   // 清空 PA0 的 4 位
GPIOA->CRL |=  (0x08U << (0*4));   // 写入新配置

/* 风格二：原子置位/复位用 BSRR（不会破坏其它位） */
GPIOC->BSRR = BIT(13);             // 置位 PC13
GPIOC->BSRR = BIT(13+16);          // 复位 PC13
```

> 逐位的配置含义、BSRR 为什么原子，详见 [GPIO 详解](/peripherals/gpio)。

### 5.4 一个真实的陷阱：位域移位常量写错

```c
/* ❌ 想看 RCC->CFGR 的 SWS[3:2]，写成了 0x3U << 2 （=0xC）看起来对，
      但比较时用了 != RCC_CFGR_SWS_PLL，而 RCC_CFGR_SWS_PLL 是 (0x2U << 2) = 0x8 */
while ((RCC->CFGR & (0x3U << 2)) != RCC_CFGR_SWS_PLL) { }   /* 对 */

/* ❌ 下面这种：宏名写错或位移写错，编译期不报错，运行时死等 */
while ((RCC->CFGR & RCC_CFGR_SWS) != (2U << 3)) { }        /* 错误位移，0x10 vs 0x8 */

/* ✅ 永远用头文件的宏，不要手算位移 */
while ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_PLL) { }
```

::: tip 怎么快速确认"位域比较式"对
- 在调试器里，看表达式的**值**（Watch 窗口）是否符合预期；
- 把宏展开写下来：`RCC_CFGR_SWS_PLL` = `0x2 << 2` = `0x8`；
- 用 `_Pos` 与 `_Msk` 系列宏时（如 `RCC_CFGR_SWS_Pos`、`RCC_CFGR_SWS_Msk`）注意 `_Pos` 是起点、`_Msk` 是掩码，差一个"已移动"的区别。
:::

---

## 五、裸地址 vs 结构体指针

网上有些老代码用裸地址，例如：

```c
*(volatile uint32_t*)0x4001080C = 0xFFFF;   // 直接写 ODR
```

- **裸地址**：不依赖头文件，适合"极简讲解底层"，但可读性差、易写错地址、无法利用编译期类型检查；
- **结构体指针**（`GPIOA->ODR`）：ST 官方与绝大多数工程采用，可读、可维护、能类型检查。

**本手册统一采用 CMSIS 结构体指针风格**，裸地址仅在讲内存映射时出现。

---

## 思考题

1. `GPIOA->ODR = 0x20;` 和 `GPIOA->BSRR = (1<<5);` 写 ODR 的方式有什么本质区别？
2. `__IO`（volatile）为什么在寄存器操作里必不可少？举一个编译器可能优化掉的例子。
3. 为什么 `GPIOA` 可以像结构体指针一样用 `->`？它背后是什么类型转换？
4. F103 的 GPIOA 基地址是 0x40010800，请写出从 `PERIPH_BASE` 推导它的完整宏链条。
5. 结构体 `GPIO_TypeDef` 的成员顺序能和硬件寄存器偏移不对应吗？为什么？
6. `volatile` 是否保证 `cnt++` 是原子的？中断与主循环同时修改它会发生什么？
7. 修改 MPU 配置后为什么需要 `__DSB()` + `__ISB()`？只写 volatile 不够吗？
8. 为什么宏里手算的位移常量（如 `2U << 3`）比用头文件宏更容易出错？

<details>
<summary>参考答案（点击展开）</summary>

1. `GPIOA->ODR = 0x20` 是整寄存器写（把 ODR 其它位也清了）；`GPIOA->BSRR = (1<<5)` 是原子置位只改 bit5，其它位不受影响。中断安全场景必须用后者。
2. 因为寄存器是"硬件会自改"的内存，volatile 让编译器每次真实访问内存而不缓存/优化。例如轮询 `while(FLASH->ACR & BIT(3))`，若无 volatile，编译器可能把读取提出循环导致死等。
3. 因为 `#define GPIOA ((GPIO_TypeDef*)GPIOA_BASE)`，把无符号整型地址强转为结构体指针，故能用 `->` 访问成员。
4. `PERIPH_BASE (0x40000000)` → `APB2PERIPH_BASE (PERIPH_BASE+0x10000=0x40010000)` → `GPIOA_BASE (APB2PERIPH_BASE+0x0800=0x40010800)` → `GPIOA ((GPIO_TypeDef*)GPIOA_BASE)`。
5. 不能不对应。结构体成员按顺序连续排布，若与硬件寄存器偏移不符，`GPIOA->CRL` 就会读到错误的寄存器。所以 ST 头文件的结构体成员顺序必须精确匹配数据手册的寄存器偏移。
6. 不保证。`cnt++` 编译成"读内存 → 加 1 → 写回"三条指令，中断可在任何一条之间插入。若中断也改同一变量，可能两边都读到旧值、各写一次新值，结果少计一次。需要关中断、原子指令或让两者各管一个变量（单写者原则）。
7. 不够。volatile 只约束"对某个变量的访问不被缓存/删除"，不保证多独立内存访问的先后可见顺序，也不清指令流水线。MPU 改了之后 Cache 里可能已有旧属性下的缓存行，流水线里也可能有预取的旧指令，所以必须 `__DSB()`（等访问完成）+ `__ISB()`（清流水线）。
8. 因为手算常把"字段起始位置"与"已移位后的掩码"混淆（`_Pos` 与 `_Msk`），或者把 3 位字段的掩码写成 0x3 而忘了移位。写错时编译通过、运行死等，极难发现。用头文件的 `RCC_CFGR_SWS_PLL` 这类宏能避免。

</details>
