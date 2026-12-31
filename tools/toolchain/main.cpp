#include "manager.h"
#include "../../branding/product.h"
#include "../../branding/window_icon.h"
#include "../setup/shell.h"
#include <windows.h>
#include <shellapi.h>
#include <objbase.h>
#include <algui/algui_extras.h>
#include <algorithm>
#include <atomic>
#include <mutex>
#include <thread>

namespace tc {
namespace {
constexpr unsigned all = Windows | Linux | Android | Harmony | Git;
constexpr int width = 764, height = 614;
constexpr alg_color ink{24, 41, 69, 255}, muted{79, 99, 129, 255}, white{255, 255, 255, 255},
    accent{28, 88, 216, 255}, green{15, 122, 89, 255}, amber{163, 83, 11, 255};

struct Options {
    fs::path root, preview;
    unsigned selected = all;
    bool check{}, install{};
};

unsigned parse_selection(std::wstring_view list) {
    unsigned flags = 0;
    for (;;) {
        auto next = list.find(L',');
        auto target = list.substr(0, next);
        if (target == L"windows")
            flags |= Windows;
        else if (target == L"linux")
            flags |= Linux;
        else if (target == L"android")
            flags |= Android;
        else if (target == L"harmony")
            flags |= Harmony;
        else if (target == L"git")
            flags |= Git;
        else
            return 0;
        if (next == list.npos) return flags;
        list.remove_prefix(next + 1);
    }
}

std::vector<Component> scan(const fs::path &root) {
    std::vector<Component> result;
    scan_desktop(root, result);
    scan_android(root, result);
    scan_harmony(root, result);
    for (auto &row : result) {
        if (row.ready && fs::path(row.detail).is_absolute())
            row.detail = fs::path(row.detail).lexically_normal().make_preferred().wstring();
    }
    return result;
}

std::wstring report(const std::vector<Component> &items, unsigned flags, bool missingOnly) {
    std::wstring result;
    for (auto &item : items) {
        if (!(item.platforms & flags) || (missingOnly && (item.ready || !item.installable))) continue;
        if (missingOnly)
            result += L"• " + item.name + L"\n";
        else
            result += (item.ready ? L"✓  " : L"–  ") + item.name + L"    " + item.detail + L"\n\n";
    }
    return result;
}

struct Sandbox {
    HANDLE guard{};
    fs::path path;
    Sandbox() {
        guard = CreateMutexW(nullptr, FALSE, L"Local\\OpenEasy.InstallToolchain");
        if (!guard || GetLastError() == ERROR_ALREADY_EXISTS) {
            if (guard) CloseHandle(guard);
            throw std::runtime_error("另一窗口正在安装工具链，请稍后重新检测。");
        }
        try {
            GUID guid{};
            wchar_t id[40]{};
            if (FAILED(CoCreateGuid(&guid)) || !StringFromGUID2(guid, id, 40))
                throw std::runtime_error("无法创建下载任务。");
            path = fs::temp_directory_path() / (std::wstring(L"OpenEasy-") + id);
            if (!fs::create_directory(path)) throw std::runtime_error("临时目录已存在。");
        } catch (...) {
            CloseHandle(guard);
            throw;
        }
    }
    ~Sandbox() {
        std::error_code ec;
        fs::remove_all(path, ec);
        CloseHandle(guard);
    }
};

// Re-probe between installers. One VS or sdkmanager invocation can satisfy multiple rows.
void provision(const Context &ctx, unsigned selected) {
    auto items = scan(ctx.root);
    while (!ctx.cancelled()) {
        auto it = std::ranges::find_if(
            items, [=](auto &item) { return !item.ready && item.installable && (item.platforms & selected); });
        if (it == items.end()) return;
        ctx.log(L"正在准备 " + it->name);
        if (it->platforms == Android)
            install_android(ctx, *it);
        else if (it->platforms == Harmony)
            install_harmony(ctx, *it);
        else
            install_desktop(ctx, *it);
        if (ctx.cancelled()) return;
        auto updated = scan(ctx.root);
        if (std::ranges::any_of(updated, [&](auto &row) {
                return row.id == it->id && (row.platforms & selected) && !row.ready;
            }))
            throw std::runtime_error(
                utf8(L"尚未检测到 " + it->name + L"，请检查安装结果，必要时重启后重新检测。"));
        items = std::move(updated);
    }
}

struct App {
    Options opt;
    std::vector<Component> items;
    alg_engine engine{};
    alg_window win{};
    HWND hwnd{};
    alg_widget root{}, windows{}, linuxBox{}, android{}, harmonyBox{}, gitBox{}, mirror{}, ndk{}, table{}, prog{},
        headline{}, message{}, install{}, refresh{}, detail{};
    std::thread worker;
    std::atomic<bool> cancelled{}, done{};
    std::atomic<float> prog_val{-1.0f};
    float anim_phase = 0.0f;
    std::mutex lock;
    std::wstring current, error, shown;
    unsigned missing{}, available{};

