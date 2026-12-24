---
layout: home

hero:
  name: STM32 学习手册
  text: 从寄存器到产品的细致教程
  tagline: F103 主线 · F407 / H743 对比 · 每个外设都是寄存器 + HAL 双版本
  actions:
    - theme: brand
      text: 从零开始
      link: /guide/introduction
    - theme: alt
      text: 直接看外设
      link: /peripherals/gpio
    - theme: alt
      text: 可编译示例
      link: /practice/examples

features:
  - icon: 🏗️
    title: 内核讲透
    details: 内存映射、启动流程、时钟树、NVIC 优先级、DMA 搬运、Cache/MPU、低功耗与备份域——先把地基打牢，再学外设。
    link: /core/architecture
    linkText: 内核与系统

  - icon: ⚡
    title: 每个外设双版本代码
    details: GPIO、定时器、串口、I2C、SPI、ADC、CAN、USB……全部提供寄存器版与 HAL 版对照实现，逐位拆解关键寄存器。
    link: /peripherals/gpio
    linkText: 外设详解

  - icon: 🔀
    title: 多系列横向对比 + 迁移反向索引
    details: F1 / F4 / F7 / H7 的内核、时钟、总线、外设寄存器差异一张表看清；迁移章新增"功能点 → 改哪几处代码"反向索引。
    link: /compare/migration
    linkText: 系列对比

  - icon: 🧩
    title: 多外设联动
    details: TIM 触发 ADC + DMA 循环缓冲、UART 循环 DMA + IDLE、I²C 总线所有权、SPI+DMA 刷 TFT（LVGL）、无 RTOS 多速率调度。
    link: /practice/cross-peripheral
    linkText: 多外设联动

  - icon: 🚀
    title: 端到端实战与 12 个可编译示例
    details: 温湿度记录仪完整项目；FreeRTOS、Bootloader、低功耗、电机 FOC、SD/FatFS、DSP；12 个自包含寄存器版示例工程可一条 make 编译。
    link: /practice/full-project
    linkText: 完整项目

  - icon: 🌐
    title: 无线 · 以太网 · USB 应用
    details: nRF24 / ESP-01 / LoRa 选型与协议；W5500 寄存器级驱动、LAN8720 + LwIP；USB HID 键鼠、自定义 HID 与 MSC U 盘。
    link: /practice/wireless
    linkText: 联网与 USB

  - icon: 📚
    title: 速查与附录
    details: 寄存器速查表、一页纸速查卡（可打印）、缩写术语表，写代码时随手翻。
    link: /appendix/cheatsheet
    linkText: 一页纸速查卡

  - icon: 🐞
    title: 调试与排错
    details: 每章都带"调试与排错"：示波器该测哪根线、HardFault 怎么定位、常见坑与现象对照表，外加沉淀的调试技巧清单。
    link: /practice/debug-skills
    linkText: 调试技巧
---

## 怎么读这本手册

::: tip 三条路线，按需选择
- **零基础 / 系统学**：跟着下面的"四阶段路线"从头读，每章末尾的思考题与排错表都做完。
- **已有基础 / 查漏补缺**：直接看 [外设详解](/peripherals/gpio)，每章都是"学习目标 → 硬件原理 → 寄存器逐位 → 双版本代码 → 系列差异 → 调试排错 → 思考题"的完整结构。
- **从 F1 迁到 F4 / H7**：先读 [迁移指南](/compare/migration)，再按第 13 节"功能点 → 改哪几处代码"反向索引逐项改。
:::

### 四阶段学习路线

| 阶段 | 内容 | 入口 | 读完能做什么 |
|------|------|------|-------------|
| 1 打地基 | 家族与选型、工具链、第一个工程、最小系统硬件、读手册、内存映射与启动、时钟、GPIO、中断、串口 | [使用说明](/guide/introduction) → [点亮 LED](/guide/hello-world) → [第一个串口](/peripherals/uart) | 能独立搭环境、点灯、打印日志、看懂时钟树 |
| 2 外设全解 | 定时器、ADC/DAC、I²C、SPI、CAN、USB、RTC、看门狗、FSMC、DMA、低功耗、Flash/Option Bytes | [定时器](/peripherals/timer) → [ADC](/peripherals/adc) → [DMA](/core/dma) | 每个外设都会写寄存器版和 HAL 版，会用示波器/逻辑分析仪验证 |
| 3 系统与进阶 | FreeRTOS、Bootloader、低功耗产品、SD/FatFS、电机控制、CMSIS-DSP、多外设联动、无线、以太网、USB 应用 | [FreeRTOS](/practice/freertos) → [多外设联动](/practice/cross-peripheral) → [无线](/practice/wireless) | 能设计一个多任务/多外设的单片机系统，知道 F1/F4/H7 的边界在哪 |
| 4 综合实战 | 温湿度记录仪端到端项目、可编译示例工程、一页纸速查卡、寄存器速查表 | [完整项目](/practice/full-project) → [示例工程](/practice/examples) → [速查卡](/appendix/cheatsheet) | 能从需求拆解、选型核算、分层设计一路做到验收清单 |

### 核心入口

| 主题 | 章节 |
|------|------|
| 外设全解 | [GPIO](/peripherals/gpio) · [EXTI](/peripherals/exit) · [定时器](/peripherals/timer) · [UART](/peripherals/uart) · [I²C](/peripherals/i2c) · [SPI](/peripherals/spi) · [CAN](/peripherals/can) · [USB](/peripherals/usb) · [ADC](/peripherals/adc) · [DAC](/peripherals/dac) · [RTC](/peripherals/rtc) · [看门狗](/peripherals/watchdog) · [FSMC](/peripherals/fsmc) |
| 内核与系统 | [内核与总线](/core/architecture) · [内存映射](/core/memory-map) · [CMSIS](/core/cmsis) · [时钟](/core/clocks) · [中断](/core/interrupts) · [DMA](/core/dma) · [电源与低功耗](/core/power) · [Cache/MPU](/core/cache-mpu) |
| 实战进阶 | [FreeRTOS](/practice/freertos) · [Bootloader](/practice/bootloader) · [低功耗产品](/practice/low-power) · [SD/FatFS](/practice/sdcard-fatfs) · [电机控制](/practice/motor-control) · [DSP](/practice/dsp) · [多外设联动](/practice/cross-peripheral) · [无线](/practice/wireless) · [以太网](/practice/ethernet) · [USB 应用](/practice/usb-apps) |
| 对比与迁移 | [总览](/compare/overview) · [内核/时钟/总线](/compare/core-bus) · [外设/寄存器](/compare/peripherals) · [选型](/compare/selection) · [迁移与反向索引](/compare/migration) |
| 附录 | [示例工程](/practice/examples) · [一页纸速查卡](/appendix/cheatsheet) · [寄存器速查表](/appendix/registers) · [术语表](/appendix/glossary) · [FAQ](/practice/faq) |
