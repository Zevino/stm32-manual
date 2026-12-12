---
title: CMSIS-DSP 与信号处理
outline: deep
---

# CMSIS-DSP 与信号处理

## 学习目标

读完本章，你应该能够：

- 判断什么时候需要 DSP 库、什么时候手写就够了；
- 用 CMSIS-DSP 做定点/浮点的基本运算（加法、乘累加、均值、平方和）；
- 实现一阶 IIR 与 FIR 滤波器，并理解系数的含义；
- 用 FFT 做频谱分析（以及为什么 STM32 上做 FFT 要注意内存与位反转）；
- 开启 Cortex-M4/M7 的 **FPU** 并知道它对性能的实际影响；
- 用 ARMCM 的数学饱和与 Q 格式避免定点溢出。

> 内核基础（M3 vs M4F vs M7）见 [STM32 家族](/guide/family) 与 [内核与总线](/compare/core-bus)。

---

## 一、什么场景真的需要 DSP 库

| 场景 | 是否需要 DSP 库 |
|------|----------------|
| 简单均值滤波、限幅、一阶低通 | ❌ 手写几行更快更清晰 |
| 多通道 ADC 批量统计（均值/最值/方差） | ✅ `arm_mean` / `arm_max` / `arm_power` |
| FIR/IIR 滤波器（阶数 ≥ 4） | ✅ 手写容易错，库经过验证 |
| 频谱分析（FFT） | ✅ 手写 FFT 不现实 |
| PID / 状态观测器 | ❌ 手写 |
| 电机 FOC 的 Park/Clarke 变换 | ✅ 有专用函数，但也可手写 |
| 音频、振动分析 | ✅ FFT + 窗函数 |

::: tip 先问自己一句
如果只是 `y = 0.9*y + 0.1*x`，**不要引入 DSP 库**。引入库的成本是 Flash 体积、配置复杂度和别人的依赖。库适合"阶数高、数学复杂、需要性能"的场合。
:::

---

## 二、FPU：M4/M7 的性能开关

Cortex-M4F / M7 带硬件浮点单元（FPU），但**默认不一定启用**。没启用时浮点运算走软件仿真库，慢 5~20 倍。

```c
/* 启用 FPU（必须在 main 早期，或在启动文件里做）*/
SCB_EnableFPU();          /* CMSIS 提供 */

/* 手写等价 */
__asm volatile(
    "VMUIAL  r0, r0, r0 \n"          /* 读 CPACR */
    "ORR     r0, r0, #(0xF << 20) \n"/* 开放 CP10/CP11 完整访问 */
    "MCR     p14, 0, r0, c1, c0, 2 \n"
    "DSB \n ISB");
```

工程配置同样重要：

| 编译器 | 选项 |
|--------|------|
| GCC (arm-none-eabi) | `-mfpu=fpv4-sp-d16 -mfloat-abi=hard` |
| Keil MDK | Target → FPU: Single Precision；`--fpu=sp-d16` |

::: warning 三个选项必须一致
`-mfpu`、`-mfloat-abi` 与库（CMSIS-DSP 编译时用的选项）必须匹配。混用 hard/soft-float ABI 会出现链接错误或诡异的行为（浮点参数传错）。整个工程 + 所有库统一用 **hard float**。
:::

**实测参考**（数量级，具体看频率与数据量）：

| 操作（1024 次浮点乘累加） | M3 @72MHz | M4F 无 FPU @168MHz | M4F 开 FPU @168MHz |
|---|---|---|---|
| 耗时 | ~1.1 ms | ~4.5 ms | **~0.06 ms** |

::: danger 别在 M3 上做浮点 FFT
F103（Cortex-M3）**没有 FPU**。在 F103 上做 1024 点浮点 FFT 会非常慢。F103 上要么用定点 Q15 版本，要么换 F4/H7。
:::

---

## 三、数据格式：float32 与 Q15/Q31

CMSIS-DSP 同时提供浮点版与定点版函数，命名规律：

```
arm_mean_f32()      浮点
arm_mean_q15()      16 位定点（Q15）
arm_mean_q31()      32 位定点（Q31）
```

**Q15 的含义**：16 位整数表示 [-1, 1) 的定点小数，1 LSB = 1/32768。

