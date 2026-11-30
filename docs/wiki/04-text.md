# 04 · 文本类组件

前五节为纯展示组件，都不响应交互、不返回 bool、不占焦点。
它们的共同点是都走 `draw_text`，所以 `wrap` / `line_gap` / `align` / `valign` / `italic`
全部生效。

```cpp
void label      (const std::string& text, const Rect& box, const Style& st = Style());
void heading    (const std::string& text, const Rect& box, const Style& st = Style());
void subheading (const std::string& text, const Rect& box, const Style& st = Style());
void muted_text (const std::string& text, const Rect& box, const Style& st = Style());
void code_text  (const std::string& text, const Rect& box, const Style& st = Style());
```

这五个组件的区别**只在默认字号/字重/前景色**（`code_text` 另外多一层底衬块），
其余行为完全一致。

---

## 1. `label` —— 正文

| 项 | 默认值 |
|---|---|
| 返回 | 无 |
| 字号 | `theme.font_size`（13） |
| 字重 | 400 |
| 前景 | `st.fg` → 否则 `muted ? label2 : label` |
| 对齐 | `Style` 里的 `align`/`valign`（默认 `Left` / `Middle`） |

**生效的 Style 属性**：
`fg` `muted` `font_size` `font_weight` `italic` `align` `valign` `wrap` `line_gap`

**不读的属性**：`bg` `border_*` `radius` `pad_*` `placeholder` `variant` `disabled`
（正文文字没有底和框，这些字段对它没有意义）

```cpp
ui.label("正文内容", {24, 24, 320, 22}, aino::Style().left());
ui.label("次要说明", {24, 50, 320, 20}, aino::Style().muted_text());
ui.label(段文, box, aino::Style().wrap_text().line_spacing(3.0f));
```

> `label` 的 `align` 默认是 `Left`，且**不置 `align_set`**。
> 这与 `button` 不同 —— `button` 会在 `align_set == false` 时强制居中，
> `label` 不会。所以想居中就显式 `.center()`。

---

## 2. `heading` —— 标题

| 项 | 默认值 |
|---|---|
| 字号 | **22** |
| 字重 | **700** |
| 前景 | 同 `label` |

用于页面主标题。字号是固定的 22，不跟 `theme.font_size` 缩放
（想跟随主题就显式 `.font(theme.font_size * 1.7f)`）。

```cpp
ui.heading("概览", col.next(34.0f), aino::Style().left());
```

> 22px / 700 的字形需要字体里有粗体字面。系统字体引擎会做合成加粗兜底，
> 但合成粗体的笔画比真粗体脏一点。在意的话把字号降一档或换 `semi_bold()`。

---

## 3. `subheading` —— 副标题

| 项 | 默认值 |
|---|---|
| 字号 | **15** |
| 字重 | **600** |
| 前景 | 同 `label` |

小节标题。常配 `label` 做「分组标题 + 组内条目」的结构。

```cpp
ui.subheading("文本", col.next(26.0f), aino::Style().left());
ui.label("正文……", col.next(22.0f), aino::Style().left());
```

---

## 4. `muted_text` —— 次要说明

| 项 | 默认值 |
|---|---|
| 字号 | `theme.font_size`（13） |
| 字重 | 400 |
| 前景 | `st.fg` → 否则**恒定** `label2` |

和 `label` 的唯一区别是前景色固定取 `label2`。
**它不吃 `muted` 标志**（本来就是次要色，再吃一次没有意义）。

```cpp
ui.muted_text("单头文件 · 零第三方依赖", col.next(18.0f), aino::Style().font(11.0f).left());
```

常用于：辅助说明、时间戳、单位、空状态提示、表单字段的补充解释。

---

## 5. `code_text` —— 行内代码 / 数值展示

唯一带底衬的文本组件。

| 项 | 默认值 |
|---|---|
| 字号 | `theme.font_size - 1`（12） |
| 字重 | 400（固定，不吃 `font_weight`） |
| 底衬 | `st.bg` → 否则 `theme.fill3` |
| 圆角 | `st.radius` → 否则 `theme.radius_sm`（4） |
| 内边距 | 水平 **6px**（硬编码），垂直 0 |
| 前景 | `st.fg` → 否则 `theme.label` |
| 垂直对齐 | 固定 `Middle` |
| 描边 | 只有 `border_width > 0` **且** `border_color` 非 none 时才画 |

**生效的 Style 属性**：
`bg` `fg` `border_color` `border_width` `radius` `font_size` `align`
（`align` 仅在显式设置时生效，默认 `Left`）

```cpp
ui.code_text(std::string("aino.hpp · ") + AINO_VERSION, col.next(30.0f), aino::Style().font(13.0f));
ui.code_text(std::to_string(count), col.next(30.0f));   // 数字用底衬块更醒目
```

