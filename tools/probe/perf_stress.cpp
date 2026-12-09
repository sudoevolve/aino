// Performance fixture, deliberately outside CTest. Windows native window + production renderer.
// Driven by tools/perf_stress.py; no performance thresholds or functional regression assertions.
#define AINO_IMPLEMENTATION
#include "../../aino.hpp"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using Clock = std::chrono::steady_clock;
static WNDPROC original_proc = nullptr;
static aino::Window::Impl* bench_owner = nullptr;
static double pending_event_us = 0;
static LRESULT CALLBACK bench_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_APP + 73) {
        bench_owner->need_frame = true;
        return 0;
    }
    if (m == WM_APP + 74) {
        pending_event_us = double(l);
        return 0;
    }
    return CallWindowProcW(original_proc, h, m, w, l);
}
static double ms(Clock::time_point a, Clock::time_point b) {
    return std::chrono::duration<double, std::milli>(b - a).count();
}
static void distribution(FILE* f, const char* key, std::vector<double> values) {
    double sum = 0;
    for (double v : values)
        sum += v;
    std::sort(values.begin(), values.end());
    auto p = [&](double q) {
        return values.empty() ? 0.0 : values[size_t(q * (values.size() - 1))];
    };
    std::fprintf(
        f,
        "\"%s\":{\"n\":%zu,\"mean_ms\":%.6f,\"p50_ms\":%.6f,\"p95_ms\":%.6f,\"p99_ms\":%.6f,\"max_ms\":%.6f}",
        key, values.size(), values.empty() ? 0 : sum / values.size(), p(.5), p(.95), p(.99), p(1));
}

