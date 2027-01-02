#include "cli_common.hpp"

#include "easyc/codegen/compile.hpp"
#include "easyc/config/options.hpp"
#include "easyc/project/compile_conditions.hpp"
#include "easyc/project/core_identity.hpp"
#include "easyc/project/events.hpp"
#include "easyc/project/module_loader.hpp"
#include "easyc/util/prompt.hpp"
#include <edk/runtime_identity.hpp>

#include <algorithm>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <ranges>
#include <sstream>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace easyc::cli {
namespace {

const easyc::project::SupportLibraryStatus* LoadedLibrary(
    const easyc::project::SupportLibraryReport& libraries, u16 slot) {
    if (slot >= libraries.libraries.size())
        return nullptr;
    const auto& binding = libraries.libraries[slot];
    return binding.state == easyc::project::SupportLibraryState::Loaded ? &binding : nullptr;
}

u32 LoadedWin32Slot(const easyc::project::SupportLibraryReport& libraries) {
    const auto* core = LoadedLibrary(libraries, 0);
    if (!core || edk::runtime::from_guid(core->installed.guid) != edk::runtime::CoreKind::Ert)
        return 0;
    for (const auto& binding : libraries.libraries)
        if (binding.state == easyc::project::SupportLibraryState::Loaded &&
            edk::runtime::same_id(binding.installed.guid, edk::abi::kWin32LibraryGuid))
            return static_cast<u32>(binding.index);
    return 0;
}

}  // namespace

void EnableUtf8Console() {
#if defined(_WIN32)
    ::SetConsoleOutputCP(CP_UTF8);
#endif
}

std::filesystem::path PathFromUtf8(const std::string& text) {
#if defined(_WIN32)
    return std::filesystem::path(easyc::text::Utf8ToWide(text));
#else
    return std::filesystem::path(text);
#endif
}

std::string AbsoluteSourcePath(const std::string& source) {
    const auto path = std::filesystem::absolute(easyc::text::Utf8ToWide(source)).lexically_normal();
    return easyc::text::WideToUtf8(path.wstring());
}

// 密码来源优先级：--password= / EASYC_PASSWORD 环境变量 / 交互提示。
std::expected<Archive, easyc::Diagnostic> LoadArchiveWithPassword(const CommandLine& line,
                                                                 std::string& password) {
    if (password.empty()) {
#if defined(_WIN32)
        wchar_t buffer[512] = {};
        const DWORD length = ::GetEnvironmentVariableW(L"EASYC_PASSWORD", buffer, 512);
        if (length > 0 && length < 512)
            password = easyc::text::WideToUtf8(buffer);
#else
        if (const char* env = std::getenv("EASYC_PASSWORD"); env && *env)
            password = env;
#endif
    }
    auto loaded = eobjparse::archive::LoadArchiveFile(PathFromUtf8(line.source), password);
    if (loaded)
        return std::move(loaded->archive);
    if (loaded.error().code != "A0012")
        return std::unexpected(easyc::FromEobjparse(loaded.error()));
    password = easyc::util::PromptPassword("该 .e 已加密，请输入访问密码：");
    if (password.empty())
        return std::unexpected(easyc::FromEobjparse(loaded.error()));  // 用户放弃：保留"需要密码"的原始报错
    auto unlocked = eobjparse::archive::LoadArchiveFile(PathFromUtf8(line.source), password);
    if (!unlocked)
        return std::unexpected(easyc::FromEobjparse(unlocked.error()));
    return std::move(unlocked->archive);
}

std::string Hex(std::uint64_t value, int width) {
    std::ostringstream stream;
    stream << "0x" << std::hex << std::uppercase << std::setw(width) << std::setfill('0') << value;
    return stream.str();
}

std::string Mark(bool ok) { return ok ? "OK" : "FAIL"; }
std::string OnOff(bool value) { return value ? "on" : "off"; }

