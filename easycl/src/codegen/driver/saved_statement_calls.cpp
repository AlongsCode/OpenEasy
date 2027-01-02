#include "saved_statement_internal.hpp"
#include "easy_lang/call_resolver.hpp"
#include "easyc/command/builtin.hpp"
#include "easyc/util/text.hpp"
#include "edk/ids.hpp"
#include "eobjparse/library_identity.hpp"

#include <algorithm>
#include <stdexcept>

namespace easyc::codegen::saved_statement_detail {
namespace {

std::string stripSpaces(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        if (s[i] == ' ' || s[i] == '\t') {
            ++i;
        } else if (s.substr(i).starts_with("\xE3\x80\x80")) { // U+3000
            i += 3u;
        } else {
            out.push_back(s[i++]);
        }
    }
    return out;
}

bool sameOrCompact(std::string_view qualifier, std::string_view candidate) {
    if (candidate.empty())
        return false;
    if (same(qualifier, candidate))
        return true;
    const std::string compact = stripSpaces(candidate);
    return compact.size() != candidate.size() && same(qualifier, compact);
}

} // namespace

const abi::lib_data_type_info *sdkRecord(Names &ctx, u32 type) {
    const u32 lib = type >> 16, index = type & 65535;
    if (!lib || lib > ctx.libraries.size() || !index || !ctx.libraries[lib - 1])
        return nullptr;
    const auto &info = *ctx.libraries[lib - 1];
    return info.m_pDataType && info.m_nDataTypeCount > 0 && index <= u32(info.m_nDataTypeCount)
        ? info.m_pDataType + index - 1 : nullptr;
}

u32 resolveFontType(Names &ctx, u32 defaultType) {
    if (const auto *sdk = sdkRecord(ctx, defaultType);
        sdk && !abi::HasFlag(sdk->m_dwState, abi::DataTypeState::Error) && sdk->m_nElementCount > 0)
        return defaultType;
    const u16 fontIdx = static_cast<u16>(abi::kFontDataType & 0xFFFFu);
    for (size_t i = 0; i < ctx.libraries.size(); ++i) {
        const auto *info = ctx.libraries[i];
        if (!info || !info->m_szGuid || !info->m_pDataType || info->m_nDataTypeCount <= 0)
            continue;
        if (!eobjparse::library_identity::matches(info->m_szGuid, abi::kCoreLibraryGuid) &&
            !eobjparse::library_identity::matches(info->m_szGuid, abi::kWin32LibraryGuid))
            continue;
        auto isFontDesc = [&](const abi::lib_data_type_info &dt) {
            if (abi::HasFlag(dt.m_dwState, abi::DataTypeState::Error) || dt.m_nElementCount <= 0)
                return false;
            return sdkName("字体", dt, *info) || sdkName("font", dt, *info);
        };
        if (fontIdx > 0 && int(fontIdx) <= info->m_nDataTypeCount) {
            const auto &dt = info->m_pDataType[fontIdx - 1];
            const bool unnamed = (!dt.m_szEgName || !*dt.m_szEgName) && (!dt.m_szName || !*dt.m_szName);
            if (!abi::HasFlag(dt.m_dwState, abi::DataTypeState::Error) && dt.m_nElementCount > 0 &&
                (unnamed || isFontDesc(dt)))
                return (static_cast<u32>(i + 1) << 16) | fontIdx;
        }
        for (int j = 0; j < info->m_nDataTypeCount; ++j) {
            if (isFontDesc(info->m_pDataType[j]))
                return (static_cast<u32>(i + 1) << 16) | static_cast<u32>(j + 1);
        }
    }
    return defaultType;
}

