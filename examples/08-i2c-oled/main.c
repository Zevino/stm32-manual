/* 08-i2c-oled —— 软件 I2C 驱动 SSD1306 0.96" OLED（PB6=SCL, PB7=SDA，地址 0x3C）
 *
 * 对应正文：[I2C 总线](/peripherals/i2c)、[完整项目实战](/practice/full-project)
 *
 * 只带 5×7 点阵字模里的 8 个字符（空格 + STM32 OK 用到的字母），够验证屏和总线。
 * 完整字库与只刷变化区的方法见 full-project。
 */
#include "stm32f103_min.h"

void delay_ms(uint32_t ms);

#define SCL_HIGH()  (GPIOB->BSRR = (1UL << 6))
#define SCL_LOW()   (GPIOB->BRR  = (1UL << 6))
#define SDA_HIGH()  (GPIOB->BSRR = (1UL << 7))
#define SDA_LOW()   (GPIOB->BRR  = (1UL << 7))

static void dly(void) { for (volatile uint32_t i = 0; i < 40U; i++) { } }

static void i2c_start(void)
{
    SDA_HIGH(); SCL_HIGH(); dly(); SDA_LOW(); dly(); SCL_LOW(); dly();
}
static void i2c_stop(void)
{
    SDA_LOW(); dly(); SCL_HIGH(); dly(); SDA_HIGH(); dly();
}
static void i2c_write(uint8_t b)
{
    for (uint8_t i = 0; i < 8U; i++) {
        if (b & 0x80U) SDA_HIGH(); else SDA_LOW();
        dly(); SCL_HIGH(); dly(); SCL_LOW(); dly();
        b <<= 1;
    }
    SDA_HIGH(); dly(); SCL_HIGH(); dly(); SCL_LOW();   /* 应答位留空，不检查 */
}

/* SSD1306 的 I2C 格式：地址 + 控制字节(0x00 命令 / 0x40 数据) + 若干字节 */
static void oled_cmd(uint8_t c)
{
    i2c_start();
    i2c_write(0x78);          /* 0x3C << 1 */
    i2c_write(0x00);          /* Co=0, D/C#=0 → 命令 */
    i2c_write(c);
    i2c_stop();
}

static void oled_data(const uint8_t *d, uint16_t n)
{
    i2c_start();
    i2c_write(0x78);
    i2c_write(0x40);          /* Co=0, D/C#=1 → 数据流 */
    while (n--) i2c_write(*d++);
    i2c_stop();
}

static uint8_t fb[8][128];    /* 页 0~7 × 列 0~127，每字节竖排 8 像素 */

/* 最小字模：每个字符 5 列 × 8 像素（5×7 居中），列低位在顶 */
static const uint8_t font5x7[][5] = {
    /* ' ' */ {0x00,0x00,0x00,0x00,0x00},
    /* '2' */ {0x42,0x61,0x51,0x49,0x46},
    /* '3' */ {0x21,0x41,0x45,0x4B,0x31},
    /* 'K' */ {0x7F,0x08,0x14,0x22,0x41},
    /* 'M' */ {0x7F,0x02,0x0C,0x02,0x7F},
    /* 'O' */ {0x3E,0x41,0x41,0x41,0x3E},
    /* 'S' */ {0x46,0x49,0x49,0x49,0x31},
    /* 'T' */ {0x01,0x01,0x7F,0x01,0x01},
};

static void oled_putc(uint8_t col, uint8_t page, char c)
{
    uint8_t idx = 0;
    switch (c) {
    case ' ': idx = 0; break; case '2': idx = 1; break; case '3': idx = 2; break;
    case 'K': idx = 3; break; case 'M': idx = 4; break; case 'O': idx = 5; break;
    case 'S': idx = 6; break; case 'T': idx = 7; break; default: idx = 0;
    }
    for (uint8_t i = 0; i < 5U && (col + i) < 128U; i++)
        fb[page][col + i] = font5x7[idx][i];
}

static void oled_flush(void)
{
    for (uint8_t p = 0; p < 8U; p++) {
        oled_cmd((uint8_t)(0xB0U | p));
        oled_cmd(0x00);
        oled_cmd(0x10);
        oled_data(fb[p], 128U);
    }
}

static void oled_init(void)
{
    /* 上电稳定 */
    delay_ms(50);
    oled_cmd(0xAE);                 /* 关显示 */
    oled_cmd(0xD5); oled_cmd(0x80); /* 时钟分频 */
    oled_cmd(0xA8); oled_cmd(0x3F); /* 复用率 64 */
    oled_cmd(0xD3); oled_cmd(0x00); /* 显示偏移 0 */
    oled_cmd(0x40);                 /* 起始行 0 */
    oled_cmd(0x8D); oled_cmd(0x14); /* ★ 电荷泵开，不开黑屏 */
    oled_cmd(0x20); oled_cmd(0x00); /* 水平寻址 */
    oled_cmd(0xA1); oled_cmd(0xC8); /* 段重映射 + 扫描方向（按模块方向调整） */
    oled_cmd(0xDA); oled_cmd(0x12); /* COM 引脚配置 */
    oled_cmd(0x81); oled_cmd(0xCF); /* 对比度 */
    oled_cmd(0xD9); oled_cmd(0xF1); /* 预充电 */
    oled_cmd(0xDB); oled_cmd(0x40); /* VCOMH */
    oled_cmd(0xA4); oled_cmd(0xA6); /* 恢复显示 / 非反显 */
    oled_cmd(0xAF);                 /* 开显示 */
}

int main(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_IOPBEN;
    GPIOB->CRL &= ~((0xFUL << 24) | (0xFUL << 28));
    GPIOB->CRL |=  (0x6UL << 24) | (0x6UL << 28);   /* PB6/PB7 开漏 2 MHz */
    SCL_HIGH(); SDA_HIGH();

    oled_init();
    for (uint8_t i = 0; i < 8U; i++)
        for (uint8_t j = 0; j < 128U; j++) fb[i][j] = 0;

    const char *msg = "STM32 OK";
    uint8_t col = 44;                 /* 8 字符 × 6 px = 48 px，居中 */
    while (*msg) oled_putc(col, 3, *msg), col += 6U, msg++;

    oled_flush();
    for (;;) { }
}
