/* 10-rtc-tick —— 备份域 RTC：无外部晶振时用 LSI 驱动 32 位秒计数，每秒亮灭 LED
 *
 * 对应正文：[RTC 与备份域](/peripherals/rtc)
 *
 * 为什么用 LSI：Blue Pill 的 32.768 kHz 晶振常不焊或受负载电容影响不起振；
 *   先用 LSI（约 40 kHz，偏 10~50%）验证寄存器路径，接上 LSE 后把 RTCSEL 换成 10。
 */
#include "stm32f103_min.h"

volatile uint32_t rtc_seconds;

static void rtc_lsi_init(void)
{
    RCC->APB1ENR |= RCC_APB1ENR_PWREN | RCC_APB1ENR_BKPEN;
    PWR->CR |= (1UL << 8);                        /* DBP：使能备份域写访问 */

    RCC->CSR |= (1UL << 0);                       /* LSION：开 LSI */
    while ((RCC->CSR & (1UL << 1)) == 0) { }      /* LSIRDY */

    RCC->BDCR |= (1UL << 15);                     /* BDRST：复位备份域（清掉旧 RTCSEL） */
    RCC->BDCR &= ~(1UL << 15);
    RCC->BDCR = (RCC->BDCR & ~(0x3UL << 8)) | (0x2UL << 8);   /* RTCSEL = 10 → LSI */
    RCC->BDCR |= (1UL << 0);                      /* RTCEN：RTC 时钟使能 */
}

static void rtc_count_init(void)
{
    while ((RTC->CRL & (1UL << 5)) == 0) { }      /* 等 RTOFF=1：上一次写已完成 */
    RTC->CRL |= (1UL << 0);                       /* CNF：进入配置模式 */
    RTC->PRLH = 0;
    RTC->PRLL = 40000U - 1U;                      /* LSI 40 kHz → 1 Hz 分频 */
    RTC->CRL &= ~(1UL << 0);                      /* 退出配置模式，写生效 */
    while ((RTC->CRL & (1UL << 3)) == 0) { }      /* RSF：等阴影寄存器同步 */
}

static uint32_t rtc_read(void)
{
    uint32_t hi1, lo, hi2;
    do {                                          /* 读 CNT 可能进位，需两次确认 */
        hi1 = RTC->CNTH;
        lo  = RTC->CNTL;
        hi2 = RTC->CNTH;
    } while (hi1 != hi2);
    return (hi1 << 16) | lo;
}

int main(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_IOPCEN;
    GPIOC->CRH &= ~(0xFUL << 20);
    GPIOC->CRH |=  (0x2UL << 20);
    GPIOC->BSRR = (1UL << 13);

    rtc_lsi_init();
    rtc_count_init();

    uint32_t prev = rtc_read();
    for (;;) {
        uint32_t now = rtc_read();
        if (now != prev) {                        /* RTC 秒 +1 → 翻转 LED（LSI 下约 1 s） */
            prev = now;
            GPIOC->ODR ^= (1UL << 13);
        }
    }
}
