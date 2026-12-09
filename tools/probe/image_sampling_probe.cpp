// CPU 渲染回归：用标量双线性参考核校验快路径，不依赖窗口或网络。
#define AINO_IMPLEMENTATION
#include "../../aino.hpp"

#include <chrono>
#include <cstdio>

namespace aino { namespace detail {
inline void reference_blur_backdrop(Canvas& cv, const Rect& p, float rad, float blur) {
    if (blur < 0.8f || p.w < 2.0f || p.h < 2.0f) return;

    // 采样范围比目标矩形外扩 1.5·blur：边缘像素也要有"外面的内容"可模糊，
    // 否则玻璃边内侧会出现一圈色带（等于把边界 clamp 拉进来了）。
    const float ext = blur * 1.5f;
    const int rx0 = std::max(0, int(std::floor(p.x)));
    const int ry0 = std::max(0, int(std::floor(p.y)));
    const int rx1 = std::min(cv.w, int(std::ceil(p.right())));
    const int ry1 = std::min(cv.h, int(std::ceil(p.bottom())));
    const int sx0 = std::max(0, int(std::floor(p.x - ext)));
    const int sy0 = std::max(0, int(std::floor(p.y - ext)));
    const int sx1 = std::min(cv.w, int(std::ceil(p.right() + ext)));
    const int sy1 = std::min(cv.h, int(std::ceil(p.bottom() + ext)));
    if (rx1 <= rx0 || ry1 <= ry0 || sx1 <= sx0 || sy1 <= sy0) return;

    const int S = blur >= 10.0f ? 4 : 2;                 // 降采样倍数
    const int bw = (sx1 - sx0 + S - 1) / S;
    const int bh = (sy1 - sy0 + S - 1) / S;
    if (bw < 3 || bh < 3) return;

    // 缓冲复用：这条路径每帧都可能走（玻璃面板），不能每次 malloc。
    // ⚠ 变量名不能叫 small —— Windows 的 rpcndr.h 里有 `#define small char`，
    // 撞上就是一堆"char 前面语法错误"，而且只在包含 windows.h 的编译单元里炸。
    thread_local std::vector<uint8_t> blur_a, blur_b;
    blur_a.assign(size_t(bw) * size_t(bh) * 3u, 0);
    blur_b.assign(size_t(bw) * size_t(bh) * 3u, 0);

    // ---- 1. 均值降采样（SxS 盒就是最便宜的低通）----
    for (int by = 0; by < bh; ++by) {
        const int y0 = sy0 + by * S, y1 = std::min(y0 + S, sy1);
        for (int bx = 0; bx < bw; ++bx) {
            const int x0 = sx0 + bx * S, x1 = std::min(x0 + S, sx1);
            int r = 0, g = 0, b = 0, n = 0;
            for (int y = y0; y < y1; ++y) {
                const uint8_t* row = cv.px + size_t(y) * size_t(cv.stride);
                for (int x = x0; x < x1; ++x) {
                    const uint8_t* q = row + size_t(x) * 4u;
                    r += q[CH_R]; g += q[CH_G]; b += q[CH_B]; ++n;
                }
            }
            if (!n) n = 1;
            uint8_t* o = &blur_a[(size_t(by) * size_t(bw) + size_t(bx)) * 3u];
            o[0] = uint8_t(r / n); o[1] = uint8_t(g / n); o[2] = uint8_t(b / n);
        }
    }

    // ---- 2. 三趟盒式（行列各一趟算一趟）----
    // 盒宽 w = 2r+1 的方差是 (w²−1)/12；三趟叠加后 σ ≈ w/2。要 σ = blur/2，
    // 所以 w ≈ blur（在降采样坐标里再除以 S）。
    int rb = int(std::lround(blur / float(S) * 0.5f));
    rb = std::max(1, std::min(rb, std::min(bw, bh) / 2));
    auto box_h = [&](const uint8_t* src, uint8_t* dst) {
        const int win = 2 * rb + 1;
        for (int y = 0; y < bh; ++y) {
            const uint8_t* s = src + size_t(y) * size_t(bw) * 3u;
            uint8_t* d = dst + size_t(y) * size_t(bw) * 3u;
            int acc[3] = {0, 0, 0};
            for (int k = -rb; k <= rb; ++k) {
                const int x = clampi(k, 0, bw - 1);
                acc[0] += s[x * 3]; acc[1] += s[x * 3 + 1]; acc[2] += s[x * 3 + 2];
            }
            for (int x = 0; x < bw; ++x) {
                d[x * 3]     = uint8_t(acc[0] / win);
                d[x * 3 + 1] = uint8_t(acc[1] / win);
                d[x * 3 + 2] = uint8_t(acc[2] / win);
                const int xa = clampi(x - rb, 0, bw - 1);
                const int xb = clampi(x + rb + 1, 0, bw - 1);
                acc[0] += s[xb * 3]     - s[xa * 3];
                acc[1] += s[xb * 3 + 1] - s[xa * 3 + 1];
                acc[2] += s[xb * 3 + 2] - s[xa * 3 + 2];
            }
        }
    };
    auto box_v = [&](const uint8_t* src, uint8_t* dst) {
        const int win = 2 * rb + 1;
        const size_t rowb = size_t(bw) * 3u;
        for (int x = 0; x < bw; ++x) {
            int acc[3] = {0, 0, 0};
            for (int k = -rb; k <= rb; ++k) {
                const int y = clampi(k, 0, bh - 1);
                const uint8_t* s = src + size_t(y) * rowb + size_t(x) * 3u;
                acc[0] += s[0]; acc[1] += s[1]; acc[2] += s[2];
            }
            for (int y = 0; y < bh; ++y) {
                uint8_t* d = dst + size_t(y) * rowb + size_t(x) * 3u;
                d[0] = uint8_t(acc[0] / win);
                d[1] = uint8_t(acc[1] / win);
                d[2] = uint8_t(acc[2] / win);
                const int ya = clampi(y - rb, 0, bh - 1);
                const int yb = clampi(y + rb + 1, 0, bh - 1);
                const uint8_t* sa = src + size_t(ya) * rowb + size_t(x) * 3u;
                const uint8_t* sb = src + size_t(yb) * rowb + size_t(x) * 3u;
                acc[0] += sb[0] - sa[0];
                acc[1] += sb[1] - sa[1];
                acc[2] += sb[2] - sa[2];
            }
        }
    };
    for (int pass = 0; pass < 3; ++pass) {
        box_h(blur_a.data(), blur_b.data());
        box_v(blur_b.data(), blur_a.data());
    }

    // ---- 3. 双线性放大 + 圆角遮罩写回 ----
    //
    // 这一段是整条路径的热点（每像素一次）。两处优化都值钱：
    //  · 圆角遮罩只在**四个角的方块**里算 SDF（sqrt 很贵）；其余像素必在内部，
    //    覆盖率直接取 1。半径 12 时，95% 以上的像素走的是快路径。
    //  · 双线性用 16.16 定点，整数乘加比浮点快一倍，且没有 float→int 转换开销。
    // 8.8 定点：两级插值各 1/256 精度，肉眼足够；关键是乘积留在 32 位里
    // （16.16 的两段相乘要到 2^48，只能用 64 位乘法，慢一倍）。
    const int step = 256 / S;                   // 输出 1px 在缩小图上的步进
    const int channels[3] = {CH_R, CH_G, CH_B};
    const float frad = rad;
    for (int y = ry0; y < ry1; ++y) {
        if (cv.clipped && (y < cv.clip_y0 || y >= cv.clip_y1)) continue;
        uint8_t* row = cv.px + size_t(y) * size_t(cv.stride);
        const int fy = ((y * 2 + 1) - 2 * sy0) * step / 2 - 128;
        int fy0 = fy >> 8;
        int wy = fy & 0xFF;
        if (fy0 < 0) { fy0 = 0; wy = 0; }
        if (fy0 > bh - 2) { fy0 = bh - 2; wy = 256; }
        const int y0 = fy0, y1 = clampi(fy0 + 1, 0, bh - 1);
        const uint8_t* row0 = &blur_a[size_t(y0) * size_t(bw) * 3u];
        const uint8_t* row1 = &blur_a[size_t(y1) * size_t(bw) * 3u];
        const float yc = float(y) + 0.5f;
        const bool y_flat = (yc >= p.y + frad) && (yc < p.bottom() - frad);
        // 行内也要分两段：中间是一条**不带遮罩**的快路径（cov 恒 1），只有左右
        // 两个圆角方块里的像素才需要 SDF。这样绝大多数像素只剩"取 4 个点 + 插值"。
        const int x_in0 = std::max(rx0, int(std::floor(p.x + frad)));
        const int x_in1 = std::min(rx1, int(std::ceil(p.right() - frad)));
        auto put = [&](int x, float cov) {
            const int fx = ((x * 2 + 1) - 2 * sx0) * step / 2 - 128;
            int fx0 = fx >> 8;
            int wx = fx & 0xFF;
            if (fx0 < 0) { fx0 = 0; wx = 0; }
            if (fx0 > bw - 2) { fx0 = bw - 2; wx = 256; }
            const int x0 = fx0, x1 = clampi(fx0 + 1, 0, bw - 1);
            const int iw = 256 - wx;
            const uint8_t* s00 = row0 + size_t(x0) * 3u;
            const uint8_t* s10 = row0 + size_t(x1) * 3u;
            const uint8_t* s01 = row1 + size_t(x0) * 3u;
            const uint8_t* s11 = row1 + size_t(x1) * 3u;
            uint8_t* q = row + size_t(x) * 4u;
            const int ih = 256 - wy;
            for (int ch = 0; ch < 3; ++ch) {
                const int top = int(s00[ch]) * iw + int(s10[ch]) * wx;
                const int bot = int(s01[ch]) * iw + int(s11[ch]) * wx;
                const int v = (top * ih + bot * wy) >> 16;
                const int channel = channels[ch];
                q[channel] = (cov >= 0.999f)
                            ? uint8_t(v)
                            : uint8_t(float(q[channel]) + (float(v) - float(q[channel])) * cov + 0.5f);
            }
        };
        if (y_flat) {
            for (int x = rx0; x < x_in0; ++x) {            // 左圆角
                const float d = rrect_sdf(float(x) + 0.5f, yc, p, frad);
                if (d <= 0.75f) put(x, clampf(0.5f - d, 0.0f, 1.0f));
            }
            for (int x = x_in0; x < x_in1; ++x) put(x, 1.0f);   // 直边中段
            for (int x = x_in1; x < rx1; ++x) {            // 右圆角
                const float d = rrect_sdf(float(x) + 0.5f, yc, p, frad);
                if (d <= 0.75f) put(x, clampf(0.5f - d, 0.0f, 1.0f));
            }
        } else {
            for (int x = rx0; x < rx1; ++x) {
                const float d = rrect_sdf(float(x) + 0.5f, yc, p, frad);
                if (d <= 0.75f) put(x, clampf(0.5f - d, 0.0f, 1.0f));
            }
        }
    }
}
}}

