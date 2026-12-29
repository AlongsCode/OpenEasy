#include "source_export.hpp"
#include "easyc/project/core_identity.hpp"

#include <easy_lang/ez_compiler.hpp>
#include <easy_lang/statement_formatter.hpp>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdlib>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <edk/abi.hpp>
#include <edk/form_layout.hpp>
#include <edk/ids.hpp>
#include <edk/lib_package.hpp>
#include "eobjparse/library_identity.hpp"
#include "easyc/command/builtin.hpp"
#include "easyc/program/decode.hpp"
#include "easyc/program/remap.hpp"
#include "easyc/program/statement.hpp"
#include "easyc/program/types.hpp"
#include "easyc/project/entry.hpp"
#include "easyc/project/events.hpp"
#include "easyc/rt/support_library_host.hpp"
#include "easyc/util/library_text.hpp"
#include "easyc/util/text.hpp"
#include "yyjson/yyjson.h"

#if defined(_WIN32)
#include <windows.h>
#endif

namespace easyc::cli {
namespace {

namespace fs = std::filesystem;
using eobjparse::program::Statement;
using eobjparse::sections::Assembly;
using eobjparse::sections::ConstantValue;
using eobjparse::sections::DataType;
using eobjparse::sections::DllCommand;
using eobjparse::sections::Form;
using eobjparse::sections::FormUnit;
using eobjparse::sections::Handler;
using eobjparse::sections::ResourceConstant;
using eobjparse::sections::Variable;

std::string HexId(u32 value) {
    std::ostringstream out;
    out << "0x" << std::uppercase << std::hex << std::setw(8) << std::setfill('0') << value;
    return out.str();
}

std::string LowerAsciiCopy(std::string_view input) {
    std::string out(input);
    for (char& ch : out) {
        if (static_cast<unsigned char>(ch) < 0x80u)
            ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return out;
}

bool ContainsIgnoreAsciiCase(std::string_view haystack, std::string_view needleLower) {
    if (needleLower.empty())
        return true;
    const std::string hayLower = LowerAsciiCopy(haystack);
    return hayLower.find(needleLower) != std::string::npos;
}

std::optional<u32> ParseFilterId(std::string_view spec) {
    if (spec.empty())
        return std::nullopt;
    int base = 10;
    if (spec.size() > 2 && spec[0] == '0' && (spec[1] == 'x' || spec[1] == 'X')) {
        spec.remove_prefix(2);
        base = 16;
    }
    u32 value = 0;
    const auto [ptr, ec] = std::from_chars(spec.data(), spec.data() + spec.size(), value, base);
    if (ec == std::errc{} && ptr == spec.data() + spec.size())
        return value;
    return std::nullopt;
}

std::string TargetKindName(const eobjparse::sections::SystemInfo* sys) {
    if (!sys)
        return "未知";
    switch (sys->target) {
        case eobjparse::sections::CompileTarget::WindowsForm: return "Windows窗口程序";
        case eobjparse::sections::CompileTarget::WindowsConsole: return "Windows控制台程序";
        case eobjparse::sections::CompileTarget::WindowsDll: return "Windows动态链接库";
        case eobjparse::sections::CompileTarget::WindowsModule: return "Windows易语言模块";
        case eobjparse::sections::CompileTarget::LinuxConsole: return "Linux控制台程序";
        case eobjparse::sections::CompileTarget::LinuxModule: return "Linux易语言模块";
        default: return "未知(" + std::to_string(static_cast<unsigned>(sys->target)) + ")";
    }
}

std::string FormatCharsetLabel(text::Charset charset) {
    return charset == text::Charset::Utf8 ? "UTF-8" : "GBK";
}

std::string AssemblyKindName(const Assembly& a) {
    if (a.IsClass()) return "类";
    if (a.IsWindow()) return "窗口程序集";
    return "程序集";
}

std::string FormatArrayDims(const Variable& v) {
    if (v.dimensions == 0)
        return {};
    std::string out;
    for (std::size_t i = 0; i < v.arrayBounds.size(); ++i) {
        if (i != 0)
            out += ",";
        out += std::to_string(v.arrayBounds[i]);
    }
    if (out.empty())
        out = "0";
    return out;
}

std::string QuoteEasyText(std::string_view text) {
    return easy_lang::quote_easy_text_literal(text, /*prefer_smart_quotes=*/false);
}

std::string FormatConstant(const ResourceConstant& c, bool preview = false) {
    switch (c.decodedValue.kind) {
        case ConstantValue::Kind::Text: {
            std::string t = c.decodedValue.text;
            if (preview && t.size() > 160) {
                size_t end = 160;
                while (end && (static_cast<unsigned char>(t[end]) & 0xc0) == 0x80) --end;
                t.resize(end);
                t += "...";
            }
            return QuoteEasyText(t);
        }
        case ConstantValue::Kind::Number: {
            std::ostringstream oss;
            oss << std::setprecision(15) << c.decodedValue.number;
            return oss.str();
        }
        case ConstantValue::Kind::Boolean:
            return c.decodedValue.booleanRaw != 0 ? "真" : "假";
        case ConstantValue::Kind::UInt64:
            return std::to_string(c.decodedValue.uint64Value);
        case ConstantValue::Kind::Binary:
            return "<二进制 " + std::to_string(c.decodedValue.binary.size()) + " 字节>";
        case ConstantValue::Kind::Empty:
            return "";
        default:
            return "<原始 " + std::to_string(c.rawValue.size()) + " 字节>";
    }
}

std::string ResourceKindName(edk::ids::ResourceKind kind) {
    switch (kind) {
        case edk::ids::ResourceKind::Constant: return "常量";
        case edk::ids::ResourceKind::Picture: return "图片";
        case edk::ids::ResourceKind::Sound: return "声音";
        default: return "资源";
    }
}

// 按需懒加载支持库元数据（仅在 Win32 同位宽进程内直接 GetNewInf，只加载源码实际引用的库）。
class LazySdkMetadata {
public:
    explicit LazySdkMetadata(const ExportProjectView& view,
                             bool allowLegacyCoreFallback = false,
                             const std::string& toolchainOverride = {})
        : view_(view), allowLegacyCoreFallback_(allowLegacyCoreFallback) {
        if (!view.model)
            return;
        if (!allowLegacyCoreFallback && !project::RuntimeError(*view.model).empty())
            return;
        const std::size_t n = view.model->libraries.size();
        attempted_.assign(n, false);
        infos_.assign(n, nullptr);
#if defined(_WIN32) && !defined(_WIN64)
        handles_.assign(n, nullptr);
        if (!toolchainOverride.empty()) {
            libDir_ = edk::pkg::resolve_preferred_lib_dir(
                fs::absolute(text::Utf8ToWide(toolchainOverride)), "win32");
        } else {
            const std::string dirUtf8 = rt::FindSupportLibraryDirectory();
            if (!dirUtf8.empty())
                libDir_ = fs::path(text::Utf8ToWide(dirUtf8));
        }
        if (!view.sourcePath.empty())
            sourceDir_ = fs::path(text::Utf8ToWide(view.sourcePath)).parent_path();
#endif
    }

    ~LazySdkMetadata() {
#if defined(_WIN32) && !defined(_WIN64)
        for (HMODULE h : handles_) {
            if (h != nullptr)
                ::FreeLibrary(h);
        }
#endif
    }

    LazySdkMetadata(const LazySdkMetadata&) = delete;
    LazySdkMetadata& operator=(const LazySdkMetadata&) = delete;

    const edk::abi::lib_info* InfoForSlot(std::size_t slot) {
        if (!view_.model || slot >= infos_.size())
            return nullptr;
        if (attempted_[slot])
            return infos_[slot];
        attempted_[slot] = true;
#if defined(_WIN32) && !defined(_WIN64)
        const auto& desc = view_.model->libraries[slot];
        fs::path name = text::Utf8ToWide(desc.file);
        if (name.empty() || name != name.filename())
            return nullptr;
        const bool legacyCore =
            slot == 0 && allowLegacyCoreFallback_ && project::IsCoreDescriptor(desc) && !project::IsErt(desc);
        const std::string query = legacyCore ? std::string("ert.fne") : desc.file;
        fs::path path = libDir_.empty()
            ? fs::path{}
            : edk::pkg::find_fne_in_root(libDir_, query, "win32");
        std::error_code ec;
        if (slot && (path.empty() || !fs::is_regular_file(path, ec)) && !sourceDir_.empty()) {
            path = edk::pkg::find_fne_in_root(sourceDir_, query, "win32");
            if (path.empty() || !fs::is_regular_file(path, ec))
                path = edk::pkg::find_fne_in_root(sourceDir_ / L"libs", query, "win32");
        }
        if (path.empty() || !fs::is_regular_file(path, ec))
            return nullptr;
        HMODULE mod = ::LoadLibraryExW(fs::absolute(path, ec).c_str(), nullptr,
                                       LOAD_WITH_ALTERED_SEARCH_PATH);
        if (!mod)
            return nullptr;
        auto getInfo = reinterpret_cast<edk::abi::pfn_get_lib_info_t>(
            ::GetProcAddress(mod, edk::abi::kFuncNameGetLibInfo));
        const edk::abi::lib_info* info = getInfo ? getInfo() : nullptr;
        const bool validIdentity =
            info && edk::abi::is_supported_lib_format_ver(info->m_dwLibFormatVer) && info->m_szGuid &&
            (legacyCore
                 ? eobjparse::library_identity::matches(info->m_szGuid, edk::abi::kErtLibraryGuid)
                 : (eobjparse::library_identity::same(desc.file, desc.guid, desc.file, info->m_szGuid) &&
                    (slot != 0 ||
                     project::CheckCoreIdentity(desc, info->m_szGuid,
                                                info->m_nMajorVersion, info->m_nMinorVersion).empty())));
        if (!validIdentity) {
            ::FreeLibrary(mod);
            return nullptr;
        }
        handles_[slot] = mod;
        infos_[slot] = info;
#endif
        return infos_[slot];
    }

    const edk::abi::lib_data_type_info* DataTypeInfo(u32 typeId, edk::abi::LibLanguage* outLang = nullptr) {
        if ((typeId & edk::abi::kDataTypeSystemMask) != 0)
            return nullptr;
        const u32 lib = (typeId & ~0x20000000u) >> 16;
        const u32 idx = typeId & 0xFFFFu;
        if (!lib || !idx)
            return nullptr;
        const auto* info = InfoForSlot(lib - 1);
        if (!info || !info->m_pDataType || static_cast<int>(idx) > info->m_nDataTypeCount)
            return nullptr;
        if (outLang)
            *outLang = info->m_nLanguage;
        return &info->m_pDataType[idx - 1];
    }

    easy_lang::ResolvedCommandDisplay CommandDisplay(u16 library, u32 command) {
        if (const auto* builtin = command::FindBuiltinCommand(library, command))
            return {std::string(builtin->name), builtin->reserved, true};
        if (const auto* info = InfoForSlot(library)) {
            if (info->m_pBeginCmdInfo && info->m_nCmdCount > 0 &&
                command < static_cast<u32>(info->m_nCmdCount)) {
                const auto& cmd = info->m_pBeginCmdInfo[command];
                std::string name;
                if (cmd.m_szName && *cmd.m_szName)
                    name = text::DecodeLibraryText(cmd.m_szName, info->m_nLanguage);
                if (name.empty())
                    name = "库" + std::to_string(library) + "_命令" + std::to_string(command);
                const std::uint16_t syntaxKey = cmd.m_wReserved < 0x8000u ? cmd.m_wReserved : 0u;
                return {std::move(name), syntaxKey, true};
            }
        }
        return {"库" + std::to_string(library) + "_命令" + std::to_string(command), 0u, false};
    }

    std::string TypeName(u32 typeId) {
        if (typeId == 0)
            return {};
        const bool isArrayFlag = (typeId & 0x20000000u) != 0 && (typeId & edk::abi::kDataTypeSystemMask) == 0;
        const u32 baseId = isArrayFlag ? (typeId & ~0x20000000u) : typeId;
        if (const std::string_view builtin = program::BuiltinTypeName(baseId); !builtin.empty())
            return std::string(builtin);
        if (view_.model) {
            for (const auto& dt : view_.model->dataTypes)
                if (dt.id == baseId && !dt.name.empty())
                    return dt.name;
            if (const auto* asmObj = view_.model->FindAssembly(baseId))
                if (!asmObj->name.empty())
                    return asmObj->name;
        }
        edk::abi::LibLanguage lang{};
        if (const auto* dt = DataTypeInfo(baseId, &lang)) {
            if (dt->m_szName && *dt->m_szName)
                return text::DecodeLibraryText(dt->m_szName, lang);
        }
        return HexId(typeId);
    }

    std::string LibraryConstantName(u32 encodedId) {
        const u32 slot1Based = encodedId & 0xFFFFu;
        const u32 ordinal1Based = (encodedId >> 16) & 0xFFFFu;
        if (slot1Based && ordinal1Based) {
            if (const auto* info = InfoForSlot(slot1Based - 1)) {
                if (info->m_pLibConst && static_cast<int>(ordinal1Based) <= info->m_nLibConstCount) {
                    const char* raw = info->m_pLibConst[ordinal1Based - 1].m_szName;
                    if (raw && *raw)
                        return "#" + text::DecodeLibraryText(raw, info->m_nLanguage);
                }
            }
        }
        return "#库常量_" + HexId(encodedId);
    }

    std::string SdkElementName(u32 ownerTypeId, u32 elemId1Based) {
        edk::abi::LibLanguage lang{};
        if (const auto* dt = DataTypeInfo(ownerTypeId, &lang)) {
            const std::string typeName =
                (dt->m_szName && *dt->m_szName) ? text::DecodeLibraryText(dt->m_szName, lang) : HexId(ownerTypeId);
            if (dt->m_pElementBegin && elemId1Based > 0 &&
                static_cast<int>(elemId1Based) <= dt->m_nElementCount) {
                const char* raw = dt->m_pElementBegin[elemId1Based - 1].m_szName;
                if (raw && *raw)
                    return "#" + typeName + "." + text::DecodeLibraryText(raw, lang);
            }
            return "#" + typeName + ".成员" + std::to_string(elemId1Based);
        }
        return "#枚举_" + HexId(ownerTypeId) + "." + std::to_string(elemId1Based);
    }

    easy_lang::ResolvedMemberDisplay PropertyOrElementDisplay(u32 ownerTypeId, u32 index1Based) {
        edk::abi::LibLanguage lang{};
        if (const auto* dt = DataTypeInfo(ownerTypeId, &lang)) {
            if (dt->m_pPropertyBegin && index1Based > 0 &&
                static_cast<int>(index1Based) <= dt->m_nPropertyCount) {
                const auto& prop = dt->m_pPropertyBegin[index1Based - 1];
                if (prop.m_szName && *prop.m_szName)
                    return {text::DecodeLibraryText(prop.m_szName, lang), 0u};
            }
            if (dt->m_pElementBegin && index1Based > 0 &&
                static_cast<int>(index1Based) <= dt->m_nElementCount) {
                const auto& elem = dt->m_pElementBegin[index1Based - 1];
                if (elem.m_szName && *elem.m_szName) {
                    u32 valueType = elem.m_dtType;
                    if (valueType != 0u &&
                        (valueType & edk::abi::kDataTypeSystemMask) == 0u &&
                        ((valueType & ~0x20000000u) >> 16) == 0u) {
                        const u32 lib = (ownerTypeId & ~0x20000000u) >> 16;
                        valueType |= (lib << 16);
                    }
                    return {text::DecodeLibraryText(elem.m_szName, lang), valueType};
                }
            }
        }
        return {};
    }

    std::string LibraryQualifier(std::size_t slot) const {
        if (!view_.model || slot >= view_.model->libraries.size())
            return {};
        const auto& desc = view_.model->libraries[slot];
        const std::string_view raw = !desc.file.empty() ? std::string_view(desc.file) : std::string_view(desc.name);
        const std::string_view st = eobjparse::library_identity::stem(raw);
        if (!st.empty())
            return std::string(st);
        return {};
    }

    static bool IsCoreSyntaxCommand(u16 library, u32 command, u16 syntaxKey) noexcept {
        if (syntaxKey != 0u)
            return true;
        if (library != 0u)
            return false;
        if (command <= 13u)
            return true;
        if (command >= 15u && command <= 21u)
            return true;
        if (command >= 38u && command <= 47u)
            return true;
        if (command == 52u || command == 53u)
            return true;
        if (command == 745u || command == 746u || command == 750u || command == 751u)
            return true;
        if (command >= 753u && command <= 757u)
            return true;
        return false;
    }

    bool IsGlobalCommand(u16 library, u32 command) {
        if (const auto* info = InfoForSlot(library)) {
            if (info->m_pBeginCmdInfo && info->m_nCmdCount > 0 &&
                command < static_cast<u32>(info->m_nCmdCount)) {
                return info->m_pBeginCmdInfo[command].m_shtCategory != -1;
            }
        }
        return false;
    }

    bool HasGlobalCommand(std::string_view nameUtf8) {
        if (nameUtf8.empty())
            return false;
        EnsureGlobalIndexes();
        const auto it = globalCmdsByLow_.find(LowerAsciiCopy(nameUtf8));
        return it != globalCmdsByLow_.end() && !it->second.empty();
    }

    bool HasOtherGlobalCommand(u16 slot, u32 cmdId, std::string_view nameUtf8) {
        if (nameUtf8.empty())
            return false;
        EnsureGlobalIndexes();
        const auto it = globalCmdsByLow_.find(LowerAsciiCopy(nameUtf8));
        if (it == globalCmdsByLow_.end())
            return false;
        for (const auto& [s, c] : it->second) {
            if (s != slot || c != cmdId)
                return true;
        }
        return false;
    }

    bool HasOtherLibraryConst(u32 encodedId, std::string_view nameUtf8) {
        if (nameUtf8.empty())
            return false;
        EnsureGlobalIndexes();
        const auto it = libConstsByLow_.find(LowerAsciiCopy(nameUtf8));
        if (it == libConstsByLow_.end())
            return false;
        for (u32 other : it->second) {
            if (other != encodedId)
                return true;
        }
        return false;
    }

private:
    void EnsureGlobalIndexes() {
        if (globalIndexesBuilt_ || !view_.model)
            return;
        globalIndexesBuilt_ = true;
        const std::size_t n = view_.model->libraries.size();
        for (std::size_t slot = 0; slot < n; ++slot) {
            const auto* info = InfoForSlot(slot);
            if (!info)
                continue;
            if (info->m_pBeginCmdInfo && info->m_nCmdCount > 0) {
                for (int i = 0; i < info->m_nCmdCount; ++i) {
                    const auto& cmd = info->m_pBeginCmdInfo[i];
                    if (cmd.m_shtCategory == -1 || cmd.is_hidden() || cmd.is_error())
                        continue;
                    if (cmd.m_szName && *cmd.m_szName) {
                        const std::string nm = text::DecodeLibraryText(cmd.m_szName, info->m_nLanguage);
                        if (!nm.empty())
                            globalCmdsByLow_[LowerAsciiCopy(nm)].emplace_back(static_cast<u16>(slot), static_cast<u32>(i));
                    }
                    if (cmd.m_szEgName && *cmd.m_szEgName) {
                        const std::string eg = text::DecodeLibraryText(cmd.m_szEgName, info->m_nLanguage);
                        if (!eg.empty())
                            globalCmdsByLow_[LowerAsciiCopy(eg)].emplace_back(static_cast<u16>(slot), static_cast<u32>(i));
                    }
                }
            }
            if (info->m_pLibConst && info->m_nLibConstCount > 0) {
                for (int i = 0; i < info->m_nLibConstCount; ++i) {
                    const auto& c = info->m_pLibConst[i];
                    const u32 encoded = (static_cast<u32>(i + 1) << 16) | static_cast<u32>(slot + 1);
                    if (c.m_szName && *c.m_szName) {
                        const std::string nm = text::DecodeLibraryText(c.m_szName, info->m_nLanguage);
                        if (!nm.empty())
                            libConstsByLow_[LowerAsciiCopy(nm)].push_back(encoded);
                    }
                    if (c.m_szEgName && *c.m_szEgName) {
                        const std::string eg = text::DecodeLibraryText(c.m_szEgName, info->m_nLanguage);
                        if (!eg.empty())
                            libConstsByLow_[LowerAsciiCopy(eg)].push_back(encoded);
                    }
                }
            }
        }
    }

    const ExportProjectView& view_;
    bool allowLegacyCoreFallback_ = false;
    bool globalIndexesBuilt_ = false;
    std::vector<bool> attempted_;
    std::vector<const edk::abi::lib_info*> infos_;
    std::unordered_map<std::string, std::vector<std::pair<u16, u32>>> globalCmdsByLow_;
    std::unordered_map<std::string, std::vector<u32>> libConstsByLow_;
#if defined(_WIN32) && !defined(_WIN64)
    std::vector<HMODULE> handles_;
    fs::path libDir_;
    fs::path sourceDir_;
#endif
};

// 符号索引（变量/成员/子程序/DLL/资源常量/窗体与组件）
struct SymbolTable {
    std::map<u32, std::string> names;         // 声明 ID -> 名称
    std::map<u32, std::string> handlers;      // 子程序 ID -> 名称
    std::map<u32, std::string> dllCommands;   // DLL 命令 ID -> 名称
    std::map<u32, std::string> constants;     // 资源常量 ID -> 名称
    std::map<u32, std::string> unitsByLow24;  // (unit/form id & 0xFFFFFF) -> 名称
    std::map<u32, u32> formUnitTypes;         // unit/form id -> dataType
    std::map<u32, u32> symbolTypes;           // 声明/组件 ID -> dataType
    std::unordered_set<u32> implicitFormRoots;// 匿名根窗口组件 ID (units[0] 且名称为空)
    std::unordered_map<u32, const Handler*> handlerById;
    std::unordered_map<u32, const Assembly*> assemblyById;
    std::unordered_map<u32, const DllCommand*> dllById;
    std::unordered_map<std::string, std::vector<const Handler*>> callableHandlersByLow;
    std::unordered_map<u32, std::unordered_set<std::string>> asmHandlerNamesLow;
    std::unordered_set<std::string> localDllNamesLow;
    std::unordered_set<std::string> importedDllNamesLow;
    std::unordered_set<std::string> projectConstNamesLow;
    const eobjparse::sections::ModuleRecords* modules = nullptr;

    std::optional<std::size_t> FindModuleIndexForId(u32 id) const noexcept {
        if (!modules || !modules->present || modules->modules.empty())
            return std::nullopt;
        const u32 low = edk::ids::Low24(id);
        for (std::size_t i = 0; i < modules->modules.size(); ++i) {
            for (const auto& r : modules->modules[i].ranges) {
                const u32 start = edk::ids::Low24(r.id);
                if (low >= start && low - start < r.count)
                    return i;
            }
        }
        return std::nullopt;
    }

    std::string ModuleQualifierForIndex(std::size_t idx) const {
        if (!modules || idx >= modules->modules.size())
            return {};
        const auto& rec = modules->modules[idx];
        if (!rec.name.empty())
            return rec.name;
        std::string_view p = rec.path;
        if (const std::size_t slash = p.find_last_of("/\\"); slash != std::string_view::npos)
            p.remove_prefix(slash + 1u);
        if (!p.empty() && p.front() == '$')
            p.remove_prefix(1u);
        if (p.size() > 3u && LowerAsciiCopy(p.substr(p.size() - 3u)) == ".ec")
            p.remove_suffix(3u);
        else if (p.size() > 4u && LowerAsciiCopy(p.substr(p.size() - 4u)) == ".epk")
            p.remove_suffix(4u);
        return std::string(p);
    }

    void Populate(const ExportProjectView& view) {
        modules = view.modules;
        const auto* model = view.model;
        if (!model)
            return;
        auto addName = [&](u32 id, const std::string& name) {
            if (id != 0 && !name.empty())
                names.emplace(id, name);
        };
        auto addType = [&](u32 id, u32 type) {
            if (id != 0 && type != 0)
                symbolTypes.emplace(id, type);
        };
        for (const auto& g : model->globals) {
            addName(g.id, g.name);
            addType(g.id, g.type);
        }
        for (const auto& dt : model->dataTypes) {
            addName(dt.id, dt.name);
            for (const auto& m : dt.memberList) {
                addName(m.id, m.name);
                addType(m.id, m.type);
            }
        }
        for (const auto& a : model->assemblies) {
            assemblyById.emplace(a.id, &a);
            addName(a.id, a.name);
            for (const auto& v : a.variableList) {
                addName(v.id, v.name);
                addType(v.id, v.type);
            }
        }
        for (const auto& h : model->handlers) {
            handlerById.emplace(h.id, &h);
            const std::string display = h.name.empty() ? HexId(h.id) : h.name;
            handlers.emplace(h.id, display);
            addName(h.id, display);
            if (!h.name.empty()) {
                const std::string low = LowerAsciiCopy(h.name);
                asmHandlerNamesLow[h.assembly].insert(low);
                if (const auto ait = assemblyById.find(h.assembly);
                    ait != assemblyById.end() && ait->second && !ait->second->IsClass()) {
                    callableHandlersByLow[low].push_back(&h);
                }
            }
            for (const auto& p : h.argumentVariables) {
                addName(p.id, p.name);
                addType(p.id, p.type);
            }
            for (const auto& l : h.localVariables) {
                addName(l.id, l.name);
                addType(l.id, l.type);
            }
        }
        for (const auto& d : model->dllCommands) {
            dllById.emplace(d.id, &d);
            const std::string display = d.name.empty() ? HexId(d.id) : d.name;
            dllCommands.emplace(d.id, display);
            addName(d.id, display);
            if (!d.name.empty()) {
                if (d.IsHidden())
                    importedDllNamesLow.insert(LowerAsciiCopy(d.name));
                else
                    localDllNamesLow.insert(LowerAsciiCopy(d.name));
            }
        }
        if (view.resource) {
            for (const auto& c : view.resource->constants) {
                if (!c.name.empty()) {
                    constants.emplace(c.id, c.name);
                    addName(c.id, c.name);
                    if (!c.hidden)
                        projectConstNamesLow.insert(LowerAsciiCopy(c.name));
                }
            }
            for (const auto& f : view.resource->forms) {
                const std::string fname = f.name.empty() ? HexId(f.id) : f.name;
                unitsByLow24.emplace(f.id & 0x00FFFFFFu, fname);
                if (!f.units.empty()) {
                    formUnitTypes.emplace(f.id, f.units.front().dataType);
                    addType(f.id, f.units.front().dataType);
                }
                for (std::size_t idx = 0; idx < f.units.size(); ++idx) {
                    const auto& u = f.units[idx];
                    if (idx == 0 && u.name.empty()) {
                        implicitFormRoots.insert(u.id);
                        if (!f.name.empty())
                            unitsByLow24.emplace(u.id & 0x00FFFFFFu, f.name);
                    } else {
                        const std::string uname = u.name.empty() ? HexId(u.id) : u.name;
                        unitsByLow24.emplace(u.id & 0x00FFFFFFu, uname);
                    }
                    formUnitTypes.emplace(u.id, u.dataType);
                    addType(u.id, u.dataType);
                }
                for (const auto& m : f.menus) {
                    const std::string mname = m.name.empty() ? HexId(m.id) : m.name;
                    unitsByLow24.emplace(m.id & 0x00FFFFFFu, mname);
                    formUnitTypes.emplace(m.id, m.dataType);
                    addType(m.id, m.dataType);
                }
            }
        }
        if (view.savedNames) {
            for (const auto& entry : view.savedNames->savedNames)
                addName(entry.id, entry.name);
        }
    }

    const std::string* FindName(u32 id) const {
        if (auto it = names.find(id); it != names.end())
            return &it->second;
        return nullptr;
    }

    const std::string* FindUnit(u32 id) const {
        if (auto it = unitsByLow24.find(id & 0x00FFFFFFu); it != unitsByLow24.end())
            return &it->second;
        return nullptr;
    }

    u32 FindType(u32 id) const {
        if (auto it = symbolTypes.find(id); it != symbolTypes.end())
            return it->second;
        return 0u;
    }

    bool IsImplicitFormRoot(u32 id) const {
        return implicitFormRoots.contains(id);
    }
};

struct RenderedHandler {
    const Handler* handler = nullptr;
    const Assembly* assembly = nullptr;
    std::string signature;
    std::vector<easy_lang::FormattedLine> lines;
    std::string decodeError;
};

class EasyclFormatResolver final : public easy_lang::StatementFormatResolver {
public:
    EasyclFormatResolver(LazySdkMetadata& sdk, const SymbolTable& symbols)
        : sdk_(sdk), symbols_(symbols) {}

    void SetCurrentAssembly(u32 asmId) const noexcept { curAsmId_ = asmId; }

    easy_lang::ResolvedCommandDisplay resolve_command(
        std::uint16_t library_slot,
        std::uint32_t command_id,
        bool has_receiver) const override {
        auto disp = sdk_.CommandDisplay(library_slot, command_id);
        if (!has_receiver && disp.found && !disp.name.empty() &&
            !LazySdkMetadata::IsCoreSyntaxCommand(library_slot, command_id, disp.syntax_key) &&
            sdk_.IsGlobalCommand(library_slot, command_id)) {
            const std::string low = LowerAsciiCopy(disp.name);
            bool conflict = sdk_.HasOtherGlobalCommand(library_slot, command_id, disp.name) ||
                            symbols_.localDllNamesLow.contains(low) ||
                            symbols_.importedDllNamesLow.contains(low);
            if (!conflict && curAsmId_ != 0u) {
                if (const auto ait = symbols_.asmHandlerNamesLow.find(curAsmId_);
                    ait != symbols_.asmHandlerNamesLow.end() && ait->second.contains(low)) {
                    conflict = true;
                }
            }
            if (!conflict) {
                if (const auto hit = symbols_.callableHandlersByLow.find(low);
                    hit != symbols_.callableHandlersByLow.end()) {
                    for (const auto* h : hit->second) {
                        const auto oit = symbols_.assemblyById.find(h->assembly);
                        const Assembly* owner = (oit != symbols_.assemblyById.end()) ? oit->second : nullptr;
                        auto modIdx = symbols_.FindModuleIndexForId(h->id);
                        if (!modIdx && owner)
                            modIdx = symbols_.FindModuleIndexForId(owner->id);
                        const bool imp = modIdx.has_value() || (owner && owner->name == "__HIDDEN_TEMP_MOD__");
                        const bool winPriv = !imp && owner && owner->IsWindow() && !h->IsPublic();
                        if (!winPriv) {
                            conflict = true;
                            break;
                        }
                    }
                }
            }
            if (conflict) {
                const std::string qual = sdk_.LibraryQualifier(library_slot);
                if (!qual.empty())
                    return {qual + "::" + disp.name, 0u, true};
            }
        }
        return disp;
    }

    std::string resolve_symbol(std::uint32_t id) const override {
        if (const auto* found = symbols_.FindName(id))
            return *found;
        if (const auto* unit = symbols_.FindUnit(id))
            return *unit;
        return HexId(id);
    }

    std::string resolve_unit_or_form(std::uint32_t id) const override {
        return resolve_symbol(id);
    }

    std::string resolve_member(std::uint32_t owner_type, std::uint32_t member_id) const override {
        return resolve_property(owner_type, member_id).name;
    }

    easy_lang::ResolvedMemberDisplay resolve_property(
        std::uint32_t owner_type, std::uint32_t member_id) const override {
        if ((member_id & 0x0F000000u) == 0x06000000u) {
            if (const auto* unit = symbols_.FindUnit(member_id))
                return {*unit, symbols_.FindType(member_id)};
            return {"组件_" + HexId(member_id), 0u};
        }
        if ((member_id & 0xFF000000u) != 0u) {
            if (const auto* name = symbols_.FindName(member_id))
                return {*name, symbols_.FindType(member_id)};
        }
        u32 ownerType = owner_type;
        if ((owner_type & 0xF0000000u) == 0x50000000u) {
            if (auto it = symbols_.formUnitTypes.find(owner_type); it != symbols_.formUnitTypes.end())
                ownerType = it->second;
        }
        if (auto prop = sdk_.PropertyOrElementDisplay(ownerType, member_id); !prop.name.empty())
            return prop;
        if ((owner_type & 0xF0000000u) == 0x50000000u || (owner_type & 0xC0000000u) == 0u)
            return {"属性" + std::to_string(member_id), 0u};
        return {"成员_" + HexId(member_id), 0u};
    }

    std::string resolve_constant(std::uint32_t const_id) const override {
        if (auto it = symbols_.constants.find(const_id); it != symbols_.constants.end())
            return it->second;
        if (const auto* name = symbols_.FindName(const_id))
            return *name;
        return "常量_" + HexId(const_id);
    }

    std::string resolve_library_constant(std::uint32_t encoded_id) const override {
        std::string nm = sdk_.LibraryConstantName(encoded_id);
        if (nm.size() > 1u && nm.front() == '#') {
            const std::string_view bare = std::string_view(nm).substr(1u);
            const u32 slot1 = encoded_id & 0xFFFFu;
            if (slot1 > 0u &&
                (symbols_.projectConstNamesLow.contains(LowerAsciiCopy(bare)) ||
                 sdk_.HasOtherLibraryConst(encoded_id, bare))) {
                const std::string qual = sdk_.LibraryQualifier(slot1 - 1u);
                if (!qual.empty())
                    return "#" + qual + "::" + std::string(bare);
            }
        }
        return nm;
    }

    std::string resolve_sdk_type_element(std::uint32_t owner_type, std::uint32_t elem_id) const override {
        return sdk_.SdkElementName(owner_type, elem_id);
    }

    std::string resolve_handler(std::uint32_t handler_id) const override {
        if (const auto hit = symbols_.handlerById.find(handler_id);
            hit != symbols_.handlerById.end() && hit->second && !hit->second->name.empty()) {
            const Handler* h = hit->second;
            const auto oit = symbols_.assemblyById.find(h->assembly);
            const Assembly* owner = (oit != symbols_.assemblyById.end()) ? oit->second : nullptr;
            if (!owner || owner->IsClass())
                return h->name;

            auto modIdx = symbols_.FindModuleIndexForId(h->id);
            if (!modIdx)
                modIdx = symbols_.FindModuleIndexForId(owner->id);
            const bool imported = modIdx.has_value() || owner->name == "__HIDDEN_TEMP_MOD__";
            const std::string qual = imported
                ? (modIdx ? symbols_.ModuleQualifierForIndex(*modIdx) : std::string{})
                : owner->name;

            const std::string low = LowerAsciiCopy(h->name);
            const bool sameAsm = (curAsmId_ != 0u && h->assembly == curAsmId_);
            bool needsQual = sdk_.HasGlobalCommand(h->name);
            if (!needsQual && !sameAsm && curAsmId_ != 0u) {
                if (const auto ait = symbols_.asmHandlerNamesLow.find(curAsmId_);
                    ait != symbols_.asmHandlerNamesLow.end() && ait->second.contains(low)) {
                    needsQual = true;
                }
            }
            if (!needsQual && !sameAsm &&
                (symbols_.localDllNamesLow.contains(low) || symbols_.importedDllNamesLow.contains(low))) {
                needsQual = true;
            }
            if (!needsQual && !sameAsm) {
                if (const auto cit = symbols_.callableHandlersByLow.find(low);
                    cit != symbols_.callableHandlersByLow.end()) {
                    const bool hWinPriv = !imported && owner->IsWindow() && !h->IsPublic();
                    for (const auto* h2 : cit->second) {
                        if (h2->id == h->id)
                            continue;
                        const auto o2it = symbols_.assemblyById.find(h2->assembly);
                        const Assembly* o2 = (o2it != symbols_.assemblyById.end()) ? o2it->second : nullptr;
                        auto mod2 = symbols_.FindModuleIndexForId(h2->id);
                        if (!mod2 && o2)
                            mod2 = symbols_.FindModuleIndexForId(o2->id);
                        if (modIdx && mod2 && *modIdx == *mod2)
                            continue;
                        const bool h2Imp = mod2.has_value() || (o2 && o2->name == "__HIDDEN_TEMP_MOD__");
                        const bool h2WinPriv = !h2Imp && o2 && o2->IsWindow() && !h2->IsPublic();
                        if (!h2WinPriv || hWinPriv) {
                            needsQual = true;
                            break;
                        }
                    }
                }
            }
            if (needsQual && !qual.empty())
                return qual + "::" + h->name;
            return h->name;
        }
        if (auto it = symbols_.handlers.find(handler_id); it != symbols_.handlers.end())
            return it->second;
        if (const auto* name = symbols_.FindName(handler_id))
            return *name;
        return "子程序_" + HexId(handler_id);
    }

    std::string resolve_dll_command(std::uint32_t dll_id) const override {
        if (const auto dit = symbols_.dllById.find(dll_id);
            dit != symbols_.dllById.end() && dit->second && !dit->second->name.empty()) {
            const DllCommand* d = dit->second;
            if (d->IsHidden()) {
                if (const auto modIdx = symbols_.FindModuleIndexForId(d->id)) {
                    const std::string low = LowerAsciiCopy(d->name);
                    bool needsQual = symbols_.localDllNamesLow.contains(low) || sdk_.HasGlobalCommand(d->name);
                    if (!needsQual && curAsmId_ != 0u) {
                        if (const auto ait = symbols_.asmHandlerNamesLow.find(curAsmId_);
                            ait != symbols_.asmHandlerNamesLow.end() && ait->second.contains(low)) {
                            needsQual = true;
                        }
                    }
                    if (!needsQual) {
                        if (const auto cit = symbols_.callableHandlersByLow.find(low);
                            cit != symbols_.callableHandlersByLow.end() && !cit->second.empty()) {
                            needsQual = true;
                        }
                    }
                    if (needsQual) {
                        const std::string qual = symbols_.ModuleQualifierForIndex(*modIdx);
                        if (!qual.empty())
                            return qual + "::" + d->name;
                    }
                }
            }
            return d->name;
        }
        if (auto it = symbols_.dllCommands.find(dll_id); it != symbols_.dllCommands.end())
            return it->second;
        if (const auto* name = symbols_.FindName(dll_id))
            return *name;
        return "DLL命令_" + HexId(dll_id);
    }

    bool is_json_command(std::uint16_t library_slot, std::uint32_t command_id,
                         std::string* out_kind) const override {
        if (library_slot == 0u && command_id == 750u) {
            if (out_kind) *out_kind = "object";
            return true;
        }
        if (library_slot == 0u && command_id == 751u) {
            if (out_kind) *out_kind = "array";
            return true;
        }
        return false;
    }

    std::uint32_t resolve_symbol_type(std::uint32_t id) const override {
        return symbols_.FindType(id);
    }

    bool is_implicit_form_root(std::uint32_t id) const override {
        return symbols_.IsImplicitFormRoot(id);
    }

private:
    LazySdkMetadata& sdk_;
    const SymbolTable& symbols_;
    mutable u32 curAsmId_ = 0u;
};

easy_lang::StatementFormatOptions SourceViewFormatOptions() {
    easy_lang::StatementFormatOptions opts;
    opts.use_fullwidth_assign = false;
    opts.use_fullwidth_operators = false;
    opts.use_fullwidth_comma = false;
    opts.dot_control_keywords = false;
    opts.prefer_smart_quotes = false;
    opts.indent_blocks = true;
    opts.indent_unit = "    ";
    opts.base_indent_level = 0;
    opts.preserve_comment_prefix = true;
    opts.emit_blank_lines = true;
    opts.include_masked = true;
    opts.double_high_precision = false;
    opts.space_before_index = false;
    opts.close_unclosed_blocks = false;
    return opts;
}

easy_lang::StatementFormatOptions EzExportFormatOptions() {
    easy_lang::StatementFormatOptions opts;
    opts.base_indent_level = 1;
    opts.emit_blank_lines = false;
    opts.double_high_precision = true;
    return opts;
}

class SourceRenderer {
public:
    SourceRenderer(const ExportProjectView& view, LazySdkMetadata& sdk, const SymbolTable& symbols)
        : view_(view), sdk_(sdk), resolver_(sdk, symbols) {}

    std::string FormatVariableLine(const char* prefix, const Variable& v, bool includePublicFlag) {
        std::string line = std::string(prefix) + " " + v.name + ", " + sdk_.TypeName(v.type);
        std::string flags;
        if (includePublicFlag && (v.flags & 0x01u) != 0)
            flags += "公开";
        if ((v.flags & 0x02u) != 0) {
            if (!flags.empty()) flags += " ";
            flags += "参考";
        }
        if ((v.flags & 0x04u) != 0) {
            if (!flags.empty()) flags += " ";
            flags += "可空";
        }
        if ((v.flags & 0x08u) != 0) {
            if (!flags.empty()) flags += " ";
            flags += "数组";
        }
        if ((v.flags & 0x01u) != 0 && !includePublicFlag) {
            // 局部变量 bit0 = 静态
            if (!flags.empty()) flags += " ";
            flags += "静态";
        }
        const std::string dims = FormatArrayDims(v);
        if (!flags.empty() || !dims.empty() || !v.remark.empty())
            line += ", " + flags;
        if (!dims.empty() || !v.remark.empty())
            line += ", \"" + dims + "\"";
        if (!v.remark.empty())
            line += ", " + v.remark;
        return line;
    }

    std::string FormatHandlerSignature(const Handler& h) {
        std::string line = ".子程序 " + (h.name.empty() ? HexId(h.id) : h.name);
        const std::string ret = sdk_.TypeName(h.resultType);
        const std::string pub = h.IsPublic() ? "公开" : "";
        if (!ret.empty() || !pub.empty() || !h.remark.empty())
            line += ", " + ret;
        if (!pub.empty() || !h.remark.empty())
            line += ", " + pub;
        if (!h.remark.empty())
            line += ", " + h.remark;
        return line;
    }

    std::vector<Statement> DecodeHandlerForSource(const Handler& h, std::string& decodeError) const {
        const auto* idMap = view_.model ? view_.model->FindHandlerIdMap(h.id) : nullptr;
        const text::Charset hcs = h.sourceCharset != text::Charset::Unknown ? h.sourceCharset : view_.charset;
        const std::span<const u8> stream(h.code.statements.data(), h.code.statements.size());
        std::vector<Statement> statements;
        if (auto decoded = eobjparse::program::DecodeStatementsForSource(stream, hcs)) {
            statements = std::move(*decoded);
            if (idMap) {
                for (auto& st : statements)
                    program::ApplyIdMap(st, *idMap);
            }
        } else {
            auto byLine = program::DecodeHandlerStatementsByLine(h, hcs, idMap);
            statements = std::move(byLine.statements);
            if (!byLine.failures.empty())
                decodeError = byLine.failures.front().ToString();
            else
                decodeError = FromEobjparse(decoded.error()).ToString();
        }
        return statements;
    }

    RenderedHandler RenderHandler(const Handler& h, const Assembly* owner,
                                  const easy_lang::StatementFormatOptions& opts = SourceViewFormatOptions()) {
        RenderedHandler out;
        out.handler = &h;
        out.assembly = owner;
        out.signature = FormatHandlerSignature(h);
        resolver_.SetCurrentAssembly(h.assembly);
        const std::vector<Statement> statements = DecodeHandlerForSource(h, out.decodeError);
        out.lines = easy_lang::format_handler_lines(statements, resolver_, opts);
        return out;
    }

    std::vector<std::string> RenderHandlerBodyForEz(const Handler& h) const {
        std::string decodeError;
        resolver_.SetCurrentAssembly(h.assembly);
        const std::vector<Statement> statements = DecodeHandlerForSource(h, decodeError);
        return easy_lang::format_handler_body(statements, resolver_, EzExportFormatOptions());
    }

private:
    const ExportProjectView& view_;
    LazySdkMetadata& sdk_;
    EasyclFormatResolver resolver_;
};

// JSON 构造辅助
struct JsonDoc {
    yyjson_mut_doc* doc = nullptr;
    yyjson_mut_val* root = nullptr;

    JsonDoc() : doc(yyjson_mut_doc_new(nullptr)) {
        if (doc) {
            root = yyjson_mut_obj(doc);
            yyjson_mut_doc_set_root(doc, root);
        }
    }
    ~JsonDoc() {
        if (doc) yyjson_mut_doc_free(doc);
    }
    JsonDoc(const JsonDoc&) = delete;
    JsonDoc& operator=(const JsonDoc&) = delete;

    void AddStr(yyjson_mut_val* obj, const char* key, std::string_view value) const {
        yyjson_mut_obj_add_strncpy(doc, obj, key, value.data(), value.size());
    }
    void PushStr(yyjson_mut_val* arr, std::string_view value) const {
        yyjson_mut_arr_add_strncpy(doc, arr, value.data(), value.size());
    }
    void AddU64(yyjson_mut_val* obj, const char* key, std::uint64_t value) const {
        yyjson_mut_obj_add_uint(doc, obj, key, value);
    }
    void AddI64(yyjson_mut_val* obj, const char* key, std::int64_t value) const {
        yyjson_mut_obj_add_int(doc, obj, key, value);
    }
    void AddBool(yyjson_mut_val* obj, const char* key, bool value) const {
        yyjson_mut_obj_add_bool(doc, obj, key, value);
    }
    std::string Write() const {
        if (!doc) return "{}\n";
        std::size_t len = 0;
        char* raw = yyjson_mut_write_opts(doc, YYJSON_WRITE_PRETTY_TWO_SPACES, nullptr, &len, nullptr);
        if (!raw) return "{}\n";
        std::string out(raw, len);
        std::free(raw);
        if (out.empty() || out.back() != '\n')
            out.push_back('\n');
        return out;
    }
};

bool MatchesAssembly(const Assembly& a, std::string_view filter) {
    if (filter.empty())
        return true;
    if (a.name == filter)
        return true;
    if (const auto id = ParseFilterId(filter); id && a.id == *id)
        return true;
    return false;
}

bool MatchesHandler(const Handler& h, std::string_view filter) {
    if (filter.empty())
        return true;
    if (h.name == filter)
        return true;
    if (const auto id = ParseFilterId(filter); id && h.id == *id)
        return true;
    return false;
}

void PrintFormBlock(std::ostream& out, const Form& f, LazySdkMetadata& sdk,
                    const easyc::project::EventHandlers* events) {
    out << ".窗口 " << f.DisplayName() << "  ' id=" << HexId(f.id);
    if (!f.remark.empty())
        out << "  " << f.remark;
    out << '\n';
    for (const auto& u : f.units) {
        out << "  .组件 " << (u.name.empty() ? HexId(u.id) : u.name)
            << ", " << sdk.TypeName(u.dataType);
        if (u.complete) {
            out << ", 位置=(" << u.left << "," << u.top << "), 尺寸=" << u.width << "x" << u.height;
            if (u.parent != 0)
                out << ", 父=" << HexId(u.parent);
            if (!u.tag.empty())
                out << ", 标记=" << QuoteEasyText(u.tag);
        }
        if (!u.remark.empty())
            out << "  ' " << u.remark;
        out << '\n';
    }
    for (const auto& m : f.menus) {
        out << "  .菜单 " << (m.name.empty() ? HexId(m.id) : m.name);
        if (!m.caption.empty())
            out << ", 标题=" << QuoteEasyText(m.caption);
        out << '\n';
    }
    if (events) {
        for (const auto& b : events->bindings) {
            if (b.formId != f.id)
                continue;
            out << "  .事件绑定 " << b.unitName << "." << b.eventName
                << " -> " << HexId(b.handlerId) << '\n';
        }
    }
}

yyjson_mut_val* BuildFormJson(const JsonDoc& j, const Form& f, LazySdkMetadata& sdk,
                              const SymbolTable& symbols,
                              const easyc::project::EventHandlers* events) {
    yyjson_mut_val* fObj = yyjson_mut_obj(j.doc);
    j.AddStr(fObj, "id", HexId(f.id));
    j.AddStr(fObj, "name", f.DisplayName());
    if (!f.remark.empty()) j.AddStr(fObj, "remark", f.remark);

    yyjson_mut_val* unitsArr = yyjson_mut_obj_add_arr(j.doc, fObj, "units");
    for (const auto& u : f.units) {
        yyjson_mut_val* uObj = yyjson_mut_arr_add_obj(j.doc, unitsArr);
        j.AddStr(uObj, "id", HexId(u.id));
        j.AddStr(uObj, "name", u.name);
        j.AddStr(uObj, "typeId", HexId(u.dataType));
        j.AddStr(uObj, "type", sdk.TypeName(u.dataType));
        if (u.complete) {
            j.AddI64(uObj, "left", u.left);
            j.AddI64(uObj, "top", u.top);
            j.AddI64(uObj, "width", u.width);
            j.AddI64(uObj, "height", u.height);
            if (u.parent != 0) j.AddStr(uObj, "parent", HexId(u.parent));
            if (!u.tag.empty()) j.AddStr(uObj, "tag", u.tag);
        }
        if (!u.remark.empty()) j.AddStr(uObj, "remark", u.remark);
    }

    yyjson_mut_val* eventsArr = yyjson_mut_obj_add_arr(j.doc, fObj, "events");
    if (events) {
        for (const auto& b : events->bindings) {
            if (b.formId != f.id)
                continue;
            yyjson_mut_val* eObj = yyjson_mut_arr_add_obj(j.doc, eventsArr);
            j.AddStr(eObj, "unit", b.unitName);
            j.AddStr(eObj, "event", b.eventName);
            j.AddStr(eObj, "handlerId", HexId(b.handlerId));
            if (auto it = symbols.handlers.find(b.handlerId); it != symbols.handlers.end())
                j.AddStr(eObj, "handler", it->second);
        }
    }
    return fObj;
}

}  // namespace

int RunOutlineCommand(const config::CommandLine& line, const ExportProjectView& view) {
    if (!view.model)
        return 1;
    const auto& model = *view.model;
    LazySdkMetadata sdk(view);
    SymbolTable symbols;
    symbols.Populate(view);

    std::optional<project::EventHandlers> events;
    if (view.resource)
        events = project::ResolveEventHandlers(model, *view.resource);

    std::optional<project::EntryPoint> entry;
    if (auto resolved = project::ResolveEntry(model, view.systemInfo, view.resource))
        entry = *resolved;

    if (line.json) {
        JsonDoc j;
        j.AddStr(j.root, "file", view.sourcePath);
        yyjson_mut_val* proj = yyjson_mut_obj_add_obj(j.doc, j.root, "project");
        j.AddStr(proj, "target", TargetKindName(view.systemInfo));
        j.AddStr(proj, "charset", FormatCharsetLabel(view.charset));
        if (view.userInfo) {
            j.AddStr(proj, "name", view.userInfo->programName);
            j.AddStr(proj, "author", view.userInfo->author);
            j.AddStr(proj, "version",
                     std::to_string(view.userInfo->major) + "." + std::to_string(view.userInfo->minor) + "." +
                     std::to_string(view.userInfo->build) + "." + std::to_string(view.userInfo->revision));
        }
        if (entry) {
            yyjson_mut_val* eObj = yyjson_mut_obj_add_obj(j.doc, proj, "entry");
            j.AddStr(eObj, "id", HexId(entry->id));
            j.AddStr(eObj, "name", entry->name);
            j.AddStr(eObj, "kind", entry->kind == project::EntryKind::Window ? "window" : "subprogram");
        }

        yyjson_mut_val* libsArr = yyjson_mut_obj_add_arr(j.doc, j.root, "libraries");
        for (std::size_t i = 0; i < model.libraries.size(); ++i) {
            const auto& lib = model.libraries[i];
            yyjson_mut_val* lObj = yyjson_mut_arr_add_obj(j.doc, libsArr);
            j.AddU64(lObj, "slot", i);
            j.AddStr(lObj, "file", lib.file);
            j.AddStr(lObj, "name", lib.name);
            j.AddStr(lObj, "guid", lib.guid);
        }

        if (view.modules) {
            yyjson_mut_val* modsArr = yyjson_mut_obj_add_arr(j.doc, j.root, "modules");
            for (const auto& m : view.modules->modules) {
                yyjson_mut_val* mObj = yyjson_mut_arr_add_obj(j.doc, modsArr);
                j.AddStr(mObj, "name", m.name);
                j.AddStr(mObj, "path", m.path);
            }
        }

        yyjson_mut_val* formsArr = yyjson_mut_obj_add_arr(j.doc, j.root, "forms");
        if (view.resource) {
            for (const auto& f : view.resource->forms)
                yyjson_mut_arr_append(formsArr, BuildFormJson(j, f, sdk, symbols, events ? &*events : nullptr));
        }

        yyjson_mut_val* globalsArr = yyjson_mut_obj_add_arr(j.doc, j.root, "globals");
        for (const auto& g : model.globals) {
            yyjson_mut_val* gObj = yyjson_mut_arr_add_obj(j.doc, globalsArr);
            j.AddStr(gObj, "id", HexId(g.id));
            j.AddStr(gObj, "name", g.name);
            j.AddStr(gObj, "type", sdk.TypeName(g.type));
            if (g.dimensions > 0) j.AddStr(gObj, "dimensions", FormatArrayDims(g));
            if (!g.remark.empty()) j.AddStr(gObj, "remark", g.remark);
        }

        yyjson_mut_val* typesArr = yyjson_mut_obj_add_arr(j.doc, j.root, "dataTypes");
        for (const auto& dt : model.dataTypes) {
            yyjson_mut_val* tObj = yyjson_mut_arr_add_obj(j.doc, typesArr);
            j.AddStr(tObj, "id", HexId(dt.id));
            j.AddStr(tObj, "name", dt.name);
            j.AddU64(tObj, "memberCount", dt.memberList.size());
            if (!dt.remark.empty()) j.AddStr(tObj, "remark", dt.remark);
        }

        yyjson_mut_val* dllsArr = yyjson_mut_obj_add_arr(j.doc, j.root, "dllCommands");
        for (const auto& d : model.dllCommands) {
            yyjson_mut_val* dObj = yyjson_mut_arr_add_obj(j.doc, dllsArr);
            j.AddStr(dObj, "id", HexId(d.id));
            j.AddStr(dObj, "name", d.name);
            j.AddStr(dObj, "library", d.library);
            j.AddStr(dObj, "api", d.api);
            j.AddStr(dObj, "returnType", sdk.TypeName(d.returnType));
        }

        yyjson_mut_val* constsArr = yyjson_mut_obj_add_arr(j.doc, j.root, "constants");
        if (view.resource) {
            for (const auto& c : view.resource->constants) {
                yyjson_mut_val* cObj = yyjson_mut_arr_add_obj(j.doc, constsArr);
                j.AddStr(cObj, "id", HexId(c.id));
                j.AddStr(cObj, "name", c.name);
                j.AddStr(cObj, "kind", ResourceKindName(c.kind));
                j.AddStr(cObj, "preview", FormatConstant(c, true));
            }
        }

        yyjson_mut_val* asmsArr = yyjson_mut_obj_add_arr(j.doc, j.root, "assemblies");
        for (const auto& a : model.assemblies) {
            yyjson_mut_val* aObj = yyjson_mut_arr_add_obj(j.doc, asmsArr);
            j.AddStr(aObj, "id", HexId(a.id));
            j.AddStr(aObj, "name", a.name);
            j.AddStr(aObj, "kind", AssemblyKindName(a));
            j.AddU64(aObj, "variableCount", a.variableList.size());
            if (a.IsClass() && a.baseClass != 0 && a.baseClass != 0xFFFFFFFFu) {
                if (const auto* base = model.FindAssembly(a.baseClass))
                    j.AddStr(aObj, "baseClass", base->name);
            }
            yyjson_mut_val* hArr = yyjson_mut_obj_add_arr(j.doc, aObj, "handlers");
            for (const auto& h : model.handlers) {
                if (h.assembly != a.id)
                    continue;
                yyjson_mut_val* hObj = yyjson_mut_arr_add_obj(j.doc, hArr);
                j.AddStr(hObj, "id", HexId(h.id));
                j.AddStr(hObj, "name", h.name);
                j.AddBool(hObj, "public", h.IsPublic());
                if (h.resultType != 0) j.AddStr(hObj, "returnType", sdk.TypeName(h.resultType));
                yyjson_mut_val* pArr = yyjson_mut_obj_add_arr(j.doc, hObj, "parameters");
                for (const auto& p : h.argumentVariables) {
                    yyjson_mut_val* pObj = yyjson_mut_arr_add_obj(j.doc, pArr);
                    j.AddStr(pObj, "name", p.name);
                    j.AddStr(pObj, "type", sdk.TypeName(p.type));
                }
                j.AddU64(hObj, "localCount", h.localVariables.size());
                j.AddU64(hObj, "lineCount", h.code.offsets.size());
                if (!h.remark.empty()) j.AddStr(hObj, "remark", h.remark);
            }
        }
        std::cout << j.Write();
        return 0;
    }

    // 人类 / AI 简洁文本大纲
    std::cout << "# 工程大纲: " << view.sourcePath << '\n';
    std::cout << "目标: " << TargetKindName(view.systemInfo)
              << " | 字符集: " << FormatCharsetLabel(view.charset);
    if (entry)
        std::cout << " | 入口: " << entry->name << " (" << HexId(entry->id) << ")";
    std::cout << '\n';
    std::cout << "统计: 程序集/类 " << model.assemblies.size()
              << " | 子程序 " << model.handlers.size()
              << " | 全局变量 " << model.globals.size()
              << " | 数据类型 " << model.dataTypes.size()
              << " | DLL命令 " << model.dllCommands.size()
              << " | 窗体 " << (view.resource ? view.resource->forms.size() : 0)
              << " | 常量 " << (view.resource ? view.resource->constants.size() : 0)
              << " | 支持库 " << model.libraries.size() << '\n';

    if (!model.libraries.empty()) {
        std::cout << "\n[支持库]\n";
        for (std::size_t i = 0; i < model.libraries.size(); ++i)
            std::cout << "  " << i << ": " << model.libraries[i].file
                      << " (" << model.libraries[i].name << ")\n";
    }
    if (view.resource && !view.resource->forms.empty()) {
        std::cout << "\n[窗口]\n";
        for (const auto& f : view.resource->forms) {
            std::cout << "  " << f.DisplayName() << " (" << HexId(f.id) << ", 组件 " << f.units.size() << " 个)\n";
            for (const auto& u : f.units)
                std::cout << "    - " << (u.name.empty() ? HexId(u.id) : u.name)
                          << " : " << sdk.TypeName(u.dataType) << '\n';
        }
    }
    if (!model.globals.empty()) {
        std::cout << "\n[全局变量] (" << model.globals.size() << ")\n";
        for (const auto& g : model.globals)
            std::cout << "  " << g.name << " : " << sdk.TypeName(g.type) << '\n';
    }
    if (!model.dataTypes.empty()) {
        std::cout << "\n[自定义数据类型] (" << model.dataTypes.size() << ")\n";
        for (const auto& dt : model.dataTypes)
            std::cout << "  " << dt.name << " (" << dt.memberList.size() << " 成员)\n";
    }
    if (!model.dllCommands.empty()) {
        std::cout << "\n[DLL命令] (" << model.dllCommands.size() << ")\n";
        for (const auto& d : model.dllCommands)
            std::cout << "  " << d.name << " -> " << d.library << "!" << d.api << '\n';
    }
    if (view.resource && !view.resource->constants.empty()) {
        std::cout << "\n[资源常量] (" << view.resource->constants.size() << ")\n";
        for (const auto& c : view.resource->constants)
            std::cout << "  #" << c.name << " (" << ResourceKindName(c.kind) << ") = "
                      << FormatConstant(c, true) << '\n';
    }
    std::cout << "\n[程序集与子程序]\n";
    for (const auto& a : model.assemblies) {
        std::cout << "  " << AssemblyKindName(a) << " " << a.name << " (" << HexId(a.id)
                  << ", 变量 " << a.variableList.size() << ")\n";
        for (const auto& h : model.handlers) {
            if (h.assembly != a.id)
                continue;
            std::cout << "    - " << (h.name.empty() ? HexId(h.id) : h.name) << "(";
            for (std::size_t i = 0; i < h.argumentVariables.size(); ++i) {
                if (i != 0) std::cout << ", ";
                std::cout << h.argumentVariables[i].name << ":" << sdk.TypeName(h.argumentVariables[i].type);
            }
            std::cout << ")";
            if (h.resultType != 0) std::cout << " -> " << sdk.TypeName(h.resultType);
            if (h.IsPublic()) std::cout << " [公开]";
            std::cout << "  (" << h.code.offsets.size() << " 行, " << HexId(h.id) << ")\n";
        }
    }
    return 0;
}

int RunSourceCommand(const config::CommandLine& line, const ExportProjectView& view) {
    if (!view.model)
        return 1;
    const auto& model = *view.model;
    LazySdkMetadata sdk(view);
    SymbolTable symbols;
    symbols.Populate(view);
    SourceRenderer renderer(view, sdk, symbols);

    std::optional<project::EventHandlers> events;
    if (view.resource)
        events = project::ResolveEventHandlers(model, *view.resource);

    const bool filterHandler = !line.handler.empty();
    const bool filterAssembly = !line.assembly.empty();
    const bool onlyForms = line.forms && !filterHandler && !filterAssembly;
    const bool fullExport = !filterHandler && !filterAssembly && !line.forms;

    std::vector<const Assembly*> selectedAssemblies;
    std::vector<RenderedHandler> renderedHandlers;

    if (!onlyForms) {
        for (const auto& a : model.assemblies) {
            if (filterAssembly && !MatchesAssembly(a, line.assembly))
                continue;
            bool anyHandlerInAssembly = false;
            for (const auto& h : model.handlers) {
                if (h.assembly != a.id)
                    continue;
                if (filterHandler && !MatchesHandler(h, line.handler))
                    continue;
                renderedHandlers.push_back(renderer.RenderHandler(h, &a));
                anyHandlerInAssembly = true;
            }
            if (!filterHandler || anyHandlerInAssembly)
                selectedAssemblies.push_back(&a);
        }
        if (filterAssembly && selectedAssemblies.empty()) {
            std::cerr << "error: 找不到程序集或类：" << line.assembly << '\n';
            return 1;
        }
        if (filterHandler && renderedHandlers.empty()) {
            std::cerr << "error: 找不到子程序：" << line.handler << '\n';
            return 1;
        }
    }

    if (line.json) {
        JsonDoc j;
        j.AddStr(j.root, "file", view.sourcePath);
        j.AddStr(j.root, "target", TargetKindName(view.systemInfo));
        j.AddStr(j.root, "charset", FormatCharsetLabel(view.charset));

        if (fullExport) {
            yyjson_mut_val* libsArr = yyjson_mut_obj_add_arr(j.doc, j.root, "libraries");
            for (const auto& lib : model.libraries)
                j.PushStr(libsArr, lib.file);

            yyjson_mut_val* globalsArr = yyjson_mut_obj_add_arr(j.doc, j.root, "globals");
            for (const auto& g : model.globals) {
                const std::string decl = renderer.FormatVariableLine(".全局变量", g, true);
                j.PushStr(globalsArr, decl);
            }

            yyjson_mut_val* typesArr = yyjson_mut_obj_add_arr(j.doc, j.root, "dataTypes");
            for (const auto& dt : model.dataTypes) {
                yyjson_mut_val* tObj = yyjson_mut_arr_add_obj(j.doc, typesArr);
                j.AddStr(tObj, "id", HexId(dt.id));
                j.AddStr(tObj, "name", dt.name);
                yyjson_mut_val* mArr = yyjson_mut_obj_add_arr(j.doc, tObj, "members");
                for (const auto& m : dt.memberList) {
                    const std::string decl = renderer.FormatVariableLine(".成员", m, false);
                    j.PushStr(mArr, decl);
                }
            }

            yyjson_mut_val* dllsArr = yyjson_mut_obj_add_arr(j.doc, j.root, "dllCommands");
            for (const auto& d : model.dllCommands) {
                yyjson_mut_val* dObj = yyjson_mut_arr_add_obj(j.doc, dllsArr);
                j.AddStr(dObj, "id", HexId(d.id));
                j.AddStr(dObj, "name", d.name);
                j.AddStr(dObj, "library", d.library);
                j.AddStr(dObj, "api", d.api);
                j.AddStr(dObj, "returnType", sdk.TypeName(d.returnType));
                yyjson_mut_val* pArr = yyjson_mut_obj_add_arr(j.doc, dObj, "parameters");
                for (const auto& p : d.parameterList) {
                    const std::string decl = renderer.FormatVariableLine(".参数", p, false);
                    j.PushStr(pArr, decl);
                }
            }

            if (view.resource) {
                yyjson_mut_val* constsArr = yyjson_mut_obj_add_arr(j.doc, j.root, "constants");
                for (const auto& c : view.resource->constants) {
                    yyjson_mut_val* cObj = yyjson_mut_arr_add_obj(j.doc, constsArr);
                    j.AddStr(cObj, "id", HexId(c.id));
                    j.AddStr(cObj, "name", c.name);
                    j.AddStr(cObj, "kind", ResourceKindName(c.kind));
                    j.AddStr(cObj, "value", FormatConstant(c));
                }
            }
        }

        if (fullExport || line.forms) {
            yyjson_mut_val* formsArr = yyjson_mut_obj_add_arr(j.doc, j.root, "forms");
            if (view.resource) {
                for (const auto& f : view.resource->forms)
                    yyjson_mut_arr_append(formsArr, BuildFormJson(j, f, sdk, symbols, events ? &*events : nullptr));
            }
        }

        if (!onlyForms) {
            yyjson_mut_val* asmsArr = yyjson_mut_obj_add_arr(j.doc, j.root, "assemblies");
            for (const Assembly* a : selectedAssemblies) {
                yyjson_mut_val* aObj = yyjson_mut_arr_add_obj(j.doc, asmsArr);
                j.AddStr(aObj, "id", HexId(a->id));
                j.AddStr(aObj, "name", a->name);
                j.AddStr(aObj, "kind", AssemblyKindName(*a));
                yyjson_mut_val* varsArr = yyjson_mut_obj_add_arr(j.doc, aObj, "variables");
                for (const auto& v : a->variableList) {
                    const std::string decl = renderer.FormatVariableLine(".程序集变量", v, false);
                    j.PushStr(varsArr, decl);
                }
                yyjson_mut_val* hArr = yyjson_mut_obj_add_arr(j.doc, aObj, "handlers");
                for (const auto& rh : renderedHandlers) {
                    if (rh.assembly != a)
                        continue;
                    yyjson_mut_val* hObj = yyjson_mut_arr_add_obj(j.doc, hArr);
                    j.AddStr(hObj, "id", HexId(rh.handler->id));
                    j.AddStr(hObj, "name", rh.handler->name);
                    j.AddStr(hObj, "signature", rh.signature);
                    if (!rh.decodeError.empty()) j.AddStr(hObj, "decodeWarning", rh.decodeError);
                    yyjson_mut_val* pArr = yyjson_mut_obj_add_arr(j.doc, hObj, "parameters");
                    for (const auto& p : rh.handler->argumentVariables) {
                        const std::string decl = renderer.FormatVariableLine(".参数", p, false);
                        j.PushStr(pArr, decl);
                    }
                    yyjson_mut_val* lArr = yyjson_mut_obj_add_arr(j.doc, hObj, "locals");
                    for (const auto& l : rh.handler->localVariables) {
                        const std::string decl = renderer.FormatVariableLine(".局部变量", l, false);
                        j.PushStr(lArr, decl);
                    }
                    yyjson_mut_val* linesArr = yyjson_mut_obj_add_arr(j.doc, hObj, "lines");
                    for (const auto& ln : rh.lines) {
                        yyjson_mut_val* lnObj = yyjson_mut_arr_add_obj(j.doc, linesArr);
                        j.AddU64(lnObj, "line", ln.line_no);
                        j.AddU64(lnObj, "offset", ln.offset);
                        j.AddU64(lnObj, "depth", static_cast<std::uint64_t>((std::max)(0, ln.depth)));
                        j.AddStr(lnObj, "code", ln.code);
                        if (!ln.comment.empty()) j.AddStr(lnObj, "comment", ln.comment);
                    }
                }
            }
        }
        std::cout << j.Write();
        return 0;
    }

    // 标准可读易语言源码文本输出
    std::cout << ".版本 2\n";
    if (fullExport) {
        for (const auto& lib : model.libraries)
            std::cout << ".支持库 " << lib.file << '\n';
        if (!model.globals.empty()) {
            std::cout << '\n';
            for (const auto& g : model.globals)
                std::cout << renderer.FormatVariableLine(".全局变量", g, true) << '\n';
        }
        for (const auto& dt : model.dataTypes) {
            std::cout << "\n.数据类型 " << dt.name
                      << ((dt.flags & 1u) ? ", 公开" : "")
                      << (dt.remark.empty() ? "" : (", " + dt.remark)) << '\n';
            for (const auto& m : dt.memberList)
                std::cout << "    " << renderer.FormatVariableLine(".成员", m, false) << '\n';
        }
        for (const auto& d : model.dllCommands) {
            std::cout << "\n.DLL命令 " << d.name << ", " << sdk.TypeName(d.returnType)
                      << ", " << QuoteEasyText(d.library) << ", " << QuoteEasyText(d.api)
                      << (d.IsPublic() ? ", 公开" : "")
                      << (d.remark.empty() ? "" : (", " + d.remark)) << '\n';
            for (const auto& p : d.parameterList)
                std::cout << "    " << renderer.FormatVariableLine(".参数", p, false) << '\n';
        }
        if (view.resource && !view.resource->constants.empty()) {
            std::cout << '\n';
            for (const auto& c : view.resource->constants) {
                std::cout << ".常量 " << c.name << ", " << FormatConstant(c);
                if (eobjparse::sections::IsConstantPublic(c.type)) std::cout << ", 公开";
                if (!c.remark.empty()) std::cout << ", " << c.remark;
                std::cout << '\n';
            }
        }
    }

    if ((fullExport || line.forms) && view.resource && !view.resource->forms.empty()) {
        for (const auto& f : view.resource->forms) {
            std::cout << '\n';
            PrintFormBlock(std::cout, f, sdk, events ? &*events : nullptr);
        }
    }

    if (!onlyForms) {
        for (const Assembly* a : selectedAssemblies) {
            std::cout << "\n.程序集 " << a->name;
            if (a->IsClass() && a->baseClass != 0 && a->baseClass != 0xFFFFFFFFu) {
                if (const auto* base = model.FindAssembly(a->baseClass))
                    std::cout << ", " << base->name;
            }
            if ((a->classFlags & 1u) != 0) std::cout << ", 公开";
            if (!a->remark.empty()) std::cout << ", " << a->remark;
            std::cout << '\n';
            if (!filterHandler) {
                for (const auto& v : a->variableList)
                    std::cout << renderer.FormatVariableLine(".程序集变量", v, false) << '\n';
            }
            for (const auto& rh : renderedHandlers) {
                if (rh.assembly != a)
                    continue;
                std::cout << '\n' << rh.signature << '\n';
                for (const auto& p : rh.handler->argumentVariables)
                    std::cout << renderer.FormatVariableLine(".参数", p, false) << '\n';
                for (const auto& l : rh.handler->localVariables)
                    std::cout << renderer.FormatVariableLine(".局部变量", l, false) << '\n';
                if (!rh.decodeError.empty())
                    std::cout << "' [解码告警] " << rh.decodeError << '\n';
                for (const auto& ln : rh.lines) {
                    if (ln.code.empty() && ln.comment.empty()) {
                        std::cout << '\n';
                        continue;
                    }
                    const std::size_t indentSpaces =
                        static_cast<std::size_t>((std::max)(0, ln.depth)) * 4u;
                    std::cout << std::string(indentSpaces, ' ') << ln.code;
                    if (!ln.comment.empty()) {
                        if (!ln.code.empty())
                            std::cout << "  ' " << ln.comment;
                        else
                            std::cout << "' " << ln.comment;
                    }
                    std::cout << '\n';
                }
            }
        }
    }
    return 0;
}

int RunSearchCommand(const config::CommandLine& line, const ExportProjectView& view) {
    if (!view.model)
        return 1;
    const auto& model = *view.model;
    LazySdkMetadata sdk(view);
    SymbolTable symbols;
    symbols.Populate(view);
    SourceRenderer renderer(view, sdk, symbols);

    const std::string needleLower = LowerAsciiCopy(line.query);
    struct SearchHit {
        std::string scope;
        std::string assembly;
        std::string handler;
        u32 handlerId = 0;
        std::size_t line = 0;
        u32 offset = 0;
        std::string text;
    };
    std::vector<SearchHit> hits;

    auto checkText = [&](const std::string& scope, const std::string& asmName,
                         const std::string& hName, u32 hId, std::size_t ln, u32 off,
                         const std::string& text) {
        if (ContainsIgnoreAsciiCase(text, needleLower))
            hits.push_back({scope, asmName, hName, hId, ln, off, text});
    };

    for (const auto& g : model.globals)
        checkText("global", "", "", g.id, 0, 0, renderer.FormatVariableLine(".全局变量", g, true));
    for (const auto& dt : model.dataTypes) {
        checkText("dataType", dt.name, "", dt.id, 0, 0, ".数据类型 " + dt.name + " " + dt.remark);
        for (const auto& m : dt.memberList)
            checkText("dataTypeMember", dt.name, "", m.id, 0, 0, renderer.FormatVariableLine(".成员", m, false));
    }
    for (const auto& d : model.dllCommands) {
        checkText("dllCommand", "", d.name, d.id, 0, 0,
                  ".DLL命令 " + d.name + " -> " + d.library + "!" + d.api + " " + d.remark);
    }
    if (view.resource) {
        for (const auto& c : view.resource->constants) {
            checkText("constant", "", c.name, c.id, 0, 0,
                      ".常量 " + c.name + " = " + FormatConstant(c) + " " + c.remark);
        }
        for (const auto& f : view.resource->forms) {
            const std::string fname(f.DisplayName());
            checkText("form", fname, "", f.id, 0, 0, ".窗口 " + fname + " " + f.remark);
            for (const auto& u : f.units) {
                checkText("unit", fname, u.name, u.id, 0, 0,
                          ".组件 " + u.name + " : " + sdk.TypeName(u.dataType) + " " + u.remark);
            }
        }
    }

    for (const auto& a : model.assemblies) {
        checkText("assembly", a.name, "", a.id, 0, 0, ".程序集 " + a.name + " " + a.remark);
        for (const auto& v : a.variableList)
            checkText("assemblyVar", a.name, "", v.id, 0, 0, renderer.FormatVariableLine(".程序集变量", v, false));
        for (const auto& h : model.handlers) {
            if (h.assembly != a.id)
                continue;
            const auto rh = renderer.RenderHandler(h, &a);
            checkText("handler", a.name, h.name, h.id, 0, 0, rh.signature);
            for (const auto& p : h.argumentVariables)
                checkText("param", a.name, h.name, h.id, 0, 0, renderer.FormatVariableLine(".参数", p, false));
            for (const auto& l : h.localVariables)
                checkText("local", a.name, h.name, h.id, 0, 0, renderer.FormatVariableLine(".局部变量", l, false));
            for (const auto& ln : rh.lines) {
                std::string full = ln.code;
                if (!ln.comment.empty())
                    full += (full.empty() ? "' " : "  ' ") + ln.comment;
                checkText("code", a.name, h.name, h.id, ln.line_no, ln.offset, full);
            }
        }
    }

    if (line.json) {
        JsonDoc j;
        j.AddStr(j.root, "file", view.sourcePath);
        j.AddStr(j.root, "query", line.query);
        j.AddU64(j.root, "matchCount", hits.size());
        yyjson_mut_val* arr = yyjson_mut_obj_add_arr(j.doc, j.root, "matches");
        for (const auto& hit : hits) {
            yyjson_mut_val* mObj = yyjson_mut_arr_add_obj(j.doc, arr);
            j.AddStr(mObj, "scope", hit.scope);
            if (!hit.assembly.empty()) j.AddStr(mObj, "assembly", hit.assembly);
            if (!hit.handler.empty()) j.AddStr(mObj, "handler", hit.handler);
            if (hit.handlerId != 0) j.AddStr(mObj, "id", HexId(hit.handlerId));
            if (hit.line != 0) j.AddU64(mObj, "line", hit.line);
            if (hit.offset != 0) j.AddU64(mObj, "offset", hit.offset);
            j.AddStr(mObj, "text", hit.text);
        }
        std::cout << j.Write();
        return 0;
    }

    std::cout << "检索 \"" << line.query << "\" 共命中 " << hits.size() << " 条：\n";
    for (const auto& hit : hits) {
        std::cout << "  [" << hit.scope;
        if (!hit.assembly.empty()) std::cout << " " << hit.assembly;
        if (!hit.handler.empty()) std::cout << "::" << hit.handler;
        if (hit.line != 0) std::cout << ":" << hit.line;
        std::cout << "] " << hit.text << '\n';
    }
    return 0;
}

bool ExportProjectToEzDirectory(const eobjparse::Project& project,
                                const ExportProjectView& view,
                                const std::filesystem::path& outPath,
                                const std::string& toolchainOverride,
                                std::string* error) {
    LazySdkMetadata sdk(view, /*allowLegacyCoreFallback=*/true, toolchainOverride);
    SymbolTable symbols;
    symbols.Populate(view);
    SourceRenderer renderer(view, sdk, symbols);

    easy_lang::ExportEzOptions opts;
    opts.resolve_type_name = [&](uint32_t typeId) {
        return sdk.TypeName(typeId);
    };
    opts.render_handler_body = [&](const eobjparse::Project&,
                                   const eobjparse::sections::Assembly&,
                                   const eobjparse::sections::Handler& handler) -> std::vector<std::string> {
        return renderer.RenderHandlerBodyForEz(handler);
    };

    std::filesystem::path outDir = outPath;
    if (easy_lang::is_eproj_path(outPath)) {
        outDir = outPath.parent_path();
        if (outDir.empty())
            outDir = ".";
        opts.manifest_path = outPath;
        const std::string stem = easy_lang::fs_path_to_utf8(outPath.stem());
        if (!stem.empty())
            opts.source_dir = stem + ".src";
    }
    return easy_lang::export_project_to_ez_dir(project, outDir, opts, error);
}

}  // namespace easyc::cli
