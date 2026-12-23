#include "fne_sandbox_client.hpp"

#include <edk/lib_package.hpp>
#include "../../ide_algui/fne_bridge/fne_bridge_protocol.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <thread>
#include <vector>

namespace libview {

namespace {

// Self-contained RFC 6234 SHA-256 (zero external libs, cross-platform).
class Sha256 {
public:
    void update(const std::uint8_t* data, std::size_t len) noexcept {
        for (std::size_t i = 0; i < len; ++i) {
            buf_[buf_len_++] = data[i];
            if (buf_len_ == 64) {
                transform(buf_);
                bit_len_ += 512;
                buf_len_ = 0;
            }
        }
    }

    std::string final_hex() {
        const std::uint64_t total_bits = bit_len_ + static_cast<std::uint64_t>(buf_len_) * 8ull;
        buf_[buf_len_++] = 0x80u;
        if (buf_len_ > 56) {
            while (buf_len_ < 64) buf_[buf_len_++] = 0u;
            transform(buf_);
            buf_len_ = 0;
        }
        while (buf_len_ < 56) buf_[buf_len_++] = 0u;
        for (int i = 7; i >= 0; --i) {
            buf_[buf_len_++] = static_cast<std::uint8_t>((total_bits >> (i * 8)) & 0xFFu);
        }
        transform(buf_);

        static constexpr char kHex[] = "0123456789abcdef";
        std::string out;
        out.reserve(64);
        for (int i = 0; i < 8; ++i) {
            for (int shift = 28; shift >= 0; shift -= 4) {
                out.push_back(kHex[(h_[i] >> shift) & 0xFu]);
            }
        }
        return out;
    }

private:
    static constexpr std::uint32_t rotr(std::uint32_t x, std::uint32_t n) noexcept {
        return (x >> n) | (x << (32u - n));
    }

    void transform(const std::uint8_t block[64]) noexcept {
        static constexpr std::uint32_t k[64] = {
            0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
            0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
            0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
            0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
            0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
            0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
            0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
            0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
        };
        std::uint32_t w[64];
        for (int i = 0; i < 16; ++i) {
            w[i] = (static_cast<std::uint32_t>(block[i * 4]) << 24) |
                   (static_cast<std::uint32_t>(block[i * 4 + 1]) << 16) |
                   (static_cast<std::uint32_t>(block[i * 4 + 2]) << 8) |
                   static_cast<std::uint32_t>(block[i * 4 + 3]);
        }
        for (int i = 16; i < 64; ++i) {
            const std::uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const std::uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        std::uint32_t a = h_[0], b = h_[1], c = h_[2], d = h_[3];
        std::uint32_t e = h_[4], f = h_[5], g = h_[6], h = h_[7];
        for (int i = 0; i < 64; ++i) {
            const std::uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            const std::uint32_t ch = (e & f) ^ ((~e) & g);
            const std::uint32_t t1 = h + S1 + ch + k[i] + w[i];
            const std::uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            const std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const std::uint32_t t2 = S0 + maj;
            h = g; g = f; f = e; e = d + t1;
            d = c; c = b; b = a; a = t1 + t2;
        }
        h_[0] += a; h_[1] += b; h_[2] += c; h_[3] += d;
        h_[4] += e; h_[5] += f; h_[6] += g; h_[7] += h;
    }

    std::uint32_t h_[8] = {
        0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
        0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u,
    };
    std::uint8_t  buf_[64]{};
    std::size_t   buf_len_ = 0;
    std::uint64_t bit_len_ = 0;
};

#ifdef _WIN32
bool pipe_write_exact(HANDLE h, const void* buf, std::size_t bytes) {
    const auto* p = static_cast<const std::uint8_t*>(buf);
    std::size_t off = 0;
    while (off < bytes) {
        DWORD written = 0;
        const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(bytes - off, 1024u * 1024u));
        if (!::WriteFile(h, p + off, chunk, &written, nullptr) || written == 0) return false;
        off += written;
    }
    return true;
}

bool pipe_read_exact(HANDLE h, void* buf, std::size_t bytes) {
    auto* p = static_cast<std::uint8_t*>(buf);
    std::size_t off = 0;
    while (off < bytes) {
        DWORD got = 0;
        const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(bytes - off, 1024u * 1024u));
        if (!::ReadFile(h, p + off, chunk, &got, nullptr) || got == 0) return false;
        off += got;
    }
    return true;
}
#endif

} // namespace

