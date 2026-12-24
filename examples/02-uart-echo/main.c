/* 02-uart-echo —— USART1 115200 8N1，中断接收 + 环形缓冲，回显并每秒报一次节拍
 *
 * 对应正文：[串口 UART/USART](/peripherals/uart)
 * 接线：USB-TTL 的 RX ← PA9(TX)，TX → PA10(RX)，GND 共地
 *
 * 实验现象：串口工具（115200 8N1）发送任意字符原样回显；每秒输出一行 "tick=..."
 */
#include "stm32f103_min.h"

void delay_ms(uint32_t ms);
uint32_t millis(void);

/* ------------------------------- 环形缓冲区 ------------------------------- */
#define RB_SIZE 64U
static volatile uint8_t  rb_buf[RB_SIZE];
static volatile uint16_t rb_head, rb_tail;        /* 中断写 head，主循环写 tail */

static int rb_get(uint8_t *out)
{
    if (rb_head == rb_tail) return 0;
    *out = rb_buf[rb_tail];
    rb_tail = (uint16_t)((rb_tail + 1U) % RB_SIZE);
    return 1;
}

static void rb_put_isr(uint8_t b)
{
    uint16_t next = (uint16_t)((rb_head + 1U) % RB_SIZE);
    if (next == rb_tail) return;                  /* 满则丢 */
    rb_buf[rb_head] = b;
    rb_head = next;
}

/* -------------------------------- USART1 --------------------------------- */
static void uart_init(uint32_t pclk2)
{
    RCC->APB2ENR |= RCC_APB2ENR_USART1EN | RCC_APB2ENR_IOPAEN;

    /* PA9 = TX 复用推挽 50 MHz（CNF=10, MODE=11 → 0xB）；PA10 = RX 浮空输入（0x4） */
    GPIOA->CRH &= ~((0xFUL << 4) | (0xFUL << 8));
    GPIOA->CRH |=  (0xBUL << 4) | (0x4UL << 8);

    /* 波特率 = PCLK2 / (16 × USARTDIV)，BRR = (整+0.5 舍入)
     * 72 MHz / 115200 = 625 → 整数 39，小数 0.0625×16=1 → BRR = (39<<4)|1 = 0x271 */
    USART1->BRR = (uint32_t)((pclk2 + 115200UL / 2UL) / 115200UL);   /* 整数四舍五入，误差 < 1% */
    USART1->CR1 = USART_CR1_UE | USART_CR1_TE | USART_CR1_RE | USART_CR1_RXNEIE;
    USART1->CR2 = 0;                              /* 1 停止位 */
    USART1->CR3 = 0;                              /* 无流控 */

    NVIC_SetPriority(USART1_IRQn, 6);             /* 中优先级 */
    NVIC_EnableIRQ(USART1_IRQn);
}

static void uart_putc(uint8_t c)
{
    while ((USART1->SR & USART_SR_TXE) == 0) { }
    USART1->DR = c;
}

static void uart_puts(const char *s)
{
    while (*s) uart_putc((uint8_t)*s++);
}

static void uart_put_u32(uint32_t v)
{
    char buf[10];
    int i = 0;
    if (v == 0) { uart_putc('0'); return; }
    while (v && i < 10) { buf[i++] = (char)('0' + v % 10U); v /= 10U; }
    while (i--) uart_putc((uint8_t)buf[i]);
}

void USART1_IRQHandler(void)
{
    if (USART1->SR & USART_SR_RXNE) {
        uint8_t b = (uint8_t)USART1->DR;          /* 读 DR 自动清 RXNE */
        rb_put_isr(b);
    }
    /* 若同时出错（ORE 等），读 SR 后读 DR 也会清掉——教学简化未处理 */
}

int main(void)
{
    uart_init(72000000UL);
    uart_puts("uart echo ready\r\n");

    uint32_t last = 0;
    for (;;) {
        uint8_t b;
        while (rb_get(&b)) uart_putc(b);          /* 回显 */

        if ((millis() - last) >= 1000U) {
            last = millis();
            uart_puts("tick=");
            uart_put_u32(last / 1000U);
            uart_puts("\r\n");
        }
    }
}
