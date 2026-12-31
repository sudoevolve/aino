<p align="center">
  <img src="assets/aino_icon.svg" alt="aino logo" width="112">
</p>
<h1 align="center">aino</h1>

<p align="center">
  <img src="assets/readme-banner.png" alt="aino — 纸白与夜色" width="100%">
</p>

<p align="center">
  <strong>跨平台 C++17 单头文件界面库</strong><br>
  <sub>立即模式 &nbsp;·&nbsp; CPU 光栅化 &nbsp;·&nbsp; 事件驱动 &nbsp;·&nbsp; 空闲 0% CPU</sub><br>
  <sub><code>v0.5.8</code> &nbsp; <code>C++17</code> &nbsp; <code>Apache-2.0</code> &nbsp; Windows · macOS · Linux · Android</sub>
</p>

<p align="center">
  纸白与夜色，同一套组件。<br>
  有输入时才醒来，没有输入时保持安静。
</p>

aino 是一个单头文件的 C++17 界面库：立即模式的 API，CPU 光栅化，原生窗口、输入与系统字体。桌面端只需要 `aino.hpp`，不依赖第三方 UI 框架；视觉以 macOS 设置应用为参考，自带浅色与深色两套主题。

## 日夜

<p align="center">
  <a href="screenshots/gallery-overview.png"><img src="screenshots/gallery-overview.png" alt="组件画廊 · 亮色" width="49%"></a>
  <a href="screenshots/gallery-dark.png"><img src="screenshots/gallery-dark.png" alt="组件画廊 · 暗色" width="49%"></a>
</p>

<p align="center"><sub>01 &nbsp;—&nbsp; 组件画廊 &nbsp;·&nbsp; 左日 · 右夜</sub></p>

<p align="center">
  <a href="screenshots/cards-light.png"><img src="screenshots/cards-light.png" alt="卡片与列表 · 亮色" width="49%"></a>
  <a href="screenshots/cards-dark.png"><img src="screenshots/cards-dark.png" alt="卡片与列表 · 暗色" width="49%"></a>
</p>

<p align="center"><sub>02 &nbsp;—&nbsp; 卡片与列表 &nbsp;·&nbsp; 左日 · 右夜</sub></p>

<p align="center">
  <a href="screenshots/settings-light.png"><img src="screenshots/settings-light.png" alt="设置页 · 亮色" width="49%"></a>
  <a href="screenshots/settings-dark.png"><img src="screenshots/settings-dark.png" alt="设置页 · 暗色" width="49%"></a>
</p>

<p align="center"><sub>03 &nbsp;—&nbsp; 设置页 &nbsp;·&nbsp; 左日 · 右夜</sub></p>

## 基础

- **单头文件** — 桌面端只有 `aino.hpp`；C++17，无第三方 UI 依赖。
- **安静** — 事件驱动；没有输入、动画或定时任务时阻塞等待，不重绘。
- **自绘** — 几何、图像、材质与文字全部由 CPU 光栅化；窗口与输入使用原生后端。
- **完整** — 布局、主题、输入控件、表格、图表、浮层、动画，48 个内置组件。
- **平台** — Windows · macOS · Linux（X11 / Wayland）· Android（实验性）。

## 开始

```cpp
#define AINO_IMPLEMENTATION
#include "aino.hpp"
```

把 `aino.hpp` 复制进项目，在一个源文件中定义 `AINO_IMPLEMENTATION` 后包含即可。Android 端再加同级的 `android/` 目录。

[快速开始](docs/wiki/01-quickstart.md) · [样式与主题](docs/wiki/02-style-and-theme.md) · [布局](docs/wiki/03-layout.md) · [组件索引](docs/wiki/12-component-index.md) · [动画](docs/wiki/11-motion.md) · [性能](docs/wiki/10-performance.md) · [平台](docs/wiki/14-platform-status.md) · [主题包](docs/wiki/17-theme-packages.md) · [全部文档](docs/wiki/README.md) · [在线 Wiki](https://sudoevolve.github.io/aino/)

## 许可

[Apache-2.0](LICENSE) · © 2026 sudoevolve
