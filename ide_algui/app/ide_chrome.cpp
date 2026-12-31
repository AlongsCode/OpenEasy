#include "../../branding/product.h"
#include "ide_ai_panel.hpp"
#include "ide_app.hpp"
#include "ide_core/ide_lib_hint_table.hpp"
#include "ide_core/ide_text_utils.hpp"
#include "ide_universal_designer.hpp"
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#include <chrono>
#include <thread>
#endif

namespace easycore_ide {

#ifdef _WIN32
static std::vector<HWND> snapshot_top_windows() {
    std::vector<HWND> out;
    ::EnumWindows(
        [](HWND h, LPARAM lp) -> BOOL {
            auto* v = reinterpret_cast<std::vector<HWND>*>(lp);
            if (!::IsWindowVisible(h)) return TRUE;
            wchar_t text[256] = {0};
            if (::GetWindowTextW(h, text, 256) <= 0) return TRUE;
            if (v->size() < 512u) v->push_back(h);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&out));
    return out;
}

static void force_foreground_window(HWND h, HWND expected_fg) {
    if (h == nullptr || !::IsWindow(h)) return;
    const HWND fg = ::GetForegroundWindow();
    if (expected_fg != nullptr && fg != expected_fg) return;
    if (::IsIconic(h)) ::ShowWindow(h, SW_RESTORE);
    if (::SetForegroundWindow(h)) return;
    const DWORD fg_tid = fg != nullptr ? ::GetWindowThreadProcessId(fg, nullptr) : 0;
    const DWORD cur_tid = ::GetCurrentThreadId();
    if (fg_tid != 0 && fg_tid != cur_tid) ::AttachThreadInput(cur_tid, fg_tid, TRUE);
    ::BringWindowToTop(h);
    ::SetForegroundWindow(h);
    if (fg_tid != 0 && fg_tid != cur_tid) ::AttachThreadInput(cur_tid, fg_tid, FALSE);
}

// 将外部打开的目标窗口置前（仅在 IDE 仍为前台且匹配目标进程/新开的资源管理器或主窗口时触发，避免误抢无关后台窗口）。
static void bring_new_window_to_front(DWORD launched_pid, std::vector<HWND> before, HWND ide_hwnd,
                                      std::wstring fallback_title) {
    const DWORD self_pid = ::GetCurrentProcessId();
    std::thread([launched_pid, before = std::move(before), ide_hwnd, fallback_title = std::move(fallback_title),
                 self_pid]() {
        for (int attempt = 0; attempt < 25; ++attempt) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            const HWND fg = ::GetForegroundWindow();
            if (fg != ide_hwnd) return;
            struct Ctx {
                const std::vector<HWND>* before;
                DWORD launched_pid;
                DWORD self_pid;
                HWND ide_hwnd;
                const std::wstring* fallback;
                HWND found;
            } ctx{&before, launched_pid, self_pid, ide_hwnd, &fallback_title, nullptr};
            ::EnumWindows(
                [](HWND h, LPARAM lp) -> BOOL {
                    auto* c = reinterpret_cast<Ctx*>(lp);
                    if (h == c->ide_hwnd || !::IsWindowVisible(h)) return TRUE;
                    DWORD pid = 0;
                    ::GetWindowThreadProcessId(h, &pid);
                    if (pid == 0 || pid == c->self_pid) return TRUE;
                    if (c->launched_pid != 0 && pid == c->launched_pid) {
                        if (::GetWindow(h, GW_OWNER) == nullptr) {
                            c->found = h;
                            return FALSE;
                        }
                        return TRUE;
                    }
                    wchar_t text[512] = {0};
                    const int n = ::GetWindowTextW(h, text, 512);
                    if (n <= 0) return TRUE;
                    const bool is_new = std::find(c->before->begin(), c->before->end(), h) == c->before->end();
                    if (!c->fallback->empty()) {
                        wchar_t cls[64] = {0};
                        if (::GetClassNameW(h, cls, 64) && ::lstrcmpW(cls, L"CabinetWClass") == 0 &&
                            (is_new || std::wstring(text, static_cast<size_t>(n)) == *c->fallback)) {
                            c->found = h;
                            return FALSE;
                        }
                        return TRUE;
                    }
                    if (c->launched_pid == 0 && is_new &&
                        ::GetWindow(h, GW_OWNER) == nullptr &&
                        (::GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) == 0) {
                        c->found = h;
                        return FALSE;
                    }
                    return TRUE;
                },
                reinterpret_cast<LPARAM>(&ctx));
            if (ctx.found != nullptr) {
                force_foreground_window(ctx.found, ide_hwnd);
                return;
            }
        }
    }).detach();
}
#endif

// 输出页链接 Ctrl+左键：URL 用默认浏览器打开；路径在资源管理器中打开目录/定位文件，不启动文件本身。
static void open_console_link_target(int32_t kind, const std::string& target) {
    if (target.empty()) return;
#ifdef _WIN32
    const HWND ide_hwnd = ::GetForegroundWindow();
    std::vector<HWND> before = snapshot_top_windows();
    ::AllowSetForegroundWindow(ASFW_ANY);
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
    sei.lpVerb = L"open";
    sei.nShow = SW_SHOWNORMAL;
    std::wstring file;
    std::wstring params;
    std::wstring fallback;
    if (kind == ALGUI_CONSOLE_LINK_URL) {
        std::string url = target;
        auto prefix_ci = [&url](const char* p) {
            const size_t n = std::strlen(p);
            if (url.size() < n) return false;
            for (size_t k = 0; k < n; ++k) {
                char a = url[k], b = p[k];
                if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
                if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
                if (a != b) return false;
            }
            return true;
        };
        if (url.find("://") == std::string::npos && !prefix_ci("mailto:")) {
            url = "http://" + url;
        }
        file = core::utf8_to_fs_path(url).wstring();
    } else {
        std::error_code ec;
        const std::filesystem::path p = core::utf8_to_fs_path(target);
        if (!std::filesystem::exists(p, ec)) return;
        const bool is_dir = std::filesystem::is_directory(p, ec);
        file = L"explorer.exe";
        if (is_dir) {
            params = L"\"" + p.wstring() + L"\"";
            fallback = p.filename().wstring();
            if (fallback.empty()) fallback = p.parent_path().filename().wstring();
        } else {
            params = L"/select,\"" + p.wstring() + L"\"";
            fallback = p.parent_path().filename().wstring();
        }
    }
    sei.lpFile = file.c_str();
    if (!params.empty()) sei.lpParameters = params.c_str();
    DWORD pid = 0;
    if (::ShellExecuteExW(&sei)) {
        if (sei.hProcess != nullptr) {
            pid = ::GetProcessId(sei.hProcess);
            ::CloseHandle(sei.hProcess);
        }
    } else {
        ::ShellExecuteW(nullptr, L"open", file.c_str(), params.empty() ? nullptr : params.c_str(), nullptr,
                        SW_SHOWNORMAL);
    }
    bring_new_window_to_front(pid, std::move(before), ide_hwnd, std::move(fallback));
#endif
}

void show_ide_toast(IdeApp& app, const std::string& msg, int32_t kind) {
    if (!app.window || msg.empty()) return;
    alg_widget root = alg_window_root(app.window);
    if (!root) return;

    static std::vector<alg_widget> s_recent_toasts;
    while (s_recent_toasts.size() >= 3u) {
        algui_toast_dismiss(s_recent_toasts.front());
        s_recent_toasts.erase(s_recent_toasts.begin());
    }

    alg_widget t = algui_toast_show(root, msg.c_str(), kind);
    if (!t) return;
    algui_toast_on_close(t, [](alg_widget closed_w, void* u) {
        auto* list = static_cast<std::vector<alg_widget>*>(u);
        auto it = std::find(list->begin(), list->end(), closed_w);
        if (it != list->end()) list->erase(it);
    }, &s_recent_toasts);
    alg_widget_set_focusable(t, 0);
    alg_widget_set_font_size(t, 12.0f);

    const bool lt = app.light_theme;
    alg_widget_set_style_color_all(t, ALG_STYLE_BACKGROUND,
                                   lt ? alg_color{255, 255, 255, 250} : alg_color{36, 38, 46, 246});
    alg_widget_set_style_color_all(t, ALG_STYLE_BORDER_COLOR,
                                   lt ? alg_color{204, 208, 222, 255} : alg_color{74, 78, 96, 255});
    alg_widget_set_style_color_all(t, ALG_STYLE_TEXT_COLOR,
                                   lt ? alg_color{26, 28, 38, 255} : alg_color{242, 244, 248, 255});
    alg_widget_set_style_number(t, ALG_STYLE_BORDER_RADIUS, 8.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(t, ALGUI_STYLE_TOAST_DURATION, 2000.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(t, ALGUI_STYLE_TOAST_ANIM, 180.0f, ALG_STYLE_ANY_STATE);

    const alg_rect body = alg_widget_get_bounds(root);
    const float text_w = alg_window_measure_text(app.window, t, msg.c_str(), 0.0f).w;
    const float tw = std::clamp(std::ceil(text_w + 36.0f), 168.0f, 320.0f);
    const float th = 36.0f;
    const float tx = std::max(8.0f, body.x + body.w - tw - 14.0f);
    const float ty = std::max(36.0f, body.y + body.h - th - 30.0f);
    const alg_rect r{tx, ty, tw, th};
    alg_widget_set_bounds(t, &r);
    alg_widget_request_frame(t, 16.0f);
    s_recent_toasts.push_back(t);
}


// ---- VS 2026 非模态代码页查找/替换浮动卡片（挂于根容器置顶，不阻塞代码编辑） ------
namespace {

constexpr uint32_t kFindBarMagic = 0x45434642u; // 'ECFB'

struct FindBarWidgetState {
    uint32_t magic = 0;
    IdeApp*  app = nullptr;
};

alg_rect resolve_find_bar_anchor(const IdeApp& app) {
    if (alg_widget ed = app.active_code_editor()) {
        if (alg_widget_is_visible(ed)) {
            const alg_rect eb = alg_widget_get_bounds(ed);
            if (eb.w > 80.0f && eb.h > 40.0f) return eb;
        }
    }
    if (app.doc_tabs && alg_widget_is_visible(app.doc_tabs)) {
        const alg_rect tb = alg_widget_get_bounds(app.doc_tabs);
        if (tb.w > 80.0f && tb.h > 80.0f) {
            return {tb.x, tb.y + 52.0f, tb.w, std::max(40.0f, tb.h - 52.0f)};
        }
    }
    if (app.window) {
        if (alg_widget root = alg_window_root(app.window)) {
            const alg_rect rb = alg_widget_get_bounds(root);
            return {rb.x, rb.y + 84.0f, rb.w, std::max(40.0f, rb.h - 108.0f)};
        }
    }
    return {0.0f, 0.0f, 800.0f, 600.0f};
}

int32_t ALG_CALL find_bar_proc(alg_widget self, int32_t event,
                               const alg_widget_event_info* info, void*) {
    auto* st = static_cast<FindBarWidgetState*>(alg_widget_user_data(self));
    if (!st) return 0;
    if (event == ALG_WE_INIT) {
        new (st) FindBarWidgetState{};
        st->magic = kFindBarMagic;
        return 1;
    }
    if (event == ALG_WE_DESTROY) {
        st->~FindBarWidgetState();
        return 1;
    }
    if (st->magic != kFindBarMagic || !st->app) return 0;
    IdeApp& app = *st->app;
    auto& fb = app.find_bar;

    if (event == ALG_WE_TICK) {
        if (!fb.visible) return 0;
        const float dt = (info && info->delta > 0.0f) ? std::clamp(info->delta, 1.0f, 50.0f) : 16.0f;
        const int32_t active = alg_spring_step(&fb.slide_spring, dt);
        layout_ide_find_bar(app);
        if (app.window) {
            if (alg_widget root = alg_window_root(app.window)) alg_widget_invalidate(root);
        }
        if (active) alg_widget_request_frame(self, 16.0f);
        return active;
    }
    if (event == ALG_WE_POINTER_DOWN || event == ALG_WE_POINTER_DOWN_RIGHT) {
        return 1;
    }
    if (event == ALG_WE_PAINT && info && info->canvas) {
        if (!fb.visible) return 1;
        if (!fb.has_styled || fb.styled_light != app.light_theme) {
            style_ide_find_bar(app);
        }
        const alg_rect anchor = resolve_find_bar_anchor(app);
        if (std::fabs(anchor.x - fb.last_anchor.x) > 0.5f ||
            std::fabs(anchor.y - fb.last_anchor.y) > 0.5f ||
            std::fabs(anchor.w - fb.last_anchor.w) > 0.5f ||
            std::fabs(anchor.h - fb.last_anchor.h) > 0.5f) {
            layout_ide_find_bar(app);
        }
        auto* cv = info->canvas;
        const alg_rect b = alg_widget_get_bounds(self);
        const bool lt = app.light_theme;
        const float t = std::clamp(fb.slide_spring.value, 0.0f, 1.0f);
        const uint8_t sh_a = static_cast<uint8_t>(std::lround((lt ? 44.0f : 124.0f) * t));
        if (sh_a > 2u) {
            alg_canvas_draw_round_rect_shadow(cv, &b, 8.0f, 0.0f, 5.0f, 12.0f, 0.0f,
                                              alg_color{0, 0, 0, sh_a});
        }
        const alg_color card_bg = lt ? alg_color{252, 252, 255, 254} : alg_color{37, 37, 42, 252};
        const alg_color border = lt ? alg_color{204, 208, 222, 255} : alg_color{74, 76, 86, 255};
        const alg_color accent = lt ? alg_color{104, 88, 224, 220} : alg_color{145, 132, 238, 225};
        alg_canvas_fill_round_rect(cv, &b, 8.0f, card_bg);
        alg_canvas_stroke_round_rect(cv, &b, 8.0f, border, 1.0f);

        // 左侧柔和 VS 2026 主题色竖条指示器
        const alg_rect rail{b.x + 3.0f, b.y + 7.0f, 3.0f, std::max(8.0f, b.h - 14.0f)};
        alg_canvas_fill_round_rect(cv, &rail, 1.5f, accent);

        // 第一行选项按钮与导航按钮之间的细分隔线
        if (fb.btn_prev) {
            const alg_rect pb = alg_widget_get_bounds(fb.btn_prev);
            const alg_rect div{pb.x - 4.0f, b.y + 13.0f, 1.0f, 16.0f};
            alg_canvas_fill_rect(cv, &div, lt ? alg_color{218, 220, 230, 255} : alg_color{64, 66, 76, 255});
        }
        return 1;
    }
    return 0;
}

void ensure_find_bar_class_registered(alg_engine engine) {
    static bool registered = false;
    if (registered || !engine) return;
    alg_widget_class cls{};
    cls.struct_size = sizeof(cls);
    cls.class_name_utf8 = "easycore.find_bar";
    cls.user_data_size = sizeof(FindBarWidgetState);
    cls.flags = ALG_WCF_INTERACTIVE;
    cls.cursor = ALG_CURSOR_ARROW;
    cls.proc = find_bar_proc;
    if (alg_widget_class_register(engine, &cls)) {
        registered = true;
    }
}

void style_find_bar_flat_btn(alg_widget btn, bool lt, bool active_toggle, bool danger_close = false) {
    if (!btn) return;
    const alg_color accent_bg = lt ? alg_color{104, 88, 224, 34} : alg_color{145, 132, 238, 62};
    const alg_color accent_bd = lt ? alg_color{104, 88, 224, 190} : alg_color{160, 148, 248, 220};
    const alg_color accent_fg = lt ? alg_color{76, 58, 198, 255} : alg_color{236, 232, 255, 255};
    const alg_color norm_bg = active_toggle ? accent_bg : alg_color{0, 0, 0, 0};
    const alg_color hover_bg = danger_close
        ? (lt ? alg_color{232, 72, 72, 220} : alg_color{196, 56, 56, 225})
        : (active_toggle
            ? (lt ? alg_color{104, 88, 224, 52} : alg_color{145, 132, 238, 86})
            : (lt ? alg_color{230, 232, 242, 255} : alg_color{60, 62, 72, 255}));
    const alg_color press_bg = danger_close
        ? alg_color{176, 42, 42, 255}
        : (lt ? alg_color{214, 218, 232, 255} : alg_color{74, 76, 88, 255});
    const alg_color fg = active_toggle ? accent_fg
        : (lt ? alg_color{46, 50, 64, 255} : alg_color{216, 218, 228, 255});
    const alg_color hover_fg = danger_close ? alg_color{255, 255, 255, 255} : fg;
    const alg_color bd = active_toggle ? accent_bd : alg_color{0, 0, 0, 0};

    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, norm_bg, ALG_STATE_NORMAL);
    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, hover_bg, ALG_STATE_HOVER);
    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, press_bg, ALG_STATE_PRESSED);
    alg_widget_set_style_color(btn, ALG_STYLE_TEXT_COLOR, fg, ALG_STATE_NORMAL);
    alg_widget_set_style_color(btn, ALG_STYLE_TEXT_COLOR, hover_fg, ALG_STATE_HOVER);
    alg_widget_set_style_color(btn, ALG_STYLE_TEXT_COLOR, hover_fg, ALG_STATE_PRESSED);
    alg_widget_set_style_color_all(btn, ALG_STYLE_BORDER_COLOR, bd);
    alg_widget_set_style_number(btn, ALG_STYLE_BORDER_WIDTH, active_toggle ? 1.0f : 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn, ALG_STYLE_PADDING_X, 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn, ALG_STYLE_PADDING_Y, 0.0f, ALG_STYLE_ANY_STATE);
}

void style_find_bar_action_btn(alg_widget btn, bool lt, bool primary) {
    if (!btn) return;
    const alg_color bg = primary
        ? (lt ? alg_color{104, 88, 224, 255} : alg_color{124, 108, 232, 255})
        : (lt ? alg_color{238, 240, 248, 255} : alg_color{54, 56, 66, 255});
    const alg_color hbg = primary
        ? (lt ? alg_color{92, 74, 214, 255} : alg_color{138, 122, 242, 255})
        : (lt ? alg_color{226, 230, 242, 255} : alg_color{66, 68, 80, 255});
    const alg_color pbg = primary
        ? (lt ? alg_color{78, 62, 196, 255} : alg_color{108, 92, 216, 255})
        : (lt ? alg_color{212, 216, 232, 255} : alg_color{78, 80, 94, 255});
    const alg_color fg = primary ? alg_color{255, 255, 255, 255}
        : (lt ? alg_color{34, 38, 52, 255} : alg_color{232, 234, 242, 255});
    const alg_color bd = primary ? alg_color{0, 0, 0, 0}
        : (lt ? alg_color{202, 206, 220, 255} : alg_color{80, 82, 94, 255});

    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, bg, ALG_STATE_NORMAL);
    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, hbg, ALG_STATE_HOVER);
    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, pbg, ALG_STATE_PRESSED);
    alg_widget_set_style_color_all(btn, ALG_STYLE_TEXT_COLOR, fg);
    alg_widget_set_style_color_all(btn, ALG_STYLE_BORDER_COLOR, bd);
    alg_widget_set_style_number(btn, ALG_STYLE_BORDER_WIDTH, primary ? 0.0f : 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn, ALG_STYLE_BORDER_RADIUS, 5.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn, ALG_STYLE_PADDING_X, 6.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn, ALG_STYLE_PADDING_Y, 0.0f, ALG_STYLE_ANY_STATE);
}

void style_find_bar_edit(alg_widget ed, bool lt) {
    if (!ed) return;
    alg_widget_set_style_color_all(ed, ALG_STYLE_BACKGROUND,
                                   lt ? alg_color{255, 255, 255, 255} : alg_color{26, 26, 30, 255});
    alg_widget_set_style_color(ed, ALG_STYLE_BORDER_COLOR,
                               lt ? alg_color{204, 208, 222, 255} : alg_color{72, 74, 86, 255},
                               ALG_STATE_NORMAL);
    alg_widget_set_style_color(ed, ALG_STYLE_BORDER_COLOR,
                               lt ? alg_color{168, 174, 194, 255} : alg_color{100, 102, 118, 255},
                               ALG_STATE_HOVER);
    alg_widget_set_style_color(ed, ALG_STYLE_BORDER_COLOR,
                               lt ? alg_color{104, 88, 224, 255} : alg_color{145, 132, 238, 255},
                               ALG_STATE_FOCUSED);
    alg_widget_set_style_color_all(ed, ALG_STYLE_TEXT_COLOR,
                                   lt ? alg_color{28, 30, 40, 255} : alg_color{238, 240, 246, 255});
    alg_widget_set_style_color_all(ed, ALGUI_STYLE_PLACEHOLDER_COLOR,
                                   lt ? alg_color{142, 146, 162, 255} : alg_color{128, 132, 148, 255});
    alg_widget_set_style_color_all(ed, ALGUI_STYLE_CARET_COLOR,
                                   lt ? alg_color{30, 32, 42, 255} : alg_color{240, 242, 248, 255});
    alg_widget_set_style_color_all(ed, ALGUI_STYLE_SELECTION_COLOR,
                                   lt ? alg_color{173, 214, 255, 185} : alg_color{54, 92, 148, 210});
    alg_widget_set_style_number(ed, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ed, ALG_STYLE_BORDER_RADIUS, 5.0f, ALG_STYLE_ANY_STATE);
}

void ensure_ide_find_bar_created(IdeApp& app) {
    auto& fb = app.find_bar;
    if (fb.host || !app.window || !app.engine) return;
    alg_widget root = alg_window_root(app.window);
    if (!root) return;
    ensure_find_bar_class_registered(app.engine);

    fb.host = alg_widget_create_ex(root, "easycore.find_bar", &kZeroRect);
    if (!fb.host) return;
    if (auto* st = static_cast<FindBarWidgetState*>(alg_widget_user_data(fb.host))) {
        st->app = &app;
    }
    alg_widget_set_clip_children(fb.host, 0);
    alg_spring_init(&fb.slide_spring, 1.0f, 0.16f, 0.88f);

    fb.toggle_btn = alg_button_create(fb.host, &kZeroRect, "▸");
    alg_widget_set_font_size(fb.toggle_btn, 12.0f);
    alg_widget_set_focusable(fb.toggle_btn, 0);
    algui_tooltip_attach(fb.toggle_btn, "展开/折叠替换 (Ctrl+H)");
    alg_widget_on_click(fb.toggle_btn, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        a.find_bar.replace_mode = !a.find_bar.replace_mode;
        alg_widget_set_text(a.find_bar.toggle_btn, a.find_bar.replace_mode ? "▾" : "▸");
        layout_ide_find_bar(a);
        if (a.window) {
            if (alg_widget r = alg_window_root(a.window)) alg_widget_invalidate(r);
        }
        if (a.find_bar.replace_mode && a.find_bar.replace_edit) {
            algui_edit_box_focus(a.find_bar.replace_edit);
        } else if (a.find_bar.find_edit) {
            algui_edit_box_focus(a.find_bar.find_edit);
        }
    }, &app);

    fb.find_edit = alg_widget_create_ex(fb.host, ALGUI_CLASS_EDIT_BOX, &kZeroRect);
    alg_widget_set_font_size(fb.find_edit, 12.5f);
    alg_widget_set_style_number(fb.find_edit, ALGUI_STYLE_SEARCH_MODE, 1.0f, ALG_STYLE_ANY_STATE);
    algui_edit_box_set_placeholder(fb.find_edit, "查找...");
    algui_edit_box_on_change(fb.find_edit, [](alg_widget w, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (a.find_bar.syncing_text) return;
        const char* t = alg_widget_get_text(w);
        update_ide_find_bar_query(a, t ? t : "", true);
    }, &app);
    alg_widget_on_key(fb.find_edit, [](alg_widget, int32_t key, int32_t shift, int32_t ctrl,
                                       int32_t alt, void* u) -> int32_t {
        auto& a = *static_cast<IdeApp*>(u);
        if (key == ALG_KEY_ESCAPE && !ctrl && !alt) {
            close_ide_find_bar(a, true);
            return 1;
        }
        if (key == ALG_KEY_ENTER && !ctrl && !alt) {
            step_ide_find_bar(a, shift == 0);
            return 1;
        }
        if (key == ALG_KEY_TAB && !shift && !ctrl && !alt && a.find_bar.replace_mode && a.find_bar.replace_edit) {
            algui_edit_box_focus(a.find_bar.replace_edit);
            algui_edit_box_select_all(a.find_bar.replace_edit);
            return 1;
        }
        return 0;
    }, &app);

    fb.count_lbl = alg_label_create(fb.host, &kZeroRect, "");
    alg_widget_set_font_size(fb.count_lbl, 11.5f);
    alg_widget_set_text_align(fb.count_lbl, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
    alg_widget_set_focusable(fb.count_lbl, 0);

    fb.btn_case = alg_button_create(fb.host, &kZeroRect, "Aa");
    alg_widget_set_font_size(fb.btn_case, 11.5f);
    alg_widget_set_font_weight(fb.btn_case, 600);
    alg_widget_set_focusable(fb.btn_case, 0);
    algui_tooltip_attach(fb.btn_case, "区分大小写");
    alg_widget_on_click(fb.btn_case, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        a.find_bar.match_case = !a.find_bar.match_case;
        style_ide_find_bar(a);
        const char* t = a.find_bar.find_edit ? alg_widget_get_text(a.find_bar.find_edit) : "";
        update_ide_find_bar_query(a, t ? t : "", true);
    }, &app);

    fb.btn_word = alg_button_create(fb.host, &kZeroRect, "ab");
    alg_widget_set_font_size(fb.btn_word, 11.5f);
    alg_widget_set_font_weight(fb.btn_word, 600);
    alg_widget_set_focusable(fb.btn_word, 0);
    algui_tooltip_attach(fb.btn_word, "全字匹配");
    alg_widget_on_click(fb.btn_word, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        a.find_bar.whole_word = !a.find_bar.whole_word;
        style_ide_find_bar(a);
        const char* t = a.find_bar.find_edit ? alg_widget_get_text(a.find_bar.find_edit) : "";
        update_ide_find_bar_query(a, t ? t : "", true);
    }, &app);

    fb.btn_prev = alg_button_create(fb.host, &kZeroRect, "↑");
    alg_widget_set_font_size(fb.btn_prev, 13.0f);
    alg_widget_set_focusable(fb.btn_prev, 0);
    algui_tooltip_attach(fb.btn_prev, "上一处 (Shift+F3)");
    alg_widget_on_click(fb.btn_prev, [](alg_widget, void* u) {
        step_ide_find_bar(*static_cast<IdeApp*>(u), false);
    }, &app);

    fb.btn_next = alg_button_create(fb.host, &kZeroRect, "↓");
    alg_widget_set_font_size(fb.btn_next, 13.0f);
    alg_widget_set_focusable(fb.btn_next, 0);
    algui_tooltip_attach(fb.btn_next, "下一处 (F3)");
    alg_widget_on_click(fb.btn_next, [](alg_widget, void* u) {
        step_ide_find_bar(*static_cast<IdeApp*>(u), true);
    }, &app);

    fb.btn_close = alg_button_create(fb.host, &kZeroRect, "×");
    alg_widget_set_font_size(fb.btn_close, 14.0f);
    alg_widget_set_focusable(fb.btn_close, 0);
    algui_tooltip_attach(fb.btn_close, "关闭 (Esc)");
    alg_widget_on_click(fb.btn_close, [](alg_widget, void* u) {
        close_ide_find_bar(*static_cast<IdeApp*>(u), true);
    }, &app);

    fb.replace_edit = alg_widget_create_ex(fb.host, ALGUI_CLASS_EDIT_BOX, &kZeroRect);
    alg_widget_set_font_size(fb.replace_edit, 12.5f);
    algui_edit_box_set_placeholder(fb.replace_edit, "替换为...");
    algui_edit_box_on_change(fb.replace_edit, [](alg_widget w, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (a.find_bar.syncing_text) return;
        const char* t = alg_widget_get_text(w);
        a.last_replace_text = t ? t : "";
    }, &app);
    alg_widget_on_key(fb.replace_edit, [](alg_widget, int32_t key, int32_t shift, int32_t ctrl,
                                          int32_t alt, void* u) -> int32_t {
        auto& a = *static_cast<IdeApp*>(u);
        if (key == ALG_KEY_ESCAPE && !ctrl && !alt) {
            close_ide_find_bar(a, true);
            return 1;
        }
        if (key == ALG_KEY_ENTER) {
            if (ctrl && alt) replace_all_from_find_bar(a);
            else replace_current_from_find_bar(a);
            return 1;
        }
        if (key == ALG_KEY_TAB && shift && !ctrl && !alt && a.find_bar.find_edit) {
            algui_edit_box_focus(a.find_bar.find_edit);
            algui_edit_box_select_all(a.find_bar.find_edit);
            return 1;
        }
        return 0;
    }, &app);

    fb.btn_replace = alg_button_create(fb.host, &kZeroRect, "替换");
    alg_widget_set_font_size(fb.btn_replace, 12.0f);
    alg_widget_set_focusable(fb.btn_replace, 0);
    algui_tooltip_attach(fb.btn_replace, "替换当前匹配 (Enter)");
    alg_widget_on_click(fb.btn_replace, [](alg_widget, void* u) {
        replace_current_from_find_bar(*static_cast<IdeApp*>(u));
    }, &app);

    fb.btn_replace_all = alg_button_create(fb.host, &kZeroRect, "全部替换");
    alg_widget_set_font_size(fb.btn_replace_all, 12.0f);
    alg_widget_set_focusable(fb.btn_replace_all, 0);
    algui_tooltip_attach(fb.btn_replace_all, "全部替换并支持单步撤销 (Ctrl+Alt+Enter)");
    alg_widget_on_click(fb.btn_replace_all, [](alg_widget, void* u) {
        replace_all_from_find_bar(*static_cast<IdeApp*>(u));
    }, &app);

    alg_widget_set_visible(fb.host, 0);
    style_ide_find_bar(app);
}

} // namespace

void style_ide_find_bar(IdeApp& app) {
    auto& fb = app.find_bar;
    if (!fb.host) return;
    const bool lt = app.light_theme;
    fb.styled_light = lt;
    fb.has_styled = true;

    style_find_bar_flat_btn(fb.toggle_btn, lt, false);
    style_find_bar_edit(fb.find_edit, lt);
    style_find_bar_edit(fb.replace_edit, lt);
    style_find_bar_flat_btn(fb.btn_case, lt, fb.match_case);
    style_find_bar_flat_btn(fb.btn_word, lt, fb.whole_word);
    style_find_bar_flat_btn(fb.btn_prev, lt, false);
    style_find_bar_flat_btn(fb.btn_next, lt, false);
    style_find_bar_flat_btn(fb.btn_close, lt, false, true);
    style_find_bar_action_btn(fb.btn_replace, lt, false);
    style_find_bar_action_btn(fb.btn_replace_all, lt, true);

    if (fb.count_lbl) {
        const alg_color cnt_col = fb.zero_hits
            ? (lt ? alg_color{204, 46, 46, 255} : alg_color{242, 108, 108, 255})
            : (lt ? alg_color{96, 102, 120, 255} : alg_color{166, 170, 184, 255});
        alg_widget_set_style_color_all(fb.count_lbl, ALG_STYLE_TEXT_COLOR, cnt_col);
    }
    alg_widget_invalidate(fb.host);
}

