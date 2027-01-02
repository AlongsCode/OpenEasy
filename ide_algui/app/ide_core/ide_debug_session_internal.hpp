#pragma once

#include "ide_debug_session.hpp"
#include "ide_debug_link.hpp"
#include "edk/source_debug.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "ide_debug_values.hpp"

namespace easycore_ide::core::debug_detail {

namespace protocol = easyc::source_debug;
namespace wire = protocol::wire;
namespace values = protocol::values;

static_assert(static_cast<uint32_t>(DebugStepMode::Into) == wire::Into &&
              static_cast<uint32_t>(DebugStepMode::Over) == wire::Over &&
              static_cast<uint32_t>(DebugStepMode::Out) == wire::Out);

// 跨平台纯 C++20 语句步进规划数据结构
struct StepSource {
    uint32_t              id = 0;
    bool                  enter = true;
    std::vector<uint8_t>  code;
    std::vector<uint8_t>  regions;
    std::vector<uint32_t> mapped;
};

struct StepFrame {
    uint32_t handler = 0;
    uint32_t source = 0xFFFFFFFFu;
    uint64_t frame = 0;
};

struct StepTarget {
    uint32_t handler = 0;
    uint32_t source = 0;
};

struct StepPlanner {
    std::vector<StepSource> sources;
    std::vector<StepFrame>  frames;
    std::vector<StepTarget> targets;
    std::vector<StepTarget> blocked;
    bool                    valid = true;

    const StepSource* find(uint32_t id) const;
    uint32_t call_len(const StepSource& h, uint32_t at);
    uint32_t operand_len(const StepSource& h, uint32_t at);
    int region_len(const StepSource& h, uint32_t at);
    bool add_target(uint32_t handler, uint32_t source);
    bool reserved_key(const StepSource& h, uint32_t prefix, uint16_t& key);
    bool target_calls(const StepSource& h, uint32_t at, uint32_t depth);
    bool enter_call(const StepSource& h, uint32_t prefix, uint32_t depth = 0u);
    bool scan(uint32_t handler, uint32_t frame_idx, uint32_t offset);
    bool plan(uint32_t mode);
};

// .debug.bin 载荷数据结构（跨平台解析）
struct RawDebugPoint {
    uint32_t handler = 0;
    uint32_t source = 0;
    uint32_t code = 0;
    uint32_t marked = 0;
};

struct RawDebugHandler {
    uint32_t handler = 0;
    uint32_t start = 0;
    uint32_t size = 0;
};

struct RawDebugVariable {
    uint32_t handler = 0;
    uint32_t id = 0;
    uint32_t offset = 0;
    uint32_t width = 0;
    uint32_t group = 0; // 1=参数(x86栈), 2=局部(bp-off), 3=全局/程序集(varBase+off), 4=局部(bp+off), 5=间接参数(bp-off), 6=间接参数(bp+off)
};

struct ParsedDebugPayload {
    bool                          llvm_debug_map = false;
    bool                          runtime_reports_image = false;
    std::vector<RawDebugHandler>  handlers;
    std::vector<RawDebugPoint>    points;
    std::vector<RawDebugVariable> variables;
    std::vector<wire::DebugField> fields;
    std::vector<uint8_t>          legacy_bytes;

    bool load_file(const std::string& path_utf8, std::string& out_error);
};

struct VarDeclInfo {
    std::string name;
    uint32_t    type_id = 0;
    uint32_t    flags = 0;
    uint32_t    owner_id = 0;
    uint32_t    group = 0; // 1=参数, 2=局部, 3=程序集, 4=全局
    bool        is_array = false;
};

// 工程符号只来自这次编译的源码快照，调试后端只提供语句与变量 ID。
struct SourceIndex {
    eobjparse::text::Charset target_charset = eobjparse::text::Charset::Gbk;
    std::unordered_map<uint32_t, VarDeclInfo> declarations;
    std::unordered_map<uint32_t, std::string> type_names;
    std::unordered_map<uint32_t, std::string> member_names;
    std::unordered_map<uint32_t, uint32_t>    asm_by_handler;
    std::unordered_map<uint32_t, std::string> handler_names;
    std::unordered_map<uint32_t, std::string> asm_names;
    std::unordered_map<uint32_t, std::vector<HandlerStatementRow>> stmt_rows_by_handler;

