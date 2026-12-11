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

features:
  - icon: 🏗️
    title: 内核讲透
    details: 内存映射、时钟树、NVIC 优先级、DMA 搬运、Cache/MPU——先把地基打牢，再学外设。
    link: /core/architecture
    linkText: 内核与系统

  - icon: ⚡
    title: 每个外设双版本代码
    details: GPIO、定时器、串口、I2C、SPI、ADC……全部提供寄存器版与 HAL 版对照实现，逐位拆解关键寄存器。
    link: /peripherals/gpio
    linkText: 外设详解

  - icon: 🔀
    title: 多系列横向对比
    details: F1 / F4 / F7 / H7 在内核、时钟、总线、外设寄存器上的差异一张表看清，附完整迁移指南。
    link: /compare/overview
    linkText: 系列对比

  - icon: 🐞
    title: 调试与排错
    details: 每章都带"调试与排错"：示波器该测哪根线、HardFault 怎么定位、常见坑与现象对照表。
    link: /practice/debug-skills
    linkText: 调试技巧

  - icon: 🚀
    title: 实战项目
    details: FreeRTOS 移植、IAP Bootloader、低功耗产品设计——把碎片知识串成完整项目。
    link: /practice/freertos
    linkText: 实战进阶

  - icon: 📚
    title: 速查附录
    details: 寄存器速查表、中断向量表、缩写术语表，写代码时随手翻。
    link: /appendix/registers
    linkText: 附录
---

::: tip 从这里开始
零基础？按顺序读 [本手册使用说明](/guide/introduction) → [家族与选型](/guide/family) → [第一个工程](/guide/hello-world) 即可。
:::
