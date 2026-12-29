#include "ide_app.hpp"
#include "dialogs_assets.h"
#include "dialogs_debug.h"
#include "dialogs_ide.h"
#include "ide_core/ide_module_catalog.hpp"
#include "ide_core/ide_pinyin.hpp"
#include "ide_core/ide_settings.hpp"
#include "ide_core/ide_text_utils.hpp"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#endif

namespace easycore_ide {

namespace fs = std::filesystem;

namespace {

std::string resolve_default_ecom_dir_utf8() {
    const std::string exe_dir = ec::platform::executable_dir();
    if (exe_dir.empty()) return {};
    return core::fs_path_to_utf8((core::utf8_to_fs_path(exe_dir) / "ecom").lexically_normal());
}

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

bool module_filename_less(std::string_view a_path, std::string_view b_path) {
    const std::string na = core::normalize_ide_module_pref_key(
        core::fs_path_to_utf8(core::utf8_to_fs_path(std::string(a_path)).filename()));
    const std::string nb = core::normalize_ide_module_pref_key(
        core::fs_path_to_utf8(core::utf8_to_fs_path(std::string(b_path)).filename()));
    if (na != nb) return na < nb;
    return core::normalize_ide_module_pref_key(a_path) < core::normalize_ide_module_pref_key(b_path);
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

void prompt_add_module_to_group(IdeApp& app, bool to_autoload, bool reopen_dropdown) {
    close_module_quick_dropdown(app);
    const char* title = to_autoload ? "选择新建自动加载模块" : "选择常用模块";
    const std::string init_dir = resolve_default_ecom_dir_utf8();
    open_ide_file_dialog(
        app, ALGUI_FILE_DLG_OPEN, title, "易语言模块 (*.ec)|*.ec|所有文件 (*.*)|*.*",
        [&app, to_autoload, reopen_dropdown](const std::string& chosen) {
            if (chosen.empty()) return;
            auto& target_list = to_autoload
                ? app.general_settings.auto_load_modules
                : app.general_settings.favorite_modules;
            const std::string fname = core::fs_path_to_utf8(core::utf8_to_fs_path(chosen).filename());
            const bool added = add_module_to_list_unique(target_list, chosen);
            if (added) {
                app.general_settings.modules_settings_explicit = true;
                if (!app.suppress_mru_persist) (void)core::save_ide_general_settings(app.general_settings);
                core::invalidate_local_ec_module_cache();
                show_ide_toast(app, std::string(to_autoload ? "已添加到自动加载: " : "已添加到常用模块: ") + fname);
            } else {
                show_ide_toast(app, std::string(to_autoload ? "该模块已在自动加载列表中: " : "该模块已在常用模块中: ") + fname);
            }
            if (reopen_dropdown && !module_quick_dropdown_is_open(app)) {
                toggle_module_quick_dropdown(app);
            }
        },
        true, app.window, {}, nullptr, init_dir.empty() ? nullptr : init_dir.c_str());
}

void prompt_add_module_search_dir(IdeApp& app, bool reopen_dropdown) {
    close_module_quick_dropdown(app);
    const std::string init_dir = resolve_default_ecom_dir_utf8();
    open_ide_file_dialog(
        app, ALGUI_FILE_DLG_FOLDER, "添加模块搜索目录", nullptr,
        [&app, reopen_dropdown](const std::string& chosen_dir) {
            if (chosen_dir.empty()) return;
            const std::string norm = core::fs_path_to_utf8(core::utf8_to_fs_path(chosen_dir).lexically_normal());
            const bool added = add_module_to_list_unique(app.general_settings.module_dirs, norm);
            if (added) {
                app.general_settings.module_dirs_explicit = true;
                if (!app.suppress_mru_persist) (void)core::save_ide_general_settings(app.general_settings);
                core::invalidate_local_ec_module_cache();
                show_ide_toast(app, "已添加模块目录: " + norm);
            } else {
                show_ide_toast(app, "该目录已在模块搜索目录列表中。");
            }
            if (reopen_dropdown && !module_quick_dropdown_is_open(app)) {
                toggle_module_quick_dropdown(app);
            }
        },
        true, app.window, {}, nullptr, init_dir.empty() ? nullptr : init_dir.c_str());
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

void style_flat_popup_button(alg_widget btn, bool light, bool align_left, bool accent = false) {
    if (!btn) return;
    alg_widget_set_focusable(btn, 0);
    alg_widget_set_font_size(btn, 12.0f);
    const alg_color fg = accent
        ? (light ? alg_color{86, 73, 176, 255} : alg_color{158, 146, 245, 255})
        : (light ? alg_color{30, 30, 36, 255} : alg_color{228, 228, 230, 255});
    const alg_color hover_bg = light ? alg_color{230, 230, 238, 255} : alg_color{54, 54, 59, 255};
    const alg_color press_bg = light ? alg_color{216, 216, 228, 255} : alg_color{66, 66, 74, 255};
    alg_widget_set_style_color_all(btn, ALG_STYLE_BACKGROUND, {0, 0, 0, 0});
    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, hover_bg, ALG_STATE_HOVER);
    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, press_bg, ALG_STATE_PRESSED);
    alg_widget_set_style_color_all(btn, ALG_STYLE_BORDER_COLOR, {0, 0, 0, 0});
    alg_widget_set_style_color_all(btn, ALG_STYLE_TEXT_COLOR, fg);
    alg_widget_set_style_number(btn, ALG_STYLE_BORDER_WIDTH, 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    if (align_left) {
        alg_widget_set_text_align(btn, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
        alg_widget_set_style_number(btn, ALG_STYLE_PADDING_X, 10.0f, ALG_STYLE_ANY_STATE);
    }
}

struct ModuleQuickDropdownState {
    IdeApp*                              app = nullptr;
    alg_widget                           popup = 0;
    alg_widget                           ctx_popup = 0;
    alg_widget                           search = 0;
    alg_widget                           tree = 0;
    alg_widget                           count_lbl = 0;
    TreeModelData                        model;
    std::vector<core::ModuleCatalogEntry> catalog;
    std::unordered_map<std::string, size_t> catalog_by_key;
    std::vector<std::function<void()>>   ctx_callbacks;
    struct CtxBtnSlot {
        std::weak_ptr<ModuleQuickDropdownState> state;
        size_t                                  index = 0;
    };
    std::vector<std::unique_ptr<CtxBtnSlot>> ctx_slots;

    void scan_catalog(bool force_rescan = false) {
        if (!app) return;
        if (force_rescan) core::invalidate_local_ec_module_cache();
        const auto dirs = collect_ide_module_scan_dirs(*app);
        catalog = core::scan_local_ec_modules(dirs, app->general_settings.saved_module_passwords, /*index_symbols=*/true);
        catalog_by_key.clear();
        for (size_t i = 0; i < catalog.size(); ++i) {
            catalog_by_key[core::normalize_ide_module_pref_key(catalog[i].path)] = i;
        }
    }

    const core::ModuleCatalogEntry* find_entry(const std::string& path_utf8) const {
        const auto it = catalog_by_key.find(core::normalize_ide_module_pref_key(path_utf8));
        if (it != catalog_by_key.end() && it->second < catalog.size()) return &catalog[it->second];
        return nullptr;
    }

    std::string format_module_label(const std::string& path_utf8,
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

    void rebuild_tree() {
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
};

void show_module_quick_context_menu(const std::shared_ptr<ModuleQuickDropdownState>& st,
                                    int32_t node_id,
                                    float wx, float wy) {
    if (!st || !st->app || !st->popup) return;
    IdeApp& app = *st->app;
    if (st->ctx_popup) {
        algui_popup_close(st->ctx_popup);
        st->ctx_popup = 0;
    }

    const bool has_node = (node_id >= 0 && static_cast<size_t>(node_id) < st->model.nodes.size());
    if (has_node && st->tree) {
        algui_tree_set_selected(st->tree, node_id);
    }
    const bool is_mod = has_node &&
        st->model.nodes[static_cast<size_t>(node_id)].node_kind == TreeNodeKind::ModuleRef &&
        !st->model.nodes[static_cast<size_t>(node_id)].lib_path.empty();
    const std::string ec_path = is_mod ? st->model.nodes[static_cast<size_t>(node_id)].lib_path : std::string{};
    const std::string doc_key = has_node ? st->model.nodes[static_cast<size_t>(node_id)].doc_key : std::string{};

    struct MenuItemDef {
        std::string           text;
        bool                  is_sep = false;
        bool                  muted = false;
        std::function<void()> action;
    };
    std::vector<MenuItemDef> items;

    auto close_ctx_only = [st]() {
        if (st && st->ctx_popup) {
            algui_popup_close(st->ctx_popup);
            st->ctx_popup = 0;
        }
    };

    if (is_mod) {
        const int32_t ref_idx = find_referenced_module_index(app, ec_path);
        const bool is_ref = (ref_idx >= 0);
        const bool is_auto = list_contains_module_path(app.general_settings.auto_load_modules, ec_path);
        const bool is_fav = list_contains_module_path(app.general_settings.favorite_modules, ec_path);
        const bool has_saved_pw = !core::lookup_saved_module_password(
            app.general_settings.saved_module_passwords, ec_path).empty();

        items.push_back({"查看模块信息(E)...", false, false, [st, ec_path]() {
            if (!st || !st->app) return;
            IdeApp& a = *st->app;
            close_module_quick_dropdown(a);
            core::EcModuleSummary sum;
            std::string err;
            const std::string pw = lookup_ide_module_password(a, ec_path);
            (void)core::inspect_ec_module_file(ec_path, pw, sum, err);
            open_module_tree_info_dialog(a, true, nullptr, a.window, &sum);
        }});
        if (!is_ref) {
            items.push_back({
                app.has_loaded_project ? "引用到当前工程(T)" : "引用到当前工程 (需先打开工程)",
                false, !app.has_loaded_project,
                [st, ec_path, close_ctx_only]() {
                    if (!st || !st->app) return;
                    IdeApp& a = *st->app;
                    close_ctx_only();
                    reference_ec_module_interactive(a, ec_path, a.window, [st](bool ok) {
                        if (ok && st && st->app && st->popup && algui_popup_is_open(st->app->module_quick_btn)) {
                            st->rebuild_tree();
                        }
                    });
                }
            });
        } else {
            items.push_back({"从当前工程移除引用(T)", false, false, [st, ec_path, close_ctx_only]() {
                if (!st || !st->app) return;
                IdeApp& a = *st->app;
                close_ctx_only();
                const int32_t idx = find_referenced_module_index(a, ec_path);
                if (idx >= 0) {
                    std::string err;
                    if (core::remove_module_reference(a.project_doc.raw, static_cast<size_t>(idx), err)) {
                        a.project_doc.dirty = true;
                        populate_program_tree(a);
                        refresh_all_code_editor_syntax_words(a);
                        show_ide_toast(a, "已移除易模块引用");
                        if (st->popup && algui_popup_is_open(a.module_quick_btn)) st->rebuild_tree();
                    } else {
                        show_ide_toast(a, "移除模块失败: " + err, 2);
                    }
                }
            }});
        }
        items.push_back({"复制模块文件(C)", false, false, [st, ec_path, close_ctx_only]() {
            if (!st || !st->app) return;
            IdeApp& a = *st->app;
            close_ctx_only();
            (void)copy_module_file_to_clipboard(a, ec_path);
        }});
        items.push_back({"打开模块目录(D)", false, false, [st, ec_path]() {
            if (!st || !st->app) return;
            IdeApp& a = *st->app;
            close_module_quick_dropdown(a);
            reveal_path_in_os_explorer(a, ec_path, true);
        }});
        items.push_back({"在 EasyLibView 中打开...", false, false, [st, ec_path]() {
            if (!st || !st->app) return;
            IdeApp& a = *st->app;
            close_module_quick_dropdown(a);
            const std::string fname = core::fs_path_to_utf8(core::utf8_to_fs_path(ec_path).filename());
            (void)open_in_easy_lib_view(a, ec_path, fname);
        }});
        items.push_back({"", true, false, {}});
        items.push_back({is_auto ? "✓ 取消新建自动加载" : "设为新建自动加载", false, false, [st, ec_path, close_ctx_only]() {
            if (!st || !st->app) return;
            IdeApp& a = *st->app;
            close_ctx_only();
            const bool added = toggle_module_in_list(a.general_settings.auto_load_modules, ec_path);
            a.general_settings.modules_settings_explicit = true;
            if (!a.suppress_mru_persist) (void)core::save_ide_general_settings(a.general_settings);
            show_ide_toast(a, added ? "已设为新建工程自动加载" : "已取消新建自动加载");
            if (st->popup && algui_popup_is_open(a.module_quick_btn)) st->rebuild_tree();
        }});
        items.push_back({is_fav ? "★ 从常用模块移除" : "添加到常用模块", false, false, [st, ec_path, close_ctx_only]() {
            if (!st || !st->app) return;
            IdeApp& a = *st->app;
            close_ctx_only();
            const bool added = toggle_module_in_list(a.general_settings.favorite_modules, ec_path);
            a.general_settings.modules_settings_explicit = true;
            if (!a.suppress_mru_persist) (void)core::save_ide_general_settings(a.general_settings);
            show_ide_toast(a, added ? "已添加到常用模块" : "已从常用模块移除");
            if (st->popup && algui_popup_is_open(a.module_quick_btn)) st->rebuild_tree();
        }});
        items.push_back({"设置模块加密密码...", false, false, [st, ec_path]() {
            if (!st || !st->app) return;
            IdeApp& a = *st->app;
            close_module_quick_dropdown(a);
            const std::string fname = core::fs_path_to_utf8(core::utf8_to_fs_path(ec_path).filename());
            open_password_input_dialog(
                a, true, nullptr,
                "为加密模块「" + fname + "」设置访问密码（保存后下次引用与搜索公开命令时自动解锁）：",
                [&a, ec_path, fname](const std::string& pw, bool ok) {
                    if (!ok || pw.empty()) return;
                    save_ide_module_password(a, ec_path, pw);
                    show_ide_toast(a, "已保存模块密码: " + fname);
                },
                a.window);
        }});
        if (has_saved_pw) {
            items.push_back({"清除已保存密码", false, false, [st, ec_path, close_ctx_only]() {
                if (!st || !st->app) return;
                IdeApp& a = *st->app;
                close_ctx_only();
                clear_ide_module_password(a, ec_path);
                show_ide_toast(a, "已清除保存的模块密码");
                st->scan_catalog(true);
                if (st->popup && algui_popup_is_open(a.module_quick_btn)) st->rebuild_tree();
            }});
        }
        items.push_back({"", true, false, {}});
    } else {
        const bool is_auto_area = (doc_key == "group:autoload" || doc_key == "placeholder:autoload");
        if (is_auto_area) {
            items.push_back({"添加自动加载模块(A)...", false, false, [st]() {
                if (!st || !st->app) return;
                prompt_add_module_to_group(*st->app, /*to_autoload=*/true, /*reopen_dropdown=*/true);
            }});
        }
        items.push_back({"添加常用模块(A)...", false, false, [st]() {
            if (!st || !st->app) return;
            prompt_add_module_to_group(*st->app, /*to_autoload=*/false, /*reopen_dropdown=*/true);
        }});
        if (!is_auto_area) {
            items.push_back({"添加自动加载模块...", false, false, [st]() {
                if (!st || !st->app) return;
                prompt_add_module_to_group(*st->app, /*to_autoload=*/true, /*reopen_dropdown=*/true);
            }});
        }
        items.push_back({"添加模块目录(F)...", false, false, [st]() {
            if (!st || !st->app) return;
            prompt_add_module_search_dir(*st->app, /*reopen_dropdown=*/true);
        }});
        items.push_back({"打开 ecom 模块目录(D)", false, false, [st]() {
            if (!st || !st->app) return;
            IdeApp& a = *st->app;
            close_module_quick_dropdown(a);
            reveal_path_in_os_explorer(a, resolve_default_ecom_dir_utf8(), false);
        }});
        items.push_back({"", true, false, {}});
    }

    if (is_mod) {
        items.push_back({"添加常用模块(A)...", false, false, [st]() {
            if (!st || !st->app) return;
            prompt_add_module_to_group(*st->app, /*to_autoload=*/false, /*reopen_dropdown=*/true);
        }});
        items.push_back({"添加模块目录(F)...", false, false, [st]() {
            if (!st || !st->app) return;
            prompt_add_module_search_dir(*st->app, /*reopen_dropdown=*/true);
        }});
    }
    const bool hide_ecom = app.general_settings.hide_ecom_modules;
    const bool sort_by_name = app.general_settings.sort_modules_by_name;
    items.push_back({hide_ecom ? "✓ 隐藏 ecom 分类" : "隐藏 ecom 分类", false, false, [st, close_ctx_only]() {
        if (!st || !st->app) return;
        IdeApp& a = *st->app;
        close_ctx_only();
        a.general_settings.hide_ecom_modules = !a.general_settings.hide_ecom_modules;
        a.general_settings.modules_settings_explicit = true;
        if (!a.suppress_mru_persist) (void)core::save_ide_general_settings(a.general_settings);
        if (st->popup && algui_popup_is_open(a.module_quick_btn)) st->rebuild_tree();
    }});
    items.push_back({sort_by_name ? "✓ 按文件名排序" : "按文件名排序", false, false, [st, close_ctx_only]() {
        if (!st || !st->app) return;
        IdeApp& a = *st->app;
        close_ctx_only();
        a.general_settings.sort_modules_by_name = !a.general_settings.sort_modules_by_name;
        a.general_settings.modules_settings_explicit = true;
        if (!a.suppress_mru_persist) (void)core::save_ide_general_settings(a.general_settings);
        if (st->popup && algui_popup_is_open(a.module_quick_btn)) st->rebuild_tree();
    }});
    items.push_back({"刷新 - 清理不存在的模块", false, false, [st, close_ctx_only]() {
        if (!st || !st->app) return;
        IdeApp& a = *st->app;
        close_ctx_only();
        const size_t pruned = prune_missing_modules_in_settings(a);
        st->scan_catalog(/*force_rescan=*/true);
        if (st->popup && algui_popup_is_open(a.module_quick_btn)) st->rebuild_tree();
        if (pruned > 0) {
            show_ide_toast(a, "已刷新模块列表，并清理 " + std::to_string(pruned) + " 条不存在的记录");
        } else {
            show_ide_toast(a, "已刷新本地模块列表");
        }
    }});

    constexpr float kMenuW = 216.0f;
    constexpr float kItemH = 25.0f;
    constexpr float kSepH = 7.0f;
    constexpr float kPad = 4.0f;
    float total_h = kPad * 2.0f;
    for (const auto& it : items) total_h += it.is_sep ? kSepH : kItemH;

    const alg_rect wb = app.window ? alg_widget_get_bounds(alg_window_root(app.window)) : alg_rect{0, 0, 1280, 760};
    float mx = wx;
    float my = wy;
    const float max_x = wb.x + wb.w - kMenuW - 8.0f;
    const float max_y = wb.y + wb.h - total_h - 8.0f;
    if (mx > max_x) mx = std::max(wb.x + 8.0f, max_x);
    if (my > max_y) my = std::max(wb.y + 8.0f, max_y);
    if (mx < wb.x + 8.0f) mx = wb.x + 8.0f;
    if (my < wb.y + 8.0f) my = wb.y + 8.0f;

    alg_popup_desc pd{};
    pd.struct_size = sizeof(pd);
    pd.owner = st->tree;
    pd.x = mx;
    pd.y = my;
    pd.w = kMenuW;
    pd.h = total_h;
    pd.close_on_outside = 1;
    pd.parent_popup = st->popup;
    pd.flags = ALGUI_POPUP_IN_WINDOW;

    alg_widget menu_panel = algui_popup_open(&pd);
    if (!menu_panel) return;
    st->ctx_popup = menu_panel;

    const bool lt = app.light_theme;
    alg_widget_set_style_color_all(menu_panel, ALGUI_STYLE_POPUP_BG,
        lt ? alg_color{250, 250, 253, 255} : alg_color{38, 38, 42, 255});
    alg_widget_set_style_color_all(menu_panel, ALGUI_STYLE_POPUP_BORDER,
        lt ? alg_color{192, 194, 208, 255} : alg_color{74, 74, 84, 255});
    alg_widget_set_style_number(menu_panel, ALGUI_STYLE_POPUP_RADIUS, 6.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(menu_panel, ALGUI_STYLE_POPUP_PAD, 0.0f, ALG_STYLE_ANY_STATE);

    const alg_rect mr = alg_widget_get_bounds(menu_panel);
    st->ctx_callbacks.clear();
    st->ctx_slots.clear();
    st->ctx_callbacks.reserve(items.size());
    st->ctx_slots.reserve(items.size());
    float y = kPad;
    for (auto& it : items) {
        if (it.is_sep) {
            const alg_rect sr{mr.x + 8.0f, mr.y + y + 3.0f, kMenuW - 16.0f, 1.0f};
            alg_widget sep = alg_container_create(menu_panel, &sr);
            if (sep) {
                alg_widget_set_style_color_all(sep, ALG_STYLE_BACKGROUND,
                    lt ? alg_color{220, 222, 232, 255} : alg_color{62, 62, 70, 255});
            }
            y += kSepH;
            continue;
        }
        const size_t cb_idx = st->ctx_callbacks.size();
        st->ctx_callbacks.push_back(std::move(it.action));
        const alg_rect br{mr.x + kPad, mr.y + y, kMenuW - kPad * 2.0f, kItemH};
        alg_widget btn = alg_button_create(menu_panel, &br, it.text.c_str());
        if (btn) {
            style_flat_popup_button(btn, lt, /*align_left=*/true);
            if (it.muted) {
                alg_widget_set_style_color_all(btn, ALG_STYLE_TEXT_COLOR,
                    lt ? alg_color{136, 138, 152, 255} : alg_color{136, 138, 148, 255});
            }
            auto slot = std::make_unique<ModuleQuickDropdownState::CtxBtnSlot>();
            slot->state = st;
            slot->index = cb_idx;
            auto* raw_slot = slot.get();
            st->ctx_slots.push_back(std::move(slot));
            alg_widget_on_click(btn, [](alg_widget, void* u) {
                auto* c = static_cast<ModuleQuickDropdownState::CtxBtnSlot*>(u);
                if (!c) return;
                if (auto s = c->state.lock()) {
                    if (c->index < s->ctx_callbacks.size() && s->ctx_callbacks[c->index]) {
                        auto fn = s->ctx_callbacks[c->index];
                        fn();
                    }
                }
            }, raw_slot);
        }
        y += kItemH;
    }
}

int32_t activate_module_quick_node(const std::shared_ptr<ModuleQuickDropdownState>& st,
                                   int32_t id,
                                   bool from_double_click) {
    if (!st || !st->app || id < 0 || static_cast<size_t>(id) >= st->model.nodes.size()) return 0;
    if (st->ctx_popup) {
        algui_popup_close(st->ctx_popup);
        st->ctx_popup = 0;
    }
    IdeApp& app = *st->app;
    const auto nd = st->model.nodes[static_cast<size_t>(id)];
    if (nd.doc_key == "placeholder:fav") {
        prompt_add_module_to_group(app, /*to_autoload=*/false, /*reopen_dropdown=*/true);
        return 1;
    }
    if (nd.doc_key == "placeholder:autoload") {
        prompt_add_module_to_group(app, /*to_autoload=*/true, /*reopen_dropdown=*/true);
        return 1;
    }
    if (nd.doc_key == "placeholder:ecom") {
        if (st->model.filter.empty()) {
            close_module_quick_dropdown(app);
            reveal_path_in_os_explorer(app, resolve_default_ecom_dir_utf8(), false);
            return 1;
        }
        return 0;
    }
    if (!nd.kids.empty() && st->tree) {
        if (from_double_click) return 0; // 交给 algui_tree 默认双击展开/收起
        const int32_t cur = algui_tree_is_expanded(st->tree, id);
        algui_tree_expand(st->tree, id, cur ? 0 : 1);
        return 1;
    }
    if (nd.node_kind != TreeNodeKind::ModuleRef || nd.lib_path.empty()) return 0;

    std::error_code ec;
    if (!fs::exists(core::utf8_to_fs_path(nd.lib_path), ec)) {
        show_ide_toast(app, "模块文件不存在，可右键执行“刷新 - 清理不存在的模块”。", 2);
        return 1;
    }

    if (!app.has_loaded_project) {
        close_module_quick_dropdown(app);
        core::EcModuleSummary sum;
        std::string err;
        const std::string pw = lookup_ide_module_password(app, nd.lib_path);
        (void)core::inspect_ec_module_file(nd.lib_path, pw, sum, err);
        open_module_tree_info_dialog(app, true, nullptr, app.window, &sum);
        show_ide_toast(app, "当前未打开工程，已查看模块信息（打开工程后双击可快速引用）");
        return 1;
    }

    reference_ec_module_interactive(app, nd.lib_path, app.window, [st](bool ok) {
        if (ok && st && st->app && st->popup && algui_popup_is_open(st->app->module_quick_btn)) {
            st->rebuild_tree();
        }
    });
    return 1;
}

} // namespace

std::string lookup_ide_module_password(const IdeApp& app,
                                       std::string_view ec_path_utf8,
                                       std::string_view mod_name_utf8) {
    if (app.has_loaded_project) {
        if (std::string pw = core::lookup_module_password(app.project_doc, ec_path_utf8, mod_name_utf8); !pw.empty()) {
            return pw;
        }
    }
    return core::lookup_saved_module_password(app.general_settings.saved_module_passwords, ec_path_utf8, mod_name_utf8);
}

void save_ide_module_password(IdeApp& app,
                              std::string_view ec_path_utf8,
                              std::string_view password_utf8) {
    if (ec_path_utf8.empty() || password_utf8.empty()) return;
    if (app.has_loaded_project) {
        core::remember_module_password(app.project_doc, ec_path_utf8, password_utf8);
    }
    const std::string full_key = core::normalize_ide_module_pref_key(ec_path_utf8);
    const std::string fname_key = core::normalize_ide_module_pref_key(
        core::fs_path_to_utf8(core::utf8_to_fs_path(std::string(ec_path_utf8)).filename()));
    if (!full_key.empty()) app.general_settings.saved_module_passwords[full_key] = std::string(password_utf8);
    if (!fname_key.empty()) app.general_settings.saved_module_passwords[fname_key] = std::string(password_utf8);
    app.general_settings.modules_settings_explicit = true;
    core::invalidate_local_ec_module_cache();
    if (!app.suppress_mru_persist) {
        (void)core::save_ide_general_settings(app.general_settings);
    }
}

void clear_ide_module_password(IdeApp& app, std::string_view ec_path_utf8) {
    const std::string full_key = core::normalize_ide_module_pref_key(ec_path_utf8);
    const std::string fname_key = core::normalize_ide_module_pref_key(
        core::fs_path_to_utf8(core::utf8_to_fs_path(std::string(ec_path_utf8)).filename()));
    if (!full_key.empty()) app.general_settings.saved_module_passwords.erase(full_key);
    if (!fname_key.empty()) app.general_settings.saved_module_passwords.erase(fname_key);
    app.general_settings.modules_settings_explicit = true;
    core::invalidate_local_ec_module_cache();
    if (!app.suppress_mru_persist) {
        (void)core::save_ide_general_settings(app.general_settings);
    }
}

void reference_ec_module_interactive(IdeApp& app,
                                     const std::string& ec_path,
                                     alg_window owner,
                                     std::function<void(bool)> on_done,
                                     const std::string& explicit_password,
                                     int attempt,
                                     bool defer_legacy_migration) {
    if (app.debug_readonly) {
        show_ide_toast(app, "调试只读状态下不能修改模块引用。", 1);
        if (on_done) on_done(false);
        return;
    }
    if (!app.has_loaded_project) {
        show_ide_toast(app, "请先打开或新建一个工程，再引用易模块。", 1);
        if (on_done) on_done(false);
        return;
    }
    if (find_referenced_module_index(app, ec_path) >= 0) {
        show_ide_toast(app, "该易模块已在当前工程中引用。");
        if (on_done) on_done(true);
        return;
    }

    const std::string pw = !explicit_password.empty()
        ? explicit_password
        : lookup_ide_module_password(app, ec_path);

    core::EcModuleSummary sum;
    std::string inspect_err;
    const bool inspect_ok = core::inspect_ec_module_file(ec_path, pw, sum, inspect_err);
    const std::string disp = !sum.name.empty()
        ? sum.name
        : core::fs_path_to_utf8(core::utf8_to_fs_path(ec_path).filename());

    if (!inspect_ok && (sum.needs_password || sum.wrong_password)) {
        if (attempt >= 3) {
            show_ide_toast(app, "模块密码错误次数过多，已取消引用。", 2);
            if (on_done) on_done(false);
            return;
        }
        std::string prompt = sum.wrong_password
            ? "密码不正确，请重新输入易模块访问密码："
            : "该易模块受 WTLE 密码保护，请输入访问密码（解锁后自动保存）：";
        if (!sum.password_hint.empty()) prompt += "\n提示：" + sum.password_hint;
        open_password_input_dialog(
            app, true, nullptr, "【" + disp + "】" + prompt,
            [&app, ec_path, owner, on_done, attempt, defer_legacy_migration](const std::string& input_pw, bool ok) {
                if (!ok || input_pw.empty()) {
                    if (on_done) on_done(false);
                    return;
                }
                reference_ec_module_interactive(app, ec_path, owner, on_done, input_pw, attempt + 1, defer_legacy_migration);
            },
            owner ? owner : app.window);
        return;
    }

    auto commit_add = [&app, ec_path, pw, disp, on_done, is_legacy = sum.is_legacy_unencrypted(), owner, defer_legacy_migration]() {
        std::string add_err;
        if (!core::add_module_reference(app.project_doc.raw, ec_path, pw, add_err)) {
            const std::string msg = "引用易模块失败: " + add_err;
            log_out(app, ALG_CONSOLE_ERROR, msg);
            show_ide_toast(app, msg, 2);
            if (on_done) on_done(false);
            return;
        }
        if (!pw.empty()) save_ide_module_password(app, ec_path, pw);
        app.project_doc.dirty = true;
        populate_program_tree(app);
        refresh_all_code_editor_syntax_words(app);
        const std::string ok_msg = "已引用易模块: " + disp;
        log_out(app, ALG_CONSOLE_INFO, ok_msg + " (" + ec_path + ")");
        sync_status_and_title(app, ok_msg.c_str());
        show_ide_toast(app, ok_msg);
        if (!defer_legacy_migration && is_legacy && !app.project_doc.raw.moduleRecords.modules.empty()) {
            const size_t new_idx = app.project_doc.raw.moduleRecords.modules.size() - 1u;
            offer_legacy_ec_migration(app, {new_idx}, owner ? owner : app.window, [on_done]() {
                if (on_done) on_done(true);
            });
            return;
        }
        if (on_done) on_done(true);
    };

    if (inspect_ok && sum.suspected_decompiled_recompiled) {
        std::string body = "模块：" + disp + "\n路径：" + ec_path + "\n";
        if (!sum.archive_warnings.empty()) {
            body += "\n检测到以下特征：\n";
            for (const auto& w : sum.archive_warnings) body += "  • " + w + "\n";
        }
        body += "\n该模块疑似由反编译还原后重新编译或经第三方工具重打包，可能存在结构异常或未知风险。\n"
                "点击“是”表示信任该模块并继续引入；点击“否”取消。";
        open_ide_message_dialog(
            app, "安全提示",
            "该模块疑似反编译后重编译模块，是否信任并继续引入？",
            body.c_str(),
            "请仅在确认模块来源可靠时选择“是”。",
            ALG_MDLG_BUTTON_YES | ALG_MDLG_BUTTON_NO,
            nullptr,
            [&app, disp, commit_add, on_done](int32_t btn, bool) {
                if (btn != ALG_MDLG_BUTTON_YES) {
                    show_ide_toast(app, "已取消引用模块: " + disp, 1);
                    if (on_done) on_done(false);
                    return;
                }
                commit_add();
            },
            true, ALG_MDLG_BUTTON_NO, owner ? owner : app.window);
        return;
    }

    commit_add();
}

void reference_ec_modules_interactive(IdeApp& app,
                                      const std::vector<std::string>& ec_paths,
                                      alg_window owner,
                                      std::function<void(bool)> on_done) {
    if (ec_paths.empty()) {
        if (on_done) on_done(false);
        return;
    }
    if (app.debug_readonly) {
        show_ide_toast(app, "调试只读状态下不能修改模块引用。", 1);
        if (on_done) on_done(false);
        return;
    }
    if (!app.has_loaded_project) {
        show_ide_toast(app, "请先打开或新建一个工程，再引用易模块。", 1);
        if (on_done) on_done(false);
        return;
    }

    struct BatchState {
        IdeApp* app = nullptr;
        std::vector<std::string> paths;
        alg_window owner = 0;
        std::function<void(bool)> on_done;
        std::function<void()> next;
        size_t index = 0;
        bool any_ok = false;
        std::vector<size_t> added_indices;
    };
    auto st = std::make_shared<BatchState>();
    st->app = &app;
    st->paths = ec_paths;
    st->owner = owner;
    st->on_done = std::move(on_done);
    st->next = [st]() {
        if (st->index >= st->paths.size()) {
            if (!st->added_indices.empty()) {
                offer_legacy_ec_migration(*st->app, st->added_indices, st->owner, {});
            }
            auto done = std::move(st->on_done);
            const bool any_ok = st->any_ok;
            st->next = nullptr;
            if (done) done(any_ok);
            return;
        }
        const std::string path = st->paths[st->index++];
        const size_t before = st->app->project_doc.raw.moduleRecords.modules.size();
        reference_ec_module_interactive(
            *st->app, path, st->owner,
            [st, before](bool ok) {
                if (ok) st->any_ok = true;
                const size_t after = st->app->project_doc.raw.moduleRecords.modules.size();
                for (size_t i = before; i < after; ++i) st->added_indices.push_back(i);
                st->next();
            },
            {}, 0, /*defer_legacy_migration=*/true);
    };
    st->next();
}

void pick_and_reference_ec_modules(IdeApp& app, alg_window owner) {
    if (app.debug_readonly) {
        show_ide_toast(app, "调试只读状态下不能修改模块引用。", 1);
        return;
    }
    if (!app.has_loaded_project) {
        show_ide_toast(app, "请先打开或新建一个工程，再引用易模块。", 1);
        return;
    }
    const std::string init_dir = resolve_default_ecom_dir_utf8();
    open_ide_file_dialog_multi(
        app, ALGUI_FILE_DLG_OPEN, "添加模块引用（可多选）",
        "易语言模块 (*.ec)|*.ec|所有文件 (*.*)|*.*",
        [&app, owner](const std::vector<std::string>& paths) {
            reference_ec_modules_interactive(app, paths, owner);
        },
        true, owner ? owner : app.window, {}, nullptr,
        init_dir.empty() ? nullptr : init_dir.c_str());
}

void style_title_module_quick_button(IdeApp& app) {
    if (!app.module_quick_btn) return;
    const bool lt = app.light_theme;
    alg_widget_set_font_size(app.module_quick_btn, 12.0f);
    alg_widget_set_style_color_all(app.module_quick_btn, ALG_STYLE_BACKGROUND, {0, 0, 0, 0});
    alg_widget_set_style_color(app.module_quick_btn, ALG_STYLE_BACKGROUND,
        lt ? alg_color{226, 232, 240, 255} : alg_color{54, 54, 54, 255}, ALG_STATE_HOVER);
    alg_widget_set_style_color(app.module_quick_btn, ALG_STYLE_BACKGROUND,
        lt ? alg_color{209, 219, 234, 255} : alg_color{64, 64, 64, 255}, ALG_STATE_PRESSED);
    alg_widget_set_style_color_all(app.module_quick_btn, ALG_STYLE_BORDER_COLOR, {0, 0, 0, 0});
    alg_widget_set_style_color_all(app.module_quick_btn, ALG_STYLE_TEXT_COLOR,
        lt ? alg_color{38, 38, 44, 255} : alg_color{236, 236, 236, 255});
    alg_widget_set_style_number(app.module_quick_btn, ALG_STYLE_BORDER_WIDTH, 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(app.module_quick_btn, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
}

bool module_quick_dropdown_is_open(const IdeApp& app) {
    if (!app.module_quick_btn) return false;
    return algui_popup_is_open(app.module_quick_btn) != 0;
}

void close_module_quick_dropdown(IdeApp& app) {
    if (auto st = std::static_pointer_cast<ModuleQuickDropdownState>(app.module_quick_state)) {
        if (st->ctx_popup) {
            algui_popup_close(st->ctx_popup);
            st->ctx_popup = 0;
        }
        if (st->popup) {
            algui_popup_close(st->popup);
            st->popup = 0;
        }
        st->search = 0;
        st->tree = 0;
        st->count_lbl = 0;
    }
}

void toggle_module_quick_dropdown(IdeApp& app) {
    if (!app.window) return;
    if (module_quick_dropdown_is_open(app)) {
        close_module_quick_dropdown(app);
        return;
    }
    if (app.menu_bar && algui_menu_bar_open(app.menu_bar) >= 0) {
        algui_menu_bar_set_open(app.menu_bar, -1);
    }

    auto st = std::make_shared<ModuleQuickDropdownState>();
    st->app = &app;
    app.module_quick_state = st;

    const alg_rect wb = alg_widget_get_bounds(alg_window_root(app.window));
    constexpr float kPopW = 396.0f;
    constexpr float kPopH = 460.0f;
    float px = 380.0f;
    float py = 34.0f;
    alg_widget owner = app.module_quick_btn ? app.module_quick_btn : app.menu_bar;
    if (app.module_quick_btn) {
        const alg_rect br = alg_widget_get_bounds(app.module_quick_btn);
        px = br.x;
        py = br.y + br.h + 2.0f;
    }
    if (px + kPopW > wb.w - 8.0f) px = std::max(8.0f, wb.w - kPopW - 8.0f);
    const float pop_h = std::min(kPopH, std::max(240.0f, wb.h - py - 12.0f));

    alg_popup_desc desc{};
    desc.struct_size = sizeof(desc);
    desc.owner = owner;
    desc.x = px;
    desc.y = py;
    desc.w = kPopW;
    desc.h = pop_h;
    desc.close_on_outside = 1;
    desc.flags = ALGUI_POPUP_IN_WINDOW;

    alg_widget panel = algui_popup_open(&desc);
    if (!panel) return;
    st->popup = panel;

    const bool lt = app.light_theme;
    alg_widget_set_style_color_all(panel, ALGUI_STYLE_POPUP_BG,
        lt ? alg_color{245, 245, 248, 255} : alg_color{34, 34, 36, 255});
    alg_widget_set_style_color_all(panel, ALGUI_STYLE_POPUP_BORDER,
        lt ? alg_color{196, 196, 208, 255} : alg_color{68, 68, 76, 255});
    alg_widget_set_style_number(panel, ALGUI_STYLE_POPUP_RADIUS, 6.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(panel, ALGUI_STYLE_POPUP_PAD, 0.0f, ALG_STYLE_ANY_STATE);

    // AlGUI 控件坐标为窗口绝对坐标，子控件必须以 panel 的边界 (pr.x, pr.y) 为基准。
    const alg_rect pr = alg_widget_get_bounds(panel);
    constexpr float kPad = 8.0f;
    const float inner_w = pr.w - kPad * 2.0f;
    constexpr float kSearchH = 26.0f;
    constexpr float kFootH = 32.0f;

    // 顶部搜索框
    const alg_rect src_rc{pr.x + kPad, pr.y + kPad, inner_w, kSearchH};
    st->search = alg_widget_create_ex(panel, ALGUI_CLASS_EDIT_BOX, &src_rc);
    if (st->search) {
        alg_widget_set_font_size(st->search, 12.0f);
        alg_widget_set_style_number(st->search, "search-mode", 1.0f, ALG_STYLE_ANY_STATE);
        algui_edit_box_set_placeholder(st->search, "搜索模块名、拼音或公开命令...");
        alg_widget_set_style_color_all(st->search, ALG_STYLE_BACKGROUND,
            lt ? alg_color{255, 255, 255, 255} : alg_color{44, 44, 48, 255});
        alg_widget_set_style_color_all(st->search, ALG_STYLE_BORDER_COLOR,
            lt ? alg_color{210, 210, 220, 255} : alg_color{62, 62, 70, 255});
        alg_widget_set_style_color(st->search, ALG_STYLE_BORDER_COLOR,
            lt ? alg_color{86, 73, 176, 255} : alg_color{145, 132, 238, 255}, ALG_STATE_FOCUSED);
        alg_widget_set_style_color_all(st->search, ALG_STYLE_TEXT_COLOR,
            lt ? alg_color{30, 30, 36, 255} : alg_color{228, 228, 230, 255});
        alg_widget_set_style_color_all(st->search, ALGUI_STYLE_PLACEHOLDER_COLOR,
            lt ? alg_color{134, 134, 148, 255} : alg_color{124, 124, 132, 255});
        alg_widget_set_style_color_all(st->search, ALGUI_STYLE_CARET_COLOR,
            lt ? alg_color{73, 61, 158, 255} : alg_color{145, 132, 238, 255});
        alg_widget_set_style_color_all(st->search, ALGUI_STYLE_SELECTION_COLOR,
            lt ? alg_color{232, 229, 247, 255} : alg_color{59, 51, 96, 255});
        alg_widget_set_style_number(st->search, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(st->search, ALG_STYLE_BORDER_RADIUS, 5.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(st->search, ALG_STYLE_PADDING_X, 6.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(st->search, ALG_STYLE_PADDING_Y, 2.0f, ALG_STYLE_ANY_STATE);
    }

    // 中部模块树（自动加载 / 常用模块 / ecom）
    const float tree_y = kPad + kSearchH + 6.0f;
    const float tree_h = std::max(100.0f, pr.h - tree_y - kFootH - 6.0f);
    const alg_rect tr_rc{pr.x + kPad, pr.y + tree_y, inner_w, tree_h};
    st->tree = alg_widget_create_ex(panel, ALGUI_CLASS_TREE, &tr_rc);
    if (st->tree) {
        const alg_color tree_bg = lt ? alg_color{255, 255, 255, 255} : alg_color{29, 29, 31, 255};
        alg_widget_set_font_size(st->tree, 12.0f);
        alg_widget_set_style_number(st->tree, "tree-root-buttons", 1.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(st->tree, ALGUI_STYLE_TREE_ROW_H, 24.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(st->tree, ALGUI_STYLE_TREE_INDENT, 14.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(st->tree, ALGUI_STYLE_TREE_BOX, 11.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(st->tree, ALGUI_STYLE_TREE_LINES, 0.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_color_all(st->tree, ALG_STYLE_BACKGROUND, tree_bg);
        alg_widget_set_style_color_all(st->tree, ALGUI_STYLE_TREE_STRIPE, tree_bg);
        alg_widget_set_style_color_all(st->tree, ALG_STYLE_BORDER_COLOR,
            lt ? alg_color{210, 210, 220, 255} : alg_color{56, 56, 62, 255});
        alg_widget_set_style_color_all(st->tree, ALGUI_STYLE_TREE_TEXT,
            lt ? alg_color{30, 30, 36, 255} : alg_color{228, 228, 230, 255});
        alg_widget_set_style_color_all(st->tree, ALGUI_STYLE_TREE_DIM,
            lt ? alg_color{134, 134, 148, 255} : alg_color{136, 136, 146, 255});
        alg_widget_set_style_color_all(st->tree, ALGUI_STYLE_TREE_HOVER,
            lt ? alg_color{230, 230, 238, 255} : alg_color{54, 54, 59, 255});
        alg_widget_set_style_color_all(st->tree, ALGUI_STYLE_TREE_SELECT,
            lt ? alg_color{232, 229, 247, 255} : alg_color{59, 51, 96, 255});
        alg_widget_set_style_color_all(st->tree, ALGUI_STYLE_TREE_LINE,
            lt ? alg_color{210, 210, 220, 255} : alg_color{56, 56, 62, 255});
        alg_widget_set_style_color_all(st->tree, ALGUI_STYLE_TREE_BOX_FG,
            lt ? alg_color{90, 90, 102, 255} : alg_color{166, 166, 172, 255});
        alg_widget_set_style_number(st->tree, "scrollbar-width", 5.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_color_all(st->tree, "scrollbar-color",
            lt ? alg_color{182, 182, 194, 255} : alg_color{96, 96, 104, 255});
        alg_widget_set_style_number(st->tree, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(st->tree, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    }

    // 底部操作栏
    const float sep_y = pr.h - kFootH - 2.0f;
    const alg_rect sep_rc{pr.x + kPad, pr.y + sep_y, inner_w, 1.0f};
    if (alg_widget sep = alg_container_create(panel, &sep_rc)) {
        alg_widget_set_style_color_all(sep, ALG_STYLE_BACKGROUND,
            lt ? alg_color{216, 218, 228, 255} : alg_color{56, 56, 62, 255});
    }

    const float foot_y = pr.h - kFootH + 4.0f;
    const float btn_h = 24.0f;
    const alg_rect ecom_rc{pr.x + kPad, pr.y + foot_y, 74.0f, btn_h};
    if (alg_widget btn_ecom = alg_button_create(panel, &ecom_rc, "打开 ecom")) {
        style_flat_popup_button(btn_ecom, lt, false);
        alg_widget_on_click(btn_ecom, [](alg_widget, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            close_module_quick_dropdown(a);
            reveal_path_in_os_explorer(a, resolve_default_ecom_dir_utf8(), false);
        }, &app);
    }
    const alg_rect mgr_rc{pr.x + kPad + 78.0f, pr.y + foot_y, 78.0f, btn_h};
    if (alg_widget btn_mgr = alg_button_create(panel, &mgr_rc, "模块管理...")) {
        style_flat_popup_button(btn_mgr, lt, false, /*accent=*/true);
        alg_widget_on_click(btn_mgr, [](alg_widget, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            close_module_quick_dropdown(a);
            open_module_manager_dialog(a, true);
        }, &app);
    }
    const alg_rect ref_rc{pr.x + kPad + 160.0f, pr.y + foot_y, 44.0f, btn_h};
    if (alg_widget btn_ref = alg_button_create(panel, &ref_rc, "刷新")) {
        style_flat_popup_button(btn_ref, lt, false);
        auto* raw_st = st.get();
        alg_widget_on_click(btn_ref, [](alg_widget, void* u) {
            if (auto* s = static_cast<ModuleQuickDropdownState*>(u)) {
                if (s->ctx_popup) { algui_popup_close(s->ctx_popup); s->ctx_popup = 0; }
                s->scan_catalog(/*force_rescan=*/true);
                s->rebuild_tree();
            }
        }, raw_st);
    }
    const alg_rect cnt_rc{pr.x + kPad + 208.0f, pr.y + foot_y, std::max(60.0f, inner_w - 208.0f), btn_h};
    st->count_lbl = alg_label_create(panel, &cnt_rc, "");
    if (st->count_lbl) {
        alg_widget_set_font_size(st->count_lbl, 11.0f);
        alg_widget_set_style_color_all(st->count_lbl, ALG_STYLE_TEXT_COLOR,
            lt ? alg_color{100, 104, 118, 255} : alg_color{150, 154, 166, 255});
        alg_widget_set_text_align(st->count_lbl, ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE);
    }

    st->scan_catalog(/*force_rescan=*/false);
    st->rebuild_tree();

    // 事件绑定
    if (st->search) {
        algui::EditBox(st->search).on_change([](alg_widget, void* u) {
            if (auto* s = static_cast<ModuleQuickDropdownState*>(u)) {
                if (s->ctx_popup) { algui_popup_close(s->ctx_popup); s->ctx_popup = 0; }
                s->rebuild_tree();
            }
        }, st.get());
        alg_widget_on_key(st->search, [](alg_widget, int32_t key, int32_t, int32_t, int32_t, void* u) -> int32_t {
            auto* s = static_cast<ModuleQuickDropdownState*>(u);
            if (!s || !s->app) return 0;
            if (key == ALG_KEY_ESCAPE) {
                if (s->ctx_popup) {
                    algui_popup_close(s->ctx_popup);
                    s->ctx_popup = 0;
                } else {
                    close_module_quick_dropdown(*s->app);
                }
                return 1;
            }
            if (key == ALG_KEY_DOWN && s->tree) {
                alg_widget_set_focus(s->tree);
                return 1;
            }
            if (key == ALG_KEY_ENTER && s->tree) {
                int32_t sel = algui_tree_selected(s->tree);
                const bool sel_actionable = sel >= 0 && static_cast<size_t>(sel) < s->model.nodes.size() &&
                    (s->model.nodes[static_cast<size_t>(sel)].node_kind == TreeNodeKind::ModuleRef ||
                     s->model.nodes[static_cast<size_t>(sel)].doc_key == "placeholder:fav" ||
                     s->model.nodes[static_cast<size_t>(sel)].doc_key == "placeholder:autoload");
                if (!sel_actionable) {
                    // 优先激活第一条真实模块结果
                    sel = -1;
                    for (size_t i = 0; i < s->model.nodes.size(); ++i) {
                        if (s->model.nodes[i].node_kind == TreeNodeKind::ModuleRef && !s->model.nodes[i].lib_path.empty()) {
                            sel = static_cast<int32_t>(i);
                            break;
                        }
                    }
                }
                if (sel >= 0) {
                    if (auto sp = std::static_pointer_cast<ModuleQuickDropdownState>(s->app->module_quick_state)) {
                        (void)activate_module_quick_node(sp, sel, /*from_double_click=*/false);
                    }
                }
                return 1;
            }
            return 0;
        }, st.get());
        alg_widget_set_focus(st->search);
    }

    if (st->tree) {
        // 单击仅选中（并关闭已打开的右键菜单），双击 / Enter 才触发快速引用或添加常用模块（与原版对齐）
        algui::Tree(st->tree)
            .on_select([](alg_widget, int32_t, void* u) {
                if (auto* s = static_cast<ModuleQuickDropdownState*>(u)) {
                    if (s->ctx_popup) { algui_popup_close(s->ctx_popup); s->ctx_popup = 0; }
                }
            }, st.get())
            .on_activate([](alg_widget, int32_t, void* u) -> int32_t {
                if (auto* s = static_cast<ModuleQuickDropdownState*>(u)) {
                    if (s->ctx_popup) { algui_popup_close(s->ctx_popup); s->ctx_popup = 0; }
                }
                return 0;
            }, st.get())
            .on_double_click([](alg_widget, int32_t id, void* u) -> int32_t {
                auto* s = static_cast<ModuleQuickDropdownState*>(u);
                if (!s || !s->app) return 0;
                if (auto sp = std::static_pointer_cast<ModuleQuickDropdownState>(s->app->module_quick_state)) {
                    return activate_module_quick_node(sp, id, /*from_double_click=*/true);
                }
                return 0;
            }, st.get());
        algui_tree_on_context_menu(st->tree, [](alg_widget, int32_t id, float x, float y, void* u) -> int32_t {
            auto* s = static_cast<ModuleQuickDropdownState*>(u);
            if (!s || !s->app) return 0;
            if (auto sp = std::static_pointer_cast<ModuleQuickDropdownState>(s->app->module_quick_state)) {
                show_module_quick_context_menu(sp, id, x, y);
                return 1;
            }
            return 0;
        }, st.get());
        alg_widget_on_key(st->tree, [](alg_widget, int32_t key, int32_t, int32_t, int32_t, void* u) -> int32_t {
            auto* s = static_cast<ModuleQuickDropdownState*>(u);
            if (!s || !s->app) return 0;
            if (key == ALG_KEY_ESCAPE) {
                if (s->ctx_popup) {
                    algui_popup_close(s->ctx_popup);
                    s->ctx_popup = 0;
                } else {
                    close_module_quick_dropdown(*s->app);
                }
                return 1;
            }
            if (key == ALG_KEY_ENTER && s->tree) {
                const int32_t sel = algui_tree_selected(s->tree);
                if (sel >= 0) {
                    if (auto sp = std::static_pointer_cast<ModuleQuickDropdownState>(s->app->module_quick_state)) {
                        return activate_module_quick_node(sp, sel, /*from_double_click=*/false);
                    }
                }
                return 1;
            }
            if (key == ALG_KEY_DELETE && s->tree) {
                const int32_t sel = algui_tree_selected(s->tree);
                if (sel >= 0 && static_cast<size_t>(sel) < s->model.nodes.size()) {
                    const auto nd = s->model.nodes[static_cast<size_t>(sel)];
                    if (nd.node_kind == TreeNodeKind::ModuleRef && !nd.lib_path.empty()) {
                        IdeApp& a = *s->app;
                        if (nd.doc_key == "mod:fav") {
                            toggle_module_in_list(a.general_settings.favorite_modules, nd.lib_path);
                            a.general_settings.modules_settings_explicit = true;
                            if (!a.suppress_mru_persist) (void)core::save_ide_general_settings(a.general_settings);
                            show_ide_toast(a, "已从常用模块移除");
                            s->rebuild_tree();
                            return 1;
                        }
                        if (nd.doc_key == "mod:autoload") {
                            toggle_module_in_list(a.general_settings.auto_load_modules, nd.lib_path);
                            a.general_settings.modules_settings_explicit = true;
                            if (!a.suppress_mru_persist) (void)core::save_ide_general_settings(a.general_settings);
                            show_ide_toast(a, "已取消新建自动加载");
                            s->rebuild_tree();
                            return 1;
                        }
                    }
                }
            }
            return 0;
        }, st.get());
    }
}

void set_module_quick_dropdown_query_for_test(IdeApp& app, const char* query_utf8) {
    if (auto st = std::static_pointer_cast<ModuleQuickDropdownState>(app.module_quick_state)) {
        if (st->search && query_utf8) {
            alg_widget_set_text(st->search, query_utf8);
            st->rebuild_tree();
        }
    }
}

int32_t module_quick_dropdown_node_count_for_test(const IdeApp& app) {
    if (auto st = std::static_pointer_cast<ModuleQuickDropdownState>(app.module_quick_state)) {
        return static_cast<int32_t>(st->model.nodes.size());
    }
    return 0;
}

int32_t module_quick_dropdown_find_node_by_key_for_test(const IdeApp& app, const char* doc_key_utf8) {
    if (!doc_key_utf8) return -1;
    if (auto st = std::static_pointer_cast<ModuleQuickDropdownState>(app.module_quick_state)) {
        for (size_t i = 0; i < st->model.nodes.size(); ++i) {
            if (st->model.nodes[i].doc_key == doc_key_utf8) return static_cast<int32_t>(i);
        }
    }
    return -1;
}

bool module_quick_dropdown_open_context_for_test(IdeApp& app, int32_t node_id) {
    if (auto st = std::static_pointer_cast<ModuleQuickDropdownState>(app.module_quick_state)) {
        if (!st->popup || !st->tree) return false;
        const alg_rect tr = alg_widget_get_bounds(st->tree);
        show_module_quick_context_menu(st, node_id, tr.x + 24.0f, tr.y + 24.0f);
        return st->ctx_popup != 0 && !st->ctx_callbacks.empty();
    }
    return false;
}

bool module_quick_dropdown_double_click_node_for_test(IdeApp& app, int32_t node_id) {
    if (auto st = std::static_pointer_cast<ModuleQuickDropdownState>(app.module_quick_state)) {
        if (!st->tree) return false;
        alg_rect nr{};
        if (!algui_tree_node_rect(st->tree, node_id, &nr)) return false;
        alg_window_inject_double_click(app.window, nr.x + nr.w * 0.5f, nr.y + nr.h * 0.5f);
        return true;
    }
    return false;
}

} // namespace easycore_ide
