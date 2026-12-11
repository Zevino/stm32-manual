---
title: Cache、MPU 与 TrustZone
outline: deep
---

# Cache、MPU 与 TrustZone

## 学习目标

读完本章，你应该能够：

- 解释为什么只有 M7（H7）需要 Cache，F1/F4 为什么没有；
- 理解 D-Cache 与 DMA 数据不一致的原因和三种解决方式；
- 配置一段 MPU 区域为 non-cacheable；
- 说清 F4 的 ART 加速器与 H7 的 TCM/AXI SRAM 的差异；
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

```c
/* 发送方向：CPU 填好 tx_buf，交给 DMA 发 */
SCB_CleanDCache();                       // 把 Cache 脏数据写回内存
HAL_SPI_Transmit_DMA(&hspi1, tx_buf, len);

/* 接收方向：DMA 写 rx_buf，CPU 读取 */
SCB_InvalidateDCache();                  // 使 Cache 失效，重新读内存
HAL_SPI_Receive_DMA(&hspi1, rx_buf, len);
```

### 2.2 解决方案二：MPU 把缓冲区设为 non-cacheable（推荐）

用 MPU 把 DMA 缓冲区所在的内存段标记为"不可缓存"，CPU 每次都直接读写内存，彻底绕开一致性问题：

```c
void MPU_Config_NonCacheable(void)
{
    MPU_Region_InitTypeDef mpu = {0};
    mpu.Enable           = MPU_REGION_ENABLE;
    mpu.Number           = MPU_REGION_NUMBER0;
    mpu.BaseAddress      = (uint32_t)&dma_buffer;  /* 需 32 字节对齐 */
    mpu.Size             = MPU_REGION_SIZE_1KB;
    mpu.SubRegionDisable = 0;
    mpu.TypeExtField     = MPU_TEX_LEVEL1;
    mpu.AccessPermission = MPU_REGION_FULL_ACCESS;
    mpu.DisableExec      = MPU_ACCESS_NOT_EXEC;
    mpu.IsShareable      = MPU_ACCESS_NOT_SHAREABLE;
    mpu.IsCacheable      = MPU_ACCESS_NOT_CACHEABLE;  /* 关键 */
    mpu.IsBufferable     = MPU_ACCESS_BUFFERABLE;

    HAL_MPU_ConfigRegion(&mpu);
    HAL_MPU_Enable(MPU_PRIVILEGED_DEFAULT);   /* 非特权模式默认 */
}
```

### 2.3 方案三：避免 Cache（最省事但受限）

把缓冲区定义到 **non-cacheable 的 TCM/外设 SRAM**（H7），或干脆让数据足够"少/新"。

> 三种方案的选择：追求简单 → 手动 Clean/Invalidate；追求可靠+性能 → MPU 非缓存区；项目允许 → 数据放非缓存内存。

---

## 三、MPU：内存保护单元

**MPU（Memory Protection Unit）** 允许你把内存划分成若干区域，并给每个区域设定访问权限（可读/写/执行、可缓存性等）。M3/M4/M7 都可能有 MPU，H7 的 M7 MPU 功能更全。

用途：
1. **保护**：禁止用户态访问某些区域（安全/隔离）；
2. **性能**：把 DMA 缓冲区设为 non-cacheable（如上）；
3. **RTOS**：隔离任务内存。

---

## 四、F4 的 ART 与 H7 的 TCM/AXI

### 4.1 F4 的 ART 加速器

F4（168 MHz）没有 Cache，但 Flash 速度跟不上。ST 引入了 **ART（Adaptive Real-Time Memory Accelerator）**，本质是 Flash 缓存/预取加速器，让 168 MHz 下也能"接近零等待"跑。CubeMX 默认开启，不需要手动管理一致性。

### 4.2 H7 的 TCM 与 AXI SRAM

- **TCM**（Tightly-Coupled Memory）：`ITCM`（指令）和 `DTCM`（数据），**无 Cache、延迟最低**，由 CPU 直接访问，不经过 Cache。适合放时间关键代码/数据；
- **AXI SRAM**：挂在 AXI 总线，经 Cache，适合大块数据缓冲（注意一致性）；
- 通过 **MPU/链接脚本** 选择数据放哪。

```c
/* 在链接脚本(.ld)中可把数据段放到 DTCM，避开 Cache 一致性 */
/* H7 例：.dtcmram 段 */
```

---

## 五、TrustZone（简要）

**TrustZone** 是 ARM 的硬件安全隔离技术，把系统分成"安全/非安全"两个世界。部分 H7（如 H7A3/H7B3）支持；**H743 不支持**。

- 用于安全启动、密钥保护、篡改检测等；
- ST 提供配套的 TZ 库和例程，配置较复杂；
- 若你的 H743/H7A3 不用安全特性，保持默认关闭即可。

---

## 六、调试与排错

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| H7 DMA 数据错乱 | 没做 Cache 一致性处理 | Clean/Invalidate DCache 或用 MPU 非缓存区 |
| 程序随机 HardFault | MPU 配置错误、越权访问 | 检查 MPU 区域权限与大小 |
| 性能反而变慢 | Cache 频繁失效（未命中） | 检查数据布局、是否开了 Cache |
| 安全功能异常 | 误开 TrustZone | 确认芯片是否支持、是否误配置 |

---

## 思考题

1. F1 和 H7 最大的差异之一是什么？为什么 H7 需要管理 Cache 一致性而 F1 不用？
2. 发送数据给 DMA 前，为什么要 `SCB_CleanDCache()`？接收后为什么要 `InvalidateDCache()`？
3. 用 MPU 把 DMA 缓冲区设为 non-cacheable 相比手动 Clean/Invalidate 有什么优点？
4. H7 的 DTCM 为什么没有 Cache 一致性问题？
5. H743 支持 TrustZone 吗？

<details>
<summary>参考答案（点击展开）</summary>

1. H7（M7）有 D-Cache，F1（M3）没有。因为 H7 主频极高、有缓存，DMA 与 CPU 缓存不同步，所以必须管理一致性；F1 无缓存，无此问题。
2. `CleanDCache()` 把 CPU 写在 Cache 里的数据写回内存，DMA 才能搬新值；接收后 `InvalidateDCache()` 使缓存失效，CPU 才读内存里的新值。
3. 无需在每次传输前后手动调用，减少出错；性能也更稳定；代码更干净。
4. DTCM 是 CPU 直连、不经过 Cache 的内存，所以不存在缓存一致性问题，数据总是最新的。
5. H743 不支持 TrustZone；需要 TrustZone 的是 H7A3/H7B3 等型号。

</details>
