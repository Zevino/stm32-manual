---
title: FreeRTOS 移植与任务设计
outline: deep
---

# FreeRTOS 移植与任务设计

## 学习目标

读完本章，你应该能够：

- 说清轮询、中断+状态机、RTOS 三种架构各自的极限，判断项目该用哪一种；
- 画出 FreeRTOS 任务的就绪/运行/阻塞/挂起状态图，并解释 TCB 与任务栈各存什么；
- 在 CubeMX 中把 FreeRTOS 集成进 F103 工程，并估算 20 KB RAM 到底能开几个任务；
- 写出任务创建、队列通信（串口接收任务 → 处理任务）的完整可运行代码；
- 说清中断里为什么绝对不能调普通版 FreeRTOS API，`FromISR` 版本与端口切换请求如何配合；
- 解决 SysTick 被 FreeRTOS 接管后 HAL 的 `uwTick` 停摆这一经典坑；
- 用 `uxTaskGetStackHighWaterMark` 做栈溢出检测，按排错表定位任务不调度、HardFault 等问题。

---

## 一、为什么需要 RTOS：三种架构的极限

### 1.1 轮询（超级循环）

```c
while (1) {
    Key_Scan();       // 按键扫描      —— 必须每次都跑到
    UART_Poll();      // 串口轮询收发  —— 漏一次就丢字节
    Sensor_Read();    // 传感器读取    —— 有严格周期
    LCD_Update();     // 刷屏          —— 耗时最长
}
```

**极限**：所有逻辑共享一个执行流，任何一个环节阻塞（比如 `Sensor_Read` 里等 ADC 转换 40 ms），后面全部延迟。任务一多，`while` 里塞满 `if (flag)`，时序互相干扰，**周期性逻辑被非周期逻辑拖垮**。

### 1.2 中断 + 状态机

```c
/* 中断只做置标志，主循环跑状态机 —— 这是裸机的"完全体" */
void USART1_IRQHandler(void) {
    rx_buf[rx_len++] = USART1->DR;   // 只搬数据
    rx_flag = 1;
}
```

**极限**：

- 状态机复杂度爆炸：3 个外设 × 各自 5 个状态 = 15 个状态的转移表，改一处牵动全身；
- **优先级天然固定**：中断优先级就是一切的优先级，无法"运行中调整"；
- 数据共享要靠 `volatile` + 手工关中断保护，容易漏；
- 无法阻塞等待——"等 1 秒后再做"必须自己记 tick 数，写一堆时间戳比较代码。

### 1.3 RTOS 什么时候才值得上

| 判据 | 用轮询/状态机 | 上 FreeRTOS |
|------|--------------|-------------|
| 外设/任务数量 | ≤ 3 个慢速外设 | ≥ 4 个且周期/时限各不相同 |
| 是否有"等待" | 全靠非阻塞 | 需要 `vTaskDelay(200)` 式阻塞等待 |
| 开发效率诉求 | 逻辑线性、总量 < 2000 行 | 逻辑并行、多人分工、后续会持续膨胀 |
| RAM 开销 | ≈ 0 | 每任务栈 128~512 B + TCB ≈ 80 B + 就绪表 |
| 实时性 | 中断天然最快 | 需要明确的优先级抢占模型 |

::: warning 别为了用而用
512 B RAM 的器件、或者"点灯 + 读个传感器"的项目，上 RTOS 纯属负担——调度器本身约 5~10 KB Flash + 几百字节 RAM，而裸机方案一分钱不花。**先问"轮询真的扛不住了吗"，再决定。**
:::

### 1.4 任务模型：TCB 与任务栈

每个任务 = **一段独立的函数 + 一个独立的栈 + 一份 TCB（任务控制块）**：

```mermaid
graph TD
    A[TCB 任务控制块<br/>栈指针 / 优先级 / 状态 / 事件链表] --> B[任务栈 RAM 区域<br/>局部变量 / 函数调用链 / 中断现场]
    B --> C[任务函数<br/>void TaskFunc void *]
    D[就绪链表] --> A
    E[阻塞链表 vTaskDelay/队列] --> A
```

