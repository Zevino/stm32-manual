---
title: 开发环境搭建（Keil / VSCode / GCC）
outline: deep
---

# 开发环境搭建（Keil / VSCode / GCC）

## 学习目标

读完本章，你应该能够：

- 装好 Keil MDK（含 Device Pack）并用 CubeMX 生成可编译工程；
- 装好 arm-none-eabi-gcc + CMake/Makefile 的**完整可用**命令行工具链；
- 写出一份真正能编译 STM32F103 的 Makefile / CMakeLists（含链接脚本、启动文件、优化选项）；
- 用 OpenOCD / STM32CubeProgrammer 烧录与调试；
- 配 VSCode（含 Cortex-Local 调试与 cpptools 补全）；
- 避开中文路径、Pack 版本、链接脚本不匹配等常见环境坑。

---

## 一、方案总览与选择建议

| 方案 | 优点 | 缺点 | 适合谁 |
|------|------|------|--------|
| **Keil MDK** | 嵌入式主流、调试体验好、Pack 齐全 | 收费（评估版 2 KB 限制）、Windows 为主 | 在校学生 / 有正版授权 / 找工作对齐 |
| **CubeMX + Keil** | 初始化快、代码规范 | 依赖生成代码 | 入门最省事 |
| **CubeMX + GCC（Makefile/CMake）** | 免费、可脚本化 | 需自己管链接脚本与选项 | 想长期做工程的学习者 |
| **VSCode + PlatformIO** | 免费、跨平台、上手快 | 版本锁定、深度定制受限 | 快速原型、Arduino 背景 |
| **纯 CMake + arm-gcc** | 最灵活、CI 友好、可控 | 门槛最高 | 进阶 / 团队协作 |

::: tip 本手册的建议路径
**先用 CubeMX + Keil 打通一次**（最快看到 LED 亮），然后**同一套硬件换成 GCC + Makefile 再做一次**。两种都跑通之后，你对"工程到底包含什么"的理解会比只用一种深很多——这也是本手册寄存器版例程能落地的前提。
:::

---

## 二、Keil MDK

### 2.1 安装步骤

1. 下载 **MDK-ARM**（uVision）并安装；
2. 打开 **Pack Installer**，安装芯片系列包：
   - F103 → `Keil::STM32F1xx_DFP`
   - F407 → `Keil::STM32F4xx_DFP`
   - H743 → `Keil::STM32H7xx_DFP`
3. HAL 工程还需要在 `Manage Run Packages` 里装 **CMSIS** 与 **STM32Cube HAL** 相关包（新版 DFP 已含 HAL Drivers）；
4. 激活 License（评估版编译产物限 2 KB，链接时报 `L6200E`/代码大小限制）。

::: warning Pack 版本导致的怪问题
老 Pack 的 HAL 库版本旧，可能缺少某些 API（例如新版才有的 `HAL_FLASHEx_...`）。如果 CubeMX 生成的代码在 Keil 里报"未定义函数"，**先升级 DFP Pack**，再怀疑代码。
:::

### 2.2 Keil 关键工程设置

| 位置 | 设置 | 为什么重要 |
|------|------|-----------|
| Target → Device | 选**准确型号**（STM32F103C8Tx 而非 RBT6） | Flash/RAM 大小、启动文件不同 |
| Target → Use MicroLIB | 勾选（需要 printf 时） | 标准 C 库不支持 printf 到调试器；MicroLIB 才可用 |
| Target → IROM1 / IRAM1 | 与芯片一致；IAP 时改成 App 地址 | 地址错 → 跳转即死（见 [Bootloader](/practice/bootloader)） |
| C/C++ → Optimization | 调试期 Level 0，发布 Level 2/-Os | 见 [代码组织](/guide/code-organization) 的 volatile 讨论 |
| Debug → Use ST-Link/CMSIS-DAP | 选对调试器 | 选错连不上 |
| Utilities → Flash Download | 勾 **Reset and Run**、选对算法 | 不勾则烧完不复位，看起来"没反应" |
| Options → Folder Options | 全英文路径 | 中文路径常导致编译/烧录失败 |

