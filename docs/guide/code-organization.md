---
title: 代码组织与工程化
outline: deep
---

# 代码组织与工程化

## 学习目标

读完本章，你应该能够：

- 把一个 STM32 工程拆成清晰的分层与模块；
- 设计对外接口干净的驱动模块（.c/.h 分工）；
- 理解编译优化等级与 volatile、调试与发布构建的差异；
- 读懂 map 文件（配合 HardFault 定位）；
- 建立可维护的目录结构、命名与配置开关习惯。

---

## 一、为什么嵌入式代码更容易腐化

嵌入式工程常见问题：

- `main.c` 长到 3000 行，没人敢改；
- 引脚定义散落各处，换板子要全文搜索；
- 一个定时器被三个模块各自初始化，互相覆盖；
- "改 A 功能导致 B 功能坏"——模块之间隐式耦合。

对策是**分层 + 单一所有权 + 接口清晰**。

---

## 二、推荐的目录结构

```
project/
├── App/                    # 业务逻辑（不直接碰寄存器）
│   ├── app_main.c
│   ├── sensor_task.c
│   └── comm_protocol.c
├── Drivers/                # 板级驱动：知道这颗板子的引脚
│   ├── board.h             # 引脚宏定义（唯一来源）
│   ├── board.c
│   ├── led.c
│   └── button.c
├── HAL_Layer/              # 对片上外设的封装（可选）
│   ├── uart_drv.c
│   └── timer_drv.c
├── Middleware/             # 通用组件（与硬件无关，可复用）
│   ├── ringbuffer.c
│   ├── crc32.c
│   └── parser.c
├── Core/                   # CubeMX 生成：main、初始化
├── Drivers/ST/…            # ST 官方库（不要手改）
├── config/
│   └── project_config.h    # 功能开关、版本
└── Tests/                  # 可在 PC 上编译的纯逻辑测试
```

::: tip 关键分层原则
- **App 层不出现寄存器**（不写 `GPIOC->BSRR`），只调用 `LED_On()`；
- **Drivers 层是唯一知道引脚号的地方**（`board.h` 集中定义）；
- **Middleware 层不含任何硬件依赖**，可以在 PC 上编译并单元测试。

这样换芯片/换板子时只改 Drivers 层，App 不动。
:::

---

## 三、引脚定义集中在一处

```c
/* board.h —— 全工程唯一的引脚定义来源 */
#ifndef BOARD_H
#define BOARD_H

#include "stm32f1xx_hal.h"

/* LED */
#define LED_PORT        GPIOC
#define LED_PIN         GPIO_PIN_13
#define LED_ON()        HAL_GPIO_WritePin(LED_PORT, LED_PIN, GPIO_PIN_RESET)
#define LED_OFF()       HAL_GPIO_WritePin(LED_PORT, LED_PIN, GPIO_PIN_SET)

/* 按键 */
#define BTN_PORT        GPIOA
#define BTN_PIN         GPIO_PIN_0

/* 串口 */
#define LOG_UART_INSTANCE  USART1

/* 传感器电源控制 */
#define SENSOR_PWR_PORT  GPIOB
#define SENSOR_PWR_PIN   GPIO_PIN_12

#endif
```

::: warning 不要写裸数字
❌ `HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, ...)` 散落在 20 个文件里；
✅ 全工程写 `LED_OFF()`。换板子时改一处 `board.h`。
:::

---

## 四、模块接口设计：以按键为例

**差的写法**（把状态、计时、消抖混在一起，且直接摸寄存器）：

```c
/* ❌ 谁都能改 btn_state，中断和主循环都在动它 */
int btn_state = 0;
void loop(void) {
    if (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_0) == 0) { delay(20); ... }
}
```

**好的写法**：一个明确的模块，状态机 + 周期轮询，输出事件。

```c
/* button.h —— 对外只有两个函数 */
#ifndef BUTTON_H
#define BUTTON_H
#include <stdint.h>
#include <stdbool.h>

typedef enum { BTN_EVT_NONE, BTN_EVT_PRESS, BTN_EVT_RELEASE, BTN_EVT_CLICK } btn_event_t;

void     Button_Init(void);
btn_event_t Button_Poll(void);   /* 每 10ms 调用一次 */
bool     Button_IsPressed(void);

#endif
```

