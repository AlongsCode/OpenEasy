#include "../../branding/product.h"
#include "ide_ai_panel.hpp"
#include "ide_app.hpp"
#include "ide_git_panel.hpp"
#include "ide_launcher.hpp"
#include "ide_core/ide_updater.hpp"
#include "ide_universal_designer.hpp"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cwchar>
#ifdef _WIN32
#include <windows.h>
#include "../../branding/window_icon.h"
#include <commctrl.h>
#include "ide_window_placement.hpp"
#include <shellapi.h>
#include "../fne_bridge/fne_bridge_protocol.hpp"

namespace {

std::atomic<bool> g_suppress_crash_dialog{false};
std::atomic<bool> g_in_crash_handler{false};

void format_module_rva(const void* addr, char* out, size_t out_cap) {
    HMODULE mod = nullptr;
    if (addr && ::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                         GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                     reinterpret_cast<LPCWSTR>(addr), &mod) && mod) {
        wchar_t wpath[MAX_PATH] = {};
        const DWORD n = ::GetModuleFileNameW(mod, wpath, MAX_PATH);
        const wchar_t* base_name = wpath;
        if (n > 0) {
            for (DWORD i = 0; i < n; ++i) {
                if (wpath[i] == L'\\' || wpath[i] == L'/') base_name = wpath + i + 1;
            }
        }
        char utf8_name[MAX_PATH] = {};
        ::WideCharToMultiByte(CP_UTF8, 0, base_name, -1, utf8_name, sizeof(utf8_name), nullptr, nullptr);
        const uintptr_t rva = reinterpret_cast<uintptr_t>(addr) - reinterpret_cast<uintptr_t>(mod);
        std::snprintf(out, out_cap, "%s+0x%llX",
                      utf8_name[0] ? utf8_name : "<unknown>",
                      static_cast<unsigned long long>(rva));
    } else {
        std::snprintf(out, out_cap, "<unknown>@0x%llX",
                      static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(addr)));
    }
}

void resolve_crash_log_path(wchar_t* out_path, size_t cap) {
    out_path[0] = L'\0';
    wchar_t base[MAX_PATH] = {};
    DWORD n = ::GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH);
    if (n > 0 && n < MAX_PATH - 40) {
        wchar_t dir[MAX_PATH] = {};
        std::swprintf(dir, MAX_PATH, L"%ls\\EasyLens", base);
        ::CreateDirectoryW(dir, nullptr);
        std::swprintf(out_path, cap, L"%ls\\crash.log", dir);
        return;
    }
    n = ::GetTempPathW(MAX_PATH, base);
    if (n > 0 && n < MAX_PATH - 32) {
        std::swprintf(out_path, cap, L"%lsEasyLens_crash.log", base);
        return;
    }
    std::swprintf(out_path, cap, L"EasyLens_crash.log");
}

