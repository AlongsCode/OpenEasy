#include "../../branding/product.h"
#include "ide_app.hpp"
#include "dialogs_ide.h"
#include "platform/ec_platform_cpp.h"

#include <algui/algui.hpp>
#include <algui/algui_buttons.h>
#include <algui/algui_edit.h>
#include <algui/algui_extras.hpp>
#include <algui/algui_popup.h>

#include <yyjson.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace easycore_ide {

namespace {

struct PkgItem {
    std::string name;
    std::string display;
    std::string version;
    std::string platforms;
    std::string license;
    std::string author;
    std::string description;
    uint64_t    size = 0;
    bool        reviewed = true;
    bool        installed = false;
};

std::string lower_copy(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

std::string format_size(uint64_t bytes) {
    char buf[64]{};
    if (bytes >= 1024ull * 1024ull) {
        std::snprintf(buf, sizeof(buf), "%.1f MB", static_cast<double>(bytes) / 1048576.0);
    } else if (bytes >= 1024ull) {
        std::snprintf(buf, sizeof(buf), "%.1f KB", static_cast<double>(bytes) / 1024.0);
    } else {
        std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
    }
    return buf;
}

void post_ui(alg_engine engine, std::function<void()> fn) {
    if (!engine) return;
    auto* box = new std::function<void()>(std::move(fn));
    auto exec = [](void* u) {
        auto* f = static_cast<std::function<void()>*>(u);
        if (f && *f) (*f)();
    };
    auto rel = [](void* u) { delete static_cast<std::function<void()>*>(u); };
    if (!alg_engine_post_ex(engine, exec, box, rel)) delete box;
}

void style_btn(alg_widget btn, bool primary, bool lt) {
    const alg_color ink       = lt ? alg_color{30, 30, 36, 255}    : alg_color{232, 232, 236, 255};
    const alg_color bd        = lt ? alg_color{196, 196, 208, 255} : alg_color{74, 74, 80, 255};
    const alg_color accent    = lt ? alg_color{99, 82, 220, 255}   : alg_color{124, 110, 236, 255};
    const alg_color accent_hv = lt ? alg_color{85, 68, 206, 255}   : alg_color{140, 126, 244, 255};
    const alg_color accent_pr = lt ? alg_color{74, 58, 192, 255}   : alg_color{106, 92, 220, 255};
    const alg_color bg        = lt ? alg_color{228, 228, 236, 255} : alg_color{52, 52, 56, 255};
    const alg_color hv        = lt ? alg_color{214, 214, 226, 255} : alg_color{68, 68, 72, 255};
    const alg_color pr        = lt ? alg_color{200, 200, 216, 255} : alg_color{44, 44, 48, 255};

    alg_widget_set_font_size(btn, 12.5f);
    if (primary) {
        alg_widget_set_style_color_all(btn, ALG_STYLE_BACKGROUND, accent);
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, accent_hv, ALG_STATE_HOVER);
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, accent_pr, ALG_STATE_PRESSED);
        alg_widget_set_style_color_all(btn, ALG_STYLE_TEXT_COLOR, alg_color{255, 255, 255, 255});
        alg_widget_set_style_color_all(btn, ALG_STYLE_BORDER_COLOR, accent);
    } else {
        alg_widget_set_style_color_all(btn, ALG_STYLE_BACKGROUND, bg);
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, hv, ALG_STATE_HOVER);
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, pr, ALG_STATE_PRESSED);
        alg_widget_set_style_color_all(btn, ALG_STYLE_TEXT_COLOR, ink);
        alg_widget_set_style_color_all(btn, ALG_STYLE_BORDER_COLOR, bd);
    }
    alg_widget_set_style_number(btn, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
}

