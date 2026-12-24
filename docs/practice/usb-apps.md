---
title: USB 应用：HID 键鼠、自定义 HID 与 U 盘
outline: deep
---

# USB 应用：HID 键鼠、自定义 HID 与 U 盘

## 学习目标

读完本章，你应该能够：

- 在 CDC 虚拟串口之外，再掌握三类最常见的 USB 设备：**HID 键盘/鼠标**、**自定义 HID（免驱双向通信）**、**MSC 大容量存储（U 盘）**；
- 说清 HID 的**报告描述符**怎么读、报告格式怎么定、为什么键盘是 8 字节；
- 用 HAL（CubeMX 生成）在 5 分钟内做出一个"按一下键，电脑打出一个字母"的 USB 键盘；
- 知道**寄存器版**里 HID 到底多做了哪三件事（PMA 写缓冲、`EPnR` 的翻转语义、`CTR_TX` 清零），以及为什么寄存器版不该从零写枚举；
- 用 MSC 把 W25Q32 / SD 卡做成"拖进去一个文件"的 U 盘，并知道 F103 只有 20 KB RAM 时的缓冲区上限；
- 排查"设备管理器显示 Unknown Device""键盘打不出字""U 盘容量为 0""拷贝到一半卡死"等问题。

> 基础（D+/D-、上拉、枚举 8 步、CDC）见 [USB 外设](/peripherals/usb)。
> 本章不再重复 CDC 的收发，只在最后与 FatFS 联动时提它的坑。

---

## 一、先选类：CDC / HID / MSC / 自定义 HID

| 类 | 电脑端表现 | 需要驱动吗 | 典型用途 | 难度 |
|----|-----------|-----------|---------|------|
| **CDC** | 虚拟 COM 口 | Win10+ 免驱（老系统要 inf） | 日志、命令行、透传 | 低（CubeMX 生成） |
| **HID 键盘/鼠标** | 标准键鼠 | 全平台免驱 | 快捷宏键盘、旋钮、脚踏开关 | 低 |
| **MSC** | U 盘 | 全平台免驱 | 导出日志 CSV、拖拽升级固件 | 中（要写存储回调） |
| **自定义 HID（Vendor）** | 无 COM 口，HID 设备 | 免驱（hidapi / WebHID / `hid` 库） | 高速双向数据、免驱配置工具 | 中 |
| **DFU** | 升级设备 | Win 需 STM32CubeProgrammer 驱动 | 固件升级 | 中（见 [Bootloader](/practice/bootloader)） |

::: tip CDC 还是自定义 HID？
- **要打印文字、看日志** → CDC（电脑当串口用，最方便）。
- **要"敲键盘"或"拖鼠标"** → HID 键鼠。
- **要免驱双向传数据，但不想让电脑出现 COM 口**（比如网页 WebHID 直接读、或公司电脑禁装驱动）→ **自定义 HID**。代价是每包最多 64 字节（FS + 中断端点），要做分包。
:::

---

## 二、HID 的三样东西：描述符、报告、端点

HID 设备的本质是：**一份报告描述符（告诉主机"我发来的字节是什么含义"）+ 固定长度的报告（真的数据）+ 一个中断 IN 端点（主机每 1~10 ms 来取一次）**。

### 2.1 把描述符串起来看

F103 的 USB 设备由三份描述符组成，主机枚举时依次要：

```
设备描述符 (18 字节)       ← 我是谁：VID/PID、端点 0 最大包 64 字节
  └─ 配置描述符 (9 字节)   ← 我有 1 个接口、100 mA、总线供电
       ├─ 接口描述符 (9 字节)      ← 接口类 = 03 (HID)，子类 = 01 (boot)，协议 = 01 (键盘)
       ├─ HID 描述符 (9 字节)      ← HID 版本 1.11，报告描述符长度 63
       └─ 端点描述符 (7 字节)      ← 端点 1 IN，中断，8 字节，每 10 ms 轮询一次
报告描述符 (63 字节)       ← 8 个字节分别是什么（单独由 GET_DESCRIPTOR 取）
字符串描述符 (可选)        ← "Zevino"、"STM32 Macro Pad"、序列号
```

关键字段：

| 字段 | 键盘的值 | 含义 |
|------|---------|------|
| 设备 `idVendor / idProduct` | 自定义（如 `0x0483/0x5750` 之外随便用） | 决定 Windows 认成什么；用 ST 默认 VID 也完全能工作 |
| `bDeviceClass` | `0x00` | 类信息放在接口描述符里，不在这里声明 |
| `bMaxPacketSize0` | `0x40`（64） | 端点 0 的控制传输最大包 |
| 接口 `bInterfaceClass` | `0x03` | HID |
| 接口 `bInterfaceSubClass` | `0x01` | Boot Interface（BIOS 也能用，系统自带 `kbdhid` 驱动） |
| 接口 `bInterfaceProtocol` | `0x01` 键盘 / `0x02` 鼠标 | |
| 端点 `bEndpointAddress` | `0x81` | 端点 1，IN（bit7=1 表示进主机） |
| 端点 `bmAttributes` | `0x03` | 中断传输 |
| 端点 `wMaxPacketSize` | `0x0008` | 8 字节/次 |
| 端点 `bInterval` | `0x0A`（10） | 主机每 10 ms 来取一次 |

