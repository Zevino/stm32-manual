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
- 中断里访问坏外设 / 空指针函数调用；
- 栈溢出（最常见，见第八节）；
- 跳转到偶数地址进入 Thumb 函数（bit0 未置 1）→ 直接 HardFault；
- 在 `-O2` 下访问了被优化掉的地址、或数组越界写坏看门狗/时钟寄存器。

::: warning HardFault 的第一个线索：状态寄存器
进入 `HardFault_Handler` 后，先读三个状态寄存器，它们直接告诉你"是哪一类错误"：

| 寄存器 | 关键位 | 含义 |
|--------|--------|------|
| `SCB->HFSR` | `FORCED` | 由 MemManage/BusFault/UsageFault 升级而来 |
| | `VECTTBL` | 读向量表失败（向量表/栈指针配置错） |
| `SCB->CFSR` 高 16 位（UFSR） | `DIVBYZERO` | 除零 |
| | `UNALIGNED` | 未对齐访问 |
| | `INVSTATE` | 跳转到非 Thumb 地址（bit0=0） |
| `SCB->CFSR` 中/低位（BFSR/MMSR） | `PRECISERR`/`IBUSERR`/`DACCVIOL` | 总线错误/权限违规 |

```c
volatile uint32_t hfsr, cfsr, mmfar, bfar;
void HardFault_Handler(void)
{
    hfsr  = SCB->HFSR;
    cfsr  = SCB->CFSR;
    mmfar = SCB->MMFAR;
    bfar  = SCB->BFAR;
    __BKPT(0);
}
```
一眼就能区分"跳错地址"（INVSTATE）与"访问坏内存"（PRECISERR + BFAR 有效）。
:::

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
| 反复复位 | 看门狗/Flash 等待周期/电源跌落（LDO 压差不足）/LSI 偏快 | 读 RCC->CSR 复位标志、FLASH_ACR、量供电 |
| 随机死机 | Cache 一致性（H7）/等待周期/栈溢出 | 调试器看 SP 与栈边界、SCB_Clean、map 文件 |
| 串口乱码 | 波特率/时钟/共地 | 逻辑分析仪、量 MCO |
| 读数乱跳 | VDDA/采样时间/信号源阻抗 | 万用表/示波器 |
| 连不上调试器 | SWD 被占/未共地/PA13-14 被改 | BOOT0 救回、reset halt 连接 |
| 功耗异常 | 外部漏电/上拉网络/未用引脚浮空 | 电流分析仪/排除法 |
| 中断不进 | 三层使能缺一（时钟/外设/ NVIC）/函数名错 | 调试器看 NVIC_ISER、外设寄存器 |
| 中断只进一次 | 标志未清/未重新使能 | 看 SR 与回调是否再次调用 |
| 定时器频率只有一半 | 挂 APB1 的定时器时钟 = PCLK1×2 | 量 MCO、核对时钟树 |
| 写 Flash 后回读全 0xFF | 页未擦净/未解锁/写保护 | 读 FLASH->CR/SR |
| 程序跑一段时间才死 | 内存越界/堆栈溢出/未初始化指针 | 栈填充图案法、观察点、静态分析 |
| 只在高温/低温出问题 | 晶振/HSE 起振、SRAM 保持、时序余量 | 高低温箱实测 |
| 换芯片就不工作 | 引脚 AF 编号不同/时钟树不同/寄存器版本不同 | 对照两份 DS/RM |
| 用了 Freertos 后外设乱 | 中断优先级低于 configMAX_SYSCALL_INTERRUPT_PRIORITY | 核对 NVIC 优先级 |
| 上电瞬间复位一次 | BOOT0 悬空 / IWDG_SW=0 / 电源上升慢 | 查硬件与 Option Bytes |
| 休眠后电流不降 | 外设时钟未关/引脚浮空/调试器连接 | 断开调试器、逐项断开外部器件 |

::: tip 栈溢出——最隐蔽的"运行一段时间才死"
栈溢出会悄悄覆盖相邻变量，症状五花八门（随机死、数据错、HardFault 指向无关函数）。**栈填充图案法**是最快的确认手段：

```c
/* 启动时把栈区填成 0xA5 图案；运行一阵后检查"最深用到哪里" */
extern uint32_t _estack;          /* 栈顶（最高地址），由链接脚本提供 */
#define STACK_LOWEST  (&_estack - 1024)   /* 假设栈大小 4 KB（实际按 .ld 的 _Min_Stack）*/

void stack_fill(void)
{
    for (uint32_t *p = STACK_LOWEST; p < &_estack; p++) *p = 0xA5A5A5A5U;
}

uint32_t stack_used_bytes(void)
{
    uint32_t *p = STACK_LOWEST;
    while (*p == 0xA5A5A5A5U) p++;   /* 找到第一个被用过的字（从低往高扫）*/
    return (uint32_t)(&_estack - p) * 4;
}
```

