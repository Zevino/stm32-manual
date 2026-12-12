---
title: 调试技巧与常见坑
outline: deep
---

# 调试技巧与常见坑

## 学习目标

读完本章，你应该能够：

- 用 HardFault 定位出错函数与行号；
- 理解 volatile 与编译器优化陷阱；
- 识别并解决时序类、引脚类、电源类坑；
- 救回被占用 SWD / 变砖的芯片；
- 选择合适的调试输出手段（printf/ITM/SWO）。

---

## 一、HardFault 定位（最重要）

程序跑飞最常见的表现是进入 **HardFault_Handler**。定位步骤：

### 1.1 判断异常来自哪个栈

Cortex-M 有两个栈：**MSP**（主栈）和 **PSP**（进程栈，RTOS 任务用）。判断：

```
读 LR（链接寄存器）：
  LR 的 bit2 = 0 → 用 MSP
  LR 的 bit2 = 1 → 用 PSP
```

### 1.2 从栈里找 PC

异常入栈时会保存一组寄存器（xPSR, PC, LR, R12, R3, R2, R1, R0）。**PC** 是出错时的指令地址：

1. 暂停在 HardFault_Handler；
2. 读 `LR` 判断栈类型；
3. 找对应栈顶，**PC 在偏移 +24 字节处**（0 是 R0，8 是 PC）；
4. 用 PC 值去 **.map 文件**找函数名和偏移 → 定位行号。

```c
/* 简化的 HardFault 钩子（取 PC/SP 保存，方便调试）*/
void HardFault_Handler(void)
{
    __asm volatile("tst lr, #4 \n"
                   "ite eq \n"
                   "mrseq r0, msp \n"
                   "mrsne r0, psp \n");
    /* r0 = 栈指针，PC = r0+24 处 */
    fault_stack = (uint32_t*)r0;
    fault_pc = fault_stack[6];   /* PC */
    while (1) { }                /* 停住，看调试器 */
}
```

栈内布局（入栈顺序）与索引：

```
偏移  内容        fault_stack 索引
0     R0          [0]
4     R1          [1]
8     R2          [2]
12    R3          [3]
16    R12         [4]
20    LR          [5]
24    PC ★        [6]   ← 出错指令地址
28    xPSR        [7]
```

### 1.4 一个可复现的完整示例

用来练定位流程。故意制造数组越界写坏函数指针：

```c
/* demo_fault.c —— 故意出错的例子，用来练习 HardFault 定位 */
static uint32_t buf[4];
static volatile uint32_t g_idx = 4;      /* 越界索引 */

void sensor_read(void)
{
    buf[g_idx] = 0x12345678;             /* ❌ 写 buf[4]，越界，可能踩坏相邻数据 */
}

void HardFault_Handler(void)
{
    uint32_t *sp;
    __asm volatile("tst lr, #4 \n  ite eq \n  mrseq %0, msp \n  mrsne %0, psp"
                   : "=r"(sp));
    fault_pc = sp[6];                    /* 取回出错 PC */
    __BKPT(0);                           /* 停在这里，观察 fault_pc */
}
```

**定位演练过程**：

1. 暂停后看 `fault_pc`，假设读到 `0x080001D8`；
2. 在 `.map` 里搜索不超过 `0x080001D8` 的最大符号，假设找到 `0x080001AC sensor_read`；
3. 结论：出错在 `sensor_read` 内偏移 `0x2C`；
4. 用 addr2line 直接确认行号：

```bash
arm-none-eabi-addr2line -e firmware.elf -f -C -i 0x080001D8
# 输出：sensor_read()  /path/demo_fault.c:8
```

::: tip 为什么越界不一定立刻 HardFault
越界写可能只是悄悄改坏数据，症状延后出现（跑几十毫秒后死机）。这时候 `fault_pc` 指向的是**受害者代码**，不是**肇事代码**。要回头看是不是更早的写操作越界了 —— 这也是为什么本手册反复强调边界检查。
:::

### 1.5 用 MPU 主动让错误立刻暴露（进阶）

配置 MPU 把非法访问立刻变成 MemManage/BusFault，而不是悄悄跑飞：

```c
/* 把一段未使用区域设为 no-access，任何误写立即触发异常 */
void MPU_Config_Trap(void)
{
    MPU_Region_InitTypeDef mpu = {0};
    mpu.Enable           = MPU_REGION_ENABLE;
    mpu.Number           = MPU_REGION_NUMBER0;
    mpu.BaseAddress      = 0x20004000;         /* 未使用的 SRAM 尾部 */
    mpu.Size             = MPU_REGION_SIZE_16KB;
    mpu.AccessPermission = MPU_REGION_NO_ACCESS;   /* 关键 */
    mpu.DisableExec      = MPU_INSTRUCTION_ACCESS_ENABLE;
    mpu.IsShareable      = MPU_ACCESS_NOT_SHAREABLE;
    HAL_MPU_ConfigRegion(&mpu);
    HAL_MPU_Enable(MPU_PRIVILEGED_DEFAULT);
}
```

::: warning 内核差异
F103（Cortex-M3）支持 MPU，但**多数 F103C8 芯片不集成 MPU 外设**（需确认数据手册是否列出 MPU）。F407/H743 确定有。没有 MPU 时靠越界检查与静态分析。
:::

### 1.3 常见 HardFault 诱因