- **TCB**（`tskTCB`，约 80~100 字节）：存任务栈顶指针 `pxTopOfStack`、优先级 `uxPriority`、状态、等待的事件链表节点、`uxStackHighWaterMark` 等；
- **任务栈**：每个任务一份，`main` 的栈不再是唯一栈。**任务局部变量、函数返回地址、被调用者的现场全在这块栈上**——栈小了必然 HardFault；
- **调度器**：`vTaskStartScheduler()` 后，PendSV 负责上下文切换，SysTick 负责时间片心跳。

### 1.5 任务四状态

```mermaid
stateDiagram-v2
    [*] --> 就绪 : xTaskCreate
    就绪 --> 运行 : 调度器选中（同优先级时间片轮转）
    运行 --> 就绪 : 被更高优先级抢占 / 时间片用完
    运行 --> 阻塞 : vTaskDelay / 等队列 / 等信号量
    阻塞 --> 就绪 : 超时或事件到达
    运行 --> 挂起 : vTaskSuspend
    挂起 --> 就绪 : vTaskResume
    阻塞 --> 挂起 : vTaskSuspend
```

要点：

- **阻塞**是主动的（等事件/延时），**挂起**是被动的（被别人或自己冻结，不占 CPU 也不占事件）；
- 同优先级任务按 tick **时间片轮转**（`configUSE_TIME_SLICING` 默认开）；
- 高优先级就绪即抢占——**优先级数字越大越高**（与 NVIC 相反，这是新手第一坑）。

---

## 二、CubeMX 集成 FreeRTOS（F103C8T6）

### 2.1 集成步骤

1. **Pinout & Configuration → Middleware → FREERTOS**，Interface 选 `CMSIS_V1`（F1 的 CubeF1 只提供 v1，API 是 `osThreadNew` 那套）；
2. Configuration → Tasks and Queues：默认会生成 `defaultTask`，可先删掉；
3. **时钟树**：依旧配到 72 MHz，CubeMX 会自动把 `configCPU_CLOCK_HZ` 设为系统时钟；
4. 生成代码后，`app_freertos.c` 里 `MX_FREERTOS_Init()` 创建任务，`main.c` 中 `osKernelStart()`（等价 `vTaskStartScheduler()`）；
5. **检查 3 个宏**（`FreeRTOSConfig.h`）：

| 宏 | 建议值 | 为什么 |
|----|--------|--------|
| `configTOTAL_HEAP_SIZE` | 7168（F103） | 见 2.2 内存估算 |
| `configMINIMAL_STACK_SIZE` | 128（单位是 **Word**！） | 128×4 = 512 B，仅够空闲任务 |
| `configUSE_16_BIT_TICKS` | 0 | 用 32 位 tick，否则 32 天溢出 |
| `configMAX_PRIORITIES` | 5~7 | 每级占就绪表一个链表头，别开 32 |

::: warning 栈深度的单位是 Word 不是 Byte
`configMINIMAL_STACK_SIZE=128` 表示 128 个 32 位字 = 512 字节。在 CubeMX 里填栈大小（Words）时同理：填 128 是 512 B，填 128 B 的话任务一跑就 HardFault。
:::

### 2.2 F103C8 的 20 KB RAM 能跑几个任务？

F103C8T6：**20 KB SRAM**（其中约 2 KB 被 CCM 以外的向量表、堆、HAL 变量占用，实际可用 ≈ 18 KB）。逐项算账：

| 开销项 | 计算 | 占用 |
|--------|------|------|
| 堆（FreeRTOS 动态创建任务用） | `configTOTAL_HEAP_SIZE` | 7168 B |
| 空闲任务栈 | `configMINIMAL_STACK_SIZE` = 128 Word | 512 B |
| TCB（每任务） | 实测 `uxTaskGetTaskNumber` 前后堆差 | ≈ 92 B/个 |
| Timer 任务（开软件定时器才要） | 128 Word + TCB | ≈ 604 B |
| 应用任务栈 × N | 每个 128~256 Word | 512~1024 B/个 |
| HAL/全局变量/主栈 | 静态占用 | ≈ 2~3 KB |

**估算结论**：

```
7168(堆) + 512(空闲) + 604(定时器) + 3000(全局) ≈ 11.3 KB
剩余 ≈ 7 KB → 每任务按 512 B 栈 + 92 B TCB ≈ 604 B
→ 约可再开 11 个任务（理论值）
```

