#include "ide_app.hpp"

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
        // 空闲态：克制基线 + 引导文案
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
        const auto& td = st->app->debug_telemetry;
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
    alg_canvas* cv = info->canvas;
    const alg_rect b = alg_widget_get_bounds(self);
    const bool lt = app.light_theme;

    const alg_color panel_bg = lt ? alg_color{245, 246, 251, 255} : alg_color{30, 30, 34, 255};
    alg_canvas_fill_rect(cv, &b, panel_bg);

    alg_rect card_cpu{}, card_mem{};
    telemetry_card_rects(b, card_cpu, card_mem);
    paint_telemetry_card(cv, self, card_cpu, true,  app.debug_telemetry, *st, lt);
    paint_telemetry_card(cv, self, card_mem, false, app.debug_telemetry, *st, lt);
    return 1;
}

void refresh_debug_telemetry_panel(IdeApp& app) {
    if (app.telemetry_status_lbl) {
        const auto& td = app.debug_telemetry;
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
        alg_widget_set_text(app.telemetry_status_lbl, buf);
    }
    if (app.telemetry_view) {
        alg_widget_invalidate(app.telemetry_view);
    }
}

void reset_debug_telemetry(IdeApp& app, uint32_t pid, bool mark_active) {
    app.debug_telemetry = DebugTelemetryData{};
    app.debug_telemetry.target_pid = pid;
    app.debug_telemetry.active = mark_active;
    if (app.telemetry_view) {
        if (auto* st = static_cast<DebugTelemetryWidgetState*>(alg_widget_user_data(app.telemetry_view));
            st && st->magic == kDebugTelemetryMagic) {
            st->hover_card = -1;
            st->hover_idx = -1;
            st->pulse_phase = 0.0f;
        }
    }
    refresh_debug_telemetry_panel(app);
}

void push_debug_telemetry_sample(IdeApp& app, float cpu_pct, float mem_mb, float dt_s) {
    auto& td = app.debug_telemetry;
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
    auto& td = app.debug_telemetry;
    if (!td.active && !td.finished) return;
    td.active = false;
    td.paused = false;
    td.finished = (td.count > 0u);
    td.sample_accum_ms = 0.0f;
    refresh_debug_telemetry_panel(app);
}

