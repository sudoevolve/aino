# 17 · 主题包（`*-theme.hpp`）

`Theme` 决定所有组件的配色与度量。除了内置的 macOS 浅色 / 深色主题，应用或第三方可以用一个
主题头替换 `Window` 构造时的默认主题；约定文件名统一为 `<name>-theme.hpp`。

接口与字段默认值见 [02 样式与主题](02-style-and-theme.md)；本篇只讲怎么写一个主题包。

---

## 1. 约定

| 项目 | 约定 |
| --- | --- |
| 文件名 | `<name>-theme.hpp`，与 `aino.hpp` 同目录 |
| 命名空间 | `aino::<name>`，避免与 aino 自身符号冲突 |
| 入口 | `theme(bool dark)` 返回完整 `aino::Theme`；`provider(bool dark)` 同签名给注册用 |
| 注册 | 主题头在包含时调用 `aino::set_default_theme_provider(&provider)` |
| 关闭自动注册 | 包含前定义 `<NAME>_THEME_NO_AUTO_INSTALL` |
| 多主题共存 | 同时包含多个主题头时，后包含的生效 |

主题头只填 `Theme` 和（可选的）自己的扩展组件，不要定义 `AINO_IMPLEMENTATION`。

## 2. 机制

```cpp
// Window 构造时的初始主题
impl->theme = default_theme_provider() ? default_theme_provider()(false) : Theme::light();
```

- `using DefaultThemeProvider = Theme (*)(bool dark);`
- `set_default_theme_provider(provider)` 注册；传 `nullptr` 恢复内置主题；`default_theme_provider()` 读取当前值。
- `Window` 构造时以 `dark = false` 调用一次提供者作为初始主题，`WindowConfig` 没有明暗字段。
- 运行时切换明暗仍由 `window.set_theme(...)` 完成，不会再次调用提供者。
- 每个窗口构造时各取一次当时的提供者，窗口之间互不影响。

## 3. 最小主题包

```cpp
// solar-theme.hpp —— 与 aino.hpp 同目录
#pragma once

#include "aino.hpp"

namespace solar {

inline aino::Theme theme(bool dark) {
    using aino::Color;
    // 从内置主题派生，未覆盖的字段沿用 aino 默认值，上游新增字段也会自动带上
    aino::Theme t = dark ? aino::Theme::dark() : aino::Theme::light();

    // window_bg 的亮度决定 Theme::is_dark()，暗色主题必须真的暗
    t.window_bg  = dark ? Color::hex(0x10141A) : Color::hex(0xF6F7F9);
    t.control_bg = dark ? Color::hex(0x1A2029) : Color::hex(0xFFFFFF);
    t.card_bg    = t.control_bg;
    t.label      = dark ? Color::hex(0xF2F5F9) : Color::hex(0x161B22);
    t.label2     = dark ? Color::hex(0xB4BECC) : Color::hex(0x4B5563);
    t.separator  = dark ? Color::hex(0x2A3340) : Color::hex(0xDDE2EA);

    // set_tint 同步 tint_foreground / focus_ring / table_sel
    t.set_tint(Color::hex(0xFF8A00));
    t.tint_foreground = Color::hex(0x141414);   // 浅橙底用深色字

    t.radius    = 10.0f;
    t.radius_sm = 6.0f;
    t.radius_lg = 14.0f;
    t.radius_xl = 16.0f;
    return t;
}

inline aino::Theme provider(bool dark) { return theme(dark); }
inline void apply(aino::Window& window, bool dark = false) { window.set_theme(theme(dark)); }

}  // namespace solar

#ifndef SOLAR_THEME_NO_AUTO_INSTALL
namespace solar {
namespace detail {
inline const bool auto_installed = [] {
    aino::set_default_theme_provider(&provider);
    return true;
}();
}  // namespace detail
}  // namespace solar
#endif
```

应用侧只包含主题头，既有代码不用改：