**工程实际建议：4~6 个任务，每个栈 128~256 Word，堆开 7 KB。** 留 30% 余量给峰值时刻（printf、浮点运算、中断嵌套现场）。超出后 `xTaskCreate` 返回 `pdFAIL`，必须检查返回值：

```c
if (xTaskCreate(TaskFunc, "name", 128, NULL, 2, NULL) != pdPASS) {
    /* 创建失败：堆不够。静默失败会让"任务没跑"很难查 */
    Error_Handler();
}
```

### 2.3 栈溢出检测（三件套，必须全开）

| 机制 | `FreeRTOSConfig.h` 宏 | 作用 |
|------|----------------------|------|
| 方法一：填充模式 | `configCHECK_FOR_STACK_OVERFLOW = 1` | 入栈时保留 0xA5A5A5A5，切换时检测栈尾 20 字节是否被写花 |
| 方法二：指针比较 | `configCHECK_FOR_STACK_OVERFLOW = 2` | 额外比较 `pxTopOfStack` 是否越出栈边界 |
| 方法三：运行期水位 | 任务里周期调 `uxTaskGetStackHighWaterMark(NULL)` | 返回**剩余最小值（Word）**，接近 0 就要扩栈 |

```c
/* 方法三的正确用法：数值 = 从没用过的最小剩余量，越小越危险 */
void TaskFunc(void *arg) {
    for (;;) {
        UBaseType_t water = uxTaskGetStackHighWaterMark(NULL);
        /* 水位 < 16 Word(64B) 就报警：printf、数组操作会瞬间吃掉几十字节 */
        if (water < 16) { LED_Alarm_On(); }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
```

触发检测后进入 `vApplicationStackOverflowHook()`——**在这里挂断点**，用调试器看当前 `pxCurrentTCB` 指向哪个任务（名字在 TCB 偏移处），就知道谁把栈吃穿了。

---

## 三、代码实战

### 3.1 任务创建：CubeMX 生成版 vs 手写版

::: code-group

```c [HAL/CubeMX 版 · app_freertos.c]
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"

/* 句柄放全局，别的模块才能发消息给它 */
QueueHandle_t xUartRxQueue;
TaskHandle_t  xProcessTaskHandle;

static void ProcessTask(void *arg);   /* 前置声明：创建时引用在后 */

/* CubeMX 会在 osKernelStart 前调用它（CMSIS 包装） */
void MX_FREERTOS_Init(void)
{
    /* 1. 先建队列：8 个元素 × 每元素 1 字节（串口帧）。
     *    队列必须在任务创建前就绪，否则任务启动瞬间发消息会失败 */
    xUartRxQueue = xQueueCreate(8, sizeof(uint8_t));
    configASSERT(xUartRxQueue != NULL);   /* 建不出直接断言，别带病运行 */

    /* 2. 创建任务：函数名、名字(调试用)、栈深度(Word!)、参数、优先级、句柄 */
    xTaskCreate(ProcessTask,   "Process", 256, NULL, 2, &xProcessTaskHandle);
    xTaskCreate(UartRxTask,    "UartRx",  192, NULL, 3, NULL);   /* 收包优先级更高 */
    xTaskCreate(BlinkTask,     "Blink",   128, NULL, 1, NULL);   /* 慢活放低优先级 */
}

static void ProcessTask(void *arg)
{
    uint8_t byte;
    (void)arg;
    for (;;) {
        /* 阻塞等待：没数据时任务睡眠，CPU 让给别人 —— 这就是 RTOS 的意义 */
        if (xQueueReceive(xUartRxQueue, &byte, portMAX_DELAY) == pdTRUE) {
            HandleByte(byte);
        }
    }
}
```

```c [寄存器视角 · 手写 main]
#include "stm32f103xb.h"
#include "FreeRTOS.h"
#include "task.h"

/* 不用 CubeMX 时，手动完成三件事：
 * 1) HAL_Init 与 FreeRTOS 抢 SysTick 的问题见 3.3
 * 2) 创建任务
 * 3) 启动调度器（永不返回） */
void App_Init(void)
{
    HAL_Init();
    GPIO_Init();

    xTaskCreate(TaskA, "A", 128, NULL, 2, NULL);
    xTaskCreate(TaskB, "B", 128, NULL, 1, NULL);

    vTaskStartScheduler();      /* 内部创建空闲任务并开启 SysTick，之后不返回 */

    /* 走到这里 = 堆不够，创建空闲任务失败（见排错表） */
    for (;;) { }
}
```

