#include "libview_ui_paint_common.hpp"
#include "win_assoc.hpp"

#include <algui/algui_animation.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include <algorithm>
#include <fstream>
#include <sstream>
#include <unordered_map>

namespace libview::ui {
using namespace detail;

namespace {

bool write_text_file(const std::filesystem::path& path, std::string_view content) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    return static_cast<bool>(out);
}

std::string format_lib_arg_type(const easy_libmeta::LibraryMeta& lib, const easy_libmeta::CommandArgMeta& a) {
    return decode_data_type_name(a.type, &lib);
}

#ifdef _WIN32
void set_native_window_title(alg_window win, std::string_view title_utf8) {
    if (!win) return;
    HWND hwnd = static_cast<HWND>(alg_window_native_handle(win));
    if (!hwnd) return;
    const int n = ::MultiByteToWideChar(CP_UTF8, 0, title_utf8.data(), static_cast<int>(title_utf8.size()), nullptr, 0);
    if (n <= 0) return;
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, title_utf8.data(), static_cast<int>(title_utf8.size()), w.data(), n);
    ::SetWindowTextW(hwnd, w.c_str());
}
#else
void set_native_window_title(alg_window, std::string_view) {}
#endif

} // namespace

// Developer Code Formatters

std::string format_lib_cmd_call(const easy_libmeta::LibraryMeta& lib,
                                const easy_libmeta::CommandMeta& cmd,
                                bool with_arg_hints) {
    std::ostringstream oss;
    oss << cmd.name << " (";
    for (std::size_t i = 0; i < cmd.args.size(); ++i) {
        if (i > 0) oss << ", ";
        const auto& a = cmd.args[i];
        const std::string aname = a.name.empty() ? ("参数" + std::to_string(i + 1)) : a.name;
        const bool is_opt = (a.state & edk::abi::Raw(edk::abi::ArgState::HasDefaultValue)) != 0 ||
                            (a.state & edk::abi::Raw(edk::abi::ArgState::DefaultValueEmpty)) != 0;
        const bool is_ref = (a.state & edk::abi::Raw(edk::abi::ArgState::ReceiveVar)) != 0 ||
                            (a.state & edk::abi::Raw(edk::abi::ArgState::ReceiveVarOrArray)) != 0 ||
                            (a.state & edk::abi::Raw(edk::abi::ArgState::ReceiveVarArray)) != 0;
        if (with_arg_hints) {
            if (is_opt) oss << "[";
            oss << format_lib_arg_type(lib, a) << " " << aname;
            if (is_ref) oss << " 参考";
            if (is_opt) oss << "]";
        } else {
            oss << aname;
        }
    }
    oss << ")";
    return oss.str();
}

std::string format_lib_cmd_decl(const easy_libmeta::LibraryMeta& lib,
                                const easy_libmeta::CommandMeta& cmd) {
    std::ostringstream oss;
    const std::string ret = decode_data_type_name(cmd.return_type, &lib);
    oss << "调用格式: 〈" << (ret.empty() ? "无返回值" : ret)
        << "〉 " << format_lib_cmd_call(lib, cmd, true);
    if (!cmd.english.empty()) oss << "\n英文名称: " << cmd.english;
    if (!cmd.symbol.empty())  oss << "\nC 符号: " << cmd.symbol;
    if (!cmd.explain.empty()) oss << "\n说明: " << cmd.explain;
    for (std::size_t i = 0; i < cmd.args.size(); ++i) {
        const auto& a = cmd.args[i];
        const auto tags = decode_arg_state_tags(a.state);
        oss << "\n  参数<" << (i + 1) << "> " << (a.name.empty() ? "未命名" : a.name)
            << " (" << format_lib_arg_type(lib, a);
        for (const auto& tg : tags) oss << ", " << tg;
        oss << ")";
        if (!a.explain.empty()) oss << ": " << a.explain;
    }
    return oss.str();
}

std::string format_ec_sub_call(const EcSubroutine& sub, bool with_arg_hints) {
    std::ostringstream oss;
    if (sub.is_class_method && !sub.assembly_name.empty()) {
        oss << sub.assembly_name << ".";
    }
    oss << sub.name << " (";
    for (std::size_t i = 0; i < sub.args.size(); ++i) {
        if (i > 0) oss << ", ";
        const auto& a = sub.args[i];
        const std::string aname = a.name.empty() ? ("参数" + std::to_string(i + 1)) : a.name;
        if (with_arg_hints) {
            if (a.optional) oss << "[";
            oss << a.type_name << " " << aname;
            if (a.by_ref) oss << " 参考";
            if (a.is_array) oss << "[]";
            if (a.optional) oss << "]";
        } else {
            oss << aname;
        }
    }
    oss << ")";
    return oss.str();
}

