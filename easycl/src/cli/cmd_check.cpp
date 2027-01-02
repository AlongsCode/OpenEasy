#include "cli_common.hpp"

#include "easyc/codegen/compile.hpp"
#include "easyc/config/options.hpp"
#include "easyc/config/target_spec.hpp"
#include "easyc/project/compile_conditions.hpp"
#include "easyc/project/core_identity.hpp"
#include "easyc/project/module_loader.hpp"
#include "easyc/project/package_functions.hpp"
#include "easyc/projection/input.hpp"
#include "eobjparse/sections/program.hpp"
#include "eobjparse/sections/user_info.hpp"
#include "eobjparse/universal_controls.hpp"
#include <edk/attributes.hpp>

#include <algorithm>
#include <iostream>
#include <map>
#include <optional>
#include <ranges>
#include <tuple>

namespace easyc::cli {
namespace {

int CommandCheckEz(CommandLine line) {
    easyc::project::EzLoadOptions ezOpts;
    if (!line.toolchain.empty()) {
        ezOpts.supportLibraryDir =
            easyc::text::WideToUtf8(easyc::codegen::SupportLibraryDirectory(line).wstring());
    }
    ezOpts.modulePassword = line.password;
    ezOpts.modulePasswords = line.modulePasswords;
    easyc::project::LoadedEzProject loadedEz;
    if (!easyc::project::LoadEzProject(PathFromUtf8(line.source), loadedEz, ezOpts)) {
        PrintEzLoadDiagnostics(loadedEz.diagnostics, line.ErrorLimit());
        return 1;
    }
    const std::string anchorPath = easy_lang::fs_path_to_utf8(AnchorEzManifestPath(loadedEz));
    if (line.sourceOrigin.empty()) line.sourceOrigin = anchorPath;

    auto& project = loadedEz.project;
    auto& model = project.program;
    auto& resource = project.resource;
    auto& systemInfo = project.system;
    auto& packages = project.packages;
    auto& conditions = project.conditions;
    auto& extAttrs = project.extendedAttributes;
    const Charset charset = systemInfo.charset;

    if (auto issue = easyc::project::RuntimeError(model); !issue.empty()) {
        std::cerr << "easycl: " << issue << '\n';
        return 1;
    }

    std::cout << "OK: Easy 工程 "
              << (project.user.programName.empty() ? loadedEz.rootDir.filename().string() : project.user.programName)
              << "（" << loadedEz.sourceFileCount << " 个源文件）\n";

    if (systemInfo.fileType == eobjparse::sections::FileType::Source) {
        const auto issues = eobjparse::sections::CheckSourceStatementIndices(model);
        if (!issues.empty()) {
            const auto limit = std::min(issues.size(), line.ErrorLimit());
            for (std::size_t i = 0; i < limit; ++i)
                std::cerr << "错误：" << issues[i].diagnostic.ToString() << '\n';
            PrintOmitted(issues.size(), limit, "--max-errors");
            return 1;
        }
    }

    auto libraries = InspectSupportLibrariesOf(model, line.SourceOrigin(), &line);
    PrintSupportLibraries(libraries, line.verbose);
    if (!RequireRuntime(libraries))
        return 1;

    easyc::program::SourceIndex sourceIndex;
    for (const auto& h : model.handlers)
        sourceIndex.handlers.try_emplace(h.id);

    conditions.target = easyc::project::TargetMacros(line, &systemInfo);
    if (line.WarningLimit()) {
        for (const auto& macro : eobjparse::sections::BuiltinCompileMacros())
            if (conditions.ShadowsBuiltin(macro))
                std::cerr << "警告：自定义宏 “" << macro.name << "” 与内置宏同名，沿用工程方案。请重命名自定义宏。\n";
    }
    if (auto result = easyc::project::FilterConditionalMethods(
            model, resource, packages, project.names, conditions, &extAttrs, charset,
            systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp,
            &sourceIndex, &project.modules, &loadedEz.sourceMap);
        !result) {
        std::cerr << "错误(10203): " << result.error() << '\n';
        return 1;
    }

    if (const auto formErr = eobjparse::universal::form_target_error(resource, systemInfo.target);
        !formErr.empty()) {
        std::cerr << "错误(10202): " << formErr << '\n';
        return 1;
    }

    auto loadedModules = easyc::project::LoadModules(
        project.modules, loadedEz.rootDir, charset, line.password, line.modulePasswords);
    bool missingModule = false;
    for (const auto& module : loadedModules.modules) {
        if (module.loaded) {
            if (auto issue = easyc::project::RuntimeError(module.model); !issue.empty()) {
                std::cerr << "模块“" << module.name << "”：" << issue << '\n';
                return 1;
            }
            continue;
        }
        missingModule = true;
        std::cerr << "error: " << module.error.ToString() << '\n';
    }

    std::optional<MergedProgram> mergedEz;
    if (!project.modules.modules.empty() && loadedModules.Loaded() > 0 && !missingModule) {
        auto report = easyc::project::AnalyzeModuleMerge(
            model, &resource, project.modules, loadedModules, charset);
        auto mergedProj = easyc::project::MergeModules(
            model, project.modules, std::move(loadedModules), &resource, charset,
            report, &project.names, &extAttrs);
        mergedEz.emplace(MergedProgram{std::move(mergedProj), false});
        easyc::project::RemapHostPackageNames(packages, model, mergedEz->project.model);
        libraries = InspectSupportLibrariesOf(mergedEz->project.model, line.SourceOrigin(), &line);
        if (!RequireRuntime(libraries))
            return 1;
    }

    auto& checkedModel = mergedEz ? mergedEz->project.model : model;
    const auto& checkedResource = mergedEz ? mergedEz->project.resource : resource;
    const auto& checkedNames = mergedEz ? mergedEz->project.savedNames : project.names;
    const auto& checkedExtAttrs = mergedEz ? mergedEz->project.extendedAttributes : extAttrs;

    const bool pending_ok = PreparePending(checkedModel, checkedResource, charset, line, mergedEz, &systemInfo,
                                           &sourceIndex, &loadedEz.sourceMap, /*kReportErrors=*/true);

    CommandInfoCache commandCache;
    const auto findLibraryCommand = [&](u16 library, u32 command) {
        return FindCommandInfo(libraries, library, command, commandCache);
    };
    LibraryNamesCache namesCache;
    easyc::projection::Input input;
    input.program = &checkedModel;
    input.sourcePath = AbsoluteSourcePath(line.SourceOrigin());
    input.savedNames = &checkedNames;
    input.resource = &checkedResource;
    input.systemInfo = &systemInfo;
    input.userInfo = &project.user;
    input.compileConditions = &conditions;
    input.extendedAttributes = &checkedExtAttrs;
    input.sourceMap = &loadedEz.sourceMap;
    if (!checkedExtAttrs.entries.empty()) {
        const bool needsLibSchemas = std::ranges::any_of(checkedExtAttrs.entries, [](const auto& ea) {
            return edk::attrs::find_builtin_attr_schema(ea.name) == nullptr;
        });
        if (needsLibSchemas) {
            for (const auto& binding : libraries.libraries) {
                if (binding.state != easyc::project::SupportLibraryState::Loaded ||
                    !binding.installed.notifyPresent)
                    continue;
                std::string probeError;
                if (auto schemas = easyc::rt::ProbeLibraryAttrSchemas(
                        binding.resolvedPath, binding.installed.guid, probeError)) {
                    for (auto& s : *schemas)
                        input.libraryAttrSchemas.push_back(std::move(s));
                }
            }
        }
    }
    input.debugBuild = line.debug;
    input.findLibraryCommand = findLibraryCommand;
    input.findLibraryConstant = [&](u16 lib, u16 ordinal) { return ProbeLibraryConstant(libraries, lib, ordinal); };
    std::map<std::tuple<u16, u16, u32>, std::optional<easyc::project::LibraryUnitProperty>> unitPropertyCache;
    input.findUnitProperty = [&](u16 lib, u16 type, u32 property) {
        const auto key = std::tuple{lib, type, property};
        const auto [it, added] = unitPropertyCache.try_emplace(key);
        if (added)
            it->second = ProbeUnitProperty(libraries, lib, type, property);
        return it->second;
    };
    const auto targetSpec = easyc::config::TargetSpec::FromCommandLine(line, &systemInfo);
    auto semantics = easyc::semantics::CheckProgram(
        checkedModel, charset,
        {
            .resource = &checkedResource,
            .savedNames = &checkedNames,
            .modules = mergedEz ? nullptr : &project.modules,
            .packages = &packages,
            .loadedModules = mergedEz ? nullptr : &loadedModules,
            .systemInfo = &systemInfo,
            .compileInput = &input,
            .sourceIndex = &sourceIndex,
            .findLibraryCommand = findLibraryCommand,
            .findLibraryTypeState = [&](u16 library, u16 type) {
                return FindLibraryTypeState(libraries, library, type);
            },
            .findLibraryName = [&](std::string_view name, bool constant, auto* command) {
                return FindLibraryName(libraries, namesCache, name, constant, command);
            },
            .isEPackage = false,
            .targetPointer64 = targetSpec.is64Bit(),
            .checkDeadLoop = line.options.checkDeadLoop,
        });
    {
        std::map<u16, std::optional<edk::platform::TableSnapshot>> platformTableCache;
        const auto findLibMeta = [&](u16 slot) -> std::optional<easyc::semantics::LibraryMetadataSummary> {
            if (slot >= libraries.libraries.size())
                return std::nullopt;
            const auto& binding = libraries.libraries[slot];
            if (binding.state != easyc::project::SupportLibraryState::Loaded)
                return std::nullopt;
            auto [it, inserted] = platformTableCache.try_emplace(slot);
            if (inserted && binding.installed.notifyPresent) {
                std::string probeError;
                it->second = easyc::rt::ProbeLibraryPlatformTable(
                    binding.resolvedPath, binding.installed.guid, probeError);
            }
            return easyc::semantics::LibraryMetadataSummary{
                binding.installed.name, binding.installed.state, it->second};
        };
        const auto findLibTypeMeta = [&](u16 slot, u16 ordinal)
            -> std::optional<easyc::semantics::LibraryTypeMetadataSummary> {
            std::string name;
            const auto state = FindLibraryTypeState(libraries, slot, ordinal, &name);
            if (!state)
                return std::nullopt;
            return easyc::semantics::LibraryTypeMetadataSummary{std::move(name), *state};
        };
        for (auto& pd : easyc::semantics::CheckTargetPlatformSupport(
                 input, charset, targetSpec.toExtOs(),
                 findLibMeta, findLibTypeMeta,
                 &project.modules, &packages)) {
            semantics.diagnostics.push_back(std::move(pd.diagnostic));
        }
    }

    auto errors = semantics.OfSeverity(easyc::Severity::Error);
    auto warnings = semantics.OfSeverity(easyc::Severity::Warning);
    const auto errorCount = static_cast<std::size_t>(std::ranges::distance(errors));
    std::cout << "语义: 程序集 " << semantics.assemblies << " / 子程序 " << semantics.handlers
              << " / 语句 " << semantics.statements << " / 未解析引用 "
              << semantics.unresolvedReferences << " / 错误 " << errorCount
              << " / 警告 " << std::ranges::distance(warnings) << '\n';
    PrintCheckWarnings(semantics, line, &sourceIndex, &loadedEz.sourceMap);
    if (!semantics.ok()) {
        const std::size_t limit = std::min(errorCount, line.ErrorLimit());
        for (const auto& error : errors | std::views::take(limit)) {
            const std::string loc = easyc::FormatDiagnosticLocation(error, &sourceIndex, &loadedEz.sourceMap);
            std::cerr << "  " << error.ToString();
            if (!loc.empty() && error.message.find(loc) == std::string::npos)
                std::cerr << ' ' << loc;
            std::cerr << '\n';
        }
        PrintOmitted(errorCount, limit, "--max-errors");
        return 1;
    }
    return (missingModule || !pending_ok) ? 1 : 0;
}

}  // namespace

int CommandCheck(CommandLine line) {
    if (easyc::project::IsEzProjectInput(PathFromUtf8(line.source)))
        return CommandCheckEz(std::move(line));
    std::string password = line.password;
    auto loaded = LoadProgram(line, password);
    if (!loaded)
        return 1;
    const Archive& archive = loaded->archive;
    const int failures = ReportArchiveChecksums(archive);
    if (failures != 0) {
        if (easyc::GlobalOptions().strictArchive)
            return 1;
        std::cout << "lenient: " << failures << " 处校验不符，已按 --lenient-archive 仅报告\n";
        return 0;
    }
    std::cout << "OK: " << archive.sections.size() << " 个段，校验全部通过\n";
    const auto systemInfo = eobjparse::sections::ReadSystemInfo(archive);
    if (systemInfo && systemInfo->fileType == eobjparse::sections::FileType::Source) {
        const auto issues = eobjparse::sections::CheckSourceStatementIndices(loaded->model);
        if (!issues.empty()) {
            const auto limit = std::min(issues.size(), line.ErrorLimit());
            for (std::size_t i = 0; i < limit; ++i)
                std::cerr << "错误：" << issues[i].diagnostic.ToString() << '\n';
            PrintOmitted(issues.size(), limit, "--max-errors");
            return 1;
        }
    }

    // ERT 是必需的运行时，其他支持库的可用性按实际引用判断。
    const std::string& projectOrigin = line.SourceOrigin();
    auto libraries = InspectSupportLibrariesOf(loaded->model, projectOrigin, &line);
    PrintSupportLibraries(libraries, line.verbose);
    if (!RequireRuntime(libraries))
        return 1;

    // 语义检查（M3 第一步）：名字解析 + 类型检查，不生成代码。
    // --merge-modules：先把宿主里的易模块签名声明换成 .ec 里的真实声明再检查。
    const Charset charset = loaded->charset;
    auto resource = eobjparse::sections::ReadProgramResource(archive, charset);
    const eobjparse::sections::ProgramResource* resourceModel = resource ? &*resource : nullptr;
    const eobjparse::sections::LostProgram* saved =
        loaded->savedNames ? &*loaded->savedNames : nullptr;
    auto modules = eobjparse::sections::ReadProjectModules(archive, charset, loaded->model);
    const eobjparse::sections::ModuleRecords* moduleRecords = modules ? &*modules : nullptr;
    auto packages = eobjparse::sections::ReadPackageInfo(archive, loaded->model.handlers.size(), charset);
    if (!packages) {
        std::cerr << "error: " << packages.error().ToString() << '\n';
        return 1;
    }
    eobjparse::sections::CompileConditions conditions;
    eobjparse::sections::ExtendedAttributes extAttrs;
    eobjparse::sections::ProgramResource emptyResource;
    if (!SelectTargetDeclarations(line, *loaded, systemInfo ? &*systemInfo : nullptr,
                                  resource ? *resource : emptyResource, *packages, conditions, extAttrs, moduleRecords))
        return 1;
    saved = &*loaded->savedNames;

    std::optional<MergedProgram> merged;
    std::optional<easyc::project::ModuleLoadResult> loadedModules;
    bool missingModule = false;
    if (line.mergeModules) {
        merged = LoadMergedProgram(*loaded, projectOrigin, password, resourceModel,
            systemInfo && systemInfo->target == eobjparse::sections::CompileTarget::UniversalApp ? nullptr : &conditions,
            &extAttrs, line.modulePasswords);
        if (!merged)
            return 1;
        missingModule = merged->missingModules;
        saved = &merged->project.savedNames;
        extAttrs = std::move(merged->project.extendedAttributes);
    } else {
        const auto projectDirectory =
            std::filesystem::path(easyc::text::Utf8ToWide(projectOrigin)).parent_path();
        static const eobjparse::sections::ModuleRecords kNoModules;
        loadedModules = easyc::project::LoadModules(moduleRecords ? *moduleRecords : kNoModules,
                                                    projectDirectory, charset, line.password, line.modulePasswords);
        for (const auto& module : loadedModules->modules) {
            if (module.loaded) {
                if (auto issue = easyc::project::RuntimeError(module.model); !issue.empty()) {
                    std::cerr << "模块“" << module.name << "”：" << issue << '\n';
                    return 1;
                }
                continue;
            }
            missingModule = true;
            std::cerr << "error: " << module.error.ToString() << '\n';
        }
        if (missingModule)
            std::cerr << "  提示：缺失模块里的声明无法解析，相关类型会报未定义。\n";
    }

    auto& model = merged ? merged->project.model : loaded->model;
    if (merged)
        std::cout << "模型: 合并（导入声明 " << merged->project.importedDeclarations
                  << " 条 / 摘除签名 " << merged->project.removedSignatures << " 条 / 保留签名 "
                  << merged->project.preservedSignatures << " 条）\n";
    // 合并模型的资源段也合并了（模块窗体/组件/菜单/常量），组件引用要按合并后的 id 解析。
    const eobjparse::sections::ProgramResource* checkedResource =
        merged ? &merged->project.resource : resourceModel;
    if (systemInfo && checkedResource) {
        const auto error = eobjparse::universal::form_target_error(*checkedResource, systemInfo->target);
        if (!error.empty()) {
            std::cerr << "错误(10202): " << error << '\n';
            return 1;
        }
    }
    if (merged) {
        libraries = InspectSupportLibrariesOf(model, projectOrigin, &line);
        if (!RequireRuntime(libraries))
            return 1;
        easyc::project::RemapHostPackageNames(*packages, loaded->model, model);
    }
    const bool pending_ok = PreparePending(model, checkedResource ? *checkedResource : emptyResource, charset, line, merged,
                                           systemInfo ? &*systemInfo : nullptr, nullptr, nullptr, /*kReportErrors=*/true);
    CommandInfoCache commandCache;
    const auto findLibraryCommand = [&](u16 library, u32 command) {
        return FindCommandInfo(libraries, library, command, commandCache);
    };
    LibraryNamesCache namesCache;
    const auto user = eobjparse::sections::ReadUserInfo(archive, charset);
    easyc::projection::Input input;
    input.program = &model;
    input.sourcePath = AbsoluteSourcePath(projectOrigin);
    input.savedNames = saved;
    input.resource = checkedResource;
    input.systemInfo = systemInfo ? &*systemInfo : nullptr;
    input.userInfo = user ? &*user : nullptr;
    input.compileConditions = &conditions;
    input.extendedAttributes = &extAttrs;
    if (!extAttrs.entries.empty()) {
        const bool needsLibSchemas = std::ranges::any_of(extAttrs.entries, [](const auto& ea) {
            return edk::attrs::find_builtin_attr_schema(ea.name) == nullptr;
        });
        if (needsLibSchemas) {
            for (const auto& binding : libraries.libraries) {
                if (binding.state != easyc::project::SupportLibraryState::Loaded ||
                    !binding.installed.notifyPresent)
                    continue;
                std::string probeError;
                if (auto schemas = easyc::rt::ProbeLibraryAttrSchemas(
                        binding.resolvedPath, binding.installed.guid, probeError)) {
                    for (auto& s : *schemas)
                        input.libraryAttrSchemas.push_back(std::move(s));
                }
            }
        }
    }
    input.debugBuild = line.debug;
    input.findLibraryCommand = findLibraryCommand;
    input.findLibraryConstant = [&](u16 lib, u16 ordinal) { return ProbeLibraryConstant(libraries, lib, ordinal); };
    std::map<std::tuple<u16, u16, u32>, std::optional<easyc::project::LibraryUnitProperty>> unitPropertyCache;
    input.findUnitProperty = [&](u16 lib, u16 type, u32 property) {
        const auto key = std::tuple{lib, type, property};
        const auto [it, added] = unitPropertyCache.try_emplace(key);
        if (added)
            it->second = ProbeUnitProperty(libraries, lib, type, property);
        return it->second;
    };
    const auto targetSpec = easyc::config::TargetSpec::FromCommandLine(
        line, systemInfo ? &*systemInfo : nullptr);
    auto semantics = easyc::semantics::CheckProgram(
        model, charset,
        {
            .resource = checkedResource,
            .savedNames = saved,
            .modules = merged ? nullptr : moduleRecords,
            .packages = &*packages,
            .loadedModules = merged ? nullptr : &*loadedModules,
            .systemInfo = systemInfo ? &*systemInfo : nullptr,
            .compileInput = &input,
            .findLibraryCommand = findLibraryCommand,
            .findLibraryTypeState = [&](u16 library, u16 type) {
                return FindLibraryTypeState(libraries, library, type);
            },
            .findLibraryName = [&](std::string_view name, bool constant, auto* command) {
                return FindLibraryName(libraries, namesCache, name, constant, command);
            },
            .isEPackage = false,
            .targetPointer64 = targetSpec.is64Bit(),
            .checkDeadLoop = line.options.checkDeadLoop,
        });
    {
        std::map<u16, std::optional<edk::platform::TableSnapshot>> platformTableCache;
        const auto findLibMeta = [&](u16 slot) -> std::optional<easyc::semantics::LibraryMetadataSummary> {
            if (slot >= libraries.libraries.size())
                return std::nullopt;
            const auto& binding = libraries.libraries[slot];
            if (binding.state != easyc::project::SupportLibraryState::Loaded)
                return std::nullopt;
            auto [it, inserted] = platformTableCache.try_emplace(slot);
            if (inserted && binding.installed.notifyPresent) {
                std::string probeError;
                it->second = easyc::rt::ProbeLibraryPlatformTable(
                    binding.resolvedPath, binding.installed.guid, probeError);
            }
            return easyc::semantics::LibraryMetadataSummary{
                binding.installed.name, binding.installed.state, it->second};
        };
        const auto findLibTypeMeta = [&](u16 slot, u16 ordinal)
            -> std::optional<easyc::semantics::LibraryTypeMetadataSummary> {
            std::string name;
            const auto state = FindLibraryTypeState(libraries, slot, ordinal, &name);
            if (!state)
                return std::nullopt;
            return easyc::semantics::LibraryTypeMetadataSummary{std::move(name), *state};
        };
        for (auto& pd : easyc::semantics::CheckTargetPlatformSupport(
                 input, charset, targetSpec.toExtOs(),
                 findLibMeta, findLibTypeMeta,
                 merged ? nullptr : moduleRecords, &*packages)) {
            semantics.diagnostics.push_back(std::move(pd.diagnostic));
        }
    }
    auto errors = semantics.OfSeverity(easyc::Severity::Error);
    auto warnings = semantics.OfSeverity(easyc::Severity::Warning);
    const auto errorCount = static_cast<std::size_t>(std::ranges::distance(errors));
    std::cout << "语义: 程序集 " << semantics.assemblies << " / 子程序 " << semantics.handlers
              << " / 语句 " << semantics.statements << " / 未解析引用 "
              << semantics.unresolvedReferences << " / 错误 " << errorCount
              << " / 警告 " << std::ranges::distance(warnings) << '\n';
    // -v 列出全部警告（与下面的诊断同口径）：语料回归要按引用 id 统计 D1001，
    // 截断会把"剩下哪些未解析引用"藏起来。
    PrintCheckWarnings(semantics, line);
    if (!semantics.ok()) {
        const std::size_t limit = std::min(errorCount, line.ErrorLimit());
        for (const auto& error : errors | std::views::take(limit))
            std::cerr << "  " << error.ToString() << " " << easyc::program::FormatDiagnosticLocation(error) << '\n';
        PrintOmitted(errorCount, limit, "--max-errors");
        return 1;
    }
    return (missingModule || !pending_ok) ? 1 : 0;
}

}  // namespace easyc::cli
