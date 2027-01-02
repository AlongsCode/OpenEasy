#include "ide_module_quick_bar_internal.hpp"
#include "dialogs_assets.h"
#include "dialogs_debug.h"
#include "dialogs_ide.h"
#include "ide_core/ide_settings.hpp"

#include <algorithm>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace easycore_ide {

using namespace module_quick_bar_detail;

std::string lookup_ide_module_password(const IdeApp& app,
                                       std::string_view ec_path_utf8,
                                       std::string_view mod_name_utf8) {
    if (app.has_loaded_project) {
        if (std::string pw = core::lookup_module_password(app.project_doc, ec_path_utf8, mod_name_utf8); !pw.empty()) {
            return pw;
        }
    }
    return core::lookup_saved_module_password(app.general_settings.saved_module_passwords, ec_path_utf8, mod_name_utf8);
}

void save_ide_module_password(IdeApp& app,
                              std::string_view ec_path_utf8,
                              std::string_view password_utf8) {
    if (ec_path_utf8.empty() || password_utf8.empty()) return;
    if (app.has_loaded_project) {
        core::remember_module_password(app.project_doc, ec_path_utf8, password_utf8);
    }
    const std::string full_key = core::normalize_ide_module_pref_key(ec_path_utf8);
    const std::string fname_key = core::normalize_ide_module_pref_key(
        core::fs_path_to_utf8(core::utf8_to_fs_path(std::string(ec_path_utf8)).filename()));
    if (!full_key.empty()) app.general_settings.saved_module_passwords[full_key] = std::string(password_utf8);
    if (!fname_key.empty()) app.general_settings.saved_module_passwords[fname_key] = std::string(password_utf8);
    app.general_settings.modules_settings_explicit = true;
    core::invalidate_local_ec_module_cache();
    if (!app.suppress_mru_persist) {
        (void)core::save_ide_general_settings(app.general_settings);
    }
}

void clear_ide_module_password(IdeApp& app, std::string_view ec_path_utf8) {
    const std::string full_key = core::normalize_ide_module_pref_key(ec_path_utf8);
    const std::string fname_key = core::normalize_ide_module_pref_key(
        core::fs_path_to_utf8(core::utf8_to_fs_path(std::string(ec_path_utf8)).filename()));
    if (!full_key.empty()) app.general_settings.saved_module_passwords.erase(full_key);
    if (!fname_key.empty()) app.general_settings.saved_module_passwords.erase(fname_key);
    app.general_settings.modules_settings_explicit = true;
    core::invalidate_local_ec_module_cache();
    if (!app.suppress_mru_persist) {
        (void)core::save_ide_general_settings(app.general_settings);
    }
}