:::

### 3.2 队列通信：串口接收任务 → 处理任务（完整例程）

设计：`UartRxTask` 用中断驱动接收，ISR 把字节塞进队列；任务只做组帧与业务。**ISR 和任务之间的一切数据传递都走队列，不共享裸数组**。

```c
#include "stm32f103xb.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"

#define RX_QUEUE_LEN   64          /* 队列深度：突发一帧 32 字节也不丢 */

QueueHandle_t xRxQueue;

/* ---------- 1. 串口初始化（115200-8N1，PA9/PA10） ---------- */
void USART1_Init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_IOPAEN | RCC_APB2ENR_USART1EN;
    (void)RCC->APB2ENR;

    /* PA9 复用推挽（TX）、PA10 浮空输入（RX），详见 /peripherals/uart */
    GPIOA->CRH &= ~(0xFU << (9 * 4));
    GPIOA->CRH |=  (0xBU << (9 * 4));
    GPIOA->CRH &= ~(0xFU << (10 * 4));
    GPIOA->CRH |=  (0x4U << (10 * 4));

    USART1->BRR = 72000000U / 115200U;   /* 72MHz/115200 ≈ 625 = 0x271 */
    USART1->CR1 = USART_CR1_TE | USART_CR1_RE | USART_CR1_UE | USART_CR1_RXNEIE;
    /* 开 NVIC：USART1 在 EXTI4~15 向量上，优先级必须 ≥ configMAX_SYSCALL... 之下，
     * 即抢占优先级数值 ≥ configMAX_SYSCALL_INTERRUPT_PRIORITY 的掩码值，
     * 否则进 ISR 调 FromISR API 会触发 configASSERT */
    NVIC_SetPriority(USART1_IRQn, 6);
    NVIC_EnableIRQ(USART1_IRQn);
}

/* ---------- 2. 中断服务函数：只搬数据 + FromISR 入队 ---------- */
void USART1_IRQHandler(void)
{
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;   /* 必须初始化为 FALSE */

    if (USART1->SR & USART_SR_RXNE) {
        uint8_t byte = (uint8_t)USART1->DR;          /* 读 DR 自动清 RXNE */

        /* ✅ FromISR 版本：内部不做阻塞、不切换、可能触发中断级上下文检查 */
        xQueueSendFromISR(xRxQueue, &byte, &xHigherPriorityTaskWoken);

        /* 如果被唤醒的任务比当前更高优先级，请求 PendSV 立即切换。
         * 不调这一句，任务要等到下一次 SysTick（最多 1ms）才跑 —— 时序变差 */
        portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
    }
}

/* ---------- 3. 接收任务：组帧 ---------- */
void UartRxTask(void *arg)
{
    static uint8_t frame[32];
    uint8_t len = 0;
    (void)arg;

    for (;;) {
        uint8_t byte;
        /* 10ms 超时：便于做"帧间隔"判断（串口帧间 >10ms 认为一帧结束） */
        if (xQueueReceive(xRxQueue, &byte, pdMS_TO_TICKS(10)) != pdTRUE) {
            if (len > 0) { DispatchFrame(frame, len); len = 0; }
            continue;
        }
        if (len < sizeof(frame)) {
            frame[len++] = byte;
        } else {
            len = 0;                 /* 溢出丢弃，防止越界写 */
        }
    }
}

/* ---------- 4. 处理任务：与接收解耦 ---------- */
void ProcessTask(void *arg)
{
    (void)arg;
    for (;;) {
        /* 等事件组/信号量（此处示意"有完整帧"的事件） */
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        /* 业务处理：耗时 50ms 也不会卡住串口接收（接收任务优先级更高） */
        DoBusiness();
    }
}
```

**为什么这么分工**：

- ISR 里**绝不能**做组帧、解析——中断上下文占用时间过长会丢后续字节，还会阻塞低优先级中断；
- 队列满时 `xQueueSend`（任务版）会阻塞，`xQueueSendFromISR` 则**直接返回失败**——所以 ISR 里队列要开大一点，且必须检查返回值决定是否计数丢包。

### 3.3 经典坑一：中断里绝对不能调普通版 API

