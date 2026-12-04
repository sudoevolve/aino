# 开发与验证工具

核心库和普通示例不依赖 Python。优先使用仓库根目录的 CMake 构建；
工具脚本按用途运行，避免将所有历史排障程序视为同一种测试。

核心回归的统一入口为 `-DAINO_BUILD_TESTS=ON` 和 CTest，用法见 `docs/wiki/01-quickstart.md`。
日常仅编译受影响目标；自动断言、回归和性能采样在发布验收时运行。
`python tools/regress.py --full` 先配置、构建并运行完整 CTest 核心，再在 Windows 补充
IME、窗口配置与画廊实窗检查；`--build-dir` / `--config` 指定候选产物，
`--no-build` 使用该目录已有的测试和示例。Linux/macOS 完成 CTest 后退出，原生检查需要桌面环境。
多编译单元链接探针需由 CMake 同时编译实现与调用者，不能作为单文件用 `cl_one.py` 构建。

| 类别 | 入口 | 说明 |
| --- | --- | --- |
| 构建 | `build.py`、`cl_one.py`、`msvc_build.py`、`toolchain.py` | Windows 辅助入口；需自行安装编译器；`AINO_GXX` 可显式指定 g++ |
| Wayland 协议 | `generate_wayland_protocols.py` | 从系统 XML 更新头文件内 ABI 与许可；只在升级协议时运行，普通构建不需要 |
| 功能回归 | `regress.py --full`、CTest | CTest 是核心注册来源；Python 追加 Windows 专项检查，两个实窗脚本使用同一候选画廊 |
| 布局/截图 | `verify_gallery.py`、`verify_render.py` | Windows 桌面及实际像素验证；不能用测量结果替代截图 |
| 性能 | `perf_gallery.py`、`perf_bench.py` | 进程 CPU、内存和真实交互采样；测量口径见 `docs/wiki/10-performance.md` |
| 专项探针 | `probe/` | 自动断言、历史复现和字体/IME 诊断并存；GUI 探针需要相应桌面环境 |
| 合成等价性 | `probe/shadow_mask_probe.cpp`、`probe/icon_mask_probe.cpp` | 投影掩膜缓存（≤1 LSB）与图标整行合成（逐字节）的前后对照，已进 CTest |

Python 脚本建议使用 Python 3.10+。进程采样额外安装 `python -m pip install -r tools/requirements.txt`；
其它平台 API 由脚本按用途调用，不能据此假设脚本跨平台可运行。

新增或修改代码遵循根目录 `.editorconfig` 和 `.clang-format`；
格式化仅限实际修改的代码段，不执行全仓重排。UI 开发还须遵循根目录 `AGENTS.md`。
`build/` 下的探针输出、截图和日志均为本地产物；确认程序有无独立验证价值后再清理源码。

## 探针的三类归属

`probe/` 里的源码不都是同一种东西，改动前先确认属于哪一类：

1. **进 CTest 的自动断言**：由 `cmake/Tests.cmake` 的 `aino_add_test()` 注册（如 `state_lifetime`、
   `interaction`、`overlay`、`widget`、`raster_equiv`、`shadow_mask`、`icon_mask`、`resize_flash`）。
   发布验收必须保持全绿，日常改动只编译受影响夹具。
2. **性能台架**：`perf_comp.cpp`、`spin_probe.cpp`、`blur_bench.cpp`、`bench.cpp` 一类，
   手动运行、看数字，不做断言（时间阈值在 CI 上不可靠）。
3. **历史复现与手工诊断**：未注册的 `ime_*`、`font_*`、`twin_probe` 等
   共 20 余个，用来复现当时的具体现象（IME 闪烁、字体回退），
   **不参与构建、不进 CI**。它们的价值是"下次遇到同样的现象时有一份可跑的现场"，
   不是回归门禁；改动核心代码时不需要运行它们。

新增探针时请说明属于哪一类，并避免把第 3 类当成第 1 类来依赖。

官网/Wiki 使用 `python tools/build_site.py` 打包到 `build/site/`，只依赖 Python 标准库。
本地预览直接启动静态服务器，不使用回归工具；打包与 GitHub Pages 发布方法见 [网站说明](../site/README.md)。

品牌资源使用 `python tools/build_icons.py` 从 `assets/aino_icon.svg` 内嵌原图生成 PNG 与多尺寸 ICO。
仅这个资源生成步骤需要 Pillow（`python -m pip install Pillow`），普通构建使用已提交资源。
PNG 与 ICO 使用一致的可见轮廓和留白；ICO 包含 16、20、24、32、40、48、64、96、128、256 像素图层。
Windows CMake 示例嵌入该 ICO；替换资源后需重新构建可执行文件。
