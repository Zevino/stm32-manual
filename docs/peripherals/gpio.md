---
title: GPIO 详解
outline: deep
---

# GPIO 详解

## 学习目标

读完本章，你应该能够：

- 解释推挽输出、开漏输出、浮空输入、上拉/下拉输入的内部等效电路与适用场景；
- 说出 F1 的 `CRL/CRH` 与 F4/H7 的 `MODER/OTYPER/OSPEEDR/PUPDR` 如何完成同一件事；
- 手写寄存器代码完成：点灯、按键轮询、电平翻转、50 MHz 速度配置；
- 用 HAL 完成同样的功能，并知道 HAL 内部帮你做了什么；
- 用示波器/万用表判断一个 GPIO 配置错误属于哪一类。

---

## 一、硬件原理

### 1.1 GPIO 在芯片里的位置

每个 GPIO 端口（GPIOA、GPIOB…）挂在 **AHB/APB 总线**上，CPU 通过总线读写它的寄存器。以 F103 为例：

```mermaid
graph LR
    A[CPU / DMA] --> B[APB2 总线]
    B --> C[GPIOA]
    B --> D[GPIOB]
    B --> E[GPIOC ... GPIOG]
    C --> F[引脚 PA0-PA15<br/>经模拟开关连接到片上外设]
```

关键点：**引脚是"共享"的**。同一个物理引脚既可做 GPIO，也可以被复用为 USART1_TX、TIM2_CH1 等。引脚内部有一个 **复用模拟开关矩阵**，由 `GPIOx_CRL/CRH`（F1）或 `GPIOx_AFRL/AFRH`（F4/H7）+ 外设自身的 `PxODR` 决定连接到谁。

### 1.2 四种主要模式的内部等效电路

::: code-group

```text [推挽输出 Push-Pull]
        VDD
         │
      ┌──┴──┐
      │ PMOS │  ← 输出高电平时导通
      └──┬──┘
         ├───────── 引脚 (Pin)
      ┌──┴──┐
      │ NMOS │  ← 输出低电平时导通
      └──┬──┘
         │
        GND

特点：高低电平都有主动驱动能力（F1 典型 ±8 mA，可配置 ±20 mA）
适用：LED、驱动 MOS 管、绝大多数数字输出
```

```text [开漏输出 Open-Drain]
        VDD（外部上拉电阻接到这里）
         │
        [R]  ← 片内无 PMOS，靠外部上拉
         │
         ├───────── 引脚 (Pin)
      ┌──┴──┐
      │ NMOS │
      └──┬──┘
         │
        GND

特点：只能主动拉低，高电平靠外部上拉；"线与"特性
适用：I2C 总线（SDA/SCL）、电平转换、多设备共线
```

```text [浮空输入 Floating Input]
         引脚 (Pin)
           │
           ├────→ 施密特触发器 → IDR 寄存器
           │
        (无上下拉 MOS)

特点：电平完全由外部电路决定；悬空时读数不确定（随机跳变）
适用：外部已有确定电平的信号，如已接上拉的按键
```

```text [上拉/下拉输入]
        VDD                GND
         │                  │
      ┌──┴──┐           ┌──┴──┐
      │ PMOS │ 上拉      │ NMOS │ 下拉
      └──┬──┘           └──┬──┘
         │                  │
         └────────┬─────────┘
                  ├───────── 引脚 → 施密特触发器 → IDR

特点：片内弱上拉/下拉（F1 约 30~50 kΩ），保证确定的默认电平
适用：按键（另一端接地 → 用上拉输入）、空闲总线
```

:::

### 1.3 输入输出的完整信号路径

**输出方向**（以推挽输出 1 为例）：

```
CPU 写 ODR.5 = 1
    → 输出数据寄存器 ODR[5]
    → 输出控制逻辑（结合 CRL/MODER 配置）
    → PMOS 导通、NMOS 关断
    → 引脚输出 VDD 电平
```

**输入方向**：

