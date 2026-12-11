---
title: 第一个工程：点亮 LED
outline: deep
---

# 第一个工程：点亮 LED

## 学习目标

读完本章，你应该能够：

- 用 CubeMX + Keil 建一个完整工程；
- 写出点灯 + 按键控制的主程序（寄存器版 / HAL 版）；
- 完成编译、下载、运行；
- 排查"点不亮"的常见原因。

> 本章侧重"从建工程到跑起来"的完整流程；GPIO 的原理与寄存器精讲见 [GPIO 详解](/peripherals/gpio)。

## 一、硬件准备

- **STM32F103C8T6** 最小系统板（Blue Pill）；
- **ST-Link** 烧录器（SWD 接线）；
- 板载 LED 接 **PC13**（低电平点亮）。

## 二、用 CubeMX 建工程

1. 新建项目，选芯片 `STM32F103C8Tx`；
2. **System Core → SYS**：Debug = Serial Wire；
3. **System Core → RCC**：HSE = Crystal/Ceramic；
4. **Clock Configuration**：把 HCLK 调到 72 MHz；
5. 配置引脚：PC13 = GPIO_Output，PA0 = GPIO_Input；
6. **Project Manager**：Toolchain = MDK-ARM，生成代码。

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

    /* 2. PC13 推挽输出 2MHz（CRH 的 bit[55:52]）*/
    GPIOC->CRH &= ~(0x0FU << (13*4));
    GPIOC->CRH |=  (0x2U << (13*4));

    /* 3. 初始熄灭（低电平点亮 → 输出 1）*/
    GPIOC->BSRR = (1U << 13);
}

void delay_ms(volatile uint32_t ms)
{
    for (volatile uint32_t i = 0; i < ms * 8000; i++) { }  /* 粗略延时 */
}

int main(void)
{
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

## 四、编译、下载、运行

1. **编译**：Keil 里 Build（F7），无错误；
2. **下载**：配置 ST-Link 后 Load（F8）；
3. **运行**：复位后 LED 开始闪烁。

## 五、点不亮的排查

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| LED 完全不变 | ① GPIO 时钟没开 | 查 `RCC->APB2ENR` |
| | ② 引脚号写错 | 核对 PC13 |
| | ③ 输出电平反了 | 低电平点亮，试试反逻辑 |
| 下载报错 | SWD 没接好/驱动 | 查接线、ST-Link 驱动 |
| 下载成功但不动 | 时钟/复位问题 | 读 RCC 状态 |

> 更完整的 GPIO 排错见 [GPIO 详解](/peripherals/gpio)。

## 思考题

1. 为什么 PC13 用"低电平点亮"？
2. `BSRR = (1U << (13+16))` 和 `BSRR = (1U << 13)` 有什么区别？
3. 寄存器版为什么要在开时钟后读回一次？

<details>
<summary>参考答案（点击展开）</summary>

1. 板载 LED 阴极接 PC13，阳极接 VDD，所以引脚输出低电平时 LED 导通点亮（灌电流接法）。
2. 高 16 位（13+16）是复位位，写 1 使引脚=0（点亮）；低 16 位（13）是置位位，使引脚=1（熄灭）。
3. 开时钟后读回，作为内存屏障，确保时钟生效后再访问外设，避免流水线提前访问尚未就绪的外设。

</details>
