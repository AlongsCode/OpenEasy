#include "ide_debug_session_internal.hpp"
#include "ide_project_store.hpp"

#include "eobjparse/text.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <tlhelp32.h>
#endif

namespace easycore_ide::core {

#ifdef _WIN32

namespace debug_detail {

bool read_target_ctx(HANDLE thread, bool target_is_64, bool full, TargetCtx& out) {
#if defined(_WIN64)
    if (!target_is_64) {
        WOW64_CONTEXT wc{};
        wc.ContextFlags = full ? WOW64_CONTEXT_FULL : WOW64_CONTEXT_CONTROL;
        if (!::Wow64GetThreadContext(thread, &wc)) return false;
        out.ip = wc.Eip;
        out.sp = wc.Esp;
        out.bp = wc.Ebp;
        out.ax = wc.Eax;
        out.flags = wc.EFlags;
        return true;
    }
    CONTEXT c{};
    // Win64 中 Rbp 位于 CONTEXT_INTEGER，必须连同 CONTEXT_CONTROL 一并读取。
    c.ContextFlags = full ? CONTEXT_FULL : (CONTEXT_CONTROL | CONTEXT_INTEGER);
    if (!::GetThreadContext(thread, &c)) return false;
    out.ip = c.Rip;
    out.sp = c.Rsp;
    out.bp = c.Rbp;
    out.ax = c.Rax;
    out.flags = c.EFlags;
    return true;
#else
    if (target_is_64) return false;
    CONTEXT c{};
    c.ContextFlags = full ? CONTEXT_FULL : CONTEXT_CONTROL;
    if (!::GetThreadContext(thread, &c)) return false;
    out.ip = c.Eip;
    out.sp = c.Esp;
    out.bp = c.Ebp;
    out.ax = c.Eax;
    out.flags = c.EFlags;
    return true;
#endif
}

bool write_target_control(HANDLE thread, bool target_is_64, uint64_t new_ip, uint32_t new_flags) {
#if defined(_WIN64)
    if (!target_is_64) {
        WOW64_CONTEXT wc{};
        wc.ContextFlags = WOW64_CONTEXT_CONTROL;
        if (!::Wow64GetThreadContext(thread, &wc)) return false;
        wc.Eip = static_cast<DWORD>(new_ip);
        wc.EFlags = new_flags;
        return ::Wow64SetThreadContext(thread, &wc) != FALSE;
    }
    CONTEXT c{};
    c.ContextFlags = CONTEXT_CONTROL;
    if (!::GetThreadContext(thread, &c)) return false;
    c.Rip = new_ip;
    c.EFlags = new_flags;
    return ::SetThreadContext(thread, &c) != FALSE;
#else
    if (target_is_64) return false;
    CONTEXT c{};
    c.ContextFlags = CONTEXT_CONTROL;
    if (!::GetThreadContext(thread, &c)) return false;
    c.Eip = static_cast<DWORD>(new_ip);
    c.EFlags = new_flags;
    return ::SetThreadContext(thread, &c) != FALSE;
#endif
}

BOOL continue_debug_event_safe(DWORD pid, DWORD tid, DWORD status) {
    BOOL ok = FALSE;
    __try {
        ok = ::ContinueDebugEvent(pid, tid, status);
    } __except (GetExceptionCode() == EXCEPTION_INVALID_HANDLE ? EXCEPTION_EXECUTE_HANDLER
                                                               : EXCEPTION_CONTINUE_SEARCH) {
        ok = TRUE;
    }
    return ok;
}

void close_handle_safe(HANDLE& h) {
    if (!h || h == INVALID_HANDLE_VALUE) {
        h = nullptr;
        return;
    }
    DWORD flags = 0;
    if (::GetHandleInformation(h, &flags)) {
        ::CloseHandle(h);
    }
    h = nullptr;
}

const char* win32_exception_name(DWORD code) {
    switch (code) {
        case EXCEPTION_BREAKPOINT:          return "INT3 断点";
        case EXCEPTION_SINGLE_STEP:         return "单步";
        case EXCEPTION_ACCESS_VIOLATION:    return "访问冲突";
        case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: return "数组越界";
        case EXCEPTION_DATATYPE_MISALIGNMENT: return "数据未对齐";
        case EXCEPTION_FLT_DIVIDE_BY_ZERO:  return "浮点除零";
        case EXCEPTION_INT_DIVIDE_BY_ZERO:  return "整数除零";
        case EXCEPTION_ILLEGAL_INSTRUCTION: return "非法指令";
        case EXCEPTION_PRIV_INSTRUCTION:    return "特权指令";
        case EXCEPTION_IN_PAGE_ERROR:       return "分页错误";
        case EXCEPTION_STACK_OVERFLOW:      return "栈溢出";
        case EXCEPTION_GUARD_PAGE:          return "守护页";
        default:                            return "运行时异常";
    }
}

std::wstring utf8_to_wide_win(std::string_view s) {
    if (s.empty()) return {};
    const int n = ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<size_t>(n), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

// 只构造调试子进程的环境，不改 IDE 自身的环境或用户的命令行。
bool make_debug_environment(const std::string& source_utf8, std::wstring& block) {
    constexpr std::wstring_view key = L"EASY_IDE_DEBUG_SOURCE";
    std::wstring source;
    if (!source_utf8.empty()) {
        std::error_code ec;
        const auto path = std::filesystem::absolute(utf8_to_fs_path(source_utf8), ec);
        if (!ec) source = path.lexically_normal().native();
    }

    std::unique_ptr<wchar_t, decltype(&::FreeEnvironmentStringsW)> env(
        ::GetEnvironmentStringsW(), ::FreeEnvironmentStringsW);
    if (!env) return false;

    // 保留原有的 Unicode 变量和 =C: 等驱动器项，替换继承来的同名变量。
    auto append_source = [&] {
        if (source.empty()) return;
        block.append(key).append(L"=").append(source).push_back(L'\0');
        source.clear();
    };
    for (const wchar_t* p = env.get(); *p;) {
        const std::wstring_view entry(p);
        const auto name = entry.substr(0, entry.find(L'=', 1));
        const int cmp = ::CompareStringOrdinal(name.data(), static_cast<int>(name.size()),
                                                key.data(), static_cast<int>(key.size()), TRUE);
        if (cmp == CSTR_GREATER_THAN) append_source();
        if (cmp != CSTR_EQUAL) block.append(entry).push_back(L'\0');
        p += entry.size() + 1;
    }
    append_source();
    // wstring 自带末尾的第二个 NUL，包括空环境的情形。
    if (block.empty()) block.push_back(L'\0');
    return true;
}

// 在 Windows Unicode 环境块（以 NUL 分隔、双 NUL 结尾，不区分大小写有序）中设置或移除单个环境变量。
void set_env_block_var(std::wstring& block, std::wstring_view key, std::wstring_view value) {
    if (key.empty()) return;
    std::wstring rebuilt;
    rebuilt.reserve(block.size() + key.size() + value.size() + 4u);
    bool inserted = value.empty();
    auto append_kv = [&] {
        if (inserted) return;
        rebuilt.append(key).append(L"=").append(value).push_back(L'\0');
        inserted = true;
    };
    const wchar_t* p = block.c_str();
    const wchar_t* const end = block.c_str() + block.size();
    while (p < end && *p != L'\0') {
        const std::wstring_view entry(p);
        const auto name = entry.substr(0, entry.find(L'=', 1));
        const int cmp = ::CompareStringOrdinal(name.data(), static_cast<int>(name.size()),
                                               key.data(), static_cast<int>(key.size()), TRUE);
        if (cmp == CSTR_GREATER_THAN) append_kv();
        if (cmp != CSTR_EQUAL) rebuilt.append(entry).push_back(L'\0');
        p += entry.size() + 1;
    }
    append_kv();
    if (rebuilt.empty()) rebuilt.push_back(L'\0');
    block = std::move(rebuilt);
}

std::string wide_to_utf8_win(std::wstring_view ws) {
    if (ws.empty()) return {};
    const int n = ::WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(static_cast<size_t>(n), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::string decode_target_bytes(std::string_view raw, eobjparse::text::Charset cs) {
    if (raw.empty()) return {};
    if (cs == eobjparse::text::Charset::Utf8) {
        const int wlen = ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, raw.data(),
                                               static_cast<int>(raw.size()), nullptr, 0);
        if (wlen > 0) return std::string(raw);
    }
    return eobjparse::text::GbkToUtf8(raw);
}


LiveDebugEngine::~LiveDebugEngine() { release_threads(); }

void LiveDebugEngine::release_threads() {
    for (const auto& t : held_threads) {
        ::ResumeThread(t.handle);
        ::CloseHandle(t.handle);
    }
    held_threads.clear();
}

bool LiveDebugEngine::hold_other_threads(DWORD pid, DWORD active_tid) {
    HANDLE snap = ::CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    THREADENTRY32 te{};
    te.dwSize = sizeof(te);
    bool ok = true;
    if (::Thread32First(snap, &te)) {
        do {
            if (te.th32OwnerProcessID == pid && te.th32ThreadID != active_tid) {
                HANDLE h = ::OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, te.th32ThreadID);
                if (!h) h = ::OpenThread(THREAD_SUSPEND_RESUME, FALSE, te.th32ThreadID);
                if (!h) { ok = false; break; }
                if (::SuspendThread(h) == static_cast<DWORD>(-1)) {
                    ::CloseHandle(h);
                    ok = false;
                    break;
                }
                held_threads.push_back({te.th32ThreadID, h, {}});
            }
        } while (::Thread32Next(snap, &te));
    }
    ::CloseHandle(snap);
    if (!ok) release_threads();
    return ok;
}

bool LiveDebugEngine::write_mem(HANDLE process, uint64_t at, const void* data, size_t size) {
    SIZE_T written = 0;
    void* ptr = reinterpret_cast<void*>(static_cast<uintptr_t>(at));
    return ::WriteProcessMemory(process, ptr, data, size, &written) != FALSE &&
           written == size && ::FlushInstructionCache(process, ptr, size) != FALSE;
}

bool LiveDebugEngine::read_mem(HANDLE process, uint64_t at, void* out, size_t size) {
    SIZE_T got = 0;
    const void* ptr = reinterpret_cast<const void*>(static_cast<uintptr_t>(at));
    return ::ReadProcessMemory(process, ptr, out, size, &got) != FALSE && got == size;
}

int LiveDebugEngine::find_point(uint32_t handler, uint32_t source) const {
    for (size_t i = 0; i < payload.points.size(); ++i) {
        if (payload.points[i].handler == handler && payload.points[i].source == source)
            return static_cast<int>(i);
    }
    return -1;
}

bool LiveDebugEngine::bind(HANDLE process, uint32_t handler, uint32_t source, bool enabled) {
    const int idx = find_point(handler, source);
    if (stage != 4u || idx < 0) return false;
    const uint64_t at = code_base + payload.points[static_cast<size_t>(idx)].code;
    payload.points[static_cast<size_t>(idx)].marked = enabled ? 4u : 0u;

    bool any_marked = false;
    for (const auto& pt : payload.points) {
        if (code_base + pt.code == at && pt.marked != 0u) {
            any_marked = true;
            break;
        }
    }
    for (auto& b : breaks) {
        if (b.at == at) {
            if (any_marked == b.persistent) return true;
            b.persistent = any_marked;
            const uint8_t val = (any_marked || b.temporary) ? 0xCCu : b.original;
            if (at == pending) return true;
            if (!write_mem(process, at, &val, 1)) return false;
            b.armed = any_marked || b.temporary;
            return true;
        }
    }
    if (!any_marked) return true;
    LiveBreakpoint b{};
    b.at = at;
    b.persistent = true;
    if (!read_mem(process, at, &b.original, 1) || b.original == 0xCCu) return false;
    const uint8_t cc = 0xCCu;
    if (!write_mem(process, at, &cc, 1)) return false;
    b.armed = true;
    breaks.push_back(b);
    return true;
}

// 断点和其他挂起线程使用同一套源码映射。优先通过运行期登记的 EasyDebugFrame
// 链还原调用者（兼容 Win64 大栈帧与无帧指针外部回调），无登记表时回退 BP 链。
std::vector<StepFrame> LiveDebugEngine::walk_stack(HANDLE process, DWORD tid, const TargetCtx& ctx, uint64_t ip) const {
    std::vector<StepFrame> frames;
    const auto append = [&](uint64_t pc, uint64_t bp) {
        if (pc < code_base || (pc - code_base) > UINT32_MAX || !bp) return;
        const uint32_t off = static_cast<uint32_t>(pc - code_base);
        const auto h = std::ranges::find_if(payload.handlers, [off](const auto& handler) {
            return off >= handler.start && off - handler.start < handler.size;
        });
        if (h == payload.handlers.end()) return;
        const RawDebugPoint* best = nullptr;
        for (const auto& pt : payload.points) {
            if (pt.handler == h->handler && pt.code <= off && (!best || pt.code > best->code))
                best = &pt;
        }
        // 其他线程可能还在子程序序言中，此时 BP 尚未建立。
        if (best) frames.push_back({best->handler, best->source, bp});
    };
    // 显式断点直接用语句表，兼容缺少完整函数范围的旧映射。
    const auto point = (ip >= code_base && (ip - code_base) <= UINT32_MAX)
        ? std::ranges::find(payload.points, static_cast<uint32_t>(ip - code_base), &RawDebugPoint::code)
        : payload.points.end();
    if (point != payload.points.end()) frames.push_back({point->handler, point->source, ctx.bp});
    else append(ip, ctx.bp);

    if (thread_table && tid) {
        EasyDebugThread table[EASY_DEBUG_THREAD_SLOTS]{};
        if (read_mem(process, thread_table, table, sizeof(table))) {
            const auto slot = std::ranges::find(table, static_cast<uint32_t>(tid), &EasyDebugThread::tid);
            if (slot != std::end(table)) {
                const uint64_t slot_addr = thread_table + static_cast<uint64_t>(slot - table) * sizeof(*slot);
                const auto reg_frames = source_stack(process, slot->top, slot_addr);
                for (const auto& rf : reg_frames) {
                    if (frames.size() >= wire::MaxFrames) break;
                    if (!frames.empty() && rf.frame <= frames.back().frame) continue;
                    frames.push_back(rf);
                }
                return frames;
            }
        }
    }

    uint64_t frame = ctx.bp;
    for (unsigned depth = 1; depth < wire::MaxFrames && frame; ++depth) {
        uint64_t next_frame = 0, ret_addr = 0;
        if (target_is_64) {
            uint64_t parent[2]{};
            if (!read_mem(process, frame, parent, sizeof(parent))) break;
            next_frame = parent[0];
            ret_addr = parent[1];
        } else {
            uint32_t parent[2]{};
            if (!read_mem(process, frame, parent, sizeof(parent))) break;
            next_frame = parent[0];
            ret_addr = parent[1];
        }
        if (next_frame <= frame || (next_frame - frame) > 16u * 1024u * 1024u) break;
        if (ret_addr) append(ret_addr - 1u, next_frame);
        frame = next_frame;
    }
    return frames;
}

// 外部调用可能省略帧指针，Win64 大栈帧也会把 RBP 设在 RSP+128；按程序登记链还原。
std::vector<StepFrame> LiveDebugEngine::source_stack(HANDLE process, uint64_t head, uint64_t slot) const {
    std::vector<StepFrame> frames;
    for (uint32_t i = 0; head && i < wire::MaxFrames; ++i) {
        EasyDebugFrame f{};
        if (!read_mem(process, head, &f, sizeof(f)) || f.slot != slot || !f.bp ||
            (!frames.empty() && f.bp <= frames.back().frame)) break;
        if (f.pc >= code_base && (f.pc - code_base) <= UINT32_MAX) {
            const auto p = std::ranges::find(payload.points, static_cast<uint32_t>(f.pc - code_base), &RawDebugPoint::code);
            if (p == payload.points.end()) break;
            frames.push_back({p->handler, p->source, f.bp});
        }
        head = f.previous;
    }
    return frames;
}

std::vector<wire::Thread> LiveDebugEngine::inspect_threads(HANDLE process) {
    std::vector<wire::Thread> result;
    const auto add = [&](DWORD tid, const auto& frames) {
        if (frames.empty()) return; // 跳过没有易语言栈的系统线程
        const auto& top = frames.front();
        result.push_back({tid, top.handler, top.source, static_cast<uint32_t>(frames.size())});
    };
    add(pending_thread, planner.frames);
    static_assert(EASY_DEBUG_THREAD_SLOTS == wire::MaxThreads);
    EasyDebugThread table[EASY_DEBUG_THREAD_SLOTS];
    const bool registered = thread_table && read_mem(process, thread_table, table, sizeof(table));
    for (auto& t : held_threads) {
        if (result.size() >= wire::MaxThreads) break;
        if (registered) {
            const auto slot = std::ranges::find(table, t.tid, &EasyDebugThread::tid);
            if (slot == std::end(table)) continue;
            const uint64_t address = thread_table + static_cast<uint64_t>(slot - table) * sizeof(*slot);
            t.frames = source_stack(process, slot->top, address);
        } else {
            TargetCtx ctx{};
            if (!read_target_ctx(t.handle, target_is_64, false, ctx)) continue;
            t.frames = walk_stack(process, t.tid, ctx, ctx.ip);
        }
        add(t.tid, t.frames);
    }
    return result;
}

std::span<const StepFrame> LiveDebugEngine::thread_stack(uint32_t tid) const {
    if (tid == pending_thread) return planner.frames;
    for (const auto& t : held_threads) if (t.tid == tid) return t.frames;
    return {};
}

bool LiveDebugEngine::clear_temporary(HANDLE process) {
    step_mode = 0u;
    for (auto& b : breaks) {
        b.temporary = false;
        if (b.armed && !b.persistent) {
            if (!write_mem(process, b.at, &b.original, 1)) return false;
            b.armed = false;
        }
    }
    return true;
}

bool LiveDebugEngine::plan_step(HANDLE process, DWORD tid, uint32_t mode) {
    if (stage != 4u || pending == 0u || tid != pending_thread || mode < 1u || mode > 3u)
        return false;
    if (planner.frames.empty() || planner.frames[0].handler == 0u) return false;
    step_mode = mode;
    step_frame = planner.frames.front().frame;
    step_thread = tid;

    planner.blocked.clear();
    for (const auto& bp : breaks) {
        if (bp.armed || bp.persistent) {
            for (const auto& pt : payload.points) {
                if (code_base + pt.code == bp.at) {
                    planner.blocked.push_back({pt.handler, pt.source});
                }
            }
        }
    }
    if (!planner.plan(mode)) return false;
    for (const auto& tgt : planner.targets) {
        const int pidx = find_point(tgt.handler, tgt.source);
        if (pidx < 0) return false;
        const uint64_t at = code_base + payload.points[static_cast<size_t>(pidx)].code;
        size_t bi = 0;
        for (; bi < breaks.size(); ++bi) {
            if (breaks[bi].at == at) break;
        }
        if (bi == breaks.size()) {
            LiveBreakpoint b{};
            b.at = at;
            b.temporary = true;
            if (!read_mem(process, at, &b.original, 1) || b.original == 0xCCu) return false;
            breaks.push_back(b);
        } else {
            breaks[bi].temporary = true;
        }
        if (at != pending && !breaks[bi].armed) {
            const uint8_t cc = 0xCCu;
            if (!write_mem(process, at, &cc, 1)) return false;
            breaks[bi].armed = true;
        }
    }
    return true;
}

// 返回值：0=非源码断点, 1=已完成重装/继续, 2=命中源码断点暂停, -1=致命错误
int LiveDebugEngine::handle_hit(HANDLE process, HANDLE thread, DWORD pid, DWORD tid, uint64_t address,
                                DWORD norm_code, RawDebugPoint& out_point, bool& out_is_temp_only) {
    out_is_temp_only = false;
    if (norm_code == EXCEPTION_SINGLE_STEP && pending != 0u && pending_thread == tid) {
        for (auto& b : breaks) {
            if (b.at == pending && (b.persistent || b.temporary)) {
                const uint8_t cc = 0xCCu;
                if (!write_mem(process, pending, &cc, 1)) return -1;
                b.armed = true;
            }
        }
        TargetCtx ctx{};
        if (!read_target_ctx(thread, target_is_64, false, ctx)) return -1;
        if (!write_target_control(thread, target_is_64, ctx.ip, ctx.flags & ~0x100u))
            return -1;
        pending = 0u;
        release_threads();
        return 1;
    }
    if (norm_code != EXCEPTION_BREAKPOINT) return 0;

    for (auto& b : breaks) {
        if (b.at == address && b.armed) {
            TargetCtx ctx{};
            if (!read_target_ctx(thread, target_is_64, false, ctx) ||
                !write_mem(process, address, &b.original, 1)) {
                return -1;
            }
            const bool is_caller_frame = planner.frames.size() > 1 &&
                std::find_if(planner.frames.begin() + 1, planner.frames.end(),
                    [&](const auto& f) { return f.frame == ctx.bp; }) != planner.frames.end();
            const bool stop_here =
                b.persistent ||
                (b.temporary && tid == step_thread &&
                 (step_mode == 1u || (step_mode == 2u && ctx.bp == step_frame) || is_caller_frame));
            out_is_temp_only = (!b.persistent && b.temporary);

            if (!hold_other_threads(pid, tid)) return -1;
            if (!write_target_control(thread, target_is_64, address, ctx.flags | 0x100u))
                return -1;
            b.armed = false;
            pending = address;
            pending_thread = tid;

            if (!stop_here) return 1;
            if (!clear_temporary(process)) return -1;
            for (const auto& pt : payload.points) {
                if (code_base + pt.code == address) {
                    out_point = pt;
                    return 2;
                }
            }
            return -1;
        }
    }
    return 0;
}

} // namespace debug_detail

using debug_detail::close_handle_safe;
using debug_detail::make_debug_environment;
using debug_detail::utf8_to_wide_win;

void IdeDebugSession::Impl::apply_pending_binds(WorkerRequest& r, HANDLE process) {
    std::vector<BindCmd> cmds;
    {
        std::lock_guard<std::mutex> lk(mu);
        cmds.swap(pending_binds);
    }
    for (const auto& c : cmds) {
        if (!r.engine.bind(process, c.handler, c.source, c.enabled) && c.enabled) {
            post_output("源码断点没有对应的可执行机器码映射，已跳过。", false);
        }
    }
}

void IdeDebugSession::Impl::release_handles() {
    close_handle_safe(thread_handle);
    close_handle_safe(stop_event);
    close_handle_safe(ready_event);
    close_handle_safe(resume_event);
}

#endif // _WIN32


bool IdeDebugSession::Impl::start_local(const DebugStartOptions& opts, std::string& out_error) {
    out_error.clear();
#ifndef _WIN32
    (void)opts;
    out_error = "当前平台暂未接入源码级单步调试器（Windows 支持 x86/x64 原生源码调试）。";
    return false;
#else
    if (active.load()) {
        out_error = "已有调试会话正在运行。";
        return false;
    }
    (void)stop_session();

    if (opts.executable_utf8.empty()) {
        out_error = "调试可执行文件路径为空。";
        return false;
    }

    auto req = std::make_unique<WorkerRequest>();
    req->self = this;
    req->executable = utf8_to_wide_win(opts.executable_utf8);
    req->working_dir = utf8_to_wide_win(opts.working_dir_utf8);
    req->args.reserve(opts.args_utf8.size());
    for (const auto& a : opts.args_utf8) {
        req->args.push_back(utf8_to_wide_win(a));
    }
    req->new_console = opts.new_console;
    if (!make_debug_environment(opts.source_path_utf8, req->environment)) {
        out_error = "无法读取调试进程所需的环境变量。";
        return false;
    }

    // 1) 加载 .debug.bin 映射
    if (!opts.payload_path_utf8.empty()) {
        if (!req->engine.payload.load_file(opts.payload_path_utf8, out_error)) {
            return false;
        }
    }

    // 2) 解析 snapshot.e，构建步进规划表与变量/子程序声明索引
    if (!opts.snapshot_path_utf8.empty()) {
        auto loaded = eobjparse::LoadProjectFile(utf8_to_fs_path(opts.snapshot_path_utf8));
        if (!loaded) {
            out_error = "无法解析调试快照工程：" + loaded.error().message;
            return false;
        }
        const auto& proj = *loaded;
        req->load(proj);
        for (const auto& h : proj.program.handlers) {
            debug_detail::StepSource ss;
            ss.id = h.id;
            ss.code.assign(h.code.statements.data(), h.code.statements.data() + h.code.statements.size());
            ss.regions.assign(h.code.blocks.data(), h.code.blocks.data() + h.code.blocks.size());
            ss.enter = true;
            if (auto ait = req->asm_names.find(h.assembly); ait != req->asm_names.end()) {
                if (ait->second.starts_with("_模块_")) ss.enter = false;
            }
            for (const auto& pt : req->engine.payload.points) {
                if (pt.handler == h.id) ss.mapped.push_back(pt.source);
            }
            req->engine.planner.sources.push_back(std::move(ss));
        }
    }

    prepare(opts, req->engine.payload.points, true);

    stop_event   = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
    ready_event  = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
    resume_event = ::CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!stop_event || !ready_event || !resume_event) {
        release_handles();
        out_error = "无法创建调试同步事件对象。";
        return false;
    }

    start_error = 0;
    activate();

    WorkerRequest* raw_req = req.release();
    thread_handle = ::CreateThread(nullptr, 0, &Impl::worker_proc, raw_req, 0, nullptr);
    if (!thread_handle) {
        delete raw_req;
        active.store(false);
        release_handles();
        out_error = "无法启动调试工作线程。";
        return false;
    }

    const DWORD ready_res = ::WaitForSingleObject(ready_event, 5000);
    if (ready_res != WAIT_OBJECT_0 || start_error != 0u) {
        const DWORD err = start_error;
        (void)stop_session();
        out_error = "启动调试目标失败（错误码 " + std::to_string(err) + "）。";
        return false;
    }

    post_state(false);
    return true;
#endif
}

} // namespace easycore_ide::core
