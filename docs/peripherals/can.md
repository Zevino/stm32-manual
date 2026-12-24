---
title: CAN/CAN-FD 总线
outline: deep
---

# CAN/CAN-FD 总线

## 学习目标

读完本章，你应该能够：

- 解释 CAN 的物理层（差分、终端电阻）与帧格式；
- 计算 CAN 波特率（BS1/BS2/预分频）；
- 理解非破坏性位仲裁与验收过滤器；
- 用寄存器版和 HAL 发送/接收 CAN 帧；
- 排查 ACK error、bus-off、波特率不匹配等问题。

---

## 一、CAN 概述

**CAN（Controller Area Network）** 是一种**多主机、差分、高可靠**的串行总线，广泛应用于汽车、工业控制。

### 1.1 物理层

- **差分信号**：CAN_H 与 CAN_L 两根线，靠两者电压差表达"显性/隐性"；
- **120Ω 终端电阻**：总线两端各接一个 120Ω，用于阻抗匹配、抑制反射；
- 电平：显性（dominant，逻辑 0）= CAN_H 高 CAN_L 低；隐性（recessive，逻辑 1）= 两者接近。

```
CAN_H ──┬────────────────────────────────┬──
        │ 120Ω                    120Ω │
CAN_L ──┴────────────────────────────────┴──
```

### 1.2 帧格式

| 帧类型 | 作用 |
|--------|------|
| **数据帧** | 传输数据（最常用） |
| **远程帧** | 请求对端发送数据 |
| **错误帧** | 出错时广播 |
| **过载帧** | 接收忙时延时 |

数据帧结构：**SOF → 仲裁域（ID+优先级）→ 控制 → 数据（0~8字节）→ CRC → ACK → EOF**。

### 1.3 CAN vs CAN-FD

- **CAN 2.0**：数据最长 8 字节，波特率固定；
- **CAN-FD（FDCAN，H7）**：数据最长 64 字节，数据段可高速（最高 5 Mbit/s+），仲裁段仍较低速。多用于高端汽车。

---

## 二、波特率计算

CAN 波特率由位时间（Bit Time）决定，分为同步段（SS）+ 传播段 + 相位缓冲段 BS1/BS2：

```
位时间 = (1 + BS1 + BS2) × TQ
TQ = 1 / (CAN 时钟 / 预分频)
波特率 = CAN 时钟 / (预分频 × (1 + BS1 + BS2))
```

**目标 500 kbit/s 的完整计算**（F103 CAN 挂 APB1 = 36 MHz，取 12 个 TQ / 位）：

```
位时间 = 12 TQ，取 BS1 = 8 TQ、BS2 = 3 TQ（采样点 = (1+8)/12 = 75%）
TQ 频率 = 500 kHz × 12 = 6 MHz
预分频 BRP = 36 MHz / 6 MHz = 6      → 写进 BTR 时是 BRP − 1 = 5
波特率 = 36e6 / (6 × (1+8+3)) = 36e6 / 72 = 500000 bit/s ✔
```

| 项 | 物理值 (TQ) | 寄存器字段 | 写入值 |
|----|-----------|-----------|--------|
| BRP（预分频） | 6 | `BTR[9:0]` | 5 |
| TS1（段 1） | 8 TQ | `BTR[19:16]` | 7 |
| TS2（段 2） | 3 TQ | `BTR[22:20]` | 2 |
| SJW（跳转宽度） | 1 TQ | `BTR[25:24]` | 0 |

```c
/* 一条语句：500 kbit/s @ 36 MHz APB1 */
CAN1->BTR = 5U | (7U << 16) | (2U << 20);
```

::: warning 不同的 TQ 总数也能凑出 500 kbit/s，但采样点不同
`BRP=3, 16 TQ`、`BRP=4.5…` 等组合都能得到 500 kbit/s，但采样点会从 75% 漂到 87.5%。采样点偏离 75~80% 时，**长线缆 + 低波特率**更容易位错误。同一条总线上所有节点**必须用相同的 BRP/TS1/TS2**（不是只保证波特率相等）。
:::

