#include "rust_gen.hpp"
#include "scaffold.hpp"

#include "easyc/util/library_text.hpp"
#include "easyc/util/text.hpp"
#include <edk/text.hpp>
#include <windows.h>

#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <unordered_set>
#include <vector>

namespace fne_scaffold {
namespace {

namespace fs = std::filesystem;
using easyc::text::DecodeLibraryText;
using easyc::text::Utf8ToWide;
using easyc::text::WideToUtf8;

void Print(std::string_view text, DWORD stream = STD_OUTPUT_HANDLE) {
    const auto handle = GetStdHandle(stream);
    DWORD mode = 0;
    if (GetConsoleMode(handle, &mode)) {
        const auto wide = Utf8ToWide(text);
        DWORD count = 0;
        WriteConsoleW(handle, wide.data(), static_cast<DWORD>(wide.size()), &count, nullptr);
    } else {
        (stream == STD_OUTPUT_HANDLE ? std::cout : std::cerr) << text;
    }
}

std::runtime_error WinError(std::string_view description, DWORD code) {
    return std::runtime_error(std::format("{}（Windows 错误 {}）", description, code));
}

fs::path ToolDirectory() {
    std::wstring path(32768, L'\0');
    const auto count = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (!count || count >= path.size())
        throw WinError("无法定位工具所在目录", GetLastError());
    path.resize(count);
    return fs::path(path).parent_path();
}

fs::path ToolIncludeDirectory() {
    return ToolDirectory() / L"include";
}

fs::path ToolRustSdkDirectory() {
    return ToolDirectory() / L"rust-sdk";
}

enum class OutputLanguage { Cpp, Rust };

bool EqualsIgnoreCase(std::wstring_view a, std::wstring_view b) {
    return a.size() == b.size() &&
        CompareStringOrdinal(a.data(), static_cast<int>(a.size()),
                             b.data(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
}

void CheckTable(std::int32_t count, const void* entries, std::string_view name) {
    if (count < 0 || count > 65535 || (count && !entries))
        throw std::runtime_error(std::format("{}的数量或指针无效", name));
}

void CheckMetadata(const abi::lib_info& library) {
    if (!abi::is_supported_lib_format_ver(library.m_dwLibFormatVer))
        throw std::runtime_error("GetNewInf 返回了当前 EDK 不支持的库格式");
    if (!easyc::text::IsSupportedLibraryLanguage(library.m_nLanguage))
        throw std::runtime_error("GetNewInf 返回了未知的支持库编码");
    CheckTable(library.m_nCmdCount, library.m_pBeginCmdInfo, "命令表");
    CheckTable(library.m_nDataTypeCount, library.m_pDataType, "数据类型表");
    CheckTable(library.m_nLibConstCount, library.m_pLibConst, "常量表");
    CheckTable(library.m_nCategoryCount, library.m_szzCategory, "分类表");
    for (std::int32_t i = 0; i < library.m_nCmdCount; ++i) {
        const auto& command = library.m_pBeginCmdInfo[i];
        CheckTable(command.m_nArgCount, command.m_pBeginArgInfo, std::format("命令 {} 的参数表", i));
    }
    for (std::int32_t i = 0; i < library.m_nDataTypeCount; ++i) {
        const auto& type = library.m_pDataType[i];
        CheckTable(type.m_nCmdCount, type.m_pnCmdsIndex, "类型的成员命令表");
        CheckTable(type.m_nElementCount, type.m_pElementBegin, "类型的成员字段表");
        for (const auto member : std::span(type.m_pnCmdsIndex, static_cast<std::size_t>(type.m_nCmdCount))) {
            if (member < 0 || member >= library.m_nCmdCount)
                throw std::runtime_error(std::format("类型 {} 的成员命令编号 {} 无效", i, member));
        }
    }
}

class ProjectDirectory {
public:
    explicit ProjectDirectory(const fs::path& destination)
        : destination_(destination), staging_(destination.parent_path() /
              std::format(L".edk-scaffold-{}", GetCurrentProcessId())) {
        if (destination_.filename().empty())
            throw std::runtime_error("请指定一个新的工程目录");
        if (fs::exists(destination_))
            throw std::runtime_error("目标目录已存在，请指定一个新目录");
        fs::create_directories(destination_.parent_path());
        if (!fs::create_directory(staging_))
            throw std::runtime_error("无法创建工程临时目录");
    }

    ProjectDirectory(const ProjectDirectory&) = delete;
    ProjectDirectory& operator=(const ProjectDirectory&) = delete;

    ~ProjectDirectory() {
        if (!staging_.empty()) {
            std::error_code error;
            fs::remove_all(staging_, error);
        }
    }

    const fs::path& path() const { return staging_; }

    void Publish() {
        if (!MoveFileExW(staging_.c_str(), destination_.c_str(), MOVEFILE_WRITE_THROUGH))
            throw WinError("无法提交生成的工程目录", GetLastError());
        staging_.clear();
    }

private:
    fs::path destination_;
    fs::path staging_;
};

std::ofstream Output(const fs::path& path) {
    std::ofstream out;
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out.open(path, std::ios::binary);
    return out;
}

void WriteFile(const fs::path& path, std::string_view text) {
    auto out = Output(path);
    out << text;
    out.close();
}

bool RemoveNamePrefix(std::string& name, std::string_view prefix) {
    if (prefix.empty() || name.size() <= prefix.size() || LowerAscii(name.substr(0, prefix.size())) != prefix)
        return false;
    name.erase(0, prefix.size());
    return true;
}

std::string SourceFilename(std::string name, std::int32_t index, std::unordered_set<std::string>& used) {
    if (name.size() > 100) name.resize(100);
    constexpr std::string_view windowsDevices[] = {
        "con", "prn", "aux", "nul", "com1", "com2", "com3", "com4", "com5", "com6", "com7", "com8", "com9",
        "lpt1", "lpt2", "lpt3", "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9",
    };
    for (const auto device : windowsDevices)
        if (LowerAscii(name) == device) { name += '_'; break; }

    const auto base = name;
    for (std::int32_t suffix = 0; !used.insert(LowerAscii(name)).second; ++suffix) {
        name = base + '_' + std::to_string(index);
        if (suffix) name += '_' + std::to_string(suffix);
    }
    return name + ".cpp";
}

std::string CommandFilename(const CommandSymbol& symbol, std::string_view libraryPrefix,
                            std::string_view notifyPrefix, std::string_view owner,
                            std::int32_t index, std::unordered_set<std::string>& used) {
    auto name = symbol.english_fallback;
    if (name.empty()) {
        name = symbol.function;
        if (!RemoveNamePrefix(name, notifyPrefix)) RemoveNamePrefix(name, libraryPrefix);
    }
    if (!owner.empty()) {
        const auto className = owner.substr(owner.rfind(':') + 1);
        RemoveNamePrefix(name, LowerAscii(std::string(className) + '_'));
        name = "class_" + std::string(className) + '_' + name;
    }
    return SourceFilename(std::move(name), index, used);
}

std::string RecordFilename(const char* englishName, std::string_view fallback, std::int32_t index,
                           std::unordered_set<std::string>& used) {
    return SourceFilename(englishName && IsIdentifier(englishName) ? std::string(englishName)
        : std::string(fallback) + std::to_string(index), index, used);
}

void WriteCMake(const fs::path& root, std::string_view name) {
    auto out = Output(root / "CMakeLists.txt");
    out << R"cmake(cmake_minimum_required(VERSION 3.20)
project(edk_support_library LANGUAGES CXX)

if(NOT WIN32 OR NOT MSVC)
    message(FATAL_ERROR "此支持库工程使用 Windows MSVC 工具链。")
endif()
)cmake";
    out << "if(NOT CMAKE_SIZEOF_VOID_P EQUAL " << sizeof(void*) << ")\n"
        << "    message(FATAL_ERROR \"原支持库为 " << (sizeof(void*) == 4 ? "x86" : "x64")
        << "，请使用对应的编译目标。\")\nendif()\n\n"
        << "set(library_name [[" << name << "]])\n";
    out << R"cmake(set(EDK_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/sdk/include" CACHE PATH "EDK 头文件目录")
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_CXX_EXTENSIONS OFF)

file(GLOB commands CONFIGURE_DEPENDS "commands/*.cpp")
file(GLOB records CONFIGURE_DEPENDS "types/*.cpp" "constants/*.cpp")

add_library(edk_dynamic SHARED library.cpp ${commands} ${records})
set_target_properties(edk_dynamic PROPERTIES PREFIX "" OUTPUT_NAME "${library_name}"
    SUFFIX ".fne" ARCHIVE_OUTPUT_NAME "${library_name}_import")
add_library(edk_static STATIC library.cpp ${commands})
target_compile_definitions(edk_static PRIVATE __E_STATIC_LIB)
set_target_properties(edk_static PROPERTIES PREFIX "" OUTPUT_NAME "${library_name}_static")

foreach(target edk_dynamic edk_static)
    target_include_directories(${target} PRIVATE "${EDK_INCLUDE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
    target_precompile_headers(${target} PRIVATE <library.hpp>)
    target_compile_features(${target} PRIVATE cxx_std_23)
    target_compile_options(${target} PRIVATE /utf-8 /EHsc /W3)
    set_target_properties(${target} PROPERTIES UNITY_BUILD OFF INTERPROCEDURAL_OPTIMIZATION OFF)
endforeach()
)cmake";
    out.close();
}

void WriteReadme(const fs::path& root, std::string_view name, std::string_view registry_stem) {
    auto out = Output(root / "README.md");
    out << "# " << name << " 支持库工程\n\n"
        << "在 `commands/` 里填写各命令的 `implement` 函数。能识别的类声明位于 `library.hpp`，"
           "类方法通过 `edk::self<T>` 访问对象。有特殊传址或存储布局的命令可直接填写 ABI 入口。\n\n"
        << "命令文件同时声明参数和原编号。类型和常量在 `types/` 和 `constants/` 中各自登记。"
           "新增文件可使用 EDK 的 `EDK_DEFINE_CMD`、`EDK_DEFINE_METHOD` 等宏，库标识使用 `" << registry_stem << "`。"
           "`library.cpp` 提供库身份和宿主通知，`commands.tsv` 记录原符号、生成后的链接名和源文件。"
           "库的语言标记和文本均为 UTF-8。\n\n"
        << "在 VS2026 的 " << (sizeof(void*) == 4 ? "x86" : "x64") << " 开发者命令行构建。\n\n"
        << "~~~powershell\ncmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release\n"
           "cmake --build build\n~~~\n\n"
        << "也可以直接在 Visual Studio 打开此 CMake 工程。生成的动态支持库为 "
        << name << ".fne，静态库为 " << name << "_static.lib。\n\n"
        << "如有窗体组件，`components.hpp` 提供类内创建入口。组件行为、其余回调、位图资源和 IDE 插件由实现者补齐。"
           "补齐实现之前可把生成的支持库放在独立的测试目录。\n";
    out.close();
}

void WriteProject(const fs::path& source, const fs::path& destination,
                  const fs::path& include, const abi::lib_info& library,
                  const Symbols& symbols, std::string_view dependencies) {
    ProjectDirectory project(destination);
    const auto& root = project.path();
    fs::create_directory(root / L"commands");
    fs::create_directory(root / L"types");
    fs::create_directory(root / L"constants");
    fs::create_directories(root / L"sdk/include");
    fs::copy_file(include / L"edk.hpp", root / L"sdk/include/edk.hpp");
    fs::copy(include / L"edk", root / L"sdk/include/edk", fs::copy_options::recursive);

    const auto name = BinaryStem(source);
    const auto stem = SymbolStem(name);
    auto header = Output(root / L"library.hpp");
    header << "#pragma once\n\n#include <edk.hpp>\n\nnamespace abi = edk::abi;\n";
    const auto commandClasses = WriteClasses(header, library);
    header.close();

    const auto types = std::span(library.m_pDataType, static_cast<std::size_t>(library.m_nDataTypeCount));
    for (const auto& type : types) {
        if (!HasComponentInterface(type)) continue;
        auto components = Output(root / L"components.hpp");
        WriteComponents(components, library, stem);
        components.close();
        break;
    }
    {
        auto out = Output(root / L"library.cpp");
        WriteLibrary(out, library, symbols, dependencies, stem);
        out.close();
    }
    std::unordered_set<std::string> typeFilenames;
    for (std::int32_t index = 0; index < library.m_nDataTypeCount; ++index) {
        const auto filename = RecordFilename(types[index].m_szEgName, "type_", index, typeFilenames);
        auto out = Output(root / L"types" / fs::path(filename));
        WriteType(out, library, index, stem);
        out.close();
    }
    std::unordered_set<std::string> constFilenames;
    for (std::int32_t index = 0; index < library.m_nLibConstCount; ++index) {
        const auto filename = RecordFilename(library.m_pLibConst[index].m_szEgName, "constant_", index, constFilenames);
        auto out = Output(root / L"constants" / fs::path(filename));
        WriteConstant(out, library, index, stem);
        out.close();
    }
    auto table = Output(root / L"commands.tsv");
    table << "\xEF\xBB\xBF编号\t命令名\t原符号\t生成符号\t源文件\n";
    const auto libraryPrefix = LowerAscii(stem) + '_';
    auto notifyPrefix = LowerAscii(symbols.original_notify);
    constexpr std::string_view notifyName = "processnotifylib";
    if (notifyPrefix.ends_with(notifyName)) notifyPrefix.resize(notifyPrefix.size() - notifyName.size());
    else notifyPrefix.clear();
    std::unordered_set<std::string> usedFilenames;
    for (std::int32_t index = 0; index < library.m_nCmdCount; ++index) {
        const auto& command = library.m_pBeginCmdInfo[index];
        const auto& symbol = symbols.commands[static_cast<std::size_t>(index)];
        const auto& owner = commandClasses[index];
        const auto filename = CommandFilename(symbol, libraryPrefix, notifyPrefix, owner.cppType, index, usedFilenames);
        auto out = Output(root / L"commands" / fs::path(filename));
        WriteCommand(out, index, library, symbol, owner, stem, fs::path(filename).stem().string());
        out.close();
        table << index << '\t' << DisplayText(command.m_szName, library.m_nLanguage)
              << '\t' << DisplayText(symbol.original.c_str(), abi::lang::utf8)
              << '\t' << symbol.function << "\tcommands/" << filename << '\n';
    }
    table.close();
    WriteCMake(root, name);
    WriteReadme(root, name, stem);
    project.Publish();
}

} // namespace

