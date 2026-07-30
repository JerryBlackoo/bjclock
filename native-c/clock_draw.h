/*
 * clock_draw.h — LED 数码管时钟绘制（纯像素，无第三方依赖）
 *
 * 外观：经典 LED 床头钟
 *   - 六边形尖角段（两端 45° 收尖）
 *   - 整体微斜（italic，约 5.7°）
 *   - 点亮的段：饱和 LED 红
 *   - 未点亮的段：极暗红鬼影（"8" 字轮廓）
 *   - 冒号：圆点，每秒呼吸闪烁（偶数秒亮、奇数秒暗）
 *
 * 所有绘制经 span() 统一裁剪 + 施加斜切，越界安全。
 */

#include <stdint.h>
#include <math.h>

/* ── 配色 ────────────────────────────────────────────────
 * 注意：ANativeWindow RGBA_8888 内存字节序为 R,G,B,A；
 * 小端机器上 uint32 值 = A<<24|B<<16|G<<8|R（即 ABGR 布局）。
 */
#define LED_RGB(r, g, b) (0xFF000000u | ((uint32_t)(b) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(r))
#define LED_ON     LED_RGB(0xFF, 0x2A, 0x0A)   /* 点亮：亮红橙 LED   */
#define LED_GHOST  LED_RGB(0x1A, 0x04, 0x02)   /* 鬼影：同色系 ~8%   */
#define LED_BG     LED_RGB(0x00, 0x00, 0x00)   /* 黑底              */

/* ── 斜切强度：shift = 垂直距离 / SLANT_DIV（≈5.7°）────── */
#define SLANT_DIV 10

/* ── 每帧绘制上下文（render 前设置）────────────────────── */
static uint32_t *g_fb;   /* 像素缓冲 */
static int g_fw, g_fh;   /* 逻辑宽高（裁剪边界）*/
static int g_fs;         /* stride（像素）*/
static int g_ybase;      /* 斜切基准：数字底部 y */

/* 在 row y 填充 [xa, xb]，施加斜切并裁剪到屏幕内 */
static void span(int y, int xa, int xb, uint32_t color)
{
    if (y < 0 || y >= g_fh) return;
    int sh = (g_ybase - y) / SLANT_DIV;
    xa += sh; xb += sh;
    if (xa < 0) xa = 0;
    if (xb >= g_fw) xb = g_fw - 1;
    if (xa > xb) return;
    uint32_t *p = g_fb + (int64_t)y * g_fs + xa;
    int n = xb - xa + 1;
    for (int i = 0; i < n; i++) p[i] = color;
}

/* 横向段：中心 (cx,cy)，内半长 hl，半厚 ht —— 两端 45° 尖角 */
static void hseg(int cx, int cy, int hl, int ht, uint32_t color)
{
    for (int dy = -ht; dy <= ht; dy++) {
        int ad = dy < 0 ? -dy : dy;
        int ext = ht - ad;              /* 中间行伸出 ht，边缘行收回 */
        span(cy + dy, cx - hl - ext, cx + hl + ext, color);
    }
}

/* 纵向段：中心 x=cx，内范围 [cy0,cy1]，半厚 ht —— 上下尖角 */
static void vseg(int cx, int cy0, int cy1, int ht, uint32_t color)
{
    for (int y = cy0 - ht; y <= cy1 + ht; y++) {
        int hw;
        if (y < cy0)      hw = ht - (cy0 - y);
        else if (y > cy1) hw = ht - (y - cy1);
        else              hw = ht;
        if (hw < 0) continue;
        span(y, cx - hw, cx + hw, color);
    }
}

/* 7 段编码：bit0=a(上) bit1=b(右上) bit2=c(右下) bit3=d(下)
 *           bit4=e(左下) bit5=f(左上) bit6=g(中) */
static const uint8_t SEG7[10] = {
    0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F
};

