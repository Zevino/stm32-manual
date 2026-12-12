---
title: Cache、MPU 与 TrustZone
outline: deep
---

# Cache、MPU 与 TrustZone

## 学习目标

读完本章，你应该能够：

- 解释为什么只有 M7（H7）需要 Cache，F1/F4 为什么没有；
- 理解 D-Cache 与 DMA 数据不一致的原因和四种解决方式；
- 正确区分 `Clean` 与 `Invalidate` 的方向，并处理 cache line 对齐问题；
- 配置一段 MPU 区域为 non-cacheable，理解 TEX/C/B 属性组合；
- 知道 I-Cache 在"把代码搬进 RAM 执行"时的坑；
- 用 MemManage/BusFault 精确异常定位内存错误；
- 说清 F4 的 ART 加速器与 H7 的 TCM / AXI SRAM / SRAM1-3 的差异与布局选择；
- 安排 MPU 与 Cache 的使能顺序；
- 简单了解 TrustZone 是什么。

---

## 一、为什么 M7 需要 Cache

Cortex-M3（F1）/M4（F4）的 Flash 和 RAM 访问速度尚可。但 **M7（H7）主频高达 480 MHz**，远快于 Flash 和普通 SRAM 的访问速度，CPU 每次都等内存会严重拖慢性能。

**Cache（缓存）** 是 CPU 与内存之间的一块高速小容量存储器，缓存最近用过的数据，命中时不用等慢速内存：

```
CPU ──► Cache（快）──► Flash/SRAM（慢）
```

- **I-Cache**（指令缓存）：缓存指令，加速取指；
- **D-Cache**（数据缓存）：缓存数据，加速读写。

::: tip 哪些系列有 Cache
- F1（Cortex-M3）、F4（Cortex-M4）：**无 Cache**；
- F7、H7（Cortex-M7）：有 I-Cache + D-Cache，需要开启并管理一致性。
:::

---

## 二、D-Cache 与 DMA 的一致性问题（重点坑）

有 D-Cache 后引入一个棘手问题：**CPU 和 DMA 看到的"内存"可能不一样**。

- **CPU 写数据**：数据先进 Cache，还没写回内存。此时 DMA 从内存搬走的是**旧值**；
- **DMA 写内存**：CPU 读取时命中的是 Cache 里的**旧值**，不是 DMA 刚写入的新值。

这就是 **Cache 一致性问题**，H7 上 DMA 收发数据异常最常见的原因。

### 2.1 解决方案一：手动 Clean / Invalidate

关键要理解两个动词的方向：

| 动词 | 含义 | 用在什么方向 |
|------|------|-------------|
| **Clean**（清脏） | 把 Cache 里被 CPU 改过的数据**写回内存** | CPU 写 → DMA 读（发送） |
| **Invalidate**（作废） | 丢弃 Cache 行，下次读**从内存重新取** | DMA 写 → CPU 读（接收） |

```c
/* ---- 发送方向：CPU 填缓冲区 → DMA 搬走 ---- */
memcpy(tx_buf, payload, len);
SCB_CleanDCache_by_Addr(tx_buf, len);        /* ★ 只清这一段，比全清快得多 */
HAL_SPI_Transmit_DMA(&hspi1, tx_buf, len);

/* ---- 接收方向：DMA 写入 → CPU 读取 ---- */
HAL_SPI_Receive_DMA(&hspi1, rx_buf, len);
/* ...等传输完成（回调/标志）... */
SCB_InvalidateDCache_by_Addr(rx_buf, len);   /* ★ 作废后 CPU 才能读到 DMA 写的新数据 */
process(rx_buf);
```

::: warning 三个必须注意的细节
1. **地址与长度要按 Cache line（32 字节）对齐**。`SCB_CleanDCache_by_Addr` 内部会向外扩展，但如果缓冲区两端与其它变量共用同一条 cache line，可能被**顺带清掉/作废相邻数据**，出现"改 A 坏 B"。做法：缓冲区两端各留 32 字节空隙或用 `__attribute__((aligned(32)))`。
2. **`SCB_CleanDCache()`（无 _by_Addr）全清整块 Cache**，功能正确但代价大（H7 D-Cache 16 KB，全清耗时明显）。大缓冲区场景务必用 `_by_Addr` 版本。
3. **作废的时机必须在 DMA 完成之后**。在 DMA 传输过程中作废，可能把中途已到达的数据又丢掉。
:::

