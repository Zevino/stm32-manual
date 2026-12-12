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
- **Volatile**：C 关键字，告诉编译器该变量可能被本程序流程之外修改，每次都从内存重新读取。见 [代码组织](/guide/code-organization)。
- **位数（bit）vs 位宽（width）**：位数是数字有多少个二进制位；位宽指数据总线的宽度（8/16/32 位）。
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

## 术语补充：容易混淆的成对概念

附录最后集中列出**最容易混**的成对术语，以及一句话辨析：

| 成对概念 | 一句话辨析 |
|---------|-----------|
| **复位（Reset）vs 中断（Interrupt）** | 复位让程序从头执行并清寄存器；中断只是暂时跳到 ISR 再返回。 |
| **硬复位 vs 软复位** | 硬复位有外部/上电触发；软复位是 `NVIC_SystemReset()` 等软件写寄存器触发。 |
| **挂起（pending）vs 使能（enable）** | pending = 请求已到；enable = 允许 CPU 响应。两者都满足才进 ISR。 |
| **抢占优先级 vs 子优先级** | 抢占决定"能否打断",子优先级只在同抢占级别里决定"谁先",不能打断。 |
| **轮询（polling）vs 中断（interrupt）** | 轮询 CPU 自己反复查标志；中断由硬件在事件发生时通知。 |
| **推挽 vs 开漏** | 推挽能主动输出高与低；开漏只能拉低（高靠外部上拉）。 |
| **上拉 vs 下拉** | 上拉：空闲为高，按键接地为按下；下拉：空闲为低，按键接 VDD 为按下。 |
| **FIFO vs 环形缓冲（ring buffer）** | FIFO 是抽象概念（先入先出）；环形缓冲是实现方式之一（也常用 UART）。 |
| **中断上下文 vs 线程上下文** | ISR 里运行的代码，不能阻塞；任务/主循环是线程上下文，可等待。 |
| **Systick vs 定时器（TIM）** | SysTick 是内核自带的简单 24 位降计数，常用于 HAL 时基/RTOS；TIM 是专用外设（PWM/捕获/编码器）。 |
| **DMA vs 中断** | DMA 由硬件搬运数据，传输完成后才中断一次；中断方式每个字节/半字都要 CPU 参与。 |
| **Flash vs SRAM** | Flash 掉电不丢（程序与常量），SRAM 掉电即丢（变量与栈）。 |
| **寄存器版 vs HAL 版** | 前者直接操作寄存器，快且可控；后者是封装库，可读性和可移植性好，但有开销。 |
| **Volatile vs const** | volatile 告诉编译器"每次都要重新读"; const 告诉你"不会改",放在 Flash。 |
| **全局变量 vs 静态变量** | 都能保持值；全局有外部链接（别人可见），static 文件作用域，文件外不可见。 |
| **微秒延时 vs SysTick 延时** | busy-loop 微秒延时在其他中断下也不准（易受打断），SysTick/HAL_Delay 依赖时基与中断。 |
| **采样时间 vs 转换时间** | 采样时间是 ADC 保持电容充电时间；转换时间是逐次逼近全过程；总时间 = 采样 + 转换。 |
| **LSB vs mV** | 12 位 + 3.3 V 时 1 LSB = 0.806 mV；精度指标（INL/DNL）也用 LSB 表示。 |
| **分数波特率 vs BRR** | 实际比特率 = fCK / (16 × USARTDIV)；BRR 存的是含小数的 USARTDIV。 |
| **硬件 I2C vs 软件 I2C** | 硬件由外设产生时序；软件用 GPIO 模拟时序，可靠但占 CPU。 |
| **A 品 vs 国产替代** | 引脚兼容 ≠ 时序/精度/勘误兼容，换料要按 [选型](/compare/selection) 的实测清单逐项验证。 |

---

## 常用缩写速查（按字母）

```
ADC   模数转换         AFIO  复用功能重映射（F1）   AHB  高性能总线
APB   外设总线         ART   Flash 预取加速器（F4） BOOT 启动模式
BSRR  置位/复位寄存器  CAN   控制器局域网           CCR   捕获/比较寄存器
CMSIS ARM 内核标准软件接口                      CRC   循环冗余校验
DAC   数模转换         D-Cache 数据缓存（M7）       DMA   直接存储器访问
EXTI  外部中断         FIFO  先入先出              FMC/FSMC 外部存储器控制器
FPU   浮点单元         GPIO  通用 IO               HAL   硬件抽象层
HSE/HSI 高速外部/内部时钟                        I2C   集成电路总线
IAP   应用内编程       I-Cache 指令缓存（M7）       IWDG  独立看门狗
JTAG  调试接口         NVIC  嵌套向量中断控制器      PLL   锁相环
PVD   电压检测器       PWM   脉宽调制              RCC   复位与时钟控制
RDP   读保护           RTC   实时时钟              SAR   逐次逼近 ADC
SPI   串行外设接口     SWD   调试接口              SWO   调试跟踪输出
SYSCLK 系统时钟        TRGO  定时器触发输出          USB   通用串行总线
VBAT  备份电源         VTOR  向量表偏移            WWDG  窗口看门狗
```

---

## 思考题

1. HSI 和 HSE 的区别是什么？
2. SR1 和 DR 在串口里分别是什么？
3. FMC 和 FSMC 有什么关系？
4. 推挽和开漏输出分别用于什么场景？
5. "pending" 和 "enable" 有什么区别？为什么两者都满足才进 ISR？
6. 抢占优先级和子优先级的区别是什么？同抢占级别下高子优先级能打断低子优先级吗？
7. 为什么 ISR 里不能调用会等待的中断式 API（例如让别的函数等标志）?

<details>
<summary>参考答案（点击展开）</summary>

1. HSI 是内部 RC（F103 为 8 MHz，无需晶振，精度低、温漂大），HSE 是外部晶振（精度高，可倍频到 72 MHz）。HSI 上电即用，HSE 需起振且可能失败。
2. SR1（SR）是串口状态寄存器（TXE/RXNE 等标志 + 错误标志），DR 是数据寄存器（发送与接收共用一个地址，读=收，写=发）。
3. FMC 是 F7/H7 的存储器控制器，是 FSMC（F1/F4）的增强改名版本，新增 SDRAM 支持。寄存器名字从 `FSMC_` 改为 `FMC_`，结构类似。
4. 推挽驱动强，可输出高低电平，用于一般输出（LED、驱动 MOS 栅极等）；开漏只能拉低，高电平靠外部上拉，用于 I2C、多方共享的"线与"信号、电平转换、需要多个器件接同一根线。
5. pending = 请求已到达但尚未被服务；enable = 允许 CPU 响应。前者是"事情发生了"，后者是"允许处理"。只有硬件置 pending 且 NVIC 使能该中断（且优先级允许）时，CPU 才会进入 ISR。
6. 抢占优先级决定"能否打断正在执行的 ISR"（数值小=优先级高）；子优先级只在同抢占级别之间决定"谁先被服务"，**不能打断**。所以同抢占级别下的高子优先级无法抢占低子优先级的 ISR。
7. ISR 运行在中断上下文，不能阻塞等待，否则会阻塞比它优先级低的所有中断，甚至导致系统死锁/看门狗复位。应让 ISR 只清标志/发信号，把重活交给主循环或任务。

</details>
