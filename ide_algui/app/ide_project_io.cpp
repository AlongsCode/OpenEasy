#include "../../branding/product.h"
#include "ide_ai_panel.hpp"
#include "ide_app.hpp"
#include "ide_launcher.hpp"
#include "ide_core/ide_libmeta_adapter.hpp"
#include "ide_core/ide_module_catalog.hpp"
#include "ide_core/ide_productivity.hpp"
#include "ide_core/ide_table_commit.hpp"
#include "ide_core/ide_text_utils.hpp"
#include "ide_core/ide_universal_symbols.hpp"
#include <easy_lang/ui_dsl.hpp>
#include <edk/lib_package.hpp>
#include <eobjparse/library_identity.hpp>
#include <charconv>
#include <set>
#include <regex>
#include <yyjson.h>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shobjidl.h>
#endif

namespace easycore_ide {

void reload_open_resources_tab(IdeApp& app);

void persist_ide_workspace_state(IdeApp& app) {
    if (!app.has_loaded_project || app.empty_workspace || app.restoring_workspace_tabs ||
        app.safe_view_only || app.project_doc.path_utf8.empty() ||
        app.project_doc.project_format != core::ProjectFormat::EzDir) {
        return;
    }
    namespace fs = std::filesystem;
    fs::path manifest = core::utf8_to_fs_path(app.project_doc.path_utf8);
    std::error_code ec;
    if (fs::is_directory(manifest, ec) && !ec) {
        manifest = core::resolve_ez_manifest_path(manifest);
    }
    if (manifest.empty()) return;
    const fs::path ws_path = easy_lang::workspace_file_for_eproj(manifest);
    easy_lang::EzWorkspaceState ws;
    std::string werr;
    if (fs::is_regular_file(ws_path, ec) && !ec) {
        (void)easy_lang::load_ez_workspace_state_file(ws_path, ws, &werr);
    }
    ws.open_tabs.clear();
    ws.active_tab.clear();
    const int32_t sel = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : -1;
    for (size_t i = 0; i < app.doc_list.size(); ++i) {
        const auto& d = app.doc_list[i];
        if (d.key.empty() || d.kind == DocTabInfo::Kind::Diff) continue;
        if (is_doc_tab_hidden(app, static_cast<int32_t>(i))) continue;
        easy_lang::EzOpenTab ot;
        ot.file = d.key;
        ot.kind = (d.kind == DocTabInfo::Kind::Form) ? "ui" : "code";
        ot.pinned = false;
        ws.open_tabs.push_back(std::move(ot));
        if (static_cast<int32_t>(i) == sel) ws.active_tab = d.key;
    }
    if (ws.active_tab.empty() && !ws.open_tabs.empty()) ws.active_tab = ws.open_tabs.back().file;
    (void)easy_lang::save_ez_workspace_state_file(ws_path, ws, &werr);
}

void restore_ide_workspace_tabs(IdeApp& app, const easy_lang::EzWorkspaceState& ws) {
    if (!app.has_loaded_project || app.empty_workspace || app.safe_view_only) return;
    app.restoring_workspace_tabs = true;
    std::unordered_set<std::string> saved_keys;
    for (const auto& ot : ws.open_tabs) {
        const std::string& key = ot.file;
        if (key.empty()) continue;
        if (key.starts_with("form:")) {
            const int fi = std::atoi(key.c_str() + 5);
            if (is_project_windowless(app) || fi < 0 ||
                static_cast<size_t>(fi) >= app.project_doc.raw.resource.forms.size()) continue;
        } else if (key == "code:main") {
            if (app.project_doc.raw.program.assemblies.empty()) continue;
        } else if (!key.starts_with("code:")) {
            continue;
        }
        open_doc_by_key(app, key);
        saved_keys.insert(key);
    }
    // 主设计页/主代码页若是软隐藏关闭的，按记录保持隐藏（不强行显示）
    if (!saved_keys.empty()) {
        for (size_t i = 0; i < app.doc_list.size() && i < 2; ++i) {
            const std::string& k = app.doc_list[i].key;
            if (!k.empty() && saved_keys.count(k) == 0u) {
                set_doc_tab_hidden(app, static_cast<int32_t>(i), true);
            }
        }
    }
    if (!ws.active_tab.empty()) {
        for (size_t i = 0; i < app.doc_list.size(); ++i) {
            if (app.doc_list[i].key == ws.active_tab) {
                const auto& d = app.doc_list[i];
                const bool valid = !(d.kind == DocTabInfo::Kind::Form && is_project_windowless(app)) &&
                                   !(ws.active_tab == "code:main" && app.project_doc.raw.program.assemblies.empty());
                if (valid) reveal_and_select_doc_tab(app, static_cast<int32_t>(i));
                break;
            }
        }
    }
    app.restoring_workspace_tabs = false;
    persist_ide_workspace_state(app);
}
void reload_open_constants_tab(IdeApp& app);

static bool sync_selected_form(IdeApp& app, size_t form_idx, bool active) {
    std::vector<core::FormUnitSnapshot> snaps;
    if (!app.fne_host.export_form_snapshot(snaps) || snaps.empty()) {
        log_out(app, ALG_CONSOLE_ERROR, "无法导出设计窗体：" +
                app.project_doc.raw.resource.forms[form_idx].name);
        return false;
    }
    if (active) {
        snaps[0].width = app.form_w;
        snaps[0].height = app.form_h;
    }
    for (auto& s : snaps) {
        s.locked = (s.id != 0u && app.locked_unit_ids.count(s.id) != 0u);
    }

    std::string err;
    if (!core::sync_form_units_to_project(app.project_doc, form_idx, snaps, err)) {
        log_out(app, ALG_CONSOLE_WARN, "同步设计窗体失败: " + err);
        return false;
    }
    return true;
}


bool sync_active_form_to_doc(IdeApp& app) {
    if (!app.project_doc.loaded) return false;
    const auto& forms = app.project_doc.raw.resource.forms;
    if (app.safe_view_only || app.debug_readonly || forms.empty()) return true;
    if (using_universal(app)) return universal::apply_source(app);
    if (using_mobile_native(app)) return mobile_designer::flush_to_doc(app);
    const auto& host = app.fne_host;
    const uint32_t fid = host.active_form_id();
    // 未打开设计器时沿用文档中的窗体。已打开的窗体不能因宿主异常而静默丢弃。
    if (host.live_units().empty() && !host.has_form(fid)) return true;
    const auto fi = static_cast<size_t>(app.active_form_index);
    if (!host.core_loaded() || fi >= forms.size() ||
        (host.is_bridged() && fid != (forms[fi].id ? forms[fi].id : 0x52010001u + fi))) {
        log_out(app, ALG_CONSOLE_ERROR, "当前设计窗体与工程不一致，无法同步。");
        return false;
    }
    return sync_selected_form(app, fi, true);
}


bool sync_all_forms_to_doc(IdeApp& app) {
    if (!sync_active_form_to_doc(app)) return false;
    if (app.safe_view_only || app.debug_readonly || app.project_doc.raw.resource.forms.empty()) return true;

    if (!using_universal(app) && !using_mobile_native(app) && app.fne_host.is_bridged()) {
        const uint32_t orig_fid = app.fne_host.active_form_id();
        bool all_ok = true;
        for (size_t fi = 0; fi < app.project_doc.raw.resource.forms.size(); ++fi) {
            const auto& f = app.project_doc.raw.resource.forms[fi];
            const uint32_t fid = f.id ? f.id : (0x52010001u + static_cast<uint32_t>(fi));
            if (fid == orig_fid) continue;
            if (!app.fne_host.has_form(fid)) continue;
            if (!app.fne_host.core_loaded() || !app.fne_host.set_active_form(fid)) {
                log_out(app, ALG_CONSOLE_ERROR, "无法切换到后台窗体：" + f.name);
                all_ok = false;
                break;
            }
            if (!sync_selected_form(app, fi, false)) {
                all_ok = false;
                break;
            }
        }
        if (app.fne_host.active_form_id() != orig_fid && !app.fne_host.set_active_form(orig_fid)) {
            log_out(app, ALG_CONSOLE_ERROR, "同步后无法恢复当前设计窗体。");
            return false;
        }
        if (!all_ok) return false;
    }

    // 同步未在设计器打开过的窗体的锁定标志
    for (auto& f : app.project_doc.raw.resource.forms) {
        for (auto& u : f.units) {
            if (u.id == 0u) continue;
            if (app.locked_unit_ids.count(u.id) != 0u) u.flags |= 0x10u;
            else u.flags &= ~0x10u;
        }
    }
    return true;
}


std::string export_code_editor_utf8(alg_widget ce) {
    return export_code_editor_source_utf8(ce);
}


void clear_code_editor_error_marks(alg_widget ce) {
    if (!ce) return;
    const int32_t rc = algui_code_editor_row_count(ce);
    const uint32_t diag_mask = ALGUI_CODE_ROW_ERROR | ALGUI_CODE_ROW_WARNING;
    for (int32_t r = 0; r < rc; ++r) {
        const uint32_t fl = algui_code_editor_row_flags(ce, r);
        if (fl & diag_mask) {
            algui_code_editor_set_row_flags(ce, r, fl & ~diag_mask);
        }
    }
}


// 导出的源码含声明分隔空行、.否则和块尾等不可见行。按顺序配对可见语句与声明/.属性行，
// 让同一子程序内重复的错误语句及扩展属性行都能各自定位到正确的编辑器行。
std::vector<int32_t> statement_editor_lines(alg_widget editor, std::string_view source) {
    const auto trim = [](std::string_view s) {
        const auto pos = s.find_first_not_of(" \t\r");
        if (pos == s.npos) return std::string_view{};
        return s.substr(pos, s.find_last_not_of(" \t\r") - pos + 1);
    };
    auto match_decl_directive = [](std::string_view t) -> int32_t {
        if (t.starts_with(".程序集变量")) return ALGUI_CODE_DECL_ASSEMBLY_VAR;
        if (t.starts_with(".程序集"))     return ALGUI_CODE_DECL_ASSEMBLY;
        if (t.starts_with(".类"))         return ALGUI_CODE_DECL_CLASS;
        if (t.starts_with(".子程序"))     return ALGUI_CODE_DECL_SUB;
        if (t.starts_with(".参数"))       return ALGUI_CODE_DECL_PARAM;
        if (t.starts_with(".局部变量"))   return ALGUI_CODE_DECL_LOCAL;
        if (t.starts_with(".全局变量"))   return ALGUI_CODE_DECL_GLOBAL;
        if (t.starts_with(".数据类型"))   return ALGUI_CODE_DECL_DATA_TYPE;
        if (t.starts_with(".成员"))       return ALGUI_CODE_DECL_MEMBER;
        if (t.starts_with(".DLL命令"))    return ALGUI_CODE_DECL_DLL_CMD;
        if (t.starts_with(".DLL库"))      return ALGUI_CODE_DECL_DLL_LIB;
        if (t.starts_with(".DLL入口"))    return ALGUI_CODE_DECL_DLL_API;
        if (t.starts_with(".DLL参数"))    return ALGUI_CODE_DECL_DLL_PARAM;
        if (t.starts_with(".常量"))       return ALGUI_CODE_DECL_CONSTANT;
        if (t.starts_with(".图片资源") || t.starts_with(".声音资源")) return ALGUI_CODE_DECL_RESOURCE;
        if (t.starts_with(".属性"))       return ALGUI_CODE_DECL_ATTRIBUTE;
        return ALGUI_CODE_DECL_NONE;
    };
    std::vector<int32_t> lines{0};
    const int32_t count = algui_code_editor_row_count(editor);
    int32_t row = 0;
    int32_t decl_row = 0;
    int32_t last_host_row = -1;
    bool host_inline_used = false;
    while (!source.empty()) {
        const auto end = source.find('\n');
        auto text = trim(source.substr(0, end));
        source.remove_prefix(end == source.npos ? source.size() : end + 1);
        lines.push_back(0);
        if (text.empty()) continue;
        const int32_t dk = match_decl_directive(text);
        if (dk == ALGUI_CODE_DECL_ATTRIBUTE) {
            if (!host_inline_used && last_host_row >= 0) {
                host_inline_used = true;
                lines.back() = last_host_row + 1;
            } else {
                int32_t scan = decl_row;
                while (scan < count && algui_code_editor_row_decl_kind(editor, scan) != ALGUI_CODE_DECL_ATTRIBUTE) ++scan;
                if (scan < count) {
                    lines.back() = scan + 1;
                    decl_row = scan + 1;
                }
            }
            continue;
        }
        if (dk != ALGUI_CODE_DECL_NONE) {
            int32_t scan = decl_row;
            while (scan < count) {
                const int32_t k = algui_code_editor_row_decl_kind(editor, scan);
                if (k == dk || (dk == ALGUI_CODE_DECL_ASSEMBLY && k == ALGUI_CODE_DECL_CLASS)) break;
                ++scan;
            }
            if (scan < count) {
                lines.back() = scan + 1;
                last_host_row = scan;
                host_inline_used = false;
                decl_row = scan + 1;
            }
            continue;
        }
        if (row >= count) continue;
        if (text.front() == '.') text.remove_prefix(1);
        while (row < count && (algui_code_editor_row_decl_kind(editor, row) != ALGUI_CODE_DECL_NONE ||
                               !is_code_row_nonblank(editor, row))) ++row;
        if (row == count) continue;
        const auto cell = trim(algui_code_editor_cell_text(editor, row, 0));
        if (text == cell || (text.starts_with("判断开始") && cell.starts_with("判断") &&
            text.substr(std::string_view("判断开始").size()) == cell.substr(std::string_view("判断").size())) ||
            (text.starts_with("条件判断开始") && cell.starts_with("条件判断") &&
            text.substr(std::string_view("条件判断开始").size()) == cell.substr(std::string_view("条件判断").size()))) {
            lines.back() = ++row;
            if (decl_row < row) decl_row = row;
        }
    }
    return lines;
}


bool sync_code_tab_to_doc(IdeApp& app, size_t tab_idx, CodeSync mode, bool retry_pending) {
    if (!app.project_doc.loaded || app.safe_view_only || app.debug_readonly) return true;
    if (tab_idx >= app.doc_list.size()) return true;
    auto& tab = app.doc_list[tab_idx];
    if (tab.kind != DocTabInfo::Kind::Code || !tab.editor) return true;
    if (mode != CodeSync::Save && !retry_pending && !tab.dirty) return true;
    if (mode == CodeSync::Save && !tab.dirty && !retry_pending && tab.asm_index >= 0 &&
        win32_design_inactive(app) &&
        static_cast<size_t>(tab.asm_index) < app.project_doc.raw.program.assemblies.size() &&
        app.project_doc.raw.program.assemblies[static_cast<size_t>(tab.asm_index)].IsWindow()) {
        // 已隐藏的窗口程序集若未改动，保留其 Windows 目标下解析的原始语句和引用。
        return true;
    }

    const std::string src = export_code_editor_utf8(tab.editor);
    core::CodeCommitResult res;
    bool handled = false;
    bool committed = true;
    if (tab.key == "code:globals") {
        handled = true;
        committed = core::commit_globals_source(app.project_doc.raw, src, app.sdk_meta, res);
    } else if (tab.key == "code:datatypes") {
        handled = true;
        committed = core::commit_datatypes_source(app.project_doc.raw, src, app.sdk_meta, res);
    } else if (tab.key == "code:dll") {
        handled = true;
        committed = core::commit_dll_commands_source(app.project_doc.raw, src, app.sdk_meta, res);
    } else if (tab.key == "code:constants") {
        handled = true;
        committed = core::commit_constants_source(app.project_doc.raw, edk::ids::ResourceKind::Constant, src, res, &app.sdk_meta);
    } else if (tab.key == "code:resources") {
        handled = true;
        committed = core::commit_resources_source(app.project_doc.raw, src, res);
    } else if (tab.asm_index >= 0 &&
               static_cast<size_t>(tab.asm_index) < app.project_doc.raw.program.assemblies.size()) {
        handled = true;
        const auto policy = mode == CodeSync::Save || mode == CodeSync::Close
            ? core::StatementPolicy::PreservePending : core::StatementPolicy::RequireCompiled;
        committed = core::commit_assembly_source(app.project_doc.raw, static_cast<size_t>(tab.asm_index),
                                                 src, app.sdk_meta, res, policy);
    }
    if (!handled) return true;

    clear_code_editor_error_marks(tab.editor);
    const bool ok = committed && res.ok;
    if (!res.diagnostics.empty()) {
        const std::string proj_name = app.project_doc.raw.userInfo.programName.empty()
            ? "当前工程" : app.project_doc.raw.userInfo.programName;
        const auto visible_lines = statement_editor_lines(tab.editor, src);
        for (const auto& d : res.diagnostics) {
            core::BuildDiagnostic bd;
            bd.kind = d.kind;
            bd.code = d.code.empty() ? (d.kind == 1 ? "W2001" : "E2001") : d.code;
            bd.message = d.sub_name.empty() ? d.message : ("[" + d.sub_name + "] " + d.message);
            bd.project = proj_name;
            bd.file = tab.title;
            const size_t line = static_cast<size_t>(d.line);
            bd.line = line < visible_lines.size() && visible_lines[line] ? visible_lines[line] : d.line;
            log_out(app, d.kind == 1 ? ALG_CONSOLE_WARN : ALG_CONSOLE_ERROR,
                    std::string(d.kind == 1 ? "代码检查警告 (" : "代码编译错误 (") +
                    tab.title + ":" + std::to_string(bd.line) + "): " + d.message);
            app.build_diagnostics.push_back(std::move(bd));
        }
        rebuild_error_list(app);
        apply_build_diagnostics_to_editor(app, tab);
    }
    if (!ok) {
        if (app.dock && app.slot_errors) {
            algui::DockPane(app.dock).set_pane_visible(app.slot_errors, true).select(app.slot_errors);
        }
        sync_status_and_title(app, ("代码页语法错误: " + tab.title).c_str());
        return false;
    }

    tab.dirty = false;
    if (tab.key == "code:resources") {
        populate_program_tree(app);
        refresh_resource_duplicate_marks(app);
    }
    if (tab.asm_index >= 0 &&
        static_cast<size_t>(tab.asm_index) < app.project_doc.raw.program.assemblies.size()) {
        const auto& a = app.project_doc.raw.program.assemblies[static_cast<size_t>(tab.asm_index)];
        core::clear_deferred_ez_assembly(app.project_doc.path_utf8, a.id);
        if (!a.name.empty() && a.name != tab.title) {
            tab.title = a.name;
            sync_doc_tab_dirty_ui(app, tab_idx);
        }
    }
    return true;
}


bool sync_all_code_editors_to_doc(IdeApp& app, CodeSync mode, bool defer_closed_ez) {
    if (!app.project_doc.loaded || app.safe_view_only || app.debug_readonly) return true;

    if (using_universal(app) && !universal::apply_source(app)) return false;
    // 保存或重开后页签已干净，构建仍需给待预编译行提供正常的行号和诊断。
    std::unordered_set<uint32_t> retry;
    const auto& program = app.project_doc.raw.program;
    if (mode == CodeSync::Build) {
        for (const auto& h : program.handlers) {
            if (defer_closed_ez && core::is_deferred_ez_assembly(app.project_doc.path_utf8, h.assembly))
                continue;
            if (core::count_pending_statements(h)) retry.insert(h.assembly);
        }
    }
    const bool need_materialize_deferred =
        !defer_closed_ez &&
        (mode == CodeSync::Build || mode == CodeSync::Save) &&
        core::has_deferred_ez_assemblies(app.project_doc.path_utf8);
    bool any_dirty = mode == CodeSync::Save || !retry.empty() || need_materialize_deferred;
    for (const auto& d : app.doc_list) {
        if (d.kind == DocTabInfo::Kind::Code && d.dirty) { any_dirty = true; break; }
    }
    if (!any_dirty) return true;

    // 只移除代码页自己的实时/提交诊断（其它生成诊断与其它页诊断保留），
    // 并记住带实时语句诊断的行，同步后重新校验，避免保存后错误提示消失。
    auto is_live_diag_code = [](const std::string& c) {
        return c == "E1001" || c == "E1002" || c == "E1003" || c == "E1004" ||
               c == "W1005" || c == "W2001";
    };
    std::unordered_set<std::string> code_titles;
    for (const auto& d : app.doc_list) {
        if (d.kind == DocTabInfo::Kind::Code) code_titles.insert(d.title);
    }
    std::vector<std::pair<std::string, int32_t>> live_rows;
    for (const auto& bd : app.build_diagnostics) {
        if (bd.target_kind == core::BuildDiagTargetKind::None && bd.handler_id == 0 &&
            code_titles.count(bd.file) && is_live_diag_code(bd.code) && bd.line > 0) {
            live_rows.emplace_back(bd.file, bd.line);
        }
    }
    std::erase_if(app.build_diagnostics, [&](const core::BuildDiagnostic& bd) {
        return bd.target_kind == core::BuildDiagTargetKind::None && bd.handler_id == 0 &&
               code_titles.count(bd.file);
    });
    bool all_ok = true;
    // 先提交声明类页签（常量/数据类型/全局变量/DLL命令），再提交程序集语句页签，保证同批次跨页引用立即生效
    for (size_t i = 0; i < app.doc_list.size(); ++i) {
        const auto& d = app.doc_list[i];
        if (d.kind == DocTabInfo::Kind::Code && d.asm_index < 0) {
            if (!sync_code_tab_to_doc(app, i, mode)) all_ok = false;
        }
    }
    for (size_t i = 0; i < app.doc_list.size(); ++i) {
        const auto& d = app.doc_list[i];
        if (d.kind == DocTabInfo::Kind::Code && d.asm_index >= 0) {
            const auto index = static_cast<size_t>(d.asm_index);
            const uint32_t asm_id = index < program.assemblies.size() ? program.assemblies[index].id : 0u;
            const bool pending = asm_id != 0u &&
                                 (retry.count(asm_id) > 0u ||
                                  (!defer_closed_ez &&
                                   (mode == CodeSync::Build || mode == CodeSync::Save) &&
                                   core::is_deferred_ez_assembly(app.project_doc.path_utf8, asm_id)));
            if (!sync_code_tab_to_doc(app, i, mode, pending)) all_ok = false;
        }
    }
    // 实体化尚未打开页签的惰性 e26 程序集，确保保存(.e/.eproj依赖分析)与构建拥有完整编译语句流
    if (need_materialize_deferred && core::has_deferred_ez_assemblies(app.project_doc.path_utf8)) {
        const auto policy = (mode == CodeSync::Save)
            ? core::StatementPolicy::PreservePending
            : core::StatementPolicy::RequireCompiled;
        const std::string proj_name = app.project_doc.raw.userInfo.programName.empty()
            ? "当前工程" : app.project_doc.raw.userInfo.programName;
        bool had_closed_diags = false;
        for (size_t ai = 0; ai < app.project_doc.raw.program.assemblies.size(); ++ai) {
            const uint32_t asm_id = app.project_doc.raw.program.assemblies[ai].id;
            if (!core::is_deferred_ez_assembly(app.project_doc.path_utf8, asm_id)) continue;
            const std::string asm_title = app.project_doc.raw.program.assemblies[ai].name.empty()
                ? ("程序集" + std::to_string(ai + 1))
                : app.project_doc.raw.program.assemblies[ai].name;
            const std::string asm_src = ec::core::format_assembly_source(app.project_doc.raw, ai, &app.sdk_meta);
            core::CodeCommitResult res;
            const bool committed = core::commit_assembly_source(
                app.project_doc.raw, ai, asm_src, app.sdk_meta, res, policy);
            if (!res.diagnostics.empty()) {
                had_closed_diags = true;
                for (const auto& d : res.diagnostics) {
                    core::BuildDiagnostic bd;
                    bd.kind = d.kind;
                    bd.code = d.code.empty() ? (d.kind == 1 ? "W2001" : "E2001") : d.code;
                    bd.message = d.sub_name.empty() ? d.message : ("[" + d.sub_name + "] " + d.message);
                    bd.project = proj_name;
                    bd.file = asm_title;
                    bd.line = d.line;
                    log_out(app, d.kind == 1 ? ALG_CONSOLE_WARN : ALG_CONSOLE_ERROR,
                            std::string(d.kind == 1 ? "代码检查警告 (" : "代码编译错误 (") +
                            asm_title + ":" + std::to_string(bd.line) + "): " + d.message);
                    app.build_diagnostics.push_back(std::move(bd));
                }
            }
            if (committed && res.ok) {
                core::clear_deferred_ez_assembly(app.project_doc.path_utf8, asm_id);
            } else {
                all_ok = false;
            }
        }
        if (had_closed_diags) {
            rebuild_error_list(app);
            if (!all_ok && app.dock && app.slot_errors) {
                algui::DockPane(app.dock).set_pane_visible(app.slot_errors, true).select(app.slot_errors);
            }
        }
    }
    if (mode == CodeSync::Save || mode == CodeSync::Build) {
        revalidate_all_code_tabs(app);
    } else {
        bool restored_live = false;
        for (const auto& [title, line] : live_rows) {
            for (const auto& d : app.doc_list) {
                if (d.kind != DocTabInfo::Kind::Code || !d.editor || d.title != title) continue;
                const int32_t row = line - 1;
                if (row >= 0 && row < algui_code_editor_row_count(d.editor)) {
                    (void)validate_editor_statement_row(app, d.editor, row, /*allow_rebuild_list=*/false);
                    restored_live = true;
                }
                break;
            }
        }
        if (restored_live) rebuild_error_list(app);
    }
    if (all_ok) {
        rebuild_error_list(app);
        populate_program_tree(app);
        refresh_locate_toolbar(app);
    }
    return all_ok;
}


void insert_subprogram_cmd(IdeApp& app) {
    if (app.debug_readonly) return;
    if (!ensure_project_doc_ready(app) || app.safe_view_only) return;
    if (app.project_doc.raw.program.assemblies.empty()) {
        sync_status_and_title(app, "当前工程尚未创建程序集，请先双击窗口/组件或通过「插入」添加程序集");
        return;
    }

    const int32_t sel = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : -1;
    int32_t target_tab_i = -1;
    if (sel >= 0 && static_cast<size_t>(sel) < app.doc_list.size() &&
        app.doc_list[static_cast<size_t>(sel)].asm_index >= 0) {
        target_tab_i = sel;
    } else if (app.last_code_tab_index >= 0 &&
               static_cast<size_t>(app.last_code_tab_index) < app.doc_list.size() &&
               app.doc_list[static_cast<size_t>(app.last_code_tab_index)].asm_index >= 0) {
        target_tab_i = app.last_code_tab_index;
    } else {
        for (size_t i = 0; i < app.doc_list.size(); ++i) {
            if (app.doc_list[i].asm_index >= 0) {
                target_tab_i = static_cast<int32_t>(i);
                break;
            }
        }
    }

    size_t target_asm = 0;
    if (target_tab_i >= 0 && static_cast<size_t>(target_tab_i) < app.doc_list.size()) {
        target_asm = static_cast<size_t>(app.doc_list[static_cast<size_t>(target_tab_i)].asm_index);
    }
    if (target_asm >= app.project_doc.raw.program.assemblies.size()) return;

    // 按原版 CMainFrame::InsertSubroutine 语义，当前页有未写完错误语句也不阻塞新建子程序，直接插在当前子程序后。
    if (target_tab_i >= 0 && static_cast<size_t>(target_tab_i) < app.doc_list.size() &&
        app.doc_list[static_cast<size_t>(target_tab_i)].editor) {
        const size_t target_tab = static_cast<size_t>(target_tab_i);
        alg_widget ed = app.doc_list[target_tab].editor;
        std::string src = export_code_editor_utf8(ed);

        std::unordered_set<std::string> used_names;
        for (const auto& h : app.project_doc.raw.program.handlers) {
            if (!h.name.empty()) used_names.insert(h.name);
        }
        const int32_t rc_before = algui_code_editor_row_count(ed);
        for (int32_t r = 0; r < rc_before; ++r) {
            if (algui_code_editor_row_decl_kind(ed, r) == ALGUI_CODE_DECL_SUB) {
                const char* t = algui_code_editor_cell_text(ed, r, 0);
                if (t && t[0]) used_names.insert(t);
            }
        }
        std::string nm;
        for (int n = 1; n < 10000; ++n) {
            std::string cand = "子程序" + std::to_string(n);
            if (used_names.find(cand) == used_names.end() && src.find(cand) == std::string::npos) {
                nm = std::move(cand);
                break;
            }
        }
        if (nm.empty()) nm = "子程序_新";

        // 定位当前光标所在子程序序号，紧接其后插入（与原版 MFC 一致）；若光标在首个子程序之前或未定位则追加到页尾。
        int32_t cur_r = -1, cur_c = -1;
        algui_code_editor_active_cell(ed, &cur_r, &cur_c);
        int subs_at_or_before = 0;
        if (cur_r >= 0) {
            for (int32_t r = 0; r <= std::min(cur_r, rc_before - 1); ++r) {
                if (algui_code_editor_row_decl_kind(ed, r) == ALGUI_CODE_DECL_SUB) {
                    ++subs_at_or_before;
                }
            }
        }

        std::vector<size_t> sub_line_offsets;
        {
            size_t pos = (src.size() >= 3 && src[0] == '\xef' && src[1] == '\xbb' && src[2] == '\xbf') ? 3 : 0;
            while (pos < src.size()) {
                const size_t nl = src.find('\n', pos);
                const size_t end = (nl == std::string::npos) ? src.size() : nl;
                size_t trim = pos;
                while (trim < end && (src[trim] == ' ' || src[trim] == '\t')) ++trim;
                const std::string_view sv(src.data() + trim, end - trim);
                if (sv.starts_with(".子程序")) {
                    const size_t kw_len = std::string_view(".子程序").size();
                    if (sv.size() == kw_len || sv[kw_len] == ' ' || sv[kw_len] == '\t' || sv[kw_len] == ',') {
                        sub_line_offsets.push_back(pos);
                    }
                }
                if (nl == std::string::npos) break;
                pos = nl + 1;
            }
        }

        const std::string eol = (src.find("\r\n") != std::string::npos) ? "\r\n" : "\n";
        std::string next_src = src;
        if (subs_at_or_before > 0 && static_cast<size_t>(subs_at_or_before) < sub_line_offsets.size()) {
            const size_t ins_at = sub_line_offsets[static_cast<size_t>(subs_at_or_before)];
            const std::string block = ".子程序 " + nm + eol + eol + eol;
            next_src.insert(ins_at, block);
        } else {
            if (!next_src.empty() && next_src.back() != '\n') next_src += eol;
            next_src += eol + ".子程序 " + nm + eol + eol;
        }

        int32_t err_ln = 0;
        if (!algui_code_editor_replace_source_undoable(ed, next_src.c_str(), &err_ln)) {
            log_out(app, ALG_CONSOLE_WARN, "插入新子程序失败（代码页结构行 " + std::to_string(err_ln) + "）");
            return;
        }
        mark_code_editor_unsaved(app, ed);
        select_doc_tab(app, static_cast<int32_t>(target_tab));

        const int32_t rc_after = algui_code_editor_row_count(ed);
        int32_t new_sub_row = -1;
        for (int32_t r = rc_after - 1; r >= 0; --r) {
            if (algui_code_editor_row_decl_kind(ed, r) == ALGUI_CODE_DECL_SUB) {
                const char* t = algui_code_editor_cell_text(ed, r, 0);
                if (t && nm == t) {
                    new_sub_row = r;
                    break;
                }
            }
        }
        if (new_sub_row >= 0) {
            algui_code_editor_scroll_to_row(ed, new_sub_row);
            algui_code_editor_focus_cell(ed, new_sub_row, 0, 1);
        }

        // 当前页无语法错误时静默同步以刷新程序树，有错误则不弹窗拦截。
        if (app.project_doc.loaded && target_asm < app.project_doc.raw.program.assemblies.size()) {
            core::CodeCommitResult silent_res;
            if (core::commit_assembly_source(app.project_doc.raw, target_asm, next_src, app.sdk_meta, silent_res) &&
                silent_res.ok) {
                app.doc_list[target_tab].dirty = false;
                populate_program_tree(app);
            }
        }
        refresh_locate_toolbar(app);
        log_out(app, ALG_CONSOLE_INFO, "已插入新子程序: " + nm);
        sync_status_and_title(app, ("已插入新子程序: " + nm).c_str());
        return;
    }

    const uint32_t new_id = core::insert_new_subprogram(app.project_doc.raw, target_asm, "子程序");
    if (new_id == 0u) return;
    app.project_doc.dirty = true;
    populate_program_tree(app);
    refresh_locate_toolbar(app);
    log_out(app, ALG_CONSOLE_INFO, "已插入新子程序");
    sync_status_and_title(app, "已插入新子程序");
}


void insert_assembly_cmd(IdeApp& app, bool is_class) {
    if (app.debug_readonly) return;
    if (!ensure_project_doc_ready(app) || app.safe_view_only) return;
    if (!sync_all_code_editors_to_doc(app)) return;
    const size_t new_idx = core::insert_new_assembly(app.project_doc.raw, is_class);
    app.project_doc.dirty = true;
    populate_program_tree(app);
    const std::string key = (new_idx == 0) ? "code:main" : ("code:asm:" + std::to_string(new_idx));
    open_doc_by_key(app, key, static_cast<int32_t>(new_idx));
    refresh_locate_toolbar(app);
    const std::string kind_s = is_class ? "类模块" : "程序集";
    log_out(app, ALG_CONSOLE_INFO, "已插入新" + kind_s + ": " + app.project_doc.raw.program.assemblies[new_idx].name);
    sync_status_and_title(app, ("已插入新" + kind_s).c_str());
}


void insert_new_form_cmd(IdeApp& app, bool page) {
    if (app.debug_readonly) return;
    if (using_mobile_native(app)) {
        if (!page) {
            log_out(app, ALG_CONSOLE_WARN, "安卓/鸿蒙原生工程请使用「插入 -> P.新建页面」");
            sync_status_and_title(app, "安卓/鸿蒙原生工程不支持插入桌面窗口，请使用「P.新建页面」");
            return;
        }
        if (!ensure_project_doc_ready(app) || app.safe_view_only) return;
        if (!sync_all_forms_to_doc(app)) return;
        if (!sync_all_code_editors_to_doc(app)) return;
        std::string page_name;
        size_t form_idx = 0;
        size_t asm_idx = 0;
        if (!core::insert_new_mobile_page(app.project_doc, page_name, form_idx, asm_idx)) {
            log_out(app, ALG_CONSOLE_ERROR, "新建移动原生页面失败");
            return;
        }
        populate_program_tree(app);
        open_or_focus_form_tab(app, form_idx);
        refresh_locate_toolbar(app);
        const std::string message = "已新建移动原生页面 " + page_name + "（已生成 " + page_name + ".ui.ez）";
        log_out(app, ALG_CONSOLE_INFO, message);
        sync_status_and_title(app, message.c_str());
        return;
    }
    if (page && !using_universal(app)) return;
#ifndef _WIN32
    if (!using_universal(app)) {
        sync_status_and_title(app, "Linux 平台仅全平台项目支持插入窗口");
        return;
    }
#endif
    if (!ensure_project_doc_ready(app) || app.safe_view_only) return;
    if (win32_design_inactive(app)) {
        log_out(app, ALG_CONSOLE_WARN, "请先切换到 Windows 目标，再插入 Windows 窗口");
        sync_status_and_title(app, "Linux 目标下暂不显示 Windows 窗口");
        return;
    }
    if (!sync_all_forms_to_doc(app)) return;
    if (!sync_all_code_editors_to_doc(app)) return;

    std::string form_name;
    size_t form_idx = 0;
    size_t asm_idx = 0;
    // A console or DLL project may not have needed its window provider until now.
    if (app.project_doc.raw.resource.forms.empty() && !using_universal(app)) {
        std::string error;
        if (!ensure_project_ui_provider(app, "win32", error)) {
            log_out(app, ALG_CONSOLE_ERROR, error);
            sync_status_and_title(app, error.c_str());
            return;
        }
        rebuild_toolbox(app);
        populate_library_tree(app);
        refresh_all_code_editor_syntax_words(app);
    }
    if (!core::insert_new_form(app.project_doc.raw, form_name, form_idx, asm_idx, page)) {
        log_out(app, ALG_CONSOLE_ERROR, page ? "新建页面失败" : "插入新窗口失败");
        return;
    }
    app.project_doc.dirty = true;
    if (using_universal(app)) {
        universal::refresh_constants(app);
    } else if (form_idx == 0 && !app.project_doc.raw.resource.forms.empty()) {
        const auto& f0 = app.project_doc.raw.resource.forms.front();
        app.form_title = form_name;
        app.form_w = !f0.units.empty() ? std::clamp(f0.units.front().width > 0 ? f0.units.front().width : 380, 140, 4096) : 380;
        app.form_h = !f0.units.empty() ? std::clamp(f0.units.front().height > 0 ? f0.units.front().height : 250, 100, 4096) : 250;
        set_form0_tab_visible(app, true);
    }
    populate_program_tree(app);
    open_or_focus_form_tab(app, form_idx);
    refresh_locate_toolbar(app);
    const auto message = (page ? "已新建页面 " : "已插入新窗口 ") + form_name;
    log_out(app, ALG_CONSOLE_INFO, message);
    sync_status_and_title(app, message.c_str());
}


bool apply_rename_form(IdeApp& app, size_t form_idx, const std::string& new_name_utf8,
                       std::string* out_err) {
    if (app.debug_readonly) return false;
    auto fail = [&](const std::string& msg) -> bool {
        if (out_err) *out_err = msg;
        return false;
    };
    if (!app.project_doc.loaded || app.safe_view_only) {
        return fail("当前工程处于只读/安全查看模式或未就绪，无法重命名窗口");
    }
    auto& raw = app.project_doc.raw;
    if (form_idx >= raw.resource.forms.size()) {
        return fail("窗口索引无效");
    }
    if (!sync_all_forms_to_doc(app)) return fail("同步窗体失败，已取消重命名窗口");
    if (!sync_all_code_editors_to_doc(app)) {
        return fail("当前代码页存在未修复语法错误，请先修复后再重命名窗口");
    }

    const uint32_t form_id = raw.resource.forms[form_idx].id
                                 ? raw.resource.forms[form_idx].id
                                 : (0x52010001u + static_cast<uint32_t>(form_idx));
    const auto linked_asm_idx = core::assembly_index_for_form(raw, raw.resource.forms[form_idx]);
    // 用改名前后的工程源码比较，避免刷新无关代码页而丢失编辑位置及撤销记录。
    std::vector<std::string> previous(app.doc_list.size());
    if (using_universal(app)) {
        for (size_t ti = 0; ti < app.doc_list.size(); ++ti) {
            const auto& tab = app.doc_list[ti];
            if (tab.kind != DocTabInfo::Kind::Code || !tab.editor || tab.asm_index < 0) continue;
            const auto ai = static_cast<size_t>(tab.asm_index);
            if (ai != linked_asm_idx && ai < raw.program.assemblies.size())
                previous[ti] = ec::core::format_assembly_source(raw, ai, &app.sdk_meta);
        }
    }

    const std::string prev_form_name = raw.resource.forms[form_idx].name;
    std::string err;
    if (!core::rename_form(raw, form_idx, new_name_utf8, err)) {
        return fail(err);
    }
    const std::string applied_name = raw.resource.forms[form_idx].name;
    if (using_mobile_native(app) && prev_form_name != applied_name) {
        if (auto it = app.project_doc.mobile_page_uis.find(prev_form_name);
            it != app.project_doc.mobile_page_uis.end()) {
            std::string ui_src = std::move(it->second);
            app.project_doc.mobile_page_uis.erase(it);
            app.project_doc.mobile_page_uis[applied_name] = std::move(ui_src);
        }
        mobile_designer::on_page_renamed(app, prev_form_name, applied_name);
    }
    app.project_doc.dirty = true;

    for (size_t ti = 0; ti < app.doc_list.size(); ++ti) {
        auto& tab = app.doc_list[ti];
        if (tab.kind == DocTabInfo::Kind::Form && tab.form_index == static_cast<int32_t>(form_idx)) {
            tab.title = applied_name + (using_mobile_native(app) ? ":设计" : ":1");
            tab.unsaved = true;
            sync_doc_tab_dirty_ui(app, ti);
        } else if (tab.kind == DocTabInfo::Kind::Code && tab.asm_index >= 0) {
            const auto ai = static_cast<size_t>(tab.asm_index);
            if (ai >= raw.program.assemblies.size() || (ai != linked_asm_idx && previous[ti].empty())) continue;
            const auto src = ec::core::format_assembly_source(raw, ai, &app.sdk_meta);
            if (ai != linked_asm_idx && previous[ti] == src) continue;
            tab.title = raw.program.assemblies[ai].name;
            tab.unsaved = true;
            sync_doc_tab_dirty_ui(app, ti);
            if (tab.editor) {
                int32_t err_ln = 0;
                algui_code_editor_load_source(tab.editor, src.c_str(), &err_ln);
                update_condition_rows(app, tab.editor);
                tab.dirty = false;
            }
        }
    }

    const bool active = static_cast<int32_t>(form_idx) == app.active_form_index;
    if (active) app.form_title = applied_name;
    const bool page = eobjparse::universal::is_page(raw.resource.forms[form_idx]) || using_mobile_native(app);
    if (using_mobile_native(app)) {
        if (active) mobile_designer::activate(app, app.doc_tabs ? algui_tab_selected(app.doc_tabs) : 0);
    } else if (using_universal(app)) {
        universal::refresh_constants(app);
        if (active || page) {
            universal::sync(app);
            refresh_prop_target_combo(app, app.selected_live_unit);
        }
    } else if (active) {
        if (app.fne_host.core_loaded() && !app.fne_host.live_units().empty()) {
            (void)app.fne_host.set_unit_property(0, -1, applied_name, ALGUI_PROP_COLOR_UNSET);
            sync_native_form(app);
            refresh_prop_target_combo(app, app.selected_live_unit);
        }
    } else if (app.fne_host.core_loaded() && app.fne_host.is_bridged() && app.fne_host.has_form(form_id)) {
        const uint32_t orig_fid = app.fne_host.active_form_id();
        if (app.fne_host.set_active_form(form_id)) {
            if (!app.fne_host.live_units().empty()) {
                (void)app.fne_host.set_unit_property(0, -1, applied_name, ALGUI_PROP_COLOR_UNSET);
            }
            if (orig_fid != 0u && app.fne_host.has_form(orig_fid)) {
                (void)app.fne_host.set_active_form(orig_fid);
            }
        }
    }

    populate_program_tree(app);
    refresh_locate_toolbar(app);
    const auto message = (page ? "页面已重命名为 " : "窗口已重命名为 ") + applied_name;
    log_out(app, ALG_CONSOLE_INFO, message);
    sync_status_and_title(app, message.c_str());
    return true;
}


bool apply_delete_form(IdeApp& app, size_t form_idx, std::string* out_err) {
    if (app.debug_readonly) return false;
    auto fail = [&](const std::string& msg) -> bool {
        if (out_err) *out_err = msg;
        return false;
    };
    if (!app.project_doc.loaded || app.safe_view_only) {
        return fail("当前工程处于只读/安全查看模式或未就绪，无法删除窗口");
    }
    auto& raw = app.project_doc.raw;
    if (form_idx >= raw.resource.forms.size()) {
        return fail("窗口索引无效");
    }
    if (!sync_all_forms_to_doc(app)) return fail("同步窗体失败，已取消删除窗口");
    if (!sync_all_code_editors_to_doc(app)) {
        return fail("当前代码页存在未修复语法错误，请先修复后再删除窗口");
    }

    const std::string del_name = raw.resource.forms[form_idx].name;
    const bool page = eobjparse::universal::is_page(raw.resource.forms[form_idx]);
    const uint32_t del_form_raw_id = raw.resource.forms[form_idx].id;
    uint32_t del_win_asm_id = 0u;
    for (const auto& a : raw.program.assemblies) {
        if (a.IsWindow() && core::form_index_for_assembly(raw, a) == form_idx) {
            del_win_asm_id = a.id;
            break;
        }
    }
    const uint32_t del_form_id = raw.resource.forms[form_idx].id
                                     ? raw.resource.forms[form_idx].id
                                     : (0x52010001u + static_cast<uint32_t>(form_idx));

    std::vector<uint32_t> deleted_locks;
    for (const auto& unit : raw.resource.forms[form_idx].units)
        if (app.locked_unit_ids.contains(unit.id)) deleted_locks.push_back(unit.id);

    std::vector<uint32_t> tab_form_ids(app.doc_list.size(), 0u);
    std::vector<uint32_t> tab_asm_ids(app.doc_list.size(), 0u);
    for (size_t ti = 0; ti < app.doc_list.size(); ++ti) {
        const auto& tab = app.doc_list[ti];
        if (tab.kind == DocTabInfo::Kind::Form && tab.form_index >= 0 &&
            static_cast<size_t>(tab.form_index) < raw.resource.forms.size()) {
            tab_form_ids[ti] = raw.resource.forms[static_cast<size_t>(tab.form_index)].id;
        } else if (tab.kind == DocTabInfo::Kind::Code && tab.asm_index >= 0 &&
                   static_cast<size_t>(tab.asm_index) < raw.program.assemblies.size()) {
            tab_asm_ids[ti] = raw.program.assemblies[static_cast<size_t>(tab.asm_index)].id;
        }
    }

    std::string err;
    if (!core::delete_form(raw, form_idx, err)) {
        return fail(err);
    }
    const bool is_mobile = using_mobile_native(app);
    if (is_mobile) {
        app.project_doc.mobile_page_uis.erase(del_name);
        mobile_designer::reset(app);
    }
    remove_member_from_all_folders(raw, del_form_raw_id);
    remove_member_from_all_folders(raw, del_win_asm_id);
    app.designer_undo.erase(del_form_id);
    for (const auto id : deleted_locks) app.locked_unit_ids.erase(id);
    app.project_doc.dirty = true;
    if (using_universal(app)) {
        // 先释放画布中的渲染文档及定时器，再关闭其宿主页。
        if (app.active_form_index == static_cast<int32_t>(form_idx)) universal::reset(app);
        universal::refresh_constants(app);
    }

    auto find_form_idx_by_id = [&](uint32_t fid) -> int32_t {
        if (fid == 0u) return -1;
        for (size_t i = 0; i < raw.resource.forms.size(); ++i) {
            if (raw.resource.forms[i].id == fid) return static_cast<int32_t>(i);
        }
        return -1;
    };
    auto find_asm_idx_by_id = [&](uint32_t aid) -> int32_t {
        if (aid == 0u) return -1;
        for (size_t i = 0; i < raw.program.assemblies.size(); ++i) {
            if (raw.program.assemblies[i].id == aid) return static_cast<int32_t>(i);
        }
        return -1;
    };

    // 1) 关闭已删除窗口/关联程序集的附加页签，并重映射剩余附加页签的 form_index / asm_index
    for (size_t ti = app.doc_list.size(); ti-- > 0;) {
        auto& tab = app.doc_list[ti];
        const bool is_perm_form = (tab.page == app.form_page);
        const bool is_perm_code = (tab.editor == app.code_editor);
        if (is_perm_form || is_perm_code) continue;

        if (tab.kind == DocTabInfo::Kind::Form) {
            const int32_t new_fi = find_form_idx_by_id(tab_form_ids[ti]);
            if (new_fi <= 0) {
                if (app.doc_tabs) algui_tab_close_page(app.doc_tabs, static_cast<int32_t>(ti));
                app.doc_list.erase(app.doc_list.begin() + static_cast<ptrdiff_t>(ti));
            } else {
                const auto& fm = raw.resource.forms[static_cast<size_t>(new_fi)];
                tab.form_index = new_fi;
                tab.key = "form:" + std::to_string(new_fi);
                tab.form_id = fm.id ? fm.id : (0x52010001u + static_cast<uint32_t>(new_fi));
                tab.title = (fm.name.empty() ? ("窗口" + std::to_string(new_fi + 1)) : fm.name) +
                            (is_mobile ? ":设计" : ":1");
                if (app.doc_tabs) algui_tab_set_page_title(app.doc_tabs, static_cast<int32_t>(ti), tab.title.c_str());
            }
        } else if (tab.kind == DocTabInfo::Kind::Code && tab_asm_ids[ti] != 0u) {
            const int32_t new_ai = find_asm_idx_by_id(tab_asm_ids[ti]);
            if (new_ai <= 0) {
                if (app.doc_tabs) algui_tab_close_page(app.doc_tabs, static_cast<int32_t>(ti));
                app.doc_list.erase(app.doc_list.begin() + static_cast<ptrdiff_t>(ti));
            } else {
                tab.asm_index = new_ai;
                tab.key = "code:asm:" + std::to_string(new_ai);
            }
        }
    }

    // 2) 刷新常驻主设计页与主代码页元数据
    int32_t perm_form_tab = 0;
    int32_t perm_code_tab = 1;
    for (size_t ti = 0; ti < app.doc_list.size(); ++ti) {
        auto& tab = app.doc_list[ti];
        if (tab.page == app.form_page) {
            perm_form_tab = static_cast<int32_t>(ti);
            if (!raw.resource.forms.empty()) {
                const auto& f0 = raw.resource.forms.front();
                const std::string fn0 = f0.name.empty() ? (is_mobile ? "主页面" : "_启动窗口") : f0.name;
                tab.key = "form:0";
                tab.title = fn0 + (is_mobile ? ":设计" : ":1");
                tab.form_index = 0;
                tab.form_id = f0.id ? f0.id : 0x52010001u;
                if (app.doc_tabs) algui_tab_set_page_title(app.doc_tabs, static_cast<int32_t>(ti), tab.title.c_str());
                set_form0_tab_visible(app, true);
            } else {
                tab.key = "form:0";
                tab.title.clear();
                tab.form_index = -1;
                tab.form_id = 0u;
                if (app.doc_tabs) algui_tab_set_page_title(app.doc_tabs, static_cast<int32_t>(ti), "");
                set_form0_tab_visible(app, false);
            }
        } else if (tab.editor == app.code_editor) {
            perm_code_tab = static_cast<int32_t>(ti);
            if (!raw.program.assemblies.empty()) {
                const auto& a0 = raw.program.assemblies.front();
                tab.key = "code:main";
                tab.title = a0.name.empty() ? "程序集1" : a0.name;
                tab.asm_index = 0;
                if (tab.editor) {
                    const std::string src = ec::core::format_assembly_source(raw, 0, &app.sdk_meta);
                    int32_t err_ln = 0;
                    algui_code_editor_load_source(tab.editor, src.c_str(), &err_ln);
                    update_condition_rows(app, tab.editor);
                    tab.dirty = false;
                }
                if (app.doc_tabs) algui_tab_set_page_title(app.doc_tabs, static_cast<int32_t>(ti), tab.title.c_str());
            } else {
                tab.key = "code:main";
                tab.title.clear();
                tab.asm_index = -1;
                tab.dirty = false;
                tab.unsaved = false;
                if (tab.editor) {
                    int32_t err_ln = 0;
                    algui_code_editor_load_source(tab.editor, "", &err_ln);
                }
                if (app.doc_tabs) algui_tab_set_page_title(app.doc_tabs, static_cast<int32_t>(ti), "");
                set_doc_tab_hidden(app, static_cast<int32_t>(ti), true);
            }
        }
    }

    // 3) 返回剩余的首个设计页，使用该项目对应的设计器。
    app.selected_live_unit = 0;
    app.selected_live_units.clear();
    if (!using_universal(app) && !is_mobile) app.fne_host.destroy_all_forms();
    if (is_mobile && !raw.resource.forms.empty()) {
        app.active_form_index = 0;
        const auto& f0 = raw.resource.forms.front();
        app.form_title = f0.name.empty() ? "主页面" : f0.name;
        select_doc_tab(app, perm_form_tab);
        const int32_t active_tab_idx = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : perm_form_tab;
        if (active_tab_idx >= 0 && static_cast<size_t>(active_tab_idx) < app.doc_list.size() &&
            app.doc_list[static_cast<size_t>(active_tab_idx)].kind == DocTabInfo::Kind::Form) {
            mobile_designer::activate(app, active_tab_idx);
        } else {
            mobile_designer::activate(app, perm_form_tab);
        }
    } else if (using_universal(app) && !raw.resource.forms.empty()) {
        select_doc_tab(app, perm_form_tab);
        if (page) {
            universal::sync(app);
            refresh_prop_target_combo(app, app.selected_live_unit);
        }
    } else if (!raw.resource.forms.empty()) {
        app.active_form_index = 0;
        const auto& f0 = raw.resource.forms.front();
        app.form_title = f0.name.empty() ? "_启动窗口" : f0.name;
        if (!f0.units.empty()) {
            app.form_w = std::clamp(f0.units.front().width > 0 ? f0.units.front().width : 380, 140, 4096);
            app.form_h = std::clamp(f0.units.front().height > 0 ? f0.units.front().height : 250, 100, 4096);
        } else {
            app.form_w = 380;
            app.form_h = 250;
        }
        if (app.fne_host.core_loaded() && (app.fne_host.is_bridged() || app.native_host)) {
            std::string ferr;
            app.fne_host.set_grid_options(app.show_grid, 8, 8);
            const alg_native_handle nh = app.native_host ? alg_native_host_handle(app.native_host) : alg_native_handle{};
            if (app.fne_host.load_form_from_project(nh, f0, ferr)) {
                sync_native_form(app);
                refresh_prop_target_combo(app, 0);
            } else {
                log_out(app, ALG_CONSOLE_WARN, "删除窗口后重新载入设计窗体失败: " + ferr);
            }
        }
        select_doc_tab(app, perm_form_tab);
    } else {
        app.active_form_index = -1;
        if (app.designer_frame_img) {
            alg_image_destroy(app.designer_frame_img);
            app.designer_frame_img = 0;
        }
        app.live_props.clear();
        app.prop_target_labels = {"(当前工程无窗口组件)"};
        if (app.prop_target) {
            app.prop_target_syncing = true;
            const alg_item_model empty_m = make_string_vec_model(&app.prop_target_labels);
            algui_combo_box_set_model(app.prop_target, &empty_m);
            algui_combo_box_set_selected(app.prop_target, 0);
            app.prop_target_syncing = false;
        }
        if (app.prop_grid) algui_prop_grid_clear(app.prop_grid);
        refresh_prop_event_combo(app);
        sync_native_form(app);
        select_doc_tab(app, perm_code_tab);
    }

    populate_program_tree(app);
    refresh_locate_toolbar(app);
    const auto message = ((page || is_mobile) ? "已删除页面 " : "已删除窗口 ") + del_name;
    log_out(app, ALG_CONSOLE_INFO, message);
    sync_status_and_title(app, message.c_str());
    return true;
}


bool apply_rename_assembly(IdeApp& app, size_t asm_idx, const std::string& new_name_utf8,
                           std::string* out_err) {
    if (app.debug_readonly) return false;
    auto fail = [&](const std::string& msg) -> bool {
        if (out_err) *out_err = msg;
        return false;
    };
    if (!app.project_doc.loaded || app.safe_view_only) {
        return fail("当前工程处于只读/安全查看模式或未就绪，无法重命名程序集");
    }
    auto& raw = app.project_doc.raw;
    if (asm_idx >= raw.program.assemblies.size()) {
        return fail("程序集索引无效");
    }
    if (!sync_all_code_editors_to_doc(app)) {
        return fail("当前代码页存在未修复语法错误，请先修复后再重命名");
    }

    std::string err;
    if (!core::rename_assembly(raw, asm_idx, new_name_utf8, err)) {
        return fail(err);
    }
    const std::string applied_name = raw.program.assemblies[asm_idx].name;
    app.project_doc.dirty = true;

    for (size_t ti = 0; ti < app.doc_list.size(); ++ti) {
        auto& tab = app.doc_list[ti];
        if (tab.kind == DocTabInfo::Kind::Code && tab.asm_index == static_cast<int32_t>(asm_idx)) {
            tab.title = applied_name;
            tab.unsaved = true;
            sync_doc_tab_dirty_ui(app, ti);
            if (tab.editor) {
                const std::string src = ec::core::format_assembly_source(raw, asm_idx, &app.sdk_meta);
                int32_t err_ln = 0;
                algui_code_editor_load_source(tab.editor, src.c_str(), &err_ln);
                update_condition_rows(app, tab.editor);
                tab.dirty = false;
            }
        }
    }

    populate_program_tree(app);
    refresh_locate_toolbar(app);
    log_out(app, ALG_CONSOLE_INFO, "已重命名程序集为: " + applied_name);
    sync_status_and_title(app, ("已重命名程序集: " + applied_name).c_str());
    return true;
}


bool apply_delete_assembly(IdeApp& app, size_t asm_idx, std::string* out_err) {
    if (app.debug_readonly) return false;
    auto fail = [&](const std::string& msg) -> bool {
        if (out_err) *out_err = msg;
        return false;
    };
    if (!app.project_doc.loaded || app.safe_view_only) {
        return fail("当前工程处于只读/安全查看模式或未就绪，无法删除程序集");
    }
    auto& raw = app.project_doc.raw;
    if (asm_idx >= raw.program.assemblies.size()) {
        return fail("程序集索引无效");
    }
    if (!sync_all_code_editors_to_doc(app)) {
        return fail("当前代码页存在未修复语法错误，请先修复后再删除");
    }

    const std::string del_name = raw.program.assemblies[asm_idx].name;
    const uint32_t del_asm_id = raw.program.assemblies[asm_idx].id;
    std::vector<uint32_t> tab_asm_ids(app.doc_list.size(), 0u);
    for (size_t ti = 0; ti < app.doc_list.size(); ++ti) {
        const auto& tab = app.doc_list[ti];
        if (tab.kind == DocTabInfo::Kind::Code && tab.asm_index >= 0 &&
            static_cast<size_t>(tab.asm_index) < raw.program.assemblies.size()) {
            tab_asm_ids[ti] = raw.program.assemblies[static_cast<size_t>(tab.asm_index)].id;
        }
    }

    std::string err;
    if (!core::delete_assembly(raw, asm_idx, err)) {
        return fail(err);
    }
    remove_member_from_all_folders(raw, del_asm_id);
    app.project_doc.dirty = true;

    auto find_asm_idx_by_id = [&](uint32_t aid) -> int32_t {
        if (aid == 0u) return -1;
        for (size_t i = 0; i < raw.program.assemblies.size(); ++i) {
            if (raw.program.assemblies[i].id == aid) return static_cast<int32_t>(i);
        }
        return -1;
    };

    for (size_t ti = app.doc_list.size(); ti-- > 0;) {
        auto& tab = app.doc_list[ti];
        if (tab.editor == app.code_editor || tab.page == app.form_page) continue;
        if (tab.kind == DocTabInfo::Kind::Code && tab_asm_ids[ti] != 0u) {
            const int32_t new_ai = find_asm_idx_by_id(tab_asm_ids[ti]);
            if (new_ai <= 0) {
                if (app.doc_tabs) algui_tab_close_page(app.doc_tabs, static_cast<int32_t>(ti));
                app.doc_list.erase(app.doc_list.begin() + static_cast<ptrdiff_t>(ti));
            } else {
                tab.asm_index = new_ai;
                tab.key = "code:asm:" + std::to_string(new_ai);
            }
        }
    }

    int32_t perm_code_tab = 1;
    for (size_t ti = 0; ti < app.doc_list.size(); ++ti) {
        auto& tab = app.doc_list[ti];
        if (tab.editor == app.code_editor) {
            perm_code_tab = static_cast<int32_t>(ti);
            if (!raw.program.assemblies.empty()) {
                const auto& a0 = raw.program.assemblies.front();
                const bool slot1_changed = (ti < tab_asm_ids.size() && tab_asm_ids[ti] != a0.id);
                tab.key = "code:main";
                tab.title = a0.name.empty() ? "程序集1" : a0.name;
                tab.asm_index = 0;
                if (app.doc_tabs) algui_tab_set_page_title(app.doc_tabs, static_cast<int32_t>(ti), tab.title.c_str());
                if (slot1_changed && tab.editor) {
                    const std::string src = ec::core::format_assembly_source(raw, 0, &app.sdk_meta);
                    int32_t err_ln = 0;
                    algui_code_editor_load_source(tab.editor, src.c_str(), &err_ln);
                    update_condition_rows(app, tab.editor);
                    tab.dirty = false;
                }
            } else {
                tab.key = "code:main";
                tab.title.clear();
                tab.asm_index = -1;
                tab.dirty = false;
                tab.unsaved = false;
                if (app.doc_tabs) algui_tab_set_page_title(app.doc_tabs, static_cast<int32_t>(ti), "");
                if (tab.editor) {
                    int32_t err_ln = 0;
                    algui_code_editor_load_source(tab.editor, "", &err_ln);
                }
                set_doc_tab_hidden(app, static_cast<int32_t>(ti), true);
            }
            break;
        }
    }

    sync_docs_empty_view(app);
    const int32_t cur_sel = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : perm_code_tab;
    int32_t safe_sel = (cur_sel >= 0 && static_cast<size_t>(cur_sel) < app.doc_list.size() &&
                        !is_doc_tab_hidden(app, cur_sel))
                           ? cur_sel
                           : -1;
    if (safe_sel < 0) {
        for (size_t i = 0; i < app.doc_list.size(); ++i) {
            if (!is_doc_tab_hidden(app, static_cast<int32_t>(i))) {
                safe_sel = static_cast<int32_t>(i);
                break;
            }
        }
    }
    if (safe_sel >= 0) select_doc_tab(app, safe_sel);
    populate_program_tree(app);
    refresh_locate_toolbar(app);
    log_out(app, ALG_CONSOLE_INFO, "已删除程序集: " + del_name);
    sync_status_and_title(app, ("已删除程序集: " + del_name).c_str());
    return true;
}


void rename_form_cmd(IdeApp& app, size_t form_idx) {
    if (app.debug_readonly) return;
    if (!app.project_doc.loaded || app.safe_view_only) {
        log_out(app, ALG_CONSOLE_WARN, "当前工程未加载或处于只读模式，无法重命名窗口");
        return;
    }
    if (form_idx >= app.project_doc.raw.resource.forms.size()) return;
    if (form_idx == 0 && using_universal(app)) {
        sync_status_and_title(app, "全平台程序的主界面不能重命名或删除");
        return;
    }
    const std::string cur_name = app.project_doc.raw.resource.forms[form_idx].name;
    const bool page = eobjparse::universal::is_page(app.project_doc.raw.resource.forms[form_idx]);
    open_ide_text_input_dialog(
        app, page ? "重命名页面" : "重命名窗口",
        page ? "请输入新的页面名称，将同步更新初始页面和事件引用。" : "请输入新的窗口名称。", cur_name,
        [&app, form_idx](const std::string& entered) {
            std::string err;
            if (!apply_rename_form(app, form_idx, entered, &err)) {
                log_out(app, ALG_CONSOLE_WARN, "重命名失败 " + err);
                open_ide_message_dialog(app, "重命名失败", "无法重命名", err.c_str(),
                                        nullptr, ALG_MDLG_BUTTON_OK, nullptr);
            }
        },
        true);
}


void delete_form_cmd(IdeApp& app, size_t form_idx) {
    if (app.debug_readonly) return;
    if (!app.project_doc.loaded || app.safe_view_only) {
        log_out(app, ALG_CONSOLE_WARN, "当前工程未加载或处于只读模式，无法删除窗口");
        return;
    }
    if (form_idx >= app.project_doc.raw.resource.forms.size()) return;
    if (form_idx == 0 && using_universal(app)) {
        sync_status_and_title(app, "全平台程序的主界面不能重命名或删除");
        return;
    }
    const std::string fname = app.project_doc.raw.resource.forms[form_idx].name;
    const bool page = eobjparse::universal::is_page(app.project_doc.raw.resource.forms[form_idx]);
    const std::string instr = (page ? "确定要删除页面「" : "确定要删除窗口「") + fname + "」吗？";
    const std::string body = page ?
        "将移除关联程序集和全部事件，并清除指向本页的初始页面设置。请检查代码中的导航调用。\n此操作无法撤销。" :
        "将移除关联的窗口程序集以及该程序集下的全部事件子程序。\n此操作无法撤销。";
    open_ide_message_dialog(
        app, page ? "确认删除页面" : "确认删除窗口", instr.c_str(), body.c_str(), nullptr,
        ALG_MDLG_BUTTON_YES | ALG_MDLG_BUTTON_NO, nullptr,
        [&app, form_idx](int32_t btn, bool) {
            if (btn != ALG_MDLG_BUTTON_YES) return;
            std::string err;
            if (!apply_delete_form(app, form_idx, &err)) {
                log_out(app, ALG_CONSOLE_WARN, "删除失败 " + err);
                open_ide_message_dialog(app, "删除失败", "无法删除", err.c_str(),
                                        nullptr, ALG_MDLG_BUTTON_OK, nullptr);
            }
        },
        true);
}


void rename_assembly_cmd(IdeApp& app, size_t asm_idx) {
    if (app.debug_readonly) return;
    if (!app.project_doc.loaded || app.safe_view_only) {
        log_out(app, ALG_CONSOLE_WARN, "当前工程未加载或处于只读模式，无法重命名程序集");
        return;
    }
    const auto& asms = app.project_doc.raw.program.assemblies;
    if (asm_idx >= asms.size()) return;
    const auto& a = asms[asm_idx];
    if (a.IsWindow()) {
        const auto fi = core::form_index_for_assembly(app.project_doc.raw, a);
        if (fi != std::string::npos) {
            rename_form_cmd(app, fi);
            return;
        }
        open_ide_message_dialog(app, "提示", "窗口程序集不能单独重命名",
                                "请通过对应窗口节点的「重命名窗口...」来同步重命名窗口与窗口程序集。",
                                nullptr, ALG_MDLG_BUTTON_OK, nullptr);
        return;
    }
    const std::string kind_s = a.IsClass() ? "类模块" : "程序集";
    const std::string title = "重命名" + kind_s;
    const std::string prompt = "请输入新的" + kind_s + "名称：";
    open_ide_text_input_dialog(
        app, title.c_str(), prompt.c_str(), a.name,
        [&app, asm_idx, kind_s](const std::string& entered) {
            std::string err;
            if (!apply_rename_assembly(app, asm_idx, entered, &err)) {
                log_out(app, ALG_CONSOLE_WARN, "重命名" + kind_s + "失败: " + err);
                open_ide_message_dialog(app, ("重命名" + kind_s + "失败").c_str(),
                                        ("无法重命名" + kind_s).c_str(), err.c_str(),
                                        nullptr, ALG_MDLG_BUTTON_OK, nullptr);
            }
        },
        true);
}


void delete_assembly_cmd(IdeApp& app, size_t asm_idx) {
    if (app.debug_readonly) return;
    if (!app.project_doc.loaded || app.safe_view_only) {
        log_out(app, ALG_CONSOLE_WARN, "当前工程未加载或处于只读模式，无法删除程序集");
        return;
    }
    const auto& asms = app.project_doc.raw.program.assemblies;
    if (asm_idx >= asms.size()) return;
    const auto& a = asms[asm_idx];
    if (a.IsWindow()) {
        const auto fi = core::form_index_for_assembly(app.project_doc.raw, a);
        if (fi != std::string::npos) {
            delete_form_cmd(app, fi);
            return;
        }
        open_ide_message_dialog(app, "提示", "窗口程序集不能单独删除",
                                "请通过对应窗口节点的「删除窗口」来删除窗口及其关联程序集。",
                                nullptr, ALG_MDLG_BUTTON_OK, nullptr);
        return;
    }
    const std::string kind_s = a.IsClass() ? "类模块" : "程序集";
    const std::string instr = "确定要删除" + kind_s + "「" + a.name + "」吗？";
    const std::string body = "删除该" + kind_s + "将同时移除其中的全部子程序与变量声明。";
    open_ide_message_dialog(
        app, ("确认删除" + kind_s).c_str(), instr.c_str(), body.c_str(), nullptr,
        ALG_MDLG_BUTTON_YES | ALG_MDLG_BUTTON_NO, nullptr,
        [&app, asm_idx, kind_s](int32_t btn, bool) {
            if (btn != ALG_MDLG_BUTTON_YES) return;
            std::string err;
            if (!apply_delete_assembly(app, asm_idx, &err)) {
                log_out(app, ALG_CONSOLE_WARN, "删除" + kind_s + "失败: " + err);
                open_ide_message_dialog(app, ("删除" + kind_s + "失败").c_str(),
                                        ("无法删除" + kind_s).c_str(), err.c_str(),
                                        nullptr, ALG_MDLG_BUTTON_OK, nullptr);
            }
        },
        true);
}


void delete_binary_resource_cmd(IdeApp& app, uint32_t res_id, const std::string& label) {
    if (app.debug_readonly) return;
    if (!app.project_doc.loaded || app.safe_view_only || res_id == 0u) return;
    const std::string instr = "确定要删除资源「" + label + "」吗？";
    open_ide_message_dialog(
        app, "确认删除资源", instr.c_str(), "删除后该图片或声音二进制数据将从当前工程资源表中移除。",
        nullptr, ALG_MDLG_BUTTON_YES | ALG_MDLG_BUTTON_NO, nullptr,
        [&app, res_id, label](int32_t btn, bool) {
            if (btn != ALG_MDLG_BUTTON_YES) return;
            std::string err;
            if (!core::delete_binary_resource(app.project_doc.raw, res_id, err)) {
                log_out(app, ALG_CONSOLE_WARN, "删除资源失败: " + err);
                open_ide_message_dialog(app, "删除资源失败", "无法删除资源", err.c_str(),
                                        nullptr, ALG_MDLG_BUTTON_OK, nullptr);
                return;
            }
            remove_member_from_all_folders(app.project_doc.raw, res_id);
            app.project_doc.dirty = true;
            populate_program_tree(app);
            reload_open_resources_tab(app);
            log_out(app, ALG_CONSOLE_INFO, "已删除二进制资源: " + label);
            sync_status_and_title(app, ("已删除资源: " + label).c_str());
        },
        true);
}


namespace {

std::string trim_folder_name(std::string_view s) {
    size_t b = 0;
    while (b < s.size() && static_cast<unsigned char>(s[b]) <= 0x20u) ++b;
    size_t e = s.size();
    while (e > b && static_cast<unsigned char>(s[e - 1]) <= 0x20u) --e;
    return std::string(s.substr(b, e - b));
}

eobjparse::sections::FolderGroup* find_folder_group(eobjparse::Project& raw, uint32_t folder_index) {
    if (folder_index == 0u) return nullptr;
    for (auto& g : raw.editFilter.groups) {
        if (g.index == folder_index) return &g;
    }
    return nullptr;
}

const eobjparse::sections::FolderGroup* find_folder_group(const eobjparse::Project& raw, uint32_t folder_index) {
    if (folder_index == 0u) return nullptr;
    for (const auto& g : raw.editFilter.groups) {
        if (g.index == folder_index) return &g;
    }
    return nullptr;
}

void expand_folder_ancestors(eobjparse::Project& raw, uint32_t folder_index) {
    std::unordered_set<uint32_t> seen;
    uint32_t cur = folder_index;
    while (cur != 0u && seen.insert(cur).second) {
        auto* g = find_folder_group(raw, cur);
        if (!g) break;
        g->SetExpanded(true);
        cur = g->parentIndex;
    }
}

void select_folder_in_prog_tree(IdeApp& app, uint32_t folder_index) {
    if (!app.prog_tree || folder_index == 0u) return;
    for (size_t i = 0; i < app.prog_model.nodes.size(); ++i) {
        const auto& nd = app.prog_model.nodes[i];
        if (nd.node_kind == TreeNodeKind::Folder && nd.folder_index == folder_index) {
            algui_tree_set_selected(app.prog_tree, static_cast<int32_t>(i));
            algui_tree_ensure_visible(app.prog_tree, static_cast<int32_t>(i));
            break;
        }
    }
}

} // namespace


uint32_t folder_index_of_member(const IdeApp& app, uint32_t member_id) {
    if (!app.has_loaded_project || member_id == 0u) return 0u;
    for (const auto& g : app.project_doc.raw.editFilter.groups) {
        if (std::find(g.memberIds.begin(), g.memberIds.end(), member_id) != g.memberIds.end()) {
            return g.index;
        }
    }
    return 0u;
}


void remove_member_from_all_folders(eobjparse::Project& raw, uint32_t member_id) {
    if (member_id == 0u) return;
    for (auto& g : raw.editFilter.groups) {
        auto it = std::remove(g.memberIds.begin(), g.memberIds.end(), member_id);
        if (it != g.memberIds.end()) g.memberIds.erase(it, g.memberIds.end());
    }
}


bool apply_create_folder(IdeApp& app, uint32_t parent_folder_index, const std::string& name_utf8,
                         uint32_t* out_folder_index, std::string* out_err) {
    if (app.debug_readonly) return false;
    auto fail = [&](const std::string& msg) -> bool {
        if (out_err) *out_err = msg;
        return false;
    };
    if (!app.project_doc.loaded || app.safe_view_only) {
        return fail("当前工程处于只读/安全查看模式或未就绪，无法创建文件夹");
    }
    const std::string trimmed = trim_folder_name(name_utf8);
    if (trimmed.empty()) {
        return fail("文件夹名称不能为空");
    }
    auto& raw = app.project_doc.raw;
    if (parent_folder_index != 0u && !find_folder_group(raw, parent_folder_index)) {
        return fail("指定的父文件夹不存在");
    }
    uint32_t max_index = 0u;
    for (const auto& g : raw.editFilter.groups) {
        if (g.index > max_index) max_index = g.index;
        if (g.parentIndex == parent_folder_index && g.name == trimmed) {
            return fail("同级目录下已存在名为「" + trimmed + "」的文件夹");
        }
    }
    const uint32_t new_index = max_index + 1u;
    eobjparse::sections::FolderGroup grp;
    grp.flags0 = eobjparse::sections::kFolderGroupFlagExpanded;
    grp.index = new_index;
    grp.parentIndex = parent_folder_index;
    grp.name = trimmed;
    raw.editFilter.present = true;
    raw.editFilter.groups.push_back(std::move(grp));
    if (parent_folder_index != 0u) expand_folder_ancestors(raw, parent_folder_index);
    app.project_doc.dirty = true;
    populate_program_tree(app);
    select_folder_in_prog_tree(app, new_index);
    if (out_folder_index) *out_folder_index = new_index;
    log_out(app, ALG_CONSOLE_INFO, "已创建程序树文件夹: " + trimmed);
    sync_status_and_title(app, ("已创建文件夹: " + trimmed).c_str());
    return true;
}


bool apply_rename_folder(IdeApp& app, uint32_t folder_index, const std::string& new_name_utf8,
                         std::string* out_err) {
    if (app.debug_readonly) return false;
    auto fail = [&](const std::string& msg) -> bool {
        if (out_err) *out_err = msg;
        return false;
    };
    if (!app.project_doc.loaded || app.safe_view_only) {
        return fail("当前工程处于只读/安全查看模式或未就绪，无法重命名文件夹");
    }
    const std::string trimmed = trim_folder_name(new_name_utf8);
    if (trimmed.empty()) {
        return fail("文件夹名称不能为空");
    }
    auto& raw = app.project_doc.raw;
    auto* target = find_folder_group(raw, folder_index);
    if (!target) return fail("指定的文件夹不存在");
    if (target->name == trimmed) return true;
    for (const auto& g : raw.editFilter.groups) {
        if (g.index != folder_index && g.parentIndex == target->parentIndex && g.name == trimmed) {
            return fail("同级目录下已存在名为「" + trimmed + "」的文件夹");
        }
    }
    const std::string old_name = target->name;
    target->name = trimmed;
    app.project_doc.dirty = true;
    populate_program_tree(app);
    select_folder_in_prog_tree(app, folder_index);
    log_out(app, ALG_CONSOLE_INFO, "已重命名文件夹: " + old_name + " -> " + trimmed);
    sync_status_and_title(app, ("已重命名文件夹: " + trimmed).c_str());
    return true;
}


bool apply_delete_folder(IdeApp& app, uint32_t folder_index, std::string* out_err) {
    if (app.debug_readonly) return false;
    auto fail = [&](const std::string& msg) -> bool {
        if (out_err) *out_err = msg;
        return false;
    };
    if (!app.project_doc.loaded || app.safe_view_only) {
        return fail("当前工程处于只读/安全查看模式或未就绪，无法删除文件夹");
    }
    auto& raw = app.project_doc.raw;
    auto& groups = raw.editFilter.groups;
    auto it = std::find_if(groups.begin(), groups.end(),
                           [folder_index](const auto& g) { return g.index == folder_index; });
    if (it == groups.end()) return fail("指定的文件夹不存在");

    const uint32_t parent_idx = it->parentIndex;
    const std::string del_name = it->name;
    const std::vector<uint32_t> rescued_members = it->memberIds;
    groups.erase(it);

    // 将子文件夹提升到上级目录（不删除任何源码/窗口）
    for (auto& g : groups) {
        if (g.parentIndex == folder_index) g.parentIndex = parent_idx;
    }
    if (parent_idx != 0u) {
        if (auto* parent = find_folder_group(raw, parent_idx)) {
            for (uint32_t mid : rescued_members) {
                if (std::find(parent->memberIds.begin(), parent->memberIds.end(), mid) == parent->memberIds.end()) {
                    parent->memberIds.push_back(mid);
                }
            }
            parent->SetExpanded(true);
        }
    }
    raw.editFilter.present = !groups.empty();
    app.project_doc.dirty = true;
    populate_program_tree(app);
    log_out(app, ALG_CONSOLE_INFO, "已删除文件夹（成员已移回上一级）: " + del_name);
    sync_status_and_title(app, ("已删除文件夹: " + del_name).c_str());
    return true;
}


bool apply_move_member_to_folder(IdeApp& app, uint32_t member_id, uint32_t target_folder_index,
                                 std::string* out_err) {
    if (app.debug_readonly) return false;
    auto fail = [&](const std::string& msg) -> bool {
        if (out_err) *out_err = msg;
        return false;
    };
    if (!app.project_doc.loaded || app.safe_view_only) {
        return fail("当前工程处于只读/安全查看模式或未就绪，无法移动项目");
    }
    if (member_id == 0u) return fail("无效的项目 ID");
    auto& raw = app.project_doc.raw;
    eobjparse::sections::FolderGroup* target = nullptr;
    if (target_folder_index != 0u) {
        target = find_folder_group(raw, target_folder_index);
        if (!target) return fail("目标文件夹不存在");
    }
    remove_member_from_all_folders(raw, member_id);
    std::string target_label = "程序数据根级";
    if (target) {
        target->memberIds.push_back(member_id);
        expand_folder_ancestors(raw, target_folder_index);
        target_label = target->name;
    }
    raw.editFilter.present = !raw.editFilter.groups.empty();
    app.project_doc.dirty = true;
    populate_program_tree(app);
    log_out(app, ALG_CONSOLE_INFO, "已移动程序项目到: " + target_label);
    sync_status_and_title(app, ("已移动到: " + target_label).c_str());
    return true;
}


void create_folder_cmd(IdeApp& app, uint32_t parent_folder_index, uint32_t auto_move_member_id) {
    if (app.debug_readonly) return;
    if (!ensure_project_doc_ready(app) || app.safe_view_only) {
        log_out(app, ALG_CONSOLE_WARN, "当前工程未加载或处于只读模式，无法新建文件夹");
        return;
    }
    open_new_folder_dialog(
        app,
        [&app, parent_folder_index, auto_move_member_id](const std::string& nm) {
            uint32_t created_idx = 0u;
            std::string err;
            if (!apply_create_folder(app, parent_folder_index, nm, &created_idx, &err)) {
                log_out(app, ALG_CONSOLE_WARN, "新建文件夹失败: " + err);
                open_ide_message_dialog(app, "新建文件夹失败", "无法创建文件夹", err.c_str(),
                                        nullptr, ALG_MDLG_BUTTON_OK, nullptr);
                return;
            }
            if (auto_move_member_id != 0u && created_idx != 0u) {
                std::string merr;
                if (!apply_move_member_to_folder(app, auto_move_member_id, created_idx, &merr) && !merr.empty()) {
                    log_out(app, ALG_CONSOLE_WARN, "移入新建文件夹失败: " + merr);
                }
            }
        },
        true);
}


void rename_folder_cmd(IdeApp& app, uint32_t folder_index) {
    if (app.debug_readonly) return;
    if (!app.project_doc.loaded || app.safe_view_only) {
        log_out(app, ALG_CONSOLE_WARN, "当前工程未加载或处于只读模式，无法重命名文件夹");
        return;
    }
    const auto* g = find_folder_group(app.project_doc.raw, folder_index);
    if (!g) return;
    open_ide_text_input_dialog(
        app, "重命名文件夹", "请输入新的文件夹名称：", g->name,
        [&app, folder_index](const std::string& entered) {
            std::string err;
            if (!apply_rename_folder(app, folder_index, entered, &err)) {
                log_out(app, ALG_CONSOLE_WARN, "重命名文件夹失败: " + err);
                open_ide_message_dialog(app, "重命名文件夹失败", "无法重命名文件夹", err.c_str(),
                                        nullptr, ALG_MDLG_BUTTON_OK, nullptr);
            }
        },
        true);
}


void delete_folder_cmd(IdeApp& app, uint32_t folder_index) {
    if (app.debug_readonly) return;
    if (!app.project_doc.loaded || app.safe_view_only) {
        log_out(app, ALG_CONSOLE_WARN, "当前工程未加载或处于只读模式，无法删除文件夹");
        return;
    }
    const auto* g = find_folder_group(app.project_doc.raw, folder_index);
    if (!g) return;
    const std::string instr = "确定要删除文件夹「" + g->name + "」吗？";
    open_ide_message_dialog(
        app, "确认删除文件夹", instr.c_str(),
        "删除文件夹不会删除其中的程序集、窗口或资源，其中的项目与子文件夹将自动移回上一级。",
        nullptr, ALG_MDLG_BUTTON_YES | ALG_MDLG_BUTTON_NO, nullptr,
        [&app, folder_index](int32_t btn, bool) {
            if (btn != ALG_MDLG_BUTTON_YES) return;
            std::string err;
            if (!apply_delete_folder(app, folder_index, &err)) {
                log_out(app, ALG_CONSOLE_WARN, "删除文件夹失败: " + err);
                open_ide_message_dialog(app, "删除文件夹失败", "无法删除文件夹", err.c_str(),
                                        nullptr, ALG_MDLG_BUTTON_OK, nullptr);
            }
        },
        true);
}


bool ensure_project_doc_ready(IdeApp& app) {
    if (app.empty_workspace) {
        sync_status_and_title(app, "当前未打开工程，请先新建或打开 .e 工程");
        return false;
    }
    if (app.project_doc.loaded) return true;
    core::IdeProjectDoc doc;
#ifdef _WIN32
    const auto fallback_kind = core::ProjectTemplateKind::WinForm;
#else
    const auto fallback_kind = core::ProjectTemplateKind::LinuxConsole;
#endif
    if (!core::create_new_project(fallback_kind, "新建程序",
                                  current_core_meta(app), doc,
                                  app.general_settings.effective_entry_preference())) {
        return false;
    }
    reset_ai_panel_for_project_change(app);
    app.android_signing = {};
    if (!app.project_doc.path_utf8.empty() && app.project_doc.path_utf8 != doc.path_utf8) {
        core::clear_deferred_ez_project(app.project_doc.path_utf8);
    }
    app.project_doc = std::move(doc);
    app.has_loaded_project = true;
    app.safe_view_only = false;
    app.prog_tree_expanded.clear();
    app.prog_tree_expanded.insert("label:程序数据");
    return sync_active_form_to_doc(app);
}


static void reveal_output_pane(IdeApp& app);
static void open_upgrade_fallback_readonly(IdeApp& app, std::shared_ptr<core::IdeProjectDoc> fb, const char* status);


void install_project_doc(IdeApp& app, core::IdeProjectDoc doc, bool trusted,
                         bool open_designer_if_form) {
    if (app.debug_readonly) return;
    if (trusted && (doc.raw.program.libraries.empty() ||
        edk::runtime::from_guid(doc.raw.program.libraries.front().guid) != edk::runtime::CoreKind::Ert)) {
        log_out(app, ALG_CONSOLE_ERROR, "请先将旧工程转换为 ERT 工程。");
        return;
    }
    reset_ai_panel_for_project_change(app);
    exit_empty_workspace(app);
    app.prog_tree_expanded.clear();
    // 程序树默认只展开「程序数据」根节点，其余分组/子节点保持收缩。
    app.prog_tree_expanded.insert("label:程序数据");
    app.intellisense.hide();
    app.sig_help.hide();
    app.hover_tip.hide();
    universal::reset(app);
    mobile_designer::reset(app);
    while (app.doc_tabs && algui_tab_count(app.doc_tabs) > 2) {
        const int32_t last = algui_tab_count(app.doc_tabs) - 1;
        if (last >= 0 && static_cast<size_t>(last) < app.doc_list.size() &&
            app.doc_list[static_cast<size_t>(last)].kind == DocTabInfo::Kind::Diff) {
            release_diff_tab_state(app.doc_list[static_cast<size_t>(last)].page);
        }
        algui_tab_close_page(app.doc_tabs, last);
        if (app.doc_list.size() > 2) app.doc_list.pop_back();
    }

    for (auto& tab : app.doc_list) {
        tab.design_selection.clear();
        tab.target_visibility = DocTabInfo::TargetVisibility::Normal;
    }
    app.android_signing = {};
    if (!app.project_doc.path_utf8.empty() && app.project_doc.path_utf8 != doc.path_utf8) {
        core::clear_deferred_ez_project(app.project_doc.path_utf8);
    }
    app.project_doc = std::move(doc);
    const auto& raw = app.project_doc.raw;
    app.has_loaded_project = true;
    app.safe_view_only = !trusted;
    if (app.code_editor) algui_code_editor_set_readonly(app.code_editor, app.safe_view_only);
    app.enc_gb18030 = false;
    app.toolbox_drop_seq = 0;
    app.locked_unit_ids.clear();
    app.designer_undo.clear();
    app.nav_history.clear();
    app.selected_live_unit = 0;
    app.selected_live_units.clear();
    app.armed_tool_name.clear();
    app.armed_tool_data_type = 0;
    // 同步当前工程目录支持库缺库回退（空白工程传空串，切工程自动清理旧目录条目）
    sync_project_library_directory(app, app.project_doc.path_utf8, /*force_rescan=*/true);
    // 先载入工程支持库，再为全部设计页解析组件类型。尚未打开的窗口也参与补全。
    std::vector<MissingLibIssue> missing_libs;
    load_trusted_project_libraries(app, trusted, &missing_libs);
    if (trusted && app.fne_host.core_loaded() &&
        app.project_doc.source_charset == eobjparse::text::Charset::Gbk &&
        !app.project_doc.win32_props_converted_from_gbk &&
        !raw.resource.forms.empty()) {
        (void)app.fne_host.convert_project_win32_properties(app.project_doc.raw, /*to_gbk=*/false);
        app.project_doc.win32_props_converted_from_gbk = true;
    }
    for (size_t fi = 0; fi < raw.resource.forms.size(); ++fi) {
        if (using_universal(app) && !core::sync_universal_form(app.project_doc.raw, fi, app.sdk_meta))
            log_out(app, ALG_CONSOLE_WARN, "无法同步窗口布局，请检查布局常量：" + raw.resource.forms[fi].name);
        for (const auto& unit : raw.resource.forms[fi].units) {
            if ((unit.flags & 0x10u) != 0u && unit.id != 0u)
                app.locked_unit_ids.insert(unit.id);
        }
    }

    const bool has_forms = !is_project_windowless(app);
    sync_win32_dsl_panel(app);
    if (has_forms && using_universal(app)) {
        universal::mount(app);
    } else if (has_forms && using_mobile_native(app)) {
        mobile_designer::mount(app, 0);
    } else if (has_forms) {
        const auto& f0 = raw.resource.forms.front();
        const std::string form_name = f0.name.empty() ? "_启动窗口" : f0.name;
        app.form_title = form_name;
        if (!f0.units.empty()) {
            app.form_w = std::clamp(f0.units.front().width > 0 ? f0.units.front().width : 380, 140, 4096);
            app.form_h = std::clamp(f0.units.front().height > 0 ? f0.units.front().height : 250, 100, 4096);
        } else {
            app.form_w = 380;
            app.form_h = 250;
        }
        if (app.doc_tabs && !app.doc_list.empty()) {
            const std::string tab0 = form_name + ":1";
            algui_tab_set_page_title(app.doc_tabs, 0, tab0.c_str());
            app.doc_list[0].title = tab0;
            app.doc_list[0].form_index = 0;
            app.doc_list[0].form_id = f0.id ? f0.id : 0x52010001u;
        }
        set_form0_tab_visible(app, true);
        app.active_form_index = 0;
        if (trusted && app.fne_host.core_loaded() && (app.fne_host.is_bridged() || app.native_host)) {
            std::string form_err;
            app.fne_host.destroy_all_forms();
            app.fne_host.set_grid_options(app.show_grid, 8, 8);
            const alg_native_handle nh = app.native_host ? alg_native_host_handle(app.native_host) : alg_native_handle{};
            if (app.fne_host.load_form_from_project(nh, f0, form_err)) {
                reset_designer_scroll(active_designer_canvas(app));
                sync_native_form(app);
                refresh_prop_target_combo(app, 0);
            } else {
                log_out(app, ALG_CONSOLE_WARN, "载入实时设计窗体失败: " + form_err);
            }
        }
    } else {
        // 非窗口工程（控制台 / DLL / 易模块 / Linux 控制台 / Linux 模块）：隐藏设计页签并彻底清理前序窗体宿主与属性栏
        app.active_form_index = -1;
        app.fne_host.destroy_all_forms();
        if (app.designer_frame_img) {
            alg_image_destroy(app.designer_frame_img);
            app.designer_frame_img = 0;
        }
        app.live_props.clear();
        app.prop_target_labels = {"(当前工程无窗口组件)"};
        app.selected_live_unit = 0;
        if (app.prop_target) {
            app.prop_target_syncing = true;
            const alg_item_model empty_m = make_string_vec_model(&app.prop_target_labels);
            algui_combo_box_set_model(app.prop_target, &empty_m);
            algui_combo_box_set_selected(app.prop_target, 0);
            app.prop_target_syncing = false;
        }
        if (app.prop_grid) algui_prop_grid_clear(app.prop_grid);
        refresh_prop_event_combo(app);
        if (app.doc_tabs && !app.doc_list.empty()) {
            auto& tab = app.doc_list[0];
            tab.title.clear();
            tab.form_index = -1;
            tab.form_id = 0u;
#ifdef _WIN32
            if (win32_design_inactive(app) && !raw.resource.forms.empty()) {
                // 在 Linux 目标下打开工程时保留设计页索引，切回 Windows 后再加载窗体。
                const auto& f0 = raw.resource.forms.front();
                tab.title = (f0.name.empty() ? std::string("_启动窗口") : f0.name) + ":1";
                tab.form_index = 0;
                tab.form_id = f0.id ? f0.id : 0x52010001u;
                tab.target_visibility = DocTabInfo::TargetVisibility::WasActive;
            }
#endif
            algui_tab_set_page_title(app.doc_tabs, 0, tab.title.c_str());
        }
        set_form0_tab_visible(app, false);
        sync_native_form(app);
    }

    const bool has_assemblies = !raw.program.assemblies.empty();
    const bool hide_code_main = !has_assemblies && has_forms;
    std::string main_title = "程序集1";
    std::string main_src;
    if (has_assemblies) {
        const auto& a0 = raw.program.assemblies[0];
        if (!a0.name.empty()) main_title = a0.name;
        main_src = ec::core::format_assembly_source(raw, 0, &app.sdk_meta);
    } else if (hide_code_main) {
        // 对齐原版易语言：新建窗口工程默认无程序集，隐藏主代码页签，待首次添加事件或插入程序集时自动显露
        main_title.clear();
        main_src.clear();
    } else {
        main_title = "全局变量表";
        main_src = ec::core::format_globals_source(raw);
    }
    if (app.doc_tabs && app.doc_list.size() >= 2) {
        algui_tab_set_page_title(app.doc_tabs, 1, main_title.c_str());
        app.doc_list[1].title = main_title;
        app.doc_list[1].asm_index = has_assemblies ? 0 : -1;
        app.doc_list[1].dirty = false;
        set_doc_tab_hidden(app, 1, hide_code_main);
    }
    sync_docs_empty_view(app);
    clear_all_doc_tabs_unsaved(app);
    if (app.code_editor) {
        int32_t err_line = 0;
        algui_code_editor_load_source(app.code_editor, main_src.c_str(), &err_line);
        update_condition_rows(app, app.code_editor);
        if (err_line > 0) {
            log_out(app, ALG_CONSOLE_WARN, "主代码页解析第 " + std::to_string(err_line) + " 行异常");
        }
    }

    app.build_diagnostics.clear();
    if (!missing_libs.empty()) {
        const std::string proj_name = raw.userInfo.programName.empty() ? "当前工程" : raw.userInfo.programName;
        for (const auto& ml : missing_libs) {
            std::string ver_s = (ml.major > 0 || ml.minor > 0)
                ? (std::to_string(ml.major) + "." + std::to_string(ml.minor) + "版")
                : std::string{};
            std::string title_s = ml.name.empty() ? ml.file : (ml.name + (ver_s.empty() ? "" : (" " + ver_s)));
            std::string msg = "不能载入支持库“" + title_s + "”，文件名“" + ml.file + "”";
            if (!ml.guid.empty()) msg += "，数字签名“" + ml.guid + "”";
            if (!ml.reason.empty()) msg += "（" + ml.reason + "）";
            app.build_diagnostics.push_back(core::BuildDiagnostic{
                0, "L0001", msg, proj_name, ml.file, 0, 0, 0});
        }
    }
    rebuild_error_list(app);
    // 工程打开后先做一遍轻量校验，让已加载的源码页立即在错误列表/行首显示错误与警告
    revalidate_all_code_tabs(app);
    app.global_search_hits.clear();
    if (app.sym_list) algui::ListView(app.sym_list).clear_rows();
    update_search_results_summary(app);
    populate_program_tree(app);
    populate_library_tree(app);
    const bool show_form = has_forms && (using_universal(app) || using_mobile_native(app) || hide_code_main || (open_designer_if_form && trusted));
    select_doc_tab(app, show_form ? 0 : 1);

    if (!app.project_doc.path_utf8.empty() && !app.suppress_mru_persist) {
        app.recent_files = core::record_ide_recent_file(app.project_doc.path_utf8, 10);
        rebuild_recent_files_menu(app);
    }

    const std::string display_path = app.project_doc.path_utf8.empty()
        ? (raw.userInfo.programName.empty() ? "<新建工程>" : raw.userInfo.programName)
        : app.project_doc.path_utf8;
    const std::string summary =
        "已加载工程: " + display_path +
        "  [" + std::string(eobjparse::text::CharsetName(raw.Charset())) +
        " | 目标=" + std::string(eobjparse::sections::CompileTargetName(raw.systemInfo.target)) +
        " | 程序集=" + std::to_string(raw.program.assemblies.size()) +
        " 子程序=" + std::to_string(raw.program.handlers.size()) +
        " 窗口=" + std::to_string(raw.resource.forms.size()) +
        (trusted ? " | 已信任支持库]" : " | 仅安全查看模式(零第三方执行)]");
    log_out(app, ALG_CONSOLE_INFO, summary);
    if (!missing_libs.empty()) {
        if (app.dock && app.slot_errors) {
            algui::DockPane(app.dock).set_pane_visible(app.slot_errors, true).select(app.slot_errors);
        }
        sync_status_and_title(app, ("警告：缺少 " + std::to_string(missing_libs.size()) + " 个工程引用支持库（详见错误列表）").c_str());
        std::string summary_line = "缺少 " + std::to_string(missing_libs.size()) +
                                   " 个工程引用支持库，详见错误列表：";
        for (size_t i = 0; i < missing_libs.size(); ++i) {
            const auto& ml = missing_libs[i];
            if (i) summary_line += "；";
            summary_line += ml.name.empty() ? ml.file : ml.name;
            if (!ml.file.empty()) summary_line += "（" + ml.file + "）";
        }
        log_out(app, ALG_CONSOLE_ERROR, summary_line);
        if (!app.suppress_mru_persist) {
            std::string first_missing;
            std::string body =
                "这是支持库缺失（不是编译工具链问题）。\n"
                "对应组件在设计器里会先显示为红色占位框，原属性数据已保留；\n"
                "在装齐支持库前不建议覆盖保存原工程。\n";
            for (const auto& ml : missing_libs) {
                if (first_missing.empty() && !ml.file.empty()) {
                    first_missing = ml.file;
                    if (first_missing.size() > 4) {
                        std::string ext = first_missing.substr(first_missing.size() - 4);
                        for (char& ch : ext) {
                            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
                        }
                        if (ext == ".fne" || ext == ".fnr") first_missing.resize(first_missing.size() - 4);
                    }
                }
                const std::string ver_s = (ml.major > 0 || ml.minor > 0)
                    ? (std::to_string(ml.major) + "." + std::to_string(ml.minor) + "版")
                    : std::string{};
                const std::string disp = ml.name.empty() ? ml.file : (ml.name + (ver_s.empty() ? "" : (" " + ver_s)));
                body += "\n★ 缺少支持库：" + disp + "（" + ml.file + "）";
                if (!ml.guid.empty()) body += "\n    数字签名：" + ml.guid;
                if (!ml.reason.empty()) body += "\n    原因：" + ml.reason;
            }
            const std::string footer =
                "菜单路径：点击「T.工具 -> 支持库包管理...」在线安装，或点击「T.工具 -> L.支持库配置...」检查本地目录。\n"
                "点击「是」立即打开支持库包管理。";
            defer_ui_task(app, [&app, body, footer, first_missing]() {
                open_ide_message_dialog(
                    app, "缺少支持库", "工程引用的支持库未安装",
                    body.c_str(), footer.c_str(),
                    ALG_MDLG_BUTTON_YES | ALG_MDLG_BUTTON_NO, nullptr,
                    [&app, first_missing](int32_t btn, bool) {
                        if (btn == ALG_MDLG_BUTTON_YES) {
                            open_pkg_manager_dialog(app, true, first_missing);
                        }
                    },
                    true);
            });
        }
    } else {
        sync_status_and_title(app);
    }

    // 检测工程引用的旧版 krnln .ec 易模块：未加密旧版支持一键点击同意自动升级为 ERT 兼容模块，
    // WTLE 加密或受保护旧版模块在输出栏给出明确提示。
    if (trusted && !app.project_doc.raw.moduleRecords.modules.empty()) {
        std::vector<size_t> upgradable_ec_indices;
        const auto& mods = app.project_doc.raw.moduleRecords.modules;
        for (size_t mi = 0; mi < mods.size(); ++mi) {
            const auto& m = mods[mi];
            const std::string resolved = core::resolve_module_reference_path_cached(
                m.path, app.project_doc.path_utf8, app.general_settings.module_dirs);
            if (resolved.empty()) continue;
            const std::string pw = core::lookup_module_password(app.project_doc, m.path, m.name);
            const auto st = probe_ec_module_status_cached(app, resolved, pw);
            if (st.loaded && st.runtime_kind == core::EcRuntimeKind::Legacy &&
                !st.was_encrypted && !st.protected_module) {
                upgradable_ec_indices.push_back(mi);
            } else if (st.loaded && st.runtime_kind == core::EcRuntimeKind::Ert &&
                       st.has_pending_statements) {
                // 含旧版迁移器残留待预编译语句的 .ert.ec：若同目录存在原 .ec 且迁移器已升级，自动重新转换修复
                upgradable_ec_indices.push_back(mi);
            } else if (st.runtime_kind == core::EcRuntimeKind::Legacy &&
                       (st.was_encrypted || st.protected_module || st.needs_password || st.wrong_password)) {
                log_out(app, ALG_CONSOLE_WARN,
                        "检测到加密/受保护旧版易模块「" + (m.name.empty() ? m.path : m.name) +
                        "」，无法直接自动升级，请提供未加密源码重新编译为 ERT 易模块。");
            }
        }
        if (!upgradable_ec_indices.empty() && !app.suppress_mru_persist) {
            defer_ui_task(app, [&app, indices = std::move(upgradable_ec_indices)]() mutable {
                offer_legacy_ec_migration(app, std::move(indices));
            });
        }
    }
    refresh_git_panel_status(app, true);
}


bool create_new_project_in_workspace(IdeApp& app, core::ProjectTemplateKind kind,
                                     const std::string& project_name_utf8,
                                     const std::string& project_dir_utf8) {
    if (app.debug_readonly) return false;
#ifndef _WIN32
    if (kind == core::ProjectTemplateKind::WinForm) {
        log_out(app, ALG_CONSOLE_WARN, "Linux 平台不支持创建 Windows 窗口程序");
        sync_status_and_title(app, "Linux 平台不支持创建 Windows 窗口程序");
        return false;
    }
#endif
    core::IdeProjectDoc doc;
    const auto meta = current_core_meta(app);
    if (!app.fne_host.core_loaded() || edk::runtime::from_guid(meta.guid) != edk::runtime::CoreKind::Ert) {
        log_out(app, ALG_CONSOLE_ERROR, "新建工程需要 ERT 运行时。");
        return false;
    }
#ifdef _WIN32
    const auto ui = core::project_ui_kind(static_cast<eobjparse::sections::CompileTarget>(kind));
    if (ui != edk::runtime::UiKind::None) {
        const bool algui = ui == edk::runtime::UiKind::AlGui;
        const char* stem = algui ? "algui" : "win32";
        const auto guid = algui ? edk::abi::kAlGuiLibraryGuid : edk::abi::kWin32LibraryGuid;
        if (app.fne_host.find_scanned_index(stem, guid) == std::string::npos) {
            const auto why = std::string("新建此类工程需要 ") + stem + ".fne，请检查支持库目录。";
            log_out(app, ALG_CONSOLE_ERROR, why);
            sync_status_and_title(app, why.c_str());
            return false;
        }
    }
#endif
    (void)app.run_session.stop();
    if (!core::create_new_project(kind, project_name_utf8, meta, doc,
                                  app.general_settings.effective_entry_preference())) {
        log_out(app, ALG_CONSOLE_ERROR, "新建空白工程失败");
        return false;
    }
    // 对齐原版 e.exe / MFC：新建 Windows 工程自动继承「支持库配置」中当前已启用的扩展支持库
    const bool is_linux_tpl =
        (kind == core::ProjectTemplateKind::LinuxConsole || kind == core::ProjectTemplateKind::LinuxModule);
    const bool is_mobile_tpl =
        eobjparse::sections::IsMobileNativeTarget(static_cast<eobjparse::sections::CompileTarget>(kind));
    if (!is_linux_tpl && !is_mobile_tpl && kind != core::ProjectTemplateKind::UniversalApp) {
        const auto active_libs = app.fne_host.active_libraries();
        for (const auto& [slot, summary] : active_libs) {
            if (slot == 0u || summary.is_com || summary.from_project_dir || summary.guid.empty()) continue;
            // UI providers belong to their templates. An active library from the
            // last document is not a dependency of a new console project.
            if (edk::runtime::same_id(summary.guid, edk::abi::kAlGuiLibraryGuid) ||
                edk::runtime::same_id(summary.guid, edk::abi::kWin32LibraryGuid)) continue;
            const std::string stem = lib_stem_lower(summary.file_name);
            if (stem.empty() || core::is_core_lib_stem(stem)) continue;
            bool exists = false;
            for (const auto& existing : doc.raw.program.libraries) {
                if (eobjparse::library_identity::same(existing.file, existing.guid, stem, summary.guid)) { exists = true; break; }
                if (lib_stem_lower(existing.file) == stem) { exists = true; break; }
            }
            if (exists) continue;
            eobjparse::sections::LibraryDescriptor desc{};
            desc.file = stem;
            desc.guid = summary.guid;
            desc.name = summary.name.empty() ? stem : summary.name;
            desc.major = summary.major_ver;
            desc.minor = summary.minor_ver;
            doc.raw.program.libraries.push_back(std::move(desc));
        }
        core::sync_library_requirements(doc.raw);
    }
    if (kind == core::ProjectTemplateKind::WinForm && active_build_arch(app) == core::BuildArch::LinuxX64)
        app.general_settings.target_arch = core::build_arch_key(core::BuildArch::X64);

    // 新建非模块工程时自动引用用户配置的「自动加载」易模块（无头自检模式跳过以保持测试确定性）
    std::vector<std::string> auto_loaded_names;
    if (!app.suppress_mru_persist &&
        !app.general_settings.auto_load_modules.empty() &&
        !is_mobile_tpl &&
        kind != core::ProjectTemplateKind::WinModule &&
        kind != core::ProjectTemplateKind::LinuxModule) {
        namespace fs = std::filesystem;
        for (const auto& mod_path : app.general_settings.auto_load_modules) {
            if (mod_path.empty()) continue;
            std::error_code mec;
            const fs::path mp = core::utf8_to_fs_path(mod_path);
            if (!fs::is_regular_file(mp, mec) || mec) continue;
            const std::string pw = core::lookup_saved_module_password(
                app.general_settings.saved_module_passwords, mod_path);
            std::string add_err;
            if (core::add_module_reference(doc.raw, mod_path, pw, add_err)) {
                auto_loaded_names.push_back(core::fs_path_to_utf8(mp.filename()));
            } else if (!add_err.empty()) {
                log_out(app, ALG_CONSOLE_WARN, "自动加载模块失败 [" + mod_path + "]: " + add_err);
            }
        }
    }

    // 指定创建路径：新工程直接落盘到该目录（e26 文本工程，目录名作为工程名）
    if (!project_dir_utf8.empty()) {
        namespace fs = std::filesystem;
        size_t b = 0, e = project_dir_utf8.size();
        while (b < e && (project_dir_utf8[b] == ' ' || project_dir_utf8[b] == '\t' ||
                         project_dir_utf8[b] == '\r' || project_dir_utf8[b] == '\n')) ++b;
        while (e > b && (project_dir_utf8[e - 1] == ' ' || project_dir_utf8[e - 1] == '\t' ||
                         project_dir_utf8[e - 1] == '\r' || project_dir_utf8[e - 1] == '\n')) --e;
        const std::string dir_utf8 = project_dir_utf8.substr(b, e - b);
        auto fail = [&app](const std::string& msg) {
            log_out(app, ALG_CONSOLE_ERROR, msg);
            sync_status_and_title(app, msg.c_str());
            open_ide_message_dialog(app, "新建工程失败", "无法在指定创建路径创建工程",
                                    msg.c_str(), nullptr, ALG_MDLG_BUTTON_OK, nullptr);
            return false;
        };
        if (dir_utf8.empty()) return fail("创建路径为空，请先设置创建路径。");
        const fs::path dir_path = core::utf8_to_fs_path(dir_utf8);
        std::error_code ec;
        if (fs::exists(dir_path, ec) && !fs::is_directory(dir_path, ec)) {
            return fail("创建路径不是目录：" + dir_utf8);
        }
        ec.clear();
        if (fs::is_directory(dir_path, ec) && !fs::is_empty(dir_path, ec)) {
            return fail("创建路径不是空目录，请选择空目录或输入不存在的目录名：" + dir_utf8);
        }
        fs::path leaf = dir_path.filename();
        if (leaf.empty()) leaf = dir_path.parent_path().filename();
        const std::string folder_name = core::fs_path_to_utf8(leaf);
        if (folder_name.empty()) {
            return fail("无法从创建路径取得工程名，请指定具体目录（如 D:/Projects/MyApp）：" + dir_utf8);
        }
        ec.clear();
        fs::create_directories(dir_path, ec);
        if (ec) {
            return fail("无法创建目录：" + dir_utf8 + "（" + ec.message() + "）");
        }
        doc.raw.userInfo.programName = folder_name;
        fs::path manifest_path;
        if (is_mobile_tpl) {
            std::string scaffold_err;
            if (!core::scaffold_mobile_native_project_dir(
                    doc.raw.systemInfo.target, folder_name, dir_path, manifest_path, scaffold_err)) {
                return fail("写入移动原生 e26 工程失败：" + scaffold_err);
            }
        } else {
            core::EzSaveOptions ez_opts;
            std::string save_err;
            fs::path written_manifest;
            if (!core::save_project_as_ez_dir(doc, app.sdk_meta, dir_path, ez_opts, save_err, &written_manifest)) {
                return fail("写入 e26 工程失败：" + save_err);
            }
            manifest_path = !written_manifest.empty()
                ? written_manifest
                : (dir_path / core::utf8_to_fs_path(easy_lang::default_eproj_filename(folder_name)));
        }
        doc.project_format = core::ProjectFormat::EzDir;
        doc.path_utf8 = core::fs_path_to_utf8(manifest_path);
        doc.file_sha256 = ec::platform::sha256_file_hex(doc.path_utf8);
        doc.dirty = false;
        app.trust_registry.trust_project(doc.raw, doc.file_sha256);
        remember_ide_file_dialog_dir(app, ALGUI_FILE_DLG_FOLDER, dir_utf8);
    }
    install_project_doc(app, std::move(doc), /*trusted=*/true, /*open_designer_if_form=*/true);
    if (!app.suppress_mru_persist) {
        core::record_ide_recent_template(app.general_settings, launcher_template_key(kind));
        (void)core::save_ide_general_settings(app.general_settings);
    }
    if (!auto_loaded_names.empty()) {
        std::string joined;
        for (size_t i = 0; i < auto_loaded_names.size(); ++i) {
            if (i > 0) joined += ", ";
            joined += auto_loaded_names[i];
        }
        log_out(app, ALG_CONSOLE_INFO, "已自动加载常用模块: " + joined);
    }
    if (!app.project_doc.path_utf8.empty()) {
        log_out(app, ALG_CONSOLE_INFO,
                std::string("已新建 ") + core::template_kind_title(kind) + " 工程: " + app.project_doc.path_utf8);
        sync_status_and_title(app, ("已创建工程: " + app.project_doc.path_utf8).c_str());
        show_ide_toast(app, "已创建工程", 1);
    } else {
        log_out(app, ALG_CONSOLE_INFO,
                std::string("已新建 ") + core::template_kind_title(kind) + " 工程");
    }
    return true;
}


std::unique_ptr<DialogSession> confirm_project_change(
    IdeApp& app, const char* action_title, std::function<void()> on_proceed, bool show) {
    if (!on_proceed) return nullptr;
    const bool debugging_active =
        app.debug_session.is_active() || app.run_session.is_alive() || app.android_build.active();
    if (debugging_active && show) {
        const std::string title_copy = (action_title && action_title[0]) ? std::string(action_title) : std::string{};
        return open_ide_message_dialog(
            app, "询问", "当前正在调试易程序，请问要中止调试吗？",
            "点击“是”先中止正在运行的调试目标，再继续执行当前操作；点击“否”继续调试。",
            nullptr,
            ALG_MDLG_BUTTON_YES | ALG_MDLG_BUTTON_NO,
            nullptr,
            [&app, title_copy, proceed = std::move(on_proceed)](int32_t btn, bool) mutable {
                if (btn == ALG_MDLG_BUTTON_YES) {
                    defer_ui_task(app, [&app, title_copy, cb = std::move(proceed)]() mutable {
                        stop_running_project(app);
                        (void)confirm_project_change(
                            app, title_copy.empty() ? nullptr : title_copy.c_str(),
                            std::move(cb), true);
                    });
                }
            },
            show);
    }
    commit_active_input(app);
    if (!is_ide_project_dirty(app)) {
        on_proceed();
        return nullptr;
    }
    const std::string proj_label = !app.project_doc.path_utf8.empty()
        ? core::fs_path_to_utf8(core::utf8_to_fs_path(app.project_doc.path_utf8).filename())
        : (app.project_doc.raw.userInfo.programName.empty() ? std::string("未命名工程")
                                                            : app.project_doc.raw.userInfo.programName);
    const std::string title = (action_title && action_title[0]) ? std::string(action_title) : std::string("保存更改");
    const std::string instr = "是否保存对「" + proj_label + "」的更改？";
    const std::string body =
        "当前工程包含尚未保存的源码或窗口设计修改。\n"
        "点击“是”先保存到磁盘再继续；点击“否”放弃修改；点击“取消”留在当前工程。";
    const std::string footer = app.general_settings.save_backup
        ? "提示：覆写已有 .e 文件前会自动保留同名 .bak 备份。"
        : "提示：当前未开启自动 .bak 备份（可在 settings.json 的 compiler.saveBackup 调整）。";
    return open_ide_message_dialog(
        app, title.c_str(), instr.c_str(), body.c_str(), footer.c_str(),
        ALG_MDLG_BUTTON_YES | ALG_MDLG_BUTTON_NO | ALG_MDLG_BUTTON_CANCEL,
        nullptr,
        [&app, proceed = std::move(on_proceed)](int32_t btn, bool) mutable {
            if (btn == ALG_MDLG_BUTTON_YES) {
                defer_ui_task(app, [&app, cb = std::move(proceed)]() mutable {
                    (void)save_current_project(
                        app, false, {},
                        [&app, next = std::move(cb)](bool saved_ok) mutable {
                            if (saved_ok && next) {
                                defer_ui_task(app, std::move(next));
                            }
                        });
                });
            } else if (btn == ALG_MDLG_BUTTON_NO) {
                if (proceed) defer_ui_task(app, std::move(proceed));
            }
        },
        show);
}


void request_exit_ide(IdeApp& app) {
    if (!app.window) return;
    (void)confirm_project_change(app, "退出" OE_IDE, [&app]() {
        if (app.window) alg_window_request_close(app.window);
    });
}


// 工具条保留格内输入焦点，读取整个工程前显式提交未完成的编辑。
void commit_active_input(IdeApp& app) {
    if (app.debug_readonly || app.safe_view_only) return;
    if (app.prop_grid) algui_prop_grid_commit_edit(app.prop_grid);
    if (auto ed = app.active_code_editor()) {
        auto fw = app.window ? alg_window_focused_widget(app.window) : 0;
        if (fw && alg_widget_parent(fw) == ed) alg_widget_set_focus(ed);
    }
}

void request_new_project_page(IdeApp& app) {
    if (app.debug_readonly) return;
    // 无头自检或未启用独立向导时沿用嵌入式起始页，确保既有测试与偏好完全兼容
    if (app.suppress_mru_persist || !app.general_settings.show_start_window) {
        (void)confirm_project_change(app, "新建工程", [&app]() {
            enter_empty_workspace(app, "新建工程：在起始页选择模板与创建路径");
        });
        return;
    }
    (void)confirm_project_change(app, "新建工程", [&app]() {
        const LauncherResult lr = run_ide_launcher(app, LauncherPage::Templates, app.window);
        if (lr.action == LauncherAction::CreateProject) {
            if (create_new_project_in_workspace(app, lr.template_kind, lr.project_name, lr.project_dir)) {
                apply_launcher_mobile_package_override(app.project_doc.path_utf8, lr.mobile_package);
            }
        } else if (lr.action == LauncherAction::OpenProjectFile && !lr.project_path.empty()) {
            request_open_eproject(app, lr.project_path, true);
        } else if (lr.action == LauncherAction::OpenProjectDialog) {
            request_open_eproject_dialog(app);
        }
    });
}

#ifdef _WIN32
// 原生新版（Vista+ Common Item Dialog / IFileOpenDialog）文件/文件夹选择器：
// 现代资源管理器风格，替代 IDE 自绘文件对话框。
static bool native_pick_path_utf8(IdeApp& app, bool pick_folder, const char* title,
                                  const std::string& initial_dir_utf8, std::string& out_utf8) {
    const HRESULT init_hr = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool did_init = SUCCEEDED(init_hr);
    if (FAILED(init_hr) && init_hr != RPC_E_CHANGED_MODE) return false;
    bool ok = false;
    IFileOpenDialog* dlg = nullptr;
    HRESULT hr = ::CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(&dlg));
    if (SUCCEEDED(hr) && dlg) {
        DWORD opts = 0;
        if (SUCCEEDED(dlg->GetOptions(&opts))) {
            opts |= FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST;
            if (pick_folder) opts |= FOS_PICKFOLDERS;
            else opts |= FOS_FILEMUSTEXIST;
            dlg->SetOptions(opts);
        }
        if (title && title[0]) {
            const std::wstring wt = core::utf8_to_fs_path(title).wstring();
            dlg->SetTitle(wt.c_str());
        }
        if (!pick_folder) {
            COMDLG_FILTERSPEC types[] = {
                {L"易镜工程 (*.eproj;*.e)", L"*.eproj;*.e"},
                {L"易镜 e26 工程 (*.eproj)", L"*.eproj"},
                {L"旧版二进制工程 (*.e)", L"*.e"},
                {L"所有文件 (*.*)", L"*.*"},
            };
            dlg->SetFileTypes(static_cast<UINT>(sizeof(types) / sizeof(types[0])), types);
            dlg->SetFileTypeIndex(1);
        }
        if (!initial_dir_utf8.empty()) {
            const std::wstring wdir = core::utf8_to_fs_path(initial_dir_utf8).wstring();
            IShellItem* folder = nullptr;
            if (SUCCEEDED(::SHCreateItemFromParsingName(wdir.c_str(), nullptr, IID_PPV_ARGS(&folder))) && folder) {
                dlg->SetFolder(folder);
                folder->Release();
            }
        }
        HWND owner = app.window ? static_cast<HWND>(alg_window_native_handle(app.window)) : nullptr;
        if (SUCCEEDED(dlg->Show(owner))) {
            IShellItem* item = nullptr;
            if (SUCCEEDED(dlg->GetResult(&item)) && item) {
                PWSTR psz = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &psz)) && psz) {
                    out_utf8 = core::fs_path_to_utf8(std::filesystem::path(psz));
                    ::CoTaskMemFree(psz);
                    ok = !out_utf8.empty();
                }
                item->Release();
            }
        }
        dlg->Release();
    }
    if (did_init) ::CoUninitialize();
    return ok;
}
#endif