```
引脚外部电平
    → 可选的上拉/下拉电阻
    → 施密特触发器（整形、消抖毛刺）
    → 输入数据寄存器 IDR[5]
    → CPU 读 GPIOx_IDR 得到 0/1
```

::: warning 输入与输出是两条独立通路
输出模式下读 `IDR` 读到的是**引脚的实际电平**（不是 ODR 的镜像）——推挽输出 1 但引脚被外部短路到地时，IDR 读 0。这一点常用于输出冲突检测。
:::

### 1.4 速度（Speed）到底控制什么

`OSPEEDR`（F4/H7）/ `CRL` 的 MODE 位（F1）控制的是 **输出驱动器的翻转速率**，不是引脚的最大时钟频率：

- 速度档越高 → MOS 管栅极驱动电流越大 → 上升/下降沿越陡（F1 低速 ≈ 2 MHz，高速 ≈ 50 MHz）；
- 沿越陡 → **EMI 辐射越大、过冲/振铃越明显**；
- 原则：**在满足信号质量的前提下选最低档**。I2C 100 kHz 用 2 MHz 档足够，只有 SPI 几十 MHz 才需要最高档。

---

## 二、寄存器精讲（F103）

F103 每个 GPIO 端口有 7 个寄存器，基地址偏移如下（以 GPIOA `0x4001_0800` 为例）：

| 偏移 | 名称 | 全称 | 作用 |
|------|------|------|------|
| 0x00 | `CRL` | Configuration Register Low | 配置 PA0~PA7 |
| 0x04 | `CRH` | Configuration Register High | 配置 PA8~PA15 |
| 0x08 | `IDR` | Input Data Register | 只读，引脚输入电平 |
| 0x0C | `ODR` | Output Data Register | 输出数据（可读可写） |
| 0x10 | `BSRR` | Bit Set/Reset Register | 原子置位/复位 |
| 0x14 | `BRR` | Bit Reset Register | 原子复位（仅低 16 位有效） |
| 0x18 | `LCKR` | Lock Register | 锁定配置（防止意外改写） |

### 2.1 CRL / CRH：每个引脚 4 位

`CRL` 管 PA0~PA7，`CRH` 管 PA8~PA15，每个引脚占 **4 位**，结构为：

```
CNF[1:0] | MODE[1:0]
   2位    |   2位
```

`CRL` 中引脚 n 的位域位置：`bit[n*4+3 : n*4]`。例如 PA1 = `CRL[7:4]`，PA15 = `CRH[63:60]`。

**MODE 位（输出方向时的速率）：**

| MODE[1:0] | 含义 | 最大翻转频率 |
|-----------|------|------------|
| `00` | 输入模式（复位默认） | — |
| `01` | 输出 10 MHz | 10 MHz |
| `10` | 输出 2 MHz | 2 MHz |
| `11` | 输出 50 MHz | 50 MHz |

**CNF 位（结合 MODE 解读）：**

| MODE | CNF[1:0] | 模式 |
|------|----------|------|
| `00` | `00` | **模拟输入**（ADC 用，施密特关闭） |
| `00` | `01` | **浮空输入**（复位默认） |
| `00` | `10` | **上拉输入**（ODR=1 时为上拉） |
| `00` | `11` | **下拉输入**（ODR=0 时为下拉） |
| `01/10/11` | `00` | **通用推挽输出** |
| `01/10/11` | `01` | **通用开漏输出** |
| `01/10/11` | `10` | **复用推挽输出**（外设驱动，如 USART1_TX） |
| `01/10/11` | `11` | **复用开漏输出**（如 I2C1_SCL） |

::: warning 上拉/下拉输入的陷阱
F1 的上拉/下拉不是 CNF 独立决定的：`CNF=10` 且 **`ODR` 对应位写 1** 才是上拉，`CNF=11` 且 **`ODR=0`** 才是下拉。所以配置上拉输入的完整代码是两步：

