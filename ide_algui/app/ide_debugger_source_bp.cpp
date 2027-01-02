#include "ide_debugger_ui_internal.hpp"
#include "dialogs_debug.h"
#include "dialogs_ide.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide {

// ---- 交互式源码调试器 UI 控制器（行号<->语句偏移映射、调用栈/变量/监视联动、断点/单步） ----

bool is_code_row_nonblank(alg_widget ed, int32_t row) {
    if (!ed || row < 0) return false;
    const char* txt = algui_code_editor_cell_text(ed, row, 0);
    if (!txt) return false;
    while (*txt == ' ' || *txt == '\t' || *txt == '\r' || *txt == '\n') ++txt;
    return *txt != '\0';
}


const eobjparse::sections::Assembly* find_assembly_for_editor(const IdeApp& app, alg_widget ed) {
    if (!app.has_loaded_project || !ed) return nullptr;
    const auto& asms = app.project_doc.raw.program.assemblies;
    for (const auto& d : app.doc_list) {
        if (d.editor == ed && d.asm_index >= 0 && static_cast<size_t>(d.asm_index) < asms.size()) {
            return &asms[static_cast<size_t>(d.asm_index)];
        }
    }
    return app.active_assembly();
}


const eobjparse::sections::Handler* find_handler_in_assembly(const eobjparse::Project& proj,
                                                             const eobjparse::sections::Assembly* a,
                                                             std::string_view sub_name) {
    if (!a || sub_name.empty()) return nullptr;
    for (uint32_t hid : a->members) {
        if (const auto* h = proj.program.FindHandler(hid); h && h->name == sub_name) return h;
    }
    for (const auto& h : proj.program.handlers) {
        if (h.assembly == a->id && h.name == sub_name) return &h;
    }
    return nullptr;
}


bool resolve_code_row_to_source(const IdeApp& app, alg_widget ed, int32_t row,
                                uint32_t& out_handler_id, uint32_t& out_stmt_offset) {
    out_handler_id = 0u;
    out_stmt_offset = 0u;
    if (!app.has_loaded_project || !ed) return false;
    const int32_t rc = algui_code_editor_row_count(ed);
    if (row < 0 || row >= rc) return false;
    const auto* a = find_assembly_for_editor(app, ed);
    if (!a) return false;

    int32_t sub_row = -1;
    std::string sub_name;
    for (int32_t r = row; r >= 0; --r) {
        if (algui_code_editor_row_decl_kind(ed, r) == ALGUI_CODE_DECL_SUB) {
            const char* nm = algui_code_editor_cell_text(ed, r, 0);
            if (nm && nm[0]) {
                sub_row = r;
                sub_name = nm;
            }
            break;
        }
    }
    if (sub_row < 0) return false;
    const auto* h = find_handler_in_assembly(app.project_doc.raw, a, sub_name);
    if (!h) return false;

    int32_t sub_end = rc;
    for (int32_t r = sub_row + 1; r < rc; ++r) {
        if (algui_code_editor_row_decl_kind(ed, r) == ALGUI_CODE_DECL_SUB) {
            sub_end = r;
            break;
        }
    }

    int32_t target_row = row;
    if (algui_code_editor_row_decl_kind(ed, target_row) != ALGUI_CODE_DECL_NONE ||
        !is_code_row_nonblank(ed, target_row)) {
        target_row = -1;
        for (int32_t r = row; r < sub_end; ++r) {
            if (algui_code_editor_row_decl_kind(ed, r) == ALGUI_CODE_DECL_NONE &&
                is_code_row_nonblank(ed, r)) {
                target_row = r;
                break;
            }
        }
    }
    if (target_row < 0) return false;

    size_t body_idx = 0;
    for (int32_t r = sub_row + 1; r < target_row; ++r) {
        if (algui_code_editor_row_decl_kind(ed, r) == ALGUI_CODE_DECL_NONE &&
            is_code_row_nonblank(ed, r)) {
            ++body_idx;
        }
    }

    const auto stmt_rows = core::collect_handler_statement_rows(*h, app.project_doc.raw.Charset());
    if (body_idx >= stmt_rows.size()) return false;
    out_handler_id = h->id;
    out_stmt_offset = stmt_rows[body_idx].offset;
    return true;
}


