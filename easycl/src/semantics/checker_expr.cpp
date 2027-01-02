#include "checker_internal.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "easyc/command/builtin.hpp"
#include "easyc/command/preprocess.hpp"
#include "easyc/program/declarations.hpp"
#include "easyc/program/types.hpp"
#include "easyc/util/reader.hpp"
#include "edk/abi.hpp"
#include "edk/ids.hpp"

namespace easyc::semantics::detail {

u32 LiteralType(const Argument& argument) {
    using Kind = Argument::Kind;
    switch (argument.kind) {
        case Kind::Number: return program::TypeId(program::BuiltinType::Double);
        case Kind::Boolean: return kBoolType;
        case Kind::ByteSet: return program::TypeId(program::BuiltinType::Bin);
        case Kind::Text: return program::TypeId(program::BuiltinType::Text);
        case Kind::DateTime: return program::TypeId(program::BuiltinType::DateTime);
        case Kind::UInt64: return program::WideLiteralType(argument.integer);
        default: return 0;
    }
}

// 表达式类型（0 = 未知）。只做一层，足够支撑条件/赋值的检查。
u32 TypeOf(const Argument& argument, const Scope& scope, const ProgramModel& model) {
    using Kind = Argument::Kind;
    switch (argument.kind) {
        case Kind::Variable: {
            if (const Symbol* symbol = scope.FindById(argument.id)) {
                if (!argument.accessors.empty() && !symbol->array &&
                    symbol->type == edk::abi::kJsonDataType &&
                    argument.accessors.front().kind == Kind::Index)
                    return kAllType;
                return symbol->type;
            }
            return 0;
        }
        case Kind::Call:
            if (argument.library == 0 && (argument.command == 750 || argument.command == 751))
                return edk::abi::kJsonDataType;
            if (argument.library == 0xFFFEu) {
                if (const auto* callee = model.FindHandler(argument.id))
                    return callee->resultType;
            }
            if (const auto* info =
                    easyc::command::CompilerKeyword(argument))
                return info->returnType;
            return 0;
        default:
            return LiteralType(argument);
    }
}

// 窗体、组件、菜单记录在引用链里是已知资源引用，不算未定义变量。
bool IsResourceReference(const eobjparse::sections::ProgramResource& resource, u32 reference) {
    const u32 low24 = reference & edk::ids::kLow24Mask;
    for (const auto& form : resource.forms) {
        if ((form.id & edk::ids::kLow24Mask) == low24)
            return true;
        for (const auto& unit : form.units)
            if ((unit.id & edk::ids::kLow24Mask) == low24)
                return true;
        // 菜单属性读写（eskin.e 里的 `0x26010D92.属性1 = …`）。
        for (const auto& menu : form.menus)
            if ((menu.id & edk::ids::kLow24Mask) == low24)
                return true;
    }
    return false;
}

JsonValueType ResolveJsonValueType(const Argument& a, const ProgramModel& model,
                                   const JsonVariableLookup& findVariable,
                                   const LibraryCommandLookup& findLibraryCommand) {
    using Kind = Argument::Kind;
    using eobjparse::program::TokenByte;
    if (eobjparse::program::IsAbsentArgument(a))
        return {};
    if (a.token == TokenByte(eobjparse::program::Token::SubprogramAddress))
        return {program::TypeId(program::BuiltinType::SubPtr)};
    if (a.token == TokenByte(eobjparse::program::Token::ArrayLiteralBegin))
        return {program::TypeId(program::BuiltinType::Bin)};
    if (a.kind == Kind::Variable) {
        const u32 kind = edk::ids::KindByte(a.id);
        if (a.accessors.empty() && (kind == 0x06u || kind == 0x16u))
            return {0x00010001u, false, true};
        const auto variable = findVariable(a.id);
        if (!variable)
            return {};
        auto [type, array] = *variable;
        for (const auto& accessor : a.accessors) {
            if (accessor.kind == Kind::Index) {
                if (!array && type == edk::abi::kJsonDataType)
                    type = kAllType;
                else
                    array = false;
                continue;
            }
            if (accessor.kind != Kind::Member)
                continue;
            const program::Variable* member = nullptr;
            if (edk::ids::KindByte(type) == 0x41u) {
                if (const auto record = std::ranges::find(model.dataTypes, type, &program::DataType::id);
                    record != model.dataTypes.end())
                    if (const auto it = std::ranges::find(record->memberList, accessor.id, &program::Variable::id);
                        it != record->memberList.end())
                        member = &*it;
            } else if (const auto* cls = model.FindAssembly(type); cls && cls->IsClass()) {
                if (const auto it = std::ranges::find(cls->variableList, accessor.id, &program::Variable::id);
                    it != cls->variableList.end())
                    member = &*it;
            }
            if (!member)
                return {};
            type = member->type;
            array = member->dimensions != 0u;
        }
        return {type, array};
    }
    if (a.kind == Kind::Call) {
        if (a.library == 0 && (a.command == 750 || a.command == 751))
            return {edk::abi::kJsonDataType};
        if (a.library == 0xFFFEu) {
            const auto* callee = model.FindHandler(a.id);
            return {callee ? callee->resultType : 0u};
        }
        if (const auto* keyword = command::CompilerKeyword(a))
            return {keyword->returnType};
        if (a.library < 0xFFFCu && findLibraryCommand)
            if (const auto info = findLibraryCommand(a.library, a.command))
                return {QualifiedLibraryType(info->returnType, a.library, edk::abi::kDataTypeSystemMask)};
        return {};
    }
    return {LiteralType(a)};
}

void CheckJsonLiteral(u32 command, std::span<const Argument> args, const ProgramModel& model,
                      const JsonVariableLookup& findVariable, const LibraryCommandLookup& findLibraryCommand,
                      const std::function<void(u32 code, std::string message)>& report) {
    const auto allowed = [](u32 type) {
        return type == 0 || type == kAllType || type == edk::abi::kJsonDataType ||
            (IsExportableBasicType(type, /*allowBin=*/true) && type != program::TypeId(program::BuiltinType::SubPtr));
    };
    const auto describe = [&](u32 type, bool array) {
        std::string label;
        if (type == edk::abi::kJsonDataType) {
            label = "JSON";
        } else if (const auto builtin = program::BuiltinTypeName(type); !builtin.empty()) {
            label = std::string(builtin);
        } else if (edk::ids::KindByte(type) == 0x41u) {
            const auto it = std::ranges::find(model.dataTypes, type, &program::DataType::id);
            label = it != model.dataTypes.end() && !it->name.empty()
                ? "自定义数据类型“" + std::string(it->name.c_str()) + "”" : "自定义数据类型";
        } else if (const auto* cls = model.FindAssembly(type); cls && cls->IsClass()) {
            label = "类模块“" + std::string(cls->name.c_str()) + "”";
        } else {
            label = "非基础类型(" + HexId(type) + ")";
        }
        return array ? label + " 数组" : label;
    };
    const auto resolve = [&](const Argument& value) {
        return ResolveJsonValueType(value, model, findVariable, findLibraryCommand);
    };
    const auto checkValue = [&](const Argument& value, const std::string& slot) {
        const auto resolved = resolve(value);
        if (resolved.windowUnit) {
            report(10172, "JSON 字面量" + slot + "的值为窗口或窗口组件对象，仅支持基础数据类型和 JSON。");
            return;
        }
        if (allowed(resolved.type))
            return;
        std::string message = "JSON 字面量" + slot + "的值类型为" + describe(resolved.type, resolved.array) +
            "，仅支持基础数据类型和 JSON";
        if (edk::ids::KindByte(resolved.type) == 0x41u && !resolved.array)
            message += "（如需转换结构体请使用 JSON.从结构）";
        report(10172, message + "。");
    };
    if (command == 751) {
        for (std::size_t i = 0; i < args.size(); ++i)
            checkValue(args[i], "数组第 " + std::to_string(i + 1) + " 项");
        return;
    }
    if (args.size() % 2 != 0) {
        report(10170, "JSON 对象字面量的键名与键值必须成对出现。");
        return;
    }
    for (std::size_t i = 0; i < args.size(); i += 2) {
        const auto key = resolve(args[i]);
        const auto ordinal = std::to_string(i / 2 + 1);
        if (eobjparse::program::IsAbsentArgument(args[i]) || key.array || key.windowUnit ||
            (key.type != 0 && key.type != kAllType && key.type != program::TypeId(program::BuiltinType::Text)))
            report(10171, "JSON 对象字面量第 " + ordinal + " 项的键名必须为文本型。");
        checkValue(args[i + 1], args[i].kind == Argument::Kind::Text && !args[i].text.empty()
            ? "键“" + std::string(args[i].text.c_str()) + "”" : "第 " + ordinal + " 项");
    }
}

std::optional<Diagnostic> CheckComparison(command::ReservedCode code, std::span<const Argument> args,
                                          const Scope& scope, const ProgramModel& model, const std::string& where) {
    using Kind = Argument::Kind;
    using program::BuiltinType;
    const bool equality = code == command::ReservedCode::Equal || code == command::ReservedCode::NotEqual;
    const auto isArrayConstant = [](const Argument& operand) {
        return operand.token == eobjparse::program::TokenByte(eobjparse::program::Token::ArrayLiteralBegin);
    };
    const auto arrayConversion = [&](u32 type) {
        return Error("10044", where, "不能将“" + std::string(program::BuiltinTypeName(type)) +
            " 数组”数据转换到“通用型”数据。");
    };
    if (isArrayConstant(args[0]) && isArrayConstant(args[1])) {
        const auto elementType = [&](const Argument& operand) {
            if (operand.args.empty())
                return 0u;
            const auto type = TypeOf(operand.args.front(), scope, model);
            return std::ranges::all_of(operand.args, [&](const Argument& item) {
                return TypeOf(item, scope, model) == type;
            }) ? type : 0u;
        };
        const auto leftElement = elementType(args[0]);
        const auto rightElement = elementType(args[1]);
        if (leftElement && rightElement) {
            if (leftElement != rightElement)
                return arrayConversion(rightElement);
            if (!equality)
                return Error("10082", where, "数组常数之间只能使用“等于”或“不等于”命令进行比较。");
        }
        return std::nullopt;
    }
    const auto scalarType = [&](const Argument& operand) {
        if (operand.token == eobjparse::program::TokenByte(eobjparse::program::Token::SubprogramAddress))
            return program::TypeId(BuiltinType::SubPtr);
        return operand.accessors.empty() && operand.kind != Kind::Call ? TypeOf(operand, scope, model) : 0u;
    };
    const auto left = scalarType(args[0]);
    const auto right = scalarType(args[1]);
    for (const auto& operand : args) {
        const auto* symbol = operand.kind == Kind::Variable ? scope.FindById(operand.id) : nullptr;
        if (symbol && operand.accessors.empty() && symbol->array && program::IsBuiltinType(symbol->type) &&
            ((left && right) || isArrayConstant(args[0]) || isArrayConstant(args[1])))
            return arrayConversion(symbol->type);
    }
    if (!left || !right || left == kAllType || right == kAllType)
        return std::nullopt;
    if (left != right) {
        if (!program::IsBuiltinType(left) || !program::IsBuiltinType(right) ||
            (IsAssignmentNumber(left) && IsAssignmentNumber(right)))
            return std::nullopt;
        if (args[0].kind != Kind::Variable && args[1].kind != Kind::Variable)
            return Error("10075", where, "被比较数据的数据类型不匹配。");
        return Error("10044", where, "不能将“" + std::string(program::BuiltinTypeName(left)) +
            "”数据转换到“" + std::string(program::BuiltinTypeName(right)) + "”数据。");
    }
    if (std::ranges::contains(model.dataTypes, left, &program::DataType::id))
        return Error("10080", where, "复合类型数据之间不能进行比较。");
    if (equality)
        return std::nullopt;
    switch (static_cast<BuiltinType>(left)) {
        case BuiltinType::SubPtr: return Error("10076", where, "子程序指针只能使用“等于”或“不等于”命令进行比较。");
        case BuiltinType::Bin: return Error("10077", where, "字节集只能使用“等于”或“不等于”命令进行比较。");
        case BuiltinType::Bool: return Error("10078", where, "逻辑值只能使用“等于”或“不等于”命令进行比较。");
        default: return std::nullopt;
    }
}

void CheckImplicitWindowProperty(const Argument& argument, const ImplicitWindowContext& implicitWindow,
                                 const projection::Input* compileInput, const std::string& where,
                                 CheckResult& result, u32 handlerId, u32 statementOffset) {
    if (argument.kind != Argument::Kind::Variable || !implicitWindow.windowType ||
        !implicitWindow.rootUnitId || implicitWindow.rootUnitId == implicitWindow.formId)
        return;
    if (argument.id != implicitWindow.rootUnitId)
        return;
    if (argument.accessors.empty() || argument.accessors.front().kind != Argument::Kind::Member)
        return;
    const u32 memberId = argument.accessors.front().id;
    if (memberId == 0u || (memberId & 0xFF000000u) != 0u)
        return;
    std::string propName;
    if (const auto [library, owner] = implicitWindow.LibraryOwner();
        library && compileInput && compileInput->findUnitProperty) {
        if (auto prop = compileInput->findUnitProperty(static_cast<u16>(library - 1u), owner, memberId - 1u);
            prop && !prop->propertyName.empty())
            propName = std::move(prop->propertyName);
    }
    if (propName.empty())
        propName = "属性" + std::to_string(memberId);
    result.diagnostics.push_back(StatementWarning(kImplicitWindowMemberWarning, where,
        "省略窗口名隐式访问根窗口属性“" + propName + "”，建议指定明确窗口对象（如“" +
        implicitWindow.DisplayName() + "." + propName + "”）。", handlerId, statementOffset));
}

LiteralFamily ArrayElementFamily(const Argument& argument) {
    switch (argument.kind) {
        case Argument::Kind::UInt64:
        case Argument::Kind::Number: return LiteralFamily::Numeric;
        case Argument::Kind::Boolean: return LiteralFamily::Logical;
        case Argument::Kind::Text: return LiteralFamily::Text;
        case Argument::Kind::DateTime: return LiteralFamily::Date;
        default: return LiteralFamily::Unknown;
    }
}

std::optional<Diagnostic> CheckScalarConversion(u32 source, u32 destination, const std::string& where) {
    if (source == destination || source == kAllType || destination == kAllType ||
        (source && !program::IsBuiltinType(source)) || (destination && !program::IsBuiltinType(destination)) ||
        (IsAssignmentNumber(source) && IsAssignmentNumber(destination)))
        return std::nullopt;
    const auto typeName = [](u32 type) {
        return type ? std::string(program::BuiltinTypeName(type)) : std::string("空白型");
    };
    return Error("10044", where, "不能将“" + typeName(source) + "”数据转换到“" +
        typeName(destination) + "”数据。");
}

IntegerTypeInfo IntegerTypeOf(u32 type, bool pointer64) {
    using Builtin = program::BuiltinType;
    switch (type) {
        case program::TypeId(Builtin::Byte): return {8, true};
        case program::TypeId(Builtin::Short): return {16, false};
        case program::TypeId(Builtin::UInt16): return {16, true};
        case program::TypeId(Builtin::Int): return {32, false};
        case program::TypeId(Builtin::UInt32): return {32, true};
        case program::TypeId(Builtin::Int64): return {64, false};
        case program::TypeId(Builtin::UInt64): return {64, true};
        case program::TypeId(Builtin::PlatformInt): return {pointer64 ? 64u : 32u, false};
        case program::TypeId(Builtin::PlatformUInt): return {pointer64 ? 64u : 32u, true};
        default: return {};
    }
}

void CheckIntegerLiteralOverflow(const Argument& argument, u32 destination, const std::string& where,
                                 CheckResult& result, u32 handlerId, u32 statementOffset) {
    const auto dst = IntegerTypeOf(destination, result.targetPointer64);
    if (!dst.bits) return;
    bool negated = false;
    const Argument* lit = &argument;
    if (lit->kind == Argument::Kind::Call && lit->receiver.empty() && lit->args.size() == 1u) {
        if (const auto* b = command::FindBuiltinCommand(lit->library, lit->command);
            b && b->reserved == static_cast<u16>(command::ReservedCode::Negate)) {
            negated = true;
            lit = &lit->args.front();
        }
    }
    bool overflow = false;
    if (lit->kind == Argument::Kind::Number) {
        const double v = negated ? -lit->number : lit->number;
        if (!std::isfinite(v)) {
            overflow = true;
        } else {
            const double tv = std::trunc(v);
            if (dst.isUnsigned) {
                overflow = !(tv >= 0.0 && tv < std::ldexp(1.0, static_cast<int>(dst.bits)));
            } else {
                const double limit = std::ldexp(1.0, static_cast<int>(dst.bits) - 1);
                overflow = !(tv >= -limit && tv < limit);
            }
        }
    } else if (lit->kind == Argument::Kind::UInt64) {
        const u64 u = lit->integer;
        if (negated) {
            overflow = dst.isUnsigned ? (u != 0u) : (u > (u64{1} << (dst.bits - 1u)));
        } else if (dst.isUnsigned) {
            overflow = dst.bits < 64u && u >= (u64{1} << dst.bits);
        } else {
            overflow = u >= (u64{1} << (dst.bits - 1u));
        }
    } else {
        return;
    }
    if (!overflow) return;
    result.diagnostics.push_back(StatementWarning(
        "D1012", where,
        "数值字面量超出“" + std::string(program::BuiltinTypeName(destination)) +
            "”表示范围，将发生溢出或截断。",
        handlerId, statementOffset));
}

bool IsAssignmentNumber(u32 type) {
    return (type & 0xC00000FFu) == 0x80000001u && program::IsBuiltinType(type);
}

u32 AssignmentNumberType(double value) {
    using program::BuiltinType;
    return program::TypeId(value >= -0x1p31 && value < 0x1p31 && std::trunc(value) == value
        ? BuiltinType::Int : BuiltinType::Double);
}

void CheckDirectAssignment(const Argument& left, const Argument& right, const Scope& scope,
                           const ProgramModel& model, const std::string& where,
                           CheckResult& result, u32 handlerId, u32 statementOffset) {
    using Kind = Argument::Kind;
    using program::BuiltinType;
    using program::TypeId;
    if (left.kind != Kind::Variable || !left.accessors.empty())
        return;
    const auto* target = scope.FindById(left.id);
    if (!target || !target->type)
        return;
    if (!target->array)
        CheckIntegerLiteralOverflow(right, target->type, where, result, handlerId, statementOffset);
    u32 sourceType = 0;
    bool sourceArray = false;
    if (right.kind == Kind::Variable && right.accessors.empty()) {
        const auto* source = scope.FindById(right.id);
        if (!source)
            return;
        if (source->id == target->id && target->type != kAllType) {
            result.diagnostics.push_back(Error("10092", where, "不能将变量自身赋值给自身。"));
            return;
        }
        sourceType = source->type;
        sourceArray = source->array;
    } else if (right.token == eobjparse::program::TokenByte(eobjparse::program::Token::ArrayLiteralBegin)) {
        sourceArray = true;
        auto family = LiteralFamily::Unknown;
        for (const auto& element : right.args) {
            const auto current = ArrayElementFamily(element);
            if (current == LiteralFamily::Unknown ||
                (family != LiteralFamily::Unknown && family != current))
                return;
            family = current;
            if (family == LiteralFamily::Numeric) {
                const auto type = element.kind == Kind::UInt64 ? program::WideLiteralType(element.integer) :
                                  AssignmentNumberType(element.number);
                if (type == TypeId(BuiltinType::Double) ||
                    (element.kind == Kind::UInt64 && sourceType != TypeId(BuiltinType::Double)))
                    sourceType = type;
                else if (sourceType != TypeId(BuiltinType::Double) && sourceType != TypeId(BuiltinType::Int64) &&
                         sourceType != TypeId(BuiltinType::UInt64)) {
                    if (element.number < 0 || element.number > 255)
                        sourceType = TypeId(BuiltinType::Int);
                    else if (sourceType == 0)
                        sourceType = TypeId(BuiltinType::Byte);
                }
            } else {
                sourceType = TypeOf(element, scope, model);
            }
        }
        if (right.args.empty())
            sourceType = TypeId(BuiltinType::Int);
    } else if (right.kind == Kind::ByteSet) {
        sourceType = TypeId(BuiltinType::Bin);
    } else if (ArrayElementFamily(right) != LiteralFamily::Unknown) {
        sourceType = right.kind == Kind::Number ? AssignmentNumberType(right.number) : TypeOf(right, scope, model);
    }
    if (!sourceType || !program::IsBuiltinType(sourceType) ||
        !program::IsBuiltinType(target->type) || target->type == kAllType || sourceType == kAllType)
        return;
    if (sourceArray == target->array && sourceType == target->type)
        return;
    const bool numericLiteralArray = right.token == eobjparse::program::TokenByte(eobjparse::program::Token::ArrayLiteralBegin) &&
                                    IsAssignmentNumber(sourceType);
    if ((IsAssignmentNumber(sourceType) && IsAssignmentNumber(target->type) &&
         ((!sourceArray && !target->array) || (target->array && numericLiteralArray))) ||
        (!target->array && target->type == TypeId(BuiltinType::Bin) && numericLiteralArray))
        return;
    const auto from = std::string(program::BuiltinTypeName(sourceType)) + (sourceArray ? " 数组" : "");
    const auto to = std::string(program::BuiltinTypeName(target->type)) + (target->array ? " 数组" : "");
    result.diagnostics.push_back(Error("10044", where, "不能将“" + from + "”数据转换到“" + to + "”数据。"));
}

// 检查一个表达式里的变量引用是否可解析；read = false 表示只写不读（赋值左值），不校验类型。
void CheckArgument(const Argument& argument, const Scope& scope,
                   const eobjparse::sections::ProgramResource* resource, const ProgramModel& model,
                   const eobjparse::sections::ModuleRecords* modules,
                   const project::ModuleLoadResult* loadedModules, const std::string& where,
                   bool read, CheckResult& result, const LibraryCommandLookup& findLibraryCommand,
                   const ImplicitWindowContext& implicitWindow, const projection::Input* compileInput,
                   const DllRecordParameters& dllRecords,
                   std::vector<PendingCallbackDiagnostic>* callbackDiagnostics, bool checkValues,
                   bool jsonIndexContext, u32 handlerId, u32 statementOffset) {
    using Kind = Argument::Kind;
    if (scope.HasProjectContext() && resource &&
        argument.token == eobjparse::program::TokenByte(eobjparse::program::Token::ProjectConstant) &&
        (!modules || !eobjparse::sections::ModuleCoversId(*modules, argument.id)) &&
        !std::ranges::contains(resource->constants, argument.id, &eobjparse::sections::ResourceConstant::id)) {
        result.diagnostics.push_back(Error("10010", where, "指定的常量或资源名称“”未找到。"));
    }
    if (callbackDiagnostics && argument.token == eobjparse::program::TokenByte(eobjparse::program::Token::SubprogramAddress)) {
        for (auto& diagnostic : CheckCallbackSignature(model, argument.id, where))
            callbackDiagnostics->push_back({argument.id, std::move(diagnostic)});
    }
    if (argument.token == eobjparse::program::TokenByte(eobjparse::program::Token::ArrayLiteralBegin)) {
        auto family = LiteralFamily::Unknown;
        for (const auto& element : argument.args) {
            if (eobjparse::program::IsAbsentArgument(element)) {
                result.diagnostics.push_back(Error("10038", where, "常数集中存在未定义的成员。"));
                break;
            }
            if (element.kind == Kind::UInt64 &&
                program::WideLiteralType(element.integer) == program::TypeId(program::BuiltinType::UInt64)) {
                result.diagnostics.push_back(Error("10040", where, "未定义错误。"));
                break;
            }
            const auto current = ArrayElementFamily(element);
            if (current == LiteralFamily::Unknown)
                break;
            if (family != LiteralFamily::Unknown && family != current) {
                result.diagnostics.push_back(Error("10039", where, "常数集中存在不同数据类型的成员。"));
                break;
            }
            family = current;
        }
    }
    if (callbackDiagnostics && argument.kind == Kind::Call && argument.library == 0xFFFEu &&
        argument.receiver.empty())
        if (auto diagnostic = CheckProcedureArguments(model, argument.command, argument.args, scope, where,
                                                      findLibraryCommand, result, handlerId, statementOffset))
            result.diagnostics.push_back(std::move(*diagnostic));
    if (checkValues && argument.kind == Kind::Call)
        CheckCallOperands(model, argument.library, argument.command, argument.sdkReserved, argument.args, where, result,
                          findLibraryCommand, scope, argument.receiver.empty() ? nullptr : &argument.receiver.front(),
                          implicitWindow, dllRecords, modules, handlerId, statementOffset);
    std::vector<bool> accessorIsJson(argument.accessors.size(), false);
    const auto walkAccessors = [&](u32 type, bool array, u8 dims) -> bool {
        for (std::size_t part = 0; part < argument.accessors.size();) {
            const auto& accessor = argument.accessors[part];
            if (accessor.kind == Kind::Index) {
                if (!array && type == edk::abi::kJsonDataType) {
                    accessorIsJson[part] = true;
                    ++part;
                    continue;
                }
                if (array && type == edk::abi::kJsonDataType && dims > 0) {
                    const auto start = part;
                    u8 consumed = 0;
                    while (part < argument.accessors.size() &&
                           argument.accessors[part].kind == Kind::Index &&
                           consumed < dims) {
                        ++part;
                        ++consumed;
                    }
                    if (part - start >= 127) {
                        result.diagnostics.push_back(Error("10036", where, "数组成员引用格式错误。"));
                        return false;
                    }
                    array = false;
                    dims = 0;
                    continue;
                }
                const auto start = part++;
                while (part < argument.accessors.size() &&
                       argument.accessors[part].kind == Kind::Index)
                    ++part;
                if (part - start >= 127 &&
                    (array || type == program::TypeId(program::BuiltinType::Bin))) {
                    result.diagnostics.push_back(Error("10036", where, "数组成员引用格式错误。"));
                    return false;
                }
                if (!array)
                    break;
                array = false;
                dims = 0;
                continue;
            }
            if (accessor.kind != Kind::Member || array)
                break;
            const auto record = std::ranges::find(model.dataTypes, type, &program::DataType::id);
            if (record == model.dataTypes.end())
                break;
            const auto fields = program::ReadDeclarations(record->membersRaw, record->memberCount, "记录成员");
            if (!fields)
                break;
            const auto field = std::ranges::find(*fields, accessor.id, &program::DeclarationRow::id);
            if (field == fields->end()) {
                result.diagnostics.push_back(Error("10008", where, "指定的成员名称“”未找到。"));
                return false;
            }
            if (field->body.size() < 7)
                break;
            type = ReadU32At(field->body, 0);
            dims = field->body[6];
            array = dims != 0;
            ++part;
        }
        return true;
    };
    if (argument.kind == Kind::Call && !argument.accessors.empty()) {
        u32 callRet = 0;
        bool callRetArray = false;
        if (argument.library == 0xFFFEu) {
            if (const auto* handler = model.FindHandler(argument.command))
                callRet = handler->resultType;
        } else if (findLibraryCommand) {
            if (const auto info = findLibraryCommand(argument.library, argument.command)) {
                constexpr u16 returnsArray = 1u << 6;
                callRet = info->returnType;
                if (callRet && (callRet & 0xC0000000u) == 0 && (callRet >> 16) == 0)
                    callRet |= (static_cast<u32>(argument.library) + 1u) << 16;
                callRetArray = (info->state & returnsArray) != 0;
            }
        }
        if (callRet && !walkAccessors(callRet, callRetArray, callRetArray ? 1u : 0u))
            return;
    }
    if (argument.kind == Kind::Variable) {
        const Symbol* symbol = scope.FindById(argument.id);
        if (checkValues && (!symbol || symbol->id != argument.id))
            CheckImplicitWindowProperty(argument, implicitWindow, compileInput, where, result,
                                        handlerId, statementOffset);
        if (symbol) {
            result.usedIds.insert(symbol->id);
            if (!walkAccessors(symbol->type, symbol->array, symbol->dimensions))
                return;
            if (read && symbol->type != 0 &&
                !(scope.HasProjectContext() && (symbol->type & 0xf0000000u) == 0x40000000u &&
                  (symbol->kind == SymbolKind::Local || symbol->kind == SymbolKind::Parameter)) &&
                !IsKnownType(model, modules, loadedModules, symbol->type) &&
                result.reportedTypes.insert(symbol->type).second)
                result.diagnostics.push_back(Error(
                    "D1003", where,
                    "变量 " + VariableLabel(*symbol) + " 的类型未定义 " + HexId(symbol->type)));
        } else if (!resource || !IsResourceReference(*resource, argument.id)) {
            ++result.unresolvedReferences;
            const auto variableKind = argument.id & 0xff000000u;
            const auto objectKind = argument.id & 0x0f000000u;
            const bool canReportMissing = scope.HasProjectContext() &&
                (!modules || !eobjparse::sections::ModuleCoversId(*modules, argument.id));
            if (canReportMissing &&
                (variableKind == 0x05000000u || variableKind == 0x15000000u || variableKind == 0x25000000u))
                result.diagnostics.push_back(Error("10006", where, "指定变量名称“”未找到。"));
            else if (canReportMissing && resource && objectKind == 0x02000000u)
                result.diagnostics.push_back(Error("10014", where, "指定窗口名称“”未找到。"));
            else if (canReportMissing && resource && objectKind == 0x06000000u &&
                     (argument.id & 0xf0000000u))
                result.diagnostics.push_back(implicitWindow.windowType
                    ? Error("10004", where, "指定窗口组件名称“”未找到。")
                    : Error("10009", where, "未找到对应的窗口。"));
            else
                result.diagnostics.push_back(Warning("D1001", where,
                                           "未解析引用 " + std::to_string(argument.id)));
        }
    }
    const auto firstChildDiagnostic = result.diagnostics.size();
    // 下标操作数先解析；内层失败时，外层没有可供转换的值。
    const bool bindsEvent = !argument.receiver.empty() &&
        IsMemberEventBinding(findLibraryCommand, argument.library, argument.command, argument.args);
    for (const auto& child : argument.args)
        CheckArgument(child, scope, resource, model, modules, loadedModules, where, true, result, findLibraryCommand, implicitWindow, compileInput, dllRecords, bindsEvent ? nullptr : callbackDiagnostics, checkValues, false, handlerId, statementOffset);
    if (argument.kind == Kind::Index && argument.args.size() == 1 &&
        std::ranges::none_of(std::span(result.diagnostics).subspan(firstChildDiagnostic),
            [](const Diagnostic& diag) { return diag.severity == Severity::Error; })) {
        const auto& index = argument.args.front();
        if (jsonIndexContext) {
            // 前置静态类型为 JSON（非数组）：允许文本型键名与非零正/负整数下标，拒绝数组与 0 下标。
            if ((index.token == eobjparse::program::TokenByte(eobjparse::program::Token::IntegerArrayIndex) &&
                 index.id == 0u) ||
                (index.kind == Kind::Number &&
                 index.token != eobjparse::program::TokenByte(eobjparse::program::Token::IntegerArrayIndex) &&
                 index.number == 0.0)) {
                result.diagnostics.push_back(Error("10037", where, "JSON 数组下标不能为 0（正数从 1 起，负数从 -1 起）。"));
            }
        } else {
            if (index.token == eobjparse::program::TokenByte(eobjparse::program::Token::IntegerArrayIndex) &&
                std::bit_cast<i32>(index.id - 1u) < 0)
                result.diagnostics.push_back(Error("10037", where, "数组成员引用下标必须大于或等于 1。"));
            else if (index.kind == Kind::Number &&
                     index.token != eobjparse::program::TokenByte(eobjparse::program::Token::IntegerArrayIndex) &&
                     index.number < 1.0)
                result.diagnostics.push_back(Error("10037", where, "数组成员引用下标必须大于或等于 1。"));
        }
        u32 type = 0;
        bool array = false;
        if (index.kind == Kind::Text) {
            type = program::TypeId(program::BuiltinType::Text);
        } else if (index.kind == Kind::Boolean) {
            type = kBoolType;
        } else if (index.kind == Kind::DateTime) {
            type = program::TypeId(program::BuiltinType::DateTime);
        } else if (index.kind == Kind::ByteSet) {
            type = program::TypeId(program::BuiltinType::Bin);
        } else if (index.kind == Kind::Constant && resource &&
                   index.token == eobjparse::program::TokenByte(eobjparse::program::Token::ProjectConstant)) {
            if (const auto it = std::ranges::find(resource->constants, index.id,
                                                  &eobjparse::sections::ResourceConstant::id);
                it != resource->constants.end() && !it->rawValue.empty()) {
                const auto tag = static_cast<Token>(it->rawValue[0]);
                if (tag == Token::TextLiteral)
                    type = program::TypeId(program::BuiltinType::Text);
                else if (tag == Token::BooleanLiteral)
                    type = kBoolType;
                else if (tag == Token::DateTimeLiteral)
                    type = program::TypeId(program::BuiltinType::DateTime);
            }
        } else if (index.kind == Kind::Variable &&
                   std::ranges::all_of(index.accessors, [](const Argument& part) { return part.kind == Kind::Index; })) {
            const auto* symbol = scope.FindById(index.id);
            if (symbol && (symbol->array || index.accessors.empty())) {
                type = symbol->type;
                array = symbol->array && index.accessors.empty();
            } else if (symbol && !symbol->array && symbol->type == edk::abi::kJsonDataType) {
                type = kAllType;
            }
        } else if (index.kind == Kind::Call && index.accessors.empty()) {
            if (index.library == 0xFFFEu) {
                if (const auto* handler = model.FindHandler(index.command))
                    type = handler->resultType;
            } else if (findLibraryCommand) {
                if (const auto info = findLibraryCommand(index.library, index.command)) {
                    constexpr u16 returnsArray = 1u << 6;
                    type = info->returnType;
                    if (type && (type & 0xC0000000u) == 0 && (type >> 16) == 0)
                        type |= (static_cast<u32>(index.library) + 1u) << 16;
                    array = (info->state & returnsArray) != 0;
                    if (type == kAllType && index.library == 0 &&
                        info->reserved == static_cast<u16>(command::ReservedCode::Add) &&
                        !index.args.empty() &&
                        std::ranges::all_of(index.args, [](const Argument& operand) {
                            return operand.kind == Kind::Text;
                        }))
                        type = program::TypeId(program::BuiltinType::Text);
                }
            }
        }
        if (array) {
            result.diagnostics.push_back(Error("10033", where, "不能使用数组数据来提供数组下标值。"));
        } else if (type) {
            if (jsonIndexContext) {
                const bool allowedForJson =
                    type == program::TypeId(program::BuiltinType::Text) ||
                    type == kAllType ||
                    type == edk::abi::kJsonDataType ||
                    IsAssignmentNumber(type);
                if (!allowedForJson) {
                    result.diagnostics.push_back(Error("10032", where, "JSON 下标必须使用文本型键名或数值型索引。"));
                }
            } else if (auto conversion = CheckScalarConversion(type, program::TypeId(program::BuiltinType::Int), where)) {
                result.diagnostics.push_back(std::move(*conversion));
                result.diagnostics.push_back(Error("10032", where, "必须使用数值型数据类型来提供数组下标值。"));
            }
        }
    }
    // 链上的成员/下标、调用参数、调用接收者都是被读的表达式（只有顶层赋值的左值不读）。
    for (std::size_t idx = 0; idx < argument.accessors.size(); ++idx)
        CheckArgument(argument.accessors[idx], scope, resource, model, modules, loadedModules, where, true, result, findLibraryCommand, implicitWindow, compileInput, dllRecords, callbackDiagnostics, checkValues, accessorIsJson[idx], handlerId, statementOffset);
    for (const auto& child : argument.receiver)
        CheckArgument(child, scope, resource, model, modules, loadedModules, where, true, result, findLibraryCommand, implicitWindow, compileInput, dllRecords, callbackDiagnostics, checkValues, false, handlerId, statementOffset);
}

void CheckArguments(const std::vector<Argument>& arguments, const Scope& scope,
                    const eobjparse::sections::ProgramResource* resource, const ProgramModel& model,
                    const eobjparse::sections::ModuleRecords* modules,
                    const project::ModuleLoadResult* loadedModules, const std::string& where,
                    CheckResult& result, const LibraryCommandLookup& findLibraryCommand,
                    const ImplicitWindowContext& implicitWindow, const projection::Input* compileInput,
                    std::size_t readFrom, const DllRecordParameters& dllRecords,
                    std::vector<PendingCallbackDiagnostic>* callbackDiagnostics, bool checkValues,
                    u32 handlerId, u32 statementOffset) {
    for (std::size_t index = 0; index < arguments.size(); ++index)
        CheckArgument(arguments[index], scope, resource, model, modules, loadedModules, where,
                      index >= readFrom, result, findLibraryCommand, implicitWindow, compileInput, dllRecords, callbackDiagnostics, checkValues, false, handlerId, statementOffset);
}

}  // namespace easyc::semantics::detail