int main(int argc, char** argv) {
    // scene count mode output width height; render = unthrottled synchronous render; others = normal loop.
    if (argc < 5)
        return 2;
    const std::string scene = argv[1], mode = argv[3];
    const int count = std::max(1, std::atoi(argv[2]));
    const int width = argc > 5 ? std::atoi(argv[5]) : 960;
    const int height = argc > 6 ? std::atoi(argv[6]) : 640;
    aino::WindowConfig cfg{width, height, "aino stress " + scene};
    aino::Window win(cfg);
    if (!win.ok())
        return 3;
    if (const char* fps = std::getenv("AINO_PERF_FPS")) win.set_anim_fps(float(std::atof(fps)));
    auto* native = reinterpret_cast<aino::detail::Win32State*>(win.impl->native);
    bench_owner = win.impl;
    original_proc = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(native->hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(bench_proc)));
    std::vector<std::string> labels;
    std::string doc;
    aino::Image image;
    if (scene == "image_native" || scene == "image_scaled") {
        image.width = image.height = scene == "image_native" ? int(64 * win.dpi_scale()) : 256;
        image.pixels.resize(size_t(image.width) * image.height * 4);
        for (int y = 0; y < image.height; ++y)
            for (int x = 0; x < image.width; ++x) {
                auto* p = image.pixels.data() + (size_t(y) * image.width + x) * 4;
                p[0] = uint8_t(x);
                p[1] = uint8_t(y);
                p[2] = 128;
                p[3] = 255;
            }
    }
    if (scene == "text_unique" || scene == "list_naive" || scene == "list_virtual") {
        labels.reserve(count);
        for (int i = 0; i < count; ++i)
            labels.push_back("Item " + std::to_string(i) + " 配置状态");
    }
    if (scene == "textarea") {
        for (int i = 0; i < count; ++i)
            doc += "第 " + std::to_string(i) + " 行：配置参数 abcdef 0123456789\n";
    }
    float slider = .5f;
    bool toggle = false;
    long frames = 0, changes = 0, submitted = 0;
    std::vector<double> draw, render, intervals, response;
    draw.reserve(32768);
    render.reserve(32768);
    intervals.reserve(32768);
    response.reserve(32768);
    double min_scroll = 1e30, max_scroll = 0;
    double wheel_seen = 0;
    aino::Vec2 pointer;
    Clock::time_point previous{};
    const bool continuous = mode == "animate";
    auto frame = [&](aino::Ui& ui) {
        const auto t0 = Clock::now();
        // Scroll scenarios script the actual hit-test coordinate alongside OS
        // wheel messages; wheel LPARAM alone never moves the client cursor.
        if (mode == "scroll")
            ui.impl->input.mouse = aino::Vec2(400, 200);
        if (previous != Clock::time_point{})
            intervals.push_back(ms(previous, t0));
        previous = t0;
        ui.clear(ui.theme().window_bg);
        submitted = 0;
        const float w = ui.width(), h = ui.height();
        wheel_seen += std::fabs(ui.input().wheel);
        pointer = ui.input().mouse;
        if (scene == "primitives" || scene == "rounded" || scene == "alpha" || scene == "shadows") {
            for (int i = 0; i < count; ++i) {
                float x = 20.f + float((i * 37) % std::max(1, int(w - 90)));
                float y = 20.f + float((i * 53) % std::max(1, int(h - 70)));
                if (scene == "shadows")
                    ui.drop_shadow({x, y, 64, 32}, 8, 12, {0, 0, 0, 45}, 4);
                else if (scene == "rounded")
                    ui.fill_rect_s({x, y, 48, 24}, ui.theme().tint, 8, .6f);
                else if (scene == "alpha")
                    ui.fill_rect({x, y, 48, 24}, ui.theme().tint.scaled_alpha(.4f), 8);
                else
                    switch (i % 4) {
                    case 0:
                        ui.fill_rect({x, y, 48, 24}, ui.theme().tint);
                        break;
                    case 1:
                        ui.fill_circle(x + 12, y + 12, 12, ui.theme().tint);
                        break;
                    case 2:
                        ui.stroke_rect({x, y, 48, 24}, ui.theme().tint, 6, 1);
                        break;
                    default:
                        ui.draw_line(x, y, x + 48, y + 24, ui.theme().tint, 1.5f);
                        break;
                    }
                ++submitted;
            }
        } else if (scene == "rects" || scene == "rects_large" || scene == "lines_long" || scene == "blur" ||
                   scene == "image_native" || scene == "image_scaled") {
            for (int i = 0; i < count; ++i) {
                float x = 20.f + float((i * 37) % std::max(1, int(w - 120)));
                float y = 20.f + float((i * 53) % std::max(1, int(h - 120)));
                if (scene == "rects")
                    ui.fill_rect({x, y, 48, 24}, ui.theme().tint);
                else if (scene == "rects_large")
                    ui.fill_rect({20, 20, w - 40, h - 40}, ui.theme().tint);
                else if (scene == "lines_long")
                    ui.draw_line(20, 20, w - 20, h - 20, ui.theme().tint, 1.5f);
                else if (scene == "blur")
                    ui.backdrop_blur({20, 20, w - 40, h - 40}, 12, 16);
                else
                    ui.draw_image(image, {x, y, 64, 64});
                ++submitted;
            }
        } else if (scene.rfind("text_", 0) == 0) {
            // All calls intersect the viewport; > available grid capacity deliberately adds overdraw.
            int cols = std::max(1, int((w - 40) / 180));
            int rows = std::max(1, int((h - 40) / 24));
            for (int i = 0; i < count; ++i) {
                std::string dynamic;
                const std::string* value = nullptr;
                static const std::string ascii = "Parse config 12 ms", cjk = "解析配置 状态正常 12 ms";
                if (scene == "text_ascii")
                    value = &ascii;
                else if (scene == "text_unique")
                    value = &labels[size_t(i)];
                else if (scene == "text_dynamic") {
                    dynamic = "Frame " + std::to_string(frames) + " item " + std::to_string(i);
                    value = &dynamic;
                } else
                    value = &cjk;
                ui.label(*value, {20.f + (i % cols) * 180.f, 20.f + ((i / cols) % rows) * 24.f, 178, 24},
                         aino::Style().left());
                ++submitted;
            }
        } else if (scene == "list_naive" || scene == "list_virtual" || scene == "list_lazy") {
            aino::Rect viewport(20, 20, w - 40, h - 40);
            auto row = [&](int i, const aino::Rect& r) {
                const double offset = viewport.y + i * 36.f - r.y;
                min_scroll = std::min(min_scroll, offset);
                max_scroll = std::max(max_scroll, offset);
                const std::string generated =
                    scene == "list_lazy" ? "Item " + std::to_string(i) + " 配置状态" : std::string();
                const std::string& text = scene == "list_lazy" ? generated : labels[size_t(i)];
                if (ui.button(text, {r.x + 8, r.y + 4, r.w - 32, 28}, aino::Style().id(uint64_t(i + 100))))
                    ++changes;
                ++submitted;
            };
            if (scene != "list_naive")
                ui.scroll(viewport, count, 36.f, row);
            else {
                auto sc = ui.scroll(viewport, count * 36.f);
                for (int i = 0; i < count; ++i)
                    row(i, {viewport.x, viewport.y + i * 36.f - sc.offset, viewport.w, 36});
            }
            const double offset = ui.scroll_offset(viewport);
            min_scroll = std::min(min_scroll, offset);
            max_scroll = std::max(max_scroll, offset);
        } else if (scene == "textarea") {
            if (ui.textarea(&doc, {20, 20, w - 40, h - 40}))
                ++changes;
            submitted = count;
        } else if (scene == "controls") {
            ui.panel({20, 20, w - 40, h - 40});
            for (int i = 0; i < 8; ++i) {
                if (ui.button("Action " + std::to_string(i), {40, 40.f + i * 48, 180, 36},
                              aino::Style().id(i + 1)))
                    ++changes;
            }
            if (ui.slider(&slider, 0, 1, {280, 100, 360, 36}))
                ++changes;
            if (ui.toggle(&toggle, {280, 180, 52, 28}))
                ++changes;
            submitted = 10;
        }
        ui.set_animating(continuous);
        draw.push_back(ms(t0, Clock::now()));
        if (pending_event_us > 0) {
            response.push_back((double(aino::detail::win_ticks_us()) - pending_event_us) / 1000.0);
            pending_event_us = 0;
        }
        ++frames;
    };
    // Allow external driver to keep the window visible before collecting anything.
    std::fprintf(stderr, "ready\n");
    std::fflush(stderr);
    double cpu_ms = 0, wall_ms = 0;
    if (mode == "render") {
        // Warm full scene, then signal an exact resource/timing sample boundary through a sidecar.
        for (int i = 0; i < 20; ++i) {
            if (!win.poll())
                return 4;
            win.render(frame);
        }
        draw.clear();
        intervals.clear();
        previous = {};
        frames = 0;
        FILE* ready = std::fopen((std::string(argv[4]) + ".ready").c_str(), "w");
        if (ready) {
            std::fputs("ready", ready);
            std::fclose(ready);
        }
        const auto deadline = Clock::now();
        while (GetFileAttributesA((std::string(argv[4]) + ".go").c_str()) == INVALID_FILE_ATTRIBUTES) {
            if (ms(deadline, Clock::now()) > 15000)
                return 6;
            if (!win.poll())
                return 4;
            Sleep(5);
        }
        auto cpu_time = [] {
            FILETIME c{}, e{}, k{}, u{};
            GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u);
            ULARGE_INTEGER a{}, b{};
            a.LowPart = k.dwLowDateTime;
            a.HighPart = k.dwHighDateTime;
            b.LowPart = u.dwLowDateTime;
            b.HighPart = u.dwHighDateTime;
            return double(a.QuadPart + b.QuadPart) / 10000;
        };
        const double c0 = cpu_time();
        auto start = Clock::now();
        while (ms(start, Clock::now()) < 3000 || frames < 120) {
            if (!win.poll())
                return 4;
            const auto t0 = Clock::now();
            win.render(frame);
            render.push_back(ms(t0, Clock::now()));
        }
        wall_ms = ms(start, Clock::now());
        cpu_ms = cpu_time() - c0;
    } else {
        // Driver posts a private message after warmup. Reset on UI thread, then ack via sidecar.
        // File request is checked in a callback. Driver requests one repaint, then waits for .ready.
        bool sampling = false;
        win.run([&](aino::Ui& ui) {
            if (!sampling &&
                GetFileAttributesA((std::string(argv[4]) + ".start").c_str()) != INVALID_FILE_ATTRIBUTES) {
                sampling = true;
                draw.clear();
                intervals.clear();
                response.clear();
                frames = 0;
                changes = 0;
                previous = {};
                pending_event_us = 0;
                min_scroll = 1e30;
                max_scroll = 0;
                wheel_seen = 0;
                FILE* ready = std::fopen((std::string(argv[4]) + ".ready").c_str(), "w");
                if (ready) {
                    std::fputs("ready", ready);
                    std::fclose(ready);
                }
            }
            frame(ui);
        });
    }
    FILE* out = std::fopen(argv[4], "w");
    if (!out)
        return 5;
    SetWindowLongPtrW(native->hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(original_proc));
    MONITORINFOEXW monitor{};
    monitor.cbSize = sizeof(monitor);
    DEVMODEW display{};
    display.dmSize = sizeof(display);
    const bool have_display = GetMonitorInfoW(MonitorFromWindow(native->hwnd, MONITOR_DEFAULTTONEAREST), &monitor) &&
                              EnumDisplaySettingsW(monitor.szDevice, ENUM_CURRENT_SETTINGS, &display);
    std::fprintf(out, "{\"monitor_hz\":%lu,\"explicit_fps\":%.3f,",
                 have_display ? display.dmDisplayFrequency : 0,
                 std::getenv("AINO_PERF_FPS") ? std::atof(std::getenv("AINO_PERF_FPS")) : 0.0);
    std::fprintf(out, "\"wheel_units_seen\":%.3f,\"pointer\":[%.3f,%.3f],", wheel_seen, pointer.x, pointer.y);
    std::fprintf(
        out,
        "\"frames\":%ld,\"changes\":%ld,\"submitted_last_frame\":%ld,\"scale\":%.3f,\"width\":%d,\"height\":%d,\"document_bytes\":%zu,\"scroll_min\":%.2f,\"scroll_max\":%.2f,\"cpu_ms\":%.4f,\"wall_ms\":%.4f,",
        frames, changes, submitted, win.dpi_scale(), win.width(), win.height(), doc.size(),
        min_scroll == 1e30 ? 0 : min_scroll, max_scroll, cpu_ms, wall_ms);
    distribution(out, "draw", draw);
    std::fputc(',', out);
    distribution(out, "render", render);
    std::fputc(',', out);
    distribution(out, "interval", intervals);
    std::fputc(',', out);
    distribution(out, "event_to_draw", response);
    std::fputs("}\n", out);
    std::fclose(out);
    if (mode == "render")
        Sleep(200); // Driver reads final peak/commit counters before teardown.
    return 0;
}