std::string format_ec_sub_decl(const EcSubroutine& sub) {
    std::ostringstream oss;
    oss << ".子程序 " << sub.name << ", "
        << (sub.return_type == "无返回值" ? "" : sub.return_type) << ", "
        << (sub.is_public ? "公开" : "");
    if (!sub.remark.empty()) oss << ", " << sub.remark;
    for (const auto& a : sub.args) {
        oss << "\n.参数 " << a.name << ", " << a.type_name;
        std::string flags;
        if (a.by_ref)   flags += "参考 ";
        if (a.optional) flags += "可空 ";
        if (a.is_array) flags += "数组 ";
        while (!flags.empty() && flags.back() == ' ') flags.pop_back();
        if (!flags.empty() || !a.remark.empty()) {
            oss << ", " << flags;
            if (!a.remark.empty()) oss << ", " << a.remark;
        }
    }
    return oss.str();
}

std::string format_ec_dll_decl(const EcConstantItem& it) {
    std::ostringstream oss;
    oss << ".DLL命令 " << it.name << ", "
        << (it.type_label == "无返回值" ? "" : it.type_label) << ", "
        << "\"" << it.dll_library << "\", \"" << it.dll_api << "\", "
        << (it.is_public ? "公开" : "");
    if (!it.remark.empty()) oss << ", " << it.remark;
    for (const auto& a : it.dll_args) {
        oss << "\n    .参数 " << a.name << ", " << a.type_name;
        std::string flags;
        if (a.by_ref)   flags += "传址 ";
        if (a.is_array) flags += "数组 ";
        while (!flags.empty() && flags.back() == ' ') flags.pop_back();
        if (!flags.empty() || !a.remark.empty()) {
            oss << ", " << flags;
            if (!a.remark.empty()) oss << ", " << a.remark;
        }
    }
    return oss.str();
}

void LibViewApp::refresh_installed_catalog() {
    libs_root = discover_libs_root(exe_dir);
    installed = scan_installed_libraries(libs_root);
    rebuild_drawer_filter();
}

void LibViewApp::rebuild_drawer_filter() {
    filtered_drawer.clear();
    const std::string q = to_lower_ascii(drawer_query);
    for (int32_t i = 0; i < static_cast<int32_t>(installed.size()); ++i) {
        const auto& e = installed[static_cast<size_t>(i)];
        if (drawer_filter_mode == 1 && !(e.has_linux || e.has_android)) continue;
        if (drawer_filter_mode == 2 && !(e.has_ide_contributes || e.has_attr_schemas)) continue;
        if (!q.empty()) {
            if (!contains_ci(e.stem, q) && !contains_ci(e.display_name, q) && !contains_ci(e.guid, q)) {
                continue;
            }
        }
        filtered_drawer.push_back(i);
    }
    const float total_h = static_cast<float>(filtered_drawer.size()) * kDrawerRowH + 10.0f;
    drawer_max_scroll = std::max(0.0f, total_h - std::max(1.0f, drawer_list_rect.h));
    if (drawer_scroll.target > drawer_max_scroll) {
        alg_spring_set_target(&drawer_scroll, drawer_max_scroll);
    }
}