bool pick_native_project_file(IdeApp& app, std::string& out_path_utf8) {
#ifdef _WIN32
    const std::string init_dir = resolve_ide_file_dialog_dir(app, ALGUI_FILE_DLG_OPEN, nullptr);
    if (!native_pick_path_utf8(app, false, "打开工程", init_dir, out_path_utf8)) return false;
    remember_ide_file_dialog_dir(app, ALGUI_FILE_DLG_OPEN, out_path_utf8);
    return true;
#else
    (void)app; (void)out_path_utf8;
    return false;
#endif
}

bool pick_native_folder(IdeApp& app, const char* title, std::string& out_dir_utf8) {
#ifdef _WIN32
    const std::string init_dir = resolve_ide_file_dialog_dir(
        app, ALGUI_FILE_DLG_FOLDER, out_dir_utf8.empty() ? nullptr : out_dir_utf8.c_str());
    if (!native_pick_path_utf8(app, true, title ? title : "选择文件夹", init_dir, out_dir_utf8)) return false;
    remember_ide_file_dialog_dir(app, ALGUI_FILE_DLG_FOLDER, out_dir_utf8);
    return true;
#else
    (void)app; (void)title; (void)out_dir_utf8;
    return false;
#endif
}

void request_open_eproject_dialog_confirmed(IdeApp& app) {
#ifdef _WIN32
    std::string picked;
    if (!pick_native_project_file(app, picked)) return;
    defer_ui_task(app, [&app, picked]() {
        request_open_eproject(app, picked, true);
    });
#else
    open_ide_file_dialog(
        app, ALGUI_FILE_DLG_OPEN, "打开易镜工程 (*.eproj) 或升级导入旧版 .e",
        "易镜工程 (*.eproj;*.e)|*.eproj;*.e|易镜 e26 工程 (*.eproj)|*.eproj|旧版二进制工程升级导入 (*.e)|*.e|所有文件 (*.*)|*.*",
        [&app](const std::string& p) {
            defer_ui_task(app, [&app, p]() {
                request_open_eproject(app, p, true);
            });
        },
        true);
#endif
}


