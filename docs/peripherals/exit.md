---
title: 外部中断 EXTI/AFIO
outline: deep
---

# 外部中断 EXTI/AFIO

## 学习目标

读完本章，你应该能够：

- 画出 EXTI 的完整信号通路：引脚 → 复用选择（AFIO/SYSCFG）→ 边沿检测 → 挂起 → NVIC → ISR；
- 解释"每根 EXTI 线只能映射到一个引脚"的含义，并正确使用 `AFIO_EXTICR`/`SYSCFG_EXTICR` 完成映射；
- 手写寄存器代码实现按键下降沿中断（含 NVIC 使能、`EXTI_PR` 清中断），并说明为什么清中断必须写 1；
- 用 HAL 的 `GPIO_MODE_IT_FALLING` + `HAL_GPIO_EXTI_IRQHandler` 实现同样功能，知道 HAL 内部帮你做了什么；
- 列举中断服务函数里不能做的危险操作，给出替代方案，并用排错表定位"中断不进 / 反复进中断"两类典型故障。

---

## 一、硬件原理

### 1.1 EXTI 在系统中的位置

EXTI（External Interrupt/Event controller，外部中断/事件控制器）本身**不负责"选引脚"**，它只负责"**检测边沿、置挂起位、向 NVIC 请求中断**"。选引脚这件事，F1 由 `AFIO` 完成，F4/H7 由 `SYSCFG` 完成。

```mermaid
graph LR
    A[PA0 / PB0 / PC0 ...<br/>16 个候选引脚] --> B[AFIO_EXTICR1 (F1)<br/>SYSCFG_EXTICR1 (F4/H7)<br/>二选一选择器]
    B --> C[EXTI0 线<br/>上升/下降沿检测]
    C --> D[EXTI_PR 挂起位]
    D --> E[NVIC EXTI0_IRQn]
    E --> F[EXTI0_IRQHandler]
```

关键结论：

1. **EXTI0~EXTI15 共 16 根"外部线"，每根线只能接一个引脚**。你想同时中断 PA0 和 PB0？做不到——两者共用 EXTI0，必须二选一。
2. `EXTI16~23` 不是引脚线，而是片内信号（PVD、RTC 闹钟、USB 唤醒、以太网唤醒、COMP1/2）；映射寄存器每线只有 4 位，0~15 共 16 种取值，对应 A~I 端口。

### 1.2 EXTI0~15 的引脚映射（以 EXTI0 为例）

`EXTI0` 可以映射到 PA0、PB0、PC0…PI0 中的**任意一个**，但同时只能选一个：

| 端口 | PA0 | PB0 | PC0 | PD0 | PE0 | PF0 | PG0 | PH0 | PI0 |
|------|-----|-----|-----|-----|-----|-----|-----|-----|-----|
| 映射值 | `0000` | `0001` | `0010` | `0011` | `0100` | `0101` | `0110` | `0111` | `1000` |
| F103 可用 | ✅ | ✅ | ✅ | ✅ | ❌(无 PE) | ❌(无 PF) | ❌ | ❌ | ❌ |
| F407/H743 可用 | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ⚠️(F407 无 PI) |

（`EXTI1` 对应 PA1/PB1/…，`EXTI4` 对应 PA4/PB4/…，以此类推，直到 `EXTI15` 对应 PA15/PB15/…。）

::: warning 每根线只能映射一个引脚 —— 这是初学者第一大坑
假设你要用 PA0 和 PB0 同时做外部中断：**硬件上不可能**。两种解决办法：

1. 换引脚：把第二个按键挪到 PA1/PB1，用 `EXTI1`；
2. 软件轮询：两个按键都接 EXTI0 不行，那就干脆都不用中断，主循环读 `IDR`。

反过来，如果你配了 `EXTI0 ← PB0`，却把按键接在 PA0 上，那么**中断永远不会触发**——因为 EXTI0 根本没在看 PA0。
:::

### 1.3 完整信号路径

```
按键按下 → GPIO 输入引脚 → AFIO/SYSCFG 选择器（本线连到哪个端口）
  → EXTI 边沿检测器（与 RTSR/FTSR 比对）→ EXTI_PR.n 置 1（挂起）
  → IMR.n=1 时向 NVIC 发出 EXTI0_IRQn 请求 → NVIC 放行（ISER + 优先级）
  → CPU 压栈跳转 EXTI0_IRQHandler → ISR 处理并写 1 清 PR → 返回主程序
```

