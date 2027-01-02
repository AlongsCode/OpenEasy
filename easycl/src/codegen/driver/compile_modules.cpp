#include "driver/compile_internal.hpp"
#include "driver/module_compile.hpp"
#include "driver/module_projection.hpp"
#include "easyc/program/remap.hpp"
#include "easyc/program/static_locals.hpp"
#include "easyc/project/compile_conditions.hpp"
#include "easyc/project/core_identity.hpp"
#include "easyc/project/entry.hpp"
#include "easyc/semantics/checker.hpp"
#include "eobjparse/archive/loader.hpp"
#include "eobjparse/project.hpp"
#include "eobjparse/universal_controls.hpp"

#include <algorithm>
#include <cwchar>
#include <iostream>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string_view>

namespace easyc::codegen::compile_detail {
namespace {

std::string extractEpkRemarkName(std::string_view remark) {
    constexpr std::string_view prefix = "_-@M<EPK_";
    const auto start = remark.find(prefix);
    if (start == std::string_view::npos)
        return {};
    const auto nameStart = start + prefix.size();
    const auto end = remark.find('>', nameStart);
    if (end == std::string_view::npos || end <= nameStart)
        return {};
    return std::string(remark.substr(nameStart, end - nameStart));
}

std::string_view modulePathStem(std::string_view path) noexcept {
    while (!path.empty() && (path.front() == ' ' || path.front() == '\t')) path.remove_prefix(1);
    while (!path.empty() && (path.back() == ' ' || path.back() == '\t')) path.remove_suffix(1);
    if (!path.empty() && path.front() == '$') path.remove_prefix(1);
    if (const auto slash = path.find_last_of("/\\"); slash != std::string_view::npos) {
        path.remove_prefix(slash + 1);
    }
    if (path.size() >= 3 &&
        path[path.size() - 3] == '.' &&
        (path[path.size() - 2] == 'e' || path[path.size() - 2] == 'E') &&
        (path[path.size() - 1] == 'c' || path[path.size() - 1] == 'C')) {
        path.remove_suffix(3);
    }
    return path;
}

void appendUniqueModuleAlias(std::vector<std::string> &out, std::string_view candidate) {
    if (candidate.empty()) return;
    const auto fold = [](unsigned char c) { return c >= 'A' && c <= 'Z' ? c + 32 : int(c); };
    for (const auto &existing : out) {
        if (std::ranges::equal(existing, candidate, {}, fold, fold)) return;
    }
    out.emplace_back(candidate);
}

}  // namespace

void ValidateProjectForms(const eobjparse::sections::ProgramResource &resource,
                          eobjparse::sections::CompileTarget originalTarget) {
    if (auto error = eobjparse::universal::form_target_error(resource, originalTarget);
        !error.empty())
        throw CompilationError({"错误(10202): " + error});
}

void FilterConditionalProject(program::ProgramModel &model,
                              eobjparse::sections::ProgramResource &resource,
                              eobjparse::sections::PackageInfo &packages,
                              eobjparse::sections::LostProgram &names,
                              const eobjparse::sections::CompileConditions &conditions,
                              eobjparse::sections::ExtendedAttributes *activeAttributes,
                              text::Charset charset, bool isUniversal,
                              program::SourceIndex *sources,
                              const eobjparse::sections::ModuleRecords *moduleRecords,
                              const program::SourceMap *sourceMap) {
    if (auto result = project::FilterConditionalMethods(model, resource, packages, names,
                                                        conditions, activeAttributes, charset, isUniversal,
                                                        sources, moduleRecords, sourceMap); !result)
        throw CompilationError({"错误(10203): " + result.error()});
}

void FilterMergedModuleForms(project::MergedProject &merged,
                             eobjparse::sections::LostProgram &names,
                             const eobjparse::sections::CompileConditions &conditions,
                             const config::TargetSpec &spec,
                             eobjparse::sections::CompileTarget originalTarget,
                             text::Charset charset,
                             program::SourceIndex *sources,
                             const program::SourceMap *sourceMap) {
    if (spec.isElf() && !spec.isUniversal() && !merged.resource.forms.empty()) {
        // 模块窗体已经重编号，必须按合并后的 ID 保存诊断名称。易包映射稍后按 ID 重建。
        eobjparse::sections::PackageInfo pending;
        if (auto result = project::FilterConditionalMethods(merged.model, merged.resource, pending,
                                                            names, conditions, nullptr, charset, false,
                                                            sources, nullptr, sourceMap); !result)
            throw CompilationError({"错误(10203): " + result.error()});
    }
    ValidateProjectForms(merged.resource, originalTarget);
}

// 45B460 removes hidden assemblies and their methods after reading the project.
// Declared module ranges retain the corresponding consecutive table entries.
bool IsHiddenAssembly(const program::Assembly &assembly) {
    return (assembly.classFlags & 2) || assembly.name == "__HIDDEN_TEMP_MOD__";
}

void RemoveHiddenAssemblies(program::ProgramModel &model,
                            const eobjparse::sections::ModuleRecords &modules,
                            eobjparse::sections::PackageInfo &packages) {
    std::set<u32> hidden;
    for (const auto &assembly : model.assemblies)
        if (IsHiddenAssembly(assembly))
            hidden.insert(assembly.id);
    if (hidden.empty())
        return;
    for (const auto &module : modules.modules) {
        for (const auto &range : module.ranges) {
            auto first = std::ranges::find(model.assemblies, range.id, &program::Assembly::id);
            if (first != model.assemblies.end() &&
                range.count <= static_cast<size_t>(model.assemblies.end() - first))
                for (u32 i = 0; i < range.count; ++i)
                    hidden.erase(first[i].id);
        }
    }
    if (hidden.empty())
        return;
    std::vector<std::string> retainedNames;
    for (size_t i = 0; i < model.handlers.size(); ++i)
        if (!hidden.contains(model.handlers[i].assembly))
            retainedNames.push_back(std::move(packages.packageNames.at(i)));
    packages.packageNames = std::move(retainedNames);
    std::erase_if(model.handlers, [&](const auto &h) { return hidden.contains(h.assembly); });
    std::erase_if(model.assemblies, [&](const auto &a) { return hidden.contains(a.id); });
}

ImportedDeclarationVisibility CollectImportedDeclarationVisibility(const project::MergedProject &merged) {
    ImportedDeclarationVisibility vis;
    for (size_t i = 0; i < merged.modules.modules.size(); ++i) {
        const auto &mod = merged.modules.modules[i];
        if (!mod.loaded || i >= merged.moduleMaps.size() || !merged.moduleMaps[i])
            continue;
        const auto &map = *merged.moduleMaps[i];
        const bool hasReport = i < merged.report.modules.size();
        const std::string &modName = hasReport ? merged.report.modules[i].name : mod.name;
        std::vector<std::string> aliases;
        appendUniqueModuleAlias(aliases, modName);
        appendUniqueModuleAlias(aliases, mod.name);
        appendUniqueModuleAlias(aliases, modulePathStem(mod.recordedPath));
        appendUniqueModuleAlias(aliases, modulePathStem(mod.resolvedPath));
        if (hasReport) {
            appendUniqueModuleAlias(aliases, modulePathStem(merged.report.modules[i].path));
        }
        auto &byName = vis.moduleAliases[modName];
        for (const auto &alias : aliases) {
            appendUniqueModuleAlias(byName, alias);
        }
        for (const auto &h : mod.model.handlers) {
            const u32 id = map.Apply(h.id);
            vis.handlerAliases.emplace(id, aliases);
        }
        for (const auto &g : mod.model.globals) {
            const u32 id = map.Apply(g.id);
            vis.globals.emplace(id, modName);
            if ((g.flags & 0x0100u) != 0u)
                vis.publicGlobals.insert(id);
        }
        for (const auto &d : mod.model.dllCommands) {
            const u32 id = map.Apply(d.id);
            vis.dllCommands.emplace(id, modName);
            vis.dllCommandAliases.emplace(id, aliases);
            if (d.IsPublic())
                vis.publicDllCommands.insert(id);
        }
        if (mod.resource) {
            for (const auto &c : mod.resource->constants) {
                const u32 id = map.Apply(c.id);
                vis.constants.emplace(id, modName);
                vis.constantAliases.emplace(id, aliases);
                if (!c.hidden && eobjparse::sections::IsConstantPublic(c.type))
                    vis.publicConstants.insert(id);
            }
            for (const auto &f : mod.resource->forms) {
                vis.forms.insert(map.Apply(f.id));
            }
        }
    }
    return vis;
}

MergedModulesResult MergeReferencedModules(
    const program::ProgramModel &model,
    const eobjparse::sections::ProgramResource &resource,
    const eobjparse::sections::ModuleRecords &modules,
    eobjparse::sections::LostProgram &names,
    const fs::path &source,
    text::Charset charset,
    const std::string &password,
    const eobjparse::sections::ExtendedAttributes *hostAttributes,
    const std::vector<std::pair<std::string, std::string>> &modulePasswords) {
    auto loaded = project::LoadModules(modules, source.parent_path(), charset, password, modulePasswords);
    std::vector<std::string> moduleErrors;
    for (const auto &module : loaded.modules)
        if (!module.loaded)
            moduleErrors.push_back("easycl: " + module.error.ToString());
        else if (auto issue = project::RuntimeError(module.model); !issue.empty())
            moduleErrors.push_back("模块“" + module.name + "”：" + issue);
    if (!moduleErrors.empty())
        throw CompilationError(std::move(moduleErrors));
    std::vector<eobjparse::sections::PackageInfo> modulePackagesList;
    modulePackagesList.reserve(loaded.modules.size());
    for (auto &module : loaded.modules) {
        auto modulePackages = Checked(eobjparse::sections::ReadPackageInfo(module.archive, module.model.handlers.size(), charset));
        // 兼容原版 e.exe 配套 .ec（仅在程序集备注写入 _-@M<EPK_包名> 而未写 0x0D 段的情况）。
        for (size_t hi = 0; hi < module.model.handlers.size() && hi < modulePackages.packageNames.size(); ++hi) {
            if (!modulePackages.packageNames[hi].empty()) continue;
            const auto &h = module.model.handlers[hi];
            if (const auto *owner = module.model.FindAssembly(h.assembly)) {
                if (!h.IsPublic() && !owner->IsClass()) continue;
                auto fromRemark = extractEpkRemarkName(owner->remark);
                if (!fromRemark.empty())
                    modulePackages.packageNames[hi] = std::move(fromRemark);
            }
        }
        if (std::ranges::any_of(module.model.assemblies, IsHiddenAssembly)) {
            const auto dependencies = Checked(eobjparse::sections::ReadProjectModules(module.archive, charset, module.model));
            RemoveHiddenAssemblies(module.model, dependencies, modulePackages);
        }
        modulePackagesList.push_back(std::move(modulePackages));
    }
    auto report = project::AnalyzeModuleMerge(model, &resource, modules, loaded, charset);
    // 收集被非模块宿主声明实际引用的类 ID：旧版模块（如精易模块早期版本）删除或改名的类
    // 若仅作为未使用的宿主签名桩存在，交由 MergeModules 保守保留（伴随 M0202 警告），
    // 仅当宿主自身代码真正引用该缺失类时才报 10001。
    auto inAnyModuleRange = [&](u32 id) -> bool {
        const u32 cat = (id >> 24) & 0x0Fu;
        const u32 low = id & edk::ids::kLow24Mask;
        for (const auto &rec : modules.modules) {
            for (const auto &r : rec.ranges) {
                if (((r.id >> 24) & 0x0Fu) != cat) continue;
                const u32 start = r.id & edk::ids::kLow24Mask;
                if (low >= start && low - start < r.count) return true;
            }
        }
        return false;
    };
    std::set<u32> hostUsedTypes;
    for (const auto &g : model.globals)
        if (!inAnyModuleRange(g.id)) hostUsedTypes.insert(g.type);
    for (const auto &dt : model.dataTypes)
        if (!inAnyModuleRange(dt.id))
            for (const auto &f : dt.memberList) hostUsedTypes.insert(f.type);
    for (const auto &a : model.assemblies)
        if (!inAnyModuleRange(a.id)) {
            if (a.baseClass) hostUsedTypes.insert(a.baseClass);
            for (const auto &v : a.variableList) hostUsedTypes.insert(v.type);
        }
    for (const auto &h : model.handlers)
        if (!inAnyModuleRange(h.id)) {
            if (h.resultType) hostUsedTypes.insert(h.resultType);
            for (const auto &v : h.argumentVariables) hostUsedTypes.insert(v.type);
            for (const auto &v : h.localVariables) hostUsedTypes.insert(v.type);
        }
    std::vector<std::string> moduleWarnings;
    for (const auto &module : report.modules)
        for (const auto &alias : module.aliases)
            if (alias.kind == project::ModuleDeclKind::Assembly && !alias.container &&
                !alias.moduleId && !alias.ambiguous) {
                if (hostUsedTypes.contains(alias.hostId))
                    moduleErrors.emplace_back("错误(10001): 指定数据类型名称未找到（模块“" + module.name +
                                              "”中缺少类“" + alias.name + "”）。");
                else
                    moduleWarnings.emplace_back("警告(10001): 指定数据类型名称未找到（模块“" + module.name +
                                                "”中缺少类“" + alias.name + "”，当前工程未引用该类，已降级为警告并忽略）。");
            }
    if (!moduleErrors.empty())
        throw CompilationError(std::move(moduleErrors));
    auto merged = project::MergeModules(model, modules, std::move(loaded), &resource, charset, report, &names, hostAttributes);
    names = std::move(merged.savedNames);
    for (const auto &diagnostic : report.diagnostics) {
        if (diagnostic.severity == Severity::Error)
            moduleErrors.push_back("easycl: " + diagnostic.ToString());
        else
            moduleWarnings.push_back("warning: " + diagnostic.ToString());
    }
    for (const auto &diagnostic : merged.diagnostics) {
        if (diagnostic.severity == Severity::Error)
            moduleErrors.push_back("easycl: " + diagnostic.ToString());
        else
            moduleWarnings.push_back("warning: " + diagnostic.ToString());
    }
    if (!moduleErrors.empty())
        throw CompilationError(std::move(moduleErrors));
    return MergedModulesResult{std::move(merged), std::move(modulePackagesList), std::move(moduleWarnings)};
}

void PropagateImportedPackageFunctions(
    eobjparse::sections::PackageInfo &packages,
    const project::MergedProject &merged,
    const std::vector<eobjparse::sections::PackageInfo> &modulePackages) {
    if (packages.packageNames.size() != merged.model.handlers.size())
        packages.packageNames.resize(merged.model.handlers.size());
    std::map<u32, size_t> slotById;
    for (size_t i = 0; i < merged.model.handlers.size(); ++i)
        slotById.emplace(merged.model.handlers[i].id, i);
    for (size_t mi = 0; mi < merged.modules.modules.size(); ++mi) {
        if (mi >= modulePackages.size() || mi >= merged.moduleMaps.size() || !merged.moduleMaps[mi])
            continue;
        const auto &modPkgs = modulePackages[mi];
        if (modPkgs.Empty())
            continue;
        const auto &modModel = merged.modules.modules[mi].model;
        const auto &idMap = *merged.moduleMaps[mi];
        for (size_t hi = 0; hi < modModel.handlers.size() && hi < modPkgs.packageNames.size(); ++hi) {
            if (modPkgs.packageNames[hi].empty())
                continue;
            const u32 mergedId = idMap.Apply(modModel.handlers[hi].id);
            if (auto it = slotById.find(mergedId); it != slotById.end())
                packages.packageNames[it->second] = modPkgs.packageNames[hi];
        }
    }
}

std::map<u32, std::string> ImportedHandlerNames(const program::ProgramModel &model,
                                                const project::MergedProject *merged) {
    std::map<u32, std::string> imports;
    if (merged) {
        for (u32 id : merged->importedHandlerIds) {
            const auto it = std::ranges::find(merged->moduleMaps, model.HandlerIdMapPtr(id));
            const auto index = it - merged->moduleMaps.begin();
            if (it != merged->moduleMaps.end() && static_cast<size_t>(index) < merged->report.modules.size())
                imports.emplace(id, merged->report.modules[index].name);
        }
    }
    return imports;
}

void CompileModuleOutput(const project::Project &project,
                         const config::CommandLine &line,
                         const std::string &password,
                         const eobjparse::archive::Archive *sourceArchive,
                         const fs::path &source,
                         const fs::path &target,
                         const fs::path &extension,
                         const eobjparse::sections::SystemInfo &system,
                         const config::TargetSpec &spec,
                         const eobjparse::sections::CompileConditions &conditions,
                         eobjparse::sections::ExtendedAttributes activeAttributes,
                         const eobjparse::sections::AuxInfo3 &effectiveProtection,
                         program::SourceIndex *sources) {
    if (system.fileType != eobjparse::sections::FileType::Source)
        throw std::runtime_error("module compilation requires a source (.e) project");
    if (line.staticLink || line.debug || line.targetX64 || line.targetLinuxX64 || line.emitX64Ir || line.checkX64)
        throw std::runtime_error("module (.ec) does not support --static, --debug, --x64, or --linux-x64");
    if (fs::exists(target) || _wcsicmp(extension.c_str(), L".ec") != 0)
        throw std::runtime_error("output must be a new .ec file");

    std::optional<eobjparse::archive::Archive> synthesizedArchive;
    const eobjparse::archive::Archive *effectiveArchive = sourceArchive;
    if (!effectiveArchive) {
        eobjparse::Project tmpProj;
        tmpProj.hasSystemInfo = true;
        tmpProj.systemInfo = system;
        tmpProj.hasUserInfo = true;
        tmpProj.userInfo = project.user;
        tmpProj.hasProgram = true;
        tmpProj.program = project.program;
        tmpProj.resource = project.resource;
        tmpProj.moduleRecords = project.modules;
        tmpProj.lostProgram = project.names;
        tmpProj.initialModules = project.initialModules;
        tmpProj.compileConditions = project.conditions;
        tmpProj.extendedAttributes = project.extendedAttributes;
        tmpProj.auxInfo3 = project.moduleProtection;
        const auto rawBytes = eobjparse::WriteProjectBytes(tmpProj);
        auto loadedArch = eobjparse::archive::LoadArchiveBytes(
            std::span<const eobjparse::u8>(rawBytes.data(), rawBytes.size()));
        if (!loadedArch)
            throw std::runtime_error("failed to synthesize module source archive: " + loadedArch.error().ToString());
        synthesizedArchive = std::move(loadedArch->archive);
        effectiveArchive = &*synthesizedArchive;
    }

    auto model = project.program;
    auto resource = project.resource;
    auto names = project.names;
    auto initial = project.initialModules;
    auto packages = project.packages;
    const auto &modules = project.modules;
    const auto originalForms = resource.forms.size();
    FilterConditionalProject(model, resource, packages, names, conditions, &activeAttributes,
                             system.charset, spec.isUniversal(), sources, &modules, project.sourceMap);
    ValidateProjectForms(resource, project.system.target);
    if (!model.mainMethod) {
        if (auto entry = project::ResolveEntry(model, &system, &resource, line.options.entryPreference))
            model.mainMethod = entry->id;
    }
    const bool hasReferences = !modules.modules.empty();
    {
        const fs::path libDir = SupportLibraryDirectory(line);
        if (libDir.empty())
            throw std::runtime_error("找不到 ERT 核心运行时或离线元数据目录，请检查工具链 libs/ert/lib.meta.json（或指定 --toolchain）。");

        const fs::path tcRoot = line.toolchain.empty() ? fs::path{} : fs::absolute(text::Utf8ToWide(line.toolchain));
        LibrarySession session;
        std::map<u32, std::string> imports;
        std::set<u32> importedPublicHandlers;
        ImportedDeclarationVisibility importedDecls;
        if (hasReferences) {
            auto mergedResult = MergeReferencedModules(model, resource, modules, names, source, system.charset,
                                                       password, &activeAttributes, line.modulePasswords);
            auto &merged = mergedResult.merged;
            if (line.WarningLimit()) {
                const auto limit = std::min(line.WarningLimit(), mergedResult.warnings.size());
                for (size_t i = 0; i < limit; ++i)
                    std::cerr << mergedResult.warnings[i] << '\n';
                if (limit < mergedResult.warnings.size())
                    std::cerr << "共 " << mergedResult.warnings.size()
                              << " 条警告，已显示 " << limit << " 条。\n";
            }

            FilterMergedModuleForms(merged, names, conditions, spec, project.system.target,
                                    system.charset, sources, project.sourceMap);
            session.load(merged.model, source, libDir, tcRoot);
            if (!merged.resource.forms.empty())
                session.ensureLoadedForForms(merged.resource, /*includeRawPayload=*/false);
            // 在 PrepareModuleProjection / ApplyModulePublishVisibility 剥离非「继续公开」标记前，
            // 先记录所引用 .ec 的原始公开符号表，确保当前模块的待编译语句可正常调用子模块公开符号。
            importedDecls = CollectImportedDeclarationVisibility(merged);
            for (const auto &handler : merged.model.handlers) {
                if (!merged.importedHandlerIds.contains(handler.id)) continue;
                const auto moduleMap = std::ranges::find(merged.moduleMaps, merged.model.HandlerIdMapPtr(handler.id));
                if (moduleMap != merged.moduleMaps.end()) {
                    const size_t modIndex = static_cast<size_t>(moduleMap - merged.moduleMaps.begin());
                    imports.emplace(handler.id, merged.report.modules[modIndex].name);
                }
                if (handler.IsPublic()) importedPublicHandlers.insert(handler.id);
            }
            const auto continuePublic = ModuleContinuePublicFlags(modules);
            (void)PrepareModuleProjection(merged, resource, initial, names, system.charset, session.bindings, &continuePublic);
            project::RemapHostPackageNames(packages, model, merged.model);
            PropagateImportedPackageFunctions(packages, merged, mergedResult.modulePackages);
            // 先编译当前模块待编译语句（此时被引用模块的类名与公开可见性尚未剥离），再执行发布可见性裁剪。
            RestorePendingStatementsIfNeeded(session, merged.model, merged.resource, system.charset, imports,
                                             spec.toTargetAvailability(), sources, project.sourceMap,
                                             &importedPublicHandlers, &importedDecls);
            ApplyModulePublishVisibility(merged, modules);
            model = std::move(merged.model);
            resource = std::move(merged.resource);
            activeAttributes = std::move(merged.extendedAttributes);
        } else {
            session.load(model, source, libDir, tcRoot);
            RestorePendingStatementsIfNeeded(session, model, resource, system.charset, imports,
                                             spec.toTargetAvailability(), sources, project.sourceMap);
        }
        // 校验 0x12 扩展属性（含内置 Schema 与支持库 NasGetAttrSchema）
        {
            const auto libSchemas = session.collectLibraryAttrSchemas(activeAttributes);
            std::vector<std::string> attrDiagnostics;
            for (const auto &d : semantics::CheckExtendedAttributes(
                     model, &activeAttributes, system.charset, libSchemas, spec.isWindows())) {
                if (d.severity == Severity::Warning) {
                    if (line.WarningLimit())
                        std::cerr << semantics::DeclarationWarningText(d)
                                  << semantics::FormatDiagnosticLocationTag(d, sources, project.sourceMap) << '\n';
                } else {
                    attrDiagnostics.push_back("错误(" + d.code + "): " + d.message +
                                              semantics::FormatDiagnosticLocationTag(d, sources, project.sourceMap));
                }
            }
            if (!attrDiagnostics.empty())
                throw CompilationError(std::move(attrDiagnostics));
        }
        // Linux 易模块直接发布归档，不经过 LLVM，也要在排除窗口后检查公开代码。
        if (spec.isElf()) {
            projection::Input input;
            input.program = &model;
            input.systemInfo = &system;
            input.resource = &resource;
            input.savedNames = &names;
            input.compileConditions = &conditions;
            input.extendedAttributes = &activeAttributes;
            input.sourceMap = project.sourceMap;
            input.findLibraryCommand = [&](u16 slot, u32 id) { return session.findCommand(slot, id); };
            input.findLibraryConstant = [&](u16 slot, u16 id) { return session.findConstant(slot, id); };
            std::vector<std::string> diagnostics;
            CheckTargetPlatform(input, system.charset, spec, session, packages, diagnostics, sources);
            if (!diagnostics.empty()) throw CompilationError(std::move(diagnostics));
        }
    }
    // 与原版 e.exe 一致：编译发布易模块 (.ec) 前清空 _临时子程序测试体（需在待编译语句恢复之后执行，
    // 避免 _启动子程序 等待编译语句因找不到 _临时子程序 而报错），再迁移静态局部变量。
    for (auto &h : model.handlers) {
        if ((h.assembly >> 24) == 9 && h.name == "_临时子程序") {
            h.name.clear();
            h.remark.clear();
            h.localCount = 0;
            h.localsRaw = {};
            h.localVariables.clear();
            h.code = {};
        }
    }
    model = std::move(Checked(program::PrepareStaticLocals(model)).program);

    const auto ecBytes = BuildModuleArchiveBytes(
        *effectiveArchive, model, resource, initial, packages,
        effectiveProtection, system.charset,
        hasReferences || !sourceArchive || resource.forms.size() != originalForms,
        false, &activeAttributes);
    WriteNewBinaryFile(target, {ecBytes.data(), ecBytes.size()});
    if (line.verbose)
        std::cout << "EC module: bytes=" << ecBytes.size()
                  << " encrypted=" << (effectiveProtection.HasPassword() ? 1 : 0)
                  << " nested=" << modules.modules.size() << '\n';
}

ProjectModuleImportState LoadSessionAndMergeModules(
    LibrarySession &session,
    program::ProgramModel &model,
    eobjparse::sections::ProgramResource &resource,
    eobjparse::sections::LostProgram &names,
    eobjparse::sections::InitialModules &initial,
    eobjparse::sections::PackageInfo &packages,
    eobjparse::sections::ExtendedAttributes &activeAttributes,
    const eobjparse::sections::ModuleRecords &modules,
    const eobjparse::sections::SystemInfo &system,
    const eobjparse::sections::CompileConditions &conditions,
    const config::TargetSpec &spec,
    eobjparse::sections::CompileTarget originalTarget,
    const config::CommandLine &line,
    const fs::path &source,
    const fs::path &libDir,
    const std::string &password,
    program::SourceIndex *sources,
    const program::SourceMap *sourceMap) {
    ProjectModuleImportState state;
    const fs::path tcRoot = line.toolchain.empty() ? fs::path{} : fs::absolute(text::Utf8ToWide(line.toolchain));
    if (modules.modules.empty()) {
        session.load(model, source, libDir, tcRoot);
        return state;
    }

    auto mergedResult = MergeReferencedModules(model, resource, modules, names, source, system.charset,
                                               password, &activeAttributes, line.modulePasswords);
    state.mergeWarnings = std::move(mergedResult.warnings);
    auto &merged = mergedResult.merged;
    FilterMergedModuleForms(merged, names, conditions, spec, originalTarget, system.charset, sources, sourceMap);
    session.load(merged.model, source, libDir, tcRoot);
    // 合并模块的窗体在 PrepareModuleProjection 之前 rawPayload 仍是模块内旧槽位，
    // 这里按已重映射的 u.dataType 预加载支持库，确保 ModuleProperties::convert 能找到目标库。
    if (!merged.resource.forms.empty())
        session.ensureLoadedForForms(merged.resource, /*includeRawPayload=*/false);
    state.importedDecls = CollectImportedDeclarationVisibility(merged);
    const auto continuePublic = ModuleContinuePublicFlags(modules);
    for (auto &handler : merged.model.handlers) {
        if (!merged.importedHandlerIds.contains(handler.id)) continue;
        const auto moduleMap = std::ranges::find(merged.moduleMaps, merged.model.HandlerIdMapPtr(handler.id));
        if (moduleMap != merged.moduleMaps.end()) {
            const size_t modIndex = static_cast<size_t>(moduleMap - merged.moduleMaps.begin());
            state.importedHandlerModules.emplace(handler.id, merged.report.modules[modIndex].name);
        }
        if (handler.IsPublic()) state.importedPublicHandlers.insert(handler.id);
        if (moduleMap != merged.moduleMaps.end()) {
            const size_t modIndex = static_cast<size_t>(moduleMap - merged.moduleMaps.begin());
            if (spec.isEpk() && (modIndex >= continuePublic.size() || !continuePublic[modIndex]))
                handler.flags &= ~8u;
        }
    }
    (void)PrepareModuleProjection(merged, resource, initial, names, system.charset, session.bindings,
                                  spec.isEpk() ? &continuePublic : nullptr);
    if (spec.isEpk()) {
        RestorePendingStatementsIfNeeded(session, merged.model, merged.resource, system.charset,
                                         state.importedHandlerModules, spec.toTargetAvailability(),
                                         sources, sourceMap, &state.importedPublicHandlers, &state.importedDecls);
        ApplyModulePublishVisibility(merged, modules);
    }
    project::RemapHostPackageNames(packages, model, merged.model);
    PropagateImportedPackageFunctions(packages, merged, mergedResult.modulePackages);
    model = std::move(merged.model);
    resource = std::move(merged.resource);
    activeAttributes = std::move(merged.extendedAttributes);
    return state;
}

}  // namespace easyc::codegen::compile_detail
