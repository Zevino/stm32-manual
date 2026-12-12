---
title: IAP / Bootloader 设计
outline: deep
---

# IAP / Bootloader 设计

## 学习目标

读完本章，你应该能够：

- 理解 IAP（应用内编程）的概念与升级通道；
- 设计**尊重擦除单元边界**的 Flash 分区方案（F1/F4/H7 各不相同）；
- 正确处理向量表重定位（VTOR 与对齐要求），破除"F103 没有 VTOR"的误解；
- 写一个**清理干净现场**的跳转函数；
- 设计一个带重传与校验的串口 IAP 协议；
- 用"App 启动确认标志"和双 Bank 防变砖；
- 排查"跳转后死机"的常见原因。

---

## 一、什么是 IAP

**IAP（In-Application Programming，应用内编程）** 允许芯片在运行时通过固件自身把新的应用程序写入 Flash，实现**远程/现场升级**，不用拆机、不用烧录器。

配合 Bootloader 的分区结构：

```
┌──────────────┬──────────────────────────────┐
│  Bootloader  │          Application (App)      │
│  0x08000000  │  0x08002000（F103C8 示例）    │
└──────────────┴──────────────────────────────┘
```

- 上电先跑 **Bootloader**：判断是否升级（收到升级请求？按键按下？）；
- 是 → 通过串口/USB/SD 接收新固件写入 App 区；
- 否 → 跳转到 App 运行。

## 二、Flash 分区方案

F103C8 有 64KB Flash，页大小 1KB。

| 分区 | 地址 | 大小 | 内容 |
|------|------|------|------|
| Bootloader | 0x08000000 | 8KB（8 页） | 升级程序、跳转逻辑 |
| App 起始 | 0x08002000 | 56KB | 应用程序 |
| App 升级标志 | Flash 末尾/备份区 | 1 字 | 记录"是否要升级" |

F407（1MB）：Bootloader 可给 32KB，App 剩余；H7 更大可给双 Bank。

## 三、向量表重定位（VTOR）

App 不在 `0x08000000` 启动，其中断向量表也要跟着搬。Cortex-M 用 **VTOR** 寄存器设置向量表地址：

```c
/* App 的 SystemInit() 里（CubeMX/ST 模板通过 VECT_TAB_OFFSET 宏做这件事）*/
SCB->VTOR = 0x08008000U;      /* App 起始地址 = 向量表地址 */
__DSB(); __ISB();             /* 写完同步，避免后续取指用到旧值 */
```

### 3.1 关于"F103 没有 VTOR"这个流传说法

**F103（Cortex-M3）实际上是有 VTOR 的**，可以直接重定位。这个误解来自三处：

| 来源 | 真相 |
|------|------|
| **F101 / F102** 早期型号 | 这些芯片有"启动存储器重映射"的历史限制（见 AN2593），确实麻烦 |
| ST 标准外设库默认没打开 | `system_stm32f10x.c` 里 `VECT_TAB_OFFSET` 默认 0，很多人从没动过它，误以为不能改 |
| 老库时代的教程互相抄 | 于是" F1 要 memcpy 向量表到 SRAM"的说法流传至今 |

::: tip 正确做法
F103 上直接写 `SCB->VTOR` 即可，不需要把向量表复制到 SRAM。把向量表搬进 SRAM 的做法只有在你想让**中断服务程序本身**也运行在 SRAM（追求最低延迟或 Flash 正在被擦写）时才需要。
:::

### 3.2 VTOR 的对齐要求（这里最容易出错）

VTOR 只保存地址的 **bit[31:6]**（低 6 位被忽略），也就是说：

```
向量表基地址必须 64 字节对齐
```

而 App 分区在 Flash 里通常按页/扇区切，天然对齐（F103 页 1 KB、F407 扇区 16 KB 起），所以一般没问题。**但如果你手工把 App 放在非 64 字节对齐的地址，中断会跑飞**，而且现象是"程序能跑、一中断就死"。

| 系列 | 编程单元 | 页/扇区 | 对 App 起始地址的要求 |
|------|---------|---------|---------------------|
| F103 | 半字 | 1 KB 页 | 建议 1 KB 对齐（≥64 B 对齐是 VTOR 硬要求） |
| F407 | 32 位字 | 16K/64K/128K 扇区 | 按扇区边界，16 KB 起 |
| H743 | 32 位字 | 128 KB 扇区 | 按扇区边界 |

