---
title: 常见问题 FAQ
outline: deep
---

# 常见问题 FAQ

本节以问答形式汇总初学与进阶常见问题。答案都给出简要说明与对应章节链接。

## 启动与烧录

### Q: 程序下载后不运行 / 上电后无反应

**A:** 先查 **BOOT0**。F103 上电从主 Flash 启动要求 BOOT0=0；BOOT0=1 会进入系统引导（ISP）不跑你的程序。其次检查供电、复位、SWD 连接。见 [下载、调试与烧录](/guide/debugging)。

### Q: 芯片发热 / 电流异常大

**A:** 检查：① 引脚短路（尤其 5V 误接）；② 供电电压过高；③ 某外设配置错误；④ 复位电路问题。用电流表测量，用排除法找热源。

### Q: 连不上 ST-Link / 下载报错

**A:** 常见原因：① PA13/PA14 被程序占作他用（见 [调试技巧](/practice/debug-skills) 的"救回"）；② 供电不足；③ 接线错；④ 驱动未装。BOOT0=1 全擦可救回。

### Q: 芯片变砖 / RDP 读保护锁住

**A:** 用 STM32CubeProgrammer 解除读保护（可能触发全擦）。BOOT0=1 进串口 ISP 全擦再刷。见 [调试技巧](/practice/debug-skills)。

## 时钟与运行

### Q: 为什么程序跑得特别慢 / 串口乱码？

**A:** 多半是**没配 PLL**，芯片跑在默认 8 MHz（HSI）。读 `RCC->CFGR.SWS` 确认是否切到 PLL；串口乱码还要核对挂的总线频率。见 [时钟系统](/core/clocks)、[串口](/peripherals/uart)。

### Q: 随机死机 / HardFault

**A:** 优先查：① Flash 等待周期 `FLASH_ACR.LATENCY`；② 数组越界/野指针；③ H7 的 Cache 一致性。见 [调试技巧](/practice/debug-skills)。

### Q: 为什么 72 MHz 实际只有 8 MHz？

**A:** 因为没把系统时钟从 HSI 切到 PLL（或 PLL 没配）。这是最经典的坑，见 [时钟系统](/core/clocks)。

## 外设

### Q: UART 乱码怎么办？

**A:** ① 收发波特率是否一致；② 是否用对总线频率（USART1=APB2, USART2/3=APB1）；③ 主频是否已配。见 [串口](/peripherals/uart)。

### Q: I2C 读不到器件

**A:** ① 上拉电阻有没有（必须 4.7k~10k）；② 地址是否正确；③ 硬件 I2C 的坑（F1 老版 I2C）；④ 用 i2c-detect 扫描。见 [I2C](/peripherals/i2c)。

### Q: SPI 读到乱数

**A:** ① CPOL/CPHA 模式是否匹配；② 波特率太高；③ CS 时序。见 [SPI](/peripherals/spi)。

### Q: ADC 读数不准 / 乱跳

**A:** ① VDDA 是否干净；② 采样时间是否太短；③ 参考电压；④ 输入阻抗。见 [ADC](/peripherals/adc)。

### Q: 定时器频率算不对

**A:** 记得 APB1 分频≥2 时定时器时钟 ×2；核对 PSC/ARR 和输入时钟。见 [定时器](/peripherals/timer)。

### Q: 中断不进

**A:** 三层使能缺一：外设时钟、外设中断源、NVIC。见 [中断、NVIC](/core/interrupts)。

### Q: DMA 数据错乱

**A:** ① F103 通道映射要选对；② 数据宽度匹配；③ H7 的 Cache 一致性。见 [DMA](/core/dma)。

## RTOS 与软件

### Q: FreeRTOS 栈多大合适？

**A:** 用 `uxTaskGetStackHighWaterMark` 测量，再留 1.5~2 倍余量。F103 只有 20KB RAM，任务数要克制。见 [FreeRTOS](/practice/freertos)。

### Q: 中断里能调 FreeRTOS 函数吗？

**A:** 不能调普通 API，只能用 `xSemaphoreGiveFromISR` 等 FromISR 版本，并考虑端口切换请求。见 [FreeRTOS](/practice/freertos)。

### Q: HAL 太慢能不能直接用寄存器？

**A:** 可以，两者不冲突。低速外设用 HAL，时间关键处可裸寄存器（注意原子性）。见 [寄存器编程与 CMSIS](/core/cmsis)。

## 硬件

### Q: 晶振不起振

**A:** 检查：① 负载电容（8~22pF）；② 虚焊；③ 用示波器量 LSE/HSE 引脚；④ 起振慢可增加起振时间。见 [时钟系统](/core/clocks)。

### Q: 上电后芯片烫 / 短路

**A:** 断电用万用表量 VDD-GND 是否短路；检查 5V 是否误接到 3.3V 引脚。见 [电源管理与低功耗](/core/power)。

### Q: 为什么需要复位电路

**A:** 保证上电时 CPU 处于确定复位状态，复位引脚要有正确上下拉和去抖。多数最小系统板自带。

---

> 找不到答案？在 [调试技巧与常见坑](/practice/debug-skills) 有更全的症状→原因→工具对照表，或在各外设章节的"调试与排错"小节查找。
