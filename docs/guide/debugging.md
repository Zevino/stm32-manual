---
title: 下载、调试与烧录
outline: deep
---

# 下载、调试与烧录

## 学习目标

读完本章，你应该能够：

- 区分 SWD 与 JTAG 及各自引脚，正确接线 ST-Link；
- 用 Keil 的断点、Watch、Memory、Peripherals、Logic Analyzer 窗口调试；
- 用 ITM/SWO 实现不占串口的 printf，并知道它为什么常常"没输出"；
- 用 OpenOCD + GDB 做命令行调试与批量脚本；
- 理解三种启动模式与 BOOT 引脚；
- 处理读保护 RDP、调试端口关闭、量产烧录与版本归档。

---

## 一、SWD vs JTAG

| 接口 | 引脚数 | 速度 | 说明 |
|------|--------|------|------|
| **JTAG** | 5+（TCK/TMS/TDI/TDO/nTRST） | 中 | 传统，支持边界扫描测试 |
| **SWD** | 2（SWDIO + SWCLK） | 快 | STM32 首选，引脚少、时序简单 |

**SWD 引脚**：

| 信号 | 方向 | STM32 引脚 | 说明 |
|------|------|-----------|------|
| **SWDIO** | 双向 | PA13 | 串行数据（带内部上拉，建议外部 10k 上拉） |
| **SWCLK** | 输入 | PA14 | 串行时钟（建议外部 10k 下拉，官方 AN 建议） |
| GND | — | GND | **必须共地** |
| NRST | 可选 | NRST | 可选，用于复位控制与"复位下连接" |
| VDD（检测脚） | 输入 | VDD | ST-Link 用来看目标电压电平 |

::: warning SWD 只需要 2 根信号线，但共地与电压检测不能省
调试器靠 SWDIO/SWCLK 通信，但**电平参考是 GND**，且许多调试器会检测目标 VDD 来决定 IO 电平（3.3V/1.8V）。不接 VDD 检测脚时，用命令行参数让它忽略（如 OpenOCD 的 `connect_assert_srst` / CubeProgrammer 的 `--frequency` 与电压设置）。
:::

::: danger PA13/PA14 被程序占用的两种情况
1. **配成普通 GPIO**：SWD 无法通信 → 连不上；
2. **配置了"只保留 SWDIO 但改功能"**：部分板上软件可关掉 SWD。
救回路径：BOOT0=1 上电进系统引导 → 用串口 ISP 或 ST-Link 的"Connect under reset" 全擦（见 [调试技巧](/practice/debug-skills)）。
:::

---

## 二、ST-Link 接线与供电

```
ST-Link V2        最小系统板
  3.3V   ──────── 3.3V（可选：由调试器供电）
  SWDIO  ──────── PA13
  SWCLK  ──────── PA14
  GND    ──────── GND      ★ 必须
  5V     ─── 不用（除非板子是 5V 供电设计）
```

| 供电情况 | 说明 | 风险 |
|---------|------|------|
| 调试器供电（3.3V 接 VDD） | 方便，但电流有限（几十 mA） | 板上有大电流外设会欠压复位 |
| 板自供电 + 调试器只接 3 根信号线 | 推荐 | **必须共地** |
| 两边都供电 | ❌ 两个 3.3V 源并联 | 可能倒灌，损坏稳压器 |

::: tip "连不上"的前五项排查
1. 共地了吗？ 2. 芯片有电吗（量 VDD=3.3V）？ 3. SWDIO/SWCLK 接反了吗？ 4. PA13/PA14 被程序占用？ 5. BOOT0=0 吗？
按这个顺序查，90% 的"连不上"都能定位。
:::

---

## 三、Keil 调试功能

### 3.1 断点类型

| 类型 | 怎么设 | 适用 |
|------|--------|------|
| **代码断点** | 行号左侧点击 | 停在某行之前 |
| **条件断点** | 右键 → Conditional | 只在 `i == 100` 时停（很慢，慎用） |
| **观察点（Watchpoint）** | 右键变量 / 读改写断点 | 变量被**写**时停（找"谁改了我的变量"最有效） |
| **执行断点（数据读）** | Access Breakpoint | 外设寄存器被谁访问 |

::: tip 观察点是排查"神秘改动"的杀手锏
"这个标志明明置 1 了，怎么又变 0？"——给变量加**写观察点**，程序一写它就停，直接抓现行。Cortex-M 硬件观察点数量有限（M3 通常 2 个，M4/M7 更多），优先给最可疑的变量。
:::

