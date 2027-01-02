#include "ide_support_libs_internal.hpp"

#include "ide_core/ide_lib_discovery.hpp"
#include "ide_core/ide_libmeta_adapter.hpp"
#include "ide_core/ide_window_types.hpp"

#include <algorithm>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace easycore_ide {

// Load a single provider without reapplying the user's library configuration.
// Project slots are part of the saved bytecode and must never be renumbered.
bool ensure_project_ui_provider(IdeApp& app, std::string_view provider, std::string& error) {
    error.clear();
    if (provider.empty()) return true;
    const auto fail = [&](std::string why) {
        error = std::move(why);
        return false;
    };
    if (app.safe_view_only) {
        return fail("安全查看模式下禁止自动加载界面支持库或修改工程依赖，请先信任工程。");
    }
    if (provider != "algui" && provider != "win32") return fail("未知的界面库。");
    auto& doc = app.project_doc;
    auto& libs = doc.raw.program.libraries;
    auto& host = app.fne_host;
    using edk::runtime::CoreKind;
    const auto runtime = edk::runtime::from_guid(host.core().guid);
    if (is_debug_readonly(app) || !doc.loaded || !doc.raw.hasProgram || !host.core_loaded() || libs.empty() ||
        runtime != CoreKind::Ert || edk::runtime::from_guid(libs[0].guid) != runtime)
        return fail("无法为当前工程绑定界面库，请检查核心运行时。");
    const std::string stem(provider);
    const auto guid = provider == "algui" ? edk::abi::kAlGuiLibraryGuid : edk::abi::kWin32LibraryGuid;
    size_t target = libs.size();
    for (size_t i = 1; i < libs.size(); ++i) {
        const bool matches = edk::runtime::same_id(libs[i].guid, guid);
        if (!matches && lib_stem_lower(libs[i].file) != provider) continue;
        if (!matches || target != libs.size()) return fail("工程界面库标识不匹配或重复：" + stem);
        target = i;
    }
    if (target >= 0xfffeu) return fail("工程支持库数量超出上限。");
    const auto slot = static_cast<uint16_t>(target);
    const auto* active = app.sdk_meta.find_library_info(slot);
    if (active && !edk::runtime::same_id(active->guid, guid))
        return fail("工程界面库槽位已被占用：" + stem);
    if (active && target < libs.size()) return true;

    auto& cs_map = support_libs_detail::slot_meta_charset_map(app);
    if (!active) {
        const auto index = host.find_scanned_index(stem, guid);
        if (index == std::string::npos) return fail("当前工程需要 " + stem + ".fne，请检查支持库目录。");
        const auto& entry = host.scanned_libraries()[index];
        std::string hash;
        const auto trust = library_trust_status(app, entry, &hash);
        if (!core::is_lib_trust_allowed(trust)) {
            return fail(trust == core::LibTrustStatus::UntrustedModified
                ? ("安全策略：界面支持库哈希与官方清单不一致，拒绝自动载入：" + stem)
                : ("安全策略：未信任的界面支持库，请先确认信任后再载入：" + stem));
        }
        if (entry.loaded_slot != 0xffffu && entry.loaded_slot != slot)
            return fail("当前界面库已在其他槽位加载：" + stem);
        if (!host.load_authorized_library_slot(index, slot, hash, error)) return false;
        if (!edk::runtime::same_id(host.scanned_libraries()[index].guid, guid) ||
            !host.populate_library_metadata(slot, app.sdk_meta, doc.raw.Charset()) ||
            !(active = app.sdk_meta.find_library_info(slot))) {
            host.unload_library_slot(slot);
            app.sdk_meta.remove_library_metadata(slot);
            cs_map.erase(slot);
            return fail("界面库标识不匹配或元数据不可用：" + stem);
        }
        cs_map[slot] = doc.raw.Charset();
    }
    if (target == libs.size()) {
        auto& dep = libs.emplace_back();
        dep.file = stem;
        dep.guid = active->guid;
        dep.name = active->name;
        dep.major = active->major_ver;
        dep.minor = active->minor_ver;
        core::sync_library_requirements(doc.raw);
        doc.dirty = true;
    }
    return true;
}