LONG WINAPI easy_unhandled_exception_filter(EXCEPTION_POINTERS* ep) {
    if (g_in_crash_handler.exchange(true, std::memory_order_acq_rel)) {
        ::TerminateProcess(::GetCurrentProcess(), 0xC0000005u);
        return EXCEPTION_EXECUTE_HANDLER;
    }
    const DWORD code = (ep && ep->ExceptionRecord) ? ep->ExceptionRecord->ExceptionCode : 0u;
    const void* addr = (ep && ep->ExceptionRecord) ? ep->ExceptionRecord->ExceptionAddress : nullptr;

    char mod_rva[320] = {};
    format_module_rva(addr, mod_rva, sizeof(mod_rva));

    SYSTEMTIME st{};
    ::GetLocalTime(&st);

    char report[8192];
    int pos = std::snprintf(
        report, sizeof(report),
        "============================================================\r\n"
        "%s (%s) Unhandled Exception\r\n"
        "Time: %04u-%02u-%02u %02u:%02u:%02u.%03u  PID=%lu  TID=%lu\r\n"
        "Code: 0x%08lX  Addr: 0x%016llX (%s)\r\n",
        OE_IDE_EN, OE_VERSION_LABEL,
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
        static_cast<unsigned long>(::GetCurrentProcessId()),
        static_cast<unsigned long>(::GetCurrentThreadId()),
        static_cast<unsigned long>(code),
        static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(addr)),
        mod_rva);

    if (ep && ep->ExceptionRecord && code == EXCEPTION_ACCESS_VIOLATION &&
        ep->ExceptionRecord->NumberParameters >= 2 && pos > 0 && static_cast<size_t>(pos) < sizeof(report)) {
        const ULONG_PTR op = ep->ExceptionRecord->ExceptionInformation[0];
        const ULONG_PTR target = ep->ExceptionRecord->ExceptionInformation[1];
        const char* op_str = (op == 0) ? "read" : (op == 1) ? "write" : (op == 8) ? "DEP" : "access";
        pos += std::snprintf(report + pos, sizeof(report) - static_cast<size_t>(pos),
                             "AccessViolation: %s 0x%016llX\r\n",
                             op_str, static_cast<unsigned long long>(target));
    }

#if defined(_M_AMD64) || defined(__x86_64__)
    if (ep && ep->ContextRecord && pos > 0 && static_cast<size_t>(pos) < sizeof(report)) {
        const CONTEXT& c = *ep->ContextRecord;
        pos += std::snprintf(
            report + pos, sizeof(report) - static_cast<size_t>(pos),
            "Regs: RIP=0x%016llX RSP=0x%016llX RBP=0x%016llX\r\n"
            "      RAX=0x%016llX RBX=0x%016llX RCX=0x%016llX RDX=0x%016llX\r\n"
            "      RSI=0x%016llX RDI=0x%016llX R8 =0x%016llX R9 =0x%016llX\r\n",
            static_cast<unsigned long long>(c.Rip), static_cast<unsigned long long>(c.Rsp),
            static_cast<unsigned long long>(c.Rbp), static_cast<unsigned long long>(c.Rax),
            static_cast<unsigned long long>(c.Rbx), static_cast<unsigned long long>(c.Rcx),
            static_cast<unsigned long long>(c.Rdx), static_cast<unsigned long long>(c.Rsi),
            static_cast<unsigned long long>(c.Rdi), static_cast<unsigned long long>(c.R8),
            static_cast<unsigned long long>(c.R9));
    }
#endif

    void* frames[32] = {};
    const USHORT nframes = ::CaptureStackBackTrace(0, 32, frames, nullptr);
    if (pos > 0 && static_cast<size_t>(pos) < sizeof(report)) {
        pos += std::snprintf(report + pos, sizeof(report) - static_cast<size_t>(pos),
                             "Backtrace (%u frames):\r\n", static_cast<unsigned>(nframes));
        for (USHORT i = 0; i < nframes && pos > 0 && static_cast<size_t>(pos) < sizeof(report); ++i) {
            char fmod[320] = {};
            format_module_rva(frames[i], fmod, sizeof(fmod));
            pos += std::snprintf(report + pos, sizeof(report) - static_cast<size_t>(pos),
                                 "  #%02u 0x%016llX %s\r\n",
                                 static_cast<unsigned>(i),
                                 static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(frames[i])),
                                 fmod);
        }
    }

    wchar_t log_path[MAX_PATH] = {};
    resolve_crash_log_path(log_path, MAX_PATH);
    HANDLE hf = ::CreateFileW(log_path, FILE_APPEND_DATA, FILE_SHARE_READ, nullptr,
                              OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        const DWORD len = (pos > 0) ? static_cast<DWORD>(std::min<size_t>(static_cast<size_t>(pos), sizeof(report) - 1)) : 0u;
        if (len > 0) ::WriteFile(hf, report, len, &written, nullptr);
        ::CloseHandle(hf);
    }

    std::fprintf(stderr, "[EasyLens] CRASH 0x%08lX at %s\n", static_cast<unsigned long>(code), mod_rva);
    std::fflush(stderr);

    if (!g_suppress_crash_dialog.load(std::memory_order_acquire)) {
        wchar_t wmod[320] = {};
        ::MultiByteToWideChar(CP_UTF8, 0, mod_rva, -1, wmod, 320);
        wchar_t msg[1024] = {};
        std::swprintf(
            msg, 1024,
            L"%ls 发生未捕获异常并即将退出。\n\n"
            L"异常代码: 0x%08lX\n"
            L"出错位置: %ls\n\n"
            L"详细崩溃堆栈已写入:\n%ls",
            OE_IDE_W, static_cast<unsigned long>(code), wmod, log_path);
        ::MessageBoxW(nullptr, msg, OE_IDE_W L" 崩溃报告", MB_OK | MB_ICONERROR | MB_SYSTEMMODAL);
    }

    ::TerminateProcess(::GetCurrentProcess(), code ? code : 0xC0000005u);
    return EXCEPTION_EXECUTE_HANDLER;
}