::: warning 波特率必须一致
总线所有节点波特率必须相同。不匹配表现为 **ACK error** 或完全无法通信。
:::

---

## 三、验收过滤器（F103）

F103 的 bxCAN 有 **14 个过滤器组**，用来在硬件层面筛选接收哪些 ID，减轻 CPU 负担。工作于**掩码模式**或**列表模式**。

- **掩码模式**：定义 ID 与掩码，掩码位为 1 时严格匹配，0 时忽略该位（范围匹配）；
- **列表模式**：定义一组精确 ID 列表，命中才接收。

相关寄存器：`FMR`（过滤器模式）、`F1R`/`F2R`（过滤内容）、`FFA1R`（FIFO 分配）、`FA1R`（激活）。

```c
/* F103：过滤器组 0 掩码模式，接收所有标准帧（常用）*/
CAN1->FMR |= CAN_FMR_FINIT;             /* 过滤器初始化 */
CAN1->FM1R &= ~(1U << 0);               /* 组0 掩码模式 */
CAN1->FS1R |=  (1U << 0);               /* 组0 单个 32 位 */
CAN1->sFilterRegister[0].FR1 = 0;       /* ID */
CAN1->sFilterRegister[0].FR2 = 0;       /* 掩码=全不关心 → 全收 */
CAN1->FFA1R &= ~(1U << 0);              /* 组0 关联 FIFO0 */
CAN1->FA1R  |=  (1U << 0);              /* 激活 */
CAN1->FMR &= ~CAN_FMR_FINIT;
```

---

## 四、代码实战

::: code-group

```c [寄存器版 · F103]
#include "stm32f103xb.h"

void CAN1_Init_500k(void)
{
    /* 1. 时钟：CAN1 在 APB1(36MHz)；PB8=RX, PB9=TX 需 APB2 的 GPIO */
    RCC->APB1ENR |= RCC_APB1ENR_CAN1EN;
    RCC->APB2ENR |= RCC_APB2ENR_IOPBEN;

    /* PB8 = CAN_RX 输入上拉, PB9 = CAN_TX 复用推挽 */
    GPIOB->CRH &= ~(0xFFU << 0);
    GPIOB->CRH |=  (0x8U << 0)     /* PB8: CNF=10(上拉) MODE=00 */
                |  (0xBU << 4);     /* PB9: CNF=10(复用推挽) MODE=11(50MHz) */

    /* 2. 软复位 */
    CAN1->MCR |= CAN_MCR_RESET;

    /* 3. 位时序：目标 500 kbit/s
       fCAN = 36MHz（CAN1 挂 APB1）
       BRP=6 → TQ 基准 = 36/6 = 6MHz
       位时间 = 1(SS) + TS1(8) + TS2(3) = 12 TQ → 6MHz/12 = 500 kbit/s ✓
       采样点 = (1+8)/12 = 75%
       寄存器存 tq-1：BRP 存 5、TS1 存 7、TS2 存 2、SJW 存 0(=1tq) */
    CAN1->BTR = 5U | (7U << 16) | (2U << 20);

    /* 4. 验收过滤器：组0 掩码=全0 → 接收所有帧 */
    CAN1->FMR |= CAN_FMR_FINIT;
    CAN1->FM1R &= ~1U;               /* 掩码模式 */
    CAN1->FS1R |=  1U;               /* 单个 32 位 */
    CAN1->sFilterRegister[0].FR1 = 0;
    CAN1->sFilterRegister[0].FR2 = 0;
    CAN1->FFA1R &= ~1U;              /* 关联 FIFO0 */
    CAN1->FA1R  |=  1U;              /* 激活 */
    CAN1->FMR &= ~CAN_FMR_FINIT;

    /* 5. 使能接收中断（可选）*/
    CAN1->IER |= CAN_IER_FMPIE0;
    NVIC_EnableIRQ(USB_LP_CAN1_RX0_IRQn);

    /* 6. 退出睡眠 */
    CAN1->MCR &= ~CAN_MCR_SLEEP;
}

/* 发送：找一个空邮箱 */
int CAN_Send(uint32_t id, const uint8_t *data, uint8_t len)
{
    volatile CAN_TxMailBox_TypeDef *mb;
    if      (CAN1->TSR & CAN_TSR_TME0) mb = &CAN1->sTxMailBox[0];
    else if (CAN1->TSR & CAN_TSR_TME1) mb = &CAN1->sTxMailBox[1];
    else if (CAN1->TSR & CAN_TSR_TME2) mb = &CAN1->sTxMailBox[2];
    else return -1;                              /* 无空邮箱 */

    mb->TDTR = len & 0x0FU;
    mb->TDLR = data[0] | (data[1]<<8) | (data[2]<<16) | (data[3]<<24);
    mb->TDHR = data[4] | (data[5]<<8) | (data[6]<<16) | (data[7]<<24);
    mb->TIR  = (id << 21) | CAN_TI0R_TXRQ;      /* 标准 ID + 请求发送 */
    return 0;
}

/* 接收：轮询 FIFO0 */
int CAN_Receive(uint32_t *id, uint8_t *data)
{
    if (!(CAN1->RF0R & CAN_RF0R_FMP0)) return -1;   /* FIFO0 空 */

    *id  = CAN1->sFIFOMailBox[0].RIR >> 21;
    uint32_t l = CAN1->sFIFOMailBox[0].RDLR;
    uint32_t h = CAN1->sFIFOMailBox[0].RDHR;
    data[0]=l; data[1]=l>>8; data[2]=l>>16; data[3]=l>>24;
    data[4]=h; data[5]=h>>8; data[6]=h>>16; data[7]=h>>24;

    CAN1->RF0R |= CAN_RF0R_RFOM0;                  /* 释放 FIFO（必须！否则不再收新帧）*/
    return 0;
}

void USB_LP_CAN1_RX0_IRQHandler(void)
{
    if (CAN1->RIER & CAN_IER_FMPIE0) {
        uint32_t id; uint8_t d[8];
        if (CAN_Receive(&id, d) == 0) { /* 处理一帧 */ }
    }
}
```