bool apply_support_library_selection(IdeApp& app, const std::vector<std::string>& selected_stems,
                                     bool persist_settings, bool sync_project,
                                     std::string* out_summary, bool persist_cache) {
    if (is_debug_readonly(app)) return false;
    auto reject = [&](const std::string& message) {
        if (out_summary) *out_summary = message;
        return false;
    };
    if (!app.fne_host.core_loaded()) return reject("请先加载工程所需的核心运行时。");
    const std::string active_core = app.fne_host.core_stem();
    const auto required = app.project_doc.loaded
        ? core::required_ui_provider(app.project_doc.raw) : std::string_view{};
    std::set<std::string> want_set;
    std::vector<std::string> ordered_stems;
    want_set.insert(active_core);
    ordered_stems.push_back(active_core);
    // A dormant Win32 form retains its provider even on a host that cannot load it.
    const bool dormant_form = required == "win32" && active_project_target_os(app) != edk::abi::OsFlag::Windows;
    if (dormant_form) {
        for (const auto& lib : app.project_doc.raw.program.libraries)
            if (edk::runtime::same_id(lib.guid, edk::abi::kWin32LibraryGuid))
                want_set.insert(lib_stem_lower(lib.file));
    }
    bool any_lib_changed = false;
    const size_t active_before_ui_provider = app.fne_host.active_libraries().size();
    if (!required.empty() && !dormant_form) {
        std::string error;
        if (!ensure_project_ui_provider(app, required, error)) return reject(error);
        if (app.fne_host.active_libraries().size() != active_before_ui_provider) {
            any_lib_changed = true;
        }
        want_set.emplace(required);
        ordered_stems.emplace_back(required);
    }
    for (const auto& raw : selected_stems) {
        const std::string stem = lib_stem_lower(raw);
        if (stem.empty() || core::is_core_lib_stem(stem)) continue;
        if (want_set.insert(stem).second) {
            ordered_stems.push_back(stem);
        }
    }

    const eobjparse::text::Charset proj_cs =
        app.project_doc.loaded ? app.project_doc.raw.Charset() : eobjparse::text::Charset::Gbk;

    int loaded_ok = app.fne_host.core_loaded() ? 1 : 0;
    int load_fail = 0;
    bool cache_dirty = false;
    std::string loaded_names = active_core;
    std::string first_error;
    auto& cs_map = support_libs_detail::slot_meta_charset_map(app);

    {
        auto sdk_batch = app.sdk_meta.scoped_batch();

        // Preserve all retained slots, including the mandatory window provider.
        std::unordered_map<std::string, uint16_t> kept_slot_by_stem;
        std::set<uint16_t> used_slots;
        used_slots.insert(0u);
        for (const auto& [slot, summary] : app.fne_host.active_libraries()) {
            if (slot == 0u) continue;
            const std::string stem = lib_stem_lower(summary.file_name);
            bool shadowed_or_moved = false;
            if (want_set.count(stem) > 0) {
                const size_t sidx = app.fne_host.find_scanned_index(stem);
                if (sidx != static_cast<size_t>(-1)) {
                    const auto& sc = app.fne_host.scanned_libraries()[sidx];
                    if (summary.from_project_dir && !sc.from_project_dir) {
                        shadowed_or_moved = true;
                    } else if (!sc.path_utf8.empty() && !summary.path_utf8.empty() &&
                               !core::are_same_fs_path(sc.path_utf8, summary.path_utf8)) {
                        shadowed_or_moved = true;
                    }
                }
            }
            if (want_set.count(stem) == 0 || shadowed_or_moved) {
                app.fne_host.unload_library_slot(slot);
                app.sdk_meta.remove_library_metadata(slot);
                cs_map.erase(slot);
                any_lib_changed = true;
            } else {
                kept_slot_by_stem[stem] = slot;
                used_slots.insert(slot);
            }
        }

        // 已有工程时复用 libraries[] 既有槽位，不重排索引
        std::unordered_map<std::string, uint16_t> proj_slot_by_stem;
        if (app.project_doc.loaded) {
            auto& libs = app.project_doc.raw.program.libraries;
            for (size_t i = 1; i < libs.size(); ++i) {
                const std::string stem = lib_stem_lower(libs[i].file);
                if (!stem.empty()) {
                    proj_slot_by_stem[stem] = static_cast<uint16_t>(i);
                    used_slots.insert(static_cast<uint16_t>(i));
                }
            }
        }

        auto alloc_next_slot = [&]() -> uint16_t {
            if (app.project_doc.loaded && sync_project) {
                const uint16_t next_idx = static_cast<uint16_t>(
                    std::max<size_t>(1u, app.project_doc.raw.program.libraries.size()));
                uint16_t s = next_idx;
                while (used_slots.count(s) > 0 && s < 0xFFFEu) ++s;
                used_slots.insert(s);
                return s;
            }
            uint16_t s = 1u;
            while (used_slots.count(s) > 0 && s < 0xFFFEu) ++s;
            used_slots.insert(s);
            return s;
        };

        for (const auto& stem : ordered_stems) {
            if (core::is_core_lib_stem(stem)) continue;
            if (kept_slot_by_stem.count(stem) > 0) {
                ++loaded_ok;
                loaded_names += ", " + stem;
                continue;
            }
            const size_t sidx = app.fne_host.find_scanned_index(stem);
            if (sidx == static_cast<size_t>(-1)) {
                ++load_fail;
                if (first_error.empty()) first_error = "未找到支持库文件: " + stem;
                continue;
            }
            const auto& scanned_entry = app.fne_host.scanned_libraries()[sidx];
            std::string sha;
            const auto trust = library_trust_status(app, scanned_entry, &sha);
            if (!core::is_lib_trust_allowed(trust)) {
                ++load_fail;
                const std::string err = (trust == core::LibTrustStatus::UntrustedModified)
                    ? "安全策略：该支持库哈希与官方发行清单不一致，请先确认信任后再载入"
                    : "安全策略：未信任的支持库，请先确认信任后再载入";
                if (first_error.empty()) first_error = stem + ": " + err;
                log_out(app, ALG_CONSOLE_WARN, "载入第三方支持库被拦截 [" + stem + "]: " + err);
                continue;
            }
            uint16_t slot = 0;
            const auto pit = proj_slot_by_stem.find(stem);
            if (pit != proj_slot_by_stem.end()) {
                slot = pit->second;
            } else {
                slot = alloc_next_slot();
            }
            std::string err;
            if (app.fne_host.load_authorized_library_slot(sidx, slot, sha, err)) {
                const auto& updated = app.fne_host.scanned_libraries()[sidx];
                if (!app.fne_host.populate_library_metadata(slot, app.sdk_meta, proj_cs)) {
                    app.fne_host.unload_library_slot(slot);
                    app.sdk_meta.remove_library_metadata(slot);
                    cs_map.erase(slot);
                    err = "支持库元数据不可用：" + stem;
                    ++load_fail;
                    if (first_error.empty()) first_error = err;
                    continue;
                }
                cs_map[slot] = proj_cs;
                any_lib_changed = true;
                if (!updated.sha256.empty()) {
                    const auto cit = app.lib_meta_cache.find(updated.sha256);
                    const bool was_trusted = (cit != app.lib_meta_cache.end() && cit->second.trusted);
                    app.lib_meta_cache[updated.sha256] = make_lib_cache_entry(updated, was_trusted);
                    cache_dirty = true;
                }
                if (sync_project && app.project_doc.loaded) {
                    auto& libs = app.project_doc.raw.program.libraries;
                    if (libs.empty()) {
                        eobjparse::sections::LibraryDescriptor l0;
                        l0.file = active_core;
                        l0.guid = app.fne_host.core().guid;
                        l0.name = app.fne_host.core().name.empty() ? "系统核心支持库" : app.fne_host.core().name;
                        l0.major = app.fne_host.core().major_ver;
                        l0.minor = app.fne_host.core().minor_ver > 0 ? app.fne_host.core().minor_ver : 9;
                        libs.push_back(std::move(l0));
                    }
                    if (libs.size() <= slot) libs.resize(static_cast<size_t>(slot) + 1u);
                    auto& dst = libs[slot];
                    dst.file = stem;
                    dst.guid = updated.guid;
                    dst.name = updated.name.empty() ? stem : updated.name;
                    dst.major = updated.major_ver;
                    dst.minor = updated.minor_ver;
                    app.project_doc.dirty = true;
                }
                ++loaded_ok;
                loaded_names += ", " + stem;
            } else {
                ++load_fail;
                if (first_error.empty()) first_error = stem + ": " + err;
                log_out(app, ALG_CONSOLE_WARN, "载入第三方支持库失败 [" + stem + "]: " + err);
            }
        }
    }

    // 同步工程时仅裁剪尾部已取消勾选的槽位，不移动中间索引
    if (sync_project && app.project_doc.loaded) {
        auto& libs = app.project_doc.raw.program.libraries;
        while (libs.size() > 1) {
            const std::string back_stem = lib_stem_lower(libs.back().file);
            if (want_set.count(back_stem) > 0) break;
            libs.pop_back();
            app.project_doc.dirty = true;
        }
        auto& prog = app.project_doc.raw.program;
        if (prog.libraryRequirements.size() != prog.libraries.size() ||
            prog.libMinCmdCountsRaw.size() != prog.libraries.size() * 4u) {
            prog.libraryRequirements.resize(prog.libraries.size());
            const auto blobs = eobjparse::sections::EncodeLibraryRequirements(prog.libraryRequirements);
            prog.libMinCmdCountsRaw   = blobs.commandCounts;
            prog.libMinTypeCountsRaw  = blobs.typeCounts;
            prog.libMinConstCountsRaw = blobs.constantCounts;
            prog.libraryRequirementsValid = true;
        }
    }

    if (cache_dirty && persist_cache) {
        (void)core::save_ide_lib_meta_cache(app.lib_meta_cache);
    }
    if (persist_settings) {
        std::vector<std::string> global_defaults;
        global_defaults.reserve(ordered_stems.size());
        for (const auto& st_name : ordered_stems) {
            // A project's mandatory window provider or project-directory fallback library is not a global default.
            if (!required.empty() && st_name == required) continue;
            const size_t sidx = app.fne_host.find_scanned_index(st_name);
            if (sidx != static_cast<size_t>(-1) &&
                app.fne_host.scanned_libraries()[sidx].from_project_dir) {
                continue;
            }
            global_defaults.push_back(st_name);
        }
        app.support_lib_settings.default_enabled = std::move(global_defaults);
        (void)core::save_ide_support_lib_settings(app.support_lib_settings);
    }

    if (any_lib_changed || persist_settings || sync_project || app.lib_model.nodes.empty()) {
        populate_library_tree(app);
        rebuild_toolbox(app);
        refresh_all_code_editor_syntax_words(app);
        rebuild_insert_menu(app);
        rebuild_tools_menu(app);
        if (!app.fne_host.live_units().empty()) {
            if (app.selected_live_unit >= app.fne_host.live_units().size()) {
                app.selected_live_unit = 0;
            }
            refresh_prop_target_combo(app, app.selected_live_unit);
            refresh_designer_frame(app);
        }
        sync_status_and_title(app);
    }

    if (out_summary) {
        std::string s = "支持库配置已应用：当前实载 " + std::to_string(loaded_ok) + " 个 (" + loaded_names + ")";
        if (load_fail > 0) {
            s += "，失败 " + std::to_string(load_fail) + " 个";
            if (!first_error.empty()) s += " (" + first_error + ")";
        }
        *out_summary = std::move(s);
    }
    return load_fail == 0;
}

