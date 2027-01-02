#include "ide_app.hpp"
#include "ide_mobile_designer.hpp"
#include "ide_universal_designer.hpp"
#include <eobjparse/universal_controls.hpp>
#include "ide_core/ide_ez_project_io.hpp"
#include "ide_core/ide_lib_discovery.hpp"
#include "ide_core/ide_text_utils.hpp"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>

namespace easycore_ide {

// The project records contain module names and paths, not merged handler IDs.
// Reuse the read-only module inspector off the UI thread, never on a keystroke.
static void refresh_module_symbols(IdeApp& app) {
    const auto& doc = app.project_doc;
    const auto& refs = doc.raw.moduleRecords.modules;
    if (app.safe_view_only || !app.has_loaded_project || refs.empty()) {
        app.sdk_meta.set_module_index({}, {});
        return;
    }
    struct Input { std::string name, path, password; };
    std::vector<Input> inputs;
    std::string key = doc.path_utf8;
    for (const auto& ref : refs) {
        if (ref.path.empty()) continue;
        const std::string resolved = core::resolve_module_reference_path_cached(
            ref.path, doc.path_utf8, app.general_settings.module_dirs);
        if (resolved.empty()) continue;
        const auto password = core::lookup_module_password(doc, ref.path, ref.name);
        inputs.push_back({ref.name, resolved, password});
        key += "\n" + ref.name + "\n" + ref.path + "\n" + resolved + "\n"
             + std::to_string(ref.lastWriteTimeHigh)
             + ":" + std::to_string(ref.lastWriteTimeLow) + ":" + std::to_string(ref.fileSizeLow)
             + (password.empty() ? "-" : "+");
    }
    if (app.sdk_meta.has_module_index(key)) return;
    if (inputs.empty()) {
        app.sdk_meta.set_module_index(std::move(key), {});
        return;
    }
    app.sdk_meta.set_module_index(std::move(key), std::async(std::launch::async, [inputs = std::move(inputs)] {
        core::SdkMetadataIndex::ModuleIndex commands;
        for (const auto& input : inputs) {
            core::EcModuleSummary summary;
            std::string error;
            if (!core::inspect_ec_module_file(input.path, input.password, summary, error)) continue;
            const auto& owner = input.name.empty() ? summary.name : input.name;
            for (auto& sub : summary.public_subs)
                commands.push_back({owner, std::move(sub.name), std::move(sub.signature), std::move(sub.remark)});
            for (auto& dll : summary.public_dlls)
                commands.push_back({owner, std::move(dll.name), std::move(dll.signature), std::move(dll.remark)});
        }
        return commands;
    }).share());
}

IdeApp::EcStatusCacheEntry probe_ec_module_status_cached(IdeApp& app,
                                                         const std::string& resolved_path,
                                                         const std::string& password) {
    IdeApp::EcStatusCacheEntry entry{};
    if (resolved_path.empty()) return entry;
    std::error_code ec;
    const auto fp = core::utf8_to_fs_path(resolved_path);
    const uint64_t fsz = std::filesystem::file_size(fp, ec);
    if (ec) return entry;
    const auto ftime = std::filesystem::last_write_time(fp, ec);
    const int64_t mtime_ns = ec ? 0 : static_cast<int64_t>(ftime.time_since_epoch().count());
    const bool has_pw = !password.empty();
    if (auto it = app.ec_status_cache.find(resolved_path); it != app.ec_status_cache.end()) {
        if (it->second.file_size == fsz && it->second.mtime_ns == mtime_ns &&
            it->second.has_password == has_pw) {
            return it->second;
        }
    }
    core::EcModuleSummary sum;
    std::string err;
    (void)core::inspect_ec_module_file(resolved_path, password, sum, err);
    entry.file_size = fsz;
    entry.mtime_ns = mtime_ns;
    entry.has_password = has_pw;
    entry.loaded = sum.loaded;
    entry.was_encrypted = sum.was_encrypted;
    entry.needs_password = sum.needs_password;
    entry.wrong_password = sum.wrong_password;
    entry.protected_module = sum.protected_module;
    entry.has_pending_statements = sum.has_pending_statements;
    entry.runtime_kind = sum.runtime_kind;
    app.ec_status_cache[resolved_path] = entry;
    return entry;
}

std::string prog_tree_node_state_key(const TreeNode& node) {
    if (node.node_kind == TreeNodeKind::Folder && node.folder_index != 0u) {
        return "folder:" + std::to_string(node.folder_index);
    }
    if (!node.doc_key.empty()) return "doc:" + node.doc_key;
    return "label:" + node.label;
}

void populate_program_tree(IdeApp& app) {
    refresh_module_symbols(app);
    app.prog_model.nodes.clear();
    auto rebind_prog_tree = [&]() {
        if (!app.prog_tree) return;
        app.prog_tree_binding = true;
        bind_tree_model(app.prog_tree, app.prog_model, app, /*expand_all=*/false);
        for (size_t i = 0; i < app.prog_model.nodes.size(); ++i) {
            const auto& node = app.prog_model.nodes[i];
            if (!node.kids.empty() && app.prog_tree_expanded.count(prog_tree_node_state_key(node)) != 0u) {
                algui_tree_expand(app.prog_tree, static_cast<int32_t>(i), 1);
            }
        }
        app.prog_tree_binding = false;
    };
    if (app.empty_workspace) {
        app.prog_model.add(-1, "(未打开工程)", CompIcon::Folder);
        rebind_prog_tree();
        return;
    }
    const int32_t r_data = app.prog_model.add(-1, "程序数据", CompIcon::ProgRoot);
    if (!app.has_loaded_project) {
#ifdef _WIN32
        app.prog_model.add(r_data, "窗口程序集_启动窗口", CompIcon::ProgAsm, 1, "code:main");
        const int32_t r_win = app.prog_model.add(r_data, "窗口", CompIcon::ProgFormGroup);
        app.prog_model.add(r_win, "_启动窗口", CompIcon::ProgForm, 0, "form:0");
#else
        app.prog_model.add(r_data, "程序集1", CompIcon::ProgAsm, 1, "code:main");
#endif
        app.prog_model.add(r_data, "全局变量表", CompIcon::ProgGlobal, -1, "code:globals");
        app.prog_model.add(r_data, "自定义数据类型", CompIcon::ProgDataType, -1, "code:datatypes");
        app.prog_model.add(r_data, "动态库命令表", CompIcon::ProgDll, -1, "code:dll");
        app.prog_model.add(r_data, "常量表", CompIcon::ProgConst, -1, "code:constants");
        app.prog_model.add(r_data, "图片与声音资源", CompIcon::ProgResGroup, -1, "code:resources");
        app.prog_model.add(r_data, "模块引用表 (0)", CompIcon::ProgModGroup, -1, "dialog:module_manager");
    } else {
        const auto& raw = app.project_doc.raw;
        struct BinaryResHeader {
            uint32_t    id = 0;
            std::string name;
            size_t      byte_size = 0;
        };
        std::vector<BinaryResHeader> pic_res;
        std::vector<BinaryResHeader> snd_res;
        for (const auto& c : raw.resource.constants) {
            if (c.hidden) continue;
            if (c.kind == edk::ids::ResourceKind::Picture) {
                pic_res.push_back({c.id, c.name, core::binary_resource_payload_span(c).size()});
            } else if (c.kind == edk::ids::ResourceKind::Sound) {
                snd_res.push_back({c.id, c.name, core::binary_resource_payload_span(c).size()});
            }
        }

        // Match the MFC program tree: hide imported-module declaration stubs
        // covered by raw.moduleRecords (ID range or consecutive assembly-table
        // range), __HIDDEN_TEMP_MOD__, and hidden class shells (classFlags & 2),
        // while keeping all non-module user classes visible regardless of baseClass.
        const auto asm_visible = core::compute_program_tree_assembly_visibility(raw);
        auto assembly_visible_in_tree = [&](size_t i) {
            return i < asm_visible.size() && asm_visible[i] != 0u;
        };
        std::unordered_map<uint32_t, std::vector<const eobjparse::sections::Handler*>> handlers_by_asm;
        handlers_by_asm.reserve(raw.program.assemblies.size());
        for (const auto& h : raw.program.handlers) {
            if (h.assembly != 0u) handlers_by_asm[h.assembly].push_back(&h);
        }
        std::unordered_map<size_t, alg_widget> open_editor_by_asm;
        for (const auto& d : app.doc_list) {
            if (d.kind == DocTabInfo::Kind::Code && d.editor && d.asm_index >= 0) {
                open_editor_by_asm[static_cast<size_t>(d.asm_index)] = d.editor;
            }
        }
        auto add_asm_node = [&](int32_t parent_id, size_t i) {
            const auto& a = raw.program.assemblies[i];
            if (!assembly_visible_in_tree(i)) return;
            std::string label = a.name.empty() ? ("程序集" + std::to_string(i + 1)) : a.name;
            if (a.IsClass()) label += " (类)";
            const std::string key = (i == 0) ? "code:main" : ("code:asm:" + std::to_string(i));
            const int32_t asm_node = app.prog_model.add(
                parent_id, label.c_str(),
                a.IsClass() ? CompIcon::ProgClass : CompIcon::ProgAsm,
                i == 0 ? 1 : -1, key.c_str(), static_cast<int32_t>(i),
                "", "", TreeNodeKind::Assembly, -1, 0, -1, 0u, /*init_expanded=*/false);

            auto add_sub_child = [&](const std::string& sub_name, uint32_t hid) {
                if (sub_name.empty()) return;
                const int32_t sub_node = app.prog_model.add(
                    asm_node, sub_name.c_str(), CompIcon::LibMethod,
                    -1, key.c_str(), static_cast<int32_t>(i),
                    "", "", TreeNodeKind::Subroutine);
                app.prog_model.nodes[static_cast<size_t>(sub_node)].handler_id = hid;
            };

            const auto hit = handlers_by_asm.find(a.id);
            if (const auto oit = open_editor_by_asm.find(i); oit != open_editor_by_asm.end()) {
                alg_widget ed = oit->second;
                const int32_t rc = algui_code_editor_row_count(ed);
                for (int32_t r = 0; r < rc; ++r) {
                    if (algui_code_editor_row_decl_kind(ed, r) != ALGUI_CODE_DECL_SUB) continue;
                    const char* ct = algui_code_editor_cell_text(ed, r, 0);
                    const std::string sname = ct ? std::string(core::trim_ascii_sv(ct)) : std::string();
                    if (sname.empty()) continue;
                    uint32_t hid = 0u;
                    if (hit != handlers_by_asm.end()) {
                        for (const auto* ph : hit->second) {
                            if (ph->name == sname) { hid = ph->id; break; }
                        }
                    }
                    add_sub_child(sname, hid);
                }
            } else if (hit != handlers_by_asm.end()) {
                for (const auto* ph : hit->second) {
                    if (!ph->name.empty()) add_sub_child(ph->name, ph->id);
                }
            }
        };
        auto add_form_node = [&](int32_t parent_id, size_t fi) {
            const auto& f = raw.resource.forms[fi];
            const std::string fl = (f.name.empty() ? "_启动窗口" : f.name) +
                                   " (" + std::to_string(f.units.size()) + " 组件)";
            const std::string fk = "form:" + std::to_string(fi);
            app.prog_model.add(parent_id, fl.c_str(), CompIcon::ProgForm, fi == 0 ? 0 : -1, fk.c_str(),
                               -1, "", "", TreeNodeKind::Form, static_cast<int32_t>(fi));
        };
        auto add_pic_node = [&](int32_t parent_id, size_t pi) {
            const auto& pic = pic_res[pi];
            // 树节点名称与资源列表保持一致：只显示资源名，不加类型前缀和大小
            const std::string lbl = pic.name.empty() ? "未命名资源" : pic.name;
            const std::string rk = "res:pic:" + std::to_string(pic.id);
            app.prog_model.add(parent_id, lbl.c_str(), CompIcon::ProgResPic, -1, rk.c_str(),
                               -1, "", "", TreeNodeKind::PicResource, -1, pic.id);
        };
        auto add_snd_node = [&](int32_t parent_id, size_t si) {
            const auto& snd = snd_res[si];
            const std::string lbl = snd.name.empty() ? "未命名资源" : snd.name;
            const std::string rk = "res:snd:" + std::to_string(snd.id);
            app.prog_model.add(parent_id, lbl.c_str(), CompIcon::ProgResPic, -1, rk.c_str(),
                               -1, "", "", TreeNodeKind::SoundResource, -1, snd.id);
        };

        std::unordered_set<uint32_t> grouped_asm_ids;
        std::unordered_set<uint32_t> grouped_form_ids;
        std::unordered_set<uint32_t> grouped_res_ids;

        // 自定义文件夹过滤器（段 0x0E007319 EditFilter —— 兼容原版 e.exe / MFC 层级目录与展开态）
        if (!raw.editFilter.groups.empty()) {
            std::unordered_map<uint32_t, size_t> asm_by_id;
            for (size_t i = 0; i < raw.program.assemblies.size(); ++i) {
                if (raw.program.assemblies[i].id != 0u) asm_by_id[raw.program.assemblies[i].id] = i;
            }
            std::unordered_map<uint32_t, size_t> form_by_id;
            for (size_t i = 0; i < raw.resource.forms.size(); ++i) {
                if (raw.resource.forms[i].id != 0u) form_by_id[raw.resource.forms[i].id] = i;
            }
            std::unordered_map<uint32_t, size_t> pic_by_id;
            for (size_t i = 0; i < pic_res.size(); ++i) {
                if (pic_res[i].id != 0u) pic_by_id[pic_res[i].id] = i;
            }
            std::unordered_map<uint32_t, size_t> snd_by_id;
            for (size_t i = 0; i < snd_res.size(); ++i) {
                if (snd_res[i].id != 0u) snd_by_id[snd_res[i].id] = i;
            }
            std::unordered_map<uint32_t, size_t> global_by_id;
            for (size_t i = 0; i < raw.program.globals.size(); ++i) {
                if (raw.program.globals[i].id != 0u) global_by_id[raw.program.globals[i].id] = i;
            }
            std::unordered_map<uint32_t, size_t> dt_by_id;
            for (size_t i = 0; i < raw.program.dataTypes.size(); ++i) {
                if (raw.program.dataTypes[i].id != 0u) dt_by_id[raw.program.dataTypes[i].id] = i;
            }
            std::unordered_map<uint32_t, size_t> dll_by_id;
            for (size_t i = 0; i < raw.program.dllCommands.size(); ++i) {
                if (raw.program.dllCommands[i].id != 0u) dll_by_id[raw.program.dllCommands[i].id] = i;
            }
            std::unordered_map<uint32_t, size_t> const_by_id;
            for (size_t i = 0; i < raw.resource.constants.size(); ++i) {
                const auto& c = raw.resource.constants[i];
                if (c.id != 0u && edk::ids::ResourceKindOf(c.id) == edk::ids::ResourceKind::Constant) {
                    const_by_id[c.id] = i;
                }
            }

            std::unordered_set<uint32_t> valid_folder_ids;
            for (const auto& g : raw.editFilter.groups) {
                if (g.index != 0u) valid_folder_ids.insert(g.index);
            }
            auto norm_parent = [&](const eobjparse::sections::FolderGroup& g) -> uint32_t {
                if (g.parentIndex == 0u || g.parentIndex == g.index ||
                    !valid_folder_ids.contains(g.parentIndex)) {
                    return 0u;
                }
                return g.parentIndex;
            };

            std::unordered_set<uint32_t> visited_folders;
            const bool windowless = is_project_windowless(app);
            std::function<void(int32_t, uint32_t)> add_folder_level =
                [&](int32_t parent_tree_id, uint32_t parent_folder_idx) {
                    for (const auto& g : raw.editFilter.groups) {
                        if (g.index == 0u || norm_parent(g) != parent_folder_idx) continue;
                        if (!visited_folders.insert(g.index).second) continue;
                        const std::string flabel =
                            g.name.empty() ? ("文件夹" + std::to_string(g.index)) : g.name;
                        const int32_t fnode = app.prog_model.add(
                            parent_tree_id, flabel.c_str(), CompIcon::Folder, -1, "", -1, "", "",
                            TreeNodeKind::Folder, -1, 0, -1, g.index, g.IsExpanded());

                        // 1) 子文件夹优先，保持与原版 e.exe / MFC 一致的层级次序
                        add_folder_level(fnode, g.index);

                        // 2) 程序集 / 类模块
                        for (uint32_t mid : g.memberIds) {
                            auto it = asm_by_id.find(mid);
                            if (it != asm_by_id.end() && grouped_asm_ids.insert(mid).second) {
                                add_asm_node(fnode, it->second);
                            }
                        }
                        // 3) 窗口 / 页面
                        if (!windowless) {
                            for (uint32_t mid : g.memberIds) {
                                auto it = form_by_id.find(mid);
                                if (it != form_by_id.end() && grouped_form_ids.insert(mid).second) {
                                    add_form_node(fnode, it->second);
                                }
                            }
                        }
                        // 4) 图片与声音资源
                        for (uint32_t mid : g.memberIds) {
                            auto pit = pic_by_id.find(mid);
                            if (pit != pic_by_id.end() && grouped_res_ids.insert(mid).second) {
                                add_pic_node(fnode, pit->second);
                                continue;
                            }
                            auto sit = snd_by_id.find(mid);
                            if (sit != snd_by_id.end() && grouped_res_ids.insert(mid).second) {
                                add_snd_node(fnode, sit->second);
                            }
                        }
                        // 5) 原版 .e 可能归类的全局变量 / 自定义数据类型 / DLL 命令 / 常量条目
                        int32_t fg = -1, fdt = -1, fdll = -1, fcst = -1;
                        for (uint32_t mid : g.memberIds) {
                            if (auto git = global_by_id.find(mid); git != global_by_id.end()) {
                                const auto& v = raw.program.globals[git->second];
                                if (!(v.flags & 0x0200u) && !v.name.empty()) {
                                    if (fg < 0) fg = app.prog_model.add(fnode, "全局变量表", CompIcon::ProgGlobal, -1, "code:globals");
                                    app.prog_model.add(fg, v.name.c_str(), CompIcon::ProgGlobal, -1, "code:globals");
                                }
                            } else if (auto dit = dt_by_id.find(mid); dit != dt_by_id.end()) {
                                const auto& v = raw.program.dataTypes[dit->second];
                                if (!(v.flags & 0x02u) && !v.name.empty()) {
                                    if (fdt < 0) fdt = app.prog_model.add(fnode, "自定义数据类型", CompIcon::ProgDataType, -1, "code:datatypes");
                                    const int32_t dn = app.prog_model.add(fdt, v.name.c_str(), CompIcon::ProgDataType, -1, "code:datatypes");
                                    app.prog_model.nodes[static_cast<size_t>(dn)].node_kind = TreeNodeKind::DataType;
                                    app.prog_model.nodes[static_cast<size_t>(dn)].data_type_index = static_cast<int32_t>(dit->second);
                                }
                            } else if (auto dlit = dll_by_id.find(mid); dlit != dll_by_id.end()) {
                                const auto& v = raw.program.dllCommands[dlit->second];
                                if (!(v.flags & 0x04u) && !v.name.empty()) {
                                    if (fdll < 0) fdll = app.prog_model.add(fnode, "动态库命令表", CompIcon::ProgDll, -1, "code:dll");
                                    const int32_t dln = app.prog_model.add(fdll, v.name.c_str(), CompIcon::ProgDll, -1, "code:dll");
                                    app.prog_model.nodes[static_cast<size_t>(dln)].node_kind = TreeNodeKind::DllCommand;
                                    app.prog_model.nodes[static_cast<size_t>(dln)].dll_cmd_index = static_cast<int32_t>(dlit->second);
                                }
                            } else if (auto cit = const_by_id.find(mid); cit != const_by_id.end()) {
                                const auto& v = raw.resource.constants[cit->second];
                                if (!v.hidden && !v.name.empty()) {
                                    if (fcst < 0) fcst = app.prog_model.add(fnode, "常量表", CompIcon::ProgConst, -1, "code:constants");
                                    app.prog_model.add(fcst, v.name.c_str(), CompIcon::ProgConst, -1, "code:constants");
                                }
                            }
                        }
                    }
                };
            add_folder_level(r_data, 0u);
        }

        std::vector<size_t> ungrouped_asms;
        ungrouped_asms.reserve(raw.program.assemblies.size());
        for (size_t i = 0; i < raw.program.assemblies.size(); ++i) {
            if (!grouped_asm_ids.contains(raw.program.assemblies[i].id) &&
                assembly_visible_in_tree(i)) {
                ungrouped_asms.push_back(i);
            }
        }
        if (raw.editFilter.groups.empty() || !ungrouped_asms.empty()) {
            const int32_t r_asm = app.prog_model.add(r_data, "程序集与类模块", CompIcon::ProgAsmGroup);
            for (size_t i : ungrouped_asms) {
                add_asm_node(r_asm, i);
            }
        }
        if (!is_project_windowless(app) && !raw.resource.forms.empty()) {
            std::vector<size_t> ungrouped_forms;
            ungrouped_forms.reserve(raw.resource.forms.size());
            for (size_t fi = 0; fi < raw.resource.forms.size(); ++fi) {
                if (!grouped_form_ids.contains(raw.resource.forms[fi].id)) {
                    ungrouped_forms.push_back(fi);
                }
            }
            if (raw.editFilter.groups.empty() || !ungrouped_forms.empty()) {
                if (using_mobile_native(app)) {
                    const int32_t r_pages = app.prog_model.add(r_data, "页面", CompIcon::ProgFormGroup);
                    for (size_t fi : ungrouped_forms) {
                        add_form_node(r_pages, fi);
                    }
                } else {
                    const int32_t r_win = app.prog_model.add(r_data, "窗口", CompIcon::ProgFormGroup);
                    const int32_t r_pages = using_universal(app) ?
                        app.prog_model.add(r_data, "页面", CompIcon::ProgFormGroup) : -1;
                    for (size_t fi : ungrouped_forms) {
                        const auto& f = raw.resource.forms[fi];
                        const auto group = r_pages >= 0 && eobjparse::universal::is_page(f) ? r_pages : r_win;
                        add_form_node(group, fi);
                    }
                }
            }
        }
        size_t visible_global_count = 0;
        for (const auto& g : raw.program.globals) {
            if (!(g.flags & 0x0200u)) ++visible_global_count;
        }
        app.prog_model.add(r_data,
            ("全局变量表 (" + std::to_string(visible_global_count) + ")").c_str(),
            CompIcon::ProgGlobal, -1, "code:globals");
        size_t visible_dt_count = 0;
        for (const auto& dt : raw.program.dataTypes) {
            if (!(dt.flags & 0x02u)) ++visible_dt_count;
        }
        const int32_t r_dt = app.prog_model.add(r_data,
            ("自定义数据类型 (" + std::to_string(visible_dt_count) + ")").c_str(),
            CompIcon::ProgDataType, -1, "code:datatypes");
        for (size_t di = 0; di < raw.program.dataTypes.size(); ++di) {
            const auto& dt = raw.program.dataTypes[di];
            if (dt.flags & 0x02u) continue; // 隐藏数据类型不显示，与「自定义数据类型 (N)」计数保持一致
            const int32_t dt_node = app.prog_model.add(
                r_dt, dt.name.c_str(), CompIcon::ProgDataType, -1, "code:datatypes");
            app.prog_model.nodes[static_cast<size_t>(dt_node)].node_kind = TreeNodeKind::DataType;
            app.prog_model.nodes[static_cast<size_t>(dt_node)].data_type_index = static_cast<int32_t>(di);
        }
        size_t visible_dll_count = 0;
        for (const auto& d : raw.program.dllCommands) {
            if (!(d.flags & 0x04u)) ++visible_dll_count;
        }
        const int32_t r_dll = app.prog_model.add(r_data,
            ("动态库命令表 (" + std::to_string(visible_dll_count) + ")").c_str(),
            CompIcon::ProgDll, -1, "code:dll");
        for (size_t di = 0; di < raw.program.dllCommands.size(); ++di) {
            const auto& d = raw.program.dllCommands[di];
            if (d.flags & 0x04u) continue;
            if (d.name.empty()) continue;
            const int32_t dll_node = app.prog_model.add(
                r_dll, d.name.c_str(), CompIcon::ProgDll, -1, "code:dll");
            app.prog_model.nodes[static_cast<size_t>(dll_node)].node_kind = TreeNodeKind::DllCommand;
            app.prog_model.nodes[static_cast<size_t>(dll_node)].dll_cmd_index = static_cast<int32_t>(di);
        }
        size_t pure_const_count = 0;
        for (const auto& c : raw.resource.constants) {
            if (!c.hidden && edk::ids::ResourceKindOf(c.id) == edk::ids::ResourceKind::Constant) ++pure_const_count;
        }
        app.prog_model.add(r_data,
            ("常量表 (" + std::to_string(pure_const_count) + ")").c_str(),
            CompIcon::ProgConst, -1, "code:constants");

        const std::string res_hdr = "图片与声音资源 (" + std::to_string(pic_res.size() + snd_res.size()) + ")";
        // 资源节点仅作为入口：不展开树子项，点击直接跳转到资源页
        app.prog_model.add(r_data, res_hdr.c_str(), CompIcon::ProgResGroup, -1, "code:resources");

        const auto& mods = raw.moduleRecords.modules;
        const std::string mod_hdr = "模块引用表 (" + std::to_string(mods.size()) + ")";
        const int32_t r_mod = app.prog_model.add(r_data, mod_hdr.c_str(), CompIcon::ProgModGroup, -1, "dialog:module_manager");

        // 预建按高字节分桶的排序区间表，一次线性扫描把全部模块声明桩归入对应模块（O((A+H+D+G+L+C) log R)）
        struct ModIdRangeEntry {
            uint32_t base = 0;
            uint32_t end = 0;
            uint32_t prefix_max_end = 0;
            size_t   mod_idx = 0;
        };
        struct ModSymbolBucket {
            std::vector<const eobjparse::sections::Assembly*> classes;
            std::unordered_set<uint32_t> class_ids;
            std::vector<const eobjparse::sections::Handler*> subs;
            std::unordered_map<uint32_t, std::vector<const eobjparse::sections::Handler*>> cls_methods;
            std::vector<const eobjparse::sections::DataType*> dts;
            std::vector<const eobjparse::sections::Variable*> globals;
            std::vector<const eobjparse::sections::DllCommand*> dlls;
            std::vector<const eobjparse::sections::ResourceConstant*> consts;
        };
        std::vector<ModSymbolBucket> mod_buckets(mods.size());
        std::unordered_map<uint32_t, std::vector<ModIdRangeEntry>> mod_ranges_by_hi;
        for (size_t mi = 0; mi < mods.size(); ++mi) {
            for (const auto& r : mods[mi].ranges) {
                if (r.count == 0u) continue;
                const uint32_t hi = r.id & 0xFF000000u;
                const uint32_t base = r.id & 0x00FFFFFFu;
                const uint32_t end = (r.count > 0x01000000u - base) ? 0x01000000u : (base + r.count);
                mod_ranges_by_hi[hi].push_back({base, end, 0u, mi});
            }
        }
        for (auto& [hi, vec] : mod_ranges_by_hi) {
            std::sort(vec.begin(), vec.end(), [](const ModIdRangeEntry& a, const ModIdRangeEntry& b) {
                return a.base < b.base || (a.base == b.base && a.mod_idx < b.mod_idx);
            });
            uint32_t cur_max = 0u;
            for (auto& e : vec) {
                if (e.end > cur_max) cur_max = e.end;
                e.prefix_max_end = cur_max;
            }
        }
        auto for_each_owner_mod = [&](uint32_t id, auto&& on_mod) {
            if (id == 0u || mod_ranges_by_hi.empty()) return;
            const auto it = mod_ranges_by_hi.find(id & 0xFF000000u);
            if (it == mod_ranges_by_hi.end()) return;
            const uint32_t lo = id & 0x00FFFFFFu;
            const auto& vec = it->second;
            auto hi_it = std::upper_bound(vec.begin(), vec.end(), lo,
                [](uint32_t v, const ModIdRangeEntry& e) { return v < e.base; });
            size_t pos = static_cast<size_t>(hi_it - vec.begin());
            while (pos > 0) {
                --pos;
                if (vec[pos].prefix_max_end <= lo) break;
                if (lo < vec[pos].end) {
                    on_mod(vec[pos].mod_idx);
                }
            }
        };
        if (!mod_ranges_by_hi.empty()) {
            for (const auto& a : raw.program.assemblies) {
                if (!a.IsClass()) continue;
                for_each_owner_mod(a.id, [&](size_t mi) {
                    auto& b = mod_buckets[mi];
                    if (b.class_ids.insert(a.id).second) b.classes.push_back(&a);
                });
            }
            for (const auto& h : raw.program.handlers) {
                if (h.name.empty()) continue;
                for_each_owner_mod(h.id, [&](size_t mi) {
                    auto& b = mod_buckets[mi];
                    if (b.class_ids.contains(h.assembly)) {
                        if (h.name != "_初始化" && h.name != "_销毁") {
                            auto& mv = b.cls_methods[h.assembly];
                            if (mv.empty() || mv.back() != &h) mv.push_back(&h);
                        }
                    } else {
                        if (b.subs.empty() || b.subs.back() != &h) b.subs.push_back(&h);
                    }
                });
            }
            for (const auto& dt : raw.program.dataTypes) {
                if (dt.name.empty()) continue;
                for_each_owner_mod(dt.id, [&](size_t mi) {
                    auto& v = mod_buckets[mi].dts;
                    if (v.empty() || v.back() != &dt) v.push_back(&dt);
                });
            }
            for (const auto& g : raw.program.globals) {
                if (g.name.empty()) continue;
                for_each_owner_mod(g.id, [&](size_t mi) {
                    auto& v = mod_buckets[mi].globals;
                    if (v.empty() || v.back() != &g) v.push_back(&g);
                });
            }
            for (const auto& d : raw.program.dllCommands) {
                if (d.name.empty()) continue;
                for_each_owner_mod(d.id, [&](size_t mi) {
                    auto& v = mod_buckets[mi].dlls;
                    if (v.empty() || v.back() != &d) v.push_back(&d);
                });
            }
            for (const auto& c : raw.resource.constants) {
                if (c.name.empty()) continue;
                for_each_owner_mod(c.id, [&](size_t mi) {
                    auto& v = mod_buckets[mi].consts;
                    if (v.empty() || v.back() != &c) v.push_back(&c);
                });
            }
        }

        for (size_t mi = 0; mi < mods.size(); ++mi) {
            const auto& m = mods[mi];
            const std::string resolved = core::resolve_module_reference_path_cached(
                m.path, app.project_doc.path_utf8, app.general_settings.module_dirs);
            const std::string base_name = m.name.empty() ? ("模块" + std::to_string(mi + 1)) : m.name;
            // 模块记录里的 name 是模块内部程序名（可能被简写成「精易模块」），
            // 程序树显示实际模块文件名全名，便于区分不同版本/改版。
            std::string display_name = base_name;
            {
                const std::string& src_path = !resolved.empty() ? resolved : m.path;
                if (!src_path.empty()) {
                    const std::string fn = core::fs_path_to_utf8(core::utf8_to_fs_path(src_path).filename());
                    if (!fn.empty()) display_name = fn;
                }
            }
            std::string ml = display_name;
            std::string status_tag = "已加载";
            if (resolved.empty()) {
                ml += " [缺失]";
                status_tag = "模块文件缺失";
            } else {
                const std::string pw = core::lookup_module_password(app.project_doc, m.path, m.name);
                const auto st = probe_ec_module_status_cached(app, resolved, pw);
                if (st.loaded && st.runtime_kind == core::EcRuntimeKind::Legacy &&
                    !st.was_encrypted && !st.protected_module) {
                    ml += " [旧版模块]";
                    status_tag = "旧版 krnln 模块";
                } else if (st.runtime_kind == core::EcRuntimeKind::Legacy &&
                           (st.was_encrypted || st.protected_module || st.needs_password || st.wrong_password)) {
                    ml += " [加密旧版]";
                    status_tag = "加密旧版模块";
                } else if (st.needs_password || st.wrong_password) {
                    ml += " [已加密]";
                    status_tag = "加密模块（需密码）";
                } else if (st.loaded && st.runtime_kind == core::EcRuntimeKind::Ert) {
                    status_tag = "现代 ERT 模块";
                }
            }

            const auto& bucket = mod_buckets[mi];
            const auto& mod_classes = bucket.classes;
            const auto& mod_subs = bucket.subs;
            const auto& mod_dts = bucket.dts;
            const auto& mod_globals = bucket.globals;
            const auto& mod_dlls = bucket.dlls;
            const auto& mod_consts = bucket.consts;

            std::string mod_detail = "易模块：" + display_name + "  [" + status_tag + "]\n";
            mod_detail += "路径：" + (!resolved.empty() ? resolved : m.path) + "\n";
            mod_detail += "公开接口：子程序 " + std::to_string(mod_subs.size()) +
                          " / 类模块 " + std::to_string(mod_classes.size()) +
                          " / 数据类型 " + std::to_string(mod_dts.size()) +
                          " / 全局变量 " + std::to_string(mod_globals.size()) +
                          " / DLL命令 " + std::to_string(mod_dlls.size()) +
                          " / 常量 " + std::to_string(mod_consts.size());

            const int32_t mod_node_id = app.prog_model.add(
                r_mod, ml.c_str(), CompIcon::ProgModItem, -1, "",
                -1, mod_detail.c_str(), "", TreeNodeKind::ModuleRef, -1, 0,
                static_cast<int32_t>(mi), 0u, /*init_expanded=*/false);
            {
                auto& mnd = app.prog_model.nodes[static_cast<size_t>(mod_node_id)];
                if (!resolved.empty()) mnd.lib_path = resolved;
                mnd.hint_kind = 10;
                mnd.hint_name = status_tag;
                mnd.hint_owner = base_name;
            }

            // 程序树只显示模块节点，不展开模块公开命令/类型等子项；
            // 公开声明桩仍保留在工程数据中，供编译合并与代码补全使用。
        }
    }
    rebind_prog_tree();
}


core::CoreLibraryMeta current_core_meta(const IdeApp& app) {
    core::CoreLibraryMeta m;
    if (app.fne_host.core_loaded()) {
        const auto& c = app.fne_host.core();
        if (!c.guid.empty()) m.guid = c.guid;
        if (!c.name.empty()) m.name = c.name;
        if (c.major_ver > 0) m.major_ver = static_cast<uint32_t>(c.major_ver);
        if (c.minor_ver >= 0) m.minor_ver = static_cast<uint32_t>(c.minor_ver);
        if (c.cmd_count > 0) m.cmd_count = static_cast<uint32_t>(c.cmd_count);
        if (c.type_count > 0) m.type_count = static_cast<uint32_t>(c.type_count);
        if (c.const_count > 0) m.const_count = static_cast<uint32_t>(c.const_count);
    }
    return m;
}


void refresh_prop_target_combo(IdeApp& app, size_t select_idx) {
    if (!app.prop_target || !app.fne_host.core_loaded()) return;
    app.prop_target_syncing = true;
    app.prop_target_labels.clear();
    const auto& units = designer_units(app);

    size_t valid_multi = 0;
    if (app.selected_live_units.size() >= 2u) {
        for (size_t idx : app.selected_live_units) {
            if (idx > 0 && idx < units.size()) ++valid_multi;
        }
    }
    auto& ds = ensure_designer_subsystem(app);
    ds.prop_target_has_multi_header = (valid_multi >= 2u);
    app.prop_target_labels.reserve(units.size() + (ds.prop_target_has_multi_header ? 1u : 0u));
    if (ds.prop_target_has_multi_header) {
        app.prop_target_labels.push_back("已选 " + std::to_string(valid_multi) + " 个组件 (公共属性)");
    }
    for (const auto& u : units) {
        app.prop_target_labels.push_back(u.name + " (" + u.type_name + ")");
    }
    const alg_item_model m = make_string_vec_model(&app.prop_target_labels);
    algui_combo_box_set_model(app.prop_target, &m);
    if (!units.empty()) {
        const size_t clamped = std::min(select_idx, units.size() - 1);
        const int32_t combo_sel = ds.prop_target_has_multi_header ? 0 : static_cast<int32_t>(clamped);
        algui_combo_box_set_selected(app.prop_target, combo_sel);
        app.prop_target_syncing = false;
        populate_fne_property_grid(app, clamped);
    } else {
        app.prop_target_syncing = false;
    }
}

} // namespace easycore_ide
