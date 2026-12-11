---
title: F1 / F4 / F7 / H7 总览
outline: deep
---

# F1 / F4 / F7 / H7 总览

## 学习目标

读完本章，你应该能够：

- 一口气说出 STM32 四大高性能系列（F1 / F4 / F7 / H7）的内核、主频、FPU、存储容量与典型型号；
- 理解 F1 → F4 → F7 → H7 的演进路线，以及"哪两代之间寄存器差异最大"；
- 用一句话概括 L / G / W 等其他系列的定位，知道它们与 F 系列的取舍关系；
- 客观评估"F103 还值不值得学""新项目还该不该用 F103"这两个问题，并给出判断依据；
- 在选型阶段就避开"主频够了但外设不够""Flash 够了但 SRAM 不够"这类典型坑。

---

## 一、四大系列大对比

先看总表（价格为参考值，见表下说明）：

| 项目 | F1（如 F103） | F4（如 F407） | F7（如 F746） | H7（如 H743） |
|------|--------------|--------------|--------------|--------------|
| 内核 | Cortex-M3（r2p0） | Cortex-M4（r0p1） | Cortex-M7（r0p1） | Cortex-M7（r1p1） |
| 最高主频 | 72 MHz | 168 MHz | 216 MHz | 480 MHz |
| 算力（Dhrystone） | 90 DMIPS（1.25 DMIPS/MHz） | 210 DMIPS（1.25 DMIPS/MHz） | 462 DMIPS（2.14 DMIPS/MHz） | ≈1027 DMIPS（2.14 DMIPS/MHz） |
| FPU | 无（软浮点，`float` 走库函数） | 单精度硬件 FPU | 单精度硬件 FPU（F76x 为双精度） | 双精度硬件 FPU |
| DSP 指令 | 无（无 MAC/SIMD） | 有（16 位 MAC、饱和、SIMD） | 有 | 有 |
| Cache / 加速器 | 无 | 无 Cache，只有 ART 加速器（Flash 预取） | L1 Cache：I$ 4 KB + D$ 4 KB，另有 ART | I$ 16 KB + D$ 16 KB，另有 ART |
| TCM / 耦合内存 | 无 | 64 KB CCM（CPU 专用，DMA 不可访问） | ITCM 16 KB + DTCM 64 KB | ITCM 64 KB + DTCM 128 KB |
| Flash | 最大 1 MB（C8 为 64 KB） | 最大 1 MB | 最大 1 MB（F76x 为 2 MB） | 2 MB（双 Bank） |
| SRAM | 最大 96 KB（C8 为 20 KB） | 192 KB（112 + 16 + 64 CCM） | 320 KB（含 64 KB DTCM）+ 4 KB 备份 SRAM | ≈1 MB（512 AXI + 288 AHB + 128 DTCM + 64 ITCM + 64 D3） |
| 定时器 | 4 个（TIM1~4，16 位） | 14 个（TIM1~14，含 2 个 32 位） | 15 个（含 1 个低功耗定时器） | 22 个（含 HRTIM 高分辨率定时器） |
| UART / USART | 3 | 6（4 USART + 2 UART） | 8（4 USART + 4 UART） | 8（4 USART + 4 UART，带 16 字节 FIFO） |
| SPI | 3 | 3（+I2S） | 6（其中 3 个带 I2S） | 6（SPI1~3 带 16 字节 FIFO） |
| I2C | 2（**老 I2C v1**） | 3（**I2C v2**） | 4（I2C v2） | 4（I2C v2） |
| ADC | 2 × 12 位（双 ADC 模式） | 3 × 12 位（三重模式） | 3 × 12 位，2.4 MSPS，24 通道 | 3 × 16 位（含硬件过采样） |
| DAC | 无 | 2 × 12 位 | 2 × 12 位 | 2 × 12 位（带采样保持） |
| CAN | 1 × bxCAN（与 USB 共用 PA11/PA12） | 2 × bxCAN | 2 × bxCAN | 2 × **FDCAN**（支持 CAN-FD） |
| USB | 1 × USB FS **Device**（专用 IP） | OTG FS + OTG HS（HS 需外部 ULPI PHY） | OTG FS + OTG HS | OTG FS + OTG HS |
| 以太网 | 无 | 10/100 MAC（F407 有） | 10/100 MAC + IEEE 1588 | 10/100 MAC + IEEE 1588 |
| 外部存储器 | FSMC（仅大容量型号） | FMC（可挂 SDRAM） | FMC + SDRAM + Quad-SPI | FMC + SDRAM + Quad-SPI |
| 低功耗模式 | Sleep / Stop / Standby | Sleep / Stop0~2 / Standby + 调压档 | Sleep / Stop / Standby + Over-drive | 三域 D1/D2/D3 + LPM + VOS0~3 |
| 典型型号 | STM32F103C8T6 | STM32F407VGT6 | STM32F746ZGT6 | STM32H743VIT6 |
| 常见封装 | LQFP48 / 64 / 100 / 144 | LQFP100 / 144 / 176 | LQFP144 / 208 / UFBGA | LQFP100 / 144 / 176 / 240 |
| 系列定位 | 基础型（Foundation） | 高性能（Performance） | 高性能 + DSP | 旗舰高性能（Extreme） |
| 参考单价 | ¥6~11（1~100 片） | ¥25~45 | ¥35~60 | ¥55~80 |
| 发布时间 | 2007 年 | 2011 年 | 2015 年 | 2017 年发布 / 2018 年量产 |

