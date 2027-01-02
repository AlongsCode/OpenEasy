#pragma once

#include "ai/ai_host.hpp"
#include "ide_core/ide_ai_agent.hpp"
#include "ide_core/ide_ai_client.hpp"
#include "ide_core/ide_ai_mcp.hpp"
#include "ide_core/ide_settings.hpp"

#include <algui/algui.hpp>
#include <algui/algui_extras.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_set>
#include <utility>
#include <vector>

namespace easycore_ide {

struct DialogSession;
struct IdeApp;

// Declared in ide_code_workspace.cpp; independent of IdeApp.
alg_item_model make_string_vec_model(std::vector<std::string>* vec);

namespace ai {

inline constexpr alg_rect kZeroRect{0.0f, 0.0f, 0.0f, 0.0f};
inline constexpr float kAiHeaderH = 64.0f;
inline constexpr size_t kAiMaxPendingImages = 4u;

struct FeedEntry {
    enum class Kind : uint8_t {
        User = 0,
        Assistant = 1,
        Tool = 2,
        Error = 3,
        Notice = 4,
    };
    Kind        kind = Kind::Assistant;
    std::string call_id;
    std::string title;     // 工具名或角色标签
    std::string text;      // 主正文
    std::string reasoning; // 可选思考摘要
    std::string detail;    // 工具紧凑结果摘要
    bool        running = false;
    bool        ok = true;
    bool        reasoning_expanded = false;
    std::chrono::steady_clock::time_point started_at{};
    int64_t     elapsed_sec = 0;
};

struct PendingUiEvent {
    enum class Kind : uint8_t {
        TextDelta = 0,
        ReasoningDelta = 1,
        ToolStart = 2,
        ToolFinish = 3,
        Status = 4,
        Complete = 5,
        Error = 6,
        WorkerDone = 7,
        Usage = 8,
        CompactDone = 9,
    };
    Kind               kind = Kind::Status;
    std::string        call_id;
    std::string        tool_name;
    std::string        text;
    bool               ok = true;
    core::AiTokenUsage step_usage{};
    core::AiTokenUsage cumulative_usage{};
    int64_t            estimated_context_tokens = 0;
};

struct UiSyncTask {
    std::function<void()> fn;
    bool                  done = false;
    bool                  aborted = false;
    std::exception_ptr    exception;
};

/// Thread-safe marshaling channel shared between the UI thread and the
/// background agent worker thread. Intentionally does NOT own `std::thread`
/// so worker lambdas never hold a self-owning reference cycle.
struct AiWorkerChannel {
    std::thread::id                         ui_thread_id{};
    std::mutex                              ui_mtx;
    std::condition_variable                 ui_cv;
    bool                                    shutting_down = false;
    std::deque<std::shared_ptr<UiSyncTask>> sync_tasks;
    std::deque<PendingUiEvent>              events;
    std::atomic<bool>                       cancel{false};
    std::atomic<bool>                       worker_done{true};

    void abort_and_clear_pending() {
        cancel.store(true);
        {
            std::lock_guard<std::mutex> lk(ui_mtx);
            shutting_down = true;
            for (auto& t : sync_tasks) {
                if (t) {
                    t->aborted = true;
                    t->done = true;
                }
            }
            sync_tasks.clear();
            events.clear();
        }
        ui_cv.notify_all();
    }
};

} // namespace ai

/// Complete vertical state for the AI assistant subsystem. Owned opaquely by
/// `IdeApp` via `std::unique_ptr<AiSubsystem, AiSubsystemDeleter>` so
/// `ide_app.hpp` pulls in zero AI headers or widget/session fields.
struct AiSubsystem {
    std::unique_ptr<ai::IdeAiHost> host;

    // Dock slot handle (moved out of IdeApp::slot_ai)
    alg_widget slot = 0;
    bool       mounted = false;
    bool       settings_loaded = false;

    // Panel widget handles (mounted under easycore.ai_panel_root)
    alg_widget root = 0;
    alg_widget model_combo = 0;
    alg_widget btn_settings = 0;
    alg_widget btn_history = 0;
    alg_widget btn_undo = 0;
    alg_widget btn_new = 0;
    alg_widget feed_view = 0;
    alg_widget telemetry_lbl = 0;
    alg_widget btn_compact = 0;
    alg_widget img_chip_lbl = 0;
    alg_widget btn_clear_img = 0;
    alg_widget input_edit = 0;
    alg_widget btn_add_img = 0;
    alg_widget hint_lbl = 0;
    alg_widget btn_continue = 0;
    alg_widget btn_send = 0;

    std::vector<std::string> profile_combo_labels;
    std::vector<std::string> profile_combo_ids;
    bool                     model_combo_syncing = false;

    core::AiTokenUsage last_step_usage{};
    core::AiTokenUsage cumulative_usage{};
    int64_t            estimated_context_tokens = 0;
    bool               compacting = false;

