#include "ide_debug_session_internal.hpp"
#include "ide_project_store.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace easycore_ide::core {

// 1. IdeDebugSession::Impl 生命周期 / 状态机 / 事件队列 / 断点实现

void IdeDebugSession::Impl::push_event(DebugEvent ev) {
    {
        std::lock_guard<std::mutex> lk(mu);
        if (ev.kind == DebugEvent::Kind::ProgramOutput) ++pending_program_outputs;
        events.push_back(std::move(ev));
    }
    cv.notify_all();
}

void IdeDebugSession::Impl::post_output(const std::string& text, bool is_err, bool rt_err) {
    DebugEvent ev;
    ev.kind = DebugEvent::Kind::Output;
    ev.text = text;
    ev.is_error = is_err;
    ev.runtime_error = rt_err;
    push_event(std::move(ev));
}

void IdeDebugSession::Impl::post_program_output(const std::string& text) {
    DebugEvent ev;
    ev.kind = DebugEvent::Kind::ProgramOutput;
    ev.text = text;
    push_event(std::move(ev));
}

// stderr 管道读取线程专用：待 UI 消费的程序输出积压过多时暂停读管道，
// 利用 OS 管道缓冲自然形成背压，避免死循环刷屏拖死 IDE 界面。
void IdeDebugSession::Impl::post_program_output_backpressured(std::string text) {
    constexpr size_t kMaxPendingProgramOutputs = 2048u;
    {
        std::unique_lock<std::mutex> lk(mu);
        cv.wait(lk, [&] {
            return pending_program_outputs < kMaxPendingProgramOutputs ||
                   stop_requested.load() || target_exited.load() || !active.load();
        });
        if (stop_requested.load()) return;
        DebugEvent ev;
        ev.kind = DebugEvent::Kind::ProgramOutput;
        ev.text = std::move(text);
        events.push_back(std::move(ev));
        ++pending_program_outputs;
    }
    cv.notify_all();
}

DebugEvent IdeDebugSession::Impl::state_event(bool finished) const {
    DebugEvent ev;
    ev.kind = DebugEvent::Kind::State;
    ev.active = active.load();
    ev.paused = paused.load();
    ev.can_step = can_step.load();
    ev.finished = finished;
    ev.exit_code = exit_code.load();
    return ev;
}

void IdeDebugSession::Impl::post_state(bool finished) { push_event(state_event(finished)); }

DebugEvent IdeDebugSession::Impl::location_event(uint32_t handler, uint32_t source) {
    cur_handler.store(handler);
    cur_source.store(source);
    DebugEvent ev;
    ev.kind = DebugEvent::Kind::Locate;
    ev.handler_id = handler;
    ev.stmt_offset = source;
    return ev;
}

void IdeDebugSession::Impl::post_locate(uint32_t handler, uint32_t source) {
    push_event(location_event(handler, source));
}

void IdeDebugSession::Impl::cleanup_stage_dir() {
    std::string dir;
    {
        std::lock_guard<std::mutex> lk(mu);
        dir.swap(stage_dir_to_cleanup);
    }
    if (dir.empty()) return;
    std::error_code ec;
    std::filesystem::remove_all(utf8_to_fs_path(dir), ec);
}

uint32_t IdeDebugSession::Impl::resolve_point(uint32_t handler_id, uint32_t stmt_offset) const {
    uint32_t best = 0xFFFFFFFFu;
    for (const auto& pt : points_snapshot) {
        if (pt.handler == handler_id && pt.source >= stmt_offset &&
            (best == 0xFFFFFFFFu || pt.source < best)) {
            best = pt.source;
        }
    }
    return best;
}

