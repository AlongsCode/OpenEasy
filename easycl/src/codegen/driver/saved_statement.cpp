#include "saved_statement.hpp"
#include "easy_lang/statement_compiler.hpp"
#include "easyc/util/text.hpp"
#include "easyc/util/library_text.hpp"
#include "easyc/command/builtin.hpp"
#include "eobjparse/library_identity.hpp"
#include "sdk/property.hpp"
#include "edk/ids.hpp"
#include "edk/universal_event.hpp"
#include "easyc/program/statement.hpp"
#include "easyc/util/reader.hpp"
#include "eobjparse/binary_io.hpp"
#include <algorithm>
#include <stdexcept>

namespace easyc::codegen
{
    namespace
    {
        namespace abi = edk::abi;

        struct Names
        {
            const program::ProgramModel &program;
            const program::Handler &handler;
            const eobjparse::sections::ProgramResource &resources;
            const std::vector<const abi::lib_info *> &libraries;
            text::Charset sourceCharset;
            const std::map<u32, std::string>& importedHandlers;
            const std::set<u32>* importedPublicHandlers = nullptr;
            const ImportedDeclarationVisibility* importedDecls = nullptr;
            project::TargetAvailability target;
            std::string lastName;
            const std::vector<eobjparse::universal::Control>& controls;
            bool referencedControl = false;
            std::string unresolvedReference;
        };

        template <class T>
        void append(edk::bytes &out, T value)
        {
            out.append(&value, sizeof(value));
        }

        bool same(std::string_view name, std::string_view candidate)
        {
            const auto fold = [](unsigned char c) { return c >= 'A' && c <= 'Z' ? c + 32 : int(c); };
            return std::ranges::equal(name, candidate, {}, fold, fold);
        }

        template<class Record>
        bool sdkName(std::string_view name, const Record &record, const abi::lib_info &library)
        {
            const auto matches = [&](const char *bytes) {
                return bytes && same(name, text::DecodeLibraryText(bytes, library.m_nLanguage));
            };
            return matches(record.m_szName) || matches(record.m_szEgName);
        }

