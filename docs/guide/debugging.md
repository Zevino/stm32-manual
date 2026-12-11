---
title: 下载、调试与烧录
outline: deep
---

# 下载、调试与烧录

## 学习目标

读完本章，你应该能够：

- 区分 SWD 与 JTAG 及各自引脚；
- 正确接线 ST-Link；
- 用 Keil 断点、Watch、Memory、Peripherals 窗口调试；
- 用 ITM/SWO 输出 printf；
- 理解 BOOT 引脚与三种启动模式；
- 处理读保护 RDP 与量产烧录。

---

## 一、SWD vs JTAG

两种调试/烧录接口：

| 接口 | 引脚数 | 速度 | 说明 |
|------|--------|------|------|
| **JTAG** | 5+ | 中 | 传统，支持边界扫描 |
| **SWD** | 2（+复位+地） | 快 | STM32 常用，引脚少 |

**SWD 引脚**：

- **SWDIO**（串行数据）→ 芯片 PA13；
- **SWCLK**（串行时钟）→ 芯片 PA14。

::: warning PA13/PA14 被占
SWD 用的 PA13/PA14 若被程序设成普通 GPIO，调试器就连接不上。救回方法见 [调试技巧](/practice/debug-skills)。
:::

## 二、ST-Link 接线

```
ST-Link        STM32
  SWDIO  ────►  PA13 (SWDIO)
  SWCLK  ────►  PA14 (SWCLK)
  GND    ────►  GND
  3.3V   ────►  VDD（可选）
```

- 部分板子 SWDIO/SWCLK 上已接上拉/下拉，直连即可；
- 供电：ST-Link 的 3.3V 只给低功耗目标板，别用 ST-Link 带大电流负载。

## 三、Keil 调试功能

### 3.1 断点

- 在源码行左侧点设/撤断点；程序执行到断点暂停；
- 条件断点：右键断点设条件，命中才停；
- 数据断点：监视变量写入/读取变化。

### 3.2 Watch / Memory 窗口

- **Watch 窗口**：查看变量值，可改（表达式求值）；
- **Memory 窗口**：直接查看寄存器/内存地址的字节，`0x4001080C` 看 GPIOA ODR。

### 3.3 Peripherals 窗口

Keil 提供外设寄存器的图形化查看：选择 GPIOC，直接看各引脚模式、ODR/IDR 实时值。排查 GPIO 配置是否正确非常直观。

### 3.4 ITM/SWO printf

用 SWO 引脚做 printf 到调试器（不占 UART）：

1. 调试配置启用 **Serial Wire Viewer / ITM**；
2. 使能 ITM 端口；
3. 用 ITM_SendChar 或重定向 fputc 到 ITM。

```c
/* 重定向 fputc 到 ITM（SWO printf）*/
int fputc(int ch, FILE *f)
{
    ITM_SendChar((uint8_t)ch);
    return ch;
}
```

## 四、OpenOCD / GDB 命令行调试

进阶用户可用命令行：

```bash
openocd -f interface/stlink.cfg -f target/stm32f1x.cfg
# 另一终端：
gdb-multiarch out/stm32.elf
(gdb) target remote :3333
(gdb) load          # 烧录
(gdb) b main        # 断点
(gdb) continue
```

## 五、BOOT 引脚与启动模式

F103 的两个 BOOT 引脚（BOOT0、BOOT1）决定上电从哪启动：

| BOOT0 | BOOT1 | 启动区域 |
|-------|-------|---------|
| 0 | 任意 | 主 Flash（跑你的程序） |
| 1 | 0 | 系统引导（System memory，串口 ISP） |
| 1 | 1 | SRAM（调试用） |

::: warning BOOT0=1 的用途
BOOT0=1 上电进入系统引导，可配合串口 ISP 全擦救砖。平时必须 BOOT0=0 才能跑主 Flash 里的程序。
:::

## 六、读保护 RDP 与量产烧录

- **RDP（Read Protection）**：防止固件被读出。CubeProgrammer 可设置保护级别；
- 设了高保护级别后，改回低级别会**触发全擦**（数据丢失）；
- 量产：用 STM32CubeProgrammer 的批量烧录，或产线用烧录器（J-Link 等）。

## 七、调试与排错

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| 连接不上 | SWD 被占/供电/接线 | BOOT0 救回、查接线 |
| 下载报错 | 驱动/Pack 版本 | 重装驱动、查 Pack |
| 连上但下不了 | 读保护 | CubeProgrammer 解除 |
| printf 不显示 | ITM 没使能/SWO 引脚 | 检查调试配置 |
| 程序停在断点外 | 断点条件/优化 | 用 volatile、调优化等级 |

---

## 思考题

1. SWD 比 JTAG 好在哪？
2. BOOT0=1 上电会怎么样？
3. RDP 保护有什么代价？
4. 怎么用 ITM printf 而不占串口？

<details>
<summary>参考答案（点击展开）</summary>

1. 引脚少（只需 2 根）、速度快，占用资源少，是 STM32 首选。
2. BOOT0=1 上电进入系统引导（ISP），不跑主 Flash 程序，可用来串口全擦救砖；平时要 BOOT0=0。
3. 保护固件免被读出，但升级保护级别/降级会触发全擦，数据丢失，需谨慎。
4. 用 SWO 的 ITM 通道，调试配置使能后，fputc 重定向到 ITM_SendChar，不经 UART。

</details>