void IdeDebugSession::Impl::prepare(const DebugStartOptions& opts,
                                    std::vector<debug_detail::RawDebugPoint> points,
                                    bool local) {
    std::lock_guard<std::mutex> lk(mu);
    events.clear();
    pending_program_outputs = 0;
    selected = 0;
    editing = false;
    pending_edit = {};
    can_replace_text = !local; // 协作调试由目标线程分配，Win32 需等载体报告缓冲区。
    pending_binds.clear();
    conditions.clear();
    latest_stack = {};
    latest_variables.clear();
    points_snapshot = std::move(points);
    if (local) stage_dir_to_cleanup = opts.stage_dir_to_cleanup;

    for (const auto& bp : opts.initial_breakpoints) {
        const uint32_t mapped = resolve_point(bp.handler_id, bp.stmt_offset);
        if (mapped == 0xFFFFFFFFu) continue;
        pending_binds.push_back({bp.handler_id, mapped, true});
        if (!bp.condition_utf8.empty() || bp.skip_count > 0) {
            conditions[{bp.handler_id, mapped}] = {bp.condition_utf8, bp.skip_count, 0};
        }
    }
    if (local && opts.break_at_entry && !points_snapshot.empty()) {
        pending_binds.push_back({points_snapshot[0].handler,
                                 points_snapshot[0].source, true});
    }
}

void IdeDebugSession::Impl::activate() {
    pid.store(0u);
    exit_code.store(0u);
    paused.store(false);
    can_step.store(false);
    cur_handler.store(0u);
    cur_source.store(0u);
    pending_step_mode.store(0u);
    pause_seq.store(0u);
    resume_after_seq.store(0u);
    stop_requested.store(false);
    target_exited.store(false);
    active.store(true);
}

// 一次提交定位、栈和变量，避免 UI 在两次定时轮询间读到不一致的暂停帧。
void IdeDebugSession::Impl::publish_pause(bool source_hit, uint32_t handler, uint32_t source,
                                          uint32_t tid, std::vector<DebugThread> threads,
                                          std::vector<DebugStackFrame> frames,
                                          std::vector<DebugVariableSnapshot> vars) {
    {
        std::lock_guard lk(mu);
        latest_stack.kind = DebugEvent::Kind::Stack;
        latest_stack.stopped_tid = latest_stack.selected_tid = tid;
        latest_stack.threads = std::move(threads);
        latest_stack.frames = std::move(frames);
        selected = 0;
        ++revision;
        for (auto& v : vars) v.revision = revision;
        latest_variables = vars;
        pending_step_mode.store(0u);
        can_step.store(source_hit);
        paused.store(true);
        events.push_back(state_event());
        events.push_back(latest_stack);
        if (source_hit) {
            DebugEvent values;
            values.kind = DebugEvent::Kind::Variables;
            values.variables = std::move(vars);
            events.push_back(std::move(values));
            events.push_back(location_event(handler, source));
        }
        ++pause_seq;
    }
    cv.notify_all();
}

void IdeDebugSession::Impl::finish() {
    {
        std::lock_guard lk(mu);
        selected = 0;
        latest_stack = {};
        latest_variables.clear();
        paused.store(false);
        can_step.store(false);
        active.store(false);
        events.push_back(location_event(0u, 0u));
        events.push_back(state_event(true));
    }
    cv.notify_all();
}

bool IdeDebugSession::Impl::should_auto_continue_condition(
    uint32_t handler, uint32_t source,
    const std::vector<DebugVariableSnapshot>& vars) {
    std::string expr;
    int32_t skip = 0;
    int32_t hits = 0;
    {
        std::lock_guard<std::mutex> lk(mu);
        auto it = conditions.find({handler, source});
        if (it == conditions.end()) return false;
        it->second.hit_count += 1;
        hits = it->second.hit_count;
        skip = it->second.skip_count;
        expr = it->second.expr_utf8;
    }
    if (skip > 0 && hits <= skip) return true;
    if (!expr.empty()) {
        const DebugExprResult r = evaluate_debug_expression(expr, vars, handler);
        if (r.ok && !r.is_truthy) return true;
    }
    return false;
}

bool IdeDebugSession::Impl::queue_resume(uint32_t mode) {
    std::lock_guard lock(mu);
    if (!active || !paused || editing || (mode && !can_step) || pause_seq.load() == resume_after_seq.load())
        return false;
    pending_step_mode.store(mode);
    resume_after_seq.store(pause_seq.load());
    return true;
}

// 2. IdeDebugSession 公开接口实现

IdeDebugSession::IdeDebugSession() : impl_(std::make_unique<Impl>()) {}

IdeDebugSession::~IdeDebugSession() {
    (void)stop();
}

bool IdeDebugSession::start(const DebugStartOptions& opts, std::string& out_error) {
    return impl_->start_local(opts, out_error);
}

