#pragma once

#include "ide_mobile_designer.hpp"
#include "ide_app.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::mobile_designer::detail {

inline constexpr const char* kPhoneCanvasClass = "easycore.mobile_phone_canvas";
inline constexpr alg_rect kZeroRect{0.0f, 0.0f, 0.0f, 0.0f};
inline constexpr float kDslPanelExpandedW = 324.0f;
inline constexpr float kDslPanelCollapsedW = 30.0f;

struct MobilePropEntry {
    std::string key;
    std::string raw_value;
    size_t      line_start = 0;
    size_t      line_end = 0;
    bool        is_event = false;
};

struct MobileUiNode {
    int32_t                      index = 0;
    int32_t                      parent = -1;
    std::string                  type;          // 例如 "毛玻璃卡片" / "主操作按钮" / "呼吸光晕评分"
    std::string                  ident;         // 可选控件名
    std::vector<MobilePropEntry> props;
    std::vector<int32_t>         children;
    size_t                       byte_start = 0;
    size_t                       byte_end = 0;
    size_t                       close_brace_pos = 0;
    int32_t                      indent_spaces = 4;
    alg_rect                     layout_rect{}; // 相对手机屏幕内容原点 (0,0) 的布局矩形
    bool                         preview_hidden = false;

    std::string prop_raw(std::string_view k1, std::string_view k2 = {}, std::string_view fallback = {}) const;
    std::string prop_str(std::string_view k1, std::string_view k2 = {}, std::string_view fallback = {}) const;
    bool        has_prop(std::string_view k) const;
    std::string event_handler() const;
    bool        is_container() const;
};

struct MobileUiTree {
    std::vector<MobileUiNode> nodes;
    int32_t                   root_index = -1;
    int32_t                   dock_index = -1; // 页面顶层悬浮底部导航栏（固定悬浮于屏幕底部）
    std::string               page_name;
    std::string               parse_error;
};

struct PhoneTheme {
    alg_color bg;
    alg_color card;
    alg_color card_border;
    alg_color text;
    alg_color text_sub;
    alg_color accent;
    alg_color accent_soft;
    alg_color pill_bg;
    alg_color input_bg;
    alg_color track_bg;
    alg_color champagne_bg;
    alg_color champagne_border;
    alg_color champagne_accent;
    alg_color cta_bg;
    alg_color cta_fg;
    alg_color cta_sub;
};

struct MobileStudioState {
    IdeApp*              app = nullptr;
    alg_widget           parent_canvas = 0; // 宿主 easycore.designer
    alg_widget           host_col = 0;      // 顶层列（顶部工具栏 + 主分栏）
    alg_widget           top_bar = 0;
    alg_widget           badge_lbl = 0;
    alg_widget           page_lbl = 0;
    alg_widget           btn_preview_theme = 0;
    alg_widget           btn_new_page = 0;
    alg_widget           btn_view_code = 0;
    alg_widget           btn_compile = 0;
    alg_widget           phone_canvas = 0;
    alg_widget           dsl_host = 0;
    alg_widget           dsl_title = 0;
    alg_widget           dsl_status = 0;
    alg_widget           dsl_apply = 0;
    alg_widget           dsl_toggle = 0;
    alg_widget           dsl_editor = 0;

    std::string          page_name = "主页面";
    int32_t              form_index = 0;
    std::string          ui_source;
    MobileUiTree         tree;
    std::vector<FneLiveUnit> live_units;
    int32_t              selected_node = 0;
    int32_t              hover_node = -1;
    bool                 phone_dark = false;
    bool                 dsl_collapsed = false;
    bool                 dsl_syncing = false;
    bool                 dsl_dirty = false;
    float                scroll_y = 0.0f;
    float                content_h = 0.0f;
    alg_rect             screen_rect{};
    alg_timer            debounce_timer = 0;

    // 最近点击记录（用于双击控件跳代码事件）
    int32_t              last_click_node = -1;
    double               last_click_ms = 0.0;
};

struct PhoneCanvasUserData {
    MobileStudioState* studio = nullptr;
};

// 文本与属性表达式工具（ide_mobile_designer.cpp）
std::string trim_copy(std::string_view s);
std::string unquote_value(std::string_view raw);
bool        parse_bool_zh(std::string_view raw, bool fallback = false);
float       parse_float_or(std::string_view raw, float fallback);
bool        parse_hex_color(std::string_view raw, alg_color& out);
std::string preview_text_expr(std::string_view raw, std::string_view fallback = {});
bool        is_overlay_type(std::string_view t);
bool        is_mobile_card_type(std::string_view t);
bool        is_dock_type(std::string_view t);

// .ui.ez 解析与工作区状态同步（ide_mobile_designer.cpp）
MobileUiTree             parse_mobile_ui_ez(std::string_view src);
MobileStudioState*       get_studio(IdeApp& app);
const MobileStudioState* find_studio(const IdeApp& app);
void                     cancel_debounce(MobileStudioState& st);
void                     update_dsl_badge(MobileStudioState& st);
void                     reparse_and_refresh(MobileStudioState& st, bool sync_editor_text, bool sync_props);
void                     open_paired_code_tab(MobileStudioState& st, const std::string& focus_sub = {});

// 手机画布渲染与交互注册（ide_mobile_designer_canvas.cpp）
alg_color  with_alpha(alg_color c, float factor) noexcept;
PhoneTheme make_phone_theme(bool dark, bool is_harmony) noexcept;
void       ensure_mobile_canvas_registered(alg_engine engine);

// 组件树布局测量、组件插入与属性同步（ide_mobile_designer_props.cpp）
float measure_and_layout_node(MobileUiTree& tree, int32_t idx, float x, float y, float avail_w);
void  rebuild_live_units(MobileStudioState& st);
bool  insert_widget_into_studio(MobileStudioState& st, const std::string& type, int32_t target_node);

} // namespace easycore_ide::mobile_designer::detail