void reference_ec_module_interactive(IdeApp& app,
                                     const std::string& ec_path,
                                     alg_window owner,
                                     std::function<void(bool)> on_done,
                                     const std::string& explicit_password,
                                     int attempt,
                                     bool defer_legacy_migration) {
    if (is_debug_readonly(app)) {
        show_ide_toast(app, "调试只读状态下不能修改模块引用。", 1);
        if (on_done) on_done(false);
        return;
    }
    if (!app.has_loaded_project) {
        show_ide_toast(app, "请先打开或新建一个工程，再引用易模块。", 1);
        if (on_done) on_done(false);
        return;
    }
    if (find_referenced_module_index(app, ec_path) >= 0) {
        show_ide_toast(app, "该易模块已在当前工程中引用。");
        if (on_done) on_done(true);
        return;
    }

    const std::string pw = !explicit_password.empty()
        ? explicit_password
        : lookup_ide_module_password(app, ec_path);

    core::EcModuleSummary sum;
    std::string inspect_err;
    const bool inspect_ok = core::inspect_ec_module_file(ec_path, pw, sum, inspect_err);
    const std::string disp = !sum.name.empty()
        ? sum.name
        : core::fs_path_to_utf8(core::utf8_to_fs_path(ec_path).filename());

    if (!inspect_ok && (sum.needs_password || sum.wrong_password)) {
        if (attempt >= 3) {
            show_ide_toast(app, "模块密码错误次数过多，已取消引用。", 2);
            if (on_done) on_done(false);
            return;
        }
        std::string prompt = sum.wrong_password
            ? "密码不正确，请重新输入易模块访问密码："
            : "该易模块受 WTLE 密码保护，请输入访问密码（解锁后自动保存）：";
        if (!sum.password_hint.empty()) prompt += "\n提示：" + sum.password_hint;
        open_password_input_dialog(
            app, true, nullptr, "【" + disp + "】" + prompt,
            [&app, ec_path, owner, on_done, attempt, defer_legacy_migration](const std::string& input_pw, bool ok) {
                if (!ok || input_pw.empty()) {
                    if (on_done) on_done(false);
                    return;
                }
                reference_ec_module_interactive(app, ec_path, owner, on_done, input_pw, attempt + 1, defer_legacy_migration);
            },
            owner ? owner : app.window);
        return;
    }

    auto commit_add = [&app, ec_path, pw, disp, on_done, is_legacy = sum.is_legacy_unencrypted(), owner, defer_legacy_migration]() {
        std::string add_err;
        if (!core::add_module_reference(app.project_doc.raw, ec_path, pw, add_err)) {
            const std::string msg = "引用易模块失败: " + add_err;
            log_out(app, ALG_CONSOLE_ERROR, msg);
            show_ide_toast(app, msg, 2);
            if (on_done) on_done(false);
            return;
        }
        if (!pw.empty()) save_ide_module_password(app, ec_path, pw);
        app.project_doc.dirty = true;
        populate_program_tree(app);
        refresh_all_code_editor_syntax_words(app);
        const std::string ok_msg = "已引用易模块: " + disp;
        log_out(app, ALG_CONSOLE_INFO, ok_msg + " (" + ec_path + ")");
        sync_status_and_title(app, ok_msg.c_str());
        show_ide_toast(app, ok_msg);
        if (!defer_legacy_migration && is_legacy && !app.project_doc.raw.moduleRecords.modules.empty()) {
            const size_t new_idx = app.project_doc.raw.moduleRecords.modules.size() - 1u;
            offer_legacy_ec_migration(app, {new_idx}, owner ? owner : app.window, [on_done]() {
                if (on_done) on_done(true);
            });
            return;
        }
        if (on_done) on_done(true);
    };

    if (inspect_ok && sum.suspected_decompiled_recompiled) {
        std::string body = "模块：" + disp + "\n路径：" + ec_path + "\n";
        if (!sum.archive_warnings.empty()) {
            body += "\n检测到以下特征：\n";
            for (const auto& w : sum.archive_warnings) body += "  • " + w + "\n";
        }
        body += "\n该模块疑似由反编译还原后重新编译或经第三方工具重打包，可能存在结构异常或未知风险。\n"
                "点击“是”表示信任该模块并继续引入；点击“否”取消。";
        open_ide_message_dialog(
            app, "安全提示",
            "该模块疑似反编译后重编译模块，是否信任并继续引入？",
            body.c_str(),
            "请仅在确认模块来源可靠时选择“是”。",
            ALG_MDLG_BUTTON_YES | ALG_MDLG_BUTTON_NO,
            nullptr,
            [&app, disp, commit_add, on_done](int32_t btn, bool) {
                if (btn != ALG_MDLG_BUTTON_YES) {
                    show_ide_toast(app, "已取消引用模块: " + disp, 1);
                    if (on_done) on_done(false);
                    return;
                }
                commit_add();
            },
            true, ALG_MDLG_BUTTON_NO, owner ? owner : app.window);
        return;
    }

    commit_add();
}