namespace {

aino::Image make_image(int w, int h, bool alpha) {
    aino::Image image;
    image.width = w;
    image.height = h;
    image.pixels.resize(size_t(w) * h * 4);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            auto* p = image.pixels.data() + (size_t(y) * w + x) * 4;
            p[0] = uint8_t((x * 7 + y * 13) % 256);
            p[1] = uint8_t((x * 11 + y * 3) % 256);
            p[2] = uint8_t((x * 5 + y * 17) % 256);
            p[3] = alpha ? uint8_t((x * 19 + y * 23) % 256) : 255;
        }
    }
    return image;
}

void reference_image(aino::Canvas& cv, const aino::Image& image, const aino::Rect& box,
                     const aino::Ui& ui) {
    const auto& m = ui.impl->xf;
    const float scale = ui.dpi_scale();
    const float inv_det = 1.0f / (m.a * m.d - m.b * m.c);
    for (int y = 0; y < cv.h; ++y) {
        for (int x = 0; x < cv.w; ++x) {
            const float px = (float(x) + .5f) / scale - m.e;
            const float py = (float(y) + .5f) / scale - m.f;
            const float lx = (m.d * px - m.c * py) * inv_det;
            const float ly = (m.a * py - m.b * px) * inv_det;
            const float u = (lx - box.x) / box.w;
            const float v = (ly - box.y) / box.h;
            if (u < 0 || u >= 1 || v < 0 || v >= 1) continue;
            const float fx = std::max(0.f, std::min(float(image.width - 1), u * image.width - .5f));
            const float fy = std::max(0.f, std::min(float(image.height - 1), v * image.height - .5f));
            const int sx = int(fx), sy = int(fy);
            const int sx1 = std::min(sx + 1, image.width - 1);
            const int sy1 = std::min(sy + 1, image.height - 1);
            const float dx = fx - sx, dy = fy - sy;
            const float weights[] = {(1 - dx) * (1 - dy), dx * (1 - dy), (1 - dx) * dy, dx * dy};
            const size_t offsets[] = {size_t(sy) * image.width + sx, size_t(sy) * image.width + sx1,
                                      size_t(sy1) * image.width + sx, size_t(sy1) * image.width + sx1};
            float alpha = 0, r = 0, g = 0, b = 0;
            for (int i = 0; i < 4; ++i) {
                const auto* p = image.pixels.data() + offsets[i] * 4;
                const float a = weights[i] * p[3];
                alpha += a;
                r += a * p[0];
                g += a * p[1];
                b += a * p[2];
            }
            if (alpha > 0) {
                cv.blend(x, y, aino::Color(uint8_t(r / alpha + .5f), uint8_t(g / alpha + .5f),
                    uint8_t(b / alpha + .5f), uint8_t(std::min(alpha + .5f, 255.f))), 1.f);
            }
        }
    }
}

