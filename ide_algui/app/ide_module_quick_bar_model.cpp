#include "ide_module_quick_bar_internal.hpp"
#include "ide_core/ide_pinyin.hpp"
#include "ide_core/ide_settings.hpp"
#include "ide_core/ide_text_utils.hpp"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#endif

namespace easycore_ide::module_quick_bar_detail {

namespace fs = std::filesystem;

namespace {

std::vector<std::string> collect_ide_module_scan_dirs(const IdeApp& app) {
    std::vector<std::string> dirs;
    std::unordered_set<std::string> seen;
    auto push_dir = [&](const std::string& d) {
        if (d.empty()) return;
        const std::string norm = core::fs_path_to_utf8(core::utf8_to_fs_path(d).lexically_normal());
        const std::string key = core::normalize_ide_module_pref_key(norm);
        if (key.empty() || !seen.insert(key).second) return;
        dirs.push_back(norm);
    };
    push_dir(resolve_default_ecom_dir_utf8());
    for (const auto& d : app.general_settings.module_dirs) push_dir(d);
    for (const auto& d : core::collect_module_search_dirs(app.general_settings.module_dirs)) push_dir(d);
    return dirs;
}

bool module_filename_less(std::string_view a_path, std::string_view b_path) {
    const std::string na = core::normalize_ide_module_pref_key(
        core::fs_path_to_utf8(core::utf8_to_fs_path(std::string(a_path)).filename()));
    const std::string nb = core::normalize_ide_module_pref_key(
        core::fs_path_to_utf8(core::utf8_to_fs_path(std::string(b_path)).filename()));
    if (na != nb) return na < nb;
    return core::normalize_ide_module_pref_key(a_path) < core::normalize_ide_module_pref_key(b_path);
}

} // namespace

std::string resolve_default_ecom_dir_utf8() {
    const std::string exe_dir = ec::platform::executable_dir();
    if (exe_dir.empty()) return {};
    return core::fs_path_to_utf8((core::utf8_to_fs_path(exe_dir) / "ecom").lexically_normal());
}

bool list_contains_module_path(const std::vector<std::string>& list, std::string_view path_utf8) {
    const std::string target = core::normalize_ide_module_pref_key(path_utf8);
    if (target.empty()) return false;
    for (const auto& item : list) {
        if (core::normalize_ide_module_pref_key(item) == target) return true;
    }
    return false;
}

bool add_module_to_list_unique(std::vector<std::string>& list, const std::string& path_utf8) {
    const std::string target = core::normalize_ide_module_pref_key(path_utf8);
    if (target.empty()) return false;
    for (const auto& item : list) {
        if (core::normalize_ide_module_pref_key(item) == target) return false;
    }
    list.push_back(path_utf8);
    return true;
}

bool toggle_module_in_list(std::vector<std::string>& list, const std::string& path_utf8) {
    const std::string target = core::normalize_ide_module_pref_key(path_utf8);
    if (target.empty()) return false;
    for (auto it = list.begin(); it != list.end(); ++it) {
        if (core::normalize_ide_module_pref_key(*it) == target) {
            list.erase(it);
            return false; // removed
        }
    }
    list.push_back(path_utf8);
    return true; // added
}

size_t prune_missing_modules_in_settings(IdeApp& app) {
    auto prune = [](std::vector<std::string>& list) -> size_t {
        size_t removed = 0;
        std::vector<std::string> kept;
        kept.reserve(list.size());
        for (const auto& p : list) {
            std::error_code ec;
            if (!p.empty() && fs::exists(core::utf8_to_fs_path(p), ec)) {
                kept.push_back(p);
            } else {
                ++removed;
            }
        }
        if (removed > 0) list = std::move(kept);
        return removed;
    };
    const size_t removed =
        prune(app.general_settings.auto_load_modules) +
        prune(app.general_settings.favorite_modules);
    if (removed > 0) {
        app.general_settings.modules_settings_explicit = true;
        if (!app.suppress_mru_persist) (void)core::save_ide_general_settings(app.general_settings);
    }
    return removed;
}

int32_t find_referenced_module_index(const IdeApp& app, std::string_view ec_path_utf8) {
    if (!app.has_loaded_project || ec_path_utf8.empty()) return -1;
    const std::string target_key = core::normalize_ide_module_pref_key(ec_path_utf8);
    const std::string target_fname = core::normalize_ide_module_pref_key(
        core::fs_path_to_utf8(core::utf8_to_fs_path(std::string(ec_path_utf8)).filename()));
    const auto& recs = app.project_doc.raw.moduleRecords.modules;
    for (size_t i = 0; i < recs.size(); ++i) {
        const std::string rec_resolved = core::resolve_module_reference_path(
            recs[i].path, app.project_doc.path_utf8, app.general_settings.module_dirs);
        if (!rec_resolved.empty() && core::normalize_ide_module_pref_key(rec_resolved) == target_key) {
            return static_cast<int32_t>(i);
        }
        if (!recs[i].path.empty() && core::normalize_ide_module_pref_key(recs[i].path) == target_key) {
            return static_cast<int32_t>(i);
        }
        const std::string rec_fname = core::normalize_ide_module_pref_key(
            core::fs_path_to_utf8(core::utf8_to_fs_path(recs[i].path).filename()));
        if (!target_fname.empty() && !rec_fname.empty() && rec_fname == target_fname) {
            return static_cast<int32_t>(i);
        }
    }
    return -1;
}

bool copy_module_file_to_clipboard(IdeApp& app, const std::string& path_utf8) {
    if (path_utf8.empty()) return false;
    const fs::path p = core::utf8_to_fs_path(path_utf8);
    std::error_code ec;
    if (!fs::exists(p, ec)) {
        show_ide_toast(app, "模块文件不存在，无法复制。", 2);
        return false;
    }
    const std::string fname = core::fs_path_to_utf8(p.filename());
#ifdef _WIN32
    const std::wstring wpath = p.wstring();
    const size_t bytes = sizeof(DROPFILES) + (wpath.size() + 2u) * sizeof(wchar_t);
    HGLOBAL hmem = ::GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, bytes);
    if (!hmem) {
        show_ide_toast(app, "复制模块文件失败：内存不足。", 2);
        return false;
    }
    auto* df = static_cast<DROPFILES*>(::GlobalLock(hmem));
    if (!df) {
        ::GlobalFree(hmem);
        return false;
    }
    df->pFiles = sizeof(DROPFILES);
    df->fWide = TRUE;
    wchar_t* dst = reinterpret_cast<wchar_t*>(reinterpret_cast<char*>(df) + sizeof(DROPFILES));
    std::memcpy(dst, wpath.c_str(), wpath.size() * sizeof(wchar_t));
    dst[wpath.size()] = L'\0';
    dst[wpath.size() + 1u] = L'\0';
    ::GlobalUnlock(hmem);

