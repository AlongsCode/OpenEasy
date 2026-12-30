#include "driver/compile.hpp"
#include "driver/event_binding.hpp"
#include "driver/library_metadata.hpp"
#include "driver/module_compile.hpp"
#include "driver/static_link.hpp"
#include "backend.hpp"
#include "llvm/saved_references.hpp"
#include "easyc/projection/input.hpp"
#include "easyc/util/library_text.hpp"
#include "easyc/project/package_functions.hpp"
#include "easyc/project/compile_conditions.hpp"
#include "easyc/project/core_identity.hpp"
#include <edk/attributes.hpp>
#include <edk/platform.hpp>
#include <edk/ert_compat.hpp>
#include <edk/lib_package.hpp>
#include "eobjparse/archive/loader.hpp"
#include "eobjparse/project.hpp"
#include "eobjparse/sections/program.hpp"
#include "easyc/program/remap.hpp"
#include "easyc/program/calls.hpp"
#include "easyc/program/statement.hpp"
#include "easyc/program/static_locals.hpp"
#include "easyc/util/reader.hpp"
#include "edk/dynamic_runtime_abi.h"
#include "easyc/rt/support_library_host.hpp"
#include "edk/source_debug.hpp"
#include "easyc/semantics/checker.hpp"
#include "easyc/project/entry.hpp"
#include "easyc/project/reachability.hpp"
#include "easyc/project/events.hpp"
#include "eobjparse/sections/module_record.hpp"
#include "driver/module_projection.hpp"
#include "driver/restore_statements.hpp"
#include "driver/universal_events.hpp"
#include "eobjparse/universal_controls.hpp"
#include "edk/runtime_identity.hpp"
#include "packaging/pe_resources.hpp"
#include "packaging/form_serializer.h"
#include "resource_ids.h"
#include <windows.h>
#include <mbctype.h>
#include <objbase.h>
#include <fstream>
#include <format>
#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include "easyc/config/target_spec.hpp"

namespace easyc::codegen {
namespace {
namespace fs = std::filesystem;
using namespace easyc;
using text::Utf8ToGbk;
using text::Utf8ToWide;

template <class T, class E> T checked(std::expected<T, E> result) {
    if (!result)
        throw std::runtime_error(result.error().ToString());
    return std::move(*result);
}

edk::bytes readFile(const fs::path &path) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    auto size = f.tellg();
    if (size <= 0 || size > UINT32_MAX)
        throw std::runtime_error("cannot read " + text::WideToUtf8(path.wstring()));
    edk::bytes bytes(static_cast<size_t>(size));
    f.seekg(0);
    if (!f.read(reinterpret_cast<char *>(bytes.mutable_data()), size))
        throw std::runtime_error("file read failed");
    return bytes;
}
edk::bytes asset(int id) {
    auto res = FindResourceW(nullptr, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10));
    const auto *data = res ? static_cast<const u8 *>(LockResource(LoadResource(nullptr, res))) : nullptr;
    if (!data)
        throw std::runtime_error("missing packaging resource");
    return {data, data + SizeofResource(nullptr, res)};
}

struct ModuleCloser {
    void operator()(HINSTANCE__ *module) const {
        // 不在 CLI 退出/异常展开时卸载已加载的 .fne：部分闭源第三方库（如 e2ee.fne）在 DllMain
        // 注册了 VEH/回调但未在 DLL_PROCESS_DETACH 注销，FreeLibrary 后再抛 C++ 异常会触发 0xC0000005。
        (void)module;
    }
};
struct LibrarySession {
    struct SlotSpec {
        program::LibraryDescriptor desc;
        program::LibraryRequirement req;
    };
    std::vector<SlotSpec> specs;
    fs::path sourcePath;
    fs::path libraryDir;
    std::vector<std::unique_ptr<HINSTANCE__, ModuleCloser>> handles;
    std::vector<std::unique_ptr<LibraryMetadata>> metadata;
    u32 win32Slot = 0;
    bool allowProjectLibraries = true;
    Libraries bindings;
    std::map<std::pair<u16, u32>, project::LibraryCommandInfo> commands;
    std::map<size_t, std::optional<edk::platform::TableSnapshot>> platformTables;