::: tip 关于价格
上表价格为 **2026 年初国内渠道（立创商城 / LCSC）1~100 片区间的折算参考值**，例如 STM32F103C8T6 单价约 US$0.91~1.46、STM32F407VGT6 约 US$3.4 起、STM32H743VIT6 约 US$7.9~10.9。行情波动很大，**只用来做预算量级判断，不要写进报价单**。
:::

### 1.1 常见型号速查

| 型号 | 内核 / 主频 | Flash / SRAM | 封装 | 一句话 |
|------|------------|--------------|------|--------|
| STM32F103C8T6 | M3 / 72 MHz | 64 KB / 20 KB | LQFP48 | Blue Pill 核心，本书主线 |
| STM32F103RET6 | M3 / 72 MHz | 512 KB / 64 KB | LQFP64 | F1 大容量，带 FSMC |
| STM32F407VGT6 | M4F / 168 MHz | 1 MB / 192 KB | LQFP100 | 本书进阶参照，探索者/阿波罗板 |
| STM32F429ZGT6 | M4F / 180 MHz | 1 MB / 256 KB + SDRAM | LQFP144 | 带 LTDC，可驱 RGB 屏 |
| STM32F746ZGT6 | M7 / 216 MHz | 1 MB / 320 KB | LQFP144 | 带 LTDC + DMA2D，性价比 M7 |
| STM32H743VIT6 | M7 / 480 MHz | 2 MB / 1 MB | LQFP100 | 本书进阶参照，算力天花板 |

---

## 二、各系列架构简述

### 2.1 F1：单层总线 + 双 APB 的"平民芯片"

F103 的结构最简单：**一个 AHB 矩阵**连接 CPU、DMA1/DMA2、Flash、SRAM，再通过两条 APB 桥引出外设：

```text
CPU (M3) ──┐
DMA1 ──────┼── AHB 矩阵 ── Flash / SRAM
DMA2 ──────┘      │
          ┌───────┴────────┐
       APB1 (≤36 MHz)   APB2 (≤72 MHz)
       TIM2~4, I2C,      TIM1, SPI1,
       USART2/3, SPI2,   USART1, GPIO
       CAN, USB, RTC     全部 GPIO、ADC
```

- 所有 GPIO 挂在 **APB2**，复用功能由 `AFIO` 外设统一仲裁；
- Flash 直接挂在 AHB 上，72 MHz 时需要 **2 个等待周期**；
- 没有 Cache、没有 FPU、没有 MPU，是最接近"裸寄存器教学"的一代。

