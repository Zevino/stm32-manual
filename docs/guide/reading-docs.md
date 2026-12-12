---
title: 如何阅读 ST 官方文档
outline: deep
---

# 如何阅读 ST 官方文档

## 学习目标

读完本章，你应该能够：

- 认识 ST 的几类文档（DS / RM / AN / ES / MB）各自负责什么；
- 在参考手册里快速定位一个外设的某个寄存器；
- 在数据手册里查引脚复用（AF）表、电气极限值、时序表；
- 用参考手册里的"伪代码流程"直接翻译成 C 代码；
- 建立一套可持续自学的资料获取路径。

> 本手册只是"地图"。真正让你不再依赖别人的能力，是**会查文档**。

---

## 一、ST 文档类型总览

| 简称 | 全称 | 内容 | 你最常查什么 |
|------|------|------|-------------|
| **DS** | Data Sheet | 芯片"规格说明书"：引脚、电气极限、外设清单、封装尺寸、时序 | 引脚复用表、最大电流、ADC 精度、Flash 大小 |
| **RM** | Reference Manual | 每个外设的**完整功能与寄存器**说明（上千页） | 寄存器位定义、工作时序、伪代码流程 |
| **AN** | Application Note | 专题应用笔记（如 AN2592 系统 bootloader、AN4271 掉电保存） | 特定功能的官方实现方法 |
| **ES** | Errata Sheet | 已知芯片缺陷列表 | **踩坑时必看**，判断是不是芯片问题 |
| **MB** | Mother Board / 开发板文档 | 板子原理图与跳线说明 | 开发板接线 |
| **Getting Started** | 入门指南 | 各系列快速上手 | 初次接触某系列 |

::: tip 关键认知
- **DS 回答"这颗芯片能做什么、极限是多少"**；
- **RM 回答"这个外设具体怎么用、寄存器怎么写"**；
- 两者必须配合看。写 GPIO 输出 50MHz，DS 告诉你驱动电流极限，RM 告诉你 MODE 位怎么写。
:::

### F103 对应的文档编号