### 1.4 事件（Event）与中断（Interrupt）的区别

EXTI 有两条输出：**中断**（`IMR` 置 1，走 NVIC 进 ISR，必须软件清 `PR`）和**事件**（`EMR` 置 1，不进 CPU，硬件自动清，用于"零 CPU 干预"的联动，如 EXTI 上升沿直接触发 ADC）。日常 95% 的场景用中断。

双沿中断则是 `RTSR` 与 `FTSR` **同时使能**：上升沿、下降沿都会置同一个 `PR` 位，ISR 里必须读 `IDR` 才知道刚才发生的是按下还是松开。

---

## 二、寄存器精讲

### 2.1 EXTI 寄存器组（F103，基地址 `0x4001_0400`）

| 偏移 | 名称 | 全称 | 关键位（复位值） | 含义 |
|------|------|------|-----------------|------|
| 0x00 | `IMR` | Interrupt Mask Register | `bit0~23`（0） | 1 = 允许该线中断请求 |
| 0x04 | `EMR` | Event Mask Register | `bit0~23`（0） | 1 = 允许该线事件输出（与 IMR 独立） |
| 0x08 | `RTSR` | Rising Trigger Selection | `bit0~23`（0） | 1 = 检测到**低→高**跳变置 `PR` |
| 0x0C | `FTSR` | Falling Trigger Selection | `bit0~23`（0） | 1 = 检测到**高→低**跳变置 `PR` |
| 0x10 | `SWIER` | Software Interrupt Event | `bit0~23`（0） | 写 1 置挂起（软件模拟一次边沿） |
| 0x14 | `PR` | Pending Register | `bit0~23`（0） | 1 = 未处理的挂起；**写 0 无效，写 1 清零** |

以 `bit0`（EXTI0）为例逐位解读：`IMR.0=1` 放行中断、`RTSR.0=1` 认上升沿、`FTSR.0=1` 认下降沿、`PR.0=1` 表示有待处理事件、`SWIER.0` 写 1 可在没有外部引脚动作时人为触发一次中断。

::: tip 为什么 PR 是"写 1 清零"而不是"写 0 清零"
`PR` 是"事件发生 → 置位，软件处理 → 清除"的握手寄存器。若用写 0 清除，那么"写 0"这个动作本身就可能与"硬件置 1"竞争：硬件在你写的瞬间又置 1，你就永远清不掉。**写 1 清零（W1C）语义下，"我承认了这次事件"与"新事件到达"互不干扰**——新事件照样置 1，你的清除只作用于写之前的状态。W1C 是外设中断类寄存器的通用约定（同理还有 `USART_SR` 的 `ORE`、`TIMx_SR` 的 `UIF`）。
:::

::: danger ❌ 常见错误：用 = 0 清中断

```c
// ❌ 错误：写 0 对 PR 无效，中断标志永远挂着 → 一退出 ISR 立刻再进，死循环
EXTI->PR = 0;

// ✅ 正确：写 1 清除对应位（直接写位掩码最清晰）
EXTI->PR = (1U << 0);  // 清除 EXTI0 挂起
```

:::

### 2.2 AFIO_EXTICR1~4（F1 的引脚选择器）

F1 的 `AFIO` 基地址 `0x4001_0000`，`EXTICR` 共 4 个，每个 32 位但只用低 16 位，**每线 4 位**：

| 寄存器 | 覆盖的 EXTI 线 | 位域位置 |
|--------|---------------|---------|
| `EXTICR1` | EXTI0 ~ EXTI3 | bit[3:0] / [7:4] / [11:8] / [15:12] |
| `EXTICR2` | EXTI4 ~ EXTI7 | 同上规律 |
| `EXTICR3` | EXTI8 ~ EXTI11 | 同上规律 |
| `EXTICR4` | EXTI12 ~ EXTI15 | 同上规律 |

**取值表（4 位编码）**：`0x0`=GPIOA、`0x1`=GPIOB、`0x2`=GPIOC、`0x3`=GPIOD、`0x4`=GPIOE、`0x5`=GPIOF、`0x6`=GPIOG、`0x7`=GPIOH、`0x8`=GPIOI。