### 3.2 Watch / Memory / Call Stack

```c
/* Watch 窗口里可以这样写表达式（Keil 的 C 表达式求值）*/
/* in: */  *(uint32_t*)0x4001080C          /* GPIOA->ODR */
/* in: */  ((GPIO_TypeDef*)0x40010800)->IDR
/* in: */  uwTick
```

| 窗口 | 用途 |
|------|------|
| **Watch** | 看变量/表达式，可手动改值 |
| **Memory** | 看任意地址字节（查数组越界、Flash 内容） |
| **Call Stack + Locals** | 看调用链与局部变量（需要优化等级低且未开 LTO） |
| **Registers** | 看 R0~R15、xPSR、MSP/PSP（HardFault 必用） |

### 3.3 Peripherals 窗口（配合 SVD）

Keil 用芯片的 SVD 描述显示**具名寄存器位**：

```
Peripherals → System Viewer → GPIOC → CRH / ODR / IDR
                              RCC   → CR   / CFGR / APB2ENR
                              USART1→ SR   / BRR  / CR1
```

::: tip 调试顺序建议
遇到外设不工作：**① 先看时钟使能位（RCC_xxxENR）；② 再看外设使能位（CR1 里的 EN）；③ 最后看状态位**。三层里第一层没开，后面全看不了。这比在代码里逐行 printf 快得多。
:::

### 3.4 Logic Analyzer（Keil 的软件示波器）

Keil 的 **Logic Analyzer** 可以用**软件方式采样** GPIO 电平（速度取决于调试器与芯片，一般 kHz~几十 kHz），或配合 SWO 看变量随时间变化。适合验证"中断是否有规律地进来"、"PWM 占空比大概多少"这类粗测，不能替代示波器看真实波形。

### 3.5 ITM/SWO printf

SWO（Serial Wire Output）走 SWD 的额外一根脚（PB3 / TRACESWO，或复用 SWO 引脚），可以把 ITM 通道 0 的数据送到调试器，不占 UART。

```c
int fputc(int ch, FILE *f)
{
    ITM_SendChar((uint8_t)ch);
    return ch;
}
```

Keil 配置：

```
Options → Debug → Settings → Trace
  ✔ Enable
  Core Clock = 72 MHz          ← ★ 必须与真实 HCLK 一致，否则乱码或无输出
  SWO Clock 设最大（如 2 MHz 或按调试器）
  ITM Stimulus Port 0 = ✔ 使能
过一会儿 Debug (View → Serial Windows → Debug (printf) Viewer)
```

::: warning ITM 没输出的三个最常见原因
1. **Core Clock 填错**：填的是 HCLK 但实际跑在 HSI 8 MHz，或反过来 → 波特率错 → 乱码/全无；
2. **没使能 ITM 端口 0**：Trace 设置里 Stimulus Port 0 没勾；
3. **SWO 脚被占用**：F103 的 SWO 在 PB3，若把 PB3 配成普通 GPIO，就没有 SWO。
4. 还有一类：调试器不支持 SWO（部分廉价 ST-Link 克隆／CMSIS-DAP 不引出 SWO 脚）。
:::

::: tip ITM 的多通道用法
ITM 有 32 个通道，可以分配：通道 0 打普通日志、通道 1 打数值（给 Logic Analyzer 画波形）、通道 2 打错误。**通道 0 是串口风格的 printf 出口，其它通道用 `ITM_SendChar` 不行，要直接写 `ITM_PORT8(n)` 之类的宏**（该端口变量在 debug 期有效）。
:::

---

## 四、OpenOCD / GDB 命令行调试

命令行调试适合自动化与远程/无 GUI 环境。

```bash
# 终端 1：启动 OpenOCD 作为 GDB server（监听 3333）
openocd -f interface/stlink.cfg -f target/stm32f1x.cfg -c "adapter speed 2000"

# 终端 2：
arm-none-eabi-gdb firmware.elf
(gdb) target remote localhost:3333
(gdb) monitor reset halt          # 复位并停住（★ 推荐先这样做）
(gdb) load                        # 烧录
(gdb) monitor reset init          # 重新初始化并跑起来之前的状态
(gdb) b main
(gdb) continue
(gdb) info registers              # 看所有寄存器
(gdb) x/16xw 0x40010800           # 看一段内存
(gdb) monitor reg pc              # 用 OpenOCD 读 PC
```