std::string SectionTitle(const eobjparse::archive::Section& section) {
    if (!section.name.empty())
        return section.name;
    if (section.kind)
        return std::string(eobjparse::archive::SectionKindName(*section.kind));
    return "未知段";
}

void PrintOptions() {
    const auto& options = easyc::GlobalOptions();
    std::cout << "选项: bounds-check=" << OnOff(options.boundsCheck)
              << " check-byref=" << OnOff(options.checkByRef)
              << " dll-stack-check=" << OnOff(options.dllStackCheck)
              << " check-dead-loop=" << OnOff(options.checkDeadLoop)
              << " strict-archive=" << OnOff(options.strictArchive) << '\n';
}

int ReportArchiveChecksums(const Archive& archive) {
    const bool strict = easyc::GlobalOptions().strictArchive;
    int failures = 0;
    for (const auto& section : archive.sections) {
        if (!section.recordChecksumOk) {
            std::cerr << (strict ? "error: " : "warning: ") << "段 " << section.sequence << "（"
                      << Hex(section.id, 8) << "）记录校验不符\n";
            ++failures;
        }
        if (!section.dataChecksumOk) {
            std::cerr << (strict ? "error: " : "warning: ") << "段 " << section.sequence << "（"
                      << Hex(section.id, 8) << "）段体校验不符\n";
            ++failures;
        }
    }
    if (archive.trailingBytes != 0)
        std::cerr << "warning: 段链结束后还有 " << archive.trailingBytes << " 字节\n";
    return failures;
}

void PrintOmitted(std::size_t count, std::size_t shown, const char* flag) {
    if (count > shown)
        std::cerr << "  …（另有 " << count - shown << " 条，可调整 " << flag << " 或用 -v 查看）\n";
}

void PrintCheckWarnings(const easyc::semantics::CheckResult& result, const CommandLine& line,
                        const easyc::program::SourceIndex* sourceIndex,
                        const easyc::program::SourceMap* sourceMap) {
    std::size_t count = 0;
    for (const auto& warning : result.OfSeverity(easyc::Severity::Warning)) {
        const auto text = easyc::semantics::DeclarationWarningText(warning);
        if (text.empty() && !line.verbose && !line.maxWarnings)
            continue;
        if (++count > line.WarningLimit())
            continue;
        const auto locTag = easyc::semantics::FormatDiagnosticLocationTag(warning, sourceIndex, sourceMap);
        if (!text.empty())
            std::cerr << text << locTag << '\n';
        else
            std::cerr << "  warning: " << warning.ToString() << locTag << '\n';
    }
    PrintOmitted(count, line.WarningLimit(), "--max-warnings");
}

void PrintEzLoadDiagnostics(const std::vector<easy_lang::EzDiagnostic>& diagnostics, std::size_t limit) {
    std::size_t shown = 0;
    for (const auto& d : diagnostics) {
        if (!d.is_error) continue;
        if (shown >= limit) continue;
        ++shown;
        const std::string where = easy_lang::format_source_location(d.location);
        std::cerr << "  [" << d.code << "] ";
        if (!where.empty()) std::cerr << where << " ";
        std::cerr << d.message << '\n';
    }
}

std::filesystem::path AnchorEzManifestPath(const easyc::project::LoadedEzProject& loadedEz) {
    std::filesystem::path manifest = !loadedEz.manifestPath.empty()
                                         ? loadedEz.manifestPath
                                         : easy_lang::find_eproj_in_dir(loadedEz.rootDir);
    if (manifest.empty()) {
        manifest = loadedEz.rootDir /
                   easy_lang::utf8_to_fs_path(
                       easy_lang::default_eproj_filename(loadedEz.project.user.programName));
    } else if (!manifest.has_parent_path() && !loadedEz.rootDir.empty()) {
        manifest = loadedEz.rootDir / manifest;
    }
    return manifest;
}