```c [HAL 版 · F103]
CAN_HandleTypeDef hcan1;

void CAN1_Init_500k(void)
{
    hcan1.Instance = CAN1;
    hcan1.Init.Prescaler        = 6;      /* 36MHz/6 = 6MHz */
    hcan1.Init.Mode             = CAN_MODE_NORMAL;
    hcan1.Init.SyncJumpWidth    = CAN_SJW_1tq;
    hcan1.Init.TimeSeg1         = CAN_BS1_8tq;
    hcan1.Init.TimeSeg2         = CAN_BS2_3tq;   /* 1+8+3=12 TQ → 500kbit/s */
    hcan1.Init.TimeTriggeredMode = DISABLE;
    hcan1.Init.AutoBusOff       = ENABLE; /* bus-off 自动恢复 */
    hcan1.Init.AutoWakeUp       = DISABLE;
    hcan1.Init.AutoRetransmission = ENABLE;
    hcan1.Init.ReceiveFifoLocked  = DISABLE;
    hcan1.Init.TransmitFifoPriority = DISABLE;
    HAL_CAN_Init(&hcan1);

    /* 过滤器：全收 */
    CAN_FilterTypeDef f = {0};
    f.FilterBank = 0;
    f.FilterMode = CAN_FILTERMODE_IDMASK;
    f.FilterScale = CAN_FILTERSCALE_32BIT;
    f.FilterIdHigh = 0; f.FilterIdLow = 0;
    f.FilterMaskIdHigh = 0; f.FilterMaskIdLow = 0;
    f.FilterFIFOAssignment = CAN_RX_FIFO0;
    f.FilterActivation = ENABLE;
    HAL_CAN_ConfigFilter(&hcan1, &f);

    HAL_CAN_Start(&hcan1);
    HAL_CAN_ActivateNotification(&hcan1, CAN_IT_RX_FIFO0_MSG_PENDING);
}

int CAN_Send(uint32_t id, const uint8_t *data, uint8_t len)
{
    CAN_TxHeaderTypeDef tx = {0};
    tx.IDE  = CAN_ID_STD;
    tx.StdId = id;
    tx.DLC  = len;
    uint32_t mailbox;
    return (HAL_CAN_AddTxMessage(&hcan1, &tx, data, &mailbox) == HAL_OK) ? 0 : -1;
}

/* 接收：回调里取帧 */
void HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *hcan)
{
    CAN_RxHeaderTypeDef rx;
    uint8_t data[8];
    if (HAL_CAN_GetRxMessage(hcan, CAN_RX_FIFO0, &rx, data) == HAL_OK) {
        /* rx.StdId 是 ID，data 是数据 */
    }
}
```

