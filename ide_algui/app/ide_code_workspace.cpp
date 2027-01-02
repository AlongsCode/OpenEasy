#include "ide_code_workspace_internal.hpp"
#include "dialogs_assets.h"
#include "dialogs_ide.h"
#include "ide_core/ide_debug_session.hpp"
#include "ide_core/ide_text_utils.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>

namespace easycore_ide {

// ---- 代码编辑器主体初始化与交互回调装配 ---------------------------------------

namespace {

alg_widget s_pending_smart_var_ed = 0;
int32_t    s_pending_smart_var_row = -1;
alg_widget s_pending_enter_ed = 0;
int32_t    s_pending_enter_prev_rows = -1;
bool       s_restoring_default_param = false;

// 展开参数子表中若用户把带 HAS_DEFAULT_VALUE 的参数清空（如 信息框 的参数二「按钮」），自动回填默认值
void restore_emptied_sdk_default_params(IdeApp& app, alg_widget ed, int32_t row) {
    if (!ed || row < 0 || s_restoring_default_param) return;
    if (algui_code_editor_row_decl_kind(ed, row) != ALGUI_CODE_DECL_NONE) return;
    if (!algui_code_editor_is_param_expanded(ed, row)) return;
    const int32_t pcnt = algui_code_editor_param_count(ed, row);
    if (pcnt <= 0) return;

    const char* raw_stmt = algui_code_editor_cell_text(ed, row, 0);
    if (!raw_stmt || !raw_stmt[0]) return;
    const std::string_view stmt(raw_stmt);
    // 找出顶层调用的 callee（按 UTF-8 标识符边界逆向提取，避免单字节 find_last_of 误截中文）
    const size_t lp = std::min(stmt.find('('), stmt.find("（"));
    if (lp == std::string_view::npos) return;
    size_t callee_end = lp;
    while (callee_end > 0 && static_cast<unsigned char>(stmt[callee_end - 1]) <= 0x20u) --callee_end;
    if (callee_end == 0) return;
    size_t callee_beg = callee_end;
    while (callee_beg > 0) {
        const unsigned char c = static_cast<unsigned char>(stmt[callee_beg - 1]);
        if (c >= 0x80u) {
            if (callee_beg >= 3) {
                const std::string_view tri = stmt.substr(callee_beg - 3, 3);
                if (tri == "＝" || tri == "＋" || tri == "－" || tri == "≠" || tri == "≥" ||
                    tri == "≤" || tri == "，" || tri == "（" || tri == "）" || tri == "“" || tri == "”") {
                    break;
                }
            }
            if (callee_beg >= 2) {
                const std::string_view bi = stmt.substr(callee_beg - 2, 2);
                if (bi == "×" || bi == "÷") break;
            }
            --callee_beg;
            continue;
        }
        if (std::isalnum(c) || c == '_' || c == '.' || c == ':') {
            --callee_beg;
            continue;
        }
        break;
    }
    const std::string_view callee = stmt.substr(callee_beg, callee_end - callee_beg);
    if (callee.empty()) return;

    LiveCompletionScope scope;
    prepare_live_completion_scope(app, ed, row, 0, scope,
                                  false, false, false, /*force_statement_role=*/true);

    const auto sig = core::resolve_call_signature(scope.req, callee);
    if (!sig.active || !sig.is_sdk || sig.params.empty()) return;

    const int32_t limit = std::min<int32_t>(pcnt, static_cast<int32_t>(sig.params.size()));
    for (int32_t i = 0; i < limit; ++i) {
        if (sig.params[static_cast<size_t>(i)].default_literal.empty()) continue;
        algui_code_param_meta meta{};
        meta.struct_size = sizeof(meta);
        char vbuf[256]{};
        if (algui_code_editor_get_param_item(ed, row, i, &meta, vbuf, static_cast<int32_t>(sizeof(vbuf))) != 0) {
            if (core::trim_ascii_sv(vbuf).empty()) {
                s_restoring_default_param = true;
                (void)algui_code_editor_set_param_value(ed, row, i,
                    sig.params[static_cast<size_t>(i)].default_literal.c_str());
                s_restoring_default_param = false;
            }
        }
    }
}

} // namespace

void configure_code_editor(IdeApp& app, alg_widget ce) {
    if (!ce) return;
    algui_code_editor_set_readonly(ce, is_debug_readonly(app) || app.safe_view_only);
    algui::CodeEditor(ce)
        .show_grid(app.editor_settings.show_code_grid)
        .show_line_numbers(app.editor_settings.show_line_numbers)
        .show_folds(true)
        .show_gutter_marks(true);
    populate_krnln_syntax_words(ce, &app.sdk_meta, active_project_target_os(app));
    sync_global_word_list(app, ce);
    sync_defined_macro_words(app, ce);
    apply_code_editor_settings_to_widget(app, ce);

    app.intellisense.on_after_apply = [&app](alg_widget ed) {
        int32_t r = -1, c = -1;
        if (!algui_code_editor_active_cell(ed, &r, &c) || r < 0 || c < 0) return;
        const char* cur = read_editor_live_cell_text(app, ed, r, c);
        const int32_t cb = algui_code_editor_active_caret_byte(ed);
        refresh_editor_overlays(app, ed, r, c, cur ? cur : "", cb, false, /*update_intellisense=*/false);
    };

    app.intellisense.build_call_parens = [&app](alg_widget ed,
                                                std::string_view prefix,
                                                const core::CompletionCandidate& cand,
                                                int32_t& out_caret_rel) -> std::string {
        int32_t r = -1, c = -1;
        if (!ed || !algui_code_editor_active_cell(ed, &r, &c) || r < 0 || c != 0) return {};
        LiveCompletionScope scope;
        if (!prepare_live_completion_scope(app, ed, r, c, scope,
                                           false, false, /*require_statement_role=*/true)) {
            return {};
        }

        std::string_view p = prefix;
        while (!p.empty() && (p.back() == ' ' || p.back() == '\t')) p.remove_suffix(1);
        std::string callee;
        if (!p.empty() && (p.back() == '.' || p.ends_with("．"))) {
            // 成员调用 `recv.` + `方法`
            size_t start = p.size();
            while (start > 0) {
                const unsigned char ch = static_cast<unsigned char>(p[start - 1]);
                if (ch == ' ' || ch == '\t' || ch == '(' || ch == ',' || ch == '=' ||
                    ch == '+' || ch == '-' || ch == '*' || ch == '/') break;
                --start;
            }
            callee.assign(p.substr(start));
        }
        callee += cand.insert_text;

        std::string out = format_sdk_default_call_parens(scope.req, callee);
        if (!out.empty()) out_caret_rel = 2; // 光标落于首个参数槽位 `信息框 (|, 0, , )`
        return out;
    };

    algui_code_editor_on_draft(ce, [](alg_widget ed, int32_t row, int32_t col, const char* txt, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        sync_toolbar_state(a);
        a.last_caret_row = row;
        a.last_caret_col = col;
        const int32_t cb = algui_code_editor_active_caret_byte(ed);
        refresh_editor_overlays(a, ed, row, col, txt ? txt : "", cb, false, /*update_intellisense=*/true);
        a.skip_next_caret_overlay = true;
    }, &app);

    algui_code_editor_on_caret_change(ce, [](alg_widget ed, int32_t row, int32_t col,
                                             int32_t caret_byte, const char* txt, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        sync_toolbar_state(a);
        algui_code_active_param_info ap{};
        ap.struct_size = sizeof(ap);
        const bool in_param = (algui_code_editor_active_param_info(ed, &ap) != 0 && ap.row == row && ap.param_index >= 0);
        const int32_t cur_param_idx = in_param ? ap.param_index : -1;
        const bool cur_param_label = in_param && ap.label_hit != 0;
        const std::string_view cur_param_callee = in_param ? std::string_view(ap.callee_utf8) : std::string_view{};
        const bool entered_new_cell = (row != a.last_caret_row || col != a.last_caret_col ||
                                       cur_param_idx != a.last_caret_param_idx ||
                                       cur_param_label != a.last_caret_param_label ||
                                       cur_param_callee != a.last_caret_param_callee);
        a.last_caret_row = row;
        a.last_caret_col = col;
        a.last_caret_param_idx = cur_param_idx;
        a.last_caret_param_label = cur_param_label;
        a.last_caret_param_callee.assign(cur_param_callee.data(), cur_param_callee.size());

        const bool skip_dup = !entered_new_cell && a.skip_next_caret_overlay;
        a.skip_next_caret_overlay = false;
        if (skip_dup) {
            sync_statusbar_context_only(a);
            return;
        }

        // 点进类型/返回值/基类格但不打字时不主动弹补全（输入字符如 "平"/"pt" 才自动弹，空着想看按 Ctrl+Space）；
        // 点进布尔/枚举扩展属性的“属性值”格时自动弹出选项下拉（如 真/假），对齐火山属性表体验
        bool auto_attr_val = false;
        if (entered_new_cell) {
            a.intellisense.hide();
            // 语句行不可能是扩展属性值格，跳过整页导出与上下文检测
            if (algui_code_editor_row_decl_kind(ed, row) != ALGUI_CODE_DECL_NONE) {
                LiveEditorContext cctx;
                detect_live_editor_context(ed, row, col, a.project_doc.raw, a.active_assembly(), cctx);
                if (cctx.role == core::CompletionCellRole::AttrValue && !cctx.attr_name.empty()) {
                    auto_attr_val = true;
                }
            }
        }
        refresh_editor_overlays(a, ed, row, col, txt ? txt : "", caret_byte,
                                auto_attr_val, auto_attr_val, false, auto_attr_val);
        // 提示页处于激活状态时：点击/切到函数或符号格自动在提示页刷新文档，无需按 F1
        if (ide_hint_pane_active(a)) {
            (void)show_context_help_at_cell(a, ed, row, col, caret_byte, /*activate_tab=*/false);
        }
        sync_statusbar_context_only(a);
    }, &app);

    algui_code_editor_on_key_code_preview(ce, [](alg_widget ed, int32_t key, int32_t key_code,
                                                 int32_t shift, int32_t ctrl, int32_t alt, void* u) -> int32_t {
        auto& a = *static_cast<IdeApp*>(u);
        // 拦截纯 Alt (ALG_KEY_MENU / VK_MENU)，避免旧版预编 libalgui.so 中 edit_box 将 Alt 误判为右键菜单键
        if (key == ALG_KEY_MENU) return 1;
        // 跨页智能粘贴（对齐原版 e.exe）：任意页签粘贴含 .全局变量 / .数据类型 / .DLL命令 / .常量 时自动归类写入对应声明表
        if (((!shift && ctrl && !alt && (key_code == 'V' || key_code == 'v')) ||
             (shift && !ctrl && !alt && key_code == 0x2D)) &&
            !is_debug_readonly(a) && !a.safe_view_only) {
            if (try_smart_paste_in_editor(a, ed)) return 1;
        }
        // 空声明页（DLL / 自定义数据类型 / 全局变量 / 常量 / 资源）在第一行空行直接按 Enter -> 立即新建一条对应声明
        if (key == ALG_KEY_ENTER && !shift && !ctrl && !alt && !is_debug_readonly(a) && !a.safe_view_only) {
            if (const DocTabInfo* tab = find_doc_tab_for_editor(a, ed);
                tab && tab->kind == DocTabInfo::Kind::Code &&
                (tab->key == "code:dll" || tab->key == "code:datatypes" ||
                 tab->key == "code:globals" || tab->key == "code:constants" ||
                 tab->key == "code:resources")) {
                int32_t ar = -1, ac = -1;
                if (algui_code_editor_row_count(ed) == 1 &&
                    algui_code_editor_active_cell(ed, &ar, &ac) && ar == 0 &&
                    algui_code_editor_row_decl_kind(ed, 0) == ALGUI_CODE_DECL_NONE) {
                    const char* cur_txt = read_editor_live_cell_text(a, ed, 0, 0);
                    if (core::trim_ascii_sv(cur_txt ? cur_txt : "").empty()) {
                        if (tab->key == "code:dll") insert_dll_cmd(a);
                        else if (tab->key == "code:datatypes") insert_datatype_cmd(a);
                        else if (tab->key == "code:globals") insert_global_var_cmd(a);
                        else if (tab->key == "code:constants") insert_constant_cmd(a);
                        else if (tab->key == "code:resources") insert_binary_resource_cmd(a, edk::ids::ResourceKind::Picture);
                        return 1;
                    }
                }
            }
        }
        // 资源表：选中某行按 Enter -> 在该行下方插入新资源（Ctrl+N 仍在末尾追加）
        if (key == ALG_KEY_ENTER && !shift && !ctrl && !alt && !is_debug_readonly(a) && !a.safe_view_only) {
            if (const DocTabInfo* tab2 = find_doc_tab_for_editor(a, ed);
                tab2 && tab2->kind == DocTabInfo::Kind::Code && tab2->key == "code:resources") {
                int32_t ar = -1, ac = -1;
                if (algui_code_editor_active_cell(ed, &ar, &ac) && ar >= 0 &&
                    algui_code_editor_row_decl_kind(ed, ar) == ALGUI_CODE_DECL_RESOURCE) {
                    insert_binary_resource_cmd(a, edk::ids::ResourceKind::Picture, ar);
                    return 1;
                }
            }
        }
        if (key == ALG_KEY_SPACE && ctrl && !shift && !alt) {
            int32_t r = -1, c = -1;
            if (algui_code_editor_active_cell(ed, &r, &c) && r >= 0 && c >= 0) {
                const char* cur = read_editor_live_cell_text(a, ed, r, c);
                const int32_t cb = algui_code_editor_active_caret_byte(ed);
                refresh_editor_overlays(a, ed, r, c, cur ? cur : "", cb,
                                        /*manual_trigger=*/true, /*update_intellisense=*/true);
                return 1;
            }
        }
        const bool was_engaged =
            a.intellisense.is_visible() && a.intellisense.target_editor == ed && a.intellisense.keyboard_engaged;
        if (a.intellisense.is_visible() && a.intellisense.target_editor == ed) {
            a.intellisense.auto_fill_params = a.general_settings.auto_fill_param_placeholders;
            if (a.intellisense.handle_key(key, shift, ctrl, alt)) return 1;
        }
        // 函数调用内按 Tab / Shift+Tab 在参数槽位间快速跳转（补全弹窗未打开时生效）
        if (key == ALG_KEY_TAB && !ctrl && !alt) {
            if (try_jump_param_slot_in_editor(a, ed, shift != 0)) return 1;
        }
        // 对齐原版 e.exe：未按 ↓ 手动选中候选时，仅对「精准匹配」（如 xxk / xinxikuang / 信息框）
        // 在按空格/回车时自动展开为 `信息框 ()`；前缀匹配（xx / xinxi / 信息）保持原输入，须按 ↓ 选中。
        s_pending_smart_var_ed = 0;
        s_pending_smart_var_row = -1;
        s_pending_enter_ed = 0;
        s_pending_enter_prev_rows = -1;
        if (!was_engaged && !shift && !ctrl && !alt) {
            if (key == ALG_KEY_SPACE) {
                if (try_auto_expand_exact_in_editor(a, ed, ExactExpandTrigger::Space)) return 1;
            } else if (key == ALG_KEY_ENTER) {
                s_pending_enter_ed = ed;
                s_pending_enter_prev_rows = algui_code_editor_row_count(ed);
                (void)try_auto_expand_exact_in_editor(a, ed, ExactExpandTrigger::Enter);
                (void)try_normalize_statement_calls_in_editor(a, ed);
                if (a.general_settings.precompile_prompt_new_var && !a.suppress_mru_persist &&
                    !is_debug_readonly(a) && !a.safe_view_only &&
                    !is_smart_var_busy() &&
                    is_assembly_code_tab(a, ed)) {
                    int32_t ar = -1, ac = -1;
                    if (algui_code_editor_active_cell(ed, &ar, &ac) && ar >= 0 && ac == 0 &&
                        algui_code_editor_row_decl_kind(ed, ar) == ALGUI_CODE_DECL_NONE) {
                        s_pending_smart_var_ed = ed;
                        s_pending_smart_var_row = ar;
                    }
                }
            }
        }
        if (key == ALG_KEY_ESCAPE && !shift && !ctrl && !alt && a.sig_help.is_visible()) {
            a.sig_help.hide();
            return 1;
        }
        if (key == ALG_KEY_ESCAPE && !shift && !ctrl && !alt && (a.hover_tip.is_visible() || hint_table_overlay_visible(a))) {
            hint_table_overlay_hide(a); a.hover_tip.hide();
            return 1;
        }
        return 0;
    }, &app);

    algui_code_editor_on_hover(ce, [](alg_widget ed, const algui_code_hover_info* info, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (!info || !info->active) {
            hint_table_overlay_hide(a); a.hover_tip.hide();
            return;
        }
        (void)show_code_editor_hover_tip(a, ed, *info);
    }, &app);

    algui_code_editor_on_cell_activate(ce, [](alg_widget ed, int32_t row, int32_t col,
                                              int32_t trigger, void* u) -> int32_t {
        auto& a = *static_cast<IdeApp*>(u);
        // 提示页激活时单击函数/符号格即自动显示提示（无需 F1）
        if (trigger == 0 && ide_hint_pane_active(a) &&
            algui_code_editor_row_decl_kind(ed, row) != ALGUI_CODE_DECL_NONE) {
            (void)show_context_help_at_cell(a, ed, row, col, -1, /*activate_tab=*/false);
        }
        if (!ed || row < 0 || col != 1) return 0;
        const int32_t dk = algui_code_editor_row_decl_kind(ed, row);
        if (dk != ALGUI_CODE_DECL_CONSTANT && dk != ALGUI_CODE_DECL_RESOURCE) return 0;
        const char* raw = algui_code_editor_cell_text(ed, row, 1);
        const std::string_view sv = raw ? core::trim_ascii_sv(raw) : std::string_view{};
        if (dk == ALGUI_CODE_DECL_CONSTANT) {
            if (core::is_constant_length_placeholder(sv)) {
                if (trigger == 1 || trigger == 2) {
                    (void)open_long_text_constant_dialog(a, ed, row, true);
                }
                return 1;
            }
            // 对齐原版易语言：普通常量值格双击弹出多行文本/导入文本编辑器；单击仍允许快速单行内联编辑
            if (trigger == 1) {
                (void)open_enhanced_constant_editor_dialog(a, ed, row, true);
                return 1;
            }
            return 0;
        }
        // ALGUI_CODE_DECL_RESOURCE：内容格禁止纯文本内联编辑，双击或 Enter 打开统一资源属性框进行预览/替换/导出
        if (trigger == 1 || trigger == 2) {
            if (!is_debug_readonly(a) && !a.safe_view_only) {
                const uint32_t res_id = resolve_resource_id_at_row(a, ed, row);
                (void)open_image_res_prop_dialog(a, true, nullptr, res_id);
            }
        }
        return 1;
    }, &app);

    algui_code_editor_on_before_commit(ce, [](alg_widget ed, int32_t row, int32_t col,
                                              const char* txt, int32_t caret_byte,
                                              char* out_buf, int32_t out_cap, void* u) -> int32_t {
        auto& a = *static_cast<IdeApp*>(u);
        // 记录声明名称列提交前的旧名称，供 on_change 自动同步所有引用
        code_ws_detail::capture_pending_symbol_rename(ed, row, col);
        if (!txt || !txt[0] || !out_buf || out_cap <= 1) return 0;
        if (a.intellisense.applying) return 0;
        if (a.intellisense.is_visible() && a.intellisense.target_editor == ed && a.intellisense.keyboard_engaged) {
            return 0;
        }
        std::string cur_text(txt);
        bool changed = false;

        // 1) 光标前为标识符/拼音字符时先尝试精准词展开（如 xxk -> 信息框 (, 0, , ) 或嵌套调用中 xxk (a, b) -> 信息框 (a, b)）
        const std::string_view sv(cur_text);
        const size_t pos = (caret_byte >= 0 && static_cast<size_t>(caret_byte) <= sv.size())
            ? static_cast<size_t>(caret_byte) : sv.size();
        if (pos > 0) {
            const unsigned char prev_ch = static_cast<unsigned char>(sv[pos - 1]);
            const bool is_ident_like = prev_ch >= 0x80u ||
                (prev_ch >= 'a' && prev_ch <= 'z') || (prev_ch >= 'A' && prev_ch <= 'Z') ||
                (prev_ch >= '0' && prev_ch <= '9') || prev_ch == '_';
            if (is_ident_like) {
                std::string expanded;
                int32_t next_caret = -1;
                bool consume_space = false;
                bool open_sig_help = false;
                if (compute_exact_auto_expand_for_editor(a, ed, row, col, cur_text, caret_byte,
                                                         ExactExpandTrigger::BlurCommit,
                                                         expanded, next_caret, consume_space, open_sig_help)) {
                    cur_text = std::move(expanded);
                    changed = true;
                }
            }
        }

        // 2) 对语句行统一执行 SDK 调用参数槽与默认值规整（覆盖 `信息框()`、`信息框 ("你好", , )` 等带括号场景）
        if (col == 0 && algui_code_editor_row_decl_kind(ed, row) == ALGUI_CODE_DECL_NONE) {
            std::string normalized;
            if (normalize_statement_draft_for_editor(a, ed, row, col, cur_text, normalized, true)) {
                cur_text = std::move(normalized);
                changed = true;
            }
        }

        if (!changed || cur_text.size() + 1u > static_cast<size_t>(out_cap)) return 0;
        std::memcpy(out_buf, cur_text.data(), cur_text.size() + 1u);
        a.intellisense.hide();
        return 1;
    }, &app);

    algui_code_editor_on_edit_end(ce, [](alg_widget ed, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        code_ws_detail::clear_pending_symbol_rename_for_editor(ed);
        a.sig_help.hide();
        hint_table_overlay_hide(a); a.hover_tip.hide();
        a.last_caret_row = -1;
        a.last_caret_col = -1;
        if (!a.intellisense.is_visible()) return;
        alg_widget fw = a.window ? alg_window_focused_widget(a.window) : 0;
        if (!a.intellisense.owns_widget(fw)) a.intellisense.hide();
    }, &app);

    algui_code_editor_on_change(ce, [](alg_widget ed, int32_t row, int32_t col, const char* committed_text, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (code_ws_detail::is_symbol_rename_busy()) return;
        const code_ws_detail::PendingSymbolRename pending_rename =
            code_ws_detail::take_pending_symbol_rename();

        a.intellisense.hide();
        a.sig_help.hide();
        hint_table_overlay_hide(a); a.hover_tip.hide();

        // 若本次回车新增了语句行，顺移下方既有实时诊断的 1 基行号
        if (s_pending_enter_ed == ed && s_pending_enter_prev_rows >= 0) {
            const int32_t cur_rc = algui_code_editor_row_count(ed);
            const int32_t delta = cur_rc - s_pending_enter_prev_rows;
            s_pending_enter_ed = 0;
            s_pending_enter_prev_rows = -1;
            if (delta != 0 && !a.build_diagnostics.empty()) {
                const std::string tab_title = code_ws_detail::editor_tab_title(a, ed);
                for (auto& bd : a.build_diagnostics) {
                    if (bd.target_kind == core::BuildDiagTargetKind::None && bd.handler_id == 0 &&
                        bd.file == tab_title && code_ws_detail::is_live_stmt_diag_code(bd.code) && bd.line > row + 1) {
                        bd.line += delta;
                    }
                }
            }
        }

        update_condition_rows(a, ed, row);
        mark_code_editor_unsaved(a, ed);

        const std::string rename_msg =
            code_ws_detail::apply_pending_symbol_rename(a, ed, row, col, pending_rename, committed_text);

        // 声明表页（数据类型/全局变量/DLL命令/常量/资源）每次单元格提交立即写回内存 raw 并刷新程序树；
        // 保存/调试/编译前就能看到最新声明、计数与引用，不必等写盘。
        if (a.has_loaded_project && !is_debug_readonly(a) && !a.safe_view_only) {
            if (const DocTabInfo* rtab = find_doc_tab_for_editor(a, ed);
                rtab && rtab->kind == DocTabInfo::Kind::Code) {
                const std::string key = rtab->key;
                if (code_ws_detail::live_commit_decl_table_to_raw(a, key, ed, true)) {
                    populate_program_tree(a);
                    if (key == "code:resources") refresh_resource_duplicate_marks(a);
                    if (key == "code:globals") sync_global_word_list(a);
                }
            }
        }

        if (col == 0 && !s_restoring_default_param) {
            restore_emptied_sdk_default_params(a, ed, row);
        }

        const bool enter_triggered = (s_pending_smart_var_ed == ed);
        const int32_t enter_row = s_pending_smart_var_row;
        s_pending_smart_var_ed = 0;
        s_pending_smart_var_row = -1;

        const int32_t dk = (row >= 0 && row < algui_code_editor_row_count(ed))
            ? algui_code_editor_row_decl_kind(ed, row) : ALGUI_CODE_DECL_NONE;
        const int32_t target_r = (row >= 0 && dk == ALGUI_CODE_DECL_NONE) ? row : enter_row;

        size_t smart_handled = 0u;
        if (enter_triggered && !is_smart_var_busy() &&
            !a.suppress_mru_persist && a.general_settings.precompile_prompt_new_var &&
            col == 0) {
            const char* actual_txt = (target_r >= 0 && target_r < algui_code_editor_row_count(ed))
                ? algui_code_editor_cell_text(ed, target_r, 0) : nullptr;
            const char* stmt = (actual_txt && actual_txt[0]) ? actual_txt : committed_text;
            if (target_r >= 0 && stmt && stmt[0]) {
                smart_handled = handle_statement_undefined_vars(a, ed, target_r, stmt, /*interactive=*/true);
            }
        }

        char buf[96];
        std::snprintf(buf, sizeof(buf), "已修改代码单元  (行 %d, 列 %d) · 保存或编译时自动写回 .e", row + 1, col + 1);
        std::string row_diag = code_ws_detail::validate_editor_attr_row(a, ed, row, col);
        if (!is_smart_var_busy()) {
            if (smart_handled > 0u) {
                // 静默智能变量模式已同步插入声明行并校验移位后的语句行，刷新既有错误行即可，避免用旧 target_r 误判
                code_ws_detail::revalidate_errored_statement_rows(a, ed);
            } else if (col == 0 && dk == ALGUI_CODE_DECL_NONE && target_r >= 0) {
                row_diag = validate_editor_statement_row(a, ed, target_r, true);
            } else if (dk == ALGUI_CODE_DECL_LOCAL || dk == ALGUI_CODE_DECL_PARAM ||
                       dk == ALGUI_CODE_DECL_ASSEMBLY_VAR || dk == ALGUI_CODE_DECL_SUB) {
                code_ws_detail::revalidate_errored_statement_rows(a, ed);
                if (dk == ALGUI_CODE_DECL_SUB && a.has_loaded_project) {
                    populate_program_tree(a);
                }
            }
        }
        if (!is_smart_var_busy() && is_assembly_code_tab(a, ed)) {
            if (const DocTabInfo* dt = find_doc_tab_for_editor(a, ed)) {
                (void)refresh_code_tab_compile_diagnostics(a, *dt);
            }
        }
        sync_status_and_title(a, !row_diag.empty() ? row_diag.c_str()
                                 : (!rename_msg.empty() ? rename_msg.c_str() : buf));
    }, &app);

    algui_code_editor_on_gutter_click(ce, [](alg_widget ed, int32_t row, int32_t zone, void* u) -> int32_t {
        auto& a = *static_cast<IdeApp*>(u);
        a.intellisense.hide();
        a.sig_help.hide();
        hint_table_overlay_hide(a); a.hover_tip.hide();
        if (zone == ALGUI_CODE_GUTTER_MARKS) {
            const uint32_t cur = algui_code_editor_row_flags(ed, row);
            const bool already_set = (cur & ALGUI_CODE_ROW_BREAKPOINT) != 0;
            if (!already_set) {
                const bool is_stmt = algui_code_editor_row_decl_kind(ed, row) == ALGUI_CODE_DECL_NONE;
                const char* cell0 = algui_code_editor_cell_text(ed, row, 0);
                std::string_view sv = cell0 ? std::string_view(cell0) : std::string_view{};
                while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t')) sv.remove_prefix(1);
                if (!is_stmt || sv.empty() || sv.front() == '\'') {
                    sync_status_and_title(a, "只能在可执行语句行设置断点");
                    return 1;
                }
            }
            const uint32_t next = cur ^ ALGUI_CODE_ROW_BREAKPOINT;
            algui_code_editor_set_row_flags(ed, row, next);
            const bool set = (next & ALGUI_CODE_ROW_BREAKPOINT) != 0;
            sync_live_breakpoint_for_row(a, ed, row, set);
            log_out(a, ALG_CONSOLE_INFO,
                    std::string(set ? "已设置断点: 第 " : "已移除断点: 第 ") +
                    std::to_string(row + 1) + " 行");
            return 1;
        }
        if (zone == ALGUI_CODE_GUTTER_LINE_NUM) {
            const int32_t nsel = algui_code_editor_selected_row_count(ed);
            char buf[96];
            std::snprintf(buf, sizeof(buf), "已选中 %d 行  (第 %d 行)", nsel > 0 ? nsel : 1, row + 1);
            sync_status_and_title(a, buf);
            return 1;
        }
        return 0;
    }, &app);

    algui_code_editor_set_param_provider(ce, [](alg_widget ed, int32_t row,
                                                 const char* stmt_utf8, const char* callee_utf8,
                                                 int32_t open_paren_byte,
                                                 algui_code_param_meta* out_params, int32_t capacity,
                                                 int32_t* out_variadic, void* u) -> int32_t {
        if (out_variadic) *out_variadic = 0;
        auto* a = static_cast<IdeApp*>(u);
        if (!a || !ed) return -1;

        LiveCompletionScope scope;
        prepare_live_completion_scope(*a, ed, row, 0, scope,
                                      false, false, false, /*force_statement_role=*/true);

        core::SignatureHelpResult sig;
        if (callee_utf8 && callee_utf8[0]) {
            sig = core::resolve_call_signature(scope.req, callee_utf8);
        }
        if (!sig.active && stmt_utf8 && stmt_utf8[0] && open_paren_byte >= 0) {
            const std::string_view sv(stmt_utf8);
            const size_t ob = static_cast<size_t>(open_paren_byte);
            if (ob < sv.size()) {
                const size_t step = sv.substr(ob).starts_with("（") ? 3u : 1u;
                scope.req.line_utf8 = sv;
                scope.req.caret_byte = std::min(sv.size(), ob + step);
                sig = core::resolve_signature_help(scope.req);
            }
        }
        if (!sig.active) return -1;

        if (out_variadic) *out_variadic = sig.variadic ? 1 : 0;
        const int32_t total = static_cast<int32_t>(sig.params.size());
        auto copy_utf8 = [](char* dst, size_t cap, const std::string& src) {
            if (!dst || cap == 0) return;
            if (src.size() < cap) {
                if (!src.empty()) std::memcpy(dst, src.data(), src.size());
                dst[src.size()] = '\0';
                return;
            }
            // 超出固定 192B ABI 缓冲时按 UTF-8 字符边界追加 "…"，完整说明悬停/按 F1 查看
            const char* ell = "…";
            constexpr size_t ell_len = 3u;
            size_t n = (cap > ell_len + 1u) ? (cap - ell_len - 1u) : (cap - 1u);
            while (n > 0 && n < src.size() && (static_cast<unsigned char>(src[n]) & 0xC0u) == 0x80u) {
                --n;
            }
            if (n > 0) std::memcpy(dst, src.data(), n);
            if (cap > ell_len + 1u) {
                std::memcpy(dst + n, ell, ell_len);
                dst[n + ell_len] = '\0';
            } else {
                dst[n] = '\0';
            }
        };
        auto sanitize_remark = [](std::string_view raw) -> std::string {
            std::string s;
            s.reserve(raw.size());
            bool prev_sp = true;
            for (char ch : raw) {
                if (ch == '\r' || ch == '\n' || ch == '\t' || ch == ' ') {
                    if (!prev_sp) { s.push_back(' '); prev_sp = true; }
                } else {
                    s.push_back(ch);
                    prev_sp = false;
                }
            }
            while (!s.empty() && s.back() == ' ') s.pop_back();
            return s;
        };
        if (out_params && capacity > 0) {
            const int32_t count = std::min(total, capacity);
            for (int32_t i = 0; i < count; ++i) {
                const auto& sp = sig.params[static_cast<size_t>(i)];
                auto& dst = out_params[i];
                dst = {};
                dst.struct_size = sizeof(algui_code_param_meta);
                copy_utf8(dst.name_utf8, sizeof(dst.name_utf8), sp.name);
                copy_utf8(dst.type_utf8, sizeof(dst.type_utf8), sp.type_name);
                copy_utf8(dst.flags_utf8, sizeof(dst.flags_utf8), sp.flags);
                copy_utf8(dst.remark_utf8, sizeof(dst.remark_utf8), sanitize_remark(sp.remark));
                dst.optional = sp.optional ? 1 : 0;
                int32_t an = 0;
                for (const auto& pr : sp.attrs) {
                    if (an >= ALGUI_CODE_PARAM_ATTR_MAX) break;
                    if (pr.first.empty() && pr.second.empty()) continue;
                    copy_utf8(dst.attrs[an].name_utf8, sizeof(dst.attrs[an].name_utf8), pr.first);
                    copy_utf8(dst.attrs[an].value_utf8, sizeof(dst.attrs[an].value_utf8), sanitize_remark(pr.second));
                    ++an;
                }
                dst.attr_count = an;
            }
        }
        return total;
    }, &app);

    algui_code_editor_on_context_menu(ce, [](alg_widget ed, const algui_code_context_info* info, void* u) -> int32_t {
        if (!info) return 0;
        return show_code_editor_context_menu(*static_cast<IdeApp*>(u), ed, *info);
    }, &app);

    algui_code_editor_on_ctrl_probe(ce, [](alg_widget ed, int32_t row, int32_t col,
                                           int32_t byte_offset, void* u) -> int32_t {
        return probe_definition_at_row(*static_cast<IdeApp*>(u), ed, row, col, byte_offset) ? 1 : 0;
    }, &app);

    algui_code_editor_on_ctrl_click(ce, [](alg_widget ed, int32_t row, int32_t col,
                                           int32_t byte_offset, void* u) -> int32_t {
        return jump_to_definition_at_row(*static_cast<IdeApp*>(u), ed, row, col, byte_offset, true) ? 1 : 0;
    }, &app);
}

} // namespace easycore_ide
