/* 06-i2c-scan —— 软件 I2C 扫描 PB6/PB7 上的器件地址（开漏 + 外接 4.7kΩ 上拉）
 *
 * 对应正文：[I2C 总线](/peripherals/i2c)、[完整项目实战](/practice/full-project)
 *
 * 为什么用软件 I2C 做扫描：硬件 I2C 在总线被从机拉住（SDA 一直低）时会卡在 BUSY，
 *   而扫描本来就是"探测有没有人应答"，软件位操作能逐位看清总线状态、也天然带超时。
 * 硬件 I2C 版完整读写见 [I2C 总线](/peripherals/i2c)。
 */
#include "stm32f103_min.h"

void delay_ms(uint32_t ms);

/* 位操作：ODR 写 SCL/SDA，IDR 读 SDA。PB6=SCL，PB7=SDA，开漏输出 2 MHz（CNF=01, MODE=10 → 0x6）
 * 开漏 + ODR=1 时线由外部上拉拉高；ODR=0 时拉低。 */
#define SCL_HIGH()  (GPIOB->BSRR = (1UL << 6))
#define SCL_LOW()   (GPIOB->BRR  = (1UL << 6))
#define SDA_HIGH()  (GPIOB->BSRR = (1UL << 7))
#define SDA_LOW()   (GPIOB->BRR  = (1UL << 7))
#define SDA_READ()  ((GPIOB->IDR & (1UL << 7)) ? 1U : 0U)

static void i2c_delay(void) { for (volatile uint32_t i = 0; i < 40U; i++) { } }  /* ≈100 kHz 半周期 */

static void i2c_start(void)
{
    SDA_HIGH(); SCL_HIGH(); i2c_delay();
    SDA_LOW();  i2c_delay();
    SCL_LOW();  i2c_delay();
}

static void i2c_stop(void)
{
    SDA_LOW(); SCL_HIGH(); i2c_delay();
    SDA_HIGH(); i2c_delay();
}

/* 发送 8 位，返回从机应答（0 = ACK，1 = NACK） */
static int i2c_write_byte(uint8_t b)
{
    for (uint8_t i = 0; i < 8U; i++) {
        if (b & 0x80U) SDA_HIGH(); else SDA_LOW();
        i2c_delay();
        SCL_HIGH(); i2c_delay();
        SCL_LOW();  i2c_delay();
        b <<= 1;
    }
    SDA_HIGH();          /* 释放 SDA，交给从机拉低应答 */
    i2c_delay();
    SCL_HIGH(); i2c_delay();
    int nack = SDA_READ();   /* 从机拉低 → 0 */
    SCL_LOW(); i2c_delay();
    return nack;
}

/* 9 个时钟总线恢复：从机在传输中被复位可能拉住 SDA，必须时钟到它释放 */
static void i2c_recover(void)
{
    SDA_HIGH();
    for (uint8_t i = 0; i < 9U; i++) {
        SCL_LOW(); i2c_delay();
        SCL_HIGH(); i2c_delay();
    }
    i2c_stop();
}

static void scan_bus(void)
{
    for (uint8_t addr = 0x08U; addr <= 0x77U; addr++) {
        i2c_start();
        int nack = i2c_write_byte((uint8_t)(addr << 1));     /* 写地址 */
        i2c_stop();
        if (nack == 0) {
            /* 找到器件：真实工程把 addr 加到列表并做上电自检（见 full-project） */
            __asm volatile ("nop");
        }
        if (SDA_READ() == 0) i2c_recover();                  /* 有器件异常拉低 SDA → 恢复 */
    }
}

int main(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_IOPBEN;
    /* PB6/PB7 开漏 2 MHz：CNF=01, MODE=10 → 0x6 */
    GPIOB->CRL &= ~((0xFUL << 24) | (0xFUL << 28));
    GPIOB->CRL |=  (0x6UL << 24) | (0x6UL << 28);
    SCL_HIGH(); SDA_HIGH();

    for (;;) {
        scan_bus();
        delay_ms(2000);
    }
}