```c
/* button.c —— 状态机 + 消抖，不碰具体寄存器以外的东西 */
#include "button.h"
#include "board.h"

#define DEBOUNCE_TICKS  2      /* 2 × 10ms = 20ms 消抖 */

static uint8_t  stable_level = 1;   /* 1 = 释放（上拉） */
static uint8_t  raw_last;
static uint8_t  debounce_cnt;
static bool     press_pending;

void Button_Init(void)
{
    GPIO_InitTypeDef s = {0};
    __HAL_RCC_GPIOA_CLK_ENABLE();
    s.Pin  = BTN_PIN;
    s.Mode = GPIO_MODE_INPUT;
    s.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(BTN_PORT, &s);
    raw_last = stable_level;
}

btn_event_t Button_Poll(void)
{
    uint8_t raw = (HAL_GPIO_ReadPin(BTN_PORT, BTN_PIN) == GPIO_PIN_RESET) ? 0 : 1;
    btn_event_t evt = BTN_EVT_NONE;

    if (raw != raw_last) {
        debounce_cnt = 0;
        raw_last = raw;
    } else if (++debounce_cnt >= DEBOUNCE_TICKS) {
        if (raw != stable_level) {
            stable_level = raw;
            evt = (raw == 0) ? BTN_EVT_PRESS : BTN_EVT_RELEASE;
            if (raw == 1 && press_pending) evt = BTN_EVT_CLICK;
            press_pending = (raw == 0);
        }
        debounce_cnt = 0;
    }
    return evt;
}

bool Button_IsPressed(void) { return stable_level == 0; }
```

```c
/* App 层用法：清晰、可测试、不关心引脚 */
switch (Button_Poll()) {
    case BTN_EVT_CLICK: report_click(); break;
    case BTN_EVT_PRESS: start_measure(); break;
    default: break;
}
```

::: tip 消抖不要 delay()
❌ `if (读到0) { delay(20); ... }` —— 阻塞主循环；
✅ 周期轮询 + 计数器（上面的状态机），主循环继续跑其它事。
:::

---

## 五、编译优化与 volatile

| 优化等级 | 特点 | 用途 |
|---------|------|------|
| `-O0` | 不优化，调试所见即所得 | 排错阶段定位问题 |
| `-O1` / `-O2` | 常规优化 | 发布 |
| `-Os` | 体积优先 | Flash 紧张时 |
| `-O2 -flto` | 跨文件优化 | 高级，可能增加调试难度 |

::: warning 优化等级改变行为的现象
"O0 正常、O2 死机"几乎总是这三类原因之一：
1. **缺 volatile**（轮询硬件标志、ISR 与主循环共享变量）；
2. **未定义行为**（数组越界、未初始化、类型双关）；
3. **时序假设**（依赖指令条数估算延时）。

正确做法：修 volatile/UB，而不是"退回 O0"。
:::

```c
/* 必须 volatile 的三类变量 */
extern volatile uint8_t  g_rx_ready;         /* ISR 写、主循环读 */
static volatile uint32_t g_tick;             /* SysTick 递增 */
#define STATUS_REG  (*(volatile uint32_t*)0x40013800)   /* 硬件寄存器 */
```

---

## 六、读懂 map 文件（HardFault 定位的基础）

编译生成的 `.map` 列出每个函数/变量地址，是 PC 值反查函数的关键工具。

```
Memory Map of the image
  # Load Region # Execution Region
  0x08000000  0x00001234  Program Code  .text

  0x080001AC  0x00000048  sensor_task.o(.text.sensor_read)
  0x080001F4  0x0000003C  button.o(.text.Button_Poll)
```

**用法**：HardFault 里取到 PC = `0x080001D8` → 在 map 里找不超过它的最大地址 `0x080001AC` → 出错在 `sensor_read` 内偏移 `0x2C`。配合 `arm-none-eabi-addr2line` 直接给出行号：

```bash
arm-none-eabi-addr2line -e firmware.elf -f -C 0x80001D8
```

::: tip 发布版也要保留 map/elf
发布固件可以 strip，但**必须保留未 strip 的 elf 和 map 文件**，否则现场崩溃无法定位。把 elf 与固件版本号一一对应存档。
:::

---

## 七、配置开关与可裁剪工程

用编译宏做功能开关，避免维护多套代码：

