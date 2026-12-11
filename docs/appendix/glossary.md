---
title: 缩写与术语表
outline: deep
---

# 缩写与术语表

本附录收集 STM32 开发中的常用缩写与术语，按拼音/字母顺序排列，供查阅。

## A–D

- **ADC**（Analog-to-Digital Converter）：模数转换器，把模拟电压转成数字值。见 [ADC](/peripherals/adc)。
- **AHB**（Advanced High-performance Bus）：高性能系统总线，连接 CPU、SRAM、DMA 与 APB 桥。见 [体系结构](/core/architecture)。
- **APB**（Advanced Peripheral Bus）：外设总线，APB1（低速）/APB2（高速）挂载外设。见 [时钟系统](/core/clocks)。
- **ARM**：英国处理器 IP 公司，Cortex-M 内核的授权方。
- **BKP / BKP寄存器**（Backup register）：备份寄存器，VBAT 供电时保持内容。见 [RTC 与备份域](/peripherals/rtc)。
- **BOOT0**：启动模式选择引脚，决定上电从主 Flash/SRAM/系统引导启动。见 [下载调试烧录](/guide/debugging)。
- **BSRR**（Bit Set/Reset Register）：GPIO 的置位/复位寄存器，用于原子写引脚。见 [GPIO](/peripherals/gpio)。
- **CAN**（Controller Area Network）：控制器局域网总线，多机差分串行。见 [CAN](/peripherals/can)。
- **CCR**（Capture/Compare Register）：定时器的捕获/比较寄存器，PWM 占空比用。见 [定时器](/peripherals/timer)。
- **Cortex-M**：ARM 的微控制器内核系列（M0/M3/M4/M7 等）。
- **CPOL/CPHA**：SPI 时钟极性/相位，决定采样边沿。见 [SPI](/peripherals/spi)。
- **CRC**：循环冗余校验，用于数据完整性校验。见 [Bootloader](/practice/bootloader)。
- **DAC**（Digital-to-Analog Converter）：数模转换器。见 [DAC](/peripherals/dac)。
- **DMA**（Direct Memory Access）：直接存储器访问，硬件搬运数据不占 CPU。见 [DMA](/core/dma)。

## E–H

- **EEPROM**：电可擦写可编程只读存储器，掉电不丢。见 [I2C](/peripherals/i2c)。
- **EXTI**（External Interrupt）：外部中断控制器，GPIO 边沿触发。见 [外部中断](/peripherals/exit)。
- **FIFO**：先入先出缓冲，串口/SPI 等的数据缓冲。
- **Flash**：闪存，存程序和常量，掉电不丢。见 [内存映射](/core/memory-map)。
- **FMC/FSMC**：外部存储器控制器，挂外部 SRAM/LCD。见 [FSMC](/peripherals/fsmc)。
- **FPU**（Floating Point Unit）：浮点运算单元，M4/M7 有。
- **GPIO**（General Purpose Input/Output）：通用输入输出。见 [GPIO](/peripherals/gpio)。
- **HAL**（Hardware Abstraction Layer）：ST 的硬件抽象层驱动库。
- **HardFault**：硬件故障异常，程序跑飞/非法访问触发。见 [调试技巧](/practice/debug-skills)。
- **HSI/HSE**：高速内部/外部时钟源。见 [时钟系统](/core/clocks)。
- **H7**：STM32 的 Cortex-M7 高性能系列。

## I–M

- **I2C**（Inter-Integrated Circuit）：两线同步串行总线（SDA/SCL）。见 [I2C](/peripherals/i2c)。
- **IAP**（In-Application Programming）：应用内编程，运行时升级固件。见 [Bootloader](/practice/bootloader)。
- **IWDG**（Independent Watchdog）：独立看门狗。见 [看门狗](/peripherals/watchdog)。
- **IRQ**：中断请求。见 [中断、NVIC](/core/interrupts)。
- **ISR**（Interrupt Service Routine）：中断服务函数。
- **JTAG**：调试/烧录接口标准（与 SWD 并列）。见 [下载调试烧录](/guide/debugging)。
- **LSI/LSE**：低速内部/外部时钟源。见 [时钟系统](/core/clocks)。
- **LPUART**：低功耗 UART。见 [串口](/peripherals/uart)。
- **MCO**：微控制器时钟输出，可引到引脚实测。见 [时钟系统](/core/clocks)。
- **MPU**（Memory Protection Unit）：内存保护单元。见 [Cache、MPU](/core/cache-mpu)。

## N–R

