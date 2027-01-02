#include "../../branding/product.h"
#include "ide_app.hpp"
#include "dialogs_ide.h"
#include "ide_core/ide_updater.hpp"
#include "platform/ec_platform_cpp.h"

#include <algui/algui.hpp>
#include <algui/algui_buttons.h>
#include <algui/algui_edit.h>
#include <algui/algui_extras.hpp>
#include <algui/algui_popup.h>

#include <atomic>
#include <cstdio>
#include <memory>
#include <string>
#include <thread>

namespace easycore_ide {

namespace upd = ide::core;

namespace {

std::string format_bytes(uint64_t bytes) {
    char buf[64]{};
    if (bytes >= 1024ull * 1024ull) {
        std::snprintf(buf, sizeof(buf), "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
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
    auto rel = [](void* u) {
        delete static_cast<std::function<void()>*>(u);
    };
    if (!alg_engine_post_ex(engine, exec, box, rel)) {
        delete box;
    }
}

void style_button(alg_widget btn, bool primary, bool lt) {
    const alg_color ink       = lt ? alg_color{30, 30, 36, 255}    : alg_color{232, 232, 236, 255};
    const alg_color inp_bd    = lt ? alg_color{196, 196, 208, 255} : alg_color{74, 74, 80, 255};
    const alg_color accent    = lt ? alg_color{99, 82, 220, 255}   : alg_color{124, 110, 236, 255};
    const alg_color accent_hv = lt ? alg_color{85, 68, 206, 255}   : alg_color{140, 126, 244, 255};
    const alg_color accent_pr = lt ? alg_color{74, 58, 192, 255}   : alg_color{106, 92, 220, 255};
    const alg_color btn_bg    = lt ? alg_color{228, 228, 236, 255} : alg_color{52, 52, 56, 255};
    const alg_color btn_hv    = lt ? alg_color{214, 214, 226, 255} : alg_color{68, 68, 72, 255};
    const alg_color btn_pr    = lt ? alg_color{200, 200, 216, 255} : alg_color{44, 44, 48, 255};

    alg_widget_set_font_size(btn, 12.5f);
    if (primary) {
        alg_widget_set_style_color_all(btn, ALG_STYLE_BACKGROUND, accent);
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, accent_hv, ALG_STATE_HOVER);
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, accent_pr, ALG_STATE_PRESSED);
        alg_widget_set_style_color_all(btn, ALG_STYLE_TEXT_COLOR, alg_color{255, 255, 255, 255});
        alg_widget_set_style_color_all(btn, ALG_STYLE_BORDER_COLOR, accent);
    } else {
        alg_widget_set_style_color_all(btn, ALG_STYLE_BACKGROUND, btn_bg);
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, btn_hv, ALG_STATE_HOVER);
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, btn_pr, ALG_STATE_PRESSED);
        alg_widget_set_style_color_all(btn, ALG_STYLE_TEXT_COLOR, ink);
        alg_widget_set_style_color_all(btn, ALG_STYLE_BORDER_COLOR, inp_bd);
    }
    alg_widget_set_style_number(btn, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
}

void style_edit(alg_widget ed, bool lt) {
    const alg_color ink    = lt ? alg_color{30, 30, 36, 255}    : alg_color{232, 232, 236, 255};
    const alg_color inp_bg = lt ? alg_color{255, 255, 255, 255} : alg_color{43, 43, 46, 255};
    const alg_color inp_bd = lt ? alg_color{196, 196, 208, 255} : alg_color{74, 74, 80, 255};
    const alg_color accent = lt ? alg_color{99, 82, 220, 255}   : alg_color{124, 110, 236, 255};
    alg_widget_set_font_size(ed, 12.5f);
    alg_widget_set_style_color_all(ed, ALG_STYLE_BACKGROUND, inp_bg);
    alg_widget_set_style_color_all(ed, ALG_STYLE_TEXT_COLOR, ink);
    alg_widget_set_style_color_all(ed, ALG_STYLE_BORDER_COLOR, inp_bd);
    alg_widget_set_style_color(ed, ALG_STYLE_BORDER_COLOR, accent, ALG_STATE_FOCUSED);
    alg_widget_set_style_number(ed, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ed, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
}

// 记住本次会话里用户选的更新源，默认国内镜像。
upd::UpdateSource g_last_update_source = upd::UpdateSource::Mirror;
std::string        g_last_custom_mirror;

} // namespace

std::unique_ptr<DialogSession> open_changelog_dialog(IdeApp& app, bool show) {
    auto sess = create_modal_dialog_shell(app.engine, app.window, "更新日志 (CHANGELOG)", 680, 500, true);
    if (!sess) return nullptr;

    const bool lt = active_light_theme();
    const alg_color bg  = lt ? alg_color{243, 243, 247, 255} : alg_color{32, 32, 32, 255};
    const alg_color ink = lt ? alg_color{30, 30, 36, 255}    : alg_color{232, 232, 236, 255};
    const alg_rect zr{0.0f, 0.0f, 0.0f, 0.0f};

    alg_widget root = alg_window_root(sess->win);
    auto col = algui::column(algui::Ui(root)).fill_parent(true).padding(16.0f).gap(10.0f).background(bg);

    const std::string app_dir = ec::platform::executable_dir();
    std::string text = upd::read_local_changelog(app_dir);
    if (text.empty()) {
        text = "未在当前安装目录找到 CHANGELOG.md。";
    }

    alg_widget lbl = alg_label_create(col.handle(), &zr, ("当前版本：v" + upd::current_ide_version(app_dir)).c_str());
    alg_widget_set_font_size(lbl, 13.0f);
    alg_widget_set_style_color_all(lbl, ALG_STYLE_TEXT_COLOR, ink);
    algui::layout_item(lbl).height(22.0f);

    alg_widget ed = alg_widget_create_ex(col.handle(), ALGUI_CLASS_EDIT_BOX, &zr);
    style_edit(ed, lt);
    algui_edit_box_set_multiline(ed, 1);
    algui_edit_box_set_readonly(ed, 1);
    alg_widget_set_style_number(ed, ALGUI_STYLE_WORD_WRAP, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_text(ed, text.c_str());
    algui::layout_item(ed).flex_grow(1.0f);

    auto row = algui::row(algui::Ui(col.handle())).gap(8.0f);
    algui::layout_item(row.handle()).height(28.0f);
    auto sp = algui::row(algui::Ui(row.handle()));
    algui::layout_item(sp.handle()).flex_grow(1.0f);

    alg_widget btn_close = alg_button_create(row.handle(), &zr, "关闭");
    style_button(btn_close, true, lt);
    algui::layout_item(btn_close).width(84.0f).height(28.0f);
    alg_widget_on_click(btn_close, [](alg_widget, void* u) {
        static_cast<DialogSession*>(u)->request_close();
    }, sess.get());

    if (show) finalize_and_show_dialog(std::move(sess), true);
    return sess;
}

std::unique_ptr<DialogSession> open_update_dialog(IdeApp& app, bool show) {
    auto sess = create_modal_dialog_shell(app.engine, app.window, "检查更新 - " OE_IDE, 620, 480, true);
    if (!sess) return nullptr;

    struct State {
        IdeApp*                 app = nullptr;
        DialogSession*          sess = nullptr;
        alg_engine              engine = 0;
        std::atomic<bool>       alive{true};
        std::atomic<bool>       busy{false};
        std::atomic<bool>       cancel{false};
        bool                    ready_to_apply = false;
        std::string             app_dir;
        std::string             stage_dir;
        upd::UpdateCheckResult last_info;

        alg_widget lbl_ver    = 0;
        alg_widget cmb_source = 0;
        alg_widget ed_mirror  = 0;
        alg_widget ed_notes   = 0;
        alg_widget prog       = 0;
        alg_widget lbl_status = 0;
        alg_widget btn_check  = 0;
        alg_widget btn_action = 0;
        alg_widget btn_close  = 0;
    };

    auto st = std::make_shared<State>();
    st->app     = &app;
    st->sess    = sess.get();
    st->engine  = app.engine;
    st->app_dir = ec::platform::executable_dir();
    const std::string cur_ver = upd::current_ide_version(st->app_dir);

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
    const alg_rect zr{0.0f, 0.0f, 0.0f, 0.0f};

    alg_widget root = alg_window_root(sess->win);
    auto col = algui::column(algui::Ui(root)).fill_parent(true).padding(16.0f).gap(10.0f).background(bg);

    st->lbl_ver = alg_label_create(col.handle(), &zr, ("当前版本：v" + cur_ver + "（等待检查）").c_str());
    alg_widget_set_font_size(st->lbl_ver, 13.5f);
    alg_widget_set_style_color_all(st->lbl_ver, ALG_STYLE_TEXT_COLOR, ink);
    algui::layout_item(st->lbl_ver).height(24.0f);

    // 下载源选择行：默认国内镜像（失败自动回退 GitHub）
    auto src_row = algui::row(algui::Ui(col.handle())).gap(8.0f);
    algui::layout_item(src_row.handle()).height(28.0f);

    alg_widget lbl_src = alg_label_create(src_row.handle(), &zr, "更新源：");
    alg_widget_set_font_size(lbl_src, 12.5f);
    alg_widget_set_style_color_all(lbl_src, ALG_STYLE_TEXT_COLOR, ink);
    algui::layout_item(lbl_src).width(56.0f).height(28.0f);

    st->cmb_source = alg_widget_create_ex(src_row.handle(), ALGUI_CLASS_COMBO_BOX, &zr);
    {
        const alg_color inp_bg = lt ? alg_color{255, 255, 255, 255} : alg_color{43, 43, 46, 255};
        const alg_color inp_bd = lt ? alg_color{196, 196, 208, 255} : alg_color{74, 74, 80, 255};
        const alg_color accent = lt ? alg_color{99, 82, 220, 255}   : alg_color{124, 110, 236, 255};
        const alg_color sel_bg = lt ? alg_color{226, 224, 248, 255} : alg_color{66, 62, 108, 255};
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
    }
    algui_combo_box_set_editable(st->cmb_source, 0);
    algui_combo_box_add_item(st->cmb_source, "国内镜像（默认）");
    algui_combo_box_add_item(st->cmb_source, "GitHub 直连");
    algui_combo_box_add_item(st->cmb_source, "自定义镜像前缀");
    algui_combo_box_set_selected(st->cmb_source, static_cast<int32_t>(g_last_update_source));
    algui::layout_item(st->cmb_source).width(156.0f).height(28.0f);

    st->ed_mirror = alg_widget_create_ex(src_row.handle(), ALGUI_CLASS_EDIT_BOX, &zr);
    style_edit(st->ed_mirror, lt);
    algui_edit_box_set_placeholder(st->ed_mirror, "自定义镜像前缀，如 https://gh-proxy.com/");
    alg_widget_set_text(st->ed_mirror, g_last_custom_mirror.c_str());
    algui::layout_item(st->ed_mirror).flex_grow(1.0f).height(28.0f);

    st->btn_check = alg_button_create(src_row.handle(), &zr, "检查更新");
    style_button(st->btn_check, false, lt);
    algui::layout_item(st->btn_check).width(84.0f).height(28.0f);

    // 版本更新说明区
    alg_widget lbl_notes = alg_label_create(col.handle(), &zr, "版本更新说明（当前为内测更新通道：OpenEasy-Releases，正式开源后切回主仓）：");
    alg_widget_set_font_size(lbl_notes, 12.0f);
    alg_widget_set_style_color_all(lbl_notes, ALG_STYLE_TEXT_COLOR, muted);
    algui::layout_item(lbl_notes).height(18.0f);

    st->ed_notes = alg_widget_create_ex(col.handle(), ALGUI_CLASS_EDIT_BOX, &zr);
    style_edit(st->ed_notes, lt);
    algui_edit_box_set_multiline(st->ed_notes, 1);
    algui_edit_box_set_readonly(st->ed_notes, 1);
    alg_widget_set_style_number(st->ed_notes, ALGUI_STYLE_WORD_WRAP, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_text(st->ed_notes, "正在从所选更新源获取最新版本清单...");
    algui::layout_item(st->ed_notes).flex_grow(1.0f);

    // AlGUI 进度条 + 实时状态
    st->prog = alg_widget_create_ex(col.handle(), ALGUI_CLASS_PROGRESS_BAR, &zr);
    algui_progress_bar_set_progress(st->prog, 0.0f);
    algui::layout_item(st->prog).height(12.0f);

    st->lbl_status = alg_label_create(col.handle(), &zr, "准备就绪");
    alg_widget_set_font_size(st->lbl_status, 12.0f);
    alg_widget_set_style_color_all(st->lbl_status, ALG_STYLE_TEXT_COLOR, muted);
    algui::layout_item(st->lbl_status).height(20.0f);

    // 底部按钮行
    auto btn_row = algui::row(algui::Ui(col.handle())).gap(8.0f);
    algui::layout_item(btn_row.handle()).height(30.0f);
    auto sp = algui::row(algui::Ui(btn_row.handle()));
    algui::layout_item(sp.handle()).flex_grow(1.0f);

    st->btn_action = alg_button_create(btn_row.handle(), &zr, "立即更新");
    style_button(st->btn_action, true, lt);
    algui::layout_item(st->btn_action).width(110.0f).height(30.0f);

    st->btn_close = alg_button_create(btn_row.handle(), &zr, "关闭");
    style_button(st->btn_close, false, lt);
    algui::layout_item(st->btn_close).width(84.0f).height(30.0f);

    auto start_check = [](std::shared_ptr<State> s) {
        if (!s || s->busy.exchange(true)) return;
        s->cancel.store(false);
        s->ready_to_apply = false;
        const int sel = s->cmb_source ? std::max(0, algui_combo_box_selected(s->cmb_source)) : 0;
        const auto src = static_cast<upd::UpdateSource>(sel);
        const char* raw_m = s->ed_mirror ? alg_widget_get_text(s->ed_mirror) : "";
        const std::string custom = raw_m ? std::string(raw_m) : std::string{};
        g_last_update_source = src;
        g_last_custom_mirror = custom;

        if (s->prog) algui_progress_bar_set_progress(s->prog, 0.12f);
        if (s->lbl_status) alg_widget_set_text(s->lbl_status, "正在连接更新源检查版本...");
        if (s->btn_action) alg_widget_set_text(s->btn_action, "检查中...");

        std::thread([s, src, custom]() {
            const auto res = upd::check_for_updates(src, custom, s->app_dir, &s->cancel);
            post_ui(s->engine, [s, res]() {
                s->busy.store(false);
                if (!s->alive.load()) return;
                s->last_info = res;
                if (!res.ok) {
                    if (s->prog) algui_progress_bar_set_progress(s->prog, 0.0f);
                    if (s->lbl_status) alg_widget_set_text(s->lbl_status, "检查失败，可切换更新源后重试");
                    if (s->ed_notes) alg_widget_set_text(s->ed_notes, res.error.c_str());
                    if (s->btn_action) alg_widget_set_text(s->btn_action, "立即更新");
                    return;
                }
                if (s->prog) algui_progress_bar_set_progress(s->prog, res.has_update ? 0.0f : 1.0f);
                const std::string hdr = "当前版本：v" + res.current_version +
                                        "   →   最新：v" + res.latest_version +
                                        (res.date.empty() ? "" : (" (" + res.date + ")"));
                if (s->lbl_ver) alg_widget_set_text(s->lbl_ver, hdr.c_str());

                std::string detail = res.notes;
                if (res.requires_reinstall) {
                    const std::string hint = res.reinstall_hint.empty()
                        ? ("当前版本 v" + res.current_version + " 低于新基准版本 v" + res.min_incremental_version +
                           "，请前往内测群下载最新安装包直接覆盖安装（安装器已支持平滑覆盖并保留个人文件与 ecom 模块）。")
                        : res.reinstall_hint;
                    detail = "【需要重新安装安装包】\n" + hint + "\n\n" + detail;
                    if (s->lbl_status) alg_widget_set_text(s->lbl_status, "当前版本低于增量更新基准，请前往群内下载最新安装包覆盖安装");
                    if (s->btn_action) alg_widget_set_text(s->btn_action, "需重装安装包");
                } else if (res.has_update) {
                    detail += "\n\n本次增量更新组件（共 " + std::to_string(res.pending_packages.size()) +
                              " 项，合计 " + format_bytes(res.download_bytes) +
                              "，跳过 " + std::to_string(res.skipped_packages) + " 个未变更组件）：\n";
                    for (const auto& p : res.pending_packages) {
                        detail += "  · " + p.name + " (" + format_bytes(p.size) + ")\n";
                    }
                    const std::string st_txt = "发现新版本（来源：" + res.used_mirror +
                                               "），增量大小 " + format_bytes(res.download_bytes);
                    if (s->lbl_status) alg_widget_set_text(s->lbl_status, st_txt.c_str());
                    if (s->btn_action) alg_widget_set_text(s->btn_action, "立即更新");
                } else {
                    const std::string st_txt = "已是最新版本（来源：" + res.used_mirror + "）";
                    if (s->lbl_status) alg_widget_set_text(s->lbl_status, st_txt.c_str());
                    if (s->btn_action) alg_widget_set_text(s->btn_action, "已是最新");
                }
                if (s->ed_notes) alg_widget_set_text(s->ed_notes, detail.c_str());
            });
        }).detach();
    };

    alg_widget_on_click(st->btn_check, [](alg_widget, void* u) {
        auto s = *static_cast<std::shared_ptr<State>*>(u);
        if (s->busy.load()) return;
        // 通过局部 lambda 触发检查
        s->busy.store(true);
        s->cancel.store(false);
        s->ready_to_apply = false;
        const int sel = s->cmb_source ? std::max(0, algui_combo_box_selected(s->cmb_source)) : 0;
        const auto src = static_cast<upd::UpdateSource>(sel);
        const char* raw_m = s->ed_mirror ? alg_widget_get_text(s->ed_mirror) : "";
        const std::string custom = raw_m ? std::string(raw_m) : std::string{};
        g_last_update_source = src;
        g_last_custom_mirror = custom;
        if (s->prog) algui_progress_bar_set_progress(s->prog, 0.12f);
        if (s->lbl_status) alg_widget_set_text(s->lbl_status, "正在连接更新源检查版本...");
        std::thread([s, src, custom]() {
            const auto res = upd::check_for_updates(src, custom, s->app_dir, &s->cancel);
            post_ui(s->engine, [s, res]() {
                s->busy.store(false);
                if (!s->alive.load()) return;
                s->last_info = res;
                if (!res.ok) {
                    if (s->prog) algui_progress_bar_set_progress(s->prog, 0.0f);
                    if (s->lbl_status) alg_widget_set_text(s->lbl_status, "检查失败，可切换更新源后重试");
                    if (s->ed_notes) alg_widget_set_text(s->ed_notes, res.error.c_str());
                    return;
                }
                const std::string hdr = "当前版本：v" + res.current_version +
                                        "   →   最新：v" + res.latest_version +
                                        (res.date.empty() ? "" : (" (" + res.date + ")"));
                if (s->lbl_ver) alg_widget_set_text(s->lbl_ver, hdr.c_str());
                if (s->prog) algui_progress_bar_set_progress(s->prog, res.has_update ? 0.0f : 1.0f);
                std::string detail = res.notes;
                if (res.requires_reinstall) {
                    const std::string hint = res.reinstall_hint.empty()
                        ? ("当前版本 v" + res.current_version + " 低于新基准版本 v" + res.min_incremental_version +
                           "，请前往内测群下载最新安装包直接覆盖安装（安装器已支持平滑覆盖并保留个人文件与 ecom 模块）。")
                        : res.reinstall_hint;
                    detail = "【需要重新安装安装包】\n" + hint + "\n\n" + detail;
                    if (s->lbl_status) alg_widget_set_text(s->lbl_status, "当前版本低于增量更新基准，请前往群内下载最新安装包覆盖安装");
                    if (s->btn_action) alg_widget_set_text(s->btn_action, "需重装安装包");
                } else {
                    if (s->lbl_status) {
                        const std::string st_txt = res.has_update
                            ? ("发现新版本（" + res.used_mirror + "），增量 " + format_bytes(res.download_bytes))
                            : ("已是最新版本（" + res.used_mirror + "）");
                        alg_widget_set_text(s->lbl_status, st_txt.c_str());
                    }
                    if (s->btn_action) alg_widget_set_text(s->btn_action, res.has_update ? "立即更新" : "已是最新");
                }
                if (s->ed_notes) alg_widget_set_text(s->ed_notes, detail.c_str());
            });
        }).detach();
    }, holder);

    alg_widget_on_click(st->btn_action, [](alg_widget, void* u) {
        auto s = *static_cast<std::shared_ptr<State>*>(u);
        if (s->ready_to_apply) {
            std::string err;
            const std::string exe_path = s->app_dir + "\\" OE_IDE_EXE;
            if (!upd::launch_update_applier(s->stage_dir, s->app_dir, exe_path, err)) {
                if (s->lbl_status) alg_widget_set_text(s->lbl_status, ("启动更新器失败：" + err).c_str());
                return;
            }
            if (s->sess) s->sess->request_close();
            if (s->app && s->app->window) alg_window_request_close(s->app->window);
            return;
        }
        if (s->busy.load()) {
            s->cancel.store(true);
            if (s->lbl_status) alg_widget_set_text(s->lbl_status, "正在取消...");
            return;
        }
        if (!s->last_info.ok || !s->last_info.has_update) return;
        if (s->last_info.requires_reinstall) {
            if (s->lbl_status) {
                alg_widget_set_text(s->lbl_status,
                                    "当前版本低于增量更新基准，请前往群内下载最新安装包覆盖安装（将保留个人文件与 ecom）");
            }
            return;
        }

        s->busy.store(true);
        s->cancel.store(false);
        const int sel = s->cmb_source ? std::max(0, algui_combo_box_selected(s->cmb_source)) : 0;
        const auto src = static_cast<upd::UpdateSource>(sel);
        const char* raw_m = s->ed_mirror ? alg_widget_get_text(s->ed_mirror) : "";
        const std::string custom = raw_m ? std::string(raw_m) : std::string{};
        const auto info = s->last_info;

        if (s->btn_action) alg_widget_set_text(s->btn_action, "取消下载");
        if (s->lbl_status) alg_widget_set_text(s->lbl_status, "开始下载增量更新包...");

        std::thread([s, info, src, custom]() {
            std::string stage_dir, err;
            const bool ok = upd::download_update_packages(
                info, src, custom, s->cancel,
                [s](const upd::UpdateProgress& p) {
                    post_ui(s->engine, [s, p]() {
                        if (!s->alive.load()) return;
                        const float ratio = p.total_bytes > 0
                            ? std::min(1.0f, static_cast<float>(p.done_bytes) / static_cast<float>(p.total_bytes))
                            : 0.0f;
                        if (s->prog) algui_progress_bar_set_progress(s->prog, ratio);
                        char msg[256]{};
                        std::snprintf(msg, sizeof(msg), "[%zu/%zu] %s  ·  %s / %s  (%.1f MB/s)",
                                      p.pkg_index, p.pkg_total, p.pkg_name.c_str(),
                                      format_bytes(p.done_bytes).c_str(),
                                      format_bytes(p.total_bytes).c_str(),
                                      p.speed_bps / (1024.0 * 1024.0));
                        if (s->lbl_status) alg_widget_set_text(s->lbl_status, msg);
                    });
                },
                stage_dir, err);
            post_ui(s->engine, [s, ok, stage_dir, err]() {
                s->busy.store(false);
                if (!s->alive.load()) return;
                if (!ok) {
                    if (s->lbl_status) alg_widget_set_text(s->lbl_status, err.c_str());
                    if (s->btn_action) alg_widget_set_text(s->btn_action, "重试更新");
                    return;
                }
                s->stage_dir = stage_dir;
                s->ready_to_apply = true;
                if (s->prog) algui_progress_bar_set_progress(s->prog, 1.0f);
                if (s->lbl_status) alg_widget_set_text(s->lbl_status, "下载并校验完成，点击右侧按钮重启并应用更新。");
                if (s->btn_action) alg_widget_set_text(s->btn_action, "重启更新");
            });
        }).detach();
    }, holder);

    alg_widget_on_click(st->btn_close, [](alg_widget, void* u) {
        auto s = *static_cast<std::shared_ptr<State>*>(u);
        s->cancel.store(true);
        if (s->sess) s->sess->request_close();
    }, holder);

    // 打开弹窗即自动检查一次
    if (show) {
        start_check(st);
        finalize_and_show_dialog(std::move(sess), true);
    }
    return sess;
}

} // namespace easycore_ide