| 场景 | 正确 API | 错误 API |
|------|---------|---------|
| ISR 里发队列 | `xQueueSendFromISR()` | `xQueueSend()` ❌ |
| ISR 里给任务发通知 | `xTaskNotifyFromISR()` | `xTaskNotify()` ❌ |
| ISR 里释放信号量 | `xSemaphoreGiveFromISR()` | `xSemaphoreGive()` ❌ |
| 任务里延时 | `vTaskDelay()` | ——（ISR 里调 `vTaskDelay` 同样非法） |
| ISR 里挂起任务 | `vTaskSuspendFromISR()`（v10+） | `vTaskSuspend()` ❌ |

**为什么**：普通版 API 在拿不到队列锁时会**把当前任务移入阻塞链表并触发 PendSV 切换**。ISR 没有"任务"可切换（或正在某个任务的临界区里），这套机制会直接破坏就绪链表 → `configASSERT` 或 HardFault。

**端口切换请求的完整链路**：

```
xQueueSendFromISR(..., &xHigherPriorityTaskWoken)
        │  若唤醒的任务优先级 > 当前任务 → 置 pdTRUE
        ▼
portYIELD_FROM_ISR(xHigherPriorityTaskWoken)
        │  展开为：置 SCB->ICSR 的 PENDSVSET 位
        ▼
PendSV 异常（最低优先级）触发 → 保存当前上下文 → 从就绪表选最高优先级 → 恢复
```

::: danger 双重错误示范
```c
void USART1_IRQHandler(void) {
    xQueueSend(xQueue, &d, 0);        /* ❌ 任务版 API，可能触发阻塞调度 */
    vTaskDelay(10);                    /* ❌ ISR 里延时，直接断言/死机 */
}
```
:::

### 3.4 经典坑二：SysTick 被 FreeRTOS 接管，HAL 的 `uwTick` 停摆

**这是移植后最常见的"能编译、跑起来却到处卡死"的坑**，必须细讲。

**背景**：

- HAL 的时间基准 `HAL_GetTick()` 读全局变量 `uwTick`，它由 `SysTick_Handler()` 里 `HAL_IncTick()` 递增；
- FreeRTOS 启动后也用 **SysTick** 做心跳，并且 `vTaskStartScheduler()` 会**重新配置 SysTick**（改重装载值为 `configCPU_CLOCK_HZ / configTICK_RATE_HZ`）；
- 如果你的 `SysTick_Handler()` 被 CubeMX 改成调 `xPortSysTickHandler()`（或 HAL 里 `HAL_SYSTICK_IRQHandler`），两条链路互相挤占，结果是：

**症状**：`HAL_UART_Transmit(..., timeout)` 永远超时返回 `HAL_TIMEOUT`、`HAL_Delay(100)` 变成死等、`HAL_GetTick()` 恒为 0。

**解决方案（三选一，推荐第一种）**：

::: code-group

```c [方案一 · HAL 改用 TIM6 时基 ✅ 推荐]
/* CubeMX：Middleware → FREERTOS 勾上后，
 * System Core → SYS → Timebase Source 选 TIM6（HAL_TimeBase）。
 * CubeMX 会自动生成：
 *   - MX_TIM6_Init()：定时器每 1ms 中断一次
 *   - HAL_TIM_PeriodElapsedCallback → HAL_IncTick()
 *   - SysTick_Handler 只留给 FreeRTOS
 *
 * 寄存器版等价实现（F103，TIM6 挂 APB1）：
 */
void HAL_TIM6_Init_1ms(void)
{
    RCC->APB1ENR |= RCC_APB1ENR_TIM6EN;
    (void)RCC->APB1ENR;
    TIM6->PSC  = 72 - 1;        /* 72MHz / 72 = 1MHz 计数频率 */
    TIM6->ARR  = 1000 - 1;      /* 1MHz / 1000 = 1kHz → 1ms 一次 */
    TIM6->DIER |= TIM_DIER_UIE; /* 更新中断使能 */
    TIM6->CR1  |= TIM_CR1_CEN;
    NVIC_SetPriority(TIM6_IRQn, 7);   /* 数值要 ≥ maxsyscall，别抢 RTOS */
    NVIC_EnableIRQ(TIM6_IRQn);
}
void TIM6_IRQHandler(void) { HAL_TIM_IRQHandler(&htim6); }
/* HAL_TIM_PeriodElapsedCallback 里 HAL_IncTick() —— CubeMX 已生成 */
```

