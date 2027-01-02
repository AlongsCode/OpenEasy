#include "ide_git_panel.hpp"
#include "git/git_subsystem.hpp"
#include "ide_app.hpp"

#include <memory>
#include <string>
#include <utility>

namespace easycore_ide {

namespace {

std::shared_ptr<IdeGitPanelState> ensure_git_panel_state(IdeApp& app) {
    if (!app.git_panel) {
        auto st = std::make_shared<IdeGitPanelState>();
        st->engine = app.engine;
        st->host = git::create_ide_app_git_host(app);
        st->accounts = core::load_git_accounts();
        app.git_panel = std::move(st);
    } else if (!app.git_panel->host) {
        app.git_panel->engine = app.engine;
        app.git_panel->host = git::create_ide_app_git_host(app);
    }
    return app.git_panel;
}

} // namespace

void set_git_panel_slot(IdeApp& app, alg_widget slot) {
    ensure_git_panel_state(app)->slot = slot;
}

alg_widget git_panel_slot(const IdeApp& app) noexcept {
    return app.git_panel ? app.git_panel->slot : 0;
}

void mount_git_panel(IdeApp& app) {
    auto st = ensure_git_panel_state(app);
    if (!st || !st->slot || !st->host) return;
    git::mount_panel_ui(*st->host);
}

void show_git_panel(IdeApp& app) {
    if (!app.git_panel || !app.git_panel->host) return;
    git::show_panel_ui(*app.git_panel->host);
}

bool toggle_git_panel(IdeApp& app) {
    const alg_widget slot = git_panel_slot(app);
    if (!app.dock || !slot) return false;
    alg_rect rc{};
    const bool shown = algui_dock_pane_rect(app.dock, slot, &rc) != 0;
    if (shown) {
        algui::DockPane(app.dock).set_pane_visible(slot, false);
    } else {
        show_git_panel(app);
    }
    return true;
}

void refresh_git_panel_theme(IdeApp& app) {
    if (!app.git_panel || !app.git_panel->host) return;
    git::refresh_panel_theme(*app.git_panel->host);
}

void refresh_git_panel_status(IdeApp& app, bool force_reload_commits) {
    if (!app.git_panel || !app.git_panel->host) return;
    git::trigger_git_refresh(*app.git_panel->host, force_reload_commits, false);
}

std::string git_panel_statusbar_summary(const IdeApp& app) {
    if (!app.git_panel) return {};
    return git::format_statusbar_summary(*app.git_panel);
}

std::unique_ptr<DialogSession> open_git_accounts_dialog(IdeApp& app, bool show) {
    auto st = ensure_git_panel_state(app);
    if (!st || !st->host) return nullptr;
    return git::open_accounts_dialog_ui(*st->host, show);
}

std::unique_ptr<DialogSession> open_git_publish_dialog(IdeApp& app, bool show) {
    auto st = ensure_git_panel_state(app);
    if (!st || !st->host) return nullptr;
    return git::open_publish_dialog_ui(*st->host, show);
}

std::unique_ptr<DialogSession> open_git_clone_dialog(IdeApp& app, bool show) {
    auto st = ensure_git_panel_state(app);
    if (!st || !st->host) return nullptr;
    return git::open_clone_dialog_ui(*st->host, show);
}

std::unique_ptr<DialogSession> open_git_submit_pkg_dialog(IdeApp& app, bool show) {
    auto st = ensure_git_panel_state(app);
    if (!st || !st->host) return nullptr;
    return git::open_submit_pkg_dialog_ui(*st->host, show);
}

void shutdown_git_panel(IdeApp& app) {
    auto st = std::move(app.git_panel);
    git::shutdown_subsystem(std::move(st));
}

} // namespace easycore_ide
