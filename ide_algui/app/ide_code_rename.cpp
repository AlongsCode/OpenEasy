#include "ide_code_workspace_internal.hpp"
#include "ide_core/ide_project_store.hpp"
#include "ide_core/ide_symbol_rename.hpp"
#include "ide_core/ide_text_utils.hpp"
#include "platform/ec_platform_cpp.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace easycore_ide {

namespace {

code_ws_detail::PendingSymbolRename s_pending_symbol_rename;
bool                s_symbol_rename_busy = false;

bool map_decl_kind_to_rename_kind(int32_t dk, core::SymbolRenameKind& out) noexcept {
    switch (dk) {
        case ALGUI_CODE_DECL_SUB:          out = core::SymbolRenameKind::Subroutine;  return true;
        case ALGUI_CODE_DECL_PARAM:        out = core::SymbolRenameKind::Param;       return true;
        case ALGUI_CODE_DECL_LOCAL:        out = core::SymbolRenameKind::LocalVar;    return true;
        case ALGUI_CODE_DECL_ASSEMBLY_VAR: out = core::SymbolRenameKind::AssemblyVar; return true;
        case ALGUI_CODE_DECL_GLOBAL:       out = core::SymbolRenameKind::GlobalVar;   return true;
        case ALGUI_CODE_DECL_DLL_CMD:      out = core::SymbolRenameKind::DllCommand;  return true;
        case ALGUI_CODE_DECL_CONSTANT:
        case ALGUI_CODE_DECL_RESOURCE:     out = core::SymbolRenameKind::Constant;    return true;
        case ALGUI_CODE_DECL_DATA_TYPE:
        case ALGUI_CODE_DECL_CLASS:        out = core::SymbolRenameKind::DataType;    return true;
        default:                           return false;
    }
}

bool rename_collides_in_editor_scope(alg_widget ed, int32_t edited_row, int32_t decl_kind,
                                     std::string_view new_name) {
    const int32_t rc = algui_code_editor_row_count(ed);
    if (decl_kind == ALGUI_CODE_DECL_PARAM || decl_kind == ALGUI_CODE_DECL_LOCAL) {
        int32_t sub_start = edited_row;
        while (sub_start > 0 && algui_code_editor_row_decl_kind(ed, sub_start) != ALGUI_CODE_DECL_SUB) {
            --sub_start;
        }
        int32_t sub_end = edited_row + 1;
        while (sub_end < rc && algui_code_editor_row_decl_kind(ed, sub_end) != ALGUI_CODE_DECL_SUB) {
            ++sub_end;
        }
        for (int32_t r = sub_start + 1; r < sub_end; ++r) {
            if (r == edited_row) continue;
            const int32_t rk = algui_code_editor_row_decl_kind(ed, r);
            if (rk != ALGUI_CODE_DECL_PARAM && rk != ALGUI_CODE_DECL_LOCAL) continue;
            const char* t = algui_code_editor_cell_text(ed, r, 0);
            if (t && core::rename_ident_equals(core::trim_ascii_sv(t), new_name)) return true;
        }
        return false;
    }
    if (decl_kind == ALGUI_CODE_DECL_CLASS) return false;
    for (int32_t r = 0; r < rc; ++r) {
        if (r == edited_row) continue;
        const int32_t rk = algui_code_editor_row_decl_kind(ed, r);
        const bool same_group = (rk == decl_kind) ||
            ((decl_kind == ALGUI_CODE_DECL_CONSTANT || decl_kind == ALGUI_CODE_DECL_RESOURCE) &&
             (rk == ALGUI_CODE_DECL_CONSTANT || rk == ALGUI_CODE_DECL_RESOURCE));
        if (!same_group) continue;
        const char* t = algui_code_editor_cell_text(ed, r, 0);
        if (t && core::rename_ident_equals(core::trim_ascii_sv(t), new_name)) return true;
    }
    return false;
}

bool replace_editor_source_preserving_marks(alg_widget target_ed, const std::string& next_src) {
    const int32_t old_rc = algui_code_editor_row_count(target_ed);
    std::vector<uint32_t> saved_flags(static_cast<size_t>(std::max(0, old_rc)), 0u);
    for (int32_t r = 0; r < old_rc; ++r) {
        saved_flags[static_cast<size_t>(r)] = algui_code_editor_row_flags(target_ed, r);
    }
    int32_t err_ln = 0;
    if (!algui_code_editor_replace_source_undoable(target_ed, next_src.c_str(), &err_ln)) {
        return false;
    }
    const int32_t new_rc = algui_code_editor_row_count(target_ed);
    const int32_t n = std::min(old_rc, new_rc);
    for (int32_t r = 0; r < n; ++r) {
        if (saved_flags[static_cast<size_t>(r)] != 0u) {
            algui_code_editor_set_row_flags(target_ed, r, saved_flags[static_cast<size_t>(r)]);
        }
    }
    return true;
}

std::string synchronize_renamed_assembly(IdeApp& app, alg_widget owner_ed,
                                        const code_ws_detail::PendingSymbolRename& pending,
                                        const std::string& new_name) {
    if (pending.old_name.empty() || new_name.empty() || pending.old_name == new_name) return {};
    if (!core::is_valid_rename_identifier(pending.old_name) ||
        !core::is_valid_rename_identifier(new_name)) {
        return {};
    }
    const DocTabInfo* owner_tab = find_doc_tab_for_editor(app, owner_ed);
    if (!owner_tab || owner_tab->asm_index < 0) return {};
    const size_t ai = static_cast<size_t>(owner_tab->asm_index);
    if (ai >= app.project_doc.raw.program.assemblies.size()) return {};
    auto& asms = app.project_doc.raw.program.assemblies;
    if (!core::rename_ident_equals(asms[ai].name, pending.old_name)) return {};
    for (size_t i = 0; i < asms.size(); ++i) {
        if (i == ai) continue;
        if (core::rename_ident_equals(asms[i].name, new_name)) return {};
    }
    asms[ai].name = new_name;
    app.project_doc.dirty = true;
    for (size_t i = 0; i < app.doc_list.size(); ++i) {
        if (app.doc_list[i].editor == owner_ed) {
            app.doc_list[i].title = new_name;
            sync_doc_tab_dirty_ui(app, i);
            break;
        }
    }
    refresh_locate_toolbar(app);
    populate_program_tree(app);
    return "已重命名程序集「" + pending.old_name + "」→「" + new_name + "」";
}

std::string synchronize_renamed_symbol(IdeApp& app, alg_widget owner_ed,
                                       const code_ws_detail::PendingSymbolRename& pending,
                                       const std::string& new_name) {
    core::SymbolRenameKind rkind = core::SymbolRenameKind::Subroutine;
    if (!map_decl_kind_to_rename_kind(pending.decl_kind, rkind)) return {};
    if (pending.old_name.empty() || new_name.empty() || pending.old_name == new_name) return {};
    if (!core::is_valid_rename_identifier(pending.old_name) ||
        !core::is_valid_rename_identifier(new_name)) {
        return {};
    }
    if (rename_collides_in_editor_scope(owner_ed, pending.row, pending.decl_kind, new_name)) {
        return {};
    }

    const DocTabInfo* owner_tab = find_doc_tab_for_editor(app, owner_ed);
    uint32_t owner_asm_id = 0u;
    std::string owner_asm_name;
    bool owner_is_class = false;
    if (owner_tab && owner_tab->asm_index >= 0 &&
        static_cast<size_t>(owner_tab->asm_index) < app.project_doc.raw.program.assemblies.size()) {
        const auto& a = app.project_doc.raw.program.assemblies[static_cast<size_t>(owner_tab->asm_index)];
        owner_asm_id = a.id;
        owner_asm_name = a.name;
        owner_is_class = a.IsClass();
    } else if (algui_code_editor_row_count(owner_ed) > 0) {
        const int32_t k0 = algui_code_editor_row_decl_kind(owner_ed, 0);
        if (k0 == ALGUI_CODE_DECL_CLASS || k0 == ALGUI_CODE_DECL_ASSEMBLY) {
            owner_is_class = (k0 == ALGUI_CODE_DECL_CLASS);
            if (const char* t = algui_code_editor_cell_text(owner_ed, 0, 0)) {
                owner_asm_name = std::string(core::trim_ascii_sv(t));
            }
        }
    }

    core::SymbolRenameRequest req;
    req.kind = rkind;
    req.old_name = pending.old_name;
    req.new_name = new_name;
    req.owner_assembly = owner_asm_name;
    req.owner_is_class = owner_is_class;
    req.enclosing_sub = pending.enclosing_sub;

    const bool cross_assembly =
        (rkind == core::SymbolRenameKind::Subroutine && !owner_is_class) ||
        rkind == core::SymbolRenameKind::GlobalVar ||
        rkind == core::SymbolRenameKind::DllCommand ||
        rkind == core::SymbolRenameKind::Constant ||
        rkind == core::SymbolRenameKind::DataType;

    struct BusyGuard {
        bool& flag;
        explicit BusyGuard(bool& f) : flag(f) { flag = true; }
        ~BusyGuard() { flag = false; }
    } guard(s_symbol_rename_busy);

    int32_t total_refs = 0;
    int32_t touched_docs = 0;
    bool raw_decl_renamed = false;

    // 1. 同步更新内存工程模型中的声明名称（保留原 ID，所有已编译未打开程序集的字节码引用立即生效）。
    if (app.project_doc.loaded) {
        if (rkind == core::SymbolRenameKind::Subroutine && owner_asm_id != 0u) {
            for (auto& h : app.project_doc.raw.program.handlers) {
                if (h.assembly == owner_asm_id && core::rename_ident_equals(h.name, req.old_name)) {
                    h.name = new_name;
                    raw_decl_renamed = true;
                    break;
                }
            }
        } else if (rkind == core::SymbolRenameKind::GlobalVar) {
            for (auto& g : app.project_doc.raw.program.globals) {
                if (core::rename_ident_equals(g.name, req.old_name)) {
                    g.name = new_name;
                    raw_decl_renamed = true;
                    break;
                }
            }
        } else if (rkind == core::SymbolRenameKind::DllCommand) {
            for (auto& d : app.project_doc.raw.program.dllCommands) {
                if (core::rename_ident_equals(d.name, req.old_name)) {
                    d.name = new_name;
                    raw_decl_renamed = true;
                    break;
                }
            }
        } else if (rkind == core::SymbolRenameKind::Constant) {
            for (auto& c : app.project_doc.raw.resource.constants) {
                if (core::rename_ident_equals(c.name, req.old_name)) {
                    c.name = new_name;
                    raw_decl_renamed = true;
                    break;
                }
            }
        } else if (rkind == core::SymbolRenameKind::DataType) {
            if (pending.decl_kind == ALGUI_CODE_DECL_DATA_TYPE) {
                for (auto& dt : app.project_doc.raw.program.dataTypes) {
                    if (core::rename_ident_equals(dt.name, req.old_name)) {
                        dt.name = new_name;
                        raw_decl_renamed = true;
                        break;
                    }
                }
            } else if (pending.decl_kind == ALGUI_CODE_DECL_CLASS && owner_asm_id != 0u) {
                for (auto& a : app.project_doc.raw.program.assemblies) {
                    if (a.id == owner_asm_id && core::rename_ident_equals(a.name, req.old_name)) {
                        a.name = new_name;
                        raw_decl_renamed = true;
                        break;
                    }
                }
            }
        }
        if (raw_decl_renamed) {
            app.project_doc.dirty = true;
        }
    }

    // 2. 更新所有已打开的代码页（当前页 + 其他打开页签）
    std::unordered_set<size_t> open_asm_indices;
    for (size_t i = 0; i < app.doc_list.size(); ++i) {
        auto& d = app.doc_list[i];
        if (d.kind != DocTabInfo::Kind::Code || !d.editor) continue;
        if (d.asm_index >= 0) {
            open_asm_indices.insert(static_cast<size_t>(d.asm_index));
        }
        const bool is_owner = (d.editor == owner_ed);
        if (!is_owner && !cross_assembly) continue;

        if (d.asm_index >= 0) {
            const std::string src = export_code_editor_utf8(d.editor);
            const auto r = core::rename_symbol_in_assembly_source(src, req, is_owner);
            if (r.changed && r.replacements > 0 &&
                replace_editor_source_preserving_marks(d.editor, r.source_utf8)) {
                mark_code_editor_unsaved(app, d.editor);
                total_refs += r.replacements;
                ++touched_docs;
            }
        } else if (rkind == core::SymbolRenameKind::DataType &&
                   (d.key == "code:globals" || d.key == "code:datatypes" || d.key == "code:dll")) {
            const std::string src = export_code_editor_utf8(d.editor);
            const auto r = core::rename_type_in_decl_table_source(src, req.old_name, req.new_name);
            if (r.changed && r.replacements > 0 &&
                replace_editor_source_preserving_marks(d.editor, r.source_utf8)) {
                mark_code_editor_unsaved(app, d.editor);
                if (!is_owner) {
                    (void)code_ws_detail::live_commit_decl_table_to_raw(app, d.key, d.editor, true);
                }
                total_refs += r.replacements;
                ++touched_docs;
            }
        }
    }

    // 3. 对尚未打开的惰性 Easy 程序集或含待预编译语句(0x6A)的程序集，按词法同步替换后写回
    if (cross_assembly && app.project_doc.loaded) {
        const auto& asms = app.project_doc.raw.program.assemblies;
        for (size_t ai = 0; ai < asms.size(); ++ai) {
            if (open_asm_indices.count(ai) > 0u) continue;
            const uint32_t asm_id = asms[ai].id;
            const bool deferred = core::is_deferred_ez_assembly(app.project_doc.path_utf8, asm_id);
            bool has_pending = deferred;
            if (!has_pending) {
                for (const auto& h : app.project_doc.raw.program.handlers) {
                    if (h.assembly == asm_id && core::count_pending_statements(h) > 0u) {
                        has_pending = true;
                        break;
                    }
                }
            }
            if (!has_pending) continue;

            const std::string asm_src = ec::core::format_assembly_source(app.project_doc.raw, ai, &app.sdk_meta);
            const auto r = core::rename_symbol_in_assembly_source(asm_src, req, /*is_owner_assembly=*/false);
            if (r.changed && r.replacements > 0) {
                core::CodeCommitResult cres;
                const bool committed = core::commit_assembly_source(
                    app.project_doc.raw, ai, r.source_utf8, app.sdk_meta, cres,
                    core::StatementPolicy::PreservePending);
                if (committed && cres.ok && deferred) {
                    core::clear_deferred_ez_assembly(app.project_doc.path_utf8, asm_id);
                }
                app.project_doc.dirty = true;
                total_refs += r.replacements;
                ++touched_docs;
            }
        }
    }

    // 4. 刷新导航栏、程序树与全局高亮词表
    if (pending.decl_kind == ALGUI_CODE_DECL_CLASS && owner_tab) {
        for (size_t i = 0; i < app.doc_list.size(); ++i) {
            if (app.doc_list[i].editor == owner_ed) {
                app.doc_list[i].title = new_name;
                sync_doc_tab_dirty_ui(app, i);
                break;
            }
        }
    }
    if (pending.decl_kind == ALGUI_CODE_DECL_SUB || pending.decl_kind == ALGUI_CODE_DECL_CLASS) {
        refresh_locate_toolbar(app);
    }
    if (raw_decl_renamed) {
        populate_program_tree(app);
        sync_global_word_list(app);
    }

    if (total_refs > 0) {
        std::string msg = "已同步重命名符号「" + pending.old_name + "」→「" + new_name +
                          "」（更新 " + std::to_string(total_refs) + " 处引用";
        if (touched_docs > 1) {
            msg += "，涉及 " + std::to_string(touched_docs) + " 个代码页";
        }
        msg += "）";
        log_out(app, ALG_CONSOLE_INFO, msg);
        return msg;
    }
    return {};
}

} // namespace

