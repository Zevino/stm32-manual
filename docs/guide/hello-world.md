---
title: 第一个工程：点亮 LED
outline: deep
---

# 第一个工程：点亮 LED

## 学习目标

读完本章，你应该能够：

- 用 CubeMX + Keil（或 GCC）建一个完整工程；
- 写出点灯 + 按键控制的主程序（寄存器版 / HAL 版）；
- 在寄存器版里正确配置 72 MHz 时钟与 Flash 等待周期；
- 完成编译、下载、运行；
- 排查"点不亮"的常见原因。

> 本章侧重"从建工程到跑起来"的完整流程；GPIO 的原理与寄存器精讲见 [GPIO 详解](/peripherals/gpio)，时钟原理见 [时钟系统](/core/clocks)。

## 一、硬件准备

- **STM32F103C8T6** 最小系统板（Blue Pill）；
- **ST-Link** 烧录器（SWD 接线：SWDIO→PA13、SWCLK→PA14、GND→GND）；
- 板载 LED 接 **PC13**（低电平点亮，见 [硬件最小系统](/guide/hardware-minimum) 的限流电阻说明）；
- 按键接 **PA0 → GND**（用内部上拉）。

::: tip 先确认硬件能工作
上电前按 [硬件最小系统](/guide/hardware-minimum) 的清单量三个电压：VDD=3.3V、BOOT0≈0V、NRST=3.3V。如果 BOOT0 悬空，你后面会"下载成功但程序不跑"，而且极难怀疑到它。
:::

## 二、用 CubeMX 建工程

1. 新建项目，选芯片 `STM32F103C8Tx`；
2. **System Core → SYS**：Debug = Serial Wire（否则 SWD 引脚可能被省掉）；
3. **System Core → RCC**：HSE = Crystal/Ceramic；
4. **Clock Configuration**：Input freq=8，PLL Source=HSE，PLLMul=×9，HCLK=72，APB1 Prescaler=/2 → 确认右侧显示 HCLK 72 / APB1 36 / APB2 72；
5. 配置引脚：PC13 = GPIO_Output（初始电平 High，即灭），PA0 = GPIO_Input，Pull-up；
6. **Project Manager**：Toolchain = MDK-ARM（或 Makefile），路径纯英文，✔ Generate peripheral initialization as pair。

::: warning APB1 必须是 36 MHz
F103 的 APB1 上限 **36 MHz**，72 MHz 直接挂 APB1 是超规格。CubeMX 时钟树上会红字提示；如果手动把 APB1 设成 /1，串口/TIM/I2C 都会随机出错。而挂 APB1 的定时器时钟实际是 PCLK1×2 = 72 MHz（见 [定时器](/peripherals/timer)）。
:::

## 三、写主程序

在 `main.c` 的主循环里添加功能：

::: code-group

```c [寄存器版 · F103]
#include "stm32f103xb.h"

void GPIO_Init(void)
{
    /* 1. 开时钟：GPIOC 在 APB2 */
    RCC->APB2ENR |= RCC_APB2ENR_IOPCEN;
    (void)RCC->APB2ENR;                 /* 写后读屏障 */

    /* 2. PC13 推挽输出 2MHz
       CRH 管引脚 8~15，每脚 4 位；PC13 在 CRH 的偏移 = (13-8)*4 = 20 → bit[23:20]
       值 0x2 = MODE=10(输出) CNF=00(推挽, 2MHz) */
    GPIOC->CRH &= ~(0xFU << 20);
    GPIOC->CRH |=  (0x2U << 20);

    /* 3. 初始熄灭（低电平点亮 → 输出 1）*/
    GPIOC->BSRR = (1U << 13);
}

void delay_ms(volatile uint32_t ms)
{
    for (volatile uint32_t i = 0; i < ms * 8000; i++) { }  /* 粗略延时 */
}

int main(void)
{
    SystemClock_72MHz();     /* 见 3.1：配到 72 MHz，必须在使用外设前 */
    GPIO_Init();

    while (1) {
        GPIOC->BSRR = (1U << (13+16));   /* 复位 → PC13=0 → 点亮 */
        delay_ms(500);
        GPIOC->BSRR = (1U << 13);        /* 置位 → PC13=1 → 熄灭 */
        delay_ms(500);
    }
}
```

```c [HAL 版 · F103]
#include "stm32f1xx_hal.h"

static void GPIO_Init(void)
{
    __HAL_RCC_GPIOC_CLK_ENABLE();

    GPIO_InitTypeDef s = {0};
    s.Pin   = GPIO_PIN_13;
    s.Mode  = GPIO_MODE_OUTPUT_PP;   /* 推挽 */
    s.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOC, &s);
    HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_SET);
}

int main(void)
{
    HAL_Init();                     /* 配 SysTick */
    SystemClock_Config();           /* CubeMX 生成的 72MHz 配置 */
    GPIO_Init();

    while (1) {
        HAL_GPIO_TogglePin(GPIOC, GPIO_PIN_13);
        HAL_Delay(500);
    }
}
```