### 4.1 一个实用的"崩溃现场"命令序列

```bash
(gdb) b HardFault_Handler
(gdb) continue
(命中后)
(gdb) info registers
(gdb) bt                          # 调用栈（需要栈未被破坏）
(gdb) x/8xw $sp                   # 出错时的栈帧（R0-R3,R12,LR,PC,xPSR）
(gdb) info symbol 0x080001D8      # PC 值反查函数（或 arm-none-eabi-addr2line）
```

| 命令 | 作用 |
|------|------|
| `monitor reset halt` | 复位并停在复位向量，最可靠的连接方式 |
| `monitor rtt` | 部分 OpenOCD 支持 SEGGER RTT（无需 UART） |
| `monitor flash list_bank` | 看 Flash Bank 信息 |
| `monitor stm32x mass_erase 0` | F1 全擦（救砖） |
| `info symbol <addr>` | 地址 → 符号名（elf 里有符号表时） |

::: tip "能连上但一跑就断"先 `reset halt`
很多"连不上"其实是程序一跑立即进入某个错误状态（如时钟配置错导致 HardFault）。`monitor reset halt` 让芯片停在复位后第一句，能稳定连接，再逐步 `stepi`。
:::

---

## 五、BOOT 引脚与三种启动模式

F103 的两个 BOOT 引脚决定上电后从哪取向量表：

| BOOT0 | BOOT1 | 启动区域 | 用途 |
|-------|-------|---------|------|
| **0** | 任意 | **主 Flash（0x08000000）** | **正常运行你的程序** |
| 1 | 0 | 系统引导（System memory） | **串口/USB ISP 烧录、救砖** |
| 1 | 1 | SRAM（0x20000000） | 调试/特殊场景 |

```c
/* 注意：BOOT 配置后由硬件在复位时采样，软件改不了启动源
   但可以用"启动后再重定位"改变行为（见 Bootloader 章的 VTOR）*/
```

::: danger BOOT0 悬空 = 随机启动源
BOOT0 悬空时电平不确定：一次上电从 Flash 跑，下次从 System memory 跑，表现为"同一个固件有时跑有时不跑"。**硬件上 BOOT0 必须接 10k 下拉**，并保留跳线以便救砖（见 [硬件最小系统](/guide/hardware-minimum)）。
:::

### 5.1 串口 ISP 流程（BOOT0=1 救回）

```
1. BOOT0 跳线接 VDD，复位（或断电再上电）
2. 用 USB-TTL 接 PA9(TX)/PA10(RX)，另一端接 PC
3. 用 STM32CubeProgrammer → UART → 选端口 → Connect
4. 全擦（Erase）→ 重新烧录固件
5. BOOT0 跳线接回 GND，复位 → 正常启动
```

::: tip ISP 烧录失败常见原因
- 没先复位就连接（须先让芯片运行系统引导）；
- 串口波特率过高（用 115200 起步，稳定后再试更高的）；
- TX/RX 接反（都是交叉接法）；
- 芯片已被 RDP 保护（需先在 UART 下解除保护，会全擦）。
:::

---

## 六、读保护 RDP、调试端口与量产

### 6.1 RDP 级别（F103）

| 级别 | 名称 | 效果 | 退出代价 |
|------|------|------|---------|
| **0** | 无保护 | 可任意读/写/调试 | — |
| **1** | 读保护 | 调试器读不出 Flash、不能附加调试 | **改回级别 0 = 整片全擦** |
| **2** | 禁止调试 | 调试口彻底禁用，只能从系统 bootloader 更新（部分型号不可逆） | ⚠ 不可逆 |

::: danger 级别 2 不可逆
F103 的 Level 2 **没有官方恢复手段**，芯片报废。产品量产可考虑 Level 1（可控）+ 产线不要把调试口暴露给外部。
:::

### 6.2 量产烧录

| 方式 | 工具 | 说明 |
|------|------|------|
| **单板烧录** | ST-Link + CubeProgrammer GUI | 研发/小批量 |
| **批量烧录** | J-Link / 专用烧录器 | 支持序列号、烧后校验、条码打印 |
| **工装夹具** | 弹簧针 + 治具 | 量产标准做法，避免插接件损害 |
| **出厂自检固件** | 引导加载自检流程 | 烧录后跑自检、点亮指示、记录序列号 |

量产烧录脚本要点：

