# STM32 学习手册

F103 主线 · F407 / H743 对比 · 每个外设都是**寄存器 + HAL 双版本**代码的细致教程。

基于 VitePress 构建，纯静态站点，可部署到 GitHub Pages 等任何静态托管。

📖 在线阅读：https://zevino.github.io/stm32-manual/

## 内容结构

- **入门**（`docs/guide/`）：家族与选型、工具链、第一个工程、最小系统硬件、读手册、内部 Flash 与 Option Bytes、代码组织
- **内核与系统**（`docs/core/`）：内核与总线、内存映射与启动、CMSIS、时钟、中断、DMA、电源与低功耗、Cache/MPU
- **外设**（`docs/peripherals/`）：GPIO、EXTI、定时器、UART、I2C、SPI、CAN、USB、ADC、DAC、RTC、看门狗、FSMC
- **实战进阶**（`docs/practice/`）：FreeRTOS、Bootloader、低功耗产品、SD/FatFS、电机控制、CMSIS-DSP、多外设联动、无线（nRF24 / ESP-01 / LoRa）、以太网（W5500 / LAN8720 / LwIP）、USB 应用（HID / MSC）、调试技巧、FAQ、完整项目（温湿度记录仪）、示例工程说明
- **多系列对比**（`docs/compare/`）：F1 / F4 / F7 / H7 总览、内核与总线、外设与寄存器差异、选型、迁移指南（含"功能点 → 改哪几处代码"反向索引）
- **附录**（`docs/appendix/`）：一页纸速查卡、寄存器速查表、术语表

## 可编译示例工程

`examples/` 里有 **12 个自包含的寄存器版最小工程**（GPIO 点灯、串口回显、PWM、EXTI、ADC、软件 I2C 扫描、SPI Flash ID、OLED、看门狗、RTC、ADC+DMA、Flash 参数保存），不依赖 CMSIS/HAL/newlib，用 `arm-none-eabi-gcc` 或 `clang --target=arm-none-eabi` 一条 `make` 即可全部编译：

```bash
cd examples
make                                    # 编译全部 → build/<示例名>/
make 01-gpio-blink                      # 只编译一个
make CC="clang --target=arm-none-eabi" OBJCOPY=llvm-objcopy SIZE=llvm-size
make flash NAME=01-gpio-blink           # 用 st-flash 烧录
```

详见 [`examples/README.md`](examples/README.md) 或站内 [示例工程](https://zevino.github.io/stm32-manual/practice/examples) 页面。

## 本地运行

```bash
npm install
npm run dev      # 开发预览 http://localhost:5173
npm run build    # 生产构建输出到 docs/.vitepress/dist（含 sitemap.xml）
npm run preview  # 本地预览构建产物
```

> 站点使用 `vitepress-plugin-mermaid` + `mermaid` 把文档里的 ```` ```mermaid ```` 代码块渲染成真正的流程图/时序图，所以 `npm install` 会多装这两个包。

## 部署到 GitHub Pages

1. 推送到 GitHub 的 `main` 分支，`.github/workflows/deploy.yml` 会自动构建并发布到 `gh-pages`；
2. 站点 `base` 在 `docs/.vitepress/config.mts` 中（当前为 `/stm32-manual/`），换仓库名时改这一处，同时把 `sitemap.hostname` 与 `head` 里的 `og:url`/`og:image` 绝对地址改为你的域名；
3. `docs/public/` 下放的是静态资源：`og.png`（社交分享卡片图 1200×630）、`favicon.svg`、`robots.txt`（指向 sitemap）。