### 2.2 F4：多层 AHB + CCM + ART

F4 把总线拆成 **AHB1 / AHB2 / AHB3 三条 AHB** 加 APB1/APB2（CPU 侧还有 I/D/S/PPB 四条内核总线）：

- AHB1：GPIO、DMA1/2、CRC、SYSCFG 相关；
- AHB2：USB OTG FS、DCMI、RNG；
- AHB3：FSMC/FMC；
- 64 KB **CCM** 直连 CPU，**DMA 访问不到**——把 DMA 缓冲区放进 CCM 是 F4 的经典错误；
- 168 MHz 时 Flash 需要 5 个等待周期，靠 **ART 加速器**（指令预取 + 缓存）把有效延迟压回 0；
- 第一次引入 `MODER/AFR` 风格 GPIO、`SYSCFG`（替代 AFIO）、DMA 流（Stream）模型。

### 2.3 F7：把 M7 下放，Cache 登场

F746 = **216 MHz 的 M7 + 单精度 FPU + 4/4 KB L1 Cache + ITCM/DTCM**，外设沿用 F4 的全家桶再加码：

- 总线升级为 **32 位多层 AHB 矩阵 + 多层 AXI**（这是 H7 架构的前身）；
- 新增 LTDC（RGB 屏控制器）、DMA2D（Chrom-ART）、Quad-SPI、SAI、SPDIFRX、SDMMC；
- ADC 升级到 2.4 MSPS / 24 通道，USART 增加 7 位字长与自动波特率增强；
- **寄存器层面与 F4 高度相似**：GPIO、DMA、SPI、定时器几乎照搬，I2C 都是 v2。

### 2.4 H7：三域电源 + AXI 矩阵的旗舰

H743 把芯片切成 **D1 / D2 / D3 三个电源域**，每域可独立开关时钟甚至断电：

| 域 | 内容 | 总线 |
|----|------|------|
| D1（高性能域） | CPU、ITCM/DTCM、AXI SRAM、FMC、Quadi-SPI、LTDC | AXI ≤240 MHz |
| D2（互联域） | DMA1/2、USB、以太网、SDMMC、SAI、FDCAN | AHB ≤240 MHz |
| D3（低功耗域） | BDMA、SRAM4、备份 SRAM、RTC、GPIO（部分） | AHB ≤240 MHz |

- 480 MHz CPU + 16/16 KB Cache + 64/128 KB TCM；
- APB1/APB2 最高 120 MHz（F4 只有 42/84 MHz）；
- DMA 升级为 **流 + DMAMUX**，另加 MDMA（16 通道、挂 AXI）与 BDMA（D3 域 8 通道）；
- 外设全面换代：I2C v2、16 位 ADC、FDCAN、USART FIFO、双 Bank Flash。

---

## 三、演进路线：F1 → F4 → F7 → H7

```mermaid
graph LR
    A["F1 (2007)<br/>M3 · 72MHz<br/>CRL/CRH · AFIO<br/>DMA 通道 · I2C v1"] --> B["F4 (2011)<br/>M4F · 168MHz<br/>MODER/AFR · SYSCFG<br/>DMA 流 · I2C v2 · ART"]
    B --> C["F7 (2015)<br/>M7 · 216MHz<br/>+L1 Cache/TCM<br/>+LTDC/DMA2D/QSPI"]
    C --> D["H7 (2017)<br/>M7 双精度FPU · 480MHz<br/>+AXI 矩阵 · 三电源域<br/>+DMAMUX/MDMA · FDCAN"]
    A -. "寄存器差异最大<br/>≈ 重写 GPIO/RCC/DMA/I2C" .-> B
    B -. "高度相似<br/>主要加功能" .-> C
    C -. "外设基本兼容<br/>系统架构升级" .-> D
```

