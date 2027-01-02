// 32 位支持库元数据探测与独立 lib.meta.json v2 提取助手：
// 1. 兼容批量 TSV 探测模式：sdkprobe <request_file> <output_file>
// 2. 独立元数据提取模式：sdkprobe --emit-meta <out.json> ... / sdkprobe --emit-pkg <pkg_dir> ...

#include "meta_extract.hpp"

#include <edk/abi.hpp>
#include <edk/attributes.hpp>
#include <edk/platform.hpp>
#include "easyc/project/support_library.hpp"
#include "easyc/util/text.hpp"
#include "easyc/util/library_text.hpp"
#include <windows.h>

#include <algorithm>
#include <bit>
#include <charconv>
#include <cstddef>
#include <optional>
#include <string_view>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

namespace abi = edk::abi;

bool IsReadableRange(const void* ptr, std::size_t bytes) {
    if (!ptr || bytes == 0 || reinterpret_cast<uintptr_t>(ptr) < 0x10000u)
        return false;
    MEMORY_BASIC_INFORMATION mbi{};
    if (::VirtualQuery(ptr, &mbi, sizeof(mbi)) != sizeof(mbi))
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

std::string ProbeName(const char* bytes, int language) {
    if (!bytes || !IsReadableRange(bytes, 1))
        return {};
    auto name = easyc::text::DecodeLibraryText(bytes, language);
    for (char& character : name)
        if (character == '\t' || character == '\r' || character == '\n')
            character = ' ';
    return name;
}

std::string Number(long long value) { return std::to_string(value); }
std::string UnsignedNumber(std::uint64_t value) { return std::to_string(value); }

std::optional<std::string> EncodeEvents(const abi::lib_data_type_info& unit, int language) {
    if (!abi::HasFlag(unit.m_dwState, abi::DataTypeState::WindowUnit) || unit.m_nEventCount < 0 ||
        (unit.m_nEventCount != 0 && !unit.m_pEventBegin))
        return std::nullopt;

    // 新旧 SDK 事件表的首项同址，但数组步长不同（event_info 20B vs event_info2 24B）。
    const auto* legacy = reinterpret_cast<const abi::event_info*>(unit.m_pEventBegin);
    const auto* modern = unit.m_pEventBegin;
    const bool versioned = unit.m_nEventCount != 0 &&
                           abi::HasFlag(legacy->m_dwState, abi::EventState::Version2);
    std::string line = '\t' + Number(unit.m_nEventCount);
    for (int i = 0; i < unit.m_nEventCount; ++i) {
        const char* eventName = versioned ? modern[i].m_szName : legacy[i].m_szName;
        const abi::EventState eventState = versioned ? modern[i].m_dwState : legacy[i].m_dwState;
        const std::int32_t argCount = versioned ? modern[i].m_nArgCount : legacy[i].m_nArgCount;
        const void* rawArgs = versioned ? static_cast<const void*>(modern[i].m_pEventArgInfo)
                                        : static_cast<const void*>(legacy[i].m_pEventArgInfo);
        if (argCount < 0 || (argCount != 0 && !rawArgs))
            return std::nullopt;
        const abi::data_type_t resultType = versioned
            ? modern[i].m_dtRetDataType
            : abi::HasFlag(eventState, abi::EventState::ReturnInt)  ? abi::sdt_int
            : abi::HasFlag(eventState, abi::EventState::ReturnBool) ? abi::sdt_bool
            : abi::sdt_null;
        line += '\t' + ProbeName(eventName, language) + '\t' + Number(resultType) + '\t' + Number(argCount);
        const auto* oldArgs = static_cast<const abi::event_arg_info*>(rawArgs);
        const auto* newArgs = static_cast<const abi::event_arg_info2*>(rawArgs);
        for (int arg = 0; arg < argCount; ++arg) {
            const abi::data_type_t type = versioned
                ? newArgs[arg].m_dtDataType
                : (abi::HasFlag(oldArgs[arg].m_dwState, abi::EventArgState::Bool) ? abi::sdt_bool : abi::sdt_int);
            const abi::dword_t flags = versioned
                ? abi::Raw(newArgs[arg].m_dwState & abi::EventArgState::ByRef)
                : 0u;
            line += '\t' + Number(type) + '\t' + Number(flags);
        }
    }
    return line;
}

std::string ProbeUtf8Field(const char* bytes) {
    if (!bytes)
        return {};
    std::string out(bytes);
    for (char& ch : out)
        if (ch == '\t' || ch == '\r' || ch == '\n')
            ch = ' ';
    return out;
}

std::string ProbeOne(const std::wstring& path, std::optional<int> command, bool layout,
                     std::optional<int> property, bool numericConstant, bool enumElement, bool events, bool typeState,
                     bool names, bool attrs, bool attrsFull, bool platforms, bool superTemplate) {
    HMODULE module = ::LoadLibraryW(path.c_str());
    if (module == nullptr)
        return "ERR\tLoadLibrary 失败（" + Number(::GetLastError()) + "）";
    using GetInfo = const abi::lib_info*(WINAPI*)();
    const auto getInfo =
        reinterpret_cast<GetInfo>(::GetProcAddress(module, "GetNewInf"));
    if (getInfo == nullptr) {
        ::FreeLibrary(module);
        return "ERR\t没有导出 GetNewInf";
    }
    const abi::lib_info* info = getInfo();
    if (info == nullptr) {
        ::FreeLibrary(module);
        return "ERR\tGetNewInf 返回空";
    }
    const int language = abi::Raw(info->m_nLanguage);
    std::string line = "OK";
    line += '\t' + Number(static_cast<long long>(info->m_dwLibFormatVer));
    line += '\t' + ProbeName(info->m_szGuid, language);
    line += '\t' + ProbeName(info->m_szName, language);
    line += '\t' + Number(info->m_nMajorVersion);
    line += '\t' + Number(info->m_nMinorVersion);
    line += '\t' + Number(info->m_nBuildNumber);
    line += '\t' + Number(language);
    line += '\t' + Number(abi::Raw(info->m_dwState));
    line += '\t' + Number(info->m_nCmdCount);
    line += '\t' + Number(info->m_nDataTypeCount);
    line += '\t' + Number(info->m_nLibConstCount);
    line += '\t' + Number(info->m_nRqSysMajorVer);
    line += '\t' + Number(info->m_nRqSysMinorVer);
    line += '\t' + Number(info->m_nRqSysKrnlLibMajorVer);
    line += '\t' + Number(info->m_nRqSysKrnlLibMinorVer);
    line += '\t' + Number(info->m_pfnNotify != nullptr ? 1 : 0);
    if (attrs) {
        if (info->m_pfnNotify) {
            const auto ret = info->m_pfnNotify(abi::NotifyLib::NasGetAttrSchema, 0, 0);
            const auto rawAddr = static_cast<uintptr_t>(ret);
            if (ret != 0 && ret != -1 && rawAddr >= 0x10000u &&
                rawAddr <= (static_cast<uintptr_t>(-1) - 0x10000u)) {
                const auto* tbl = reinterpret_cast<const edk::attrs::attr_schema_table*>(rawAddr);
                if (IsReadableRange(tbl, edk::attrs::kAttrSchemaTableV1Size) &&
                    (tbl->abi_version == edk::attrs::kAttrSchemaAbiVersionV1 ||
                     IsReadableRange(tbl, sizeof(edk::attrs::attr_schema_table))) &&
                    edk::attrs::is_valid_attr_schema_table(tbl, 1024u) &&
                    tbl->items != nullptr && tbl->count > 0 &&
                    IsReadableRange(tbl->items,
                                    static_cast<std::size_t>(tbl->count) * edk::attrs::attr_schema_item_stride(*tbl))) {
                    line += '\t' + Number(tbl->count);
                    for (std::uint32_t i = 0; i < tbl->count; ++i) {
                        const auto it = edk::attrs::read_attr_schema_item_at(*tbl, i);
                        line += '\t' + ProbeUtf8Field(it.name_utf8);
                        line += '\t' + ProbeUtf8Field(it.alias_utf8);
                        line += '\t' + ProbeUtf8Field(it.default_value_utf8);
                        line += '\t' + ProbeUtf8Field(it.enum_options_utf8);
                        line += '\t' + Number(it.target_mask);
                        line += '\t' + Number(it.value_kind);
                        line += '\t' + Number(it.flags);
                        line += '\t' + Number(it.hook_cmd_slot);
                        line += '\t' + Number(it.hook_flags);
                    }
                    return line;
                }
            }
        }
        line += "\t0";
        return line;
    }
    if (attrsFull) {
        if (info->m_pfnNotify) {
            const auto ret = info->m_pfnNotify(abi::NotifyLib::NasGetAttrSchema, 0, 0);
            const auto rawAddr = static_cast<uintptr_t>(ret);
            if (ret != 0 && ret != abi::nr_err && rawAddr >= 0x10000u &&
                rawAddr <= (static_cast<uintptr_t>(-1) - 0x10000u)) {
                const auto* tbl = reinterpret_cast<const edk::attrs::attr_schema_table*>(rawAddr);
                if (IsReadableRange(tbl, edk::attrs::kAttrSchemaTableV1Size) &&
                    (tbl->abi_version == edk::attrs::kAttrSchemaAbiVersionV1 ||
                     IsReadableRange(tbl, sizeof(edk::attrs::attr_schema_table))) &&
                    edk::attrs::is_valid_attr_schema_table(tbl, 4096u) &&
                    tbl->items != nullptr && tbl->count > 0 &&
                    IsReadableRange(tbl->items,
                                    static_cast<std::size_t>(tbl->count) * edk::attrs::attr_schema_item_stride(*tbl))) {
                    const std::string ns =
                        (tbl->namespace_utf8 && IsReadableRange(tbl->namespace_utf8, 1) && *tbl->namespace_utf8)
                            ? ProbeUtf8Field(tbl->namespace_utf8)
                            : ProbeName(info->m_szName, language);
                    line += '\t' + ns;
                    line += '\t' + Number(tbl->count);
                    for (std::uint32_t i = 0; i < tbl->count; ++i) {
                        const auto it = edk::attrs::read_attr_schema_item_at(*tbl, i);
                        line += '\t' + ProbeUtf8Field(it.name_utf8);
                        line += '\t' + ProbeUtf8Field(it.alias_utf8);
                        line += '\t' + ProbeUtf8Field(it.group_utf8);
                        line += '\t' + ProbeUtf8Field(it.doc_utf8);
                        line += '\t' + ProbeUtf8Field(it.default_value_utf8);
                        line += '\t' + ProbeUtf8Field(it.enum_options_utf8);
                        line += '\t' + Number(it.target_mask);
                        line += '\t' + Number(it.value_kind);
                        line += '\t' + Number(it.origin);
                        line += '\t' + Number(it.flags);
                        line += '\t' + Number(it.hook_cmd_slot);
                        line += '\t' + Number(it.hook_flags);
                    }
                    return line;
                }
            }
        }
        line += "\t\t0";
        return line;
    }
    if (superTemplate) {
        const bool hasFlag = abi::HasFlag(info->m_dwState, abi::LibState::HasSuperTemplate);
        const std::string tpl = ProbeName(info->m_szzSuperTemplateInfo, language);
        line += hasFlag ? "\t1" : "\t0";
        line += '\t' + tpl;
        return line;
    }
    if (platforms) {
        if (info->m_pfnNotify) {
            const auto ret = info->m_pfnNotify(abi::NotifyLib::NasGetPlatformTable, 0, 0);
            const auto rawAddr = static_cast<uintptr_t>(ret);
            if (ret != 0 && ret != abi::Raw(abi::NotifyResult::Err) && rawAddr >= 0x10000u &&
                rawAddr <= (static_cast<uintptr_t>(-1) - 0x10000u)) {
                const auto* tbl = reinterpret_cast<const edk::platform::platform_support_table*>(rawAddr);
                if (IsReadableRange(tbl, sizeof(edk::platform::platform_support_table)) &&
                    edk::platform::is_valid_table(tbl) &&
                    (tbl->override_count == 0u ||
                     IsReadableRange(tbl->overrides,
                                     static_cast<std::size_t>(tbl->override_count) *
                                         sizeof(edk::platform::platform_override)))) {
                    line += "\t1";
                    line += '\t' + UnsignedNumber(tbl->lib_os);
                    line += '\t' + UnsignedNumber(tbl->default_cmd_os);
                    line += '\t' + UnsignedNumber(tbl->default_type_os);
                    line += '\t' + UnsignedNumber(tbl->table_flags);
                    line += '\t' + UnsignedNumber(tbl->override_count);
                    for (std::uint32_t i = 0; i < tbl->override_count; ++i) {
                        const auto& ov = tbl->overrides[i];
                        line += '\t' + UnsignedNumber(ov.kind);
                        line += '\t' + UnsignedNumber(ov.index);
                        line += '\t' + UnsignedNumber(ov.mode);
                        line += '\t' + UnsignedNumber(ov.os_mask);
                    }
                    return line;
                }
            }
        }
        line += "\t0";
        return line;
    }
    if (names) {
        if (!abi::is_supported_lib_format_ver(info->m_dwLibFormatVer) || info->m_nCmdCount < 0 || info->m_nLibConstCount < 0 ||
            (info->m_nCmdCount && !info->m_pBeginCmdInfo) || (info->m_nLibConstCount && !info->m_pLibConst))
            return "ERR\t支持库名称表无效";
        for (int i = 0; i < info->m_nCmdCount; ++i)
            line += '\t' + ProbeName(info->m_pBeginCmdInfo[i].m_szName, language);
        for (int i = 0; i < info->m_nLibConstCount; ++i)
            line += '\t' + ProbeName(info->m_pLibConst[i].m_szName, language);
        ::FreeLibrary(module);
        return line;
    }
    if (typeState && command) {
        if (!abi::is_supported_lib_format_ver(info->m_dwLibFormatVer) || *command < 1 ||
            *command > info->m_nDataTypeCount || !info->m_pDataType)
            return "ERR\t支持库类型号无效";
        const auto& type = info->m_pDataType[*command - 1];
        return line + '\t' + Number(abi::Raw(type.m_dwState)) + '\t' + ProbeName(type.m_szName, language);
    }
    if (events && command) {
        const int ordinal = *command;
        if (!abi::is_supported_lib_format_ver(info->m_dwLibFormatVer) || ordinal < 1 ||
            ordinal > info->m_nDataTypeCount || !info->m_pDataType)
            return "ERR\t支持库组件类型号无效";
        const auto fields = EncodeEvents(info->m_pDataType[ordinal - 1], language);
        return fields ? line + *fields : "ERR\t组件事件表无效";
    }
    if (enumElement && command && property) {
        const int ordinal = *command;
        if (!abi::is_supported_lib_format_ver(info->m_dwLibFormatVer) || ordinal < 1 ||
            ordinal > info->m_nDataTypeCount || !info->m_pDataType)
            return "ERR\t支持库枚举类型号无效";
        const auto& type = info->m_pDataType[ordinal - 1];
        if (!abi::HasFlag(type.m_dwState, abi::DataTypeState::Enum) || *property < 1 ||
            *property > type.m_nElementCount || !type.m_pElementBegin)
            return "ERR\t支持库枚举成员号无效";
        const auto& element = type.m_pElementBegin[*property - 1];
        if (element.m_dtType != abi::sdt_int || element.m_pArySpec ||
            !abi::HasFlag(element.m_dwState, abi::ElementState::HasDefaultValue))
            return "ERR\t支持库枚举成员值无效";
        return line + '\t' + Number(static_cast<std::int32_t>(element.m_nDefault));
    }
    if (numericConstant && command) {
        const int ordinal = *command;
        if (!abi::is_supported_lib_format_ver(info->m_dwLibFormatVer) || ordinal < 1 ||
            ordinal > info->m_nLibConstCount || !info->m_pLibConst)
            return "ERR\t支持库常量号无效";
        const auto& item = info->m_pLibConst[ordinal - 1];
        switch (item.m_shtType) {
            case abi::ConstType::Num:
                return line + "\tn" + std::to_string(std::bit_cast<unsigned long long>(item.m_dbValue));
            case abi::ConstType::Bool:
                return line + ((item.m_dbValue >= 1 || item.m_dbValue <= -1) ? "\tb1" : "\tb0");
            case abi::ConstType::Text: {
                // 控制字符也能作为支持库文本常量，跨进程使用十六进制。
                std::string encoded = line + "\tx";
                constexpr char hex[] = "0123456789abcdef";
                for (unsigned char byte : easyc::text::DecodeLibraryText(item.m_szText ? item.m_szText : "", language)) {
                    encoded.push_back(hex[byte >> 4]);
                    encoded.push_back(hex[byte & 15]);
                }
                return encoded;
            }
            default:
                return "ERR\t支持库常量类型无效";
        }
    }
    if (property && command) {
        const int ordinal = *command;
        if (!abi::is_supported_lib_format_ver(info->m_dwLibFormatVer) || ordinal < 1 ||
            ordinal > info->m_nDataTypeCount || !info->m_pDataType)
            return "ERR\t支持库组件类型号无效";
        const auto& type = info->m_pDataType[ordinal - 1];
        if (!abi::HasFlag(type.m_dwState, abi::DataTypeState::WindowUnit) ||
            abi::HasFlag(type.m_dwState, abi::DataTypeState::NoElementTable) ||
            *property >= type.m_nPropertyCount || !type.m_pPropertyBegin)
            return "ERR\t组件属性号无效或组件布局尚未支持";
        const auto& item = type.m_pPropertyBegin[*property];
        return line + '\t' + Number(abi::Raw(item.m_shtType)) + '\t' + Number(abi::Raw(item.m_wState)) +
            '\t' + ProbeName(type.m_szName, language) + '\t' + ProbeName(item.m_szName, language);
    }
    if (layout && command) {
        const int ordinal = *command;
        if (!abi::is_supported_lib_format_ver(info->m_dwLibFormatVer) || ordinal < 1 || ordinal > info->m_nDataTypeCount ||
            !info->m_pDataType || !info->m_pBeginCmdInfo)
            return "ERR\t支持库对象类型号无效";
        const auto& type = info->m_pDataType[ordinal - 1];
        if (abi::HasFlag(type.m_dwState, abi::DataTypeState::WindowUnit | abi::DataTypeState::Error) ||
            type.m_nElementCount < 0 || type.m_nElementCount > 65535 || (type.m_nElementCount && !type.m_pElementBegin) ||
            type.m_nCmdCount < 0 || type.m_nCmdCount > info->m_nCmdCount ||
            (type.m_nCmdCount && !type.m_pnCmdsIndex))
            return "ERR\t尚未支持该对象布局";
        std::string members;
        for (int i = 0; i < type.m_nElementCount; ++i) {
            const auto& field = type.m_pElementBegin[i];
            if (field.m_pArySpec && *field.m_pArySpec)
                return "ERR\t尚未支持数组成员";
            members += '\t' + Number(field.m_dtType);
            members += '\t';
            if (!abi::HasFlag(field.m_dwState, abi::ElementState::HasDefaultValue))
                members += '-';
            else if (field.m_dtType == abi::sdt_text) {
                members += field.m_nDefault ? 'x' : '-';
                if (field.m_nDefault) {
                    const auto* bytes = reinterpret_cast<const char*>(field.m_nDefault);
                    constexpr char hex[] = "0123456789abcdef";
                    for (unsigned char byte : easyc::text::DecodeLibraryText(bytes, language)) {
                        members += hex[byte >> 4];
                        members += hex[byte & 15];
                    }
                }
            } else {
                members += Number(static_cast<std::int32_t>(field.m_nDefault));
            }
        }
        int constructor = -1, destructor = -1, copy = -1;
        constexpr abi::CommandState kLifecycleMask =
            abi::CommandState::ObjectCopy | abi::CommandState::ObjectFree | abi::CommandState::ObjectConstruct;
        for (int i = 0; i < type.m_nCmdCount; ++i) {
            const int id = type.m_pnCmdsIndex[i];
            if (id < 0 || id >= info->m_nCmdCount)
                return "ERR\t成员命令号越界";
            const auto& method = info->m_pBeginCmdInfo[id];
            const auto flags = method.m_wState & kLifecycleMask;
            if (flags == abi::CommandState::None)
                continue;
            int& slot = flags == abi::CommandState::ObjectConstruct ? constructor
                      : flags == abi::CommandState::ObjectFree      ? destructor
                      : copy;
            if ((flags != abi::CommandState::ObjectCopy &&
                 flags != abi::CommandState::ObjectFree &&
                 flags != abi::CommandState::ObjectConstruct) ||
                slot >= 0 || (flags != abi::CommandState::ObjectCopy && method.m_nArgCount) ||
                method.m_dtRetValType != abi::sdt_null || method.m_shtCategory >= 0)
                return "ERR\t对象生命周期方法签名无效";
            slot = id;
        }
        return line + '\t' + Number(type.m_nElementCount) + '\t' + Number(constructor) + '\t' + Number(destructor) + '\t' + Number(copy) + members;
    }
    if (command) {
        if (!abi::is_supported_lib_format_ver(info->m_dwLibFormatVer) || info->m_pBeginCmdInfo == nullptr ||
            *command < 0 || *command >= info->m_nCmdCount)
            return "ERR\t库格式不支持或命令号超出范围";
        const auto& entry = info->m_pBeginCmdInfo[*command];
        if (entry.m_nArgCount < 0 || entry.m_nArgCount > 65535 ||
            (entry.m_nArgCount && !entry.m_pBeginArgInfo))
            return "ERR\t支持库命令参数表无效";
        int safeArgCount = entry.m_nArgCount;
        if (safeArgCount > 0) {
            bool argsOk = IsReadableRange(
                entry.m_pBeginArgInfo, static_cast<std::size_t>(safeArgCount) * sizeof(abi::arg_info));
            for (int i = 0; argsOk && i < safeArgCount; ++i) {
                const auto& arg = entry.m_pBeginArgInfo[i];
                if ((arg.m_szName && !IsReadableRange(arg.m_szName, 1)) ||
                    (arg.m_szExplain && !IsReadableRange(arg.m_szExplain, 1))) {
                    argsOk = false;
                }
            }
            if (!argsOk) safeArgCount = 0;
        }
        line += '\t' + Number(entry.m_shtCategory);
        line += '\t' + Number(abi::Raw(entry.m_wState));
        line += '\t' + Number(entry.m_dtRetValType);
        line += '\t' + Number(entry.m_wReserved);
        line += '\t' + Number(safeArgCount);
        if (entry.m_shtCategory < 0) {
            if (info->m_nDataTypeCount < 0 || info->m_nDataTypeCount > 65535 ||
                (info->m_nDataTypeCount && !info->m_pDataType))
                return "ERR\t支持库类型表无效";
            for (int index = 0; index < info->m_nDataTypeCount; ++index) {
                const auto& type = info->m_pDataType[index];
                if (type.m_nCmdCount < 0 || type.m_nCmdCount > info->m_nCmdCount ||
                    (type.m_nCmdCount && !type.m_pnCmdsIndex))
                    return "ERR\t支持库成员命令表无效";
                if (type.m_nCmdCount && std::find(type.m_pnCmdsIndex, type.m_pnCmdsIndex + type.m_nCmdCount,
                                                  *command) != type.m_pnCmdsIndex + type.m_nCmdCount)
                    line += '\t' + Number(index + 1);
            }
        }
        line += easyc::project::BindsMemberEvent(entry) ? "\tevent-args\t" : "\tnamed-args\t";
        line += ProbeName(entry.m_szName, language);
        for (int i = 0; i < safeArgCount; ++i) {
            line += '\t' + Number(entry.m_pBeginArgInfo[i].m_dtType);
            line += '\t' + Number(abi::Raw(entry.m_pBeginArgInfo[i].m_dwState));
            line += '\t' + ProbeName(entry.m_pBeginArgInfo[i].m_szName, language);
        }
    }
    // 不在这里 FreeLibrary：GetNewInf 返回的字符串指向模块数据，读完就随进程退出。
    return line;
}

std::vector<std::string> ReadRequestFile(const wchar_t* path) {
    std::vector<std::string> lines;
    std::ifstream input(std::filesystem::path(path), std::ios::binary);
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (!line.empty())
            lines.push_back(line);
    }
    return lines;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    ::SetConsoleOutputCP(CP_UTF8);
    if (argc >= 2 && argv[1][0] == L'-') {
        return sdkprobe_meta::RunEmitMetaCli(argc, argv);
    }
    if (argc != 3) {
        sdkprobe_meta::PrintUsage();
        return 2;
    }
    const std::vector<std::string> paths = ReadRequestFile(argv[1]);
    std::string output;
    for (const std::string& request : paths) {
        const std::string_view line = request;
        const auto tab = line.find('\t');
        std::optional<int> command;
        bool layout = false;
        bool numericConstant = false;
        bool enumElement = false;
        bool events = false;
        bool typeState = false;
        const std::string_view suffix = tab != std::string_view::npos ? line.substr(tab + 1) : std::string_view{};
        const bool names = tab != std::string_view::npos && suffix == "names";
        const bool attrs = tab != std::string_view::npos && suffix == "attrs";
        const bool attrsFull = tab != std::string_view::npos && suffix == "attrs_full";
        const bool platforms = tab != std::string_view::npos && suffix == "platforms";
        const bool superTemplate = tab != std::string_view::npos && suffix == "super_template";
        std::optional<int> property;
        if (tab != std::string_view::npos && !names && !attrs && !attrsFull && !platforms && !superTemplate) {
            auto field = suffix;
            typeState = field.starts_with("state:");
            if (typeState)
                field.remove_prefix(6);
            events = field.starts_with("events:");
            if (events)
                field.remove_prefix(7);
            numericConstant = field.starts_with("const:");
            if (numericConstant)
                field.remove_prefix(6);
            enumElement = field.starts_with("enum:");
            if (enumElement || field.starts_with("prop:")) {
                field.remove_prefix(5);
                const auto separator = field.find(':');
                int index = 0;
                if (separator != std::string_view::npos) {
                    const auto propSuffix = field.substr(separator + 1);
                    const auto parsed = std::from_chars(propSuffix.data(), propSuffix.data() + propSuffix.size(), index);
                    if (parsed.ec == std::errc{} && parsed.ptr == propSuffix.data() + propSuffix.size() && index >= 0)
                        property = index;
                }
                if (!property) {
                    output += "ERR\t属性号无效\n";
                    continue;
                }
                field = field.substr(0, separator);
            }
            layout = field.starts_with("type:");
            if (layout)
                field.remove_prefix(5);
            int index = 0;
            const auto parsed = std::from_chars(field.data(), field.data() + field.size(), index);
            if (parsed.ec != std::errc{} || parsed.ptr != field.data() + field.size() || index < 0) {
                output += "ERR\t命令号无效\n";
                continue;
            }
            command = index;
        }
        output += ProbeOne(easyc::text::Utf8ToWide(line.substr(0, tab)), command, layout, property, numericConstant,
                           enumElement, events, typeState, names, attrs, attrsFull, platforms, superTemplate);
        output += '\n';
    }
    std::ofstream stream(std::filesystem::path(argv[2]), std::ios::binary | std::ios::trunc);
    if (!stream)
        return 3;
    stream.write(output.data(), static_cast<std::streamsize>(output.size()));
    return 0;
}
