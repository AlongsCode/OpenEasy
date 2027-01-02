#include "checker_internal.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_set>
#include <vector>

#include "easyc/command/builtin.hpp"
#include "easyc/command/preprocess.hpp"
#include "easyc/program/calls.hpp"
#include "easyc/program/decode.hpp"
#include "easyc/program/types.hpp"
#include "easyc/project/reachability.hpp"
#include "easyc/semantics/preprocess.hpp"
#include "edk/abi.hpp"
#include "edk/ids.hpp"

namespace easyc::semantics::detail {

namespace {

void CheckRequiredCall(const projection::Input& input, const program::VariableIndex& variables,
                       u16 library, u32 commandId,
                       std::span<const Argument> args, bool hasReceiver, u32 handler, u32 offset,
                       std::vector<CallArgumentDiagnostic>& errors) {
    if (library == 0xFFFEu && !hasReceiver) {
        const auto* callee = OrdinaryProcedure(*input.program, commandId);
        if (!callee || args.size() >= callee->argumentCount) return;
        const auto missing = std::span(callee->argumentVariables).subspan(args.size());
        if (std::ranges::any_of(missing, [](const auto& arg) { return !(arg.flags & 4u) && !arg.name.empty(); }))
            errors.push_back({handler, offset, 10042, "调用子程序“" + std::string(callee->name.c_str()) + "”时所传递的参数太少。"});
        return;
    }
    if (library == 0u && !hasReceiver && (commandId == 750u || commandId == 751u) && input.program) {
        const auto findVariable = [&](u32 id) -> std::optional<std::pair<u32, bool>> {
            if (const auto* variable = variables.Find(id))
                return std::pair<u32, bool>{variable->type, variable->dimensions != 0u};
            return std::nullopt;
        };
        CheckJsonLiteral(commandId, args, *input.program, findVariable, input.findLibraryCommand,
            [&](u32 code, std::string message) { errors.push_back({handler, offset, code, std::move(message)}); });
        return;
    }
    if (library >= 0xFFFCu || !input.findLibraryCommand) return;
    const auto info = input.findLibraryCommand(library, commandId);
    if (!info || info->name.empty() || info->argumentCount <= 0 ||
        static_cast<std::size_t>(info->argumentCount) != info->arguments.size()) return;
    // Control flow, assignments, short-circuit logic and compiler intrinsics have
    // private calling conventions; their SDK prototypes alone do not describe the call.
    using Code = command::ReservedCode;
    const auto code = static_cast<Code>(info->reserved);
    if (info->reserved && !(info->reserved & 0x8000u) &&
        !(code >= Code::Negate && code <= Code::GreaterEqual) &&
        code != Code::Choose && code != Code::Select && code != Code::ExecuteBranch &&
        code != Code::AsyncSpawn && code != Code::Await && code != Code::AwaitAll) return;
    const auto count = info->arguments.size();
    if (args.size() > count && !(info->state & (1u << 5))) return;
    for (std::size_t index = std::max(count, args.size()); index-- > 0;) {
        const auto& param = info->arguments[std::min(index, count - 1)];
        if ((param.flags & 2u) || (index >= args.size() && (param.flags & 1u))) continue;
        if (index < args.size() && !eobjparse::program::IsAbsentArgument(args[index])) {
            if (args[index].kind != Argument::Kind::Constant || !args[index].accessors.empty()) continue;
            const auto value = FoldConstant(args[index], info->name, 0, &input);
            if (!value || value->kind != Constant::Kind::Empty) continue;
        }
        const auto label = param.name.empty() ? std::to_string(index + 1) : "“" + param.name + "”";
        errors.push_back({handler, offset, 10048, "“" + info->name + "”库命令的参数" + label + "不能接受空数据。"});
        return; // one diagnostic per call, matching the emitter's reverse parameter order
    }
}

}  // namespace

void CheckCallOperands(const ProgramModel& model, u16 library, u32 id, std::optional<u16> sdkReserved,
                       std::span<const Argument> args,
                       const std::string& where, CheckResult& result,
                       const LibraryCommandLookup& findLibraryCommand, const Scope& scope,
                       const Argument* receiver, const ImplicitWindowContext& implicitWindow,
                       const DllRecordParameters& dllRecords,
                       const eobjparse::sections::ModuleRecords* modules,
                       u32 handlerId, u32 statementOffset) {
    if (library == 0xFFFCu) {
        result.diagnostics.push_back(Error("10023", where, "子程序指针调用已经被废弃不支持。"));
        return;
    }
    const auto canReportMissing = [&] {
        return scope.HasProjectContext() && id != 0 && (!modules || !eobjparse::sections::ModuleCoversId(*modules, id));
    };
    const auto missingName = [&]() -> std::string {
        const auto* symbol = scope.FindById(id);
        if (symbol && symbol->id == id && symbol->kind == SymbolKind::External)
            return symbol->name;
        return {};
    };
    if (library == 0xFFFEu) {
        const auto* callee = model.FindHandler(id);
        if (!callee && canReportMissing()) {
            result.diagnostics.push_back(Error("10002", where, "指定子程序或类方法名称“" + missingName() + "”未找到。"));
            return;
        }
        const auto* owner = callee ? model.FindAssembly(callee->assembly) : nullptr;
        if (owner && !owner->IsClass() && receiver && receiver->kind == Argument::Kind::Variable &&
            receiver->accessors.empty()) {
            const auto* symbol = scope.FindById(receiver->id);
            if (symbol && !symbol->array && symbol->type != kAllType &&
                program::IsBuiltinType(symbol->type)) {
                result.diagnostics.push_back(Error("10120", where,
                    "指定子程序“" + std::string(callee->name.c_str()) +
                    "”不为自定义类的方法，不能通过对象调用。"));
                return;
            }
        }
        if (owner && owner->IsClass()) {
            const std::string_view name(callee->name.c_str());
            const bool explicitReceiver = receiver && receiver->kind != Argument::Kind::None;
            if (explicitReceiver && (name == "_初始化" || name == "_销毁")) {
                result.diagnostics.push_back(Error("10115", where,
                    "不能直接调用类的“_初始化”和“_销毁”方法。"));
                return;
            }
            bool canResolve = explicitReceiver || scope.IsClassMethod();
            if (explicitReceiver && receiver->kind == Argument::Kind::Variable && receiver->accessors.empty()) {
                if (const auto* symbol = scope.FindById(receiver->id); symbol && symbol->type &&
                    symbol->type != kAllType) {
                    if (program::IsBuiltinType(symbol->type)) {
                        canResolve = false;
                    } else if (const auto* receiverClass = model.FindAssembly(symbol->type);
                               receiverClass && receiverClass->IsClass()) {
                        canResolve = false;
                        std::unordered_set<u32> visited;
                        for (auto* current = receiverClass;
                             current && current->IsClass() && visited.insert(current->id).second;
                             current = model.FindAssembly(current->baseClass)) {
                            if (current->id == owner->id ||
                                std::ranges::any_of(model.handlers, [&](const Handler& method) {
                                    return method.assembly == current->id &&
                                        std::string_view(method.name.c_str()) == name;
                                })) {
                                canResolve = true;
                                break;
                            }
                        }
                    }
                }
            }
            if (!canResolve) {
                result.diagnostics.push_back(Error("10002", where,
                    "指定子程序或类方法名称“" + std::string(name) + "”未找到。"));
                return;
            }
        }
    }
    if (library == 0xFFFDu) {
        if (receiver && receiver->kind != Argument::Kind::None) {
            result.diagnostics.push_back(Error("10027", where, "不能通过对象变量调用Dll命令。"));
            return;
        }
        const auto dll = std::ranges::find(model.dllCommands, id, &program::DllCommand::id);
        if (dll == model.dllCommands.end()) {
            if (canReportMissing())
                result.diagnostics.push_back(Error("10003", where, "指定Dll命令名称“" + missingName() + "”未找到。"));
            return;
        }
        const std::string name = "“" + std::string(dll->name.c_str()) + "”";
        if (args.size() != dll->parameterCount) {
            const bool extra = args.size() > dll->parameterCount;
            result.diagnostics.push_back(Error(extra ? "10054" : "10055", where,
                "调用DLL命令" + name + (extra ? "时传递了过多的参数。" : "时所传递的参数太少。")));
            return;
        }
        const auto records = dllRecords.find(id);
        for (std::size_t index = args.size(); index-- > 0;) {
            if (eobjparse::program::IsAbsentArgument(args[index])) {
                result.diagnostics.push_back(Error("10056", where, name + "DLL命令的参数 " +
                    std::to_string(index + 1) + " 不能接受空数据。"));
                return;
            }
            const u32 argType = args[index].accessors.empty() ? TypeOf(args[index], scope, model) : 0u;
            if (argType == edk::abi::kJsonDataType) {
                result.diagnostics.push_back(Error("10057", where, name + "DLL命令的参数 " +
                    std::to_string(index + 1) + " 不能传递 JSON 数据。"));
                return;
            }
            if (records != dllRecords.end() && records->second[index] != 0 &&
                argType == records->second[index]) {
                result.diagnostics.push_back(Error("10053", where, name + "DLL命令的参数 " +
                    std::to_string(index + 1) + " 数据中存在窗口/窗口组件/菜单数据类型成员。"));
                return;
            }
        }
        if (std::string_view(dll->api.c_str()).empty() && std::string_view(dll->name.c_str()).empty()) {
            result.diagnostics.push_back(Error("10058", where,
                name + "DLL命令没有指定在Dll库中欲调用命令的名称。"));
            return;
        }
        return;
    }
    const auto* builtin = command::CompilerKeyword(library, id, sdkReserved);
    if (!builtin && library < 0xFFFC && findLibraryCommand) {
        const auto info = findLibraryCommand(library, id);
        if (!info || info->name.empty() || info->reserved || info->argumentCount < 0 ||
            static_cast<std::size_t>(info->argumentCount) != info->arguments.size())
            return;
        constexpr u16 allowAppend = 1u << 5;
        const auto count = info->arguments.size();
        const auto name = "“" + info->name + "”";
        const bool member = info->category == -1;
        const bool matchesImplicitWindow = [&]() -> bool {
            if (!implicitWindow.windowType || (implicitWindow.windowType & 0xC0000000u) != 0u) return false;
            const u32 winLib = (implicitWindow.windowType & ~0x20000000u) >> 16;
            const u16 winOwner = static_cast<u16>(implicitWindow.windowType);
            if (!winLib || !winOwner) return false;
            if (winLib != static_cast<u32>(library) + 1) return false;
            if (info->ownerTypes.empty()) return true;
            return std::ranges::contains(info->ownerTypes, winOwner);
        }();
        if (member && !receiver && !matchesImplicitWindow) {
            result.diagnostics.push_back(Error("10029", where,
                "指定库命令" + name + "为对象成员命令，必须通过对象调用。"));
            return;
        }
        if (member && !receiver && matchesImplicitWindow) {
            const std::string windowName = implicitWindow.formName.empty()
                ? std::string("当前窗口")
                : implicitWindow.formName;
            Diagnostic warning = Warning(kImplicitWindowMemberWarning, where,
                "省略窗口名隐式调用根窗口方法" + name + "，建议指定明确窗口对象（如“" +
                windowName + "." + info->name + " ()”）。");
            warning.targetKind = DiagnosticTargetKind::Statement;
            warning.handlerId = handlerId;
            warning.statementOffset = statementOffset;
            result.diagnostics.push_back(std::move(warning));
        }
        if (receiver && receiver->kind == Argument::Kind::Variable && receiver->accessors.empty()) {
            const auto* symbol = scope.FindById(receiver->id);
            if (symbol && symbol->array) {
                result.diagnostics.push_back(Error("10091", where, "调用对象为数组或者数据类型错误。"));
                return;
            }
            const auto type = TypeOf(*receiver, scope, model);
            const auto owner = static_cast<u16>(type);
            const bool scalar = type != 0 && program::IsBuiltinType(type);
            const bool knownSdkOwner = type >> 16 == static_cast<u32>(library) + 1 && owner;
            const bool missingMember = (member && !info->ownerTypes.empty() &&
                !std::ranges::contains(info->ownerTypes, owner) &&
                !std::ranges::contains(info->ownerTypes, u16{1}));
            if (scalar || (knownSdkOwner && (!member || missingMember))) {
                result.diagnostics.push_back(Error("36", where, "找不到指定的对象成员命令名称" + name + "。"));
                return;
            }
        }
        if (args.size() > count && (count == 0 || !(info->state & allowAppend))) {
            result.diagnostics.push_back(Error("10045", where, "调用库命令" + name + "时传递了过多的参数。"));
            return;
        }
        if (library == 0 && (id == 750 || id == 751)) {
            const auto findVariable = [&](u32 variableId) -> std::optional<std::pair<u32, bool>> {
                if (const Symbol* symbol = scope.FindById(variableId))
                    return std::pair<u32, bool>{symbol->type, symbol->array};
                return std::nullopt;
            };
            CheckJsonLiteral(id, args, model, findVariable, findLibraryCommand, [&](u32 code, std::string message) {
                result.diagnostics.push_back(Error(std::to_string(code), where, std::move(message)));
            });
        }
        return;
    }
    if (!builtin)
        return;
    const auto code = static_cast<command::ReservedCode>(builtin->reserved);
    if (code == command::ReservedCode::And || code == command::ReservedCode::Or) {
        for (const auto& operand : args) {
            if (operand.kind == Argument::Kind::Call) {
                const auto* nested = command::CompilerKeyword(operand);
                if (nested && nested->reserved == static_cast<u16>(command::ReservedCode::End)) {
                    result.diagnostics.push_back(Error("10066", where, "用作提供参数数据的子语句未返回数据。"));
                    return;
                }
                continue;
            }
            if (!operand.accessors.empty())
                continue;
            const auto type = operand.kind == Argument::Kind::Number ? AssignmentNumberType(operand.number) :
                TypeOf(operand, scope, model);
            const auto* symbol = operand.kind == Argument::Kind::Variable ? scope.FindById(operand.id) : nullptr;
            const bool array = symbol && symbol->array;
            if (!type || type == kAllType || (type == kBoolType && !array))
                continue;
            auto name = std::string(program::BuiltinTypeName(type));
            if (name.empty()) {
                const auto record = std::ranges::find(model.dataTypes, type, &program::DataType::id);
                if (record == model.dataTypes.end())
                    continue;
                name = record->name.c_str();
            }
            if (array)
                name += " 数组";
            result.diagnostics.push_back(Error("10044", where,
                "不能将“" + name + "”数据转换到“逻辑型”数据。"));
            return;
        }
    }
    if (code == command::ReservedCode::ClassSelf && !scope.IsClassMethod()) {
        result.diagnostics.push_back(Error("10166", where, "只能在类方法中调用\"类自身\"命令."));
        return;
    }
    if (code == command::ReservedCode::ReadMem) {
        if (args.size() < 2) {
            result.diagnostics.push_back(Error("10046", where,
                "调用库命令“读自内存”时所传递的参数太少。"));
            return;
        }
        if (args.size() > 3) {
            result.diagnostics.push_back(Error("10045", where,
                "调用库命令“读自内存”时传递了过多的参数。"));
            return;
        }
        if (eobjparse::program::IsAbsentArgument(args[0]) || eobjparse::program::IsAbsentArgument(args[1])) {
            result.diagnostics.push_back(Error("10048", where,
                "“读自内存”库命令的参数不能接受空数据。"));
            return;
        }
        const auto& targetArg = args[1];
        const u32 targetKindByte = targetArg.kind == Argument::Kind::Variable
            ? edk::ids::KindByte(targetArg.id) : 0u;
        const bool isUnitRef = targetKindByte == 0x06u || targetKindByte == 0x16u ||
                               targetKindByte == 0x26u || targetKindByte == 0x52u;
        if (targetArg.kind != Argument::Kind::Variable || isUnitRef) {
            result.diagnostics.push_back(Error("10051", where,
                "“读自内存”库命令的参数“目标变量”需要直接提供数组或非数组变量。"));
            return;
        }
    }
    if (code == command::ReservedCode::Macro) {
        for (std::size_t i = 0; i < args.size(); ++i) {
            if (args[i].kind == Argument::Kind::Variable) {
                result.diagnostics.push_back(Error("10160", where,
                    "为宏命令提供的第" + std::to_string(i + 1) + "个参数不是常量数据。"));
                return;
            }
            if (i != 0 && args[i].token == eobjparse::program::TokenByte(eobjparse::program::Token::SubprogramAddress) &&
                model.FindHandler(args[i].id)) {
                result.diagnostics.push_back(Error("10162", where,
                    "为宏命令提供的第" + std::to_string(i + 1) + "个参数数据类型不被支持。"));
                return;
            }
        }
        if (!args.empty() && args.front().kind == Argument::Kind::Text &&
            std::ranges::all_of(args.subspan(1), [](const Argument& argument) {
                using Kind = Argument::Kind;
                return argument.kind == Kind::Number || argument.kind == Kind::Text ||
                    argument.kind == Kind::Boolean || argument.kind == Kind::DateTime ||
                    argument.kind == Kind::UInt64 || argument.kind == Kind::ByteSet ||
                    argument.token == eobjparse::program::TokenByte(eobjparse::program::Token::ArrayLiteralBegin);
            })) {
            const std::string_view name(args.front().text.c_str());
            const auto isDigit = [](unsigned char ch) { return ch >= '0' && ch <= '9'; };
            if (name.empty() || isDigit(static_cast<unsigned char>(name.front())) ||
                std::ranges::any_of(name, [&](unsigned char ch) {
                    return ch < 0x80 && !isDigit(ch) && !(ch >= 'A' && ch <= 'Z') &&
                        !(ch >= 'a' && ch <= 'z') && ch != '_';
                })) {
                result.diagnostics.push_back(Error("10161", where,
                    "无法载入宏命令中所指定名称\"" + std::string(name) + "\"的编译器插件。"));
                return;
            }
        }
    }
    if ((code == command::ReservedCode::ExchangeVariables ||
         code == command::ReservedCode::ForceExchangeVariables) && args.size() == 2) {
        for (std::size_t i = args.size(); i-- > 0;)
            if (args[i].kind != Argument::Kind::Variable && !eobjparse::program::IsAbsentArgument(args[i]) &&
                args[i].kind != Argument::Kind::Call) {
                result.diagnostics.push_back(Error("10051", where, "“" + std::string(builtin->name) +
                    "”库命令的参数“变量" + std::to_string(i + 1) + "”需要直接提供数组或非数组变量。"));
                return;
            }
        const auto* left = args[0].kind == Argument::Kind::Variable && args[0].accessors.empty()
            ? scope.FindById(args[0].id) : nullptr;
        const auto* right = args[1].kind == Argument::Kind::Variable && args[1].accessors.empty()
            ? scope.FindById(args[1].id) : nullptr;
        if (left && right && left->type && right->type && left->type != kAllType && right->type != kAllType) {
            if (code == command::ReservedCode::ExchangeVariables &&
                (left->type != right->type || left->array != right->array)) {
                result.diagnostics.push_back(Error("10157", where,
                    "\"交换变量\"命令的两个变量参数的数据类型必须完全一致。"));
                return;
            }
            const u32 ptrDwords = result.targetPointer64 ? 2u : 1u;
            const auto leftWidth = left->array ? ptrDwords : program::BuiltinSlotDwords(left->type, result.targetPointer64);
            const auto rightWidth = right->array ? ptrDwords : program::BuiltinSlotDwords(right->type, result.targetPointer64);
            if (leftWidth && rightWidth && leftWidth != rightWidth) {
                result.diagnostics.push_back(Error("10159", where,
                    "\"交换变量\"命令的两个变量参数的数据尺寸不一致。"));
                return;
            }
        }
    }
    if (!args.empty()) {
        const auto& first = args.front();
        if (args.size() == 1 && (code == command::ReservedCode::Hexadecimal ||
                                 code == command::ReservedCode::Binary)) {
            const bool hex = code == command::ReservedCode::Hexadecimal;
            const std::string name = "\"" + std::string(builtin->name) + "\"";
            if (first.kind == Argument::Kind::Text) {
                const std::string_view value(first.text.c_str());
                const std::string_view digits = hex ? "0123456789abcdefABCDEF" : "01";
                if (value.empty() || value.size() > (hex ? 8u : 32u) ||
                    value.find_first_not_of(digits) != std::string_view::npos)
                    result.diagnostics.push_back(Error(hex ? "10152" : "10154", where,
                        "为" + name + "命令所提供的\"" + std::string(value) + "\"文本常量参数无效。"));
            } else if (first.kind == Argument::Kind::Number) {
                if (auto conversion = CheckScalarConversion(AssignmentNumberType(first.number),
                        program::TypeId(program::BuiltinType::Text), where))
                    result.diagnostics.push_back(std::move(*conversion));
            } else if (first.kind == Argument::Kind::Variable && first.accessors.empty()) {
                const auto* symbol = scope.FindById(first.id);
                if (symbol && !symbol->array && symbol->type == program::TypeId(program::BuiltinType::Text))
                    result.diagnostics.push_back(Error(hex ? "10151" : "10153", where,
                        name + "命令只接受文本常量参数。"));
            }
        }
        if (code == command::ReservedCode::GetProgramName &&
            (first.kind == Argument::Kind::Variable ||
             (first.kind == Argument::Kind::Number && (first.number < -0x1p31 ||
                first.number >= 0x1p31 || std::trunc(first.number) != first.number)))) {
            result.diagnostics.push_back(Error("10155", where, "\"取程序名称\"命令只接受整数常量参数。"));
            return;
        }
        if (first.kind == Argument::Kind::Variable) {
            if (code == command::ReservedCode::UnicodeText || code == command::ReservedCode::UnicodeTextLength) {
                result.diagnostics.push_back(Error("10167", where, "待转换到Unicode文本数据的文本不是常量。"));
                return;
            }
            if (code == command::ReservedCode::HasConditionalMacro) {
                result.diagnostics.push_back(Error("10168", where, "所欲检查其是否被定义的条件宏名不是常量。"));
                return;
            }
        }
    }
    const auto operandType = [&](const Argument& argument) {
        return argument.accessors.empty() && argument.kind != Argument::Kind::Call
            ? TypeOf(argument, scope, model) : 0u;
    };
    const bool executeBranch = code == command::ReservedCode::ExecuteBranch;
    if ((code == command::ReservedCode::Select || code == command::ReservedCode::Choose || executeBranch) &&
        args.size() >= 3 && args.front().kind == Argument::Kind::Variable) {
        u32 lastType = 0;
        for (const auto& option : args.subspan(1)) {
            const auto type = operandType(option);
            if (!type)
                break;
            if (type == kAllType)
                continue;
            if (lastType && lastType != type &&
                !(IsAssignmentNumber(lastType) && IsAssignmentNumber(type))) {
                result.diagnostics.push_back(Error("10084", where, executeBranch
                    ? "“仅执行分支”的各分支返回类型必须相同或可以互相转换。"
                    : "“选择”和“多项选择”命令的各备选参数数据类型必须相同或可以互相转换。"));
                return;
            }
            lastType = type;
        }
    }
    if (code == command::ReservedCode::Add && args.size() >= 2) {
        const auto type = operandType(args.front());
        if ((type == kBoolType || type == program::TypeId(program::BuiltinType::DateTime)) &&
            std::ranges::all_of(args, [&](const Argument& operand) { return operandType(operand) == type; })) {
            result.diagnostics.push_back(Error("10044", where, "不能将“" +
                std::string(program::BuiltinTypeName(type)) + "”数据转换到“双精度小数型”数据。"));
            return;
        }
    }
    if (code >= command::ReservedCode::Equal && code <= command::ReservedCode::GreaterEqual && args.size() == 2) {
        if (auto diagnostic = CheckComparison(code, args, scope, model, where))
            result.diagnostics.push_back(std::move(*diagnostic));
    }
    if (code == command::ReservedCode::IsMissing && !args.empty()) {
        const auto& operand = args.front();
        const auto* symbol = operand.kind == Argument::Kind::Variable && operand.accessors.empty()
            ? scope.FindById(operand.id) : nullptr;
        if (!symbol || symbol->kind != SymbolKind::Parameter)
            result.diagnostics.push_back(Error("10073", where, "“是否为空”命令只能接收子程序参数变量。"));
        else if (!symbol->optional)
            result.diagnostics.push_back(Error("10074", where, "“是否为空”命令测试的参数 " +
                std::to_string(symbol->parameterIndex) + " 没有设置“可空”标志。"));
    }
    if (code == command::ReservedCode::Counter && !args.empty() && args.front().kind == Argument::Kind::Number &&
        args.front().number >= -0x1p31 && std::trunc(args.front().number) < 0)
        result.diagnostics.push_back(Error("10065", where, "计次循环的“循环次数”参数值必须大于等于零。"));
    if (code == command::ReservedCode::ArrayBound && args.size() >= 2 && args[0].kind == Argument::Kind::Variable &&
        args[0].accessors.empty() && args[1].kind == Argument::Kind::Number) {
        const auto* symbol = scope.FindById(args[0].id);
        const auto dimension = std::trunc(args[1].number);
        if (symbol && symbol->array && dimension > -0x1p31 && dimension < 1)
            result.diagnostics.push_back(Error("10083", where, "数组维索引必须大于或等于 1。"));
    }
    if (args.empty() && (code == command::ReservedCode::And || code == command::ReservedCode::Or))
        result.diagnostics.push_back(Error("10046", where,
            "调用库命令“" + std::string(builtin->name) + "”时所传递的参数太少。"));
    if (args.size() < 2)
        return;
    if (code == command::ReservedCode::Divide) {
        for (const auto& operand : args.subspan(1)) {
            if (operand.kind == Argument::Kind::Number && operand.number == 0.0) {
                result.diagnostics.push_back(Error("10069", where, "除数不能为零"));
                return;
            }
        }
    } else if ((code == command::ReservedCode::Choose || executeBranch) && args.front().kind == Argument::Kind::Number) {
        const double index = std::trunc(args.front().number);
        if (index >= -0x1p31 && index < 0x1p31 &&
            (index < 1 || index >= static_cast<double>(args.size())))
            result.diagnostics.push_back(Error("10085", where, executeBranch
                ? "“仅执行分支”命令的索引值小于 1 或超出分支数"
                : "“多项选择”命令的索引值参数小于一或超出了所提供参数表范围"));
    } else if ((code == command::ReservedCode::InsertMember || code == command::ReservedCode::DeleteMember) &&
               args.size() == 3 && args[0].kind == Argument::Kind::Variable && args[0].accessors.empty() &&
               args[1].kind == Argument::Kind::Number) {
        const auto* array = scope.FindById(args[0].id);
        const double position = std::trunc(args[1].number);
        if (array && array->array && position >= -0x1p31 && position < 1) {
            const bool insert = code == command::ReservedCode::InsertMember;
            const auto& value = args[2];
            if (value.accessors.empty() && !eobjparse::program::IsAbsentArgument(value)) {
                const auto source = TypeOf(value, scope, model);
                const auto destination = insert ? array->type : program::TypeId(program::BuiltinType::Int);
                if (source) {
                    if (auto conversion = CheckScalarConversion(source, destination, where)) {
                        result.diagnostics.push_back(std::move(*conversion));
                        return;
                    }
                }
            }
            result.diagnostics.push_back(insert
                ? Error("10088", where, "“插入成员”命令的欲插入位置参数值必须大于或等于一。")
                : Error("10089", where, "“删除成员”命令的欲删除位置参数值必须大于或等于一。"));
        }
    } else if (code == command::ReservedCode::ResizeArray) {
        const auto bounds = args.subspan(2);
        if (bounds.size() > 127) {
            result.diagnostics.push_back(Error("10086", where, "数组维数不能超过 127 。"));
            return;
        }
        for (const auto& bound : bounds) {
            if (bound.kind != Argument::Kind::Number)
                continue;
            const double value = std::trunc(bound.number);
            if (value >= -0x1p31 && value < static_cast<double>(bounds.size() <= 1 ? 0 : 1)) {
                result.diagnostics.push_back(Error("10087", where,
                    "“重定义数组”命令的数组维定义参数值必须大于零或单维时大于等于零。"));
                return;
            }
        }
    }
}

// 仅排除直接传入成员事件绑定命令的地址。即使同一子程序还被用作原生
// 回调，其他取址点仍按导出签名检查。事件签名由适配器按 EVENT_INFO2 核对。
bool IsMemberEventBinding(const LibraryCommandLookup& lookup, u16 library, u32 command,
                          std::span<const Argument> args) {
    if (!lookup || args.size() != 1 ||
        args.front().token != eobjparse::program::TokenByte(eobjparse::program::Token::SubprogramAddress))
        return false;
    const auto info = lookup(library, command);
    return info && info->bindsMemberEvent;
}

u32 ProcedureScalarType(const Argument* argument, const Scope& scope, const ProgramModel& model,
                        const LibraryCommandLookup& findLibraryCommand) {
    u32 source = 0;
    if (argument && !eobjparse::program::IsAbsentArgument(*argument)) {
        if (!argument->accessors.empty())
            return 0;
        if (argument->kind == Argument::Kind::Variable) {
            const auto* symbol = scope.FindById(argument->id);
            if (!symbol || symbol->array)
                return 0;
            source = symbol->type;
        } else if (argument->kind == Argument::Kind::Number) {
            source = AssignmentNumberType(argument->number);
        } else if (argument->kind == Argument::Kind::Call) {
            if (argument->library == 0xFFFEu) {
                if (const auto* handler = model.FindHandler(argument->command))
                    source = handler->resultType;
            } else if (findLibraryCommand) {
                if (const auto info = findLibraryCommand(argument->library, argument->command)) {
                    if (info->state & edk::abi::Raw(edk::abi::CommandState::ReturnArray))
                        return 0;
                    source = info->returnType;
                    if (source && (source & 0xC0000000u) == 0 && (source >> 16) == 0)
                        source |= (static_cast<u32>(argument->library) + 1u) << 16;
                }
            }
            if (!source)
                source = TypeOf(*argument, scope, model);
        } else if (ArrayElementFamily(*argument) != LiteralFamily::Unknown) {
            source = TypeOf(*argument, scope, model);
        }
    }
    return source;
}

std::optional<Diagnostic> CheckProcedureScalar(const Argument* argument, u32 destination,
                                              const Scope& scope, const ProgramModel& model,
                                              const std::string& where,
                                              const LibraryCommandLookup& findLibraryCommand) {
    const u32 source = ProcedureScalarType(argument, scope, model, findLibraryCommand);
    return source ? CheckScalarConversion(source, destination, where) : std::nullopt;
}

const program::Handler* OrdinaryProcedure(const ProgramModel& model, u32 id) {
    const auto* callee = model.FindHandler(id);
    const auto* owner = callee ? model.FindAssembly(callee->assembly) : nullptr;
    if (!callee || !owner || owner->IsClass() || callee->code.statements.empty() ||
        callee->argumentCount != callee->argumentVariables.size())
        return nullptr;
    return callee;
}

std::optional<Diagnostic> CheckProcedureArguments(const ProgramModel& model, u32 id,
                                                  std::span<const Argument> arguments,
                                                  const Scope& scope, const std::string& where,
                                                  const LibraryCommandLookup& findLibraryCommand,
                                                  CheckResult& result, u32 handlerId,
                                                  u32 statementOffset) {
    const auto* callee = OrdinaryProcedure(model, id);
    if (!callee) return std::nullopt;
    const auto parameters = std::span(callee->argumentVariables);
    const auto name = "“" + std::string(callee->name.c_str()) + "”";
    constexpr u16 optionalFlag = 4, arrayFlag = 8, referenceFlag = 2;
    if (arguments.size() > parameters.size())
        return Error("10041", where, "调用子程序" + name + "时传递了过多的参数。");
    for (std::size_t index = arguments.size(); index-- > 0;) {
        const auto& parameter = parameters[index];
        if (eobjparse::program::IsAbsentArgument(arguments[index])) {
            if (!(parameter.flags & optionalFlag) && !parameter.name.empty())
                return Error("10043", where, name + "子程序的参数 " +
                    std::to_string(index + 1) + " 不能接受空数据。");
        } else if (!parameter.dimensions && !(parameter.flags & (arrayFlag | referenceFlag)) && parameter.type) {
            const u32 source = ProcedureScalarType(&arguments[index], scope, model, findLibraryCommand);
            if (!source) continue;
            if (auto diagnostic = CheckScalarConversion(source, parameter.type, where))
                return diagnostic;
            CheckIntegerLiteralOverflow(arguments[index], parameter.type, where, result, handlerId, statementOffset);
            if (!result.targetPointer64 || source == parameter.type ||
                arguments[index].kind == Argument::Kind::Number)
                continue;
            const auto from = IntegerTypeOf(source, true), to = IntegerTypeOf(parameter.type, true);
            if (!from.bits || !to.bits) continue;
            std::string detail;
            if (from.bits > to.bits)
                detail = "隐式整数窄化可能丢失高位";
            else if (from.isUnsigned != to.isUnsigned && (!from.isUnsigned || from.bits == to.bits))
                detail = "隐式整数符号转换可能改变数值";
            if (detail.empty()) continue;
            Diagnostic warning = Warning("D1010", where,
                detail + "，将“" + std::string(program::BuiltinTypeName(source)) + "”传给“" +
                std::string(program::BuiltinTypeName(parameter.type)) + "”。");
            warning.targetKind = DiagnosticTargetKind::Statement;
            warning.handlerId = handlerId;
            warning.statementOffset = statementOffset;
            result.diagnostics.push_back(std::move(warning));
        }
    }
    return std::nullopt;
}

std::vector<CallArgumentDiagnostic> CollectRequiredCallArguments(
    const projection::Input& input, text::Charset charset, const eobjparse::sections::ModuleRecords* modules,
    const eobjparse::sections::PackageInfo* packages, project::Reachability& reach,
    bool includeCallbacks) {
    std::vector<CallArgumentDiagnostic> result;
    if (!input.program) return result;
    const auto& model = *input.program;
    const auto variables = program::BuildVariableIndex(model);
    program::CallGraph activeCalls;
    std::vector<program::AddressSite> nativeCallbacks;
    for (std::size_t slot = 0; slot < model.handlers.size(); ++slot) {
        const auto& handler = model.handlers[slot];
        if (packages && slot < packages->packageNames.size() && !packages->packageNames[slot].empty()) continue;
        const auto* assembly = model.FindAssembly(handler.assembly);
        if (input.compileConditions && (!input.compileConditions->IncludesRemark(handler.remark) ||
            (assembly && !input.compileConditions->IncludesRemark(assembly->remark)))) continue;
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
            if (!row.hasCall || (row.flags & (0x40u | 0x20u))) continue;
            const auto call = [&](u16 library, u32 id, std::span<const Argument> args,
                                  const Argument* receiver, program::CallKind kind) {
                if (library == 0xFFFEu)
                    activeCalls.sites.push_back({handler.id, row.offset, kind, library, id,
                        receiver ? program::ReceiverType(variables, *receiver) : 0, bool(receiver)});
                CheckRequiredCall(input, variables, library, id, args, bool(receiver), handler.id, row.offset, result);
            };
            const auto visit = [&](const auto& self, const Argument& arg, bool event = false) -> void {
                if (arg.kind == Argument::Kind::Constant && arg.token == eobjparse::program::TokenByte(eobjparse::program::Token::SubprogramAddress)) {
                    activeCalls.addressTaken.push_back({handler.id, row.offset, arg.id});
                    if (includeCallbacks && !event) nativeCallbacks.push_back(activeCalls.addressTaken.back());
                }
                for (const auto& r : arg.receiver) self(self, r);
                const auto* op = arg.kind == Argument::Kind::Call ? command::CompilerKeyword(arg) : nullptr;
                using Code = command::ReservedCode;
                const auto code = static_cast<Code>(op ? op->reserved : 0);
                const bool bindsEvent = includeCallbacks && !arg.receiver.empty() &&
                    IsMemberEventBinding(input.findLibraryCommand, arg.library, arg.command, arg.args);
                for (const auto& child : arg.args) {
                    self(self, child, bindsEvent);
                    if (code == Code::And || code == Code::Or) {
                        const auto value = FoldReleasePredicate(child, handler.name, &input);
                        if (value && *value == (code == Code::Or)) break;
                    }
                }
                if (arg.kind == Argument::Kind::Call)
                    call(arg.library, arg.command, arg.args,
                         arg.receiver.empty() ? nullptr : &arg.receiver.front(), program::CallKind::Nested);
                for (const auto& accessor : arg.accessors) self(self, accessor);
            };
            visit(visit, row.receiver);
            const bool bindsEvent = includeCallbacks && row.receiver.kind != Argument::Kind::None &&
                IsMemberEventBinding(input.findLibraryCommand, row.library, row.command, row.arguments);
            for (const auto& arg : row.arguments) visit(visit, arg, bindsEvent);
            call(row.library, row.command, row.arguments,
                 row.receiver.kind == Argument::Kind::None ? nullptr : &row.receiver, program::CallKind::Statement);
        }
    }
    if (input.systemInfo) {
        reach = project::AnalyzeReachableCalls(model, program::ClassModel::Build(model, charset),
            input.systemInfo, input.resource, modules, nullptr, activeCalls);
        if (!reach.allReachable)
            std::erase_if(result, [&](const auto& item) { return !reach.reachable.contains(item.handlerId); });
    }
    if (includeCallbacks) {
        std::set<std::tuple<u32, u32, u32>> seenCallbacks;
        for (const auto& taken : nativeCallbacks) {
            if (input.systemInfo && !reach.allReachable && !reach.reachable.contains(taken.owner))
                continue;
            if (!seenCallbacks.emplace(taken.owner, taken.offset, taken.handlerId).second)
                continue;
            for (const auto& diag : CheckCallbackSignature(model, taken.handlerId, "")) {
                u32 numericCode = 0;
                const auto* first = diag.code.data();
                const auto* last = first + diag.code.size();
                (void)std::from_chars(first, last, numericCode);
                result.push_back({taken.owner, taken.offset, numericCode, diag.message});
            }
        }
    }
    return result;
}

}  // namespace easyc::semantics::detail

namespace easyc::semantics {

using namespace detail;

std::vector<CallArgumentDiagnostic> CheckRequiredCallArguments(
    const projection::Input& input, text::Charset charset,
    const eobjparse::sections::ModuleRecords* modules, const eobjparse::sections::PackageInfo* packages,
    bool includeCallbacks) {
    project::Reachability reach;
    return CollectRequiredCallArguments(input, charset, modules, packages, reach, includeCallbacks);
}

}  // namespace easyc::semantics