int32_t resolve_source_to_code_row(IdeApp& app, uint32_t handler_id, uint32_t stmt_offset,
                                   alg_widget& out_editor, bool open_tab) {
    out_editor = 0;
    if (!app.has_loaded_project || handler_id == 0u) return -1;
    const auto& prog = app.project_doc.raw.program;
    const auto* h = prog.FindHandler(handler_id);
    if (!h) return -1;

    int32_t asm_idx = -1;
    for (size_t i = 0; i < prog.assemblies.size(); ++i) {
        if (prog.assemblies[i].id == h->assembly) {
            asm_idx = static_cast<int32_t>(i);
            break;
        }
    }
    if (asm_idx < 0) return -1;

    const std::string key = (asm_idx == 0) ? "code:main" : ("code:asm:" + std::to_string(asm_idx));
    if (open_tab) {
        open_doc_by_key(app, key, asm_idx);
    }
    alg_widget ce = 0;
    for (const auto& d : app.doc_list) {
        if (d.kind == DocTabInfo::Kind::Code && d.asm_index == asm_idx && d.editor) {
            ce = d.editor;
            break;
        }
    }
    if (!ce) return -1;
    out_editor = ce;

    const auto stmt_rows = core::collect_handler_statement_rows(*h, app.project_doc.raw.Charset());
    int32_t stmt_idx = -1;
    for (size_t i = 0; i < stmt_rows.size(); ++i) {
        if (stmt_rows[i].offset == stmt_offset) {
            stmt_idx = static_cast<int32_t>(i);
            break;
        }
        if (stmt_rows[i].offset <= stmt_offset) {
            stmt_idx = static_cast<int32_t>(i);
        }
    }

    const int32_t rc = algui_code_editor_row_count(ce);
    int32_t sub_row = -1;
    for (int32_t r = 0; r < rc; ++r) {
        if (algui_code_editor_row_decl_kind(ce, r) == ALGUI_CODE_DECL_SUB) {
            const char* nm = algui_code_editor_cell_text(ce, r, 0);
            if (nm && h->name == nm) {
                sub_row = r;
                break;
            }
        }
    }
    if (sub_row < 0) return -1;
    if (stmt_idx < 0) return sub_row;

    int32_t cur_body = 0;
    int32_t last_body_row = sub_row;
    for (int32_t r = sub_row + 1; r < rc; ++r) {
        const int32_t dk = algui_code_editor_row_decl_kind(ce, r);
        if (dk == ALGUI_CODE_DECL_SUB) break;
        if (dk == ALGUI_CODE_DECL_NONE && is_code_row_nonblank(ce, r)) {
            last_body_row = r;
            if (cur_body == stmt_idx) return r;
            ++cur_body;
        }
    }
    return last_body_row;
}


void clear_all_exec_markers(IdeApp& app) {
    for (const auto& d : app.doc_list) {
        if (d.kind != DocTabInfo::Kind::Code || !d.editor) continue;
        const int32_t rc = algui_code_editor_row_count(d.editor);
        for (int32_t r = 0; r < rc; ++r) {
            const uint32_t fl = algui_code_editor_row_flags(d.editor, r);
            if (fl & ALGUI_CODE_ROW_EXEC) {
                algui_code_editor_set_row_flags(d.editor, r, fl & ~ALGUI_CODE_ROW_EXEC);
            }
        }
    }
}


bool locate_debug_source(IdeApp& app, uint32_t handler_id, uint32_t stmt_offset, bool set_exec_arrow) {
    if (set_exec_arrow) {
        clear_all_exec_markers(app);
        auto& dbg = ensure_debug_subsystem(app);
        dbg.exec_handler = handler_id;
        dbg.exec_source = stmt_offset;
    }
    if (handler_id == 0u) return false;
    alg_widget ce = 0;
    const int32_t row = resolve_source_to_code_row(app, handler_id, stmt_offset, ce, true);
    if (!ce || row < 0) return false;
    algui_code_editor_fold_all(ce, 0);
    if (set_exec_arrow) {
        const uint32_t fl = algui_code_editor_row_flags(ce, row);
        algui_code_editor_set_row_flags(ce, row, fl | ALGUI_CODE_ROW_EXEC);
    }
    algui_code_editor_scroll_to_row(ce, row);
    algui_code_editor_focus_cell(ce, row, 0, 0);
    alg_widget_set_focus(ce);
    refresh_locate_toolbar(app);
    sync_statusbar_context_only(app);
    return true;
}