```c
/* 对齐 + 留空隙的稳妥写法 */
#define BUF_PAD  32
__attribute__((aligned(32))) uint8_t rx_buf[1024];
uint8_t guard[BUF_PAD];                      /* 放在缓冲区前后，避免与别人共用 cache line */
```

### 2.2 解决方案二：MPU 把缓冲区设为 non-cacheable（推荐）

用 MPU 把 DMA 缓冲区所在的内存段标记为"不可缓存"，CPU 每次都直接读写内存，彻底绕开一致性问题：

```c
void MPU_Config_NonCacheable(void)
{
    MPU_Region_InitTypeDef mpu = {0};
    mpu.Enable           = MPU_REGION_ENABLE;
    mpu.Number           = MPU_REGION_NUMBER0;
    mpu.BaseAddress      = (uint32_t)&dma_buffer;  /* 需按区域大小对齐 */
    mpu.Size             = MPU_REGION_SIZE_1KB;
    mpu.SubRegionDisable = 0;
    mpu.TypeExtField     = MPU_TEX_LEVEL1;         /* TEX=001 + not-cacheable + not-bufferable */
    mpu.AccessPermission = MPU_REGION_FULL_ACCESS;
    mpu.DisableExec      = MPU_ACCESS_NOT_EXEC;
    mpu.IsShareable      = MPU_ACCESS_NOT_SHAREABLE;
    mpu.IsCacheable      = MPU_ACCESS_NOT_CACHEABLE;  /* 关键 */
    mpu.IsBufferable     = MPU_ACCESS_NOT_BUFFERABLE; /* 关键（配 TEX=001）*/

    HAL_MPU_ConfigRegion(&mpu);
    HAL_MPU_Enable(MPU_PRIVILEGED_DEFAULT);   /* 非特权模式默认 */
}
```

**MPU 区域的属性组合规则**（这一处最容易配错）：

| TEX | C | B | 语义 | 用途 |
|-----|---|---|------|------|
| 0 | 0 | 0 | Strongly-ordered，非缓存 | 外设寄存器（H7 默认已如此） |
| 0 | 0 | 1 | Device，非缓存可缓冲 | 极少手配 |
| **1** | **0** | **0** | **Non-cacheable，System memory** | **DMA 共享缓冲区（推荐）** |
| 1 | 1 | 0 | Write-Through 可缓存 | 需要写穿但又共享的场景 |
| 1 | 1 | 1 | Write-Back 可缓存 | 普通 RAM（H7 默认） |

::: warning TEX=000 且 C=1 是 Reserved 组合
`TEX=000, C=1` 是未定义组合，配出来行为不可预测。写"可缓存"就必须 TEX=1。另外 **区域大小必须是 2 的幂且基地址按该大小对齐**（1 KB 区域要求基地址是 1024 的倍数），否则区域会静默错配。
:::

::: tip 为什么 non-cacheable 比手动 Clean 更好
- 不会漏（漏一次 Clean 就是偶发 bug，最难查）；
- 代码简单，缓冲区一放那个段就永远安全；
- 代价：CPU 访问该缓冲区慢一些（无 Cache 命中），所以只把 **DMA 共享的缓冲区**放 non-cacheable，其它数据保持可缓存。
:::

### 2.3 方案三：用链接段集中管理（工程上最干净）

H7 链接脚本（GNU ld）片段 —— DMA 专用段，配合 MPU 把这段设为 non-cacheable：

```text
DMA_BUFFER (NOLOAD) : {
    . = ALIGN(32);
    __dma_buffer_start = .;
    *(.noncacheable)
    *(.noncacheable.*)
    . = ALIGN(32);
    __dma_buffer_end = .;
} > AXI_SRAM
```

