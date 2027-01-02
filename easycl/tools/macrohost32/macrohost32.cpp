// 独立 32 位 Win32 编译期 宏(...) 插件宿主进程 (macrohost32.exe)：
// 将 LoadLibraryExW、__stdcall MacroProcessor、16 字节 32 位 MACRO_DATA 与 SEH __try/__except
// 完全隔离在独立的 32 位辅助进程内，通过二进制 stdin/stdout 帧协议与 32/64 位 easycl 通信。

#include <windows.h>
#include <fcntl.h>
#include <io.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <vector>

namespace {

namespace fs = std::filesystem;
using u8 = std::uint8_t;
using u32 = std::uint32_t;

constexpr u32 kMdtInt = 1u;
constexpr u32 kMdtInt64 = 2u;
constexpr u32 kMdtFloat = 3u;
constexpr u32 kMdtDouble = 4u;
constexpr u32 kMdtBool = 5u;
constexpr u32 kMdtDateTime = 6u;
constexpr u32 kMdtText = 7u;
constexpr u32 kMdtBin = 8u;
constexpr u32 kMdtCode = 9u;

constexpr u32 kMacroWireMagic = 0x4D414331u;  // "MAC1"
constexpr u32 kMacroOpEval = 1u;
constexpr u32 kMacroOpShutdown = 2u;
constexpr u32 kMacroStatusOk = 0u;
constexpr u32 kMacroStatusError = 1u;

constexpr std::size_t kMaxMacroPayloadBytes = 64u * 1024u * 1024u;
constexpr std::size_t kMaxMacroArrayElements = 1u * 1024u * 1024u;
constexpr std::size_t kMaxMacroTextBytes = 16u * 1024u * 1024u;

struct MacroData {
    u32 dataType = 0u;
    u32 isArray = 0u;
    u32 dataLow = 0u;
    u32 dataHigh = 0u;
};
static_assert(sizeof(MacroData) == 16u, "32-bit MACRO_DATA must be 16 bytes");
static_assert(sizeof(void*) == 4u, "macrohost32 must be compiled as 32-bit x86");

using MacroProcessorFn = std::uintptr_t(__stdcall*)(const void* args, int argCount, void* outRet);

std::wstring Utf8ToWide(std::string_view s) {
    if (s.empty())
        return {};
    const int n = ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0)
        return {};
    std::wstring out(static_cast<std::size_t>(n), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

std::string WideToUtf8(std::wstring_view s) {
    if (s.empty())
        return {};
    const int n = ::WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()),
                                        nullptr, 0, nullptr, nullptr);
    if (n <= 0)
        return {};
    std::string out(static_cast<std::size_t>(n), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()),
                          out.data(), n, nullptr, nullptr);
    return out;
}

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

std::string DecodeErrorTextToUtf8(std::string_view raw) {
    if (raw.empty() || IsValidUtf8(raw))
        return std::string(raw);
    const int wn = ::MultiByteToWideChar(936, 0, raw.data(), static_cast<int>(raw.size()), nullptr, 0);
    if (wn <= 0)
        return std::string(raw);
    std::wstring wide(static_cast<std::size_t>(wn), L'\0');
    ::MultiByteToWideChar(936, 0, raw.data(), static_cast<int>(raw.size()), wide.data(), wn);
    return WideToUtf8(wide);
}

bool SafeInvokeMacroRaw(MacroProcessorFn fn,
                        const void* args,
                        int argCount,
                        void* outRet,
                        std::uintptr_t* rawReturn,
                        unsigned long* exceptionCode) noexcept {
#if defined(_MSC_VER)
    __try {
        *rawReturn = fn(args, argCount, outRet);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *exceptionCode = GetExceptionCode();
        return false;
    }
#else
    (void)exceptionCode;
    *rawReturn = fn(args, argCount, outRet);
    return true;
#endif
}