void install_windows_crash_handler() {
    wchar_t env_val[16] = {};
    if (::GetEnvironmentVariableW(L"EASY_NO_CRASH_DIALOG", env_val, 16) > 0 && env_val[0] == L'1') {
        g_suppress_crash_dialog.store(true, std::memory_order_release);
    }
    ::SetUnhandledExceptionFilter(&easy_unhandled_exception_filter);
}

} // namespace

static LRESULT CALLBACK on_designer_frame(HWND window, UINT msg, WPARAM wp, LPARAM lp,
                                          UINT_PTR id, DWORD_PTR context) {
    if (msg == easycore_ide::fne_bridge::kDesignerFrameDirty) {
        auto& app = *reinterpret_cast<easycore_ide::IdeApp*>(context);
        if (!app.debug_ticker || !wp || wp != app.fne_host.bridge_pid()) return 0;
        // 复用 UI 任务队列，避免在原生消息分发时嵌套进入管道。切换窗体或宿主后丢弃旧通知。
        easycore_ide::defer_ui_task(app, [&app, wp, form = static_cast<uint32_t>(lp)] {
            const auto index = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : -1;
            if (wp == app.fne_host.bridge_pid() && form == app.fne_host.active_form_id() &&
                index >= 0 && static_cast<size_t>(index) < app.doc_list.size() &&
                app.doc_list[index].kind == easycore_ide::DocTabInfo::Kind::Form)
                easycore_ide::refresh_designer_frame(app);
        });
        return 0;
    }
    if (msg == WM_NCDESTROY) ::RemoveWindowSubclass(window, on_designer_frame, id);
    return ::DefSubclassProc(window, msg, wp, lp);
}
#endif

#ifdef _WIN32
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    install_windows_crash_handler();
    // 窄字符 argv 受系统代码页限制，统一从宽字符命令行转 UTF-8 以支持文件关联路径。
    int count = 0;
    auto** wide = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!wide) return 1;
    std::vector<std::string> args;
    args.reserve(count);
    for (int i = 0; i < count; ++i) args.push_back(easycore_ide::core::fs_path_to_utf8(wide[i]));
    LocalFree(wide);
    std::vector<char*> utf8;
    for (auto& arg : args) utf8.push_back(arg.data());
    utf8.push_back(nullptr);
    const int argc = count;
    auto** argv = utf8.data();
