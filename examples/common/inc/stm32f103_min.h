/**
 * stm32f103_min.h —— 示例工程自带的最小寄存器定义（STM32F103C8 / 中容量）
 *
 * 为什么不用 ST 官方 CMSIS 头文件？
 *   示例工程要能"拷贝出来就能独立编译"，不依赖安装 Keil Pack 或下载几十 MB 的
 *   CMSIS + HAL 包。这里只定义示例用到的那部分寄存器，结构体布局与 RM0008 /
 *   stm32f103xb.h 完全一致（同名字段、同偏移）。
 *
 * 正式产品工程请使用 ST 官方头文件（stm32f103xb.h），本文件仅供学习与独立编译。
 */
#ifndef STM32F103_MIN_H
#define STM32F103_MIN_H

#include <stdint.h>
#include <stddef.h>

#define __I   volatile const
#define __O   volatile
#define __IO  volatile

/* ---------------------------------------------------------------- 内核 ---- */
typedef struct {
    __IO uint32_t CTRL;
    __IO uint32_t LOAD;
    __IO uint32_t VAL;
    __I  uint32_t CALIB;
} SysTick_Type;

typedef struct {
    __IO uint32_t CPUID;
    __IO uint32_t ICSR;
    __IO uint32_t VTOR;
    __IO uint32_t AIRCR;
    __IO uint32_t SCR;
    __IO uint32_t CCR;
    uint8_t       SHP[12];
    __IO uint32_t SHCSR;
} SCB_Type;

typedef struct {
    __IO uint32_t ISER[8];
    uint32_t      RESERVED0[24];
    __IO uint32_t ICER[8];
    uint32_t      RESERVED1[24];
    __IO uint32_t ISPR[8];
    uint32_t      RESERVED2[24];
    __IO uint32_t ICPR[8];
    uint32_t      RESERVED3[24];
    __IO uint32_t IABR[8];
    uint32_t      RESERVED4[56];
    __IO uint8_t  IP[240];
} NVIC_Type;

#define SysTick   ((SysTick_Type *) 0xE000E010UL)
#define SCB       ((SCB_Type *)     0xE000ED00UL)
#define NVIC      ((NVIC_Type *)    0xE000E100UL)

static inline void __disable_irq(void) { __asm volatile ("cpsid i" ::: "memory"); }
static inline void __enable_irq(void)  { __asm volatile ("cpsie i" ::: "memory"); }
static inline void __dsb(void)         { __asm volatile ("dsb 0xF" ::: "memory"); }
static inline void __isb(void)         { __asm volatile ("isb 0xF" ::: "memory"); }

static inline void NVIC_EnableIRQ(int irqn)
{
    NVIC->ISER[(uint32_t)irqn >> 5] = (1UL << ((uint32_t)irqn & 0x1FUL));
}
static inline void NVIC_SetPriority(int irqn, uint32_t prio)
{
    NVIC->IP[irqn] = (uint8_t)(prio << 4);
}

/* 中容量 F103 的外部中断号（与 stm32f103xb.h 的 IRQn_Type 一致） */
typedef enum {
    WWDG_IRQn = 0, PVD_IRQn = 1, TAMPER_IRQn = 2, RTC_IRQn = 3, FLASH_IRQn = 4,
    RCC_IRQn = 5, EXTI0_IRQn = 6, EXTI1_IRQn = 7, EXTI2_IRQn = 8, EXTI3_IRQn = 9,
    EXTI4_IRQn = 10, DMA1_Channel1_IRQn = 11, DMA1_Channel2_IRQn = 12,
    DMA1_Channel3_IRQn = 13, DMA1_Channel4_IRQn = 14, DMA1_Channel5_IRQn = 15,
    DMA1_Channel6_IRQn = 16, DMA1_Channel7_IRQn = 17, ADC1_2_IRQn = 18,
    USB_HP_CAN1_TX_IRQn = 19, USB_LP_CAN1_RX0_IRQn = 20, CAN1_RX1_IRQn = 21,
    CAN1_SCE_IRQn = 22, EXTI9_5_IRQn = 23, TIM1_BRK_IRQn = 24, TIM1_UP_IRQn = 25,
    TIM1_TRG_COM_IRQn = 26, TIM1_CC_IRQn = 27, TIM2_IRQn = 28, TIM3_IRQn = 29,
    TIM4_IRQn = 30, I2C1_EV_IRQn = 31, I2C1_ER_IRQn = 32, I2C2_EV_IRQn = 33,
    I2C2_ER_IRQn = 34, SPI1_IRQn = 35, SPI2_IRQn = 36, USART1_IRQn = 37,
    USART2_IRQn = 38, USART3_IRQn = 39, EXTI15_10_IRQn = 40, RTC_Alarm_IRQn = 41,
    USBWakeUp_IRQn = 42
} IRQn_Type;

