#include "ide_launcher.hpp"
#include "../../branding/product.h"
#include "ide_app.hpp"
#include "ide_core/ide_settings.hpp"
#include "title_icon.h"

#include <algui/algui_extras.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include "../../branding/window_icon.h"
#endif

namespace easycore_ide {
namespace {

namespace fs = std::filesystem;

constexpr const char* kSplashCanvasClass  = "easycore.splash_canvas";
constexpr const char* kLauncherActionClass = "easycore.launcher_action";
constexpr const char* kLauncherBannerClass = "easycore.launcher_banner";

constexpr alg_rect kZeroRect{0.0f, 0.0f, 0.0f, 0.0f};

// ---- 缓动曲线（萌乐式平滑入场 + VS 2026 页面滑入） -----------------------------

float clamp01(float t) noexcept {
    return std::clamp(t, 0.0f, 1.0f);
}

float remap01(float t, float a, float b) noexcept {
    if (b <= a) return t >= b ? 1.0f : 0.0f;
    return clamp01((t - a) / (b - a));
}

float ease_out_cubic(float t) noexcept {
    const float u = 1.0f - clamp01(t);
    return 1.0f - u * u * u;
}

float ease_out_expo(float t) noexcept {
    const float c = clamp01(t);
    if (c >= 1.0f) return 1.0f;
    return 1.0f - std::pow(2.0f, -10.0f * c);
}

float ease_in_out_cubic(float t) noexcept {
    const float c = clamp01(t);
    if (c < 0.5f) return 4.0f * c * c * c;
    const float u = -2.0f * c + 2.0f;
    return 1.0f - (u * u * u) * 0.5f;
}

alg_color with_alpha(alg_color c, float factor) noexcept {
    const float a = std::clamp(static_cast<float>(c.a) * clamp01(factor), 0.0f, 255.0f);
    c.a = static_cast<uint8_t>(std::lround(a));
    return c;
}

void draw_text_px(alg_canvas* canvas, alg_widget owner, const char* text,
                  const alg_rect& r, alg_color color, float size_px, int32_t weight,
                  alg_halign h = ALG_ALIGN_LEFT, alg_valign v = ALG_VALIGN_MIDDLE) {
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

// ---- 模板目录（与 VS 2026 富卡片元数据对齐） ----------------------------------

struct LauncherTemplateSpec {
    const char*               key;
    core::ProjectTemplateKind kind;
    const char*               title;
    const char*               desc;
    const char*               platform;   // "Windows" | "Linux" | "全平台" | "Android" | "鸿蒙"
    const char*               category;   // "桌面窗口" | "控制台" | "动态链接库" | "易语言模块" | "移动原生"
    const char*               short_tag;  // 左侧最近模板右侧胶囊
    const char*               badge;      // 右上角徽章："推荐" / "实验性" / ""
    bool                      experimental;
    CompIcon                  icon;
    alg_color                 accent;
    std::array<const char*, 4> tags;
    int32_t                   tag_count;
};

constexpr LauncherTemplateSpec kTemplates[] = {
    {
        "WinForm", core::ProjectTemplateKind::WinForm,
        "Windows 窗口程序",
        "创建带“_启动窗口”的标准 Windows 桌面 GUI 应用程序（.exe），支持原生窗体设计器与 .ui.ez 双向同步。",
        "Windows", "桌面窗口", "Win", "推荐", false,
        CompIcon::FormFile, {68, 138, 255, 255},
        {"e26", "Windows", "桌面 GUI", "Win32 / x64"}, 4
    },
    {
        "UniversalApp", core::ProjectTemplateKind::UniversalApp,
        "全平台程序",
        "使用 AlGUI 统一界面引擎构建跨平台应用，一套代码可编译为 Windows、Linux 与 Android 安装包。",
        "全平台", "桌面窗口", "全平台", "推荐", false,
        CompIcon::FormFile, {134, 114, 248, 255},
        {"e26", "Windows", "Linux", "Android"}, 4
    },
    {
        "AndroidNativeApp", core::ProjectTemplateKind::AndroidNativeApp,
        "安卓原生程序 (实验性)",
        "e26 统一 *.ui.ez 语法直出 Kotlin Jetpack Compose 与 Rust MiniERT，支持 .aar 薄封装直调。",
        "Android", "移动原生", "Android", "实验性", true,
        CompIcon::FormFile, {32, 186, 148, 255},
        {"e26", "Android", "Jetpack Compose", "MiniERT"}, 4
    },
    {
        "HarmonyNativeApp", core::ProjectTemplateKind::HarmonyNativeApp,
        "鸿蒙原生程序 (实验性)",
        "e26 统一 *.ui.ez 语法直出严格 ArkTS / ArkUI 与 Rust MiniERT，支持 .har 薄封装直调。",
        "鸿蒙", "移动原生", "鸿蒙", "实验性", true,
        CompIcon::FormFile, {42, 152, 245, 255},
        {"e26", "HarmonyOS", "ArkTS / ArkUI", "MiniERT"}, 4
    },
    {
        "WinConsole", core::ProjectTemplateKind::WinConsole,
        "Windows 控制台程序",
        "创建无界面的 Windows 命令行工具、自动化脚本或后台服务程序（.exe），支持静态与动态编译。",
        "Windows", "控制台", "Win", "", false,
        CompIcon::CodeFile, {76, 154, 240, 255},
        {"e26", "Windows", "控制台", nullptr}, 3
    },
    {
        "WinDll", core::ProjectTemplateKind::WinDll,
        "Windows 动态链接库",
        "编译导出标准 C / StdCall 接口的动态链接库（.dll），可被其他语言或主程序动态调用。",
        "Windows", "动态链接库", "DLL", "", false,
        CompIcon::ConstTable, {232, 156, 56, 255},
        {"e26", "Windows", "DLL", "C ABI"}, 4
    },
    {
        "WinModule", core::ProjectTemplateKind::WinModule,
        "Windows 易语言模块",
        "封装可复用的类模块、公开子程序、常量与自定义数据类型（.ec），支持开源源码与社区分发。",
        "Windows", "易语言模块", "模块", "", false,
        CompIcon::Folder, {214, 168, 52, 255},
        {"e26", "Windows", ".ec 模块", nullptr}, 3
    },
    {
        "LinuxConsole", core::ProjectTemplateKind::LinuxConsole,
        "Linux 控制台程序",
        "面向 Linux x86_64 服务器与容器环境的原生 ELF 命令行及高并发后端服务程序。",
        "Linux", "控制台", "Linux", "", false,
        CompIcon::CodeFile, {66, 184, 126, 255},
        {"e26", "Linux x64", "ELF", "服务端"}, 4
    },
    {
        "LinuxModule", core::ProjectTemplateKind::LinuxModule,
        "Linux 易语言模块",
        "面向 Linux x86_64 跨平台生态的可复用易语言模块（.ec），零外部运行库依赖。",
        "Linux", "易语言模块", "Linux", "", false,
        CompIcon::Folder, {58, 174, 134, 255},
        {"e26", "Linux x64", ".ec 模块", nullptr}, 3
    },
};

constexpr int32_t kTemplateCount = static_cast<int32_t>(std::size(kTemplates));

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

// ---- 主题调色板（VS 2026 暗色 / 亮色） ----------------------------------------

struct LauncherPalette {
    alg_color bg;
    alg_color surface;
    alg_color surface_alt;
    alg_color card;
    alg_color card_hover;
    alg_color card_selected;
    alg_color border;
    alg_color border_focus;
    alg_color text;
    alg_color text_sub;
    alg_color text_muted;
    alg_color accent;
    alg_color accent_hover;
    alg_color accent_text;
    alg_color pill_bg;
    alg_color pill_border;
    alg_color pill_text;
    alg_color badge_exp_bg;
    alg_color badge_exp_text;
    alg_color badge_rec_bg;
    alg_color badge_rec_text;
    alg_color scroll_thumb;
};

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

// ============================================================================
//  阶段 0：品牌缓动闪屏（萌乐分层斜切缓动 + VS 2026 现代渐变折面）
// ============================================================================

struct SplashCanvasState {
    float       progress = 0.0f; // 0..1 动画主进度
    bool        light_theme = false;
    alg_image   logo_img = 0;
    const char* status_utf8 = nullptr;
    bool*       skip_flag = nullptr;
};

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

        // Logo 底座柔和光斑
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
        draw_text_px(canvas, self, "原生全栈中文开发套件 · Windows / Linux / Android / 鸿蒙",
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
        draw_text_px(canvas, self, OE_IDE "  ·  e26", brand_r,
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

// ============================================================================
//  自定义交互卡片（开始页右侧动作入口 + 配置页模板摘要卡）
// ============================================================================

struct LauncherActionState {
    const char* title = nullptr;
    const char* subtitle = nullptr;
    const char* glyph = nullptr;
    const char* shortcut = nullptr;
    alg_color   accent{122, 108, 240, 255};
    bool        light_theme = false;
    bool        hovered = false;
    bool        pressed = false;
    void (*on_click)(void*) = nullptr;
    void*       user = nullptr;
};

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

struct LauncherBannerState {
    int32_t template_index = 0;
    bool    light_theme = false;
    IdeApp* app = nullptr;
};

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

// ============================================================================
//  最近工程分组与格式化（今天 / 本周 / 本月 / 更早）
// ============================================================================

struct RecentRowItem {
    bool        is_header = false;
    std::string title;     // 分组名 或 工程文件名
    std::string path;      // 完整路径
    std::string dir_text;  // 所在目录
    std::string time_text; // "2026/12/31 18:32"
    bool        is_e26 = true;
};

struct TimeBucket {
    int32_t     group = 3; // 0=今天, 1=本周, 2=本月, 3=更早
    std::string formatted;
};

TimeBucket probe_file_time_bucket(const std::string& path_utf8) {
    TimeBucket tb{};
    std::error_code ec;
    const fs::path p = core::utf8_to_fs_path(path_utf8);
    if (!fs::exists(p, ec)) return tb;
    const auto ftime = fs::last_write_time(p, ec);
    if (ec) return tb;
    const auto sctp = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
        ftime - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
    const std::time_t tt = std::chrono::system_clock::to_time_t(sctp);
    std::tm lt{};
#ifdef _WIN32
    ::localtime_s(&lt, &tt);
#else
    ::localtime_r(&tt, &lt);
#endif
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%04d/%02d/%02d %02d:%02d",
                  lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday, lt.tm_hour, lt.tm_min);
    tb.formatted = buf;

    const std::time_t now_tt = std::time(nullptr);
    std::tm now_lt{};
#ifdef _WIN32
    ::localtime_s(&now_lt, &now_tt);
#else
    ::localtime_r(&now_tt, &now_lt);
#endif
    const double diff_sec = std::difftime(now_tt, tt);
    if (lt.tm_year == now_lt.tm_year && lt.tm_yday == now_lt.tm_yday) {
        tb.group = 0;
    } else if (diff_sec >= 0.0 && diff_sec < 7.0 * 86400.0) {
        tb.group = 1;
    } else if (lt.tm_year == now_lt.tm_year && lt.tm_mon == now_lt.tm_mon) {
        tb.group = 2;
    } else {
        tb.group = 3;
    }
    return tb;
}

// ============================================================================
//  VS 2026 风格三步启动与新建向导窗口实现
// ============================================================================

struct LauncherCtx {
    IdeApp&        app;
    alg_window     win = 0;
    alg_window     owner_win = 0;
    bool           light = false;
    bool           running = true;
    bool           has_start_page = true;
    LauncherPage   page = LauncherPage::Start;
    LauncherResult result{};

    alg_image      logo_img = 0;

    // 顶栏与页面宿主
    alg_widget root_col = 0;
    alg_widget header_row = 0;
    alg_widget header_title = 0;
    alg_widget header_sub = 0;
    alg_widget btn_theme = 0;
    alg_widget page_host = 0;
    alg_widget page_start = 0;
    alg_widget page_templates = 0;
    alg_widget page_configure = 0;
    alg_widget footer_row = 0;
    alg_widget footer_hint = 0;
    alg_widget btn_continue = 0;
    alg_widget btn_back = 0;
    alg_widget btn_next = 0;
    alg_widget btn_create = 0;

    // 页 0：开始
    alg_widget                 recent_search = 0;
    alg_widget                 recent_list = 0;
    std::vector<RecentRowItem> recent_rows;
    alg_widget                 act_create = 0;
    alg_widget                 act_open_file = 0;
    alg_widget                 act_open_dir = 0;
    alg_widget                 act_clone = 0;

    // 页 1：创建新工程（模板）
    alg_widget               recent_tpl_list = 0;
    std::vector<int32_t>     recent_tpl_indices;
    alg_widget               tpl_search = 0;
    alg_widget               cb_platform = 0;
    alg_widget               cb_category = 0;
    alg_widget               cb_status = 0;
    std::vector<std::string> platform_items;
    std::vector<std::string> category_items;
    std::vector<std::string> status_items;
    alg_widget               tpl_list = 0;
    std::vector<int32_t>     filtered_tpls;
    int32_t                  selected_tpl = 0;

    // 页 2：配置新工程
    alg_widget cfg_banner = 0;
    alg_widget cfg_name = 0;
    alg_widget cfg_dir = 0;
    alg_widget cfg_browse = 0;
    alg_widget cfg_preview = 0;
    alg_widget cfg_pkg_row = 0;
    alg_widget cfg_pkg = 0;
    alg_widget cfg_warn = 0;

    // 横向页面滑入缓动状态
    alg_timer anim_timer = 0;
    bool      anim_active = false;
    int32_t   anim_dir = 1; // +1 向右前进（从右滑入），-1 返回（从左滑入）
    float     anim_elapsed_ms = 0.0f;
    static constexpr float kAnimDurationMs = 210.0f;

    explicit LauncherCtx(IdeApp& a) : app(a), light(a.light_theme) {}
};

void style_button(alg_widget btn, const LauncherPalette& pal, bool primary, bool subtle = false) {
    if (!btn) return;
    alg_widget_set_font_size(btn, 12.5f);
    alg_widget_set_font_weight(btn, primary ? 600 : 500);
    alg_widget_set_style_number(btn, ALG_STYLE_BORDER_RADIUS, 5.0f, ALG_STYLE_ANY_STATE);
    if (primary) {
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, pal.accent, ALG_STATE_NORMAL);
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, pal.accent_hover, ALG_STATE_HOVER);
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, pal.accent, ALG_STATE_PRESSED);
        alg_widget_set_style_color_all(btn, ALG_STYLE_TEXT_COLOR, pal.accent_text);
        alg_widget_set_style_number(btn, ALG_STYLE_BORDER_WIDTH, 0.0f, ALG_STYLE_ANY_STATE);
    } else if (subtle) {
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, {0, 0, 0, 0}, ALG_STATE_NORMAL);
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, pal.card_hover, ALG_STATE_HOVER);
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, pal.card_selected, ALG_STATE_PRESSED);
        alg_widget_set_style_color_all(btn, ALG_STYLE_TEXT_COLOR, pal.text_sub);
        alg_widget_set_style_number(btn, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_color_all(btn, ALG_STYLE_BORDER_COLOR, pal.border);
    } else {
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, pal.card, ALG_STATE_NORMAL);
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, pal.card_hover, ALG_STATE_HOVER);
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, pal.card_selected, ALG_STATE_PRESSED);
        alg_widget_set_style_color_all(btn, ALG_STYLE_TEXT_COLOR, pal.text);
        alg_widget_set_style_number(btn, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_color_all(btn, ALG_STYLE_BORDER_COLOR, pal.border);
    }
}

