---
title: I2C 总线
outline: deep
---

# I2C 总线

## 学习目标

读完本章，你应该能够：

- 画出 I2C 的「开漏 + 上拉」等效电路，解释线与特性，并算出上拉电阻的取值范围；
- 读懂起始/停止/数据/应答时序，说明 7 位地址帧结构以及 100 kHz / 400 kHz / 1 MHz 三种模式的电气差别；
- 逐位解读 F103 老版 I2C 的 `CR1/CR2/CCR/TRISE/SR1/SR2/DR`，说清 `SB/ADDR/AF/BERR/ARLO/STOPF` 的置位条件与**清除顺序**；
- 用寄存器版与 HAL 版分别完成主机发送、接收和 `Mem_Read`，正确处理 NACK，并能用 GPIO 开漏模拟时序驱动 AT24C02（页写边界、随机读）；
- 用示波器和 `i2c-detect` 定位总线死锁、`ADDR` 不置位、读到全 `0xFF` 三类典型故障。

---

## 一、硬件原理

### 1.1 两根线的物理结构

I2C 只有两根信号线：**SCL**（时钟）和 **SDA**（数据），外加地，所有设备**并联**在这两根线上。

关键：**每个设备的 SDA/SCL 引脚都是开漏（Open-Drain）输出**，自己只能把线拉到低，不能主动推高，高电平完全靠外部上拉电阻产生。以主机 + 3 个从机为例：

```text
        3.3 V                          3.3 V
         │                              │
        [Rp] 4.7kΩ                    [Rp] 4.7kΩ
         │                              │
  SDA ───┼──┬──┬──┬──           SCL ───┼──┬──┬──┬──
       ┌─┴─┐┌┴┐┌┴┐┌┴─┐        ┌─┴─┐┌┴┐┌┴┐┌┴─┐
       │N ││N ││N ││N │        │N ││N ││N ││N │   N = NMOS
       └─┬─┘└┬┘└┬┘└─┬─┘        └─┬─┘└┬┘└┬┘└─┬─┘
        GND GND GND GND         GND GND GND GND
      主机 从机1 2   3         主机 从机1 2   3

  任一 NMOS 导通 → 整根线 = 0 V（线与：一低即低）；全部关断 → 上拉拉到 3.3 V
```

**线与（Wired-AND）** 的价值：① **仲裁**——主机边发边读，发现自己发 1 却读到 0，说明有优先级更高的主机，立即退出且数据不被破坏；② **时钟拉伸**——从机来不及时把 SCL 拉低，主机必须等；③ **多主机冲突不烧器件**——没有推挽对撞，最坏只是低电平。

::: warning 为什么不能用推挽输出
推挽输出 1 时引脚内部 PMOS 导通接到 3.3 V；此时若另一台设备把它拉到 0 V，就是**电源对地直通**，电流只受引脚驱动能力限制（几十 mA），轻则信号变成中间电平，重则损坏器件。所以 I2C 引脚必须配成 **开漏 + 外部上拉**，片内上拉（30~50 kΩ）太弱，只能做辅助。
:::

### 1.2 上拉电阻为什么常选 4.7 kΩ

上拉电阻 Rp 的取值是两个约束的折中：**Rp 不能太大**（上升太慢，`tr ≈ 0.8473 × Rp × C`，C 为总线总电容），也**不能太小**（`3.3 V / Rp` 超过器件 `I_OL` 典型 3 mA）。

**代入真实数值**（C 含走线 + 引脚，典型 100~400 pF，规范上限 400 pF）：

| Rp | C = 100 pF | C = 200 pF | C = 400 pF | 灌电流 @3.3V | 结论 |
|----|-----------|-----------|-----------|-------------|------|
| 1 kΩ | 85 ns | 170 ns | 340 ns | 3.3 mA（顶到 I_OL 上限） | 400 kHz 可用，但器件接近极限 |
| 2.2 kΩ | 187 ns | 373 ns | 746 ns | 1.5 mA | 100 kHz 舒适，400 kHz 需 C 较小 |
| **4.7 kΩ** | **400 ns** | **799 ns** | **1.6 µs** | 0.7 mA | **100 kHz 标准值；400 kHz 要求 C ≲ 150 pF** |
| 10 kΩ | 847 ns | 1.7 µs | 3.4 µs | 0.33 mA | 100 kHz 都勉强，不推荐 |
| 47 kΩ | 4 µs | 8 µs | 16 µs | 0.07 mA | ❌ 几乎必失败 |

**规范要求**：100 kHz `tr ≤ 1000 ns`、400 kHz `tr ≤ 300 ns`、FM+ 1 MHz `tr ≤ 120 ns`。100 kHz + 常见 200 pF → 4.7 kΩ 给出约 800 ns ✓；400 kHz 在 200 pF 时需 Rp ≤ 1.8 kΩ，所以**长总线/多设备跑 400 kHz 常改 1 kΩ 或 2.2 kΩ**；1 MHz 更要 Rp ≤ 1 kΩ 甚至**主动上拉**（拉高瞬间低阻推、稳态切回高阻）。工程口诀：**短总线设备少 → 4.7 kΩ 万金油；400 kHz 或设备多 → 2.2 kΩ；超 30 cm 或挂 8 个以上从机 → 1 kΩ + 短走线 + 实测上升时间。先量 `tr`，再定 Rp。**

### 1.3 起始 / 停止 / 数据 / 应答时序

```text
START：SCL=1 期间 SDA 高→低          STOP：SCL=1 期间 SDA 低→高
        ┌──────────────────── SCL              ┌──── SCL
  SDA ──┘                             SDA ─────┘

数据位：SCL 低电平时 SDA 才允许变化，SCL 高电平期间 SDA 必须稳定（此时被采样）
   SDA  ──X══════════════X══════════════X──
   SCL  ____/‾‾‾‾‾‾‾‾‾‾‾\____/‾‾‾‾‾‾‾‾‾‾‾\____
             ↑ 这一段 SDA 必须稳定

应答 ACK：第 9 个时钟，发送方释放 SDA（开漏 = 靠上拉变高），
          接收方在第 9 个时钟前把 SDA 拉低 = ACK；不拉低 = NACK
   SCL  ____/‾‾‾‾‾‾‾‾‾‾‾\____
   SDA  ──X══ 8 bit 数据 ══X══ X（高） ← NACK
                           └── 由接收方拉低 = ACK
```

