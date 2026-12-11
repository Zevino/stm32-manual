---
title: 时钟系统与 RCC
outline: deep
---

# 时钟系统与 RCC

## 学习目标

读完本章，你应该能够：

- 画出 F103 的完整时钟树：HSE → PLL → SYSCLK → AHB → APB1/APB2，并说明各总线频率；
- 说出 HSI/HSE/LSI/LSE/CSI 五种时钟源各自的用途、精度与适用场景；
- 手写寄存器代码把系统时钟配置到 72 MHz，并正确设置 Flash 等待周期；
- 用 HAL 的 `HAL_RCC_ClockConfig` 完成同样的配置，并知道它内部做了什么；
- 读 `RCC->CFGR` 验证芯片实际跑在多少 MHz，判断配置是否生效；
- 解释时钟安全系统（CSS）与 MCO 输出。

---

## 一、为什么时钟这么重要

**时钟是 STM32 的心脏。** 每个外设（GPIO、定时器、串口……）都需要时钟节拍才能工作，而且：

- 串口波特率由总线时钟算出来——总线时钟错，波特率就错，出现乱码；
- 定时器溢出频率由总线时钟算出来——总线时钟错，定时就不准；
- CPU 主频由 PLL 倍频得到——配错可能让芯片**超频死机**或**跑在低速**；
- 不同外设挂在不同总线上，总线频率不同，初始化时不能想当然。

> 最经典的初学现象：程序明明写了 72 MHz，LED 却慢吞吞的、串口也乱码。原因多半是——**没配 PLL，芯片一直跑在默认的 8 MHz（HSI）**。

---

## 二、时钟源：STM32 有哪些"钟"

### 2.1 五种时钟源一览

| 时钟源 | 类型 | 典型频率 | 精度 | 用途 |
|--------|------|---------|------|------|
| **HSI**（High-Speed Internal） | 内部 RC 振荡器 | 8 MHz（F103） | 出厂校准后约 ±1%，全温度 ±2~3% | 上电默认时钟源，无需外部晶振 |
| **HSE**（High-Speed External） | 外部晶振/振荡器 | 通常 8 MHz（4~16 MHz） | 极高（取决于晶振） | 配 PLL 得到高主频的首选 |
| **LSI**（Low-Speed Internal） | 内部 RC | 40 kHz（F103 典型 30~60 kHz） | 低（±5%） | IWDG、RTC 备份时钟（无需晶振） |
| **LSE**（Low-Speed External） | 外部 32.768 kHz 晶振 | 32.768 kHz | 极高 | RTC 精确走时、待机唤醒 |
| **CSI**（Current Source Internal） | 内部（F4/F7/H7 新增） | 4 MHz | 中 | F4 的 PLL 备选输入、F7/H7 的自动校准 |

### 2.2 HSI vs HSE 怎么选

- **HSI**：上电即用、不需要晶振、省钱省脚位。缺点是不如晶振准，且 F103 的 HSI 无法倍频到 72 MHz（HSI 不能作为 PLL 输入在 F103 上配出超过它范围的频率——实际上 F103 的 PLL 可以接受 HSI，但会受限于 PLL 倍频范围；**通常 72 MHz 都用 HSE 8 MHz × 9**）。
- **HSE**：精度高，能配出全速 72 MHz。绝大多数带晶振的板子都用它。
- **追求省事/极简**：直接用 HSI 跑 8 MHz 也能点灯，但串口波特率误差可能偏大。

::: tip 判断芯片当前时钟最直接的方法
读 `RCC->CFGR` 的低 4 位（`SWS`，System clock switch status）：
- `0b00` → 系统时钟 = HSI
- `0b01` → 系统时钟 = HSE
- `0b10` → 系统时钟 = PLL
如果配了 72 MHz 却读到 `0b00`，说明 PLL 切换失败或根本没切——芯片还在用 HSI。
:::

---

## 三、F103 完整时钟树

