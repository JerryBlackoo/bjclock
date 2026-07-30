/*
 * 北京时间 — Native Activity 极简时钟
 *
 * 纯 C 实现，零 Java/Kotlin 代码，APK ~16KB。
 * 渲染：ANativeWindow_lock → 直接操作像素缓冲 → unlockAndPost
 * 外观：LED 数码管（见 clock_draw.h）
 */

#include <android/native_activity.h>
#include <android/native_window.h>
#include <android/log.h>
#include <time.h>
#include <stdint.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>

#include "clock_draw.h"

#define LOG_TAG "BJClock"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

/* ── 全局状态 ────────────────────────────────────────────── */
static struct {
    ANativeWindow *window;
    pthread_t      thread;
    volatile int   running;
    volatile int   paused;
} g;

/* ── 时钟渲染 ────────────────────────────────────────────── */

static void render(void)
{
    if (!g.window || g.paused) return;

    ANativeWindow_Buffer buffer;
    if (ANativeWindow_lock(g.window, &buffer, NULL) < 0) return;

    /* 窗口格式已在 onNativeWindowCreated 强制为 RGBA_8888，双保险 */
    if (buffer.format != WINDOW_FORMAT_RGBA_8888 || !buffer.bits) {
        LOGE("unexpected buffer format=%d bits=%p", buffer.format, buffer.bits);
        ANativeWindow_unlockAndPost(g.window);
        return;
    }

    /* 北京时间 = UTC + 8h（不受设备时区影响） */
    time_t now = time(NULL) + 8 * 3600;
    struct tm *t = gmtime(&now);

    draw_clock((uint32_t *)buffer.bits, buffer.width, buffer.height,
               buffer.stride, t->tm_hour, t->tm_min, t->tm_sec);

    ANativeWindow_unlockAndPost(g.window);
}

/* ── 渲染线程 ────────────────────────────────────────────── */

static void *render_loop(void *arg)
{
    (void)arg;
    while (g.running) {
        render();
        usleep(200000);          /* 200ms 刷新一次，秒针平滑 */
    }
    return NULL;
}

/* ── NativeActivity 生命周期回调 ─────────────────────────── */

static void onNativeWindowCreated(ANativeActivity *a, ANativeWindow *win)
{
    (void)a;
    /* 关键：窗口默认格式由系统决定，不一定是 RGBA_8888。
     * 按 4 字节/像素写入 565 等格式缓冲会越界段错误，强制 RGBA_8888。 */
    if (ANativeWindow_getFormat(win) != WINDOW_FORMAT_RGBA_8888) {
        ANativeWindow_setBuffersGeometry(win, 0, 0, WINDOW_FORMAT_RGBA_8888);
    }
    ANativeWindow_acquire(win);
    g.window = win;
    LOGI("window created %dx%d", ANativeWindow_getWidth(win), ANativeWindow_getHeight(win));
}

static void onNativeWindowDestroyed(ANativeActivity *a, ANativeWindow *win)
{
    (void)a;
    g.window = NULL;
    ANativeWindow_release(win);
    LOGI("window destroyed");
}

static void onResume(ANativeActivity *a) { (void)a; g.paused = 0; }
static void onPause(ANativeActivity *a)  { (void)a; g.paused = 1; }

static void onDestroy(ANativeActivity *a)
{
    (void)a;
    g.running = 0;
    pthread_join(g.thread, NULL);
    LOGI("destroyed");
}

/* 其余回调填空即可 */
static void noop(ANativeActivity *a) { (void)a; }

/* ── 入口点 ──────────────────────────────────────────────── */

void ANativeActivity_onCreate(ANativeActivity *activity,
                              void *savedState, size_t savedStateSize)
{
    (void)savedState; (void)savedStateSize;
    LOGI("onCreate");

    /* 注册生命周期回调 */
    activity->callbacks->onStart                  = noop;
    activity->callbacks->onResume                 = onResume;
    activity->callbacks->onPause                  = onPause;
    activity->callbacks->onStop                   = noop;
    activity->callbacks->onDestroy                = onDestroy;
    activity->callbacks->onNativeWindowCreated    = onNativeWindowCreated;
    activity->callbacks->onNativeWindowDestroyed  = onNativeWindowDestroyed;

    /* 初始化状态并启动渲染线程 */
    memset(&g, 0, sizeof(g));
    g.running = 1;
    pthread_create(&g.thread, NULL, render_loop, NULL);
}