配置描述符的总长是 **34 字节**（9+9+9+7），HID 报告描述符 **63 字节** —— 这两个数字要与描述符里的长度字段一致，不一致就是"Unknown Device"。

### 2.2 键盘报告：8 个字节怎么排

```
byte0   修饰键位图：bit0 LCtrl  bit1 LShift  bit2 LAlt  bit3 LGUI
                  bit4 RCtrl  bit5 RShift  bit6 RAlt  bit7 RGUI
byte1   保留（恒 0）
byte2~7 同时按下的普通键（USB HID Usage ID），没按就填 0
```

**USB HID 键码（不是 ASCII！）**：

| 键 | 键码 | 键 | 键码 |
|----|------|----|------|
| `a`~`z` | `0x04`~`0x1D` | Enter | `0x28` |
| `1`~`9` | `0x1E`~`0x26` | Esc | `0x29` |
| `0` | `0x27` | Backspace | `0x2A` |
| Tab | `0x2B` | Space | `0x2C` |
| `-` `=` `[` `]` | `0x2D`~`0x30` | `\` `;` `'` | `0x31`~`0x34` |
| F1~F12 | `0x3A`~`0x45` | CapsLock | `0x39` |
| 方向 右/左/下/上 | `0x4F`/`0x50`/`0x51`/`0x52` | Delete | `0x4C` |

**"按键" = 发一次带键码的报告 + 再发一次全 0 的报告**。只发第一次，电脑会认为键一直按着（长按连发）或根本没收到释放。

### 2.3 鼠标报告：4 个字节

```
byte0  按键位图：bit0 左键  bit1 右键  bit2 中键
byte1  X 位移，有符号 -127..127
byte2  Y 位移，有符号 -127..127（正 = 向上，鼠标移动方向与屏幕坐标相反！）
byte3  滚轮，有符号 -127..127
```

鼠标是**相对位移**：每次报告"从上次到现在移了多少"，不移动时主机不来取（或取到 0）。所以鼠标必须**先发一个非 0 报告，再发一个 0 报告"归零"**，否则光标会一直朝一个方向跑。

### 2.4 报告描述符：用"项目"描述字节布局

报告描述符（Report Descriptor）是一串"短项"（1 字节前缀 + 0~4 字节数据）。不用背语法，看得懂就能改：

```
05 01        Usage Page (Generic Desktop)         总用途页：桌面设备
09 06        Usage (Keyboard)                     用途：键盘
A1 01        Collection (Application)             ── 开始一个集合
05 07          Usage Page (Key Codes)             键码页
19 E0          Usage Minimum (224)                ── 修饰键 0xE0..0xE7
29 E7          Usage Maximum (231)
15 00          Logical Minimum (0)
25 01          Logical Maximum (1)
75 01          Report Size (1)                    ── 每个位 1 bit
95 08          Report Count (8)                   ── 8 个 → byte0
81 02          Input (Data, Var, Abs)             输入：可变的位图
95 01          Report Count (1)
75 08          Report Size (8)
81 01          Input (Constant)                   ── 1 个填充字节 → byte1
95 05          Report Count (5)
75 01          Report Size (1)
05 08          Usage Page (LEDs)                  ── 5 个 LED 位 → 输出报告（CapsLock 灯等）
19 01          Usage Minimum (1)
29 05          Usage Maximum (5)
91 02          Output (Data, Var, Abs)            输出：主机发给键盘的点灯
95 01          Report Count (1)
75 03          Report Size (3)
91 01          Output (Constant)                  ── 3 位填充
95 06          Report Count (6)
75 08          Report Size (8)
15 00          Logical Minimum (0)
25 65          Logical Maximum (101)
05 07          Usage Page (Key Codes)
19 00          Usage Minimum (0)
29 65          Usage Maximum (101)
81 00          Input (Data, Array)                ── 6 个字节的键码数组 → byte2~7
C0           End Collection                      ── 结束集合
```

读懂这几行的规律：
- **`Report Size` × `Report Count` = 这一段占多少位**；按顺序拼起来就是报告字节。
- `Input (Const)` 是填充位；`Input (Array)` 是"每个值代表一个键码"的数组（最多同时 6 个普通键键码，6 键无冲）。
- `Output` 是**从主机发回设备**的（键盘 LED 状态，通过端点 1 的 OUT 或 EP0 SET_REPORT）。

**自定义 HID** 的描述符短得多（任何用法页 `0xFF00`）：