```
                    ┌──────────────┐
   HSE 8MHz ───────▶│  RCC_CR HSEON│──▶ CSS 监测
                    └──────┬───────┘
                           │  PLLSRC 选择输入
                    ┌──────▼───────┐
                    │  PLL (×N)    │  N=9 → 8MHz×9 = 72MHz
                    └──────┬───────┘
                           │  PLLON + 等待 PLLRDY
              ┌────────────┴────────────┐
              │  SYSCLK 系统时钟         │  72 MHz
              └────────────┬────────────┘
                           │  SW 选择 (HSI/HSE/PLL)
              ┌────────────▼────────────┐
              │  AHB 预分频 HPRE         │  SYSCLK/1 = 72 MHz = HCLK
              └──────┬────────────┬──────┘
                     │            │
        ┌────────────▼──┐   ┌─────▼─────────────┐
        │  Cortex-M 核   │   │  Flash 存储器       │
        │  HCLK 72MHz    │   │  FLASH_ACR 等待周期  │
        └────────────────┘   └────────────────────┘
                     │
        ┌────────────▼────────────┐
        │ APB1 预分频 PPRE1  ≤36MHz│   外设1：USART2/3、TIM2-4、SPI2/3、
        └────────────┬────────────┘   I2C1/2、ADC、RTC、IWDG
                     │
        ┌────────────▼────────────┐
        │ APB2 预分频 PPRE2  =72MHz│   外设2：USART1、SPI1、TIM1、
        └────────────┬────────────┘   GPIO、EXTI、ADC1/2、SYSTICK
                     │
        ┌────────────▼────────────┐
        │ APB 定时器时钟          │   定时器时钟 = APB×2（若 APB 预分频>1）
        └─────────────────────────┘
```

### 3.1 关键频率关系（F103）

| 名称 | 含义 | F103 典型值 | 说明 |
|------|------|-----------|------|
| **SYSCLK** | 系统时钟 | 72 MHz | HSE 8M × PLL 9 |
| **HCLK**（AHB） | CPU 和总线时钟 | 72 MHz | SYSCLK 直通（HPRE=1） |
| **PCLK1**（APB1） | APB1 外设总线 | 36 MHz | 最大 36 MHz，须分频 |
| **PCLK2**（APB2） | APB2 外设总线 | 72 MHz | 最大 72 MHz，可不分频 |
| **APB1 定时器时钟** | TIM2~4 | 72 MHz | 因为 APB1 预分频=2（>1），定时器×2 |
| **APB2 定时器时钟** | TIM1 | 72 MHz | APB2 预分频=1，定时器 = PCLK2 |

::: warning 定时器时钟 ≠ 总线时钟（最容易错）
F103 中 APB1 预分频为 2（36 MHz）时，**挂 APB1 的定时器时钟是 36 × 2 = 72 MHz**。
这个"×2"只在 APB 预分频 ≥2 时生效。很多人算定时器频率时漏掉这个 ×2，导致定时慢一半。
详见 [定时器全解](/peripherals/timer)。
:::

### 3.2 F407 / H743 的差异

- **F407（168 MHz）**：HSE 25 MHz（很多 F407 板子用 25M 晶振）→ PLL（分频/倍频/后分频）→ SYSCLK 168 MHz；AHB=168、APB1=42、APB2=84；F4 的 APB 定时器时钟同样有 ×2 规则。
- **H743（480 MHz）**：时钟树更复杂，引入 PLL1/PLL2/PLL3、HSI 变为可自动校准（HSI48）、以及 **AXI（240 MHz）/CPU（480 MHz）/HCLK4** 多个时钟域；H7 的许多外设时钟在 AXI 域而非 APB。配置和功耗管理都更精细，见 [电源管理与低功耗](/core/power)。

> 系列间的完整差异对比见 [内核、时钟与总线差异](/compare/core-bus)。

---

## 四、RCC 关键寄存器精讲（F103）

RCC（Reset and Clock Control）负责复位控制与时钟。涉及时钟配置的核心寄存器有 `CR`、`CFGR`、`CRR`、`CIR`、`APB1ENR`、`APB2ENR`、`AHBENR`。

### 4.1 RCC->CR（Clock control register）

```
位: 16   15     8    7     0
   [PLLON][PLLRDY][HSEBYP]...  [HSEON][HSERDY][HSION][HSIRDY]

HSION    = bit0   HSI 使能，写1开（上电默认已开）
HSIRDY   = bit1   HSI 就绪标志（只读，硬件置位）
HSEON    = bit16  HSE 使能
HSERDY   = bit17  HSE 就绪标志
HSEBYP   = bit18  HSE 旁路（用外部有源振荡器时置1）
PLLON    = bit24  PLL 使能
PLLRDY   = bit25  PLL 就绪标志
```