PeProbeInfo inspect_pe_file(const std::filesystem::path& path) {
    PeProbeInfo info{};
    std::error_code ec;
    info.bytes = std::filesystem::file_size(path, ec);
    if (ec || info.bytes < 64) return info;

    std::ifstream in(path, std::ios::binary);
    if (!in) return info;

    std::array<std::uint8_t, 64> dos{};
    in.read(reinterpret_cast<char*>(dos.data()), static_cast<std::streamsize>(dos.size()));
    if (in.gcount() != 64 || dos[0] != 'M' || dos[1] != 'Z') return info;

    std::uint32_t pe_off = 0;
    std::memcpy(&pe_off, dos.data() + 60, sizeof(pe_off));
    if (pe_off + 24 > info.bytes) return info;

    in.seekg(static_cast<std::streamoff>(pe_off), std::ios::beg);
    std::array<std::uint8_t, 24> pe{};
    in.read(reinterpret_cast<char*>(pe.data()), static_cast<std::streamsize>(pe.size()));
    if (in.gcount() != 24 || pe[0] != 'P' || pe[1] != 'E' || pe[2] != 0 || pe[3] != 0) {
        return info;
    }

    std::uint16_t machine = 0;
    std::memcpy(&machine, pe.data() + 4, sizeof(machine));
    info.valid_pe = true;
    switch (machine) {
        case 0x014Cu: info.bitness = 32; info.machine_name = "x86 (i386)"; break;
        case 0x8664u: info.bitness = 64; info.machine_name = "x64 (AMD64)"; break;
        case 0xAA64u: info.bitness = 64; info.machine_name = "ARM64"; break;
        case 0x01C4u: info.bitness = 32; info.machine_name = "ARM32"; break;
        default:      info.bitness = 0;  info.machine_name = "Unknown PE"; break;
    }
    return info;
}

std::string compute_file_sha256_hex(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    Sha256 sha;
    std::array<std::uint8_t, 65536> buf{};
    while (in) {
        in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
        const std::streamsize got = in.gcount();
        if (got > 0) sha.update(buf.data(), static_cast<std::size_t>(got));
    }
    return sha.final_hex();
}

std::filesystem::path find_fne_host_exe(const std::filesystem::path& exe_dir,
                                        std::uint32_t bitness) {
    namespace fs = std::filesystem;
    const std::string name = (bitness == 32u) ? "easy_fne_host32.exe" : "easy_fne_host64.exe";
    std::vector<fs::path> candidates;
    if (!exe_dir.empty()) {
        candidates.push_back(exe_dir / name);
        candidates.push_back(exe_dir.parent_path() / name);
        candidates.push_back(exe_dir.parent_path() / "bin" / name);
        candidates.push_back(exe_dir.parent_path().parent_path() / "bin" / name);
        if (bitness == 32u) {
            candidates.push_back(exe_dir.parent_path() / "build-x86" / name);
            candidates.push_back(exe_dir.parent_path().parent_path() / "ide_algui" / "build-x86" / name);
        } else {
            candidates.push_back(exe_dir.parent_path() / "build-x64" / name);
            candidates.push_back(exe_dir.parent_path().parent_path() / "ide_algui" / "build-x64" / name);
        }
    }
    std::error_code ec;
    const fs::path cwd = fs::current_path(ec);
    if (!ec) {
        candidates.push_back(cwd / "bin" / name);
        candidates.push_back(cwd / name);
        candidates.push_back(cwd / "ide_algui" / (bitness == 32u ? "build-x86" : "build-x64") / name);
    }
    for (const auto& c : candidates) {
        std::error_code fec;
        if (fs::is_regular_file(c, fec) && !fec) return fs::weakly_canonical(c, fec);
    }
    return {};
}

