#include "ide_project_io_internal.hpp"
#include "dialogs_assets.h"
#include "dialogs_ide.h"
#include "ide_core/ide_libmeta_adapter.hpp"
#include "ide_core/ide_productivity.hpp"
#include "ide_core/ide_text_utils.hpp"
#include <cctype>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shobjidl.h>
#endif

namespace easycore_ide {

#ifdef _WIN32
// 原生新版（Vista+ Common Item Dialog / IFileOpenDialog）文件/文件夹选择器：
// 现代资源管理器风格，替代 IDE 自绘文件对话框。
static bool native_pick_path_utf8(IdeApp& app, bool pick_folder, const char* title,
                                  const std::string& initial_dir_utf8, std::string& out_utf8) {
    const HRESULT init_hr = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool did_init = SUCCEEDED(init_hr);
    if (FAILED(init_hr) && init_hr != RPC_E_CHANGED_MODE) return false;
    bool ok = false;
    IFileOpenDialog* dlg = nullptr;
    HRESULT hr = ::CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(&dlg));
    if (SUCCEEDED(hr) && dlg) {
        DWORD opts = 0;
        if (SUCCEEDED(dlg->GetOptions(&opts))) {
            opts |= FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST;
            if (pick_folder) opts |= FOS_PICKFOLDERS;
            else opts |= FOS_FILEMUSTEXIST;
            dlg->SetOptions(opts);
        }
        if (title && title[0]) {
            const std::wstring wt = core::utf8_to_fs_path(title).wstring();
            dlg->SetTitle(wt.c_str());
        }
        if (!pick_folder) {
            COMDLG_FILTERSPEC types[] = {
                {L"易镜工程 (*.eproj;*.e)", L"*.eproj;*.e"},
                {L"易镜 Easy 工程 (*.eproj)", L"*.eproj"},
                {L"旧版二进制工程 (*.e)", L"*.e"},
                {L"所有文件 (*.*)", L"*.*"},
            };
            dlg->SetFileTypes(static_cast<UINT>(sizeof(types) / sizeof(types[0])), types);
            dlg->SetFileTypeIndex(1);
        }
        if (!initial_dir_utf8.empty()) {
            const std::wstring wdir = core::utf8_to_fs_path(initial_dir_utf8).wstring();
            IShellItem* folder = nullptr;
            if (SUCCEEDED(::SHCreateItemFromParsingName(wdir.c_str(), nullptr, IID_PPV_ARGS(&folder))) && folder) {
                dlg->SetFolder(folder);
                folder->Release();
            }
        }
        HWND owner = app.window ? static_cast<HWND>(alg_window_native_handle(app.window)) : nullptr;
        if (SUCCEEDED(dlg->Show(owner))) {
            IShellItem* item = nullptr;
            if (SUCCEEDED(dlg->GetResult(&item)) && item) {
                PWSTR psz = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &psz)) && psz) {
                    out_utf8 = core::fs_path_to_utf8(std::filesystem::path(psz));
                    ::CoTaskMemFree(psz);
                    ok = !out_utf8.empty();
                }
                item->Release();
            }
        }
        dlg->Release();
    }
    if (did_init) ::CoUninitialize();
    return ok;
}
#endif

bool pick_native_project_file(IdeApp& app, std::string& out_path_utf8) {
#ifdef _WIN32
    const std::string init_dir = resolve_ide_file_dialog_dir(app, ALGUI_FILE_DLG_OPEN, nullptr);
    if (!native_pick_path_utf8(app, false, "打开工程", init_dir, out_path_utf8)) return false;
    remember_ide_file_dialog_dir(app, ALGUI_FILE_DLG_OPEN, out_path_utf8);
    return true;
#else
    (void)app; (void)out_path_utf8;
    return false;
#endif
}

bool pick_native_folder(IdeApp& app, const char* title, std::string& out_dir_utf8) {
#ifdef _WIN32
    const std::string init_dir = resolve_ide_file_dialog_dir(
        app, ALGUI_FILE_DLG_FOLDER, out_dir_utf8.empty() ? nullptr : out_dir_utf8.c_str());
    if (!native_pick_path_utf8(app, true, title ? title : "选择文件夹", init_dir, out_dir_utf8)) return false;
    remember_ide_file_dialog_dir(app, ALGUI_FILE_DLG_FOLDER, out_dir_utf8);
    return true;
#else
    (void)app; (void)title; (void)out_dir_utf8;
    return false;
#endif
}