```c
/* 用法：变量声明时打标记，自动落到 non-cacheable 段 */
__attribute__((section(".noncacheable"))) uint8_t spi_rx[2048];
__attribute__((section(".noncacheable"))) uint8_t uart_tx[512];

/* MPU 区域直接用 __dma_buffer_start，大小取整段 */
```

Keil (armlink) 的等价写法：用 `__attribute__((section(".noncacheable")))` + `.sct` 散射文件中给该 section 单独一块区域。

::: tip CubeMX 的 MPU 配置入口
CubeMX 的 **Memory Protection Unit** 页可以直接画区域（基地址/大小/属性），生成 `MX_MPU_Config()`。学习阶段建议先手写一遍理解属性含义，再用 CubeMX 生成减少笔误。
:::

### 2.4 方案四：把缓冲区放 DTCM（H7 特有）

H7 的 **DTCM**（`0x20000000` 起，128 KB）**不经过 Cache 通路**，天然没有一致性问题，而且 CPU 访问延迟最低：

```c
__attribute__((section(".dtcmram"))) uint8_t spi_rx[2048];
```

::: warning DTCM 的局限
部分 DMA 控制器**访问不到 DTCM**（AP1 外设 DMA 通常不能，AHB/AXI DMA 可），所以放 DTCM 前必须查 RM0439 的"DMA accessible memory"表。选错会导致 DMA 完全不动。
:::

**四种方案怎么选**：

| 方案 | 正确性风险 | 性能 | 复杂度 | 适用 |
|------|-----------|------|--------|------|
| 手动 Clean/Invalidate | 高（容易漏一处） | 缓冲区仍可缓存 | 低 | 缓冲区少、传输点少 |
| MPU non-cacheable 段 | 低 | 缓冲区访问变慢 | 中 | **多数情况的推荐** |
| 链接段集中管理 | 低 | 缓冲区访问变慢 | 中（要改 .ld/.sct） | 中大型工程，缓冲区多 |
| 放 DTCM | 低 | **最快** | 中（要确认 DMA 可达） | H7，且 DMA 能访问 DTCM |

> 三种方案的选择：追求简单 → 手动 Clean/Invalidate；追求可靠+性能 → MPU 非缓存区；项目允许 → 数据放非缓存内存。

---

## 三、I-Cache：一个更少人知道但更阴的坑

M7 有 **I-Cache**（4 KB，H743）。正常情况不用管它，但有一类操作会踩到：

```
DMA / memcpy 把一段代码写进 RAM，然后跳过去执行
   → CPU 可能执行 I-Cache 里的**旧指令**（如果那块地址之前执行过）
   → 行为表现为"执行了上一条版本的代码"，极难怀疑到这里
```

典型场景：JIT、动态加载的驱动、把擦除/编程函数拷到 RAM 执行（IAP）、把函数指针表搬进 RAM。

```c
/* 写完代码后、执行前，必须作废 I-Cache */
memcpy((void*)0x20010000, code_img, code_len);
SCB_InvalidateICache();          /* ★ 不清这个可能执行旧代码 */
__DSB(); __ISB();                /* 保证之前的写入完成、流水线清空 */
((void (*)(void))0x20010000)();
```

::: warning `__ISB()` 不能省
即使 I-Cache 已作废，流水线里可能还残留已预取的指令。`DSB`+`ISB` 是"改完内存属性/改完代码后必须同步"的标准收尾。MPU 配置更改之后同样需要。
:::

---

## 四、MPU：内存保护单元

**MPU（Memory Protection Unit）** 允许你把内存划分成若干区域，并给每个区域设定访问权限（可读/写/执行、可缓存性等）。M3/M4/M7 都可能有 MPU，H7 的 M7 MPU 功能更全。

用途：
1. **保护**：禁止用户态访问某些区域（安全/隔离）；
2. **性能**：把 DMA 缓冲区设为 non-cacheable（如上）；
3. **RTOS**：隔离任务内存；
4. **抓 bug**：把未使用区域设为 NO_ACCESS，越界立刻触发异常（见 [调试技巧](/practice/debug-skills)）。

### 4.1 MPU 的关键机制