    if (!::OpenClipboard(nullptr)) {
        ::GlobalFree(hmem);
        show_ide_toast(app, "打开系统剪贴板失败，请稍后重试。", 2);
        return false;
    }
    ::EmptyClipboard();
    if (!::SetClipboardData(CF_HDROP, hmem)) {
        ::CloseClipboard();
        ::GlobalFree(hmem);
        show_ide_toast(app, "写入系统剪贴板失败。", 2);
        return false;
    }
    ::CloseClipboard();
    show_ide_toast(app, "已复制模块文件到剪贴板: " + fname);
    return true;
#else
    if (app.window) alg_clipboard_set_text(app.window, path_utf8.c_str());
    show_ide_toast(app, "已复制模块路径: " + fname);
    return true;
#endif
}

void reveal_path_in_os_explorer(IdeApp& app, const std::string& path_utf8, bool select_file) {
    if (path_utf8.empty()) return;
    const fs::path p = core::utf8_to_fs_path(path_utf8);
#ifdef _WIN32
    if (select_file) {
        const std::wstring args = L"/select,\"" + p.wstring() + L"\"";
        ::ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
    } else {
        std::error_code ec;
        fs::create_directories(p, ec);
        ::ShellExecuteW(nullptr, L"open", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
#else
    (void)select_file;
    log_out(app, ALG_CONSOLE_INFO, "模块目录路径: " + path_utf8);
#endif
    (void)app;
}

void ModuleQuickDropdownState::scan_catalog(bool force_rescan) {
    if (!app) return;
    if (force_rescan) core::invalidate_local_ec_module_cache();
    const auto dirs = collect_ide_module_scan_dirs(*app);
    catalog = core::scan_local_ec_modules(dirs, app->general_settings.saved_module_passwords, /*index_symbols=*/true);
    catalog_by_key.clear();
    for (size_t i = 0; i < catalog.size(); ++i) {
        catalog_by_key[core::normalize_ide_module_pref_key(catalog[i].path)] = i;
    }
}

const core::ModuleCatalogEntry* ModuleQuickDropdownState::find_entry(const std::string& path_utf8) const {
    const auto it = catalog_by_key.find(core::normalize_ide_module_pref_key(path_utf8));
    if (it != catalog_by_key.end() && it->second < catalog.size()) return &catalog[it->second];
    return nullptr;
}

std::string ModuleQuickDropdownState::format_module_label(const std::string& path_utf8,
                                                          const core::ModuleCatalogEntry* entry,
                                                          const std::string& matched_sym) const {
    std::string label = entry ? entry->file_name
                              : core::fs_path_to_utf8(core::utf8_to_fs_path(path_utf8).filename());
    if (label.empty()) label = path_utf8;
    if (app && find_referenced_module_index(*app, path_utf8) >= 0) {
        label += "  [已引用]";
    }
    if (entry && entry->encrypted) {
        label += entry->unlocked ? " [密✓]" : " [密]";
    }
    if (entry && entry->is_legacy) {
        label += " [旧]";
    }
    if (!matched_sym.empty()) {
        label += "  · " + matched_sym;
    }
    return label;
}

void ModuleQuickDropdownState::rebuild_tree() {
    if (!app || !tree) return;
    const char* raw_q = search ? alg_widget_get_text(search) : "";
    const std::string query = raw_q ? std::string(core::trim_ascii_sv(raw_q)) : std::string{};
    const bool filtering = !query.empty();

    model.nodes.clear();
    model.filter = query;

    const auto hits = core::search_module_catalog(catalog, query);
    std::unordered_map<std::string, std::string> matched_sym_by_key;
    std::unordered_set<std::string> matched_keys;
    for (const auto& h : hits) {
        if (h.entry_index >= catalog.size()) continue;
        const std::string k = core::normalize_ide_module_pref_key(catalog[h.entry_index].path);
        matched_keys.insert(k);
        if (!h.matched_symbol.empty()) matched_sym_by_key[k] = h.matched_symbol;
    }

    auto path_matches_filter = [&](const std::string& p, std::string& out_sym) -> bool {
        out_sym.clear();
        if (!filtering) return true;
        const std::string k = core::normalize_ide_module_pref_key(p);
        if (matched_keys.count(k) != 0u) {
            if (const auto it = matched_sym_by_key.find(k); it != matched_sym_by_key.end()) {
                out_sym = it->second;
            }
            return true;
        }
        const std::string fn = core::fs_path_to_utf8(core::utf8_to_fs_path(p).filename());
        if (static_cast<bool>(core::match_symbol_utf8(fn, {}, query))) return true;
        std::string fn_lo = fn;
        std::string q_lo = query;
        for (char& ch : fn_lo) if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        for (char& ch : q_lo) if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        return !q_lo.empty() && fn_lo.find(q_lo) != std::string::npos;
    };

    const bool sort_by_name = app->general_settings.sort_modules_by_name;
    const bool hide_ecom = app->general_settings.hide_ecom_modules;

    // 1. 自动加载分组
    const int32_t auto_root = model.add(-1, "自动加载", CompIcon::Folder, -1, "group:autoload");
    std::vector<std::string> auto_list = app->general_settings.auto_load_modules;
    if (sort_by_name) {
        std::stable_sort(auto_list.begin(), auto_list.end(),
                         [](const std::string& a, const std::string& b) { return module_filename_less(a, b); });
    }
    int auto_shown = 0;
    for (const auto& p : auto_list) {
        std::string msym;
        if (!path_matches_filter(p, msym)) continue;
        const auto* ent = find_entry(p);
        const std::string lbl = format_module_label(p, ent, msym);
        const int32_t nid = model.add(auto_root, lbl.c_str(), CompIcon::ProgModItem, -1, "mod:autoload",
                                      -1, p.c_str(), "", TreeNodeKind::ModuleRef);
        model.nodes[static_cast<size_t>(nid)].lib_path = p;
        std::error_code ec;
        if (!fs::exists(core::utf8_to_fs_path(p), ec)) {
            model.nodes[static_cast<size_t>(nid)].label += " [缺失]";
            model.nodes[static_cast<size_t>(nid)].dim = true;
        }
        ++auto_shown;
    }
    if (auto_shown == 0 && !filtering) {
        const int32_t ph = model.add(auto_root, "双击添加自动加载模块（或右键下方模块）", CompIcon::ProgModItem, -1, "placeholder:autoload");
        model.nodes[static_cast<size_t>(ph)].dim = true;
    } else if (auto_shown > 0) {
        model.nodes[static_cast<size_t>(auto_root)].label = "自动加载 (" + std::to_string(auto_shown) + ")";
    }

    // 2. 常用模块分组
    const int32_t fav_root = model.add(-1, "常用模块", CompIcon::Folder, -1, "group:favorites");
    std::vector<std::string> fav_list = app->general_settings.favorite_modules;
    if (sort_by_name) {
        std::stable_sort(fav_list.begin(), fav_list.end(),
                         [](const std::string& a, const std::string& b) { return module_filename_less(a, b); });
    }
    int fav_shown = 0;
    for (const auto& p : fav_list) {
        std::string msym;
        if (!path_matches_filter(p, msym)) continue;
        const auto* ent = find_entry(p);
        const std::string lbl = format_module_label(p, ent, msym);
        const int32_t nid = model.add(fav_root, lbl.c_str(), CompIcon::ProgModItem, -1, "mod:fav",
                                      -1, p.c_str(), "", TreeNodeKind::ModuleRef);
        model.nodes[static_cast<size_t>(nid)].lib_path = p;
        std::error_code ec;
        if (!fs::exists(core::utf8_to_fs_path(p), ec)) {
            model.nodes[static_cast<size_t>(nid)].label += " [缺失]";
            model.nodes[static_cast<size_t>(nid)].dim = true;
        }
        ++fav_shown;
    }
    if (fav_shown == 0 && !filtering) {
        const int32_t ph = model.add(fav_root, "在此添加你的常用模块", CompIcon::ProgModItem, -1, "placeholder:fav");
        model.nodes[static_cast<size_t>(ph)].dim = true;
    } else if (fav_shown > 0) {
        model.nodes[static_cast<size_t>(fav_root)].label = "常用模块 (" + std::to_string(fav_shown) + ")";
    }

    // 3. ecom 目录分组（含 paths.moduleDirs；当用户选择“隐藏 ecom 分类”且非搜索状态时折叠隐藏）
    int ecom_shown = 0;
    if (!hide_ecom || filtering) {
        const int32_t ecom_root = model.add(-1, "ecom", CompIcon::Folder, -1, "group:ecom");
        auto ordered_hits = hits;
        if (sort_by_name) {
            std::stable_sort(ordered_hits.begin(), ordered_hits.end(),
                             [&](const auto& a, const auto& b) {
                                 if (a.entry_index >= catalog.size() || b.entry_index >= catalog.size()) {
                                     return a.entry_index < b.entry_index;
                                 }
                                 return module_filename_less(catalog[a.entry_index].path, catalog[b.entry_index].path);
                             });
        }
        for (const auto& h : ordered_hits) {
            if (h.entry_index >= catalog.size()) continue;
            const auto& ent = catalog[h.entry_index];
            const std::string lbl = format_module_label(ent.path, &ent, h.matched_symbol);
            const int32_t nid = model.add(ecom_root, lbl.c_str(), CompIcon::ProgModItem, -1, "mod:ecom",
                                          -1, ent.path.c_str(), "", TreeNodeKind::ModuleRef);
            model.nodes[static_cast<size_t>(nid)].lib_path = ent.path;
            ++ecom_shown;
        }
        if (ecom_shown == 0) {
            const char* empty_msg = filtering ? "未找到匹配的模块或公开命令" : "ecom 目录暂无 .ec 模块";
            const int32_t ph = model.add(ecom_root, empty_msg, CompIcon::ProgModItem, -1, "placeholder:ecom");
            model.nodes[static_cast<size_t>(ph)].dim = true;
        } else {
            model.nodes[static_cast<size_t>(ecom_root)].label = "ecom (" + std::to_string(ecom_shown) + ")";
        }
    }

    bind_tree_model(tree, model, *app, /*expand_all=*/true);
    if (count_lbl) {
        std::string s;
        if (filtering) {
            s = "匹配 " + std::to_string(ecom_shown + fav_shown + auto_shown) + " 项";
        } else if (hide_ecom) {
            s = "ecom 已隐藏 · 右键恢复";
        } else {
            s = "共 " + std::to_string(catalog.size()) + " 个本地模块";
        }
        alg_widget_set_text(count_lbl, s.c_str());
    }
}

} // namespace easycore_ide::module_quick_bar_detail