```c
GPIOA->CRL &= ~(0xFU << 4);   // PA0: CNF=00, MODE=00 → 输入
GPIOA->CRL |=  (0x8U << 4);   // CNF=10 → 上拉/下拉输入
GPIOA->ODR |=  (1U << 0);     // ODR=1 → 上拉
```

**HAL 则一步到位**：`HAL_GPIO_Init(GPIOA, &s)` 中 `Pull = GPIO_PULLUP`。
:::

### 2.2 BSRR：为什么点灯要用它而不是 ODR

`BSRR` 是 **只写寄存器**，低 16 位置位（写 1 → ODR 对应位=1），高 16 位复位（写 1 → ODR 对应位=0）：

```
BSRR[15:0]  = 置位掩码（bit n 写 1 → ODR.n = 1）
BSRR[31:16] = 复位掩码（bit n 写 1 → ODR.(n-16) = 0）
```

**为什么要用 BSRR 而不是 `ODR |= (1<<5)`？**

```c
// ❌ 非原子操作：读-改-写三步，若被中断打断会丢失其他位的修改
GPIOA->ODR |= (1U << 5);     // 读 ODR → 改 bit5 → 写回 ODR

// ✅ 原子操作：一条写指令完成，硬件直接改 ODR
GPIOA->BSRR = (1U << 5);     // 只影响 bit5，其他位绝不会被破坏
```

::: tip 实战场景
主程序执行 `GPIOA->ODR |= (1<<0)`（改 PA0）的瞬间，中断里执行 `GPIOA->ODR &= ~(1<<1)`（清 PA1）。如果主程序用 `|=`，流程是「读(含PA1=1) → 或上bit0 → 写回」，会把中断刚清掉的 PA1 又写回 1 —— **中断里的修改被吞掉**。用 `BSRR` 写 `1<<5` 只动 bit5，与并发无关。
:::

### 2.3 IDR / ODR / LCKR

- **`IDR`**：低 16 位有效，只读。轮询按键就是读它；
- **`ODR`**：低 16 位有效，可读可写。读它得到上次写入的值（不是引脚电平）；
- **`LCKR`**：向 `LCKK`（bit16）写 1 后再写 0，序列完成即锁定当前 CRL/CRH 配置，上电复位才解锁。用于安全相关引脚防误配，实际工程极少用。

---

## 三、代码实战：点亮 LED + 读取按键

**硬件约定**（F103C8T6 Blue Pill）：

- LED 接 **PC13**（板载，低电平点亮，即灌电流接法）；
- 按键接 **PA0**，另一端接地，需内部上拉输入；
- 按下 → PA0 = 0；松开 → PA0 = 1。

### 3.1 点灯：轮询按键控制 LED

::: code-group

```c [寄存器版 · F103]
#include "stm32f103xb.h"

void GPIO_Init(void)
{
    /* 1. 开启 GPIOC / GPIOA 时钟（APB2，F1 的 GPIO 全在 APB2） */
    RCC->APB2ENR |= RCC_APB2ENR_IOPCEN;   // bit 4: GPIOC
    RCC->APB2ENR |= RCC_APB2ENR_IOPAEN;   // bit 2: GPIOA
    /* 确保时钟已真正打开（写后读屏障，避免流水线提前访问外设） */
    (void)RCC->APB2ENR;

    /* 2. 配置 PC13 为推挽输出 2 MHz
     *    PC13 位于 CRH（引脚 13），位域 = bit[13*4+3 : 13*4] = bit[55:52]
     *    CNF=00(推挽) MODE=10(2MHz) → 0x2 */
    GPIOC->CRH &= ~(0xFU << (13 * 4));    // 先清零（防止残留配置）
    GPIOC->CRH |=  (0x2U << (13 * 4));    // 再写入

    /* 3. 配置 PA0 为上拉输入：CNF=10, MODE=00 → 0x8；ODR=1 使能上拉 */
    GPIOA->CRL &= ~(0xFU << (0 * 4));
    GPIOA->CRL |=  (0x8U << (0 * 4));     // 上拉/下拉输入
    GPIOA->ODR |=  (1U << 0);             // ODR.0 = 1 → 上拉

    /* 初始熄灭：板载 LED 低电平点亮，先输出 1（高）= 灭 */
    GPIOC->BSRR = (1U << 13);
}

int main(void)
{
    GPIO_Init();

    while (1) {
        if ((GPIOA->IDR & (1U << 0)) == 0) {   // 按键按下（低电平）
            GPIOC->BSRR = (1U << (13 + 16));   // 高16位复位 → PC13 = 0 → 点亮
        } else {
            GPIOC->BSRR = (1U << 13);          // 低16位置位 → PC13 = 1 → 熄灭
        }
    }
}
```

