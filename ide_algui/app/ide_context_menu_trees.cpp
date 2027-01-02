#include "ide_context_menu_internal.hpp"
#include "dialogs_assets.h"
#include "dialogs_config.h"
#include "dialogs_debug.h"
#include "ide_mobile_designer.hpp"
#include "ide_universal_designer.hpp"
#include "ide_core/ide_plugin_contributes.hpp"
#include <eobjparse/universal_controls.hpp>
#include <platform/ec_platform.h>

#include <filesystem>
#include <functional>
#include <string>
#include <unordered_set>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace easycore_ide {

int32_t show_prog_tree_context_menu(IdeApp& app, int32_t node_id, float wx, float wy) {
    alg_widget m = prepare_context_menu(app);
    if (!m) return 0;

    const bool ro = app.safe_view_only || is_debug_readonly(app) || !app.has_loaded_project;
    auto add_move_to_folder_submenu = [&](uint32_t member_id) {
        if (!app.has_loaded_project || member_id == 0u) return;
        const int32_t sub_id = ctx_menu_add(app, -1, "移动到文件夹", "", ro ? ALGUI_MENU_ITEM_DISABLED : 0, nullptr);
        if (sub_id < 0 || ro) return;
        const uint32_t cur_folder = folder_index_of_member(app, member_id);
        const auto& groups = app.project_doc.raw.editFilter.groups;
        if (!groups.empty()) {
            std::unordered_set<uint32_t> valid_ids;
            for (const auto& g : groups) {
                if (g.index != 0u) valid_ids.insert(g.index);
            }
            auto norm_parent = [&](const eobjparse::sections::FolderGroup& g) -> uint32_t {
                return (g.parentIndex != 0u && g.parentIndex != g.index && valid_ids.contains(g.parentIndex))
                           ? g.parentIndex
                           : 0u;
            };
            std::unordered_set<uint32_t> visited;
            std::function<void(uint32_t, int)> add_level = [&](uint32_t p_idx, int depth) {
                for (const auto& g : groups) {
                    if (g.index == 0u || norm_parent(g) != p_idx) continue;
                    if (!visited.insert(g.index).second) continue;
                    std::string item_lbl;
                    for (int d = 0; d < depth; ++d) item_lbl += "  ";
                    if (g.index == cur_folder) item_lbl += "✓ ";
                    item_lbl += g.name.empty() ? ("文件夹" + std::to_string(g.index)) : g.name;
                    const uint32_t target_idx = g.index;
                    ctx_menu_add(app, sub_id, item_lbl.c_str(), "", 0, [&app, member_id, target_idx]() {
                        std::string err;
                        if (!apply_move_member_to_folder(app, member_id, target_idx, &err) && !err.empty()) {
                            log_out(app, ALG_CONSOLE_WARN, err);
                        }
                    });
                    add_level(g.index, depth + 1);
                }
            };
            add_level(0u, 0);
            if (cur_folder != 0u) {
                algui_menu_add_separator(m, sub_id);
                ctx_menu_add(app, sub_id, "移出文件夹（回到根级）", "", 0, [&app, member_id]() {
                    std::string err;
                    if (!apply_move_member_to_folder(app, member_id, 0u, &err) && !err.empty()) {
                        log_out(app, ALG_CONSOLE_WARN, err);
                    }
                });
            }
            algui_menu_add_separator(m, sub_id);
        }
        ctx_menu_add(app, sub_id, "新建文件夹并移入...", "", 0, [&app, member_id]() {
            create_folder_cmd(app, 0u, member_id);
        });
    };

    if (app.prog_tree && node_id >= 0) algui_tree_set_selected(app.prog_tree, node_id);
    if (node_id >= 0 && static_cast<size_t>(node_id) < app.prog_model.nodes.size()) {
        const auto nd = app.prog_model.nodes[static_cast<size_t>(node_id)];
        bool added_node_ops = false;
        auto add_form_actions = [&](size_t fi) {
            const bool locked = app.safe_view_only || is_debug_readonly(app) || (fi == 0 && using_universal(app));
            const auto& forms = app.project_doc.raw.resource.forms;
            const bool page = fi < forms.size() && eobjparse::universal::is_page(forms[fi]);
            ctx_menu_add(app, -1, page ? "重命名页面..." : "重命名窗口...", "F2", locked ? ALGUI_MENU_ITEM_DISABLED : 0,
                [&app, fi]() { rename_form_cmd(app, fi); });
            ctx_menu_add(app, -1, page ? "删除页面" : "删除窗口", "Del", locked ? ALGUI_MENU_ITEM_DISABLED : 0,
                [&app, fi]() { delete_form_cmd(app, fi); });
        };
        if (nd.node_kind == TreeNodeKind::Folder && nd.folder_index != 0u && app.has_loaded_project) {
            const uint32_t fidx = nd.folder_index;
            ctx_menu_add(app, -1, "新建子文件夹...", "", ro ? ALGUI_MENU_ITEM_DISABLED : 0,
                [&app, fidx]() { create_folder_cmd(app, fidx, 0u); });
            ctx_menu_add(app, -1, "重命名文件夹...", "F2", ro ? ALGUI_MENU_ITEM_DISABLED : 0,
                [&app, fidx]() { rename_folder_cmd(app, fidx); });
            ctx_menu_add(app, -1, "删除文件夹", "Del", ro ? ALGUI_MENU_ITEM_DISABLED : 0,
                [&app, fidx]() { delete_folder_cmd(app, fidx); });
            added_node_ops = true;
        } else if (nd.node_kind == TreeNodeKind::Form && nd.form_index >= 0 && app.has_loaded_project) {
            const size_t fi = static_cast<size_t>(nd.form_index);
            ctx_menu_add(app, -1, "打开", "Enter", 0, [&app, fi]() { open_or_focus_form_tab(app, fi); });
            add_form_actions(fi);
            if (fi < app.project_doc.raw.resource.forms.size()) {
                add_move_to_folder_submenu(app.project_doc.raw.resource.forms[fi].id);
            }
            added_node_ops = true;
        } else if (nd.node_kind == TreeNodeKind::Assembly && nd.asm_index >= 0 && app.has_loaded_project &&
                   static_cast<size_t>(nd.asm_index) < app.project_doc.raw.program.assemblies.size()) {
            const size_t ai = static_cast<size_t>(nd.asm_index);
            const auto& asm_ref = app.project_doc.raw.program.assemblies[ai];
            ctx_menu_add(app, -1, "打开", "Enter", 0, [&app, nd]() {
                if (!nd.doc_key.empty()) open_doc_by_key(app, nd.doc_key, nd.asm_index);
                else if (nd.doc_tab >= 0) select_doc_tab(app, nd.doc_tab);
            });
            if (asm_ref.IsWindow()) {
                const auto fi = core::form_index_for_assembly(app.project_doc.raw, asm_ref);
                if (fi != std::string::npos) add_form_actions(fi);
            } else {
                if (asm_ref.IsClass()) {
                    ctx_menu_add(app, -1, "为类成员一键生成 取/置 访问方法", "",
                        (app.safe_view_only || is_debug_readonly(app)) ? ALGUI_MENU_ITEM_DISABLED : 0,
                        [&app, ai]() { generate_class_accessors_cmd(app, ai, {}, true, true); });
                }
                const char* rename_lbl = asm_ref.IsClass() ? "重命名类模块..." : "重命名程序集...";
                const char* delete_lbl = asm_ref.IsClass() ? "删除类模块" : "删除程序集";
                ctx_menu_add(app, -1, rename_lbl, "F2", (app.safe_view_only || is_debug_readonly(app)) ? ALGUI_MENU_ITEM_DISABLED : 0,
                    [&app, ai]() { rename_assembly_cmd(app, ai); });
                ctx_menu_add(app, -1, delete_lbl, "Del", (app.safe_view_only || is_debug_readonly(app)) ? ALGUI_MENU_ITEM_DISABLED : 0,
                    [&app, ai]() { delete_assembly_cmd(app, ai); });
            }
            add_move_to_folder_submenu(asm_ref.id);
            added_node_ops = true;
        } else if ((nd.node_kind == TreeNodeKind::PicResource || nd.node_kind == TreeNodeKind::SoundResource) &&
                   nd.res_id != 0u) {
            const uint32_t rid = nd.res_id;
            const bool is_pic = (nd.node_kind == TreeNodeKind::PicResource);
            const std::string lbl = nd.label;
            ctx_menu_add(app, -1, "编辑资源属性...", "Enter", 0, [&app, rid, is_pic]() {
                if (is_pic) open_image_res_prop_dialog(app, true, nullptr, rid);
                else open_sound_res_prop_dialog(app, true, nullptr, rid);
            });
            ctx_menu_add(app, -1, "导入资源...", "", (app.safe_view_only || is_debug_readonly(app)) ? ALGUI_MENU_ITEM_DISABLED : 0,
                [&app]() { (void)open_batch_import_resources_dialog(app, true); });
            ctx_menu_add(app, -1, "删除资源", "Del", (app.safe_view_only || is_debug_readonly(app)) ? ALGUI_MENU_ITEM_DISABLED : 0,
                [&app, rid, lbl]() { delete_binary_resource_cmd(app, rid, lbl); });
            add_move_to_folder_submenu(rid);
            added_node_ops = true;
        } else if (nd.node_kind == TreeNodeKind::ModuleRef || nd.node_kind == TreeNodeKind::ModuleSymbol ||
                   nd.doc_key == "dialog:module_manager") {
            const bool is_mod_item =
                ((nd.node_kind == TreeNodeKind::ModuleRef || nd.node_kind == TreeNodeKind::ModuleSymbol) &&
                 nd.mod_index >= 0);
            if (nd.node_kind == TreeNodeKind::ModuleSymbol && !nd.insert_text.empty()) {
                ctx_menu_add(app, -1, "复制符号到剪贴板", "Ctrl+C", 0, [&app, nd]() {
                    if (app.window) {
                        alg_clipboard_set_text(app.window, nd.insert_text.c_str());
                        sync_status_and_title(app, ("已复制易模块符号: " + nd.insert_text).c_str());
                    }
                });
            }
            if (is_mod_item && (!nd.detail_text.empty() || nd.hint_kind >= 10)) {
                ctx_menu_add(app, -1, "在底部「提示」栏查看完整说明", "", 0, [&app, nd]() {
                    core::HintTableDoc doc;
                    if (build_prog_module_node_doc(app, nd, &doc)) {
                        show_ide_hint_doc(app, !nd.detail_text.empty() ? nd.detail_text : nd.label,
                                          std::move(doc), true);
                    } else if (!nd.detail_text.empty()) {
                        show_ide_hint(app, nd.detail_text, true);
                    }
                });
                algui_menu_add_separator(m, -1);
            }
            if (is_mod_item) {
                const int32_t mod_idx = nd.mod_index;
                const size_t mi = static_cast<size_t>(nd.mod_index);
                std::string resolved_ec;
                std::string mod_disp = nd.label;
                if (app.has_loaded_project && mi < app.project_doc.raw.moduleRecords.modules.size()) {
                    const auto& mr = app.project_doc.raw.moduleRecords.modules[mi];
                    if (!mr.name.empty()) mod_disp = mr.name;
                    resolved_ec = core::resolve_module_reference_path(
                        mr.path, app.project_doc.path_utf8, app.general_settings.module_dirs);
                }
                ctx_menu_add(app, -1, "查看模块公开符号树...", "",
                    resolved_ec.empty() ? ALGUI_MENU_ITEM_DISABLED : 0,
                    [&app, mod_idx]() { open_module_builtin_dialog(app, mod_idx, true); });
                ctx_menu_add(app, -1, "查看模块详细信息...", "",
                    resolved_ec.empty() ? ALGUI_MENU_ITEM_DISABLED : 0,
                    [&app, mod_idx]() { open_module_builtin_dialog(app, mod_idx, false); });
                ctx_menu_add(app, -1, "在模块查看器中查看 (EasyLibView)", "",
                    resolved_ec.empty() ? ALGUI_MENU_ITEM_DISABLED : 0,
                    [&app, mod_idx]() { (void)open_module_in_easy_lib_view(app, mod_idx); });
                ctx_menu_add(app, -1, "打开模块所在目录", "",
                    resolved_ec.empty() ? ALGUI_MENU_ITEM_DISABLED : 0,
                    [&app, resolved_ec]() {
                        const std::filesystem::path ep = core::utf8_to_fs_path(resolved_ec);
                        const std::filesystem::path dir = ep.has_parent_path() ? ep.parent_path() : ep;
                        const std::string dir_u8 = core::fs_path_to_utf8(dir);
                        if (!dir_u8.empty()) (void)ec_open_in_file_manager(dir_u8.c_str());
                    });
                algui_menu_add_separator(m, -1);
                ctx_menu_add(app, -1, "添加模块引用...", "", (app.safe_view_only || is_debug_readonly(app)) ? ALGUI_MENU_ITEM_DISABLED : 0,
                    [&app]() { pick_and_reference_ec_modules(app); });
                ctx_menu_add(app, -1, "删除此模块引用", "Del", (app.safe_view_only || is_debug_readonly(app)) ? ALGUI_MENU_ITEM_DISABLED : 0,
                    [&app, mi, mod_disp]() {
                        if (app.safe_view_only || is_debug_readonly(app) || !app.has_loaded_project) return;
                        if (mi >= app.project_doc.raw.moduleRecords.modules.size()) return;
                        const std::string removed_path = app.project_doc.raw.moduleRecords.modules[mi].path;
                        const std::string disp = !app.project_doc.raw.moduleRecords.modules[mi].name.empty()
                            ? app.project_doc.raw.moduleRecords.modules[mi].name : mod_disp;
                        std::string err;
                        if (core::remove_module_reference(app.project_doc.raw, mi, err)) {
                            core::remember_module_password(app.project_doc, removed_path, "");
                            app.project_doc.dirty = true;
                            populate_program_tree(app);
                            refresh_all_code_editor_syntax_words(app);
                            const std::string msg = "已移除易模块引用: " + disp;
                            log_out(app, ALG_CONSOLE_INFO, msg);
                            sync_status_and_title(app, msg.c_str());
                            show_ide_toast(app, msg);
                        } else {
                            const std::string msg = "移除易模块失败: " + err;
                            log_out(app, ALG_CONSOLE_WARN, msg);
                            show_ide_toast(app, msg, 2);
                        }
                    });
                ctx_menu_add(app, -1, "一键更新此模块引用", "", (app.safe_view_only || is_debug_readonly(app)) ? ALGUI_MENU_ITEM_DISABLED : 0,
                    [&app, mi]() { reload_project_module_cmd(app, mi); });
            } else {
                ctx_menu_add(app, -1, "添加模块引用...", "", (app.safe_view_only || is_debug_readonly(app)) ? ALGUI_MENU_ITEM_DISABLED : 0,
                    [&app]() { pick_and_reference_ec_modules(app); });
            }
            ctx_menu_add(app, -1, "一键更新全部模块引用", "", (app.safe_view_only || is_debug_readonly(app)) ? ALGUI_MENU_ITEM_DISABLED : 0,
                [&app]() { reload_all_project_modules_cmd(app); });
            algui_menu_add_separator(m, -1);
            ctx_menu_add(app, -1, "管理易模块...", is_mod_item ? "" : "Enter", 0,
                [&app]() { open_module_manager_dialog(app, true); });
            ctx_menu_add(app, -1, "缺失模块重定位...", "", 0, [&app]() { open_missing_module_dialog(app, true); });
            added_node_ops = true;
        } else if (!nd.doc_key.empty() || nd.doc_tab >= 0) {
            ctx_menu_add(app, -1, "打开", "Enter", 0, [&app, nd]() {
                if (!nd.doc_key.empty()) open_doc_by_key(app, nd.doc_key, nd.asm_index);
                else if (nd.doc_tab >= 0) select_doc_tab(app, nd.doc_tab);
            });
            added_node_ops = true;
        }
        if (added_node_ops) algui_menu_add_separator(m, -1);
    }

    ctx_menu_add(app, -1, "新建文件夹...", "", ro ? ALGUI_MENU_ITEM_DISABLED : 0,
        [&app]() { create_folder_cmd(app, 0u, 0u); });
    ctx_menu_add(app, -1, "整理文件夹...", "", ro ? ALGUI_MENU_ITEM_DISABLED : 0,
        [&app]() { open_folder_organize_dialog(app, true); });
    algui_menu_add_separator(m, -1);

    if (!win32_design_inactive(app) && !using_mobile_native(app))
        ctx_menu_add(app, -1, "插入新窗口", "", 0, [&app]() { insert_new_form_cmd(app); });
    if (using_universal(app) || using_mobile_native(app))
        ctx_menu_add(app, -1, "新建页面", "", (app.safe_view_only || is_debug_readonly(app)) ? ALGUI_MENU_ITEM_DISABLED : 0,
                     [&app]() { insert_new_form_cmd(app, true); });
    ctx_menu_add(app, -1, "插入新程序集", "", 0, [&app]() { insert_assembly_cmd(app, false); });
    ctx_menu_add(app, -1, "插入新类模块", "", 0, [&app]() { insert_assembly_cmd(app, true); });
    ctx_menu_add(app, -1, "插入新子程序", "Ctrl+N", 0, [&app]() { insert_subprogram_cmd(app); });
    ctx_menu_add(app, -1, "插入新全局变量", "Ctrl+G", 0, [&app]() { insert_global_var_cmd(app); });
    ctx_menu_add(app, -1, "导入资源...", "", (app.safe_view_only || is_debug_readonly(app)) ? ALGUI_MENU_ITEM_DISABLED : 0,
        [&app]() { (void)open_batch_import_resources_dialog(app, true); });

    algui_menu_add_separator(m, -1);

    ctx_menu_add(app, -1, "打开全局变量表", "", 0, [&app]() { open_doc_by_key(app, "code:globals"); });
    ctx_menu_add(app, -1, "打开常量表", "", 0, [&app]() { open_doc_by_key(app, "code:constants"); });
    ctx_menu_add(app, -1, "打开自定义数据类型", "", 0, [&app]() { open_doc_by_key(app, "code:datatypes"); });
    ctx_menu_add(app, -1, "打开动态库命令表", "", 0, [&app]() { open_doc_by_key(app, "code:dll"); });

    // 支持库 Tier-2 插件工具（location == "projectTree" 或通用），挂载到程序树右键菜单
    {
        const auto enabled_stems = core::collect_enabled_library_stems(
            app.sdk_meta, app.has_loaded_project ? &app.project_doc.raw : nullptr);
        const auto tool_groups = core::collect_enabled_tool_contributions(
            app.meta_catalog, enabled_stems, &app.sdk_meta, "projectTree");
        if (!tool_groups.empty()) {
            algui_menu_add_separator(m, -1);
            const int32_t plugins_sub = algui_menu_add_item(
                m, -1, "支持库插件", ALGUI_MENU_ITEM_SUB);
            if (plugins_sub >= 0) {
                for (const auto& grp : tool_groups) {
                    const int32_t lib_sub = algui_menu_add_item(
                        m, plugins_sub, grp.lib_display_name.c_str(), ALGUI_MENU_ITEM_SUB);
                    if (lib_sub < 0) continue;
                    for (const auto& entry : grp.tools) {
                        ctx_menu_add(app, lib_sub, entry.tool.label.c_str(), "", 0, [&app, entry]() {
                            run_plugin_tool_cmd(app, entry);
                        });
                    }
                }
            }
        }
    }

    algui_menu_add_separator(m, -1);

    ctx_menu_add(app, -1, "展开全部", "", 0, [&app]() {
        if (app.prog_tree) algui::Tree(app.prog_tree).expand_all();
    });
    ctx_menu_add(app, -1, "全部折叠", "", 0, [&app]() {
        if (app.prog_tree) algui::Tree(app.prog_tree).collapse_all();
    });
    ctx_menu_add(app, -1, "打开项目所在目录", "", app.empty_workspace ? ALGUI_MENU_ITEM_DISABLED : 0,
        [&app]() { open_project_folder_cmd(app); });
    ctx_menu_add(app, -1, "程序配置...", "", 0, [&app]() { open_program_config_dialog(app, true); });

    return algui_menu_popup(m, wx, wy);
}


