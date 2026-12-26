---
title: 示例工程（可编译）
outline: deep
---

# 示例工程：12 个能直接编译的寄存器版最小工程

> 源码位置：[仓库 `examples/` 目录](https://github.com/Zevino/stm32-manual/tree/main/examples)（GitHub 上可在线看，克隆后本地 `make` 即可）。
> 本章说明这些工程**怎么编、怎么烧、每个示例对应哪一章**，以及三个刻意为之的设计决定。

---

## 一、为什么另做一套 examples

书里的代码片段是"讲解用"的：依赖 ST 官方头文件、HAL 库、某个板子的引脚。把它们直接复制到 Keil 里往往少这个少那个。`examples/` 是一套**自包含、可独立编译**的最小工程：

- 不依赖 CMSIS / HAL / newlib，只用 `common/` 里 4 个文件 + 每个示例 1 个 `main.c`；
- 任何 ARM 工具链都能编：`arm-none-eabi-gcc` 或 `clang --target=arm-none-eabi`；
- 全部是**寄存器版**（和正文"寄存器版"代码一一对应），HAL 版请看各章正文以及 [完整项目](/practice/full-project)。

```
examples/
├── Makefile                    一条 make 编译全部 12 个示例
├── README.md
├── common/
│   ├── stm32f103c8.ld          链接脚本：64 KB Flash / 20 KB RAM
│   ├── startup_stm32f103xb.S   59 个向量项（16 系统异常 + 43 外设 IRQ）+ Reset_Handler
│   ├── inc/stm32f103_min.h     最小寄存器定义（与 stm32f103xb.h 布局一致）
│   ├── inc/minilib.h
│   └── src/
│       ├── system_stm32f103.c  72 MHz 时钟 + SysTick 1 ms + delay_ms/millis
│       └── minilibc.c          memcpy/memset/strlen 的最小实现
├── 01-gpio-blink/main.c
├── 02-uart-echo/main.c
├── ...
└── 12-flash-param/main.c
```

---

## 二、12 个示例一览

| 示例 | 内容 | 接线（Blue Pill F103C8T6） | 对应章节 |
|------|------|--------------------------|---------|
| `01-gpio-blink` | PC13 LED 1 Hz 闪烁；按住 PA0 常亮 | 板载 LED(PC13)、KEY(PA0→GND) | [GPIO 详解](/peripherals/gpio)、[第一个工程](/guide/hello-world) |
| `02-uart-echo` | USART1 115200 中断接收 + 环形缓冲 + 回显 | PA9→USB-TTL RXD，PA10←TXD，共地 | [串口 UART/USART](/peripherals/uart) |
| `03-timer-pwm` | TIM3_CH1 1 kHz PWM，占空比自动扫描 | PA6 → 示波器，或 LED + 1 kΩ 到 GND | [定时器全解](/peripherals/timer)、[电机控制](/practice/motor-control) |
| `04-exti-key` | PA0 下降沿 EXTI，中断置标志、主循环消抖 | PA0 按键到 GND（内部上拉） | [外部中断 EXTI](/peripherals/exit) |
| `05-adc-pa1` | ADC1_IN1 单次转换 + 校准 + 71.5 周期 | PA1 接 0~3.3 V 可调电压（电位器） | [ADC 模数转换](/peripherals/adc) |
| `06-i2c-scan` | 软件 I²C 扫描 0x08~0x77，含 9 时钟总线恢复 | PB6=SCL、PB7=SDA，各 4.7 kΩ 上拉到 3.3 V | [I²C 总线](/peripherals/i2c) |
| `07-spi-w25q` | SPI1 读 W25Q32 JEDEC ID（0xEF 0x40 0x16） | PA4=CS、PA5=SCK、PA6=MISO、PA7=MOSI | [SPI 总线](/peripherals/spi) |
| `08-i2c-oled` | 软件 I²C 驱动 SSD1306，显示 "STM32 OK" | 同 06：PB6/PB7 + 3.3 V/GND | [完整项目实战](/practice/full-project) |
| `09-watchdog` | IWDG 条件喂狗 + 读 RCC_CSR 判断是否被看门狗复位 | 无需外设；LED 指示 | [看门狗 IWDG/WWDG](/peripherals/watchdog) |
| `10-rtc-tick` | LSI 驱动 RTC 32 位秒计数，LED 每秒翻转 | 板载 LED(PC13) | [RTC 与备份域](/peripherals/rtc) |
| `11-dma-adc` | ADC1 + DMA1_CH1 循环采集 100 点，半满/全满中断 | PA0 接电位器或 GND/3.3 V | [DMA 深入](/core/dma)、[多外设联动](/practice/cross-peripheral) |
| `12-flash-param` | Flash 最后一页（0x0800FC00）保存参数：双槽 + CRC16 + 回读校验 | 无需外设；重启后看串口/调试变量 | [内部 Flash 与 Option Bytes](/guide/flash-option-bytes) |

> 所有示例的 `main.c` 文件头都写了：实验现象、接线、用到的寄存器位、以及对应的正文链接。

---

## 三、编译与烧录

```bash
cd examples

# 默认用 arm-none-eabi-gcc（把它的 bin 加入 PATH，或 make PREFIX=/path/to/bin/arm-none-eabi-）
make                     # 编译全部示例 → build/<名>/<名>.elf / .bin / .hex
make 01-gpio-blink       # 只编译一个
make list                # 列出所有示例

# 用 clang 也一样（Android NDK / LLVM 自带 arm-none-eabi 目标）
make CC="clang --target=arm-none-eabi" OBJCOPY=llvm-objcopy SIZE=llvm-size

# 烧录（需要 stlink-tools 的 st-flash；接的是 ST-Link）
make flash NAME=01-gpio-blink
# 或者手动
st-flash write build/01-gpio-blink/01-gpio-blink.bin 0x08000000

make clean
```

| 工具 | 说明 |
|------|------|
| xPack arm-none-eabi-gcc | 官方 Release 页下载解压即可，无需安装 |
| STM32CubeIDE 自带工具链 | 在 `STM32CubeIDE/plugins/.../tools/bin` 下，用 `make PREFIX=...` 指定 |
| `st-flash` / `STM32CubeProgrammer` / `pyocd` | 任选其一烧录 `.bin`（地址 `0x08000000`）或 `.hex`/`.elf` |
| 没有硬件？ | 所有示例都能编译通过；**未在真实开发板上跑过**，上板现象与注释不符时优先查接线与 [调试与排错](/practice/debug-skills) |

::: tip 编译产物里看什么
- `make` 最后一行会打印 `.elf` 的大小：`text data bss`。`text` 就是 Flash 占用，`bss` 里约 1 KB 是链接脚本预留的最小栈（`_Min_Stack_Size = 0x400`）。
- 想看反汇编：`arm-none-eabi-objdump -d build/01-gpio-blink/01-gpio-blink.elf | less`
- 想确认向量表：`arm-none-eabi-readelf -S build/...elf`，`.isr_vector` 应在 `0x08000000`、大小 `0xec`（59 个向量 × 4 字节）。
:::

---

## 四、实测体积（clang 19，`-O2 -ffunction-sections --gc-sections`）

| 示例 | text (B) | data (B) | bss (B) |
|------|---------:|---------:|--------:|
| 01-gpio-blink | 706 | 4 | 1028 |
| 02-uart-echo | 2180 | 4 | 1100 |
| 03-timer-pwm | 732 | 4 | 1028 |
| 04-exti-key | 890 | 4 | 1036 |
| 05-adc-pa1 | 890 | 4 | 1036 |
| 06-i2c-scan | 1820 | 4 | 1028 |
| 07-spi-w25q | 974 | 4 | 1036 |
| 08-i2c-oled | 2811 | 4 | 2052 |
| 09-watchdog | 734 | 4 | 1036 |
| 10-rtc-tick | 946 | 4 | 1028 |
| 11-dma-adc | 1020 | 4 | 1236 |
| 12-flash-param | 2394 | 4 | 1052 |

（`bss` 里约 1 KB 是链接脚本预留的最小栈，不是变量占用。HAL + CubeMX 的同类工程 text 通常在 8~15 KB，这就是"裸寄存器"和"HAL"的实际差别。）

---

## 五、三个必须说明的设计决定

### 5.1 自带最小寄存器头，而不是引入 CMSIS

示例要"拷出来就能编译"，不能要求装 Keil Pack 或下载 CMSIS 包。`stm32f103_min.h` 里**只定义示例用到的那部分寄存器**，结构体的字段顺序、偏移与 `stm32f103xb.h` 完全一致（同名字段、同偏移）。**正式产品工程请换成 ST 官方头文件**。

### 5.2 `-nostdlib -ffreestanding` + 自带 `minilibc.c`

不链接 newlib，就不需要 `_sbrk`、`_write`、`_close` 这些系统调用桩，也不会把 `printf("%f")` 拖进 10 KB 的软浮点库。示例因此只需要 5 个库函数：`memcpy/memset/memmove/memcmp/strlen`，全在 `minilibc.c` 里。**要做格式化输出**请按 [串口章 · printf 重定向](/peripherals/uart) 处理，不要指望这个最小工程自带 `printf`。

### 5.3 启动文件是 GNU as 语法（`.S`），不是 Keil 的 armasm（`.s`）

两者内容一一对应（向量表 + `Reset_Handler` 复制 `.data`/清 `.bss`/跳 `main`），只是写法不同（GNU as 用 `.word`、`.thumb_func`，armasm 用 `DCD`、`PROC/ENDP`）。用 Keil 的读者请对照 [内存映射与启动流程](/core/memory-map) 理解差异。

---

## 六、示例里能学到的"最小可用配置"速查

| 外设 | 最少要写的寄存器 | 对应的坑（详见各章） |
|------|----------------|-------------------|
| GPIO 输出 | RCC_APB2ENR + CRL/CRH（CNF+MODE） + BSRR | 复位后是浮空输入；CRH 管 8~15 脚 |
| EXTI | AFIO_EXTICR + EXTI_IMR/RTSR/FTSR + NVIC_IPR | 必须开 AFIO 时钟；中断里写 EXTI->PR 清标志 |
| USART | BRR + CR1(UE/TE/RE/RXNEIE) + NVIC | BRR 用 APB1/APB2 时钟算；先读 SR 再读 DR |
| TIM PWM | PSC/ARR/CNT + CCMR(OCxM/OCxPE) + CCER(CCxE) + CR1(CEN) | TIM1 还要 BDTR.MOE；APB1 定时器时钟 ×2 |
| ADC | CR2(ADON/CAL/SWSTART/EXTSEL) + SMPR + SQR | 上电后等 ≥1 µs 再校准；72 MHz/6=12 MHz ≤ 14 MHz |
| I²C（软件） | GPIO 开漏 + 上拉；上电后发 9 个 SCL 恢复 | 多设备共享时必须只允许一个事务 |
| SPI | CR1(MSTR/BR/SPE/SSM/SSI) + SR(TXE/RXNE/BSY) | 发的同时必须收（全双工）；BSY 清零才算发完 |
| IWDG | KR(0x5555 解锁/0xCCCC 启动/0xAAAA 喂狗) + PR/RLR | 启动后不能关；读 RCC_CSR 查复位原因 |
| RTC | RCC_BDCR + PWR_CR.DBP + PRL/CNT/CRL | LSI 误差大；写入后等 RTOFF |
| DMA | CCR/CNDTR/CPAR/CMAR + 清 IFCR | 循环模式要置 CIRC；半满/全满对应 HTIF/TCIF |
| Flash | KEYR 解锁 → PER/STRT 擦页 → PG 写半字 → LOCK | 编程只能 1→0；先擦后写；解除 RDP 全片擦 |

---

## 七、常见问题

| 现象 | 原因 / 解决 |
|------|------------|
| `make` 报 `arm-none-eabi-gcc: not found` | 装工具链或用 `make PREFIX=...`/`make CC=clang --target=arm-none-eabi` |
| `ld: cannot find -lc` 或 `undefined reference to _sbrk` | 链接脚本/CFLAGS 里被改掉了 `-nostdlib`；保持 Makefile 原样 |
| 链接报内存区域 never defined | `stm32f103c8.ld` 里 `_estack` 要写在 `MEMORY { }` **之后**（本工程已处理） |
| 烧进去 LED 不闪 | 是不是把 `.elf` 当 bin 烧了？用 `.bin`/`.hex`；检查复位后 BOOT0=0 |
| 串口收到乱码 | USB-TTL 的波特率设 115200；TX/RX 交叉；用 02 示例自带计算好的 BRR |
| 示例 07 读到的 JEDEC ID 全 0xFF | Flash 模块没接好/CS 没接/供电未接；先量 3.3 V |

---

## 思考题

1. 为什么示例工程不直接用 ST 的 HAL 库？说两条理由，再说一条"什么项目该用 HAL"。
2. `-nostdlib -ffreestanding` 下，为什么 C 语言里的 `memset` 必须自己实现？编译器不是会优化成库调用吗？
3. 02-uart-echo 用中断接收 + 环形缓冲，如果改成"中断里直接 `printf` 回显"会有什么问题？
4. 12-flash-param 的参数页为什么放在 `0x0800FC00` 而不是 `0x08000000`？链接脚本需要配合改什么？
5. 示例里的 `system_stm32f103.c` 把 SysTick 配成 1 ms，这对默认优先级意味着什么？如果中断里忙等 `millis()` 会怎样？

<details>
<summary>参考答案（点击展开）</summary>

1. ① 示例要能在没有 CubeMX/Keil Pack 的机器上"拷贝即编译"，HAL 依赖整套库与 CubeMX 生成的初始化代码；② 示例的目的是让读者看清**寄存器位**本身，HAL 把位操作藏起来了；③ 小工程用寄存器版体积小（几百字节 vs 8~15 KB）。项目该用 HAL 的情形：外设多、要跨 F1/F4/H7 复用、团队协作、需要 CubeMX 快速配置时钟树/引脚、要上 USB/以太网/EtherCAT 这类协议栈复杂到不适合裸写的场景。
2. `-ffreestanding` 下编译器会假设标准库函数存在，可能把循环（如逐字节拷贝）**优化成 `memcpy` 调用**（structure copy），甚至分解 `memset`。不链接 libc 时这些调用会变成未定义符号。所以要么提供 `minilibc.c`（本例做法），要么加 `-fno-builtin` 阻止优化成库调用；示例两者都做了（提供了实现）。
3. 中断里 `printf` 会长时间占用中断（阻塞式发送、格式化计算），期间其他中断（包括 SysTick）响应延迟，可能丢字节；并且重入时缓冲区会被覆盖。中断里应该只把字节放进环形缓冲，主循环消费并发送。
4. 第 0 页是程序入口/向量表，写参数会覆盖代码；F103C8 最后一页（第 63 页，0x0800FC00）在程序较小时不会被用到，且擦除它不伤代码。链接脚本要把 `FLASH LENGTH` 从 64K 改成 `62K`（让出最后两页）或在文档里声明程序必须小于 62 KB；本示例为简化保留 64K（程序仅 2.4 KB），产品工程必须让出来（见 [Flash 章](/guide/flash-option-bytes)）。
5. SysTick 默认优先级（如 15 或 CMSIS 默认最低）意味着它在高优先级中断里不会抢占；如果高优先级中断里 `while (millis() - t0 < 10) {}` 等待，SysTick 中断可能被该中断压住而**不计数**（如果 SysTick 优先级更低），`millis()` 永远不前进 → 死等。所以中断里绝不能忙等基于 SysTick 的延时，只能用主循环/状态机。
</details>