// 支持库依赖（原版 ECodeLoadOrdinaryLibrary / ELibDir / ECodeLibraryCountsValid）：
// 程序段里的库描述符 -> 候选 .fnl/.fne（安装目录、工程目录）-> Windows 下经 32 位
// sdkprobe.exe 读 LIB_INFO -> 描述符校验 + "本工程用量是否超出已安装库容量"。
easyc::project::SupportLibraryReport InspectSupportLibrariesOf(
    const easyc::program::ProgramModel& model, const std::string& source, const CommandLine* line) {
    const auto projectDirectory =
        std::filesystem::path(easyc::text::Utf8ToWide(source)).parent_path();
    const std::string projectPath = projectDirectory.empty()
                                        ? std::string()
                                        : easyc::text::WideToUtf8(projectDirectory.wstring());
    std::string librarySource;
    std::string libraryDirectory;
    if (line && !line->toolchain.empty()) {
        libraryDirectory = easyc::text::WideToUtf8(easyc::codegen::SupportLibraryDirectory(*line).wstring());
        librarySource = "--toolchain";
    } else {
        libraryDirectory = easyc::rt::FindSupportLibraryDirectory(&librarySource);
    }
    auto report = easyc::project::InspectSupportLibraries(
        model, libraryDirectory, projectPath,
        [](const std::string& path, std::string& error) {
            return easyc::rt::ProbeSupportLibrary(path, error);
        });
    report.libraryDirectorySource = std::move(librarySource);
    return report;
}

void PrintSupportLibraries(const easyc::project::SupportLibraryReport& report, bool verbose) {
    using easyc::project::SupportLibraryState;
    if (report.libraries.empty())
        return;
    std::cout << "\n支持库（程序段引用）: " << report.libraries.size() << " 个（已加载 "
              << report.Loaded() << " / 缺失文件 " << report.MissingFiles() << " / 异常 "
              << report.Failed() << "）";
    if (!report.probed && report.libraries.size() != report.MissingFiles()) {
        std::cout << "；没有加载 .fne（"
                  << (report.probeError.empty() ? "缺少 32 位 SDK 助手" : report.probeError) << "）";
    }
    if (!report.requirementsKnown)
        std::cout << "；库需求向量与库数不一致，用量未校验";
    if (report.libraryDirectory.empty()) {
        std::cout << "；找不到 ERT，请检查工具链 libs/ert/native/win32/ert.fne（或旧版 lib/win32/ert.fne）";
    } else if (verbose) {
        std::cout << "；库目录 " << report.libraryDirectory;
        if (!report.libraryDirectorySource.empty())
            std::cout << "（来自 " << report.libraryDirectorySource << "）";
    }
    std::cout << '\n';
    for (const auto& status : report.libraries) {
        const bool problem = status.state != SupportLibraryState::Loaded;
        if (!verbose && !problem)
            continue;
        std::cout << "  " << (status.index + 1) << "  "
                  << easyc::text::PadRight(status.fileName, 20)
                  << easyc::project::SupportLibraryStateName(status.state);
        if (!status.installed.guid.empty())
            std::cout << "  " << status.installed.name << " " << status.installed.major << "."
                      << status.installed.minor << "." << status.installed.build << " 容量 "
                      << status.installed.commandCount << "/" << status.installed.dataTypeCount
                      << "/" << status.installed.constantCount;
        if (status.requirement.Any())
            std::cout << "  需求 " << status.requirement.commands << "/"
                      << status.requirement.types << "/" << status.requirement.constants;
        if (!status.detail.empty())
            std::cout << "：" << status.detail;
        std::cout << '\n';
        if (verbose && !status.resolvedPath.empty())
            std::cout << "      文件: " << status.resolvedPath << '\n';
        if (verbose && status.resolvedPath.empty() && !status.candidates.empty()) {
            std::cout << "      候选:";
            for (const auto& candidate : status.candidates)
                std::cout << ' ' << candidate;
            std::cout << '\n';
        }
    }
}

