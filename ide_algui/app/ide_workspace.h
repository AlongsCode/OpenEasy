#pragma once

#include "dialog_host.h"
#include "ec_core/ec_formatter.h"
#include "ide_core/ide_completion.hpp"
#include "ide_core/ide_lib_trust.hpp"
#include "ide_core/ide_settings.hpp"
#include "eobjparse/sections/compile_conditions.hpp"

#include <algui/algui.hpp>
#include <algui/algui_extras.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace easycore_ide {

//  1) 内置复杂易语言工程展示样例（默认零参数启动即可体验完整表格/流程线/折叠/标记）

extern const char* const kShowcaseAssemblyCode;
extern const char* const kEasyCoreSampleCode;
extern const char* const kShowcaseGlobalsCode;
extern const char* const kShowcaseDataTypesCode;
extern const char* const kShowcaseDllCode;
extern const char* const kShowcaseConstantsCode;
extern const char* const kShowcaseResourcesCode;

//  2) 代码编辑器统一主题 & 694 条核心支持库高亮词表

void populate_krnln_syntax_words(alg_widget ce, const core::SdkMetadataIndex* sdk = nullptr,
                                 edk::abi::OsFlag target_os = edk::abi::OsFlag::Windows);

void apply_code_editor_theme(alg_widget ce, bool lt,
                             const core::IdeEditorSettings* settings = nullptr);

//  3) 实时源码提取、VS 2026 彩色徽章补全浮层（IntelliSense）与实时参数签名提示（Signature Help）

std::string export_code_editor_source_utf8(alg_widget editor);

struct LiveEditorContext {
    const eobjparse::sections::Handler* handler = nullptr;
    core::CompletionCellRole            role = core::CompletionCellRole::Statement;
    bool                                suppress_completion = false;
    std::string                         live_active_source;
    std::string                         live_active_sub;
    edk::attrs::TargetMask              attr_target = edk::attrs::TargetMask::All;
    std::string                         attr_name;
};

edk::attrs::TargetMask decl_kind_to_attr_target(int32_t dk) noexcept;
int32_t decl_kind_attr_name_col(int32_t dk) noexcept;

void detect_live_editor_context(alg_widget editor,
                                int32_t row,
                                int32_t col,
                                const eobjparse::Project& proj,
                                const eobjparse::sections::Assembly* cur_asm,
                                LiveEditorContext& out);

struct CompletionKindVisual {
    const char* glyph;
    alg_color   badge_bg;
    alg_color   badge_bd;
    alg_color   badge_fg;
};

CompletionKindVisual completion_kind_visual(core::CompletionKind kind, bool lt);

inline constexpr uint32_t kOverlayShadowMagic = 0x4F565348u; // "OVSH"

void invalidate_overlay_shadow_on_parent(alg_widget w);

struct OverlayShadowState {
    uint32_t   magic = 0;
    float      pad_x = 18.0f;
    float      pad_top = 10.0f;
    float      pad_bot = 20.0f;
    float      radius = 6.0f;
    bool       light_theme = false;
    alg_spring fade{};
};

int32_t ALG_CALL overlay_shadow_proc(alg_widget self, int32_t event,
                                     const alg_widget_event_info* info, void* user);

void ensure_overlay_shadow_class_registered(alg_engine engine);

struct IntelliSenseOverlay {
    alg_widget shadow_bg = 0;
    alg_widget box = 0;
    alg_widget header_bar = 0;
    alg_widget header = 0;
    alg_widget list = 0;
    alg_widget footer_bar = 0;
    alg_widget footer = 0;
    alg_widget target_editor = 0;
    std::string full_draft;
    size_t      replace_start = 0;
    size_t      replace_end = 0;
    std::string context_label;
    std::string query_display_text;
    std::vector<core::CompletionCandidate> items;
    int32_t     selected_index = -1;
    bool        keyboard_engaged = false;
    bool        top_is_exact_expand = false;
    bool        auto_fill_params = true;
    bool        light_theme = false;
    bool        syncing_selection = false;
    bool        applying = false;
    std::function<void(alg_widget)> on_after_apply;
    std::function<std::string(alg_widget, std::string_view, const core::CompletionCandidate&, int32_t&)> build_call_parens;

    static int32_t ALG_CALL draw_candidate_cell(alg_widget widget, alg_canvas* canvas,
                                                int32_t id, int32_t column,
                                                const alg_rect* cell_rect, void* user);

    void ensure_created(alg_window win);
    void apply_theme(bool lt);
    void update_header_text();
    void update_footer_for_selection();
    void select_index(int32_t idx);
    void move_selection(int32_t delta, bool wrap);
    bool owns_widget(alg_widget w) const;
    void hide();
    bool is_visible() const;
    alg_rect bounds() const;
    bool accept_selected();
    void apply_completion(size_t idx);