```c [HAL 版 · F103]
#include "stm32f1xx_hal.h"

static void GPIO_Init(void)
{
    __HAL_RCC_GPIOC_CLK_ENABLE();   // 等价 RCC->APB2ENR |= IOPCEN
    __HAL_RCC_GPIOA_CLK_ENABLE();

    GPIO_InitTypeDef s = {0};

    /* LED：PC13 推挽输出 */
    s.Pin   = GPIO_PIN_13;
    s.Mode  = GPIO_MODE_OUTPUT_PP;  // 推挽
    s.Pull  = GPIO_NOPULL;
    s.Speed = GPIO_SPEED_FREQ_LOW;  // F1 HAL 中 LOW=10MHz, MED=2MHz, HIGH=50MHz
    HAL_GPIO_Init(GPIOC, &s);
    HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_SET);  // 先熄灭

    /* 按键：PA0 上拉输入 */
    s.Pin  = GPIO_PIN_0;
    s.Mode = GPIO_MODE_INPUT;
    s.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(GPIOA, &s);
}

int main(void)
{
    HAL_Init();          // 配置 SysTick = 1ms（HAL 时基）
    GPIO_Init();

    while (1) {
        if (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_0) == GPIO_PIN_RESET) {
            HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_RESET);  // 点亮
        } else {
            HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_SET);    // 熄灭
        }
    }
}
```

:::

### 3.2 逐行对照：HAL 帮你做了什么

| HAL 调用 | 背后的寄存器操作 |
|----------|-----------------|
| `__HAL_RCC_GPIOC_CLK_ENABLE()` | `RCC->APB2ENR |= RCC_APB2ENR_IOPCEN` + 读回屏障 |
| `s.Mode = GPIO_MODE_OUTPUT_PP` | `CRL/CRH` 的 `CNF=00, MODE=xx` |
| `s.Mode = GPIO_MODE_INPUT, Pull=GPIO_PULLUP` | `CNF=10` + `ODR.n=1` |
| `s.Speed = GPIO_SPEED_FREQ_HIGH` | `MODE=11`（50 MHz） |
| `HAL_GPIO_WritePin(..., RESET)` | `BSRR = (1<<(pin+16))`（HAL 内部用 BSRR 实现原子写） |
| `HAL_GPIO_ReadPin(...)` | 读 `IDR` 对应位 |

::: tip 思考
HAL 的 `HAL_GPIO_TogglePin()` 内部是 `BSRR = (ODR & pin) ? (pin<<16) : pin` —— 先读 ODR 判断当前状态，再用 BSRR 原子翻转。也就是说它**不是** `ODR ^= pin`。
:::

### 3.3 进阶：一次性初始化整组端口

```c
/* 寄存器版：把 PC0~PC15 全部配置为推挽输出 2 MHz（整寄存器写，比逐位快） */
GPIOC->CRH = 0x22222222U;   // PC8~PC15，每 4 位 = 0x2
GPIOC->CRL = 0x22222222U;   // PC0~PC7
```

```c
/* HAL 版：批量配置同模式引脚 */
GPIO_InitTypeDef s = {0};
s.Pin   = GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_3;
s.Mode  = GPIO_MODE_OUTPUT_PP;
s.Pull  = GPIO_NOPULL;
s.Speed = GPIO_SPEED_FREQ_LOW;
HAL_GPIO_Init(GPIOC, &s);
```

