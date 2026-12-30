#pragma once

#include "eobjparse/project.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::core {

enum class DebugStepMode : uint32_t {
    Into = 1u, // 单步跟踪进入 (Shift+F8)
    Over = 2u, // 单步跟踪步过 (F8)
    Out  = 3u, // 跟踪返回 (Ctrl+Shift+F8)
};

struct DebugBreakpointSpec {
    uint32_t    handler_id = 0;
    uint32_t    stmt_offset = 0;
    std::string condition_utf8;
    int32_t     skip_count = 0;
};

struct DebugThread {
    uint32_t tid = 0;
    uint32_t frames = 0; // 0 表示尚未停在可查看的源码位置
    std::string handler_name;
};

struct DebugStackFrame {
    uint32_t    handler_id = 0;
    uint32_t    stmt_offset = 0xFFFFFFFFu;
    uint64_t    frame_ebp = 0;
    std::string handler_name;
    std::string assembly_name;
    int32_t     stmt_index = -1; // 在 handler 可见语句表中的 0-based 下标（-1 表示未知）
};

struct DebugVariableSnapshot {
    uint32_t    handler_id = 0;
    uint32_t    var_id = 0;
    uint32_t    group = 0; // 1=参数, 2=局部变量, 3=程序集变量, 4=全局变量
    uint32_t    type_id = 0;
    uint32_t    offset = 0;
    uint32_t    width = 4;
    bool        is_array = false;
    bool        is_static = false;
    bool        readable = false;
    uint32_t    raw_lo = 0;
    uint32_t    raw_hi = 0;
    std::string name; // 完整监视路径
    std::string display_name;
    uint32_t    depth = 0;
    uint32_t    node = 0;
    uint64_t    revision = 0;
    bool        expandable = false;
    bool        expanded = false;
    bool        editable = false;
    std::string type_name;
    std::string value_text; // 供面板显示（文本型含引号）
    std::string text_value; // 文本型原始 UTF-8 内容（供表达式求值与拼接）
};

struct DebugExprResult {
    bool        ok = false;
    bool        is_truthy = false;
    std::string type_name;
    std::string value_text;
    std::string error;
};

struct DebugEvent {
    enum class Kind : uint8_t {
        Output = 0,        // 调试器自身状态/异常日志
        ProgramOutput = 1, // 被调试程序 OutputDebugString 输出
        State = 2,         // 会话运行/暂停/结束状态变更
        Locate = 3,        // 源码执行位置变更（handler_id==0 表示清除黄箭头）
        Stack = 4,         // 当前暂停帧的调用栈快照
        Variables = 5,     // 当前暂停帧的变量快照
    };

    Kind        kind = Kind::Output;
    std::string text;
    bool        is_error = false;
    bool        runtime_error = false;
    bool        active = false;
    bool        paused = false;
    bool        can_step = false;
    bool        finished = false;
    uint32_t    exit_code = 0;
    uint32_t    handler_id = 0;
    uint32_t    stmt_offset = 0;
    uint32_t    frame_index = 0; // Variables 对应所选线程的调用层
    uint32_t    stopped_tid = 0;
    uint32_t    selected_tid = 0;
    std::vector<DebugThread>           threads;
    std::vector<DebugStackFrame>       frames;
    std::vector<DebugVariableSnapshot> variables;
};

struct DebugStartOptions {
    std::string source_path_utf8;  // 已保存工程的原文件，未保存时为空
    std::string snapshot_path_utf8;
    std::string executable_utf8;
    std::string working_dir_utf8;
    std::string payload_path_utf8;
    std::string stage_dir_to_cleanup;
    std::vector<DebugBreakpointSpec> initial_breakpoints;
    bool        break_at_entry = false;
    bool        new_console = false;
    bool        linux_target = false;
    std::vector<std::string> args_utf8; // 工程「调试参数行」拆分后的命令行参数（不含 argv[0]）
};

