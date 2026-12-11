---
title: 低功耗产品实战
outline: deep
---

# 低功耗产品实战

## 学习目标

读完本章，你应该能够：

- 列出低功耗产品设计的完整检查清单；
- 识别"MCU 在 μA 级但整机在 mA 级"的常见漏电流来源；
- 做一次 STOP 模式 + RTC 定时唤醒的完整工程；
- 正确测量功耗电流。

> 本章偏**产品工程实践**；低功耗模式的原理解释见 [电源管理与低功耗](/core/power)。

---

## 一、为什么"MCU 很低，整机却不低"

很多工程师把 MCU 切到 Stop（μA 级）却发现整机还是几 mA。**漏电流往往不在 MCU，而在外部电路**。

```
整机电流 = MCU + 外设/传感器 + 上拉电阻 + LED 指示 + 稳压器空载 + 引脚浮空
```

### 1.1 常见漏电流来源

| 来源 | 典型漏电流 | 处理 |
|------|-----------|------|
| GPIO 浮空输入 | 每脚几 μA | 设上下拉或输出 |
| 上拉/下拉电阻 | V/I | 大阻值或关断 |
| 传感器空载 | 1~100 μA | 电源可控 + 软件关断 |
| LED 电阻指示 | 1~10 mA | 只测 MCU 时排除 |
| 稳压器静态 | 几 μA~mA | 用超低静态 LDO |
| 去耦电阻漏 | 小 | 检查大阻值路径 |

> 排查经验：**先用"排除法"逐个断开外部电路**，看整机电流下降，定位大漏电流来源。

---

## 二、低功耗设计清单

1. **关闭不用的外设时钟**（APB1/APB2/AHB 使能位）；
2. **所有 GPIO 设为确定电平**（输出低 或 下拉/上拉输入），避免浮空；
3. **用硬件开关**关断大电流外设（传感器/LED）的电源；
4. **进入低功耗前**反初始化 DMA/串口等，清中断；
5. 选择**合适的低功耗模式**（Sleep/Stop/Standby）；
6. 用 **RTC/LPTIM** 定时唤醒，而非长睡；
7. 测量时用**正确的电流档**和测量方法。

---

## 三、STOP 模式 + RTC 定时唤醒工程

场景：每 30 秒醒来读一次传感器，其余时间进 STOP 省电。

```c
void enter_stop_for_30s(void)
{
    /* 1. 关掉传感器电源（GPIO 控制）*/
    HAL_GPIO_WritePin(SENSOR_PWR, GPIO_PIN_RESET);

    /* 2. 设置 RTC 闹钟 30 秒后唤醒 */
    RTC_AlarmTypeDef sAlarm;
    sAlarm.AlarmTime.Hours = 0;
    sAlarm.AlarmTime.Minutes = 0;
    sAlarm.AlarmTime.Seconds = 30;   /* 30s 后 */
    sAlarm.Alarm = RTC_ALARM_A;
    HAL_RTC_SetAlarm_IT(&hrtc, &sAlarm, RTC_ALARMSUBSECONDMASK_NONE);

    /* 3. 暂停 SysTick，进入 Stop */
    HAL_SuspendTick();
    HAL_PWR_EnterSTOPMode(PWR_LOWPOWERREGULATOR_ON, PWR_STOPENTRY_WFI);

    /* 4. 唤醒后恢复时钟和 SysTick */
    HAL_ResumeTick();
    SystemClock_Config();
}

/* 闹钟回调：唤醒后执行 */
void HAL_RTC_AlarmAEventCallback(RTC_HandleTypeDef *hrtc)
{
    wakeup_flag = 1;   /* 主循环里处理 */
}
```

```c
int main(void)
{
    while (1) {
        if (wakeup_flag) {
            wakeup_flag = 0;
            read_sensor_and_log();       /* 醒来干活 */
        }
        enter_stop_for_30s();            /* 再睡 30s */
    }
}
```

---

## 四、动态调频（F4/H7）

- **F4**：电压调节器有 LOW/HIGH 两档，`HAL_PWR_ConfigVoltageScaling` 可降档省电；
- **H7**：D1/D2/D3 三个电源域可分别降频或关电，配合 DVFS 动态调压，功耗优化空间大。

```c
/* H7：降低 CPU 主频 + 电压缩放省电 */
HAL_RCC_ClockConfig(&clk_240MHz, FLASH_LATENCY_4);
HAL_PWR_ConfigVoltageScaling(PWR_REGULATOR_VOLTAGE_SCALE2);
```

---

## 五、功耗测量方法

### 5.1 万用表 μA 档（入门）

电源串入万用表电流档。缺点：量程切换、分辨率低。

### 5.2 串电阻 + 示波器（观察波形）

串 10Ω 精密电阻，示波器量两端压差 = 电流波形，能看"哪些时刻耗电"。

### 5.3 专业电流分析仪（精准）

- J-Link 功耗分析（需专用探针）；
- Nordic **PPK2**（Power Profiler Kit 2）；
- Keysight/是德 的功耗分析仪。

建议在**多档电流跨度大**（μA↔mA）的场合用带"自动量程"的分析仪，避免手动换挡误差。

---

## 六、调试与排错

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| 进不了低功耗 | 有中断/外设保持唤醒 | 查唤醒源、未屏蔽中断 |
| 唤醒后死机 | 时钟没重新配置 | 唤醒后调 SystemClock_Config |
| 电流比理论大很多 | 外部电路漏电 | 断开外部逐项排查 |
| GPIO 漏电 | 引脚浮空 | 全设上下拉/输出 |
| 唤醒频繁 | 唤醒源配置错误 | 查 EXTI/RTC 触发 |

---

## 思考题

1. 为什么 MCU 低功耗了整机却不低？
2. 进入 STOP 前 GPIO 为什么不能浮空？
3. 唤醒后为什么必须重新配置时钟？
4. 怎么定位整机漏电流的大头？
5. 电池设备测量电流为什么最好用专业分析仪？

<details>
<summary>参考答案（点击展开）</summary>

1. 因为漏电流多数来自外部电路（传感器、上拉、LED、稳压器空载、GPIO 浮空），而非 MCU 本身。
2. 浮空 GPIO 引脚会因不确定电平产生漏电，且可能漏入外部电路；设确定电平避免。
3. 进 STOP 后 PLL/HSI 被关，唤醒后系统时钟可能处于低速或未配置状态，必须重新 SystemClock_Config 恢复主频。
4. 用排除法：逐个断开外部电路（传感器、上拉、LED），观察整机电流下降，定位大头。
5. 因整机电流跨度大（μA↔mA），手动换挡误差大、不方便；专业分析仪自动量程、可观测动态电流波形。

</details>