std::string SymbolStem(std::string name) {
    for (auto& c : name)
        if (!(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z') &&
            !(c >= '0' && c <= '9') && c != '_')
            c = '_';
    if (name.size() > 48) name.resize(48);
    if (name.empty() || (name.front() >= '0' && name.front() <= '9')) name.insert(0, "lib_");
    return name;
}

std::string BinaryStem(const fs::path& source) {
    auto name = WideToUtf8(source.stem().wstring());
    for (auto& c : name)
        if (c == '$' || c == ';' || c == '[' || c == ']') c = '_';
    return name.empty() ? "support" : name;
}

std::string LowerAscii(std::string text) {
    for (auto& character : text)
        if (character >= 'A' && character <= 'Z') character += 'a' - 'A';
    return text;
}

std::string DecodeText(std::string_view raw, abi::lang language) {
    std::string utf8;
    // 选项和分类列表含有 NUL，逐项解码可保留空字段与分隔符。
    for (;;) {
        const auto separator = raw.find('\0');
        utf8 += DecodeLibraryText(raw.substr(0, separator), language);
        if (separator == std::string_view::npos) break;
        utf8 += '\0';
        raw.remove_prefix(separator + 1);
    }
    return edk::text::validate_utf8(utf8).valid ? std::move(utf8) : WideToUtf8(Utf8ToWide(utf8));
}

std::string DisplayText(const char* raw, abi::lang language) {
    auto label = DecodeText(raw ? raw : "", language);
    for (auto& character : label)
        if (static_cast<unsigned char>(character) < 32) character = ' ';
    return label;
}

std::string CppString(std::string_view raw, abi::lang language) {
    constexpr std::string_view octal = "01234567";
    const auto utf8 = DecodeText(raw, language);
    std::string source = "\"";
    for (std::size_t i = 0; i < utf8.size(); ++i) {
        const auto byte = static_cast<unsigned char>(utf8[i]);
        switch (byte) {
        case '"': source += "\\\""; break;
        case '\\': source += "\\\\"; break;
        case '\n': source += "\\n"; break;
        case '\r': source += "\\r"; break;
        case '\t': source += "\\t"; break;
        case '\0':
            source += "\\0";
            if (i + 1 < utf8.size() && octal.find(utf8[i + 1]) != std::string_view::npos)
                source += "\" \"";
            break;
        default:
            if (byte < 32 || byte == 127) {
                source += "\\";
                source += octal[byte >> 6];
                source += octal[(byte >> 3) & 7];
                source += octal[byte & 7];
            } else {
                source += utf8[i];
            }
        }
    }
    return source + '"';
}

std::string CppString(const char* raw, abi::lang language) {
    return raw ? CppString(std::string_view(raw), language) : "nullptr";
}

int Run(int argc, wchar_t** argv) {
    constexpr std::string_view usage =
        "用法  fne-scaffold.exe [--lang cpp|rust] 原支持库.fne 新工程目录\n"
        "      fne-scaffold.exe --rust 原支持库.fne 新工程目录\n"
        "      fne-scaffold.exe --export-meta-json 输出.meta.json [--compact] [--file-stem 标识] 原支持库.fne";

    OutputLanguage outputLanguage = OutputLanguage::Cpp;
    bool hasLanguageOption = false;
    bool exportMetaJson = false;
    bool compactMetaJson = false;
    std::wstring metaOutputPath;
    std::string fileStemOverride;
    std::vector<std::wstring_view> positional;
    for (int i = 1; i < argc; ++i) {
        const std::wstring_view arg(argv[i]);
        if (arg == L"--help" || arg == L"-h") {
            Print(std::string(usage) + "\n"
                  "默认生成 C++ (EDK) CMake 工程；指定 --lang rust 或 --rust 生成纯 Rust (edk-rs) Cargo 工程。\n"
                  "指定 --export-meta-json <输出路径> 时仅探测支持库并导出 EDK v2 lib.meta.json 清单。\n"
                  "工具会加载该支持库并调用 GetNewInf。请选择你信任的 .fne，"
                  "并使用与支持库位数相同的工具版本。\n");
            return 0;
        }
        if (arg == L"--rust") {
            outputLanguage = OutputLanguage::Rust;
            hasLanguageOption = true;
            continue;
        }
        if (arg == L"--lang") {
            if (i + 1 >= argc) throw std::runtime_error("选项 --lang 需要指定语言：cpp 或 rust");
            const std::wstring_view value(argv[++i]);
            if (EqualsIgnoreCase(value, L"cpp")) outputLanguage = OutputLanguage::Cpp;
            else if (EqualsIgnoreCase(value, L"rust")) outputLanguage = OutputLanguage::Rust;
            else throw std::runtime_error("不支持的目标语言（可选：cpp 或 rust）：" + WideToUtf8(std::wstring(value)));
            hasLanguageOption = true;
            continue;
        }
        if (arg.starts_with(L"--lang=")) {
            const std::wstring_view value = arg.substr(7);
            if (EqualsIgnoreCase(value, L"cpp")) outputLanguage = OutputLanguage::Cpp;
            else if (EqualsIgnoreCase(value, L"rust")) outputLanguage = OutputLanguage::Rust;
            else throw std::runtime_error("不支持的目标语言（可选：cpp 或 rust）：" + WideToUtf8(std::wstring(value)));
            hasLanguageOption = true;
            continue;
        }
        if (arg == L"--export-meta-json") {
            if (i + 1 >= argc) throw std::runtime_error("选项 --export-meta-json 需要指定输出文件路径");
            metaOutputPath = argv[++i];
            if (metaOutputPath.empty()) throw std::runtime_error("选项 --export-meta-json 的输出路径不能为空");
            exportMetaJson = true;
            continue;
        }
        if (arg.starts_with(L"--export-meta-json=")) {
            metaOutputPath = std::wstring(arg.substr(19));
            if (metaOutputPath.empty()) throw std::runtime_error("选项 --export-meta-json 的输出路径不能为空");
            exportMetaJson = true;
            continue;
        }
        if (arg == L"--compact") {
            compactMetaJson = true;
            continue;
        }
        if (arg == L"--file-stem") {
            if (i + 1 >= argc) throw std::runtime_error("选项 --file-stem 需要指定支持库标识名");
            fileStemOverride = WideToUtf8(std::wstring(argv[++i]));
            continue;
        }
        if (arg.starts_with(L"--file-stem=")) {
            fileStemOverride = WideToUtf8(std::wstring(arg.substr(12)));
            continue;
        }
        if (arg.starts_with(L"-")) {
            throw std::runtime_error("未知命令行选项：" + WideToUtf8(std::wstring(arg)));
        }
        positional.push_back(arg);
    }

    if (exportMetaJson) {
        if (hasLanguageOption)
            throw std::runtime_error("选项 --export-meta-json 不能与 --lang / --rust 同时使用");
        if (positional.size() != 1) throw std::runtime_error(std::string(usage));

        const auto source = fs::canonical(positional[0]);
        const auto metaOut = fs::absolute(fs::path(metaOutputPath)).lexically_normal();

        const std::unique_ptr<std::remove_pointer_t<HMODULE>, decltype(&FreeLibrary)> module(
            LoadLibraryExW(source.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS),
            FreeLibrary);
        if (!module) {
            const auto error = GetLastError();
            if (error == ERROR_BAD_EXE_FORMAT)
                throw WinError("无法加载支持库，请确认 .fne 和工具的 x86/x64 位数一致", error);
            throw WinError("无法加载支持库或其依赖", error);
        }

        const auto getInfo = reinterpret_cast<abi::pfn_get_lib_info_t>(GetProcAddress(module.get(), abi::kFuncNameGetLibInfo));
        if (!getInfo) throw std::runtime_error("此文件没有导出 GetNewInf");
        const auto* library = getInfo();
        if (!library) throw std::runtime_error("GetNewInf 没有返回支持库信息");

        CheckMetadata(*library);
        const auto symbols = ReadSymbols(*library, source.native(), SymbolStem(BinaryStem(source)));
        const auto dependencies = ReadDependentLibs(*library);
        const std::string json = ExportLibraryMetaJson(
            source, *library, symbols, dependencies, fileStemOverride, !compactMetaJson);

        if (metaOut.has_parent_path() && !metaOut.parent_path().empty()) {
            fs::create_directories(metaOut.parent_path());
        }
        WriteFile(metaOut, json);
        Print(std::format("已导出 EDK v2 元数据（{} 条命令，{} 个类型，{} 个常量）到 {}\n",
                          library->m_nCmdCount, library->m_nDataTypeCount,
                          library->m_nLibConstCount, WideToUtf8(metaOut.native())));
        return 0;
    }

    if (positional.size() != 2) throw std::runtime_error(std::string(usage));
    const auto source = fs::canonical(positional[0]);
    auto output = fs::absolute(positional[1]).lexically_normal();
    if (output.filename().empty() && output.has_relative_path())
        output = output.parent_path();
    if (fs::exists(output)) throw std::runtime_error("目标目录已存在，请指定一个新目录");

    fs::path sdkPath;
    if (outputLanguage == OutputLanguage::Cpp) {
        sdkPath = ToolIncludeDirectory();
        if (!fs::is_regular_file(sdkPath / L"edk.hpp") || !fs::is_directory(sdkPath / L"edk"))
            throw std::runtime_error("工具旁缺少 include 目录中的 EDK 头文件");
    } else {
        sdkPath = ToolRustSdkDirectory();
        if (!fs::is_regular_file(sdkPath / L"Cargo.toml") ||
            !fs::is_regular_file(sdkPath / L"crates/edk-abi/Cargo.toml") ||
            !fs::is_regular_file(sdkPath / L"crates/edk-macros/Cargo.toml") ||
            !fs::is_regular_file(sdkPath / L"crates/edk/Cargo.toml") ||
            !fs::is_regular_file(sdkPath / L"tools/isolate_staticlib.py")) {
            throw std::runtime_error("工具旁缺少 rust-sdk 目录中的 edk-rs 源码包或静态库隔离脚本");
        }
    }

    const std::unique_ptr<std::remove_pointer_t<HMODULE>, decltype(&FreeLibrary)> module(
        LoadLibraryExW(source.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS),
        FreeLibrary);
    if (!module) {
        const auto error = GetLastError();
        if (error == ERROR_BAD_EXE_FORMAT)
            throw WinError("无法加载支持库，请确认 .fne 和工具的 x86/x64 位数一致", error);
        throw WinError("无法加载支持库或其依赖", error);
    }

    const auto getInfo = reinterpret_cast<abi::pfn_get_lib_info_t>(GetProcAddress(module.get(), abi::kFuncNameGetLibInfo));
    if (!getInfo) throw std::runtime_error("此文件没有导出 GetNewInf");
    const auto* library = getInfo();
    if (!library) throw std::runtime_error("GetNewInf 没有返回支持库信息");

    CheckMetadata(*library);
    const auto symbols = ReadSymbols(*library, source.native(), SymbolStem(BinaryStem(source)));
    const auto dependencies = ReadDependentLibs(*library);
    if (outputLanguage == OutputLanguage::Rust) {
        WriteRustProject(source, output, sdkPath, *library, symbols, dependencies);
        Print(std::format("已生成 {} 条命令（Rust 工程），工程位于 {}\n", library->m_nCmdCount, WideToUtf8(output.native())));
    } else {
        WriteProject(source, output, sdkPath, *library, symbols, dependencies);
        Print(std::format("已生成 {} 条命令，工程位于 {}\n", library->m_nCmdCount, WideToUtf8(output.native())));
    }
    return 0;
}

} // namespace fne_scaffold

int wmain(int argc, wchar_t** argv) {
    try {
        return fne_scaffold::Run(argc, argv);
    } catch (const std::exception& error) {
        fne_scaffold::Print(std::format("生成失败  {}\n", error.what()), STD_ERROR_HANDLE);
        return 1;
    }
}