static std::filesystem::path find_easy_lib_view_exe() {
    namespace fs = std::filesystem;
    const std::string exe_dir_u8 = ec::platform::executable_dir();
    if (exe_dir_u8.empty()) return {};
    const fs::path exe_dir = core::utf8_to_fs_path(exe_dir_u8);
#ifdef _WIN32
    constexpr const char* kBinName = "EasyLibView.exe";
#else
    constexpr const char* kBinName = "EasyLibView";
#endif
    const fs::path candidates[] = {
        exe_dir / kBinName,
        exe_dir.parent_path() / "bin" / kBinName,
        exe_dir.parent_path().parent_path() / "bin" / kBinName,
    };
    std::error_code ec;
    for (const auto& cand : candidates) {
        if (fs::is_regular_file(cand, ec)) return cand;
    }
    return {};
}


bool open_in_easy_lib_view(IdeApp& app, const std::string& target_path_utf8, const std::string& display_name) {
    namespace fs = std::filesystem;
    if (target_path_utf8.empty()) {
        show_ide_toast(app, "未找到对应的本地文件路径，无法打开查看器。", 1);
        return false;
    }
    std::error_code ec;
    const fs::path target_p = core::utf8_to_fs_path(target_path_utf8);
    if (!fs::exists(target_p, ec)) {
        show_ide_toast(app, "文件不存在: " + target_path_utf8, 1);
        return false;
    }
    const fs::path viewer = find_easy_lib_view_exe();
    if (viewer.empty()) {
        show_ide_toast(app, "未找到 EasyLibView.exe，请检查运行目录。", 2);
        return false;
    }
    const std::string label = display_name.empty() ? target_path_utf8 : display_name;
#ifdef _WIN32
    std::wstring cmd = L"\"" + viewer.wstring() + L"\" \"" + target_p.wstring() + L"\"";
    if (app.light_theme) cmd += L" --light";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::wstring cwd = viewer.parent_path().wstring();
    if (!::CreateProcessW(viewer.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr,
                          cwd.empty() ? nullptr : cwd.c_str(), &si, &pi)) {
        show_ide_toast(app, "无法启动 EasyLibView.exe。", 2);
        return false;
    }
    ::CloseHandle(pi.hThread);
    ::CloseHandle(pi.hProcess);
#else
    const std::string viewer_s = viewer.string();
    const std::string target_s = target_p.string();
    const pid_t pid = ::fork();
    if (pid == 0) {
        if (app.light_theme) {
            ::execl(viewer_s.c_str(), viewer_s.c_str(), target_s.c_str(), "--light", static_cast<char*>(nullptr));
        } else {
            ::execl(viewer_s.c_str(), viewer_s.c_str(), target_s.c_str(), static_cast<char*>(nullptr));
        }
        ::_exit(127);
    }
    if (pid < 0) {
        show_ide_toast(app, "无法启动 EasyLibView。", 2);
        return false;
    }
#endif
    const std::string msg = "已在 EasyLibView 中打开: " + label;
    sync_status_and_title(app, msg.c_str());
    log_out(app, ALG_CONSOLE_INFO, msg + " (" + target_path_utf8 + ")");
    return true;
}


