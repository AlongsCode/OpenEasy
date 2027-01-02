#include "ide_project_io_internal.hpp"
#include "dialogs_ide.h"
#include "ide_universal_designer.hpp"
#include "ide_core/ide_table_commit.hpp"

namespace easycore_ide {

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
    if (!app.project_doc.loaded || app.safe_view_only || is_debug_readonly(app)) return true;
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
    if (!app.project_doc.loaded || app.safe_view_only || is_debug_readonly(app)) return true;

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
    // 实体化尚未打开页签的惰性 Easy 程序集，确保保存(.e/.eproj依赖分析)与构建拥有完整编译语句流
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

namespace project_io_detail {

void log_build_line(IdeApp& app, const std::string& line) {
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

void finish_project_build(IdeApp& app, core::BuildResult& res) {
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

} // namespace project_io_detail

} // namespace easycore_ide
