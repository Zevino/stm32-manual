/* 01-gpio-blink —— 寄存器版点灯 + 按键轮询（Blue Pill：LED=PC13 低电平点亮，KEY=PA0 按下为低）
 *
 * 对应正文：[GPIO 详解](/peripherals/gpio)、[第一个工程](/guide/hello-world)
 * 编译：make 01-gpio-blink     烧录：make flash  (或 st-flash write build/01-gpio-blink/01-gpio-blink.bin 0x08000000)
 *
 * 实验现象：
 *   - 上电 LED 以 1 Hz 闪烁（亮 500 ms / 灭 500 ms）；
 *   - 按住 KEY（PA0 到 GND）时 LED 常亮；松开后恢复闪烁。
 */
#include "stm32f103_min.h"

void delay_ms(uint32_t ms);
uint32_t millis(void);

#define LED_PIN     13U
#define KEY_PIN     0U

static void led_init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_IOPCEN;                 /* 1. 开 GPIOC 时钟（APB2） */

    /* 2. PC13 配成通用推挽输出、2 MHz：CRH 的 [23:20]，复位值已是 0x4444（浮空输入），
     *    所以先清再写：CNF13=00（推挽），MODE13=10（输出 2 MHz） */
    GPIOC->CRH &= ~(0xFUL << 20);
    GPIOC->CRH |=  (0x2UL << 20);

    /* 初始熄灭：PC13 低电平点亮，所以输出高 */
    GPIOC->BSRR = (1UL << LED_PIN);
}

static void key_init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_IOPAEN;
    /* PA0 上拉/下拉输入：CNF=10，MODE=00 → 0x8；同时 ODR 位=1 选择上拉 */
    GPIOA->CRL &= ~(0xFUL << 0);
    GPIOA->CRL |=  (0x8UL << 0);
    GPIOA->ODR |=  (1UL << KEY_PIN);
}

static inline void led_on(void)   { GPIOC->BRR  = (1UL << LED_PIN); }   /* 置低 → 亮 */
static inline void led_toggle(void){ GPIOC->ODR ^= (1UL << LED_PIN); }  /* 读-改-写，单任务下无妨 */

int main(void)
{
    led_init();
    key_init();

    uint32_t last = 0;

    for (;;) {
        uint32_t now = millis();

        /* 按键按下（低电平）→ 常亮；松开 → 恢复闪烁 */
        if ((GPIOA->IDR & (1UL << KEY_PIN)) == 0) {
            led_on();
            last = now;
        } else if ((now - last) >= 500U) {
            last = now;
            led_toggle();
        }
    }
}