    // 处理代码编辑器透传的按键（纯原版 MFC A3 手感）
    bool handle_key(int32_t key, int32_t shift, int32_t ctrl, int32_t alt);

    void update_for_draft(alg_window win,
                          alg_widget editor,
                          const eobjparse::Project& proj,
                          const eobjparse::sections::Assembly* cur_asm,
                          const core::SdkMetadataIndex* sdk,
                          int32_t row,
                          int32_t col,
                          std::string_view draft,
                          bool lt,
                          bool force_anchor_fallback = false,
                          bool manual_trigger = false,
                          const std::vector<std::string_view>& extra_sources = {},
                          int32_t explicit_caret_byte = -1,
                          bool show_all_on_cell_entry = false);
};

//  3b) VS 2026 风格实时参数签名提示浮层（Signature Help Overlay）
//      默认显示在当前语句行下方，不遮挡上方代码；当下方有补全浮窗时优先停靠在其右侧，零重叠

std::vector<std::string> wrap_hover_text_lines(alg_window win, alg_widget widget,
                                               std::string_view text,
                                               float max_w, size_t max_lines);

std::string format_signature_help_desc(const core::SignatureHelpResult& sig, bool& out_warn);

inline constexpr uint32_t kSignatureTipMagic = 0x53494754u; // "SIGT"

struct SignatureTipState {
    uint32_t                  magic = 0;
    core::SignatureHelpResult sig;
    std::vector<std::string>  desc_lines;
    bool                      desc_warn = false;
    bool                      light_theme = false;
    alg_spring                fade{};
    alg_spring                pill_x{};
    alg_spring                pill_w{};
    bool                      pill_initialized = false;
    std::string               last_callee;
    int32_t                   last_active_param = -1;
    float                     target_pill_x = 0.0f;
    float                     target_pill_w = 0.0f;
};

int32_t ALG_CALL signature_tip_proc(alg_widget self, int32_t event,
                                    const alg_widget_event_info* info, void* user);

struct SignatureHelpOverlay {
    alg_widget                widget = 0;
    alg_widget                target_editor = 0;
    core::SignatureHelpResult state;
    bool                      light_theme = false;

    void ensure_created(alg_window win);
    void sync_font(const std::string& family, float size_pt);
    void apply_theme(bool lt);
    void hide();
    bool is_visible() const;
    alg_rect bounds() const;
    const core::SignatureHelpResult& current() const { return state; }

    void update_for_draft(alg_window win,
                          alg_widget editor,
                          const eobjparse::Project& proj,
                          const eobjparse::sections::Assembly* cur_asm,
                          const core::SdkMetadataIndex* sdk,
                          int32_t row,
                          int32_t col,
                          std::string_view draft,
                          bool lt,
                          bool force_anchor_fallback = false,
                          const std::vector<std::string_view>& extra_sources = {},
                          int32_t explicit_caret_byte = -1,
                          const IntelliSenseOverlay* is_overlay = nullptr);
};

//  3c) VS 2026 风格代码页鼠标悬停提示卡片（QuickInfo / 声明表表头与单元格说明）

inline constexpr uint32_t kHoverTipMagic = 0x48565254u; // "HVRT"

struct HoverTipState {
    uint32_t                 magic = 0;
    core::HoverTipResult     tip;
    std::vector<std::string> diag_lines;
    std::vector<std::string> sig_lines;
    std::vector<std::string> desc_lines;
    bool                     light_theme = false;
    alg_spring               fade{};
};

size_t hover_utf8_step(std::string_view s, size_t i) noexcept;

int32_t ALG_CALL hover_tip_proc(alg_widget self, int32_t event,
                                const alg_widget_event_info* info, void* user);

struct HoverTipOverlay {
    alg_widget           widget = 0;
    alg_widget           target_editor = 0;
    core::HoverTipResult state;
    bool                 light_theme = false;

    void ensure_created(alg_window win);
    void sync_font(float size_pt);
    void apply_theme(bool lt);
    void hide();
    bool is_visible() const;
    const core::HoverTipResult& current() const { return state; }

    void show_at(alg_window win,
                 alg_widget editor,
                 const core::HoverTipResult& tip,
                 const alg_rect& anchor_rect,
                 bool lt);
};

//  4) VS 2026 风格未信任支持库（SHA-256）确认对话框
//     decision: 2 = 信任并载入, 1 = 仅安全查看(不加载未信任库), 0 = 取消

std::unique_ptr<DialogSession> open_lib_trust_confirm_dialog(
    alg_engine engine, alg_window owner,
    const std::string& context_title,
    const std::vector<core::UntrustedLibCandidate>& items,
    bool allow_safe_view,
    std::function<void(int)> on_decision,
    bool show = true);

} // namespace easycore_ide