bool IdeDebugSession::start_remote(const DebugStartOptions& opts, const eobjparse::Project& project,
                                   uint16_t& port, std::string& token, std::string& out_error) {
    return impl_->start_remote(opts, project, port, token, out_error);
}

bool IdeDebugSession::stop() {
    return impl_->stop_session();
}

bool IdeDebugSession::select_thread(uint32_t tid, std::string& error) {
    std::lock_guard lock(impl_->mu);
    if (!impl_->can_inspect(error)) return false;
    const auto& threads = impl_->latest_stack.threads;
    const auto it = std::ranges::find(threads, tid, &DebugThread::tid);
    if (it == threads.end() || !it->frames) {
        error = "该线程没有停在可查看的源码位置。";
        return false;
    }
    impl_->pending_edit = {debug_detail::wire::SelectThread, tid, {}};
    impl_->editing = true;
    return true;
}

uint32_t IdeDebugSession::stopped_thread() const noexcept {
    std::lock_guard lock(impl_->mu);
    return impl_->paused ? impl_->latest_stack.stopped_tid : 0u;
}

uint32_t IdeDebugSession::selected_thread() const noexcept {
    std::lock_guard lock(impl_->mu);
    return impl_->paused ? impl_->latest_stack.selected_tid : 0u;
}

bool IdeDebugSession::select_frame(uint32_t index, std::string& error) {
    std::lock_guard lock(impl_->mu);
    if (!impl_->can_inspect(error)) return false;
    if (index >= impl_->latest_stack.frames.size() || !impl_->latest_stack.frames[index].handler_id) {
        error = "此调用层没有可用的源码信息。";
        return false;
    }
    impl_->pending_edit = {debug_detail::wire::SelectFrame, index, {}};
    impl_->editing = true;
    return true;
}

uint32_t IdeDebugSession::selected_frame() const noexcept {
    std::lock_guard lock(impl_->mu);
    return impl_->paused ? impl_->selected : 0u;
}

uint32_t IdeDebugSession::selected_handler() const noexcept {
    std::lock_guard lock(impl_->mu);
    return impl_->paused && impl_->selected < impl_->latest_stack.frames.size()
        ? impl_->latest_stack.frames[impl_->selected].handler_id : 0u;
}

bool IdeDebugSession::expand_variable(const DebugVariableSnapshot& var, bool expanded, std::string& error) {
    return impl_->request_edit(var, expanded ? debug_detail::wire::Expand : debug_detail::wire::Collapse, {}, error);
}

bool IdeDebugSession::set_variable(const DebugVariableSnapshot& var, std::string_view value, std::string& error) {
    return impl_->request_edit(var, debug_detail::wire::Assign, value, error);
}

bool IdeDebugSession::resume() {
    if (!impl_->queue_resume(0)) return false;
    return impl_->signal_resume();
}

bool IdeDebugSession::step(DebugStepMode mode) {
    if (!impl_->queue_resume(static_cast<uint32_t>(mode))) return false;
    return impl_->signal_resume();
}

bool IdeDebugSession::bind_breakpoint(uint32_t handler_id, uint32_t stmt_offset, bool enabled) {
    if (!impl_->active.load()) return false;
    const uint32_t mapped = resolve_source_point(handler_id, stmt_offset);
    if (mapped == 0xFFFFFFFFu) return false;
    std::lock_guard<std::mutex> lk(impl_->mu);
    impl_->pending_binds.push_back({handler_id, mapped, enabled});
    return true;
}

void IdeDebugSession::set_breakpoint_condition(uint32_t handler_id, uint32_t stmt_offset,
                                               const std::string& expr_utf8, int32_t skip_count) {
    const uint32_t mapped = resolve_source_point(handler_id, stmt_offset);
    const uint32_t target_src = (mapped != 0xFFFFFFFFu) ? mapped : stmt_offset;
    std::lock_guard<std::mutex> lk(impl_->mu);
    if (expr_utf8.empty() && skip_count <= 0) {
        impl_->conditions.erase({handler_id, target_src});
    } else {
        impl_->conditions[{handler_id, target_src}] = {expr_utf8, std::max<int32_t>(0, skip_count), 0};
    }
}