::: warning App 端和链接脚本必须一起改
只写 `SCB->VTOR` 不够，还要让 App 的**链接地址（起始地址）真的等于那个地址**：
- GCC：`-Wl,--section-start=.isr_vector=0x08008000` 或改 linker script 的 `FLASH_ORIGIN`；
- Keil：IROM1 Start 改成 `0x08008000`；
- CubeMX：Loader Application 的起始地址设置。

两边不一致是最常见的 IAP 失败原因：程序从 0x08008000 跑了，但代码里所有跳转/常量地址还是按 0x08000000 链接的 → 立刻 HardFault。
:::

## 四、跳转函数（正确的写法）

从 Bootloader 跳到 App，核心是：取 App 向量表的初始 MSP 与复位向量，设好栈再跳。但"跳之前把现场清干净"同样重要 —— Bootloader 用过的外设状态会带到 App 里。

```c
typedef void (*pFunction)(void);

void jump_to_app(uint32_t app_addr)
{
    /* 0. 校验：向量表第一个字（初始 MSP）必须落在合法 RAM 范围 */
    uint32_t msp = *(volatile uint32_t*)app_addr;
    if (msp < 0x20000000U || msp > 0x20005000U) return;   /* 固件不存在/被擦，别跳 */

    /* 1. 关全局中断、停 SysTick */
    __disable_irq();
    SysTick->CTRL = 0;

    /* 2. 反初始化 Bootloader 用过的外设与 DMA（关键！）*/
    HAL_UART_DeInit(&huart1);
    HAL_TIM_Base_Stop_IT(&htim2);
    /* 未停的定时器会在 App 里持续产生中断，而 App 的 handler 可能还没准备好 */

    /* 3. 复位 RCC 到已知状态（可选但推荐，避免时钟配置继承混乱）*/
    HAL_RCC_DeInit();

    /* 4. 清除所有 NVIC 挂起中断与使能位 */
    for (int i = 0; i < 8; i++) {
        NVIC->ICER[i] = 0xFFFFFFFFU;   /* 清挂起 */
        NVIC->ICPR[i] = 0xFFFFFFFFU;   /* 清 pending */
        NVIC->ISER[i] = 0x00000000U;   /* 关使能 */
    }

    /* 5. 取 App 的复位向量，设主栈，跳转 */
    pFunction reset = (pFunction)(*(volatile uint32_t*)(app_addr + 4));
    __set_MSP(msp);
    reset();    /* 进入 App 的 Reset_Handler，之后 App 自己做 SystemInit（含设 VTOR）*/
}
```

::: warning 常见错误写法
- ❌ 直接 `((void(*)())app_addr)()` —— `app_addr` 处存的是 **MSP 数值**不是代码，跳过去执行数据；
- ❌ 只跳不关中断 —— App 里若中断触发，而 VTOR 还没设好，会用 Bootloader 的向量表 → 跑飞；
- ❌ 没停 SysTick —— App 重新配置时与旧 SysTick 冲突；
- ❌ 没清 NVIC 挂起中断 —— 见下。
:::

::: danger 没清 NVIC 挂起中断的后果
Bootloader 期间 UART 收到过数据、RXNE 挂起但没处理 → 跳到 App 后 App 刚设好 VTOR，立刻进 App 的 `USART1_IRQHandler`，此时 App 的句柄还没初始化 → 空指针 / HardFault。现象是"跳过去就死，且死得莫名其妙"。
:::

::: tip 为什么 MSP 合法性检查重要
如果 App 区被擦除（全 0xFF），`*(volatile uint32_t*)app_addr` = 0xFFFFFFFF，`__set_MSP(0xFFFFFFFF)` 会让后续一切崩溃且极难定位。先检查再跳，失败就留在 Bootloader 等重新上传。
:::

---

## 五、串口 IAP 协议

设计一个简单的帧协议：

```
帧格式： 帧头(0xAA 0x55) | 命令(1) | 数据长度(2, 小端) | 数据(n) | 校验(CRC8)
命令：   0x01=开始升级(带总长度+CRC32), 0x02=写数据块, 0x03=结束, 0x04=跳转, 0x05=查询状态
```

### 5.1 一个可靠的升级流程