void request_open_eproject_dialog(IdeApp& app) {
    if (app.debug_readonly) return;
    // 当前工程有未保存修改时，点击“打开”先询问是否保存，确认后弹出系统原生文件选择框
    (void)confirm_project_change(app, "打开工程", [&app]() {
        defer_ui_task(app, [&app]() { request_open_eproject_dialog_confirmed(app); });
    });
}


void handle_ide_dropped_files(IdeApp& app, const char* const* paths_utf8, int32_t count) {
    if (!paths_utf8 || count <= 0) return;
    if (app.debug_readonly) {
        show_ide_toast(app, "调试只读状态下暂不支持拖放导入。", 1);
        return;
    }
    namespace fs = std::filesystem;
    auto lower_ext = [](const fs::path& p) {
        std::string ext = core::fs_path_to_utf8(p.extension());
        for (char& ch : ext) {
            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        }
        return ext;
    };

    std::string project_to_open;
    std::vector<std::string> ec_files;
    std::vector<std::string> asset_files;

    for (int32_t i = 0; i < count; ++i) {
        if (!paths_utf8[i] || !paths_utf8[i][0]) continue;
        const std::string raw(paths_utf8[i]);
        const fs::path p = core::utf8_to_fs_path(raw);
        std::error_code ec;
        if (fs::is_directory(p, ec)) {
            if (project_to_open.empty()) {
                for (const auto& ent : fs::directory_iterator(p, ec)) {
                    if (ec) break;
                    if (!ent.is_regular_file(ec)) continue;
                    if (lower_ext(ent.path()) == ".eproj") {
                        project_to_open = core::fs_path_to_utf8(ent.path());
                        break;
                    }
                }
            }
            if (project_to_open.empty()) asset_files.push_back(raw);
            continue;
        }
        const std::string ext = lower_ext(p);
        if (ext == ".e" || ext == ".eproj" || ext == ".ez") {
            if (project_to_open.empty()) project_to_open = raw;
        } else if (ext == ".ec") {
            ec_files.push_back(raw);
        } else {
            asset_files.push_back(raw);
        }
    }

    if (!project_to_open.empty()) {
        (void)confirm_project_change(app, "打开拖放的工程", [&app, project_to_open]() {
            defer_ui_task(app, [&app, project_to_open]() {
                request_open_eproject(app, project_to_open, true);
            });
        });
        return;
    }

    if (!ec_files.empty()) {
        if (!app.has_loaded_project) {
            show_ide_toast(app, "请先打开或新建一个工程，再拖放引用 .ec 模块。", 1);
            return;
        }
        auto queue = std::make_shared<std::vector<std::string>>(std::move(ec_files));
        auto idx = std::make_shared<size_t>(0);
        auto step = std::make_shared<std::function<void()>>();
        *step = [&app, queue, idx, step]() {
            if (*idx >= queue->size()) return;
            const std::string cur = (*queue)[(*idx)++];
            reference_ec_module_interactive(app, cur, app.window, [step](bool) {
                (*step)();
            });
        };
        (*step)();
        return;
    }

    if (!asset_files.empty()) {
        if (!app.has_loaded_project) {
            show_ide_toast(app, "请先打开或新建一个工程，再拖放导入资源文件。", 1);
            return;
        }
        const auto plan = core::plan_batch_resource_import(app.project_doc.raw, asset_files, {}, false);
        if (plan.empty()) {
            show_ide_toast(app, "未找到可导入的资源文件。", 1);
            return;
        }
        core::BatchResourceImportSummary summary;
        if (core::execute_batch_resource_import(app.project_doc.raw, plan, summary)) {
            app.project_doc.dirty = true;
            populate_program_tree(app);
            reload_open_resources_tab(app);
            reload_open_constants_tab(app);
            const int32_t total = summary.pictures_added + summary.sounds_added + summary.constants_added;
            const std::string msg = "导入成功：资源 " + std::to_string(total) + " 项";
            log_out(app, ALG_CONSOLE_INFO, msg);
            sync_status_and_title(app, msg.c_str());
            show_ide_toast(app, msg);
        } else {
            const std::string err = summary.errors.empty() ? "导入失败" : summary.errors.front();
            show_ide_toast(app, "拖放导入资源失败: " + err, 2);
        }
    }
}