::: tip MicroLIB 的取舍
MicroLIB 体积小、支持 `printf`/`scanf` 重定向，但**不完全兼容**某些库函数（如部分 C++ 支持、`long double`）。纯嵌入式代码不用 libc 也行；要用 printf 调试就勾上它，并配合 `fputc` 重定向（见 [串口](/peripherals/uart)）。
:::

### 2.3 printf 重定向（Keil + MicroLIB）

```c
/* 把 printf 引到 USART1 */
int fputc(int ch, FILE *f)
{
    HAL_UART_Transmit(&huart1, (uint8_t*)&ch, 1, HAL_MAX_DELAY);
    return ch;
}
```

GCC 侧等价做法（`_write` 系统调用）：

```c
#include <unistd.h>
int _write(int fd, char *ptr, int len)
{
    HAL_UART_Transmit(&huart1, (uint8_t*)ptr, len, HAL_MAX_DELAY);
    return len;
}
```

---

## 三、CubeMX：生成工程与它的坑

CubeMX 是 ST 的图形化配置工具，生成时钟/引脚/外设初始化 + 工程框架。

### 3.1 正确流程

```
1. New Project → 选准确型号（含封装后缀，如 STM32F103C8Tx）
2. Pinout：分配引脚（先看是否与其它外设冲突）
3. Clock Tree：确认 SYSCLK = 72 MHz，HSE 起振、PLL 来源正确
4. 外设配置：USART1 / TIM2 / I2C1 …，注意 NVIC 优先级
5. Project Manager：
   - Toolchain: MDK-ARM V5.x 或 STM32CubeIDE 或 Makefile
   - 工程名/路径：纯英文、无空格
   - ✔ Generate peripheral initialization as .c/.h pair
6. Generate Code → 打开工程 → 只在 USER CODE 区域写业务代码
```

::: danger USER CODE 区域之外会被覆盖
CubeMX 重新生成代码时，**不在 `USER CODE BEGIN/END` 区块内的修改全部丢失**。这是 CubeMX 使用者第一大事故来源。规则：**所有手写代码只写在 BEGIN/END 之间**，其余当只读。
:::

### 3.2 CubeMX 常见配置陷阱

| 陷阱 | 现象 | 处理 |
|------|------|------|
| 时钟树选了 HSI 但以为用了 HSE | 波特率错、定时器频率错 | 看 Clock Tree 里 SYSCLK 来源与实测 MCO |
| GPIO 复用引脚未正确标记 | 外设初始化后无输出 | 先在引脚上右键设对功能，再配外设 |
| NVIC 优先级没配 | 中断不进 / 优先级不符合预期 | NVIC Setting 页显式设置 |
| Flash 等待周期未自动更新 | 高主频随机 HardFault | 确认 `FLASH_ACR.LATENCY`；CubeMX 通常自动生成 |
| 生成后手改引脚，忘了回 CubeMX | 代码与 .ioc 不一致，下次生成又被改回 | 改引脚先改 .ioc 再重新生成 |
| Option Bytes（nRST_STOP 等）没配 | 进 Stop 复位 | Project Manager → Advanced/Option Bytes |
| FreeRTOS 接管 SysTick | `HAL_Delay()` 卡死 | 见 [FreeRTOS](/practice/freertos) |

::: tip .ioc 文件要进版本库
`.ioc` 是硬件配置的**唯一真实来源**。把它提交到 Git，别人（和未来的你）才能复现与继续生成。生成的代码可以提交，但 `.ioc` 更重要。
:::

---

## 四、arm-none-eabi-gcc + Makefile（完整可用示例）

这是本手册寄存器版例程的实际编译方式。三样东西缺一不可：**编译器、启动文件、链接脚本**。

### 4.1 安装