edk::bytes defaultValue(const abi::arg_info &arg, abi::lang language, text::Charset sourceCharset) {
    edk::bytes out;
    if (!abi::HasFlag(arg.m_dwState, abi::ArgState::HasDefaultValue))
        return out;
    if ((arg.m_dtType & 0xffff00ffu) == 0x80000001u) {
        out.push_back(0x17);
        append(out, double(arg.m_nDefault));
    } else if (arg.m_dtType == abi::sdt_bool) {
        out.push_back(0x18);
        append(out, u16(arg.m_nDefault ? 65535 : 0));
    } else if (arg.m_dtType == abi::sdt_text && arg.m_nDefault) {
        const char *s = reinterpret_cast<const char *>(arg.m_nDefault);
        const auto value = text::EncodeFromUtf8(text::DecodeLibraryText(s, language), sourceCharset);
        const auto length = value.size() + 1;
        out.push_back(0x1a);
        append(out, u32(length));
        out.insert(out.end(), value.c_str(), value.c_str() + length);
    }
    return out;
}

void fillVariableArrayInfo(const program::Variable &v, bool isParam,
                           bool &isArray, u8 &arrayDims) noexcept {
    const bool validDims = v.dimensions != 0u && v.dimensions <= 200u;
    isArray = (isParam && (v.flags & 8u) != 0u) || validDims || !v.arrayBounds.empty();
    if (validDims)
        arrayDims = v.dimensions;
    else if (!v.arrayBounds.empty())
        arrayDims = static_cast<u8>(std::min<size_t>(v.arrayBounds.size(), 127u));
    else if (isArray)
        arrayDims = 1u;
    else
        arrayDims = 0u;
}

easy_lang::ResolvedCall sdkCall(Names &ctx, size_t l, int i) {
    const auto &lib = *ctx.libraries[l];
    const auto &cmd = lib.m_pBeginCmdInfo[i];
    easy_lang::ResolvedCall out;
    out.command_id = static_cast<u32>(i);
    out.library_slot = static_cast<u16>(l);
    out.syntax_key = cmd.m_wReserved;
    out.return_type = sdkType(cmd.m_dtRetValType, l);
    out.expected_args = cmd.m_nArgCount;
    out.varargs = abi::HasFlag(cmd.m_wState, abi::CommandState::AllowAppendNewArg);
    out.returns_array = abi::HasFlag(cmd.m_wState, abi::CommandState::ReturnArray);
    if (cmd.m_szName && *cmd.m_szName)
        out.display_name = text::DecodeLibraryText(cmd.m_szName, lib.m_nLanguage);
    else if (cmd.m_szEgName && *cmd.m_szEgName)
        out.display_name = cmd.m_szEgName;
    if (cmd.m_pBeginArgInfo && cmd.m_nArgCount > 0) {
        const auto count = static_cast<size_t>(cmd.m_nArgCount);
        out.default_tokens.reserve(count);
        out.param_types.reserve(count);
        out.param_optional.reserve(count);
        for (int n = 0; n < cmd.m_nArgCount; ++n) {
            const auto &arg = cmd.m_pBeginArgInfo[n];
            out.default_tokens.push_back(defaultValue(arg, lib.m_nLanguage, ctx.sourceCharset));
            out.param_types.push_back(sdkType(arg.m_dtType, l));
            out.param_optional.push_back(
                abi::HasFlag(arg.m_dwState, abi::ArgState::HasDefaultValue) ||
                abi::HasFlag(arg.m_dwState, abi::ArgState::DefaultValueEmpty));
        }
    }
    return out;
}

easy_lang::ResolvedCall handlerCall(const program::Handler &h) {
    easy_lang::ResolvedCall out;
    out.command_id = h.id;
    out.library_slot = 0xFFFEu;
    out.return_type = h.resultType;
    out.expected_args = -1;
    out.display_name = h.name;
    out.param_types.reserve(h.argumentVariables.size());
    for (const auto &arg : h.argumentVariables)
        out.param_types.push_back(arg.type);
    return out;
}

