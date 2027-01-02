#include "ide_debug_session_internal.hpp"
#include "ide_project_store.hpp"

#include "eobjparse/text.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace easycore_ide::core {

// IdeDebugSession::Impl 远端（WSL / Linux / ADB）与本地 Win32 传输与进程调试循环

void IdeDebugSession::Impl::remote_worker(detail::DebugLink& link, const debug_detail::SourceIndex& index,
                                          bool break_at_entry, bool linux_target) {
    namespace wire = debug_detail::wire;
    using debug_detail::StepFrame;
    uint32_t device_pid = 0;
    if (!link.authenticate(device_pid)) {
        if (!stopping_link) post_output(linux_target
            ? "无法连接 Linux 调试进程，请检查目标运行环境。Windows 需要 WSL 及 localhost 转发。"
            : "设备源码调试握手失败。", true);
        return;
    }
    // 设备 PID 不能交给本机进程采样器。
    post_output(std::string(linux_target ? "已连接 Linux 源码调试器，进程 " : "已连接设备源码调试器，进程 ") + std::to_string(device_pid));
    std::vector<wire::Command> commands;
    detail::RemoteStop stop;
    uint32_t next = break_at_entry ? wire::Into : wire::Resume;
    bool run = true, awaiting_edit = false;
    // 生成的入口适配函数在设备栈中有位置，但在源码调用栈中不可见。
    std::vector<uint32_t> visible;
    std::vector<wire::Frame> paused_stack;
    std::vector<wire::Thread> paused_threads;
    uint32_t stopped_tid = 0, selected_tid = 0, requested_tid = 0;
    uint32_t frame_index = 0, requested = 0;
    auto read_stack = [&]() {
        visible.clear();
        frame_index = 0;
        paused_stack = std::move(stop.frames);
        std::vector<StepFrame> stack;
        for (uint32_t i = 0; i < paused_stack.size(); ++i) {
            const auto& frame = paused_stack[i];
            if (!index.handler_names.contains(frame.handler)) continue;
            visible.push_back(i);
            stack.push_back({frame.handler, frame.offset, 0u});
        }
        return index.build_ui_frames(stack);
    };
    while (!stopping_link) {
        commands.clear();
        {
            std::lock_guard lock(mu);
            for (const auto& bind : pending_binds)
                commands.push_back({bind.enabled ? wire::Bind : wire::Unbind, bind.handler, bind.source});
            pending_binds.clear();
            if (paused && pause_seq.load() == resume_after_seq.load()) {
                next = pending_step_mode.exchange(0u);
                run = true;
            }
        }
        // 首次启动、单步、继续均须在绑定变更之后发出，避免漏过第一条语句。
        if (run) commands.push_back({next, 0u, 0u});
        if (!commands.empty() && !link.send(commands)) break;
        if (run && paused.exchange(false)) {
            can_step.store(false);
            post_locate(0u, 0u);
            post_state();
        }
        run = false;
        if (paused && !awaiting_edit) {
            auto edit = take_edit();
            if (edit.op) {
                requested = frame_index;
                requested_tid = edit.op == wire::SelectThread ? edit.node : 0;
                if (edit.op == wire::SelectFrame) {
                    requested = edit.node;
                    if (requested >= visible.size()) break;
                    edit.node = visible[requested];
                }
                if (!link.inspect(edit)) break;
                awaiting_edit = true;
            }
        }
        const auto result = link.receive(stop);
        if (result == detail::DebugLink::Result::Idle) continue;
        if (result == detail::DebugLink::Result::Closed) break;
        const bool update = stop.header.reason == wire::Refresh || stop.header.reason == wire::Rejected;
        if (result == detail::DebugLink::Result::Malformed || update != awaiting_edit || update != paused) {
            if (!stopping_link) post_output("设备源码调试快照无效，已断开连接。", true);
            return;
        }
        const auto hit = stop.frames.front();
        if (update) {
            const bool ok = stop.header.reason == wire::Refresh;
            const uint32_t change = ok ? requested_tid : 0;
            // 一次暂停只允许显式切换查看线程。变量刷新不得悄悄切换执行点或栈。
            if (stop.header.stopped_tid != stopped_tid ||
                stop.header.selected_tid != (change ? change : selected_tid) ||
                !std::ranges::equal(paused_threads, stop.threads, [](const auto& a, const auto& b) {
                    return a.tid == b.tid && a.handler == b.handler && a.offset == b.offset && a.frames == b.frames;
                }) || (change ? !index.handler_names.contains(hit.handler)
                              : !std::ranges::equal(paused_stack, stop.frames, [](const auto& a, const auto& b) {
                                    return a.handler == b.handler && a.offset == b.offset;
                                }))) {
                post_output("调试刷新期间线程或调用栈已改变，已断开连接。", true);
                return;
            }
            std::vector<DebugStackFrame> frames;
            if (change) {
                selected_tid = change;
                frames = read_stack();
            } else if (ok) frame_index = requested;
            const auto handler = paused_stack[visible[frame_index]].handler;
            publish_variables(frame_index, debug_detail::describe_rows(index, handler, stop.variables, 8), ok,
                              requested_tid ? "无法查看该线程。" : frame_index != requested ? "无法查看该调用层。" : nullptr,
                              change, std::move(frames));
            awaiting_edit = false;
            continue;
        }
        if (!index.handler_names.contains(hit.handler)) {
            // 编译器生成的入口适配函数没有源码页。
            run = true;
            next = wire::Into;
            continue;
        }
        auto vars = debug_detail::describe_rows(index, hit.handler, stop.variables, 8);
        if (stop.header.reason == wire::Breakpoint &&
            should_auto_continue_condition(hit.handler, hit.offset, vars)) {
            run = true;
            next = wire::Resume;
            continue;
        }
        stopped_tid = selected_tid = stop.header.stopped_tid;
        paused_threads = std::move(stop.threads);
        publish_pause(true, hit.handler, hit.offset, stopped_tid,
                      index.build_ui_threads(paused_threads), read_stack(), std::move(vars));
    }
    if (!stopping_link) post_output("设备源码调试连接已断开。");
}


