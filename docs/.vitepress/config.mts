import { defineConfig } from 'vitepress'
import { withMermaid } from 'vitepress-plugin-mermaid'

export default withMermaid(defineConfig({
  lang: 'zh-CN',
  title: 'STM32 学习手册',
  description: '基于 STM32F103/F407/H743 的多系列细致入门手册 —— 寄存器 + HAL 双版本代码',
  cleanUrls: true,
  lastUpdated: true,
  base: '/stm32-manual/',

  /* ---- SEO：sitemap + Open Graph / Twitter 卡片 / 主题色 ---- */
  sitemap: {
    hostname: 'https://zevino.github.io/stm32-manual/'
  },
  head: [
    ['meta', { name: 'theme-color', content: '#0071e3' }],
    ['meta', { name: 'author', content: 'Zevino' }],
    ['meta', { name: 'keywords', content: 'STM32, STM32F103, STM32F407, STM32H743, 寄存器, HAL, 嵌入式, 单片机, FreeRTOS, 教程' }],
    ['meta', { property: 'og:type', content: 'website' }],
    ['meta', { property: 'og:site_name', content: 'STM32 学习手册' }],
    ['meta', { property: 'og:title', content: 'STM32 学习手册 · 从寄存器到产品的细致教程' }],
    ['meta', { property: 'og:description', content: 'F103 主线 · F407 / H743 对比 · 每个外设都是寄存器 + HAL 双版本代码，附完整项目实战与可编译示例工程。' }],
    ['meta', { property: 'og:url', content: 'https://zevino.github.io/stm32-manual/' }],
    ['meta', { property: 'og:image', content: 'https://zevino.github.io/stm32-manual/og.png' }],
    ['meta', { property: 'og:image:width', content: '1200' }],
    ['meta', { property: 'og:image:height', content: '630' }],
    ['meta', { name: 'twitter:card', content: 'summary_large_image' }],
    ['meta', { name: 'twitter:title', content: 'STM32 学习手册 · 从寄存器到产品的细致教程' }],
    ['meta', { name: 'twitter:description', content: 'F103 主线 · F407 / H743 对比 · 寄存器 + HAL 双版本代码' }],
    ['meta', { name: 'twitter:image', content: 'https://zevino.github.io/stm32-manual/og.png' }],
    ['link', { rel: 'icon', type: 'image/svg+xml', href: '/stm32-manual/favicon.svg' }]
  ],

  themeConfig: {
    logo: false,
    nav: [
      { text: '首页', link: '/' },
      { text: '入门', link: '/guide/introduction' },
      { text: '外设', link: '/peripherals/gpio' },
      { text: '系列对比', link: '/compare/overview' },
      { text: '实战', link: '/practice/freertos' }
    ],

    sidebar: {
      '/guide/': [
        {
          text: '开始之前',
          collapsed: false,
          items: [
            { text: '本手册使用说明', link: '/guide/introduction' },
            { text: 'STM32 是什么：家族与选型', link: '/guide/family' },
            { text: '开发环境搭建（Keil / VSCode）', link: '/guide/toolchain' },
            { text: '第一个工程：点亮 LED', link: '/guide/hello-world' },
            { text: '下载、调试与烧录', link: '/guide/debugging' }
          ]
        },
        {
          text: '基础能力（强烈建议）',
          collapsed: false,
          items: [
            { text: '最小系统硬件设计', link: '/guide/hardware-minimum' },
            { text: '如何阅读 ST 官方文档', link: '/guide/reading-docs' },
            { text: '内部 Flash 与 Option Bytes', link: '/guide/flash-option-bytes' },
            { text: '代码组织与工程化', link: '/guide/code-organization' }
          ]
        }
      ],
      '/core/': [
        {
          text: '内核与系统',
          collapsed: false,
          items: [
            { text: 'Cortex-M 内核与总线架构', link: '/core/architecture' },
            { text: '内存映射与启动流程', link: '/core/memory-map' },
            { text: '寄存器编程与 CMSIS', link: '/core/cmsis' },
            { text: '时钟系统与 RCC', link: '/core/clocks' },
            { text: '中断、NVIC 与异常', link: '/core/interrupts' },
            { text: 'DMA 深入', link: '/core/dma' },
            { text: '电源管理与低功耗', link: '/core/power' },
            { text: 'Cache、MPU 与 TrustZone', link: '/core/cache-mpu' }
          ]
        }
      ],
      '/peripherals/': [
        {
          text: '基础外设',
          collapsed: false,
          items: [
            { text: 'GPIO 详解', link: '/peripherals/gpio' },
            { text: '外部中断 EXIT/AFIO', link: '/peripherals/exit' },
            { text: '定时器全解（基本/通用/高级）', link: '/peripherals/timer' },
            { text: '串口 UART/USART', link: '/peripherals/uart' }
          ]
        },
        {
          text: '模拟外设',
          collapsed: false,
          items: [
            { text: 'ADC 模数转换', link: '/peripherals/adc' },
            { text: 'DAC 数模转换', link: '/peripherals/dac' }
          ]
        },
        {
          text: '通信总线',
          collapsed: false,
          items: [
            { text: 'I2C 总线', link: '/peripherals/i2c' },
            { text: 'SPI 总线', link: '/peripherals/spi' },
            { text: 'CAN/CAN-FD 总线', link: '/peripherals/can' },
            { text: 'USB 外设', link: '/peripherals/usb' }
          ]
        },
        {
          text: '存储与系统外设',
          collapsed: false,
          items: [
            { text: 'RTC 与备份域', link: '/peripherals/rtc' },
            { text: '看门狗 IWDG/WWDG', link: '/peripherals/watchdog' },
            { text: 'FSMC/FMC 与外部存储器', link: '/peripherals/fsmc' }
          ]
        }
      ],
      '/compare/': [
        {
          text: '多系列对比',
          collapsed: false,
          items: [
            { text: 'F1 / F4 / F7 / H7 总览', link: '/compare/overview' },
            { text: '内核、时钟与总线差异', link: '/compare/core-bus' },
            { text: '外设与寄存器差异', link: '/compare/peripherals' },
            { text: '选型决策指南', link: '/compare/selection' },
            { text: '代码迁移：F103 → F407 → H743', link: '/compare/migration' }
          ]
        }
      ],
      '/practice/': [
        {
          text: '实战进阶',
          collapsed: false,
          items: [
            { text: 'FreeRTOS 移植与任务设计', link: '/practice/freertos' },
            { text: 'IAP / Bootloader 设计', link: '/practice/bootloader' },
            { text: '低功耗产品实战', link: '/practice/low-power' },
            { text: 'SD 卡与 FatFS 文件系统', link: '/practice/sdcard-fatfs' },
            { text: '电机控制实战（PWM+死区+编码器）', link: '/practice/motor-control' },
            { text: 'CMSIS-DSP 与信号处理', link: '/practice/dsp' },
            { text: '无线通信：nRF24 / ESP-01 / LoRa', link: '/practice/wireless' },
            { text: '以太网：W5500 / LAN8720 / H7 MAC', link: '/practice/ethernet' },
            { text: 'USB 应用：HID 键鼠与 U 盘', link: '/practice/usb-apps' },
            { text: '多外设联动：同步采集与缓存', link: '/practice/cross-peripheral' },
            { text: '调试技巧与常见坑', link: '/practice/debug-skills' },
            { text: '常见问题 FAQ', link: '/practice/faq' },
            { text: '完整项目实战：温湿度记录仪', link: '/practice/full-project' },
            { text: '示例工程（可编译）', link: '/practice/examples' }
          ]
        }
      ],
      '/appendix/': [
        {
          text: '附录',
          collapsed: false,
          items: [
            { text: '一页纸速查卡（可打印）', link: '/appendix/cheatsheet' },
            { text: '寄存器速查表', link: '/appendix/registers' },
            { text: '缩写与术语表', link: '/appendix/glossary' }
          ]
        }
      ]
    },

    outline: { level: [2, 3], label: '本页目录' },
    docFooter: { prev: '上一篇', next: '下一篇' },
    lastUpdatedText: '最后更新',
    returnText: '返回顶部',
    darkModeSwitchLabel: '主题',
    sidebarMenuLabel: '目录',
    langMenuLabel: '语言',

    search: {
      provider: 'local',
      options: {
        translations: {
          button: { buttonText: '搜索文档', buttonAriaLabel: '搜索文档' },
          modal: {
            noResultsText: '没有找到结果',
            resetButtonTitle: '清除查询条件',
            footer: {
              selectText: '选择',
              navigateText: '切换',
              closeText: '关闭'
            }
          }
        }
      }
    },

    footer: {
      message: '基于 CC BY-NC-SA 4.0 协议分享 · 示例代码适用于 STM32F1 / F4 / H7 系列',
      copyright: 'STM32 学习手册 © 2026'
    }
  },

  markdown: {
    lineNumbers: true
  },

  mermaid: {
    theme: 'default'
  },

  mermaidPlugin: {
    class: 'mermaid'
  }
}))
