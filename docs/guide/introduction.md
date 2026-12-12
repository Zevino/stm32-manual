---
title: 本手册使用说明
outline: deep
---

# 本手册使用说明

欢迎来到 **STM32 学习手册**。这是一份面向初学者、同时照顾进阶读者的细致教程：从一颗裸片上电开始，一直讲到 FreeRTOS、Bootloader 与低功耗产品化。

## 本手册的三个约定

### 1. 多系列对比：F103 为主线，F407 / H743 为参照

STM32 家族庞大，寄存器名称、时钟树、外设数量在不同系列间差异很大。本手册：

- **主线芯片：STM32F103C8T6**（Cortex-M3，72 MHz）——资料最多、最经典的学习型号；
- **进阶参照：STM32F407VGT6**（Cortex-M4，168 MHz）、**STM32H743VIT6**（Cortex-M7，480 MHz）；
- 每讲到一个关键差异点，都会给出 **系列差异提示框**，例如：

::: tip 系列差异 F1 vs F4 vs H7
F1 的 GPIO 复用配置在 `AFIO` 外设中完成；F4 及以后改为每个引脚独立的 `GPIOx_AFRL/AFRH` 寄存器，不再需要开启 AFIO 时钟。
:::

### 2. 双版本代码：寄存器版 + HAL 版

每个外设章节都提供两套完整可编译的示例：

| 版本 | 适用场景 | 你将学到 |
|------|---------|---------|
| **寄存器版** | 理解底层、面试、资源受限场景 | 每一位寄存器的含义、时序如何被硬件真正执行 |
| **HAL 版** | 工程实际开发、配合 CubeMX | 标准驱动 API、回调机制、跨系列可移植性 |

两套代码放在 **同一个文件里用代码选项卡（tab）切换**，行号、逻辑一一对应，方便逐行对照。

::: warning 寄存器版的写法风格
寄存器版代码使用 **CMSIS 风格**（`GPIOA->ODR`、`RCC->APB2ENR`），而不是 `*(uint32_t*)0x40020814` 这种裸地址。裸地址只在讲解内存映射时出现。
:::

### 3. 每章的固定结构

除首页外，每一章都遵循相同的骨架，方便你形成阅读习惯：

1. **学习目标** —— 读完本章你能做到什么；
2. **硬件原理** —— 外设内部框图、信号流、关键时序；
3. **寄存器精讲** —— 关键寄存器逐位（bit-by-bit）拆解；
4. **代码实战** —— 寄存器版 / HAL 版双实现 + 逐段注释；
5. **系列差异** —— F1 / F4 / H7 的不同做法；
6. **调试与排错** —— 示波器/逻辑分析仪看什么、常见错误现象与原因；
7. **思考题** —— 检验理解（答案在正文或提示框中）。

## 推荐阅读路径

```mermaid
graph TD
    A[选型与环境<br/>guide/] --> B[点灯与调试<br/>guide/hello-world]
    B --> H0[硬件最小系统<br/>guide/hardware-minimum]
    H0 --> C[内核基础<br/>core/architecture ~ cmsis]
    C --> D[时钟与中断<br/>core/clocks + interrupts]
    D --> E[GPIO/定时器/串口<br/>peripherals/ 基础四件套]
    E --> F[通信总线<br/>I2C / SPI / CAN / USB]
    F --> G[系列对比与迁移<br/>compare/]
    G --> I[工程能力<br/>Flash/文档/代码组织]
    I --> J[实战项目<br/>FreeRTOS / IAP / 低功耗]
```

**零基础建议顺序**：`guide/` 全部 → [最小系统硬件设计](/guide/hardware-minimum) → `core/architecture` → `core/clocks` → `core/interrupts` → `peripherals/gpio` → `peripherals/timer` → `peripherals/uart` → 其余按需查阅。

**有 51/ESP32 基础**：可直接看 `guide/family`、[如何阅读 ST 官方文档](/guide/reading-docs) 和 `core/clocks`，然后把 GPIO / 定时器 / 串口当作"差异速览"快速过一遍。

**准备面试或做项目**：`core/` 全部 + `compare/` + [代码组织与工程化](/guide/code-organization) + `practice/debug-skills`。

::: tip 为什么把硬件章节放在这么靠前
新手项目失败最常见的原因不是代码写错，而是 BOOT0 悬空、去耦不足、晶振不起振、5V 误接。先读 [最小系统硬件设计](/guide/hardware-minimum) 能省掉大量无效调试。
:::

## 代码约定

- 所有寄存器名、位域名与 **CMSIS 头文件一致**（`stm32f103xb.h` / `stm32f407xx.h` / `stm32h743xx.h`）；
- 未特别说明时，系统时钟假设为：F103 = 72 MHz，F407 = 168 MHz，H743 = 480 MHz（CPU）/ 240 MHz（AXI）；
- 硬件默认平台：**STM32F103C8T6 最小系统板**（Blue Pill），外设涉及 LED、按键、USB-TTL 串口；
- 位操作示例中的 `BIT(n)` 定义为 `(1UL << (n))`。

## 术语约定

- **「置 1」/「清零」** 指写寄存器某一位，不是写物理引脚；
- **「使能」** 指将某控制位置 1 打开功能；
- **「挂起 (pending)」** 指中断请求已产生但尚未被 CPU 响应；
- 涉及具体型号时写作 `STM32F103C8T6`，简称写作 `F103`。

准备好了吗？从 [STM32 是什么：家族与选型](./family) 开始。