void request_open_ez_project_dir_dialog(IdeApp& app) {
    if (app.debug_readonly) return;
    (void)confirm_project_change(app, "打开 e26 工程目录", [&app]() {
#ifdef _WIN32
        std::string dir_path;
        if (!pick_native_folder(app, "选择 e26 工程目录 (含 *.eproj)", dir_path) || dir_path.empty()) return;
        defer_ui_task(app, [&app, dir_path]() {
            request_open_eproject(app, dir_path, true);
        });
#else
        open_ide_file_dialog(
            app, ALGUI_FILE_DLG_FOLDER, "选择 e26 工程目录 (含 *.eproj)", nullptr,
            [&app](const std::string& dir_path) {
                if (dir_path.empty()) return;
                defer_ui_task(app, [&app, dir_path]() {
                    request_open_eproject(app, dir_path, true);
                });
            },
            true);
#endif
    });
}


void request_export_ez_project_dialog(IdeApp& app) {
    if (app.debug_readonly) return;
    if (!ensure_project_doc_ready(app)) {
        show_ide_toast(app, "请先新建或打开工程后再导出。", 1);
        return;
    }
    open_ide_file_dialog(
        app, ALGUI_FILE_DLG_FOLDER, "导出为 e26 工程 (*.eproj) — 选择目标目录", nullptr,
        [&app](const std::string& dir_path) {
            if (dir_path.empty()) return;
            const auto out_dir = core::utf8_to_fs_path(dir_path);
            std::string proj_name = app.project_doc.raw.userInfo.programName;
            if (proj_name.empty() || proj_name == "新建程序") {
                if (!app.project_doc.path_utf8.empty()) {
                    const auto cur = core::utf8_to_fs_path(app.project_doc.path_utf8);
                    proj_name = core::fs_path_to_utf8(cur.stem());
                }
            }
            if (proj_name.empty()) {
                auto name_dir = out_dir;
                if (!name_dir.empty() && name_dir.filename().empty()) {
                    name_dir = name_dir.parent_path();
                }
                proj_name = core::fs_path_to_utf8(name_dir.filename());
            }
            const std::string manifest_target = core::fs_path_to_utf8(
                out_dir / core::utf8_to_fs_path(easy_lang::default_eproj_filename(proj_name)));
            defer_ui_task(app, [&app, manifest_target]() {
                (void)save_current_project(app, /*save_as=*/false, manifest_target);
            });
        },
        true);
}