- **NVIC**（Nested Vectored Interrupt Controller）：嵌套向量中断控制器。见 [中断](/core/interrupts)。
- **OB**：输出缓冲器（DAC）。
- **OSC**：振荡器（晶振）。
- **PLL**（Phase-Locked Loop）：锁相环，倍频时钟。见 [时钟系统](/core/clocks)。
- **PVD**（Programmable Voltage Detector）：可编程电压检测器，欠压检测。
- **PWM**（Pulse Width Modulation）：脉宽调制，调节占空比。见 [定时器](/peripherals/timer)。
- **RCC**（Reset and Clock Control）：复位与时钟控制。见 [时钟系统](/core/clocks)。
- **RTC**（Real-Time Clock）：实时时钟。见 [RTC 与备份域](/peripherals/rtc)。

## S–T

- **SAR**（Successive Approximation Register）：逐次逼近 ADC 结构。见 [ADC](/peripherals/adc)。
- **SCK**：SPI 时钟线。见 [SPI](/peripherals/spi)。
- **SPI**（Serial Peripheral Interface）：高速同步串行总线。见 [SPI](/peripherals/spi)。
- **SWD**：串行调试接口（比 JTAG 引脚少）。见 [下载调试烧录](/guide/debugging)。
- **SWO/ITM**：调试跟踪输出，可 printf 到调试器。见 [调试技巧](/practice/debug-skills)。
- **SYSCLK**：系统时钟。见 [时钟系统](/core/clocks)。
- **SysTick**：系统节拍定时器（HAL 时基/RTOS 时钟）。见 [中断](/core/interrupts)。
- **TIM**：定时器。见 [定时器](/peripherals/timer)。
- **TRGO**：定时器触发输出（触发 ADC/DAC）。见 [定时器](/peripherals/timer)。
- **TrustZone**：ARM 硬件安全隔离技术。见 [Cache、MPU](/core/cache-mpu)。

## U–Z

- **UART/USART**：通用异步/同步收发器（串口）。见 [串口](/peripherals/uart)。
- **USB**：通用串行总线。见 [USB](/peripherals/usb)。
- **VBAT**：备份域电源（纽扣电池）。见 [RTC 与备份域](/peripherals/rtc)。
- **VDD/VDDA**：主电源/模拟电源。见 [电源管理](/core/power)。
- **VTOR**：向量表偏移寄存器。见 [内存映射](/core/memory-map)、[Bootloader](/practice/bootloader)。
- **WWDG**：窗口看门狗。见 [看门狗](/peripherals/watchdog)。
- **看门狗**：防程序跑飞复位的定时器。
- **位带（bit-band）**：用地址位带映射单比特操作（F1/F4）。见 [体系结构](/core/architecture)。
- **复用（Alternate Function）**：引脚被外设复用，需配置 AF/AFIO。见 [GPIO](/peripherals/gpio)。
- **推挽/开漏**：GPIO 输出类型。见 [GPIO](/peripherals/gpio)。
- **尾链（tail-chaining）**：Cortex-M 中断切换优化。见 [中断](/core/interrupts)。
- **中断向量表**：异常处理函数地址表。见 [内存映射](/core/memory-map)。
- **启动文件**：复位后初始化向量表/堆栈的汇编文件。
- **描述符**：USB 设备自描述结构。见 [USB](/peripherals/usb)。
- **验收过滤器**：CAN 硬件层接收筛选。见 [CAN](/peripherals/can)。
- **占空比**：PWM 高电平时间占比。见 [定时器](/peripherals/timer)。
- **复位**：系统重新初始化，分上电/看门狗/软件复位等。
- **时钟树**：时钟信号从振荡器分频/倍频到各外设的路径。见 [时钟系统](/core/clocks)。

---

## 思考题

1. HSI 和 HSE 的区别是什么？
2. SR1 和 DR 在串口里分别是什么？
3. FMC 和 FSMC 有什么关系？
4. 推挽和开漏输出分别用于什么场景？

<details>
<summary>参考答案（点击展开）</summary>

1. HSI 是内部 RC（8MHz，无需晶振，精度低），HSE 是外部晶振（精度高，可倍频到 72MHz）。
2. SR1 是串口状态寄存器（TXE/RXNE 等标志），DR 是数据寄存器（收发共用）。
3. FMC 是 F7/H7 的存储器控制器，是 FSMC（F1/F4）的增强改名版本。
4. 推挽驱动强，适合一般输出；开漏需外部上拉，适合 I2C、线与、电平转换。

</details>