easy_lang::ResolvedCall dllCall(const program::DllCommand &d) {
    easy_lang::ResolvedCall out;
    out.command_id = d.id;
    out.library_slot = 0xFFFDu;
    out.return_type = d.returnType;
    out.expected_args = -1;
    out.display_name = d.name;
    out.param_types.reserve(d.parameterList.size());
    for (const auto &arg : d.parameterList)
        out.param_types.push_back(arg.type);
    return out;
}

bool matchesLibraryQualifier(const Names &ctx, size_t l, std::string_view qualifier) {
    if (qualifier.empty())
        return true;
    if (l == 0u &&
        (same(qualifier, "ert") || same(qualifier, "krnln") ||
         qualifier == "系统核心支持库" || qualifier == "核心支持库"))
        return true;
    const auto &lib = *ctx.libraries[l];
    if (l < ctx.program.libraries.size()) {
        const auto &desc = ctx.program.libraries[l];
        if (sameOrCompact(qualifier, eobjparse::library_identity::stem(desc.file)) ||
            sameOrCompact(qualifier, desc.name))
            return true;
    }
    return lib.m_szName && sameOrCompact(qualifier, text::DecodeLibraryText(lib.m_szName, lib.m_nLanguage));
}

bool matchesModuleQualifier(const Names &ctx, u32 declId, std::string_view primaryName,
                            const std::map<u32, std::vector<std::string>> *perIdAliases,
                            std::string_view qualifier) {
    if (same(qualifier, primaryName))
        return true;
    if (perIdAliases) {
        if (const auto ait = perIdAliases->find(declId); ait != perIdAliases->end()) {
            for (const auto &alias : ait->second)
                if (same(qualifier, alias))
                    return true;
            return false;
        }
    }
    if (ctx.importedDecls) {
        if (const auto mit = ctx.importedDecls->moduleAliases.find(std::string(primaryName));
            mit != ctx.importedDecls->moduleAliases.end()) {
            for (const auto &alias : mit->second)
                if (same(qualifier, alias))
                    return true;
        }
    }
    return false;
}

std::optional<easy_lang::ResolvedCall> findClassMethod(Names &ctx, u32 startOwner,
                                                       std::string_view name, bool allowProtected) {
    if (name.find("::") != std::string_view::npos)
        return std::nullopt;
    u32 owner = startOwner;
    for (size_t depth = 0; owner != 0u && owner != 0xFFFFFFFFu && depth <= ctx.program.assemblies.size(); ++depth) {
        const auto *a = ctx.program.FindAssembly(owner);
        if (!a)
            break;
        const program::Handler *local = nullptr;
        for (auto id : a->members) {
            const auto *h = ctx.program.FindHandler(id);
            const bool imported = ctx.importedHandlers.contains(id);
            const bool isPublic = h && (imported && ctx.importedPublicHandlers
                ? ctx.importedPublicHandlers->contains(id)
                : h->IsPublic());
            const bool allowProtectedBase = allowProtected && !imported;
            if (h && (owner == ctx.handler.assembly || isPublic || allowProtectedBase) &&
                same(name, h->name))
                addCandidate(local, *h, name);
        }
        if (local)
            return handlerCall(*local);
        owner = a->baseClass;
    }
    return std::nullopt;
}

u32 constantValueType(eobjparse::sections::ConstantValue::Kind kind) noexcept {
    using Kind = eobjparse::sections::ConstantValue::Kind;
    switch (kind) {
    case Kind::Number:   return abi::sdt_double;
    case Kind::Boolean:  return abi::sdt_bool;
    case Kind::DateTime: return abi::sdt_date_time;
    case Kind::Text:     return abi::sdt_text;
    case Kind::UInt64:   return abi::sdt_uint64;
    case Kind::Binary:   return abi::sdt_bin;
    default:             return 0u;
    }
}

u32 libConstValueType(abi::ConstType kind) noexcept {
    switch (kind) {
    case abi::ConstType::Num:  return abi::sdt_double;
    case abi::ConstType::Bool: return abi::sdt_bool;
    case abi::ConstType::Text: return abi::sdt_text;
    default:                   return 0u;
    }
}

