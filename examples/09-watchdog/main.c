/* 09-watchdog —— 独立看门狗 IWDG + "条件喂狗"：只有主循环确实跑到才喂，卡死则复位
 *
 * 对应正文：[看门狗 IWDG/WWDG](/peripherals/watchdog)
 *
 * 超时计算（LSI 典型 40 kHz，最坏按 60 kHz 算"最短"超时）：
 *   PR = /64 → 计数频率 40k/64 = 625 Hz（最坏 937.5 Hz）
 *   RLR = 4095 → 典型 4095/625 = 6.55 s，最坏 4095/937.5 = 4.37 s
 *   喂狗周期 1 s，留 4 倍余量，LSI 偏差再大也不会误复位。
 */
#include "stm32f103_min.h"

volatile uint32_t reset_reason;      /* 0 = 上电，非 0 = 看门狗复位 */
volatile uint32_t feed_count;

static void wdg_init(void)
{
    IWDG->KR  = 0x5555U;              /* 解锁 PR/RLR */
    IWDG->PR  = 0x04U;                /* /64：000 是 /4，011=/32，100=/64 */
    IWDG->RLR = 4095U;                /* 12 位重装值 */
    IWDG->KR  = 0xAAAAU;              /* 重装（喂一次） */
    while (IWDG->SR & 0x3U) { }       /* 等 PVU/RVU 更新完成 */
    IWDG->KR  = 0xCCCCU;              /* 启动（此后写 PR/RLR 无效，直到复位） */
}

/* 判断是否看门狗复位：RCC_CSR 的 IWDGRSTF（bit 29），写 RMVF（bit 24）清除 */
static uint32_t check_reset(void)
{
    uint32_t csr = RCC->CSR;
    RCC->CSR |= (1UL << 24);          /* RMVF：清复位标志 */
    return (csr & (1UL << 29)) ? 1U : 0U;
}

int main(void)
{
    reset_reason = check_reset();
    wdg_init();

    for (;;) {
        feed_count++;
        if ((feed_count % 500000U) == 0U) { }   /* 模拟：主循环偶发卡死时这里停住 */
        if (feed_count >= 3000000U + (reset_reason ? 1000000U : 0U)) {
            IWDG->KR = 0xAAAAU;                 /* 只有真的跑到这里才喂狗 */
            feed_count = 0;
        }
    }
}