![I2C 一帧：START、7 位地址 + R/W、ACK、8 位数据、ACK、STOP](/diagrams/i2c-frame.svg)

*上图：以 OLED（地址 0x3C）写一帧为例。START/STOP 只发生在 SCL 高电平期间的 SDA 变化；第 9 个时钟由接收方拉低 SDA 表示 ACK。*

**写事务**：`START | 7bit地址+W | ACK | 数据 | ACK | … | 数据 | ACK | STOP`；
**读事务必须用「重复起始（Repeated START, Sr）」**，否则 STOP 之后另一台设备可能抢走总线：

```text
随机读（AT24C02）：START | 0x50+W | ACK | 字地址 | ACK | Sr | 0x50+R | ACK | 数据 | NACK | STOP
```

### 1.4 7 位地址与读写位

一个地址帧 = **7 位从机地址 + 1 位 R/W**，共 8 位，MSB 先发：`[A6 A5 A4 A3 A2 A1 A0 | R/W]`（1=读，0=写）。

- **7 位地址范围 `0x08`~`0x77`**：`0x00`~`0x07` 是保留（通用呼叫、START byte 等），`0x78`~`0x7F` 是 10 位地址前缀（帧1 = `11110xx + R/W`，帧2 = 地址低 8 位；传感器几乎都用 7 位）；
- 例：AT24C02 的 `A2A1A0` 接地 → 地址 `0x50`；写操作第一个字节 = `(0x50 << 1) | 0 = 0xA0`，读 = `0xA1`；
- STM32 的 `OAR1.ADD` 存的就是 7 位地址（**左移一位，bit0 保留**），硬件自己拼 R/W 位。

### 1.5 三种速率模式

| 模式 | 速率 | 上升时间 tr | 总线电容 | 上拉典型值 | 说明 |
|------|------|------------|---------|-----------|------|
| Standard | 100 kHz | ≤ 1000 ns | ≤ 400 pF | 4.7 kΩ | 传感器、EEPROM 默认 |
| Fast | 400 kHz | ≤ 300 ns | ≤ 400 pF | 2.2 kΩ（或 4.7 kΩ 短线） | 最常用 |
| Fast-mode Plus (FM+) | 1 MHz | ≤ 120 ns | ≤ 550 pF | ≤ 1 kΩ 或主动上拉 | 需 I2C v2 外设 + FM+ 电气设计；Hs 模式（3.4 MHz，专用电流源上拉）STM32 不支持 |

### 1.6 F103 上的硬件 I2C

| I2C | 默认引脚 | 重映射引脚（`AFIO_MAPR.I2C1_REMAP`） | 时钟 |
|-----|---------|-------------------------------------|------|
| I2C1 | **PB6 = SCL, PB7 = SDA** | PB8 = SCL, PB9 = SDA | APB1 = 36 MHz |
| I2C2 | **PB10 = SCL, PB11 = SDA** | 无 | APB1 = 36 MHz |

F1 的复用重映射靠 `AFIO` 外设（`RCC->APB2ENR |= AFIOEN` → `GPIOB->MAPR |= AFIO_MAPR_I2C1_REMAP`）；时钟必须先开（`RCC->APB1ENR |= RCC_APB1ENR_I2C1EN`）**且在配置 GPIO 之前**，这条约定同 [GPIO 详解](/peripherals/gpio)。Blue Pill 把 PB6/PB7 引出，正好是 I2C1，也是板载 I2C 排针的常见位置。

---

## 二、寄存器精讲（F103 老版 I2C）

F103 的 I2C 是 ST **第一代** IP（下称「老 I2C」）：用 `CCR`/`TRISE` 两个寄存器硬算时序，状态标志集中在 `SR1/SR2`，**清除顺序有严格讲究**——这正是它难用、也是面试必考的原因。

### 2.1 寄存器总览（基地址 `0x4000_5400` = I2C1）

| 偏移 | 名称 | 全称 | 作用 |
|------|------|------|------|
| 0x00 | `CR1` | Control register 1 | PE、START、STOP、ACK、SWRST |
| 0x04 | `CR2` | Control register 2 | `FREQ`（PCLK1 MHz）、中断/DMA 使能 |
| 0x08 | `OAR1` | Own address register 1 | 从机 7/10 位地址 |
| 0x10 | `DR` | Data register | 收发数据（只用低 8 位） |
| 0x14 | `SR1` | Status register 1 | **事件/错误标志**（读-清序有讲究） |
| 0x18 | `SR2` | Status register 2 | BUSY/MSL/TRA + PEC |
| 0x1C | `CCR` | Clock control register | 波特率分频 + 标准/快速模式 |
| 0x20 | `TRISE` | TRISE register | 最大上升时间 |
| 0x24 | `FLTR` | Filter register | 数字滤波器（仅高速模式） |

### 2.2 CR1：控制寄存器

| 位 | 名称 | 复位 | 含义 |
|----|------|------|------|
| 0 | `PE` | 0 | 外设使能。**清零会立即结束当前传输并释放总线**（恢复用它） |
| 8 | `START` | 0 | 置 1 → 发 START（或重复 START）。由硬件清零 |
| 9 | `STOP` | 0 | 置 1 → 发 STOP。仅在**从机模式**或**主机未在传输中**才有效；主机要先等传输完成 |
| 10 | `ACK` | 0 | 1=接收时应答（发 ACK），0=不答（发 NACK）。**读多字节时最后一个字节前要清 0** |
| 11 | `POS` | 0 | 2 字节接收的位置控制，配合 `ACK` 用（N=2 的特殊时序） |
| 15 | `SWRST` | 0 | 置 1 软复位 I2C 外设（总线死锁恢复的软件手段之一） |

### 2.3 CR2：时钟与中断

`CR2` 最重要的是低 6 位 `FREQ[5:0]`：**写 PCLK1 的 MHz 值（F103 = 36）**，硬件用它计算 `TRISE`，写错则时序全错。其余是中断/DMA 开关：`ITERREN`(8) 开错误中断（`BERR/ARLO/AF/OVR`）、`ITEVTEN`(9) 开事件中断（`SB/ADDR/BTF/STOPF`）、`ITBUFEN`(10) 开 `TXE/RXNE` 中断、`DMAEN`(11) + `LAST`(12) 配合 DMA 接收。