```
主机                                Bootloader
 │ ── 0x01 开始（总字节数、整包CRC32）──►  擦 App 区，回 ACK
 │ ── 0x02 数据块 #0（含块序号）────────►  写 Flash，回 ACK(序号)
 │ ── 0x02 数据块 #1 ──────────────────►  写 Flash，回 ACK
 │      …（主机按 ACK 重传丢掉的块）…
 │ ── 0x03 结束 ───────────────────────►  回读全 App 算 CRC32，与总 CRC 比对
 │ ◄── 结果：OK / CRC 失败 ─────────────
 │ ── 0x04 跳转（仅在 OK 时）──────────►  jump_to_app()
```

::: tip 三个必须有的机制
1. **块序号**：让主机能重传具体某一块，而不是从头再来；
2. **写后回读校验**（逐块）：立刻发现写失败，不要等到最后；
3. **整包 CRC32 + 只在 OK 时跳转**：这是防止变砖的最后一道闸。CRC 不对就留在 Bootloader。
:::

### 5.2 Bootloader 端写 Flash（带完整错误处理）

```c
/* 返回 0 = 成功；<0 = 失败 */
int flash_program_page(uint32_t addr, const uint8_t *data, uint32_t len)
{
    if ((addr & 0x3FFU) != 0) return -1;          /* F103：必须页对齐（1KB）*/
    if (len > 1024U) return -2;                   /* 不能超过一页 */

    /* 1. 等待空闲并解锁 */
    while (FLASH->SR & FLASH_SR_BSY) { }
    if (FLASH->CR & FLASH_CR_LOCK) {
        FLASH->KEYR = 0x45670123U;
        FLASH->KEYR = 0xCDEF89ABU;
        if (FLASH->CR & FLASH_CR_LOCK) return -3;   /* 解锁失败（被写保护）*/
    }

    /* 2. 擦除这一页 */
    FLASH->CR |= FLASH_CR_PER;
    FLASH->AR  = addr;
    FLASH->CR |= FLASH_CR_STRT;
    while (FLASH->SR & FLASH_SR_BSY) { }
    FLASH->CR &= ~FLASH_CR_PER;
    if (FLASH->SR & FLASH_SR_EOP) FLASH->SR = FLASH_SR_EOP;
    if (FLASH->SR & (FLASH_SR_WRPRTERR | FLASH_SR_PGERR)) {
        FLASH->SR = FLASH_SR_WRPRTERR | FLASH_SR_PGERR;
        return -4;                                  /* 写保护或错误 */
    }

    /* 3. 按半字编程（F103 编程单元）*/
    FLASH->CR |= FLASH_CR_PG;
    const uint16_t *p16 = (const uint16_t*)data;
    for (uint32_t i = 0; i < len/2; i++) {
        *(volatile uint16_t*)(addr + i*2) = p16[i];
        while (FLASH->SR & FLASH_SR_BSY) { }
        if (FLASH->SR & FLASH_SR_PGERR) {
            FLASH->SR = FLASH_SR_PGERR;
            FLASH->CR &= ~FLASH_CR_PG;
            return -5;
        }
    }
    FLASH->CR &= ~FLASH_CR_PG;

    /* 4. 回读校验（必做）*/
    if (memcmp((const void*)addr, data, len) != 0) return -6;

    FLASH->CR |= FLASH_CR_LOCK;                     /* 用完就锁 */
    return 0;
}
```

::: danger 擦除期间 CPU 从同一 Bank 取指会 stall
上面的代码如果本身放在 F103 的 Flash 里，擦除时 CPU 停顿（Flash 控制器占用总线）。功能上通常还能跑（ST 的 F1 单 Bank 允许取指但会等待），但**期间不能响应需要低延迟的中断**。更稳妥的做法：把擦除/编程函数拷到 SRAM 执行：

```c
/* 把函数搬到 SRAM 再调用（IAP 常用手法）*/
extern uint32_t _flash_funcs_load, _flash_funcs_start, _flash_funcs_end;   /* 链接脚本提供 */

memcpy(&_flash_funcs_start, &_flash_funcs_load,
       (uint32_t)&_flash_funcs_end - (uint32_t)&_flash_funcs_start);
((int(*)(uint32_t,const uint8_t*,uint32_t))&_flash_funcs_start)(addr, data, len);
```
:::

---

## 六、各系列 Flash 编程差异（决定代码能不能直接搬）