```c
/* 64 字节输入 + 64 字节输出，用法页 0xFF00（Vendor Defined） */
static uint8_t custom_hid_report_desc[] = {
    0x06, 0x00, 0xFF,        /* Usage Page (Vendor Defined 0xFF00) */
    0x09, 0x01,              /* Usage (0x01) */
    0xA1, 0x01,              /* Collection (Application) */
    0x09, 0x02,              /*   Usage (0x02) */
    0x15, 0x00,              /*   Logical Min 0 */
    0x26, 0xFF, 0x00,        /*   Logical Max 255 */
    0x75, 0x08,              /*   Report Size 8 */
    0x95, 0x40,              /*   Report Count 64 */
    0x81, 0x02,              /*   Input (Data,Var,Abs) → 64 字节 IN */
    0x09, 0x03,              /*   Usage (0x03) */
    0x91, 0x02,              /*   Output (Data,Var,Abs) → 64 字节 OUT */
    0xC0                     /* End Collection */
};
/* 长度 = 23 字节；对应报告长度都是 64 */
```

---

## 三、代码实战：USB 键盘（HID）

### 3.1 先看 HAL 路线：CubeMX 四步 + 两行代码

1. **Clock**：让 USB 时钟 = 48 MHz。F103 是 PLL 72 MHz + `USBPRE = ÷1.5`（`RCC->CFGR` bit22 = 0）→ 48 MHz。**这一步错了后面全白干**（见 [USB 外设 · 时钟](/peripherals/usb)）。
2. **USB (FS)** → `Device_Only`；**Middleware → USB_DEVICE** → Class = `Custom Human Interface Device`（选 HID）。
3. `usbd_hid.c` 里把 `hid_report_desc` 和 `HID_MOUSE_REPORT_DESC_SIZE` 之类换成键盘的 63 字节描述符；`hid_conf` 里填 `bcdHID`、接口子类协议；`usbd_hid.h` 改 `HID_EPIN_SIZE`、`HID_IN_PACKET`（8）。
4. 生成代码后在 `main()` 里发报告。

::: code-group

```c [HAL 版 · F103（CubeMX 生成）]
/* ==== 1. 报告描述符：把 CubeMX 生成 usbd_hid.c 里的默认鼠标描述符整段替换 ==== */
__ALIGN_BEGIN static uint8_t HID_KEYBOARD_ReportDesc[63] __ALIGN_END =
{
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01,       /* Usage Page (Generic Desktop), Usage (Keyboard), Collection */
    0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7,       /*   Usage Page (Key Codes), Usage Min 224, Usage Max 231 */
    0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02,   /*   8 x 1 bit → byte0 修饰键 */
    0x95, 0x01, 0x75, 0x08, 0x81, 0x01,       /*   1 x 8 bit 填充 → byte1 */
    0x95, 0x05, 0x75, 0x01, 0x05, 0x08, 0x19, 0x01, 0x29, 0x05, 0x91, 0x02,  /* LED 输出 */
    0x95, 0x01, 0x75, 0x03, 0x91, 0x01,       /*   3 bit 填充 */
    0x95, 0x06, 0x75, 0x08, 0x15, 0x00, 0x25, 0x65, 0x05, 0x07, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00,
    /*   6 x 8 bit 键码数组 → byte2~7 */
    0xC0
};
/* 注意：Windows 的 HID 驱动较严格，未使用的位（填充/保留）必须由 Input(Constant) 或数组最大值覆盖；
 * 上面这 63 字节与 ST 的 HID_Standalone 例程一致，是经过验证的。 */

/* ==== 2. 改三个宏/常量（usbd_hid.h） ==== */
#define HID_EPIN_SIZE           0x08
#define HID_KEYBOARD_REPORT_DESC_SIZE 63

/* ==== 3. 发送报告：8 字节 = {修饰键, 0, 键1..键6} ==== */
extern USBD_HandleTypeDef hUsbDeviceFS;

static int8_t hid_tx_busy;                     /* 由 CDC_TransmitCplt 式的回调清零（见下） */

int usb_kbd_send(const uint8_t rep[8])
{
    if (hid_tx_busy) return -1;                /* 上一包还没被主机取走 */
    if (USBD_HID_SendReport(&hUsbDeviceFS, (uint8_t *)rep, 8) != USBD_OK) return -2;
    hid_tx_busy = 1;
    return 0;
}

/* 在 usbd_hid.c 的 HID_EPIN_Cplt 回调里清零（CubeMX 模板里是 USBD_HID_DataIn）：
static int8_t USBD_HID_DataIn(USBD_HandleTypeDef *pdev, uint8_t epnum)
{ hid_tx_busy = 0; return USBD_OK; }
*/

/* ==== 4. 按一下键 = 发键码 + 发 0（释放） ==== */
void usb_kbd_tap(uint8_t keycode, uint8_t modifier)
{
    uint8_t rep[8] = { modifier, 0, keycode, 0, 0, 0, 0, 0 };
    uint32_t t0 = HAL_GetTick();
    while (usb_kbd_send(rep) != 0) { if (HAL_GetTick() - t0 > 20) return; }   /* 等上一包发完 */
    HAL_Delay(10);                              /* 主机的轮询间隔是 10 ms */
    uint8_t rel[8] = { 0 };
    while (usb_kbd_send(rel) != 0) { if (HAL_GetTick() - t0 > 50) return; }
}

/* ==== 5. main() 里： ==== */
int main(void)
{
    HAL_Init();
    SystemClock_Config();        /* 必须让 USB 得到 48 MHz */
    MX_GPIO_Init();
    MX_USB_DEVICE_Init();        /* 里面调 USBD_Start，但 F103C8 还要外部 1.5k 上拉 */
    while (1) {
        if (KEY_Read()) {        /* PA0 按下 */
            usb_kbd_tap(0x04, 0x00);           /* 敲一个 'a' */
            while (KEY_Read()) { }             /* 等松开，别连发 */
        }
    }
}
```