#else
int main(int argc, char** argv) {
#endif
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::strcmp(argv[i], "--apply-update") == 0) {
            return ide::core::run_update_applier_worker(argv[i + 1]);
        }
    }
    bool start_code = false;
    bool start_icon_mode = false;
    bool start_light = false;
    bool smoke_startup = false;
    bool no_launcher = false;
    const char* open_e_path = nullptr;
    const char* preview_launcher_dir = nullptr;
    const char* preview_mobile_designer_dir = nullptr;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--code") == 0) start_code = true;
        else if (std::strcmp(argv[i], "--icon-mode") == 0) start_icon_mode = true;
        else if (std::strcmp(argv[i], "--light") == 0) start_light = true;
        else if (std::strcmp(argv[i], "--smoke-startup") == 0) smoke_startup = true;
        else if (std::strcmp(argv[i], "--no-launcher") == 0) no_launcher = true;
        else if (std::strcmp(argv[i], "--preview-launcher") == 0 && i + 1 < argc) {
            preview_launcher_dir = argv[++i];
        }
        else if (std::strcmp(argv[i], "--preview-mobile-designer") == 0 && i + 1 < argc) {
            preview_mobile_designer_dir = argv[++i];
        }
        else if (std::strcmp(argv[i], "--cleanup-update-stage") == 0 && i + 1 < argc) {
            ide::core::schedule_cleanup_update_stage(argv[++i]);
        }
        else if (std::strcmp(argv[i], "--open") == 0 && i + 1 < argc) open_e_path = argv[++i];
        else if (std::strcmp(argv[i], "--") == 0 && i + 1 < argc) {
            if (!open_e_path) open_e_path = argv[++i];
        } else if (!open_e_path && argv[i][0] != '\0' && argv[i][0] != '-') {
            open_e_path = argv[i];
        }
    }
    if ((preview_launcher_dir && *preview_launcher_dir) ||
        (preview_mobile_designer_dir && *preview_mobile_designer_dir)) {
        smoke_startup = true;
    }
#ifdef _WIN32
    if (smoke_startup) {
        g_suppress_crash_dialog.store(true, std::memory_order_release);
        ::SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    }
