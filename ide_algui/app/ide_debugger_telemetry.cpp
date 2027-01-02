#include "debug/debug_subsystem.hpp"
#include "ide_app.hpp"
#include "dialogs_debug.h"
#include "dialogs_ide.h"

#include <chrono>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#else
#include <sstream>
#include <unistd.h>
#endif

namespace easycore_ide {

// ---- #179 风格真实进程 CPU & 内存诊断监控（Win32/Linux 原生采样 + 发光平滑曲线） ----
namespace {

inline size_t telemetry_slot_at(const DebugTelemetryData& td, size_t chrono_idx) noexcept {
    const size_t start = (td.head + kTelemetryCapacity - td.count) % kTelemetryCapacity;
    return (start + chrono_idx) % kTelemetryCapacity;
}

inline uint64_t telemetry_wall_us() noexcept {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(now).count());
}

inline alg_color tel_with_alpha(alg_color c, float mul) noexcept {
    c.a = static_cast<uint8_t>(std::clamp(std::lround(static_cast<float>(c.a) * mul), 0l, 255l));
    return c;
}

inline alg_color tel_lerp_color(alg_color a, alg_color b, float t) noexcept {
    const float u = std::clamp(t, 0.0f, 1.0f);
    auto mix = [u](uint8_t x, uint8_t y) -> uint8_t {
        return static_cast<uint8_t>(std::lround(
            static_cast<float>(x) + (static_cast<float>(y) - static_cast<float>(x)) * u));
    };
    return {mix(a.r, b.r), mix(a.g, b.g), mix(a.b, b.b), mix(a.a, b.a)};
}

inline void telemetry_card_rects(const alg_rect& b, alg_rect& out_cpu, alg_rect& out_mem) noexcept {
    const float pad = 8.0f;
    const float gap = 10.0f;
    const float avail_w = std::max(40.0f, b.w - pad * 2.0f);
    const float avail_h = std::max(40.0f, b.h - pad * 2.0f);
    if (b.w >= 420.0f) {
        const float cw = std::floor((avail_w - gap) * 0.5f);
        out_cpu = {b.x + pad, b.y + pad, cw, avail_h};
        out_mem = {b.x + pad + cw + gap, b.y + pad, std::max(40.0f, avail_w - cw - gap), avail_h};
    } else {
        const float ch = std::floor((avail_h - gap) * 0.5f);
        out_cpu = {b.x + pad, b.y + pad, avail_w, ch};
        out_mem = {b.x + pad, b.y + pad + ch + gap, avail_w, std::max(32.0f, avail_h - ch - gap)};
    }
}

inline float telemetry_nice_mem_ceiling(float peak_mb) noexcept {
    if (peak_mb <= 12.0f) return 16.0f;
    float ceil_v = 16.0f;
    while (ceil_v < peak_mb * 1.22f && ceil_v < 65536.0f) {
        ceil_v *= 2.0f;
    }
    return ceil_v;
}

inline float telemetry_sample_x(float gx0, float gw, size_t count, size_t chrono_idx) noexcept {
    if (kTelemetryCapacity <= 1u) return gx0 + gw;
    const size_t slot_pos = (kTelemetryCapacity - count) + chrono_idx;
    const float u = static_cast<float>(slot_pos) / static_cast<float>(kTelemetryCapacity - 1u);
    return gx0 + u * gw;
}

bool sample_os_process_telemetry(uint32_t pid, DebugTelemetryData& td,
                                 float& out_cpu_pct, float& out_mem_mb) {
    if (pid == 0u) return false;
    out_cpu_pct = 0.0f;
    out_mem_mb = td.current_mem_mb;
    const uint64_t now_us = telemetry_wall_us();

#ifdef _WIN32
    HANDLE hProc = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
    if (!hProc) return false;

    bool ok_any = false;
    FILETIME ft_create{}, ft_exit{}, ft_kernel{}, ft_user{};
    if (::GetProcessTimes(hProc, &ft_create, &ft_exit, &ft_kernel, &ft_user)) {
        ULARGE_INTEGER uk{}, uu{};
        uk.LowPart = ft_kernel.dwLowDateTime;
        uk.HighPart = ft_kernel.dwHighDateTime;
        uu.LowPart = ft_user.dwLowDateTime;
        uu.HighPart = ft_user.dwHighDateTime;
        const uint64_t proc_100ns = uk.QuadPart + uu.QuadPart;

        SYSTEM_INFO si{};
        ::GetSystemInfo(&si);
        const uint32_t ncpu = std::max<uint32_t>(1u, static_cast<uint32_t>(si.dwNumberOfProcessors));

        if (td.has_cpu_baseline && now_us > td.prev_wall_time_us && proc_100ns >= td.prev_proc_time_100ns) {
            const double d_proc_us = static_cast<double>(proc_100ns - td.prev_proc_time_100ns) * 0.1;
            const double d_wall_us = static_cast<double>(now_us - td.prev_wall_time_us);
            const double pct = (d_proc_us / (d_wall_us * static_cast<double>(ncpu))) * 100.0;
            out_cpu_pct = static_cast<float>(std::clamp(pct, 0.0, 100.0));
        }
        td.prev_proc_time_100ns = proc_100ns;
        td.prev_wall_time_us = now_us;
        td.has_cpu_baseline = true;
        ok_any = true;
    }

    PROCESS_MEMORY_COUNTERS pmc{};
    pmc.cb = sizeof(pmc);
    if (::K32GetProcessMemoryInfo(hProc, &pmc, sizeof(pmc))) {
        out_mem_mb = static_cast<float>(static_cast<double>(pmc.WorkingSetSize) / (1024.0 * 1024.0));
        ok_any = true;
    }

    ::CloseHandle(hProc);
    return ok_any;
#else
    bool ok_any = false;
    {
        std::ifstream sf("/proc/" + std::to_string(pid) + "/stat");
        std::string line;
        if (sf && std::getline(sf, line)) {
            const size_t rp = line.rfind(')');
            if (rp != std::string::npos && rp + 2u < line.size()) {
                std::istringstream iss(line.substr(rp + 2u));
                std::string tok;
                uint64_t utime = 0, stime = 0;
                for (int field = 0; field <= 12 && (iss >> tok); ++field) {
                    if (field == 11) utime = std::strtoull(tok.c_str(), nullptr, 10);
                    else if (field == 12) stime = std::strtoull(tok.c_str(), nullptr, 10);
                }
                const uint64_t proc_ticks = utime + stime;
                const long clk_tck = std::max<long>(1L, ::sysconf(_SC_CLK_TCK));
                const long ncpu = std::max<long>(1L, ::sysconf(_SC_NPROCESSORS_ONLN));
                if (td.has_cpu_baseline && now_us > td.prev_wall_time_us && proc_ticks >= td.prev_proc_time_100ns) {
                    const double d_proc_s = static_cast<double>(proc_ticks - td.prev_proc_time_100ns) /
                                            static_cast<double>(clk_tck);
                    const double d_wall_s = static_cast<double>(now_us - td.prev_wall_time_us) * 1e-6;
                    const double pct = (d_proc_s / (d_wall_s * static_cast<double>(ncpu))) * 100.0;
                    out_cpu_pct = static_cast<float>(std::clamp(pct, 0.0, 100.0));
                }
                td.prev_proc_time_100ns = proc_ticks;
                td.prev_wall_time_us = now_us;
                td.has_cpu_baseline = true;
                ok_any = true;
            }
        }
    }
    {
        std::ifstream mf("/proc/" + std::to_string(pid) + "/statm");
        uint64_t total_pages = 0, rss_pages = 0;
        if (mf >> total_pages >> rss_pages) {
            const long page_sz = std::max<long>(4096L, ::sysconf(_SC_PAGESIZE));
            out_mem_mb = static_cast<float>(
                (static_cast<double>(rss_pages) * static_cast<double>(page_sz)) / (1024.0 * 1024.0));
            ok_any = true;
        }
    }
    return ok_any;
#endif
}

void paint_telemetry_card(alg_canvas* cv, alg_widget self, const alg_rect& card,
                          bool is_cpu, const DebugTelemetryData& td,
                          const DebugTelemetryWidgetState& st, bool lt) {
    if (card.w < 40.0f || card.h < 36.0f) return;

    const alg_color card_bg  = lt ? alg_color{255, 255, 255, 255} : alg_color{37, 38, 46, 255};
    const alg_color grid_col = lt ? alg_color{206, 212, 228, 150} : alg_color{72, 76, 94, 125};
    const alg_color title_c  = lt ? alg_color{32, 36, 52, 255}    : alg_color{224, 228, 238, 255};
    const alg_color muted_c  = lt ? alg_color{104, 112, 134, 255} : alg_color{148, 154, 174, 255};
    const alg_color scale_c  = lt ? alg_color{132, 140, 162, 220} : alg_color{122, 128, 148, 210};

    // #179 风格语义色：CPU 青色 (#06B6D4)，高负载平滑转琥珀/玫红；内存紫蓝 (#8B5CF6)
    alg_color accent = is_cpu ? alg_color{6, 182, 212, 255} : alg_color{139, 92, 246, 255};
    if (is_cpu && td.count > 0u && td.current_cpu >= 65.0f) {
        accent = tel_lerp_color(alg_color{245, 158, 11, 255},
                                alg_color{244, 63, 94, 255},
                                (td.current_cpu - 65.0f) / 35.0f);
    }
    if (lt && is_cpu && td.current_cpu < 65.0f) {
        accent = alg_color{8, 145, 178, 255}; // 亮色主题提高文字与曲线对比度
    } else if (lt && !is_cpu) {
        accent = alg_color{124, 58, 237, 255};
    }

    // 柔和悬浮投影 + 卡片底面
    alg_canvas_draw_round_rect_shadow(
        cv, &card, 8.0f, 0.0f, 2.0f, 8.0f, 0.0f,
        lt ? alg_color{15, 23, 42, 22} : alg_color{0, 0, 0, 74});
    alg_canvas_fill_round_rect(cv, &card, 8.0f, card_bg);
    alg_canvas_push_clip_round_rect(cv, &card, 8.0f);

    // 1) 卡片顶栏：实时指示点 + 标题 + 状态胶囊 + 峰值/实时读数
    const float hy = card.y + 6.0f;
    const float hh = 20.0f;
    const float dot_cx = card.x + 15.0f;
    const float dot_cy = hy + hh * 0.5f;
    const alg_color dot_col = (td.count == 0u && !td.active)
        ? muted_c
        : (td.paused ? alg_color{245, 158, 11, 255} : accent);
    if (td.active && !td.paused) {
        const float pulse = 0.5f + 0.5f * std::sin(st.pulse_phase);
        const float hr = 5.2f + pulse * 2.4f;
        const alg_rect halo{dot_cx - hr, dot_cy - hr, hr * 2.0f, hr * 2.0f};
        alg_canvas_fill_ellipse(cv, &halo, tel_with_alpha(dot_col, 0.18f + 0.16f * (1.0f - pulse)));
    }
    const alg_rect dot_r{dot_cx - 3.4f, dot_cy - 3.4f, 6.8f, 6.8f};
    alg_canvas_fill_ellipse(cv, &dot_r, dot_col);

    const char* card_title = is_cpu ? "CPU 占用" : "进程内存";
    const alg_rect title_r{card.x + 24.0f, hy, 64.0f, hh};
    alg_canvas_draw_text_weighted(cv, self, card_title, &title_r, title_c,
                                  ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 600);

    // 小型状态胶囊（运行中 / 已暂停 / 调试已结束 / 待机）
    const char* badge_txt = td.active ? (td.paused ? "已暂停" : "实时采集")
                                      : (td.finished ? "调试已结束" : "待机");
    const alg_color badge_fg = td.active
        ? (td.paused ? alg_color{217, 119, 6, 255} : accent)
        : muted_c;
    const alg_color badge_bg = td.active
        ? tel_with_alpha(badge_fg, lt ? 0.12f : 0.18f)
        : (lt ? alg_color{236, 239, 248, 255} : alg_color{50, 52, 64, 255});
    const float badge_w = td.finished ? 62.0f : (td.active && !td.paused ? 54.0f : 42.0f);
    if (card.w >= 330.0f) {
        const alg_rect br{card.x + 88.0f, hy + 2.0f, badge_w, 16.0f};
        alg_canvas_fill_round_rect(cv, &br, 8.0f, badge_bg);
        alg_canvas_draw_text_sized(cv, self, badge_txt, &br, badge_fg,
                                   ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 9.5f);
    }

    char live_buf[32]{};
    char peak_buf[40]{};
    if (td.count > 0u) {
        if (is_cpu) {
            std::snprintf(live_buf, sizeof(live_buf), "%.1f%%", td.current_cpu);
            std::snprintf(peak_buf, sizeof(peak_buf), "峰值 %.1f%%", td.peak_cpu);
        } else {
            std::snprintf(live_buf, sizeof(live_buf), "%.1f MB", td.current_mem_mb);
            std::snprintf(peak_buf, sizeof(peak_buf), "峰值 %.1f MB", td.peak_mem_mb);
        }
    } else {
        std::snprintf(live_buf, sizeof(live_buf), "%s", is_cpu ? "--.-%" : "--.- MB");
        std::snprintf(peak_buf, sizeof(peak_buf), "%s", is_cpu ? "峰值 --" : "峰值 --");
    }

    const float live_w = is_cpu ? 58.0f : 74.0f;
    const alg_rect live_r{card.x + card.w - live_w - 10.0f, hy - 1.0f, live_w, hh + 2.0f};
    alg_canvas_draw_text_sized(cv, self, live_buf, &live_r,
                               td.count > 0u ? accent : muted_c,
                               ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE, 13.0f);

    if (card.w >= 260.0f) {
        const alg_rect peak_r{live_r.x - 94.0f, hy, 88.0f, hh};
        alg_canvas_draw_text_sized(cv, self, peak_buf, &peak_r, muted_c,
                                   ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE, 10.0f);
    }

    // 2) 曲线绘图区
    const float gx0 = card.x + 12.0f;
    const float gx1 = card.x + card.w - 12.0f;
    const float gw  = std::max(16.0f, gx1 - gx0);
    const float gy_top = card.y + 32.0f;
    const float gy_bot = card.y + card.h - 10.0f;
    const float gh = std::max(16.0f, gy_bot - gy_top);
    const float y_max = is_cpu ? 100.0f : telemetry_nice_mem_ceiling(td.peak_mem_mb);

    // 水平网格参考线（25% / 50% / 75% / 顶线）
    static constexpr float kGridDash[2] = {3.0f, 3.0f};
    alg_path_stroke_desc gsd{};
    gsd.struct_size = sizeof(gsd);
    gsd.width = 1.0f;
    gsd.cap = ALG_CAP_BUTT;
    gsd.join = ALG_JOIN_MITER;
    gsd.dash_intervals = kGridDash;
    gsd.dash_count = 2;

    for (int g = 1; g <= 3; ++g) {
        const float frac = static_cast<float>(g) * 0.25f;
        const float gy = std::floor(gy_bot - frac * gh) + 0.5f;
        algui::PathBuilder gl;
        gl.move_to(gx0, gy).line_to(gx1, gy);
        gl.stroke(cv, tel_with_alpha(grid_col, g == 2 ? 0.85f : 0.55f), &gsd);
    }
    // 底部基准实线
    {
        algui::PathBuilder bl;
        const float by = std::floor(gy_bot) + 0.5f;
        bl.move_to(gx0, by).line_to(gx1, by);
        alg_path_stroke_desc bsd{};
        bsd.struct_size = sizeof(bsd);
        bsd.width = 1.0f;
        bl.stroke(cv, tel_with_alpha(grid_col, 0.9f), &bsd);
    }

    // 右上角 / 中线刻度标注
    char top_lbl[24]{};
    char mid_lbl[24]{};
    if (is_cpu) {
        std::snprintf(top_lbl, sizeof(top_lbl), "100%%");
        std::snprintf(mid_lbl, sizeof(mid_lbl), "50%%");
    } else {
        std::snprintf(top_lbl, sizeof(top_lbl), "%.0f MB", y_max);
        std::snprintf(mid_lbl, sizeof(mid_lbl), "%.0f MB", y_max * 0.5f);
    }
    const alg_rect top_sc{gx1 - 48.0f, gy_top - 2.0f, 46.0f, 12.0f};
    const alg_rect mid_sc{gx1 - 48.0f, gy_bot - gh * 0.5f - 12.0f, 46.0f, 12.0f};
    alg_canvas_draw_text_sized(cv, self, top_lbl, &top_sc, scale_c,
                               ALG_ALIGN_RIGHT, ALG_VALIGN_TOP, 9.0f);
    if (gh >= 46.0f) {
        alg_canvas_draw_text_sized(cv, self, mid_lbl, &mid_sc, scale_c,
                                   ALG_ALIGN_RIGHT, ALG_VALIGN_BOTTOM, 9.0f);
    }

    if (td.count == 0u) {
        // 空闲态：底部参考线 + 引导文案
        const float base_y = gy_bot - gh * 0.16f;
        algui::PathBuilder idle_line;
        idle_line.move_to(gx0, base_y).line_to(gx1, base_y);
        idle_line.stroke(cv, tel_with_alpha(accent, lt ? 0.35f : 0.42f), &gsd);
        const char* hint = is_cpu
            ? "启动调试 (F5) 后实时采集目标进程 CPU 与内存曲线"
            : "悬停曲线查看历史采样点 · 调试结束后保留峰值快照";
        const alg_rect hr{gx0 + 4.0f, gy_top + gh * 0.24f, gw - 8.0f, gh * 0.48f};
        alg_canvas_draw_text_sized(cv, self, hint, &hr, muted_c,
                                   ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 10.5f);
    } else {
        // 3) 平滑二次贝塞尔中点曲线 + 分层半透明面积填充 + 发光描边 (#179)
        const size_t n = td.count;
        std::array<float, kTelemetryCapacity> xs{};
        std::array<float, kTelemetryCapacity> ys{};
        for (size_t i = 0; i < n; ++i) {
            const size_t slot = telemetry_slot_at(td, i);
            const float v = is_cpu ? td.cpu_samples[slot] : td.mem_samples[slot];
            const float norm = std::clamp(v / std::max(0.001f, y_max), 0.0f, 1.0f);
            xs[i] = telemetry_sample_x(gx0, gw, n, i);
            ys[i] = gy_bot - norm * (gh - 2.0f);
        }

        if (n >= 2u) {
            algui::PathBuilder line;
            algui::PathBuilder area;
            line.move_to(xs[0], ys[0]);
            area.move_to(xs[0], gy_bot).line_to(xs[0], ys[0]);

            if (n == 2u) {
                line.line_to(xs[1], ys[1]);
                area.line_to(xs[1], ys[1]);
            } else {
                for (size_t i = 1; i + 1u < n; ++i) {
                    const float mx = (xs[i] + xs[i + 1u]) * 0.5f;
                    const float my = (ys[i] + ys[i + 1u]) * 0.5f;
                    line.quad_to(xs[i], ys[i], mx, my);
                    area.quad_to(xs[i], ys[i], mx, my);
                }
                line.quad_to(xs[n - 2u], ys[n - 2u], xs[n - 1u], ys[n - 1u]);
                area.quad_to(xs[n - 2u], ys[n - 2u], xs[n - 1u], ys[n - 1u]);
            }
            area.line_to(xs[n - 1u], gy_bot).close();

            // 半透明面积填充（上柔光 + 下沉底双层层次感）
            area.fill(cv, tel_with_alpha(accent, lt ? 0.14f : 0.21f));
            alg_path_stroke_desc sd{};
            sd.struct_size = sizeof(sd);
            sd.width = 2.0f;
            sd.cap = ALG_CAP_ROUND;
            sd.join = ALG_JOIN_ROUND;
            sd.glow_sigma = 2.8f;
            line.stroke(cv, accent, &sd);
        }

        // 最新采样点发光白芯头点
        const float lx = xs[n - 1u];
        const float ly = ys[n - 1u];
        const alg_rect h_halo{lx - 6.0f, ly - 6.0f, 12.0f, 12.0f};
        alg_canvas_fill_ellipse(cv, &h_halo, tel_with_alpha(accent, lt ? 0.26f : 0.36f));
        const alg_rect h_ring{lx - 3.6f, ly - 3.6f, 7.2f, 7.2f};
        alg_canvas_fill_ellipse(cv, &h_ring, accent);
        const alg_rect h_core{lx - 1.9f, ly - 1.9f, 3.8f, 3.8f};
        alg_canvas_fill_ellipse(cv, &h_core, alg_color{255, 255, 255, 255});

        // 4) 交互式悬停十字准线 + 采样值气泡
        const int32_t my_card_id = is_cpu ? 0 : 1;
        if (st.hover_card == my_card_id && st.hover_idx >= 0 &&
            static_cast<size_t>(st.hover_idx) < n) {
            const size_t hi = static_cast<size_t>(st.hover_idx);
            const float hx = xs[hi];
            const float hy_pt = ys[hi];
            const size_t hslot = telemetry_slot_at(td, hi);
            const float hv = is_cpu ? td.cpu_samples[hslot] : td.mem_samples[hslot];

            algui::PathBuilder vl;
            const float vx = std::floor(hx) + 0.5f;
            vl.move_to(vx, gy_top).line_to(vx, gy_bot);
            alg_path_stroke_desc vsd{};
            vsd.struct_size = sizeof(vsd);
            vsd.width = 1.0f;
            vl.stroke(cv, tel_with_alpha(accent, 0.58f), &vsd);

            const alg_rect pd_halo{hx - 5.5f, hy_pt - 5.5f, 11.0f, 11.0f};
            alg_canvas_fill_ellipse(cv, &pd_halo, tel_with_alpha(accent, 0.34f));
            const alg_rect pd_core{hx - 2.6f, hy_pt - 2.6f, 5.2f, 5.2f};
            alg_canvas_fill_ellipse(cv, &pd_core, alg_color{255, 255, 255, 255});

            const float ago_s = static_cast<float>(n - 1u - hi) * 0.5f;
            char tip_buf[48]{};
            if (is_cpu) {
                if (ago_s < 0.05f) std::snprintf(tip_buf, sizeof(tip_buf), "CPU %.1f%% · 最新", hv);
                else std::snprintf(tip_buf, sizeof(tip_buf), "CPU %.1f%% · -%.1fs", hv, ago_s);
            } else {
                if (ago_s < 0.05f) std::snprintf(tip_buf, sizeof(tip_buf), "内存 %.1f MB · 最新", hv);
                else std::snprintf(tip_buf, sizeof(tip_buf), "内存 %.1f MB · -%.1fs", hv, ago_s);
            }
            const float tw = std::clamp(alg_canvas_measure_text(cv, self, tip_buf, 0.0f).w + 16.0f,
                                        76.0f, std::max(76.0f, gw - 8.0f));
            const float th = 20.0f;
            float tx = hx + 8.0f;
            if (tx + tw > gx1 - 2.0f) tx = hx - tw - 8.0f;
            tx = std::clamp(tx, gx0 + 2.0f, std::max(gx0 + 2.0f, gx1 - tw - 2.0f));
            const float ty = std::clamp(hy_pt - th * 0.5f, gy_top + 2.0f,
                                        std::max(gy_top + 2.0f, gy_bot - th - 2.0f));
            const alg_rect tip_r{tx, ty, tw, th};
            alg_canvas_fill_round_rect(
                cv, &tip_r, 5.0f,
                lt ? alg_color{24, 28, 42, 232} : alg_color{22, 24, 32, 236});
            alg_canvas_stroke_round_rect(cv, &tip_r, 5.0f, tel_with_alpha(accent, 0.72f), 1.0f);
            alg_canvas_draw_text_sized(cv, self, tip_buf, &tip_r, alg_color{244, 246, 252, 255},
                                       ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 9.5f);
        }
    }

    alg_canvas_pop_clip(cv);

    // 外描边（有数据时带极克制的语义色微晕，待机时中性细腻边框）
    const alg_color border_col = (td.count > 0u)
        ? tel_with_alpha(accent, lt ? 0.34f : 0.40f)
        : (lt ? alg_color{214, 218, 232, 255} : alg_color{58, 60, 74, 255});
    alg_canvas_stroke_round_rect(cv, &card, 8.0f, border_col, 1.0f);
}

} // namespace