std::optional<easy_lang::ResolvedCall> EasyclStatementCompileEnv::find_call(std::string_view name_utf8,
                                                                            std::string &out_error) {
    ctx.lastName = std::string(name_utf8);
    const bool callerIsImported = ctx.importedHandlers.contains(ctx.handler.id);

    struct Entry {
        enum class Kind : u8 { Handler, Dll, Sdk };
        Kind kind = Kind::Handler;
        const program::Handler *handler = nullptr;
        const program::DllCommand *dll = nullptr;
        size_t libSlot = 0;
        int cmdIndex = -1;
    };
    std::vector<Entry> entries;

    struct Adapter final : easy_lang::CallLookupAdapter {
        Names &ctx;
        bool callerIsImported;
        std::vector<Entry> &entries;

        Adapter(Names &c, bool imp, std::vector<Entry> &e) noexcept
            : ctx(c), callerIsImported(imp), entries(e) {}

        uint64_t pushHandler(const program::Handler &h) {
            entries.push_back(Entry{Entry::Kind::Handler, &h, nullptr, 0u, -1});
            return static_cast<uint64_t>(entries.size() - 1u);
        }
        uint64_t pushDll(const program::DllCommand &d) {
            entries.push_back(Entry{Entry::Kind::Dll, nullptr, &d, 0u, -1});
            return static_cast<uint64_t>(entries.size() - 1u);
        }
        uint64_t pushSdk(size_t l, int i) {
            entries.push_back(Entry{Entry::Kind::Sdk, nullptr, nullptr, l, i});
            return static_cast<uint64_t>(entries.size() - 1u);
        }

        void lookup_current_class_method(const easy_lang::QualifiedCallName &key,
                                         easy_lang::CallCandidateCollector &out) override {
            const auto *curAsm = ctx.program.FindAssembly(ctx.handler.assembly);
            if (!curAsm || !curAsm->IsClass())
                return;
            u32 owner = ctx.handler.assembly;
            for (size_t depth = 0; owner != 0u && owner != 0xFFFFFFFFu && depth <= ctx.program.assemblies.size(); ++depth) {
                const auto *a = ctx.program.FindAssembly(owner);
                if (!a)
                    break;
                bool foundAtLevel = false;
                for (auto id : a->members) {
                    const auto *h = ctx.program.FindHandler(id);
                    const bool imported = ctx.importedHandlers.contains(id);
                    const bool isPublic = h && (imported && ctx.importedPublicHandlers
                        ? ctx.importedPublicHandlers->contains(id)
                        : h->IsPublic());
                    const bool allowProtectedBase = !imported;
                    if (h && (owner == ctx.handler.assembly || isPublic || allowProtectedBase) &&
                        same(key.name, h->name)) {
                        out.add_payload(pushHandler(*h));
                        foundAtLevel = true;
                    }
                }
                if (foundAtLevel)
                    return;
                owner = a->baseClass;
            }
        }

        void lookup_current_assembly_handler(const easy_lang::QualifiedCallName &key,
                                             easy_lang::CallCandidateCollector &out) override {
            const auto *curAsm = ctx.program.FindAssembly(ctx.handler.assembly);
            if (!curAsm || curAsm->IsClass())
                return;
            if (key.is_qualified() && (callerIsImported || !same(key.qualifier, curAsm->name)))
                return;
            for (const auto &h : ctx.program.handlers) {
                if (h.assembly == curAsm->id && same(key.name, h.name)) {
                    out.add_payload(pushHandler(h));
                    return;
                }
            }
        }

        void lookup_local_dll_command(const easy_lang::QualifiedCallName &key,
                                      easy_lang::CallCandidateCollector &out) override {
            for (const auto &d : ctx.program.dllCommands) {
                if (!callerIsImported && ctx.importedDecls && ctx.importedDecls->dllCommands.contains(d.id))
                    continue;
                if (same(key.name, d.name)) {
                    out.add_payload(pushDll(d));
                    return;
                }
            }
        }

        void lookup_imported_module_dll_command(const easy_lang::QualifiedCallName &key,
                                                easy_lang::CallCandidateCollector &out) override {
            if (callerIsImported || !ctx.importedDecls || ctx.importedDecls->publicDllCommands.empty())
                return;
            for (const auto &d : ctx.program.dllCommands) {
                if (!ctx.importedDecls->publicDllCommands.contains(d.id))
                    continue;
                if (!same(key.name, d.name))
                    continue;
                if (key.is_qualified()) {
                    const auto it = ctx.importedDecls->dllCommands.find(d.id);
                    if (it == ctx.importedDecls->dllCommands.end() ||
                        !matchesModuleQualifier(ctx, d.id, it->second, &ctx.importedDecls->dllCommandAliases, key.qualifier))
                        continue;
                }
                out.add_payload(pushDll(d));
            }
        }

        void lookup_cross_assembly_or_module_handler(const easy_lang::QualifiedCallName &key,
                                                     easy_lang::CallCandidateCollector &out) override {
            for (const auto &h : ctx.program.handlers) {
                if (!same(key.name, h.name))
                    continue;
                const auto *a = ctx.program.FindAssembly(h.assembly);
                if (!a || (!a->IsOrdinary() && !a->IsWindow()))
                    continue;
                const auto it = ctx.importedHandlers.find(h.id);
                const bool imported = (it != ctx.importedHandlers.end());
                const bool isPublic = imported && ctx.importedPublicHandlers
                    ? ctx.importedPublicHandlers->contains(h.id)
                    : h.IsPublic();
                if (imported && !isPublic)
                    continue;
                if (!imported && h.assembly == ctx.handler.assembly)
                    continue;
                // Unqualified non-public subprograms in other window assemblies fall back to Tier 8.
                if (!key.is_qualified() && !imported && a->IsWindow() && !h.IsPublic())
                    continue;
                if (key.is_qualified()) {
                    if (imported) {
                        if (!matchesModuleQualifier(ctx, h.id, it->second,
                                                    ctx.importedDecls ? &ctx.importedDecls->handlerAliases : nullptr,
                                                    key.qualifier))
                            continue;
                    } else if (!same(key.qualifier, a->name)) {
                        continue;
                    }
                }
                out.add_payload(pushHandler(h));
            }
        }

        void lookup_sdk_global_command(const easy_lang::QualifiedCallName &key,
                                       easy_lang::CallCandidateCollector &out) override {
            for (size_t l = 0; l < ctx.libraries.size(); ++l) {
                if (!ctx.libraries[l])
                    continue;
                const auto &lib = *ctx.libraries[l];
                if (!lib.m_pBeginCmdInfo || !matchesLibraryQualifier(ctx, l, key.qualifier))
                    continue;
                for (int i = 0; i < lib.m_nCmdCount; ++i) {
                    const auto &c = lib.m_pBeginCmdInfo[i];
                    // _尝试结束、_并发结束等结构化语句的尾命令在命令面板上隐藏；
                    // spec 已并入 ERT 的 9 个兼容隐藏命令在显式写 spec::命令 时允许回退解析。
                    const bool structural = !l && c.m_wReserved && easyc::command::FindBuiltinCommand(0, static_cast<u32>(i));
                    const bool isHidden = abi::HasFlag(c.m_wState, abi::CommandState::Hidden);
                    const bool isSpecCompatHidden = !structural && isHidden &&
                        lib.m_szGuid && eobjparse::library_identity::matches(lib.m_szGuid, "A512548E76954B6E92C21055517615B0");
                    if (c.m_shtCategory == -1 || (!structural && isHidden && !isSpecCompatHidden) ||
                        abi::HasFlag(c.m_wState, abi::CommandState::Error) || !sdkName(key.name, c, lib))
                        continue;
                    const auto unavailableType = [&](u32 type) {
                        const auto *dt = sdkRecord(ctx, project::TargetAvailability::signature_type(l, type));
                        return dt && abi::HasFlag(dt->m_dwState, abi::DataTypeState::WindowUnit) &&
                               !ctx.target.component(abi::Raw(dt->m_dwState));
                    };
                    const auto commandName = text::DecodeLibraryText(c.m_szName ? c.m_szName : "", lib.m_nLanguage);
                    const bool isUnavailable =
                        !ctx.target.command(l, lib, c, commandName) || unavailableType(c.m_dtRetValType) ||
                        (c.m_nArgCount > 0 && c.m_pBeginArgInfo && std::any_of(c.m_pBeginArgInfo, c.m_pBeginArgInfo + c.m_nArgCount,
                            [&](const auto &arg) { return unavailableType(arg.m_dtType); }));

                    easy_lang::CallCandidate cand;
                    cand.payload = pushSdk(l, i);
                    cand.is_hidden_compat = isSpecCompatHidden;
                    cand.is_unavailable = isUnavailable;
                    out.add(std::move(cand));
                }
            }
        }

        void lookup_implicit_window_root_method(const easy_lang::QualifiedCallName &key,
                                                easy_lang::CallCandidateCollector &out) override {
            // Classic window code can omit the receiver of a method on
            // the current form. Code generation inserts that receiver for
            // a receiver-less member command, so restore the same shape.
            const auto *owner = ctx.program.FindAssembly(ctx.handler.assembly);
            if (!owner || !owner->IsWindow() || !owner->owner)
                return;
            for (const auto &form : ctx.resources.forms) {
                if (form.id != owner->owner || form.units.empty())
                    continue;
                const u32 rootType = form.units.front().dataType;
                const size_t lib = (rootType >> 16) - 1;
                const auto *type = sdkRecord(ctx, rootType);
                if (!type || !type->m_pnCmdsIndex || rootType < 0x10000u ||
                    lib >= ctx.libraries.size() || !ctx.libraries[lib] || !ctx.libraries[lib]->m_pBeginCmdInfo)
                    break;
                for (int i = 0; i < type->m_nCmdCount; ++i) {
                    const int index = type->m_pnCmdsIndex[i];
                    if (index < 0 || index >= ctx.libraries[lib]->m_nCmdCount)
                        continue;
                    const auto &cmd = ctx.libraries[lib]->m_pBeginCmdInfo[index];
                    const auto commandName = text::DecodeLibraryText(
                        cmd.m_szName ? cmd.m_szName : "", ctx.libraries[lib]->m_nLanguage);
                    if (cmd.is_hidden() || cmd.is_error() ||
                        !ctx.target.command(lib, *ctx.libraries[lib], cmd, commandName) ||
                        !sdkName(key.name, cmd, *ctx.libraries[lib]))
                        continue;
                    easy_lang::CallCandidate cand;
                    cand.payload = pushSdk(lib, index);
                    cand.implicit_form_label = form.name;
                    cand.implicit_method_label = commandName;
                    out.add(std::move(cand));
                    return;
                }
                break;
            }
        }

        void lookup_cross_window_private_handler(const easy_lang::QualifiedCallName &key,
                                                 easy_lang::CallCandidateCollector &out) override {
            for (const auto &h : ctx.program.handlers) {
                if (h.assembly == ctx.handler.assembly || h.IsPublic() || !same(key.name, h.name))
                    continue;
                const auto *a = ctx.program.FindAssembly(h.assembly);
                if (!a || !a->IsWindow())
                    continue;
                if (ctx.importedHandlers.contains(h.id))
                    continue;
                out.add_payload(pushHandler(h));
            }
        }
    };

    Adapter adapter(ctx, callerIsImported, entries);
    easy_lang::CallResolveOptions opts;
    opts.unavailable_sdk_policy = easy_lang::UnavailableSdkPolicy::EmitUniqueForReachability;
    opts.emit_implicit_window_warning = false;
    const easy_lang::CallResolveResult res = easy_lang::resolve_call(name_utf8, adapter, opts);
    if (res.status == easy_lang::CallResolveStatus::Ambiguous) {
        out_error = res.error;
        throw std::runtime_error(res.error);
    }
    if (!res.resolved())
        return std::nullopt;
    const auto &chosen = entries[static_cast<size_t>(res.selected->payload)];
    switch (chosen.kind) {
    case Entry::Kind::Handler: return handlerCall(*chosen.handler);
    case Entry::Kind::Dll:     return dllCall(*chosen.dll);
    case Entry::Kind::Sdk:     return sdkCall(ctx, chosen.libSlot, chosen.cmdIndex);
    }
    return std::nullopt;
}

