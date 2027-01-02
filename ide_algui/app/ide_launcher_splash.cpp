#include "ide_launcher_internal.hpp"
#include "../../branding/product.h"
#include "title_icon.h"

#include <chrono>
#include <cmath>
#include <cstring>

#ifdef _WIN32
#include <windows.h>
#include "../../branding/window_icon.h"
#endif

namespace easycore_ide::launcher_detail {

void draw_text_px(alg_canvas* canvas, alg_widget owner, const char* text,
                  const alg_rect& r, alg_color color, float size_px, int32_t weight,
                  alg_halign h, alg_valign v) {
    if (!canvas || !text || !*text || r.w <= 1.0f || r.h <= 1.0f || color.a == 0) return;
    alg_text_effect_desc fx{};
    fx.kind = ALG_TEXT_FX_PLAIN;
    fx.size_pt = size_px;
    fx.weight = weight;
    fx.fill = color;
    alg_canvas_push_clip_rect(canvas, &r);
    (void)alg_canvas_draw_text_effect(canvas, owner, text, &r, h, v, &fx);
    alg_canvas_pop_clip(canvas);
}

float approx_text_width_px(alg_canvas* canvas, alg_widget owner, const char* text, float size_px) {
    if (!text || !*text) return 0.0f;
    const alg_size m = alg_canvas_measure_text(canvas, owner, text, 1200.0f);
    const float scale = (size_px > 0.0f) ? (size_px / 12.0f) : 1.0f;
    return m.w * scale;
}

std::string to_lower_ascii(std::string_view s) {
    std::string out(s);
    for (char& ch : out) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
    return out;
}

bool contains_ci(std::string_view hay, std::string_view needle_lower) {
    if (needle_lower.empty()) return true;
    const std::string h = to_lower_ascii(hay);
    return h.find(needle_lower) != std::string::npos;
}

#ifdef _WIN32
void apply_win32_window_polish(alg_window win, bool dark_mode, bool rounded_corners) {
    HWND hwnd = static_cast<HWND>(alg_window_native_handle(win));
    if (!hwnd) return;
    apply_product_icon(hwnd);
    if (HMODULE dwm = ::LoadLibraryW(L"dwmapi.dll")) {
        using DwmSetAttrFn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
        if (auto fn = reinterpret_cast<DwmSetAttrFn>(::GetProcAddress(dwm, "DwmSetWindowAttribute"))) {
            const BOOL dark = dark_mode ? TRUE : FALSE;
            constexpr DWORD kDwmwaUseImmersiveDarkMode = 20u;
            (void)fn(hwnd, kDwmwaUseImmersiveDarkMode, &dark, sizeof(dark));
            if (rounded_corners) {
                constexpr DWORD kDwmwaWindowCornerPreference = 33u;
                constexpr DWORD kDwmwcpRound = 2u;
                const DWORD pref = kDwmwcpRound;
                (void)fn(hwnd, kDwmwaWindowCornerPreference, &pref, sizeof(pref));
            }
        }
        ::FreeLibrary(dwm);
    }
}

void center_win32_window(alg_window win, alg_window owner_win) {
    HWND hwnd = static_cast<HWND>(alg_window_native_handle(win));
    if (!hwnd) return;
    RECT wr{};
    if (!::GetWindowRect(hwnd, &wr)) return;
    const int ww = wr.right - wr.left;
    const int wh = wr.bottom - wr.top;

    RECT ref{};
    HWND owner_hwnd = owner_win ? static_cast<HWND>(alg_window_native_handle(owner_win)) : nullptr;
    if (owner_hwnd && ::IsWindowVisible(owner_hwnd) && ::GetWindowRect(owner_hwnd, &ref)) {
        // 居中于宿主窗
    } else {
        POINT pt{0, 0};
        ::GetCursorPos(&pt);
        HMONITOR mon = ::MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (::GetMonitorInfoW(mon, &mi)) {
            ref = mi.rcWork;
        } else {
            ref = {0, 0, ::GetSystemMetrics(SM_CXSCREEN), ::GetSystemMetrics(SM_CYSCREEN)};
        }
    }
    const int x = ref.left + ((ref.right - ref.left) - ww) / 2;
    const int y = ref.top + ((ref.bottom - ref.top) - wh) / 2;
    ::SetWindowPos(hwnd, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void set_win32_window_alpha(alg_window win, uint8_t alpha) {
    HWND hwnd = static_cast<HWND>(alg_window_native_handle(win));
    if (!hwnd) return;
    LONG_PTR ex = ::GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if ((ex & WS_EX_LAYERED) == 0) {
        ::SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex | WS_EX_LAYERED);
    }
    ::SetLayeredWindowAttributes(hwnd, 0, alpha, LWA_ALPHA);
}
#endif


const LauncherTemplateSpec kTemplates[kTemplateCount] = {
    {
        "WinForm", core::ProjectTemplateKind::WinForm,
        "Windows 窗口程序",
        "创建带“_启动窗口”的标准 Windows 桌面 GUI 应用程序（.exe），支持原生窗体设计器与 .ui.ez 双向同步。",
        "Windows", "桌面窗口", "Win", "推荐", false,
        CompIcon::FormFile, {68, 138, 255, 255},
        {"Easy", "Windows", "桌面 GUI", "Win32 / x64"}, 4
    },
    {
        "UniversalApp", core::ProjectTemplateKind::UniversalApp,
        "全平台程序",
        "使用 AlGUI 统一界面引擎构建跨平台应用，一套代码可编译为 Windows、Linux 与 Android 安装包。",
        "全平台", "桌面窗口", "全平台", "推荐", false,
        CompIcon::FormFile, {134, 114, 248, 255},
        {"Easy", "Windows", "Linux", "Android"}, 4
    },
    {
        "AndroidNativeApp", core::ProjectTemplateKind::AndroidNativeApp,
        "安卓原生程序 (实验性)",
        "使用 *.ui.ez 界面语法生成 Kotlin Jetpack Compose 与 Rust MiniERT 安卓原生工程，支持接入 .aar 外部库。",
        "Android", "移动原生", "Android", "实验性", true,
        CompIcon::FormFile, {32, 186, 148, 255},
        {"Easy", "Android", "Jetpack Compose", "MiniERT"}, 4
    },
    {
        "HarmonyNativeApp", core::ProjectTemplateKind::HarmonyNativeApp,
        "鸿蒙原生程序 (实验性)",
        "使用 *.ui.ez 界面语法生成 ArkTS / ArkUI 与 Rust MiniERT 鸿蒙原生工程，支持接入 .har 外部库。",
        "鸿蒙", "移动原生", "鸿蒙", "实验性", true,
        CompIcon::FormFile, {42, 152, 245, 255},
        {"Easy", "HarmonyOS", "ArkTS / ArkUI", "MiniERT"}, 4
    },
    {
        "WinConsole", core::ProjectTemplateKind::WinConsole,
        "Windows 控制台程序",
        "创建无界面的 Windows 命令行工具、自动化脚本或后台服务程序（.exe），支持静态与动态编译。",
        "Windows", "控制台", "Win", "", false,
        CompIcon::CodeFile, {76, 154, 240, 255},
        {"Easy", "Windows", "控制台", nullptr}, 3
    },
    {
        "WinDll", core::ProjectTemplateKind::WinDll,
        "Windows 动态链接库",
        "编译导出标准 C / StdCall 接口的动态链接库（.dll），可被其他语言或主程序动态调用。",
        "Windows", "动态链接库", "DLL", "", false,
        CompIcon::ConstTable, {232, 156, 56, 255},
        {"Easy", "Windows", "DLL", "C ABI"}, 4
    },
    {
        "WinModule", core::ProjectTemplateKind::WinModule,
        "Windows 易语言模块",
        "封装可复用的类模块、公开子程序、常量与自定义数据类型（.ec），支持开源源码与社区分发。",
        "Windows", "易语言模块", "模块", "", false,
        CompIcon::Folder, {214, 168, 52, 255},
        {"Easy", "Windows", ".ec 模块", nullptr}, 3
    },
    {
        "LinuxConsole", core::ProjectTemplateKind::LinuxConsole,
        "Linux 控制台程序",
        "面向 Linux x86_64 服务器与容器环境的原生 ELF 命令行及高并发后端服务程序。",
        "Linux", "控制台", "Linux", "", false,
        CompIcon::CodeFile, {66, 184, 126, 255},
        {"Easy", "Linux x64", "ELF", "服务端"}, 4
    },
    {
        "LinuxModule", core::ProjectTemplateKind::LinuxModule,
        "Linux 易语言模块",
        "面向 Linux x86_64 跨平台生态的可复用易语言模块（.ec），零外部运行库依赖。",
        "Linux", "易语言模块", "Linux", "", false,
        CompIcon::Folder, {58, 174, 134, 255},
        {"Easy", "Linux x64", ".ec 模块", nullptr}, 3
    },
};


int32_t find_template_index_by_kind(core::ProjectTemplateKind kind) noexcept {
    for (int32_t i = 0; i < kTemplateCount; ++i) {
        if (kTemplates[i].kind == kind) return i;
    }
    return 0;
}

int32_t find_template_index_by_key(std::string_view key) noexcept {
    for (int32_t i = 0; i < kTemplateCount; ++i) {
        if (key == kTemplates[i].key) return i;
    }
    return -1;
}


LauncherPalette make_launcher_palette(bool light) noexcept {
    if (!light) {
        return LauncherPalette{
            /* bg             */ {28, 28, 31, 255},
            /* surface        */ {34, 34, 38, 255},
            /* surface_alt    */ {39, 39, 44, 255},
            /* card           */ {36, 36, 41, 255},
            /* card_hover     */ {46, 46, 53, 255},
            /* card_selected  */ {49, 46, 66, 255},
            /* border         */ {60, 60, 68, 255},
            /* border_focus   */ {138, 124, 246, 255},
            /* text           */ {242, 243, 247, 255},
            /* text_sub       */ {188, 191, 202, 255},
            /* text_muted     */ {136, 140, 154, 255},
            /* accent         */ {122, 108, 240, 255},
            /* accent_hover   */ {138, 126, 248, 255},
            /* accent_text    */ {255, 255, 255, 255},
            /* pill_bg        */ {48, 49, 57, 255},
            /* pill_border    */ {70, 72, 84, 255},
            /* pill_text      */ {198, 202, 214, 255},
            /* badge_exp_bg   */ {68, 52, 118, 255},
            /* badge_exp_text */ {216, 202, 255, 255},
            /* badge_rec_bg   */ {34, 72, 116, 255},
            /* badge_rec_text */ {162, 212, 255, 255},
            /* scroll_thumb   */ {96, 98, 112, 190},
        };
    }
    return LauncherPalette{
        /* bg             */ {244, 245, 249, 255},
        /* surface        */ {255, 255, 255, 255},
        /* surface_alt    */ {248, 249, 252, 255},
        /* card           */ {255, 255, 255, 255},
        /* card_hover     */ {241, 243, 251, 255},
        /* card_selected  */ {236, 234, 254, 255},
        /* border         */ {218, 222, 232, 255},
        /* border_focus   */ {94, 80, 228, 255},
        /* text           */ {26, 29, 38, 255},
        /* text_sub       */ {78, 84, 100, 255},
        /* text_muted     */ {122, 129, 146, 255},
        /* accent         */ {92, 78, 226, 255},
        /* accent_hover   */ {78, 64, 212, 255},
        /* accent_text    */ {255, 255, 255, 255},
        /* pill_bg        */ {240, 242, 248, 255},
        /* pill_border    */ {214, 219, 232, 255},
        /* pill_text      */ {74, 82, 102, 255},
        /* badge_exp_bg   */ {238, 232, 255, 255},
        /* badge_exp_text */ {94, 64, 198, 255},
        /* badge_rec_bg   */ {226, 240, 255, 255},
        /* badge_rec_text */ {26, 102, 196, 255},
        /* scroll_thumb   */ {176, 182, 198, 190},
    };
}

void paint_splash(alg_widget self, alg_canvas* canvas, const SplashCanvasState& st) {
    const alg_rect b = alg_widget_get_bounds(self);
    if (b.w <= 1.0f || b.h <= 1.0f) return;

    const float t = clamp01(st.progress);
    const float p_logo    = ease_out_cubic(remap01(t, 0.00f, 0.42f));
    const float p_ribbon1 = ease_out_expo(remap01(t, 0.10f, 0.56f));
    const float p_ribbon2 = ease_out_expo(remap01(t, 0.17f, 0.62f));
    const float p_footer  = ease_out_cubic(remap01(t, 0.22f, 0.66f));
    const float p_meta    = ease_out_cubic(remap01(t, 0.36f, 0.72f));

    alg_canvas_push_clip_round_rect(canvas, &b, 10.0f);

    // 1) 主底板渐变（亮色采用萌乐同款通透瓷白顶面；暗色采用 VS 2026 深紫曜石）
    const float bg_stops[3] = {0.0f, 0.55f, 1.0f};
    const alg_color bg_colors_dark[3] = {
        {18, 18, 28, 255}, {25, 22, 46, 255}, {38, 26, 74, 255}
    };
    const alg_color bg_colors_light[3] = {
        {252, 253, 255, 255}, {245, 247, 253, 255}, {235, 238, 252, 255}
    };
    alg_canvas_fill_round_rect_gradient_stops(
        canvas, &b, 0.0f, bg_stops, st.light_theme ? bg_colors_light : bg_colors_dark,
        3, b.x, b.y, b.x + b.w, b.y + b.h, 0);

    // 2) 柔和径向光晕（随 Logo 渐现，克制不刺眼）
    {
        const float glow_a = (st.light_theme ? 0.22f : 0.32f) * p_logo;
        const alg_rect orb{b.x + b.w * 0.52f, b.y - b.h * 0.25f, b.w * 0.66f, b.h * 0.92f};
        const alg_color inner = st.light_theme
            ? with_alpha({118, 104, 244, 255}, glow_a)
            : with_alpha({132, 104, 255, 255}, glow_a);
        alg_canvas_fill_ellipse_gradient(canvas, &orb, inner, {inner.r, inner.g, inner.b, 0});
    }

    // 3) 右上 VS 2026 风格斜切光折面（错峰缓动滑入）
    {
        const float dx = (1.0f - p_ribbon1) * 76.0f;
        const float dy = (1.0f - p_ribbon1) * -32.0f;
        const alg_point fold_top[4] = {
            {b.x + b.w * 0.60f + dx, b.y + dy},
            {b.x + b.w + dx,         b.y + dy},
            {b.x + b.w + dx,         b.y + b.h * 0.64f + dy},
            {b.x + b.w * 0.80f + dx, b.y + b.h * 0.32f + dy},
        };
        const alg_color c_top = st.light_theme
            ? with_alpha({120, 104, 242, 255}, 0.14f * p_ribbon1)
            : with_alpha({148, 114, 255, 255}, 0.24f * p_ribbon1);
        alg_canvas_fill_polygon(canvas, fold_top, 4, c_top);
    }

    // 4) 萌乐式底部多层错峰斜切色带（自底向上缓动展开）
    {
        const float dy1 = (1.0f - p_ribbon1) * 86.0f;
        const alg_point band1[4] = {
            {b.x,                    b.y + b.h * 0.72f + dy1},
            {b.x + b.w * 0.74f,      b.y + b.h * 0.56f + dy1},
            {b.x + b.w,              b.y + b.h * 0.68f + dy1},
            {b.x + b.w,              b.y + b.h + dy1},
        };
        const alg_color c1 = st.light_theme
            ? with_alpha({86, 76, 224, 255}, 0.82f * p_ribbon1)
            : with_alpha({96, 74, 226, 255}, 0.86f * p_ribbon1);
        alg_canvas_fill_polygon(canvas, band1, 4, c1);
        // 补齐左下角衔接
        const alg_point band1_l[3] = {
            {b.x,               b.y + b.h * 0.72f + dy1},
            {b.x + b.w,         b.y + b.h + dy1},
            {b.x,               b.y + b.h + dy1},
        };
        alg_canvas_fill_polygon(canvas, band1_l, 3, c1);
    }
    {
        const float dy2 = (1.0f - p_ribbon2) * 76.0f;
        const alg_point band2[4] = {
            {b.x,               b.y + b.h * 0.66f + dy2},
            {b.x + b.w * 0.54f, b.y + b.h * 0.75f + dy2},
            {b.x + b.w,         b.y + b.h * 0.62f + dy2},
            {b.x + b.w,         b.y + b.h + dy2},
        };
        const alg_color c2 = st.light_theme
            ? with_alpha({44, 62, 132, 255}, 0.90f * p_ribbon2)
            : with_alpha({46, 36, 98, 255}, 0.92f * p_ribbon2);
        alg_canvas_fill_polygon(canvas, band2, 4, c2);
        const alg_point band2_l[3] = {
            {b.x,       b.y + b.h * 0.66f + dy2},
            {b.x + b.w, b.y + b.h + dy2},
            {b.x,       b.y + b.h + dy2},
        };
        alg_canvas_fill_polygon(canvas, band2_l, 3, c2);
    }
    {
        // 最前层深炭斜切底栏（承载品牌副标与流光进度条）
        const float dy3 = (1.0f - p_footer) * 62.0f;
        const alg_point footer[4] = {
            {b.x,       b.y + b.h * 0.78f + dy3},
            {b.x + b.w, b.y + b.h * 0.73f + dy3},
            {b.x + b.w, b.y + b.h + dy3},
            {b.x,       b.y + b.h + dy3},
        };
        const alg_color cf = with_alpha({20, 21, 30, 255}, 0.97f * p_footer);
        alg_canvas_fill_polygon(canvas, footer, 4, cf);

        // 斜切顶边流光高光线
        const alg_point edge[4] = {
            {b.x,       b.y + b.h * 0.78f + dy3},
            {b.x + b.w, b.y + b.h * 0.73f + dy3},
            {b.x + b.w, b.y + b.h * 0.73f + 2.0f + dy3},
            {b.x,       b.y + b.h * 0.78f + 2.0f + dy3},
        };
        alg_canvas_fill_polygon(canvas, edge, 4, with_alpha({154, 140, 255, 255}, 0.78f * p_footer));
    }

    // 5) 中央品牌区（Logo + 标题 + 副标 缓动上浮淡入）
    {
        const float lift = (1.0f - p_logo) * 18.0f;
        const float cx = b.x + 52.0f;
        const float cy = b.y + 78.0f + lift;

        // Logo 底衬柔和光斑
        const alg_rect icon_bg{cx, cy, 56.0f, 56.0f};
        alg_canvas_fill_round_rect(
            canvas, &icon_bg, 14.0f,
            st.light_theme ? with_alpha({92, 78, 226, 255}, 0.11f * p_logo)
                           : with_alpha({142, 128, 255, 255}, 0.18f * p_logo));
        alg_canvas_stroke_round_rect(
            canvas, &icon_bg, 14.0f,
            st.light_theme ? with_alpha({92, 78, 226, 255}, 0.24f * p_logo)
                           : with_alpha({168, 154, 255, 255}, 0.32f * p_logo),
            1.0f);
        if (st.logo_img) {
            const alg_rect ir{cx + 9.0f, cy + 9.0f, 38.0f, 38.0f};
            alg_canvas_draw_image_rect(canvas, st.logo_img, &ir, nullptr,
                                       static_cast<uint8_t>(std::lround(255.0f * p_logo)));
        }

        const alg_color title_c = st.light_theme
            ? with_alpha({24, 28, 42, 255}, p_logo)
            : with_alpha({246, 247, 252, 255}, p_logo);
        const alg_color sub_c = st.light_theme
            ? with_alpha({92, 100, 122, 255}, p_logo)
            : with_alpha({182, 186, 210, 255}, p_logo);

        const alg_rect tr{cx + 72.0f, cy + 2.0f, b.w - (cx + 72.0f - b.x) - 36.0f, 34.0f};
        draw_text_px(canvas, self, OE_PRODUCT, tr, title_c, 26.0f, 700, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);

        // 版本徽章紧贴标题右侧或下方
        const alg_rect sr{cx + 72.0f, cy + 38.0f, b.w - (cx + 72.0f - b.x) - 36.0f, 22.0f};
        draw_text_px(canvas, self, "原生跨平台中文开发套件 · Windows / Linux / Android / 鸿蒙",
                     sr, sub_c, 12.5f, 400, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);

        // 精巧版本胶囊（参考 VS 2026 INSIDERS 徽章）
        const alg_rect ver_pill{cx + 72.0f, cy + 68.0f, 92.0f, 22.0f};
        alg_canvas_fill_round_rect(
            canvas, &ver_pill, 5.0f,
            with_alpha({244, 186, 54, 255}, 0.95f * p_meta));
        draw_text_px(canvas, self, OE_VERSION_LABEL, ver_pill,
                     with_alpha({26, 22, 14, 255}, p_meta), 11.0f, 700,
                     ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
    }

    // 6) 深色底栏文案 + 流光进度条
    {
        const float fy = b.y + b.h - 46.0f + (1.0f - p_footer) * 20.0f;
        const alg_rect brand_r{b.x + 28.0f, fy, 200.0f, 24.0f};
        draw_text_px(canvas, self, OE_IDE "  ·  Easy", brand_r,
                     with_alpha({236, 238, 248, 255}, p_meta), 13.0f, 600,
                     ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);

        const char* status = (st.status_utf8 && *st.status_utf8) ? st.status_utf8 : "正在初始化易镜运行环境...";
        const alg_rect st_r{b.x + b.w - 348.0f, fy, 320.0f, 24.0f};
        draw_text_px(canvas, self, status, st_r,
                     with_alpha({182, 188, 214, 255}, p_meta), 11.5f, 400,
                     ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE);

        // 底部细长渐变加载条
        const alg_rect track{b.x + 28.0f, b.y + b.h - 14.0f, b.w - 56.0f, 3.0f};
        alg_canvas_fill_round_rect(canvas, &track, 1.5f, with_alpha({255, 255, 255, 255}, 0.14f * p_footer));
        const float fill_w = std::max(18.0f, track.w * ease_in_out_cubic(std::min(1.0f, t * 1.15f)));
        const alg_rect fill_r{track.x, track.y, fill_w, track.h};
        alg_canvas_fill_round_rect_gradient(canvas, &fill_r, 1.5f,
                                            with_alpha({126, 114, 255, 255}, p_footer),
                                            with_alpha({76, 216, 245, 255}, p_footer), 1);
    }

    // 7) 右上角极简关闭/跳过提示符号
    {
        const alg_rect x_r{b.x + b.w - 34.0f, b.y + 10.0f, 22.0f, 22.0f};
        draw_text_px(canvas, self, "×", x_r,
                     st.light_theme ? with_alpha({96, 102, 122, 255}, 0.65f * p_logo)
                                    : with_alpha({210, 214, 232, 255}, 0.65f * p_logo),
                     16.0f, 400, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
    }

    alg_canvas_pop_clip(canvas);

    // 锐利 1px 外描边
    const alg_rect br{b.x + 0.5f, b.y + 0.5f, b.w - 1.0f, b.h - 1.0f};
    alg_canvas_stroke_round_rect(
        canvas, &br, 10.0f,
        st.light_theme ? alg_color{202, 208, 224, 220} : alg_color{128, 118, 212, 110}, 1.0f);
}

int32_t ALG_CALL splash_canvas_proc(alg_widget self, int32_t event,
                                    const alg_widget_event_info* info, void*) {
    auto* st = static_cast<SplashCanvasState*>(alg_widget_user_data(self));
    if (!st) return 0;
    switch (event) {
        case ALG_WE_PAINT:
            if (info && info->canvas) paint_splash(self, info->canvas, *st);
            return 1;
        case ALG_WE_POINTER_DOWN:
            if (st->skip_flag) *st->skip_flag = true;
            return 1;
        case ALG_WE_KEY_DOWN:
            if (st->skip_flag) *st->skip_flag = true;
            return 1;
        default:
            return 0;
    }
}


int32_t ALG_CALL launcher_action_proc(alg_widget self, int32_t event,
                                      const alg_widget_event_info* info, void*) {
    auto* st = static_cast<LauncherActionState*>(alg_widget_user_data(self));
    if (!st) return 0;
    switch (event) {
        case ALG_WE_POINTER_MOVE:
            if (!st->hovered) {
                st->hovered = true;
                alg_widget_invalidate(self);
            }
            return 1;
        case ALG_WE_POINTER_LEAVE:
            st->hovered = false;
            st->pressed = false;
            alg_widget_invalidate(self);
            return 1;
        case ALG_WE_POINTER_DOWN:
            st->pressed = true;
            alg_widget_invalidate(self);
            return 1;
        case ALG_WE_POINTER_UP: {
            const bool fire = st->pressed && st->hovered;
            st->pressed = false;
            alg_widget_invalidate(self);
            if (fire && st->on_click) st->on_click(st->user);
            return 1;
        }
        case ALG_WE_PAINT: {
            if (!info || !info->canvas) return 0;
            alg_canvas* c = info->canvas;
            const alg_rect b = alg_widget_get_bounds(self);
            const LauncherPalette pal = make_launcher_palette(st->light_theme);
            const alg_color bg = st->pressed ? pal.card_selected
                               : st->hovered ? pal.card_hover
                                             : pal.card;
            const alg_color bd = st->hovered ? pal.border_focus : pal.border;
            alg_canvas_fill_round_rect(c, &b, 6.0f, bg);
            const alg_rect br{b.x + 0.5f, b.y + 0.5f, b.w - 1.0f, b.h - 1.0f};
            alg_canvas_stroke_round_rect(c, &br, 6.0f, bd, st->hovered ? 1.25f : 1.0f);

            // 左侧圆角图标徽章
            const alg_rect ib{b.x + 12.0f, b.y + (b.h - 34.0f) * 0.5f, 34.0f, 34.0f};
            alg_canvas_fill_round_rect(c, &ib, 8.0f, with_alpha(st->accent, st->light_theme ? 0.14f : 0.22f));
            draw_text_px(c, self, st->glyph ? st->glyph : "+", ib, st->accent, 16.0f, 700,
                         ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);

            const float tx = ib.x + ib.w + 12.0f;
            const float tw = std::max(40.0f, b.x + b.w - tx - 12.0f);
            const alg_rect tr{tx, b.y + 10.0f, tw - 34.0f, 20.0f};
            draw_text_px(c, self, st->title ? st->title : "", tr, pal.text, 13.5f, 600,
                         ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);

            if (st->shortcut && *st->shortcut) {
                const alg_rect kr{b.x + b.w - 42.0f, b.y + 11.0f, 30.0f, 18.0f};
                alg_canvas_fill_round_rect(c, &kr, 4.0f, pal.pill_bg);
                draw_text_px(c, self, st->shortcut, kr, pal.text_muted, 10.5f, 500,
                             ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
            }

            const alg_rect sr{tx, b.y + 32.0f, tw, 18.0f};
            draw_text_px(c, self, st->subtitle ? st->subtitle : "", sr, pal.text_muted, 11.5f, 400,
                         ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
            return 1;
        }
        default:
            return 0;
    }
}

int32_t ALG_CALL launcher_banner_proc(alg_widget self, int32_t event,
                                      const alg_widget_event_info* info, void*) {
    auto* st = static_cast<LauncherBannerState*>(alg_widget_user_data(self));
    if (!st || event != ALG_WE_PAINT || !info || !info->canvas) return 0;
    alg_canvas* c = info->canvas;
    const alg_rect b = alg_widget_get_bounds(self);
    const LauncherPalette pal = make_launcher_palette(st->light_theme);
    const int32_t idx = std::clamp(st->template_index, 0, kTemplateCount - 1);
    const LauncherTemplateSpec& tpl = kTemplates[idx];

    alg_canvas_fill_round_rect(c, &b, 8.0f, pal.card);
    const alg_rect br{b.x + 0.5f, b.y + 0.5f, b.w - 1.0f, b.h - 1.0f};
    alg_canvas_stroke_round_rect(c, &br, 8.0f, pal.border, 1.0f);

    // 左侧色条强调
    const alg_rect bar{b.x + 1.0f, b.y + 10.0f, 3.0f, std::max(8.0f, b.h - 20.0f)};
    alg_canvas_fill_round_rect(c, &bar, 1.5f, tpl.accent);

    // 图标盒
    const alg_rect ib{b.x + 16.0f, b.y + 16.0f, 42.0f, 42.0f};
    alg_canvas_fill_round_rect(c, &ib, 9.0f, with_alpha(tpl.accent, st->light_theme ? 0.14f : 0.22f));
    if (st->app) {
        if (alg_image ico = st->app->icon(tpl.icon)) {
            const alg_rect ir{ib.x + 9.0f, ib.y + 9.0f, 24.0f, 24.0f};
            alg_canvas_draw_image_rect(c, ico, &ir, nullptr, 255);
        }
    }

    const float tx = ib.x + ib.w + 14.0f;
    const float tw = std::max(60.0f, b.x + b.w - tx - 16.0f);
    const alg_rect tr{tx, b.y + 12.0f, tw - 66.0f, 22.0f};
    draw_text_px(c, self, tpl.title, tr, pal.text, 15.0f, 700, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);

    if (tpl.badge && *tpl.badge) {
        const alg_rect bg_r{b.x + b.w - 72.0f, b.y + 13.0f, 56.0f, 20.0f};
        alg_canvas_fill_round_rect(c, &bg_r, 4.0f, tpl.experimental ? pal.badge_exp_bg : pal.badge_rec_bg);
        draw_text_px(c, self, tpl.badge, bg_r, tpl.experimental ? pal.badge_exp_text : pal.badge_rec_text,
                     10.5f, 600, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
    }

    const alg_rect dr{tx, b.y + 36.0f, tw, 34.0f};
    draw_text_px(c, self, tpl.desc, dr, pal.text_sub, 12.0f, 400, ALG_ALIGN_LEFT, ALG_VALIGN_TOP);

    // 底部标签胶囊
    float px = tx;
    const float py = b.y + b.h - 28.0f;
    for (int32_t i = 0; i < tpl.tag_count; ++i) {
        const char* tag = tpl.tags[static_cast<size_t>(i)];
        if (!tag || !*tag) continue;
        const float w = std::max(38.0f, approx_text_width_px(c, self, tag, 11.0f) + 16.0f);
        if (px + w > b.x + b.w - 14.0f) break;
        const alg_rect pr{px, py, w, 20.0f};
        alg_canvas_fill_round_rect(c, &pr, 4.0f, pal.pill_bg);
        alg_canvas_stroke_round_rect(c, &pr, 4.0f, pal.pill_border, 1.0f);
        draw_text_px(c, self, tag, pr, pal.pill_text, 10.5f, 500, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
        px += w + 6.0f;
    }
    return 1;
}

void ensure_launcher_classes_registered(alg_engine engine) {
    if (!engine) return;
    {
        alg_widget_class cls{};
        cls.struct_size = sizeof(cls);
        cls.class_name_utf8 = kSplashCanvasClass;
        cls.user_data_size = static_cast<uint32_t>(sizeof(SplashCanvasState));
        cls.flags = ALG_WCF_INTERACTIVE | ALG_WCF_FOCUSABLE;
        cls.cursor = ALG_CURSOR_ARROW;
        cls.proc = &splash_canvas_proc;
        (void)alg_widget_class_register(engine, &cls);
    }
    {
        alg_widget_class cls{};
        cls.struct_size = sizeof(cls);
        cls.class_name_utf8 = kLauncherActionClass;
        cls.user_data_size = static_cast<uint32_t>(sizeof(LauncherActionState));
        cls.flags = ALG_WCF_INTERACTIVE | ALG_WCF_FOCUSABLE;
        cls.cursor = ALG_CURSOR_HAND;
        cls.proc = &launcher_action_proc;
        (void)alg_widget_class_register(engine, &cls);
    }
    {
        alg_widget_class cls{};
        cls.struct_size = sizeof(cls);
        cls.class_name_utf8 = kLauncherBannerClass;
        cls.user_data_size = static_cast<uint32_t>(sizeof(LauncherBannerState));
        cls.flags = 0u;
        cls.cursor = ALG_CURSOR_ARROW;
        cls.proc = &launcher_banner_proc;
        (void)alg_widget_class_register(engine, &cls);
    }
}

} // namespace easycore_ide::launcher_detail

namespace easycore_ide {

using namespace launcher_detail;

const char* launcher_template_key(core::ProjectTemplateKind kind) noexcept {
    return kTemplates[find_template_index_by_kind(kind)].key;
}

bool launcher_template_from_key(std::string_view key, core::ProjectTemplateKind& out) noexcept {
    const int32_t idx = find_template_index_by_key(key);
    if (idx < 0) return false;
    out = kTemplates[idx].kind;
    return true;
}

void run_ide_splash(alg_engine engine, bool light_theme, const char* status_utf8) {
    if (!engine) return;
    ensure_launcher_classes_registered(engine);

    constexpr int32_t kSplashW = 600;
    constexpr int32_t kSplashH = 340;
    alg_window_desc wd{};
    wd.struct_size = sizeof(wd);
    wd.width = kSplashW;
    wd.height = kSplashH;
    wd.title_utf8 = OE_PRODUCT;
    wd.flags = ALG_WINDOW_FRAMELESS | ALG_WINDOW_FIXED_SIZE;
    alg_window win = alg_window_create(engine, &wd);
    if (!win) return;

#ifdef _WIN32
    apply_win32_window_polish(win, !light_theme, true);
    center_win32_window(win, 0);
    set_win32_window_alpha(win, 0);
#endif
    alg_window_set_topmost(win, 1);

    alg_image logo = alg_image_load_memory(engine, kTitleIcon, sizeof(kTitleIcon));
    alg_widget root = alg_window_root(win);
    const alg_rect full{0.0f, 0.0f, static_cast<float>(kSplashW), static_cast<float>(kSplashH)};
    alg_widget canvas_w = alg_widget_create_ex(root, kSplashCanvasClass, &full);

    struct SplashLoop {
        alg_window win = 0;
        alg_widget canvas_w = 0;
        bool       running = true;
        bool       skip = false;
        std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    } loop{win, canvas_w, true, false, std::chrono::steady_clock::now()};

    if (auto* st = static_cast<SplashCanvasState*>(alg_widget_user_data(canvas_w))) {
        st->progress = 0.0f;
        st->light_theme = light_theme;
        st->logo_img = logo;
        st->status_utf8 = status_utf8;
        st->skip_flag = &loop.skip;
    }

    alg_window_on_close_request(win, [](alg_window, void* u) -> int32_t {
        static_cast<SplashLoop*>(u)->running = false;
        return 0;
    }, &loop);

    alg_window_show(win);
    alg_widget_set_focus(canvas_w);

    alg_timer tm = alg_timer_start(engine, 16, 16, [](alg_engine, alg_timer, void* u) {
        auto& l = *static_cast<SplashLoop*>(u);
        if (l.skip) {
            l.running = false;
            return;
        }
        const auto now = std::chrono::steady_clock::now();
        const float ms = std::chrono::duration<float, std::milli>(now - l.start).count();
        constexpr float kTotalMs = 900.0f;
        constexpr float kFadeInMs = 150.0f;
        constexpr float kFadeOutStartMs = 740.0f;

        if (auto* st = static_cast<SplashCanvasState*>(alg_widget_user_data(l.canvas_w))) {
            st->progress = clamp01(ms / kFadeOutStartMs);
        }
#ifdef _WIN32
        float alpha = 1.0f;
        if (ms < kFadeInMs) {
            alpha = ease_out_cubic(ms / kFadeInMs);
        } else if (ms > kFadeOutStartMs) {
            alpha = 1.0f - ease_out_cubic((ms - kFadeOutStartMs) / (kTotalMs - kFadeOutStartMs));
        }
        set_win32_window_alpha(l.win, static_cast<uint8_t>(std::lround(std::clamp(alpha, 0.0f, 1.0f) * 255.0f)));
#endif
        alg_widget_invalidate(l.canvas_w);
        if (ms >= kTotalMs) {
            l.running = false;
        }
    }, &loop);

    (void)alg_engine_run_modal(engine, [](void* u) -> int32_t {
        return static_cast<SplashLoop*>(u)->running ? 1 : 0;
    }, &loop);

    if (tm) alg_timer_cancel(engine, tm);
    alg_window_destroy(win);
    if (logo) alg_image_destroy(logo);
}

} // namespace easycore_ide
