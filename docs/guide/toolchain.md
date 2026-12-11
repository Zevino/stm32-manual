---
title: 开发环境搭建（Keil / VSCode）
outline: deep
---

# 开发环境搭建（Keil / VSCode）

## 学习目标

读完本章，你应该能够：

- 安装并激活 MDK-Keil；
- 安装 STM32CubeMX 并生成初始化工程；
- 用 VSCode + PlatformIO 或 CMake 方案开发；
- 选择并正确接线烧录工具；
- 避开常见的环境搭建坑。

---

## 一、方案总览

| 方案 | 优点 | 缺点 | 适合 |
|------|------|------|------|
| **Keil MDK** | 嵌入式主流、集成调试 | 收费（有评估版）、界面旧 | 大部分学习者 |
| **CubeMX + Keil** | 初始化快、代码规范 | 依赖生成代码 | 入门推荐 |
| **VSCode + PlatformIO** | 免费、跨平台、智能补全 | 需配置 | 熟悉 VSCode |
| **CMake + arm-gcc** | 可脚本化、CI 友好 | 门槛较高 | 进阶 |

## 二、MDK-Keil 安装

1. 下载 **MDK-ARM**（Keil uVision），安装；
2. 安装对应芯片的 **Device Family Pack**（F1 系列在 Pack Installer 里装 `Keil::STM32F1xx_DFP`）；
3. 注册/激活（评估版有 2KB 代码限制，正式开发需授权）。

## 三、CubeMX 生成工程

CubeMX 是 ST 的图形化配置工具，能初始化时钟、引脚、外设，生成 HAL 工程：

1. 新建项目，选芯片（如 STM32F103C8Tx）；
2. 配置时钟（System Clock → 72MHz）、引脚（如 PC13 LED、PA9/PA10 串口）；
3. Project Manager 选 Toolchain = **MDK-ARM**，生成代码；
4. 在 Keil 打开生成的 `.uvprojx`，编写业务代码。

## 四、VSCode + PlatformIO

```bash
# 安装 PlatformIO 扩展，新建 STM32F103C8 项目
pio project init --board genericSTM32F103C8
```

PlatformIO 用 `platformio.ini` 配置：

```ini
[env:genericSTM32F103C8]
platform = ststm32
board = genericSTM32F103C8
framework = stm32cube
```

## 五、CMake + arm-none-eabi-gcc

```cmake
cmake_minimum_required(VERSION 3.16)
project(stm32_demo C ASM)

set(CMAKE_C_COMPILER arm-none-eabi-gcc)
set(CMAKE_EXECUTABLE_SUFFIX .elf)

add_executable(app main.c stm32f1xx_hal.c ...)
target_link_libraries(app -T stm32f103xb_flash.ld)
```

编译（CMake）：

```bash
mkdir build && cd build
cmake ..
make
```

烧录（OpenOCD + ST-Link）：

```bash
openocd -f interface/stlink.cfg -f target/stm32f1x.cfg \
        -c "program out/stm32_demo.elf verify reset exit"
```

## 六、工程目录结构建议

```
project/
├── Core/            # 用户代码（main.c、gpio.c...）
├── Drivers/         # ST 提供的 HAL/CMSIS 库
├── Inc/  Src/
├── startup/         # 启动文件
├── .ld              # 链接脚本
└── README.md
```

## 七、烧录工具对比

| 工具 | 接口 | 价格 | 说明 |
|------|------|------|------|
| **ST-Link** | SWD | 低 | 官方，推荐 |
| **J-Link** | SWD/JTAG | 中高 | 功能强，ITM/功耗分析 |
| **CMSIS-DAP** | SWD | 低 | 开源，兼容调试 |

接线（ST-Link → STM32）：

```
ST-Link SWDIO → 芯片 SWDIO (PA13)
ST-Link SWCLK → 芯片 SWCLK (PA14)
ST-Link GND   → 芯片 GND
ST-Link 3.3V  → 芯片 VDD（可选）
```

## 八、常见安装坑

- **路径含中文**：Keil 在中文路径可能编译失败，工程放英文路径；
- **驱动**：ST-Link 要装驱动（CubeProgrammer 自带）；
- **License**：评估版代码限制，需激活；
- **Pack 版本**：F1 和 F4 的 Device Pack 不同，别装错。

---

## 思考题

1. CubeMX 生成工程有什么好处？
2. ST-Link 和 J-Link 的主要区别？
3. 为什么要避免中文路径？
4. 用 CMake 编译的优势是什么？

<details>
<summary>参考答案（点击展开）</summary>

1. 可视化配置时钟/引脚/外设，生成规范 HAL 初始化代码，减少手写出错，移植快。
2. J-Link 功能更强（ITM、功耗分析、更快的烧录），ST-Link 便宜、官方支持。
3. Keil 等工具对非 ASCII 路径支持差，可能编译失败或报错。
4. 可脚本化、可进 CI、跨平台，适合工程化和自动化构建。

</details>