namespace code_ws_detail {

// 声明名称变更后，按易语言作用域与局部遮蔽规则自动同步所有打开页签及工程未打开程序集中的符号引用。
// 将声明表代码页（数据类型/全局变量/DLL命令/常量/资源）当前源码立即提交到内存工程模型。
bool live_commit_decl_table_to_raw(IdeApp& app, const std::string& key, alg_widget ed,
                                   bool mark_dirty) {
    if (!ed || !app.has_loaded_project) return false;
    if (key != "code:datatypes" && key != "code:globals" && key != "code:dll" &&
        key != "code:constants" && key != "code:resources") {
        return false;
    }
    const std::string src = export_code_editor_utf8(ed);
    core::CodeCommitResult cr;
    bool committed = false;
    if (key == "code:datatypes") {
        committed = core::commit_datatypes_source(app.project_doc.raw, src, app.sdk_meta, cr);
    } else if (key == "code:globals") {
        committed = core::commit_globals_source(app.project_doc.raw, src, app.sdk_meta, cr);
    } else if (key == "code:dll") {
        committed = core::commit_dll_commands_source(app.project_doc.raw, src, app.sdk_meta, cr);
    } else if (key == "code:constants") {
        committed = core::commit_constants_source(
            app.project_doc.raw, edk::ids::ResourceKind::Constant, src, cr, &app.sdk_meta);
    } else if (key == "code:resources") {
        committed = core::commit_resources_source(app.project_doc.raw, src, cr);
    }
    if (committed && cr.ok) {
        if (mark_dirty) app.project_doc.dirty = true;
        return true;
    }
    return false;
}

bool is_symbol_rename_busy() noexcept {
    return s_symbol_rename_busy;
}

void capture_pending_symbol_rename(alg_widget ed, int32_t row, int32_t col) {
    if (s_symbol_rename_busy || col != 0 || row < 0 || row >= algui_code_editor_row_count(ed)) return;
    const int32_t dk = algui_code_editor_row_decl_kind(ed, row);
    core::SymbolRenameKind dummy{};
    if (map_decl_kind_to_rename_kind(dk, dummy) || dk == ALGUI_CODE_DECL_ASSEMBLY) {
        const char* old_c = algui_code_editor_cell_text(ed, row, 0);
        const std::string old_s = old_c ? std::string(core::trim_ascii_sv(old_c)) : std::string{};
        if (!old_s.empty()) {
            s_pending_symbol_rename.editor = ed;
            s_pending_symbol_rename.row = row;
            s_pending_symbol_rename.col = col;
            s_pending_symbol_rename.decl_kind = dk;
            s_pending_symbol_rename.old_name = old_s;
            s_pending_symbol_rename.enclosing_sub =
                (dk == ALGUI_CODE_DECL_PARAM || dk == ALGUI_CODE_DECL_LOCAL)
                    ? find_enclosing_sub_name(ed, row)
                    : std::string{};
        } else {
            s_pending_symbol_rename = {};
        }
    } else {
        s_pending_symbol_rename = {};
    }
}

void clear_pending_symbol_rename_for_editor(alg_widget ed) {
    if (s_pending_symbol_rename.editor == ed) s_pending_symbol_rename = {};
}

PendingSymbolRename take_pending_symbol_rename() {
    PendingSymbolRename out = std::move(s_pending_symbol_rename);
    s_pending_symbol_rename = {};
    return out;
}

std::string apply_pending_symbol_rename(IdeApp& app, alg_widget ed, int32_t row, int32_t col,
                                        const PendingSymbolRename& pending,
                                        const char* committed_text) {
    if (pending.editor != ed || pending.row != row || pending.col != col ||
        is_debug_readonly(app) || app.safe_view_only) {
        return {};
    }
    const char* cur_c = (row >= 0 && row < algui_code_editor_row_count(ed))
        ? algui_code_editor_cell_text(ed, row, 0) : nullptr;
    const std::string new_name = cur_c ? std::string(core::trim_ascii_sv(cur_c))
        : (committed_text ? std::string(core::trim_ascii_sv(committed_text)) : std::string{});
    if (pending.decl_kind == ALGUI_CODE_DECL_ASSEMBLY) {
        return synchronize_renamed_assembly(app, ed, pending, new_name);
    }
    return synchronize_renamed_symbol(app, ed, pending, new_name);
}

} // namespace code_ws_detail

