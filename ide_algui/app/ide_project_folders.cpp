#include "ide_project_io_internal.hpp"
#include "dialogs_assets.h"
#include "dialogs_ide.h"

namespace easycore_ide {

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
    if (is_debug_readonly(app)) return false;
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
    if (is_debug_readonly(app)) return false;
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
    if (is_debug_readonly(app)) return false;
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
    if (is_debug_readonly(app)) return false;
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
    if (is_debug_readonly(app)) return;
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
    if (is_debug_readonly(app)) return;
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
    if (is_debug_readonly(app)) return;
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

} // namespace easycore_ide