### 2.4 CCR / TRISE：波特率怎么算出来的

**标准模式（≤100 kHz，`CCR.F/S = 0`）** 占空比固定 1:1；**快速模式（`CCR.F/S = 1`）** 可选 2:1（`DUTY=0`）或 16:9（`DUTY=1`，低电平更长、利于上拉充电）：

```
CCR  = PCLK1 / (2 × F_i2c)              标准模式 & 快速模式 DUTY=0
CCR  = PCLK1 / (25 × F_i2c)             快速模式 DUTY=1
TRISE = tr / t_PCLK1 + 1                tr：标准 1000 ns，快速 300 ns

PCLK1 = 36 MHz（t_PCLK1 = 27.8 ns）：
  100 kHz → CCR = 180（T_low = T_high = 5 µs）      TRISE = 37
  400 kHz → CCR = 45  （DUTY=0）或 3（DUTY=1）      TRISE = 11
```

::: warning 三个必写的初始化值（F103 100 kHz）
```c
I2C1->CR2  = 36;            // FREQ = PCLK1 = 36 MHz
I2C1->CCR  = 180;           // 100 kHz
I2C1->TRISE = 37;           // 1000 ns 上升时间
```
`FREQ` 忘写（复位值 0）→ 硬件按 0 MHz 算 `TRISE`；`CCR` 忘写（复位值 0）→ SCL 根本不出时钟。**症状：`SB` 永远不置位。**
:::

### 2.5 SR1：状态标志与清除顺序（重点）

| 位 | 名称 | 置位条件 | 清除顺序（必须照做） |
|----|------|---------|---------------------|
| 0 | `SB` | 主机发出 START 后 | **读 `SR1` → 写 `DR`**（写地址字节时自动清） |
| 1 | `ADDR` | 地址匹配（主机模式=发完地址收到 ACK） | **读 `SR1` → 读 `SR2`**（只读 SR1 不够！） |
| 2 | `BTF` | 字节转移完成（`DR` 空/满） | 读 `SR1` → 读/写 `DR` |
| 3 | `ADD10` | 10 位地址第二个地址字节发送完 | 读 `SR1` → 写 `DR` |
| 4 | `STOPF` | 从机收到 STOP | **读 `SR1` → 写 `CR1`（任意写）** |
| 6 | `RXNE` | `DR` 收到新字节未读 | 读 `DR` |
| 7 | `TXE` | `DR` 空、可写下一字节 | 写 `DR` |
| 8 | `BERR` | 总线错误（START/STOP 时 SCL 为低） | **软件写 0**（`SR1 &= ~BERR`），或 `PE=0` |
| 9 | `ARLO` | 仲裁丢失（多主机竞争） | **软件写 0** |
| 10 | `AF` | **NACK：地址或数据被从机拒绝** | **软件写 0** |
| 11 | `OVR` | 收溢出（`RXNE=1` 时又收到新字节） | **软件写 0** |
| 15 | `TIMEOUT` | SMBus 超时 | 软件写 0 |

::: danger ADDR 的经典坑
```c
// ❌ 错误：只等 SR1 就往下走
while (!(I2C1->SR1 & I2C_SR1_ADDR));
I2C1->DR = data;        // ADDR 没清，SCL 还被硬件拉低 → 总线卡死

// ✅ 正确：读 SR1 后立刻读 SR2 完成清除
while (!(I2C1->SR1 & I2C_SR1_ADDR));
(void)I2C1->SR1;        // 第一次读
(void)I2C1->SR2;        // 第二次读 → ADDR 才清，硬件释放 SCL
```
:::

`SR2` 只需认三个位：`BUSY`（bit1，总线上检测到 START 就置位）、`MSL`（bit0，1=主机模式）、`TRA`（bit2，1=当前是发送方向，由地址帧的 R/W 位决定）。

### 2.6 主机发送/接收状态机

```text
发送：START → 等 SB → 写 DR(地址+W) → 等 ADDR → 读 SR2 清除 → 循环「等 TXE → 写 DR」→ 等 BTF → STOP
接收：同上但地址 R/W=1；N=1 先清 ACK 再 STOP 后读，N=2 用 POS=1，N≥3 前 N-2 个开 ACK、最后关 ACK
NACK：地址/数据阶段 AF=1 → 写 STOP → 软件清 AF → 返回错误
```

---

## 三、代码实战

**硬件约定**：F103C8T6 Blue Pill，I2C1 = PB6(SCL) / PB7(SDA)，外部 4.7 kΩ 上拉到 3.3 V，从机 AT24C02（`0x50`）。

### 3.1 初始化

::: code-group

```c [寄存器版 · F103]
#include "stm32f103xb.h"

void I2C1_Init_100k(void)
{
    /* 1. 开时钟（先开时钟再配寄存器）；2. 读回屏障确保生效 */
    RCC->APB2ENR |= RCC_APB2ENR_IOPBEN | RCC_APB2ENR_AFIOEN;
    RCC->APB1ENR |= RCC_APB1ENR_I2C1EN;
    (void)RCC->APB1ENR;

    /* 3. PB6/PB7 配成复用开漏 2 MHz：CNF=11 MODE=10 → 0xD（CRL bit[n*4+3:n*4]） */
    GPIOB->CRL &= ~((0xFU << (6 * 4)) | (0xFU << (7 * 4)));
    GPIOB->CRL |=  ((0xDU << (6 * 4)) | (0xDU << (7 * 4)));

    /* 4. 软复位清掉上次异常残留（死锁恢复见 5.3）；5. 时序三件套（PCLK1 = 36 MHz） */
    I2C1->CR1 |= I2C_CR1_SWRST;
    I2C1->CR1 &= ~I2C_CR1_SWRST;
    I2C1->CR2   = 36U;      // FREQ = 36，用于 TRISE 计算
    I2C1->CCR   = 180U;     // 36e6 / (2 * 100e3) = 180 → 100 kHz
    I2C1->TRISE = 37U;      // 1000 ns / 27.8 ns + 1 = 37
    I2C1->CR1  |= I2C_CR1_PE;   // 6. 打开外设
}
```