std::string synchronize_renamed_form_unit(IdeApp& app, size_t form_idx, uint32_t unit_id,
                                          const std::string& old_name, const std::string& new_name) {
    if (!app.project_doc.loaded || app.safe_view_only || is_debug_readonly(app)) return {};
    if (old_name.empty() || new_name.empty() || old_name == new_name) return {};
    if (!core::is_valid_rename_identifier(old_name) || !core::is_valid_rename_identifier(new_name)) return {};

    auto& raw = app.project_doc.raw;
    if (form_idx >= raw.resource.forms.size()) return {};
    auto& form = raw.resource.forms[form_idx];
    const std::string form_name = form.name;

    // 同步内存工程中的组件名称（即使设计器尚未 flush 也能保证与已保存项一致）
    for (auto& u : form.units) {
        if ((unit_id != 0u && u.id == unit_id) || (unit_id == 0u && core::rename_ident_equals(u.name, old_name))) {
            u.name = new_name;
            break;
        }
    }

    const size_t win_asm_idx = core::assembly_index_for_form(raw, form);
    const uint32_t win_asm_id =
        (win_asm_idx < raw.program.assemblies.size()) ? raw.program.assemblies[win_asm_idx].id : 0u;
    const std::string win_asm_name =
        (win_asm_idx < raw.program.assemblies.size()) ? raw.program.assemblies[win_asm_idx].name : std::string{};

    struct BusyGuard {
        bool& flag;
        explicit BusyGuard(bool& f) : flag(f) { flag = true; }
        ~BusyGuard() { flag = false; }
    } guard(s_symbol_rename_busy);

    int32_t total_handlers = 0;
    int32_t total_refs = 0;
    int32_t touched_docs = 0;
    std::vector<std::pair<std::string, std::string>> renamed_handlers;
    auto record_handler_rename = [&](const std::string& oh, const std::string& nh) {
        for (const auto& [a, b] : renamed_handlers) {
            if (core::rename_ident_equals(a, oh)) return;
        }
        renamed_handlers.emplace_back(oh, nh);
    };

    // 1. 先同步已打开的所属窗口代码页（含尚未提交到 raw 的新生成事件子程序）
    std::unordered_set<size_t> open_asm_indices;
    bool owner_tab_open = false;
    for (size_t i = 0; i < app.doc_list.size(); ++i) {
        auto& d = app.doc_list[i];
        if (d.kind != DocTabInfo::Kind::Code || !d.editor || d.asm_index < 0) continue;
        const auto ai = static_cast<size_t>(d.asm_index);
        open_asm_indices.insert(ai);
        if (ai != win_asm_idx) continue;
        owner_tab_open = true;

        const std::string src = export_code_editor_utf8(d.editor);
        const auto r = core::rename_form_unit_in_assembly_source(src, form_name, old_name, new_name, true);
        if (r.changed && replace_editor_source_preserving_marks(d.editor, r.source_utf8)) {
            mark_code_editor_unsaved(app, d.editor);
            total_handlers += r.event_handlers_renamed;
            total_refs += r.ref_replacements;
            ++touched_docs;
            for (const auto& [oh, nh] : r.renamed_handlers) record_handler_rename(oh, nh);
        }
    }

    // 2. 同步内存工程模型 raw.program.handlers 中的事件子程序名（覆盖未打开窗口代码页及已提交模型）
    if (win_asm_id != 0u) {
        const std::string old_prefix = "_" + old_name + "_";
        const std::string new_prefix = "_" + new_name + "_";
        auto raw_sub_exists = [&](std::string_view cand, uint32_t self_id) {
            for (const auto& other : raw.program.handlers) {
                if (other.assembly == win_asm_id && other.id != self_id &&
                    core::rename_ident_equals(other.name, cand)) {
                    return true;
                }
            }
            return false;
        };
        for (auto& h : raw.program.handlers) {
            if (h.assembly != win_asm_id) continue;
            if (h.name.size() > old_prefix.size() &&
                core::rename_ident_equals(std::string_view(h.name).substr(0, old_prefix.size()), old_prefix)) {
                const std::string target = new_prefix + h.name.substr(old_prefix.size());
                if (!raw_sub_exists(target, h.id)) {
                    const std::string old_h = h.name;
                    h.name = target;
                    record_handler_rename(old_h, target);
                    if (!owner_tab_open) ++total_handlers;
                }
            }
        }
    }

    // 3. 同步其余已打开的代码页中的跨窗体引用（窗口名.旧组件名）及对已改名事件子程序的调用
    for (size_t i = 0; i < app.doc_list.size(); ++i) {
        auto& d = app.doc_list[i];
        if (d.kind != DocTabInfo::Kind::Code || !d.editor || d.asm_index < 0) continue;
        if (static_cast<size_t>(d.asm_index) == win_asm_idx) continue;

        std::string cur = export_code_editor_utf8(d.editor);
        bool doc_changed = false;
        int32_t doc_refs = 0;
        const auto r = core::rename_form_unit_in_assembly_source(cur, form_name, old_name, new_name, false);
        if (r.changed) {
            cur = r.source_utf8;
            doc_changed = true;
            doc_refs += r.ref_replacements;
        }
        for (const auto& [oh, nh] : renamed_handlers) {
            core::SymbolRenameRequest sreq;
            sreq.kind = core::SymbolRenameKind::Subroutine;
            sreq.old_name = oh;
            sreq.new_name = nh;
            sreq.owner_assembly = win_asm_name;
            const auto sr = core::rename_symbol_in_assembly_source(cur, sreq, false);
            if (sr.changed && sr.replacements > 0) {
                cur = sr.source_utf8;
                doc_changed = true;
                doc_refs += sr.replacements;
            }
        }
        if (doc_changed && replace_editor_source_preserving_marks(d.editor, cur)) {
            mark_code_editor_unsaved(app, d.editor);
            total_refs += doc_refs;
            ++touched_docs;
        }
    }

    // 4. 同步未打开的惰性 Easy 程序集或含待预编译语句(0x6A)的程序集
    const auto& asms = raw.program.assemblies;
    for (size_t ai = 0; ai < asms.size(); ++ai) {
        if (open_asm_indices.count(ai) > 0u) continue;
        const uint32_t asm_id = asms[ai].id;
        const bool deferred = core::is_deferred_ez_assembly(app.project_doc.path_utf8, asm_id);
        bool has_pending = deferred;
        if (!has_pending) {
            for (const auto& h : raw.program.handlers) {
                if (h.assembly == asm_id && core::count_pending_statements(h) > 0u) {
                    has_pending = true;
                    break;
                }
            }
        }
        if (!has_pending) continue;

        const bool is_owner = (ai == win_asm_idx);
        std::string cur = ec::core::format_assembly_source(raw, ai, &app.sdk_meta);
        bool asm_changed = false;
        int32_t asm_refs = 0;
        const auto r = core::rename_form_unit_in_assembly_source(cur, form_name, old_name, new_name, is_owner);
        if (r.changed) {
            cur = r.source_utf8;
            asm_changed = true;
            asm_refs += r.ref_replacements;
            if (is_owner) {
                for (const auto& [oh, nh] : r.renamed_handlers) record_handler_rename(oh, nh);
                if (total_handlers == 0) total_handlers += r.event_handlers_renamed;
            }
        }
        for (const auto& [oh, nh] : renamed_handlers) {
            core::SymbolRenameRequest sreq;
            sreq.kind = core::SymbolRenameKind::Subroutine;
            sreq.old_name = oh;
            sreq.new_name = nh;
            sreq.owner_assembly = win_asm_name;
            const auto sr = core::rename_symbol_in_assembly_source(cur, sreq, is_owner);
            if (sr.changed && sr.replacements > 0) {
                cur = sr.source_utf8;
                asm_changed = true;
                asm_refs += sr.replacements;
            }
        }
        if (asm_changed) {
            core::CodeCommitResult cres;
            const bool committed = core::commit_assembly_source(
                raw, ai, cur, app.sdk_meta, cres, core::StatementPolicy::PreservePending);
            if (committed && cres.ok && deferred) {
                core::clear_deferred_ez_assembly(app.project_doc.path_utf8, asm_id);
            }
            total_refs += asm_refs;
            ++touched_docs;
        }
    }

    app.project_doc.dirty = true;
    refresh_prop_event_combo(app);
    refresh_locate_toolbar(app);
    populate_program_tree(app);
    sync_global_word_list(app);

    if (total_handlers > 0 || total_refs > 0) {
        std::string msg = "已同步重命名组件「" + old_name + "」→「" + new_name + "」（";
        if (total_handlers > 0) {
            msg += "事件子程序 " + std::to_string(total_handlers) + " 个";
            if (total_refs > 0) msg += "，";
        }
        if (total_refs > 0) {
            msg += "引用 " + std::to_string(total_refs) + " 处";
        }
        if (touched_docs > 1) {
            msg += "，涉及 " + std::to_string(touched_docs) + " 个代码页";
        }
        msg += "）";
        log_out(app, ALG_CONSOLE_INFO, msg);
        return msg;
    }
    return {};
}