```c [方案二 · 手动两段式 HAL_IncTick]
/* 如果不想动时间基准：让 SysTick_Handler 同时喂两边 */
void SysTick_Handler(void)
{
    HAL_IncTick();              /* 先喂 HAL（几条指令，可忽略） */
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        xPortSysTickHandler();  /* 调度器没跑之前不能调，会空指针 */
    }
}
/* 代价：FreeRTOS 重配 SysTick 后重装载值仍正确（两者都用 1ms），
 * 但 HAL 时钟精度受 tick 累积影响，长延时误差略大 */
```

```c [方案三 · 纯寄存器 HAL_GetTick]
/* 不用 HAL 的 tick，直接读 SysTick 当前值 + 自己的计数 */
static volatile uint32_t s_ms = 0;
void SysTick_Handler(void) { s_ms++; xPortSysTickHandler(); }
uint32_t HAL_GetTick(void) { return s_ms; }
/* 缺点：__HAL_RCC... 里的忙等、HAL_Delay 逻辑都依赖它，需自建一套 */
```

:::

::: warning 还有一个连带坑
把 Timebase 改成 TIM6 后，`HAL_Init()` 的职责变了：CubeMX 生成的 `HAL_Init()` 会调 `HAL_InitTick()` 去初始化 TIM6。**如果时钟树改过（比如 72→8 MHz），TIM6 的 PSC/ARR 必须重算**，否则 `uwTick` 走速不对，所有超时全乱。检查方法：暂停程序，看 `uwTick` 每毫秒是否 +1。
:::

### 3.5 信号量 / 互斥量与优先级反转

::: code-group

```c [互斥量保护共享资源]
SemaphoreHandle_t xI2cMutex;

void App_Init(void)
{
    /* 二值信号量 vs 互斥量：
     * 互斥量额外带"优先级继承"，能防优先级反转 —— 共享资源必须用它 */
    xI2cMutex = xSemaphoreCreateMutex();
}

void TaskA(void *arg)   /* 优先级 3 */
{
    for (;;) {
        if (xSemaphoreTake(xI2cMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            I2C_ReadSensor();       /* 独占 I2C 总线，5ms */
            xSemaphoreGive(xI2cMutex);
        }
        vTaskDelay(pdMS_TO_TICKS(200));
    }
}
```

```c [二值信号量做"任务通知事件"]
SemaphoreHandle_t xDataReady;

void EXTI0_IRQHandler(void)
{
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(xDataReady, &woken);   /* ISR 只"敲门" */
    portYIELD_FROM_ISR(woken);
}

void TaskB(void *arg)
{
    for (;;) {
        if (xSemaphoreTake(xDataReady, pdMS_TO_TICKS(1000)) == pdTRUE) {
            ReadAdcAndStore();      /* 真正的活在任务里干 */
        }
    }
}
```

:::

**优先级反转是怎么发生的**（必须理解，面试高频）：

```
时刻 t0: 低优先级任务 L 拿到互斥量 M
时刻 t1: 中优先级任务 H 就绪，抢占 L（L 还没释放 M）
时刻 t2: 高优先级任务 H 要拿 M —— 拿不到，阻塞
        → H 在等 L，而 L 被 H 自己压着永远跑不了 → H 反被"低优先级"阻塞！
        （火星探路者 1997 年死机的经典原因）
```

**解决**：互斥量的**优先级继承**——H 阻塞等 M 时，L 临时被提升到 H 的优先级，跑完释放 M 后恢复。所以：

- 共享资源 → **必须 `xSemaphoreCreateMutex()`**，不能用二值信号量；
- 反转仍可能发生（L 持锁时被**更高**的中断级打断），彻底方案是**缩短临界区**；
- `xSemaphoreCreateRecursiveMutex()` 用于同任务可能重复加锁的场景。

### 3.6 软件定时器