```c [HAL 版 · F103]
#include "stm32f1xx_hal.h"

I2C_HandleTypeDef hi2c1;

static void I2C1_Init_100k(void)
{
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_I2C1_CLK_ENABLE();

    GPIO_InitTypeDef s = {0};
    s.Pin   = GPIO_PIN_6 | GPIO_PIN_7;      // PB6/PB7
    s.Mode  = GPIO_MODE_AF_OD;              // 复用开漏
    s.Pull  = GPIO_PULLUP;                  // 叠加片内上拉，抗干扰更好
    s.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOB, &s);

    hi2c1.Instance             = I2C1;
    hi2c1.Init.ClockSpeed      = 100000;    // 100 kHz → HAL 内部算 CCR=180、TRISE=37
    hi2c1.Init.DutyCycle       = I2C_DUTYCYCLE_2;
    hi2c1.Init.OwnAddress1     = 0;         // 本机作主机，不使能从机地址
    hi2c1.Init.AddressingMode  = I2C_ADDRESSINGMODE_7BIT;
    hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
    hi2c1.Init.NoStretchMode   = I2C_NOSTRETCH_DISABLE;
    HAL_I2C_Init(&hi2c1);                  // 回调里配 GPIO，再写 CR2/CCR/TRISE
}
```

:::

### 3.2 寄存器版：主机发送（含 NACK 处理）

```c
#include "stm32f103xb.h"

#define I2C_TIMEOUT   100000U   // 超时计数（防死循环，必须有！）

/* 等待 SR1 中某位置 1，超时返回 0 */
static int wait_flag(uint32_t flag)
{
    uint32_t t = I2C_TIMEOUT;
    while (!(I2C1->SR1 & flag)) {
        if (--t == 0) return 0;          // ✅ 有超时：总线被拉死时能退出
    }
    return 1;
}

/* 主机发送 len 字节到 7 位地址 addr：0 成功 / -1 超时 / -2 被 NACK / -3 总线错误 */
int I2C1_Master_Write(uint8_t addr, const uint8_t *buf, uint16_t len)
{
    I2C1->CR1 |= I2C_CR1_START;                    // 发 START
    if (!wait_flag(I2C_SR1_SB))        return -1;  // 等 SB（SCL/SDA 已产生起始条件）

    I2C1->DR = (uint8_t)(addr << 1) | 0U;          // 7 位地址左移 1 位，R/W=0 写
    if (!wait_flag(I2C_SR1_ADDR))      return -1;  // 等地址被应答
    if (I2C1->SR1 & I2C_SR1_AF) {                  // 地址阶段就被 NACK（器件不在）
        I2C1->SR1 &= ~I2C_SR1_AF;                  // AF 是 rc_w0：写 0 清除
        I2C1->CR1 |= I2C_CR1_STOP;
        return -2;
    }
    (void)I2C1->SR1;                               // 清 ADDR：读 SR1
    (void)I2C1->SR2;                               //        再读 SR2 → 硬件释放 SCL

    for (uint16_t i = 0; i < len; i++) {
        if (!wait_flag(I2C_SR1_TXE))  return -1;   // 上一字节已进移位寄存器
        I2C1->DR = buf[i];
        if (I2C1->SR1 & (I2C_SR1_AF | I2C_SR1_BERR)) {  // 数据阶段 NACK（地址错/写保护）或总线错误
            uint32_t sr1 = I2C1->SR1;                    // 先存下来再清（均为 rc_w0：写 0 清除）
            I2C1->SR1 = ~I2C_SR1_AF & ~I2C_SR1_BERR;
            I2C1->CR1 |= I2C_CR1_STOP;
            return (sr1 & I2C_SR1_AF) ? -2 : -3;
        }
    }
    if (!wait_flag(I2C_SR1_TXE))      return -1;
    /* F1 没有 FIFO：必须等 BTF=1（最后一字节已移出）再 STOP，否则会截断数据 */
    if (!wait_flag(I2C_SR1_BTF))      return -1;
    I2C1->CR1 |= I2C_CR1_STOP;
    return 0;
}
```

### 3.3 寄存器版：主机接收 N 字节

```c
/**
 * 从 7 位地址 addr 读 len 字节
 * 返回 0 成功；-1 超时；-2 地址 NACK
 */
int I2C1_Master_Read(uint8_t addr, uint8_t *buf, uint16_t len)
{
    if (len == 0) return 0;

    I2C1->CR1 |= I2C_CR1_ACK;                      // 先使能应答（多字节要用）
    I2C1->CR1 |= I2C_CR1_START;
    if (!wait_flag(I2C_SR1_SB))        return -1;

    I2C1->DR = (uint8_t)(addr << 1) | 1U;          // R/W=1 读
    if (!wait_flag(I2C_SR1_ADDR))      return -1;
    if (I2C1->SR1 & I2C_SR1_AF) {
        I2C1->SR1 &= ~I2C_SR1_AF;
        I2C1->CR1 |= I2C_CR1_STOP;
        return -2;
    }
    (void)I2C1->SR1;
    (void)I2C1->SR2;

    if (len == 1) {
        /* 1 字节：清 ACK → 发 STOP → 读数据。顺序不能反，否则多收一个字节导致 OVR */
        I2C1->CR1 &= ~I2C_CR1_ACK;
        I2C1->CR1 |= I2C_CR1_STOP;
        if (!wait_flag(I2C_SR1_RXNE))  return -1;
        buf[0] = (uint8_t)I2C1->DR;
        return 0;
    }

    if (len == 2) {
        /* 2 字节：POS=1 + 立即清 ACK，F1 老 I2C 的特殊要求 */
        I2C1->CR1 = (I2C1->CR1 & ~I2C_CR1_ACK) | I2C_CR1_POS;  // 清 ACK + 置 POS
        if (!wait_flag(I2C_SR1_RXNE))  return -1;   // 第 1 字节在 DR，第 2 字节在移位器
        I2C1->CR1 |= I2C_CR1_STOP;                  // 读第 1 字节前就把 STOP 排上
        buf[0] = (uint8_t)I2C1->DR;
        if (!wait_flag(I2C_SR1_RXNE))  return -1;
        buf[1] = (uint8_t)I2C1->DR;
        I2C1->CR1 &= ~I2C_CR1_POS;
        return 0;
    }

    /* ≥3 字节：前 N-2 个应答读走，倒数第 2 个开始关 ACK */
    for (uint16_t i = 0; i < len - 2; i++) {
        if (!wait_flag(I2C_SR1_RXNE))  return -1;
        buf[i] = (uint8_t)I2C1->DR;
    }
    if (!wait_flag(I2C_SR1_RXNE))      return -1;   // 第 N-1 字节到达
    I2C1->CR1 &= ~I2C_CR1_ACK;                      // 从此刻起最后一字节将被 NACK
    buf[len - 2] = (uint8_t)I2C1->DR;
    if (!wait_flag(I2C_SR1_RXNE))      return -1;
    buf[len - 1] = (uint8_t)I2C1->DR;
    I2C1->CR1 |= I2C_CR1_STOP;
    return 0;
}
```