uint32_t resolve_resource_id_at_row(IdeApp& app, alg_widget ed, int32_t row) {
    if (!ed || row < 0 || !app.has_loaded_project) return 0u;
    if (algui_code_editor_row_decl_kind(ed, row) != ALGUI_CODE_DECL_RESOURCE) return 0u;
    for (auto& tab : app.doc_list) {
        if (tab.kind == DocTabInfo::Kind::Code && tab.key == "code:resources" &&
            tab.editor == ed && tab.dirty) {
            const std::string src = export_code_editor_utf8(ed);
            core::CodeCommitResult cr;
            if (core::commit_resources_source(app.project_doc.raw, src, cr) && cr.ok) {
                tab.dirty = false;
                tab.unsaved = true;
                app.project_doc.dirty = true;
                populate_program_tree(app);
            }
            break;
        }
    }
    const char* cname_raw = algui_code_editor_cell_text(ed, row, 0);
    const std::string_view name = cname_raw ? core::trim_ascii_sv(cname_raw) : std::string_view{};
    if (!name.empty()) {
        for (const auto& c : app.project_doc.raw.resource.constants) {
            if (c.hidden) continue;
            if (c.kind != edk::ids::ResourceKind::Picture &&
                c.kind != edk::ids::ResourceKind::Sound) {
                continue;
            }
            if (c.name == name) return c.id;
        }
    }
    size_t ordinal = 0u;
    for (int32_t r = 0; r < row; ++r) {
        if (algui_code_editor_row_decl_kind(ed, r) == ALGUI_CODE_DECL_RESOURCE) {
            ++ordinal;
        }
    }
    size_t seen = 0u;
    for (const auto& c : app.project_doc.raw.resource.constants) {
        if (c.hidden) continue;
        if (c.kind != edk::ids::ResourceKind::Picture &&
            c.kind != edk::ids::ResourceKind::Sound) {
            continue;
        }
        if (seen == ordinal) return c.id;
        ++seen;
    }
    return 0u;
}