:::

::: warning 寄存器版的 BTR 位域容易写错
BTR 布局：`BRP[9:0]` = 预分频值-1；`TSJW[21:20]`；`TS2[22]`（BS2 的第 4 位）；`TS1[19:16]`；`TS2[23:20]`。手算时建议：先用 CubeMX 填出目标波特率，读它生成的 BTR 值，再回 RM0008 对照每一位——比纯手算可靠。
:::

### 4.4 HAL 调用 → 寄存器操作对照

| HAL 调用 | 背后的寄存器操作 |
|----------|-----------------|
| `Init.Prescaler = 6` | `BTR.BRP = 5` |
| `TimeSeg1 = CAN_BS1_8tq` | `BTR.TS1 = 7`（值 = tq-1） |
| `TimeSeg2 = CAN_BS2_3tq` | `BTR.TS2 = 2`（值 = tq-1） |
| `AutoBusOff = ENABLE` | `MCR.ABOEN = 1` |
| `HAL_CAN_ConfigFilter` | `FMR.FINIT` → `FM1R/FS1R/FR1/FR2/FA1R` → 清 FINIT |
| `HAL_CAN_Start` | `MCR` 清 SLEEP，等 MSLSF |
| `AddTxMessage` | 写空邮箱 `TDTR/TDLR/TDHR/TIR.TXRQ` |
| `GetRxMessage` | 读 `sFIFOMailBox` + 置 `RF0R.RFOM` |


---

## 五、自环测试模式

调试无总线的单板时，用**回环（Loopback）** 模式，发送直接进接收，无需外部节点：

```c
/* F103 回环模式：MODE 位 = 11（BTR 寄存器）*/
CAN1->BTR |= (0x3U << 30);   /* MODE = loopback */
/* 或 HAL：hcan.Init.Mode = CAN_MODE_LOOPBACK */
```

回环是验证"发送+接收路径"是否正常的最快方法。

---

## 六、调试与排错

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| 发送 ACK error | 总线无其它节点/终端电阻缺失 | 回环模式测试；检查 120Ω |
| bus-off | 错误计数超限 | 看 TEC/REC、复位恢复 |
| 完全不通 | 波特率不匹配 | 核对所有节点波特率 |
| 接收不到 | 过滤器挡住 | 用"全收"掩码排除 |
| 波形异常 | 终端电阻/线缆 | 示波器看 CAN_H/CAN_L |

---

## 思考题

1. CAN 总线两端为什么各要接一个 120Ω 终端电阻？
2. CAN 和 CAN-FD 最大的两个区别是什么？
3. 验收过滤器的作用是什么？不用它行不行？
4. 自环模式有什么用途？
5. ACK error 通常意味着什么？

<details>
<summary>参考答案（点击展开）</summary>

1. 120Ω 终端电阻用于阻抗匹配，防止高速信号在总线末端反射造成波形畸变，保证通信可靠。两端各一个，形成 60Ω 差分阻抗。
2. CAN-FD 数据最长 64 字节（CAN 2.0 为 8 字节），且数据段波特率更高（最高约 5 Mbit/s），仲裁段仍较低速。
3. 过滤器在硬件层筛选接收 ID，减轻 CPU 负担、防止无关帧挤占缓冲区。不用也行（全收），但大流量下效率低。
4. 回环让发送直接进接收，无外部节点也能验证收发路径，是调试的快速手段。
5. ACK error 说明发送的帧没有节点确认——总线可能没有其它节点，或波特率/终端配置不对。

</details>