**关键点**：使能后必须**轮询对应 RDY 位**确认振荡器真正稳定，才可继续。这涉及硬件起振时间，不能省。

### 4.2 RCC->CFGR（Clock configuration register）关键位

```
位: 16   15     14    11   10    8   7     4   3     2   1   0
   [PLLMULL][PLLSRC][ADCPRE][PPRE2][PPRE1][HPRE][SWS][SW]

SW[1:0]   = 时钟切换选择：00=HSI, 01=HSE, 10=PLL
SWS[1:0]  = 时钟切换状态（只读，反映当前实际用的时钟）
HPRE[3:0] = AHB 预分频：0b0000=1分频 → HCLK = SYSCLK/1
PPRE1[2:0]= APB1 预分频：0b100=2分频 → PCLK1 = HCLK/2
PPRE2[2:0]= APB2 预分频：0b000=1分频 → PCLK2 = HCLK
PLLSRC    = PLL 输入源：0=HSI/2, 1=HSE
PLLMULL[3:0] = PLL 倍频：0b0111=9倍 → 8MHz×9=72MHz
ADCPRE[1:0] = ADC 预分频（分频 PCLK2）
```

### 4.3 FLASH->ACR：Flash 等待周期（极容易漏）

CPU 频率升高后，Flash 读取速度跟不上，必须**插入等待周期（wait states）**，否则程序**随机死机、HardFault**。

| 系统主频范围 | F103 等待周期数 |
|-------------|----------------|
| 0 ~ 24 MHz | 0 WS |
| 24 ~ 48 MHz | 1 WS |
| 48 ~ 72 MHz | 2 WS |

`FLASH->ACR` 的 `LATENCY[2:0]` 就是等待周期数。**配 72 MHz 时必须是 2**，很多"超频死机"其实只是忘了设等待周期。

### 4.4 外设时钟使能寄存器

| 寄存器 | 管理的总线 | F103 示例位 |
|--------|-----------|-----------|
| `RCC->AHBENR` | AHB | bit0=DMA1、bit2=SRAM、bit4=FLITF、bit17=FSMC |
| `RCC->APB2ENR` | APB2 | bit2=GPIOA、bit4=GPIOC、bit0=AFIO、bit14=USART1、bit11=SPI1、bit10=ADC1 |
| `RCC->APB1ENR` | APB1 | bit17=USART2、bit14=SPI2、bit21=I2C1、bit0=TIM2、bit4=WWDG、bit28=PWR |

::: warning 时钟使能顺序
**必须先把外设时钟使能，再去配置外设寄存器**。多数外设对未开启时钟的寄存器写入是无效的。GPIO 章节里已强调过：先 `RCC->APB2ENR |= IOPCEN`，再写 `GPIOC->CRH`。
:::

---

## 五、代码实战：配置 72 MHz

### 5.1 寄存器版完整配置

::: code-group

```c [寄存器版 · F103]
#include "stm32f103xb.h"

void SystemClock_Init_72MHz(void)
{
    /* 1. 配置 Flash 等待周期为 2（48~72MHz 区间），并开启预取缓冲 */
    FLASH->ACR |= FLASH_ACR_LATENCY_2 | FLASH_ACR_PRFETCH_EN;

    /* 2. 开启 HSE 并等待就绪 */
    RCC->CR |= RCC_CR_HSEON;                  // 使能外部晶振
    while ((RCC->CR & RCC_CR_HSERDY) == 0) {  // 等 HSE 稳定
        /* 可加超时计数，防止晶振坏时死循环 */
    }

    /* 3. 配置 CFGR：HSE 作为 PLL 输入，×9，AHB 不分频，APB1 分频2，APB2 不分频 */
    RCC->CFGR |= RCC_CFGR_PLLSRC_HSE_PREDIV;  // PLL 输入 = HSE
    RCC->CFGR |= RCC_CFGR_PLLMULL9;           // ×9 → 72MHz
    RCC->CFGR |= RCC_CFGR_HPRE_DIV1;          // HCLK = SYSCLK = 72MHz
    RCC->CFGR |= RCC_CFGR_PPRE1_DIV2;         // PCLK1 = 36MHz (≤36MHz 必须分频)
    RCC->CFGR |= RCC_CFGR_PPRE2_DIV1;         // PCLK2 = 72MHz

    /* 4. 使能 PLL 并等待就绪 */
    RCC->CR |= RCC_CR_PLLON;
    while ((RCC->CR & RCC_CR_PLLRDY) == 0) { }

    /* 5. 切换系统时钟到 PLL */
    RCC->CFGR |= RCC_CFGR_SW_PLL;             // SW = 10
    /* 6. 等待切换完成：SWS 变为 10 */
    while ((RCC->CFGR & RCC_CFGR_SWS_PLL) == 0) { }
}
```

