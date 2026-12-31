#include "../../branding/product.h"
#include "ide_app.hpp"
#include "ide_ai_panel.hpp"
#include "ide_git_panel.hpp"
#include "ide_core/ide_git_hosting.hpp"
#include "ide_core/ide_git_service.hpp"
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

void style_btn(alg_widget btn, bool primary, bool lt, bool active = false) {
    const alg_color ink       = lt ? alg_color{30, 30, 36, 255}    : alg_color{232, 232, 236, 255};
    const alg_color bd        = lt ? alg_color{196, 196, 208, 255} : alg_color{74, 74, 80, 255};
    const alg_color accent    = lt ? alg_color{99, 82, 220, 255}   : alg_color{124, 110, 236, 255};
    const alg_color accent_hv = lt ? alg_color{85, 68, 206, 255}   : alg_color{140, 126, 244, 255};
    const alg_color accent_pr = lt ? alg_color{74, 58, 192, 255}   : alg_color{106, 92, 220, 255};
    const alg_color bg        = lt ? alg_color{228, 228, 236, 255} : alg_color{52, 52, 56, 255};
    const alg_color hv        = lt ? alg_color{214, 214, 226, 255} : alg_color{68, 68, 72, 255};
    const alg_color pr        = lt ? alg_color{200, 200, 216, 255} : alg_color{44, 44, 48, 255};
    const alg_color dbg       = lt ? alg_color{236, 238, 244, 255} : alg_color{40, 42, 48, 255};
    const alg_color dfg       = lt ? alg_color{158, 164, 180, 255} : alg_color{108, 112, 126, 255};
    const alg_color dbd       = lt ? alg_color{218, 222, 232, 255} : alg_color{56, 58, 66, 255};

    alg_widget_set_font_size(btn, 12.5f);
    if (primary) {
        alg_widget_set_style_color_all(btn, ALG_STYLE_BACKGROUND, accent);
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, accent_hv, ALG_STATE_HOVER);
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, accent_pr, ALG_STATE_PRESSED);
        alg_widget_set_style_color_all(btn, ALG_STYLE_TEXT_COLOR, alg_color{255, 255, 255, 255});
        alg_widget_set_style_color_all(btn, ALG_STYLE_BORDER_COLOR, accent);
    } else if (active) {
        alg_widget_set_style_color_all(btn, ALG_STYLE_BACKGROUND, lt ? alg_color{104, 88, 224, 30} : alg_color{145, 132, 238, 56});
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, lt ? alg_color{104, 88, 224, 46} : alg_color{145, 132, 238, 76}, ALG_STATE_HOVER);
        alg_widget_set_style_color_all(btn, ALG_STYLE_TEXT_COLOR, lt ? alg_color{76, 58, 198, 255} : alg_color{236, 232, 255, 255});
        alg_widget_set_style_color_all(btn, ALG_STYLE_BORDER_COLOR, accent);
    } else {
        alg_widget_set_style_color_all(btn, ALG_STYLE_BACKGROUND, bg);
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, hv, ALG_STATE_HOVER);
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, pr, ALG_STATE_PRESSED);
        alg_widget_set_style_color_all(btn, ALG_STYLE_TEXT_COLOR, ink);
        alg_widget_set_style_color_all(btn, ALG_STYLE_BORDER_COLOR, bd);
    }
    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, dbg, ALG_STATE_DISABLED);
    alg_widget_set_style_color(btn, ALG_STYLE_TEXT_COLOR, dfg, ALG_STATE_DISABLED);
    alg_widget_set_style_color(btn, ALG_STYLE_BORDER_COLOR, dbd, ALG_STATE_DISABLED);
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

std::string find_local_community_index(const std::string& app_dir) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path base = core::utf8_to_fs_path(app_dir);
    for (const auto& cand : {
             base / "community-index.json",
             base / "tools" / "registry_template" / "community-index.json",
             base.parent_path() / "tools" / "registry_template" / "community-index.json",
             base.parent_path().parent_path() / "tools" / "registry_template" / "community-index.json",
         }) {
        if (fs::is_regular_file(cand, ec) && !ec) return core::fs_path_to_utf8(cand);
    }
    return {};
}

const char* community_kind_label(const std::string& kind) {
    if (kind == "compiled-module") return "成品模块(.ec)";
    if (kind == "source-module") return "开源模块";
    if (kind == "edk-lib") return "支持库源码";
    if (kind == "ai-skill") return "AI 技能";
    return "开源工程";
}

} // namespace