void collect_all_ide_breakpoints(const IdeApp& app, std::vector<core::DebugBreakpointSpec>& out_bps) {
    out_bps.clear();
    if (!app.has_loaded_project) return;
    const auto* dbg = find_debug_subsystem(app);
    for (const auto& d : app.doc_list) {
        if (d.kind != DocTabInfo::Kind::Code || d.asm_index < 0 || !d.editor) continue;
        const int32_t rc = algui_code_editor_row_count(d.editor);
        for (int32_t r = 0; r < rc; ++r) {
            if ((algui_code_editor_row_flags(d.editor, r) & ALGUI_CODE_ROW_BREAKPOINT) == 0u) continue;
            uint32_t hid = 0u, off = 0u;
            if (!resolve_code_row_to_source(app, d.editor, r, hid, off)) continue;
            core::DebugBreakpointSpec spec;
            spec.handler_id = hid;
            spec.stmt_offset = off;
            if (dbg) {
                for (const auto& cb : dbg->cond_bps) {
                    if (cb.enabled && cb.handler_id == hid && cb.stmt_offset == off) {
                        spec.condition_utf8 = cb.expr;
                        spec.skip_count = cb.skip_count;
                        break;
                    }
                }
            }
            out_bps.push_back(std::move(spec));
        }
    }
}


// 两种调试后端均在提交编辑器内容后从同一份工程读取断点和运行到光标的位置。
core::DebugStartOptions prepare_source_debug(IdeApp& app) {
    core::DebugStartOptions opts;
    opts.source_path_utf8 = app.project_doc.path_utf8;
    auto& target = ensure_debug_subsystem(app).target;
    opts.break_at_entry = target.break_at_entry;
    collect_all_ide_breakpoints(app, opts.initial_breakpoints);
    if (target.rtc_handler) {
        target.rtc_keep_bp = std::any_of(opts.initial_breakpoints.begin(), opts.initial_breakpoints.end(),
            [&](const auto& bp) { return bp.handler_id == target.rtc_handler && bp.stmt_offset == target.rtc_source; });
        if (!target.rtc_keep_bp)
            opts.initial_breakpoints.push_back({target.rtc_handler, target.rtc_source, {}, 0});
    }
    return opts;
}

uint32_t check_debug_binding(IdeApp& app, uint32_t handler, uint32_t offset) {
    auto& dbg = ensure_debug_subsystem(app);
    const auto mapped = dbg.session.resolve_source_point(handler, offset);
    if (mapped == offset) return mapped;
    const auto* h = app.project_doc.raw.program.FindHandler(handler);
    alg_widget editor = 0;
    const auto row = resolve_source_to_code_row(app, handler, offset, editor, false);
    std::string where = h ? h->name : std::to_string(handler);
    if (row >= 0) where += " 第 " + std::to_string(row + 1) + " 行";
    if (mapped == 0xFFFFFFFFu) {
        log_out(app, ALG_CONSOLE_WARN, where + " 无对应可执行语句，已跳过该断点");
    } else {
        const auto next = resolve_source_to_code_row(app, handler, mapped, editor, false);
        log_out(app, ALG_CONSOLE_WARN, where + " 的断点已顺延至" +
            (next >= 0 ? "第 " + std::to_string(next + 1) + " 行" : "下一条可执行语句"));
    }
    return mapped;
}

void check_initial_breakpoints(IdeApp& app, const core::DebugStartOptions& opts) {
    auto& target = ensure_debug_subsystem(app).target;
    for (const auto& bp : opts.initial_breakpoints) {
        const auto mapped = check_debug_binding(app, bp.handler_id, bp.stmt_offset);
        if (target.rtc_handler == bp.handler_id && target.rtc_source == bp.stmt_offset) {
            if (mapped == 0xFFFFFFFFu) target = {};
            else target.rtc_source = mapped;
        }
    }
}