```c [HAL 版 · F103]
void SystemClock_Config(void)
{
    RCC_OscInitTypeDef osc = {0};
    RCC_ClkInitTypeDef  clk = {0};

    /* 配置 HSE 8MHz → PLL ×9 */
    osc.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    osc.HSEState       = RCC_HSE_ON;
    osc.PLL.PLLState   = RCC_PLL_ON;
    osc.PLL.PLLSource  = RCC_PLLSOURCE_HSE;
    osc.PLL.PLLMUL     = RCC_PLL_MUL9;
    HAL_RCC_OscConfig(&osc);

    /* 配置 SYSCLK=72MHz, HCLK=72, PCLK1=36, PCLK2=72 */
    clk.ClockType      = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK
                       | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    clk.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
    clk.AHBCLKDivider  = RCC_SYSCLK_DIV1;
    clk.APB1CLKDivider = RCC_HCLK_DIV2;
    clk.APB2CLKDivider = RCC_HCLK_DIV1;
    HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_2);   // 第二个参数就是 Flash 等待周期！
}
```

:::

### 5.2 逐行对照：HAL 帮你做了什么

| HAL 调用 | 背后的寄存器操作 |
|----------|-----------------|
| `RCC_PLLSOURCE_HSE` | `CFGR.PLLSRC = 1` |
| `RCC_PLL_MUL9` | `CFGR.PLLMULL = 0b0111` |
| `RCC_SYSCLK_DIV1` | `CFGR.HPRE = 0b0000` |
| `RCC_HCLK_DIV2` | `CFGR.PPRE1 = 0b100`（APB1 分频 2） |
| `FLASH_LATENCY_2` | `FLASH->ACR.LATENCY = 2` |
| `HAL_RCC_ClockConfig` | 使能 PLL、等待 RDY、切 SW、等 SWS |

::: warning 第二个参数别漏
HAL 里 `HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_2)` 的第二个参数 `FlashLatency` 就是等待周期。CubeMX 生成的代码默认是 `FLASH_LATENCY_2`，但手写时若漏传 2，在 72 MHz 下会**随机死机**。
:::

---

## 六、时钟安全系统 CSS 与 MCO 输出

### 6.1 CSS（Clock Security System）

如果 HSE 晶振在运行中断掉（虚焊、晶振损坏），CSS 会自动把系统时钟切换到 HSI，并触发 **NMI 中断**（不可屏蔽中断），避免芯片因无时钟而完全死机。

```c
/* 使能 CSS */
RCC->CR |= RCC_CR_CSSON;

void NMI_Handler(void)
{
    /* HSE 出问题了！此时系统已切到 HSI（8MHz） */
    /* 这里应做安全处理：如告警、让外设降速运行 */
}
```

F4/H7 的 CSS 机制类似，H7 还多了对 HSI/CSI 的自动校准与多个时钟安全选项。

### 6.2 MCO：把内部时钟引到引脚

MCO（Microcontroller Clock Output）把某个时钟信号输出到 MCO 引脚，方便用示波器/频率计**实测**芯片到底跑多少。

- **F103**：PA8（MCO）→ 可选 SYSCLK、HCLK、PCLK2、PLL/2、HSI、HSE；
- **F407**：PA8（MCO1）+ PC9（MCO2）；
- **H743**：MCO 引脚选择更多，可输出 PLL 分频。

```c
/* F103：把 SYSCLK 输出到 PA8，接示波器验证频率 */
RCC->APB2ENR |= RCC_APB2ENR_IOPAEN | RCC_APB2ENR_AFIOEN;
/* PA8 配置为复用推挽 50MHz（见 GPIO 章节）*/
RCC->CFGR |= RCC_CFGR_MCO_SYSCLK;   // MCO = SYSCLK（72MHz）
```