int32_t ALG_CALL debug_telemetry_proc(alg_widget self, int32_t event,
                                      const alg_widget_event_info* info, void*) {
    void* raw = alg_widget_user_data(self);
    if (!raw) return 0;
    if (event == ALG_WE_INIT) {
        auto* st = new (raw) DebugTelemetryWidgetState();
        st->magic = kDebugTelemetryMagic;
        return 1;
    }
    auto* st = static_cast<DebugTelemetryWidgetState*>(raw);
    if (event == ALG_WE_DESTROY) {
        st->~DebugTelemetryWidgetState();
        return 0;
    }
    if (st->magic != kDebugTelemetryMagic || !st->app) return 0;

    if (event == ALG_WE_POINTER_LEAVE) {
        if (st->hover_card != -1 || st->hover_idx != -1) {
            st->hover_card = -1;
            st->hover_idx = -1;
            alg_widget_invalidate(self);
        }
        return 1;
    }

    if (event == ALG_WE_POINTER_MOVE && info) {
        const alg_rect b = alg_widget_get_bounds(self);
        alg_rect r0{}, r1{};
        telemetry_card_rects(b, r0, r1);
        auto hit = [&](const alg_rect& r) {
            return info->x >= r.x && info->x <= r.x + r.w &&
                   info->y >= r.y && info->y <= r.y + r.h;
        };
        int32_t next_card = -1;
        alg_rect active_r{};
        if (hit(r0)) { next_card = 0; active_r = r0; }
        else if (hit(r1)) { next_card = 1; active_r = r1; }

        int32_t next_idx = -1;
        const auto* dbg = find_debug_subsystem(*st->app);
        static const DebugTelemetryData kEmptyTelemetry{};
        const auto& td = dbg ? dbg->telemetry : kEmptyTelemetry;
        if (next_card >= 0 && td.count > 0u) {
            const float gx0 = active_r.x + 12.0f;
            const float gw = std::max(16.0f, active_r.w - 24.0f);
            float best_d = 1e9f;
            for (size_t i = 0; i < td.count; ++i) {
                const float sx = telemetry_sample_x(gx0, gw, td.count, i);
                const float d = std::fabs(info->x - sx);
                if (d < best_d) {
                    best_d = d;
                    next_idx = static_cast<int32_t>(i);
                }
            }
        }
        if (next_card != st->hover_card || next_idx != st->hover_idx) {
            st->hover_card = next_card;
            st->hover_idx = next_idx;
            st->hover_x = info->x;
            st->hover_y = info->y;
            alg_widget_invalidate(self);
        }
        return 1;
    }

    if (event != ALG_WE_PAINT || !info || !info->canvas) return 0;

    IdeApp& app = *st->app;
    const auto* dbg = find_debug_subsystem(app);
    static const DebugTelemetryData kEmptyTelemetry{};
    const auto& td = dbg ? dbg->telemetry : kEmptyTelemetry;
    alg_canvas* cv = info->canvas;
    const alg_rect b = alg_widget_get_bounds(self);
    const bool lt = app.light_theme;

    const alg_color panel_bg = lt ? alg_color{245, 246, 251, 255} : alg_color{30, 30, 34, 255};
    alg_canvas_fill_rect(cv, &b, panel_bg);

    alg_rect card_cpu{}, card_mem{};
    telemetry_card_rects(b, card_cpu, card_mem);
    paint_telemetry_card(cv, self, card_cpu, true,  td, *st, lt);
    paint_telemetry_card(cv, self, card_mem, false, td, *st, lt);
    return 1;
}