std::unique_ptr<DialogSession> open_pkg_manager_dialog(
    IdeApp& app, bool show, const std::string& initial_filter) {
    auto sess = create_modal_dialog_shell(app.engine, app.window, "包管理与社区市场 (easy_pkg) - " OE_IDE, 780, 560, true);
    if (!sess) return nullptr;

    struct State {
        IdeApp*              app = nullptr;
        DialogSession*       sess = nullptr;
        alg_engine           engine = 0;
        std::atomic<bool>    alive{true};
        std::atomic<bool>    busy{false};
        std::atomic<bool>    cancel{false};
        bool                 light_theme = false;
        int32_t              active_tab = 0; // 0=官方支持库, 1=社区工程与模块
        std::string          app_dir;
        std::string          pkg_exe;
        std::vector<PkgItem> all_pkgs;
        std::vector<size_t>  vis_idx;
        std::vector<core::CommunityRegistryEntry> comm_pkgs;
        std::vector<size_t>  comm_vis_idx;

        alg_widget btn_tab_official  = 0;
        alg_widget btn_tab_community = 0;
        alg_widget btn_submit_comm   = 0;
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
    st->light_theme = lt;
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

    // 顶部模式切换行（官方支持库 vs 社区工程与模块 + 一键投稿）
    auto mode_row = algui::row(algui::Ui(col.handle())).gap(8.0f);
    algui::layout_item(mode_row.handle()).height(28.0f);

    st->btn_tab_official = alg_button_create(mode_row.handle(), &zr, "官方支持库");
    style_btn(st->btn_tab_official, false, lt, true);
    algui::layout_item(st->btn_tab_official).width(120.0f).height(28.0f);

    st->btn_tab_community = alg_button_create(mode_row.handle(), &zr, "社区工程与模块");
    style_btn(st->btn_tab_community, false, lt, false);
    algui::layout_item(st->btn_tab_community).width(142.0f).height(28.0f);

    auto mode_sp = algui::row(algui::Ui(mode_row.handle()));
    algui::layout_item(mode_sp.handle()).flex_grow(1.0f);

    st->btn_submit_comm = alg_button_create(mode_row.handle(), &zr, "投稿我的仓库 / 模块…");
    style_btn(st->btn_submit_comm, false, lt, false);
    algui::layout_item(st->btn_submit_comm).width(164.0f).height(28.0f);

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
        algui::ListView lv(st->list_view);
        lv.clear_rows();
        if (st->active_tab == 0) {
            alg_list_column cols[5]{
                {"支持库", 120.0f, 80.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                {"中文名", 130.0f, 80.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                {"大小", 82.0f, 64.0f, ALG_ALIGN_RIGHT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                {"状态", 78.0f, 64.0f, ALG_ALIGN_CENTER, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                {"说明", 0.0f, 120.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
            };
            algui_list_view_set_column_defs(st->list_view, cols, 5);
            st->vis_idx.clear();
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
        } else {
            alg_list_column cols[5]{
                {"名称", 132.0f, 80.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                {"类型", 98.0f, 70.0f, ALG_ALIGN_CENTER, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                {"版本", 68.0f, 52.0f, ALG_ALIGN_CENTER, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                {"作者", 96.0f, 64.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                {"说明", 0.0f, 120.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
            };
            algui_list_view_set_column_defs(st->list_view, cols, 5);
            st->comm_vis_idx.clear();
            for (size_t i = 0; i < st->comm_pkgs.size(); ++i) {
                const auto& e = st->comm_pkgs[i];
                if (!q.empty()) {
                    if (lower_copy(e.id).find(q) == std::string::npos &&
                        lower_copy(e.display_name).find(q) == std::string::npos &&
                        lower_copy(e.author).find(q) == std::string::npos &&
                        lower_copy(e.description).find(q) == std::string::npos) {
                        continue;
                    }
                }
                st->comm_vis_idx.push_back(i);
                const char* cells[5] = {
                    e.display_name.c_str(),
                    community_kind_label(e.kind),
                    e.version.c_str(),
                    e.author.c_str(),
                    e.description.c_str(),
                };
                lv.add_row(cells, 5);
            }
            if (!st->comm_vis_idx.empty()) algui_list_view_set_selected(st->list_view, 0);
        }
    };

    auto sync_detail = [st]() {
        const int32_t row = algui_list_view_selected(st->list_view);
        if (st->active_tab == 0) {
            alg_widget_set_visible(st->btn_remove, 1);
            alg_widget_set_text(st->btn_install, "安装选中");
            if (row < 0 || static_cast<size_t>(row) >= st->vis_idx.size()) return;
            const auto& p = st->all_pkgs[st->vis_idx[static_cast<size_t>(row)]];
            std::string info = p.display + " (" + p.name + " v" + p.version + ") | 平台: " + p.platforms +
                               " | 协议: " + p.license + (p.reviewed ? " | 官方审核" : "");
            alg_widget_set_text(st->lbl_detail, info.c_str());
        } else {
            alg_widget_set_visible(st->btn_remove, 0);
            if (row < 0 || static_cast<size_t>(row) >= st->comm_vis_idx.size()) {
                alg_widget_set_text(st->btn_install, "拉取并打开");
                alg_widget_set_text(st->lbl_detail, "社区审核通过的开源工程可直接拉取并打开编译，成品 .ec 模块自动做 SHA-256 强校验。");
                return;
            }
            const auto& e = st->comm_pkgs[st->comm_vis_idx[static_cast<size_t>(row)]];
            const bool is_bin = (e.kind == "compiled-module");
            const bool is_skill = (e.kind == "ai-skill");
            alg_widget_set_text(st->btn_install,
                is_skill ? "安装 AI 技能" : (is_bin ? "下载校验并引用" : "拉取并打开编译"));
            std::string sec;
            if (is_skill) {
                sec = !e.skill_sha256.empty() ? ("SKILL SHA256: " + e.skill_sha256.substr(0, 12) + "…")
                    : (!e.commit_sha.empty() ? ("锁定Commit: " + e.commit_sha.substr(0, std::min<size_t>(8, e.commit_sha.size()))) : "SKILL.md");
            } else if (is_bin) {
                sec = !e.artifact_sha256.empty() ? ("SHA256: " + e.artifact_sha256.substr(0, 12) + "…") : "未提供SHA256";
            } else {
                sec = !e.commit_sha.empty() ? ("锁定Commit: " + e.commit_sha.substr(0, std::min<size_t>(8, e.commit_sha.size()))) : "分支源";
            }
            const std::string ai_tag = (!is_skill && !e.skill_url.empty()) ? " | 附带 AI 技能" : "";
            std::string info = e.display_name + " (" + e.id + " v" + e.version + ") | " + sec + ai_tag +
                               " | 协议: " + (e.license.empty() ? "MIT" : e.license) + " | " + e.repo_url;
            alg_widget_set_text(st->lbl_detail, info.c_str());
        }
    };

    auto start_refresh = std::make_shared<std::function<void()>>();
    *start_refresh = [st, rebuild_rows, sync_detail]() {
        if (st->busy.exchange(true)) return;
        st->cancel.store(false);
        const int32_t tab_snap = st->active_tab;
        const int32_t src_idx = algui_combo_box_selected(st->cmb_source);
        const bool use_mirror = (src_idx != 1);
        const std::string src_arg = use_mirror ? "mirror" : "github";
        alg_widget_set_text(st->lbl_status, tab_snap == 0
            ? "正在通过 easy_pkg 拉取在线支持库清单..."
            : "正在拉取社区包管理索引 (OpenEasy-Registry)...");
        algui_progress_bar_set_progress(st->prog, 0.2f);

        std::thread([st, tab_snap, use_mirror, src_arg, rebuild_rows, sync_detail]() {
            if (tab_snap == 1) {
                std::vector<core::CommunityRegistryEntry> entries;
                std::string src_used, err;
                const std::string local_fb = find_local_community_index(st->app_dir);
                (void)core::fetch_community_registry_index(use_mirror, local_fb, entries, src_used, err);
                post_ui(st->engine, [st, entries = std::move(entries), src_used, err, rebuild_rows, sync_detail]() mutable {
                    st->busy.store(false);
                    if (!st->alive.load()) return;
                    if (!err.empty() && entries.empty()) {
                        algui_progress_bar_set_progress(st->prog, 0.0f);
                        alg_widget_set_text(st->lbl_status, err.c_str());
                        return;
                    }
                    st->comm_pkgs = std::move(entries);
                    (*rebuild_rows)();
                    sync_detail();
                    algui_progress_bar_set_progress(st->prog, 1.0f);
                    const std::string msg = "已加载 " + std::to_string(st->comm_pkgs.size()) +
                                            " 个社区审核包（来源：" + src_used + "）";
                    alg_widget_set_text(st->lbl_status, msg.c_str());
                });
                return;
            }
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
        std::function<void()> detail_fn;
    };
    auto* ctx = new ActionCtx{st, start_refresh, rebuild_rows, sync_detail};
    auto prev_cleanup = std::move(sess->cleanup);
    sess->cleanup = [prev_cleanup = std::move(prev_cleanup), ctx]() mutable {
        if (prev_cleanup) prev_cleanup();
        delete ctx;
    };

    auto switch_tab = [](ActionCtx* c, int32_t tab) {
        if (!c || !c->state || c->state->active_tab == tab) return;
        auto& s = c->state;
        s->active_tab = tab;
        style_btn(s->btn_tab_official, false, s->light_theme, tab == 0);
        style_btn(s->btn_tab_community, false, s->light_theme, tab == 1);
        if (c->filter_fn && *c->filter_fn) (*c->filter_fn)();
        if (c->detail_fn) c->detail_fn();
        if ((tab == 0 && s->all_pkgs.empty()) || (tab == 1 && s->comm_pkgs.empty())) {
            if (c->refresh_fn && *c->refresh_fn) (*c->refresh_fn)();
        }
    };
    alg_widget_on_click(st->btn_tab_official, [](alg_widget, void* u) {
        auto* c = static_cast<ActionCtx*>(u);
        if (!c || !c->state || c->state->active_tab == 0) return;
        c->state->active_tab = 0;
        style_btn(c->state->btn_tab_official, false, c->state->light_theme, true);
        style_btn(c->state->btn_tab_community, false, c->state->light_theme, false);
        if (c->filter_fn && *c->filter_fn) (*c->filter_fn)();
        if (c->detail_fn) c->detail_fn();
        if (c->state->all_pkgs.empty() && c->refresh_fn && *c->refresh_fn) (*c->refresh_fn)();
    }, ctx);
    alg_widget_on_click(st->btn_tab_community, [](alg_widget, void* u) {
        auto* c = static_cast<ActionCtx*>(u);
        if (!c || !c->state || c->state->active_tab == 1) return;
        c->state->active_tab = 1;
        style_btn(c->state->btn_tab_official, false, c->state->light_theme, false);
        style_btn(c->state->btn_tab_community, false, c->state->light_theme, true);
        if (c->filter_fn && *c->filter_fn) (*c->filter_fn)();
        if (c->detail_fn) c->detail_fn();
        if (c->state->comm_pkgs.empty() && c->refresh_fn && *c->refresh_fn) (*c->refresh_fn)();
    }, ctx);
    (void)switch_tab;
    alg_widget_on_click(st->btn_submit_comm, [](alg_widget, void* u) {
        auto* c = static_cast<ActionCtx*>(u);
        if (c && c->state && c->state->app) {
            (void)open_git_submit_pkg_dialog(*c->state->app, true);
        }
    }, ctx);

    algui_edit_box_on_change(st->ed_search, [](alg_widget, void* u) {
        auto* c = static_cast<ActionCtx*>(u);
        if (c && c->filter_fn && *c->filter_fn) (*c->filter_fn)();
        if (c && c->detail_fn) c->detail_fn();
    }, ctx);

    algui_list_view_on_select(st->list_view, [](alg_widget, int32_t, void* u) {
        auto* c = static_cast<ActionCtx*>(u);
        if (c && c->detail_fn) c->detail_fn();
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
        const int32_t src_idx = algui_combo_box_selected(s->cmb_source);
        const bool use_mirror = (src_idx != 1);

        if (s->active_tab == 1) {
            if (row < 0 || static_cast<size_t>(row) >= s->comm_vis_idx.size()) {
                s->busy.store(false);
                alg_widget_set_text(s->lbl_status, "请先选中一个社区工程或模块");
                return;
            }
            const auto entry = s->comm_pkgs[s->comm_vis_idx[static_cast<size_t>(row)]];
            if (entry.kind == "ai-skill") {
                std::string sk_url = entry.skill_url;
                if (sk_url.empty()) {
                    sk_url = core::derive_immutable_raw_url(
                        entry.repo_url, entry.commit_sha, entry.entry_path.empty() ? "SKILL.md" : entry.entry_path);
                }
                algui_progress_bar_set_progress(s->prog, 0.25f);
                alg_widget_set_text(s->lbl_status, ("正在安装 AI 技能：" + entry.display_name + "...").c_str());
                std::thread([s, entry, sk_url, use_mirror]() {
                    std::string installed_path, err;
                    const bool ok = core::install_community_skill_md(
                        sk_url, entry.id, entry.skill_sha256, use_mirror, installed_path, err);
                    post_ui(s->engine, [s, entry, installed_path, ok, err]() {
                        s->busy.store(false);
                        if (!s->alive.load()) return;
                        if (!ok) {
                            algui_progress_bar_set_progress(s->prog, 0.0f);
                            alg_widget_set_text(s->lbl_status, ("安装 AI 技能失败：" + err).c_str());
                            return;
                        }
                        algui_progress_bar_set_progress(s->prog, 1.0f);
                        alg_widget_set_text(s->lbl_status, ("AI 技能已安装并生效：" + installed_path).c_str());
                        if (s->app) {
                            reload_ai_panel_skills(*s->app);
                            log_out(*s->app, ALG_CONSOLE_INFO, "[社区包管理] 已安装 AI 技能：" + installed_path);
                            show_ide_toast(*s->app, ("AI 技能「" + entry.display_name + "」已生效，AI 助手立即可用！").c_str(), 1);
                        }
                    });
                }).detach();
                return;
            }
            if (entry.kind == "compiled-module") {
                namespace fs = std::filesystem;
                const std::string dl_url = !entry.mirror_url.empty() ? entry.mirror_url : entry.artifact_url;
                std::string fname = entry.entry_path.empty() ? (entry.id + ".ec")
                    : core::fs_path_to_utf8(core::utf8_to_fs_path(entry.entry_path).filename());
                if (fname.empty()) fname = entry.id + ".ec";
                const fs::path dest = core::utf8_to_fs_path(s->app_dir) / "community_modules" /
                                      core::utf8_to_fs_path(entry.owner.empty() ? "community" : entry.owner) /
                                      core::utf8_to_fs_path(entry.id) /
                                      core::utf8_to_fs_path(entry.version.empty() ? "latest" : entry.version) /
                                      core::utf8_to_fs_path(fname);
                const std::string dest_utf8 = core::fs_path_to_utf8(dest);
                algui_progress_bar_set_progress(s->prog, 0.25f);
                alg_widget_set_text(s->lbl_status, ("正在下载成品模块并校验 SHA-256：" + entry.display_name + "...").c_str());
                std::thread([s, entry, dl_url, dest_utf8, use_mirror]() {
                    std::string err, skill_installed, skill_err;
                    const bool ok = core::download_file_verified_sha256(dl_url, dest_utf8, entry.artifact_sha256, use_mirror, err);
                    if (ok && !entry.skill_url.empty()) {
                        (void)core::install_community_skill_md(
                            entry.skill_url, "mod-" + entry.id, entry.skill_sha256, use_mirror, skill_installed, skill_err);
                    }
                    post_ui(s->engine, [s, entry, dest_utf8, skill_installed, ok, err]() {
                        s->busy.store(false);
                        if (!s->alive.load()) return;
                        if (!ok) {
                            algui_progress_bar_set_progress(s->prog, 0.0f);
                            alg_widget_set_text(s->lbl_status, ("下载/校验失败：" + err).c_str());
                            return;
                        }
                        algui_progress_bar_set_progress(s->prog, 1.0f);
                        const std::string ok_msg = skill_installed.empty()
                            ? ("SHA-256 校验通过，已保存到：" + dest_utf8)
                            : ("SHA-256 校验通过，模块与随附 AI 技能均已就绪：" + dest_utf8);
                        alg_widget_set_text(s->lbl_status, ok_msg.c_str());
                        if (s->app) {
                            if (!skill_installed.empty()) {
                                reload_ai_panel_skills(*s->app);
                                log_out(*s->app, ALG_CONSOLE_INFO, "[社区包管理] 已自动加载模块 AI 技能：" + skill_installed);
                            }
                            log_out(*s->app, ALG_CONSOLE_INFO, "[社区包管理] 已校验下载模块：" + dest_utf8);
                            if (s->app->project_doc.loaded && dest_utf8.ends_with(".ec")) {
                                reference_ec_module_interactive(*s->app, dest_utf8, s->sess ? s->sess->win : 0);
                            } else {
                                show_ide_toast(*s->app, skill_installed.empty()
                                    ? "成品模块已校验下载完成"
                                    : "成品模块与随附 AI 技能已安装生效", 1);
                            }
                        }
                    });
                }).detach();
                return;
            }
            // 源码工程 / 源码模块：选目录 -> git clone -> 检出锁定 Commit SHA -> 同步随附 SKILL.md -> 自动打开编译
            std::string base_dir;
            if (!s->app || !pick_native_folder(*s->app, "选择拉取社区工程的本地目录", base_dir) || base_dir.empty()) {
                s->busy.store(false);
                return;
            }
            namespace fs = std::filesystem;
            const std::string dest_dir = core::fs_path_to_utf8(
                core::utf8_to_fs_path(base_dir) / core::utf8_to_fs_path(entry.id));
            algui_progress_bar_set_progress(s->prog, 0.25f);
            alg_widget_set_text(s->lbl_status, ("正在克隆社区仓库并检出锁定 Commit：" + entry.display_name + "...").c_str());
            std::thread([s, entry, dest_dir, use_mirror]() {
                auto r = core::git_clone(entry.repo_url, dest_dir);
                if (r.ok && !entry.commit_sha.empty()) {
                    r = core::git_checkout_commit_branch(dest_dir, entry.commit_sha, "pkg-" + entry.version);
                }
                std::string found_proj, skill_installed, skill_err;
                if (r.ok) {
                    std::error_code ec;
                    const fs::path root_p = core::utf8_to_fs_path(dest_dir);
                    if (!entry.entry_path.empty()) {
                        const fs::path ep = root_p / core::utf8_to_fs_path(entry.entry_path);
                        if (fs::is_regular_file(ep, ec) && !ec) found_proj = core::fs_path_to_utf8(ep);
                    }
                    if (found_proj.empty()) {
                        for (const auto& it : fs::directory_iterator(root_p, ec)) {
                            if (ec || !it.is_regular_file(ec)) continue;
                            const std::string ext = lower_copy(core::fs_path_to_utf8(it.path().extension()));
                            if (ext == ".eproj") { found_proj = core::fs_path_to_utf8(it.path()); break; }
                            if (ext == ".e" && found_proj.empty()) found_proj = core::fs_path_to_utf8(it.path());
                        }
                    }
                    // 自动把随附 SKILL.md（优先本地仓库内文件，否则按 skill_url 下载）安装进用户技能目录
                    const fs::path local_sk = root_p / "SKILL.md";
                    if (fs::is_regular_file(local_sk, ec) && !ec) {
                        (void)core::install_local_skill_md(
                            core::fs_path_to_utf8(local_sk), "mod-" + entry.id, skill_installed, skill_err);
                    } else if (!entry.skill_url.empty()) {
                        (void)core::install_community_skill_md(
                            entry.skill_url, "mod-" + entry.id, entry.skill_sha256, use_mirror, skill_installed, skill_err);
                    }
                }
                post_ui(s->engine, [s, entry, dest_dir, skill_installed, r, found_proj]() {
                    s->busy.store(false);
                    if (!s->alive.load()) return;
                    if (!r.ok) {
                        algui_progress_bar_set_progress(s->prog, 0.0f);
                        alg_widget_set_text(s->lbl_status, ("拉取失败：" + r.summary).c_str());
                        return;
                    }
                    algui_progress_bar_set_progress(s->prog, 1.0f);
                    alg_widget_set_text(s->lbl_status, ("拉取并锁定 Commit 成功：" + dest_dir).c_str());
                    if (s->app) {
                        if (!skill_installed.empty()) {
                            reload_ai_panel_skills(*s->app);
                            log_out(*s->app, ALG_CONSOLE_INFO, "[社区包管理] 已自动加载随附 AI 技能：" + skill_installed);
                        }
                        log_out(*s->app, ALG_CONSOLE_INFO, "[社区包管理] 已拉取 " + entry.display_name + " -> " + dest_dir);
                        if (!found_proj.empty()) {
                            request_open_eproject(*s->app, found_proj, /*prompt_trust=*/true);
                            if (s->sess) s->sess->request_close();
                        } else {
                            show_ide_toast(*s->app, skill_installed.empty()
                                ? "仓库已拉取完成，请手动打开工程文件"
                                : "仓库已拉取且随附 AI 技能已生效", 1);
                        }
                    }
                });
            }).detach();
            return;
        }

        if (row < 0 || static_cast<size_t>(row) >= s->vis_idx.size()) {
            s->busy.store(false);
            alg_widget_set_text(s->lbl_status, "请先在列表中选中一个支持库");
            return;
        }
        const PkgItem target = s->all_pkgs[s->vis_idx[static_cast<size_t>(row)]];
        const std::string src_arg = use_mirror ? "mirror" : "github";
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