bool open_module_in_easy_lib_view(IdeApp& app, int32_t mod_index) {
    if (!app.has_loaded_project || mod_index < 0) return false;
    const auto& mods = app.project_doc.raw.moduleRecords.modules;
    if (static_cast<size_t>(mod_index) >= mods.size()) return false;
    const auto& m = mods[static_cast<size_t>(mod_index)];
    const std::string resolved = core::resolve_module_reference_path(
        m.path, app.project_doc.path_utf8, app.general_settings.module_dirs);
    if (resolved.empty()) {
        show_ide_toast(app, "模块文件缺失，请先在模块管理器中重定位: " + m.name, 1);
        return false;
    }
    return open_in_easy_lib_view(app, resolved, m.name.empty() ? resolved : m.name);
}

namespace {

void try_open_module_builtin_dialog_impl(IdeApp& app, const std::string& ec_path,
                                         const std::string& fallback_name,
                                         const std::string& password,
                                         bool open_tree_directly, int attempt) {
    core::EcModuleSummary sum;
    std::string err;
    const bool ok = core::inspect_ec_module_file(ec_path, password, sum, err);
    if (sum.name.empty() && !fallback_name.empty()) sum.name = fallback_name;
    if (!ok && (sum.needs_password || sum.wrong_password) && attempt < 3) {
        std::string hint = "该易模块已加密，请输入查看密码。";
        if (!sum.password_hint.empty()) hint += "（提示：" + sum.password_hint + "）";
        if (attempt > 0) hint = "密码不正确，请重试。" + hint;
        open_password_input_dialog(
            app, true, nullptr, hint,
            [&app, ec_path, fallback_name, sum, open_tree_directly, attempt](const std::string& pw, bool) {
                if (pw.empty()) {
                    if (open_tree_directly) open_module_tree_info_dialog(app, true, nullptr, app.window, &sum);
                    else open_module_info_dialog(app, true, nullptr, app.window, &sum);
                    return;
                }
                try_open_module_builtin_dialog_impl(app, ec_path, fallback_name, pw, open_tree_directly, attempt + 1);
            },
            app.window);
        return;
    }
    if (ok && !password.empty()) {
        core::remember_module_password(app.project_doc, ec_path, password);
        populate_program_tree(app);
    }
    if (open_tree_directly) open_module_tree_info_dialog(app, true, nullptr, app.window, &sum);
    else open_module_info_dialog(app, true, nullptr, app.window, &sum);
}

} // namespace