void poll_debug_telemetry(IdeApp& app, float dt_ms) {
    if (!app.debug_session.is_active()) {
        if (app.debug_telemetry.active) {
            finish_debug_telemetry_session(app);
        }
        return;
    }

    auto& td = app.debug_telemetry;
    const uint32_t pid = app.debug_session.process_id();
    if (!td.active) {
        reset_debug_telemetry(app, pid, true);
    } else if (pid != 0u && td.target_pid != pid) {
        td.target_pid = pid;
        td.has_cpu_baseline = false;
    }
    td.paused = app.debug_session.is_paused();

    if (app.telemetry_view && !td.paused) {
        if (auto* st = static_cast<DebugTelemetryWidgetState*>(alg_widget_user_data(app.telemetry_view));
            st && st->magic == kDebugTelemetryMagic) {
            st->pulse_phase += dt_ms * 0.0045f;
            if (st->pulse_phase > 6.2831853f) st->pulse_phase -= 6.2831853f;
            if (alg_widget_is_visible(app.telemetry_view) != 0) {
                alg_widget_invalidate(app.telemetry_view);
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
    if (!app.telemetry_view) return;
    if (auto* st = static_cast<DebugTelemetryWidgetState*>(alg_widget_user_data(app.telemetry_view));
        st && st->magic == kDebugTelemetryMagic) {
        st->hover_card = card_idx;
        st->hover_idx = sample_idx;
        alg_widget_invalidate(app.telemetry_view);
    }
}

// ---- 交互式源码调试器 UI 控制器（行号<->语句偏移映射、调用栈/变量/监视联动、断点/单步） ----

bool is_code_row_nonblank(alg_widget ed, int32_t row) {
    if (!ed || row < 0) return false;
    const char* txt = algui_code_editor_cell_text(ed, row, 0);
    if (!txt) return false;
    while (*txt == ' ' || *txt == '\t' || *txt == '\r' || *txt == '\n') ++txt;
    return *txt != '\0';
}


const eobjparse::sections::Assembly* find_assembly_for_editor(const IdeApp& app, alg_widget ed) {
    if (!app.has_loaded_project || !ed) return nullptr;
    const auto& asms = app.project_doc.raw.program.assemblies;
    for (const auto& d : app.doc_list) {
        if (d.editor == ed && d.asm_index >= 0 && static_cast<size_t>(d.asm_index) < asms.size()) {
            return &asms[static_cast<size_t>(d.asm_index)];
        }
    }
    return app.active_assembly();
}


const eobjparse::sections::Handler* find_handler_in_assembly(const eobjparse::Project& proj,
                                                             const eobjparse::sections::Assembly* a,
                                                             std::string_view sub_name) {
    if (!a || sub_name.empty()) return nullptr;
    for (uint32_t hid : a->members) {
        if (const auto* h = proj.program.FindHandler(hid); h && h->name == sub_name) return h;
    }
    for (const auto& h : proj.program.handlers) {
        if (h.assembly == a->id && h.name == sub_name) return &h;
    }
    return nullptr;
}


bool resolve_code_row_to_source(const IdeApp& app, alg_widget ed, int32_t row,
                                uint32_t& out_handler_id, uint32_t& out_stmt_offset) {
    out_handler_id = 0u;
    out_stmt_offset = 0u;
    if (!app.has_loaded_project || !ed) return false;
    const int32_t rc = algui_code_editor_row_count(ed);
    if (row < 0 || row >= rc) return false;
    const auto* a = find_assembly_for_editor(app, ed);
    if (!a) return false;

    int32_t sub_row = -1;
    std::string sub_name;
    for (int32_t r = row; r >= 0; --r) {
        if (algui_code_editor_row_decl_kind(ed, r) == ALGUI_CODE_DECL_SUB) {
            const char* nm = algui_code_editor_cell_text(ed, r, 0);
            if (nm && nm[0]) {
                sub_row = r;
                sub_name = nm;
            }
            break;
        }
    }
    if (sub_row < 0) return false;
    const auto* h = find_handler_in_assembly(app.project_doc.raw, a, sub_name);
    if (!h) return false;

    int32_t sub_end = rc;
    for (int32_t r = sub_row + 1; r < rc; ++r) {
        if (algui_code_editor_row_decl_kind(ed, r) == ALGUI_CODE_DECL_SUB) {
            sub_end = r;
            break;
        }
    }

    int32_t target_row = row;
    if (algui_code_editor_row_decl_kind(ed, target_row) != ALGUI_CODE_DECL_NONE ||
        !is_code_row_nonblank(ed, target_row)) {
        target_row = -1;
        for (int32_t r = row; r < sub_end; ++r) {
            if (algui_code_editor_row_decl_kind(ed, r) == ALGUI_CODE_DECL_NONE &&
                is_code_row_nonblank(ed, r)) {
                target_row = r;
                break;
            }
        }
    }
    if (target_row < 0) return false;

    size_t body_idx = 0;
    for (int32_t r = sub_row + 1; r < target_row; ++r) {
        if (algui_code_editor_row_decl_kind(ed, r) == ALGUI_CODE_DECL_NONE &&
            is_code_row_nonblank(ed, r)) {
            ++body_idx;
        }
    }

    const auto stmt_rows = core::collect_handler_statement_rows(*h, app.project_doc.raw.Charset());
    if (body_idx >= stmt_rows.size()) return false;
    out_handler_id = h->id;
    out_stmt_offset = stmt_rows[body_idx].offset;
    return true;
}


int32_t resolve_source_to_code_row(IdeApp& app, uint32_t handler_id, uint32_t stmt_offset,
                                   alg_widget& out_editor, bool open_tab) {
    out_editor = 0;
    if (!app.has_loaded_project || handler_id == 0u) return -1;
    const auto& prog = app.project_doc.raw.program;
    const auto* h = prog.FindHandler(handler_id);
    if (!h) return -1;

    int32_t asm_idx = -1;
    for (size_t i = 0; i < prog.assemblies.size(); ++i) {
        if (prog.assemblies[i].id == h->assembly) {
            asm_idx = static_cast<int32_t>(i);
            break;
        }
    }
    if (asm_idx < 0) return -1;

    const std::string key = (asm_idx == 0) ? "code:main" : ("code:asm:" + std::to_string(asm_idx));
    if (open_tab) {
        open_doc_by_key(app, key, asm_idx);
    }
    alg_widget ce = 0;
    for (const auto& d : app.doc_list) {
        if (d.kind == DocTabInfo::Kind::Code && d.asm_index == asm_idx && d.editor) {
            ce = d.editor;
            break;
        }
    }
    if (!ce) return -1;
    out_editor = ce;

    const auto stmt_rows = core::collect_handler_statement_rows(*h, app.project_doc.raw.Charset());
    int32_t stmt_idx = -1;
    for (size_t i = 0; i < stmt_rows.size(); ++i) {
        if (stmt_rows[i].offset == stmt_offset) {
            stmt_idx = static_cast<int32_t>(i);
            break;
        }
        if (stmt_rows[i].offset <= stmt_offset) {
            stmt_idx = static_cast<int32_t>(i);
        }
    }

    const int32_t rc = algui_code_editor_row_count(ce);
    int32_t sub_row = -1;
    for (int32_t r = 0; r < rc; ++r) {
        if (algui_code_editor_row_decl_kind(ce, r) == ALGUI_CODE_DECL_SUB) {
            const char* nm = algui_code_editor_cell_text(ce, r, 0);
            if (nm && h->name == nm) {
                sub_row = r;
                break;
            }
        }
    }
    if (sub_row < 0) return -1;
    if (stmt_idx < 0) return sub_row;

    int32_t cur_body = 0;
    int32_t last_body_row = sub_row;
    for (int32_t r = sub_row + 1; r < rc; ++r) {
        const int32_t dk = algui_code_editor_row_decl_kind(ce, r);
        if (dk == ALGUI_CODE_DECL_SUB) break;
        if (dk == ALGUI_CODE_DECL_NONE && is_code_row_nonblank(ce, r)) {
            last_body_row = r;
            if (cur_body == stmt_idx) return r;
            ++cur_body;
        }
    }
    return last_body_row;
}


void clear_all_exec_markers(IdeApp& app) {
    for (const auto& d : app.doc_list) {
        if (d.kind != DocTabInfo::Kind::Code || !d.editor) continue;
        const int32_t rc = algui_code_editor_row_count(d.editor);
        for (int32_t r = 0; r < rc; ++r) {
            const uint32_t fl = algui_code_editor_row_flags(d.editor, r);
            if (fl & ALGUI_CODE_ROW_EXEC) {
                algui_code_editor_set_row_flags(d.editor, r, fl & ~ALGUI_CODE_ROW_EXEC);
            }
        }
    }
}


bool locate_debug_source(IdeApp& app, uint32_t handler_id, uint32_t stmt_offset, bool set_exec_arrow) {
    if (set_exec_arrow) {
        clear_all_exec_markers(app);
        app.debug_exec_handler = handler_id;
        app.debug_exec_source = stmt_offset;
    }
    if (handler_id == 0u) return false;
    alg_widget ce = 0;
    const int32_t row = resolve_source_to_code_row(app, handler_id, stmt_offset, ce, true);
    if (!ce || row < 0) return false;
    algui_code_editor_fold_all(ce, 0);
    if (set_exec_arrow) {
        const uint32_t fl = algui_code_editor_row_flags(ce, row);
        algui_code_editor_set_row_flags(ce, row, fl | ALGUI_CODE_ROW_EXEC);
    }
    algui_code_editor_scroll_to_row(ce, row);
    algui_code_editor_focus_cell(ce, row, 0, 0);
    alg_widget_set_focus(ce);
    refresh_locate_toolbar(app);
    sync_statusbar_context_only(app);
    return true;
}


void collect_all_ide_breakpoints(const IdeApp& app, std::vector<core::DebugBreakpointSpec>& out_bps) {
    out_bps.clear();
    if (!app.has_loaded_project) return;
    for (const auto& d : app.doc_list) {
        if (d.kind != DocTabInfo::Kind::Code || d.asm_index < 0 || !d.editor) continue;
        const int32_t rc = algui_code_editor_row_count(d.editor);
        for (int32_t r = 0; r < rc; ++r) {
            if ((algui_code_editor_row_flags(d.editor, r) & ALGUI_CODE_ROW_BREAKPOINT) == 0u) continue;
            uint32_t hid = 0u, off = 0u;
            if (!resolve_code_row_to_source(app, d.editor, r, hid, off)) continue;
            core::DebugBreakpointSpec spec;
            spec.handler_id = hid;
            spec.stmt_offset = off;
            for (const auto& cb : app.debug_cond_bps) {
                if (cb.enabled && cb.handler_id == hid && cb.stmt_offset == off) {
                    spec.condition_utf8 = cb.expr;
                    spec.skip_count = cb.skip_count;
                    break;
                }
            }
            out_bps.push_back(std::move(spec));
        }
    }
}


// 两种调试后端均在提交编辑器内容后从同一份工程读取断点和运行到光标的位置。
static core::DebugStartOptions prepare_source_debug(IdeApp& app) {
    core::DebugStartOptions opts;
    opts.source_path_utf8 = app.project_doc.path_utf8;
    auto& target = app.debug_target;
    opts.break_at_entry = target.break_at_entry;
    collect_all_ide_breakpoints(app, opts.initial_breakpoints);
    if (target.rtc_handler) {
        target.rtc_keep_bp = std::any_of(opts.initial_breakpoints.begin(), opts.initial_breakpoints.end(),
            [&](const auto& bp) { return bp.handler_id == target.rtc_handler && bp.stmt_offset == target.rtc_source; });
        if (!target.rtc_keep_bp)
            opts.initial_breakpoints.push_back({target.rtc_handler, target.rtc_source, {}, 0});
    }
    return opts;
}

static uint32_t check_debug_binding(IdeApp& app, uint32_t handler, uint32_t offset) {
    const auto mapped = app.debug_session.resolve_source_point(handler, offset);
    if (mapped == offset) return mapped;
    const auto* h = app.project_doc.raw.program.FindHandler(handler);
    alg_widget editor = 0;
    const auto row = resolve_source_to_code_row(app, handler, offset, editor, false);
    std::string where = h ? h->name : std::to_string(handler);
    if (row >= 0) where += " 第 " + std::to_string(row + 1) + " 行";
    if (mapped == 0xFFFFFFFFu) {
        log_out(app, ALG_CONSOLE_WARN, where + " 无对应可执行语句，已跳过该断点");
    } else {
        const auto next = resolve_source_to_code_row(app, handler, mapped, editor, false);
        log_out(app, ALG_CONSOLE_WARN, where + " 的断点已顺延至" +
            (next >= 0 ? "第 " + std::to_string(next + 1) + " 行" : "下一条可执行语句"));
    }
    return mapped;
}

static void check_initial_breakpoints(IdeApp& app, const core::DebugStartOptions& opts) {
    auto& target = app.debug_target;
    for (const auto& bp : opts.initial_breakpoints) {
        const auto mapped = check_debug_binding(app, bp.handler_id, bp.stmt_offset);
        if (target.rtc_handler == bp.handler_id && target.rtc_source == bp.stmt_offset) {
            if (mapped == 0xFFFFFFFFu) target = {};
            else target.rtc_source = mapped;
        }
    }
}

bool start_android_source_debug(IdeApp& app, core::BuildRequest& req, std::string& error) {
    const auto opts = prepare_source_debug(app);
    if (!app.debug_session.start_remote(opts, app.project_doc.raw, req.source_debug_port,
                                        req.source_debug_token, error)) return false;
    check_initial_breakpoints(app, opts);
    return true;
}

static void sync_thread_selector(IdeApp& app) {
    if (!app.stk_thread) return;
    const bool paused = app.debug_session.is_paused();
    int32_t index = -1;
    for (size_t i = 0; i < app.debug_threads.size(); ++i)
        if (app.debug_threads[i].tid == app.debug_view_tid) index = static_cast<int32_t>(i);
    algui_combo_box_set_selected(app.stk_thread, index);
    alg_widget_set_enabled(app.stk_thread, paused && app.debug_threads.size() > 1);
    alg_widget_set_enabled(app.stk_back, paused && !app.debug_frames.empty());
    std::string hint = "暂停后可查看调用栈";
    if (paused && !app.debug_threads.empty()) {
        hint = std::to_string(app.debug_threads.size()) + " 个线程";
        if (app.viewing_other_thread())
            hint += "  ·  只读，F8 单步线程 " + std::to_string(app.debug_stop_tid);
    }
    alg_widget_set_text(app.stk_hint, hint.c_str());
}

void select_debug_thread(IdeApp& app, uint32_t tid) {
    if (tid == app.debug_view_tid) return;
    if (app.debug_session.is_paused()) {
        std::string error;
        if (app.debug_session.select_thread(tid, error)) {
            // 收到 Stack 快照后再切换源码和变量。
            alg_widget_set_enabled(app.stk_thread, false);
            return;
        }
        show_ide_toast(app, error, 2);
    }
    sync_thread_selector(app);
}

void refresh_debug_stack_panel(IdeApp& app) {
    app.debug_view_frame = 0;
    app.debug_thread_labels.clear();
    for (const auto& t : app.debug_threads) {
        auto name = std::to_string(t.tid);
        if (!t.frames) {
            name += "  ·  未暂停";
        } else {
            name += t.tid == app.debug_stop_tid ? "  ·  暂停点" : "  ·  只读";
            if (!t.handler_name.empty()) name += "  ·  " + t.handler_name;
            name += "  ·  " + std::to_string(t.frames) + " 层";
        }
        app.debug_thread_labels.push_back(std::move(name));
    }
    const auto model = make_string_vec_model(&app.debug_thread_labels);
    algui_combo_box_set_model(app.stk_thread, &model);
    sync_thread_selector(app);
    if (!app.stk_list) return;
    algui::ListView lv(app.stk_list);
    lv.clear_rows();
    for (size_t i = 0; i < app.debug_frames.size(); ++i) {
        const auto& f = app.debug_frames[i];
        const auto idx_s = i == 0 && !app.viewing_other_thread() ? "#0 暂停" : "#" + std::to_string(i);
        std::string sub_s = f.handler_name.empty() ? ("子程序_" + std::to_string(f.handler_id & 0xFFFFu)) : f.handler_name;
        if (!f.assembly_name.empty()) sub_s += " (" + f.assembly_name + ")";
        char loc_buf[64]{};
        if (f.stmt_index >= 0) {
            std::snprintf(loc_buf, sizeof(loc_buf), "语句 #%d (+0x%X)",
                          f.stmt_index + 1, static_cast<unsigned>(f.stmt_offset));
        } else if (f.stmt_offset != 0xFFFFFFFFu) {
            std::snprintf(loc_buf, sizeof(loc_buf), "+0x%X", static_cast<unsigned>(f.stmt_offset));
        } else if (f.frame_ebp > 0xFFFFFFFFull) {
            std::snprintf(loc_buf, sizeof(loc_buf), "RBP=0x%016llX", static_cast<unsigned long long>(f.frame_ebp));
        } else {
            std::snprintf(loc_buf, sizeof(loc_buf), "EBP=0x%08X", static_cast<unsigned>(f.frame_ebp));
        }
        const char* cols[3] = {idx_s.c_str(), sub_s.c_str(), loc_buf};
        lv.add_row(cols, 3);
    }
    if (!app.debug_frames.empty()) algui_list_view_set_selected(app.stk_list, 0);
}


static void clear_debug_stack(IdeApp& app) {
    app.hover_tip.hide();
    app.debug_frames.clear();
    app.debug_threads.clear();
    app.debug_stop_tid = app.debug_view_tid = 0;
    refresh_debug_stack_panel(app);
}

std::string debug_frame_label(const IdeApp& app) {
    if (app.debug_view_frame >= app.debug_frames.size()) return {};
    const auto& frame = app.debug_frames[app.debug_view_frame];
    std::string label;
    if (app.debug_threads.size() > 1)
        label = "线程 " + std::to_string(app.debug_view_tid) + "  ·  ";
    label += "#" + std::to_string(app.debug_view_frame) + " " + frame.handler_name;
    if (app.viewing_other_thread()) return label + "（只读）";
    return label + (app.debug_view_frame ? "（调用方）" : "（暂停）");
}

static void locate_view_frame(IdeApp& app) {
    if (app.debug_view_frame >= app.debug_frames.size()) return;
    const auto& frame = app.debug_frames[app.debug_view_frame];
    const bool keep_focus = app.stk_list && alg_window_focused_widget(app.window) == app.stk_list;
    // 浏览调用方只移动光标，暂停箭头、单步和继续始终属于栈顶。
    if (frame.handler_id && frame.stmt_offset != 0xFFFFFFFFu)
        locate_debug_source(app, frame.handler_id, frame.stmt_offset, false);
    if (keep_focus) alg_widget_set_focus(app.stk_list);
    auto status = "查看 " + debug_frame_label(app);
    if (app.viewing_other_thread())
        status += "  ·  F8 单步线程 " + std::to_string(app.debug_stop_tid) + "  ·  Ctrl+. 返回暂停处";
    else if (app.debug_view_frame)
        status += "  ·  暂停在 #0 " + app.debug_frames.front().handler_name + "  ·  Ctrl+. 返回暂停处";
    sync_status_and_title(app, status.c_str());
}

void select_debug_frame(IdeApp& app, uint32_t index) {
    if (index >= app.debug_frames.size()) return;
    if (app.debug_session.is_paused()) {
        if (index == app.debug_view_frame) return locate_view_frame(app);
        std::string error;
        if (app.debug_session.select_frame(index, error)) return;
        show_ide_toast(app, error, 2);
    }
    if (app.stk_list) algui_list_view_set_selected(app.stk_list, static_cast<int32_t>(app.debug_view_frame));
}

namespace {
const core::DebugVariableSnapshot* debug_row(const IdeApp& app, int32_t row) {
    return row >= 0 && static_cast<size_t>(row) < app.debug_variables.size()
        ? &app.debug_variables[static_cast<size_t>(row)] : nullptr;
}

void sync_variable_actions(IdeApp& app) {
    const auto* v = debug_row(app, algui_list_view_selected(app.var_list));
    const bool paused = app.debug_session.is_paused();
    const bool branch = v && v->expandable;
    const bool editable = !app.viewing_other_thread() && v && v->editable;
    alg_widget_set_enabled(app.var_action, paused && (branch || editable));
    alg_widget_set_text(app.var_action, branch ? (v->expanded ? "收起" : "展开") : "修改值…");
    alg_widget_set_enabled(app.var_watch, paused && v && v->readable && !branch);
    std::string path = "程序暂停时可查看变量";
    if (paused) {
        path = debug_frame_label(app);
        if (!path.empty()) path += "  ·  ";
        if (v) {
            path += v->name;
            if (!branch && !editable && !app.viewing_other_thread()) path += "（只读）";
        } else {
            path += app.viewing_other_thread() ? "单击箭头展开成员" : "单击箭头展开成员，双击变量修改值";
        }
    }
    alg_widget_set_text(app.var_path, path.c_str());
}

void activate_variable(IdeApp& app, int32_t row) {
    const auto* v = debug_row(app, row);
    if (!v || !app.debug_session.is_paused()) return;
    if (v->expandable) {
        std::string error;
        if (!app.debug_session.expand_variable(*v, !v->expanded, error))
            show_ide_toast(app, error, 2);
    } else if (v->editable && !app.viewing_other_thread()) {
        const bool text = v->type_id == edk::abi::sdt_text;
        const auto label = v->name + "  ·  " + v->type_name + (text ? "（无需引号，Shift+Enter 换行）" : "");
        const auto title = "修改变量值  ·  " + debug_frame_label(app);
        // 始终提交打开对话框时的快照，切换调用层或单步后不能改到同名变量。
        open_ide_text_input_dialog(app, title.c_str(), label.c_str(), text ? v->text_value : v->value_text,
            [&app, snapshot = *v, text](const std::string& value) {
                if (value == (text ? snapshot.text_value : snapshot.value_text)) return;
                std::string error;
                if (!app.debug_session.set_variable(snapshot, value, error))
                    show_ide_toast(app, error, 2);
            }, true, app.window, /*multiline=*/text, /*variable_tools=*/true);
    } else {
        show_ide_toast(app, "当前变量只读", 0);
    }
}

bool hit_variable_arrow(const IdeApp& app, int32_t row) {
    const auto* v = debug_row(app, row);
    if (!v || !v->expandable) return false;
    alg_rect cell{};
    float x = 0.0f, y = 0.0f;
    if (!algui_list_view_cell_rect(app.var_list, row, 0, &cell) ||
        !alg_window_pointer_pos(app.window, &x, &y)) return false;
    const float marker = cell.x + algui_list_view_row_indent(app.var_list, row);
    return y >= cell.y && y < cell.y + cell.h && x >= marker && x < marker + 16.0f;
}
} // namespace

void setup_debug_variables_panel(IdeApp& app, algui::DeclDoc& panel) {
    app.var_list = panel.find("var_list");
    app.var_action = panel.find("var_action");
    app.var_watch = panel.find("var_watch");
    app.var_path = panel.find("var_path");
    if (!app.var_list) return;
    alg_list_column columns[]{
        {"名称",   212.0f, 88.0f,  ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        {"当前值", 0.0f,   140.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        {"类型",   112.0f, 76.0f,  ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        {"作用域", 84.0f,  64.0f,  ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
    };
    algui::ListView(app.var_list).column_defs(columns, 4);
    panel.on_command([&app](alg_widget, std::string_view cmd, std::string_view) {
        const int32_t row = algui_list_view_selected(app.var_list);
        if (cmd == "var.action") activate_variable(app, row);
        if (cmd == "var.watch") {
            if (const auto* v = debug_row(app, row)) add_debug_watch_expr(app, v->name);
        }
    });
    algui_list_view_on_select(app.var_list, [](alg_widget, int32_t, void* u) {
        sync_variable_actions(*static_cast<IdeApp*>(u));
    }, &app);
    alg_widget_on_click(app.var_list, [](alg_widget list, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        const int32_t row = algui_list_view_selected(list);
        if (hit_variable_arrow(a, row)) activate_variable(a, row);
    }, &app);
    algui_list_view_on_activate(app.var_list, [](alg_widget, int32_t row, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (!hit_variable_arrow(a, row)) activate_variable(a, row);
    }, &app);
    alg_widget_on_key(app.var_list, [](alg_widget list, int32_t key, int32_t shift,
                                       int32_t ctrl, int32_t alt, void* u) -> int32_t {
        if (shift || ctrl || alt) return 0;
        auto& a = *static_cast<IdeApp*>(u);
        const int32_t row = algui_list_view_selected(list);
        const auto* v = debug_row(a, row);
        if (!v) return 0;
        if (key == ALG_KEY_ENTER || (v->expandable && key == (v->expanded ? ALG_KEY_LEFT : ALG_KEY_RIGHT))) {
            activate_variable(a, row);
            return 1;
        }
        return 0;
    }, &app);
    sync_variable_actions(app);
}

void refresh_debug_variables_panel(IdeApp& app, const core::DebugVariableSnapshot* selected) {
    if (!app.var_list) return;
    const float y = algui_list_view_scroll(app.var_list);
    const float x = algui_list_view_scroll_x(app.var_list);
    algui::ListView lv(app.var_list);
    lv.clear_rows();
    int32_t restore = -1;
    for (const auto& v : app.debug_variables) {
        const char* scope =
            (v.group == 1u) ? "参数" :
            (v.group == 2u) ? (v.is_static ? "静态局部" : "局部变量") :
            (v.group == 3u) ? "程序集变量" :
            (v.group == 4u) ? "全局变量" : "其他";
        const auto name = (v.expandable ? (v.expanded ? "▾ " : "▸ ") : "   ") +
                          (v.display_name.empty() ? v.name : v.display_name);
        const char* cols[] = {name.c_str(), v.value_text.c_str(), v.type_name.c_str(), scope};
        const auto row = lv.add_row(cols, 4);
        if (v.depth) algui_list_view_set_row_depth(app.var_list, row, static_cast<int32_t>(v.depth));
        if (selected && selected->group == v.group && selected->name == v.name &&
            selected->handler_id == v.handler_id && selected->depth == v.depth &&
            selected->display_name == v.display_name) restore = row;
    }
    if (restore >= 0) {
        lv.set_selected(restore);
        algui_list_view_set_scroll(app.var_list, y);
        algui_list_view_set_scroll_x(app.var_list, x);
    }
    sync_variable_actions(app);
}


void refresh_debug_watches_panel(IdeApp& app) {
    if (app.wat_summary_lbl) {
        const std::string sum = "监视表达式: " + std::to_string(app.debug_watches.size()) + " 项" +
                                (app.debug_session.is_paused() ? "  ·  " + debug_frame_label(app) :
                                 app.debug_session.is_active() ? " (目标运行中)" : "");
        alg_widget_set_text(app.wat_summary_lbl, sum.c_str());
    }
    if (!app.wat_list) return;
    algui::ListView lv(app.wat_list);
    lv.clear_rows();
    const bool paused = app.debug_session.is_paused();
    for (const auto& w : app.debug_watches) {
        std::string val_s = paused ? "" : "(未暂停)";
        std::string typ_s = "";
        if (paused) {
            const auto r = core::evaluate_debug_expression(w.expr, app.debug_variables, app.debug_session.selected_handler());
            if (r.ok) {
                val_s = r.value_text;
                typ_s = r.type_name;
            } else {
                val_s = "<" + r.error + ">";
            }
        }
        const char* cols[3] = {w.expr.c_str(), val_s.c_str(), typ_s.c_str()};
        lv.add_row(cols, 3);
    }
}


void add_debug_watch_expr(IdeApp& app, const std::string& expr_utf8) {
    std::string trimmed = expr_utf8;
    while (!trimmed.empty() && (trimmed.front() == ' ' || trimmed.front() == '\t')) trimmed.erase(trimmed.begin());
    while (!trimmed.empty() && (trimmed.back() == ' ' || trimmed.back() == '\t')) trimmed.pop_back();
    if (trimmed.empty()) return;
    for (const auto& w : app.debug_watches) {
        if (w.expr == trimmed) {
            refresh_debug_watches_panel(app);
            if (app.dock && app.slot_wat) {
                algui::DockPane(app.dock).set_pane_visible(app.slot_wat, true).select(app.slot_wat);
            }
            return;
        }
    }
    std::string sub_nm;
    if (const auto handler = app.debug_session.selected_handler(); app.has_loaded_project && handler != 0u) {
        if (const auto* h = app.project_doc.raw.program.FindHandler(handler)) sub_nm = h->name;
    }
    app.debug_watches.push_back({trimmed, sub_nm});
    refresh_debug_watches_panel(app);
    if (app.dock && app.slot_wat) {
        algui::DockPane(app.dock).set_pane_visible(app.slot_wat, true).select(app.slot_wat);
    }
    log_out(app, ALG_CONSOLE_INFO, "已加入监视表: " + trimmed);
}


std::string suggest_debug_expr_seed(const IdeApp& app) {
    if (alg_widget ce = app.active_code_editor()) {
        int32_t r = -1, c = -1;
        if (algui_code_editor_active_cell(ce, &r, &c) && r >= 0) {
            const int32_t dk = algui_code_editor_row_decl_kind(ce, r);
            if (dk == ALGUI_CODE_DECL_PARAM || dk == ALGUI_CODE_DECL_LOCAL ||
                dk == ALGUI_CODE_DECL_ASSEMBLY_VAR || dk == ALGUI_CODE_DECL_GLOBAL) {
                if (const char* nm = algui_code_editor_cell_text(ce, r, 0); nm && nm[0]) return nm;
            }
        }
    }
    if (!app.debug_variables.empty()) return app.debug_variables.front().name;
    return "标题文本";
}


bool evaluate_live_debug_expr(const IdeApp& app, const std::string& expr_utf8,
                              std::string& out_type, std::string& out_value) {
    if (expr_utf8.empty()) {
        out_type.clear();
        out_value = "请输入变量名或表达式。";
        return false;
    }
    if (app.debug_session.is_paused()) {
        const auto res = core::evaluate_debug_expression(expr_utf8, app.debug_variables, app.debug_session.selected_handler());
        if (res.ok) {
            out_type = res.type_name;
            out_value = res.value_text;
            return true;
        }
        out_type = "求值失败";
        out_value = res.error;
        return false;
    }
    // 未暂停时也支持纯字面量常量表达式求值（方便无调试会话下校验语法）
    const auto res = core::evaluate_debug_expression(expr_utf8, {}, 0u);
    if (res.ok) {
        out_type = res.type_name + " (静态常量)";
        out_value = res.value_text;
        return true;
    }
    out_type = "未暂停";
    out_value = app.debug_session.is_active()
        ? "被调试程序正在运行中，命中源码断点后即可读取实时变量值。"
        : "当前没有暂停在源码位置（请设断点并按 F5 启动调试）。";
    return false;
}


bool query_cond_breakpoint_for_active_row(IdeApp& app, std::string& out_expr,
                                          int32_t& out_skip, bool& out_enabled) {
    out_expr.clear();
    out_skip = 0;
    out_enabled = true;
    alg_widget ed = app.active_code_editor();
    if (!ed) return false;
    int32_t r = -1, c = 0;
    algui_code_editor_active_cell(ed, &r, &c);
    uint32_t hid = 0u, off = 0u;
    if (!resolve_code_row_to_source(app, ed, r, hid, off)) return false;
    for (const auto& cb : app.debug_cond_bps) {
        if (cb.handler_id == hid && cb.stmt_offset == off) {
            out_expr = cb.expr;
            out_skip = cb.skip_count;
            out_enabled = cb.enabled;
            return true;
        }
    }
    return false;
}


void save_cond_breakpoint_for_active_row(IdeApp& app, const std::string& expr_utf8,
                                         int32_t skip_count, bool enabled) {
    alg_widget ed = app.active_code_editor();
    if (!ed) return;
    int32_t r = -1, c = 0;
    algui_code_editor_active_cell(ed, &r, &c);
    const int32_t rc = algui_code_editor_row_count(ed);
    if (r < 0 || r >= rc) return;

    // 确保该行已挂断点标记
    const uint32_t fl = algui_code_editor_row_flags(ed, r);
    if ((fl & ALGUI_CODE_ROW_BREAKPOINT) == 0u) {
        algui_code_editor_set_row_flags(ed, r, fl | ALGUI_CODE_ROW_BREAKPOINT);
    }

    uint32_t hid = 0u, off = 0u;
    if (resolve_code_row_to_source(app, ed, r, hid, off)) {
        bool updated = false;
        for (auto& cb : app.debug_cond_bps) {
            if (cb.handler_id == hid && cb.stmt_offset == off) {
                cb.expr = expr_utf8;
                cb.skip_count = std::max<int32_t>(0, skip_count);
                cb.enabled = enabled;
                updated = true;
                break;
            }
        }
        if (!updated) {
            app.debug_cond_bps.push_back({hid, off, expr_utf8, std::max<int32_t>(0, skip_count), enabled});
        }
        if (app.debug_session.is_active()) {
            sync_live_breakpoint_for_row(app, ed, r, true);
            if (enabled) {
                app.debug_session.set_breakpoint_condition(hid, off, expr_utf8, std::max<int32_t>(0, skip_count));
            } else {
                app.debug_session.remove_breakpoint_condition(hid, off);
            }
        }
    }
    log_out(app, ALG_CONSOLE_INFO,
            "条件断点已保存（第 " + std::to_string(r + 1) + " 行）：条件=(" + expr_utf8 +
            ")，跳过次数=" + std::to_string(std::max<int32_t>(0, skip_count)) +
            (enabled ? " [启用]" : " [禁用]"));
}


void sync_live_breakpoint_for_row(IdeApp& app, alg_widget ed, int32_t row, bool enabled) {
    if (!app.debug_session.is_active()) return;
    uint32_t hid = 0u, off = 0u;
    if (!resolve_code_row_to_source(app, ed, row, hid, off)) return;
    if (enabled && check_debug_binding(app, hid, off) == 0xFFFFFFFFu) return;
    if (!app.debug_session.bind_breakpoint(hid, off, enabled) && enabled) {
        log_out(app, ALG_CONSOLE_WARN, "该行暂无可执行机器码映射，无法实时安装断点");
    }
}


// 调试器的行号和组件 ID 绑定到启动时的工程快照。暂停和单步期间仍保持只读。
void set_debug_readonly(IdeApp& app, bool locked) {
    if (app.debug_readonly == locked) return;
    app.debug_readonly = locked;
    if (locked) {
        app.intellisense.hide();
        app.sig_help.hide();
        app.hover_tip.hide();
        disarm_toolbox_tool(app, true);
        if (app.prop_grid) algui_prop_grid_cancel_edit(app.prop_grid);
    }
    for (const auto& tab : app.doc_list) {
        if (tab.editor) algui_code_editor_set_readonly(tab.editor, locked || app.safe_view_only);
        if (tab.canvas) {
            auto* st = static_cast<DesignerCanvasState*>(alg_widget_user_data(tab.canvas));
            if (locked && st && st->magic == kDesignerMagic) {
                st->drag_handle = -1;
                st->drag_active = false;
                st->drag_preview_rects.clear();
                st->drag_group_start.clear();
            }
            alg_widget_invalidate(tab.canvas);
        }
    }
    if (app.code_editor) algui_code_editor_set_readonly(app.code_editor, locked || app.safe_view_only);
    if (app.tb_list) alg_widget_set_enabled(app.tb_list, !locked);
    for (const auto& [menu, id] : app.edit_menu_items) {
        const int flags = algui_menu_item_flags(menu, id);
        algui_menu_set_item_flags(menu, id, locked ? flags | ALGUI_MENU_ITEM_DISABLED
                                                   : flags & ~ALGUI_MENU_ITEM_DISABLED);
    }
    if (app.fne_host.core_loaded()) {
        populate_fne_property_grid(app, app.selected_live_unit);
    } else if (app.prop_grid) {
        alg_widget_set_enabled(app.prop_grid, !locked);
    }
    sync_toolbar_state(app);
}

bool launch_debug_session(IdeApp& app, const core::DebugStartOptions& opts, std::string& error) {
    if (!app.debug_session.start(opts, error)) return false;
    reset_debug_telemetry(app, app.debug_session.process_id(), true);
    poll_debug_telemetry(app, 500.0f);
    set_debug_readonly(app, true);
    arm_debug_ticker(app);
    return true;
}

void arm_debug_ticker(IdeApp& app) {
    if (!app.debug_ticker) return;
    app.debug_ticker_armed = true;
    alg_widget_request_frame(app.debug_ticker, 30.0f);
}


void poll_debug_session_events(IdeApp& app) {
    // 应用启动时的断点可能先于 ADB 启动确认到达。
    const bool android = app.android_build.active();
    if (android) poll_android_build(app);
    std::vector<core::DebugEvent> evs;
    app.debug_session.poll_events(evs);
    if (!android && app.debug_readonly && !app.debug_session.is_active() && !app.run_session.is_alive()) {
        (void)app.run_session.stop(); // 进程已结束，释放句柄和本次调试的临时文件。
        set_debug_readonly(app, false);
        sync_status_and_title(app, "调试结束");
    }

    for (auto& ev : evs) {
        switch (ev.kind) {
            case core::DebugEvent::Kind::Output:
                log_out(app, ev.is_error ? ALG_CONSOLE_ERROR : ALG_CONSOLE_INFO, ev.text);
                if (ev.runtime_error && app.debug_exec_handler) {
                    app.debug_err_handler = app.debug_exec_handler;
                    app.debug_err_source = app.debug_exec_source;
                }
                break;
            case core::DebugEvent::Kind::ProgramOutput: {
                // 一行一条日志；调试输出可能包含多行文本，拆开分别输出便于选择与滚动。
                size_t pos = 0;
                const std::string& t = ev.text;
                while (pos <= t.size()) {
                    const size_t nl = t.find('\n', pos);
                    const size_t end = nl == std::string::npos ? t.size() : nl;
                    std::string line = t.substr(pos, end - pos);
                    if (!line.empty() && line.back() == '\r') line.pop_back();
                    log_out(app, ALG_CONSOLE_NORMAL, line);
                    if (nl == std::string::npos) break;
                    pos = nl + 1;
                }
                break;
            }
            case core::DebugEvent::Kind::Stack: {
                const bool switched = app.debug_view_tid && app.debug_view_tid != ev.selected_tid;
                app.debug_stop_tid = ev.stopped_tid;
                app.debug_view_tid = ev.selected_tid;
                app.debug_threads = std::move(ev.threads);
                app.debug_frames = std::move(ev.frames);
                refresh_debug_stack_panel(app);
                if (switched && app.debug_session.is_paused()) {
                    app.hover_tip.hide();
                    algui_list_view_set_selected(app.var_list, -1);
                    locate_view_frame(app);
                }
                break;
            }
            case core::DebugEvent::Kind::Variables: {
                const bool switched = ev.frame_index != app.debug_view_frame;
                const auto* selected = switched ? nullptr : debug_row(app, algui_list_view_selected(app.var_list));
                app.debug_view_frame = ev.frame_index;
                if (app.stk_list && (switched || ev.is_error)) {
                    const auto row = static_cast<int32_t>(ev.frame_index);
                    algui_list_view_set_selected(app.stk_list, row);
                    algui_list_view_scroll_to_row(app.stk_list, row);
                }
                if (switched && app.debug_session.is_paused()) {
                    app.hover_tip.hide();
                    locate_view_frame(app);
                }
                app.debug_variables.swap(ev.variables);
                refresh_debug_variables_panel(app, selected);
                refresh_debug_watches_panel(app);
                if (ev.is_error) {
                    sync_thread_selector(app);
                    log_out(app, ALG_CONSOLE_ERROR, ev.text);
                    show_ide_toast(app, ev.text, 2);
                }
                break;
            }
            case core::DebugEvent::Kind::Locate:
                if (ev.handler_id != 0u) {
                    // 若刚命中「执行到光标处」临时断点，且原行无持久断点，则自动撤销临时断点
                    if (app.debug_target.rtc_handler == ev.handler_id && app.debug_target.rtc_source == ev.stmt_offset) {
                        if (!app.debug_target.rtc_keep_bp) {
                            (void)app.debug_session.bind_breakpoint(app.debug_target.rtc_handler, app.debug_target.rtc_source, false);
                        }
                        app.debug_target = {};
                    }
                    (void)locate_debug_source(app, ev.handler_id, ev.stmt_offset, true);
                    std::string sub_nm;
                    if (app.has_loaded_project) {
                        if (const auto* h = app.project_doc.raw.program.FindHandler(ev.handler_id)) sub_nm = h->name;
                    }
                    if (app.debug_threads.size() > 1)
                        sub_nm = "线程 " + std::to_string(app.debug_stop_tid) + "  ·  " + sub_nm;
                    sync_status_and_title(app, ("调试暂停: " + (sub_nm.empty() ? "源码断点" : sub_nm) +
                                                " (F5 继续 / F8 单步 / Shift+F8 步入 / Ctrl+F5 终止)").c_str());
                } else {
                    clear_all_exec_markers(app);
                    app.debug_exec_handler = 0u;
                    app.debug_exec_source = 0u;
                }
                break;
            case core::DebugEvent::Kind::State:
                if (ev.finished) {
                    clear_all_exec_markers(app);
                    app.debug_exec_handler = 0u;
                    app.debug_exec_source = 0u;
                    app.debug_target = {};
                    clear_debug_stack(app);
                    app.debug_variables.clear();
                    refresh_debug_variables_panel(app);
                    refresh_debug_watches_panel(app);
                    finish_debug_telemetry_session(app);
                    if (!android && effective_build_arch(app) != core::BuildArch::LinuxX64)
                        sync_status_and_title(app, ("调试结束 (退出码 " + std::to_string(ev.exit_code) + ")").c_str());
                } else if (ev.paused) {
                    app.debug_telemetry.paused = true;
                    sync_variable_actions(app);
                    refresh_debug_watches_panel(app);
                    refresh_debug_telemetry_panel(app);
                } else if (ev.active) {
                    if (!app.debug_frames.empty() || !app.debug_threads.empty()) clear_debug_stack(app);
                    app.debug_telemetry.paused = false;
                    sync_variable_actions(app);
                    if (app.debug_telemetry.target_pid == 0u) {
                        app.debug_telemetry.target_pid = app.debug_session.process_id();
                    }
                    refresh_debug_watches_panel(app);
                    refresh_debug_telemetry_panel(app);
                    sync_status_and_title(app, "调试运行中 (Ctrl+F5 终止)");
                }
                break;
        }
    }
}


std::vector<std::string> split_debug_command_args(std::string_view cmd_utf8) {
    std::vector<std::string> out;
    size_t i = 0;
    const size_t n = cmd_utf8.size();
    auto is_ws = [](char c) {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n';
    };
    while (i < n) {
        while (i < n && is_ws(cmd_utf8[i])) ++i;
        if (i >= n) break;
        std::string cur;
        bool in_quotes = false;
        bool saw_token = false;
        while (i < n) {
            const char c = cmd_utf8[i];
            if (!in_quotes && is_ws(c)) break;
            saw_token = true;
            if (c == '\\') {
                size_t bs = 0;
                while (i < n && cmd_utf8[i] == '\\') {
                    ++bs;
                    ++i;
                }
                if (i < n && cmd_utf8[i] == '"') {
                    cur.append(bs / 2u, '\\');
                    if ((bs & 1u) != 0u) {
                        cur.push_back('"');
                    } else {
                        in_quotes = !in_quotes;
                    }
                    ++i;
                } else {
                    cur.append(bs, '\\');
                }
            } else if (c == '"') {
                in_quotes = !in_quotes;
                ++i;
            } else {
                cur.push_back(c);
                ++i;
            }
        }
        if (saw_token) out.push_back(std::move(cur));
    }
    return out;
}

// .e-relative data files must resolve from the project directory, including
// while debugging an image staged under debug_out/session-*.
std::string project_working_directory_utf8(const IdeApp& app) {
    if (app.project_doc.path_utf8.empty()) return {};
    std::error_code ec;
    auto project_path = core::utf8_to_fs_path(app.project_doc.path_utf8);
    if (!project_path.is_absolute()) {
        const auto abs_path = std::filesystem::absolute(project_path, ec);
        if (!ec) project_path = abs_path;
        ec.clear();
    }
    if (!project_path.has_parent_path()) return {};
    const auto parent = project_path.parent_path();
    if (!std::filesystem::is_directory(parent, ec) || ec) return {};
    return core::fs_path_to_utf8(parent);
}


static bool launch_built_debug_target(IdeApp& app, const core::BuildResult& res) {
    using CT = eobjparse::sections::CompileTarget;
    const auto tgt = app.project_doc.raw.systemInfo.target;
    if (eobjparse::sections::IsMobileNativeTarget(tgt)) {
        const bool is_harmony = (tgt == CT::HarmonyNativeApp);
        const std::string msg = is_harmony
            ? ("鸿蒙原生编译完成 (实验性)，输出 ArkTS 源码：" + res.output_path_utf8 +
               "（移动原生工程不支持桌面 F5 直接运行，请在 DevEco Studio 中打开并运行）")
            : ("安卓原生编译完成 (实验性)，输出 Kotlin 源码：" + res.output_path_utf8 +
               "（移动原生工程不支持桌面 F5 直接运行，请在 Android Studio 中打开并运行）");
        log_out(app, ALG_CONSOLE_INFO, msg);
        sync_status_and_title(app, (std::string("移动原生编译完成: ") + res.output_path_utf8).c_str());
        return true;
    }
    const std::vector<std::string> debug_args =
        split_debug_command_args(app.project_doc.raw.program.debugCommand);
    if (!debug_args.empty()) {
        log_out(app, ALG_CONSOLE_INFO,
                "调试命令行参数 (" + std::to_string(debug_args.size()) + "): " +
                app.project_doc.raw.program.debugCommand);
    }

    const bool is_console =
        tgt == CT::WindowsConsole ||
        tgt == CT::LinuxConsole ||
        (tgt == CT::WindowsDll && app.project_doc.raw.resource.forms.empty());
    // A running project opens its data files relative to the original .e, not
    // the temporary debug_out/session-* directory that holds the built image.
    const std::string project_working_dir = project_working_directory_utf8(app);
    const std::string working_dir = project_working_dir.empty()
        ? res.stage_dir_utf8 : project_working_dir;

    if (effective_build_arch(app) == core::BuildArch::LinuxX64) {
        auto opts = prepare_source_debug(app);
        opts.linux_target = true;
        std::string error, token;
        uint16_t port = 0;
        std::vector<std::string> args;
#ifdef _WIN32
        wchar_t system_dir[MAX_PATH]{};
        const auto size = GetSystemDirectoryW(system_dir, MAX_PATH);
        if (!size || size >= MAX_PATH) error = "无法定位 WSL 启动程序。";
        const auto launcher = core::fs_path_to_utf8(std::filesystem::path(system_dir) / L"wsl.exe");
        args = {"--cd", res.stage_dir_utf8, "--exec", "/usr/bin/env"};
#else
        const std::string launcher = "/usr/bin/env";
        std::error_code ec;
        std::filesystem::permissions(core::utf8_to_fs_path(res.output_path_utf8),
            std::filesystem::perms::owner_exec, std::filesystem::perm_options::add, ec);
        if (ec) error = "无法设置 Linux 程序的执行权限。";
#endif
        if (error.empty() && app.debug_session.start_remote(opts, app.project_doc.raw, port, token, error)) {
            const auto image = core::fs_path_to_utf8(core::utf8_to_fs_path(res.output_path_utf8).filename());
            args.insert(args.end(), {"OE_DEBUG_TOKEN=" + token, "OE_DEBUG_PORT=" + std::to_string(port), "./" + image});
            args.insert(args.end(), debug_args.begin(), debug_args.end());
            if (app.run_session.start(launcher, res.stage_dir_utf8, is_console, res.stage_dir_utf8, error, args)) {
                check_initial_breakpoints(app, opts);
                set_debug_readonly(app, true);
                arm_debug_ticker(app);
                sync_status_and_title(app, "正在连接 Linux 源码调试器…");
                return true;
            }
            app.debug_session.stop();
        }
        std::error_code ignored;
        std::filesystem::remove_all(core::utf8_to_fs_path(res.stage_dir_utf8), ignored);
        log_out(app, ALG_CONSOLE_ERROR, "启动 Linux 源码调试失败：" + error);
        sync_status_and_title(app, "Linux 调试启动失败");
        return false;
    }

    // 存在 easycl --debug 生成的 .debug.bin 时，启动完整源码级交互调试会话
#ifdef _WIN32
    if (!res.debug_payload_path_utf8.empty()) {
        auto opts = prepare_source_debug(app);
        opts.snapshot_path_utf8 = res.snapshot_path_utf8;
        opts.executable_utf8 = res.output_path_utf8;
        opts.working_dir_utf8 = working_dir;
        opts.payload_path_utf8 = res.debug_payload_path_utf8;
        opts.stage_dir_to_cleanup = res.stage_dir_utf8;
        opts.new_console = is_console;
        opts.args_utf8 = debug_args;

        std::string dbg_err;
        if (!launch_debug_session(app, opts, dbg_err)) {
            log_out(app, ALG_CONSOLE_ERROR, "启动源码调试器失败: " + dbg_err);
            sync_status_and_title(app, ("调试启动失败: " + dbg_err).c_str());
            return false;
        }
        check_initial_breakpoints(app, opts);
        log_out(app, ALG_CONSOLE_INFO,
                "已启动源码调试会话 (PID=" + std::to_string(app.debug_session.process_id()) +
                ", 断点=" + std::to_string(opts.initial_breakpoints.size()) + "): " + res.output_path_utf8);
        sync_status_and_title(app, "调试运行中 (Ctrl+F5 终止)");
        return true;
    }
#endif
    std::string run_err;
    if (!app.run_session.start(res.output_path_utf8, working_dir, is_console,
                               res.stage_dir_utf8, run_err, debug_args)) {
        log_out(app, ALG_CONSOLE_ERROR, "启动调试目标失败: " + run_err);
        sync_status_and_title(app, ("启动失败: " + run_err).c_str());
        return false;
    }
    set_debug_readonly(app, true);
    arm_debug_ticker(app);
    log_out(app, ALG_CONSOLE_INFO, "正在运行目标程序: " + res.output_path_utf8);
    sync_status_and_title(app, ("运行中: " + res.output_path_utf8).c_str());
    return true;
}


bool start_debug_session_internal(IdeApp& app, bool break_at_entry,
                                  uint32_t rtc_handler, uint32_t rtc_source) {
    if (app.android_build.active()) {
        sync_status_and_title(app, "Android 任务运行中，按 Ctrl+F5 停止");
        return false;
    }
    if (is_desktop_build_active(app)) {
        log_out(app, ALG_CONSOLE_WARN, "正在编译工程，请等待当前编译完成。");
        return false;
    }
    (void)app.debug_session.stop();
    (void)app.run_session.stop();
    set_debug_readonly(app, false);
    if (app.general_settings.auto_clear_output_on_debug && app.out_console) {
        algui::Console(app.out_console).clear();
    }
    clear_all_exec_markers(app);
    app.debug_err_handler = 0u;
    app.debug_err_source = 0u;
    app.debug_target = {break_at_entry, rtc_handler, rtc_source};

    // F5 可以在单元格或属性编辑框仍有焦点时触发。先提交输入，再生成快照。
    commit_active_input(app);
    using CT = eobjparse::sections::CompileTarget;
    const auto tgt = app.project_doc.raw.systemInfo.target;
    if (tgt == CT::WindowsModule) {
        log_out(app, ALG_CONSOLE_INFO, "易模块调试模式：将通过 Win32 调试载体编译并运行（保留 _临时子程序）。");
    } else if (tgt == CT::WindowsDll) {
        log_out(app, ALG_CONSOLE_INFO, "DLL 调试模式：将通过 Win32 调试载体编译并运行 _启动子程序。");
    }
    const auto project_guid = app.project_doc.raw.program.programGuid;
    const std::string project_path = app.project_doc.path_utf8;
    core::BuildResult res = build_current_project(app, core::BuildMode::Debug, {}, -1,
        [&app, break_at_entry, rtc_handler, rtc_source] {
            (void)start_debug_session_internal(app, break_at_entry, rtc_handler, rtc_source);
        },
        {},
        [&app, project_guid, project_path](const core::BuildResult& build_res) {
            if (!build_res.ok) return;
            if (!app.project_doc.loaded ||
                app.project_doc.raw.program.programGuid != project_guid ||
                app.project_doc.path_utf8 != project_path) {
                return;
            }
            (void)launch_built_debug_target(app, build_res);
        });
    if (res.queued) return true;
    if (!res.ok) return false;
    return launch_built_debug_target(app, res);
}


bool run_current_project(IdeApp& app) {
    if (app.debug_session.is_paused()) {
        if (app.debug_session.resume()) {
            log_out(app, ALG_CONSOLE_INFO, "调试: 继续执行 (F5)");
            sync_status_and_title(app, "调试运行中 (Ctrl+F5 终止)");
            arm_debug_ticker(app);
            return true;
        }
        return false;
    }
    if (app.debug_session.is_active()) {
        sync_status_and_title(app, "调试会话正在运行中（按 Ctrl+F5 终止）");
        return true;
    }
    return start_debug_session_internal(app, false);
}


static bool launch_built_linux_run_target(IdeApp& app, const core::BuildResult& res) {
#ifdef _WIN32
    log_out(app, ALG_CONSOLE_INFO,
            "Linux x64 交叉编译完成（按 F5 可通过 WSL 调试）: " +
            res.output_path_utf8);
    sync_status_and_title(app, ("Linux x64 交叉编译完成: " + res.output_path_utf8).c_str());
    return true;
#else
    std::string run_err;
    const std::vector<std::string> run_args =
        split_debug_command_args(app.project_doc.raw.program.debugCommand);
    if (!run_args.empty()) {
        log_out(app, ALG_CONSOLE_INFO,
                "运行命令行参数 (" + std::to_string(run_args.size()) + "): " +
                app.project_doc.raw.program.debugCommand);
    }
    std::string work_dir = project_working_directory_utf8(app);
    if (work_dir.empty()) {
        work_dir = core::fs_path_to_utf8(core::utf8_to_fs_path(res.output_path_utf8).parent_path());
    }
    if (!app.run_session.start(res.output_path_utf8, work_dir, true, "", run_err, run_args)) {
        log_out(app, ALG_CONSOLE_ERROR, "启动 Linux ELF 目标失败: " + run_err);
        sync_status_and_title(app, ("启动失败: " + run_err).c_str());
        return false;
    }
    log_out(app, ALG_CONSOLE_INFO, "已编译并启动 Linux x64 ELF: " + res.output_path_utf8);
    sync_status_and_title(app, ("运行中: " + res.output_path_utf8).c_str());
    return true;
#endif
}

static bool launch_built_desktop_run_target(IdeApp& app, const core::BuildResult& res) {
    using CT = eobjparse::sections::CompileTarget;
    const auto tgt = app.project_doc.raw.systemInfo.target;
    if (eobjparse::sections::IsMobileNativeTarget(tgt)) {
        log_out(app, ALG_CONSOLE_INFO,
                "移动原生编译完成 (实验性)，输出源码：" + res.output_path_utf8);
        return true;
    }
    if (tgt == CT::WindowsDll || tgt == CT::WindowsModule || tgt == CT::LinuxModule) {
        log_out(app, ALG_CONSOLE_INFO,
                "快速编译完成（非调试编译产物为模块/DLL；如需调试运行请切换「调试」模式或按 F5）: " +
                res.output_path_utf8);
        return true;
    }
    const bool is_console = (tgt == CT::WindowsConsole || tgt == CT::LinuxConsole);
    const std::vector<std::string> run_args =
        split_debug_command_args(app.project_doc.raw.program.debugCommand);
    if (!run_args.empty()) {
        log_out(app, ALG_CONSOLE_INFO,
                "运行命令行参数 (" + std::to_string(run_args.size()) + "): " +
                app.project_doc.raw.program.debugCommand);
    }
    std::string run_err;
    std::string work_dir = project_working_directory_utf8(app);
    if (work_dir.empty())
        work_dir = !res.stage_dir_utf8.empty()
            ? res.stage_dir_utf8
            : core::fs_path_to_utf8(core::utf8_to_fs_path(res.output_path_utf8).parent_path());
    if (!app.run_session.start(res.output_path_utf8, work_dir, is_console, res.stage_dir_utf8, run_err, run_args)) {
        log_out(app, ALG_CONSOLE_ERROR, "启动编译目标失败: " + run_err);
        sync_status_and_title(app, ("启动失败: " + run_err).c_str());
        return false;
    }
    log_out(app, ALG_CONSOLE_INFO, "快速编译并启动目标程序: " + res.output_path_utf8);
    sync_status_and_title(app, ("运行中: " + res.output_path_utf8).c_str());
    return true;
}

bool run_with_build_toolbar(IdeApp& app) {
    if (app.debug_session.is_active()) return run_current_project(app);
    if (is_desktop_build_active(app)) {
        log_out(app, ALG_CONSOLE_WARN, "正在编译工程，请等待当前编译完成。");
        return false;
    }
    const auto resume_run = [&app] { (void)run_with_build_toolbar(app); };
    const core::BuildArch eff_arch = effective_build_arch(app);
    if (core::is_android_arch(eff_arch) || app.android_build.active() ||
        app.build_toolbar_mode == core::BuildMode::Debug) return run_current_project(app);
    const auto project_guid = app.project_doc.raw.program.programGuid;
    const std::string project_path = app.project_doc.path_utf8;
    if (eff_arch == core::BuildArch::LinuxX64) {
        (void)app.debug_session.stop();
        (void)app.run_session.stop();
        set_debug_readonly(app, false);
        const core::BuildResult res = build_current_project(app, core::BuildMode::Static, {}, 2, resume_run, {},
            [&app, project_guid, project_path](const core::BuildResult& build_res) {
                if (!build_res.ok) return;
                if (!app.project_doc.loaded ||
                    app.project_doc.raw.program.programGuid != project_guid ||
                    app.project_doc.path_utf8 != project_path) {
                    return;
                }
                (void)launch_built_linux_run_target(app, build_res);
            });
        if (res.queued) return true;
        if (!res.ok) return false;
        return launch_built_linux_run_target(app, res);
    }
    (void)app.debug_session.stop();
    (void)app.run_session.stop();
    set_debug_readonly(app, false);
    if (app.general_settings.auto_clear_output_on_debug && app.out_console) {
        algui::Console(app.out_console).clear();
    }
    const core::BuildResult res = build_current_project(app, app.build_toolbar_mode, {}, -1, resume_run, {},
        [&app, project_guid, project_path](const core::BuildResult& build_res) {
            if (!build_res.ok) return;
            if (!app.project_doc.loaded ||
                app.project_doc.raw.program.programGuid != project_guid ||
                app.project_doc.path_utf8 != project_path) {
                return;
            }
            (void)launch_built_desktop_run_target(app, build_res);
        });
    if (res.queued) return true;
    if (!res.ok) return false;
    return launch_built_desktop_run_target(app, res);
}


bool compile_with_build_toolbar(IdeApp& app) {
    if (core::is_android_arch(effective_build_arch(app)))
        return build_current_project(app, core::BuildMode::Static).queued;
    if (effective_build_arch(app) == core::BuildArch::LinuxX64) {
        const auto res = build_current_project(app, core::BuildMode::Static, {}, 2);
        return res.ok || res.queued;
    }
    const core::BuildMode mode = (app.build_toolbar_mode == core::BuildMode::Debug)
        ? core::BuildMode::Dynamic : app.build_toolbar_mode;
    const auto res = build_current_project(app, mode);
    return res.ok || res.queued;
}


void stop_running_project(IdeApp& app) {
    if (app.android_build.active()) {
        if (app.android_build.request_stop()) {
            arm_debug_ticker(app);
            sync_status_and_title(app, "正在停止 Android 任务…");
        } else {
            log_out(app, ALG_CONSOLE_ERROR, "无法写入 Android 停止信号，请检查临时目录。");
        }
        return;
    }
    const bool stopped_dbg = app.debug_session.stop();
    const bool stopped_run = app.run_session.stop();
    set_debug_readonly(app, false);
    const bool was_running = stopped_dbg || stopped_run;
    app.debug_ticker_armed = false;
    app.debug_exec_handler = 0u;
    app.debug_exec_source = 0u;
    app.debug_target = {};
    clear_all_exec_markers(app);
    clear_debug_stack(app);
    app.debug_variables.clear();
    refresh_debug_variables_panel(app);
    refresh_debug_watches_panel(app);
    finish_debug_telemetry_session(app);
    log_out(app, ALG_CONSOLE_INFO, was_running ? "调试: 已终止正在运行的目标进程" : "调试: 当前无运行中的进程");
    sync_status_and_title(app, was_running ? "已终止调试目标" : "就绪");
}


bool debug_step_cmd(IdeApp& app, core::DebugStepMode mode) {
    if (app.debug_session.can_step()) {
        const bool ok = app.debug_session.step(mode);
        if (ok) {
            const char* label = (mode == core::DebugStepMode::Into) ? "单步跟踪进入 (Shift+F8)"
                              : (mode == core::DebugStepMode::Out)  ? "跟踪返回 (Ctrl+Shift+F8)"
                                                                    : "单步跟踪 (F8)";
            sync_status_and_title(app, label);
            arm_debug_ticker(app);
        }
        return ok;
    }
    if (!app.debug_session.is_active() && mode != core::DebugStepMode::Out && app.has_loaded_project) {
        return start_debug_session_internal(app, true);
    }
    sync_status_and_title(app, "当前未暂停在源码位置，无法执行单步跟踪");
    return false;
}


bool debug_run_to_cursor_cmd(IdeApp& app) {
    alg_widget ed = app.active_code_editor();
    if (!ed || !app.has_loaded_project) {
        sync_status_and_title(app, "请先将光标定位到可执行的代码语句行");
        return false;
    }
    int32_t r = -1, c = 0;
    algui_code_editor_active_cell(ed, &r, &c);
    uint32_t hid = 0u, off = 0u;
    if (!resolve_code_row_to_source(app, ed, r, hid, off)) {
        sync_status_and_title(app, "当前光标行不是可执行语句，无法执行到光标处");
        return false;
    }
    if (app.debug_session.is_active()) {
        if (!app.debug_session.can_step()) {
            sync_status_and_title(app, "程序未暂停，无法执行到光标处");
            return false;
        }
        const uint32_t mapped = check_debug_binding(app, hid, off);
        if (mapped == 0xFFFFFFFFu || !app.debug_session.bind_breakpoint(hid, mapped, true)) {
            sync_status_and_title(app, "光标所在语句没有对应的可执行机器码");
            return false;
        }
        app.debug_target.rtc_handler = hid;
        app.debug_target.rtc_source = mapped;
        app.debug_target.rtc_keep_bp = (algui_code_editor_row_flags(ed, r) & ALGUI_CODE_ROW_BREAKPOINT) != 0u;
        if (app.debug_session.resume()) {
            sync_status_and_title(app, "执行到光标处...");
            arm_debug_ticker(app);
            return true;
        }
        return false;
    }
    return start_debug_session_internal(app, false, hid, off);
}


bool debug_goto_error_location_cmd(IdeApp& app) {
    if (app.debug_err_handler == 0u) {
        sync_status_and_title(app, "当前会话没有运行时错误位置记录");
        return false;
    }
    return locate_debug_source(app, app.debug_err_handler, app.debug_err_source, false);
}


} // namespace easycore_ide
