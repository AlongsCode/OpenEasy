#include "cli_common.hpp"

#include "easyc/codegen/compile.hpp"
#include "easyc/config/target_spec.hpp"
#include "easyc/program/classes.hpp"
#include "easyc/project/entry.hpp"
#include "easyc/project/module_loader.hpp"
#include "easyc/project/reachability.hpp"
#include "eobjparse/project.hpp"

#include <algorithm>
#include <iostream>
#include <map>
#include <optional>
#include <ranges>

namespace easyc::cli {

int CommandCompile(CommandLine line) {
    std::string password = line.password;
    if (easyc::project::IsEzProjectInput(PathFromUtf8(line.source))) {
        easyc::project::EzLoadOptions ezOpts;
        if (!line.toolchain.empty()) {
            ezOpts.supportLibraryDir =
                easyc::text::WideToUtf8(easyc::codegen::SupportLibraryDirectory(line).wstring());
        }
        ezOpts.modulePassword = password;
        ezOpts.modulePasswords = line.modulePasswords;
        easyc::project::LoadedEzProject loadedEz;
        if (!easyc::project::LoadEzProject(PathFromUtf8(line.source), loadedEz, ezOpts)) {
            PrintEzLoadDiagnostics(loadedEz.diagnostics, line.ErrorLimit());
            return 1;
        }
        if (line.sourceOrigin.empty())
            line.sourceOrigin = easy_lang::fs_path_to_utf8(AnchorEzManifestPath(loadedEz));
        try {
            easyc::codegen::Compile(loadedEz.project, line, password, nullptr);
            if (line.emitX64Ir) {
                auto output = std::filesystem::path(easyc::text::Utf8ToWide(line.output));
                std::cout << easyc::text::WideToUtf8(output.replace_extension(L".ll").wstring()) << '\n';
            } else if (!line.checkX64) {
                std::cout << line.output << '\n';
            }
            return 0;
        } catch (const easyc::codegen::CompilationError& error) {
            const auto limit = std::min(error.diagnostics.size(), line.ErrorLimit());
            for (std::size_t i = 0; i < limit; ++i)
                std::cerr << error.diagnostics[i] << '\n';
            PrintOmitted(error.diagnostics.size(), limit, "--max-errors");
        } catch (const std::exception& error) {
            if (line.ErrorLimit())
                std::cerr << "easycl: " << error.what() << '\n';
            else
                PrintOmitted(1, 0, "--max-errors");
        } catch (const char* error) {
            if (line.ErrorLimit())
                std::cerr << "easycl: " << error << '\n';
            else
                PrintOmitted(1, 0, "--max-errors");
        }
        return 1;
    }
    auto archive = LoadArchiveWithPassword(line, password);
    if (!archive) {
        std::cerr << archive.error().ToString() << '\n';
        return 1;
    }
    if (ReportArchiveChecksums(*archive) && line.options.strictArchive) return 1;
    try {
        auto project = easyc::project::ReadProject(*archive);
        if (!project) {
            std::cerr << project.error().ToString() << '\n';
            return 1;
        }
        easyc::codegen::Compile(*project, line, password, &*archive);
        if (line.emitX64Ir) {
            auto output = std::filesystem::path(easyc::text::Utf8ToWide(line.output));
            std::cout << easyc::text::WideToUtf8(output.replace_extension(L".ll").wstring()) << '\n';
        } else if (!line.checkX64) {
            std::cout << line.output << '\n';
        }
        return 0;
    } catch (const easyc::codegen::CompilationError& error) {
        const auto limit = std::min(error.diagnostics.size(), line.ErrorLimit());
        for (std::size_t i = 0; i < limit; ++i)
            std::cerr << error.diagnostics[i] << '\n';
        PrintOmitted(error.diagnostics.size(), limit, "--max-errors");
    } catch (const std::exception& error) {
        if (line.ErrorLimit())
            std::cerr << "easycl: " << error.what() << '\n';
        else
            PrintOmitted(1, 0, "--max-errors");
    } catch (const char* error) {
        if (line.ErrorLimit())
            std::cerr << "easycl: " << error << '\n';
        else
            PrintOmitted(1, 0, "--max-errors");
    }
    return 1;
}

int CommandReach(CommandLine line) {
    std::string password = line.password;
    auto loaded = LoadProgram(line, password);
    if (!loaded)
        return 1;
    easyc::program::ProgramModel runtime;
    runtime.libraries.push_back(loaded->model.libraries.front());
    if (!RequireRuntime(InspectSupportLibrariesOf(runtime, line.source, &line)))
        return 1;
    auto resource = eobjparse::sections::ReadProgramResource(loaded->archive, loaded->charset);
    eobjparse::sections::ProgramResource emptyResource;
    eobjparse::sections::PackageInfo packages;
    eobjparse::sections::CompileConditions conditions;
    eobjparse::sections::ExtendedAttributes attributes;
    auto systemInfo = eobjparse::sections::ReadSystemInfo(loaded->archive);
    const auto targetSpec = easyc::config::TargetSpec::FromCommandLine(
        line, systemInfo ? &*systemInfo : nullptr);
    if (targetSpec.isLinux() && systemInfo && systemInfo->target == eobjparse::sections::CompileTarget::WindowsConsole)
        systemInfo->target = eobjparse::sections::CompileTarget::LinuxConsole;
    const auto* info = systemInfo ? &*systemInfo : nullptr;
    const auto modules = eobjparse::sections::ReadProjectModules(loaded->archive, loaded->charset, loaded->model);
    const eobjparse::sections::ModuleRecords* moduleRecords = modules ? &*modules : nullptr;
    if (!SelectTargetDeclarations(line, *loaded, info, resource ? *resource : emptyResource,
                                  packages, conditions, attributes, moduleRecords))
        return 1;
    // --merge-modules：模块声明/资源合并后的模型；模块代码的新 id 走 ExternalDeclarations，
    // 与未合并模型的 0x0C 区间同一口径（实现在 .ec 里，不算本工程死代码）。
    std::optional<MergedProgram> merged;
    if (line.mergeModules) {
        merged = LoadMergedProgram(*loaded, line.source, password, resource ? &*resource : nullptr,
            info && info->target == eobjparse::sections::CompileTarget::UniversalApp ? nullptr : &conditions,
            nullptr, line.modulePasswords);
        if (!merged)
            return 1;
    }
    const eobjparse::sections::ProgramResource* resourceModel =
        merged ? &merged->project.resource : resource ? &*resource : nullptr;
    auto& model = merged ? merged->project.model : loaded->model;
    if (!PreparePending(model, resourceModel ? *resourceModel : emptyResource, loaded->charset, line, merged, info))
        return 1;

    const auto classes = easyc::program::ClassModel::Build(model, loaded->charset);
    easyc::project::ExternalDeclarations external;
    if (merged) {
        external.handlers = &merged->project.importedHandlerIds;
        external.assemblies = &merged->project.importedAssemblyIds;
        std::cout << "模型: 合并（导入声明 " << merged->project.importedDeclarations
                  << " 条 / 保留签名 " << merged->project.preservedSignatures << " 条）\n";
    }
    const auto reach = easyc::project::AnalyzeReachability(
        model, classes, loaded->charset, info, resourceModel, merged ? nullptr : moduleRecords,
        merged ? &external : nullptr);

    if (line.verbose) {
        std::cout << "类模型: " << classes.Classes().size() << " 个\n";
        for (const auto& classInfo : classes.Classes()) {
            std::cout << "  " << Hex(classInfo.classId, 8) << " "
                      << (classInfo.name.empty() ? "(未命名)" : classInfo.name) << "  基类 "
                      << (classInfo.baseClass == 0 ? std::string("无")
                                                   : Hex(classInfo.baseClass, 8))
                      << "  链长 " << classInfo.chain.size() << "  构造 "
                      << (classInfo.initializeId ? Hex(classInfo.initializeId, 8)
                                                 : std::string("无"))
                      << "  析构 "
                      << (classInfo.destroyId ? Hex(classInfo.destroyId, 8) : std::string("无"))
                      << '\n';
            for (const auto& method : classInfo.methods)
                std::cout << "    方法 " << easyc::text::PadRight(method.name, 24) << Hex(method.handlerId, 8)
                          << '\n';
        }
    }

    std::cout << "编译目标: "
              << (info ? eobjparse::sections::CompileTargetName(info->target) : "未知（无系统信息段）")
              << '\n';
    const auto entry = easyc::project::ResolveEntry(model, info, resourceModel);
    if (entry) {
        std::cout << "入口: " << easyc::project::EntryKindName(entry->kind) << " 「"
                  << entry->name << "」 " << Hex(entry->id, 8) << '\n';
    } else {
        std::cout << "入口: 未解析（" << entry.error().message << "）\n";
    }
    std::cout << "可达性: 根 " << reach.roots.size() << " / 可达 " << reach.reachable.size()
              << " / 未达 " << reach.unreachable.size() << " / 边 " << reach.edges;
    if (reach.externalHandlers != 0)
        std::cout << " / 模块导入声明 " << reach.externalHandlers;
    if (reach.moduleTarget)
        std::cout << "（易模块目标：不做死代码判定，全部按可达处理）";
    else if (reach.allReachable && !reach.degraded)
        std::cout << "（全部按可达处理）";
    if (reach.degraded)
        std::cout << "（入口/事件/语句流不完整：已保守放行）";
    std::cout << '\n';

    const std::size_t limit = line.verbose ? reach.unreachable.size()
                                           : std::min<std::size_t>(reach.unreachable.size(), 20);
    for (std::size_t i = 0; i < limit; ++i) {
        const auto* handler = model.FindHandler(reach.unreachable[i]);
        std::cout << "  未达 " << Hex(reach.unreachable[i], 8) << " "
                  << (handler ? handler->name : "(未知子程序)") << '\n';
    }
    if (limit < reach.unreachable.size())
        std::cout << "  …（其余未达 " << reach.unreachable.size() - limit << " 个用 -v 查看）\n";
    return 0;
}

int CommandMerge(const CommandLine& line) {
    std::string password = line.password;
    auto loaded = LoadProgram(line, password);
    if (!loaded)
        return 1;
    const auto resource = eobjparse::sections::ReadProgramResource(loaded->archive, loaded->charset);
    const eobjparse::sections::ProgramResource* resourceModel = resource ? &*resource : nullptr;
    auto records = eobjparse::sections::ReadProjectModules(loaded->archive, loaded->charset, loaded->model);
    if (!records) {
        std::cerr << "error: " << records.error().ToString() << '\n';
        return 1;
    }
    const auto projectDirectory =
        std::filesystem::path(easyc::text::Utf8ToWide(line.source)).parent_path();
    auto modules = easyc::project::LoadModules(*records, projectDirectory, loaded->charset,
                                               password, line.modulePasswords);
    const auto report = easyc::project::AnalyzeModuleMerge(
        loaded->model, resourceModel, *records, modules, loaded->charset);

    bool missing = false;
    for (const auto& module : modules.modules) {
        if (module.loaded)
            continue;
        missing = true;
        std::cerr << "error: " << module.error.ToString() << '\n';
    }
    for (const auto& diagnostic : report.diagnostics)
        std::cerr << "warning: " << diagnostic.ToString() << '\n';

    std::size_t matched = 0;
    std::size_t unmatched = 0;
    std::size_t ambiguous = 0;
    std::size_t mismatches = 0;
    for (const auto& module : report.modules) {
        matched += module.Matched();
        unmatched += module.Unmatched();
        ambiguous += module.Ambiguous();
        mismatches += module.SignatureMismatches();
    }
    std::cout << "易模块: " << report.modules.size() << " 个    宿主签名声明 "
              << report.hostSignatures << " 条    绑定 " << matched << " / 未绑定 " << unmatched
              << " / 歧义 " << ambiguous << " / 签名不同 " << mismatches;
    if (report.unclaimed != 0)
        std::cout << "    模块缺失未合并 " << report.unclaimed;
    std::cout << '\n';
    for (const auto& module : report.modules) {
        std::cout << "  " << easyc::text::PadRight(module.name, 22)
                  << (module.loaded ? "已加载" : "缺失  ") << "  宿主签名 "
                  << module.hostSignatures << " / 模块声明 " << module.moduleDeclarations
                  << "  绑定 " << module.Matched() << " / 未绑定 " << module.Unmatched()
                  << " / 歧义 " << module.Ambiguous() << " / 签名不同 "
                  << module.SignatureMismatches() << '\n';
        if (!module.loaded && !module.error.message.empty())
            std::cout << "    " << module.error.ToString() << '\n';
        if (!line.verbose)
            continue;
        // 按类别统计：宿主签名数 / 绑定 / 未绑定 / 歧义 / 签名不同。
        struct KindStats {
            std::size_t host = 0;
            std::size_t matched = 0;
            std::size_t unmatched = 0;
            std::size_t ambiguous = 0;
            std::size_t mismatched = 0;
            std::size_t containers = 0;
        };
        std::map<easyc::project::ModuleDeclKind, KindStats> kindStats;
        for (const auto& alias : module.aliases) {
            KindStats& entry = kindStats[alias.kind];
            ++entry.host;
            if (alias.moduleId != 0)
                ++entry.matched;
            if (alias.container)
                ++entry.containers;
            if (alias.ambiguous)
                ++entry.ambiguous;
            if (alias.signatureMismatch)
                ++entry.mismatched;
            if (alias.moduleId == 0 && !alias.ambiguous && !alias.container)
                ++entry.unmatched;
        }
        for (const auto& [kind, entry] : kindStats) {
            std::cout << "    " << easyc::text::PadRight(easyc::project::ModuleDeclKindName(kind), 12)
                      << "宿主 " << entry.host << " / 绑定 " << entry.matched;
            if (entry.containers != 0)
                std::cout << " / 过程容器 " << entry.containers;
            std::cout << " / 未绑定 " << entry.unmatched << " / 歧义 " << entry.ambiguous
                      << " / 签名不同 " << entry.mismatched << '\n';
        }
        for (const auto& alias : module.aliases) {
            if (alias.moduleId != 0 && !alias.ambiguous && !alias.signatureMismatch)
                continue;
            std::cout << "    " << easyc::project::ModuleDeclKindName(alias.kind) << " "
                      << easyc::text::PadRight(alias.name.empty() ? "(未命名)" : alias.name, 24)
                      << Hex(alias.hostId, 8) << " → "
                      << (alias.moduleId ? Hex(alias.moduleId, 8) : std::string("未绑定"))
                      << (alias.ambiguous ? "  歧义" : "")
                      << (alias.signatureMismatch ? "  签名不同" : "");
            if (!alias.detail.empty())
                std::cout << "：" << alias.detail;
            std::cout << '\n';
        }
    }
    // 第二步：合并成可直接使用（检查/IR/可达性）的模型，并跑一遍语义自检。
    if (!missing) {
        auto merged = easyc::project::MergeModules(loaded->model, *records, std::move(modules),
                                                   resourceModel, loaded->charset, report,
                                                   loaded->savedNames ? &*loaded->savedNames : nullptr);
        std::cout << "合并后模型: 程序集 " << merged.model.assemblies.size() << " / 子程序 "
                  << merged.model.handlers.size() << " / 类型 " << merged.model.dataTypes.size()
                  << " / 全局 " << merged.model.globals.size() << " / Dll "
                  << merged.model.dllCommands.size() << "    导入声明 "
                  << merged.importedDeclarations << " / 摘除签名 " << merged.removedSignatures
                  << " / 保留签名 " << merged.preservedSignatures << " / 注入 _自身 "
                  << merged.injectedThis << '\n';
        std::cout << "合并后资源: 窗体 " << merged.resource.forms.size() << " / 组件 "
                  << merged.resource.TotalUnits() << " / 菜单记录 "
                  << merged.resource.TotalMenus() << " / 常量 "
                  << merged.resource.constants.size() << "    模块窗体 "
                  << merged.importedForms << " / 模块组件 " << merged.importedUnits
                  << " / 模块常量 " << merged.importedConstants << " / 常量改名 "
                  << merged.mergedConstants << '\n';
        for (const auto& diagnostic : merged.diagnostics)
            std::cerr << "warning: " << diagnostic.ToString() << '\n';
        const auto mergeTarget = easyc::config::TargetSpec::FromCommandLine(line);
        const auto semantics = easyc::semantics::CheckProgram(
            merged.model, loaded->charset,
            {
                .resource = &merged.resource,
                .savedNames = &merged.savedNames,
                .targetPointer64 = mergeTarget.is64Bit(),
                .checkDeadLoop = line.options.checkDeadLoop,
            });
        auto errors = semantics.OfSeverity(easyc::Severity::Error);
        auto warnings = semantics.OfSeverity(easyc::Severity::Warning);
        const auto errorCount = static_cast<std::size_t>(std::ranges::distance(errors));
        std::cout << "合并后语义: 语句 " << semantics.statements << " / 未解析引用 "
                  << semantics.unresolvedReferences << " / 错误 "
                  << errorCount << " / 警告 " << std::ranges::distance(warnings)
                  << '\n';
        PrintCheckWarnings(semantics, line);
        if (!semantics.ok()) {
            const std::size_t limit =
                line.verbose ? errorCount
                             : std::min<std::size_t>(errorCount, 10);
            for (const auto& error : errors | std::views::take(limit))
                std::cerr << "  合并后: " << error.ToString() << '\n';
            if (limit < errorCount)
                std::cerr << "  …（其余 " << errorCount - limit
                          << " 条用 -v 查看）\n";
        }
        if (!missing && !semantics.ok())
            return 1;
    }
    return missing ? 1 : 0;
}

}  // namespace easyc::cli
