#include "dialogs_ide_internal.hpp"
#include "dialogs_ide.h"
#include "ide_core/ide_smart_var.hpp"

#include <algorithm>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace easycore_ide {

/// 支持库插件模板表单弹窗（插入 -> [支持库名] -> [模板项]）
std::unique_ptr<DialogSession> open_plugin_insert_template_dialog(
    IdeApp& app, const core::IdePluginInsertEntry& entry, bool show) {
    if (!app.has_loaded_project || app.empty_workspace) {
        show_ide_toast(app, "请先新建或打开工程后再插入支持库模板。", 1);
        return nullptr;
    }
    if (is_debug_readonly(app) || app.safe_view_only) {
        show_ide_toast(app, "当前处于只读或安全查看模式，无法插入代码模板。", 1);
        return nullptr;
    }
    const auto expected_target = core::detect_insert_template_target(entry.item);
    const auto& asms = app.project_doc.raw.program.assemblies;
    if (expected_target == core::PluginInsertTargetKind::Assembly && asms.empty()) {
        show_ide_toast(app, "当前工程尚未包含程序集，请先新建一个程序集。", 1);
        return nullptr;
    }

    size_t target_asm = 0;
    const int32_t sel_tab = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : -1;
    if (sel_tab >= 0 && static_cast<size_t>(sel_tab) < app.doc_list.size()) {
        const int32_t ai = app.doc_list[static_cast<size_t>(sel_tab)].asm_index;
        if (ai >= 0 && static_cast<size_t>(ai) < asms.size()) {
            target_asm = static_cast<size_t>(ai);
        }
    }

    auto execute_apply = [&app, entry, target_asm](const std::map<std::string, std::string>& values) {
        (void)sync_all_code_editors_to_doc(app, CodeSync::Changes);
        core::CodeCommitResult cres;
        std::string rendered;
        core::PluginInsertTargetKind actual_target = core::PluginInsertTargetKind::Assembly;
        const bool ok = core::apply_insert_template_to_project(
            app.project_doc.raw, target_asm, app.sdk_meta, entry.item, values, cres,
            &rendered, core::StatementPolicy::PreservePending, &actual_target);
        if (!ok) {
            const std::string detail = !cres.diagnostics.empty()
                ? cres.diagnostics.front().message
                : std::string("未知错误");
            const std::string msg = "模板插入失败 (" + entry.item.label + "): " + detail;
            log_out(app, ALG_CONSOLE_ERROR, msg);
            show_ide_toast(app, msg, 2);
            return;
        }

        app.project_doc.dirty = true;
        std::string tab_key;
        std::string updated_src;
        int32_t open_asm_index = -1;
        switch (actual_target) {
        case core::PluginInsertTargetKind::DataTypes:
            tab_key = "code:datatypes";
            updated_src = ec::core::format_datatypes_source(app.project_doc.raw, &app.sdk_meta);
            break;
        case core::PluginInsertTargetKind::Constants:
            tab_key = "code:constants";
            updated_src = ec::core::format_constants_source(
                app.project_doc.raw, edk::ids::ResourceKind::Constant);
            break;
        case core::PluginInsertTargetKind::Globals:
            tab_key = "code:globals";
            updated_src = ec::core::format_globals_source(app.project_doc.raw, &app.sdk_meta);
            break;
        case core::PluginInsertTargetKind::DllCommands:
            tab_key = "code:dll";
            updated_src = ec::core::format_dll_commands_source(app.project_doc.raw, &app.sdk_meta);
            break;
        case core::PluginInsertTargetKind::Assembly:
        default:
            tab_key = (target_asm == 0u)
                ? std::string("code:main")
                : ("code:asm:" + std::to_string(target_asm));
            updated_src = ec::core::format_assembly_source(
                app.project_doc.raw, target_asm, &app.sdk_meta);
            open_asm_index = static_cast<int32_t>(target_asm);
            break;
        }

        bool refreshed_open = false;
        for (size_t i = 0; i < app.doc_list.size(); ++i) {
            auto& tab = app.doc_list[i];
            const bool match = (tab.key == tab_key) ||
                (actual_target == core::PluginInsertTargetKind::Assembly &&
                 tab.asm_index == static_cast<int32_t>(target_asm));
            if (match && tab.editor) {
                int32_t err_ln = 0;
                algui_code_editor_load_source(tab.editor, updated_src.c_str(), &err_ln);
                tab.dirty = false;
                tab.unsaved = true;
                update_condition_rows(app, tab.editor);
                reveal_and_select_doc_tab(app, static_cast<int32_t>(i));
                refreshed_open = true;
                break;
            }
        }
        if (!refreshed_open) {
            open_doc_by_key(app, tab_key, open_asm_index);
        }

        populate_program_tree(app);
        refresh_all_code_editor_syntax_words(app);
        refresh_locate_toolbar(app);
        sync_status_and_title(app, ("已插入模板：" + entry.item.label).c_str());
        log_out(app, ALG_CONSOLE_INFO,
                "支持库模板已插入 [" + entry.lib_display_name + " -> " + entry.item.label + "]");
        show_ide_toast(app, "已插入：" + entry.item.label);
    };

    if (entry.item.fields.empty()) {
        execute_apply({});
        return nullptr;
    }

    const std::string win_title =
        (entry.lib_display_name.empty() ? std::string("支持库插件") : entry.lib_display_name) +
        " — " + entry.item.label;
    const int32_t field_count = static_cast<int32_t>(entry.item.fields.size());
    const int32_t dlg_h = std::clamp(136 + field_count * 40, 184, 560);
    auto sess = create_modal_dialog_shell(app.engine, app.window, win_title.c_str(), 480, dlg_h, false);
    if (!sess) return nullptr;

    struct FieldBinding {
        easy_libmeta::IdeInsertField field;
        alg_widget widget = 0;
    };
    struct Ctx {
        DialogSession* sess = nullptr;
        alg_widget btn_cancel = 0;
        std::vector<FieldBinding> bindings;
        std::function<void(const std::map<std::string, std::string>&)> on_apply;
        bool done = false;

        static void commit(Ctx* c) {
            if (!c || c->done) return;
            c->done = true;
            std::map<std::string, std::string> vals;
            for (const auto& b : c->bindings) {
                if (!b.widget) continue;
                if (b.field.kind == "bool") {
                    vals[b.field.key] = (algui_check_box_is_checked(b.widget) != 0) ? "真" : "假";
                } else if (b.field.kind == "enum" && !b.field.enum_options.empty()) {
                    const int32_t sel = algui_combo_box_selected(b.widget);
                    if (sel >= 0 && static_cast<size_t>(sel) < b.field.enum_options.size()) {
                        vals[b.field.key] = b.field.enum_options[static_cast<size_t>(sel)];
                    } else {
                        char buf[256]{};
                        (void)algui_combo_box_selected_text(b.widget, buf, static_cast<int32_t>(sizeof(buf)));
                        vals[b.field.key] = buf;
                    }
                } else {
                    const char* raw = alg_widget_get_text(b.widget);
                    vals[b.field.key] = raw ? std::string(raw) : std::string{};
                }
            }
            auto cb = std::move(c->on_apply);
            if (c->sess) c->sess->request_close();
            if (cb) cb(vals);
        }
    };

    auto* ctx = new Ctx{sess.get(), 0, {}, std::move(execute_apply), false};
    sess->cleanup = [ctx] { delete ctx; };

    const bool lt = active_light_theme();
    const alg_color bg        = lt ? alg_color{243, 243, 247, 255} : alg_color{32, 32, 32, 255};
    const alg_color ink       = lt ? alg_color{30, 30, 36, 255}    : alg_color{232, 232, 236, 255};
    const alg_color sub_ink   = lt ? alg_color{100, 102, 118, 255} : alg_color{162, 164, 174, 255};
    const alg_color inp_bg    = lt ? alg_color{255, 255, 255, 255} : alg_color{43, 43, 46, 255};
    const alg_color inp_bd    = lt ? alg_color{196, 196, 208, 255} : alg_color{74, 74, 80, 255};
    const alg_color accent    = lt ? alg_color{99, 82, 220, 255}   : alg_color{124, 110, 236, 255};
    const alg_color accent_hv = lt ? alg_color{85, 68, 206, 255}   : alg_color{140, 126, 244, 255};
    const alg_color accent_pr = lt ? alg_color{74, 58, 192, 255}   : alg_color{106, 92, 220, 255};
    const alg_color btn_bg    = lt ? alg_color{228, 228, 236, 255} : alg_color{52, 52, 56, 255};
    const alg_color btn_hv    = lt ? alg_color{214, 214, 226, 255} : alg_color{68, 68, 72, 255};
    const alg_color btn_pr    = lt ? alg_color{200, 200, 216, 255} : alg_color{44, 44, 48, 255};
    const alg_color caret     = lt ? alg_color{83, 66, 204, 255}   : alg_color{160, 148, 245, 255};
    const alg_color sel_bg    = lt ? alg_color{228, 223, 249, 255} : alg_color{59, 51, 96, 255};
    const alg_rect zr{0.0f, 0.0f, 0.0f, 0.0f};

    alg_widget root = alg_window_root(sess->win);
    auto col = algui::column(algui::Ui(root)).fill_parent(true).padding(16.0f).gap(10.0f).background(bg);

    const std::string asm_name = asms[target_asm].name.empty()
        ? ("程序集" + std::to_string(target_asm + 1))
        : asms[target_asm].name;
    const std::string sub_hdr = "目标程序集：" + asm_name;
    alg_widget lbl_hdr = alg_label_create(col.handle(), &zr, sub_hdr.c_str());
    alg_widget_set_font_size(lbl_hdr, 12.0f);
    alg_widget_set_style_color_all(lbl_hdr, ALG_STYLE_TEXT_COLOR, sub_ink);
    algui::layout_item(lbl_hdr).height(18.0f);

    alg_widget first_focus = 0;
    for (const auto& f : entry.item.fields) {
        auto row = algui::row(algui::Ui(col.handle())).gap(10.0f);
        algui::layout_item(row.handle()).height(30.0f);

        const std::string label_txt = f.label.empty() ? f.key : f.label;
        alg_widget lbl = alg_label_create(row.handle(), &zr, (label_txt + "：").c_str());
        alg_widget_set_font_size(lbl, 12.5f);
        alg_widget_set_style_color_all(lbl, ALG_STYLE_TEXT_COLOR, ink);
        alg_widget_set_text_align(lbl, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
        algui::layout_item(lbl).width(116.0f).height(28.0f);

        alg_widget w = 0;
        if (f.kind == "bool") {
            w = alg_widget_create_ex(row.handle(), ALGUI_CLASS_CHECK_BOX, &zr);
            alg_widget_set_text(w, label_txt.c_str());
            alg_widget_set_font_size(w, 12.5f);
            alg_widget_set_style_color_all(w, ALG_STYLE_TEXT_COLOR, ink);
            const bool init_checked =
                (f.default_value == "真" || f.default_value == "true" ||
                 f.default_value == "TRUE" || f.default_value == "1");
            algui_check_box_set_checked(w, init_checked ? 1 : 0);
            algui::layout_item(w).flex_grow(1.0f).height(28.0f);
        } else if (f.kind == "enum" && !f.enum_options.empty()) {
            w = alg_widget_create_ex(row.handle(), ALGUI_CLASS_COMBO_BOX, &zr);
            alg_widget_set_font_size(w, 12.5f);
            alg_widget_set_style_color_all(w, ALG_STYLE_BACKGROUND, inp_bg);
            alg_widget_set_style_color_all(w, ALG_STYLE_TEXT_COLOR, ink);
            alg_widget_set_style_color_all(w, ALG_STYLE_BORDER_COLOR, inp_bd);
            alg_widget_set_style_color(w, ALG_STYLE_BORDER_COLOR, accent, ALG_STATE_FOCUSED);
            alg_widget_set_style_color_all(w, ALGUI_STYLE_COMBO_POPUP_BG, inp_bg);
            alg_widget_set_style_color_all(w, ALGUI_STYLE_COMBO_POPUP_BORDER, inp_bd);
            alg_widget_set_style_color_all(w, ALGUI_STYLE_COMBO_SELECT_BG, sel_bg);
            alg_widget_set_style_number(w, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
            alg_widget_set_style_number(w, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
            algui_combo_box_set_editable(w, 0);
            int32_t init_sel = 0;
            for (size_t oi = 0; oi < f.enum_options.size(); ++oi) {
                algui_combo_box_add_item(w, f.enum_options[oi].c_str());
                if (!f.default_value.empty() && f.enum_options[oi] == f.default_value) {
                    init_sel = static_cast<int32_t>(oi);
                }
            }
            algui_combo_box_set_selected(w, init_sel);
            algui::layout_item(w).flex_grow(1.0f).height(28.0f);
        } else {
            w = alg_widget_create_ex(row.handle(), ALGUI_CLASS_EDIT_BOX, &zr);
            alg_widget_set_font_size(w, 12.5f);
            alg_widget_set_style_color_all(w, ALG_STYLE_BACKGROUND, inp_bg);
            alg_widget_set_style_color_all(w, ALG_STYLE_TEXT_COLOR, ink);
            alg_widget_set_style_color_all(w, ALG_STYLE_BORDER_COLOR, inp_bd);
            alg_widget_set_style_color(w, ALG_STYLE_BORDER_COLOR, accent, ALG_STATE_FOCUSED);
            alg_widget_set_style_color_all(w, ALGUI_STYLE_CARET_COLOR, caret);
            alg_widget_set_style_color_all(w, ALGUI_STYLE_SELECTION_COLOR, sel_bg);
            alg_widget_set_style_number(w, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
            alg_widget_set_style_number(w, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
            if (!label_txt.empty()) {
                algui_edit_box_set_placeholder(w, label_txt.c_str());
            }
            alg_widget_set_text(w, f.default_value.c_str());
            algui::layout_item(w).flex_grow(1.0f).height(28.0f);
            if (!first_focus) first_focus = w;
        }
        ctx->bindings.push_back(FieldBinding{f, w});
    }

    auto vspacer = algui::row(algui::Ui(col.handle()));
    algui::layout_item(vspacer.handle()).flex_grow(1.0f);

    auto btn_row = algui::row(algui::Ui(col.handle())).gap(8.0f);
    algui::layout_item(btn_row.handle()).height(28.0f);
    auto hspacer = algui::row(algui::Ui(btn_row.handle()));
    algui::layout_item(hspacer.handle()).flex_grow(1.0f);

    alg_widget btn_ok = alg_button_create(btn_row.handle(), &zr, "插入");
    alg_widget_set_font_size(btn_ok, 12.5f);
    alg_widget_set_style_color_all(btn_ok, ALG_STYLE_BACKGROUND, accent);
    alg_widget_set_style_color(btn_ok, ALG_STYLE_BACKGROUND, accent_hv, ALG_STATE_HOVER);
    alg_widget_set_style_color(btn_ok, ALG_STYLE_BACKGROUND, accent_pr, ALG_STATE_PRESSED);
    alg_widget_set_style_color_all(btn_ok, ALG_STYLE_TEXT_COLOR, alg_color{255, 255, 255, 255});
    alg_widget_set_style_color_all(btn_ok, ALG_STYLE_BORDER_COLOR, accent);
    alg_widget_set_style_number(btn_ok, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn_ok, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    algui::layout_item(btn_ok).width(84.0f).height(28.0f);

    alg_widget btn_cancel = alg_button_create(btn_row.handle(), &zr, "取消");
    alg_widget_set_font_size(btn_cancel, 12.5f);
    alg_widget_set_style_color_all(btn_cancel, ALG_STYLE_BACKGROUND, btn_bg);
    alg_widget_set_style_color(btn_cancel, ALG_STYLE_BACKGROUND, btn_hv, ALG_STATE_HOVER);
    alg_widget_set_style_color(btn_cancel, ALG_STYLE_BACKGROUND, btn_pr, ALG_STATE_PRESSED);
    alg_widget_set_style_color_all(btn_cancel, ALG_STYLE_TEXT_COLOR, ink);
    alg_widget_set_style_color_all(btn_cancel, ALG_STYLE_BORDER_COLOR, inp_bd);
    alg_widget_set_style_number(btn_cancel, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn_cancel, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    algui::layout_item(btn_cancel).width(84.0f).height(28.0f);
    ctx->btn_cancel = btn_cancel;

    alg_widget_on_click(btn_ok, [](alg_widget, void* u) { Ctx::commit(static_cast<Ctx*>(u)); }, ctx);
    alg_widget_on_click(btn_cancel, [](alg_widget, void* u) {
        auto* c = static_cast<Ctx*>(u);
        if (!c || c->done) return;
        c->done = true;
        if (c->sess) c->sess->request_close();
    }, ctx);
    alg_widget_on_key(root, [](alg_widget, int32_t key, int32_t, int32_t, int32_t, void* u) -> int32_t {
        auto* c = static_cast<Ctx*>(u);
        if (!c || c->done) return 0;
        if (key == ALG_KEY_ESCAPE) {
            c->done = true;
            if (c->sess) c->sess->request_close();
            return 1;
        }
        if (key == ALG_KEY_ENTER) {
            const alg_widget foc = (c->sess && c->sess->win) ? alg_window_focused_widget(c->sess->win) : 0;
            if (foc == c->btn_cancel) return 0;
            Ctx::commit(c);
            return 1;
        }
        return 0;
    }, ctx);

    algui_layout_apply(root);
    if (first_focus) {
        alg_widget_set_focus(first_focus);
        algui_edit_box_select_all(first_focus);
    }

    if (show) {
        finalize_and_show_dialog(std::move(sess), true);
        return nullptr;
    }
    return sess;
}

/// DLG 272：菜单编辑器（真实读写当前窗口 eobjparse::sections::Form::menus + 完整 77 快捷键 + 转到被选择事件）
std::unique_ptr<DialogSession> open_menu_editor_dialog(IdeApp& app, bool show,
                                                              bool* out_zero_diag) {
    if (is_debug_readonly(app)) return {};
    struct State {
        IdeApp* app = nullptr;
        size_t form_idx = 0;
        bool has_form = false;
        std::vector<core::DesignerMenuRow> rows;
        std::vector<std::string> shortcuts;
        int32_t cur = 0;
        bool syncing = false;
        alg_widget ed_cap =  0;
        alg_widget ed_name =  0;
        alg_widget cmb_key =  0;
        alg_widget chk_chk =  0;
        alg_widget chk_en =  0;
        alg_widget chk_vis =  0;
        alg_widget list =  0;
        alg_widget status_lbl =  0;
    };
    auto* st = new State{&app};
    st->shortcuts = core::form_menu_shortcut_labels();

    if (app.project_doc.loaded && !app.project_doc.raw.resource.forms.empty()) {
        st->form_idx = (app.active_form_index >= 0 &&
                        static_cast<size_t>(app.active_form_index) < app.project_doc.raw.resource.forms.size())
                           ? static_cast<size_t>(app.active_form_index)
                           : 0u;
        st->has_form = true;
        st->rows = core::load_form_menu_rows(app.project_doc.raw.resource.forms[st->form_idx]);
    } else if (!app.project_doc.loaded) {
        // 演示预览态（未打开工程）：预置常见菜单结构便于体验，确认时自动确保工程就绪并写入
        st->rows = {
            {0u, 0, "&F.文件", "菜单_文件", "", 0, false, true, true, 0u},
            {0u, 1, "&N.新建", "菜单_新建", "", 14, false, true, true, 0u}, // Ctrl+N
            {0u, 1, "&O.打开...", "菜单_打开", "", 15, false, true, true, 0u}, // Ctrl+O
            {0u, 1, "-", "菜单_分隔1", "", 0, false, true, true, 0u},
            {0u, 1, "&X.退出", "菜单_退出", "", 0, false, true, true, 0u},
            {0u, 0, "&H.帮助", "菜单_帮助", "", 0, false, true, true, 0u},
            {0u, 1, "&A.关于本程序", "菜单_关于", "", 27, false, true, true, 0u}, // F1
        };
    }

    auto set_status = [](State* s, const std::string& msg) {
        if (s && s->status_lbl) alg_widget_set_text(s->status_lbl, msg.c_str());
    };

    auto rebuild_list = [](State* s) {
        if (!s || !s->list) return;
        algui::ListView lv(s->list);
        lv.clear_rows();
        for (const auto& r : s->rows) {
            std::string indented;
            for (int i = 0; i < r.level; ++i) indented += "···· ";
            indented += r.caption.empty() ? "(未命名)" : r.caption;
            std::string flags;
            if (r.checked) flags += "选中 ";
            if (!r.enabled) flags += "禁用 ";
            if (!r.visible) flags += "隐藏";
            if (flags.empty()) flags = "正常";
            const char* key = (r.shortcut_idx >= 0 && r.shortcut_idx < static_cast<int32_t>(s->shortcuts.size()))
                                  ? s->shortcuts[static_cast<size_t>(r.shortcut_idx)].c_str()
                                  : "（无）";
            const char* cells[4] = {indented.c_str(), r.name.c_str(), key, flags.c_str()};
            lv.add_row(cells, 4);
        }
        if (s->cur >= 0 && s->cur < static_cast<int32_t>(s->rows.size())) {
            algui_list_view_set_selected(s->list, s->cur);
        }
    };

    auto load_fields = [](State* s) {
        if (!s) return;
        s->syncing = true;
        if (s->cur < 0 || s->cur >= static_cast<int32_t>(s->rows.size())) {
            if (s->ed_cap) alg_widget_set_text(s->ed_cap, "");
            if (s->ed_name) alg_widget_set_text(s->ed_name, "");
            if (s->cmb_key) algui_combo_box_set_selected(s->cmb_key, 0);
            if (s->chk_chk) algui_check_box_set_checked(s->chk_chk, 0);
            if (s->chk_en) algui_check_box_set_checked(s->chk_en, 1);
            if (s->chk_vis) algui_check_box_set_checked(s->chk_vis, 1);
            s->syncing = false;
            return;
        }
        const auto& r = s->rows[static_cast<size_t>(s->cur)];
        if (s->ed_cap) alg_widget_set_text(s->ed_cap, r.caption.c_str());
        if (s->ed_name) alg_widget_set_text(s->ed_name, r.name.c_str());
        if (s->cmb_key) algui_combo_box_set_selected(s->cmb_key, r.shortcut_idx);
        if (s->chk_chk) algui_check_box_set_checked(s->chk_chk, r.checked ? 1 : 0);
        if (s->chk_en) algui_check_box_set_checked(s->chk_en, r.enabled ? 1 : 0);
        if (s->chk_vis) algui_check_box_set_checked(s->chk_vis, r.visible ? 1 : 0);
        s->syncing = false;
    };

    auto commit_fields = [](State* s) {
        if (!s || s->syncing || s->cur < 0 || s->cur >= static_cast<int32_t>(s->rows.size())) return;
        auto& r = s->rows[static_cast<size_t>(s->cur)];
        if (s->ed_cap) r.caption = alg_widget_get_text(s->ed_cap);
        if (s->ed_name) r.name = alg_widget_get_text(s->ed_name);
        if (s->cmb_key) r.shortcut_idx = std::max(0, algui_combo_box_selected(s->cmb_key));
        if (s->chk_chk) r.checked = algui_check_box_is_checked(s->chk_chk) != 0;
        if (s->chk_en) r.enabled = algui_check_box_is_checked(s->chk_en) != 0;
        if (s->chk_vis) r.visible = algui_check_box_is_checked(s->chk_vis) != 0;
    };

    auto persist_to_project = [set_status](State* s) -> bool {
        if (!s || !s->app) return false;
        IdeApp& a = *s->app;
        if (!a.project_doc.loaded) {
            if (!ensure_project_doc_ready(a)) {
                set_status(s, "无法初始化当前工程文档，菜单未保存。");
                return false;
            }
        }
        if (a.project_doc.raw.resource.forms.empty()) {
            set_status(s, "当前工程不包含窗口（控制台/DLL/模块工程无窗口菜单）。");
            return false;
        }
        const size_t fi = (a.active_form_index >= 0 &&
                           static_cast<size_t>(a.active_form_index) < a.project_doc.raw.resource.forms.size())
                              ? static_cast<size_t>(a.active_form_index)
                              : 0u;
        std::string err;
        if (!core::save_form_menu_rows(a.project_doc.raw.resource.forms[fi],
                                       a.project_doc.raw.program.allocatedId,
                                       s->rows, err)) {
            set_status(s, "校验失败：" + err);
            return false;
        }
        a.project_doc.raw.resource.present = true;
        a.project_doc.dirty = true;
        if (a.fne_host.is_bridged() && a.fne_host.core_loaded() && !a.fne_host.live_units().empty()) {
            (void)a.fne_host.set_form_menus(a.project_doc.raw.resource.forms[fi].menus);
            refresh_designer_frame(a);
        }
        if (a.designer_canvas) alg_widget_invalidate(a.designer_canvas);
        log_out(a, ALG_CONSOLE_INFO,
                "菜单编辑器已写入当前窗口 eobjparse::Form::menus（共 " + std::to_string(s->rows.size()) + " 项）");
        sync_status_and_title(a, ("已保存窗口菜单（共 " + std::to_string(s->rows.size()) + " 项）").c_str());
        return true;
    };

    return open_json_dialog(
        app.engine, app.window, "menu_editor", "菜单编辑器", 608, 444, true,
        [st, rebuild_list, load_fields](DialogSession& sess) {
            st->ed_cap = sess.find("me_caption");
            st->ed_name = sess.find("me_name");
            st->cmb_key = sess.find("me_shortcut");
            st->chk_chk = sess.find("me_checked");
            st->chk_en = sess.find("me_enabled");
            st->chk_vis = sess.find("me_visible");
            st->list = sess.find("me_list");
            st->status_lbl = sess.find("me_status");
            if (st->cmb_key) {
                const alg_item_model sm = make_string_vec_model(&st->shortcuts);
                algui_combo_box_set_model(st->cmb_key, &sm);
                algui_combo_box_set_selected(st->cmb_key, 0);
            }
            if (st->list) {
                alg_list_column cols[4]{
                    {"菜单标题", 230.0f, 120.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"名称", 130.0f, 80.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"快捷键", 96.0f, 64.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"状态", 0.0f, 60.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                };
                algui_list_view_set_column_defs(st->list, cols, 4);
                algui_list_view_on_select(
                    st->list,
                    [](alg_widget, int32_t row, void* u) {
                        auto* s = static_cast<State*>(u);
                        if (!s || row < 0 || row >= static_cast<int32_t>(s->rows.size())) return;
                        s->cur = row;
                        s->syncing = true;
                        const auto& r = s->rows[static_cast<size_t>(row)];
                        if (s->ed_cap) alg_widget_set_text(s->ed_cap, r.caption.c_str());
                        if (s->ed_name) alg_widget_set_text(s->ed_name, r.name.c_str());
                        if (s->cmb_key) algui_combo_box_set_selected(s->cmb_key, r.shortcut_idx);
                        if (s->chk_chk) algui_check_box_set_checked(s->chk_chk, r.checked ? 1 : 0);
                        if (s->chk_en) algui_check_box_set_checked(s->chk_en, r.enabled ? 1 : 0);
                        if (s->chk_vis) algui_check_box_set_checked(s->chk_vis, r.visible ? 1 : 0);
                        s->syncing = false;
                    },
                    st);
                st->cur = st->rows.empty() ? -1 : 0;
                rebuild_list(st);
                load_fields(st);
            }
            sess.cleanup = [st] { delete st; };
        },
        [st, rebuild_list, load_fields, commit_fields, persist_to_project, set_status](DialogSession& sess, const char* cmd, const char*) {
            commit_fields(st);
            if (std::strcmp(cmd, "indent_left") == 0 && st->cur >= 0 && st->cur < static_cast<int32_t>(st->rows.size())) {
                st->rows[static_cast<size_t>(st->cur)].level = std::max(0, st->rows[static_cast<size_t>(st->cur)].level - 1);
                rebuild_list(st);
            } else if (std::strcmp(cmd, "indent_right") == 0 && st->cur >= 0 && st->cur < static_cast<int32_t>(st->rows.size())) {
                const int32_t max_lvl = (st->cur == 0) ? 0 : std::min(4, st->rows[static_cast<size_t>(st->cur - 1)].level + 1);
                st->rows[static_cast<size_t>(st->cur)].level = std::min(max_lvl, st->rows[static_cast<size_t>(st->cur)].level + 1);
                rebuild_list(st);
            } else if (std::strcmp(cmd, "move_up") == 0 && st->cur > 0) {
                std::swap(st->rows[static_cast<size_t>(st->cur)], st->rows[static_cast<size_t>(st->cur - 1)]);
                --st->cur;
                if (st->cur == 0) st->rows[0].level = 0;
                rebuild_list(st);
            } else if (std::strcmp(cmd, "move_down") == 0 && st->cur >= 0 && st->cur + 1 < static_cast<int32_t>(st->rows.size())) {
                std::swap(st->rows[static_cast<size_t>(st->cur)], st->rows[static_cast<size_t>(st->cur + 1)]);
                ++st->cur;
                if (st->cur == 1) st->rows[0].level = 0;
                rebuild_list(st);
            } else if (std::strcmp(cmd, "insert_before") == 0 || std::strcmp(cmd, "insert_after") == 0) {
                const int32_t lvl = (!st->rows.empty() && st->cur >= 0) ? st->rows[static_cast<size_t>(st->cur)].level : 0;
                const int32_t pos = st->rows.empty() ? 0 : (std::strcmp(cmd, "insert_before") == 0 ? st->cur : st->cur + 1);
                const std::string nm = "菜单项_" + std::to_string(st->rows.size() + 1);
                core::DesignerMenuRow nr;
                nr.level = (pos == 0) ? 0 : lvl;
                nr.caption = "新菜单项";
                nr.name = nm;
                st->rows.insert(st->rows.begin() + pos, std::move(nr));
                st->cur = pos;
                rebuild_list(st);
                load_fields(st);
            } else if (std::strcmp(cmd, "delete_item") == 0 && !st->rows.empty() && st->cur >= 0) {
                st->rows.erase(st->rows.begin() + st->cur);
                if (!st->rows.empty()) st->rows[0].level = 0;
                st->cur = std::min(st->cur, static_cast<int32_t>(st->rows.size()) - 1);
                rebuild_list(st);
                load_fields(st);
            } else if (std::strcmp(cmd, "gen_event") == 0) {
                if (st->cur < 0 || st->cur >= static_cast<int32_t>(st->rows.size())) {
                    set_status(st, "请先选中一个非分隔线菜单项。");
                    return;
                }
                const auto& r = st->rows[static_cast<size_t>(st->cur)];
                if (r.caption == "-" || r.name.empty()) {
                    set_status(st, "分隔线或空名称菜单项不能生成事件。");
                    return;
                }
                const std::string mname = r.name;
                if (persist_to_project(st)) {
                    (void)open_or_create_menu_click_event(*st->app, mname);
                    sess.request_close();
                }
            } else if (std::strcmp(cmd, "ok") == 0) {
                if (persist_to_project(st)) {
                    sess.request_close();
                }
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// 智能未定义变量新建弹窗（对标 MFC DIALOG 242 + 实时类型推导与前缀路由）
std::unique_ptr<DialogSession> open_new_variable_dialog(
    IdeApp& app,
    const core::SmartVarCandidate& candidate,
    bool show,
    std::function<void(const std::string& final_name, core::SmartVarScope scope,
                       const std::string& type_name, bool is_array)> on_confirm,
    std::function<void()> on_cancel,
    bool* out_zero_diag) {
    struct State {
        IdeApp*                 app = nullptr;
        core::SmartVarCandidate candidate;
        std::function<void(const std::string&, core::SmartVarScope, const std::string&, bool)> on_confirm;
        std::function<void()>   on_cancel;
        std::vector<std::string> type_items;
        alg_widget              lbl_header = 0;
        alg_widget              badge_box = 0;
        alg_widget              lbl_badge = 0;
        alg_widget              r_local = 0;
        alg_widget              r_asm = 0;
        alg_widget              r_global = 0;
        alg_widget              cmb_type = 0;
        alg_widget              chk_array = 0;
        alg_widget              chk_auto_infer = 0;
        alg_widget              chk_auto_create_silent = 0;
        bool                    confirmed = false;
        bool                    cancel_notified = false;
        bool                    self_owned = false;

        void select_type(const std::string& tname) const {
            if (!cmb_type) return;
            const std::string effective = tname.empty() ? std::string("整数型") : tname;
            int32_t found = -1;
            for (size_t i = 0; i < type_items.size(); ++i) {
                if (type_items[i] == effective) {
                    found = static_cast<int32_t>(i);
                    break;
                }
            }
            if (found >= 0) {
                algui_combo_box_set_selected(cmb_type, found);
            }
            algui_combo_box_set_text(cmb_type, effective.c_str());
        }

        void refresh_badge() const {
            if (!lbl_badge) return;
            const bool lt = active_light_theme();
            const bool infer_on = !chk_auto_infer || algui_check_box_is_checked(chk_auto_infer) != 0;
            const bool has_inf = infer_on && candidate.has_inference && !candidate.inferred_type.empty();

            std::string badge_txt;
            if (has_inf) {
                badge_txt = "智能推导：" + candidate.inferred_type;
                if (candidate.inferred_array) badge_txt += " 数组";
                if (!candidate.reason.empty()) badge_txt += "（" + candidate.reason + "）";
            } else if (infer_on) {
                badge_txt = "默认类型：整数型";
            } else {
                badge_txt = "自动推导已关闭 · 默认类型：整数型";
            }
            alg_widget_set_text(lbl_badge, badge_txt.c_str());

            const alg_color pill_bg = has_inf
                ? (lt ? alg_color{232, 229, 247, 255} : alg_color{59, 51, 96, 175})
                : (lt ? alg_color{238, 238, 244, 255} : alg_color{42, 42, 46, 255});
            const alg_color pill_bd = has_inf
                ? (lt ? alg_color{166, 154, 232, 255} : alg_color{113, 96, 232, 180})
                : (lt ? alg_color{206, 206, 216, 255} : alg_color{62, 62, 70, 255});
            const alg_color pill_fg = has_inf
                ? (lt ? alg_color{67, 55, 148, 255} : alg_color{204, 194, 255, 255})
                : (lt ? alg_color{90, 90, 102, 255} : alg_color{166, 166, 172, 255});

            if (badge_box) {
                alg_widget_set_style_color_all(badge_box, ALG_STYLE_BACKGROUND, pill_bg);
                alg_widget_set_style_color_all(badge_box, ALG_STYLE_BORDER_COLOR, pill_bd);
                alg_widget_set_style_number(badge_box, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
                alg_widget_set_style_number(badge_box, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
            }
            alg_widget_set_style_color_all(lbl_badge, ALG_STYLE_TEXT_COLOR, pill_fg);
            alg_widget_set_font_size(lbl_badge, 11.5f);
        }
    };

    auto* st = new State();
    st->app = &app;
    st->candidate = candidate;
    st->on_confirm = std::move(on_confirm);
    st->on_cancel = std::move(on_cancel);
    st->self_owned = show;

    return open_json_dialog(
        app.engine, app.window, "new_variable", "新建变量", 420, 314, false,
        [st](DialogSession& sess) {
            st->lbl_header = sess.find("nv_header");
            st->badge_box = sess.find("nv_badge_box");
            st->lbl_badge = sess.find("nv_badge");
            st->r_local = sess.find("nv_scope_local");
            st->r_asm = sess.find("nv_scope_asm");
            st->r_global = sess.find("nv_scope_global");
            st->cmb_type = sess.find("nv_type");
            st->chk_array = sess.find("nv_array");
            st->chk_auto_infer = sess.find("nv_auto_infer");
            st->chk_auto_create_silent = sess.find("nv_auto_create_silent");

            if (st->lbl_header) {
                const std::string hdr = "找不到指定的变量名称：" + st->candidate.name;
                alg_widget_set_text(st->lbl_header, hdr.c_str());
                alg_widget_set_font_size(st->lbl_header, 13.0f);
                alg_widget_set_style_number(st->lbl_header, ALG_STYLE_FONT_WEIGHT, 600.0f, ALG_STYLE_ANY_STATE);
            }

            if (st->r_local) {
                algui_radio_set_checked(st->r_local, st->candidate.default_scope == core::SmartVarScope::Local ? 1 : 0);
            }
            if (st->r_asm) {
                algui_radio_set_checked(st->r_asm, st->candidate.default_scope == core::SmartVarScope::Assembly ? 1 : 0);
            }
            if (st->r_global) {
                algui_radio_set_checked(st->r_global, st->candidate.default_scope == core::SmartVarScope::Global ? 1 : 0);
            }

            // 预置 12 项标准易语言基本类型 + 工程自定义数据类型 + 核心组件类型 + 推导类型回退
            static constexpr const char* kPrimitives[] = {
                "整数型", "文本型", "逻辑型", "双精度小数型",
                "小数型", "长整数型", "短整数型", "字节型",
                "字节集", "日期时间型", "子程序指针", "通用型"
            };
            st->type_items.assign(std::begin(kPrimitives), std::end(kPrimitives));
            auto add_unique_type = [st](const std::string& nm) {
                if (nm.empty()) return;
                for (const auto& ex : st->type_items) {
                    if (ex == nm) return;
                }
                st->type_items.push_back(nm);
                if (st->cmb_type) algui_combo_box_add_item(st->cmb_type, nm.c_str());
            };
            if (st->app) {
                for (const auto& dt : st->app->project_doc.raw.program.dataTypes) {
                    add_unique_type(dt.name);
                }
                for (const auto& tm : st->app->sdk_meta.types()) {
                    if (tm.library_slot == 0u && !tm.hidden && !tm.name.empty()) {
                        add_unique_type(tm.name);
                    }
                }
            }
            if (!st->candidate.inferred_type.empty()) {
                add_unique_type(st->candidate.inferred_type);
            }

            const bool init_infer = st->app ? st->app->general_settings.auto_infer_var_type : true;
            if (st->chk_auto_infer) {
                algui_check_box_set_checked(st->chk_auto_infer, init_infer ? 1 : 0);
                alg_widget_on_click(
                    st->chk_auto_infer,
                    [](alg_widget w, void* u) {
                        auto* s = static_cast<State*>(u);
                        if (!s || !s->app) return;
                        const bool on = algui_check_box_is_checked(w) != 0;
                        s->app->general_settings.auto_infer_var_type = on;
                        if (!s->app->suppress_mru_persist) {
                            (void)core::save_ide_general_settings(s->app->general_settings);
                        }
                        if (on && !s->candidate.inferred_type.empty()) {
                            s->select_type(s->candidate.inferred_type);
                            if (s->chk_array) algui_check_box_set_checked(s->chk_array, s->candidate.inferred_array ? 1 : 0);
                        } else {
                            s->select_type("整数型");
                            if (s->chk_array) algui_check_box_set_checked(s->chk_array, 0);
                        }
                        s->refresh_badge();
                    },
                    st);
            }

            if (st->chk_auto_create_silent) {
                const bool init_silent = st->app ? st->app->general_settings.smart_var_auto_create_silent : false;
                algui_check_box_set_checked(st->chk_auto_create_silent, init_silent ? 1 : 0);
                alg_widget_on_click(
                    st->chk_auto_create_silent,
                    [](alg_widget w, void* u) {
                        auto* s = static_cast<State*>(u);
                        if (!s) return;
                        const bool silent_on = algui_check_box_is_checked(w) != 0;
                        if (silent_on && s->chk_auto_infer && algui_check_box_is_checked(s->chk_auto_infer) == 0) {
                            algui_check_box_set_checked(s->chk_auto_infer, 1);
                            if (s->app) s->app->general_settings.auto_infer_var_type = true;
                            if (!s->candidate.inferred_type.empty()) {
                                s->select_type(s->candidate.inferred_type);
                                if (s->chk_array) algui_check_box_set_checked(s->chk_array, s->candidate.inferred_array ? 1 : 0);
                            }
                            s->refresh_badge();
                        }
                    },
                    st);
            }

            if (init_infer && !st->candidate.inferred_type.empty()) {
                st->select_type(st->candidate.inferred_type);
                if (st->chk_array) algui_check_box_set_checked(st->chk_array, st->candidate.inferred_array ? 1 : 0);
            } else {
                st->select_type("整数型");
                if (st->chk_array) algui_check_box_set_checked(st->chk_array, 0);
            }
            st->refresh_badge();

            sess.cleanup = [st] {
                if (st->self_owned && !st->confirmed && !st->cancel_notified && st->on_cancel) {
                    auto cb = std::move(st->on_cancel);
                    st->cancel_notified = true;
                    delete st;
                    cb();
                    return;
                }
                delete st;
            };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "ok") == 0) {
                core::SmartVarScope scope = core::SmartVarScope::Local;
                if (st->r_global && algui_radio_checked(st->r_global) != 0) {
                    scope = core::SmartVarScope::Global;
                } else if (st->r_asm && algui_radio_checked(st->r_asm) != 0) {
                    scope = core::SmartVarScope::Assembly;
                }
                char tbuf[128]{};
                if (st->cmb_type) {
                    algui_combo_box_text(st->cmb_type, tbuf, static_cast<int32_t>(sizeof(tbuf)));
                    if (!tbuf[0]) {
                        algui_combo_box_selected_text(st->cmb_type, tbuf, static_cast<int32_t>(sizeof(tbuf)));
                    }
                }
                std::string type_name = tbuf;
                while (!type_name.empty() && (type_name.front() == ' ' || type_name.front() == '\t')) {
                    type_name.erase(type_name.begin());
                }
                while (!type_name.empty() && (type_name.back() == ' ' || type_name.back() == '\t')) {
                    type_name.pop_back();
                }
                if (type_name.empty()) type_name = "整数型";
                const bool is_array = st->chk_array && algui_check_box_is_checked(st->chk_array) != 0;

                if (st->app) {
                    bool settings_changed = false;
                    if (st->chk_auto_infer) {
                        const bool infer_on = algui_check_box_is_checked(st->chk_auto_infer) != 0;
                        if (st->app->general_settings.auto_infer_var_type != infer_on) {
                            st->app->general_settings.auto_infer_var_type = infer_on;
                            settings_changed = true;
                        }
                    }
                    if (st->chk_auto_create_silent) {
                        const bool silent_on = algui_check_box_is_checked(st->chk_auto_create_silent) != 0;
                        if (st->app->general_settings.smart_var_auto_create_silent != silent_on) {
                            st->app->general_settings.smart_var_auto_create_silent = silent_on;
                            settings_changed = true;
                        }
                    }
                    if (settings_changed && !st->app->suppress_mru_persist) {
                        (void)core::save_ide_general_settings(st->app->general_settings);
                    }
                }

                std::string final_name = st->candidate.name;
                if (st->app && st->app->general_settings.smart_var_strip_prefix &&
                    !st->candidate.matched_prefix.empty() &&
                    scope == st->candidate.default_scope &&
                    final_name.size() > st->candidate.matched_prefix.size() &&
                    final_name.starts_with(st->candidate.matched_prefix)) {
                    final_name.erase(0, st->candidate.matched_prefix.size());
                }

                st->confirmed = true;
                auto cb = std::move(st->on_confirm);
                sess.request_close();
                if (cb) cb(final_name, scope, type_name, is_array);
            } else if (std::strcmp(cmd, "cancel") == 0) {
                st->cancel_notified = true;
                auto cb = std::move(st->on_cancel);
                sess.request_close();
                if (cb) cb();
            }
        },
        show, out_zero_diag);
}

} // namespace easycore_ide