void open_module_builtin_dialog(IdeApp& app, int32_t mod_index, bool open_tree_directly) {
    if (!app.has_loaded_project || mod_index < 0 ||
        static_cast<size_t>(mod_index) >= app.project_doc.raw.moduleRecords.modules.size()) {
        return;
    }
    const auto& m = app.project_doc.raw.moduleRecords.modules[static_cast<size_t>(mod_index)];
    const std::string resolved = core::resolve_module_reference_path(
        m.path, app.project_doc.path_utf8, app.general_settings.module_dirs);
    if (resolved.empty()) {
        show_ide_toast(app, "模块文件缺失，请先在模块管理器中重定位: " + m.name, 1);
        return;
    }
    const std::string pw = core::lookup_module_password(app.project_doc, m.path, m.name);
    try_open_module_builtin_dialog_impl(app, resolved, m.name, pw, open_tree_directly, 0);
}


int32_t show_lib_tree_context_menu(IdeApp& app, int32_t node_id, float wx, float wy) {
    alg_widget m = prepare_context_menu(app);
    if (!m) return 0;

    if (app.lib_tree && node_id >= 0) algui_tree_set_selected(app.lib_tree, node_id);
    if (node_id >= 0 && static_cast<size_t>(node_id) < app.lib_model.nodes.size()) {
        const auto nd = app.lib_model.nodes[static_cast<size_t>(node_id)];
        std::string owner_lib_path;
        std::string owner_lib_label;
        for (int32_t cur = node_id; cur >= 0 && static_cast<size_t>(cur) < app.lib_model.nodes.size();) {
            const auto& cnd = app.lib_model.nodes[static_cast<size_t>(cur)];
            if (!cnd.lib_path.empty()) {
                owner_lib_path = cnd.lib_path;
                owner_lib_label = cnd.label;
                break;
            }
            cur = cnd.parent;
        }
        bool added_top = false;
        if (!owner_lib_path.empty()) {
            ctx_menu_add(app, -1, "在支持库查看器中查看 (EasyLibView)", "", 0,
                [&app, owner_lib_path, owner_lib_label]() {
                    (void)open_in_easy_lib_view(app, owner_lib_path, owner_lib_label);
                });
            added_top = true;
        }
        if (!nd.detail_text.empty()) {
            ctx_menu_add(app, -1, "在底部「提示」栏查看完整说明",
                nd.kids.empty() ? "Enter" : "", 0,
                [&app, nd]() {
                    core::HintTableDoc doc;
                    if (build_lib_node_doc(app, nd, &doc)) {
                        show_ide_hint_doc(app, nd.detail_text, std::move(doc), true);
                    } else {
                        show_ide_hint(app, nd.detail_text, true);
                    }
                });
            ctx_menu_add(app, -1, "复制符号到剪贴板", "Ctrl+C", 0, [&app, nd]() {
                std::string sym = !nd.insert_text.empty() ? nd.insert_text : nd.label;
                if (!sym.empty() && app.window) {
                    alg_clipboard_set_text(app.window, sym.c_str());
                    sync_status_and_title(app, ("已复制支持库符号: " + sym).c_str());
                }
            });
            ctx_menu_add(app, -1, "复制完整说明文本", "", 0, [&app, nd]() {
                if (app.window) {
                    alg_clipboard_set_text(app.window, nd.detail_text.c_str());
                    sync_status_and_title(app, ("已复制「" + nd.label + "」完整参考说明到剪贴板").c_str());
                }
            });
            added_top = true;
        }
        if (added_top) algui_menu_add_separator(m, -1);
    }

    ctx_menu_add(app, -1, "L.支持库配置...", "", 0, [&app]() { open_lib_config_dialog(app, true); });
    ctx_menu_add(app, -1, "F.在模块及支持库中查找...", "Ctrl+Shift+F", 0,
        [&app]() { open_lib_module_search_dialog(app, true); });
    algui_menu_add_separator(m, -1);
    ctx_menu_add(app, -1, "展开全部", "", 0, [&app]() {
        if (app.lib_tree) algui::Tree(app.lib_tree).expand_all();
    });
    ctx_menu_add(app, -1, "全部折叠", "", 0, [&app]() {
        if (app.lib_tree) algui::Tree(app.lib_tree).collapse_all();
    });

    return algui_menu_popup(m, wx, wy);
}