std::optional<bool> FindLibraryName(const easyc::project::SupportLibraryReport& report,
                                    LibraryNamesCache& cache, std::string_view name, bool constant,
                                    std::optional<easyc::semantics::LibraryCommandId>* command) {
    bool complete = true;
    const auto fold = [](unsigned char ch) {
        return ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch;
    };
    for (const auto& library : report.libraries) {
        if (library.state != easyc::project::SupportLibraryState::Loaded) {
            complete = false;
            continue;
        }
        const auto [entry, added] = cache.try_emplace(library.resolvedPath);
        if (added) {
            std::string error;
            entry->second = easyc::rt::ProbeSupportLibraryNames(
                library.resolvedPath, library.installed.guid, error);
        }
        if (!entry->second) {
            complete = false;
            continue;
        }
        const auto& names = constant ? entry->second->constants : entry->second->commands;
        const auto match = std::ranges::find_if(names, [&](const auto& candidate) {
            return std::ranges::equal(candidate, name, {}, fold, fold);
        });
        if (match != names.end()) {
            if (command && !constant)
                *command = std::pair{static_cast<u16>(&library - report.libraries.data()),
                                    static_cast<u32>(match - names.begin())};
            return true;
        }
    }
    return complete ? std::optional<bool>{false} : std::nullopt;
}

std::optional<u32> FindLibraryTypeState(const easyc::project::SupportLibraryReport& libraries,
                                        u16 library, u16 type, std::string* typeName) {
    const auto* binding = LoadedLibrary(libraries, library);
    if (!binding)
        return std::nullopt;
    std::string error;
    return easyc::rt::ProbeLibraryTypeState(binding->resolvedPath, binding->installed.guid, type, error, typeName);
}

std::optional<easyc::project::LibraryCommandInfo> ProbeCommand(
    const easyc::project::SupportLibraryReport& libraries, u16 library, u32 command) {
    const auto* binding = LoadedLibrary(libraries, library);
    if (!binding)
        return std::nullopt;
    std::string error;
    auto info = easyc::rt::ProbeSupportCommand(binding->resolvedPath, binding->installed.guid, command, error);
    if (const auto slot = LoadedWin32Slot(libraries); slot && info) {
        const auto& guid = binding->installed.guid;
        info->returnType = edk::runtime::relocate_window_type(guid, info->returnType, slot);
        for (auto& arg : info->arguments)
            arg.type = edk::runtime::relocate_window_type(guid, arg.type, slot);
    }
    return info;
}

std::optional<easyc::i32> ProbeEnumElement(
    const easyc::project::SupportLibraryReport& libraries, u16 library, u16 type, u32 ordinal) {
    const auto* binding = LoadedLibrary(libraries, library);
    if (!binding)
        return std::nullopt;
    std::string error;
    return easyc::rt::ProbeEnumElement(binding->resolvedPath, binding->installed.guid, type, ordinal, error);
}

std::optional<double> ProbeNumericConstant(
    const easyc::project::SupportLibraryReport& libraries, u16 library, u16 ordinal) {
    const auto* binding = LoadedLibrary(libraries, library);
    if (!binding)
        return std::nullopt;
    std::string error;
    return easyc::rt::ProbeNumericConstant(binding->resolvedPath, binding->installed.guid, ordinal, error);
}

std::optional<easyc::project::LibraryConstantValue> ProbeLibraryConstant(
    const easyc::project::SupportLibraryReport& libraries, u16 library, u16 ordinal) {
    const auto* binding = LoadedLibrary(libraries, library);
    if (!binding)
        return std::nullopt;
    std::string error;
    return easyc::rt::ProbeLibraryConstant(binding->resolvedPath, binding->installed.guid, ordinal, error);
}

std::optional<easyc::project::LibraryUnitProperty> ProbeUnitProperty(
    const easyc::project::SupportLibraryReport& libraries, u16 library, u16 type, u32 property) {
    const auto* binding = LoadedLibrary(libraries, library);
    if (!binding)
        return std::nullopt;
    std::string error;
    return easyc::rt::ProbeUnitProperty(binding->resolvedPath, binding->installed.guid, type, property, error);
}

