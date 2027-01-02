#include "ide_support_libs_internal.hpp"

#include "ide_universal_designer.hpp"
#include "ide_core/ide_lib_discovery.hpp"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <unordered_set>

namespace easycore_ide {

namespace support_libs_detail {

namespace {

std::unordered_map<const IdeApp*, std::unordered_map<uint16_t, eobjparse::text::Charset>> g_slot_meta_charset;

} // namespace

bool paths_same_lib(const std::string& a, const std::string& b) {
#ifdef _WIN32
    return _stricmp(a.c_str(), b.c_str()) == 0;
#else
    return a == b;
#endif
}

bool is_mobile_virtual_lib_stem(std::string_view file_or_stem) {
    while (!file_or_stem.empty() && static_cast<unsigned char>(file_or_stem.front()) <= 0x20u) {
        file_or_stem.remove_prefix(1);
    }
    while (!file_or_stem.empty() && static_cast<unsigned char>(file_or_stem.back()) <= 0x20u) {
        file_or_stem.remove_suffix(1);
    }
    if (const size_t slash = file_or_stem.find_last_of("/\\"); slash != std::string_view::npos) {
        file_or_stem.remove_prefix(slash + 1);
    }
    std::string stem = lib_stem_lower(file_or_stem);
    if (const size_t dot = stem.find('.'); dot != std::string::npos) {
        stem.resize(dot);
    }
    return stem == "mobile_core" || stem == "mobile_ui" ||
           stem == "mobile_stdlib" || stem == "miniert";
}

void sync_design_property_visibility(const IdeApp& app) {
    const bool visible = !win32_design_inactive(app);
    const alg_widget prop_event = find_designer_subsystem(app) ? find_designer_subsystem(app)->prop_event : 0;
    for (const auto w : {app.prop_target, app.prop_grid, prop_event}) {
        if (w) alg_widget_set_visible(w, visible);
    }
}

std::unordered_map<uint16_t, eobjparse::text::Charset>& slot_meta_charset_map(const IdeApp& app) {
    return g_slot_meta_charset[&app];
}

} // namespace support_libs_detail

std::string lib_stem_lower(std::string_view file_or_stem) {
    return core::normalize_core_aware_lib_stem(file_or_stem);
}

void refresh_official_lib_manifest(IdeApp& app) {
    app.official_lib_manifest = core::load_official_lib_manifest(
        ec::platform::executable_dir(), app.fne_host.lib_dir_utf8());
}

core::LibTrustStatus library_trust_status(const IdeApp& app, const FneLibrarySummary& entry,
                                          std::string* out_sha256) {
    if (entry.is_com || entry.loaded_slot == 0u || core::is_core_lib_stem(entry.file_name)) {
        if (out_sha256) *out_sha256 = core::normalize_sha256_lower(entry.sha256);
        return core::LibTrustStatus::OfficialManifest;
    }
    std::string sha = core::normalize_sha256_lower(entry.sha256);
    if (sha.empty() && !entry.path_utf8.empty()) {
        sha = core::normalize_sha256_lower(ec::platform::sha256_file_hex(entry.path_utf8));
    }
    if (out_sha256) *out_sha256 = sha;
    return core::evaluate_library_trust(entry.file_name, sha, app.official_lib_manifest, app.lib_meta_cache);
}

std::vector<core::UntrustedLibCandidate> collect_untrusted_project_libraries(
    IdeApp& app, const eobjparse::Project& raw, const std::string& project_path_utf8) {
    std::vector<core::UntrustedLibCandidate> out;
    if (raw.program.libraries.size() <= 1u) return out;
    if (app.official_lib_manifest.empty()) refresh_official_lib_manifest(app);
    (void)sync_project_library_directory(app, project_path_utf8, /*force_rescan=*/false);
    std::unordered_set<std::string> seen_sha;
    auto& scanned = app.fne_host.scanned_libraries_mut();
    for (size_t slot = 1u; slot < raw.program.libraries.size(); ++slot) {
        const auto& lib = raw.program.libraries[slot];
        if (lib.file.empty() || core::is_core_lib_stem(lib.file)) continue;
        const size_t sidx = app.fne_host.find_scanned_index(lib.file, lib.guid);
        if (sidx == static_cast<size_t>(-1) || sidx >= scanned.size()) continue;
        auto& sc = scanned[sidx];
        if (sc.is_com || sc.path_utf8.empty()) continue;
        std::string sha;
        const auto status = library_trust_status(app, sc, &sha);
        if (!sha.empty() && sc.sha256.empty()) sc.sha256 = sha;
        if (core::is_lib_trust_allowed(status) || sha.empty()) continue;
        if (!seen_sha.insert(sha).second) continue;
        core::UntrustedLibCandidate cand;
        cand.stem = lib_stem_lower(sc.file_name);
        cand.file_name = sc.file_name;
        cand.display_name = !lib.name.empty() ? lib.name : sc.name;
        cand.path_utf8 = sc.path_utf8;
        cand.sha256 = sha;
        cand.guid = !lib.guid.empty() ? lib.guid : sc.guid;
        cand.from_project_dir = sc.from_project_dir;
        cand.status = status;
        out.push_back(std::move(cand));
    }
    return out;
}

std::vector<core::UntrustedLibCandidate> collect_untrusted_selected_libraries(
    IdeApp& app, const std::vector<std::string>& selected_stems) {
    std::vector<core::UntrustedLibCandidate> out;
    if (app.official_lib_manifest.empty()) refresh_official_lib_manifest(app);
    std::unordered_set<std::string> seen_sha;
    auto& scanned = app.fne_host.scanned_libraries_mut();
    for (const auto& raw_stem : selected_stems) {
        const std::string stem = lib_stem_lower(raw_stem);
        if (stem.empty() || core::is_core_lib_stem(stem)) continue;
        const size_t sidx = app.fne_host.find_scanned_index(stem);
        if (sidx == static_cast<size_t>(-1) || sidx >= scanned.size()) continue;
        auto& sc = scanned[sidx];
        if (sc.is_com || sc.path_utf8.empty()) continue;
        std::string sha;
        const auto status = library_trust_status(app, sc, &sha);
        if (!sha.empty() && sc.sha256.empty()) sc.sha256 = sha;
        if (core::is_lib_trust_allowed(status) || sha.empty()) continue;
        if (!seen_sha.insert(sha).second) continue;
        core::UntrustedLibCandidate cand;
        cand.stem = stem;
        cand.file_name = sc.file_name;
        cand.display_name = sc.name;
        cand.path_utf8 = sc.path_utf8;
        cand.sha256 = sha;
        cand.guid = sc.guid;
        cand.from_project_dir = sc.from_project_dir;
        cand.status = status;
        out.push_back(std::move(cand));
    }
    return out;
}

void grant_libraries_trust(IdeApp& app, const std::vector<core::UntrustedLibCandidate>& items, bool persist) {
    bool changed = false;
    for (const auto& it : items) {
        if (core::grant_library_sha256_trust(
                app.lib_meta_cache, it.sha256, it.file_name, it.display_name, it.guid)) {
            changed = true;
        }
    }
    if (changed && persist && !app.suppress_mru_persist) {
        (void)core::save_ide_lib_meta_cache(app.lib_meta_cache);
    }
}

void trust_installed_package_libraries(IdeApp& app, std::string_view pkg_name) {
    namespace fs = std::filesystem;
    const std::string stem = lib_stem_lower(pkg_name);
    if (stem.empty()) return;
    bool changed = false;
    fs::path matched_pkg_dir;
    auto trust_file = [&](const fs::path& p) {
        std::error_code ec;
        if (!fs::is_regular_file(p, ec) || ec) return;
        const std::string fname = core::fs_path_to_utf8(p.filename());
        std::string low = fname;
        for (char& ch : low) if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        if (!low.ends_with(".fne") && !low.ends_with(".fnl") && !low.ends_with(".fnr")) return;
        const std::string path_u8 = core::fs_path_to_utf8(p);
        const std::string sha = ec::platform::sha256_file_hex(path_u8);
        if (core::grant_library_sha256_trust(app.lib_meta_cache, sha, fname)) {
            changed = true;
        }
    };
    const std::string lib_dir = app.fne_host.lib_dir_utf8();
    if (!lib_dir.empty()) {
        std::error_code ec;
        const fs::path root = core::utf8_to_fs_path(lib_dir);
        for (const auto& entry : fs::directory_iterator(root, ec)) {
            if (ec) break;
            if (!entry.is_directory(ec) || ec) { ec.clear(); continue; }
            if (lib_stem_lower(core::fs_path_to_utf8(entry.path().filename())) != stem) continue;
            matched_pkg_dir = entry.path();
            const fs::path native_dir = entry.path() / "native";
            if (!fs::is_directory(native_dir, ec) || ec) { ec.clear(); continue; }
            for (const auto& sub : fs::recursive_directory_iterator(native_dir, ec)) {
                if (ec) break;
                trust_file(sub.path());
            }
        }
    }
    if (const size_t sidx = app.fne_host.find_scanned_index(stem);
        sidx != static_cast<size_t>(-1) && sidx < app.fne_host.scanned_libraries().size()) {
        const auto& sc = app.fne_host.scanned_libraries()[sidx];
        if (!sc.from_project_dir && !sc.path_utf8.empty()) {
            trust_file(core::utf8_to_fs_path(sc.path_utf8));
        }
    }
    if (changed && !app.suppress_mru_persist) {
        (void)core::save_ide_lib_meta_cache(app.lib_meta_cache);
    }
    // 同步包目录的 .meta-cache.json 与 lib.meta.json（命中指纹缓存直接跳过提取，变化时调用独立 sdkprobe）
    if (!matched_pkg_dir.empty()) {
        std::string sync_detail;
        if (support_libs_detail::sync_package_offline_meta(
                app, matched_pkg_dir, stem, /*allow_sdkprobe=*/true, /*force_extract=*/false, &sync_detail) &&
            !sync_detail.empty()) {
            log_out(app, ALG_CONSOLE_INFO, "支持库离线元数据同步 [" + stem + "]: " + sync_detail);
        }
    }
}

void ensure_libraries_trusted(IdeApp& app, const std::string& context_title,
                              std::vector<core::UntrustedLibCandidate> untrusted,
                              bool allow_safe_view,
                              std::function<void(int)> on_decision,
                              alg_window owner_win) {
    if (untrusted.empty()) {
        if (on_decision) on_decision(2);
        return;
    }
    if (!app.engine || (!owner_win && !app.window) || app.suppress_mru_persist) {
        if (on_decision) on_decision(allow_safe_view ? 1 : 0);
        return;
    }
    const alg_window owner = owner_win ? owner_win : app.window;
    // 注意：切勿在同一次函数调用实参列表里同时传 untrusted 和 [items = std::move(untrusted)]，
    // MSVC 按从右到左求值实参会导致弹窗收到被掏空的空列表（显示“检测到 0 个”）。
    auto items_for_cb = untrusted;
    open_lib_trust_confirm_dialog(
        app.engine, owner, context_title, untrusted, allow_safe_view,
        [&app, items = std::move(items_for_cb), cb = std::move(on_decision)](int decision) mutable {
            if (decision == 2) {
                grant_libraries_trust(app, items, /*persist=*/true);
                log_out(app, ALG_CONSOLE_INFO,
                        "已将 " + std::to_string(items.size()) + " 个支持库的 SHA-256 写入本地信任清单");
            }
            if (cb) cb(decision);
        },
        /*show=*/true);
}

core::IdeLibCacheEntry make_lib_cache_entry(const FneLibrarySummary& s, bool trusted) {
    core::IdeLibCacheEntry e;
    e.sha256 = s.sha256;
    e.file_name = s.file_name;
    e.name = s.name;
    e.guid = s.guid;
    e.explain = s.explain;
    e.major_ver = s.major_ver;
    e.minor_ver = s.minor_ver;
    e.os_mask = s.os_mask;
    e.ext_os_mask = s.ext_os_mask ? s.ext_os_mask : edk::platform::from_legacy_bits(s.os_mask);
    e.cmd_count = s.cmd_count;
    e.type_count = s.type_count;
    e.const_count = s.const_count;
    e.win_unit_count = std::max<int32_t>(s.win_unit_count, static_cast<int32_t>(s.win_units.size()));
    e.categories = s.categories;
    e.trusted = trusted;
    return e;
}

void enrich_scanned_from_cache(IdeApp& app) {
    if (app.lib_meta_cache.empty()) return;
    std::unordered_set<std::string> cached_files;
    cached_files.reserve(app.lib_meta_cache.size());
    for (const auto& kv : app.lib_meta_cache) {
        if (!kv.second.file_name.empty()) {
            cached_files.insert(lib_stem_lower(kv.second.file_name));
        }
    }
    for (auto& s : app.fne_host.scanned_libraries_mut()) {
        if (s.loaded || s.is_com) continue;
        // 仅对缓存中存在同名记录的 .fne 按需计算只读 SHA-256（零二进制执行），防止篡改后命中过期缓存
        if (s.sha256.empty()) {
            const std::string stem = lib_stem_lower(s.file_name);
            if (cached_files.count(stem) == 0 || s.path_utf8.empty()) continue;
            s.sha256 = ec::platform::sha256_file_hex(s.path_utf8);
            if (s.sha256.empty()) continue;
        }
        const auto it = app.lib_meta_cache.find(s.sha256);
        if (it == app.lib_meta_cache.end()) continue;
        const auto& c = it->second;
        if (!c.name.empty()) s.name = c.name;
        if (!c.guid.empty()) s.guid = c.guid;
        if (!c.explain.empty()) s.explain = c.explain;
        s.major_ver = c.major_ver;
        s.minor_ver = c.minor_ver;
        s.os_mask = c.os_mask;
        s.ext_os_mask = c.ext_os_mask ? c.ext_os_mask : edk::platform::from_legacy_bits(c.os_mask);
        s.cmd_count = c.cmd_count;
        s.type_count = c.type_count;
        s.const_count = c.const_count;
        s.win_unit_count = c.win_unit_count;
        if (!c.categories.empty()) s.categories = c.categories;
        s.cached = true;
    }
}

edk::abi::OsFlag active_project_target_os(const IdeApp& app) noexcept {
    if (app.project_doc.loaded) {
        const auto arch = effective_build_arch(app);
        if (core::is_android_arch(arch)) return edk::abi::OsFlag::Android;
        if (arch == core::BuildArch::LinuxX64) return edk::abi::OsFlag::Linux;
        return core::project_target_os(app.project_doc.raw.systemInfo.target);
    }
    return edk::abi::OsFlag::Windows;
}

void refresh_all_code_editor_syntax_words(IdeApp& app) {
    const edk::abi::OsFlag target_os = active_project_target_os(app);
    for (const auto& d : app.doc_list) {
        if (d.kind == DocTabInfo::Kind::Code && d.editor) {
            populate_krnln_syntax_words(d.editor, &app.sdk_meta, target_os);
            alg_widget_invalidate(d.editor);
        }
    }
}

bool win32_design_inactive(const IdeApp& app) noexcept {
    return !app.empty_workspace && app.project_doc.loaded &&
           app.project_doc.raw.systemInfo.target != eobjparse::sections::CompileTarget::UniversalApp &&
           effective_build_arch(app) == core::BuildArch::LinuxX64;
}

void sync_target_designer_visibility(IdeApp& app) {
    if (app.empty_workspace || !app.project_doc.loaded) return;
    const bool hide = win32_design_inactive(app);
    if (hide && app.prop_grid) algui_prop_grid_commit_edit(app.prop_grid);
    support_libs_detail::sync_design_property_visibility(app);
    app.armed_tool_name.clear();
    app.armed_tool_data_type = 0u;
    // 只恢复切换目标时可见的设计页，用户自行关闭的页签保持关闭。
    if (app.doc_tabs && !using_universal(app)) {
        using Visibility = DocTabInfo::TargetVisibility;
        const int32_t selected = algui_tab_selected(app.doc_tabs);
        int32_t resume = -1;
        bool changed = false;
        const int32_t count = std::min<int32_t>(algui_tab_count(app.doc_tabs),
                                                static_cast<int32_t>(app.doc_list.size()));
        for (int32_t i = 0; i < count; ++i) {
            auto& tab = app.doc_list[static_cast<size_t>(i)];
            if (tab.kind != DocTabInfo::Kind::Form || tab.form_index < 0) continue;
            if (hide && !is_doc_tab_hidden(app, i)) {
                tab.target_visibility = i == selected ? Visibility::WasActive : Visibility::Hidden;
                set_doc_tab_hidden(app, i, true);
                changed = true;
            } else if (!hide && tab.target_visibility != Visibility::Normal) {
                if (tab.target_visibility == Visibility::WasActive) resume = i;
                tab.target_visibility = Visibility::Normal;
                set_doc_tab_hidden(app, i, false);
                changed = true;
            }
        }
        if (changed) {
            sync_docs_empty_view(app);
            if (count_visible_doc_tabs(app) > 0)
                select_doc_tab(app, resume >= 0 ? resume : algui_tab_selected(app.doc_tabs));
            else
                sync_context_for_active_tab(app, -1);
            if (hide) sync_native_form(app);
        }
    }
    populate_program_tree(app);
    refresh_locate_toolbar(app);
}

void on_project_target_changed(IdeApp& app, eobjparse::sections::CompileTarget prev_target) {
    app.intellisense.hide();
    app.sig_help.hide();
    app.hover_tip.hide();
    const auto cur_target = app.project_doc.raw.systemInfo.target;
    const auto prev_os = core::project_target_os(prev_target);
    const auto cur_os = core::project_target_os(cur_target);
    if (core::project_ui_kind(prev_target) == edk::runtime::UiKind::None &&
        core::project_ui_kind(cur_target) == edk::runtime::UiKind::Win32 &&
        active_build_arch(app) == core::BuildArch::LinuxX64) {
        app.general_settings.target_arch = core::build_arch_key(core::BuildArch::X64);
    }
    sync_condition_preview(app);
    sync_target_designer_visibility(app);
    rebuild_toolbox(app);
    populate_library_tree(app);
    refresh_all_code_editor_syntax_words(app);
    if (prev_os != cur_os) {
        const std::string msg =
            std::string("工程目标平台已切换为 ") + core::target_os_display_name(cur_os) +
            "（" + std::string(eobjparse::sections::CompileTargetName(cur_target)) +
            "），支持库、智能提示与代码检查已按目标平台刷新";
        log_out(app, ALG_CONSOLE_INFO, msg);
        sync_status_and_title(app, msg.c_str());
    } else {
        sync_status_and_title(app);
    }
}

} // namespace easycore_ide