void style_input(alg_widget ed, const LauncherPalette& pal) {
    if (!ed) return;
    alg_widget_set_font_size(ed, 12.5f);
    alg_widget_set_style_color_all(ed, ALG_STYLE_BACKGROUND, pal.surface);
    alg_widget_set_style_color_all(ed, ALG_STYLE_TEXT_COLOR, pal.text);
    alg_widget_set_style_color(ed, ALG_STYLE_BORDER_COLOR, pal.border, ALG_STATE_NORMAL);
    alg_widget_set_style_color(ed, ALG_STYLE_BORDER_COLOR, pal.border_focus, ALG_STATE_FOCUSED);
    alg_widget_set_style_number(ed, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ed, ALG_STYLE_BORDER_RADIUS, 5.0f, ALG_STYLE_ANY_STATE);
}

void style_combo(alg_widget cb, const LauncherPalette& pal) {
    if (!cb) return;
    alg_widget_set_font_size(cb, 12.0f);
    alg_widget_set_style_color_all(cb, ALG_STYLE_BACKGROUND, pal.surface);
    alg_widget_set_style_color_all(cb, ALG_STYLE_TEXT_COLOR, pal.text);
    alg_widget_set_style_color_all(cb, ALG_STYLE_BORDER_COLOR, pal.border);
    alg_widget_set_style_number(cb, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(cb, ALG_STYLE_BORDER_RADIUS, 5.0f, ALG_STYLE_ANY_STATE);
}

void style_listview(alg_widget lv, const LauncherPalette& pal, float row_h, bool border) {
    if (!lv) return;
    alg_widget_set_style_color_all(lv, ALG_STYLE_BACKGROUND, pal.surface);
    alg_widget_set_style_color_all(lv, ALG_STYLE_BORDER_COLOR, pal.border);
    alg_widget_set_style_number(lv, ALG_STYLE_BORDER_WIDTH, border ? 1.0f : 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(lv, ALG_STYLE_BORDER_RADIUS, 6.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(lv, ALGUI_STYLE_LIST_ROW_HEIGHT, row_h, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(lv, ALGUI_STYLE_LIST_HEADER_HEIGHT, 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_color_all(lv, ALGUI_STYLE_LIST_TEXT_COLOR, pal.text);
    alg_widget_set_style_color_all(lv, ALGUI_STYLE_LIST_HOVER_COLOR, pal.card_hover);
    alg_widget_set_style_color_all(lv, ALGUI_STYLE_LIST_SELECT_COLOR, pal.card_selected);
    alg_widget_set_style_number(lv, ALGUI_STYLE_SCROLLBAR_WIDTH, 5.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_color_all(lv, ALGUI_STYLE_SCROLLBAR_COLOR, pal.scroll_thumb);
}

// ---- 页 0：刷新最近打开工程列表 ------------------------------------------------

void rebuild_recent_projects(LauncherCtx& ctx) {
    ctx.recent_rows.clear();
    const char* raw_q = ctx.recent_search ? alg_widget_get_text(ctx.recent_search) : nullptr;
    const std::string q = to_lower_ascii(raw_q ? raw_q : "");

    std::array<std::vector<RecentRowItem>, 4> buckets;
    for (const std::string& p : ctx.app.recent_files) {
        if (p.empty()) continue;
        const fs::path fp = core::utf8_to_fs_path(p);
        const std::string name = core::fs_path_to_utf8(fp.filename());
        const std::string parent = core::fs_path_to_utf8(fp.parent_path());
        if (!q.empty() && !contains_ci(name, q) && !contains_ci(p, q)) continue;
        const TimeBucket tb = probe_file_time_bucket(p);
        RecentRowItem item{};
        item.is_header = false;
        item.title = name.empty() ? p : name;
        item.path = p;
        item.dir_text = parent.empty() ? p : parent;
        item.time_text = tb.formatted;
        const std::string ext = to_lower_ascii(core::fs_path_to_utf8(fp.extension()));
        item.is_e26 = (ext == ".eproj" || ext == ".ez");
        buckets[static_cast<size_t>(std::clamp(tb.group, 0, 3))].push_back(std::move(item));
    }

    static constexpr const char* kGroupNames[4] = {"今天", "本周", "本月", "更早"};
    for (size_t g = 0; g < 4; ++g) {
        if (buckets[g].empty()) continue;
        RecentRowItem hdr{};
        hdr.is_header = true;
        hdr.title = kGroupNames[g];
        ctx.recent_rows.push_back(std::move(hdr));
        for (auto& it : buckets[g]) ctx.recent_rows.push_back(std::move(it));
    }

    algui_list_view_clear_rows(ctx.recent_list);
    if (ctx.recent_rows.empty()) {
        RecentRowItem empty{};
        empty.is_header = true;
        empty.title = q.empty() ? "暂无最近打开的工程，请从右侧「创建新工程」或「打开已有工程」开始"
                                : "没有匹配搜索条件的最近工程";
        ctx.recent_rows.push_back(std::move(empty));
    }
    for (const auto& r : ctx.recent_rows) {
        const char* cell = r.title.c_str();
        (void)algui_list_view_add_row(ctx.recent_list, &cell, 1);
    }
    // 自动选中第一个非分组行
    for (int32_t i = 0; i < static_cast<int32_t>(ctx.recent_rows.size()); ++i) {
        if (!ctx.recent_rows[static_cast<size_t>(i)].is_header) {
            algui_list_view_set_selected(ctx.recent_list, i);
            break;
        }
    }
}

int32_t ALG_CALL draw_recent_project_row(alg_widget self, alg_canvas* c, int32_t id,
                                         const alg_rect* rr, void* user) {
    auto* ctx = static_cast<LauncherCtx*>(user);
    if (!ctx || !c || !rr || id < 0 || static_cast<size_t>(id) >= ctx->recent_rows.size()) return 0;
    const RecentRowItem& item = ctx->recent_rows[static_cast<size_t>(id)];
    const LauncherPalette pal = make_launcher_palette(ctx->light);

    if (item.is_header) {
        // 分组头覆盖行底色，避免被选中高亮
        alg_canvas_fill_rect(c, rr, pal.surface);
        const alg_rect hr{rr->x + 12.0f, rr->y + rr->h - 24.0f, rr->w - 24.0f, 20.0f};
        const std::string label = (ctx->recent_rows.size() == 1u) ? item.title : ("▾  " + item.title);
        draw_text_px(c, self, label.c_str(), hr, pal.text_muted, 12.0f, 600,
                     ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
        return 1;
    }

    // 左侧工程格式徽章
    const alg_rect ib{rr->x + 14.0f, rr->y + (rr->h - 32.0f) * 0.5f, 32.0f, 32.0f};
    const alg_color badge_c = item.is_e26 ? pal.accent : alg_color{56, 146, 224, 255};
    alg_canvas_fill_round_rect(c, &ib, 6.0f, with_alpha(badge_c, ctx->light ? 0.14f : 0.22f));
    draw_text_px(c, self, item.is_e26 ? "e26" : ".e", ib, badge_c, 10.5f, 700,
                 ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);

    const float tx = ib.x + ib.w + 12.0f;
    const float time_w = item.time_text.empty() ? 0.0f : 118.0f;
    const float name_w = std::max(60.0f, rr->x + rr->w - tx - time_w - 14.0f);
    const alg_rect nr{tx, rr->y + 8.0f, name_w, 19.0f};
    draw_text_px(c, self, item.title.c_str(), nr, pal.text, 13.0f, 600,
                 ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);

    if (!item.time_text.empty()) {
        const alg_rect tm_r{rr->x + rr->w - time_w - 12.0f, rr->y + 8.0f, time_w, 19.0f};
        draw_text_px(c, self, item.time_text.c_str(), tm_r, pal.text_muted, 11.0f, 400,
                     ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE);
    }

    const alg_rect dr{tx, rr->y + 28.0f, std::max(60.0f, rr->x + rr->w - tx - 14.0f), 17.0f};
    draw_text_px(c, self, item.dir_text.c_str(), dr, pal.text_muted, 11.5f, 400,
                 ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
    return 1;
}

// ---- 页 1：刷新最近模板与筛选模板富卡片 ---------------------------------------

void rebuild_recent_templates(LauncherCtx& ctx) {
    ctx.recent_tpl_indices.clear();
    for (const std::string& key : ctx.app.general_settings.recent_templates) {
        const int32_t idx = find_template_index_by_key(key);
        if (idx >= 0 &&
            std::find(ctx.recent_tpl_indices.begin(), ctx.recent_tpl_indices.end(), idx) ==
                ctx.recent_tpl_indices.end()) {
            ctx.recent_tpl_indices.push_back(idx);
        }
    }
    // 首次使用时预置精选常用模板，确保左侧列表开箱即用且不空洞
    static constexpr const char* kDefaults[] = {
        "WinForm", "UniversalApp", "AndroidNativeApp", "HarmonyNativeApp", "WinConsole", "WinDll"
    };
    for (const char* k : kDefaults) {
        if (ctx.recent_tpl_indices.size() >= 6u) break;
        const int32_t idx = find_template_index_by_key(k);
        if (idx >= 0 &&
            std::find(ctx.recent_tpl_indices.begin(), ctx.recent_tpl_indices.end(), idx) ==
                ctx.recent_tpl_indices.end()) {
            ctx.recent_tpl_indices.push_back(idx);
        }
    }

    algui_list_view_clear_rows(ctx.recent_tpl_list);
    for (int32_t idx : ctx.recent_tpl_indices) {
        const char* cell = kTemplates[idx].title;
        (void)algui_list_view_add_row(ctx.recent_tpl_list, &cell, 1);
    }
}

void rebuild_filtered_templates(LauncherCtx& ctx) {
    ctx.filtered_tpls.clear();
    const char* raw_q = ctx.tpl_search ? alg_widget_get_text(ctx.tpl_search) : nullptr;
    const std::string q = to_lower_ascii(raw_q ? raw_q : "");

    const int32_t p_sel = ctx.cb_platform ? algui_combo_box_selected(ctx.cb_platform) : 0;
    const int32_t c_sel = ctx.cb_category ? algui_combo_box_selected(ctx.cb_category) : 0;
    const int32_t s_sel = ctx.cb_status ? algui_combo_box_selected(ctx.cb_status) : 0;

    const std::string_view p_want = (p_sel > 0 && static_cast<size_t>(p_sel) < ctx.platform_items.size())
                                        ? std::string_view(ctx.platform_items[static_cast<size_t>(p_sel)])
                                        : std::string_view();
    const std::string_view c_want = (c_sel > 0 && static_cast<size_t>(c_sel) < ctx.category_items.size())
                                        ? std::string_view(ctx.category_items[static_cast<size_t>(c_sel)])
                                        : std::string_view();

    for (int32_t i = 0; i < kTemplateCount; ++i) {
        const auto& tpl = kTemplates[i];
        if (!p_want.empty() && p_want != tpl.platform) continue;
        if (!c_want.empty() && c_want != tpl.category) continue;
        if (s_sel == 1 && tpl.experimental) continue;
        if (s_sel == 2 && !tpl.experimental) continue;
        if (!q.empty()) {
            bool hit = contains_ci(tpl.title, q) || contains_ci(tpl.desc, q) ||
                       contains_ci(tpl.platform, q) || contains_ci(tpl.category, q) ||
                       contains_ci(tpl.key, q);
            for (int32_t ti = 0; !hit && ti < tpl.tag_count; ++ti) {
                if (tpl.tags[static_cast<size_t>(ti)]) hit = contains_ci(tpl.tags[static_cast<size_t>(ti)], q);
            }
            if (!hit) continue;
        }
        ctx.filtered_tpls.push_back(i);
    }

    algui_list_view_clear_rows(ctx.tpl_list);
    int32_t sel_row = -1;
    for (int32_t row = 0; row < static_cast<int32_t>(ctx.filtered_tpls.size()); ++row) {
        const int32_t idx = ctx.filtered_tpls[static_cast<size_t>(row)];
        const char* cell = kTemplates[idx].title;
        (void)algui_list_view_add_row(ctx.tpl_list, &cell, 1);
        if (idx == ctx.selected_tpl) sel_row = row;
    }
    if (sel_row < 0 && !ctx.filtered_tpls.empty()) {
        sel_row = 0;
        ctx.selected_tpl = ctx.filtered_tpls[0];
    }
    if (sel_row >= 0) {
        algui_list_view_set_selected(ctx.tpl_list, sel_row);
    }
    if (ctx.btn_next) {
        alg_widget_set_enabled(ctx.btn_next, ctx.filtered_tpls.empty() ? 0 : 1);
    }
    if (ctx.footer_hint && ctx.page == LauncherPage::Templates) {
        if (!ctx.filtered_tpls.empty()) {
            const std::string tip = std::string("已选模板：") + kTemplates[ctx.selected_tpl].title;
            alg_widget_set_text(ctx.footer_hint, tip.c_str());
        } else {
            alg_widget_set_text(ctx.footer_hint, "没有匹配的模板，请调整搜索词或筛选条件");
        }
    }
}

int32_t ALG_CALL draw_recent_tpl_row(alg_widget self, alg_canvas* c, int32_t id,
                                     const alg_rect* rr, void* user) {
    auto* ctx = static_cast<LauncherCtx*>(user);
    if (!ctx || !c || !rr || id < 0 || static_cast<size_t>(id) >= ctx->recent_tpl_indices.size()) return 0;
    const int32_t tidx = ctx->recent_tpl_indices[static_cast<size_t>(id)];
    const auto& tpl = kTemplates[tidx];
    const LauncherPalette pal = make_launcher_palette(ctx->light);

    const bool is_sel = (algui_list_view_selected(self) == id);
    if (is_sel) {
        const alg_rect br{rr->x + 1.0f, rr->y + 1.0f, rr->w - 2.0f, rr->h - 2.0f};
        alg_canvas_stroke_round_rect(c, &br, 4.0f, pal.border_focus, 1.25f);
    }

    const alg_rect ib{rr->x + 10.0f, rr->y + (rr->h - 24.0f) * 0.5f, 24.0f, 24.0f};
    alg_canvas_fill_round_rect(c, &ib, 5.0f, with_alpha(tpl.accent, ctx->light ? 0.14f : 0.22f));
    if (alg_image ico = ctx->app.icon(tpl.icon)) {
        const alg_rect ir{ib.x + 4.0f, ib.y + 4.0f, 16.0f, 16.0f};
        alg_canvas_draw_image_rect(c, ico, &ir, nullptr, 255);
    }

    const float tag_w = std::max(44.0f, approx_text_width_px(c, self, tpl.short_tag, 10.5f) + 14.0f);
    const alg_rect tag_r{rr->x + rr->w - tag_w - 10.0f, rr->y + (rr->h - 20.0f) * 0.5f, tag_w, 20.0f};
    alg_canvas_fill_round_rect(c, &tag_r, 4.0f, pal.pill_bg);
    alg_canvas_stroke_round_rect(c, &tag_r, 4.0f, pal.pill_border, 1.0f);
    draw_text_px(c, self, tpl.short_tag, tag_r, pal.pill_text, 10.5f, 500,
                 ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);

    const float tx = ib.x + ib.w + 10.0f;
    const alg_rect tr{tx, rr->y, std::max(40.0f, tag_r.x - tx - 8.0f), rr->h};
    draw_text_px(c, self, tpl.title, tr, pal.text, 12.5f, is_sel ? 600 : 500,
                 ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
    return 1;
}

int32_t ALG_CALL draw_template_card_row(alg_widget self, alg_canvas* c, int32_t id,
                                        const alg_rect* rr, void* user) {
    auto* ctx = static_cast<LauncherCtx*>(user);
    if (!ctx || !c || !rr || id < 0 || static_cast<size_t>(id) >= ctx->filtered_tpls.size()) return 0;
    const int32_t tidx = ctx->filtered_tpls[static_cast<size_t>(id)];
    const auto& tpl = kTemplates[tidx];
    const LauncherPalette pal = make_launcher_palette(ctx->light);

    const bool is_sel = (algui_list_view_selected(self) == id);
    const alg_rect card{rr->x + 6.0f, rr->y + 4.0f, rr->w - 14.0f, rr->h - 8.0f};
    if (is_sel) {
        alg_canvas_fill_round_rect(c, &card, 6.0f, pal.card_selected);
        alg_canvas_stroke_round_rect(c, &card, 6.0f, pal.border_focus, 1.5f);
    } else {
        // 细分割底线
        const alg_rect sep{card.x + 48.0f, rr->y + rr->h - 1.0f, std::max(0.0f, card.w - 48.0f), 1.0f};
        alg_canvas_fill_rect(c, &sep, with_alpha(pal.border, 0.45f));
    }

    // 左侧图标容器
    const alg_rect ib{card.x + 12.0f, card.y + 12.0f, 38.0f, 38.0f};
    alg_canvas_fill_round_rect(c, &ib, 8.0f, with_alpha(tpl.accent, ctx->light ? 0.14f : 0.22f));
    if (alg_image ico = ctx->app.icon(tpl.icon)) {
        const alg_rect ir{ib.x + 8.0f, ib.y + 8.0f, 22.0f, 22.0f};
        alg_canvas_draw_image_rect(c, ico, &ir, nullptr, 255);
    }

    const float tx = ib.x + ib.w + 14.0f;
    const float right_edge = card.x + card.w - 12.0f;
    float title_right = right_edge;
    if (tpl.badge && *tpl.badge) {
        const float bw = 54.0f;
        const alg_rect br{right_edge - bw, card.y + 10.0f, bw, 20.0f};
        alg_canvas_fill_round_rect(c, &br, 4.0f, tpl.experimental ? pal.badge_exp_bg : pal.badge_rec_bg);
        draw_text_px(c, self, tpl.badge, br, tpl.experimental ? pal.badge_exp_text : pal.badge_rec_text,
                     10.5f, 600, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
        title_right = br.x - 8.0f;
    }

    const alg_rect tr{tx, card.y + 9.0f, std::max(40.0f, title_right - tx), 21.0f};
    draw_text_px(c, self, tpl.title, tr, pal.text, 13.5f, 700, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);

    const alg_rect dr{tx, card.y + 31.0f, std::max(40.0f, right_edge - tx), 20.0f};
    draw_text_px(c, self, tpl.desc, dr, pal.text_sub, 11.5f, 400, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);

    // 底部标签胶囊行
    float px = tx;
    const float py = card.y + card.h - 24.0f;
    for (int32_t i = 0; i < tpl.tag_count; ++i) {
        const char* tag = tpl.tags[static_cast<size_t>(i)];
        if (!tag || !*tag) continue;
        const float w = std::max(36.0f, approx_text_width_px(c, self, tag, 10.5f) + 14.0f);
        if (px + w > right_edge) break;
        const alg_rect pr{px, py, w, 19.0f};
        alg_canvas_fill_round_rect(c, &pr, 4.0f, pal.pill_bg);
        alg_canvas_stroke_round_rect(c, &pr, 4.0f, pal.pill_border, 1.0f);
        draw_text_px(c, self, tag, pr, pal.pill_text, 10.5f, 500, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
        px += w + 6.0f;
    }
    return 1;
}

// ---- 页 2：配置页状态刷新 -----------------------------------------------------

void refresh_configure_page(LauncherCtx& ctx) {
    const int32_t idx = std::clamp(ctx.selected_tpl, 0, kTemplateCount - 1);
    const auto& tpl = kTemplates[idx];
    if (ctx.cfg_banner) {
        if (auto* bs = static_cast<LauncherBannerState*>(alg_widget_user_data(ctx.cfg_banner))) {
            bs->template_index = idx;
            bs->light_theme = ctx.light;
        }
        alg_widget_invalidate(ctx.cfg_banner);
    }
    const bool is_mobile = (tpl.kind == core::ProjectTemplateKind::AndroidNativeApp ||
                            tpl.kind == core::ProjectTemplateKind::HarmonyNativeApp);
    if (ctx.cfg_pkg_row) {
        alg_widget_set_visible(ctx.cfg_pkg_row, is_mobile ? 1 : 0);
    }

    const char* raw_name = ctx.cfg_name ? alg_widget_get_text(ctx.cfg_name) : nullptr;
    const char* raw_dir  = ctx.cfg_dir ? alg_widget_get_text(ctx.cfg_dir) : nullptr;
    std::string name = raw_name ? raw_name : "";
    std::string dir  = raw_dir ? raw_dir : "";
    while (!name.empty() && (name.front() == ' ' || name.front() == '\t')) name.erase(name.begin());
    while (!name.empty() && (name.back() == ' ' || name.back() == '\t')) name.pop_back();
    while (!dir.empty() && (dir.front() == ' ' || dir.front() == '\t')) dir.erase(dir.begin());
    while (!dir.empty() && (dir.back() == ' ' || dir.back() == '\t')) dir.pop_back();

    if (ctx.cfg_preview) {
        if (dir.empty()) {
            alg_widget_set_text(
                ctx.cfg_preview,
                is_mobile
                    ? "位置留空：将先在内存新建临时移动原生工程，保存时可选择磁盘目录生成 .eproj 与 src/*.ui.ez。"
                    : "位置留空：将直接新建内存临时工程，随时可按 Ctrl+S 保存到磁盘。");
        } else {
            const std::string eff_name = name.empty() ? "新建程序" : name;
            const std::string msg = "将在目标目录生成：" + dir + "  (" + eff_name + ".eproj)";
            alg_widget_set_text(ctx.cfg_preview, msg.c_str());
        }
    }
    if (ctx.cfg_warn) {
        alg_widget_set_text(ctx.cfg_warn, name.empty() ? "工程名称不能为空（默认使用“新建程序”）" : "");
    }
}

// ---- 页面切换与横向滑入缓动 ---------------------------------------------------

alg_widget page_widget_of(const LauncherCtx& ctx, LauncherPage p) noexcept {
    switch (p) {
        case LauncherPage::Start:     return ctx.page_start;
        case LauncherPage::Templates: return ctx.page_templates;
        case LauncherPage::Configure: return ctx.page_configure;
    }
    return ctx.page_start;
}

void layout_launcher_pages(LauncherCtx& ctx, float slide_offset_x) {
    if (!ctx.page_host) return;
    alg_widget cur = page_widget_of(ctx, ctx.page);
    if (!cur) return;
    const bool settled = (std::fabs(slide_offset_x) <= 0.25f);
    alg_widget_set_style_number(cur, ALGUI_STYLE_FILL_PARENT, settled ? 1.0f : 0.0f, ALG_STYLE_ANY_STATE);
    const alg_rect host = alg_widget_get_bounds(ctx.page_host);
    if (host.w <= 1.0f || host.h <= 1.0f) return;
    const alg_rect active_r{host.x + slide_offset_x, host.y, host.w, host.h};
    alg_widget_set_bounds(cur, &active_r);
}

void sync_launcher_chrome(LauncherCtx& ctx) {
    const bool is_start = (ctx.page == LauncherPage::Start);
    const bool is_tpl   = (ctx.page == LauncherPage::Templates);
    const bool is_cfg   = (ctx.page == LauncherPage::Configure);

    if (ctx.page_start)     alg_widget_set_visible(ctx.page_start, is_start ? 1 : 0);
    if (ctx.page_templates) alg_widget_set_visible(ctx.page_templates, is_tpl ? 1 : 0);
    if (ctx.page_configure) alg_widget_set_visible(ctx.page_configure, is_cfg ? 1 : 0);

    if (ctx.header_title) {
        alg_widget_set_text(ctx.header_title,
                            is_start ? OE_PRODUCT
                            : is_tpl ? "创建新工程"
                                     : "配置新工程");
    }
    if (ctx.header_sub) {
        alg_widget_set_text(ctx.header_sub,
                            is_start ? (OE_VERSION_LABEL "  ·  快速打开最近工程或开始新项目")
                            : is_tpl ? "步骤 1 / 2  ·  筛选并选择适合目标平台的工程模板"
                                     : "步骤 2 / 2  ·  设置工程名称、存放位置与目标参数");
    }

    if (ctx.btn_continue) alg_widget_set_visible(ctx.btn_continue, is_start ? 1 : 0);
    if (ctx.btn_back)     alg_widget_set_visible(ctx.btn_back, (is_cfg || (is_tpl && ctx.has_start_page)) ? 1 : 0);
    if (ctx.btn_next)     alg_widget_set_visible(ctx.btn_next, is_tpl ? 1 : 0);
    if (ctx.btn_create)   alg_widget_set_visible(ctx.btn_create, is_cfg ? 1 : 0);

    if (ctx.footer_hint) {
        if (is_start) {
            alg_widget_set_text(ctx.footer_hint, "双击左侧工程立即打开  ·  支持 .eproj 与传统 .e 工程");
        } else if (is_tpl) {
            const std::string tip = ctx.filtered_tpls.empty()
                ? std::string("没有匹配的模板，请调整搜索词或筛选条件")
                : (std::string("已选模板：") + kTemplates[ctx.selected_tpl].title);
            alg_widget_set_text(ctx.footer_hint, tip.c_str());
        } else {
            alg_widget_set_text(ctx.footer_hint, "按 Enter 快速创建  ·  按 Esc 返回上一步");
        }
    }
    if (is_cfg) refresh_configure_page(ctx);
}

void switch_launcher_page(LauncherCtx& ctx, LauncherPage target, bool animate) {
    if (target == ctx.page && !animate) {
        sync_launcher_chrome(ctx);
        layout_launcher_pages(ctx, 0.0f);
        return;
    }
    ctx.anim_dir = (static_cast<int32_t>(target) >= static_cast<int32_t>(ctx.page)) ? 1 : -1;
    ctx.page = target;
    sync_launcher_chrome(ctx);
    if (animate) {
        ctx.anim_active = true;
        ctx.anim_elapsed_ms = 0.0f;
        layout_launcher_pages(ctx, static_cast<float>(ctx.anim_dir) * 56.0f);
    } else {
        ctx.anim_active = false;
        layout_launcher_pages(ctx, 0.0f);
    }
    if (ctx.page_host) alg_widget_invalidate(ctx.page_host);
}

void apply_launcher_theme(LauncherCtx& ctx) {
    const LauncherPalette pal = make_launcher_palette(ctx.light);
    alg_window_set_background_color(ctx.win, pal.bg);
#ifdef _WIN32
    apply_win32_window_polish(ctx.win, !ctx.light, true);
#endif
    if (ctx.root_col)   alg_widget_set_style_color_all(ctx.root_col, ALG_STYLE_BACKGROUND, pal.bg);
    if (ctx.header_row) alg_widget_set_style_color_all(ctx.header_row, ALG_STYLE_BACKGROUND, pal.bg);
    if (ctx.footer_row) {
        alg_widget_set_style_color_all(ctx.footer_row, ALG_STYLE_BACKGROUND, pal.surface_alt);
        alg_widget_set_style_color_all(ctx.footer_row, ALG_STYLE_BORDER_COLOR, pal.border);
        alg_widget_set_style_number(ctx.footer_row, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    }
    if (ctx.header_title) alg_widget_set_style_color_all(ctx.header_title, ALG_STYLE_TEXT_COLOR, pal.text);
    if (ctx.header_sub)   alg_widget_set_style_color_all(ctx.header_sub, ALG_STYLE_TEXT_COLOR, pal.text_muted);
    if (ctx.footer_hint)  alg_widget_set_style_color_all(ctx.footer_hint, ALG_STYLE_TEXT_COLOR, pal.text_muted);
    if (ctx.btn_theme) {
        alg_widget_set_text(ctx.btn_theme, ctx.light ? "暗色主题" : "亮色主题");
        style_button(ctx.btn_theme, pal, false, true);
    }

    style_button(ctx.btn_continue, pal, false, true);
    style_button(ctx.btn_back, pal, false, false);
    style_button(ctx.btn_next, pal, true, false);
    style_button(ctx.btn_create, pal, true, false);
    style_button(ctx.cfg_browse, pal, false, false);

    style_input(ctx.recent_search, pal);
    style_input(ctx.tpl_search, pal);
    style_input(ctx.cfg_name, pal);
    style_input(ctx.cfg_dir, pal);
    style_input(ctx.cfg_pkg, pal);

    style_combo(ctx.cb_platform, pal);
    style_combo(ctx.cb_category, pal);
    style_combo(ctx.cb_status, pal);

    style_listview(ctx.recent_list, pal, 54.0f, true);
    style_listview(ctx.recent_tpl_list, pal, 46.0f, true);
    style_listview(ctx.tpl_list, pal, 88.0f, true);

    for (alg_widget act : {ctx.act_create, ctx.act_open_file, ctx.act_open_dir, ctx.act_clone}) {
        if (!act) continue;
        if (auto* st = static_cast<LauncherActionState*>(alg_widget_user_data(act))) {
            st->light_theme = ctx.light;
        }
        alg_widget_invalidate(act);
    }
    if (ctx.cfg_banner) {
        if (auto* bs = static_cast<LauncherBannerState*>(alg_widget_user_data(ctx.cfg_banner))) {
            bs->light_theme = ctx.light;
        }
        alg_widget_invalidate(ctx.cfg_banner);
    }
    if (ctx.cfg_preview) alg_widget_set_style_color_all(ctx.cfg_preview, ALG_STYLE_TEXT_COLOR, pal.text_sub);
    if (ctx.cfg_warn)    alg_widget_set_style_color_all(ctx.cfg_warn, ALG_STYLE_TEXT_COLOR, {226, 94, 86, 255});

    // 同步页面内所有普通标签文本色
    std::function<void(alg_widget)> recolor_labels = [&](alg_widget w) {
        if (!w) return;
        const int32_t kind = alg_widget_kind_of(w);
        if (kind == ALG_WIDGET_LABEL && w != ctx.header_title && w != ctx.header_sub &&
            w != ctx.footer_hint && w != ctx.cfg_preview && w != ctx.cfg_warn) {
            alg_widget_set_style_color_all(w, ALG_STYLE_TEXT_COLOR, pal.text);
        }
        const int32_t n = alg_widget_child_count(w);
        for (int32_t i = 0; i < n; ++i) recolor_labels(alg_widget_child_at(w, i));
    };
    recolor_labels(ctx.page_host);
    alg_widget_invalidate(alg_window_root(ctx.win));
}

void finish_create_project(LauncherCtx& ctx) {
    const int32_t idx = std::clamp(ctx.selected_tpl, 0, kTemplateCount - 1);
    const char* raw_name = ctx.cfg_name ? alg_widget_get_text(ctx.cfg_name) : nullptr;
    const char* raw_dir  = ctx.cfg_dir ? alg_widget_get_text(ctx.cfg_dir) : nullptr;
    const char* raw_pkg  = ctx.cfg_pkg ? alg_widget_get_text(ctx.cfg_pkg) : nullptr;

    std::string name = raw_name ? raw_name : "";
    std::string dir  = raw_dir ? raw_dir : "";
    std::string pkg  = raw_pkg ? raw_pkg : "";
    auto trim = [](std::string& s) {
        while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.erase(s.begin());
        while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.pop_back();
    };
    trim(name);
    trim(dir);
    trim(pkg);
    if (name.empty()) name = "新建程序";

    ctx.result.action = LauncherAction::CreateProject;
    ctx.result.template_kind = kTemplates[idx].kind;
    ctx.result.project_name = std::move(name);
    ctx.result.project_dir = std::move(dir);
    ctx.result.mobile_package = std::move(pkg);
    ctx.running = false;
}

void build_launcher_ui(LauncherCtx& ctx) {
    alg_widget root = alg_window_root(ctx.win);
    auto root_col = algui::column(algui::Ui(root)).fill_parent(true).gap(0.0f);
    ctx.root_col = root_col.handle();

    // ---- 顶栏（68px） ----
    auto hdr = algui::row(algui::Ui(ctx.root_col)).gap(12.0f).padding(16.0f, 24.0f, 10.0f, 24.0f);
    algui::layout_item(hdr.handle()).height(68.0f);
    alg_widget_set_style_string(hdr.handle(), ALGUI_STYLE_ALIGN_ITEMS, "center", ALG_STYLE_ANY_STATE);
    ctx.header_row = hdr.handle();

    auto title_col = algui::column(algui::Ui(ctx.header_row)).gap(2.0f);
    algui::layout_item(title_col.handle()).flex_grow(1.0f).height(46.0f);
    {
        alg_widget t = alg_label_create(title_col.handle(), &kZeroRect, OE_PRODUCT);
        alg_widget_set_font_size(t, 21.0f);
        alg_widget_set_font_weight(t, 700);
        alg_widget_set_text_align(t, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
        algui::layout_item(t).height(26.0f);
        ctx.header_title = t;

        alg_widget s = alg_label_create(title_col.handle(), &kZeroRect, "");
        alg_widget_set_font_size(s, 12.0f);
        alg_widget_set_text_align(s, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
        algui::layout_item(s).height(18.0f);
        ctx.header_sub = s;
    }

    ctx.btn_theme = alg_button_create(ctx.header_row, &kZeroRect, "亮色主题");
    algui::layout_item(ctx.btn_theme).width(84.0f).height(28.0f);
    alg_widget_on_click(ctx.btn_theme, [](alg_widget, void* u) {
        auto& c = *static_cast<LauncherCtx*>(u);
        c.light = !c.light;
        if (c.app.light_theme != c.light) {
            toggle_ide_theme(c.app);
        }
        apply_launcher_theme(c);
    }, &ctx);

    // ---- 页面容器宿主（承载 3 页并在切换时平滑横向滑动） ----
    ctx.page_host = alg_container_create(ctx.root_col, &kZeroRect);
    alg_widget_set_clip_children(ctx.page_host, 1);
    algui::layout_item(ctx.page_host).flex_grow(1.0f);

    // ==================== 页 0：开始（VS 2026 Start Page） ====================
    {
        auto p0 = algui::row(algui::Ui(ctx.page_host)).fill_parent(true).gap(28.0f).padding(4.0f, 24.0f, 16.0f, 24.0f);
        ctx.page_start = p0.handle();

        // 左侧：最近打开的工程
        auto left = algui::column(algui::Ui(ctx.page_start)).gap(10.0f);
        algui::layout_item(left.handle()).flex_grow(1.0f);

        alg_widget lbl = alg_label_create(left.handle(), &kZeroRect, "打开最近使用的工程");
        alg_widget_set_font_size(lbl, 14.5f);
        alg_widget_set_font_weight(lbl, 600);
        algui::layout_item(lbl).height(22.0f);

        ctx.recent_search = alg_widget_create_ex(left.handle(), ALGUI_CLASS_EDIT_BOX, &kZeroRect);
        alg_widget_set_style_string(ctx.recent_search, "placeholder", "搜索最近使用的工程名称或路径...", ALG_STYLE_ANY_STATE);
        algui::layout_item(ctx.recent_search).height(32.0f);
        algui_edit_box_on_change(ctx.recent_search, [](alg_widget, void* u) {
            rebuild_recent_projects(*static_cast<LauncherCtx*>(u));
        }, &ctx);

        ctx.recent_list = alg_widget_create_ex(left.handle(), ALGUI_CLASS_LIST_VIEW, &kZeroRect);
        algui::layout_item(ctx.recent_list).flex_grow(1.0f);
        {
            const float cw[1] = {0.0f};
            const char* ct[1] = {"最近工程"};
            algui_list_view_set_columns(ctx.recent_list, cw, ct, 1);
            algui_list_view_on_draw_row(ctx.recent_list, &draw_recent_project_row, &ctx);
            algui_list_view_on_activate(ctx.recent_list, [](alg_widget, int32_t row, void* u) {
                auto& c = *static_cast<LauncherCtx*>(u);
                if (row < 0 || static_cast<size_t>(row) >= c.recent_rows.size()) return;
                const auto& item = c.recent_rows[static_cast<size_t>(row)];
                if (item.is_header || item.path.empty()) return;
                c.result.action = LauncherAction::OpenProjectFile;
                c.result.project_path = item.path;
                c.running = false;
            }, &ctx);
        }

        // 右侧：快速开始动作卡片
        auto right = algui::column(algui::Ui(ctx.page_start)).gap(10.0f);
        algui::layout_item(right.handle()).width(310.0f);

        alg_widget rlbl = alg_label_create(right.handle(), &kZeroRect, "开始");
        alg_widget_set_font_size(rlbl, 14.5f);
        alg_widget_set_font_weight(rlbl, 600);
        algui::layout_item(rlbl).height(22.0f);

        auto make_action = [&](const char* title, const char* sub, const char* glyph,
                               const char* key, alg_color accent, void (*cb)(void*)) -> alg_widget {
            alg_widget w = alg_widget_create_ex(right.handle(), kLauncherActionClass, &kZeroRect);
            algui::layout_item(w).height(62.0f);
            if (auto* st = static_cast<LauncherActionState*>(alg_widget_user_data(w))) {
                st->title = title;
                st->subtitle = sub;
                st->glyph = glyph;
                st->shortcut = key;
                st->accent = accent;
                st->light_theme = ctx.light;
                st->on_click = cb;
                st->user = &ctx;
            }
            return w;
        };

        ctx.act_create = make_action(
            "创建新工程", "选择桌面、全平台或安卓/鸿蒙原生模板", "+", "N",
            {122, 108, 240, 255},
            [](void* u) { switch_launcher_page(*static_cast<LauncherCtx*>(u), LauncherPage::Templates, true); });

        ctx.act_open_file = make_action(
            "打开已有工程", "打开本地 .eproj 或经典 .e 工程文件", "↗", "P",
            {58, 152, 242, 255},
            [](void* u) {
                auto& c = *static_cast<LauncherCtx*>(u);
                c.result.action = LauncherAction::OpenProjectDialog;
                c.running = false;
            });

        ctx.act_open_dir = make_action(
            "打开工程目录", "选择包含 .eproj 或源码的本地文件夹", "▤", "F",
            {230, 162, 54, 255},
            [](void* u) {
                auto& c = *static_cast<LauncherCtx*>(u);
                std::string picked;
                if (pick_native_folder(c.app, "选择易镜工程目录", picked) && !picked.empty()) {
                    // 优先在所选目录中查找 .eproj / .e 文件
                    std::error_code ec;
                    std::string found_proj;
                    for (const auto& entry : fs::directory_iterator(core::utf8_to_fs_path(picked), ec)) {
                        if (!entry.is_regular_file(ec)) continue;
                        const std::string ext = to_lower_ascii(core::fs_path_to_utf8(entry.path().extension()));
                        if (ext == ".eproj" || ext == ".e") {
                            found_proj = core::fs_path_to_utf8(entry.path());
                            if (ext == ".eproj") break;
                        }
                    }
                    if (!found_proj.empty()) {
                        c.result.action = LauncherAction::OpenProjectFile;
                        c.result.project_path = std::move(found_proj);
                    } else {
                        c.result.action = LauncherAction::OpenFolderDialog;
                        c.result.project_dir = std::move(picked);
                    }
                    c.running = false;
                }
            });

        ctx.act_clone = make_action(
            "从 Git 克隆存储库", "输入远端仓库 URL 拉取工程并打开", "⎇", "C",
            {44, 184, 138, 255},
            [](void* u) {
                auto& c = *static_cast<LauncherCtx*>(u);
                c.result.action = LauncherAction::CloneGitRepo;
                c.running = false;
            });
    }

    // ==================== 页 1：创建新工程（VS 2026 富卡片页） ====================
    {
        auto p1 = algui::row(algui::Ui(ctx.page_host)).fill_parent(true).gap(22.0f).padding(4.0f, 24.0f, 14.0f, 24.0f);
        ctx.page_templates = p1.handle();

        // 左侧：最近使用的工程模板
        auto left = algui::column(algui::Ui(ctx.page_templates)).gap(10.0f);
        algui::layout_item(left.handle()).width(276.0f);

        alg_widget lbl = alg_label_create(left.handle(), &kZeroRect, "最近使用的工程模板");
        alg_widget_set_font_size(lbl, 14.0f);
        alg_widget_set_font_weight(lbl, 600);
        algui::layout_item(lbl).height(22.0f);

        ctx.recent_tpl_list = alg_widget_create_ex(left.handle(), ALGUI_CLASS_LIST_VIEW, &kZeroRect);
        algui::layout_item(ctx.recent_tpl_list).flex_grow(1.0f);
        {
            const float cw[1] = {0.0f};
            const char* ct[1] = {"最近模板"};
            algui_list_view_set_columns(ctx.recent_tpl_list, cw, ct, 1);
            algui_list_view_on_draw_row(ctx.recent_tpl_list, &draw_recent_tpl_row, &ctx);
            algui_list_view_on_select(ctx.recent_tpl_list, [](alg_widget, int32_t row, void* u) {
                auto& c = *static_cast<LauncherCtx*>(u);
                if (row < 0 || static_cast<size_t>(row) >= c.recent_tpl_indices.size()) return;
                c.selected_tpl = c.recent_tpl_indices[static_cast<size_t>(row)];
                for (int32_t i = 0; i < static_cast<int32_t>(c.filtered_tpls.size()); ++i) {
                    if (c.filtered_tpls[static_cast<size_t>(i)] == c.selected_tpl) {
                        algui_list_view_set_selected(c.tpl_list, i);
                        algui_list_view_scroll_to_row(c.tpl_list, i);
                        break;
                    }
                }
                sync_launcher_chrome(c);
            }, &ctx);
            algui_list_view_on_activate(ctx.recent_tpl_list, [](alg_widget, int32_t row, void* u) {
                auto& c = *static_cast<LauncherCtx*>(u);
                if (row < 0 || static_cast<size_t>(row) >= c.recent_tpl_indices.size()) return;
                c.selected_tpl = c.recent_tpl_indices[static_cast<size_t>(row)];
                switch_launcher_page(c, LauncherPage::Configure, true);
            }, &ctx);
        }

        // 右侧：搜索 + 3 筛选下拉 + 富卡片模板列表
        auto right = algui::column(algui::Ui(ctx.page_templates)).gap(10.0f);
        algui::layout_item(right.handle()).flex_grow(1.0f);

        ctx.tpl_search = alg_widget_create_ex(right.handle(), ALGUI_CLASS_EDIT_BOX, &kZeroRect);
        alg_widget_set_style_string(ctx.tpl_search, "placeholder",
                                    "搜索模板（如 窗口 / 全平台 / Android / 鸿蒙 / DLL / e26）...", ALG_STYLE_ANY_STATE);
        algui::layout_item(ctx.tpl_search).height(32.0f);
        algui_edit_box_on_change(ctx.tpl_search, [](alg_widget, void* u) {
            rebuild_filtered_templates(*static_cast<LauncherCtx*>(u));
        }, &ctx);

        auto filter_row = algui::row(algui::Ui(right.handle())).gap(8.0f);
        algui::layout_item(filter_row.handle()).height(30.0f);

        ctx.platform_items = {"所有平台", "Windows", "Linux", "全平台", "Android", "鸿蒙"};
        ctx.category_items = {"所有项目类型", "桌面窗口", "控制台", "动态链接库", "易语言模块", "移动原生"};
        ctx.status_items   = {"全部状态", "稳定版", "实验性"};

        auto make_combo = [&](std::vector<std::string>& items) -> alg_widget {
            alg_widget cb = alg_widget_create_ex(filter_row.handle(), ALGUI_CLASS_COMBO_BOX, &kZeroRect);
            algui::layout_item(cb).flex_grow(1.0f).height(30.0f);
            alg_item_model m{};
            m.struct_size = sizeof(m);
            m.user = &items;
            m.row_count = [](void* u) -> int32_t {
                return static_cast<int32_t>(static_cast<const std::vector<std::string>*>(u)->size());
            };
            m.cell_text = [](void* u, int32_t r, int32_t, char* buf, int32_t cap) -> int32_t {
                const auto& v = *static_cast<const std::vector<std::string>*>(u);
                if (r < 0 || static_cast<size_t>(r) >= v.size() || !buf || cap <= 0) return 0;
                const std::string& s = v[static_cast<size_t>(r)];
                const int32_t n = std::min<int32_t>(static_cast<int32_t>(s.size()), cap - 1);
                if (n > 0) std::memcpy(buf, s.data(), static_cast<size_t>(n));
                buf[n] = '\0';
                return n;
            };
            algui_combo_box_set_model(cb, &m);
            algui_combo_box_set_selected(cb, 0);
            algui_combo_box_on_change(cb, [](alg_widget, int32_t, void* u) {
                rebuild_filtered_templates(*static_cast<LauncherCtx*>(u));
            }, &ctx);
            return cb;
        };

        ctx.cb_platform = make_combo(ctx.platform_items);
        ctx.cb_category = make_combo(ctx.category_items);
        ctx.cb_status   = make_combo(ctx.status_items);

        ctx.tpl_list = alg_widget_create_ex(right.handle(), ALGUI_CLASS_LIST_VIEW, &kZeroRect);
        algui::layout_item(ctx.tpl_list).flex_grow(1.0f);
        {
            const float cw[1] = {0.0f};
            const char* ct[1] = {"模板"};
            algui_list_view_set_columns(ctx.tpl_list, cw, ct, 1);
            algui_list_view_on_draw_row(ctx.tpl_list, &draw_template_card_row, &ctx);
            algui_list_view_on_select(ctx.tpl_list, [](alg_widget, int32_t row, void* u) {
                auto& c = *static_cast<LauncherCtx*>(u);
                if (row < 0 || static_cast<size_t>(row) >= c.filtered_tpls.size()) return;
                c.selected_tpl = c.filtered_tpls[static_cast<size_t>(row)];
                sync_launcher_chrome(c);
            }, &ctx);
            algui_list_view_on_activate(ctx.tpl_list, [](alg_widget, int32_t row, void* u) {
                auto& c = *static_cast<LauncherCtx*>(u);
                if (row < 0 || static_cast<size_t>(row) >= c.filtered_tpls.size()) return;
                c.selected_tpl = c.filtered_tpls[static_cast<size_t>(row)];
                switch_launcher_page(c, LauncherPage::Configure, true);
            }, &ctx);
        }
    }

    // ==================== 页 2：配置新工程 ====================
    {
        auto p2 = algui::column(algui::Ui(ctx.page_host)).fill_parent(true).gap(16.0f).padding(8.0f, 32.0f, 20.0f, 32.0f);
        ctx.page_configure = p2.handle();

        // 已选模板摘要横幅
        ctx.cfg_banner = alg_widget_create_ex(ctx.page_configure, kLauncherBannerClass, &kZeroRect);
        algui::layout_item(ctx.cfg_banner).height(106.0f);
        if (auto* bs = static_cast<LauncherBannerState*>(alg_widget_user_data(ctx.cfg_banner))) {
            bs->app = &ctx.app;
            bs->template_index = ctx.selected_tpl;
            bs->light_theme = ctx.light;
        }

        // 工程名称
        auto name_col = algui::column(algui::Ui(ctx.page_configure)).gap(6.0f);
        algui::layout_item(name_col.handle()).height(60.0f);
        {
            alg_widget l = alg_label_create(name_col.handle(), &kZeroRect, "工程名称");
            alg_widget_set_font_size(l, 12.5f);
            alg_widget_set_font_weight(l, 600);
            algui::layout_item(l).height(20.0f);

            ctx.cfg_name = alg_widget_create_ex(name_col.handle(), ALGUI_CLASS_EDIT_BOX, &kZeroRect);
            alg_widget_set_text(ctx.cfg_name, "新建程序");
            algui::layout_item(ctx.cfg_name).height(34.0f);
            algui_edit_box_on_change(ctx.cfg_name, [](alg_widget, void* u) {
                refresh_configure_page(*static_cast<LauncherCtx*>(u));
            }, &ctx);
        }

        // 存放位置
        auto dir_col = algui::column(algui::Ui(ctx.page_configure)).gap(6.0f);
        algui::layout_item(dir_col.handle()).height(60.0f);
        {
            alg_widget l = alg_label_create(dir_col.handle(), &kZeroRect, "创建位置（可选）");
            alg_widget_set_font_size(l, 12.5f);
            alg_widget_set_font_weight(l, 600);
            algui::layout_item(l).height(20.0f);

            auto drow = algui::row(algui::Ui(dir_col.handle())).gap(8.0f);
            algui::layout_item(drow.handle()).height(34.0f);

            ctx.cfg_dir = alg_widget_create_ex(drow.handle(), ALGUI_CLASS_EDIT_BOX, &kZeroRect);
            alg_widget_set_style_string(ctx.cfg_dir, "placeholder",
                                        "留空建内存临时工程，或选择/输入本地空目录，例如 D:\\Projects\\MyApp",
                                        ALG_STYLE_ANY_STATE);
            algui::layout_item(ctx.cfg_dir).flex_grow(1.0f).height(34.0f);
            algui_edit_box_on_change(ctx.cfg_dir, [](alg_widget, void* u) {
                refresh_configure_page(*static_cast<LauncherCtx*>(u));
            }, &ctx);

            ctx.cfg_browse = alg_button_create(drow.handle(), &kZeroRect, "浏览...");
            algui::layout_item(ctx.cfg_browse).width(84.0f).height(34.0f);
            alg_widget_on_click(ctx.cfg_browse, [](alg_widget, void* u) {
                auto& c = *static_cast<LauncherCtx*>(u);
                std::string picked = c.cfg_dir && alg_widget_get_text(c.cfg_dir)
                                         ? std::string(alg_widget_get_text(c.cfg_dir))
                                         : std::string();
                if (pick_native_folder(c.app, "选择工程创建目录", picked) && !picked.empty()) {
                    alg_widget_set_text(c.cfg_dir, picked.c_str());
                    refresh_configure_page(c);
                }
            }, &ctx);
        }

        // 实时目标预览
        ctx.cfg_preview = alg_label_create(ctx.page_configure, &kZeroRect, "");
        alg_widget_set_font_size(ctx.cfg_preview, 12.0f);
        algui::layout_item(ctx.cfg_preview).height(20.0f);

        // 移动原生专属：应用包名（仅选择 Android / HarmonyOS 模板时显现）
        auto pkg_col = algui::column(algui::Ui(ctx.page_configure)).gap(6.0f);
        algui::layout_item(pkg_col.handle()).height(60.0f);
        ctx.cfg_pkg_row = pkg_col.handle();
        {
            alg_widget l = alg_label_create(pkg_col.handle(), &kZeroRect, "应用包名（Android applicationId / 鸿蒙 bundleName）");
            alg_widget_set_font_size(l, 12.5f);
            alg_widget_set_font_weight(l, 600);
            algui::layout_item(l).height(20.0f);

            ctx.cfg_pkg = alg_widget_create_ex(pkg_col.handle(), ALGUI_CLASS_EDIT_BOX, &kZeroRect);
            alg_widget_set_text(ctx.cfg_pkg, "com.openeasy.demo");
            algui::layout_item(ctx.cfg_pkg).height(34.0f);
        }

        ctx.cfg_warn = alg_label_create(ctx.page_configure, &kZeroRect, "");
        alg_widget_set_font_size(ctx.cfg_warn, 12.0f);
        algui::layout_item(ctx.cfg_warn).height(18.0f);
    }

    // ---- 底部动作栏（56px） ----
    auto ftr = algui::row(algui::Ui(ctx.root_col)).gap(10.0f).padding(10.0f, 24.0f, 10.0f, 24.0f);
    algui::layout_item(ftr.handle()).height(56.0f);
    alg_widget_set_style_string(ftr.handle(), ALGUI_STYLE_ALIGN_ITEMS, "center", ALG_STYLE_ANY_STATE);
    ctx.footer_row = ftr.handle();

    ctx.footer_hint = alg_label_create(ctx.footer_row, &kZeroRect, "");
    alg_widget_set_font_size(ctx.footer_hint, 12.0f);
    alg_widget_set_text_align(ctx.footer_hint, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
    algui::layout_item(ctx.footer_hint).flex_grow(1.0f).height(24.0f);

    ctx.btn_continue = alg_button_create(ctx.footer_row, &kZeroRect, "继续但无代码 →");
    algui::layout_item(ctx.btn_continue).width(136.0f).height(34.0f);
    alg_widget_on_click(ctx.btn_continue, [](alg_widget, void* u) {
        auto& c = *static_cast<LauncherCtx*>(u);
        c.result.action = LauncherAction::ContinueWithoutCode;
        c.running = false;
    }, &ctx);

    ctx.btn_back = alg_button_create(ctx.footer_row, &kZeroRect, "上一步");
    algui::layout_item(ctx.btn_back).width(96.0f).height(34.0f);
    alg_widget_on_click(ctx.btn_back, [](alg_widget, void* u) {
        auto& c = *static_cast<LauncherCtx*>(u);
        if (c.page == LauncherPage::Configure) switch_launcher_page(c, LauncherPage::Templates, true);
        else if (c.page == LauncherPage::Templates && c.has_start_page) switch_launcher_page(c, LauncherPage::Start, true);
    }, &ctx);

    ctx.btn_next = alg_button_create(ctx.footer_row, &kZeroRect, "下一步");
    algui::layout_item(ctx.btn_next).width(106.0f).height(34.0f);
    alg_widget_on_click(ctx.btn_next, [](alg_widget, void* u) {
        auto& c = *static_cast<LauncherCtx*>(u);
        if (!c.filtered_tpls.empty()) switch_launcher_page(c, LauncherPage::Configure, true);
    }, &ctx);

    ctx.btn_create = alg_button_create(ctx.footer_row, &kZeroRect, "创建");
    algui::layout_item(ctx.btn_create).width(106.0f).height(34.0f);
    alg_widget_on_click(ctx.btn_create, [](alg_widget, void* u) {
        finish_create_project(*static_cast<LauncherCtx*>(u));
    }, &ctx);

    rebuild_recent_projects(ctx);
    rebuild_recent_templates(ctx);
    rebuild_filtered_templates(ctx);
    apply_launcher_theme(ctx);
    switch_launcher_page(ctx, ctx.page, false);

    alg_window_on_resize(ctx.win, [](alg_window, float, float, void* u) {
        auto& c = *static_cast<LauncherCtx*>(u);
        if (!c.anim_active) layout_launcher_pages(c, 0.0f);
    }, &ctx);
}

} // namespace

// ============================================================================
//  公开接口
// ============================================================================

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

LauncherResult run_ide_launcher(IdeApp& app, LauncherPage initial_page, alg_window owner_win) {
    LauncherResult out{};
    if (!app.engine) return out;
    ensure_launcher_classes_registered(app.engine);

    alg_window_desc wd{};
    wd.struct_size = sizeof(wd);
    wd.width = 1000;
    wd.height = 640;
    wd.title_utf8 = (initial_page == LauncherPage::Start) ? (OE_PRODUCT " - 开始") : (OE_PRODUCT " - 创建新工程");
    wd.flags = ALG_WINDOW_RESIZABLE | (owner_win ? ALG_WINDOW_MODAL : 0u);
    alg_window win = alg_window_create(app.engine, &wd);
    if (!win) return out;

    LauncherCtx ctx(app);
    ctx.win = win;
    ctx.owner_win = owner_win;
    ctx.has_start_page = (initial_page == LauncherPage::Start);
    ctx.page = initial_page;
    ctx.logo_img = alg_image_load_memory(app.engine, kTitleIcon, sizeof(kTitleIcon));
    if (!app.general_settings.recent_templates.empty()) {
        const int32_t first_idx = find_template_index_by_key(app.general_settings.recent_templates.front());
        if (first_idx >= 0) ctx.selected_tpl = first_idx;
    }

    build_launcher_ui(ctx);

#ifdef _WIN32
    center_win32_window(win, owner_win);
    set_win32_window_alpha(win, 0);
#endif

    alg_window_on_close_request(win, [](alg_window, void* u) -> int32_t {
        auto& c = *static_cast<LauncherCtx*>(u);
        c.result.action = LauncherAction::Closed;
        c.running = false;
        return 0;
    }, &ctx);

    // 淡入 + 页面横向滑入 60fps 定时器
    struct LauncherFade {
        LauncherCtx* ctx = nullptr;
        float        fade_ms = 0.0f;
        bool         fade_done = false;
    } fade{&ctx, 0.0f, false};

    ctx.anim_timer = alg_timer_start(app.engine, 16, 16, [](alg_engine, alg_timer, void* u) {
        auto& f = *static_cast<LauncherFade*>(u);
        auto& c = *f.ctx;
        if (!f.fade_done) {
            f.fade_ms += 16.0f;
            const float p = ease_out_cubic(f.fade_ms / 160.0f);
#ifdef _WIN32
            set_win32_window_alpha(c.win, static_cast<uint8_t>(std::lround(p * 255.0f)));
#endif
            if (f.fade_ms >= 160.0f) {
                f.fade_done = true;
#ifdef _WIN32
                set_win32_window_alpha(c.win, 255);
#endif
            }
        }
        if (c.anim_active) {
            c.anim_elapsed_ms += 16.0f;
            const float p = ease_out_cubic(c.anim_elapsed_ms / LauncherCtx::kAnimDurationMs);
            const float offset = (1.0f - p) * static_cast<float>(c.anim_dir) * 56.0f;
            layout_launcher_pages(c, offset);
            alg_widget_invalidate(c.page_host);
            if (c.anim_elapsed_ms >= LauncherCtx::kAnimDurationMs) {
                c.anim_active = false;
                layout_launcher_pages(c, 0.0f);
                alg_widget_invalidate(c.page_host);
            }
        }
    }, &fade);

    alg_window_show(win);
    layout_launcher_pages(ctx, 0.0f);

    (void)alg_engine_run_modal(app.engine, [](void* u) -> int32_t {
        return static_cast<LauncherCtx*>(u)->running ? 1 : 0;
    }, &ctx);

    if (ctx.anim_timer) alg_timer_cancel(app.engine, ctx.anim_timer);
    alg_window_destroy(win);
    if (ctx.logo_img) alg_image_destroy(ctx.logo_img);
    return ctx.result;
}

bool render_ide_launcher_previews(IdeApp& app, const std::string& out_dir_utf8) {
    if (!app.engine || out_dir_utf8.empty()) return false;
    ensure_launcher_classes_registered(app.engine);

    std::error_code ec;
    fs::create_directories(core::utf8_to_fs_path(out_dir_utf8), ec);
    bool all_ok = true;

    // 1) 渲染暗色 & 亮色启动闪屏（定格在 76% 缓动展开高光态）
    for (bool light : {false, true}) {
        alg_window_desc wd{};
        wd.struct_size = sizeof(wd);
        wd.width = 600;
        wd.height = 340;
        wd.title_utf8 = OE_PRODUCT;
        wd.flags = ALG_WINDOW_FRAMELESS | ALG_WINDOW_FIXED_SIZE;
        alg_window sw = alg_window_create(app.engine, &wd);
        if (!sw) { all_ok = false; continue; }
        alg_image logo = alg_image_load_memory(app.engine, kTitleIcon, sizeof(kTitleIcon));
        const alg_rect full{0.0f, 0.0f, 600.0f, 340.0f};
        alg_widget cw = alg_widget_create_ex(alg_window_root(sw), kSplashCanvasClass, &full);
        if (auto* st = static_cast<SplashCanvasState*>(alg_widget_user_data(cw))) {
            st->progress = 0.78f;
            st->light_theme = light;
            st->logo_img = logo;
            st->status_utf8 = "正在加载支持库与移动原生运行时...";
        }
        const std::string p = out_dir_utf8 + (light ? "/launcher_01_splash_light.png" : "/launcher_01_splash_dark.png");
        if (!alg_window_render_to_png(sw, p.c_str(), 600, 340)) all_ok = false;
        alg_window_destroy(sw);
        if (logo) alg_image_destroy(logo);
    }

    // 2) 渲染启动向导 3 个核心页面（暗色全套 + 亮色模板页）
    {
        alg_window_desc wd{};
        wd.struct_size = sizeof(wd);
        wd.width = 1000;
        wd.height = 640;
        wd.title_utf8 = OE_PRODUCT " - 开始";
        wd.flags = ALG_WINDOW_RESIZABLE;
        alg_window lw = alg_window_create(app.engine, &wd);
        if (!lw) return false;

        LauncherCtx ctx(app);
        ctx.win = lw;
        ctx.light = false;
        ctx.has_start_page = true;
        ctx.page = LauncherPage::Start;
        ctx.selected_tpl = find_template_index_by_kind(core::ProjectTemplateKind::AndroidNativeApp);
        build_launcher_ui(ctx);

        auto dump_page = [&](LauncherPage pg, bool light, const char* fname) {
            ctx.light = light;
            apply_launcher_theme(ctx);
            switch_launcher_page(ctx, pg, false);
            (void)alg_window_render_to_png(lw, nullptr, 1000, 640);
            layout_launcher_pages(ctx, 0.0f);
            (void)alg_window_render_to_png(lw, nullptr, 1000, 640);
            const std::string p = out_dir_utf8 + "/" + fname;
            if (!alg_window_render_to_png(lw, p.c_str(), 1000, 640)) all_ok = false;
        };

        dump_page(LauncherPage::Start,     false, "launcher_02_start_dark.png");
        dump_page(LauncherPage::Start,     true,  "launcher_02_start_light.png");
        dump_page(LauncherPage::Templates, false, "launcher_03_templates_dark.png");
        dump_page(LauncherPage::Configure, false, "launcher_04_configure_dark.png");
        dump_page(LauncherPage::Templates, true,  "launcher_05_templates_light.png");

        alg_window_destroy(lw);
    }
    return all_ok;
}

void apply_launcher_mobile_package_override(const std::string& eproj_path_utf8,
                                            const std::string& mobile_package) {
    if (eproj_path_utf8.empty() || mobile_package.empty() || mobile_package == "com.openeasy.demo") return;
    const fs::path p = core::utf8_to_fs_path(eproj_path_utf8);
    std::ifstream in(p, std::ios::binary);
    if (!in) return;
    std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    const std::string needle = "com.openeasy.demo";
    const size_t pos = content.find(needle);
    if (pos == std::string::npos) return;
    content.replace(pos, needle.size(), mobile_package);
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    if (out) out.write(content.data(), static_cast<std::streamsize>(content.size()));
}

} // namespace easycore_ide