std::optional<easyc::project::LibraryCommandInfo> FindCommandInfo(
    const easyc::project::SupportLibraryReport& libraries, u16 library, u32 command, CommandInfoCache& cache) {
    const auto [entry, added] = cache.try_emplace({library, command});
    if (added)
        entry->second = ProbeCommand(libraries, library, command);
    return entry->second;
}

std::span<const easyc::project::LibraryUnitEvent> FindUnitEvents(
    const easyc::project::SupportLibraryReport& libraries, u16 library, u16 type, UnitEventCache& cache) {
    const auto [entry, added] = cache.try_emplace({library, type});
    if (added) {
        if (const auto* binding = LoadedLibrary(libraries, library)) {
            std::string error;
            if (auto events = easyc::rt::ProbeUnitEvents(binding->resolvedPath, binding->installed.guid, type, error)) {
                if (const auto slot = LoadedWin32Slot(libraries)) {
                    const auto& guid = binding->installed.guid;
                    for (auto& event : *events) {
                        event.resultType = edk::runtime::relocate_window_type(guid, event.resultType, slot);
                        for (auto& arg : event.arguments)
                            arg.type = edk::runtime::relocate_window_type(guid, arg.type, slot);
                    }
                }
                entry->second = std::move(*events);
            }
        }
    }
    return entry->second;
}

bool SelectTargetDeclarations(const CommandLine& line, LoadedProgram& loaded,
                              const eobjparse::sections::SystemInfo* system,
                              eobjparse::sections::ProgramResource& resource,
                              eobjparse::sections::PackageInfo& packages,
                              eobjparse::sections::CompileConditions& conditions,
                              eobjparse::sections::ExtendedAttributes& attributes,
                              const eobjparse::sections::ModuleRecords* moduleRecords) {
    using namespace eobjparse::sections;
    auto cc = ReadCompileConditions(loaded.archive, loaded.charset);
    auto attrs = ReadExtendedAttributes(loaded.archive);
    if (!cc || !attrs) {
        std::cerr << "error: " << (cc ? attrs.error().ToString() : cc.error().ToString()) << '\n';
        return false;
    }
    conditions = std::move(*cc);
    conditions.target = easyc::project::TargetMacros(line, system);
    if (line.WarningLimit()) {
        for (const auto& macro : BuiltinCompileMacros())
            if (conditions.ShadowsBuiltin(macro))
                std::cerr << "警告：自定义宏 “" << macro.name << "” 与内置宏同名，沿用工程方案。请重命名自定义宏。\n";
    }
    attributes = std::move(*attrs);
    if (line.verbose) {
        std::cout << "目标内置宏：";
        for (const auto& macro : BuiltinCompileMacros())
            if (macro.enabled(*conditions.target) && !conditions.ShadowsBuiltin(macro)) std::cout << ' ' << macro.name;
        std::cout << '\n';
    }
    if (!loaded.savedNames) loaded.savedNames.emplace();
    if (auto result = easyc::project::FilterConditionalMethods(loaded.model, resource, packages,
            *loaded.savedNames, conditions, &attributes, loaded.charset,
            system && system->target == CompileTarget::UniversalApp, nullptr, moduleRecords); !result) {
        std::cerr << "错误(10203): " << result.error() << '\n';
        return false;
    }
    return true;
}

bool PreparePending(easyc::program::ProgramModel& model, const eobjparse::sections::ProgramResource& resource,
                    Charset charset, const CommandLine& line, const std::optional<MergedProgram>& merged,
                    const eobjparse::sections::SystemInfo* system,
                    easyc::program::SourceIndex* sources,
                    const easyc::program::SourceMap* sourceMap,
                    bool kReportErrors) {
    try {
        easyc::codegen::PreparePendingForAnalysis(model, resource, charset, line,
                                                  merged ? &merged->project : nullptr, system,
                                                  sources, sourceMap);
        return true;
    } catch (const easyc::codegen::CompilationError& error) {
        for (size_t i = 0; i < std::min(error.diagnostics.size(), line.ErrorLimit()); ++i)
            if (kReportErrors) std::cerr << error.diagnostics[i] << std::endl;
    } catch (const std::exception& error) {
        std::cerr << "easycl: " << error.what() << std::endl;
    }
    return false;
}