```
0.5  → 16384 (0x4000)
1.0  → 溢出！Q15 最大 0.99997
```

::: warning 定点版的溢出与饱和
CMSIS-DSP 的定点函数使用**饱和算术**（超限就钳到最大/最小值），这比溢出绕回好，但仍会让结果失真。做加法链、滤波累加时要留意中间结果范围。M4/M7 有 `QADD16`/`QASX` 等饱和指令加速它。
:::

实际工程建议：

| 芯片 | 建议 |
|------|------|
| F103（M3） | 定点 Q15，或干脆把算法简化到整数 |
| F407 / H743（M4F/M7） | **直接用 float32**，开了 FPU 后足够快，代码好写好调试 |

---

## 四、基础运算

```c
#include "arm_math.h"

#define N 256
float32_t in[N], out[N];

/* 求和 / 均值 / 平方和（方差的基础）*/
float32_t sum, mean, powersum;
arm_sum_f32(in, N, &sum);
arm_mean_f32(in, N, &mean);          /* 输入不被修改；max/min 会额外给出索引 */
arm_power_f32(in, N, &powersum);     /* Σ x²  */

/* 方差 = Σx²/N - mean² */
float32_t var = powersum / N - mean * mean;

/* 最值 */
float32_t maxv, minv;
uint32_t  maxIdx, minIdx;
arm_max_f32(in, N, &maxv, &maxIdx);
arm_min_f32(in, N, &minv, &minIdx);

/* 标量乘、加、乘（逐元素）*/
arm_scale_f32(in, N, 0.5f, out);         /* out = in * 0.5 */
arm_add_f32(in, in2, out, N);
arm_mult_f32(in, in2, out, N);

/* 绝对值、平方 */
arm_abs_f32(in, N, out);
arm_square_f32(in, N, out);
```

::: tip 一个高频实用组合：RMS
```c
arm_square_f32(sig, N, buf);
arm_mean_f32(buf, N, &ms);      /* 均方 */
arm_sqrt_f32(ms, &rms);         /* 均方根 */
```
比手写循环更快（库对 M4/M7 有 SIMD/流水线优化），且好读。
:::

---

## 五、IIR 滤波器（一阶低通到高阶）

### 5.1 手写一阶低通（最常用）

```c
/* y[n] = a*y[n-1] + (1-a)*x[n]  ，a 越接近 1 → 截止越低、响应越慢 */
typedef struct { float32_t y; float32_t a; } lpf1_t;

void lpf1_init(lpf1_t *f, float32_t fc, float32_t fs)
{
    /* a = exp(-2π fc / fs) */
    f->a = expf(-2.0f * 3.14159265f * fc / fs);
    f->y = 0.0f;
}

float32_t lpf1_run(lpf1_t *f, float32_t x)
{
    f->y = f->a * f->y + (1.0f - f->a) * x;
    return f->y;
}
```

```
例：采样率 fs=1000 Hz，想滤到 fc≈5 Hz
a = exp(-2π×5/1000) = exp(-0.0314) ≈ 0.969
→ y = 0.969*y + 0.031*x
```

### 5.2 用库做高阶 IIR（Biquad 级联，Direct Form I）

CMSIS-DSP 的 IIR 是 **Biquad 级联**：一个 `numStages` 个二阶节串联，实现任意阶滤波器。