/* ------------------------------------------------------------ 外设结构 ---- */
typedef struct {
    __IO uint32_t CR;
    __IO uint32_t CFGR;
    __IO uint32_t CIR;
    __IO uint32_t APB2RSTR;
    __IO uint32_t APB1RSTR;
    __IO uint32_t AHBENR;
    __IO uint32_t APB2ENR;
    __IO uint32_t APB1ENR;
    __IO uint32_t BDCR;
    __IO uint32_t CSR;
} RCC_TypeDef;

typedef struct {
    __IO uint32_t CRL;
    __IO uint32_t CRH;
    __IO uint32_t IDR;
    __IO uint32_t ODR;
    __IO uint32_t BSRR;
    __IO uint32_t BRR;
    __IO uint32_t LCKR;
} GPIO_TypeDef;

typedef struct {
    __IO uint32_t EVCR;
    __IO uint32_t MAPR;
    __IO uint32_t EXTICR[4];
    uint32_t      RESERVED0;
    __IO uint32_t MAPR2;
} AFIO_TypeDef;

typedef struct {
    __IO uint32_t IMR;
    __IO uint32_t EMR;
    __IO uint32_t RTSR;
    __IO uint32_t FTSR;
    __IO uint32_t SWIER;
    __IO uint32_t PR;
} EXTI_TypeDef;

typedef struct {
    __IO uint32_t ACR;
    __IO uint32_t KEYR;
    __IO uint32_t OPTKEYR;
    __IO uint32_t SR;
    __IO uint32_t CR;
    __IO uint32_t AR;
    __IO uint32_t OBR;
    __IO uint32_t WRPR;
} FLASH_TypeDef;

typedef struct {
    __IO uint32_t SR;
    __IO uint32_t DR;
    __IO uint32_t BRR;
    __IO uint32_t CR1;
    __IO uint32_t CR2;
    __IO uint32_t CR3;
    __IO uint32_t GTPR;
} USART_TypeDef;

typedef struct {
    __IO uint32_t CR1;
    __IO uint32_t CR2;
    __IO uint32_t SMCR;
    __IO uint32_t DIER;
    __IO uint32_t SR;
    __IO uint32_t EGR;
    __IO uint32_t CCMR1;
    __IO uint32_t CCMR2;
    __IO uint32_t CCER;
    __IO uint32_t CNT;
    __IO uint32_t PSC;
    __IO uint32_t ARR;
    __IO uint32_t RCR;
    __IO uint32_t CCR1;
    __IO uint32_t CCR2;
    __IO uint32_t CCR3;
    __IO uint32_t CCR4;
    __IO uint32_t BDTR;
    __IO uint32_t DCR;
    __IO uint32_t DMAR;
} TIM_TypeDef;

typedef struct {
    __IO uint32_t SR;
    __IO uint32_t CR1;
    __IO uint32_t CR2;
    __IO uint32_t SMPR1;
    __IO uint32_t SMPR2;
    __IO uint32_t JOFR1;
    __IO uint32_t JOFR2;
    __IO uint32_t JOFR3;
    __IO uint32_t JOFR4;
    __IO uint32_t HTR;
    __IO uint32_t LTR;
    __IO uint32_t SQR1;
    __IO uint32_t SQR2;
    __IO uint32_t SQR3;
    __IO uint32_t JSQR;
    __IO uint32_t JDR1;
    __IO uint32_t JDR2;
    __IO uint32_t JDR3;
    __IO uint32_t JDR4;
    __IO uint32_t DR;
} ADC_TypeDef;