    fs::path libraryPath(size_t index) const {
        const auto &desc = specs[index].desc;
        fs::path name = Utf8ToWide(desc.file);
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

    const edk::abi::lib_info *ensureLoaded(size_t index) {
        if (index >= specs.size())
            return nullptr;
        if (bindings.info[index] != nullptr)
            return bindings.info[index];
        const auto &desc = specs[index].desc;
        const auto &q = specs[index].req;
        auto path = libraryPath(index);
        const auto name = path.filename();
        handles[index].reset(LoadLibraryExW(fs::absolute(path).c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH));
        if (!handles[index])
            throw std::runtime_error(std::string(index ? "无法加载支持库 " : "无法加载 ERT 核心运行时 ") +
                                     text::WideToUtf8(path.wstring()));
        auto get = reinterpret_cast<edk::abi::pfn_get_lib_info_t>(
            GetProcAddress(handles[index].get(), edk::abi::kFuncNameGetLibInfo));
        auto *info = get ? get() : nullptr;
        if (!info || !edk::abi::is_supported_lib_format_ver(info->m_dwLibFormatVer) || !info->m_szGuid || !info->m_szName)
            throw std::runtime_error("invalid library metadata: " + desc.file);
        if (index == 0) {
            if (auto error = project::CheckCoreIdentity(desc, info->m_szGuid,
                                                       info->m_nMajorVersion, info->m_nMinorVersion); !error.empty())
                throw std::runtime_error(error);
        } else {
            if (!eobjparse::library_identity::same(desc.file, desc.guid, desc.file, info->m_szGuid))
                throw std::runtime_error("支持库 GUID 与工程不符：" + desc.file);
            if (!edk::runtime::ert_compatible_extension(info->m_szGuid, info->m_nMajorVersion, info->m_nMinorVersion,
                                                  info->m_nRqSysKrnlLibMajorVer, info->m_nRqSysKrnlLibMinorVer) &&
                (info->m_nRqSysKrnlLibMajorVer > 1 ||
                (info->m_nRqSysKrnlLibMajorVer == 1 &&
                 info->m_nRqSysKrnlLibMinorVer > bindings.info[0]->m_nMinorVersion)))
                throw std::runtime_error("支持库要求其他版本的核心库，请使用适配 ERT 的版本：" + desc.file);
        }
        if (!text::IsSupportedLibraryLanguage(info->m_nLanguage))
            throw std::runtime_error("unsupported support library language: " + desc.file);
        if (info->m_nCmdCount < static_cast<int>(q.commands) ||
            info->m_nDataTypeCount < static_cast<int>(q.types) ||
            info->m_nLibConstCount < static_cast<int>(q.constants))
            throw std::runtime_error("insufficient library capacity: " + desc.file);
        if (index && win32Slot) {
            metadata[index] = LibraryMetadata::forWin32(*info, win32Slot);
            if (metadata[index]) info = &metadata[index]->info;
        }
        bindings.info[index] = info;
        bindings.files[index] = std::move(path);
        // 归档中的库文件名已经是模型的 UTF-8 文本，库显示名由 DLL 自身的语言字段决定。
        std::string registered = text::WideToUtf8(name.stem().wstring()) + "\r" +
                                 info->m_szGuid + "\r" + std::to_string(info->m_nMajorVersion) + "\r" +
                                 std::to_string(info->m_nMinorVersion) + "\r" +
                                 text::DecodeLibraryText(info->m_szName, info->m_nLanguage);
        if (edk::abi::HasFlag(info->m_dwState, edk::abi::LibState::HasSuperTemplate) &&
            info->m_szzSuperTemplateInfo && *info->m_szzSuperTemplateInfo)
            registered += "\r" + text::DecodeLibraryText(info->m_szzSuperTemplateInfo, info->m_nLanguage);
        bindings.descriptors[index] = std::move(registered);
        return info;
    }

    void ensureLoadedForType(u32 type) {
        if ((type & edk::abi::kDataTypeSystemMask) != 0)
            return;
        const u32 lib = (type & ~0x20000000u) >> 16;
        const u32 idx = type & 0xffffu;
        if (lib && lib <= specs.size() && idx)
            (void)ensureLoaded(lib - 1);
    }

    void ensureLoadedForForms(const eobjparse::sections::ProgramResource &resource,
                              bool includeRawPayload = true) {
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

    void ensureLoadedForModelTypes(const program::ProgramModel &model, const std::vector<u32> *handlerIds = nullptr) {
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

    void ensureLoadedForArgument(const program::Argument &arg) {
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

    void ensureLoadedForHandlerCode(const program::ProgramModel &model,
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

    bool statementLibrariesLoaded = false;
    std::vector<std::string> unavailable;
    void loadStatementLibraries() {
        if (statementLibrariesLoaded) return;
        statementLibrariesLoaded = true;
        // 已禁用的声明可能是某个库唯一的使用者。名称查找保留原槽号，缺失的库由实际引用报错。
        for (size_t i = 1; i < specs.size(); ++i) {
            if (!fs::is_regular_file(libraryPath(i))) {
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

    void restoreSavedStatements(program::ProgramModel &model, const eobjparse::sections::ProgramResource &resource,
                                text::Charset charset, const std::map<u32, std::string> &importedHandlers,
                                project::TargetAvailability target, program::SourceIndex* sources = nullptr,
                                const program::SourceMap* sourceMap = nullptr,
                                const std::set<u32>* importedPublicHandlers = nullptr,
                                const ImportedDeclarationVisibility* importedDecls = nullptr) {
        loadStatementLibraries();
        try {
            RestoreSavedStatements(model, resource, bindings.info, charset, importedHandlers, target, sources, sourceMap,
                                   importedPublicHandlers, importedDecls);
        } catch (CompilationError &error) {
            error.diagnostics.insert(error.diagnostics.end(), unavailable.begin(), unavailable.end());
            throw;
        }
    }

    std::optional<project::LibraryCommandInfo> findCommand(u16 slot, u32 id) {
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

    std::optional<project::LibraryConstantValue> findConstant(u16 slot, u16 ordinal) {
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

    std::vector<project::LibraryAttrSchema> collectLibraryAttrSchemas(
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
            const edk::abi::lib_info *sdk = bindings.info[i];
            if (!sdk && fs::is_regular_file(libraryPath(i))) {
                try {
                    sdk = ensureLoaded(i);
                } catch (const std::exception &) {
                    sdk = nullptr;
                }
            }
            if (!sdk || !sdk->m_pfnNotify)
                continue;
            const auto ret = sdk->m_pfnNotify(edk::abi::NotifyLib::NasGetAttrSchema, 0, 0);
            const auto rawAddr = static_cast<uintptr_t>(ret);
            if (ret == 0 || ret == -1 || rawAddr < 0x10000u ||
                rawAddr > (std::numeric_limits<uintptr_t>::max() - 0x10000u))
                continue;
            auto isReadableRange = [](const void *ptr, std::size_t bytes) -> bool {
                if (!ptr || bytes == 0)
                    return false;
                MEMORY_BASIC_INFORMATION mbi{};
                if (VirtualQuery(ptr, &mbi, sizeof(mbi)) != sizeof(mbi))
                    return false;
                if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) != 0)
                    return false;
                constexpr DWORD kReadMask = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                                            PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
                if ((mbi.Protect & kReadMask) == 0)
                    return false;
                const auto base = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
                const auto addr = reinterpret_cast<uintptr_t>(ptr);
                return addr >= base && (base + mbi.RegionSize - addr) >= bytes;
            };
            const auto *tbl = reinterpret_cast<const edk::attrs::attr_schema_table *>(rawAddr);
            if (!isReadableRange(tbl, edk::attrs::kAttrSchemaTableV1Size))
                continue;
            if (tbl->abi_version != edk::attrs::kAttrSchemaAbiVersionV1 &&
                !isReadableRange(tbl, sizeof(edk::attrs::attr_schema_table)))
                continue;
            if (!edk::attrs::is_valid_attr_schema_table(tbl, 1024u) ||
                !tbl->items || tbl->count == 0 ||
                !isReadableRange(tbl->items,
                                 static_cast<std::size_t>(tbl->count) * edk::attrs::attr_schema_item_stride(*tbl)))
                continue;
            for (std::uint32_t j = 0; j < tbl->count; ++j) {
                const auto it = edk::attrs::read_attr_schema_item_at(*tbl, j);
                out.push_back(project::LibraryAttrSchema{
                    it.name_utf8 ? it.name_utf8 : "",
                    it.alias_utf8 ? it.alias_utf8 : "",
                    it.default_value_utf8 ? it.default_value_utf8 : "",
                    it.enum_options_utf8 ? it.enum_options_utf8 : "",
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

    static bool isReadableMemory(const void *ptr, std::size_t bytes) {
        if (!ptr || bytes == 0)
            return false;
        MEMORY_BASIC_INFORMATION mbi{};
        if (VirtualQuery(ptr, &mbi, sizeof(mbi)) != sizeof(mbi))
            return false;
        if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) != 0)
            return false;
        constexpr DWORD kReadMask = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                                    PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
        if ((mbi.Protect & kReadMask) == 0)
            return false;
        const auto base = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
        const auto addr = reinterpret_cast<uintptr_t>(ptr);
        return addr >= base && (base + mbi.RegionSize - addr) >= bytes;
    }

    std::optional<edk::platform::TableSnapshot> queryPlatformTable(size_t slot) {
        auto [it, inserted] = platformTables.try_emplace(slot);
        if (!inserted)
            return it->second;
        const edk::abi::lib_info *sdk = ensureLoaded(slot);
        if (!sdk || !sdk->m_pfnNotify)
            return std::nullopt;
        const auto ret = sdk->m_pfnNotify(edk::abi::NotifyLib::NasGetPlatformTable, 0, 0);
        const auto rawAddr = static_cast<uintptr_t>(ret);
        if (ret == 0 || ret == edk::abi::Raw(edk::abi::NotifyResult::Err) || rawAddr < 0x10000u ||
            rawAddr > (std::numeric_limits<uintptr_t>::max() - 0x10000u))
            return std::nullopt;
        const auto *tbl = reinterpret_cast<const edk::platform::platform_support_table *>(rawAddr);
        if (!isReadableMemory(tbl, sizeof(edk::platform::platform_support_table)) ||
            !edk::platform::is_valid_table(tbl))
            return std::nullopt;
        if (tbl->override_count > 0u &&
            !isReadableMemory(tbl->overrides,
                              static_cast<std::size_t>(tbl->override_count) *
                                  sizeof(edk::platform::platform_override)))
            return std::nullopt;
        it->second = edk::platform::TableSnapshot::from_abi_table(*tbl);
        return it->second;
    }

    // 仅初始化槽位表并常驻载入核心库（0 号槽）；其余支持库按需懒加载，
    // 未在代码/窗体/类型中引用的支持库在编译期不触发 LoadLibrary / DllMain。
    void load(const program::ProgramModel &model, const fs::path &source, const fs::path &directory) {
        if (!model.libraryRequirementsValid || model.libraries.size() != model.libraryRequirements.size())
            throw std::runtime_error("invalid support library requirements");
        specs.clear();
        metadata.clear();
        handles.clear();
        bindings.info.clear();
        bindings.files.clear();
        bindings.descriptors.clear();
        commands.clear();
        platformTables.clear();
        sourcePath = source;
        libraryDir = directory;
        const size_t n = model.libraries.size();
        if (auto error = project::RuntimeError(model); !error.empty())
            throw std::runtime_error(error);
        specs.reserve(n);
        for (size_t i = 0; i < n; ++i)
            specs.push_back({model.libraries[i], model.libraryRequirements[i]});
        handles.resize(n);
        metadata.resize(n);
        win32Slot = Win32Slot(model);
        bindings.info.assign(n, nullptr);
        bindings.files.resize(n);
        bindings.descriptors.resize(n);
        if (n > 0)
            (void)ensureLoaded(0);
    }
};

enum class PendingStatementState {
    None,
    PureCommentsOnly,
    HasCode,
};

PendingStatementState inspectPendingSavedStatements(const program::ProgramModel &model,
                                                    text::Charset charset) {
    PendingStatementState state = PendingStatementState::None;
    for (const auto &handler : model.handlers) {
        const edk::bytes::view original(handler.code.statements);
        if (original.empty()) continue;

        auto classifyRow = [&](size_t at) -> PendingStatementState {
            if (at >= original.size() || original.size() - at < 19 ||
                !eobjparse::program::IsStatementTag(original[at]))
                return PendingStatementState::None;
            const u16 lib = ReadU16At(original, at + 5);
            const u16 flags = ReadU16At(original, at + 7);
            if (!eobjparse::program::IsPendingStatementFlags(flags) ||
                eobjparse::program::IsMaskedStatement(flags) ||
                eobjparse::program::IsFoldedBlockHeader(original[at], lib, flags))
                return PendingStatementState::None;
            const u32 sourceBytes = ReadU32At(original, at + 9);
            if (!sourceBytes)
                return PendingStatementState::None;
            if (sourceBytes > original.size() - at - 19)
                return PendingStatementState::HasCode;
            const size_t comment = at + 13 + sourceBytes;
            const u32 commentBytes = ReadU32At(original, comment);
            if (commentBytes > original.size() - comment - 6)
                return PendingStatementState::HasCode;
            const size_t tokens = comment + 4 + commentBytes;
            if (original[tokens] != eobjparse::program::TokenByte(eobjparse::program::Token::NoCallTarget) ||
                original[tokens + 1] != eobjparse::program::TokenByte(eobjparse::program::Token::ArgumentsEnd))
                return PendingStatementState::None;
            std::string_view source(reinterpret_cast<const char *>(original.data() + at + 13), sourceBytes);
            if (source.ends_with('\0')) source.remove_suffix(1);
            if (original[at] == eobjparse::program::TokenByte(eobjparse::program::Token::CallStatement) &&
                eobjparse::program::IsPureCommentText(text::DecodeToUtf8(source, charset)))
                return PendingStatementState::PureCommentsOnly;
            return PendingStatementState::HasCode;
        };

        auto walkRange = [&](auto &&self, size_t begin, size_t end, u32 depth) -> void {
            if (depth > 64u || state == PendingStatementState::HasCode)
                return;
            for (size_t at = begin; at < end;) {
                const size_t span = program::EncodedRecordSize(original, at);
                if (!span || span > end - at) {
                    if (classifyRow(at) == PendingStatementState::HasCode)
                        state = PendingStatementState::HasCode;
                    break;
                }
                if (span >= 19) {
                    const u8 tag = original[at];
                    const u16 lib = ReadU16At(original, at + 5);
                    const u16 flags = ReadU16At(original, at + 7);
                    if (eobjparse::program::IsFoldedBlockHeader(tag, lib, flags)) {
                        const u32 payloadLen = ReadU32At(original, at + 1);
                        const size_t payloadBegin = at + span;
                        if (payloadLen > end - payloadBegin)
                            break;
                        const size_t payloadEnd = payloadBegin + payloadLen;
                        if (!eobjparse::program::IsMaskedStatement(flags)) {
                            self(self, payloadBegin, payloadEnd, depth + 1u);
                            if (state == PendingStatementState::HasCode)
                                return;
                        }
                        at = payloadEnd;
                        continue;
                    }
                }
                const auto rowState = classifyRow(at);
                if (rowState == PendingStatementState::HasCode) {
                    state = PendingStatementState::HasCode;
                    return;
                }
                if (rowState == PendingStatementState::PureCommentsOnly)
                    state = PendingStatementState::PureCommentsOnly;
                at += span;
            }
        };

        walkRange(walkRange, 0, original.size(), 0u);
        if (state == PendingStatementState::HasCode)
            return state;
    }
    return state;
}

bool hasPendingSavedStatements(const program::ProgramModel &model, text::Charset charset) {
    return inspectPendingSavedStatements(model, charset) == PendingStatementState::HasCode;
}

using PfnWin32ConvertDesignProperties = HGLOBAL(__cdecl *)(int32_t, edk::abi::byte_t *, int32_t *, int32_t);

edk::bytes convertLegacyFormUnitToUtf8(const edk::bytes &rawPayload,
                                       text::Charset sourceCharset,
                                       u32 win32Slot,
                                       const edk::abi::lib_info *win32Info,
                                       PfnWin32ConvertDesignProperties win32Convert) {
    if (sourceCharset == text::Charset::Utf8 || rawPayload.size() < edk::form::kCommonHeaderSize)
        return rawPayload;
    edk::form::UnitRecordSpans spans{};
    if (!edk::form::ParseUnitRecordSpans(rawPayload.data(), rawPayload.size(), spans))
        return rawPayload;

    auto decodeText = [&](size_t off, size_t len) -> std::string {
        if (len == 0) return {};
        return text::DecodeToUtf8(
            std::string_view(reinterpret_cast<const char *>(rawPayload.data() + off), len),
            sourceCharset);
    };
    const std::string nameUtf8 = decodeText(spans.nameOffset, spans.nameLength);
    const std::string remarkUtf8 = decodeText(spans.remarkOffset, spans.remarkLength);
    const std::string tagUtf8 = decodeText(spans.tagOffset, spans.tagLength);

    edk::bytes propsUtf8;
    const u8 *propsPtr = rawPayload.data() + spans.propertiesOffset;
    size_t propsLen = spans.propertiesLength;
    const bool legacyGbk =
        sourceCharset == text::Charset::Gbk || sourceCharset == text::Charset::Unknown;
    if (legacyGbk && win32Slot != 0 && win32Info && win32Convert &&
        propsLen > 0 && propsLen <= static_cast<size_t>(INT32_MAX)) {
        const u32 rawType = ReadU32At(rawPayload, 0u);
        const u32 libSlot = rawType >> 16;
        const u32 typeOrd = rawType & 0xFFFFu;
        if (libSlot == win32Slot + 1u && typeOrd >= 1u &&
            static_cast<int>(typeOrd - 1u) < win32Info->m_nDataTypeCount) {
            const auto &dt = win32Info->m_pDataType[typeOrd - 1u];
            if (edk::abi::GetInterface<edk::abi::pfn_lang_cnv_t>(&dt, edk::abi::InterfaceId::LangCnv)) {
                edk::bytes scratch(propsPtr, propsLen);
                int32_t len = static_cast<int32_t>(scratch.size());
                if (HGLOBAL hg = win32Convert(static_cast<int32_t>(typeOrd - 1u), scratch.mutable_data(), &len, 0)) {
                    const SIZE_T gsz = GlobalSize(hg);
                    if (void *p = GlobalLock(hg)) {
                        if (len > 0 && static_cast<SIZE_T>(len) <= gsz) {
                            propsUtf8.assign(p, static_cast<size_t>(len));
                            propsPtr = propsUtf8.data();
                            propsLen = propsUtf8.size();
                        }
                        GlobalUnlock(hg);
                    }
                    GlobalFree(hg);
                }
            }
        }
    }

    edk::bytes out;
    auto appendRaw = [&](const void *p, size_t n) {
        if (!n) return;
        const size_t at = out.size();
        out.resize(at + n);
        std::memcpy(out.mutable_data() + at, p, n);
    };
    auto appendZStr = [&](const std::string &s) {
        appendRaw(s.data(), s.size());
        out.push_back(0);
    };
    appendRaw(rawPayload.data(), spans.nameOffset);
    appendZStr(nameUtf8);
    appendZStr(remarkUtf8);
    appendRaw(rawPayload.data() + spans.bodyOffset, spans.tagOffset - spans.bodyOffset);
    appendZStr(tagUtf8);
    appendRaw(rawPayload.data() + spans.afterTagOffset, spans.propertiesOffset - spans.afterTagOffset);
    appendRaw(propsPtr, propsLen);
    return out;
}

std::vector<PackageSourceForm> bindForms(program::ProgramModel &model,
                                         const eobjparse::sections::ProgramResource &resource,
                                         const edk::bytes &eventNames,
                                         const LibrarySession &session,
                                         text::Charset sourceCharset) {
    const auto &libraries = session.bindings;
    const auto win32Slot = Win32Slot(model);
    const edk::abi::lib_info *win32Info =
        (win32Slot != 0 && win32Slot < libraries.info.size()) ? libraries.info[win32Slot] : nullptr;
    PfnWin32ConvertDesignProperties win32Convert = nullptr;
    if ((sourceCharset == text::Charset::Gbk || sourceCharset == text::Charset::Unknown) &&
        win32Slot != 0 && win32Slot < session.handles.size() && session.handles[win32Slot]) {
        win32Convert = reinterpret_cast<PfnWin32ConvertDesignProperties>(
            GetProcAddress(session.handles[win32Slot].get(), "win32_ConvertDesignProperties"));
    }

    std::vector<PackageSourceForm> forms;
    for (const auto &f : resource.forms) {
        PackageSourceForm form{f.id, f.pointerSlot, f.record, f.name.c_str(), {}};
        std::unordered_map<u32, PackageFormUnit> units;
        for (const auto &unit : f.units) {
            edk::bytes payload = sourceCharset == text::Charset::Utf8
                ? unit.rawPayload
                : convertLegacyFormUnitToUtf8(unit.rawPayload, sourceCharset, win32Slot, win32Info, win32Convert);
            units.emplace(unit.id, PackageFormUnit{unit.id, unit.name.c_str(), std::move(payload)});
        }
        for (const auto &menu : f.menus) {
            edk::bytes payload = menu.rawPayload;
            if (menu.complete) {
                // ERT/Win32 运行时统一按 UTF-8 读取菜单项标题与属性；旧 GBK 工程的 menu.rawPayload 仍存原始 GBK 字节，
                // 打包前同步重定位后的类型与点击事件句柄并按 UTF-8 重编码，避免菜单栏乱码和 .标题 比对失败。
                auto utf8Menu = menu;
                if (menu.rawPayload.size() >= 4u) {
                    const u32 rawType = ReadU32At(menu.rawPayload, 0u);
                    if (rawType) utf8Menu.dataType = rawType;
                    const auto handlerPos = PackageFormSpecialHandlerAt(menu.rawPayload);
                    if (handlerPos + 4u <= menu.rawPayload.size())
                        utf8Menu.clickEventHandler = ReadU32At(menu.rawPayload, handlerPos);
                }
                payload = eobjparse::sections::WriteFormMenu(utf8Menu, text::Charset::Utf8, false);
            }
            units.emplace(menu.id, PackageFormUnit{menu.id, menu.name.c_str(), std::move(payload)});
        }
        size_t count = f.units.size() + f.menus.size();
        if (count > f.rawUnitTable.size() / 8 || count != units.size())
            throw std::runtime_error("invalid form unit table");
        for (size_t i = 0; i < count; ++i) {
            u32 id;
            std::memcpy(&id, f.rawUnitTable.data() + 4 * i, 4);
            form.units.push_back(std::move(units.at(id)));
        }
        forms.push_back(std::move(form));
    }
    if (forms.empty())
        return forms;
    std::vector<PackageFormTypeEvents> types;
    for (u32 lib = 0; lib < libraries.info.size(); ++lib) {
        const auto *info = libraries.info[lib];
        if (!info || !info->m_pDataType)
            continue;
        for (int t = 0; t < info->m_nDataTypeCount; ++t) {
            const auto &type = info->m_pDataType[t];
            PackageFormTypeEvents row{
                ((lib + 1) << 16) | u32(t + 1),
                !edk::abi::HasFlag(type.m_dwState, edk::abi::DataTypeState::FunctionProvider), {}};
            const auto *old = reinterpret_cast<const edk::abi::event_info *>(type.m_pEventBegin);
            bool modern = type.m_nEventCount &&
                          edk::abi::HasFlag(old[0].m_dwState, edk::abi::EventState::Version2);
            for (int e = 0; e < type.m_nEventCount; ++e) {
                auto *ext = modern ? type.m_pEventBegin + e : nullptr;
                auto event = SdkEvent(modern ? reinterpret_cast<const edk::abi::event_info *>(ext) : old + e,
                                      ext, lib, e, edk::abi::Raw(info->m_nLanguage));
                if (win32Slot && info->m_szGuid) {
                    auto relocate = [&](u32 type) {
                        return edk::runtime::relocate_window_type(info->m_szGuid, type, win32Slot);
                    };
                    event.resultType = relocate(event.resultType);
                    for (auto &param : event.parameters) param.type = relocate(param.type);
                }
                row.events.push_back(std::move(event));
            }
            types.push_back(std::move(row));
        }
    }
    std::vector<PackageFormHandler> handlers;
    for (const auto &h : model.handlers) {
        PackageFormHandler row{h.id, h.assembly, h.resultType, h.flags, h.name.c_str(), {}};
        for (const auto &a : h.argumentVariables)
            row.parameters.push_back({a.type, a.flags, a.dimensions != 0});
        handlers.push_back(std::move(row));
    }
    const auto builtins = BuiltinEvents();
    if (!eventNames.empty())
        RestoreSourceEventNames(eventNames, forms, types, builtins, handlers);
    if (!BindFormEvents(forms, handlers, types, builtins))
        throw std::runtime_error("cannot bind form events");
    for (size_t i = 0; i < handlers.size(); ++i)
        model.handlers[i].flags = handlers[i].flags;
    return forms;
}

// 45B460 removes hidden assemblies and their methods after reading the project.
// Declared module ranges retain the corresponding consecutive table entries.
bool hiddenAssembly(const program::Assembly &assembly) {
    return (assembly.classFlags & 2) || assembly.name == "__HIDDEN_TEMP_MOD__";
}

void removeHiddenAssemblies(program::ProgramModel &model, const eobjparse::sections::ModuleRecords &modules,
                            eobjparse::sections::PackageInfo &packages) {
    std::set<u32> hidden;
    for (const auto &assembly : model.assemblies)
        if (hiddenAssembly(assembly))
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

void stageDependency(const fs::path &file, const fs::path &dest, bool preferHardLink = false) {
    if (fs::exists(dest)) {
        if (fs::equivalent(file, dest) || std::ranges::equal(readFile(file), readFile(dest)))
            return;
        throw std::runtime_error("conflicting runtime dependency: " + text::WideToUtf8(dest.wstring()));
    }
    if (preferHardLink && CreateHardLinkW(dest.c_str(), file.c_str(), nullptr))
        return;
    fs::copy_file(file, dest);
}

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

ImportedDeclarationVisibility collectImportedDeclarationVisibility(const project::MergedProject &merged) {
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

struct MergedModulesResult {
    project::MergedProject merged;
    std::vector<eobjparse::sections::PackageInfo> modulePackages;
    std::vector<std::string> warnings;
};

MergedModulesResult mergeReferencedModules(const program::ProgramModel &model,
                                           const eobjparse::sections::ProgramResource &resource,
                                           const eobjparse::sections::ModuleRecords &modules,
                                           eobjparse::sections::LostProgram &names,
                                           const fs::path &source,
                                           text::Charset charset,
                                           const std::string &password,
                                           const eobjparse::sections::ExtendedAttributes *hostAttributes = nullptr,
                                           const std::vector<std::pair<std::string, std::string>> &modulePasswords = {}) {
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
        auto modulePackages = checked(eobjparse::sections::ReadPackageInfo(module.archive, module.model.handlers.size(), charset));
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
        if (std::ranges::any_of(module.model.assemblies, hiddenAssembly)) {
            const auto dependencies = checked(eobjparse::sections::ReadProjectModules(module.archive, charset, module.model));
            removeHiddenAssemblies(module.model, dependencies, modulePackages);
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

void propagateImportedPackageFunctions(eobjparse::sections::PackageInfo &packages,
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

void checkTargetPlatform(const projection::Input& input, text::Charset charset,
                         const config::TargetSpec& spec,
                         LibrarySession& session, const eobjparse::sections::PackageInfo& packages,
                         std::vector<std::string>& diagnostics,
                         const program::SourceIndex* sources = nullptr) {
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

std::map<u32, std::string> importedHandlerNames(const program::ProgramModel& model,
                                                 const project::MergedProject* merged) {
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
} // namespace

fs::path SupportLibraryDirectory(const config::CommandLine &line) {
    if (line.toolchain.empty()) return Utf8ToWide(rt::FindSupportLibraryDirectory());
    return edk::pkg::resolve_preferred_lib_dir(fs::absolute(Utf8ToWide(line.toolchain)), "win32");
}

void PreparePendingForAnalysis(program::ProgramModel &model, const eobjparse::sections::ProgramResource &resource,
                               text::Charset charset, const config::CommandLine &line,
                               const project::MergedProject *merged, const eobjparse::sections::SystemInfo *system,
                               program::SourceIndex *sources, const program::SourceMap *sourceMap) {
    const bool hasLayout = system && system->target == eobjparse::sections::CompileTarget::UniversalApp &&
        std::ranges::any_of(resource.forms, eobjparse::universal::is_form);
    const auto initialPending = inspectPendingSavedStatements(model, charset);
    if (!hasLayout && initialPending != PendingStatementState::HasCode) {
        if (initialPending == PendingStatementState::PureCommentsOnly)
            RestoreSavedStatements(model, resource, {}, charset, {}, {}, sources, sourceMap);
        return;
    }
    const auto dir = SupportLibraryDirectory(line);
    if (dir.empty()) throw std::runtime_error("待预编译代码需要支持库目录，请指定 --toolchain。");
    LibrarySession session;
    // check / reach 对源码目录只读，不从工程旁边载入 DLL。
    session.allowProjectLibraries = false;
    session.load(model, Utf8ToWide(line.SourceOrigin()), dir);
    // check, reach and compile resolve events against the same FNE metadata.
    if (hasLayout) {
        if (auto entry = project::ResolveEntry(model, system, &resource, line.options.entryPreference)) {
            eobjparse::sections::ProgramResource layout;
            layout.forms = resource.forms;
            for (const auto& window : eobjparse::universal::windows(resource)) {
                for (auto id : {window.layoutId, window.styleId})
                    if (const auto* c = eobjparse::universal::text_constant(resource, id)) layout.constants.push_back(*c);
            }
            session.loadStatementLibraries();
            prepareUniversalEvents(model, layout, entry->id, charset, session.bindings.info, nullptr, sources);
        }
    }
    const auto pending = inspectPendingSavedStatements(model, charset);
    if (pending == PendingStatementState::None) return;
    if (pending == PendingStatementState::PureCommentsOnly) {
        RestoreSavedStatements(model, resource, {}, charset, {}, {}, sources, sourceMap);
        return;
    }
    const auto imports = importedHandlerNames(model, merged);
    const auto importedDecls = merged
        ? std::optional<ImportedDeclarationVisibility>(collectImportedDeclarationVisibility(*merged))
        : std::nullopt;
    const config::TargetSpec spec = config::TargetSpec::FromCommandLine(line, system);
    session.restoreSavedStatements(model, resource, charset, imports, spec.toTargetAvailability(),
                                   sources, sourceMap, nullptr,
                                   importedDecls ? &*importedDecls : nullptr);
}

void Compile(const project::Project &project, const config::CommandLine &line,
             const std::string &password, const eobjparse::archive::Archive *sourceArchive) {
    if (auto error = project::RuntimeError(project.program); !error.empty())
        throw std::runtime_error(error);
    const fs::path source = fs::absolute(Utf8ToWide(line.SourceOrigin())).lexically_normal();
    const fs::path target = fs::absolute(Utf8ToWide(line.output)).lexically_normal();
    auto system = project.system;
    if (system.fileType == eobjparse::sections::FileType::Source) {
        const auto issues = eobjparse::sections::CheckSourceStatementIndices(project.program);
        if (!issues.empty()) {
            std::vector<std::string> diagnostics;
            for (const auto& issue : issues)
                diagnostics.push_back("错误：" + issue.diagnostic.ToString());
            throw CompilationError(std::move(diagnostics));
        }
    }
    const auto extension = target.extension();
    const config::TargetSpec spec = config::TargetSpec::FromCommandLine(
        line, &system, text::WideToUtf8(extension.wstring()));
    auto conditions = project.conditions;
    conditions.target = spec.toMacroTarget();
    const auto validateForms = [&](const eobjparse::sections::ProgramResource& resource) {
        if (auto error = eobjparse::universal::form_target_error(resource, project.system.target);
            !error.empty())
            throw CompilationError({"错误(10202): " + error});
    };
    if (spec.isAndroid() && !spec.isStaticLib()) {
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
    if (line.WarningLimit()) {
        for (const auto& macro : eobjparse::sections::BuiltinCompileMacros())
            if (conditions.ShadowsBuiltin(macro))
                std::cerr << "警告：自定义宏 “" << macro.name << "” 与内置宏同名，沿用工程方案。请重命名自定义宏。\n";
    }
    EncodedProgram generated;
    if (spec.isAar()) {
        generated.androidLibrary = text::WideToUtf8(target.stem().wstring());
        constexpr std::string_view letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
        if (generated.androidLibrary.empty() || letters.find(generated.androidLibrary.front()) == letters.npos ||
            generated.androidLibrary.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_") != std::string::npos)
            throw std::runtime_error("AAR 文件名将用作 Java 类名，请以英文字母开头，仅使用英文字母、数字和下划线。");
    }
    auto* sources = (project.sourceMap != nullptr || line.DebugBuild()) ? &generated.debugSources : nullptr;
    if (sources)
        for (const auto& handler : project.program.handlers)
            sources->handlers.try_emplace(handler.id);
    auto activeAttributes = project.extendedAttributes;
    eobjparse::sections::AuxInfo3 effectiveProtection = project.moduleProtection;
    if (!line.protectPassword.empty()) {
        effectiveProtection.present = true;
        effectiveProtection.password = line.protectPassword;
        if (!line.protectHint.empty())
            effectiveProtection.hint = line.protectHint;
    }
    const auto filterConditions = [&](auto& model, auto& resource, auto& packages, auto& names,
                                      const eobjparse::sections::ModuleRecords* moduleRecords = nullptr) {
        if (auto result = project::FilterConditionalMethods(model, resource, packages, names,
                                                           conditions, &activeAttributes, system.charset, spec.isUniversal(), sources, moduleRecords, project.sourceMap); !result)
            throw CompilationError({"错误(10203): " + result.error()});
    };
    const auto filterMergedForms = [&](project::MergedProject& merged, auto& names) {
        if (spec.isElf() && !spec.isUniversal() && !merged.resource.forms.empty()) {
            // 模块窗体已经重编号，必须按合并后的 ID 保存诊断名称。易包映射稍后按 ID 重建。
            eobjparse::sections::PackageInfo pending;
            if (auto result = project::FilterConditionalMethods(merged.model, merged.resource, pending,
                    names, conditions, nullptr, system.charset, false, sources, nullptr, project.sourceMap); !result)
                throw CompilationError({"错误(10203): " + result.error()});
        }
        validateForms(merged.resource);
    };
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
    if (!spec.isEpk() && !spec.isStaticLib() && (system.target == eobjparse::sections::CompileTarget::WindowsModule ||
                          system.target == eobjparse::sections::CompileTarget::LinuxModule)) {
        if (system.fileType != eobjparse::sections::FileType::Source)
            throw std::runtime_error("module compilation requires a source (.e) project");
        if (line.staticLink || line.debug || line.targetX64 || line.targetLinuxX64 || line.emitX64Ir || line.checkX64)
            throw std::runtime_error("module (.ec) does not support --static, --debug, --x64, or --linux-x64");
        if (fs::exists(target) || _wcsicmp(extension.c_str(), L".ec") != 0)
            throw std::runtime_error("output must be a new .ec file");

        std::optional<eobjparse::archive::Archive> synthesizedArchive;
        const eobjparse::archive::Archive* effectiveArchive = sourceArchive;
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
        filterConditions(model, resource, packages, names, &modules);
        validateForms(resource);
        if (!model.mainMethod) {
            if (auto entry = project::ResolveEntry(model, &system, &resource, line.options.entryPreference))
                model.mainMethod = entry->id;
        }
        const bool hasReferences = !modules.modules.empty();
        {
            _setmbcp(936);
            const auto com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            if (FAILED(com))
                throw std::runtime_error("cannot initialize COM");
            struct ComScope {
                ~ComScope() { CoUninitialize(); }
            } comScope;
            const fs::path libDir = SupportLibraryDirectory(line);
            if (libDir.empty())
                throw std::runtime_error("找不到 ERT 核心运行时，请检查工具链 libs/ert/native/win32/ert.fne（或旧版 lib/win32/ert.fne）。");

            LibrarySession session;
            std::map<u32, std::string> imports;
            std::set<u32> importedPublicHandlers;
            ImportedDeclarationVisibility importedDecls;
            if (hasReferences) {
                auto mergedResult = mergeReferencedModules(model, resource, modules, names, source, system.charset,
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

                filterMergedForms(merged, names);
                session.load(merged.model, source, libDir);
                if (!merged.resource.forms.empty())
                    session.ensureLoadedForForms(merged.resource, /*includeRawPayload=*/false);
                // 在 PrepareModuleProjection / ApplyModulePublishVisibility 剥离非「继续公开」标记前，
                // 先记录所引用 .ec 的原始公开符号表，确保当前模块的待编译语句可正常调用子模块公开符号。
                importedDecls = collectImportedDeclarationVisibility(merged);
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
                PrepareModuleProjection(merged, resource, initial, names, system.charset, session.bindings, &continuePublic);
                project::RemapHostPackageNames(packages, model, merged.model);
                propagateImportedPackageFunctions(packages, merged, mergedResult.modulePackages);
                // 先编译当前模块待编译语句（此时被引用模块的类名与公开可见性尚未剥离），再执行发布可见性裁剪。
                if (const auto pending = inspectPendingSavedStatements(merged.model, system.charset);
                    pending == PendingStatementState::HasCode) {
                    session.restoreSavedStatements(merged.model, merged.resource, system.charset, imports,
                                                   spec.toTargetAvailability(), sources, project.sourceMap,
                                                   &importedPublicHandlers, &importedDecls);
                } else if (pending == PendingStatementState::PureCommentsOnly) {
                    RestoreSavedStatements(merged.model, merged.resource, {}, system.charset, {}, {}, sources, project.sourceMap);
                }
                ApplyModulePublishVisibility(merged, modules);
                model = std::move(merged.model);
                resource = std::move(merged.resource);
                activeAttributes = std::move(merged.extendedAttributes);
            } else {
                session.load(model, source, libDir);
                if (const auto pending = inspectPendingSavedStatements(model, system.charset);
                    pending == PendingStatementState::HasCode) {
                    session.restoreSavedStatements(model, resource, system.charset, imports, spec.toTargetAvailability(),
                                                   sources, project.sourceMap);
                } else if (pending == PendingStatementState::PureCommentsOnly) {
                    RestoreSavedStatements(model, resource, {}, system.charset, {}, {}, sources, project.sourceMap);
                }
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
                checkTargetPlatform(input, system.charset, spec, session, packages, diagnostics, sources);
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
        model = std::move(checked(program::PrepareStaticLocals(model)).program);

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
        return;
    }

    const bool dllProject = system.target == eobjparse::sections::CompileTarget::WindowsDll;
    const bool universalApp = spec.isUniversal() && !spec.isEpk();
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
            throw std::runtime_error(dllProject ? "output must be a new .dll, .epk, or .exe file" : "output must be a new .exe file");
        if (system.fileType != eobjparse::sections::FileType::Source ||
            (!dllProject && !universalApp && system.target != eobjparse::sections::CompileTarget::WindowsForm &&
             system.target != eobjparse::sections::CompileTarget::WindowsConsole))
            throw std::runtime_error("LLVM backend requires a Windows executable or DLL project");
    }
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
    removeHiddenAssemblies(model, modules, packages);
    filterConditions(model, resource, packages, names, &modules);
    const bool packageForms = spec.isWindows() && !spec.isUniversal() && !spec.isStaticLib();
    validateForms(resource);
    for (auto &h : model.handlers) {
        if (!line.DebugBuild() && (h.assembly >> 24) == 9 && h.name == "_临时子程序") {
            h.localCount = 0;
            h.localsRaw = {};
            h.localVariables.clear();
            h.code = {};
        }
    }
    _setmbcp(936);
    const auto com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(com))
        throw std::runtime_error("cannot initialize COM");
    struct ComScope {
        ~ComScope() { CoUninitialize(); }
    } comScope;
    const auto libDir = SupportLibraryDirectory(line);
    if (libDir.empty())
        throw std::runtime_error("找不到 ERT 核心运行时，请检查工具链 libs/ert/native/win32/ert.fne（或旧版 lib/win32/ert.fne）。");
    LibrarySession session;
    std::map<u32, std::string> importedHandlerModules;
    std::set<u32> importedPublicHandlers;
    ImportedDeclarationVisibility importedDecls;
    std::vector<u32> importedDeclarations;
    std::vector<std::string> mergeWarnings;
    if (!modules.modules.empty()) {
        auto mergedResult = mergeReferencedModules(model, resource, modules, names, source, system.charset,
                                                   password, &activeAttributes, line.modulePasswords);
        mergeWarnings = std::move(mergedResult.warnings);
        auto &merged = mergedResult.merged;
        filterMergedForms(merged, names);
        session.load(merged.model, source, libDir);
        // 合并模块的窗体在 PrepareModuleProjection 之前 rawPayload 仍是模块内旧槽位，
        // 这里按已重映射的 u.dataType 预加载支持库，确保 ModuleProperties::convert 能找到目标库。
        if (!merged.resource.forms.empty())
            session.ensureLoadedForForms(merged.resource, /*includeRawPayload=*/false);
        importedDecls = collectImportedDeclarationVisibility(merged);
        const auto continuePublic = ModuleContinuePublicFlags(modules);
        for (auto &handler : merged.model.handlers) {
            if (!merged.importedHandlerIds.contains(handler.id)) continue;
            const auto moduleMap = std::ranges::find(merged.moduleMaps, merged.model.HandlerIdMapPtr(handler.id));
            if (moduleMap != merged.moduleMaps.end()) {
                const size_t modIndex = static_cast<size_t>(moduleMap - merged.moduleMaps.begin());
                importedHandlerModules.emplace(handler.id, merged.report.modules[modIndex].name);
            }
            if (handler.IsPublic()) importedPublicHandlers.insert(handler.id);
            if (moduleMap != merged.moduleMaps.end()) {
                const size_t modIndex = static_cast<size_t>(moduleMap - merged.moduleMaps.begin());
                if (spec.isEpk() && (modIndex >= continuePublic.size() || !continuePublic[modIndex]))
                    handler.flags &= ~8u;
            }
        }
        importedDeclarations = PrepareModuleProjection(merged, resource, initial, names, system.charset, session.bindings,
                                                       spec.isEpk() ? &continuePublic : nullptr);
        if (spec.isEpk()) {
            if (const auto pending = inspectPendingSavedStatements(merged.model, system.charset);
                pending == PendingStatementState::HasCode) {
                session.restoreSavedStatements(merged.model, merged.resource, system.charset, importedHandlerModules,
                                               spec.toTargetAvailability(), sources, project.sourceMap,
                                               &importedPublicHandlers, &importedDecls);
            } else if (pending == PendingStatementState::PureCommentsOnly) {
                RestoreSavedStatements(merged.model, merged.resource, {}, system.charset, {}, {}, sources, project.sourceMap);
            }
            ApplyModulePublishVisibility(merged, modules);
        }
        project::RemapHostPackageNames(packages, model, merged.model);
        propagateImportedPackageFunctions(packages, merged, mergedResult.modulePackages);
        model = std::move(merged.model);
        resource = std::move(merged.resource);
        activeAttributes = std::move(merged.extendedAttributes);
    } else {
        session.load(model, source, libDir);
    }
    if (universalApp) {
        const auto entry = project::ResolveEntry(model, &system, &resource, line.options.entryPreference);
        if (entry) {
            session.loadStatementLibraries();
            prepareUniversalEvents(model, resource, entry->id, system.charset, session.bindings.info,
                                   &generated.usedTypes, sources);
        }
    }
    if (spec.isDynamic()) {
        const auto getApi = session.handles.empty() ? nullptr : reinterpret_cast<EasyGetDynamicRuntimeApiFn>(
            GetProcAddress(session.handles.front().get(), EASY_DYNAMIC_API_EXPORT_NAME));
        const auto *api = getApi ? getApi() : nullptr;
        if (!api || api->abiVersion != EASY_DYNAMIC_RUNTIME_ABI_VERSION ||
            api->structSize < sizeof(EasyDynamicRuntimeApi))
            throw std::runtime_error("所选核心库不支持 easycl 标准链接动态运行，请更新对应核心库。");
    }
    if ((line.debug || !_wcsicmp(extension.c_str(), L".exe")) && dllProject)
        system.target = resource.forms.empty() ? eobjparse::sections::CompileTarget::WindowsConsole : eobjparse::sections::CompileTarget::WindowsForm;
    const auto warnings = semantics::DeclarationWarnings(model, system.charset, conditions);
    size_t shown = 0;
    const auto showFrontendWarning = [&](const std::string &text) {
        if (shown < line.WarningLimit()) {
            std::cerr << text << '\n';
            ++shown;
        }
    };
    for (const auto &w : mergeWarnings)
        showFrontendWarning(w);
    for (const auto &w : warnings)
        showFrontendWarning(semantics::DeclarationWarningText(w) +
                            semantics::FormatDiagnosticLocationTag(w, sources, project.sourceMap));
    size_t frontendWarnings = mergeWarnings.size() + warnings.size();
    std::map<u32, std::string> epkHandlerPackages;
    for (size_t i = 0; i < model.handlers.size() && i < packages.packageNames.size(); ++i) {
        if (!packages.packageNames[i].empty())
            epkHandlerPackages.emplace(model.handlers[i].id, packages.packageNames[i]);
    }
    // 兜底读取 0x12 扩展属性中的“.属性 易包”，兼容未同步 0x0D PackageInfo1 的工程
    for (const auto &h : model.handlers) {
        if (epkHandlerPackages.contains(h.id)) continue;
        if (const auto *ea = activeAttributes.FindFirst(h.id, 0u, "易包")) {
            std::string_view pv = ea->value;
            while (!pv.empty() && (pv.front() == ' ' || pv.front() == '\t')) pv.remove_prefix(1);
            while (!pv.empty() && (pv.back() == ' ' || pv.back() == '\t')) pv.remove_suffix(1);
            if (pv.size() >= 2 && pv.front() == '"' && pv.back() == '"') {
                pv = pv.substr(1, pv.size() - 2);
            } else if (pv.starts_with("\xE2\x80\x9C") && pv.ends_with("\xE2\x80\x9D") && pv.size() >= 6) {
                pv = pv.substr(3, pv.size() - 6);
            }
            if (!pv.empty()) epkHandlerPackages.emplace(h.id, std::string(pv));
        }
    }
    edk::bytes companionEcBytes;
    if (spec.isEpk()) {
        const std::string packageName = text::WideToUtf8(target.stem().wstring());
        if (packageName.empty())
            throw std::runtime_error("E-Package output filename must have a non-empty stem");
        companionEcBytes = BuildPackageCompanionEcBytes(
            *sourceArchive, model, resource, packageName, effectiveProtection, system.charset, &activeAttributes);
    }
    if (const auto pending = inspectPendingSavedStatements(model, system.charset);
        pending == PendingStatementState::HasCode) {
        session.restoreSavedStatements(model, resource, system.charset, importedHandlerModules,
                                       spec.toTargetAvailability(), sources, project.sourceMap,
                                       &importedPublicHandlers, &importedDecls);
    } else if (pending == PendingStatementState::PureCommentsOnly) {
        RestoreSavedStatements(model, resource, {}, system.charset, {}, {}, sources, project.sourceMap);
    }
    // 统一校验 0x12 扩展属性（须在 PrepareStaticLocals 迁移静态局部变量前执行，
    // 否则静态局部变量的 0x25xxxxxx/ownerId=handler.id 会因迁移到 globals 而跳过校验）
    std::vector<u32> autoTimerRoots;
    const auto libraryAttrSchemas = session.collectLibraryAttrSchemas(activeAttributes);
    const semantics::LibraryCommandLookup attrCmdLookup = [&](u16 slot, u32 id) {
        return session.findCommand(slot, id);
    };
    const semantics::LibraryTypeStateLookup attrTypeStateLookup = [&](u16 slot, u16 ordinal) -> std::optional<u32> {
        if (ordinal == 0u) return std::nullopt;
        const auto *sdkPtr = session.ensureLoaded(slot);
        if (!sdkPtr || !sdkPtr->m_pDataType || sdkPtr->m_nDataTypeCount <= 0 ||
            ordinal > static_cast<u16>(sdkPtr->m_nDataTypeCount))
            return std::nullopt;
        return edk::abi::Raw(sdkPtr->m_pDataType[ordinal - 1u].m_dwState);
    };
    for (const auto &d : semantics::CheckExtendedAttributes(
             model, &activeAttributes, system.charset, libraryAttrSchemas, spec.isWindows(), &autoTimerRoots,
             &resource, attrCmdLookup, attrTypeStateLookup)) {
        if (d.severity == Severity::Warning) {
            ++frontendWarnings;
            showFrontendWarning(semantics::DeclarationWarningText(d) +
                                semantics::FormatDiagnosticLocationTag(d, sources, project.sourceMap));
        } else {
            generated.diagnostics.push_back("错误(" + d.code + "): " + d.message +
                                            semantics::FormatDiagnosticLocationTag(d, sources, project.sourceMap));
        }
    }
    if (spec.isAar() && !autoTimerRoots.empty())
        generated.diagnostics.push_back("AAR 没有应用宿主事件循环，不能使用 @定时执行。");
    auto prepared = checked(program::PrepareStaticLocals(model));
    auto &program = prepared.program;
    // 原版 IDE 参数表中留空的占位行（无名、无类型、无标志、非数组且语句流未引用）不计入形参列表。
    const auto streamContainsId = [](const edk::bytes &stmts, u32 id) -> bool {
        if (stmts.size() < 4u) return false;
        const u8 needle[4] = {
            static_cast<u8>(id & 0xFFu),
            static_cast<u8>((id >> 8u) & 0xFFu),
            static_cast<u8>((id >> 16u) & 0xFFu),
            static_cast<u8>((id >> 24u) & 0xFFu),
        };
        for (size_t i = 0; i + 4u <= stmts.size(); ++i) {
            if (std::memcmp(stmts.data() + i, needle, 4u) == 0)
                return true;
        }
        return false;
    };
    for (auto &handler : program.handlers) {
        const auto erased = std::erase_if(handler.argumentVariables, [&](const program::Variable &v) {
            return v.name.empty() && v.type == 0u && v.flags == 0u && v.dimensions == 0u &&
                   !streamContainsId(handler.code.statements, v.id);
        });
        if (erased > 0u)
            handler.argumentCount = static_cast<u32>(handler.argumentVariables.size());
    }
    // DeclarationWarnings has already reported each omitted variable type.
    const auto normalizeVariables = [](auto &variables) {
        for (auto &variable : variables) {
            if (variable.type == 0) variable.type = edk::abi::sdt_int;
            if (variable.dimensions > 200u) {
                variable.dimensions = 0;
                variable.arrayBounds.clear();
            }
        }
    };
    normalizeVariables(program.globals);
    for (auto &assembly : program.assemblies) normalizeVariables(assembly.variableList);
    for (auto &handler : program.handlers) {
        normalizeVariables(handler.argumentVariables);
        normalizeVariables(handler.localVariables);
    }
    if (!program.mainMethod && !spec.isStaticLib()) {
        if (auto entry = project::ResolveEntry(program, &system, &resource, line.options.entryPreference))
            program.mainMethod = entry->id;
        else if (!spec.isEpk())
            throw std::runtime_error(entry.error().ToString());
    }
    if (!program.mainMethod && !dllProject && !spec.isStaticLib())
        throw std::runtime_error("no entry point");
    if (packageForms) session.ensureLoadedForForms(resource);
    auto forms = packageForms ? bindForms(program, resource, project.sourceEventNames, session, system.charset)
                              : std::vector<PackageSourceForm>{};
    auto manifest = line.omitManifest       ? edk::bytes{}
                    : line.manifest.empty() ? asset(ID_DEFAULT_MANIFEST)
                                            : readFile(Utf8ToWide(line.manifest));
    if (spec.isWindows() && spec.is64Bit() && line.manifest.empty() && !manifest.empty()) {
        std::string xml(manifest.begin(), manifest.end());
        constexpr std::string_view attribute = "processorArchitecture=\"x86\"";
        for (size_t at = xml.find(attribute); at != std::string::npos; at = xml.find(attribute, at))
            xml.replace(at, attribute.size(), "processorArchitecture=\"amd64\"");
        manifest.assign(xml.data(), xml.size());
    }
    projection::Input input;
    // 运行时统一采用 UTF-8（旧版 GBK .e 源码在读取阶段解码为内部 UTF-8，发射阶段统一输出 UTF-8 字节）。
    input.runtimeCharset = text::Charset::Utf8;
    for (auto &descriptor : session.bindings.descriptors)
        descriptor = text::EncodeFromUtf8(descriptor, input.runtimeCharset);
    input.systemInfo = &system;
    input.userInfo = &user;
    input.resource = &resource;
    input.savedNames = &names;
    input.importedHandlerModules = &importedHandlerModules;
    input.importedPublicHandlers = &importedPublicHandlers;
    input.initialModules = &initial;
    input.compileConditions = &conditions;
    input.extendedAttributes = &activeAttributes;
    input.findLibraryCommand = [&](u16 slot, u32 id) { return session.findCommand(slot, id); };
    input.findLibraryConstant = [&](u16 slot, u16 ordinal) { return session.findConstant(slot, ordinal); };
    input.findEnumElement = [&](u16 slot, u16 typeOrd, u32 elemOrd) -> std::optional<i32> {
        const auto *info = session.ensureLoaded(slot);
        if (!info || !info->m_pDataType || typeOrd == 0u || static_cast<int>(typeOrd) > info->m_nDataTypeCount)
            return std::nullopt;
        const auto &dt = info->m_pDataType[typeOrd - 1u];
        if (!dt.m_pElementBegin || elemOrd == 0u || static_cast<int>(elemOrd) > dt.m_nElementCount)
            return std::nullopt;
        return static_cast<i32>(dt.m_pElementBegin[elemOrd - 1u].m_nDefault);
    };
    input.sourcePath = text::WideToUtf8(source.wstring());
    input.sourceMap = project.sourceMap;
    input.settings.entryPreference = line.options.entryPreference;
    input.settings.noiseLevel = line.options.noiseLevel;
    input.settings.dllStackCheck = line.options.dllStackCheck;
    input.settings.rawByRefPassing = !line.options.checkByRef;
    input.debugBuild = line.DebugBuild();
    input.settings.skipArrayBounds = !spec.isAar() && !line.options.boundsCheck;
    input.program = &program;
    const auto classes = program::ClassModel::Build(
        program, system.charset, epkHandlerPackages.empty() ? nullptr : &epkHandlerPackages);
    generated.initializers = checked(initial.ValidatedHandlerIds());
    const auto graph = program::BuildCallGraph(program, system.charset, program::BuildVariableIndex(program));
    // 原版仅对可达代码实际引用到的静态/程序集类变量生成构造与析构，未引用变量只保留定义不初始化；
    // 编译易包时公开类方法会在 EmitLlvmProgram 补充为导出根，保守不裁剪静态类对象。
    const bool pruneStaticClassObjects = !spec.isEpk();
    std::vector<u32> reachRoots = generated.initializers;
    if (spec.isStaticLib()) {
        for (const auto &handler : program.handlers) {
            if (!handler.IsPublic()) continue;
            const auto *owner = program.FindAssembly(handler.assembly);
            if (!owner) continue;
            if (owner->IsClass() &&
                (!user.exportPublicClassMethods || !owner->IsPublicClass() || owner->name.empty()))
                continue;
            if (std::ranges::find(reachRoots, handler.id) == reachRoots.end())
                reachRoots.push_back(handler.id);
        }
    }
    for (u32 tid : autoTimerRoots) {
        if (std::ranges::find(reachRoots, tid) == reachRoots.end())
            reachRoots.push_back(tid);
    }
    project::ExternalDeclarations externalDecls;
    if (!program.importedHandlerIds.empty() || !program.importedAssemblyIds.empty()) {
        externalDecls.handlers = &program.importedHandlerIds;
        externalDecls.assemblies = &program.importedAssemblyIds;
    }
    auto calls = project::AnalyzeReachableCalls(
        program, classes, &system, packageForms ? &resource : nullptr, nullptr,
        (externalDecls.handlers || externalDecls.assemblies) ? &externalDecls : nullptr,
        graph, reachRoots, spec.is64Bit(), pruneStaticClassObjects);
    const llvm_ir::SavedReferences savedReferences(input);
    for (const auto &method : program.handlers) {
        auto *owner = program.FindAssembly(method.assembly);
        if (!owner) continue;
        const bool unreachableImported =
            program.importedHandlerIds.contains(method.id) &&
            !calls.allReachable && !calls.reachable.contains(method.id);
        if (!unreachableImported) {
            savedReferences.check(method, *owner, system.charset, spec.isDynamic(), generated.diagnostics, sources);
        } else {
            std::vector<std::string> deadImportedDiags;
            savedReferences.check(method, *owner, system.charset, spec.isDynamic(), deadImportedDiags, sources);
            for (auto &d : deadImportedDiags) {
                if (d.starts_with("错误("))
                    d.replace(0, std::string_view("错误(").size(), "警告(");
                ++frontendWarnings;
                showFrontendWarning(d + "（来自未调用的引用易模块私有代码，已降级为警告）");
            }
        }
    }
    const auto issues = semantics::CheckRequiredCallArguments(
        input, system.charset, nullptr, &packages, /*includeCallbacks=*/true);
    for (const auto &issue : issues)
        generated.diagnostics.push_back(std::format("错误({}): {} {}", issue.code, issue.message,
            program::FormatStatementLocation(issue.handlerId, issue.statementOffset, sources, project.sourceMap)));
    const auto exportAbi = spec.isEpk() ? semantics::ExportAbi::EasyPackage :
        spec.isAar() ? semantics::ExportAbi::AndroidLibrary :
        spec.isStaticLib() ? semantics::ExportAbi::StaticLibrary : semantics::ExportAbi::WindowsDll;
    for (const auto &diag : semantics::CheckDllExportSignatures(program, &system, &user, &packages, exportAbi))
        generated.diagnostics.push_back(std::format("错误({}): {}{}", diag.code, diag.message,
            semantics::FormatDiagnosticLocationTag(diag, sources, project.sourceMap)));
    checkTargetPlatform(input, system.charset, spec, session, packages, generated.diagnostics, sources);
    input.libraryAttrSchemas = libraryAttrSchemas;
    if (!generated.diagnostics.empty())
        throw CompilationError(std::move(generated.diagnostics));
    // 保留窗体类型直到可达性检查完成，随后丢弃模块内未使用的传统设计表和事件根。
    if (!packageForms) resource.forms.clear();
    const fs::path exeDir = []() -> fs::path {
        wchar_t buf[MAX_PATH]{};
        DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
        return n ? fs::path(buf, buf + n).parent_path() : fs::path{};
    }();
    const fs::path tcRoot = line.toolchain.empty() ? fs::path{} : fs::path(Utf8ToWide(line.toolchain));
    const fs::path libInstallRoot = rt::InstallRootForLibraries(libDir);
    {
        auto addPluginDir = [&](const fs::path &dir) {
            if (dir.empty()) return;
            input.pluginSearchDirs.push_back(text::WideToUtf8(dir.wstring()));
        };
        for (const auto &dir : line.pluginDirs)
            addPluginDir(fs::absolute(Utf8ToWide(dir)));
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
        wchar_t envBuf[4096]{};
        const DWORD envLen = GetEnvironmentVariableW(L"EASY_PLUGIN_DIR", envBuf, static_cast<DWORD>(std::size(envBuf)));
        if (envLen > 0 && envLen < std::size(envBuf))
            addPluginDir(fs::path(envBuf, envBuf + envLen));
        if (!projectDir.empty())
            addPluginDir(projectDir);
    }
    const auto findX64LibraryFile = [&](const fs::path &fname) -> fs::path {
        const fs::path candidate =
            edk::pkg::find_fne_in_root(libInstallRoot, text::WideToUtf8(fname.wstring()), "win64");
        if (candidate.empty() || !fs::is_regular_file(candidate)) return {};
        IMAGE_DOS_HEADER dos{};
        IMAGE_FILE_HEADER header{};
        DWORD signature = 0;
        std::ifstream file(candidate, std::ios::binary);
        file.read(reinterpret_cast<char *>(&dos), sizeof(dos));
        if (file && dos.e_magic == IMAGE_DOS_SIGNATURE && dos.e_lfanew >= sizeof(dos)) {
            file.seekg(dos.e_lfanew);
            file.read(reinterpret_cast<char *>(&signature), sizeof(signature));
            file.read(reinterpret_cast<char *>(&header), sizeof(header));
        }
        if (!file || signature != IMAGE_NT_SIGNATURE || header.Machine != IMAGE_FILE_MACHINE_AMD64 ||
            !(header.Characteristics & IMAGE_FILE_DLL))
            throw std::runtime_error("动态支持库不是 Windows x64 DLL：" + text::WideToUtf8(candidate.wstring()));
        return candidate;
    };
    const auto publish = [&](const edk::bytes &image) {
        if (spec.isStaticLib()) {
            WriteNewBinaryFile(target, {image.data(), image.size()});
            return;
        }
        if (std::max({user.major, user.minor, user.build, user.revision}) > UINT16_MAX)
            throw std::runtime_error("version exceeds 16 bits");
        if (spec.isDynamic()) {
            for (size_t i = 0; i < session.bindings.files.size(); ++i) {
                if (!generated.usedLibraries.contains(static_cast<u32>(i)))
                    continue;
                (void)session.ensureLoaded(i);
                const auto &runtime = session.bindings.files[i];
                if (runtime.empty())
                    continue;
                if (spec.is64Bit()) {
                    const fs::path x64Runtime = findX64LibraryFile(runtime.filename());
                    if (x64Runtime.empty())
                        throw std::runtime_error("缺少 64 位动态支持库: libs/" +
                                                 text::WideToUtf8(runtime.stem().wstring()) + "/native/win64/" +
                                                 text::WideToUtf8(runtime.filename().wstring()));
                    if (i == 0 && line.debug) {
                        auto release = x64Runtime.filename();
                        release.replace_extension(L".fnr");
                        // F5 调试载体固定加载同目录的 ert.fnr。
                        stageDependency(x64Runtime, target.parent_path() / release, true);
                    } else {
                        stageDependency(x64Runtime, target.parent_path() / x64Runtime.filename(), line.debug);
                    }
                } else if (i == 0) {
                    if (line.debug) {
                        auto release = runtime;
                        release.replace_extension(L".fnr");
                        // F5 调试载体固定加载同目录的 ert.fnr。
                        stageDependency(runtime, target.parent_path() / release.filename(), true);
                    } else {
                        // 标准链接直接调用核心库的 EasyclGetDynamicRuntimeApi。
                        stageDependency(runtime, target.parent_path() / runtime.filename(), false);
                    }
                } else {
                    // 支持库固定使用同目录 .fne，通过 GetNewInf 取命令表。
                    stageDependency(runtime, target.parent_path() / runtime.filename(), line.debug);
                }
            }
        }
        if (spec.isAndroid() && !spec.isStaticLib()) {
            WriteNewBinaryFile(target, {image.data(), image.size()});
            return;
        }
        for (const auto &dll : program.dllCommands) {
            fs::path file = source.parent_path() / Utf8ToWide(dll.library);
            if (!dll.library.empty() && _wcsicmp(file.extension().c_str(), L".lib") &&
                _wcsicmp(file.extension().c_str(), L".obj") && fs::is_regular_file(file))
                stageDependency(file, target.parent_path() / file.filename());
        }
        if (spec.isElf()) {
            WriteNewBinaryFile(target, {image.data(), image.size()});
            return;
        }
        auto result = PublishNativeImage(target, image, user);
        if (!result)
            throw std::runtime_error(result.error().ToString());
    };
    // IR-only checks do not require an icon or a representable Windows version resource.
    auto buildIcon = [&] {
        auto icon = line.icon.empty() ? program.programIcon
                                      : readFile(Utf8ToWide(line.icon));
        if (icon.empty())
            icon = asset(ID_DEFAULT_ICON);
        return icon;
    };
    // Unified LLVM + standard-linker pipeline for normal dynamic, F5 debug, and static builds.
    generated.liveStaticClassObjects = std::move(calls.liveStaticClassObjects);
    if (line.verbose && spec.is64Bit())
        std::cerr << "LLVM x64: roots=" << calls.roots.size() << ", initializers=" << generated.initializers.size()
                  << ", reachable=" << calls.reachable.size() << '\n';
    for (const auto &method : program.handlers)
        if (calls.allReachable || calls.reachable.contains(method.id))
            generated.ids.push_back(method.id);
    if (!spec.isStaticLib()) {
        if (auto entry = project::ResolveEntry(program, &system, &resource, line.options.entryPreference))
            generated.windowEntry = entry->kind == project::EntryKind::Window;
        else if (!spec.isEpk())
            throw std::runtime_error(entry.error().ToString());
    }
    generated.target = spec;
    generated.epackage = spec.isEpk();
    if (!forms.empty()) {
        std::vector<u32> selected;
        for (const auto &form : forms) {
            selected.push_back(form.id);
            if (!form.units.empty())
                generated.units[form.id] = {form.id, form.units.front().id, PackageFormGet(form.units.front().payload, 0)};
            for (const auto &unit : form.units) {
                const auto type = PackageFormGet(unit.payload, 0);
                generated.units[unit.id] = {form.id, unit.id, type};
                const u32 lib = (type & ~0x20000000u) >> 16, index = type & 0xffff;
                if (lib && lib <= session.bindings.info.size() && index)
                    generated.usedTypes.emplace(lib - 1, index - 1);
                generated.usesOdbc |= type == 0x1002e || type == 0x1002f;
            }
        }
        if (!SerializeForms(forms, selected, generated.ids, generated.ids, generated.forms,
                            &generated.formHandlers, &generated.formHandlerUnitTypes))
            throw std::runtime_error("cannot serialize LLVM form events");
    }
    const auto reportBackendWarnings = [&] {
        const auto backendShown = std::min(line.WarningLimit() - shown, generated.warnings.size());
        for (size_t i = 0; i < backendShown; ++i)
            std::cerr << generated.warnings[i] << '\n';
        if (shown + backendShown < frontendWarnings + generated.warnings.size())
            std::cerr << "共 " << frontendWarnings + generated.warnings.size()
                      << " 条警告，已显示 " << shown + backendShown << " 条。\n";
    };
    session.ensureLoadedForModelTypes(program, &generated.ids);
    session.ensureLoadedForHandlerCode(program, generated.ids, system.charset);
    // 若工程包含声明式路由扩展属性（@GET/@POST/@PUT/@DELETE/@PATCH/@请求路由），按需载入互联网支持库 internet v3.0 以提供 _路由运行(92) 桥接符号
    {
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
        if (hasRouteAttr) {
            for (size_t i = 0; i < program.libraries.size(); ++i) {
                const auto &lib = program.libraries[i];
                const bool guidMatch = _stricmp(lib.guid.c_str(), "707ca37322474f6ca841f0e224f4b620") == 0;
                const bool fileMatch = _stricmp(lib.file.c_str(), "internet") == 0 || _stricmp(lib.file.c_str(), "internet.fne") == 0;
                if (guidMatch || fileMatch) {
                    (void)session.ensureLoaded(i);
                    break;
                }
            }
        }
    }
    std::vector<std::unique_ptr<LibraryMetadata>> x64Patches;
    auto effectiveLibs = session.bindings.info;
    // Windows、Linux 和 Android 的 64 位目标都需要真实的指针及对象成员宽度。
    // 只有收到完整的库记录后才替换元数据。未用到的扩展库仍可缺席。
    std::vector<bool> complete64(effectiveLibs.size());
    if (spec.is64Bit()) {
        auto findProbe64 = [&]() -> fs::path {
            wchar_t envBuf[4096]{};
            if (DWORD n = GetEnvironmentVariableW(L"EASYC_SDKPROBE64", envBuf, 4096); n > 0 && n < 4096) {
                fs::path p(envBuf, envBuf + n);
                if (fs::is_regular_file(p)) return p;
            }
            for (const auto &cand : {exeDir / L"sdkprobe64.exe",
                                     tcRoot.empty() ? fs::path{} : tcRoot / L"easycl" / L"sdkprobe64.exe",
                                     tcRoot.empty() ? fs::path{} : tcRoot / L"sdkprobe64.exe"}) {
                if (!cand.empty() && fs::is_regular_file(cand)) return cand;
            }
            return {};
        };
        const fs::path probe64 = findProbe64();
        if (probe64.empty())
            throw std::runtime_error("64 位编译缺少 easycl/sdkprobe64.exe，请同步完整工具链。");
        std::string probeInput;
        for (size_t i = 0; i < session.bindings.info.size(); ++i) {
            if (!session.bindings.info[i] || session.bindings.files[i].empty()) continue;
            const fs::path found = findX64LibraryFile(session.bindings.files[i].filename());
            if (!found.empty()) {
                probeInput += std::to_string(i);
                probeInput.push_back('\t');
                probeInput += text::WideToUtf8(found.wstring());
                probeInput.push_back('\n');
            }
        }
        if (!probeInput.empty()) {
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
                    while (off < probeInput.size()) {
                        DWORD wr = 0;
                        if (!WriteFile(inW, probeInput.data() + off,
                                       static_cast<DWORD>(probeInput.size() - off), &wr, nullptr) || !wr)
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
                        x64Patches.resize(session.bindings.info.size());
                        auto ensurePatch = [&](size_t slot) -> LibraryMetadata * {
                            if (slot >= session.bindings.info.size() || !session.bindings.info[slot]) return nullptr;
                            if (!x64Patches[slot]) {
                                const auto &orig = *session.bindings.info[slot];
                                x64Patches[slot] = std::make_unique<LibraryMetadata>(orig);
                            }
                            return x64Patches[slot].get();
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
                                    effectiveLibs[slot] = &info;
                                    complete64[slot] = true;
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
                                // x64 探针返回的是原始 FNE 类型，不能覆盖工程中已重定位的窗口类型。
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
    }
    const auto require64 = [&](size_t slot) {
        if (spec.is64Bit() && !complete64.at(slot))
            throw std::runtime_error("无法验证 64 位支持库元数据：" + program.libraries.at(slot).file +
                                     "。请检查 libs/<name>/native/win64/（或旧版 lib/win64/）中的对应库与 x86 库版本，以及 sdkprobe64.exe。");
    };
    require64(0);
    try {
        EmitLlvmProgram(program, input, effectiveLibs, spec.isAar() || line.options.boundsCheck,
                        generated, spec, line.checkX64,
                        epkHandlerPackages.empty() ? nullptr : &epkHandlerPackages);
    } catch (...) {
        reportBackendWarnings();
        throw;
    }
    reportBackendWarnings();
    for (const auto slot : generated.usedLibraries)
        require64(slot);
    if (line.checkX64) return;
    if (spec.isDynamic()) {
        edk::bytes payload;
        auto image = LinkDynamic(generated, line, spec, buildIcon(), manifest, line.debug ? &payload : nullptr);
        if (!line.debug) {
            publish(image);
            if (spec.isEpk())
                WriteNewBinaryFile(companionEcPath, {companionEcBytes.data(), companionEcBytes.size()});
            if (line.verbose)
                std::cout << (spec.isEpk() ? (spec.is64Bit() ? "EPK x64 dynamic: " : "EPK dynamic: ")
                                           : (spec.is64Bit() ? "LLVM x64 dynamic: " : "LLVM dynamic: "))
                          << "modules=" << modules.modules.size() << " forms=" << forms.size()
                          << " generated=" << generated.ids.size() << " IR=" << generated.llvmModule.size() << " bytes"
                          << (spec.isEpk() ? (" ec=" + std::to_string(companionEcBytes.size()) + " bytes") : "") << '\n';
            return;
        }
        auto payloadPath = target;
        payloadPath.replace_extension(L".debug.bin");
        // noreplace 避免并发编译覆盖现有调试数据；整组发布失败可重试。
        std::ofstream file(payloadPath, std::ios::binary | std::ios::noreplace);
        if (!file) throw std::runtime_error("cannot create new debug payload: " + text::WideToUtf8(payloadPath.wstring()));
        try {
            file.exceptions(std::ios::failbit | std::ios::badbit);
            file.write(reinterpret_cast<const char*>(payload.data()), payload.size());
            file.close();
            publish(image);
        } catch (...) {
            file.exceptions(std::ios::goodbit);
            if (file.is_open()) file.close();
            std::error_code ignored;
            fs::remove(payloadPath, ignored);
            throw;
        }
        if (line.verbose)
            std::cout << "LLVM debug: modules=" << modules.modules.size() << " forms=" << forms.size()
                      << " generated=" << generated.ids.size() << " payload=" << payload.size() << " bytes\n";
        return;
    }
    struct IrFile {
        HANDLE handle = INVALID_HANDLE_VALUE;
        bool committed = false;
        ~IrFile() {
            if (handle != INVALID_HANDLE_VALUE) {
                if (!committed) {
                    FILE_DISPOSITION_INFO remove{TRUE};
                    SetFileInformationByHandle(handle, FileDispositionInfo, &remove, sizeof(remove));
                }
                CloseHandle(handle);
            }
        }
    } ir;
    {
        ir.handle = CreateFileW(llvmPath.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
        if (ir.handle == INVALID_HANDLE_VALUE)
            throw std::runtime_error("cannot create LLVM IR: " + text::WideToUtf8(llvmPath.wstring()));
        const auto size = static_cast<DWORD>(generated.llvmModule.size());
        DWORD written = 0;
        if (!size || size != generated.llvmModule.size() ||
            !WriteFile(ir.handle, generated.llvmModule.data(), size, &written, nullptr) || written != size)
            throw std::runtime_error("cannot write LLVM IR");
    }
    if (line.emitX64Ir) {
        ir.committed = true;
        return;
    }
    auto image = spec.isStaticLib()
        ? LinkStaticArchive(generated, line, spec)
        : LinkStatic(generated, session.bindings, line, spec, buildIcon(), manifest);
    publish(image);
    if (spec.isEpk())
        WriteNewBinaryFile(companionEcPath, {companionEcBytes.data(), companionEcBytes.size()});
    ir.committed = true;
    if (line.verbose)
        std::cout << (spec.isStaticLib() ? "StaticLib: " : (spec.isEpk() ? "EPK static: " : "LLVM: "))
                  << "modules=" << modules.modules.size() << " forms=" << forms.size() << " generated=" << generated.ids.size()
                  << " IR=" << generated.llvmModule.size() << " bytes"
                  << (spec.isEpk() ? (" ec=" + std::to_string(companionEcBytes.size()) + " bytes") : "") << '\n';
}
}  // namespace easyc::codegen