std::optional<easy_lang::ResolvedCall> EasyclStatementCompileEnv::resolve_syntax_call(uint16_t syntax_key,
                                                                                      std::string & /*out_error*/) {
    if (!ctx.libraries.empty() && ctx.libraries.front()) {
        const auto &core = *ctx.libraries.front();
        if (core.m_pBeginCmdInfo) {
            for (int i = 0; i < core.m_nCmdCount; ++i) {
                if (core.m_pBeginCmdInfo[i].m_wReserved == syntax_key)
                    return sdkCall(ctx, 0, i);
            }
        }
    }
    return std::nullopt;
}

std::optional<easy_lang::ResolvedCall> EasyclStatementCompileEnv::resolve_json_ctor(bool is_array,
                                                                                    std::string &out_error) {
    const std::string_view targetName = is_array ? "_JSON数组" : "_JSON对象";
    const int preferredIndex = is_array ? 751 : 750;
    if (!ctx.libraries.empty() && ctx.libraries.front()) {
        const auto &core = *ctx.libraries.front();
        if (core.m_pBeginCmdInfo) {
            if (core.m_nCmdCount > preferredIndex &&
                !abi::HasFlag(core.m_pBeginCmdInfo[preferredIndex].m_wState, abi::CommandState::Error) &&
                sdkName(targetName, core.m_pBeginCmdInfo[preferredIndex], core))
                return sdkCall(ctx, 0, preferredIndex);
            for (int i = 0; i < core.m_nCmdCount; ++i) {
                const auto &c = core.m_pBeginCmdInfo[i];
                if (!abi::HasFlag(c.m_wState, abi::CommandState::Error) && sdkName(targetName, c, core))
                    return sdkCall(ctx, 0, i);
            }
        }
    }
    return easy_lang::StatementCompileEnv::resolve_json_ctor(is_array, out_error);
}