void request_open_eproject_dialog_confirmed(IdeApp& app) {
#ifdef _WIN32
    std::string picked;
    if (!pick_native_project_file(app, picked)) return;
    defer_ui_task(app, [&app, picked]() {
        request_open_eproject(app, picked, true);
    });
#else
    open_ide_file_dialog(
        app, ALGUI_FILE_DLG_OPEN, "打开易镜工程 (*.eproj) 或升级导入旧版 .e",
        "易镜工程 (*.eproj;*.e)|*.eproj;*.e|易镜 Easy 工程 (*.eproj)|*.eproj|旧版二进制工程升级导入 (*.e)|*.e|所有文件 (*.*)|*.*",
        [&app](const std::string& p) {
            defer_ui_task(app, [&app, p]() {
                request_open_eproject(app, p, true);
            });
        },
        true);
#endif
}


void request_open_eproject_dialog(IdeApp& app) {
    if (is_debug_readonly(app)) return;
    // 当前工程有未保存修改时，点击“打开”先询问是否保存，确认后弹出系统原生文件选择框
    (void)confirm_project_change(app, "打开工程", [&app]() {
        defer_ui_task(app, [&app]() { request_open_eproject_dialog_confirmed(app); });
    });
}


void handle_ide_dropped_files(IdeApp& app, const char* const* paths_utf8, int32_t count) {
    if (!paths_utf8 || count <= 0) return;
    if (is_debug_readonly(app)) {
        show_ide_toast(app, "调试只读状态下暂不支持拖放导入。", 1);
        return;
    }
    namespace fs = std::filesystem;
    auto lower_ext = [](const fs::path& p) {
        std::string ext = core::fs_path_to_utf8(p.extension());
        for (char& ch : ext) {
            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        }
        return ext;
    };

    std::string project_to_open;
    std::vector<std::string> ec_files;
    std::vector<std::string> asset_files;

    for (int32_t i = 0; i < count; ++i) {
        if (!paths_utf8[i] || !paths_utf8[i][0]) continue;
        const std::string raw(paths_utf8[i]);
        const fs::path p = core::utf8_to_fs_path(raw);
        std::error_code ec;
        if (fs::is_directory(p, ec)) {
            if (project_to_open.empty()) {
                for (const auto& ent : fs::directory_iterator(p, ec)) {
                    if (ec) break;
                    if (!ent.is_regular_file(ec)) continue;
                    if (lower_ext(ent.path()) == ".eproj") {
                        project_to_open = core::fs_path_to_utf8(ent.path());
                        break;
                    }
                }
            }
            if (project_to_open.empty()) asset_files.push_back(raw);
            continue;
        }
        const std::string ext = lower_ext(p);
        if (ext == ".e" || ext == ".eproj" || ext == ".ez") {
            if (project_to_open.empty()) project_to_open = raw;
        } else if (ext == ".ec") {
            ec_files.push_back(raw);
        } else {
            asset_files.push_back(raw);
        }
    }

    if (!project_to_open.empty()) {
        (void)confirm_project_change(app, "打开拖放的工程", [&app, project_to_open]() {
            defer_ui_task(app, [&app, project_to_open]() {
                request_open_eproject(app, project_to_open, true);
            });
        });
        return;
    }

    if (!ec_files.empty()) {
        if (!app.has_loaded_project) {
            show_ide_toast(app, "请先打开或新建一个工程，再拖放引用 .ec 模块。", 1);
            return;
        }
        auto queue = std::make_shared<std::vector<std::string>>(std::move(ec_files));
        auto idx = std::make_shared<size_t>(0);
        auto step = std::make_shared<std::function<void()>>();
        *step = [&app, queue, idx, step]() {
            if (*idx >= queue->size()) return;
            const std::string cur = (*queue)[(*idx)++];
            reference_ec_module_interactive(app, cur, app.window, [step](bool) {
                (*step)();
            });
        };
        (*step)();
        return;
    }

    if (!asset_files.empty()) {
        if (!app.has_loaded_project) {
            show_ide_toast(app, "请先打开或新建一个工程，再拖放导入资源文件。", 1);
            return;
        }
        const auto plan = core::plan_batch_resource_import(app.project_doc.raw, asset_files, {}, false);
        if (plan.empty()) {
            show_ide_toast(app, "未找到可导入的资源文件。", 1);
            return;
        }
        core::BatchResourceImportSummary summary;
        if (core::execute_batch_resource_import(app.project_doc.raw, plan, summary)) {
            app.project_doc.dirty = true;
            populate_program_tree(app);
            reload_open_resources_tab(app);
            reload_open_constants_tab(app);
            const int32_t total = summary.pictures_added + summary.sounds_added + summary.constants_added;
            const std::string msg = "导入成功：资源 " + std::to_string(total) + " 项";
            log_out(app, ALG_CONSOLE_INFO, msg);
            sync_status_and_title(app, msg.c_str());
            show_ide_toast(app, msg);
        } else {
            const std::string err = summary.errors.empty() ? "导入失败" : summary.errors.front();
            show_ide_toast(app, "拖放导入资源失败: " + err, 2);
        }
    }
}