::: warning 扫描方向别搞反
栈**向下**增长：低地址是"用得最深"的地方。填充后，被改动的范围是 `[第一个不等于 0xA5 的地址, _estack)`。要"从最低地址往上找到第一处被改的"，差值就是已用深度。
:::

FreeRTOS 直接提供 `uxTaskGetStackHighWaterMark()`，比手写更可靠。裸机工程则用 `.map` 里的栈段结束地址，配合"填充图案 + 扫描未改区域"估算余量。
:::

#### 8.1 三分钟排错流程（通用）

```
① 确认硬件：VDD/BOOT0/NRST 三个电压 → 排除不可能
② 确认下载：能下载且 Verify OK？不 OK 是链路问题
③ 确认运行：点灯/翻转引脚，最小程序能否跑？
④ 二分定位：把问题代码逐段注释，找最小复现
⑤ 读现场：复位标志、SHCSR/CFSR/MMFAR/BFAR、PC 反查
⑥ 做实验：改一处 → 测一次，不要一次改多处
```

::: warning 最常见的无效调试
1. 不看复位标志就加延时代码"猜"；
2. 一次修改多处，不知道哪一处起作用；
3. 只靠 printf 不看寄存器（外设状态一目了然）；
4. 在 `-O2` 下调试（单步失真）；
5. 怀疑芯片"坏了"却没做过交叉验证（换板/换芯片测试）。
:::

---

#### 8.2 各外设"不工作"时的统一检查顺序

无论什么外设，按这四层查，命中率极高：

```
第 0 层：芯片运行了吗？（时钟、Flash 等待周期、栈）
第 1 层：外设时钟开了吗？（RCC->xxxENR）
第 2 层：外设使能了吗？（EN 位、AF 模式）
第 3 层：引脚复用/方向对吗？（AF、输入输出、上下拉）
第 4 层：时序/参数对吗？（波特率、分频、采样时间）
第 5 层：中断/标志处理对吗？（清标志、NVIC、优先级）
```

| 外设 | "第 0~5 层"里最常错的一层 |
|------|-------------------------|
| GPIO | 第 1 层（忘了开时钟） |
| USART | 第 4 层（波特率/总线频率算错） |
| TIM | 第 2 层（高级定时器忘 MOE）/ 第 4 层（漏了 ×2） |
| SPI | 第 3 层（引脚 AF）/ 第 4 层（CPOL/CPHA 不匹配） |
| I2C | 第 3 层（上拉缺失）/ 第 5 层（标志清序） |
| ADC | 第 4 层（采样时间/分辨率）/ 电源（VDDA 脏） |
| DMA | 第 2 层（通道没选对/外设 DMA 使能位没开） |

---

## 思考题

1. 怎么从 HardFault 栈里找出错的 PC？
2. 为什么加个 delay 问题就消失？
3. SWD 被占用怎么救？
4. ITM/SWO 比 printf 好在哪？
5. Flash 等待周期不对会有什么表现？
6. 栈溢出为什么表现为"随机死"？有哪些确认手段？
7. 为什么建议"一次只改一处再测"？
8. 一个外设完全不工作，按什么顺序检查？

<details>
<summary>参考答案（点击展开）</summary>

1. 读 LR 的 bit2 判断 MSP/PSP，取得栈指针，PC 在栈帧偏移 +24（第 7 个字，索引 [6]）处，然后用 `.map` 或 `arm-none-eabi-addr2line -e firmware.elf 0xPC值` 反查函数和行号。
2. 多半是缺 volatile、读-改-写的原子性问题或依赖时序的代码。delay 改变了执行节奏掩盖了竞争，问题并没有真正修好，应找到根因。
3. 按住复位让芯片停在复用未设置阶段并连接烧录器后全擦；或 BOOT0=1 进系统引导用串口 ISP 全擦；或 "Connect under reset / reset halt"。
4. 不占 UART、不阻塞、干扰小、速度快，适合时序敏感和量产调试；缺点是依赖调试器与 SWO 引脚，且 Arrange 时钟要设对。
5. 主频已提高但 Flash 等待周期不够，CPU 读取 Flash 出错，表现为随机死机、HardFault、有时能跑有时不能；降低主频后恢复正常。
6. 栈向下增长，溢出会覆盖相邻变量或返回地址，后续访问到被破坏的数据才崩溃，所以现场看起来无关。确认手段：FreeRTOS 用 `uxTaskGetStackHighWaterMark`；裸机用栈填充 0xA5 图案后扫描未改区域估算余量；结合 `.map` 中的栈/堆边界、观察点与 MPU 保护。
7. 一次改多处，无法判断哪一处导致的变化，也无法回退到确定状态；而且多项修改会引入交叉影响，"有时好有时坏"无法复现。
8. 先确认芯片运行（时钟/Flash 等待/栈），再查外设时钟使能、外设 EN 位、引脚复用/方向、时序参数、中断与标志处理。按层检查比通读代码快。

</details>
