#include "source_export_internal.hpp"
#include "easyc/command/builtin.hpp"
#include "easyc/program/types.hpp"
#include "easyc/project/core_identity.hpp"
#include "easyc/rt/offline_meta_loader.hpp"
#include "easyc/rt/support_library_host.hpp"
#include "easyc/util/library_text.hpp"
#include "easyc/util/text.hpp"
#include "eobjparse/library_identity.hpp"

#include <edk/lib_package.hpp>

#include <cctype>
#include <charconv>
#include <iomanip>
#include <sstream>

namespace easyc::cli::source_export_detail {

namespace fs = std::filesystem;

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

std::string FormatConstant(const ResourceConstant& c, bool preview) {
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

LazySdkMetadata::LazySdkMetadata(const ExportProjectView& view,
                                 bool allowLegacyCoreFallback,
                                 const std::string& toolchainOverride)
    : view_(view), allowLegacyCoreFallback_(allowLegacyCoreFallback) {
    if (!view.model)
        return;
    if (!allowLegacyCoreFallback && !project::RuntimeError(*view.model).empty())
        return;
    const std::size_t n = view.model->libraries.size();
    attempted_.assign(n, false);
    views_.resize(n);
    infos_.assign(n, nullptr);
    if (!toolchainOverride.empty()) {
        toolchainRoot_ = fs::absolute(text::Utf8ToWide(toolchainOverride));
        libDir_ = edk::pkg::resolve_preferred_lib_dir(toolchainRoot_, "win32");
    } else {
        const std::string dirUtf8 = rt::FindSupportLibraryDirectory();
        if (!dirUtf8.empty())
            libDir_ = fs::path(text::Utf8ToWide(dirUtf8));
    }
    if (!view.sourcePath.empty())
        sourceDir_ = fs::path(text::Utf8ToWide(view.sourcePath)).parent_path();
}

LazySdkMetadata::~LazySdkMetadata() = default;

const edk::abi::lib_info* LazySdkMetadata::InfoForSlot(std::size_t slot) {
    if (!view_.model || slot >= infos_.size())
        return nullptr;
    if (attempted_[slot])
        return infos_[slot];
    attempted_[slot] = true;
    const auto& desc = view_.model->libraries[slot];
    fs::path name = text::Utf8ToWide(desc.file);
    if (name.empty() || name != name.filename())
        return nullptr;
    const bool legacyCore =
        slot == 0 && allowLegacyCoreFallback_ && project::IsCoreDescriptor(desc) && !project::IsErt(desc);
    rt::OfflineMetaResolveOptions opts;
    opts.libraryDir = libDir_;
    opts.toolchainRoot = toolchainRoot_;
    opts.projectDir = sourceDir_;
    opts.allowProjectLibraries = (slot > 0);
    opts.fileName = legacyCore ? std::string("ert.fne") : desc.file;
    opts.expectedGuid = desc.guid;
    opts.acceptErtGuidFallback = legacyCore;

    rt::OfflineMetaLoadResult loaded;
    if (!rt::LoadOfflineLibraryMeta(opts, loaded))
        return nullptr;

    easy_libmeta::MetaAbiViewOptions viewOpts;
    viewOpts.force_utf8_language = true;
    viewOpts.enable_notify_bridge = false;
    viewOpts.synthesize_interface_stub = false;
    auto view = easy_libmeta::MetaAbiView::from_library_meta(loaded.meta, {}, viewOpts);
    const edk::abi::lib_info* info = view.data();
    const bool validIdentity =
        info && edk::abi::is_supported_lib_format_ver(info->m_dwLibFormatVer) && info->m_szGuid &&
        (legacyCore
             ? eobjparse::library_identity::matches(info->m_szGuid, edk::abi::kErtLibraryGuid)
             : (eobjparse::library_identity::same(desc.file, desc.guid, desc.file, info->m_szGuid) &&
                (slot != 0 ||
                 project::CheckCoreIdentity(desc, info->m_szGuid,
                                            info->m_nMajorVersion, info->m_nMinorVersion).empty())));
    if (!validIdentity)
        return nullptr;
    views_[slot] = std::move(view);
    infos_[slot] = views_[slot].data();
    return infos_[slot];
}

const edk::abi::lib_data_type_info* LazySdkMetadata::DataTypeInfo(u32 typeId, edk::abi::LibLanguage* outLang) {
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

easy_lang::ResolvedCommandDisplay LazySdkMetadata::CommandDisplay(u16 library, u32 command) {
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

std::string LazySdkMetadata::TypeName(u32 typeId) {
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

std::string LazySdkMetadata::LibraryConstantName(u32 encodedId) {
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

std::string LazySdkMetadata::SdkElementName(u32 ownerTypeId, u32 elemId1Based) {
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

easy_lang::ResolvedMemberDisplay LazySdkMetadata::PropertyOrElementDisplay(u32 ownerTypeId, u32 index1Based) {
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

std::string LazySdkMetadata::LibraryQualifier(std::size_t slot) const {
    if (!view_.model || slot >= view_.model->libraries.size())
        return {};
    const auto& desc = view_.model->libraries[slot];
    const std::string_view raw = !desc.file.empty() ? std::string_view(desc.file) : std::string_view(desc.name);
    const std::string_view st = eobjparse::library_identity::stem(raw);
    if (!st.empty())
        return std::string(st);
    return {};
}

bool LazySdkMetadata::IsCoreSyntaxCommand(u16 library, u32 command, u16 syntaxKey) noexcept {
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

bool LazySdkMetadata::IsGlobalCommand(u16 library, u32 command) {
    if (const auto* info = InfoForSlot(library)) {
        if (info->m_pBeginCmdInfo && info->m_nCmdCount > 0 &&
            command < static_cast<u32>(info->m_nCmdCount)) {
            return info->m_pBeginCmdInfo[command].m_shtCategory != -1;
        }
    }
    return false;
}

bool LazySdkMetadata::HasGlobalCommand(std::string_view nameUtf8) {
    if (nameUtf8.empty())
        return false;
    EnsureGlobalIndexes();
    const auto it = globalCmdsByLow_.find(LowerAsciiCopy(nameUtf8));
    return it != globalCmdsByLow_.end() && !it->second.empty();
}

bool LazySdkMetadata::HasOtherGlobalCommand(u16 slot, u32 cmdId, std::string_view nameUtf8) {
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

bool LazySdkMetadata::HasOtherLibraryConst(u32 encodedId, std::string_view nameUtf8) {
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

void LazySdkMetadata::EnsureGlobalIndexes() {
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

std::optional<std::size_t> SymbolTable::FindModuleIndexForId(u32 id) const noexcept {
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

std::string SymbolTable::ModuleQualifierForIndex(std::size_t idx) const {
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

void SymbolTable::Populate(const ExportProjectView& view) {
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

const std::string* SymbolTable::FindName(u32 id) const {
    if (auto it = names.find(id); it != names.end())
        return &it->second;
    return nullptr;
}

const std::string* SymbolTable::FindUnit(u32 id) const {
    if (auto it = unitsByLow24.find(id & 0x00FFFFFFu); it != unitsByLow24.end())
        return &it->second;
    return nullptr;
}

u32 SymbolTable::FindType(u32 id) const {
    if (auto it = symbolTypes.find(id); it != symbolTypes.end())
        return it->second;
    return 0u;
}

bool SymbolTable::IsImplicitFormRoot(u32 id) const {
    return implicitFormRoots.contains(id);
}

}  // namespace easyc::cli::source_export_detail