| 项目 | 说明 |
|------|------|
| 区域数量 | M3/M4：8 个；M7（H743）：**16 个** |
| 区域大小 | 必须是 **2 的幂**，最小 32 字节（ARMv7-M 可扩展到更小） |
| 基地址对齐 | 必须按区域大小对齐（1 KB 区 → 基地址是 1024 倍数） |
| 默认区域 | **优先级 0 的 Background 区域**：不匹配任何配置区域时的行为，默认全访问；可设 `MPU_CTRL.PRIVDEF` 让默认拒绝 |
| 优先级 | 编号越大优先级越高（RASYMMETRIC 位可反转）；H7 支持子区域（subregion）屏蔽 |
| 违规后果 | 触发 **MemManage 异常**（不是 HardFault，前提是没被 HFSR 优先级掩盖） |

::: tip 让越界立刻暴露而不是悄悄跑飞
配一个高优先级 NO_ACCESS 区域覆盖你的内存边界之外，越界访问立刻 MemManage，调试器停在肇事指令上。比"事后猜"高效得多。注意 F103C8（LQFP48）**未集成 MPU**，此招对 F407/H743 有效。
:::

### 4.2 MemManage / BusFault 的区分与启用

默认情况下多数内存错误都升级成 HardFault，信息量少。可以显式打开精确异常：

```c
/* 让 MemManage / BusFault 单独触发，而不是合并进 HardFault */
SCB->SHCSR |= SCB_SHCSR_MEMFAULTENA_Msk | SCB_SHCSR_BUSFAULTENA_Msk;

void MemManage_Handler(void)
{
    uint32_t mmfar = SCB->MMFAR;    /* ★ 出错的地址 */
    uint32_t mmsr  = SCB->MMSR;     /* 哪类错误：权限 / 精确地址有效 */
    (void)mmfar; (void)mmsr;
    __BKPT(0);
}
```

| 状态寄存器 | 关键位 | 含义 |
|-----------|--------|------|
| `SCB->MMSR` | `DACCVIOL` | 权限违规（MPU 拒绝） |
| | `MUNERR` | 区域未配置 |
| | `MMARVALID` | `MMFAR` 里的地址有效 |
| `SCB->BFSR` | `PREPRECIS` | 精确 BusFault（BFAR 有效） |
| `SCB->HFSR` | `VECTORTABLE` | 向量表读取失败（常见于向量表重定位错） |

::: warning 为什么有些错误还是变成 HardFault
如果故障发生在取指/向量表读取阶段，或 Configurable Fault Priority 相关设置导致升级，精确信息会丢失。调试阶段建议开满 MemManage/BusFault/UsageFault 使能：

```c
SCB->SHCSR |= SCB_SHCSR_MEMFAULTENA_Msk | SCB_SHCSR_BUSFAULTENA_Msk
            | SCB_SHCSR_USGFAULTENA_Msk;   /* 除零、未对齐也单独报 */
```
:::

---

## 五、F4 的 ART 与 H7 的 TCM/AXI

### 5.1 F4 的 ART 加速器

F4（168 MHz）没有 Cache，但 Flash 速度跟不上。ST 引入了 **ART（Adaptive Real-Time Memory Accelerator）**，本质是 Flash 缓存/预取加速器，让 168 MHz 下也能"接近零等待"跑。CubeMX 默认开启，不需要手动管理一致性。

```c
/* F407 ART 配置（ART_ACR）*/
FLASH->ACR |= FLASH_ACR_ARTEN;        /* 使能 ART 加速器 */
FLASH->ACR |= FLASH_ACR_PRFTEN;       /* 指令预取 */
FLASH->ACR  = (FLASH->ACR & ~FLASH_ACR_LATENCY_Msk) | (5U << FLASH_ACR_LATENCY_Pos); /* 168MHz 需 5 WS */
```

::: warning ART 不能跨扇区预取
ART 以 Flash 扇区为单位工作。代码在**小扇区之间频繁跳转**（很多小函数散布在多个 16 KB 扇区）时命中率下降，性能会低于预期。优化：把热点函数聚在一起（ linker 的 `.text` 布局 / `__attribute__((section))`）。
:::