**实例**（EXTI0 选 PB0、EXTI5 选 PC5 —— 注意 EXTI5 在 `EXTICR2` 的 bit[7:4]，因为 EXTICR2 管 EXTI4~7）：

```c
AFIO->EXTICR[0] &= ~(0xFU << 0);   // EXTI0：清零
AFIO->EXTICR[0] |=  (0x1U << 0);   // 0001 = GPIOB → EXTI0 ← PB0

AFIO->EXTICR[1] &= ~(0xFU << 4);   // EXTI5：EXTICR2 第 2 个 nibble
AFIO->EXTICR[1] |=  (0x2U << 4);   // 0010 = GPIOC → EXTI5 ← PC5
```

::: warning F1 必须先开 AFIO 时钟
`AFIO` 挂在 APB2 上，**不开时钟就写 `EXTICR`，写进去的值根本不生效**（读回也是复位值）——这是"中断不进"的头号原因：`RCC->APB2ENR |= RCC_APB2ENR_AFIOEN;`（bit0），写完读回一次做屏障。
:::

### 2.3 F4/H7 的 SYSCFG_EXTICR（差异对照）

F4/H7 **没有 AFIO 外设**，引脚选择搬进了 `SYSCFG`（系统配置控制器），寄存器仍叫 `EXTICR1~4`，位域规律完全一样，只是基地址和时钟变了：

| 项目 | F103 (F1) | F407 (F4) / H743 (H7) |
|------|-----------|----------------------|
| 选择器外设 | `AFIO` | `SYSCFG` |
| 寄存器名 | `AFIO_EXTICR1~4` | `SYSCFG_EXTICR1~4` |
| 基地址 | `0x4001_0000` | F4: `0x4001_3800`；H7: `0x5000_0000`（SYSCFG 在 D3 域） |
| 时钟使能 | `RCC->APB2ENR \|= AFIOEN`（bit0） | F4: `RCC->APB2ENR \|= SYSCFGEN`（bit14）；H7: `RCC->APB4ENR \|= SYSCFGEN` |
| 可映射端口 | A~G（F103 实际只到 C） | A~I（EXTICR 的 4 位编码同表） |

::: code-group

```c [F103：EXTI0 ← PB0]
RCC->APB2ENR    |= RCC_APB2ENR_AFIOEN;      // ① 开 AFIO 时钟（bit0）
AFIO->EXTICR[0] &= ~(0xFU << 0);            // ② EXTI0 选择 PB
AFIO->EXTICR[0] |=  (0x1U << 0);
```

```c [F407：EXTI0 ← PB0]
RCC->APB2ENR     |= RCC_APB2ENR_SYSCFGEN;   // ① 开 SYSCFG 时钟（F4 是 bit14）
SYSCFG->EXTICR[0] &= ~(0xFU << 0);          // ② EXTI0 选择 PB
SYSCFG->EXTICR[0] |=  (0x1U << 0);
```

:::

### 2.4 NVIC：EXTI 使能的最后一步

配好 EXTI 只是"外设侧"准备完毕，还要让 **NVIC** 放行：`NVIC_SetPriority(EXTI0_IRQn, 1);` + `NVIC_EnableIRQ(EXTI0_IRQn);`（裸写法等价于 `NVIC->ISER[0] = (1U << 6);`，EXTI0_IRQn = 6）。

**F103 外部中断向量号速查：** `EXTI0~EXTI4` = IRQ6~IRQ10（各自独立 ISR）；`EXTI9_5` = IRQ23；`EXTI15_10` = IRQ40；`PVD` = 2；`RTCAlarm` = 41；`USBWakeUp` = 42。

::: warning EXTI5~9、EXTI10~15 是"合并中断"
F103 上 EXTI5~EXTI9 共享 **一个** ISR：`EXTI9_5_IRQHandler`，EXTI10~EXTI15 共享 `EXTI15_10_IRQHandler`。进 ISR 后必须读 `EXTI->PR` 判断到底是哪一位挂起了，再逐个清。**只有 EXTI0~4 有各自独立的 ISR**，F4/H7 的向量表安排与此相同。
:::

---

## 三、代码实战

**硬件约定**（F103C8T6 Blue Pill）：

- 按键接 **PA0**，另一端接地，PA0 配置为上拉输入：按下 = 0（下降沿），松开 = 1（上升沿）；
- LED 接 **PC13**，低电平点亮；
- 每次按下按键，LED 翻转一次。