void request_export_legacy_e_dialog(IdeApp& app) {
    if (app.debug_readonly) return;
    if (!ensure_project_doc_ready(app)) {
        show_ide_toast(app, "请先新建或打开工程后再导出。", 1);
        return;
    }
    open_ide_file_dialog(
        app, ALGUI_FILE_DLG_SAVE, "导出为旧版二进制易语言工程 (.e)",
        "旧版二进制工程 (*.e)|*.e|所有文件 (*.*)|*.*",
        [&app](const std::string& chosen) {
            if (chosen.empty()) return;
            std::string path = chosen;
            const std::string ext_low = [&] {
                std::string e = core::fs_path_to_utf8(core::utf8_to_fs_path(path).extension());
                for (char& c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                return e;
            }();
            if (ext_low != ".e") path += ".e";
            defer_ui_task(app, [&app, path]() {
                (void)save_current_project(app, /*save_as=*/false, path);
            });
        },
        true, 0, nullptr, "e");
}


static void reveal_output_pane(IdeApp& app) {
    if (app.dock && app.slot_output) {
        algui::DockPane(app.dock).set_pane_visible(app.slot_output, true).select(app.slot_output);
    }
}

static void open_upgrade_fallback_readonly(IdeApp& app, std::shared_ptr<core::IdeProjectDoc> fb, const char* status) {
    if (!fb || !fb->loaded) return;
    log_out(app, ALG_CONSOLE_WARN, "自动升级未完成，已按只读安全查看模式打开原工程；详细信息见输出栏。");
    sync_status_and_title(app, status ? status : "自动升级未完成，已只读打开原工程");
    install_project_doc(app, std::move(*fb), /*trusted=*/false, false);
    reveal_output_pane(app);
}

static std::filesystem::path upgrade_cache_base_dir() {
    namespace fs = std::filesystem;
#ifdef _WIN32
    const std::string base = ec::platform::env_get("LOCALAPPDATA");
    if (!base.empty()) return core::utf8_to_fs_path(base) / "OpenEasy" / "upgrade-cache";
#else
    const std::string xdg = ec::platform::env_get("XDG_CACHE_HOME");
    if (!xdg.empty()) return core::utf8_to_fs_path(xdg) / "OpenEasy" / "upgrade-cache";
    const std::string home = ec::platform::env_get("HOME");
    if (!home.empty()) return core::utf8_to_fs_path(home) / ".cache" / "OpenEasy" / "upgrade-cache";
#endif
    return {};
}

#ifdef _WIN32
static core::MigrationDiagnosticSummary load_migration_diagnostic(const IdeApp::MigrationResult& result) {
    auto parsed = core::parse_migration_diagnostic(result.diagnostic);
    if (!parsed.parsed_json && !result.report.empty()) {
        std::error_code ec;
        const auto rp = core::utf8_to_fs_path(result.report);
        if (std::filesystem::is_regular_file(rp, ec) && !ec) {
            std::ifstream ifs(rp, std::ios::binary);
            if (ifs) {
                std::string file_json((std::istreambuf_iterator<char>(ifs)),
                                      std::istreambuf_iterator<char>());
                auto from_file = core::parse_migration_diagnostic(file_json);
                if (from_file.parsed_json) return from_file;
            }
        }
    }
    return parsed;
}

static void ALG_CALL poll_project_migration(alg_engine engine, alg_timer id, void* context) {
    auto& app = *static_cast<IdeApp*>(context);
    if (!app.migration.valid()) {
        alg_timer_cancel(engine, id);
        return;
    }
    if (app.migration.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    alg_timer_cancel(engine, id);
    auto result = app.migration.get();
    const auto diag = load_migration_diagnostic(result);
    if (result.code != 0 && result.code != 2) {
        log_out(app, ALG_CONSOLE_ERROR, diag.summary_line);
        if (!diag.top_error.empty()) {
            log_out(app, ALG_CONSOLE_ERROR, "错误详情：" + diag.top_error);
        }
        constexpr size_t kMaxLoggedIssues = 50u;
        for (size_t i = 0; i < diag.issues.size() && i < kMaxLoggedIssues; ++i) {
            const auto& iss = diag.issues[i];
            const auto lvl = (iss.severity == "warning" || iss.severity == "repair")
                ? ALG_CONSOLE_WARN : ALG_CONSOLE_ERROR;
            log_out(app, lvl, "  " + iss.display_line);
        }
        if (diag.issues.size() > kMaxLoggedIssues) {
            log_out(app, ALG_CONSOLE_WARN,
                    "  ... 另有 " + std::to_string(diag.issues.size() - kMaxLoggedIssues) +
                    " 项问题，请查看完整转换报告。");
        }
        if (!diag.parsed_json && diag.plain_lines.size() > 1u) {
            for (size_t i = 1; i < diag.plain_lines.size() && i < 20u; ++i) {
                log_out(app, ALG_CONSOLE_ERROR, "  " + diag.plain_lines[i]);
            }
        }
        std::error_code ec;
        if (!result.report.empty() && std::filesystem::is_regular_file(core::utf8_to_fs_path(result.report), ec) && !ec) {
            log_out(app, ALG_CONSOLE_INFO, "工程转换报告：" + result.report);
        }
        reveal_output_pane(app);
        sync_status_and_title(app, "工程转换未完成，请查看输出");
        auto fb = std::move(app.migration_fallback_doc);
        app.migration_fallback_doc.reset();
        if (fb && fb->loaded) {
            open_upgrade_fallback_readonly(app, std::move(fb), "自动升级旧版 .e 未完成，已只读打开原工程（详见输出）");
        }
        return;
    }
    const bool repair = result.code == 2;
    log_out(app, repair ? ALG_CONSOLE_WARN : ALG_CONSOLE_INFO, "工程转换报告：" + result.report);
    if (!diag.issues.empty()) {
        constexpr size_t kMaxRepairIssues = 20u;
        for (size_t i = 0; i < diag.issues.size() && i < kMaxRepairIssues; ++i) {
            log_out(app, ALG_CONSOLE_WARN, "  " + diag.issues[i].display_line);
        }
        if (diag.issues.size() > kMaxRepairIssues) {
            log_out(app, ALG_CONSOLE_WARN,
                    "  ... 另有 " + std::to_string(diag.issues.size() - kMaxRepairIssues) +
                    (repair ? " 项待修复项，详见报告。" : " 项提示，详见报告。"));
        }
    }
    sync_status_and_title(app, repair ? "已生成待修复 e26 文本工程，正在打开…" : "已升级为 e26 文本工程，正在打开…");
    log_out(app, repair ? ALG_CONSOLE_WARN : ALG_CONSOLE_INFO,
            repair ? "旧版工程转换完成（部分引用需要修复），正在自动打开 e26 工程：" + result.output
                   : "旧版工程已自动升级为 e26 文本工程，正在自动打开：" + result.output);
    app.migration_fallback_doc.reset();
#ifdef _WIN32
    reveal_output_pane(app);
#endif
    defer_ui_task(app, [&app, output = result.output]() {
        request_open_eproject(app, output, /*prompt_trust=*/false);
    });
}

static void offer_ert_migration(IdeApp& app, std::shared_ptr<core::IdeProjectDoc> doc) {
    namespace fs = std::filesystem;
    if (app.migration.valid()) {
        sync_status_and_title(app, "已有工程正在转换");
        return;
    }
    if (!doc || !doc->source_password.empty() || doc->file_sha256.empty()) {
        log_out(app, ALG_CONSOLE_ERROR, "无法自动升级旧版工程：需要未加密且可校验的源文件。");
        if (doc) open_upgrade_fallback_readonly(app, std::move(doc), "自动升级条件不满足，已只读打开原工程");
        else {
#ifdef _WIN32
            reveal_output_pane(app);
#endif
        }
        return;
    }
    const auto root = core::utf8_to_fs_path(ec::platform::executable_dir());
    const auto tool = root / "easy_migrate.exe";
    const auto override_dir = ec::platform::env_get("EASYCORE_LEGACY_LIB_DIR");
    const auto legacy = override_dir.empty() ? root / "ToBeDel" : core::utf8_to_fs_path(override_dir);
    fs::path target = core::utf8_to_fs_path(app.fne_host.lib_dir_utf8());
    if (!edk::pkg::has_core_ert(target, "win32")) {
        target = core::utf8_to_fs_path(app.fne_host.core().path_utf8).parent_path();
    }
    std::error_code ec;
    if (!fs::is_regular_file(tool, ec) || !fs::is_regular_file(legacy / "krnln.fne", ec) ||
        !edk::pkg::has_core_ert(target, "win32")) {
        log_out(app, ALG_CONSOLE_ERROR,
                "自动升级旧版 .e 需要 easy_migrate.exe、旧库目录中的 krnln.fne 和独立的 ert.fne。旧库目录：" +
                core::fs_path_to_utf8(legacy));
        open_upgrade_fallback_readonly(app, std::move(doc), "缺少旧版升级工具，已只读打开原工程");
        return;
    }
    const std::string source = doc->path_utf8;
    const fs::path input = core::utf8_to_fs_path(source);
    const std::string stem = core::fs_path_to_utf8(input.stem());
    const fs::path base_dir = input.parent_path();
    const fs::path primary_eproj = base_dir / core::utf8_to_fs_path(stem + ".eproj");

    auto pick_fallback_eproj = [&]() -> fs::path {
        fs::path cand = base_dir / core::utf8_to_fs_path(stem + "_e26.eproj");
        for (int suffix = 2; suffix < 100; ++suffix) {
            std::error_code fec;
            const std::string cstem = core::fs_path_to_utf8(cand.stem());
            const fs::path csrc = base_dir / core::utf8_to_fs_path(cstem + ".src");
            const fs::path crep = core::utf8_to_fs_path(core::fs_path_to_utf8(cand) + ".migration.json");
            if (!fs::exists(cand, fec) && !fs::exists(csrc, fec) && !fs::exists(crep, fec)) {
                break;
            }
            cand = base_dir / core::utf8_to_fs_path(stem + "_e26_" + std::to_string(suffix) + ".eproj");
        }
        return cand;
    };

    auto launch_migration = [&app, tool, source, hash = doc->file_sha256, legacy, target, doc](
                                const fs::path& dest_eproj_path) {
        if (app.migration.valid()) return;
        std::error_code lec;
        const std::string dest_eproj = core::fs_path_to_utf8(dest_eproj_path);
        const std::string report = dest_eproj + ".migration.json";
        if (fs::exists(dest_eproj_path, lec) || fs::exists(core::utf8_to_fs_path(report), lec)) {
            log_out(app, ALG_CONSOLE_WARN,
                    "目标 .eproj 工程或转换报告已存在，无法自动覆盖：" + dest_eproj);
            open_upgrade_fallback_readonly(app, doc, "目标文件冲突，已只读打开原工程");
            return;
        }
        const auto timer = alg_timer_start(app.engine, 150, 150, poll_project_migration, &app);
        if (!timer) {
            log_out(app, ALG_CONSOLE_ERROR, "无法启动工程转换任务");
            open_upgrade_fallback_readonly(app, doc, "无法启动升级任务，已只读打开原工程");
            return;
        }
        app.migration_fallback_doc = doc;
        app.migration = std::async(std::launch::async, [=] {
            IdeApp::MigrationResult result{dest_eproj, report, {}};
            if (ec::platform::sha256_file_hex(source) != hash) {
                result.diagnostic = "原文件已变化，请重新打开。";
                return result;
            }
            constexpr size_t kMaxCaptureBytes = 8u * 1024u * 1024u;
            const bool started = ec::platform::run_process_capture(core::fs_path_to_utf8(tool),
                {"to-ez", source, "--legacy-dir", core::fs_path_to_utf8(legacy),
                 "--target-dir", core::fs_path_to_utf8(target), "--out", dest_eproj, "--report", report},
                core::fs_path_to_utf8(tool.parent_path()), [&](const std::string& line) {
                    if (result.diagnostic.size() < kMaxCaptureBytes) {
                        result.diagnostic += line;
                        result.diagnostic.push_back(0x0A);
                    }
                }, result.code);
            if (!started) {
                result.code = -1;
                result.diagnostic = "无法启动 easy_migrate.exe";
            }
            return result;
        });
        log_out(app, ALG_CONSOLE_INFO, "正在自动迁移旧版 .e 工程，目标：" + dest_eproj);
        sync_status_and_title(app, "正在自动升级旧版 .e 工程并打开…");
    };

    fs::path dest_eproj_path = primary_eproj;
    const fs::path primary_report = core::utf8_to_fs_path(core::fs_path_to_utf8(primary_eproj) + ".migration.json");
    if (fs::is_regular_file(primary_eproj, ec) && !ec) {
        const std::string existing_utf8 = core::fs_path_to_utf8(primary_eproj);
        std::error_code tec;
        const auto t_src = fs::last_write_time(input, tec);
        const auto t_ep = fs::last_write_time(primary_eproj, tec);
        if (!tec && t_ep >= t_src) {
            log_out(app, ALG_CONSOLE_INFO,
                    "检测到同名 e26 工程且不比原 .e 旧，直接打开已有工程：" + existing_utf8);
            sync_status_and_title(app, "已自动打开同名 e26 工程");
            defer_ui_task(app, [&app, existing_utf8]() {
                request_open_eproject(app, existing_utf8, /*prompt_trust=*/false);
            });
            return;
        }
        dest_eproj_path = pick_fallback_eproj();
        log_out(app, ALG_CONSOLE_INFO,
                "同名 e26 工程早于原 .e，将自动迁移到新工程文件：" + core::fs_path_to_utf8(dest_eproj_path));
    } else if (fs::exists(primary_report, ec)) {
        dest_eproj_path = pick_fallback_eproj();
    }
    log_out(app, ALG_CONSOLE_INFO,
            "检测到旧版核心 .e 工程，正在自动升级为 ERT + e26 工程；目标：" +
            core::fs_path_to_utf8(dest_eproj_path) + "（原 .e 文件保持不变）");
    if (doc->source_charset == eobjparse::text::Charset::Gbk) {
        log_out(app, ALG_CONSOLE_INFO, "检测到旧版 GBK 编码，升级时将自动转换为 UTF-8 纯文本。");
    }
#ifdef _WIN32
    reveal_output_pane(app);
#endif
    launch_migration(dest_eproj_path);
}

static void ALG_CALL poll_module_migration(alg_engine engine, alg_timer id, void* context) {
    auto& app = *static_cast<IdeApp*>(context);
    if (!app.module_migration.valid()) {
        alg_timer_cancel(engine, id);
        return;
    }
    if (app.module_migration.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    alg_timer_cancel(engine, id);
    auto batch = app.module_migration.get();
    auto on_done = std::move(app.module_migration_on_done);
    app.module_migration_on_done = {};

    size_t ok_count = 0;
    size_t fail_count = 0;
    for (const auto& item : batch.items) {
        if (item.reused_existing || item.code == 0 || item.code == 2) {
            std::string upd_err;
            if (core::update_upgraded_module_reference(
                    app.project_doc.raw, item.mod_index, item.output_path, app.project_doc.path_utf8, upd_err)) {
                app.project_doc.dirty = true;
                app.ec_status_cache.erase(item.source_path);
                app.ec_status_cache.erase(item.output_path);
                ++ok_count;
                if (item.reused_existing) {
                    log_out(app, ALG_CONSOLE_INFO, "已复用现有 ERT 兼容易模块并更新引用：" + item.output_path);
                } else {
                    const bool repair = (item.code == 2);
                    IdeApp::MigrationResult mr{item.output_path, item.report_path, item.diagnostic, item.code};
                    const auto diag = load_migration_diagnostic(mr);
                    const bool has_warnings = !diag.issues.empty();
                    log_out(app, (repair || has_warnings) ? ALG_CONSOLE_WARN : ALG_CONSOLE_INFO,
                            std::string(repair ? "旧版易模块已升级（含待修复项）并更新引用：" : "旧版易模块升级完成并更新引用：") +
                            item.output_path);
                    for (size_t k = 0; k < diag.issues.size() && k < 20u; ++k) {
                        log_out(app, ALG_CONSOLE_WARN, "  " + diag.issues[k].display_line);
                    }
                    if (has_warnings) {
                        reveal_output_pane(app);
                    }
                    if (!item.report_path.empty()) {
                        log_out(app, ALG_CONSOLE_INFO, "模块转换报告：" + item.report_path);
                    }
                }
            } else {
                ++fail_count;
                log_out(app, ALG_CONSOLE_ERROR, "更新易模块引用失败：" + upd_err);
            }
        } else {
            ++fail_count;
            IdeApp::MigrationResult mr{item.output_path, item.report_path, item.diagnostic, item.code};
            const auto diag = load_migration_diagnostic(mr);
            log_out(app, ALG_CONSOLE_ERROR, "易模块升级失败 (" + item.source_path + ")：" + diag.summary_line);
            if (!diag.top_error.empty()) {
                log_out(app, ALG_CONSOLE_ERROR, "错误详情：" + diag.top_error);
            }
            constexpr size_t kMaxLoggedIssues = 30u;
            for (size_t k = 0; k < diag.issues.size() && k < kMaxLoggedIssues; ++k) {
                const auto& iss = diag.issues[k];
                const auto lvl = (iss.severity == "warning" || iss.severity == "repair")
                    ? ALG_CONSOLE_WARN : ALG_CONSOLE_ERROR;
                log_out(app, lvl, "  " + iss.display_line);
            }
            if (!diag.parsed_json && diag.plain_lines.size() > 1u) {
                for (size_t k = 1; k < diag.plain_lines.size() && k < 15u; ++k) {
                    log_out(app, ALG_CONSOLE_ERROR, "  " + diag.plain_lines[k]);
                }
            }
            if (!item.report_path.empty()) {
                log_out(app, ALG_CONSOLE_INFO, "模块转换报告：" + item.report_path);
            }
        }
    }

    if (ok_count > 0) {
        populate_program_tree(app);
    }
    if (fail_count > 0) {
        reveal_output_pane(app);
        sync_status_and_title(app, ("旧版易模块升级完成 " + std::to_string(ok_count) +
                                    " 个，失败 " + std::to_string(fail_count) + " 个（详见输出）").c_str());
    } else if (ok_count > 0) {
        sync_status_and_title(app, ("已自动升级 " + std::to_string(ok_count) +
                                    " 个旧版易模块为 ERT 兼容模块并更新引用").c_str());
    }
    if (on_done) on_done();
}
#endif

void offer_legacy_ec_migration(IdeApp& app,
                               std::vector<size_t> mod_indices,
                               alg_window owner_win,
                               std::function<void()> on_done) {
    if (mod_indices.empty() || !app.has_loaded_project) return;
#ifndef _WIN32
    (void)owner_win;
    (void)on_done;
    log_out(app, ALG_CONSOLE_WARN, "请先在 Windows 下使用 easy_migrate 工具升级旧版易模块。");
    return;
#else
    namespace fs = std::filesystem;
    if (app.module_migration.valid()) {
        sync_status_and_title(app, "已有易模块正在升级");
        return;
    }

    struct PlanItem {
        size_t      mod_index = 0;
        std::string display_name;
        std::string source_path;
        std::string output_path;
        std::string report_path;
        std::string source_hash;
    };
    const auto root = core::utf8_to_fs_path(ec::platform::executable_dir());
    const auto tool = root / "easy_migrate.exe";
    auto derive_legacy_ec_from_ert = [](const std::string& p) -> std::string {
        if (p.size() <= 7u) return {};
        std::string tail = p.substr(p.size() - 7u);
        for (char& c : tail) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (tail != ".ert.ec") return {};
        return p.substr(0, p.size() - 7u) + ".ec";
    };

    std::vector<PlanItem> plan;
    const auto& mods = app.project_doc.raw.moduleRecords.modules;
    for (size_t mi : mod_indices) {
        if (mi >= mods.size()) continue;
        const auto& m = mods[mi];
        const std::string resolved = core::resolve_module_reference_path_cached(
            m.path, app.project_doc.path_utf8, app.general_settings.module_dirs);
        if (resolved.empty()) continue;
        const std::string pw = core::lookup_module_password(app.project_doc, m.path, m.name);
        core::EcModuleSummary sum;
        std::string err;
        if (!core::inspect_ec_module_file(resolved, pw, sum, err)) continue;
        if (sum.is_legacy_unencrypted()) {
            PlanItem it;
            it.mod_index = mi;
            it.display_name = core::fs_path_to_utf8(core::utf8_to_fs_path(resolved).filename());
            it.source_path = resolved;
            it.output_path = core::derive_ert_module_output_path(resolved);
            it.report_path = it.output_path + ".migration.json";
            it.source_hash = ec::platform::sha256_file_hex(resolved);
            plan.push_back(std::move(it));
        } else if (sum.loaded && sum.runtime_kind == core::EcRuntimeKind::Ert && sum.has_pending_statements) {
            const std::string legacy_src = derive_legacy_ec_from_ert(resolved);
            if (legacy_src.empty()) continue;
            std::error_code tec, oec, sec;
            const auto out_p = core::utf8_to_fs_path(resolved);
            const auto src_p = core::utf8_to_fs_path(legacy_src);
            if (!fs::is_regular_file(src_p, sec) || sec) continue;
            const auto tool_t = fs::last_write_time(tool, tec);
            const auto out_t = fs::last_write_time(out_p, oec);
            if (tec || oec || !(tool_t > out_t)) continue;
            core::EcModuleSummary src_sum;
            std::string src_err;
            if (!core::inspect_ec_module_file(legacy_src, pw, src_sum, src_err) ||
                !src_sum.is_legacy_unencrypted()) {
                continue;
            }
            PlanItem it;
            it.mod_index = mi;
            it.display_name = core::fs_path_to_utf8(src_p.filename());
            it.source_path = legacy_src;
            it.output_path = resolved;
            it.report_path = it.output_path + ".migration.json";
            it.source_hash = ec::platform::sha256_file_hex(legacy_src);
            plan.push_back(std::move(it));
        }
    }
    if (plan.empty()) return;

    const auto override_dir = ec::platform::env_get("EASYCORE_LEGACY_LIB_DIR");
    const auto legacy = override_dir.empty() ? root / "ToBeDel" : core::utf8_to_fs_path(override_dir);
    fs::path target = core::utf8_to_fs_path(app.fne_host.lib_dir_utf8());
    if (!edk::pkg::has_core_ert(target, "win32")) {
        target = core::utf8_to_fs_path(app.fne_host.core().path_utf8).parent_path();
    }
    std::error_code ec;
    if (!fs::is_regular_file(tool, ec) || !fs::is_regular_file(legacy / "krnln.fne", ec) ||
        !edk::pkg::has_core_ert(target, "win32")) {
        log_out(app, ALG_CONSOLE_ERROR,
                "升级旧版易模块需要 easy_migrate.exe、旧库目录中的 krnln.fne 和独立的 ert.fne。旧库目录：" +
                core::fs_path_to_utf8(legacy));
        reveal_output_pane(app);
        return;
    }

    log_out(app, ALG_CONSOLE_INFO,
            "检测到 " + std::to_string(plan.size()) + " 个旧版易模块，正在自动升级为 ERT 兼容模块（保留原 .ec 文件）：");
    for (const auto& p : plan) {
        const auto out_fname = core::fs_path_to_utf8(core::utf8_to_fs_path(p.output_path).filename());
        log_out(app, ALG_CONSOLE_INFO, "  • " + p.display_name + "  ->  " + out_fname);
    }
#ifdef _WIN32
    reveal_output_pane(app);
#endif
    if (app.module_migration.valid()) return;
    const auto timer = alg_timer_start(app.engine, 150, 150, poll_module_migration, &app);
    if (!timer) {
        log_out(app, ALG_CONSOLE_ERROR, "无法启动旧版易模块转换任务");
#ifdef _WIN32
        reveal_output_pane(app);
#endif
        return;
    }
    app.module_migration_on_done = std::move(on_done);
    app.module_migration = std::async(std::launch::async, [tool, legacy, target, plan = std::move(plan)]() {
        IdeApp::ModuleMigrationBatchResult batch;
        batch.items.reserve(plan.size());
        constexpr size_t kMaxCaptureBytes = 8u * 1024u * 1024u;
        for (const auto& p : plan) {
            IdeApp::ModuleMigrationItemResult r;
            r.mod_index = p.mod_index;
            r.source_path = p.source_path;
            r.output_path = p.output_path;
            r.report_path = p.report_path;

            // 若目标 .ert.ec 已存在、有效且未过时（不含迁移器更新前的降级待编译语句），直接复用并更新工程引用
            std::error_code fec;
            const fs::path out_p = core::utf8_to_fs_path(p.output_path);
            if (fs::is_regular_file(out_p, fec) && !fec) {
                core::EcModuleSummary existing_sum;
                std::string existing_err;
                if (core::inspect_ec_module_file(p.output_path, {}, existing_sum, existing_err) &&
                    existing_sum.loaded && existing_sum.runtime_kind == core::EcRuntimeKind::Ert) {
                    bool need_refresh = false;
                    std::error_code tec, oec, sec;
                    const auto out_t = fs::last_write_time(out_p, oec);
                    const auto src_t = fs::last_write_time(core::utf8_to_fs_path(p.source_path), sec);
                    if (!oec && !sec && src_t > out_t) need_refresh = true;
                    if (!need_refresh && existing_sum.has_pending_statements) {
                        const auto tool_t = fs::last_write_time(tool, tec);
                        if (!oec && !tec && tool_t > out_t) need_refresh = true;
                    }
                    if (!need_refresh) {
                        r.code = 0;
                        r.reused_existing = true;
                        batch.items.push_back(std::move(r));
                        continue;
                    }
                }
            }

            if (!p.source_hash.empty() && ec::platform::sha256_file_hex(p.source_path) != p.source_hash) {
                r.code = -1;
                r.diagnostic = "原模块文件已变化，请重新打开工程。";
                batch.items.push_back(std::move(r));
                continue;
            }
            const std::string staged_out = p.output_path + ".staging.ec";
            const std::string staged_report = p.report_path + ".staging.json";
            const fs::path staged_out_p = core::utf8_to_fs_path(staged_out);
            const fs::path staged_rep_p = core::utf8_to_fs_path(staged_report);
            const fs::path final_rep_p = core::utf8_to_fs_path(p.report_path);
            {
                std::error_code rm_ec;
                fs::remove(staged_out_p, rm_ec);
                fs::remove(staged_rep_p, rm_ec);
            }
            const bool started = ec::platform::run_process_capture(
                core::fs_path_to_utf8(tool),
                {"convert", p.source_path, "--legacy-dir", core::fs_path_to_utf8(legacy),
                 "--target-dir", core::fs_path_to_utf8(target),
                 "--out", staged_out, "--report", staged_report},
                core::fs_path_to_utf8(tool.parent_path()),
                [&](const std::string& line) {
                    if (r.diagnostic.size() < kMaxCaptureBytes) {
                        r.diagnostic += line;
                        r.diagnostic.push_back(0x0A);
                    }
                },
                r.code);
            if (!started) {
                r.code = -1;
                r.diagnostic = "无法启动 easy_migrate.exe";
            } else {
                auto replace_staged = [](const fs::path& src, const fs::path& dst) -> bool {
                    std::error_code ec_chk;
                    if (!fs::is_regular_file(src, ec_chk) || ec_chk) return false;
#ifdef _WIN32
                    if (::MoveFileExW(src.c_str(), dst.c_str(),
                                      MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE) {
                        return true;
                    }
#endif
                    std::error_code ec_rm, ec_rn;
                    fs::remove(dst, ec_rm);
                    fs::rename(src, dst, ec_rn);
                    return !ec_rn;
                };
                if (r.code == 0 || r.code == 2) {
                    if (!replace_staged(staged_out_p, out_p)) {
                        r.code = -1;
                        r.diagnostic = "无法写入升级后的易模块文件（可能正被占用）：" + p.output_path;
                    }
                }
                std::error_code rep_ec;
                if (fs::is_regular_file(staged_rep_p, rep_ec) && !rep_ec) {
                    (void)replace_staged(staged_rep_p, final_rep_p);
                }
                std::error_code cl_ec;
                fs::remove(staged_out_p, cl_ec);
                fs::remove(staged_rep_p, cl_ec);
            }
            batch.items.push_back(std::move(r));
        }
        return batch;
    });
    sync_status_and_title(app, "正在自动升级旧版易模块为 ERT 兼容模块…");
    (void)owner_win;
#endif
}

static void expand_binary_e_doc_to_ez_and_open(
    IdeApp& app,
    std::shared_ptr<core::IdeProjectDoc> pending,
    const std::filesystem::path& target_eproj,
    const std::string& source_dir_override = {}) {
    if (!pending) return;
    namespace fs = std::filesystem;
    const std::string orig_e_path = pending->path_utf8;

    std::string enc_err;
    (void)eobjparse::UpgradeProjectToUtf8(pending->raw, &enc_err);
    if (!enc_err.empty()) {
        log_out(app, ALG_CONSOLE_ERROR, "升级 .e 工程编码失败：" + enc_err);
        open_upgrade_fallback_readonly(app, pending, "升级编码失败，已只读打开原工程（详见输出）");
        return;
    }

    // 导出 .ez / .ui.ez 前先按槽位加载原 .e 工程引用的支持库元数据，确保组件类型与命令名无损展开。
    (void)sync_project_library_directory(app, orig_e_path, /*force_rescan=*/true);
    std::vector<MissingLibIssue> export_missing;
    load_project_libraries_for_raw(app, pending->raw, /*trusted=*/true, &export_missing);
    if (app.fne_host.core_loaded() &&
        pending->source_charset == eobjparse::text::Charset::Gbk &&
        !pending->win32_props_converted_from_gbk &&
        !pending->raw.resource.forms.empty()) {
        (void)app.fne_host.convert_project_win32_properties(pending->raw, /*to_gbk=*/false);
        pending->win32_props_converted_from_gbk = true;
    }

    const std::string proj_label = easy_lang::is_eproj_path(target_eproj)
        ? core::fs_path_to_utf8(target_eproj.stem())
        : core::fs_path_to_utf8(target_eproj.filename());
    if (!proj_label.empty() &&
        (pending->raw.userInfo.programName.empty() ||
         pending->raw.userInfo.programName == "新建程序")) {
        pending->raw.userInfo.programName = proj_label;
    }

    core::EzSaveOptions ez_opts;
    ez_opts.source_dir = source_dir_override;
    for (const auto& [slot, summary] : app.fne_host.active_libraries()) {
        const std::string stem = lib_stem_lower(summary.file_name);
        if (!stem.empty()) ez_opts.ide_enabled_libraries.push_back(stem);
    }
    if (const auto* act_cond = pending->raw.compileConditions.ActiveLabel()) {
        ez_opts.active_condition_profile = *act_cond;
    }

    auto attempt_save_ez = [&](const fs::path& dest, const std::string& src_rel, std::string& out_err,
                               fs::path& out_manifest) -> bool {
        core::EzSaveOptions opts = ez_opts;
        opts.source_dir = src_rel;
        return core::save_project_as_ez_dir(*pending, app.sdk_meta, dest, opts, out_err, &out_manifest);
    };

    std::string err;
    fs::path written_manifest;
    fs::path final_target = target_eproj;
    bool saved = attempt_save_ez(target_eproj, source_dir_override, err, written_manifest);
    if (!saved) {
        // 源目录不可写或存在冲突时，自动改写到本地升级缓存目录，仍不弹窗。
        const fs::path cache_base = upgrade_cache_base_dir();
        if (!cache_base.empty()) {
            std::error_code cec;
            const std::string sha16 = pending->file_sha256.empty() ? "unknown" : pending->file_sha256.substr(0, 16);
            fs::path cache_dir = cache_base / core::utf8_to_fs_path(sha16);
            for (int n = 2; fs::exists(cache_dir, cec) && n < 100; ++n) {
                cache_dir = cache_base / core::utf8_to_fs_path(sha16 + "-" + std::to_string(n));
            }
            std::error_code mkec;
            fs::create_directories(cache_dir, mkec);
            if (!mkec) {
                const fs::path cache_dest = cache_dir / target_eproj.filename();
                std::string err2;
                fs::path man2;
                if (attempt_save_ez(cache_dest, {}, err2, man2)) {
                    log_out(app, ALG_CONSOLE_WARN,
                            "原目录无法写入 e26 升级文件（" + err + "），已自动改写到备用目录：" +
                            core::fs_path_to_utf8(cache_dest));
                    saved = true;
                    final_target = cache_dest;
                    written_manifest = man2;
                } else {
                    err += "；备用目录同样失败：" + err2;
                }
            }
        }
    }
    if (!saved) {
        if (app.has_loaded_project && app.project_doc.loaded) {
            (void)sync_project_library_directory(app, app.project_doc.path_utf8, /*force_rescan=*/true);
            load_trusted_project_libraries(app, !app.safe_view_only, nullptr);
        }
        log_out(app, ALG_CONSOLE_ERROR, "升级展开 .e 为 e26 文本工程失败：" + err);
        open_upgrade_fallback_readonly(app, pending, "升级展开失败，已只读打开原工程（详见输出）");
        return;
    }

    const fs::path manifest_path = !written_manifest.empty() ? written_manifest : final_target;
    const std::string manifest_utf8 = core::fs_path_to_utf8(manifest_path);
    const std::string manifest_sha = ec::platform::sha256_file_hex(manifest_utf8);
    app.trust_registry.trust_project(pending->raw, manifest_sha);
    log_out(app, ALG_CONSOLE_INFO,
            "已将旧版 .e 工程自动升级展开为 e26 工程：" + manifest_utf8 +
            "（原 .e 文件完整保留：" + orig_e_path + "）");
    log_out(app, ALG_CONSOLE_INFO, "正在自动打开生成的 e26 工程…");
#ifdef _WIN32
    reveal_output_pane(app);
#endif
    request_open_eproject(app, manifest_utf8, /*prompt_trust=*/false);
}


static void install_or_upgrade_project_proceed(
    IdeApp& app, core::IdeProjectDoc doc, bool trusted, bool confirm_upgrade,
    std::function<void(bool)> on_after_install) {
    if (trusted && doc.raw.program.libraries.empty()) {
        log_out(app, ALG_CONSOLE_ERROR, "工程没有声明核心运行时，请先检查依赖。");
        return;
    }
    if (trusted) {
        using edk::runtime::CoreKind;
        const auto& dependency = doc.raw.program.libraries.front();
        const auto project = edk::runtime::from_guid(dependency.guid);
        if (project != CoreKind::Unknown &&
            !edk::runtime::matches(core::normalize_core_aware_lib_stem(dependency.file), dependency.guid)) {
            log_out(app, ALG_CONSOLE_ERROR, "工程的核心库文件名与 GUID 不匹配，请检查依赖。");
            return;
        }
        if (project != CoreKind::Ert) {
            if (project == CoreKind::Legacy && !core::predates_ert_source(doc.raw.systemInfo)) {
                log_out(app, ALG_CONSOLE_ERROR, "源码版本要求 ERT，但工程仍声明旧核心，请检查工程依赖。");
                return;
            }
#ifdef _WIN32
            if (project == CoreKind::Legacy) {
                offer_ert_migration(app, std::make_shared<core::IdeProjectDoc>(std::move(doc)));
                return;
            }
#endif
            log_out(app, ALG_CONSOLE_ERROR, "请先使用 Windows 转换工具核对旧库身份并升级工程。");
            return;
        }
    }
    if (!confirm_upgrade || !trusted || doc.project_format != core::ProjectFormat::BinaryE) {
        install_project_doc(app, std::move(doc), trusted, false);
        if (on_after_install) on_after_install(trusted);
        return;
    }

    namespace fs = std::filesystem;
    auto pending = std::make_shared<core::IdeProjectDoc>(std::move(doc));
    const fs::path orig_path = core::utf8_to_fs_path(pending->path_utf8);
    const fs::path orig_dir = orig_path.parent_path();
    const std::string orig_stem = core::fs_path_to_utf8(orig_path.stem());
    const fs::path default_eproj = orig_dir / core::utf8_to_fs_path(orig_stem + ".eproj");
    const std::string default_src_rel = orig_stem + ".src";
    std::error_code ec;
    if (fs::is_regular_file(default_eproj, ec) && !ec) {
        const std::string existing_utf8 = core::fs_path_to_utf8(default_eproj);
        std::error_code tec;
        const auto t_src = fs::last_write_time(orig_path, tec);
        const auto t_ep = fs::last_write_time(default_eproj, tec);
        if (!tec && t_ep >= t_src) {
            log_out(app, ALG_CONSOLE_INFO,
                    "检测到同名 e26 工程且不比原 .e 旧，直接打开已有工程（未重新展开 .e）：" + existing_utf8);
            sync_status_and_title(app, "已自动打开同名 e26 工程");
            defer_ui_task(app, [&app, existing_utf8]() {
                request_open_eproject(app, existing_utf8, /*prompt_trust=*/false);
            });
            return;
        }
    }
    auto path_taken = [&](const fs::path& ep) {
        std::error_code cec;
        if (fs::exists(ep, cec) && !cec) return true;
        const std::string stem = core::fs_path_to_utf8(ep.stem());
        const fs::path src_dir = orig_dir / core::utf8_to_fs_path(stem + ".src");
        if (fs::exists(src_dir, cec) && !cec) return true;
        if (fs::exists(core::utf8_to_fs_path(core::fs_path_to_utf8(ep) + ".migration.json"), cec) && !cec) return true;
        return false;
    };
    fs::path target_eproj = default_eproj;
    std::string src_dir_rel = default_src_rel;
    if (path_taken(target_eproj)) {
        for (int suffix = 2; suffix < 100; ++suffix) {
            const fs::path cand = orig_dir / core::utf8_to_fs_path(orig_stem + "_e26_" + std::to_string(suffix) + ".eproj");
            if (!path_taken(cand)) {
                target_eproj = cand;
                src_dir_rel = orig_stem + "_e26_" + std::to_string(suffix) + ".src";
                break;
            }
        }
        if (target_eproj == default_eproj) {
            const fs::path cache_base = upgrade_cache_base_dir();
            if (!cache_base.empty()) {
                const std::string sha16 = pending->file_sha256.empty() ? "unknown" : pending->file_sha256.substr(0, 16);
                const fs::path cache_dir = cache_base / core::utf8_to_fs_path(sha16 + "-" + orig_stem);
                std::error_code mkec;
                fs::create_directories(cache_dir, mkec);
                if (!mkec) {
                    target_eproj = cache_dir / core::utf8_to_fs_path(orig_stem + ".eproj");
                    src_dir_rel.clear();
                }
            }
        }
        log_out(app, ALG_CONSOLE_INFO,
                "同名 e26 工程已存在或早于原 .e，将自动展开到新工程文件：" + core::fs_path_to_utf8(target_eproj));
    } else {
        log_out(app, ALG_CONSOLE_INFO, "检测到旧版二进制 .e 工程，正在自动升级为 e26 工程（原 .e 文件保持不变）");
    }
    log_out(app, ALG_CONSOLE_INFO, "目标工程：" + core::fs_path_to_utf8(target_eproj));
    if (pending->source_charset == eobjparse::text::Charset::Gbk) {
        log_out(app, ALG_CONSOLE_INFO, "检测到旧版 GBK 编码，升级时将自动转换为 UTF-8 纯文本。");
    }
#ifdef _WIN32
    reveal_output_pane(app);
#endif
    sync_status_and_title(app, "正在自动升级为 e26 工程并打开…");
    defer_ui_task(app, [&app, pending, target_eproj, src_dir_rel] {
        expand_binary_e_doc_to_ez_and_open(app, pending, target_eproj, src_dir_rel);
    });
}


void install_or_upgrade_project(IdeApp& app, core::IdeProjectDoc doc, bool trusted,
                                bool confirm_upgrade, std::function<void(bool)> on_after_install) {
    if (trusted) {
        const std::string prev_proj_path = app.has_loaded_project ? app.project_doc.path_utf8 : std::string{};
        auto untrusted = collect_untrusted_project_libraries(app, doc.raw, doc.path_utf8);
        if (!untrusted.empty() && !app.suppress_mru_persist && app.window) {
            auto held = std::make_shared<core::IdeProjectDoc>(std::move(doc));
            ensure_libraries_trusted(
                app, "安全信任确认 — 工程引用了未认证支持库", std::move(untrusted),
                /*allow_safe_view=*/true,
                [&app, held, confirm_upgrade, prev_proj_path, cb = std::move(on_after_install)](int decision) mutable {
                    if (decision == 2) {
                        install_or_upgrade_project_proceed(
                            app, std::move(*held), /*trusted=*/true, confirm_upgrade, std::move(cb));
                    } else if (decision == 1) {
                        log_out(app, ALG_CONSOLE_WARN,
                                "已跳过未信任支持库，按只读安全查看模式打开工程（零未授权 DLL 执行）。");
                        install_project_doc(app, std::move(*held), /*trusted=*/false, false);
                        if (cb) cb(false);
                    } else {
                        (void)sync_project_library_directory(app, prev_proj_path, /*force_rescan=*/false);
                        sync_status_and_title(app, "已取消打开包含未信任支持库的工程");
                    }
                });
            return;
        }
    }
    install_or_upgrade_project_proceed(
        app, std::move(doc), trusted, confirm_upgrade, std::move(on_after_install));
}


void request_open_eproject(IdeApp& app, const std::string& path_utf8, bool prompt_trust,
                           const std::string& password_utf8, int attempt) {
    if (app.debug_readonly) return;
    core::clear_module_reference_path_cache();
    if (core::is_ez_project_path_utf8(path_utf8)) {
        // 冷打开 e26 工程前，按 *.eproj 的目标窗口体系与依赖槽位重建副本 SDK（不加载未授权 DLL），
        // 避免沿用当前工程的 algui/win32 槽位或 ui_kind 造成错槽或组件/第三方支持库类型无法解析。
        if (app.meta_catalog.empty()) {
            refresh_offline_meta_catalog(app);
        }
        const bool safe_view_forced = (attempt == 2);
        const std::string prev_proj_path = app.has_loaded_project ? app.project_doc.path_utf8 : std::string{};
        core::SdkMetadataIndex load_sdk = app.sdk_meta;
        const auto open_path = core::utf8_to_fs_path(path_utf8);
        const auto manifest_path = core::resolve_ez_manifest_path(open_path);
        const std::string manifest_utf8 = core::fs_path_to_utf8(!manifest_path.empty() ? manifest_path : open_path);

        struct PendingMetaLib {
            uint16_t slot = 0;
            std::string raw_stem;
            std::string raw_guid;
        };
        std::vector<PendingMetaLib> all_manifest_libs;
        std::vector<PendingMetaLib> unresolved_meta_libs;
        bool preloaded_trusted_lib = false;

        if (!manifest_path.empty()) {
            easy_lang::EzManifest pre_manifest;
            std::string pre_err;
            if (easy_lang::load_ez_manifest_file(manifest_path, pre_manifest, &pre_err)) {
                auto find_live_sdk_slot = [&](const std::string& raw_stem, const std::string& raw_guid) -> uint16_t {
                    const std::string want_stem = core::normalize_core_aware_lib_stem(raw_stem);
                    for (const auto& [live_slot, info] : app.sdk_meta.library_infos()) {
                        if (live_slot == 0u || !app.sdk_meta.has_live_lib_info(live_slot)) continue;
                        if (!raw_guid.empty() && !info.guid.empty()) {
                            if (edk::runtime::same_id(raw_guid, info.guid)) return live_slot;
                            continue;
                        }
                        if (!want_stem.empty() &&
                            core::normalize_core_aware_lib_stem(info.file_stem) == want_stem) {
                            return live_slot;
                        }
                    }
                    return 0u;
                };

                {
                    auto load_sdk_batch = load_sdk.scoped_batch();
                    load_sdk.clear_extra_libraries();
                    load_sdk.set_ui_kind(core::project_ui_kind(pre_manifest.target));
                    uint16_t slot = 1u;
                    bool has_win32 = false;
                    std::unordered_set<std::string> injected_stems{"ert"};
                    auto inject_meta_stem = [&](const std::string& raw_stem, const std::string& raw_guid) {
                        const std::string stem = core::normalize_core_aware_lib_stem(raw_stem);
                        if (stem == "ert" || (!raw_guid.empty() && edk::runtime::same_id(raw_guid, edk::abi::kErtLibraryGuid))) {
                            return;
                        }
                        if (!stem.empty() && !injected_stems.insert(stem).second) return;
                        if (stem == "win32" || (!raw_guid.empty() && edk::runtime::same_id(raw_guid, edk::abi::kWin32LibraryGuid))) {
                            has_win32 = true;
                        }
                        all_manifest_libs.push_back(PendingMetaLib{slot, raw_stem, raw_guid});
                        const easy_libmeta::LibraryMeta* m = !raw_guid.empty()
                            ? app.meta_catalog.find_by_guid(raw_guid, raw_stem)
                            : nullptr;
                        if (!m && !raw_stem.empty()) m = app.meta_catalog.find_by_stem(raw_stem);
                        if (m) {
                            core::inject_library_meta_into_sdk(load_sdk, slot, *m, eobjparse::text::Charset::Utf8, "x64");
                        } else if (const uint16_t live_slot = find_live_sdk_slot(raw_stem, raw_guid); live_slot != 0u) {
                            (void)load_sdk.copy_library_slot(app.sdk_meta, live_slot, slot, /*rebuild_now=*/false);
                        } else {
                            unresolved_meta_libs.push_back(PendingMetaLib{slot, raw_stem, raw_guid});
                        }
                        ++slot;
                    };
                    for (const auto& lref : pre_manifest.libraries) {
                        inject_meta_stem(lref.stem, lref.guid);
                    }
                    if (!has_win32 &&
                        pre_manifest.target != eobjparse::sections::CompileTarget::UniversalApp &&
                        !eobjparse::sections::IsMobileNativeTarget(pre_manifest.target)) {
                        inject_meta_stem("win32", edk::abi::kWin32LibraryGuid);
                    }
                    // 扫描 .ui.ez 中的 `@使用 <库>` 与 `<库>::<类型>`，即便 *.eproj 未显式列出也能在冷打开时提前载入其离线元数据
                    namespace fs = std::filesystem;
                    std::error_code scan_ec;
                    const fs::path ui_scan_dir = pre_manifest.source_dir.empty()
                        ? manifest_path.parent_path()
                        : (manifest_path.parent_path() / core::utf8_to_fs_path(pre_manifest.source_dir));
                    if (fs::is_directory(ui_scan_dir, scan_ec) && !scan_ec) {
                        for (const auto& ent : fs::recursive_directory_iterator(ui_scan_dir, scan_ec)) {
                            if (scan_ec) break;
                            if (!ent.is_regular_file(scan_ec) || scan_ec) continue;
                            const std::string fn = core::to_lower_ascii(core::fs_path_to_utf8(ent.path().filename()));
                            if (!fn.ends_with(".ui.ez")) continue;
                            std::ifstream uifs(ent.path(), std::ios::binary);
                            std::string line;
                            while (std::getline(uifs, line)) {
                                const std::string_view sv = core::trim_ascii_sv(line);
                                if (sv.starts_with("@使用 ")) {
                                    std::string_view rest = sv.substr(std::string_view("@使用 ").size());
                                    while (!rest.empty()) {
                                        const size_t sep = rest.find_first_of(",; \t");
                                        const std::string_view tok = core::trim_ascii_sv(
                                            sep == std::string_view::npos ? rest : rest.substr(0, sep));
                                        if (!tok.empty()) inject_meta_stem(std::string(tok), {});
                                        if (sep == std::string_view::npos) break;
                                        rest.remove_prefix(sep + 1u);
                                    }
                                } else if (const size_t sep = sv.find("::"); sep != std::string_view::npos && sep > 0u) {
                                    const std::string_view prefix = sv.substr(0, sep);
                                    bool simple_id = true;
                                    for (unsigned char ch : prefix) {
                                        if (!(std::isalnum(ch) || ch == '_' || ch == '-')) {
                                            simple_id = false;
                                            break;
                                        }
                                    }
                                    if (simple_id) inject_meta_stem(std::string(prefix), {});
                                }
                            }
                        }
                    }
                }

                // 若工程引用了不含离线 lib.meta.json 的第三方 .fne（如 e2ee.fne），
                // 在解析 .ez 声明前先走信任确认并预载其元数据到 load_sdk，避免第三方类型回退为整数型（W2005）。
                if (!safe_view_forced && !unresolved_meta_libs.empty()) {
                    eobjparse::Project pre_proj;
                    eobjparse::sections::LibraryDescriptor core_desc;
                    core_desc.file = "ert";
                    core_desc.guid = edk::abi::kErtLibraryGuid;
                    pre_proj.program.libraries.push_back(std::move(core_desc));
                    for (const auto& item : all_manifest_libs) {
                        eobjparse::sections::LibraryDescriptor desc;
                        desc.file = item.raw_stem;
                        desc.guid = item.raw_guid;
                        pre_proj.program.libraries.push_back(std::move(desc));
                    }
                    auto untrusted = collect_untrusted_project_libraries(app, pre_proj, manifest_utf8);
                    if (!untrusted.empty() && prompt_trust && !app.suppress_mru_persist && app.window) {
                        ensure_libraries_trusted(
                            app, "安全信任确认 — 工程引用了未认证支持库", std::move(untrusted),
                            /*allow_safe_view=*/true,
                            [&app, path_utf8, password_utf8, prev_proj_path](int decision) {
                                if (decision == 2) {
                                    request_open_eproject(app, path_utf8, /*prompt_trust=*/false, password_utf8, /*attempt=*/1);
                                } else if (decision == 1) {
                                    request_open_eproject(app, path_utf8, /*prompt_trust=*/false, password_utf8, /*attempt=*/2);
                                } else {
                                    (void)sync_project_library_directory(app, prev_proj_path, /*force_rescan=*/false);
                                    sync_status_and_title(app, "已取消打开包含未信任支持库的工程");
                                }
                            });
                        return;
                    }
                    if (app.fne_host.core_loaded()) {
                        auto load_sdk_batch = load_sdk.scoped_batch();
                        for (const auto& item : unresolved_meta_libs) {
                            const size_t sidx = app.fne_host.find_scanned_index(item.raw_stem, item.raw_guid);
                            if (sidx == static_cast<size_t>(-1)) continue;
                            const auto& sc = app.fne_host.scanned_libraries()[sidx];
                            if (sc.is_com || sc.path_utf8.empty()) continue;
                            std::string sha;
                            const auto trust = library_trust_status(app, sc, &sha);
                            if (!core::is_lib_trust_allowed(trust) || sha.empty()) continue;
                            std::string load_err;
                            if (app.fne_host.load_authorized_library_slot(sidx, item.slot, sha, load_err)) {
                                (void)app.fne_host.populate_library_metadata(
                                    item.slot, load_sdk, eobjparse::text::Charset::Utf8);
                                preloaded_trusted_lib = true;
                            }
                        }
                    }
                }
            }
        }
        core::IdeProjectDoc pending;
        easy_lang::EzWorkspaceState ws;
        std::string err;
        if (!core::load_project_from_ez_dir(
                !manifest_path.empty() ? manifest_path : open_path, load_sdk, pending, &ws, err,
                core::StatementPolicy::PreservePending)) {
            (void)sync_project_library_directory(app, prev_proj_path, /*force_rescan=*/false);
            if (preloaded_trusted_lib && app.has_loaded_project) {
                load_trusted_project_libraries(app, !app.safe_view_only, nullptr);
            }
            log_out(app, ALG_CONSOLE_ERROR, "打开 e26 工程失败: " + err);
            sync_status_and_title(app, ("打开 e26 工程失败: " + err).c_str());
            show_ide_toast(app, "打开 e26 工程失败", 2);
            return;
        }
        if (!err.empty()) {
            log_out(app, ALG_CONSOLE_WARN, "打开 e26 工程存在警告: " + err);
            show_ide_toast(app, "打开工程时存在未解析的组件类型或警告，详见输出面板", 1);
        }
        if (safe_view_forced) {
            const std::string opened_path = pending.path_utf8;
            log_out(app, ALG_CONSOLE_WARN,
                    "已跳过未信任支持库，按只读安全查看模式打开工程（零未授权 DLL 执行）。");
            install_project_doc(app, std::move(pending), /*trusted=*/false, false);
            log_out(app, ALG_CONSOLE_INFO, "已打开 e26 工程: " + opened_path);
            return;
        }
        auto finalize_ez = [&app, ws = std::move(ws)](core::IdeProjectDoc doc) mutable {
            const std::string opened_path = doc.path_utf8;
            install_or_upgrade_project(
                app, std::move(doc), /*trusted=*/true, /*confirm_upgrade=*/false,
                [&app, enabled_libs = std::move(ws.ide_enabled_libraries), opened_path,
                 saved_tabs = std::move(ws.open_tabs), saved_active = std::move(ws.active_tab)](bool loaded_trusted) {
                    if (loaded_trusted && !enabled_libs.empty() && app.fne_host.core_loaded()) {
                        // 恢复 .easy/<stem>.workspace.json 中用户本地勾选的支持库视图（仅放行已通过 SHA-256 校验的库）
                        (void)apply_support_library_selection(
                            app, enabled_libs, /*persist_settings=*/false, /*sync_project=*/false,
                            nullptr, /*persist_cache=*/false);
                    }
                    if (loaded_trusted && !saved_tabs.empty()) {
                        easy_lang::EzWorkspaceState restore_ws;
                        restore_ws.open_tabs = saved_tabs;
                        restore_ws.active_tab = saved_active;
                        restore_ide_workspace_tabs(app, restore_ws);
                    }
                    log_out(app, ALG_CONSOLE_INFO, "已打开 e26 工程: " + opened_path);
                });
        };
        finalize_ez(std::move(pending));
        return;
    }

    core::IdeProjectDoc pending;
    core::LoadProjectInfo load_info;
    std::string err;
    if (!core::load_project_from_file(path_utf8, password_utf8, pending, err, &load_info)) {
        if ((load_info.needs_password || load_info.wrong_password) && prompt_trust) {
            if (attempt >= 3) {
                log_out(app, ALG_CONSOLE_ERROR, "打开加密 .e 失败：密码错误次数已达上限");
                sync_status_and_title(app, "密码错误次数已达上限，已取消打开");
                return;
            }
            const std::string fname = core::fs_path_to_utf8(core::utf8_to_fs_path(path_utf8).filename());
            std::string hint;
            if (load_info.wrong_password) {
                hint = "密码不正确，请重新输入（剩余尝试 " + std::to_string(3 - attempt) + " 次）：\n" + fname;
            } else {
                hint = "文件「" + fname + "」已加密（WTLE 保护），请输入访问密码解锁打开。";
            }
            if (!load_info.password_hint.empty()) {
                hint += "\n作者提示：" + load_info.password_hint;
            }
            open_password_input_dialog(
                app, true, nullptr, hint,
                [&app, path_utf8, prompt_trust, attempt](const std::string& pw, bool) {
                    if (pw.empty()) {
                        sync_status_and_title(app, "未输入密码，已取消打开加密工程");
                        return;
                    }
                    request_open_eproject(app, path_utf8, prompt_trust, pw, attempt + 1);
                });
            return;
        }
        log_out(app, ALG_CONSOLE_ERROR, "打开 .e 失败: " + err);
        sync_status_and_title(app, ("打开失败: " + err).c_str());
        return;
    }
    if (!pending.source_statement_issues.empty()) {
        install_project_doc(app, std::move(pending), false, false);
        const auto& issues = app.project_doc.source_statement_issues;
        log_out(app, ALG_CONSOLE_WARN,
                "源码完整性异常：" + std::to_string(issues.size()) +
                " 个子程序的语句流与行索引不一致，已按只读安全查看模式打开，编译前请确认修复。");
        for (const auto& issue : issues)
            log_out(app, ALG_CONSOLE_WARN, issue.diagnostic.ToString());
        sync_status_and_title(app, "源码完整性异常，已按只读安全查看模式打开（详见输出）");
#ifdef _WIN32
        reveal_output_pane(app);
#endif
        return;
    }
    if (load_info.upgraded_from_gbk) {
        log_out(app, ALG_CONSOLE_INFO, "检测到旧版 GBK 工程，已在内存中自动转换为 UTF-8 工程: " + path_utf8);
    }
    if (!pending.legacy_condition_remarks.empty()) {
        log_out(app, ALG_CONSOLE_INFO, "已将 " + std::to_string(pending.legacy_condition_remarks.size()) +
                " 处备注宏转为启用条件。保存工程后写入新属性，原备注正文保留。");
    }
    // 交互式打开旧版二进制 .e 工程时自动升级展开为 e26 纯文本目录工程。
    // prompt_trust 仅表示“交互式打开”（命令行/对话框/最近工程）；内部重开与自检传 false 时保持直接加载。
    const bool auto_upgrade = prompt_trust;
    install_or_upgrade_project(app, std::move(pending), /*trusted=*/true, auto_upgrade);
}

bool save_current_project(IdeApp& app, bool save_as, const std::string& explicit_path,
                          std::function<void(bool)> on_finished,
                          bool force_utf8_upgrade) {
    if (!ensure_project_doc_ready(app)) {
        log_out(app, ALG_CONSOLE_ERROR, "保存失败：无法初始化工程文档");
        if (on_finished) on_finished(false);
        return false;
    }

    // 1. 安全查看模式保护：禁止静默覆盖未信任原文件，引导用户“另存为副本”
    if (app.debug_readonly && (save_as || app.project_doc.path_utf8.empty() ||
        (!explicit_path.empty() && explicit_path != app.project_doc.path_utf8))) {
        sync_status_and_title(app, "调试期间不能更改工程路径");
        if (on_finished) on_finished(false);
        return false;
    }
    if (app.safe_view_only && explicit_path.empty() && !save_as) {
        open_ide_message_dialog(
            app, "安全查看模式", "当前工程处于只读安全查看模式，不能直接覆盖原文件",
            "为防止未经审计的工程被误覆盖，安全查看模式下不支持直接保存原路径。\n"
            "点击“是”另存为新副本；点击“否”取消本次保存。",
            "如需完整编辑并保存原文件，请先解决完整性或升级问题后重新打开工程。",
            ALG_MDLG_BUTTON_YES | ALG_MDLG_BUTTON_NO, nullptr,
            [&app, done = std::move(on_finished)](int32_t btn, bool) mutable {
                if (btn == ALG_MDLG_BUTTON_YES) {
                    defer_ui_task(app, [&app, cb = std::move(done)]() mutable {
                        (void)save_current_project(app, /*save_as=*/true, {}, std::move(cb));
                    });
                } else if (done) {
                    done(false);
                }
            },
            true);
        return true;
    }

    commit_active_input(app);
    // 写回前确认语句流已完成转码。
    std::string encoding_error;
    (void)eobjparse::UpgradeProjectToUtf8(app.project_doc.raw, &encoding_error);
    if (!encoding_error.empty()) {
        log_out(app, ALG_CONSOLE_ERROR, "保存失败：" + encoding_error);
        if (on_finished) on_finished(false);
        return false;
    }
    app.enc_gb18030 = false;

    // 语句中的组件名按所属窗体解析，先提交最新设计器快照。
    if (!sync_all_forms_to_doc(app)) {
        sync_status_and_title(app, "保存已取消：同步设计窗体失败");
        if (on_finished) on_finished(false);
        return false;
    }
    if (!sync_all_code_editors_to_doc(app, CodeSync::Save)) {
        log_out(app, ALG_CONSOLE_ERROR, "保存已取消：无法写入工程声明或重建语句索引，请查看错误列表");
        if (on_finished) on_finished(false);
        return false;
    }
    refresh_resource_duplicate_marks(app);

    std::string target = explicit_path;
    if (target.empty() && !save_as) target = app.project_doc.path_utf8;
    if (target.empty()) {
        auto shared_done = std::make_shared<std::function<void(bool)>>(std::move(on_finished));
        open_ide_file_dialog(
            app, ALGUI_FILE_DLG_SAVE,
            save_as ? "另存为易镜工程 (*.eproj)" : "保存易镜工程 (*.eproj)",
            "易镜工程 (*.eproj)|*.eproj|易语言二进制工程 (*.e)|*.e|所有文件 (*.*)|*.*",
            [&app, shared_done, force_utf8_upgrade](const std::string& chosen) {
                std::string path = chosen;
                if (!path.empty()) {
                    const auto chosen_p = core::utf8_to_fs_path(path);
                    std::string ext_low = core::fs_path_to_utf8(chosen_p.extension());
                    for (char& c : ext_low) {
                        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    }
                    if (ext_low != ".e" && ext_low != ".eproj") {
                        path += ".eproj";
                    }
                }
                auto cb = shared_done ? std::move(*shared_done) : std::function<void(bool)>{};
                (void)save_current_project(app, false, path, std::move(cb), force_utf8_upgrade);
            },
            true, 0,
            [shared_done]() {
                if (shared_done && *shared_done) {
                    auto cb = std::move(*shared_done);
                    cb(false);
                }
            },
            "eproj");
        return true;
    }

    if (app.safe_view_only && !app.project_doc.path_utf8.empty()) {
        std::error_code ec;
        if (target == app.project_doc.path_utf8 ||
            std::filesystem::equivalent(core::utf8_to_fs_path(target),
                                        core::utf8_to_fs_path(app.project_doc.path_utf8), ec)) {
            sync_status_and_title(app, "安全查看模式下不能覆盖原工程，请另存为新副本");
            if (on_finished) on_finished(false);
            return false;
        }
    }

    const auto target_path = core::utf8_to_fs_path(target);
    const bool save_as_ez =
        core::is_ez_project_path(target_path) ||
        (explicit_path.empty() && !save_as &&
         app.project_doc.project_format == core::ProjectFormat::EzDir);
    if (save_as_ez) {
        core::EzSaveOptions ez_opts;
        const int32_t sel_tab = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : -1;
        for (size_t i = 0; i < app.doc_list.size(); ++i) {
            const auto& d = app.doc_list[i];
            if (d.key.empty() || d.kind == DocTabInfo::Kind::Diff) continue;
            easy_lang::EzOpenTab ot;
            ot.file = d.key;
            ot.kind = (d.kind == DocTabInfo::Kind::Form) ? "ui" : "code";
            ez_opts.open_tabs.push_back(std::move(ot));
            if (static_cast<int32_t>(i) == sel_tab) {
                ez_opts.active_tab = d.key;
            }
        }
        for (const auto& [slot, summary] : app.fne_host.active_libraries()) {
            const std::string stem = lib_stem_lower(summary.file_name);
            if (!stem.empty()) ez_opts.ide_enabled_libraries.push_back(stem);
        }
        if (const auto* act_cond = app.project_doc.raw.compileConditions.ActiveLabel()) {
            ez_opts.active_condition_profile = *act_cond;
        }

        std::string err;
        const std::string proj_label = easy_lang::is_eproj_path(target_path)
            ? core::fs_path_to_utf8(target_path.stem())
            : core::fs_path_to_utf8(core::resolve_ez_project_root(target_path).filename());
        if (!proj_label.empty() &&
            (app.project_doc.raw.userInfo.programName.empty() ||
             app.project_doc.raw.userInfo.programName == "新建程序")) {
            app.project_doc.raw.userInfo.programName = proj_label;
        }
        std::filesystem::path written_manifest;
        if (!core::save_project_as_ez_dir(
                app.project_doc, app.sdk_meta, target_path, ez_opts, err, &written_manifest)) {
            log_out(app, ALG_CONSOLE_ERROR, "保存 e26 工程失败: " + err);
            sync_status_and_title(app, ("保存 e26 工程失败: " + err).c_str());
            show_ide_toast(app, "保存 e26 工程失败", 3);
            if (on_finished) on_finished(false);
            return false;
        }
        app.project_doc.project_format = core::ProjectFormat::EzDir;
        app.project_doc.path_utf8 = core::fs_path_to_utf8(
            !written_manifest.empty() ? written_manifest : target_path);
        app.project_doc.file_sha256 = ec::platform::sha256_file_hex(app.project_doc.path_utf8);
        app.project_doc.dirty = false;
        clear_all_doc_tabs_unsaved(app);
        app.enc_gb18030 = false;
        (void)sync_project_library_directory(app, app.project_doc.path_utf8, /*force_rescan=*/false);
        if (!app.project_doc.path_utf8.empty() && !app.suppress_mru_persist) {
            app.recent_files = core::record_ide_recent_file(app.project_doc.path_utf8, 10);
            rebuild_recent_files_menu(app);
        }
        log_out(app, ALG_CONSOLE_INFO, "已保存 e26 工程: " + app.project_doc.path_utf8);
        sync_status_and_title(app, ("已保存: " + app.project_doc.path_utf8).c_str());
        show_ide_toast(app, "已保存 e26 工程", 1);
        revalidate_all_code_tabs(app);
        refresh_git_panel_status(app, false);
        if (on_finished) on_finished(true);
        return true;
    }

    core::SaveProjectOptions sopt;
    sopt.create_backup = app.general_settings.save_backup;
    sopt.verify_roundtrip = true;
    sopt.upgrade_to_utf8 = true;
    core::SaveProjectStats stats;
    std::string err;
    if (!core::save_project_to_file(app.project_doc, target, err, sopt, &stats)) {
        log_out(app, ALG_CONSOLE_ERROR, "保存工程失败: " + err);
        sync_status_and_title(app, ("保存失败: " + err).c_str());
        show_ide_toast(app, "保存工程失败", 3);
        if (on_finished) on_finished(false);
        return false;
    }
    clear_all_doc_tabs_unsaved(app);
    app.enc_gb18030 = false;
    if (sync_project_library_directory(app, app.project_doc.path_utf8, /*force_rescan=*/false)) {
        if (!app.safe_view_only && app.fne_host.core_loaded()) {
            app.sdk_meta.clear_extra_libraries();
            (void)app.fne_host.populate_sdk_metadata(app.sdk_meta, app.project_doc.raw.Charset());
            rebuild_toolbox(app);
            refresh_all_code_editor_syntax_words(app);
        }
        populate_library_tree(app);
    }
    if (!app.project_doc.path_utf8.empty() && !app.suppress_mru_persist) {
        app.recent_files = core::record_ide_recent_file(app.project_doc.path_utf8, 10);
        rebuild_recent_files_menu(app);
    }
    size_t pending = 0;
    for (const auto& h : app.project_doc.raw.program.handlers)
        pending += core::count_pending_statements(h);
    const std::string pending_info = pending ? " | 已保留 " + std::to_string(pending) + " 行待预编译源码" : "";
    const std::string detail =
        "已保存工程: " + app.project_doc.path_utf8 +
        "  [校验通过: 段=" + std::to_string(stats.sections) +
        " 程序集=" + std::to_string(stats.assemblies) +
        " 子程序=" + std::to_string(stats.handlers) +
        " 窗口=" + std::to_string(stats.forms) +
        " 组件=" + std::to_string(stats.units) +
        (stats.backup_written ? " | 已备份 .bak" : "") +
        (app.project_doc.raw.wasEncrypted ? " | WTLE加密" : "") + "]" + pending_info;
    log_out(app, ALG_CONSOLE_INFO, detail);
    sync_status_and_title(app, ("已保存: " + app.project_doc.path_utf8 + pending_info).c_str());
    show_ide_toast(app, "已保存工程", 1);
    refresh_git_panel_status(app, false);
    if (on_finished) on_finished(true);
    return true;
}


void confirm_source_repair_for_build(IdeApp& app, std::function<void()> resume) {
    open_ide_message_dialog(
        app, "源码完整性警告", "源码可能被篡改，是否修复索引并继续？",
        "将备份原文件，把当前恢复出的语句及重建的索引写回工程。",
        "修复后的语句仍应核对。选择“否”保留原文件并取消本次构建。",
        ALG_MDLG_BUTTON_YES | ALG_MDLG_BUTTON_NO, nullptr,
        [&app, path = app.project_doc.path_utf8, hash = app.project_doc.file_sha256,
         resume = std::move(resume)](int32_t button, bool) {
            if (button != ALG_MDLG_BUTTON_YES) {
                sync_status_and_title(app, "已取消编译");
                return;
            }
            defer_ui_task(app, [&app, path, hash, resume] {
                if (app.project_doc.path_utf8 != path || app.project_doc.file_sha256 != hash) {
                    log_out(app, ALG_CONSOLE_WARN, "当前工程已变更，已取消修复和编译。");
                    return;
                }
                core::SaveProjectStats stats;
                std::string error;
                if (!core::repair_and_save_source_statement_indices(app.project_doc, error, stats)) {
                    log_out(app, ALG_CONSOLE_ERROR, "修复工程失败：" + error);
                    open_ide_message_dialog(app, "修复工程失败", "无法保存恢复的源码",
                                            error.c_str(), nullptr, ALG_MDLG_BUTTON_OK, nullptr);
                    return;
                }
                std::erase_if(app.build_diagnostics, [](const auto& d) { return d.code == "P0022"; });
                rebuild_error_list(app);
                log_out(app, ALG_CONSOLE_INFO, "语句索引已修复并保存，原件备份：" + stats.backup_path_utf8);
                resume();
            });
        }, true, ALG_MDLG_BUTTON_NO);
}


static constexpr const char* android_permissions[] = {
    "INTERNET", "ACCESS_NETWORK_STATE", "CAMERA",
    "RECORD_AUDIO", "ACCESS_COARSE_LOCATION", "ACCESS_FINE_LOCATION",
    "READ_MEDIA_IMAGES", "POST_NOTIFICATIONS", "BLUETOOTH_SCAN",
    "BLUETOOTH_CONNECT", "VIBRATE", "WAKE_LOCK"
};

static bool android_passwords_match(const IdeApp& app) {
    const auto& session = app.android_signing;
    if (session.input.empty() || session.project != app.project_doc.path_utf8 || session.settings_hash.empty())
        return false;
    auto file = core::utf8_to_fs_path(session.project);
    file.replace_extension(".android.json");
    return ec::platform::sha256_file_hex(core::fs_path_to_utf8(file)) == session.settings_hash;
}

static bool android_valid_permission(const std::string& value) {
    static const std::regex name(R"([a-zA-Z_][a-zA-Z0-9_]*(\.[a-zA-Z_][a-zA-Z0-9_]*)+)");
    return std::regex_match(value, name);
}

static bool android_can_edit(yyjson_mut_val* root) {
    if (auto* list = yyjson_mut_obj_get(root, "permissions")) {
        if (!yyjson_mut_is_arr(list)) return false;
        size_t i, count;
        yyjson_mut_val* item;
        yyjson_mut_arr_foreach(list, i, count, item) {
            if (!yyjson_mut_is_str(item) || !android_valid_permission(yyjson_mut_get_str(item))) return false;
        }
    }
    if (auto* signing = yyjson_mut_obj_get(root, "signing")) {
        const auto* mode = yyjson_mut_get_str(yyjson_mut_obj_get(signing, "mode"));
        if (!mode || (std::strcmp(mode, "debug") && std::strcmp(mode, "release"))) return false;
        size_t i, count;
        yyjson_mut_val *key, *value;
        yyjson_mut_obj_foreach(signing, i, count, key, value) {
            const std::string_view k = yyjson_mut_get_str(key);
            if (!yyjson_mut_is_str(value) || (k != "keystore" && k != "alias" && k != "mode")) return false;
        }
    }
    return true;
}

static void android_load_options(IdeApp& app, DialogSession& sess, yyjson_mut_val* root) {
    if (auto* sdk = yyjson_mut_obj_get(root, "compileSdk"); yyjson_mut_is_int(sdk))
        alg_widget_set_text(sess.find("compileSdk"), std::to_string(yyjson_mut_get_int(sdk)).c_str());
    std::string extra;
    if (auto* list = yyjson_mut_obj_get(root, "permissions")) {
        size_t i, count;
        yyjson_mut_val* item;
        yyjson_mut_arr_foreach(list, i, count, item) {
            const std::string name = yyjson_mut_get_str(item);
            bool known = false;
            for (auto id : android_permissions) {
                if (name != std::string("android.permission.") + id) continue;
                algui_check_box_set_checked(sess.find(id), 1);
                known = true;
                break;
            }
            if (!known) {
                if (!extra.empty()) extra += ' ';
                extra += name;
            }
        }
    }
    alg_widget_set_text(sess.find("extraPermissions"), extra.c_str());
    if (auto* signing = yyjson_mut_obj_get(root, "signing")) {
        algui_check_box_set_checked(sess.find("release"),
            std::strcmp(yyjson_mut_get_str(yyjson_mut_obj_get(signing, "mode")), "release") == 0);
        if (auto* path = yyjson_mut_get_str(yyjson_mut_obj_get(signing, "keystore")))
            alg_widget_set_text(sess.find("keystore"), path);
        if (auto* alias = yyjson_mut_get_str(yyjson_mut_obj_get(signing, "alias")))
            alg_widget_set_text(sess.find("keyAlias"), alias);
        if (android_passwords_match(app)) {
            const auto& input = app.android_signing.input;
            const auto pos = input.find('\n');
            if (pos != std::string::npos) {
                alg_widget_set_text(sess.find("storePassword"), input.substr(0, pos).c_str());
                alg_widget_set_text(sess.find("keyPassword"), input.substr(pos + 1).c_str());
            } else {
                alg_widget_set_text(sess.find("storePassword"), input.c_str());
                alg_widget_set_text(sess.find("keyPassword"), "");
            }
        }
    }
}

static std::string android_field(DialogSession& sess, const char* id) {
    const auto* value = alg_widget_get_text(sess.find(id));
    return value ? value : "";
}

static bool android_has_newline(std::string_view value) noexcept {
    return value.find_first_of("\r\n") != std::string_view::npos;
}

static bool android_valid_alias(std::string_view alias) noexcept {
    const auto first = alias.find_first_not_of(" \t");
    return first != std::string_view::npos && !android_has_newline(alias) && alias[first] != '-';
}

static void android_choose_key(IdeApp& app, DialogSession& sess, bool create) {
    const auto hint = sess.find("hint");
    const auto alias = android_field(sess, "keyAlias");
    const auto store = android_field(sess, "storePassword");
    const auto key_password = android_field(sess, "keyPassword");
    const auto input = store + "\n" + key_password;
    if (create) {
        if (!android_valid_alias(alias)) {
            alg_widget_set_text(hint, "请输入有效的密钥别名（不能换行、为空或以 '-' 开头）。");
            return;
        }
        if (store.empty() || android_has_newline(store) || android_has_newline(key_password) || input.size() > 4096) {
            alg_widget_set_text(hint, "请先输入单行密钥库密码和私钥密码，密码总长度不能超过 4095 字节。");
            return;
        }
    }
    open_ide_file_dialog(app, create ? ALGUI_FILE_DLG_SAVE : ALGUI_FILE_DLG_OPEN,
        create ? "新建发布密钥库" : "选择发布密钥库", "Android 密钥库|*.p12;*.jks;*.pfx|所有文件|*.*",
        [edit = sess.find("keystore"), release = sess.find("release"), hint, create, alias, input](const std::string& path) {
            if (create) {
                auto tool = core::android_packager_path(core::resolve_toolchain_root());
                int32_t code = -1;
                std::string message;
                if (tool.empty() || !ec::platform::run_process_capture(tool,
                        {"--generate-keystore", path, "--key-alias", alias, "--signing-stdin"}, "",
                        [&message](const std::string& line) { if (!line.empty()) message = line; },
                        code, {}, input) || code != 0) {
                    alg_widget_set_text(hint, message.empty() ? "无法生成密钥库，请检查 Android 打包工具和 JDK。" : message.c_str());
                    return;
                }
            }
            alg_widget_set_text(edit, path.c_str());
            algui_check_box_set_checked(release, 1);
            alg_widget_set_text(hint, create ? "已生成密钥库，请妥善备份文件和密码。" : "请填写此密钥的别名和密码。");
        }, true, sess.win, {}, "p12");
}

std::unique_ptr<DialogSession> open_android_settings(IdeApp& app, bool show, bool* out_zero_diag, alg_window owner) {
    namespace fs = std::filesystem;
    if (show && (app.debug_readonly || app.safe_view_only || !using_universal(app))) return {};
    if (show && app.project_doc.path_utf8.empty()) {
        save_current_project(app, false, {}, [&app](bool saved) {
            if (saved) defer_ui_task(app, [&app] { open_android_settings(app); });
        });
        return {};
    }
    auto file = core::utf8_to_fs_path(app.project_doc.path_utf8);
    file.replace_extension(".android.json");
    std::error_code ec;
    const bool exists = !app.project_doc.path_utf8.empty() && fs::exists(file, ec);
    std::shared_ptr<yyjson_mut_doc> settings;
    if (exists) {
        std::ifstream in(file, std::ios::binary);
        std::string text((std::istreambuf_iterator<char>(in)), {});
        if (text.starts_with("\xef\xbb\xbf")) text.erase(0, 3);
        std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> doc(
            yyjson_read(text.data(), text.size(), 0), yyjson_doc_free);
        if (doc && yyjson_is_obj(yyjson_doc_get_root(doc.get())))
            settings.reset(yyjson_doc_mut_copy(doc.get(), nullptr), yyjson_mut_doc_free);
    } else if (!ec) {
        settings.reset(yyjson_mut_doc_new(nullptr), yyjson_mut_doc_free);
        yyjson_mut_doc_set_root(settings.get(), yyjson_mut_obj(settings.get()));
    }
    if (!settings) {
        log_out(app, ALG_CONSOLE_ERROR, "无法读取 Android 打包设置，请检查 JSON 文件：" + core::fs_path_to_utf8(file));
        show_ide_toast(app, "无法读取 Android 打包设置，原文件已保留", 3);
        return {};
    }
    static constexpr const char* backends[] = {"auto", "light", "gradle"};
    auto* root = yyjson_mut_doc_get_root(settings.get());
    if (!android_can_edit(root)) {
        log_out(app, ALG_CONSOLE_ERROR, "请检查 Android 配置文件中的 permissions 和 signing，签名密码不能写在工程中。");
        show_ide_toast(app, "权限或签名配置无效，原文件已保留", 3);
        return {};
    }
    return open_json_dialog(app.engine, owner ? owner : app.window, "android_settings", "Android 打包设置", 620, 430, false,
        [&app, root, file](DialogSession& sess) {
            android_load_options(app, sess, root);
            auto get = [root](const char* key, const char* fallback = "") {
                const auto* value = yyjson_mut_get_str(yyjson_mut_obj_get(root, key));
                return value ? value : fallback;
            };
            const std::string_view backend = get("backend", "auto");
            algui_combo_box_set_selected(sess.find("backend"), backend == "gradle" ? 2 : backend == "light" ? 1 : 0);
            for (auto key : {"label", "appId", "icon", "versionName"})
                alg_widget_set_text(sess.find(key), get(key, std::strcmp(key, "versionName") == 0 ? "1.0" : ""));
            auto* code = yyjson_mut_obj_get(root, "versionCode");
            alg_widget_set_text(sess.find("versionCode"), code ? std::to_string(yyjson_mut_get_int(code)).c_str() : "1");
            if (auto* port = yyjson_mut_obj_get(root, "debugPort"))
                alg_widget_set_text(sess.find("debugPort"), std::to_string(yyjson_mut_get_int(port)).c_str());
            const auto hint = "配置文件  " + core::fs_path_to_utf8(file.filename());
            alg_widget_set_text(sess.find("hint"), hint.c_str());
        },
        [&app, file, settings, root](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "cancel") == 0) return sess.request_close();
            if (std::strcmp(cmd, "browse_key") == 0 || std::strcmp(cmd, "create_key") == 0)
                return android_choose_key(app, sess, std::strcmp(cmd, "create_key") == 0);
            if (std::strcmp(cmd, "browse") == 0) {
                open_ide_file_dialog(app, ALGUI_FILE_DLG_OPEN, "选择 Android 启动图标",
                    "启动图标|*.png;*.webp;*.jpg;*.jpeg;*.xml",
                    [file, edit = sess.find("icon")](const std::string& chosen) {
                        const auto relative = core::utf8_to_fs_path(chosen).lexically_relative(file.parent_path());
                        alg_widget_set_text(edit, relative.empty() ? chosen.c_str() : core::fs_path_to_utf8(relative).c_str());
                    }, true, sess.win);
                return;
            }
            if (std::strcmp(cmd, "ok") != 0 || sess.closing) return;
            const auto hint = sess.find("hint");
            auto integer = [&sess](const char* key, int max_value, int& result, bool optional = false) {
                const std::string text = alg_widget_get_text(sess.find(key));
                if (text.empty()) return optional;
                const auto parsed = std::from_chars(text.data(), text.data() + text.size(), result);
                return parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size() &&
                       result > 0 && result <= max_value;
            };
            int version = 0;
            if (!integer("versionCode", 2100000000, version)) {
                alg_widget_set_text(hint, "版本号应为 1 到 2100000000 之间的整数。");
                return;
            }
            int port = 0;
            if (!integer("debugPort", 65535, port, true)) {
                alg_widget_set_text(hint, "JDWP 端口应为 1 到 65535 之间的整数，留空不启用。");
                return;
            }
            int sdk = 0;
            if (!integer("compileSdk", 2147483647, sdk, true) || (sdk && sdk < 28)) {
                alg_widget_set_text(hint, "请填写 28 或更高的编译 SDK 级别，留空自动选择。");
                return;
            }
            const auto id = android_field(sess, "appId");
            static const std::regex app_id(R"([a-zA-Z][a-zA-Z0-9_]*(\.[a-zA-Z][a-zA-Z0-9_]*)+)");
            if (!id.empty() && !std::regex_match(id, app_id)) {
                alg_widget_set_text(hint, "包名至少含两段，每段以字母开头，例如 com.example.app。");
                return;
            }
            std::set<std::string> permissions;
            for (auto key : android_permissions)
                if (algui_check_box_is_checked(sess.find(key))) permissions.insert(std::string("android.permission.") + key);
            auto extra = android_field(sess, "extraPermissions");
            std::replace(extra.begin(), extra.end(), ',', ' ');
            std::istringstream names(extra);
            for (std::string name; names >> name;) {
                if (!android_valid_permission(name)) {
                    alg_widget_set_text(hint, "其他权限请填写完整名称，例如 android.permission.NFC。");
                    return;
                }
                permissions.insert(name);
            }
            const bool release = algui_check_box_is_checked(sess.find("release")) != 0;
            const auto path = android_field(sess, "keystore");
            const auto alias = android_field(sess, "keyAlias");
            const auto store = android_field(sess, "storePassword");
            const auto key_password = android_field(sess, "keyPassword");
            std::error_code ec;
            if (release && (path.empty() || !fs::is_regular_file(file.parent_path() / core::utf8_to_fs_path(path), ec))) {
                alg_widget_set_text(hint, "请先选择或新建发布密钥库。");
                return;
            }
            if ((release && !android_valid_alias(alias)) || (!alias.empty() && android_has_newline(alias))) {
                alg_widget_set_text(hint, "请输入有效的密钥别名（不能换行、为空或以 '-' 开头）。");
                return;
            }
            if (android_has_newline(store) || android_has_newline(key_password) ||
                (release && ((store.empty() && !key_password.empty()) || store.size() + key_password.size() > 4095))) {
                alg_widget_set_text(hint, "请检查密钥库密码和私钥密码（不能包含换行，总长度不能超过 4095 字节）。");
                return;
            }
            const std::string icon = alg_widget_get_text(sess.find("icon"));
            if (!icon.empty() && !fs::is_regular_file(file.parent_path() / core::utf8_to_fs_path(icon), ec)) {
                alg_widget_set_text(hint, "找不到图标文件，请重新选择或清空图标路径。");
                return;
            }
            auto* doc = settings.get();
            for (auto key : {"label", "appId", "icon", "versionName"}) {
                yyjson_mut_obj_remove_key(root, key);
                const char* value = alg_widget_get_text(sess.find(key));
                if (value && *value) yyjson_mut_obj_add_strcpy(doc, root, key, value);
            }
            for (auto key : {"compileSdk", "permissions", "signing"}) yyjson_mut_obj_remove_key(root, key);
            if (sdk) yyjson_mut_obj_add_int(doc, root, "compileSdk", sdk);
            if (!permissions.empty()) {
                auto* list = yyjson_mut_obj_add_arr(doc, root, "permissions");
                for (const auto& name : permissions) yyjson_mut_arr_add_strcpy(doc, list, name.c_str());
            }
            if (release || !path.empty() || !alias.empty()) {
                auto* signing = yyjson_mut_obj_add_obj(doc, root, "signing");
                yyjson_mut_obj_add_str(doc, signing, "mode", release ? "release" : "debug");
                if (!path.empty()) yyjson_mut_obj_add_strcpy(doc, signing, "keystore", path.c_str());
                if (!alias.empty()) yyjson_mut_obj_add_strcpy(doc, signing, "alias", alias.c_str());
            }
            yyjson_mut_obj_remove_key(root, "versionCode");
            yyjson_mut_obj_add_int(doc, root, "versionCode", version);
            yyjson_mut_obj_remove_key(root, "debugPort");
            if (port) yyjson_mut_obj_add_int(doc, root, "debugPort", port);
            const int index = std::clamp<int>(algui_combo_box_selected(sess.find("backend")), 0, 2);
            yyjson_mut_obj_remove_key(root, "backend");
            yyjson_mut_obj_add_str(doc, root, "backend", backends[index]);
            std::unique_ptr<char, decltype(&std::free)> json(
                yyjson_mut_write(doc, YYJSON_WRITE_PRETTY_TWO_SPACES, nullptr), std::free);
            std::string error;
            if (!json || !core::write_project_sidecar(file, json.get(), error)) {
                alg_widget_set_text(hint, "保存失败，请检查目录权限和磁盘空间。");
                if (!error.empty()) log_out(app, ALG_CONSOLE_ERROR, error);
                return;
            }
            app.android_signing = {};
            if (release && !store.empty()) {
                app.android_signing = {app.project_doc.path_utf8, ec::platform::sha256_hex(json.get()),
                                       store + "\n" + key_password};
            }
            sync_status_and_title(app, "已保存 Android 打包设置");
            sess.request_close();
        }, show, out_zero_diag);
}

static void log_build_line(IdeApp& app, const std::string& line) {
    const int32_t lvl = line.starts_with("[警告]")
                            ? ALG_CONSOLE_WARN
                        : (line.starts_with("[错误]") ||
                           line.find("错误") != std::string::npos ||
                           line.find("error:") != std::string::npos ||
                           line.find("unsupported") != std::string::npos ||
                           line.find("失败") != std::string::npos)
                            ? ALG_CONSOLE_ERROR
                        : (line.find("警告") != std::string::npos ||
                           line.find("warning:") != std::string::npos)
                            ? ALG_CONSOLE_WARN
                            : ALG_CONSOLE_INFO;
    log_out(app, lvl, line);
}

static void finish_project_build(IdeApp& app, core::BuildResult& res) {
    // easycl 的语句序号不含声明区，数据类型/变量成员序号也不等同于可见行号；
    // 无论目标代码页是否已打开，均统一重映射为与代码编辑器 1:1 一致的整页 1 基行号。
    remap_build_diagnostics_to_editor_lines(app, res.diagnostics);
    app.build_diagnostics = res.diagnostics;
    // 编译/本地调试会整体替换诊断列表：重新补回资源重复等资源页检查结果
    refresh_resource_duplicate_marks(app);
    rebuild_error_list(app);
    if (!res.ok && !res.diagnostics.empty()) {
        if (app.dock && app.slot_errors) {
            algui::DockPane(app.dock).set_pane_visible(app.slot_errors, true).select(app.slot_errors);
        }
        if (!app.visible_diag_indices.empty()) {
            (void)jump_to_error_diag(app, 0, /*focus_editor=*/false);
        }
    }
    sync_status_and_title(app, res.summary.c_str());
    const char* message = res.ok ? "编译完成" : res.diagnostics.empty() ? "构建失败，请查看输出" : "编译失败，请查看错误列表";
    show_ide_toast(app, message, res.ok ? 1 : 3);
}

static void select_android_device(IdeApp& app, const core::BuildResult& result) {
    const auto id = app.project_doc.raw.program.programGuid;
    const auto arch = effective_build_arch(app);
    open_json_dialog(app.engine, app.window, "list_select", "选择 Android 调试设备", 510, 328, true,
        [&result](DialogSession& sess) {
            alg_widget_set_text(sess.find("ls_prompt"), result.summary.c_str());
            const auto list = sess.find("ls_list");
            alg_list_column cols[2]{
                {"设备序列号", 230.0f, 100.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                {"型号", 0.0f, 100.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
            };
            algui_list_view_set_column_defs(list, cols, 2);
            algui::ListView view(list);
            for (const auto& device : result.android_devices) {
                const char* cells[] = {device.serial.c_str(), device.model.c_str()};
                view.add_row(cells, 2);
            }
            algui_list_view_set_selected(list, 0);
        },
        [&app, devices = result.android_devices, id, arch, target = app.debug_target](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "cancel") == 0) return sess.request_close();
            if (std::strcmp(cmd, "ok") != 0 || sess.closing) return;
            const auto row = algui_list_view_selected(sess.find("ls_list"));
            if (row < 0 || static_cast<size_t>(row) >= devices.size()) return;
            sess.request_close();
            defer_ui_task(app, [&app, id, arch, target, serial = devices[row].serial] {
                if (!app.project_doc.loaded || app.project_doc.raw.program.programGuid != id ||
                    effective_build_arch(app) != arch || app.debug_readonly) return;
                app.debug_target = target;
                (void)build_current_project(app, core::BuildMode::Debug, {}, -1, {}, serial);
            });
        });
}

void poll_android_build(IdeApp& app) {
    std::deque<std::string> lines;
    core::BuildResult res;
    const bool done = app.android_build.poll(lines, res);
    for (const auto& line : lines) {
        if (line.starts_with("[ADB] serial=") && !app.android_build.stopping() && !app.debug_session.is_paused())
            sync_status_and_title(app, "Android 源码调试中，按 Ctrl+F5 停止");
        log_build_line(app, line);
    }
    if (!done) return;
    // 无设备、编译失败或应用退出时也要回收尚未连接的监听端。
    app.debug_session.stop();
    set_debug_readonly(app, false);
    if (app.android_build.stopping()) {
        sync_status_and_title(app, "Android 任务已停止");
    } else if (!res.android_devices.empty()) {
        sync_status_and_title(app, "请选择 Android 设备");
        select_android_device(app, res);
    } else {
        finish_project_build(app, res);
    }
}

struct IdeApp::DesktopBuildWorker {
    IdeApp*               app = nullptr;
    alg_engine            engine = 0;
    std::atomic<bool>     alive{true};
    std::atomic<bool>     running{false};
    std::atomic<uint64_t> active_gen{0};
    std::mutex            mtx;
    std::thread           worker;
};

namespace {

struct DesktopBuildLogPayload {
    std::weak_ptr<IdeApp::DesktopBuildWorker> worker;
    uint64_t                                  gen = 0;
    std::string                               line;
};

struct DesktopBuildMaterializedAsm {
    uint32_t                                    asm_id = 0;
    std::vector<eobjparse::sections::Handler>   handlers;
};

struct DesktopBuildDonePayload {
    std::weak_ptr<IdeApp::DesktopBuildWorker>       worker;
    uint64_t                                        gen = 0;
    std::array<eobjparse::u8, 16>                   project_guid{};
    std::string                                     project_path;
    bool                                            deferred_ok = true;
    std::vector<core::BuildDiagnostic>              deferred_diags;
    std::vector<std::string>                        deferred_log_lines;
    std::vector<DesktopBuildMaterializedAsm>        materialized_asms;
    core::BuildResult                               res;
    std::function<void(const core::BuildResult&)>   on_async_finished;
};

void ALG_CALL release_desktop_build_log_payload(void* user) {
    delete static_cast<DesktopBuildLogPayload*>(user);
}

void ALG_CALL apply_desktop_build_log_on_ui(void* user) {
    auto* p = static_cast<DesktopBuildLogPayload*>(user);
    if (!p) return;
    auto w = p->worker.lock();
    if (!w || !w->alive.load(std::memory_order_acquire) || !w->app) return;
    if (w->active_gen.load(std::memory_order_acquire) != p->gen) return;
    log_build_line(*w->app, p->line);
}

void ALG_CALL release_desktop_build_done_payload(void* user) {
    delete static_cast<DesktopBuildDonePayload*>(user);
}

void ALG_CALL apply_desktop_build_done_on_ui(void* user) {
    auto* p = static_cast<DesktopBuildDonePayload*>(user);
    if (!p) return;
    auto w = p->worker.lock();
    if (!w || !w->alive.load(std::memory_order_acquire) || !w->app) return;
    if (w->active_gen.load(std::memory_order_acquire) != p->gen) return;

    {
        std::thread finished;
        {
            std::lock_guard<std::mutex> lk(w->mtx);
            finished = std::move(w->worker);
        }
        if (finished.joinable()) finished.join();
    }
    w->running.store(false, std::memory_order_release);

    IdeApp& app = *w->app;
    const bool same_project =
        app.project_doc.loaded &&
        app.project_doc.raw.program.programGuid == p->project_guid &&
        app.project_doc.path_utf8 == p->project_path;
    if (!same_project) {
        sync_toolbar_state(app);
        return;
    }

    // 回填已在后台完成实体化的惰性 e26 程序集，避免后续编译重复编译。
    if (!p->materialized_asms.empty()) {
        std::unordered_set<uint32_t> dirty_asm_ids;
        for (const auto& d : app.doc_list) {
            if (d.kind == DocTabInfo::Kind::Code && d.dirty && d.asm_index >= 0 &&
                static_cast<size_t>(d.asm_index) < app.project_doc.raw.program.assemblies.size()) {
                dirty_asm_ids.insert(
                    app.project_doc.raw.program.assemblies[static_cast<size_t>(d.asm_index)].id);
            }
        }
        auto& handlers = app.project_doc.raw.program.handlers;
        for (auto& m : p->materialized_asms) {
            if (dirty_asm_ids.count(m.asm_id) > 0u) continue;
            if (!core::is_deferred_ez_assembly(app.project_doc.path_utf8, m.asm_id)) continue;
            std::vector<size_t> idxs;
            for (size_t hi = 0; hi < handlers.size(); ++hi) {
                if (handlers[hi].assembly == m.asm_id) idxs.push_back(hi);
            }
            if (idxs.size() != m.handlers.size()) continue;
            bool ids_match = true;
            for (size_t k = 0; k < idxs.size(); ++k) {
                if (handlers[idxs[k]].id != m.handlers[k].id) {
                    ids_match = false;
                    break;
                }
            }
            if (!ids_match) continue;
            for (size_t k = 0; k < idxs.size(); ++k) {
                handlers[idxs[k]] = std::move(m.handlers[k]);
            }
            core::clear_deferred_ez_assembly(app.project_doc.path_utf8, m.asm_id);
        }
    }

    if (!p->deferred_ok) {
        for (const auto& line : p->deferred_log_lines) {
            log_build_line(app, line);
        }
        app.build_diagnostics = p->deferred_diags;
        refresh_resource_duplicate_marks(app);
        rebuild_error_list(app);
        if (app.dock && app.slot_errors) {
            algui::DockPane(app.dock).set_pane_visible(app.slot_errors, true).select(app.slot_errors);
        }
        sync_status_and_title(app, "代码页编译检查失败，请查看错误列表");
        show_ide_toast(app, "编译失败，请查看错误列表", 3);
        sync_toolbar_state(app);
        if (p->on_async_finished) p->on_async_finished(p->res);
        return;
    }

    finish_project_build(app, p->res);
    sync_toolbar_state(app);
    if (p->on_async_finished) p->on_async_finished(p->res);
}

} // namespace

bool is_desktop_build_active(const IdeApp& app) noexcept {
    return app.desktop_build_worker &&
           app.desktop_build_worker->running.load(std::memory_order_acquire);
}

void stop_async_desktop_build(IdeApp& app) {
    auto w = std::move(app.desktop_build_worker);
    if (!w) return;
    w->alive.store(false, std::memory_order_release);
    w->active_gen.fetch_add(1, std::memory_order_acq_rel);
    std::thread t;
    {
        std::lock_guard<std::mutex> lk(w->mtx);
        t = std::move(w->worker);
    }
    if (t.joinable()) t.join();
    w->running.store(false, std::memory_order_release);
}

core::BuildResult build_current_project(IdeApp& app, core::BuildMode mode,
                                        const std::string& explicit_output,
                                        int arch_override,
                                        std::function<void()> resume_after_repair,
                                        const std::string& android_device,
                                        std::function<void(const core::BuildResult&)> on_async_finished) {
    core::BuildResult fail;
    if (app.debug_readonly) {
        fail.summary = "请先结束调试，再重新编译工程。";
        log_out(app, ALG_CONSOLE_WARN, fail.summary);
        return fail;
    }
    if (is_desktop_build_active(app)) {
        fail.summary = "正在编译工程，请等待当前编译完成。";
        log_out(app, ALG_CONSOLE_WARN, fail.summary);
        return fail;
    }
    if (!ensure_project_doc_ready(app)) {
        fail.summary = "无法初始化工程文档";
        log_out(app, ALG_CONSOLE_ERROR, fail.summary);
        return fail;
    }
#ifdef _WIN32
    // 若旧版 krnln 易模块正在后台自动升级，或工程中仍有未升级的旧版易模块（含重定位/手动编辑引入），
    // 自动等待或触发 easy_migrate 升级后再无缝衔接编译，避免直接撞上 easycl 的“旧项目依赖 krnln”报错。
    if (!app.suppress_mru_persist && app.engine != 0) {
        auto make_resume_build = [&app, mode, explicit_output, arch_override,
                                  resume_after_repair, android_device, on_async_finished](
                                     std::vector<size_t> expected_indices) {
            return [&app, mode, explicit_output, arch_override,
                    resume_after_repair = std::move(resume_after_repair),
                    android_device, on_async_finished = std::move(on_async_finished),
                    expected_indices = std::move(expected_indices)]() mutable {
                const auto& cur_mods = app.project_doc.raw.moduleRecords.modules;
                for (size_t mi : expected_indices) {
                    if (mi >= cur_mods.size()) continue;
                    const std::string res_p = core::resolve_module_reference_path_cached(
                        cur_mods[mi].path, app.project_doc.path_utf8, app.general_settings.module_dirs);
                    if (res_p.empty()) continue;
                    const std::string pw = core::lookup_module_password(
                        app.project_doc, cur_mods[mi].path, cur_mods[mi].name);
                    core::EcModuleSummary s;
                    std::string e;
                    if (core::inspect_ec_module_file(res_p, pw, s, e) && s.is_legacy_unencrypted()) {
                        return; // 升级未成功时中止，避免死循环
                    }
                }
                (void)build_current_project(app, mode, explicit_output, arch_override,
                                            std::move(resume_after_repair), android_device,
                                            std::move(on_async_finished));
            };
        };

        if (app.module_migration.valid()) {
            auto prev_done = std::move(app.module_migration_on_done);
            auto next_build = make_resume_build({});
            app.module_migration_on_done = [prev_done = std::move(prev_done),
                                            next_build = std::move(next_build)]() mutable {
                if (prev_done) prev_done();
                next_build();
            };
            core::BuildResult queued;
            queued.queued = true;
            queued.summary = "正在自动升级旧版易模块，完成后将自动继续编译…";
            log_out(app, ALG_CONSOLE_INFO, queued.summary);
            sync_status_and_title(app, queued.summary.c_str());
            return queued;
        }

        if (!app.project_doc.raw.moduleRecords.modules.empty()) {
            std::vector<size_t> legacy_indices;
            const auto& mods = app.project_doc.raw.moduleRecords.modules;
            for (size_t mi = 0; mi < mods.size(); ++mi) {
                const auto& m = mods[mi];
                const std::string resolved = core::resolve_module_reference_path_cached(
                    m.path, app.project_doc.path_utf8, app.general_settings.module_dirs);
                if (resolved.empty()) continue;
                const std::string pw = core::lookup_module_password(app.project_doc, m.path, m.name);
                const auto st = probe_ec_module_status_cached(app, resolved, pw);
                if ((st.loaded && st.runtime_kind == core::EcRuntimeKind::Legacy &&
                     !st.was_encrypted && !st.protected_module) ||
                    (st.loaded && st.runtime_kind == core::EcRuntimeKind::Ert && st.has_pending_statements)) {
                    legacy_indices.push_back(mi);
                }
            }
            if (!legacy_indices.empty()) {
                offer_legacy_ec_migration(app, legacy_indices, app.window, make_resume_build(legacy_indices));
                if (app.module_migration.valid()) {
                    core::BuildResult queued;
                    queued.queued = true;
                    queued.summary = "检测到未升级的旧版易模块，正在自动升级，完成后将自动继续编译…";
                    log_out(app, ALG_CONSOLE_INFO, queued.summary);
                    sync_status_and_title(app, queued.summary.c_str());
                    return queued;
                }
            }
        }
    }
#endif
    commit_active_input(app);
    if (using_mobile_native(app)) {
        (void)mobile_designer::flush_to_doc(app);
    }
    if (!sync_all_forms_to_doc(app)) {
        fail.summary = "同步设计窗体失败，已取消编译";
        log_out(app, ALG_CONSOLE_ERROR, fail.summary);
        return fail;
    }
    if (explicit_output.empty() && app.general_settings.save_before_build &&
        !app.safe_view_only && !app.project_doc.path_utf8.empty() && is_ide_project_dirty(app)) {
        if (!save_current_project(app, false, app.project_doc.path_utf8)) {
            fail.summary = "编译前自动保存失败，已取消编译";
            log_out(app, ALG_CONSOLE_ERROR, fail.summary);
            return fail;
        }
    }
    // 移动原生工程编译直接读取磁盘 *.eproj 目录：即便 F7 / “编译导出”带显式输出路径
    // 或关闭了编译前自动保存，也必须先把内存中已修改的 .ui.ez 落盘再启动 openeasy-mobilec。
    if (using_mobile_native(app) && !app.safe_view_only && !app.project_doc.path_utf8.empty() &&
        !app.project_doc.mobile_page_uis.empty()) {
        namespace fs = std::filesystem;
        std::error_code ec;
        fs::path eproj_path = core::utf8_to_fs_path(app.project_doc.path_utf8);
        if (fs::is_directory(eproj_path, ec) && !ec) {
            eproj_path = core::resolve_ez_manifest_path(eproj_path);
        }
        ec.clear();
        if (!eproj_path.empty() && fs::is_regular_file(eproj_path, ec) && !ec &&
            easy_lang::is_eproj_path(eproj_path)) {
            const fs::path project_root = eproj_path.has_parent_path() ? eproj_path.parent_path() : fs::path(".");
            std::string source_dir = "src";
            easy_lang::EzManifest mf;
            if (easy_lang::load_ez_manifest_file(eproj_path, mf)) {
                const std::string eff = mf.effective_source_dir();
                if (!eff.empty() && easy_lang::is_safe_project_rel_path(eff)) {
                    source_dir = eff;
                }
            }
            const fs::path src_root = project_root / core::utf8_to_fs_path(source_dir);
            fs::create_directories(src_root, ec);
            for (const auto& [page_name, ui_src] : app.project_doc.mobile_page_uis) {
                if (page_name.empty() || ui_src.empty()) continue;
                if (page_name == "." || page_name == ".." ||
                    page_name.find_first_of("/\\:") != std::string::npos) {
                    continue;
                }
                const fs::path ui_path = src_root / core::utf8_to_fs_path(page_name + ".ui.ez");
                bool same = false;
                ec.clear();
                if (fs::is_regular_file(ui_path, ec) && !ec) {
                    const auto existing_sz = fs::file_size(ui_path, ec);
                    if (!ec && existing_sz == static_cast<std::uintmax_t>(ui_src.size())) {
                        std::ifstream ifs(ui_path, std::ios::binary);
                        if (ifs) {
                            std::string existing(ui_src.size(), '\0');
                            if (ifs.read(existing.data(), static_cast<std::streamsize>(existing.size())) &&
                                existing == ui_src) {
                                same = true;
                            }
                        }
                    }
                }
                if (same) continue;
                std::ofstream ofs(ui_path, std::ios::binary | std::ios::trunc);
                if (!ofs) {
                    fail.summary = "编译前写入移动原生页面文件失败: " + core::fs_path_to_utf8(ui_path);
                    log_out(app, ALG_CONSOLE_ERROR, fail.summary);
                    return fail;
                }
                ofs.write(ui_src.data(), static_cast<std::streamsize>(ui_src.size()));
                ofs.close();
                if (!ofs.good()) {
                    fail.summary = "编译前写入移动原生页面文件失败: " + core::fs_path_to_utf8(ui_path);
                    log_out(app, ALG_CONSOLE_ERROR, fail.summary);
                    return fail;
                }
            }
        }
    }

    const core::BuildArch eff_arch = arch_override >= 0 && arch_override <= 5
        ? static_cast<core::BuildArch>(arch_override) : effective_build_arch(app);
    const bool use_async_desktop =
        !app.suppress_mru_persist &&
        app.engine != 0 &&
        !core::is_android_arch(eff_arch) &&
        app.project_doc.source_statement_issues.empty();

    if (!sync_all_code_editors_to_doc(app, CodeSync::Build, /*defer_closed_ez=*/use_async_desktop)) {
        fail.summary = "代码页编译检查失败，请查看错误列表";
        fail.diagnostics = app.build_diagnostics;
        return fail;
    }
    if (explicit_output.empty()) {
        maybe_create_rolling_backup(app, "prebuild");
    }

    if (app.dock && app.slot_output) {
        algui::DockPane(app.dock).set_pane_visible(app.slot_output, true).select(app.slot_output);
    }

    core::BuildRequest req;
    req.mode = mode;
    req.arch = eff_arch;
    req.android_device = android_device;
    if (core::is_android_arch(req.arch) && mode != core::BuildMode::Debug && android_passwords_match(app))
        req.android_signing_input = app.android_signing.input;
    req.output_path_utf8 = explicit_output;
    for (const auto& [slot, lib] : app.fne_host.active_libraries()) {
        if (!lib.loaded) continue;
        core::InstalledLibrarySnapshot snap;
        snap.slot = slot;
        snap.file_stem = lib_stem_lower(!lib.file_name.empty() ? lib.file_name : lib.path_utf8);
        snap.name = lib.name;
        snap.path_utf8 = lib.path_utf8;
        snap.major_ver = lib.major_ver;
        snap.minor_ver = lib.minor_ver;
        snap.cmd_count = lib.cmd_count;
        snap.type_count = lib.type_count;
        snap.const_count = lib.const_count;
        snap.loaded = true;
        req.installed_libraries.push_back(std::move(snap));
    }

    if (core::is_android_arch(req.arch) && mode != core::BuildMode::Package &&
        app.project_doc.source_statement_issues.empty()) {
        core::BuildResult queued;
        if (mode == core::BuildMode::Debug) {
            if (!start_android_source_debug(app, req, queued.summary)) {
                log_out(app, ALG_CONSOLE_ERROR, "启动 Android 源码调试失败：" + queued.summary);
                return queued;
            }
        }
        if (!app.android_build.start(app.project_doc, std::move(req), queued.summary)) {
            app.debug_session.stop();
            log_out(app, ALG_CONSOLE_ERROR, queued.summary);
            return queued;
        }
        queued.queued = true;
        queued.summary = mode == core::BuildMode::Debug ? "正在连接 Android 设备…" : "正在构建 APK…";
        set_debug_readonly(app, true);
        sync_status_and_title(app, queued.summary.c_str());
        arm_debug_ticker(app);
        return queued;
    }

    if (use_async_desktop) {
        if (!app.desktop_build_worker) {
            auto w = std::make_shared<IdeApp::DesktopBuildWorker>();
            w->app = &app;
            w->engine = app.engine;
            app.desktop_build_worker = std::move(w);
        }
        auto w = app.desktop_build_worker;
        {
            std::thread prev;
            {
                std::lock_guard<std::mutex> lk(w->mtx);
                prev = std::move(w->worker);
            }
            if (prev.joinable()) prev.join();
        }

        std::vector<size_t> deferred_asm_indices;
        if (core::has_deferred_ez_assemblies(app.project_doc.path_utf8)) {
            for (size_t ai = 0; ai < app.project_doc.raw.program.assemblies.size(); ++ai) {
                const uint32_t asm_id = app.project_doc.raw.program.assemblies[ai].id;
                if (core::is_deferred_ez_assembly(app.project_doc.path_utf8, asm_id)) {
                    deferred_asm_indices.push_back(ai);
                }
            }
        }

        core::IdeProjectDoc doc_copy = app.project_doc;
        core::SdkMetadataIndex sdk_copy;
        if (!deferred_asm_indices.empty()) sdk_copy = app.sdk_meta;
        const auto project_guid = app.project_doc.raw.program.programGuid;
        const std::string project_path = app.project_doc.path_utf8;
        const std::string proj_name = app.project_doc.raw.userInfo.programName.empty()
            ? "当前工程" : app.project_doc.raw.userInfo.programName;
        const uint64_t gen = w->active_gen.fetch_add(1, std::memory_order_acq_rel) + 1;
        w->running.store(true, std::memory_order_release);

        std::weak_ptr<IdeApp::DesktopBuildWorker> weak_w = w;
        alg_engine engine = w->engine;
        {
            std::lock_guard<std::mutex> lk(w->mtx);
            w->worker = std::thread(
                [weak_w, engine, gen, doc_copy = std::move(doc_copy), sdk_copy = std::move(sdk_copy),
                 deferred_asm_indices = std::move(deferred_asm_indices),
                 req = std::move(req), project_guid, project_path, proj_name,
                 on_async_finished = std::move(on_async_finished)]() mutable {
                    auto* done = new DesktopBuildDonePayload();
                    done->worker = weak_w;
                    done->gen = gen;
                    done->project_guid = project_guid;
                    done->project_path = project_path;
                    done->on_async_finished = std::move(on_async_finished);

                    // 1. 后台实体化尚未展开的惰性 e26 程序集，不阻塞 UI 线程。
                    for (size_t ai : deferred_asm_indices) {
                        auto locked = weak_w.lock();
                        if (!locked || !locked->alive.load(std::memory_order_acquire) ||
                            locked->active_gen.load(std::memory_order_acquire) != gen) {
                            delete done;
                            return;
                        }
                        if (ai >= doc_copy.raw.program.assemblies.size()) continue;
                        const uint32_t asm_id = doc_copy.raw.program.assemblies[ai].id;
                        const std::string asm_title = doc_copy.raw.program.assemblies[ai].name.empty()
                            ? ("程序集" + std::to_string(ai + 1))
                            : doc_copy.raw.program.assemblies[ai].name;
                        const std::string asm_src = ec::core::format_assembly_source(doc_copy.raw, ai, &sdk_copy);
                        core::CodeCommitResult cres;
                        const bool committed = core::commit_assembly_source(
                            doc_copy.raw, ai, asm_src, sdk_copy, cres,
                            core::StatementPolicy::RequireCompiled);
                        for (const auto& d : cres.diagnostics) {
                            core::BuildDiagnostic bd;
                            bd.kind = d.kind;
                            bd.code = d.code.empty() ? (d.kind == 1 ? "W2001" : "E2001") : d.code;
                            bd.message = d.sub_name.empty() ? d.message : ("[" + d.sub_name + "] " + d.message);
                            bd.project = proj_name;
                            bd.file = asm_title;
                            bd.line = d.line;
                            done->deferred_log_lines.push_back(
                                std::string(d.kind == 1 ? "[警告] 代码检查警告 (" : "[错误] 代码编译错误 (") +
                                asm_title + ":" + std::to_string(bd.line) + "): " + d.message);
                            done->deferred_diags.push_back(std::move(bd));
                        }
                        if (committed && cres.ok) {
                            DesktopBuildMaterializedAsm m;
                            m.asm_id = asm_id;
                            for (const auto& h : doc_copy.raw.program.handlers) {
                                if (h.assembly == asm_id) m.handlers.push_back(h);
                            }
                            done->materialized_asms.push_back(std::move(m));
                        } else {
                            done->deferred_ok = false;
                        }
                    }

                    // 2. 后台执行 easycl 编译并实时流式投递输出日志到 UI 线程。
                    if (done->deferred_ok) {
                        done->res = core::run_easycl_build(doc_copy, req,
                            [weak_w, engine, gen](const std::string& line) {
                                auto locked = weak_w.lock();
                                if (!locked || !locked->alive.load(std::memory_order_acquire) ||
                                    locked->active_gen.load(std::memory_order_acquire) != gen) {
                                    return;
                                }
                                auto* lp = new DesktopBuildLogPayload{weak_w, gen, line};
                                if (!alg_engine_post_ex(engine, &apply_desktop_build_log_on_ui, lp,
                                                        &release_desktop_build_log_payload)) {
                                    delete lp;
                                }
                            });
                    } else {
                        done->res.ok = false;
                        done->res.summary = "代码页编译检查失败，请查看错误列表";
                        done->res.diagnostics = done->deferred_diags;
                    }

                    auto locked = weak_w.lock();
                    if (!locked || !locked->alive.load(std::memory_order_acquire) ||
                        locked->active_gen.load(std::memory_order_acquire) != gen) {
                        delete done;
                        return;
                    }
                    if (!alg_engine_post_ex(engine, &apply_desktop_build_done_on_ui, done,
                                            &release_desktop_build_done_payload)) {
                        locked->running.store(false, std::memory_order_release);
                        delete done;
                    }
                });
        }

        core::BuildResult queued;
        queued.queued = true;
        queued.summary = "正在编译工程…";
        sync_status_and_title(app, queued.summary.c_str());
        sync_toolbar_state(app);
        return queued;
    }

    core::BuildResult res = core::run_easycl_build(app.project_doc, req,
        [&app](const std::string& line) { log_build_line(app, line); });
    finish_project_build(app, res);
    if (!app.project_doc.source_statement_issues.empty()) {
        if (!resume_after_repair) {
            resume_after_repair = [&app, mode, explicit_output, arch_override, android_device] {
                (void)build_current_project(app, mode, explicit_output, arch_override, {}, android_device);
            };
        }
        confirm_source_repair_for_build(app, std::move(resume_after_repair));
    }
    return res;
}


} // namespace easycore_ide
