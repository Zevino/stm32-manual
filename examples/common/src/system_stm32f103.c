/* system_stm32f103.c —— 72 MHz 系统时钟 + 全局节拍
 *
 * 对应正文：[第一个工程](/guide/hello-world)、[时钟系统](/core/clocks)
 *
 * RCC_CFGR 位分布（RM0008 7.3.2）：
 *   [1:0] SW   [3:2] SWS   [7:4] HPRE   [10:8] PPRE1   [13:11] PPRE2
 *   [15:14] ADCPRE   [16] PLLSRC   [17] PLLXTPRE   [21:18] PLLMUL
 */
#include "stm32f103_min.h"

uint32_t SystemCoreClock = 8000000UL;     /* 复位后默认 HSI 8 MHz */
volatile uint32_t g_tick_ms = 0;          /* 1 ms 节拍，由 SysTick 中断递增 */

void SystemInit(void)
{
    /* 1. 打开 HSE（8 MHz 晶振）并等待就绪 */
    RCC->CR |= (1UL << 16);                    /* HSEON */
    while ((RCC->CR & (1UL << 17)) == 0) { }   /* HSERDY */

    /* 2. Flash 等待周期：48~72 MHz 需要 2 WS，并开预取缓冲（见 hello-world） */
    FLASH->ACR = FLASH_ACR_PRFTBE | FLASH_ACR_LATENCY_2;

    /* 3. PLL：HSE 8 MHz × 9 = 72 MHz（PLLSRC=1 选 HSE，PLLMUL=0111 即 ×9） */
    RCC->CFGR &= ~((1UL << 16) | (1UL << 17) | (0xFUL << 18));
    RCC->CFGR |=  (0x7UL << 18);               /* PLLMUL = ×9 */
    RCC->CR   |=  (1UL << 24);                 /* PLLON */
    while ((RCC->CR & (1UL << 25)) == 0) { }   /* PLLRDY */

    /* 4. 总线分频 + 切换 SYSCLK：
     *    AHB  HPRE  = 0000 → /1   → 72 MHz
     *    APB2 PPRE2 = 000  → /1   → 72 MHz（USART1、SPI1、TIM1 在这）
     *    APB1 PPRE1 = 100  → /2   → 36 MHz（APB1 上限 36 MHz，绝对不能 /1！）
     *    ADCPRE     = 10   → /6   → ADC 12 MHz（上限 14 MHz）
     */
    RCC->CFGR = (RCC->CFGR & ~((0xFUL << 4) | (0x7UL << 8) | (0x7UL << 11) | (0x3UL << 14)))
              | (0x0UL << 4)                   /* HPRE  = /1 */
              | (0x4UL << 8)                   /* PPRE1 = /2 → 36 MHz */
              | (0x0UL << 11)                  /* PPRE2 = /1 → 72 MHz */
              | (0x2UL << 14)                  /* ADCPRE= /6 → 12 MHz */
              | (0x7UL << 18);                 /* PLLMUL 保持 ×9 */

    RCC->CFGR = (RCC->CFGR & ~0x3UL) | 0x2UL;  /* SW = 10 → PLL */
    while ((RCC->CFGR & (0x3UL << 2)) != (0x2UL << 2)) { }   /* SWS = 10（PLL 已生效） */

    SystemCoreClock = 72000000UL;

    /* 5. SysTick 1 ms：HCLK/8 = 9 MHz，重装 9000-1=8999 */
    SysTick->LOAD = (SystemCoreClock / 8UL / 1000UL) - 1UL;
    SysTick->VAL  = 0;
    SysTick->CTRL = (1UL << 2) | (1UL << 1) | (1UL << 0);    /* CLKSOURCE=HCLK/8, TICKINT, ENABLE */
}

uint32_t millis(void)
{
    return g_tick_ms;
}

void delay_ms(uint32_t ms)
{
    uint32_t t0 = g_tick_ms;
    while ((g_tick_ms - t0) < ms) { }          /* 无符号差值，回绕安全 */
}

void SysTick_Handler(void)
{
    g_tick_ms++;
}