- 数组越界/野指针写坏内存；
- 非法访问（MPU/对齐/未初始化外设）；
- 除以零、非法指令；
- 中断里访问坏外设。

---

## 二、volatile 与编译器优化

**volatile** 告诉编译器"这个变量可能在控制流之外被改（硬件/中断）"，不能优化掉读写。

```c
/* ❌ 危险：编译器可能在 -O2 下把循环里对 Status 的读取提出循环，只读一次 */
while (Status == 0) { }   /* Status 是全局且会被中断改 */

/* ✅ 必须加 volatile */
volatile uint8_t Status;
while (Status == 0) { }
```

::: warning 调试"消失的问题"
很多"加上一个没用的 delay 就正常、删掉就死"的诡异 bug，往往是**缺少 volatile** 或**未用原子操作**。优化等级越高越容易暴露。
:::

## 三、时序类坑合集

| 坑 | 说明 | 解决 |
|----|------|------|
| 开时钟顺序 | 先配外设后开时钟 → 无效 | 先 `RCC` 使能再配外设 |
| Flash 等待周期 | 主频高但等待周期不够 → 随机死机 | 按主频设 `FLASH_ACR.LATENCY` |
| 晶振不起振 | HSE 虚焊/负载电容错 | 示波器量晶振，查负载电容 |
| 未配 PLL | 跑在 8MHz，慢/乱码 | 配时钟到 72MHz |
| 定时器 ×2 | APB1 分频≥2 时定时器时钟 ×2 | 算定时器频率记得 ×2 |

## 四、引脚类坑

| 坑 | 说明 | 解决 |
|----|------|------|
| 复用冲突 | 一引脚多外设 | 查数据手册 AF 映射 |
| SWD 被占用 | PA13/PA14 被程序改作他用 → 连不上调试器 | 见下方"救回" |
| 未配 AFIO | F1 复用要开 AFIO 时钟 | `RCC->APB2ENR |= AFIOEN` |
| 高阻引脚 | 输出没配推挽 | 改 OTYPER/CRL |

### 4.1 救回被占用 SWD 的芯片

PA13/PA14 被烧成普通 GPIO 后，ST-Link 连不上。救回方法：

```
1. 按住复位，让芯片停在启动阶段（复用未设）
2. 同时点 Keil 的"Connect"或烧录
3. 一旦连上立即全擦 Flash
```

或：**BOOT0=1** 上电进入系统引导，用串口 ISP 全擦（Bootloader 不设 PA13/PA14 复用），再刷正常固件。

## 五、电源类坑

| 坑 | 说明 | 解决 |
|----|------|------|
| VDDA 没接/脏 | ADC 读数乱、内部参考不稳 | 接干净电源 + 去耦 |
| 去耦不足 | 高速翻转时电压跌落 | 近电源引脚放 100nF+1μF |
| 上电时序 | 某些外设上电顺序错 | 查数据手册 |

## 六、烧录类坑

| 坑 | 说明 | 解决 |
|----|------|------|
| RDP 读保护 | 代码读保护，改保护级别难 | 用 CubeProgrammer 解除（可能全擦） |
| 变砖 | 代码写坏 Flash/锁死 | BOOT0 + 串口 ISP 全擦 |
| 下载不进 | SWD 被占/供电不足 | 检查 PA13/PA14、供电 |

## 七、printf vs ITM/SWO

| 方式 | 优点 | 缺点 |
|------|------|------|
| **printf（UART）** | 通用、简单 | 占用串口、影响时序 |
| **ITM/SWO** | 不占 UART、快速、低干扰 | 需调试器支持 SWO 引脚 |
| 逻辑分析仪 | 抓总线时序 | 协议解码配置 |

- 时序敏感/量产代码：用 ITM 或日志缓冲，避免 printf 阻塞；
- 调试协议/时序：逻辑分析仪。

---

## 八、症状 → 原因 → 工具大表

| 症状 | 优先怀疑 | 验证工具 |
|------|---------|---------|
| 反复复位 | 看门狗/Flash 等待周期 | 读复位标志、FLASH_ACR |
| 随机死机 | Cache 一致性（H7）/等待周期 | 调试器/SCB_Clean |
| 串口乱码 | 波特率/时钟 | 逻辑分析仪 |
| 读数乱跳 | VDDA/ADC 采样时间 | 万用表/示波器 |
| 连不上调试器 | SWD 被占 | BOOT0 救回 |
| 功耗异常 | 外部漏电 | 电流分析仪/排除法 |

---

## 思考题

1. 怎么从 HardFault 栈里找出错的 PC？
2. 为什么加个 delay 问题就消失？
3. SWD 被占用怎么救？
4. ITM/SWO 比 printf 好在哪？
5. Flash 等待周期不对会有什么表现？

<details>
<summary>参考答案（点击展开）</summary>

1. 读 LR 判断 MSP/PSP，找栈指针，PC 在栈偏移 +24 处，用 .map 文件对行号。
2. 往往是 volatile 缺失或原子性问题，delay 掩盖了时序/竞争，删掉就复发。
3. 按住复位时连接烧录器全擦，或 BOOT0=1 进串口 ISP 全擦。
4. 不占 UART、不阻塞、干扰小，适合时序敏感和量产调试。
5. 主频高但等待周期不够，Flash 读取跟不上，程序随机死机或 HardFault。

</details>