bool check_image(float dpi, float dx, float dy, float zoom, float rotation, bool alpha, bool single_row = false) {
    constexpr int w = 1592, h = 144;
    std::vector<uint8_t> actual(w * h * 4), expected(w * h * 4);
    aino::Canvas cv, ref;
    cv.px = actual.data();
    ref.px = expected.data();
    cv.w = ref.w = w;
    cv.h = ref.h = h;
    cv.stride = ref.stride = w * 4;
    cv.clear(aino::Color(41, 62, 85));
    ref.clear(aino::Color(41, 62, 85));
    const auto image = make_image(113, single_row ? 1 : 83, alpha);
    const aino::Rect box(-3.f / dpi, 5.f / dpi, 113.f / dpi, 83.f / dpi);
    aino::Ui ui;
    ui.impl->canvas = &cv;
    ui.begin_frame(w / dpi, h / dpi, 1.f / 60, dpi);
    cv.set_clip(9, 7, w - 11, h - 13);
    ref.set_clip(9, 7, w - 11, h - 13);
    aino::Transform t;
    t.translate = aino::Vec2(dx / dpi, dy / dpi);
    t.scale = zoom;
    t.rotate = rotation;
    t.origin = aino::Vec2(50.f / dpi, 45.f / dpi);
    ui.push_transform(t);
    reference_image(ref, image, box, ui);
    ui.draw_image(image, box);
    ui.pop_transform();
    ui.end_frame();
    int max_error = 0;
    for (size_t i = 0; i < actual.size(); ++i) {
        max_error = std::max(max_error, std::abs(int(actual[i]) - int(expected[i])));
    }
    if (max_error > 1) {
        std::printf("FAIL dpi=%.2f translation=%.3f,%.3f zoom=%.3f rotation=%.3f alpha=%d error=%d\n",
            dpi, dx, dy, zoom, rotation, int(alpha), max_error);
        return false;
    }
    return true;
}