```c
/* 差分方程（CMSIS 约定，注意 a1/a2 前面是加号）：
   y[n] = b0*x[n] + b1*x[n-1] + b2*x[n-2] + a1*y[n-1] + a2*y[n-2] */

#define NUM_STAGES 2                    /* 4 阶滤波器 */
#define BLOCK 64

arm_biquad_casd_df1_inst_f32 S;         /* 实例结构 */
float32_t coeffs[NUM_STAGES * 5];       /* ★ 系数数组长度 = 5 × numStages */
float32_t state[NUM_STAGES * 4];        /* ★ 状态数组长度 = 4 × numStages */

void iir_init(void)
{
    /* 系数按级排列：{b10,b11,b12,a11,a12, b20,b21,b22,a21,a22, ...}
       下例：第一级是 2 阶低通，第二级为直通（b2=0、a2=0 的一阶/直通写法）*/
    coeffs[0] = 0.0675f;  coeffs[1] = 0.1349f; coeffs[2] = 0.0675f;   /* b0,b1,b2 */
    coeffs[3] = -1.1430f; coeffs[4] = 0.4142f;                          /* a1,a2（已变号，见下）*/

    coeffs[5] = 1.0f;     coeffs[6] = 0.0f;    coeffs[7] = 0.0f;
    coeffs[8] = 0.0f;     coeffs[9] = 0.0f;

    arm_biquad_cascade_df1_init_f32(&S, NUM_STAGES, coeffs, state);
}

void iir_block(float32_t *src, float32_t *dst, int n)
{
    arm_biquad_cascade_df1_f32(&S, src, dst, n);   /* 一次处理 n 个样本（n ≤ BLOCK 习惯）*/
}
```

::: warning 符号约定是最容易出错的一步
CMSIS 的差分方程里反馈项是 **加号**：`+ a1*y[n-1] + a2*y[n-2]`。
而 scipy / MATLAB 给的是 `a0*y[n] = b0*x[n] + ... - a1*y[n-1] - a2*y[n-2]` 的形式（分母 `a` 里带符号）。
**用工具生成系数后，必须把 a1、a2 取负号再填进 CMSIS。** 忘了变号的典型症状：滤波器变成高通/发散/输出饱和。
:::

::: warning 两个数组长度必须正确
- `coeffs` 长度 = `5 × numStages`（f32/q31）；**q15 版是 `6 × numStages`**（b1 与 b2 之间多插一个 0，为了用 16 位 SIMD）；
- `state` 长度 = `4 × numStages`（每级 4 个状态：x[n-1], x[n-2], y[n-1], y[n-2]）。

写短了不会报错，会**越界踩内存**，表现为随机死机或输出乱跳。
:::

::: tip 高阶滤波器建议直接处理 SOS
用 Python 一次性生成二阶节：

```python
from scipy.signal import butter
sos = butter(4, 50, fs=1000, output='sos')   # 4 阶 50Hz 低通 @1kHz → 2 个 section
for row in sos:                               # 每行 = [b0, b1, b2, 1, a1, a2]
    b0, b1, b2, _, a1, a2 = row
    print(f"{b0}f, {b1}f, {b2}f, {-a1}f, {-a2}f,")   # ★ 这里取负号
```

把打印出来的数按行填进 `coeffs[]` 即可（这就是上面 `-1.1430f, 0.4142f` 的来源）。
:::

### 5.3 FIR 滤波器

```c
#define TAPS 16
#define BLOCK 64
float32_t coeffs[TAPS];
float32_t firState[TAPS + BLOCK - 1];   /* ★ FIR 状态缓冲长度 = TAPS + BLOCK - 1 */
arm_fir_instance_f32 Sfir;

void fir_init(void)
{
    /* 例：16 阶汉明窗 sinc 低通（系数由工具生成）*/
    static const float32_t c[TAPS] = { /* ... 16 个系数（对称）... */ };
    memcpy(coeffs, c, sizeof(c));
    arm_fir_init_f32(&Sfir, TAPS, coeffs, firState, BLOCK);
}

void fir_block(float32_t *src, float32_t *dst, int n)
{
    arm_fir_f32(&Sfir, src, dst, n);
}
```

::: warning FIR 系数是**时间反序**存放
CMSIS 的 FIR 系数顺序为 `{b[numTaps-1], b[numTaps-2], ..., b[1], b[0]}`，与多数工具输出的 `b[0..N-1]` 相反。低通滤波器系数通常对称，所以看不出差别；**非对称滤波器（如高通、带通、自定义响应）填反会得到完全错误的响应**。不确定时先测一个已知信号。
:::

| 特性 | IIR | FIR |
|------|-----|-----|
| 同性能所需阶数 | 低 | 高（约 3~10 倍） |
| 相位特性 | 非线性相位 | **可线性相位**（重要！） |
| 稳定性 | 系数微调可能不稳定 | 永远稳定 |
| 计算量 | 小 | 大 |
| 适用 | 一般滤波、资源紧 | 需要相位保真的分析、音频、振动 |

---

