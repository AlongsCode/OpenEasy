#include "macro_plugin_internal.hpp"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "easyc/util/text.hpp"

#if defined(_WIN32)
#include <windows.h>
#endif

namespace easyc::semantics::macro_detail {
namespace {

namespace fs = std::filesystem;

#if defined(_WIN32)

fs::path Utf8ToPath(std::string_view s) {
    return fs::path(text::Utf8ToWide(s));
}

std::string PathToUtf8(const fs::path& p) {
    return text::WideToUtf8(p.wstring());
}

fs::path CurrentExeDirectory() {
    wchar_t exeBuf[4096] = {};
    const DWORD n = ::GetModuleFileNameW(nullptr, exeBuf, static_cast<DWORD>(std::size(exeBuf)));
    if (n > 0 && n < std::size(exeBuf))
        return fs::path(exeBuf, exeBuf + n).parent_path();
    return {};
}

fs::path FindMacroHost32Exe(const projection::Input* input) {
    std::error_code ec;
    wchar_t envBuf[4096] = {};
    if (const DWORD n = ::GetEnvironmentVariableW(L"EASYC_MACROHOST32", envBuf, static_cast<DWORD>(std::size(envBuf)));
        n > 0 && n < std::size(envBuf)) {
        fs::path p(envBuf, envBuf + n);
        if (fs::is_regular_file(p, ec))
            return p;
    }
    const fs::path exeDir = CurrentExeDirectory();
    if (!exeDir.empty()) {
        for (const auto& cand : {exeDir / L"macrohost32.exe",
                                 exeDir.parent_path() / L"macrohost32.exe",
                                 exeDir.parent_path() / L"easycl" / L"macrohost32.exe"}) {
            if (fs::is_regular_file(cand, ec))
                return cand;
        }
    }
    if (input) {
        for (const auto& d : input->pluginSearchDirs) {
            const fs::path dir = Utf8ToPath(d);
            if (fs::is_regular_file(dir / L"macrohost32.exe", ec))
                return dir / L"macrohost32.exe";
            if (dir.has_parent_path() && fs::is_regular_file(dir.parent_path() / L"macrohost32.exe", ec))
                return dir.parent_path() / L"macrohost32.exe";
        }
    }
    return {};
}

std::vector<fs::path> CollectPluginSearchDirs(const projection::Input* input) {
    std::vector<fs::path> searchDirs;
    auto pushDir = [&](const fs::path& dir) {
        if (dir.empty())
            return;
        std::error_code ec;
        const fs::path norm = dir.lexically_normal();
        for (const auto& existing : searchDirs) {
            if (_wcsicmp(existing.c_str(), norm.c_str()) == 0)
                return;
        }
        if (fs::is_directory(norm, ec))
            searchDirs.push_back(norm);
    };

    if (input) {
        for (const auto& d : input->pluginSearchDirs)
            pushDir(Utf8ToPath(d));
        if (input->pluginSearchDirs.empty() && !input->sourcePath.empty()) {
            const fs::path srcDir = Utf8ToPath(input->sourcePath).parent_path();
            if (!srcDir.empty()) {
                pushDir(srcDir / L"plugins");
                pushDir(srcDir);
            }
        }
    }
    if (const fs::path exeDir = CurrentExeDirectory(); !exeDir.empty()) {
        pushDir(exeDir / L"plugins");
        pushDir(exeDir.parent_path() / L"plugins");
    }
    return searchDirs;
}

bool HasAnyCandidatePluginDll(std::string_view pluginName, const std::vector<fs::path>& searchDirs) {
    const std::wstring wideFile = text::Utf8ToWide(pluginName) + L".dll";
    std::error_code ec;
    for (const auto& dir : searchDirs) {
        if (fs::is_regular_file(dir / wideFile, ec))
            return true;
    }
    return false;
}

void PushU8(std::vector<u8>& buf, u8 v) {
    buf.push_back(v);
}

void PushU32(std::vector<u8>& buf, u32 v) {
    u8 raw[4];
    std::memcpy(raw, &v, 4);
    buf.insert(buf.end(), raw, raw + 4);
}

void PushBytes(std::vector<u8>& buf, const void* data, std::size_t size) {
    PushU32(buf, static_cast<u32>(size));
    if (size > 0u) {
        const auto* p = static_cast<const u8*>(data);
        buf.insert(buf.end(), p, p + size);
    }
}

void PushString(std::vector<u8>& buf, std::string_view s) {
    PushBytes(buf, s.data(), s.size());
}

bool WriteAll(HANDLE h, const void* data, std::size_t size) {
    const auto* p = static_cast<const u8*>(data);
    std::size_t writtenTotal = 0;
    while (writtenTotal < size) {
        DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(size - writtenTotal, 65536u));
        DWORD written = 0;
        if (!::WriteFile(h, p + writtenTotal, chunk, &written, nullptr) || written == 0)
            return false;
        writtenTotal += written;
    }
    return true;
}

bool ReadExact(HANDLE h, void* data, std::size_t size) {
    auto* p = static_cast<u8*>(data);
    std::size_t readTotal = 0;
    while (readTotal < size) {
        DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(size - readTotal, 65536u));
        DWORD got = 0;
        if (!::ReadFile(h, p + readTotal, chunk, &got, nullptr) || got == 0)
            return false;
        readTotal += got;
    }
    return true;
}