void request_open_ez_project_dir_dialog(IdeApp& app) {
    if (is_debug_readonly(app)) return;
    (void)confirm_project_change(app, "打开 Easy 工程目录", [&app]() {
#ifdef _WIN32
        std::string dir_path;
        if (!pick_native_folder(app, "选择 Easy 工程目录 (含 *.eproj)", dir_path) || dir_path.empty()) return;
        defer_ui_task(app, [&app, dir_path]() {
            request_open_eproject(app, dir_path, true);
        });
#else
        open_ide_file_dialog(
            app, ALGUI_FILE_DLG_FOLDER, "选择 Easy 工程目录 (含 *.eproj)", nullptr,
            [&app](const std::string& dir_path) {
                if (dir_path.empty()) return;
                defer_ui_task(app, [&app, dir_path]() {
                    request_open_eproject(app, dir_path, true);
                });
            },
            true);
#endif
    });
}


void request_export_ez_project_dialog(IdeApp& app) {
    if (is_debug_readonly(app)) return;
    if (!ensure_project_doc_ready(app)) {
        show_ide_toast(app, "请先新建或打开工程后再导出。", 1);
        return;
    }
    open_ide_file_dialog(
        app, ALGUI_FILE_DLG_FOLDER, "导出为 Easy 工程 (*.eproj) — 选择目标目录", nullptr,
        [&app](const std::string& dir_path) {
            if (dir_path.empty()) return;
            const auto out_dir = core::utf8_to_fs_path(dir_path);
            std::string proj_name = app.project_doc.raw.userInfo.programName;
            if (proj_name.empty() || proj_name == "新建程序") {
                if (!app.project_doc.path_utf8.empty()) {
                    const auto cur = core::utf8_to_fs_path(app.project_doc.path_utf8);
                    proj_name = core::fs_path_to_utf8(cur.stem());
                }
            }
            if (proj_name.empty()) {
                auto name_dir = out_dir;
                if (!name_dir.empty() && name_dir.filename().empty()) {
                    name_dir = name_dir.parent_path();
                }
                proj_name = core::fs_path_to_utf8(name_dir.filename());
            }
            const std::string manifest_target = core::fs_path_to_utf8(
                out_dir / core::utf8_to_fs_path(easy_lang::default_eproj_filename(proj_name)));
            defer_ui_task(app, [&app, manifest_target]() {
                (void)save_current_project(app, /*save_as=*/false, manifest_target);
            });
        },
        true);
}


