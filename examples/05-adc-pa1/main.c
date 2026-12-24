/* 05-adc-pa1 —— ADC1_IN1(PA1) 单次转换，查询方式，串口打印电压（或直接调试器看 adc_value）
 *
 * 对应正文：[ADC 模数转换](/peripherals/adc)
 * 接线：PA1 接电位器中间抽头（两端 3.3V / GND）；或接 3.3V / GND 验证 4095 / 0
 *
 * ADC 时钟 = PCLK2 / 6 = 72 / 6 = 12 MHz（上限 14 MHz）；
 * 采样时间 71.5 周期 + 12.5 转换周期 = 84 周期 → 84 / 12 MHz = 7 µs 一次转换。
 * PA1 若接高阻源（如 47 kΩ 电位器）→ 用 71.5 周期让采样电容充满；1.5 周期会读偏。
 */
#include "stm32f103_min.h"

void delay_ms(uint32_t ms);
uint32_t millis(void);

volatile uint32_t adc_value = 0;   /* 调试器可以直接观察 */

static void adc_init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_ADC1EN | RCC_APB2ENR_IOPAEN;

    /* PA1 = 模拟输入：CNF=00，MODE=00（复位值已如此，显式写一遍） */
    GPIOA->CRL &= ~(0xFUL << 4);

    /* ADCCLK = PCLK2 / 6 = 12 MHz：CFGR 的 [15:14] ADCPRE = 10 */
    RCC->CFGR = (RCC->CFGR & ~(0x3UL << 14)) | (0x2UL << 14);

    ADC1->CR1 = 0;                     /* 独立模式，12 位对齐，无注入 */
    ADC1->CR2 = ADC_CR2_ADON;          /* 首次写 ADON 上电唤醒 */
    for (volatile uint32_t i = 0; i < 7200U; i++) { }   /* 等 tSTAB 约 20~40 µs */

    /* SMPR2：通道 1 的采样时间 = 71.5 周期 → 100（[5:3]） */
    ADC1->SMPR2 = (0x5UL << 3);

    /* 校准（F103）：复位校准 → 等完成 */
    ADC1->CR2 |= ADC_CR2_CAL;
    while ((ADC1->CR2 & ADC_CR2_CAL) != 0) { }
}

static uint16_t adc_read_ch1(void)
{
    ADC1->SQR3 = 1UL;                  /* 规则组序列 1 = 通道 1 */
    ADC1->CR2 |= ADC_CR2_SWSTART;      /* 软件启动单次转换 */
    while ((ADC1->SR & (1UL << 1)) == 0) { }   /* EOC */
    return (uint16_t)ADC1->DR;         /* 读 DR 自动清 EOC */
}

int main(void)
{
    adc_init();

    for (;;) {
        adc_value = adc_read_ch1();
        delay_ms(100);                 /* 10 Hz 足够 */
    }
}