bool ReadU8(HANDLE h, u8& out) {
    return ReadExact(h, &out, 1);
}

bool ReadU32(HANDLE h, u32& out) {
    return ReadExact(h, &out, 4);
}

bool ReadString(HANDLE h, std::size_t maxLen, std::string& out) {
    u32 len = 0;
    if (!ReadU32(h, len) || len > maxLen)
        return false;
    out.resize(len);
    return len == 0u || ReadExact(h, out.data(), len);
}

struct MacroHostSession {
    std::mutex mutex;
    HANDLE process = nullptr;
    HANDLE stdinWrite = nullptr;
    HANDLE stdoutRead = nullptr;
    fs::path hostPath;

    bool isAliveLocked() const {
        if (!process || !stdinWrite || !stdoutRead)
            return false;
        return ::WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
    }

    void closeLocked(bool graceful) noexcept {
        if (graceful && stdinWrite && process && ::WaitForSingleObject(process, 0) == WAIT_TIMEOUT) {
            std::vector<u8> req;
            PushU32(req, kMacroWireMagic);
            PushU32(req, kMacroOpShutdown);
            (void)WriteAll(stdinWrite, req.data(), req.size());
        }
        if (stdinWrite) {
            ::CloseHandle(stdinWrite);
            stdinWrite = nullptr;
        }
        if (stdoutRead) {
            ::CloseHandle(stdoutRead);
            stdoutRead = nullptr;
        }
        if (process) {
            if (::WaitForSingleObject(process, graceful ? 2000 : 0) != WAIT_OBJECT_0) {
                ::TerminateProcess(process, 1);
                ::WaitForSingleObject(process, 1000);
            }
            ::CloseHandle(process);
            process = nullptr;
        }
        hostPath.clear();
    }