| 项目 | F103 | F407 | H743 |
|------|------|------|------|
| 编程单元 | **半字（16 位）** | 32 位字（可 64/128 位宽编程） | 32 位字（256/128 位宽编程） |
| 擦除单位 | 1 KB 页 | 扇区：16K×4, 64K×1, 128K×7 | 128 KB 扇区（双 Bank 各 1 MB） |
| 擦除命令参数 | 地址（`FLASH->AR`） | **扇区编号**（`CR.SNB`） | **扇区编号** + Bank 选择 |
| 解锁 | KEYR 两密钥 | KEYR 两密钥 | KEYR 两密钥（+ BANK1/BANK2 分别） |
| 擦除耗时 | ~20 ms/页 | 数十~数百 ms（128 KB 扇区） | 数百 ms |
| 校准/其它 | — | — | 双 Bank 切换、WRT 组保护 |
| HAL 接口 | `HAL_FLASH_Program(FLASH_TYPEPROGRAM_HALFWORD, ...)` | `FLASH_TYPEPROGRAM_WORD` | `FLASH_TYPEPROGRAM_HALFWORD`（H7 HAL 用 16 位接口） |

::: warning 最容易踩的两点
1. **F4/H7 擦除要传扇区编号，不是地址**。同一个地址在 F1 是"擦这页"，在 F4 必须先算出它属于哪个扇区，擦掉整个扇区（可能 128 KB）。分区设计要考虑这一点：App 起始地址要对齐到扇区边界，否则擦 App 会连带擦掉 Bootloader！
2. **HAL 的编程单元类型选错**：F103 用 `FLASH_TYPEPROGRAM_HALFWORD`，F407 用 `FLASH_TYPEPROGRAM_WORD`。传错会得到 `HAL_FLASH_ERROR_PG` 或写坏数据。
:::

```c
/* F407：地址 → 扇区编号 */
int f4_sector_of(uint32_t addr)
{
    if (addr < 0x08010000U) return 0;                       /* 16K */
    if (addr < 0x08020000U) return 1;
    if (addr < 0x08030000U) return 2;
    if (addr < 0x08040000U) return 3;
    if (addr < 0x08050000U) return 4;                       /* 64K */
    return 5 + (addr - 0x08050000U) / 0x20000U;            /* 128K 各扇区 */
}
```

::: tip 分区设计要点（避免"擦自己"）
- Bootloader 放最小的扇区（F407 扇区 0~3 是 16 KB，正好放 Bootloader）；
- App 从扇区 4 或 5 起（避免大扇区擦除波及 Bootloader）；
- 参数区放最后一个扇区，与 App 分开；
- 每区的起始地址写进 `board.h` 宏，Bootloader 与 App 共用同一份定义（见 [代码组织](/guide/code-organization)）。
:::

## 七、CRC 校验与防变砖设计

固件传输或写入后做 CRC 校验，防止坏包写入导致变砖：

```c
/* 对已写入 Flash 的整个 App 区计算 CRC32（回读，不是对缓冲区算）*/
uint32_t flash_crc32(uint32_t addr, uint32_t len)
{
    uint32_t crc = 0xFFFFFFFFU;
    for (uint32_t i = 0; i < len; i++) {
        crc ^= *(volatile uint8_t*)(addr + i);
        for (int b = 0; b < 8; b++)
            crc = (crc >> 1) ^ (0xEDB88320U & (uint32_t)(0 - (crc & 1U)));
    }
    return ~crc;
}

/* 跳转前：只有 CRC 匹配才允许跳 */
if (flash_crc32(APP_ADDR, app_len) == expected_crc) jump_to_app(APP_ADDR);
else bootloading_error();
```

### 7.1 防变砖的四道防线

| 防线 | 做法 | 挡住什么 |
|------|------|---------|
| **写后逐块回读校验** | 每块写完立即 `memcmp` | 传输/编程错误 |
| **整包 CRC32** | 全部写完后对 Flash 回读算 CRC | 遗漏、错位 |
| **App 有效性标志 + 超时** | App 启动后在参数区写"我活起来了"；Bootloader 启动时若发现上次 App 没确认成功，自动回到 Bootloader | App 本身有 bug 导致启动即死 |
| **双 Bank / 备份槽** | 写新固件到另一区，校验通过再切；或保留一份旧固件 | 升级中途断电 |

第三道最常被忽略但最实用：