bool SafeCopyBytes(const void* src, void* dst, std::size_t size) noexcept {
    if (size == 0u)
        return true;
    if (reinterpret_cast<std::uintptr_t>(src) < 0x10000u)
        return false;
#if defined(_MSC_VER)
    __try {
        std::memcpy(dst, src, size);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    std::memcpy(dst, src, size);
    return true;
#endif
}

bool SafeScanCStringLen(const char* src, std::size_t maxLen, std::size_t* outLen) noexcept {
    if (reinterpret_cast<std::uintptr_t>(src) < 0x10000u)
        return false;
#if defined(_MSC_VER)
    __try {
        for (std::size_t i = 0; i < maxLen; ++i) {
            if (src[i] == '\0') {
                *outLen = i;
                return true;
            }
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    for (std::size_t i = 0; i < maxLen; ++i) {
        if (src[i] == '\0') {
            *outLen = i;
            return true;
        }
    }
    return false;
#endif
}

void SafeFreeLibrary(HMODULE mod) noexcept {
    if (!mod)
        return;
#if defined(_MSC_VER)
    __try {
        ::FreeLibrary(mod);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
#else
    ::FreeLibrary(mod);
#endif
}

bool ReadExact(void* dst, std::size_t size) {
    return size == 0u || std::fread(dst, 1, size, stdin) == size;
}

bool ReadU8(u8& out) { return ReadExact(&out, 1); }
bool ReadU32(u32& out) { return ReadExact(&out, 4); }

bool ReadString(std::size_t maxLen, std::string& out) {
    u32 len = 0;
    if (!ReadU32(len) || len > maxLen)
        return false;
    out.resize(len);
    return len == 0u || ReadExact(out.data(), len);
}

bool ReadBytes(std::size_t maxLen, std::vector<u8>& out) {
    u32 len = 0;
    if (!ReadU32(len) || len > maxLen)
        return false;
    out.resize(len);
    return len == 0u || ReadExact(out.data(), len);
}

void PushU8(std::vector<u8>& buf, u8 v) { buf.push_back(v); }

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

void SendFrame(const std::vector<u8>& frame) {
    if (!frame.empty())
        std::fwrite(frame.data(), 1, frame.size(), stdout);
    std::fflush(stdout);
}

void SendError(std::string_view code, std::string_view message) {
    std::vector<u8> out;
    PushU32(out, kMacroWireMagic);
    PushU32(out, kMacroStatusError);
    PushString(out, code);
    PushString(out, message);
    SendFrame(out);
}

struct CachedPlugin {
    HMODULE module = nullptr;
    MacroProcessorFn proc = nullptr;
};

std::unordered_map<std::wstring, CachedPlugin> g_pluginCache;

void UnloadAllPlugins() noexcept {
    for (const auto& [_, entry] : g_pluginCache) {
        SafeFreeLibrary(entry.module);
    }
    g_pluginCache.clear();
}

MacroProcessorFn LoadPlugin(std::string_view pluginName,
                            const std::vector<std::string>& searchDirsUtf8,
                            std::string& errorMessage) {
    const std::wstring wideFile = Utf8ToWide(pluginName) + L".dll";
    std::string failureDetail;
    for (const auto& dirUtf8 : searchDirsUtf8) {
        std::error_code ec;
        const fs::path candidate = fs::path(Utf8ToWide(dirUtf8)) / wideFile;
        if (!fs::is_regular_file(candidate, ec))
            continue;
        fs::path absPath = fs::weakly_canonical(candidate, ec);
        if (ec || absPath.empty())
            absPath = fs::absolute(candidate, ec);

        std::wstring key = absPath.wstring();
        std::transform(key.begin(), key.end(), key.begin(), [](wchar_t ch) {
            return (ch >= L'A' && ch <= L'Z') ? static_cast<wchar_t>(ch - L'A' + L'a') : ch;
        });
        if (const auto it = g_pluginCache.find(key); it != g_pluginCache.end())
            return it->second.proc;

        HMODULE mod = ::LoadLibraryExW(absPath.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (!mod) {
            const DWORD err = ::GetLastError();
            if (err == ERROR_BAD_EXE_FORMAT) {
                failureDetail = "（" + WideToUtf8(absPath.wstring()) +
                                " 不是有效的 32 位 x86 DLL，宏插件需编译为 32 位 DLL）";
            } else {
                failureDetail = "（加载 " + WideToUtf8(absPath.wstring()) +
                                " 失败，系统错误码 " + std::to_string(err) + "）";
            }
            continue;
        }
        FARPROC rawProc = ::GetProcAddress(mod, "MacroProcessor");
        if (!rawProc)
            rawProc = ::GetProcAddress(mod, "_MacroProcessor@12");
        if (!rawProc) {
            failureDetail = "（" + WideToUtf8(absPath.wstring()) + " 未导出 MacroProcessor 函数）";
            SafeFreeLibrary(mod);
            continue;
        }
        const auto proc = reinterpret_cast<MacroProcessorFn>(rawProc);
        g_pluginCache.emplace(std::move(key), CachedPlugin{mod, proc});
        return proc;
    }
    errorMessage = "无法载入宏命令中所指定名称\"" + std::string(pluginName) + "\"的编译器插件。" + failureDetail;
    return nullptr;
}

bool HandleEvalRequest() {
    std::string pluginName;
    if (!ReadString(4096u, pluginName))
        return false;

    u32 dirCount = 0;
    if (!ReadU32(dirCount) || dirCount > 1024u)
        return false;
    std::vector<std::string> searchDirs(dirCount);
    for (u32 i = 0; i < dirCount; ++i) {
        if (!ReadString(32768u, searchDirs[i]))
            return false;
    }

    u8 allowCodeByte = 0;
    u32 argCount = 0;
    if (!ReadU8(allowCodeByte) || !ReadU32(argCount) || argCount > 65535u)
        return false;
    const bool allowCode = (allowCodeByte != 0u);

    std::vector<std::vector<u8>> arena;
    arena.reserve(argCount);
    std::vector<MacroData> marshaled;
    marshaled.reserve(argCount);

    auto pushArena = [&](std::vector<u8> bytes) -> u32 {
        arena.push_back(std::move(bytes));
        return static_cast<u32>(reinterpret_cast<std::uintptr_t>(arena.back().data()));
    };

    for (u32 i = 0; i < argCount; ++i) {
        u32 mdt = 0;
        u8 isArrayByte = 0;
        if (!ReadU32(mdt) || !ReadU8(isArrayByte))
            return false;
        MacroData md{};
        md.dataType = mdt;
        md.isArray = isArrayByte ? 1u : 0u;
        if (isArrayByte) {
            std::vector<u8> packed;
            if (!ReadBytes(kMaxMacroPayloadBytes, packed))
                return false;
            md.dataLow = pushArena(std::move(packed));
        } else {
            switch (mdt) {
                case kMdtInt:
                case kMdtFloat:
                case kMdtBool:
                    if (!ReadU32(md.dataLow)) return false;
                    break;
                case kMdtInt64:
                case kMdtDouble:
                case kMdtDateTime:
                    if (!ReadU32(md.dataLow) || !ReadU32(md.dataHigh)) return false;
                    break;
                case kMdtText: {
                    std::vector<u8> raw;
                    if (!ReadBytes(kMaxMacroTextBytes, raw)) return false;
                    raw.push_back(0u);
                    md.dataLow = pushArena(std::move(raw));
                    break;
                }
                case kMdtBin: {
                    std::vector<u8> raw;
                    if (!ReadBytes(kMaxMacroPayloadBytes, raw)) return false;
                    std::vector<u8> blob;
                    blob.reserve(4u + raw.size());
                    PushU32(blob, static_cast<u32>(raw.size()));
                    blob.insert(blob.end(), raw.begin(), raw.end());
                    md.dataLow = pushArena(std::move(blob));
                    break;
                }
                default: {
                    u32 dummy = 0;
                    if (!ReadU32(dummy)) return false;
                    break;
                }
            }
        }
        marshaled.push_back(md);
    }

    std::string loadErr;
    MacroProcessorFn proc = LoadPlugin(pluginName, searchDirs, loadErr);
    if (!proc) {
        SendError("10161", loadErr);
        return true;
    }

    MacroData ret{};
    std::uintptr_t rawRet = 0;
    unsigned long sehCode = 0;
    if (!SafeInvokeMacroRaw(proc,
                            marshaled.empty() ? nullptr : marshaled.data(),
                            static_cast<int>(marshaled.size()),
                            &ret, &rawRet, &sehCode)) {
        char hex[16] = {};
        std::snprintf(hex, sizeof(hex), "0x%08lX", sehCode);
        SendError("10163", "宏命令插件\"" + pluginName + "\"执行时发生异常(" + hex + ")。");
        return true;
    }

    if (rawRet != 0u) {
        if (rawRet < 0x10000u) {
            SendError("10163", "宏命令插件\"" + pluginName + "\"执行失败（返回码 " + std::to_string(rawRet) + "）。");
            return true;
        }
        std::size_t errLen = 0;
        const auto* errPtr = reinterpret_cast<const char*>(rawRet);
        if (!SafeScanCStringLen(errPtr, kMaxMacroTextBytes, &errLen)) {
            SendError("10163", "宏命令插件\"" + pluginName + "\"返回了无效的错误信息指针。");
            return true;
        }
        if (errLen > 0u) {
            std::string rawErr(errLen, '\0');
            if (!SafeCopyBytes(errPtr, rawErr.data(), errLen)) {
                SendError("10163", "宏命令插件\"" + pluginName + "\"返回了不可读的错误信息。");
                return true;
            }
            SendError("10163", "宏命令插件\"" + pluginName + "\"返回错误：" + DecodeErrorTextToUtf8(rawErr));
            return true;
        }
    }

    if (ret.dataType < kMdtInt || ret.dataType > kMdtCode) {
        SendError("10163", "宏命令插件\"" + pluginName + "\"返回了不受支持的数据类型(" +
                               std::to_string(ret.dataType) + ")。");
        return true;
    }

    if (ret.dataType == kMdtCode) {
        if (ret.isArray != 0u) {
            SendError("10163", "宏命令插件\"" + pluginName + "\"返回的代码字节集(MDT_CODE)不能为数组。");
            return true;
        }
        if (!allowCode) {
            SendError("10163", "宏命令插件\"" + pluginName + "\"返回了代码字节集(MDT_CODE)，只能作为独立语句调用。");
            return true;
        }
        std::string codeBytes;
        if (ret.dataLow != 0u) {
            const auto* ptr = reinterpret_cast<const u8*>(static_cast<std::uintptr_t>(ret.dataLow));
            u32 len = 0;
            if (!SafeCopyBytes(ptr, &len, 4u) || len > kMaxMacroPayloadBytes) {
                SendError("10163", "宏命令插件\"" + pluginName + "\"返回了无效的代码字节集数据。");
                return true;
            }
            codeBytes.resize(len);
            if (len > 0u && !SafeCopyBytes(ptr + 4, codeBytes.data(), len)) {
                SendError("10163", "宏命令插件\"" + pluginName + "\"返回的代码字节集内存不可读。");
                return true;
            }
        }
        std::vector<u8> out;
        PushU32(out, kMacroWireMagic);
        PushU32(out, kMacroStatusOk);
        PushU32(out, kMdtCode);
        PushU8(out, 0u);
        PushString(out, codeBytes);
        SendFrame(out);
        return true;
    }

    std::vector<u8> out;
    PushU32(out, kMacroWireMagic);
    PushU32(out, kMacroStatusOk);
    PushU32(out, ret.dataType);
    PushU8(out, ret.isArray ? 1u : 0u);

    if (ret.isArray == 0u) {
        switch (ret.dataType) {
            case kMdtInt:
            case kMdtFloat:
            case kMdtBool:
                PushU32(out, ret.dataLow);
                break;
            case kMdtInt64:
            case kMdtDouble:
            case kMdtDateTime:
                PushU32(out, ret.dataLow);
                PushU32(out, ret.dataHigh);
                break;
            case kMdtText: {
                std::string rawText;
                if (ret.dataLow != 0u) {
                    const auto* ptr = reinterpret_cast<const char*>(static_cast<std::uintptr_t>(ret.dataLow));
                    std::size_t len = 0;
                    if (!SafeScanCStringLen(ptr, kMaxMacroTextBytes, &len)) {
                        SendError("10163", "宏命令插件\"" + pluginName + "\"返回了无效的文本指针。");
                        return true;
                    }
                    rawText.resize(len);
                    if (len > 0u && !SafeCopyBytes(ptr, rawText.data(), len)) {
                        SendError("10163", "宏命令插件\"" + pluginName + "\"返回的文本内存不可读。");
                        return true;
                    }
                }
                PushString(out, rawText);
                break;
            }
            case kMdtBin: {
                std::string rawBin;
                if (ret.dataLow != 0u) {
                    const auto* ptr = reinterpret_cast<const u8*>(static_cast<std::uintptr_t>(ret.dataLow));
                    u32 len = 0;
                    if (!SafeCopyBytes(ptr, &len, 4u) || len > kMaxMacroPayloadBytes) {
                        SendError("10163", "宏命令插件\"" + pluginName + "\"返回了无效的字节集数据。");
                        return true;
                    }
                    rawBin.resize(len);
                    if (len > 0u && !SafeCopyBytes(ptr + 4, rawBin.data(), len)) {
                        SendError("10163", "宏命令插件\"" + pluginName + "\"返回的字节集内存不可读。");
                        return true;
                    }
                }
                PushString(out, rawBin);
                break;
            }
            default:
                SendError("10163", "宏命令插件\"" + pluginName + "\"返回了不受支持的数据类型。");
                return true;
        }
        SendFrame(out);
        return true;
    }

    if (ret.dataLow == 0u) {
        PushU32(out, 0u);
        SendFrame(out);
        return true;
    }

    const auto* base = reinterpret_cast<const u8*>(static_cast<std::uintptr_t>(ret.dataLow));
    u32 count = 0;
    if (!SafeCopyBytes(base, &count, 4u) || count > kMaxMacroArrayElements) {
        SendError("10163", "宏命令插件\"" + pluginName + "\"返回了无效的数组成员数量。");
        return true;
    }
    PushU32(out, count);
    const u8* cursor = base + 4;
    for (u32 i = 0; i < count; ++i) {
        if (ret.dataType == kMdtInt || ret.dataType == kMdtFloat || ret.dataType == kMdtBool) {
            u32 w = 0;
            if (!SafeCopyBytes(cursor, &w, 4u)) {
                SendError("10163", "宏命令插件\"" + pluginName + "\"返回的数组内存不可读。");
                return true;
            }
            cursor += 4;
            PushU32(out, w);
        } else if (ret.dataType == kMdtInt64 || ret.dataType == kMdtDouble || ret.dataType == kMdtDateTime) {
            u32 words[2] = {};
            if (!SafeCopyBytes(cursor, words, 8u)) {
                SendError("10163", "宏命令插件\"" + pluginName + "\"返回的数组内存不可读。");
                return true;
            }
            cursor += 8;
            PushU32(out, words[0]);
            PushU32(out, words[1]);
        } else if (ret.dataType == kMdtText) {
            std::size_t len = 0;
            if (!SafeScanCStringLen(reinterpret_cast<const char*>(cursor), kMaxMacroTextBytes, &len)) {
                SendError("10163", "宏命令插件\"" + pluginName + "\"返回的文本数组内存无效。");
                return true;
            }
            std::string s(len, '\0');
            if (len > 0u && !SafeCopyBytes(cursor, s.data(), len)) {
                SendError("10163", "宏命令插件\"" + pluginName + "\"返回的文本数组内存不可读。");
                return true;
            }
            cursor += len + 1;
            PushString(out, s);
        } else if (ret.dataType == kMdtBin) {
            u32 len = 0;
            if (!SafeCopyBytes(cursor, &len, 4u) || len > kMaxMacroPayloadBytes) {
                SendError("10163", "宏命令插件\"" + pluginName + "\"返回的字节集数组成员无效。");
                return true;
            }
            std::string b(len, '\0');
            if (len > 0u && !SafeCopyBytes(cursor + 4, b.data(), len)) {
                SendError("10163", "宏命令插件\"" + pluginName + "\"返回的字节集数组内存不可读。");
                return true;
            }
            cursor += 4u + len;
            PushString(out, b);
        }
    }
    SendFrame(out);
    return true;
}

}  // namespace

int main() {
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);

    for (;;) {
        u32 magic = 0;
        u32 opcode = 0;
        if (!ReadU32(magic) || magic != kMacroWireMagic || !ReadU32(opcode))
            break;
        if (opcode == kMacroOpShutdown)
            break;
        if (opcode == kMacroOpEval) {
            if (!HandleEvalRequest())
                break;
        } else {
            break;
        }
    }

    UnloadAllPlugins();
    return 0;
}
