# 北京时间 — Native C 极简版（12 KB APK）

用纯 C 语言 + Android NDK Native Activity 重写的北京时间时钟，**APK 体积仅 12 KB**，
LED 数码管外观（尖角段、鬼影底纹、冒号闪烁）。

对比：Capacitor 版本 4 MB → Native C 版本 12 KB，**缩小了 330 倍**。

## 最终成果

| 指标 | Capacitor 版 | Native C 版 |
|------|-------------|-------------|
| APK 大小 | 4,000 KB | **12 KB** |
| 代码语言 | HTML/CSS/JS + Java | 纯 C（main.c + clock_draw.h） |
| 运行时 | WebView（浏览器内核） | 直接操作像素缓冲 |
| 框架依赖 | Capacitor + AndroidX | **零依赖** |
| DEX 字节码 | 8.5 MB（classes.dex） | **无**（无 Java 代码） |
| 外观 | 网页字体 | LED 数码管（纯像素绘制） |

## 为什么能这么小？

### APK 里只有 4 样东西

```
bjclock-native.apk (12 KB)
├── lib/arm64-v8a/libbjclock.so    8,440 B  ← 全部代码编译后的原生库
├── AndroidManifest.xml            2,348 B  ← 二进制格式清单
├── res/drawable/ic_launcher.png     276 B  ← 48×48 时钟图标
├── resources.arsc                   588 B  ← 资源索引表
└── APK Signing Block             ~4.5 KB  ← v2 + v3 签名
```

**没有 classes.dex** — 因为 APK 里完全没有 Java/Kotlin 代码。`android.app.NativeActivity` 是 Android 系统框架自带的类，不需要打包进 APK。系统在启动 APP 时会自动加载它，再通过 manifest 中的 `android.app.lib_name` 元数据找到并加载我们的 `libbjclock.so`。

### 对比 Capacitor 版的 4 MB 构成

```
Capacitor APK (4 MB)
├── classes.dex + classes2.dex    ~3.2 MB  ← AndroidX + Capacitor + Kotlin stdlib
├── lib/                          ~0.3 MB  ← Capacitor 原生桥接库
├── res/                          ~0.3 MB  ← 启动图、图标、AndroidX 资源
├── assets/                       ~0.1 MB  ← 你的 HTML/CSS/JS + Capacitor JS 桥
└── resources.arsc + META-INF     ~0.1 MB
```

4 MB 中 **99.9% 是框架自重**，你的代码只有 2 KB 的 `index.html`。

## 核心设计思路

### 1. Native Activity — 零 Java 代码

Android 提供了一种特殊的 Activity 类型 `android.app.NativeActivity`，它的生命周期回调直接由原生代码处理，**完全不需要写 Java/Kotlin**。

入口点是 `ANativeActivity_onCreate` 函数，在 `.so` 库中导出：

```c
void ANativeActivity_onCreate(ANativeActivity *activity,
                              void *savedState, size_t savedStateSize)
{
    // 注册生命周期回调
    activity->callbacks->onNativeWindowCreated   = onNativeWindowCreated;
    activity->callbacks->onNativeWindowDestroyed = onNativeWindowDestroyed;
    activity->callbacks->onResume                = onResume;
    activity->callbacks->onPause                 = onPause;
    activity->callbacks->onDestroy               = onDestroy;
    // ...
}
```

系统在启动 APP 时通过 `dlopen()` 加载 `libbjclock.so`，然后调用 `dlsym("ANativeActivity_onCreate")` 找到入口。