/* 画一个数字：先铺全部 7 段鬼影，再覆盖点亮的段 */
static void draw_digit(int digit, int x, int y, int w, int h)
{
    if (digit < 0 || digit > 9) return;

    int t  = h / 8;
    int tw = w * 2 / 11;      /* 厚度同时受宽度约束（真 LED 宽厚比 ~5.5），
                                 否则窄数字的横段会被两个尖角挤成菱形 */
    if (t > tw) t = tw;
    if (t < 4) t = 4;
    int ht = t / 2;
    int gp = t / 8; if (gp < 2) gp = 2;    /* 缝隙收紧，段更连贯 */

    int ay = y + ht;                       /* a 中心 */
    int gy = y + h / 2;                    /* g 中心 */
    int dy = y + h - ht;                   /* d 中心 */
    int cxm = x + w / 2;                   /* 横段中心 x */
    int hl  = w / 2 - t - ht - gp;         /* 横段内半长 */
    if (hl < 1) hl = 1;

    int cxl = x + ht;                      /* 左竖段中心 */
    int cxr = x + w - ht;                  /* 右竖段中心 */
    int t0 = y + t + ht + gp,  t1 = gy - t - gp;   /* 上竖段内范围 */
    int b0 = gy + t + gp,      b1 = y + h - t - ht - gp; /* 下竖段 */

    uint8_t s = SEG7[digit];

    /* 第一遍：鬼影（全部 7 段）*/
    hseg(cxm, ay, hl, ht, LED_GHOST);               /* a */
    vseg(cxr, t0, t1, ht, LED_GHOST);               /* b */
    vseg(cxr, b0, b1, ht, LED_GHOST);               /* c */
    hseg(cxm, dy, hl, ht, LED_GHOST);               /* d */
    vseg(cxl, b0, b1, ht, LED_GHOST);               /* e */
    vseg(cxl, t0, t1, ht, LED_GHOST);               /* f */
    hseg(cxm, gy, hl, ht, LED_GHOST);               /* g */

    /* 第二遍：点亮的段 */
    if (s & 0x01) hseg(cxm, ay, hl, ht, LED_ON);
    if (s & 0x02) vseg(cxr, t0, t1, ht, LED_ON);
    if (s & 0x04) vseg(cxr, b0, b1, ht, LED_ON);
    if (s & 0x08) hseg(cxm, dy, hl, ht, LED_ON);
    if (s & 0x10) vseg(cxl, b0, b1, ht, LED_ON);
    if (s & 0x20) vseg(cxl, t0, t1, ht, LED_ON);
    if (s & 0x40) hseg(cxm, gy, hl, ht, LED_ON);
}

/* 圆点冒号；blink=1 全亮，0 呼吸暗态 */
static void draw_colon(int x, int y, int w, int h, int t, int blink)
{
    int r = t * 3 / 4; if (r < 3) r = 3;
    int cx = x + w / 2;
    uint32_t color = blink ? LED_ON : LED_GHOST;

    for (int k = 0; k < 2; k++) {
        int cy = y + (k == 0 ? h / 4 : 3 * h / 4);
        for (int ddy = -r; ddy <= r; ddy++) {
            int hw = (int)sqrtf((float)(r * r - ddy * ddy));
            span(cy + ddy, cx - hw, cx + hw, color);
        }
    }
}

/* 整帧绘制：HH:MM:SS，黑底 */
static void draw_clock(uint32_t *buf, int W, int H, int S,
                       int hour, int min, int sec)
{
    g_fb = buf; g_fw = W; g_fh = H; g_fs = S;

    /* 清屏 */
    for (int y = 0; y < H; y++) {
        uint32_t *p = buf + (int64_t)y * S;
        for (int x = 0; x < W; x++) p[x] = LED_BG;
    }

    /* 布局：6 数字 + 2 冒号，数字宽高比 5:11。
     * 可用宽度必须计入斜切占用 dh/SLANT_DIV（顶部整行右移），
     * 否则末位数字顶部会被右边缘裁掉。
     * 字符间留 gap 间距，冒号格略宽形成 HH MM SS 分组呼吸感。 */
    int dw = W * 11 / 100;
    int dh = dw * 11 / 5;
    if (dh > H * 4 / 5) { dh = H * 4 / 5; dw = dh * 5 / 11; }
    int cw  = dw * 3 / 5;
    int gap = dw / 5;
    int total = 6 * dw + 2 * cw + 7 * gap;
    int sx = (W - total) / 2;
    int sy = (H - dh) / 2;
    g_ybase = sy + dh;

    /* 斜切让顶部右移 dh/SLANT_DIV：左移半个斜切量，让倾斜后的内容居中 */
    sx -= dh / (2 * SLANT_DIV);
    if (sx < 2) sx = 2;

    int t = dh / 8; if (t < 4) t = 4;
    int d[6] = { hour / 10, hour % 10, min / 10, min % 10, sec / 10, sec % 10 };

    int x = sx;
    for (int i = 0; i < 6; i++) {
        if (i == 2 || i == 4) {
            draw_colon(x, sy, cw, dh, t, (sec % 2) == 0);
            x += cw + gap;
        }
        draw_digit(d[i], x, sy, dw, dh);
        x += dw + gap;
    }
}
