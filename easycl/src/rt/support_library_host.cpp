#include <easy_libmeta/meta_json_io.hpp>
#include <edk/lib_package.hpp>
#include <eobjparse/library_identity.hpp>
#include "easyc/rt/support_library_host.hpp"

#include <algorithm>
#include <atomic>
#include <bit>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

#include "easyc/config/settings.hpp"
#include "easyc/program/types.hpp"
#include "easyc/util/text.hpp"

#if defined(_WIN32)
#include <windows.h>
#endif

namespace easyc::rt {

namespace {

bool FileExists(const std::string& utf8Path) {
#if defined(_WIN32)
    const std::wstring wide = easyc::text::Utf8ToWide(utf8Path);
    const DWORD attributes = ::GetFileAttributesW(wide.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
           (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
#else
    std::error_code error;
    return std::filesystem::is_regular_file(std::filesystem::path(utf8Path), error);
#endif
}

#if defined(_WIN32)

std::string ExecutableDirectory() {
    wchar_t path[4096] = {};
    const DWORD length = ::GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
    if (length == 0 || length >= std::size(path))
        return {};
    std::wstring text(path, length);
    const std::size_t separator = text.find_last_of(L"\\/");
    if (separator == std::wstring::npos)
        return {};
    return easyc::text::WideToUtf8(text.substr(0, separator));
}

// 32 位助手路径：EASYC_SDKPROBE 优先，其次 easyc.exe 同目录的 sdkprobe.exe。
const std::string& ProbePath() {
    static const std::string path = [] {
        wchar_t buffer[1024] = {};
        const DWORD length = ::GetEnvironmentVariableW(L"EASYC_SDKPROBE", buffer,
                                                       static_cast<DWORD>(std::size(buffer)));
        if (length > 0 && length < std::size(buffer)) {
            const std::string candidate = easyc::text::WideToUtf8(buffer);
            if (FileExists(candidate))
                return candidate;
        }
        const std::string directory = ExecutableDirectory();
        if (!directory.empty()) {
            const std::string candidate = directory + "\\sdkprobe.exe";
            if (FileExists(candidate))
                return candidate;
        }
        return std::string();
    }();
    return path;
}

std::string TempFile(const char* suffix) {
    static std::atomic<unsigned> counter{0};
    wchar_t directory[MAX_PATH + 1] = {};
    const DWORD length = ::GetTempPathW(static_cast<DWORD>(std::size(directory)), directory);
    const std::string base = length > 0
                                 ? easyc::text::WideToUtf8(std::wstring(directory, length))
                                 : std::string();
    return base + "easyc-sdk-" + std::to_string(::GetCurrentProcessId()) + "-" +
           std::to_string(counter++) + suffix;
}

bool RunProbeProcess(const std::string& executable, const std::string& requestPath,
                     const std::string& outputPath) {
    const std::wstring command = L"\"" + easyc::text::Utf8ToWide(executable) + L"\" \"" +
                                 easyc::text::Utf8ToWide(requestPath) + L"\" \"" +
                                 easyc::text::Utf8ToWide(outputPath) + L"\"";
    std::wstring mutableCommand = command;
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!::CreateProcessW(nullptr, mutableCommand.data(), nullptr, nullptr, FALSE,
                          CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) {
        return false;
    }
    ::WaitForSingleObject(process.hProcess, 30000);
    DWORD exitCode = 1;
    ::GetExitCodeProcess(process.hProcess, &exitCode);
    ::CloseHandle(process.hThread);
    ::CloseHandle(process.hProcess);
    return exitCode == 0;
}

#endif  // _WIN32

std::vector<std::string> SplitTabs(const std::string& line) {
    std::vector<std::string> fields;
    std::size_t start = 0;
    while (true) {
        const std::size_t separator = line.find('\t', start);
        if (separator == std::string::npos) {
            fields.push_back(line.substr(start));
            break;
        }
        fields.push_back(line.substr(start, separator - start));
        start = separator + 1;
    }
    return fields;
}

bool ParseNumber(const std::string& text, long long& value) {
    try {
        std::size_t used = 0;
        value = std::stoll(text, &used);
        return used == text.size();
    } catch (const std::exception&) {
        return false;
    }
}

bool ParseUnsigned64(const std::string& text, std::uint64_t& value) {
    if (text.empty())
        return false;
    const char* begin = text.data();
    const char* end = begin + text.size();
    const auto parsed = std::from_chars(begin, end, value);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

// sdkprobe 输出 17 个字段：
//   OK 格式号 GUID 库名 主 次 构建 语言 状态 命令数 类型数 常量数
//      要求系统主 要求系统次 要求核心库主 要求核心库次 通知函数(0/1)
std::optional<project::InstalledLibraryInfo> ParseProbeLine(const std::string& line,
                                                            std::string& error) {
    const std::vector<std::string> fields = SplitTabs(line);
    if (fields.size() < 2) {
        error = "sdkprobe 输出格式不对";
        return std::nullopt;
    }
    if (fields[0] == "ERR") {
        error = fields[1].empty() ? "加载失败" : fields[1];
        return std::nullopt;
    }
    if (fields[0] != "OK" || fields.size() < 17) {
        error = "sdkprobe 输出字段不全";
        return std::nullopt;
    }
    project::InstalledLibraryInfo info;
    info.guid = fields[2];
    info.name = fields[3];
    long long numbers[13] = {};
    if (!ParseNumber(fields[1], numbers[0])) {
        error = "sdkprobe 输出的格式号解析失败";
        return std::nullopt;
    }
    for (std::size_t index = 1; index < 13; ++index) {
        if (!ParseNumber(fields[3 + index], numbers[index])) {
            error = "sdkprobe 输出数字解析失败";
            return std::nullopt;
        }
    }
    info.formatVersion = static_cast<u32>(numbers[0] < 0 ? 0 : numbers[0]);
    info.major = static_cast<i32>(numbers[1]);
    info.minor = static_cast<i32>(numbers[2]);
    info.build = static_cast<i32>(numbers[3]);
    info.language = static_cast<i32>(numbers[4]);
    info.state = static_cast<u32>(numbers[5] < 0 ? 0 : numbers[5]);
    info.commandCount = static_cast<i32>(numbers[6]);
    info.dataTypeCount = static_cast<i32>(numbers[7]);
    info.constantCount = static_cast<i32>(numbers[8]);
    info.requiredSystemMajor = static_cast<i32>(numbers[9]);
    info.requiredSystemMinor = static_cast<i32>(numbers[10]);
    info.requiredCoreMajor = static_cast<i32>(numbers[11]);
    info.requiredCoreMinor = static_cast<i32>(numbers[12]);
    info.notifyPresent = fields[16] == "1";
    return info;
}

}  // namespace

std::string FindSupportLibraryDirectory(std::string* source) {
    return easyc::config::ResolveSupportLibraryDir(source);
}

#if defined(_WIN32)
std::filesystem::path InstallRootForLibraries(const std::filesystem::path& libDirectory) {
    return edk::pkg::install_root_from_lib_dir(libDirectory);
}
#endif

bool SupportLibraryProbeAvailable() {
#if defined(_WIN32)
    return !ProbePath().empty();
#else
    return false;
#endif
}

namespace {

std::optional<std::string> RequestProbe(const std::string& requestLine, std::string& error) {
#if defined(_WIN32)
    const std::string& probe = ProbePath();
    if (probe.empty()) {
        error = "找不到 32 位 SDK 助手 sdkprobe.exe（运行 build32.bat，或设 EASYC_SDKPROBE）";
        return std::nullopt;
    }
    const std::string requestPath = TempFile(".req");
    const std::string outputPath = TempFile(".out");
    {
        std::ofstream request(std::filesystem::path(easyc::text::Utf8ToWide(requestPath)),
                              std::ios::binary | std::ios::trunc);
        if (!request) {
            error = "写 sdkprobe 请求文件失败";
            return std::nullopt;
        }
        request << requestLine << "\n";
    }
    std::optional<std::string> result;
    if (!RunProbeProcess(probe, requestPath, outputPath)) {
        error = "运行 sdkprobe.exe 失败";
    } else {
        std::ifstream output(std::filesystem::path(easyc::text::Utf8ToWide(outputPath)),
                             std::ios::binary);
        std::string line;
        if (!std::getline(output, line)) {
            error = "sdkprobe 没有输出";
        } else {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            result = std::move(line);
        }
    }
    std::error_code ignored;
    std::filesystem::remove(std::filesystem::path(easyc::text::Utf8ToWide(requestPath)), ignored);
    std::filesystem::remove(std::filesystem::path(easyc::text::Utf8ToWide(outputPath)), ignored);
    return result;
#else
    error = ".fne 是 32 位 Windows DLL；当前平台不能加载支持库";
    return std::nullopt;
#endif
}

std::filesystem::path FsPathFromUtf8(const std::string& utf8Path) {
#if defined(_WIN32)
    return std::filesystem::path(easyc::text::Utf8ToWide(utf8Path));
#else
    return std::filesystem::path(utf8Path);
#endif
}

bool EndsWithMetaJson(std::string_view text) noexcept {
    constexpr std::string_view kSuffix = ".meta.json";
    if (text.size() < kSuffix.size()) return false;
    const std::string_view tail = text.substr(text.size() - kSuffix.size());
    for (std::size_t i = 0; i < kSuffix.size(); ++i) {
        char a = tail[i];
        if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
        if (a != kSuffix[i]) return false;
    }
    return true;
}

// Offline lib.meta.json v2 sidecar discovery for a .fne / .fnl library:
//   1. Direct *.meta.json path if explicitly provided
//   2. Canonical package manifest via edk::pkg::find_meta_json (libs/<pkg>/lib.meta.json,
//      plus <dir>/<stem>.meta.json and <dir>/lib.meta.json)
//   3. Explicit flat fallback (<dir>/<stem>.meta.json, <dir>/lib.meta.json)
bool TryLoadSidecarMeta(const std::string& path,
                        std::string_view expectedGuid,
                        easy_libmeta::LibraryMeta& out) {
    if (path.empty()) return false;
    const std::filesystem::path fsPath = FsPathFromUtf8(path);
    const std::filesystem::path dir = fsPath.parent_path();
    const std::string stem(eobjparse::library_identity::stem(path));

    auto tryCandidate = [&](const std::filesystem::path& candidate, bool requireStemOrGuidMatch) -> bool {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(candidate, ec) || ec) return false;
        easy_libmeta::LibraryMeta loaded;
        std::string ignoredErr;
        if (!easy_libmeta::load_library_meta_file(candidate, loaded, &ignoredErr)) return false;
        if (!expectedGuid.empty() &&
            !eobjparse::library_identity::same(path, loaded.guid, path, expectedGuid)) {
            return false;
        }
        if (requireStemOrGuidMatch && expectedGuid.empty() && !stem.empty() && !loaded.file_stem.empty() &&
            !eobjparse::library_identity::equal(loaded.file_stem, stem)) {
            return false;
        }
        out = std::move(loaded);
        return true;
    };

    if (EndsWithMetaJson(path)) {
        return tryCandidate(fsPath, false);
    }
    if (const std::filesystem::path pkgMeta = edk::pkg::find_meta_json(fsPath, stem); !pkgMeta.empty()) {
        const bool isGenericLibMeta =
            edk::pkg::iequals_ascii(edk::pkg::path_to_utf8(pkgMeta.filename()), edk::pkg::kMetaFileName);
        if (tryCandidate(pkgMeta, isGenericLibMeta)) return true;
    }
    if (!stem.empty()) {
        const std::filesystem::path namedSidecar = dir / FsPathFromUtf8(stem + ".meta.json");
        if (tryCandidate(namedSidecar, false)) return true;
    }
    const std::filesystem::path genericSidecar = dir / "lib.meta.json";
    return tryCandidate(genericSidecar, true);
}

project::InstalledLibraryInfo MetaToInstalledInfo(const easy_libmeta::LibraryMeta& meta,
                                                  const std::string& path) {
    project::InstalledLibraryInfo info;
    info.path = path;
    info.guid = meta.guid;
    info.name = meta.name;
    info.formatVersion = meta.format_version;
    info.major = meta.version.major;
    info.minor = meta.version.minor;
    info.build = meta.version.build;
    info.language = meta.language;
    info.state = meta.state;
    info.commandCount = static_cast<i32>(meta.commands.size());
    info.dataTypeCount = static_cast<i32>(meta.types.size());
    info.constantCount = static_cast<i32>(meta.constants.size());
    info.requiredSystemMajor = meta.requirements.sys_major;
    info.requiredSystemMinor = meta.requirements.sys_minor;
    info.requiredCoreMajor = meta.requirements.core_major;
    info.requiredCoreMinor = meta.requirements.core_minor;
    info.notifyPresent = true;
    return info;
}

}  // namespace

std::optional<project::InstalledLibraryInfo> ProbeSupportLibrary(const std::string& path,
                                                                 std::string& error) {
    easy_libmeta::LibraryMeta meta;
    if (TryLoadSidecarMeta(path, {}, meta)) {
        error.clear();
        return MetaToInstalledInfo(meta, path);
    }
    const auto line = RequestProbe(path, error);
    return line ? ParseProbeLine(*line, error) : std::nullopt;
}

std::optional<SupportLibraryNames> ProbeSupportLibraryNames(
    const std::string& path, std::string_view expectedGuid, std::string& error) {
    easy_libmeta::LibraryMeta meta;
    if (TryLoadSidecarMeta(path, expectedGuid, meta)) {
        SupportLibraryNames names;
        names.commands.reserve(meta.commands.size());
        for (const auto& cmd : meta.commands) names.commands.push_back(cmd.name);
        names.constants.reserve(meta.constants.size());
        for (const auto& c : meta.constants) names.constants.push_back(c.name);
        error.clear();
        return names;
    }
    const auto line = RequestProbe(path + "\tnames", error);
    if (!line)
        return std::nullopt;
    const auto installed = ParseProbeLine(*line, error);
    if (!installed || !eobjparse::library_identity::same(path, installed->guid, path, expectedGuid) ||
        installed->commandCount < 0 || installed->constantCount < 0) {
        error = "sdkprobe 返回的支持库名称表与绑定不一致";
        return std::nullopt;
    }
    auto fields = SplitTabs(*line);
    const auto commandEnd = 17 + static_cast<std::size_t>(installed->commandCount);
    if (fields.size() != commandEnd + static_cast<std::size_t>(installed->constantCount)) {
        error = "sdkprobe 返回的支持库名称数量无效";
        return std::nullopt;
    }
    return SupportLibraryNames{
        {fields.begin() + 17, fields.begin() + commandEnd},
        {fields.begin() + commandEnd, fields.end()}};
}

std::optional<project::LibraryCommandInfo> ProbeSupportCommand(
    const std::string& path, std::string_view expectedGuid, u32 command, std::string& error) {
    easy_libmeta::LibraryMeta meta;
    if (TryLoadSidecarMeta(path, expectedGuid, meta)) {
        if (command >= meta.commands.size()) {
            error = "离线 lib.meta.json 中命令索引越界";
            return std::nullopt;
        }
        const auto& cmd = meta.commands[command];
        project::LibraryCommandInfo result;
        result.category = cmd.category;
        result.state = cmd.state;
        result.returnType = cmd.return_type;
        result.reserved = cmd.syntax_key;
        result.argumentCount = static_cast<i32>(cmd.args.size());
        result.name = cmd.name;
        result.bindsMemberEvent =
            cmd.category == -1 && cmd.args.size() == 1 &&
            cmd.args[0].type == edk::abi::sdt_sub_ptr &&
            std::string_view(cmd.english).starts_with(project::kMemberEventPrefix);
        result.arguments.reserve(cmd.args.size());
        for (const auto& arg : cmd.args) {
            result.arguments.push_back({arg.type, arg.state, arg.name});
        }
        if (cmd.category < 0) {
            for (std::size_t ti = 0; ti < meta.types.size(); ++ti) {
                const auto& m = meta.types[ti].method_cmd_ids;
                if (std::ranges::find(m, static_cast<std::int32_t>(command)) != m.end()) {
                    result.ownerTypes.push_back(static_cast<u16>(ti + 1));
                }
            }
        }
        error.clear();
        return result;
    }
    const auto line = RequestProbe(path + '\t' + std::to_string(command), error);
    if (!line)
        return std::nullopt;
    const auto installed = ParseProbeLine(*line, error);
    if (!installed)
        return std::nullopt;
    if (!eobjparse::library_identity::same(path, installed->guid, path, expectedGuid)) {
        error = "sdkprobe 返回的支持库 GUID 与绑定不一致";
        return std::nullopt;
    }
    const auto fields = SplitTabs(*line);
    long long category, state, returnType, reserved, argumentCount;
    if (fields.size() < 22 || !ParseNumber(fields[17], category) ||
        !ParseNumber(fields[18], state) || !ParseNumber(fields[19], returnType) ||
        !ParseNumber(fields[20], reserved) || !ParseNumber(fields[21], argumentCount) ||
        category < -32768 || category > 32767 || state < 0 || state > 0xFFFF ||
        returnType < 0 || returnType > 0xFFFFFFFFLL || reserved < 0 || reserved > 0xFFFF ||
        argumentCount < 0 || argumentCount > 0x7FFFFFFF) {
        error = "sdkprobe 返回的命令字段无效";
        return std::nullopt;
    }
    project::LibraryCommandInfo result{static_cast<i16>(category), static_cast<u16>(state),
                                       static_cast<u32>(returnType), static_cast<u16>(reserved),
                                       static_cast<i32>(argumentCount), {}};
    for (std::size_t index = 22; index < fields.size(); ++index) {
        if (fields[index] == "args" || fields[index] == "named-args" || fields[index] == "event-args") {
            result.bindsMemberEvent = fields[index] == "event-args";
            const bool named = fields[index] != "args";
            const std::size_t stride = named ? 3 : 2;
            if (fields.size() - index - 1 != static_cast<std::size_t>(argumentCount) * stride + named) {
                error = "sdkprobe 返回的参数个数无效";
                return std::nullopt;
            }
            ++index;
            if (named)
                result.name = fields[index++];
            for (; index < fields.size(); index += stride) {
                long long type, flags;
                if (!ParseNumber(fields[index], type) || type < 0 || type > 0xFFFFFFFFLL ||
                    !ParseNumber(fields[index + 1], flags) || flags < 0 || flags > 0xFFFFFFFFLL) {
                    error = "sdkprobe 返回的参数字段无效";
                    return std::nullopt;
                }
                result.arguments.push_back({static_cast<u32>(type), static_cast<u32>(flags),
                                            named ? std::string(fields[index + 2]) : std::string{}});
            }
            break;
        }
        long long owner;
        if (!ParseNumber(fields[index], owner) || owner < 1 || owner > installed->dataTypeCount ||
            owner > 65535 || category >= 0 || (!result.ownerTypes.empty() && owner <= result.ownerTypes.back())) {
            error = "sdkprobe 返回的成员命令所属类型无效";
            return std::nullopt;
        }
        result.ownerTypes.push_back(static_cast<u16>(owner));
    }
    return result;
}

std::optional<u32> ProbeLibraryTypeState(
    const std::string& path, std::string_view expectedGuid, u16 type, std::string& error,
    std::string* typeName) {
    easy_libmeta::LibraryMeta meta;
    if (TryLoadSidecarMeta(path, expectedGuid, meta)) {
        if (type == 0 || type > meta.types.size()) return std::nullopt;
        const auto& dt = meta.types[type - 1];
        if (typeName) *typeName = dt.name;
        error.clear();
        return dt.state;
    }
    const auto line = RequestProbe(path + "\tstate:" + std::to_string(type), error);
    if (!line)
        return std::nullopt;
    const auto library = ParseProbeLine(*line, error);
    const auto fields = SplitTabs(*line);
    long long state = 0;
    if (!library || library->guid != expectedGuid || (fields.size() != 18 && fields.size() != 19) ||
        !ParseNumber(fields[17], state) || state < 0 || state > 0xFFFFFFFFLL)
        return std::nullopt;
    if (typeName && fields.size() == 19) *typeName = fields[18];
    return static_cast<u32>(state);
}

std::optional<i32> ProbeEnumElement(
    const std::string& path, std::string_view expectedGuid, u16 type, u32 ordinal, std::string& error) {
    const auto line = RequestProbe(path + "\tenum:" + std::to_string(type) + ':' + std::to_string(ordinal), error);
    if (!line)
        return std::nullopt;
    const auto library = ParseProbeLine(*line, error);
    if (!library)
        return std::nullopt;
    const auto fields = SplitTabs(*line);
    long long value;
    if (library->guid != expectedGuid || fields.size() != 18 ||
        !ParseNumber(fields[17], value) || value < -0x80000000LL || value > 0x7FFFFFFFLL) {
        error = "sdkprobe 返回的枚举成员记录无效";
        return std::nullopt;
    }
    return static_cast<i32>(value);
}

std::optional<project::LibraryConstantValue> ProbeLibraryConstant(
    const std::string& path, std::string_view expectedGuid, u16 ordinal, std::string& error) {
    easy_libmeta::LibraryMeta meta;
    if (TryLoadSidecarMeta(path, expectedGuid, meta)) {
        if (ordinal == 0 || ordinal > meta.constants.size()) return std::nullopt;
        const auto& c = meta.constants[ordinal - 1];
        error.clear();
        switch (c.kind) {
            case edk::abi::ConstType::Bool: return c.bool_value;
            case edk::abi::ConstType::Num:  return c.num_value;
            case edk::abi::ConstType::Text: return c.text_value;
            default: return std::nullopt;
        }
    }
    const auto line = RequestProbe(path + "\tconst:" + std::to_string(ordinal), error);
    if (!line)
        return std::nullopt;
    const auto library = ParseProbeLine(*line, error);
    if (!library)
        return std::nullopt;
    const auto fields = SplitTabs(*line);
    if (library->guid != expectedGuid || fields.size() != 18) {
        error = "sdkprobe 返回的常量记录无效";
        return std::nullopt;
    }
    const auto field = fields[17];
    if (field == "b0" || field == "b1")
        return field == "b1";
    if (field.starts_with('x') && field.size() % 2 == 1) {
        std::string literal;
        for (std::size_t at = 1; at < field.size(); at += 2) {
            unsigned byte = 0;
            const char* first = field.data() + at;
            const auto result = std::from_chars(first, first + 2, byte, 16);
            if (result.ec != std::errc{} || result.ptr != first + 2 || byte == 0) {
                error = "sdkprobe 返回的文本常量无效";
                return std::nullopt;
            }
            literal.push_back(static_cast<char>(byte));
        }
        return literal;
    }
    if (!field.starts_with('n')) {
        error = "sdkprobe 返回的常量类型无效";
        return std::nullopt;
    }
    const auto number = field.substr(1);
    u64 bits = 0;
    const auto result = std::from_chars(number.data(), number.data() + number.size(), bits);
    if (result.ec != std::errc{} || result.ptr != number.data() + number.size()) {
        error = "sdkprobe 返回的数值常量无效";
        return std::nullopt;
    }
    return std::bit_cast<double>(bits);
}

std::optional<double> ProbeNumericConstant(
    const std::string& path, std::string_view expectedGuid, u16 ordinal, std::string& error) {
    if (const auto value = ProbeLibraryConstant(path, expectedGuid, ordinal, error))
        if (const auto* number = std::get_if<double>(&*value))
            return *number;
    return std::nullopt;
}

std::optional<std::vector<project::LibraryUnitEvent>> ProbeUnitEvents(
    const std::string& path, std::string_view expectedGuid, u16 type, std::string& error) {
    const auto line = RequestProbe(path + "\tevents:" + std::to_string(type), error);
    if (!line)
        return std::nullopt;
    const auto library = ParseProbeLine(*line, error);
    if (!library)
        return std::nullopt;
    const auto fields = SplitTabs(*line);
    std::size_t at = 17;
    const auto read = [&](u32& value) {
        long long number = 0;
        if (at == fields.size() || !ParseNumber(fields[at++], number) || number < 0 || number > 0xFFFFFFFFLL)
            return false;
        value = static_cast<u32>(number);
        return true;
    };
    const auto invalid = [&]() -> std::optional<std::vector<project::LibraryUnitEvent>> {
        error = "sdkprobe 返回的组件事件记录无效";
        return std::nullopt;
    };
    u32 count = 0;
    if (library->guid != expectedGuid || !read(count) || count > (fields.size() - at) / 3)
        return invalid();

    std::vector<project::LibraryUnitEvent> events;
    events.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        if (at == fields.size())
            return invalid();
        project::LibraryUnitEvent event{fields[at++], 0, {}};
        u32 arguments = 0;
        if (!read(event.resultType) || !read(arguments) || arguments > (fields.size() - at) / 2)
            return invalid();
        event.arguments.resize(arguments);
        for (auto& arg : event.arguments)
            if (!read(arg.type) || !read(arg.flags))
                return invalid();
        events.push_back(std::move(event));
    }
    if (at != fields.size())
        return invalid();
    return events;
}

std::optional<project::LibraryUnitProperty> ProbeUnitProperty(
    const std::string& path, std::string_view expectedGuid, u16 type, u32 property, std::string& error) {
    const auto line = RequestProbe(path + "\tprop:" + std::to_string(type) + ':' + std::to_string(property), error);
    if (!line)
        return std::nullopt;
    const auto library = ParseProbeLine(*line, error);
    if (!library)
        return std::nullopt;
    const auto fields = SplitTabs(*line);
    long long dataType, state;
    if (library->guid != expectedGuid || (fields.size() != 19 && fields.size() != 21) ||
        !ParseNumber(fields[17], dataType) || dataType < 0 || dataType > 65535 ||
        !ParseNumber(fields[18], state) || state < 0 || state > 65535) {
        error = "sdkprobe 返回的组件属性记录无效";
        return std::nullopt;
    }
    return project::LibraryUnitProperty{
        static_cast<edk::abi::PropertyKind>(dataType),
        static_cast<edk::abi::PropertyState>(state),
        fields.size() == 21 ? std::string(fields[19]) : std::string{},
        fields.size() == 21 ? std::string(fields[20]) : std::string{}};
}

std::optional<project::LibraryObjectLayout> ProbeObjectLayout(
    const std::string& path, std::string_view expectedGuid, u16 type, std::string& error) {
    const auto line = RequestProbe(path + "\ttype:" + std::to_string(type), error);
    if (!line)
        return std::nullopt;
    const auto library = ParseProbeLine(*line, error);
    if (!library)
        return std::nullopt;
    const auto fields = SplitTabs(*line);
    long long size, constructor, destructor, copy;
    if (library->guid != expectedGuid || fields.size() < 21 || !ParseNumber(fields[17], size) ||
        !ParseNumber(fields[18], constructor) || !ParseNumber(fields[19], destructor) || !ParseNumber(fields[20], copy) || size < 0 ||
        size > 65535 || constructor < -1 || constructor >= library->commandCount ||
        destructor < -1 || destructor >= library->commandCount ||
        copy < -1 || copy >= library->commandCount ||
        (constructor >= 0 && (constructor == destructor || constructor == copy)) ||
        (destructor >= 0 && destructor == copy)) {
        error = "sdkprobe 返回的对象生命周期记录无效";
        return std::nullopt;
    }
    if (fields.size() != 21 + 2 * static_cast<std::size_t>(size)) {
        error = "sdkprobe 返回的对象成员数量无效";
        return std::nullopt;
    }
    project::LibraryObjectLayout layout{};
    using program::BuiltinType;
    for (std::size_t i = 21; i < fields.size(); i += 2) {
        long long rawType;
        if (!ParseNumber(fields[i], rawType) || rawType <= 0 || rawType > UINT32_MAX) {
            error = "sdkprobe 返回的对象成员类型无效";
            return std::nullopt;
        }
        project::LibraryObjectField field{layout.storageDwords * static_cast<u32>(sizeof(u32)),
            static_cast<u32>(rawType), std::nullopt, {}};
        const auto fieldType = static_cast<BuiltinType>(field.type);
        const u32 dwords = field.type <= UINT16_MAX ? 1 : program::BuiltinSlotDwords(field.type);
        if (!dwords) {
            error = "尚未支持该 SDK 对象成员类型";
            return std::nullopt;
        }
        layout.storageDwords += dwords;
        const auto& value = fields[i + 1];
        if (fieldType == BuiltinType::Text && value.starts_with('x') && value.size() % 2 == 1) {
            auto& literal = field.textDefault.emplace();
            for (std::size_t j = 1; j < value.size(); j += 2) {
                unsigned byte = 0;
                const char* end = value.data() + j + 2;
                const auto parsed = std::from_chars(end - 2, end, byte, 16);
                if (parsed.ec != std::errc{} || parsed.ptr != end || byte == 0) {
                    error = "sdkprobe 返回的文本默认值无效";
                    return std::nullopt;
                }
                literal.push_back(static_cast<char>(byte));
            }
        } else if (value != "-") {
            long long scalar;
            if (fieldType == BuiltinType::Text || !ParseNumber(value, scalar) || scalar < INT32_MIN || scalar > INT32_MAX) {
                error = "sdkprobe 返回的成员默认值无效";
                return std::nullopt;
            }
            field.scalarDefault = static_cast<i32>(scalar);
        }
        layout.fields.push_back(std::move(field));
    }
    // NativeStorageReference59 gives an opaque zero-field type one DWORD.
    if (!layout.storageDwords)
        layout.storageDwords = 1;
    if (constructor >= 0)
        layout.constructor = static_cast<u32>(constructor);
    if (destructor >= 0)
        layout.destructor = static_cast<u32>(destructor);
    if (copy >= 0)
        layout.copy = static_cast<u32>(copy);
    return layout;
}

std::optional<std::vector<project::LibraryAttrSchema>> ProbeLibraryAttrSchemas(
    const std::string& path, std::string_view expectedGuid, std::string& error) {
    easy_libmeta::LibraryMeta meta;
    if (TryLoadSidecarMeta(path, expectedGuid, meta)) {
        std::vector<project::LibraryAttrSchema> out;
        out.reserve(meta.attr_schemas.size());
        for (const auto& s : meta.attr_schemas) {
            out.push_back(project::LibraryAttrSchema{
                s.name, s.alias, s.default_value, s.enum_options,
                s.target_mask, s.value_kind, s.flags,
                s.hook_cmd_slot, s.hook_flags, 0xFFFFFFFFu});
        }
        error.clear();
        return out;
    }
    const auto line = RequestProbe(path + "\tattrs", error);
    if (!line)
        return std::nullopt;
    const auto library = ParseProbeLine(*line, error);
    if (!library || !eobjparse::library_identity::same(path, library->guid, path, expectedGuid)) {
        error = "sdkprobe 返回的扩展属性表与支持库绑定不一致";
        return std::nullopt;
    }
    const auto fields = SplitTabs(*line);
    long long count = 0;
    if (fields.size() < 18 || !ParseNumber(fields[17], count) || count < 0 || count > 1024) {
        error = "sdkprobe 返回的扩展属性表计数无效";
        return std::nullopt;
    }
    const std::size_t cnt = static_cast<std::size_t>(count);
    std::size_t stride = 9u;
    if (cnt == 0u) {
        if (fields.size() != 18u) {
            error = "sdkprobe 返回的扩展属性表字段数无效";
            return std::nullopt;
        }
    } else if (fields.size() == 18u + cnt * 9u) {
        stride = 9u;
    } else if (fields.size() == 18u + cnt * 7u) {
        stride = 7u;
    } else {
        error = "sdkprobe 返回的扩展属性表字段数无效";
        return std::nullopt;
    }
    std::vector<project::LibraryAttrSchema> out;
    out.reserve(cnt);
    for (std::size_t i = 0; i < cnt; ++i) {
        const std::size_t base = 18u + i * stride;
        long long targetMask = 0, valueKind = 0, flags = 0;
        long long hookCmdSlot = edk::attrs::kNoHookCmdSlot, hookFlags = 0;
        if (!ParseNumber(fields[base + 4], targetMask) || targetMask < 0 || targetMask > UINT32_MAX ||
            !ParseNumber(fields[base + 5], valueKind) || valueKind < 0 || valueKind > 255 ||
            !ParseNumber(fields[base + 6], flags) || flags < 0 || flags > 65535) {
            error = "sdkprobe 返回的扩展属性元信息无效";
            return std::nullopt;
        }
        if (stride == 9u) {
            if (!ParseNumber(fields[base + 7], hookCmdSlot) ||
                hookCmdSlot < INT32_MIN || hookCmdSlot > INT32_MAX ||
                !ParseNumber(fields[base + 8], hookFlags) || hookFlags < 0 || hookFlags > UINT32_MAX) {
                error = "sdkprobe 返回的扩展属性槽号信息无效";
                return std::nullopt;
            }
        }
        out.push_back(project::LibraryAttrSchema{
            fields[base + 0],
            fields[base + 1],
            fields[base + 2],
            fields[base + 3],
            static_cast<u32>(targetMask),
            static_cast<u8>(valueKind),
            static_cast<u16>(flags),
            static_cast<i32>(hookCmdSlot),
            static_cast<u32>(hookFlags),
            0xFFFFFFFFu,
        });
    }
    return out;
}

std::optional<edk::platform::TableSnapshot> ProbeLibraryPlatformTable(
    const std::string& path, std::string_view expectedGuid, std::string& error) {
    error.clear();
    easy_libmeta::LibraryMeta meta;
    if (TryLoadSidecarMeta(path, expectedGuid, meta)) {
        error.clear();
        return meta.platform_table;
    }
    const auto line = RequestProbe(path + "\tplatforms", error);
    if (!line)
        return std::nullopt;
    const auto library = ParseProbeLine(*line, error);
    if (!library || !eobjparse::library_identity::same(path, library->guid, path, expectedGuid)) {
        error = "sdkprobe 返回的扩展平台表与支持库绑定不一致";
        return std::nullopt;
    }
    const auto fields = SplitTabs(*line);
    if (fields.size() < 18) {
        error = "sdkprobe 返回的扩展平台表字段不足";
        return std::nullopt;
    }
    if (fields[17] == "0") {
        error.clear();
        return std::nullopt;
    }
    std::uint64_t libOs = 0, defaultCmdOs = 0, defaultTypeOs = 0, tableFlags = 0, overrideCount = 0;
    if (fields[17] != "1" || fields.size() < 23 ||
        !ParseUnsigned64(fields[18], libOs) ||
        !ParseUnsigned64(fields[19], defaultCmdOs) ||
        !ParseUnsigned64(fields[20], defaultTypeOs) ||
        !ParseUnsigned64(fields[21], tableFlags) || tableFlags > UINT32_MAX ||
        !ParseUnsigned64(fields[22], overrideCount) ||
        overrideCount > edk::platform::kMaxPlatformOverrides) {
        error = "sdkprobe 返回的扩展平台表头无效";
        return std::nullopt;
    }
    if (fields.size() != 23 + static_cast<std::size_t>(overrideCount) * 4u) {
        error = "sdkprobe 返回的扩展平台表覆盖项数量无效";
        return std::nullopt;
    }
    edk::platform::TableSnapshot out;
    out.lib_os = libOs;
    out.default_cmd_os = defaultCmdOs;
    out.default_type_os = defaultTypeOs;
    out.table_flags = static_cast<std::uint32_t>(tableFlags);
    out.overrides.reserve(static_cast<std::size_t>(overrideCount));
    for (std::size_t i = 0; i < static_cast<std::size_t>(overrideCount); ++i) {
        const std::size_t base = 23 + i * 4u;
        std::uint64_t kind = 0, index = 0, mode = 0, osMask = 0;
        if (!ParseUnsigned64(fields[base + 0], kind) || kind > UINT32_MAX ||
            !ParseUnsigned64(fields[base + 1], index) || index > UINT32_MAX ||
            !ParseUnsigned64(fields[base + 2], mode) || mode > UINT32_MAX ||
            !ParseUnsigned64(fields[base + 3], osMask)) {
            error = "sdkprobe 返回的扩展平台表覆盖项无效";
            return std::nullopt;
        }
        out.overrides.push_back(edk::platform::platform_override{
            static_cast<std::uint32_t>(kind),
            static_cast<std::uint32_t>(index),
            static_cast<std::uint32_t>(mode),
            0u,
            osMask,
        });
    }
    return out;
}

}  // namespace easyc::rt