#endif

    alg_engine_desc ed{};
    ed.struct_size = sizeof(ed);
    ed.default_font_utf8 = ALGUI_EC_BODY_FONT_UTF8;
    ed.default_font_size = 12.0f;
    alg_engine engine = alg_engine_create(&ed);
    if (!engine) return 2;
    algui::Extras extras(engine);
    if (!extras.ok()) { alg_engine_destroy(engine); return 2; }

    {
        alg_widget_class cls{};
        cls.struct_size = sizeof(cls);
        cls.class_name_utf8 = "easycore.designer";
        cls.user_data_size = static_cast<uint32_t>(sizeof(easycore_ide::DesignerCanvasState));
        cls.flags = ALG_WCF_INTERACTIVE | ALG_WCF_FOCUSABLE;
        cls.cursor = ALG_CURSOR_ARROW;
        cls.proc = &easycore_ide::designer_canvas_proc;
        alg_widget_class_register(engine, &cls);
    }
    {
        alg_widget_class cls{};
        cls.struct_size = sizeof(cls);
        cls.class_name_utf8 = "easycore.sig_tip";
        cls.user_data_size = static_cast<uint32_t>(sizeof(easycore_ide::SignatureTipState));
        cls.flags = 0;
        cls.cursor = ALG_CURSOR_ARROW;
        cls.proc = &easycore_ide::signature_tip_proc;
        alg_widget_class_register(engine, &cls);
    }
    {
        alg_widget_class cls{};
        cls.struct_size = sizeof(cls);
        cls.class_name_utf8 = "easycore.hover_tip";
        cls.user_data_size = static_cast<uint32_t>(sizeof(easycore_ide::HoverTipState));
        cls.flags = 0;
        cls.cursor = ALG_CURSOR_ARROW;
        cls.proc = &easycore_ide::hover_tip_proc;
        alg_widget_class_register(engine, &cls);
    }
    {
        alg_widget_class cls{};
        cls.struct_size = sizeof(cls);
        cls.class_name_utf8 = "easycore.debug_ticker";
        cls.user_data_size = static_cast<uint32_t>(sizeof(easycore_ide::DebugTickerState));
        cls.flags = 0;
        cls.cursor = ALG_CURSOR_ARROW;
        cls.proc = &easycore_ide::debug_ticker_proc;
        alg_widget_class_register(engine, &cls);
    }
    {
        alg_widget_class cls{};
        cls.struct_size = sizeof(cls);
        cls.class_name_utf8 = "easycore.debug_telemetry";
        cls.user_data_size = static_cast<uint32_t>(sizeof(easycore_ide::DebugTelemetryWidgetState));
        cls.flags = ALG_WCF_INTERACTIVE;
        cls.cursor = ALG_CURSOR_ARROW;
        cls.proc = &easycore_ide::debug_telemetry_proc;
        alg_widget_class_register(engine, &cls);
    }
    {
        alg_widget_class cls{};
        cls.struct_size = sizeof(cls);
        cls.class_name_utf8 = "easycore.hint_table";
        cls.user_data_size = static_cast<uint32_t>(sizeof(easycore_ide::HintTableState));
        cls.flags = ALG_WCF_INTERACTIVE;
        cls.cursor = ALG_CURSOR_ARROW;
        cls.proc = &easycore_ide::hint_table_proc;
        alg_widget_class_register(engine, &cls);
    }
    {
        alg_widget_class cls{};
        cls.struct_size = sizeof(cls);
        cls.class_name_utf8 = "easycore.theme_worm";
        cls.user_data_size = static_cast<uint32_t>(sizeof(easycore_ide::ThemeWormSwitcherState));
        cls.flags = ALG_WCF_INTERACTIVE;
        cls.cursor = ALG_CURSOR_HAND;
        cls.proc = &easycore_ide::theme_worm_proc;
        alg_widget_class_register(engine, &cls);
    }

    // 交互式无工程启动且开启闪屏时，先呈现萌乐式分层缓动品牌闪屏
    const bool interactive_launcher_allowed =
        !smoke_startup && !open_e_path && !no_launcher &&
        ec::platform::env_get("EASY_IDE_SKIP_LAUNCHER").empty();
    if (interactive_launcher_allowed) {
        const auto pre_gen = easycore_ide::core::load_ide_general_settings();
        const auto pre_ed  = easycore_ide::core::load_ide_editor_settings();
        const bool pre_light = easycore_ide::core::resolve_startup_light_theme(pre_gen, pre_ed, start_light);
        if (pre_gen.show_splash_screen) {
            easycore_ide::run_ide_splash(engine, pre_light);
        }
    }

    alg_window_desc wd{};
    wd.struct_size = sizeof(wd);
    wd.width = 1360;
    wd.height = 760;
    wd.title_utf8 = OE_PRODUCT;
    wd.flags = ALG_WINDOW_RESIZABLE;
    alg_window win = alg_window_create(engine, &wd);
    if (!win) { alg_engine_destroy(engine); return 2; }

#ifdef _WIN32
    apply_product_icon(static_cast<HWND>(alg_window_native_handle(win)));
#endif
    easycore_ide::IdeApp app{};
    app.engine = engine;
    app.window = win;
#ifdef _WIN32
    if (auto hwnd = static_cast<HWND>(alg_window_native_handle(win));
        hwnd && ::SetWindowSubclass(hwnd, on_designer_frame, 1, reinterpret_cast<DWORD_PTR>(&app))) {
        app.fne_host.set_designer_notify_window(reinterpret_cast<uintptr_t>(hwnd));
    }
