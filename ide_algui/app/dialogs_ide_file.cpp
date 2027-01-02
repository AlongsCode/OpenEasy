#include "dialogs_ide_internal.hpp"
#include "dialogs_ide.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shobjidl.h>
#endif

namespace easycore_ide {

//  1) 四个 AlGUI 内置标准对话框（托管在统一暗色 OS 模态窗壳内）

static std::string normalize_existing_dir_utf8(const std::string& raw_dir) {
    if (raw_dir.empty()) return {};
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path dir = core::utf8_to_fs_path(raw_dir);
    if (dir.empty()) return {};
    if (fs::is_regular_file(dir, ec)) dir = dir.parent_path();
    while (!dir.empty() && !fs::is_directory(dir, ec)) {
        const fs::path parent = dir.parent_path();
        if (parent == dir) break;
        dir = parent;
    }
    if (!dir.empty() && fs::is_directory(dir, ec)) {
        return core::fs_path_to_utf8(dir);
    }
    return {};
}

std::string resolve_ide_file_dialog_dir(const IdeApp& app, int32_t mode,
                                        const char* explicit_dir) {
    if (explicit_dir && explicit_dir[0] != '\0') {
        if (auto dir = normalize_existing_dir_utf8(explicit_dir); !dir.empty()) return dir;
    }
    const bool is_save = (mode == ALGUI_FILE_DLG_SAVE);
    const std::string& primary = is_save ? app.general_settings.last_save_dir
                                         : app.general_settings.last_open_dir;
    if (auto dir = normalize_existing_dir_utf8(primary); !dir.empty()) return dir;

    if (app.project_doc.loaded && !app.project_doc.path_utf8.empty()) {
        const auto pp = core::utf8_to_fs_path(app.project_doc.path_utf8).parent_path();
        if (auto dir = normalize_existing_dir_utf8(core::fs_path_to_utf8(pp)); !dir.empty()) {
            return dir;
        }
    }

    const std::string& secondary = is_save ? app.general_settings.last_open_dir
                                           : app.general_settings.last_save_dir;
    if (auto dir = normalize_existing_dir_utf8(secondary); !dir.empty()) return dir;
    return {};
}

void remember_ide_file_dialog_dir(IdeApp& app, int32_t mode, const std::string& chosen_utf8) {
    if (chosen_utf8.empty()) return;
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path p = core::utf8_to_fs_path(chosen_utf8);
    if (p.empty()) return;
    fs::path dir = (mode == ALGUI_FILE_DLG_FOLDER && fs::is_directory(p, ec))
                       ? p
                       : p.parent_path();
    const std::string dir_u8 = normalize_existing_dir_utf8(core::fs_path_to_utf8(dir));
    if (dir_u8.empty()) return;
    std::string& slot = (mode == ALGUI_FILE_DLG_SAVE) ? app.general_settings.last_save_dir
                                                      : app.general_settings.last_open_dir;
    if (slot == dir_u8) return;
    slot = dir_u8;
    if (!app.suppress_mru_persist) {
        (void)core::save_ide_general_settings(app.general_settings);
    }
}

#ifdef _WIN32
static std::wstring utf8_to_wide_dlg(std::string_view s) {
    if (s.empty()) return {};
    const int n = ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<size_t>(n), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

static std::string wide_to_utf8_dlg(const wchar_t* ws) {
    if (!ws || !*ws) return {};
    const int n = ::WideCharToMultiByte(CP_UTF8, 0, ws, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string out(static_cast<size_t>(n - 1), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, ws, -1, out.data(), n, nullptr, nullptr);
    return out;
}

static bool run_win32_native_file_dialog(
    alg_window owner_win,
    int32_t mode,
    const char* title,
    const char* filters,
    const char* default_ext,
    const std::string& init_dir,
    const char* initial_file,
    std::string& out_path_utf8,
    bool& out_accepted,
    std::vector<std::string>* out_multi = nullptr,
    bool allow_multi = false) {
    out_path_utf8.clear();
    out_accepted = false;

    const HRESULT co_hr = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    const bool need_uninit = SUCCEEDED(co_hr);
    if (FAILED(co_hr) && co_hr != RPC_E_CHANGED_MODE) {
        return false;
    }

    IFileDialog* dlg = nullptr;
    const CLSID clsid = (mode == ALGUI_FILE_DLG_SAVE) ? CLSID_FileSaveDialog : CLSID_FileOpenDialog;
    const IID iid = (mode == ALGUI_FILE_DLG_SAVE) ? IID_IFileSaveDialog : IID_IFileOpenDialog;
    HRESULT hr = ::CoCreateInstance(clsid, nullptr, CLSCTX_INPROC_SERVER, iid, reinterpret_cast<void**>(&dlg));
    if (FAILED(hr) || !dlg) {
        if (need_uninit) ::CoUninitialize();
        return false;
    }

    DWORD opts = 0;
    if (SUCCEEDED(dlg->GetOptions(&opts))) {
        opts |= FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST;
        if (mode == ALGUI_FILE_DLG_OPEN) {
            opts |= FOS_FILEMUSTEXIST;
            if (allow_multi) opts |= FOS_ALLOWMULTISELECT;
        } else if (mode == ALGUI_FILE_DLG_SAVE) {
            opts |= FOS_OVERWRITEPROMPT;
        } else if (mode == ALGUI_FILE_DLG_FOLDER) {
            opts |= FOS_PICKFOLDERS;
        }
        (void)dlg->SetOptions(opts);
    }

    const std::wstring wtitle = utf8_to_wide_dlg(
        (title && title[0]) ? title
                            : (mode == ALGUI_FILE_DLG_SAVE   ? "另存为"
                             : mode == ALGUI_FILE_DLG_FOLDER ? "选择文件夹"
                                                             : "打开文件"));
    if (!wtitle.empty()) {
        (void)dlg->SetTitle(wtitle.c_str());
    }

    if (!init_dir.empty()) {
        const std::wstring wdir = utf8_to_wide_dlg(init_dir);
        if (!wdir.empty()) {
            IShellItem* folder = nullptr;
            if (SUCCEEDED(::SHCreateItemFromParsingName(wdir.c_str(), nullptr, IID_PPV_ARGS(&folder))) && folder) {
                (void)dlg->SetFolder(folder);
                folder->Release();
            }
        }
    }

    std::vector<std::pair<std::wstring, std::wstring>> filter_storage;
    std::vector<COMDLG_FILTERSPEC> filter_specs;
    if (mode != ALGUI_FILE_DLG_FOLDER) {
        const std::string fstr = (filters && filters[0])
            ? std::string(filters)
            : std::string("易语言源码 (*.e;*.ec)|*.e;*.ec|所有文件 (*.*)|*.*");
        size_t pos = 0;
        while (pos < fstr.size()) {
            const size_t p1 = fstr.find('|', pos);
            if (p1 == std::string::npos) break;
            const size_t p2 = fstr.find('|', p1 + 1);
            const std::string name = fstr.substr(pos, p1 - pos);
            const std::string spec = (p2 == std::string::npos) ? fstr.substr(p1 + 1) : fstr.substr(p1 + 1, p2 - p1 - 1);
            if (!name.empty() && !spec.empty()) {
                filter_storage.emplace_back(utf8_to_wide_dlg(name), utf8_to_wide_dlg(spec));
            }
            if (p2 == std::string::npos) break;
            pos = p2 + 1;
        }
        if (!filter_storage.empty()) {
            filter_specs.reserve(filter_storage.size());
            for (const auto& kv : filter_storage) {
                filter_specs.push_back({kv.first.c_str(), kv.second.c_str()});
            }
            (void)dlg->SetFileTypes(static_cast<UINT>(filter_specs.size()), filter_specs.data());
            (void)dlg->SetFileTypeIndex(1);
        }
    }

    if (mode == ALGUI_FILE_DLG_SAVE) {
        if (initial_file && initial_file[0]) {
            const std::wstring wfile = utf8_to_wide_dlg(initial_file);
            if (!wfile.empty()) (void)dlg->SetFileName(wfile.c_str());
        }
        std::string ext = (default_ext && default_ext[0]) ? std::string(default_ext) : std::string{};
        if (!ext.empty() && ext.front() == '.') ext.erase(0, 1);
        if (ext.empty() && !filter_storage.empty()) {
            const std::string spec0 = wide_to_utf8_dlg(filter_storage.front().second.c_str());
            if (spec0.rfind("*.", 0) == 0 && spec0.find(';') == std::string::npos && spec0 != "*.*") {
                ext = spec0.substr(2);
            }
        }
        if (!ext.empty()) {
            const std::wstring wext = utf8_to_wide_dlg(ext);
            if (!wext.empty()) (void)dlg->SetDefaultExtension(wext.c_str());
        }
    }

    HWND owner_hwnd = owner_win ? static_cast<HWND>(alg_window_native_handle(owner_win)) : nullptr;
    hr = dlg->Show(owner_hwnd);
    if (SUCCEEDED(hr)) {
        if (allow_multi && out_multi) {
            out_multi->clear();
            IFileOpenDialog* fop = nullptr;
            if (SUCCEEDED(dlg->QueryInterface(IID_PPV_ARGS(&fop))) && fop) {
                IShellItemArray* arr = nullptr;
                if (SUCCEEDED(fop->GetResults(&arr)) && arr) {
                    DWORD count = 0;
                    if (SUCCEEDED(arr->GetCount(&count))) {
                        for (DWORD i = 0; i < count; ++i) {
                            IShellItem* it = nullptr;
                            if (SUCCEEDED(arr->GetItemAt(i, &it)) && it) {
                                PWSTR psz = nullptr;
                                if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &psz)) && psz) {
                                    std::string p = wide_to_utf8_dlg(psz);
                                    if (!p.empty()) out_multi->push_back(std::move(p));
                                    ::CoTaskMemFree(psz);
                                }
                                it->Release();
                            }
                        }
                    }
                    arr->Release();
                }
                fop->Release();
            }
            if (!out_multi->empty()) {
                out_path_utf8 = out_multi->front();
                out_accepted = true;
            }
        } else {
            IShellItem* item = nullptr;
            if (SUCCEEDED(dlg->GetResult(&item)) && item) {
                PWSTR psz = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &psz)) && psz) {
                    out_path_utf8 = wide_to_utf8_dlg(psz);
                    out_accepted = !out_path_utf8.empty();
                    ::CoTaskMemFree(psz);
                }
                item->Release();
            }
        }
    }

    dlg->Release();
    if (need_uninit) ::CoUninitialize();
    return true;
}
#endif