### 3.1 寄存器版：按键下降沿中断

```c [寄存器版 · F103]
#include "stm32f103xb.h"

/* LED 初始化：PC13 推挽输出 2 MHz，初始熄灭（输出 1） */
static void LED_Init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_IOPCEN;
    (void)RCC->APB2ENR;

    GPIOC->CRH &= ~(0xFU << (13 * 4));   // PC13 在 CRH，位域 bit[55:52]
    GPIOC->CRH |=  (0x2U << (13 * 4));   // CNF=00 推挽, MODE=10 → 2 MHz
    GPIOC->BSRR = (1U << 13);            // 先熄灭（板载 LED 低电平点亮）
}

/* PA0 上拉输入 + EXTI0 下降沿中断 + NVIC */
static void Key_EXTI_Init(void)
{
    /* 1. 开时钟：GPIOA 和 AFIO 都在 APB2（F1 的 EXTI 本身无时钟位） */
    RCC->APB2ENR |= RCC_APB2ENR_IOPAEN | RCC_APB2ENR_AFIOEN;
    (void)RCC->APB2ENR;

    /* 2. PA0 = 上拉输入：CNF=10, MODE=00 → 0x8；ODR.0=1 使能内部上拉 */
    GPIOA->CRL &= ~(0xFU << (0 * 4));
    GPIOA->CRL |=  (0x8U << (0 * 4));
    GPIOA->ODR  |=  (1U << 0);

    /* 3. 引脚选择：EXTI0 ← PA0（复位值就是 0=PA0，显式清一遍防残留配置） */
    AFIO->EXTICR[0] &= ~(0xFU << 0);     // 清零 → 0000 = GPIOA

    /* 4. 边沿选择：只要下降沿（按键按下瞬间） */
    EXTI->FTSR |=  (1U << 0);            // 下降沿触发
    EXTI->RTSR &= ~(1U << 0);            // 关闭上升沿

    /* 5. 清残留挂起位：不清的话使能中断后会立刻误进一次 */
    EXTI->PR = (1U << 0);

    /* 6. 打开中断屏蔽：IMR.0 = 1（这一步最容易忘！） */
    EXTI->IMR |= (1U << 0);

    /* 7. NVIC：设优先级 + 使能 IRQ6 */
    NVIC_SetPriority(EXTI0_IRQn, 1);
    NVIC_EnableIRQ(EXTI0_IRQn);
}

/* EXTI0 中断服务函数：名字必须与启动文件 startup_stm32f103xb.s 里的一致 */
void EXTI0_IRQHandler(void)
{
    if (EXTI->PR & (1U << 0)) {          // 确认是 EXTI0 挂起（合并中断里必须判断）
        EXTI->PR = (1U << 0);            // 写 1 清挂起（尽早清，消抖交给主循环）
        GPIOC->BSRR = (GPIOC->ODR & (1U << 13))   // 用 BSRR 原子翻转 LED
                    ? (1U << (13 + 16))  // 当前亮 → 灭
                    : (1U << 13);        // 当前灭 → 亮
    }
}

int main(void)
{
    LED_Init();
    Key_EXTI_Init();

    while (1) {
        /* 主循环保持空闲：所有按键动作由中断驱动 */
        __WFI();                         // 等待中断，降低功耗（可选）
    }
}
```

### 3.2 HAL 版：`GPIO_MODE_IT_FALLING` + `EXTI0_IRQHandler`

::: code-group