```c [寄存器版 · F103（HID 层 + PMA）]
/* 寄存器版只写"HID 侧"：报告描述符、EP1 IN 的 PMA 缓冲与发送。
 * 枚举（EP0 的 SETUP/DATA/STATUS 状态机：GET_DESCRIPTOR / SET_ADDRESS /
 * SET_CONFIGURATION / GET_REPORT / SET_IDLE / SET_REPORT）有 90% 的代码量，
 * 必须由 ST 的 usbd_core 或 CubeMX 生成的 HAL 完成 —— 不要手写。 */

#include "stm32f1xx.h"

static volatile uint8_t usb_kbd_tx_done;       /* 中断里置 1：EP1 IN 发完了 */

/* Keil 的 __ALIGN_BEGIN/__ALIGN_END 在 CMSIS 头里是 __attribute__((aligned(4)))，GCC 下自己定义 */
#ifndef __ALIGN_BEGIN
#define __ALIGN_BEGIN
#define __ALIGN_END __attribute__((aligned(4)))
#endif
static uint8_t HID_KEYBOARD_ReportDesc[63] __ALIGN_END = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01,
    0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7,
    0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
    0x95, 0x01, 0x75, 0x08, 0x81, 0x01,
    0x95, 0x05, 0x75, 0x01, 0x05, 0x08, 0x19, 0x01, 0x29, 0x05, 0x91, 0x02,
    0x95, 0x01, 0x75, 0x03, 0x91, 0x01,
    0x95, 0x06, 0x75, 0x08, 0x15, 0x00, 0x25, 0x65, 0x05, 0x07, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00,
    0xC0
};

/* ---- 1. PMA：只能用 16 位访问，地址相对 0x4000_6000 算偏移 ---- */
static void pma_write(uint16_t off, const uint8_t *buf, uint16_t len)
{
    __IO uint16_t *p = (__IO uint16_t *)(USB_PMAADDR + off);
    for (uint16_t i = 0; i < len; i += 2) {
        uint16_t v = buf[i];
        if (i + 1 < len) v |= (uint16_t)buf[i + 1] << 8;
        *p++ = v;
    }
}

/* ---- 2. EP1R 的 STAT_TX 是"翻转"字段（RM0008 §23.4.2）：
 *    写入位 = 旧值 XOR 目标值；STAT_RX / DTOG 写 0 保持不变；
 *    CTR_RX / CTR_TX 是写 0 清除，所以写 1 = 不清。 ---- */
static void ep1_set_tx_stat(uint16_t stat)   /* 0x00 DIS, 0x20 NAK, 0x30 VALID, 0x10 STALL */
{
    uint16_t ep  = USB->EP1R;
    uint16_t out = 0x8080U | (ep & 0x070FU) | ((uint16_t)((ep ^ stat) & 0x0030U));
    USB->EP1R = out;
}

/* ---- 3. 发 8 字节报告：写入 PMA → COUNT_TX = 8 → STAT_TX = VALID ---- */
int usb_kbd_send(const uint8_t rep[8])
{
    if (USB->EP1R & 0x0030U) return -1;          /* STAT_TX 不是 DIS：上一包还没发完 */
    if (USB->EP1R & 0x0080U) return -2;          /* CTR_TX 还没清（主机没取走） */

    uint16_t addr = *(volatile uint16_t *)(USB_PMAADDR + 0x08U);  /* EP1 描述符 ADDR_TX，单位 2 字节 */
    pma_write((uint16_t)(addr * 2U), rep, 8);                     /* 写进 PMA */
    *(volatile uint16_t *)(USB_PMAADDR + 0x0AU) = 8U;             /* COUNT_TX = 8 */

    ep1_set_tx_stat(0x30U);                       /* STAT_TX = VALID，等主机 IN 令牌 */
    return 0;
}

/* ---- 4. USB 低优先级中断里的最低要求（完整版由 HAL 的 HAL_PCD_IRQHandler 负责） ---- */
void USB_LP_CAN1_RX0_IRQHandler(void)
{
    uint16_t istr = USB->ISTR;
    if (istr & USB_ISTR_CTR) {                    /* 有端点完成传输 */
        uint8_t ep = (uint8_t)(istr & USB_ISTR_EP_ID);
        if (ep == 1U) {
            if (USB->EP1R & USB_EP_CTR_TX) {      /* EP1 IN 发完了 */
                USB->EP1R &= (uint16_t)~USB_EP_CTR_TX;   /* 写 0 清 CTR_TX */
                ep1_set_tx_stat(0x00U);           /* STAT_TX = DIS */
                usb_kbd_tx_done = 1;
            }
            if (USB->EP1R & USB_EP_CTR_RX) {      /* EP1 OUT（LED 状态报告） */
                USB->EP1R &= (uint16_t)~USB_EP_CTR_RX;
            }
        }
    }
}

/* ---- 5. 时钟：USB 要 48 MHz ---- */
void usb_clock_init(void)
{
    RCC->CR |= RCC_CR_HSEON;
    while (!(RCC->CR & RCC_CR_HSERDY)) { }
    FLASH->ACR = FLASH_ACR_PRFTBE | FLASH_ACR_LATENCY_2;
    RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_PLLMULL) | RCC_CFGR_PLLMULL9 | RCC_CFGR_PLLSRC_HSE;
    /* USBPRE = 0 → PLL 输出 ÷1.5：72 MHz / 1.5 = 48 MHz ✔（bit22=0 是复位默认） */
    RCC->CFGR &= ~RCC_CFGR_USBPRE;
    RCC->CR |= RCC_CR_PLLON;
    while (!(RCC->CR & RCC_CR_PLLRDY)) { }
    RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_SW) | RCC_CFGR_SW_PLL;
    while ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_PLL) { }
    RCC->APB1ENR |= RCC_APB1ENR_USBEN;
    USB->CNTR &= (uint16_t)~(USB_CNTR_FRES | USB_CNTR_PDWN);   /* 退出掉电 */
    delay_ms(2);
    USB->CNTR |= USB_CNTR_FRES;                 /* 强制 USB 复位 */
    USB->ISTR = 0;                              /* 清全部标志 */
    USB->CNTR &= (uint16_t)~USB_CNTR_FRES;      /* 释放复位 */
    USB->CNTR = USB_CNTR_CTRM | USB_CNTR_RESETM; /* 使能传输完成 + 复位中断 */
}
```