std::unique_ptr<DialogSession> open_ide_file_dialog(
    IdeApp& app, int32_t mode, const char* title, const char* filters,
    std::function<void(const std::string&)> on_accept, bool show,
    alg_window custom_owner,
    std::function<void()> on_cancel,
    const char* default_ext,
    const char* initial_dir,
    const char* initial_file) {
    const std::string init_dir = resolve_ide_file_dialog_dir(app, mode, initial_dir);
#ifdef _WIN32
    // Windows 下交互模式统一使用系统原生现代文件/目录对话框（完整支持新建文件夹、快速访问、搜索与覆写提示）；
    // Linux 及无头自检（show == false）继续沿用 AlGUI 内置文件对话框。
    if (show) {
        std::string chosen;
        bool accepted = false;
        if (run_win32_native_file_dialog(custom_owner ? custom_owner : app.window, mode, title, filters,
                                         default_ext, init_dir, initial_file, chosen, accepted)) {
            if (accepted) {
                remember_ide_file_dialog_dir(app, mode, chosen);
                if (on_accept) {
                    defer_ui_task(app, [cb = std::move(on_accept), chosen]() mutable { cb(chosen); });
                } else {
                    log_out(app, ALG_CONSOLE_INFO,
                            std::string(mode == ALGUI_FILE_DLG_SAVE ? "另存为: " : "打开文件: ") + chosen);
                }
            } else if (on_cancel) {
                defer_ui_task(app, [cb = std::move(on_cancel)]() mutable { cb(); });
            }
            return nullptr;
        }
    }
#endif
    uint32_t flags = (mode == ALGUI_FILE_DLG_OPEN)   ? ALG_OFN_FILEMUSTEXIST
                   : (mode == ALGUI_FILE_DLG_SAVE)   ? ALG_OFN_OVERWRITEPROMPT
                                                     : ALG_OFN_PATHMUSTEXIST;
    int32_t dw = 680, dh = 460;
    algui_file_dialog_measure(flags, &dw, &dh);
    auto sess = create_modal_dialog_shell(app.engine, custom_owner ? custom_owner : app.window,
                                          title ? title : (mode == ALGUI_FILE_DLG_SAVE ? "另存为" : "打开程序"),
                                          dw, dh, /*resizable=*/true);
    if (!sess) return nullptr;

    struct Ctx {
        IdeApp* app = nullptr;
        DialogSession* sess = nullptr;
        int32_t mode = 0;
        std::function<void(const std::string&)> on_accept;
        std::function<void()> on_cancel;
    };
    auto* ctx = new Ctx{&app, sess.get(), mode, std::move(on_accept), std::move(on_cancel)};
    sess->cleanup = [ctx] { delete ctx; };

    alg_widget root = alg_window_root(sess->win);
    alg_file_dialog_desc desc{};
    desc.struct_size = sizeof(desc);
    desc.mode = mode;
    desc.flags = flags;
    desc.title_utf8 = title;
    desc.initial_dir_utf8 = init_dir.empty() ? nullptr : init_dir.c_str();
    desc.initial_file_utf8 = (initial_file && initial_file[0]) ? initial_file : nullptr;
    desc.filters_utf8 = filters ? filters : "易语言源码 (*.e;*.ec)|*.e;*.ec|所有文件 (*.*)|*.*";
    desc.default_ext_utf8 = default_ext;
    desc.view_mode = -1;

    alg_widget fd = algui_file_dialog_create(
        root, &desc,
        [](alg_widget, const alg_file_dialog_result* res, void* u) {
            auto* c = static_cast<Ctx*>(u);
            if (!c) return;
            const bool accepted = (res && res->accepted && res->path_utf8[0] != '\0');
            const std::string chosen = accepted ? std::string(res->path_utf8) : std::string{};
            auto accept_cb = c->on_accept;
            auto cancel_cb = c->on_cancel;
            IdeApp* a = c->app;
            const int32_t m = c->mode;
            if (c->sess) c->sess->request_close();
            if (accepted) {
                if (a) remember_ide_file_dialog_dir(*a, m, chosen);
                if (accept_cb) {
                    accept_cb(chosen);
                } else if (a) {
                    log_out(*a, ALG_CONSOLE_INFO,
                            std::string(m == ALGUI_FILE_DLG_SAVE ? "另存为: " : "打开文件: ") + chosen);
                }
            } else if (cancel_cb) {
                cancel_cb();
            }
        },
        ctx);
    if (!fd) return nullptr;

    // 显式注入 Open-EasyCore 暗色 / 亮色主题（file_dialog_ctl 需要显式设 bg/fg/border）
    const bool lt = active_light_theme();
    alg_widget_set_style_color_all(fd, ALG_STYLE_BACKGROUND, lt ? alg_color{243, 243, 247, 255} : alg_color{32, 32, 32, 255});
    alg_widget_set_style_color_all(fd, ALG_STYLE_TEXT_COLOR, lt ? alg_color{30, 30, 36, 255} : alg_color{228, 228, 228, 255});
    alg_widget_set_style_color_all(fd, ALG_STYLE_BORDER_COLOR, lt ? alg_color{210, 210, 218, 255} : alg_color{58, 58, 58, 255});
    alg_widget_set_style_color_all(fd, ALGUI_STYLE_FILD_SURFACE, lt ? alg_color{255, 255, 255, 255} : alg_color{42, 42, 42, 255});
    alg_widget_set_style_color_all(fd, ALGUI_STYLE_FILD_BUTTON_BG, lt ? alg_color{255, 255, 255, 255} : alg_color{50, 50, 50, 255});
    alg_widget_set_style_color_all(fd, ALGUI_STYLE_FILD_ACCENT, lt ? alg_color{99, 82, 220, 255} : alg_color{113, 96, 232, 255});
    for (int p : {ALGUI_FILE_DLG_PART_LOCATION, ALGUI_FILE_DLG_PART_FILTER}) {
        if (auto cmb = algui_file_dialog_part(fd, p)) {
            alg_widget_set_style_color_all(cmb, ALGUI_STYLE_COMBO_ARROW,
                                           lt ? alg_color{90, 90, 102, 255} : alg_color{176, 176, 176, 255});
        }
    }
    if (auto ed = algui_file_dialog_part(fd, ALGUI_FILE_DLG_PART_FILENAME)) {
        alg_widget_set_style_color_all(ed, ALGUI_STYLE_CARET_COLOR,
                                       lt ? alg_color{83, 66, 204, 255} : alg_color{145, 132, 238, 255});
        alg_widget_set_style_color_all(ed, ALGUI_STYLE_SELECTION_COLOR,
                                       lt ? alg_color{228, 223, 249, 255} : alg_color{59, 51, 96, 255});
    }

    const alg_rect rb = alg_widget_get_bounds(root);
    alg_widget_set_bounds(fd, &rb);
    alg_window_on_resize(
        sess->win,
        [](alg_window, float w, float h, void* u) {
            if (auto dlg = alg_widget_from_user(u)) {
                const alg_rect r{0.0f, 0.0f, w, h};
                alg_widget_set_bounds(dlg, &r);
            }
        },
        alg_widget_to_user(fd));

    if (show) {
        finalize_and_show_dialog(std::move(sess), true);
        return nullptr;
    }
    return sess;
}

