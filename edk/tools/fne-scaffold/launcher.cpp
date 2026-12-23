#include "launcher.hpp"

#include "easyc/util/text.hpp"
#include <edk/text.hpp>
#include <windows.h>

#include <array>
#include <format>
#include <fstream>
#include <initializer_list>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace fne_scaffold {
namespace {

namespace fs = std::filesystem;
using easyc::text::Utf8ToWide;
using easyc::text::WideToUtf8;

constexpr std::string_view vsGenerator = "Visual Studio 18 2026";

std::runtime_error WinError(std::string_view operation, DWORD code = GetLastError()) {
    return std::runtime_error(std::format("{}（Windows 错误 {}）", operation, code));
}

bool IsFile(const fs::path& path) {
    std::error_code error;
    return fs::is_regular_file(path, error);
}

fs::path AbsolutePath(const fs::path& path) {
    std::error_code error;
    auto absolute = fs::absolute(path, error).lexically_normal().make_preferred();
    if (error) throw WinError("无法解析文件路径", static_cast<DWORD>(error.value()));
    return absolute;
}

template<typename T>
bool Read(std::istream& input, T& record) {
    return static_cast<bool>(input.read(reinterpret_cast<char*>(&record), sizeof(record)));
}

// MSVC 的命令行规则要求转义引号前和参数结尾的反斜杠。
std::wstring Quote(std::wstring_view argument) {
    std::wstring quoted(1, L'"');
    std::size_t slashes = 0;
    for (const auto character : argument) {
        if (character == L'\\') {
            ++slashes;
            continue;
        }
        quoted.append(character == L'"' ? 2 * slashes + 1 : slashes, L'\\');
        quoted += character;
        slashes = 0;
    }
    quoted.append(2 * slashes, L'\\');
    quoted += L'"';
    return quoted;
}

struct CloseHandleOnExit {
    void operator()(HANDLE handle) const { CloseHandle(handle); }
};
using Handle = std::unique_ptr<void, CloseHandleOnExit>;

struct ProcessResult {
    DWORD code = 0;
    std::string output;
};

ProcessResult RunProcess(const fs::path& executable, std::initializer_list<std::wstring_view> arguments) {
    auto commandLine = Quote(executable.native());
    for (const auto argument : arguments) {
        commandLine += L' ';
        commandLine += Quote(argument);
    }

    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    HANDLE readPipe = nullptr;
    HANDLE writePipe = nullptr;
    if (!CreatePipe(&readPipe, &writePipe, &inherit, 0))
        throw WinError("无法创建进程输出管道");
    Handle reader(readPipe);
    Handle writer(writePipe);
    if (!SetHandleInformation(reader.get(), HANDLE_FLAG_INHERIT, 0))
        throw WinError("无法设置进程输出管道");

    const auto input = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                   &inherit, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (input == INVALID_HANDLE_VALUE) throw WinError("无法关闭子进程输入");
    Handle standardInput(input);

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = standardInput.get();
    startup.hStdOutput = writer.get();
    startup.hStdError = writer.get();
    PROCESS_INFORMATION process{};
    const auto workingDirectory = executable.parent_path();
    if (!CreateProcessW(executable.c_str(), commandLine.data(), nullptr, nullptr, TRUE,
                        CREATE_NO_WINDOW, nullptr, workingDirectory.c_str(), &startup, &process)) {
        const auto error = GetLastError();
        throw WinError("无法启动 " + WideToUtf8(executable.filename().native()), error);
    }
    Handle child(process.hProcess);
    CloseHandle(process.hThread);
    writer.reset();

    ProcessResult result;
    std::array<char, 4096> buffer{};
    DWORD bytesRead = 0;
    while (ReadFile(reader.get(), buffer.data(), static_cast<DWORD>(buffer.size()), &bytesRead, nullptr) && bytesRead)
        result.output.append(buffer.data(), bytesRead);
    reader.reset();
    if (WaitForSingleObject(child.get(), INFINITE) != WAIT_OBJECT_0 ||
        !GetExitCodeProcess(child.get(), &result.code))
        throw WinError("无法读取子进程退出状态");
    return result;
}

std::wstring ReadEnvironment(const wchar_t* name) {
    const auto required = GetEnvironmentVariableW(name, nullptr, 0);
    if (!required) return {};
    std::wstring value(required, L'\0');
    const auto copied = GetEnvironmentVariableW(name, value.data(), required);
    if (copied >= required) return {};
    value.resize(copied);
    return value;
}

void Trim(std::string& text) {
    constexpr std::string_view whitespace = " \t\r\n";
    const auto first = text.find_first_not_of(whitespace);
    if (first == std::string::npos) {
        text.clear();
        return;
    }
    text.erase(text.find_last_not_of(whitespace) + 1);
    text.erase(0, first);
}

std::string ErrorDetails(ProcessResult result) {
    Trim(result.output);
    if (result.output.empty()) return std::format("进程退出码为 {}（0x{:08X}）", result.code, result.code);
    if (edk::text::validate_utf8(result.output).valid) return result.output;

    // CMake 的编译探测可能带有以系统 ANSI 编码输出的 MSVC 诊断。
    const auto length = static_cast<int>(result.output.size());
    const auto units = MultiByteToWideChar(CP_ACP, 0, result.output.data(), length, nullptr, 0);
    if (!units) return std::format("进程退出码为 {}（0x{:08X}）", result.code, result.code);
    std::wstring wide(units, L'\0');
    MultiByteToWideChar(CP_ACP, 0, result.output.data(), length, wide.data(), units);
    return WideToUtf8(wide);
}

bool SupportsVisualStudio(const fs::path& cmake) {
    if (!IsFile(cmake)) return false;
    const auto help = RunProcess(cmake, {L"--help"});
    return help.code == 0 && help.output.contains(vsGenerator);
}

fs::path FindCMake() {
    auto programFiles = ReadEnvironment(L"ProgramFiles(x86)");
    if (programFiles.empty()) programFiles = ReadEnvironment(L"ProgramFiles");
    if (!programFiles.empty()) {
        const auto vswhere = fs::path(programFiles) / L"Microsoft Visual Studio/Installer/vswhere.exe";
        if (IsFile(vswhere)) {
            auto installed = RunProcess(vswhere, {L"-latest", L"-prerelease", L"-products", L"*",
                L"-version", L"[18.0,19.0)", L"-requires", L"Microsoft.VisualStudio.Component.VC.CMake.Project",
                L"-property", L"installationPath", L"-utf8"});
            Trim(installed.output);
            if (installed.code == 0 && !installed.output.empty()) {
                const auto cmake = fs::path(Utf8ToWide(installed.output)) /
                    L"Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe";
                if (SupportsVisualStudio(cmake)) return cmake;
            }
        }
    }
    const auto path = ReadEnvironment(L"PATH");
    if (path.empty()) return {};
    std::wstring located(32768, L'\0');
    const auto count = SearchPathW(path.c_str(), L"cmake.exe", nullptr,
                                   static_cast<DWORD>(located.size()), located.data(), nullptr);
    if (!count || count >= located.size()) return {};
    located.resize(count);
    if (SupportsVisualStudio(located)) return located;
    return {};
}

fs::path ConfigureSolution(const fs::path& project, FneMachine machine) {
    const auto cmake = FindCMake();
    if (cmake.empty())
        throw std::runtime_error("找不到支持 VS2026 的 CMake。请在 Visual Studio 安装程序中安装 C++ CMake 工具。");

    const auto build = project / L"build-vs";
    const auto platform = machine == FneMachine::X86 ? L"Win32" : L"x64";
    auto configured = RunProcess(cmake, {L"-S", project.native(), L"-B", build.native(),
                                        L"-G", Utf8ToWide(vsGenerator), L"-A", platform});
    if (configured.code != 0) throw std::runtime_error(ErrorDetails(std::move(configured)));
    for (const auto* name : {L"edk_support_library.slnx", L"edk_support_library.sln"}) {
        const auto solution = build / name;
        if (IsFile(solution)) return solution;
    }
    throw std::runtime_error("CMake 未生成 Visual Studio 解决方案文件");
}

} // namespace

