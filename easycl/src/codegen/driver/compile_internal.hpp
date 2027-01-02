#pragma once

// 编译驱动内部共享数据结构与跨编译单元声明。
// 仅限 easycl/src/codegen/driver/compile*.cpp 包含，不对外暴露。

#include "backend.hpp"
#include "driver/compile.hpp"
#include "driver/library_metadata.hpp"
#include "driver/saved_statement.hpp"
#include "easyc/config/command_line.hpp"
#include "easyc/config/target_spec.hpp"
#include "easyc/program/model.hpp"
#include "easyc/program/source_map.hpp"
#include "easyc/program/source_offsets.hpp"
#include "easyc/program/statement.hpp"
#include "easyc/project/model.hpp"
#include "easyc/project/module_merge.hpp"
#include "easyc/project/package_functions.hpp"
#include "easyc/project/support_library.hpp"
#include "easyc/project/target_availability.hpp"
#include "easyc/projection/input.hpp"
#include "easyc/util/text.hpp"
#include "eobjparse/archive/format.hpp"
#include "eobjparse/sections/aux_info3.hpp"
#include "eobjparse/sections/compile_conditions.hpp"
#include "eobjparse/sections/extended_attributes.hpp"
#include "eobjparse/sections/initial_modules.hpp"
#include "eobjparse/sections/module_record.hpp"
#include "eobjparse/sections/resource.hpp"
#include "eobjparse/sections/system_info.hpp"
#include "packaging/form_serializer.h"
#include <easy_libmeta/meta_abi_view.hpp>
#include <easy_libmeta/meta_model.hpp>
#include <edk/abi.hpp>
#include <edk/bytes.hpp>
#include <edk/platform.hpp>

#include <expected>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace easyc::codegen::compile_detail {

namespace fs = std::filesystem;

template <class T, class E>
T Checked(std::expected<T, E> result) {
    if (!result)
        throw std::runtime_error(result.error().ToString());
    return std::move(*result);
}

struct FrontendWarningTracker {
    size_t limit = 0;
    size_t shown = 0;
    size_t frontendTotal = 0;

    void emit(const std::string &text);
    void reportBackend(const std::vector<std::string> &backendWarnings) const;
};

// ---- compile_metadata.cpp: 支持库离线元数据视图加载、64 位架构覆盖与符号/平台查询 ----

struct LibrarySession {
    struct SlotSpec {
        program::LibraryDescriptor desc;
        program::LibraryRequirement req;
    };
    std::vector<SlotSpec> specs;
    fs::path sourcePath;
    fs::path libraryDir;
    fs::path toolchainRoot;
    std::vector<std::optional<easy_libmeta::LibraryMeta>> rawMetas;
    std::vector<easy_libmeta::MetaAbiView> views;
    std::vector<fs::path> fne32Paths;
    std::vector<fs::path> fne64Paths;
    std::vector<bool> loadedFromDiskMeta;
    std::vector<bool> extractedWithFne64;
    std::vector<edk::abi::lang> declaredLanguages;
    std::vector<std::unique_ptr<LibraryMetadata>> metadata;
    u32 win32Slot = 0;
    bool allowProjectLibraries = true;
    Libraries bindings;
    std::map<std::pair<u16, u32>, project::LibraryCommandInfo> commands;
    std::map<size_t, std::optional<edk::platform::TableSnapshot>> platformTables;
    bool statementLibrariesLoaded = false;
    std::vector<std::string> unavailable;

    fs::path libraryPath(size_t index) const;
    bool hasLibrarySource(size_t index) const;
    const edk::abi::lib_info *ensureLoaded(size_t index);
    void ensureLoadedForType(u32 type);
    void ensureLoadedForForms(const eobjparse::sections::ProgramResource &resource,
                              bool includeRawPayload = true);
    void ensureLoadedForModelTypes(const program::ProgramModel &model,
                                   const std::vector<u32> *handlerIds = nullptr);
    void ensureLoadedForArgument(const program::Argument &arg);
    void ensureLoadedForHandlerCode(const program::ProgramModel &model,
                                    const std::vector<u32> &handlerIds,
                                    text::Charset charset);
    void loadStatementLibraries();
    void restoreSavedStatements(program::ProgramModel &model,
                                const eobjparse::sections::ProgramResource &resource,
                                text::Charset charset,
                                const std::map<u32, std::string> &importedHandlers,
                                project::TargetAvailability target,
                                program::SourceIndex *sources = nullptr,
                                const program::SourceMap *sourceMap = nullptr,
                                const std::set<u32> *importedPublicHandlers = nullptr,
                                const ImportedDeclarationVisibility *importedDecls = nullptr);
    std::optional<project::LibraryCommandInfo> findCommand(u16 slot, u32 id);
    std::optional<project::LibraryConstantValue> findConstant(u16 slot, u16 ordinal);
    std::optional<u32> findTypeState(u16 slot, u16 ordinal);
    std::optional<i32> findEnumElement(u16 slot, u16 typeOrd, u32 elemOrd);
    std::vector<project::LibraryAttrSchema> collectLibraryAttrSchemas(
        const eobjparse::sections::ExtendedAttributes &attrs);
    std::optional<edk::platform::TableSnapshot> queryPlatformTable(size_t slot);
    void load(const program::ProgramModel &model, const fs::path &source, const fs::path &directory,
              const fs::path &tcRoot = {});
    void ensureRouteLibraryLoaded(const program::ProgramModel &model,
                                  const eobjparse::sections::ExtendedAttributes &activeAttributes);
    void verifyDynamicRuntimeAbi(const config::TargetSpec &spec, bool checkOnly = false) const;
};