    bool ensureStartedLocked(const fs::path& exePath) {
        if (isAliveLocked() && hostPath == exePath)
            return true;
        closeLocked(false);

        SECURITY_ATTRIBUTES sa{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
        HANDLE inR = nullptr, inW = nullptr;
        HANDLE outR = nullptr, outW = nullptr;
        if (!::CreatePipe(&inR, &inW, &sa, 0) || !::CreatePipe(&outR, &outW, &sa, 0)) {
            if (inR) ::CloseHandle(inR);
            if (inW) ::CloseHandle(inW);
            if (outR) ::CloseHandle(outR);
            if (outW) ::CloseHandle(outW);
            return false;
        }
        ::SetHandleInformation(inW, HANDLE_FLAG_INHERIT, 0);
        ::SetHandleInformation(outR, HANDLE_FLAG_INHERIT, 0);

        STARTUPINFOW si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = inR;
        si.hStdOutput = outW;
        si.hStdError = ::GetStdHandle(STD_ERROR_HANDLE);

        std::wstring cmdLine = L"\"" + exePath.wstring() + L"\"";
        PROCESS_INFORMATION pi{};
        const BOOL launched = ::CreateProcessW(
            exePath.c_str(), cmdLine.data(), nullptr, nullptr, TRUE,
            CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
        ::CloseHandle(inR);
        ::CloseHandle(outW);
        if (!launched) {
            ::CloseHandle(inW);
            ::CloseHandle(outR);
            return false;
        }
        ::CloseHandle(pi.hThread);
        process = pi.hProcess;
        stdinWrite = inW;
        stdoutRead = outR;
        hostPath = exePath;
        return true;
    }

    ~MacroHostSession() {
        closeLocked(false);
    }
};

MacroHostSession& HostSession() {
    static MacroHostSession session;
    return session;
}

std::vector<u8> EncodeEvalRequest(std::string_view pluginName,
                                  const std::vector<fs::path>& searchDirs,
                                  bool allowCode,
                                  const std::vector<WireArg>& args) {
    std::vector<u8> buf;
    PushU32(buf, kMacroWireMagic);
    PushU32(buf, kMacroOpEval);
    PushString(buf, pluginName);
    PushU32(buf, static_cast<u32>(searchDirs.size()));
    for (const auto& dir : searchDirs) {
        PushString(buf, PathToUtf8(dir));
    }
    PushU8(buf, allowCode ? 1u : 0u);
    PushU32(buf, static_cast<u32>(args.size()));
    for (const auto& a : args) {
        PushU32(buf, a.mdt);
        PushU8(buf, a.isArray ? 1u : 0u);
        if (a.isArray) {
            PushBytes(buf, a.bytes.data(), a.bytes.size());
        } else {
            switch (a.mdt) {
                case kMdtInt:
                case kMdtFloat:
                case kMdtBool:
                    PushU32(buf, a.low);
                    break;
                case kMdtInt64:
                case kMdtDouble:
                case kMdtDateTime:
                    PushU32(buf, a.low);
                    PushU32(buf, a.high);
                    break;
                case kMdtText:
                case kMdtBin:
                    PushBytes(buf, a.bytes.data(), a.bytes.size());
                    break;
                default:
                    PushU32(buf, 0u);
                    break;
            }
        }
    }
    return buf;
}

std::expected<WireResponse, Diagnostic> ReadEvalResponse(HANDLE hOut, std::string_view pluginName) {
    const auto ioFail = [&]() {
        return std::unexpected(MakeMacroError(
            "10163",
            "与 32 位宏插件宿主 macrohost32.exe 通信中断（插件\"" + std::string(pluginName) + "\"）。"));
    };

    u32 magic = 0;
    u32 status = 0;
    if (!ReadU32(hOut, magic) || magic != kMacroWireMagic || !ReadU32(hOut, status))
        return ioFail();

    if (status != kMacroStatusOk) {
        std::string code, message;
        if (!ReadString(hOut, 64u, code) || !ReadString(hOut, kMaxMacroTextBytes, message))
            return ioFail();
        if (code.empty()) code = "10163";
        return std::unexpected(MakeMacroError(std::move(code), std::move(message)));
    }

    WireResponse resp{};
    u8 isArrayByte = 0;
    if (!ReadU32(hOut, resp.mdt) || !ReadU8(hOut, isArrayByte))
        return ioFail();
    resp.isArray = (isArrayByte != 0u);

    if (!resp.isArray) {
        switch (resp.mdt) {
            case kMdtInt:
            case kMdtFloat:
            case kMdtBool:
                if (!ReadU32(hOut, resp.low)) return ioFail();
                break;
            case kMdtInt64:
            case kMdtDouble:
            case kMdtDateTime:
                if (!ReadU32(hOut, resp.low) || !ReadU32(hOut, resp.high)) return ioFail();
                break;
            case kMdtText:
                if (!ReadString(hOut, kMaxMacroTextBytes, resp.bytes)) return ioFail();
                break;
            case kMdtBin:
            case kMdtCode:
                if (!ReadString(hOut, kMaxMacroPayloadBytes, resp.bytes)) return ioFail();
                break;
            default:
                return ioFail();
        }
        return resp;
    }

    u32 elemCount = 0;
    if (!ReadU32(hOut, elemCount) || elemCount > kMaxMacroArrayElements)
        return ioFail();
    resp.arrayElements.resize(elemCount);
    for (u32 i = 0; i < elemCount; ++i) {
        auto& elem = resp.arrayElements[i];
        switch (resp.mdt) {
            case kMdtInt:
            case kMdtFloat:
            case kMdtBool:
                if (!ReadU32(hOut, elem.low)) return ioFail();
                break;
            case kMdtInt64:
            case kMdtDouble:
            case kMdtDateTime:
                if (!ReadU32(hOut, elem.low) || !ReadU32(hOut, elem.high)) return ioFail();
                break;
            case kMdtText:
                if (!ReadString(hOut, kMaxMacroTextBytes, elem.bytes)) return ioFail();
                break;
            case kMdtBin:
                if (!ReadString(hOut, kMaxMacroPayloadBytes, elem.bytes)) return ioFail();
                break;
            default:
                return ioFail();
        }
    }
    return resp;
}

#endif  // _WIN32

}  // namespace

std::expected<WireResponse, Diagnostic> InvokeMacroHost32(
    std::string_view pluginName,
    bool allowCode,
    const std::vector<WireArg>& args,
    const projection::Input* input) {
    if (!IsValidMacroPluginName(pluginName)) {
        return std::unexpected(MakeMacroError(
            "10161",
            "无法载入宏命令中所指定名称\"" + std::string(pluginName) + "\"的编译器插件。"));
    }

#if !defined(_WIN32)
    (void)allowCode;
    (void)args;
    (void)input;
    return std::unexpected(MakeMacroError(
        "10161",
        "无法载入宏命令中所指定名称\"" + std::string(pluginName) + "\"的编译器插件（当前宿主非 Windows 平台）。"));
#else
    const auto searchDirs = CollectPluginSearchDirs(input);
    if (!HasAnyCandidatePluginDll(pluginName, searchDirs)) {
        return std::unexpected(MakeMacroError(
            "10161",
            "无法载入宏命令中所指定名称\"" + std::string(pluginName) + "\"的编译器插件。"));
    }

    const fs::path hostExe = FindMacroHost32Exe(input);
    if (hostExe.empty()) {
        return std::unexpected(MakeMacroError(
            "10161",
            "无法载入宏命令中所指定名称\"" + std::string(pluginName) +
                "\"的编译器插件（缺少 32 位宏插件宿主 macrohost32.exe，请同步完整工具链或设置 EASYC_MACROHOST32）。"));
    }

    const std::vector<u8> payload = EncodeEvalRequest(pluginName, searchDirs, allowCode, args);
    auto& session = HostSession();
    std::lock_guard<std::mutex> lock(session.mutex);
    if (!session.ensureStartedLocked(hostExe)) {
        return std::unexpected(MakeMacroError(
            "10161",
            "无法启动 32 位宏插件宿主 macrohost32.exe 以载入插件\"" + std::string(pluginName) + "\"。"));
    }
    if (!WriteAll(session.stdinWrite, payload.data(), payload.size())) {
        session.closeLocked(false);
        return std::unexpected(MakeMacroError(
            "10163",
            "向 32 位宏插件宿主 macrohost32.exe 发送请求失败（插件\"" + std::string(pluginName) + "\"）。"));
    }
    auto resp = ReadEvalResponse(session.stdoutRead, pluginName);
    if (!resp && resp.error().code == "10163" && !session.isAliveLocked()) {
        session.closeLocked(false);
    }
    return resp;
#endif
}

void ShutdownMacroHost32() noexcept {
#if defined(_WIN32)
    auto& session = HostSession();
    std::lock_guard<std::mutex> lock(session.mutex);
    session.closeLocked(true);
#endif
}

Diagnostic MakeMacroError(std::string code, std::string message) {
    return Diagnostic{Severity::Error, std::move(code), std::move(message)};
}

namespace {

bool IsValidUtf8(std::string_view s) {
    std::size_t i = 0;
    while (i < s.size()) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80u) {
            ++i;
            continue;
        }
        std::size_t need = 0;
        u32 cp = 0;
        u32 minCp = 0;
        if ((c & 0xE0u) == 0xC0u) {
            need = 1; cp = c & 0x1Fu; minCp = 0x80u;
        } else if ((c & 0xF0u) == 0xE0u) {
            need = 2; cp = c & 0x0Fu; minCp = 0x800u;
        } else if ((c & 0xF8u) == 0xF0u) {
            need = 3; cp = c & 0x07u; minCp = 0x10000u;
        } else {
            return false;
        }
        if (i + need >= s.size())
            return false;
        for (std::size_t k = 1; k <= need; ++k) {
            const unsigned char cont = static_cast<unsigned char>(s[i + k]);
            if ((cont & 0xC0u) != 0x80u)
                return false;
            cp = (cp << 6) | (cont & 0x3Fu);
        }
        if (cp < minCp || cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu))
            return false;
        i += need + 1;
    }
    return true;
}

}  // namespace