void load_project_libraries_for_raw(IdeApp& app, const eobjparse::Project& raw, bool trusted,
                                    std::vector<MissingLibIssue>* out_missing) {
    if (out_missing) out_missing->clear();
    support_libs_detail::sync_design_property_visibility(app);
    const auto want_ui = win32_design_inactive(app)
        ? edk::runtime::UiKind::None
        : core::project_ui_kind(raw.systemInfo.target);
    auto& cs_map = support_libs_detail::slot_meta_charset_map(app);
    if (!trusted || !app.fne_host.core_loaded()) {
        {
            auto sdk_batch = app.sdk_meta.scoped_batch();
            app.sdk_meta.set_ui_kind(want_ui);
            app.fne_host.unload_all_extra_libraries();
            app.sdk_meta.clear_extra_libraries();
            cs_map.clear();
        }
        rebuild_toolbox(app);
        refresh_all_code_editor_syntax_words(app);
        rebuild_insert_menu(app);
        rebuild_tools_menu(app);
        return;
    }

    const auto& libs = raw.program.libraries;
    const auto proj_cs = raw.Charset();
    bool cache_dirty = false;
    int loaded_extra = 0;

    {
        auto sdk_batch = app.sdk_meta.scoped_batch();
        app.sdk_meta.set_ui_kind(want_ui);

        // 保留已实载且槽位与文件路径完全匹配且仍可信的支持库，避免每次打开工程把 win32/iext 等全卸载重做 IPC
        const auto prev_active = app.fne_host.active_libraries();
        std::unordered_set<uint16_t> keep_slots;
        for (size_t slot = 1; slot < libs.size(); ++slot) {
            const auto& lib = libs[slot];
            const size_t sidx = app.fne_host.find_scanned_index(lib.file, lib.guid);
            if (sidx == static_cast<size_t>(-1)) continue;
            const auto& sc = app.fne_host.scanned_libraries()[sidx];
            if (!sc.loaded || sc.loaded_slot != static_cast<uint16_t>(slot)) continue;
            if (!core::is_lib_trust_allowed(library_trust_status(app, sc))) continue;
            const auto ait = std::find_if(
                prev_active.begin(), prev_active.end(),
                [want_slot = static_cast<uint16_t>(slot)](const auto& p) { return p.first == want_slot; });
            if (ait != prev_active.end() &&
                support_libs_detail::paths_same_lib(ait->second.path_utf8, sc.path_utf8)) {
                keep_slots.insert(static_cast<uint16_t>(slot));
            }
        }
        for (const auto& [slot, summary] : prev_active) {
            if (slot == 0u || keep_slots.count(slot) > 0u) continue;
            app.fne_host.unload_library_slot(slot);
            app.sdk_meta.remove_library_metadata(slot);
            cs_map.erase(slot);
        }
        std::vector<uint16_t> stale_meta_slots;
        for (const auto& [slot, info] : app.sdk_meta.library_infos()) {
            if (slot >= 1u && keep_slots.count(slot) == 0u) {
                stale_meta_slots.push_back(slot);
            }
        }
        for (uint16_t slot : stale_meta_slots) {
            app.sdk_meta.remove_library_metadata(slot);
            cs_map.erase(slot);
        }

        for (size_t slot = 1; slot < libs.size(); ++slot) {
            const uint16_t slot16 = static_cast<uint16_t>(slot);
            if (keep_slots.count(slot16) > 0u) {
                const auto cs_it = cs_map.find(slot16);
                const bool meta_fresh = app.sdk_meta.has_live_lib_info(slot16) &&
                                        cs_it != cs_map.end() && cs_it->second == proj_cs;
                if (!meta_fresh) {
                    (void)app.fne_host.populate_library_metadata(slot16, app.sdk_meta, proj_cs);
                    cs_map[slot16] = proj_cs;
                }
                ++loaded_extra;
                continue;
            }
            const auto& lib = libs[slot];
            const size_t sidx = app.fne_host.find_scanned_index(lib.file, lib.guid);
            if (sidx == static_cast<size_t>(-1)) {
                // 离线 lib.meta.json 回退：无需本地 .fne 二进制即可注入跨平台支持库元数据（零 DLL 执行）
                const easy_libmeta::LibraryMeta* offline_meta = nullptr;
                if (!lib.guid.empty()) {
                    offline_meta = app.meta_catalog.find_by_guid(lib.guid, lib.file);
                }
                if (!offline_meta && !lib.file.empty()) {
                    offline_meta = app.meta_catalog.find_by_stem(lib.file);
                }
                if (offline_meta) {
                    core::inject_library_meta_into_sdk(
                        app.sdk_meta, slot16, *offline_meta, proj_cs, "x64");
                    log_out(app, ALG_CONSOLE_INFO,
                            "已离线加载支持库元数据 (lib.meta.json) [槽" + std::to_string(slot) + "]: " +
                                (offline_meta->name.empty() ? offline_meta->file_stem : offline_meta->name));
                    continue;
                }
                if (eobjparse::sections::IsMobileNativeTarget(raw.systemInfo.target) &&
                    (support_libs_detail::is_mobile_virtual_lib_stem(lib.file) ||
                     support_libs_detail::is_mobile_virtual_lib_stem(lib.name))) {
                    continue;
                }
                const std::string fname = lib.file.empty()
                    ? std::string{}
                    : (lib.file.find('.') != std::string::npos ? lib.file : (lib.file + ".fne"));
                log_out(app, ALG_CONSOLE_ERROR,
                        "工程引用支持库未在本地 lib/ 或工程目录中找到 [槽" + std::to_string(slot) + "]: " +
                            (lib.name.empty() ? fname : (lib.name + " (" + fname + ")")));
                if (out_missing) {
                    out_missing->push_back(MissingLibIssue{
                        slot, lib.name, fname, lib.guid, lib.major, lib.minor,
                        "本地 lib/ 或工程目录中未找到该支持库文件"});
                }
                continue;
            }
            const auto& sc = app.fne_host.scanned_libraries()[sidx];
            std::string sha;
            const auto trust = library_trust_status(app, sc, &sha);
            if (!core::is_lib_trust_allowed(trust)) {
                // 未信任的原生支持库（工程目录携带或哈希与官方清单不符）：优先尝试离线只读 lib.meta.json（零 DLL 执行）
                const easy_libmeta::LibraryMeta* offline_meta = nullptr;
                if (!lib.guid.empty()) offline_meta = app.meta_catalog.find_by_guid(lib.guid, lib.file);
                if (!offline_meta && !lib.file.empty()) offline_meta = app.meta_catalog.find_by_stem(lib.file);
                if (offline_meta) {
                    core::inject_library_meta_into_sdk(app.sdk_meta, slot16, *offline_meta, proj_cs, "x64");
                    log_out(app, ALG_CONSOLE_WARN,
                            "安全策略：未加载未信任支持库 [" + sc.file_name + "]，已改用离线元数据 (lib.meta.json)");
                    continue;
                }
                const char* why = (trust == core::LibTrustStatus::UntrustedModified)
                    ? "支持库哈希与官方发行清单不一致，尚未确认信任"
                    : "未信任的第三方支持库，尚未确认信任";
                log_out(app, ALG_CONSOLE_WARN,
                        "安全策略：未自动加载支持库 [槽" + std::to_string(slot) + "]: " +
                            sc.file_name + " (" + sc.path_utf8 + ") — " + why);
                if (out_missing) {
                    out_missing->push_back(MissingLibIssue{
                        slot, lib.name.empty() ? sc.name : lib.name, sc.file_name,
                        lib.guid.empty() ? sc.guid : lib.guid, lib.major, lib.minor, why});
                }
                continue;
            }
            std::string err;
            if (app.fne_host.load_authorized_library_slot(sidx, slot16, sha, err)) {
                (void)app.fne_host.populate_library_metadata(slot16, app.sdk_meta, proj_cs);
                cs_map[slot16] = proj_cs;
                const auto& updated = app.fne_host.scanned_libraries()[sidx];
                if (updated.from_project_dir) {
                    log_out(app, ALG_CONSOLE_INFO,
                            "已按已信任 SHA-256 从工程目录载入支持库 [槽" + std::to_string(slot) + "]: " +
                                updated.file_name + " (" + updated.path_utf8 + ")");
                }
                if (!updated.sha256.empty()) {
                    const auto cit = app.lib_meta_cache.find(updated.sha256);
                    const bool was_trusted = (cit != app.lib_meta_cache.end() && cit->second.trusted);
                    app.lib_meta_cache[updated.sha256] = make_lib_cache_entry(updated, was_trusted);
                    cache_dirty = true;
                }
                ++loaded_extra;
            } else {
                log_out(app, ALG_CONSOLE_ERROR,
                        "工程引用支持库载入失败 [" + sc.file_name + "]: " + err);
                if (out_missing) {
                    out_missing->push_back(MissingLibIssue{
                        slot, lib.name.empty() ? sc.name : lib.name, sc.file_name,
                        lib.guid.empty() ? sc.guid : lib.guid, lib.major, lib.minor,
                        err.empty() ? std::string("支持库动态载入失败") : err});
                }
            }
        }
    }
    if (cache_dirty) {
        (void)core::save_ide_lib_meta_cache(app.lib_meta_cache);
    }
    if (loaded_extra > 0) {
        const uint8_t bits = app.fne_host.bridge_bitness();
        log_out(app, ALG_CONSOLE_INFO,
                "已在 " + (bits ? (std::to_string(bits) + " 位") : std::string("独立")) +
                    "沙盒按工程槽位自动载入 " + std::to_string(loaded_extra) + " 个已信任扩展支持库");
    }
    rebuild_toolbox(app);
    refresh_all_code_editor_syntax_words(app);
    rebuild_insert_menu(app);
    rebuild_tools_menu(app);
}