void LibViewApp::build_document_indices() {
    cmd_categories.clear();
    cmd_cat_items.clear();
    ec_assemblies.clear();
    ec_dll_groups.clear();

    if (doc_mode == DocMode::SupportLib && has_lib) {
        std::unordered_map<std::string, int32_t> cat_map;
        for (int32_t i = 0; i < static_cast<int32_t>(lib.meta.commands.size()); ++i) {
            const auto& c = lib.meta.commands[static_cast<size_t>(i)];
            std::string cname;
            if (c.category > 0 && static_cast<size_t>(c.category) <= lib.meta.categories.size()) {
                cname = clean_category_name(lib.meta.categories[static_cast<size_t>(c.category - 1)]);
            }
            if (cname.empty()) {
                cname = (c.category == -1) ? "类型成员方法" : "其他命令";
            }
            auto it = cat_map.find(cname);
            int32_t ci = 0;
            if (it == cat_map.end()) {
                ci = static_cast<int32_t>(cmd_categories.size());
                cat_map.emplace(cname, ci);
                cmd_categories.push_back(cname);
                cmd_cat_items.emplace_back();
            } else {
                ci = it->second;
            }
            cmd_cat_items[static_cast<size_t>(ci)].push_back(i);
        }
    } else if (doc_mode == DocMode::EcModule && has_ec) {
        std::unordered_map<std::string, int32_t> asm_map;
        for (int32_t i = 0; i < static_cast<int32_t>(ec_mod.subroutines.size()); ++i) {
            const auto& s = ec_mod.subroutines[static_cast<size_t>(i)];
            if (s.is_class_method) continue;
            const std::string aname = s.assembly_name.empty() ? "全局子程序" : s.assembly_name;
            auto it = asm_map.find(aname);
            int32_t ai = 0;
            if (it == asm_map.end()) {
                ai = static_cast<int32_t>(ec_assemblies.size());
                asm_map.emplace(aname, ai);
                ec_assemblies.push_back(EcAssemblyGroup{aname, {}});
            } else {
                ai = it->second;
            }
            ec_assemblies[static_cast<size_t>(ai)].sub_indices.push_back(i);
        }

        // Group .ec DLL commands by normalized DLL/SO library filename
        std::unordered_map<std::string, int32_t> dll_map;
        for (int32_t i = 0; i < static_cast<int32_t>(ec_mod.consts_and_dlls.size()); ++i) {
            const auto& it = ec_mod.consts_and_dlls[static_cast<size_t>(i)];
            if (it.kind != EcConstantItem::Kind::DllCommand) continue;
            std::string raw = it.dll_library.empty() ? "(未指定库文件)" : it.dll_library;
            std::string key = to_lower_ascii(raw);
            auto dit = dll_map.find(key);
            int32_t gi = 0;
            if (dit == dll_map.end()) {
                gi = static_cast<int32_t>(ec_dll_groups.size());
                dll_map.emplace(key, gi);
                const bool is_so = (key.find(".so") != std::string::npos);
                ec_dll_groups.push_back(EcDllGroupEntry{raw, {}, is_so});
            } else {
                gi = dit->second;
            }
            ec_dll_groups[static_cast<size_t>(gi)].item_indices.push_back(i);
        }
        std::sort(ec_dll_groups.begin(), ec_dll_groups.end(),
                  [](const EcDllGroupEntry& a, const EcDllGroupEntry& b) {
                      if (a.item_indices.size() != b.item_indices.size()) {
                          return a.item_indices.size() > b.item_indices.size();
                      }
                      return to_lower_ascii(a.dll_name) < to_lower_ascii(b.dll_name);
                  });
    }
}

void LibViewApp::select_initial_tab_compat(int32_t tab_idx) {
    if (!has_document()) return;
    if (doc_mode == DocMode::SupportLib && has_lib) {
        if (tab_idx == 1 && !lib.meta.commands.empty()) {
            select_tree_key("lib:cmd:0", false, true);
        } else if (tab_idx == 2 && !lib.meta.types.empty()) {
            select_tree_key("lib:type:0", false, true);
        } else if (tab_idx == 3 && !lib.meta.constants.empty()) {
            select_tree_key("lib:const:0", false, true);
        } else if (tab_idx == 4) {
            select_tree_key("lib:ext", false, true);
        } else if (tab_idx == 5) {
            if (!lib.binary_deps.empty() && !lib.binary_deps[0].imports.empty()) {
                select_tree_key("lib:binimp:0:0", false, true);
            } else {
                select_tree_key("lib:deps", false, true);
            }
        } else {
            select_tree_key("lib:info", false, true);
        }
    } else if (doc_mode == DocMode::EcModule && has_ec) {
        if (tab_idx == 1) {
            int32_t pick = -1;
            for (int32_t i = 0; i < static_cast<int32_t>(ec_mod.subroutines.size()); ++i) {
                if (ec_mod.subroutines[static_cast<size_t>(i)].is_public &&
                    !ec_mod.subroutines[static_cast<size_t>(i)].is_class_method) {
                    pick = i;
                    break;
                }
            }
            if (pick >= 0) select_tree_key("ec:sub:" + std::to_string(pick), false, true);
            else select_tree_key("ec:subs", false, true);
        } else if (tab_idx == 2) {
            int32_t pick = -1;
            for (int32_t i = 0; i < static_cast<int32_t>(ec_mod.types_and_classes.size()); ++i) {
                if (ec_mod.types_and_classes[static_cast<size_t>(i)].kind == EcTypeOrClass::Kind::Class &&
                    ec_mod.types_and_classes[static_cast<size_t>(i)].is_public) {
                    pick = i;
                    break;
                }
            }
            if (pick >= 0) select_tree_key("ec:type:" + std::to_string(pick), false, true);
            else select_tree_key("ec:classes", false, true);
        } else if (tab_idx == 3) {
            select_tree_key(ec_dll_groups.empty() ? "ec:deps" : "ec:dll:0", false, true);
        } else if (tab_idx == 4) {
            select_tree_key("ec:sections", false, true);
        } else if (tab_idx == 5) {
            select_tree_key("ec:deps", false, true);
        } else {
            select_tree_key("ec:info", false, true);
        }
    } else if (doc_mode == DocMode::BinaryFile && has_bin) {
        if (tab_idx == 1 && !bin_file.imports.empty()) select_tree_key("bin:imp:0", false, true);
        else if (tab_idx == 2 && !bin_file.exports.empty()) select_tree_key("bin:exports", false, true);
        else select_tree_key("bin:info", false, true);
    }
}

