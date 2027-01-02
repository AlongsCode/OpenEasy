#include "ide_core/ide_settings_internal.hpp"

#include "ide_core/ide_project_store.hpp"

#include <yyjson.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace easycore_ide::core {

namespace fs = std::filesystem;

namespace {

std::string recent_file_dedup_key(std::string_view raw) {
    std::string k = settings_detail::trim_copy(raw);
#ifdef _WIN32
    for (char& ch : k) {
        if (ch == '/') ch = '\\';
        else ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
#endif
    return k;
}

std::vector<std::string> dedup_recent_files(const std::vector<std::string>& files) {
    std::vector<std::string> out;
    std::vector<std::string> seen_keys;
    out.reserve(files.size());
    seen_keys.reserve(files.size());
    for (const auto& f : files) {
        const std::string trimmed = settings_detail::trim_copy(f);
        if (trimmed.empty()) continue;
        const std::string key = recent_file_dedup_key(trimmed);
        if (std::find(seen_keys.begin(), seen_keys.end(), key) != seen_keys.end()) continue;
        seen_keys.push_back(key);
        out.push_back(trimmed);
    }
    return out;
}

} // namespace

std::vector<IdeBuildAction> default_ide_post_build_actions() {
    IdeBuildAction hash_act;
    hash_act.name = "计算产物哈希 (MD5 + SHA-256)";
    hash_act.command = "@hash md5,sha256 \"$(TargetPath)\"";
    hash_act.enabled = true;
    hash_act.ignore_failure = false;
    return {std::move(hash_act)};
}

std::string join_ide_module_dirs(const std::vector<std::string>& dirs) {
    std::string out;
    for (const auto& d : dirs) {
        const std::string t = settings_detail::trim_copy(d);
        if (t.empty()) continue;
        if (!out.empty()) out.push_back(';');
        out += t;
    }
    return out;
}

std::vector<std::string> split_ide_module_dirs(std::string_view raw) {
    std::vector<std::string> out;
    size_t pos = 0;
    while (pos < raw.size()) {
        size_t end = raw.find_first_of(";\r\n", pos);
        if (end == std::string_view::npos) end = raw.size();
        const std::string item = settings_detail::trim_copy(raw.substr(pos, end - pos));
        if (!item.empty() && std::find(out.begin(), out.end(), item) == out.end()) {
            out.push_back(item);
        }
        pos = end + 1;
    }
    return out;
}

std::string normalize_ide_module_pref_key(std::string_view raw) {
    std::string k = settings_detail::trim_copy(raw);
    for (char& ch : k) {
        if (ch == '\\') ch = '/';
#ifdef _WIN32
        else if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
#endif
    }
    return k;
}

IdeGeneralSettings load_ide_general_settings(const std::string& path_override_utf8) {
    IdeGeneralSettings out;
    const std::string path_u8 = path_override_utf8.empty() ? resolve_ide_settings_path() : path_override_utf8;
    const fs::path p = utf8_to_fs_path(path_u8);
    auto doc = settings_detail::read_json_doc_allow_comments(p);
    if (!doc) return out;
    yyjson_val* root = yyjson_doc_get_root(doc.get());
    if (!yyjson_is_obj(root)) return out;

    auto read_bool_v = [](yyjson_val* obj, const char* key, bool& dst) {
        if (yyjson_val* v = yyjson_obj_get(obj, key); yyjson_is_bool(v)) dst = yyjson_get_bool(v);
    };
    auto read_int_v = [](yyjson_val* obj, const char* key, int32_t& dst) {
        if (yyjson_val* v = yyjson_obj_get(obj, key); yyjson_is_int(v)) dst = static_cast<int32_t>(yyjson_get_sint(v));
        else if (yyjson_is_uint(v)) dst = static_cast<int32_t>(yyjson_get_uint(v));
    };
    auto read_str_v = [](yyjson_val* obj, const char* key, std::string& dst) {
        if (yyjson_val* v = yyjson_obj_get(obj, key); yyjson_is_str(v)) {
            dst = settings_detail::trim_copy(std::string_view(yyjson_get_str(v), yyjson_get_len(v)));
        }
    };
    auto read_double_v = [](yyjson_val* obj, const char* key, double& dst) {
        if (yyjson_val* v = yyjson_obj_get(obj, key); yyjson_is_num(v)) {
            const double d = yyjson_get_num(v);
            if (std::isfinite(d)) dst = d;
        }
    };

    if (yyjson_val* ui = yyjson_obj_get(root, "ui"); yyjson_is_obj(ui)) {
        if (yyjson_val* v = yyjson_obj_get(ui, "lightTheme"); yyjson_is_bool(v)) {
            out.light_theme = yyjson_get_bool(v);
            out.light_theme_explicit = true;
        } else if (yyjson_val* tv = yyjson_obj_get(ui, "theme"); yyjson_is_str(tv)) {
            std::string t = settings_detail::trim_copy(std::string_view(yyjson_get_str(tv), yyjson_get_len(tv)));
            for (char& ch : t) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            if (t == "light") {
                out.light_theme = true;
                out.light_theme_explicit = true;
            } else if (t == "dark") {
                out.light_theme = false;
                out.light_theme_explicit = true;
            }
        }
        read_bool_v(ui, "onboardingDone", out.onboarding_done);
        read_bool_v(ui, "showSplashScreen", out.show_splash_screen);
        read_bool_v(ui, "showStartWindow", out.show_start_window);
        if (yyjson_val* rta = yyjson_obj_get(ui, "recentTemplates"); yyjson_is_arr(rta)) {
            out.recent_templates.clear();
            size_t idx = 0, max = 0;
            yyjson_val* v = nullptr;
            yyjson_arr_foreach(rta, idx, max, v) {
                if (!yyjson_is_str(v)) continue;
                const char* s = yyjson_get_str(v);
                if (!s || !*s) continue;
                std::string key(s, yyjson_get_len(v));
                if (std::find(out.recent_templates.begin(), out.recent_templates.end(), key) ==
                    out.recent_templates.end()) {
                    out.recent_templates.push_back(std::move(key));
                    if (out.recent_templates.size() >= 8u) break;
                }
            }
        }
        read_bool_v(ui, "dslCollapsed", out.dsl_source_collapsed);
        read_str_v(ui, "toolboxViewMode", out.toolbox_view_mode);
        std::string low = out.toolbox_view_mode;
        for (char& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        out.toolbox_view_mode = (low == "icon") ? "icon" : (low == "tile") ? "tile" : "list";
        read_str_v(ui, "treeIconStyle", out.tree_icon_style);
        {
            std::string tlow = out.tree_icon_style;
            for (char& ch : tlow) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            out.tree_icon_style = (tlow == "phosphor") ? "phosphor" : "classic";
        }
        read_double_v(ui, "rightDockWidthShare", out.right_dock_share);
        out.right_dock_share = std::clamp(out.right_dock_share, 0.05, 0.60);
        read_str_v(ui, "windowPlacement", out.window_placement);
        read_str_v(ui, "dockLayout", out.dock_layout);
        {
            int32_t hvm = static_cast<int32_t>(out.hint_view_mode);
            read_int_v(ui, "hintViewMode", hvm);
            out.hint_view_mode = (hvm == 1) ? 1 : 0;
        }
        if (yyjson_val* ht = yyjson_obj_get(ui, "hintTable"); yyjson_is_obj(ht)) {
            auto norm_style = [](std::string s) -> std::string {
                for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                if (s == "dashed" || s == "dotted" || s == "dashdot") return s;
                return "solid";
            };
            auto norm_color = [](const std::string& in, const std::string& fallback) -> std::string {
                uint8_t r = 0, g = 0, b = 0, a = 255;
                if (!parse_ide_hex_color(in, r, g, b, a)) return fallback;
                return format_ide_hex_color(r, g, b, 255);
            };
            std::string s;
            read_str_v(ht, "lineStyle", s);
            if (!s.empty()) out.hint_table_line_style = norm_style(s);
            read_str_v(ht, "lineColor", s);
            if (!s.empty()) out.hint_table_line_color = norm_color(s, default_ide_hint_table_line_color());
            int32_t lw = out.hint_table_line_width;
            read_int_v(ht, "lineWidth", lw);
            out.hint_table_line_width = std::clamp(lw, 1, 4);
            read_str_v(ht, "fontFamily", out.hint_table_font_family);
            // 旧默认字体（Microsoft YaHei UI）迁移到更宽的新默认字体，用户自定义字体保留
            if (out.hint_table_font_family == "Microsoft YaHei UI") out.hint_table_font_family = default_ide_hint_table_font_family();
            if (out.hint_table_font_family.empty()) out.hint_table_font_family = default_ide_hint_table_font_family();
            int32_t fs_val = out.hint_table_font_size;
            read_int_v(ht, "fontSize", fs_val);
            out.hint_table_font_size = std::clamp(fs_val, 8, 32);
            read_bool_v(ht, "bold", out.hint_table_font_bold);
            if (yyjson_val* arr = yyjson_obj_get(ht, "colors"); yyjson_is_arr(arr)) {
                size_t idx = 0, max = 0;
                yyjson_val* val = nullptr;
                yyjson_arr_foreach(arr, idx, max, val) {
                    if (idx >= static_cast<size_t>(kIdeHintRoleCount)) break;
                    if (!yyjson_is_str(val)) continue;
                    const std::string hex(yyjson_get_str(val), yyjson_get_len(val));
                    out.hint_table_colors[idx] = norm_color(hex, out.hint_table_colors[idx]);
                }
            }
        }
    }

    // 旧版默认配色迁移：整组仍等于首版默认值时换为新默认（备注改绿等），用户自定义过则保留
    {
        static const char* kLegacyColors[kIdeHintRoleCount] = {
            "#9AA4B2", "#5A9BF5", "#6FD08C", "#D69A3C", "#C586FF", "#8B939E", "#4EC5D6"};
        bool legacy = true;
        for (size_t i = 0; i < static_cast<size_t>(kIdeHintRoleCount); ++i) {
            if (out.hint_table_colors[i] != kLegacyColors[i]) { legacy = false; break; }
        }
        if (legacy) out.hint_table_colors = default_ide_hint_table_colors();
    }

    if (yyjson_val* comp = yyjson_obj_get(root, "compiler"); yyjson_is_obj(comp)) {
        int32_t ep = static_cast<int32_t>(out.entry_preference);
        read_int_v(comp, "entryPreference", ep);
        // 兼容历史旧版 0 -> 1（窗口优先），严格对齐 easycl --entry-preference（1 = 窗口优先，2 = 子程序优先）
        out.entry_preference = (ep == 2) ? 2u : 1u;
        read_str_v(comp, "targetArch", out.target_arch);
        {
            std::string low = out.target_arch;
            for (char& ch : low) {
                if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
            }
            if (low == "x64") out.target_arch = "x64";
            else if (low == "linux-x64" || low == "linux_x64" || low == "linux64" || low == "linux")
                out.target_arch = "linux-x64";
            else if (low == "android-x64" || low == "android-arm64" || low == "android-armv7a") out.target_arch = low;
            else out.target_arch = "x86";
        }
        read_bool_v(comp, "saveBackup", out.save_backup);
        read_bool_v(comp, "saveAuthorInfo", out.save_author_info);
        read_bool_v(comp, "askWriteDeps", out.ask_write_deps);
        read_bool_v(comp, "saveBeforeBuild", out.save_before_build);
        read_bool_v(comp, "autoClearOutputOnDebug", out.auto_clear_output_on_debug);
        read_str_v(comp, "debugOutputFile", out.debug_output_file);
        bool bounds_check = !out.fast_array_access;
        read_bool_v(comp, "boundsCheck", bounds_check);
        out.fast_array_access = !bounds_check;
        read_bool_v(comp, "dllStackCheck", out.dll_stack_check);
        read_bool_v(comp, "checkByRef", out.check_byref);
        read_bool_v(comp, "checkDeadLoop", out.check_dead_loop);
        if (yyjson_val* v = yyjson_obj_get(comp, "noiseLevel"); yyjson_is_int(v) || yyjson_is_uint(v)) {
            const int32_t nl = yyjson_is_int(v) ? static_cast<int32_t>(yyjson_get_sint(v))
                                                : static_cast<int32_t>(yyjson_get_uint(v));
            out.noise_level = std::clamp(nl, 0, 10);
        }
        read_int_v(comp, "manifestMode", out.manifest_mode);
        out.manifest_mode = std::clamp(out.manifest_mode, 0, 2);
        read_str_v(comp, "manifestPath", out.custom_manifest_path);
        read_bool_v(comp, "runBuildActionsOnDebug", out.run_build_actions_on_debug);
        auto read_build_actions = [&](const char* key, std::vector<IdeBuildAction>& dst) {
            yyjson_val* arr = yyjson_obj_get(comp, key);
            if (!yyjson_is_arr(arr)) return;
            out.build_actions_explicit = true;
            dst.clear();
            size_t idx = 0, max_n = 0;
            yyjson_val* item = nullptr;
            yyjson_arr_foreach(arr, idx, max_n, item) {
                IdeBuildAction act;
                if (yyjson_is_str(item)) {
                    act.command = settings_detail::trim_copy(std::string_view(yyjson_get_str(item), yyjson_get_len(item)));
                } else if (yyjson_is_obj(item)) {
                    read_str_v(item, "name", act.name);
                    read_str_v(item, "command", act.command);
                    read_bool_v(item, "enabled", act.enabled);
                    read_bool_v(item, "ignoreFailure", act.ignore_failure);
                } else {
                    continue;
                }
                if (!act.command.empty()) dst.push_back(std::move(act));
            }
        };
        read_build_actions("preBuildActions", out.pre_build_actions);
        read_build_actions("postBuildActions", out.post_build_actions);
    }
    if (yyjson_val* paths = yyjson_obj_get(root, "paths"); yyjson_is_obj(paths)) {
        read_str_v(paths, "outputDir", out.default_output_dir);
        read_str_v(paths, "lastOpenDir", out.last_open_dir);
        read_str_v(paths, "lastSaveDir", out.last_save_dir);
        if (yyjson_val* dirs = yyjson_obj_get(paths, "moduleDirs"); yyjson_is_arr(dirs)) {
            size_t idx = 0, max_n = 0;
            yyjson_val* item = nullptr;
            yyjson_arr_foreach(dirs, idx, max_n, item) {
                if (!yyjson_is_str(item)) continue;
                const std::string val = settings_detail::trim_copy(std::string_view(yyjson_get_str(item), yyjson_get_len(item)));
                if (!val.empty() && std::find(out.module_dirs.begin(), out.module_dirs.end(), val) == out.module_dirs.end()) {
                    out.module_dirs.push_back(val);
                }
            }
        }
    }
    if (yyjson_val* des = yyjson_obj_get(root, "designer"); yyjson_is_obj(des)) {
        read_bool_v(des, "showGrid", out.show_design_grid);
        read_int_v(des, "gridWidth", out.grid_width);
        read_int_v(des, "gridHeight", out.grid_height);
        read_bool_v(des, "snapToGrid", out.snap_to_grid);
        read_bool_v(des, "nonVisualTray", out.nonvisual_component_tray);
        out.grid_width = std::clamp(out.grid_width, 2, 64);
        out.grid_height = std::clamp(out.grid_height, 2, 64);
    }
    if (yyjson_val* ed = yyjson_obj_get(root, "editor"); yyjson_is_obj(ed)) {
        read_int_v(ed, "autoSaveMinutes", out.auto_save_minutes);
        read_int_v(ed, "undoMemoryKb", out.undo_memory_kb);
        read_int_v(ed, "imeMode", out.ime_mode);
        read_bool_v(ed, "autoClosePairs", out.auto_close_pairs);
        read_bool_v(ed, "autoComplete", out.auto_complete);
        read_bool_v(ed, "autoFormat", out.auto_format);
        read_bool_v(ed, "declInsertWithDefaults", out.decl_insert_with_defaults);
        read_bool_v(ed, "autoInferVarType", out.auto_infer_var_type);
        read_bool_v(ed, "smartVarAutoCreateSilent", out.smart_var_auto_create_silent);
        read_bool_v(ed, "precompilePromptNewVar", out.precompile_prompt_new_var);
        read_bool_v(ed, "smartVarPrefixRouting", out.smart_var_prefix_routing);
        read_str_v(ed, "smartVarGlobalPrefixes", out.smart_var_global_prefixes);
        read_str_v(ed, "smartVarAsmPrefixes", out.smart_var_asm_prefixes);
        read_bool_v(ed, "smartVarStripPrefix", out.smart_var_strip_prefix);
        read_bool_v(ed, "autoBackupEnabled", out.auto_backup_enabled);
        read_int_v(ed, "autoBackupKeepCount", out.auto_backup_keep_count);
        read_bool_v(ed, "autoBackupOnBuild", out.auto_backup_on_build);
        read_bool_v(ed, "autoFillParamPlaceholders", out.auto_fill_param_placeholders);
        read_bool_v(ed, "mouseGesturesEnabled", out.mouse_gestures_enabled);
        out.auto_save_minutes = std::clamp(out.auto_save_minutes, 0, 120);
        out.undo_memory_kb = std::clamp(out.undo_memory_kb, 0, 65536);
        out.ime_mode = std::clamp(out.ime_mode, 0, 2);
        out.auto_backup_keep_count = std::clamp(out.auto_backup_keep_count, 1, 100);
    }
    if (yyjson_val* mods = yyjson_obj_get(root, "modules"); yyjson_is_obj(mods)) {
        out.modules_settings_explicit = true;
        auto read_str_list = [](yyjson_val* obj, const char* key, std::vector<std::string>& dst) {
            yyjson_val* arr = yyjson_obj_get(obj, key);
            if (!yyjson_is_arr(arr)) return;
            dst.clear();
            std::vector<std::string> seen;
            size_t idx = 0, max_n = 0;
            yyjson_val* item = nullptr;
            yyjson_arr_foreach(arr, idx, max_n, item) {
                if (!yyjson_is_str(item)) continue;
                const std::string val = settings_detail::trim_copy(std::string_view(yyjson_get_str(item), yyjson_get_len(item)));
                if (val.empty()) continue;
                const std::string k = normalize_ide_module_pref_key(val);
                if (std::find(seen.begin(), seen.end(), k) == seen.end()) {
                    seen.push_back(k);
                    dst.push_back(val);
                }
            }
        };
        read_str_list(mods, "autoLoad", out.auto_load_modules);
        read_str_list(mods, "favorites", out.favorite_modules);
        if (yyjson_val* v = yyjson_obj_get(mods, "hideEcom"); yyjson_is_bool(v)) {
            out.hide_ecom_modules = yyjson_get_bool(v);
        }
        if (yyjson_val* v = yyjson_obj_get(mods, "sortByName"); yyjson_is_bool(v)) {
            out.sort_modules_by_name = yyjson_get_bool(v);
        }
        if (yyjson_val* pws = yyjson_obj_get(mods, "passwords"); yyjson_is_obj(pws)) {
            size_t idx = 0, max_n = 0;
            yyjson_val* k = nullptr;
            yyjson_val* v = nullptr;
            yyjson_obj_foreach(pws, idx, max_n, k, v) {
                if (!yyjson_is_str(k) || !yyjson_is_str(v)) continue;
                const std::string key = normalize_ide_module_pref_key(
                    std::string_view(yyjson_get_str(k), yyjson_get_len(k)));
                const std::string pw(yyjson_get_str(v), yyjson_get_len(v));
                if (!key.empty() && !pw.empty()) {
                    out.saved_module_passwords[key] = pw;
                }
            }
        }
    }
    return out;
}

bool save_ide_general_settings(const IdeGeneralSettings& settings,
                               std::string* out_error,
                               const std::string& path_override_utf8) {
    const std::string path_u8 = path_override_utf8.empty() ? resolve_ide_settings_path() : path_override_utf8;
    if (path_u8.empty()) {
        if (out_error) *out_error = "配置文件路径为空";
        return false;
    }
    const fs::path target = utf8_to_fs_path(path_u8);

    auto mdoc = settings_detail::load_or_create_settings_mut_doc(target, out_error);
    if (!mdoc) return false;

    yyjson_mut_val* root = yyjson_mut_doc_get_root(mdoc.get());
    auto ensure_obj = [&](const char* key) -> yyjson_mut_val* {
        yyjson_mut_val* obj = yyjson_mut_obj_get(root, key);
        if (!yyjson_mut_is_obj(obj)) {
            yyjson_mut_obj_remove_key(root, key);
            obj = yyjson_mut_obj_add_obj(mdoc.get(), root, key);
        }
        return obj;
    };

    yyjson_mut_val* ui = ensure_obj("ui");
    if (settings.light_theme_explicit || settings.light_theme ||
        yyjson_mut_obj_get(ui, "lightTheme") != nullptr) {
        settings_detail::put_or_replace_bool(mdoc.get(), ui, "lightTheme", settings.light_theme);
    }
    settings_detail::put_or_replace_bool(mdoc.get(), ui, "onboardingDone", settings.onboarding_done);
    settings_detail::put_or_replace_bool(mdoc.get(), ui, "showSplashScreen", settings.show_splash_screen);
    settings_detail::put_or_replace_bool(mdoc.get(), ui, "showStartWindow", settings.show_start_window);
    {
        yyjson_mut_obj_remove_key(ui, "recentTemplates");
        yyjson_mut_val* rta = yyjson_mut_obj_add_arr(mdoc.get(), ui, "recentTemplates");
        if (rta) {
            size_t kept = 0;
            for (const std::string& key : settings.recent_templates) {
                if (key.empty()) continue;
                yyjson_mut_arr_add_strcpy(mdoc.get(), rta, key.c_str());
                if (++kept >= 8u) break;
            }
        }
    }
    settings_detail::put_or_replace_bool(mdoc.get(), ui, "dslCollapsed", settings.dsl_source_collapsed);
    settings_detail::put_or_replace_str(mdoc.get(), ui, "toolboxViewMode",
                                        settings.toolbox_view_mode == "icon" ? "icon"
                                        : settings.toolbox_view_mode == "tile" ? "tile" : "list");
    settings_detail::put_or_replace_str(mdoc.get(), ui, "treeIconStyle",
                                        settings.tree_icon_style == "phosphor" ? "phosphor" : "classic");
    settings_detail::put_or_replace_real(mdoc.get(), ui, "rightDockWidthShare",
                                         std::clamp(settings.right_dock_share, 0.05, 0.60));
    settings_detail::put_or_replace_str(mdoc.get(), ui, "windowPlacement", settings.window_placement);
    settings_detail::put_or_replace_str(mdoc.get(), ui, "dockLayout", settings.dock_layout);
    settings_detail::put_or_replace_int(mdoc.get(), ui, "hintViewMode", settings.hint_view_mode == 1 ? 1 : 0);
    {
        yyjson_mut_val* ht = yyjson_mut_obj_get(ui, "hintTable");
        if (!yyjson_mut_is_obj(ht)) {
            yyjson_mut_obj_remove_key(ui, "hintTable");
            ht = yyjson_mut_obj_add_obj(mdoc.get(), ui, "hintTable");
        }
        const std::string style = (settings.hint_table_line_style == "dashed" ||
                                   settings.hint_table_line_style == "dotted" ||
                                   settings.hint_table_line_style == "dashdot")
                                      ? settings.hint_table_line_style
                                      : std::string("solid");
        settings_detail::put_or_replace_str(mdoc.get(), ht, "lineStyle", style);
        settings_detail::put_or_replace_str(mdoc.get(), ht, "lineColor", settings.hint_table_line_color);
        settings_detail::put_or_replace_int(mdoc.get(), ht, "lineWidth",
                                            std::clamp<int32_t>(settings.hint_table_line_width, 1, 4));
        settings_detail::put_or_replace_str(mdoc.get(), ht, "fontFamily",
                                            settings.hint_table_font_family.empty()
                                                ? std::string_view(default_ide_hint_table_font_family())
                                                : std::string_view(settings.hint_table_font_family));
        settings_detail::put_or_replace_int(mdoc.get(), ht, "fontSize",
                                            std::clamp<int32_t>(settings.hint_table_font_size, 8, 32));
        settings_detail::put_or_replace_bool(mdoc.get(), ht, "bold", settings.hint_table_font_bold);
        yyjson_mut_val* arr = yyjson_mut_arr(mdoc.get());
        const auto defaults = default_ide_hint_table_colors();
        for (int32_t i = 0; i < kIdeHintRoleCount; ++i) {
            const std::string& c = settings.hint_table_colors[static_cast<size_t>(i)];
            yyjson_mut_arr_add_strcpy(mdoc.get(), arr, c.empty() ? defaults[static_cast<size_t>(i)].c_str() : c.c_str());
        }
        yyjson_mut_obj_remove_key(ht, "colors");
        yyjson_mut_obj_add_val(mdoc.get(), ht, "colors", arr);
    }

    yyjson_mut_val* comp = ensure_obj("compiler");
    settings_detail::put_or_replace_int(mdoc.get(), comp, "entryPreference", settings.entry_preference == 2u ? 2 : 1);
    {
        std::string low = settings.target_arch;
        for (char& ch : low) {
            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        }
        const char* norm_arch = (low == "android-x64" || low == "android-arm64" || low == "android-armv7a") ? low.c_str()
                              : (low == "x64") ? "x64"
                              : (low == "linux-x64" || low == "linux_x64" || low == "linux64" || low == "linux")
                                    ? "linux-x64"
                                    : "x86";
        settings_detail::put_or_replace_str(mdoc.get(), comp, "targetArch", norm_arch);
    }
    settings_detail::put_or_replace_bool(mdoc.get(), comp, "saveBackup", settings.save_backup);
    settings_detail::put_or_replace_bool(mdoc.get(), comp, "saveAuthorInfo", settings.save_author_info);
    settings_detail::put_or_replace_bool(mdoc.get(), comp, "askWriteDeps", settings.ask_write_deps);
    settings_detail::put_or_replace_bool(mdoc.get(), comp, "saveBeforeBuild", settings.save_before_build);
    settings_detail::put_or_replace_bool(mdoc.get(), comp, "autoClearOutputOnDebug", settings.auto_clear_output_on_debug);
    settings_detail::put_or_replace_str(mdoc.get(), comp, "debugOutputFile", settings_detail::trim_copy(settings.debug_output_file));
    settings_detail::put_or_replace_bool(mdoc.get(), comp, "boundsCheck", !settings.fast_array_access);
    settings_detail::put_or_replace_bool(mdoc.get(), comp, "dllStackCheck", settings.dll_stack_check);
    settings_detail::put_or_replace_bool(mdoc.get(), comp, "checkByRef", settings.check_byref);
    settings_detail::put_or_replace_bool(mdoc.get(), comp, "checkDeadLoop", settings.check_dead_loop);
    if (settings.noise_level >= 0) {
        settings_detail::put_or_replace_int(mdoc.get(), comp, "noiseLevel", std::clamp(settings.noise_level, 0, 10));
    }
    settings_detail::put_or_replace_int(mdoc.get(), comp, "manifestMode", std::clamp(settings.manifest_mode, 0, 2));
    settings_detail::put_or_replace_str(mdoc.get(), comp, "manifestPath", settings_detail::trim_copy(settings.custom_manifest_path));
    settings_detail::put_or_replace_bool(mdoc.get(), comp, "runBuildActionsOnDebug", settings.run_build_actions_on_debug);
    auto write_build_actions = [&](const char* key, const std::vector<IdeBuildAction>& list) {
        yyjson_mut_obj_remove_key(comp, key);
        yyjson_mut_val* arr = yyjson_mut_obj_add_arr(mdoc.get(), comp, key);
        for (const auto& act : list) {
            const std::string cmd = settings_detail::trim_copy(act.command);
            if (cmd.empty()) continue;
            yyjson_mut_val* obj = yyjson_mut_arr_add_obj(mdoc.get(), arr);
            const std::string nm = settings_detail::trim_copy(act.name);
            yyjson_mut_obj_add_strncpy(mdoc.get(), obj, "name", nm.data(), nm.size());
            yyjson_mut_obj_add_strncpy(mdoc.get(), obj, "command", cmd.data(), cmd.size());
            yyjson_mut_obj_add_bool(mdoc.get(), obj, "enabled", act.enabled);
            yyjson_mut_obj_add_bool(mdoc.get(), obj, "ignoreFailure", act.ignore_failure);
        }
    };
    if (settings.build_actions_explicit || !settings.pre_build_actions.empty() ||
        yyjson_mut_obj_get(comp, "preBuildActions") != nullptr) {
        write_build_actions("preBuildActions", settings.pre_build_actions);
    }
    if (settings.build_actions_explicit || !settings.post_build_actions.empty() ||
        yyjson_mut_obj_get(comp, "postBuildActions") != nullptr) {
        write_build_actions("postBuildActions", settings.post_build_actions);
    }

    yyjson_mut_val* paths = ensure_obj("paths");
    settings_detail::put_or_replace_str(mdoc.get(), paths, "outputDir", settings_detail::trim_copy(settings.default_output_dir));
    if (!settings.last_open_dir.empty()) {
        settings_detail::put_or_replace_str(mdoc.get(), paths, "lastOpenDir", settings_detail::trim_copy(settings.last_open_dir));
    }
    if (!settings.last_save_dir.empty()) {
        settings_detail::put_or_replace_str(mdoc.get(), paths, "lastSaveDir", settings_detail::trim_copy(settings.last_save_dir));
    }
    if (!settings.module_dirs.empty() || settings.module_dirs_explicit) {
        yyjson_mut_obj_remove_key(paths, "moduleDirs");
        yyjson_mut_val* arr = yyjson_mut_obj_add_arr(mdoc.get(), paths, "moduleDirs");
        for (const auto& raw_dir : settings.module_dirs) {
            const std::string clean = settings_detail::trim_copy(raw_dir);
            if (!clean.empty()) {
                yyjson_mut_arr_add_strcpy(mdoc.get(), arr, clean.c_str());
            }
        }
    }

    yyjson_mut_val* des = ensure_obj("designer");
    settings_detail::put_or_replace_bool(mdoc.get(), des, "showGrid", settings.show_design_grid);
    settings_detail::put_or_replace_int(mdoc.get(), des, "gridWidth", std::clamp(settings.grid_width, 2, 64));
    settings_detail::put_or_replace_int(mdoc.get(), des, "gridHeight", std::clamp(settings.grid_height, 2, 64));
    settings_detail::put_or_replace_bool(mdoc.get(), des, "snapToGrid", settings.snap_to_grid);
    settings_detail::put_or_replace_bool(mdoc.get(), des, "nonVisualTray", settings.nonvisual_component_tray);

    yyjson_mut_val* ed = ensure_obj("editor");
    settings_detail::put_or_replace_int(mdoc.get(), ed, "autoSaveMinutes", std::clamp(settings.auto_save_minutes, 0, 120));
    settings_detail::put_or_replace_int(mdoc.get(), ed, "undoMemoryKb", std::clamp(settings.undo_memory_kb, 0, 65536));
    settings_detail::put_or_replace_int(mdoc.get(), ed, "imeMode", std::clamp(settings.ime_mode, 0, 2));
    settings_detail::put_or_replace_bool(mdoc.get(), ed, "autoClosePairs", settings.auto_close_pairs);
    settings_detail::put_or_replace_bool(mdoc.get(), ed, "autoComplete", settings.auto_complete);
    settings_detail::put_or_replace_bool(mdoc.get(), ed, "autoFormat", settings.auto_format);
    settings_detail::put_or_replace_bool(mdoc.get(), ed, "declInsertWithDefaults", settings.decl_insert_with_defaults);
    settings_detail::put_or_replace_bool(mdoc.get(), ed, "autoInferVarType", settings.auto_infer_var_type);
    settings_detail::put_or_replace_bool(mdoc.get(), ed, "smartVarAutoCreateSilent", settings.smart_var_auto_create_silent);
    settings_detail::put_or_replace_bool(mdoc.get(), ed, "precompilePromptNewVar", settings.precompile_prompt_new_var);
    settings_detail::put_or_replace_bool(mdoc.get(), ed, "smartVarPrefixRouting", settings.smart_var_prefix_routing);
    settings_detail::put_or_replace_str(mdoc.get(), ed, "smartVarGlobalPrefixes", settings_detail::trim_copy(settings.smart_var_global_prefixes));
    settings_detail::put_or_replace_str(mdoc.get(), ed, "smartVarAsmPrefixes", settings_detail::trim_copy(settings.smart_var_asm_prefixes));
    settings_detail::put_or_replace_bool(mdoc.get(), ed, "smartVarStripPrefix", settings.smart_var_strip_prefix);
    settings_detail::put_or_replace_bool(mdoc.get(), ed, "autoBackupEnabled", settings.auto_backup_enabled);
    settings_detail::put_or_replace_int(mdoc.get(), ed, "autoBackupKeepCount", std::clamp(settings.auto_backup_keep_count, 1, 100));
    settings_detail::put_or_replace_bool(mdoc.get(), ed, "autoBackupOnBuild", settings.auto_backup_on_build);
    settings_detail::put_or_replace_bool(mdoc.get(), ed, "autoFillParamPlaceholders", settings.auto_fill_param_placeholders);
    settings_detail::put_or_replace_bool(mdoc.get(), ed, "mouseGesturesEnabled", settings.mouse_gestures_enabled);

    if (settings.modules_settings_explicit ||
        !settings.auto_load_modules.empty() ||
        !settings.favorite_modules.empty() ||
        !settings.saved_module_passwords.empty() ||
        settings.hide_ecom_modules ||
        settings.sort_modules_by_name ||
        yyjson_mut_obj_get(root, "modules") != nullptr) {
        yyjson_mut_val* mods = ensure_obj("modules");
        auto write_str_list = [&](const char* key, const std::vector<std::string>& src) {
            yyjson_mut_obj_remove_key(mods, key);
            yyjson_mut_val* arr = yyjson_mut_obj_add_arr(mdoc.get(), mods, key);
            std::vector<std::string> seen;
            for (const auto& item : src) {
                const std::string clean = settings_detail::trim_copy(item);
                if (clean.empty()) continue;
                const std::string k = normalize_ide_module_pref_key(clean);
                if (std::find(seen.begin(), seen.end(), k) == seen.end()) {
                    seen.push_back(k);
                    yyjson_mut_arr_add_strcpy(mdoc.get(), arr, clean.c_str());
                }
            }
        };
        write_str_list("autoLoad", settings.auto_load_modules);
        write_str_list("favorites", settings.favorite_modules);
        settings_detail::put_or_replace_bool(mdoc.get(), mods, "hideEcom", settings.hide_ecom_modules);
        settings_detail::put_or_replace_bool(mdoc.get(), mods, "sortByName", settings.sort_modules_by_name);
        yyjson_mut_obj_remove_key(mods, "passwords");
        yyjson_mut_val* pws = yyjson_mut_obj_add_obj(mdoc.get(), mods, "passwords");
        std::vector<std::pair<std::string, std::string>> sorted_pws(
            settings.saved_module_passwords.begin(), settings.saved_module_passwords.end());
        std::sort(sorted_pws.begin(), sorted_pws.end(),
                  [](const auto& a, const auto& b) { return a.first < b.first; });
        for (const auto& [k, v] : sorted_pws) {
            const std::string nk = normalize_ide_module_pref_key(k);
            if (!nk.empty() && !v.empty()) {
                yyjson_mut_obj_add_strcpy(mdoc.get(), pws, nk.c_str(), v.c_str());
            }
        }
    }

    return settings_detail::write_mut_doc_atomic(mdoc.get(), target, "序列化 settings.json 失败", out_error);
}

bool resolve_startup_light_theme(const IdeGeneralSettings& general,
                                 const IdeEditorSettings& editor,
                                 bool cli_start_light) noexcept {
    if (cli_start_light) return true;
    if (const auto* prof = editor.active_profile()) {
        return prof->base == "classic_light";
    }
    if (general.light_theme_explicit) return general.light_theme;
    if (editor.color_scheme == "classic_light") return true;
    return general.light_theme;
}

std::vector<std::string> load_ide_recent_files(const std::string& path_override_utf8) {
    std::vector<std::string> raw_list;
    const std::string path_u8 = path_override_utf8.empty() ? resolve_ide_settings_path() : path_override_utf8;
    const fs::path p = utf8_to_fs_path(path_u8);
    auto doc = settings_detail::read_json_doc_allow_comments(p);
    if (!doc) return raw_list;
    yyjson_val* root = yyjson_doc_get_root(doc.get());
    if (!yyjson_is_obj(root)) return raw_list;

    yyjson_val* ui = yyjson_obj_get(root, "ui");
    if (!yyjson_is_obj(ui)) return raw_list;
    yyjson_val* arr = yyjson_obj_get(ui, "recentFiles");
    if (!yyjson_is_arr(arr)) return raw_list;

    size_t idx = 0, max = 0;
    yyjson_val* val = nullptr;
    yyjson_arr_foreach(arr, idx, max, val) {
        if (!yyjson_is_str(val)) continue;
        raw_list.emplace_back(yyjson_get_str(val), yyjson_get_len(val));
    }
    return dedup_recent_files(raw_list);
}

bool save_ide_recent_files(const std::vector<std::string>& files,
                           std::string* out_error,
                           const std::string& path_override_utf8) {
    const std::string path_u8 = path_override_utf8.empty() ? resolve_ide_settings_path() : path_override_utf8;
    if (path_u8.empty()) {
        if (out_error) *out_error = "配置文件路径为空";
        return false;
    }
    const fs::path target = utf8_to_fs_path(path_u8);
    const std::vector<std::string> cleaned = dedup_recent_files(files);

    auto mdoc = settings_detail::load_or_create_settings_mut_doc(target, out_error);
    if (!mdoc) return false;

    yyjson_mut_val* root = yyjson_mut_doc_get_root(mdoc.get());
    yyjson_mut_val* ui = yyjson_mut_obj_get(root, "ui");
    if (!yyjson_mut_is_obj(ui)) {
        yyjson_mut_obj_remove_key(root, "ui");
        ui = yyjson_mut_obj_add_obj(mdoc.get(), root, "ui");
    }
    yyjson_mut_obj_remove_key(ui, "recentFiles");
    yyjson_mut_val* arr = yyjson_mut_obj_add_arr(mdoc.get(), ui, "recentFiles");
    for (const auto& entry : cleaned) {
        yyjson_mut_arr_add_strncpy(mdoc.get(), arr, entry.data(), entry.size());
    }

    return settings_detail::write_mut_doc_atomic(mdoc.get(), target, "序列化 settings.json 失败", out_error);
}

std::vector<std::string> record_ide_recent_file(const std::string& file_path_utf8,
                                                size_t max_entries,
                                                const std::string& path_override_utf8) {
    std::vector<std::string> list = load_ide_recent_files(path_override_utf8);
    const std::string trimmed = settings_detail::trim_copy(file_path_utf8);
    if (!trimmed.empty()) {
        const std::string key = recent_file_dedup_key(trimmed);
        list.erase(std::remove_if(list.begin(), list.end(),
                                  [&](const std::string& existing) {
                                      return recent_file_dedup_key(existing) == key;
                                  }),
                   list.end());
        list.insert(list.begin(), trimmed);
    }
    if (list.size() > max_entries) {
        list.resize(max_entries);
    }
    (void)save_ide_recent_files(list, nullptr, path_override_utf8);
    return list;
}

void record_ide_recent_template(IdeGeneralSettings& settings,
                                std::string_view template_key,
                                size_t max_entries) {
    const std::string key = settings_detail::trim_copy(template_key);
    if (key.empty()) return;
    auto& list = settings.recent_templates;
    list.erase(std::remove(list.begin(), list.end(), key), list.end());
    list.insert(list.begin(), key);
    if (list.size() > max_entries) {
        list.resize(max_entries);
    }
}

} // namespace easycore_ide::core
