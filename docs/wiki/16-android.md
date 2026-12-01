# 16 Android 接入

aino 在 Android 上走 **NativeActivity**：库自己创建窗口、直接把 CPU 像素写进
`ANativeWindow` 缓冲，不经过 OpenGL/EGL。这条路线的取舍与接入要求如下。

---

## 一、接入需要什么

| 项目 | 说明 |
| --- | --- |
| `aino.hpp` | 唯一的库文件。Android 后端在头文件内（`AINO_PLATFORM_ANDROID`），**不需要**编译 NDK 的 `native_app_glue.c` |
| Android NDK | 26 及以上；工具链按常规 NDK 项目配置 |
| FreeType | **唯一的构建期依赖**：Android 没有公开的字形光栅化 API，文字需要自己光栅化。`android/CMakeLists.txt` 在配置期下载官方 2.13.3 源码包并校验 SHA256；不入仓库 |
| 一个 Java 类 | **可选**。想要软键盘才需要，见 §四。不需要时应用照常运行（硬件键盘仍可打字） |

其余部分（`android_app` 事件桥、生命周期、触摸映射）都在 `aino.hpp` 内。

### 目录

```
android/
├── CMakeLists.txt              NDK 工程：编译示例 + 裁剪版 FreeType
├── build_apk.py                打包脚本（cmake + aapt2 + ecj/d8 + zipalign + apksigner）
├── app/
│   ├── AndroidManifest.xml     NativeActivity 声明
│   ├── ftmodule_android.h      FreeType 模块注册表（裁剪版）
│   ├── ftoptions_android.h     FreeType 选项（关掉外部压缩库）
│   └── java/.../AinoImeView.java   软键盘桥的**模板**，复制进你自己的包
examples/mobile_gallery.cpp     移动端示例：桌面 main() 预览 + android_main 双入口
```

---

## 二、最小应用

```cpp
#define AINO_IMPLEMENTATION
#include "aino.hpp"

static void body(aino::detail::AndroidApp* app) {
    aino::WindowConfig cfg;
    cfg.native_surface = app->window;      // 窗口由系统给
    cfg.ime_java_class = "com.example.myapp.AinoImeView";   // 可选：软键盘桥
    aino::Window win(cfg);
    if (!win.ok()) return;
    win.run([](aino::Ui& ui) {
        ui.label("Hello", {16, 16, 200, 24});
    });
}

AINO_ANDROID_MAIN(body)
```

manifest 里声明 NativeActivity，库的 `android.app.lib_name` 指向你的 .so：

```xml
<activity android:name="android.app.NativeActivity" android:exported="true"
          android:configChanges="orientation|screenSize|screenLayout|smallestScreenSize|keyboardHidden|keyboard|navigation|uiMode|density|fontScale">
    <meta-data android:name="android.app.lib_name" android:value="main"/>
    <intent-filter>
        <action android:name="android.intent.action.MAIN"/>
        <category android:name="android.intent.category.LAUNCHER"/>
    </intent-filter>
</activity>
```

`configChanges` 拦截转屏与配置变化：Activity 不重建，窗口只是 resize，
UI 状态（输入框内容、滚动位置）原地保留。系统字体与输入法的交互仍由框架处理。

---

## 三、窗口与渲染

- **分辨率**：默认按窗口的物理分辨率渲染（`WindowConfig::render_scale = 0`）。
  窗口尺寸变化时缓冲随之重分配，转屏、分屏、折叠屏展开都会跟随。
  想省电可以给 `render_scale` 一个小于 1 的值（如 0.667），
  由 SurfaceFlinger 放大到全屏 —— 像素数按平方下降，逻辑布局不变。
- **DPI**：`AConfiguration` 的密度换算（160dpi = 1.0），高 DPI 屏自动放大。
- **事件等待**：生命周期、触摸、后台 `wake()` 与 JNI 输入都接入同一 looper。
  无待绘制内容或定时动画时阻塞等待事件，不做固定 16ms 轮询；暂停或 surface 收回期间停止绘制。
- **资源交接**：系统销毁窗口、输入队列的回调等待应用线程停止使用资源后才返回。
  Activity 销毁会等待应用线程退出；重新创建 Activity 使用新的上下文。
- **文字**：系统的 `AFontMatcher` 按文字 run 选字体（中日韩回退由系统配置决定），
  再用 FreeType 光栅化。字形按 4MB 预算缓存。