> ⚠️ **它不做等宽渲染**。实现里没有切换到 `theme.font_family_mono`，
> 用的就是普通无衬线字体。所以它不是真正的「代码块」，而是「带灰底的小号文本」。
> 真要展示多行代码，用下一节的 `code_block`。

---

## 6. `code_block` —— 带行号与着色的只读代码块

`code_text` 是一行小标签，`code_block` 才是正经代码块：**等宽字体 + 行号列 + C++ 词法着色**。

```cpp
// 高度先算后排 —— 它不会自己长高
const float h = ui.code_block_height(src, aino::Style().font(13.0f));
ui.code_block(src, {x, y, 620.0f, h}, aino::Style().font(13.0f));
```

| 项 | 默认值 |
|---|---|
| 字号 | `st.font_size`，否则 **12.5** |
| 行高 | `max(字号 × 1.62, 15)` |
| 整体高度 | `10 + 行高 × 行数 + 10`（`code_block_height()` 算的就是这个） |
| 底色 | `st.bg`，否则浅色黑 alpha 8、深色黑 alpha 64 |
| 描边 | 无 |
| 圆角 | `st.radius`，否则 8 |
| 行号列宽 | **最大行号实测宽 + 10**（不是固定几像素，行数上万也不会撑破） |
| 左内边距 | 12px（在行号列之前） |
| 行号字号 | `字号 - 1`，色 `gutter` |
| 行号与代码之间 | 留白分隔，无竖线 |

它走的是**等宽通道**（`TextRenderer::measure_mono` / `draw_mono`），不经过 `draw_text`。
三个后端都实现了它：Windows 用 Consolas（`CreateFontW` 的 `FIXED_PITCH|FF_MODERN`），
macOS 用 `Menlo`，Linux 用 fontconfig 的 `monospace`。后端不实现也编得过 —— 基类会
退化成比例字体、列对不齐，总比整块文字消失好。

### 6.1 它不滚动，也不折行

这两条是唯一必须记住的：

- **不滚动**：`box.h` 装得下几行就画几行，多出来的直接裁掉（`cap = (box.h - 12) / 行高`）。
- **不折行**：一行画到 `box.right() - 4` 就断，不会接第二行。长行要先自己切，或者给足宽度。

想看整段就使用 `auto sc = ui.scroll(viewport, content_h)`。高度用 `code_block_height()` 算 ——
它和 `code_block()` 共用同一个行高公式，手填数字迟早对不上。

### 6.2 着色只做到「分块看得清」

`detail::code_lex` 做的是：拆行 → 每行切段 → 关键词 / 类型 / 字符串 / 注释 / 数字五类。
**不做完整语法解析** —— 代码块是给人看的，认错一个标识符的类别没有后果；但字符串、注释、
数字这三类必须正确。

切段不只为了颜色：**同色相邻字符会合并**，一行几十次 GDI 调用能压到三五次。色板按背景亮度
自动选两套，跟着 `theme` 走，不需要每次自己配七个颜色。

### 6.3 测量模式下它不会真画

`code_block` 自己调 `TextRenderer` 画字、绕过了 `draw_text`，所以它在入口单独拦了一道：

```cpp
if (impl->measure_on) { impl->measure_add(box); return; }
```

少这一道，`begin_measure()` 期间整段代码会真画到屏幕上 —— 就是 0.3.4 修过的那类
「测量留残影」。自己写的组件如果用 `draw_text` 之外的路径落像素，也要补同样的闸。

---

## 7. 排版相关的两个工具

文本高度**不是自动的**，必须量：

```cpp
// 这段文字在 380 宽下需要多高（与 draw_text 用的是同一套折行代码）
float h = ui.text_height(long_text, 380.0f, aino::Style().wrap_text());

// 单词宽度（用于 next_text 或自己算对齐）
float w = ui.text_width("确定", 14.0f, 500);   // 字号 + 字重
```

折行规则：

| 场景 | 行为 |
|---|---|
| `\n` | 永远生效（不受 `wrap` 影响） |
| CJK 字符 | 逐字断行（可以在任意字之间断） |
| 西文单词 | 优先退到最近的空格；**没有空格才硬断** |
| 溢出 | 超出 `box` 的部分被裁掉（不会画出去） |

`draw_text` 会把文字裁到 `clip ∩ box`，所以长英文串不会横穿整个窗口 ——
这是踩过的坑（早期只裁几何，对话框正文会爬出面板）。

---

### 7.1 大块文本：折行结果有缓存

折行是 O(字符数) 的逐字量宽。一段 20 万字的中文，**每帧重排一次就是 1.7ms**，
而屏幕上其实只有几十行可见。所以 aino 在两层做了缓存：

| 层 | 键 | 命中成本 | 作用 |
|---|---|---|---|
| 单字宽度 | (字号, 字重, 码点) | 一次哈希 | 首次折行时每个字只问 GDI 一次 |
| 整段折行 | (文本地址, 长度, 宽度, 字号, 字重, wrap) | 一次哈希 + 一次 `memcmp` | 静态文本每帧只查一次 |