### 3.4 HAL 版：三件套与背后的寄存器

```c
uint8_t tx[4] = {0x10, 0x11, 0x12, 0x13};
uint8_t rx[4] = {0};

HAL_I2C_Master_Transmit(&hi2c1, (0x50 << 1), tx, 4, 100);        // 普通发送，100 ms 超时
HAL_I2C_Master_Receive (&hi2c1, (0x50 << 1) | 1U, rx, 4, 100);  // 普通连续读
/* 带寄存器地址的读写：EEPROM/传感器最常用，内部自动做「写地址 + 重复 START + 读」 */
HAL_I2C_Mem_Write(&hi2c1, 0x50 << 1, 0x20, I2C_MEMADD_SIZE_8BIT, tx, 4, 100);
HAL_I2C_Mem_Read (&hi2c1, 0x50 << 1, 0x20, I2C_MEMADD_SIZE_8BIT, rx, 4, 100);
```

| HAL 调用 | 背后的寄存器操作 |
|----------|-----------------|
| `HAL_I2C_Init`（`ClockSpeed=100000`） | `CR2.FREQ=36`、`CCR=180`、`TRISE=37`、`CR1.PE=1` |
| `HAL_I2C_Master_Transmit` | `CR1.START` → 等 `SB` → `DR=addr<<1` → 等 `ADDR` → 读 `SR2` → 循环写 `DR`（等 `TXE`）→ `CR1.STOP` |
| `HAL_I2C_Master_Receive` | 同上但 `R/W=1`，按长度设置 `ACK/POS`，按 `RXNE` 读 `DR` |
| `HAL_I2C_Mem_Read` | 先 `Master_Transmit(addr+mem)`，再发重复 START，执行 Receive |
| 返回 `HAL_BUSY` / `HAL_ERROR` | `SR2.BUSY=1` 且超时 / 内部读到 `SR1.AF`（NACK）→ 清 `AF` + 发 `STOP` |

::: tip HAL 的超时机制
HAL 用 `HAL_GetTick()` 做超时，**所以 HAL_I2C 不能在 SysTick 中断被关闭时调用**，否则 tick 不走 → 永远等不到超时 → 和裸寄存器死等一样卡死。
:::

### 3.5 软件模拟 I2C（GPIO 开漏，完整可移植）

适用场景：F103 两个硬件 I2C 都被占用、器件时序不标准（如某些 OLED 要求特殊时序）、或者移植到没有 I2C 的引脚。

```c
/* PB6=SCL, PB7=SDA 开漏输出（GPIO 配置同 3.1，不需复用位） */
#define SCL_H()   (GPIOB->BSRR = (1U << 6))              // 释放 → 上拉变高
#define SCL_L()   (GPIOB->BSRR = (1U << (6 + 16)))       // 拉低
#define SDA_H()   (GPIOB->BSRR = (1U << 7))
#define SDA_L()   (GPIOB->BSRR = (1U << (7 + 16)))
#define SDA_READ() ((GPIOB->IDR >> 7) & 1U)              // 开漏下 IDR = 引脚真实电平

/* 100 kHz 半周期 ≈ 5 µs：72 MHz 下 360 次空循环 ≈ 5 µs（用示波器校准！） */
static void sw_delay(void) { volatile uint32_t n = 360; while (n--) __NOP(); }

static void SWI2C_Start(void)          // 总线空闲 → SCL 高时 SDA 下降
{ SDA_H(); SCL_H(); sw_delay(); SDA_L(); sw_delay(); SCL_L(); sw_delay(); }

static void SWI2C_Stop(void)           // SCL 高时 SDA 上升 = STOP
{ SDA_L(); sw_delay(); SCL_H(); sw_delay(); SDA_H(); sw_delay(); }

/* 发一个字节，返回 0 = ACK，1 = NACK */
static int SWI2C_WriteByte(uint8_t d)
{
    for (int i = 7; i >= 0; i--) {
        (d >> i) & 1U ? SDA_H() : SDA_L();   // 先把数据放稳
        sw_delay();
        SCL_H(); sw_delay();                 // 上升沿被从机采样
        SCL_L(); sw_delay();
    }
    SDA_H(); sw_delay();                     // 释放 SDA，让从机去拉低（第 9 拍）
    SCL_H(); sw_delay();
    int ack = SDA_READ() ? 1 : 0;            // 读回：0 = 从机拉低 = ACK
    SCL_L(); sw_delay();
    return ack;
}

/* 读一个字节；ack=1 回 ACK（继续读），ack=0 回 NACK（最后一个字节） */
static uint8_t SWI2C_ReadByte(int ack)
{
    uint8_t d = 0;
    SDA_H();                                 // 释放，交给从机驱动
    for (int i = 7; i >= 0; i--) {
        SCL_H(); sw_delay();
        d = (uint8_t)((d << 1) | SDA_READ()); // SCL 高电平期间读
        SCL_L(); sw_delay();
    }
    ack ? SDA_L() : SDA_H();                 // 主机决定 ACK/NACK
    sw_delay(); SCL_H(); sw_delay(); SCL_L(); sw_delay();
    SDA_H();                                 // 释放，回到空闲
    return d;
}
```

### 3.6 实战：AT24C02 读写（页写边界 + 随机读）

**AT24C02 规格**：2 kbit = 256 字节，**页 = 8 字节**，写周期 `tWR ≤ 5 ms`，地址 `0x50`（A2A1A0 接地）。

::: warning 页写的坑：越过边界会「绕回」
EEPROM 内部按页地址计数，**写满一页后地址指针回卷到本页开头**，而不是下一页：从地址 `0x05` 连续写 8 字节会得到 `05 06 07 → 00 01 02 03 04`（❌ 覆盖页首）。页大小：AT24C02 = **8 B**、AT24C32 = 32 B、AT24C256 = **64 B**、AT24C512 = 128 B——所以**任何连续写都必须按页边界切块**，下面的通用算法对任意页大小同样适用。
:::

