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

**例**：F103 CAN 挂 APB1=36MHz，预分频=4，BS1=8，BS2=7：

```
波特率 = 36e6 / (4 × (1+8+7)) = 36e6 / (4×16) = 562500 bit/s
```

常用 500 kbit/s：预分频 4，BS1=8，BS2=7 → 36e6/(4×16)=562.5k（需调分频逼近）。常见配置见 CubeMX。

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

## 四、寄存器版发送/接收

### 4.1 发送（TME 邮箱）

```c
void CAN_Send(uint32_t id, uint8_t *data, uint8_t len)
{
    /* 找空邮箱（TME=发送邮箱空）*/
    while (!(CAN1->TSR & CAN_TSR_TME0)) { }   /* 等 TME0 */
    CAN1->sTxMailBox[0].TIR = id << 21;       /* 标准 ID */
    CAN1->sTxMailBox[0].TDLR = data[0] | (data[1]<<8) | (data[2]<<16) | (data[3]<<24);
    CAN1->sTxMailBox[0].TDHR = data[4] | (data[5]<<8) | (data[6]<<16) | (data[7]<<24);
    CAN1->sTxMailBox[0].TDTR = len & 0x0F;    /* 数据长度 */
    CAN1->sTxMailBox[0].TIR |= CAN_TI0R_TXRQ; /* 请求发送 */
}
```

### 4.2 接收（FIFO）

```c
void CAN_Receive(uint32_t *id, uint8_t *data)
{
    if (CAN1->RF0R & CAN_RF0R_FMP0) {         /* FIFO0 非空 */
        uint32_t rir = CAN1->sFIFOMailBox[0].RIR;
        *id = rir >> 21;
        uint32_t rdlr = CAN1->sFIFOMailBox[0].RDLR;
        uint32_t rdhr = CAN1->sFIFOMailBox[0].RDHR;
        data[0] = rdlr; data[1]=rdlr>>8; data[2]=rdlr>>16; data[3]=rdlr>>24;
        data[4] = rdhr; data[5]=rdhr>>8; data[6]=rdhr>>16; data[7]=rdhr>>24;
        CAN1->RF0R |= CAN_RF0R_RFOM0;         /* 释放 FIFO */
    }
}
```

### 4.3 HAL 版

```c
/* 配置：CAN_TxHeaderTypeDef / CAN_RxHeaderTypeDef */
CAN_TxHeaderTypeDef tx;
tx.IDE = CAN_ID_STD;
tx.StdId = 0x123;
tx.DLC = 8;
uint32_t mailbox;
HAL_CAN_AddTxMessage(&hcan, &tx, data, &mailbox);   /* 发送 */

CAN_RxHeaderTypeDef rx;
uint8_t rxd[8];
if (HAL_CAN_GetRxMessage(&hcan, CAN_RX_FIFO0, &rx, rxd) == HAL_OK) {
    /* 收到一帧，rx.StdId 是 ID，rxd 是数据 */
}
/* 需先 HAL_CAN_Start + 使能过滤器 + 接收中断（可选）*/
```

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