void reference_ec_modules_interactive(IdeApp& app,
                                      const std::vector<std::string>& ec_paths,
                                      alg_window owner,
                                      std::function<void(bool)> on_done) {
    if (ec_paths.empty()) {
        if (on_done) on_done(false);
        return;
    }
    if (is_debug_readonly(app)) {
        show_ide_toast(app, "调试只读状态下不能修改模块引用。", 1);
        if (on_done) on_done(false);
        return;
    }
    if (!app.has_loaded_project) {
        show_ide_toast(app, "请先打开或新建一个工程，再引用易模块。", 1);
        if (on_done) on_done(false);
        return;
    }

    struct BatchState {
        IdeApp* app = nullptr;
        std::vector<std::string> paths;
        alg_window owner = 0;
        std::function<void(bool)> on_done;
        std::function<void()> next;
        size_t index = 0;
        bool any_ok = false;
        std::vector<size_t> added_indices;
    };
    auto st = std::make_shared<BatchState>();
    st->app = &app;
    st->paths = ec_paths;
    st->owner = owner;
    st->on_done = std::move(on_done);
    st->next = [st]() {
        if (st->index >= st->paths.size()) {
            if (!st->added_indices.empty()) {
                offer_legacy_ec_migration(*st->app, st->added_indices, st->owner, {});
            }
            auto done = std::move(st->on_done);
            const bool any_ok = st->any_ok;
            st->next = nullptr;
            if (done) done(any_ok);
            return;
        }
        const std::string path = st->paths[st->index++];
        const size_t before = st->app->project_doc.raw.moduleRecords.modules.size();
        reference_ec_module_interactive(
            *st->app, path, st->owner,
            [st, before](bool ok) {
                if (ok) st->any_ok = true;
                const size_t after = st->app->project_doc.raw.moduleRecords.modules.size();
                for (size_t i = before; i < after; ++i) st->added_indices.push_back(i);
                st->next();
            },
            {}, 0, /*defer_legacy_migration=*/true);
    };
    st->next();
}

void pick_and_reference_ec_modules(IdeApp& app, alg_window owner) {
    if (is_debug_readonly(app)) {
        show_ide_toast(app, "调试只读状态下不能修改模块引用。", 1);
        return;
    }
    if (!app.has_loaded_project) {
        show_ide_toast(app, "请先打开或新建一个工程，再引用易模块。", 1);
        return;
    }
    const std::string init_dir = resolve_default_ecom_dir_utf8();
    open_ide_file_dialog_multi(
        app, ALGUI_FILE_DLG_OPEN, "添加模块引用（可多选）",
        "易语言模块 (*.ec)|*.ec|所有文件 (*.*)|*.*",
        [&app, owner](const std::vector<std::string>& paths) {
            reference_ec_modules_interactive(app, paths, owner);
        },
        true, owner ? owner : app.window, {}, nullptr,
        init_dir.empty() ? nullptr : init_dir.c_str());
}