- **系统图标**：Android 没有 SF Symbols / Segoe Fluent Icons，库用平台无关图元
  自绘常用符号的矢量掩膜。

---

## 四、软键盘（可选）

Android 11+ 只有**能提供 `InputConnection` 的 View** 才允许弹软键盘：
纯 C 调 `ANativeActivity_showSoftInput` 会被系统拒绝
（`ImeTracker: onFailed at PHASE_CLIENT_VIEW_SERVED`，实测确认）。
而 `InputConnection` 只能由 Java 实现 —— 这一处无法绕开，是 Android 侧的
硬性边界。

做法：把 `android/app/java/.../AinoImeView.java` 复制进你自己的包，
改掉 `package` 声明，然后配置类名：

```cpp
cfg.ime_java_class = "com.example.myapp.AinoImeView";
```

这个类会往窗口里挂一个 1×1 的可聚焦 View，由它 serve `InputConnection`：
提交文字（含拼音组字后的中文整串）经 JNI 回传，退格与回车退化成按键事件。
原生侧用 `RegisterNatives` 动态绑定三个回调方法，因此**类名与包名都不写死在库里**。

Java 模板提供 `attach/showIme/hideIme/detach(Activity)` 四个静态方法。
JNI 从 UTF-16 转换为标准 UTF-8 后提交给应用，补充平面的汉字和 emoji 不会被存成 surrogate 字节序列。
颜色 emoji 的绘制仍属于下方的已知限制。窗口结束时会释放编辑视图，旧 InputConnection 不再提交内容。

不配置 `ime_java_class` 时：应用照常运行，只是没有软键盘。

键盘弹出时，库按 `WindowInsets` 的 ime 高度收缩视口，并把被键盘遮住的
聚焦输入框呈现到键盘上沿（没被遮住就不动）。insets 由
`WindowInsetsAnimation.Callback` 逐帧回传，界面随键盘平滑移动。

---

## 五、触摸

| 手势 | 行为 |
| --- | --- |
| 单指按下/抬起 | 鼠标左键（`pressed` / `released` 边沿） |
| 横向拖动 | 保持按压并跟手 —— 滑块、拖动条 |
| 纵向拖动 | 合成滚轮 —— 列表滚动；位移不足一格时抬手仍算点击 |
| 第二根手指 | 转入滚动 |
| BACK | 键盘开着时先收键盘，否则交给系统退出 |

输入事件会**立即出帧**，不等帧率预算：否则快速点击时按下与抬起会落在同一帧，
控件认领不到按下，点击就丢了。

惯性滚动（fling）与双指缩放尚未实现，见 [平台与功能边界](14-platform-status.md)。

---

## 六、构建

```sh
python3 android/build_apk.py            # 只构建
python3 android/build_apk.py --install  # 构建并 adb install -r
python3 android/build_apk.py --launch   # 构建、安装并启动
```

脚本不依赖 Gradle：cmake（NDK 工具链）→ aapt2 链资源 → ecj 编译 Java →
d8 出 dex → zipalign → apksigner（调试签名用 `~/.android/debug.keystore`，
没有则自动生成）。

GitHub Actions 的 `Android / arm64 APK` 任务使用 NDK 26 构建 APK，并将产物上传为
`aino-android-arm64`；该任务验证编译和打包，不替代设备上的生命周期与输入验证。

离线环境可指定已解压的 FreeType 源码：

```sh
cmake -DAINO_FREETYPE_DIR=/path/to/freetype-2.13.3 ...
```

桌面预览同一个示例：`cmake --build build --target aino_mobile_gallery`，
开一个手机比例的窗口调样式，不必每次都装到设备上。

---

## 七、已知限制

| 项 | 状态 |
| --- | --- |
| 剪贴板 | 未接（需要 JNI + ClipboardManager） |
| 图像解码 | `Image::load` 在 Android 上不可用 |
| 颜色 emoji | 暂按豆腐块处理 |
| 惯性滚动 | 未实现（拖动即滚，无动量） |
| 组字串预览 | 只取 IME 的最终提交，拼音过程中不显示临时串 |
| 多点触控 | 单指 + 双指转滚动，无缩放 |

---

## 参见

- [Android 适配分析](../design/16-android-port.md) —— 方案取舍与实测记录
- [平台与功能边界](14-platform-status.md) —— 各后端支持范围
- [性能与资源](10-performance.md) —— 绘制与缓存预算
