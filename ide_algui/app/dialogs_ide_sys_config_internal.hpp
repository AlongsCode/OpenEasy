#pragma once

#include "dialogs_ide_internal.hpp"

#include <iterator>
#include <memory>
#include <string>
#include <vector>

namespace easycore_ide::dialogs_ide_detail::sys_config {

inline constexpr auto& kSchemeIds = core::kIdeCodeSchemeIds;
inline constexpr const char* kSchemeLabels[] = {
    "经典暗色（默认）", "易语言经典浅灰", "高对比度深炭黑", "海洋深蓝", "VS 2026 暗色"
};
inline constexpr int kBuiltins = static_cast<int>(std::size(kSchemeIds));
static_assert(std::size(kSchemeLabels) == kBuiltins);
inline constexpr auto& kColorFields = core::kIdeCodeColorFields;
inline constexpr int kFieldCount = static_cast<int>(std::size(kColorFields));

inline int scheme_index_of(const core::IdeEditorSettings& es, bool lt) {
    if (const auto* p = es.active_profile())
        return kBuiltins + static_cast<int>(p - es.profiles.data());
    if (lt) return 1;
    for (int i = 0; i < kBuiltins; ++i)
        if (i != 1 && es.color_scheme == kSchemeIds[i]) return i;
    return 0;
}

struct SysCfgState;

struct ColorItemBinding {
    SysCfgState* owner = nullptr;
    int          index = 0;
};

struct SysCfgState {
    explicit SysCfgState(IdeApp& owner)
        : preview(owner.active_code_editor()), app(&owner), draft(owner.editor_settings) {}

    CodeAppearancePreview             preview;
    alg_widget                        opacity_slider = 0;
    alg_timer                         path_timer = 0;
    IdeApp*                           app = nullptr;
    core::IdeEditorSettings           draft;
    std::vector<std::string>          labels;
    int                               index = 0;
    bool                              working_light = false;
    bool                              scheme_touched = false;
    bool                              colors_dirty = false;
    bool                              syncing = false;
    alg_widget                        image_path = 0, image_opacity = 0, image_mode = 0;
    alg_widget                        rename_btn = 0, delete_btn = 0, hint = 0;
    alg_widget                        cmb_scheme = 0;
    alg_widget                        cmb_syntax_scheme = 0;
    alg_widget                        pickers[kFieldCount]{};
    alg_widget                        hex_edits[kFieldCount]{};
    ColorItemBinding                  bindings[kFieldCount]{};
    std::shared_ptr<bool>             alive = std::make_shared<bool>(true);
    std::vector<core::IdeBuildAction> pre_actions;
    std::vector<core::IdeBuildAction> post_actions;
    CheckedListModel                  pre_model;
    CheckedListModel                  post_model;
    alg_window                        dlg_win = 0;

    core::IdeCodeProfile* profile();
    core::IdeCodeColorScheme& colors();
    core::IdeCodeBackdrop& backdrop();
    static void copy_colors(const core::IdeEditorSettings& from, core::IdeEditorSettings& to);
    core::IdeCodeProfile snapshot(const std::string& name);
    bool save_new_scheme(const std::string& name);
    void cancel_path_timer();
    void flush_backdrop();
    void preview_path();
    void change_opacity(int value);
    void rebuild_labels();
    bool validate_colors();
    void change_color(int i, const std::string& hex);
};

void refresh_color_widgets(SysCfgState* s);
void set_working_scheme(SysCfgState* s, int32_t idx, bool mark_touched);
void setup_color_and_scheme_widgets(IdeApp& app, DialogSession& sess, SysCfgState* st, int init_idx);
bool handle_color_scheme_command(IdeApp& app, DialogSession& sess, SysCfgState* st, const char* cmd);

} // namespace easycore_ide::dialogs_ide_detail::sys_config
