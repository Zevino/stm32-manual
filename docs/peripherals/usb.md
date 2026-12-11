---
title: USB 外设
outline: deep
---

# USB 外设

## 学习目标

读完本章，你应该能够：

- 解释 USB 的 D+/D- 差分与上拉识别全速/低速；
- 说出 STM32 各系列的 USB 分类（Device vs OTG）；
- 了解枚举（Enumeration）流程；
- 实现 USB 虚拟串口（CDC）CDC 虚拟串口；
- 排查枚举失败、Unknown Device 等问题。

---

## 一、USB 基础

USB 是**主从结构**（Host/Device）：主机（PC）枚举并控制设备。

### 1.1 D+/D- 与速度识别

- USB 用 **D+ / D- 两根差分线**传输；
- 设备通过**上拉电阻**告诉主机自己的速度：
  - **全速（Full Speed, 12 Mbit/s）**：D+ 上拉；
  - **低速（Low Speed, 1.5 Mbit/s）**：D- 上拉；
  - **高速（High Speed, 480 Mbit/s）**：需额外协商。

### 1.2 枚举流程（8 步概览）

```
1. 设备插入，D+ 被拉高
2. 主机复位总线（SE0）
3. 主机发 SETUP → 设备描述符请求
4. 设备响应设备描述符（VID/PID/类型…）
5. 主机设地址
6. 主机请求配置描述符（含接口、端点）
7. 主机配置设备（Set Configuration）
8. 设备进入工作状态，端点就绪
```

任一环节出错 → 枚举失败（Windows 报 "Unknown Device"）。

---

## 二、STM32 各系列 USB 差异

| 系列 | USB 类型 | 说明 |
|------|---------|------|
| **F103C8** | USB Device（2.0 FS） | **需外部 1.5k 上拉电阻**（"假 USB"） |
| **F103CB** | USB Device | 内部集成上拉（真 USB） |
| **F407** | USB OTG FS + HS | OTG 可作主机/设备 |
| **H743** | USB OTG HS | 高速 + 外部 PHY |

::: warning F103C8 的"假 USB"坑
很多 Blue Pill 用的 **F103C8 没有内部 D+ 上拉**，USB 设备枚举需要你在板子上**外部加一个 1.5k 上拉到 3.3V**（且常由 PA12 控制）。不加上拉 → 主机识别不到或枚举失败。F103CB 才有内置上拉。
:::

### 2.1 F103 的 SIE 与 PMA

F103 的 USB 有专用 **SIE**（串行接口引擎）和 **PMA**（Packet Memory Area）缓冲区：

- **PMA** 是 512 字节的专用 RAM，收发数据包放在这里；
- PMA 地址**不连续**（每个端点按特定偏移排布），配置时容易踩坑。

---

## 三、描述符

USB 设备用**描述符**（Descriptor）描述自身：

| 描述符 | 内容 |
|--------|------|
| 设备描述符 | VID、PID、设备类型、端点数 |
| 配置描述符 | 配置、电流、接口数量 |
| 接口描述符 | 接口功能、端点数 |
| 端点描述符 | 端点地址、传输类型 |
| 字符串描述符 | 厂商/产品名等 |

CubeMX 自动生成这些，一般不用手写。

---

## 四、USB 虚拟串口（CDC）

把 STM32 做成"USB 转串口"（虚拟 COM 口），PC 直接当串口用，无需 USB-TTL 芯片。

### 4.1 CubeMX 配置步骤

1. 选 USB（Device）外设；
2. USB Device Class 选 **Communication Device Class（Virtual Port COM）**；
3. 配置时钟（USB 需 48 MHz 时钟源，F103 用 PLL Q 出 48M）；
4. 生成代码。

### 4.2 发送 / 接收

```c
/* 发送数据到 PC（CDC）*/
uint8_t buf[] = "Hello USB\r\n";
USBD_CDC_SetTxBuffer(&hUsbDeviceFS, buf, sizeof(buf)-1);
USBD_CDC_TransmitPacket(&hUsbDeviceFS);

/* 接收（PC → STM32）：数据到达回调 */
/* 在 USBD_CDC_ReceivePacket 里读收数据 */
static int8_t CDC_Receive_FS(uint8_t *pbuf, uint32_t *Len)
{
    /* 处理 pbuf[0..Len-1] 收到的数据 */
    /* 然后再次使能接收：USBD_CDC_ReceivePacket(&hUsbDeviceFS); */
    return (USBD_OK);
}
```

::: warning 每次接收后要重新使能
CDC 接收是一次性的，回调里**必须再次调用接收使能**，否则只收一次后续就收不到。
:::

---

## 五、DFU 模式

USB 还常用于 **DFU（Device Firmware Upgrade）**：通过 USB 给芯片升级固件。

- F103：设置 **BOOT0 = 1** 上电，从系统引导（System memory）启动，进入 USB DFU/串口 ISP 模式；
- 用 STM32CubeProgrammer / 串口工具刷写。

---

## 六、调试与排错

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| Windows 显示 Unknown Device | F103C8 无上拉电阻 | 加 1.5k D+ 上拉 |
| | 描述符长度/格式错 | 核对描述符（CubeMX 生成） |
| 枚举失败（Address/Config 错） | 端点/缓冲区配置错 | 查 PMA 偏移、端点地址 |
| 枚举成功但无法通信 | 端点收发不匹配 | 检查 SetTx/SetRx 缓冲 |
| USB 无响应 | 时钟没配 48MHz | 确认 USB 48MHz 时钟源 |
| 只收一次 | 没重新使能接收 | 回调里再次 USBD_CDC_ReceivePacket |

---

## 思考题

1. F103C8 和 F103CB 在 USB 上的差别是什么？
2. USB 全速和低速是怎么区分出来的？
3. 枚举失败最常见的原因是什么？
4. CDC 虚拟串口相比真实 UART 有什么优点/缺点？
5. 进入 DFU 模式要怎么做？

<details>
<summary>参考答案（点击展开）</summary>

1. F103C8 需外部 1.5k D+ 上拉（"假 USB"），F103CB 内置上拉，可直接枚举。
2. 通过 D+ 或 D- 的上拉电阻判断：D+ 上拉 = 全速，D- 上拉 = 低速。
3. 最常见是：缺上拉电阻（C8）、描述符错误、时钟未配 48MHz、端点/缓冲区配置错。
4. 优点：无需额外 USB-TTL 芯片、速率高；缺点：占用 USB 端点、需主机驱动枚举，不适用所有场合。
5. F103 设 BOOT0=1 上电，进入系统引导的 USB DFU/串口 ISP 模式，用 CubeProgrammer 刷写。

</details>