typedef struct {
    __IO uint32_t CCR;
    __IO uint32_t CNDTR;
    __IO uint32_t CPAR;
    __IO uint32_t CMAR;
} DMA_Channel_TypeDef;

typedef struct {
    __IO uint32_t ISR;
    __IO uint32_t IFCR;
    uint32_t      RESERVED0[2];
    DMA_Channel_TypeDef CH[7];      /* CH[0] = DMA1_Channel1 … */
} DMA_TypeDef;

typedef struct {
    __IO uint32_t CR1;
    __IO uint32_t CR2;
    __IO uint32_t SR;
    __IO uint32_t DR;
    __IO uint32_t CRCPR;
    __IO uint32_t RXCRCR;
    __IO uint32_t TXCRCR;
} SPI_TypeDef;

typedef struct {
    __IO uint32_t KR;
    __IO uint32_t PR;
    __IO uint32_t RLR;
    __IO uint32_t SR;
} IWDG_TypeDef;

typedef struct {
    __IO uint32_t CR;
    __IO uint32_t CSR;
} PWR_TypeDef;

typedef struct {
    __IO uint32_t CRH;
    __IO uint32_t CRL;
    __IO uint32_t PRLH;
    __IO uint32_t PRLL;
    __IO uint32_t DIVH;
    __IO uint32_t DIVL;
    __IO uint32_t CNTH;
    __IO uint32_t CNTL;
    __IO uint32_t ALRH;
    __IO uint32_t ALRL;
} RTC_TypeDef;

/* -------------------------------------------------------------- 基地址 ---- */
#define FLASH_BASE   0x08000000UL
#define PERIPH_BASE  0x40000000UL

#define RCC       ((RCC_TypeDef *)   (PERIPH_BASE + 0x21000UL))
#define FLASH     ((FLASH_TypeDef *) (PERIPH_BASE + 0x22000UL))
#define PWR       ((PWR_TypeDef *)   (PERIPH_BASE + 0x07000UL))
#define AFIO      ((AFIO_TypeDef *)  (PERIPH_BASE + 0x10000UL))
#define EXTI      ((EXTI_TypeDef *)  (PERIPH_BASE + 0x10400UL))
#define GPIOA     ((GPIO_TypeDef *)  (PERIPH_BASE + 0x10800UL))
#define GPIOB     ((GPIO_TypeDef *)  (PERIPH_BASE + 0x10C00UL))
#define GPIOC     ((GPIO_TypeDef *)  (PERIPH_BASE + 0x11000UL))
#define GPIOD     ((GPIO_TypeDef *)  (PERIPH_BASE + 0x11400UL))
#define ADC1      ((ADC_TypeDef *)   (PERIPH_BASE + 0x12400UL))
#define ADC2      ((ADC_TypeDef *)   (PERIPH_BASE + 0x12800UL))
#define SPI1      ((SPI_TypeDef *)   (PERIPH_BASE + 0x13000UL))
#define SPI2      ((SPI_TypeDef *)   (PERIPH_BASE + 0x03800UL))
#define USART1    ((USART_TypeDef *) (PERIPH_BASE + 0x13800UL))
#define USART2    ((USART_TypeDef *) (PERIPH_BASE + 0x04400UL))
#define USART3    ((USART_TypeDef *) (PERIPH_BASE + 0x04800UL))
#define IWDG      ((IWDG_TypeDef *)  (PERIPH_BASE + 0x03000UL))
#define RTC       ((RTC_TypeDef *)   (PERIPH_BASE + 0x02800UL))
#define TIM2      ((TIM_TypeDef *)   (PERIPH_BASE + 0x00000UL))
#define TIM3      ((TIM_TypeDef *)   (PERIPH_BASE + 0x00400UL))
#define TIM4      ((TIM_TypeDef *)   (PERIPH_BASE + 0x00800UL))
#define DMA1      ((DMA_TypeDef *)   (PERIPH_BASE + 0x20000UL))