void layout_ide_find_bar(IdeApp& app) {
    auto& fb = app.find_bar;
    if (!fb.host || !fb.visible) return;
    const alg_rect anchor = resolve_find_bar_anchor(app);
    fb.last_anchor = anchor;

    const float card_w = std::clamp(std::floor(anchor.w - 26.0f), 316.0f, 444.0f);
    const float card_h = fb.replace_mode ? 74.0f : 42.0f;
    const float slide_t = std::clamp(fb.slide_spring.value, 0.0f, 1.0f);
    const float slide_y = std::round((1.0f - slide_t) * -14.0f);
    const float card_x = std::floor(std::max(anchor.x + 8.0f, anchor.x + anchor.w - card_w - 18.0f));
    const float card_y = std::floor(anchor.y + 8.0f + slide_y);

    const alg_rect card{card_x, card_y, card_w, card_h};
    alg_widget_set_bounds(fb.host, &card);

    const float y1 = card_y + 8.0f;
    constexpr float kRowH = 26.0f;
    constexpr float kBtnH = 24.0f;
    const float by1 = y1 + 1.0f;

    // 右侧固定按钮组（从右向左排布）
    float rx = card_x + card_w - 8.0f;
    const auto place_r = [&](alg_widget w, float width, float gap_left) {
        rx -= width;
        if (w) {
            const alg_rect r{rx, by1, width, kBtnH};
            alg_widget_set_bounds(w, &r);
        }
        rx -= gap_left;
    };
    place_r(fb.btn_close, 24.0f, 2.0f);
    place_r(fb.btn_next,  24.0f, 2.0f);
    place_r(fb.btn_prev,  24.0f, 7.0f); // 左侧留出 1px 分隔线空间
    place_r(fb.btn_word,  26.0f, 3.0f);
    place_r(fb.btn_case,  26.0f, 4.0f);
    place_r(fb.count_lbl, 52.0f, 4.0f);

    // 左侧展开/折叠按钮 + 查找输入框
    const float tx = card_x + 10.0f;
    if (fb.toggle_btn) {
        const alg_rect r{tx, y1, 22.0f, kRowH};
        alg_widget_set_bounds(fb.toggle_btn, &r);
    }
    const float ex = tx + 26.0f;
    const float ew = std::max(88.0f, rx - ex);
    if (fb.find_edit) {
        const alg_rect r{ex, y1, ew, kRowH};
        alg_widget_set_bounds(fb.find_edit, &r);
    }

    // 第二行：替换输入框 + 替换 / 全部替换按钮
    const int32_t show_rep = fb.replace_mode ? 1 : 0;
    if (fb.replace_edit) alg_widget_set_visible(fb.replace_edit, show_rep);
    if (fb.btn_replace) alg_widget_set_visible(fb.btn_replace, show_rep);
    if (fb.btn_replace_all) alg_widget_set_visible(fb.btn_replace_all, show_rep);
    if (fb.replace_mode) {
        const float y2 = y1 + kRowH + 6.0f;
        const float rep_btn_w = 56.0f;
        const float rep_all_w = 78.0f;
        const float rep_edit_w = std::max(88.0f, std::min(ew, (card_x + card_w - 8.0f) - ex - rep_btn_w - rep_all_w - 10.0f));
        if (fb.replace_edit) {
            const alg_rect r{ex, y2, rep_edit_w, kRowH};
            alg_widget_set_bounds(fb.replace_edit, &r);
        }
        if (fb.btn_replace) {
            const alg_rect r{ex + rep_edit_w + 6.0f, y2, rep_btn_w, kRowH};
            alg_widget_set_bounds(fb.btn_replace, &r);
        }
        if (fb.btn_replace_all) {
            const alg_rect r{ex + rep_edit_w + 6.0f + rep_btn_w + 4.0f, y2, rep_all_w, kRowH};
            alg_widget_set_bounds(fb.btn_replace_all, &r);
        }
    }
}

void open_ide_find_bar(IdeApp& app, bool replace_mode) {
    if (app.empty_workspace) return;
    ensure_ide_find_bar_created(app);
    auto& fb = app.find_bar;
    if (!fb.host) return;

    alg_widget ed = app.active_code_editor();
    if (!ed || is_active_tab_form(app)) {
        // 若当前在窗体设计页，自动切回最近代码页
        if (app.last_code_tab_index >= 0 &&
            static_cast<size_t>(app.last_code_tab_index) < app.doc_list.size() &&
            app.doc_list[static_cast<size_t>(app.last_code_tab_index)].editor != 0) {
            select_doc_tab(app, app.last_code_tab_index);
        } else if (app.doc_list.size() > 1 && app.doc_list[1].editor != 0) {
            select_doc_tab(app, 1);
        }
        ed = app.active_code_editor();
    }
    if (!ed) return;

    const bool was_visible = fb.visible;
    fb.visible = true;
    if (replace_mode || !was_visible) {
        fb.replace_mode = replace_mode;
    }
    fb.match_case = (app.last_find_flags & ALG_FR_MATCHCASE) != 0u;
    fb.whole_word = (app.last_find_flags & ALG_FR_WHOLEWORD) != 0u;
    if (fb.toggle_btn) alg_widget_set_text(fb.toggle_btn, fb.replace_mode ? "▾" : "▸");

    // 预填光标/选中词或上次查询串
    std::string seed = suggest_find_seed_text(app);
    if (seed.empty()) seed = app.last_find_query;
    if (fb.find_edit) {
        const char* cur_q = alg_widget_get_text(fb.find_edit);
        if (!was_visible || (!seed.empty() && (!cur_q || !cur_q[0]))) {
            fb.syncing_text = true;
            alg_widget_set_text(fb.find_edit, seed.c_str());
            fb.syncing_text = false;
        }
    }
    if (fb.replace_edit && !was_visible && !app.last_replace_text.empty()) {
        fb.syncing_text = true;
        alg_widget_set_text(fb.replace_edit, app.last_replace_text.c_str());
        fb.syncing_text = false;
    }

    if (!was_visible) {
        alg_spring_init(&fb.slide_spring, 0.0f, 0.15f, 0.88f);
        alg_spring_set_target(&fb.slide_spring, 1.0f);
    }
    if (alg_widget_get_bounds(ed).w <= 80.0f && app.window) {
        if (alg_widget root = alg_window_root(app.window)) algui_layout_apply(root);
    }
    alg_widget_set_visible(fb.host, 1);
    style_ide_find_bar(app);
    layout_ide_find_bar(app);
    if (!was_visible) alg_widget_request_frame(fb.host, 16.0f);

    if (replace_mode && was_visible && fb.replace_edit) {
        algui_edit_box_focus(fb.replace_edit);
        algui_edit_box_select_all(fb.replace_edit);
    } else if (fb.find_edit) {
        algui_edit_box_focus(fb.find_edit);
        algui_edit_box_select_all(fb.find_edit);
    }

    const char* q = fb.find_edit ? alg_widget_get_text(fb.find_edit) : "";
    update_ide_find_bar_query(app, q ? q : "", true);
    if (app.window) {
        if (alg_widget root = alg_window_root(app.window)) alg_widget_invalidate(root);
    }
}

void close_ide_find_bar(IdeApp& app, bool return_focus) {
    auto& fb = app.find_bar;
    if (fb.bound_editor) {
        algui_code_editor_set_search_highlight(fb.bound_editor, "", 0, 0, -1, -1, -1, 0);
    }
    if (alg_widget ed = app.active_code_editor(); ed && ed != fb.bound_editor) {
        algui_code_editor_set_search_highlight(ed, "", 0, 0, -1, -1, -1, 0);
    }
    fb.visible = false;
    fb.matches.clear();
    fb.cur_index = -1;
    fb.cur_match = {};
    fb.zero_hits = false;
    fb.count_text.clear();
    if (fb.host) alg_widget_set_visible(fb.host, 0);
    if (return_focus) {
        if (alg_widget ed = app.active_code_editor(); ed && !is_active_tab_form(app)) {
            alg_widget_set_focus(ed);
        }
    }
    if (app.window) {
        if (alg_widget root = alg_window_root(app.window)) alg_widget_invalidate(root);
    }
}

void sync_ide_find_bar_for_active_tab(IdeApp& app) {
    auto& fb = app.find_bar;
    if (!fb.host) return;
    if (!fb.visible) return;
    alg_widget ed = (!app.empty_workspace && !is_active_tab_form(app)) ? app.active_code_editor() : 0;
    if (!ed) {
        close_ide_find_bar(app, false);
        return;
    }
    if (fb.bound_editor && fb.bound_editor != ed) {
        algui_code_editor_set_search_highlight(fb.bound_editor, "", 0, 0, -1, -1, -1, 0);
    }
    layout_ide_find_bar(app);
    const char* q = fb.find_edit ? alg_widget_get_text(fb.find_edit) : "";
    update_ide_find_bar_query(app, q ? q : "", false);
}