```c [HAL 版 · F103]
#include "stm32f1xx_hal.h"

static void GPIO_Init(void)
{
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();

    GPIO_InitTypeDef s = {0};

    /* LED：PC13 推挽输出 */
    s.Pin   = GPIO_PIN_13;
    s.Mode  = GPIO_MODE_OUTPUT_PP;
    s.Pull  = GPIO_NOPULL;
    s.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOC, &s);
    HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_SET);   // 熄灭

    /* 按键：PA0 下降沿中断。HAL 在这里帮你做了 5 件事：
     *   ① 配 GPIO 为输入+上拉；② 开 AFIO/SYSCFG 时钟；
     *   ③ 写 EXTICR 选择 PA0；④ 写 FTSR/IMR、清 PR；
     *   ⑤ NVIC_SetPriority + NVIC_EnableIRQ(EXTI0_IRQn) */
    s.Pin  = GPIO_PIN_0;
    s.Mode  = GPIO_MODE_IT_FALLING;      // 下降沿中断
    s.Pull  = GPIO_PULLUP;
    HAL_GPIO_Init(GPIOA, &s);
}

/* 全局标志：ISR 置位，主循环处理（中断里只做最少的事） */
volatile uint8_t g_key_flag = 0;

/* 用户回调：所有 EXTI 中断最终都汇聚到这里，通过 GPIO_Pin 区分来源 */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
    if (GPIO_Pin == GPIO_PIN_0) {
        g_key_flag = 1;                  // 只置标志，不做耗时操作
    }
}

/* 启动文件里已有的弱定义，必须原样覆盖。
 * HAL_GPIO_EXTI_IRQHandler 内部：读 PR → 调用户回调 → 写 PR 清挂起 */
void EXTI0_IRQHandler(void)
{
    HAL_GPIO_EXTI_IRQHandler(GPIO_PIN_0);
}

int main(void)
{
    HAL_Init();
    GPIO_Init();

    while (1) {
        if (g_key_flag) {
            g_key_flag = 0;              // 先清标志再处理，避免丢失下一次按键
            HAL_GPIO_TogglePin(GPIOC, GPIO_PIN_13);
            /* 实际产品在这里加 20 ms 消抖 + EXTI->IMR 关断再延时重开 */
        }
    }
}
```

:::

### 3.3 HAL 调用 → 寄存器操作对照

| HAL 调用 | 背后的寄存器操作 |
|----------|-----------------|
| `s.Mode = GPIO_MODE_IT_FALLING` | `FTSR.n=1, RTSR.n=0, IMR.n=1, PR.n=1(清)` |
| `s.Pull = GPIO_PULLUP`（输入态） | `CRL.CNF=10` + `ODR.n=1`（F4 为 `PUPDR=01`） |
| `HAL_GPIO_Init` 中开启选择 | F1: `AFIO_EXTICR`；F4: `SYSCFG_EXTICR`（含开时钟） |
| `NVIC_EnableIRQ` | 由 HAL 在 `HAL_GPIO_Init` 内调用（`stm32f1xx_hal_gpio.c`） |
| `EXTI0_IRQHandler` → `HAL_GPIO_EXTI_IRQHandler` | 读 `EXTI->PR`，调 `HAL_GPIO_EXTI_Callback`，写 `PR` 清零 |

### 3.4 双沿中断（按下、松开都响应）

```c
/* F103 寄存器版：RTSR 和 FTSR 同时置 1 */
EXTI->RTSR |= (1U << 0);   // 上升沿（松开）
EXTI->FTSR |= (1U << 0);   // 下降沿（按下）
EXTI->IMR  |= (1U << 0);

void EXTI0_IRQHandler(void)
{
    if (EXTI->PR & (1U << 0)) {
        EXTI->PR = (1U << 0);                 // 先清挂起
        if (GPIOA->IDR & (1U << 0)) { /* 高 → 上升沿 → 松开 */ }
        else                          { /* 低 → 下降沿 → 按下 */ }
    }
}
```

HAL 版对应 `s.Mode = GPIO_MODE_IT_RISING_FALLING`。

::: warning 双沿中断的消抖更麻烦
双沿模式下一次按键会产生**两次中断**（按下 + 松开），加上抖动可能 10 次以上。推荐做法：ISR 里只清挂起 + 记时间戳，主循环用 `HAL_GetTick()` 判断距上次事件是否超过 20 ms 再确认。
:::

### 3.5 ❌ 中断里不能做的危险操作

| 危险操作 | 为什么危险 | ✅ 正确做法 |
|----------|-----------|-----------|
| `HAL_Delay(20)` 消抖 | `HAL_Delay` 依赖 SysTick 中断；若当前中断优先级 ≥ SysTick，**死锁**（SysTick 进不来，Delay 永不返回） | ISR 里记 `HAL_GetTick()`，主循环判断时间差消抖 |
| `printf("key")` | 串口轮询发送逐字节阻塞，几十微秒到毫秒级；高频中断会把主程序饿死，还可能重入 `fputc` 导致数据错乱 | ISR 置标志，主循环里 `printf` |
| `while` 长循环 / 浮点运算 | 拉长中断响应时间，影响其他中断（如定时器、串口）的实时性 | ISR 只置位/入队，耗时逻辑放主循环或另一个低优先级中断 |
| 在 ISR 里再开同级中断 | 同优先级不能嵌套，会直接阻塞 | 需要嵌套就配置抢占优先级分组 |
| 修改被主循环共享的变量不加 `volatile` | 编译器优化后主循环可能永远读到旧值 | 所有 ISR 与主循环共享的变量声明 `volatile` |
| 忘记清 `PR` 就退出 | 一退出立刻再次触发 → 程序看似"卡死"在 ISR 里 | 进 ISR 第一件事就是 `EXTI->PR = (1U << n)` |