std::string DecodeMacroTextToUtf8(std::string_view raw) {
    if (raw.empty())
        return {};
    if (IsValidUtf8(raw))
        return std::string(raw);
    return text::DecodeToUtf8(raw, text::Charset::Gbk);
}

bool IsValidMacroPluginName(std::string_view name) {
    if (name.empty())
        return false;
    const unsigned char first = static_cast<unsigned char>(name.front());
    if ((first >= '0' && first <= '9') || first == '.')
        return false;
    // Full-width digits '０'..'９' (U+FF10..U+FF19 -> EF BC 90..99)
    if (name.size() >= 3 &&
        static_cast<unsigned char>(name[0]) == 0xEFu &&
        static_cast<unsigned char>(name[1]) == 0xBCu &&
        static_cast<unsigned char>(name[2]) >= 0x90u &&
        static_cast<unsigned char>(name[2]) <= 0x99u)
        return false;
    for (unsigned char ch : name) {
        if (ch == '\0' || ch == '/' || ch == '\\' || ch == ':')
            return false;
        if (ch < 0x80u) {
            const bool ok = (ch == '_') ||
                            (ch >= '0' && ch <= '9') ||
                            (ch >= 'A' && ch <= 'Z') ||
                            (ch >= 'a' && ch <= 'z');
            if (!ok)
                return false;
        }
    }
    return true;
}

}  // namespace easyc::semantics::macro_detail