:::

### 3.1 寄存器版缺的一块：时钟配置

寄存器版工程没有 CubeMX 帮你配时钟。**上电默认跑 HSI 8 MHz**，如果你不管它，程序也能跑（延时和点灯都正常），但：

- 后续做串口时波特率会全错（因为总线频率不是你以为的 72 MHz）；
- 定时器频率算错。

所以从第一个工程就把时钟配好：

```c
/* 配 SYSCLK = 72 MHz = HSE(8MHz) × 9。必须在用任何外设前调用 */
static void SystemClock_72MHz(void)
{
    /* 1. 开 HSE 并等起振（超时保护，防止晶振坏了死在这）*/
    RCC->CR |= RCC_CR_HSEON;
    uint32_t to = 0x00100000U;
    while (!(RCC->CR & RCC_CR_HSERDY) && --to) { }
    if (!to) { while (1) { } }            /* 起振失败：停这里，说明晶振/硬件有问题 */

    /* 2. Flash 等待周期：72 MHz 需要 2 WS（0WS 只到 24MHz，1WS 到 48MHz）*/
    FLASH->ACR = (2U << FLASH_ACR_LATENCY_Pos) | FLASH_ACR_PRFTBE;

    /* 3. 总线分频：AHB /1，APB1 /2（APB1 上限 36MHz），APB2 /1 */
    RCC->CFGR &= ~(RCC_CFGR_HPRE | RCC_CFGR_PPRE1 | RCC_CFGR_PPRE2);
    RCC->CFGR |= RCC_CFGR_PPRE1_DIV2;

    /* 4. PLL = HSE × 9 */
    RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_PLLSRC)
              | RCC_CFGR_PLLSRC_HSE
              | RCC_CFGR_PLLXTPRE_HSE
              | RCC_CFGR_PLLMULL9;

    RCC->CR |= RCC_CR_PLLON;
    to = 0x00100000U;
    while (!(RCC->CR & RCC_CR_PLLRDY) && --to) { }
    if (!to) { while (1) { } }            /* PLL 锁定失败 */

    /* 5. 切系统时钟到 PLL，并确认切换成功 */
    RCC->CFGR |= RCC_CFGR_SW_PLL;
    while ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_PLL) { }
}
```

::: warning Flash 等待周期（LATENCY）必须与主频匹配
72 MHz 下若 Flash 还是 0 WS，读 Flash 会取到**错误指令或数据**。表现是随机 HardFault、"有时能跑有时不能"，而且**降低主频后反而正常**。这是本手册最反复强调的坑之一（见 [时钟系统](/core/clocks)）。
:::

### 3.2 加一个按键（完整可跑版本）

```c
/* PA0 = 按键（另一端接 GND），用内部上拉 */
static void Button_Init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_IOPAEN;
    (void)RCC->APB2ENR;

    GPIOA->CRL &= ~(0xFU << 0);
    GPIOA->CRL |=  (0x8U << 0);      /* PA0: MODE=00(输入) CNF=10(上拉/下拉) */
    GPIOA->BSRR = (1U << 0);         /* ★ 写 BSRR 对应位 = 选择"上拉"（写 BRR = 下拉）*/
}

static int button_pressed(void)
{
    return (GPIOA->IDR & (1U << 0)) == 0;   /* 上拉：未按时为 1，按下接地为 0 */
}

int main(void)
{
    SystemClock_72MHz();
    GPIO_Init();
    Button_Init();

    int last = 0, level = 0, cnt = 0;
    while (1) {
        int now = button_pressed();
        if (now == last) { if (++cnt >= 2 && level != now) {   /* 2 轮 × ~20ms 消抖 */
                level = now;
                if (level) GPIOC->BSRR = (1U << (13+16));      /* 按下 → 点亮 */
                else       GPIOC->BSRR = (1U << 13);           /* 松开 → 熄灭 */
            } }
        else { cnt = 0; last = now; }
        delay_ms(10);
    }
}
```

::: warning F1 的上拉/下拉选择方式与 F4 不同
F1 的 CNF=10 只表示"输入上拉/下拉"，**具体是上拉还是下拉由 `ODR` 的对应位决定**（写 `BSRR` 置位 ODR 位 = 上拉，写 `BRR` 清零 = 下拉）。注意：写 BRR 会让 ODR 位为 0，即"下拉"。F4/H7 则是 `PUPDR` 字段直接写 01=上拉、10=下拉。移植时这一处必须改（见 [代码迁移](/compare/migration)）。
:::

---

## 四、编译、下载、运行

### 4.1 Keil 流程

