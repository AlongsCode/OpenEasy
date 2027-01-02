#include "driver/compile_internal.hpp"
#include "driver/restore_statements.hpp"
#include "easyc/program/decode.hpp"
#include "easyc/program/statement.hpp"
#include "easyc/project/core_identity.hpp"
#include "easyc/rt/offline_meta_loader.hpp"
#include "easyc/rt/support_library_host.hpp"
#include "easyc/semantics/checker.hpp"
#include "easyc/util/library_text.hpp"
#include "edk/dynamic_runtime_abi.h"
#include <edk/attributes.hpp>
#include <edk/ert_compat.hpp>
#include <edk/lib_package.hpp>
#include <edk/runtime_identity.hpp>

#if defined(_WIN32)
#include <windows.h>
#endif

#include <algorithm>
#include <cstring>
#include <format>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace easyc::codegen {

namespace fs = std::filesystem;

fs::path SupportLibraryDirectory(const config::CommandLine &line) {
    if (line.toolchain.empty()) return text::Utf8ToWide(rt::FindSupportLibraryDirectory());
    return edk::pkg::resolve_preferred_lib_dir(fs::absolute(text::Utf8ToWide(line.toolchain)), "win32");
}

namespace compile_detail {
namespace {

bool HasArchOverrideEntry(const easy_libmeta::LibraryMeta &meta, std::string_view arch) {
    if (meta.arch_overrides.empty())
        return false;
    auto eqCi = [](std::string_view a, std::string_view b) {
        return edk::pkg::iequals_ascii(a, b);
    };
    for (const auto &[k, _] : meta.arch_overrides) {
        if (eqCi(k, arch) || eqCi(k, "x64"))
            return true;
    }
    return false;
}

easy_libmeta::MetaAbiViewOptions CompilerViewOptions() {
    easy_libmeta::MetaAbiViewOptions opts;
    opts.force_utf8_language = true;
    opts.enable_notify_bridge = true;
    opts.synthesize_interface_stub = true;
    return opts;
}

}  // namespace

void FrontendWarningTracker::emit(const std::string &text) {
    ++frontendTotal;
    if (shown < limit) {
        std::cerr << text << '\n';
        ++shown;
    }
}

void FrontendWarningTracker::reportBackend(const std::vector<std::string> &backendWarnings) const {
    const auto backendShown = std::min(limit - shown, backendWarnings.size());
    for (size_t i = 0; i < backendShown; ++i)
        std::cerr << backendWarnings[i] << '\n';
    if (shown + backendShown < frontendTotal + backendWarnings.size())
        std::cerr << "共 " << frontendTotal + backendWarnings.size()
                  << " 条警告，已显示 " << shown + backendShown << " 条。\n";
}

fs::path LibrarySession::libraryPath(size_t index) const {
    const auto &desc = specs[index].desc;
    fs::path name = text::Utf8ToWide(desc.file);
    if (name.empty() || name != name.filename())
        throw std::runtime_error("invalid support library name");
    if (auto found = edk::pkg::find_fne_in_root(libraryDir, desc.file, "win32"); !found.empty())
        return found;
    if (index > 0 && allowProjectLibraries) {
        const fs::path projectDir = sourcePath.parent_path();
        if (auto found = edk::pkg::find_fne_in_root(projectDir, desc.file, "win32"); !found.empty())
            return found;
        if (auto found = edk::pkg::find_fne_in_root(projectDir / L"libs", desc.file, "win32"); !found.empty())
            return found;
    }
    if (!name.has_extension())
        name += L".fne";
    return libraryDir / name;
}

bool LibrarySession::hasLibrarySource(size_t index) const {
    if (index >= specs.size())
        return false;
    rt::OfflineMetaResolveOptions opts;
    opts.libraryDir = libraryDir;
    opts.toolchainRoot = toolchainRoot;
    opts.projectDir = sourcePath.parent_path();
    opts.allowProjectLibraries = (index > 0 && allowProjectLibraries);
    opts.fileName = specs[index].desc.file;
    opts.expectedGuid = specs[index].desc.guid;
    return rt::HasLibraryMetadataOrBinary(opts);
}

const edk::abi::lib_info *LibrarySession::ensureLoaded(size_t index) {
    if (index >= specs.size())
        return nullptr;
    if (bindings.info[index] != nullptr)
        return bindings.info[index];
    const auto &desc = specs[index].desc;
    const auto &q = specs[index].req;

    rt::OfflineMetaResolveOptions opts;
    opts.libraryDir = libraryDir;
    opts.toolchainRoot = toolchainRoot;
    opts.projectDir = sourcePath.parent_path();
    opts.allowProjectLibraries = (index > 0 && allowProjectLibraries);
    opts.fileName = desc.file;
    opts.expectedGuid = desc.guid;

    rt::OfflineMetaLoadResult loaded;
    if (!rt::LoadOfflineLibraryMeta(opts, loaded)) {
        throw std::runtime_error(
            std::string(index ? "无法加载支持库元数据 " : "无法加载 ERT 核心运行时元数据 ") +
            desc.file + "：" + loaded.error);
    }

    auto view = easy_libmeta::MetaAbiView::from_library_meta(loaded.meta, {}, CompilerViewOptions());
    const edk::abi::lib_info *info = view.data();
    if (!info || !edk::abi::is_supported_lib_format_ver(info->m_dwLibFormatVer) ||
        !info->m_szGuid || !info->m_szName) {
        throw std::runtime_error("invalid library metadata: " + desc.file);
    }
    if (index == 0) {
        if (auto error = project::CheckCoreIdentity(desc, info->m_szGuid,
                                                    info->m_nMajorVersion, info->m_nMinorVersion);
            !error.empty()) {
            throw std::runtime_error(error);
        }
    } else {
        if (!eobjparse::library_identity::same(desc.file, desc.guid, desc.file, info->m_szGuid))
            throw std::runtime_error("支持库 GUID 与工程不符：" + desc.file);
        if (!edk::runtime::ert_compatible_extension(info->m_szGuid, info->m_nMajorVersion, info->m_nMinorVersion,
                                                    info->m_nRqSysKrnlLibMajorVer, info->m_nRqSysKrnlLibMinorVer) &&
            (info->m_nRqSysKrnlLibMajorVer > 1 ||
             (info->m_nRqSysKrnlLibMajorVer == 1 &&
              bindings.info[0] != nullptr &&
              info->m_nRqSysKrnlLibMinorVer > bindings.info[0]->m_nMinorVersion))) {
            throw std::runtime_error("支持库要求其他版本的核心库，请使用适配 ERT 的版本：" + desc.file);
        }
    }
    if (!text::IsSupportedLibraryLanguage(view.declared_language()))
        throw std::runtime_error("unsupported support library language: " + desc.file);
    if (info->m_nCmdCount < static_cast<int>(q.commands) ||
        info->m_nDataTypeCount < static_cast<int>(q.types) ||
        info->m_nLibConstCount < static_cast<int>(q.constants)) {
        throw std::runtime_error("insufficient library capacity: " + desc.file);
    }

    const std::string stem = !loaded.fne32Path.empty()
        ? text::WideToUtf8(loaded.fne32Path.stem().wstring())
        : (!view.file_stem().empty()
               ? std::string(view.file_stem())
               : edk::pkg::strip_lib_extension(desc.file));
    fs::path logicalFile = !loaded.fne32Path.empty()
        ? loaded.fne32Path
        : (libraryDir / text::Utf8ToWide(stem + ".fne"));

    if (index && win32Slot) {
        metadata[index] = LibraryMetadata::forWin32(*info, win32Slot);
        if (metadata[index]) info = &metadata[index]->info;
    }

    declaredLanguages[index] = view.declared_language();
    fne32Paths[index] = std::move(loaded.fne32Path);
    fne64Paths[index] = std::move(loaded.fne64Path);
    loadedFromDiskMeta[index] = loaded.fromDiskMeta;
    extractedWithFne64[index] = loaded.extractedViaProbe && !fne64Paths[index].empty();
    rawMetas[index] = std::move(loaded.meta);
    views[index] = std::move(view);
    bindings.info[index] = info;
    bindings.files[index] = std::move(logicalFile);

    std::string registered = stem + "\r" +
                             info->m_szGuid + "\r" + std::to_string(info->m_nMajorVersion) + "\r" +
                             std::to_string(info->m_nMinorVersion) + "\r" +
                             text::DecodeLibraryText(info->m_szName, info->m_nLanguage);
    if (edk::abi::HasFlag(info->m_dwState, edk::abi::LibState::HasSuperTemplate) &&
        info->m_szzSuperTemplateInfo && *info->m_szzSuperTemplateInfo) {
        registered += "\r" + text::DecodeLibraryText(info->m_szzSuperTemplateInfo, info->m_nLanguage);
    }
    bindings.descriptors[index] = std::move(registered);
    return info;
}

void LibrarySession::ensureLoadedForType(u32 type) {
    if ((type & edk::abi::kDataTypeSystemMask) != 0)
        return;
    const u32 lib = (type & ~0x20000000u) >> 16;
    const u32 idx = type & 0xffffu;
    if (lib && lib <= specs.size() && idx)
        (void)ensureLoaded(lib - 1);
}

void LibrarySession::ensureLoadedForForms(const eobjparse::sections::ProgramResource &resource,
                                          bool includeRawPayload) {
    for (const auto &f : resource.forms) {
        for (const auto &u : f.units) {
            ensureLoadedForType(u.dataType);
            if (includeRawPayload && u.rawPayload.size() >= 4) {
                u32 rawType = 0;
                std::memcpy(&rawType, u.rawPayload.data(), 4);
                ensureLoadedForType(rawType);
            }
        }
    }
}

void LibrarySession::ensureLoadedForModelTypes(const program::ProgramModel &model,
                                               const std::vector<u32> *handlerIds) {
    for (const auto &v : model.globals)
        ensureLoadedForType(v.type);
    for (const auto &a : model.assemblies)
        for (const auto &v : a.variableList)
            ensureLoadedForType(v.type);
    for (const auto &dt : model.dataTypes)
        for (const auto &m : dt.memberList)
            ensureLoadedForType(m.type);
    if (handlerIds) {
        for (const u32 id : *handlerIds) {
            if (const auto *h = model.FindHandler(id)) {
                ensureLoadedForType(h->resultType);
                for (const auto &v : h->argumentVariables) ensureLoadedForType(v.type);
                for (const auto &v : h->localVariables) ensureLoadedForType(v.type);
            }
        }
    } else {
        for (const auto &h : model.handlers) {
            ensureLoadedForType(h.resultType);
            for (const auto &v : h.argumentVariables) ensureLoadedForType(v.type);
            for (const auto &v : h.localVariables) ensureLoadedForType(v.type);
        }
    }
}

void LibrarySession::ensureLoadedForArgument(const program::Argument &arg) {
    using eobjparse::program::Token;
    using eobjparse::program::TokenByte;
    if (arg.token == TokenByte(Token::SdkTypeElement))
        ensureLoadedForType(arg.owner);
    else if (arg.token == TokenByte(Token::LibraryConstant)) {
        const u32 slot1 = arg.id & 0xffffu;
        if (slot1 && slot1 <= specs.size())
            (void)ensureLoaded(slot1 - 1);
    } else if (arg.kind == program::Argument::Kind::Member)
        ensureLoadedForType(arg.owner);
    else if (arg.kind == program::Argument::Kind::Call && arg.library < specs.size())
        (void)ensureLoaded(arg.library);
    for (const auto &child : arg.args) ensureLoadedForArgument(child);
    for (const auto &child : arg.accessors) ensureLoadedForArgument(child);
    for (const auto &child : arg.receiver) ensureLoadedForArgument(child);
}

void LibrarySession::ensureLoadedForHandlerCode(const program::ProgramModel &model,
                                                const std::vector<u32> &handlerIds,
                                                text::Charset charset) {
    for (const u32 id : handlerIds) {
        const auto *h = model.FindHandler(id);
        if (!h) continue;
        auto rows = program::DecodeHandlerForEmission(*h, charset, model.FindHandlerIdMap(h->id));
        if (!rows) continue;
        for (const auto &row : *rows) {
            if (row.hasCall && row.library < specs.size())
                (void)ensureLoaded(row.library);
            ensureLoadedForArgument(row.receiver);
            for (const auto &arg : row.arguments)
                ensureLoadedForArgument(arg);
        }
    }
}

void LibrarySession::loadStatementLibraries() {
    if (statementLibrariesLoaded) return;
    statementLibrariesLoaded = true;
    // 已禁用的声明可能是某个库唯一的使用者。名称查找保留原槽号，缺失的库由实际引用报错。
    for (size_t i = 1; i < specs.size(); ++i) {
        if (!hasLibrarySource(i)) {
            unavailable.push_back("缺少支持库：" + specs[i].desc.file);
            continue;
        }
        try {
            (void)ensureLoaded(i);
        } catch (const std::runtime_error &error) {
            unavailable.push_back(error.what());
        }
    }
}

void LibrarySession::restoreSavedStatements(program::ProgramModel &model,
                                            const eobjparse::sections::ProgramResource &resource,
                                            text::Charset charset,
                                            const std::map<u32, std::string> &importedHandlers,
                                            project::TargetAvailability target,
                                            program::SourceIndex *sources,
                                            const program::SourceMap *sourceMap,
                                            const std::set<u32> *importedPublicHandlers,
                                            const ImportedDeclarationVisibility *importedDecls) {
    loadStatementLibraries();
    try {
        RestoreSavedStatements(model, resource, bindings.info, charset, importedHandlers, target, sources, sourceMap,
                               importedPublicHandlers, importedDecls);
    } catch (CompilationError &error) {
        error.diagnostics.insert(error.diagnostics.end(), unavailable.begin(), unavailable.end());
        throw;
    }
}

std::optional<project::LibraryCommandInfo> LibrarySession::findCommand(u16 slot, u32 id) {
    const auto key = std::pair{slot, id};
    if (auto found = commands.find(key); found != commands.end())
        return found->second;
    const auto *sdkPtr = ensureLoaded(slot);
    if (!sdkPtr)
        return std::nullopt;
    const auto &sdk = *sdkPtr;
    if (!sdk.m_pBeginCmdInfo || sdk.m_nCmdCount < 0 || id >= static_cast<u32>(sdk.m_nCmdCount))
        return std::nullopt;
    const auto &cmd = sdk.m_pBeginCmdInfo[id];
    if (slot == 0 && cmd.m_wReserved == 0 && !edk::abi::HasFlag(cmd.m_wState, edk::abi::CommandState::Error) &&
        (!cmd.m_szName || !*cmd.m_szName || std::strcmp(cmd.m_szName, "_retired") == 0))
        return std::nullopt;
    if (cmd.m_nArgCount < 0 || (cmd.m_nArgCount && !cmd.m_pBeginArgInfo))
        return std::nullopt;
    project::LibraryCommandInfo info;
    info.category = cmd.m_shtCategory;
    info.state = edk::abi::Raw(cmd.m_wState);
    info.returnType = cmd.m_dtRetValType;
    info.reserved = cmd.m_wReserved;
    info.argumentCount = cmd.m_nArgCount;
    info.bindsMemberEvent = project::BindsMemberEvent(cmd);
    if (cmd.m_szName)
        info.name = text::DecodeLibraryText(cmd.m_szName, sdk.m_nLanguage);
    for (int i = 0; i < cmd.m_nArgCount; ++i) {
        const auto &arg = cmd.m_pBeginArgInfo[i];
        info.arguments.push_back({static_cast<u32>(arg.m_dtType), edk::abi::Raw(arg.m_dwState),
                                  arg.m_szName ? text::DecodeLibraryText(arg.m_szName, sdk.m_nLanguage) : std::string{}});
    }
    return commands.emplace(key, std::move(info)).first->second;
}

std::optional<project::LibraryConstantValue> LibrarySession::findConstant(u16 slot, u16 ordinal) {
    if (!ordinal)
        return std::nullopt;
    const auto *sdkPtr = ensureLoaded(slot);
    if (!sdkPtr)
        return std::nullopt;
    const auto &sdk = *sdkPtr;
    if (!sdk.m_pLibConst || ordinal > sdk.m_nLibConstCount)
        return std::nullopt;
    const auto &constant = sdk.m_pLibConst[ordinal - 1];
    switch (constant.m_shtType) {
    case edk::abi::ConstType::Num:  return constant.m_dbValue;
    case edk::abi::ConstType::Bool: return static_cast<int>(constant.m_dbValue) != 0;
    case edk::abi::ConstType::Text: return text::DecodeLibraryText(constant.m_szText ? constant.m_szText : "", sdk.m_nLanguage);
    default:                        return std::nullopt;
    }
}

std::optional<u32> LibrarySession::findTypeState(u16 slot, u16 ordinal) {
    if (ordinal == 0u) return std::nullopt;
    const auto *sdkPtr = ensureLoaded(slot);
    if (!sdkPtr || !sdkPtr->m_pDataType || sdkPtr->m_nDataTypeCount <= 0 ||
        ordinal > static_cast<u16>(sdkPtr->m_nDataTypeCount))
        return std::nullopt;
    return edk::abi::Raw(sdkPtr->m_pDataType[ordinal - 1u].m_dwState);
}

std::optional<i32> LibrarySession::findEnumElement(u16 slot, u16 typeOrd, u32 elemOrd) {
    const auto *info = ensureLoaded(slot);
    if (!info || !info->m_pDataType || typeOrd == 0u || static_cast<int>(typeOrd) > info->m_nDataTypeCount)
        return std::nullopt;
    const auto &dt = info->m_pDataType[typeOrd - 1u];
    if (!dt.m_pElementBegin || elemOrd == 0u || static_cast<int>(elemOrd) > dt.m_nElementCount)
        return std::nullopt;
    return static_cast<i32>(dt.m_pElementBegin[elemOrd - 1u].m_nDefault);
}

std::vector<project::LibraryAttrSchema> LibrarySession::collectLibraryAttrSchemas(
    const eobjparse::sections::ExtendedAttributes &attrs) {
    std::vector<project::LibraryAttrSchema> out;
    if (attrs.entries.empty())
        return out;
    const bool needsLibSchemas = std::ranges::any_of(attrs.entries, [](const auto &ea) {
        return edk::attrs::find_builtin_attr_schema(ea.name) == nullptr;
    });
    if (!needsLibSchemas)
        return out;
    for (size_t i = 0; i < specs.size(); ++i) {
        if (!bindings.info[i] && hasLibrarySource(i)) {
            try {
                (void)ensureLoaded(i);
            } catch (const std::exception &) {
                continue;
            }
        }
        if (i >= views.size() || !views[i].valid())
            continue;
        for (const auto &it : views[i].attr_schemas()) {
            out.push_back(project::LibraryAttrSchema{
                it.name,
                it.alias,
                it.default_value,
                it.enum_options,
                it.target_mask,
                it.value_kind,
                it.flags,
                it.hook_cmd_slot,
                it.hook_flags,
                static_cast<u32>(i),
            });
        }
    }
    return out;
}

std::optional<edk::platform::TableSnapshot> LibrarySession::queryPlatformTable(size_t slot) {
    auto [it, inserted] = platformTables.try_emplace(slot);
    if (!inserted)
        return it->second;
    if (!ensureLoaded(slot) || slot >= views.size() || !views[slot].valid())
        return std::nullopt;
    it->second = views[slot].platform_snapshot();
    return it->second;
}

// 仅初始化槽位表并常驻载入核心库（0 号槽）离线元数据视图；其余支持库按需懒加载。
void LibrarySession::load(const program::ProgramModel &model, const fs::path &source,
                          const fs::path &directory, const fs::path &tcRoot) {
    if (!model.libraryRequirementsValid || model.libraries.size() != model.libraryRequirements.size())
        throw std::runtime_error("invalid support library requirements");
    specs.clear();
    rawMetas.clear();
    views.clear();
    fne32Paths.clear();
    fne64Paths.clear();
    loadedFromDiskMeta.clear();
    extractedWithFne64.clear();
    declaredLanguages.clear();
    metadata.clear();
    bindings.info.clear();
    bindings.files.clear();
    bindings.descriptors.clear();
    commands.clear();
    platformTables.clear();
    unavailable.clear();
    statementLibrariesLoaded = false;
    sourcePath = source;
    libraryDir = directory;
    toolchainRoot = tcRoot;
    const size_t n = model.libraries.size();
    if (auto error = project::RuntimeError(model); !error.empty())
        throw std::runtime_error(error);
    specs.reserve(n);
    for (size_t i = 0; i < n; ++i)
        specs.push_back({model.libraries[i], model.libraryRequirements[i]});
    rawMetas.resize(n);
    views.resize(n);
    fne32Paths.resize(n);
    fne64Paths.resize(n);
    loadedFromDiskMeta.assign(n, false);
    extractedWithFne64.assign(n, false);
    declaredLanguages.assign(n, edk::abi::lang{});
    metadata.resize(n);
    win32Slot = Win32Slot(model);
    bindings.info.assign(n, nullptr);
    bindings.files.resize(n);
    bindings.descriptors.resize(n);
    if (n > 0)
        (void)ensureLoaded(0);
}

// 若工程包含声明式路由扩展属性（@GET/@POST/@PUT/@DELETE/@PATCH/@请求路由），
// 按需载入互联网支持库 internet v3.0 以提供 _路由运行(92) 桥接符号。
void LibrarySession::ensureRouteLibraryLoaded(const program::ProgramModel &model,
                                              const eobjparse::sections::ExtendedAttributes &activeAttributes) {
    bool hasRouteAttr = false;
    for (const auto &ea : activeAttributes.entries) {
        if (ea.name == "GET" || ea.name == "get" || ea.name == "POST" || ea.name == "post" ||
            ea.name == "PUT" || ea.name == "put" || ea.name == "DELETE" || ea.name == "delete" ||
            ea.name == "PATCH" || ea.name == "patch" || ea.name == "请求路由" || ea.name == "Route" ||
            ea.name == "中间件" || ea.name == "Middleware") {
            hasRouteAttr = true;
            break;
        }
    }
    if (!hasRouteAttr) return;
    for (size_t i = 0; i < model.libraries.size(); ++i) {
        const auto &lib = model.libraries[i];
        const bool guidMatch = edk::pkg::iequals_ascii(lib.guid, "707ca37322474f6ca841f0e224f4b620");
        const bool fileMatch = edk::pkg::iequals_ascii(lib.file, "internet") ||
                               edk::pkg::iequals_ascii(lib.file, "internet.fne");
        if (guidMatch || fileMatch) {
            (void)ensureLoaded(i);
            break;
        }
    }
}

void LibrarySession::verifyDynamicRuntimeAbi(const config::TargetSpec &spec, bool checkOnly) const {
    if (bindings.files.empty())
        throw std::runtime_error("缺少 ERT 核心库声明，无法执行标准链接动态编译。");
    fs::path ertPath;
    if (spec.is64Bit()) {
        ertPath = !fne64Paths.empty() ? fne64Paths.front() : fs::path{};
        if (ertPath.empty()) {
            const fs::path installRoot = !toolchainRoot.empty()
                ? toolchainRoot
                : edk::pkg::install_root_from_lib_dir(libraryDir);
            ertPath = FindX64LibraryFile(installRoot, bindings.files.front().filename());
        }
    } else {
        ertPath = !fne32Paths.empty() ? fne32Paths.front() : fs::path{};
    }
    std::error_code ec;
    if (ertPath.empty() || !fs::is_regular_file(ertPath, ec)) {
        if (checkOnly)
            return;
        throw std::runtime_error(spec.is64Bit()
            ? "缺少 64 位 ERT 动态核心库（libs/ert/native/win64/ert.fne），无法执行动态链接。"
            : "缺少 32 位 ERT 动态核心库（libs/ert/native/win32/ert.fne），无法执行动态链接。");
    }
    std::string peErr;
    if (!rt::PeExportsSymbol(ertPath, EASY_DYNAMIC_API_EXPORT_NAME, spec.is64Bit(), &peErr)) {
        throw std::runtime_error("所选核心库不支持 easycl 标准链接动态运行，请更新对应核心库。");
    }
}

void CheckTargetPlatform(const projection::Input &input, text::Charset charset,
                         const config::TargetSpec &spec, LibrarySession &session,
                         const eobjparse::sections::PackageInfo &packages,
                         std::vector<std::string> &diagnostics,
                         const program::SourceIndex *sources) {
    const auto findLibMeta = [&](u16 slot) -> std::optional<semantics::LibraryMetadataSummary> {
        const auto *sdk = session.ensureLoaded(slot);
        if (!sdk)
            return std::nullopt;
        semantics::LibraryMetadataSummary summary;
        summary.state = edk::abi::Raw(sdk->m_dwState);
        if (sdk->m_szName)
            summary.name = text::DecodeLibraryText(sdk->m_szName, sdk->m_nLanguage);
        summary.platformTable = session.queryPlatformTable(slot);
        return summary;
    };
    const auto findLibTypeMeta = [&](u16 slot, u16 ordinal) -> std::optional<semantics::LibraryTypeMetadataSummary> {
        const auto *sdk = session.ensureLoaded(slot);
        if (!sdk || !sdk->m_pDataType || sdk->m_nDataTypeCount <= 0 ||
            ordinal == 0 || ordinal > static_cast<u32>(sdk->m_nDataTypeCount))
            return std::nullopt;
        const auto &dt = sdk->m_pDataType[ordinal - 1];
        semantics::LibraryTypeMetadataSummary summary;
        summary.state = edk::abi::Raw(dt.m_dwState);
        if (dt.m_szName)
            summary.name = text::DecodeLibraryText(dt.m_szName, sdk->m_nLanguage);
        return summary;
    };
    for (const auto &pd : semantics::CheckTargetPlatformSupport(
             input, charset, spec.toExtOs(),
             findLibMeta, findLibTypeMeta, nullptr, &packages)) {
        if (pd.diagnostic.severity != Severity::Error)
            continue;
        if (pd.hasStatementOffset) {
            diagnostics.push_back(std::format(
                "错误({}): {} {}",
                pd.diagnostic.code, pd.diagnostic.message,
                program::FormatStatementLocation(pd.handlerId, pd.statementOffset, sources, input.sourceMap)));
        } else {
            diagnostics.push_back(std::format(
                "错误({}): {}{}",
                pd.diagnostic.code, pd.diagnostic.message,
                semantics::FormatDiagnosticLocationTag(pd.diagnostic, sources, input.sourceMap)));
        }
    }
}

fs::path CurrentExecutableDirectory() {
#if defined(_WIN32)
    wchar_t buf[MAX_PATH]{};
    const DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return n ? fs::path(buf, buf + n).parent_path() : fs::path{};
#else
    std::error_code ec;
    const fs::path self = fs::read_symlink("/proc/self/exe", ec);
    return (!ec && !self.empty()) ? self.parent_path() : fs::path{};
#endif
}

void PopulatePluginSearchDirs(projection::Input &input, const config::CommandLine &line,
                              const fs::path &source, const fs::path &libDir,
                              const fs::path &exeDir) {
    const fs::path tcRoot = line.toolchain.empty() ? fs::path{} : fs::path(text::Utf8ToWide(line.toolchain));
    const fs::path libInstallRoot = edk::pkg::install_root_from_lib_dir(libDir);
    auto addPluginDir = [&](const fs::path &dir) {
        if (dir.empty()) return;
        input.pluginSearchDirs.push_back(text::WideToUtf8(dir.wstring()));
    };
    for (const auto &dir : line.pluginDirs)
        addPluginDir(fs::absolute(text::Utf8ToWide(dir)));
    const fs::path projectDir = source.parent_path();
    if (!projectDir.empty())
        addPluginDir(projectDir / L"plugins");
    if (!tcRoot.empty())
        addPluginDir(tcRoot / L"plugins");
    if (!libInstallRoot.empty())
        addPluginDir(libInstallRoot / L"plugins");
    if (!exeDir.empty()) {
        addPluginDir(exeDir / L"plugins");
        addPluginDir(exeDir.parent_path() / L"plugins");
    }
#if defined(_WIN32)
    wchar_t envBuf[4096]{};
    const DWORD envLen = GetEnvironmentVariableW(L"EASY_PLUGIN_DIR", envBuf, static_cast<DWORD>(std::size(envBuf)));
    if (envLen > 0 && envLen < std::size(envBuf))
        addPluginDir(fs::path(envBuf, envBuf + envLen));
#endif
    if (!projectDir.empty())
        addPluginDir(projectDir);
}

fs::path FindX64LibraryFile(const fs::path &libInstallRoot, const fs::path &fname) {
    const fs::path candidate =
        edk::pkg::find_fne_in_root(libInstallRoot, text::WideToUtf8(fname.wstring()), "win64");
    std::error_code ec;
    if (candidate.empty() || !fs::is_regular_file(candidate, ec)) return {};
    std::ifstream file(candidate, std::ios::binary);
    unsigned char dos[64]{};
    file.read(reinterpret_cast<char *>(dos), sizeof(dos));
    if (!file || dos[0] != 'M' || dos[1] != 'Z')
        throw std::runtime_error("动态支持库不是有效的 Windows x64 DLL：" + text::WideToUtf8(candidate.wstring()));
    u32 lfanew = 0;
    std::memcpy(&lfanew, dos + 0x3C, sizeof(lfanew));
    unsigned char nt[24]{};
    if (lfanew >= sizeof(dos)) {
        file.seekg(lfanew);
        file.read(reinterpret_cast<char *>(nt), sizeof(nt));
    }
    u16 machine = 0;
    u16 chars = 0;
    std::memcpy(&machine, nt + 4, sizeof(machine));
    std::memcpy(&chars, nt + 22, sizeof(chars));
    constexpr u16 kMachineAmd64 = 0x8664u;
    constexpr u16 kImageFileDll = 0x2000u;
    if (!file || std::memcmp(nt, "PE\0\0", 4) != 0 || machine != kMachineAmd64 || !(chars & kImageFileDll))
        throw std::runtime_error("动态支持库不是 Windows x64 DLL：" + text::WideToUtf8(candidate.wstring()));
    return candidate;
}

void X64MetadataProbeResult::requireComplete(size_t slot, const program::ProgramModel &program,
                                             const config::TargetSpec &spec) const {
    if (spec.is64Bit() && !complete64.at(slot))
        throw std::runtime_error("无法验证 64 位支持库元数据：" + program.libraries.at(slot).file +
                                 "。请运行 easy_pkg sync-meta 生成含 64 位 arch_overrides 的 lib.meta.json，或检查 libs/<name>/native/win64/ 与 sdkprobe64.exe。");
}

X64MetadataProbeResult ProbeX64LibraryMetadata(const LibrarySession &session,
                                               const program::ProgramModel &program,
                                               const config::TargetSpec &spec,
                                               const fs::path &exeDir,
                                               const fs::path &tcRoot,
                                               const fs::path &libInstallRoot) {
    (void)exeDir;
    X64MetadataProbeResult result;
    result.effectiveLibs = session.bindings.info;
    result.complete64.assign(result.effectiveLibs.size(), false);
    if (!spec.is64Bit())
        return result;

    const std::string_view targetArch =
        (spec.arch == config::TargetArch::Arm64) ? std::string_view("arm64") : std::string_view("x64");
    const size_t n = session.bindings.info.size();
    result.views64.resize(n);
    result.patches.resize(n);

    std::string legacyProbeInput;
    std::vector<size_t> fallbackDiskSlots;
    const fs::path probe64 = rt::FindSdkProbe64Exe(tcRoot, libInstallRoot);

    for (size_t i = 0; i < n; ++i) {
        if (!session.bindings.info[i] || i >= session.rawMetas.size() || !session.rawMetas[i])
            continue;
        const auto &meta = *session.rawMetas[i];
        const bool hasOverrides = HasArchOverrideEntry(meta, targetArch);
        const bool extracted64 = (i < session.extractedWithFne64.size() && session.extractedWithFne64[i]);
        const fs::path x64File = (i < session.fne64Paths.size() && !session.fne64Paths[i].empty())
            ? session.fne64Paths[i]
            : (!session.bindings.files[i].empty()
                   ? FindX64LibraryFile(libInstallRoot, session.bindings.files[i].filename())
                   : fs::path{});

        // 优先直接使用离线 lib.meta.json 的 arch_overrides 投影 64 位 MetaAbiView（零子进程）。
        if (hasOverrides || extracted64 || x64File.empty()) {
            result.views64[i] = easy_libmeta::MetaAbiView::from_library_meta(meta, targetArch, CompilerViewOptions());
            const edk::abi::lib_info *info64 = result.views64[i].data();
            if (i && session.win32Slot && info64) {
                result.patches[i] = LibraryMetadata::forWin32(*info64, session.win32Slot);
                if (result.patches[i]) info64 = &result.patches[i]->info;
            }
            if (info64) {
                result.effectiveLibs[i] = info64;
                result.complete64[i] = true;
            }
            continue;
        }

        // 若磁盘旧版 lib.meta.json 尚未包含 arch_overrides 且存在 win64 .fne，
        // 在有 sdkprobe64.exe 时经外部子进程补齐 64 位类型/命令差异。
        if (!probe64.empty()) {
            legacyProbeInput += std::to_string(i);
            legacyProbeInput.push_back('\t');
            legacyProbeInput += text::WideToUtf8(x64File.wstring());
            legacyProbeInput.push_back('\n');
        }
        if (i < session.loadedFromDiskMeta.size() && session.loadedFromDiskMeta[i]) {
            fallbackDiskSlots.push_back(i);
        }
    }

#if defined(_WIN32)
    if (!legacyProbeInput.empty() && !probe64.empty()) {
        SECURITY_ATTRIBUTES sa{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
        HANDLE inR = nullptr, inW = nullptr, outR = nullptr, outW = nullptr;
        if (CreatePipe(&inR, &inW, &sa, 0) && CreatePipe(&outR, &outW, &sa, 0)) {
            SetHandleInformation(inW, HANDLE_FLAG_INHERIT, 0);
            SetHandleInformation(outR, HANDLE_FLAG_INHERIT, 0);
            STARTUPINFOW si{};
            si.cb = sizeof(si);
            si.dwFlags = STARTF_USESTDHANDLES;
            si.hStdInput = inR;
            si.hStdOutput = outW;
            si.hStdError = outW;
            PROCESS_INFORMATION pi{};
            std::wstring cmdLine = L"\"" + probe64.wstring() + L"\"";
            BOOL launched = CreateProcessW(probe64.c_str(), cmdLine.data(), nullptr, nullptr, TRUE,
                                           CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
            CloseHandle(inR);
            CloseHandle(outW);
            if (launched) {
                size_t off = 0;
                while (off < legacyProbeInput.size()) {
                    DWORD wr = 0;
                    if (!WriteFile(inW, legacyProbeInput.data() + off,
                                   static_cast<DWORD>(legacyProbeInput.size() - off), &wr, nullptr) || !wr)
                        break;
                    off += wr;
                }
                CloseHandle(inW);
                inW = nullptr;
                std::string outText;
                char chunk[4096];
                DWORD rd = 0;
                while (ReadFile(outR, chunk, sizeof(chunk), &rd, nullptr) && rd > 0)
                    outText.append(chunk, rd);
                WaitForSingleObject(pi.hProcess, 15000);
                DWORD exitCode = 1;
                GetExitCodeProcess(pi.hProcess, &exitCode);
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
                if (exitCode == 0 && !outText.empty()) {
                    auto ensurePatch = [&](size_t slot) -> LibraryMetadata * {
                        if (slot >= session.bindings.info.size() || !session.bindings.info[slot]) return nullptr;
                        if (!result.patches[slot]) {
                            result.patches[slot] = std::make_unique<LibraryMetadata>(*session.bindings.info[slot]);
                        }
                        return result.patches[slot].get();
                    };
                    std::istringstream iss(outText);
                    std::string row;
                    while (std::getline(iss, row)) {
                        if (!row.empty() && row.back() == '\r') row.pop_back();
                        if (row.size() < 2) continue;
                        std::istringstream ls(row);
                        char kind = 0;
                        size_t slot = 0, idx = 0;
                        if (!(ls >> kind >> slot >> idx)) continue;
                        auto *patch = ensurePatch(slot);
                        if (!patch) continue;
                        if (kind == 'L') {
                            int minor = 0;
                            std::string guid;
                            const auto &info = patch->info;
                            const auto &file = program.libraries[slot].file;
                            if ((ls >> minor >> guid) && idx == static_cast<size_t>(info.m_nMajorVersion) &&
                                minor == info.m_nMinorVersion &&
                                eobjparse::library_identity::same(file, info.m_szGuid, file, guid)) {
                                result.effectiveLibs[slot] = &info;
                                result.complete64[slot] = true;
                            }
                        } else if (kind == 'T') {
                            size_t ec = 0;
                            if (!(ls >> ec) || idx >= patch->types.size()) continue;
                            auto &dt = patch->types[idx];
                            if (!dt.m_pElementBegin || dt.m_nElementCount <= 0) continue;
                            auto &elems = patch->elements[idx];
                            if (elems.empty()) {
                                elems.assign(dt.m_pElementBegin, dt.m_pElementBegin + dt.m_nElementCount);
                                dt.m_pElementBegin = elems.data();
                            }
                            const size_t limit = std::min(ec, elems.size());
                            for (size_t ei = 0; ei < limit; ++ei) {
                                u32 val = 0;
                                if (ls >> std::hex >> val) elems[ei].m_dtType = val;
                            }
                        } else if (kind == 'C') {
                            u32 retDt = 0;
                            size_t ac = 0;
                            if (!(ls >> std::hex >> retDt >> std::dec >> ac) || idx >= patch->cmds.size()) continue;
                            auto &cmd = patch->cmds[idx];
                            auto relocate = [&](u32 val) {
                                return edk::runtime::relocate_window_type(patch->info.m_szGuid, val,
                                                                          session.win32Slot);
                            };
                            cmd.m_dtRetValType = relocate(retDt);
                            if (!cmd.m_pBeginArgInfo || cmd.m_nArgCount <= 0) continue;
                            auto &cargs = patch->editableArgs(idx);
                            const size_t limit = std::min(ac, cargs.size());
                            for (size_t ai = 0; ai < limit; ++ai) {
                                u32 val = 0;
                                if (ls >> std::hex >> val) cargs[ai].m_dtType = relocate(val);
                            }
                        }
                    }
                }
            }
            if (inW) CloseHandle(inW);
            CloseHandle(outR);
        } else {
            if (inR) CloseHandle(inR);
            if (inW) CloseHandle(inW);
            if (outR) CloseHandle(outR);
            if (outW) CloseHandle(outW);
        }
    }
#endif

    // 若外部 sdkprobe64.exe 不可用但已具备磁盘 lib.meta.json（32/64 签名一致时无需 arch_overrides），
    // 直接沿用离线元数据视图。
    for (const size_t slot : fallbackDiskSlots) {
        if (result.complete64[slot] || !session.rawMetas[slot])
            continue;
        result.views64[slot] = easy_libmeta::MetaAbiView::from_library_meta(
            *session.rawMetas[slot], targetArch, CompilerViewOptions());
        const edk::abi::lib_info *info64 = result.views64[slot].data();
        if (slot && session.win32Slot && info64) {
            result.patches[slot] = LibraryMetadata::forWin32(*info64, session.win32Slot);
            if (result.patches[slot]) info64 = &result.patches[slot]->info;
        }
        if (info64) {
            result.effectiveLibs[slot] = info64;
            result.complete64[slot] = true;
        }
    }

    return result;
}

}  // namespace compile_detail
}  // namespace easyc::codegen