bool RequireRuntime(const easyc::project::SupportLibraryReport& libraries) {
    if (!libraries.libraries.empty() &&
        libraries.libraries.front().state == easyc::project::SupportLibraryState::Loaded)
        return true;
    std::cerr << "错误：无法验证 ERT 核心运行时，请检查工具链 libs/ert/native/win32/ert.fne（或旧版 lib/win32/ert.fne）。\n";
    return false;
}

std::optional<LoadedProgram> LoadProgram(const CommandLine& line, std::string& password) {
    auto archive = LoadArchiveWithPassword(line, password);
    if (!archive) {
        std::cerr << "error: " << archive.error().ToString() << '\n';
        return std::nullopt;
    }
    auto systemInfo = eobjparse::sections::ReadSystemInfo(*archive);
    const Charset charset = systemInfo ? systemInfo->charset : Charset::Gbk;
    auto model = eobjparse::sections::ReadProgram(*archive, charset);
    if (!model) {
        std::cerr << "error: " << model.error().ToString() << '\n';
        return std::nullopt;
    }
    if (line.command == Command::Check || line.command == Command::Reach || line.command == Command::Ir) {
        if (auto issue = easyc::project::RuntimeError(*model); !issue.empty()) {
            std::cerr << "easycl: " << issue << '\n';
            return std::nullopt;
        }
    }
    // Re-select the source entry before reachability and module preparation.
    if (systemInfo && systemInfo->fileType == eobjparse::sections::FileType::Source &&
        (systemInfo->target == eobjparse::sections::CompileTarget::WindowsConsole ||
         systemInfo->target == eobjparse::sections::CompileTarget::WindowsForm))
        model->mainMethod = 0;
    const auto* eventNames = archive->Find(eobjparse::archive::SectionKind::AuxInfo1);
    if (eventNames && eventNames->dataSize >= 16 && systemInfo &&
        systemInfo->fileType == eobjparse::sections::FileType::Source &&
        (line.command == Command::Compile || line.command == Command::Check || line.command == Command::Ir ||
         line.command == Command::Reach)) {
        if (auto resource = eobjparse::sections::ReadProgramResource(*archive, charset)) {
            std::optional<easyc::project::SupportLibraryReport> libraries;
            UnitEventCache cache;
            const auto getLibraries = [&]() -> const easyc::project::SupportLibraryReport& {
                if (!libraries)
                    libraries = InspectSupportLibrariesOf(*model, line.source, &line);
                return *libraries;
            };
            easyc::project::RestoreSourceEventNames(*model, *resource, eventNames->data, [&](u16 lib, u16 type) {
                return FindUnitEvents(getLibraries(), lib, type, cache);
            }, [&, states = std::map<std::pair<u16, u16>, std::optional<u32>>{}](u16 lib, u16 type) mutable {
                const auto [entry, added] = states.try_emplace({lib, type});
                if (added)
                    entry->second = FindLibraryTypeState(getLibraries(), lib, type);
                return entry->second;
            });
        }
    }
    LoadedProgram loaded{std::move(*archive), charset, std::move(*model), std::nullopt};
    if (auto saved = eobjparse::sections::ReadLostProgram(loaded.archive, charset))
        loaded.savedNames = std::move(*saved);
    if (auto initial = eobjparse::sections::ReadInitialModules(loaded.archive, charset))
        loaded.initialModules = std::move(*initial);
    return loaded;
}