    alg_widget label(alg_rect r, const char *text, float size, alg_color color, int weight = 400) {
        auto w = alg_label_create(root, &r, text);
        alg_widget_set_font_size(w, size);
        alg_widget_set_font_weight(w, weight);
        alg_widget_set_text_align(w, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
        alg_widget_set_style_color_all(w, ALG_STYLE_TEXT_COLOR, color);
        return w;
    }

    alg_widget check(alg_rect r, const char *name, bool value) {
        auto w = alg_widget_create_ex(root, ALGUI_CLASS_CHECK_BOX, &r);
        alg_widget_set_text(w, name);
        algui_check_box_set_checked(w, value);
        alg_widget_set_style_color_all(w, ALG_STYLE_TEXT_COLOR, ink);
        return w;
    }

    alg_widget button(alg_rect r, const char *name, bool primary = false) {
        auto w = alg_button_create(root, &r, name);
        alg_button_theme t{sizeof(t)};
        alg_button_get_default_theme(&t);
        t.radius = 6;
        t.bg_gradient_begin.a = t.bg_gradient_end.a = 0;
        t.border_width = primary ? 0.f : 1.f;
        for (int i = 0; i < ALG_STATE_COUNT; ++i) {
            bool hover = i == ALG_STATE_HOVER, down = i == ALG_STATE_PRESSED;
            t.bg[i] = primary ? (down    ? alg_color{13, 59, 169, 255}
                                 : hover ? alg_color{52, 114, 246, 255}
                                         : accent)
                              : (down    ? alg_color{212, 230, 255, 255}
                                 : hover ? alg_color{237, 246, 255, 255}
                                         : white);
            t.border[i] = {194, 208, 227, 255};
            t.text[i] = primary ? white : ink;
        }
        alg_button_set_theme(w, &t);
        alg_widget_on_click(w, [](alg_widget w, void *p) { static_cast<App *>(p)->click(w); }, this);
        return w;
    }

    void paint(alg_widget owner, alg_canvas *c, float w) {
        auto text = [&](alg_rect r, const std::wstring &s, alg_color color, int weight = 400) {
            alg_canvas_draw_text_weighted(c, owner, utf8(s).c_str(), &r, color, ALG_ALIGN_LEFT,
                                          ALG_VALIGN_MIDDLE, weight);
        };
        alg_rect head{0, 0, w, 31};
        alg_canvas_fill_round_rect(c, &head, 5, {239, 244, 251, 255});
        text({14, 0, 196, 31}, L"组件", muted, 600);
        text({224, 0, 374, 31}, L"位置或安装说明", muted, 600);
        text({620, 0, 80, 31}, L"状态", muted, 600);
        float y = 31;
        auto fit_detail = [](const std::wstring &src, int max_cols) {
            int cols = 0;
            size_t cut = src.size();
            for (size_t i = 0; i < src.size(); ++i) {
                int cw = (src[i] > 127) ? 2 : 1;
                if (cols + cw > max_cols - 2) {
                    cut = i;
                    break;
                }
                cols += cw;
            }
            if (cut == src.size()) return src;
            // 本地路径保留末尾文件名，说明文字直接省略末尾
            if (src.find(L'\\') != std::wstring::npos || src.find(L'/') != std::wstring::npos) {
                std::wstring tail;
                int tcols = 0;
                for (size_t i = src.size(); i-- > 0;) {
                    int cw = (src[i] > 127) ? 2 : 1;
                    if (tcols + cw > max_cols - 16) break;
                    tcols += cw;
                    tail.insert(tail.begin(), src[i]);
                }
                std::wstring head;
                int hcols = 0;
                for (wchar_t ch : src) {
                    int cw = (ch > 127) ? 2 : 1;
                    if (hcols + cw > 14) break;
                    hcols += cw;
                    head.push_back(ch);
                }
                return head + L"…" + tail;
            }
            return src.substr(0, cut) + L"…";
        };
        for (auto &item : items) {
            if (!(item.platforms & opt.selected)) continue;
            auto s = fit_detail(item.detail, 45);
            text({14, y, 206, 32}, item.name, ink, 500);
            alg_rect dclip{224, y, 384, 32};
            alg_canvas_push_clip_rect(c, &dclip);
            text({224, y, 384, 32}, s, muted);
            alg_canvas_pop_clip(c);
            auto color = item.ready ? green : amber;
            alg_rect dot{621, y + 13, 7, 7};
            alg_canvas_fill_ellipse(c, &dot, color);
            text({635, y, 72, 32},
                 item.ready         ? L"已就绪"
                 : item.installable ? L"待安装"
                                    : L"需修复",
                 color, 500);
            y += 32;
            alg_rect line{0, y - 1, w, 1};
            alg_canvas_fill_rect(c, &line, {232, 237, 244, 255});
        }
    }

    void create() {
        alg_rect top{0, 0, width, 71};
        auto banner = algui_paint_box_create(root, &top);
        algui_paint_box_set_paint_cb(
            banner,
            [](alg_widget, alg_canvas *c, float w, float h, void *) {
                alg_rect r{0, 0, w, h};
                alg_canvas_fill_round_rect_gradient(c, &r, 0, {15, 33, 69, 255}, {28, 85, 178, 255}, 1);
            },
            nullptr);
        label({28, 11, 244, 48}, "工具链管理器", 24, white, 700);
        auto logo = label({547, 14, 187, 40}, OE_PRODUCT, 16, {201, 224, 255, 255}, 600);
        alg_widget_set_text_align(logo, ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE);
        windows = check({28, 84, 94, 34}, "Windows", (opt.selected & Windows) != 0);
        linuxBox = check({126, 84, 96, 34}, "Linux x64", (opt.selected & Linux) != 0);
        android = check({226, 84, 86, 34}, "Android", (opt.selected & Android) != 0);
        harmonyBox = check({316, 84, 120, 34}, "鸿蒙 (实验性)", (opt.selected & Harmony) != 0);
        gitBox = check({440, 84, 52, 34}, "Git", (opt.selected & Git) != 0);
        ndk = button({496, 84, 78, 33}, "选择 NDK");
        mirror = check({582, 84, 154, 34}, "优先使用国内镜像", true);
        alg_rect body{28, 130, width - 56, 354};
        table = algui_paint_box_create(root, &body);
        alg_widget_set_font_size(table, 13);
        algui_paint_box_set_paint_cb(
            table,
            [](alg_widget owner, alg_canvas *c, float w, float, void *p) {
                static_cast<App *>(p)->paint(owner, c, w);
            },
            this);
        alg_rect pr{28, 496, width - 56, 14};
        prog = alg_widget_create_ex(root, ALGUI_CLASS_PROGRESS_BAR, &pr);
        algui_progress_bar_set_progress(prog, 0.0f);
        alg_widget_set_visible(prog, 0);
        headline = label({}, "", 15, ink, 600);
        message = label({28, 549, 337, 48}, "", 13, muted);
        alg_widget_set_text_wrap(message, 1);
        detail = button({380, 551, 98, 39}, "查看详情");
        refresh = button({488, 551, 98, 39}, "重新检测");
        install = button({596, 550, 140, 41}, "安装缺项", true);
        alg_window_on_close_request(
            win,
            [](alg_window, void *p) -> int32_t {
                auto &self = *static_cast<App *>(p);
                if (!self.worker.joinable()) return 1;
                self.stop();
                return 0;
            },
            this);
        update();
    }

    void update() {
        missing = available = 0;
        unsigned total = 0;
        for (auto &item : items) {
            if (!(item.platforms & opt.selected)) continue;
            ++total;
            if (!item.ready) {
                ++missing;
                if (item.installable) ++available;
            }
        }
        auto count = std::to_string(total - missing) + " / " + std::to_string(total) + " 项已就绪";
        if (missing) count += "，还缺 " + std::to_string(missing) + " 项";
        const alg_rect summary = missing ? alg_rect{28, 521, 685, 25} : alg_rect{28, 550, 337, 41};
        alg_widget_set_bounds(headline, &summary);
        alg_widget_set_text(headline, total ? count.c_str() : "请勾选编译目标");
        alg_widget_set_text(message, available ? "只下载所选平台缺少的工具，完成后清理临时包。"
                                     : missing ? "请查看详情，按提示修复本机配置。"
                                               : "");
        alg_widget_set_text(install, available ? "安装缺项" : "完成");
        alg_widget_set_enabled(detail, total != 0);
        alg_widget_set_visible(ndk, (opt.selected & Android) != 0);
        alg_widget_set_visible(mirror, (opt.selected & (Android | Git)) != 0);
        alg_window_invalidate(win);
    }

    unsigned selection() const {
        return (algui_check_box_is_checked(windows) ? unsigned(Windows) : 0) |
               (algui_check_box_is_checked(linuxBox) ? unsigned(Linux) : 0) |
               (algui_check_box_is_checked(android) ? unsigned(Android) : 0) |
               (algui_check_box_is_checked(harmonyBox) ? unsigned(Harmony) : 0) |
               (algui_check_box_is_checked(gitBox) ? unsigned(Git) : 0);
    }

    void begin() {
        if (!available || worker.joinable()) return;
        auto prompt = L"将下载并安装以下缺项\n\n" + report(items, opt.selected, true) +
                      L"\n部分安装程序需要管理员权限或单独确认许可。";
        if (MessageBoxW(hwnd, prompt.c_str(), L"安装工具链", MB_OKCANCEL | MB_ICONINFORMATION) != IDOK) return;
        bool useMirror = algui_check_box_is_checked(mirror);
        for (auto w : {windows, linuxBox, android, harmonyBox, gitBox, mirror, ndk, refresh, detail})
            alg_widget_set_enabled(w, 0);
        alg_widget_set_text(headline, "正在配置工具链");
        alg_widget_set_text(install, "停止安装");
        alg_widget_set_text(message, "正在检查本机组件…");
        prog_val.store(-1.0f);
        anim_phase = 0.05f;
        algui_progress_bar_set_progress(prog, 0.05f);
        alg_widget_set_visible(prog, 1);
        alg_window_invalidate(win);
        cancelled = done = false;
        current.clear();
        error.clear();
        shown.clear();
        worker = std::thread([this, useMirror] {
            auto hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            try {
                Sandbox temp;
                Context ctx{opt.root,
                            temp.path,
                            [this](const auto &s) {
                                std::lock_guard guard(lock);
                                current = s;
                            },
                            useMirror,
                            [this] { return cancelled.load(); },
                            [this](float p) { prog_val.store(p); }};
                provision(ctx, opt.selected);
            } catch (const std::exception &e) {
                error = wide(e.what());
            }
            if (SUCCEEDED(hr)) CoUninitialize();
            done = true;
        });
    }

    void stop() {
        cancelled = true;
        alg_widget_set_text(headline, "正在停止，请先完成或关闭已打开的安装程序。");
        alg_widget_invalidate(headline);
    }
    void reload() {
        try {
            items = scan(opt.root);
        } catch (const std::exception &e) {
            MessageBoxW(hwnd, wide(e.what()).c_str(), L"检测未完成", MB_ICONWARNING);
        }
        update();
    }
    void click(alg_widget w) {
        if (worker.joinable()) {
            if (w == install) stop();
            return;
        }
        opt.selected = selection();
        update();
        if (w == ndk) select_ndk(hwnd, opt.root);
        if (w == ndk || w == refresh) reload();
        if (w == detail)
            MessageBoxW(hwnd, report(items, opt.selected, false).c_str(), L"工具链检测结果", MB_OK);
        if (w == install) {
            if (available)
                begin();
            else
                alg_window_request_close(win);
        }
    }
    void tick() {
        if (!worker.joinable()) {
            if (auto flags = selection(); flags != opt.selected) {
                opt.selected = flags;
                update();
            }
            if (opt.install) {
                opt.install = false;
                begin();
            }
            return;
        }
        if (!done) {
            const float pv = prog_val.load();
            if (pv >= 0.0f) {
                const float clamped = std::clamp(pv, 0.0f, 1.0f);
                algui_progress_bar_set_progress(prog, clamped);
                if (!cancelled.load()) {
                    const int pct = static_cast<int>(clamped * 100.0f + 0.5f);
                    const std::string title = "正在配置工具链（" + std::to_string(pct) + "%）";
                    alg_widget_set_text(headline, title.c_str());
                }
            } else {
                // 等待连接/解压等无字节总量的阶段，缓步推进避免看起来像卡死
                anim_phase += 0.025f;
                if (anim_phase > 0.92f) anim_phase = 0.08f;
                algui_progress_bar_set_progress(prog, anim_phase);
            }
            std::lock_guard guard(lock);
            if (shown != current) {
                shown = current;
                alg_widget_set_text(message, utf8(shown).c_str());
                alg_widget_invalidate(message);
            }
            return;
        }
        worker.join();
        algui_progress_bar_set_progress(prog, (!cancelled && error.empty()) ? 1.0f : 0.0f);
        alg_widget_set_visible(prog, 0);
        for (auto w : {windows, linuxBox, android, harmonyBox, gitBox, mirror, ndk, refresh})
            alg_widget_set_enabled(w, 1);
        reload();
        if (cancelled && missing)
            alg_widget_set_text(message, "已停止，已安装的组件保留。");
        else if (!cancelled && !error.empty())
            MessageBoxW(hwnd, error.c_str(), L"安装未完成", MB_ICONWARNING);
    }
};

void write_cli_stdout(std::string_view data) {
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    bool attached = false;
    if (!h || h == INVALID_HANDLE_VALUE || GetFileType(h) == FILE_TYPE_UNKNOWN) {
        attached = AttachConsole(ATTACH_PARENT_PROCESS) != 0;
        if (attached) {
            SetConsoleOutputCP(CP_UTF8);
            h = GetStdHandle(STD_OUTPUT_HANDLE);
        }
    }
    if (h && h != INVALID_HANDLE_VALUE) {
        DWORD written{};
        WriteFile(h, data.data(), DWORD(data.size()), &written, nullptr);
    }
    if (attached) FreeConsole();
}

std::string toolchain_usage_utf8() {
    return std::string(OE_PRODUCT " 工具链管理器 (easy_toolchain " OE_VERSION ")\n") +
           "用法:\n"
           "  easy_toolchain                                   启动图形界面检查与安装工具链\n"
           "  easy_toolchain --check [--select <目标>] [--root <目录>]\n"
           "                                                   命令行只读探测各平台工具链就绪状态（0=全就绪，1=存在缺失）\n"
           "  easy_toolchain --install [--select <目标>] [--root <目录>]\n"
           "                                                   打开界面并自动开始安装所选平台缺失组件\n"
           "  easy_toolchain --preview <输出.png> [--root <目录>]\n"
           "                                                   离线渲染界面预览图并退出\n"
           "选项:\n"
           "  --select <目标>   逗号分隔：windows,linux,android,harmony,git（--check 默认全部；界面默认 windows,git）\n"
           "  --root <目录>     指定 OpenEasy 安装根目录（默认自动按程序位置推导）\n"
           "  -h, --help        显示本帮助信息\n";
}

int start(int argc, wchar_t **argv) {
    App app;
    wchar_t path[32768]{};
    DWORD n = GetModuleFileNameW(nullptr, path, DWORD(std::size(path)));
    if (!n || n >= std::size(path)) return 2;
    auto &opt = app.opt;
    opt.root = fs::path(path).parent_path().parent_path();
    bool hasSelect = false;
    for (int i = 1; i < argc; ++i) {
        std::wstring_view arg = argv[i];
        if (arg == L"-h" || arg == L"--help" || arg == L"/?") {
            write_cli_stdout(toolchain_usage_utf8());
            return 0;
        }
        if (arg == L"--check")
            opt.check = true;
        else if (arg == L"--select" && i + 1 < argc) {
            opt.selected = parse_selection(argv[++i]);
            hasSelect = true;
        } else if (arg == L"--root" && i + 1 < argc) {
            std::wstring_view val = argv[++i];
            if (val.empty()) return 2;
            opt.root = fs::absolute(fs::path(val)).lexically_normal();
        } else if (arg == L"--install")
            opt.install = true;
        else if (arg == L"--preview" && i + 1 < argc)
            opt.preview = argv[++i];
        else
            return 2;
    }
    if (!hasSelect) opt.selected = opt.check ? all : unsigned(Windows | Git);
    if (!opt.selected || (int(opt.install) + opt.check + !opt.preview.empty() > 1)) return 2;
    app.items = scan(opt.root);
    if (opt.check) {
        write_cli_stdout(utf8(report(app.items, opt.selected, false)));
        return std::ranges::any_of(app.items,
                                   [&](auto &item) { return (item.platforms & opt.selected) && !item.ready; })
                   ? 1
                   : 0;
    }
    alg_engine_desc ed{sizeof(ed), "Microsoft YaHei UI", 14};
    app.engine = alg_engine_create(&ed);
    if (!app.engine) return 3;
    alg_window_desc desc{sizeof(desc), OE_IDE "工具链管理器", width, height, ALG_WINDOW_FIXED_SIZE, 0};
    if (algui_extras_register(app.engine) <= 0 || !(app.win = alg_window_create(app.engine, &desc))) {
        alg_engine_destroy(app.engine);
        return 3;
    }
    app.hwnd = static_cast<HWND>(alg_window_native_handle(app.win));
    apply_product_icon(app.hwnd);
    app.root = alg_window_root(app.win);
    alg_window_set_background_color(app.win, white);
    app.create();
    int result = 4;
    if (!opt.preview.empty())
        result = alg_window_render_to_png(app.win, utf8(opt.preview.wstring()).c_str(), width, height) ? 0 : 5;
    else if (alg_timer_start(
                 app.engine, 80, 80, [](alg_engine, alg_timer, void *p) { static_cast<App *>(p)->tick(); },
                 &app)) {
        alg_window_show(app.win);
        result = alg_run(app.engine);
    }
    app.cancelled = true;
    if (app.worker.joinable()) app.worker.join();
    alg_engine_destroy(app.engine);
    return result;
}
} // namespace
} // namespace tc

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    auto hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    int argc{};
    auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    int rc = 2;
    try {
        if (argv) rc = tc::start(argc, argv);
    } catch (const std::exception &e) {
        if (argv && std::find(argv, argv + argc, std::wstring_view(L"--check")) == argv + argc)
            MessageBoxW(nullptr, tc::wide(e.what()).c_str(), L"工具链管理器", MB_ICONWARNING);
    }
    LocalFree(argv);
    if (SUCCEEDED(hr)) CoUninitialize();
    return rc;
}