void style_title_module_quick_button(IdeApp& app) {
    if (!app.module_quick_btn) return;
    const bool lt = app.light_theme;
    alg_widget_set_font_size(app.module_quick_btn, 12.0f);
    alg_widget_set_style_color_all(app.module_quick_btn, ALG_STYLE_BACKGROUND, {0, 0, 0, 0});
    alg_widget_set_style_color(app.module_quick_btn, ALG_STYLE_BACKGROUND,
        lt ? alg_color{226, 232, 240, 255} : alg_color{54, 54, 54, 255}, ALG_STATE_HOVER);
    alg_widget_set_style_color(app.module_quick_btn, ALG_STYLE_BACKGROUND,
        lt ? alg_color{209, 219, 234, 255} : alg_color{64, 64, 64, 255}, ALG_STATE_PRESSED);
    alg_widget_set_style_color_all(app.module_quick_btn, ALG_STYLE_BORDER_COLOR, {0, 0, 0, 0});
    alg_widget_set_style_color_all(app.module_quick_btn, ALG_STYLE_TEXT_COLOR,
        lt ? alg_color{38, 38, 44, 255} : alg_color{236, 236, 236, 255});
    alg_widget_set_style_number(app.module_quick_btn, ALG_STYLE_BORDER_WIDTH, 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(app.module_quick_btn, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
}

bool module_quick_dropdown_is_open(const IdeApp& app) {
    if (!app.module_quick_btn) return false;
    return algui_popup_is_open(app.module_quick_btn) != 0;
}

void close_module_quick_dropdown(IdeApp& app) {
    if (auto st = std::static_pointer_cast<ModuleQuickDropdownState>(app.module_quick_state)) {
        if (st->ctx_popup) {
            algui_popup_close(st->ctx_popup);
            st->ctx_popup = 0;
        }
        if (st->popup) {
            algui_popup_close(st->popup);
            st->popup = 0;
        }
        st->search = 0;
        st->tree = 0;
        st->count_lbl = 0;
    }
}

void toggle_module_quick_dropdown(IdeApp& app) {
    if (!app.window) return;
    if (module_quick_dropdown_is_open(app)) {
        close_module_quick_dropdown(app);
        return;
    }
    if (app.menu_bar && algui_menu_bar_open(app.menu_bar) >= 0) {
        algui_menu_bar_set_open(app.menu_bar, -1);
    }

    auto st = std::make_shared<ModuleQuickDropdownState>();
    st->app = &app;
    app.module_quick_state = st;

    const alg_rect wb = alg_widget_get_bounds(alg_window_root(app.window));
    constexpr float kPopW = 396.0f;
    constexpr float kPopH = 460.0f;
    float px = 380.0f;
    float py = 34.0f;
    alg_widget owner = app.module_quick_btn ? app.module_quick_btn : app.menu_bar;
    if (app.module_quick_btn) {
        const alg_rect br = alg_widget_get_bounds(app.module_quick_btn);
        px = br.x;
        py = br.y + br.h + 2.0f;
    }
    if (px + kPopW > wb.w - 8.0f) px = std::max(8.0f, wb.w - kPopW - 8.0f);
    const float pop_h = std::min(kPopH, std::max(240.0f, wb.h - py - 12.0f));

    alg_popup_desc desc{};
    desc.struct_size = sizeof(desc);
    desc.owner = owner;
    desc.x = px;
    desc.y = py;
    desc.w = kPopW;
    desc.h = pop_h;
    desc.close_on_outside = 1;
    desc.flags = ALGUI_POPUP_IN_WINDOW;

    alg_widget panel = algui_popup_open(&desc);
    if (!panel) return;
    st->popup = panel;

    const bool lt = app.light_theme;
    alg_widget_set_style_color_all(panel, ALGUI_STYLE_POPUP_BG,
        lt ? alg_color{245, 245, 248, 255} : alg_color{34, 34, 36, 255});
    alg_widget_set_style_color_all(panel, ALGUI_STYLE_POPUP_BORDER,
        lt ? alg_color{196, 196, 208, 255} : alg_color{68, 68, 76, 255});
    alg_widget_set_style_number(panel, ALGUI_STYLE_POPUP_RADIUS, 6.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(panel, ALGUI_STYLE_POPUP_PAD, 0.0f, ALG_STYLE_ANY_STATE);

    // AlGUI 控件坐标为窗口绝对坐标，子控件必须以 panel 的边界 (pr.x, pr.y) 为基准。
    const alg_rect pr = alg_widget_get_bounds(panel);
    constexpr float kPad = 8.0f;
    const float inner_w = pr.w - kPad * 2.0f;
    constexpr float kSearchH = 26.0f;
    constexpr float kFootH = 32.0f;

    // 顶部搜索框
    const alg_rect src_rc{pr.x + kPad, pr.y + kPad, inner_w, kSearchH};
    st->search = alg_widget_create_ex(panel, ALGUI_CLASS_EDIT_BOX, &src_rc);
    if (st->search) {
        alg_widget_set_font_size(st->search, 12.0f);
        alg_widget_set_style_number(st->search, "search-mode", 1.0f, ALG_STYLE_ANY_STATE);
        algui_edit_box_set_placeholder(st->search, "搜索模块名、拼音或公开命令...");
        alg_widget_set_style_color_all(st->search, ALG_STYLE_BACKGROUND,
            lt ? alg_color{255, 255, 255, 255} : alg_color{44, 44, 48, 255});
        alg_widget_set_style_color_all(st->search, ALG_STYLE_BORDER_COLOR,
            lt ? alg_color{210, 210, 220, 255} : alg_color{62, 62, 70, 255});
        alg_widget_set_style_color(st->search, ALG_STYLE_BORDER_COLOR,
            lt ? alg_color{86, 73, 176, 255} : alg_color{145, 132, 238, 255}, ALG_STATE_FOCUSED);
        alg_widget_set_style_color_all(st->search, ALG_STYLE_TEXT_COLOR,
            lt ? alg_color{30, 30, 36, 255} : alg_color{228, 228, 230, 255});
        alg_widget_set_style_color_all(st->search, ALGUI_STYLE_PLACEHOLDER_COLOR,
            lt ? alg_color{134, 134, 148, 255} : alg_color{124, 124, 132, 255});
        alg_widget_set_style_color_all(st->search, ALGUI_STYLE_CARET_COLOR,
            lt ? alg_color{73, 61, 158, 255} : alg_color{145, 132, 238, 255});
        alg_widget_set_style_color_all(st->search, ALGUI_STYLE_SELECTION_COLOR,
            lt ? alg_color{232, 229, 247, 255} : alg_color{59, 51, 96, 255});
        alg_widget_set_style_number(st->search, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(st->search, ALG_STYLE_BORDER_RADIUS, 5.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(st->search, ALG_STYLE_PADDING_X, 6.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(st->search, ALG_STYLE_PADDING_Y, 2.0f, ALG_STYLE_ANY_STATE);
    }

    // 中部模块树（自动加载 / 常用模块 / ecom）
    const float tree_y = kPad + kSearchH + 6.0f;
    const float tree_h = std::max(100.0f, pr.h - tree_y - kFootH - 6.0f);
    const alg_rect tr_rc{pr.x + kPad, pr.y + tree_y, inner_w, tree_h};
    st->tree = alg_widget_create_ex(panel, ALGUI_CLASS_TREE, &tr_rc);
    if (st->tree) {
        const alg_color tree_bg = lt ? alg_color{255, 255, 255, 255} : alg_color{29, 29, 31, 255};
        alg_widget_set_font_size(st->tree, 12.0f);
        alg_widget_set_style_number(st->tree, "tree-root-buttons", 1.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(st->tree, ALGUI_STYLE_TREE_ROW_H, 24.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(st->tree, ALGUI_STYLE_TREE_INDENT, 14.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(st->tree, ALGUI_STYLE_TREE_BOX, 11.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(st->tree, ALGUI_STYLE_TREE_LINES, 0.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_color_all(st->tree, ALG_STYLE_BACKGROUND, tree_bg);
        alg_widget_set_style_color_all(st->tree, ALGUI_STYLE_TREE_STRIPE, tree_bg);
        alg_widget_set_style_color_all(st->tree, ALG_STYLE_BORDER_COLOR,
            lt ? alg_color{210, 210, 220, 255} : alg_color{56, 56, 62, 255});
        alg_widget_set_style_color_all(st->tree, ALGUI_STYLE_TREE_TEXT,
            lt ? alg_color{30, 30, 36, 255} : alg_color{228, 228, 230, 255});
        alg_widget_set_style_color_all(st->tree, ALGUI_STYLE_TREE_DIM,
            lt ? alg_color{134, 134, 148, 255} : alg_color{136, 136, 146, 255});
        alg_widget_set_style_color_all(st->tree, ALGUI_STYLE_TREE_HOVER,
            lt ? alg_color{230, 230, 238, 255} : alg_color{54, 54, 59, 255});
        alg_widget_set_style_color_all(st->tree, ALGUI_STYLE_TREE_SELECT,
            lt ? alg_color{232, 229, 247, 255} : alg_color{59, 51, 96, 255});
        alg_widget_set_style_color_all(st->tree, ALGUI_STYLE_TREE_LINE,
            lt ? alg_color{210, 210, 220, 255} : alg_color{56, 56, 62, 255});
        alg_widget_set_style_color_all(st->tree, ALGUI_STYLE_TREE_BOX_FG,
            lt ? alg_color{90, 90, 102, 255} : alg_color{166, 166, 172, 255});
        alg_widget_set_style_number(st->tree, "scrollbar-width", 5.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_color_all(st->tree, "scrollbar-color",
            lt ? alg_color{182, 182, 194, 255} : alg_color{96, 96, 104, 255});
        alg_widget_set_style_number(st->tree, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(st->tree, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    }

    // 底部操作栏
    const float sep_y = pr.h - kFootH - 2.0f;
    const alg_rect sep_rc{pr.x + kPad, pr.y + sep_y, inner_w, 1.0f};
    if (alg_widget sep = alg_container_create(panel, &sep_rc)) {
        alg_widget_set_style_color_all(sep, ALG_STYLE_BACKGROUND,
            lt ? alg_color{216, 218, 228, 255} : alg_color{56, 56, 62, 255});
    }

    const float foot_y = pr.h - kFootH + 4.0f;
    const float btn_h = 24.0f;
    const alg_rect ecom_rc{pr.x + kPad, pr.y + foot_y, 74.0f, btn_h};
    if (alg_widget btn_ecom = alg_button_create(panel, &ecom_rc, "打开 ecom")) {
        style_flat_popup_button(btn_ecom, lt, false);
        alg_widget_on_click(btn_ecom, [](alg_widget, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            close_module_quick_dropdown(a);
            reveal_path_in_os_explorer(a, resolve_default_ecom_dir_utf8(), false);
        }, &app);
    }
    const alg_rect mgr_rc{pr.x + kPad + 78.0f, pr.y + foot_y, 78.0f, btn_h};
    if (alg_widget btn_mgr = alg_button_create(panel, &mgr_rc, "模块管理...")) {
        style_flat_popup_button(btn_mgr, lt, false, /*accent=*/true);
        alg_widget_on_click(btn_mgr, [](alg_widget, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            close_module_quick_dropdown(a);
            open_module_manager_dialog(a, true);
        }, &app);
    }
    const alg_rect ref_rc{pr.x + kPad + 160.0f, pr.y + foot_y, 44.0f, btn_h};
    if (alg_widget btn_ref = alg_button_create(panel, &ref_rc, "刷新")) {
        style_flat_popup_button(btn_ref, lt, false);
        auto* raw_st = st.get();
        alg_widget_on_click(btn_ref, [](alg_widget, void* u) {
            if (auto* s = static_cast<ModuleQuickDropdownState*>(u)) {
                if (s->ctx_popup) { algui_popup_close(s->ctx_popup); s->ctx_popup = 0; }
                s->scan_catalog(/*force_rescan=*/true);
                s->rebuild_tree();
            }
        }, raw_st);
    }
    const alg_rect cnt_rc{pr.x + kPad + 208.0f, pr.y + foot_y, std::max(60.0f, inner_w - 208.0f), btn_h};
    st->count_lbl = alg_label_create(panel, &cnt_rc, "");
    if (st->count_lbl) {
        alg_widget_set_font_size(st->count_lbl, 11.0f);
        alg_widget_set_style_color_all(st->count_lbl, ALG_STYLE_TEXT_COLOR,
            lt ? alg_color{100, 104, 118, 255} : alg_color{150, 154, 166, 255});
        alg_widget_set_text_align(st->count_lbl, ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE);
    }

    st->scan_catalog(/*force_rescan=*/false);
    st->rebuild_tree();

    // 事件绑定
    if (st->search) {
        algui::EditBox(st->search).on_change([](alg_widget, void* u) {
            if (auto* s = static_cast<ModuleQuickDropdownState*>(u)) {
                if (s->ctx_popup) { algui_popup_close(s->ctx_popup); s->ctx_popup = 0; }
                s->rebuild_tree();
            }
        }, st.get());
        alg_widget_on_key(st->search, [](alg_widget, int32_t key, int32_t, int32_t, int32_t, void* u) -> int32_t {
            auto* s = static_cast<ModuleQuickDropdownState*>(u);
            if (!s || !s->app) return 0;
            if (key == ALG_KEY_ESCAPE) {
                if (s->ctx_popup) {
                    algui_popup_close(s->ctx_popup);
                    s->ctx_popup = 0;
                } else {
                    close_module_quick_dropdown(*s->app);
                }
                return 1;
            }
            if (key == ALG_KEY_DOWN && s->tree) {
                alg_widget_set_focus(s->tree);
                return 1;
            }
            if (key == ALG_KEY_ENTER && s->tree) {
                int32_t sel = algui_tree_selected(s->tree);
                const bool sel_actionable = sel >= 0 && static_cast<size_t>(sel) < s->model.nodes.size() &&
                    (s->model.nodes[static_cast<size_t>(sel)].node_kind == TreeNodeKind::ModuleRef ||
                     s->model.nodes[static_cast<size_t>(sel)].doc_key == "placeholder:fav" ||
                     s->model.nodes[static_cast<size_t>(sel)].doc_key == "placeholder:autoload");
                if (!sel_actionable) {
                    // 优先激活第一条真实模块结果
                    sel = -1;
                    for (size_t i = 0; i < s->model.nodes.size(); ++i) {
                        if (s->model.nodes[i].node_kind == TreeNodeKind::ModuleRef && !s->model.nodes[i].lib_path.empty()) {
                            sel = static_cast<int32_t>(i);
                            break;
                        }
                    }
                }
                if (sel >= 0) {
                    if (auto sp = std::static_pointer_cast<ModuleQuickDropdownState>(s->app->module_quick_state)) {
                        (void)activate_module_quick_node(sp, sel, /*from_double_click=*/false);
                    }
                }
                return 1;
            }
            return 0;
        }, st.get());
        alg_widget_set_focus(st->search);
    }

    if (st->tree) {
        // 单击仅选中（并关闭已打开的右键菜单），双击 / Enter 才触发快速引用或添加常用模块（与原版对齐）
        algui::Tree(st->tree)
            .on_select([](alg_widget, int32_t, void* u) {
                if (auto* s = static_cast<ModuleQuickDropdownState*>(u)) {
                    if (s->ctx_popup) { algui_popup_close(s->ctx_popup); s->ctx_popup = 0; }
                }
            }, st.get())
            .on_activate([](alg_widget, int32_t, void* u) -> int32_t {
                if (auto* s = static_cast<ModuleQuickDropdownState*>(u)) {
                    if (s->ctx_popup) { algui_popup_close(s->ctx_popup); s->ctx_popup = 0; }
                }
                return 0;
            }, st.get())
            .on_double_click([](alg_widget, int32_t id, void* u) -> int32_t {
                auto* s = static_cast<ModuleQuickDropdownState*>(u);
                if (!s || !s->app) return 0;
                if (auto sp = std::static_pointer_cast<ModuleQuickDropdownState>(s->app->module_quick_state)) {
                    return activate_module_quick_node(sp, id, /*from_double_click=*/true);
                }
                return 0;
            }, st.get());
        algui_tree_on_context_menu(st->tree, [](alg_widget, int32_t id, float x, float y, void* u) -> int32_t {
            auto* s = static_cast<ModuleQuickDropdownState*>(u);
            if (!s || !s->app) return 0;
            if (auto sp = std::static_pointer_cast<ModuleQuickDropdownState>(s->app->module_quick_state)) {
                show_module_quick_context_menu(sp, id, x, y);
                return 1;
            }
            return 0;
        }, st.get());
        alg_widget_on_key(st->tree, [](alg_widget, int32_t key, int32_t, int32_t, int32_t, void* u) -> int32_t {
            auto* s = static_cast<ModuleQuickDropdownState*>(u);
            if (!s || !s->app) return 0;
            if (key == ALG_KEY_ESCAPE) {
                if (s->ctx_popup) {
                    algui_popup_close(s->ctx_popup);
                    s->ctx_popup = 0;
                } else {
                    close_module_quick_dropdown(*s->app);
                }
                return 1;
            }
            if (key == ALG_KEY_ENTER && s->tree) {
                const int32_t sel = algui_tree_selected(s->tree);
                if (sel >= 0) {
                    if (auto sp = std::static_pointer_cast<ModuleQuickDropdownState>(s->app->module_quick_state)) {
                        return activate_module_quick_node(sp, sel, /*from_double_click=*/false);
                    }
                }
                return 1;
            }
            if (key == ALG_KEY_DELETE && s->tree) {
                const int32_t sel = algui_tree_selected(s->tree);
                if (sel >= 0 && static_cast<size_t>(sel) < s->model.nodes.size()) {
                    const auto nd = s->model.nodes[static_cast<size_t>(sel)];
                    if (nd.node_kind == TreeNodeKind::ModuleRef && !nd.lib_path.empty()) {
                        IdeApp& a = *s->app;
                        if (nd.doc_key == "mod:fav") {
                            toggle_module_in_list(a.general_settings.favorite_modules, nd.lib_path);
                            a.general_settings.modules_settings_explicit = true;
                            if (!a.suppress_mru_persist) (void)core::save_ide_general_settings(a.general_settings);
                            show_ide_toast(a, "已从常用模块移除");
                            s->rebuild_tree();
                            return 1;
                        }
                        if (nd.doc_key == "mod:autoload") {
                            toggle_module_in_list(a.general_settings.auto_load_modules, nd.lib_path);
                            a.general_settings.modules_settings_explicit = true;
                            if (!a.suppress_mru_persist) (void)core::save_ide_general_settings(a.general_settings);
                            show_ide_toast(a, "已取消新建自动加载");
                            s->rebuild_tree();
                            return 1;
                        }
                    }
                }
            }
            return 0;
        }, st.get());
    }
}

void set_module_quick_dropdown_query_for_test(IdeApp& app, const char* query_utf8) {
    if (auto st = std::static_pointer_cast<ModuleQuickDropdownState>(app.module_quick_state)) {
        if (st->search && query_utf8) {
            alg_widget_set_text(st->search, query_utf8);
            st->rebuild_tree();
        }
    }
}

int32_t module_quick_dropdown_node_count_for_test(const IdeApp& app) {
    if (auto st = std::static_pointer_cast<ModuleQuickDropdownState>(app.module_quick_state)) {
        return static_cast<int32_t>(st->model.nodes.size());
    }
    return 0;
}

int32_t module_quick_dropdown_find_node_by_key_for_test(const IdeApp& app, const char* doc_key_utf8) {
    if (!doc_key_utf8) return -1;
    if (auto st = std::static_pointer_cast<ModuleQuickDropdownState>(app.module_quick_state)) {
        for (size_t i = 0; i < st->model.nodes.size(); ++i) {
            if (st->model.nodes[i].doc_key == doc_key_utf8) return static_cast<int32_t>(i);
        }
    }
    return -1;
}

bool module_quick_dropdown_open_context_for_test(IdeApp& app, int32_t node_id) {
    if (auto st = std::static_pointer_cast<ModuleQuickDropdownState>(app.module_quick_state)) {
        if (!st->popup || !st->tree) return false;
        const alg_rect tr = alg_widget_get_bounds(st->tree);
        show_module_quick_context_menu(st, node_id, tr.x + 24.0f, tr.y + 24.0f);
        return st->ctx_popup != 0 && !st->ctx_callbacks.empty();
    }
    return false;
}

bool module_quick_dropdown_double_click_node_for_test(IdeApp& app, int32_t node_id) {
    if (auto st = std::static_pointer_cast<ModuleQuickDropdownState>(app.module_quick_state)) {
        if (!st->tree) return false;
        alg_rect nr{};
        if (!algui_tree_node_rect(st->tree, node_id, &nr)) return false;
        alg_window_inject_double_click(app.window, nr.x + nr.w * 0.5f, nr.y + nr.h * 0.5f);
        return true;
    }
    return false;
}

} // namespace easycore_ide
