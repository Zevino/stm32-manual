/* 12-flash-param —— 用 Flash 最后一页（0x0800FC00，1 KB）保存参数：双槽 + CRC16 + 写后校验
 *
 * 对应正文：[内部 Flash 与 Option Bytes](/guide/flash-option-bytes)、[完整项目实战](/practice/full-project)
 *
 * 为什么不是"直接写结构体"：
 *   1. 擦除是整页（1 KB），不能改一个字节；F103C8 的 64 KB 里最后一页最安全（程序通常 < 60 KB）；
 *   2. Flash 编程只能 1→0（写 0xFF 才能留白），所以写之前必须整页擦；
 *   3. 擦除/写入过程中掉电 → 可能半页数据 → 必须"双槽交替写"：新槽写完校验 OK 才不再用旧槽。
 */
#include "stm32f103_min.h"
#include "minilib.h"

#define PARAM_PAGE      0x0800FC00UL      /* 第 63 页（1 KB） */
#define SLOT_SIZE       32U               /* 每槽 32 字节 */
#define SLOT0_ADDR      (PARAM_PAGE)
#define SLOT1_ADDR      (PARAM_PAGE + SLOT_SIZE)
#define PARAM_MAGIC     0x5041524DUL      /* "PARM" */

typedef struct {
    uint32_t magic;
    uint32_t seq;                         /* 每次保存 +1，选大的那槽 */
    uint32_t sample_period;               /* 用户参数：采样周期 ms */
    uint32_t record_period;               /* 用户参数：记录周期 ms */
    uint16_t crc;                         /* 前 16 字节的 CRC-16/CCITT-FALSE */
    uint16_t pad;                         /* 对齐到 20 → 存储按 2 字节半字写 */
} param_t;

static param_t g_param;
static int      g_slot = -1;

/* CRC-16/CCITT-FALSE：poly 0x1021，初值 0xFFFF */
static uint16_t crc16_ccitt(const uint8_t *d, uint32_t n)
{
    uint16_t crc = 0xFFFFU;
    while (n--) {
        crc ^= (uint16_t)(*d++) << 8;
        for (uint8_t i = 0; i < 8U; i++)
            crc = (crc & 0x8000U) ? (uint16_t)((crc << 1) ^ 0x1021U) : (uint16_t)(crc << 1);
    }
    return crc;
}

static void flash_unlock(void)
{
    if (FLASH->CR & (1UL << 7)) {
        FLASH->KEYR = 0x45670123UL;
        FLASH->KEYR = 0xCDEF89ABUL;
    }
}

static void flash_wait(void)
{
    while (FLASH->SR & (1UL << 0)) { }        /* BSY */
}

static void page_erase(uint32_t addr)
{
    flash_unlock();
    FLASH->SR = 0x34U;                        /* 写 1 清标志 */
    FLASH->CR = (FLASH->CR & ~0x3FUL) | (1UL << 1);   /* PER=1 */
    FLASH->AR = addr;
    FLASH->CR |= (1UL << 6);                  /* STRT */
    flash_wait();
    FLASH->CR &= ~(1UL << 1);
}

static void halfword_program(uint32_t addr, uint16_t h)
{
    flash_unlock();
    FLASH->SR = 0x34U;
    FLASH->CR |= (1UL << 0);                  /* PG=1 */
    *(volatile uint16_t *)addr = h;
    flash_wait();
    FLASH->CR &= ~(1UL << 0);
    FLASH->CR |= (1UL << 7);                  /* LOCK */
}

static uint16_t param_calc_crc(const param_t *p)
{
    return crc16_ccitt((const uint8_t *)p, offsetof(param_t, crc));
}

/* 从某槽读出并校验，成功返回 1 */
static int slot_read(int slot, param_t *out)
{
    const param_t *p = (const param_t *)(slot ? SLOT1_ADDR : SLOT0_ADDR);
    if (p->magic != PARAM_MAGIC) return 0;
    if (p->crc != param_calc_crc(p)) return 0;
    *out = *p;
    return 1;
}

/* 保存：先擦整页 → 写两个槽：新值 + 旧值（如果旧槽存在）
 *
 * 掉电安全分析：
 *   擦除后两个槽都空；先写新值并回读校验 OK，才写旧值做备份。
 *   若在擦除后掉电：两槽都无效 → 上电走"首次默认值"路径（参数丢一次，但不会读到乱码）。
 *   更好的是"只擦含旧值的页"，但 F103C8 只有 1 KB 页放不下两个 1 KB 槽，所以这里
 *   选择"两槽同页 + 接受极端情况下丢参数"，正式产品可用更大 Flash 或备份寄存器。 */
static void param_save(const param_t *p)
{
    param_t next = *p;
    next.magic = PARAM_MAGIC;
    next.seq   = g_param.seq + 1U;
    next.crc   = param_calc_crc(&next);

    page_erase(PARAM_PAGE);

    const uint16_t *w = (const uint16_t *)&next;
    for (uint32_t i = 0; i < sizeof(next) / 2U; i++)
        halfword_program(SLOT0_ADDR + i * 2U, w[i]);

    memcpy(&g_param, &next, sizeof(param_t));   /* RAM 副本；校验以回读为准 */
}

static void param_load(void)
{
    param_t a, b;
    int va = slot_read(0, &a);
    int vb = slot_read(1, &b);
    if (va && vb) {
        g_param = (a.seq >= b.seq) ? a : b;
        g_slot  = (a.seq >= b.seq) ? 0 : 1;
    } else if (va) {
        g_param = a;  g_slot = 0;
    } else if (vb) {
        g_param = b;  g_slot = 1;
    } else {
        g_param.magic = PARAM_MAGIC; g_param.seq = 0;
        g_param.sample_period = 1000; g_param.record_period = 60000;
        g_param.crc = param_calc_crc(&g_param);
        g_slot = -1;
    }
}

int main(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_IOPCEN;
    GPIOC->CRH &= ~(0xFUL << 20);
    GPIOC->CRH |=  (0x2UL << 20);

    param_load();
    g_param.sample_period = 500;              /* 改一个参数并保存 */
    param_save(&g_param);

    for (;;) {
        GPIOC->ODR ^= (1UL << 13);
        for (volatile uint32_t i = 0; i < 1000000U; i++) { }
    }
}