```c
/* ============ 用 3.5 的位操作实现 EEPROM 驱动 ============ */
#define AT24_ADDR   0x50
#define AT24_PAGE   8          // AT24C02：8 字节/页；AT24C256 改成 64

/** 写完必须等 tWR ≤ 5 ms：期间器件不响应，用「探测 ACK」法等待（比死等 5 ms 快） */
static void AT24_WaitWriteCycle(void)
{
    for (uint32_t t = 10000; t--; ) {
        SWI2C_Start();
        int ack = SWI2C_WriteByte((uint8_t)(AT24_ADDR << 1));
        SWI2C_Stop();
        if (ack == 0) return;               // 器件开始 ACK = 写周期结束
        sw_delay();
    }
}

int AT24_Write(uint16_t mem, const uint8_t *buf, uint16_t len)
{
    while (len) {
        uint16_t page_left = (uint16_t)(AT24_PAGE - (mem % AT24_PAGE));  // 本页剩余
        uint16_t n = (len < page_left) ? len : page_left;                // 本块长度

        SWI2C_Start();
        if (SWI2C_WriteByte((uint8_t)(AT24_ADDR << 1))) { SWI2C_Stop(); return -2; } // NACK
        SWI2C_WriteByte((uint8_t)mem);                    // 字地址（24C02 只有 8 位）
        for (uint16_t i = 0; i < n; i++) SWI2C_WriteByte(buf[i]);
        SWI2C_Stop();                                      // STOP 触发内部写周期
        AT24_WaitWriteCycle();

        mem += n; buf += n; len -= n;                      // 下一页，绝不跨界
    }
    return 0;
}

/* 随机读：写地址 → 重复 START → 读（不能 STOP 后再 START，防止被别的主机抢总线） */
int AT24_ReadRandom(uint16_t mem, uint8_t *buf, uint16_t len)
{
    SWI2C_Start();
    if (SWI2C_WriteByte((uint8_t)(AT24_ADDR << 1))) { SWI2C_Stop(); return -2; }
    SWI2C_WriteByte((uint8_t)mem);

    SWI2C_Start();                                // Sr：重复起始
    if (SWI2C_WriteByte((uint8_t)((AT24_ADDR << 1) | 1U))) { SWI2C_Stop(); return -2; }
    for (uint16_t i = 0; i < len; i++)
        buf[i] = SWI2C_ReadByte(i == len - 1 ? 0 : 1);   // 最后一个回 NACK
    SWI2C_Stop();
    return 0;
}
```

**为什么读之前必须先「写」一次地址？** EEPROM 的内部地址指针只能通过「写地址字节」来设置；`Mem_Read` 语义 = 告诉它从哪开始读，再反向读数据。

### 3.7 用 i2c-detect 扫描总线（Linux 树莓派/工控机）

```bash
sudo apt install i2c-tools
sudo i2c-detect -y 1        # -y 跳过确认；1 = /dev/i2c-1（具体看 /dev/i2c-*）
```

```
     0  1  2  3  4  5  6  7  8  9  a  b  c  d  e  f
...
50: 50 -- -- -- -- -- -- --          ← AT24C02 在 0x50
60: -- -- -- -- -- -- -- 67          ← 0x67 常见是 MPU6050
```

（`--` = 无应答，数字 = 有设备应答。）扫描原理：对 `0x03`~`0x77` 每个地址发一次「START + 地址+W + STOP」，收到 ACK 就打印。**扫描本身不写数据、很安全**（只会在 EEPROM 里留下一个随机字地址，无副作用）。

---

## 四、系列差异：老 I2C vs I2C v2

| 项目 | F103（老 I2C） | F407 / F7（I2C v2） | H743（I2C v2） |
|------|---------------|--------------------|----------------|
| 波特率配置 | `CCR` + `TRISE` 手算 | `TIMINGR` 一个寄存器全包 | 同 I2C v2 |
| 时钟源 | 固定 `PCLK1`（36 MHz） | `PCLK1`（F407 ≤ 42 MHz） | `D2_PCLK1`（≤ 120 MHz） |
| 状态寄存器 | `SR1` + `SR2` 两个 | **`ISR` 一个** | `ISR` |
| 标志清除 | 读 SR1→读 SR2 / 读 SR1→写 DR 等**顺序敏感**；NACK 是 `SR1.AF`（写 0 清） | **写 `ICR`**：`NACKCF/STOPCF/BERRCF` 写 1 清 | 同 I2C v2 |
| 收发缓冲 / DMA | `DR` 单字节（**无 FIFO，必须紧跟读**），`CR2.DMAEN` | `TXDR/RXDR`，`CR1.TX/RXDMAEN` | 同 |
| 数字滤波 | 仅高速模式 `FLTR.DNF` | `CR1.DNF[3:0]`（0~15 拍）+ `ANFOFF` | 同 |
| 从机时钟拉伸 | 支持（可 `NOSTRETCH` 关） | 支持 | 支持 |
| FM+ 1 MHz | ❌ 受 CCR/TRISE 与驱动限制 | ✅ 时序可配（需总线电气达标） | ✅ |
| SMBus/PEC | 部分（`ENPEC` 等） | ✅（含 `SBC`、超时 `TIMEOUTR`） | ✅ |
| 模式数 | 每芯片 2 个（I2C1/2） | 2~3 个 | 4 个（I2C1~4） |
| 出错率口碑 | 高（状态机复杂） | 低（但 v2 有自己的 ERRATA） | 低 |

### 4.1 I2C v2 的关键寄存器

