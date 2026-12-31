#include "../../branding/product.h"
#include "ide_app.hpp"
#include "ide_core/ide_smart_var.hpp"
#include "ide_core/ide_color_share.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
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

static int32_t dialog_number_value(alg_widget w) {
    // 数字框的真实值：优先读内嵌编辑框文本（用户直接键入后未失焦也能拿到），否则回退控件内部值
    const int32_t fallback = algui_number_box_get(w);
    if (!w) return fallback;
    alg_widget ed = algui_number_box_edit(w);
    if (!ed) return fallback;
    const char* raw = alg_widget_get_text(ed);
    if (!raw || !*raw) return fallback;
    std::string s;
    for (const char* p = raw; *p; ++p) {
        if (*p == ',' || *p == ' ' || *p == '\t') continue;
        s.push_back(*p);
    }
    if (s.empty()) return fallback;
    char* end = nullptr;
    const long n = std::strtol(s.c_str(), &end, 10);
    if (end && *end == '\0') return static_cast<int32_t>(n);
    return fallback;
}

// 本头由 main.cpp 在定义 IdeApp / log_out / sync_native_form / TreeModelData 之后 include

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


std::unique_ptr<DialogSession> open_ide_find_replace_dialog(IdeApp& app, bool replace_mode,
                                                                   bool show) {
    const int32_t mode = replace_mode ? ALGUI_FR_MODE_REPLACE : ALGUI_FR_MODE_FIND;
    int32_t dw = 440, dh = replace_mode ? 196 : 156;
    algui_find_replace_measure(mode, &dw, &dh);
    auto sess = create_modal_dialog_shell(app.engine, app.window,
                                          replace_mode ? "寻找替换" : "寻找", dw, dh, false);
    if (!sess) return nullptr;

    struct Ctx {
        IdeApp* app = nullptr;
        DialogSession* sess = nullptr;
        int32_t cursor_byte = 0;
    };
    auto* ctx = new Ctx{&app, sess.get(), 0};
    sess->cleanup = [ctx] { delete ctx; };

    alg_find_replace_desc init{};
    init.struct_size = sizeof(init);
    init.mode = mode;
    init.flags = app.last_find_flags | ALG_FR_DOWN;
    const std::string seed_q = suggest_find_seed_text(app);
    std::snprintf(init.find_utf8, sizeof(init.find_utf8), "%s", seed_q.c_str());
    if (!app.last_replace_text.empty()) {
        std::snprintf(init.replace_utf8, sizeof(init.replace_utf8), "%s", app.last_replace_text.c_str());
    }

    alg_widget root = alg_window_root(sess->win);
    alg_widget fr = algui_find_replace_create(
        root, &init,
        [](alg_widget fr_w, const alg_find_replace_desc* st, void* u) -> int32_t {
            auto* c = static_cast<Ctx*>(u);
            if (!c || !st || !c->app) return 0;
            if ((st->flags & ALG_FR_DIALOGTERM) != 0u) {
                if (c->sess) c->sess->request_close();
                return 0;
            }
            const std::string q = st->find_utf8;
            if ((st->flags & ALG_FR_FINDNEXT) != 0u) {
                if (q.empty()) return 0;
                const bool hit = find_in_editor_ex(*c->app, 0, q, st->flags, /*allow_same_cell=*/false);
                if (!hit) {
                    log_out(*c->app, ALG_CONSOLE_WARN, "未找到更多匹配项：“" + q + "”");
                    if (alg_widget ed = algui_find_replace_part(fr_w, ALGUI_FR_PART_FIND_EDIT)) {
                        algui_edit_box_shake(ed);
                    }
                }
                return hit ? 1 : 0;
            }
            if ((st->flags & ALG_FR_REPLACE) != 0u) {
                if (q.empty()) return 0;
                const bool hit = replace_current_in_editor(*c->app, 0, q, st->replace_utf8, st->flags);
                if (!hit) {
                    if (alg_widget ed = algui_find_replace_part(fr_w, ALGUI_FR_PART_FIND_EDIT)) {
                        algui_edit_box_shake(ed);
                    }
                }
                return hit ? 1 : 0;
            }
            if ((st->flags & ALG_FR_REPLACEALL) != 0u) {
                if (q.empty()) return 0;
                const int replaced = replace_all_in_editor(*c->app, 0, q, st->replace_utf8, st->flags);
                if (replaced <= 0) {
                    if (alg_widget ed = algui_find_replace_part(fr_w, ALGUI_FR_PART_FIND_EDIT)) {
                        algui_edit_box_shake(ed);
                    }
                }
                return replaced > 0 ? 1 : 0;
            }
            return 0;
        },
        ctx);
    if (!fr) return nullptr;

    const bool lt = active_light_theme();
    alg_widget_set_style_color_all(fr, ALG_STYLE_BACKGROUND, lt ? alg_color{243, 243, 247, 255} : alg_color{32, 32, 32, 255});
    alg_widget_set_style_color_all(fr, ALG_STYLE_TEXT_COLOR, lt ? alg_color{30, 30, 36, 255} : alg_color{228, 228, 228, 255});
    alg_widget_set_style_color_all(fr, ALG_STYLE_BORDER_COLOR, lt ? alg_color{204, 204, 214, 255} : alg_color{58, 58, 58, 255});
    alg_widget_set_style_color_all(fr, ALGUI_STYLE_FR_SURFACE, lt ? alg_color{255, 255, 255, 255} : alg_color{43, 43, 43, 255});
    alg_widget_set_style_color_all(fr, ALGUI_STYLE_FR_BUTTON_BG, lt ? alg_color{255, 255, 255, 255} : alg_color{50, 50, 50, 255});
    alg_widget_set_style_color_all(fr, ALGUI_STYLE_FR_ACCENT, lt ? alg_color{99, 82, 220, 255} : alg_color{113, 96, 232, 255});
    if (alg_widget find_ed = algui_find_replace_part(fr, ALGUI_FR_PART_FIND_EDIT)) {
        alg_widget_set_style_number(find_ed, ALGUI_STYLE_SEARCH_MODE, 1.0f, ALG_STYLE_ANY_STATE);
        algui_edit_box_set_placeholder(find_ed, "输入查找内容...");
    }
    algui_find_replace_resize_to_content(fr);

    if (show) {
        finalize_and_show_dialog(std::move(sess), true);
        return nullptr;
    }
    return sess;
}

std::unique_ptr<DialogSession> open_ide_font_dialog(IdeApp& app, bool show,
                                                           std::function<void()> on_updated,
                                                           alg_window custom_owner) {
    int32_t dw = 502, dh = 392;
    algui_font_dialog_measure(&dw, &dh);
    auto sess = create_modal_dialog_shell(app.engine, custom_owner ? custom_owner : app.window,
                                          "字体选择", dw, dh, false);
    if (!sess) return nullptr;

    struct Ctx {
        IdeApp* app = nullptr;
        DialogSession* sess = nullptr;
        std::function<void()> on_updated;
    };
    auto* ctx = new Ctx{&app, sess.get(), std::move(on_updated)};
    sess->cleanup = [ctx] { delete ctx; };

    alg_widget root = alg_window_root(sess->win);
    const alg_rect rb = alg_widget_get_bounds(root);
    alg_popup_desc pd{};
    pd.struct_size = sizeof(pd);
    pd.owner = root;
    pd.x = rb.x;
    pd.y = rb.y;
    pd.w = rb.w;
    pd.h = rb.h;
    pd.close_on_outside = 0;
    alg_widget panel = algui_popup_open(&pd);
    if (!panel) return nullptr;
    sess->popup_panel = panel;
    const bool lt = active_light_theme();
    alg_widget_set_style_color_all(panel, ALGUI_STYLE_POPUP_BG, lt ? alg_color{243, 243, 247, 255} : alg_color{32, 32, 32, 255});
    alg_widget_set_style_color_all(panel, ALGUI_STYLE_POPUP_BORDER, {0, 0, 0, 0});
    alg_widget_set_style_number(panel, ALGUI_STYLE_POPUP_RADIUS, 0.0f, ALG_STYLE_ANY_STATE);

    alg_font_desc init{};
    init.struct_size = sizeof(init);
    const std::string& cur_fam = app.editor_settings.font_family.empty()
                                     ? std::string(core::default_ide_code_font_family())
                                     : app.editor_settings.font_family;
    std::snprintf(init.family_utf8, sizeof(init.family_utf8), "%s", cur_fam.c_str());
    // 按 96 DPI 换算像素字号 -> 十分之一磅（12px -> 90 即 9pt 小五；与 font_dialog_ctl.cpp 一致）
    init.point_size10 = std::clamp(static_cast<int32_t>(std::lround(app.editor_settings.font_size * 720.0 / 96.0)),
                                   60, 360);
    init.weight = app.editor_settings.font_weight;
    init.italic = app.editor_settings.font_italic ? 1 : 0;
    init.flags = ALG_FONT_EFFECTS | ALG_FONT_APPLY | ALG_FONT_CHINESE_SIZE;
    init.color = lt ? alg_color{30, 30, 36, 255} : alg_color{228, 228, 228, 255};

    alg_widget fd = algui_font_dialog_create(
        panel, &init,
        [](alg_widget, int32_t ev, const alg_font_desc* res, void* u) {
            auto* c = static_cast<Ctx*>(u);
            if (!c) return;
            if ((ev == ALGUI_FONT_DIALOG_OK || ev == ALGUI_FONT_DIALOG_APPLY) && res) {
                const int px = std::clamp(
                    static_cast<int>(std::lround(static_cast<double>(res->point_size10) * 96.0 / 720.0)),
                    core::kMinIdeCodeFontSize, core::kMaxIdeCodeFontSize);
                if (res->family_utf8[0] != '\0') {
                    c->app->editor_settings.font_family = res->family_utf8;
                }
                c->app->editor_settings.font_size = px;
                c->app->editor_settings.font_weight = std::clamp(res->weight, 100, 900);
                c->app->editor_settings.font_italic = (res->italic != 0);
                apply_code_editor_settings(*c->app);
                (void)core::save_ide_editor_settings(c->app->editor_settings);
                if (c->on_updated) c->on_updated();
                log_out(*c->app, ALG_CONSOLE_INFO,
                        std::string("代码编辑器字体已更新: ") + c->app->editor_settings.font_family + " " +
                            std::to_string(px) + "px");
            }
            if (ev == ALGUI_FONT_DIALOG_OK || ev == ALGUI_FONT_DIALOG_CANCEL) {
                if (c->sess) {
                    c->sess->popup_panel = 0; // font_dialog 紧接着会自动关闭顶层弹层
                    c->sess->request_close();
                }
            }
        },
        ctx);
    if (!fd) return nullptr;

    alg_widget_set_style_color_all(fd, ALG_STYLE_BACKGROUND, lt ? alg_color{243, 243, 247, 255} : alg_color{32, 32, 32, 255});
    alg_widget_set_style_color_all(fd, ALG_STYLE_TEXT_COLOR, lt ? alg_color{30, 30, 36, 255} : alg_color{228, 228, 228, 255});
    alg_widget_set_style_color_all(fd, ALG_STYLE_BORDER_COLOR, lt ? alg_color{204, 204, 214, 255} : alg_color{58, 58, 58, 255});
    alg_widget_set_style_color_all(fd, ALGUI_STYLE_FD_SURFACE, lt ? alg_color{255, 255, 255, 255} : alg_color{43, 43, 43, 255});
    alg_widget_set_style_color_all(fd, ALGUI_STYLE_FD_BUTTON_BG, lt ? alg_color{255, 255, 255, 255} : alg_color{50, 50, 50, 255});
    alg_widget_set_style_color_all(fd, ALGUI_STYLE_FD_ACCENT, lt ? alg_color{99, 82, 220, 255} : alg_color{113, 96, 232, 255});
    algui_font_dialog_resize_to_content(fd);

    alg_widget_on_key(
        root,
        [](alg_widget, int32_t key, int32_t, int32_t, int32_t, void* u) -> int32_t {
            if (key == ALG_KEY_ESCAPE) {
                if (auto* s = static_cast<DialogSession*>(u)) s->request_close();
                return 1;
            }
            return 0;
        },
        sess.get());

    if (show) {
        finalize_and_show_dialog(std::move(sess), true);
        return nullptr;
    }
    return sess;
}

std::unique_ptr<DialogSession> open_hint_table_font_dialog(IdeApp& app, bool show,
                                                           std::function<void()> on_updated,
                                                           alg_window custom_owner) {
    int32_t dw = 502, dh = 392;
    algui_font_dialog_measure(&dw, &dh);
    auto sess = create_modal_dialog_shell(app.engine, custom_owner ? custom_owner : app.window,
                                          "提示表格字体", dw, dh, false);
    if (!sess) return nullptr;

    struct Ctx {
        IdeApp* app = nullptr;
        DialogSession* sess = nullptr;
        std::function<void()> on_updated;
    };
    auto* ctx = new Ctx{&app, sess.get(), std::move(on_updated)};
    sess->cleanup = [ctx] { delete ctx; };

    alg_widget root = alg_window_root(sess->win);
    const alg_rect rb = alg_widget_get_bounds(root);
    alg_popup_desc pd{};
    pd.struct_size = sizeof(pd);
    pd.owner = root;
    pd.x = rb.x;
    pd.y = rb.y;
    pd.w = rb.w;
    pd.h = rb.h;
    pd.close_on_outside = 0;
    alg_widget panel = algui_popup_open(&pd);
    if (!panel) return nullptr;
    sess->popup_panel = panel;
    const bool lt = active_light_theme();
    alg_widget_set_style_color_all(panel, ALGUI_STYLE_POPUP_BG, lt ? alg_color{243, 243, 247, 255} : alg_color{32, 32, 32, 255});
    alg_widget_set_style_color_all(panel, ALGUI_STYLE_POPUP_BORDER, {0, 0, 0, 0});
    alg_widget_set_style_number(panel, ALGUI_STYLE_POPUP_RADIUS, 0.0f, ALG_STYLE_ANY_STATE);

    alg_font_desc init{};
    init.struct_size = sizeof(init);
    const std::string& cur_fam = app.general_settings.hint_table_font_family.empty()
                                     ? std::string(core::default_ide_hint_table_font_family())
                                     : app.general_settings.hint_table_font_family;
    std::snprintf(init.family_utf8, sizeof(init.family_utf8), "%s", cur_fam.c_str());
    init.point_size10 = std::clamp(static_cast<int32_t>(std::lround(app.general_settings.hint_table_font_size * 720.0 / 96.0)),
                                   60, 360);
    init.flags = ALG_FONT_APPLY | ALG_FONT_CHINESE_SIZE;

    alg_widget fd = algui_font_dialog_create(
        panel, &init,
        [](alg_widget, int32_t ev, const alg_font_desc* res, void* u) {
            auto* c = static_cast<Ctx*>(u);
            if (!c) return;
            if ((ev == ALGUI_FONT_DIALOG_OK || ev == ALGUI_FONT_DIALOG_APPLY) && res) {
                const int px = std::clamp(
                    static_cast<int>(std::lround(static_cast<double>(res->point_size10) * 96.0 / 720.0)),
                    8, 32);
                auto& g = c->app->general_settings;
                if (res->family_utf8[0] != '\0') {
                    g.hint_table_font_family = res->family_utf8;
                }
                g.hint_table_font_size = px;
                std::string err;
                if (!core::save_ide_general_settings(g, &err)) {
                    log_out(*c->app, ALG_CONSOLE_WARN, "保存提示表格字体失败：" + err);
                }
                hint_table_refresh_settings(*c->app);
                if (c->app->window) alg_widget_invalidate(alg_window_root(c->app->window));
                if (c->on_updated) c->on_updated();
                log_out(*c->app, ALG_CONSOLE_INFO,
                        std::string("提示表格字体已更新: ") + g.hint_table_font_family + " " +
                            std::to_string(px) + "px");
            }
            if (ev == ALGUI_FONT_DIALOG_OK || ev == ALGUI_FONT_DIALOG_CANCEL) {
                if (c->sess) {
                    c->sess->popup_panel = 0; // font_dialog 紧接着会自动关闭顶层弹层
                    c->sess->request_close();
                }
            }
        },
        ctx);
    if (!fd) return nullptr;

    alg_widget_set_style_color_all(fd, ALG_STYLE_BACKGROUND, lt ? alg_color{243, 243, 247, 255} : alg_color{32, 32, 32, 255});
    alg_widget_set_style_color_all(fd, ALG_STYLE_TEXT_COLOR, lt ? alg_color{30, 30, 36, 255} : alg_color{228, 228, 228, 255});
    alg_widget_set_style_color_all(fd, ALG_STYLE_BORDER_COLOR, lt ? alg_color{204, 204, 214, 255} : alg_color{58, 58, 58, 255});
    alg_widget_set_style_color_all(fd, ALGUI_STYLE_FD_SURFACE, lt ? alg_color{255, 255, 255, 255} : alg_color{43, 43, 43, 255});
    alg_widget_set_style_color_all(fd, ALGUI_STYLE_FD_BUTTON_BG, lt ? alg_color{255, 255, 255, 255} : alg_color{50, 50, 50, 255});
    alg_widget_set_style_color_all(fd, ALGUI_STYLE_FD_ACCENT, lt ? alg_color{99, 82, 220, 255} : alg_color{113, 96, 232, 255});
    algui_font_dialog_resize_to_content(fd);

    alg_widget_on_key(
        root,
        [](alg_widget, int32_t key, int32_t, int32_t, int32_t, void* u) -> int32_t {
            if (key == ALG_KEY_ESCAPE) {
                if (auto* s = static_cast<DialogSession*>(u)) s->request_close();
                return 1;
            }
            return 0;
        },
        sess.get());

    if (show) {
        finalize_and_show_dialog(std::move(sess), true);
        return nullptr;
    }
    return sess;
}

std::unique_ptr<DialogSession> open_unit_font_dialog(
    IdeApp& app, const std::string& title_utf8,
    const fne_codec::UnitFontSpec& init_spec,
    std::function<void(const fne_codec::UnitFontSpec&)> on_apply,
    bool show) {
    int32_t dw = 502, dh = 392;
    algui_font_dialog_measure(&dw, &dh);
    auto sess = create_modal_dialog_shell(
        app.engine, app.window, title_utf8.empty() ? "组件字体选择" : title_utf8.c_str(), dw, dh, false);
    if (!sess) return nullptr;

    struct Ctx {
        DialogSession* sess = nullptr;
        std::function<void(const fne_codec::UnitFontSpec&)> on_apply;
    };
    auto* ctx = new Ctx{sess.get(), std::move(on_apply)};
    sess->cleanup = [ctx] { delete ctx; };

    alg_widget root = alg_window_root(sess->win);
    const alg_rect rb = alg_widget_get_bounds(root);
    alg_popup_desc pd{};
    pd.struct_size = sizeof(pd);
    pd.owner = root;
    pd.x = rb.x;
    pd.y = rb.y;
    pd.w = rb.w;
    pd.h = rb.h;
    pd.close_on_outside = 0;
    alg_widget panel = algui_popup_open(&pd);
    if (!panel) return nullptr;
    sess->popup_panel = panel;
    const bool lt = active_light_theme();
    alg_widget_set_style_color_all(panel, ALGUI_STYLE_POPUP_BG, lt ? alg_color{243, 243, 247, 255} : alg_color{32, 32, 32, 255});
    alg_widget_set_style_color_all(panel, ALGUI_STYLE_POPUP_BORDER, {0, 0, 0, 0});
    alg_widget_set_style_number(panel, ALGUI_STYLE_POPUP_RADIUS, 0.0f, ALG_STYLE_ANY_STATE);

    alg_font_desc init{};
    init.struct_size = sizeof(init);
    const std::string fam = init_spec.family.empty() ? std::string("宋体") : init_spec.family;
    std::snprintf(init.family_utf8, sizeof(init.family_utf8), "%s", fam.c_str());
    init.point_size10 = std::clamp(init_spec.point_size10 > 0 ? init_spec.point_size10 : 90, 40, 720);
    init.weight = std::clamp(init_spec.weight > 0 ? init_spec.weight : 400, 100, 900);
    init.italic = init_spec.italic ? 1 : 0;
    init.underline = init_spec.underline ? 1 : 0;
    init.strikeout = init_spec.strikeout ? 1 : 0;
    init.flags = ALG_FONT_EFFECTS | ALG_FONT_APPLY | ALG_FONT_CHINESE_SIZE;
    init.color = lt ? alg_color{30, 30, 36, 255} : alg_color{228, 228, 228, 255};

    alg_widget fd = algui_font_dialog_create(
        panel, &init,
        [](alg_widget, int32_t ev, const alg_font_desc* res, void* u) {
            auto* c = static_cast<Ctx*>(u);
            if (!c) return;
            if ((ev == ALGUI_FONT_DIALOG_OK || ev == ALGUI_FONT_DIALOG_APPLY) && res && c->on_apply) {
                fne_codec::UnitFontSpec spec{};
                spec.family = res->family_utf8[0] ? std::string(res->family_utf8) : std::string("宋体");
                spec.point_size10 = std::clamp(res->point_size10 > 0 ? res->point_size10 : 90, 40, 2000);
                spec.weight = std::clamp(res->weight > 0 ? res->weight : 400, 100, 900);
                spec.italic = (res->italic != 0);
                spec.underline = (res->underline != 0);
                spec.strikeout = (res->strikeout != 0);
                auto cb = c->on_apply;
                cb(spec);
            }
            if (ev == ALGUI_FONT_DIALOG_OK || ev == ALGUI_FONT_DIALOG_CANCEL) {
                if (c->sess) {
                    c->sess->popup_panel = 0;
                    c->sess->request_close();
                }
            }
        },
        ctx);
    if (!fd) return nullptr;

    alg_widget_set_style_color_all(fd, ALG_STYLE_BACKGROUND, lt ? alg_color{243, 243, 247, 255} : alg_color{32, 32, 32, 255});
    alg_widget_set_style_color_all(fd, ALG_STYLE_TEXT_COLOR, lt ? alg_color{30, 30, 36, 255} : alg_color{228, 228, 228, 255});
    alg_widget_set_style_color_all(fd, ALG_STYLE_BORDER_COLOR, lt ? alg_color{204, 204, 214, 255} : alg_color{58, 58, 58, 255});
    alg_widget_set_style_color_all(fd, ALGUI_STYLE_FD_SURFACE, lt ? alg_color{255, 255, 255, 255} : alg_color{43, 43, 43, 255});
    alg_widget_set_style_color_all(fd, ALGUI_STYLE_FD_BUTTON_BG, lt ? alg_color{255, 255, 255, 255} : alg_color{50, 50, 50, 255});
    alg_widget_set_style_color_all(fd, ALGUI_STYLE_FD_ACCENT, lt ? alg_color{99, 82, 220, 255} : alg_color{113, 96, 232, 255});
    algui_font_dialog_resize_to_content(fd);

    alg_widget_on_key(
        root,
        [](alg_widget, int32_t key, int32_t, int32_t, int32_t, void* u) -> int32_t {
            if (key == ALG_KEY_ESCAPE) {
                if (auto* s = static_cast<DialogSession*>(u)) s->request_close();
                return 1;
            }
            return 0;
        },
        sess.get());

    if (show) {
        finalize_and_show_dialog(std::move(sess), true);
        return nullptr;
    }
    return sess;
}