void refresh_debug_telemetry_panel(IdeApp& app) {
    auto* dbg = find_debug_subsystem(app);
    if (!dbg) return;
    if (dbg->telemetry_status_lbl) {
        const auto& td = dbg->telemetry;
        char buf[192]{};
        if (td.active) {
            const int32_t secs = static_cast<int32_t>(std::floor(td.elapsed_s));
            const int32_t mm = secs / 60;
            const int32_t ss = secs % 60;
            std::snprintf(buf, sizeof(buf),
                          "诊断监控 · PID %u · %s · %02d:%02d · CPU %.1f%% (峰值 %.1f%%) · 内存 %.1f MB",
                          static_cast<unsigned>(td.target_pid),
                          td.paused ? "已暂停" : "运行中",
                          mm, ss, td.current_cpu, td.peak_cpu, td.current_mem_mb);
        } else if (td.finished && td.count > 0u) {
            std::snprintf(buf, sizeof(buf),
                          "诊断监控 · 调试已结束 (PID %u) · 峰值 CPU %.1f%% · 峰值内存 %.1f MB · 采样 %zu 点",
                          static_cast<unsigned>(td.target_pid),
                          td.peak_cpu, td.peak_mem_mb, td.count);
        } else {
            std::snprintf(buf, sizeof(buf),
                          "诊断监控 · 待机 (启动调试 F5 后自动采集目标进程 CPU 与内存)");
        }
        alg_widget_set_text(dbg->telemetry_status_lbl, buf);
    }
    if (dbg->telemetry_view) {
        alg_widget_invalidate(dbg->telemetry_view);
    }
}