struct X64MetadataProbeResult {
    std::vector<easy_libmeta::MetaAbiView> views64;
    std::vector<std::unique_ptr<LibraryMetadata>> patches;
    std::vector<const edk::abi::lib_info *> effectiveLibs;
    std::vector<bool> complete64;

    void requireComplete(size_t slot, const program::ProgramModel &program,
                         const config::TargetSpec &spec) const;
};

void CheckTargetPlatform(const projection::Input &input, text::Charset charset,
                         const config::TargetSpec &spec, LibrarySession &session,
                         const eobjparse::sections::PackageInfo &packages,
                         std::vector<std::string> &diagnostics,
                         const program::SourceIndex *sources = nullptr);

fs::path CurrentExecutableDirectory();
void PopulatePluginSearchDirs(projection::Input &input, const config::CommandLine &line,
                              const fs::path &source, const fs::path &libDir,
                              const fs::path &exeDir);
fs::path FindX64LibraryFile(const fs::path &libInstallRoot, const fs::path &fname);
X64MetadataProbeResult ProbeX64LibraryMetadata(const LibrarySession &session,
                                               const program::ProgramModel &program,
                                               const config::TargetSpec &spec,
                                               const fs::path &exeDir,
                                               const fs::path &tcRoot,
                                               const fs::path &libInstallRoot);

// ---- compile_modules.cpp: 模块合并、隐藏程序集清理、可见性投影与 .ec 编译 ----

struct MergedModulesResult {
    project::MergedProject merged;
    std::vector<eobjparse::sections::PackageInfo> modulePackages;
    std::vector<std::string> warnings;
};

struct ProjectModuleImportState {
    std::map<u32, std::string> importedHandlerModules;
    std::set<u32> importedPublicHandlers;
    ImportedDeclarationVisibility importedDecls;
    std::vector<std::string> mergeWarnings;
};

void ValidateProjectForms(const eobjparse::sections::ProgramResource &resource,
                          eobjparse::sections::CompileTarget originalTarget);

void FilterConditionalProject(program::ProgramModel &model,
                              eobjparse::sections::ProgramResource &resource,
                              eobjparse::sections::PackageInfo &packages,
                              eobjparse::sections::LostProgram &names,
                              const eobjparse::sections::CompileConditions &conditions,
                              eobjparse::sections::ExtendedAttributes *activeAttributes,
                              text::Charset charset, bool isUniversal,
                              program::SourceIndex *sources,
                              const eobjparse::sections::ModuleRecords *moduleRecords,
                              const program::SourceMap *sourceMap);

void FilterMergedModuleForms(project::MergedProject &merged,
                             eobjparse::sections::LostProgram &names,
                             const eobjparse::sections::CompileConditions &conditions,
                             const config::TargetSpec &spec,
                             eobjparse::sections::CompileTarget originalTarget,
                             text::Charset charset,
                             program::SourceIndex *sources,
                             const program::SourceMap *sourceMap);

bool IsHiddenAssembly(const program::Assembly &assembly);
void RemoveHiddenAssemblies(program::ProgramModel &model,
                            const eobjparse::sections::ModuleRecords &modules,
                            eobjparse::sections::PackageInfo &packages);

ImportedDeclarationVisibility CollectImportedDeclarationVisibility(const project::MergedProject &merged);

MergedModulesResult MergeReferencedModules(
    const program::ProgramModel &model,
    const eobjparse::sections::ProgramResource &resource,
    const eobjparse::sections::ModuleRecords &modules,
    eobjparse::sections::LostProgram &names,
    const fs::path &source,
    text::Charset charset,
    const std::string &password,
    const eobjparse::sections::ExtendedAttributes *hostAttributes = nullptr,
    const std::vector<std::pair<std::string, std::string>> &modulePasswords = {});

