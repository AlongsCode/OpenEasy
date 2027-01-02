#pragma once

#include "ide_launcher.hpp"
#include "ide_app.hpp"

#include <algui/algui_extras.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::launcher_detail {

namespace fs = std::filesystem;

inline constexpr const char* kSplashCanvasClass  = "easycore.splash_canvas";
inline constexpr const char* kLauncherActionClass = "easycore.launcher_action";
inline constexpr const char* kLauncherBannerClass = "easycore.launcher_banner";
inline constexpr alg_rect kZeroRect{0.0f, 0.0f, 0.0f, 0.0f};

inline float clamp01(float t) noexcept {
    return std::clamp(t, 0.0f, 1.0f);
}

inline float remap01(float t, float a, float b) noexcept {
    if (b <= a) return t >= b ? 1.0f : 0.0f;
    return clamp01((t - a) / (b - a));
}

inline float ease_out_cubic(float t) noexcept {
    const float u = 1.0f - clamp01(t);
    return 1.0f - u * u * u;
}

inline float ease_out_expo(float t) noexcept {
    const float c = clamp01(t);
    if (c >= 1.0f) return 1.0f;
    return 1.0f - std::pow(2.0f, -10.0f * c);
}

inline float ease_in_out_cubic(float t) noexcept {
    const float c = clamp01(t);
    if (c < 0.5f) return 4.0f * c * c * c;
    const float u = -2.0f * c + 2.0f;
    return 1.0f - (u * u * u) * 0.5f;
}

inline alg_color with_alpha(alg_color c, float factor) noexcept {
    const float a = std::clamp(static_cast<float>(c.a) * clamp01(factor), 0.0f, 255.0f);
    c.a = static_cast<uint8_t>(std::lround(a));
    return c;
}

void draw_text_px(alg_canvas* canvas, alg_widget owner, const char* text,
                  const alg_rect& r, alg_color color, float size_px, int32_t weight,
                  alg_halign h = ALG_ALIGN_LEFT, alg_valign v = ALG_VALIGN_MIDDLE);
float approx_text_width_px(alg_canvas* canvas, alg_widget owner, const char* text, float size_px);
std::string to_lower_ascii(std::string_view s);
bool contains_ci(std::string_view hay, std::string_view needle_lower);

#ifdef _WIN32
void apply_win32_window_polish(alg_window win, bool dark_mode, bool rounded_corners);
void center_win32_window(alg_window win, alg_window owner_win);
void set_win32_window_alpha(alg_window win, uint8_t alpha);
#endif

struct LauncherTemplateSpec {
    const char*                key;
    core::ProjectTemplateKind  kind;
    const char*                title;
    const char*                desc;
    const char*                platform;
    const char*                category;
    const char*                short_tag;
    const char*                badge;
    bool                       experimental;
    CompIcon                   icon;
    alg_color                  accent;
    std::array<const char*, 4> tags;
    int32_t                    tag_count;
};

inline constexpr int32_t kTemplateCount = 9;
extern const LauncherTemplateSpec kTemplates[kTemplateCount];

int32_t find_template_index_by_kind(core::ProjectTemplateKind kind) noexcept;
int32_t find_template_index_by_key(std::string_view key) noexcept;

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

LauncherPalette make_launcher_palette(bool light) noexcept;

struct SplashCanvasState {
    float       progress = 0.0f;
    bool        light_theme = false;
    alg_image   logo_img = 0;
    const char* status_utf8 = nullptr;
    bool*       skip_flag = nullptr;
};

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

struct LauncherBannerState {
    int32_t template_index = 0;
    bool    light_theme = false;
    IdeApp* app = nullptr;
};

void ensure_launcher_classes_registered(alg_engine engine);

struct RecentRowItem {
    bool        is_header = false;
    std::string title;
    std::string path;
    std::string dir_text;
    std::string time_text;
    bool        is_easy_proj = true;
};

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

    alg_widget                 recent_search = 0;
    alg_widget                 recent_list = 0;
    std::vector<RecentRowItem> recent_rows;
    alg_widget                 act_create = 0;
    alg_widget                 act_open_file = 0;
    alg_widget                 act_open_dir = 0;
    alg_widget                 act_clone = 0;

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

    alg_widget cfg_banner = 0;
    alg_widget cfg_name = 0;
    alg_widget cfg_dir = 0;
    alg_widget cfg_browse = 0;
    alg_widget cfg_preview = 0;
    alg_widget cfg_pkg_row = 0;
    alg_widget cfg_pkg = 0;
    alg_widget cfg_warn = 0;

    alg_timer anim_timer = 0;
    bool      anim_active = false;
    int32_t   anim_dir = 1;
    float     anim_elapsed_ms = 0.0f;
    static constexpr float kAnimDurationMs = 210.0f;

    explicit LauncherCtx(IdeApp& a) : app(a), light(a.light_theme) {}
};

void style_button(alg_widget btn, const LauncherPalette& pal, bool primary, bool subtle = false);
void style_input(alg_widget ed, const LauncherPalette& pal);
void style_combo(alg_widget cb, const LauncherPalette& pal);
void style_listview(alg_widget lv, const LauncherPalette& pal, float row_h, bool border);
void rebuild_recent_projects(LauncherCtx& ctx);
int32_t ALG_CALL draw_recent_project_row(alg_widget self, alg_canvas* c, int32_t id,
                                         const alg_rect* rr, void* user);
void rebuild_recent_templates(LauncherCtx& ctx);
void rebuild_filtered_templates(LauncherCtx& ctx);
int32_t ALG_CALL draw_recent_tpl_row(alg_widget self, alg_canvas* c, int32_t id,
                                     const alg_rect* rr, void* user);
int32_t ALG_CALL draw_template_card_row(alg_widget self, alg_canvas* c, int32_t id,
                                        const alg_rect* rr, void* user);
void refresh_configure_page(LauncherCtx& ctx);
void layout_launcher_pages(LauncherCtx& ctx, float slide_offset_x);
void sync_launcher_chrome(LauncherCtx& ctx);
void switch_launcher_page(LauncherCtx& ctx, LauncherPage target, bool animate);
void apply_launcher_theme(LauncherCtx& ctx);
void finish_create_project(LauncherCtx& ctx);
void build_launcher_ui(LauncherCtx& ctx);

} // namespace easycore_ide::launcher_detail