SandboxProbeResult probe_fne_in_sandbox(const std::filesystem::path& fne_path,
                                        const std::filesystem::path& exe_dir,
                                        bool pretty_json,
                                        std::uint32_t timeout_ms) {
    SandboxProbeResult res{};
#ifndef _WIN32
    (void)fne_path; (void)exe_dir; (void)pretty_json; (void)timeout_ms;
    res.error = "当前平台不支持 Windows .fne 隔离沙盒探测";
    return res;
#else
    namespace fb = easycore_ide::fne_bridge;
    const PeProbeInfo pe = inspect_pe_file(fne_path);
    if (!pe.valid_pe || (pe.bitness != 32u && pe.bitness != 64u)) {
        res.error = "目标文件不是有效的 32 位或 64 位 Windows PE (.fne/.fnl) 二进制";
        return res;
    }
    res.bitness = pe.bitness;

    const std::filesystem::path host_exe = find_fne_host_exe(exe_dir, pe.bitness);
    if (host_exe.empty()) {
        res.error = "未找到 " + std::to_string(pe.bitness) + " 位隔离沙盒宿主 (easy_fne_host" +
                    std::to_string(pe.bitness) + ".exe)";
        return res;
    }

    static std::atomic<std::uint64_t> s_seq{1};
    const std::uint64_t id = s_seq.fetch_add(1, std::memory_order_relaxed);
    const DWORD pid = ::GetCurrentProcessId();
    wchar_t pipe_w[128]{};
    wchar_t shm_w[128]{};
    std::swprintf(pipe_w, std::size(pipe_w), L"\\\\.\\pipe\\easylibview_%lu_%llu",
                  static_cast<unsigned long>(pid), static_cast<unsigned long long>(id));
    std::swprintf(shm_w, std::size(shm_w), L"Local\\easylibview_shm_%lu_%llu",
                  static_cast<unsigned long>(pid), static_cast<unsigned long long>(id));

    HANDLE pipe = ::CreateNamedPipeW(
        pipe_w, PIPE_ACCESS_DUPLEX,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
        1, 256 * 1024, 256 * 1024, 5000, nullptr);
    if (pipe == INVALID_HANDLE_VALUE) {
        res.error = "创建沙盒命名管道失败 (err=" + std::to_string(::GetLastError()) + ")";
        return res;
    }

    HANDLE shm = ::CreateFileMappingW(
        INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, fb::kShmMaxBytes, shm_w);
    if (!shm) {
        ::CloseHandle(pipe);
        res.error = "创建沙盒共享内存失败 (err=" + std::to_string(::GetLastError()) + ")";
        return res;
    }

    HANDLE job = ::CreateJobObjectW(nullptr, nullptr);
    bool isolated = false;
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli{};
        jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (::SetInformationJobObject(job, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli))) {
            isolated = true;
        }
        JOBOBJECT_BASIC_UI_RESTRICTIONS jui{};
        jui.UIRestrictionsClass =
            JOB_OBJECT_UILIMIT_READCLIPBOARD |
            JOB_OBJECT_UILIMIT_WRITECLIPBOARD |
            JOB_OBJECT_UILIMIT_SYSTEMPARAMETERS |
            JOB_OBJECT_UILIMIT_DISPLAYSETTINGS |
            JOB_OBJECT_UILIMIT_DESKTOP |
            JOB_OBJECT_UILIMIT_EXITWINDOWS |
            JOB_OBJECT_UILIMIT_HANDLES;
        ::SetInformationJobObject(job, JobObjectBasicUIRestrictions, &jui, sizeof(jui));
    }

    std::wstring cmd = L"\"" + host_exe.native() + L"\" --pipe \"" + pipe_w +
                       L"\" --shm \"" + shm_w + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    bool created = false;

    HANDLE cur_tok = nullptr;
    HANDLE restricted_tok = nullptr;
    if (::OpenProcessToken(::GetCurrentProcess(),
                           TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY | TOKEN_QUERY, &cur_tok)) {
        if (::CreateRestrictedToken(cur_tok, DISABLE_MAX_PRIVILEGE, 0, nullptr, 0, nullptr,
                                    0, nullptr, &restricted_tok)) {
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

    auto cleanup = [&]() {
        if (pipe != INVALID_HANDLE_VALUE) { ::CloseHandle(pipe); pipe = INVALID_HANDLE_VALUE; }
        if (shm) { ::CloseHandle(shm); shm = nullptr; }
        if (pi.hProcess) {
            if (::WaitForSingleObject(pi.hProcess, 400) == WAIT_TIMEOUT) {
                ::TerminateProcess(pi.hProcess, 1);
            }
            ::CloseHandle(pi.hProcess);
            pi.hProcess = nullptr;
        }
        if (pi.hThread) { ::CloseHandle(pi.hThread); pi.hThread = nullptr; }
        if (job) { ::CloseHandle(job); job = nullptr; }
    };

    if (!created) {
        res.error = "启动 " + std::to_string(pe.bitness) + " 位沙盒宿主失败 (err=" +
                    std::to_string(::GetLastError()) + ")";
        cleanup();
        return res;
    }

    if (job) {
        if (!::AssignProcessToJobObject(job, pi.hProcess)) isolated = false;
    }
    res.sandbox_isolated = isolated;
    ::ResumeThread(pi.hThread);
    ::CloseHandle(pi.hThread);
    pi.hThread = nullptr;

    // Watchdog thread enforces timeout_ms across connect + RPC I/O.
    std::atomic<bool> done{false};
    std::atomic<bool> timed_out{false};
    std::thread watchdog([&]() {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
        while (!done.load(std::memory_order_acquire)) {
            if (std::chrono::steady_clock::now() >= deadline) {
                timed_out.store(true, std::memory_order_release);
                ::CancelIoEx(pipe, nullptr);
                if (pi.hProcess) ::TerminateProcess(pi.hProcess, 1);
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
        }
    });

    auto finish_watchdog = [&]() {
        done.store(true, std::memory_order_release);
        if (watchdog.joinable()) watchdog.join();
    };

    if (!::ConnectNamedPipe(pipe, nullptr) && ::GetLastError() != ERROR_PIPE_CONNECTED) {
        finish_watchdog();
        res.error = timed_out.load()
                        ? "连接隔离沙盒宿主超时"
                        : ("等待隔离沙盒连入失败 (err=" + std::to_string(::GetLastError()) + ")");
        cleanup();
        return res;
    }

    // Build RpcOp::ProbeMetaJson request: (str stem, str path_utf8, bool pretty)
    fb::WireWriter w;
    w.str(edk::pkg::strip_lib_extension(edk::pkg::path_to_utf8(fne_path.filename())));
    w.str(edk::pkg::path_to_utf8(fne_path));
    w.b(pretty_json);

    fb::RpcRequestHeader req{fb::kRpcMagic, static_cast<std::uint32_t>(fb::RpcOp::ProbeMetaJson), 1u, w.size()};
    if (!pipe_write_exact(pipe, &req, sizeof(req)) ||
        (w.size() > 0 && !pipe_write_exact(pipe, w.data(), w.size()))) {
        finish_watchdog();
        res.error = timed_out.load() ? "向隔离沙盒发送探测请求超时" : "向隔离沙盒发送探测请求失败";
        cleanup();
        return res;
    }

    fb::RpcReplyHeader rep{};
    if (!pipe_read_exact(pipe, &rep, sizeof(rep)) || rep.magic != fb::kRpcMagic) {
        finish_watchdog();
        res.error = timed_out.load()
                        ? "支持库探测超时（沙盒已自动中止，保护主程序不受影响）"
                        : "读取沙盒响应失败（目标支持库可能在初始化或导出过程中崩溃）";
        cleanup();
        return res;
    }

    std::vector<std::uint8_t> payload(rep.payload_bytes);
    if (rep.payload_bytes > 0 && !pipe_read_exact(pipe, payload.data(), payload.size())) {
        finish_watchdog();
        res.error = "读取沙盒响应数据不完整";
        cleanup();
        return res;
    }

    // Politely request shutdown before tearing down.
    fb::RpcRequestHeader bye{fb::kRpcMagic, static_cast<std::uint32_t>(fb::RpcOp::Shutdown), 2u, 0u};
    (void)pipe_write_exact(pipe, &bye, sizeof(bye));
    fb::RpcReplyHeader bye_rep{};
    (void)pipe_read_exact(pipe, &bye_rep, sizeof(bye_rep));

    finish_watchdog();
    cleanup();

    if (rep.status != 0) {
        res.error.assign(reinterpret_cast<const char*>(payload.data()), payload.size());
        if (res.error.empty()) res.error = "沙盒探测返回错误码 " + std::to_string(rep.status);
        return res;
    }

    fb::WireReader r(payload.data(), payload.size());
    const std::uint32_t host_bits = r.u32();
    std::string meta_json = r.str();
    if (!r.ok() || meta_json.empty()) {
        res.error = "沙盒返回的 EDK v2 元数据为空或协议解析失败";
        return res;
    }

    res.ok = true;
    if (host_bits == 32u || host_bits == 64u) res.bitness = host_bits;
    res.meta_json = std::move(meta_json);
    return res;
#endif
}

} // namespace libview