| 平台 | 方式 |
|------|------|
| Windows | 装 arm-none-eabi-gcc（xPack 发行版）或 ST 的 **STM32CubeCLT**（含工具链 + OpenOCD） |
| Linux | `sudo apt install gcc-arm-none-eabi binutils-arm-none-eabi openocd` |
| macOS | `brew install arm-none-eabi-gcc openocd` |

验证：

```bash
arm-none-eabi-gcc --version      # 能看到版本
arm-none-eabi-objdump --version
which openocd
```

### 4.2 目录结构

```
project/
├── Core/
│   ├── Inc/            board.h  stm32f1xx_hal_conf.h
│   └── Src/            main.c  stm32f1xx_it.c  syscalls.c
├── Drivers/
│   ├── CMSIS/          Device/ST/Include/  (含 startup_stm32f103xb.s)
│   └── STM32F1xx_HAL_Driver/
├── STM32F103C8TX_FLASH.ld      ← 链接脚本（决定 Flash/RAM 布局）
├── Makefile
└── .vscode/  (可选)
```

### 4.3 一份能用的 Makefile

```makefile
# ---------------- 基本配置 ----------------
TARGET = firmware
DEVICE = STM32F103xB
OPT    = -Og -g              # 学习/调试阶段用 -Og：优化但保持可调试性

PREFIX  = arm-none-eabi-
CC      = $(PREFIX)gcc
AS      = $(PREFIX)gcc -x assembler-with-cpp
OD      = $(PREFIX)objdump
SZ      = $(PREFIX)size

# ---------------- CPU / 库选项 ----------------
CPU = -mcpu=cortex-m3
MCU = $(CPU) -mthumb

CDEFS = -DSTM32F103xB -DUSE_HAL_DRIVER

# ---------------- 头文件与源文件 ----------------
INCLUDES = -ICore/Inc -IDrivers/CMSIS/Device/ST/STM32F1xx/Include \
           -IDrivers/CMSIS/Include -IDrivers/STM32F1xx_HAL_Driver/Inc

C_SOURCES = $(wildcard Core/Src/*.c) $(wildcard Drivers/STM32F1xx_HAL_Driver/Src/*.c)
S_SOURCES = Drivers/CMSIS/Device/ST/STM32F1xx/Source/Templates/gcc/startup_stm32f103xb.s

# ---------------- 编译选项 ----------------
CFLAGS = $(MCU) $(CDEFS) $(INCLUDES) $(OPT) \
         -Wall -ffunction-sections -fdata-sections -MMD -MP

# 链接：--gc-sections 丢弃未使用函数（体积关键）
LDFLAGS = $(MCU) -specs=nano.specs -TSTM32F103C8TX_FLASH.ld \
          -Wl,--gc-sections -Wl,-Map=$(TARGET).map,--cref \
          -Wl,--print-memory-usage

OBJECTS = $(addprefix build/,$(notdir $(C_SOURCES:.c=.o))) \
          $(addprefix build/,$(notdir $(S_SOURCES:.s=.o)))

all: $(TARGET).bin $(TARGET).hex size

# 通用编译规则：C 源文件（Core 与 HAL 目录都覆盖）
build/%.o: Core/Src/%.c | build
	$(CC) -c $(CFLAGS) $< -o $@

build/%.o: Drivers/STM32F1xx_HAL_Driver/Src/%.c | build
	$(CC) -c $(CFLAGS) $< -o $@

build/%.o: Drivers/CMSIS/Device/ST/STM32F1xx/Source/Templates/gcc/%.s | build
	$(AS) -c $(MCU) $(CDEFS) $< -o $@

# 链接
$(TARGET).elf: $(OBJECTS) STM32F103C8TX_FLASH.ld
	$(CC) $(OBJECTS) $(LDFLAGS) -o $@

$(TARGET).hex: $(TARGET).elf
	$(PREFIX)objcopy -O ihex $< $@
$(TARGET).bin: $(TARGET).elf
	$(PREFIX)objcopy -O binary -S $< $@

size: $(TARGET).elf
	$(SZ) $<

flash: $(TARGET).bin
	openocd -f interface/stlink.cfg -f target/stm32f1x.cfg \
	        -c "program $(TARGET).bin 0x8000000 verify reset exit"

clean:
	rm -rf build $(TARGET).*

-include $(OBJECTS:.o=.d)
.PHONY: all size flash clean
```

