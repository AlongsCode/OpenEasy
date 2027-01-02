#include "driver/compile_internal.hpp"
#include "driver/module_compile.hpp"
#include "driver/universal_events.hpp"
#include "easyc/program/static_locals.hpp"
#include "easyc/project/core_identity.hpp"
#include "easyc/project/entry.hpp"
#include "easyc/semantics/checker.hpp"
#include "eobjparse/sections/program.hpp"

#include <cwchar>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace easyc::codegen {
namespace {

namespace fs = std::filesystem;
using namespace compile_detail;

void validateAndroidTarget(const eobjparse::sections::SystemInfo &system,
                           const config::CommandLine &line,
                           const config::TargetSpec &spec,
                           const fs::path &extension) {
    if (!spec.isAndroid() || spec.isStaticLib())
        return;
    using Target = eobjparse::sections::CompileTarget;
    if (spec.isAar()) {
        if (system.target != Target::WindowsDll)
            throw std::runtime_error("Android AAR 导出需要无窗口的动态链接库工程。");
        if (line.sourceDebugToken)
            throw std::runtime_error("导出 Android AAR 不支持应用宿主源码调试。");
    } else {
        if (system.target != Target::UniversalApp && system.target != Target::WindowsConsole &&
            system.target != Target::LinuxConsole)
            throw std::runtime_error("Android 应用需要全平台程序或无界面的控制台程序。动态链接库请输出 .aar。");
        if (_wcsicmp(extension.c_str(), L".so"))
            throw std::runtime_error("Android 应用请输出 .so，动态链接库请输出 .aar。");
    }
}

void validateNativeOutputTarget(const eobjparse::sections::SystemInfo &system,
                                const config::CommandLine &line,
                                const config::TargetSpec &spec,
                                const fs::path &target,
                                const fs::path &extension,
                                bool dllProject,
                                bool universalApp) {
    if (line.debug && _wcsicmp(extension.c_str(), L".exe"))
        throw std::runtime_error("debug output must be a new .exe file");
    if (spec.isElf()) {
        if (fs::exists(target))
            throw std::runtime_error("output already exists: " + text::WideToUtf8(target.wstring()));
        if (spec.isStaticLib()) {
            if (_wcsicmp(extension.c_str(), L".a") != 0)
                throw std::runtime_error("ELF 静态库输出文件必须为新的 .a 文件");
            if (system.fileType != eobjparse::sections::FileType::Source)
                throw std::runtime_error("静态库编译需要源码工程");
        } else if (system.fileType != eobjparse::sections::FileType::Source ||
                   (!spec.isEpk() && !spec.isAar() && !universalApp &&
                    system.target != eobjparse::sections::CompileTarget::LinuxConsole &&
                    system.target != eobjparse::sections::CompileTarget::WindowsConsole)) {
            throw std::runtime_error("Linux x64 编译需要控制台、全平台程序或易包。请先切换工程类型或选择易包输出。");
        }
    } else if (spec.isStaticLib()) {
        if (fs::exists(target) || _wcsicmp(extension.c_str(), L".lib") != 0)
            throw std::runtime_error("Windows 静态库输出文件必须为新的 .lib 文件");
        if (system.fileType != eobjparse::sections::FileType::Source)
            throw std::runtime_error("静态库编译需要源码工程");
    } else {
        if (fs::exists(target) || (_wcsicmp(extension.c_str(), L".exe") &&
                                   (!dllProject || (_wcsicmp(extension.c_str(), L".dll") && !spec.isEpk())) &&
                                   (!line.emitX64Ir || _wcsicmp(extension.c_str(), L".ll"))))
            throw std::runtime_error(dllProject ? "output must be a new .dll, .epk, or .exe file"
                                                : "output must be a new .exe file");
        if (system.fileType != eobjparse::sections::FileType::Source ||
            (!dllProject && !universalApp && system.target != eobjparse::sections::CompileTarget::WindowsForm &&
             system.target != eobjparse::sections::CompileTarget::WindowsConsole))
            throw std::runtime_error("LLVM backend requires a Windows executable or DLL project");
    }
}

}  // namespace