```cpp
#define AINO_IMPLEMENTATION
#include "solar-theme.hpp"      // 自动 include aino.hpp 并注册默认主题

int main() {
    aino::WindowConfig cfg;
    cfg.width = 960; cfg.height = 640;
    aino::Window window(cfg);   // 初始即为 solar 亮色
    window.run([](aino::Ui& ui) {
        ui.clear(ui.theme().window_bg);
    });
}
```

切换明暗：`solar::apply(window, true)`；`solar::apply(window, false)`。

## 4. 要填哪些字段

完整字段与默认值见 [02 样式与主题](02-style-and-theme.md) 第 3 节。写主题时按组过一遍，避免漏项：

| 分组 | 字段 | 说明 |
| --- | --- | --- |
| 强调与文字 | `tint` `tint_foreground` `focus_ring` `label` `label2`–`label5` | 强调色建议用 `set_tint()` 设置，再按需覆盖前景 |
| 表面与浮层 | `window_bg` `control_bg` `card_bg` `sidebar_bg` `title_bg` `popover_bg` `tooltip_bg` `tooltip_stroke` `input_border` `separator` `overlay` `shadow_color` `scrollbar` | 暗色主题的 `window_bg` 亮度必须 `< 0.5` |
| 交互填充 | `fill` `fill2`–`fill5` `fill_hover` `fill_press` `track` | 按钮、输入、凹槽、悬停/按下覆盖层 |
| 选中与表格 | `table_sel` `table_sel_inactive` `row_alt` | 选中行与隔行底色 |
| 语义色板 | `blue` `red` `orange` `yellow` `green` `mint` `teal` `cyan` `indigo` `purple` `pink` `brown` `gray` `on_red` | 给应用和自绘组件取色 |
| 度量 | `radius` `radius_sm` `radius_lg` `radius_xl` `radius_full` `corner_smoothing` | 改圆角时五档 `size_radius[5]` 也一起改 |
| 文字度量 | `font_size` `line_height` `pad_x` `pad_y` `size_h[5]` `size_font[5]` `size_line[5]` `size_padx[5]` `size_pady[5]` | 下标 0=mini … 4=xl |
| 字体 | `font_family` `font_family_mono` | 会被 `WindowConfig::font_family` / `font_path` 覆盖 |

## 5. 写主题的注意事项

- **从 `Theme::light()/dark()` 派生。** 直接 `Theme t;` 会丢掉字体、尺寸表与后续新增字段的默认值。
- **浅色强调色要检查前景。** `badge` 与默认变体按钮在强调色亮度 > 0.5 时会自动压深文字；
  自己画的组件、自定义 `Style` 需要自己选好前景色。
- **主题只管颜色度量。** 原生 `toggle` / `slider` 的胶囊造型写死，无法靠 `Theme` 改形状；
  需要不同造型时在主题头里自绘组件（用 `ui.theme()` 取色以兼容明暗）。
- **自绘代码每帧取色。** 组件每帧读 `ui.theme()`；不要在初始化时缓存颜色，否则切换明暗后不会更新。
- **切换只在变化时调用 `set_theme()`。** `same_as()` 会跳过相同值，但每帧传入不同的 `Theme` 会持续排帧。
- **动效按需请求帧。** 用 `tween` / `fade` / `request_animation_frame()`，静止时不请求动画帧，空闲 CPU 才能归零。

## 6. 验证

- 不调用 `apply` / `set_theme` 时，`Window` 初始为亮色主题；`apply(win, true/false)` 能正确切换，`is_dark()` 一致。
- 原生组件逐个检查：按钮各变体、输入、`toggle` / `slider`、`tabs`、`segmented`、`badge`、`alert`、
  `progress`、`table`、`menu`、`dialog`、`toast`、`tooltip`、`popover`、滚动条。
- 文字在各层表面上可读；浅色强调色上的前景可读。
- 定义 `<NAME>_THEME_NO_AUTO_INSTALL` 后仍可编译，`set_default_theme_provider(nullptr)` 能恢复内置主题。
- 空闲时 CPU 为 0%。

完整的主题包示例（扩展色板 `Palette`、母题图元、专属组件与动效）：<https://github.com/sudoevolve/endfield-theme>。