void request_export_legacy_e_dialog(IdeApp& app) {
    if (is_debug_readonly(app)) return;
    if (!ensure_project_doc_ready(app)) {
        show_ide_toast(app, "请先新建或打开工程后再导出。", 1);
        return;
    }
    open_ide_file_dialog(
        app, ALGUI_FILE_DLG_SAVE, "导出为旧版二进制易语言工程 (.e)",
        "旧版二进制工程 (*.e)|*.e|所有文件 (*.*)|*.*",
        [&app](const std::string& chosen) {
            if (chosen.empty()) return;
            std::string path = chosen;
            const std::string ext_low = [&] {
                std::string e = core::fs_path_to_utf8(core::utf8_to_fs_path(path).extension());
                for (char& c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                return e;
            }();
            if (ext_low != ".e") path += ".e";
            defer_ui_task(app, [&app, path]() {
                (void)save_current_project(app, /*save_as=*/false, path);
            });
        },
        true, 0, nullptr, "e");
}

void request_open_eproject(IdeApp& app, const std::string& path_utf8, bool prompt_trust,
                           const std::string& password_utf8, int attempt) {
    if (is_debug_readonly(app)) return;
    core::clear_module_reference_path_cache();
    if (core::is_ez_project_path_utf8(path_utf8)) {
        // 冷打开 Easy 工程前，按 *.eproj 的目标窗口体系与依赖槽位重建副本 SDK（不加载未授权 DLL），
        // 避免沿用当前工程的 algui/win32 槽位或 ui_kind 造成错槽或组件/第三方支持库类型无法解析。
        if (app.meta_catalog.empty()) {
            refresh_offline_meta_catalog(app);
        }
        const bool safe_view_forced = (attempt == 2);
        const std::string prev_proj_path = app.has_loaded_project ? app.project_doc.path_utf8 : std::string{};
        core::SdkMetadataIndex load_sdk = app.sdk_meta;
        const auto open_path = core::utf8_to_fs_path(path_utf8);
        const auto manifest_path = core::resolve_ez_manifest_path(open_path);
        const std::string manifest_utf8 = core::fs_path_to_utf8(!manifest_path.empty() ? manifest_path : open_path);

        struct PendingMetaLib {
            uint16_t slot = 0;
            std::string raw_stem;
            std::string raw_guid;
        };
        std::vector<PendingMetaLib> all_manifest_libs;
        std::vector<PendingMetaLib> unresolved_meta_libs;
        bool preloaded_trusted_lib = false;

        if (!manifest_path.empty()) {
            easy_lang::EzManifest pre_manifest;
            std::string pre_err;
            if (easy_lang::load_ez_manifest_file(manifest_path, pre_manifest, &pre_err)) {
                auto find_live_sdk_slot = [&](const std::string& raw_stem, const std::string& raw_guid) -> uint16_t {
                    const std::string want_stem = core::normalize_core_aware_lib_stem(raw_stem);
                    for (const auto& [live_slot, info] : app.sdk_meta.library_infos()) {
                        if (live_slot == 0u || !app.sdk_meta.has_live_lib_info(live_slot)) continue;
                        if (!raw_guid.empty() && !info.guid.empty()) {
                            if (edk::runtime::same_id(raw_guid, info.guid)) return live_slot;
                            continue;
                        }
                        if (!want_stem.empty() &&
                            core::normalize_core_aware_lib_stem(info.file_stem) == want_stem) {
                            return live_slot;
                        }
                    }
                    return 0u;
                };

                {
                    auto load_sdk_batch = load_sdk.scoped_batch();
                    load_sdk.clear_extra_libraries();
                    load_sdk.set_ui_kind(core::project_ui_kind(pre_manifest.target));
                    uint16_t slot = 1u;
                    bool has_win32 = false;
                    std::unordered_set<std::string> injected_stems{"ert"};
                    auto inject_meta_stem = [&](const std::string& raw_stem, const std::string& raw_guid) {
                        const std::string stem = core::normalize_core_aware_lib_stem(raw_stem);
                        if (stem == "ert" || (!raw_guid.empty() && edk::runtime::same_id(raw_guid, edk::abi::kErtLibraryGuid))) {
                            return;
                        }
                        if (!stem.empty() && !injected_stems.insert(stem).second) return;
                        if (stem == "win32" || (!raw_guid.empty() && edk::runtime::same_id(raw_guid, edk::abi::kWin32LibraryGuid))) {
                            has_win32 = true;
                        }
                        all_manifest_libs.push_back(PendingMetaLib{slot, raw_stem, raw_guid});
                        const easy_libmeta::LibraryMeta* m = !raw_guid.empty()
                            ? app.meta_catalog.find_by_guid(raw_guid, raw_stem)
                            : nullptr;
                        if (!m && !raw_stem.empty()) m = app.meta_catalog.find_by_stem(raw_stem);
                        if (m) {
                            core::inject_library_meta_into_sdk(load_sdk, slot, *m, eobjparse::text::Charset::Utf8, "x64");
                        } else if (const uint16_t live_slot = find_live_sdk_slot(raw_stem, raw_guid); live_slot != 0u) {
                            (void)load_sdk.copy_library_slot(app.sdk_meta, live_slot, slot, /*rebuild_now=*/false);
                        } else {
                            unresolved_meta_libs.push_back(PendingMetaLib{slot, raw_stem, raw_guid});
                        }
                        ++slot;
                    };
                    for (const auto& lref : pre_manifest.libraries) {
                        inject_meta_stem(lref.stem, lref.guid);
                    }
                    if (!has_win32 &&
                        pre_manifest.target != eobjparse::sections::CompileTarget::UniversalApp &&
                        !eobjparse::sections::IsMobileNativeTarget(pre_manifest.target)) {
                        inject_meta_stem("win32", edk::abi::kWin32LibraryGuid);
                    }
                    // 扫描 .ui.ez 中的 `@使用 <库>` 与 `<库>::<类型>`，即便 *.eproj 未显式列出也能在冷打开时提前载入其离线元数据
                    namespace fs = std::filesystem;
                    std::error_code scan_ec;
                    const fs::path ui_scan_dir = pre_manifest.source_dir.empty()
                        ? manifest_path.parent_path()
                        : (manifest_path.parent_path() / core::utf8_to_fs_path(pre_manifest.source_dir));
                    if (fs::is_directory(ui_scan_dir, scan_ec) && !scan_ec) {
                        for (const auto& ent : fs::recursive_directory_iterator(ui_scan_dir, scan_ec)) {
                            if (scan_ec) break;
                            if (!ent.is_regular_file(scan_ec) || scan_ec) continue;
                            const std::string fn = core::to_lower_ascii(core::fs_path_to_utf8(ent.path().filename()));
                            if (!fn.ends_with(".ui.ez")) continue;
                            std::ifstream uifs(ent.path(), std::ios::binary);
                            std::string line;
                            while (std::getline(uifs, line)) {
                                const std::string_view sv = core::trim_ascii_sv(line);
                                if (sv.starts_with("@使用 ")) {
                                    std::string_view rest = sv.substr(std::string_view("@使用 ").size());
                                    while (!rest.empty()) {
                                        const size_t sep = rest.find_first_of(",; \t");
                                        const std::string_view tok = core::trim_ascii_sv(
                                            sep == std::string_view::npos ? rest : rest.substr(0, sep));
                                        if (!tok.empty()) inject_meta_stem(std::string(tok), {});
                                        if (sep == std::string_view::npos) break;
                                        rest.remove_prefix(sep + 1u);
                                    }
                                } else if (const size_t sep = sv.find("::"); sep != std::string_view::npos && sep > 0u) {
                                    const std::string_view prefix = sv.substr(0, sep);
                                    bool simple_id = true;
                                    for (unsigned char ch : prefix) {
                                        if (!(std::isalnum(ch) || ch == '_' || ch == '-')) {
                                            simple_id = false;
                                            break;
                                        }
                                    }
                                    if (simple_id) inject_meta_stem(std::string(prefix), {});
                                }
                            }
                        }
                    }
                }

                // 若工程引用了不含离线 lib.meta.json 的第三方 .fne（如 e2ee.fne），
                // 在解析 .ez 声明前先走信任确认并预载其元数据到 load_sdk，避免第三方类型回退为整数型（W2005）。
                if (!safe_view_forced && !unresolved_meta_libs.empty()) {
                    eobjparse::Project pre_proj;
                    eobjparse::sections::LibraryDescriptor core_desc;
                    core_desc.file = "ert";
                    core_desc.guid = edk::abi::kErtLibraryGuid;
                    pre_proj.program.libraries.push_back(std::move(core_desc));
                    for (const auto& item : all_manifest_libs) {
                        eobjparse::sections::LibraryDescriptor desc;
                        desc.file = item.raw_stem;
                        desc.guid = item.raw_guid;
                        pre_proj.program.libraries.push_back(std::move(desc));
                    }
                    auto untrusted = collect_untrusted_project_libraries(app, pre_proj, manifest_utf8);
                    if (!untrusted.empty() && prompt_trust && !app.suppress_mru_persist && app.window) {
                        ensure_libraries_trusted(
                            app, "安全信任确认 — 工程引用了未认证支持库", std::move(untrusted),
                            /*allow_safe_view=*/true,
                            [&app, path_utf8, password_utf8, prev_proj_path](int decision) {
                                if (decision == 2) {
                                    request_open_eproject(app, path_utf8, /*prompt_trust=*/false, password_utf8, /*attempt=*/1);
                                } else if (decision == 1) {
                                    request_open_eproject(app, path_utf8, /*prompt_trust=*/false, password_utf8, /*attempt=*/2);
                                } else {
                                    (void)sync_project_library_directory(app, prev_proj_path, /*force_rescan=*/false);
                                    sync_status_and_title(app, "已取消打开包含未信任支持库的工程");
                                }
                            });
                        return;
                    }
                    if (app.fne_host.core_loaded()) {
                        auto load_sdk_batch = load_sdk.scoped_batch();
                        for (const auto& item : unresolved_meta_libs) {
                            const size_t sidx = app.fne_host.find_scanned_index(item.raw_stem, item.raw_guid);
                            if (sidx == static_cast<size_t>(-1)) continue;
                            const auto& sc = app.fne_host.scanned_libraries()[sidx];
                            if (sc.is_com || sc.path_utf8.empty()) continue;
                            std::string sha;
                            const auto trust = library_trust_status(app, sc, &sha);
                            if (!core::is_lib_trust_allowed(trust) || sha.empty()) continue;
                            std::string load_err;
                            if (app.fne_host.load_authorized_library_slot(sidx, item.slot, sha, load_err)) {
                                (void)app.fne_host.populate_library_metadata(
                                    item.slot, load_sdk, eobjparse::text::Charset::Utf8);
                                preloaded_trusted_lib = true;
                            }
                        }
                    }
                }
            }
        }
        core::IdeProjectDoc pending;
        easy_lang::EzWorkspaceState ws;
        std::string err;
        if (!core::load_project_from_ez_dir(
                !manifest_path.empty() ? manifest_path : open_path, load_sdk, pending, &ws, err,
                core::StatementPolicy::PreservePending)) {
            (void)sync_project_library_directory(app, prev_proj_path, /*force_rescan=*/false);
            if (preloaded_trusted_lib && app.has_loaded_project) {
                load_trusted_project_libraries(app, !app.safe_view_only, nullptr);
            }
            log_out(app, ALG_CONSOLE_ERROR, "打开 Easy 工程失败: " + err);
            sync_status_and_title(app, ("打开 Easy 工程失败: " + err).c_str());
            show_ide_toast(app, "打开 Easy 工程失败", 2);
            return;
        }
        if (!err.empty()) {
            log_out(app, ALG_CONSOLE_WARN, "打开 Easy 工程存在警告: " + err);
            show_ide_toast(app, "打开工程时存在未解析的组件类型或警告，详见输出面板", 1);
        }
        if (safe_view_forced) {
            const std::string opened_path = pending.path_utf8;
            log_out(app, ALG_CONSOLE_WARN,
                    "已跳过未信任支持库，按只读安全查看模式打开工程（零未授权 DLL 执行）。");
            install_project_doc(app, std::move(pending), /*trusted=*/false, false);
            log_out(app, ALG_CONSOLE_INFO, "已打开 Easy 工程: " + opened_path);
            return;
        }
        auto finalize_ez = [&app, ws = std::move(ws)](core::IdeProjectDoc doc) mutable {
            const std::string opened_path = doc.path_utf8;
            install_or_upgrade_project(
                app, std::move(doc), /*trusted=*/true, /*confirm_upgrade=*/false,
                [&app, enabled_libs = std::move(ws.ide_enabled_libraries), opened_path,
                 saved_tabs = std::move(ws.open_tabs), saved_active = std::move(ws.active_tab)](bool loaded_trusted) {
                    if (loaded_trusted && !enabled_libs.empty() && app.fne_host.core_loaded()) {
                        // 恢复 .easy/<stem>.workspace.json 中用户本地勾选的支持库视图（仅放行已通过 SHA-256 校验的库）
                        (void)apply_support_library_selection(
                            app, enabled_libs, /*persist_settings=*/false, /*sync_project=*/false,
                            nullptr, /*persist_cache=*/false);
                    }
                    if (loaded_trusted && !saved_tabs.empty()) {
                        easy_lang::EzWorkspaceState restore_ws;
                        restore_ws.open_tabs = saved_tabs;
                        restore_ws.active_tab = saved_active;
                        restore_ide_workspace_tabs(app, restore_ws);
                    }
                    log_out(app, ALG_CONSOLE_INFO, "已打开 Easy 工程: " + opened_path);
                });
        };
        finalize_ez(std::move(pending));
        return;
    }

    core::IdeProjectDoc pending;
    core::LoadProjectInfo load_info;
    std::string err;
    if (!core::load_project_from_file(path_utf8, password_utf8, pending, err, &load_info)) {
        if ((load_info.needs_password || load_info.wrong_password) && prompt_trust) {
            if (attempt >= 3) {
                log_out(app, ALG_CONSOLE_ERROR, "打开加密 .e 失败：密码错误次数已达上限");
                sync_status_and_title(app, "密码错误次数已达上限，已取消打开");
                return;
            }
            const std::string fname = core::fs_path_to_utf8(core::utf8_to_fs_path(path_utf8).filename());
            std::string hint;
            if (load_info.wrong_password) {
                hint = "密码不正确，请重新输入（剩余尝试 " + std::to_string(3 - attempt) + " 次）：\n" + fname;
            } else {
                hint = "文件「" + fname + "」已加密（WTLE 保护），请输入访问密码解锁打开。";
            }
            if (!load_info.password_hint.empty()) {
                hint += "\n作者提示：" + load_info.password_hint;
            }
            open_password_input_dialog(
                app, true, nullptr, hint,
                [&app, path_utf8, prompt_trust, attempt](const std::string& pw, bool) {
                    if (pw.empty()) {
                        sync_status_and_title(app, "未输入密码，已取消打开加密工程");
                        return;
                    }
                    request_open_eproject(app, path_utf8, prompt_trust, pw, attempt + 1);
                });
            return;
        }
        log_out(app, ALG_CONSOLE_ERROR, "打开 .e 失败: " + err);
        sync_status_and_title(app, ("打开失败: " + err).c_str());
        return;
    }
    if (!pending.source_statement_issues.empty()) {
        install_project_doc(app, std::move(pending), false, false);
        const auto& issues = app.project_doc.source_statement_issues;
        log_out(app, ALG_CONSOLE_WARN,
                "源码完整性异常：" + std::to_string(issues.size()) +
                " 个子程序的语句流与行索引不一致，已按只读安全查看模式打开，编译前请确认修复。");
        for (const auto& issue : issues)
            log_out(app, ALG_CONSOLE_WARN, issue.diagnostic.ToString());
        sync_status_and_title(app, "源码完整性异常，已按只读安全查看模式打开（详见输出）");
#ifdef _WIN32
        project_io_detail::reveal_output_pane(app);
#endif
        return;
    }
    if (load_info.upgraded_from_gbk) {
        log_out(app, ALG_CONSOLE_INFO, "检测到旧版 GBK 工程，已在内存中自动转换为 UTF-8 工程: " + path_utf8);
    }
    if (!pending.legacy_condition_remarks.empty()) {
        log_out(app, ALG_CONSOLE_INFO, "已将 " + std::to_string(pending.legacy_condition_remarks.size()) +
                " 处备注宏转为启用条件。保存工程后写入新属性，原备注正文保留。");
    }
    // 交互式打开旧版二进制 .e 工程时自动升级展开为 Easy 纯文本目录工程。
    // prompt_trust 仅表示“交互式打开”（命令行/对话框/最近工程）；内部重开与自检传 false 时保持直接加载。
    const bool auto_upgrade = prompt_trust;
    install_or_upgrade_project(app, std::move(pending), /*trusted=*/true, auto_upgrade);
}

} // namespace easycore_ide
