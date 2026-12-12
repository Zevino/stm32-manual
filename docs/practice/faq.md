---
title: 常见问题 FAQ
outline: deep
---

# 常见问题 FAQ

本节以问答形式汇总初学与进阶常见问题。答案都给出简要说明与对应章节链接。

## 硬件与最小系统

### Q: 板子下载完程序毫无反应，先查什么？

**A:** 按顺序量三个电压：① VDD 是否 3.3V；② **BOOT0 是否 ≈0V**（悬空是最常见原因）；③ NRST 是否 3.3V。见 [最小系统硬件设计](/guide/hardware-minimum)。

### Q: 芯片发烫

**A:** 立即断电。最常见：5V 直接接了 3.3V 引脚、引脚短路、稳压输出错。断电量 VDD-GND 电阻。

### Q: 随机复位 / 运行一段时间死机

**A:** 优先怀疑：① 去耦电容不足或缺失；② Flash 等待周期不够；③ 电源不稳触发 BOR。先补每个 VDD 引脚的 100nF。

### Q: 晶振不起振

**A:** ① 负载电容容量（按 CL 公式算，典型 22pF）；② 虚焊；③ 走线过长；④ 软件按 HSE×9 配置但实际用 HSI。示波器量 PD01 最直观。

### Q: ADC 读数乱跳

**A:** ① VDDA 是否干净、有无去耦；② 采样时间太短；③ 信号源阻抗过高；④ 地线布局差。见 [ADC](/peripherals/adc)。

## 时钟与运行

### Q: 为什么程序跑得特别慢 / 串口乱码？

**A:** 多半是**没配 PLL**，芯片跑在默认 8 MHz（HSI）。读 `RCC->CFGR.SWS` 确认是否切到 PLL；串口乱码还要核对挂的总线频率。见 [时钟系统](/core/clocks)、[串口](/peripherals/uart)。

### Q: 改主频后 USB 不能用了

**A:** USB 需要精确 48MHz，F103 的 PLL 倍频与 USBPRE 是绑死的。改 SYSCLK 必须重算 USB 时钟。见 [USB](/peripherals/usb)。

### Q: SysTick 中断不进 / HAL_Delay 卡死

**A:** ① 没调 `HAL_Init()`（它配置 SysTick）；② 优先级被其它中断屏蔽；③ FreeRTOS 接管了 SysTick 但没处理 HAL 时基。见 [FreeRTOS](/practice/freertos)。

### Q: 定时器频率只有预期一半

**A:** APB1 预分频 ≥2 时，挂 APB1 的定时器时钟 = PCLK1 × 2。算频率时漏了这个 ×2。见 [定时器](/peripherals/timer)。

## 外设

### Q: UART 乱码怎么办？

**A:** ① 收发波特率是否一致；② 是否用对总线频率（USART1=APB2, USART2/3=APB1）；③ 主频是否已配；④ 共地是否接。见 [串口](/peripherals/uart)。

### Q: UART 只收到第一个字节

**A:** 中断接收里没重新使能下一次接收。HAL 的 `Receive_IT` 是一次性的，回调里必须再次调用。

### Q: I2C 读不到器件

**A:** ① 上拉电阻有没有（必须 4.7k~10k）；② 地址是否正确（7 位 vs 8 位写法差一位）；③ F1 老版 I2C 的坑；④ 用 i2c-detect 扫描确认。见 [I2C](/peripherals/i2c)。

### Q: I2C 总线卡死，SCL 一直被拉低

**A:** 从机处于发送状态被主机中断。恢复：手动产生最多 9 个 SCL 时钟让其释放 SDA，再发 STOP。见 [I2C](/peripherals/i2c)。

### Q: SPI 读到乱数

**A:** ① CPOL/CPHA 模式是否匹配；② 波特率太高；③ CS 时序；④ 全双工下"发命令同时也在收"，别只发不收。见 [SPI](/peripherals/spi)。

### Q: SPI Flash 读出来全 0xFF

**A:** CS 没拉低、命令时序错、或页未擦除（擦除后就是 0xFF）。先读 JEDEC ID 确认通信通不通。

### Q: 中断不进

**A:** 三层使能缺一：外设时钟、外设中断源（如 RXNEIE）、NVIC 使能。见 [中断、NVIC](/core/interrupts)。

### Q: 中断进了一次就再也不进

**A:** 中断标志没清除。Cortex-M 的中断会因标志仍置位而立刻重新触发，形成 ISR 内死循环。见 [中断](/core/interrupts)。

### Q: DMA 数据错乱 / 半新半旧（H7）

**A:** D-Cache 一致性问题。发送前 `SCB_CleanDCache()`，接收后 `SCB_InvalidateDCache()`，或用 MPU 把缓冲区设为 non-cacheable。见 [Cache、MPU](/core/cache-mpu)。