---

## 四、系列差异：F1 vs F4/H7

| 项目 | F103 (F1) | F407 (F4) / H743 (H7) |
|------|-----------|----------------------|
| 配置寄存器 | `CRL` + `CRH`（每引脚 4 位，CNF+MODE 合一） | `MODER` + `OTYPER` + `OSPEEDR` + `PUPDR`（每功能独立寄存器） |
| 复用选择 | `AFIO` 外设 + `GPIOx_CRL/CRH` 的 CNF=10/11 | 每引脚 `AFRL/AFRH`（4 位选 AF0~AF15），**无 AFIO** |
| 时钟 | GPIO 全部在 **APB2** | GPIOA/B 在 **AHB1**，GPIOE~I 在 AHB1，H7 在 AHB4 |
| 翻转速率 | 10/2/50 MHz 三档（MODE 位） | `OSPEEDR` 两比特，F4 最高 100 MHz，H7 可达 200 MHz+ |
| 5V 耐压 | 部分引脚标注 FT（5 V tolerant），非 FT 引脚接 5 V 会损坏 | 同样有 FT 标注，需查数据手册 Table 11 |
| 输出驱动 | 最高 25 mA（单脚），推荐 ≤8 mA | 最高 25 mA，推荐 ≤ 8 mA；H7 部分引脚 20 mA |

### 4.1 F4 的 MODER 位域（对照记忆）

```
MODERx：每引脚 2 位 —— 00 输入 / 01 通用输出 / 10 复用 / 11 模拟
OTYPER：每引脚 1 位 —— 0 推挽 / 1 开漏
OSPEEDR：每引脚 2 位 —— 00 低速 / 01 中速 / 10 快速 / 11 高速
PUPDR：每引脚 2 位 —— 00 无 / 01 上拉 / 10 下拉 / 11 保留
AFRL/AFRH：每引脚 4 位 —— AF0~AF15 复用编号
```

::: code-group

```c [F103 配置 PA8 为复用推挽 50MHz（如 MCO 输出）]
RCC->APB2ENR |= RCC_APB2ENR_IOPAEN | RCC_APB2ENR_AFIOEN;
GPIOA->CRH &= ~(0xFU << (8 * 4));
GPIOA->CRH |=  (0xBU << (8 * 4));   // CNF=10(复用推挽) MODE=11(50MHz)
```

```c [F407 配置 PA8 为复用推挽（AF0 = MCO1）]
RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN;
GPIOA->MODER   &= ~(0x3U << (8 * 2));
GPIOA->MODER   |=  (0x2U << (8 * 2));   // 10 = 复用模式
GPIOA->OTYPER  &= ~(1U << 8);           // 0 = 推挽
GPIOA->OSPEEDR |=  (0x3U << (8 * 2));   // 高速
GPIOA->AFR[1]  &= ~(0xFU << ((8 - 8) * 4));  // AFRL 管 PA0-7, AFRH 管 PA8-15
GPIOA->AFR[1]  |=  (0x0U << ((8 - 8) * 4));  // AF0
```

```c [F407 HAL 版]
GPIO_InitTypeDef s = {0};
s.Pin       = GPIO_PIN_8;
s.Mode      = GPIO_MODE_AF_PP;
s.Pull      = GPIO_NOPULL;
s.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
s.Alternate = GPIO_AF0_MCO;
HAL_GPIO_Init(GPIOA, &s);
```

:::

::: warning F1 换 F4 时最容易漏掉的两件事
1. **F4 没有 AFIO**，`RCC_APB2ENR_AFIOEN` 在 F4 上根本不存在，照抄会编译报错；
2. F1 的 GPIO 时钟在 APB2，F4 在 AHB1 —— 迁移时 `RCC->APB2ENR` 要改成 `RCC->AHB1ENR`。
:::

---

## 五、调试与排错