### 3.1 相似度矩阵：哪两代之间能"抄代码"

| 从 → 到 | GPIO | RCC/时钟 | DMA | I2C | 定时器/SPI/UART | 结论 |
|---------|------|----------|-----|-----|----------------|------|
| F1 → F4 | **完全不同**（CRL/CRH → MODER，AFIO 消失） | **完全不同**（`AHBENR` → `AHB1ENR`，PLL 拆成 `PLLCFGR`） | **完全不同**（通道 → 流） | **完全不同**（v1 → v2） | 基本兼容，个别位差异 | 需系统性迁移 |
| F4 → F7 | 相同 | 相同（多几个 PLL） | 相同 | 相同 | 相同 | 几乎只换宏与启动文件 |
| F7 → H7 | 几乎相同（时钟改 AHB4） | 多域化，寄存器增多 | 加 DMAMUX | 相同 | 大体相同，部分外设换代 | 中等迁移量 |
| F4 → H7 | 几乎相同 | 多域化 | 流 + DMAMUX | 相同 | 大体相同 | 中等迁移量 |

::: warning F1 与 F4 的差异被严重低估
很多教程说"F4 就是快一点的 F1"，这对 HAL 层勉强成立，对寄存器层完全不成立：**GPIO、RCC、DMA、I2C、AFIO/SYSCFG 五大件全部换过一遍**。详见[外设与寄存器差异](/compare/peripherals)与[代码迁移：F103 → F407 → H743](/compare/migration)。
:::

### 3.2 三代之间"不变"的东西

正因为这些不变，迁移才有章法：

- **NVIC / 异常模型**：优先级都是 4 位实现（0~15），`HAL_NVIC_SetPriority()` 写法完全一致；
- **SysTick**：都是 CMSIS 标准的 24 位倒计数器；
- **内存映射**：Flash 仍从 `0x0800_0000` 起，SRAM 仍从 `0x2000_0000` 起（H7 多了 TCM/AXI 区域）；
- **启动流程**：取栈顶 → 复位向量 → `SystemInit()` → `main()`；
- **调试接口**：SWD 两根线（SWDIO/SWCLK），寄存器 `DBGMCU` 思路一致；
- **HAL 函数名**：`HAL_GPIO_Init`、`HAL_UART_Transmit`、`HAL_TIM_PWM_Start` 四代同名，换型号主要改结构体取值。

---

## 四、其他系列一句话定位

| 系列 | 内核 / 主频 | 一句话定位 |
|------|------------|-----------|
| F0 | M0 / 48 MHz | 最便宜的 STM32，F1 的"穷亲戚"，现逐步被 G0 取代（多已 EOL） |
| F2 | M4 / 120 MHz | F4 的前辈，早停产，遇到旧板子认识即可 |
| F3 | M4F / 72 MHz | 模拟增强型（运放/比较器/ADC 强），主打电机与传感，已 EOL |
| **L0** | M0+ / 32 MHz | 超低功耗入门，Stop 模式微安级 |
| **L1** | M3 / 32 MHz | 老一代低功耗大容量，已 EOL |
| **L4** | M4F / 80 MHz | **低功耗主力**：100 µA/MHz 级、带 FPU、外设齐全 |
| L5 | M33 / 110 MHz | 低功耗 + TrustZone，生态一般 |
| **U5** | M33 / 160 MHz | 新一代超低功耗旗舰（ST-ToolBox 线），Stop2 微安级 |
| **G0** | M0+ / 64 MHz | **F1/F0 的现代替代**：便宜、外设新、单一 AHB、性价比之王 |
| **G4** | M4F / 170 MHz | 模拟 + 数字混合型：运放、比较器、ADC 快、CAN-FD，主打电源与电机 |
| H5 | M33 / 250 MHz | 新的"高性能入门"线，带 TrustZone |
| **WB** | M4 / 64 MHz | 蓝牙 5.x 无线 MCU（含 SoC） |
| **WBA** | M33 / 100 MHz | 新一代无线（BLE 5.3/5.4/Zigbee/Thread） |
| M0+/M33（其他） | — | ST 的 Cortex-M0/M33 通用系列（如 STM32C011 为 M0+ 极低价线） |