std::unique_ptr<DialogSession> open_ide_message_dialog(
    IdeApp& app, const char* win_title, const char* instruction, const char* content,
    const char* footer, int32_t common_buttons, const char* verification_text,
    std::function<void(int32_t, bool)> on_done, bool show,
    int32_t default_button, alg_window owner_win) {
    int32_t init_w = 528;
    int32_t init_h = verification_text ? 236 : 216;
    if (content && content[0]) {
        int32_t actual_lines = 1;
        size_t cur_bytes = 0;
        size_t max_bytes = 0;
        for (const char* p = content; *p; ++p) {
            if (*p == '\n') {
                max_bytes = std::max(max_bytes, cur_bytes);
                cur_bytes = 0;
                ++actual_lines;
            } else {
                ++cur_bytes;
            }
        }
        max_bytes = std::max(max_bytes, cur_bytes);
        if (max_bytes > 84u) init_w = 572;
        if (actual_lines > 4) {
            const int32_t extra_h = (actual_lines - 4) * 20;
            init_h = std::clamp(init_h + extra_h, init_h, 520);
        }
    }
    auto sess = create_modal_dialog_shell(
        app.engine, owner_win ? owner_win : app.window, win_title, init_w, init_h, false);
    if (!sess) return nullptr;

    struct Ctx {
        DialogSession* sess = nullptr;
        bool verified = false;
        std::function<void(int32_t, bool)> on_done;
    };
    auto* ctx = new Ctx{sess.get(), false, std::move(on_done)};
    sess->cleanup = [ctx] { delete ctx; };

    alg_widget root = alg_window_root(sess->win);
    const alg_rect rb = alg_widget_get_bounds(root);
    alg_popup_desc pd{};
    pd.struct_size = sizeof(pd);
    pd.owner = root;
    pd.x = rb.x;
    pd.y = rb.y;
    pd.w = rb.w;
    pd.h = rb.h;
    pd.close_on_outside = 0;
    alg_widget panel = algui_popup_open(&pd);
    if (!panel) return nullptr;
    sess->popup_panel = panel;
    const bool lt = active_light_theme();
    alg_widget_set_style_color_all(panel, ALGUI_STYLE_POPUP_BG, lt ? alg_color{243, 243, 247, 255} : alg_color{32, 32, 32, 255});
    alg_widget_set_style_color_all(panel, ALGUI_STYLE_POPUP_BORDER, {0, 0, 0, 0});
    alg_widget_set_style_number(panel, ALGUI_STYLE_POPUP_RADIUS, 0.0f, ALG_STYLE_ANY_STATE);

    alg_message_dialog_desc md{};
    md.struct_size = sizeof(md);
    md.title = nullptr; // 标题已由 OS 模态窗口标题栏呈现，避免双标题栏
    md.instruction = instruction;
    md.content = content;
    md.footer = footer;
    md.common_buttons = common_buttons;
    md.default_button_id = default_button;
    md.cancel_button_id = (common_buttons & ALG_MDLG_BUTTON_CANCEL) ? ALG_MDLG_BUTTON_CANCEL
                        : (common_buttons & ALG_MDLG_BUTTON_NO)     ? ALG_MDLG_BUTTON_NO
                        : (common_buttons & ALG_MDLG_BUTTON_CLOSE)  ? ALG_MDLG_BUTTON_CLOSE
                                                                    : ALG_MDLG_BUTTON_OK;
    md.verification_text = verification_text;

    alg_widget dlg = algui_message_dialog_create(panel, &md);
    if (!dlg) return nullptr;

    // 显式注入 Open-EasyCore 暗色 / 亮色 mdlg-* 调色板
    alg_widget_set_style_number(dlg, ALGUI_STYLE_MDLG_MIN_W, static_cast<float>(init_w), ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(dlg, ALGUI_STYLE_MDLG_MAX_W, static_cast<float>(init_w), ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(dlg, ALGUI_STYLE_MDLG_MIN_H, static_cast<float>(init_h), ALG_STYLE_ANY_STATE);
    alg_widget_set_style_color_all(dlg, ALG_STYLE_TEXT_COLOR, lt ? alg_color{36, 36, 42, 255} : alg_color{220, 220, 220, 255});
    alg_widget_set_style_color_all(dlg, ALGUI_STYLE_MDLG_INSTRUCTION_COLOR, lt ? alg_color{83, 66, 204, 255} : alg_color{168, 158, 255, 255});
    alg_widget_set_style_color_all(dlg, ALGUI_STYLE_MDLG_BUTTON_BG, lt ? alg_color{226, 226, 236, 255} : alg_color{50, 50, 50, 255});
    alg_widget_set_style_color_all(dlg, ALGUI_STYLE_MDLG_BUTTON_HOVER_BG, lt ? alg_color{212, 212, 226, 255} : alg_color{66, 66, 66, 255});
    alg_widget_set_style_color_all(dlg, ALGUI_STYLE_MDLG_BUTTON_PRESSED_BG, lt ? alg_color{198, 198, 216, 255} : alg_color{42, 42, 42, 255});
    alg_widget_set_style_color_all(dlg, ALGUI_STYLE_MDLG_BUTTON_COLOR, lt ? alg_color{30, 30, 36, 255} : alg_color{236, 236, 236, 255});
    alg_widget_set_style_color_all(dlg, ALGUI_STYLE_MDLG_FOOTER_COLOR, lt ? alg_color{96, 96, 108, 255} : alg_color{156, 156, 156, 255});
    alg_widget_set_style_color_all(dlg, ALGUI_STYLE_MDLG_FOOTER_LINE_COLOR, lt ? alg_color{210, 210, 218, 255} : alg_color{58, 58, 58, 255});
    alg_widget_set_style_color_all(dlg, ALGUI_STYLE_MDLG_VERIFICATION_BOX, lt ? alg_color{142, 142, 156, 255} : alg_color{120, 120, 120, 255});
    alg_widget_set_style_color_all(dlg, ALGUI_STYLE_MDLG_VERIFICATION_CHECK_COLOR, lt ? alg_color{99, 82, 220, 255} : alg_color{145, 132, 238, 255});
    alg_widget_set_bounds(dlg, &rb);

    algui_message_dialog_on_result(
        dlg,
        [](alg_widget, int32_t ev, int32_t val, void* u) {
            auto* c = static_cast<Ctx*>(u);
            if (!c) return;
            if (ev == ALG_MDLG_EVENT_VERIFICATION_CLICKED) {
                c->verified = (val != 0);
            } else if (ev == ALG_MDLG_EVENT_BUTTON_CLICKED) {
                auto done = c->on_done;
                const bool verified = c->verified;
                if (c->sess) {
                    c->sess->popup_panel = 0; // mdlg_finish 自动关闭顶层弹层
                    c->sess->request_close();
                }
                if (done) done(val, verified);
            }
        },
        ctx);

    if (show) {
        finalize_and_show_dialog(std::move(sess), true);
        return nullptr;
    }
    return sess;
}

std::unique_ptr<DialogSession> open_about_dialog(IdeApp& app, bool show) {
    return open_ide_message_dialog(
        app, "关于" OE_IDE, OE_PRODUCT "  " OE_VERSION_LABEL,
        "易语言集成开发环境\nWindows · Linux · Android",
        "EasyCL 编译器  /  ERT 运行时  /  AlGUI 界面库", ALG_MDLG_BUTTON_OK, nullptr, nullptr, show);
}

std::unique_ptr<DialogSession> open_deps_ask_dialog(IdeApp& app, bool show) {
    return open_ide_message_dialog(
        app, "询问", "是否将依赖支持库文件一并写出？",
        "请问需要将此程序所使用到的相关依赖支持库文件\n"
        "一并写出到输出目录的同一位置吗？",
        "可在“工具 → 系统配置”中随时重新开启此提示。",
        ALG_MDLG_BUTTON_YES | ALG_MDLG_BUTTON_NO,
        "以后不再询问（可在系统配置中置回）",
        [&app](int32_t btn, bool no_ask) {
            log_out(app, ALG_CONSOLE_INFO,
                    std::string("依赖写出选择: ") + (btn == ALG_MDLG_BUTTON_YES ? "写出依赖" : "不写出") +
                        (no_ask ? "（已勾选不再询问）" : ""));
        },
        show);
}

/// Enter 确认，Esc 取消。多行模式下 Shift+Enter 交给编辑框插入换行。
void clear_variable_draft(alg_widget edit) {
    if (!edit) return;
    // 走编辑框的删除记录，清空可以撤销，不触碰剪贴板或被调试程序。
    algui_edit_box_select_all(edit);
    algui_edit_box_delete(edit);
    algui_edit_box_focus(edit);
}

std::unique_ptr<DialogSession> open_ide_text_input_dialog(
    IdeApp& app, const char* win_title, const char* prompt,
    const std::string& initial_value,
    std::function<void(const std::string&)> on_ok,
    bool show, alg_window owner, bool multiline, bool variable_tools) {
    auto sess = create_modal_dialog_shell(app.engine, owner ? owner : app.window,
                                          (win_title && win_title[0]) ? win_title : "输入名称",
                                          variable_tools ? (multiline ? 660 : 520) : (multiline ? 520 : 420),
                                          variable_tools ? (multiline ? 360 : 180) : (multiline ? 260 : 152),
                                          variable_tools);
    if (!sess) return nullptr;

    struct Ctx {
        DialogSession* sess = nullptr;
        alg_widget edit = 0;
        alg_widget btn_cancel = 0;
        std::function<void(const std::string&)> on_ok;
        bool multiline;
        bool done = false;
        alg_widget clear = 0;

        static void commit(Ctx* c) {
            if (!c || c->done) return;
            c->done = true;
            const char* raw = c->edit ? alg_widget_get_text(c->edit) : "";
            const std::string val = raw ? std::string(raw) : std::string{};
            auto cb = std::move(c->on_ok);
            if (c->sess) c->sess->request_close();
            if (cb) cb(val);
        }
    };
    auto* ctx = new Ctx{sess.get(), 0, 0, std::move(on_ok), multiline};
    sess->cleanup = [ctx] { delete ctx; };

    const bool lt = active_light_theme();
    const alg_color bg        = lt ? alg_color{243, 243, 247, 255} : alg_color{32, 32, 32, 255};
    const alg_color ink       = lt ? alg_color{30, 30, 36, 255}    : alg_color{232, 232, 236, 255};
    const alg_color inp_bg    = lt ? alg_color{255, 255, 255, 255} : alg_color{43, 43, 46, 255};
    const alg_color inp_bd    = lt ? alg_color{196, 196, 208, 255} : alg_color{74, 74, 80, 255};
    const alg_color accent    = lt ? alg_color{99, 82, 220, 255}   : alg_color{124, 110, 236, 255};
    const alg_color accent_hv = lt ? alg_color{85, 68, 206, 255}   : alg_color{140, 126, 244, 255};
    const alg_color accent_pr = lt ? alg_color{74, 58, 192, 255}   : alg_color{106, 92, 220, 255};
    const alg_color btn_bg    = lt ? alg_color{228, 228, 236, 255} : alg_color{52, 52, 56, 255};
    const alg_color btn_hv    = lt ? alg_color{214, 214, 226, 255} : alg_color{68, 68, 72, 255};
    const alg_color btn_pr    = lt ? alg_color{200, 200, 216, 255} : alg_color{44, 44, 48, 255};
    const alg_color caret     = lt ? alg_color{83, 66, 204, 255}   : alg_color{160, 148, 245, 255};
    const alg_color sel_bg    = lt ? alg_color{228, 223, 249, 255} : alg_color{59, 51, 96, 255};
    const alg_rect zr{0.0f, 0.0f, 0.0f, 0.0f};

    alg_widget root = alg_window_root(sess->win);
    auto col = algui::column(algui::Ui(root)).fill_parent(true).padding(16.0f).gap(10.0f).background(bg);

    alg_widget lbl = alg_label_create(col.handle(), &zr, (prompt && prompt[0]) ? prompt : "请输入名称：");
    alg_widget_set_font_size(lbl, 12.5f);
    alg_widget_set_style_color_all(lbl, ALG_STYLE_TEXT_COLOR, ink);
    algui::layout_item(lbl).height(20.0f);

    alg_widget ed = alg_widget_create_ex(col.handle(), ALGUI_CLASS_EDIT_BOX, &zr);
    alg_widget_set_font_size(ed, 13.0f);
    alg_widget_set_style_color_all(ed, ALG_STYLE_BACKGROUND, inp_bg);
    alg_widget_set_style_color_all(ed, ALG_STYLE_TEXT_COLOR, ink);
    alg_widget_set_style_color_all(ed, ALG_STYLE_BORDER_COLOR, inp_bd);
    alg_widget_set_style_color(ed, ALG_STYLE_BORDER_COLOR, accent, ALG_STATE_FOCUSED);
    alg_widget_set_style_color_all(ed, ALGUI_STYLE_CARET_COLOR, caret);
    alg_widget_set_style_color_all(ed, ALGUI_STYLE_SELECTION_COLOR, sel_bg);
    alg_widget_set_style_number(ed, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ed, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    if (multiline) {
        algui_edit_box_set_multiline(ed, 1);
        alg_widget_set_style_number(ed, ALGUI_STYLE_WORD_WRAP, 1.0f, ALG_STYLE_ANY_STATE);
    }
    alg_widget_set_text(ed, initial_value.c_str());
    if (variable_tools && multiline) algui::layout_item(ed).flex_grow(1.0f);
    else algui::layout_item(ed).height(multiline ? 136.0f : (variable_tools ? 34.0f : 28.0f));
    ctx->edit = ed;
    if (variable_tools && !multiline) {
        auto gap = algui::row(algui::Ui(col.handle()));
        algui::layout_item(gap.handle()).flex_grow(1.0f);
    }

    auto btn_row = algui::row(algui::Ui(col.handle())).gap(8.0f);
    algui::layout_item(btn_row.handle()).height(28.0f);
    if (variable_tools) {
        attach_edit_box_context_menu(app, ed);
        alg_widget_set_style_color_all(ed, ALGUI_STYLE_SELECTION_BLURRED_COLOR, sel_bg);
        auto clear = ctx->clear = alg_button_create(btn_row.handle(), &zr, "清空");
        alg_widget_set_font_size(clear, 12.5f);
        alg_widget_set_style_color_all(clear, ALG_STYLE_BACKGROUND, bg);
        alg_widget_set_style_color(clear, ALG_STYLE_BACKGROUND, lt ? alg_color{255,234,234,255} : alg_color{68,43,48,255}, ALG_STATE_HOVER);
        alg_widget_set_style_color(clear, ALG_STYLE_BACKGROUND, lt ? alg_color{251,216,218,255} : alg_color{85,48,54,255}, ALG_STATE_PRESSED);
        alg_widget_set_style_color_all(clear, ALG_STYLE_TEXT_COLOR, lt ? alg_color{164,49,60,255} : alg_color{247,161,164,255});
        alg_widget_set_style_color(clear, ALG_STYLE_TEXT_COLOR, lt ? alg_color{136,136,147,255} : alg_color{137,137,147,255}, ALG_STATE_DISABLED);
        alg_widget_set_style_color_all(clear, ALG_STYLE_BORDER_COLOR, inp_bd);
        alg_widget_set_style_number(clear, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(clear, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
        algui::layout_item(clear).width(76.0f).height(28.0f);
        alg_widget_set_enabled(clear, !initial_value.empty());
        algui_edit_box_on_change(ed, [](alg_widget w, void* u) {
            const auto* value = alg_widget_get_text(w);
            alg_widget_set_enabled(static_cast<Ctx*>(u)->clear, value && *value);
        }, ctx);
        alg_widget_on_click(clear, [](alg_widget, void* u) {
            auto* c = static_cast<Ctx*>(u);
            if (!c->done) clear_variable_draft(c->edit);
        }, ctx);
    }
    auto spacer = algui::row(algui::Ui(btn_row.handle()));
    algui::layout_item(spacer.handle()).flex_grow(1.0f);

    alg_widget btn_ok = alg_button_create(btn_row.handle(), &zr, "确定");
    alg_widget_set_font_size(btn_ok, 12.5f);
    alg_widget_set_style_color_all(btn_ok, ALG_STYLE_BACKGROUND, accent);
    alg_widget_set_style_color(btn_ok, ALG_STYLE_BACKGROUND, accent_hv, ALG_STATE_HOVER);
    alg_widget_set_style_color(btn_ok, ALG_STYLE_BACKGROUND, accent_pr, ALG_STATE_PRESSED);
    alg_widget_set_style_color_all(btn_ok, ALG_STYLE_TEXT_COLOR, alg_color{255, 255, 255, 255});
    alg_widget_set_style_color_all(btn_ok, ALG_STYLE_BORDER_COLOR, accent);
    alg_widget_set_style_number(btn_ok, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn_ok, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    algui::layout_item(btn_ok).width(84.0f).height(28.0f);

    alg_widget btn_cancel = alg_button_create(btn_row.handle(), &zr, "取消");
    alg_widget_set_font_size(btn_cancel, 12.5f);
    alg_widget_set_style_color_all(btn_cancel, ALG_STYLE_BACKGROUND, btn_bg);
    alg_widget_set_style_color(btn_cancel, ALG_STYLE_BACKGROUND, btn_hv, ALG_STATE_HOVER);
    alg_widget_set_style_color(btn_cancel, ALG_STYLE_BACKGROUND, btn_pr, ALG_STATE_PRESSED);
    alg_widget_set_style_color_all(btn_cancel, ALG_STYLE_TEXT_COLOR, ink);
    alg_widget_set_style_color_all(btn_cancel, ALG_STYLE_BORDER_COLOR, inp_bd);
    alg_widget_set_style_number(btn_cancel, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn_cancel, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    algui::layout_item(btn_cancel).width(84.0f).height(28.0f);
    ctx->btn_cancel = btn_cancel;

    alg_widget_on_click(
        btn_ok,
        [](alg_widget, void* u) { Ctx::commit(static_cast<Ctx*>(u)); },
        ctx);
    alg_widget_on_click(
        btn_cancel,
        [](alg_widget, void* u) {
            auto* c = static_cast<Ctx*>(u);
            if (!c || c->done) return;
            c->done = true;
            if (c->sess) c->sess->request_close();
        },
        ctx);
    alg_widget_on_key(
        root,
        [](alg_widget, int32_t key, int32_t shift, int32_t, int32_t, void* u) -> int32_t {
            auto* c = static_cast<Ctx*>(u);
            if (!c || c->done) return 0;
            if (key == ALG_KEY_ESCAPE) {
                c->done = true;
                if (c->sess) c->sess->request_close();
                return 1;
            }
            if (key == ALG_KEY_ENTER) {
                const alg_widget foc = (c->sess && c->sess->win) ? alg_window_focused_widget(c->sess->win) : 0;
                if ((c->clear && foc == c->clear) || foc == c->btn_cancel || (foc == c->edit && c->multiline && shift)) return 0;
                Ctx::commit(c);
                return 1;
            }
            return 0;
        },
        ctx);

    if (variable_tools) {

        alg_window_on_resize(sess->win, [](alg_window win, float, float, void*) {
            algui_layout_apply(alg_window_root(win));
        }, nullptr);
    }
    algui_layout_apply(root);
    alg_widget_set_focus(ed);
    algui_edit_box_select_all(ed);

    if (show) {
        finalize_and_show_dialog(std::move(sess), true);
        return nullptr;
    }
    return sess;
}

/// 支持库插件模板表单弹窗（插入 -> [支持库名] -> [模板项]）
std::unique_ptr<DialogSession> open_plugin_insert_template_dialog(
    IdeApp& app, const core::IdePluginInsertEntry& entry, bool show) {
    if (!app.has_loaded_project || app.empty_workspace) {
        show_ide_toast(app, "请先新建或打开工程后再插入支持库模板。", 1);
        return nullptr;
    }
    if (app.debug_readonly || app.safe_view_only) {
        show_ide_toast(app, "当前处于只读或安全查看模式，无法插入代码模板。", 1);
        return nullptr;
    }
    const auto expected_target = core::detect_insert_template_target(entry.item);
    const auto& asms = app.project_doc.raw.program.assemblies;
    if (expected_target == core::PluginInsertTargetKind::Assembly && asms.empty()) {
        show_ide_toast(app, "当前工程尚未包含程序集，请先新建一个程序集。", 1);
        return nullptr;
    }

    size_t target_asm = 0;
    const int32_t sel_tab = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : -1;
    if (sel_tab >= 0 && static_cast<size_t>(sel_tab) < app.doc_list.size()) {
        const int32_t ai = app.doc_list[static_cast<size_t>(sel_tab)].asm_index;
        if (ai >= 0 && static_cast<size_t>(ai) < asms.size()) {
            target_asm = static_cast<size_t>(ai);
        }
    }

    auto execute_apply = [&app, entry, target_asm](const std::map<std::string, std::string>& values) {
        (void)sync_all_code_editors_to_doc(app, CodeSync::Changes);
        core::CodeCommitResult cres;
        std::string rendered;
        core::PluginInsertTargetKind actual_target = core::PluginInsertTargetKind::Assembly;
        const bool ok = core::apply_insert_template_to_project(
            app.project_doc.raw, target_asm, app.sdk_meta, entry.item, values, cres,
            &rendered, core::StatementPolicy::PreservePending, &actual_target);
        if (!ok) {
            const std::string detail = !cres.diagnostics.empty()
                ? cres.diagnostics.front().message
                : std::string("未知错误");
            const std::string msg = "模板插入失败 (" + entry.item.label + "): " + detail;
            log_out(app, ALG_CONSOLE_ERROR, msg);
            show_ide_toast(app, msg, 2);
            return;
        }

        app.project_doc.dirty = true;
        std::string tab_key;
        std::string updated_src;
        int32_t open_asm_index = -1;
        switch (actual_target) {
        case core::PluginInsertTargetKind::DataTypes:
            tab_key = "code:datatypes";
            updated_src = ec::core::format_datatypes_source(app.project_doc.raw, &app.sdk_meta);
            break;
        case core::PluginInsertTargetKind::Constants:
            tab_key = "code:constants";
            updated_src = ec::core::format_constants_source(
                app.project_doc.raw, edk::ids::ResourceKind::Constant);
            break;
        case core::PluginInsertTargetKind::Globals:
            tab_key = "code:globals";
            updated_src = ec::core::format_globals_source(app.project_doc.raw, &app.sdk_meta);
            break;
        case core::PluginInsertTargetKind::DllCommands:
            tab_key = "code:dll";
            updated_src = ec::core::format_dll_commands_source(app.project_doc.raw, &app.sdk_meta);
            break;
        case core::PluginInsertTargetKind::Assembly:
        default:
            tab_key = (target_asm == 0u)
                ? std::string("code:main")
                : ("code:asm:" + std::to_string(target_asm));
            updated_src = ec::core::format_assembly_source(
                app.project_doc.raw, target_asm, &app.sdk_meta);
            open_asm_index = static_cast<int32_t>(target_asm);
            break;
        }

        bool refreshed_open = false;
        for (size_t i = 0; i < app.doc_list.size(); ++i) {
            auto& tab = app.doc_list[i];
            const bool match = (tab.key == tab_key) ||
                (actual_target == core::PluginInsertTargetKind::Assembly &&
                 tab.asm_index == static_cast<int32_t>(target_asm));
            if (match && tab.editor) {
                int32_t err_ln = 0;
                algui_code_editor_load_source(tab.editor, updated_src.c_str(), &err_ln);
                tab.dirty = false;
                tab.unsaved = true;
                update_condition_rows(app, tab.editor);
                reveal_and_select_doc_tab(app, static_cast<int32_t>(i));
                refreshed_open = true;
                break;
            }
        }
        if (!refreshed_open) {
            open_doc_by_key(app, tab_key, open_asm_index);
        }

        populate_program_tree(app);
        refresh_all_code_editor_syntax_words(app);
        refresh_locate_toolbar(app);
        sync_status_and_title(app, ("已插入模板：" + entry.item.label).c_str());
        log_out(app, ALG_CONSOLE_INFO,
                "支持库模板已插入 [" + entry.lib_display_name + " -> " + entry.item.label + "]");
        show_ide_toast(app, "已插入：" + entry.item.label);
    };

    if (entry.item.fields.empty()) {
        execute_apply({});
        return nullptr;
    }

    const std::string win_title =
        (entry.lib_display_name.empty() ? std::string("支持库插件") : entry.lib_display_name) +
        " — " + entry.item.label;
    const int32_t field_count = static_cast<int32_t>(entry.item.fields.size());
    const int32_t dlg_h = std::clamp(136 + field_count * 40, 184, 560);
    auto sess = create_modal_dialog_shell(app.engine, app.window, win_title.c_str(), 480, dlg_h, false);
    if (!sess) return nullptr;

    struct FieldBinding {
        easy_libmeta::IdeInsertField field;
        alg_widget widget = 0;
    };
    struct Ctx {
        DialogSession* sess = nullptr;
        alg_widget btn_cancel = 0;
        std::vector<FieldBinding> bindings;
        std::function<void(const std::map<std::string, std::string>&)> on_apply;
        bool done = false;

        static void commit(Ctx* c) {
            if (!c || c->done) return;
            c->done = true;
            std::map<std::string, std::string> vals;
            for (const auto& b : c->bindings) {
                if (!b.widget) continue;
                if (b.field.kind == "bool") {
                    vals[b.field.key] = (algui_check_box_is_checked(b.widget) != 0) ? "真" : "假";
                } else if (b.field.kind == "enum" && !b.field.enum_options.empty()) {
                    const int32_t sel = algui_combo_box_selected(b.widget);
                    if (sel >= 0 && static_cast<size_t>(sel) < b.field.enum_options.size()) {
                        vals[b.field.key] = b.field.enum_options[static_cast<size_t>(sel)];
                    } else {
                        char buf[256]{};
                        (void)algui_combo_box_selected_text(b.widget, buf, static_cast<int32_t>(sizeof(buf)));
                        vals[b.field.key] = buf;
                    }
                } else {
                    const char* raw = alg_widget_get_text(b.widget);
                    vals[b.field.key] = raw ? std::string(raw) : std::string{};
                }
            }
            auto cb = std::move(c->on_apply);
            if (c->sess) c->sess->request_close();
            if (cb) cb(vals);
        }
    };

    auto* ctx = new Ctx{sess.get(), 0, {}, std::move(execute_apply), false};
    sess->cleanup = [ctx] { delete ctx; };

    const bool lt = active_light_theme();
    const alg_color bg        = lt ? alg_color{243, 243, 247, 255} : alg_color{32, 32, 32, 255};
    const alg_color ink       = lt ? alg_color{30, 30, 36, 255}    : alg_color{232, 232, 236, 255};
    const alg_color sub_ink   = lt ? alg_color{100, 102, 118, 255} : alg_color{162, 164, 174, 255};
    const alg_color inp_bg    = lt ? alg_color{255, 255, 255, 255} : alg_color{43, 43, 46, 255};
    const alg_color inp_bd    = lt ? alg_color{196, 196, 208, 255} : alg_color{74, 74, 80, 255};
    const alg_color accent    = lt ? alg_color{99, 82, 220, 255}   : alg_color{124, 110, 236, 255};
    const alg_color accent_hv = lt ? alg_color{85, 68, 206, 255}   : alg_color{140, 126, 244, 255};
    const alg_color accent_pr = lt ? alg_color{74, 58, 192, 255}   : alg_color{106, 92, 220, 255};
    const alg_color btn_bg    = lt ? alg_color{228, 228, 236, 255} : alg_color{52, 52, 56, 255};
    const alg_color btn_hv    = lt ? alg_color{214, 214, 226, 255} : alg_color{68, 68, 72, 255};
    const alg_color btn_pr    = lt ? alg_color{200, 200, 216, 255} : alg_color{44, 44, 48, 255};
    const alg_color caret     = lt ? alg_color{83, 66, 204, 255}   : alg_color{160, 148, 245, 255};
    const alg_color sel_bg    = lt ? alg_color{228, 223, 249, 255} : alg_color{59, 51, 96, 255};
    const alg_rect zr{0.0f, 0.0f, 0.0f, 0.0f};

    alg_widget root = alg_window_root(sess->win);
    auto col = algui::column(algui::Ui(root)).fill_parent(true).padding(16.0f).gap(10.0f).background(bg);

    const std::string asm_name = asms[target_asm].name.empty()
        ? ("程序集" + std::to_string(target_asm + 1))
        : asms[target_asm].name;
    const std::string sub_hdr = "目标程序集：" + asm_name;
    alg_widget lbl_hdr = alg_label_create(col.handle(), &zr, sub_hdr.c_str());
    alg_widget_set_font_size(lbl_hdr, 12.0f);
    alg_widget_set_style_color_all(lbl_hdr, ALG_STYLE_TEXT_COLOR, sub_ink);
    algui::layout_item(lbl_hdr).height(18.0f);

    alg_widget first_focus = 0;
    for (const auto& f : entry.item.fields) {
        auto row = algui::row(algui::Ui(col.handle())).gap(10.0f);
        algui::layout_item(row.handle()).height(30.0f);

        const std::string label_txt = f.label.empty() ? f.key : f.label;
        alg_widget lbl = alg_label_create(row.handle(), &zr, (label_txt + "：").c_str());
        alg_widget_set_font_size(lbl, 12.5f);
        alg_widget_set_style_color_all(lbl, ALG_STYLE_TEXT_COLOR, ink);
        alg_widget_set_text_align(lbl, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
        algui::layout_item(lbl).width(116.0f).height(28.0f);

        alg_widget w = 0;
        if (f.kind == "bool") {
            w = alg_widget_create_ex(row.handle(), ALGUI_CLASS_CHECK_BOX, &zr);
            alg_widget_set_text(w, label_txt.c_str());
            alg_widget_set_font_size(w, 12.5f);
            alg_widget_set_style_color_all(w, ALG_STYLE_TEXT_COLOR, ink);
            const bool init_checked =
                (f.default_value == "真" || f.default_value == "true" ||
                 f.default_value == "TRUE" || f.default_value == "1");
            algui_check_box_set_checked(w, init_checked ? 1 : 0);
            algui::layout_item(w).flex_grow(1.0f).height(28.0f);
        } else if (f.kind == "enum" && !f.enum_options.empty()) {
            w = alg_widget_create_ex(row.handle(), ALGUI_CLASS_COMBO_BOX, &zr);
            alg_widget_set_font_size(w, 12.5f);
            alg_widget_set_style_color_all(w, ALG_STYLE_BACKGROUND, inp_bg);
            alg_widget_set_style_color_all(w, ALG_STYLE_TEXT_COLOR, ink);
            alg_widget_set_style_color_all(w, ALG_STYLE_BORDER_COLOR, inp_bd);
            alg_widget_set_style_color(w, ALG_STYLE_BORDER_COLOR, accent, ALG_STATE_FOCUSED);
            alg_widget_set_style_color_all(w, ALGUI_STYLE_COMBO_POPUP_BG, inp_bg);
            alg_widget_set_style_color_all(w, ALGUI_STYLE_COMBO_POPUP_BORDER, inp_bd);
            alg_widget_set_style_color_all(w, ALGUI_STYLE_COMBO_SELECT_BG, sel_bg);
            alg_widget_set_style_number(w, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
            alg_widget_set_style_number(w, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
            algui_combo_box_set_editable(w, 0);
            int32_t init_sel = 0;
            for (size_t oi = 0; oi < f.enum_options.size(); ++oi) {
                algui_combo_box_add_item(w, f.enum_options[oi].c_str());
                if (!f.default_value.empty() && f.enum_options[oi] == f.default_value) {
                    init_sel = static_cast<int32_t>(oi);
                }
            }
            algui_combo_box_set_selected(w, init_sel);
            algui::layout_item(w).flex_grow(1.0f).height(28.0f);
        } else {
            w = alg_widget_create_ex(row.handle(), ALGUI_CLASS_EDIT_BOX, &zr);
            alg_widget_set_font_size(w, 12.5f);
            alg_widget_set_style_color_all(w, ALG_STYLE_BACKGROUND, inp_bg);
            alg_widget_set_style_color_all(w, ALG_STYLE_TEXT_COLOR, ink);
            alg_widget_set_style_color_all(w, ALG_STYLE_BORDER_COLOR, inp_bd);
            alg_widget_set_style_color(w, ALG_STYLE_BORDER_COLOR, accent, ALG_STATE_FOCUSED);
            alg_widget_set_style_color_all(w, ALGUI_STYLE_CARET_COLOR, caret);
            alg_widget_set_style_color_all(w, ALGUI_STYLE_SELECTION_COLOR, sel_bg);
            alg_widget_set_style_number(w, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
            alg_widget_set_style_number(w, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
            if (!label_txt.empty()) {
                algui_edit_box_set_placeholder(w, label_txt.c_str());
            }
            alg_widget_set_text(w, f.default_value.c_str());
            algui::layout_item(w).flex_grow(1.0f).height(28.0f);
            if (!first_focus) first_focus = w;
        }
        ctx->bindings.push_back(FieldBinding{f, w});
    }

    auto vspacer = algui::row(algui::Ui(col.handle()));
    algui::layout_item(vspacer.handle()).flex_grow(1.0f);

    auto btn_row = algui::row(algui::Ui(col.handle())).gap(8.0f);
    algui::layout_item(btn_row.handle()).height(28.0f);
    auto hspacer = algui::row(algui::Ui(btn_row.handle()));
    algui::layout_item(hspacer.handle()).flex_grow(1.0f);

    alg_widget btn_ok = alg_button_create(btn_row.handle(), &zr, "插入");
    alg_widget_set_font_size(btn_ok, 12.5f);
    alg_widget_set_style_color_all(btn_ok, ALG_STYLE_BACKGROUND, accent);
    alg_widget_set_style_color(btn_ok, ALG_STYLE_BACKGROUND, accent_hv, ALG_STATE_HOVER);
    alg_widget_set_style_color(btn_ok, ALG_STYLE_BACKGROUND, accent_pr, ALG_STATE_PRESSED);
    alg_widget_set_style_color_all(btn_ok, ALG_STYLE_TEXT_COLOR, alg_color{255, 255, 255, 255});
    alg_widget_set_style_color_all(btn_ok, ALG_STYLE_BORDER_COLOR, accent);
    alg_widget_set_style_number(btn_ok, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn_ok, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    algui::layout_item(btn_ok).width(84.0f).height(28.0f);

    alg_widget btn_cancel = alg_button_create(btn_row.handle(), &zr, "取消");
    alg_widget_set_font_size(btn_cancel, 12.5f);
    alg_widget_set_style_color_all(btn_cancel, ALG_STYLE_BACKGROUND, btn_bg);
    alg_widget_set_style_color(btn_cancel, ALG_STYLE_BACKGROUND, btn_hv, ALG_STATE_HOVER);
    alg_widget_set_style_color(btn_cancel, ALG_STYLE_BACKGROUND, btn_pr, ALG_STATE_PRESSED);
    alg_widget_set_style_color_all(btn_cancel, ALG_STYLE_TEXT_COLOR, ink);
    alg_widget_set_style_color_all(btn_cancel, ALG_STYLE_BORDER_COLOR, inp_bd);
    alg_widget_set_style_number(btn_cancel, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn_cancel, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    algui::layout_item(btn_cancel).width(84.0f).height(28.0f);
    ctx->btn_cancel = btn_cancel;

    alg_widget_on_click(btn_ok, [](alg_widget, void* u) { Ctx::commit(static_cast<Ctx*>(u)); }, ctx);
    alg_widget_on_click(btn_cancel, [](alg_widget, void* u) {
        auto* c = static_cast<Ctx*>(u);
        if (!c || c->done) return;
        c->done = true;
        if (c->sess) c->sess->request_close();
    }, ctx);
    alg_widget_on_key(root, [](alg_widget, int32_t key, int32_t, int32_t, int32_t, void* u) -> int32_t {
        auto* c = static_cast<Ctx*>(u);
        if (!c || c->done) return 0;
        if (key == ALG_KEY_ESCAPE) {
            c->done = true;
            if (c->sess) c->sess->request_close();
            return 1;
        }
        if (key == ALG_KEY_ENTER) {
            const alg_widget foc = (c->sess && c->sess->win) ? alg_window_focused_widget(c->sess->win) : 0;
            if (foc == c->btn_cancel) return 0;
            Ctx::commit(c);
            return 1;
        }
        return 0;
    }, ctx);

    algui_layout_apply(root);
    if (first_focus) {
        alg_widget_set_focus(first_focus);
        algui_edit_box_select_all(first_focus);
    }

    if (show) {
        finalize_and_show_dialog(std::move(sess), true);
        return nullptr;
    }
    return sess;
}

/// 自定义颜色选择器对话框（支持 HSV 色区 + 亮度条 + 48 色常用色板 + #RRGGBB 实时输入）
std::unique_ptr<DialogSession> open_ide_custom_color_dialog(
    IdeApp& app, const std::string& win_title, uint32_t initial_rgb,
    std::function<void(uint32_t rgb, const std::string& hex_utf8)> on_ok,
    bool show) {
    auto sess = create_modal_dialog_shell(app.engine, app.window,
                                          win_title.empty() ? "选择自定义颜色" : win_title.c_str(),
                                          340, 396, false);
    if (!sess) return nullptr;

    const bool has_init = (initial_rgb != ALGUI_PROP_COLOR_DEFAULT && initial_rgb != ALGUI_PROP_COLOR_UNSET);
    const alg_color start_c = has_init
        ? alg_color{static_cast<uint8_t>((initial_rgb >> 16) & 0xFFu),
                    static_cast<uint8_t>((initial_rgb >> 8) & 0xFFu),
                    static_cast<uint8_t>(initial_rgb & 0xFFu), 255}
        : alg_color{59, 130, 246, 255};

    struct Ctx {
        DialogSession* sess = nullptr;
        alg_widget swatch = 0;
        alg_widget hex_edit = 0;
        alg_widget rgb_lbl = 0;
        alg_widget palette = 0;
        alg_color cur{};
        bool syncing = false;
        bool done = false;
        std::function<void(uint32_t, const std::string&)> on_ok;

        static std::string to_hex(alg_color c) {
            char buf[16];
            std::snprintf(buf, sizeof(buf), "#%02X%02X%02X", unsigned(c.r), unsigned(c.g), unsigned(c.b));
            return buf;
        }

        void sync_ui(bool update_edit, bool update_palette) {
            syncing = true;
            if (swatch) {
                alg_widget_set_style_color_all(swatch, ALG_STYLE_BACKGROUND, cur);
                alg_widget_invalidate(swatch);
            }
            if (update_edit && hex_edit) {
                alg_widget_set_text(hex_edit, to_hex(cur).c_str());
            }
            if (rgb_lbl) {
                char buf[48];
                std::snprintf(buf, sizeof(buf), "RGB(%u, %u, %u)", unsigned(cur.r), unsigned(cur.g), unsigned(cur.b));
                alg_widget_set_text(rgb_lbl, buf);
            }
            if (update_palette && palette) {
                (void)algui_color_palette_set_color(palette, cur);
            }
            syncing = false;
        }

        static void commit(Ctx* c) {
            if (!c || c->done) return;
            if (c->hex_edit) {
                const char* raw = alg_widget_get_text(c->hex_edit);
                alg_color parsed{};
                if (raw && raw[0] && algui_color_parse(raw, &parsed)) {
                    c->cur = {parsed.r, parsed.g, parsed.b, 255};
                }
            }
            c->done = true;
            const uint32_t rgb = (uint32_t(c->cur.r) << 16u) | (uint32_t(c->cur.g) << 8u) | uint32_t(c->cur.b);
            const std::string hex = to_hex(c->cur);
            auto cb = std::move(c->on_ok);
            if (c->sess) c->sess->request_close();
            if (cb) cb(rgb, hex);
        }
    };
    auto* ctx = new Ctx{sess.get(), 0, 0, 0, 0, start_c, false, false, std::move(on_ok)};
    sess->cleanup = [ctx] { delete ctx; };

    const bool lt = active_light_theme();
    const alg_color bg        = lt ? alg_color{243, 243, 247, 255} : alg_color{32, 32, 32, 255};
    const alg_color ink       = lt ? alg_color{30, 30, 36, 255}    : alg_color{232, 232, 236, 255};
    const alg_color muted     = lt ? alg_color{100, 104, 118, 255} : alg_color{158, 162, 174, 255};
    const alg_color inp_bg    = lt ? alg_color{255, 255, 255, 255} : alg_color{43, 43, 46, 255};
    const alg_color inp_bd    = lt ? alg_color{196, 196, 208, 255} : alg_color{74, 74, 80, 255};
    const alg_color accent    = lt ? alg_color{99, 82, 220, 255}   : alg_color{124, 110, 236, 255};
    const alg_color accent_hv = lt ? alg_color{85, 68, 206, 255}   : alg_color{140, 126, 244, 255};
    const alg_color accent_pr = lt ? alg_color{74, 58, 192, 255}   : alg_color{106, 92, 220, 255};
    const alg_color btn_bg    = lt ? alg_color{228, 228, 236, 255} : alg_color{52, 52, 56, 255};
    const alg_color btn_hv    = lt ? alg_color{214, 214, 226, 255} : alg_color{68, 68, 72, 255};
    const alg_color btn_pr    = lt ? alg_color{200, 200, 216, 255} : alg_color{44, 44, 48, 255};
    const alg_rect zr{0.0f, 0.0f, 0.0f, 0.0f};

    alg_widget root = alg_window_root(sess->win);
    auto col = algui::column(algui::Ui(root)).fill_parent(true).padding(14.0f).gap(10.0f).background(bg);

    // 1) HSV + 48 色板
    alg_widget pal = algui_color_palette_create(col.handle(), &zr);
    alg_widget_set_style_number(pal, ALGUI_STYLE_COLORPAL_COLS, 8.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(pal, ALGUI_STYLE_COLORPAL_SWATCH_W, 32.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(pal, ALGUI_STYLE_COLORPAL_SWATCH_H, 16.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(pal, ALGUI_STYLE_COLORPAL_GAP, 4.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(pal, ALGUI_STYLE_COLORPAL_PAD, 4.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(pal, ALGUI_STYLE_COLORPAL_HSV_H, 136.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(pal, ALGUI_STYLE_COLORPAL_VALUE_W, 18.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_color_all(pal, ALGUI_STYLE_COLORPAL_RING, accent);
    alg_widget_set_style_color_all(pal, ALGUI_STYLE_COLORPAL_BORDER, inp_bd);
    algui::layout_item(pal).height(264.0f);
    ctx->palette = pal;

    // 2) 颜色预览块 + HEX 输入 + RGB 读数
    auto prev_row = algui::row(algui::Ui(col.handle())).gap(10.0f);
    algui::layout_item(prev_row.handle()).height(30.0f);

    alg_widget sw = algui::row(algui::Ui(prev_row.handle())).handle();
    alg_widget_set_style_color_all(sw, ALG_STYLE_BACKGROUND, start_c);
    alg_widget_set_style_color_all(sw, ALG_STYLE_BORDER_COLOR, inp_bd);
    alg_widget_set_style_number(sw, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(sw, ALG_STYLE_BORDER_RADIUS, 6.0f, ALG_STYLE_ANY_STATE);
    algui::layout_item(sw).width(44.0f).height(28.0f);
    ctx->swatch = sw;

    alg_widget ed = alg_widget_create_ex(prev_row.handle(), ALGUI_CLASS_EDIT_BOX, &zr);
    alg_widget_set_font_size(ed, 12.5f);
    alg_widget_set_style_color_all(ed, ALG_STYLE_BACKGROUND, inp_bg);
    alg_widget_set_style_color_all(ed, ALG_STYLE_TEXT_COLOR, ink);
    alg_widget_set_style_color_all(ed, ALG_STYLE_BORDER_COLOR, inp_bd);
    alg_widget_set_style_color(ed, ALG_STYLE_BORDER_COLOR, accent, ALG_STATE_FOCUSED);
    alg_widget_set_style_number(ed, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ed, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    algui::layout_item(ed).width(96.0f).height(28.0f);
    ctx->hex_edit = ed;

    alg_widget rgb_l = alg_label_create(prev_row.handle(), &zr, "");
    alg_widget_set_font_size(rgb_l, 12.0f);
    alg_widget_set_style_color_all(rgb_l, ALG_STYLE_TEXT_COLOR, muted);
    algui::layout_item(rgb_l).flex_grow(1.0f).height(28.0f);
    ctx->rgb_lbl = rgb_l;

    // 3) 底部按钮栏
    auto btn_row = algui::row(algui::Ui(col.handle())).gap(8.0f);
    algui::layout_item(btn_row.handle()).height(28.0f);
    auto sp = algui::row(algui::Ui(btn_row.handle()));
    algui::layout_item(sp.handle()).flex_grow(1.0f);

    alg_widget btn_ok = alg_button_create(btn_row.handle(), &zr, "确定");
    alg_widget_set_font_size(btn_ok, 12.5f);
    alg_widget_set_style_color_all(btn_ok, ALG_STYLE_BACKGROUND, accent);
    alg_widget_set_style_color(btn_ok, ALG_STYLE_BACKGROUND, accent_hv, ALG_STATE_HOVER);
    alg_widget_set_style_color(btn_ok, ALG_STYLE_BACKGROUND, accent_pr, ALG_STATE_PRESSED);
    alg_widget_set_style_color_all(btn_ok, ALG_STYLE_TEXT_COLOR, alg_color{255, 255, 255, 255});
    alg_widget_set_style_color_all(btn_ok, ALG_STYLE_BORDER_COLOR, accent);
    alg_widget_set_style_number(btn_ok, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn_ok, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    algui::layout_item(btn_ok).width(80.0f).height(28.0f);

    alg_widget btn_cancel = alg_button_create(btn_row.handle(), &zr, "取消");
    alg_widget_set_font_size(btn_cancel, 12.5f);
    alg_widget_set_style_color_all(btn_cancel, ALG_STYLE_BACKGROUND, btn_bg);
    alg_widget_set_style_color(btn_cancel, ALG_STYLE_BACKGROUND, btn_hv, ALG_STATE_HOVER);
    alg_widget_set_style_color(btn_cancel, ALG_STYLE_BACKGROUND, btn_pr, ALG_STATE_PRESSED);
    alg_widget_set_style_color_all(btn_cancel, ALG_STYLE_TEXT_COLOR, ink);
    alg_widget_set_style_color_all(btn_cancel, ALG_STYLE_BORDER_COLOR, inp_bd);
    alg_widget_set_style_number(btn_cancel, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn_cancel, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    algui::layout_item(btn_cancel).width(80.0f).height(28.0f);

    algui_color_palette_on_change(pal, [](alg_widget, alg_color c, void* u) {
        auto* ct = static_cast<Ctx*>(u);
        if (!ct || ct->syncing) return;
        ct->cur = {c.r, c.g, c.b, 255};
        ct->sync_ui(true, false);
    }, ctx);
    algui_edit_box_on_change(ed, [](alg_widget w, void* u) {
        auto* ct = static_cast<Ctx*>(u);
        if (!ct || ct->syncing) return;
        const char* txt = alg_widget_get_text(w);
        if (!txt) return;
        alg_color parsed{};
        if (algui_color_parse(txt, &parsed)) {
            ct->cur = {parsed.r, parsed.g, parsed.b, 255};
            ct->sync_ui(false, true);
        }
    }, ctx);
    alg_widget_on_click(btn_ok, [](alg_widget, void* u) { Ctx::commit(static_cast<Ctx*>(u)); }, ctx);
    alg_widget_on_click(btn_cancel, [](alg_widget, void* u) {
        auto* ct = static_cast<Ctx*>(u);
        if (!ct || ct->done) return;
        ct->done = true;
        if (ct->sess) ct->sess->request_close();
    }, ctx);
    alg_widget_on_key(root, [](alg_widget, int32_t key, int32_t, int32_t, int32_t, void* u) -> int32_t {
        auto* ct = static_cast<Ctx*>(u);
        if (!ct || ct->done) return 0;
        if (key == ALG_KEY_ESCAPE) {
            ct->done = true;
            if (ct->sess) ct->sess->request_close();
            return 1;
        }
        if (key == ALG_KEY_ENTER) {
            Ctx::commit(ct);
            return 1;
        }
        return 0;
    }, ctx);

    ctx->sync_ui(true, true);
    algui_layout_apply(root);

    if (show) {
        finalize_and_show_dialog(std::move(sess), true);
        return nullptr;
    }
    return sess;
}

//  2) 首批 3 个典型 e.exe JSON+CSS 业务对话框（共享 theme.h 暗色样式）

/// DLG 272：菜单编辑器（真实读写当前窗口 eobjparse::sections::Form::menus + 完整 77 快捷键 + 转到被选择事件）
std::unique_ptr<DialogSession> open_menu_editor_dialog(IdeApp& app, bool show,
                                                              bool* out_zero_diag) {
    if (app.debug_readonly) return {};
    struct State {
        IdeApp* app = nullptr;
        size_t form_idx = 0;
        bool has_form = false;
        std::vector<core::DesignerMenuRow> rows;
        std::vector<std::string> shortcuts;
        int32_t cur = 0;
        bool syncing = false;
        alg_widget ed_cap =  0;
        alg_widget ed_name =  0;
        alg_widget cmb_key =  0;
        alg_widget chk_chk =  0;
        alg_widget chk_en =  0;
        alg_widget chk_vis =  0;
        alg_widget list =  0;
        alg_widget status_lbl =  0;
    };
    auto* st = new State{&app};
    st->shortcuts = core::form_menu_shortcut_labels();

    if (app.project_doc.loaded && !app.project_doc.raw.resource.forms.empty()) {
        st->form_idx = (app.active_form_index >= 0 &&
                        static_cast<size_t>(app.active_form_index) < app.project_doc.raw.resource.forms.size())
                           ? static_cast<size_t>(app.active_form_index)
                           : 0u;
        st->has_form = true;
        st->rows = core::load_form_menu_rows(app.project_doc.raw.resource.forms[st->form_idx]);
    } else if (!app.project_doc.loaded) {
        // 演示预览态（未打开工程）：预置常见菜单结构便于体验，确认时自动确保工程就绪并写入
        st->rows = {
            {0u, 0, "&F.文件", "菜单_文件", "", 0, false, true, true, 0u},
            {0u, 1, "&N.新建", "菜单_新建", "", 14, false, true, true, 0u}, // Ctrl+N
            {0u, 1, "&O.打开...", "菜单_打开", "", 15, false, true, true, 0u}, // Ctrl+O
            {0u, 1, "-", "菜单_分隔1", "", 0, false, true, true, 0u},
            {0u, 1, "&X.退出", "菜单_退出", "", 0, false, true, true, 0u},
            {0u, 0, "&H.帮助", "菜单_帮助", "", 0, false, true, true, 0u},
            {0u, 1, "&A.关于本程序", "菜单_关于", "", 27, false, true, true, 0u}, // F1
        };
    }

    auto set_status = [](State* s, const std::string& msg) {
        if (s && s->status_lbl) alg_widget_set_text(s->status_lbl, msg.c_str());
    };

    auto rebuild_list = [](State* s) {
        if (!s || !s->list) return;
        algui::ListView lv(s->list);
        lv.clear_rows();
        for (const auto& r : s->rows) {
            std::string indented;
            for (int i = 0; i < r.level; ++i) indented += "···· ";
            indented += r.caption.empty() ? "(未命名)" : r.caption;
            std::string flags;
            if (r.checked) flags += "选中 ";
            if (!r.enabled) flags += "禁用 ";
            if (!r.visible) flags += "隐藏";
            if (flags.empty()) flags = "正常";
            const char* key = (r.shortcut_idx >= 0 && r.shortcut_idx < static_cast<int32_t>(s->shortcuts.size()))
                                  ? s->shortcuts[static_cast<size_t>(r.shortcut_idx)].c_str()
                                  : "（无）";
            const char* cells[4] = {indented.c_str(), r.name.c_str(), key, flags.c_str()};
            lv.add_row(cells, 4);
        }
        if (s->cur >= 0 && s->cur < static_cast<int32_t>(s->rows.size())) {
            algui_list_view_set_selected(s->list, s->cur);
        }
    };

    auto load_fields = [](State* s) {
        if (!s) return;
        s->syncing = true;
        if (s->cur < 0 || s->cur >= static_cast<int32_t>(s->rows.size())) {
            if (s->ed_cap) alg_widget_set_text(s->ed_cap, "");
            if (s->ed_name) alg_widget_set_text(s->ed_name, "");
            if (s->cmb_key) algui_combo_box_set_selected(s->cmb_key, 0);
            if (s->chk_chk) algui_check_box_set_checked(s->chk_chk, 0);
            if (s->chk_en) algui_check_box_set_checked(s->chk_en, 1);
            if (s->chk_vis) algui_check_box_set_checked(s->chk_vis, 1);
            s->syncing = false;
            return;
        }
        const auto& r = s->rows[static_cast<size_t>(s->cur)];
        if (s->ed_cap) alg_widget_set_text(s->ed_cap, r.caption.c_str());
        if (s->ed_name) alg_widget_set_text(s->ed_name, r.name.c_str());
        if (s->cmb_key) algui_combo_box_set_selected(s->cmb_key, r.shortcut_idx);
        if (s->chk_chk) algui_check_box_set_checked(s->chk_chk, r.checked ? 1 : 0);
        if (s->chk_en) algui_check_box_set_checked(s->chk_en, r.enabled ? 1 : 0);
        if (s->chk_vis) algui_check_box_set_checked(s->chk_vis, r.visible ? 1 : 0);
        s->syncing = false;
    };

    auto commit_fields = [](State* s) {
        if (!s || s->syncing || s->cur < 0 || s->cur >= static_cast<int32_t>(s->rows.size())) return;
        auto& r = s->rows[static_cast<size_t>(s->cur)];
        if (s->ed_cap) r.caption = alg_widget_get_text(s->ed_cap);
        if (s->ed_name) r.name = alg_widget_get_text(s->ed_name);
        if (s->cmb_key) r.shortcut_idx = std::max(0, algui_combo_box_selected(s->cmb_key));
        if (s->chk_chk) r.checked = algui_check_box_is_checked(s->chk_chk) != 0;
        if (s->chk_en) r.enabled = algui_check_box_is_checked(s->chk_en) != 0;
        if (s->chk_vis) r.visible = algui_check_box_is_checked(s->chk_vis) != 0;
    };

    auto persist_to_project = [set_status](State* s) -> bool {
        if (!s || !s->app) return false;
        IdeApp& a = *s->app;
        if (!a.project_doc.loaded) {
            if (!ensure_project_doc_ready(a)) {
                set_status(s, "无法初始化当前工程文档，菜单未保存。");
                return false;
            }
        }
        if (a.project_doc.raw.resource.forms.empty()) {
            set_status(s, "当前工程不包含窗口（控制台/DLL/模块工程无窗口菜单）。");
            return false;
        }
        const size_t fi = (a.active_form_index >= 0 &&
                           static_cast<size_t>(a.active_form_index) < a.project_doc.raw.resource.forms.size())
                              ? static_cast<size_t>(a.active_form_index)
                              : 0u;
        std::string err;
        if (!core::save_form_menu_rows(a.project_doc.raw.resource.forms[fi],
                                       a.project_doc.raw.program.allocatedId,
                                       s->rows, err)) {
            set_status(s, "校验失败：" + err);
            return false;
        }
        a.project_doc.raw.resource.present = true;
        a.project_doc.dirty = true;
        if (a.fne_host.is_bridged() && a.fne_host.core_loaded() && !a.fne_host.live_units().empty()) {
            (void)a.fne_host.set_form_menus(a.project_doc.raw.resource.forms[fi].menus);
            refresh_designer_frame(a);
        }
        if (a.designer_canvas) alg_widget_invalidate(a.designer_canvas);
        log_out(a, ALG_CONSOLE_INFO,
                "菜单编辑器已写入当前窗口 eobjparse::Form::menus（共 " + std::to_string(s->rows.size()) + " 项）");
        sync_status_and_title(a, ("已保存窗口菜单（共 " + std::to_string(s->rows.size()) + " 项）").c_str());
        return true;
    };

    return open_json_dialog(
        app.engine, app.window, "menu_editor", "菜单编辑器", 608, 444, true,
        [st, rebuild_list, load_fields](DialogSession& sess) {
            st->ed_cap = sess.find("me_caption");
            st->ed_name = sess.find("me_name");
            st->cmb_key = sess.find("me_shortcut");
            st->chk_chk = sess.find("me_checked");
            st->chk_en = sess.find("me_enabled");
            st->chk_vis = sess.find("me_visible");
            st->list = sess.find("me_list");
            st->status_lbl = sess.find("me_status");
            if (st->cmb_key) {
                const alg_item_model sm = make_string_vec_model(&st->shortcuts);
                algui_combo_box_set_model(st->cmb_key, &sm);
                algui_combo_box_set_selected(st->cmb_key, 0);
            }
            if (st->list) {
                alg_list_column cols[4]{
                    {"菜单标题", 230.0f, 120.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"名称", 130.0f, 80.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"快捷键", 96.0f, 64.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"状态", 0.0f, 60.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                };
                algui_list_view_set_column_defs(st->list, cols, 4);
                algui_list_view_on_select(
                    st->list,
                    [](alg_widget, int32_t row, void* u) {
                        auto* s = static_cast<State*>(u);
                        if (!s || row < 0 || row >= static_cast<int32_t>(s->rows.size())) return;
                        s->cur = row;
                        s->syncing = true;
                        const auto& r = s->rows[static_cast<size_t>(row)];
                        if (s->ed_cap) alg_widget_set_text(s->ed_cap, r.caption.c_str());
                        if (s->ed_name) alg_widget_set_text(s->ed_name, r.name.c_str());
                        if (s->cmb_key) algui_combo_box_set_selected(s->cmb_key, r.shortcut_idx);
                        if (s->chk_chk) algui_check_box_set_checked(s->chk_chk, r.checked ? 1 : 0);
                        if (s->chk_en) algui_check_box_set_checked(s->chk_en, r.enabled ? 1 : 0);
                        if (s->chk_vis) algui_check_box_set_checked(s->chk_vis, r.visible ? 1 : 0);
                        s->syncing = false;
                    },
                    st);
                st->cur = st->rows.empty() ? -1 : 0;
                rebuild_list(st);
                load_fields(st);
            }
            sess.cleanup = [st] { delete st; };
        },
        [st, rebuild_list, load_fields, commit_fields, persist_to_project, set_status](DialogSession& sess, const char* cmd, const char*) {
            commit_fields(st);
            if (std::strcmp(cmd, "indent_left") == 0 && st->cur >= 0 && st->cur < static_cast<int32_t>(st->rows.size())) {
                st->rows[static_cast<size_t>(st->cur)].level = std::max(0, st->rows[static_cast<size_t>(st->cur)].level - 1);
                rebuild_list(st);
            } else if (std::strcmp(cmd, "indent_right") == 0 && st->cur >= 0 && st->cur < static_cast<int32_t>(st->rows.size())) {
                const int32_t max_lvl = (st->cur == 0) ? 0 : std::min(4, st->rows[static_cast<size_t>(st->cur - 1)].level + 1);
                st->rows[static_cast<size_t>(st->cur)].level = std::min(max_lvl, st->rows[static_cast<size_t>(st->cur)].level + 1);
                rebuild_list(st);
            } else if (std::strcmp(cmd, "move_up") == 0 && st->cur > 0) {
                std::swap(st->rows[static_cast<size_t>(st->cur)], st->rows[static_cast<size_t>(st->cur - 1)]);
                --st->cur;
                if (st->cur == 0) st->rows[0].level = 0;
                rebuild_list(st);
            } else if (std::strcmp(cmd, "move_down") == 0 && st->cur >= 0 && st->cur + 1 < static_cast<int32_t>(st->rows.size())) {
                std::swap(st->rows[static_cast<size_t>(st->cur)], st->rows[static_cast<size_t>(st->cur + 1)]);
                ++st->cur;
                if (st->cur == 1) st->rows[0].level = 0;
                rebuild_list(st);
            } else if (std::strcmp(cmd, "insert_before") == 0 || std::strcmp(cmd, "insert_after") == 0) {
                const int32_t lvl = (!st->rows.empty() && st->cur >= 0) ? st->rows[static_cast<size_t>(st->cur)].level : 0;
                const int32_t pos = st->rows.empty() ? 0 : (std::strcmp(cmd, "insert_before") == 0 ? st->cur : st->cur + 1);
                const std::string nm = "菜单项_" + std::to_string(st->rows.size() + 1);
                core::DesignerMenuRow nr;
                nr.level = (pos == 0) ? 0 : lvl;
                nr.caption = "新菜单项";
                nr.name = nm;
                st->rows.insert(st->rows.begin() + pos, std::move(nr));
                st->cur = pos;
                rebuild_list(st);
                load_fields(st);
            } else if (std::strcmp(cmd, "delete_item") == 0 && !st->rows.empty() && st->cur >= 0) {
                st->rows.erase(st->rows.begin() + st->cur);
                if (!st->rows.empty()) st->rows[0].level = 0;
                st->cur = std::min(st->cur, static_cast<int32_t>(st->rows.size()) - 1);
                rebuild_list(st);
                load_fields(st);
            } else if (std::strcmp(cmd, "gen_event") == 0) {
                if (st->cur < 0 || st->cur >= static_cast<int32_t>(st->rows.size())) {
                    set_status(st, "请先选中一个非分隔线菜单项。");
                    return;
                }
                const auto& r = st->rows[static_cast<size_t>(st->cur)];
                if (r.caption == "-" || r.name.empty()) {
                    set_status(st, "分隔线或空名称菜单项不能生成事件。");
                    return;
                }
                const std::string mname = r.name;
                if (persist_to_project(st)) {
                    (void)open_or_create_menu_click_event(*st->app, mname);
                    sess.request_close();
                }
            } else if (std::strcmp(cmd, "ok") == 0) {
                if (persist_to_project(st)) {
                    sess.request_close();
                }
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// 提示表格设置对话框（表格线样式/颜色/粗细、字体与字号、七个文字角色颜色）
std::unique_ptr<DialogSession> open_hint_table_settings_dialog(
    IdeApp& app, bool show, alg_window custom_owner) {
    struct State {
        IdeApp*               app = nullptr;
        std::shared_ptr<bool> alive = std::make_shared<bool>(true);
        std::string           font_family;
    };
    auto* st = new State{&app, std::make_shared<bool>(true),
                         app.general_settings.hint_table_font_family.empty()
                             ? std::string(core::default_ide_hint_table_font_family())
                             : app.general_settings.hint_table_font_family};
    auto hex_from_color = [](alg_color c) -> std::string {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "#%02X%02X%02X", static_cast<unsigned>(c.r),
                      static_cast<unsigned>(c.g), static_cast<unsigned>(c.b));
        return std::string(buf);
    };
    auto color_from_hex = [](const std::string& s, alg_color fallback) -> alg_color {
        alg_color c{};
        if (!algui_color_parse(s.c_str(), &c)) return fallback;
        c.a = 255;
        return c;
    };
    return open_json_dialog(
        app.engine, custom_owner ? custom_owner : app.window, "hint_table", "提示表格设置",
        560, 470, false,
        [st, color_from_hex](DialogSession& sess) {
            const auto& g = st->app->general_settings;
            if (auto w = sess.find("ht_line_style")) {
                const std::string& s = g.hint_table_line_style;
                const int sel = (s == "dashed") ? 1 : (s == "dotted") ? 2 : (s == "dashdot") ? 3 : 0;
                algui_combo_box_set_selected(w, sel);
            }
            if (auto w = sess.find("ht_line_width")) {
                algui_number_box_set(w, std::clamp<int32_t>(g.hint_table_line_width, 1, 4));
            }
            if (auto w = sess.find("ht_line_color")) {
                algui_color_picker_set_color(w, color_from_hex(g.hint_table_line_color, alg_color{82, 91, 104, 255}));
            }
            if (auto w = sess.find("ht_font_label")) {
                const std::string t = g.hint_table_font_family + ", " +
                                      std::to_string(g.hint_table_font_size) + "px";
                alg_widget_set_text(w, t.c_str());
            }
            if (auto w = sess.find("ht_font_size")) {
                algui_number_box_set(w, std::clamp<int32_t>(g.hint_table_font_size, 8, 32));
            }
            if (auto w = sess.find("ht_font_bold")) {
                algui_check_box_set_checked(w, g.hint_table_font_bold ? 1 : 0);
            }
            for (int i = 0; i < static_cast<int>(core::kIdeHintRoleCount); ++i) {
                char id[16];
                std::snprintf(id, sizeof(id), "ht_col_%d", i);
                if (auto w = sess.find(id)) {
                    algui_color_picker_set_color(w, color_from_hex(g.hint_table_colors[static_cast<size_t>(i)],
                                                                   alg_color{154, 164, 178, 255}));
                }
            }
            sess.cleanup = [st] {
                if (st->alive) *st->alive = false;
                delete st;
            };
        },
        [st, hex_from_color, color_from_hex](DialogSession& sess, const char* cmd, const char*) {
            auto set_defaults = [&]() {
                const auto cols = core::default_ide_hint_table_colors();
                st->font_family = core::default_ide_hint_table_font_family();
                if (auto w = sess.find("ht_line_style")) algui_combo_box_set_selected(w, 0);
                if (auto w = sess.find("ht_line_width")) algui_number_box_set(w, 1);
                if (auto w = sess.find("ht_line_color")) {
                    algui_color_picker_set_color(w, color_from_hex(core::default_ide_hint_table_line_color(),
                                                                   alg_color{82, 91, 104, 255}));
                }
                if (auto w = sess.find("ht_font_label")) {
                    const std::string t = std::string(core::default_ide_hint_table_font_family()) + ", 12px";
                    alg_widget_set_text(w, t.c_str());
                }
                if (auto w = sess.find("ht_font_size")) algui_number_box_set(w, 12);
                if (auto w = sess.find("ht_font_bold")) algui_check_box_set_checked(w, 0);
                for (int i = 0; i < static_cast<int>(core::kIdeHintRoleCount); ++i) {
                    char id[16];
                    std::snprintf(id, sizeof(id), "ht_col_%d", i);
                    if (auto w = sess.find(id)) {
                        algui_color_picker_set_color(w, color_from_hex(cols[static_cast<size_t>(i)],
                                                                       alg_color{154, 164, 178, 255}));
                    }
                }
            };
            if (std::strcmp(cmd, "pick_ht_font") == 0) {
                DialogSession* sp = &sess;
                open_hint_table_font_dialog(
                    *st->app, true, [st, alive = st->alive, sp]() {
                        if (!*alive || !sp) return;
                        const auto& g2 = st->app->general_settings;
                        st->font_family = g2.hint_table_font_family.empty()
                            ? std::string(core::default_ide_hint_table_font_family())
                            : g2.hint_table_font_family;
                        if (auto lbl = sp->find("ht_font_label")) {
                            const std::string t = st->font_family + ", " +
                                                  std::to_string(g2.hint_table_font_size) + "px";
                            alg_widget_set_text(lbl, t.c_str());
                        }
                        if (auto n = sp->find("ht_font_size")) {
                            algui_number_box_set(n, std::clamp<int32_t>(g2.hint_table_font_size, 8, 32));
                        }
                    }, sess.win);
                return;
            }
            if (std::strcmp(cmd, "reset") == 0) {
                set_defaults();
                return;
            }
            if (std::strcmp(cmd, "ok") == 0) {
                auto& g = st->app->general_settings;
                if (!st->font_family.empty()) g.hint_table_font_family = st->font_family;
                if (auto w = sess.find("ht_line_style")) {
                    static const char* kStyles[] = {"solid", "dashed", "dotted", "dashdot"};
                    const int sel = std::clamp(algui_combo_box_selected(w), 0, 3);
                    g.hint_table_line_style = kStyles[sel];
                }
                if (auto w = sess.find("ht_line_width")) {
                    g.hint_table_line_width = std::clamp<int32_t>(dialog_number_value(w), 1, 4);
                }
                if (auto w = sess.find("ht_line_color")) {
                    g.hint_table_line_color = hex_from_color(algui_color_picker_color(w));
                }
                if (auto w = sess.find("ht_font_size")) {
                    g.hint_table_font_size = std::clamp<int32_t>(dialog_number_value(w), 8, 32);
                }
                if (auto w = sess.find("ht_font_bold")) {
                    g.hint_table_font_bold = algui_check_box_is_checked(w) != 0;
                }
                for (int i = 0; i < static_cast<int>(core::kIdeHintRoleCount); ++i) {
                    char id[16];
                    std::snprintf(id, sizeof(id), "ht_col_%d", i);
                    if (auto w = sess.find(id)) {
                        g.hint_table_colors[static_cast<size_t>(i)] = hex_from_color(algui_color_picker_color(w));
                    }
                }
                std::string err;
                if (!core::save_ide_general_settings(g, &err)) {
                    log_out(*st->app, ALG_CONSOLE_WARN, "保存提示表格设置失败：" + err);
                    return;
                }
                hint_table_refresh_settings(*st->app);
                if (st->app->window) alg_widget_invalidate(alg_window_root(st->app->window));
                sess.request_close();
            }
        },
        show);
}

/// DLG 282：系统配置对话框（5 页签：基本 / 输入与编辑 / 显示与配色 / 语法配色 / 编译与目录）

/// 编译前 / 编译后单条动作编辑对话框（支持宏插入、内置 @hash 模板、外部程序浏览）
std::unique_ptr<DialogSession> open_build_action_edit_dialog(
    IdeApp& app,
    bool is_post_build,
    const core::IdeBuildAction& initial,
    std::function<void(const core::IdeBuildAction&)> on_ok,
    bool show,
    bool* out_zero_diag,
    alg_window custom_owner) {
    struct State {
        IdeApp*                                         app = nullptr;
        core::IdeBuildAction                            initial;
        std::function<void(const core::IdeBuildAction&)> on_ok;
        std::shared_ptr<bool>                           alive = std::make_shared<bool>(true);
    };
    auto* st = new State{&app, initial, std::move(on_ok)};
    const bool is_edit = !initial.command.empty();
    const char* title = is_post_build
        ? (is_edit ? "编辑编译后动作" : "添加编译后动作")
        : (is_edit ? "编辑编译前动作" : "添加编译前动作");

    return open_json_dialog(
        app.engine, custom_owner ? custom_owner : app.window, "build_action_edit", title, 576, 336, false,
        [st](DialogSession& sess) {
            if (auto w = sess.find("bae_name")) alg_widget_set_text(w, st->initial.name.c_str());
            if (auto w = sess.find("bae_cmd")) {
                alg_widget_set_text(w, st->initial.command.c_str());
                alg_widget_set_focus(w);
            }
            if (auto w = sess.find("bae_enabled")) {
                algui_check_box_set_checked(w, st->initial.enabled ? 1 : 0);
            }
            if (auto w = sess.find("bae_ignore_fail")) {
                algui_check_box_set_checked(w, st->initial.ignore_failure ? 1 : 0);
            }
            sess.cleanup = [st] {
                if (st->alive) *st->alive = false;
                delete st;
            };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            auto get_txt = [&](const char* id) -> std::string {
                if (auto w = sess.find(id)) {
                    const char* t = alg_widget_get_text(w);
                    return t ? std::string(t) : std::string{};
                }
                return {};
            };
            auto append_macro = [&](const char* token) {
                auto w = sess.find("bae_cmd");
                if (!w || !token) return;
                std::string cur = get_txt("bae_cmd");
                if (!cur.empty() && cur.back() != ' ' && cur.back() != '\t' &&
                    cur.back() != '"' && cur.back() != '=') {
                    cur.push_back(' ');
                }
                cur += token;
                alg_widget_set_text(w, cur.c_str());
                alg_widget_set_focus(w);
            };
            auto apply_hash_tpl = [&](const char* name_txt, const char* cmd_txt) {
                if (auto wn = sess.find("bae_name")) alg_widget_set_text(wn, name_txt);
                if (auto wc = sess.find("bae_cmd")) {
                    alg_widget_set_text(wc, cmd_txt);
                    alg_widget_set_focus(wc);
                }
            };
            auto trim_str = [](std::string s) {
                size_t b = 0, e = s.size();
                while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
                while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
                return s.substr(b, e - b);
            };

            if (std::strcmp(cmd, "browse_exe") == 0 && st->app) {
                std::shared_ptr<bool> alive = st->alive;
                alg_widget target = sess.find("bae_cmd");
                open_ide_file_dialog(
                    *st->app, ALGUI_FILE_DLG_OPEN, "选择外部可执行文件或脚本",
                    "可执行文件或脚本 (*.exe;*.bat;*.cmd;*.ps1;*.sh)|*.exe;*.bat;*.cmd;*.ps1;*.sh|所有文件|*.*",
                    [target, alive](const std::string& p) {
                        if (!alive || !*alive || !target || p.empty()) return;
                        const bool need_q = (p.find(' ') != std::string::npos);
                        const std::string quoted = need_q ? ("\"" + p + "\"") : p;
                        const char* raw = alg_widget_get_text(target);
                        std::string cur = raw ? std::string(raw) : std::string{};
                        size_t b = 0;
                        while (b < cur.size() && std::isspace(static_cast<unsigned char>(cur[b]))) ++b;
                        if (b >= cur.size()) {
                            cur = quoted + " \"$(TargetPath)\"";
                        } else {
                            if (cur.back() != ' ' && cur.back() != '\t') cur.push_back(' ');
                            cur += quoted;
                        }
                        alg_widget_set_text(target, cur.c_str());
                        alg_widget_set_focus(target);
                    },
                    true, sess.win);
            } else if (std::strcmp(cmd, "ins_target_path") == 0) {
                append_macro("\"$(TargetPath)\"");
            } else if (std::strcmp(cmd, "ins_target_dir") == 0) {
                append_macro("\"$(TargetDir)\"");
            } else if (std::strcmp(cmd, "ins_target_name") == 0) {
                append_macro("$(TargetName)");
            } else if (std::strcmp(cmd, "ins_project_dir") == 0) {
                append_macro("\"$(ProjectDir)\"");
            } else if (std::strcmp(cmd, "ins_arch") == 0) {
                append_macro("$(Arch)");
            } else if (std::strcmp(cmd, "ins_mode") == 0) {
                append_macro("$(Mode)");
            } else if (std::strcmp(cmd, "ins_target_ext") == 0) {
                append_macro("$(TargetExt)");
            } else if (std::strcmp(cmd, "tpl_hash_both") == 0) {
                apply_hash_tpl("计算产物哈希 (MD5 + SHA-256)", "@hash md5,sha256 \"$(TargetPath)\"");
            } else if (std::strcmp(cmd, "tpl_hash_md5") == 0) {
                apply_hash_tpl("计算产物 MD5", "@hash md5 \"$(TargetPath)\"");
            } else if (std::strcmp(cmd, "tpl_hash_sha256") == 0) {
                apply_hash_tpl("计算产物 SHA-256", "@hash sha256 \"$(TargetPath)\"");
            } else if (std::strcmp(cmd, "ok") == 0) {
                const std::string c = trim_str(get_txt("bae_cmd"));
                if (c.empty()) {
                    if (auto wh = sess.find("bae_hint")) {
                        alg_widget_set_text(wh, "请输入要执行的命令行（例如 @hash md5,sha256 \"$(TargetPath)\" 或外部命令）");
                        alg_widget_set_style_color_all(wh, ALG_STYLE_TEXT_COLOR, {224, 92, 92, 255});
                    }
                    if (auto wc = sess.find("bae_cmd")) alg_widget_set_focus(wc);
                    return;
                }
                core::IdeBuildAction res;
                res.name = trim_str(get_txt("bae_name"));
                res.command = c;
                res.enabled = !sess.find("bae_enabled") || algui_check_box_is_checked(sess.find("bae_enabled")) != 0;
                res.ignore_failure = sess.find("bae_ignore_fail") &&
                                     algui_check_box_is_checked(sess.find("bae_ignore_fail")) != 0;
                if (st->on_ok) st->on_ok(res);
                sess.request_close();
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

std::unique_ptr<DialogSession> open_sys_config_dialog(IdeApp& app, bool show,
                                                             bool* out_zero_diag) {
    static constexpr auto& kSchemeIds = core::kIdeCodeSchemeIds;
    static constexpr const char* kSchemeLabels[] = {
        "经典暗色（默认）", "易语言经典浅灰", "高对比度深炭黑", "海洋深蓝", "VS 2026 暗色"
    };
    static constexpr int kBuiltins = static_cast<int>(std::size(kSchemeIds));
    static_assert(std::size(kSchemeLabels) == kBuiltins);
    static constexpr auto& kColorFields = core::kIdeCodeColorFields;
    static constexpr int kFieldCount = static_cast<int>(std::size(kColorFields));
    static constexpr auto scheme_index_of = [](const core::IdeEditorSettings& es, bool lt) {
        if (const auto* p = es.active_profile())
            return kBuiltins + static_cast<int>(p - es.profiles.data());
        if (lt) return 1;
        for (int i = 0; i < kBuiltins; ++i)
            if (i != 1 && es.color_scheme == kSchemeIds[i]) return i;
        return 0;
    };

    struct SysCfgState;
    struct ColorItemBinding {
        SysCfgState* owner = nullptr;
        int index = 0;
    };
    struct SysCfgState {
        explicit SysCfgState(IdeApp& owner)
            : preview(owner.active_code_editor()), app(&owner), draft(owner.editor_settings) {}

        CodeAppearancePreview             preview;
        alg_widget                        opacity_slider = 0;
        alg_timer                         path_timer = 0;
        IdeApp*                           app = nullptr;
        core::IdeEditorSettings           draft;
        std::vector<std::string>          labels;
        int                               index = 0;
        bool                              working_light = false;
        bool                              scheme_touched = false;
        bool                              colors_dirty = false;
        bool                              syncing = false;
        alg_widget                        image_path = 0, image_opacity = 0, image_mode = 0;
        alg_widget                        rename_btn = 0, delete_btn = 0, hint = 0;
        alg_widget                        cmb_scheme = 0;
        alg_widget                        cmb_syntax_scheme = 0;
        alg_widget                        pickers[kFieldCount]{};
        alg_widget                        hex_edits[kFieldCount]{};
        ColorItemBinding                  bindings[kFieldCount]{};
        std::shared_ptr<bool>             alive = std::make_shared<bool>(true);
        std::vector<core::IdeBuildAction> pre_actions;
        std::vector<core::IdeBuildAction> post_actions;
        CheckedListModel                  pre_model;
        CheckedListModel                  post_model;
        alg_window                        dlg_win = 0;

        core::IdeCodeProfile* profile() {
            return index < kBuiltins ? nullptr : &draft.profiles[index - kBuiltins];
        }
        core::IdeCodeColorScheme& colors() {
            if (auto* p = profile()) return p->colors;
            return working_light ? draft.custom_colors_light : draft.custom_colors_dark;
        }
        core::IdeCodeBackdrop& backdrop() {
            if (auto* p = profile()) return p->backdrop;
            return working_light ? draft.backdrop_light : draft.backdrop_dark;
        }
        static void copy_colors(const core::IdeEditorSettings& from, core::IdeEditorSettings& to) {
            to.color_scheme = from.color_scheme;
            to.custom_colors_dark = from.custom_colors_dark;
            to.custom_colors_light = from.custom_colors_light;
            to.backdrop_dark = from.backdrop_dark;
            to.backdrop_light = from.backdrop_light;
            to.profiles = from.profiles;
        }
        core::IdeCodeProfile snapshot(const std::string& name) {
            const auto* p = profile();
            return {name, p ? p->base : draft.color_scheme,
                    core::resolve_effective_code_colors(draft, working_light), backdrop()};
        }
        bool save_new_scheme(const std::string& name) {
            // 另存新方案后立即持久化并启用，确保重启或直接点取消都不会丢失用户刚保存的配色与动态背景。
            auto saved = app->editor_settings;
            for (const auto& p : saved.profiles) {
                if (p.name == name) {
                    alg_widget_set_text(hint, "此名称仍在使用，请先应用改名或删除操作。");
                    return false;
                }
            }
            const auto new_prof = snapshot(name);
            saved.profiles.push_back(new_prof);
            saved.color_scheme = "custom:" + name;
            std::string error;
            if (!core::save_ide_editor_settings(saved, &error)) {
                alg_widget_set_text(hint, "方案未保存，请检查配置文件权限后重试。");
                log_out(*app, ALG_CONSOLE_WARN, "保存配色方案失败：" + error);
                return false;
            }

            // 把本次调色留给新方案，随后应用时保留原内置方案的颜色和背景。
            if (auto* source = profile()) {
                for (const auto& p : app->editor_settings.profiles) {
                    if (p.name == source->name) {
                        *source = p;
                        break;
                    }
                }
            } else {
                colors() = working_light ? saved.custom_colors_light : saved.custom_colors_dark;
                backdrop() = working_light ? saved.backdrop_light : saved.backdrop_dark;
            }
            draft.profiles.push_back(new_prof);
            draft.color_scheme = saved.color_scheme;
            app->editor_settings.profiles = std::move(saved.profiles);
            app->editor_settings.color_scheme = saved.color_scheme;
            app->light_theme = (new_prof.base == "classic_light");
            app->general_settings.light_theme = app->light_theme;
            app->general_settings.light_theme_explicit = true;
            if (!app->suppress_mru_persist) {
                (void)core::save_ide_general_settings(app->general_settings);
            }
            scheme_touched = true;
            colors_dirty = true;
            apply_ide_theme(*app);
            return true;
        }
        void cancel_path_timer() {
            if (path_timer) alg_timer_cancel(app->engine, path_timer);
            path_timer = 0;
        }
        void flush_backdrop() {
            cancel_path_timer();
            auto& bg = backdrop();
            const char* text = alg_widget_get_text(image_path);
            const std::string next_path = text ? text : "";
            const int next_opacity = std::clamp(dialog_number_value(image_opacity), 0, 100);
            const int next_mode = std::clamp(algui_combo_box_selected(image_mode), 0, 3);
            if (bg.path != next_path || bg.opacity != next_opacity || bg.mode != next_mode) {
                colors_dirty = true;
            }
            bg.path = next_path;
            bg.opacity = next_opacity;
            bg.mode = next_mode;
        }
        void preview_path() {
            flush_backdrop();
            colors_dirty = true;
            preview.update(*app, draft, working_light, false);
        }
        void change_opacity(int value) {
            if (syncing) return;
            syncing = true;
            const int opacity = std::clamp(value, 0, 100);
            algui_slider_set_value(opacity_slider, static_cast<float>(opacity));
            algui_number_box_set(image_opacity, opacity);
            syncing = false;
            if (backdrop().opacity == opacity) return;
            backdrop().opacity = opacity;
            colors_dirty = true;
            preview.update(*app, draft, working_light, false);
        }
        void rebuild_labels() {
            syncing = true;
            labels.assign(std::begin(kSchemeLabels), std::end(kSchemeLabels));
            for (const auto& p : draft.profiles) labels.push_back(p.name);
            const auto model = make_string_vec_model(&labels);
            for (auto combo : {cmb_scheme, cmb_syntax_scheme})
                if (combo) algui_combo_box_set_model(combo, &model);
            syncing = false;
        }
        bool validate_colors() {
            const auto eff = core::resolve_effective_code_colors(draft, working_light);
            for (int i = 0; i < kFieldCount; ++i) {
                if (!hex_edits[i]) continue;
                const char* raw = alg_widget_get_text(hex_edits[i]);
                uint8_t r = 0, g = 0, b = 0, a = 255;
                if (raw && core::parse_ide_hex_color(raw, r, g, b, a)) {
                    const std::string fmt = core::format_ide_hex_color(r, g, b, a);
                    const auto field = kColorFields[i].member;
                    if (eff.*field != fmt) {
                        auto& dst = colors().*field;
                        if (!profile() && core::preset_ide_code_colors(draft.color_scheme, working_light).*field == fmt)
                            dst.clear();
                        else
                            dst = fmt;
                        colors_dirty = true;
                    }
                    continue;
                }
                const std::string message = std::string(kColorFields[i].label) + "颜色无效，请输入 #RRGGBB 或 #RRGGBBAA。";
                alg_widget_set_text(hint, message.c_str());
                alg_widget_set_focus(hex_edits[i]);
                return false;
            }
            return true;
        }
        void change_color(int i, const std::string& hex) {
            const auto field = kColorFields[i].member;
            auto& value = colors().*field;
            if (!profile() && core::preset_ide_code_colors(draft.color_scheme, working_light).*field == hex)
                value.clear();
            else value = hex;
            colors_dirty = true;
            preview.update(*app, draft, working_light);
        }
    };

    auto* st = new SysCfgState(app);
    const int init_idx = scheme_index_of(st->draft, app.light_theme);
    st->pre_actions = app.general_settings.pre_build_actions;
    st->post_actions = app.general_settings.post_build_actions;
    for (int i = 0; i < kFieldCount; ++i) st->bindings[i] = {st, i};

    auto rebuild_action_list = [](std::vector<core::IdeBuildAction>& actions,
                                  CheckedListModel& model, int32_t select_row) {
        model.all_items.clear();
        model.all_items.reserve(actions.size());
        for (size_t i = 0; i < actions.size(); ++i) {
            const auto& act = actions[i];
            CheckedListItem it;
            it.checked = act.enabled;
            it.col1 = std::to_string(i + 1);
            it.col2 = act.name.empty() ? "(未命名动作)" : act.name;
            it.col3 = act.command;
            it.col4 = core::build_action_ignores_failure(act) ? "忽略" : "中止";
            model.all_items.push_back(std::move(it));
        }
        model.rebuild_filter("");
        if (model.list && !actions.empty()) {
            const int32_t clamped = std::clamp(select_row, 0, static_cast<int32_t>(actions.size()) - 1);
            algui_list_view_set_selected(model.list, clamped);
        }
    };

    auto edit_action_at = [rebuild_action_list](SysCfgState* s, bool is_post, int32_t row) {
        if (!s || !s->app) return;
        auto& vec = is_post ? s->post_actions : s->pre_actions;
        if (row < 0 || row >= static_cast<int32_t>(vec.size())) return;
        const core::IdeBuildAction cur = vec[static_cast<size_t>(row)];
        std::shared_ptr<bool> alive = s->alive;
        open_build_action_edit_dialog(
            *s->app, is_post, cur,
            [s, alive, is_post, row, rebuild_action_list](const core::IdeBuildAction& updated) {
                if (!alive || !*alive) return;
                auto& dst = is_post ? s->post_actions : s->pre_actions;
                auto& dmdl = is_post ? s->post_model : s->pre_model;
                if (row >= 0 && row < static_cast<int32_t>(dst.size())) {
                    dst[static_cast<size_t>(row)] = updated;
                    rebuild_action_list(dst, dmdl, row);
                }
            },
            true, nullptr, s->dlg_win);
    };

    static constexpr auto refresh_color_widgets = [](SysCfgState* s) {
        if (!s) return;
        s->syncing = true;
        const auto eff = core::resolve_effective_code_colors(s->draft, s->working_light);
        for (int i = 0; i < kFieldCount; ++i) {
            const std::string& hex = eff.*(kColorFields[i].member);
            uint8_t r = 0, g = 0, b = 0, a = 255;
            if (core::parse_ide_hex_color(hex, r, g, b, a)) {
                if (s->pickers[i]) algui_color_picker_set_color(s->pickers[i], {r, g, b, a});
                if (s->hex_edits[i]) {
                    const std::string fmt = core::format_ide_hex_color(r, g, b, a);
                    alg_widget_set_text(s->hex_edits[i], fmt.c_str());
                }
            }
        }
        s->syncing = false;
    };
    static constexpr auto set_working_scheme = [](SysCfgState* s, int32_t idx, bool mark_touched) {
        if (!s || s->syncing) return;
        if (idx < 0 || idx >= static_cast<int32_t>(s->labels.size())) return;
        s->syncing = true;
        s->index = idx;
        const auto* p = s->profile();
        s->draft.color_scheme = p ? "custom:" + p->name : kSchemeIds[idx];
        s->working_light = p ? p->base == "classic_light" : idx == 1;
        if (mark_touched) s->scheme_touched = true;
        s->cancel_path_timer();
        alg_widget_set_enabled(s->rename_btn, p != nullptr);
        alg_widget_set_enabled(s->delete_btn, p != nullptr);
        alg_widget_set_text(s->hint, "点击色块或输入 #RRGGBB / #RRGGBBAA，在当前代码页实时预览。取消可还原。");
        const auto& bg = s->backdrop();
        alg_widget_set_text(s->image_path, bg.path.c_str());
        algui_number_box_set(s->image_opacity, bg.opacity);
        algui_slider_set_value(s->opacity_slider, static_cast<float>(bg.opacity));
        algui_combo_box_set_selected(s->image_mode, bg.mode);
        if (s->cmb_scheme && algui_combo_box_selected(s->cmb_scheme) != idx) {
            algui_combo_box_set_selected(s->cmb_scheme, idx);
        }
        if (s->cmb_syntax_scheme && algui_combo_box_selected(s->cmb_syntax_scheme) != idx) {
            algui_combo_box_set_selected(s->cmb_syntax_scheme, idx);
        }
        s->syncing = false;
        refresh_color_widgets(s);
        s->preview.update(*s->app, s->draft, s->working_light);
    };

    auto refresh_font_summary = [&app](DialogSession& sess) {
        if (auto lbl = sess.find("sc_font_label")) {
            const std::string text = app.editor_settings.font_family + ", " +
                                     std::to_string(app.editor_settings.font_size) + "px";
            alg_widget_set_text(lbl, text.c_str());
        }
        if (auto num_pt = sess.find("sc_font_size")) {
            algui_number_box_set(num_pt, app.editor_settings.font_size);
        }
    };
    auto sync_manifest_input_state = [](DialogSession& sess) {
        alg_widget r_custom = sess.find("sc_manifest_custom");
        const bool is_custom = r_custom && (algui_radio_checked(r_custom) != 0);
        if (auto ed = sess.find("sc_manifest_path")) alg_widget_set_enabled(ed, is_custom ? 1 : 0);
        if (auto btn = sess.find("sc_manifest_browse")) alg_widget_set_enabled(btn, is_custom ? 1 : 0);
    };

    auto populate_general_widgets = [&app, st, sync_manifest_input_state, rebuild_action_list](DialogSession& sess) {
        const auto& g = app.general_settings;
        const auto& es = app.editor_settings;
        const uint32_t ep = g.effective_entry_preference();
        if (auto w = sess.find("sc_boot_form")) algui_radio_set_checked(w, ep == 1u ? 1 : 0);
        if (auto w = sess.find("sc_boot_sub"))  algui_radio_set_checked(w, ep == 2u ? 1 : 0);
        if (auto w = sess.find("sc_autosave"))  algui_number_box_set(w, g.auto_save_minutes);
        if (auto w = sess.find("sc_undo_kb"))   algui_number_box_set(w, g.undo_memory_kb);
        if (auto w = sess.find("sc_bak"))       algui_check_box_set_checked(w, g.save_backup ? 1 : 0);
        if (auto w = sess.find("sc_author"))    algui_check_box_set_checked(w, g.save_author_info ? 1 : 0);
        if (auto w = sess.find("sc_dbg_out"))   alg_widget_set_text(w, g.debug_output_file.c_str());

        if (auto w = sess.find("sc_ime_full"))   algui_radio_set_checked(w, g.ime_mode == 0 ? 1 : 0);
        if (auto w = sess.find("sc_ime_double")) algui_radio_set_checked(w, g.ime_mode == 1 ? 1 : 0);
        if (auto w = sess.find("sc_ime_en"))     algui_radio_set_checked(w, g.ime_mode == 2 ? 1 : 0);
        if (auto w = sess.find("sc_autoclose"))            algui_check_box_set_checked(w, g.auto_close_pairs ? 1 : 0);
        if (auto w = sess.find("sc_autocomplete"))         algui_check_box_set_checked(w, g.auto_complete ? 1 : 0);
        if (auto w = sess.find("sc_autoformat"))           algui_check_box_set_checked(w, g.auto_format ? 1 : 0);
        if (auto w = sess.find("sc_decl_defaults"))        algui_check_box_set_checked(w, g.decl_insert_with_defaults ? 1 : 0);
        if (auto w = sess.find("sc_precompile_prompt_var")) algui_check_box_set_checked(w, g.precompile_prompt_new_var ? 1 : 0);
        if (auto w = sess.find("sc_auto_infer_var"))       algui_check_box_set_checked(w, g.auto_infer_var_type ? 1 : 0);
        if (auto w = sess.find("sc_smart_var_silent"))     algui_check_box_set_checked(w, g.smart_var_auto_create_silent ? 1 : 0);
        if (auto w = sess.find("sc_smart_var_prefix"))     algui_check_box_set_checked(w, g.smart_var_prefix_routing ? 1 : 0);
        if (auto w = sess.find("sc_smart_var_strip"))      algui_check_box_set_checked(w, g.smart_var_strip_prefix ? 1 : 0);
        if (auto w = sess.find("sc_smart_var_global_pfx")) alg_widget_set_text(w, g.smart_var_global_prefixes.c_str());
        if (auto w = sess.find("sc_smart_var_asm_pfx"))    alg_widget_set_text(w, g.smart_var_asm_prefixes.c_str());

        if (auto w = sess.find("sc_stmt_lead"))     algui_number_box_set(w, es.statement_lead);
        if (auto w = sess.find("sc_code_header_pos")) {
            algui_combo_box_set_selected(w, std::clamp(es.code_header_position, 0, 1));
        }
        if (auto w = sess.find("sc_linenum"))       algui_check_box_set_checked(w, es.show_line_numbers ? 1 : 0);
        if (auto w = sess.find("sc_code_grid"))     algui_check_box_set_checked(w, es.show_code_grid ? 1 : 0);
        if (auto w = sess.find("sc_scroll_beyond")) algui_check_box_set_checked(w, es.scroll_beyond_last_line ? 1 : 0);
        if (auto w = sess.find("sc_block_lines"))   algui_check_box_set_checked(w, es.show_block_lines ? 1 : 0);
        if (auto w = sess.find("sc_dotted_branch")) algui_check_box_set_checked(w, es.dotted_branch_lines ? 1 : 0);
        if (auto w = sess.find("sc_arg_lines"))     algui_check_box_set_checked(w, es.show_argument_lines ? 1 : 0);
        if (auto w = sess.find("sc_arg_names"))     algui_check_box_set_checked(w, es.show_argument_names ? 1 : 0);
        if (auto w = sess.find("sc_param_expand_style")) {
            algui_combo_box_set_selected(w, std::clamp(es.param_expand_style, 0, 1));
        }
        if (auto w = sess.find("sc_hover_tip_style")) {
            algui_combo_box_set_selected(w, std::clamp(es.hover_tip_style, 0, 1));
        }
        if (auto w = sess.find("sc_auto_sig_help")) {
            algui_check_box_set_checked(w, es.auto_signature_help ? 1 : 0);
        }
        if (auto w = sess.find("sc_visual_style")) {
            algui_combo_box_set_selected(w, std::clamp(es.visual_interaction_preset(), 0, 2));
        }

        if (auto w = sess.find("sc_design_grid"))    algui_check_box_set_checked(w, app.show_grid ? 1 : 0);
        if (auto w = sess.find("sc_snap_grid"))      algui_check_box_set_checked(w, g.snap_to_grid ? 1 : 0);
        if (auto w = sess.find("sc_nonvisual_tray")) algui_check_box_set_checked(w, g.nonvisual_component_tray ? 1 : 0);
        if (auto w = sess.find("sc_grid_w"))         algui_number_box_set(w, std::clamp(g.grid_width, 2, 64));
        if (auto w = sess.find("sc_grid_h"))         algui_number_box_set(w, std::clamp(g.grid_height, 2, 64));

        if (auto w = sess.find("sc_target_arch")) {
            const auto arch = core::parse_build_arch_key(g.target_arch);
            const auto sel_arch = static_cast<int32_t>(arch);
            algui_combo_box_set_selected(w, sel_arch);
        }
        if (auto w = sess.find("sc_out_dir"))     alg_widget_set_text(w, g.default_output_dir.c_str());
        if (auto w = sess.find("sc_lib_dir")) {
            alg_widget_set_text(w, app.support_lib_settings.lib_dir.c_str());
        }
        if (auto w = sess.find("sc_mod_dirs")) {
            const std::string joined = core::join_ide_module_dirs(g.module_dirs);
            alg_widget_set_text(w, joined.c_str());
        }
        if (auto w = sess.find("sc_fast_array"))       algui_check_box_set_checked(w, g.fast_array_access ? 1 : 0);
        if (auto w = sess.find("sc_dll_stack"))        algui_check_box_set_checked(w, g.dll_stack_check ? 1 : 0);
        if (auto w = sess.find("sc_check_byref"))      algui_check_box_set_checked(w, g.check_byref ? 1 : 0);
        if (auto w = sess.find("sc_check_dead_loop"))  algui_check_box_set_checked(w, g.check_dead_loop ? 1 : 0);
        if (auto w = sess.find("sc_ask_deps"))         algui_check_box_set_checked(w, g.ask_write_deps ? 1 : 0);
        if (auto w = sess.find("sc_save_before_build")) algui_check_box_set_checked(w, g.save_before_build ? 1 : 0);
        if (auto w = sess.find("sc_hint_view")) {
            algui_combo_box_set_selected(w, g.hint_view_mode == 1 ? 1 : 0);
        }
        if (auto w = sess.find("sc_tree_icon_style")) {
            algui_combo_box_set_selected(w, g.tree_icon_style == "phosphor" ? 1 : 0);
        }
        if (auto w = sess.find("sc_show_splash")) {
            algui_check_box_set_checked(w, g.show_splash_screen ? 1 : 0);
        }
        if (auto w = sess.find("sc_show_start_win")) {
            algui_check_box_set_checked(w, g.show_start_window ? 1 : 0);
        }

        const int32_t mm = std::clamp(g.manifest_mode, 0, 2);
        if (auto w = sess.find("sc_manifest_default")) algui_radio_set_checked(w, mm == 0 ? 1 : 0);
        if (auto w = sess.find("sc_manifest_none"))    algui_radio_set_checked(w, mm == 1 ? 1 : 0);
        if (auto w = sess.find("sc_manifest_custom"))  algui_radio_set_checked(w, mm == 2 ? 1 : 0);
        if (auto w = sess.find("sc_manifest_path"))    alg_widget_set_text(w, g.custom_manifest_path.c_str());
        sync_manifest_input_state(sess);
        if (auto w = sess.find("sc_noise_level")) {
            algui_number_box_set(w, static_cast<int32_t>(g.effective_noise_level()));
        }
        if (auto w = sess.find("sc_events_on_debug")) {
            algui_check_box_set_checked(w, g.run_build_actions_on_debug ? 1 : 0);
        }
        st->pre_actions = g.pre_build_actions;
        st->post_actions = g.post_build_actions;
        rebuild_action_list(st->pre_actions, st->pre_model, 0);
        rebuild_action_list(st->post_actions, st->post_model, 0);
    };

    auto apply_settings = [&app, st, refresh_font_summary](DialogSession& sess) {
        if (!st->validate_colors()) {
            algui_tab_set_selected(sess.find("sc_tabs"), 3);
            return false;
        }
        st->flush_backdrop();
        auto editor = app.editor_settings;
        if (auto num_pt = sess.find("sc_font_size")) {
            editor.font_size = std::clamp(
                dialog_number_value(num_pt), core::kMinIdeCodeFontSize, core::kMaxIdeCodeFontSize);
        }
        if (auto num_lead = sess.find("sc_stmt_lead")) {
            editor.statement_lead = std::clamp(
                dialog_number_value(num_lead), core::kMinIdeStatementLead, core::kMaxIdeStatementLead);
        }
        if (auto combo_hdr = sess.find("sc_code_header_pos")) {
            editor.code_header_position = std::clamp(algui_combo_box_selected(combo_hdr), 0, 1);
        }
        if (auto chk_ln = sess.find("sc_linenum")) {
            editor.show_line_numbers = algui_check_box_is_checked(chk_ln) != 0;
        }
        if (auto chk_cg = sess.find("sc_code_grid")) {
            editor.show_code_grid = algui_check_box_is_checked(chk_cg) != 0;
        }
        if (auto chk_sb = sess.find("sc_scroll_beyond")) {
            editor.scroll_beyond_last_line = algui_check_box_is_checked(chk_sb) != 0;
        }
        if (auto w = sess.find("sc_block_lines")) {
            editor.show_block_lines = algui_check_box_is_checked(w) != 0;
        }
        if (auto w = sess.find("sc_dotted_branch")) {
            editor.dotted_branch_lines = algui_check_box_is_checked(w) != 0;
        }
        if (auto w = sess.find("sc_arg_lines")) {
            editor.show_argument_lines = algui_check_box_is_checked(w) != 0;
        }
        if (auto w = sess.find("sc_arg_names")) {
            editor.show_argument_names = algui_check_box_is_checked(w) != 0;
        }
        if (auto w = sess.find("sc_param_expand_style")) {
            editor.param_expand_style = std::clamp(algui_combo_box_selected(w), 0, 1);
        }
        if (auto w = sess.find("sc_hover_tip_style")) {
            editor.hover_tip_style = std::clamp(algui_combo_box_selected(w), 0, 1);
        }
        if (auto w = sess.find("sc_auto_sig_help")) {
            editor.auto_signature_help = (algui_check_box_is_checked(w) != 0);
        }
        const std::string prev_scheme = app.editor_settings.color_scheme;
        SysCfgState::copy_colors(st->draft, editor);
        if (!st->scheme_touched && !st->colors_dirty) {
            editor.color_scheme = prev_scheme;
        }
        // 只有写入成功后，才把当前预览作为取消时的恢复点。
        std::string save_error;
        if (!core::save_ide_editor_settings(editor, &save_error)) {
            algui_tab_set_selected(sess.find("sc_tabs"), 3);
            alg_widget_set_text(st->hint, "编辑器设置未保存，请检查配置文件权限后重试。");
            log_out(app, ALG_CONSOLE_WARN, "保存编辑器设置失败：" + save_error);
            return false;
        }
        app.editor_settings = std::move(editor);
        if ((st->scheme_touched || st->colors_dirty) && app.light_theme != st->working_light) {
            app.light_theme = st->working_light;
            apply_ide_theme(app);
        }

        auto& g = app.general_settings;
        g.light_theme = app.light_theme;
        g.light_theme_explicit = true;
        if (auto w = sess.find("sc_boot_sub"))  g.entry_preference = (algui_radio_checked(w) != 0) ? 2u : 1u;
        if (auto w = sess.find("sc_autosave"))  g.auto_save_minutes = std::clamp(dialog_number_value(w), 0, 120);
        if (auto w = sess.find("sc_undo_kb"))   g.undo_memory_kb = std::clamp(dialog_number_value(w), 0, 65536);
        if (auto w = sess.find("sc_bak"))       g.save_backup = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_author"))    g.save_author_info = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_dbg_out")) {
            const char* raw = alg_widget_get_text(w);
            g.debug_output_file = raw ? raw : "";
        }

        if (sess.find("sc_ime_en") && algui_radio_checked(sess.find("sc_ime_en")) != 0) g.ime_mode = 2;
        else if (sess.find("sc_ime_double") && algui_radio_checked(sess.find("sc_ime_double")) != 0) g.ime_mode = 1;
        else g.ime_mode = 0;
        if (auto w = sess.find("sc_autoclose"))            g.auto_close_pairs = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_autocomplete"))         g.auto_complete = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_autoformat"))           g.auto_format = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_decl_defaults"))        g.decl_insert_with_defaults = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_precompile_prompt_var")) g.precompile_prompt_new_var = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_auto_infer_var"))       g.auto_infer_var_type = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_smart_var_silent"))     g.smart_var_auto_create_silent = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_smart_var_prefix"))     g.smart_var_prefix_routing = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_smart_var_strip"))      g.smart_var_strip_prefix = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_smart_var_global_pfx")) {
            const char* raw = alg_widget_get_text(w);
            g.smart_var_global_prefixes = raw ? raw : "";
        }
        if (auto w = sess.find("sc_smart_var_asm_pfx")) {
            const char* raw = alg_widget_get_text(w);
            g.smart_var_asm_prefixes = raw ? raw : "";
        }

        apply_code_editor_settings(app);
        st->preview.update(app, app.editor_settings, app.light_theme, false);
        refresh_font_summary(sess);

        if (auto w = sess.find("sc_snap_grid")) g.snap_to_grid = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_nonvisual_tray")) {
            g.nonvisual_component_tray = (algui_check_box_is_checked(w) != 0);
            if (app.view_menu && app.view_menu_tray_id >= 0) {
                algui_menu_set_item_check(app.view_menu, app.view_menu_tray_id, g.nonvisual_component_tray ? 1 : 0);
            }
        }
        if (auto w = sess.find("sc_grid_w"))    g.grid_width = std::clamp(dialog_number_value(w), 2, 64);
        if (auto w = sess.find("sc_grid_h"))    g.grid_height = std::clamp(dialog_number_value(w), 2, 64);
        if (auto chk_dg = sess.find("sc_design_grid")) {
            app.show_grid = algui_check_box_is_checked(chk_dg) != 0;
            g.show_design_grid = app.show_grid;
            if (app.fne_host.is_bridged() && app.fne_host.core_loaded()) {
                app.fne_host.set_grid_options(app.show_grid, g.grid_width, g.grid_height);
            }
            if (app.prop_grid) algui_prop_grid_set_value(app.prop_grid, 8, app.show_grid ? "真" : "假");
            sync_native_form(app);
        }
        if (auto w = sess.find("sc_target_arch")) {
            const int32_t sel_arch = algui_combo_box_selected(w);
            if (sel_arch >= 0 && sel_arch <= 5)
                g.target_arch = core::build_arch_key(static_cast<core::BuildArch>(sel_arch));
        }
        if (auto w = sess.find("sc_out_dir")) {
            const char* raw = alg_widget_get_text(w);
            g.default_output_dir = raw ? raw : "";
        }
        if (auto w = sess.find("sc_mod_dirs")) {
            const char* raw = alg_widget_get_text(w);
            g.module_dirs = core::split_ide_module_dirs(raw ? raw : "");
            g.module_dirs_explicit = true;
        }
        const bool prev_check_dead_loop = g.check_dead_loop;
        if (auto w = sess.find("sc_fast_array"))       g.fast_array_access = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_dll_stack"))        g.dll_stack_check = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_check_byref"))      g.check_byref = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_check_dead_loop"))  g.check_dead_loop = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_ask_deps"))         g.ask_write_deps = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_save_before_build")) g.save_before_build = (algui_check_box_is_checked(w) != 0);

        if (sess.find("sc_manifest_custom") && algui_radio_checked(sess.find("sc_manifest_custom")) != 0) {
            g.manifest_mode = 2;
        } else if (sess.find("sc_manifest_none") && algui_radio_checked(sess.find("sc_manifest_none")) != 0) {
            g.manifest_mode = 1;
        } else {
            g.manifest_mode = 0;
        }
        if (auto w = sess.find("sc_manifest_path")) {
            const char* raw = alg_widget_get_text(w);
            g.custom_manifest_path = raw ? raw : "";
        }
        if (auto w = sess.find("sc_noise_level")) {
            g.noise_level = std::clamp(dialog_number_value(w), 0, 10);
        }
        if (auto w = sess.find("sc_events_on_debug")) {
            g.run_build_actions_on_debug = (algui_check_box_is_checked(w) != 0);
        }
        if (auto w = sess.find("sc_hint_view")) {
            g.hint_view_mode = algui_combo_box_selected(w) == 1 ? 1 : 0;
        }
        const std::string prev_tree_icon_style = g.tree_icon_style;
        if (auto w = sess.find("sc_tree_icon_style")) {
            g.tree_icon_style = (algui_combo_box_selected(w) == 1) ? "phosphor" : "classic";
        }
        if (auto w = sess.find("sc_show_splash")) {
            g.show_splash_screen = (algui_check_box_is_checked(w) != 0);
        }
        if (auto w = sess.find("sc_show_start_win")) {
            g.show_start_window = (algui_check_box_is_checked(w) != 0);
        }
        g.pre_build_actions = st->pre_actions;
        g.post_build_actions = st->post_actions;
        g.build_actions_explicit = true;

        const bool saved_general = core::save_ide_general_settings(g, &save_error);
        if (prev_tree_icon_style != g.tree_icon_style) {
            rebuild_ide_icon_tables(app);
        }
        sync_auto_save_timer(app);
        sync_title_theme_switcher(app);
        refresh_welcome_winform_desc(app);
        sync_status_and_title(app);

        if (auto w = sess.find("sc_lib_dir")) {
            const char* raw_dir = alg_widget_get_text(w);
            const std::string entered_dir = raw_dir ? raw_dir : "";
            if (entered_dir != app.support_lib_settings.lib_dir) {
                std::string message;
                const bool changed = change_support_lib_directory(app, entered_dir, message);
                if (!message.empty()) {
                    log_out(app, changed ? ALG_CONSOLE_INFO : ALG_CONSOLE_WARN, message);
                }
            }
        }

        if (!saved_general) {
            algui_tab_set_selected(sess.find("sc_tabs"), 3);
            alg_widget_set_text(st->hint, "编辑器设置已保存，常规设置未能写入。请检查文件权限后重试。");
            log_out(app, ALG_CONSOLE_WARN, "保存系统配置失败：" + save_error);
            return false;
        }
        alg_widget_set_text(st->hint, "配置已保存。");
        apply_hint_view_mode(app, g.hint_view_mode == 1, /*persist=*/false);
        if (prev_check_dead_loop != g.check_dead_loop) {
            revalidate_all_code_tabs(app);
        }
        log_out(app, ALG_CONSOLE_INFO, "已保存系统配置。");
        return true;
    };

    return open_json_dialog(
        app.engine, app.window, "sys_config", "系统配置", 672, 646, false,
        [&app, st, init_idx, refresh_font_summary, populate_general_widgets, sync_manifest_input_state, rebuild_action_list, edit_action_at](DialogSession& sess) {
            st->dlg_win = sess.win;
            sess.cleanup = [st] {
                if (st->alive) *st->alive = false;
                st->cancel_path_timer();
                st->preview.close(*st->app);
                st->pre_model.unbind();
                st->post_model.unbind();
                delete st;
            };

            // 绑定「编译事件」前/后动作有序列表（启用复选框 + 序号 + 名称 + 命令行 + 失败策略 + 双击编辑）
            alg_list_column ev_cols[5]{
                {"启用",   42.0f, 38.0f, ALG_ALIGN_CENTER, 0,                      ALG_LIST_CELL_CHECKBOX},
                {"#",      28.0f, 26.0f, ALG_ALIGN_CENTER, 0,                      ALG_LIST_CELL_TEXT},
                {"名称",  204.0f, 96.0f, ALG_ALIGN_LEFT,   ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                {"命令行",  0.0f, 180.0f, ALG_ALIGN_LEFT,  ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                {"失败",   48.0f, 44.0f, ALG_ALIGN_CENTER, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
            };
            st->pre_model.on_changed = [st] {
                for (size_t i = 0; i < st->pre_actions.size() && i < st->pre_model.all_items.size(); ++i) {
                    st->pre_actions[i].enabled = st->pre_model.all_items[i].checked;
                }
            };
            st->post_model.on_changed = [st] {
                for (size_t i = 0; i < st->post_actions.size() && i < st->post_model.all_items.size(); ++i) {
                    st->post_actions[i].enabled = st->post_model.all_items[i].checked;
                }
            };
            if (alg_widget pre_lv = sess.find("sc_pre_list")) {
                st->pre_model.bind(pre_lv, ev_cols, 5);
                algui_list_view_on_activate(
                    pre_lv,
                    [](alg_widget, int32_t row, void* u) {
                        auto* s = static_cast<SysCfgState*>(u);
                        if (!s || !s->app || row < 0 || row >= static_cast<int32_t>(s->pre_actions.size())) return;
                        const core::IdeBuildAction cur = s->pre_actions[static_cast<size_t>(row)];
                        std::shared_ptr<bool> alive = s->alive;
                        open_build_action_edit_dialog(
                            *s->app, false, cur,
                            [s, alive, row](const core::IdeBuildAction& updated) {
                                if (!alive || !*alive) return;
                                if (row >= 0 && row < static_cast<int32_t>(s->pre_actions.size())) {
                                    s->pre_actions[static_cast<size_t>(row)] = updated;
                                    s->pre_model.all_items[static_cast<size_t>(row)].checked = updated.enabled;
                                    s->pre_model.all_items[static_cast<size_t>(row)].col2 =
                                        updated.name.empty() ? "(未命名动作)" : updated.name;
                                    s->pre_model.all_items[static_cast<size_t>(row)].col3 = updated.command;
                                    s->pre_model.all_items[static_cast<size_t>(row)].col4 =
                                        core::build_action_ignores_failure(updated) ? "忽略" : "中止";
                                    if (s->pre_model.list) algui_list_view_notify(s->pre_model.list, row, 1);
                                }
                            },
                            true, nullptr, s->dlg_win);
                    },
                    st);
            }
            if (alg_widget post_lv = sess.find("sc_post_list")) {
                st->post_model.bind(post_lv, ev_cols, 5);
                algui_list_view_on_activate(
                    post_lv,
                    [](alg_widget, int32_t row, void* u) {
                        auto* s = static_cast<SysCfgState*>(u);
                        if (!s || !s->app || row < 0 || row >= static_cast<int32_t>(s->post_actions.size())) return;
                        const core::IdeBuildAction cur = s->post_actions[static_cast<size_t>(row)];
                        std::shared_ptr<bool> alive = s->alive;
                        open_build_action_edit_dialog(
                            *s->app, true, cur,
                            [s, alive, row](const core::IdeBuildAction& updated) {
                                if (!alive || !*alive) return;
                                if (row >= 0 && row < static_cast<int32_t>(s->post_actions.size())) {
                                    s->post_actions[static_cast<size_t>(row)] = updated;
                                    s->post_model.all_items[static_cast<size_t>(row)].checked = updated.enabled;
                                    s->post_model.all_items[static_cast<size_t>(row)].col2 =
                                        updated.name.empty() ? "(未命名动作)" : updated.name;
                                    s->post_model.all_items[static_cast<size_t>(row)].col3 = updated.command;
                                    s->post_model.all_items[static_cast<size_t>(row)].col4 =
                                        core::build_action_ignores_failure(updated) ? "忽略" : "中止";
                                    if (s->post_model.list) algui_list_view_notify(s->post_model.list, row, 1);
                                }
                            },
                            true, nullptr, s->dlg_win);
                    },
                    st);
            }
            (void)rebuild_action_list;
            (void)edit_action_at;

            refresh_font_summary(sess);
            populate_general_widgets(sess);
            auto* sp_manifest = &sess;
            auto on_manifest_radio = [](alg_widget, int32_t, void* u) {
                auto* s = static_cast<DialogSession*>(u);
                if (!s) return;
                alg_widget r_custom = s->find("sc_manifest_custom");
                const bool is_custom = r_custom && (algui_radio_checked(r_custom) != 0);
                if (auto ed = s->find("sc_manifest_path")) alg_widget_set_enabled(ed, is_custom ? 1 : 0);
                if (auto btn = s->find("sc_manifest_browse")) alg_widget_set_enabled(btn, is_custom ? 1 : 0);
            };
            for (const char* rid : {"sc_manifest_default", "sc_manifest_none", "sc_manifest_custom"}) {
                if (auto r = sess.find(rid)) algui_radio_on_change(r, on_manifest_radio, sp_manifest);
            }
            (void)sync_manifest_input_state;

            // 视觉交互风格预设 <-> 参数展开 / 悬停提示 / 自动签名提示 双向联动（不含左侧程序树图标）
            struct VisualSync {
                DialogSession* sess = nullptr;
                bool busy = false;
            };
            auto vsync = std::make_shared<VisualSync>();
            vsync->sess = &sess;
            auto sync_visual_preset_label = [](VisualSync* v) {
                if (!v || !v->sess || v->busy) return;
                v->busy = true;
                core::IdeEditorSettings probe;
                if (auto w = v->sess->find("sc_param_expand_style")) probe.param_expand_style = std::clamp(algui_combo_box_selected(w), 0, 1);
                if (auto w = v->sess->find("sc_hover_tip_style")) probe.hover_tip_style = std::clamp(algui_combo_box_selected(w), 0, 1);
                if (auto w = v->sess->find("sc_auto_sig_help")) probe.auto_signature_help = algui_check_box_is_checked(w) != 0;
                if (auto w = v->sess->find("sc_visual_style")) algui_combo_box_set_selected(w, probe.visual_interaction_preset());
                v->busy = false;
            };
            if (auto w = sess.find("sc_visual_style")) {
                algui_combo_box_on_change(w, [](alg_widget, int32_t idx, void* u) {
                    auto* v = static_cast<VisualSync*>(u);
                    if (!v || !v->sess || v->busy || (idx != 0 && idx != 1)) return;
                    v->busy = true;
                    core::IdeEditorSettings probe;
                    probe.apply_visual_interaction_preset(idx);
                    if (auto p = v->sess->find("sc_param_expand_style")) algui_combo_box_set_selected(p, probe.param_expand_style);
                    if (auto h = v->sess->find("sc_hover_tip_style")) algui_combo_box_set_selected(h, probe.hover_tip_style);
                    if (auto s = v->sess->find("sc_auto_sig_help")) algui_check_box_set_checked(s, probe.auto_signature_help ? 1 : 0);
                    v->busy = false;
                }, vsync.get());
            }
            if (auto w = sess.find("sc_param_expand_style")) {
                algui_combo_box_on_change(w, [](alg_widget, int32_t, void* u) {
                    auto* v = static_cast<VisualSync*>(u);
                    if (!v || !v->sess || v->busy) return;
                    v->busy = true;
                    core::IdeEditorSettings probe;
                    if (auto p = v->sess->find("sc_param_expand_style")) probe.param_expand_style = std::clamp(algui_combo_box_selected(p), 0, 1);
                    if (auto h = v->sess->find("sc_hover_tip_style")) probe.hover_tip_style = std::clamp(algui_combo_box_selected(h), 0, 1);
                    if (auto s = v->sess->find("sc_auto_sig_help")) probe.auto_signature_help = algui_check_box_is_checked(s) != 0;
                    if (auto vs = v->sess->find("sc_visual_style")) algui_combo_box_set_selected(vs, probe.visual_interaction_preset());
                    v->busy = false;
                }, vsync.get());
            }
            if (auto w = sess.find("sc_hover_tip_style")) {
                algui_combo_box_on_change(w, [](alg_widget, int32_t, void* u) {
                    auto* v = static_cast<VisualSync*>(u);
                    if (!v || !v->sess || v->busy) return;
                    v->busy = true;
                    core::IdeEditorSettings probe;
                    if (auto p = v->sess->find("sc_param_expand_style")) probe.param_expand_style = std::clamp(algui_combo_box_selected(p), 0, 1);
                    if (auto h = v->sess->find("sc_hover_tip_style")) probe.hover_tip_style = std::clamp(algui_combo_box_selected(h), 0, 1);
                    if (auto s = v->sess->find("sc_auto_sig_help")) probe.auto_signature_help = algui_check_box_is_checked(s) != 0;
                    if (auto vs = v->sess->find("sc_visual_style")) algui_combo_box_set_selected(vs, probe.visual_interaction_preset());
                    v->busy = false;
                }, vsync.get());
            }
            if (auto w = sess.find("sc_auto_sig_help")) {
                alg_widget_on_click(w, [](alg_widget, void* u) {
                    auto* v = static_cast<VisualSync*>(u);
                    if (!v || !v->sess || v->busy) return;
                    v->busy = true;
                    core::IdeEditorSettings probe;
                    if (auto p = v->sess->find("sc_param_expand_style")) probe.param_expand_style = std::clamp(algui_combo_box_selected(p), 0, 1);
                    if (auto h = v->sess->find("sc_hover_tip_style")) probe.hover_tip_style = std::clamp(algui_combo_box_selected(h), 0, 1);
                    if (auto s = v->sess->find("sc_auto_sig_help")) probe.auto_signature_help = algui_check_box_is_checked(s) != 0;
                    if (auto vs = v->sess->find("sc_visual_style")) algui_combo_box_set_selected(vs, probe.visual_interaction_preset());
                    v->busy = false;
                }, vsync.get());
            }
            (void)sync_visual_preset_label;
            auto prev_cleanup_vs = std::move(sess.cleanup);
            sess.cleanup = [prev_cleanup_vs = std::move(prev_cleanup_vs), vsync]() mutable {
                if (vsync) vsync->sess = nullptr;
                if (prev_cleanup_vs) prev_cleanup_vs();
            };

            st->cmb_scheme = sess.find("sc_scheme");
            st->cmb_syntax_scheme = sess.find("sc_syntax_scheme");
            st->image_path = sess.find("sc_image_path");
            st->image_mode = sess.find("sc_image_mode");
            st->image_opacity = sess.find("sc_image_opacity");
            st->rename_btn = sess.find("sc_rename");
            st->delete_btn = sess.find("sc_delete");
            st->hint = sess.find("sc_color_hint");
            st->opacity_slider = sess.find("sc_image_slider");
            const auto accent = app.light_theme ? alg_color{99, 82, 220, 255} : alg_color{156, 143, 250, 255};
            alg_widget_set_style_color_all(st->opacity_slider, ALG_STYLE_BACKGROUND,
                app.light_theme ? alg_color{212, 212, 224, 255} : alg_color{76, 76, 84, 255});
            alg_widget_set_style_color_all(st->opacity_slider, ALGUI_STYLE_PROGRESS_COLOR, accent);
            alg_widget_set_style_color_all(st->opacity_slider, ALGUI_STYLE_THUMB_COLOR, accent);
            alg_widget_set_style_number(st->opacity_slider, ALGUI_STYLE_THUMB_SIZE, 14, ALG_STYLE_ANY_STATE);
            alg_widget_set_style_number(st->opacity_slider, ALGUI_STYLE_TRACK_THICKNESS, 4, ALG_STYLE_ANY_STATE);
            st->rebuild_labels();
            set_working_scheme(st, init_idx, false);
            algui_number_box_on_change(st->image_opacity, [](alg_widget, int32_t value, void* u) {
                static_cast<SysCfgState*>(u)->change_opacity(value);
            }, st);
            algui_slider_on_change(st->opacity_slider, [](alg_widget, float value, void* u) {
                static_cast<SysCfgState*>(u)->change_opacity(static_cast<int>(value + 0.5f));
            }, st);
            algui_combo_box_on_change(st->image_mode, [](alg_widget, int32_t mode, void* u) {
                auto* s = static_cast<SysCfgState*>(u);
                if (s->syncing || mode < 0) return;
                s->backdrop().mode = mode;
                s->colors_dirty = true;
                s->preview.update(*s->app, s->draft, s->working_light, false);
            }, st);
            algui_edit_box_on_change(st->image_path, [](alg_widget, void* u) {
                auto* s = static_cast<SysCfgState*>(u);
                if (s->syncing) return;
                // 手输路径时等输入停顿后再读盘。文件选择和清除操作直接刷新。
                s->cancel_path_timer();
                s->path_timer = alg_timer_start(s->app->engine, 220, 0, [](alg_engine, alg_timer id, void* arg) {
                    auto* state = static_cast<SysCfgState*>(arg);
                    if (state->path_timer != id) return;
                    state->path_timer = 0;
                    state->preview_path();
                }, s);
                if (!s->path_timer) s->preview_path();
            }, st);
            for (auto combo : {st->cmb_scheme, st->cmb_syntax_scheme}) {
                if (!combo) continue;
                algui_combo_box_on_change(combo, [](alg_widget, int32_t idx, void* u) {
                    auto* s = static_cast<SysCfgState*>(u);
                    if (s->syncing || idx == s->index || idx < 0) return;
                    if (!s->validate_colors()) {
                        s->syncing = true;
                        for (auto box : {s->cmb_scheme, s->cmb_syntax_scheme})
                            algui_combo_box_set_selected(box, s->index);
                        s->syncing = false;
                        return;
                    }
                    s->flush_backdrop();
                    set_working_scheme(s, idx, true);
                }, st);
            }

            if (alg_widget grid = sess.find("sc_color_grid")) {
                const bool lt = active_light_theme();
                const alg_color ink    = lt ? alg_color{30, 30, 36, 255}    : alg_color{228, 228, 228, 255};
                const alg_color inp_bg = lt ? alg_color{255, 255, 255, 255} : alg_color{43, 43, 46, 255};
                const alg_color inp_bd = lt ? alg_color{196, 196, 208, 255} : alg_color{74, 74, 80, 255};
                const alg_color bd_foc = lt ? alg_color{99, 82, 220, 255}   : alg_color{124, 110, 236, 255};
                const alg_color caret  = lt ? alg_color{83, 66, 204, 255}   : alg_color{160, 148, 245, 255};
                const alg_rect zr{0, 0, 0, 0};

                auto on_picker_color = [](alg_widget, alg_color c, void* u) {
                    auto* b = static_cast<ColorItemBinding*>(u);
                    if (!b || !b->owner || b->owner->syncing) return;
                    SysCfgState* s = b->owner;
                    const int i = b->index;
                    // 选区色默认保持半透明，避免取色板选色后实体色块遮挡代码文字
                    if (kColorFields[i].member == &core::IdeCodeColorScheme::selection && c.a == 255) {
                        c.a = s->working_light ? 160u : 185u;
                    }
                    const std::string hex = core::format_ide_hex_color(c.r, c.g, c.b, c.a);
                    s->change_color(i, hex);
                    s->syncing = true;
                    if (s->hex_edits[i]) alg_widget_set_text(s->hex_edits[i], hex.c_str());
                    s->syncing = false;
                };

                for (int row_i = 0; row_i * 3 < kFieldCount; ++row_i) {
                    auto row_w = algui::row(algui::Ui(grid)).gap(12.0f);
                    algui::layout_item(row_w.handle()).height(26.0f);
                    for (int col_i = 0; col_i < 3; ++col_i) {
                        const int idx = row_i * 3 + col_i;
                        if (idx >= kFieldCount) {
                            auto pad = algui::row(algui::Ui(row_w.handle()));
                            algui::layout_item(pad.handle()).flex_grow(1.0f).height(24.0f);
                            continue;
                        }
                        auto cell = algui::row(algui::Ui(row_w.handle())).gap(5.0f);
                        algui::layout_item(cell.handle()).flex_grow(1.0f).height(24.0f);

                        alg_widget lbl = alg_label_create(cell.handle(), &zr, kColorFields[idx].label);
                        alg_widget_set_font_size(lbl, 12.0f);
                        alg_widget_set_style_color_all(lbl, ALG_STYLE_TEXT_COLOR, ink);
                        algui::layout_item(lbl).width(54.0f).height(24.0f);

                        alg_widget pk = algui_color_picker_create(cell.handle(), &zr);
                        alg_widget_set_style_color_all(pk, ALGUI_STYLE_COLORPICK_BORDER, inp_bd);
                        alg_widget_set_style_number(pk, ALGUI_STYLE_COLORPICK_INSET, 2.0f, ALG_STYLE_ANY_STATE);
                        algui::layout_item(pk).width(32.0f).height(24.0f);
                        algui_color_picker_on_change(pk, on_picker_color, &st->bindings[idx]);
                        algui_color_picker_on_commit(pk, on_picker_color, &st->bindings[idx]);
                        st->pickers[idx] = pk;

                        alg_widget ed = alg_widget_create_ex(cell.handle(), ALGUI_CLASS_EDIT_BOX, &zr);
                        alg_widget_set_font_size(ed, 12.0f);
                        alg_widget_set_style_color_all(ed, ALG_STYLE_BACKGROUND, inp_bg);
                        alg_widget_set_style_color_all(ed, ALG_STYLE_TEXT_COLOR, ink);
                        alg_widget_set_style_color_all(ed, ALG_STYLE_BORDER_COLOR, inp_bd);
                        alg_widget_set_style_color(ed, ALG_STYLE_BORDER_COLOR, bd_foc, ALG_STATE_FOCUSED);
                        alg_widget_set_style_color_all(ed, ALGUI_STYLE_CARET_COLOR, caret);
                        alg_widget_set_style_number(ed, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
                        alg_widget_set_style_number(ed, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
                        algui::layout_item(ed).flex_grow(1.0f).height(24.0f);
                        algui_edit_box_on_change(ed, [](alg_widget w, void* u) {
                            auto* b = static_cast<ColorItemBinding*>(u);
                            if (!b || !b->owner || b->owner->syncing) return;
                            SysCfgState* s = b->owner;
                            const int i = b->index;
                            const char* raw = alg_widget_get_text(w);
                            uint8_t r = 0, g = 0, bch = 0, a = 255;
                            if (!raw || !core::parse_ide_hex_color(raw, r, g, bch, a)) return;
                            const std::string hex = core::format_ide_hex_color(r, g, bch, a);
                            s->change_color(i, hex);
                            s->syncing = true;
                            if (s->pickers[i]) algui_color_picker_set_color(s->pickers[i], {r, g, bch, a});
                            s->syncing = false;
                        }, &st->bindings[idx]);
                        st->hex_edits[idx] = ed;
                    }
                }
                refresh_color_widgets(st);
                algui_layout_apply(alg_window_root(sess.win));
            }
        },
        [&app, st, apply_settings, refresh_font_summary, populate_general_widgets, rebuild_action_list, edit_action_at](DialogSession& sess, const char* cmd, const char*) {
            auto handle_action_list_cmd = [&](bool is_post, const char* op) {
                auto& vec = is_post ? st->post_actions : st->pre_actions;
                auto& mdl = is_post ? st->post_model : st->pre_model;
                const int32_t sel = mdl.list ? algui_list_view_selected(mdl.list) : -1;
                if (std::strcmp(op, "add") == 0) {
                    core::IdeBuildAction blank;
                    blank.enabled = true;
                    std::shared_ptr<bool> alive = st->alive;
                    open_build_action_edit_dialog(
                        app, is_post, blank,
                        [st, alive, is_post, rebuild_action_list](const core::IdeBuildAction& added) {
                            if (!alive || !*alive) return;
                            auto& dst = is_post ? st->post_actions : st->pre_actions;
                            auto& dmdl = is_post ? st->post_model : st->pre_model;
                            dst.push_back(added);
                            rebuild_action_list(dst, dmdl, static_cast<int32_t>(dst.size()) - 1);
                        },
                        true, nullptr, sess.win);
                } else if (std::strcmp(op, "edit") == 0) {
                    if (sel >= 0 && sel < static_cast<int32_t>(vec.size())) {
                        edit_action_at(st, is_post, sel);
                    }
                } else if (std::strcmp(op, "del") == 0) {
                    if (sel >= 0 && sel < static_cast<int32_t>(vec.size())) {
                        vec.erase(vec.begin() + sel);
                        rebuild_action_list(vec, mdl, std::min(sel, static_cast<int32_t>(vec.size()) - 1));
                    }
                } else if (std::strcmp(op, "up") == 0) {
                    if (sel > 0 && sel < static_cast<int32_t>(vec.size())) {
                        std::swap(vec[static_cast<size_t>(sel)], vec[static_cast<size_t>(sel - 1)]);
                        rebuild_action_list(vec, mdl, sel - 1);
                    }
                } else if (std::strcmp(op, "down") == 0) {
                    if (sel >= 0 && sel + 1 < static_cast<int32_t>(vec.size())) {
                        std::swap(vec[static_cast<size_t>(sel)], vec[static_cast<size_t>(sel + 1)]);
                        rebuild_action_list(vec, mdl, sel + 1);
                    }
                }
            };

            if (std::strcmp(cmd, "ok") == 0) {
                if (apply_settings(sess)) sess.request_close();
            } else if (std::strcmp(cmd, "apply") == 0) {
                apply_settings(sess);
            } else if (std::strcmp(cmd, "pre_add") == 0) {
                handle_action_list_cmd(false, "add");
            } else if (std::strcmp(cmd, "pre_edit") == 0) {
                handle_action_list_cmd(false, "edit");
            } else if (std::strcmp(cmd, "pre_del") == 0) {
                handle_action_list_cmd(false, "del");
            } else if (std::strcmp(cmd, "pre_up") == 0) {
                handle_action_list_cmd(false, "up");
            } else if (std::strcmp(cmd, "pre_down") == 0) {
                handle_action_list_cmd(false, "down");
            } else if (std::strcmp(cmd, "post_add") == 0) {
                handle_action_list_cmd(true, "add");
            } else if (std::strcmp(cmd, "post_edit") == 0) {
                handle_action_list_cmd(true, "edit");
            } else if (std::strcmp(cmd, "post_del") == 0) {
                handle_action_list_cmd(true, "del");
            } else if (std::strcmp(cmd, "post_up") == 0) {
                handle_action_list_cmd(true, "up");
            } else if (std::strcmp(cmd, "post_down") == 0) {
                handle_action_list_cmd(true, "down");
            } else if (std::strcmp(cmd, "pick_code_font") == 0) {
                DialogSession* sp = &sess;
                open_ide_font_dialog(app, true, [sp, refresh_font_summary]() {
                    refresh_font_summary(*sp);
                }, sess.win);
            } else if (std::strcmp(cmd, "open_hint_table") == 0) {
                open_hint_table_settings_dialog(app, true, sess.win);
            } else if (std::strcmp(cmd, "import_scheme") == 0 || std::strcmp(cmd, "export_scheme") == 0) {
                if (!st->validate_colors()) return;
                st->flush_backdrop();
                const bool importing = std::strcmp(cmd, "import_scheme") == 0;
                open_ide_file_dialog(app, importing ? ALGUI_FILE_DLG_OPEN : ALGUI_FILE_DLG_SAVE,
                    importing ? "导入配色方案" : "导出当前配色方案", "易镜配色方案 (*.json)|*.json",
                    [st, alive = st->alive, importing](const std::string& path) {
                        if (!*alive) return;
                        if (importing) {
                            auto profile = core::import_code_theme(path, st->labels);
                            if (!profile) {
                                alg_widget_set_text(st->hint, profile.error().c_str());
                                return;
                            }
                            st->draft.profiles.push_back(std::move(*profile));
                            st->colors_dirty = true;
                            st->rebuild_labels();
                            set_working_scheme(st, static_cast<int>(st->labels.size()) - 1, true);
                            alg_widget_set_text(st->hint, "已导入并选中新方案，点击“应用”或“确定”保存，取消可放弃导入。");
                        } else {
                            auto result = core::export_code_theme(path, st->snapshot(st->labels[st->index]));
                            alg_widget_set_text(st->hint, result ? "已导出 JSON，不含图片或本机路径。" : result.error().c_str());
                        }
                    }, true, sess.win, nullptr, "json");
            } else if (std::strcmp(cmd, "save_scheme") == 0 || std::strcmp(cmd, "rename_scheme") == 0) {
                const bool rename = std::strcmp(cmd, "rename_scheme") == 0;
                if ((rename && !st->profile()) || !st->validate_colors()) return;
                st->flush_backdrop();
                open_ide_text_input_dialog(app, rename ? "重命名配色方案" : "保存配色方案",
                    rename ? "方案名称" : "新方案名称（保存在本机）", rename ? st->profile()->name : "",
                    [st, alive = st->alive, rename](const std::string& input) {
                        if (!*alive) return;
                        const auto start = input.find_first_not_of(" \t\r\n");
                        if (start == std::string::npos) {
                            alg_widget_set_text(st->hint, "请输入方案名称。");
                            return;
                        }
                        const auto name = input.substr(start, input.find_last_not_of(" \t\r\n") - start + 1);
                        if (rename && st->profile()->name == name) return;
                        if (std::find(st->labels.begin(), st->labels.end(), name) != st->labels.end()) {
                            alg_widget_set_text(st->hint, "已有同名方案，请换一个名称。");
                            return;
                        }
                        int idx = st->index;
                        if (rename) {
                            st->profile()->name = name;
                            st->colors_dirty = true;
                        } else {
                            if (!st->save_new_scheme(name)) return;
                            idx = static_cast<int>(st->labels.size());
                        }
                        st->rebuild_labels();
                        set_working_scheme(st, idx, true);
                        if (!rename) alg_widget_set_text(st->hint, "方案已保存并启用，右上角多主题切换条已更新。");
                    }, true, sess.win);
            } else if (std::strcmp(cmd, "delete_scheme") == 0) {
                if (!st->profile()) return;
                const auto base = st->profile()->base;
                st->draft.profiles.erase(st->draft.profiles.begin() + (st->index - kBuiltins));
                st->draft.color_scheme = base;
                st->colors_dirty = true;
                st->rebuild_labels();
                set_working_scheme(st, scheme_index_of(st->draft, st->working_light), true);
                alg_widget_set_text(st->hint, "点击“应用”或“确定”保存删除操作，取消可放弃更改。");
            } else if (std::strcmp(cmd, "browse_image") == 0) {
                open_ide_file_dialog(app, ALGUI_FILE_DLG_OPEN, "选择代码背景图片",
                    "图片文件 (含GIF动图)|*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.webp;*.svg|所有文件|*.*",
                    [st, alive = st->alive](const std::string& path) {
                        if (!*alive) return;
                        alg_widget_set_text(st->image_path, path.c_str());
                        st->preview_path();
                    }, true, sess.win);
            } else if (std::strcmp(cmd, "clear_image") == 0) {
                alg_widget_set_text(st->image_path, "");
                st->preview_path();
            } else if (std::strcmp(cmd, "reset_colors") == 0) {
                st->colors() = {};
                st->colors_dirty = true;
                refresh_color_widgets(st);
                st->preview.update(app, st->draft, st->working_light);
                alg_widget_set_text(st->hint, "正在预览默认颜色，点击“应用”或“确定”保存。");
            } else if (std::strcmp(cmd, "reset_defaults") == 0) {
                // 系统恢复默认值时，配色仍留在草稿中，直到用户明确应用。
                core::IdeEditorSettings defaults;
                SysCfgState::copy_colors(app.editor_settings, defaults);
                app.editor_settings = std::move(defaults);
                const std::string prev_icon_style = app.general_settings.tree_icon_style;
                app.general_settings = core::IdeGeneralSettings{};
                app.general_settings.light_theme = app.light_theme;
                app.general_settings.light_theme_explicit = true;
                app.general_settings.onboarding_done = true;
                app.general_settings.noise_level = 0;
                app.general_settings.module_dirs_explicit = true;
                app.general_settings.build_actions_explicit = true;
                app.show_grid = app.general_settings.show_design_grid;
                st->draft = {};
                st->draft.profiles = app.editor_settings.profiles;
                st->rebuild_labels();
                st->scheme_touched = false;
                st->colors_dirty = false;
                apply_code_editor_settings(app);
                set_working_scheme(st, app.light_theme ? 1 : 0, false);
                (void)core::save_ide_editor_settings(app.editor_settings);
                (void)core::save_ide_general_settings(app.general_settings);
                if (prev_icon_style != app.general_settings.tree_icon_style) {
                    rebuild_ide_icon_tables(app);
                }
                sync_auto_save_timer(app);
                sync_title_theme_switcher(app);
                refresh_welcome_winform_desc(app);
                if (app.fne_host.is_bridged() && app.fne_host.core_loaded()) {
                    app.fne_host.set_grid_options(app.show_grid, app.general_settings.grid_width,
                                                  app.general_settings.grid_height);
                }
                sync_native_form(app);
                refresh_font_summary(sess);
                populate_general_widgets(sess);
                sync_status_and_title(app);
                log_out(app, ALG_CONSOLE_INFO, "系统配置已恢复默认值，默认配色将在点击“应用”或“确定”后保存。");
            } else if (std::strcmp(cmd, "browse_dbg_out") == 0) {
                alg_widget target = sess.find("sc_dbg_out");
                open_ide_file_dialog(
                    app, ALGUI_FILE_DLG_SAVE, "选择调试输出文件名", "可执行文件 (*.exe)|*.exe|所有文件|*.*",
                    [target](const std::string& p) {
                        if (target) alg_widget_set_text(target, p.c_str());
                    },
                    true, sess.win);
            } else if (std::strcmp(cmd, "browse_out_dir") == 0) {
                alg_widget target = sess.find("sc_out_dir");
                open_ide_file_dialog(
                    app, ALGUI_FILE_DLG_FOLDER, "选择默认编译输出目录", nullptr,
                    [target](const std::string& p) {
                        if (target) alg_widget_set_text(target, p.c_str());
                    },
                    true, sess.win);
            } else if (std::strcmp(cmd, "browse_mod_dir") == 0) {
                alg_widget target = sess.find("sc_mod_dirs");
                open_ide_file_dialog(
                    app, ALGUI_FILE_DLG_FOLDER, "添加模块搜索目录", nullptr,
                    [target](const std::string& p) {
                        if (!target || p.empty()) return;
                        const char* cur = alg_widget_get_text(target);
                        auto dirs = core::split_ide_module_dirs(cur ? cur : "");
                        if (std::find(dirs.begin(), dirs.end(), p) == dirs.end()) dirs.push_back(p);
                        const std::string joined = core::join_ide_module_dirs(dirs);
                        alg_widget_set_text(target, joined.c_str());
                    },
                    true, sess.win);
            } else if (std::strcmp(cmd, "browse_manifest") == 0) {
                alg_widget target = sess.find("sc_manifest_path");
                alg_widget r_def = sess.find("sc_manifest_default");
                alg_widget r_none = sess.find("sc_manifest_none");
                alg_widget r_cust = sess.find("sc_manifest_custom");
                alg_widget btn_br = sess.find("sc_manifest_browse");
                open_ide_file_dialog(
                    app, ALGUI_FILE_DLG_OPEN, "选择自定义外部清单文件", "清单文件 (*.manifest;*.xml)|*.manifest;*.xml|所有文件|*.*",
                    [target, r_def, r_none, r_cust, btn_br](const std::string& p) {
                        if (target) {
                            alg_widget_set_enabled(target, 1);
                            alg_widget_set_text(target, p.c_str());
                        }
                        if (btn_br) alg_widget_set_enabled(btn_br, 1);
                        if (r_def) algui_radio_set_checked(r_def, 0);
                        if (r_none) algui_radio_set_checked(r_none, 0);
                        if (r_cust) algui_radio_set_checked(r_cust, 1);
                    },
                    true, sess.win);
            } else if (std::strcmp(cmd, "edit_phrases") == 0) {
                open_phrase_editor_dialog(app, true, nullptr, sess.win);
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// 首次启动视觉与交互风格向导（类 VS 引导：外观主题 + 传统/现代参数展开与悬停风格，支持实时预览与确认时统一保存）
std::unique_ptr<DialogSession> open_first_run_setup_dialog(
    IdeApp& app, bool show, bool* out_zero_diag) {
    struct State {
        IdeApp* app = nullptr;
        DialogSession* sess = nullptr;
        bool orig_light = false;
        bool working_light = false;
        bool committed = false;
        bool persist_to_disk = false;
        bool busy = false;
    };
    auto st = std::make_shared<State>();
    st->app = &app;
    st->orig_light = app.light_theme;
    st->working_light = app.light_theme;
    st->persist_to_disk = show || !ec::platform::env_get("EASYCORE_CONFIG").empty();

    auto sync_preset_radios = [](State* s) {
        if (!s || !s->sess || s->busy) return;
        s->busy = true;
        core::IdeEditorSettings probe;
        if (auto p = s->sess->find("fr_param_expand")) probe.param_expand_style = std::clamp(algui_combo_box_selected(p), 0, 1);
        if (auto h = s->sess->find("fr_hover_style")) probe.hover_tip_style = std::clamp(algui_combo_box_selected(h), 0, 1);
        if (auto a = s->sess->find("fr_auto_sig")) probe.auto_signature_help = algui_check_box_is_checked(a) != 0;
        const int preset = probe.visual_interaction_preset();
        if (auto rc = s->sess->find("fr_style_classic")) algui_radio_set_checked(rc, preset == 0 ? 1 : 0);
        if (auto rm = s->sess->find("fr_style_modern")) algui_radio_set_checked(rm, preset == 1 ? 1 : 0);
        s->busy = false;
    };

    return open_json_dialog(
        app.engine, app.window, "first_run_setup", "欢迎使用易镜 — 选择外观与交互风格", 560, 446, false,
        [st, sync_preset_radios](DialogSession& sess) {
            st->sess = &sess;
            auto& a = *st->app;
            const auto& es = a.editor_settings;
            if (auto r = sess.find("fr_theme_dark")) {
                algui_radio_set_group(r, 200);
                algui_radio_set_checked(r, !st->working_light ? 1 : 0);
                algui_radio_on_change(r, [](alg_widget, int32_t checked, void* u) {
                    auto* s = static_cast<State*>(u);
                    if (!s || !checked || s->busy) return;
                    s->working_light = false;
                    if (s->app->light_theme) {
                        s->app->light_theme = false;
                        apply_ide_theme(*s->app);
                    }
                }, st.get());
            }
            if (auto r = sess.find("fr_theme_light")) {
                algui_radio_set_group(r, 200);
                algui_radio_set_checked(r, st->working_light ? 1 : 0);
                algui_radio_on_change(r, [](alg_widget, int32_t checked, void* u) {
                    auto* s = static_cast<State*>(u);
                    if (!s || !checked || s->busy) return;
                    s->working_light = true;
                    if (!s->app->light_theme) {
                        s->app->light_theme = true;
                        apply_ide_theme(*s->app);
                    }
                }, st.get());
            }
            if (auto p = sess.find("fr_param_expand")) {
                algui_combo_box_set_selected(p, std::clamp(es.param_expand_style, 0, 1));
                algui_combo_box_on_change(p, [](alg_widget, int32_t, void* u) {
                    auto* s = static_cast<State*>(u);
                    if (!s || !s->sess || s->busy) return;
                    s->busy = true;
                    core::IdeEditorSettings probe;
                    if (auto w = s->sess->find("fr_param_expand")) probe.param_expand_style = std::clamp(algui_combo_box_selected(w), 0, 1);
                    if (auto w = s->sess->find("fr_hover_style")) probe.hover_tip_style = std::clamp(algui_combo_box_selected(w), 0, 1);
                    if (auto w = s->sess->find("fr_auto_sig")) probe.auto_signature_help = algui_check_box_is_checked(w) != 0;
                    const int preset = probe.visual_interaction_preset();
                    if (auto rc = s->sess->find("fr_style_classic")) algui_radio_set_checked(rc, preset == 0 ? 1 : 0);
                    if (auto rm = s->sess->find("fr_style_modern")) algui_radio_set_checked(rm, preset == 1 ? 1 : 0);
                    s->busy = false;
                }, st.get());
            }
            if (auto h = sess.find("fr_hover_style")) {
                algui_combo_box_set_selected(h, std::clamp(es.hover_tip_style, 0, 1));
                algui_combo_box_on_change(h, [](alg_widget, int32_t, void* u) {
                    auto* s = static_cast<State*>(u);
                    if (!s || !s->sess || s->busy) return;
                    s->busy = true;
                    core::IdeEditorSettings probe;
                    if (auto w = s->sess->find("fr_param_expand")) probe.param_expand_style = std::clamp(algui_combo_box_selected(w), 0, 1);
                    if (auto w = s->sess->find("fr_hover_style")) probe.hover_tip_style = std::clamp(algui_combo_box_selected(w), 0, 1);
                    if (auto w = s->sess->find("fr_auto_sig")) probe.auto_signature_help = algui_check_box_is_checked(w) != 0;
                    const int preset = probe.visual_interaction_preset();
                    if (auto rc = s->sess->find("fr_style_classic")) algui_radio_set_checked(rc, preset == 0 ? 1 : 0);
                    if (auto rm = s->sess->find("fr_style_modern")) algui_radio_set_checked(rm, preset == 1 ? 1 : 0);
                    s->busy = false;
                }, st.get());
            }
            if (auto chk = sess.find("fr_auto_sig")) {
                algui_check_box_set_checked(chk, es.auto_signature_help ? 1 : 0);
                alg_widget_on_click(chk, [](alg_widget, void* u) {
                    auto* s = static_cast<State*>(u);
                    if (!s || !s->sess || s->busy) return;
                    s->busy = true;
                    core::IdeEditorSettings probe;
                    if (auto w = s->sess->find("fr_param_expand")) probe.param_expand_style = std::clamp(algui_combo_box_selected(w), 0, 1);
                    if (auto w = s->sess->find("fr_hover_style")) probe.hover_tip_style = std::clamp(algui_combo_box_selected(w), 0, 1);
                    if (auto w = s->sess->find("fr_auto_sig")) probe.auto_signature_help = algui_check_box_is_checked(w) != 0;
                    const int preset = probe.visual_interaction_preset();
                    if (auto rc = s->sess->find("fr_style_classic")) algui_radio_set_checked(rc, preset == 0 ? 1 : 0);
                    if (auto rm = s->sess->find("fr_style_modern")) algui_radio_set_checked(rm, preset == 1 ? 1 : 0);
                    s->busy = false;
                }, st.get());
            }
            auto apply_radio_preset = [](State* s, int preset) {
                if (!s || !s->sess || s->busy) return;
                s->busy = true;
                core::IdeEditorSettings probe;
                probe.apply_visual_interaction_preset(preset);
                if (auto p = s->sess->find("fr_param_expand")) algui_combo_box_set_selected(p, probe.param_expand_style);
                if (auto h = s->sess->find("fr_hover_style")) algui_combo_box_set_selected(h, probe.hover_tip_style);
                if (auto chk = s->sess->find("fr_auto_sig")) algui_check_box_set_checked(chk, probe.auto_signature_help ? 1 : 0);
                s->busy = false;
            };
            (void)apply_radio_preset;
            if (auto r = sess.find("fr_style_classic")) {
                algui_radio_set_group(r, 201);
                algui_radio_on_change(r, [](alg_widget, int32_t checked, void* u) {
                    auto* s = static_cast<State*>(u);
                    if (!s || !s->sess || !checked || s->busy) return;
                    s->busy = true;
                    core::IdeEditorSettings probe;
                    probe.apply_visual_interaction_preset(0);
                    if (auto p = s->sess->find("fr_param_expand")) algui_combo_box_set_selected(p, probe.param_expand_style);
                    if (auto h = s->sess->find("fr_hover_style")) algui_combo_box_set_selected(h, probe.hover_tip_style);
                    if (auto chk = s->sess->find("fr_auto_sig")) algui_check_box_set_checked(chk, probe.auto_signature_help ? 1 : 0);
                    s->busy = false;
                }, st.get());
            }
            if (auto r = sess.find("fr_style_modern")) {
                algui_radio_set_group(r, 201);
                algui_radio_on_change(r, [](alg_widget, int32_t checked, void* u) {
                    auto* s = static_cast<State*>(u);
                    if (!s || !s->sess || !checked || s->busy) return;
                    s->busy = true;
                    core::IdeEditorSettings probe;
                    probe.apply_visual_interaction_preset(1);
                    if (auto p = s->sess->find("fr_param_expand")) algui_combo_box_set_selected(p, probe.param_expand_style);
                    if (auto h = s->sess->find("fr_hover_style")) algui_combo_box_set_selected(h, probe.hover_tip_style);
                    if (auto chk = s->sess->find("fr_auto_sig")) algui_check_box_set_checked(chk, probe.auto_signature_help ? 1 : 0);
                    s->busy = false;
                }, st.get());
            }
            sync_preset_radios(st.get());

            auto prev_cleanup = std::move(sess.cleanup);
            sess.cleanup = [prev_cleanup = std::move(prev_cleanup), st]() mutable {
                if (st && st->app && !st->committed) {
                    if (st->app->light_theme != st->orig_light) {
                        st->app->light_theme = st->orig_light;
                        apply_ide_theme(*st->app);
                    }
                    if (!st->app->general_settings.onboarding_done) {
                        st->app->general_settings.onboarding_done = true;
                        if (st->persist_to_disk) {
                            (void)core::save_ide_general_settings(st->app->general_settings);
                        }
                    }
                }
                if (st) st->sess = nullptr;
                if (prev_cleanup) prev_cleanup();
            };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "ok") == 0) {
                auto& a = *st->app;
                if (auto p = sess.find("fr_param_expand")) {
                    a.editor_settings.param_expand_style = std::clamp(algui_combo_box_selected(p), 0, 1);
                }
                if (auto h = sess.find("fr_hover_style")) {
                    a.editor_settings.hover_tip_style = std::clamp(algui_combo_box_selected(h), 0, 1);
                }
                if (auto chk = sess.find("fr_auto_sig")) {
                    a.editor_settings.auto_signature_help = algui_check_box_is_checked(chk) != 0;
                }
                a.light_theme = st->working_light;
                a.general_settings.light_theme = a.light_theme;
                a.general_settings.light_theme_explicit = true;
                a.general_settings.onboarding_done = true;
                st->committed = true;
                apply_ide_theme(a);
                apply_code_editor_settings(a);
                sync_title_theme_switcher(a);
                if (st->persist_to_disk) {
                    (void)core::save_ide_editor_settings(a.editor_settings);
                    (void)core::save_ide_general_settings(a.general_settings);
                }
                log_out(a, ALG_CONSOLE_INFO,
                        std::string("已应用外观与交互风格：") +
                            (a.light_theme ? "浅色主题" : "深色主题") + " · " +
                            (a.editor_settings.visual_interaction_preset() == 0 ? "传统视觉风格"
                           : a.editor_settings.visual_interaction_preset() == 1 ? "现代视觉风格"
                                                                                : "自定义风格"));
                sess.request_close();
            } else if (std::strcmp(cmd, "skip") == 0 || std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// 智能未定义变量新建弹窗（对标 MFC DIALOG 242 + 实时类型推导与前缀路由）
std::unique_ptr<DialogSession> open_new_variable_dialog(
    IdeApp& app,
    const core::SmartVarCandidate& candidate,
    bool show,
    std::function<void(const std::string& final_name, core::SmartVarScope scope,
                       const std::string& type_name, bool is_array)> on_confirm,
    std::function<void()> on_cancel,
    bool* out_zero_diag) {
    struct State {
        IdeApp*                 app = nullptr;
        core::SmartVarCandidate candidate;
        std::function<void(const std::string&, core::SmartVarScope, const std::string&, bool)> on_confirm;
        std::function<void()>   on_cancel;
        std::vector<std::string> type_items;
        alg_widget              lbl_header = 0;
        alg_widget              badge_box = 0;
        alg_widget              lbl_badge = 0;
        alg_widget              r_local = 0;
        alg_widget              r_asm = 0;
        alg_widget              r_global = 0;
        alg_widget              cmb_type = 0;
        alg_widget              chk_array = 0;
        alg_widget              chk_auto_infer = 0;
        alg_widget              chk_auto_create_silent = 0;
        bool                    confirmed = false;
        bool                    cancel_notified = false;
        bool                    self_owned = false;

        void select_type(const std::string& tname) const {
            if (!cmb_type) return;
            const std::string effective = tname.empty() ? std::string("整数型") : tname;
            int32_t found = -1;
            for (size_t i = 0; i < type_items.size(); ++i) {
                if (type_items[i] == effective) {
                    found = static_cast<int32_t>(i);
                    break;
                }
            }
            if (found >= 0) {
                algui_combo_box_set_selected(cmb_type, found);
            }
            algui_combo_box_set_text(cmb_type, effective.c_str());
        }

        void refresh_badge() const {
            if (!lbl_badge) return;
            const bool lt = active_light_theme();
            const bool infer_on = !chk_auto_infer || algui_check_box_is_checked(chk_auto_infer) != 0;
            const bool has_inf = infer_on && candidate.has_inference && !candidate.inferred_type.empty();

            std::string badge_txt;
            if (has_inf) {
                badge_txt = "智能推导：" + candidate.inferred_type;
                if (candidate.inferred_array) badge_txt += " 数组";
                if (!candidate.reason.empty()) badge_txt += "（" + candidate.reason + "）";
            } else if (infer_on) {
                badge_txt = "默认类型：整数型";
            } else {
                badge_txt = "自动推导已关闭 · 默认类型：整数型";
            }
            alg_widget_set_text(lbl_badge, badge_txt.c_str());

            const alg_color pill_bg = has_inf
                ? (lt ? alg_color{232, 229, 247, 255} : alg_color{59, 51, 96, 175})
                : (lt ? alg_color{238, 238, 244, 255} : alg_color{42, 42, 46, 255});
            const alg_color pill_bd = has_inf
                ? (lt ? alg_color{166, 154, 232, 255} : alg_color{113, 96, 232, 180})
                : (lt ? alg_color{206, 206, 216, 255} : alg_color{62, 62, 70, 255});
            const alg_color pill_fg = has_inf
                ? (lt ? alg_color{67, 55, 148, 255} : alg_color{204, 194, 255, 255})
                : (lt ? alg_color{90, 90, 102, 255} : alg_color{166, 166, 172, 255});

            if (badge_box) {
                alg_widget_set_style_color_all(badge_box, ALG_STYLE_BACKGROUND, pill_bg);
                alg_widget_set_style_color_all(badge_box, ALG_STYLE_BORDER_COLOR, pill_bd);
                alg_widget_set_style_number(badge_box, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
                alg_widget_set_style_number(badge_box, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
            }
            alg_widget_set_style_color_all(lbl_badge, ALG_STYLE_TEXT_COLOR, pill_fg);
            alg_widget_set_font_size(lbl_badge, 11.5f);
        }
    };

    auto* st = new State();
    st->app = &app;
    st->candidate = candidate;
    st->on_confirm = std::move(on_confirm);
    st->on_cancel = std::move(on_cancel);
    st->self_owned = show;

    return open_json_dialog(
        app.engine, app.window, "new_variable", "新建变量", 420, 314, false,
        [st](DialogSession& sess) {
            st->lbl_header = sess.find("nv_header");
            st->badge_box = sess.find("nv_badge_box");
            st->lbl_badge = sess.find("nv_badge");
            st->r_local = sess.find("nv_scope_local");
            st->r_asm = sess.find("nv_scope_asm");
            st->r_global = sess.find("nv_scope_global");
            st->cmb_type = sess.find("nv_type");
            st->chk_array = sess.find("nv_array");
            st->chk_auto_infer = sess.find("nv_auto_infer");
            st->chk_auto_create_silent = sess.find("nv_auto_create_silent");

            if (st->lbl_header) {
                const std::string hdr = "找不到指定的变量名称：" + st->candidate.name;
                alg_widget_set_text(st->lbl_header, hdr.c_str());
                alg_widget_set_font_size(st->lbl_header, 13.0f);
                alg_widget_set_style_number(st->lbl_header, ALG_STYLE_FONT_WEIGHT, 600.0f, ALG_STYLE_ANY_STATE);
            }

            if (st->r_local) {
                algui_radio_set_checked(st->r_local, st->candidate.default_scope == core::SmartVarScope::Local ? 1 : 0);
            }
            if (st->r_asm) {
                algui_radio_set_checked(st->r_asm, st->candidate.default_scope == core::SmartVarScope::Assembly ? 1 : 0);
            }
            if (st->r_global) {
                algui_radio_set_checked(st->r_global, st->candidate.default_scope == core::SmartVarScope::Global ? 1 : 0);
            }

            // 预置 12 项标准易语言基本类型 + 工程自定义数据类型 + 核心组件类型 + 推导类型兜底
            static constexpr const char* kPrimitives[] = {
                "整数型", "文本型", "逻辑型", "双精度小数型",
                "小数型", "长整数型", "短整数型", "字节型",
                "字节集", "日期时间型", "子程序指针", "通用型"
            };
            st->type_items.assign(std::begin(kPrimitives), std::end(kPrimitives));
            auto add_unique_type = [st](const std::string& nm) {
                if (nm.empty()) return;
                for (const auto& ex : st->type_items) {
                    if (ex == nm) return;
                }
                st->type_items.push_back(nm);
                if (st->cmb_type) algui_combo_box_add_item(st->cmb_type, nm.c_str());
            };
            if (st->app) {
                for (const auto& dt : st->app->project_doc.raw.program.dataTypes) {
                    add_unique_type(dt.name);
                }
                for (const auto& tm : st->app->sdk_meta.types()) {
                    if (tm.library_slot == 0u && !tm.hidden && !tm.name.empty()) {
                        add_unique_type(tm.name);
                    }
                }
            }
            if (!st->candidate.inferred_type.empty()) {
                add_unique_type(st->candidate.inferred_type);
            }

            const bool init_infer = st->app ? st->app->general_settings.auto_infer_var_type : true;
            if (st->chk_auto_infer) {
                algui_check_box_set_checked(st->chk_auto_infer, init_infer ? 1 : 0);
                alg_widget_on_click(
                    st->chk_auto_infer,
                    [](alg_widget w, void* u) {
                        auto* s = static_cast<State*>(u);
                        if (!s || !s->app) return;
                        const bool on = algui_check_box_is_checked(w) != 0;
                        s->app->general_settings.auto_infer_var_type = on;
                        if (!s->app->suppress_mru_persist) {
                            (void)core::save_ide_general_settings(s->app->general_settings);
                        }
                        if (on && !s->candidate.inferred_type.empty()) {
                            s->select_type(s->candidate.inferred_type);
                            if (s->chk_array) algui_check_box_set_checked(s->chk_array, s->candidate.inferred_array ? 1 : 0);
                        } else {
                            s->select_type("整数型");
                            if (s->chk_array) algui_check_box_set_checked(s->chk_array, 0);
                        }
                        s->refresh_badge();
                    },
                    st);
            }

            if (st->chk_auto_create_silent) {
                const bool init_silent = st->app ? st->app->general_settings.smart_var_auto_create_silent : false;
                algui_check_box_set_checked(st->chk_auto_create_silent, init_silent ? 1 : 0);
                alg_widget_on_click(
                    st->chk_auto_create_silent,
                    [](alg_widget w, void* u) {
                        auto* s = static_cast<State*>(u);
                        if (!s) return;
                        const bool silent_on = algui_check_box_is_checked(w) != 0;
                        if (silent_on && s->chk_auto_infer && algui_check_box_is_checked(s->chk_auto_infer) == 0) {
                            algui_check_box_set_checked(s->chk_auto_infer, 1);
                            if (s->app) s->app->general_settings.auto_infer_var_type = true;
                            if (!s->candidate.inferred_type.empty()) {
                                s->select_type(s->candidate.inferred_type);
                                if (s->chk_array) algui_check_box_set_checked(s->chk_array, s->candidate.inferred_array ? 1 : 0);
                            }
                            s->refresh_badge();
                        }
                    },
                    st);
            }

            if (init_infer && !st->candidate.inferred_type.empty()) {
                st->select_type(st->candidate.inferred_type);
                if (st->chk_array) algui_check_box_set_checked(st->chk_array, st->candidate.inferred_array ? 1 : 0);
            } else {
                st->select_type("整数型");
                if (st->chk_array) algui_check_box_set_checked(st->chk_array, 0);
            }
            st->refresh_badge();

            sess.cleanup = [st] {
                if (st->self_owned && !st->confirmed && !st->cancel_notified && st->on_cancel) {
                    auto cb = std::move(st->on_cancel);
                    st->cancel_notified = true;
                    delete st;
                    cb();
                    return;
                }
                delete st;
            };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "ok") == 0) {
                core::SmartVarScope scope = core::SmartVarScope::Local;
                if (st->r_global && algui_radio_checked(st->r_global) != 0) {
                    scope = core::SmartVarScope::Global;
                } else if (st->r_asm && algui_radio_checked(st->r_asm) != 0) {
                    scope = core::SmartVarScope::Assembly;
                }
                char tbuf[128]{};
                if (st->cmb_type) {
                    algui_combo_box_text(st->cmb_type, tbuf, static_cast<int32_t>(sizeof(tbuf)));
                    if (!tbuf[0]) {
                        algui_combo_box_selected_text(st->cmb_type, tbuf, static_cast<int32_t>(sizeof(tbuf)));
                    }
                }
                std::string type_name = tbuf;
                while (!type_name.empty() && (type_name.front() == ' ' || type_name.front() == '\t')) {
                    type_name.erase(type_name.begin());
                }
                while (!type_name.empty() && (type_name.back() == ' ' || type_name.back() == '\t')) {
                    type_name.pop_back();
                }
                if (type_name.empty()) type_name = "整数型";
                const bool is_array = st->chk_array && algui_check_box_is_checked(st->chk_array) != 0;

                if (st->app) {
                    bool settings_changed = false;
                    if (st->chk_auto_infer) {
                        const bool infer_on = algui_check_box_is_checked(st->chk_auto_infer) != 0;
                        if (st->app->general_settings.auto_infer_var_type != infer_on) {
                            st->app->general_settings.auto_infer_var_type = infer_on;
                            settings_changed = true;
                        }
                    }
                    if (st->chk_auto_create_silent) {
                        const bool silent_on = algui_check_box_is_checked(st->chk_auto_create_silent) != 0;
                        if (st->app->general_settings.smart_var_auto_create_silent != silent_on) {
                            st->app->general_settings.smart_var_auto_create_silent = silent_on;
                            settings_changed = true;
                        }
                    }
                    if (settings_changed && !st->app->suppress_mru_persist) {
                        (void)core::save_ide_general_settings(st->app->general_settings);
                    }
                }

                std::string final_name = st->candidate.name;
                if (st->app && st->app->general_settings.smart_var_strip_prefix &&
                    !st->candidate.matched_prefix.empty() &&
                    scope == st->candidate.default_scope &&
                    final_name.size() > st->candidate.matched_prefix.size() &&
                    final_name.starts_with(st->candidate.matched_prefix)) {
                    final_name.erase(0, st->candidate.matched_prefix.size());
                }

                st->confirmed = true;
                auto cb = std::move(st->on_confirm);
                sess.request_close();
                if (cb) cb(final_name, scope, type_name, is_array);
            } else if (std::strcmp(cmd, "cancel") == 0) {
                st->cancel_notified = true;
                auto cb = std::move(st->on_cancel);
                sess.request_close();
                if (cb) cb();
            }
        },
        show, out_zero_diag);
}



/// 统一按名字打开对话框（供 --shot-dialog / --self-test / 菜单演示索引共用）
std::unique_ptr<DialogSession> open_dialog_by_name(IdeApp& app, const char* name, bool show,
                                                          bool* out_zero_diag) {
    if (!name) return nullptr;
    if (out_zero_diag) *out_zero_diag = true;
    if (std::strcmp(name, "android_settings") == 0) return open_android_settings(app, show, out_zero_diag);
    if (std::strcmp(name, "file_open") == 0)          return open_ide_file_dialog(app, ALGUI_FILE_DLG_OPEN, "打开易语言程序", nullptr, nullptr, show);
    if (std::strcmp(name, "file_save") == 0)          return open_ide_file_dialog(app, ALGUI_FILE_DLG_SAVE, "另存为", nullptr, nullptr, show);
    if (std::strcmp(name, "find") == 0)               return open_ide_find_replace_dialog(app, false, show);
    if (std::strcmp(name, "find_replace") == 0)       return open_ide_find_replace_dialog(app, true, show);
    if (std::strcmp(name, "font") == 0)               return open_ide_font_dialog(app, show);
    if (std::strcmp(name, "about") == 0)              return open_about_dialog(app, show);
    if (std::strcmp(name, "deps_ask") == 0)           return open_deps_ask_dialog(app, show);
    if (std::strcmp(name, "menu_editor") == 0)        return open_menu_editor_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "sys_config") == 0)         return open_sys_config_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "first_run_setup") == 0)    return open_first_run_setup_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "sys_config_colors") == 0) {
        auto s = open_sys_config_dialog(app, false, out_zero_diag);
        if (s) {
            if (auto tabs = s->find("sc_tabs")) {
                algui_tab_set_selected(tabs, 3);
                algui_layout_apply(alg_window_root(s->win));
            }
            if (show) {
                finalize_and_show_dialog(std::move(s), true);
                return nullptr;
            }
        }
        return s;
    }
    if (std::strcmp(name, "sys_config_events") == 0) {
        auto s = open_sys_config_dialog(app, false, out_zero_diag);
        if (s) {
            if (auto tabs = s->find("sc_tabs")) {
                algui_tab_set_selected(tabs, 6);
                algui_layout_apply(alg_window_root(s->win));
            }
            if (show) {
                finalize_and_show_dialog(std::move(s), true);
                return nullptr;
            }
        }
        return s;
    }
    if (std::strcmp(name, "build_action_edit") == 0) {
        const auto defaults = core::default_ide_post_build_actions();
        const core::IdeBuildAction seed = defaults.empty() ? core::IdeBuildAction{} : defaults.front();
        return open_build_action_edit_dialog(app, true, seed, nullptr, show, out_zero_diag);
    }
    if (std::strcmp(name, "program_config") == 0)     return open_program_config_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "compile_cond") == 0)       return open_compile_cond_dialog(app, "Debug_Win64", "DEBUG, ENABLE_LOG, WIN64", nullptr, show, out_zero_diag);
    if (std::strcmp(name, "phrase_editor") == 0)      return open_phrase_editor_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "lib_config") == 0)         return open_lib_config_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "lib_config_scanned") == 0) {
        // 视觉验证模式：在 32 位沙盒探测一批真实常用支持库（不污染磁盘 settings/cache）并选中扩展界面支持库
        static constexpr const char* kShowcaseLibs[] = {
            "iext", "spec", "eAPI", "dp1", "shell", "internet", "RegEx", "cncnv",
            "edroptarget", "eCalc", "HtmlView", "iconv", "commobj", "eImgConverter", "eGrid"
        };
        for (const char* st_name : kShowcaseLibs) {
            const size_t idx = app.fne_host.find_scanned_index(st_name);
            if (idx != static_cast<size_t>(-1)) {
                std::string perr;
                (void)probe_scanned_library_and_cache(app, idx, perr, /*persist_cache=*/false);
            }
        }
        return open_lib_config_dialog(app, show, out_zero_diag, "iext");
    }
    if (std::strcmp(name, "global_search") == 0)      return open_global_search_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "missing_var") == 0)        return open_missing_var_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "new_variable") == 0) {
        core::SmartVarCandidate demo;
        demo.name = "g_窗口标题";
        demo.inferred_type = "文本型";
        demo.inferred_array = false;
        demo.has_inference = true;
        demo.default_scope = core::SmartVarScope::Global;
        demo.matched_prefix = "g_";
        demo.reason = "由「信息框」第 1 个参数推导";
        return open_new_variable_dialog(app, demo, show, nullptr, nullptr, out_zero_diag);
    }
    if (std::strcmp(name, "missing_const") == 0)      return open_missing_const_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "eval_expr") == 0)          return open_eval_expr_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "cond_breakpoint") == 0)    return open_cond_breakpoint_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "runtime_error_loc") == 0)  return open_runtime_error_loc_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "bookmark_jump") == 0)      return open_bookmark_jump_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "lib_module_search") == 0)  return open_lib_module_search_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "module_manager") == 0)     return open_module_manager_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "module_info") == 0)        return open_module_info_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "module_tree_info") == 0)   return open_module_tree_info_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "missing_module") == 0)     return open_missing_module_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "standalone_deps") == 0)    return open_standalone_deps_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "batch_compile") == 0)      return open_batch_compile_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "code_sign") == 0)          return open_code_sign_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "image_res_prop") == 0)     return open_image_res_prop_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "sound_res_prop") == 0)     return open_sound_res_prop_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "image_group") == 0)        return open_image_group_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "image_slice") == 0)        return open_image_slice_dialog(app, nullptr, show, out_zero_diag);
    if (std::strcmp(name, "image_browser") == 0)      return open_image_browser_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "image_prop") == 0)         return open_image_prop_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "new_folder") == 0)         return open_new_folder_dialog(app, nullptr, show, out_zero_diag);
    if (std::strcmp(name, "folder_organize") == 0)    return open_folder_organize_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "long_text") == 0)          return open_long_text_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "password_input") == 0)     return open_password_input_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "list_select") == 0)        return open_list_select_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "install_lib") == 0)        return open_install_lib_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "loading_tip") == 0)        return open_loading_tip_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "print_status") == 0)       return open_print_status_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "print_preview_bar") == 0)  return open_print_preview_bar_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "print_progress") == 0)     return open_print_progress_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "dialog_gallery") == 0)     return open_dialog_gallery_dialog(app, show, out_zero_diag);
    return nullptr;
}

} // namespace easycore_ide