## 六、FFT 频谱分析

### 6.1 准备工作

```c
#define FFT_N 512
float32_t win[FFT_N];        /* 窗函数 */
float32_t windowed[FFT_N];   /* 加窗后的实数输入 */
float32_t fftOut[FFT_N];     /* 输出：N/2+1 个复数，实虚交错 */
float32_t mag[FFT_N / 2];

arm_rfft_fast_instance_f32 Sfft;

void fft_init(void)
{
    arm_rfft_fast_init_f32(&Sfft, FFT_N);   /* 实数输入的快速 FFT */

    /* 汉宁窗（Hanning）：抑制频谱泄漏 */
    for (int i = 0; i < FFT_N; i++)
        win[i] = 0.5f - 0.5f * cosf(2.0f * 3.14159265f * i / (FFT_N - 1));
}
```

### 6.2 一次完整分析

```c
#define FS 4000.0f          /* 采样率 Hz */

void spectrum_analyze(const float32_t *timeData)
{
    /* 1. 加窗 */
    for (int i = 0; i < FFT_N; i++)
        windowed[i] = timeData[i] * win[i];

    /* 2. 实 FFT：输出 N/2+1 个复数（实部/虚部交错），共占用 N 个 float */
    arm_rfft_fast_f32(&Sfft, windowed, fftOut, 0);

    /* 3. 幅度谱：只取前半（0 .. fs/2）*/
    for (int k = 0; k < FFT_N / 2; k++) {
        float32_t re = fftOut[2*k];
        float32_t im = fftOut[2*k + 1];
        float32_t m;
        arm_sqrt_f32(re*re + im*im, &m);
        mag[k] = m * 2.0f / FFT_N;      /* 归一化 + 汉宁窗相干增益补偿 */
    }
}

/* 频率分辨率与频率值 */
float32_t freq_of_bin(int k) { return (float)k * FS / FFT_N; }
/* 例：FS=4000, N=512 → 分辨率 7.8125 Hz，第 100 个 bin = 781.25 Hz */
```

::: warning FFT 长度必须是 2 的幂
CMSIS-DSP 的 `arm_rfft_fast` 支持 32~4096（部分版本到 16384，需配置）。非 2 的幂长度要么零填充，要么用 DCT/其他方法。零填充会改变频率分辨率。
:::

### 6.3 频谱泄漏与窗函数

信号长度不是周期的整数倍时，能量会"泄漏"到邻近 bin，导致：小峰被大峰的裙边淹没、幅值不准。

| 窗 | 主瓣宽度 | 旁瓣抑制 | 用途 |
|----|---------|---------|------|
| 矩形 | 最窄 | 差（-13 dB） | 只在信号正好整周期时用 |
| **汉宁（Hanning）** | 中 | -31 dB | **默认选择** |
| 汉明（Hamming） | 中 | -42 dB | 需要稍好泄漏抑制 |
| 布莱克曼 | 宽 | -58 dB | 需要找小信号在大信号旁边 |

::: tip 想测准幅值
加窗后幅值要补偿：汉宁窗需 ×2（相干增益 0.5）。否则测出的正弦幅值是真实值的一半。
:::

### 6.4 内存与性能现实检查

```
512 点 float32 实数 FFT（arm_rfft_fast）：
  加窗输入 windowed  512×4 = 2 KB
  输出 fftOut        512×4 = 2 KB（N/2+1 个复数）
  窗 win             512×4 = 2 KB
  幅度 mag           256×4 = 1 KB
  实例结构           ~0.7 KB
  合计 ≈ 8 KB —— F103C8 只有 20 KB RAM，加上任务栈就很紧

性能（量级）：
  F103(M3, 无FPU)   512 点浮点 FFT：几十 ms（不实用）
  F407(M4F, 开FPU)  512 点：~0.5 ms
  H743(M7, 开FPU)   512 点：~0.2 ms
```

::: tip F103 上做频谱分析的替代方案
① 用 Q15 定点 FFT（`arm_rfft_q15`）省很多；② 减小点数（256）；③ 用 Goertzel 算法只测**少数几个已知频率**，成本远低于全 FFT：