FneMachine ReadFneMachine(const fs::path& source) {
    if (_wcsicmp(source.extension().c_str(), L".fne") != 0 || !IsFile(source))
        throw std::runtime_error("请选择一个现有的 .fne 文件");
    std::ifstream image(source, std::ios::binary);
    if (!image) throw std::runtime_error("无法读取 .fne 文件");

    const std::runtime_error invalidImage("此 .fne 文件的 Windows PE 文件头无效");
    IMAGE_DOS_HEADER dos{};
    if (!Read(image, dos) || dos.e_magic != IMAGE_DOS_SIGNATURE ||
        dos.e_lfanew < static_cast<LONG>(sizeof(dos)))
        throw invalidImage;

    image.seekg(dos.e_lfanew);
    DWORD signature{};
    IMAGE_FILE_HEADER header{};
    WORD optionalMagic{};
    if (!Read(image, signature) || signature != IMAGE_NT_SIGNATURE || !Read(image, header) ||
        !(header.Characteristics & IMAGE_FILE_DLL) ||
        header.SizeOfOptionalHeader < sizeof(optionalMagic) || !Read(image, optionalMagic))
        throw invalidImage;
    const auto remainingOptionalBytes =
        static_cast<std::streamoff>(header.SizeOfOptionalHeader - sizeof(optionalMagic));
    const auto optionalEnd = image.tellg() + remainingOptionalBytes;
    image.seekg(0, std::ios::end);
    if (image.tellg() < optionalEnd) throw invalidImage;

    if (header.Machine == IMAGE_FILE_MACHINE_I386 && optionalMagic == IMAGE_NT_OPTIONAL_HDR32_MAGIC)
        return FneMachine::X86;
    if (header.Machine == IMAGE_FILE_MACHINE_AMD64 && optionalMagic == IMAGE_NT_OPTIONAL_HDR64_MAGIC)
        return FneMachine::X64;
    throw std::runtime_error("目前支持 x86 和 x64 的 Windows 支持库");
}