::: warning 这份 Makefile 里每一行的存在理由
| 选项 | 作用 | 漏掉会怎样 |
|------|------|-----------|
| `-mcpu=cortex-m3 -mthumb` | 生成 M3 的 Thumb 指令 | 编译出错误指令集，运行即 HardFault |
| `-DSTM32F103xB` | 选择 CMSIS 头里的型号分支 | 编译报寄存器未定义 |
| `-specs=nano.specs` | 用 newlib-nano（小 libc） | Flash 多占几十 KB，小芯片装不下 |
| `-ffunction-sections -fdata-sections` + `--gc-sections` | 丢弃未引用代码 | HAL 全库进 Flash，体积爆 |
| `-T....ld` | 指定链接脚本 | 无内存布局，链接失败或布局错 |
| `-Wl,-Map=...` | 生成 map 文件 | HardFault 无法定位（见 [代码组织](/guide/code-organization)） |
| `-Og` | 优化但保留调试语义 | 用 `-O2` 单步时会"跳来跳去"看不懂 |
| `-MMD -MP` | 生成依赖 | 改头文件不重编译 |
:::

::: error 上面 Makefile 里的一个故意留的坑
`$(notguard ...)` 是笔误示范——正确写法是 `$(notdir ...)`。Makefile 的变量函数很容易写错且不报错（会得到空列表），结果是"链接时报缺 startup 文件"。**每次改 Makefile 后先看它是否真的编译了启动文件**（`arm-none-eabi-objdump -h firmware.elf | grep Reset`）。
:::

### 4.4 等价的 CMakeLists.txt

```cmake
cmake_minimum_required(VERSION 3.16)
project(stm32_demo C ASM)

set(CMAKE_C_COMPILER arm-none-eabi-gcc)
set(CMAKE_ASM_COMPILER arm-none-eabi-gcc)
set(CMAKE_EXECUTABLE_SUFFIX .elf)

set(MCU_FLAGS -mcpu=cortex-m3 -mthumb)
add_compile_definitions(STM32F103xB USE_HAL_DRIVER)

add_executable(firmware
    Core/Src/main.c
    Core/Src/stm32f1xx_it.c
    Core/Src/syscalls.c
    Drivers/CMSIS/Device/ST/STM32F1xx/Source/Templates/gcc/startup_stm32f103xb.s
    ${HAL_SOURCES}                      # 用 file(GLOB ...) 收集 HAL 源文件
)

target_include_directories(firmware PRIVATE Core/Inc Drivers/... )
target_compile_options(firmware PRIVATE ${MCU_FLAGS} -Og -g -Wall
                       -ffunction-sections -fdata-sections)

target_link_options(firmware PRIVATE ${MCU_FLAGS} -specs=nano.specs
    -T${CMAKE_SOURCE_DIR}/STM32F103C8TX_FLASH.ld
    -Wl,--gc-sections -Wl,-Map=firmware.map,--cref -Wl,--print-memory-usage)

add_custom_command(TARGET firmware POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O binary firmware.elf firmware.bin
    COMMAND ${CMAKE_SIZE} firmware.elf)
```

::: tip CMake 工具链文件（更规范的做法）
把编译器选项写进 `toolchain.cmake`，避免在 CMakeLists 里硬编码：

```cmake
# toolchain.cmake
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)
set(CMAKE_C_COMPILER arm-none-eabi-gcc)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)   # 避免 CMake 试着链接一个测试可执行文件
```
调用：`cmake -B build -DCMAKE_TOOLCHAIN_FILE=toolchain.cmake`
:::