```c
/* Goertzel：只算一个频率点的能量，O(N) 且无内存开销 */
float32_t goertzel(const float32_t *x, int N, float32_t targetFreq, float32_t fs)
{
    float32_t k = targetFreq * N / fs;
    float32_t w = 2.0f * 3.14159265f * k / N;
    float32_t coeff = 2.0f * cosf(w);
    float32_t s0 = 0, s1 = 0, s2 = 0;
    for (int i = 0; i < N; i++) { s0 = x[i] + coeff*s1 - s2; s2 = s1; s1 = s0; }
    float32_t re = s1 - s2 * cosf(w);
    float32_t im = s2 * sinf(w);
    return sqrtf(re*re + im*im) * 2.0f / N;   /* 幅值 */
}
```
适合"检测 50 Hz 工频干扰"、"是否有 1 kHz 音调"这类问题。
:::

---

## 七、CMSIS-DSP 的引入方式

### 7.1 用 CMSIS Pack（推荐）

- Keil MDK：软件包管理器安装 **CMSIS DSP**；勾选 `arm_math.h` 与库文件。
- GCC / Makefile：从 CMSIS 仓库取 `Source/DSP/Source/*` 自己编译，或链接预编译 `libCMSISDSP.a`。

```makefile
# Makefile 片段（自己编译 DSP 源码，可控性最好）
CMSIS_DSP_SRC := $(wildcard cmsis/DSP/Source/BasicMathFunctions/*.c) \
                 $(wildcard cmsis/DSP/Source/FilteringFunctions/*.c) \
                 $(wildcard cmsis/DSP/Source/TransformFunctions/*.c) \
                 $(wildcard cmsis/DSP/Source/SupportFunctions/*.c) \
                 cmsis/DSP/Source/CommonTables/common_tables.c
CFLAGS += -DARM_MATH_CM4 -DARM_MATH_LOOPUNROLL -mfpu=fpv4-sp-d16 -mfloat-abi=hard
```

::: warning 必须定义的宏
`ARM_MATH_CM4` / `ARM_MATH_CM7` / `ARM_MATH_CM3` 要选对（决定用哪套内核优化）。选错会编译失败或用错优化路径。新版 CMSIS-DSP 还可能需要 `-D__FPU_PRESENT=1U`。
:::

### 7.2 Flash 代价

只编译用到的模块时 DSP 体积可控；全开 Transform + Filtering + Statistics 可能占 **几十 KB Flash**。F103C8 只有 64 KB，**全库塞不下**：

```
F103C8 上要用 DSP，必须裁剪：只编 BasicMath + 你用的那几个函数
或换 F103RB(128KB) / F407(1MB)
```

::: tip 裁剪方法（GCC）
用 `-ffunction-sections -fdata-sections -Wl,--gc-sections`，只链接实际引用的函数，未用的模块会被丢弃。这是嵌入式链接的必备选项（见 [代码组织](/guide/code-organization)）。
:::

---

## 八、SIMD 与 LOOPUNROLL：性能从哪来

M4/M7 有一批"一条指令算两个 16 位数"的 SIMD 指令（`SMUSD`、`QADD16`、`PKHBT` 等），CMSIS-DSP 的 Q15/Q31 版本大量使用它们，性能可达朴素 C 的 2~4 倍。

`-DARM_MATH_LOOPUNROLL` 让循环展开（一次处理 4 个元素），对 M7 尤其有效。

::: warning 优化过的库代码更难调试
展开过的循环在调试器里单步会看到重复的指令组，变量值可能不在你以为的位置。排错时先用未优化的手写版本确认算法正确，再换库版本对齐结果。
:::

---

## 九、验证你的滤波器（必做）

写完滤波器**必须验证**，方法：

```
1. 阶跃响应：输入 0→1 阶跃，看输出是否单调、有无超调、多久稳定
2. 正弦扫频：输入不同频率正弦，记录输出幅值 → 画幅频曲线
3. 与 Python/MATLAB 同系数结果比对（取前 20 个样本逐点对比）
4. 已知信号测试：50 Hz 工频干扰 → 滤波器后应明显衰减
```

```python
# Python 参考实现（用来对齐 C 结果）
from scipy.signal import lfilter, butter
b, a = butter(2, 50, fs=1000)          # 2 阶 50Hz 低通 @1kHz
y = lfilter(b, a, x)
print(y[:20])                          # 与 C 端输出逐点比对
```

