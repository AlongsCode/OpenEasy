// Windows 支持库沙盒桥接客户端：进程管理、NamedPipe/Shm 传输、线协议解码与崩溃自愈

#ifdef _WIN32

#include "fne_bridge_internal.hpp"

#include "edk/form_layout.hpp"
#include "platform/ec_platform.h"

#include <cctype>
#include <cstring>
#include <cwchar>
#include <filesystem>

namespace easycore_ide {

namespace fne_host_detail {

std::wstring utf8_to_wide(std::string_view s) {
    if (s.empty()) return {};
    const int n = ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(static_cast<size_t>(n), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::string wide_to_utf8(std::wstring_view w) {
    if (w.empty()) return {};
    const int n = ::WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()),
                                        nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string s(static_cast<size_t>(n), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::string to_lower_hex(std::string s) {
    for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

std::string sha256_file(const std::string& path_utf8) {
    char hex65[65]{};
    if (ec_sha256_file_hex(path_utf8.c_str(), hex65)) return to_lower_hex(std::string(hex65));
    return {};
}

bool read_exact(HANDLE h, void* buf, size_t n) {
    auto* p = static_cast<uint8_t*>(buf);
    size_t got = 0;
    while (got < n) {
        DWORD chunk = 0;
        if (!::ReadFile(h, p + got, static_cast<DWORD>(n - got), &chunk, nullptr) || chunk == 0)
            return false;
        got += chunk;
    }
    return true;
}

bool write_exact(HANDLE h, const void* buf, size_t n) {
    const auto* p = static_cast<const uint8_t*>(buf);
    size_t sent = 0;
    while (sent < n) {
        DWORD chunk = 0;
        if (!::WriteFile(h, p + sent, static_cast<DWORD>(n - sent), &chunk, nullptr) || chunk == 0)
            return false;
        sent += chunk;
    }
    return true;
}

bool read_lib_summary(fb::WireReader& rd, FneLibrarySummary& out, bool authorized) {
    out.file_name = rd.str();
    out.path_utf8 = rd.str();
    out.name = rd.str();
    out.guid = rd.str();
    out.explain = rd.str();
    out.major_ver = rd.i32();
    out.minor_ver = rd.i32();
    out.language = static_cast<abi::lang>(rd.u32());
    out.cmd_count = rd.i32();
    out.type_count = rd.i32();
    out.const_count = rd.i32();
    out.supports_cwnd_notify = rd.b();
    const uint32_t cat_n = rd.u32();
    out.categories.clear();
    out.categories.reserve(cat_n);
    for (uint32_t i = 0; i < cat_n && rd.ok(); ++i) out.categories.push_back(rd.str());
    const uint32_t wu_n = rd.u32();
    out.win_units.clear();
    out.win_units.reserve(wu_n);
    for (uint32_t i = 0; i < wu_n && rd.ok(); ++i) {
        FneUnitTypeInfo u;
        u.data_type = rd.u32();
        u.name = rd.str();
        u.english_name = rd.str();
        u.explain = rd.str();
        u.is_container = rd.b();
        u.is_window = rd.b();
        u.property_count = rd.i32();
        u.event_count = rd.i32();
        out.win_units.push_back(std::move(u));
    }
    if (!rd.ok()) return false;
    // 向后兼容扩展尾段：每组件 1 字节位标志（bit0=FunctionProvider，bit1=TabUnit）
    if (rd.remaining() >= wu_n) {
        for (uint32_t i = 0; i < wu_n; ++i) {
            const uint8_t fl = rd.u8();
            out.win_units[i].is_function_provider = (fl & 0x01u) != 0;
            out.win_units[i].is_tab_unit = (fl & 0x02u) != 0;
        }
    }
    out.os_mask = rd.remaining() >= 4 ? core::library_os_mask(rd.u32()) : 0u;
    if (rd.remaining() >= 8) {
        out.ext_os_mask = rd.u64();
    } else if (out.os_mask != 0u) {
        out.ext_os_mask = edk::platform::from_legacy_bits(out.os_mask);
    } else {
        out.ext_os_mask = 0ull;
    }
    out.win_unit_count = static_cast<int32_t>(out.win_units.size());
    out.loaded = true;
    out.is_com = false;
    out.binary_authorized = authorized;
    out.error.clear();
    return true;
}

bool read_live_units(fb::WireReader& rd, uint32_t& out_form_id, int32_t& out_w, int32_t& out_h,
                     std::vector<FneLiveUnit>& out_units) {
    out_form_id = rd.u32();
    out_w = rd.i32();
    out_h = rd.i32();
    const uint32_t n = rd.u32();
    std::vector<FneLiveUnit> parsed;
    parsed.reserve(n);
    for (uint32_t i = 0; i < n && rd.ok(); ++i) {
        FneLiveUnit u;
        u.id = rd.u32();
        u.parent_id = rd.u32();
        u.data_type = rd.u32();
        u.name = rd.str();
        u.type_name = rd.str();
        u.left = rd.i32();
        u.top = rd.i32();
        u.width = rd.i32();
        u.height = rd.i32();
        u.z_order = i;
        parsed.push_back(std::move(u));
    }
    if (!rd.ok()) return false;
    if (rd.remaining() >= static_cast<size_t>(n) * 4u) {
        for (uint32_t i = 0; i < n && rd.ok(); ++i) {
            parsed[i].z_order = rd.u32();
        }
    }
    if (rd.ok() && rd.remaining() >= static_cast<size_t>(n)) {
        for (uint32_t i = 0; i < n && rd.ok(); ++i) {
            parsed[i].design_visible = (rd.u8() != 0u);
        }
    }
    if (!rd.ok()) return false;
    out_units = std::move(parsed);
    return true;
}

void read_tab_child_ids_trailer(fb::WireReader& rd,
                                std::vector<core::FormUnitSnapshot>& out_units) {
    if (!rd.ok() || rd.remaining() < 4u) return;
    const uint32_t tab_cnt = rd.u32();
    if (!rd.ok() || tab_cnt > out_units.size()) return;
    for (uint32_t t = 0; t < tab_cnt && rd.ok(); ++t) {
        const uint32_t uidx = rd.u32();
        const uint32_t ccnt = rd.u32();
        if (!rd.ok() || ccnt > 65536u) break;
        std::vector<uint32_t> cids;
        cids.reserve(ccnt);
        for (uint32_t k = 0; k < ccnt && rd.ok(); ++k) {
            cids.push_back(rd.u32());
        }
        if (rd.ok() && uidx < out_units.size()) {
            out_units[uidx].has_tab_child_ids = true;
            out_units[uidx].child_ids = std::move(cids);
        }
    }
}

bool read_property_list(fb::WireReader& rd, std::vector<FnePropertyItem>& out) {
    out.clear();
    const uint32_t n = rd.u32();
    if (!rd.ok()) return false;
    out.reserve(n);
    for (uint32_t i = 0; i < n && rd.ok(); ++i) {
        FnePropertyItem it{};
        it.index = rd.i32();
        it.kind = static_cast<abi::PropertyKind>(static_cast<int16_t>(rd.u16()));
        it.state = rd.u16();
        it.name = rd.str();
        it.description = rd.str();
        it.value_utf8 = rd.str();
        it.color_argb = rd.u32();
        const uint32_t ch_n = rd.u32();
        it.choices.reserve(ch_n);
        for (uint32_t k = 0; k < ch_n && rd.ok(); ++k) it.choices.push_back(rd.str());
        const uint32_t cv_n = rd.u32();
        it.choice_values.reserve(cv_n);
        for (uint32_t k = 0; k < cv_n && rd.ok(); ++k) it.choice_values.push_back(rd.i32());
        it.is_customize = rd.b();
        it.is_readonly = rd.b();
        it.extra_utf8 = rd.str();
        out.push_back(std::move(it));
    }
    return rd.ok();
}

uint8_t detect_pe_bitness(const std::string& path_utf8) {
    if (path_utf8.empty()) return 0;
    const std::wstring wpath = utf8_to_wide(path_utf8);
    if (wpath.empty()) return 0;
    HANDLE h = ::CreateFileW(wpath.c_str(), GENERIC_READ,
                             FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                             nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return 0;
    uint8_t dos[64]{};
    DWORD rd = 0;
    uint8_t result = 0;
    if (::ReadFile(h, dos, sizeof(dos), &rd, nullptr) && rd == sizeof(dos) &&
        dos[0] == 'M' && dos[1] == 'Z') {
        uint32_t pe_off = 0;
        std::memcpy(&pe_off, dos + 0x3C, sizeof(pe_off));
        if (pe_off >= 0x40u && pe_off < 16u * 1024u * 1024u) {
            LARGE_INTEGER pos{};
            pos.QuadPart = static_cast<LONGLONG>(pe_off);
            if (::SetFilePointerEx(h, pos, nullptr, FILE_BEGIN)) {
                uint8_t pe_hdr[6]{};
                if (::ReadFile(h, pe_hdr, sizeof(pe_hdr), &rd, nullptr) && rd == sizeof(pe_hdr) &&
                    pe_hdr[0] == 'P' && pe_hdr[1] == 'E' && pe_hdr[2] == 0 && pe_hdr[3] == 0) {
                    uint16_t machine = 0;
                    std::memcpy(&machine, pe_hdr + 4, sizeof(machine));
                    if (machine == IMAGE_FILE_MACHINE_AMD64) result = 64u;
                    else if (machine == IMAGE_FILE_MACHINE_I386) result = 32u;
                }
            }
        }
    }
    ::CloseHandle(h);
    return result;
}

std::wstring locate_bridge_exe_wide(uint8_t target_bitness) {
    namespace fs = std::filesystem;
    const bool is64 = (target_bitness == 64u);
    const wchar_t* exe_name = is64 ? L"easy_fne_host64.exe" : L"easy_fne_host32.exe";
    const wchar_t* env_name = is64 ? L"EASY_FNE_HOST64" : L"EASY_FNE_HOST32";
    const wchar_t* build_sub = is64 ? L"build-fne-host64" : L"build-fne-host32";
    const wchar_t* ide_sub = is64 ? L"build-x64" : L"build-x86";

    wchar_t exe_buf[MAX_PATH]{};
    ::GetModuleFileNameW(nullptr, exe_buf, MAX_PATH);
    const fs::path exe_dir = fs::path(exe_buf).parent_path();

    std::vector<fs::path> candidates;
    wchar_t env_buf[4096]{};
    const DWORD env_len = ::GetEnvironmentVariableW(env_name, env_buf, 4096);
    if (env_len > 0 && env_len < 4096) candidates.emplace_back(env_buf);
    candidates.push_back(exe_dir / exe_name);
    candidates.push_back(exe_dir.parent_path() / build_sub / exe_name);
    candidates.push_back(exe_dir.parent_path() / ide_sub / exe_name);
    candidates.push_back(exe_dir.parent_path() / exe_name);
    candidates.push_back(exe_dir.parent_path().parent_path() / L"ide_algui" / build_sub / exe_name);
    candidates.push_back(exe_dir.parent_path().parent_path() / L"ide_algui" / ide_sub / exe_name);

    std::error_code ec;
    for (const auto& c : candidates) {
        if (fs::is_regular_file(c, ec) && !ec) return c.wstring();
    }
    return {};
}

} // namespace fne_host_detail

using namespace fne_host_detail;

FneBridgeImpl::~FneBridgeImpl() {
    shutdown(true);
}

bool FneBridgeImpl::start_process(uint8_t target_bitness, std::string& out_error,
                                  bool is_probe_only, DWORD timeout_ms,
                                  const std::atomic<bool>* cancel) {
    shutdown(false);
    probe_only = is_probe_only;
    rpc_timeout_ms = timeout_ms;
    cancel_flag = cancel;
    ui_isolated = false;
    const uint8_t bits = (target_bitness == 64u) ? 64u : 32u;
    const std::wstring exe = locate_bridge_exe_wide(bits);
    if (exe.empty()) {
        out_error = "未找到 " + std::to_string(bits) + " 位沙盒宿主 easy_fne_host" +
                    std::to_string(bits) + ".exe";
        return false;
    }
    const DWORD pid = ::GetCurrentProcessId();
    const uint32_t inst = ++instance_seq;
    const std::wstring bits_w = (bits == 64u) ? L"64" : L"32";
    const std::wstring kind_w = is_probe_only ? L"probe" : L"host";
    const std::wstring pipe_name =
        L"\\\\.\\pipe\\easycore_fne_" + kind_w + bits_w + L"_" + std::to_wstring(pid) + L"_" + std::to_wstring(inst);
    const std::wstring shm_name =
        L"Local\\easycore_fne_shm" + bits_w + L"_" + std::to_wstring(pid) + L"_" + std::to_wstring(inst);

    shm = ::CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, fb::kShmMaxBytes, shm_name.c_str());
    if (!shm) {
        out_error = "创建共享内存帧缓冲失败";
        return false;
    }
    if (!is_probe_only) {
        shm_base = static_cast<uint8_t*>(::MapViewOfFile(shm, FILE_MAP_ALL_ACCESS, 0, 0, fb::kShmMaxBytes));
        if (!shm_base) {
            out_error = "映射共享内存帧缓冲失败";
            shutdown(false);
            return false;
        }
    }
    pipe = ::CreateNamedPipeW(
        pipe_name.c_str(), PIPE_ACCESS_DUPLEX,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
        1, 262144, 262144, 5000, nullptr);
    if (pipe == INVALID_HANDLE_VALUE) {
        out_error = "创建 NamedPipe 失败";
        shutdown(false);
        return false;
    }

    // JobObject 沙盒限制：随宿主退出、512MB 单进程内存上限；
    // 探测沙盒严格禁止派生子进程（ACTIVE_PROCESS=1）及访问宿主剪贴板/桌面；
    // 交互设计宿主仅加载用户已授信支持库，放宽至有界上限（ACTIVE_PROCESS=16），
    // 以支持第三方支持库外部属性编辑器（如 ExuiAttributeEditor.exe）受控启动并在宿主退出时一并回收。
    sandboxed = false;
    job = ::CreateJobObjectW(nullptr, nullptr);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli{};
        jeli.BasicLimitInformation.LimitFlags =
            JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE |
            JOB_OBJECT_LIMIT_ACTIVE_PROCESS |
            JOB_OBJECT_LIMIT_PROCESS_MEMORY;
        jeli.BasicLimitInformation.ActiveProcessLimit = is_probe_only ? 1u : 16u;
        jeli.ProcessMemoryLimit = static_cast<SIZE_T>(is_probe_only ? 512u : 1024u) * 1024u * 1024u;
        if (::SetInformationJobObject(job, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli))) {
            sandboxed = true;
        }
        if (is_probe_only) {
            JOBOBJECT_BASIC_UI_RESTRICTIONS jui{};
            jui.UIRestrictionsClass =
                JOB_OBJECT_UILIMIT_READCLIPBOARD |
                JOB_OBJECT_UILIMIT_WRITECLIPBOARD |
                JOB_OBJECT_UILIMIT_SYSTEMPARAMETERS |
                JOB_OBJECT_UILIMIT_DISPLAYSETTINGS |
                JOB_OBJECT_UILIMIT_DESKTOP |
                JOB_OBJECT_UILIMIT_EXITWINDOWS |
                JOB_OBJECT_UILIMIT_HANDLES;
            if (::SetInformationJobObject(job, JobObjectBasicUIRestrictions, &jui, sizeof(jui))) {
                ui_isolated = true;
            }
        }
    }

    std::wstring launch_exe = exe;
    bool staged_exe_dir = false;
    if (!is_probe_only) {
        // 为交互式设计宿主准备独立临时运行目录（仅含宿主可执行文件硬链接/拷贝），
        // 使依赖 <宿主运行目录>\lib\<库名>\... 的第三方支持库插件（如 ExuiPlugin.dll ->
        // ExuiAttributeEditor.exe）可在任意支持库目录布局（libs/、libs/<pkg>/native/win32/、
        // 外置 lib/、工程目录）及只读安装目录下零污染解析伴生编辑器。
        wchar_t tmp_buf[MAX_PATH]{};
        const DWORD tmp_len = ::GetTempPathW(MAX_PATH, tmp_buf);
        if (tmp_len > 0 && tmp_len < MAX_PATH) {
            namespace fs = std::filesystem;
            const fs::path run_dir = fs::path(tmp_buf) /
                (L"easy_fne_run_" + std::to_wstring(pid) + L"_" + std::to_wstring(inst));
            if (::CreateDirectoryW(run_dir.c_str(), nullptr) || ::GetLastError() == ERROR_ALREADY_EXISTS) {
                const fs::path dst_exe = run_dir / fs::path(exe).filename();
                if (::CreateHardLinkW(dst_exe.c_str(), exe.c_str(), nullptr) != FALSE ||
                    ::CopyFileW(exe.c_str(), dst_exe.c_str(), FALSE) != FALSE) {
                    staged_run_dir = run_dir.wstring();
                    staged_exe_path = dst_exe.wstring();
                    launch_exe = staged_exe_path;
                    staged_exe_dir = true;
                } else {
                    ::RemoveDirectoryW(run_dir.c_str());
                }
            }
        }
    }

    std::wstring cmd = L"\"" + launch_exe + L"\" --pipe \"" + pipe_name + L"\" --shm \"" + shm_name + L"\"";
    if (staged_exe_dir) {
        cmd += L" --staged-exe-dir";
    }
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    bool created = false;

    // 优先用降权 RestrictedToken（剥离管理员/高权限特权）+ CREATE_SUSPENDED 启动，
    // 在主线程恢复执行前挂入 JobObject，杜绝沙盒生效前的 TOCTOU 竞争窗口。
    HANDLE cur_tok = nullptr;
    HANDLE restricted_tok = nullptr;
    if (::OpenProcessToken(::GetCurrentProcess(),
                           TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY | TOKEN_QUERY, &cur_tok)) {
        if (::CreateRestrictedToken(cur_tok, DISABLE_MAX_PRIVILEGE, 0, nullptr, 0, nullptr, 0, nullptr,
                                    &restricted_tok)) {
            created = ::CreateProcessAsUserW(
                restricted_tok, nullptr, cmd.data(), nullptr, nullptr, FALSE,
                CREATE_SUSPENDED | CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi) != FALSE;
            ::CloseHandle(restricted_tok);
        }
        ::CloseHandle(cur_tok);
    }
    if (!created) {
        created = ::CreateProcessW(
            nullptr, cmd.data(), nullptr, nullptr, FALSE,
            CREATE_SUSPENDED | CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi) != FALSE;
    }
    if (!created) {
        out_error = "启动 " + std::to_string(bits) + " 位沙盒宿主失败 (err=" +
                    std::to_string(::GetLastError()) + ")";
        shutdown(false);
        return false;
    }
    if (job) {
        if (!::AssignProcessToJobObject(job, pi.hProcess)) {
            sandboxed = false;
        }
    }
    ::ResumeThread(pi.hThread);
    ::CloseHandle(pi.hThread);
    child_proc = pi.hProcess;
    child_pid = pi.dwProcessId;
    host_bitness = bits;

    DWORD connect_timeout = rpc_timeout_ms;
#ifdef EASY_FNE_METADATA_ONLY
    if (connect_timeout == 0) connect_timeout = 15000u;
#endif
    if (connect_timeout > 0 || cancel_flag) {
        if (!timed_call(connect_timeout, [&] {
                return ::ConnectNamedPipe(pipe, nullptr) || ::GetLastError() == ERROR_PIPE_CONNECTED;
            }, &out_error, "等待隔离沙盒连入管道超时")) {
            if (out_error.empty()) out_error = "等待 " + std::to_string(bits) + " 位沙盒宿主连入管道失败";
            shutdown(false);
            return false;
        }
    } else {
        if (!::ConnectNamedPipe(pipe, nullptr) && ::GetLastError() != ERROR_PIPE_CONNECTED) {
            out_error = "等待 " + std::to_string(bits) + " 位沙盒设计宿主连入管道失败";
            shutdown(false);
            return false;
        }
    }
    pipe_broken = false;
    return true;
}

bool FneBridgeImpl::call_raw_unlocked(fb::RpcOp op, const void* payload, uint32_t payload_bytes,
                                      fb::RpcReplyHeader& rep_hdr, std::vector<uint8_t>& rep_payload,
                                      std::string* out_err) {
    pipe_broken = false;
    if (pipe == INVALID_HANDLE_VALUE) {
        pipe_broken = true;
        if (out_err) *out_err = "沙盒桥接管道未连接";
        return false;
    }
    fb::RpcRequestHeader hdr{fb::kRpcMagic, static_cast<uint32_t>(op), seq++, payload_bytes};
    if (!write_exact(pipe, &hdr, sizeof(hdr))) {
        pipe_broken = true;
        if (out_err) *out_err = "写入桥接请求失败（沙盒进程可能已退出）";
        return false;
    }
    if (payload_bytes > 0 && payload && !write_exact(pipe, payload, payload_bytes)) {
        pipe_broken = true;
        if (out_err) *out_err = "写入桥接负载失败";
        return false;
    }
    if (!read_exact(pipe, &rep_hdr, sizeof(rep_hdr)) || rep_hdr.magic != fb::kRpcMagic) {
        pipe_broken = true;
        if (out_err) *out_err = "读取桥接响应失败（沙盒进程可能已崩溃）";
        return false;
    }
    rep_payload.resize(rep_hdr.payload_bytes);
    if (rep_hdr.payload_bytes > 0 && !read_exact(pipe, rep_payload.data(), rep_hdr.payload_bytes)) {
        pipe_broken = true;
        if (out_err) *out_err = "读取桥接负载失败";
        return false;
    }
    if (rep_hdr.status != 0) {
        if (out_err) {
            out_err->assign(reinterpret_cast<const char*>(rep_payload.data()), rep_payload.size());
        }
        return false;
    }
    return true;
}

bool FneBridgeImpl::call_raw(fb::RpcOp op, const void* payload, uint32_t payload_bytes,
                             fb::RpcReplyHeader& rep_hdr, std::vector<uint8_t>& rep_payload,
                             std::string* out_err, DWORD override_timeout_ms) {
    if (modal_rpc_active.load(std::memory_order_acquire)) {
        if (out_err) *out_err = "沙盒模态自定义对话框正在运行";
        return false;
    }
    DWORD eff_timeout = override_timeout_ms > 0 ? override_timeout_ms : rpc_timeout_ms;
#ifdef EASY_FNE_METADATA_ONLY
    if (eff_timeout == 0) eff_timeout = 15000u;
#endif
    if (eff_timeout > 0 || cancel_flag) {
        return timed_call(eff_timeout, [&] {
            return call_raw_unlocked(op, payload, payload_bytes, rep_hdr, rep_payload, out_err);
        }, out_err);
    }
    return call_raw_unlocked(op, payload, payload_bytes, rep_hdr, rep_payload, out_err);
}

namespace {

struct ChildModalEnumCtx {
    DWORD child_pid = 0;
    HWND  top_modal = nullptr;
};

BOOL CALLBACK find_child_modal_window_proc(HWND w, LPARAM lp) {
    auto* ctx = reinterpret_cast<ChildModalEnumCtx*>(lp);
    if (!ctx || !w || ctx->top_modal) return FALSE;
    if (!::IsWindowVisible(w) || !::IsWindowEnabled(w) || ::IsIconic(w)) return TRUE;
    DWORD pid = 0;
    ::GetWindowThreadProcessId(w, &pid);
    if (pid != ctx->child_pid) return TRUE;
    const DWORD style = static_cast<DWORD>(::GetWindowLongW(w, GWL_STYLE));
    if ((style & WS_CHILD) != 0) return TRUE;
    const DWORD ex_style = static_cast<DWORD>(::GetWindowLongW(w, GWL_EXSTYLE));
    if ((ex_style & (WS_EX_NOACTIVATE | WS_EX_TRANSPARENT)) != 0) return TRUE;
    wchar_t cls[64]{};
    ::GetClassNameW(w, cls, static_cast<int>(std::size(cls)));
    if (::_wcsicmp(cls, L"EasyCoreFneOffscreenHost") == 0 ||
        ::_wcsicmp(cls, L"EasyCoreFneProxyWatcher") == 0 ||
        ::_wcsicmp(cls, L"ComboLBox") == 0 ||
        ::_wcsicmp(cls, L"#32768") == 0 ||
        ::_wcsicmp(cls, L"SysShadow") == 0 ||
        ::_wcsicmp(cls, L"tooltips_class32") == 0) {
        return TRUE;
    }
    if (::_wcsicmp(cls, L"#32770") != 0 && (style & WS_CAPTION) == 0) return TRUE;
    ctx->top_modal = w;
    return FALSE;
}

void raise_child_modal_window(DWORD child_pid) {
    if (child_pid == 0) return;
    ::AllowSetForegroundWindow(child_pid);
    ::AllowSetForegroundWindow(ASFW_ANY);
    ChildModalEnumCtx ctx{child_pid, nullptr};
    ::EnumWindows(&find_child_modal_window_proc, reinterpret_cast<LPARAM>(&ctx));
    if (ctx.top_modal && ::IsWindow(ctx.top_modal)) {
        ::BringWindowToTop(ctx.top_modal);
        ::SetForegroundWindow(ctx.top_modal);
    }
}

} // namespace

bool FneBridgeImpl::call_raw_modal(fb::RpcOp op, const void* payload, uint32_t payload_bytes,
                                   HWND owner_hwnd,
                                   fb::RpcReplyHeader& rep_hdr, std::vector<uint8_t>& rep_payload,
                                   std::string* out_err) {
    if (modal_rpc_active.exchange(true, std::memory_order_acq_rel)) {
        if (out_err) *out_err = "已有模态自定义对话框正在运行";
        return false;
    }
    const bool valid_owner = (owner_hwnd && ::IsWindow(owner_hwnd));
    if (valid_owner && ::GetCapture() == owner_hwnd) {
        ::ReleaseCapture();
    }
    const bool was_enabled = valid_owner && (::IsWindowEnabled(owner_hwnd) != FALSE);
    if (was_enabled) {
        ::EnableWindow(owner_hwnd, FALSE);
    }

    HANDLE done_evt = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
    bool ok = false;
    std::thread worker([&]() {
        ok = call_raw_unlocked(op, payload, payload_bytes, rep_hdr, rep_payload, out_err);
        if (done_evt) ::SetEvent(done_evt);
    });

    if (done_evt) {
        for (;;) {
            const DWORD wait_res = ::MsgWaitForMultipleObjects(1, &done_evt, FALSE, INFINITE, QS_ALLINPUT);
            if (wait_res == WAIT_OBJECT_0) break;
            if (wait_res == WAIT_OBJECT_0 + 1) {
                MSG msg{};
                while (::PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                    if (msg.message == WM_QUIT) {
                        ::PostQuitMessage(static_cast<int>(msg.wParam));
                        break;
                    }
                    if (msg.message == WM_TIMER) {
                        continue;
                    }
                    // 用户点击被禁用的主 IDE 窗口或切回应用时，自动把沙盒中的模态属性窗口重新拉回最前
                    if (valid_owner && msg.hwnd == owner_hwnd &&
                        ((msg.message == WM_SETCURSOR &&
                          (HIWORD(msg.lParam) == WM_LBUTTONDOWN || HIWORD(msg.lParam) == WM_RBUTTONDOWN ||
                           HIWORD(msg.lParam) == WM_NCLBUTTONDOWN)) ||
                         (msg.message == WM_ACTIVATEAPP && msg.wParam != FALSE))) {
                        raise_child_modal_window(child_pid);
                    }
                    ::TranslateMessage(&msg);
                    ::DispatchMessageW(&msg);
                }
            } else {
                break;
            }
        }
    }
    worker.join();
    if (done_evt) ::CloseHandle(done_evt);
    modal_rpc_active.store(false, std::memory_order_release);

    if (valid_owner && ::IsWindow(owner_hwnd)) {
        if (was_enabled) ::EnableWindow(owner_hwnd, TRUE);
        ::SetActiveWindow(owner_hwnd);
        ::SetForegroundWindow(owner_hwnd);
    }
    return ok;
}

void FneBridgeImpl::shutdown(bool graceful) {
    if (pipe != INVALID_HANDLE_VALUE) {
        if (graceful && !pipe_broken) {
            fb::RpcReplyHeader rh{};
            std::vector<uint8_t> rp;
            const auto* prev_cancel = cancel_flag;
            cancel_flag = nullptr;
            call_raw(fb::RpcOp::Shutdown, nullptr, 0, rh, rp, nullptr, probe_only ? 500u : 0u);
            cancel_flag = prev_cancel;
        }
        ::DisconnectNamedPipe(pipe);
        ::CloseHandle(pipe);
        pipe = INVALID_HANDLE_VALUE;
    }
    if (child_proc) {
        if (::WaitForSingleObject(child_proc, graceful ? (probe_only ? 300 : 800) : 100) != WAIT_OBJECT_0) {
            ::TerminateProcess(child_proc, 1);
        }
        ::CloseHandle(child_proc);
        child_proc = nullptr;
    }
    child_pid = 0;
    host_bitness = 0;
    if (job) {
        ::CloseHandle(job);
        job = nullptr;
    }
    if (shm_base) {
        ::UnmapViewOfFile(shm_base);
        shm_base = nullptr;
    }
    if (shm) {
        ::CloseHandle(shm);
        shm = nullptr;
    }
    if (!staged_run_dir.empty()) {
        // 仅对直接子项调用 RemoveDirectoryW 解除目录联接，绝不递归遍历联接目标目录
        const std::wstring lib_dir = staged_run_dir + L"\\lib";
        WIN32_FIND_DATAW fd{};
        HANDLE hfind = ::FindFirstFileW((lib_dir + L"\\*").c_str(), &fd);
        if (hfind != INVALID_HANDLE_VALUE) {
            do {
                if (std::wcscmp(fd.cFileName, L".") == 0 || std::wcscmp(fd.cFileName, L"..") == 0) continue;
                const std::wstring child = lib_dir + L"\\" + fd.cFileName;
                if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
                    ::RemoveDirectoryW(child.c_str());
                } else {
                    ::DeleteFileW(child.c_str());
                }
            } while (::FindNextFileW(hfind, &fd));
            ::FindClose(hfind);
        }
        ::RemoveDirectoryW(lib_dir.c_str());
        if (!staged_exe_path.empty()) {
            ::DeleteFileW(staged_exe_path.c_str());
        }
        ::RemoveDirectoryW(staged_run_dir.c_str());
        staged_run_dir.clear();
        staged_exe_path.clear();
    }
}

bool EdkFneHost::recover_bridge_after_crash(std::string& out_error) {
    if (!bridge_ || bridge_->core_path_utf8.empty()) {
        out_error = "桥接未初始化";
        return false;
    }
    const std::string core_saved = bridge_->core_path_utf8;
    const auto saved_extras = active_extra_;
    const auto saved_forms = bridge_->forms;
    const uint32_t saved_active = form_id_;
    bridge_->shutdown(false);
    bridge_->forms.clear();
    bridge_->has_rendered_frame = false;
    if (!load_core_library(core_saved, out_error)) return false;
    for (const auto& kv : saved_extras) {
        fb::WireWriter w;
        w.u32(static_cast<uint32_t>(kv.first));
        w.str(kv.second.file_name);
        w.str(kv.second.path_utf8);
        fb::RpcReplyHeader exh{};
        std::vector<uint8_t> exp;
        bridge_->call_raw(fb::RpcOp::LoadLibrarySlot, w.data(), w.size(), exh, exp, nullptr);
    }
    alg_native_handle dummy{};
    for (const auto& kv : saved_forms) {
        if (kv.second.is_demo) {
            std::string ferr;
            (void)create_demo_form(dummy, kv.second.width, kv.second.height, kv.second.title, ferr);
        } else if (!kv.second.replay_form.units.empty()) {
            std::string ferr;
            (void)load_form_from_project(dummy, kv.second.replay_form, ferr);
        }
    }
    if (has_form(saved_active)) (void)set_active_form(saved_active);
    ++bridge_->recovery_count;
    return true;
}

bool EdkFneHost::simulate_bridge_crash_and_recover(std::string& out_error) {
    if (!bridge_ || !core_.loaded) {
        out_error = "桥接未初始化";
        return false;
    }
    // 1. 导出崩溃前当前所有打开窗体的实时快照（用于无损回放）
    std::vector<std::pair<uint32_t, eobjparse::sections::Form>> replay_list;
    const uint32_t saved_active = form_id_;
    for (auto& kv : bridge_->forms) {
        form_id_ = kv.first;
        live_units_ = kv.second.units;
        std::vector<core::FormUnitSnapshot> snaps;
        if (export_form_snapshot(snaps) && !snaps.empty()) {
            eobjparse::sections::Form f{};
            f.id = kv.first;
            f.name = kv.second.title;
            for (const auto& s : snaps) {
                eobjparse::sections::FormUnit fu{};
                fu.id = s.id;
                fu.dataType = s.data_type;
                fu.parent = s.parent_id;
                fu.name = s.name;
                fu.left = s.left;
                fu.top = s.top;
                fu.width = s.width;
                fu.height = s.height;
                fu.tag = s.tag;
                fu.flags = (s.visible ? static_cast<uint32_t>(edk::form::UnitFlag::Visible) : 0u) |
                           (s.disabled ? static_cast<uint32_t>(edk::form::UnitFlag::Disabled) : 0u);
                if (!s.cursor_data.empty()) fu.cursorData.assign(s.cursor_data.data(), s.cursor_data.size());
                if (!s.properties.empty()) fu.properties.assign(s.properties.data(), s.properties.size());
                if (s.has_tab_child_ids) {
                    for (uint32_t cid : s.child_ids) fu.childIds.push_back(cid);
                }
                f.units.push_back(std::move(fu));
            }
            replay_list.emplace_back(kv.first, std::move(f));
        }
    }
    form_id_ = saved_active;

    // 2. 向独立沙盒进程下发真实空指针崩溃（0xC0000005）
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    const bool unexpectedly_ok = bridge_->call_raw(fb::RpcOp::SimulateCrash, nullptr, 0, rh, rp, nullptr);
    if (unexpectedly_ok) {
        out_error = "预期沙盒子进程崩溃但未触发";
        return false;
    }

    // 3. 自动重启独立沙盒进程 + 重载核心库与全部已加载扩展支持库 + 无损重放全部设计窗体
    const std::string core_saved = bridge_->core_path_utf8;
    const auto saved_extras = active_extra_;
    bridge_->shutdown(false);
    bridge_->forms.clear();
    bridge_->has_rendered_frame = false;
    if (!load_core_library(core_saved, out_error)) return false;
    for (const auto& kv : saved_extras) {
        fb::WireWriter w;
        w.u32(static_cast<uint32_t>(kv.first));
        w.str(kv.second.file_name);
        w.str(kv.second.path_utf8);
        fb::RpcReplyHeader exh{};
        std::vector<uint8_t> exp;
        bridge_->call_raw(fb::RpcOp::LoadLibrarySlot, w.data(), w.size(), exh, exp, nullptr);
    }
    alg_native_handle dummy{};
    for (const auto& item : replay_list) {
        if (!load_form_from_project(dummy, item.second, out_error)) return false;
    }
    set_active_form(saved_active);
    ++bridge_->recovery_count;
    return true;
}

} // namespace easycore_ide

#endif // _WIN32