> 用 MCO + 示波器是判断"到底跑在 8M 还是 72M"最直观的办法，比读寄存器更可信。

---

## 七、调试与排错

### 7.1 现象 → 原因对照表

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| 程序下载后几乎不运行 / LED 极慢 | 没配 PLL，跑在 HSI 8 MHz | 读 `CFGR.SWS`，若为 0b00 则时钟没切 |
| 串口乱码 | 总线时钟与波特率计算不符 | 确认 USART 挂哪条总线（USART1=APB2, USART2/3=APB1）及该总线实际频率 |
| 随机 HardFault / 运行一段时间死机 | **Flash 等待周期没设够** | 检查 `FLASH->ACR.LATENCY` 是否 ≥ 主频所需 |
| 配置 72MHz 却读 SWS=00 | 晶振没起振（HSE RDY 永远 0） | 示波器量晶振引脚；检查晶振负载电容、虚焊 |
| 定时器频率只有预期一半 | 漏了 APB 预分频≥2 时的定时器×2 | 重新算挂 APB1 的定时器时钟 |
| ADC 采样异常 | ADC 时钟超限（F103 ADC 最大 14MHz） | 检查 `CFGR.ADCPRE` 分频是否让 ADCCLK ≤ 14MHz |
| MCO 没波形 | 未配 AFIO 或 MCO 位没设 | 先开 AFIO 时钟，再配 PA8，再设 MCO |

### 7.2 用调试器直接看寄存器

暂停时检查这几个值（F103，72 MHz 目标）：

```
FLASH->ACR      // bit[2:0] 应为 2（LATENCY_2）
RCC->CR         // HSERDY=1, PLLRDY=1
RCC->CFGR       // SWS[1:0]=10（PLL）
                // PLLMULL=0b0111, PLLSRC=1
```

### 7.3 关于"超频"的提醒

- F103 标称最高 72 MHz，很多人试过 120 MHz 也能跑，但那属于**过压超频**，不保证可靠性，且必须同步调整 Flash 等待周期；
- H743 的 480 MHz 需要正确的 **VOS（电压缩放）** 和 PLL 配置，跳过会不稳；
- 产品设计**不要超频**，严谨按数据手册最大主频和等待周期来。

---

## 思考题

1. F103 挂 APB1 的 TIM3 定时器，总线时钟 36 MHz，定时器实际时钟是多少？为什么？
2. 系统时钟 72 MHz 时 Flash 等待周期应为多少？如果设成 0 会发生什么？
3. 想让 F103 用 HSI（8 MHz）跑，能倍频到 72 MHz 吗？一般怎么做更稳妥？
4. `RCC->CR |= RCC_CR_HSEON` 之后为什么要轮询 `HSERDY`？
5. F407 板子若用 25 MHz 晶振，PLL 应如何配置才能得到 168 MHz？

<details>
<summary>参考答案（点击展开）</summary>

1. 72 MHz。因为 APB1 预分频为 2（36 MHz，>1），所以挂 APB1 的定时器时钟 = PCLK1 × 2 = 72 MHz。这正是最容易漏的 ×2 规则。
2. 应为 2（48~72 MHz 区间）。若设为 0，Flash 读取跟不上 72 MHz，程序会随机死机或 HardFault。
3. F103 的 PLL 输入 HSI/2，倍频上限有限，通常无法稳定倍到 72 MHz。一般还是配 HSE × 9。若必须用 HSI，可跑到 64 MHz 之类，需查数据手册的倍频范围。
4. 晶振起振需要时间（毫秒级），RDY 位是硬件给出的"振荡器已稳定"信号。不等待就切 PLL/系统时钟，可能用到尚未稳定的频率导致出错。
5. 25 MHz 需先 PLLM 分频（如 /5 = 5 MHz），再 ×168（PLLN=168），再 /2（PLLP=2）→ 25/5×168/2 = 420... 实际 F407 168MHz 常用 25MHz：PLLM=25, PLLN=336, PLLP=2 → 25/25×336/2=168。即输入被分到 1MHz 再乘。

</details>