:::

::: warning 寄存器版里的三个"和普通外设不一样"
1. **PMA 不是普通内存**：只能 16 位访问（`uint16_t *`），8 位写会丢数据或写错；地址在 `USB_PMAADDR`（`0x4000_6000`）起。
2. **`EPnR` 的 STAT/DTOG 是翻转语义**：`ep1_set_tx_stat()` 里 `(ep ^ stat) & 0x30` 才是正确的写法；`USB->EP1R = (USB->EP1R & ~0x30) | 0x30` 这种普通"清位再置位"在端点已 VALID 时会把状态打成 DIS。
3. **`CTR_TX`/`CTR_RX` 写 0 才清零**：整个端点寄存器的读改写如果写成 `old & ~CTR_TX` 是没问题的，但写成 `old ^ CTR_TX` 会误清另一位。保险写法：写 `0x8080` 让这两位保持 1，或直接 `&= ~USB_EP_CTR_TX`。
:::

### 3.2 从"HID 键盘"到"鼠标"只改三处

| 改动 | 键盘 | 鼠标 |
|------|------|------|
| 报告描述符 | 63 字节键盘描述符 | 50 字节鼠标描述符（ST 默认就是它） |
| 接口子类 / 协议 | `01 / 01` | `01 / 02` |
| 报告长度 | 8 | 4（按键、X、Y、滚轮） |
| 报告内容 | `{mod, 0, keys[6]}` | `{btn, dx, dy, wheel}`，符号为 `int8_t` |

```c
static void usb_mouse_move(int8_t dx, int8_t dy)
{
    uint8_t rep[4] = { 0, (uint8_t)dx, (uint8_t)dy, 0 };
    usb_mouse_send(rep);
    delay_ms(10);
    memset(rep, 0, sizeof(rep));     /* ★ 必须发 0 报告归零，否则光标一直跑 */
    usb_mouse_send(rep);
}
```

---

## 四、自定义 HID：免驱的"高速"双向通道

如果项目的电脑端是用 **WebHID / hidapi / Python `hid`** 写的工具，而不是串口助手，自定义 HID 比 CDC 更省事：Windows/Linux/macOS/Android/Chrome 全免驱，不用装 `.inf`。

