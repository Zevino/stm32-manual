# STM32 学习手册

F103 主线 · F407 / H743 对比 · 每个外设都是**寄存器 + HAL 双版本**代码的细致教程。

基于 VitePress 构建，纯静态站点，可部署到 GitHub Pages 等任何静态托管。

## 本地运行

```bash
npm install
npm run dev      # 开发预览 http://localhost:5173
npm run build    # 生产构建输出到 docs/.vitepress/dist
```

## 部署到 GitHub Pages

1. 在 GitHub 新建仓库，记下仓库名；
2. 在 `docs/.vitepress/config.mts` 中把 `base` 改成你的仓库名（如 `/stm32-manual/`）；
3. 推送到 GitHub 的 `main` 分支，`.github/workflows/deploy.yml` 会自动构建发布。

详见 docs 目录下的 36 个章节内容。