```
1. Project → New → 选 STM32F103C8Tx（或打开 CubeMX 生成的 .uvprojx）
2. Options for Target:
   - Device 型号准确
   - Target → Use MicroLIB（要 printf 时）
   - Output → ✔ Create Hex File
   - Debug → Use ST-Link Cortex Debugger / Simulator（选 ST-Link）
   - Utilities → Flash Download → 选 Flash 算法 + ✔ Reset and Run
3. Build (F7) → 0 Error
4. Download (F8) → "Verify OK"
5. 复位（Ctrl+F5 或板上复位键）→ LED 开始闪
```

### 4.2 GCC 流程（见 [工具链](/guide/toolchain) 的完整 Makefile）

```bash
make                    # 生成 firmware.bin / .elf / .map
make flash              # openocd 烧录 + 复位运行

# 检查产物尺寸（确认没超 64KB Flash / 20KB RAM）
arm-none-eabi-size firmware.elf
```

::: tip 第一次跑通后立刻做的事
把工程（含 `.ioc`、Makefile、链接脚本）提交到 Git，并记下：芯片型号、工具链版本、调试器型号、接线。以后任何"环境坏了"都能从这份记录复现（见 [代码组织](/guide/code-organization)）。
:::

---

## 五、点不亮的排查

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| LED 完全不变 | ① GPIO 时钟没开 | 查 `RCC->APB2ENR` |
| | ② 引脚号写错 | 核对 PC13 |
| | ③ 输出电平反了 | 低电平点亮，试试反逻辑 |
| 下载报错 | SWD 没接好/驱动 | 查接线、ST-Link 驱动 |
| 下载成功但不动 | **BOOT0 悬空/为高** → 进了 ISP 模式 | 量 BOOT0 应 ≈0V（见 [硬件最小系统](/guide/hardware-minimum)） |
| 下载成功但不动（BOOT0 正常） | 时钟/Flash 等待周期问题；或实际没复位 | 读 `RCC->CFGR.SWS` 应为 PLL；确认 "Reset and Run" |
| 闪烁周期明显不是 1 s | 时钟不是 72 MHz，`delay_ms` 系数按 72 MHz 估的 | 量 MCO（PA8 输出 SYSCLK）确认频率 |
| 板子上 LED 常亮/常灭，程序像卡住 | 进了 HardFault 或死在 `while` 等时钟 | 调试器暂停看 PC 在哪；读 `RCC->CR` 的 HSERDY |
| 一改主频就死机 | Flash LATENCY 未同步修改 | 按 [时钟系统](/core/clocks) 的表格设 LATENCY |

> 更完整的 GPIO 排错见 [GPIO 详解](/peripherals/gpio)。

## 思考题

1. 为什么 PC13 用"低电平点亮"？高电平点亮会有什么代价？
2. `BSRR = (1U << (13+16))` 和 `BSRR = (1U << 13)` 有什么区别？为什么不用 `ODR |= ...`？
3. 寄存器版为什么要在开时钟后读回一次？
4. 72 MHz 下 Flash 等待周期不配（保持 0 WS）会出什么现象？为什么"降频到 8 MHz 就正常"能反过来证明是这个问题？
5. F1 里 CNF=10 既可以是上拉也可以是下拉，具体是哪个由什么决定？
6. CubeMX 生成的时钟树里，APB1 为什么最高只能到 36 MHz？

<details>
<summary>参考答案（点击展开）</summary>

1. 板载 LED 阴极接 PC13、阳极接 VDD，所以引脚输出低电平时 LED 导通点亮（灌电流接法）。若改成高电平点亮，通常意味着 LED 一端接地、另一端经限流电阻由引脚**拉电流**驱动；STM32 引脚灌电流能力一般强于拉电流，所以低电平点亮在驱动能力上更有利，也更匹配板载接法。
2. 高 16 位（13+16）是"复位"位，写 1 使引脚=0（点亮）；低 16 位（13）是"置位"位，使引脚=1（熄灭）。不用 `ODR |= ...` 是因为 `ODR` 是读-改-写：若在中断里也改同一端口的其它引脚，主循环的读-改-写可能覆盖中断的修改（竞争）。`BSRR` 是对单个位的原子写，不会冲突。
3. 开时钟后读回，作为内存屏障（读操作），确保时钟使能写入真正生效再访问外设，避免流水线/写缓冲导致的提前访问。更严格的做法是用 `__DSB()`。
4. 72 MHz 下 Flash 读取跟不上，会取到错误指令/数据，表现为随机 HardFault、"有时能跑有时不能"。降频正常是因为低主频下 0 WS 也能跟上访问速度，所以问题出在等待周期，而不在外设配置。
5. 由 `GPIOx_ODR` 的对应位决定：位为 1 → 上拉，位为 0 → 下拉。所以配置"上拉"时要写 `BSRR` 把 ODR 位置 1，配"下拉"时写 `BRR` 清零。
6. APB1 总线在 F103 规格上限 36 MHz；把 HCLK 72 MHz 直接送到 APB1 属于超规格运行，会导致挂 APB1 的外设（TIM2-4、USART2/3、I2C1/2、CAN、USB）不稳定。CubeMX 时钟树会显式报警。

</details>