bool LibViewApp::open_target(const std::filesystem::path& path, bool force_sandbox, bool show_toast_msg) {
    const std::string ext = edk::pkg::lower_ascii(edk::pkg::path_to_utf8(path.extension()));

    tree_query.clear();
    if (tree_search) alg_widget_set_text(tree_search, "");
    expanded_keys.clear();
    chevron_springs.clear();
    nav_history.clear();
    tree_sel_initialized = false;
    alg_spring_snap(&tree_scroll, 0.0f);
    alg_spring_snap(&detail_scroll, 0.0f);

    if (ext == ".dll" || ext == ".so") {
        BinaryDepsInfo binfo = inspect_binary_dependencies(path);
        if (!binfo.ok) {
            last_error = binfo.error;
            if (show_toast_msg) show_toast("解析二进制失败: " + binfo.error, 3);
            return false;
        }
        bin_file = std::move(binfo);
        has_bin = true;
        has_lib = false;
        has_ec = false;
        doc_mode = DocMode::BinaryFile;
        last_error.clear();
        build_document_indices();
        rebuild_tree();
        select_tree_key("bin:info", false, true);
        if (window) {
            set_native_window_title(window, bin_file.filename + " · EasyLibView");
            layout_chrome(alg_widget_get_bounds(canvas_w));
        }
        if (show_toast_msg) {
            show_toast("已分析二进制: " + bin_file.filename + " (" + std::to_string(bin_file.imports.size()) + " 个导入库)", 1);
        }
        return true;
    }

    if (ext == ".ec") {
        LoadedEcModule loaded_ec{};
        std::string err;
        if (!load_ec_module_file(path, libs_root, loaded_ec, err)) {
            last_error = err;
            if (show_toast_msg) show_toast("加载 .ec 模块失败: " + err, 3);
            return false;
        }
        ec_mod = std::move(loaded_ec);
        has_ec = true;
        has_lib = false;
        has_bin = false;
        doc_mode = DocMode::EcModule;
        last_error.clear();
        ec_public_only = true;
        build_document_indices();
        rebuild_tree();
        select_tree_key("ec:info", false, true);

        if (window) {
            const std::string title = (ec_mod.name.empty() ? ec_mod.file_stem : ec_mod.name) + " · EasyLibView";
            set_native_window_title(window, title);
            layout_chrome(alg_widget_get_bounds(canvas_w));
        }
        if (show_toast_msg) {
            const std::string title = ec_mod.name.empty() ? ec_mod.file_stem : ec_mod.name;
            show_toast("已打开模块: " + title + " (" + std::to_string(ec_mod.public_sub_count) + " 公开子程序)", 1);
        }
        return true;
    }

    LoadOptions lopts{};
    lopts.exe_dir = exe_dir;
    lopts.force_sandbox_probe = force_sandbox;

    LoadedLibrary loaded{};
    std::string err;
    if (!load_library_target(path, lopts, loaded, err)) {
        last_error = err;
        if (show_toast_msg) show_toast("加载失败: " + err, 3);
        return false;
    }

    lib = std::move(loaded);
    has_lib = true;
    has_ec = false;
    has_bin = false;
    doc_mode = DocMode::SupportLib;
    last_error.clear();
    build_document_indices();
    rebuild_tree();
    select_tree_key("lib:info", false, true);

    if (window) {
        const std::string title = (lib.meta.name.empty() ? lib.meta.file_stem : lib.meta.name) + " · EasyLibView";
        set_native_window_title(window, title);
        layout_chrome(alg_widget_get_bounds(canvas_w));
    }
    if (show_toast_msg) {
        const std::string title = lib.meta.name.empty() ? lib.meta.file_stem : lib.meta.name;
        const std::string msg = lib.sandbox_isolated
                                    ? ("沙盒探针已读取: " + title + " (" + std::to_string(lib.pe_bitness) + "-bit)")
                                    : ("已打开支持库: " + title);
        show_toast(msg, 1);
    }
    return true;
}