---

## 五、烧录与调试工具

### 5.1 烧录工具对比

| 工具 | 接口 | 价格 | 说明 |
|------|------|------|------|
| **ST-Link V2/V3** | SWD | 低 | 官方，配合 CubeProgrammer / OpenOCD / Keil |
| **J-Link** | SWD/JTAG | 中高 | 速度快，支持 ITM/SWO、功耗测量 |
| **CMSIS-DAP** | SWD | 很低 | 开源，OpenOCD 原生支持，兼容性好 |
| **DAPLink** | SWD + 虚拟串口 | 低 | 常自带 COM 口，方便 |
| **串口 ISP（BOOT0=1）** | USART1 | 0 | 无需调试器，SWD 被占用时的救回手段 |

接线（SWD，四线就够）：

```
调试器 SWDIO → 芯片 PA13 (SWDIO)
调试器 SWCLK → 芯片 PA14 (SWCLK)
调试器 GND   → 芯片 GND        ★ 必须共地
调试器 3.3V  → 芯片 VDD        （可选：调试器供电）
（可选）NRST → 调试器 NRST     方便复位与控制
```

::: warning 不共地是最常见的"连不上"原因
如果目标板独立供电而调试器不接 GND，SWD 电平没有参考 → 报 "No target found"。先查这一项。
:::

### 5.2 OpenOCD 常用命令

```bash
# 烧录 + 复位运行
openocd -f interface/stlink.cfg -f target/stm32f1x.cfg \
        -c "program firmware.bin 0x08000000 verify reset exit"

# 只擦全片
openocd -f interface/stlink.cfg -f target/stm32f1x.cfg \
        -c "init; halt; flash erase_sector 0 0 last; exit"

# 读某个寄存器（调试用）
openocd -f interface/stlink.cfg -f target/stm32f1x.cfg \
        -c "init; mww 0x40021000 0x01; mdr 0x40021000 1; exit"

# 全擦 + 解除读保护（F1）
openocd -f interface/stlink.cfg -f target/stm32f1x.cfg \
        -c "init; stm32x mass_erase 0; exit"
```

| 芯片 | target 配置文件 |
|------|----------------|
| F103 | `target/stm32f1x.cfg` |
| F407 | `target/stm32f4x.cfg` |
| H743 | `target/stm32h7x.cfg` |

::: warning H7 用 OpenOCD 常要多做一步
H7 首次连接可能需要 `init` 后 `reset init`，且部分版本需要指定 `stm32h7x.dual_bank_mode` 或关闭 Bank 擦除保护。连不上时优先确认 OpenOCD 版本（建议 0.11 以上）。
:::

### 5.3 STM32CubeProgrammer（GUI 最省事）

- 支持 SWD / UART ISP / USB DFU / Bootloader；
- 可读 Option Bytes、解除读保护（RDP）、查看 Flash 内容；
- 命令行版 `STM32_Programmer_CLI` 适合脚本：

```bash
STM32_Programmer_CLI -c port=SWD -w firmware.bin 0x08000000 -v -rst
STM32_Programmer_CLI -c port=SWD -ob nRST_STOP=1     # 改 Option Bytes
```

---

## 六、VSCode 配置（GCC 方案）

### 6.1 需要的扩展

| 扩展 | 作用 |
|------|------|
| C/C++ (`ms-vscode.cpptools`) | 补全、跳转 |
| Cortex-Local / cpptools (OpenOCD GDB Server) | 断点调试 |
| CMake Tools | 构建（如果用 CMake） |

### 6.2 `c_cpp_properties.json` 的关键点

```json
{
  "configurations": [{
    "name": "STM32",
    "includePath": ["Core/Inc", "Drivers/**"],
    "defines": ["STM32F103xB", "USE_HAL_DRIVER"],
    "compilerPath": "arm-none-eabi-gcc",
    "cStandard": "c11",
    "intelliSenseMode": "gcc-arm"
  }]
}
```