void style_inp(alg_widget ed, bool lt) {
    const alg_color ink    = lt ? alg_color{30, 30, 36, 255}    : alg_color{232, 232, 236, 255};
    const alg_color bg     = lt ? alg_color{255, 255, 255, 255} : alg_color{43, 43, 46, 255};
    const alg_color bd     = lt ? alg_color{196, 196, 208, 255} : alg_color{74, 74, 80, 255};
    const alg_color accent = lt ? alg_color{99, 82, 220, 255}   : alg_color{124, 110, 236, 255};
    alg_widget_set_font_size(ed, 12.5f);
    alg_widget_set_style_color_all(ed, ALG_STYLE_BACKGROUND, bg);
    alg_widget_set_style_color_all(ed, ALG_STYLE_TEXT_COLOR, ink);
    alg_widget_set_style_color_all(ed, ALG_STYLE_BORDER_COLOR, bd);
    alg_widget_set_style_color(ed, ALG_STYLE_BORDER_COLOR, accent, ALG_STATE_FOCUSED);
    alg_widget_set_style_number(ed, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ed, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
}

#ifdef _WIN32
std::wstring to_wide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

// 调独立 CLI tools\easy_pkg.exe，逐行回调 stdout
bool run_pkg_cli(
    const std::string& exe_utf8,
    const std::string& args_utf8,
    const std::atomic<bool>& cancel,
    const std::function<void(const std::string&)>& on_line,
    int& out_code,
    std::string& out_err) {
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE r_pipe = nullptr, w_pipe = nullptr;
    if (!CreatePipe(&r_pipe, &w_pipe, &sa, 0)) {
        out_err = "创建进程管道失败";
        return false;
    }
    SetHandleInformation(r_pipe, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = w_pipe;
    si.hStdError = w_pipe;
    PROCESS_INFORMATION pi{};
    std::wstring cmd = L"\"" + to_wide(exe_utf8) + L"\" " + to_wide(args_utf8);
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        CloseHandle(r_pipe);
        CloseHandle(w_pipe);
        out_err = "找不到包管理命令行 tools\\easy_pkg.exe";
        return false;
    }
    CloseHandle(w_pipe);

    std::string pending;
    char buf[4096];
    DWORD got = 0;
    while (ReadFile(r_pipe, buf, sizeof(buf), &got, nullptr) && got > 0) {
        if (cancel.load()) {
            TerminateProcess(pi.hProcess, 1);
            break;
        }
        pending.append(buf, got);
        for (;;) {
            size_t nl = pending.find('\n');
            if (nl == std::string::npos) break;
            std::string line = pending.substr(0, nl);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            pending.erase(0, nl + 1);
            if (on_line && !line.empty()) on_line(line);
        }
    }
    if (!pending.empty() && on_line) on_line(pending);
    WaitForSingleObject(pi.hProcess, 5000);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    out_code = static_cast<int>(code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    CloseHandle(r_pipe);
    return true;
}
#endif

std::string find_easy_pkg_exe(const std::string& app_dir) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path base = core::utf8_to_fs_path(app_dir);
    for (const auto& cand : {
             base / "tools" / "easy_pkg.exe",
             base.parent_path().parent_path() / "bin" / "tools" / "easy_pkg.exe",
             base.parent_path().parent_path() / "out" / "setup" / "easy_pkg.exe",
         }) {
        if (fs::is_regular_file(cand, ec) && !ec) return core::fs_path_to_utf8(cand);
    }
    return {};
}

} // namespace

