/* 04-exti-key —— PA0 下降沿外部中断，中断里只置标志，主循环消抖后翻转 LED（PC13）
 *
 * 对应正文：[外部中断 EXTI/AFIO](/peripherals/exit)、[中断、NVIC 与异常](/core/interrupts)
 *
 * 为什么中断里不直接 delay 消抖：中断里死等会阻塞其他中断；而且按键抖动会在
 *   中断里产生多次触发。正确做法 = 中断只"记一笔"，消抖放主循环。
 */
#include "stm32f103_min.h"

void delay_ms(uint32_t ms);
uint32_t millis(void);

static volatile uint32_t key_irq_count = 0;
static volatile uint8_t  key_pressed_flag = 0;

static void led_init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_IOPCEN;
    GPIOC->CRH &= ~(0xFUL << 20);
    GPIOC->CRH |=  (0x2UL << 20);
    GPIOC->BSRR = (1UL << 13);                    /* 灭：PC13 高 */
}

static void key_exti_init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_IOPAEN | RCC_APB2ENR_AFIOEN;

    /* PA0 上拉输入（按下接地 → 下降沿） */
    GPIOA->CRL &= ~(0xFUL << 0);
    GPIOA->CRL |=  (0x8UL << 0);
    GPIOA->ODR |=  (1UL << 0);

    /* AFIO_EXTICR1 的 [3:0] = 0000 → EXTI0 线接 PA0（复位值就是 0，显式写更清楚） */
    AFIO->EXTICR[0] &= ~0xFUL;

    EXTI->IMR  |=  (1UL << 0);                    /* 开放 EXTI0 中断 */
    EXTI->RTSR &= ~(1UL << 0);                    /* 不要上升沿 */
    EXTI->FTSR |=  (1UL << 0);                    /* 下降沿触发 */
    EXTI->PR    =  (1UL << 0);                    /* 写 1 清挂起（写前可能有残留） */

    NVIC_SetPriority(EXTI0_IRQn, 5);              /* 比 USART 略高，比 SysTick 低 */
    NVIC_EnableIRQ(EXTI0_IRQn);
}

void EXTI0_IRQHandler(void)
{
    if (EXTI->PR & (1UL << 0)) {
        EXTI->PR = (1UL << 0);                    /* 必须软件清挂起 */
        key_irq_count++;
        key_pressed_flag = 1;
    }
}

int main(void)
{
    led_init();
    key_exti_init();

    for (;;) {
        if (key_pressed_flag) {
            key_pressed_flag = 0;
            delay_ms(20);                         /* 消抖（主循环里可以做阻塞等待） */
            if ((GPIOA->IDR & 1UL) == 0) {        /* 确认仍按下 */
                GPIOC->ODR ^= (1UL << 13);        /* 翻转 LED */
            }
        }
    }
}