    std::vector<core::AiImageAttachment> pending_images;

    bool        hit_max_turns = false;
    bool        has_styled = false;
    bool        styled_light = false;
    std::string active_session_id;

    // Scrollable chat transcript UI state (UI thread only)
    std::vector<ai::FeedEntry>               feed;
    std::string                              status_text;
    float                                    scroll_y = 0.0f;
    float                                    max_scroll_y = 0.0f;
    float                                    content_h = 0.0f;
    bool                                     auto_scroll = true;
    bool                                     dragging_sb = false;
    float                                    drag_sb_offset = 0.0f;
    alg_rect                                 sb_thumb_rect{};
    alg_rect                                 sb_track_rect{};
    std::vector<std::pair<alg_rect, size_t>> copy_hit_rects;
    std::vector<std::pair<alg_rect, size_t>> think_hit_rects;
    std::vector<std::pair<alg_rect, size_t>> group_hit_rects;
    std::unordered_set<size_t>               expanded_step_groups;
    int                                      hover_copy_idx = -1;
    int                                      copied_idx = -1;
    std::chrono::steady_clock::time_point    copied_at{};
    std::chrono::steady_clock::time_point    turn_started_at{};
    uint32_t                                 anim_tick = 0;
    size_t                                   skills_loaded_count = 0;
    uint32_t                                 preview_seq = 0;

    // Agent configuration, session, and external MCP manager
    core::IdeAiSettings  settings;
    core::AiAgentSession session;
    core::AiMcpManager   mcp_manager;
    bool                 running = false;

    // Background worker synchronization
    std::shared_ptr<ai::AiWorkerChannel> channel = std::make_shared<ai::AiWorkerChannel>();
    std::thread                          worker;
    alg_timer                            poll_timer = 0;

    ~AiSubsystem();
};

namespace ai {

// ---- Shared text / path / formatting helpers (implemented in ai_panel_ui.cpp) ----
std::string trim_copy(std::string_view sv);
std::string utf8_truncate_bytes(std::string_view sv, size_t max_bytes);
std::string strip_url_query_and_fragment(std::string_view url);
std::string format_compact_tokens(int64_t n);
std::string summarize_tool_result(std::string_view tool_name, bool ok, std::string_view result_json);
std::string resolve_ai_config_dir();
std::string resolve_ai_install_root();

// ---- Chat feed canvas (implemented in ai_chat_feed.cpp) ----
bool register_chat_feed_class(alg_engine engine);
void attach_chat_feed_host(alg_widget feed_view, IdeAiHost* host);

// ---- Panel UI, layout, history, and attachments (implemented in ai_panel_ui.cpp) ----
void mount_panel_ui(IdeAiHost& host);
void show_panel_ui(IdeAiHost& host, bool focus_input);
bool toggle_panel_ui(IdeAiHost& host);
void layout_panel_ui(IdeAiHost& host);
void refresh_panel_header(IdeAiHost& host);
void refresh_panel_theme(IdeAiHost& host);
void refresh_telemetry_ui(IdeAiHost& host);
void refresh_pending_images_ui(IdeAiHost& host);
void save_conversation_to_disk(const IdeAiHost& host, AiSubsystem& st);
bool load_conversation_from_disk(IdeAiHost& host, const std::string& session_id);
void restore_latest_project_session(IdeAiHost& host);
void show_history_popup(IdeAiHost& host);

// ---- Modal dialogs (implemented in ai_settings_dialog.cpp / ai_mcp_dialog.cpp) ----
std::unique_ptr<DialogSession> open_settings_dialog_ui(IdeAiHost& host, bool show);
void open_mcp_config_dialog_ui(IdeAiHost& host,
                               alg_window owner_win,
                               std::vector<core::IdeAiMcpServerConfig> initial_servers,
                               std::function<void(std::vector<core::IdeAiMcpServerConfig>)> on_accept);

// ---- Session execution, polling & IDE bridge (implemented in ai_panel_bridge.cpp) ----
std::unique_ptr<IdeAiHost> create_ide_app_ai_host(IdeApp& app);
void push_ui_event(const std::shared_ptr<AiWorkerChannel>& ch, PendingUiEvent ev);
void ensure_poll_timer(IdeAiHost& host, AiSubsystem& st);
void stop_poll_timer(IdeAiHost& host, AiSubsystem& st);
void reload_workspace_knowledge(const IdeAiHost& host, AiSubsystem& st);
bool start_turn(IdeAiHost& host, const std::string& prompt_utf8);
bool compact_history(IdeAiHost& host);
void stop_turn(IdeAiHost& host);
bool undo_last_turn(IdeAiHost& host);
void reset_conversation(IdeAiHost& host);
void reset_for_project_change(IdeAiHost& host);
void pump_ui(IdeAiHost& host);
void shutdown_subsystem(IdeAiHost& host);

} // namespace ai

} // namespace easycore_ide