#endif
    easycore_ide::build_ide(app, start_code, start_icon_mode, start_light);
    alg_window_on_close_request(win, [](alg_window, void* user) -> int32_t {
        easycore_ide::hint_table_overlay_hide(*static_cast<easycore_ide::IdeApp*>(user));
        // 原生关闭与标题栏、菜单共用保存确认，获准后由 request_exit_ide 发起关闭。
        easycore_ide::request_exit_ide(*static_cast<easycore_ide::IdeApp*>(user));
        return 0;
    }, &app);

    int rc = 0;
    if (!app.fne_host.core_loaded()) {
        const std::string detail =
            OE_IDE "必须加载 ERT 运行时才能启动。\n\n" +
            (app.fne_init_error.empty() ? std::string() : ("详细原因：" + app.fne_init_error + "\n\n")) +
            "请将 ert.fne 放入运行目录 libs/ert/native/win32/（或 lib/win32），或在 settings.json 中配置有效的支持库目录后重新启动。";
        std::fprintf(stderr, "[easycore_ide] FATAL: 缺少 ERT 运行时— %s\n",
                     app.fne_init_error.empty() ? "未找到核心支持库" : app.fne_init_error.c_str());
        if (!smoke_startup) {
            const alg_window saved_win = app.window;
            app.window = 0; // 作为独立顶层错误提示窗显示，主窗口保持隐藏
            auto sess = easycore_ide::open_ide_message_dialog(
                app,
                "无法启动" OE_IDE,
                "缺少 ERT 运行时",
                detail.c_str(),
                "请安装或配置有效的核心支持库后重新启动 IDE。",
                ALG_MDLG_BUTTON_OK,
                nullptr,
                [engine](int32_t, bool) { alg_quit(engine); },
                /*show=*/false);
            app.window = saved_win;
            if (sess && sess->win) {
                auto prev_cleanup = std::move(sess->cleanup);
                sess->cleanup = [prev_cleanup = std::move(prev_cleanup), engine]() {
                    if (prev_cleanup) prev_cleanup();
                    alg_quit(engine);
                };
                easycore_ide::finalize_and_show_dialog(std::move(sess), true);
                (void)alg_run(engine);
            }
        }
        rc = 3;
    } else if (smoke_startup) {
        if (preview_launcher_dir && *preview_launcher_dir) {
            rc = easycore_ide::render_ide_launcher_previews(app, preview_launcher_dir) ? 0 : 4;
        } else if (preview_mobile_designer_dir && *preview_mobile_designer_dir) {
            easycore_ide::load_startup_trusted_default_libraries(app);
            rc = easycore_ide::mobile_designer::render_previews(app, preview_mobile_designer_dir) ? 0 : 5;
        } else {
            if (open_e_path) {
                easycore_ide::request_open_eproject(app, open_e_path, true);
            }
            easycore_ide::load_startup_trusted_default_libraries(app);
            if (!open_e_path) {
                easycore_ide::enter_empty_workspace(app);
            }
            easycore_ide::sync_native_form(app);
            rc = 0;
        }
    } else {
        if (open_e_path) {
            easycore_ide::request_open_eproject(app, open_e_path, true);
        }
        easycore_ide::load_startup_trusted_default_libraries(app);
        (void)easycore_ide::start_async_probe_unprobed_libraries(app, /*include_failed=*/false);

        bool enter_main_loop = true;
        bool deferred_open_dialog = false;
        bool deferred_git_clone = false;
        if (!open_e_path) {
            if (interactive_launcher_allowed && app.general_settings.show_start_window) {
                const easycore_ide::LauncherResult lr =
                    easycore_ide::run_ide_launcher(app, easycore_ide::LauncherPage::Start, 0);
                switch (lr.action) {
                    case easycore_ide::LauncherAction::Closed:
                        enter_main_loop = false;
                        break;
                    case easycore_ide::LauncherAction::ContinueWithoutCode:
                        easycore_ide::enter_empty_workspace(app);
                        break;
                    case easycore_ide::LauncherAction::OpenProjectFile:
                        easycore_ide::request_open_eproject(app, lr.project_path, true);
                        break;
                    case easycore_ide::LauncherAction::OpenProjectDialog:
                        easycore_ide::enter_empty_workspace(app);
                        deferred_open_dialog = true;
                        break;
                    case easycore_ide::LauncherAction::OpenFolderDialog:
                        easycore_ide::enter_empty_workspace(app, "已选择目录，可按 Ctrl+O 打开工程或新建工程");
                        break;
                    case easycore_ide::LauncherAction::CloneGitRepo:
                        easycore_ide::enter_empty_workspace(app);
                        deferred_git_clone = true;
                        break;
                    case easycore_ide::LauncherAction::CreateProject:
                        if (!easycore_ide::create_new_project_in_workspace(
                                app, lr.template_kind, lr.project_name, lr.project_dir)) {
                            easycore_ide::enter_empty_workspace(app);
                        } else {
                            easycore_ide::apply_launcher_mobile_package_override(
                                app.project_doc.path_utf8, lr.mobile_package);
                        }
                        break;
                }
            } else {
                easycore_ide::enter_empty_workspace(app);
            }
        }
        if (enter_main_loop) {
#ifdef _WIN32
            ide_placement::State placement;
            auto hwnd = static_cast<HWND>(alg_window_native_handle(win));
            const bool maximize = placement.prepare(hwnd, app.general_settings.window_placement);
            if (maximize && !alg_window_is_maximized(win)) alg_window_toggle_maximize(win);
            else alg_window_show(win);
#else
            alg_window_show(win);
            if (!alg_window_is_maximized(win)) alg_window_toggle_maximize(win);
#endif
            easycore_ide::sync_native_form(app);
            easycore_ide::sync_auto_save_timer(app);
            easycore_ide::sync_mouse_gesture_timer(app);
            if (deferred_open_dialog) {
                easycore_ide::defer_ui_task(app, [&app] {
                    easycore_ide::request_open_eproject_dialog(app);
                });
            } else if (deferred_git_clone) {
                easycore_ide::defer_ui_task(app, [&app] {
                    (void)easycore_ide::open_git_clone_dialog(app, true);
                });
            }
            if (!app.general_settings.onboarding_done && !open_e_path &&
                ec::platform::env_get("EASY_IDE_SKIP_ONBOARDING").empty()) {
                (void)easycore_ide::open_first_run_setup_dialog(app, true);
            }
            rc = alg_run(engine);
#ifdef _WIN32
            if (auto snapshot = placement.capture(hwnd); !snapshot.empty())
                app.general_settings.window_placement = snapshot;
            if (IsWindow(hwnd)) RemoveWindowSubclass(hwnd, ide_placement::State::proc, 2);
#endif
        }
    }

    if (!smoke_startup) {
        easycore_ide::save_ide_ui_state(app);
    }
    easycore_ide::shutdown_ai_panel(app);
    easycore_ide::shutdown_git_panel(app);
    easycore_ide::stop_mouse_gesture_timer(app);
    easycore_ide::stop_async_live_check(app);
    easycore_ide::stop_async_desktop_build(app);
    easycore_ide::stop_plugin_tool_host(app);
    easycore_ide::stop_async_probe_libraries(app);
    if (app.auto_save_timer) {
        alg_timer_cancel(engine, app.auto_save_timer);
        app.auto_save_timer = 0;
        app.auto_save_timer_minutes = 0;
    }
    (void)app.debug_session.stop();
    (void)app.run_session.stop();
    (void)app.android_build.request_stop();
    easycore_ide::universal::reset(app);
    easycore_ide::mobile_designer::reset(app);
    app.fne_host.destroy_all_forms();
    if (app.designer_frame_img) { alg_image_destroy(app.designer_frame_img); app.designer_frame_img = 0; }
    if (app.design_form) { ec_design_form_destroy(app.design_form); app.design_form = nullptr; }
    app.decl_docs.clear();
    easycore_ide::destroy_code_backdrop_resources(app);
    alg_window_destroy(win);
    for (alg_image img : app.icons) if (img) alg_image_destroy(img);
    for (alg_image img : app.icons_light) if (img) alg_image_destroy(img);
    if (app.toolbar_atlas) alg_image_destroy(app.toolbar_atlas);
    alg_engine_destroy(engine);
    return rc;
}