        u32 sdkType(u32 type, size_t lib)
        {
            return type && !(type >> 16) ? u32((lib + 1) << 16) | type : type;
        }
        const abi::lib_data_type_info *sdkRecord(Names &ctx, u32 type)
        {
            const u32 lib = type >> 16, index = type & 65535;
            if (!lib || lib > ctx.libraries.size() || !index || !ctx.libraries[lib - 1])
                return nullptr;
            const auto &info = *ctx.libraries[lib - 1];
            return info.m_pDataType && info.m_nDataTypeCount > 0 && index <= u32(info.m_nDataTypeCount)
                ? info.m_pDataType + index - 1 : nullptr;
        }
        u32 resolveFontType(Names &ctx, u32 defaultType = abi::kFontDataType)
        {
            if (const auto *sdk = sdkRecord(ctx, defaultType);
                sdk && !abi::HasFlag(sdk->m_dwState, abi::DataTypeState::Error) && sdk->m_nElementCount > 0)
                return defaultType;
            const u16 fontIdx = static_cast<u16>(abi::kFontDataType & 0xFFFFu);
            for (size_t i = 0; i < ctx.libraries.size(); ++i)
            {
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
                if (fontIdx > 0 && int(fontIdx) <= info->m_nDataTypeCount)
                {
                    const auto &dt = info->m_pDataType[fontIdx - 1];
                    const bool unnamed = (!dt.m_szEgName || !*dt.m_szEgName) && (!dt.m_szName || !*dt.m_szName);
                    if (!abi::HasFlag(dt.m_dwState, abi::DataTypeState::Error) && dt.m_nElementCount > 0 &&
                        (unnamed || isFontDesc(dt)))
                        return (static_cast<u32>(i + 1) << 16) | fontIdx;
                }
                for (int j = 0; j < info->m_nDataTypeCount; ++j)
                {
                    if (isFontDesc(info->m_pDataType[j]))
                        return (static_cast<u32>(i + 1) << 16) | static_cast<u32>(j + 1);
                }
            }
            return defaultType;
        }
        edk::bytes defaultValue(const abi::arg_info &arg, abi::lang language, text::Charset sourceCharset)
        {
            edk::bytes out;
            if (!abi::HasFlag(arg.m_dwState, abi::ArgState::HasDefaultValue))
                return out;
            if ((arg.m_dtType & 0xffff00ffu) == 0x80000001u)
            {
                out.push_back(0x17);
                append(out, double(arg.m_nDefault));
            }
            else if (arg.m_dtType == abi::sdt_bool)
            {
                out.push_back(0x18);
                append(out, u16(arg.m_nDefault ? 65535 : 0));
            }
            else if (arg.m_dtType == abi::sdt_text && arg.m_nDefault)
            {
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
                                   bool &isArray, u8 &arrayDims) noexcept
        {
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

        easy_lang::ResolvedCall sdkCall(Names &ctx, size_t l, int i)
        {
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
            if (cmd.m_pBeginArgInfo && cmd.m_nArgCount > 0)
            {
                const auto count = static_cast<size_t>(cmd.m_nArgCount);
                out.default_tokens.reserve(count);
                out.param_types.reserve(count);
                out.param_optional.reserve(count);
                for (int n = 0; n < cmd.m_nArgCount; ++n)
                {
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

        easy_lang::ResolvedCall handlerCall(const program::Handler &h)
        {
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

        easy_lang::ResolvedCall dllCall(const program::DllCommand &d)
        {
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

        template <class T>
        void addCandidate(const T *&candidate, const T &found, std::string_view name)
        {
            if (candidate)
                throw std::runtime_error("名称“" + std::string(name) + "”存在多个同名定义，请使用 程序集名::名称 或 模块名::名称 明确指定");
            candidate = &found;
        }

        std::string stripSpaces(std::string_view s)
        {
            std::string out;
            out.reserve(s.size());
            for (size_t i = 0; i < s.size();)
            {
                if (s[i] == ' ' || s[i] == '\t')
                {
                    ++i;
                }
                else if (s.substr(i).starts_with("\xE3\x80\x80")) // U+3000
                {
                    i += 3u;
                }
                else
                {
                    out.push_back(s[i++]);
                }
            }
            return out;
        }

        bool sameOrCompact(std::string_view qualifier, std::string_view candidate)
        {
            if (candidate.empty())
                return false;
            if (same(qualifier, candidate))
                return true;
            const std::string compact = stripSpaces(candidate);
            return compact.size() != candidate.size() && same(qualifier, compact);
        }

        bool matchesLibraryQualifier(const Names &ctx, size_t l, std::string_view qualifier)
        {
            if (qualifier.empty())
                return true;
            if (l == 0u &&
                (same(qualifier, "ert") || same(qualifier, "krnln") ||
                 qualifier == "系统核心支持库" || qualifier == "核心支持库"))
                return true;
            const auto &lib = *ctx.libraries[l];
            if (l < ctx.program.libraries.size())
            {
                const auto &desc = ctx.program.libraries[l];
                if (sameOrCompact(qualifier, eobjparse::library_identity::stem(desc.file)) ||
                    sameOrCompact(qualifier, desc.name))
                    return true;
            }
            return lib.m_szName && sameOrCompact(qualifier, text::DecodeLibraryText(lib.m_szName, lib.m_nLanguage));
        }

        bool matchesModuleQualifier(const Names &ctx, u32 declId, std::string_view primaryName,
                                    const std::map<u32, std::vector<std::string>> *perIdAliases,
                                    std::string_view qualifier)
        {
            if (same(qualifier, primaryName))
                return true;
            if (perIdAliases)
            {
                if (const auto ait = perIdAliases->find(declId); ait != perIdAliases->end())
                {
                    for (const auto &alias : ait->second)
                        if (same(qualifier, alias))
                            return true;
                    return false;
                }
            }
            if (ctx.importedDecls)
            {
                if (const auto mit = ctx.importedDecls->moduleAliases.find(std::string(primaryName));
                    mit != ctx.importedDecls->moduleAliases.end())
                {
                    for (const auto &alias : mit->second)
                        if (same(qualifier, alias))
                            return true;
                }
            }
            return false;
        }

        std::optional<easy_lang::ResolvedCall> findClassMethod(Names &ctx, u32 startOwner,
                                                               std::string_view name, bool allowProtected)
        {
            if (name.find("::") != std::string_view::npos)
                return std::nullopt;
            u32 owner = startOwner;
            for (size_t depth = 0; owner != 0u && owner != 0xFFFFFFFFu && depth <= ctx.program.assemblies.size(); ++depth)
            {
                const auto *a = ctx.program.FindAssembly(owner);
                if (!a)
                    break;
                const program::Handler *local = nullptr;
                for (auto id : a->members)
                {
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

        u32 constantValueType(eobjparse::sections::ConstantValue::Kind kind) noexcept
        {
            using Kind = eobjparse::sections::ConstantValue::Kind;
            switch (kind)
            {
            case Kind::Number:   return abi::sdt_double;
            case Kind::Boolean:  return abi::sdt_bool;
            case Kind::DateTime: return abi::sdt_date_time;
            case Kind::Text:     return abi::sdt_text;
            case Kind::UInt64:   return abi::sdt_uint64;
            case Kind::Binary:   return abi::sdt_bin;
            default:             return 0u;
            }
        }

        u32 libConstValueType(abi::ConstType kind) noexcept
        {
            switch (kind)
            {
            case abi::ConstType::Num:  return abi::sdt_double;
            case abi::ConstType::Bool: return abi::sdt_bool;
            case abi::ConstType::Text: return abi::sdt_text;
            default:                   return 0u;
            }
        }

        template <class List>
        std::optional<easy_lang::ResolvedReference> variable(const List &list, std::string_view name, bool isParam)
        {
            const typename List::value_type *candidate = nullptr;
            for (const auto &v : list)
                if (same(name, v.name))
                    addCandidate(candidate, v, name);
            if (!candidate)
                return std::nullopt;
            easy_lang::ResolvedReference out;
            out.id = candidate->id;
            out.type = candidate->type ? candidate->type : abi::sdt_int;
            fillVariableArrayInfo(*candidate, isParam, out.is_array, out.array_dims);
            return out;
        }

        class EasyclStatementCompileEnv final : public easy_lang::StatementCompileEnv
        {
        public:
            explicit EasyclStatementCompileEnv(Names &names) noexcept : ctx(names) {}

            std::optional<easy_lang::ResolvedCall> find_call(std::string_view name_utf8,
                                                             std::string & /*out_error*/) override
            {
                ctx.lastName = std::string(name_utf8);
                const auto split = name_utf8.find("::");
                const auto qualifier = split == std::string_view::npos ? std::string_view{} : name_utf8.substr(0, split);
                const auto name = qualifier.empty() ? name_utf8 : name_utf8.substr(split + 2);
                const bool callerIsImported = ctx.importedHandlers.contains(ctx.handler.id);
                if (qualifier.empty())
                {
                    if (auto method = findClassMethod(ctx, ctx.handler.assembly, name, true))
                        return method;
                }
                if (const auto *curAsm = ctx.program.FindAssembly(ctx.handler.assembly);
                    curAsm && !curAsm->IsClass() &&
                    (qualifier.empty() || (!callerIsImported && same(qualifier, curAsm->name))))
                {
                    for (const auto &h : ctx.program.handlers)
                    {
                        if (h.assembly == curAsm->id && same(name, h.name))
                            return handlerCall(h);
                    }
                }
                if (qualifier.empty())
                {
                    for (const auto &d : ctx.program.dllCommands)
                    {
                        if (!callerIsImported && ctx.importedDecls && ctx.importedDecls->dllCommands.contains(d.id))
                            continue;
                        if (same(name, d.name))
                            return dllCall(d);
                    }
                }
                const program::DllCommand *importedDllCandidate = nullptr;
                if (!callerIsImported && ctx.importedDecls && !ctx.importedDecls->publicDllCommands.empty())
                {
                    for (const auto &d : ctx.program.dllCommands)
                    {
                        if (!ctx.importedDecls->publicDllCommands.contains(d.id)) continue;
                        if (!same(name, d.name)) continue;
                        if (!qualifier.empty())
                        {
                            const auto it = ctx.importedDecls->dllCommands.find(d.id);
                            if (it == ctx.importedDecls->dllCommands.end() ||
                                !matchesModuleQualifier(ctx, d.id, it->second, &ctx.importedDecls->dllCommandAliases, qualifier))
                                continue;
                        }
                        addCandidate(importedDllCandidate, d, ctx.lastName);
                    }
                }
                if (importedDllCandidate)
                    return dllCall(*importedDllCandidate);
                const program::Handler *candidate = nullptr;
                for (const auto &h : ctx.program.handlers)
                {
                    if (!same(name, h.name)) continue;
                    const auto *a = ctx.program.FindAssembly(h.assembly);
                    if (!a || (!a->IsOrdinary() && !a->IsWindow())) continue;
                    const auto it = ctx.importedHandlers.find(h.id);
                    const bool imported = (it != ctx.importedHandlers.end());
                    const bool isPublic = imported && ctx.importedPublicHandlers
                        ? ctx.importedPublicHandlers->contains(h.id)
                        : h.IsPublic();
                    if (imported && !isPublic) continue;
                    if (!qualifier.empty())
                    {
                        if (imported)
                        {
                            if (!matchesModuleQualifier(ctx, h.id, it->second,
                                                        ctx.importedDecls ? &ctx.importedDecls->handlerAliases : nullptr,
                                                        qualifier))
                                continue;
                        }
                        else if (!same(qualifier, a->name))
                        {
                            continue;
                        }
                    }
                    addCandidate(candidate, h, ctx.lastName);
                }
                size_t selected = 0;
                int command = -1;
                size_t hiddenSelected = 0;
                int hiddenCommand = -1;
                size_t unavailableSlot = 0;
                int unavailable = -1;
                size_t hiddenUnavailableSlot = 0;
                int hiddenUnavailable = -1;
                for (size_t l = 0; l < ctx.libraries.size(); ++l)
                {
                    if (!ctx.libraries[l]) continue;
                    const auto &lib = *ctx.libraries[l];
                    if (!lib.m_pBeginCmdInfo || !matchesLibraryQualifier(ctx, l, qualifier))
                        continue;
                    for (int i = 0; i < lib.m_nCmdCount; ++i)
                    {
                        const auto &c = lib.m_pBeginCmdInfo[i];
                        // _尝试结束、_并发结束等结构化语句的尾命令在命令面板上隐藏；
                        // spec 已并入 ERT 的 9 个兼容隐藏命令在显式写 spec::命令 时允许兜底解析。
                        const bool structural = !l && c.m_wReserved && easyc::command::FindBuiltinCommand(0, static_cast<u32>(i));
                        const bool isHidden = abi::HasFlag(c.m_wState, abi::CommandState::Hidden);
                        const bool isSpecCompatHidden = !qualifier.empty() && !structural && isHidden &&
                            lib.m_szGuid && eobjparse::library_identity::matches(lib.m_szGuid, "A512548E76954B6E92C21055517615B0");
                        if (c.m_shtCategory == -1 || (!structural && isHidden && !isSpecCompatHidden) ||
                            abi::HasFlag(c.m_wState, abi::CommandState::Error) || !sdkName(name, c, lib)) continue;
                        const auto unavailableType = [&](u32 type) {
                            const auto *dt = sdkRecord(ctx, project::TargetAvailability::signature_type(l, type));
                            return dt && abi::HasFlag(dt->m_dwState, abi::DataTypeState::WindowUnit) &&
                                   !ctx.target.component(abi::Raw(dt->m_dwState));
                        };
                        const auto commandName = text::DecodeLibraryText(c.m_szName ? c.m_szName : "", lib.m_nLanguage);
                        if (!ctx.target.command(l, lib, c, commandName) || unavailableType(c.m_dtRetValType) ||
                            (c.m_nArgCount > 0 && c.m_pBeginArgInfo && std::any_of(c.m_pBeginArgInfo, c.m_pBeginArgInfo + c.m_nArgCount,
                                [&](const auto &arg) { return unavailableType(arg.m_dtType); })))
                        {
                            if (isSpecCompatHidden)
                            {
                                hiddenUnavailableSlot = l;
                                hiddenUnavailable = hiddenUnavailable == -1 ? i : -2;
                            }
                            else
                            {
                                unavailableSlot = l;
                                unavailable = unavailable == -1 ? i : -2;
                            }
                            continue;
                        }
                        if (isSpecCompatHidden)
                        {
                            if (hiddenCommand >= 0)
                                hiddenCommand = -2;
                            else
                            {
                                hiddenSelected = l;
                                hiddenCommand = i;
                            }
                            continue;
                        }
                        if (candidate || command >= 0)
                            throw std::runtime_error("命令“" + ctx.lastName + "”有多个定义，请使用 程序集名::子程序、模块名::命令 或 支持库名::命令。");
                        selected = l;
                        command = i;
                    }
                }
                if (candidate)
                    return handlerCall(*candidate);
                if (command < 0 && hiddenCommand >= 0)
                    return sdkCall(ctx, hiddenSelected, hiddenCommand);
                // 无可用候选时把唯一受限符号交给可达性检查，使诊断可以定位到使用它的语句。
                if (command < 0 && unavailable >= 0)
                    return sdkCall(ctx, unavailableSlot, unavailable);
                if (command < 0 && unavailable == -1 && hiddenUnavailable >= 0)
                    return sdkCall(ctx, hiddenUnavailableSlot, hiddenUnavailable);
                if (command < 0 && qualifier.empty())
                {
                    // Classic window code can omit the receiver of a method on
                    // the current form. Code generation inserts that receiver for
                    // a receiver-less member command, so restore the same shape.
                    const auto *owner = ctx.program.FindAssembly(ctx.handler.assembly);
                    if (owner && owner->IsWindow() && owner->owner)
                    {
                        for (const auto &form : ctx.resources.forms)
                        {
                            if (form.id != owner->owner || form.units.empty()) continue;
                            const u32 rootType = form.units.front().dataType;
                            const size_t lib = (rootType >> 16) - 1;
                            const auto *type = sdkRecord(ctx, rootType);
                            if (!type || !type->m_pnCmdsIndex || rootType < 0x10000u ||
                                lib >= ctx.libraries.size() || !ctx.libraries[lib] || !ctx.libraries[lib]->m_pBeginCmdInfo)
                                break;
                            for (int i = 0; i < type->m_nCmdCount; ++i)
                            {
                                const int index = type->m_pnCmdsIndex[i];
                                if (index < 0 || index >= ctx.libraries[lib]->m_nCmdCount) continue;
                                const auto &cmd = ctx.libraries[lib]->m_pBeginCmdInfo[index];
                                const auto commandName = text::DecodeLibraryText(
                                    cmd.m_szName ? cmd.m_szName : "", ctx.libraries[lib]->m_nLanguage);
                                if (cmd.is_hidden() || cmd.is_error() ||
                                    !ctx.target.command(lib, *ctx.libraries[lib], cmd, commandName) ||
                                    !sdkName(name, cmd, *ctx.libraries[lib]))
                                    continue;
                                return sdkCall(ctx, lib, index);
                            }
                            break;
                        }
                    }
                }
                if (command < 0)
                    return std::nullopt;
                return sdkCall(ctx, selected, command);
            }

            std::optional<easy_lang::ResolvedCall> resolve_syntax_call(uint16_t syntax_key,
                                                                       std::string & /*out_error*/) override
            {
                if (!ctx.libraries.empty() && ctx.libraries.front())
                {
                    const auto &core = *ctx.libraries.front();
                    if (core.m_pBeginCmdInfo)
                    {
                        for (int i = 0; i < core.m_nCmdCount; ++i)
                        {
                            if (core.m_pBeginCmdInfo[i].m_wReserved == syntax_key)
                                return sdkCall(ctx, 0, i);
                        }
                    }
                }
                return std::nullopt;
            }

            std::optional<easy_lang::ResolvedCall> resolve_json_ctor(bool is_array,
                                                                     std::string &out_error) override
            {
                const std::string_view targetName = is_array ? "_JSON数组" : "_JSON对象";
                const int preferredIndex = is_array ? 751 : 750;
                if (!ctx.libraries.empty() && ctx.libraries.front())
                {
                    const auto &core = *ctx.libraries.front();
                    if (core.m_pBeginCmdInfo)
                    {
                        if (core.m_nCmdCount > preferredIndex &&
                            !abi::HasFlag(core.m_pBeginCmdInfo[preferredIndex].m_wState, abi::CommandState::Error) &&
                            sdkName(targetName, core.m_pBeginCmdInfo[preferredIndex], core))
                            return sdkCall(ctx, 0, preferredIndex);
                        for (int i = 0; i < core.m_nCmdCount; ++i)
                        {
                            const auto &c = core.m_pBeginCmdInfo[i];
                            if (!abi::HasFlag(c.m_wState, abi::CommandState::Error) && sdkName(targetName, c, core))
                                return sdkCall(ctx, 0, i);
                        }
                    }
                }
                return easy_lang::StatementCompileEnv::resolve_json_ctor(is_array, out_error);
            }

            std::optional<easy_lang::ResolvedReference> find_reference(std::string_view name_utf8,
                                                                       bool /*is_assignment_lhs*/,
                                                                       bool speculative,
                                                                       std::string & /*out_error*/) override
            {
                if (!speculative)
                    ctx.lastName = std::string(name_utf8);
                if (auto ref = variable(ctx.handler.argumentVariables, name_utf8, true))
                    return ref;
                if (auto ref = variable(ctx.handler.localVariables, name_utf8, false))
                    return ref;
                const auto *a = ctx.program.FindAssembly(ctx.handler.assembly);
                // Class preparation subsequently flattens base fields into the derived assembly.
                const auto *owner = a;
                for (size_t depth = 0; owner && depth <= ctx.program.assemblies.size(); ++depth)
                {
                    if (auto ref = variable(owner->variableList, name_utf8, false))
                        return ref;
                    owner = (owner->baseClass != 0u && owner->baseClass != 0xFFFFFFFFu)
                        ? ctx.program.FindAssembly(owner->baseClass)
                        : nullptr;
                }
                // Match IDE precedence: own units are local to the window, while
                // other forms and qualified references follow globals.
                const auto control = std::ranges::find_if(ctx.controls, [&](const auto &c) { return same(name_utf8, c.name); });
                const auto local = control != ctx.controls.end() && a && a->owner &&
                    std::ranges::any_of(ctx.resources.forms, [&](const auto &f) {
                        return f.id == a->owner && f.name == control->window;
                    });
                const bool callerIsImported = ctx.importedHandlers.contains(ctx.handler.id);
                if (!local)
                {
                    if (!callerIsImported && ctx.importedDecls && !ctx.importedDecls->globals.empty())
                    {
                        const program::GlobalVariable *hostGlobal = nullptr;
                        for (const auto &g : ctx.program.globals)
                            if (!ctx.importedDecls->globals.contains(g.id) && same(name_utf8, g.name))
                                addCandidate(hostGlobal, g, name_utf8);
                        if (hostGlobal)
                        {
                            easy_lang::ResolvedReference out;
                            out.id = hostGlobal->id;
                            out.type = hostGlobal->type ? hostGlobal->type : abi::sdt_int;
                            fillVariableArrayInfo(*hostGlobal, false, out.is_array, out.array_dims);
                            return out;
                        }
                        const program::GlobalVariable *modGlobal = nullptr;
                        for (const auto &g : ctx.program.globals)
                            if (ctx.importedDecls->publicGlobals.contains(g.id) && same(name_utf8, g.name))
                                addCandidate(modGlobal, g, name_utf8);
                        if (modGlobal)
                        {
                            easy_lang::ResolvedReference out;
                            out.id = modGlobal->id;
                            out.type = modGlobal->type ? modGlobal->type : abi::sdt_int;
                            fillVariableArrayInfo(*modGlobal, false, out.is_array, out.array_dims);
                            return out;
                        }
                    }
                    else if (auto ref = variable(ctx.program.globals, name_utf8, false))
                        return ref;
                }
                if (control != ctx.controls.end())
                {
                    if (!control->id)
                    {
                        if (speculative)
                            return std::nullopt;
                        throw std::runtime_error("窗口或组件没有资源 ID：" + control->name);
                    }
                    if (!speculative)
                        ctx.referencedControl = true;
                    easy_lang::ResolvedReference ref;
                    ref.id = control->id;
                    ref.type = control->type;
                    return ref;
                }
                if (a && a->IsClass())
                {
                    u32 baseId = a->baseClass;
                    for (size_t depth = 0; baseId != 0u && baseId != 0xFFFFFFFFu && depth <= ctx.program.assemblies.size(); ++depth)
                    {
                        const auto *base = ctx.program.FindAssembly(baseId);
                        if (!base)
                            break;
                        if (same(name_utf8, base->name))
                        {
                            easy_lang::ResolvedReference ref;
                            ref.id = base->id;
                            ref.type = base->id;
                            ref.owner_only = true;
                            return ref;
                        }
                        baseId = base->baseClass;
                    }
                }
                if (ctx.target.universal)
                    return std::nullopt;
                // 先匹配所有可见顶层窗口名（0x52xxxxxx），再匹配当前窗口子控件/菜单，
                // 避免“主窗口按钮与子窗口同名”（如 载入 (备份还原, , 假)）因窗体遍历顺序被误绑定到按钮。
                for (const auto &f : ctx.resources.forms)
                {
                    if (!callerIsImported && ctx.importedDecls && ctx.importedDecls->forms.contains(f.id))
                        continue;
                    if (same(name_utf8, f.name))
                    {
                        easy_lang::ResolvedReference ref;
                        ref.id = f.id;
                        ref.type = f.id;
                        return ref;
                    }
                }
                for (const auto &f : ctx.resources.forms)
                {
                    if (!callerIsImported && ctx.importedDecls && ctx.importedDecls->forms.contains(f.id))
                        continue;
                    if (f.record.assemblyId == ctx.handler.assembly || (a && a->owner == f.id))
                    {
                        for (const auto &u : f.units)
                            if (same(name_utf8, u.name))
                            {
                                easy_lang::ResolvedReference ref;
                                ref.id = u.id;
                                ref.type = u.dataType;
                                return ref;
                            }
                        for (const auto &m : f.menus)
                            if (same(name_utf8, m.name))
                            {
                                easy_lang::ResolvedReference ref;
                                ref.id = m.id;
                                ref.type = m.dataType;
                                return ref;
                            }
                    }
                }
                // Classic Win32 window code can omit the window name when accessing
                // properties of the current form itself (e.g. 可视 ＝ 真 / 标题 ＝ ...).
                if (a && a->IsWindow())
                {
                    for (const auto &f : ctx.resources.forms)
                    {
                        if (f.record.assemblyId != ctx.handler.assembly && a->owner != f.id) continue;
                        const u32 rootUnitId = !f.units.empty() ? f.units.front().id : f.id;
                        const u32 rootType = (!f.units.empty() && f.units.front().dataType)
                            ? f.units.front().dataType
                            : 0x10001u;
                        if (const auto *libType = sdkRecord(ctx, rootType))
                        {
                            const size_t lib = (rootType >> 16) - 1;
                            if (libType->m_pPropertyBegin)
                            {
                                for (int i = 0; i < libType->m_nPropertyCount; ++i)
                                {
                                    const auto &prop = libType->m_pPropertyBegin[i];
                                    if (!abi::HasFlag(prop.m_wState, abi::PropertyState::Hidden) &&
                                        sdkName(name_utf8, prop, *ctx.libraries[lib]))
                                    {
                                        u32 propType = propertyType(prop.m_shtType);
                                        if (prop.m_shtType == abi::PropertyKind::Font)
                                            propType = resolveFontType(ctx, propType);
                                        if (!propType)
                                            break;
                                        easy_lang::ResolvedReference ref;
                                        ref.id = rootUnitId;
                                        ref.type = propType;
                                        ref.implicit_member_id = static_cast<u32>(i + 1);
                                        ref.implicit_owner_type = rootType;
                                        return ref;
                                    }
                                }
                            }
                        }
                        break;
                    }
                }
                if (!speculative && !ctx.target.windows)
                    ctx.unresolvedReference = std::string(name_utf8);
                return std::nullopt;
            }

            std::optional<easy_lang::ResolvedMember> find_member(uint32_t owner_type,
                                                                 std::string_view member_utf8,
                                                                 bool /*is_assignment_lhs*/,
                                                                 bool speculative,
                                                                 std::string & /*out_error*/) override
            {
                if (!speculative)
                    ctx.lastName = std::string(member_utf8);
                u32 sdkOwner = owner_type;
                u32 encodedOwner = 0u;
                for (const auto &f : ctx.resources.forms)
                {
                    if (f.id != owner_type || ctx.target.universal)
                        continue;
                    for (const auto &u : f.units)
                        if (same(member_utf8, u.name))
                        {
                            easy_lang::ResolvedMember res;
                            res.member_id = u.id;
                            res.value_type = u.dataType;
                            return res;
                        }
                    for (const auto &m : f.menus)
                        if (same(member_utf8, m.name))
                        {
                            easy_lang::ResolvedMember res;
                            res.member_id = m.id;
                            res.value_type = m.dataType;
                            return res;
                        }
                    const auto *winAsm = f.record.assemblyId ? ctx.program.FindAssembly(f.record.assemblyId) : nullptr;
                    if (!winAsm)
                    {
                        for (const auto &candAsm : ctx.program.assemblies)
                        {
                            if (candAsm.IsWindow() && candAsm.owner == f.id)
                            {
                                winAsm = &candAsm;
                                break;
                            }
                        }
                    }
                    if (winAsm)
                    {
                        for (const auto &v : winAsm->variableList)
                        {
                            if (same(member_utf8, v.name))
                            {
                                easy_lang::ResolvedMember res;
                                res.member_id = v.id;
                                res.encoded_owner_type = f.id;
                                res.value_type = v.type ? v.type : abi::sdt_int;
                                fillVariableArrayInfo(v, false, res.is_array, res.array_dims);
                                return res;
                            }
                        }
                    }
                    sdkOwner = (!f.units.empty() && f.units.front().dataType)
                        ? f.units.front().dataType
                        : 0x10001u;
                    encodedOwner = sdkOwner;
                    break;
                }
                if (edk::ids::IsUserDataType(sdkOwner))
                {
                    for (const auto &type : ctx.program.dataTypes)
                    {
                        if (type.id != sdkOwner) continue;
                        for (const auto &member : type.memberList)
                        {
                            if (!same(member_utf8, member.name)) continue;
                            easy_lang::ResolvedMember res;
                            res.member_id = member.id;
                            res.encoded_owner_type = encodedOwner;
                            res.value_type = member.type ? member.type : abi::sdt_int;
                            fillVariableArrayInfo(member, false, res.is_array, res.array_dims);
                            return res;
                        }
                    }
                }
                if (edk::ids::AssemblyKindOf(sdkOwner) == edk::ids::AssemblyKind::Class)
                {
                    u32 curCls = sdkOwner;
                    for (size_t depth = 0; curCls != 0u && curCls != 0xFFFFFFFFu && depth <= ctx.program.assemblies.size(); ++depth)
                    {
                        const auto *cls = ctx.program.FindAssembly(curCls);
                        if (!cls)
                            break;
                        for (const auto &v : cls->variableList)
                        {
                            if (!same(member_utf8, v.name)) continue;
                            easy_lang::ResolvedMember res;
                            res.member_id = v.id;
                            res.encoded_owner_type = encodedOwner;
                            res.value_type = v.type ? v.type : abi::sdt_int;
                            fillVariableArrayInfo(v, false, res.is_array, res.array_dims);
                            return res;
                        }
                        curCls = cls->baseClass;
                    }
                }
                if (const auto *libType = sdkRecord(ctx, sdkOwner))
                {
                    const size_t lib = (sdkOwner >> 16) - 1;
                    if (libType->m_pPropertyBegin)
                    {
                        for (int i = 0; i < libType->m_nPropertyCount; ++i)
                        {
                            const auto &prop = libType->m_pPropertyBegin[i];
                            if (!abi::HasFlag(prop.m_wState, abi::PropertyState::Hidden) &&
                                sdkName(member_utf8, prop, *ctx.libraries[lib]))
                            {
                                u32 propType = propertyType(prop.m_shtType);
                                if (prop.m_shtType == abi::PropertyKind::Font)
                                    propType = resolveFontType(ctx, propType);
                                if (!propType)
                                    return std::nullopt;
                                easy_lang::ResolvedMember res;
                                res.member_id = static_cast<u32>(i + 1);
                                res.encoded_owner_type = encodedOwner;
                                res.value_type = propType;
                                return res;
                            }
                        }
                    }
                    if (libType->m_pElementBegin)
                    {
                        for (int i = 0; i < libType->m_nElementCount; ++i)
                        {
                            const auto &el = libType->m_pElementBegin[i];
                            if (!abi::HasFlag(el.m_dwState, abi::ElementState::Hidden) &&
                                sdkName(member_utf8, el, *ctx.libraries[lib]))
                            {
                                easy_lang::ResolvedMember res;
                                res.member_id = static_cast<u32>(i + 1);
                                res.encoded_owner_type = encodedOwner;
                                res.value_type = sdkType(el.m_dtType, lib);
                                if (el.m_pArySpec != nullptr && el.m_pArySpec[0] != 0u && el.m_pArySpec[0] <= 127u)
                                {
                                    res.is_array = true;
                                    res.array_dims = el.m_pArySpec[0];
                                }
                                return res;
                            }
                        }
                    }
                }
                return std::nullopt;
            }

            std::optional<easy_lang::ResolvedCall> find_member_call(uint32_t owner_type,
                                                                    std::string_view method_utf8,
                                                                    std::string & /*out_error*/) override
            {
                ctx.lastName = std::string(method_utf8);
                u32 sdkOwner = owner_type;
                if (!ctx.target.universal)
                {
                    for (const auto &f : ctx.resources.forms)
                    {
                        if (f.id != owner_type)
                            continue;
                        if (!f.units.empty() && f.units.front().dataType)
                            sdkOwner = f.units.front().dataType;
                        else
                            sdkOwner = 0x10001u;
                        break;
                    }
                }
                if (const auto *t = sdkRecord(ctx, sdkOwner))
                {
                    const size_t lib = (sdkOwner >> 16) - 1;
                    if (t->m_pnCmdsIndex && ctx.libraries[lib]->m_pBeginCmdInfo)
                    {
                        for (int i = 0; i < t->m_nCmdCount; ++i)
                        {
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
                        abi::HasFlag(t->m_dwState, abi::DataTypeState::WindowUnit))
                    {
                        for (size_t bl = 0; bl < ctx.libraries.size(); ++bl)
                        {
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
                            for (int i = 0; i < baseWin.m_nCmdCount; ++i)
                            {
                                const int index = baseWin.m_pnCmdsIndex[i];
                                if (index < 0 || index >= binfo->m_nCmdCount) continue;
                                if (isFunctionProvider)
                                {
                                    if (index != 216) continue;
                                }
                                else if (index == 428 || index == 430 || index == 432 || index == 450 || index == 451)
                                {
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

            std::optional<easy_lang::ResolvedCall> find_owner_call(uint32_t owner_type,
                                                                   std::string_view method_utf8,
                                                                   std::string & /*out_error*/) override
            {
                ctx.lastName = std::string(method_utf8);
                return findClassMethod(ctx, owner_type, method_utf8, true);
            }

            std::optional<easy_lang::ResolvedConstant> resolve_constant(std::string_view name_utf8,
                                                                        std::string & /*out_error*/) override
            {
                ctx.lastName = std::string(name_utf8);
                const auto split = name_utf8.find("::");
                const auto qualifier = split == std::string_view::npos ? std::string_view{} : name_utf8.substr(0, split);
                const auto name = qualifier.empty() ? name_utf8 : name_utf8.substr(split + 2);
                if (const size_t dot = name.find('.'); dot != std::string_view::npos)
                {
                    const std::string_view typeName = name.substr(0, dot);
                    const std::string_view elemName = name.substr(dot + 1);
                    for (size_t l = 0; l < ctx.libraries.size(); ++l)
                    {
                        if (!ctx.libraries[l] || !matchesLibraryQualifier(ctx, l, qualifier)) continue;
                        const auto &lib = *ctx.libraries[l];
                        if (!lib.m_pDataType || lib.m_nDataTypeCount <= 0) continue;
                        for (int t = 0; t < lib.m_nDataTypeCount; ++t)
                        {
                            const auto &dt = lib.m_pDataType[t];
                            if (abi::HasFlag(dt.m_dwState, abi::DataTypeState::Error) ||
                                !dt.m_pElementBegin || dt.m_nElementCount <= 0)
                                continue;
                            if (!sdkName(typeName, dt, lib)) continue;
                            for (int e = 0; e < dt.m_nElementCount; ++e)
                            {
                                const auto &el = dt.m_pElementBegin[e];
                                if (!abi::HasFlag(el.m_dwState, abi::ElementState::Hidden) &&
                                    sdkName(elemName, el, lib))
                                {
                                    easy_lang::ResolvedConstant res;
                                    res.kind = easy_lang::ResolvedConstant::Kind::SdkTypeElement;
                                    res.owner_type = u32((l + 1) << 16) | u32(t + 1);
                                    res.id = u32(e + 1);
                                    res.value_type = sdkType(el.m_dtType, l);
                                    return res;
                                }
                            }
                        }
                    }
                }
                const bool callerIsImported = ctx.importedHandlers.contains(ctx.handler.id);
                if (!callerIsImported && ctx.importedDecls && !ctx.importedDecls->constants.empty())
                {
                    if (qualifier.empty())
                    {
                        for (const auto &v : ctx.resources.constants)
                        {
                            if (ctx.importedDecls->constants.contains(v.id)) continue;
                            if (same(name, v.name))
                            {
                                easy_lang::ResolvedConstant res;
                                res.kind = easy_lang::ResolvedConstant::Kind::ProjectConstant;
                                res.id = v.id;
                                res.value_type = constantValueType(v.decodedValue.kind);
                                return res;
                            }
                        }
                        const eobjparse::sections::ResourceConstant *modConst = nullptr;
                        for (const auto &v : ctx.resources.constants)
                        {
                            if (!ctx.importedDecls->publicConstants.contains(v.id)) continue;
                            if (same(name, v.name))
                                addCandidate(modConst, v, ctx.lastName);
                        }
                        if (modConst)
                        {
                            easy_lang::ResolvedConstant res;
                            res.kind = easy_lang::ResolvedConstant::Kind::ProjectConstant;
                            res.id = modConst->id;
                            res.value_type = constantValueType(modConst->decodedValue.kind);
                            return res;
                        }
                    }
                    else
                    {
                        const eobjparse::sections::ResourceConstant *modConst = nullptr;
                        for (const auto &v : ctx.resources.constants)
                        {
                            if (!ctx.importedDecls->publicConstants.contains(v.id)) continue;
                            const auto it = ctx.importedDecls->constants.find(v.id);
                            if (it == ctx.importedDecls->constants.end() ||
                                !matchesModuleQualifier(ctx, v.id, it->second, &ctx.importedDecls->constantAliases, qualifier))
                                continue;
                            if (same(name, v.name))
                                addCandidate(modConst, v, ctx.lastName);
                        }
                        if (modConst)
                        {
                            easy_lang::ResolvedConstant res;
                            res.kind = easy_lang::ResolvedConstant::Kind::ProjectConstant;
                            res.id = modConst->id;
                            res.value_type = constantValueType(modConst->decodedValue.kind);
                            return res;
                        }
                    }
                }
                else if (qualifier.empty())
                {
                    for (const auto &v : ctx.resources.constants)
                    {
                        if (same(name, v.name))
                        {
                            easy_lang::ResolvedConstant res;
                            res.kind = easy_lang::ResolvedConstant::Kind::ProjectConstant;
                            res.id = v.id;
                            res.value_type = constantValueType(v.decodedValue.kind);
                            return res;
                        }
                    }
                }
                for (size_t l = 0; l < ctx.libraries.size(); ++l)
                {
                    if (!ctx.libraries[l] || !matchesLibraryQualifier(ctx, l, qualifier)) continue;
                    const auto &lib = *ctx.libraries[l];
                    if (!lib.m_pLibConst) continue;
                    for (int i = 0; i < lib.m_nLibConstCount; ++i)
                    {
                        const auto &c = lib.m_pLibConst[i];
                        if (sdkName(name, c, lib))
                        {
                            easy_lang::ResolvedConstant res;
                            res.kind = easy_lang::ResolvedConstant::Kind::LibraryConstant;
                            res.id = u32((i + 1) << 16) | u32(l + 1);
                            res.value_type = libConstValueType(c.m_shtType);
                            return res;
                        }
                    }
                }
                return std::nullopt;
            }

            std::optional<uint32_t> resolve_subprogram_address(std::string_view name_utf8,
                                                               std::string & /*out_error*/) override
            {
                ctx.lastName = std::string(name_utf8);
                const auto split = name_utf8.find("::");
                const auto qualifier = split == std::string_view::npos ? std::string_view{} : name_utf8.substr(0, split);
                const auto name = qualifier.empty() ? name_utf8 : name_utf8.substr(split + 2);
                const bool callerIsImported = ctx.importedHandlers.contains(ctx.handler.id);
                if (const auto *curAsm = ctx.program.FindAssembly(ctx.handler.assembly);
                    curAsm && !curAsm->IsClass() &&
                    (qualifier.empty() || (!callerIsImported && same(qualifier, curAsm->name))))
                {
                    for (const auto &h : ctx.program.handlers)
                    {
                        if (h.assembly == curAsm->id && same(name, h.name))
                            return h.id;
                    }
                }
                for (const auto &h : ctx.program.handlers)
                {
                    if (!same(name, h.name)) continue;
                    const auto *a = ctx.program.FindAssembly(h.assembly);
                    if (!a || (!a->IsOrdinary() && !a->IsWindow())) continue;
                    const auto it = ctx.importedHandlers.find(h.id);
                    const bool imported = (it != ctx.importedHandlers.end());
                    const bool isPublic = imported && ctx.importedPublicHandlers
                        ? ctx.importedPublicHandlers->contains(h.id)
                        : h.IsPublic();
                    if (imported && !isPublic && h.assembly != ctx.handler.assembly)
                        continue;
                    if (qualifier.empty())
                    {
                        return h.id;
                    }
                    if (imported
                            ? matchesModuleQualifier(ctx, h.id, it->second,
                                                     ctx.importedDecls ? &ctx.importedDecls->handlerAliases : nullptr,
                                                     qualifier)
                            : same(qualifier, a->name))
                        return h.id;
                }
                return std::nullopt;
            }

            [[nodiscard]] uint32_t current_handler_return_type() const override
            {
                return ctx.handler.resultType;
            }

        private:
            Names &ctx;
        };
        bool isDesignOnlyUniversalProp(std::string_view eg, abi::PropertyState st, bool write) {
            if (edk::universal::design_property(eg, st)) return true;
            if (write && abi::HasFlag(st, abi::PropertyState::ReadOnly)) return true;
            return false;
        }

        int findLibraryCommand(const abi::lib_info& lib, std::string_view symbol) {
            for (int i = 0; i < lib.m_nCmdCount; ++i) {
                if (sdkName(symbol, lib.m_pBeginCmdInfo[i], lib)) return i;
            }
            return -1;
        }

        const char* universalGetterSymbol(abi::PropertyKind kind) {
            switch (abi::UnitPropertyDataType(kind)) {
            case abi::sdt_text:   return "GetTextProp";
            case abi::sdt_int:    return "GetIntProp";
            case abi::sdt_double: return "GetDoubleProp";
            case abi::sdt_bool:   return "GetBoolProp";
            default:              return "GetProp";
            }
        }

        // Window and page names both become UTF-8 strings in the FNE ABI. Check
        // typed references before lowering, including calls inside conditions.
        void validateDesignCalls(const Names& names, std::span<const u8> record) {
            namespace tok = eobjparse::program;
            using Arg = tok::Argument;
            auto check = [&](u16 slot, u32 index, const std::vector<Arg>& args) {
                if (slot >= names.libraries.size()) return;
                const auto* lib = names.libraries[slot];
                if (!lib || !lib->m_szGuid || !edk::runtime::same_id(lib->m_szGuid, abi::kAlGuiLibraryGuid) ||
                    index >= static_cast<u32>(lib->m_nCmdCount)) return;
                const auto& cmd = lib->m_pBeginCmdInfo[index];
                if (!cmd.m_szEgName || cmd.m_shtCategory == -1) return;
                const std::string_view symbol(cmd.m_szEgName);
                const bool page = symbol == "PushPage" || symbol == "ReplacePage" || symbol == "ResetPage";
                if (!page && symbol != "LoadWin" && symbol != "DestroyDesign") return;
                const size_t count = symbol == "LoadWin" ? 2 : 1;
                for (size_t i = 0; i < count && i < args.size(); ++i) {
                    const auto& arg = args[i];
                    if (arg.kind != Arg::Kind::Variable || !arg.accessors.empty()) continue;
                    const auto target = std::ranges::find(names.controls, arg.id, &eobjparse::universal::Control::id);
                    if (target == names.controls.end()) continue; // Dynamic text is checked by the runtime.
                    if (!target->is_window || (target->tag == "page") != page)
                        throw std::runtime_error(target->name + (page ? " 不是页面，请指定页面。" : " 不是窗口，请指定窗口。"));
                }
            };
            auto visit = [&](auto&& self, const Arg& arg) -> void {
                if (arg.kind == Arg::Kind::Call) check(arg.library, arg.command, arg.args);
                for (const auto& nested : arg.args) self(self, nested);
                for (const auto& nested : arg.accessors) self(self, nested);
                for (const auto& nested : arg.receiver) self(self, nested);
            };
            const auto rows = tok::DecodeStatements(record, names.sourceCharset);
            if (!rows) throw std::runtime_error("无法分析窗口或页面引用");
            for (const auto& row : *rows) {
                if (row.hasCall) check(row.library, row.command, row.arguments);
                visit(visit, row.receiver);
                for (const auto& arg : row.arguments) visit(visit, arg);
            }
        }
        std::string formatSavedStatementError(int errorCode, std::string_view symbol, std::string_view detail)
        {
            const std::string sym(symbol);
            std::string msg;
            switch (errorCode)
            {
            case 27:
                msg = sym.empty()
                    ? "找不到指定的子程序名称（无法获取子程序地址，请检查拼写或所属程序集）"
                    : "找不到子程序“" + sym + "”（无法获取子程序地址，请检查拼写、所属程序集或模块引用）";
                break;
            case 30:
                msg = sym.empty()
                    ? "找不到指定的变量、窗口或组件名称（请检查是否已定义）"
                    : "找不到变量、窗口或组件“" + sym + "”（请检查是否已声明、作用域是否正确或拼写有误）";
                break;
            case 34:
                msg = sym.empty()
                    ? "找不到指定的对象成员或属性"
                    : "找不到对象成员或属性“" + sym + "”（请检查自定义数据类型成员名或组件属性名）";
                break;
            case 36:
                msg = sym.empty()
                    ? "找不到指定的对象方法"
                    : "找不到对象方法“" + sym + "”（请检查对象类型或所属支持库）";
                break;
            case 37:
                msg = sym.empty()
                    ? "找不到指定的命令、子程序或 DLL 命令"
                    : "找不到命令、子程序或 DLL 命令“" + sym + "”（请检查拼写，或确认所需支持库/模块已引用）";
                break;
            case 55:
                msg = sym.empty()
                    ? "找不到指定的常量或资源名称"
                    : "找不到常量或资源“#" + sym + "”（请检查常量表、资源表或支持库引用）";
                break;
            default:
                if (!detail.empty())
                    msg = std::string(detail);
                else if (!sym.empty())
                    msg = "语句中的符号“" + sym + "”无法解析或语法有误";
                else
                    msg = "语句语法有误或无法编译";
                break;
            }
            if (errorCode > 0)
                msg += "（错误 " + std::to_string(errorCode) + "）";
            return msg;
        }
    } // namespace

    // Resolve the property through the FNE type table first. Only then replace
    // the bound operands in the build copy. Local variables, strings, comments
    // and other libraries' properties never participate in this transformation.
    static void lowerControlProperties(Names& names, edk::bytes& record, u16 syntax) {
        namespace tok = eobjparse::program;
        program::HandlerCode code;
        code.statements = record;
        code.statements[0] = tok::TokenByte(tok::Token::CallStatement);
        if (!program::ReindexHandlerCode(code))
            throw std::runtime_error("无法分析组件属性引用");
        const std::span<const u8> bytes{record.data(), record.size()};
        auto refs = tok::DecodeVariableReferences(
            {code.variableReferences.data(), code.variableReferences.size()}, bytes, names.sourceCharset);
        std::ranges::sort(refs, {}, &tok::VariableReference::streamOffset);
        const size_t comment = tok::kCallFirstTextDataOffset + ReadU32At(bytes, tok::kCallFirstTextLenOffset);
        const size_t first = comment + sizeof(u32) + ReadU32At(bytes, comment) + 1;
        const bool assign = syntax == static_cast<u16>(command::ReservedCode::Assign);
        eobjparse::ByteWriter out;
        size_t copied = 0;
        bool checkedDesigns = false;
        for (const auto& ref : refs) {
            const auto kind = ref.variableId & ~edk::ids::kLow24Mask;
            if (kind != edk::ids::kKindForm && kind != edk::ids::kKindFormUnit) continue;
            const auto symbol = std::ranges::find(names.controls, ref.variableId, &eobjparse::universal::Control::id);
            if (!ref.valid || symbol == names.controls.end())
                throw std::runtime_error("组件引用无效");
            const auto& unit = *symbol;
            const auto& chain = ref.chain.accessors;
            const size_t at = ref.streamOffset;
            const bool write = assign && at == first;
            const auto encodedKey = text::EncodeFromUtf8(unit.key, names.sourceCharset);
            auto emitKey = [&] {
                out.U8(tok::TokenByte(tok::Token::TextLiteral));
                out.U32(u32(encodedKey.size() + 1));
                out.ZeroTerminatedRaw(encodedKey);
            };
            // A bare design symbol (e.g. 载入 (窗口1, 主界面, 假)) is a
            // reference to a registered window, page or component.
            if (chain.empty() && ref.kind == tok::VariableReferenceKind::ArgumentVariable) {
                if (!checkedDesigns) {
                    validateDesignCalls(names, bytes);
                    checkedDesigns = true;
                }
                constexpr size_t bare = 3 * sizeof(u8) + sizeof(u32);
                if (write || at < copied || at + bare > bytes.size() ||
                    bytes[at + bare - 1] != tok::TokenByte(tok::Token::ReferenceEnd))
                    throw std::runtime_error("窗口或组件引用无效：" + unit.name);
                out.Raw(bytes.subspan(copied, at - copied));
                emitKey();
                copied = at + bare;
                continue;
            }
            if (unit.is_window || ref.kind != tok::VariableReferenceKind::ArgumentVariable || chain.size() != 1 ||
                chain[0].kind != tok::Argument::Kind::Member || chain[0].owner != unit.type)
                throw std::runtime_error("请指定组件属性：" + unit.name);
            const auto* type = sdkRecord(names, unit.type);
            const auto member = chain[0].id;
            if (!type || !member || member > u32(type->m_nPropertyCount)) throw std::runtime_error("组件属性无效");
            const auto& prop = type->m_pPropertyBegin[member - 1];
            const std::string_view propKey = prop.m_szEgName ? std::string_view(prop.m_szEgName) : std::string_view{};
            if (isDesignOnlyUniversalProp(propKey, prop.m_wState, write))
                throw std::runtime_error(unit.name + " 的此属性只能在设计时设置");
            u16 slot = static_cast<u16>((unit.type >> 16) - 1);
            auto resolvePropCmd = [&](u16 candidateSlot, int& outCmd, bool& outPassKey) -> bool {
                if (candidateSlot >= names.libraries.size() || !names.libraries[candidateSlot]) return false;
                const auto& lib = *names.libraries[candidateSlot];
                outPassKey = true;
                if (write) {
                    outCmd = findLibraryCommand(lib, "SetProp");
                    if (outCmd < 0 && propKey == "text") {
                        outCmd = findLibraryCommand(lib, "SetText");
                        outPassKey = false;
                    }
                } else {
                    outCmd = findLibraryCommand(lib, universalGetterSymbol(prop.m_shtType));
                    if (outCmd < 0 && propKey == "text") {
                        outCmd = findLibraryCommand(lib, "GetText");
                        outPassKey = false;
                    }
                }
                return outCmd >= 0;
            };
            int cmd = -1;
            bool passPropKey = true;
            if (!resolvePropCmd(slot, cmd, passPropKey)) {
                // 第三方全平台组件库可复用宿主 AlGUI 支持库的统一 SetProp / Get*Prop 命令
                for (size_t l = 0; l < names.libraries.size(); ++l) {
                    if (!names.libraries[l] || !names.libraries[l]->m_szGuid) continue;
                    if (edk::runtime::same_id(names.libraries[l]->m_szGuid, abi::kAlGuiLibraryGuid)) {
                        if (resolvePropCmd(static_cast<u16>(l), cmd, passPropKey)) {
                            slot = static_cast<u16>(l);
                            break;
                        }
                    }
                }
            }
            if (cmd < 0) throw std::runtime_error("当前全平台界面支持库缺少组件属性读写接口");
            // A direct unit reference has one member and no subscript.
            constexpr size_t size = 4 * sizeof(u8) + 3 * sizeof(u32);
            if (at < copied || at + size > bytes.size() || bytes[at + size - 1] != tok::TokenByte(tok::Token::ReferenceEnd))
                throw std::runtime_error("组件属性引用格式无效");
            if (write) {
                out.U8(bytes[0]);
                out.U32(u32(cmd));
                out.U16(slot);
                out.Raw(bytes.subspan(tok::kCallFlagsOffset, first - tok::kCallFlagsOffset));
            } else {
                out.Raw(bytes.subspan(copied, at - copied));
                out.U8(tok::TokenByte(tok::Token::CallExpression));
                out.U32(u32(cmd));
                out.U16(slot);
                out.U16(0);
                out.U32(0);
                out.U32(0);
                out.U8(tok::TokenByte(tok::Token::NoCallTarget));
            }
            emitKey();
            if (passPropKey) {
                const auto encodedProp = text::EncodeFromUtf8(propKey, names.sourceCharset);
                out.U8(tok::TokenByte(tok::Token::TextLiteral));
                out.U32(u32(encodedProp.size() + 1));
                out.ZeroTerminatedRaw(encodedProp);
            }
            if (!write) out.U8(tok::TokenByte(tok::Token::ArgumentsEnd));
            copied = at + size;
        }
        if (!copied) throw std::runtime_error("未解析组件属性");
        out.Raw(bytes.subspan(copied));
        record.assign(out.buffer.data(), out.buffer.size());
    }

    edk::bytes CompileSavedStatement(const program::ProgramModel &program, const program::Handler &handler,
                                       const eobjparse::sections::ProgramResource &resources, const std::vector<const abi::lib_info *> &libraries,
                                       std::string_view source, text::Charset charset, u8 originalTag, u16 flags,
                                       const std::map<u32, std::string>& importedHandlers, project::TargetAvailability target,
                                       const std::vector<eobjparse::universal::Control>& controls,
                                       const std::set<u32>* importedPublicHandlers,
                                       const ImportedDeclarationVisibility* importedDecls)
    {
        if (source.find('\0') != std::string_view::npos)
            throw std::runtime_error("语句包含非法空字符，无法编译");

        Names names{program, handler, resources, libraries, charset, importedHandlers, importedPublicHandlers, importedDecls, target, {}, controls};
        EasyclStatementCompileEnv env(names);

        easy_lang::StatementCompileOptions opts;
        opts.target_charset = charset;
        opts.preserved_flags = flags;
        opts.flags_preserve_mask = 0x8784u;
        opts.legacy_compat = true;
        opts.allow_slash_comments = true;
        opts.check_arity_overflow = true;
        opts.flatten_vararg_ops = true;

        const std::string sourceUtf8 =
            (charset == text::Charset::Utf8 || charset == text::Charset::Ascii)
                ? std::string(source)
                : text::DecodeToUtf8(source, charset);

        auto compiled = easy_lang::compile_statement_record(env, sourceUtf8, opts);
        if (!compiled.ok)
        {
            if (!names.unresolvedReference.empty() && names.unresolvedReference == names.lastName)
                throw std::runtime_error(std::string(target.android ? "Android" : "Linux") + " 目标下找不到名称“" + names.lastName +
                    "”。引用 Win32 窗口或组件时，请为代码设置 Windows 启用条件。");
            const std::string &symbol = !compiled.failing_symbol.empty() ? compiled.failing_symbol : names.lastName;
            throw std::runtime_error(formatSavedStatementError(compiled.error_code, symbol, compiled.error_message));
        }

        edk::bytes result = std::move(compiled.record);
        if (result.size() < 7)
            throw std::runtime_error("语句编译结果不完整，请检查该行语法");
        const u32 cmd = ReadU32At(result, 1);
        const u16 lib = ReadU16At(result, 5);
        u16 key = (lib == 0u) ? compiled.syntax_key : u16{0};
        if (lib < libraries.size() && libraries[lib] && libraries[lib]->m_pBeginCmdInfo &&
            libraries[lib]->m_nCmdCount > 0 && cmd < static_cast<u32>(libraries[lib]->m_nCmdCount))
            key = libraries[lib]->m_pBeginCmdInfo[cmd].m_wReserved;
        const u8 tag = (lib == 0u) ? easy_lang::statement_tag_for_syntax_key(key) : u8{0x6a};
        if (tag != originalTag)
            throw std::runtime_error("该语句改变了原有代码块结构，请重新编辑并保存该行");
        if (names.referencedControl) lowerControlProperties(names, result, key);
        result[0] = tag;
        return result;
    }
} // namespace easyc::codegen
