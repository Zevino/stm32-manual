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

### 4.2 发送 / 接收（HAL 版完整例程）

```c
/* ---- 发送 ---- */
uint8_t buf[] = "Hello USB\r\n";
USBD_CDC_SetTxBuffer(&hUsbDeviceFS, buf, sizeof(buf)-1);
USBD_CDC_TransmitPacket(&hUsbDeviceFS);

/* ---- 接收：数据到达时回调（在 usbd_cdc_if.c 里）---- */
static uint8_t  Rx_buffer[CDC_RX_BUFFER_SIZE];   /* ST 模板已提供 */
static uint8_t  usb_rx_ring[256];
static volatile uint16_t usb_head = 0, usb_tail = 0;

static int8_t CDC_Receive_FS(uint8_t *pbuf, uint32_t *Len)
{
    /* 把收到的数据搬进自己的环形缓冲区，避免在 USB 中断里做重活 */
    for (uint32_t i = 0; i < *Len; i++) {
        uint16_t next = (usb_head + 1) % sizeof(usb_rx_ring);
        if (next != usb_tail) {
            usb_rx_ring[usb_head] = pbuf[i];
            usb_head = next;
        }
    }
    /* 关键：必须再次挂起接收，否则只收一次 */
    USBD_CDC_ReceivePacket(&hUsbDeviceFS);
    return USBD_OK;
}

/* 主循环里取数据 */
int usb_rx_pop(void)
{
    if (usb_head == usb_tail) return -1;
    uint8_t d = usb_rx_ring[usb_tail];
    usb_tail = (usb_tail + 1) % sizeof(usb_rx_ring);
    return d;
}
```

::: warning 每次接收后要重新使能
CDC 接收是一次性的，回调里**必须再次调用 `USBD_CDC_ReceivePacket()`**，否则只收一次后续就收不到。这是 USB CDC 第一大坑。

同理，**不要在 CDC 回调里做耗时处理**（它运行在 USB 中断上下文），只做搬运，处理交给主循环。
:::

### 4.3 发送防重入

`USBD_CDC_TransmitPacket` 在前一包没发完时不能重复调用，否则数据错乱。ST 模板用 `APP_Tx_Buffer` + 标志位管理：

```c
static volatile uint8_t tx_busy = 0;

int usb_cdc_send(const uint8_t *data, uint16_t len)
{
    if (tx_busy) return -1;                    /* 上一包还没发完 */
    USBD_CDC_SetTxBuffer(&hUsbDeviceFS, (uint8_t*)data, len);
    if (USBD_CDC_TransmitPacket(&hUsbDeviceFS) != USBD_OK) return -2;
    tx_busy = 1;
    return 0;
}

/* 发送完成回调（usbd_cdc_if.c 的 CDC_Transmit_FS 里由 CDC_TransmitCplt_FS 触发）*/
static int8_t CDC_TransmitCplt_FS(uint8_t *pbuf, uint32_t *Len, uint8_t epnum)
{
    tx_busy = 0;                               /* 可以发下一包了 */
    return USBD_OK;
}
```

### 4.4 底层原理：这些 HAL 调用到底做了什么

::: code-group

```text [USB CDC 数据路径]
应用调用 USBD_CDC_TransmitPacket()
   ↓
USBD_CDC 类层：把缓冲区地址/长度写入端点状态
   ↓
USB 驱动层（stm32_usb.c）：
   ① 计算 PMA 中该端点（EP2 TX）的缓冲区地址与块大小
   ② 把数据搬进 PMA
   ③ 设置 COUNT 字段（字节数）→ 通知 SIE 可以发送
   ④ 设置 EP_KIND / DATA_PTR
   ↓
SIE（串行接口引擎）自动完成位填充、CRC、握手
   ↓
主机 IN 令牌到来 → 数据发往 PC
   ↓
传输完成 → 触发中断 → CDC_TransmitCplt_FS 回调
```