void benchmark() {
    constexpr int w = 1920, h = 1200, iterations = 80;
    std::vector<uint8_t> pixels(w * h * 4);
    aino::Canvas cv;
    cv.px = pixels.data();
    cv.w = w;
    cv.h = h;
    cv.stride = w * 4;
    const auto image = make_image(1800, 730, false);
    aino::Ui ui;
    ui.impl->canvas = &cv;
    for (float zoom : {1.f, 1.035f, .992f}) {
        for (float offset : {0.f, .375f}) {
            const auto start = std::chrono::steady_clock::now();
            for (int i = 0; i < iterations; ++i) {
                ui.begin_frame(float(w), float(h), 1.f / 60, 1.f);
                aino::Transform transform;
                transform.scale = zoom;
                transform.origin = aino::Vec2(w * .5f, h * .45f);
                ui.push_transform(transform);
                ui.draw_image(image, aino::Rect(40, 20 + offset, 1800, 730));
                ui.pop_transform();
                ui.end_frame();
            }
            const double ms = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - start).count() / iterations;
            std::printf("image zoom=%.3f offset=%.3f %.3f ms/frame\n", zoom, offset, ms);
        }
    }
}

bool check_blend_rows() {
    constexpr int w = 47, h = 3;
    std::vector<uint8_t> actual(w * h * 4), expected(w * h * 4);
    aino::Canvas cv;
    cv.px = actual.data();
    cv.w = w;
    cv.h = h;
    cv.stride = w * 4;
    cv.set_clip(3, 1, w - 2, 2);
    for (int alpha = 0; alpha <= 255; ++alpha) {
        for (float coverage : {0.f, .125f, .5f, .999f, 1.f}) {
            for (size_t i = 0; i < actual.size(); ++i) {
                actual[i] = expected[i] = uint8_t(i * 17);
            }
            const aino::Color color(19, 139, 247, uint8_t(alpha));
            const int sa = int(float(alpha) * coverage * (256.f / 255.f) + .5f);
            for (int x = 3; x < w - 2; ++x) {
                auto* p = expected.data() + (w + x) * 4;
                if (sa > 0) {
                    p[aino::detail::CH_R] = uint8_t((19 * sa + p[aino::detail::CH_R] * (256 - sa) + 128) >> 8);
                    p[aino::detail::CH_G] = uint8_t((139 * sa + p[aino::detail::CH_G] * (256 - sa) + 128) >> 8);
                    p[aino::detail::CH_B] = uint8_t((247 * sa + p[aino::detail::CH_B] * (256 - sa) + 128) >> 8);
                    p[aino::detail::CH_A] = 255;
                }
            }
            cv.blend_row(1, -4, w + 5, color, coverage);
            if (actual != expected) {
                std::printf("FAIL blend alpha=%d coverage=%.3f\n", alpha, coverage);
                return false;
            }
        }
    }
    return true;
}