---

## 四、系列差异：F1 vs F4 vs F7 vs H7

| 项目 | F1 (F103) | F4 (F407) | F7 (F746) | H7 (H743) |
|------|-----------|-----------|-----------|-----------|
| 引脚选择外设 | `AFIO` | `SYSCFG` | `SYSCFG` | `SYSCFG`（D3 域） |
| 时钟使能 | `APB2ENR.AFIOEN` bit0 | `APB2ENR.SYSCFGEN` bit14 | `APB2ENR.SYSCFGEN` | `APB4ENR.SYSCFGEN` |
| 寄存器 | `AFIO_EXTICR1~4` | `SYSCFG_EXTICR1~4` | 同 F4 | 同 F4 |
| EXTI 线数 | 0~23 | 0~23 | 0~23 | 0~23 |
| 独立 ISR（0~4） | EXTI0~4 各自独立 | 同 F1 | 同 F1 | 同 F1 |
| 合并 ISR | EXTI9_5、EXTI15_10 | 同 F1 | 同 F1 | 同 F1 |
| 可映射端口 | A~G（F103 仅 A~C，F105/107 到 G） | A~I | A~I | A~K（部分封装） |
| GPIO 模式寄存器 | `CRL/CRH`（上拉需配合 `ODR`） | `MODER/PUPDR` | `MODER/PUPDR` | `MODER/PUPDR` |
| HAL GPIO 时钟宏 | `__HAL_RCC_AFIO_CLK_ENABLE` | `__HAL_RCC_SYSCFG_CLK_ENABLE` | 同 F4 | `__HAL_RCC_SYSCFG_CLK_ENABLE` |

**迁移要点（F103 → F407）**：只改两处——宏名与结构体名，`EXTICR` 位域完全一致：

```c
RCC->APB2ENR   |= RCC_APB2ENR_AFIOEN;     // F103：开 AFIO
AFIO->EXTICR[0] |= 0x1U;

RCC->APB2ENR    |= RCC_APB2ENR_SYSCFGEN;  // F407：改开 SYSCFG
SYSCFG->EXTICR[0] |= 0x1U;
// GPIO 输入模式也要改：F1 需 ODR=1 配上拉，F4 直接 PUPDR=01
```

HAL 代码则**几乎不用改**：`GPIO_MODE_IT_FALLING`、`HAL_GPIO_EXTI_Callback`、`EXTI0_IRQHandler` 三个符号在 F1/F4/F7/H7 上完全一致——这正是 HAL 存在的意义。

---

## 五、调试与排错

### 5.1 现象 → 原因对照表

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| 按下按键程序完全没反应 | ① AFIO/SYSCFG 时钟没开 | 调试器看 `RCC->APB2ENR` 的 bit0（F1）/ bit14（F4）是否为 1 |
| | ② `EXTICR` 选错端口（选了 PB 但接在 PA） | 读 `AFIO->EXTICR[0]`，低 4 位应为 `0x0`（PA0） |
| | ③ `IMR` 没置 1 | 读 `EXTI->IMR`，bit0 应为 1 |
| | ④ NVIC 没使能 | 看 `NVIC->ISER[0]` 的 bit6 是否为 1 |
| | ⑤ 中断函数名拼错，被弱定义空函数接管 | 对照启动文件确认是 `EXTI0_IRQHandler`（不是 `EXTI0_IRQHANDLER`） |
| | ⑥ 边沿选反了：只开 RTSR 但只测下降沿 | 读 `RTSR/FTSR`，确认与实际电平方向一致 |
| 进 ISR 后出不来 / 反复进入 | `PR` 没清或写法错（`= 0` 无效、清错了位） | 断点看 `EXTI->PR` 是否一直为 1；确认 `EXTI->PR = (1U << 0)`，合并中断里判断 `PR & mask` 再清 |
| 进 ISR 但逻辑结果错 | 双沿中断没读 `IDR` 判断方向 | ISR 里读 `GPIOA->IDR & 1` |
| 程序进 ISR 后卡住不动 | ISR 里调用了 `HAL_Delay` / `printf` | 移到主循环；ISR 里只置 `volatile` 标志 |
| 抖动导致一次按下触发几十次 | 机械按键抖动 5~20 ms | 主循环 20 ms 消抖，或 ISR 里关 `IMR` → 延时 → 重开 |
| 换 F4 后不工作且编译报错 | 照抄 `AFIO` 代码 | F4 用 `SYSCFG`，见第四节 |
| EXTI10~15 的中断没反应 | 用了 `EXTI10_IRQHandler` 这个不存在的函数 | 合并向量，必须写 `EXTI15_10_IRQHandler` |

