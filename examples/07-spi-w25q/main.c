/* 07-spi-w25q —— SPI1 读 W25Q32 的 JEDEC ID（0x9F → EF 40 16），验证 SPI 接线
 *
 * 对应正文：[SPI 总线](/peripherals/spi)、[完整项目实战](/practice/full-project)
 * 接线：PA5=SCK→CLK，PA6=MISO→DO，PA7=MOSI→DI，PA4=CS→/CS，模块 3V3/GND
 *
 * 为什么先读 ID：读 ID 不依赖擦写状态，能一次性确认 4 根线 + 片选 + 供电都对；
 *   读出来是 0x00/0xFF 才是接线问题，读出来是别的值说明芯片型号或模式问题。
 */
#include "stm32f103_min.h"

void delay_ms(uint32_t ms);

#define CS_LOW()   (GPIOA->BRR  = (1UL << 4))
#define CS_HIGH()  (GPIOA->BSRR = (1UL << 4))

volatile uint8_t flash_id[3];

static void spi_init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_SPI1EN | RCC_APB2ENR_IOPAEN;

    /* PA4 = 通用推挽 50 MHz（0x3，片选手动控制）；PA5(SCK)/PA7(MOSI) = 复用推挽 50 MHz（0xB）；
     * PA6(MISO) = 浮空输入（0x4）。CRL 的 4 位字段：PA4=[19:16] PA5=[23:20] PA6=[27:24] PA7=[31:28] */
    GPIOA->CRL &= ~((0xFUL << 16) | (0xFUL << 20) | (0xFUL << 24) | (0xFUL << 28));
    GPIOA->CRL |=  (0x3UL << 16) | (0xBUL << 20) | (0x4UL << 24) | (0xBUL << 28);
    CS_HIGH();

    /* SPI1：主模式，fPCLK/16 = 72/16 = 4.5 MHz（W25Q32 读 ID 支持到 50 MHz，先用慢速稳妥）
     * MSTR=1 [2]，SPE=1 [6]，SSM=1 [9] + SSI=1 [8]（软件片选，避免 MODF 故障）
     * BR[5:3]=011 (/16)，CPOL=0 CPHA=0（模式 0），LSBFIRST=0（MSB 先） */
    SPI1->CR1 = (1UL << 2) | (1UL << 6) | (1UL << 9) | (1UL << 8) | (0x3UL << 3);
    SPI1->CR2 = 0;
}

static uint8_t spi_xfer(uint8_t b)
{
    while ((SPI1->SR & (1UL << 1)) == 0) { }      /* TXE */
    *(volatile uint8_t *)&SPI1->DR = b;           /* 8 位访问，只写低 8 位 */
    while ((SPI1->SR & (1UL << 0)) == 0) { }      /* RXNE */
    return *(volatile uint8_t *)&SPI1->DR;
}

static void w25q_read_id(void)
{
    CS_LOW();
    spi_xfer(0x9F);                               /* JEDEC ID 命令 */
    flash_id[0] = spi_xfer(0xFF);                 /* 厂商 = 0xEF (Winbond) */
    flash_id[1] = spi_xfer(0xFF);                 /* 类型 = 0x40 (W25Q32) */
    flash_id[2] = spi_xfer(0xFF);                 /* 容量代码 = 0x16 */
    CS_HIGH();
}

int main(void)
{
    spi_init();

    for (;;) {
        w25q_read_id();
        delay_ms(1000);
    }
}
