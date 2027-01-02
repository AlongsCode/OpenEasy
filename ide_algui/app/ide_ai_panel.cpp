#include "ide_ai_panel.hpp"
#include "ai/ai_subsystem.hpp"
#include "ide_app.hpp"

namespace easycore_ide {

namespace {

AiSubsystem& ensure_ai_subsystem(IdeApp& app) {
    if (!app.ai) {
        app.ai.reset(new AiSubsystem{});
        app.ai->host = ai::create_ide_app_ai_host(app);
    }
    return *app.ai;
}

} // namespace

void set_ai_panel_slot(IdeApp& app, alg_widget slot) {
    ensure_ai_subsystem(app).slot = slot;
}

alg_widget ai_panel_slot(const IdeApp& app) noexcept {
    return app.ai ? app.ai->slot : 0;
}

void mount_ai_panel(IdeApp& app) {
    auto& st = ensure_ai_subsystem(app);
    if (!st.slot || !st.host) return;
    ai::mount_panel_ui(*st.host);
}

void show_ai_panel(IdeApp& app, bool focus_input) {
    if (!app.ai || !app.ai->host) return;
    ai::show_panel_ui(*app.ai->host, focus_input);
}

bool toggle_ai_panel(IdeApp& app) {
    if (!app.ai || !app.ai->host) return false;
    return ai::toggle_panel_ui(*app.ai->host);
}

void refresh_ai_panel_theme(IdeApp& app) {
    if (!app.ai || !app.ai->host) return;
    ai::refresh_panel_theme(*app.ai->host);
}

void refresh_ai_panel_header(IdeApp& app) {
    if (!app.ai || !app.ai->host) return;
    ai::refresh_panel_header(*app.ai->host);
}

std::unique_ptr<DialogSession> open_ai_settings_dialog(IdeApp& app, bool show) {
    auto& st = ensure_ai_subsystem(app);
    if (!st.host) return nullptr;
    return ai::open_settings_dialog_ui(*st.host, show);
}

bool start_ai_panel_turn(IdeApp& app, const std::string& prompt_utf8) {
    if (!app.ai || !app.ai->host) return false;
    return ai::start_turn(*app.ai->host, prompt_utf8);
}

void stop_ai_panel_turn(IdeApp& app) {
    if (!app.ai || !app.ai->host) return;
    ai::stop_turn(*app.ai->host);
}

bool undo_ai_panel_last_turn(IdeApp& app) {
    if (!app.ai || !app.ai->host) return false;
    return ai::undo_last_turn(*app.ai->host);
}

bool compact_ai_panel_history(IdeApp& app) {
    if (!app.ai || !app.ai->host) return false;
    return ai::compact_history(*app.ai->host);
}

void reset_ai_panel_conversation(IdeApp& app) {
    if (!app.ai || !app.ai->host) return;
    ai::reset_conversation(*app.ai->host);
}

void reset_ai_panel_for_project_change(IdeApp& app) {
    if (!app.ai || !app.ai->host) return;
    ai::reset_for_project_change(*app.ai->host);
}

void reload_ai_panel_skills(IdeApp& app) {
    if (!app.ai || !app.ai->host || !app.ai->mounted) return;
    ai::reload_workspace_knowledge(*app.ai->host, *app.ai);
}

void pump_ai_panel_ui(IdeApp& app) {
    if (!app.ai || !app.ai->host) return;
    ai::pump_ui(*app.ai->host);
}

bool is_ai_panel_running(const IdeApp& app) noexcept {
    return app.ai && app.ai->running;
}

bool can_undo_ai_panel_turn(const IdeApp& app) noexcept {
    return app.ai && !app.ai->running && app.ai->session.can_undo_last_turn();
}

void shutdown_ai_panel(IdeApp& app) {
    if (!app.ai || !app.ai->host) return;
    ai::shutdown_subsystem(*app.ai->host);
}

} // namespace easycore_ide