#ifdef _WIN32

using debug_detail::close_handle_safe;
using debug_detail::continue_debug_event_safe;
using debug_detail::decode_target_bytes;
using debug_detail::read_target_ctx;
using debug_detail::set_env_block_var;
using debug_detail::wide_to_utf8_win;
using debug_detail::win32_exception_name;
#if defined(_WIN64)
using debug_detail::kStatusWx86Breakpoint;
using debug_detail::kStatusWx86SingleStep;
#endif

DWORD WINAPI IdeDebugSession::Impl::worker_proc(void* param) {
    namespace protocol = debug_detail::protocol;
    namespace wire = debug_detail::wire;
    using debug_detail::LiveDebugEngine;
    using debug_detail::RawDebugPoint;
    using debug_detail::TargetCtx;

    std::unique_ptr<WorkerRequest> r(static_cast<WorkerRequest*>(param));
    Impl* self = r->self;
    // The archive encoding was used to decode the source index. LLVM
    // programs run with UTF-8 strings even when the .e file uses GBK.
    if (r->engine.payload.llvm_debug_map) r->target_charset = eobjparse::text::Charset::Utf8;
    r->tree.layout(r->engine.payload.fields.data(), r->engine.payload.fields.size());

    ::DebugSetProcessKillOnExit(TRUE);

    STARTUPINFOW si{};
    PROCESS_INFORMATION pi{};
    si.cb = sizeof(si);
    // 仅对非控制台（GUI）程序捕获 stderr：运行时通过 EASYLENS_DEBUG_STDERR_PIPE=1 显式协商，
    // 走管道传输完整调试输出并跳过重复的 OutputDebugStringW；控制台程序不重定向标准句柄以免破坏控制台 IO。
    HANDLE err_r = nullptr;
    HANDLE err_w = nullptr;
    const bool err_pipe = !r->new_console && ::CreatePipe(&err_r, &err_w, nullptr, 0) != FALSE;
    set_env_block_var(r->environment, L"EASYLENS_DEBUG_STDERR_PIPE", err_pipe ? L"1" : L"");
    if (err_pipe) {
        ::SetHandleInformation(err_r, HANDLE_FLAG_INHERIT, 0);
        ::SetHandleInformation(err_w, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
        si.dwFlags |= STARTF_USESTDHANDLES;
        si.hStdInput = nullptr;
        si.hStdOutput = nullptr;
        si.hStdError = err_w;
    }
    auto append_quoted_arg = [](std::wstring& out, const std::wstring& arg) {
        const bool need_quotes = arg.empty() ||
                                 arg.find_first_of(L" \t\n\v\"") != std::wstring::npos;
        if (!need_quotes) {
            out += arg;
            return;
        }
        out.push_back(L'"');
        size_t backslashes = 0;
        for (wchar_t ch : arg) {
            if (ch == L'\\') {
                ++backslashes;
            } else if (ch == L'"') {
                out.append(backslashes * 2 + 1, L'\\');
                out.push_back(L'"');
                backslashes = 0;
            } else {
                if (backslashes > 0) {
                    out.append(backslashes, L'\\');
                    backslashes = 0;
                }
                out.push_back(ch);
            }
        }
        if (backslashes > 0) out.append(backslashes * 2, L'\\');
        out.push_back(L'"');
    };
    std::wstring cmd = L"\"";
    cmd += r->executable;
    cmd += L"\"";
    for (const auto& arg : r->args) {
        cmd.push_back(L' ');
        append_quoted_arg(cmd, arg);
    }

    const DWORD create_flags = DEBUG_ONLY_THIS_PROCESS | (r->new_console ? CREATE_NEW_CONSOLE : 0u);
    if (!::CreateProcessW(r->executable.c_str(), cmd.data(), nullptr, nullptr,
                          err_pipe ? TRUE : FALSE,
                          create_flags | CREATE_UNICODE_ENVIRONMENT, r->environment.data(),
                          r->working_dir.empty() ? nullptr : r->working_dir.c_str(),
                          &si, &pi)) {
        self->start_error = ::GetLastError();
        if (err_pipe) {
            close_handle_safe(err_r);
            close_handle_safe(err_w);
        }
        ::SetEvent(self->ready_event);
        self->active.store(false);
        self->post_state(true);
        return 0;
    }

    close_handle_safe(pi.hThread);
    std::thread err_thread;
    if (err_pipe) {
        close_handle_safe(err_w);
        err_thread = std::thread([self, err_r]() {
            // 控制单行切片不超过控制台控件 kConsoleTextCap (32KB)，避免超长行后半段被静默截断。
            constexpr size_t kMaxSingleLineBytes = 16384u;
            std::string line;
            char buf[8192];
            DWORD got = 0;
            for (;;) {
                if (self->stop_requested.load()) break;
                if (!::ReadFile(err_r, buf, sizeof(buf), &got, nullptr) || got == 0) break;
                for (DWORD i = 0; i < got; ++i) {
                    const char c = buf[i];
                    if (c == '\n') {
                        if (!line.empty() && line.back() == '\r') line.pop_back();
                        if (!line.empty()) self->post_program_output_backpressured(std::move(line));
                        line.clear();
                    } else {
                        line.push_back(c);
                        if (line.size() >= kMaxSingleLineBytes) {
                            self->post_program_output_backpressured(std::move(line));
                            line.clear();
                        }
                    }
                }
            }
            if (!line.empty() && !self->stop_requested.load()) {
                if (line.back() == '\r') line.pop_back();
                if (!line.empty()) self->post_program_output_backpressured(std::move(line));
            }
            ::CloseHandle(err_r);
        });
    }

    HANDLE job = ::CreateJobObjectW(nullptr, nullptr);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!::SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)) ||
            !::AssignProcessToJobObject(job, pi.hProcess)) {
            close_handle_safe(job);
        }
    }

