#!/bin/bash
# 北京时间 Native-C 构建脚本
# 在 Termux (aarch64) 上直接编译 Android APK，无需 Android Studio / Gradle

set -e

# ── 路径配置 ──────────────────────────────────────────────
ANDROID_HOME="$HOME/.android-sdk"
NDK="$ANDROID_HOME/ndk/26.2.11394342"
SYSROOT="$NDK/toolchains/llvm/prebuilt/linux-x86_64/sysroot"
ANDROID_JAR="$ANDROID_HOME/platforms/android-34/android.jar"
JAVA_HOME="/data/data/com.termux/files/usr/lib/jvm/java-17-openjdk"

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
OUT="$SCRIPT_DIR/out"
LIB_DIR="$OUT/lib/arm64-v8a"
APK_UNSIGNED="$OUT/bjclock-unsigned.apk"
APK_FINAL="$SCRIPT_DIR/bjclock-native.apk"
KEYSTORE="$SCRIPT_DIR/debug.keystore"

echo "=== 北京时间 Native-C 构建 ==="

# ── 1. 编译 native 库 ────────────────────────────────────
echo "[1/4] 编译 libbjclock.so ..."
mkdir -p "$LIB_DIR"

TERMUX_LIB="/data/data/com.termux/files/usr/lib"

clang \
    --target=aarch64-linux-android24 \
    --sysroot="$SYSROOT" \
    -Os -s -fPIC -shared \
    -ffunction-sections -fdata-sections \
    -Wl,--gc-sections \
    -L"$TERMUX_LIB" \
    -o "$LIB_DIR/libbjclock.so" \
    "$SCRIPT_DIR/main.c" \
    -landroid -llog -lm

SO_SIZE=$(stat -c%s "$LIB_DIR/libbjclock.so" 2>/dev/null || stat -f%z "$LIB_DIR/libbjclock.so")
echo "    libbjclock.so: ${SO_SIZE} bytes"

# ── 2. 打包 APK ──────────────────────────────────────────
echo "[2/4] 打包 APK ..."

# 编译资源
aapt2 compile --dir "$SCRIPT_DIR/res" -o "$OUT/compiled_res.zip"

# 用 aapt2 生成基础 APK（包含 manifest + resources.arsc）
aapt2 link \
    -o "$APK_UNSIGNED" \
    -I "$ANDROID_JAR" \
    --manifest "$SCRIPT_DIR/AndroidManifest.xml" \
    --min-sdk-version 24 \
    --target-sdk-version 34 \
    "$OUT/compiled_res.zip" \
    -v

# 把 .so 加入 APK（注意：store 不压缩，对齐 4096 页边界）
cd "$OUT"
zip -r "$APK_UNSIGNED" lib/ 2>/dev/null || python3 -c "
import zipfile, os
with zipfile.ZipFile('$APK_UNSIGNED', 'a', zipfile.ZIP_DEFLATED) as zf:
    for root, dirs, files in os.walk('lib'):
        for f in files:
            fp = os.path.join(root, f)
            zf.write(fp, fp)
print('lib/ added to APK')
"
cd "$SCRIPT_DIR"

# ── 3. 对齐 + 签名 ─────────────────────────────────────────
echo "[3/4] zipalign + apksigner 签名 ..."

# 生成 debug keystore（如果不存在）
if [ ! -f "$KEYSTORE" ]; then
    "$JAVA_HOME/bin/keytool" -genkey -v \
        -keystore "$KEYSTORE" \
        -alias androiddebugkey \
        -keyalg RSA -keysize 2048 -validity 10000 \
        -storepass android -keypass android \
        -dname "CN=Android Debug,O=Android,C=US" 2>/dev/null
fi

# 对齐：Android 要求 resources.arsc 等不压缩条目 4 字节对齐
APK_ALIGNED="$OUT/bjclock-aligned.apk"
python3 "$SCRIPT_DIR/zipalign.py" "$APK_UNSIGNED" "$APK_ALIGNED"

# 签名：必须用 apksigner（v1+v2+v3）。
# targetSdk ≥ 30 的应用只有 jarsigner v1 签名时，Android 11+ 拒绝安装。
APKSIGNER_JAR="$ANDROID_HOME/build-tools/35.0.0/lib/apksigner.jar"
"$JAVA_HOME/bin/java" -jar "$APKSIGNER_JAR" sign \
    --ks "$KEYSTORE" \
    --ks-pass pass:android --key-pass pass:android \
    --ks-key-alias androiddebugkey \
    --out "$APK_FINAL" \
    "$APK_ALIGNED"

# ── 4. 验证 ──────────────────────────────────────────────
echo "[4/4] 验证 ..."
"$JAVA_HOME/bin/java" -jar "$APKSIGNER_JAR" verify --verbose "$APK_FINAL"

APK_SIZE=$(stat -c%s "$APK_FINAL" 2>/dev/null || stat -f%z "$APK_FINAL")
APK_KB=$((APK_SIZE / 1024))

echo ""
echo "=== 构建完成 ==="
echo "  APK: $APK_FINAL"
echo "  大小: ${APK_SIZE} bytes (${APK_KB} KB)"
echo ""

# 列出 APK 内容
echo "  APK 内容:"
unzip -l "$APK_FINAL" | tail -n +4 | head -n -2 | while read line; do
    echo "    $line"
done

if [ "$APK_KB" -le 50 ]; then
    echo ""
    echo "  ✅ 目标达成: ${APK_KB} KB ≤ 50 KB"
else
    echo ""
    echo "  ⚠️  超出目标: ${APK_KB} KB > 50 KB"
fi