::: tip 记法
**F = 通用性能，L = 低功耗，G = 新一代通用（替代 F0/F1），U = 超低功耗，W = 无线，H = 高性能。** 数字越大越新，同系列内 0/1 < 2/3 < 4/7。
:::

---

## 五、F103 的两个灵魂问题

### 5.1 为什么 F103 还值得学

| 理由 | 说明 |
|------|------|
| 知识密度最高 | 72 MHz 没有 Cache、没有 FPU、没有 ART，**任何一次总线等待、每一次 Flash 等待周期都看得见**，最适合建立"内核—总线—外设"的完整心智模型 |
| 资料与社区最厚 | 2007 年至今近 20 年积累：中文教程、例程、视频、踩坑记录几乎无限；遇到问题大概率搜得到 |
| 板子最便宜 | Blue Pill / 最小系统板 ¥10~15，烧坏不心疼，适合放开手折腾寄存器 |
| 外设"麻雀虽小" | GPIO、定时器、ADC、I2C、SPI、USART、USB、CAN 一应俱全，**教学上一个都不少**，只是数量与速度受限 |
| 寄存器最"诚实" | F1 的 `CRL` 位域、`I2C->CCR` 计算、`AFIO` 复用，逼你读懂手册而不是调 CubeMX |
| 国产替代成熟 | GD32F103 / APM32F103 引脚寄存器级兼容，学到的东西直接可用于大量工控存量板 |

### 5.2 新项目还该不该用 F103

客观结论：**看场景，不看情怀。**

| 场景 | 建议 | 理由 |
|------|------|------|
| 学生课程 / 竞赛入门 / DIY | ✅ 继续用 F103 | 便宜、资料多、够用 |
| 已量产、只做小改版 | ✅ 继续用 F103 | 改版风险 >> 芯片差价 |
| 成本极敏感的量产小家电（百元内 BOM） | ⚠️ 优先考虑 **G0** | G030 比 F103 更便宜、外设更新、Flash 零等待，且同为单一 AHB 好上手 |
| 需要 RTOS + LCD、USB Host、以太网 | ❌ 别用 F103 | 20 KB SRAM、无 FPU、无 LTDC/FMC，属于结构性不足 |
| 需要 DSP / 音频 / 图像 | ❌ 别用 F103 | 无 FPU、无 DSP 指令，软浮点慢 10~100 倍 |
| 新设计且寿命要求 >10 年 | ⚠️ 评估 F103 供货与库存 | 老工艺线，长期供货存在不确定性；新设计可选 G0/L4 |
| 需要低功耗电池供电 | ❌ 别用 F103 | F103 Stop 约 20~100 µA、Standby 约 1~5 µA，L4/U5 低一个数量级以上 |

::: warning 常见误区
"F103 淘汰了"和"F103 永远够用"都是错的。**F103 不是被淘汰，而是被上下夹击**：向下 G0 更便宜更快，向上 F4/G4 更强还带 FPU。它的真正位置是"学习与存量维护"，新项目默认应从 G0 / F4 / L4 里选。
:::

### 5.3 迁移成本的粗略估算

| 迁移方向 | 需要动的核心代码 | 工作量（同功能工程） |
|----------|----------------|---------------------|
| F103 → G0 | GPIO（新）、RCC（新）、I2C v2、无 AFIO | 中，约重写 30% 初始化 |
| F103 → F407 | GPIO、RCC、DMA、I2C、AFIO→SYSCFG、Flash 擦写 | 中偏大，约重写 40~50% |
| F407 → H743 | RCC 多域、DMA 加 DMAMUX、Cache 一致性、Flash 双 Bank | 中，约重写 20~30%，但**排错更难** |
| F103 → H743 | 上述全部叠加 | 大，建议直接用 CubeMX 重建工程再搬业务代码 |