bool focus_resource_row_by_id(IdeApp& app, uint32_t res_id) {
    if (!app.has_loaded_project || res_id == 0u) return false;
    std::string rname;
    for (const auto& c : app.project_doc.raw.resource.constants) {
        if (c.id == res_id && !c.hidden &&
            (c.kind == edk::ids::ResourceKind::Picture || c.kind == edk::ids::ResourceKind::Sound)) {
            rname = c.name;
            break;
        }
    }
    if (rname.empty()) return false;
    open_doc_by_key(app, "code:resources");
    alg_widget ed = app.active_code_editor();
    if (!ed) return false;
    const int32_t rc = algui_code_editor_row_count(ed);
    for (int32_t r = 0; r < rc; ++r) {
        if (algui_code_editor_row_decl_kind(ed, r) != ALGUI_CODE_DECL_RESOURCE) continue;
        const char* c0 = algui_code_editor_cell_text(ed, r, 0);
        const std::string_view nm = c0 ? core::trim_ascii_sv(c0) : std::string_view{};
        if (nm == rname) {
            algui_code_editor_select_row(ed, r);
            algui_code_editor_scroll_to_row(ed, r);
            return true;
        }
    }
    return false;
}

void refresh_resource_duplicate_marks(IdeApp& app) {
    if (!app.has_loaded_project) return;
    constexpr const char* kDupDiagCode = "W7001";
    std::erase_if(app.build_diagnostics, [&](const core::BuildDiagnostic& bd) {
        return bd.code == kDupDiagCode;
    });

    std::unordered_map<std::string, std::vector<std::string>> names_by_hash;
    std::unordered_map<std::string, std::string> hash_by_name;
    for (const auto& c : app.project_doc.raw.resource.constants) {
        if (c.hidden) continue;
        if (c.kind != edk::ids::ResourceKind::Picture && c.kind != edk::ids::ResourceKind::Sound) continue;
        const auto sp = core::binary_resource_payload_span(c);
        if (sp.size() == 0) continue;
        const std::string h = ec::platform::md5_hex(
            std::string_view(reinterpret_cast<const char*>(sp.data()), sp.size()));
        names_by_hash[h].push_back(c.name);
        hash_by_name[c.name] = h;
    }
    std::unordered_map<std::string, bool> dup_by_name;
    for (const auto& kv : names_by_hash) {
        if (kv.second.size() < 2) continue;
        for (const auto& n : kv.second) dup_by_name[n] = true;
    }
    const std::string proj_name = app.project_doc.raw.userInfo.programName.empty()
                                      ? std::string("当前工程")
                                      : app.project_doc.raw.userInfo.programName;
    for (auto& d : app.doc_list) {
        if (d.kind != DocTabInfo::Kind::Code || d.key != "code:resources" || !d.editor) continue;
        const int32_t rc = algui_code_editor_row_count(d.editor);
        for (int32_t r = 0; r < rc; ++r) {
            if (algui_code_editor_row_decl_kind(d.editor, r) != ALGUI_CODE_DECL_RESOURCE) continue;
            const char* c0 = algui_code_editor_cell_text(d.editor, r, 0);
            const std::string nm = c0 ? std::string(core::trim_ascii_sv(c0)) : std::string{};
            auto hit = hash_by_name.find(nm);
            if (hit == hash_by_name.end()) continue;
            if (dup_by_name[nm] != true) continue;
            const auto& group = names_by_hash[hit->second];
            std::string others;
            for (const auto& n : group) {
                if (n == nm) continue;
                if (!others.empty()) others += "、";
                others += "「" + n + "」";
            }
            core::BuildDiagnostic bd;
            bd.kind = 1;
            bd.code = kDupDiagCode;
            bd.message = "资源内容重复：与 " + others + " 内容相同（MD5 " + hit->second.substr(0, 8) + "）";
            bd.project = proj_name;
            bd.file = d.title;
            bd.line = r + 1;
            app.build_diagnostics.push_back(std::move(bd));
        }
        apply_build_diagnostics_to_editor(app, d);
    }
    rebuild_error_list(app);
}

