#include "debug/debug_subsystem.hpp"
#include "ide_app.hpp"

namespace easycore_ide {

DebugSubsystem::~DebugSubsystem() {
    (void)session.stop();
}

void DebugSubsystemDeleter::operator()(DebugSubsystem* ptr) const noexcept {
    delete ptr;
}

DebugSubsystem& ensure_debug_subsystem(IdeApp& app) {
    if (!app.dbg) {
        app.dbg.reset(new DebugSubsystem{});
    }
    return *app.dbg;
}

DebugSubsystem* find_debug_subsystem(IdeApp& app) noexcept {
    return app.dbg.get();
}

const DebugSubsystem* find_debug_subsystem(const IdeApp& app) noexcept {
    return app.dbg.get();
}

bool is_debug_readonly(const IdeApp& app) noexcept {
    return app.dbg && app.dbg->readonly;
}

bool is_debug_session_active(const IdeApp& app) noexcept {
    return app.dbg && app.dbg->session.is_active();
}

bool is_debug_session_paused(const IdeApp& app) noexcept {
    return app.dbg && app.dbg->session.is_paused();
}

bool can_debug_step(const IdeApp& app) noexcept {
    return app.dbg && app.dbg->session.can_step();
}

bool debug_session_has_pending_events(const IdeApp& app) noexcept {
    return app.dbg && app.dbg->session.has_pending_events();
}

bool stop_debug_session(IdeApp& app) {
    return app.dbg && app.dbg->session.stop();
}

bool has_debug_exec_location(const IdeApp& app) noexcept {
    return app.dbg && app.dbg->exec_handler != 0u;
}

void get_debug_last_error_location(const IdeApp& app, uint32_t& out_handler, uint32_t& out_source) noexcept {
    if (!app.dbg) {
        out_handler = 0u;
        out_source = 0u;
        return;
    }
    out_handler = app.dbg->err_handler;
    out_source = app.dbg->err_source;
}

void set_debug_last_error_location(IdeApp& app, uint32_t handler, uint32_t source) {
    auto& dbg = ensure_debug_subsystem(app);
    dbg.err_handler = handler;
    dbg.err_source = source;
}

void clear_all_debug_breakpoint_conditions(IdeApp& app) {
    if (!app.dbg) return;
    app.dbg->cond_bps.clear();
    app.dbg->session.clear_breakpoint_conditions();
}

bool debug_step_over_cmd(IdeApp& app) {
    return debug_step_cmd(app, core::DebugStepMode::Over);
}

bool debug_step_into_cmd(IdeApp& app) {
    return debug_step_cmd(app, core::DebugStepMode::Into);
}

bool debug_step_out_cmd(IdeApp& app) {
    return debug_step_cmd(app, core::DebugStepMode::Out);
}

bool goto_debug_exec_location_cmd(IdeApp& app) {
    auto* dbg = find_debug_subsystem(app);
    if (!dbg || !dbg->session.is_paused() || dbg->exec_handler == 0u) return false;
    app.nav_history.push_before_jump(capture_current_nav_location(app));
    if (dbg->viewing_other_thread()) {
        select_debug_thread(app, dbg->stop_tid);
    } else if (dbg->view_frame != 0u) {
        select_debug_frame(app, 0u);
    } else if (locate_debug_source(app, dbg->exec_handler, dbg->exec_source, true)) {
        sync_status_and_title(app, "已定位到现行执行位置");
    }
    return true;
}

void register_debug_widget_classes(alg_engine engine) {
    if (!engine) return;
    {
        alg_widget_class cls{};
        cls.struct_size = sizeof(cls);
        cls.class_name_utf8 = "easycore.debug_ticker";
        cls.user_data_size = static_cast<uint32_t>(sizeof(DebugTickerState));
        cls.flags = 0;
        cls.cursor = ALG_CURSOR_ARROW;
        cls.proc = &debug_ticker_proc;
        alg_widget_class_register(engine, &cls);
    }
    {
        alg_widget_class cls{};
        cls.struct_size = sizeof(cls);
        cls.class_name_utf8 = "easycore.debug_telemetry";
        cls.user_data_size = static_cast<uint32_t>(sizeof(DebugTelemetryWidgetState));
        cls.flags = ALG_WCF_INTERACTIVE;
        cls.cursor = ALG_CURSOR_ARROW;
        cls.proc = &debug_telemetry_proc;
        alg_widget_class_register(engine, &cls);
    }
}

void mount_debug_ticker(IdeApp& app) {
    if (!app.window) return;
    auto& dbg = ensure_debug_subsystem(app);
    dbg.debug_ticker = alg_widget_create_ex(alg_window_root(app.window), "easycore.debug_ticker", &kZeroRect);
    if (dbg.debug_ticker) {
        if (auto* ts = static_cast<DebugTickerState*>(alg_widget_user_data(dbg.debug_ticker))) {
            ts->app = &app;
        }
    }
}

alg_widget debug_ticker_widget(const IdeApp& app) noexcept {
    return app.dbg ? app.dbg->debug_ticker : 0;
}

void request_debug_ticker_frame(IdeApp& app, float delay_ms) {
    if (app.dbg && app.dbg->debug_ticker) {
        alg_widget_request_frame(app.dbg->debug_ticker, delay_ms);
    }
}

void clear_debug_ticker_armed(IdeApp& app) noexcept {
    if (app.dbg) {
        app.dbg->debug_ticker_armed = false;
    }
}

void set_debug_dock_slots(IdeApp& app, alg_widget stk, alg_widget var,
                          alg_widget wat, alg_widget telemetry) {
    auto& dbg = ensure_debug_subsystem(app);
    dbg.slot_stk = stk;
    dbg.slot_var = var;
    dbg.slot_wat = wat;
    dbg.slot_telemetry = telemetry;
}

DebugDockSlots debug_dock_slots(const IdeApp& app) noexcept {
    if (!app.dbg) return {};
    return {app.dbg->slot_stk, app.dbg->slot_var, app.dbg->slot_wat, app.dbg->slot_telemetry};
}

void attach_debug_list_cell_tips(IdeApp& app, alg_widget cell_tip) {
    if (!app.dbg || !cell_tip) return;
    for (alg_widget lv : {app.dbg->stk_list, app.dbg->var_list, app.dbg->wat_list}) {
        if (lv) algui_list_view_set_cell_tip(lv, cell_tip);
    }
}

void invalidate_debug_telemetry_view(IdeApp& app) {
    if (app.dbg && app.dbg->telemetry_view) {
        alg_widget_invalidate(app.dbg->telemetry_view);
    }
}

bool try_debug_panel_context_menu(IdeApp& app, alg_widget focused_widget) {
    if (!focused_widget || !app.dbg || focused_widget != app.dbg->wat_list) return false;
    const alg_rect wb = alg_widget_get_bounds(focused_widget);
    float px = wb.x + 28.0f, py = wb.y + 32.0f;
    const int32_t sel = algui_list_view_selected(focused_widget);
    alg_rect rr{};
    if (sel >= 0 && algui_list_view_row_rect(focused_widget, sel, &rr)) {
        px = rr.x + 36.0f;
        py = rr.y + rr.h;
    }
    return show_debug_watch_context_menu(app, px, py) != 0;
}

bool try_debug_panel_copy(IdeApp& app, alg_widget focused_widget) {
    if (!focused_widget || !app.dbg) return false;
    if (focused_widget != app.dbg->stk_list &&
        focused_widget != app.dbg->var_list &&
        focused_widget != app.dbg->wat_list) {
        return false;
    }
    const int32_t sel = algui_list_view_selected(focused_widget);
    if (sel < 0) return false;
    const int32_t cols = (focused_widget == app.dbg->var_list) ? 4 : 3;
    algui_list_view_select_cell_range(focused_widget, sel, 0, sel, cols - 1, 0);
    const int32_t copied = algui_list_view_copy_cells(focused_widget);
    algui_list_view_clear_cell_ranges(focused_widget);
    if (copied > 0) {
        sync_status_and_title(app, "已复制当前调试表格行（TSV）到剪贴板");
        return true;
    }
    return false;
}

bool has_paused_debug_variables(const IdeApp& app) noexcept {
    return app.dbg && app.dbg->session.is_paused() && !app.dbg->variables.empty();
}

bool evaluate_paused_debug_hover(const IdeApp& app, std::string_view expr_utf8,
                                 std::string& out_type, std::string& out_value,
                                 std::string& out_frame_label) {
    if (!has_paused_debug_variables(app) || expr_utf8.empty()) return false;
    const core::DebugExprResult dval = core::evaluate_debug_expression(
        expr_utf8, app.dbg->variables, app.dbg->session.selected_handler());
    if (!dval.ok) return false;
    out_type = dval.type_name;
    out_value = dval.value_text;
    out_frame_label = debug_frame_label(app);
    return true;
}

} // namespace easycore_ide