| 文档 | 编号 | 说明 |
|------|------|------|
| RM | **RM0008** | STM32F101xx/F102xx/**F103xx** 参考手册（约 800 页） |
| DS | STM32F103xx DS | 数据手册（约 50 页，信息密度极高） |
| ES | STM32F103xx Errata | 勘误表 |

F4 系列是 **RM0090**，H7 系列是 **RM0439**（H743）。同一家族常共用一本 RM。

---

## 二、在参考手册（RM）里定位信息

### 2.1 RM 的组织方式

RM 通常按这个层级组织：

```
Part A  系统架构（内核、内存、RCC、电源、DMA、中断）
Part B  存储器（Flash、备份域、CRC）
Part C  通信（I2C、SPI、USART、CAN、USB）
Part D  模拟（ADC、DAC）
Part E  定时器（TIM1~TIM14、RTC）
Part F  系统外设（看门狗、PWR、EXTI、AFIO、FSMC）
附录    寄存器映射（Memory mapped registers）★
```

### 2.2 找寄存器最快的三条路

**路线一：附录的"Memory Mapped Registers"**（最快）

RM 最后几十页把所有外设寄存器按地址排成一表。例如 F103：

```
0x4001 0800  GPIOA_BASE  →  GPIOA (CRL/CRH/IDR/ODR/BSRR/BRR/LCKR)
0x4001 3800  USART1_BASE →  USART1 (SR/DR/BRR/CR1/CR2/CR3/GTPR)
```

知道地址 → 直接查外设寄存器清单。

**路线二：从外设章节找**

想理解 SPI，翻到 "SPI — Serial peripheral interface" 一章，里面顺序是：功能描述 → 结构框图 → 控制寄存器 → 编程指南 → 限制条件。

**路线三：从 HAL 源码反查**

打开 HAL 库函数看它写了什么位，再回 RM 查含义：

```c
/* HAL_TIM_PWM_Start() 内部大致是：*/
TIMx->CCER |= TIM_CCER_CC1E;   /* 使能输出 → 去 RM 查 CCER.CC1E */
TIMx->BDTR |= TIM_BDTR_MOE;    /* 主输出使能 → 去 RM 查 MOE 适用哪些定时器 */
```

::: tip 高效查法
RM 的 PDF 里直接搜寄存器名（如 `TIM_CCMR1_OC1M`）比翻目录快得多。搜不到时换写法（`OC1M`）。
:::

### 2.3 RM 里的"编程指南伪代码"是最值钱的

RM 每个外设都有 **Programmer's guide / Programming sequence**，通常写成有序步骤，例如 F103 I2C 主机发送：

```
1. 使能外设时钟，配置 GPIO 为复用开漏
2. 设 CCR/TRISE 时序参数
3. 置 PE=1，产生 START（置 START 位）
4. 等待 SR1.SB=1
5. 写 DR 发送地址
6. 等待 ADDR=1，读 SR1 再读 SR2 清除 ADDR
7. 写 DR 发送数据，等待 BTF/TXE
8. 置 STOP=1
```

**这些步骤可以直接翻译为 C 代码**，这也是本手册寄存器版例程的来源。遇到例程跑不通时，回到 RM 的步骤逐条核对。

---

## 三、在数据手册（DS）里查什么

### 3.1 引脚复用（AF）表 —— F4/H7 必查

F4/H7 每个引脚有 16 种复用（AF0~AF15），DS 里的 "Alternate functions for ... " 表长这样：

```
引脚    AF0        AF1      AF2      AF3      AF4      AF5      AF6      AF7      AF8 ...
PB6    USART1    TIM1_CH1  I2C1_SCL  --      --       SPI1   --       UART4
PB7    USART2    TIM1_CH2  I2C1_SDA  --      CEC      --       USART3
```

查法：想给 PB6 用 I2C1_SCL → 查表得 **AF4**（F4）→ `GPIOB->AFR[0]` 的 bit[27:24] 写 4。

::: warning 不同芯片 AF 编号可能不同
同一功能在 F1/F4/H7 的 AF 编号不一定一样，换芯片必须重查该芯片 DS 的 AF 表。F1 则用 AFIO 重映射，机制完全不同（见 [外设差异](/compare/peripherals)）。
:::

### 3.2 电气极限值（Absolute Maximum Ratings）

| 项目 | 典型极限（F103） | 说明 |
|------|-----------------|------|
| VDD | -0.3 ~ 4.0 V | 超 4V 可能永久损坏 |
| 引脚输入电压 | -0.3 ~ VDD+0.3 V（FT 引脚到 +5.5V） | **FT 标注**才允许 5V |
| 单引脚注入/拉电流 | ±25 mA | 绝对最大 |
| 全芯片总电流 | ≈150 mA | 所有 GPIO 之和 |
| 存储温度 | -40 ~ +150 °C | 焊接/存储 |

::: tip FT = 5V Tolerant
DS 引脚表里的 **FT** 标记表示该引脚可容忍 5V 输入。没标 FT 的引脚接 5V 可能损坏。看原理图时先找 FT 列。
:::

### 3.3 时序与精度表

DS 里给的是"保证值"，写驱动要按它算：

- ADC：DNL/INL、微分线性、总未调整误差（LSB）、输入阻抗要求；
- I2C：SCL 频率上限、上升时间要求、SDA/SCL 建立保持时间；
- SPI：SCK 最大频率、数据建立/保持时间；
- 晶振：HSE 频率范围、LSE 起振时间与负载电容。

例：F103 DS 规定 I2C 快速模式 400kHz 时 SCL 上升时间最大 300ns。由 `t_rise = 0.8473 × R_p × C_b` 反推上拉电阻（见 [I2C](/peripherals/i2c)）。

---

## 四、勘误表（Errata Sheet）：踩坑必看

ST 的芯片都有已知缺陷，写在 ES 里。典型类别：

| 类别 | 含义 |
|------|------|
| **Silicon limitation** | 硬件限制，只能规避 |
| **Silicon anomaly** | 芯片 bug，需要 workaround |
| **Deliverable issue** | 手册/文档错误 |

F103 著名的几条（举例，具体编号请查你芯片的 ES）：

- USART 在特定配置下可能产生额外边沿；
- ADC 校准与通道切换的组合存在精度问题；
- 某些 DMA + 外设组合需要特定顺序；
- I2C 在总线异常后需要特定恢复流程。

::: tip 使用习惯
排查硬件级怪现象（硬件 I2C 卡死、ADC 特定通道偏差）时，**搜 "型号 + errata"**，可能官方已经给出 workaround，省下几小时。
:::

---

## 五、应用笔记（AN）值得看的几篇

| AN 编号 | 主题 | 与本手册对应 |
|---------|------|-------------|
| AN2592 | STM32 系统 bootloader 与 USART ISP | [Bootloader](/practice/bootloader) |
| AN4271 | 数据掉电保存与 Flash 保护 | [Bootloader](/practice/bootloader) |
| AN4236 | 硬件复位与 NRST 设计 | [硬件设计](/guide/hardware-minimum) |
| AN4956 | 低功耗设计注意事项 | [低功耗](/practice/low-power) |
| AN3059 | 外部晶振设计建议 | [硬件设计](/guide/hardware-minimum) |
| AN4187 | ADC 精度与误差分析 | [ADC](/peripherals/adc) |

> AN 编号可能随版本变化，用站内搜索 "STM32 + 主题名 + application note" 更容易找到最新版。

---

## 六、文档之间的信息冲突怎么办

常见现象：RM 说某个位"保留（reserved）"，但 HAL 库里写了它；DS 和 RM 数值不同。

处理原则（优先级从高到低）：

1. **该芯片的 DS 最新修订版** —— 电气/极限值以它为准；
2. **该芯片系列的 RM 对应版本** —— 寄存器行为以它为准；
3. **Errata Sheet** —— 判断是不是已知缺陷；
4. HAL/官方例程 —— 反映 ST 推荐做法，但可能包含兼容性妥协；
5. 网络博客 —— 仅作参考，必须自己验证。

::: warning 版本很重要
下载文档要看**修订日期和版本号**。老版本 RM 描述的可能正是被勘误的旧硅版本。同一颗芯片不同硅版本（rev X/Y/Z）行为可能不同，DS 会标注适用版本。
:::

---

## 七、建立可持续的资料路径

```
1. 选定芯片型号
   └─ 下载该型号的 DS + RM + Errata（官网或 ST 网站，PDF）