```c
/* App 侧：启动成功后写确认标志 */
void app_self_check_ok(void)
{
    boot_flags_t f;
    f.magic = 0xB00F1C00;
    f.app_ok = 1;
    f.app_version = FW_VERSION;
    param_save(&f);                 /* 写到 Bootloader 也认得的参数区 */
}

/* Bootloader 侧：上电判断 */
int app_is_confirmed(void)
{
    boot_flags_t f;
    if (param_load(&f) != 0) return 0;         /* 没标志 → 进 Bootloader */
    return f.app_ok == 1;                      /* App 没确认成功 → 留在 Bootloader */
}
```

::: tip 组合起来的完整策略
1. 上电进 Bootloader（等一小段时间，如 2 秒，有升级请求就升级）；
2. 无升级请求 → 检查 `app_is_confirmed()`；
3. 确认过 → 跳 App；未确认 → 留在 Bootloader 等重新上传（而不是反复跳一个会死的 App）；
4. App 启动后立刻 `app_self_check_ok()`，并在正常运行一段时间后再清标志（或每次启动都重写），这样"能起来但跑 5 秒就死"的情况也能被下次启动发现。
:::

---

## 八、双 Bank 升级（H7）

H743 有两个 1 MB 的 Flash Bank。一个 Bank 运行，另一个写入，校验通过后**切 Bank**，实现无缝升级 + 失败回滚。

```
上电时 CPU 从 "alternate boot bank" 指向的 Bank 启动
→ 升级：写另一个 Bank（运行中的 Bank 不受影响，擦除也不会 stall 取指！）
→ 写完回读 CRC 校验
→ 设置 Option Bytes 切换启动 Bank
→ 复位 → 从新 Bank 启动
→ 新固件自检失败？下次复位回旧 Bank（回滚）
```

::: tip 双 Bank 的额外好处
在 H7 上，擦除**非运行 Bank** 不会让 CPU 取指停顿（不同 Bank 可并行）。这解决了"擦除时程序卡住"的问题 —— 这也是很多高要求产品选 H7 而不只是"为了主频"的原因之一。
:::

::: warning 双 Bank 的代价
1. 要求芯片型号支持双 Bank（H743 有；F103/F407 没有）；
2. Option Bytes 的 `RWW`、`BKPEP`、`BOOT_ADD0/1` 配置复杂，必须按 RM0439 逐项核对；
3. 链接脚本必须能生成"可放在任意 Bank"的 App；
4. 1 MB 的 App 写入 + 校验耗时长，升级窗口要规划（业务需要暂停多久）。
:::

---

## 九、Bootloader 设计检查清单

```
□ 分区地址用宏集中定义，Bootloader 与 App 共用同一份头文件
□ App 起始地址对齐到（最大）擦除单元边界，避免擦 App 波及 Bootloader
□ App 的链接起始地址 == Bootloader 跳转地址 == App 里设置的 VTOR
□ 跳转前：关中断 → 停外设/DMA/SysTick → 清 NVIC 挂起 → 校验 MSP 合法 → 设 MSP → 跳
□ 擦除后验证全 0xFF；编程后逐块回读 memcmp
□ 整包 CRC32 匹配才允许跳转；不匹配留在 Bootloader
□ App 侧有"启动确认"标志，Bootloader 会检查（防 App 启动即死导致变砖）
□ 升级过程中喂看门狗（大扇区擦除可达数百 ms，容易超时复位）
□ 断电安全：绝不在"只写了一半"的状态下切换启动目标
□ 保留一条永远可用的救回路径：BOOT0 跳线 + 串口 ISP（见硬件章）
□ 发布时保留 Bootloader 版本号，与 App 版本一起记录
```

::: danger 升级期间的看门狗
擦 F407 的 128 KB 扇区可能几百 ms，若 IWDG 设了 100 ms 超时，升级过程必然复位 → 升级失败。要么升级期间放宽看门狗，要么在每个块处理时喂狗（本手册推荐后者：始终喂，不放宽）。
:::

---

