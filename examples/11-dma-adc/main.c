/* 11-dma-adc —— ADC1 + DMA1_Channel1 循环采集 100 点（PA0），主循环只读缓冲区
 *
 * 对应正文：[DMA 深入](/core/dma)、[ADC 模数转换](/peripherals/adc)
 *
 * 为什么 DMA 是"必需品"而非"优化"：ADC 扫描多个通道 / 高速采样时，等 EOC 再读 DR 的
 *   查询方式会让 DR 被下一次转换覆盖（溢出 OVR），且采样率被 CPU 响应限制。
 *   DMA 由硬件在每次 EOC 时搬走 DR，CPU 只在半满/全满时处理。
 *
 * 注意 F1 的 ADC 只有一个 DMA 请求（ADC1 或 ADC2），没有 F4 的 ADC 多路 DMA2。
 */
#include "stm32f103_min.h"

void delay_ms(uint32_t ms);

#define N 100U
static volatile uint16_t adc_buf[N];
static volatile uint32_t half_ready, full_ready;

static void adc_dma_init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_ADC1EN | RCC_APB2ENR_IOPAEN;
    RCC->AHBENR  |= RCC_AHBENR_DMA1EN;

    /* PA0 模拟输入（复位后就是 0x4 = 浮空；模拟输入是 CNF=00 MODE=00） */
    GPIOA->CRL &= ~0xFUL;

    RCC->CFGR = (RCC->CFGR & ~(0x3UL << 14)) | (0x2UL << 14);   /* ADCCLK = 72/6 = 12 MHz */

    ADC1->CR1 = 0;                          /* 独立、单通道 */
    ADC1->CR2 = ADC_CR2_ADON;               /* 上电 */
    for (volatile uint32_t i = 0; i < 7200U; i++) { }
    ADC1->SMPR2 = (0x5UL << 0);             /* 通道 0 采样 71.5 周期 */

    ADC1->SQR1 = 0;                         /* L=0 表示 1 次转换（1 个通道） */
    ADC1->SQR3 = 0;                         /* 通道 0 */

    ADC1->CR2 |= ADC_CR2_RSTCAL;            /* 复位校准寄存器 → 等清零 */
    while ((ADC1->CR2 & ADC_CR2_RSTCAL) != 0) { }
    ADC1->CR2 |= ADC_CR2_CAL;               /* 执行校准 → 等清零 */
    while ((ADC1->CR2 & ADC_CR2_CAL) != 0) { }

    /* DMA1_Channel1：外设=ADC1->DR（不增），内存=adc_buf（递增），循环模式 */
    DMA1->CH[0].CCR  = 0;                   /* 配之前先关 */
    DMA1->CH[0].CPAR = (uint32_t)&ADC1->DR;
    DMA1->CH[0].CMAR = (uint32_t)adc_buf;
    DMA1->CH[0].CNDTR = N;
    DMA1->CH[0].CCR = DMA_CCR_CIRC | DMA_CCR_MINC | DMA_CCR_PSIZE_16 | DMA_CCR_MSIZE_16
                    | DMA_CCR_HTIE | DMA_CCR_TCIE;          /* 半满 + 全满 */
    DMA1->CH[0].CCR |= DMA_CCR_EN;

    /* ADC 的 DMA 使能 + 连续转换：每个 EOC 都会产生 DMA 请求（F1 上 ADC1 固定接 DMA1_CH1）
       软件触发源 EXTSEL=111 + EXTTRIG=1 必须先配好，SWSTART 才会被接受 */
    ADC1->CR2 |= ADC_CR2_DMA | ADC_CR2_CONT
               | ADC_CR2_EXTSEL_2 | ADC_CR2_EXTSEL_1 | ADC_CR2_EXTSEL_0 | ADC_CR2_EXTTRIG
               | ADC_CR2_SWSTART;

    NVIC_SetPriority(DMA1_Channel1_IRQn, 3);
    NVIC_EnableIRQ(DMA1_Channel1_IRQn);
}

void DMA1_Channel1_IRQHandler(void)
{
    /* 中断里只看标志，不碰太久的活；这里的计数值由主循环异步读 */
    if (DMA1->ISR & (1UL << 1)) {           /* HTIF1 (bit 1) */
        DMA1->IFCR = (1UL << 1);
        half_ready++;
    }
    if (DMA1->ISR & (1UL << 0)) {           /* TCIF1 (bit 0) */
        DMA1->IFCR = (1UL << 0);
        full_ready++;
    }
}

int main(void)
{
    adc_dma_init();

    for (;;) {
        if (full_ready) {
            /* 主循环处理整批数据：取平均（实际看 filter 用 [滑动平均]、[DSP]） */
            uint32_t sum = 0;
            for (uint32_t i = 0; i < N; i++) sum += adc_buf[i];
            (void)sum;
            full_ready = 0;
        }
        if (half_ready) half_ready = 0;
    }
}