实测 20 万字（700px 宽）：**不缓存 1.66 ms → 命中 6.5 µs（约 250 倍）**。

几个必须知道的细节：

- **键里放的是文本地址，不是内容哈希**。内容哈希要遍历整串（20 万字约 200µs/帧），
  每帧都付不起。地址在调用方的 `std::string` 不扩容时是稳定的；命中后用
  `memcmp` 兜底校验，所以地址被复用（临时字符串落在同一个栈地址）也不会返回错的行。
- **缓存有上限**，默认 6 MB，超了按「最久未用」淘汰。环境变量
  `AINO_WRAP_BUDGET=<KiB>` 可调。20 万字的中文大约 1.6 MB 行文本，够放 3~4 段。
- **只画可见的行**。`draw_text` 会按裁剪区把行区间算出来，跳过整行都在裁剪区外的
  行——滚动区的长文档不会每帧把上万行都交给 GDI。
- 改字号 / 改可用宽度 / 改 `wrap` 都会命中不同条目，不会串。**改字体家族**不会
  自动清缓存（主题色变化是安全的，因为键里含字号）。

```cpp
// 想量一段长文的高度，直接用同一个缓存：
float h = ui.text_height(long_doc, 700.0f, aino::Style().wrap_text());
```

---

## 8. 该用哪个

| 场景 | 选择 |
|---|---|
| 页面主标题 | `heading` |
| 区块标题 | `subheading` |
| 正文、说明 | `label` |
| 辅助说明、时间、单位 | `muted_text` |
| 数值、路径、版本号、行内代码 | `code_text` |
| 多行代码、源码展示 | `code_block`（行号 + 着色，高度用 `code_block_height`） |

需要**符号 + 标题 + 说明**的提示（macOS 的 inline warning）→ 用 `alert`
（默认不铺底，只有符号和文字；要面得自己给 `bg`）；
需要**可点击**的文本 → 用 `Style().ghost()` 或 `Style().link()` 的 `button`。
---

## 9. 平台字体与编码

字号使用逻辑单位，后端按 DPI 缩放到像素尺寸。

| 平台 | 后端 | 默认字体与兜底 |
|---|---|---|
| Windows | DirectWrite 软件位图，GDI 兼容回退 | 优先 Segoe UI Variable Text / Segoe UI，CJK 缺字优先匹配语言对应的无衬线 UI 字体，再沿系统回退链查找 |
| macOS | CoreText | 系统 UI 字体；等宽通道默认 Menlo |
| Linux | FreeType + fontconfig，运行时加载 | 按 sans / monospace 匹配，缺字时沿 fontconfig 字体链查找；缺少动态库时回退 XFontSet |

`Theme::font_family` 和 `font_family_mono` 可指定字体族。字重由后端匹配字体字面，
不同平台的字体、抗锯齿与字形覆盖可能不同。Linux 中文需要已安装的 CJK 字体，
不能假设所有系统都提供 Noto Sans CJK。

Windows 的测量、光标位置与绘制共用 DirectWrite 排版，保留 DPI 缩放后的小数字号。
文字在 CPU 位图上使用系统 gamma、对比度与 ClearType 参数栅格化，再合成到窗口后备缓冲，
不创建 Direct2D/GPU 设备。半透明文字以实际背景上的渲染结果参与透明合成，
旋转和裁剪沿用现有 API。排版缓存有条目数与文本字节预算，空闲时仍由事件循环阻塞等待。
`WindowConfig::font_path` 在 DirectWrite 中创建窗口持有的私有字体集合；
系统 DirectWrite 不可用或私有字体加载失败时使用 GDI。DirectWrite 通过系统 DLL 动态加载，
普通示例不需要增加链接库或第三方依赖。

### 编码与平台限制

源码与 API 字符串统一使用 UTF-8；MSVC 使用 `/utf-8`。头文件的执行字符集 pragma
不能替代其它编译单元的编译设置，也不能修复已经编码错误的输入。

Windows 使用 UTF-8 转换宽字符，非法序列使用替换字符。应用必须显式转换外部编码，
不接受 ANSI 或混合编码字节作为文本 API 输入。

Linux 文字在客户端后备缓冲内光栅化，再随窗口图像上屏。字体加载与兜底信息可用
`AINO_X11_TRACE=1` 查看。窗口标题通过 EWMH 的 `_NET_WM_NAME/UTF8_STRING` 发送，
与库内文本的字形渲染是不同路径。

`tools/ci_pixels.cpp` 包含编码与文字覆盖断言，X11 另检查标题属性。
当前 mac 风格仍需 Linux/macOS 真机核对，已知限制见 [平台支持](14-platform-status.md)。