### 5.2 H7 的 TCM 与 AXI SRAM

- **TCM**（Tightly-Coupled Memory）：`ITCM`（`0x00000000`，64 KB）和 `DTCM`（`0x20000000`，128 KB），**无 Cache、延迟最低**，由 CPU 直接访问，不经过 Cache。适合放时间关键代码/数据；
- **AXI SRAM**（`0x24000000`，512 KB）：挂在 AXI 总线，经 Cache，适合大块数据缓冲（注意一致性）；
- **SRAM1/2/3**（`0x30000000`，APB1，各 32 KB）：AP1 外设 DMA 可访问；
- 通过 **MPU + 链接脚本** 决定代码/数据放哪。

```c
/* H7 段布局思路（.ld 示例）*/
ITCMRAM : { *(.itcmram) }          /* 时间关键 ISR / 算法 */
DTCMRAM : { *(.dtcmram) }         /* 频繁访问的数据，避开 Cache */
RAM     : { *(.data .bss) }       /* 普通：AXI SRAM */
AXI_DMA_BUF (NOLOAD) : { *(.noncacheable) }   /* DMA 共享缓冲，MPU 设 non-cacheable */
```

::: tip 一个实用组合
把「中断入口 + 时间关键算法」放 ITCM，「DMA 缓冲区」放 AXI SRAM 的 non-cacheable 段，「普通数据」放 DTCM 或 AXI 可缓存区。这是 H7 兼顾性能与正确性的典型布局。
:::

---

## 六、Cache 开关的正确顺序

```c
void Cache_Init(void)
{
    SCB_EnableICache();     /* 上电默认关闭，需显开 */
    SCB_EnableDCache();     /* 使能时会全 invalidate（干净起点）*/
}
```

| 顺序要点 | 原因 |
|---------|------|
| Cache 使能放在**早期**（时钟配好之后、外设工作之前） | 后期开 Cache 会改变已访问内存的缓存状态 |
| MPU 配置必须在 **Cache 使能之前** | Cache 已缓存的行不会因为后来改 MPU 属性而自动作废 |
| 改 MPU 之后执行 `SCB_InvalidateAllCaches()` + `DSB/ISB` | 清掉旧属性下缓存的行 |

::: danger 最常见的 H7 首启动坑
CubeMX 生成的代码里 `MX_MPU_Config()` 在 `SCB_EnableICache/DCache` 之后调用（不同版本顺序不同）。如果你依赖 MPU 决定某段是否缓存，**必须确认顺序**：MPU 先、Cache 后。顺序颠倒会表现为"MPU 配了 non-cacheable 但数据仍然进了 Cache"。
:::

---

## 七、TrustZone（简要）

**TrustZone** 是 ARM 的硬件安全隔离技术，把系统分成"安全/非安全"两个世界。部分 H7（如 H7A3/H7B3）支持；**H743 不支持**。

- 用于安全启动、密钥保护、篡改检测等；
- ST 提供配套的 TZ 库和例程，配置较复杂；
- 若你的 H743 不用安全特性，保持默认关闭即可。

---

## 八、调试与排错

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| H7 DMA 数据错乱 / 半新半旧 | 没做 Cache 一致性处理 | `SCB_CleanDCache_by_Addr` / `SCB_InvalidateDCache_by_Addr`，或 MPU 非缓存段 |
| H7 DMA 读到全 0 或全旧值 | 只 Clean 没 Invalidate（或反之） | 核对方向：发送 Clean、接收 Invalidate |
| 改 A 变量导致 B 变量坏 | Cache line 共享，`_by_Addr` 顺带影响到相邻数据 | 缓冲区 `aligned(32)` + 前后留空隙，或整段 non-cacheable |
| 执行了"旧版本"的代码（动态载入到 RAM） | I-Cache 未作废 | 载入后 `SCB_InvalidateICache()` + `DSB/ISB` |
| MPU 配了 non-cacheable 但仍有缓存迹象 | MPU 配置在 Cache 使能之后 | 调整顺序：MPU 先、Cache 后；改完 MPU 后全 invalidate |
| 程序随机 HardFault（无有用信息） | MemManage/BusFault 未使能，全部升级成 HardFault | 开 `SHCSR` 的三个 FAULTENA 位，读 MMFAR/BFAR |
| MPU 区域不生效 | 大小非 2 的幂 / 基址未对齐 / 区域编号重复 | 核对 BASE、SIZE、REGION 编号 |
| 访问某内存立刻 MemManage | NO_ACCESS 区域覆盖了它，或该内存不在任何允许区域 | 检查区域覆盖是否完整、PRIVDEF 设置 |
| 性能反而变慢 | Cache 频繁失效 / 关键数据在 non-cacheable 区 | 只把 DMA 共享缓冲设非缓存，热点数据保持可缓存 |
| H7 DMA 完全不启动（缓冲区在 DTCM） | 该 DMA 无法访问 DTCM | 查 RM0439 的 DMA 可访问内存表，改放 AXI SRAM / SRAM1-3 |
| 安全功能异常 | 误开 TrustZone 或误配安全属性 | 确认芯片是否支持（H743 不支持） |