void Compile(const project::Project &project, const config::CommandLine &line,
             const std::string &password, const eobjparse::archive::Archive *sourceArchive) {
    if (auto error = project::RuntimeError(project.program); !error.empty())
        throw std::runtime_error(error);

    const fs::path source = fs::absolute(text::Utf8ToWide(line.SourceOrigin())).lexically_normal();
    const fs::path target = fs::absolute(text::Utf8ToWide(line.output)).lexically_normal();
    auto system = project.system;
    if (system.fileType == eobjparse::sections::FileType::Source) {
        const auto issues = eobjparse::sections::CheckSourceStatementIndices(project.program);
        if (!issues.empty()) {
            std::vector<std::string> diagnostics;
            for (const auto &issue : issues)
                diagnostics.push_back("错误：" + issue.diagnostic.ToString());
            throw CompilationError(std::move(diagnostics));
        }
    }

    const auto extension = target.extension();
    const config::TargetSpec spec = config::TargetSpec::FromCommandLine(
        line, &system, text::WideToUtf8(extension.wstring()));
    auto conditions = project.conditions;
    conditions.target = spec.toMacroTarget();
    validateAndroidTarget(system, line, spec, extension);

    if (line.WarningLimit()) {
        for (const auto &macro : eobjparse::sections::BuiltinCompileMacros())
            if (conditions.ShadowsBuiltin(macro))
                std::cerr << "警告：自定义宏 “" << macro.name << "” 与内置宏同名，沿用工程方案。请重命名自定义宏。\n";
    }

    EncodedProgram generated;
    if (spec.isAar()) {
        generated.androidLibrary = text::WideToUtf8(target.stem().wstring());
        constexpr std::string_view letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
        if (generated.androidLibrary.empty() || letters.find(generated.androidLibrary.front()) == letters.npos ||
            generated.androidLibrary.find_first_not_of(
                "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_") != std::string::npos)
            throw std::runtime_error("AAR 文件名将用作 Java 类名，请以英文字母开头，仅使用英文字母、数字和下划线。");
    }

    auto *sources = (project.sourceMap != nullptr || line.DebugBuild()) ? &generated.debugSources : nullptr;
    if (sources)
        for (const auto &handler : project.program.handlers)
            sources->handlers.try_emplace(handler.id);

    auto activeAttributes = project.extendedAttributes;
    eobjparse::sections::AuxInfo3 effectiveProtection = project.moduleProtection;
    if (!line.protectPassword.empty()) {
        effectiveProtection.present = true;
        effectiveProtection.password = line.protectPassword;
        if (!line.protectHint.empty())
            effectiveProtection.hint = line.protectHint;
    }

    fs::path companionEcPath;
    if (spec.isEpk()) {
        if (system.fileType != eobjparse::sections::FileType::Source)
            throw std::runtime_error("E-Package (.epk) compilation requires a source (.e) project");
        if (line.DebugBuild())
            throw std::runtime_error("E-Package (.epk) does not support source debugging");
        if (!sourceArchive)
            throw std::runtime_error("E-Package (.epk) compilation requires the source archive");
        companionEcPath = target;
        companionEcPath.replace_extension(L".ec");
        if (fs::exists(target))
            throw std::runtime_error("output already exists: " + text::WideToUtf8(target.wstring()));
        if (fs::exists(companionEcPath))
            throw std::runtime_error("companion .ec output already exists: " + text::WideToUtf8(companionEcPath.wstring()));
        // 易包在 Windows 按 PE DLL 编译、在 Linux 按 ELF 共享库 (.so) 编译，同时生成同名配套 .ec 声明模块。
        system.target = eobjparse::sections::CompileTarget::WindowsDll;
    }
    if (!spec.isEpk() && system.target == eobjparse::sections::CompileTarget::WindowsModule && line.debug) {
        if (system.fileType != eobjparse::sections::FileType::Source)
            throw std::runtime_error("module debug compilation requires a source (.e) project");
        if (line.staticLink || line.emitX64Ir || line.checkX64)
            throw std::runtime_error("Windows module debug run does not support --static");
        // 原版 e.exe 对易模块按 F5 时按 Windows 窗口程序子系统调试运行（保留 _临时子程序，支持 x86 与 x64）。
        system.target = eobjparse::sections::CompileTarget::WindowsForm;
    }
    if (!spec.isEpk() && !spec.isStaticLib() &&
        (system.target == eobjparse::sections::CompileTarget::WindowsModule ||
         system.target == eobjparse::sections::CompileTarget::LinuxModule)) {
        CompileModuleOutput(project, line, password, sourceArchive, source, target, extension,
                            system, spec, conditions, std::move(activeAttributes), effectiveProtection, sources);
        return;
    }

    const bool dllProject = system.target == eobjparse::sections::CompileTarget::WindowsDll;
    const bool universalApp = spec.isUniversal() && !spec.isEpk();
    validateNativeOutputTarget(system, line, spec, target, extension, dllProject, universalApp);

    auto llvmPath = target;
    llvmPath.replace_extension(L".ll");
    if (spec.isStatic() && fs::exists(llvmPath))
        throw std::runtime_error("LLVM output already exists: " + text::WideToUtf8(llvmPath.wstring()));

    auto model = project.program;
    auto resource = project.resource;
    auto names = project.names;
    auto initial = project.initialModules;
    auto packages = project.packages;
    const auto &user = project.user;
    const auto &modules = project.modules;
    RemoveHiddenAssemblies(model, modules, packages);
    FilterConditionalProject(model, resource, packages, names, conditions, &activeAttributes,
                             system.charset, spec.isUniversal(), sources, &modules, project.sourceMap);
    const bool packageForms = spec.isWindows() && !spec.isUniversal() && !spec.isStaticLib();
    ValidateProjectForms(resource, project.system.target);
    for (auto &h : model.handlers) {
        if (!line.DebugBuild() && (h.assembly >> 24) == 9 && h.name == "_临时子程序") {
            h.localCount = 0;
            h.localsRaw = {};
            h.localVariables.clear();
            h.code = {};
        }
    }

    const auto libDir = SupportLibraryDirectory(line);
    if (libDir.empty())
        throw std::runtime_error("找不到 ERT 核心运行时或离线元数据目录，请检查工具链 libs/ert/lib.meta.json（或指定 --toolchain）。");

    LibrarySession session;
    auto importState = LoadSessionAndMergeModules(
        session, model, resource, names, initial, packages, activeAttributes, modules,
        system, conditions, spec, project.system.target, line, source, libDir, password,
        sources, project.sourceMap);

    if (universalApp) {
        const auto entry = project::ResolveEntry(model, &system, &resource, line.options.entryPreference);
        if (entry) {
            session.loadStatementLibraries();
            prepareUniversalEvents(model, resource, entry->id, system.charset, session.bindings.info,
                                   &generated.usedTypes, sources);
        }
    }
    if (spec.isDynamic())
        session.verifyDynamicRuntimeAbi(spec, line.checkX64);
    if ((line.debug || !_wcsicmp(extension.c_str(), L".exe")) && dllProject)
        system.target = resource.forms.empty() ? eobjparse::sections::CompileTarget::WindowsConsole
                                               : eobjparse::sections::CompileTarget::WindowsForm;

    FrontendWarningTracker warningTracker{line.WarningLimit()};
    for (const auto &w : importState.mergeWarnings)
        warningTracker.emit(w);
    for (const auto &w : semantics::DeclarationWarnings(model, system.charset, conditions))
        warningTracker.emit(semantics::DeclarationWarningText(w) +
                            semantics::FormatDiagnosticLocationTag(w, sources, project.sourceMap));

    const auto epkHandlerPackages = CollectEpkHandlerPackages(model, packages, activeAttributes);
    edk::bytes companionEcBytes;
    if (spec.isEpk()) {
        const std::string packageName = text::WideToUtf8(target.stem().wstring());
        if (packageName.empty())
            throw std::runtime_error("E-Package output filename must have a non-empty stem");
        companionEcBytes = BuildPackageCompanionEcBytes(
            *sourceArchive, model, resource, packageName, effectiveProtection, system.charset, &activeAttributes);
    }

    RestorePendingStatementsIfNeeded(session, model, resource, system.charset,
                                     importState.importedHandlerModules, spec.toTargetAvailability(),
                                     sources, project.sourceMap,
                                     &importState.importedPublicHandlers, &importState.importedDecls);

    // 统一校验 0x12 扩展属性（须在 PrepareStaticLocals 迁移静态局部变量前执行，
    // 否则静态局部变量的 0x25xxxxxx/ownerId=handler.id 会因迁移到 globals 而跳过校验）
    std::vector<u32> autoTimerRoots;
    const auto libraryAttrSchemas = session.collectLibraryAttrSchemas(activeAttributes);
    const semantics::LibraryCommandLookup attrCmdLookup = [&](u16 slot, u32 id) {
        return session.findCommand(slot, id);
    };
    const semantics::LibraryTypeStateLookup attrTypeStateLookup = [&](u16 slot, u16 ordinal) {
        return session.findTypeState(slot, ordinal);
    };
    for (const auto &d : semantics::CheckExtendedAttributes(
             model, &activeAttributes, system.charset, libraryAttrSchemas, spec.isWindows(), &autoTimerRoots,
             &resource, attrCmdLookup, attrTypeStateLookup)) {
        if (d.severity == Severity::Warning) {
            warningTracker.emit(semantics::DeclarationWarningText(d) +
                                semantics::FormatDiagnosticLocationTag(d, sources, project.sourceMap));
        } else {
            generated.diagnostics.push_back("错误(" + d.code + "): " + d.message +
                                            semantics::FormatDiagnosticLocationTag(d, sources, project.sourceMap));
        }
    }
    if (spec.isAar() && !autoTimerRoots.empty())
        generated.diagnostics.push_back("AAR 没有应用宿主事件循环，不能使用 @定时执行。");

    auto prepared = Checked(program::PrepareStaticLocals(model));
    auto &program = prepared.program;
    NormalizeAndResolveEntry(program, system, resource, line, spec, dllProject);

    if (packageForms) session.ensureLoadedForForms(resource);
    const auto forms = packageForms ? BindForms(program, resource, project.sourceEventNames, session, system.charset)
                                    : std::vector<PackageSourceForm>{};
    const auto manifest = BuildManifestBytes(line, spec);

    IrPipelineContext irCtx{
        program,
        system,
        user,
        resource,
        names,
        initial,
        packages,
        conditions,
        activeAttributes,
        importState.importedHandlerModules,
        importState.importedPublicHandlers,
        epkHandlerPackages,
        libraryAttrSchemas,
        autoTimerRoots,
        forms,
        line,
        spec,
        source,
        libDir,
        project.sourceMap,
        sources,
        packageForms,
        session,
        warningTracker,
        generated,
    };
    RunFrontendChecksAndEmitLlvmIr(irCtx);
    if (line.checkX64) return;

    LinkPackageContext linkCtx{
        program,
        user,
        modules,
        forms,
        line,
        spec,
        source,
        target,
        llvmPath,
        companionEcPath,
        libDir,
        manifest,
        companionEcBytes,
        session,
        generated,
    };
    LinkAndPackageOutput(linkCtx);
}

}  // namespace easyc::codegen
