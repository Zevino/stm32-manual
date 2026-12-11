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

## 三、SystemInit 与启动文件

### 3.1 SystemInit() 做什么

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

## 四、CMSIS 提供的内核函数与位操作技巧

### 4.1 常用内核函数

| 函数 | 作用 |
|------|------|
| `__enable_irq()` / `__disable_irq()` | 开/关所有可屏蔽中断（PRIMASK） |
| `__NOP()` | 空操作，用于对齐时序 |
| `__WFI()` / `__WFE()` | 等待中断/等待事件（低功耗用） |
| `__NVIC_EnableIRQ(n)` | 使能某个外设中断 |
| `__NVIC_SetPriority(n, p)` | 设置中断优先级 |
| `__BKPT()` | 软断点，调试用 |
| `__get_PRIMASK()` / `__set_PRIMASK(x)` | 读/写 PRIMASK |

### 4.2 用宏封装寄存器位操作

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

### 4.3 位域读写的两种常见风格

```c
/* 风格一：读-改-写（先清后置），保留其它位 */
GPIOA->CRL &= ~(0x0FU << (0*4));   // 清空 PA0 的 4 位
GPIOA->CRL |=  (0x08U << (0*4));   // 写入新配置

/* 风格二：原子置位/复位用 BSRR（不会破坏其它位） */
GPIOC->BSRR = BIT(13);             // 置位 PC13
GPIOC->BSRR = BIT(13+16);          // 复位 PC13
```

> 逐位的配置含义、BSRR 为什么原子，详见 [GPIO 详解](/peripherals/gpio)。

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

<details>
<summary>参考答案（点击展开）</summary>

1. `GPIOA->ODR = 0x20` 是整寄存器写（把 ODR 其它位也清了）；`GPIOA->BSRR = (1<<5)` 是原子置位只改 bit5，其它位不受影响。中断安全场景必须用后者。
2. 因为寄存器是"硬件会自改"的内存，volatile 让编译器每次真实访问内存而不缓存/优化。例如轮询 `while(FLASH->ACR & BIT(3))`，若无 volatile，编译器可能把读取提出循环导致死等。
3. 因为 `#define GPIOA ((GPIO_TypeDef*)GPIOA_BASE)`，把无符号整型地址强转为结构体指针，故能用 `->` 访问成员。
4. `PERIPH_BASE (0x40000000)` → `APB2PERIPH_BASE (PERIPH_BASE+0x10000=0x40010000)` → `GPIOA_BASE (APB2PERIPH_BASE+0x0800=0x40010800)` → `GPIOA ((GPIO_TypeDef*)GPIOA_BASE)`。
5. 不能不对应。结构体成员按顺序连续排布，若与硬件寄存器偏移不符，`GPIOA->CRL` 就会读到错误的寄存器。所以 ST 头文件的结构体成员顺序必须精确匹配数据手册的寄存器偏移。

</details>