> **参考**: [Android NDK — NativeActivity 官方文档](https://developer.android.com/reference/android/app/NativeActivity)

### 2. 直接像素操作 — 不用 OpenGL

通常 Native Activity 配合 OpenGL ES 渲染。但对于一个纯 2D 时钟，OpenGL 是大材小用。我们使用更底层的方式：

```
ANativeWindow_lock()      →  获得像素缓冲区指针
操作像素（画数字）         →  直接写像素值到内存
ANativeWindow_unlockAndPost() →  提交到屏幕
```

这相当于在一块画布上逐像素绘制，跳过了整个 GPU 管线。

> **参考**: [Android NDK — native_window.h](https://developer.android.com/ndk/reference/group/native-activity)

### 3. LED 数码管渲染 — 不用字体

渲染文字通常需要字体引擎（FreeType 等），会引入数百 KB 的依赖。我们改用经典的**七段数码管**方式画数字，并还原真实 LED 钟的外观细节（见 `clock_draw.h`）：

- **六边形尖角段** — 段两端 45° 收尖，逐行变宽绘制，不是傻矩形
- **鬼影底纹** — 未点亮的段以 ~8% 亮度显示暗红轮廓，每个数字带经典 "8" 字底纹
- **微斜体** — 整体前倾约 5.7°（`SLANT_DIV 10`），还原 LED 模块的斜切感
- **圆点冒号** — 逐行算圆截面，偶数秒全亮、奇数秒转暗，每秒呼吸闪烁
- **LED 红橙配色** — 点亮段 `#FF2A0A`，黑底，高对比度

段图案查找表（bit0=a 上, bit1=b 右上, …, bit6=g 中）：

```c
static const uint8_t SEG7[10] = {
    0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F
};
```

所有绘制经统一的 `span()` 函数施加斜切并裁剪，越界安全。

### 4. 北京时间计算

设备时区可能不是 UTC+8，所以不能直接用 `localtime()`。正确做法：

```c
time_t now = time(NULL) + 8 * 3600;  // UTC 时间戳 + 8 小时
struct tm *t = gmtime(&now);          // 按 UTC 解析
// 现在 t 里的时分秒就是北京时间
```

### 5. 编译优化

```bash
-Os                    # 优化体积（而非速度）
-s                     # 去除符号表（strip）
-ffunction-sections    # 每个函数单独一个 section
-fdata-sections        # 每个数据单独一个 section
-Wl,--gc-sections      # 链接时回收未使用的 section
```

这些选项让编译器和链接器把未用到的代码全部剔除。

## 三个踩坑记录（重要）

这个项目在真机上调试时踩了三个教科书级的坑，都值得记录：

### 坑 1：jarsigner 签名的 APK 在 Android 11+ 装不上

最初用 `jarsigner` 签名（只有 v1/JAR 签名），安装直接失败。
**从 Android 11 开始，targetSdk ≥ 30 的应用只有 v1 签名会被拒绝安装**
（`INSTALL_PARSE_FAILED_NO_CERTIFICATES`）。必须改用 `apksigner`，
它会同时加上 v2 + v3 签名（APK Signing Block，放在 ZIP 中央目录之前）。

```bash
java -jar $ANDROID_HOME/build-tools/35.0.0/lib/apksigner.jar sign \
    --ks debug.keystore --ks-pass pass:android --out app.apk app-aligned.apk
```

`apksigner` 是 Java 程序，Termux 的 OpenJDK 17 可以直接跑 SDK build-tools 里的 jar。

### 坑 2：jarsigner 会破坏 ZIP 对齐

Android 要求 `resources.arsc` 等**不压缩条目 4 字节对齐**（系统直接 mmap）。
`aapt2 link` 的输出本来是对齐的，但 `jarsigner` 签名时会**重写整个 ZIP**，
对齐全部丢失。解决办法：签名前用 `zipalign` 重新对齐。SDK 的 zipalign 是
x86_64 二进制跑不了，本项目自带 40 行 Python 实现 `zipalign.py`
（STORED 条目在 extra 字段补填充）。`apksigner` 原地签名，不破坏对齐。

正确顺序：**aapt2 → zipalign → apksigner**。

### 坑 3：窗口像素格式不是你想当然的 RGBA_8888

应用装上了但一打开就闪退。原因：`ANativeWindow` 的默认像素格式**由系统决定**，
不一定是 RGBA_8888（比如 RGB_565 每像素只有 2 字节）。代码按 4 字节/像素
`memset` 清屏时直接写越界 → 段错误。修复：窗口创建时强制格式：

```c
if (ANativeWindow_getFormat(win) != WINDOW_FORMAT_RGBA_8888)
    ANativeWindow_setBuffersGeometry(win, 0, 0, WINDOW_FORMAT_RGBA_8888);
```

相关的还有字节序陷阱：`RGBA_8888` 内存字节序是 R,G,B,A，小端机器上
uint32 值要写成 `A<<24|B<<16|G<<8|R`（即 ABGR 布局），否则红蓝互换。
白色 `(0xFFFFFFFF)` 时这个 bug 完全隐形，一上彩色就露馅。

## 在 Termux 上构建

### 前置条件

```bash
# Termux 包
pkg install clang aapt2 openjdk-17 python

# Android SDK（假设已安装到 ~/.android-sdk）
# 需要: platforms;android-34, ndk;26.2.11394342, build-tools;35.0.0
```

### 一键构建

```bash
cd native-c
bash build.sh
```

构建脚本做的事：

1. **编译** — 用 Termux 自带 clang 交叉编译 `main.c`（含 `clock_draw.h`）→ `libbjclock.so`
2. **打包** — 用 `aapt2` 编译资源 + 链接 APK + 把 `.so` 塞进去
3. **对齐** — `zipalign.py` 把 STORED 条目对齐到 4 字节
4. **签名** — `apksigner` 加 v1/v2/v3 签名（自动创建 debug keystore）
5. **验证** — `apksigner verify` 确认签名方案 + 输出 APK 大小和内容清单

### 技术细节：为什么不用 CMake/Gradle？

- NDK 自带的 CMake 是 x86_64 二进制，在 Termux（aarch64）上**无法运行**
- Gradle 构建系统太重了，对于一个 `.c` 文件完全没必要
- Termux 的 clang 本身就能交叉编译 Android 二进制（target: `aarch64-linux-android24`）
- `aapt2` 有 Termux 原生包，可以直接打包 APK
- 整条链路：**clang → aapt2 → zipalign.py → apksigner**，全部在手机上原生运行

### 离线渲染预览（改外观用）

`clock_draw.h` 与 Android 无关，可以直接在 Termux 编译预览：

```bash
clang -O2 -I . preview.c -o preview -lm   # 分配假缓冲 → 调 draw_clock → dump RGBA
# 再转 PNG 查看（见项目讨论，20 行 Python 标准库脚本即可）
```

改数码管外观不需要装机调试，离线迭代到满意再构建。

## 文件结构

```
native-c/
├── main.c                    ← 应用骨架：生命周期 + 渲染线程（~150 行）
├── clock_draw.h              ← LED 数码管绘制（全部美术逻辑，~170 行）
├── AndroidManifest.xml       ← 应用清单
├── build.sh                  ← 一键构建脚本
├── zipalign.py               ← ZIP 对齐工具（40 行 Python）
├── res/drawable/
│   └── ic_launcher.png       ← 48×48 时钟图标（276 字节）
├── bjclock-native.apk        ← 构建产物（12 KB）
└── README.md                 ← 本文档
```

## 关键参考资料

| 资料 | 说明 |
|------|------|
| [Android NDK NativeActivity](https://developer.android.com/reference/android/app/NativeActivity) | Native Activity 的官方 API 文档 |
| [APK Signature Scheme v2](https://source.android.com/docs/security/features/apksigning/v2) | 为什么 Android 11+ 要求 v2+ 签名 |
| [apksigner 文档](https://developer.android.com/tools/apksigner) | 正确的 APK 签名工具 |
| [native_app_glue 源码](https://cs.android.com/android/platform/superproject/+/master:ndk/sources/android/native_app_glue/) | Google 官方的 Native Activity 胶水层（本项目没用它，直接写的回调，更小） |
| [ANativeWindow API](https://developer.android.com/ndk/reference/group/native-activity) | 原生窗口像素缓冲操作 |
| [Termux 交叉编译](https://wiki.termux.com/wiki/Compiling_Android_apps_on_device) | 在 Android 设备上编译 Android APP |

## 安装与运行

```bash
# 通过 ADB 安装到本机
adb install bjclock-native.apk

# 或直接在文件管理器中点击安装
```

## 已知限制

- **仅 arm64-v8a** — 只编译了 64 位 ARM 版本（覆盖 99% 现代手机）
- **横屏固定** — `screenOrientation="sensorLandscape"`，时钟更适合横屏
- **无沉浸式手势** — 使用 `Theme.Black.NoTitleBar.Fullscreen` 隐藏状态栏，但没有 Capacitor 版的手势下滑呼出系统栏
- **Debug 签名** — 不能上架 Play Store，仅供个人使用