::: warning 补全报错但编译正常
这几乎总是 `defines` 里缺了 `-DSTM32F103xB` 之类的型号宏，IntelliSense 与真实编译选项不一致。**把 IntelliSense 配置与编译选项保持同一套宏**，否则补全一直骗你。
:::

### 6.3 `launch.json`（Cortex-Local + OpenOCD）

```json
{
  "name": "ST-Link Debug",
  "type": "cortex-debug",
  "request": "launch",
  "servertype": "openocd",
  "deviceName": "STM32F103C8",
  "configFiles": ["interface/stlink.cfg", "target/stm32f1x.cfg"],
  "executable": "build/firmware.elf",
  "svdFile": "STM32F103C8.svd",
  "runToEntryPoint": "main"
}
```

::: tip SVD 文件是外设调试神器
`svdFile` 让调试器的外设视图直接显示 GPIOA/USART1 等寄存器的**具名位**。ST 官方提供各系列 SVD（在 CubeMX/MDK 目录里能找到）。用它看 `GPIOC->ODR`、`USART1->SR` 比记地址快得多，与本手册的寄存器章节配合非常好用。
:::

---

## 七、验证工具链是否装好（最小闭环测试）

按这个顺序测，任何一步失败都能定位到具体环节：

```
□ 1. arm-none-eabi-gcc --version 有输出
□ 2. 编译一个裸 .c（不链接 HAL）成功：
      arm-none-eabi-gcc -mcpu=cortex-m3 -mthumb -c main.c -o main.o
□ 3. 用链接脚本链接成功，生成 .elf 与 .map
□ 4. arm-none-eabi-objdump -d firmware.elf 能看到汇编
□ 5. arm-none-eabi-size 显示 Flash/RAM 占用在芯片范围内
□ 6. openocd 能读到芯片 ID（init 后打印 "Target ... Cortex-M3"）
□ 7. 烧录一个点灯程序，芯片真的亮
□ 8. 打断点，能停在断点并看到变量
```

::: tip 第 6 步失败时先做的三件事
① 确认 SWD 共地；② 确认芯片有供电（3.3V）；③ 确认 BOOT0=0 且 PA13/PA14 没被程序当普通 GPIO 用（被占用时先 BOOT0=1 进 ISP 全擦，见 [硬件最小系统](/guide/hardware-minimum)）。
:::

---

## 八、常见环境坑与解决

| 现象 | 原因 | 解决 |
|------|------|------|
| 编译报 `undefined reference to Reset_Handler` | 启动文件没参与编译 | 检查 Makefile 的 S_SOURCES 与路径 |
| `L6200E: section .text overlaps` | 代码超出 IROM 设定 | Keil IROM1 大小改成实际芯片容量 |
| 评估版限制报错 | Keil 未激活 | 激活或改用 GCC |
| 中文路径下随机失败 | 工具对非 ASCII 路径支持差 | 全英文、无空格路径 |
| HAL 函数"未定义" | DFP/CMSIS Pack 版本旧 | 升级 Pack；或 GCC 侧确认 HAL 源文件已加入编译 |
| 编译通过但运行 HardFault | 链接脚本与芯片型号不匹配（RAM 大小错） | 用**准确型号**的 .ld；核对 RAM 起止 |
| Flash 占用异常大（>64KB） | 没开 `--gc-sections`，或 printf 拉进整个 libc | 加 `-ffunction-sections -fdata-sections -Wl,--gc-sections`，用 `-specs=nano.specs` |
| RAM 超限 | 大缓冲区 / 任务栈太大 | 看 .map 找最大符号；减小缓冲或换芯片 |
| 改了 .h 但没重新编译 | Makefile 缺依赖生成 | 加 `-MMD -MP` 并 `-include *.d` |
| OpenOCD "Target not found" | 共地/供电/PA13-14 被占用/接线错 | 见第七节第 6 步 |
| Keil 与 GCC 烧同一板子后行为不同 | 两侧优化/选项不同 | 用同一份宏与优化等级做 A/B 对照 |
| Windows 下 make 报错 | 用了 Windows 版 make 而非 GNU make | 用 MSYS2/WSL 里的 GNU make |