## 十、调试与排错

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| 跳转后立刻 HardFault | App 链接起始地址 ≠ 跳转地址（地址不匹配） | 查 .map：App 的 `.isr_vector` 是否落在 0x08008000 |
| 跳转后能跑但一进中断就死 | App 没设 VTOR，或跳转前没清 NVIC 挂起中断 | App 的 `SystemInit` 里设 VTOR；Bootloader 清 ICER/ICPR |
| 跳转后串口乱码 / 外设异常 | Bootloader 外设未反初始化 | 跳转前 DeInit 所有用过的外设与 DMA |
| 中断进了错误的 handler | VTOR 地址未 64 字节对齐 | 检查 App 起始地址是 64 的倍数 |
| 升级写不进 | Flash 未解锁 / 页未对齐 / 被 WRP 保护 | 检查 LOCK 位、`addr & 0x3FF`、Option Bytes WRP |
| 升级中途莫名复位 | 擦除耗时超过看门狗超时 | 每块处理喂狗；或升级期放宽 IWDG |
| 擦 App 把 Bootloader 也擦了（F4/H7） | 按扇区擦除，App 起始未对齐扇区边界 | 重新分区：App 从整扇区开始 |
| 固件校验失败 | 传输丢包 / 未回读校验 | 逐块 memcmp + 整包 CRC32 + 重传 |
| 升级中途断电变砖 | 无防变砖设计 | App 确认标志 / 双 Bank / 备份槽 |
| App 有 bug 启动即死，之后再也进不去 | Bootloader 无条件跳 App | Bootloader 检查 App 确认标志，未确认则留下 |
| 一切正常但 BOOT0 拉高后升级失败 | 串口 ISP 与自写 IAP 混用 | 分清两条路径，BOOT0 跳线保留作最后救回 |

---

## 思考题

1. 为什么要设 VTOR？F103 需要把向量表拷到 SRAM 吗？
2. 跳转函数为什么必须先关中断、清 NVIC 挂起、停 SysTick？
3. VTOR 的对齐要求是什么？违反后现象有什么特征？
4. 页擦除和编程的完整步骤是什么（F103）？为什么必须回读校验？
5. F407 上擦除为什么要传扇区编号而不是地址？这会对分区设计造成什么约束？
6. 为什么升级要 CRC 校验，而且要对 **Flash 回读**算 CRC 而不是对内存缓冲区算？
7. "App 启动确认标志"防的是什么事故？
8. 双 Bank 升级解决了什么问题？还附带什么性能好处？

<details>
<summary>参考答案（点击展开）</summary>

1. VTOR 告诉 CPU 中断向量表在哪。App 不在 `0x08000000` 启动时，若不重定位，任何中断都会去查 Bootloader 区（或空区）的向量 → 跑飞。**F103 有 VTOR，直接写 `SCB->VTOR` 即可**，不需要拷向量表到 SRAM；只有想让 ISR 本身运行在 SRAM 时才需要拷贝。
2. 关中断避免跳转瞬间中断触发而 VTOR 尚未就绪（会用旧向量表）；清 NVIC 挂起中断避免 Bootloader 期间遗留的 pending 中断在 App 里立即触发一个未初始化的 handler；停 SysTick 避免与 App 重新配置冲突（HAL 时基卡死）。
3. VTOR 只保存地址 bit[31:6]，因此向量表基址必须 **64 字节对齐**。违反后的典型特征是"程序能正常跑，一进中断就 HardFault"。
4. 等 BSY 空闲 → 检查 LOCK 并用两个密钥解锁 → 置 PER、写 AR、置 STRT → 等 BSY → 清 PER → 检查错误标志 → 置 PG、按**半字**逐个写、每次等 BSY、检查 PGERR → 清 PG。回读校验是必需的，因为编程可能静默失败（页未擦净、电源不稳、被写保护），不回读就只能等到运行时才发现问题。
5. F4/H7 的擦除命令参数是扇区编号（`CR.SNB`），一次擦掉整个扇区（16K/64K/128K）。约束：App 与 Bootloader、参数区的边界必须落在**扇区边界**上，否则擦 App 会连带擦掉同扇区内的其它内容（包括 Bootloader）。
6. 防止传输丢包或编程失败导致固件不可用甚至变砖。对 **Flash 回读**算 CRC 才能证明"芯片里真正写对了"；只对内存缓冲区算只能证明"主机发的那份数据没错"，两者不是一回事。
7. 防"新 App 本身有 bug、上电启动即死"：若 Bootloader 无条件跳 App，App 一死系统就再也无法进入升级模式（半变砖）。有了确认标志，Bootloader 发现 App 未确认成功就会留在升级模式，等主机重传。
8. 双 Bank 让"写入新固件"与"运行当前固件"互不干扰，校验通过才切启动 Bank，失败可回滚，杜绝升级中途断电变砖。附带性能好处：擦除非运行 Bank 时 CPU 取指不会 stall，升级期间系统仍可实时运行。

</details>
