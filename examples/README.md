# STM32 学习手册 · 可编译示例工程

12 个**寄存器版**最小工程，全部只依赖 `common/` 里的三个文件（最小寄存器头 / 启动文件 / 72 MHz 时钟），
不依赖 CMSIS、HAL、newlib，用 `arm-none-eabi-gcc` 或 `clang --target=arm-none-eabi` 都能一条命令编译。

| 示例 | 内容 | 对应章节 |
|------|------|---------|
| `01-gpio-blink` | PC13 LED 闪烁 + PA0 按键常亮（BSRR/BRR 置位复位） | [GPIO 详解](https://zevino.github.io/stm32-manual/peripherals/gpio) |
| `02-uart-echo` | USART1 115200 中断接收 + 环形缓冲 + 回显 | [串口 UART/USART](https://zevino.github.io/stm32-manual/peripherals/uart) |
| `03-timer-pwm` | TIM3_CH1 1 kHz PWM，占空比自动扫描 | [定时器全解](https://zevino.github.io/stm32-manual/peripherals/timer) |
| `04-exti-key` | PA0 下降沿 EXTI，中断置标志、主循环消抖 | [外部中断 EXTI](https://zevino.github.io/stm32-manual/peripherals/exit) |
| `05-adc-pa1` | ADC1_IN1 单次转换 + RSTCAL/CAL 校准 + SWSTART（EXTSEL=111+EXTTRIG）+ 71.5 周期采样 | [ADC 模数转换](https://zevino.github.io/stm32-manual/peripherals/adc) |
| `06-i2c-scan` | 软件 I2C 扫描 0x08~0x77，含 9 时钟总线恢复 | [I2C 总线](https://zevino.github.io/stm32-manual/peripherals/i2c) |
| `07-spi-w25q` | SPI1 读 W25Q32 JEDEC ID（验证 4 线接线） | [SPI 总线](https://zevino.github.io/stm32-manual/peripherals/spi) |
| `08-i2c-oled` | 软件 I2C 驱动 SSD1306，显示 "STM32 OK" | [完整项目实战](https://zevino.github.io/stm32-manual/practice/full-project) |
| `09-watchdog` | IWDG 条件喂狗 + 复位原因判断 | [看门狗 IWDG/WWDG](https://zevino.github.io/stm32-manual/peripherals/watchdog) |
| `10-rtc-tick` | LSI 驱动 RTC 32 位秒计数，LED 每秒翻转 | [RTC 与备份域](https://zevino.github.io/stm32-manual/peripherals/rtc) |
| `11-dma-adc` | ADC1 + DMA1_CH1 循环采集 100 点，半满/全满中断 | [DMA 深入](https://zevino.github.io/stm32-manual/core/dma) |
| `12-flash-param` | Flash 最后一页保存参数（CRC16 + 回读校验） | [内部 Flash 与 Option Bytes](https://zevino.github.io/stm32-manual/guide/flash-option-bytes) |

## 目录结构

```
examples/
├── Makefile                    一条 make 编译全部 12 个示例
├── common/
│   ├── stm32f103c8.ld          链接脚本：64 KB Flash / 20 KB RAM，64 KB 全部给代码 + 12 示例不用参数页
│   ├── startup_stm32f103xb.S   向量表 + 启动代码（GNU as 语法）
│   ├── inc/stm32f103_min.h     最小寄存器定义（与 stm32f103xb.h 布局一致，只用到的那些）
│   ├── inc/minilib.h
│   └── src/
│       ├── system_stm32f103.c  72 MHz 时钟 + SysTick 1 ms + delay_ms/millis
│       └── minilibc.c          memcpy/memset/strlen 最小实现
├── 01-gpio-blink/main.c
├── ...
└── 12-flash-param/main.c
```

## 编译

```bash
# 0. 准备工具链（二选一）
#    a) xPack arm-none-eabi-gcc：https://github.com/xpack-dev-tools/arm-none-eabi-gcc-xpack/releases
#       解压后把 bin/ 加入 PATH
#    b) 你已经装了 STM32CubeIDE：用它自带的 arm-none-eabi-gcc，make PREFIX=... 指定路径

make                    # 编译全部 → build/<示例名>/<示例名>.elf / .bin / .hex
make 01-gpio-blink      # 只编译一个
make flash NAME=01-gpio-blink   # 用 st-flash 烧录到 0x08000000
make clean
```

用 clang 也一样（Android NDK / LLVM 自带 `clang --target=arm-none-eabi`）：

```bash
make CC="clang --target=arm-none-eabi" OBJCOPY=llvm-objcopy SIZE=llvm-size
```

## 实测编译体积（clang 19，`-O2 -ffunction-sections --gc-sections`）

| 示例 | text | data | bss |
|------|------|------|-----|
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

（`bss` 里约 1 KB 是链接脚本预留的最小栈，不是变量占用。）

## 三个必须说明的设计决定

1. **自带最小寄存器头而不是引入 CMSIS**：示例要"解压就能编译"，不能要求装 Keil Pack 或下载 CMSIS 包。
   `stm32f103_min.h` 的结构体布局、位定义与 `stm32f103xb.h` 完全一致，产品工程请换成官方头文件。
2. **`-nostdlib -ffreestanding` + 自带 `minilibc.c`**：不依赖 newlib 的 `_sbrk`、`_write` 等桩函数，
   也不链接 libgcc 的软浮点。示例里没有 `printf("%f")` —— 要做格式化输出请按
   [串口章的 printf 重定向](https://zevino.github.io/stm32-manual/peripherals/uart) 处理。
3. **启动文件是 GNU as 语法**（`.S`），不是 Keil 的 armasm 语法（`startup_stm32f103xb.s`）。两者内容一一对应，
   只是写法不同；用 Keil 的读者请对照 [内存映射与启动流程](https://zevino.github.io/stm32-manual/core/memory-map)。

## 已验证

- 12 个示例全部编译链接通过、**0 警告**（clang 19，`-Wall -Wextra`），向量表在 0x08000000，入口地址在 Flash 内。
- 未在真实开发板上跑过（本仓库没有硬件）；上板时若现象与注释不符，优先查接线与 [调试与排错](https://zevino.github.io/stm32-manual/practice/debug-skills)。