bool start_android_source_debug(IdeApp& app, core::BuildRequest& req, std::string& error) {
    auto& dbg = ensure_debug_subsystem(app);
    const auto opts = prepare_source_debug(app);
    if (!dbg.session.start_remote(opts, app.project_doc.raw, req.source_debug_port,
                                  req.source_debug_token, error)) return false;
    check_initial_breakpoints(app, opts);
    return true;
}

bool query_cond_breakpoint_for_active_row(IdeApp& app, std::string& out_expr,
                                          int32_t& out_skip, bool& out_enabled) {
    out_expr.clear();
    out_skip = 0;
    out_enabled = true;
    alg_widget ed = app.active_code_editor();
    if (!ed) return false;
    int32_t r = -1, c = 0;
    algui_code_editor_active_cell(ed, &r, &c);
    uint32_t hid = 0u, off = 0u;
    if (!resolve_code_row_to_source(app, ed, r, hid, off)) return false;
    if (const auto* dbg = find_debug_subsystem(app)) {
        for (const auto& cb : dbg->cond_bps) {
            if (cb.handler_id == hid && cb.stmt_offset == off) {
                out_expr = cb.expr;
                out_skip = cb.skip_count;
                out_enabled = cb.enabled;
                return true;
            }
        }
    }
    return false;
}


void save_cond_breakpoint_for_active_row(IdeApp& app, const std::string& expr_utf8,
                                         int32_t skip_count, bool enabled) {
    alg_widget ed = app.active_code_editor();
    if (!ed) return;
    int32_t r = -1, c = 0;
    algui_code_editor_active_cell(ed, &r, &c);
    const int32_t rc = algui_code_editor_row_count(ed);
    if (r < 0 || r >= rc) return;

    // 确保该行已挂断点标记
    const uint32_t fl = algui_code_editor_row_flags(ed, r);
    if ((fl & ALGUI_CODE_ROW_BREAKPOINT) == 0u) {
        algui_code_editor_set_row_flags(ed, r, fl | ALGUI_CODE_ROW_BREAKPOINT);
    }

    uint32_t hid = 0u, off = 0u;
    if (resolve_code_row_to_source(app, ed, r, hid, off)) {
        auto& dbg = ensure_debug_subsystem(app);
        bool updated = false;
        for (auto& cb : dbg.cond_bps) {
            if (cb.handler_id == hid && cb.stmt_offset == off) {
                cb.expr = expr_utf8;
                cb.skip_count = std::max<int32_t>(0, skip_count);
                cb.enabled = enabled;
                updated = true;
                break;
            }
        }
        if (!updated) {
            dbg.cond_bps.push_back({hid, off, expr_utf8, std::max<int32_t>(0, skip_count), enabled});
        }
        if (dbg.session.is_active()) {
            sync_live_breakpoint_for_row(app, ed, r, true);
            if (enabled) {
                dbg.session.set_breakpoint_condition(hid, off, expr_utf8, std::max<int32_t>(0, skip_count));
            } else {
                dbg.session.remove_breakpoint_condition(hid, off);
            }
        }
    }
    log_out(app, ALG_CONSOLE_INFO,
            "条件断点已保存（第 " + std::to_string(r + 1) + " 行）：条件=(" + expr_utf8 +
            ")，跳过次数=" + std::to_string(std::max<int32_t>(0, skip_count)) +
            (enabled ? " [启用]" : " [禁用]"));
}


void sync_live_breakpoint_for_row(IdeApp& app, alg_widget ed, int32_t row, bool enabled) {
    auto* dbg = find_debug_subsystem(app);
    if (!dbg || !dbg->session.is_active()) return;
    uint32_t hid = 0u, off = 0u;
    if (!resolve_code_row_to_source(app, ed, row, hid, off)) return;
    if (enabled && check_debug_binding(app, hid, off) == 0xFFFFFFFFu) return;
    if (!dbg->session.bind_breakpoint(hid, off, enabled) && enabled) {
        log_out(app, ALG_CONSOLE_WARN, "该行暂无可执行机器码映射，无法实时安装断点");
    }
}


} // namespace easycore_ide