void reset_debug_telemetry(IdeApp& app, uint32_t pid, bool mark_active) {
    auto& dbg = ensure_debug_subsystem(app);
    dbg.telemetry = DebugTelemetryData{};
    dbg.telemetry.target_pid = pid;
    dbg.telemetry.active = mark_active;
    if (dbg.telemetry_view) {
        if (auto* st = static_cast<DebugTelemetryWidgetState*>(alg_widget_user_data(dbg.telemetry_view));
            st && st->magic == kDebugTelemetryMagic) {
            st->hover_card = -1;
            st->hover_idx = -1;
            st->pulse_phase = 0.0f;
        }
    }
    refresh_debug_telemetry_panel(app);
}

void push_debug_telemetry_sample(IdeApp& app, float cpu_pct, float mem_mb, float dt_s) {
    auto& td = ensure_debug_subsystem(app).telemetry;
    const float c = std::clamp(cpu_pct, 0.0f, 100.0f);
    const float m = std::max(0.0f, mem_mb);
    td.cpu_samples[td.head] = c;
    td.mem_samples[td.head] = m;
    td.head = (td.head + 1u) % kTelemetryCapacity;
    if (td.count < kTelemetryCapacity) ++td.count;
    td.current_cpu = c;
    if (c > td.peak_cpu) td.peak_cpu = c;
    td.current_mem_mb = m;
    if (m > td.peak_mem_mb) td.peak_mem_mb = m;
    if (dt_s > 0.0f) td.elapsed_s += dt_s;
    refresh_debug_telemetry_panel(app);
}