```c
TimerHandle_t xBeatTimer;

/* 回调在 Timer 服务任务（tmr 的优先级，默认最高）里执行，
 * 所以回调里不能 vTaskDelay，只能做短操作 */
static void BeatCallback(TimerHandle_t xTimer)
{
    (void)xTimer;
    GPIOA->BSRR = (1U << 5);           /* 翻转心跳灯 */
    GPIOA->BSRR = (1U << (5 + 16));
}

void App_Init(void)
{
    /* 自动重载定时器：500ms 周期，pdTRUE = 周期模式 */
    xBeatTimer = xTimerCreate("beat", pdMS_TO_TICKS(500),
                              pdTRUE, NULL, BeatCallback);
    xTimerStart(xBeatTimer, 0);
}
```

| 参数 | 含义 |
|------|------|
| `pdMS_TO_TICKS(500)` | 周期（tick 为 1ms 时 = 500 tick） |
| `pdTRUE` / `pdFALSE` | 自动重载 / 单次 |
| 回调运行上下文 | **Timer 服务任务**，不是中断 |
| 适用 | 心跳、超时判断；**不适合微秒级定时**（受 tick 精度限制） |

微秒级/精确周期请用硬件定时器（`/peripherals/timer`），RTOS 定时器只到 ms 级。

---

## 四、系列差异与资源对比

| 项目 | F103C8 (F1) | F407VG (F4) | H743VIT (H7) |
|------|-------------|-------------|--------------|
| RAM | 20 KB，无 CCM | 192 KB + 64 KB CCM | 1 MB（DTCM 128 KB 适合跑任务） |
| 建议任务数 | 4~6 | 10~20 | 20+（可跑网络协议栈） |
| 每任务默认栈 | 128~256 Word | 256~512 Word | 512~1024 Word（带 float/printf 要更多） |
| FPU 上下文 | 无（M3 不带 FPU） | M4F：`configENABLE_FPU` + 对齐 8 字节 | M7：额外要管 Cache 一致性（MPU/SCB->CACR） |
| CubeMX RTOS | CMSIS-RTOS v1 (FreeRTOS) | v1 / v2 可选 | v2 |
| 中断优先级位数 | 4 位（0~15） | 4 位（F407）/ 8 位（F429+） | 8 位 |
| SysTick 冲突 | 有（见 3.4） | 有（同样把 Timebase 改 TIM6） | 有，且 D1 域时钟更复杂 |

::: tip H7 特别提醒
H7 上 FreeRTOS 的 tick 时钟要按 `configCPU_CLOCK_HZ` 填 **内核时钟**（如 480 MHz）而不是总线时钟，填错 tick 会快/慢几十倍；任务栈和队列缓冲区尽量放 **DTCM**（0x2000_0000），放 AXI SRAM 要注意 DMA 一致性（见 `/core/cache-mpu`）。
:::

---

## 五、调试与排错

### 5.1 排错表

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| 上电死在 `vTaskStartScheduler()` 后 | 堆不够创建空闲任务 | `configTOTAL_HEAP_SIZE` 调大；查 `xTaskCreate` 返回值是否 `pdFAIL` |
| 任务完全不调度，只跑 `main` 后的代码 | ① 忘了 `vTaskStartScheduler()`；② 调度前 `HAL_Delay()` 死等（uwTick 没走） | 断点看是否进入 `vTaskStartScheduler`；检查 `uwTick` 是否递增（3.4） |
| 程序进 HardFault，栈顶指向 0xA5A5A5A5 | **任务栈溢出**（栈填充模式特征值被打进栈里） | `configCHECK_FOR_STACK_OVERFLOW=2`；`uxTaskGetStackHighWaterMark` 查水位；把该任务栈 ×2 |
| `configASSERT` 触发，打印 `pxCurrentTCB` | ISR 里调了普通版 API / 中断优先级高于 maxsyscall | 见 3.3 表；检查 `NVIC_SetPriority` 数值 |
| `HAL_Delay(1000)` 变成永远不返回 | SysTick 被 FreeRTOS 接管，`uwTick` 不涨 | Timebase 改 TIM6（3.4 方案一） |
| 任务优先级配了但没按预期抢占 | FreeRTOS **数字大=高优先级**，与 NVIC 相反；或都挤在同优先级时间片轮转 | 调试器看就绪表 `pxReadyTasksLists[priority]` 是否非空 |
| 队列 `xQueueSend` 偶发失败 | 队列深度不够，突发数据填满 | 打印失败计数；加大深度或加快消费任务优先级 |
| `uxTaskGetStackHighWaterMark` 一直很小但没溢出 | 该任务栈本来就紧 | 预留 ≥ 32 Word 余量再交付 |
| 调试器一连就跑飞、断点失效 | 低功耗/看门狗或 `configUSE_TRACE_FACILITY` 未开导致信息缺失 | 先裸机点灯确认硬件，再逐步开 RTOS |
| 任务里 `printf` 后死机 | printf 用了大量栈（可达 100+ 字节）且是可重入问题 | 栈开大；或只在初始化用 printf；多任务共享 stdout 要加锁 |