    void load(const eobjparse::Project& proj);
    std::vector<DebugThread> build_ui_threads(std::span<const wire::Thread> threads) const;
    std::vector<DebugStackFrame> build_ui_frames(std::span<const StepFrame> stack) const;
};

std::string quote_text_preview(std::string_view text);
void format_scalar(DebugVariableSnapshot& snap);

// Target pointers never reach this layer. Resolve both adapters' preorder rows
// against the project snapshot, then format and sort whole subtrees by scope.
std::vector<DebugVariableSnapshot> describe_rows(const SourceIndex& index, uint32_t handler,
                                                 const std::vector<values::Row>& rows,
                                                 uint32_t pointer_width);

struct BreakpointCondKey {
    uint32_t handler_id = 0;
    uint32_t stmt_offset = 0;
    bool operator==(const BreakpointCondKey& o) const noexcept {
        return handler_id == o.handler_id && stmt_offset == o.stmt_offset;
    }
};

struct BreakpointCondKeyHash {
    size_t operator()(const BreakpointCondKey& k) const noexcept {
        return std::hash<uint64_t>{}((static_cast<uint64_t>(k.handler_id) << 32u) | k.stmt_offset);
    }
};

struct BreakpointConditionState {
    std::string expr_utf8;
    int32_t     skip_count = 0;
    int32_t     hit_count = 0;
};

#ifdef _WIN32

#if defined(_WIN64)
inline constexpr DWORD kStatusWx86SingleStep = 0x4000001Eu;
inline constexpr DWORD kStatusWx86Breakpoint = 0x4000001Fu;
#endif

struct TargetCtx {
    uint64_t ip = 0;
    uint64_t sp = 0;
    uint64_t bp = 0;
    uint64_t ax = 0;
    uint32_t flags = 0;
};

bool read_target_ctx(HANDLE thread, bool target_is_64, bool full, TargetCtx& out);
bool write_target_control(HANDLE thread, bool target_is_64, uint64_t new_ip, uint32_t new_flags);
BOOL continue_debug_event_safe(DWORD pid, DWORD tid, DWORD status);
void close_handle_safe(HANDLE& h);
const char* win32_exception_name(DWORD code);
std::wstring utf8_to_wide_win(std::string_view s);
std::string wide_to_utf8_win(std::wstring_view ws);
bool make_debug_environment(const std::string& source_utf8, std::wstring& block);
void set_env_block_var(std::wstring& block, std::wstring_view key, std::wstring_view value);
std::string decode_target_bytes(std::string_view raw, eobjparse::text::Charset cs);

struct LiveBreakpoint {
    uint64_t at = 0;
    uint8_t  original = 0;
    bool     armed = false;
    bool     persistent = false;
    bool     temporary = false;
};

struct LiveDebugEngine {
    ParsedDebugPayload          payload;
    StepPlanner                 planner;
    std::vector<LiveBreakpoint> breaks;
    struct HeldThread {
        DWORD tid;
        HANDLE handle;
        std::vector<StepFrame> frames;
    };
    std::vector<HeldThread> held_threads;
    bool                        target_is_wow64 = false;
    bool                        target_is_64 = false;
    uint64_t                    entry = 0;
    uint32_t                    stage = 0;
    uint64_t                    code_base = 0;
    uint64_t                    text_pool = 0;
    uint64_t                    thread_table = 0;
    uint64_t                    variable_base = 0;
    uint64_t                    pending = 0;
    DWORD                       pending_thread = 0;
    uint32_t                    step_mode = 0;
    uint64_t                    step_frame = 0;
    DWORD                       step_thread = 0;

    LiveDebugEngine() = default;
    ~LiveDebugEngine();

    uint32_t ptr_size() const noexcept { return target_is_64 ? 8u : 4u; }

    void release_threads();
    bool hold_other_threads(DWORD pid, DWORD active_tid);
    static bool write_mem(HANDLE process, uint64_t at, const void* data, size_t size);
    static bool read_mem(HANDLE process, uint64_t at, void* out, size_t size);
    int find_point(uint32_t handler, uint32_t source) const;
    bool bind(HANDLE process, uint32_t handler, uint32_t source, bool enabled);
    std::vector<StepFrame> walk_stack(HANDLE process, DWORD tid, const TargetCtx& ctx, uint64_t ip) const;
    std::vector<StepFrame> source_stack(HANDLE process, uint64_t head, uint64_t slot) const;
    std::vector<wire::Thread> inspect_threads(HANDLE process);
    std::span<const StepFrame> thread_stack(uint32_t tid) const;
    bool clear_temporary(HANDLE process);
    bool plan_step(HANDLE process, DWORD tid, uint32_t mode);
    int handle_hit(HANDLE process, HANDLE thread, DWORD pid, DWORD tid, uint64_t address,
                   DWORD norm_code, RawDebugPoint& out_point, bool& out_is_temp_only);
};

#endif // _WIN32

} // namespace easycore_ide::core::debug_detail

namespace easycore_ide::core {

struct IdeDebugSession::Impl {
    struct BindCmd {
        uint32_t handler = 0;
        uint32_t source = 0;
        bool     enabled = false;
    };