```c
/* hid_custom.c —— CubeMX 选 HID 后改这几个： */
/* 1) 用 2.2 节那份 23 字节的 vendor 描述符，长度宏改成 23
 * 2) usbd_hid.h：HID_EPIN_SIZE = 64；若有 OUT 端点，改一下 bInterval 与 wMaxPacketSize
 * 3) 主机→设备 64 字节：CubeMX 默认只配 IN 端点，自定义 HID 通常要 OUT 端点（EP1 OUT）
 *    在 usbd_hid.c 的 HID_Init 里增加：USBD_LL_OpenEP(pdev, 0x01, USBD_EP_TYPE_INTR, 64);
 *    并在 HID_Setup 里对 SET_REPORT 回复 USBD_OK。 */

/* 设备→主机：最多 64 字节/包，主机每 1 ms 来取一次（bInterval=1） */
int custom_hid_send(const uint8_t *data, uint16_t len)
{
    uint8_t pkt[64] = { 0 };
    if (len > 64) len = 64;                  /* 超长要自己分包 */
    memcpy(pkt, data, len);
    return USBD_HID_SendReport(&hUsbDeviceFS, pkt, 64) == USBD_OK ? 0 : -1;
}
```

| 选它/不选它的理由 | 自定义 HID | CDC |
|-----------------|-----------|-----|
| 免驱 | ✅ 所有系统、WebHID 也支持 | Win10+ 免驱，Win7 要 inf |
| 吞吐 | ⚠️ 64 字节/ms ≈ **64 KB/s 上限**（ST 的 `bInterval`） | ✅ 12 Mbit/s 可用到 ~700 KB/s |
| 电脑端 | 要写 hidapi/WebHID 脚本 | 串口助手直接看 |
| 包边界 | ✅ 天然按包（64 字节一包） | ❌ 字节流，要自己做帧 |
| 典型客户 | 网页配置工具、免驱工装 | 日志、终端、透传 |

::: tip 包边界是自定义 HID 被低估的优点
CDC 是字节流：电脑一次 `write` 几十字节，设备可能分几包收到，必须像 [完整项目](/practice/full-project) 那样做"帧头 + 长度 + CRC"的协议。自定义 HID 的 64 字节报告是**消息边界天然保留**的，一个报告一帧，小包协议简单很多。
:::

---

## 五、MSC：把 W25Q32 或 SD 卡做成 U 盘

MSC（Mass Storage Class）在 F103 上**没有寄存器版**（SCSI 命令集 + CBW/CSW + Bulk-Only 传输协议，手写要上千行）；正路是 CubeMX 的 **USB_DEVICE + MSC 中间件**，你只实现"存储读写回调"。ST 生成的 `usbd_storage_if.c` 已经写好骨架：

```c
/* usbd_storage_if.c —— ST 生成的骨架里你只需要改这几个函数 */
#define STORAGE_BLK_NBR       (1024 * 1024 * 4 / 512)   /* W25Q32 4 MB = 8192 块 */
#define STORAGE_BLK_SIZ       512                        /* 块大小固定 512 */
#define STORAGE_READ_ONLY     0

int8_t STORAGE_Init_FS(uint8_t lun)
{
    return (w25q_init() == 0) ? USBD_OK : USBD_FAIL;
}

int8_t STORAGE_GetCapacity_FS(uint8_t lun, uint32_t *block_num, uint16_t *block_size)
{
    *block_num  = STORAGE_BLK_NBR;
    *block_size = STORAGE_BLK_SIZ;
    return USBD_OK;
}

int8_t STORAGE_IsReady_FS(uint8_t lun)
{
    return (w25q_is_present() && w25q_busy() == 0) ? USBD_OK : USBD_FAIL;   /* 忙时 FBUSY */
}

/* 读 blk_len 个 512 字节块，从逻辑块 blk_addr 开始 */
int8_t STORAGE_Read_FS(uint8_t lun, uint8_t *buf, uint32_t blk_addr, uint16_t blk_len)
{
    if (w25q_read(buf, blk_addr * 512U, (uint32_t)blk_len * 512U) != 0) return USBD_FAIL;
    return USBD_OK;
}

/* ★ 写：W25Q 要先擦扇区（4 KB = 8 块）再写；擦写期间 USB 会 NAK */
int8_t STORAGE_Write_FS(uint8_t lun, uint8_t *buf, uint32_t blk_addr, uint16_t blk_len)
{
    for (uint16_t i = 0; i < blk_len; i++) {
        uint32_t a = (blk_addr + i) * 512U;
        if (w25q_write_512(a, buf + i * 512U) != 0) return USBD_FAIL;  /* 内部处理 4K 扇区读改写 */
    }
    return USBD_OK;
}

/* 对 4 KB 扇区上只有 512 字节的改，必须先读-改-写整个 4 KB 扇区： */
int w25q_write_512(uint32_t addr, const uint8_t *data)
{
    uint8_t sec[4096];
    uint32_t base = addr & ~0xFFFU;                   /* 扇区对齐 */
    w25q_read(sec, base, 4096);                       /* 1. 整扇区读出来 */
    memcpy(sec + (addr - base), data, 512);           /* 2. 只改这 512 字节 */
    w25q_erase_4k(base);                              /* 3. 整扇区擦回 0xFF */
    return w25q_write(sec, base, 4096);               /* 4. 整扇区写回 */
}
```

**F103C8 上做 U 盘的现实约束**：

