/* 03-timer-pwm —— TIM3 输出 1 kHz PWM，占空比每 10 ms 递增 5% 循环（PA6 = TIM3_CH1）
 *
 * 对应正文：[定时器全解](/peripherals/timer)、[电机控制实战](/practice/motor-control)
 * 接线：PA6 → 示波器 或 LED+1kΩ 到 GND 观察亮度
 *
 * 计算：TIM3 在 APB1（36 MHz），定时器时钟 = APB1×2 = 72 MHz
 *   PSC = 72-1 → 计数频率 1 MHz（1 µs 一格）
 *   ARR = 1000-1 → 周期 1 ms = 1 kHz
 *   CCR1 = 0~1000 → 占空比 0~100%
 */
#include "stm32f103_min.h"

void delay_ms(uint32_t ms);
uint32_t millis(void);

static void pwm_init(void)
{
    RCC->APB1ENR |= RCC_APB1ENR_TIM3EN;
    RCC->APB2ENR |= RCC_APB2ENR_IOPAEN;

    /* PA6 = TIM3_CH1 复用推挽 50 MHz */
    GPIOA->CRL &= ~(0xFUL << 24);
    GPIOA->CRL |=  (0xBUL << 24);

    TIM3->PSC  = 72U - 1U;
    TIM3->ARR  = 1000U - 1U;
    TIM3->CCR1 = 0;

    /* CCMR1 输出模式 1（OC1M=110）：
     * OC1PE=1 → CH1 在 [3]，OC1M 在 [6:4]，写 0x68；
     * CC1S=00（输出），CC1E=1（输出使能）在 CCER[0]。
     * 输出极性 CC1P=0 → 高有效。 */
    TIM3->CCMR1 = (0x6UL << 4) | (1UL << 3);      /* OC1M=110, OC1PE=1 */
    TIM3->CCER  = (1UL << 0);                     /* CC1E */
    TIM3->CR1   = (1UL << 7) | (1UL << 0);        /* ARPE=1, CEN=1 */
}

int main(void)
{
    pwm_init();

    uint32_t last = 0;
    uint32_t duty = 0;
    for (;;) {
        if ((millis() - last) >= 10U) {
            last = millis();
            duty = (duty + 50U) % 1050U;          /* 每次 +5%，100% 后回 0 */
            TIM3->CCR1 = (duty > 1000U) ? 1000U : duty;
        }
    }
}