| 寄存器 | 关键位 | 说明 |
|--------|--------|------|
| `CR1` | `PE`(0)、`TXIE`(1)、`RXIE`(2)、`NACKIE`(3)、`STOPIE`(4)、`ERRIEN`(6)、`DNF[9:6]`、`TXDMAEN`(11)、`RXDMAEN`(12)、`NOSTRETCH`(14) | 中断/DMA/数字滤波 |
| `CR2` | `SADD[9:0]`(9:0)、`RD_WRN`(10)、`START`(13)、`STOP`(14)、`NBYTES[7:0]`(15:8)、`RELOAD`(24)、`AUTOEND`(25) | **一次事务的全部参数写这里**：地址、方向、字节数、是否自动 STOP |
| `TIMINGR` | `PRESC[31:28]`、`SCLDEL[23:20]`、`SDADEL[19:16]`、`SCLH[15:8]`、`SCLL[7:0]` | 时序全在这 32 位里 |
| `ISR` | `TXIS`(1)、`RXNE`(2)、`NACKF`(4)、`STOPF`(5)、`TC`(6)、`TCR`(7)、`BERR`(8)、`ARLO`(9)、`OVR`(10)、`BUSY`(15) | 状态 |
| `ICR` | `NACKCF`(4)、`STOPCF`(5)、`BERRCF`(8)、`ARLOCF`(9)、`OVRCF`(10) | **写 1 清除**（不再有顺序讲究） |
| `TXDR` / `RXDR` | 8 位数据 | 收发缓冲 |

**I2C v2 发送流程（对比记忆）**：

```
写 CR2 = SADD | RD_WRN=0 | NBYTES=len | AUTOEND=1 | START=1
   → 等 ISR.TXIS → 写 TXDR（重复 len 次）
   → 等 ISR.STOPF → 写 ICR.STOPCF=1            （AUTOEND 自动发 STOP）
```

### 4.2 TIMINGR 计算示例（F407，PCLK1 = 42 MHz，100 kHz）

```
tq = PCLK1 / (PRESC + 1)                    ← 选 PRESC = 4 → tq = 42/5 = 8.4 MHz = 119 ns
SCL 周期 ≈ (1 + SCLH + 1 + SCLL + 1) × tq
目标 100 kHz → 周期 10 µs → 高电平 4.7 µs ≈ 39 tq → SCLH = 38
                        → 低电平 5.3 µs ≈ 45 tq → SCLL = 44
SCLDEL（SCL 上升前数据建立 ≥ 250 ns）→ 7（8 tq = 952 ns，保守）
SDADEL（SCL 下降后数据保持，0 ~ 3.45 µs）→ 2（238 ns）

TIMINGR = (4<<28) | (7<<20) | (2<<16) | (38<<8) | 44 = 0x4072262C
```

::: code-group

```c [F407 寄存器版 · 100 kHz]
RCC->APB1ENR |= RCC_APB1ENR_I2C1EN;
I2C1->TIMINGR = 0x4072262CU;     // 一个寄存器搞定 F1 的 CCR+TRISE 两件事
I2C1->CR1    |= I2C_CR1_PE;

/* 发送 4 字节到 0x50：地址、方向、字节数、自动 STOP 一次写全 */
I2C1->CR2 = (0x50U << 1) | (4U << 8)      // SADD 左移 1 位 + NBYTES = 4
          | I2C_CR2_AUTOEND | I2C_CR2_START;   // 传完自动发 STOP，START 硬件自清
for (int i = 0; i < 4; i++) {
    while (!(I2C1->ISR & I2C_ISR_TXIS)) ;
    I2C1->TXDR = tx[i];
}
while (!(I2C1->ISR & I2C_ISR_STOPF)) ;   // AUTOEND 自动产生 STOP
I2C1->ICR = I2C_ICR_STOPCF;              // 写 1 清除
```

```c [F407 HAL 版]
I2C_HandleTypeDef hi2c1;
/* CubeMX: I2C1, Timing = 0x4072262C（Clock 42 MHz, 100 kHz） */
HAL_I2C_Mem_Write(&hi2c1, 0x50 << 1, 0x00, I2C_MEMADD_SIZE_8BIT, tx, 4, 100);
HAL_I2C_Mem_Read (&hi2c1, 0x50 << 1, 0x00, I2C_MEMADD_SIZE_8BIT, rx, 4, 100);
```

:::

### 4.3 F1 → F4/H7 迁移的三个必改点

① `CR2.FREQ` + `CCR` + `TRISE` → 合并为一个 `TIMINGR`（用 CubeMX 或 ST 官方 I2C timing 工具生成）；② `SR1/SR2` 读序清除 → `ISR` + `ICR` 写 1 清除（`ADDR` 不用再读 SR2，`ADDRCODE` 直接给出匹配码）；③ `DR` → `TXDR/RXDR`，字节数要写进 `CR2.NBYTES`，**忘了设 `AUTOEND` 就不会自动发 STOP**。

---

## 五、调试与排错

### 5.1 示波器/逻辑分析仪该看什么

| 观察项 | 正常值 | 异常表现 → 结论 |
|--------|--------|----------------|
| 静态电平（总线空闲） | SDA/SCL 都 = 3.3 V | 常低 → 有器件把线拉死了（死锁或损坏） |
| 上升时间 `tr` | 100 kHz < 1 µs；400 kHz < 300 ns | 缓慢的指数爬升 → **Rp 太大或总线电容太大**（改 1 kΩ/2.2 kΩ、缩短走线） |
| 低电平 `V_OL` | < 0.4 V | 抬到 0.8 V → Rp 太小、灌电流超限，或并联设备太多 |
| SCL 频率 | 100 kHz / 400 kHz | 明显偏低且**低电平被异常拉长** → 从机在做时钟拉伸；一直低 → **SCL 被拉死** |
| 毛刺 | SCL/SDA 干净方波 | SCL 上有窄脉冲被误认作时钟 → 靠近电机/开关电源，加 RC 滤波或重布线 |
| START/STOP | SDA 在 SCL=1 时跳变 | SCL 高电平期间 SDA 动 → 时序违规，多半是软件模拟 I2C 延时太短 |

### 5.2 现象 → 原因 → 排查表

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| `SB` 永远不置位 | ① `CR2.FREQ`/`CCR`/`TRISE` 没写 ② GPIO 时钟没开或配成推挽 ③ `PE` 没置 1 ④ 上拉缺失 → SCL 恒高 | 调试器查 `CCR`=180、`GPIOB->CRL` 应为 `0xD`、`CR1` bit0；示波器量 SCL 静态 3.3 V |
| `ADDR` 不置位（发了地址无应答） | ① 地址写错（忘左移、R/W 反） ② 从机没电/地址引脚电平错 ③ 总线被上次事务卡住（SDA=0） ④ 时钟太快 | 查 `DR` 是否 `addr<<1`；量 A0~A2 + `i2c-detect`；量 SDA 静态后做 5.3 恢复；降到 100 kHz |
| 写成功但读回全 `0xFF` | ① 读地址 R/W 写成 0 ② `WP` 写保护拉高 ③ 忘设字地址 ④ 新片本来就是擦除态 `0xFF` | 抓波形看末地址字节是 `0xA1` 还是 `0xA0`；量 WP 应接地；随机读先写地址；先写已知数据再读回 |
| 通信跑一半停住 | ① `ADDR` 没按「读 SR1 + 读 SR2」清除 ② ISR 里调 I2C 耗时过长 / 从机拉伸太久且主机无超时 | 检查代码顺序（见 2.5）；缩短 ISR，所有 `while` 加超时 |
| 随机性错误、偶发 NACK | 上升时间不足/毛刺 | 看 `tr`，减小 Rp，加 100 pF 旁路电容 |
| 换 F4 后完全不工作 | 照抄了 F1 的 `CCR/TRISE` 代码 | F4 只认 `TIMINGR`，见第四节 |