| 约束 | 数值 | 影响 |
|------|------|------|
| RAM | 20 KB | 扇区缓冲 `sec[4096]` 占 4 KB 还能接受；想加 8 KB 的文件缓存就不够 |
| Flash 当存储 | 64 KB | 最多 120 块（60 KB）U 盘，只适合"配置文件/小日志"，大文件请用 W25Q32/SD |
| FAT 格式化 | 主机来做 | 设备端不做伪造 MBR，Windows 首次插入会要求格式化（默认 FAT）——这是正常流程 |
| 写速度 | 4 KB 扇区读改写 + 64 KB 页编程 = ~2 ms 擦 + 0.7 ms 写（W25Q32 典型） | 拷 1 MB 要几秒，主机那边看到"进度条走走停停"是正常的 |

::: danger 别把 MSC 当"高速串口"用
Windows 对 U 盘的写是**带缓存延迟**的：你 `CopyFile` 完成时数据可能还在系统缓存里；直接拔线 → 文件系统损坏（FAT 断链、0 字节文件）。必须"安全弹出"，代码里要在 `STORAGE_Write_FS` 里保证每次写完都落盘（`w25q_busy()` 等到完成），并且 MSC 的 `bInterval` 处理要能给主机足够的 NAK 时间。
:::

---

## 六、系列差异：F103 → F407 → H743

| 项目 | F103 | F407 | H743 |
|------|------|------|------|
| USB 外设 | USB Device FS（2.0 全速 12 Mbit/s） | USB OTG FS + OTG HS | 1× OTG FS + 1× OTG HS/FS（HS 可跑 480 Mbit/s） |
| 内置 PHY | ✅ FS PHY（D+ 上拉仍需外部 1.5 kΩ） | OTG FS 内置 PHY；OTG HS 需外置 ULPI PHY（F723 等例外） | OTG FS 内置 PHY；OTG HS 需外置 ULPI PHY |
| D+ 上拉 | ❌ 外部 1.5 kΩ（Blue Pill 板上有） | OTG FS 内部有；HS 外部 | 外部 |
| 端点 FIFO | 固定 512 B PMA（共享、按端点硬分配） | OTG FS 共享 1.25 KB FIFO（动态分配） | 专用 FIFO（AXI 主口，数据搬运不经 CPU） |
| 最大包 | 64 B | 64 B (FS) / 512 B (HS) | 512 B (HS) |
| DMA | ❌ | 部分型号可选 | ✅ 自带 DMA |
| MSC 用内部 Flash | 20 KB RAM 紧张 | 192 KB RAM 从容 | 1 MB，但要配 MPU/Cache 一致性 |

::: warning 上 H7 之后多一步：Cache
H7 的 D-Cache 开着时，USB DMA 读 RAM 的缓冲可能读到旧数据。发出报告前对缓冲做 `SCB_CleanDCache_by_Addr()`；接收缓冲先 `SCB_InvalidateDCache_by_Addr()`；或按 [Cache/MPU](/core/cache-mpu) 把 USB 缓冲放到 Non-cacheable 区域。
:::

---

## 七、调试与排错

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| 设备管理器"未知 USB 设备 (设备描述符请求失败)" | D+ 上拉没有/时钟不是 48 MHz/描述符长度不符 | 量 D+ 是否有 3.3 V 上拉；`RCC->CFGR` 的 USBPRE 与 PLL；核对配置描述符 `wTotalLength=34`、HID 报告长度 `63` |
| 枚举成"USB 输入设备"但敲不出字 | 只发了按下报告没发释放；或者接口子类不是 Boot 键盘 / 报告描述符不是键盘 | 用 `USBPACKET`/Wireshark(usbmon) 抓：看有无 8 字节报告、是否两次；查 `bInterfaceSubClass=01, bInterfaceProtocol=01` |
| 一直"连上又断开" | USB 中断里处理太久、或供电不足 | USB 中断只搬数据不做重活；量 3.3 V 在枚举瞬间有无跌落 |
| HID 发送返回忙 | 上一包还没被主机取走 | 用 `DataIn` 回调清 busy，别在 1 ms 内连发；主机轮询是 10 ms |
| 鼠标光标朝一个方向跑 | 没发 0 报告归零；或发了一次 dx 后不断重发同一缓冲 | 每次移动 = 非 0 报告 + 0 报告 |
| 自定义 HID 设备打开失败 / 写不进去 | Windows 上 `idVendor/idProduct` 与 hidapi 里的 `VID/PID` 不匹配；或者报告描述符的 Output 报长度与 `WriteFile` 长度不一致 | 用 hidapi 的 `hid_enumerate` 列出设备；Windows 上每次写都要带 **1 字节 Report ID 前缀**（无 Report ID 时前缀填 0） |
| U 盘显示容量 0 / 要求格式化 | 没实现哪个回调返回了 FAIL、或者 `GetCapacity` 块数 × 块大小不对 | 在 `STORAGE_Init_FS` / `GetCapacity_FS` 里打断点或点灯，看有没有被调用 |
| 拷大文件卡死 | `STORAGE_Write_FS` 里擦扇区太慢导致主机超时；或读改写时缓冲区溢出 | 确认写入时间 < ~500 ms；`IsReady` 在忙时应返回 `USBD_FAIL` 让主机重试而不是阻塞等 |
| U 盘里的文件损坏 | 没安全弹出；扇区读改写覆盖到邻近块的更新数据 | 用"安全删除硬件"；验证 `w25q_write_512` 偏移计算 |