// ---- 顶部合并标题栏菜单（F.程序 … H.帮助） ---------------------------------
alg_widget make_popup_menu(IdeApp& app) {
    auto m = alg_widget_create_ex(alg_window_root(app.window), ALGUI_CLASS_MENU, &kZeroRect);
    if (!m) return 0;
    alg_widget_set_font_size(m, 12.0f);
    alg_widget_set_style_number(m, ALGUI_STYLE_MENU_WIDTH, 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(m, ALGUI_STYLE_MENU_ITEM_H, 24.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(m, ALGUI_STYLE_MENU_LEFT_W, 22.0f, ALG_STYLE_ANY_STATE);
    style_ide_popup_menu(m, app.light_theme);
    app.popup_menus.push_back(m);
    return m;
}


void rebuild_recent_files_menu(IdeApp& app) {
    if (!app.recent_menu) return;
    algui_menu_close(app.recent_menu);
    algui_menu_clear(app.recent_menu);
    app.prog_menu_actions.clear();

    auto add_item = [&](int32_t parent_id, const char* text, const char* shortcut,
                        int32_t flags, std::function<void()> fn) -> int32_t {
        const int32_t id = algui_menu_add_item(app.recent_menu, parent_id, text, flags);
        if (id >= 0 && shortcut && shortcut[0]) {
            algui_menu_set_item_shortcut(app.recent_menu, id, shortcut);
        }
        if (id >= 0 && (flags & ALGUI_MENU_ITEM_DISABLED) == 0 && fn) {
            app.prog_menu_actions[id] = std::move(fn);
        }
        return id;
    };

    add_item(-1, "N.新建工程（起始页）...", "Ctrl+Shift+N", 0, [&app]() { request_new_project_page(app); });
    add_item(-1, "O.打开工程...", "Ctrl+O", 0, [&app]() { request_open_eproject_dialog(app); });
    add_item(-1, "打开文本目录工程 (.eproj)...", "", 0, [&app]() { request_open_ez_project_dir_dialog(app); });
    add_item(-1, "S.保存", "Ctrl+S", 0, [&app]() { (void)save_current_project(app, false); });
    add_item(-1, "A.另存为...", "Ctrl+Shift+S", 0, [&app]() { (void)save_current_project(app, true); });
    add_item(-1, "导出为文本目录工程 (.eproj)...", "", 0, [&app]() { request_export_ez_project_dialog(app); });
    add_item(-1, "导出为旧版二进制 .e...", "", 0, [&app]() { request_export_legacy_e_dialog(app); });
    add_item(-1, "B.历史备份与恢复...", "", 0, [&app]() { (void)open_backup_history_dialog(app, true); });
    algui_menu_add_separator(app.recent_menu, -1);
    add_item(-1, "从 GitHub / Gitee 克隆工程...", "", 0, [&app]() { (void)open_git_clone_dialog(app, true); });
    add_item(-1, "发布工程到 GitHub / Gitee...", "", 0, [&app]() { (void)open_git_publish_dialog(app, true); });
    add_item(-1, "Git 账号与身份配置...", "", 0, [&app]() { (void)open_git_accounts_dialog(app, true); });
    algui_menu_add_separator(app.recent_menu, -1);
    add_item(-1, "C.关闭工程", "", 0, [&app]() { close_current_project_cmd(app); });
    add_item(-1, "D.打开工程所在目录", "", 0, [&app]() { open_project_folder_cmd(app); });
    const int32_t recent_sub = algui_menu_add_item(app.recent_menu, -1, "R.最近打开的工程", ALGUI_MENU_ITEM_SUB);
    if (recent_sub >= 0) {
        if (app.recent_files.empty()) {
            algui_menu_add_item(app.recent_menu, recent_sub, "(无最近打开的工程)", ALGUI_MENU_ITEM_DISABLED);
        } else {
            const size_t n = std::min<size_t>(app.recent_files.size(), 10u);
            for (size_t i = 0; i < n; ++i) {
                const std::string path = app.recent_files[i];
                const auto fpath = core::utf8_to_fs_path(path);
                const std::string fname = core::fs_path_to_utf8(fpath.filename());
                std::string disp = std::to_string(i + 1) + ". ";
                if (easy_lang::is_eproj_path(fpath)) {
                    const std::string stem = core::fs_path_to_utf8(fpath.stem());
                    disp += (stem.empty() ? fname : stem) + " [e26]  (" +
                            core::fs_path_to_utf8(fpath.parent_path()) + ")";
                } else if (core::is_ez_project_path(fpath)) {
                    const auto manifest = core::resolve_ez_manifest_path(fpath);
                    const auto root = core::resolve_ez_project_root(fpath);
                    const std::string label = !manifest.empty()
                        ? core::fs_path_to_utf8(manifest.stem())
                        : core::fs_path_to_utf8(root.filename());
                    disp += (label.empty() ? fname : label) + " [e26]  (" +
                            core::fs_path_to_utf8(root) + ")";
                } else if (path.size() <= 54u) {
                    disp += path;
                } else {
                    disp += (fname.empty() ? path : fname) + "  (" +
                            core::fs_path_to_utf8(fpath.parent_path().filename()) + ")";
                }
                add_item(recent_sub, disp.c_str(), "", 0, [&app, path]() {
                    confirm_project_change(app, "打开最近工程", [&app, path]() {
                        request_open_eproject(app, path, true);
                    });
                });
            }
            algui_menu_add_separator(app.recent_menu, recent_sub);
            add_item(recent_sub, "清空最近记录", "", 0, [&app]() {
                app.recent_files.clear();
                if (!app.suppress_mru_persist) {
                    (void)core::save_ide_recent_files({});
                }
                rebuild_recent_files_menu(app);
                log_out(app, ALG_CONSOLE_INFO, "已清空最近打开的文件记录");
                sync_status_and_title(app, "已清空最近打开的文件记录");
            });
        }
    }
    algui_menu_add_separator(app.recent_menu, -1);
    add_item(-1, "U.程序配置...", "", 0, [&app]() { open_program_config_dialog(app, true); });
    algui_menu_add_separator(app.recent_menu, -1);
    add_item(-1, "X.退出", "Alt+F4", 0, [&app]() { request_exit_ide(app); });
    refresh_welcome_recent_list(app);
}


void rebuild_insert_menu(IdeApp& app) {
    alg_widget m_insert = app.insert_menu;
    if (!m_insert) return;
    algui_menu_close(m_insert);
    algui_menu_clear(m_insert);
    app.top_menu_actions[m_insert].clear();
    std::erase_if(app.edit_menu_items, [&](const auto& p) { return p.first == m_insert; });

    auto add_top_item = [&](int32_t parent_id, const char* text, const char* shortcut,
                            int32_t flags, std::function<void()> fn) -> int32_t {
        const int32_t id = algui_menu_add_item(m_insert, parent_id, text, flags);
        if (id >= 0 && shortcut && shortcut[0]) {
            algui_menu_set_item_shortcut(m_insert, id, shortcut);
        }
        if (id >= 0 && fn) {
            app.top_menu_actions[m_insert][id] = std::move(fn);
        }
        return id;
    };
    auto add_edit_item = [&](int32_t parent_id, const char* text, const char* shortcut,
                             int32_t flags, std::function<void()> fn) -> int32_t {
        const int32_t id = add_top_item(parent_id, text, shortcut, flags, std::move(fn));
        if (id >= 0 && !(flags & ALGUI_MENU_ITEM_DISABLED)) {
            app.edit_menu_items.emplace_back(m_insert, id);
            if (app.debug_readonly) algui_menu_set_item_flags(m_insert, id, flags | ALGUI_MENU_ITEM_DISABLED);
        }
        return id;
    };

    app.insert_form_id = add_edit_item(-1, "W.新窗口", "", 0, [&app]() { insert_new_form_cmd(app); });
    const bool page_enabled = app.has_loaded_project && !app.empty_workspace && !app.debug_readonly &&
                              !app.safe_view_only && active_designer(app).supports_pages();
    app.insert_page_id = add_top_item(-1, "P.新建页面", "",
                                      page_enabled ? 0 : ALGUI_MENU_ITEM_DISABLED,
                                      [&app]() { insert_new_form_cmd(app, true); });
    add_edit_item(-1, "N.新子程序", "Ctrl+N", 0, [&app]() { insert_subprogram_cmd(app); });
    add_edit_item(-1, "A.程序集", "", 0, [&app]() { insert_assembly_cmd(app, false); });
    add_edit_item(-1, "C.类模块", "", 0, [&app]() { insert_assembly_cmd(app, true); });
    algui_menu_add_separator(m_insert, -1);
    add_edit_item(-1, "G.全局变量", "Ctrl+G", 0, [&app]() { insert_global_var_cmd(app); });
    add_edit_item(-1, "K.常量", "", 0, [&app]() { insert_constant_cmd(app); });
    add_edit_item(-1, "D.自定义数据类型", "", 0, [&app]() { insert_datatype_cmd(app); });
    add_edit_item(-1, "L.动态库命令", "", 0, [&app]() { insert_dll_cmd(app); });
    algui_menu_add_separator(m_insert, -1);
    add_edit_item(-1, "导入资源...", "", 0, [&app]() { (void)open_batch_import_resources_dialog(app, true); });
    add_top_item(-1, "长文本输入...", "", 0, [&app]() { open_long_text_dialog(app, true); });
    algui_menu_add_separator(m_insert, -1);
    add_top_item(-1, "新建文件夹...", "", 0, [&app]() { create_folder_cmd(app, 0, 0); });
    add_top_item(-1, "T.整理文件夹...", "", 0, [&app]() { open_folder_organize_dialog(app, true); });

    // 支持库插件插入菜单项（按当前启用支持库过滤）
    const auto enabled_stems = core::collect_enabled_library_stems(
        app.sdk_meta, app.has_loaded_project ? &app.project_doc.raw : nullptr);
    const auto plugin_groups = core::collect_enabled_insert_contributions(
        app.meta_catalog, enabled_stems, &app.sdk_meta);
    if (!plugin_groups.empty()) {
        algui_menu_add_separator(m_insert, -1);
        for (const auto& grp : plugin_groups) {
            const int32_t sub_id = algui_menu_add_item(
                m_insert, -1, grp.lib_display_name.c_str(), ALGUI_MENU_ITEM_SUB);
            if (sub_id < 0) continue;
            for (const auto& entry : grp.items) {
                add_edit_item(sub_id, entry.item.label.c_str(), "", 0, [&app, entry]() {
                    (void)open_plugin_insert_template_dialog(app, entry, true);
                });
            }
        }
    }
}


struct IdeApp::PluginToolHostState {
    std::mutex mtx;
    bool       alive = true;
    IdeApp*    app = nullptr;
    alg_engine engine = 0;
};

void stop_plugin_tool_host(IdeApp& app) {
    if (!app.plugin_tool_host) return;
    std::lock_guard<std::mutex> lk(app.plugin_tool_host->mtx);
    app.plugin_tool_host->alive = false;
    app.plugin_tool_host->app = nullptr;
    app.plugin_tool_host->engine = 0;
}

namespace {

std::string build_plugin_tool_file_filter(std::string_view raw_ext, std::string& out_default_ext) {
    out_default_ext.clear();
    std::string ext = core::trim_ascii_str(raw_ext);
    while (!ext.empty() && (ext.front() == '*' || ext.front() == '.')) {
        ext.erase(ext.begin());
    }
    if (ext.empty()) {
        return "所有文件 (*.*)|*.*";
    }
    std::string lower_ext = core::to_lower_ascii(ext);
    out_default_ext = lower_ext;
    std::string label_prefix = lower_ext;
    if (!label_prefix.empty() &&
        label_prefix.front() >= 'a' && label_prefix.front() <= 'z') {
        label_prefix.front() = static_cast<char>(label_prefix.front() - 'a' + 'A');
    }
    return label_prefix + " 文件 (*." + lower_ext + ")|*." + lower_ext + "|所有文件 (*.*)|*.*";
}

void post_plugin_tool_ui(const std::weak_ptr<IdeApp::PluginToolHostState>& weak_host,
                         std::function<void(IdeApp&)> task) {
    if (!task) return;
    auto h = weak_host.lock();
    if (!h) return;
    std::lock_guard<std::mutex> lk(h->mtx);
    if (!h->alive || !h->engine) return;

    struct Payload {
        std::weak_ptr<IdeApp::PluginToolHostState> host;
        std::function<void(IdeApp&)>               fn;
    };
    auto* payload = new Payload{weak_host, std::move(task)};
    auto exec = [](void* u) {
        auto* pl = static_cast<Payload*>(u);
        auto locked = pl->host.lock();
        if (!locked) return;
        IdeApp* app_ptr = nullptr;
        {
            std::lock_guard<std::mutex> lk2(locked->mtx);
            if (!locked->alive || !locked->app) return;
            app_ptr = locked->app;
        }
        defer_ui_task(*app_ptr, [weak = pl->host, fn = std::move(pl->fn)]() mutable {
            auto locked2 = weak.lock();
            if (!locked2) return;
            IdeApp* a2 = nullptr;
            {
                std::lock_guard<std::mutex> lk3(locked2->mtx);
                if (!locked2->alive || !locked2->app) return;
                a2 = locked2->app;
            }
            if (fn) fn(*a2);
        });
    };
    auto release = [](void* u) { delete static_cast<Payload*>(u); };
    if (!alg_engine_post_ex(h->engine, exec, payload, release)) {
        delete payload;
    }
}

void launch_plugin_tool_exec(IdeApp& app,
                             const core::IdePluginToolEntry& entry,
                             const std::string& input_file_path) {
    const std::string app_root_dir = ec::platform::executable_dir();
    const std::string support_lib_dir = app.fne_host.lib_dir_utf8();
    const std::string project_file_path = app.has_loaded_project ? app.project_doc.path_utf8 : std::string{};

    core::IdePluginToolExecPlan plan;
    std::string err;
    if (!core::resolve_plugin_tool_exec_plan(
            entry, app_root_dir, support_lib_dir, project_file_path, input_file_path, plan, err)) {
        log_out(app, ALG_CONSOLE_ERROR,
                "[支持库插件] " + entry.tool.label + " 解析失败: " + err);
        show_ide_toast(app, err, 2);
        return;
    }

    std::string cmd_summary = plan.exe_path;
    for (const auto& a : plan.args) {
        cmd_summary += ' ';
        if (a.find(' ') != std::string::npos || a.find('\t') != std::string::npos) {
            cmd_summary += '"' + a + '"';
        } else {
            cmd_summary += a;
        }
    }
    log_out(app, ALG_CONSOLE_INFO,
            "[支持库插件] 启动 " + entry.lib_display_name + " / " + entry.tool.label +
                ": " + cmd_summary);

    if (!app.plugin_tool_host) {
        app.plugin_tool_host = std::make_shared<IdeApp::PluginToolHostState>();
    }
    {
        std::lock_guard<std::mutex> lk(app.plugin_tool_host->mtx);
        app.plugin_tool_host->alive = true;
        app.plugin_tool_host->app = &app;
        app.plugin_tool_host->engine = app.engine;
    }
    std::weak_ptr<IdeApp::PluginToolHostState> weak_host = app.plugin_tool_host;
    const std::string tool_label = entry.tool.label;
    const bool has_write_project = std::any_of(
        entry.tool.permissions.begin(), entry.tool.permissions.end(),
        [](const std::string& p) { return core::ascii_iequal(core::trim_ascii_sv(p), "writeProject"); });
    const std::string launched_project_path = project_file_path;
    const std::string out_dir_note = plan.out_dir;

    std::thread([weak_host, plan = std::move(plan), tool_label, has_write_project,
                 launched_project_path, out_dir_note]() mutable {
        std::vector<const char*> argv;
        argv.reserve(plan.args.size() + 1u);
        for (const auto& a : plan.args) argv.push_back(a.c_str());
        argv.push_back(nullptr);

        struct LineCtx {
            std::weak_ptr<IdeApp::PluginToolHostState> host;
            std::string                                label;
        } line_ctx{weak_host, tool_label};

        ec_process_line_fn on_line = [](const char* line_utf8, void* user) {
            auto* ctx = static_cast<LineCtx*>(user);
            if (!ctx || !line_utf8) return;
            std::string line(line_utf8);
            const std::string lbl = ctx->label;
            post_plugin_tool_ui(ctx->host, [lbl, line = std::move(line)](IdeApp& a) {
                log_out(a, ALG_CONSOLE_INFO, "[" + lbl + "] " + line);
            });
        };

        int32_t exit_code = -1;
        const int32_t started = ec_process_run_capture(
            plan.exe_path.c_str(),
            argv.data(),
            plan.cwd.empty() ? nullptr : plan.cwd.c_str(),
            on_line,
            &line_ctx,
            &exit_code);

        const std::string exe_path = plan.exe_path;
        post_plugin_tool_ui(
            weak_host,
            [tool_label, exe_path, started, exit_code, has_write_project,
             launched_project_path, out_dir_note](IdeApp& a) {
                if (started == 0) {
                    log_out(a, ALG_CONSOLE_ERROR,
                            "[支持库插件] " + tool_label + " 启动失败: " + exe_path);
                    show_ide_toast(a, tool_label + " 启动失败", 2);
                } else if (exit_code == 0) {
                    std::string done_msg = "[支持库插件] " + tool_label + " 执行完成 (退出码 0)";
                    if (!out_dir_note.empty()) {
                        done_msg += "，输出目录: " + out_dir_note;
                    }
                    log_out(a, ALG_CONSOLE_INFO, done_msg);

                    const bool same_eproj = has_write_project &&
                        a.has_loaded_project &&
                        a.project_doc.project_format == core::ProjectFormat::EzDir &&
                        !a.project_doc.path_utf8.empty() &&
                        a.project_doc.path_utf8 == launched_project_path;
                    if (same_eproj) {
                        if (!a.project_doc.dirty) {
                            log_out(a, ALG_CONSOLE_INFO,
                                    "[支持库插件] 检测到 .eproj 工程目录已写入新文件，正在自动刷新工程...");
                            request_open_eproject(a, a.project_doc.path_utf8, /*prompt_trust=*/false);
                            show_ide_toast(a, tool_label + " 执行成功，已刷新工程", 1);
                        } else {
                            log_out(a, ALG_CONSOLE_INFO,
                                    "[支持库插件] 当前工程存在未保存改动，请保存后重新打开以加载新生成的文件。");
                            show_ide_toast(a, tool_label + " 执行成功（保存后重开工程即可载入新文件）", 1);
                        }
                    } else {
                        show_ide_toast(a, tool_label + " 执行成功", 1);
                    }
                } else {
                    log_out(a, ALG_CONSOLE_ERROR,
                            "[支持库插件] " + tool_label + " 执行失败 (退出码 " +
                                std::to_string(exit_code) + ")");
                    show_ide_toast(a,
                                   tool_label + " 执行失败 (退出码 " + std::to_string(exit_code) + ")",
                                   2);
                }
            });
    }).detach();
}

} // namespace

void run_plugin_tool_cmd(IdeApp& app, const core::IdePluginToolEntry& entry) {
    const std::string ext_trim = core::trim_ascii_str(entry.tool.ext);
    if (!ext_trim.empty()) {
        std::string default_ext;
        const std::string filter = build_plugin_tool_file_filter(ext_trim, default_ext);
        const std::string dlg_title = "选择输入文件 - " + entry.tool.label;
        std::string initial_dir;
        if (app.has_loaded_project && !app.project_doc.path_utf8.empty()) {
            const auto p = core::utf8_to_fs_path(app.project_doc.path_utf8);
            std::error_code ec;
            if (std::filesystem::is_directory(p, ec) && !ec) {
                initial_dir = core::fs_path_to_utf8(p);
            } else if (p.has_parent_path()) {
                initial_dir = core::fs_path_to_utf8(p.parent_path());
            }
        }
        (void)open_ide_file_dialog(
            app,
            ALGUI_FILE_DLG_OPEN,
            dlg_title.c_str(),
            filter.c_str(),
            [&app, entry](const std::string& chosen) {
                if (chosen.empty()) return;
                launch_plugin_tool_exec(app, entry, chosen);
            },
            true,
            0,
            nullptr,
            default_ext.empty() ? nullptr : default_ext.c_str(),
            initial_dir.empty() ? nullptr : initial_dir.c_str());
        return;
    }
    launch_plugin_tool_exec(app, entry, {});
}


void rebuild_tools_menu(IdeApp& app) {
    alg_widget m_tools = app.tools_menu;
    if (!m_tools) return;
    algui_menu_close(m_tools);
    algui_menu_clear(m_tools);
    app.top_menu_actions[m_tools].clear();
    std::erase_if(app.edit_menu_items, [&](const auto& p) { return p.first == m_tools; });

    auto add_top_item = [&](int32_t parent_id, const char* text, const char* shortcut,
                            int32_t flags, std::function<void()> fn) -> int32_t {
        const int32_t id = algui_menu_add_item(m_tools, parent_id, text, flags);
        if (id >= 0 && shortcut && shortcut[0]) {
            algui_menu_set_item_shortcut(m_tools, id, shortcut);
        }
        if (id >= 0 && (flags & ALGUI_MENU_ITEM_DISABLED) == 0 && fn) {
            app.top_menu_actions[m_tools][id] = std::move(fn);
        }
        return id;
    };
    auto add_edit_item = [&](int32_t parent_id, const char* text, const char* shortcut,
                             int32_t flags, std::function<void()> fn) -> int32_t {
        const int32_t id = add_top_item(parent_id, text, shortcut, flags, std::move(fn));
        if (id >= 0 && !(flags & ALGUI_MENU_ITEM_DISABLED)) {
            app.edit_menu_items.emplace_back(m_tools, id);
            if (app.debug_readonly) algui_menu_set_item_flags(m_tools, id, flags | ALGUI_MENU_ITEM_DISABLED);
        }
        return id;
    };

    add_edit_item(-1, "M.菜单编辑器...", "Ctrl+E", 0, [&app]() { open_menu_editor_dialog(app, true); });
    add_edit_item(-1, "L.支持库配置...", "", 0, [&app]() { open_lib_config_dialog(app, true); });
    add_top_item(-1, "支持库包管理...", "", 0, [&app]() { open_pkg_manager_dialog(app, true); });
    add_top_item(-1, "安装新支持库...", "", 0, [&app]() { open_install_lib_dialog(app, true); });
    add_top_item(-1, "O.系统配置...", "", 0, [&app]() { open_sys_config_dialog(app, true); });
    add_top_item(-1, "外观与风格向导...", "", 0, [&app]() { (void)open_first_run_setup_dialog(app, true); });
    add_top_item(-1, "AI 模型设置...", "", 0, [&app]() { (void)open_ai_settings_dialog(app, true); });
#ifdef _WIN32
    add_top_item(-1, "支持库与模块检查器 (EasyLibView)…", "", 0, [&app]() {
        const auto root = ec::platform::executable_dir();
        const auto viewer = root + "\\EasyLibView.exe";
        auto* proc = root.empty() ? nullptr : ec_process_spawn(viewer.c_str(), nullptr, root.c_str(), 0);
        if (proc) ec_process_close(proc);
        else show_ide_toast(app, "无法启动支持库与模块检查器，请检查安装目录中的 EasyLibView.exe。", 2);
    });
    add_top_item(-1, "注册文件关联 (.eproj / .e / .ez / .fne / .ec)", "", 0, [&app]() {
        const auto root = ec::platform::executable_dir();
        const auto viewer = root + "\\EasyLibView.exe";
        const char* argv[] = {"--register-all", nullptr};
        auto* proc = root.empty() ? nullptr : ec_process_spawn(viewer.c_str(), argv, root.c_str(), 0);
        if (proc) {
            ec_process_close(proc);
            show_ide_toast(app, "已注册文件关联 (.eproj / .e / .ez / .fne / .ec)", 1);
        } else {
            show_ide_toast(app, "注册文件关联失败，请检查安装目录中的 EasyLibView.exe。", 2);
        }
    });
    add_top_item(-1, "工具链管理器…", "", 0, [&app]() {
        if (!launch_toolchain_manager(app)) {
            show_ide_toast(app, "无法启动工具链管理器，请检查安装目录中的 tools\\easy_toolchain.exe。", 2);
        }
    });
#endif
    algui_menu_add_separator(m_tools, -1);
    add_edit_item(-1, "易模块管理...", "", 0, [&app]() { open_module_manager_dialog(app, true); });
    add_edit_item(-1, "一键更新全部模块引用", "", 0, [&app]() { reload_all_project_modules_cmd(app); });
    add_edit_item(-1, "缺失模块重定位...", "", 0, [&app]() { open_missing_module_dialog(app, true); });
    add_top_item(-1, "F.在模块及支持库中查找...", "Ctrl+Shift+F", 0, [&app]() { open_lib_module_search_dialog(app, true); });
    algui_menu_add_separator(m_tools, -1);
    add_top_item(-1, "组件模板收藏箱...", "", 0, [&app]() { (void)open_widget_preset_box_dialog(app, true); });
    add_top_item(-1, "屏幕吸管取色...", "Ctrl+Alt+C", 0, [&app]() { (void)open_screen_color_picker_dialog(app, true); });
    add_top_item(-1, "切换右键鼠标手势开关", "", 0, [&app]() {
        app.general_settings.mouse_gestures_enabled = !app.general_settings.mouse_gestures_enabled;
        (void)core::save_ide_general_settings(app.general_settings);
        sync_mouse_gesture_timer(app);
        show_ide_toast(app, app.general_settings.mouse_gestures_enabled
            ? "已启用右键拖拽鼠标手势（←后退 / →前进 / ↓→关闭标签 / ↑切设计代码 / ↓运行）"
            : "已关闭右键鼠标手势");
    });
    add_top_item(-1, "字体选择...", "", 0, [&app]() { open_ide_font_dialog(app, true); });

    // 支持库 Tier-2 工具插件菜单项（按当前启用支持库过滤）
    const auto enabled_stems = core::collect_enabled_library_stems(
        app.sdk_meta, app.has_loaded_project ? &app.project_doc.raw : nullptr);
    const auto tool_groups = core::collect_enabled_tool_contributions(
        app.meta_catalog, enabled_stems, &app.sdk_meta);
    if (!tool_groups.empty()) {
        algui_menu_add_separator(m_tools, -1);
        const int32_t plugins_sub = algui_menu_add_item(
            m_tools, -1, "支持库插件", ALGUI_MENU_ITEM_SUB);
        if (plugins_sub >= 0) {
            for (const auto& grp : tool_groups) {
                const int32_t lib_sub = algui_menu_add_item(
                    m_tools, plugins_sub, grp.lib_display_name.c_str(), ALGUI_MENU_ITEM_SUB);
                if (lib_sub < 0) continue;
                for (const auto& entry : grp.tools) {
                    add_top_item(lib_sub, entry.tool.label.c_str(), "", 0, [&app, entry]() {
                        run_plugin_tool_cmd(app, entry);
                    });
                }
            }
        }
    }
}


void setup_title_menu(IdeApp& app) {
    auto slot = alg_window_title_custom_slot(app.window, 560.0f);
    if (!slot) return;
    const alg_rect b = alg_widget_get_bounds(slot);
    app.menu_bar = alg_widget_create_ex(slot, ALGUI_CLASS_MENU_BAR, &b);
    alg_widget_set_font_size(app.menu_bar, 12.0f);
    alg_widget_set_style_number(app.menu_bar, ALGUI_STYLE_MENU_BAR_PAD, 6.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(app.menu_bar, ALGUI_STYLE_MENU_BAR_GAP, 0.0f, ALG_STYLE_ANY_STATE);
    // 仅顶栏已展开时，移入其他标题立即切换；未激活时仍只高亮。
    alg_widget_set_style_number(app.menu_bar, ALGUI_STYLE_MENU_BAR_HOVER_MS, 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(app.menu_bar, ALGUI_STYLE_MENU_BAR_INSET_Y, 4.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_color_all(app.menu_bar, ALGUI_STYLE_MENU_BAR_LINE, {0, 0, 0, 0});
    alg_widget_set_style_color_all(app.menu_bar, ALGUI_STYLE_MENU_BAR_TEXT, {236, 236, 236, 255});
    alg_widget_set_style_color_all(app.menu_bar, ALGUI_STYLE_MENU_BAR_OPEN_FG, {255, 255, 255, 255});
    alg_widget_set_style_color_all(app.menu_bar, ALGUI_STYLE_MENU_BAR_HOVER, {54, 54, 54, 255});
    alg_widget_set_style_color_all(app.menu_bar, ALGUI_STYLE_MENU_BAR_OPEN_BG, {64, 64, 64, 255});

    app.top_menu_actions.clear();
    app.edit_menu_items.clear();
    auto bind_top_menu_dispatch = [&](alg_widget m) {
        algui_menu_on_pick(m, [](alg_widget mw, int32_t id, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            auto mit = a.top_menu_actions.find(mw);
            if (mit != a.top_menu_actions.end()) {
                auto ait = mit->second.find(id);
                if (ait != mit->second.end() && ait->second) {
                    auto fn = ait->second;
                    fn();
                    return;
                }
            }
            const char* txt = algui_menu_item_text(mw, id);
            log_out(a, ALG_CONSOLE_INFO, std::string("菜单命令: ") + (txt ? txt : ""));
        }, &app);
    };
    auto add_top_item = [&](alg_widget m, int32_t parent_id, const char* text, const char* shortcut,
                            int32_t flags, std::function<void()> fn) -> int32_t {
        const int32_t id = algui_menu_add_item(m, parent_id, text, flags);
        if (id >= 0 && shortcut && shortcut[0]) {
            algui_menu_set_item_shortcut(m, id, shortcut);
        }
        if (id >= 0 && (flags & ALGUI_MENU_ITEM_DISABLED) == 0 && fn) {
            app.top_menu_actions[m][id] = std::move(fn);
        }
        return id;
    };

    // F.程序
    auto add_edit_item = [&](alg_widget m, int32_t parent_id, const char* text, const char* shortcut,
                             int32_t flags, std::function<void()> fn) -> int32_t {
        const int32_t id = add_top_item(m, parent_id, text, shortcut, flags, std::move(fn));
        if (id >= 0 && !(flags & ALGUI_MENU_ITEM_DISABLED)) {
            app.edit_menu_items.emplace_back(m, id);
            if (app.debug_readonly) algui_menu_set_item_flags(m, id, flags | ALGUI_MENU_ITEM_DISABLED);
        }
        return id;
    };

    auto m_prog = make_popup_menu(app);
    app.recent_menu = m_prog;
    algui_menu_on_pick(m_prog, [](alg_widget, int32_t id, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        auto it = a.prog_menu_actions.find(id);
        if (it != a.prog_menu_actions.end() && it->second) {
            auto fn = it->second;
            fn();
        }
    }, &app);
    rebuild_recent_files_menu(app);

    // E.编辑
    auto m_edit = make_popup_menu(app);
    bind_top_menu_dispatch(m_edit);
    add_edit_item(m_edit, -1, "U.撤销", "Ctrl+Z", 0, [&app]() {
        if (is_active_tab_form(app)) (void)designer_undo_cmd(app);
        else if (auto ce = app.active_code_editor()) algui_code_editor_undo(ce);
        sync_toolbar_state(app);
    });
    add_edit_item(m_edit, -1, "R.重复", "Ctrl+Y", 0, [&app]() {
        if (is_active_tab_form(app)) (void)designer_redo_cmd(app);
        else if (auto ce = app.active_code_editor()) algui_code_editor_redo(ce);
        sync_toolbar_state(app);
    });
    algui_menu_add_separator(m_edit, -1);
    add_edit_item(m_edit, -1, "T.剪切", "Ctrl+X", 0, [&app]() { edit_clipboard_cut(app); sync_toolbar_state(app); });
    add_top_item(m_edit, -1, "C.复制", "Ctrl+C", 0, [&app]() { edit_clipboard_copy(app); sync_toolbar_state(app); });
    add_edit_item(m_edit, -1, "P.粘贴", "Ctrl+V", 0, [&app]() { edit_clipboard_paste(app); sync_toolbar_state(app); });
    add_edit_item(m_edit, -1, "D.删除", "Delete", 0, [&app]() { edit_delete_selection(app); sync_toolbar_state(app); });
    add_top_item(m_edit, -1, "A.全选", "Ctrl+A", 0, [&app]() { edit_select_all(app); sync_toolbar_state(app); });
    algui_menu_add_separator(m_edit, -1);
    add_top_item(m_edit, -1, "F.开始寻找...", "Ctrl+F", 0, [&app]() { open_ide_find_bar(app, false); });
    add_top_item(m_edit, -1, "N.查找下一个", "F3", 0, [&app]() { (void)find_in_active_editor_cmd(app, app.active_code_editor(), true); });
    add_top_item(m_edit, -1, "L.查找上一个", "Shift+F3", 0, [&app]() { (void)find_in_active_editor_cmd(app, app.active_code_editor(), false); });
    add_edit_item(m_edit, -1, "H.寻找替换...", "Ctrl+H", 0, [&app]() { open_ide_find_bar(app, true); });
    add_top_item(m_edit, -1, "E.整体搜寻...", "Ctrl+Alt+F", 0, [&app]() { open_global_search_dialog(app, true); });
    add_edit_item(m_edit, -1, "整体搜寻替换...", "Ctrl+Shift+H", 0, [&app]() { (void)open_global_replace_dialog(app, true); });
    algui_menu_add_separator(m_edit, -1);
    add_top_item(m_edit, -1, "G.转到定义", "Ctrl+B", 0, [&app]() { (void)jump_to_definition_cmd(app); });
    add_top_item(m_edit, -1, "J.跳回先前位置", "Ctrl+J", 0, [&app]() { (void)nav_go_back_cmd(app); });
    add_top_item(m_edit, -1, "向前导航", "Ctrl+Shift+J", 0, [&app]() { (void)nav_go_forward_cmd(app); });
    add_top_item(m_edit, -1, "下一条错误", "Alt+F8", 0, [&app]() { (void)jump_adjacent_error_cmd(app, 1); });
    add_top_item(m_edit, -1, "上一条错误", "Alt+Shift+F8", 0, [&app]() { (void)jump_adjacent_error_cmd(app, -1); });
    algui_menu_add_separator(m_edit, -1);
    add_edit_item(m_edit, -1, "K.屏蔽代码行", "Ctrl+K", 0, [&app]() {
        (void)execute_ide_accel_command(app, IDE_CMD_COMMENT_LINES);
    });
    add_edit_item(m_edit, -1, "M.解除屏蔽", "Ctrl+M", 0, [&app]() {
        (void)execute_ide_accel_command(app, IDE_CMD_UNCOMMENT_LINES);
    });
    const int32_t bm_sub = algui_menu_add_item(m_edit, -1, "B.书签", ALGUI_MENU_ITEM_SUB);
    if (bm_sub >= 0) {
        add_top_item(m_edit, bm_sub, "设置或取消书签", "Ctrl+F6", 0, [&app]() {
            toggle_bookmark_cmd(app, app.active_code_editor());
        });
        add_top_item(m_edit, bm_sub, "到后书签", "F6", 0, [&app]() {
            (void)jump_bookmark_cmd(app, app.active_code_editor(), true);
        });
        add_top_item(m_edit, bm_sub, "到前书签", "Shift+F6", 0, [&app]() {
            (void)jump_bookmark_cmd(app, app.active_code_editor(), false);
        });
        algui_menu_add_separator(m_edit, bm_sub);
        add_top_item(m_edit, bm_sub, "书签跳转...", "Ctrl+F7", 0, [&app]() {
            open_bookmark_jump_dialog(app, true);
        });
        add_top_item(m_edit, bm_sub, "清除当前页全部书签", "", 0, [&app]() {
            clear_all_bookmarks_cmd(app, app.active_code_editor());
        });
    }

    // V.查看
    auto m_view = make_popup_menu(app);
    app.view_menu = m_view;
    bind_top_menu_dispatch(m_view);
    app.view_menu_checks = {};
    const auto tb_menu = algui_menu_add_item(m_view, -1, "工具条", ALGUI_MENU_ITEM_SUB);
    auto toggle_dock_slot = [&app](alg_widget slot) {
        if (!app.dock || !slot) return;
        alg_rect rc{};
        const bool shown = algui_dock_pane_rect(app.dock, slot, &rc) != 0;
        algui::DockPane(app.dock).set_pane_visible(slot, !shown);
        sync_toolbar_state(app);
        sync_view_menu_checks(app);
    };
    app.view_menu_checks.std_tb = add_top_item(m_view, tb_menu, "标准工具条", "", ALGUI_MENU_ITEM_CHECK, [&app, toggle_dock_slot]() {
        toggle_dock_slot(app.slot_std_tb);
    });
    app.view_menu_checks.build_tb = add_top_item(m_view, tb_menu, "快速编译工具条", "", ALGUI_MENU_ITEM_CHECK, [&app, toggle_dock_slot]() {
        toggle_dock_slot(app.slot_build_tb);
    });
    app.view_menu_checks.align_tb = add_top_item(m_view, tb_menu, "对齐工具条", "", ALGUI_MENU_ITEM_CHECK, [&app, toggle_dock_slot]() {
        toggle_dock_slot(app.slot_align_tb);
    });
    app.view_menu_checks.statusbar = add_top_item(m_view, tb_menu, "状态条", "", ALGUI_MENU_ITEM_CHECK, [&app]() {
        if (!app.statusbar) return;
        const bool shown = alg_widget_is_visible(app.statusbar) != 0;
        alg_widget_set_visible(app.statusbar, shown ? 0 : 1);
        if (app.root_col) algui_layout_apply(app.root_col);
        if (app.window) alg_widget_invalidate(alg_window_root(app.window));
        sync_view_menu_checks(app);
    });
    algui_menu_add_separator(m_view, tb_menu);
    app.view_menu_checks.work_dock = add_top_item(m_view, tb_menu, "工作夹", "Alt+1", ALGUI_MENU_ITEM_CHECK, [&app]() {
        (void)execute_ide_accel_command(app, IDE_CMD_TOGGLE_WORK_DOCK);
        sync_view_menu_checks(app);
    });
    app.view_menu_checks.status_dock = add_top_item(m_view, tb_menu, "状态夹", "Alt+2", ALGUI_MENU_ITEM_CHECK, [&app]() {
        (void)execute_ide_accel_command(app, IDE_CMD_TOGGLE_STATUS_DOCK);
        sync_view_menu_checks(app);
    });
    app.view_menu_checks.work_and_status = add_top_item(m_view, tb_menu, "工作夹与状态夹", "Alt+3", ALGUI_MENU_ITEM_CHECK, [&app]() {
        (void)execute_ide_accel_command(app, IDE_CMD_TOGGLE_WORK_AND_STATUS_DOCK);
        sync_view_menu_checks(app);
    });
    app.view_menu_checks.toolbox = add_top_item(m_view, tb_menu, "窗口组件箱", "Alt+4", ALGUI_MENU_ITEM_CHECK, [&app]() {
        if (!app.dock || !app.slot_toolbox) return;
        alg_rect rc{};
        const bool shown = algui_dock_pane_rect(app.dock, app.slot_toolbox, &rc) != 0;
        app.toolbox_visible_pref = !shown;
        algui::DockPane(app.dock).set_pane_visible(app.slot_toolbox, !shown);
        if (!shown) algui::DockPane(app.dock).select(app.slot_toolbox);
        sync_toolbar_state(app);
        sync_view_menu_checks(app);
    });
    app.view_menu_checks.ai = add_top_item(m_view, tb_menu, "AI 助手", "Ctrl+Shift+A", ALGUI_MENU_ITEM_CHECK, [&app]() {
        if (!app.dock || !app.slot_ai) return;
        alg_rect rc{};
        const bool shown = algui_dock_pane_rect(app.dock, app.slot_ai, &rc) != 0;
        if (shown) {
            algui::DockPane(app.dock).set_pane_visible(app.slot_ai, false);
        } else {
            show_ai_panel(app, true);
        }
        sync_toolbar_state(app);
        sync_view_menu_checks(app);
    });
    app.view_menu_checks.git = add_top_item(m_view, tb_menu, "版本控制 (Git)", "Ctrl+Shift+G", ALGUI_MENU_ITEM_CHECK, [&app]() {
        if (!app.dock || !app.slot_git) return;
        alg_rect rc{};
        const bool shown = algui_dock_pane_rect(app.dock, app.slot_git, &rc) != 0;
        if (shown) {
            algui::DockPane(app.dock).set_pane_visible(app.slot_git, false);
        } else {
            show_git_panel(app);
        }
        sync_toolbar_state(app);
        sync_view_menu_checks(app);
    });
    algui_menu_add_separator(m_view, tb_menu);
    add_top_item(m_view, tb_menu, "恢复默认界面布局", "", 0, [&app]() {
        reset_dock_layout_cmd(app);
    });

    const auto pane_menu = algui_menu_add_item(m_view, -1, "切换面板", ALGUI_MENU_ITEM_SUB);
    add_top_item(m_view, pane_menu, "支持库", "", 0, [&app]() {
        if (app.dock && app.slot_lib) {
            app.dock_work_visible = true;
            algui::DockPane(app.dock).set_pane_visible(app.slot_lib, true).select(app.slot_lib);
            sync_view_menu_checks(app);
        }
    });
    add_top_item(m_view, pane_menu, "程序树", "", 0, [&app]() {
        if (app.dock && app.slot_prog) {
            app.dock_work_visible = true;
            algui::DockPane(app.dock).set_pane_visible(app.slot_prog, true).select(app.slot_prog);
            sync_view_menu_checks(app);
        }
    });
    add_top_item(m_view, pane_menu, "属性", "F4", 0, [&app]() {
        (void)execute_ide_accel_command(app, IDE_CMD_FOCUS_PROP);
        sync_view_menu_checks(app);
    });
    add_top_item(m_view, pane_menu, "版本控制 (Git)", "Ctrl+Shift+G", 0, [&app]() {
        show_git_panel(app);
        sync_view_menu_checks(app);
    });
    algui_menu_add_separator(m_view, pane_menu);
    add_top_item(m_view, pane_menu, "提示", "", 0, [&app]() {
        if (app.dock && app.slot_hint) {
            app.dock_status_visible = true;
            algui::DockPane(app.dock).set_pane_visible(app.slot_hint, true).select(app.slot_hint);
            sync_view_menu_checks(app);
        }
    });
    add_top_item(m_view, pane_menu, "错误列表", "", 0, [&app]() {
        if (app.dock && app.slot_errors) {
            app.dock_status_visible = true;
            algui::DockPane(app.dock).set_pane_visible(app.slot_errors, true).select(app.slot_errors);
            sync_view_menu_checks(app);
        }
    });
    add_top_item(m_view, pane_menu, "输出", "", 0, [&app]() {
        if (app.dock && app.slot_output) {
            app.dock_status_visible = true;
            algui::DockPane(app.dock).set_pane_visible(app.slot_output, true).select(app.slot_output);
            sync_view_menu_checks(app);
        }
    });
    add_top_item(m_view, pane_menu, "查找符号结果", "", 0, [&app]() {
        if (app.dock && app.slot_sym) {
            app.dock_status_visible = true;
            algui::DockPane(app.dock).set_pane_visible(app.slot_sym, true).select(app.slot_sym);
            sync_view_menu_checks(app);
        }
    });

    const auto ui_menu = algui_menu_add_item(m_view, -1, "全平台界面", ALGUI_MENU_ITEM_SUB);
    add_top_item(m_view, ui_menu, "返回设计页", "", 0, [&app]() { open_universal_designer(app); });
    add_top_item(m_view, ui_menu, "桌面预览", "", 0, [&app]() { universal::preview(app, 1); });
    add_top_item(m_view, ui_menu, "手机竖屏预览", "", 0, [&app]() { universal::preview(app, 2); });
    add_top_item(m_view, ui_menu, "手机横屏预览", "", 0, [&app]() { universal::preview(app, 3); });
    add_top_item(m_view, ui_menu, "平板预览", "", 0, [&app]() { universal::preview(app, 4); });
    add_top_item(m_view, ui_menu, "切换触屏模拟", "", 0, [&app]() {
        if (active_designer(app).supports_touch_sim()) universal::toggle_touch_sim(app);
        else show_ide_toast(app, "请先打开全平台程序");
    });
    add_top_item(m_view, ui_menu, "切换自由 / 纵向 / 横向 / 网格布局", "", 0, [&app]() {
        if (active_designer(app).supports_layout_modes()) universal::arrange(app);
    });
    add_top_item(m_view, ui_menu, "布局和样式常量", "", 0, [&app]() {
        if (active_designer(app).kind() == DesignerKind::Universal) open_doc_by_key(app, "code:constants");
    });
    algui_menu_add_separator(m_view, -1);
    app.view_menu_grid_id = add_top_item(m_view, -1, "显示对齐点阵", "", ALGUI_MENU_ITEM_CHECK, [&app]() {
        toggle_design_grid_cmd(app);
    });
    if (app.view_menu_grid_id >= 0) {
        algui_menu_set_item_check(m_view, app.view_menu_grid_id, app.show_grid ? 1 : 0);
    }
    app.view_menu_tray_id = add_top_item(m_view, -1, "不可视组件独立托盘", "", ALGUI_MENU_ITEM_CHECK, [&app]() {
        toggle_nonvisual_tray_cmd(app);
    });
    if (app.view_menu_tray_id >= 0) {
        algui_menu_set_item_check(m_view, app.view_menu_tray_id, app.general_settings.nonvisual_component_tray ? 1 : 0);
    }
    add_top_item(m_view, -1, "切换组件箱视图 (列表/图标/平铺)", "", 0, [&app]() { cycle_toolbox_mode(app); });
    add_top_item(m_view, -1, "全部折叠子程序与流程块", "", 0, [&app]() {
        if (auto ce = app.active_code_editor()) algui_code_editor_fold_all(ce, 1);
    });
    add_top_item(m_view, -1, "全部展开代码", "", 0, [&app]() {
        if (auto ce = app.active_code_editor()) algui_code_editor_fold_all(ce, 0);
    });
    algui_menu_add_separator(m_view, -1);
    add_top_item(m_view, -1, "切换暗色 / 亮色主题 (VS 2026)", "", 0, [&app]() { toggle_ide_theme(app); });

    // I.插入
    auto m_insert = make_popup_menu(app);
    bind_top_menu_dispatch(m_insert);
    app.insert_menu = m_insert;
    rebuild_insert_menu(app);

    // R.运行
    auto m_run = make_popup_menu(app);
    app.run_menu = m_run;
    bind_top_menu_dispatch(m_run);
    app.run_menu_start_id = add_top_item(m_run, -1, "S.运行 / 继续", "F5", 0, [&app]() { (void)run_current_project(app); });
    add_top_item(m_run, -1, "O.单步跟踪", "F8", 0, [&app]() { (void)debug_step_cmd(app, core::DebugStepMode::Over); });
    add_top_item(m_run, -1, "I.单步跟踪进入", "Shift+F8", 0, [&app]() { (void)debug_step_cmd(app, core::DebugStepMode::Into); });
    add_top_item(m_run, -1, "U.跟踪返回", "Ctrl+Shift+F8", 0, [&app]() { (void)debug_step_cmd(app, core::DebugStepMode::Out); });
    add_top_item(m_run, -1, "K.执行到光标处", "Ctrl+F8", 0, [&app]() { (void)debug_run_to_cursor_cmd(app); });
    add_top_item(m_run, -1, "E.终止", "Ctrl+F5", 0, [&app]() { stop_running_project(app); });
    algui_menu_add_separator(m_run, -1);
    add_top_item(m_run, -1, "T.设置或清除断点", "F9", 0, [&app]() { toggle_breakpoint_cmd(app, app.active_code_editor()); });
    add_top_item(m_run, -1, "V.查看表达式/变量...", "Shift+F9", 0, [&app]() { open_eval_expr_dialog(app, true); });
    add_top_item(m_run, -1, "A.条件断点...", "Ctrl+F9", 0, [&app]() { open_cond_breakpoint_dialog(app, true); });
    add_top_item(m_run, -1, "C.清除所有断点", "Ctrl+Shift+F9", 0, [&app]() { clear_all_breakpoints_cmd(app, app.active_code_editor()); });
    algui_menu_add_separator(m_run, -1);
    add_top_item(m_run, -1, "G.到现行执行位置", "Ctrl+.", 0, [&app]() {
        (void)execute_ide_accel_command(app, IDE_CMD_GOTO_EXEC_ROW);
    });
    add_top_item(m_run, -1, "N.到运行时错误位置", "", 0, [&app]() {
        if (!debug_goto_error_location_cmd(app)) {
            open_runtime_error_loc_dialog(app, true);
        }
    });
    add_top_item(m_run, -1, "M.跳到指定的运行时错误位置...", "", 0, [&app]() {
        open_runtime_error_loc_dialog(app, true);
    });

    // C.编译
    auto m_build = make_popup_menu(app);
    app.build_menu = m_build;
    bind_top_menu_dispatch(m_build);
    add_edit_item(m_build, -1, "C.编译...", "F7", 0, [&app]() { prompt_and_build_project(app, core::BuildMode::Dynamic); });
    add_edit_item(m_build, -1, "S.静态编译...", "Shift+F7", 0, [&app]() { prompt_and_build_project(app, core::BuildMode::Static); });
    add_edit_item(m_build, -1, "X.静态编译 (x64)...", "Ctrl+Shift+F7", 0, [&app]() { prompt_and_build_project(app, core::BuildMode::Static, 1); });
    app.build_menu_epk_id = add_edit_item(m_build, -1, "P.编译为易包 (.epk)...", "", 0, [&app]() {
        prompt_and_build_project(app, core::BuildMode::Package);
    });
    add_edit_item(m_build, -1, "L.交叉编译 (Linux x64 ELF)...", "", 0, [&app]() { prompt_and_build_project(app, core::BuildMode::Static, 2); });
    add_top_item(m_build, -1, "A.切换默认编译架构 (Windows / Linux / Android)", "", 0, [&app]() { toggle_default_build_arch(app); });
    app.build_menu_android_id = add_edit_item(m_build, -1, "Android 打包设置...", "", 0, [&app]() {
        open_android_settings(app);
    });

    // T.工具
    // TODO: 原版「COM 类型库/OCX -> 支持库」封装工具还没做
    auto m_tools = make_popup_menu(app);
    bind_top_menu_dispatch(m_tools);
    app.tools_menu = m_tools;
    rebuild_tools_menu(app);

    // W.窗口
    auto m_win = make_popup_menu(app);
    bind_top_menu_dispatch(m_win);
    add_top_item(m_win, -1, "切换设计窗 / 代码页", "Ctrl+U", 0, [&app]() { switch_form_and_code_cmd(app); });
    add_top_item(m_win, -1, "切换到设计窗", "", 0, [&app]() { open_doc_by_key(app, "form:0"); });
    add_top_item(m_win, -1, "切换到代码页", "", 0, [&app]() { open_doc_by_key(app, "code:main"); });
    algui_menu_add_separator(m_win, -1);
    add_top_item(m_win, -1, "下一文档标签页", "Ctrl+Tab", 0, [&app]() { (void)cycle_doc_tab_cmd(app, 1); });
    add_top_item(m_win, -1, "上一文档标签页", "Ctrl+Shift+Tab", 0, [&app]() { (void)cycle_doc_tab_cmd(app, -1); });
    algui_menu_add_separator(m_win, -1);
    add_top_item(m_win, -1, "关闭当前标签页", "Ctrl+W", 0, [&app]() { (void)close_current_doc_tab_cmd(app); });
    add_top_item(m_win, -1, "关闭其他标签页", "", 0, [&app]() { (void)close_other_doc_tabs_cmd(app); });
    add_top_item(m_win, -1, "关闭全部标签页", "", 0, [&app]() { (void)close_all_closable_doc_tabs_cmd(app); });
    algui_menu_add_separator(m_win, -1);
    add_top_item(m_win, -1, "恢复默认界面布局", "", 0, [&app]() { reset_dock_layout_cmd(app); });

    // H.帮助
    auto m_help = make_popup_menu(app);
    bind_top_menu_dispatch(m_help);
    add_top_item(m_help, -1, "查看命令/符号文档", "F1", 0, [&app]() { (void)show_context_help_cmd(app); });
    algui_menu_add_separator(m_help, -1);
    add_top_item(m_help, -1, "检查更新...", "", 0, [&app]() { open_update_dialog(app, true); });
    add_top_item(m_help, -1, "更新日志...", "", 0, [&app]() { open_changelog_dialog(app, true); });
    add_top_item(m_help, -1, "A.关于" OE_IDE "...", "", 0, [&app]() { open_about_dialog(app, true); });

    const struct { const char* title; alg_widget menu; } items[] = {
        {"F.程序", m_prog}, {"E.编辑", m_edit}, {"V.查看", m_view}, {"I.插入", m_insert},
        {"R.运行", m_run}, {"C.编译", m_build}, {"T.工具", m_tools},
        {"W.窗口", m_win}, {"H.帮助", m_help},
    };
    for (const auto& it : items) algui_menu_bar_add(app.menu_bar, it.title, it.menu);
    alg_widget_on_focus(app.menu_bar, [](alg_widget, int32_t focused, void* u) {
        if (focused != 0 && u) sync_view_menu_checks(*static_cast<IdeApp*>(u));
    }, &app);
    alg_rect last{};
    if (algui_menu_bar_item_rect(app.menu_bar, static_cast<int32_t>(std::size(items)) - 1, &last)) {
        const float menu_w = std::ceil(last.x - b.x + last.w);
        constexpr float kModGap = 4.0f;
        constexpr float kModW = 54.0f;
        alg_window_title_custom_slot(app.window, menu_w + kModGap + kModW);
        const alg_rect fb = alg_widget_get_bounds(slot);
        const alg_rect mb_rc{fb.x, fb.y, menu_w, fb.h};
        alg_widget_set_bounds(app.menu_bar, &mb_rc);
        const alg_rect mod_rc{fb.x + menu_w + kModGap, fb.y + 4.0f, kModW, std::max(18.0f, fb.h - 8.0f)};
        app.module_quick_btn = alg_button_create(slot, &mod_rc, "模块 ▾");
        if (app.module_quick_btn) {
            alg_widget_set_focusable(app.module_quick_btn, 0);
            style_title_module_quick_button(app);
            algui_tooltip_attach(app.module_quick_btn, "快捷模块面板 (Alt+M)：双击快速引用/添加常用模块，右键管理与打开目录");
            alg_widget_on_click(app.module_quick_btn, [](alg_widget, void* u) {
                toggle_module_quick_dropdown(*static_cast<IdeApp*>(u));
            }, &app);
        }
    }

    // 标题栏右上角（最小化按钮左侧）：
    // 仅有暗/亮两套主题时使用 Motion180 #000 日夜开关；
    // 一旦保存了自定义配色（可选主题 > 2），自动升级为 Motion180 #030 蠕虫分段多主题切换器。
    if (auto title_bar = alg_window_title_part(app.window, ALG_TITLE_BAR)) {
        alg_widget_set_style_number(title_bar, "title-right-reserve", 64.0f, ALG_STYLE_ANY_STATE);
        const alg_rect init_rc{0.0f, 0.0f, 48.0f, 22.0f};
        app.theme_switch = alg_widget_create_ex(title_bar, ALGUI_CLASS_SWITCH, &init_rc);
        if (app.theme_switch) {
            alg_widget_set_focusable(app.theme_switch, 0);
            algui_switch_set_variant(app.theme_switch, ALGUI_SWITCH_DAY_NIGHT);
            algui_switch_snap_on(app.theme_switch, app.light_theme ? 0 : 1);
            algui_tooltip_attach(app.theme_switch, "切换暗色 / 亮色主题（保存自定义配色方案后将自动升级为多主题切换条）");
            alg_widget_on_click(app.theme_switch, [](alg_widget w, void* u) {
                auto& a = *static_cast<IdeApp*>(u);
                const bool want_light = (algui_switch_is_on(w) == 0);
                if (a.light_theme != want_light) {
                    toggle_ide_theme(a);
                }
            }, &app);
        }
        const alg_rect worm_init_rc{0.0f, 0.0f, 168.0f, 22.0f};
        app.theme_worm = alg_widget_create_ex(title_bar, "easycore.theme_worm", &worm_init_rc);
        if (app.theme_worm) {
            alg_widget_set_focusable(app.theme_worm, 0);
            alg_widget_set_visible(app.theme_worm, 0);
            if (auto* st = static_cast<ThemeWormSwitcherState*>(alg_widget_user_data(app.theme_worm))) {
                st->app = &app;
            }
            algui_tooltip_attach(app.theme_worm, "点击切换主题/自定义配色与动态背景，右键打开全部方案菜单");
        }
        sync_title_theme_switcher(app);
    }
}

namespace {

constexpr uint32_t kThemeWormMagic = 0x5457524Du; // "TWRM"

bool is_gif_backdrop_path(std::string_view p) {
    if (p.size() < 4) return false;
    auto lc = [](unsigned char c) {
        return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : static_cast<char>(c);
    };
    const size_t n = p.size();
    return p[n - 4] == '.' && lc(static_cast<unsigned char>(p[n - 3])) == 'g' &&
           lc(static_cast<unsigned char>(p[n - 2])) == 'i' &&
           lc(static_cast<unsigned char>(p[n - 1])) == 'f';
}

alg_color worm_lerp_color(alg_color a, alg_color b, float t) {
    const float u = std::clamp(t, 0.0f, 1.0f);
    auto ch = [u](uint8_t x, uint8_t y) -> uint8_t {
        return static_cast<uint8_t>(std::clamp(
            std::lround(static_cast<float>(x) + (static_cast<float>(y) - static_cast<float>(x)) * u),
            0L, 255L));
    };
    return {ch(a.r, b.r), ch(a.g, b.g), ch(a.b, b.b), ch(a.a, b.a)};
}

alg_color worm_with_alpha(alg_color c, uint8_t a) {
    c.a = a;
    return c;
}

std::string compact_theme_label(const std::string& utf8, int max_cols = 6) {
    if (utf8.empty()) return "自定";
    int cols = 0;
    size_t i = 0;
    while (i < utf8.size()) {
        const unsigned char ch = static_cast<unsigned char>(utf8[i]);
        size_t len = 1;
        int w = 1;
        if ((ch & 0xE0u) == 0xC0u) { len = 2; w = 2; }
        else if ((ch & 0xF0u) == 0xE0u) { len = 3; w = 2; }
        else if ((ch & 0xF8u) == 0xF0u) { len = 4; w = 2; }
        if (i + len > utf8.size()) len = utf8.size() - i;
        if (cols + w > max_cols) {
            // 超宽时保留前缀并追加省略号
            int pcols = 0;
            size_t pi = 0;
            const int budget = std::max(2, max_cols - 1);
            while (pi < utf8.size()) {
                const unsigned char pc = static_cast<unsigned char>(utf8[pi]);
                size_t plen = 1;
                int pw = 1;
                if ((pc & 0xE0u) == 0xC0u) { plen = 2; pw = 2; }
                else if ((pc & 0xF0u) == 0xE0u) { plen = 3; pw = 2; }
                else if ((pc & 0xF8u) == 0xF0u) { plen = 4; pw = 2; }
                if (pi + plen > utf8.size()) plen = utf8.size() - pi;
                if (pcols + pw > budget) break;
                pcols += pw;
                pi += plen;
            }
            return utf8.substr(0, pi) + "…";
        }
        cols += w;
        i += len;
    }
    return utf8;
}

alg_color clamp_pill_color_for_white_text(alg_color c) {
    c.a = 255;
    const float lum = 0.299f * c.r + 0.587f * c.g + 0.114f * c.b;
    if (lum > 158.0f) {
        const float s = 148.0f / lum;
        c.r = static_cast<uint8_t>(std::clamp(std::lround(c.r * s), 0L, 255L));
        c.g = static_cast<uint8_t>(std::clamp(std::lround(c.g * s), 0L, 255L));
        c.b = static_cast<uint8_t>(std::clamp(std::lround(c.b * s), 0L, 255L));
    } else if (lum < 52.0f) {
        c = worm_lerp_color(c, {99, 102, 241, 255}, 0.42f);
    }
    return c;
}

void derive_profile_worm_colors(const core::IdeCodeProfile& prof,
                                alg_color& out_a, alg_color& out_b, alg_color& out_swatch) {
    const bool prof_light = (prof.base == "classic_light");
    core::IdeCodeColorScheme base_preset = core::preset_ide_code_colors(
        prof.base.empty() ? (prof_light ? "classic_light" : "classic_dark") : prof.base,
        prof_light);
    auto pick_col = [](const std::string& primary, const std::string& fallback, alg_color def) -> alg_color {
        uint8_t r = 0, g = 0, b = 0, a = 255;
        if (!primary.empty() && core::parse_ide_hex_color(primary, r, g, b, a)) return {r, g, b, 255};
        if (!fallback.empty() && core::parse_ide_hex_color(fallback, r, g, b, a)) return {r, g, b, 255};
        return def;
    };
    const alg_color kw = pick_col(prof.colors.keyword, base_preset.keyword, {56, 189, 248, 255});
    const alg_color fn = pick_col(prof.colors.function, base_preset.function, {129, 140, 248, 255});
    const alg_color bg = pick_col(prof.colors.background, base_preset.background,
                                  prof_light ? alg_color{245, 245, 248, 255} : alg_color{34, 34, 42, 255});
    out_a = clamp_pill_color_for_white_text(kw);
    out_b = clamp_pill_color_for_white_text(fn);
    const int diff = std::abs(static_cast<int>(out_a.r) - static_cast<int>(out_b.r)) +
                     std::abs(static_cast<int>(out_a.g) - static_cast<int>(out_b.g)) +
                     std::abs(static_cast<int>(out_a.b) - static_cast<int>(out_b.b));
    if (diff < 45) {
        out_b = clamp_pill_color_for_white_text(worm_lerp_color(out_a, {99, 102, 241, 255}, 0.55f));
    }
    // 特征点：如果背景色与纯黑/纯白有明显色彩倾向则展示主强调色，便于一眼区分多套自定义方案
    const int bg_sat = std::max({bg.r, bg.g, bg.b}) - std::min({bg.r, bg.g, bg.b});
    out_swatch = (bg_sat >= 28) ? bg : out_a;
}

int32_t theme_worm_hit_slot(const ThemeWormSwitcherState& st, float local_x, float w) {
    const int32_t n = static_cast<int32_t>(st.slots.size());
    if (n <= 0 || w <= 4.0f) return -1;
    const float pad = 2.0f;
    const float inner_w = std::max(1.0f, w - pad * 2.0f);
    const float rel = local_x - pad;
    if (rel < 0.0f || rel > inner_w) return -1;
    return std::clamp(static_cast<int32_t>(rel / (inner_w / static_cast<float>(n))), 0, n - 1);
}

float theme_worm_preferred_width(const ThemeWormSwitcherState& st) {
    const int32_t n = static_cast<int32_t>(st.slots.size());
    if (n <= 0) return 48.0f;
    const float seg_w = (n <= 3) ? 54.0f : 50.0f;
    return seg_w * static_cast<float>(n) + 4.0f;
}

} // namespace

int32_t ALG_CALL theme_worm_proc(alg_widget self, int32_t event,
                                 const alg_widget_event_info* info, void*) {
    void* raw = alg_widget_user_data(self);
    if (!raw) return 0;
    if (event == ALG_WE_INIT) {
        auto* st = new (raw) ThemeWormSwitcherState();
        st->magic = kThemeWormMagic;
        // Motion180 #030 蠕虫分段：快头慢尾双弹簧，切换时胶囊产生弹性蠕动拉伸与收束
        alg_spring_init(&st->lead, 0.0f, 0.18f, 0.72f);
        alg_spring_init(&st->tail, 0.0f, 0.36f, 0.78f);
        st->from_a = {99, 102, 241, 255};
        st->from_b = {56, 189, 248, 255};
        st->to_a = st->from_a;
        st->to_b = st->from_b;
        return 1;
    }
    auto* st = static_cast<ThemeWormSwitcherState*>(raw);
    if (event == ALG_WE_DESTROY) {
        st->~ThemeWormSwitcherState();
        return 0;
    }
    if (st->magic != kThemeWormMagic || !st->app) return 0;

    if (event == ALG_WE_POINTER_LEAVE) {
        if (st->hover_idx != -1 || st->pressed_idx != -1) {
            st->hover_idx = -1;
            st->pressed_idx = -1;
            alg_widget_invalidate(self);
        }
        return 1;
    }

    if (event == ALG_WE_POINTER_MOVE && info) {
        const alg_rect b = alg_widget_get_bounds(self);
        const int32_t hit = theme_worm_hit_slot(*st, info->x, b.w);
        if (hit != st->hover_idx) {
            st->hover_idx = hit;
            if (hit >= 0 && static_cast<size_t>(hit) < st->slots.size()) {
                const auto& sl = st->slots[static_cast<size_t>(hit)];
                std::string tip = sl.full_name;
                if (sl.has_gif) tip += "（含动态 GIF 背景）";
                else if (sl.has_backdrop) tip += "（含自定义背景图）";
                if (!sl.is_more) tip += " · 右键可查看全部方案";
                algui_tooltip_attach(self, tip.c_str());
            }
            alg_widget_invalidate(self);
        }
        return 1;
    }

    if (event == ALG_WE_POINTER_DOWN && info) {
        const alg_rect b = alg_widget_get_bounds(self);
        st->pressed_idx = theme_worm_hit_slot(*st, info->x, b.w);
        alg_widget_invalidate(self);
        return st->pressed_idx >= 0 ? 1 : 0;
    }

    if (event == ALG_WE_POINTER_UP && info) {
        const alg_rect b = alg_widget_get_bounds(self);
        const int32_t hit = theme_worm_hit_slot(*st, info->x, b.w);
        const int32_t pressed = st->pressed_idx;
        st->pressed_idx = -1;
        alg_widget_invalidate(self);
        if (hit >= 0 && hit == pressed && static_cast<size_t>(hit) < st->slots.size()) {
            const ThemeWormSlot sl = st->slots[static_cast<size_t>(hit)];
            if (sl.is_more) {
                open_title_theme_menu(*st->app, self);
            } else {
                activate_ide_theme_choice(*st->app, sl.id, true);
            }
        }
        return 1;
    }

    if (event == ALG_WE_POINTER_DOWN_RIGHT) {
        st->pressed_idx = -1;
        open_title_theme_menu(*st->app, self);
        return 1;
    }

    if (event == ALG_WE_TICK) {
        const float dt_ms = info ? std::clamp(info->delta, 0.0f, 64.0f) : 16.0f;
        const int32_t m1 = alg_spring_step(&st->lead, dt_ms);
        const int32_t m2 = alg_spring_step(&st->tail, dt_ms);
        if (st->color_t < 1.0f) {
            st->color_t = std::min(1.0f, st->color_t + dt_ms / 220.0f);
        }
        if (st->shimmer_timer > 0.0f) {
            st->shimmer_timer = std::max(0.0f, st->shimmer_timer - dt_ms * 0.001f);
            st->shimmer_phase += dt_ms * 0.0075f;
        }
        alg_widget_invalidate(self);
        return (m1 != 0 || m2 != 0 || st->color_t < 1.0f || st->shimmer_timer > 0.0f) ? 1 : 0;
    }

    if (event != ALG_WE_PAINT || !info || !info->canvas) return 0;

    const int32_t n = static_cast<int32_t>(st->slots.size());
    if (n <= 0) return 1;
    alg_canvas* cv = info->canvas;
    const alg_rect b = alg_widget_get_bounds(self);
    const bool lt = st->app->light_theme;
    const float pad = 2.0f;
    const float r_track = b.h * 0.5f;

    // 1) 胶囊轨道底色与细腻边框
    const alg_color track_bg = lt ? alg_color{226, 227, 236, 255} : alg_color{25, 26, 33, 255};
    const alg_color track_bd = lt ? alg_color{184, 188, 202, 255} : alg_color{66, 69, 82, 255};
    alg_canvas_fill_round_rect(cv, &b, r_track, track_bg);
    alg_canvas_stroke_round_rect(cv, &b, r_track, track_bd, 1.0f);

    const float seg_w = std::max(1.0f, (b.w - pad * 2.0f) / static_cast<float>(n));

    // 2) 悬停槽轻反馈（非当前选中槽）
    if (st->hover_idx >= 0 && st->hover_idx < n && st->hover_idx != st->active_idx) {
        const alg_rect hr{b.x + pad + static_cast<float>(st->hover_idx) * seg_w + 0.5f,
                          b.y + pad, std::max(2.0f, seg_w - 1.0f), std::max(2.0f, b.h - pad * 2.0f)};
        const alg_color hv = lt ? alg_color{210, 212, 225, 195} : alg_color{50, 53, 66, 200};
        alg_canvas_fill_round_rect(cv, &hr, hr.h * 0.5f, hv);
    }

    // 3) Motion180 #030 蠕虫胶囊：快头慢尾双弹簧拉伸 + 纵向弹性微收束
    const float max_pos = static_cast<float>(std::max(0, n - 1));
    const float lo = std::clamp(std::min(st->lead.value, st->tail.value), -0.10f, max_pos + 0.10f);
    const float hi = std::clamp(std::max(st->lead.value, st->tail.value), -0.10f, max_pos + 0.10f);
    const float stretch = std::clamp(hi - lo, 0.0f, 2.0f);
    const float py = pad + std::min(stretch, 1.5f) * 1.15f;
    const alg_rect pill{b.x + pad + lo * seg_w,
                        b.y + py,
                        std::max(seg_w, (hi - lo + 1.0f) * seg_w),
                        std::max(4.0f, b.h - py * 2.0f)};
    const alg_color col_a = worm_lerp_color(st->from_a, st->to_a, st->color_t);
    const alg_color col_b = worm_lerp_color(st->from_b, st->to_b, st->color_t);
    alg_canvas_draw_round_rect_shadow(cv, &pill, pill.h * 0.5f, 0.0f, 1.5f, 4.5f, 0.0f,
                                      worm_with_alpha(col_a, lt ? 84u : 112u));
    alg_canvas_fill_round_rect_gradient(cv, &pill, pill.h * 0.5f, col_a, col_b, 1);

    // 4) 各分段文本、色点与动态 GIF 背景标识点
    const float mid_pos = (lo + hi) * 0.5f;
    const alg_color inactive_ink = lt ? alg_color{78, 82, 98, 255} : alg_color{172, 176, 192, 255};
    const alg_color active_ink{255, 255, 255, 255};
    for (int32_t i = 0; i < n; ++i) {
        const auto& sl = st->slots[static_cast<size_t>(i)];
        const float active = sl.is_more
            ? 0.0f
            : std::clamp(1.0f - std::fabs(mid_pos - static_cast<float>(i)) * 1.35f, 0.0f, 1.0f);
        const float sx = b.x + pad + static_cast<float>(i) * seg_w;
        alg_rect tr{sx, b.y, seg_w, b.h};
        if (sl.is_custom && seg_w >= 40.0f) {
            // 自定义配色左侧绘制小色点，便于多套配色快速辨识
            const float dot_d = 5.0f;
            const alg_rect dot_r{sx + 5.0f, b.y + (b.h - dot_d) * 0.5f, dot_d, dot_d};
            const alg_color dot_col = (active > 0.55f)
                ? worm_lerp_color(sl.swatch, {255, 255, 255, 255}, 0.55f)
                : sl.swatch;
            alg_canvas_fill_round_rect(cv, &dot_r, dot_d * 0.5f, dot_col);
            alg_canvas_stroke_round_rect(cv, &dot_r, dot_d * 0.5f,
                                         active > 0.55f ? alg_color{255, 255, 255, 210}
                                                        : (lt ? alg_color{120, 125, 142, 180}
                                                              : alg_color{220, 224, 240, 130}),
                                         0.8f);
            tr.x += 8.0f;
            tr.w = std::max(8.0f, tr.w - 9.0f);
        }
        alg_canvas_draw_text_sized(cv, self, sl.label.c_str(), &tr,
                                   worm_lerp_color(inactive_ink, active_ink, active),
                                   ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 10.5f);
        if (sl.has_gif) {
            // 动态 GIF 背景在右上角绘一枚呼吸微光小点
            const float pulse = (st->shimmer_timer > 0.0f && i == st->active_idx)
                ? (0.55f + 0.45f * std::sin(st->shimmer_phase))
                : 0.85f;
            const float gp = 3.5f;
            const alg_rect gr{sx + seg_w - gp - 3.5f, b.y + 3.5f, gp, gp};
            const uint8_t ga = static_cast<uint8_t>(std::clamp(std::lround(255.0f * pulse), 90L, 255L));
            alg_canvas_fill_round_rect(cv, &gr, gp * 0.5f,
                                       active > 0.5f ? alg_color{254, 240, 138, ga}
                                                     : alg_color{56, 189, 248, ga});
        }
    }
    return 1;
}

void activate_ide_theme_choice(IdeApp& app, const std::string& choice_id, bool persist) {
    // 离开非亮色的内置暗色方案时记住它，切回「暗」时自动恢复（如海洋深蓝 / VS 2026 暗色）
    if (!app.editor_settings.active_profile() &&
        !app.editor_settings.color_scheme.empty() &&
        app.editor_settings.color_scheme != "classic_light" &&
        core::is_ide_code_scheme(app.editor_settings.color_scheme)) {
        app.last_builtin_dark_scheme = app.editor_settings.color_scheme;
    }

    std::string log_msg;
    if (choice_id == "__dark__") {
        const std::string dark_id =
            (!app.last_builtin_dark_scheme.empty() &&
             app.last_builtin_dark_scheme != "classic_light" &&
             core::is_ide_code_scheme(app.last_builtin_dark_scheme))
                ? app.last_builtin_dark_scheme
                : std::string("classic_dark");
        app.editor_settings.color_scheme = dark_id;
        app.light_theme = false;
        log_msg = "已切换至暗色主题（全部面板、代码配色与背景同步生效）";
    } else if (choice_id == "__light__") {
        app.editor_settings.color_scheme = "classic_light";
        app.light_theme = true;
        log_msg = "已切换至亮色主题（全部面板、代码配色与背景同步生效）";
    } else if (choice_id.rfind("builtin:", 0) == 0) {
        const std::string bid = choice_id.substr(8);
        if (!core::is_ide_code_scheme(bid)) return;
        app.editor_settings.color_scheme = bid;
        if (bid != "classic_light") app.last_builtin_dark_scheme = bid;
        app.light_theme = (bid == "classic_light");
        log_msg = "已切换至内置配色方案：" + bid;
    } else if (choice_id.rfind("custom:", 0) == 0) {
        const std::string pname = choice_id.substr(7);
        const core::IdeCodeProfile* found = nullptr;
        for (const auto& p : app.editor_settings.profiles) {
            if (p.name == pname) {
                found = &p;
                break;
            }
        }
        if (!found) return;
        app.editor_settings.color_scheme = choice_id;
        app.light_theme = (found->base == "classic_light");
        log_msg = "已切换至自定义配色方案：" + found->name;
        if (is_gif_backdrop_path(found->backdrop.path)) log_msg += "（含动态 GIF 背景）";
        else if (!found->backdrop.path.empty()) log_msg += "（含自定义背景图）";
    } else {
        return;
    }

    app.general_settings.light_theme = app.light_theme;
    app.general_settings.light_theme_explicit = true;
    apply_ide_theme(app);
    if (persist && !app.suppress_mru_persist) {
        (void)core::save_ide_editor_settings(app.editor_settings);
        (void)core::save_ide_general_settings(app.general_settings);
    }
    if (!log_msg.empty()) log_out(app, ALG_CONSOLE_INFO, log_msg);
}

void open_title_theme_menu(IdeApp& app, alg_widget anchor) {
    alg_widget m = prepare_context_menu(app);
    if (!m) return;

    const auto* active_prof = app.editor_settings.active_profile();
    const std::string eff_builtin = active_prof
        ? std::string()
        : (app.editor_settings.color_scheme.empty()
               ? (app.light_theme ? std::string("classic_light") : std::string("classic_dark"))
               : app.editor_settings.color_scheme);

    struct BuiltinMenuEntry {
        const char* id;
        const char* label;
        const char* tone;
    };
    static constexpr BuiltinMenuEntry kBuiltins[] = {
        {"classic_dark",  "经典暗色（默认）", "暗底"},
        {"classic_light", "易语言经典浅灰",   "亮底"},
        {"high_contrast", "高对比度深炭黑",   "暗底"},
        {"ocean_blue",    "海洋深蓝",         "暗底"},
        {"vs2026_dark",   "VS 2026 暗色",     "暗底"},
    };
    for (const auto& bi : kBuiltins) {
        const std::string cid = std::string("builtin:") + bi.id;
        const int32_t id = ctx_menu_add(app, -1, bi.label, bi.tone, ALGUI_MENU_ITEM_CHECK, [&app, cid]() {
            activate_ide_theme_choice(app, cid, true);
        });
        if (id >= 0) algui_menu_set_item_check(m, id, (!active_prof && eff_builtin == bi.id) ? 1 : 0);
    }

    if (!app.editor_settings.profiles.empty()) {
        algui_menu_add_separator(m, -1);
        for (const auto& p : app.editor_settings.profiles) {
            std::string lbl = p.name;
            if (is_gif_backdrop_path(p.backdrop.path)) lbl += "  [动态GIF]";
            else if (!p.backdrop.path.empty()) lbl += "  [背景图]";
            const char* tone = (p.base == "classic_light") ? "亮底" : "暗底";
            const std::string cid = "custom:" + p.name;
            const int32_t id = ctx_menu_add(app, -1, lbl.c_str(), tone, ALGUI_MENU_ITEM_CHECK, [&app, cid]() {
                activate_ide_theme_choice(app, cid, true);
            });
            if (id >= 0) algui_menu_set_item_check(m, id, (active_prof && active_prof->name == p.name) ? 1 : 0);
        }
    }

    algui_menu_add_separator(m, -1);
    ctx_menu_add(app, -1, "自定义配色与动态背景图...", "", 0, [&app]() {
        (void)open_dialog_by_name(app, "sys_config_colors", true);
    });

    const alg_rect ab = anchor ? alg_widget_get_bounds(anchor) : alg_rect{0, 0, 0, 0};
    const float px = std::max(8.0f, ab.x);
    const float py = ab.y + ab.h + 4.0f;
    (void)algui_menu_popup(m, px, py);
}

void layout_title_theme_switch(IdeApp& app);

void sync_title_theme_switcher(IdeApp& app) {
    if (!app.theme_worm) {
        layout_title_theme_switch(app);
        return;
    }
    auto* st = static_cast<ThemeWormSwitcherState*>(alg_widget_user_data(app.theme_worm));
    if (!st || st->magic != kThemeWormMagic) {
        layout_title_theme_switch(app);
        return;
    }
    st->app = &app;

    const auto& profiles = app.editor_settings.profiles;
    if (profiles.empty()) {
        // 仅有暗/亮两套主题时保留经典 Motion180 #000 日夜切换开关
        st->slots.clear();
        st->springs_ready = false;
        layout_title_theme_switch(app);
        return;
    }

    const auto* active_prof = app.editor_settings.active_profile();
    std::vector<ThemeWormSlot> next_slots;
    next_slots.reserve(4);

    // 槽 0：暗色
    {
        ThemeWormSlot s;
        s.id = "__dark__";
        s.label = "暗";
        s.full_name = "暗色主题";
        s.accent_a = {99, 102, 241, 255};
        s.accent_b = {59, 130, 246, 255};
        s.swatch = {129, 140, 248, 255};
        s.has_backdrop = !app.editor_settings.backdrop_dark.path.empty();
        s.has_gif = is_gif_backdrop_path(app.editor_settings.backdrop_dark.path);
        next_slots.push_back(std::move(s));
    }
    // 槽 1：亮色
    {
        ThemeWormSlot s;
        s.id = "__light__";
        s.label = "亮";
        s.full_name = "亮色主题";
        s.accent_a = {245, 158, 11, 255};
        s.accent_b = {14, 165, 233, 255};
        s.swatch = {251, 191, 36, 255};
        s.has_backdrop = !app.editor_settings.backdrop_light.path.empty();
        s.has_gif = is_gif_backdrop_path(app.editor_settings.backdrop_light.path);
        next_slots.push_back(std::move(s));
    }

    auto make_custom_slot = [](const core::IdeCodeProfile& p) -> ThemeWormSlot {
        ThemeWormSlot s;
        s.id = "custom:" + p.name;
        s.label = compact_theme_label(p.name, 5);
        s.full_name = "自定义方案：" + p.name;
        derive_profile_worm_colors(p, s.accent_a, s.accent_b, s.swatch);
        s.is_custom = true;
        s.has_backdrop = !p.backdrop.path.empty();
        s.has_gif = is_gif_backdrop_path(p.backdrop.path);
        return s;
    };

    if (profiles.size() <= 2) {
        // 3 项或 4 项主题直接全部平铺在蠕虫分段条里
        for (const auto& p : profiles) next_slots.push_back(make_custom_slot(p));
    } else {
        // >= 3 套自定义配色（总计 >= 5）：展示 暗 | 亮 | 当前(或首个)自定义 | +N▾
        const core::IdeCodeProfile& featured = active_prof ? *active_prof : profiles.front();
        next_slots.push_back(make_custom_slot(featured));
        ThemeWormSlot more;
        more.id = "__more__";
        more.label = "+" + std::to_string(profiles.size() - 1) + "▾";
        more.full_name = "展开全部 " + std::to_string(profiles.size()) + " 套自定义方案与内置配色";
        more.accent_a = {99, 102, 241, 255};
        more.accent_b = {56, 189, 248, 255};
        more.is_more = true;
        next_slots.push_back(std::move(more));
    }

    int32_t target_idx = app.light_theme ? 1 : 0;
    if (active_prof) {
        const std::string want = "custom:" + active_prof->name;
        for (int32_t i = 0; i < static_cast<int32_t>(next_slots.size()); ++i) {
            if (next_slots[static_cast<size_t>(i)].id == want) {
                target_idx = i;
                break;
            }
        }
    }

    const bool changed_slot = (!st->springs_ready) || (target_idx != st->active_idx) ||
                              (st->slots.size() != next_slots.size());
    st->slots = std::move(next_slots);
    st->active_idx = std::clamp(target_idx, 0, static_cast<int32_t>(st->slots.size()) - 1);
    const auto& cur_slot = st->slots[static_cast<size_t>(st->active_idx)];

    if (!st->springs_ready) {
        alg_spring_snap(&st->lead, static_cast<float>(st->active_idx));
        alg_spring_snap(&st->tail, static_cast<float>(st->active_idx));
        st->from_a = st->to_a = cur_slot.accent_a;
        st->from_b = st->to_b = cur_slot.accent_b;
        st->color_t = 1.0f;
        st->shimmer_timer = cur_slot.has_gif ? 1.5f : 0.0f;
        st->springs_ready = true;
        if (st->shimmer_timer > 0.0f) alg_widget_request_frame(app.theme_worm, 0.0f);
    } else if (changed_slot || st->to_a.r != cur_slot.accent_a.r ||
               st->to_a.g != cur_slot.accent_a.g || st->to_a.b != cur_slot.accent_a.b) {
        st->from_a = worm_lerp_color(st->from_a, st->to_a, st->color_t);
        st->from_b = worm_lerp_color(st->from_b, st->to_b, st->color_t);
        st->to_a = cur_slot.accent_a;
        st->to_b = cur_slot.accent_b;
        st->color_t = 0.0f;
        st->shimmer_timer = cur_slot.has_gif ? 1.5f : 0.0f;
        alg_spring_set_target(&st->lead, static_cast<float>(st->active_idx));
        alg_spring_set_target(&st->tail, static_cast<float>(st->active_idx));
        alg_widget_request_frame(app.theme_worm, 0.0f);
    }
    alg_widget_invalidate(app.theme_worm);
    layout_title_theme_switch(app);
}


void layout_title_theme_switch(IdeApp& app) {
    if ((!app.theme_switch && !app.theme_worm) || !app.window) return;
    auto title_bar = alg_window_title_part(app.window, ALG_TITLE_BAR);
    auto min_btn = alg_window_title_part(app.window, ALG_TITLE_MINIMIZE);
    if (!title_bar || !min_btn) return;
    const alg_rect bar_b = alg_widget_get_bounds(title_bar);
    const alg_rect min_b = alg_widget_get_bounds(min_btn);
    constexpr float kSwW = 48.0f;
    constexpr float kSwH = 22.0f;
    float left_limit = 36.0f;
    if (app.module_quick_btn && alg_widget_is_visible(app.module_quick_btn)) {
        const alg_rect mq = alg_widget_get_bounds(app.module_quick_btn);
        left_limit = std::max(left_limit, mq.x + mq.w + 8.0f);
    } else if (app.menu_bar && alg_widget_is_visible(app.menu_bar)) {
        const alg_rect mb = alg_widget_get_bounds(app.menu_bar);
        left_limit = mb.x + mb.w + 8.0f;
    }

    const bool want_worm = app.theme_worm != 0 && !app.editor_settings.profiles.empty();
    float worm_w = 166.0f;
    if (want_worm) {
        if (auto* st = static_cast<ThemeWormSwitcherState*>(alg_widget_user_data(app.theme_worm))) {
            if (st->magic == kThemeWormMagic && !st->slots.empty()) {
                worm_w = theme_worm_preferred_width(*st);
            }
        }
    }
    const float worm_sx = min_b.x - worm_w - 10.0f;
    const bool show_worm = want_worm && (worm_sx >= left_limit);
    const float sw_sx = min_b.x - kSwW - 10.0f;
    const bool show_sw = (!show_worm) && (app.theme_switch != 0) && (sw_sx >= left_limit);
    const float sy = bar_b.y + (bar_b.h - kSwH) * 0.5f;

    if (app.theme_worm) {
        alg_widget_set_visible(app.theme_worm, show_worm ? 1 : 0);
        if (show_worm) {
            const alg_rect rc{worm_sx, sy, worm_w, kSwH};
            alg_widget_set_bounds(app.theme_worm, &rc);
        }
    }
    if (app.theme_switch) {
        alg_widget_set_visible(app.theme_switch, show_sw ? 1 : 0);
        if (show_sw) {
            const alg_rect rc{sw_sx, sy, kSwW, kSwH};
            alg_widget_set_bounds(app.theme_switch, &rc);
        }
    }
    const float reserve = show_worm ? (worm_w + 16.0f) : (show_sw ? (kSwW + 16.0f) : 16.0f);
    alg_widget_set_style_number(title_bar, "title-right-reserve", reserve, ALG_STYLE_ANY_STATE);
}


bool launch_toolchain_manager(IdeApp& app, const char* select_arg) {
    (void)app;
#ifdef _WIN32
    const auto root = ec::platform::executable_dir();
    if (root.empty()) return false;
    const auto manager = root + "\\tools\\easy_toolchain.exe";
    const char* argv_sel[3] = {"--select", select_arg, nullptr};
    auto* proc = ec_process_spawn(manager.c_str(),
                                  (select_arg && select_arg[0]) ? argv_sel : nullptr,
                                  root.c_str(), 0);
    if (!proc) return false;
    ec_process_close(proc);
    return true;
#else
    (void)select_arg;
    return false;
#endif
}


void prompt_and_build_project(IdeApp& app, core::BuildMode mode, int arch_override) {
    if (app.debug_readonly) {
        log_out(app, ALG_CONSOLE_WARN, "请先结束调试，再重新编译工程。");
        return;
    }
    if (!ensure_project_doc_ready(app)) {
        log_out(app, ALG_CONSOLE_ERROR, "无法初始化工程文档");
        return;
    }
    using CT = eobjparse::sections::CompileTarget;
    if (mode == core::BuildMode::Package &&
        app.project_doc.raw.systemInfo.fileType != eobjparse::sections::FileType::Source) {
        log_out(app, ALG_CONSOLE_ERROR, "编译易包 (.epk) 需要源程序 (.e) 工程。");
        sync_status_and_title(app, "编译易包需要源程序 (.e) 工程");
        return;
    }

    const core::BuildArch arch = arch_override >= 0 && arch_override <= 5
        ? static_cast<core::BuildArch>(arch_override) : effective_build_arch(app);
    const std::string def_path = core::default_build_output_path(
        app.project_doc, mode, arch, app.general_settings.default_output_dir);

    // 自检 / 无头模式跳过交互式另存为弹窗，直接沿用默认输出路径
    if (app.suppress_mru_persist) {
        (void)build_current_project(app, mode, def_path, arch_override);
        return;
    }

    const auto tgt = app.project_doc.raw.systemInfo.target;
    const bool is_module = (tgt == CT::WindowsModule || tgt == CT::LinuxModule);
    const bool want_linux_x64 = !is_module && (tgt == CT::LinuxConsole || arch == core::BuildArch::LinuxX64);

    const char* title = "编译输出";
    const char* filters = "可执行程序 (*.exe)|*.exe|所有文件 (*.*)|*.*";
    std::string default_ext = "exe";
    if (mode == core::BuildMode::Package) {
        title = (tgt == CT::LinuxModule || want_linux_x64) ? "编译为 Linux x64 易包 (.epk)"
              : arch == core::BuildArch::X64 ? "编译为 Windows x64 易包 (.epk)"
              : "编译为 Windows x86 易包 (.epk)";
        filters = "易语言易包 (*.epk)|*.epk|所有文件 (*.*)|*.*";
        default_ext = "epk";
    } else if (is_module) {
        title = "编译易语言模块 (.ec)";
        filters = "易语言模块 (*.ec)|*.ec|所有文件 (*.*)|*.*";
        default_ext = "ec";
    } else if (core::is_android_arch(arch)) {
        title = "生成 Android 调试安装包";
        filters = "Android 安装包 (*.apk)|*.apk";
        default_ext = "apk";
    } else if (tgt == CT::AndroidNativeApp) {
        title = "编译安卓原生源码 (.kt)";
        filters = "Kotlin Jetpack Compose 源码 (*.kt)|*.kt|所有文件 (*.*)|*.*";
        default_ext = "kt";
    } else if (tgt == CT::HarmonyNativeApp) {
        title = "编译鸿蒙原生源码 (.ets)";
        filters = "ArkTS/ArkUI 源码 (*.ets)|*.ets|所有文件 (*.*)|*.*";
        default_ext = "ets";
    } else if (want_linux_x64) {
        title = "交叉编译输出 (Linux x64 ELF)";
        filters = "Linux 可执行文件 (*)|*|所有文件 (*.*)|*.*";
        default_ext.clear();
    } else if (tgt == CT::WindowsDll) {
        title = (mode == core::BuildMode::Static) ? "静态编译动态链接库 (.dll)" : "编译动态链接库 (.dll)";
        filters = "动态链接库 (*.dll)|*.dll|所有文件 (*.*)|*.*";
        default_ext = "dll";
    } else {
        title = (mode == core::BuildMode::Static) ? "静态编译可执行程序 (.exe)" : "编译可执行程序 (.exe)";
        filters = "可执行程序 (*.exe)|*.exe|所有文件 (*.*)|*.*";
        default_ext = "exe";
    }

    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path def_p = core::utf8_to_fs_path(def_path);
    std::string init_dir;
    if (!def_p.empty() && def_p.has_parent_path()) {
        fs::path dir = def_p.parent_path();
        while (!dir.empty() && !fs::is_directory(dir, ec)) {
            const fs::path parent = dir.parent_path();
            if (parent == dir) break;
            dir = parent;
        }
        if (!dir.empty() && fs::is_directory(dir, ec)) {
            init_dir = core::fs_path_to_utf8(dir);
        }
    }
    if (init_dir.empty()) {
        init_dir = resolve_ide_file_dialog_dir(app, ALGUI_FILE_DLG_SAVE);
    }
    const std::string init_file = def_p.empty() ? std::string{} : core::fs_path_to_utf8(def_p.filename());

    (void)open_ide_file_dialog(
        app, ALGUI_FILE_DLG_SAVE, title, filters,
        [&app, mode, arch_override, default_ext](const std::string& raw_chosen) {
            std::string chosen = raw_chosen;
            if (!default_ext.empty() && core::utf8_to_fs_path(chosen).extension().empty()) {
                chosen += "." + default_ext;
            }
            defer_ui_task(app, [&app, mode, chosen, arch_override]() {
                (void)build_current_project(app, mode, chosen, arch_override);
            });
        },
        /*show=*/true,
        /*custom_owner=*/app.window,
        [&app]() {
            sync_status_and_title(app, "已取消编译");
        },
        default_ext.empty() ? nullptr : default_ext.c_str(),
        init_dir.empty() ? nullptr : init_dir.c_str(),
        init_file.empty() ? nullptr : init_file.c_str());
}


// 状态由当前可见页、选区和会话决定，工具条溢出菜单和普通按钮共用同一 flags。
void sync_toolbar_state(IdeApp& app) {
    if (!app.std_toolbar && !app.align_toolbar) return;
    const bool project = !app.empty_workspace && app.has_loaded_project && app.project_doc.loaded;
    const bool editable = !app.safe_view_only && !app.debug_readonly;
    const auto* tab = current_editor_tab(app);
    const auto& designer = active_designer(app);
    const bool form = !tab && !app.empty_workspace && is_active_tab_form(app) &&
                      designer.is_ready(app);
    const bool debugging = app.debug_session.is_active();
    const bool paused = app.debug_session.is_paused();
    const bool running = debugging || app.run_session.is_alive() || app.android_build.active();
    const bool building = is_desktop_build_active(app);
    const bool idle = !running && !building && !app.debug_readonly;
    using CT = eobjparse::sections::CompileTarget;
    const auto target = app.project_doc.raw.systemInfo.target;
    const bool is_source_file =
        app.project_doc.raw.systemInfo.fileType == eobjparse::sections::FileType::Source;
    // Windows 易模块与 DLL 均支持 easycl --debug 载体本地调试，仅 Linux 易模块不可直接调试运行
    const bool runnable = project && !app.safe_view_only && is_source_file && target != CT::LinuxModule;
    const bool step = app.debug_session.can_step();
    auto enable = [](alg_widget w, bool on) {
        if (!w) return;
        const bool was_enabled = alg_widget_get_state(w) != ALG_STATE_DISABLED;
        if (was_enabled == on) return;
        alg_widget_set_enabled(w, on);
        alg_widget_invalidate(w);
    };
    auto set_menu_enabled = [](alg_widget menu, int32_t id, bool on) {
        if (!menu || id < 0) return;
        const int32_t old = algui_menu_item_flags(menu, id);
        const int32_t next = on ? (old & ~ALGUI_MENU_ITEM_DISABLED) : (old | ALGUI_MENU_ITEM_DISABLED);
        if (old != next) algui_menu_set_item_flags(menu, id, next);
    };
    const bool can_build = project && editable && idle;
    enable(app.build_run_btn, paused || (can_build && (runnable || app.build_toolbar_mode != core::BuildMode::Debug)));
    enable(app.build_compile_btn, can_build);
    enable(app.build_arch_cb, idle);
    enable(app.build_cfg_cb, idle);
    set_menu_enabled(app.run_menu, app.run_menu_start_id, paused || (idle && runnable));
    set_menu_enabled(app.insert_menu, app.insert_form_id, editable && idle && !using_mobile_native(app));
    set_menu_enabled(app.insert_menu, app.insert_page_id, editable && idle && designer.supports_pages());
    set_menu_enabled(app.build_menu, app.build_menu_epk_id,
                     project && editable && idle && is_source_file && !using_mobile_native(app));
    set_menu_enabled(app.build_menu, app.build_menu_android_id,
                     can_build && designer.kind() == DesignerKind::Universal);
    bool copy = false, cut = false, paste = false, undo = false, redo = false;
    bool statement = false, breakpoint = false;
    size_t movable = 0;
    if (form) {
        const auto sel = current_designer_child_selection(app);
        for (size_t idx : sel) if (!is_designer_unit_locked(app, idx)) ++movable;
        copy = !sel.empty();
        cut = copy && movable == sel.size();
        paste = designer.has_clipboard(app);
        const auto it = app.designer_undo.find(active_designer_form_id(app));
        if (it != app.designer_undo.end()) {
            undo = it->second.can_undo();
            redo = it->second.can_redo();
        }
    } else if (tab) {
        const auto ed = tab->editor;
        const int flags = algui_code_editor_edit_state(ed);
        copy = cut = (flags & ALGUI_CODE_HAS_SELECTION) != 0;
        undo = (flags & ALGUI_CODE_CAN_UNDO) != 0;
        redo = (flags & ALGUI_CODE_CAN_REDO) != 0;
#ifdef _WIN32
        paste = editable && ec_clipboard_has_text();
#else
        // X11 的剪贴板转换可能阻塞，实际粘贴时再请求内容。
        paste = true;
#endif
        int32_t row = -1, col = 0;
        const bool active = algui_code_editor_active_cell(ed, &row, &col) &&
                            row >= 0 && row < algui_code_editor_row_count(ed);
        if (active) {
            const bool code_line = algui_code_editor_row_decl_kind(ed, row) == ALGUI_CODE_DECL_NONE;
            // 原版允许无选区时操作当前语句。编辑器有选区时优先处理选区。
            if (!copy) {
                const char* text = algui_code_editor_active_text(ed);
                if (!text) text = algui_code_editor_cell_text(ed, row, col);
                copy = text && text[0] != 0;
                cut = copy && code_line && col == 0;
            }
            if (runnable && tab->asm_index >= 0) {
                breakpoint = (algui_code_editor_row_flags(ed, row) & ALGUI_CODE_ROW_BREAKPOINT) != 0;
                statement = code_line;
            }
        }
    }

    auto set_button = [](alg_widget bar, int i, bool enabled, bool checked = false) {
        const int old = algui_toolbar_item_flags(bar, i);
        int flags = old & ~(ALGUI_TOOL_ITEM_DISABLED | ALGUI_TOOL_ITEM_CHECKED);
        if (!enabled) flags |= ALGUI_TOOL_ITEM_DISABLED;
        if (checked) flags |= ALGUI_TOOL_ITEM_CHECKED;
        if (old != flags) algui_toolbar_set_item_flags(bar, i, flags);
    };
    sync_view_menu_checks(app);

    const int n = app.std_toolbar ? algui_toolbar_count(app.std_toolbar) : 0;
    for (int i = 0; i < n; ++i) {
        if (algui_toolbar_item_kind(app.std_toolbar, i) != ALGUI_TOOL_ITEM_BUTTON) continue;
        auto button = [&](bool enabled, bool checked = false) { set_button(app.std_toolbar, i, enabled, checked); };
        switch (algui_toolbar_item_command(app.std_toolbar, i)) {
            case 1: case 2: button(!app.debug_readonly && !building); break;
            case 3: button(project && editable && !building); break; // 原版保存后仍可再次保存
            case 4: button(editable && cut); break;
            case 5: button(copy); break;
            case 6: button(editable && paste); break;
            case 7: button(editable && redo); break;
            case 8: button(editable && undo); break;
            case 9: button(project); break;
            case 10: button(app.dock && app.slot_prog, app.dock_work_visible); break;
            case 11: button(app.dock && app.slot_output, app.dock_status_visible); break;
            case 12: button(app.dock && app.slot_prog && app.slot_output,
                            app.dock_work_visible && app.dock_status_visible); break;
            case 13: button(paused || (idle && runnable)); break;
            case 14: button(running); break;
            case 15: button(paused); break;
            case 16: case 17: case 18: button(step); break;
            case 19: button(statement && (idle || step)); break;
            case 20: button(statement || breakpoint, breakpoint); break;
        }
    }
    const int count = app.align_toolbar ? algui_toolbar_count(app.align_toolbar) : 0;
    for (int i = 0; i < count; ++i) {
        if (algui_toolbar_item_kind(app.align_toolbar, i) != ALGUI_TOOL_ITEM_BUTTON) continue;
        const int cmd = algui_toolbar_item_command(app.align_toolbar, i);
        const size_t need = (cmd == 106 || cmd == 107) ? 1u : (cmd == 110 || cmd == 111) ? 3u : 2u;
        set_button(app.align_toolbar, i, form && editable &&
                   (cmd == 101 ? designer.supports_preview(app) : movable >= need));
    }

    // 仅在独立运行进程或 Android 构建活跃期间低频轮询以自动恢复运行/停止按钮；
    // 调试期间复用 35ms 事件循环；空闲代码页由焦点/选区/编辑/窗口激活事件即时刷新，不再常驻 150ms 轮询。
    if (app.debug_ticker && !debugging && !app.debug_readonly && running)
        alg_widget_request_frame(app.debug_ticker, 150.0f);
}

namespace {

std::unordered_map<IdeApp*, alg_timer> g_lib_search_debounce_timers;
std::unordered_map<IdeApp*, alg_timer> g_err_search_debounce_timers;

void schedule_lib_search_refresh(IdeApp& app) {
    if (!app.engine) {
        populate_library_tree(app);
        return;
    }
    auto& tid = g_lib_search_debounce_timers[&app];
    if (tid != 0) {
        alg_timer_cancel(app.engine, tid);
        tid = 0;
    }
    tid = alg_timer_start(app.engine, 150, 0, [](alg_engine eng, alg_timer id, void* u) {
        auto* a = static_cast<IdeApp*>(u);
        if (!a) return;
        if (auto it = g_lib_search_debounce_timers.find(a);
            it != g_lib_search_debounce_timers.end() && it->second == id) {
            g_lib_search_debounce_timers.erase(it);
        }
        if (a->engine == eng && a->lib_tree) {
            populate_library_tree(*a);
        }
    }, &app);
}

void schedule_err_search_refresh(IdeApp& app) {
    if (!app.engine) {
        rebuild_error_list(app);
        return;
    }
    auto& tid = g_err_search_debounce_timers[&app];
    if (tid != 0) {
        alg_timer_cancel(app.engine, tid);
        tid = 0;
    }
    tid = alg_timer_start(app.engine, 150, 0, [](alg_engine eng, alg_timer id, void* u) {
        auto* a = static_cast<IdeApp*>(u);
        if (!a) return;
        if (auto it = g_err_search_debounce_timers.find(a);
            it != g_err_search_debounce_timers.end() && it->second == id) {
            g_err_search_debounce_timers.erase(it);
        }
        if (a->engine == eng && a->err_list) {
            rebuild_error_list(*a);
        }
    }, &app);
}

} // namespace

std::unique_ptr<DialogSession> preview_current_form(IdeApp& app, bool show) {
    if (!is_active_tab_form(app) || app.debug_readonly || app.safe_view_only) return nullptr;
    if (app.prop_grid) algui_prop_grid_commit_edit(app.prop_grid);
    if (active_designer(app).kind() == DesignerKind::Universal) {
        universal::preview(app, app.universal.preview ? 0 : 1);
        return nullptr;
    }
    alg_image frame = 0;
    if (!app.fne_host.render_active_form(app.engine, frame, true) || !frame) {
        sync_status_and_title(app, "无法生成当前窗体的预览");
        return nullptr;
    }
    const alg_size size = alg_image_size(frame);
    auto dlg = create_modal_dialog_shell(app.engine, app.window, "预览当前窗口（Esc 退出）",
        std::clamp(static_cast<int>(size.w), 200, 1200),
        std::clamp(static_cast<int>(size.h), 100, 800), true);
    if (!dlg) {
        alg_image_destroy(frame);
        return nullptr;
    }
    dlg->cleanup = [frame]() { alg_image_destroy(frame); };
    const auto root = alg_window_root(dlg->win);
    const auto bounds = alg_widget_get_bounds(root);
    const auto view = alg_widget_create_ex(root, ALGUI_CLASS_IMAGE_VIEW, &bounds);
    if (!view) return nullptr;
    algui_image_view_set(view, frame);
    alg_window_on_resize(dlg->win, [](alg_window, float w, float h, void* u) {
        const alg_rect rect{0, 0, w, h};
        alg_widget_set_bounds(alg_widget_from_user(u), &rect);
    }, alg_widget_to_user(view));
    alg_widget_on_key(root, [](alg_widget, int32_t key, int32_t, int32_t, int32_t, void* u) -> int32_t {
        if (key != ALG_KEY_ESCAPE) return 0;
        static_cast<DialogSession*>(u)->request_close();
        return 1;
    }, dlg.get());
    if (show) finalize_and_show_dialog(std::move(dlg), true);
    return dlg;
}

bool toolbar_command_enabled(alg_widget bar, int command) {
    for (int i = 0; i < algui_toolbar_count(bar); ++i) {
        if (algui_toolbar_item_command(bar, i) == command)
            return !(algui_toolbar_item_flags(bar, i) & ALGUI_TOOL_ITEM_DISABLED);
    }
    return false;
}

void execute_standard_toolbar_command(IdeApp& app, int cmd) {
    // 鼠标按下到抬起之间可能切换了调试状态或失去了选区。
    sync_toolbar_state(app);
    if (!toolbar_command_enabled(app.std_toolbar, cmd)) return;
    switch (cmd) {
        case 1: execute_ide_accel_command(app, IDE_CMD_FILE_NEW); break;
        case 2: execute_ide_accel_command(app, IDE_CMD_FILE_OPEN); break;
        case 3: execute_ide_accel_command(app, IDE_CMD_FILE_SAVE); break;
        case 4: edit_clipboard_cut(app); break;
        case 5: edit_clipboard_copy(app); break;
        case 6: edit_clipboard_paste(app); break;
        case 7: execute_ide_accel_command(app, IDE_CMD_REDO); break;
        case 8: execute_ide_accel_command(app, IDE_CMD_UNDO); break;
        case 9: execute_ide_accel_command(app, IDE_CMD_SEARCH_GLOBAL); break;
        case 10: execute_ide_accel_command(app, IDE_CMD_TOGGLE_WORK_DOCK); break;
        case 11: execute_ide_accel_command(app, IDE_CMD_TOGGLE_STATUS_DOCK); break;
        case 12: {
            const bool show = !app.dock_work_visible || !app.dock_status_visible;
            if (app.dock_work_visible != show) execute_ide_accel_command(app, IDE_CMD_TOGGLE_WORK_DOCK);
            if (app.dock_status_visible != show) execute_ide_accel_command(app, IDE_CMD_TOGGLE_STATUS_DOCK);
            break;
        }
        case 13: execute_ide_accel_command(app, IDE_CMD_RUN_START); break;
        case 14: execute_ide_accel_command(app, IDE_CMD_RUN_STOP); break;
        case 15: execute_ide_accel_command(app, IDE_CMD_EVAL_EXPR); break;
        case 16: execute_ide_accel_command(app, IDE_CMD_DEBUG_STEP_OVER); break;
        case 17: execute_ide_accel_command(app, IDE_CMD_DEBUG_STEP_INTO); break;
        case 18: execute_ide_accel_command(app, IDE_CMD_DEBUG_STEP_OUT); break;
        case 19: execute_ide_accel_command(app, IDE_CMD_DEBUG_RUN_TO_CURSOR); break;
        case 20: execute_ide_accel_command(app, IDE_CMD_TOGGLE_BP); break;
    }
    sync_toolbar_state(app);
}

// ---- 三条可拖停靠工具条（标准 20 键 + 对齐 14 键 + 定位双下拉，复用 toolbar_icons.png 图集）
alg_widget add_dock_toolbar(IdeApp& app, bool alignment, alg_widget relative, int32_t side) {
    auto slot = algui::DockPane(app.dock).add(alignment ? "对齐工具条" : "标准工具条", relative, static_cast<algui_dock_side>(side));
    auto bar = alg_widget_create_ex(slot, ALGUI_CLASS_TOOLBAR, &kZeroRect);
    // 按下鼠标时保留原选区，否则控件在命令执行前已失焦并提交当前格。
    algui_toolbar_keep_editor_focus(bar, 1);
    alg_widget_set_style_number(bar, ALGUI_STYLE_TOOLBAR_ICON_ONLY, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(bar, ALGUI_STYLE_BAR_ITEM_PAD, 4.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(bar, ALGUI_STYLE_BAR_SEPARATOR, 7.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(bar, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(bar, "bar-edge-line", 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_color_all(bar, ALGUI_STYLE_BAR_BG, {0, 0, 0, 0});
    alg_widget_set_style_color_all(bar, ALGUI_STYLE_BAR_LINE, {62, 62, 68, 255});
    alg_widget_set_style_color_all(bar, ALGUI_STYLE_BAR_HOVER, {53, 53, 59, 255});
    alg_widget_set_style_color_all(bar, ALGUI_STYLE_BAR_TEXT, {228, 228, 230, 255});
    alg_widget_set_style_number(slot, "dock-toolbar-inset", 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(slot, "dock-toolbar-row-gap", 2.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_color_all(slot, ALGUI_STYLE_BAR_BG, {37, 37, 39, 255});
    alg_widget_set_style_color_all(slot, "dock-strip-background", {30, 30, 30, 255});
    alg_widget_set_style_color_all(slot, "dock-strip-border", {52, 52, 56, 255});
    alg_widget_set_style_color(slot, "dock-grip-color", {96, 96, 104, 255}, ALG_STATE_NORMAL);
    alg_widget_set_style_color(slot, "dock-grip-color", {145, 132, 238, 255}, ALG_STATE_HOVER);

    if (!alignment) app.std_tb_icon_slots.clear();
    else            app.align_tb_icon_slots.clear();
    float width = 26.0f;
    auto add_btn = [&](const char* tip, int col, int cmd) {
        const int idx = algui_toolbar_add_item(bar, app.toolbar_atlas, tip, cmd);
        const float y_off = (app.light_theme ? 32.0f : 0.0f) + (alignment ? 16.0f : 0.0f);
        const alg_rect reg{16.0f * col, y_off, 16.0f, 16.0f};
        algui_toolbar_set_item_icon_region(bar, idx, &reg);
        if (!alignment) app.std_tb_icon_slots.emplace_back(idx, col);
        else            app.align_tb_icon_slots.emplace_back(idx, col);
        width += 24.0f;
    };
    auto add_sep = [&] { algui_toolbar_add_separator(bar); width += 7.0f; };

    if (!alignment) {
        // 标准工具条保持 20 个命令和 4 个分隔条。
        static constexpr const char* kStdTips[] = {
            "新建工程 (Ctrl+Shift+N)", "打开 (Ctrl+O)", "保存 (Ctrl+S)", nullptr,
            "剪切 (Ctrl+X)", "复制 (Ctrl+C)", "粘贴 (Ctrl+V)", "重复 (Ctrl+Y)", "撤消 (Ctrl+Z)", nullptr,
            "整体搜寻 (Ctrl+Alt+F)", nullptr,
            "显示或隐藏工作夹 (Alt+1)", "显示或隐藏状态夹 (Alt+2)", "同时显示或隐藏工作夹与状态夹", nullptr,
            "运行 (F5)", "终止 (Ctrl+F5)", "查看表达式/变量 (Shift+F9)",
            "单步跟踪 (F8)", "单步跟踪进入 (Shift+F8)", "跟踪返回 (Ctrl+Shift+F8)",
            "执行到光标处 (Ctrl+F8)", "设置或清除断点 (F9)"
        };
        int col = 0;
        for (const char* t : kStdTips) {
            if (t) { const int cmd = col + 1; add_btn(t, col++, cmd); }
            else add_sep();
        }
        algui_toolbar_on_command(bar, [](alg_widget, int32_t cmd, void* u) {
            execute_standard_toolbar_command(*static_cast<IdeApp*>(u), cmd);
        }, &app);
        app.std_toolbar = bar;
    } else {
        static constexpr const char* kAlignTips[] = {
            "预览窗口", nullptr, "左对齐", "右对齐", "顶对齐", "底对齐", nullptr,
            "在窗口内垂直居中", "在窗口内水平居中", "水平中心对齐", "垂直中心对齐",
            "水平等距", "垂直等距", nullptr, "等宽", "等高", "等宽高"
        };
        int col = 0;
        for (const char* t : kAlignTips) {
            if (t) { const int cmd = 101 + col; add_btn(t, col++, cmd); }
            else add_sep();
        }
        algui_toolbar_on_command(bar, [](alg_widget tb, int32_t cmd, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            sync_toolbar_state(a);
            if (!toolbar_command_enabled(tb, cmd)) return;
            using Op = core::DesignerAlignOp;
            switch (cmd) {
                case 101: preview_current_form(a, true); break;
                case 102: (void)apply_designer_alignment(a, Op::AlignLeft);     break;
                case 103: (void)apply_designer_alignment(a, Op::AlignRight);    break;
                case 104: (void)apply_designer_alignment(a, Op::AlignTop);      break;
                case 105: (void)apply_designer_alignment(a, Op::AlignBottom);   break;
                case 106: (void)apply_designer_alignment(a, Op::CenterInFormV); break;
                case 107: (void)apply_designer_alignment(a, Op::CenterInFormH); break;
                case 108: (void)apply_designer_alignment(a, Op::CenterAlignH);  break;
                case 109: (void)apply_designer_alignment(a, Op::CenterAlignV);  break;
                case 110: (void)apply_designer_alignment(a, Op::DistributeH);   break;
                case 111: (void)apply_designer_alignment(a, Op::DistributeV);   break;
                case 112: (void)apply_designer_alignment(a, Op::SameWidth);     break;
                case 113: (void)apply_designer_alignment(a, Op::SameHeight);    break;
                case 114: (void)apply_designer_alignment(a, Op::SameSize);      break;
                default: break;
            }
        }, &app);
        app.align_toolbar = bar;
    }
    alg_widget_set_style_number(slot, ALGUI_STYLE_DOCK_TOOLBAR_WIDTH, width, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(slot, ALGUI_STYLE_DOCK_TOOLBAR_HEIGHT, 26.0f, ALG_STYLE_ANY_STATE);
    return slot;
}


// 面板装配与交互绑定
bool read_binary_file_bytes(const std::string& path_utf8, std::vector<uint8_t>& out,
                            size_t max_bytes) {
    out.clear();
    if (path_utf8.empty()) return false;
    std::ifstream ifs(core::utf8_to_fs_path(path_utf8), std::ios::binary | std::ios::ate);
    if (!ifs) return false;
    const std::streamoff sz = ifs.tellg();
    if (sz < 0 || static_cast<size_t>(sz) > max_bytes) return false;
    out.resize(static_cast<size_t>(sz));
    ifs.seekg(0, std::ios::beg);
    if (sz > 0 && !ifs.read(reinterpret_cast<char*>(out.data()), sz)) {
        out.clear();
        return false;
    }
    return true;
}


bool apply_prop_grid_blob_change(IdeApp& app, int32_t row, const std::vector<uint8_t>& blob,
                                 const char* verb_utf8) {
    if (app.debug_readonly) return false;
    if (row < 0 || static_cast<size_t>(row) >= app.live_prop_bindings.size()) return false;
    const auto bind = app.live_prop_bindings[static_cast<size_t>(row)];
    if (bind.targets.empty()) return false;
    const auto& p = bind.item;

    const std::string action_lbl = (bind.targets.size() > 1u ? "批量" : "") +
        std::string(verb_utf8 && verb_utf8[0] ? verb_utf8 : "修改属性 ") + p.name;
    core::DesignerFormState before_st;
    const bool has_before = capture_current_designer_state(app, action_lbl.c_str(), before_st);

    size_t applied = 0;
    bool recreated_any = false;
    std::string last_tip;
    for (const auto& [uidx, pidx] : bind.targets) {
        std::string tip;
        bool rec = false;
        if (app.fne_host.set_unit_property_blob(uidx, pidx, blob, &tip, &rec)) {
            ++applied;
            recreated_any = recreated_any || rec;
            if (!tip.empty()) last_tip = tip;
        }
    }
    if (applied == 0u) {
        log_out(app, ALG_CONSOLE_WARN, "属性 [" + p.name + "] 二进制写入被拒绝");
        return false;
    }
    if (has_before) push_captured_designer_undo(app, std::move(before_st));
    mark_active_form_tab_unsaved(app);
    refresh_designer_frame(app);
    populate_fne_property_grid(app, app.selected_live_unit);
    const std::string summary = blob.empty()
        ? "(无)"
        : fne_codec::format_binary_prop_summary(blob.data(), blob.size(), p.kind);
    std::string msg = (applied > 1u ? ("已批量更新 " + std::to_string(applied) + " 个组件属性 [")
                                    : std::string("属性写回 [")) + p.name + "] -> " + summary;
    if (recreated_any) msg += " (已重建控件)";
    if (!last_tip.empty()) msg += " 提示: " + last_tip;
    log_out(app, ALG_CONSOLE_INFO, msg);
    sync_status_and_title(app, msg.c_str());
    return true;
}


bool is_prop_multiline_text_ellipsis(const FnePropertyItem& p) {
    namespace abi = edk::abi;
    if (p.is_readonly) return false;
    if (p.index == -1 || p.name == "名称" || p.extra_utf8 == "name") return false;
    if (p.extra_utf8 == "class" || p.extra_utf8 == "style.padding" || p.extra_utf8 == "style.margin") {
        return false;
    }
    if (p.kind == abi::PropertyKind::Text ||
        p.kind == abi::PropertyKind::QueryText ||
        p.kind == abi::PropertyKind::QuerySql) {
        return true;
    }
    if (p.kind == abi::PropertyKind::EditPickText && p.choices.empty()) {
        return true;
    }
    return false;
}

std::string format_prop_single_line_preview(std::string_view raw, size_t max_bytes) {
    if (raw.find('\n') == std::string_view::npos &&
        raw.find('\r') == std::string_view::npos &&
        raw.size() <= max_bytes) {
        return std::string(raw);
    }
    std::string out;
    out.reserve(std::min<size_t>(raw.size(), max_bytes) + 8u);
    bool truncated = false;
    for (size_t i = 0; i < raw.size();) {
        if (raw[i] == '\r' || raw[i] == '\n') {
            if (raw[i] == '\r' && i + 1 < raw.size() && raw[i + 1] == '\n') i += 2;
            else ++i;
            static constexpr std::string_view kNlMarker = " ↵ ";
            if (out.size() + kNlMarker.size() > max_bytes) {
                truncated = true;
                break;
            }
            out.append(kNlMarker);
            continue;
        }
        const unsigned char lead = static_cast<unsigned char>(raw[i]);
        size_t clen = 1u;
        if ((lead & 0xE0u) == 0xC0u) clen = 2u;
        else if ((lead & 0xF0u) == 0xE0u) clen = 3u;
        else if ((lead & 0xF8u) == 0xF0u) clen = 4u;
        if (i + clen > raw.size()) clen = raw.size() - i;
        if (out.size() + clen > max_bytes) {
            truncated = true;
            break;
        }
        out.append(raw.substr(i, clen));
        i += clen;
    }
    if (truncated) out += "...";
    return out;
}

std::string normalize_prop_text_newlines(std::string_view text, bool use_crlf) {
    std::string out;
    out.reserve(text.size() + (use_crlf ? 16u : 0u));
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r') {
            if (i + 1 < text.size() && text[i + 1] == '\n') ++i;
            if (use_crlf) out += "\r\n";
            else out.push_back('\n');
        } else if (text[i] == '\n') {
            if (use_crlf) out += "\r\n";
            else out.push_back('\n');
        } else {
            out.push_back(text[i]);
        }
    }
    return out;
}

bool apply_prop_grid_value_change(IdeApp& app, int32_t row, const std::string& v, uint32_t col) {
    return active_designer(app).apply_property(app, row, v, col);
}


void invoke_unit_customize_property(IdeApp& app, size_t uidx, int32_t prop_index, const std::string& prop_name) {
    if (app.debug_readonly) return;
    if (uidx >= app.fne_host.live_units().size()) return;
    core::DesignerFormState before_st;
    const bool has_before = capture_current_designer_state(app, ("定制属性 " + prop_name).c_str(), before_st);
    bool modified = false;
    const uintptr_t owner_hwnd = app.window
        ? reinterpret_cast<uintptr_t>(alg_window_native_handle(app.window))
        : 0u;
    if (app.fne_host.invoke_customize_dialog(uidx, prop_index, modified, owner_hwnd)) {
        if (modified && has_before) push_captured_designer_undo(app, std::move(before_st));
        if (modified) mark_active_form_tab_unsaved(app);
        const uint8_t bits = app.fne_host.bridge_bitness();
        log_out(app, ALG_CONSOLE_INFO,
                "已触发 " + (bits ? (std::to_string(bits) + " 位") : std::string("独立")) +
                "沙盒自定义属性弹窗 [" + prop_name + "] modified=" + (modified ? "true" : "false"));
        if (modified) sync_native_form(app);
        else refresh_designer_frame(app);
        populate_fne_property_grid(app, app.selected_live_unit);
        sync_status_and_title(app);
    } else {
        log_out(app, ALG_CONSOLE_WARN, "该支持库组件暂未提供自定义属性对话框 [" + prop_name + "]");
        sync_status_and_title(app, ("该组件暂未提供 [" + prop_name + "] 自定义设置对话框").c_str());
    }
}


void handle_prop_grid_action(IdeApp& app, int32_t row) {
    if (app.debug_readonly) return;
    if (row < 0 || static_cast<size_t>(row) >= app.live_prop_bindings.size()) return;
    const auto bind = app.live_prop_bindings[static_cast<size_t>(row)];
    if (bind.targets.empty()) return;
    const auto& p = bind.item;
    namespace abi = edk::abi;

    // 1) 支持库自定义模态对话框（UD_CUSTOMIZE，仅单选模式）
    // 延后到下一轮 UI 帧执行，避免在 WM_LBUTTONDOWN（SetCapture 持有期间）内同步进入
    // call_raw_modal 嵌套消息泵并重建 prop_grid 行表导致重入异常。
    if (p.is_customize) {
        if (bind.targets.size() != 1u) return;
        const auto [uidx, pidx] = bind.targets.front();
        std::string prop_name = p.name;
        defer_ui_task(app, [&app, uidx, pidx, prop_name = std::move(prop_name)]() {
            invoke_unit_customize_property(app, uidx, pidx, prop_name);
        });
        return;
    }

    // 2) 字体属性（UD_FONT -> 跨平台字体对话框，支持单选与多选批量设字体）
    if (p.kind == abi::PropertyKind::Font) {
        fne_codec::UnitFontSpec init_spec{};
        if (!bind.mixed && !p.extra_utf8.empty()) {
            (void)fne_codec::decode_unit_font_spec(p.extra_utf8, init_spec);
        }
        const std::string title = bind.targets.size() > 1u
            ? ("批量设置字体 (" + std::to_string(bind.targets.size()) + " 个组件)")
            : ("选择字体 - " + p.name);
        open_unit_font_dialog(
            app, title, init_spec,
            [&app, row](const fne_codec::UnitFontSpec& chosen) {
                (void)apply_prop_grid_value_change(
                    app, row, fne_codec::encode_unit_font_spec(chosen), ALGUI_PROP_COLOR_UNSET);
            },
            true);
        return;
    }

    // 2.5) 颜色属性（点击调色板底部“其它颜色...”触发自定义颜色选择器）
    if (p.kind == abi::PropertyKind::Color || p.kind == abi::PropertyKind::ColorBack ||
        p.kind == abi::PropertyKind::ColorTrans) {
        const std::string title = bind.targets.size() > 1u
            ? ("批量设置颜色 (" + std::to_string(bind.targets.size()) + " 个组件)")
            : ("选择颜色 - " + p.name);
        const uint32_t init_rgb = bind.mixed ? ALGUI_PROP_COLOR_UNSET : p.color_argb;
        open_ide_custom_color_dialog(
            app, title, init_rgb,
            [&app, row](uint32_t rgb, const std::string& hex_utf8) {
                (void)apply_prop_grid_value_change(app, row, hex_utf8, rgb);
            },
            true);
        return;
    }

    // 3) 文件名属性（UD_FILE_NAME -> 文本 + ... 文件选择框）
    if (p.kind == abi::PropertyKind::FileName) {
        open_ide_file_dialog(
            app, ALGUI_FILE_DLG_OPEN, ("选择文件 - " + p.name).c_str(),
            "所有文件 (*.*)|*.*",
            [&app, row](const std::string& path) {
                (void)apply_prop_grid_value_change(app, row, path, ALGUI_PROP_COLOR_UNSET);
            },
            true);
        return;
    }

    // 3.5) 文本型属性（UD_TEXT / QueryText / QuerySql / 无候选 EditPickText -> 弹出“请输入文本:”多行对话框）
    if (is_prop_multiline_text_ellipsis(p)) {
        const std::string init_txt = bind.mixed ? std::string{} : p.value_utf8;
        const DesignerKind dk = active_designer(app).kind();
        const std::string title = bind.targets.size() > 1u
            ? ("请输入文本: (批量 " + std::to_string(bind.targets.size()) + " 个组件)")
            : std::string("请输入文本:");
        const std::string prompt = bind.targets.size() > 1u
            ? ("批量编辑 " + std::to_string(bind.targets.size()) + " 个组件的属性「" + p.name + "」（支持回车换行与导入文本）：")
            : ("编辑属性「" + p.name + "」文本内容（支持回车换行与导入文本）：");
        open_long_text_dialog(
            app, true, nullptr, init_txt,
            [&app, row, dk](const std::string& lf_txt) {
                if (active_designer(app).kind() != dk) return;
                const std::string payload = normalize_prop_text_newlines(lf_txt, dk == DesignerKind::Win32);
                (void)apply_prop_grid_value_change(app, row, payload, ALGUI_PROP_COLOR_UNSET);
            },
            title, prompt);
        return;
    }

    // 4) 图片 / 图标 / 声音 / 组件光标 / 图片组（空时一步选文件，已有数据时弹“替换/清除”菜单）
    if (EdkFneHost::is_property_kind_blob_editable(p.kind)) {
        const char* dlg_title = "选择数据文件";
        const char* filters = "所有文件 (*.*)|*.*";
        switch (p.kind) {
            case abi::PropertyKind::Pic:
                dlg_title = "选择图片文件";
                filters = "图片文件 (*.bmp;*.png;*.jpg;*.jpeg;*.gif;*.ico)|*.bmp;*.png;*.jpg;*.jpeg;*.gif;*.ico|所有文件 (*.*)|*.*";
                break;
            case abi::PropertyKind::Icon:
                dlg_title = "选择图标文件 (.ico)";
                filters = "图标文件 (*.ico)|*.ico|图片文件 (*.png;*.bmp)|*.png;*.bmp|所有文件 (*.*)|*.*";
                break;
            case abi::PropertyKind::Cursor:
                dlg_title = "选择光标文件 (.cur / .ani)";
                filters = "光标文件 (*.cur;*.ani)|*.cur;*.ani|所有文件 (*.*)|*.*";
                break;
            case abi::PropertyKind::Music:
                dlg_title = "选择声音文件";
                filters = "声音文件 (*.wav;*.mid;*.mp3;*.ogg)|*.wav;*.mid;*.mp3;*.ogg|所有文件 (*.*)|*.*";
                break;
            case abi::PropertyKind::ImageList:
                dlg_title = "选择图片组文件";
                filters = "图片文件 (*.bmp;*.png;*.jpg;*.gif;*.ico)|*.bmp;*.png;*.jpg;*.gif;*.ico|所有文件 (*.*)|*.*";
                break;
            default:
                break;
        }
        auto pick_file = [&app, row, dlg_title, filters]() {
            open_ide_file_dialog(
                app, ALGUI_FILE_DLG_OPEN, dlg_title, filters,
                [&app, row](const std::string& path) {
                    std::vector<uint8_t> bytes;
                    if (!read_binary_file_bytes(path, bytes) || bytes.empty()) {
                        log_out(app, ALG_CONSOLE_WARN, "读取属性文件失败: " + path);
                        return;
                    }
                    (void)apply_prop_grid_blob_change(app, row, bytes, "载入属性 ");
                },
                true);
        };
        const bool has_existing = bind.mixed || (!p.extra_utf8.empty() && p.extra_utf8 != "0");
        if (!has_existing) {
            pick_file();
            return;
        }
        alg_widget m = prepare_context_menu(app);
        if (!m) { pick_file(); return; }
        ctx_menu_add(app, -1, "从文件加载替换...", "", 0, pick_file);
        ctx_menu_add(app, -1, "清除当前内容 (无)", "", 0, [&app, row]() {
            (void)apply_prop_grid_blob_change(app, row, {}, "清除属性 ");
        });
        const alg_rect gb = alg_widget_get_bounds(app.prop_grid);
        const float px = gb.x + std::max(40.0f, gb.w - 28.0f);
        const float py = gb.y + std::clamp(static_cast<float>(row + 1) * 20.0f, 20.0f, std::max(24.0f, gb.h - 24.0f));
        (void)algui_menu_popup(m, px, py);
    }
}


static std::string welcome_path_text(IdeApp& app) {
    if (!app.welcome_path) return {};
    const char* raw = alg_widget_get_text(app.welcome_path);
    std::string p = raw ? raw : "";
    const size_t b = p.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return {};
    const size_t e = p.find_last_not_of(" \t\r\n");
    return p.substr(b, e - b + 1);
}

static void refresh_welcome_path_warn(IdeApp& app, const char* error_msg = nullptr) {
    if (!app.welcome_path_warn) return;
    if (error_msg && error_msg[0] != '\0') {
        alg_widget_set_text(app.welcome_path_warn, error_msg);
        alg_widget_set_style_color_all(app.welcome_path_warn, "color", alg_color{229, 57, 53, 255});
        return;
    }
    const bool empty = welcome_path_text(app).empty();
    alg_widget_set_text(app.welcome_path_warn,
                        empty ? "可选：留空直接新建内存临时工程，或选择空目录创建到磁盘"
                              : "将在该目录创建 e26 文本工程（目录名即工程名）");
    alg_widget_set_style_color_all(app.welcome_path_warn, "color", alg_color{140, 140, 146, 255});
}

struct WelcomeTplItem {
    int32_t cat;
    const char* name;
    const char* desc;
    CompIcon icon;
    core::ProjectTemplateKind kind;
};
static constexpr WelcomeTplItem kWelcomeTpls[] = {
#ifdef _WIN32
    {1, "Windows 窗口程序", "创建带“_启动窗口”的标准 Windows 桌面 GUI 应用程序（.exe）。",
     CompIcon::FormFile, core::ProjectTemplateKind::WinForm},
    {1, "Windows 控制台程序", "创建无界面的 Windows 命令行与后台工具程序（.exe）。",
     CompIcon::CodeFile, core::ProjectTemplateKind::WinConsole},
    {1, "Windows 动态链接库", "编译导出标准 C/StdCall 接口的 Windows 动态链接库（.dll）。",
     CompIcon::ConstTable, core::ProjectTemplateKind::WinDll},
    {1, "Windows 易语言模块", "封装可复用的类模块、公开子程序与自定义数据类型（.ec）。",
     CompIcon::Folder, core::ProjectTemplateKind::WinModule},
    {2, "Linux 控制台程序", "面向 Linux x86_64 环境的跨平台命令行程序（ELF）。",
     CompIcon::CodeFile, core::ProjectTemplateKind::LinuxConsole},
    {2, "Linux 易语言模块", "面向 Linux x86_64 环境的跨平台可复用易语言模块（.ec）。",
     CompIcon::Folder, core::ProjectTemplateKind::LinuxModule},
#else
    {1, "Linux 控制台程序", "面向 Linux x86_64 环境的跨平台命令行程序（ELF）。",
     CompIcon::CodeFile, core::ProjectTemplateKind::LinuxConsole},
    {1, "Linux 易语言模块", "面向 Linux x86_64 环境的跨平台可复用易语言模块（.ec）。",
     CompIcon::Folder, core::ProjectTemplateKind::LinuxModule},
    {2, "Windows 控制台程序", "创建无界面的 Windows 命令行与后台工具程序（.exe）。",
     CompIcon::CodeFile, core::ProjectTemplateKind::WinConsole},
    {2, "Windows 动态链接库", "编译导出标准 C/StdCall 接口的 Windows 动态链接库（.dll）。",
     CompIcon::ConstTable, core::ProjectTemplateKind::WinDll},
    {2, "Windows 易语言模块", "封装可复用的类模块、公开子程序与自定义数据类型（.ec）。",
     CompIcon::Folder, core::ProjectTemplateKind::WinModule},
#endif
    {3, "全平台程序", "创建空白主窗口。使用 AlGUI 设计界面，可编译为 Windows、Linux 或 Android 应用。",
     CompIcon::FormFile, core::ProjectTemplateKind::UniversalApp},
    {4, "安卓原生程序 (实验性)", "创建基于 Kotlin Jetpack Compose 与 Rust MiniERT 的安卓原生工程（e26 统一 *.ui.ez 语法，支持 .aar 自动薄封装）。",
     CompIcon::FormFile, core::ProjectTemplateKind::AndroidNativeApp},
    {4, "鸿蒙原生程序 (实验性)", "创建基于 HarmonyOS NEXT 严格 ArkTS/ArkUI 与 Rust MiniERT 的鸿蒙原生工程（e26 统一 *.ui.ez 语法，支持 .har 自动薄封装）。",
     CompIcon::FormFile, core::ProjectTemplateKind::HarmonyNativeApp},
};

static const char* welcome_tpl_desc_text(const IdeApp& app, const WelcomeTplItem& item) {
    if (item.kind == core::ProjectTemplateKind::WinForm &&
        app.general_settings.effective_entry_preference() == 2u) {
        return "按当前系统配置以“_启动子程序”入口创建 Windows 窗口程序（可随时插入新窗口，.exe）。";
    }
    return item.desc;
}

void refresh_welcome_winform_desc(IdeApp& app) {
    if (!app.welcome_tpl || !app.welcome_tpl_desc) return;
    const int32_t row = algui_list_view_selected(app.welcome_tpl);
    if (row >= 0 && row < static_cast<int32_t>(app.welcome_tpl_visible.size())) {
        alg_widget_set_text(
            app.welcome_tpl_desc,
            welcome_tpl_desc_text(app, kWelcomeTpls[app.welcome_tpl_visible[static_cast<size_t>(row)]]));
    }
}

static void refresh_welcome_tpl_list(IdeApp& app, int32_t cat_id) {
    if (!app.welcome_tpl) return;
    app.welcome_tpl_visible.clear();
    algui::ListView lv(app.welcome_tpl);
    lv.clear_rows();
    for (int32_t i = 0; i < static_cast<int32_t>(std::size(kWelcomeTpls)); ++i) {
        if (cat_id > 0 && kWelcomeTpls[i].cat != cat_id) continue;
        app.welcome_tpl_visible.push_back(i);
        lv.add_item(kWelcomeTpls[i].name, app.icon(kWelcomeTpls[i].icon), -1);
    }
    if (!app.welcome_tpl_visible.empty()) {
        algui_list_view_set_selected(app.welcome_tpl, 0);
        if (app.welcome_tpl_desc) {
            alg_widget_set_text(app.welcome_tpl_desc,
                                welcome_tpl_desc_text(app, kWelcomeTpls[app.welcome_tpl_visible[0]]));
        }
    } else if (app.welcome_tpl_desc) {
        alg_widget_set_text(app.welcome_tpl_desc, "请选择一个程序模板以创建新工程。");
    }
}

static void welcome_try_create(IdeApp& app) {
    const std::string dir = welcome_path_text(app);
    int32_t tpl_idx = 0;
    const int32_t row = app.welcome_tpl ? algui_list_view_selected(app.welcome_tpl) : -1;
    if (row >= 0 && row < static_cast<int32_t>(app.welcome_tpl_visible.size())) {
        tpl_idx = app.welcome_tpl_visible[static_cast<size_t>(row)];
    }
    if (tpl_idx < 0 || tpl_idx >= static_cast<int32_t>(std::size(kWelcomeTpls))) tpl_idx = 0;
    if (!create_new_project_in_workspace(app, kWelcomeTpls[tpl_idx].kind, "新建程序", dir) && !dir.empty()) {
        refresh_welcome_path_warn(app, "创建路径不可用，请选择空目录或输入新目录名");
        if (app.welcome_path) {
            algui_edit_box_shake(app.welcome_path);
            alg_widget_set_focus(app.welcome_path);
        }
    }
}

void build_ide(IdeApp& app, bool start_code, bool start_icon_mode, bool start_light) {
    alg_spring_init(&app.err_search_w, 176.0f, 0.22f, 0.92f);
    alg_spring_init(&app.err_badge_pulse, 0.0f, 0.28f, 0.72f);
    app.err_search_focused = false;
    app.last_err_count = 0;
    app.editor_settings = core::load_ide_editor_settings();
    app.general_settings = core::load_ide_general_settings();
    app.recent_files = core::load_ide_recent_files();
    const bool resolved_light = app.suppress_mru_persist
        ? start_light
        : core::resolve_startup_light_theme(app.general_settings, app.editor_settings, start_light);
    app.light_theme = resolved_light;
    app.general_settings.light_theme = resolved_light;
    active_light_theme() = resolved_light;
    app.show_grid = app.general_settings.show_design_grid;
    if (!app.suppress_mru_persist) {
        app.win32_dsl_default_collapsed = app.general_settings.dsl_source_collapsed;
    }

    // 1) 暗/亮双套图标表（遵循 ui.treeIconStyle：默认彩色经典图标，可选 Phosphor 单色）+ 4 行双主题工具条图集
    rebuild_ide_icon_tables(app);
    app.toolbar_atlas = alg_image_load_memory(app.engine, kToolbarPng, sizeof(kToolbarPng));

    // 2) 标题栏与顶层 Column(DockPane + StatusBar)
    configure_ide_title(app.window, app.engine);
    if (auto close_btn = alg_window_title_part(app.window, ALG_TITLE_CLOSE)) {
        alg_widget_on_click(close_btn, [](alg_widget, void* u) {
            request_exit_ide(*static_cast<IdeApp*>(u));
        }, &app);
    }
    alg_window_set_background_color(app.window, {30, 30, 30, 255});
    setup_title_menu(app);

    auto root_col = algui::column(algui::Ui(alg_window_root(app.window)))
                        .fill_parent(true)
                        .gap(0.0f)
                        .background({30, 30, 30, 255});
    app.root_col = root_col.handle();

    auto dock = algui::dock_pane(algui::Ui(root_col.handle()));
    algui::layout_item(dock.handle()).flex_grow(1.0f).min_height(200.0f);
    dock.tabs_bottom(true).divider_width(0.0f);
    app.dock = dock.handle();
    alg_widget_set_style_number(app.dock, "dock-card-radius", 5.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(app.dock, "dock-outer-pad", 3.0f, ALG_STYLE_ANY_STATE);

    // Dock 配色（纯中性炭黑 B-R=0 + VS 2026 Fluent 圆角工具卡片 + 克制 1px 紫线）
    alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_TAB_BG, {30, 30, 30, 255});
    alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_TAB_SELECTED, {38, 38, 38, 255});
    alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_TAB_HOVER, {50, 50, 54, 255});
    alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_TAB_TEXT, {164, 164, 164, 255});
    alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_TAB_ACTIVE_TEXT, {242, 242, 242, 255});
    alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_TAB_ACCENT, {145, 132, 238, 255});
    alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_BORDER, {54, 54, 58, 255});
    alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_ACTIVE_BORDER, {145, 132, 238, 255});
    alg_widget_set_style_color_all(app.dock, "dock-card-bg", {34, 34, 36, 255});
    alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_CLOSE_HOVER, {196, 43, 28, 255});
    alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_GUIDE_COLOR, {145, 132, 238, 255});
    alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_GUIDE_BG, {38, 38, 38, 244});
    alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_PREVIEW_COLOR, {145, 132, 238, 68});
    alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_SPLITTER_HANDLE_COLOR, {30, 30, 30, 255});

    // 3) 停靠布局骨架
    app.slot_docs = dock.add("文档", 0, ALGUI_DOCK_CENTER);
    alg_widget_set_style_number(app.slot_docs, ALGUI_STYLE_DOCK_PANE_TOOLS, 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(app.slot_docs, ALGUI_STYLE_DOCK_PANE_NO_HEADER, 1.0f, ALG_STYLE_ANY_STATE);

    // 先挂左侧工作区作为外层水平分割，再把右侧组件箱挂到文档区右侧（内层分割）；
    // 切换设计窗/代码页显隐右侧组件箱时，保持左侧工作区宽度稳定。
    dock.new_pane_share(0.165f);
    app.slot_lib  = dock.add("支持库", app.slot_docs, ALGUI_DOCK_LEFT);
    app.slot_prog = dock.add("程序",   app.slot_lib,  ALGUI_DOCK_CENTER);
    app.slot_prop = dock.add("属性",   app.slot_lib,  ALGUI_DOCK_CENTER);
    app.slot_git  = dock.add("版本控制", app.slot_lib, ALGUI_DOCK_CENTER);
    dock.select(app.slot_prog);
    // 恢复上次保存的右侧停靠组宽度（窗口组件箱 / AI 助手共用同一停靠组）
    dock.new_pane_share(static_cast<float>(std::clamp(app.general_settings.right_dock_share, 0.05, 0.60)));
    app.slot_toolbox = dock.add("窗口组件箱", app.slot_docs, ALGUI_DOCK_RIGHT);
    app.slot_ai      = dock.add("AI 助手", app.slot_toolbox, ALGUI_DOCK_CENTER);
    dock.select(app.slot_toolbox);

    dock.new_pane_share(0.24f);
    app.slot_hint   = dock.add("提示", 0, ALGUI_DOCK_BOTTOM);
    app.slot_errors = dock.add("错误列表", app.slot_hint, ALGUI_DOCK_CENTER);
    app.slot_output = dock.add("输出", app.slot_hint, ALGUI_DOCK_CENTER);
    app.slot_sym    = dock.add("查找符号结果", app.slot_hint, ALGUI_DOCK_CENTER);
    app.slot_stk       = dock.add("调用栈", app.slot_hint, ALGUI_DOCK_CENTER);
    app.slot_var       = dock.add("变量", app.slot_hint, ALGUI_DOCK_CENTER);
    app.slot_wat       = dock.add("监视", app.slot_hint, ALGUI_DOCK_CENTER);
    app.slot_telemetry = dock.add("诊断监控", app.slot_hint, ALGUI_DOCK_CENTER);
    dock.select(start_code ? app.slot_errors : app.slot_hint);

    app.slot_std_tb    = add_dock_toolbar(app, false);
    app.slot_build_tb  = dock.add("快速编译工具条", app.slot_std_tb, ALGUI_DOCK_RIGHT);
    alg_widget_set_style_number(app.slot_build_tb, "dock-toolbar-inset", 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(app.slot_build_tb, "dock-toolbar-row-gap", 2.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_color_all(app.slot_build_tb, ALGUI_STYLE_BAR_BG, {37, 37, 39, 255});
    alg_widget_set_style_color_all(app.slot_build_tb, "dock-strip-background", {30, 30, 30, 255});
    alg_widget_set_style_color_all(app.slot_build_tb, "dock-strip-border", {52, 52, 56, 255});
    alg_widget_set_style_color(app.slot_build_tb, "dock-grip-color", {96, 96, 104, 255}, ALG_STATE_NORMAL);
    alg_widget_set_style_color(app.slot_build_tb, "dock-grip-color", {145, 132, 238, 255}, ALG_STATE_HOVER);
    alg_widget_set_style_number(app.slot_build_tb, ALGUI_STYLE_DOCK_TOOLBAR_WIDTH, 412.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(app.slot_build_tb, ALGUI_STYLE_DOCK_TOOLBAR_HEIGHT, 26.0f, ALG_STYLE_ANY_STATE);

    // 启用工具条宽度不足自动折行：宽屏（可容纳时）对齐工具条直接排在快速编译工具条右侧；
    // 窄屏/高缩放放不下时自动折到下一行完整显示；切回代码页或起始页时自动隐藏收起。
    alg_widget_set_style_number(app.dock, "dock-toolbar-wrap", 1.0f, ALG_STYLE_ANY_STATE);
    app.slot_align_tb  = add_dock_toolbar(app, true, app.slot_build_tb, ALGUI_DOCK_RIGHT);
    alg_widget_set_style_number(app.slot_align_tb, "dock-toolbar-inset", 0.0f, ALG_STYLE_ANY_STATE);

    // 给所有停靠面板登记稳定键，再恢复上次保存的完整布局（停靠树/宽度高度/分组/悬浮窗）
    algui_dock_set_pane_key(app.dock, app.slot_docs,       "docs");
    algui_dock_set_pane_key(app.dock, app.slot_lib,        "lib");
    algui_dock_set_pane_key(app.dock, app.slot_prog,       "prog");
    algui_dock_set_pane_key(app.dock, app.slot_prop,       "prop");
    algui_dock_set_pane_key(app.dock, app.slot_git,        "git");
    algui_dock_set_pane_key(app.dock, app.slot_toolbox,    "toolbox");
    algui_dock_set_pane_key(app.dock, app.slot_ai,         "ai");
    algui_dock_set_pane_key(app.dock, app.slot_hint,       "hint");
    algui_dock_set_pane_key(app.dock, app.slot_errors,     "errors");
    algui_dock_set_pane_key(app.dock, app.slot_output,     "output");
    algui_dock_set_pane_key(app.dock, app.slot_sym,        "sym");
    algui_dock_set_pane_key(app.dock, app.slot_stk,        "stk");
    algui_dock_set_pane_key(app.dock, app.slot_var,        "var");
    algui_dock_set_pane_key(app.dock, app.slot_wat,        "wat");
    algui_dock_set_pane_key(app.dock, app.slot_telemetry,  "telemetry");
    algui_dock_set_pane_key(app.dock, app.slot_std_tb,     "std_tb");
    algui_dock_set_pane_key(app.dock, app.slot_build_tb,   "build_tb");
    algui_dock_set_pane_key(app.dock, app.slot_align_tb,   "align_tb");
    // 保留一份干净的出厂默认停靠布局快照，供「恢复默认界面布局」真正一键还原位置、比例与可见性
    if (const char* def_json = algui_dock_export_layout(app.dock); def_json && *def_json) {
        app.default_dock_layout_json = def_json;
    }
    if (!app.suppress_mru_persist && !app.general_settings.dock_layout.empty()) {
        // 此时输出面板尚未挂载，导入失败直接保留默认布局。
        algui_dock_import_layout(app.dock, app.general_settings.dock_layout.c_str());
    }

    // 4) 中央文档宿主容器：在 VS 2026 卡片式 Tabbed MDI（doc_tabs）与空工作区起始页（welcome_panel）间零重建切换
    auto docs_host = algui::column(algui::Ui(app.slot_docs)).gap(0.0f);
    app.docs_host = docs_host.handle();
    auto tab = algui::tab(algui::Ui(app.docs_host), kZeroRect)
                   .variant(ALGUI_TAB_VARIANT_CARD)
                   .overflow(ALGUI_TAB_OVERFLOW_SCROLL)
                   .placement(ALGUI_TAB_TOP)
                   .tab_height(22.0f)
                   .min_width(92.0f)
                   .pad_x(10.0f)
                   .gap(2.0f)
                   .closeable(true, 1)
                   .reorderable(true)
                   .frame_border(1.0f)
                   .anim_ms(0.0f)
                   .palette({32, 32, 32, 255}, {40, 40, 41, 255}, {40, 40, 41, 255},
                            {53, 53, 53, 255}, {168, 168, 168, 255}, {245, 245, 245, 255},
                            {58, 58, 58, 255})
                   .accent({145, 132, 238, 255}, {72, 72, 72, 255});
    alg_widget_set_style_number(tab.handle(), ALG_STYLE_BORDER_RADIUS, 5.0f, ALG_STYLE_ANY_STATE);
    algui::layout_item(tab.handle()).flex_grow(1.0f);
    app.doc_tabs = tab.handle();
    apply_doc_tab_placement(app);

    auto welcome_host = algui::column(algui::Ui(app.docs_host)).gap(0.0f);
    algui::layout_item(welcome_host.handle()).flex_grow(1.0f);
    app.welcome_panel = welcome_host.handle();
    alg_widget_set_visible(app.welcome_panel, 0);

    auto no_doc_host = algui::column(algui::Ui(app.docs_host)).gap(0.0f);
    algui::layout_item(no_doc_host.handle()).flex_grow(1.0f);
    app.no_doc_panel = no_doc_host.handle();
    alg_widget_set_visible(app.no_doc_panel, 0);

    // 页 0：_启动窗口:1（MDI 顶部导航条 + 原生设计器 + 8 控点）
    app.form_page = tab.add_page("_启动窗口:1", app.icon(CompIcon::FormFile), 0u);
    algui::Column(app.form_page).gap(0.0f);
    DocTabInfo d0{};
    d0.kind = DocTabInfo::Kind::Form;
    d0.key = "form:0";
    d0.title = "_启动窗口:1";
    d0.page = app.form_page;
    d0.form_index = 0;
    auto form_row = algui::row(algui::Ui(app.form_page)).gap(0.0f);
    algui::layout_item(form_row.handle()).flex_grow(1.0f);
    auto form_left = algui::column(algui::Ui(form_row.handle())).gap(0.0f);
    algui::layout_item(form_left.handle()).flex_grow(1.0f);
    mount_doc_nav_bar(app, form_left.handle(), d0);
    app.designer_canvas = alg_widget_create_ex(form_left.handle(), "easycore.designer", &kZeroRect);
    alg_widget_set_clip_children(app.designer_canvas, 1);
    algui::layout_item(app.designer_canvas).flex_grow(1.0f);
    mount_win32_dsl_panel(app, app.form_page, form_row.handle());
    if (auto* st = static_cast<DesignerCanvasState*>(alg_widget_user_data(app.designer_canvas)))
        st->app = &app;
    const alg_rect nh_r{static_cast<float>(app.form_x), static_cast<float>(app.form_y),
                        static_cast<float>(app.form_w), static_cast<float>(app.form_h)};
    app.native_host = alg_native_host_create(app.designer_canvas, &nh_r);
    app.support_lib_settings = core::load_ide_support_lib_settings();
    app.lib_meta_cache = core::load_ide_lib_meta_cache();
    if (!app.support_lib_settings.lib_dir.empty()) {
        app.fne_host.set_preferred_lib_dir(app.support_lib_settings.lib_dir);
    }
    if (!app.support_lib_settings.core_lib.empty()) {
        app.fne_host.set_preferred_core_lib(app.support_lib_settings.core_lib);
    }
    app.fne_host.init_default_libraries(app.fne_init_error);
    if (ec::platform::env_get("OPENEASY_LIB_DIR").empty() &&
        ec::platform::env_get("EASY_LIB_DIR").empty() &&
        !app.support_lib_settings.lib_dir.empty() &&
        app.support_lib_settings.lib_dir != app.fne_host.lib_dir_utf8()) {
        std::error_code lec;
        const auto custom_ld = core::utf8_to_fs_path(app.support_lib_settings.lib_dir);
        if (std::filesystem::is_directory(custom_ld, lec)) {
            app.fne_host.scan_library_directory(app.support_lib_settings.lib_dir);
        }
    }
    enrich_scanned_from_cache(app);
    refresh_official_lib_manifest(app);
    refresh_offline_meta_catalog(app);
    if (app.fne_host.core_loaded()) {
        (void)app.fne_host.populate_sdk_metadata(app.sdk_meta, eobjparse::text::Charset::Gbk);
    } else {
        // 未加载核心库时清空 sdk_meta，由主流程报错退出
        app.sdk_meta.clear();
    }
    d0.form_id = app.fne_host.active_form_id();
    d0.canvas = app.designer_canvas;
    app.doc_list.push_back(std::move(d0));

    // 页 1：主代码页（MDI 顶部导航条 + 完整易语言表格式代码编辑器）
#ifdef _WIN32
    static constexpr const char* kInitCodeTabTitle = "窗口程序集_启动窗口";
#else
    static constexpr const char* kInitCodeTabTitle = "程序集1";
#endif
    alg_widget code_page = tab.add_page(kInitCodeTabTitle, app.icon(CompIcon::CodeFile), 0u);
    algui::Column(code_page).gap(0.0f);
    DocTabInfo d1{};
    d1.kind = DocTabInfo::Kind::Code;
    d1.key = "code:main";
    d1.title = kInitCodeTabTitle;
    d1.page = code_page;
    d1.asm_index = 0;
    mount_doc_nav_bar(app, code_page, d1);
    auto ce = algui::code_editor(algui::Ui(code_page), kZeroRect);
    algui::layout_item(ce.handle()).flex_grow(1.0f);
    configure_code_editor(app, ce.handle());
    ce.load_source(kShowcaseAssemblyCode);
    // 设置演示用边栏标记：断点 + 当前执行行 + 书签
    if (algui_code_editor_row_count(ce.handle()) > 16) {
        algui_code_editor_set_row_flags(ce.handle(), 9,  ALGUI_CODE_ROW_BREAKPOINT);
        algui_code_editor_set_row_flags(ce.handle(), 10, ALGUI_CODE_ROW_EXEC);
        algui_code_editor_set_row_flags(ce.handle(), 15, ALGUI_CODE_ROW_BOOKMARK);
    }
    app.code_editor = ce.handle();
    d1.editor = ce.handle();
    app.doc_list.push_back(std::move(d1));

    tab.on_change([](alg_widget, int32_t idx, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        sync_context_for_active_tab(a, idx);
        sync_ide_find_bar_for_active_tab(a);
        persist_ide_workspace_state(a);
    }, &app);
    algui_tab_on_closing(app.doc_tabs, [](alg_widget, int32_t idx, void* u) -> int32_t {
        // 统一交由 close_doc_tab_at 处理：附加页销毁，主设计窗/主代码页软隐藏且随时可从程序树重开
        (void)close_doc_tab_at(*static_cast<IdeApp*>(u), idx);
        return 1;
    }, &app);
    algui_tab_on_reorder(app.doc_tabs, [](alg_widget, int32_t from_idx, int32_t to_idx, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        const int32_t n = static_cast<int32_t>(a.doc_list.size());
        if (from_idx < 0 || from_idx >= n || to_idx < 0 || to_idx >= n || from_idx == to_idx) return;
        auto moved = std::move(a.doc_list[static_cast<size_t>(from_idx)]);
        a.doc_list.erase(a.doc_list.begin() + from_idx);
        a.doc_list.insert(a.doc_list.begin() + to_idx, std::move(moved));
        persist_ide_workspace_state(a);
    }, &app);
    algui_tab_on_context(app.doc_tabs, [](alg_widget tw, int32_t idx, float lx, float ly, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        const alg_rect tb = alg_widget_get_bounds(tw);
        (void)show_doc_tab_context_menu(a, idx, tb.x + lx, tb.y + ly);
    }, &app);

    // 挂载工具面板
    app.decl_docs.reserve(20);
    auto mount = [&](alg_widget slot, const char* json) -> algui::DeclDoc& {
        app.decl_docs.push_back(mount_decl_panel(app.engine, slot, json));
        auto& d = app.decl_docs.back();
        if (!d.ok() || d.warning_count() > 0) app.decl_zero_diag = false;
        return d;
    };

    // 5.-1) 中央空工作区 VS 2026 起始页（默认隐藏，交互式无工程启动与「关闭工程」后展示）
    {
        auto& d_welcome = mount(app.welcome_panel, kWelcomePanelJson);
        app.welcome_recent_list = d_welcome.find("welcome_recent_list");
        app.welcome_path = d_welcome.find("welcome_path");
        app.welcome_path_warn = d_welcome.find("welcome_path_warn");
        app.welcome_tpl = d_welcome.find("welcome_tpl");
        app.welcome_cat_tree = d_welcome.find("welcome_cat_tree");
        app.welcome_tpl_desc = d_welcome.find("welcome_tpl_desc");
        if (app.welcome_path) {
            attach_edit_box_context_menu(app, app.welcome_path);
            algui_edit_box_on_change(app.welcome_path, [](alg_widget, void* u) {
                if (auto* a = static_cast<IdeApp*>(u)) refresh_welcome_path_warn(*a);
            }, &app);
            refresh_welcome_path_warn(app);
        }
        if (app.welcome_cats.nodes.empty()) {
            const int32_t r_all = app.welcome_cats.add(-1, "全部模板", CompIcon::Folder);
#ifdef _WIN32
            app.welcome_cats.add(r_all, "Windows 程序", CompIcon::FormFile);
            app.welcome_cats.add(r_all, "Linux 程序", CompIcon::CodeFile);
#else
            app.welcome_cats.add(r_all, "Linux 程序", CompIcon::CodeFile);
            app.welcome_cats.add(r_all, "Windows 程序", CompIcon::CodeFile);
#endif
            app.welcome_cats.add(r_all, "全平台程序", CompIcon::FormFile);
            app.welcome_cats.add(r_all, "移动原生程序 (实验性)", CompIcon::FormFile);
        }
        if (app.welcome_cat_tree) {
            alg_item_model m{};
            m.struct_size = sizeof(m);
            m.user = &app.welcome_cats;
            m.row_count = &tm_rows;
            m.cell_text = &tm_text;
            m.child_count = &tm_child_count;
            m.child_at = &tm_child_at;
            algui_tree_set_model(app.welcome_cat_tree, &m);
            algui_tree_expand_all(app.welcome_cat_tree);
            algui_tree_set_selected(app.welcome_cat_tree, 0);
            algui_tree_on_select(app.welcome_cat_tree, [](alg_widget, int32_t id, void* u) {
                if (auto* a = static_cast<IdeApp*>(u)) refresh_welcome_tpl_list(*a, id);
            }, &app);
        }
        if (app.welcome_tpl) {
            const float col_w[1] = {0.0f};
            const char* col_t[1] = {"模板"};
            algui::ListView(app.welcome_tpl)
                .columns(col_w, col_t, 1)
                .view_mode(ALG_LIST_VIEW_ICON)
                .tile_size(146.0f, 66.0f)
                .icon_size(20.0f)
                .item_gap(6.0f);
            algui_list_view_on_select(app.welcome_tpl, [](alg_widget, int32_t row, void* u) {
                auto& a = *static_cast<IdeApp*>(u);
                if (a.welcome_tpl_desc && row >= 0 &&
                    row < static_cast<int32_t>(a.welcome_tpl_visible.size())) {
                    alg_widget_set_text(
                        a.welcome_tpl_desc,
                        welcome_tpl_desc_text(a, kWelcomeTpls[a.welcome_tpl_visible[static_cast<size_t>(row)]]));
                }
            }, &app);
            algui_list_view_on_activate(app.welcome_tpl, [](alg_widget, int32_t, void* u) {
                if (auto* a = static_cast<IdeApp*>(u)) welcome_try_create(*a);
            }, &app);
            refresh_welcome_tpl_list(app, 0);
        }
        if (app.welcome_recent_list) {
            alg_list_column wcols[2]{
                {"工程", 168.0f, 100.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                {"路径", 0.0f,   160.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
            };
            algui::ListView(app.welcome_recent_list).column_defs(wcols, 2);
            algui_list_view_on_activate(app.welcome_recent_list, [](alg_widget, int32_t row, void* u) {
                auto& a = *static_cast<IdeApp*>(u);
                if (row >= 0 && static_cast<size_t>(row) < a.welcome_recent_paths.size()) {
                    const std::string p = a.welcome_recent_paths[static_cast<size_t>(row)];
                    request_open_eproject(a, p, true);
                }
            }, &app);
            refresh_welcome_recent_list(app);
        }
        d_welcome.on_command([&app](alg_widget, std::string_view cmd, std::string_view) {
            if (cmd == "welcome.create") {
                welcome_try_create(app);
            } else if (cmd == "welcome.browse_path") {
                std::string dir = welcome_path_text(app);
#ifdef _WIN32
                if (pick_native_folder(app, "选择工程创建目录", dir) && !dir.empty()) {
                    if (app.welcome_path) alg_widget_set_text(app.welcome_path, dir.c_str());
                    refresh_welcome_path_warn(app);
                }
#else
                open_ide_file_dialog(
                    app, ALGUI_FILE_DLG_FOLDER, "选择工程创建目录", nullptr,
                    [&app](const std::string& picked) {
                        if (picked.empty() || !app.welcome_path) return;
                        alg_widget_set_text(app.welcome_path, picked.c_str());
                        refresh_welcome_path_warn(app);
                    },
                    true, 0, nullptr, nullptr, dir.empty() ? nullptr : dir.c_str());
#endif
            } else if (cmd == "welcome.open") {
                request_open_eproject_dialog(app);
            }
        });
    }
    {
        auto& d_nodoc = mount(app.no_doc_panel, kNoDocPanelJson);
        d_nodoc.on_command([&app](alg_widget, std::string_view cmd, std::string_view) {
            if (cmd == "nodoc.open_form") open_doc_by_key(app, "form:0");
            else if (cmd == "nodoc.open_code") open_doc_by_key(app, "code:main");
        });
    }

    // 5.0a) 顶部「快速编译工具条」（VS 风格 Debug/普通/静态 + Win32/x64 + 快速启动/编译）
    {
        auto& d_bld = mount(app.slot_build_tb, kBuildBarJson);
        app.build_cfg_cb = d_bld.find("build_cfg");
        app.build_arch_cb = d_bld.find("build_arch");
        app.build_run_btn = d_bld.find("build_run");
        app.build_compile_btn = d_bld.find("build_comp");
        app.build_cfg_labels = {"Debug", "普通编译", "静态编译"};
        app.build_arch_labels = {"Win32", "x64", "Linux x64", "Android x64", "Android ARM64", "Android ARMv7a"};
        if (app.build_cfg_cb) {
            const alg_item_model cfg_m = make_string_vec_model(&app.build_cfg_labels);
            algui_combo_box_set_model(app.build_cfg_cb, &cfg_m);
            algui_combo_box_on_change(app.build_cfg_cb, [](alg_widget, int32_t id, void* u) {
                auto& a = *static_cast<IdeApp*>(u);
                if (a.build_bar_syncing || id < 0) return;
                a.build_toolbar_mode = (id == 1) ? core::BuildMode::Dynamic
                                     : (id == 2) ? core::BuildMode::Static
                                                 : core::BuildMode::Debug;
                sync_build_toolbar(a);
                const char* cname = (id == 1) ? "普通编译 (动态发布)"
                                  : (id == 2) ? "静态编译 (--static)"
                                              : "Debug (源码级调试)";
                sync_status_and_title(a, (std::string("快速编译配置已切换为: ") + cname).c_str());
                log_out(a, ALG_CONSOLE_INFO, std::string("快速编译配置已切换为: ") + cname);
            }, &app);
        }
        if (app.build_arch_cb) {
            const alg_item_model arch_m = make_string_vec_model(&app.build_arch_labels);
            algui_combo_box_set_model(app.build_arch_cb, &arch_m);
            algui_combo_box_on_change(app.build_arch_cb, [](alg_widget, int32_t id, void* u) {
                auto& a = *static_cast<IdeApp*>(u);
                if (a.build_bar_syncing || id < 0) return;
                if (id <= 5) set_default_build_arch(a, static_cast<core::BuildArch>(id));
            }, &app);
        }
        app.build_run_icon_dark   = make_component_icon(app.engine, CompIcon::RunPlay, false);
        app.build_run_icon_light  = make_component_icon(app.engine, CompIcon::RunPlay, true);
        app.build_comp_icon_dark  = make_component_icon(app.engine, CompIcon::BuildHammer, false);
        app.build_comp_icon_light = make_component_icon(app.engine, CompIcon::BuildHammer, true);
        if (app.build_run_btn) {
            algui_icon_button_set_icon(app.build_run_btn,
                                       app.light_theme ? app.build_run_icon_light : app.build_run_icon_dark);
            algui_icon_button_set_icon_align(app.build_run_btn, ALGUI_ICON_LEFT);
            algui_icon_button_set_icon_size(app.build_run_btn, 13.0f);
            algui_icon_button_set_gap(app.build_run_btn, 5.0f);
            alg_widget_on_click(app.build_run_btn, [](alg_widget, void* u) {
                (void)run_with_build_toolbar(*static_cast<IdeApp*>(u));
            }, &app);
        }
        if (app.build_compile_btn) {
            algui_icon_button_set_icon(app.build_compile_btn,
                                       app.light_theme ? app.build_comp_icon_light : app.build_comp_icon_dark);
            algui_icon_button_set_icon_align(app.build_compile_btn, ALGUI_ICON_LEFT);
            algui_icon_button_set_icon_size(app.build_compile_btn, 13.0f);
            algui_icon_button_set_gap(app.build_compile_btn, 5.0f);
            alg_widget_on_click(app.build_compile_btn, [](alg_widget, void* u) {
                (void)compile_with_build_toolbar(*static_cast<IdeApp*>(u));
            }, &app);
        }
        sync_build_toolbar(app);
    }

    // 5.0) 绑定当前活动 MDI 文档页签内嵌导航条（对象/程序集 + 子程序/事件）
    bind_active_locate_bar(app, start_code ? 1 : 0);

    // 5a) 左侧「程序」
    auto& d_prog = mount(app.slot_prog, kProgramPanelJson);
    app.prog_tree = d_prog.find("prog_tree");
    app.prog_search = d_prog.find("prog_search");
    if (app.prog_search) {
        alg_widget_set_style_number(app.prog_search, "search-mode", 1.0f, ALG_STYLE_ANY_STATE);
        attach_edit_box_context_menu(app, app.prog_search);
    }
    if (app.prog_tree) {
        alg_widget_set_style_number(app.prog_tree, "tree-root-buttons", 0.0f, ALG_STYLE_ANY_STATE);
    }
    populate_program_tree(app);
    algui::Tree(app.prog_tree)
        .on_select([](alg_widget, int32_t id, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            if (id < 0 || id >= static_cast<int32_t>(a.prog_model.nodes.size())) return;
            const auto& nd = a.prog_model.nodes[static_cast<size_t>(id)];
            if (nd.node_kind != TreeNodeKind::ModuleRef && nd.node_kind != TreeNodeKind::ModuleSymbol) return;
            core::HintTableDoc doc;
            if (build_prog_module_node_doc(a, nd, &doc)) {
                show_ide_hint_doc(a, !nd.detail_text.empty() ? nd.detail_text : nd.label,
                                  std::move(doc), /*activate_tab=*/true);
            } else if (!nd.detail_text.empty()) {
                show_ide_hint(a, nd.detail_text, /*activate_tab=*/true);
            }
        }, &app)
        .on_activate([](alg_widget, int32_t id, void* u) -> int32_t {
        auto& a = *static_cast<IdeApp*>(u);
        if (id >= 0 && id < static_cast<int32_t>(a.prog_model.nodes.size())) {
            const auto node = a.prog_model.nodes[static_cast<size_t>(id)];
            // 分组目录与可展开模块节点的展开/收起交给展开箭头、双击与左右键，单击仅选中不反复切换
            if (node.node_kind == TreeNodeKind::Folder) {
                return 0;
            }
            if ((node.node_kind == TreeNodeKind::PicResource ||
                 node.node_kind == TreeNodeKind::SoundResource) && node.res_id != 0u) {
                // 单击树里的资源：跳到资源页并高亮该资源行；双击才打开资源属性窗口
                (void)focus_resource_row_by_id(a, node.res_id);
                return 1;
            }
            if (node.node_kind == TreeNodeKind::ModuleRef || node.node_kind == TreeNodeKind::ModuleSymbol) {
                core::HintTableDoc doc;
                if (build_prog_module_node_doc(a, node, &doc)) {
                    show_ide_hint_doc(a, !node.detail_text.empty() ? node.detail_text : node.label,
                                      std::move(doc), /*activate_tab=*/true);
                } else if (!node.detail_text.empty()) {
                    show_ide_hint(a, node.detail_text, /*activate_tab=*/true);
                }
                return 1;
            }
            if (node.node_kind == TreeNodeKind::DataType && node.data_type_index >= 0) {
                (void)focus_datatype_decl(a, node.data_type_index);
                return 1;
            }
            if (node.node_kind == TreeNodeKind::Subroutine && node.asm_index >= 0) {
                (void)focus_subroutine_decl(a, node.asm_index, node.handler_id, node.label);
                return 1;
            }
            if (node.node_kind == TreeNodeKind::DllCommand && node.dll_cmd_index >= 0) {
                (void)focus_dll_command_decl(a, node.dll_cmd_index);
                return 1;
            }
            if (node.doc_key == "dialog:module_manager") {
                // 模块引用表双击才弹出系统多选模块对话框，单击仅选中
                return 0;
            }
            if (!node.doc_key.empty()) { open_doc_by_key(a, node.doc_key, node.asm_index); return 1; }
            if (node.doc_tab >= 0) { select_doc_tab(a, node.doc_tab); return 1; }
        }
        return 0;
    }, &app);
    if (app.prog_tree) {
        algui_tree_on_double_click(app.prog_tree, [](alg_widget, int32_t id, void* u) -> int32_t {
            auto& a = *static_cast<IdeApp*>(u);
            if (id >= 0 && id < static_cast<int32_t>(a.prog_model.nodes.size())) {
                const auto& node = a.prog_model.nodes[static_cast<size_t>(id)];
                if (node.node_kind == TreeNodeKind::PicResource && node.res_id != 0u) {
                    open_image_res_prop_dialog(a, true, nullptr, node.res_id);
                    return 1;
                }
                if (node.node_kind == TreeNodeKind::SoundResource && node.res_id != 0u) {
                    open_sound_res_prop_dialog(a, true, nullptr, node.res_id);
                    return 1;
                }
                if (node.doc_key == "dialog:module_manager") {
                    pick_and_reference_ec_modules(a, a.window);
                    return 1;
                }
            }
            return 0;
        }, &app);
        algui_tree_on_expand(app.prog_tree, [](alg_widget, int32_t id, int32_t expanded, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            if (a.prog_tree_binding || !a.has_loaded_project) return;
            if (id < 0 || static_cast<size_t>(id) >= a.prog_model.nodes.size()) return;
            const std::string key = prog_tree_node_state_key(a.prog_model.nodes[static_cast<size_t>(id)]);
            if (expanded != 0) a.prog_tree_expanded.insert(key);
            else a.prog_tree_expanded.erase(key);
            // 不写回工程 editFilter 的展开位：展开状态只在本次会话保留，重新打开工程默认全收缩。
        }, &app);
        algui_tree_on_context_menu(app.prog_tree, [](alg_widget, int32_t id, float x, float y, void* u) -> int32_t {
            return show_prog_tree_context_menu(*static_cast<IdeApp*>(u), id, x, y);
        }, &app);
        alg_widget_on_key(app.prog_tree, [](alg_widget, int32_t key, int32_t shift, int32_t ctrl,
                                            int32_t alt, void* u) -> int32_t {
            if (key == ALG_KEY_DELETE && !shift && !ctrl && !alt) {
                return delete_selected_prog_tree_item_cmd(*static_cast<IdeApp*>(u)) ? 1 : 0;
            }
            return 0;
        }, &app);
    }

    // 5b) 左侧「支持库」（实时搜索 + 可展开库/分类/命令/数据类型/常量树 + 选中详情输出）
    auto& d_lib = mount(app.slot_lib, kLibraryPanelJson);
    app.lib_tree = d_lib.find("lib_tree");
    app.lib_search = d_lib.find("lib_search");
    if (app.lib_search) {
        alg_widget_set_style_number(app.lib_search, "search-mode", 1.0f, ALG_STYLE_ANY_STATE);
        attach_edit_box_context_menu(app, app.lib_search);
    }
    if (app.lib_tree) {
        alg_widget_set_style_number(app.lib_tree, "tree-root-buttons", 0.0f, ALG_STYLE_ANY_STATE);
    }
    populate_library_tree(app);
    if (app.lib_search) {
        algui::EditBox(app.lib_search).on_change([](alg_widget, void* u) {
            schedule_lib_search_refresh(*static_cast<IdeApp*>(u));
        }, &app);
    }
    if (app.lib_tree) {
        algui::Tree(app.lib_tree)
            .on_select([](alg_widget, int32_t id, void* u) {
                auto& a = *static_cast<IdeApp*>(u);
                if (id >= 0 && id < static_cast<int32_t>(a.lib_model.nodes.size())) {
                    const auto& nd = a.lib_model.nodes[static_cast<size_t>(id)];
                    if (!nd.detail_text.empty()) {
                        core::HintTableDoc doc;
                        if (build_lib_node_doc(a, nd, &doc)) {
                            show_ide_hint_doc(a, nd.detail_text, std::move(doc), /*activate_tab=*/true);
                        } else {
                            show_ide_hint(a, nd.detail_text, /*activate_tab=*/true);
                        }
                    }
                }
            }, &app)
            .on_activate([](alg_widget, int32_t id, void* u) -> int32_t {
                auto& a = *static_cast<IdeApp*>(u);
                if (id >= 0 && id < static_cast<int32_t>(a.lib_model.nodes.size())) {
                    const auto nd = a.lib_model.nodes[static_cast<size_t>(id)];
                    if (!nd.detail_text.empty()) {
                        core::HintTableDoc doc;
                        if (build_lib_node_doc(a, nd, &doc)) {
                            show_ide_hint_doc(a, nd.detail_text, std::move(doc), /*activate_tab=*/true);
                        } else {
                            show_ide_hint(a, nd.detail_text, /*activate_tab=*/true);
                        }
                    }
                    // 支持库根节点与分类/数据类型节点的展开/折叠由展开箭头、双击与左右键控制，
                    // 单击行体仅选中并刷新底部提示，避免点箭头或双击时二次反转
                    if (!nd.detail_text.empty()) return 1;
                }
                return 0;
            }, &app);
        algui_tree_on_context_menu(app.lib_tree, [](alg_widget, int32_t id, float x, float y, void* u) -> int32_t {
            return show_lib_tree_context_menu(*static_cast<IdeApp*>(u), id, x, y);
        }, &app);
    }

    // 左侧属性面板（对象下拉 + 属性表 + 事件下拉，同步 .fne 属性）
    auto& d_prop = mount(app.slot_prop, kPropertyPanelJson);
    app.prop_target = d_prop.find("prop_target");
    app.prop_grid = d_prop.find("prop_grid");
    app.prop_event = d_prop.find("prop_event");
    if (app.prop_event) {
        alg_widget_set_style_number(app.prop_event, "combo-event-badges", 1.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(app.prop_event, ALGUI_STYLE_COMBO_POPUP_ITEMS, 12.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(app.prop_event, ALGUI_STYLE_COMBO_POPUP_H, 320.0f, ALG_STYLE_ANY_STATE);
        algui_combo_box_on_dropdown(app.prop_event, [](alg_widget, void* u) -> int32_t {
            refresh_prop_event_combo(*static_cast<IdeApp*>(u));
            return 0;
        }, &app);
        algui_combo_box_on_change(app.prop_event, [](alg_widget, int32_t idx, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            if (a.prop_event_syncing || idx <= 0) return;
            const size_t ev_i = static_cast<size_t>(idx - 1);
            if (ev_i < a.prop_event_options.size()) {
                const auto ev = a.prop_event_options[ev_i];
                if (!ev.is_separator) {
                    (void)open_or_create_unit_event(a, a.selected_live_unit, ev);
                }
            }
            a.prop_event_syncing = true;
            algui_combo_box_set_selected(a.prop_event, 0);
            a.prop_event_syncing = false;
        }, &app);
    }
    if (app.fne_host.core_loaded()) {
        algui_combo_box_on_change(app.prop_target, [](alg_widget, int32_t idx, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            if (!a.prop_target_syncing && !is_project_windowless(a) && idx >= 0) {
                if (a.prop_target_has_multi_header) {
                    if (idx == 0) return; // 保持当前多选公共属性视图
                    const size_t uidx = static_cast<size_t>(idx - 1);
                    if (uidx == 0) select_designer_units(a, {}, 0);
                    else select_designer_units(a, {uidx}, uidx);
                    return;
                }
                const size_t uidx = static_cast<size_t>(idx);
                if (uidx == 0) a.selected_live_units.clear();
                else a.selected_live_units = {uidx};
                populate_fne_property_grid(a, uidx);
                const auto& units = active_designer(a).units(a);
                if (uidx < units.size()) {
                    const auto& lu = units[uidx];
                    show_unit_type_hint(a, lu.data_type, lu.type_name);
                }
                if (is_active_tab_form(a)) refresh_locate_toolbar(a);
                sync_toolbar_state(a);
                sync_statusbar_context_only(a);
                if (a.designer_canvas) alg_widget_invalidate(a.designer_canvas);
            }
        }, &app);
        algui::PropertyGrid(app.prop_grid).vs2026_dark_theme().row_height(20.0f).name_width(82.0f)
            .on_change([](alg_widget, int32_t row, const char* val, uint32_t col, void* u) {
                auto& a = *static_cast<IdeApp*>(u);
                (void)apply_prop_grid_value_change(a, row, val ? std::string(val) : std::string{}, col);
            }, &app);
        algui_prop_grid_on_select(app.prop_grid, [](alg_widget, int32_t row, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            if (row < 0 || static_cast<size_t>(row) >= a.live_props.size()) return;
            const auto& p = a.live_props[static_cast<size_t>(row)];
            const auto& designer = active_designer(a);
            const auto& units = designer.units(a);
            std::string hint;
            const core::SdkTypeMeta* hint_tm = nullptr;
            const core::SdkPropertyMeta* hint_sp = nullptr;
            if (p.index < 0 && p.name == "名称") {
                hint = "    属性“名称”：\n    当前组件在程序代码中引用的唯一标识符名称。\n";
            } else if (a.selected_live_unit < units.size()) {
                const auto& lu = units[a.selected_live_unit];
                const core::SdkTypeMeta* tm = a.sdk_meta.find_type_by_id(lu.data_type);
                if (!tm && !lu.type_name.empty()) tm = a.sdk_meta.find_type_by_name(lu.type_name);
                if (tm) {
                    for (const auto& sp : tm->properties) {
                        if (designer.kind() == DesignerKind::Win32 && !sp.is_element &&
                            sp.member_id == static_cast<uint32_t>(p.index + 1)) {
                            hint = core::format_lib_property_hint(*tm, sp, a.sdk_meta);
                            hint_tm = tm;
                            hint_sp = &sp;
                            break;
                        }
                    }
                    if (hint.empty()) {
                        for (const auto& sp : tm->properties) {
                            if (!sp.is_element && sp.name == p.name) {
                                hint = core::format_lib_property_hint(*tm, sp, a.sdk_meta);
                                hint_tm = tm;
                                hint_sp = &sp;
                                break;
                            }
                        }
                    }
                }
            }
            if (hint.empty() && !p.description.empty()) {
                hint = "    属性“" + p.name + "”：\n    " + p.description + "\n";
            }
            if (hint.empty() && !p.name.empty()) {
                static const std::pair<const char*, const char*> kHostPropHints[] = {
                    {"左边", "组件左边界相对于父容器客户区左边界的水平距离（单位：像素）。"},
                    {"顶边", "组件顶边界相对于父容器客户区顶边界的垂直距离（单位：像素）。"},
                    {"宽度", "组件的显示宽度（单位：像素）。"},
                    {"高度", "组件的显示高度（单位：像素）。"},
                    {"标记", "供用户在程序运行期间自由存取的附加文本信息。"},
                    {"可视", "指定组件在程序运行时是否可见。"},
                    {"禁止", "指定组件在程序运行时是否禁止响应用户输入事件。"},
                    {"鼠标指针", "指定鼠标移动到组件上方时显示的光标样式。"},
                };
                for (const auto& [pn, desc] : kHostPropHints) {
                    if (p.name == pn) {
                        hint = "    属性“" + p.name + "”：\n    " + desc + "\n";
                        break;
                    }
                }
            }
            if (!hint.empty()) {
                if (hint_tm && hint_sp) {
                    show_ide_hint_doc(a, hint, core::build_lib_property_table(*hint_tm, *hint_sp, a.sdk_meta),
                                      /*activate_tab=*/false, /*update_status=*/false);
                } else {
                    show_ide_hint(a, hint, /*activate_tab=*/false, /*update_status=*/false);
                }
            }
            if (a.debug_readonly) {
                sync_status_and_title(a, "当前处于调试只读模式，结束调试后可修改属性");
            } else if (designer.kind() == DesignerKind::Universal && !designer.is_editable(a) && a.universal.preview) {
                sync_status_and_title(a, "当前处于预览模式（属性只读）· 点击画布左上「设计」即可直接编辑属性");
            }
        }, &app);
        algui_prop_grid_on_action(app.prop_grid, [](alg_widget, int32_t row, void* u) {
            handle_prop_grid_action(*static_cast<IdeApp*>(u), row);
        }, &app);
        refresh_prop_target_combo(app, 0);
    } else {
        algui::ComboBox(app.prop_target).add("_启动窗口 (窗口)").add("窗口程序集_启动窗口").select(0);
        if (app.prop_event) algui::ComboBox(app.prop_event).add("选择加入事件处理子程序...").select(0);
        algui::PropertyGrid(app.prop_grid).vs2026_dark_theme().row_height(20.0f).name_width(78.0f)
            .on_change([](alg_widget, int32_t row, const char* val, uint32_t col, void* u) {
                auto& a = *static_cast<IdeApp*>(u);
                const std::string v = val ? val : "";
                if (a.debug_readonly) return;
                if (row == 2) a.form_title = v;
                else if (row == 3) a.form_x = std::clamp(std::atoi(v.c_str()), 4, 240);
                else if (row == 4) a.form_y = std::clamp(std::atoi(v.c_str()), 4, 180);
                else if (row == 5) a.form_w = std::clamp(std::atoi(v.c_str()), 180, 4096);
                else if (row == 6) a.form_h = std::clamp(std::atoi(v.c_str()), 120, 4096);
                else if (row == 8 && col != ALGUI_PROP_COLOR_DEFAULT) a.form_bg_rgb = col & 0xFFFFFFu;
                else if (row == 12) {
                    a.show_grid = (v == "真");
                    if (a.code_editor) algui::CodeEditor(a.code_editor).show_grid(a.show_grid);
                }
                sync_native_form(a);
                log_out(a, ALG_CONSOLE_INFO, "属性更新 [行 " + std::to_string(row) + "] → " + v);
            }, &app);
    }
    if (app.prop_grid) {
        algui_prop_grid_on_context_menu(
            app.prop_grid,
            [](alg_widget, int32_t row, float wx, float wy, void* u) -> int32_t {
                return show_prop_grid_context_menu(*static_cast<IdeApp*>(u), row, wx, wy);
            },
            &app);
    }

    // 5d) 右侧「窗口组件箱」（单个超级列表框驱动 LIST / ICON / TILE 三视图 + 实时搜索）
    auto& d_tb = mount(app.slot_toolbox, kToolboxPanelJson);
    mount_ai_panel(app);
    mount_git_panel(app);
    app.tb_search = d_tb.find("tb_search");
    if (app.tb_search) {
        alg_widget_set_style_number(app.tb_search, "search-mode", 1.0f, ALG_STYLE_ANY_STATE);
        attach_edit_box_context_menu(app, app.tb_search);
    }
    app.tb_mode_btn = d_tb.find("btn_tb_mode");
    app.tb_list = d_tb.find("tb_list");
    d_tb.on_command([&app](alg_widget, std::string_view cmd, std::string_view) {
        if (cmd == "toolbox.cycle_mode") cycle_toolbox_mode(app);
    });
    const float tb_w[1] = {0.0f};
    const char* tb_t[1] = {"组件"};
    algui::ListView tb_lv(app.tb_list);
    tb_lv.columns(tb_w, tb_t, 1).group_full_toggle(true);
    app.tb_group_basic = tb_lv.add_group("基本组件");
    app.tb_group_extra = tb_lv.add_group("扩展组件");
    rebuild_toolbox(app);
    tb_lv.on_select([](alg_widget w, int32_t id, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (a.debug_readonly) return;
        (void)w;
        if (id >= 0 && static_cast<size_t>(id) < a.visible_toolbox_indices.size()) {
            const int32_t ci = a.visible_toolbox_indices[static_cast<size_t>(id)];
            if (ci >= 0 && static_cast<size_t>(ci) < a.toolbox_items.size()) {
                const auto& item = a.toolbox_items[static_cast<size_t>(ci)];
                if (item.name == "指针") {
                    a.armed_tool_name.clear();
                    a.armed_tool_data_type = 0;
                    sync_status_and_title(a, "设计模式: 指针选择（可框选 / 拖拉组件）");
                } else {
                    a.armed_tool_name = item.name;
                    a.armed_tool_data_type = item.data_type;
                    const uint32_t hint_dt = item.data_type != 0u
                        ? item.data_type
                        : a.fne_host.find_unit_type_by_name(item.name.c_str());
                    show_unit_type_hint(a, hint_dt, item.name);
                    sync_status_and_title(a, ("放置模式 [" + item.name + "]：在设计窗单击放默认尺寸或拖出虚线框（按住 Shift 连续放置 · Esc 取消）").c_str());
                }
            }
        }
    }, &app);
    algui_list_view_on_activate(app.tb_list, [](alg_widget, int32_t id, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (a.debug_readonly) return;
        if (id >= 0 && static_cast<size_t>(id) < a.visible_toolbox_indices.size()) {
            const int32_t ci = a.visible_toolbox_indices[static_cast<size_t>(id)];
            if (ci >= 0 && static_cast<size_t>(ci) < a.toolbox_items.size()) {
                const auto& item = a.toolbox_items[static_cast<size_t>(ci)];
                place_component_from_toolbox(a, item.name.c_str(), item.data_type);
                disarm_toolbox_tool(a, /*quiet=*/true);
            }
        }
    }, &app);
    algui::EditBox(app.tb_search).on_change([](alg_widget, void* u) {
        rebuild_toolbox(*static_cast<IdeApp*>(u));
    }, &app);
    const alg_list_view_mode saved_tb_mode =
        app.suppress_mru_persist ? ALG_LIST_VIEW_LIST :
        (app.general_settings.toolbox_view_mode == "icon") ? ALG_LIST_VIEW_ICON :
        (app.general_settings.toolbox_view_mode == "tile") ? ALG_LIST_VIEW_TILE : ALG_LIST_VIEW_LIST;
    apply_toolbox_mode(app, start_icon_mode ? ALG_LIST_VIEW_ICON : saved_tb_mode);

    // 5e) 底部「提示」、「错误列表」、「输出」与「查找符号结果」
    auto& d_hint = mount(app.slot_hint, kHintPanelJson);
    app.hint_memo = d_hint.find("hint_memo");
    if (app.hint_memo) {
        algui::layout_item(app.hint_memo).flex_grow(1.0f);
        algui_edit_box_on_context_menu(app.hint_memo, [](alg_widget, float wx, float wy, void* u) -> int32_t {
            return show_hint_memo_context_menu(*static_cast<IdeApp*>(u), wx, wy);
        }, &app);
        const char* init_hint = alg_widget_get_text(app.hint_memo);
        if (init_hint) app.hint_raw_text = init_hint;
    }
    // 提示面板表格视图（与文本编辑框互斥显示，按 ui.hintViewMode 切换）
    if (alg_widget hint_root = d_hint.find("hint_root")) {
        app.hint_table_view = alg_widget_create_ex(hint_root, "easycore.hint_table", &kZeroRect);
        if (app.hint_table_view) {
            alg_widget_set_focusable(app.hint_table_view, 0);
            algui::layout_item(app.hint_table_view).flex_grow(1.0f);
            alg_widget_set_visible(app.hint_table_view, 0);
            if (auto* hs = static_cast<HintTableState*>(alg_widget_user_data(app.hint_table_view));
                hs && hs->magic == kHintTableMagic) {
                hs->app = &app;
                hs->source_text = app.hint_raw_text;
                hs->doc_dirty = true;
            }
        }
    }
    apply_hint_view_mode(app, app.general_settings.hint_view_mode == 1, /*persist=*/false);
    auto& d_err = mount(app.slot_errors, kErrorListPanelJson);
    app.err_list = d_err.find("err_list");
    app.err_search = d_err.find("err_search");
    app.err_scope_cb = d_err.find("err_scope");
    app.err_btn_e = d_err.find("btn_err_e");
    app.err_btn_w = d_err.find("btn_err_w");
    app.err_btn_m = d_err.find("btn_err_m");
    if (app.err_scope_cb) {
        algui::ComboBox(app.err_scope_cb).add("整个解决方案").add("当前文档").select(0);
        algui_combo_box_on_change(app.err_scope_cb, [](alg_widget, int32_t idx, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            a.err_scope_mode = (idx == 1) ? 1 : 0;
            rebuild_error_list(a);
        }, &app);
    }
    algui::ComboBox(d_err.find("err_source")).add("生成 + IntelliSense").add("仅生成").select(0);
    for (alg_widget b : {app.err_btn_e, app.err_btn_w, app.err_btn_m}) {
        if (b) { alg_button_set_checkable(b, 1); alg_button_set_checked(b, 1); }
    }
    d_err.on_command([&app](alg_widget b, std::string_view cmd, std::string_view) {
        if (cmd == "err.copy") {
            if (copy_selected_error_diag_cmd(app, false)) {
                show_ide_toast(app, "已复制错误诊断到剪贴板", 1);
            }
            return;
        }
        if (cmd == "err.clear") {
            clear_error_list_cmd(app);
            return;
        }
        const bool on = alg_button_is_checked(b) != 0;
        if (cmd == "err.toggle_e") app.filter_err = on;
        else if (cmd == "err.toggle_w") app.filter_warn = on;
        else if (cmd == "err.toggle_m") app.filter_msg = on;
        rebuild_error_list(app);
    });
    const alg_list_column err_cols[5] = {
        {"代码", 96, 64, ALG_ALIGN_LEFT, ALG_LIST_COL_SORTABLE | ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        {"说明", 0, 140, ALG_ALIGN_LEFT, ALG_LIST_COL_SORTABLE | ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        {"项目", 132, 80, ALG_ALIGN_LEFT, ALG_LIST_COL_SORTABLE | ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        {"文件", 168, 90, ALG_ALIGN_LEFT, ALG_LIST_COL_SORTABLE | ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        {"行",   64, 44, ALG_ALIGN_RIGHT, ALG_LIST_COL_SORTABLE | ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
    };
    algui::ListView(app.err_list).column_defs(err_cols, 5);
    algui_list_view_on_select(app.err_list, [](alg_widget, int32_t row, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (a.suppress_err_select_jump || row < 0) return;
        (void)jump_to_error_diag(a, static_cast<size_t>(row), /*focus_editor=*/false);
    }, &app);
    algui_list_view_on_activate(app.err_list, [](alg_widget, int32_t row, void* u) {
        if (row >= 0) (void)jump_to_error_diag(*static_cast<IdeApp*>(u), static_cast<size_t>(row), /*focus_editor=*/true);
    }, &app);
    algui_list_view_on_context_menu(app.err_list, [](alg_widget, float wx, float wy, void* u) -> int32_t {
        return show_error_list_context_menu(*static_cast<IdeApp*>(u), wx, wy);
    }, &app);
    rebuild_error_list(app);
    if (app.err_search) {
        alg_widget_set_style_number(app.err_search, "search-mode", 1.0f, ALG_STYLE_ANY_STATE);
        attach_edit_box_context_menu(app, app.err_search);
        alg_widget_on_focus(app.err_search, [](alg_widget w, int32_t focused, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            a.err_search_focused = (focused != 0);
            const char* txt = alg_widget_get_text(w);
            const bool has_txt = (txt != nullptr && txt[0] != '\0');
            alg_spring_set_target(&a.err_search_w, (a.err_search_focused || has_txt) ? 236.0f : 176.0f);
            if (a.debug_ticker) alg_widget_request_frame(a.debug_ticker, 16.0f);
        }, &app);
        algui::EditBox(app.err_search).on_change([](alg_widget w, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            schedule_err_search_refresh(a);
            const char* txt = alg_widget_get_text(w);
            const bool has_txt = (txt != nullptr && txt[0] != '\0');
            if (!a.err_search_focused && !has_txt && a.err_search_w.target > 177.0f) {
                alg_spring_set_target(&a.err_search_w, 176.0f);
                if (a.debug_ticker) alg_widget_request_frame(a.debug_ticker, 16.0f);
            }
        }, &app);
    }

    auto& d_out = mount(app.slot_output, kOutputPanelJson);
    app.out_console = d_out.find("out_console");
    if (app.out_console) {
        // 调试输出可能一次打印上万行，提高保留上限并兼顾窗口改宽时的折行重测开销。
        alg_widget_set_style_number(app.out_console, ALGUI_STYLE_CONSOLE_MAX_LINES, 20000.0f, ALG_STYLE_ANY_STATE);
        algui_console_on_context_menu(app.out_console, [](alg_widget, float wx, float wy, void* u) -> int32_t {
            return show_output_console_context_menu(*static_cast<IdeApp*>(u), wx, wy);
        }, &app);
        algui_console_on_link(app.out_console, [](alg_widget, int32_t kind, const char* target, void*) {
            open_console_link_target(kind, target != nullptr ? std::string(target) : std::string());
        }, nullptr);
    }
    app.out_auto_clear = d_out.find("out_auto_clear");
    if (app.out_auto_clear) {
        algui_check_box_set_checked(app.out_auto_clear,
                                    app.general_settings.auto_clear_output_on_debug ? 1 : 0);
        alg_widget_on_click(app.out_auto_clear, [](alg_widget w, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            a.general_settings.auto_clear_output_on_debug = (algui_check_box_is_checked(w) != 0);
            (void)core::save_ide_general_settings(a.general_settings);
        }, &app);
    }
    algui::ComboBox(d_out.find("out_source")).add("调试").add("生成").add("设计器").select(0);
    d_out.on_command([&app](alg_widget, std::string_view cmd, std::string_view) {
        if (cmd == "out.clear") {
            algui::Console(app.out_console).clear();
            sync_status_and_title(app, "已清空输出控制台");
        } else if (cmd == "out.copy") {
            if (copy_output_console_cmd(app, false)) {
                show_ide_toast(app, "已复制输出到剪贴板", 1);
            }
        } else if (cmd == "out.copy_all") {
            if (copy_output_console_cmd(app, true)) {
                show_ide_toast(app, "已复制全部输出到剪贴板", 1);
            }
        }
    });
    if (app.out_console) {
        algui_console_on_activate(app.out_console, [](alg_widget, int32_t idx, void* u) {
            (void)jump_to_output_line_cmd(*static_cast<IdeApp*>(u), idx);
        }, &app);
    }
    if (!app.fne_host.core_loaded()) {
        log_out(app, ALG_CONSOLE_WARN,
                "未加载核心支持库" +
                    (app.fne_init_error.empty() ? std::string() : ("：" + app.fne_init_error)) +
                    "（请在「工具 → 支持库配置」中指定核心支持库目录）");
    }

    {
        auto& d_sym = mount(app.slot_sym, kSearchResultsPanelJson);
        app.sym_summary_lbl = d_sym.find("sym_summary");
        app.sym_list = d_sym.find("watch_list");
        d_sym.on_command([&app](alg_widget, std::string_view cmd, std::string_view) {
            if (cmd == "sym.prev") (void)jump_adjacent_search_hit_cmd(app, -1);
            else if (cmd == "sym.next") (void)jump_adjacent_search_hit_cmd(app, 1);
            else if (cmd == "sym.find") open_global_search_dialog(app, true);
            else if (cmd == "sym.copy") (void)copy_selected_search_hit_cmd(app, false);
            else if (cmd == "sym.clear") clear_search_results_cmd(app);
        });
        if (app.sym_list) {
            alg_list_column sym_cols[3]{
                {"位置",     196.0f, 110.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                {"匹配内容", 0.0f,   160.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                {"类别",     92.0f,  68.0f,  ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
            };
            algui::ListView(app.sym_list).column_defs(sym_cols, 3);
            algui_list_view_on_activate(app.sym_list, [](alg_widget, int32_t row, void* u) {
                if (row >= 0) jump_to_search_hit(*static_cast<IdeApp*>(u), static_cast<size_t>(row));
            }, &app);
        }
        update_search_results_summary(app);
    }
    // 调用栈选中即切换源码和变量，双击或按 Enter 打开变量面板。
    {
        auto& d_stk = mount(app.slot_stk, kDebugStackPanelJson);
        app.stk_list = d_stk.find("stk_list");
        app.stk_thread = d_stk.find("stk_thread");
        app.stk_hint = d_stk.find("stk_hint");
        app.stk_back = d_stk.find("stk_back");
        d_stk.on_command([&app](alg_widget, std::string_view cmd, std::string_view) {
            if (cmd == "stack.back") execute_ide_accel_command(app, IDE_CMD_GOTO_EXEC_ROW);
        });
        algui_combo_box_on_change(app.stk_thread, [](alg_widget, int32_t row, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            if (row >= 0 && static_cast<size_t>(row) < a.debug_threads.size())
                select_debug_thread(a, a.debug_threads[row].tid);
        }, &app);
        if (app.stk_list) {
            alg_list_column stk_cols[3]{
                {"帧",       88.0f,  64.0f,  ALG_ALIGN_CENTER, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                {"子程序（双击查看变量）", 240.0f, 120.0f, ALG_ALIGN_LEFT,   ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                {"源码位置", 0.0f,   120.0f, ALG_ALIGN_LEFT,   ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
            };
            algui::ListView(app.stk_list).column_defs(stk_cols, 3);
            algui_list_view_on_select(app.stk_list, [](alg_widget, int32_t row, void* u) {
                if (row >= 0) select_debug_frame(*static_cast<IdeApp*>(u), static_cast<uint32_t>(row));
            }, &app);
            algui_list_view_on_activate(app.stk_list, [](alg_widget, int32_t row, void* u) {
                auto& a = *static_cast<IdeApp*>(u);
                if (!a.debug_session.is_paused() || row < 0 || static_cast<size_t>(row) >= a.debug_frames.size()) return;
                if (static_cast<uint32_t>(row) == a.debug_view_frame) select_debug_frame(a, a.debug_view_frame);
                algui::DockPane(a.dock).set_pane_visible(a.slot_var, true).select(a.slot_var);
            }, &app);
        }
        refresh_debug_stack_panel(app);
    }
    setup_debug_variables_panel(app, mount(app.slot_var, kDebugVariablesPanelJson));
    // 监视面板（添加/删除/清空工具条 + 实时表达式求值表 + 双击打开求值窗）
    {
        auto& d_wat = mount(app.slot_wat, kDebugWatchPanelJson);
        app.wat_list = d_wat.find("watch_list");
        app.wat_summary_lbl = d_wat.find("wat_summary");
        d_wat.on_command([&app](alg_widget, std::string_view cmd, std::string_view) {
            if (cmd == "wat.add") {
                open_eval_expr_dialog(app, true);
            } else if (cmd == "wat.del" && app.wat_list) {
                const int32_t sel = algui_list_view_selected(app.wat_list);
                if (sel >= 0 && static_cast<size_t>(sel) < app.debug_watches.size()) {
                    app.debug_watches.erase(app.debug_watches.begin() + sel);
                    refresh_debug_watches_panel(app);
                }
            } else if (cmd == "wat.clear") {
                app.debug_watches.clear();
                refresh_debug_watches_panel(app);
            }
        });
        if (app.wat_list) {
            alg_list_column wat_cols[3]{
                {"表达式", 168.0f, 96.0f,  ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                {"当前值", 0.0f,   140.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                {"类型",   112.0f, 76.0f,  ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
            };
            algui::ListView(app.wat_list).column_defs(wat_cols, 3);
            algui_list_view_on_activate(app.wat_list, [](alg_widget, int32_t row, void* u) {
                auto& a = *static_cast<IdeApp*>(u);
                if (row >= 0 && static_cast<size_t>(row) < a.debug_watches.size()) {
                    open_eval_expr_dialog(a, true, nullptr, a.debug_watches[static_cast<size_t>(row)].expr);
                } else {
                    open_eval_expr_dialog(a, true);
                }
            }, &app);
        }
        refresh_debug_watches_panel(app);
    }
    // 诊断监控面板（#179 风格真实目标进程 CPU 占用与内存实时波动曲线）
    {
        auto& d_tel = mount(app.slot_telemetry, kDebugTelemetryPanelJson);
        app.telemetry_status_lbl = d_tel.find("tel_summary");
        alg_widget tel_root = d_tel.find("tel_root");
        if (tel_root) {
            app.telemetry_view = alg_widget_create_ex(tel_root, "easycore.debug_telemetry", &kZeroRect);
            if (app.telemetry_view) {
                alg_widget_set_focusable(app.telemetry_view, 0);
                algui::layout_item(app.telemetry_view).flex_grow(1.0f);
                if (auto* st = static_cast<DebugTelemetryWidgetState*>(alg_widget_user_data(app.telemetry_view));
                    st && st->magic == kDebugTelemetryMagic) {
                    st->app = &app;
                }
            }
        }
        d_tel.on_command([&app](alg_widget, std::string_view cmd, std::string_view) {
            if (cmd == "tel.clear") {
                const bool live = app.debug_session.is_active();
                reset_debug_telemetry(app, live ? app.debug_session.process_id() : 0u, live);
            }
        });
        refresh_debug_telemetry_panel(app);
    }

    // 隐形调试事件轮询驱动控件（仅在活跃调试会话期间每 35ms 触发 ALG_WE_TICK，空载零 CPU）
    app.debug_ticker = alg_widget_create_ex(alg_window_root(app.window), "easycore.debug_ticker", &kZeroRect);
    if (app.debug_ticker) {
        if (auto* ts = static_cast<DebugTickerState*>(alg_widget_user_data(app.debug_ticker))) {
            ts->app = &app;
        }
    }
    // 窗口切回前台时即时刷新剪贴板/粘贴等工具条状态（替代空闲代码页 150ms 常驻轮询）
    alg_window_on_activate(app.window, [](alg_window, int32_t active, void* u) {
        if (!active && u) hint_table_overlay_hide(*static_cast<IdeApp*>(u));
        if (active != 0 && u) {
            sync_toolbar_state(*static_cast<IdeApp*>(u));
        }
    }, &app);

    // 底部状态栏
    auto sb = algui::status_bar(algui::Ui(root_col.handle())).size_grip(true).item_pad(8.0f);
    algui::layout_item(sb.handle()).height(22.0f);
    alg_widget_set_font_size(sb.handle(), 12.0f);
    alg_widget_set_style_color_all(sb.handle(), ALGUI_STYLE_BAR_BG, {36, 36, 36, 255});
    alg_widget_set_style_color_all(sb.handle(), ALGUI_STYLE_BAR_LINE, {56, 56, 56, 255});
    alg_widget_set_style_color_all(sb.handle(), ALGUI_STYLE_BAR_TEXT, {220, 220, 220, 255});
    alg_widget_set_style_color(sb.handle(), ALGUI_STYLE_BAR_HOVER, {56, 56, 56, 255}, ALG_STATE_HOVER);
    alg_widget_set_style_color(sb.handle(), ALGUI_STYLE_BAR_HOVER, {70, 70, 70, 255}, ALG_STATE_PRESSED);
    sb.add_spring("就绪");
    sb.add_panel("\t_启动窗口  380×250", 216.0f);
    sb.add_panel("\t组件箱: 列表", 112.0f);
    sb.add_panel("\tUTF-8", 66.0f);
    sb.add_panel("\tLF", 48.0f);
    sb.add_panel(format_build_arch_statusbar(effective_build_arch(app)));
    sb.add_panel("\tGit", 128.0f);
    sb.panel_icon(0, app.icon(CompIcon::ReadyDot))
      .panel_tooltip(1, "当前选中组件位置与尺寸 / 代码光标行列（设计期点击聚焦属性栏，代码期点击打开书签跳转）")
      .panel_tooltip(2, "点击切换组件箱视图 (列表 / 图标 / 平铺)；右键切换 Simple 单格模式")
      .panel_tooltip(3, "点击切换文件编码 (UTF-8 / GB18030)")
      .panel_tooltip(4, "点击切换行尾序列 (LF / CRLF)")
      .panel_tooltip(5, "当前编译目标架构（点击切换 Windows / Linux / Android，亦可在顶部工具条或「工具 -> 系统配置」修改）")
      .panel_tooltip(6, "当前 Git 分支与同步状态（点击打开左侧「版本控制」面板，Ctrl+Shift+G）")
      .on_click([](alg_widget w, int32_t panel, int32_t kind, void* u) {
          auto& a = *static_cast<IdeApp*>(u);
          if (panel == ALGUI_SB_SIMPLEID) { algui::StatusBar(w).simple(false); return; }
          if (panel == 2 && kind == ALGUI_SB_RCLICK) {
              algui::StatusBar(w).simple_text("●  Simple 模式 (SB_SIMPLEID=255)\t\t单击恢复多格状态栏").simple(true);
              return;
          }
          if (panel == 1 && kind == ALGUI_SB_CLICK) {
              if (is_active_tab_form(a)) (void)execute_ide_accel_command(a, IDE_CMD_FOCUS_PROP);
              else open_bookmark_jump_dialog(a, true);
          } else if (panel == 2 && kind == ALGUI_SB_CLICK) cycle_toolbox_mode(a);
          else if (panel == 3 && kind == ALGUI_SB_CLICK) { a.enc_gb18030 = !a.enc_gb18030; sync_status_and_title(a); }
          else if (panel == 4 && kind == ALGUI_SB_CLICK) { a.eol_crlf = !a.eol_crlf; sync_status_and_title(a); }
          else if (panel == 5 && kind == ALGUI_SB_CLICK) { toggle_default_build_arch(a); }
          else if (panel == 6 && kind == ALGUI_SB_CLICK) { show_git_panel(a); }
      }, &app);
    app.statusbar = sb.handle();

    // 6.5) 共享单元格原地溢出浮层（置顶挂于根控件，反哺错误列表/查找结果/调用栈/变量/监视五大高频表格）
    app.grid_cell_tip = algui_cell_tip_create(alg_window_root(app.window));
    if (app.grid_cell_tip) {
        alg_widget_set_font_size(app.grid_cell_tip, 12.0f);
        for (alg_widget lv : {app.err_list, app.sym_list, app.stk_list, app.var_list, app.wat_list}) {
            if (lv) algui_list_view_set_cell_tip(lv, app.grid_cell_tip);
        }
    }

    // 7) 窗口级快捷键表（XP TranslateAccelerator 模型）、拖放与初始主题/选中页落定
    install_ide_accelerators(app);
    alg_window_set_drop_files_handler(app.window, [](alg_window, const char* const* paths_utf8, int32_t count, float, float, void* u) {
        if (auto* a = static_cast<IdeApp*>(u)) {
            handle_ide_dropped_files(*a, paths_utf8, count);
        }
    }, &app);
    layout_title_theme_switch(app);
    alg_window_on_resize(app.window, [](alg_window, float, float, void* u) {
        hint_table_overlay_hide(*static_cast<IdeApp*>(u));
        auto& a = *static_cast<IdeApp*>(u);
        layout_title_theme_switch(a);
        layout_ide_find_bar(a);
        if (a.grid_cell_tip) algui_cell_tip_hide(a.grid_cell_tip);
        // 拖动窗口过程中只更新列宽，不重建行。
        update_error_list_column_widths(a);
    }, &app);
    // 停靠面板拖动分割条时同步重算错误列表列宽（无延迟）。
    struct DockArrangeCb {
        static void ALG_CALL run(void* u) {
            if (auto* a = static_cast<IdeApp*>(u); a && a->err_list) {
                update_error_list_column_widths(*a);
            }
        }
    };
    algui_dock_set_arrange_listener(app.dock, &DockArrangeCb::run, &app);
    apply_ide_theme(app);
    algui_layout_apply(alg_window_root(app.window));
#ifdef _WIN32
    select_doc_tab(app, start_code ? 1 : 0);
#else
    set_form0_tab_visible(app, false);
    if (app.dock && app.slot_toolbox) {
        algui::DockPane(app.dock).set_pane_visible(app.slot_toolbox, false);
    }
    if (app.dock && app.slot_align_tb) {
        algui::DockPane(app.dock).set_pane_visible(app.slot_align_tb, false);
    }
    select_doc_tab(app, 1);
#endif
    sync_toolbar_state(app);
}


} // namespace easycore_ide