void PropagateImportedPackageFunctions(
    eobjparse::sections::PackageInfo &packages,
    const project::MergedProject &merged,
    const std::vector<eobjparse::sections::PackageInfo> &modulePackages);

std::map<u32, std::string> ImportedHandlerNames(const program::ProgramModel &model,
                                                const project::MergedProject *merged);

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
                         program::SourceIndex *sources);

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
    const program::SourceMap *sourceMap);

// ---- compile_ir_pipeline.cpp: 待编译语句、窗体绑定、前端校验与 LLVM IR 生成 ----

enum class PendingStatementState {
    None,
    PureCommentsOnly,
    HasCode,
};

PendingStatementState InspectPendingSavedStatements(const program::ProgramModel &model,
                                                    text::Charset charset);

void RestorePendingStatementsIfNeeded(
    LibrarySession &session,
    program::ProgramModel &model,
    const eobjparse::sections::ProgramResource &resource,
    text::Charset charset,
    const std::map<u32, std::string> &importedHandlers,
    project::TargetAvailability target,
    program::SourceIndex *sources = nullptr,
    const program::SourceMap *sourceMap = nullptr,
    const std::set<u32> *importedPublicHandlers = nullptr,
    const ImportedDeclarationVisibility *importedDecls = nullptr);

std::vector<PackageSourceForm> BindForms(program::ProgramModel &model,
                                         const eobjparse::sections::ProgramResource &resource,
                                         const edk::bytes &eventNames,
                                         const LibrarySession &session,
                                         text::Charset sourceCharset);

std::map<u32, std::string> CollectEpkHandlerPackages(
    const program::ProgramModel &model,
    const eobjparse::sections::PackageInfo &packages,
    const eobjparse::sections::ExtendedAttributes &activeAttributes);

struct IrPipelineContext {
    program::ProgramModel &program;
    const eobjparse::sections::SystemInfo &system;
    const eobjparse::sections::UserInfo &user;
    eobjparse::sections::ProgramResource &resource;
    const eobjparse::sections::LostProgram &names;
    const eobjparse::sections::InitialModules &initial;
    const eobjparse::sections::PackageInfo &packages;
    const eobjparse::sections::CompileConditions &conditions;
    const eobjparse::sections::ExtendedAttributes &activeAttributes;
    const std::map<u32, std::string> &importedHandlerModules;
    const std::set<u32> &importedPublicHandlers;
    const std::map<u32, std::string> &epkHandlerPackages;
    const std::vector<project::LibraryAttrSchema> &libraryAttrSchemas;
    const std::vector<u32> &autoTimerRoots;
    const std::vector<PackageSourceForm> &forms;
    const config::CommandLine &line;
    const config::TargetSpec &spec;
    const fs::path &source;
    const fs::path &libDir;
    const program::SourceMap *sourceMap = nullptr;
    program::SourceIndex *sources = nullptr;
    bool packageForms = false;
    LibrarySession &session;
    FrontendWarningTracker &warningTracker;
    EncodedProgram &generated;
};

void NormalizeAndResolveEntry(program::ProgramModel &program,
                              const eobjparse::sections::SystemInfo &system,
                              const eobjparse::sections::ProgramResource &resource,
                              const config::CommandLine &line,
                              const config::TargetSpec &spec,
                              bool dllProject);

void RunFrontendChecksAndEmitLlvmIr(IrPipelineContext &ctx);

// ---- compile_link_package.cpp: 资源/清单、依赖部署与动态/静态链接打包 ----

edk::bytes ReadBinaryFile(const fs::path &path);
edk::bytes LoadPackagingAsset(int id);
void StageDependency(const fs::path &file, const fs::path &dest, bool preferHardLink = false);
edk::bytes BuildManifestBytes(const config::CommandLine &line, const config::TargetSpec &spec);
edk::bytes BuildIconBytes(const config::CommandLine &line, const program::ProgramModel &program);

struct LinkPackageContext {
    const program::ProgramModel &program;
    const eobjparse::sections::UserInfo &user;
    const eobjparse::sections::ModuleRecords &modules;
    const std::vector<PackageSourceForm> &forms;
    const config::CommandLine &line;
    const config::TargetSpec &spec;
    const fs::path &source;
    const fs::path &target;
    const fs::path &llvmPath;
    const fs::path &companionEcPath;
    const fs::path &libDir;
    const edk::bytes &manifest;
    const edk::bytes &companionEcBytes;
    LibrarySession &session;
    const EncodedProgram &generated;
};

void LinkAndPackageOutput(const LinkPackageContext &ctx);

}  // namespace easyc::codegen::compile_detail