### Q: DMA 完全不触发

**A:** ① F103 通道与外设是**固定映射**，选错通道无效；② 外设侧 DMA 使能位没开（如 USART_CR3.DMAR）；③ CNDTR 为 0。见 [DMA](/core/dma)。

### Q: PWM 没有输出

**A:** ① 高级定时器（TIM1）必须置 `BDTR.MOE=1`；② 引脚复用配置错；③ 通道未使能（CCER）。见 [定时器](/peripherals/timer)。

### Q: 按键读数乱跳

**A:** 用了浮空输入（改上拉输入）或没消抖。消抖用"周期轮询+计数器"，不要 `delay(20)`。见 [代码组织](/guide/code-organization)。

## 软件与 RTOS

### Q: FreeRTOS 栈多大合适？

**A:** 用 `uxTaskGetStackHighWaterMark` 实测后留 1.5~2 倍余量。F103C8 只有 20KB RAM，任务数要克制（3~5 个较现实）。见 [FreeRTOS](/practice/freertos)。

### Q: 中断里能调 FreeRTOS 函数吗？

**A:** 不能调普通 API，只能用 `xSemaphoreGiveFromISR`、`vTaskNotifyGiveFromISR` 等 FromISR 版本。见 [FreeRTOS](/practice/freertos)。

### Q: HAL 太慢能不能直接用寄存器？

**A:** 可以，两者不冲突。一般外设用 HAL，时间关键处可裸寄存器（注意原子性用 BSRR）。见 [寄存器编程与 CMSIS](/core/cmsis)。

### Q: 为什么加了一个 delay 程序就正常了，删掉就死？

**A:** 典型症状：缺 volatile、读-改-写竞争、或时序依赖。delay 掩盖了问题。正确做法是修根因，不是保留 delay。见 [调试技巧](/practice/debug-skills)。

### Q: -O0 正常、-O2 死机

**A:** 三类原因：缺 volatile、未定义行为（越界/未初始化）、依赖指令条数估算延时。修代码而不是退回 O0。见 [代码组织](/guide/code-organization)。

### Q: Flash 擦除要等多久？程序会卡住吗？

**A:** F103 页擦除典型 ~20ms；F4 大扇区可达数百 ms。期间 CPU 从同 Bank 取指会 stall，所以 IAP 常把擦除代码拷到 SRAM 执行。见 [内部 Flash](/guide/flash-option-bytes)。

## 工具与流程

### Q: 连不上 ST-Link

**A:** ① PA13/PA14 被程序占用（BOOT0=1 进 ISP 全擦救回）；② 接线错（SWDIO/SWCLK 反接）；③ 驱动未装；④ 目标板没供电。见 [下载调试烧录](/guide/debugging)。

### Q: 怎么知道复位是看门狗造成的？

**A:** 读 `RCC->CSR` 的 `IWDGRSTF` / `WWDGRSTF` 标志，读完用 `RMVF` 清除。见 [看门狗](/peripherals/watchdog)。

### Q: 调试时程序被反复复位

**A:** 看门狗在调试暂停时仍在计数。设 `DBGMCU->CR` 的 `DBG_IWDG_STOP` / `DBG_WWDG_STOP` 冻结它。

### Q: 怎么找 HardFault 的具体代码行？

**A:** 取栈里的 PC（LR 判断 MSP/PSP，PC 在偏移 +24），用 `.map` 文件或 `addr2line` 反查函数与行号。见 [调试技巧](/practice/debug-skills)。

### Q: 发布固件需要保留什么文件？

**A:** 必须保留未 strip 的 `.elf` 和 `.map`，与固件版本号一一对应存档，否则现场崩溃无法定位。见 [代码组织](/guide/code-organization)。

## 迁移与选型

### Q: F103 的代码搬到 F407 要注意什么？

**A:** GPIO 全部重写（CRL/CRH → MODER/AFR）、AFIO 取消、RCC 时钟使能换寄存器、DMA 通道→流、I2C 寄存器完全不同。见 [代码迁移](/compare/migration)。

### Q: 新项目还该不该用 F103？

**A:** 学习用仍然很好（资料最多）。量产新项目可考虑 G0/L4 等更便宜低功耗系列；需要 RTOS/大屏则 F4 起步。见 [选型决策](/compare/selection)。

### Q: GD32F103 能直接替换 STM32F103 吗？

**A:** 引脚与外设高度兼容，但 ADC 精度、Flash 编程细节、部分勘误不同，必须实测。见 [选型](/compare/selection)。

---

> 找不到答案？在 [调试技巧与常见坑](/practice/debug-skills) 有更全的症状→原因→工具对照表，或在各外设章节的"调试与排错"小节查找。