### 5.1 现象 → 原因对照表

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| LED 完全不亮 | ① GPIO 时钟没开 | 用调试器查看 `RCC->APB2ENR`（F1）对应位是否为 1 |
| | ② 引脚号写错（PC13 写成 PB13） | 读 `GPIOC->CRH` 确认 bit[55:52] 已配置 |
| | ③ 低/高电平接反 | 万用表量引脚电压，按键前后应有 0/3.3V 变化 |
| | ④ 配置顺序错：先配引脚再开时钟 | 检查 `RCC` 使能是否在 `GPIOx_CR*` 之前 |
| LED 常亮不受控 | 引脚被复用为其他功能（如 SWD 占用 PA13/PA14） | 查 `GPIOx_CRL` 是否被别的代码改写 |
| 按键读数乱跳 | 用了浮空输入 / 无消抖 | 改上拉输入；软件 10~20 ms 消抖 |
| 读 IDR 永远是 0 | 上拉没生效：只设了 CNF=10 但 `ODR=0` | 检查 `ODR` 对应位（这正是 F1 的坑） |
| 输出高电平只有 ~1 V | 引脚被配置成开漏且无外部上拉 | 改推挽，或加上拉电阻 |
| 换到 F4 后不工作 | 照抄了 F1 的 `CRL/CRH`/AFIO 代码 | F4 用 `MODER/AFR`，见上一节 |

### 5.2 调试器快速检查清单

在 Keil / VSCode 调试暂停时，直接看内存或表达式：

```
RCC->APB2ENR    // bit2=GPIOA, bit4=GPIOC, bit0=AFIO   (F1)
GPIOC->CRH      // bit[55:52] 应为 0x2（推挽 2MHz）
GPIOC->ODR      // bit13 的值 = 引脚输出电平
GPIOA->IDR      // bit0 的值 = 按键实时电平（按住=0）
```

### 5.3 万用表/示波器该看什么

- **DC 电压档**：量 PC13 对地，按键前后应在 0 V ↔ 3.3 V 跳变；
- **示波器**：量高速翻转的引脚（如 SPI SCK），看上升沿是否过冲超过 VDD+0.3 V（过冲 → 速度档过高或地线太长）；
- **逻辑分析仪**：量 I2C/UART 等总线，直接解码协议内容。

---

## 思考题

1. 为什么 `GPIOA->ODR |= (1U << 5)` 在有中断的系统里不安全？请写出两种修复方案。
2. F103 的 PA0 配置为"下拉输入"，`CRL` 和 `ODR` 分别应该是什么值？
3. 推挽输出的引脚，输出 1 时外部电路把它强行拉到 0 V，此时读 `IDR` 得到什么？为什么？
4. 为什么 LED 闪烁程序里推荐用 `BSRR` 而不是直接写 `ODR`？
5. F407 上要配置 PB6 为 I2C1_SCL（复用开漏），需要设置哪些寄存器的哪些位？

<details>
<summary>参考答案（点击展开）</summary>

1. `|=` 是读-改-写非原子操作，中断可能在"读"和"写"之间修改 ODR，导致中断的修改被覆盖。修复：① 改用 `BSRR` 原子写；② 执行 `|=` 前后关中断（`__disable_irq()`）。
2. `CRL` 的 PA0 位域 = `0x8`（CNF=10, MODE=00），`ODR.0 = 0`（0 才是下拉）。
3. 得到 0。IDR 反映的是**引脚真实电平**，推挽输出只是驱动能力，外部强行拉低时引脚就是低电平。
4. `BSRR` 是单条写指令的原子操作，不会被中断打断造成读-改-写竞争；且只影响目标位。
5. `RCC->AHB1ENR` 开 GPIOB 时钟；`MODER` 的 bit[13:12]=10（复用）；`OTYPER` bit6=1（开漏）；`PUPDR` bit[13:12]=01（上拉，I2C 需要）；`AFR[0]` 的 bit[27:24]=4（AF4=I2C1）；`OSPEEDR` 设为高速档。

</details>