---

## 思考题

1. 键盘报告为什么必须是 8 字节，而不是 1 个字节的 ASCII？USB HID 报告里的 `a` 和 ASCII 的 `a` 分别是多少？
2. 为什么"敲一个 a"要发两次报告？只发一次会出现什么现象？
3. 鼠标的 Y 位移为什么正方向向上？如果 Y 发 `+50`，屏幕光标往哪走？
4. 寄存器版里 `ep1_set_tx_stat()` 的 `(ep ^ stat) & 0x30` 为什么不能用 `(ep & ~0x30) | stat` 代替？
5. 同样是"免驱"，什么时候该用自定义 HID 而不是 CDC？它最大的上限是多少？
6. 把 W25Q32 做成 U 盘，为什么"写 512 字节"反而要读改写 4 KB 扇区？如果只是追加.log 文件，有没有更省事的做法？
7. F103 的 USB 时钟 48 MHz 是怎么从 72 MHz 主频来的？如果改成 PLL×8 = 64 MHz，USB 会怎样？

<details>
<summary>参考答案（点击展开）</summary>

1. HID 报告是**位图 + 键码数组**的固定结构：byte0 是修饰键（8 个 Ctrl/Shift/Alt/GUI 位），byte1 保留，byte2~7 是最多 6 个同时按下的键码。用一个字节存 ASCII 无法表达"Ctrl+C"这类组合键，也不符合 HID 规范。`a` 的 HID 键码是 `0x04`，ASCII 的 `a` 是 `0x61`，两者没有关系（HID 键码按键盘位置排列，`b`=0x05 … `z`=0x1D 是按美式键盘顺序编的，不是字母序号）。
2. 第一次报告让主机知道"这个键现在按下了"，触发按键事件；第二次全 0 报告让主机知道"松开了"。只发一次的话，主机认为键一直按着：会有自动连发（Windows 的重复延迟后重复字符），或者在使用"键码数组"语义时主机仍在等你发新报告，表现为卡键。
3. HID 鼠标以屏幕坐标系为基准：X 向右为正，**Y 向上为正**（滚动/移动方向与屏幕像素坐标相反，屏幕坐标向下为正）。所以 Y 发 `+50` 光标向**上**移动。
4. `EPnR` 的 STAT_TX 字段是**翻转（toggle）语义**：写入的 1 表示"翻转该位"，不是"置位"。普通写法 `(ep & ~0x30) | stat` 会被硬件解释成"对写入的位翻转"：若旧值=NAK(10)、你想要 VALID(11)，普通写法写入 11 → 10 XOR 11 = 01（保留值），状态错乱。必须写"旧值 XOR 目标值"。ST 的 USB 库也是这么做的。另外 `CTR_RX/CTR_TX` 是写 0 清除，所以整字写入时要给这两位写 1。
5. 当电脑端要用**带包边界的、免驱的、可被网页（WebHID）或 hidapi 直接访问的**通道，并且数据量不大时选自定义 HID。上限：全速 USB 下中断端点最大 64 字节/包，`bInterval` 最小 1 ms（Windows 对中断端点的实际调度与 `bInterval` 有关），所以理论极限约 64 KB/s，实际在 20~50 KB/s；要更高速度用 CDC（~几百 KB/s）或 MSC/Bulk。
6. W25Q 的擦除粒度是**扇区 4 KB**，编程只能 1→0：没有擦除的位置无法把 0 写回 1。所以要改扇区里任意 512 字节的块，得把整扇区读出来、改掉那 512 字节、擦掉整个扇区、再把 4 KB 写回。若只是追加日志，更省事的是把 U 盘做成**只读**（`STORAGE_READ_ONLY=1`，写回调直接返回 FAIL），数据照旧走原始的 SPI Flash 驱动按扇区追加；这样 Windows 只读不写，也不会有"安全弹出"问题。
7. F103 的 USB 时钟来自 PLL 输出经 `USBPRE` 分频：PLL 72 MHz、`USBPRE=0`（÷1.5）→ 48 MHz。若 PLL 改成 ×8 = 64 MHz，÷1.5 = 42.67 MHz，不是 48 MHz 的 USB 规范频率：设备枚举时主机同步失败，表现为主机不识别或反复掉线。要改主频必须同时保证 `SYSCLK/USB` 分频后恰为 48 MHz（例如 F103 用 HSE 8 MHz × 9 或 × 6 加其他组合），否则 USB 不可用。

</details>