### 5.3 总线死锁恢复：手动发 9 个 SCL 时钟

**死锁成因**：主机在从机正把 SDA 拉低（回 ACK 或发数据）时强行发 STOP/复位 → 从机认为一字节没传完，**一直握着 SDA 不放**，下一次 START 永远做不出来。恢复思路：**把 SCL 当普通 GPIO 时钟，补发最多 9 个时钟**，让从机把剩余位移完并释放 SDA，最后再补一个 STOP。

```c
/* PB6=SCL, PB7=SDA 临时切回开漏 GPIO，先关 I2C 外设让出引脚 */
static void I2C1_BusRecover(void)
{
    I2C1->CR1 &= ~I2C_CR1_PE;
    GPIOB->CRL &= ~((0xFU << (6 * 4)) | (0xFU << (7 * 4)));
    GPIOB->CRL |=  ((0x5U << (6 * 4)) | (0x5U << (7 * 4)));  // 通用开漏 2MHz
    GPIOB->BSRR = (1U << 7) | (1U << 6);                     // 两线释放（上拉变高）

    /* SDA 仍为低 → 补最多 9 个时钟（8 位 + ACK），让从机把剩余位移完 */
    for (int i = 0; i < 9 && !(GPIOB->IDR & (1U << 7)); i++) {
        GPIOB->BSRR = (1U << (6 + 16));  delay_us(5);   // SCL 低
        GPIOB->BSRR = (1U << 6);         delay_us(5);   // SCL 高
    }
    /* 补 STOP：SCL 高时 SDA 由低变高 */
    GPIOB->BSRR = (1U << 7); delay_us(5);               // SDA 低
    GPIOB->BSRR = (1U << 6); delay_us(5);               // SCL 高
    GPIOB->BSRR = (1U << 7); delay_us(5);               // SDA 上升 = STOP

    GPIOB->CRL &= ~((0xFU << (6 * 4)) | (0xFU << (7 * 4)));
    GPIOB->CRL |=  ((0xDU << (6 * 4)) | (0xDU << (7 * 4)));  // 恢复复用开漏
    I2C1_Init_100k();
}
```

软件侧的兜底：每次操作前检查 `SR2.BUSY`，若为 1 且**总线实际空闲**（SDA/SCL 都高），说明状态残留 → 先执行 `CR1.SWRST` 或上面的恢复流程。

### 5.4 调试器检查清单

```
RCC->APB2ENR bit0(AFIOEN)/bit1(IOPBEN)=1   RCC->APB1ENR bit21(I2C1EN)=1
GPIOB->CRL   bit[27:24]=0xD(PB6)  bit[31:28]=0xD(PB7)   ← 复用开漏
I2C1->CR2=36(FREQ)   I2C1->CCR=180(100k)/45(400k)   I2C1->TRISE=37(100k)/11(400k)
I2C1->CR1  bit0(PE)=1、bit10(ACK)接收时=1、bit8(START)/bit9(STOP) 当前动作
I2C1->SR1  SB/ADDR/TXE/RXNE/AF 当前状态      I2C1->SR2  BUSY(bit1)、MSL(bit0)
```

---

## 思考题

1. 为什么 I2C 必须用开漏 + 上拉，而不能用推挽输出？如果把 PB6/PB7 配成推挽，总线上会出现什么现象？
2. F103 用 PCLK1 = 36 MHz，要跑 400 kHz 快速模式，`CCR` 和 `TRISE` 应分别写多少？
3. 主机发送地址后 `ADDR` 一直不置位，列出四种可能原因和对应的验证手段。
4. 读 AT24C02 时为什么要「先写地址、再重复 START、后读数据」？直接 STOP 之后再 START 有什么风险？
5. 从地址 `0x18` 连续写 20 字节，页大小 8 字节，请写出分块方案（每块的起始地址与长度）。

<details>
<summary>参考答案（点击展开）</summary>

1. 开漏只能主动拉低、高电平靠上拉，多个设备并联时形成「线与」——任何设备拉低即为低，不会出现推挽对撞（电源对地短路）。配成推挽的后果：两台设备一个输出 1、一个输出 0 时直接短路，电流达几十 mA，信号变成中间电平、通信失败，长期可能损坏引脚。
2. `CCR = 36 MHz / (2 × 400 kHz) = 45`（DUTY=0）；`TRISE = 300 ns / 27.8 ns + 1 ≈ 11`。
3. ① 从机地址错（忘左移/读写位反）——抓波形看地址字节；② 从机没电或地址引脚电平错——量 A0~A2、跑 `i2c-detect`；③ 总线被上一次事务卡死（SDA 恒低）——量静态电平并执行 9 时钟恢复；④ 时钟过快或上拉太弱导致波形畸变——示波器看 `tr` 和 SCL 频率；⑤ GPIO/时钟/PE 配置错——按 5.4 清单查寄存器。
4. EEPROM 的内部字地址指针只能通过「写地址字节」设置；`Sr` 重复 START 保证地址设置与读取之间**总线不释放**，避免其他主机在此间隙插入事务。若 STOP 后再 START，另一台主机可能抢先并改写指针，读到的就不是自己想要的数据。
5. 页内偏移 = 地址 % 8：
   - 块1：地址 0x00，长度 8（0x00~0x07）
   - 块2：地址 0x08，长度 8（0x08~0x0F）
   - 块3：地址 0x10，长度 4（0x10~0x13）
   共 20 字节，三块，每块写完都要等 `tWR`（探测 ACK）。

</details>