::: danger 比对不上时的三个检查点
1. **符号约定**：CMSIS 的 Biquad 差分方程反馈项是加号，且不存 a0。Python `sos` 每行是 `[b0,b1,b2,1,a1,a2]`，填 CMSIS 时要写 `b0,b1,b2,-a1,-a2`。
2. **FIR 系数顺序**：CMSIS 要求时间反序 `{b[N-1]...b[0]}`，与工具输出相反。
3. **初始状态**：C 端 state 数组必须清零（`arm_biquad_cascade_df1_init_f32` 会自动清零）；Python `lfilter` 默认也是零初始状态。
:::

---

## 十、调试与排错

| 现象 | 可能原因 | 排查方法 |
|------|---------|---------|
| 编译报 `unknown type arm_biquad_casd_df1_inst_f32` | 没包含 `arm_math.h` / 宏未定义 | 检查 `-DARM_MATH_CM4`、IncludePath |
| 链接找不到 `arm_mean_f32` | DSP 库没链接 | Makefile 加库或源码；Keil 勾选包 |
| 浮点极慢 | FPU 未启用或用了 soft-float ABI | 确认 `SCB_EnableFPU()` 与编译选项 |
| 硬fault 在 DSP 函数内 | 缓冲区长度不符 / 非对齐访问 | 检查 N 与数组实际大小；注意有些函数要求 4 字节对齐 |
| 输出乱跳 / 死机 | IIR state 数组太短 / FIR 状态数组太短 | IIR `state` 长度 = 4×级数；FIR `state` 长度 = 阶数+块长−1 |
| 滤波器把信号滤没了 | 系数错 / 截止频率与采样率不匹配 | 用 Python 同系数比对 |
| FFT 幅值是实际一半 | 没做窗相干增益补偿 | 汉宁窗结果 ×2 |
| FFT 峰"散开" | 频谱泄漏 / 未加窗 | 加汉宁窗；让采集长度覆盖整数周期 |
| 频率读数不对 | bin→频率换算错 | `f = k × fs / N` |
| 定点版结果失真 | Q15 溢出饱和 | 中间结果放大范围、改 Q31 或 float |
| F103 上 DSP 太慢 | M3 无 FPU，用了浮点版 | 换 Q15 版，或换 F4/H7 |

---

## 思考题

1. 什么时候不该引入 CMSIS-DSP？
2. Q15 里 1.0 能表示吗？为什么？
3. 为什么 CMSIS-DSP 的 IIR 状态数组长度必须是"级数 × 2"？
4. 汉宁窗为什么需要把结果 ×2？不加窗会出什么问题？
5. 只想检测 50 Hz 干扰是否存在，为什么 Goertzel 比 FFT 合适？
6. `-mfloat-abi=hard` 和库的 float ABI 不一致会怎样？

<details>
<summary>参考答案（点击展开）</summary>

1. 算法本身很简单（一阶滤波、限幅、均值、PID）时手写更清晰、体积更小、无额外依赖。库适合高阶滤波、FFT、矩阵运算等复杂且需要性能的场景。
2. 不能。Q15 表示 [-1, 1)，1 LSB = 1/32768，最大正值为 32767/32768 ≈ 0.99997。1.0 会饱和或溢出。
3. Direct Form II 每个二阶节需要 2 个延迟单元（历史输出），级联 N 节就需要 2N 个状态；写短会越界写内存。
4. 汉宁窗使信号相干增益为 0.5（平均幅度减半），因此幅值结果需 ×2 才等于真实幅值。不加窗时若采集长度不是信号周期整数倍，能量泄漏到邻近 bin，导致幅值不准、小峰被大峰裙边掩盖。
5. Goertzel 只计算单个（或少数）频率点的能量，计算量 O(N) 且几乎无额外内存；FFT 计算全部 N/2 个 bin，在 F103（无 FPU、RAM 小）上代价过大。
6. 可能链接失败，或参数/返回值按不同约定传递导致结果错误（浮点参数被当成整数位模式）。整个工程与所有库必须统一 hard float。

</details>