int32_t show_doc_tab_context_menu(IdeApp& app, int32_t tab_idx, float wx, float wy) {
    if (!app.doc_tabs || tab_idx < 0 || static_cast<size_t>(tab_idx) >= app.doc_list.size()) return 0;
    alg_widget m = prepare_context_menu(app);
    if (!m) return 0;

    const DocTabInfo tab = app.doc_list[static_cast<size_t>(tab_idx)];
    bool has_other_closable = false;
    bool has_right_closable = false;
    bool has_any_closable = false;
    for (int32_t i = 0; i < static_cast<int32_t>(app.doc_list.size()); ++i) {
        if (is_doc_tab_hidden(app, i)) continue;
        has_any_closable = true;
        if (i != tab_idx) has_other_closable = true;
        if (i > tab_idx) has_right_closable = true;
    }

    const char* kind_tag = (tab.kind == DocTabInfo::Kind::Form) ? "  (设计窗)"
                         : (tab.kind == DocTabInfo::Kind::Diff) ? "  (差异对比)"
                                                                : "  (代码页)";
    const std::string hdr = tab.title + kind_tag + (tab.unsaved ? "  *" : "");
    ctx_menu_add(app, -1, hdr.c_str(), "", ALGUI_MENU_ITEM_DISABLED, nullptr);
    algui_menu_add_separator(m, -1);

    ctx_menu_add(app, -1, "关闭", "Ctrl+W", 0,
        [&app, tab_idx]() { (void)close_doc_tab_at(app, tab_idx); });
    ctx_menu_add(app, -1, "关闭其他标签页", "", has_other_closable ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app, tab_idx]() { (void)close_other_doc_tabs_except(app, tab_idx); });
    ctx_menu_add(app, -1, "关闭右侧标签页", "", has_right_closable ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app, tab_idx]() { (void)close_doc_tabs_to_right_cmd(app, tab_idx); });
    ctx_menu_add(app, -1, "关闭全部标签页", "", has_any_closable ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)close_all_closable_doc_tabs_cmd(app); });

    algui_menu_add_separator(m, -1);

    ctx_menu_add(app, -1, "S.保存工程", "Ctrl+S", 0,
        [&app]() { (void)save_current_project(app, false); });
    if (tab.kind != DocTabInfo::Kind::Diff) {
        ctx_menu_add(app, -1,
            tab.kind == DocTabInfo::Kind::Form ? "切换到对应代码页" : "切换到设计窗", "Ctrl+U", 0,
            [&app, tab_idx]() {
                select_doc_tab(app, tab_idx);
                switch_form_and_code_cmd(app);
            });
        ctx_menu_add(app, -1, "在左侧程序树中定位", "", 0,
            [&app, tab_idx]() { (void)locate_doc_tab_in_prog_tree(app, tab_idx); });
    }

    algui_menu_add_separator(m, -1);

    const std::string copy_title = tab.title;
    ctx_menu_add(app, -1, "复制标签标题", "", 0, [&app, copy_title]() {
        if (app.window && !copy_title.empty()) {
            alg_clipboard_set_text(app.window, copy_title.c_str());
            sync_status_and_title(app, ("已复制标签标题: " + copy_title).c_str());
        }
    });
    ctx_menu_add(app, -1, "打开工程所在目录", "", 0, [&app]() {
        open_project_folder_cmd(app);
    });

    return algui_menu_popup(m, wx, wy);
}

} // namespace easycore_ide