void finish_debug_telemetry_session(IdeApp& app) {
    auto* dbg = find_debug_subsystem(app);
    if (!dbg) return;
    auto& td = dbg->telemetry;
    if (!td.active && !td.finished) return;
    td.active = false;
    td.paused = false;
    td.finished = (td.count > 0u);
    td.sample_accum_ms = 0.0f;
    refresh_debug_telemetry_panel(app);
}

void poll_debug_telemetry(IdeApp& app, float dt_ms) {
    auto* dbg = find_debug_subsystem(app);
    if (!dbg) return;
    if (!dbg->session.is_active()) {
        if (dbg->telemetry.active) {
            finish_debug_telemetry_session(app);
        }
        return;
    }

    auto& td = dbg->telemetry;
    const uint32_t pid = dbg->session.process_id();
    if (!td.active) {
        reset_debug_telemetry(app, pid, true);
    } else if (pid != 0u && td.target_pid != pid) {
        td.target_pid = pid;
        td.has_cpu_baseline = false;
    }
    td.paused = dbg->session.is_paused();

    if (dbg->telemetry_view && !td.paused) {
        if (auto* st = static_cast<DebugTelemetryWidgetState*>(alg_widget_user_data(dbg->telemetry_view));
            st && st->magic == kDebugTelemetryMagic) {
            st->pulse_phase += dt_ms * 0.0045f;
            if (st->pulse_phase > 6.2831853f) st->pulse_phase -= 6.2831853f;
            if (alg_widget_is_visible(dbg->telemetry_view) != 0) {
                alg_widget_invalidate(dbg->telemetry_view);
            }
        }
    }

    td.sample_accum_ms += dt_ms;
    if (td.sample_accum_ms < 500.0f) return;
    const float sample_dt_s = td.sample_accum_ms * 0.001f;
    td.sample_accum_ms = 0.0f;

    if (td.target_pid == 0u) return;
    float cpu_pct = 0.0f;
    float mem_mb = td.current_mem_mb;
    if (sample_os_process_telemetry(td.target_pid, td, cpu_pct, mem_mb)) {
        if (td.paused) cpu_pct = 0.0f;
        push_debug_telemetry_sample(app, cpu_pct, mem_mb, sample_dt_s);
    }
}