std::unique_ptr<DialogSession> open_ide_file_dialog_multi(
    IdeApp& app, int32_t mode, const char* title, const char* filters,
    std::function<void(const std::vector<std::string>&)> on_accept, bool show,
    alg_window custom_owner,
    std::function<void()> on_cancel,
    const char* default_ext,
    const char* initial_dir,
    const char* initial_file) {
    const std::string init_dir = resolve_ide_file_dialog_dir(app, mode, initial_dir);
#ifdef _WIN32
    // Windows 下交互模式统一使用系统原生现代文件/目录对话框（完整支持新建文件夹、快速访问、搜索与覆写提示）；
    // Linux 及无头自检（show == false）继续沿用 AlGUI 内置文件对话框。
    if (show) {
        std::string chosen;
        bool accepted = false;
        std::vector<std::string> chosen_multi;
        if (run_win32_native_file_dialog(custom_owner ? custom_owner : app.window, mode, title, filters,
                                         default_ext, init_dir, initial_file, chosen, accepted,
                                         &chosen_multi, true)) {
            if (accepted && !chosen_multi.empty()) {
                remember_ide_file_dialog_dir(app, mode, chosen_multi.front());
                if (on_accept) {
                    defer_ui_task(app, [cb = std::move(on_accept), chosen_multi]() mutable { cb(chosen_multi); });
                } else {
                    log_out(app, ALG_CONSOLE_INFO,
                            std::string(mode == ALGUI_FILE_DLG_SAVE ? "另存为: " : "打开文件: ") + chosen_multi.front());
                }
            } else if (on_cancel) {
                defer_ui_task(app, [cb = std::move(on_cancel)]() mutable { cb(); });
            }
            return nullptr;
        }
    }
#endif
    uint32_t flags = (mode == ALGUI_FILE_DLG_OPEN)   ? ALG_OFN_FILEMUSTEXIST
                   : (mode == ALGUI_FILE_DLG_SAVE)   ? ALG_OFN_OVERWRITEPROMPT
                                                     : ALG_OFN_PATHMUSTEXIST;
    if (mode == ALGUI_FILE_DLG_OPEN) flags |= ALG_OFN_ALLOWMULTISELECT;
    int32_t dw = 680, dh = 460;
    algui_file_dialog_measure(flags, &dw, &dh);
    auto sess = create_modal_dialog_shell(app.engine, custom_owner ? custom_owner : app.window,
                                          title ? title : (mode == ALGUI_FILE_DLG_SAVE ? "另存为" : "打开程序"),
                                          dw, dh, /*resizable=*/true);
    if (!sess) return nullptr;

    struct Ctx {
        IdeApp* app = nullptr;
        DialogSession* sess = nullptr;
        int32_t mode = 0;
        std::function<void(const std::vector<std::string>&)> on_accept;
        std::function<void()> on_cancel;
    };
    auto* ctx = new Ctx{&app, sess.get(), mode, std::move(on_accept), std::move(on_cancel)};
    sess->cleanup = [ctx] { delete ctx; };

    alg_widget root = alg_window_root(sess->win);
    alg_file_dialog_desc desc{};
    desc.struct_size = sizeof(desc);
    desc.mode = mode;
    desc.flags = flags;
    desc.title_utf8 = title;
    desc.initial_dir_utf8 = init_dir.empty() ? nullptr : init_dir.c_str();
    desc.initial_file_utf8 = (initial_file && initial_file[0]) ? initial_file : nullptr;
    desc.filters_utf8 = filters ? filters : "易语言源码 (*.e;*.ec)|*.e;*.ec|所有文件 (*.*)|*.*";
    desc.default_ext_utf8 = default_ext;
    desc.view_mode = -1;

    alg_widget fd = algui_file_dialog_create(
        root, &desc,
        [](alg_widget fd_w, const alg_file_dialog_result* res, void* u) {
            auto* c = static_cast<Ctx*>(u);
            if (!c) return;
            const bool accepted = (res && res->accepted);
            std::vector<std::string> chosen;
            if (accepted) {
                const int32_t cnt = fd_w ? algui_file_dialog_selected_count(fd_w) : 0;
                for (int32_t i = 0; i < cnt; ++i) {
                    char buf[1024]{};
                    if (algui_file_dialog_selected_path(fd_w, i, buf, sizeof(buf)) > 0 && buf[0]) {
                        chosen.emplace_back(buf);
                    }
                }
                if (chosen.empty() && res->path_utf8[0] != '\0') chosen.emplace_back(res->path_utf8);
            }
            auto accept_cb = c->on_accept;
            auto cancel_cb = c->on_cancel;
            IdeApp* a = c->app;
            const int32_t m = c->mode;
            if (c->sess) c->sess->request_close();
            if (accepted && !chosen.empty()) {
                if (a) remember_ide_file_dialog_dir(*a, m, chosen.front());
                if (accept_cb) {
                    accept_cb(chosen);
                } else if (a) {
                    log_out(*a, ALG_CONSOLE_INFO,
                            std::string(m == ALGUI_FILE_DLG_SAVE ? "另存为: " : "打开文件: ") + chosen.front());
                }
            } else if (cancel_cb) {
                cancel_cb();
            }
        },
        ctx);
    if (!fd) return nullptr;

    // 显式注入 Open-EasyCore 暗色 / 亮色主题（file_dialog_ctl 需要显式设 bg/fg/border）
    const bool lt = active_light_theme();
    alg_widget_set_style_color_all(fd, ALG_STYLE_BACKGROUND, lt ? alg_color{243, 243, 247, 255} : alg_color{32, 32, 32, 255});
    alg_widget_set_style_color_all(fd, ALG_STYLE_TEXT_COLOR, lt ? alg_color{30, 30, 36, 255} : alg_color{228, 228, 228, 255});
    alg_widget_set_style_color_all(fd, ALG_STYLE_BORDER_COLOR, lt ? alg_color{210, 210, 218, 255} : alg_color{58, 58, 58, 255});
    alg_widget_set_style_color_all(fd, ALGUI_STYLE_FILD_SURFACE, lt ? alg_color{255, 255, 255, 255} : alg_color{42, 42, 42, 255});
    alg_widget_set_style_color_all(fd, ALGUI_STYLE_FILD_BUTTON_BG, lt ? alg_color{255, 255, 255, 255} : alg_color{50, 50, 50, 255});
    alg_widget_set_style_color_all(fd, ALGUI_STYLE_FILD_ACCENT, lt ? alg_color{99, 82, 220, 255} : alg_color{113, 96, 232, 255});
    for (int p : {ALGUI_FILE_DLG_PART_LOCATION, ALGUI_FILE_DLG_PART_FILTER}) {
        if (auto cmb = algui_file_dialog_part(fd, p)) {
            alg_widget_set_style_color_all(cmb, ALGUI_STYLE_COMBO_ARROW,
                                           lt ? alg_color{90, 90, 102, 255} : alg_color{176, 176, 176, 255});
        }
    }
    if (auto ed = algui_file_dialog_part(fd, ALGUI_FILE_DLG_PART_FILENAME)) {
        alg_widget_set_style_color_all(ed, ALGUI_STYLE_CARET_COLOR,
                                       lt ? alg_color{83, 66, 204, 255} : alg_color{145, 132, 238, 255});
        alg_widget_set_style_color_all(ed, ALGUI_STYLE_SELECTION_COLOR,
                                       lt ? alg_color{228, 223, 249, 255} : alg_color{59, 51, 96, 255});
    }

    const alg_rect rb = alg_widget_get_bounds(root);
    alg_widget_set_bounds(fd, &rb);
    alg_window_on_resize(
        sess->win,
        [](alg_window, float w, float h, void* u) {
            if (auto dlg = alg_widget_from_user(u)) {
                const alg_rect r{0.0f, 0.0f, w, h};
                alg_widget_set_bounds(dlg, &r);
            }
        },
        alg_widget_to_user(fd));

    if (show) {
        finalize_and_show_dialog(std::move(sess), true);
        return nullptr;
    }
    return sess;
}

} // namespace easycore_ide