2. 建立本地索引习惯
   └─ 用支持全文搜索的 PDF 阅读器，直接搜寄存器名

3. 遇到怪现象
   └─ 先查 Errata → 再查 AN → 最后才怀疑自己代码

4. 需要例程
   └─ 官方例程包（x-CUBE-xxx / AN 附带代码）> HAL 库示例 > 网络文章

5. 记录自己的"验证结论"
   └─ 写进本手册式的笔记，避免重复踩坑
```

::: tip 自学能力的评价标准
能把 RM 里一段"Programming sequence"独立翻译成可运行代码，并且遇到不匹配时能自己回到文档定位差异 —— 这一步跨过去，就不再需要依赖任何一本教程。
:::

---

## 思考题

1. DS 和 RM 分别回答什么问题？举例说明写 I2C 时两者都要看什么。
2. RM 附录里"Memory Mapped Registers"有什么用处？
3. 引脚表里的 FT 标记是什么意思？为什么重要？
4. 遇到硬件 I2C 反复卡死，除了改代码，还应该查什么文档？
5. RM 说某位 reserved，但 HAL 写它不为 0，你该怎么判断？

<details>
<summary>参考答案（点击展开）</summary>

1. DS 回答芯片规格与极限（引脚复用表、电气极限、ADC 精度、总线频率上限），RM 回答外设工作机制与寄存器定义。写 I2C：DS 看 SCL 频率上限与上升时间（算上拉电阻），RM 看 CCR/TRISE 计算和 SR1 标志清除顺序。
2. 它把所有外设寄存器按地址排成一表，知道基地址就能直接查到该外设的全部寄存器与偏移，比翻章节快。
3. FT = 5V Tolerant，表示该引脚可容忍 5V 输入。没标的引脚接 5V 可能永久损坏，设计输入时必须核对。
4. 查该型号的 Errata Sheet（已知缺陷与 workaround），再查 I2C 相关 Application Note。
5. 优先以该芯片 RM 为准；若 HAL 确实在写，说明它做了兼容性/初始化必需的设置，可通过实验验证行为；同时查 Errata 是否与该位相关。

</details>