---

## 思考题

1. F1 和 H7 最大的差异之一是什么？为什么 H7 需要管理 Cache 一致性而 F1 不用？
2. 发送数据给 DMA 前，为什么要 `Clean`？接收后为什么要 `Invalidate`？反过来用会出什么现象？
3. 用 MPU 把 DMA 缓冲区设为 non-cacheable 相比手动 Clean/Invalidate 有什么优点和代价？
4. MPU 里"non-cacheable 的 System memory"对应 TEX/C/B 是哪一组？为什么 TEX=000 且 C=1 不能用？
5. H7 的 DTCM 为什么没有 Cache 一致性问题？用它有什么前提要核对？
6. 把一段代码 memcpy 进 RAM 再跳过去执行，除了跳转本身还必须做什么？为什么？
7. MPU 与 Cache 的配置顺序为什么重要？
8. H743 支持 TrustZone 吗？

<details>
<summary>参考答案（点击展开）</summary>

1. H7（M7）有 I/D-Cache，F1（M3）没有。因为 H7 主频极高、有缓存，DMA 与 CPU 缓存不同步，所以必须管理一致性；F1 无缓存，CPU 和 DMA 看到的永远是同一份内存。
2. `Clean` 把 CPU 写在 Cache 里的脏数据写回内存，DMA 才能搬新值；接收后 `Invalidate` 丢弃缓存行，CPU 才会从内存重新取 DMA 写的新值。反过来用：发送前 Invalidate → DMA 搬走内存里的旧值（发送内容错）；接收后 Clean → 把 CPU 的旧脏数据写回内存覆盖掉 DMA 结果（收到旧数据）。
3. 优点：不需要每次传输前后手动调用，不会漏；行为稳定、代码干净。代价：CPU 访问该缓冲区变慢（无缓存命中），所以要区分对待，只把 DMA 共享缓冲放非缓存区。
4. TEX=1, C=0, B=0（即 TEX=001）。TEX=000 且 C=1 是 ARMv7-M 的 Reserved 组合，行为不可预测；要可缓存必须 TEX=1。
5. DTCM 是 CPU 直连、不经过 Cache 通路的内存，不存在缓存副本，数据总是最新的。前提：要核对所用 DMA 控制器是否能访问 DTCM（RM0439 的 DMA 可访问内存表），部分 AP1 外设 DMA 无法访问。
6. 必须 `SCB_InvalidateICache()` 然后 `__DSB(); __ISB();`。因为 M7 有 I-Cache，该地址区域之前执行过的旧指令可能仍在缓存中；同时流水线可能已预取旧指令，ISB 保证流水线清空后再取指。
7. Cache 使能后已缓存的内存行不会因为后来修改 MPU 属性而自动作废。若先开 Cache 再配 non-cacheable，之前访问过的行仍以缓存形式存在，表现与预期不符。正确顺序：MPU 先、Cache 后；若中途改 MPU，需全 invalidate 并 DSB/ISB。
8. H743 不支持 TrustZone；支持 TrustZone 的是 H7A3/H7B3 等型号。

</details>
