---
title: IAP / Bootloader 设计
outline: deep
---

# IAP / Bootloader 设计

## 学习目标

读完本章，你应该能够：

- 理解 IAP（应用内编程）的概念与升级通道；
- 设计 Flash 分区方案；
- 处理向量表重定位（VTOR / F1 的替代方案）；
- 写一个完整的跳转函数；
- 用串口 IAP 协议升级固件；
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

## 三、向量表重定位

App 不在 0x08000000 启动，其中断向量表也要跟着搬。Cortex-M 用 **VTOR** 寄存器设置向量表地址：

```c
/* F4/H7：设置向量表偏移 */
SCB->VTOR = FLASH_BASE | 0x2000;   /* App 起始地址 */
```

::: warning F103 没有 VTOR！
F103（Cortex-M3）**没有 VTOR**，无法直接重定位向量表。替代方案：
1. 使用**中断重映射**：在 App 启动时把向量表**复制到 SRAM 起始**，再配置映射；
2. 或每个中断函数手动转发。

实际工程常把向量表拷到 SRAM（`memcpy` 到 0x20000000），再用 `NVIC_SetVectorTable` 或直接映射。
:::

## 四、跳转函数（正确的写法）

从 Bootloader 跳到 App，核心是：

```c
typedef void (*pFunction)(void);

void jump_to_app(uint32_t app_addr)
{
    /* 1. 关闭全局中断，停止 SysTick */
    __disable_irq();
    SysTick->CTRL = 0;

    /* 2. 反初始化可能占用的外设（串口等），避免复位状态冲突 */

    /* 3. 取 App 向量表的前两个字 */
    uint32_t msp = *(volatile uint32_t*)app_addr;          /* 主栈指针 */
    pFunction reset = (pFunction)(*(volatile uint32_t*)(app_addr + 4)); /* 复位向量 */

    /* 4. 设置主栈指针，跳转 */
    __set_MSP(msp);
    reset();    /* 跳到 App 的 Reset_Handler */
}
```

::: warning 常见错误写法
- ❌ 直接 `goto app_addr` —— 那只会跳到一个地址，不会初始化栈和复位流程；
- ❌ 没关中断就跳 —— App 里若中断触发，而向量表还没设好，会跑飞；
- ❌ 没停 SysTick —— App 重新配置时可能与旧 SysTick 冲突。
:::

## 五、串口 IAP 协议

设计一个简单的帧协议：

```
帧格式： 帧头(0xAA 0x55) | 命令 | 数据长度(2) | 数据 | 校验(CRC8)
命令：   0x01=开始升级, 0x02=写数据, 0x03=结束, 0x04=跳转
```

Bootloader 端接收并写 Flash：

```c
void flash_program(uint32_t addr, uint32_t *data, uint32_t len)
{
    /* 1. 解锁 Flash */
    FLASH->KEYR = 0x45670123;
    FLASH->KEYR = 0xCDEF89AB;

    /* 2. 擦除页 */
    while (FLASH->SR & FLASH_SR_BSY) { }
    FLASH->CR |= FLASH_CR_PER;            /* 页擦除 */
    FLASH->AR  = addr;                    /* 擦除页地址 */
    FLASH->CR |= FLASH_CR_STRT;           /* 启动擦除 */
    while (FLASH->SR & FLASH_SR_BSY) { }
    FLASH->CR &= ~FLASH_CR_PER;

    /* 3. 编程（F1 按半字/字编程）*/
    FLASH->CR |= FLASH_CR_PG;
    for (i = 0; i < len; i++) {
        *(volatile uint32_t*)(addr + i*4) = data[i];
        while (FLASH->SR & FLASH_SR_BSY) { }
    }
    FLASH->CR &= ~FLASH_CR_PG;
}
```

## 六、App 侧写 Flash（F1 vs F4 差异）

| 编程单元 | F103 | F407 |
|---------|------|------|
| 编程方式 | 半字/字编程 | 32 位字编程 |
| 页大小 | 1KB | 2KB |
| 寄存器 | FLASH->KEYR/CR/AR | 类似（flash_word 编程） |

```c
/* F4 的 32 位字编程（与 F1 略不同）*/
FLASH_ProgramWord(addr, data);   /* HAL：HAL_FLASH_Program */
```

## 七、CRC 校验

固件传输或写入后做 CRC 校验，防止坏包写入导致变砖：

```c
/* 对固件数据做 CRC32 */
uint32_t crc32(const uint8_t *buf, uint32_t len);
/* 传输完成对比主机发来的 CRC 与本地计算值，一致才跳转 */
```

## 八、双 Bank 升级（H7）

H7 支持**双 Bank**：一个 Bank 运行，另一个 Bank 写入，校验通过后切换，实现"无缝升级 + 升级失败可回滚"。适合要求高的产品。

## 九、调试与排错

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| 跳转后死机 | 没关中断 / VTOR 没设 / SysTick 没停 | 检查跳转函数完整性 |
| | F103 向量表没重定位 | 拷向量表到 SRAM |
| 跳转后串口乱 | 外设未反初始化 | 关闭 Bootloader 用到的外设 |
| 升级写不进 | Flash 没解锁 / 顺序错 | 检查 KEYR 解锁序列 |
| 固件校验失败 | 传输丢包 | 加 CRC + 重传机制 |
| 升级中途断电变砖 | 无防变砖设计 | 用双 Bank/回滚 |

---

## 思考题

1. 为什么要设 VTOR？F103 怎么处理？
2. 跳转函数为什么必须先关中断、停 SysTick？
3. 页擦除和编程的步骤是什么？
4. 为什么升级要 CRC 校验？
5. 双 Bank 升级解决了什么问题？

<details>
<summary>参考答案（点击展开）</summary>

1. VTOR 告诉 CPU 中断向量表在哪，App 不在 0 启动必须重定位。F103 无 VTOR，需把向量表拷到 SRAM 再映射。
2. 关中断避免跳转瞬间中断触发而向量表未就绪；停 SysTick 避免与 App 重新配置冲突。
3. 解锁 Flash → 等不忙 → 选页擦除 → 启动擦除 → 等完成 → 选编程 → 逐字写 → 等完成。
4. 防止传输或写入损坏导致固件不可用、芯片变砖；CRC 是低成本的有效校验。
5. 双 Bank 让一个 Bank 运行、另一个写入，校验通过再切换，升级失败可回滚，保证系统可用性。

</details>