std::optional<easy_lang::ResolvedCall> EasyclStatementCompileEnv::find_member_call(uint32_t owner_type,
                                                                                   std::string_view method_utf8,
                                                                                   std::string & /*out_error*/) {
    ctx.lastName = std::string(method_utf8);
    u32 sdkOwner = owner_type;
    if (!ctx.target.universal) {
        for (const auto &f : ctx.resources.forms) {
            if (f.id != owner_type)
                continue;
            if (!f.units.empty() && f.units.front().dataType)
                sdkOwner = f.units.front().dataType;
            else
                sdkOwner = 0x10001u;
            break;
        }
    }
    if (const auto *t = sdkRecord(ctx, sdkOwner)) {
        const size_t lib = (sdkOwner >> 16) - 1;
        if (t->m_pnCmdsIndex && ctx.libraries[lib]->m_pBeginCmdInfo) {
            for (int i = 0; i < t->m_nCmdCount; ++i) {
                const int index = t->m_pnCmdsIndex[i];
                if (index < 0 || index >= ctx.libraries[lib]->m_nCmdCount) continue;
                const auto &cmd = ctx.libraries[lib]->m_pBeginCmdInfo[index];
                if (!cmd.is_hidden() && !cmd.is_error() && sdkName(method_utf8, cmd, *ctx.libraries[lib]))
                    return sdkCall(ctx, lib, index);
            }
        }
        // Classic Win32 window units inherit base methods from the base 窗口 type in win32/core:
        // - Visual WindowUnits (!FunctionProvider, excluding 菜单) inherit all non-form-only methods
        //   (excluding 428 取标记组件 / 430 置外形图片 / 432 激活 / 450 置托盘图标 / 451 弹出托盘菜单).
        // - Functional WindowUnits (FunctionProvider, e.g. 时钟 / 外部数据库 / 客户 / 服务器 / 端口)
        //   inherit the universal component lifecycle method 销毁 (cmd 216 / 0xD8), matching e.exe.
        const bool isFunctionProvider =
            abi::HasFlag(t->m_dwState, abi::DataTypeState::FunctionProvider);
        const bool isBaseMenu =
            (sdkOwner & 0xFFFFu) == (edk::ids::kFormMenuDataType & 0xFFFFu) &&
            (eobjparse::library_identity::matches(ctx.libraries[lib]->m_szGuid ? ctx.libraries[lib]->m_szGuid : "", abi::kWin32LibraryGuid) ||
             eobjparse::library_identity::matches(ctx.libraries[lib]->m_szGuid ? ctx.libraries[lib]->m_szGuid : "", abi::kCoreLibraryGuid));
        const bool isBaseWindow =
            (sdkOwner & 0xFFFFu) == 1u &&
            (eobjparse::library_identity::matches(ctx.libraries[lib]->m_szGuid ? ctx.libraries[lib]->m_szGuid : "", abi::kWin32LibraryGuid) ||
             eobjparse::library_identity::matches(ctx.libraries[lib]->m_szGuid ? ctx.libraries[lib]->m_szGuid : "", abi::kCoreLibraryGuid));
        if (!ctx.target.universal && !isBaseMenu && !isBaseWindow &&
            abi::HasFlag(t->m_dwState, abi::DataTypeState::WindowUnit)) {
            for (size_t bl = 0; bl < ctx.libraries.size(); ++bl) {
                const auto *binfo = ctx.libraries[bl];
                if (!binfo || !binfo->m_szGuid || !binfo->m_pDataType || binfo->m_nDataTypeCount <= 0 ||
                    !binfo->m_pBeginCmdInfo)
                    continue;
                if (!eobjparse::library_identity::matches(binfo->m_szGuid, abi::kWin32LibraryGuid) &&
                    !eobjparse::library_identity::matches(binfo->m_szGuid, abi::kCoreLibraryGuid))
                    continue;
                const auto &baseWin = binfo->m_pDataType[0];
                if (abi::HasFlag(baseWin.m_dwState, abi::DataTypeState::Error) ||
                    baseWin.m_nCmdCount <= 0 || !baseWin.m_pnCmdsIndex)
                    continue;
                for (int i = 0; i < baseWin.m_nCmdCount; ++i) {
                    const int index = baseWin.m_pnCmdsIndex[i];
                    if (index < 0 || index >= binfo->m_nCmdCount) continue;
                    if (isFunctionProvider) {
                        if (index != 216) continue;
                    } else if (index == 428 || index == 430 || index == 432 || index == 450 || index == 451) {
                        continue;
                    }
                    const auto &cmd = binfo->m_pBeginCmdInfo[index];
                    if (!cmd.is_hidden() && !cmd.is_error() && sdkName(method_utf8, cmd, *binfo))
                        return sdkCall(ctx, bl, index);
                }
            }
        }
    }
    if (ctx.program.FindAssembly(owner_type))
        return findClassMethod(ctx, owner_type, method_utf8, false);
    return std::nullopt;
}

std::optional<easy_lang::ResolvedCall> EasyclStatementCompileEnv::find_owner_call(uint32_t owner_type,
                                                                                  std::string_view method_utf8,
                                                                                  std::string & /*out_error*/) {
    ctx.lastName = std::string(method_utf8);
    return findClassMethod(ctx, owner_type, method_utf8, true);
}

} // namespace easyc::codegen::saved_statement_detail