bool check_blur() {
    constexpr int w = 320, h = 220;
    for (float radius : {0.f,11.25f,28.f}) for (float blur : {3.f,9.5f,16.f,40.f}) {
        std::vector<uint8_t> actual(w*h*4),expected;
        for (size_t i = 0; i < actual.size(); ++i) actual[i] = uint8_t(i*17+(i/19)*7);
        expected = actual;
        aino::Canvas a,b;
        a.px = actual.data(); b.px = expected.data();
        a.w = b.w = w; a.h = b.h = h; a.stride = b.stride = w*4;
        a.set_clip(8,12,w-5,h-9); b.set_clip(8,12,w-5,h-9);
        const aino::Rect rect(-3.25f,8.5f,260.25f,175.5f);
        aino::detail::blur_backdrop(a,rect,radius,blur);
        aino::detail::reference_blur_backdrop(b,rect,radius,blur);
        if (actual != expected) { std::puts("FAIL separable blur output differs"); return false; }
    }
    std::puts("PASS 12 blur cases pixel-identical to original interpolation");
    return true;
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::strcmp(argv[1], "--bench") == 0) {
        benchmark();
        return 0;
    }
    if (!check_blend_rows()) return 3;
    if (!check_blur()) return 5;
    int count = 0;
    for (float dpi : {1.f, 1.25f, 1.5f, 2.f, 2.5f, 3.f}) {
        for (bool alpha : {false, true}) {
            for (float dy : {-40.f, -5.5f, -.375f, 0.f, .25f, .875f, 40.f, 500.f}) {
                if (!check_image(dpi, 0, dy, 1, 0, alpha)) return 1;
                ++count;
            }
            for (float zoom : {.75f, .992f, 1.f, 1.035f, 1.2f}) {
                if (!check_image(dpi, .375f, .625f, zoom, 0, alpha)) return 1;
                if (!check_image(dpi, 0, 0, zoom, 12.f, alpha)) return 1;
                count += 2;
                if (!check_image(dpi, .375f, .625f, zoom, 0, alpha, true)) return 1;
                ++count;
            }
            for (float dx : {713.f, 1200.f}) {
                if (!check_image(dpi, dx, 0.f, 1.f, 0.f, alpha)) return 1;
                if (!check_image(dpi, dx, .375f, 1.f, 0.f, alpha)) return 1;
                count += 2;
            }
        }
    }
    aino::Ui ui;
    int frames = 0;
    ui.impl->request_repaint = [&] { ++frames; };
    ui.begin_frame(100, 100, 1.f / 60, 1.f);
    if (ui.request_next_frame() || !ui.request_animation_frame() || frames != 1) return 2;
    ui.end_frame();
    std::printf("PASS %d image cases and animation scheduling\n", count);

}