```
□ 烧录后必须 Verify
□ 烧录前可选"全擦"，避免旧代码残留
□ 记录：固件版本 + 序列号 + 时间
□ 首次上电做 Option Bytes 检查（RDP 级别、BOOT 配置、nRST_STOP）
□ 校准值（内部温度/ADC 出厂值）从 System memory 读出并写入参数区（可选）
```

---

## 七、调试与排错

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| 连接不上 | SWD 被占 / 供电 / 接线 / 共地 | BOOT0 救回、查接线 |
| 连不上且"Connect under reset"才行 | 程序把时钟配错或关掉 SWD | 用 reset halt 方式连接 |
| 下载报错 | 驱动/Pack 版本/Flash 算法 | 重装驱动、选对 Flash 算法 |
| 连上但下不了 | 读保护 RDP 级别 1/2 | CubeProgrammer 解除（会全擦） |
| 下载成功但程序不跑 | **BOOT0 悬空或为高** | 量 BOOT0 ≈0V |
| printf 不显示（ITM） | Trace 时钟填错 / ITM 端口没使能 / 无 SWO 脚 | 按 3.5 逐项核对 |
| 断点打不上（打上去是空心） | 代码优化后行号丢失 / 断点超过硬件断点数 | 降优化等级、删多余断点 |
| 程序"停在断点外" | 用了未初始化变量（被优化）/ 依赖指令数的延时 | 用 volatile、见 [代码组织](/guide/code-organization) |
| 变量值"看不到"或值不对 | 局部变量被优化进寄存器 | 加 volatile 或 `-Og` 调试，或用 Memory 看真实地址 |
| 单步时光标乱跳 | `-O2` / LTO 合并了行号 | 调试期用 `-Og`，发布再用 `-O2` |
| 编译通过但运行到某行 HardFault | 数组越界 / 空指针 / 外设时钟未开 | 见 [调试技巧](/practice/debug-skills) 的栈帧定位 |
| Keil 与 GCC 行为不同 | 优化/宏/库不同 | 统一宏与优化等级做 A/B |

::: tip 硬件断点数量限制
Cortex-M3 的 FPB 单元只支持 **6 个**硬件断点（M4/M7 更多）+ 有限观察点，且代码在 Flash 运行时只能靠 FPB。断点多时：删掉不必要的，或用 `__BKPT(0)` 内联打断点。
:::

---

## 思考题

1. SWD 比 JTAG 好在哪？为什么日常开发优先用 SWD？
2. BOOT0=1 上电会怎样？为什么它能救砖？
3. RDP 级别 1 与级别 2 的代价分别是什么？
4. ITM printf 没输出时先查哪三样？
5. 为什么"该变量明明置 1 又变 0"用观察点比 printf 有效？
6. 为什么调试期用 `-Og` 而不是 `-O2` 或 `-O0`？

<details>
<summary>参考答案（点击展开）</summary>

1. SWD 只需要两根信号线（SWDIO/SWCLK），引脚占用少、时序简单、速度快（标准 4~8 MHz，部分调试器更高），适合小封装与量产治具；JTAG 5 线以上，通常只有调试/边界扫描需要。日常开发用 SWD 更省引脚和接线。
2. BOOT0=1（BOOT1=0）上电从系统存储区的系统引导启动，它提供串口/USB ISP 协议。这个区域是芯片自带的 ROM，不受你程序的影响，所以即使主 Flash 里的程序把 SWD 引脚锁死，仍可通过 ISP 全擦恢复。
3. 级别 1 保护 Flash 内容不被读/调试，但**改回 0 会触发整片全擦**（可逆但丢数据）；级别 2 彻底禁止调试且**不可逆**，芯片报废。
4. ① Trace 里的 Core Clock 是否等于真实 HCLK；② ITM Stimulus Port 0 是否使能；③ 板上 SWO 引脚是否可用且未被占用；另外调试器本身是否支持 SWO。
5. printf 是"事后观察"，且会改变时序（影响偶发 bug）；观察点是硬件在写入瞬间停下来，能直接抓到改写的指令位置，对偶发、时序敏感的"神秘改动"更有效。
6. `-O2` 优化彻底，单步时光标乱跳、局部变量被放进寄存器，难以观察；`-O0` 不优化，性能与发布版差距大，会掩盖 volatile 与时序类 bug。`-Og` 提供适度优化同时保留可调试语义，是开发期的平衡点。

</details>
