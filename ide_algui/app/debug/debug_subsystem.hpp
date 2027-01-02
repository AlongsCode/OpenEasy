#pragma once

#include "ide_core/ide_debug_session.hpp"

#include <algui/algui.hpp>
#include <algui/algui_decl.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace easycore_ide {

struct IdeApp;

struct DebugWatchEntry {
    std::string expr;
    std::string scope_sub;
};

struct DebugCondBreakpoint {
    uint32_t    handler_id = 0;
    uint32_t    stmt_offset = 0;
    std::string expr;
    int32_t     skip_count = 0;
    bool        enabled = true;
};

inline constexpr size_t kTelemetryCapacity = 48u;

struct DebugTelemetryData {
    std::array<float, kTelemetryCapacity> cpu_samples{};
    std::array<float, kTelemetryCapacity> mem_samples{};
    size_t   count = 0;
    size_t   head = 0;
    float    current_cpu = 0.0f;
    float    peak_cpu = 0.0f;
    float    current_mem_mb = 0.0f;
    float    peak_mem_mb = 0.0f;
    uint32_t target_pid = 0;
    float    elapsed_s = 0.0f;
    bool     active = false;
    bool     paused = false;
    bool     finished = false;
    uint64_t prev_proc_time_100ns = 0;
    uint64_t prev_wall_time_us = 0;
    bool     has_cpu_baseline = false;
    float    sample_accum_ms = 0.0f;
};

struct DebugTarget {
    bool     break_at_entry = false;
    uint32_t rtc_handler = 0;
    uint32_t rtc_source = 0;
    bool     rtc_keep_bp = false;
};

struct DebugTickerState {
    IdeApp* app = nullptr;
};

inline constexpr uint32_t kDebugTelemetryMagic = 0x4454454Cu; // "DTEL"

struct DebugTelemetryWidgetState {
    uint32_t magic = 0;
    IdeApp*  app = nullptr;
    int32_t  hover_card = -1; // -1 none, 0 CPU, 1 Memory
    int32_t  hover_idx = -1;  // chronological index [0..count-1]
    float    hover_x = 0.0f;
    float    hover_y = 0.0f;
    float    pulse_phase = 0.0f;
};

/// Complete vertical state for the Debug subsystem (session, dock slots,
/// panel widgets, threads/frames/variables/watches/conditional breakpoints,
/// and live CPU/memory telemetry). Owned opaquely by `IdeApp` via
/// `std::unique_ptr<DebugSubsystem, DebugSubsystemDeleter>` so `ide_app.hpp`
/// pulls in zero `ide_debug_session.hpp` or flat debug state dependencies.
struct DebugSubsystem {
    // Dock slots & event-polling ticker
    alg_widget slot_stk = 0;
    alg_widget slot_var = 0;
    alg_widget slot_wat = 0;
    alg_widget slot_telemetry = 0;
    alg_widget debug_ticker = 0;
    bool       debug_ticker_armed = false;

    // Debug panel widget handles
    alg_widget stk_list = 0;
    alg_widget stk_thread = 0;
    alg_widget stk_hint = 0;
    alg_widget stk_back = 0;
    alg_widget var_list = 0;
    alg_widget var_action = 0;
    alg_widget var_watch = 0;
    alg_widget var_path = 0;
    alg_widget wat_list = 0;
    alg_widget wat_summary_lbl = 0;
    alg_widget telemetry_view = 0;
    alg_widget telemetry_status_lbl = 0;

    // Session & runtime debug state
    core::IdeDebugSession                    session;
    bool                                     readonly = false;
    uint32_t                                 exec_handler = 0;
    uint32_t                                 exec_source = 0;
    uint32_t                                 err_handler = 0;
    uint32_t                                 err_source = 0;
    DebugTarget                              target;
    std::vector<core::DebugThread>           threads;
    std::vector<std::string>                 thread_labels;
    uint32_t                                 stop_tid = 0;
    uint32_t                                 view_tid = 0;
    std::vector<core::DebugStackFrame>       frames;
    uint32_t                                 view_frame = 0; // 已显示的变量快照所属帧，独立于实际暂停位置
    std::vector<core::DebugVariableSnapshot> variables;
    std::vector<DebugWatchEntry>             watches;
    std::vector<DebugCondBreakpoint>         cond_bps;
    DebugTelemetryData                       telemetry;

    bool viewing_other_thread() const noexcept { return view_tid != 0u && view_tid != stop_tid; }

    ~DebugSubsystem();
};

// ---- Subsystem accessors (implemented in debug/debug_subsystem.cpp) ----
DebugSubsystem&       ensure_debug_subsystem(IdeApp& app);
DebugSubsystem*       find_debug_subsystem(IdeApp& app) noexcept;
const DebugSubsystem* find_debug_subsystem(const IdeApp& app) noexcept;

// ---- Debug-typed entrypoints (kept out of ide_app.hpp so ide_app.hpp stays header-clean) ----
int32_t ALG_CALL debug_ticker_proc(alg_widget self, int32_t ev, const alg_widget_event_info* info, void*);
int32_t ALG_CALL debug_telemetry_proc(alg_widget self, int32_t event, const alg_widget_event_info* info, void* user);
bool launch_debug_session(IdeApp& app, const core::DebugStartOptions& opts, std::string& error);
void collect_all_ide_breakpoints(const IdeApp& app, std::vector<core::DebugBreakpointSpec>& out_bps);
void refresh_debug_variables_panel(IdeApp& app, const core::DebugVariableSnapshot* selected = nullptr);
bool debug_step_cmd(IdeApp& app, core::DebugStepMode mode);

} // namespace easycore_ide
