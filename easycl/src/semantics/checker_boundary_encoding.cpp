#include "checker_attrs_internal.hpp"

#include <algorithm>
#include <functional>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "easyc/command/builtin.hpp"
#include "easyc/program/decode.hpp"
#include "edk/abi.hpp"
#include "edk/ids.hpp"

namespace easyc::semantics::detail {

void CheckBoundaryEncodingLeafHandler(
    const ProgramModel& model,
    const eobjparse::sections::ExtendedAttributes& attributes,
    const AttrTargetInfo& target,
    edk::attrs::BoundaryEncoding encoding,
    text::Charset charset,
    const eobjparse::sections::ProgramResource* resource,
    const LibraryCommandLookup& findLibraryCommand,
    std::vector<Diagnostic>& diagnostics) {
    if (!target.handler)
        return;
    const auto& h = *target.handler;

    auto makeDiag = [&](Severity sev, std::string code, std::string msg) {
        AppendAttrDiagnostic(diagnostics, sev, std::move(code), target, std::move(msg));
    };

    if (HandlerHasBoolAttr(attributes, h, "异步", "async")) {
        makeDiag(Severity::Error, "10245",
                 "@边界编码（非 UTF-8）不能与 @异步 组合使用：" + h.name);
        return;
    }
    if (HandlerHasBoolAttr(attributes, h, "可错误", "fallible")) {
        makeDiag(Severity::Error, "10245",
                 "@边界编码（非 UTF-8）不能与 @可错误 组合使用：" + h.name);
        return;
    }
    for (const auto& p : h.argumentVariables) {
        if (p.type == edk::abi::sdt_all && (!(p.flags & 2u) || (p.flags & 8u) || p.dimensions != 0u)) {
            makeDiag(Severity::Error, "10249",
                     "@边界编码（非 UTF-8）纯置入代码子程序“" + h.name + "”的参数“" + p.name +
                     "”为按值或数组通用型（置入代码下无运行期类型标签，无法安全转码），请改用参考通用型或明确文本型。");
        }
    }

    const bool isUtf16 = (encoding == edk::attrs::BoundaryEncoding::Utf16);
    auto isSdkType = [](u32 type) -> bool {
        if (type == 0u || (type & 0x80000000u) != 0u) return false;
        const u32 kb = edk::ids::KindByte(type);
        if (kb == 0x41u || edk::ids::AssemblyKindOf(type) == edk::ids::AssemblyKind::Class)
            return false;
        const u32 libSlot1 = (type & ~0x20000000u) >> 16;
        const u32 ord = type & 0xFFFFu;
        return libSlot1 >= 1u && ord >= 1u;
    };

    std::unordered_map<u32, std::vector<program::Variable>> dataTypeMembers;
    for (const auto& dt : model.dataTypes) {
        std::vector<program::Variable> members = dt.memberList;
        if (members.empty() && dt.memberCount > 0 && !dt.membersRaw.empty()) {
            members = eobjparse::sections::DecodeVariables(
                dt.memberCount, {dt.membersRaw.data(), dt.membersRaw.size()}, charset);
        }
        dataTypeMembers.emplace(dt.id, std::move(members));
    }

    // 递归判定类型是否含文本型、通用型或支持库对象/窗体/字体/JSON 类型（防环）
    std::function<bool(u32, std::set<u32>&)> typeHasTextOrAny =
        [&](u32 type, std::set<u32>& visited) -> bool {
            if (type == edk::abi::sdt_text || type == edk::abi::sdt_all || isSdkType(type))
                return true;
            if (edk::ids::KindByte(type) == 0x41u) {
                if (!visited.insert(type).second) return false;
                if (auto it = dataTypeMembers.find(type); it != dataTypeMembers.end()) {
                    for (const auto& f : it->second)
                        if (typeHasTextOrAny(f.type, visited)) return true;
                }
                return false;
            }
            if (edk::ids::AssemblyKindOf(type) == edk::ids::AssemblyKind::Class) {
                if (!visited.insert(type).second) return false;
                if (const auto* cls = model.FindAssembly(type)) {
                    for (const auto& v : cls->variableList)
                        if (typeHasTextOrAny(v.type, visited)) return true;
                    if (cls->baseClass != 0u && typeHasTextOrAny(cls->baseClass, visited)) return true;
                }
            }
            return false;
        };
    auto containsTextOrAny = [&](u32 type) -> bool {
        std::set<u32> visited;
        return typeHasTextOrAny(type, visited);
    };

    for (const auto& loc : h.localVariables) {
        if ((loc.flags & 1u) && containsTextOrAny(loc.type)) {
            makeDiag(Severity::Error, "10248",
                     "@边界编码（非 UTF-8）纯置入代码子程序“" + h.name +
                     "”禁止声明文本/通用型/对象静态局部变量：" + VariableLabel(loc) + "。");
        }
    }

    // 收集所有变量类型信息用于精确类型推导（UTF-16 运算符/拷贝检查 + JSON 下标/控件属性拦截）
    struct ExprTypeInfo {
        u32 type = 0u;
        bool isArray = false;
        std::size_t dims = 0u;
    };
    std::unordered_map<u32, ExprTypeInfo> varTypes;
    auto registerVar = [&](const program::Variable& v, bool paramFlags) {
        const bool isArr = (paramFlags && (v.flags & 8u) != 0u) || v.dimensions != 0u || !v.arrayBounds.empty();
        const std::size_t dims = v.dimensions != 0u ? v.dimensions
            : (!v.arrayBounds.empty() ? v.arrayBounds.size() : (isArr ? 1u : 0u));
        varTypes[v.id] = {v.type ? v.type : static_cast<u32>(edk::abi::sdt_int), isArr, dims};
    };
    for (const auto& g : model.globals) registerVar(g, false);
    for (const auto& a : model.assemblies)
        for (const auto& v : a.variableList) registerVar(v, false);
    for (const auto& p : h.argumentVariables) registerVar(p, true);
    for (const auto& loc : h.localVariables) registerVar(loc, false);

    // 收集所有外部（全局/程序集/类成员）含文本、通用型或 SDK 对象变量，以及窗体/控件单元
    std::unordered_map<u32, std::pair<std::string, std::string>> extTextVars;
    for (const auto& g : model.globals) {
        if (containsTextOrAny(g.type))
            extTextVars.emplace(g.id, std::pair{std::string("全局变量"), VariableLabel(g)});
    }
    for (const auto& a : model.assemblies) {
        const std::string kind = a.IsClass() ? "类成员变量" : "程序集变量";
        for (const auto& v : a.variableList) {
            if (containsTextOrAny(v.type))
                extTextVars.emplace(v.id, std::pair{kind, VariableLabel(v)});
        }
    }
    std::unordered_map<u32, std::string> formUnits;
    if (resource) {
        for (const auto& form : resource->forms) {
            formUnits.emplace(form.id, form.name.empty() ? HexId(form.id) : form.name);
            for (const auto& unit : form.units)
                formUnits.emplace(unit.id, unit.name.empty() ? HexId(unit.id) : unit.name);
        }
    }

    auto resolveMemberType = [&](u32 ownerType, u32 memberId) -> ExprTypeInfo {
        if (auto it = dataTypeMembers.find(ownerType); it != dataTypeMembers.end()) {
            for (const auto& f : it->second) {
                if (f.id == memberId) {
                    const bool isArr = f.dimensions != 0u || !f.arrayBounds.empty();
                    const std::size_t dims = f.dimensions != 0u ? f.dimensions : f.arrayBounds.size();
                    return {f.type ? f.type : static_cast<u32>(edk::abi::sdt_int), isArr, dims};
                }
            }
        }
        if (edk::ids::AssemblyKindOf(ownerType) == edk::ids::AssemblyKind::Class) {
            u32 curCls = ownerType;
            std::set<u32> seen;
            while (curCls != 0u && seen.insert(curCls).second) {
                const auto* cls = model.FindAssembly(curCls);
                if (!cls) break;
                for (const auto& f : cls->variableList) {
                    if (f.id == memberId) {
                        const bool isArr = f.dimensions != 0u || !f.arrayBounds.empty();
                        const std::size_t dims = f.dimensions != 0u ? f.dimensions : f.arrayBounds.size();
                        return {f.type ? f.type : static_cast<u32>(edk::abi::sdt_int), isArr, dims};
                    }
                }
                curCls = cls->baseClass;
            }
        }
        if (auto vit = varTypes.find(memberId); vit != varTypes.end())
            return vit->second;
        return {};
    };

    std::function<ExprTypeInfo(const program::Argument&)> inferExprType =
        [&](const program::Argument& a) -> ExprTypeInfo {
            using K = program::Argument::Kind;
            ExprTypeInfo cur{};
            if (a.token == eobjparse::program::TokenByte(eobjparse::program::Token::ArrayLiteralBegin)) {
                if (!a.args.empty()) {
                    auto elem = inferExprType(a.args.front());
                    return {elem.type, true, 1u};
                }
                return {0u, true, 1u};
            }
            if (a.kind == K::Text) {
                cur = {edk::abi::sdt_text, false, 0u};
            } else if (a.kind == K::ByteSet) {
                cur = {edk::abi::sdt_bin, false, 0u};
            } else if (a.kind == K::Boolean) {
                cur = {edk::abi::sdt_bool, false, 0u};
            } else if (a.kind == K::Number) {
                cur = {edk::abi::sdt_int, false, 0u};
            } else if (a.kind == K::UInt64) {
                cur = {edk::abi::sdt_uint64, false, 0u};
            } else if (a.kind == K::DateTime) {
                cur = {edk::abi::sdt_date_time, false, 0u};
            } else if (a.kind == K::Constant) {
                if (a.token == eobjparse::program::TokenByte(eobjparse::program::Token::SubprogramAddress)) {
                    cur = {edk::abi::sdt_sub_ptr, false, 0u};
                } else if (a.token == eobjparse::program::TokenByte(eobjparse::program::Token::ProjectConstant) && resource) {
                    const auto it = std::ranges::find(
                        resource->constants, a.id, &eobjparse::sections::ResourceConstant::id);
                    if (it != resource->constants.end()) {
                        if (it->kind != edk::ids::ResourceKind::Constant)
                            cur = {edk::abi::sdt_bin, false, 0u};
                        else if (it->decodedValue.kind == eobjparse::sections::ConstantValue::Kind::Text)
                            cur = {edk::abi::sdt_text, false, 0u};
                        else if (it->decodedValue.kind == eobjparse::sections::ConstantValue::Kind::Number)
                            cur = {edk::abi::sdt_int, false, 0u};
                    }
                }
            } else if (a.kind == K::Variable) {
                if (auto vit = varTypes.find(a.id); vit != varTypes.end())
                    cur = vit->second;
            } else if (a.kind == K::Call && a.library == 0u && a.receiver.empty()) {
                if (const auto* b = command::FindBuiltinCommand(0u, a.command)) {
                    using RC = command::ReservedCode;
                    const auto rc = static_cast<RC>(b->reserved);
                    if (rc == RC::Add) {
                        bool isText = false;
                        for (const auto& sub : a.args) {
                            const auto t = inferExprType(sub).type;
                            if (t == edk::abi::sdt_text || t == edk::abi::sdt_all) isText = true;
                        }
                        cur = {isText ? static_cast<u32>(edk::abi::sdt_text) : static_cast<u32>(edk::abi::sdt_int), false, 0u};
                    } else if (rc == RC::Select || rc == RC::Choose || rc == RC::ExecuteBranch) {
                        for (std::size_t idx = 1u; idx < a.args.size(); ++idx) {
                            if (!eobjparse::program::IsAbsentArgument(a.args[idx])) {
                                cur = inferExprType(a.args[idx]);
                                break;
                            }
                        }
                    } else if (rc >= RC::Equal && rc <= RC::Not) {
                        cur = {edk::abi::sdt_bool, false, 0u};
                    } else if (rc == RC::GetAddress || rc == RC::GetDataAddress ||
                               rc == RC::GetVarAddress || rc == RC::GetVarDataAddress ||
                               rc == RC::GetSubprogramAddress || rc == RC::StandardTypeSize ||
                               rc == RC::ArrayCount || rc == RC::ArrayBound || rc == RC::ClassSelf) {
                        cur = {edk::abi::sdt_int, false, 0u};
                    } else if (rc == RC::ReadMem) {
                        cur = {edk::abi::sdt_bool, false, 0u};
                    }
                }
            }
            for (const auto& acc : a.accessors) {
                if (acc.kind == K::Index) {
                    if (cur.type == edk::abi::kJsonDataType && !cur.isArray) {
                        cur = {edk::abi::kJsonDataType, false, 0u};
                    } else if (cur.isArray) {
                        if (cur.dims <= 1u) {
                            cur.isArray = false;
                            cur.dims = 0u;
                        } else {
                            --cur.dims;
                        }
                    }
                } else if (acc.kind == K::Member) {
                    const u32 owner = acc.owner != 0u ? acc.owner : cur.type;
                    cur = resolveMemberType(owner, acc.id);
                }
            }
            return cur;
        };

    auto isUnsafeUtf16CopyType = [&](const ExprTypeInfo& info) -> bool {
        if (info.type == 0u) return false;
        if (info.isArray) return containsTextOrAny(info.type);
        return info.type != edk::abi::sdt_text && containsTextOrAny(info.type);
    };

    auto isAllowedCoreLeafCmd = [](u32 cmd) -> bool {
        if (cmd == 205u) return true;  // 取数据类型尺寸
        const auto* b = command::FindBuiltinCommand(0u, cmd);
        if (!b) return false;
        using RC = command::ReservedCode;
        switch (static_cast<RC>(b->reserved)) {
            case RC::If: case RC::IfTrue: case RC::Switch:
            case RC::While: case RC::WhileTail:
            case RC::DoWhile: case RC::DoWhileTail:
            case RC::For: case RC::ForTail:
            case RC::Counter: case RC::CounterTail:
            case RC::Continue: case RC::Break: case RC::Return:
            case RC::Negate: case RC::Multiply: case RC::Divide:
            case RC::Add: case RC::Subtract:
            case RC::Equal: case RC::NotEqual:
            case RC::Less: case RC::Greater: case RC::LessEqual: case RC::GreaterEqual:
            case RC::And: case RC::Or: case RC::Not:
            case RC::Assign: case RC::AssignChain:
            case RC::ExchangeVariables: case RC::ForceExchangeVariables:
            case RC::ArrayCount: case RC::ArrayBound:
            case RC::Select: case RC::Choose: case RC::ExecuteBranch:
            case RC::MachineCode:
            case RC::IsMissing: case RC::IsDebugVersion: case RC::HasConditionalMacro:
            case RC::Hexadecimal: case RC::Binary:
            case RC::ClassSelf:
            case RC::StandardTypeSize:
            case RC::ReadMem:
            case RC::GetAddress: case RC::GetDataAddress:
            case RC::GetVarAddress: case RC::GetVarDataAddress:
            case RC::GetSubprogramAddress:
                return true;
            default:
                return false;
        }
    };
    auto isAllowedSpecAddrCmd = [&](u16 lib, u32 cmd) -> bool {
        if (lib == 0u || lib >= model.libraries.size()) return false;
        const auto& desc = model.libraries[lib];
        const bool isSpec = edk::attrs::ascii_iequals(desc.guid, "A512548E76954B6E92C21055517615B0") ||
                            edk::attrs::ascii_iequals(desc.file, "spec");
        return isSpec && (cmd == 1u || cmd == 2u || cmd == 3u);
    };

    bool hasInlineCode = false;
    std::set<std::pair<u16, u32>> reportedBadCalls;
    std::set<u32> reportedBadVars;
    std::set<u32> reportedBadUnits;
    std::set<u32> reportedBadSdkOwners;
    bool reportedJsonSubscript = false;
    bool reportedUtf16Concat = false;
    bool reportedUtf16Compare = false;
    bool reportedUtf16Copy = false;

    auto checkCall = [&](u16 callLib, u32 callCmd, bool hasReceiver,
                         const std::vector<program::Argument>& callArgs) {
        if (callLib == 0xFFFFu) return;
        if (callLib == 0u && !hasReceiver) {
            const auto* b = command::FindBuiltinCommand(0u, callCmd);
            if (b && command::HasNeed(b->needs, command::CommandNeed::InlineCode)) {
                hasInlineCode = true;
                return;
            }
            if (isAllowedCoreLeafCmd(callCmd)) {
                if (isUtf16 && b) {
                    using RC = command::ReservedCode;
                    const auto rc = static_cast<RC>(b->reserved);
                    if (rc == RC::Add) {
                        for (const auto& arg : callArgs) {
                            const auto t = inferExprType(arg).type;
                            if (t == edk::abi::sdt_text || t == edk::abi::sdt_all) {
                                if (!reportedUtf16Concat) {
                                    reportedUtf16Concat = true;
                                    makeDiag(Severity::Error, "10247",
                                             "@边界编码 UTF-16 纯置入代码子程序“" + h.name +
                                             "”禁止在易语句中使用 + 拼接 UTF-16 文本（仅支持单字节 NUL 文本，请改在置入代码中处理或拆到 UTF-8 包装层）。");
                                }
                                break;
                            }
                        }
                    } else if (rc >= RC::Equal && rc <= RC::GreaterEqual) {
                        for (const auto& arg : callArgs) {
                            const auto t = inferExprType(arg).type;
                            if (t == edk::abi::sdt_text || t == edk::abi::sdt_all) {
                                if (!reportedUtf16Compare) {
                                    reportedUtf16Compare = true;
                                    makeDiag(Severity::Error, "10247",
                                             "@边界编码 UTF-16 纯置入代码子程序“" + h.name +
                                             "”禁止在易语句中直接比较 UTF-16 文本（比较运算符按单字节扫描，请改在置入代码中处理或拆到 UTF-8 包装层）。");
                                }
                                break;
                            }
                        }
                    } else if (rc == RC::Assign || rc == RC::AssignChain) {
                        for (const auto& arg : callArgs) {
                            if (isUnsafeUtf16CopyType(inferExprType(arg))) {
                                if (!reportedUtf16Copy) {
                                    reportedUtf16Copy = true;
                                    makeDiag(Severity::Error, "10247",
                                             "@边界编码 UTF-16 纯置入代码子程序“" + h.name +
                                             "”禁止在易语句中整体拷贝含文本的结构体、文本数组或通用型值（请逐字段/元素操作或改在置入代码中处理）。");
                                }
                                break;
                            }
                        }
                    } else if (rc == RC::Select || rc == RC::Choose || rc == RC::ExecuteBranch) {
                        for (std::size_t idx = 1u; idx < callArgs.size(); ++idx) {
                            if (isUnsafeUtf16CopyType(inferExprType(callArgs[idx]))) {
                                if (!reportedUtf16Copy) {
                                    reportedUtf16Copy = true;
                                    makeDiag(Severity::Error, "10247",
                                             "@边界编码 UTF-16 纯置入代码子程序“" + h.name +
                                             "”禁止在易语句中整体拷贝含文本的结构体、文本数组或通用型值（请逐字段/元素操作或改在置入代码中处理）。");
                                }
                                break;
                            }
                        }
                    } else if (rc == RC::Return && callArgs.size() == 1u &&
                               !eobjparse::program::IsAbsentArgument(callArgs[0])) {
                        if (isUnsafeUtf16CopyType(inferExprType(callArgs[0]))) {
                            if (!reportedUtf16Copy) {
                                reportedUtf16Copy = true;
                                makeDiag(Severity::Error, "10247",
                                         "@边界编码 UTF-16 纯置入代码子程序“" + h.name +
                                         "”禁止在易语句中直接返回含文本的结构体、文本数组或通用型值（底层深拷贝按单字节扫描）。");
                            }
                        }
                    }
                }
                return;
            }
            if (!reportedBadCalls.emplace(callLib, callCmd).second) return;
            std::string cname;
            if (b && !b->name.empty()) {
                cname = std::string(b->name);
            } else if (findLibraryCommand) {
                if (auto info = findLibraryCommand(0u, callCmd); info && !info->name.empty())
                    cname = info->name;
            }
            if (cname.empty()) cname = "核心库命令#" + std::to_string(callCmd);
            makeDiag(Severity::Error, "10247",
                     "@边界编码（非 UTF-8）纯置入代码子程序“" + h.name +
                     "”禁止调用运行时核心库命令：" + cname + "。");
            return;
        }
        if (callLib == 0xFFFEu) {
            if (!reportedBadCalls.emplace(callLib, callCmd).second) return;
            const auto* callee = model.FindHandler(callCmd);
            const std::string cname = (callee && !callee->name.empty()) ? callee->name : HexId(callCmd);
            makeDiag(Severity::Error, "10247",
                     "@边界编码（非 UTF-8）纯置入代码子程序“" + h.name +
                     "”禁止调用其他子程序：" + cname + "。");
            return;
        }
        if (callLib == 0xFFFDu) {
            if (!reportedBadCalls.emplace(callLib, callCmd).second) return;
            const auto dit = std::ranges::find(model.dllCommands, callCmd, &program::DllCommand::id);
            const std::string cname = (dit != model.dllCommands.end() && !dit->name.empty())
                ? dit->name : HexId(callCmd);
            makeDiag(Severity::Error, "10247",
                     "@边界编码（非 UTF-8）纯置入代码子程序“" + h.name +
                     "”禁止调用外部 DLL 命令：" + cname + "。");
            return;
        }
        if (!hasReceiver && isAllowedSpecAddrCmd(callLib, callCmd)) return;
        if (!reportedBadCalls.emplace(callLib, callCmd).second) return;
        std::string cname;
        if (findLibraryCommand) {
            if (auto info = findLibraryCommand(callLib, callCmd); info && !info->name.empty())
                cname = info->name;
        }
        if (cname.empty()) {
            std::string libName = (callLib < model.libraries.size() && !model.libraries[callLib].file.empty())
                ? model.libraries[callLib].file : ("支持库#" + std::to_string(callLib));
            cname = libName + ".命令#" + std::to_string(callCmd);
        }
        makeDiag(Severity::Error, "10247",
                 "@边界编码（非 UTF-8）纯置入代码子程序“" + h.name +
                 "”禁止调用外部支持库命令：" + cname + "。");
    };

    auto checkUnitId = [&](u32 id) -> bool {
        if (auto uit = formUnits.find(id); uit != formUnits.end()) {
            if (reportedBadUnits.insert(id).second) {
                makeDiag(Severity::Error, "10248",
                         "@边界编码（非 UTF-8）纯置入代码子程序“" + h.name +
                         "”禁止读写窗体或控件属性：" + uit->second + "。");
            }
            return true;
        }
        const u32 kb = edk::ids::KindByte(id);
        if (kb == 0x52u || kb == 0x06u || kb == 0x16u) {
            if (reportedBadUnits.insert(id).second) {
                makeDiag(Severity::Error, "10248",
                         "@边界编码（非 UTF-8）纯置入代码子程序“" + h.name +
                         "”禁止读写窗体或控件属性：" + HexId(id) + "。");
            }
            return true;
        }
        return false;
    };

    std::function<void(const program::Argument&)> visitArg = [&](const program::Argument& a) {
        if (a.kind == program::Argument::Kind::Call) {
            checkCall(a.library, a.command, !a.receiver.empty(), a.args);
        } else if (a.kind == program::Argument::Kind::Variable) {
            if (auto vit = extTextVars.find(a.id); vit != extTextVars.end()) {
                if (reportedBadVars.insert(a.id).second) {
                    makeDiag(Severity::Error, "10248",
                             "@边界编码（非 UTF-8）纯置入代码子程序“" + h.name +
                             "”禁止直接读写外部文本/通用型/对象" + vit->second.first + "：" + vit->second.second + "。");
                }
            } else {
                (void)checkUnitId(a.id);
            }
        } else if (isUtf16 && a.token == eobjparse::program::TokenByte(eobjparse::program::Token::ArrayLiteralBegin)) {
            for (const auto& item : a.args) {
                const auto t = inferExprType(item).type;
                if (t == edk::abi::sdt_text || t == edk::abi::sdt_all) {
                    if (!reportedUtf16Copy) {
                        reportedUtf16Copy = true;
                        makeDiag(Severity::Error, "10247",
                                 "@边界编码 UTF-16 纯置入代码子程序“" + h.name +
                                 "”禁止在易语句中构造文本数组字面量。");
                    }
                    break;
                }
            }
        }
        for (const auto& r : a.receiver) visitArg(r);
        for (const auto& sub : a.args) visitArg(sub);
        ExprTypeInfo cur{};
        if (a.kind == program::Argument::Kind::Variable) {
            if (auto vit = varTypes.find(a.id); vit != varTypes.end())
                cur = vit->second;
        } else if (a.kind == program::Argument::Kind::Call) {
            program::Argument rootNoAcc = a;
            rootNoAcc.accessors.clear();
            cur = inferExprType(rootNoAcc);
        }
        for (const auto& acc : a.accessors) {
            if (acc.kind == program::Argument::Kind::Index) {
                if (cur.type == edk::abi::kJsonDataType && !cur.isArray) {
                    if (!reportedJsonSubscript) {
                        reportedJsonSubscript = true;
                        makeDiag(Severity::Error, "10247",
                                 "@边界编码（非 UTF-8）纯置入代码子程序“" + h.name +
                                 "”禁止使用 JSON 下标运行时读写（会调用核心库 JSON 命令）。");
                    }
                } else if (cur.isArray) {
                    if (cur.dims <= 1u) {
                        cur.isArray = false;
                        cur.dims = 0u;
                    } else {
                        --cur.dims;
                    }
                }
            } else if (acc.kind == program::Argument::Kind::Member) {
                const u32 sdkOwner = isSdkType(acc.owner) ? acc.owner
                    : (isSdkType(cur.type) ? cur.type : 0u);
                if (sdkOwner != 0u) {
                    if (reportedBadSdkOwners.insert(sdkOwner).second) {
                        makeDiag(Severity::Error, "10248",
                                 "@边界编码（非 UTF-8）纯置入代码子程序“" + h.name +
                                 "”禁止读写窗体、控件或支持库对象属性：" + HexId(sdkOwner) + "。");
                    }
                } else if (auto vit = extTextVars.find(acc.id); vit != extTextVars.end()) {
                    if (reportedBadVars.insert(acc.id).second) {
                        makeDiag(Severity::Error, "10248",
                                 "@边界编码（非 UTF-8）纯置入代码子程序“" + h.name +
                                 "”禁止直接读写外部文本/通用型/对象" + vit->second.first + "：" + vit->second.second + "。");
                    }
                } else {
                    (void)checkUnitId(acc.id);
                }
                const u32 owner = acc.owner != 0u ? acc.owner : cur.type;
                cur = resolveMemberType(owner, acc.id);
            }
            visitArg(acc);
        }
    };

    if (auto decoded = program::DecodeHandlerForEmission(h, charset, model.FindHandlerIdMap(h.id))) {
        for (const auto& row : *decoded) {
            const auto tok = static_cast<eobjparse::program::Token>(row.tag);
            if ((tok == eobjparse::program::Token::CallStatement ||
                 tok == eobjparse::program::Token::CaseStatement ||
                 tok == eobjparse::program::Token::LoopBegin ||
                 tok == eobjparse::program::Token::LoopTail) &&
                (row.flags & 0x20u)) {
                continue;
            }
            if (tok == eobjparse::program::Token::CallStatement && row.hasCall && row.library == 0xFFFFu)
                continue;
            if (row.hasCall)
                checkCall(row.library, row.command, row.receiver.kind != program::Argument::Kind::None, row.arguments);
            if (row.receiver.kind != program::Argument::Kind::None)
                visitArg(row.receiver);
            for (const auto& arg : row.arguments)
                visitArg(arg);
        }
    }

    if (!hasInlineCode) {
        makeDiag(Severity::Error, "10246",
                 "子程序“" + h.name + "”标注了非 UTF-8 的 @边界编码，必须包含至少 1 处「置入代码」（仅限纯汇编叶子子程序）。");
    }
}

}  // namespace easyc::semantics::detail