// 子程序可见语句行条目（与 ALGUI_CLASS_CODE_EDITOR 非空语句体行严格 1:1 对应）
struct HandlerStatementRow {
    uint32_t offset = 0;
    uint8_t  tag = 0;
    bool     executable = false; // 非注释/非空文本语句
};

// 从 Handler 二进制语句流提取与代码编辑器非空语句体行 1:1 对应的语句偏移序列
std::vector<HandlerStatementRow> collect_handler_statement_rows(
    const eobjparse::sections::Handler& h,
    eobjparse::text::Charset charset);

// 格式化基础数据类型中文名称（跨平台）
std::string format_debug_type_name(uint32_t type_id);

// 跨平台纯 C++20 调试表达式求值器（支持算术/比较/逻辑 且/或/取反/And/Or/Not、文本拼接、变量解析）
DebugExprResult evaluate_debug_expression(
    std::string_view expr_utf8,
    const std::vector<DebugVariableSnapshot>& variables,
    uint32_t active_handler_id = 0);

// Windows 本地进程与远端协作调试共享源码定位、断点、快照和事件。
class IdeDebugSession {
public:
    IdeDebugSession();
    ~IdeDebugSession();

    IdeDebugSession(const IdeDebugSession&) = delete;
    IdeDebugSession& operator=(const IdeDebugSession&) = delete;

    bool start(const DebugStartOptions& opts, std::string& out_error);
    // Linux 目标由 IDE 连接，Android 通过 ADB 反向转发接入。
    bool start_remote(const DebugStartOptions& opts, const eobjparse::Project& project,
                      uint16_t& port, std::string& token, std::string& out_error);
    bool stop();
    bool resume();
    bool step(DebugStepMode mode);

    // 请求只针对当前暂停快照，完成后发出 Variables 事件。
    // 查看调用者不改变实际执行位置。帧序号从 0 开始，切换后旧快照失效。
    // 切换线程只改变查看范围。单步和写入始终属于命中断点的线程。
    bool select_thread(uint32_t tid, std::string& error);
    uint32_t stopped_thread() const noexcept;
    uint32_t selected_thread() const noexcept;
    bool select_frame(uint32_t index, std::string& error);
    uint32_t selected_frame() const noexcept;
    uint32_t selected_handler() const noexcept;
    bool expand_variable(const DebugVariableSnapshot& var, bool expanded, std::string& error);
    bool set_variable(const DebugVariableSnapshot& var, std::string_view value, std::string& error);

    bool bind_breakpoint(uint32_t handler_id, uint32_t stmt_offset, bool enabled);
    void set_breakpoint_condition(uint32_t handler_id, uint32_t stmt_offset,
                                  const std::string& expr_utf8, int32_t skip_count);
    void remove_breakpoint_condition(uint32_t handler_id, uint32_t stmt_offset);
    void clear_breakpoint_conditions();

    uint32_t resolve_source_point(uint32_t handler_id, uint32_t stmt_offset) const;

    bool     is_active() const noexcept;
    bool     is_paused() const noexcept;
    bool     can_step() const noexcept;
    uint32_t process_id() const noexcept;
    uint32_t exit_code() const noexcept;
    uint32_t current_handler() const noexcept;
    uint32_t current_source() const noexcept;

    std::vector<DebugThread>           latest_threads() const;
    std::vector<DebugStackFrame>       latest_frames() const;
    std::vector<DebugVariableSnapshot> latest_variables() const;

    // 非阻塞取出待处理 UI 事件（供 UI 定时器/Tick 消费，对高频程序输出做分帧限流）
    size_t poll_events(std::vector<DebugEvent>& out_events);
    bool   has_pending_events() const noexcept;

    // 同步等待辅助
    bool wait_for_paused(uint32_t timeout_ms);
    bool wait_for_exit(uint32_t timeout_ms);

    // 调试表达式求值（直接基于当前暂停帧快照）
    DebugExprResult evaluate(std::string_view expr_utf8) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace easycore_ide::core