### 5.2 调试器快速检查清单

```
RCC->APB2ENR      // F1: bit0(AFIO)=1；F4: bit14(SYSCFG)=1
AFIO->EXTICR[0]   // 低4位 = 0x0 表示 EXTI0←PA0
EXTI->IMR         // bit0=1 中断已放行
EXTI->FTSR        // bit0=1 下降沿触发
EXTI->PR          // 按下瞬间应变 1；ISR 清除后应回 0
NVIC->ISER[0]     // bit6=1（EXTI0_IRQn=6）
GPIOA->IDR        // bit0：按住=0，松开=1（确认硬件没问题）
```

**推荐调试手法**：在 `EXTI0_IRQHandler` 第一行打断点——**断点没进** → 问题在 EXTI/NVIC/硬件侧（查上面 8 项）；**断点进了但 `PR`=0** → 误触发，检查判断条件；**断点进了、`PR`=1 却清不掉** → 清除写法错了。

### 5.3 示波器检查清单

量按键两端：按下瞬间应有清晰下降沿；若看到的是缓慢斜坡（RC 充电），说明上拉太弱或并了大电容，加 100 nF 硬件消抖电容即可。用示波器下降沿触发观察抖动持续时间，据此设定软件消抖阈值；中断频繁误触发时，用逻辑分析仪长时间抓取，排查电源纹波耦合到输入引脚。

---

## 思考题

1. 想同时中断 PA0 和 PB0，硬件上为什么做不到？请给出两种替代方案。
2. `EXTI->PR = 0;` 为什么不能清除挂起位？请从 W1C 的设计动机解释。
3. F103 上要实现"PA2 上升沿中断"，需要依次配置哪些寄存器的哪些位（写出顺序）？
4. 为什么 ISR 里的 `HAL_Delay(20)` 可能导致程序死锁？

<details>
<summary>参考答案（点击展开）</summary>

1. EXTI0 是一根线，只有一个边沿检测器和一个 `PR` 位，`EXTICR` 只有 4 位、只能选一个端口，所以 PA0/PB0 二选一。替代方案：① 把第二个按键挪到 PA1/PB1 用 EXTI1；② 都不用中断，主循环轮询 `IDR`。
2. `PR` 是"硬件置 1、软件确认"的握手位，写 0 不改变它的状态（只读位对 0 免疫）。用 W1C 是为了避免"清除动作"与"新事件置位"竞争——写 1 只承认已发生的事件，新事件仍可正常挂起。
3. ① `RCC->APB2ENR |= AFIOEN`（开 AFIO 时钟）；② `GPIOA->CRL` 配 PA2 为输入（`0x8` 上拉则再 `ODR.2=1`）；③ `AFIO->EXTICR1` 的 bit[11:8] 写 `0x0`（PA）；④ `EXTI->RTSR |= (1U<<2)`；⑤ `EXTI->IMR |= (1U<<2)`；⑥ `EXTI->PR = (1U<<2)` 清残留；⑦ `NVIC_SetPriority(EXTI2_IRQn,...)` + `NVIC_EnableIRQ(EXTI2_IRQn)`。
4. `HAL_Delay` 靠 SysTick 中断累加计数。若当前 EXTI 中断优先级高于（数值上更小）SysTick，SysTick 被挂起永远进不来，`while` 计数条件永远不满足 → 死锁。且 ISR 里延时会阻塞所有同级/低级中断。

</details>