### 5.2 检查清单

```
[ ] FreeRTOSConfig.h: configCHECK_FOR_STACK_OVERFLOW = 2
[ ] FreeRTOSConfig.h: configTOTAL_HEAP_SIZE 与 RAM 预算匹配
[ ] CubeMX: HAL Timebase Source = TIM6（不是 SysTick）
[ ] 所有 ISR 里只有 FromISR 版本 API
[ ] 所有 xTaskCreate 的返回值都被检查
[ ] NVIC 中断优先级数值 ≥ configMAX_SYSCALL_INTERRUPT_PRIORITY 对应掩码
[ ] 至少一个任务周期打印 uxTaskGetStackHighWaterMark
```

---

## 思考题

1. 某工程 ISR 里调用了 `xQueueSend()` 而不是 `xQueueSendFromISR()`，程序偶发 HardFault。请解释从"调错函数"到"HardFault"的完整因果链。
2. 为什么互斥量能缓解优先级反转，而二值信号量不能？反转仍然可能发生在什么情况下？
3. F103C8 只有 20 KB RAM，你要开 6 个任务。请给出栈大小分配表并说明每项的估算依据。
4. 移植后 `HAL_Delay(500)` 变成死等，写出你的定位步骤（不许直接抄答案，要说出每步看什么）。
5. `portYIELD_FROM_ISR(xHigherPriorityTaskWoken)` 删掉会有什么后果？程序还能跑吗？

<details>
<summary>参考答案（点击展开）</summary>

1. `xQueueSend()` 在队列满时会把**当前"任务"**移入阻塞链表并请求 PendSV。在中断上下文里没有合法的任务现场，且可能打断正在临界区内的任务，导致就绪链表被破坏、`pxCurrentTCB` 指向非法地址；随后 PendSV 保存/恢复的 SP 是垃圾值 → 取指到非法地址 → HardFault。偶发是因为只有"队列恰好满"时才走阻塞分支。
2. 互斥量在持有者被更高优先级任务抢占时，把持有者的优先级**临时提升**到等待者级别，保证其尽快跑完释放锁；二值信号量没有这个机制，低优先级持有者会被中优先级任务无限期压制。残留情况：持锁期间被**中断**（NVIC 优先级更高，不受 RTOS 管辖）长时间占用，仍会拉长高优先级任务的等待——所以要缩短临界区。
3. 参考分配：心跳/LED 任务 96 Word；按键扫描 128；串口收 192；业务处理 256；空闲+定时器 128+128；合计 ≈ 928 Word ≈ 3.7 KB，加 TCB ≈ 0.6 KB，加堆 7 KB，总 ≈ 11.3 KB，剩余 ~7 KB 作余量。依据：无浮点/printf 的任务 128 Word 起步，有数组缓冲或 printf 的 256+。
4. ① 暂停程序看 `uwTick`：不涨 → SysTick/HAL 冲突，查 Timebase 配置；② 涨但慢 → 时钟树与 TIM6 PSC 不匹配；③ `uwTick` 正常但 `HAL_Delay` 不返回 → 断点进 `HAL_Delay`，看是否在空转循环里读 `uwTick`，若函数返回值恒定则查是否被 FreeRTOS 重配了 SysTick 的重装载值；④ 检查 HAL 库版本里 `HAL_IncTick` 是否仍被调用。
5. 删除后任务仍能"跑起来"，但唤醒的高优先级任务要等到下一次 **SysTick 中断**（最多 1 tick，通常 1 ms）才被调度。后果：事件响应延迟抖动变大、串口高速接收时可能丢字节、实时性指标劣化。它不会立即死机——所以这类 bug 很隐蔽，要用示波器量"引脚翻转到任务动作"的延迟才能暴露。

</details>