void IdeDebugSession::remove_breakpoint_condition(uint32_t handler_id, uint32_t stmt_offset) {
    const uint32_t mapped = resolve_source_point(handler_id, stmt_offset);
    std::lock_guard<std::mutex> lk(impl_->mu);
    impl_->conditions.erase({handler_id, stmt_offset});
    if (mapped != 0xFFFFFFFFu) impl_->conditions.erase({handler_id, mapped});
}

void IdeDebugSession::clear_breakpoint_conditions() {
    std::lock_guard<std::mutex> lk(impl_->mu);
    impl_->conditions.clear();
}

uint32_t IdeDebugSession::resolve_source_point(uint32_t handler_id, uint32_t stmt_offset) const {
    std::lock_guard<std::mutex> lk(impl_->mu);
    return impl_->resolve_point(handler_id, stmt_offset);
}

bool IdeDebugSession::is_active() const noexcept { return impl_->active.load(); }
bool IdeDebugSession::is_paused() const noexcept { return impl_->active.load() && impl_->paused.load(); }
bool IdeDebugSession::can_step() const noexcept { return impl_->active.load() && impl_->paused.load() && impl_->can_step.load(); }
uint32_t IdeDebugSession::process_id() const noexcept { return impl_->pid.load(); }
uint32_t IdeDebugSession::exit_code() const noexcept { return impl_->exit_code.load(); }
uint32_t IdeDebugSession::current_handler() const noexcept { return impl_->cur_handler.load(); }
uint32_t IdeDebugSession::current_source() const noexcept { return impl_->cur_source.load(); }

std::vector<DebugThread> IdeDebugSession::latest_threads() const {
    std::lock_guard lock(impl_->mu);
    return impl_->paused ? impl_->latest_stack.threads : std::vector<DebugThread>{};
}

std::vector<DebugStackFrame> IdeDebugSession::latest_frames() const {
    std::lock_guard<std::mutex> lk(impl_->mu);
    return impl_->latest_stack.frames;
}

std::vector<DebugVariableSnapshot> IdeDebugSession::latest_variables() const {
    std::lock_guard<std::mutex> lk(impl_->mu);
    return impl_->latest_variables;
}

size_t IdeDebugSession::poll_events(std::vector<DebugEvent>& out_events) {
    constexpr size_t kMaxProgramOutputsPerPoll = 512u;
    size_t popped = 0;
    size_t prog_popped = 0;
    {
        std::lock_guard<std::mutex> lk(impl_->mu);
        while (!impl_->events.empty()) {
            const bool is_prog = (impl_->events.front().kind == DebugEvent::Kind::ProgramOutput);
            if (is_prog && prog_popped >= kMaxProgramOutputsPerPoll) break;
            if (is_prog) {
                ++prog_popped;
                if (impl_->pending_program_outputs > 0) --impl_->pending_program_outputs;
            }
            out_events.push_back(std::move(impl_->events.front()));
            impl_->events.pop_front();
            ++popped;
        }
    }
    if (prog_popped > 0) impl_->cv.notify_all();
    return popped;
}

bool IdeDebugSession::has_pending_events() const noexcept {
    std::lock_guard<std::mutex> lk(impl_->mu);
    return !impl_->events.empty();
}

bool IdeDebugSession::wait_for_paused(uint32_t timeout_ms) {
    std::unique_lock<std::mutex> lk(impl_->mu);
    const auto ready = [&] {
        return (impl_->paused.load() && impl_->pause_seq.load() > impl_->resume_after_seq.load()) ||
               !impl_->active.load();
    };
    return impl_->cv.wait_for(lk, std::chrono::milliseconds(timeout_ms), ready) &&
           impl_->paused.load() && impl_->pause_seq.load() > impl_->resume_after_seq.load();
}

bool IdeDebugSession::wait_for_exit(uint32_t timeout_ms) {
    std::unique_lock<std::mutex> lk(impl_->mu);
    return impl_->cv.wait_for(lk, std::chrono::milliseconds(timeout_ms), [&] {
        return !impl_->active.load();
    });
}

DebugExprResult IdeDebugSession::evaluate(std::string_view expr_utf8) const {
    if (!is_paused()) {
        DebugExprResult r;
        r.error = "当前未暂停在调试位置";
        return r;
    }
    const auto vars = latest_variables();
    return evaluate_debug_expression(expr_utf8, vars, vars.empty() ? 0u : vars.front().handler_id);
}

} // namespace easycore_ide::core