void load_trusted_project_libraries(IdeApp& app, bool trusted,
                                    std::vector<MissingLibIssue>* out_missing) {
    load_project_libraries_for_raw(app, app.project_doc.raw, trusted && app.project_doc.loaded, out_missing);
}

void load_startup_trusted_default_libraries(IdeApp& app) {
    if (app.has_loaded_project) return;
    if (!app.fne_host.core_loaded() || app.support_lib_settings.default_enabled.size() <= 1) return;
    std::vector<std::string> trusted_stems;
    trusted_stems.push_back(app.fne_host.core_stem());
    for (const auto& raw : app.support_lib_settings.default_enabled) {
        const std::string stem = lib_stem_lower(raw);
        if (stem.empty() || core::is_core_lib_stem(stem)) continue;
        const size_t sidx = app.fne_host.find_scanned_index(stem);
        if (sidx == static_cast<size_t>(-1)) continue;
        auto& sc = app.fne_host.scanned_libraries_mut()[sidx];
        if (sc.is_com || sc.from_project_dir) continue;
        std::string sha;
        const auto trust = library_trust_status(app, sc, &sha);
        if (!sha.empty() && sc.sha256.empty()) sc.sha256 = sha;
        if (core::is_lib_trust_allowed(trust)) {
            trusted_stems.push_back(stem);
        }
    }
    if (trusted_stems.size() > 1) {
        std::string summary;
        (void)apply_support_library_selection(
            app, trusted_stems, /*persist_settings=*/false, /*sync_project=*/false, &summary, /*persist_cache=*/false);
        if (!summary.empty()) {
            log_out(app, ALG_CONSOLE_INFO, "已恢复上次启用的已信任支持库 — " + summary);
        }
    }
}

} // namespace easycore_ide