/* RCC_APB2ENR 位（RM0008 7.3.7） */
#define RCC_APB2ENR_AFIOEN     (1UL << 0)
#define RCC_APB2ENR_IOPAEN     (1UL << 2)
#define RCC_APB2ENR_IOPBEN     (1UL << 3)
#define RCC_APB2ENR_IOPCEN     (1UL << 4)
#define RCC_APB2ENR_IOPDEN     (1UL << 5)
#define RCC_APB2ENR_ADC1EN     (1UL << 9)
#define RCC_APB2ENR_TIM1EN     (1UL << 11)
#define RCC_APB2ENR_SPI1EN     (1UL << 12)
#define RCC_APB2ENR_USART1EN   (1UL << 14)

/* RCC_APB1ENR 位（RM0008 7.3.8） */
#define RCC_APB1ENR_TIM2EN     (1UL << 0)
#define RCC_APB1ENR_TIM3EN     (1UL << 1)
#define RCC_APB1ENR_TIM4EN     (1UL << 2)
#define RCC_APB1ENR_WWDGEN     (1UL << 11)
#define RCC_APB1ENR_SPI2EN     (1UL << 14)
#define RCC_APB1ENR_USART2EN   (1UL << 17)
#define RCC_APB1ENR_USART3EN   (1UL << 18)
#define RCC_APB1ENR_I2C1EN     (1UL << 21)
#define RCC_APB1ENR_I2C2EN     (1UL << 22)
#define RCC_APB1ENR_CAN1EN     (1UL << 25)
#define RCC_APB1ENR_BKPEN      (1UL << 27)
#define RCC_APB1ENR_PWREN      (1UL << 28)

/* RCC_AHBENR 位（RM0008 7.3.6） */
#define RCC_AHBENR_DMA1EN      (1UL << 0)
#define RCC_AHBENR_SRAMEN      (1UL << 2)
#define RCC_AHBENR_FLITFEN     (1UL << 4)

/* FLASH_ACR */
#define FLASH_ACR_LATENCY_0    (0UL << 0)
#define FLASH_ACR_LATENCY_1    (1UL << 0)
#define FLASH_ACR_LATENCY_2    (2UL << 0)
#define FLASH_ACR_PRFTBE       (1UL << 4)

/* USART_SR */
#define USART_SR_RXNE          (1UL << 5)
#define USART_SR_TC            (1UL << 6)
#define USART_SR_TXE           (1UL << 7)

/* USART_CR1 */
#define USART_CR1_RE           (1UL << 2)
#define USART_CR1_TE           (1UL << 3)
#define USART_CR1_RXNEIE       (1UL << 5)
#define USART_CR1_UE           (1UL << 13)

/* ADC_CR2 */
#define ADC_CR2_ADON           (1UL << 0)
#define ADC_CR2_CONT           (1UL << 1)
#define ADC_CR2_CAL            (1UL << 2)
#define ADC_CR2_RSTCAL         (1UL << 3)
#define ADC_CR2_DMA            (1UL << 8)
#define ADC_CR2_EXTSEL_0       (1UL << 17)
#define ADC_CR2_EXTSEL_1       (1UL << 18)
#define ADC_CR2_EXTSEL_2       (1UL << 19)
#define ADC_CR2_EXTTRIG        (1UL << 20)
#define ADC_CR2_SWSTART        (1UL << 22)

/* DMA_CCR */
#define DMA_CCR_EN             (1UL << 0)
#define DMA_CCR_TCIE           (1UL << 1)
#define DMA_CCR_HTIE           (1UL << 2)
#define DMA_CCR_TEIE           (1UL << 3)
#define DMA_CCR_CIRC           (1UL << 5)
#define DMA_CCR_PINC           (1UL << 6)
#define DMA_CCR_MINC           (1UL << 7)
#define DMA_CCR_PSIZE_16       (1UL << 8)
#define DMA_CCR_MSIZE_16       (1UL << 10)

#endif /* STM32F103_MIN_H */