    mutable std::mutex       mu;
    std::condition_variable  cv;
    std::deque<DebugEvent>   events;
    std::vector<BindCmd>     pending_binds;
    uint64_t revision = 0;
    uint32_t selected = 0; // 仅用于变量检查，单步和条件断点始终使用真实栈顶。
    bool can_replace_text = false;
    debug_detail::values::Request pending_edit;
    bool editing = false;
    std::unordered_map<debug_detail::BreakpointCondKey,
                       debug_detail::BreakpointConditionState,
                       debug_detail::BreakpointCondKeyHash> conditions;

    std::vector<debug_detail::RawDebugPoint> points_snapshot;
    DebugEvent latest_stack; // 同一暂停点的线程列表固定，调用栈随查看线程改变。
    std::vector<DebugVariableSnapshot> latest_variables;
    std::string                        stage_dir_to_cleanup;

    std::atomic<bool>     active{false};
    std::atomic<bool>     paused{false};
    std::atomic<bool>     can_step{false};
    std::atomic<uint32_t> pid{0};
    std::atomic<uint32_t> exit_code{0};
    std::atomic<uint32_t> cur_handler{0};
    std::atomic<uint32_t> cur_source{0};
    std::atomic<uint32_t> pending_step_mode{0};
    std::atomic<uint64_t> pause_seq{0};
    std::atomic<uint64_t> resume_after_seq{0};
    std::atomic<bool>     stopping_link{false};
    std::atomic<bool>     stop_requested{false};
    std::atomic<bool>     target_exited{false};
    size_t                pending_program_outputs = 0;
    std::thread           link_thread;

#ifdef _WIN32
    HANDLE thread_handle = nullptr;
    HANDLE stop_event    = nullptr;
    HANDLE ready_event   = nullptr;
    HANDLE resume_event  = nullptr;
    DWORD  start_error   = 0;

    struct WorkerRequest : debug_detail::SourceIndex {
        Impl*                         self = nullptr;
        std::wstring                  executable;
        std::wstring                  working_dir;
        std::wstring                  environment;
        std::vector<std::wstring>     args;
        bool                          new_console = false;
        debug_detail::LiveDebugEngine engine;
        debug_detail::values::Tree    tree;
        std::vector<debug_detail::values::Slot> slots;
    };
#endif

    // 会话生命周期 / 状态机 / 事件队列 / 断点（ide_debug_session.cpp）
    void push_event(DebugEvent ev);
    void post_output(const std::string& text, bool is_err = false, bool rt_err = false);
    void post_program_output(const std::string& text);
    void post_program_output_backpressured(std::string text);
    DebugEvent state_event(bool finished = false) const;
    void post_state(bool finished = false);
    DebugEvent location_event(uint32_t handler, uint32_t source);
    void post_locate(uint32_t handler, uint32_t source);
    void cleanup_stage_dir();
    uint32_t resolve_point(uint32_t handler_id, uint32_t stmt_offset) const;
    void prepare(const DebugStartOptions& opts, std::vector<debug_detail::RawDebugPoint> points, bool local);
    void activate();
    void publish_pause(bool source_hit, uint32_t handler, uint32_t source,
                       uint32_t tid, std::vector<DebugThread> threads,
                       std::vector<DebugStackFrame> frames, std::vector<DebugVariableSnapshot> vars);
    void finish();
    bool should_auto_continue_condition(uint32_t handler, uint32_t source,
                                        const std::vector<DebugVariableSnapshot>& vars);
    bool queue_resume(uint32_t mode);

    // 线程 / 调用栈 / 变量检查与修改（ide_debug_eval.cpp）
    bool can_inspect(std::string& error) const;
    bool request_edit(const DebugVariableSnapshot& target, uint32_t op,
                      std::string_view input, std::string& error);
    debug_detail::values::Request take_edit();
    void publish_variables(uint32_t frame, std::vector<DebugVariableSnapshot> vars,
                           bool success, const char* error = nullptr,
                           uint32_t tid = 0, std::vector<DebugStackFrame> frames = {});
#ifdef _WIN32
    std::vector<DebugVariableSnapshot> read_live_variables(HANDLE process, WorkerRequest& r,
                                                           std::span<const debug_detail::StepFrame> frames,
                                                           uint32_t frame = 0) const;
#endif

    // 本地 Win32 / 远端 WSL & ADB 启动与传输循环（ide_debug_transport.cpp）
    bool start_local(const DebugStartOptions& opts, std::string& out_error);
    bool start_remote(const DebugStartOptions& opts, const eobjparse::Project& project,
                      uint16_t& port, std::string& token, std::string& out_error);
    bool stop_session();
    bool signal_resume();
    void remote_worker(detail::DebugLink& link, const debug_detail::SourceIndex& index,
                       bool break_at_entry, bool linux_target);
#ifdef _WIN32
    void apply_pending_binds(WorkerRequest& r, HANDLE process);
    static DWORD WINAPI worker_proc(void* param);
    void release_handles();
#endif
};

} // namespace easycore_ide::core