```c
/* project_config.h */
#define FEATURE_LOG_UART      1     /* 串口日志 */
#define FEATURE_LOW_POWER     0     /* 低功耗模式 */
#define FEATURE_IWDG          1
#define FW_VERSION_MAJOR      1
#define FW_VERSION_MINOR      4
```

```c
#if FEATURE_IWDG
    HAL_IWDG_Refresh(&hiwdg);
#endif
```

::: warning 宏开关也要保持可编译
把某功能关掉后代码路径可能变长（变量不再被引用产生 warning），也可能出现"关掉后才发现这个功能从没被调用过"。CI 里至少跑一次常用组合的编译。
:::

---

## 八、命名与规范建议

| 对象 | 约定 | 例子 |
|------|------|------|
| 宏/常量 | 全大写 + 下划线 | `DEBOUNCE_TICKS` |
| 模块函数 | 模块名_动词 | `Button_Poll()`、`Sensor_Read()` |
| 静态内部函数 | `s_` 前缀或保持 static | `s_debounce_step()` |
| 全局变量 | `g_` 前缀（提醒自己慎用） | `g_rx_ready` |
| 类型 | 后缀 `_t` | `btn_event_t` |
| 头文件保护 | `#ifndef XXX_H` | 避免重复包含 |

::: tip 一个实用规则
每个 `.c` 文件开头写一行注释："本模块拥有哪些硬件资源"。例如 `button.c: 拥有 PA0（输入）`。这样别人一眼能看出资源所有权冲突。
:::

---

## 九、可测试性：让纯逻辑能在 PC 上跑

把与硬件无关的算法拆到 Middleware，就能在 PC 上编译测试：

```c
/* protocol.c —— 纯解析，不碰寄存器 */
typedef struct { uint8_t cmd; uint8_t len; uint8_t data[16]; } frame_t;

int frame_parse(const uint8_t *buf, int n, frame_t *out);
```

```c
/* Tests/test_protocol.c —— 在 PC 上编译 */
#include <assert.h>
int main(void) {
    uint8_t in[]  = {0xAA, 0x55, 0x01, 0x00, 0x03, 1,2,3, CRC_OF(...) };
    frame_t f;
    assert(frame_parse(in, sizeof(in), &f) == 0);
    assert(f.cmd == 0x01 && f.len == 3);
    return 0;
}
```

::: tip 嵌入式里最有效的测试边界
把"协议解析、滤波算法、状态机、数据校验"从驱动里剥出来，它们能在 PC 上跑测试。驱动层只做"读寄存器 + 调用这些纯函数"。
:::

---

## 十、工程化检查清单

```
□ 引脚定义集中在一个 board.h
□ 每个硬件资源有唯一"拥有者"模块
□ App 层不出现寄存器操作
□ ISR 只设置标志 / 发信号，重活交主循环或任务
□ 共享变量都有 volatile 或明确的关中断保护
□ 发布版保留 elf + map 文件（与固件版本号对应）
□ 优化等级从 O0 复现问题，修 UB 而不是退回 O0
□ 有功能开关宏，且至少一种组合能完整编译通过
□ 纯逻辑（解析/算法）可脱离硬件编译测试
□ README 写清：芯片型号、工具链版本、构建命令、调试接口接线
```

---

## 思考题

1. 为什么 App 层不应该出现 `GPIOC->BSRR`？
2. 消抖为什么推荐"周期轮询 + 计数器"而不是 `delay(20)`？
3. "O0 正常、O2 死机"最常见的三类原因是什么？
4. 拿到 HardFault 的 PC 值后，怎么找到函数和行号？
5. 为什么要把协议解析这类代码放进不含硬件依赖的目录？

<details>
<summary>参考答案（点击展开）</summary>

1. 因为引脚信息属于板级（Drivers 层）。App 直接摸寄存器会让换板/换芯片需要全文搜索，且出现多处所有权冲突。
2. delay 阻塞主循环，期间其它任务/响应全停；轮询+计数器让主循环继续运行，消抖只是状态机的一部分。
3. 缺 volatile、未定义行为（越界/未初始化）、依赖指令条数的时序假设。
4. 用 .map 文件找不超过 PC 的最大符号地址，或用 addr2line -e firmware.elf PC 直接给函数与行号。
5. 脱离硬件才能编译并单元测试，也便于复用；驱动层只负责搬数据与调用纯逻辑。

</details>