#if defined(_WIN64)
    BOOL is_wow64 = FALSE;
    ::IsWow64Process(pi.hProcess, &is_wow64);
    r->engine.target_is_wow64 = (is_wow64 != FALSE);
    r->engine.target_is_64 = !r->engine.target_is_wow64;
#else
    r->engine.target_is_wow64 = false;
    r->engine.target_is_64 = false;
#endif

    self->pid.store(pi.dwProcessId);
    ::SetEvent(self->ready_event);

#if defined(_WIN64)
    bool initial_bp_64 = true;
#endif
    bool initial_bp_32 = true;
    bool stopping = false;

    // Windows 10+ 必须调用 WaitForDebugEventEx 才能原样接收 OutputDebugStringW 的 UTF-16LE（fUnicode=1）；
    // 旧版 WaitForDebugEvent 会由系统内核强行按 CP_ACP（中文系统即 GBK）降级转换，导致韩文/日文/Emoji 变成 "??"。
    using WaitForDebugEventExFn = BOOL (WINAPI*)(LPDEBUG_EVENT, DWORD);
    static const WaitForDebugEventExFn kWaitForDebugEventEx = []() -> WaitForDebugEventExFn {
        HMODULE k32 = ::GetModuleHandleW(L"kernel32.dll");
        return k32 ? reinterpret_cast<WaitForDebugEventExFn>(::GetProcAddress(k32, "WaitForDebugEventEx"))
                   : nullptr;
    }();
    auto wait_debug_event = [&](DEBUG_EVENT* out_ev, DWORD timeout_ms) -> BOOL {
        return kWaitForDebugEventEx ? kWaitForDebugEventEx(out_ev, timeout_ms)
                                    : ::WaitForDebugEvent(out_ev, timeout_ms);
    };

    for (;;) {
        if (r->engine.stage == 4u) {
            self->apply_pending_binds(*r, pi.hProcess);
        }
        if (!stopping && ::WaitForSingleObject(self->stop_event, 0) == WAIT_OBJECT_0) {
            stopping = true;
            ::TerminateProcess(pi.hProcess, 0);
        }

        DEBUG_EVENT ev{};
        if (!wait_debug_event(&ev, 80)) {
            if (stopping && ::WaitForSingleObject(pi.hProcess, 0) == WAIT_OBJECT_0) {
                break;
            }
            continue;
        }
        if (ev.dwProcessId != pi.dwProcessId) {
            continue;
        }

        DWORD continuation = DBG_CONTINUE;
        bool exit_loop = false;
        bool already_continued = false;

        switch (ev.dwDebugEventCode) {
            case CREATE_PROCESS_DEBUG_EVENT:
                if (ev.u.CreateProcessInfo.hFile) {
                    HANDLE hf = ev.u.CreateProcessInfo.hFile;
                    close_handle_safe(hf);
                }
                break;
            case LOAD_DLL_DEBUG_EVENT:
                if (ev.u.LoadDll.hFile) {
                    HANDLE hf = ev.u.LoadDll.hFile;
                    close_handle_safe(hf);
                }
                break;
            case OUTPUT_DEBUG_STRING_EVENT: {
                DWORD chars = ev.u.DebugString.nDebugStringLength;
                if (chars > 65535u) chars = 65535u;
                SIZE_T got = 0;
                std::string utf8_text;
                if (ev.u.DebugString.fUnicode) {
                    std::vector<wchar_t> wbuf(static_cast<size_t>(chars) + 1u, L'\0');
                    if (::ReadProcessMemory(pi.hProcess, ev.u.DebugString.lpDebugStringData,
                                            wbuf.data(), static_cast<size_t>(chars) * sizeof(wchar_t), &got)) {
                        size_t cnt = static_cast<size_t>(got / sizeof(wchar_t));
                        while (cnt > 0u && wbuf[cnt - 1u] == L'\0') --cnt;
                        utf8_text = wide_to_utf8_win(std::wstring_view(wbuf.data(), cnt));
                    }
                } else {
                    std::vector<char> abuf(static_cast<size_t>(chars) + 1u, '\0');
                    if (::ReadProcessMemory(pi.hProcess, ev.u.DebugString.lpDebugStringData,
                                            abuf.data(), static_cast<size_t>(chars), &got)) {
                        size_t cnt = static_cast<size_t>(got);
                        while (cnt > 0u && abuf[cnt - 1u] == '\0') --cnt;
                        utf8_text = decode_target_bytes(std::string_view(abuf.data(), cnt), r->target_charset);
                    }
                }
                if (!utf8_text.empty()) {
                    while (!utf8_text.empty() && (utf8_text.back() == '\r' || utf8_text.back() == '\n'))
                        utf8_text.pop_back();
                    // ERT 在 err_pipe 模式下已通过 EASYLENS_DEBUG_STDERR_PIPE=1 跳过重复的 ODS 发送；
                    // 此处保留全部 ODS（覆盖 暂停 / spec::调试输出 / 第三方直接调用 OutputDebugString）。
                    if (!utf8_text.empty()) {
                        self->post_program_output(utf8_text);
                    }
                }
                break;
            }
            case EXCEPTION_DEBUG_EVENT: {
                const EXCEPTION_RECORD& ex = ev.u.Exception.ExceptionRecord;
                const DWORD raw_code = ex.ExceptionCode;
                const uint64_t address = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(ex.ExceptionAddress));

                if (stopping) break;

                // 1) 接收 easycl 运行时 ImageReady 握手异常 (0x40655944)
                if (r->engine.payload.runtime_reports_image && r->engine.stage == 0u &&
                    raw_code == protocol::ImageReady && ex.NumberParameters >= protocol::ThreadTable) {
                    r->engine.code_base     = static_cast<uint64_t>(ex.ExceptionInformation[protocol::CodeBase]);
                    r->engine.variable_base = static_cast<uint64_t>(ex.ExceptionInformation[protocol::VariableBase]);
                    if (r->engine.payload.llvm_debug_map) {
                        if (ex.NumberParameters >= protocol::FieldCount)
                            r->engine.thread_table = static_cast<uint64_t>(ex.ExceptionInformation[protocol::ThreadTable]);
                        r->engine.text_pool = static_cast<uint64_t>(ex.ExceptionInformation[protocol::ConstantBase]);
                        uint32_t magic = 0;
                        if (!LiveDebugEngine::read_mem(pi.hProcess, r->engine.text_pool, &magic, sizeof(magic)) ||
                            magic != EASY_DEBUG_TEXT_MAGIC) r->engine.text_pool = 0;
                        self->can_replace_text = r->engine.text_pool != 0;
                        r->engine.stage = 4u;
                        for (const auto& pt : r->engine.payload.points) {
                            if (pt.marked != 0u) {
                                (void)r->engine.bind(pi.hProcess, pt.handler, pt.source, true);
                            }
                        }
                        self->apply_pending_binds(*r, pi.hProcess);
                    } else {
                        r->engine.stage = 3u;
                    }
                    break;
                }

                // 2) 吞掉系统加载器初始断点（Win64 调试 WOW64 32 位目标会收到 64+32 两次）
#if defined(_WIN64)
                if (r->engine.target_is_wow64) {
                    if (raw_code == EXCEPTION_BREAKPOINT && initial_bp_64) {
                        initial_bp_64 = false;
                        break;
                    }
                    if (raw_code == kStatusWx86Breakpoint && initial_bp_32 && r->engine.stage < 4u) {
                        initial_bp_32 = false;
                        break;
                    }
                } else
#endif
                {
                    if (raw_code == EXCEPTION_BREAKPOINT && initial_bp_32 && r->engine.stage < 4u) {
                        initial_bp_32 = false;
                        break;
                    }
                }

                DWORD norm_code = raw_code;
#if defined(_WIN64)
                if (r->engine.target_is_wow64) {
                    if (raw_code == kStatusWx86Breakpoint) norm_code = EXCEPTION_BREAKPOINT;
                    else if (raw_code == kStatusWx86SingleStep) norm_code = EXCEPTION_SINGLE_STEP;
                }
#endif

                // 3) 源码断点 / 单步重装命中
                RawDebugPoint hit_point{};
                bool is_temp_only = false;
                int source_hit = 0;
                if (r->engine.stage == 4u) {
                    HANDLE th = ::OpenThread(THREAD_GET_CONTEXT | THREAD_SET_CONTEXT, FALSE, ev.dwThreadId);
                    if (th) {
                        source_hit = r->engine.handle_hit(pi.hProcess, th, ev.dwProcessId, ev.dwThreadId,
                                                          address, norm_code, hit_point, is_temp_only);
                        ::CloseHandle(th);
                    }
                    if (source_hit == 1) {
                        break; // 已完成单步重装或跳过非目标帧，继续运行
                    }
                    if (source_hit < 0) {
                        self->post_output("调试断点状态异常，已终止被调试进程。", true);
                        ::TerminateProcess(pi.hProcess, ERROR_BAD_FORMAT);
                        break;
                    }
                }

                continuation = DBG_EXCEPTION_NOT_HANDLED;
                const bool ext_first_bp =
                    (ev.u.Exception.dwFirstChance != 0u) && (norm_code == EXCEPTION_BREAKPOINT) && (source_hit != 2);
                if (!ext_first_bp &&
                    (ev.u.Exception.dwFirstChance == 0u ||
                     norm_code == EXCEPTION_BREAKPOINT ||
                     norm_code == EXCEPTION_SINGLE_STEP)) {
                    HANDLE th = ::OpenThread(THREAD_GET_CONTEXT, FALSE, ev.dwThreadId);
                    std::string reg_line;
                    r->engine.planner.frames.clear();
                    if (th) {
                        TargetCtx ctx{};
                        if (read_target_ctx(th, r->engine.target_is_64, true, ctx)) {
                            char rbuf[160]{};
                            if (r->engine.target_is_64) {
                                std::snprintf(rbuf, sizeof(rbuf), "RIP=%016llX RSP=%016llX RBP=%016llX RAX=%016llX",
                                              static_cast<unsigned long long>(ctx.ip),
                                              static_cast<unsigned long long>(ctx.sp),
                                              static_cast<unsigned long long>(ctx.bp),
                                              static_cast<unsigned long long>(ctx.ax));
                            } else {
                                std::snprintf(rbuf, sizeof(rbuf), "EIP=%08X ESP=%08X EBP=%08X EAX=%08X",
                                              static_cast<unsigned>(ctx.ip),
                                              static_cast<unsigned>(ctx.sp),
                                              static_cast<unsigned>(ctx.bp),
                                              static_cast<unsigned>(ctx.ax));
                            }
                            reg_line = rbuf;
                            r->engine.planner.frames = r->engine.walk_stack(pi.hProcess, ev.dwThreadId, ctx, address);
                        }
                        ::CloseHandle(th);
                    }

                    auto frames = r->engine.thread_stack(ev.dwThreadId);
                    std::vector<DebugStackFrame> ui_frames = r->build_ui_frames(r->engine.planner.frames);
                    std::vector<DebugThread> threads;
                    std::vector<DebugVariableSnapshot> ui_vars;
                    if (source_hit == 2) {
                        ui_vars = self->read_live_variables(pi.hProcess, *r, frames);
                        // 若命中的是用户持久断点且附带条件/跳过计数未满足，自动静默继续！
                        if (!is_temp_only &&
                            self->should_auto_continue_condition(hit_point.handler, hit_point.source, ui_vars)) {
                            continuation = DBG_CONTINUE;
                            break;
                        }
                    }

                    const bool is_rt_err = (norm_code != EXCEPTION_BREAKPOINT && norm_code != EXCEPTION_SINGLE_STEP);
                    {
                        char msg[320]{};
                        if (r->engine.target_is_64) {
                            std::snprintf(msg, sizeof(msg),
                                          "调试暂停：%s (0x%08X) @ 0x%016llX%s",
                                          win32_exception_name(norm_code),
                                          static_cast<unsigned>(norm_code),
                                          static_cast<unsigned long long>(address),
                                          reg_line.empty() ? "" : ("  [" + reg_line + "]").c_str());
                        } else {
                            std::snprintf(msg, sizeof(msg),
                                          "调试暂停：%s (0x%08X) @ 0x%08X%s",
                                          win32_exception_name(norm_code),
                                          static_cast<unsigned>(norm_code),
                                          static_cast<unsigned>(address),
                                          reg_line.empty() ? "" : ("  [" + reg_line + "]").c_str());
                        }
                        self->post_output(msg, is_rt_err, is_rt_err);
                    }

                    ::ResetEvent(self->resume_event);
                    if (source_hit == 2)
                        threads = r->build_ui_threads(r->engine.inspect_threads(pi.hProcess));
                    self->publish_pause(source_hit == 2, hit_point.handler, hit_point.source,
                                        ev.dwThreadId, std::move(threads), std::move(ui_frames), std::move(ui_vars));

                    uint32_t frame_index = 0;
                    detail::WindowsMemory<4> memory32{pi.hProcess, r->target_charset, r->engine.text_pool};
                    detail::WindowsMemory<8> memory64{pi.hProcess, r->target_charset, r->engine.text_pool};
                    memory32.owner_thread = memory64.owner_thread = ev.dwThreadId;
                    HANDLE waits[2] = {self->stop_event, self->resume_event};
                    DWORD sel = WAIT_OBJECT_0;
                    for (;;) {
                        sel = ::WaitForMultipleObjects(2, waits, FALSE, 80);
                        if (sel == WAIT_TIMEOUT) {
                            self->apply_pending_binds(*r, pi.hProcess);
                            auto edit = self->take_edit();
                            if (edit.op == wire::SelectThread) {
                                frames = r->engine.thread_stack(edit.node);
                                frame_index = 0;
                                auto vars = self->read_live_variables(pi.hProcess, *r, frames);
                                self->publish_variables(0, std::move(vars), true, nullptr, edit.node,
                                                        r->build_ui_frames(frames));
                            } else if (edit.op == wire::SelectFrame) {
                                frame_index = edit.node;
                                auto vars = self->read_live_variables(pi.hProcess, *r, frames, frame_index);
                                self->publish_variables(frame_index, std::move(vars), true);
                            } else if (edit.op) {
                                uint64_t release_frame = 0;
                                if (edit.op == wire::Assign && edit.node && edit.node <= r->tree.rows.size()) {
                                    // 只有独立局部槽能确定所属帧。间接形参、成员及全局量
                                    // 可能与更早的调用者共享，等最外层语句完成再回收。
                                    const auto& var = r->tree.rows[edit.node - 1].value;
                                    const auto dit = r->declarations.find(var.id);
                                    const bool is_static = dit != r->declarations.end() && (dit->second.flags & 0x01u) != 0u;
                                    release_frame = var.group == 2 && !var.parent && !is_static
                                        ? frames[frame_index].frame : frames.back().frame;
                                }
                                bool success = false;
                                const char* edit_err = nullptr;
                                bool invalid_pool = false;
                                if (r->engine.target_is_64) {
                                    memory64.error = nullptr;
                                    if (edit.op == wire::Assign) memory64.release_frame = release_frame;
                                    success = r->tree.apply(memory64, r->slots, edit);
                                    edit_err = memory64.error;
                                    invalid_pool = memory64.invalid_pool;
                                } else {
                                    memory32.error = nullptr;
                                    if (edit.op == wire::Assign) memory32.release_frame = release_frame;
                                    success = r->tree.apply(memory32, r->slots, edit);
                                    edit_err = memory32.error;
                                    invalid_pool = memory32.invalid_pool;
                                }
                                if (invalid_pool) {
                                    self->post_output("无法恢复文本缓冲区，已停止本次调试。", true);
                                    sel = WAIT_OBJECT_0;
                                    break;
                                }
                                const auto handler = frames[frame_index].handler;
                                auto vars = debug_detail::describe_rows(*r, handler, r->tree.rows, r->engine.ptr_size());
                                self->publish_variables(frame_index, std::move(vars), success, edit_err);
                            }
                            continue;
                        }
                        if (sel == WAIT_OBJECT_0 + 1) {
                            self->apply_pending_binds(*r, pi.hProcess);
                            const uint32_t smode = self->pending_step_mode.exchange(0u);
                            if (smode >= 1u && smode <= 3u) {
                                if (!r->engine.plan_step(pi.hProcess, ev.dwThreadId, smode)) {
                                    if (!r->engine.clear_temporary(pi.hProcess)) {
                                        ::TerminateProcess(pi.hProcess, ERROR_BAD_FORMAT);
                                        sel = WAIT_OBJECT_0;
                                        break;
                                    }
                                    self->resume_after_seq.store(0);
                                    self->post_output("源码步进规划失败，仍停在当前源码位置。", false);
                                    continue;
                                }
                            }
                        }
                        break;
                    }

                    r->slots.clear();
                    r->tree.release();
                    self->paused.store(false);
                    self->can_step.store(false);
                    self->post_locate(0u, 0u);
                    self->post_state(false);

                    if (sel == WAIT_OBJECT_0) {
                        stopping = true;
                        continue_debug_event_safe(ev.dwProcessId, ev.dwThreadId, DBG_CONTINUE);
                        already_continued = true;
                        ::TerminateProcess(pi.hProcess, 0);
                    } else if (norm_code == EXCEPTION_BREAKPOINT || norm_code == EXCEPTION_SINGLE_STEP) {
                        continuation = DBG_CONTINUE;
                    }
                }
                break;
            }
            case EXIT_PROCESS_DEBUG_EVENT: {
                self->exit_code.store(ev.u.ExitProcess.dwExitCode);
                char msg[128]{};
                std::snprintf(msg, sizeof(msg), "调试进程已结束，退出码 %u (0x%08X)。",
                              static_cast<unsigned>(ev.u.ExitProcess.dwExitCode),
                              static_cast<unsigned>(ev.u.ExitProcess.dwExitCode));
                self->post_output(msg, false);
                exit_loop = true;
                break;
            }
            default:
                break;
        }

        if (exit_loop) {
            continue_debug_event_safe(ev.dwProcessId, ev.dwThreadId, DBG_CONTINUE);
            break;
        }
        if (already_continued) continue;
        if (!continue_debug_event_safe(ev.dwProcessId, ev.dwThreadId, continuation)) {
            break;
        }
    }

    if (stopping) {
        self->stop_requested.store(true);
        ::WaitForSingleObject(pi.hProcess, 5000);
    }
    self->target_exited.store(true);
    self->cv.notify_all();
    close_handle_safe(pi.hProcess);
    close_handle_safe(job);
    if (err_thread.joinable()) {
        HANDLE th = static_cast<HANDLE>(err_thread.native_handle());
        if (th && ::WaitForSingleObject(th, 300) == WAIT_TIMEOUT) {
            ::CancelSynchronousIo(th);
        }
        err_thread.join();
    }

    self->finish();
    self->cleanup_stage_dir();
    return 0;
}