void set_debug_telemetry_hover_sample(IdeApp& app, int32_t card_idx, int32_t sample_idx) {
    auto* dbg = find_debug_subsystem(app);
    if (!dbg || !dbg->telemetry_view) return;
    if (auto* st = static_cast<DebugTelemetryWidgetState*>(alg_widget_user_data(dbg->telemetry_view));
        st && st->magic == kDebugTelemetryMagic) {
        st->hover_card = card_idx;
        st->hover_idx = sample_idx;
        alg_widget_invalidate(dbg->telemetry_view);
    }
}

void setup_debug_telemetry_panel(IdeApp& app, algui::DeclDoc& panel) {
    auto& dbg = ensure_debug_subsystem(app);
    dbg.telemetry_status_lbl = panel.find("tel_summary");
    alg_widget tel_root = panel.find("tel_root");
    if (tel_root) {
        dbg.telemetry_view = alg_widget_create_ex(tel_root, "easycore.debug_telemetry", &kZeroRect);
        if (dbg.telemetry_view) {
            alg_widget_set_focusable(dbg.telemetry_view, 0);
            algui::layout_item(dbg.telemetry_view).flex_grow(1.0f);
            if (auto* st = static_cast<DebugTelemetryWidgetState*>(alg_widget_user_data(dbg.telemetry_view));
                st && st->magic == kDebugTelemetryMagic) {
                st->app = &app;
            }
        }
    }
    panel.on_command([&app](alg_widget, std::string_view cmd, std::string_view) {
        if (cmd == "tel.clear") {
            auto* d = find_debug_subsystem(app);
            const bool live = d && d->session.is_active();
            reset_debug_telemetry(app, live ? d->session.process_id() : 0u, live);
        }
    });
    refresh_debug_telemetry_panel(app);
}

} // namespace easycore_ide