std::optional<MergedProgram> LoadMergedProgram(const LoadedProgram& loaded,
                                               const std::string& source,
                                               std::string& password,
                                               const eobjparse::sections::ProgramResource* hostResource,
                                               const eobjparse::sections::CompileConditions* conditions,
                                               const eobjparse::sections::ExtendedAttributes* hostAttributes,
                                               const std::vector<std::pair<std::string, std::string>>& modulePasswords) {
    auto records = eobjparse::sections::ReadProjectModules(loaded.archive, loaded.charset, loaded.model);
    if (!records) {
        std::cerr << "error: " << records.error().ToString() << '\n';
        return std::nullopt;
    }
    // check 和 reach 已按目标过滤窗体及事件，合并时不能从归档重新引入它们。
    std::optional<eobjparse::sections::ProgramResource> fromArchive;
    if (!hostResource) {
        auto resource = eobjparse::sections::ReadProgramResource(loaded.archive, loaded.charset);
        if (resource) hostResource = &fromArchive.emplace(std::move(*resource));
        else std::cerr << "warning: " << resource.error().ToString() << '\n';
    }
    const auto projectDirectory =
        std::filesystem::path(easyc::text::Utf8ToWide(source)).parent_path();
    auto modules = easyc::project::LoadModules(*records, projectDirectory, loaded.charset,
                                               password, modulePasswords);
    MergedProgram result;
    result.missingModules = modules.Missing() != 0;
    const bool ertHost = easyc::project::RuntimeError(loaded.model).empty();
    for (const auto& module : modules.modules) {
        if (module.loaded) {
            if (ertHost) {
                if (auto issue = easyc::project::RuntimeError(module.model); !issue.empty()) {
                    std::cerr << "模块“" << module.name << "”：" << issue << '\n';
                    return std::nullopt;
                }
            }
            continue;
        }
        std::cerr << "error: " << module.error.ToString() << '\n';
    }
    if (result.missingModules)
        std::cerr << "  提示：缺失模块里的声明无法解析，相关类型会报未定义。\n";
    const auto report = easyc::project::AnalyzeModuleMerge(
        loaded.model, hostResource, *records, modules, loaded.charset);
    for (const auto& diagnostic : report.diagnostics)
        std::cerr << "warning: " << diagnostic.ToString() << '\n';
    result.project = easyc::project::MergeModules(loaded.model, *records, std::move(modules),
                                                  hostResource, loaded.charset, report,
                                                  loaded.savedNames ? &*loaded.savedNames : nullptr,
                                                  hostAttributes);
    for (const auto& diagnostic : result.project.diagnostics)
        std::cerr << "warning: " << diagnostic.ToString() << '\n';
    if (conditions && conditions->target && !conditions->target->windows() && !result.project.resource.forms.empty()) {
        eobjparse::sections::PackageInfo pending;
        if (auto r = easyc::project::FilterConditionalMethods(result.project.model, result.project.resource,
                pending, result.project.savedNames, *conditions, nullptr, loaded.charset); !r) {
            std::cerr << "错误(10203): " << r.error() << '\n';
            return std::nullopt;
        }
    }
    return result;
}

// --handler 解析：名字 / 0x 十六进制 / 十进制 id 三种写法。
const easyc::program::Handler* ResolveHandler(const easyc::program::ProgramModel& model,
                                              const std::string& spec) {
    if (spec.empty())
        return nullptr;
    u32 wanted = 0;
    bool byId = false;
    try {
        std::size_t used = 0;
        if (spec.size() > 2 && spec[0] == '0' && (spec[1] == 'x' || spec[1] == 'X')) {
            wanted = static_cast<u32>(std::stoul(spec.substr(2), &used, 16));
            byId = used == spec.size() - 2;
        } else if (spec.find_first_not_of("0123456789") == std::string::npos) {
            wanted = static_cast<u32>(std::stoul(spec, &used, 10));
            byId = used == spec.size();
        }
    } catch (const std::exception&) {
        byId = false;
    }
    for (const auto& handler : model.handlers)
        if (byId ? handler.id == wanted : handler.name == spec)
            return &handler;
    return nullptr;
}

}  // namespace easyc::cli