---

## 九、给 CI / 团队协作的最小约定

```
□ 工程根目录有 README：写清芯片型号、工具链版本、构建命令、调试接线
□ 编译器版本固定（例：arm-none-eabi-gcc 12.3），写进 README 或工具链文件
□ .ioc / 链接脚本 / Makefile 全部进版本库
□ 构建产物（.elf/.map/.bin）不进版本库，但发布时归档保存
□ 每次发布记录：固件版本 + .map/.elf + 芯片型号 + 工具链版本
□ 至少一种"关掉可选功能"的编译组合能过（防止配置宏腐化）
```

（详细理由见 [代码组织与工程化](/guide/code-organization)。）

---

## 十、CubeMX 之外的另一种做法：手写工程

本手册的寄存器版例程不依赖 CubeMX。手写一个最小 F103 工程需要：

| 组成 | 从哪来 | 必须改什么 |
|------|--------|-----------|
| `startup_stm32f103xb.s` | CMSIS/ST 模板（GCC 版） | 通常不改（它设置栈/堆并调 SystemInit） |
| `SystemInit()` | 模板 | 设 Flash 等待周期、（可选）配时钟 |
| 链接脚本 | CMSIS/ST 模板 | 核对 RAM/Flash 起止与长度 |
| `main.c` | 自己写 | 时钟初始化、外设初始化、主循环 |
| `stm32f1xx_it.c` | 自己写 | 中断服务函数（名字必须与向量表一致） |

::: tip 中断函数名不能自己编
向量表里存的是固定名字（`USART1_IRQHandler`、`TIM2_IRQHandler`）。名字写错 → 编译通过但中断进的是启动文件里的弱默认死循环（`B .`），表现为"中断永远不进"。这是新手非常常见的坑。
:::

---

## 思考题

1. 为什么 `-ffunction-sections -fdata-sections` 必须配合 `-Wl,--gc-sections` 才有意义？
2. `-Og` 和 `-O2` 各适合什么阶段？为什么调试期不建议 `-O0` 长用？
3. CubeMX 重新生成代码时哪些修改会丢失？怎么避免？
4. `.map` 文件什么时候最需要它？
5. 中断"永远不进"，除了 NVIC 没使能，还有什么与工具链相关的原因？
6. SWD 连不上时的前三个检查项是什么？

<details>
<summary>参考答案（点击展开）</summary>

1. 前者把每个函数/变量放进独立 section，链接器才能识别独立单元；`--gc-sections` 才是真正丢弃未被引用 section 的开关。只有前半，链接器仍会把整个目标文件全部纳入。
2. `-Og` 提供合理优化同时保留可调试语义，适合开发调试；`-O2` 优化彻底、单步会乱跳，适合发布。`-O0` 长用的问题是：性能与真实发布版差异太大，可能掩盖 volatile/时序类 bug，发布时突然暴露。
3. 不在 `USER CODE BEGIN/END` 区块内的所有手写修改会被覆盖。规则：手写代码只写在 BEGIN/END 之间。
4. 定位 HardFault（用 PC 反查函数）、分析 Flash/RAM 占用来源、排查段地址与对齐问题、核对启动/向量表位置。
5. 中断服务函数名与向量表名字不一致（拼写/大小写错），导致链接到启动文件里的默认弱实现（通常是死循环）；或启动文件/链接脚本不对，向量表地址错。
6. ① 是否共地；② 芯片是否有供电（VDD 实测 3.3V）；③ PA13/PA14 是否被程序用作普通 GPIO（若是，BOOT0=1 进 ISP 全擦救回）。

</details>