#endif // _WIN32

bool IdeDebugSession::Impl::start_remote(const DebugStartOptions& opts, const eobjparse::Project& project,
                                         uint16_t& port, std::string& token, std::string& out_error) {
    out_error.clear();
    if (active) {
        out_error = "已有调试会话正在运行。";
        return false;
    }
    (void)stop_session();
    auto link = std::make_unique<detail::DebugLink>(stopping_link);
    if (!link->prepare(port, token, opts.linux_target)) {
        out_error = "无法建立本机源码调试连接。";
        return false;
    }

    debug_detail::SourceIndex index;
    index.load(project);
    std::vector<debug_detail::RawDebugPoint> points;
    for (const auto& [id, rows] : index.stmt_rows_by_handler) {
        for (const auto& row : rows) {
            if (row.executable) points.push_back({id, row.offset});
        }
    }
    prepare(opts, std::move(points), false);
    stopping_link.store(false);
    activate();
    post_state();
    link_thread = std::thread([self = this, link = std::move(link),
                               index = std::move(index), entry = opts.break_at_entry, linux_target = opts.linux_target] {
        self->remote_worker(*link, index, entry, linux_target);
        self->finish();
    });
    return true;
}

bool IdeDebugSession::Impl::stop_session() {
    if (link_thread.joinable()) {
        const bool was_active = active.load();
        stopping_link.store(true);
        link_thread.join();
        return was_active;
    }
#ifndef _WIN32
    cleanup_stage_dir();
    return false;
#else
    if (!thread_handle) {
        cleanup_stage_dir();
        return false;
    }
    const bool was_active = active.load();
    stop_requested.store(true);
    if (stop_event) ::SetEvent(stop_event);
    cv.notify_all();
    ::WaitForSingleObject(thread_handle, 7000);
    release_handles();
    active.store(false);
    paused.store(false);
    can_step.store(false);
    cleanup_stage_dir();
    return was_active;
#endif
}

bool IdeDebugSession::Impl::signal_resume() {
    if (link_thread.joinable()) return true;
#ifdef _WIN32
    return resume_event && ::SetEvent(resume_event) != FALSE;
#else
    return false;
#endif
}

} // namespace easycore_ide::core