std::unique_ptr<DialogSession> open_pkg_manager_dialog(
    IdeApp& app, bool show, const std::string& initial_filter) {
    auto sess = create_modal_dialog_shell(app.engine, app.window, "支持库包管理 (easy_pkg) - " OE_IDE, 740, 520, true);
    if (!sess) return nullptr;

    struct State {
        IdeApp*              app = nullptr;
        DialogSession*       sess = nullptr;
        alg_engine           engine = 0;
        std::atomic<bool>    alive{true};
        std::atomic<bool>    busy{false};
        std::atomic<bool>    cancel{false};
        std::string          app_dir;
        std::string          pkg_exe;
        std::vector<PkgItem> all_pkgs;
        std::vector<size_t>  vis_idx;

        alg_widget cmb_source  = 0;
        alg_widget ed_search   = 0;
        alg_widget list_view   = 0;
        alg_widget lbl_detail  = 0;
        alg_widget prog        = 0;
        alg_widget lbl_status  = 0;
        alg_widget btn_refresh = 0;
        alg_widget btn_install = 0;
        alg_widget btn_remove  = 0;
        alg_widget btn_close   = 0;
    };

    auto st = std::make_shared<State>();
    st->app     = &app;
    st->sess    = sess.get();
    st->engine  = app.engine;
    st->app_dir = ec::platform::executable_dir();
    st->pkg_exe = find_easy_pkg_exe(st->app_dir);

    auto* holder = new std::shared_ptr<State>(st);
    sess->cleanup = [holder] {
        (*holder)->alive.store(false);
        (*holder)->cancel.store(true);
        delete holder;
    };

    const bool lt = active_light_theme();
    const alg_color bg    = lt ? alg_color{243, 243, 247, 255} : alg_color{32, 32, 32, 255};
    const alg_color ink   = lt ? alg_color{30, 30, 36, 255}    : alg_color{232, 232, 236, 255};
    const alg_color muted = lt ? alg_color{100, 100, 114, 255} : alg_color{160, 160, 172, 255};
    const alg_color inp_bg = lt ? alg_color{255, 255, 255, 255} : alg_color{43, 43, 46, 255};
    const alg_color inp_bd = lt ? alg_color{196, 196, 208, 255} : alg_color{74, 74, 80, 255};
    const alg_color accent = lt ? alg_color{99, 82, 220, 255}   : alg_color{124, 110, 236, 255};
    const alg_color sel_bg = lt ? alg_color{226, 224, 248, 255} : alg_color{66, 62, 108, 255};
    const alg_rect zr{0.0f, 0.0f, 0.0f, 0.0f};

    alg_widget root = alg_window_root(sess->win);
    auto col = algui::column(algui::Ui(root)).fill_parent(true).padding(16.0f).gap(10.0f).background(bg);

    // 顶部筛选与源切换行
    auto top_row = algui::row(algui::Ui(col.handle())).gap(8.0f);
    algui::layout_item(top_row.handle()).height(28.0f);

    st->ed_search = alg_widget_create_ex(top_row.handle(), ALGUI_CLASS_EDIT_BOX, &zr);
    style_inp(st->ed_search, lt);
    algui_edit_box_set_placeholder(st->ed_search, "搜索支持库名或说明，如 btdownload...");
    if (!initial_filter.empty()) alg_widget_set_text(st->ed_search, initial_filter.c_str());
    algui::layout_item(st->ed_search).flex_grow(1.0f).height(28.0f);

    st->cmb_source = alg_widget_create_ex(top_row.handle(), ALGUI_CLASS_COMBO_BOX, &zr);
    alg_widget_set_font_size(st->cmb_source, 12.5f);
    alg_widget_set_style_color_all(st->cmb_source, ALG_STYLE_BACKGROUND, inp_bg);
    alg_widget_set_style_color_all(st->cmb_source, ALG_STYLE_TEXT_COLOR, ink);
    alg_widget_set_style_color_all(st->cmb_source, ALG_STYLE_BORDER_COLOR, inp_bd);
    alg_widget_set_style_color(st->cmb_source, ALG_STYLE_BORDER_COLOR, accent, ALG_STATE_FOCUSED);
    alg_widget_set_style_color_all(st->cmb_source, ALGUI_STYLE_COMBO_POPUP_BG, inp_bg);
    alg_widget_set_style_color_all(st->cmb_source, ALGUI_STYLE_COMBO_POPUP_BORDER, inp_bd);
    alg_widget_set_style_color_all(st->cmb_source, ALGUI_STYLE_COMBO_SELECT_BG, sel_bg);
    alg_widget_set_style_number(st->cmb_source, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(st->cmb_source, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    algui_combo_box_set_editable(st->cmb_source, 0);
    algui_combo_box_add_item(st->cmb_source, "国内镜像（默认）");
    algui_combo_box_add_item(st->cmb_source, "GitHub 直连");
    algui_combo_box_set_selected(st->cmb_source, 0);
    algui::layout_item(st->cmb_source).width(152.0f).height(28.0f);

    st->btn_refresh = alg_button_create(top_row.handle(), &zr, "刷新列表");
    style_btn(st->btn_refresh, false, lt);
    algui::layout_item(st->btn_refresh).width(84.0f).height(28.0f);

    // 列表视图
    st->list_view = alg_widget_create_ex(col.handle(), ALGUI_CLASS_LIST_VIEW, &zr);
    alg_widget_set_style_color_all(st->list_view, ALG_STYLE_BACKGROUND, inp_bg);
    alg_widget_set_style_color_all(st->list_view, ALG_STYLE_TEXT_COLOR, ink);
    alg_widget_set_style_color_all(st->list_view, ALG_STYLE_BORDER_COLOR, inp_bd);
    alg_widget_set_style_number(st->list_view, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(st->list_view, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    alg_list_column cols[5]{
        {"支持库", 120.0f, 80.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        {"中文名", 130.0f, 80.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        {"大小", 82.0f, 64.0f, ALG_ALIGN_RIGHT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        {"状态", 78.0f, 64.0f, ALG_ALIGN_CENTER, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        {"说明", 0.0f, 120.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
    };
    algui_list_view_set_column_defs(st->list_view, cols, 5);
    algui::layout_item(st->list_view).flex_grow(1.0f);

    st->lbl_detail = alg_label_create(col.handle(), &zr, "命令行也可直接运行：tools\\easy_pkg.exe list / install <库名>");
    alg_widget_set_font_size(st->lbl_detail, 12.0f);
    alg_widget_set_style_color_all(st->lbl_detail, ALG_STYLE_TEXT_COLOR, muted);
    algui::layout_item(st->lbl_detail).height(20.0f);

    st->prog = alg_widget_create_ex(col.handle(), ALGUI_CLASS_PROGRESS_BAR, &zr);
    algui_progress_bar_set_progress(st->prog, 0.0f);
    algui::layout_item(st->prog).height(12.0f);

    st->lbl_status = alg_label_create(col.handle(), &zr, "正在拉取包索引...");
    alg_widget_set_font_size(st->lbl_status, 12.0f);
    alg_widget_set_style_color_all(st->lbl_status, ALG_STYLE_TEXT_COLOR, muted);
    algui::layout_item(st->lbl_status).height(20.0f);

    // 底部按钮行
    auto btn_row = algui::row(algui::Ui(col.handle())).gap(8.0f);
    algui::layout_item(btn_row.handle()).height(30.0f);

    st->btn_remove = alg_button_create(btn_row.handle(), &zr, "卸载选中");
    style_btn(st->btn_remove, false, lt);
    algui::layout_item(st->btn_remove).width(92.0f).height(30.0f);

    auto sp = algui::row(algui::Ui(btn_row.handle()));
    algui::layout_item(sp.handle()).flex_grow(1.0f);

    st->btn_install = alg_button_create(btn_row.handle(), &zr, "安装选中");
    style_btn(st->btn_install, true, lt);
    algui::layout_item(st->btn_install).width(104.0f).height(30.0f);

    st->btn_close = alg_button_create(btn_row.handle(), &zr, "关闭");
    style_btn(st->btn_close, false, lt);
    algui::layout_item(st->btn_close).width(84.0f).height(30.0f);

    auto rebuild_rows = std::make_shared<std::function<void()>>();
    *rebuild_rows = [st]() {
        const char* raw_q = st->ed_search ? alg_widget_get_text(st->ed_search) : "";
        const std::string q = lower_copy(raw_q ? raw_q : "");
        st->vis_idx.clear();
        algui::ListView lv(st->list_view);
        lv.clear_rows();
        for (size_t i = 0; i < st->all_pkgs.size(); ++i) {
            const auto& p = st->all_pkgs[i];
            if (!q.empty()) {
                if (lower_copy(p.name).find(q) == std::string::npos &&
                    lower_copy(p.display).find(q) == std::string::npos &&
                    lower_copy(p.description).find(q) == std::string::npos) {
                    continue;
                }
            }
            st->vis_idx.push_back(i);
            const std::string sz = format_size(p.size);
            const char* cells[5] = {
                p.name.c_str(),
                p.display.c_str(),
                sz.c_str(),
                p.installed ? "已安装" : "未安装",
                p.description.c_str(),
            };
            lv.add_row(cells, 5);
        }
        if (!st->vis_idx.empty()) algui_list_view_set_selected(st->list_view, 0);
    };

    auto sync_detail = [st]() {
        const int32_t row = algui_list_view_selected(st->list_view);
        if (row < 0 || static_cast<size_t>(row) >= st->vis_idx.size()) return;
        const auto& p = st->all_pkgs[st->vis_idx[static_cast<size_t>(row)]];
        std::string info = p.display + " (" + p.name + " v" + p.version + ") | 平台: " + p.platforms +
                           " | 协议: " + p.license + (p.reviewed ? " | 官方审核" : "");
        alg_widget_set_text(st->lbl_detail, info.c_str());
    };

    auto start_refresh = std::make_shared<std::function<void()>>();
    *start_refresh = [st, rebuild_rows, sync_detail]() {
        if (st->busy.exchange(true)) return;
        st->cancel.store(false);
        const int32_t src_idx = algui_combo_box_selected(st->cmb_source);
        const std::string src_arg = (src_idx == 1) ? "github" : "mirror";
        alg_widget_set_text(st->lbl_status, "正在通过 easy_pkg 拉取在线支持库清单...");
        algui_progress_bar_set_progress(st->prog, 0.2f);

        std::thread([st, src_arg, rebuild_rows, sync_detail]() {
            std::vector<PkgItem> parsed;
            std::string mirror_used;
            std::string err;
#ifdef _WIN32
            if (st->pkg_exe.empty()) {
                err = "未找到 tools\\easy_pkg.exe，请先同步发行目录。";
            } else {
                std::string json_out;
                int code = 1;
                const std::string args = "list --json --root \"" + st->app_dir + "\" --source " + src_arg;
                if (run_pkg_cli(st->pkg_exe, args, st->cancel,
                                [&](const std::string& ln) { json_out += ln; }, code, err)) {
                    yyjson_doc* doc = yyjson_read(json_out.data(), json_out.size(), 0);
                    if (!doc) {
                        err = "包列表输出解析失败";
                    } else {
                        yyjson_val* r = yyjson_doc_get_root(doc);
                        auto gs = [](yyjson_val* o, const char* k) -> std::string {
                            yyjson_val* v = yyjson_obj_get(o, k);
                            return yyjson_is_str(v) ? std::string(yyjson_get_str(v)) : std::string{};
                        };
                        if (auto* okv = yyjson_obj_get(r, "ok"); yyjson_is_false(okv)) {
                            err = gs(r, "error");
                        } else {
                            mirror_used = gs(r, "mirror");
                            yyjson_val* arr = yyjson_obj_get(r, "packages");
                            if (yyjson_is_arr(arr)) {
                                size_t i = 0, m = 0;
                                yyjson_val* it = nullptr;
                                yyjson_arr_foreach(arr, i, m, it) {
                                    PkgItem p;
                                    p.name        = gs(it, "name");
                                    p.display     = gs(it, "display");
                                    p.version     = gs(it, "version");
                                    p.platforms   = gs(it, "platforms");
                                    p.license     = gs(it, "license");
                                    p.author      = gs(it, "author");
                                    p.description = gs(it, "description");
                                    if (auto* v = yyjson_obj_get(it, "size"); yyjson_is_uint(v)) p.size = yyjson_get_uint(v);
                                    if (auto* v = yyjson_obj_get(it, "reviewed"); yyjson_is_bool(v)) p.reviewed = yyjson_get_bool(v);
                                    if (auto* v = yyjson_obj_get(it, "installed"); yyjson_is_bool(v)) p.installed = yyjson_get_bool(v);
                                    parsed.push_back(std::move(p));
                                }
                            }
                        }
                        yyjson_doc_free(doc);
                    }
                }
            }
#else
            err = "当前平台暂未接入 easy_pkg";
#endif
            post_ui(st->engine, [st, parsed = std::move(parsed), mirror_used, err, rebuild_rows, sync_detail]() mutable {
                st->busy.store(false);
                if (!st->alive.load()) return;
                if (!err.empty()) {
                    algui_progress_bar_set_progress(st->prog, 0.0f);
                    alg_widget_set_text(st->lbl_status, ("刷新失败：" + err).c_str());
                    return;
                }
                st->all_pkgs = std::move(parsed);
                (*rebuild_rows)();
                sync_detail();
                algui_progress_bar_set_progress(st->prog, 1.0f);
                const std::string status = "已加载 " + std::to_string(st->all_pkgs.size()) +
                                           " 个支持库（来源：" + mirror_used + "）";
                alg_widget_set_text(st->lbl_status, status.c_str());
            });
        }).detach();
    };

    struct ActionCtx {
        std::shared_ptr<State> state;
        std::shared_ptr<std::function<void()>> refresh_fn;
        std::shared_ptr<std::function<void()>> filter_fn;
    };
    auto* ctx = new ActionCtx{st, start_refresh, rebuild_rows};
    auto prev_cleanup = std::move(sess->cleanup);
    sess->cleanup = [prev_cleanup = std::move(prev_cleanup), ctx]() mutable {
        if (prev_cleanup) prev_cleanup();
        delete ctx;
    };

    algui_edit_box_on_change(st->ed_search, [](alg_widget, void* u) {
        auto* c = static_cast<ActionCtx*>(u);
        if (c && c->filter_fn && *c->filter_fn) (*c->filter_fn)();
    }, ctx);

    algui_list_view_on_select(st->list_view, [](alg_widget, int32_t row, void* u) {
        auto* c = static_cast<ActionCtx*>(u);
        if (!c || !c->state) return;
        auto& s = c->state;
        if (row < 0 || static_cast<size_t>(row) >= s->vis_idx.size()) return;
        const auto& p = s->all_pkgs[s->vis_idx[static_cast<size_t>(row)]];
        std::string info = p.display + " (" + p.name + " v" + p.version + ") | 平台: " + p.platforms +
                           " | 协议: " + p.license + (p.reviewed ? " | 官方审核" : "");
        alg_widget_set_text(s->lbl_detail, info.c_str());
    }, ctx);

    alg_widget_on_click(st->btn_refresh, [](alg_widget, void* u) {
        auto* c = static_cast<ActionCtx*>(u);
        if (c && c->refresh_fn && *c->refresh_fn) (*c->refresh_fn)();
    }, ctx);

    alg_widget_on_click(st->btn_install, [](alg_widget, void* u) {
        auto* c = static_cast<ActionCtx*>(u);
        if (!c || !c->state) return;
        auto s = c->state;
        if (s->busy.exchange(true)) return;
        const int32_t row = algui_list_view_selected(s->list_view);
        if (row < 0 || static_cast<size_t>(row) >= s->vis_idx.size()) {
            s->busy.store(false);
            alg_widget_set_text(s->lbl_status, "请先在列表中选中一个支持库");
            return;
        }
        const PkgItem target = s->all_pkgs[s->vis_idx[static_cast<size_t>(row)]];
        const int32_t src_idx = algui_combo_box_selected(s->cmb_source);
        const std::string src_arg = (src_idx == 1) ? "github" : "mirror";
        auto refresh_fn = c->refresh_fn;
        s->cancel.store(false);
        algui_progress_bar_set_progress(s->prog, 0.05f);
        alg_widget_set_text(s->lbl_status, ("正在下载并安装 " + target.display + " (" + target.name + ")...").c_str());

        std::thread([s, target, src_arg, refresh_fn]() {
            std::string err;
            bool ok = false;
#ifdef _WIN32
            if (s->pkg_exe.empty()) {
                err = "未找到 tools\\easy_pkg.exe";
            } else {
                int code = 1;
                const std::string args = "install \"" + target.name + "\" --json --root \"" +
                                         s->app_dir + "\" --source " + src_arg;
                run_pkg_cli(s->pkg_exe, args, s->cancel, [&](const std::string& ln) {
                    yyjson_doc* d = yyjson_read(ln.data(), ln.size(), 0);
                    if (!d) return;
                    yyjson_val* r = yyjson_doc_get_root(d);
                    auto gs = [](yyjson_val* o, const char* k) -> std::string {
                        yyjson_val* v = yyjson_obj_get(o, k);
                        return yyjson_is_str(v) ? std::string(yyjson_get_str(v)) : std::string{};
                    };
                    const std::string typ = gs(r, "type");
                    if (typ == "progress") {
                        const uint64_t done = yyjson_get_uint(yyjson_obj_get(r, "done"));
                        const uint64_t tot  = yyjson_get_uint(yyjson_obj_get(r, "total"));
                        const uint64_t bps  = yyjson_get_uint(yyjson_obj_get(r, "bps"));
                        const float ratio = tot ? std::min(0.92f, static_cast<float>(done) / static_cast<float>(tot)) : 0.3f;
                        const std::string msg = "正在下载 " + target.name + "：" + format_size(done) + " / " +
                                                format_size(tot) + "（" + format_size(bps) + "/s）";
                        post_ui(s->engine, [s, ratio, msg]() {
                            if (!s->alive.load()) return;
                            algui_progress_bar_set_progress(s->prog, ratio);
                            alg_widget_set_text(s->lbl_status, msg.c_str());
                        });
                    } else if (typ == "extracting") {
                        post_ui(s->engine, [s, target]() {
                            if (!s->alive.load()) return;
                            algui_progress_bar_set_progress(s->prog, 0.96f);
                            alg_widget_set_text(s->lbl_status, ("校验通过，正在解压安装 " + target.name + "...").c_str());
                        });
                    } else if (typ == "error") {
                        err = gs(r, "error");
                    } else if (typ == "done") {
                        ok = true;
                    }
                    yyjson_doc_free(d);
                }, code, err);
                if (code == 0 && err.empty()) ok = true;
            }
#endif
            post_ui(s->engine, [s, target, ok, err, refresh_fn]() {
                s->busy.store(false);
                if (!s->alive.load()) return;
                if (!ok) {
                    algui_progress_bar_set_progress(s->prog, 0.0f);
                    alg_widget_set_text(s->lbl_status, ("安装失败：" + err).c_str());
                    return;
                }
                algui_progress_bar_set_progress(s->prog, 1.0f);
                if (s->app) {
                    const std::string dir = s->app->fne_host.lib_dir_utf8();
                    if (!dir.empty()) rescan_support_library_directory(*s->app, dir);
                    trust_installed_package_libraries(*s->app, target.name);
                    populate_library_tree(*s->app);
                    log_out(*s->app, ALG_CONSOLE_INFO, "已通过 easy_pkg 校验安装并加入信任清单：" + target.display + " (" + target.name + ")");
                }
                alg_widget_set_text(s->lbl_status, ("安装完成：" + target.display + "，已刷新支持库目录。").c_str());
                if (refresh_fn && *refresh_fn) (*refresh_fn)();
            });
        }).detach();
    }, ctx);

    alg_widget_on_click(st->btn_remove, [](alg_widget, void* u) {
        auto* c = static_cast<ActionCtx*>(u);
        if (!c || !c->state) return;
        auto s = c->state;
        if (s->busy.exchange(true)) return;
        const int32_t row = algui_list_view_selected(s->list_view);
        if (row < 0 || static_cast<size_t>(row) >= s->vis_idx.size()) {
            s->busy.store(false);
            return;
        }
        const PkgItem target = s->all_pkgs[s->vis_idx[static_cast<size_t>(row)]];
        auto refresh_fn = c->refresh_fn;
        std::thread([s, target, refresh_fn]() {
            std::string err;
            int code = 1;
#ifdef _WIN32
            if (!s->pkg_exe.empty()) {
                std::string out;
                run_pkg_cli(s->pkg_exe, "remove \"" + target.name + "\" --json --root \"" + s->app_dir + "\"",
                            s->cancel, [&](const std::string& ln) { out += ln; }, code, err);
                if (yyjson_doc* d = yyjson_read(out.data(), out.size(), 0)) {
                    yyjson_val* r = yyjson_doc_get_root(d);
                    if (auto* ev = yyjson_obj_get(r, "error"); yyjson_is_str(ev)) err = yyjson_get_str(ev);
                    yyjson_doc_free(d);
                }
            }
#endif
            post_ui(s->engine, [s, target, code, err, refresh_fn]() {
                s->busy.store(false);
                if (!s->alive.load()) return;
                if (code != 0) {
                    alg_widget_set_text(s->lbl_status, ("卸载失败：" + err).c_str());
                    return;
                }
                if (s->app) {
                    const std::string dir = s->app->fne_host.lib_dir_utf8();
                    if (!dir.empty()) rescan_support_library_directory(*s->app, dir);
                    populate_library_tree(*s->app);
                }
                alg_widget_set_text(s->lbl_status, ("已卸载支持库：" + target.display).c_str());
                if (refresh_fn && *refresh_fn) (*refresh_fn)();
            });
        }).detach();
    }, ctx);

    alg_widget_on_click(st->btn_close, [](alg_widget, void* u) {
        auto* c = static_cast<ActionCtx*>(u);
        if (c && c->state && c->state->sess) {
            c->state->cancel.store(true);
            c->state->sess->request_close();
        }
    }, ctx);

    (*start_refresh)();
    if (show) finalize_and_show_dialog(std::move(sess), true);
    return sess;
}

} // namespace easycore_ide