```text [PMA 布局要点（F103，512 字节）]
PMA 地址不连续：每个缓冲区以 16 字节（半字）为单位分配
0x0C00 起为 PMA，双缓冲时地址按 16 字节步长排列

典型分配（CDC）：
  EP0   TX 缓冲  0x0C00 .. 0x0C3F
  EP0   RX 缓冲  0x0C40 .. 0x0C7F
  EP2   RX 缓冲  0x0C80 .. 0x0CBF
  EP2   TX 缓冲  0x0CC0 .. 0x0CFF
  EP3   TX 通知  0x0D00 .. 0x0D07

坑：缓冲区过大 → PMA 不够 → 端点初始化失败、枚举失败。
    CDC_RX/CDC_TX 缓冲区大小要按 PMA 剩余空间调整。
```

:::

### 4.5 HAL 调用 → 底层操作对照

| HAL/库调用 | 底层做了什么 |
|------------|-------------|
| `USBD_CDC_SetTxBuffer` | 记录缓冲区指针与长度到类层状态 |
| `USBD_CDC_TransmitPacket` | 数据写入 EP2 TX 的 PMA、置 COUNT、通知 SIE |
| `USBD_CDC_ReceivePacket` | 把 EP2 RX 的 PMA 重新挂起等待 OUT 数据 |
| `CDC_Receive_FS` 回调 | OUT 传输完成中断里被调用，`*Len` 为实际字节数 |
| `USBD_Start / Connect` | 使能 USB 时钟、拉 D+ 上拉（C8 需外部电阻） |
| `USBD_SUSPEND / Disconnect` | 关 D+ 上拉，主机认为设备拔出 |

---

## 五、完整可运行的 CDC 例程（思路串联）

```c
int main(void)
{
    HAL_Init();
    SystemClock_Config();      /* 必须保证 USB 有 48MHz：F103 PLL ×9 → SYSCLK 72M，
                                  USB 直接从 PLL 取（USBPRE 分频得 48MHz）*/
    MX_GPIO_Init();
    MX_USB_DEVICE_Init();      /* CubeMX 生成 */

    while (1) {
        int c;
        while ((c = usb_rx_pop()) >= 0) {
            /* 简单 echo：收到什么回什么 */
            uint8_t b = (uint8_t)c;
            usb_cdc_send(&b, 1);
        }
    }
}
```

::: tip 验证 USB 是否真的枚举成功
1. PC 设备管理器出现 "STM32 Virtual COM Port"（或 Unknown）；
2. 用串口工具打开该 COM 口，波特率任意（CDC 不依赖波特率）；
3. 敲字符应有回显。若设备管理器显示 Unknown Device，直接查上拉电阻与描述符。
:::

---

## 六、DFU 模式

USB 还常用于 **DFU（Device Firmware Upgrade）**：通过 USB 给芯片升级固件。

- F103：设置 **BOOT0 = 1** 上电，从系统引导（System memory）启动，进入 USB DFU/串口 ISP 模式；
- 用 STM32CubeProgrammer / 串口工具刷写；
- 详见 [内部 Flash 与 Option Bytes](/guide/flash-option-bytes)。

---

## 七、时钟：USB 的 48 MHz 硬性要求

USB 全速需要 **精确 48 MHz** 时钟。F103 的常见错误：

```
SYSCLK 72MHz ← PLL(HSE×9)
USB 时钟 = PLL 输出 / USBPRE
  USBPRE = /1 → 72MHz（错！）
  USBPRE = /1.5 → 48MHz（对，F103 支持 PLL×9 时的 1.5 分频）
```

::: danger PLL 参数一改，USB 就挂
为了让 USB 得到 48MHz，F103 的 PLL 倍频与 USBPRE 是**绑死的**。如果你把 SYSCLK 改成 64MHz（PLL×8）而没改 USB 分频，USB 频率不再准确 → 枚举失败或通信不稳。改主频时永远要重算 USB 时钟（见 [时钟系统](/core/clocks)）。
:::

---

## 八、调试与排错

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