void LibViewApp::handle_key_down(uint32_t vk) {
    if (!has_document() || drawer_open || tree_nodes.empty()) return;
#ifdef _WIN32
    const int32_t cur = find_tree_row_by_key(selected_key);
    if (vk == VK_DOWN) {
        const int32_t next = (cur < 0) ? 0 : std::min(static_cast<int32_t>(tree_nodes.size()) - 1, cur + 1);
        select_tree_key(tree_nodes[static_cast<size_t>(next)].key, false, true);
    } else if (vk == VK_UP) {
        const int32_t prev = (cur <= 0) ? 0 : (cur - 1);
        select_tree_key(tree_nodes[static_cast<size_t>(prev)].key, false, true);
    } else if (vk == VK_RIGHT && cur >= 0) {
        const auto& n = tree_nodes[static_cast<size_t>(cur)];
        if (n.expandable && !n.expanded) toggle_tree_expand(n.key);
    } else if (vk == VK_LEFT && cur >= 0) {
        const auto& n = tree_nodes[static_cast<size_t>(cur)];
        if (n.expandable && n.expanded) {
            toggle_tree_expand(n.key);
        } else if (!n.parent_key.empty()) {
            select_tree_key(n.parent_key, false, true);
        }
    }
#else
    (void)vk;
#endif
}