---

## 六、选型阶段的调试与易错提示

| 现象 / 问题 | 原因 | 对策 |
|-------------|------|------|
| 选了 F103C8，后来发现要接 RGB 屏 | 没查有没有 LTDC/FMC | 选型先查"外设清单"而不是只看主频，见[选型决策指南](/compare/selection) |
| 20 KB SRAM，FreeRTOS + 网络协议栈一加就 HardFault | RAM 估算漏了栈与堆 | 预算 RAM = 任务栈总和 + 协议栈 + 显存 + 20% 余量 |
| 以为 F407 有"4 个 AHB"就能随便挂 DMA | 实际是 AHB1/2/3 + 内核 I/D/S 总线，CCM 不可被 DMA 访问 | DMA 缓冲区放 `0x2000_0000` 起的主 SRAM |
| 报价按 ¥3 的 F103 做，量产却用了 ¥10 的 F407 | 只对比内核不对比价格 | 用本章第一节的参考价先做量级判断 |
| 新项目直接沿用 F103 三年后想升级 | 没预留封装与引脚兼容 | 选型时同封装多留 20% GPIO，且优先选新系列 pin-compatible 替代 |
| 以为 H743 主频 480 MHz 外设也都是 480 MHz | 外设挂在不同总线上 | H7 的 APB1/APB2 只有 120 MHz，见[内核、时钟与总线差异](/compare/core-bus) |

---

## 思考题

1. F103、F407、F746、H743 的主频分别是多少？对应的 DMIPS 是怎么算出来的？
2. 为什么 F407 已经有 168 MHz，还需要 ART 加速器？F103 的 72 MHz 为什么不需要？
3. 判断题：F407 的 64 KB CCM 可以用 DMA 直接搬运数据。对吗？为什么？
4. "F1 → F4 迁移"和"F4 → H7 迁移"，哪个工作量更大？请至少列出三项必须修改的代码。
5. 一个需要 USB Device + 2 路 ADC + LCD 显示的新项目，从 F103 / F407 / G0 / L4 中怎么选？说明理由。

<details>
<summary>参考答案（点击展开）</summary>

1. F103 = 72 MHz × 1.25 = 90 DMIPS；F407 = 168 × 1.25 = 210 DMIPS；F746 = 216 × 2.14 = 462 DMIPS；H743 ≈ 480 × 2.14 ≈ 1027 DMIPS。M3/M4 为 1.25 DMIPS/MHz，M7 带 Cache 为 2.14 DMIPS/MHz。
2. Flash 的读取速度跟不上 168 MHz 的总线，需要 5 个等待周期；ART 通过预取与缓存把"命中时的等待"降到 0。F103 的 72 MHz 只需 2 个等待周期，配合预取位（`PRFTBE`）已基本无感，因此不需要 Cache。
3. 不对。CCM 是 Core Coupled Memory，只连在 CPU 的 D 总线上，**DMA 控制器访问不到**；DMA 缓冲区必须放主 SRAM（`0x2000_0000` 起）。
4. F1 → F4 更大。必须修改：① GPIO（`CRL/CRH` → `MODER/OTYPER/AFR`）；② RCC（`AHBENR` → `AHB1ENR`，PLL 从 `CFGR` 拆到 `PLLCFGR`）；③ DMA（通道 → 流 + `SxFCR` FIFO）；④ I2C（v1 `CCR/TRISE` → v2 `TIMINGR`）；⑤ AFIO → SYSCFG；⑥ Flash 擦写从页擦除改为扇区擦除。
5. USB Device 是 F103 就有的，但要 LCD 与多任务 → 选 **F407**：有 OTG FS、3 个 12 位 ADC、FMC 可挂 SDRAM、192 KB SRAM 足够跑 RTOS + GUI；若只是小屏 + 低功耗可退而选 L4/L475；纯成本优先且屏为 SPI 屏时可选 G0。

</details>