void reload_open_constants_tab(IdeApp& app) {
    const std::string fresh = ec::core::format_constants_source(app.project_doc.raw, edk::ids::ResourceKind::Constant);
    for (auto& d : app.doc_list) {
        if (d.kind == DocTabInfo::Kind::Code && d.key == "code:constants" && d.editor != 0) {
            int32_t prev_row = -1, prev_col = -1;
            (void)algui_code_editor_active_cell(d.editor, &prev_row, &prev_col);
            algui::CodeEditor(d.editor).load_source(fresh.c_str());
            if (prev_row >= 0 && prev_row < algui_code_editor_row_count(d.editor)) {
                algui_code_editor_focus_cell(d.editor, prev_row, prev_col >= 0 ? prev_col : 1, 0);
                algui_code_editor_scroll_to_row(d.editor, prev_row);
            }
            d.dirty = false;
            d.unsaved = true;
        }
    }
}

void reload_open_resources_tab(IdeApp& app) {
    const std::string fresh = ec::core::format_resources_source(app.project_doc.raw);
    for (auto& d : app.doc_list) {
        if (d.kind == DocTabInfo::Kind::Code && d.key == "code:resources" && d.editor != 0) {
            int32_t prev_row = -1, prev_col = -1;
            (void)algui_code_editor_active_cell(d.editor, &prev_row, &prev_col);
            algui::CodeEditor(d.editor).load_source(fresh.c_str());
            if (prev_row >= 0 && prev_row < algui_code_editor_row_count(d.editor)) {
                algui_code_editor_focus_cell(d.editor, prev_row, prev_col >= 0 ? prev_col : 1, 0);
                algui_code_editor_scroll_to_row(d.editor, prev_row);
            }
            d.dirty = false;
            d.unsaved = true;
        }
    }
    refresh_resource_duplicate_marks(app);
}

} // namespace easycore_ide