void LibViewApp::handle_hit_click(const HitButton& hb) {
    if (hb.id >= HIT_DRAWER_FILTER_BASE && hb.id < HIT_DRAWER_FILTER_BASE + 3) {
        drawer_filter_mode = hb.id - HIT_DRAWER_FILTER_BASE;
        rebuild_drawer_filter();
        return;
    }
    if (hb.id >= HIT_METRIC_CARD_BASE && hb.id < HIT_METRIC_CARD_BASE + 4) {
        const int idx = hb.id - HIT_METRIC_CARD_BASE;
        if (doc_mode == DocMode::SupportLib) {
            const char* targets[4] = {"lib:cmds", "lib:types", "lib:consts", "lib:deps"};
            select_tree_key(targets[idx], true, true);
            expanded_keys.insert(targets[idx]);
            rebuild_tree();
        } else if (doc_mode == DocMode::EcModule) {
            const char* targets[4] = {"ec:subs", "ec:classes", "ec:dlls", "ec:deps"};
            select_tree_key(targets[idx], true, true);
            if (idx < 3) { expanded_keys.insert(targets[idx]); rebuild_tree(); }
        }
        return;
    }
    if (hb.id >= HIT_TYPE_SUBTAB_BASE && hb.id < HIT_TYPE_SUBTAB_BASE + 4) {
        type_subtab = hb.id - HIT_TYPE_SUBTAB_BASE;
        alg_spring_snap(&detail_scroll, 0.0f);
        trigger_view_entrance();
        return;
    }
    if (hb.id >= HIT_EC_TYPE_SUBTAB_BASE && hb.id < HIT_EC_TYPE_SUBTAB_BASE + 2) {
        ec_type_subtab = hb.id - HIT_EC_TYPE_SUBTAB_BASE;
        alg_spring_snap(&detail_scroll, 0.0f);
        trigger_view_entrance();
        return;
    }

    switch (hb.id) {
        case HIT_WIN_MIN:
            if (window) alg_window_minimize(window);
            break;
        case HIT_WIN_MAX:
            if (window) alg_window_toggle_maximize(window);
            break;
        case HIT_WIN_CLOSE:
            if (window) alg_window_request_close(window);
            break;

        case HIT_BTN_OPEN: {
            void* hwnd = window ? alg_window_native_handle(window) : nullptr;
            const auto chosen = show_open_library_dialog(hwnd);
            if (!chosen.empty()) {
                set_drawer_open(false);
                (void)open_target(chosen, /*force_sandbox=*/false, /*show_toast_msg=*/true);
            }
            break;
        }

        case HIT_BTN_DRAWER:
            set_drawer_open(!drawer_open);
            break;

        case HIT_DRAWER_CLOSE:
            set_drawer_open(false);
            break;

        case HIT_BTN_ASSOC: {
            std::string err;
            if (fne_associated) {
                if (unregister_viewer_associations(&err)) {
                    fne_associated = false;
                    alg_spring_set_target(&assoc_glow, 0.0f);
                    wake_animation();
                    show_toast("已解除 .fne / .fnl / .ec 文件关联", 0);
                } else {
                    show_toast("解除关联失败: " + err, 3);
                }
            } else {
                if (register_viewer_associations(&err)) {
                    fne_associated = true;
                    alg_spring_set_target(&assoc_glow, 1.0f);
                    wake_animation();
                    show_toast("已关联 .fne / .fnl / .ec，双击即可打开", 1);
                } else {
                    show_toast("关联失败: " + err, 3);
                }
            }
            break;
        }

        case HIT_BTN_EXPORT:
        case HIT_JSON_SAVE: {
            const bool is_ec = (doc_mode == DocMode::EcModule && has_ec);
            const std::string& payload = is_ec ? ec_mod.summary_json : lib.raw_json;
            if (!has_document() || payload.empty()) {
                show_toast("当前文档无 JSON 元数据可导出", 2);
                break;
            }
            void* hwnd = window ? alg_window_native_handle(window) : nullptr;
            const std::string def_name = is_ec
                                             ? ((ec_mod.file_stem.empty() ? "module" : ec_mod.file_stem) + ".ec.json")
                                             : ((lib.meta.file_stem.empty() ? "lib" : lib.meta.file_stem) + ".meta.json");
            const auto dest = show_save_json_dialog(hwnd, def_name);
            if (!dest.empty()) {
                if (write_text_file(dest, payload)) {
                    show_toast("已导出 JSON: " + edk::pkg::path_to_utf8(dest.filename()), 1);
                } else {
                    show_toast("写入文件失败", 3);
                }
            }
            break;
        }

        case HIT_JSON_COPY: {
            const bool is_ec = (doc_mode == DocMode::EcModule && has_ec);
            copy_to_clipboard(is_ec ? ec_mod.summary_json : lib.raw_json,
                              is_ec ? "已复制易模块摘要 JSON" : "已复制支持库 EDK v2 JSON");
            break;
        }

        case HIT_TREE_EXPAND_ALL:
            expand_or_collapse_all(true);
            break;

        case HIT_TREE_COLLAPSE_ALL:
            expand_or_collapse_all(false);
            break;

        case HIT_TREE_PUBLIC_TOGGLE:
            ec_public_only = !ec_public_only;
            rebuild_tree();
            show_toast(ec_public_only ? "已切换为仅显示公开项" : "已切换为显示全部项（含私有）", 0);
            break;

        case HIT_NAV_BACK:
            if (!nav_history.empty()) {
                const std::string prev = nav_history.back();
                nav_history.pop_back();
                select_tree_key(prev, /*push_history=*/false, /*ensure_visible=*/true);
            }
            break;

        case HIT_SELECT_TREE_KEY:
            if (!hb.payload.empty()) {
                select_tree_key(hb.payload, /*push_history=*/true, /*ensure_visible=*/true);
            }
            break;

        case HIT_COPY_TEXT: {
            const std::size_t sep = hb.payload.find('\n');
            if (sep != std::string::npos) {
                copy_to_clipboard(hb.payload.substr(sep + 1), hb.payload.substr(0, sep));
            } else {
                copy_to_clipboard(hb.payload, "已复制到剪贴板");
            }
            break;
        }

        case HIT_HERO_COPY_GUID:
            copy_to_clipboard(hb.payload, doc_mode == DocMode::EcModule ? "已复制模块 SHA-256" : "已复制支持库 GUID");
            break;

        case HIT_HERO_PROBE_64:
        case HIT_HERO_PROBE_32:
        case HIT_PKG_FNE_PROBE:
            if (!hb.payload.empty()) {
                (void)open_target(edk::pkg::utf8_to_path(hb.payload), /*force_sandbox=*/true, /*show_toast_msg=*/true);
            }
            break;

        case HIT_EC_OPEN_LIB:
            if (!hb.payload.empty()) {
                (void)open_target(edk::pkg::utf8_to_path(hb.payload), /*force_sandbox=*/false, /*show_toast_msg=*/true);
            }
            break;

        default:
            break;
    }
}

} // namespace libview::ui
