#include "checker_internal.hpp"

#include <algorithm>
#include <iterator>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "easyc/command/builtin.hpp"
#include "easyc/command/preprocess.hpp"
#include "easyc/program/calls.hpp"
#include "easyc/program/decode.hpp"
#include "easyc/program/types.hpp"
#include "easyc/project/core_identity.hpp"
#include "easyc/project/reachability.hpp"
#include "easyc/project/target_availability.hpp"
#include "easyc/semantics/preprocess.hpp"
#include "edk/abi.hpp"
#include "edk/ids.hpp"
#include "edk/runtime_identity.hpp"

namespace easyc::semantics {

using namespace detail;

namespace {

std::string FormatSupportedOsNames(edk::platform::os_mask_t osMask, bool explicitMask = false) {
    if (explicitMask && osMask == 0ull)
        return "无";
    return edk::platform::format_os_list(osMask);
}

bool IsAlwaysCrossPlatformCompilerIntrinsic(u16 library, u32 commandId, u16 sdkReserved) {
    if (library != 0u)
        return false;
    u16 reserved = sdkReserved;
    if (reserved == 0u) {
        if (const auto* builtin = command::FindBuiltinCommand(0u, commandId))
            reserved = builtin->reserved;
    }
    if (reserved == 0u || (reserved & 0x8000u) != 0u)
        return false;
    using command::ReservedCode;
    using command::ReservedValue;
    // 寻找文件依赖核心库运行时实现；置入代码为 x86 专用指令；
    // 宏(...) 在宿主编译期执行并折叠为常量（若返回 MDT_CODE 则展开为置入代码并在非 x86 目标拦截）；
    // 其余编译器保留码均由 easycl LLVM 后端直接跨平台生成。
    if (reserved == ReservedValue(ReservedCode::FindFile) ||
        reserved == ReservedValue(ReservedCode::MachineCode))
        return false;
    return true;
}

}  // namespace

std::vector<PlatformDiagnostic> CheckTargetPlatformSupport(
    const projection::Input& input,
    text::Charset charset,
    edk::abi::OsFlag targetOs,
    const LibraryMetadataLookup& findLibraryInfo,
    const LibraryTypeMetadataLookup& findLibraryTypeInfo,
    const eobjparse::sections::ModuleRecords* modules,
    const eobjparse::sections::PackageInfo* packages) {
    return CheckTargetPlatformSupport(
        input, charset, edk::platform::from_legacy_os(targetOs),
        findLibraryInfo, findLibraryTypeInfo, modules, packages);
}

std::vector<PlatformDiagnostic> CheckTargetPlatformSupport(
    const projection::Input& input,
    text::Charset charset,
    edk::platform::ExtOs targetOs,
    const LibraryMetadataLookup& findLibraryInfo,
    const LibraryTypeMetadataLookup& findLibraryTypeInfo,
    const eobjparse::sections::ModuleRecords* modules,
    const eobjparse::sections::PackageInfo* packages) {
    std::vector<PlatformDiagnostic> result;
    if (!input.program)
        return result;

    constexpr u32 kWindowUnitFlag = 0x40u;
    if (targetOs == edk::platform::ExtOs::None)
        return result;
    const bool isWindows = (targetOs == edk::platform::ExtOs::Windows);
    const std::string targetOsName = edk::platform::display_name(targetOs);
    const project::TargetAvailability availability{
        isWindows, input.systemInfo && input.systemInfo->target == eobjparse::sections::CompileTarget::UniversalApp,
        targetOs == edk::platform::ExtOs::Android, targetOs};

    const auto& model = *input.program;
    const bool ert = !model.libraries.empty() && project::IsErt(model.libraries.front());
    std::unordered_map<u16, std::optional<LibraryMetadataSummary>> libMetaCache;
    std::unordered_map<u32, std::optional<LibraryTypeMetadataSummary>> typeMetaCache;

    const auto getLibMeta = [&](u16 slot) -> const LibraryMetadataSummary* {
        if (!findLibraryInfo)
            return nullptr;
        auto [it, inserted] = libMetaCache.try_emplace(slot);
        if (inserted)
            it->second = findLibraryInfo(slot);
        return it->second ? &*it->second : nullptr;
    };
    const auto getTypeMeta = [&](u16 slot, u16 ordinal) -> const LibraryTypeMetadataSummary* {
        if (!findLibraryTypeInfo)
            return nullptr;
        const u32 key = (static_cast<u32>(slot) << 16) | ordinal;
        auto [it, inserted] = typeMetaCache.try_emplace(key);
        if (inserted)
            it->second = findLibraryTypeInfo(slot, ordinal);
        return it->second ? &*it->second : nullptr;
    };
    const auto libResolvedOs = [&](const LibraryMetadataSummary* libMeta) -> edk::platform::os_mask_t {
        if (!libMeta)
            return edk::platform::Raw(edk::platform::ExtOs::Windows);
        if (libMeta->platformTable) {
            const auto tbl = libMeta->platformTable->as_abi_table();
            return edk::platform::resolve_library_os(libMeta->state, &tbl);
        }
        return edk::platform::resolve_library_os(libMeta->state, nullptr);
    };
    const auto libSupportsTarget = [&](u16 slot, const LibraryMetadataSummary* libMeta) -> bool {
        // 核心库（0 号槽，krnln）在库级 m_dwState 上仅标记 OS_WIN，逐命令/逐类型判定平台支持。
        if (slot == 0u)
            return true;
        if (!libMeta)
            return true;
        return edk::platform::HasOs(libResolvedOs(libMeta), targetOs);
    };
    const auto libDisplayName = [&](u16 slot, const LibraryMetadataSummary* libMeta) -> std::string {
        if (libMeta && !libMeta->name.empty())
            return libMeta->name;
        if (slot < model.libraries.size()) {
            if (!model.libraries[slot].name.empty())
                return model.libraries[slot].name;
            if (!model.libraries[slot].file.empty())
                return model.libraries[slot].file;
        }
        return "库#" + std::to_string(slot);
    };

    const auto variables = program::BuildVariableIndex(model);
    program::CallGraph activeCalls;
    std::vector<PlatformDiagnostic> stmtDiags;
    std::set<std::tuple<u32, u32, u16, u32>> seenCmdErrors;
    std::unordered_map<u32, u32> resourceTypes;
    if (input.resource) {
        for (const auto& form : input.resource->forms) {
            if (!form.units.empty())
                resourceTypes.emplace(form.id, form.units.front().dataType);
            for (const auto& unit : form.units)
                resourceTypes.emplace(unit.id, unit.dataType);
            for (const auto& menu : form.menus)
                resourceTypes.emplace(menu.id, menu.dataType);
        }
    }
    // 同一语句可能同时有组件引用和带类型的属性访问器。先去重，确定可达性后再查元数据。
    std::set<std::tuple<u32, u32, u32>> referencedTypes;
    std::set<std::pair<u32, u32>> missingWindowRows;
    std::unordered_map<u32, std::vector<u32>> handlerRefVars;
    std::unordered_map<u32, std::vector<u32>> handlerRefDlls;
    std::unordered_map<u32, std::vector<u32>> handlerRefUserTypes;

    const auto checkCommand = [&](u16 slot, u32 cmdId, u32 handlerId, u32 stmtOffset) {
        if (slot >= 0xFFFCu)
            return;
        const auto cmdInfo = input.findLibraryCommand ? input.findLibraryCommand(slot, cmdId) : std::nullopt;
        const u16 sdkReserved = cmdInfo ? cmdInfo->reserved : 0u;
        if (IsAlwaysCrossPlatformCompilerIntrinsic(slot, cmdId, sdkReserved))
            return;
        const auto* libMeta = getLibMeta(slot);
        const bool libOk = libSupportsTarget(slot, libMeta);
        const std::string cmdLabel = (cmdInfo && !cmdInfo->name.empty())
            ? ("“" + cmdInfo->name + "”")
            : (" #" + std::to_string(cmdId));

        if ((ert && findLibraryInfo && !libMeta) ||
            (cmdInfo && (cmdInfo->state & edk::abi::Raw(edk::abi::CommandState::Error)))) {
            if (seenCmdErrors.emplace(handlerId, stmtOffset, slot, cmdId).second)
                stmtDiags.push_back({handlerId, stmtOffset, true,
                    Diagnostic{Severity::Error, "10201",
                        "调用的命令" + cmdLabel + "在支持库“" + libDisplayName(slot, libMeta) +
                        "”中不可用（支持库未加载、版本过旧或与 ERT 不兼容），请检查支持库配置和迁移结果。",
                        DiagnosticTargetKind::None, handlerId, 0, 0, -1}});
            return;
        }

        if (!libOk) {
            if (!seenCmdErrors.emplace(handlerId, stmtOffset, slot, cmdId).second)
                return;
            const std::string supportedOs = FormatSupportedOsNames(libResolvedOs(libMeta));
            stmtDiags.push_back({
                handlerId, stmtOffset, true,
                Diagnostic{Severity::Error, "10201",
                           "命令" + cmdLabel + "（所属支持库“" + libDisplayName(slot, libMeta) +
                           "”）不支持当前 " + targetOsName + " 目标平台（仅支持 " + supportedOs + "）。",
                           DiagnosticTargetKind::None, handlerId, 0, 0, -1}
            });
            return;
        }
        if (!cmdInfo)
            return;
        const edk::platform::ResolvedOs resolvedCmd = [&]() {
            if (libMeta && libMeta->platformTable) {
                const auto tbl = libMeta->platformTable->as_abi_table();
                return edk::platform::resolve_command_os(cmdInfo->state, cmdId, &tbl);
            }
            return edk::platform::resolve_command_os(cmdInfo->state, cmdId, nullptr);
        }();
        // 显式标注高位 OS 位或扩展平台表时严格按目标平台判定；未标注（0）时 Windows 默认放行，
        // 其他目标仅当所属非核心支持库已声明支持该目标时继承（兼容 commobj/mysql 等部分零标志命令）。
        const bool cmdOk = resolvedCmd.explicit_mask
            ? edk::platform::HasOs(resolvedCmd.mask, targetOs)
            : (isWindows || (slot > 0u && libOk));
        if (!cmdOk) {
            if (!seenCmdErrors.emplace(handlerId, stmtOffset, slot, cmdId).second)
                return;
            const std::string supportedOs = FormatSupportedOsNames(resolvedCmd.mask, resolvedCmd.explicit_mask);
            stmtDiags.push_back({
                handlerId, stmtOffset, true,
                Diagnostic{Severity::Error, "10201",
                           "命令" + cmdLabel + "不支持当前 " + targetOsName +
                           " 目标平台（仅支持 " + supportedOs + "）。",
                           DiagnosticTargetKind::None, handlerId, 0, 0, -1}
            });
            return;
        }
        // 从旧工程读入的已绑定调用也要校验，尤其是签名中的省略参数。
        if (slot < model.libraries.size() &&
            !edk::runtime::window_command_supported(availability.ui(), model.libraries[slot].guid, cmdInfo->name)) {
            if (seenCmdErrors.emplace(handlerId, stmtOffset, slot, cmdId).second)
                stmtDiags.push_back({handlerId, stmtOffset, true,
                    Diagnostic{Severity::Error, "10201",
                        "支持库“" + libDisplayName(slot, libMeta) + "”的窗口命令" + cmdLabel +
                        "与当前工程的窗口类型不兼容，请使用当前窗口库的命令。",
                        DiagnosticTargetKind::None, handlerId, 0, 0, -1}});
            return;
        }
        const auto recordWindowType = [&](u32 raw) {
            const auto type = project::TargetAvailability::signature_type(slot, raw);
            if (!edk::ids::IsLibraryDataType(type) || !(type >> 16) || !(type & 0xffffu)) return;
            const auto* dt = getTypeMeta(static_cast<u16>((type >> 16) - 1), static_cast<u16>(type));
            if (dt && (dt->state & kWindowUnitFlag) && !availability.component(dt->state))
                referencedTypes.emplace(handlerId, stmtOffset, type);
        };
        recordWindowType(cmdInfo->returnType);
        for (const auto& argument : cmdInfo->arguments) recordWindowType(argument.type);
    };

    for (std::size_t slot = 0; slot < model.handlers.size(); ++slot) {
        const auto& handler = model.handlers[slot];
        if (packages && slot < packages->packageNames.size() && !packages->packageNames[slot].empty())
            continue;
        const auto* assembly = model.FindAssembly(handler.assembly);
        if (input.compileConditions &&
            (!input.compileConditions->IncludesRemark(handler.remark) ||
             (assembly && !input.compileConditions->IncludesRemark(assembly->remark))))
            continue;
        auto rows = program::DecodeHandlerForEmission(handler, charset, model.FindHandlerIdMap(handler.id));
        if (!rows) {
            activeCalls.failures.push_back({handler.id, rows.error()});
            continue;
        }
        command::BindCompilerKeywords(*rows, input.findLibraryCommand);
        if (auto error = PreprocessHandlerStatements(*rows, {&handler, assembly, &input, handler.name})) {
            activeCalls.failures.push_back({handler.id, *error});
            continue;
        }
        std::vector<bool> maskedLoops;
        for (const auto& row : *rows) {
            if (row.tag == eobjparse::program::TokenByte(eobjparse::program::Token::LoopBegin)) {
                maskedLoops.push_back((row.flags & 0x20u) != 0u);
            } else if (row.tag == eobjparse::program::TokenByte(eobjparse::program::Token::LoopTail)) {
                const bool parentMasked = !maskedLoops.empty() && maskedLoops.back();
                if (!maskedLoops.empty()) maskedLoops.pop_back();
                if (parentMasked) continue;
            }
            if (!row.hasCall || (row.flags & (0x40u | 0x20u)))
                continue;
            const auto call = [&](u16 library, u32 id, const Argument* receiver, program::CallKind kind) {
                if (library == 0xFFFEu) {
                    activeCalls.sites.push_back({handler.id, row.offset, kind, library, id,
                                                 receiver ? program::ReceiverType(variables, *receiver) : 0,
                                                 bool(receiver)});
                } else if (library == 0xFFFDu) {
                    handlerRefDlls[handler.id].push_back(id);
                } else {
                    checkCommand(library, id, handler.id, row.offset);
                }
            };
            const auto visit = [&](const auto& self, const Argument& arg) -> void {
                if (arg.kind == Argument::Kind::Variable || arg.kind == Argument::Kind::Member) {
                    if (arg.id != 0u) handlerRefVars[handler.id].push_back(arg.id);
                    if (auto unit = resourceTypes.find(arg.id); unit != resourceTypes.end())
                        referencedTypes.emplace(handler.id, row.offset, unit->second);
                    else if (!isWindows && !availability.universal && input.savedNames) {
                        const auto kind = edk::ids::AllType(arg.id);
                        if (kind == edk::ids::kKindForm || kind == edk::ids::kKindUnit ||
                            kind == edk::ids::kKindFormUnit || kind == edk::ids::kKindFormMenu) {
                            if (const auto* saved = input.savedNames->FindSavedName(arg.id);
                                saved && missingWindowRows.emplace(handler.id, row.offset).second)
                                stmtDiags.push_back({handler.id, row.offset, true,
                                    Diagnostic{Severity::Error, "10202", targetOsName +
                                        " 目标下不存在窗口或组件“" + saved->name +
                                        "”，请为引用它的代码设置 Windows 启用条件。",
                                        DiagnosticTargetKind::None, handler.id, 0, 0, -1}});
                        }
                    }
                }
                if (arg.owner) {
                    if (edk::ids::IsLibraryDataType(arg.owner))
                        referencedTypes.emplace(handler.id, row.offset, arg.owner);
                    else
                        handlerRefUserTypes[handler.id].push_back(arg.owner);
                }
                if (arg.kind == Argument::Kind::Constant &&
                    arg.token == eobjparse::program::TokenByte(eobjparse::program::Token::SubprogramAddress))
                    activeCalls.addressTaken.push_back({handler.id, row.offset, arg.id});
                for (const auto& r : arg.receiver)
                    self(self, r);
                const auto* op = arg.kind == Argument::Kind::Call ? command::CompilerKeyword(arg) : nullptr;
                using Code = command::ReservedCode;
                const auto code = static_cast<Code>(op ? op->reserved : 0);
                for (const auto& child : arg.args) {
                    self(self, child);
                    if (code == Code::And || code == Code::Or) {
                        const auto value = FoldReleasePredicate(child, handler.name, &input);
                        if (value && *value == (code == Code::Or))
                            break;
                    }
                }
                if (arg.kind == Argument::Kind::Call)
                    call(arg.library, arg.command,
                         arg.receiver.empty() ? nullptr : &arg.receiver.front(),
                         program::CallKind::Nested);
                for (const auto& accessor : arg.accessors)
                    self(self, accessor);
            };
            visit(visit, row.receiver);
            for (const auto& arg : row.arguments)
                visit(visit, arg);
            call(row.library, row.command,
                 row.receiver.kind == Argument::Kind::None ? nullptr : &row.receiver,
                 program::CallKind::Statement);
        }
    }

    project::Reachability reach;
    std::unordered_set<u32> consumedGlobals;
    std::unordered_set<u32> consumedAsmVars;
    std::unordered_set<u32> consumedDlls;
    std::unordered_set<u32> consumedTypes;
    if (input.systemInfo) {
        reach = project::AnalyzeReachableCalls(
            model, program::ClassModel::Build(model, charset),
            input.systemInfo, input.resource, modules, nullptr, activeCalls);
        if (!reach.allReachable) {
            std::erase_if(stmtDiags, [&](const PlatformDiagnostic& item) {
                return !reach.reachable.contains(item.handlerId);
            });
            std::vector<u32> typeQueue;
            const auto markType = [&](u32 tid) {
                if (tid != 0u && tid != 0xFFFFFFFFu && consumedTypes.insert(tid).second)
                    typeQueue.push_back(tid);
            };
            std::unordered_map<u32, const program::DataType*> dtById;
            dtById.reserve(model.dataTypes.size());
            for (const auto& dt : model.dataTypes) dtById.emplace(dt.id, &dt);
            std::unordered_map<u32, const program::Assembly*> classById;
            for (const auto& a : model.assemblies) {
                if (a.IsClass()) classById.emplace(a.id, &a);
            }
            for (const auto& handler : model.handlers) {
                if (!reach.reachable.contains(handler.id)) continue;
                if (const auto* owner = model.FindAssembly(handler.assembly); owner && owner->IsClass())
                    markType(owner->id);
                markType(handler.resultType);
                for (const auto& p : handler.argumentVariables) markType(p.type);
                for (const auto& v : handler.localVariables) markType(v.type);
                if (const auto it = handlerRefVars.find(handler.id); it != handlerRefVars.end()) {
                    for (u32 vid : it->second) {
                        consumedGlobals.insert(vid);
                        consumedAsmVars.insert(vid);
                    }
                }
                if (const auto it = handlerRefDlls.find(handler.id); it != handlerRefDlls.end()) {
                    for (u32 did : it->second) consumedDlls.insert(did);
                }
                if (const auto it = handlerRefUserTypes.find(handler.id); it != handlerRefUserTypes.end()) {
                    for (u32 tid : it->second) markType(tid);
                }
            }
            for (const auto& g : model.globals) {
                if (consumedGlobals.contains(g.id)) markType(g.type);
            }
            for (const auto& a : model.assemblies) {
                for (const auto& v : a.variableList) {
                    if (consumedAsmVars.contains(v.id)) {
                        markType(v.type);
                        if (a.IsClass()) markType(a.id);
                    }
                }
            }
            for (const auto& dll : model.dllCommands) {
                if (!consumedDlls.contains(dll.id)) continue;
                markType(dll.returnType);
                const auto params = eobjparse::sections::DecodeVariables(
                    dll.parameterCount, {dll.parametersRaw.data(), dll.parametersRaw.size()}, charset);
                for (const auto& p : params) markType(p.type);
            }
            for (std::size_t q = 0; q < typeQueue.size(); ++q) {
                const u32 tid = typeQueue[q];
                if (const auto it = dtById.find(tid); it != dtById.end()) {
                    const auto& dt = *it->second;
                    std::vector<program::Variable> decoded;
                    const auto& members = !dt.memberList.empty()
                        ? dt.memberList
                        : (decoded = eobjparse::sections::DecodeVariables(
                               dt.memberCount, {dt.membersRaw.data(), dt.membersRaw.size()}, charset));
                    for (const auto& m : members) markType(m.type);
                } else if (const auto cit = classById.find(tid); cit != classById.end()) {
                    const auto& cls = *cit->second;
                    if (cls.baseClass && cls.baseClass != 0xFFFFFFFFu) markType(cls.baseClass);
                    for (const auto& v : cls.variableList) {
                        consumedAsmVars.insert(v.id);
                        markType(v.type);
                    }
                }
            }
        }
    }

    const auto checkDataType = [&](u32 type, const std::string& subject,
                                   DiagnosticTargetKind kind, u32 handlerId, u32 ownerId,
                                   u32 itemId, i32 itemIndex, std::optional<u32> offset = {},
                                   Severity severity = Severity::Error) {
        if (!edk::ids::IsLibraryDataType(type))
            return;
        const u32 libOneBased = (type & ~0x20000000u) >> 16;
        const u16 ordinal = static_cast<u16>(type & 0xFFFFu);
        if (libOneBased == 0u || ordinal == 0u)
            return;
        if (!model.libraries.empty() && libOneBased > model.libraries.size())
            return;
        const u16 slot = static_cast<u16>(libOneBased - 1u);
        const auto* libMeta = getLibMeta(slot);
        const bool libOk = libSupportsTarget(slot, libMeta);
        const auto* dtMeta = getTypeMeta(slot, ordinal);
        const std::string dtLabel = (dtMeta && !dtMeta->name.empty())
            ? ("“" + dtMeta->name + "”")
            : (" " + HexId(type));

        const auto report = [&](std::string reason) {
            if (severity == Severity::Warning) reason += "（未在可达链路中消费，已退化为警告）";
            PlatformDiagnostic d{handlerId, offset.value_or(0), offset.has_value(),
                Diagnostic{severity, "10202", subject + "使用的数据类型" + dtLabel + reason,
                           kind, handlerId, ownerId, itemId, itemIndex}};
            (offset ? stmtDiags : result).push_back(std::move(d));
        };
        if (!libOk) {
            const std::string supportedOs = FormatSupportedOsNames(libResolvedOs(libMeta));
            report("（所属支持库“" + libDisplayName(slot, libMeta) + "”）不支持当前 " +
                   targetOsName + " 目标平台（仅支持 " + supportedOs + "）。");
            return;
        }
        if (ert && findLibraryInfo && !libMeta) {
            report(" 所属的支持库“" + libDisplayName(slot, libMeta) + "”未加载、版本过旧或与 ERT 不兼容，请检查支持库配置。");
            return;
        }
        if (!dtMeta)
            return;
        if (dtMeta->state & edk::abi::Raw(edk::abi::DataTypeState::Error)) {
            report(" 在支持库“" + libDisplayName(slot, libMeta) + "”中不可用，请检查支持库依赖和迁移结果。");
            return;
        }
        if ((dtMeta->state & kWindowUnitFlag) && !availability.component(dtMeta->state)) {
            report(availability.universal ? "依赖传统 Win32 窗口服务，无法用于 AlGUI 全平台程序。"
                                          : "与当前 " + targetOsName + " 工程的界面类型不兼容。");
            return;
        }
        const edk::platform::ResolvedOs resolvedDt = [&]() {
            if (libMeta && libMeta->platformTable) {
                const auto tbl = libMeta->platformTable->as_abi_table();
                return edk::platform::resolve_type_os(dtMeta->state, static_cast<u32>(ordinal - 1u), &tbl);
            }
            return edk::platform::resolve_type_os(dtMeta->state, static_cast<u32>(ordinal - 1u), nullptr);
        }();
        const bool dtOk = resolvedDt.explicit_mask
            ? edk::platform::HasOs(resolvedDt.mask, targetOs)
            : (isWindows || (slot > 0u && libOk && (dtMeta->state & kWindowUnitFlag) == 0u));
        if (!dtOk) {
            const std::string supportedOs = FormatSupportedOsNames(resolvedDt.mask, resolvedDt.explicit_mask);
            report("不支持当前 " + targetOsName + " 目标平台（仅支持 " + supportedOs + "）。");
        }
    };

    for (const auto& [handler, offset, type] : referencedTypes) {
        if (input.systemInfo && !reach.allReachable && !reach.reachable.contains(handler))
            continue;
        // 窗口属性中的所属类型来自同一条引用，已报告窗口名时不再重复报类型错误。
        if (missingWindowRows.contains({handler, offset})) continue;
        checkDataType(type, "表达式", DiagnosticTargetKind::None, handler, 0, 0, -1, offset);
    }

    const bool filterUnconsumed = input.systemInfo && !reach.allReachable;

    for (std::size_t i = 0; i < model.globals.size(); ++i) {
        const auto& v = model.globals[i];
        if (input.compileConditions && !input.compileConditions->IncludesRemark(v.remark))
            continue;
        const Severity sev = (!filterUnconsumed || consumedGlobals.contains(v.id))
            ? Severity::Error : Severity::Warning;
        checkDataType(v.type, "全局变量" + VariableLabel(v),
                      DiagnosticTargetKind::GlobalVariable, 0, 0, v.id, static_cast<i32>(i), {}, sev);
    }
    for (const auto& assembly : model.assemblies) {
        if (input.compileConditions && !input.compileConditions->IncludesRemark(assembly.remark))
            continue;
        const bool classConsumed = assembly.IsClass() && consumedTypes.contains(assembly.id);
        for (std::size_t i = 0; i < assembly.variableList.size(); ++i) {
            const auto& v = assembly.variableList[i];
            if (input.compileConditions && !input.compileConditions->IncludesRemark(v.remark))
                continue;
            const Severity sev = (!filterUnconsumed || classConsumed || consumedAsmVars.contains(v.id))
                ? Severity::Error : Severity::Warning;
            checkDataType(v.type,
                          "程序集“" + std::string(assembly.name.c_str()) + "”的变量" + VariableLabel(v),
                          DiagnosticTargetKind::AssemblyVariable, 0, assembly.id, v.id, static_cast<i32>(i), {}, sev);
        }
    }
    for (const auto& dt : model.dataTypes) {
        std::vector<program::Variable> decodedMembers;
        const auto& members = !dt.memberList.empty()
            ? dt.memberList
            : (decodedMembers = eobjparse::sections::DecodeVariables(
                   dt.memberCount, {dt.membersRaw.data(), dt.membersRaw.size()}, charset));
        const Severity sev = (!filterUnconsumed || consumedTypes.contains(dt.id))
            ? Severity::Error : Severity::Warning;
        for (std::size_t i = 0; i < members.size(); ++i) {
            const auto& m = members[i];
            checkDataType(m.type,
                          "自定义数据类型“" + std::string(dt.name.c_str()) + "”的成员" + VariableLabel(m),
                          DiagnosticTargetKind::DataTypeMember, 0, dt.id, m.id, static_cast<i32>(i), {}, sev);
        }
    }
    for (std::size_t slot = 0; slot < model.handlers.size(); ++slot) {
        const auto& handler = model.handlers[slot];
        if (packages && slot < packages->packageNames.size() && !packages->packageNames[slot].empty())
            continue;
        const auto* assembly = model.FindAssembly(handler.assembly);
        if (input.compileConditions &&
            (!input.compileConditions->IncludesRemark(handler.remark) ||
             (assembly && !input.compileConditions->IncludesRemark(assembly->remark))))
            continue;
        if (input.systemInfo && !reach.allReachable && !reach.reachable.contains(handler.id))
            continue;
        const std::string subPrefix = "子程序“" + std::string(handler.name.c_str()) + "”";
        checkDataType(handler.resultType, subPrefix + "的返回值",
                      DiagnosticTargetKind::Subroutine, handler.id, handler.assembly, handler.id, -1);
        for (std::size_t i = 0; i < handler.argumentVariables.size(); ++i) {
            const auto& p = handler.argumentVariables[i];
            checkDataType(p.type, subPrefix + "的参数" + VariableLabel(p),
                          DiagnosticTargetKind::Parameter, handler.id, handler.assembly, p.id, static_cast<i32>(i));
        }
        for (std::size_t i = 0; i < handler.localVariables.size(); ++i) {
            const auto& v = handler.localVariables[i];
            checkDataType(v.type, subPrefix + "的局部变量" + VariableLabel(v),
                          DiagnosticTargetKind::LocalVariable, handler.id, handler.assembly, v.id, static_cast<i32>(i));
        }
    }
    for (const auto& dll : model.dllCommands) {
        const auto params = eobjparse::sections::DecodeVariables(
            dll.parameterCount, {dll.parametersRaw.data(), dll.parametersRaw.size()}, charset);
        const Severity sev = (!filterUnconsumed || consumedDlls.contains(dll.id))
            ? Severity::Error : Severity::Warning;
        for (std::size_t i = 0; i < params.size(); ++i) {
            const auto& p = params[i];
            checkDataType(p.type,
                          "DLL 命令“" + std::string(dll.name.c_str()) + "”的参数" + VariableLabel(p),
                          DiagnosticTargetKind::DllParameter, 0, dll.id, p.id, static_cast<i32>(i), {}, sev);
        }
    }

    result.insert(result.end(), std::make_move_iterator(stmtDiags.begin()),
                  std::make_move_iterator(stmtDiags.end()));
    return result;
}

}  // namespace easyc::semantics