GenerationResult GenerateProject(const fs::path& source, const fs::path& destination,
                                 ProjectFormat format, const fs::path& packageDirectory) {
    const auto input = AbsolutePath(source);
    const auto project = AbsolutePath(destination);
    const auto machine = ReadFneMachine(input);
    const auto worker = AbsolutePath(packageDirectory) / (machine == FneMachine::X86 ? L"x86" : L"x64") /
        L"fne-scaffold.exe";
    if (!IsFile(worker)) throw std::runtime_error("缺少 " + WideToUtf8(worker.native()));

    if (format == ProjectFormat::Rust) {
        auto generated = RunProcess(worker, {L"--lang", L"rust", input.native(), project.native()});
        if (generated.code != 0) throw std::runtime_error(ErrorDetails(std::move(generated)));
        if (!IsFile(project / L"Cargo.toml")) throw std::runtime_error("生成器未写出 Rust 工程文件");
        return GenerationResult{project, {}, {}};
    }

    auto generated = RunProcess(worker, {input.native(), project.native()});
    if (generated.code != 0) throw std::runtime_error(ErrorDetails(std::move(generated)));
    if (!IsFile(project / L"CMakeLists.txt")) throw std::runtime_error("生成器未写出工程文件");

    GenerationResult result{project, {}, {}};
    if (format == ProjectFormat::VisualStudio) {
        try {
            result.solution = ConfigureSolution(project, machine);
        } catch (const std::exception& error) {
            result.warning = error.what();
        }
    }
    return result;
}

} // namespace fne_scaffold
