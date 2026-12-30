#include "easyc/program/calls.hpp"
#include "easyc/semantics/preprocess.hpp"
#include <algorithm>
#include <bit>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include "easyc/semantics/checker.hpp"

#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

#include "easyc/command/builtin.hpp"
#include "easyc/command/preprocess.hpp"
#include "easyc/project/target_availability.hpp"
#include "easyc/project/core_identity.hpp"
#include "edk/abi.hpp"
#include "edk/attributes.hpp"
#include "edk/ids.hpp"
#include "edk/runtime_identity.hpp"
#include "easyc/program/decode.hpp"
#include "easyc/program/declarations.hpp"
#include "eobjparse/sections/program.hpp"
#include "eobjparse/universal_controls.hpp"
#include "easyc/program/statement.hpp"
#include "easyc/program/types.hpp"
#include "easyc/project/reachability.hpp"
#include "easyc/project/events.hpp"
#include "easyc/semantics/symbols.hpp"
#include "easyc/util/reader.hpp"

namespace easyc::semantics {

namespace {

using easyc::program::Argument;
using easyc::program::Handler;
using easyc::program::ProgramModel;
using easyc::program::Statement;
using eobjparse::program::Token;

constexpr u32 kBoolType = easyc::program::TypeId(easyc::program::BuiltinType::Bool);
constexpr u32 kAllType = easyc::program::TypeId(easyc::program::BuiltinType::All);

Diagnostic At(std::string code, std::string where, std::string message, Severity severity) {
    return {severity, std::move(code), std::move(where) + "：" + std::move(message)};
}

Diagnostic Error(std::string code, std::string where, std::string message) {
    return At(std::move(code), std::move(where), std::move(message), Severity::Error);
}

Diagnostic Warning(std::string code, std::string where, std::string message) {
    return At(std::move(code), std::move(where), std::move(message), Severity::Warning);
}

std::string Quote(const std::string& text) { return "\"" + text + "\""; }

std::string HexId(u32 value) {
    char buffer[16] = {};
    std::snprintf(buffer, sizeof(buffer), "0x%08X", value);
    return buffer;
}

// 类型是否可识别：内置 / 工程内自定义类型或程序集 / 库类型占位。
bool IsKnownType(const ProgramModel& model, const eobjparse::sections::ModuleRecords* modules,
                 const project::ModuleLoadResult* loaded, u32 type) {
    if (easyc::program::IsBuiltinType(type))
        return true;
    for (const auto& dataType : model.dataTypes)
        if (dataType.id == type)
            return true;
    for (const auto& assembly : model.assemblies)
        if (assembly.id == type)
            return true;
    // 库类型 id（高 16 位库槽位、低 16 位序号）没 .fne 就放行：原版自己都不查，
    // 0x00001500 这种记录桌面版照样编译成功。
    if ((type & 0xF0000000u) == 0)
        return true;
    // 模块类型在 .ec 里，工程只记 id 区间。
    if (modules && eobjparse::sections::ModuleCoversId(*modules, type))
        return true;
    if (loaded)
        for (const auto& module : loaded->modules) {
            if (!module.loaded)
                continue;
            for (const auto& dataType : module.model.dataTypes)
                if (dataType.id == type)
                    return true;
            for (const auto& assembly : module.model.assemblies)
                if (assembly.id == type)
                    return true;
        }
    return false;
}

// 匿名声明用 id 代替空名字。
template <typename Named>
std::string VariableLabel(const Named& item) {
    return item.name.empty() ? HexId(item.id) : Quote(item.name);
}

Diagnostic StatementWarning(std::string code, const std::string& where, std::string message,
                            u32 handlerId, u32 statementOffset) {
    Diagnostic warning = Warning(std::move(code), where, std::move(message));
    warning.targetKind = DiagnosticTargetKind::Statement;
    warning.handlerId = handlerId;
    warning.statementOffset = statementOffset;
    return warning;
}

// 库命令返回的库内类型序号补上 1 基库槽位。
u32 QualifiedLibraryType(u32 type, u16 library, u32 systemMask = 0xC0000000u) {
    if (type && !(type & systemMask) && (type >> 16) == 0)
        type |= (static_cast<u32>(library) + 1u) << 16;
    return type;
}

void AddGlobal(Scope& global, Symbol symbol, std::vector<Diagnostic>& diagnostics,
               const std::string& where) {
    if (symbol.id == 0)
        return;  // 记录缺 id，没有可解析的引用形式
    const std::string label = VariableLabel(symbol);
    if (!global.Add(std::move(symbol), /*allowDuplicateName=*/true))
        diagnostics.push_back(Error("D1002", where, "重复定义：" + label));
}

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

bool IsExportableBasicType(u32 type, bool allowBin) {
    using program::BuiltinType;
    using program::TypeId;
    switch (type) {
    case TypeId(BuiltinType::Byte):
    case TypeId(BuiltinType::Short):
    case TypeId(BuiltinType::Int):
    case TypeId(BuiltinType::Int64):
    case TypeId(BuiltinType::Float):
    case TypeId(BuiltinType::Double):
    case TypeId(BuiltinType::UInt16):
    case TypeId(BuiltinType::UInt32):
    case TypeId(BuiltinType::UInt64):
    case TypeId(BuiltinType::PlatformInt):
    case TypeId(BuiltinType::PlatformUInt):
    case TypeId(BuiltinType::Bool):
    case TypeId(BuiltinType::DateTime):
    case TypeId(BuiltinType::Text):
    case TypeId(BuiltinType::SubPtr):
        return true;
    case TypeId(BuiltinType::Bin):
        return allowBin;
    default:
        return false;
    }
}

// 750 `_JSON对象` / 751 `_JSON数组` 字面量的值只能是基础类型或 JSON。
// 语义检查（按作用域查变量）和必填参数收集（按全局变量索引）共用。
struct JsonValueType {
    u32 type = 0;
    bool array = false;
    bool windowUnit = false;
};
using JsonVariableLookup = std::function<std::optional<std::pair<u32, bool>>(u32 id)>;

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

using DllRecordParameters = std::unordered_map<u32, std::vector<u32>>;

DllRecordParameters CheckDllDeclarations(const ProgramModel& model,
                                         const LibraryTypeStateLookup& findLibraryTypeState,
                                         CheckResult& result) {
    DllRecordParameters blockedRecords;
    std::unordered_map<u32, bool> windowTypes;
    const auto isWindowOrMenuType = [&](u32 type) {
        if (type == 0x00010001u || type == 0x00010003u)
            return true;
        const auto slot = type >> 16;
        const auto ordinal = static_cast<u16>(type);
        if (!slot || slot > model.libraries.size() || !ordinal)
            return false;
        if ((ordinal == 1u || ordinal == 3u) &&
            edk::runtime::same_id(model.libraries[slot - 1].guid, edk::abi::kWin32LibraryGuid))
            return true;
        if (!findLibraryTypeState)
            return false;
        const auto [entry, inserted] = windowTypes.try_emplace(type, false);
        if (inserted) {
            constexpr u32 windowUnitFlag = 0x40;
            entry->second = (findLibraryTypeState(static_cast<u16>(slot - 1), ordinal).value_or(0) &
                             windowUnitFlag) != 0;
        }
        return entry->second;
    };
    const auto hasWindowMember = [&](auto&& visit, u32 type, std::set<u32>& visiting) -> bool {
        const auto record = std::ranges::find(model.dataTypes, type, &program::DataType::id);
        if (record == model.dataTypes.end() || !visiting.insert(type).second)
            return false;
        const auto fields = program::ReadDeclarations(record->membersRaw, record->memberCount, "记录成员");
        if (fields)
            for (const auto& field : *fields) {
                const u32 member = ReadU32At(field.body, 0);
                if (isWindowOrMenuType(member) || visit(visit, member, visiting)) {
                    visiting.erase(type);
                    return true;
                }
            }
        visiting.erase(type);
        return false;
    };
    for (const auto& dll : model.dllCommands) {
        const std::string where = "DLL 命令 " + Quote(std::string(dll.name.c_str()));
        if (dll.returnType != 0 && !IsExportableBasicType(dll.returnType, /*allowBin=*/false))
            result.diagnostics.push_back(Error("10016", where,
                "Dll命令的返回值不能设定为非系统基本数据类型或字节集型。"));
        const auto params = program::ReadDeclarations(dll.parametersRaw, dll.parameterCount, "DLL 参数");
        if (!params)
            continue;
        for (std::size_t index = 0; index < params->size(); ++index) {
            const u32 type = ReadU32At((*params)[index].body, 0);
            if (isWindowOrMenuType(type)) {
                result.diagnostics.push_back(Error("10057", where + " › 参数 " + std::to_string(index + 1),
                    "DLL命令参数的数据类型不能为窗口、窗口组件、菜单。"));
                continue;
            }
            std::set<u32> visiting;
            if (hasWindowMember(hasWindowMember, type, visiting)) {
                auto& types = blockedRecords[dll.id];
                types.resize(dll.parameterCount);
                types[index] = type;
            }
        }
    }
    return blockedRecords;
}

bool IsAssignmentNumber(u32 type);
u32 AssignmentNumberType(double value);
std::optional<Diagnostic> CheckScalarConversion(u32 source, u32 destination, const std::string& where);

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

struct ImplicitWindowContext {
    u32 windowType = 0;
    u32 formId = 0;
    u32 rootUnitId = 0;
    std::string formName;

    // 窗口类型是库类型时返回 {1 基库槽位, 库内序号}，否则 {0, 0}。
    [[nodiscard]] std::pair<u32, u16> LibraryOwner() const {
        const u32 library = (windowType & ~0x20000000u) >> 16;
        const auto owner = static_cast<u16>(windowType);
        if ((windowType & 0xC0000000u) != 0u || !library || !owner)
            return {0, 0};
        return {library, owner};
    }
    [[nodiscard]] std::string DisplayName() const { return formName.empty() ? "当前窗口" : formName; }
};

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

void CheckCallOperands(const ProgramModel& model, u16 library, u32 id, std::optional<u16> sdkReserved,
                       std::span<const Argument> args,
                       const std::string& where, CheckResult& result,
                       const LibraryCommandLookup& findLibraryCommand, const Scope& scope,
                       const Argument* receiver, const ImplicitWindowContext& implicitWindow,
                       const DllRecordParameters& dllRecords,
                       const eobjparse::sections::ModuleRecords* modules,
                       u32 handlerId = 0, u32 statementOffset = 0) {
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
            if (records != dllRecords.end() && records->second[index] != 0 &&
                args[index].accessors.empty() && TypeOf(args[index], scope, model) == records->second[index]) {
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

// 数值可在同一常数集中提升宽度，其他字面量必须属于同一类型。
enum class LiteralFamily { Unknown, Numeric, Logical, Text, Date };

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

enum class ExportSignatureKind {
    Callback,
    DllExport,
    AndroidLibrary,
};

std::string ExportSignaturePrefix(const ProgramModel& model, const program::Handler& handler,
                                  ExportSignatureKind kind) {
    const auto name = std::string(handler.name.c_str());
    const auto display = name.empty() ? std::string("未命名子程序") : name;
    if (kind == ExportSignatureKind::Callback)
        return "被取地址的子程序“" + display + "”";
    const auto* owner = model.FindAssembly(handler.assembly);
    if (owner && owner->IsClass() && !owner->name.empty())
        return "动态链接库导出的公开类方法“" + owner->name + "." + display + "”";
    return "动态链接库导出的公开子程序“" + display + "”";
}

// 尽可能收集单函数上的全部导出/回调签名错误，不在第一条错误处提前中断。
std::vector<Diagnostic> CollectExportSignatureDiagnostics(const ProgramModel& model,
                                                          const program::Handler& handler,
                                                          ExportSignatureKind kind,
                                                          const std::string& where) {
    std::vector<Diagnostic> diagnostics;
    const auto prefix = ExportSignaturePrefix(model, handler, kind);
    auto pushSub = [&](std::string code, std::string msg) {
        auto d = Error(std::move(code), where, std::move(msg));
        d.targetKind = DiagnosticTargetKind::Subroutine;
        d.handlerId = handler.id;
        d.ownerId = handler.assembly;
        diagnostics.push_back(std::move(d));
    };
    auto pushParam = [&](std::string code, std::string msg, std::size_t index, u32 paramId) {
        auto d = Error(std::move(code), where, std::move(msg));
        d.targetKind = DiagnosticTargetKind::Parameter;
        d.handlerId = handler.id;
        d.ownerId = handler.assembly;
        d.itemId = paramId;
        d.itemIndex = static_cast<i32>(index);
        diagnostics.push_back(std::move(d));
    };
    if (kind == ExportSignatureKind::AndroidLibrary) {
        // Java receives value snapshots. Reference and optional parameters have
        // no equivalent in this ABI. Record layouts are verified during lowering.
        const auto supported = [&](u32 t) {
            using enum program::BuiltinType;
            for (auto scalar : {Byte, Short, Int, Int64, Float, Double, Bool, Text, Bin})
                if (t == program::TypeId(scalar)) return true;
            const auto record = std::ranges::find(model.dataTypes, t, &program::DataType::id);
            return record != model.dataTypes.end() && (record->flags & 1);
        };
        if (handler.resultType && !supported(handler.resultType))
            pushSub("10062", "AAR 导出需要可映射的返回类型或公开的自定义数据类型。");
        for (std::size_t i = 0; i < handler.argumentVariables.size(); ++i) {
            const auto& p = handler.argumentVariables[i];
            const std::string arg = "AAR 导出参数 " + std::to_string(i + 1);
            if (p.flags & 4) pushParam("10061", arg + " 不能具有可空标志。", i, p.id);
            if (p.flags & 2) pushParam("10063", arg + " 不能具有参考标志。", i, p.id);
            if (p.dimensions > 1) pushParam("10060", arg + " 仅支持一维数组。", i, p.id);
            if (p.type && !supported(p.type)) pushParam("10063", arg + " 的类型无法映射到 Java。", i, p.id);
        }
        return diagnostics;
    }
    if (handler.resultType && !IsExportableBasicType(handler.resultType, /*allowBin=*/true))
        pushSub("10062", prefix + "不能返回非基本数据类型数据。");
    using program::BuiltinType;
    using program::TypeId;
    for (std::size_t index = 0; index < handler.argumentVariables.size(); ++index) {
        const auto& parameter = handler.argumentVariables[index];
        const auto argument = prefix + "的参数 " + std::to_string(index + 1) + " ";
        constexpr u16 arrayFlag = 8, optionalFlag = 4, referenceFlag = 2;
        if (parameter.flags & arrayFlag)
            pushParam("10060", argument + "不能为数组。", index, parameter.id);
        if (parameter.flags & optionalFlag)
            pushParam("10061", argument + "不能具有“可空”标志。", index, parameter.id);
        const auto* owner = index == 0 ? model.FindAssembly(handler.assembly) : nullptr;
        const bool implicitClassOwner = owner && owner->IsClass() && parameter.type == owner->id;
        const u32 type = parameter.type ? parameter.type : TypeId(BuiltinType::Int);
        if (!IsExportableBasicType(type, /*allowBin=*/false) && !implicitClassOwner)
            pushParam("10063",
                      argument + "必须是基本数据类型（含无符号整数、平台整数），且不能为字节集。",
                      index, parameter.id);
        if (type == TypeId(BuiltinType::Text) && (parameter.flags & referenceFlag))
            pushParam("10111", argument + "由于是文本型因而不能具有“参考”标志。", index, parameter.id);
    }
    return diagnostics;
}

std::vector<Diagnostic> CheckCallbackSignature(const ProgramModel& model, u32 id,
                                               const std::string& where) {
    const auto* handler = model.FindHandler(id);
    if (!handler)
        return {};
    return CollectExportSignatureDiagnostics(model, *handler, ExportSignatureKind::Callback, where);
}

struct PendingCallbackDiagnostic {
    u32 target;
    Diagnostic diagnostic;
};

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

bool IsAssignmentNumber(u32 type);
u32 AssignmentNumberType(double value);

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

struct IntegerTypeInfo {
    unsigned bits = 0;
    bool isUnsigned = false;
};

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
                                                  CheckResult& result, u32 handlerId = 0,
                                                  u32 statementOffset = 0) {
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

// 检查一个表达式里的变量引用是否可解析；read = false 表示只写不读（赋值左值），不校验类型。
void CheckArgument(const Argument& argument, const Scope& scope,
                   const eobjparse::sections::ProgramResource* resource, const ProgramModel& model,
                   const eobjparse::sections::ModuleRecords* modules,
                   const project::ModuleLoadResult* loadedModules, const std::string& where,
                   bool read, CheckResult& result, const LibraryCommandLookup& findLibraryCommand,
                   const ImplicitWindowContext& implicitWindow, const projection::Input* compileInput,
                   const DllRecordParameters& dllRecords,
                   std::vector<PendingCallbackDiagnostic>* callbackDiagnostics, bool checkValues,
                   bool jsonIndexContext = false, u32 handlerId = 0, u32 statementOffset = 0) {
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
                    u32 handlerId = 0, u32 statementOffset = 0) {
    for (std::size_t index = 0; index < arguments.size(); ++index)
        CheckArgument(arguments[index], scope, resource, model, modules, loadedModules, where,
                      index >= readFrom, result, findLibraryCommand, implicitWindow, compileInput, dllRecords, callbackDiagnostics, checkValues, false, handlerId, statementOffset);
}

// sub_4D6D89 normalizes punctuation before examining the previous token at ']'.
std::optional<std::string> NormalizeStatementText(std::string_view source) {
    std::string normalized;
    int quote_mode = 0; // 0=未引号, 1=ASCII "...", 2=中文 “...”, 3=全角 ＂...＂
    while (!source.empty() && source.front() != '\0') {
        const auto first = static_cast<unsigned char>(source[0]);
        char current = source.front();
        std::size_t width = 1;
        if (quote_mode == 0) {
            if (current == '"') {
                quote_mode = 1;
            } else if (source.starts_with("“")) {
                current = '"';
                width = 3;
                quote_mode = 2;
            } else if (source.starts_with("”")) {
                current = '"';
                width = 3;
                quote_mode = 2;
            } else if (source.starts_with("＂")) {
                current = '"';
                width = 3;
                quote_mode = 3;
            } else if (source.starts_with("　")) {
                current = ' ';
                width = 3;
            } else if (source.starts_with("‘") || source.starts_with("’")) {
                break;
            } else if (first == 0xEF && source.size() >= 3) {
                const auto second = static_cast<unsigned char>(source[1]);
                const auto third = static_cast<unsigned char>(source[2]);
                if ((second == 0xBC && third >= 0x81 && third <= 0xBF) ||
                    (second == 0xBD && third >= 0x80 && third <= 0x9E)) {
                    current = static_cast<char>(third - (second == 0xBC ? 0x60 : 0x20));
                    width = 3;
                }
            }
            if (quote_mode == 0 && current == '\'')
                break;
            if (quote_mode == 0 && current >= 'A' && current <= 'Z')
                current += 'a' - 'A';
            normalized.push_back(current);
            source.remove_prefix(width);
        } else {
            if (quote_mode == 1 && current == '"') {
                quote_mode = 0;
                normalized.push_back('"');
                source.remove_prefix(1);
            } else if (quote_mode == 2 && source.starts_with("”")) {
                quote_mode = 0;
                normalized.push_back('"');
                source.remove_prefix(3);
            } else if (quote_mode == 3 && source.starts_with("＂")) {
                quote_mode = 0;
                normalized.push_back('"');
                source.remove_prefix(3);
            } else {
                // 引号内原样保留非匹配定界符（例如 ASCII "..." 中包含中文 “ 或 ”）
                normalized.push_back(current);
                source.remove_prefix(1);
            }
        }
    }
    // An unterminated string is rejected by the original normalization pass (error 5).
    if (quote_mode != 0)
        return std::nullopt;
    return normalized;
}

enum class StatementTextError {
    None,
    UnclosedText = 5,
    MisplacedMinus,
    MisplacedLeftParen = 7,
    MisplacedRightParen,
    UnmatchedParen,
    UnclosedIndex,
    MisplacedComma,
    UnclosedBracketLiteral,
    InvalidExpression = 14,
    MisplacedOpening = 15,
    MisplacedClosing,
    UnclosedParenthesis,
    UnmatchedIndex,
    MisplacedMemberDot,
    InvalidAssignment = 20,
    InvalidRightOperand = 23,
    MissingRightOperand,
    StatementIsValue = 25,
    InvalidDate = 26,
    InvalidGrouping = 29,
    InvalidIndexExpression = 31,
    InvalidMemberExpression = 33,
    TooManyLibraryArguments = 39,
    FractionalIndex = 32,
    UnclosedConstantSet = 40,
    InvalidConstantSet = 42,
    NonPositiveIndex = 43,
    MissingSetElement = 50,
    MixedSetFamily = 51,
    MixedArrayType = 10039,
};

StatementTextError CheckLiteralIndex(std::string_view value) {
    const auto trim = [](std::string_view text) {
        const auto first = text.find_first_not_of(" \t\r\n");
        return first == std::string_view::npos ? std::string_view{} :
            text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
    };
    value = trim(value);
    while (value.size() >= 2 && value.front() == '(' && value.back() == ')')
        value = trim(value.substr(1, value.size() - 2));
    const bool negative = value.starts_with('-');
    if (negative)
        value = trim(value.substr(1));
    if (value.empty() || (value.front() != '.' && (value.front() < '0' || value.front() > '9')))
        return StatementTextError::None;
    double number = 0;
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), number);
    if (parsed.ptr != value.data() + value.size() || parsed.ec == std::errc::invalid_argument)
        return StatementTextError::None;
    if (parsed.ec == std::errc::result_out_of_range)
        number = std::strtod(std::string(value).c_str(), nullptr);
    if (negative)
        number = -number;
    if (number < -2147483648.0 || number > 2147483647.0 || std::trunc(number) != number)
        return StatementTextError::FractionalIndex;
    return number <= 0 ? StatementTextError::NonPositiveIndex : StatementTextError::None;
}

bool IsValidDateLiteral(std::string_view text) {
    constexpr std::string_view units[] = {"年", "月", "日", "时", "分", "秒"};
    int parts[6]{};
    for (std::size_t index = 0; index < std::size(parts); ++index) {
        for (int digit = 0; digit < (index == 0 ? 4 : 2) && !text.empty() &&
             text.front() >= '0' && text.front() <= '9'; ++digit) {
            parts[index] = parts[index] * 10 + (text.front() - '0');
            text.remove_prefix(1);
        }
        if (index < 5 && !text.empty() &&
            (std::string_view("/-:.").contains(text.front()) || (index == 2 && text.front() == ' ')))
            text.remove_prefix(1);
        else if (index < 5 && text.starts_with(units[index]))
            text.remove_prefix(units[index].size());
    }
    using namespace std::chrono;
    return (text.empty() || text.starts_with(units[5])) && parts[0] >= 100 && parts[0] <= 9999 &&
        (year{parts[0]} / parts[1] / parts[2]).ok() &&
        parts[3] <= 23 && parts[4] <= 59 && parts[5] <= 59;
}

StatementTextError CheckStatementText(std::string_view rawText, bool assignmentAllowed,
                                      const Scope& scope, const ProgramModel& model,
                                      const eobjparse::sections::ProgramResource* resource, text::Charset charset,
                                      std::string& unresolvedName, unsigned& unresolvedCode,
                                      const LibraryNameLookup& findLibraryName,
                                      const LibraryCommandLookup& findLibraryCommand,
                                      std::string& emptyArgumentMessage) {
    enum class Previous {
        Start, OpenParen, OpenIndex, OpenSet, Separator, Operator, MemberDot,
        Identifier, Number, RightParen, RightIndex, ResourceName, OtherValue,
    };
    const auto normalized = NormalizeStatementText(rawText);
    if (!normalized)
        return StatementTextError::UnclosedText;
    const std::string_view source = *normalized;
    Previous previous = Previous::Start;
    bool unaryMinus = false;
    std::string delimiters;
    std::vector<bool> callParentheses;
    struct CallArguments {
        std::optional<LibraryCommandId> command;
        std::size_t argumentStart;
        std::vector<bool> emptyArguments;
    };
    std::vector<CallArguments> calls;
    std::optional<LibraryCommandId> nextCommand;
    bool groupedValue = false;
    bool voidCall = false;
    std::vector<std::size_t> indexStarts;
    auto operandError = StatementTextError::None;
    bool standaloneValue = assignmentAllowed;
    bool sawValue = false;
    auto setFamily = LiteralFamily::Unknown;
    bool hasUnresolvedSetElement = false;
    bool mixedSetType = false;
    bool mixedArrayType = false;
    const auto addSetElement = [&](LiteralFamily family) {
        if (!hasUnresolvedSetElement && setFamily != LiteralFamily::Unknown && setFamily != family) {
            if ((setFamily == LiteralFamily::Logical) != (family == LiteralFamily::Logical)) {
                if (operandError == StatementTextError::None)
                    operandError = StatementTextError::MixedSetFamily;
            } else {
                mixedSetType = true;
            }
        }
        setFamily = family;
    };
    const auto digit = [](unsigned char ch) { return ch >= '0' && ch <= '9'; };
    const auto name = [](unsigned char ch) {
        return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch == '_' || ch >= 0x80;
    };
    const auto sameName = [](std::string_view lhs, std::string_view rhs) {
        const auto fold = [](unsigned char ch) {
            return ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch;
        };
        return std::ranges::equal(lhs, rhs, {}, fold, fold);
    };
    const auto unresolved = [&](unsigned code, std::string_view token) {
        if (unresolvedCode == 0) {
            unresolvedCode = code;
            unresolvedName = token;
        }
    };
    u32 memberBase = 0;
    for (std::size_t at = 0; at < source.size();) {
        const char ch = source[at++];
        if (static_cast<unsigned char>(ch) <= ' ')
            continue;
        const bool expectOperand = previous == Previous::Start || previous == Previous::OpenParen ||
            previous == Previous::OpenIndex || previous == Previous::OpenSet ||
            previous == Previous::Separator || previous == Previous::Operator ||
            previous == Previous::MemberDot;
        const bool inSet = !delimiters.empty() && delimiters.back() == '{';
        const bool negated = unaryMinus;
        unaryMinus = false;
        if (ch == ']') {
            standaloneValue = false;
            // The operand scanner handles this position separately (error 14).
            // A closing bracket within a constant set instead takes error 42.
            if (inSet && !expectOperand)
                return StatementTextError::InvalidConstantSet;
            if (expectOperand)
                return StatementTextError::InvalidExpression;
            if (previous != Previous::Identifier && previous != Previous::RightParen &&
                previous != Previous::Number && previous != Previous::RightIndex)
                return StatementTextError::MisplacedClosing;
            if (delimiters.find('[') == std::string::npos)
                return StatementTextError::UnmatchedIndex;
            if (delimiters.back() != '[')
                return StatementTextError::UnclosedParenthesis;
            const auto start = indexStarts.back();
            indexStarts.pop_back();
            if (operandError == StatementTextError::None) {
                const auto index = source.substr(start, at - 1 - start);
                if (!unresolvedCode && index.find_first_not_of("() \t") == index.npos)
                    operandError = StatementTextError::InvalidIndexExpression;
                else
                    operandError = CheckLiteralIndex(index);
            }
            delimiters.pop_back();
            previous = Previous::RightIndex;
        } else if (expectOperand && (ch == '"' || ch == '[')) {
            // An opening '[' in operand position starts a date or subprogram literal.
            if (negated)
                return StatementTextError::MisplacedMinus;
            const auto end = source.find(ch == '"' ? '"' : ']', at);
            if (end == std::string::npos)
                return StatementTextError::UnclosedBracketLiteral;
            if (ch == '[' && operandError == StatementTextError::None &&
                !IsValidDateLiteral(source.substr(at, end - at)))
                operandError = StatementTextError::InvalidDate;
            if (inSet)
                addSetElement(ch == '[' ? LiteralFamily::Date : LiteralFamily::Text);
            sawValue = true;
            at = end + 1;
            previous = Previous::OtherValue;
        } else if (ch == '(' || ch == '[' || ch == '{') {
            if (inSet && ch != '{')
                return StatementTextError::InvalidConstantSet;
            if (ch == '{' && !expectOperand)
                return StatementTextError::None;
            if (ch == '{' && inSet && !hasUnresolvedSetElement &&
                operandError == StatementTextError::None)
                operandError = StatementTextError::InvalidConstantSet;
            if (ch == '[' || (ch == '(' && (!expectOperand || negated)))
                standaloneValue = false;
            if (ch == '(' && (previous == Previous::MemberDot ||
                              (!expectOperand && previous != Previous::Identifier)))
                return StatementTextError::MisplacedLeftParen;
            if (ch == '[' && previous != Previous::Identifier && previous != Previous::RightIndex)
                return StatementTextError::MisplacedOpening;
            delimiters.push_back(ch);
            if (ch == '(') {
                callParentheses.push_back(!expectOperand);
                if (!expectOperand) {
                    calls.push_back({nextCommand, at, {}});
                    nextCommand.reset();
                }
            }
            if (ch == '{') {
                sawValue = true;
                setFamily = LiteralFamily::Unknown;
                hasUnresolvedSetElement = false;
                mixedSetType = false;
            }
            if (ch == '[')
                indexStarts.push_back(at);
            previous = ch == '(' ? Previous::OpenParen : ch == '[' ? Previous::OpenIndex : Previous::OpenSet;
        } else if (ch == ')') {
            if (inSet)
                return StatementTextError::InvalidConstantSet;
            if (negated)
                return StatementTextError::MisplacedMinus;
            // sub_4D6D89 checks token position before either delimiter stack.
            if (expectOperand && previous != Previous::OpenParen && previous != Previous::Separator)
                return StatementTextError::MisplacedRightParen;
            if (delimiters.find('(') == std::string::npos)
                return StatementTextError::UnmatchedParen;
            if (delimiters.back() != '(')
                return StatementTextError::UnclosedIndex;
            delimiters.pop_back();
            groupedValue = !callParentheses.back();
            voidCall = false;
            memberBase = 0;
            if (callParentheses.back()) {
                auto call = std::move(calls.back());
                calls.pop_back();
                if (call.command && findLibraryCommand && operandError == StatementTextError::None) {
                    const auto [library, command] = *call.command;
                    const auto info = findLibraryCommand(library, command);
                    if (info) {
                        memberBase = info->returnType;
                        voidCall = memberBase == 0;
                    }
                    if (!call.emptyArguments.empty() || previous != Previous::OpenParen)
                        call.emptyArguments.push_back(source.substr(call.argumentStart, at - 1 - call.argumentStart)
                            .find_first_not_of("() \t") == std::string_view::npos);
                    if (info && info->argumentCount >= 0 && !unresolvedCode && emptyArgumentMessage.empty()) {
                        const auto count = static_cast<std::size_t>(info->argumentCount);
                        if (!(info->state & 0x20) && call.emptyArguments.size() > count) {
                            operandError = StatementTextError::TooManyLibraryArguments;
                        } else if (count && count == info->arguments.size() && !info->name.empty()) {
                            for (auto i = std::max(count, call.emptyArguments.size()); i-- > 0;) {
                                const auto& parameter = info->arguments[std::min(i, count - 1)];
                                if ((i >= call.emptyArguments.size() || call.emptyArguments[i]) &&
                                    !(parameter.flags & (1u << 1))) {
                                    const auto label = parameter.name.empty() ? std::to_string(i + 1) :
                                        "“" + parameter.name + "”";
                                    emptyArgumentMessage = "“" + info->name + "”库命令的参数" + label +
                                        "不能接受空数据。";
                                    break;
                                }
                            }
                        }
                    }
                }
            }
            callParentheses.pop_back();
            previous = Previous::RightParen;
        } else if (ch == '}') {
            if (!inSet)
                return StatementTextError::None;
            if (!hasUnresolvedSetElement && previous == Previous::Separator &&
                operandError == StatementTextError::None)
                operandError = StatementTextError::MissingSetElement;
            mixedArrayType |= mixedSetType && !hasUnresolvedSetElement;
            delimiters.pop_back();
            previous = Previous::OtherValue;
        } else if (ch == ',') {
            if (!inSet)
                standaloneValue = false;
            if (negated)
                return StatementTextError::MisplacedMinus;
            if (expectOperand && previous != Previous::OpenParen && previous != Previous::Separator)
                return StatementTextError::MisplacedComma;
            if (!delimiters.empty() && delimiters.back() == '(' && !calls.empty()) {
                auto& call = calls.back();
                call.emptyArguments.push_back(source.substr(call.argumentStart, at - 1 - call.argumentStart)
                    .find_first_not_of("() \t") == std::string_view::npos);
                call.argumentStart = at;
            }
            if (!delimiters.empty() && delimiters.back() == '(' && calls.empty() &&
                operandError == StatementTextError::None)
                operandError = StatementTextError::InvalidGrouping;
            if (!delimiters.empty() && delimiters.back() == '[' && !unresolvedCode &&
                operandError == StatementTextError::None)
                operandError = StatementTextError::InvalidIndexExpression;
            if (inSet && !hasUnresolvedSetElement && previous == Previous::Separator &&
                operandError == StatementTextError::None)
                operandError = StatementTextError::MissingSetElement;
            previous = Previous::Separator;
        } else if (expectOperand && (digit(ch) || ch == '.')) {
            if (previous == Previous::MemberDot && operandError == StatementTextError::None)
                operandError = StatementTextError::InvalidRightOperand;
            while (at < source.size() && (digit(source[at]) || source[at] == '.'))
                ++at;
            if (at < source.size() && (source[at] == 'e' || source[at] == 'E')) {
                ++at;
                if (at < source.size() && (source[at] == '+' || source[at] == '-'))
                    ++at;
                while (at < source.size() && digit(source[at]))
                    ++at;
            }
            if (inSet)
                addSetElement(LiteralFamily::Numeric);
            sawValue = true;
            previous = Previous::Number;
        } else if (expectOperand && (name(ch) || ch == '#' || ch == '&')) {
            const auto start = at - 1;
            while (at < source.size()) {
                if (name(source[at]) || digit(source[at])) {
                    ++at;
                } else if (at + 1 < source.size() && source[at] == ':' && source[at + 1] == ':') {
                    at += 2;
                } else {
                    break;
                }
            }
            const auto token = std::string_view(source).substr(start, at - start);
            const auto qualSplit = token.find("::");
            const auto bareToken = qualSplit == std::string_view::npos ? token : token.substr(qualSplit + 2);
            const bool logical = token == "真" || token == "假" || token == "true" || token == "false";
            const bool otherValue = ch == '#' || ch == '&' || logical;
            if (previous == Previous::MemberDot && memberBase != 0 && !otherValue) {
                const auto baseType = memberBase;
                const auto record = std::ranges::find(model.dataTypes, baseType, &program::DataType::id);
                memberBase = 0;
                const auto suffix = source.substr(at);
                const auto next = suffix.find_first_not_of(" \t");
                const bool commandCall = next != suffix.npos && suffix[next] == '(';
                const bool scalar = program::IsBuiltinType(baseType) && baseType != kAllType;
                if (scalar || (commandCall && record != model.dataTypes.end())) {
                    unresolved(commandCall ? 36 : 34, token);
                } else if (record != model.dataTypes.end() && !commandCall) {
                    if (const auto fields = program::ReadDeclarations(record->membersRaw, record->memberCount, "记录成员")) {
                        const auto field = std::ranges::find_if(*fields, [&](const auto& candidate) {
                            if (candidate.body.size() < 7 || candidate.body[6] > 200)
                                return false;
                            const auto start = 7 + 4 * static_cast<std::size_t>(candidate.body[6]);
                            if (start >= candidate.body.size())
                                return false;
                            const auto first = reinterpret_cast<const char*>(candidate.body.data() + start);
                            const std::string_view name(first, candidate.body.size() - start);
                            return sameName(text::DecodeToUtf8(name.substr(0, name.find('\0')), charset), token);
                        });
                        if (field == fields->end())
                            unresolved(34, token);
                        else if (field->body[6] == 0)
                            memberBase = ReadU32At(field->body, 0);
                    }
                }
            } else {
                memberBase = 0;
                if (previous != Previous::MemberDot && !otherValue) {
                    const auto suffix = source.substr(at);
                    const auto next = suffix.find_first_not_of(" \t");
                    if ((next != suffix.npos && suffix[next] == '(') ||
                        (next == suffix.npos && previous == Previous::Start && assignmentAllowed)) {
                        const bool declared = std::ranges::any_of(model.handlers, [&](const auto& handler) {
                            return sameName(handler.name.c_str(), bareToken);
                        }) || std::ranges::any_of(model.dllCommands, [&](const auto& dll) {
                            return sameName(dll.name.c_str(), bareToken);
                        });
                        if (!declared && findLibraryName && findLibraryName(bareToken, false, &nextCommand) == false)
                            unresolved(37, token);
                    } else if (const auto* symbol = scope.FindBySourceName(token);
                        symbol && symbol->kind != SymbolKind::Type && symbol->kind != SymbolKind::Assembly) {
                        if (!symbol->array)
                            memberBase = symbol->type;
                    } else if ((next == suffix.npos ? previous != Previous::Start : suffix[next] != '(') &&
                               token != "_自身") {
                        const bool formName = resource && std::ranges::any_of(resource->forms, [&](const auto& form) {
                            return sameName(form.name, token) ||
                                std::ranges::any_of(form.units, [&](const auto& unit) { return sameName(unit.name, token); }) ||
                                std::ranges::any_of(form.menus, [&](const auto& menu) { return sameName(menu.name, token); });
                        });
                        if (!formName)
                            unresolved(30, token);
                    }
                } else if (ch == '#' && token.size() > 1 && resource && findLibraryName &&
                           std::ranges::none_of(resource->constants, [&](const auto& constant) {
                               const auto cName = qualSplit == std::string_view::npos ? token.substr(1) : bareToken;
                               return sameName(constant.name.c_str(), cName);
                           }) && findLibraryName(qualSplit == std::string_view::npos ? token.substr(1) : bareToken, true, nullptr) == false) {
                    unresolved(55, token.substr(1));
                } else if (ch == '&' && token.size() > 1 &&
                           std::ranges::none_of(model.handlers, [&](const auto& handler) {
                               const auto sName = qualSplit == std::string_view::npos ? token.substr(1) : bareToken;
                               return sameName(handler.name.c_str(), sName);
                           })) {
                    unresolved(27, token.substr(1));
                }
            }
            if (!inSet) {
                standaloneValue &= logical;
                sawValue |= logical;
            }
            if (inSet) {
                if (logical)
                    addSetElement(LiteralFamily::Logical);
                else if (otherValue) {
                    hasUnresolvedSetElement = true;
                    standaloneValue = false;
                }
            }
            if (negated && otherValue)
                return StatementTextError::MisplacedMinus;
            if (inSet && !otherValue)
                return StatementTextError::InvalidConstantSet;
            previous = ch == '&' ? Previous::ResourceName :
                otherValue ? Previous::OtherValue : Previous::Identifier;
        } else if (expectOperand && ch == '?' && at < source.size() && source[at] == '?') {
            if (inSet)
                return StatementTextError::InvalidConstantSet;
            if (negated)
                return StatementTextError::MisplacedMinus;
            ++at;
            standaloneValue = false;
            previous = Previous::OtherValue;
        } else if (std::string_view("+-*/\\^%<>=!.|&").find(ch) != std::string_view::npos ||
                   (ch == '?' && at < source.size() && source[at] == '=')) {
            if (inSet && !expectOperand)
                return StatementTextError::InvalidConstantSet;
            if (!expectOperand)
                standaloneValue = false;
            if (expectOperand) {
                if (ch != '-')
                    return StatementTextError::InvalidExpression;
                if (negated)
                    return StatementTextError::None;
                unaryMinus = true;
            } else if (ch == '.' && previous != Previous::Identifier && previous != Previous::RightIndex &&
                       previous != Previous::RightParen && previous != Previous::ResourceName) {
                return StatementTextError::MisplacedMemberDot;
            } else if (at < source.size() &&
                       ((std::string_view("<>!=?").find(ch) != std::string_view::npos && source[at] == '=') ||
                        (ch == '<' && source[at] == '>') ||
                        ((ch == '&' || ch == '|') && source[at] == ch))) {
                ++at;
            } else if (ch == '=' && delimiters.find('(') == std::string::npos) {
                if (assignmentAllowed && ((previous != Previous::Identifier && previous != Previous::RightIndex) ||
                                          !indexStarts.empty()))
                    return StatementTextError::InvalidAssignment;
                assignmentAllowed = false;
            }
            if (ch == '.' && previous == Previous::RightParen && operandError == StatementTextError::None &&
                emptyArgumentMessage.empty() && (groupedValue || voidCall))
                operandError = groupedValue ? StatementTextError::InvalidRightOperand :
                                              StatementTextError::InvalidMemberExpression;
            if (ch == '.' && previous != Previous::Identifier && previous != Previous::RightParen)
                memberBase = 0;
            previous = ch == '.' ? Previous::MemberDot : Previous::Operator;
        } else {
            return StatementTextError::None;
        }
    }
    if (unaryMinus)
        return StatementTextError::MisplacedMinus;
    // End-of-line precedence in sub_4D6D89: constant set (40), parentheses (9), index (18).
    if (delimiters.find('{') != std::string::npos)
        return StatementTextError::UnclosedConstantSet;
    if (delimiters.find('(') != std::string::npos)
        return StatementTextError::UnmatchedParen;
    if (!delimiters.empty())
        return StatementTextError::UnmatchedIndex;
    if (previous == Previous::MemberDot)
        return StatementTextError::InvalidRightOperand;
    if (previous == Previous::Operator)
        return StatementTextError::MissingRightOperand;
    if (operandError != StatementTextError::None)
        return operandError;
    if (standaloneValue && sawValue)
        return StatementTextError::StatementIsValue;
    return mixedArrayType ? StatementTextError::MixedArrayType : StatementTextError::None;
}

const char* StatementTextMessage(StatementTextError error) {
    switch (error) {
        case StatementTextError::UnclosedText: return "文本串缺少双引号或者回双引号。";
        case StatementTextError::MisplacedMinus: return "负号处于错误位置。";
        case StatementTextError::MisplacedLeftParen: return "左括号处于错误位置。";
        case StatementTextError::MisplacedRightParen: return "右括号处于错误位置。";
        case StatementTextError::UnmatchedParen: return "括号符不匹配。";
        case StatementTextError::UnclosedIndex: return "括号表达式中存在多余的中括号符。";
        case StatementTextError::MisplacedComma: return "逗号（参数分隔符）处于错误位置。";
        case StatementTextError::UnclosedBracketLiteral: return "日期时间串或者子程序名称串缺少结束符。";
        case StatementTextError::InvalidExpression: return "存在无效的字符、名称、运算符或表达式。";
        case StatementTextError::MisplacedOpening: return "左中括号处于错误位置。";
        case StatementTextError::MisplacedClosing: return "右中括号处于错误位置。";
        case StatementTextError::UnclosedParenthesis: return "中括号表达式中存在多余的括号符。";
        case StatementTextError::UnmatchedIndex: return "中括号符不匹配。";
        case StatementTextError::MisplacedMemberDot: return "句点（对象成员引用符）处于错误位置。";
        case StatementTextError::InvalidRightOperand: return "运算符的右侧运算数据非法。";
        case StatementTextError::MissingRightOperand: return "运算符无右侧运算数据。";
        case StatementTextError::InvalidAssignment: return "存在错误的赋值表达式。";
        case StatementTextError::StatementIsValue: return "不能为参数数据，必须为命令。";
        case StatementTextError::InvalidDate: return "日期时间数据格式错误。";
        case StatementTextError::TooManyLibraryArguments: return "为某支持库命令提供了过多的参数。";
        case StatementTextError::InvalidGrouping: return "存在错误的括号表达式。";
        case StatementTextError::InvalidIndexExpression: return "存在错误的数组成员指定表达式。";
        case StatementTextError::InvalidMemberExpression: return "错误的对象成员访问表达式。";
        case StatementTextError::FractionalIndex: return "指定数组成员时不能使用小数。";
        case StatementTextError::NonPositiveIndex: return "引用数组组件时必须从1开始。";
        case StatementTextError::UnclosedConstantSet: return "常数集定义串缺少结束符。";
        case StatementTextError::MissingSetElement: return "常数集中存在未定义的成员。";
        case StatementTextError::MixedSetFamily:
        case StatementTextError::MixedArrayType: return "常数集中存在不同数据类型的成员。";
        case StatementTextError::InvalidConstantSet: return "常数集定义串格式错误。";
        case StatementTextError::None: return "";
    }
    return "";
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
                           CheckResult& result, u32 handlerId = 0, u32 statementOffset = 0) {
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

std::optional<bool> HasDefiniteReturn(std::span<const Statement> statements,
                                      std::span<const u8> stream) {
    // 易语言为交由模块实现的声明保存一条固定的占位注释。
    if (statements.size() == 1) {
        const auto& row = statements.front();
        if (row.tag == eobjparse::program::TokenByte(eobjparse::program::Token::CallStatement) && row.library == 0xFFFFu &&
            row.command == 0 && std::string_view(row.secondText.c_str()) ==
                "** 本子程序功能由系统自动转交对应模块实现，可以删除但不能修改。")
            return std::nullopt;
    }
    struct Region {
        eobjparse::program::Token kind{};
        bool returns = false;
        bool precedingBranchesReturn = true;
        bool hasBranch = false;
    };
    std::vector<Region> regions(1);
    size_t tryDepth = 0;
    for (const auto& statement : statements) {
        const auto tag = static_cast<eobjparse::program::Token>(statement.tag);
        if (statement.hasCall && (statement.flags & 0x40u))
            return std::nullopt; // 归档保存文本尚未投影成已解析调用。
        const auto kind = eobjparse::program::ClassOfToken(statement.tag);
        if (kind != eobjparse::program::TokenClass::Statement && kind != eobjparse::program::TokenClass::Separator)
            return std::nullopt; // 按行回退时可能只保留了未能还原的表达式片段。
        if ((tag == eobjparse::program::Token::CaseStatement || tag == eobjparse::program::Token::DefaultSeparator) &&
            statement.offset > 0 && statement.offset <= stream.size() &&
            stream[statement.offset - 1] == static_cast<u8>(eobjparse::program::Token::SwitchBegin))
            regions.push_back({eobjparse::program::Token::SwitchBegin});
        switch (tag) {
            case eobjparse::program::Token::CallStatement: {
                const auto* command = command::CompilerKeyword(statement);
                if (!command) break;
                const auto code = static_cast<command::ReservedCode>(command->reserved);
                if (code == command::ReservedCode::TryBegin) ++tryDepth;
                if (code == command::ReservedCode::TryEnd && tryDepth) --tryDepth;
                // A locally caught error may resume execution after the try.
                if (code == command::ReservedCode::Return || (code == command::ReservedCode::ReturnError && !tryDepth))
                    regions.back().returns = true;
                break;
            }
            case eobjparse::program::Token::IfStatement: case eobjparse::program::Token::IfTrueStatement:
            case eobjparse::program::Token::SwitchBegin: case eobjparse::program::Token::LoopBegin:
                regions.push_back({tag});
                break;
            case eobjparse::program::Token::ElseSeparator:
                if (regions.back().kind != eobjparse::program::Token::IfStatement || regions.back().hasBranch)
                    return std::nullopt;
                regions.back().precedingBranchesReturn = regions.back().returns;
                regions.back().returns = false;
                regions.back().hasBranch = true;
                break;
            case eobjparse::program::Token::CaseBranchEnd: case eobjparse::program::Token::DefaultBranchEnd:
                if (regions.back().kind != eobjparse::program::Token::SwitchBegin)
                    return std::nullopt;
                regions.back().precedingBranchesReturn &= regions.back().returns;
                regions.back().returns = false;
                regions.back().hasBranch = true;
                break;
            case eobjparse::program::Token::IfEnd: case eobjparse::program::Token::IfTrueEnd: case eobjparse::program::Token::SwitchEnd: case eobjparse::program::Token::LoopTail: {
                if (regions.size() < 2)
                    return std::nullopt;
                const auto region = regions.back();
                const auto opener = tag == eobjparse::program::Token::IfEnd ? eobjparse::program::Token::IfStatement :
                    tag == eobjparse::program::Token::IfTrueEnd ? eobjparse::program::Token::IfTrueStatement :
                    tag == eobjparse::program::Token::SwitchEnd ? eobjparse::program::Token::SwitchBegin : eobjparse::program::Token::LoopBegin;
                if (region.kind != opener)
                    return std::nullopt;
                regions.pop_back();
                if (tag == eobjparse::program::Token::IfEnd && region.hasBranch)
                    regions.back().returns |= region.precedingBranchesReturn && region.returns;
                else if (tag == eobjparse::program::Token::SwitchEnd && region.hasBranch)
                    regions.back().returns |= region.precedingBranchesReturn;
                break;
            }
            default:
                break;
        }
    }
    if (regions.size() != 1)
        return std::nullopt;
    return regions.front().returns;
}

std::optional<command::ReservedCode> LoopControl(const auto& call) {
    using command::ReservedCode;
    if (const auto* info = command::CompilerKeyword(call)) {
        const auto reserved = static_cast<ReservedCode>(info->reserved);
        if (reserved == ReservedCode::Continue || reserved == ReservedCode::Break)
            return reserved;
    }
    return std::nullopt;
}

std::optional<command::ReservedCode> FindLoopControl(const Argument& argument) {
    if (argument.kind == Argument::Kind::Call) {
        if (auto control = LoopControl(argument))
            return control;
    }
    for (const auto* children : {&argument.receiver, &argument.args, &argument.accessors}) {
        for (const auto& child : *children) {
            if (auto control = FindLoopControl(child))
                return control;
        }
    }
    return std::nullopt;
}

void CheckStatements(const ProgramModel& model, const Handler& handler, const Scope& scope,
                     const eobjparse::sections::ProgramResource* resource,
                     const eobjparse::sections::ModuleRecords* modules,
                     const project::ModuleLoadResult* loadedModules,
                     const std::string& assemblyName, text::Charset charset,
                     CheckResult& result, const LibraryCommandLookup& findLibraryCommand,
                     const DllRecordParameters& dllRecords, bool emitsCode, bool eventHandler, bool checkReturns,
                     std::vector<PendingCallbackDiagnostic>& callbackDiagnostics,
                     const LibraryNameLookup& findLibraryName, const CompileEvalContext& foldContext,
                     const program::SourceIndex* sourceIndex = nullptr,
                     bool checkDeadLoop = true) {
    const std::string handlerWhere =
        "程序集 " + Quote(assemblyName) + " › 子程序 " +
        (handler.name.empty() ? HexId(handler.id) : Quote(handler.name));

    // 先整体顺序解码（跨行语句也完整）；失败说明有坏语句，再按行回退，
    // 让一行坏不影响其它行（现代编译器的"继续扫描"）。
    const auto firstDiagnostic = result.diagnostics.size();
    const auto* handlerIdMap = model.FindHandlerIdMap(handler.id);
    std::vector<Statement> decodedStatements;
    if (auto sequential = easyc::program::DecodeHandlerStatements(handler, charset, handlerIdMap)) {
        decodedStatements = std::move(*sequential);
    } else {
        const auto byLine = easyc::program::DecodeHandlerStatementsByLine(handler, charset, handlerIdMap);
        decodedStatements = byLine.statements;
        for (const auto& failure : byLine.failures)
            result.diagnostics.push_back(Error("D0001", handlerWhere, failure.message));
    }

    program::RemoveCommentedStatements(decodedStatements, handler.code.statements);
    command::BindCompilerKeywords(decodedStatements, findLibraryCommand);
    const bool missingReturn = checkReturns && emitsCode && !eventHandler &&
        handler.resultType && !handlerIdMap &&
        !(modules && eobjparse::sections::ModuleCoversId(*modules, handler.id)) &&
        HasDefiniteReturn(decodedStatements, handler.code.statements) == false;
    ImplicitWindowContext implicitWindow;
    const bool isUniversalApp = foldContext.input && foldContext.input->systemInfo &&
        foldContext.input->systemInfo->target == eobjparse::sections::CompileTarget::UniversalApp;
    if (resource && !isUniversalApp) {
        const auto* asmOwner = model.FindAssembly(handler.assembly);
        for (const auto& form : resource->forms) {
            if (form.record.assemblyId == handler.assembly ||
                (asmOwner && asmOwner->IsWindow() && asmOwner->owner == form.id)) {
                if (eobjparse::universal::is_form(form))
                    break;
                implicitWindow.formId = form.id;
                implicitWindow.formName = form.name;
                if (!form.units.empty()) {
                    implicitWindow.rootUnitId = form.units.front().id;
                    implicitWindow.windowType = form.units.front().dataType
                        ? form.units.front().dataType
                        : 0x00010001u;
                } else {
                    implicitWindow.windowType = 0x00010001u;
                }
                break;
            }
        }
    }
    struct LoopRegion {
        bool alwaysRepeats = false;
        bool hasExit = false;
        std::size_t firstDiagnostic = 0;
        std::string where;
    };
    const auto isTrueCondition = [](const Statement& row, command::ReservedCode expected) {
        const auto* info = row.hasCall ? command::CompilerKeyword(row) : nullptr;
        return info && info->reserved == static_cast<u16>(expected) &&
            row.arguments.size() == 1 && row.arguments.front().kind == Argument::Kind::Boolean &&
            row.arguments.front().number != 0;
    };
    const bool hasBranches = std::ranges::any_of(decodedStatements, [](const Statement& row) {
        const auto tag = static_cast<eobjparse::program::Token>(row.tag);
        return tag == eobjparse::program::Token::IfStatement || tag == eobjparse::program::Token::IfTrueStatement || tag == eobjparse::program::Token::CaseStatement;
    });
    const auto inactiveCalls = hasBranches ? InactiveConditionalCalls(handler, charset, foldContext)
                                           : std::vector<u32>{};
    std::vector<LoopRegion> loops;
    std::vector<bool> loopMasked;
    const auto* sourceMap = foldContext.input ? foldContext.input->sourceMap : nullptr;
    for (std::size_t index = 0; index < decodedStatements.size(); ++index) {
        Statement& statement = decodedStatements[index];
        const bool withinLoop = !loops.empty();
        ++result.statements;
        const auto diagStart = result.diagnostics.size();
        const auto* stmtLoc = program::ResolveStatementLocation(
            handler.id, statement.offset, sourceIndex, sourceMap);
        const std::string where = stmtLoc
            ? (handlerWhere + " " + stmtLoc->format())
            : (handlerWhere + " 第 " + std::to_string(index + 1) + " 条语句");
        struct StatementDiagnosticTagger {
            CheckResult& res;
            std::size_t start;
            u32 handlerId;
            u32 offset;
            ~StatementDiagnosticTagger() {
                for (std::size_t i = start; i < res.diagnostics.size(); ++i) {
                    auto& d = res.diagnostics[i];
                    if (d.targetKind == DiagnosticTargetKind::None) {
                        d.targetKind = DiagnosticTargetKind::Statement;
                        d.handlerId = handlerId;
                        d.statementOffset = offset;
                    }
                }
            }
        } tagger{result, diagStart, handler.id, statement.offset};
        if (statement.tag == eobjparse::program::TokenByte(eobjparse::program::Token::LoopBegin)) {
            const bool maskedLoop = (statement.flags & 0x20u) != 0u;
            loopMasked.push_back(maskedLoop);
            if (!maskedLoop)
                loops.push_back({isTrueCondition(statement, command::ReservedCode::While),
                                 false, result.diagnostics.size(), where});
        } else if (statement.tag == eobjparse::program::TokenByte(eobjparse::program::Token::LoopTail)) {
            const bool parentMasked = !loopMasked.empty() && loopMasked.back();
            if (!loopMasked.empty()) loopMasked.pop_back();
            if (parentMasked)
                continue;
            if (withinLoop) {
                const auto& loop = loops.back();
                const bool tailMasked = (statement.flags & 0x20u) != 0u;
                if (checkDeadLoop && emitsCode && !loop.hasExit &&
                    (loop.alwaysRepeats || (!tailMasked && isTrueCondition(statement, command::ReservedCode::DoWhileTail))) &&
                    std::ranges::none_of(std::span(result.diagnostics).subspan(loop.firstDiagnostic),
                        [](const Diagnostic& diagnostic) { return diagnostic.severity == Severity::Error; }))
                    result.diagnostics.push_back(Error("10064", loop.alwaysRepeats ? loop.where : where,
                        "发现死循环代码。"));
                loops.pop_back();
            }
        }
        // 原版 flag 0x20 既是屏蔽又影响块体执行，一位两用只能照抄；这里跳过被屏蔽控制头/尾的条件实参检查。
        if ((statement.flags & 0x20u) != 0u)
            continue;
        // 仅 flags & 0x40 行重解析保存文本（e.exe sub_430960）。
        if (statement.hasCall && (statement.flags & 0x40u)) {
            std::string unresolvedName;
            unsigned unresolvedCode = 0;
            std::string emptyArgumentMessage;
            const auto syntax = CheckStatementText(statement.firstText, statement.tag == 0x6A,
                                                   scope, model, resource, charset, unresolvedName, unresolvedCode,
                                                   findLibraryName, findLibraryCommand, emptyArgumentMessage);
            if (syntax != StatementTextError::None) {
                result.diagnostics.push_back(Error(std::to_string(static_cast<unsigned>(syntax)), where,
                    std::string("预处理：") + StatementTextMessage(syntax)));
                continue;
            }
            if (!emptyArgumentMessage.empty()) {
                result.diagnostics.push_back(Error("10048", where, emptyArgumentMessage));
                continue;
            }
            if (unresolvedCode != 0) {
                // 错误码 27/30/34/36/55 的映射原版就这么乱编，别整理。
                const char* category = unresolvedCode == 27 ? "子程序" : unresolvedCode == 30 ? "变量" :
                    unresolvedCode == 34 ? "对象成员" : unresolvedCode == 36 ? "对象成员命令" :
                    unresolvedCode == 55 ? "常量" : "命令／子程序／Dll命令调用";
                const char* hint = unresolvedCode == 27 ? "（请检查子程序名称或所属程序集）" :
                    unresolvedCode == 30 ? "（请检查变量是否已声明、作用域是否正确或拼写有误）" :
                    unresolvedCode == 34 ? "（请检查数据类型成员名或组件属性名）" :
                    unresolvedCode == 36 ? "（请检查对象类型或支持库）" :
                    unresolvedCode == 55 ? "（请检查常量表、资源表或支持库引用）" :
                    "（请检查拼写或所需支持库/模块引用）";
                result.diagnostics.push_back(Error(std::to_string(unresolvedCode), where,
                    std::string("找不到指定的") + category + "名称“" + unresolvedName + "”" + hint + "。"));
                continue;
            }
        }
        if (std::ranges::binary_search(inactiveCalls, statement.offset)) {
            // Even a skipped assignment must resolve names in the original operands.
            CheckArguments(statement.arguments, scope, resource, model, modules, loadedModules, where, result,
                           findLibraryCommand, implicitWindow, foldContext.input, 0, dllRecords, nullptr, false,
                           handler.id, statement.offset);
            if (statement.receiver.kind != Argument::Kind::None)
                CheckArgument(statement.receiver, scope, resource, model, modules, loadedModules, where, true,
                              result, findLibraryCommand, implicitWindow, foldContext.input, dllRecords, nullptr, false,
                              false, handler.id, statement.offset);
            continue;
        }
        if (statement.hasCall && statement.tag == eobjparse::program::TokenByte(eobjparse::program::Token::CallStatement)) {
            const auto* command = command::CompilerKeyword(statement);
            if (command && !loops.empty()) {
                const auto code = static_cast<command::ReservedCode>(command->reserved);
                if (code == command::ReservedCode::Break)
                    loops.back().hasExit = true;
                else if (code == command::ReservedCode::Return ||
                         code == command::ReservedCode::End ||
                         code == command::ReservedCode::ReturnError)
                    for (auto& loop : loops)
                        loop.hasExit = true;
            }
            if (command && command->reserved >= 0x10 && command->reserved <= 0x1D) {
                result.diagnostics.push_back(Error("10126", where, "指定命令“" +
                    std::string(command->name) + "”不能直接在语句首部使用。"));
                continue;
            }
        }
        if (emitsCode && statement.hasCall && !withinLoop) {
            auto control = LoopControl(statement);
            if (!control)
                control = FindLoopControl(statement.receiver);
            for (const auto& argument : statement.arguments) {
                if (control)
                    break;
                control = FindLoopControl(argument);
            }
            if (control) {
                result.diagnostics.push_back(*control == command::ReservedCode::Continue
                    ? Error("10067", where, "“到循环尾”语句只能在循环中使用。")
                    : Error("10068", where, "“跳出循环”语句只能在循环中使用。"));
                continue;
            }
        }
        ExpandCompileTimeExpressions(statement, foldContext, [&](const Argument& call) {
            CheckCallOperands(model, call.library, call.command, call.sdkReserved, call.args, where, result,
                              findLibraryCommand, scope, nullptr, implicitWindow, dllRecords, modules,
                              handler.id, statement.offset);
        });
        if (emitsCode && statement.hasCall && statement.library == 0xFFFEu &&
            statement.receiver.kind == Argument::Kind::None) {
            if (auto diagnostic = CheckProcedureArguments(model, statement.command, statement.arguments, scope, where,
                                                          findLibraryCommand, result, handler.id, statement.offset)) {
                result.diagnostics.push_back(std::move(*diagnostic));
                continue;
            }
        }
        if (statement.hasCall)
            CheckCallOperands(model, statement.library, statement.command, statement.sdkReserved, statement.arguments, where, result,
                              findLibraryCommand, scope,
                              statement.receiver.kind == Argument::Kind::None ? nullptr : &statement.receiver,
                              implicitWindow, dllRecords, modules, handler.id, statement.offset);
        if (statement.receiver.kind == Argument::Kind::Variable) {
            const Symbol* recvSym = scope.FindById(statement.receiver.id);
            if (!recvSym || recvSym->id != statement.receiver.id)
                CheckImplicitWindowProperty(statement.receiver, implicitWindow, foldContext.input, where, result,
                                            handler.id, statement.offset);
        }
        const bool assignment =
            statement.hasCall && (command::IsCompilerKeyword(statement, command::ReservedCode::Assign) ||
                command::IsCompilerKeyword(statement, command::ReservedCode::AssignChain));
        // 赋值左侧只写不读：不校验它的声明类型（原版允许未解析类型的写入）。
        const bool bindsEvent = statement.receiver.kind != Argument::Kind::None &&
            IsMemberEventBinding(findLibraryCommand, statement.library, statement.command, statement.arguments);
        CheckArguments(statement.arguments, scope, resource, model, modules, loadedModules, where,
                       result, findLibraryCommand, implicitWindow, foldContext.input, assignment ? 1 : 0, dllRecords,
                       emitsCode && !bindsEvent ? &callbackDiagnostics : nullptr, true,
                       handler.id, statement.offset);

        if (!statement.hasCall)
            continue;
        const auto* info = command::CompilerKeyword(statement);
        if (!info)
            continue;

        if (!info->allowAppendArgs && statement.arguments.size() > info->argCount)
            result.diagnostics.push_back(
                Error("D1004", where,
                      "命令 " + std::string(info->name) + " 参数过多（" +
                          std::to_string(statement.arguments.size()) + " > " +
                          std::to_string(info->argCount) + "）"));

        using command::ReservedCode;
        const auto reserved = static_cast<ReservedCode>(info->reserved);
        if (emitsCode && !eventHandler && !missingReturn && reserved == ReservedCode::Return && statement.arguments.size() <= 1) {
            const auto* value = statement.arguments.empty() ? nullptr : &statement.arguments.front();
            if (auto diagnostic = CheckProcedureScalar(value, handler.resultType, scope, model, where, findLibraryCommand))
                result.diagnostics.push_back(std::move(*diagnostic));
            else if (value && handler.resultType)
                CheckIntegerLiteralOverflow(*value, handler.resultType, where, result, handler.id, statement.offset);
        }
        const bool conditionCommand = reserved == ReservedCode::If ||
                                      reserved == ReservedCode::IfTrue ||
                                      reserved == ReservedCode::While ||
                                      reserved == ReservedCode::DoWhileTail;
        if (conditionCommand && !statement.arguments.empty()) {
            const u32 condition = TypeOf(statement.arguments[0], scope, model);
            // 原版对条件做 CastBool/Coerce（编译器会把任意表达式转成逻辑；非零 = 真），
            // 所以条件类型不匹配不是编译错误。这里保留一条警告提示，便于发现可疑写法。
            if (condition != 0 && easyc::program::IsBuiltinType(condition) &&
                condition != kBoolType && condition != kAllType)
                result.diagnostics.push_back(
                    Warning("D1005", where,
                          std::string(info->name) + " 的条件不是逻辑型（原版会按逻辑转换处理，非零为真），实际是 " +
                              std::string(easyc::program::BuiltinTypeName(condition))));
        }

        if (reserved == ReservedCode::Assign && statement.arguments.size() >= 1) {
            const Argument& left = statement.arguments[0];
            if (emitsCode && statement.arguments.size() == 2)
                CheckDirectAssignment(left, statement.arguments[1], scope, model, where, result,
                                      handler.id, statement.offset);
            if (left.kind != Argument::Kind::Variable &&
                left.kind != Argument::Kind::Member && left.kind != Argument::Kind::Index &&
                left.kind != Argument::Kind::Call)
                result.diagnostics.push_back(
                    Error("D1006", where, "赋值左侧必须是变量或可写引用"));
        } else if (emitsCode && reserved == ReservedCode::AssignChain && statement.arguments.size() >= 2) {
            const Argument& value = statement.arguments[0];
            for (size_t i = 1; i < statement.arguments.size(); ++i)
                CheckDirectAssignment(statement.arguments[i], value, scope, model, where, result,
                                      handler.id, statement.offset);
        }
    }
    if (missingReturn && std::ranges::none_of(std::span(result.diagnostics).subspan(firstDiagnostic),
            [](const Diagnostic& diagnostic) { return diagnostic.severity == Severity::Error; })) {
        const auto name = std::string(handler.name.c_str());
        result.diagnostics.push_back(Error("10022", handlerWhere, "子程序“" + name +
            "”具有返回值定义，但实际上却没有返回数据或者并不是所有程序分支都返回了数据。"));
    }

}

void CheckArrayDeclaration(std::span<const u32> bounds, bool recordMember,
                           const std::string& where, CheckResult& result,
                           DiagnosticTargetKind targetKind = DiagnosticTargetKind::None,
                           u32 ownerId = 0, u32 itemId = 0, i32 itemIndex = -1) {
    if (!std::ranges::contains(bounds, 0u))
        return;
    Diagnostic diag;
    if (bounds.size() > 1)
        diag = Error("3", where, "数组定义文本中缺少某维的定义。");
    else if (recordMember)
        diag = Warning("10019", where,
            "原版兼容性：自定义数据类型中数组成员的成员数目不能为 0 。");
    else
        return;
    diag.targetKind = targetKind;
    diag.ownerId = ownerId;
    diag.itemId = itemId;
    diag.itemIndex = itemIndex;
    result.diagnostics.push_back(std::move(diag));
}

void CheckRecordDeclarations(const ProgramModel& model, eobjparse::text::Charset charset,
                             const eobjparse::sections::ModuleRecords* modules,
                             CheckResult& result) {
    std::unordered_map<u32, std::vector<u32>> dependencies;
    std::unordered_set<std::string> seenDataTypeNames;
    for (const auto& type : model.dataTypes) {
        if (modules && eobjparse::sections::ModuleCoversId(*modules, type.id))
            continue;
        const bool isHiddenStub = (type.flags & 0x02u) != 0u;
        const auto name = std::string(type.name.c_str());
        if (!isHiddenStub && !name.empty() && !seenDataTypeNames.insert(name).second) {
            auto diag = Error("D1002", "自定义数据类型 " + Quote(name),
                "重复定义自定义数据类型“" + name + "”。");
            diag.targetKind = DiagnosticTargetKind::DataType;
            diag.ownerId = type.id;
            diag.itemId = type.id;
            result.diagnostics.push_back(std::move(diag));
        }
        if (type.memberCount == 0) {
            auto diag = Error("10013", "自定义数据类型 " + Quote(name),
                "自定义数据类型“" + name + "”无成员变量。");
            diag.targetKind = DiagnosticTargetKind::DataType;
            diag.ownerId = type.id;
            diag.itemId = type.id;
            result.diagnostics.push_back(std::move(diag));
            continue;
        }
        if (!isHiddenStub) {
            std::vector<eobjparse::sections::Variable> decodedMembers;
            const auto* memberVars = &type.memberList;
            if (memberVars->empty() && !type.membersRaw.empty()) {
                decodedMembers = eobjparse::sections::DecodeVariables(
                    type.memberCount, {type.membersRaw.data(), type.membersRaw.size()}, charset);
                memberVars = &decodedMembers;
            }
            std::unordered_set<std::string> seenMemberNames;
            for (std::size_t mi = 0; mi < memberVars->size(); ++mi) {
                const auto& m = (*memberVars)[mi];
                if (m.name.empty()) continue;
                if (!seenMemberNames.insert(m.name).second) {
                    auto diag = Error("D1002", "自定义数据类型 " + Quote(name) + " › 成员 " + Quote(m.name),
                        "自定义数据类型“" + name + "”内存在重复成员名“" + m.name + "”。");
                    diag.targetKind = DiagnosticTargetKind::DataTypeMember;
                    diag.ownerId = type.id;
                    diag.itemId = m.id;
                    diag.itemIndex = static_cast<i32>(mi);
                    result.diagnostics.push_back(std::move(diag));
                }
            }
        }
        const auto members = program::ReadDeclarations(type.membersRaw, type.memberCount, "记录成员");
        if (!members)
            continue;
        auto& types = dependencies[type.id];
        for (std::size_t mi = 0; mi < members->size(); ++mi) {
            const auto& member = (*members)[mi];
            if (member.body.size() < 7)
                continue;
            types.push_back(ReadU32At(member.body, 0));
            const std::size_t rank = member.body[6];
            if (rank == 0 || rank > (member.body.size() - 7) / sizeof(u32))
                continue;
            std::vector<u32> bounds;
            bounds.reserve(rank);
            for (std::size_t index = 0; index < rank; ++index)
                bounds.push_back(ReadU32At(member.body, 7 + index * sizeof(u32)));
            CheckArrayDeclaration(bounds, true,
                "自定义数据类型 " + Quote(name) + " › 成员 " + HexId(member.id), result,
                DiagnosticTargetKind::DataTypeMember, type.id, member.id, static_cast<i32>(mi));
        }
    }

    for (const auto& assembly : model.assemblies) {
        if (!assembly.IsClass() || (modules && eobjparse::sections::ModuleCoversId(*modules, assembly.id)))
            continue;
        auto& types = dependencies[assembly.id];
        if (assembly.baseClass && assembly.baseClass != 0xFFFFFFFFu)
            types.push_back(assembly.baseClass);
        for (const auto& member : assembly.variableList)
            types.push_back(member.type);
    }

    std::unordered_set<u32> active;
    std::unordered_map<u32, bool> cyclic;
    const auto containsCycle = [&](auto&& visit, u32 id) -> bool {
        const auto edges = dependencies.find(id);
        if (edges == dependencies.end())
            return false;
        if (const auto known = cyclic.find(id); known != cyclic.end())
            return known->second;
        if (!active.insert(id).second)
            return true;
        const bool recursive = std::ranges::any_of(edges->second, [&](u32 memberType) {
            return visit(visit, memberType);
        });
        active.erase(id);
        cyclic.emplace(id, recursive);
        return recursive;
    };
    for (const auto& type : model.dataTypes) {
        if (!containsCycle(containsCycle, type.id))
            continue;
        const auto name = std::string(type.name.c_str());
        auto diag = Error("10017", "自定义数据类型 " + Quote(name),
            "自定义数据类型“" + name + "”被递归嵌套定义。");
        diag.targetKind = DiagnosticTargetKind::DataType;
        diag.ownerId = type.id;
        diag.itemId = type.id;
        result.diagnostics.push_back(std::move(diag));
    }
    for (const auto& assembly : model.assemblies) {
        if (!assembly.IsClass() || !containsCycle(containsCycle, assembly.id))
            continue;
        const auto name = std::string(assembly.name.c_str());
        result.diagnostics.push_back(Error("10113", "自定义类 " + Quote(name),
            "自定义类“" + name + "”的私有成员形成数据类型定义递归嵌套。"));
    }
}

std::span<const program::Variable> ClassDeclaredParameters(const ProgramModel& model, const Handler& handler) {
    std::span<const program::Variable> parameters = handler.argumentVariables;
    // 模块合并可能为模块代码补上原本隐含的接收者。
    if (model.FindHandlerIdMap(handler.id) && !parameters.empty() && parameters.front().type == handler.assembly &&
        std::string_view(parameters.front().name.c_str()) == "_自身")
        parameters = parameters.subspan(1);
    return parameters;
}

void CheckClassSignatures(const ProgramModel& model, const eobjparse::sections::ModuleRecords* modules,
                          CheckResult& result) {
    std::unordered_map<u32, std::vector<const Handler*>> methods;
    for (const auto& handler : model.handlers)
        if (const auto* owner = model.FindAssembly(handler.assembly); owner && owner->IsClass())
            methods[owner->id].push_back(&handler);
    const auto sameParameter = [](const program::Variable& a, const program::Variable& b) {
        constexpr u16 parameterFlags = 2 | 4 | 8;
        return a.type == b.type && (a.flags & parameterFlags) == (b.flags & parameterFlags);
    };
    for (const auto& handler : model.handlers) {
        const auto* owner = model.FindAssembly(handler.assembly);
        if (!owner || !owner->IsClass() || (modules && eobjparse::sections::ModuleCoversId(*modules, handler.id)))
            continue;
        const std::string name(handler.name.c_str());
        if (name.empty())
            continue;
        const auto parameters = ClassDeclaredParameters(model, handler);
        const auto where = "自定义类 " + Quote(std::string(owner->name.c_str())) + " › 方法 " + Quote(name);
        if (name == "_初始化" || name == "_销毁") {
            if (handler.resultType || !parameters.empty())
                result.diagnostics.push_back(Error("10118", where,
                    "不能更改类的“_初始化”和“_销毁”方法的调用定义格式。"));
            continue;
        }
        std::unordered_set<u32> visited{owner->id};
        for (auto* base = model.FindAssembly(owner->baseClass);
             base && base->IsClass() && visited.insert(base->id).second;
             base = model.FindAssembly(base->baseClass)) {
            const auto known = methods.find(base->id);
            if (known == methods.end())
                continue;
            const auto matching = std::ranges::find_if(known->second, [&](const Handler* candidate) {
                return std::string_view(candidate->name.c_str()) == name;
            });
            if (matching == known->second.end())
                continue;
            if (handler.resultType != (*matching)->resultType ||
                !std::ranges::equal(parameters, ClassDeclaredParameters(model, **matching), sameParameter))
                result.diagnostics.push_back(Error("10117", where, "在继承类中定义的方法“" + name +
                    "”与其基类的方法名称相同但调用定义格式却不相同。"));
            break;
        }
    }
}

}  // namespace

std::vector<Diagnostic> DefaultIntegerWarnings(const ProgramModel& model, text::Charset charset) {
    std::vector<Diagnostic> warnings;
    const auto collect = [&](const auto& declarations, const std::string& scope,
                             DiagnosticTargetKind kind, u32 handlerId, u32 ownerId) {
        for (std::size_t index = 0; index < declarations.size(); ++index) {
            const auto& variable = declarations[index];
            if (variable.type != 0)
                continue;
            const auto name = variable.name.empty() ? HexId(variable.id) : variable.name;
            warnings.push_back({Severity::Warning, kDefaultIntegerWarning,
                "变量“" + name + "”未指定数据类型，已默认其为有符号整数。（" + scope + "）",
                kind, handlerId, ownerId, variable.id, static_cast<i32>(index)});
        }
    };
    collect(model.globals, "全局变量", DiagnosticTargetKind::GlobalVariable, 0, 0);
    for (const auto& assembly : model.assemblies)
        collect(assembly.variableList, "程序集 " + std::string(assembly.name.c_str()),
                DiagnosticTargetKind::AssemblyVariable, 0, assembly.id);
    for (const auto& handler : model.handlers) {
        const std::string scope = "子程序 " + std::string(handler.name.c_str());
        collect(handler.argumentVariables, scope + " 的参数",
                DiagnosticTargetKind::Parameter, handler.id, handler.assembly);
        collect(handler.localVariables, scope + " 的局部变量",
                DiagnosticTargetKind::LocalVariable, handler.id, handler.assembly);
    }
    for (const auto& type : model.dataTypes)
        collect(eobjparse::sections::DecodeVariables(
                    type.memberCount, {type.membersRaw.data(), type.membersRaw.size()}, charset),
                "数据类型 " + std::string(type.name.c_str()),
                DiagnosticTargetKind::DataTypeMember, 0, type.id);
    for (const auto& dll : model.dllCommands)
        collect(eobjparse::sections::DecodeVariables(
                    dll.parameterCount, {dll.parametersRaw.data(), dll.parametersRaw.size()}, charset),
                "DLL 命令 " + std::string(dll.name.c_str()),
                DiagnosticTargetKind::DllParameter, 0, dll.id);
    return warnings;
}

std::string DeclarationWarningText(const Diagnostic& warning) {
    if (warning.code == kShadowedVariableWarning)
        return "!!! 警告： " + warning.message;
    if (warning.code == kDefaultIntegerWarning)
        return "[警告！！] " + warning.message;
    if (warning.code == kExtendedAttrWarning || warning.code == kImplicitWindowMemberWarning)
        return "警告(" + warning.code + "): " + warning.message;
    return {};
}

std::string FormatDiagnosticLocationTag(const Diagnostic& diagnostic,
                                        const program::SourceIndex* sourceIndex,
                                        const program::SourceMap* sourceMap) {
    const std::string location = program::FormatDiagnosticLocation(diagnostic, sourceIndex, sourceMap);
    return location.empty() ? std::string() : " " + location;
}

std::vector<Diagnostic> DeclarationWarnings(const ProgramModel& model, text::Charset charset,
                                           const eobjparse::sections::CompileConditions& conditions) {
    // 0x499940 checks names in declaration order and compares C strings case-sensitively.
    using Names = std::unordered_multiset<std::string_view>;
    const auto visible = [&](const auto& variable) {
        return !variable.name.empty() && variable.name.front() != '\0' &&
               conditions.IncludesRemark(variable.remark);
    };
    const auto namesOf = [&](const auto& variables) {
        Names names;
        for (const auto& variable : variables)
            if (visible(variable))
                names.emplace(variable.name.c_str());
        return names;
    };
    Names globals;
    for (const auto& global : model.globals)
        if (!(global.flags & 0x0200) && visible(global))
            globals.emplace(global.name.c_str());

    std::vector<Diagnostic> warnings;
    const auto warn = [&](const Names& candidates, const char* name,
                          const std::string& prefix, const char* suffix,
                          DiagnosticTargetKind kind, u32 handlerId, u32 ownerId,
                          u32 itemId, i32 itemIndex) {
        const auto count = candidates.count(name);
        if (count)
            warnings.insert(warnings.end(), count, Diagnostic{
                Severity::Warning, kShadowedVariableWarning, prefix + name + suffix,
                kind, handlerId, ownerId, itemId, itemIndex});
    };
    std::unordered_map<u32, Names> members;
    for (const auto& assembly : model.assemblies) {
        members.emplace(assembly.id, namesOf(assembly.variableList));
        if ((assembly.classFlags & 2) || !conditions.IncludesRemark(assembly.remark))
            continue;
        const std::string prefix = std::string("发现程序集“") + assembly.name.c_str() + "”中的变量名称“";
        for (std::size_t index = 0; index < assembly.variableList.size(); ++index) {
            const auto& variable = assembly.variableList[index];
            if (visible(variable))
                warn(globals, variable.name.c_str(), prefix, "”与另一全局变量重名",
                     DiagnosticTargetKind::AssemblyVariable, 0, assembly.id,
                     variable.id, static_cast<i32>(index));
        }
    }
    for (const auto& handler : model.handlers) {
        if ((handler.flags & 0x80) || !conditions.IncludesRemark(handler.remark))
            continue;
        const std::string prefix = std::string("发现子程序“") + handler.name.c_str() + "”中的参数或局部变量名称“";
        const auto member = members.find(handler.assembly);
        const auto scan = [&](const auto& variables, const Names& siblings, const char* siblingScope,
                              DiagnosticTargetKind kind) {
            for (std::size_t index = 0; index < variables.size(); ++index) {
                const auto& variable = variables[index];
                if (!visible(variable))
                    continue;
                const char* name = variable.name.c_str();
                const auto idx = static_cast<i32>(index);
                warn(siblings, name, prefix, siblingScope,
                     kind, handler.id, handler.assembly, variable.id, idx);
                if (member != members.end())
                    warn(member->second, name, prefix, "”与另一程序集变量重名",
                         kind, handler.id, handler.assembly, variable.id, idx);
                warn(globals, name, prefix, "”与另一全局变量重名",
                     kind, handler.id, handler.assembly, variable.id, idx);
            }
        };
        scan(handler.argumentVariables, namesOf(handler.localVariables), "”与子程序另一局部变量重名",
             DiagnosticTargetKind::Parameter);
        scan(handler.localVariables, namesOf(handler.argumentVariables), "”与子程序另一参数重名",
             DiagnosticTargetKind::LocalVariable);
    }
    auto defaults = DefaultIntegerWarnings(model, charset);
    warnings.insert(warnings.end(), std::make_move_iterator(defaults.begin()),
                    std::make_move_iterator(defaults.end()));
    return warnings;
}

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

std::vector<CallArgumentDiagnostic> CollectRequiredCallArguments(
    const projection::Input& input, text::Charset charset, const eobjparse::sections::ModuleRecords* modules,
    const eobjparse::sections::PackageInfo* packages, project::Reachability& reach,
    bool includeCallbacks = false) {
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

} // namespace

std::vector<CallArgumentDiagnostic> CheckRequiredCallArguments(
    const projection::Input& input, text::Charset charset,
    const eobjparse::sections::ModuleRecords* modules, const eobjparse::sections::PackageInfo* packages,
    bool includeCallbacks) {
    project::Reachability reach;
    return CollectRequiredCallArguments(input, charset, modules, packages, reach, includeCallbacks);
}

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

std::vector<Diagnostic> CheckDllExportSignatures(
    const program::ProgramModel& model,
    const eobjparse::sections::SystemInfo* systemInfo,
    const eobjparse::sections::UserInfo* userInfo,
    const eobjparse::sections::PackageInfo* packages,
    ExportAbi abi) {
    std::vector<Diagnostic> diagnostics;
    if (!systemInfo || abi == ExportAbi::EasyPackage)
        return diagnostics;
    if (abi != ExportAbi::StaticLibrary && systemInfo->target != eobjparse::sections::CompileTarget::WindowsDll)
        return diagnostics;
    std::size_t exportedCount = 0;
    for (std::size_t slot = 0; slot < model.handlers.size(); ++slot) {
        const auto& handler = model.handlers[slot];
        if (packages && slot < packages->packageNames.size() && !packages->packageNames[slot].empty())
            continue;
        if (!handler.IsPublic())
            continue;
        const auto* owner = model.FindAssembly(handler.assembly);
        if (!owner)
            continue;
        if (owner->IsClass()) {
            if (!userInfo || !userInfo->exportPublicClassMethods || !owner->IsPublicClass() || owner->name.empty())
                continue;
        }
        ++exportedCount;
        const std::string where =
            "程序集 " + Quote(owner->name) + " › 子程序 " + Quote(handler.name);
        auto handlerDiags = CollectExportSignatureDiagnostics(
            model, handler, abi == ExportAbi::AndroidLibrary ? ExportSignatureKind::AndroidLibrary : ExportSignatureKind::DllExport, where);
        for (auto& d : handlerDiags)
            diagnostics.push_back(std::move(d));
    }
    if (exportedCount == 0)
        diagnostics.push_back(Error("10109", "工程",
            abi == ExportAbi::StaticLibrary
                ? "编译静态库时至少必须提供一个被公开的子程序。"
                : "编译动态链接库时至少必须提供一个被公开的子程序。"));
    return diagnostics;
}

namespace {

edk::attrs::TargetMask AttrKindToTargetMask(eobjparse::sections::AttrTargetKind kind) noexcept {
    using K = eobjparse::sections::AttrTargetKind;
    using M = edk::attrs::TargetMask;
    switch (kind) {
        case K::Assembly:    return M::Assembly;
        case K::Class:       return M::Class;
        case K::Handler:     return M::Handler;
        case K::Param:       return M::Param;
        case K::Local:       return M::Local;
        case K::AssemblyVar: return M::AssemblyVar;
        case K::Global:      return M::Global;
        case K::DataType:    return M::DataType;
        case K::Member:      return M::Member;
        case K::DllCommand:  return M::DllCommand;
        case K::DllParam:    return M::DllParam;
        default:             return M::None;
    }
}

bool IsTopLevelTargetMask(edk::attrs::TargetMask mask) noexcept {
    using M = edk::attrs::TargetMask;
    return mask == M::Assembly || mask == M::Class || mask == M::Handler ||
           mask == M::Global || mask == M::DataType || mask == M::DllCommand;
}

}  // namespace

std::vector<Diagnostic> CheckExtendedAttributes(
    const program::ProgramModel& model,
    const eobjparse::sections::ExtendedAttributes* attributes,
    text::Charset charset,
    const std::vector<project::LibraryAttrSchema>& librarySchemas,
    bool isWindowsTarget,
    std::vector<u32>* outAutoTimerRoots,
    const eobjparse::sections::ProgramResource* resource,
    const LibraryCommandLookup& findLibraryCommand,
    const LibraryTypeStateLookup& findLibraryTypeState) {
    std::vector<Diagnostic> diagnostics;
    if (!attributes || attributes->entries.empty())
        return diagnostics;

    struct TargetInfo {
        edk::attrs::TargetMask mask = edk::attrs::TargetMask::None;
        std::string where;
        const program::Handler* handler = nullptr;
        const program::Assembly* ownerAssembly = nullptr;
        DiagnosticTargetKind diagKind = DiagnosticTargetKind::None;
        u32 handlerId = 0;
        u32 ownerId = 0;
        u32 targetId = 0;
        i32 itemIndex = -1;
    };

    std::unordered_map<u32, TargetInfo> topTargets;
    std::map<std::pair<u32, u32>, TargetInfo> childTargets;

    for (const auto& a : model.assemblies) {
        const bool isCls = a.IsClass();
        const std::string asmLabel = (isCls ? "类模块 " : "程序集 ") + Quote(a.name);
        topTargets.emplace(a.id, TargetInfo{
            isCls ? edk::attrs::TargetMask::Class : edk::attrs::TargetMask::Assembly,
            asmLabel, nullptr, &a, DiagnosticTargetKind::None, 0, a.id, a.id, -1});
        for (std::size_t i = 0; i < a.variableList.size(); ++i) {
            const auto& v = a.variableList[i];
            childTargets.emplace(std::pair{a.id, v.id}, TargetInfo{
                edk::attrs::TargetMask::AssemblyVar,
                asmLabel + " › 变量 " + VariableLabel(v),
                nullptr, &a, DiagnosticTargetKind::AssemblyVariable, 0, a.id, v.id, static_cast<i32>(i)});
        }
    }
    for (std::size_t i = 0; i < model.globals.size(); ++i) {
        const auto& g = model.globals[i];
        topTargets.emplace(g.id, TargetInfo{
            edk::attrs::TargetMask::Global,
            "全局变量 " + VariableLabel(g),
            nullptr, nullptr, DiagnosticTargetKind::GlobalVariable, 0, 0, g.id, static_cast<i32>(i)});
    }
    for (const auto& dt : model.dataTypes) {
        const std::string dtLabel = "自定义数据类型 " + Quote(dt.name);
        topTargets.emplace(dt.id, TargetInfo{
            edk::attrs::TargetMask::DataType,
            dtLabel, nullptr, nullptr, DiagnosticTargetKind::DataType, 0, dt.id, dt.id, -1});
        const auto members = eobjparse::sections::DecodeVariables(
            dt.memberCount, {dt.membersRaw.data(), dt.membersRaw.size()}, charset);
        for (std::size_t i = 0; i < members.size(); ++i) {
            const auto& m = members[i];
            childTargets.emplace(std::pair{dt.id, m.id}, TargetInfo{
                edk::attrs::TargetMask::Member,
                dtLabel + " › 成员 " + VariableLabel(m),
                nullptr, nullptr, DiagnosticTargetKind::DataTypeMember, 0, dt.id, m.id, static_cast<i32>(i)});
        }
    }
    for (const auto& dll : model.dllCommands) {
        const std::string dllLabel = "DLL 命令 " + Quote(dll.name);
        topTargets.emplace(dll.id, TargetInfo{
            edk::attrs::TargetMask::DllCommand,
            dllLabel, nullptr, nullptr, DiagnosticTargetKind::None, 0, dll.id, dll.id, -1});
        const auto params = eobjparse::sections::DecodeVariables(
            dll.parameterCount, {dll.parametersRaw.data(), dll.parametersRaw.size()}, charset);
        for (std::size_t i = 0; i < params.size(); ++i) {
            const auto& p = params[i];
            childTargets.emplace(std::pair{dll.id, p.id}, TargetInfo{
                edk::attrs::TargetMask::DllParam,
                dllLabel + " › 参数 " + VariableLabel(p),
                nullptr, nullptr, DiagnosticTargetKind::DllParameter, 0, dll.id, p.id, static_cast<i32>(i)});
        }
    }
    for (const auto& h : model.handlers) {
        const auto* owner = model.FindAssembly(h.assembly);
        const std::string asmName = owner ? owner->name : "(未归属程序集)";
        const std::string hLabel = "程序集 " + Quote(asmName) + " › 子程序 " + Quote(h.name);
        topTargets.emplace(h.id, TargetInfo{
            edk::attrs::TargetMask::Handler,
            hLabel, &h, owner, DiagnosticTargetKind::Subroutine, h.id, h.assembly, h.id, -1});
        for (std::size_t i = 0; i < h.argumentVariables.size(); ++i) {
            const auto& p = h.argumentVariables[i];
            childTargets.emplace(std::pair{h.id, p.id}, TargetInfo{
                edk::attrs::TargetMask::Param,
                hLabel + " › 参数 " + VariableLabel(p),
                &h, owner, DiagnosticTargetKind::Parameter, h.id, h.assembly, p.id, static_cast<i32>(i)});
        }
        for (std::size_t i = 0; i < h.localVariables.size(); ++i) {
            const auto& l = h.localVariables[i];
            childTargets.emplace(std::pair{h.id, l.id}, TargetInfo{
                edk::attrs::TargetMask::Local,
                hLabel + " › 局部变量 " + VariableLabel(l),
                &h, owner, DiagnosticTargetKind::LocalVariable, h.id, h.assembly, l.id, static_cast<i32>(i)});
        }
    }

    // 汇总内置 Schema + 支持库 NasGetAttrSchema(1040)
    std::vector<edk::attrs::AttrSchemaView> schemas;
    const auto builtins = edk::attrs::builtin_attr_schemas();
    schemas.reserve(builtins.size() + librarySchemas.size() + 1u);
    for (const auto& item : builtins)
        schemas.push_back(edk::attrs::AttrSchemaView::from_item(item));
    bool hasInternetRoute = false;
    bool hasPatch = false;
    for (const auto& ls : librarySchemas) {
        if (ls.name == "GET" || ls.name == "请求路由") hasInternetRoute = true;
        if (edk::attrs::ascii_iequals(ls.name, "PATCH")) hasPatch = true;
        schemas.push_back(edk::attrs::AttrSchemaView{
            ls.name, ls.alias, ls.defaultValue, ls.enumOptions,
            ls.targetMask, ls.valueKind, ls.flags});
    }
    if (hasInternetRoute && !hasPatch) {
        schemas.push_back(edk::attrs::AttrSchemaView{
            "PATCH", {}, "/", {},
            edk::attrs::Raw(edk::attrs::TargetMask::Handler),
            static_cast<u8>(edk::attrs::ValueKind::RoutePath),
            edk::attrs::Raw(edk::attrs::SchemaFlags::Repeatable)});
    }

    auto findSchema = [&](std::string_view name) -> const edk::attrs::AttrSchemaView* {
        for (const auto& s : schemas) {
            if (edk::attrs::matches_attr_name(s.name, s.alias, name))
                return &s;
        }
        return nullptr;
    };

    auto handlerIsAsync = [&](const program::Handler& h) -> bool {
        auto checkScope = [&](u32 ownerId) -> std::optional<bool> {
            for (const auto* ea : attributes->FindForTarget(h.id, ownerId)) {
                if (edk::attrs::matches_attr_name("异步", "async", ea->name)) {
                    const auto parsed = edk::attrs::try_parse_bool_attr_value(ea->value, true);
                    if (parsed) return *parsed;
                }
            }
            return std::nullopt;
        };
        if (auto v = checkScope(0u)) return *v;
        if (auto v = checkScope(h.assembly)) return *v;
        return false;
    };

    auto handlerIsFallible = [&](const program::Handler& h) -> bool {
        auto checkScope = [&](u32 ownerId) -> std::optional<bool> {
            for (const auto* ea : attributes->FindForTarget(h.id, ownerId)) {
                if (edk::attrs::matches_attr_name("可错误", "fallible", ea->name)) {
                    const auto parsed = edk::attrs::try_parse_bool_attr_value(ea->value, true);
                    if (parsed) return *parsed;
                }
            }
            return std::nullopt;
        };
        if (auto v = checkScope(0u)) return *v;
        if (auto v = checkScope(h.assembly)) return *v;
        return false;
    };

    auto makeDiag = [&](Severity sev, std::string code, const TargetInfo& ti, std::string msg) {
        Diagnostic d = (sev == Severity::Warning)
            ? Warning(std::move(code), ti.where, std::move(msg))
            : Error(std::move(code), ti.where, std::move(msg));
        d.targetKind = ti.diagKind;
        d.handlerId = ti.handlerId;
        d.ownerId = ti.ownerId;
        d.itemId = ti.targetId;
        d.itemIndex = ti.itemIndex;
        diagnostics.push_back(std::move(d));
    };

    // 去重键：(canonicalOwnerId, targetId, canonicalSchemaName)
    std::set<std::tuple<u32, u32, std::string>> seenNonRepeatable;
    std::set<u32> timerRootSet;

    for (const auto& ea : attributes->entries) {
        const TargetInfo* ti = nullptr;
        if (ea.ownerId != 0u) {
            if (auto it = childTargets.find({ea.ownerId, ea.targetId}); it != childTargets.end())
                ti = &it->second;
        }
        if (!ti) {
            if (auto it = topTargets.find(ea.targetId); it != topTargets.end()) {
                // 顶层声明要求 ownerId == 0，或子程序兼容 ownerId == h.assembly
                if (ea.ownerId == 0u || (it->second.handler && ea.ownerId == it->second.handler->assembly))
                    ti = &it->second;
            }
        }
        if (!ti)
            continue;  // 已被条件编译/隐藏模块摘除的声明，跳过

        const edk::attrs::TargetMask actualMask =
            ti->mask != edk::attrs::TargetMask::None ? ti->mask : AttrKindToTargetMask(ea.targetKind);

        const std::string_view normName = edk::attrs::normalize_attr_name(ea.name);
        if (normName.empty()) {
            makeDiag(Severity::Error, "10240", *ti, "扩展属性缺少属性名称。");
            continue;
        }

        const auto* schema = findSchema(normName);
        if (!schema) {
            makeDiag(Severity::Warning, kExtendedAttrWarning, *ti,
                     "未知扩展属性“@" + std::string(normName) + "”，请确认属性名是否拼写正确。");
            continue;
        }

        const u32 canonicalOwner = IsTopLevelTargetMask(actualMask) ? 0u : ea.ownerId;
        if (!edk::attrs::HasSchemaFlag(schema->flags, edk::attrs::SchemaFlags::Repeatable)) {
            if (!seenNonRepeatable.emplace(canonicalOwner, ea.targetId, std::string(schema->name)).second) {
                makeDiag(Severity::Error, "10242", *ti,
                         "扩展属性“@" + std::string(schema->name) + "”在同一声明上重复定义。");
            }
        }

        const auto targetRes = edk::attrs::validate_attr_target(*schema, actualMask);
        if (!targetRes.ok) {
            makeDiag(Severity::Error, "10241", *ti, targetRes.message);
            continue;
        }

        if (schema->name == "定时执行" && ti->handler != nullptr) {
            const auto& h = *ti->handler;
            if (!ti->ownerAssembly || ti->ownerAssembly->IsClass()) {
                makeDiag(Severity::Error, "10230", *ti,
                         "@定时执行 只能标记普通程序集或窗口程序集中的无参子程序，不能用于类方法：" + h.name);
                continue;
            }
            if (!edk::attrs::try_parse_int_attr_value(ea.value, /*require_positive=*/true)) {
                makeDiag(Severity::Error, "10231", *ti,
                         "@定时执行 的间隔毫秒数必须为正整数：" + h.name);
                continue;
            }
            if (!h.argumentVariables.empty()) {
                makeDiag(Severity::Error, "10232", *ti,
                         "@定时执行 子程序不能有参数：" + h.name);
                continue;
            }
            if (h.resultType != 0u && h.resultType != edk::abi::sdt_bool) {
                makeDiag(Severity::Error, "10233", *ti,
                         "@定时执行 子程序返回值仅支持留空或逻辑型（返回假自动停止）：" + h.name);
                continue;
            }
            if (handlerIsFallible(h)) {
                makeDiag(Severity::Error, "10234", *ti,
                         "@定时执行 子程序不支持直接标记 @可错误，请在子程序内使用 .尝试/.出错 块：" + h.name);
                continue;
            }
            if (outAutoTimerRoots && timerRootSet.insert(h.id).second)
                outAutoTimerRoots->push_back(h.id);
            continue;
        }

        const auto valueRes = edk::attrs::validate_attr_value(*schema, ea.value);
        if (!valueRes.ok) {
            makeDiag(Severity::Error, "10243", *ti, valueRes.message);
            continue;
        }

        if (schema->name == "调用约定" && ti->handler != nullptr) {
            const auto& h = *ti->handler;
            if (ti->ownerAssembly && ti->ownerAssembly->IsClass()) {
                makeDiag(Severity::Error, "10250", *ti,
                         "@调用约定 不能用于类方法，仅支持普通程序集/窗口程序集子程序或 DLL 命令：" + h.name);
                continue;
            }
            if (handlerIsAsync(h)) {
                makeDiag(Severity::Error, "10251", *ti,
                         "@调用约定 不能与 @异步 组合使用：" + h.name);
                continue;
            }
            if (handlerIsFallible(h)) {
                makeDiag(Severity::Error, "10252", *ti,
                         "@调用约定 不能与 @可错误 组合使用：" + h.name);
                continue;
            }
        }

        if (schema->name == "边界编码") {
            const auto enc = edk::attrs::try_parse_boundary_encoding(
                ea.value, edk::attrs::BoundaryEncoding::Utf8);
            if (enc && *enc != edk::attrs::BoundaryEncoding::Utf8) {
                if (!isWindowsTarget) {
                    const std::string_view trimmed = edk::attrs::trim_attr_ws(edk::attrs::strip_attr_quotes(ea.value));
                    makeDiag(Severity::Error, "10244", *ti,
                             "扩展属性“@边界编码 = " + std::string(trimmed) +
                             "”仅支持 Windows 目标平台，非 Windows 平台仅支持 UTF-8。");
                    continue;
                }
                if (actualMask == edk::attrs::TargetMask::Handler && ti->handler != nullptr) {
                    const auto& h = *ti->handler;
                    if (handlerIsAsync(h)) {
                        makeDiag(Severity::Error, "10245", *ti,
                                 "@边界编码（非 UTF-8）不能与 @异步 组合使用：" + h.name);
                        continue;
                    }
                    if (handlerIsFallible(h)) {
                        makeDiag(Severity::Error, "10245", *ti,
                                 "@边界编码（非 UTF-8）不能与 @可错误 组合使用：" + h.name);
                        continue;
                    }
                    for (const auto& p : h.argumentVariables) {
                        if (p.type == edk::abi::sdt_all && (!(p.flags & 2u) || (p.flags & 8u) || p.dimensions != 0u)) {
                            makeDiag(Severity::Error, "10249", *ti,
                                     "@边界编码（非 UTF-8）纯置入代码子程序“" + h.name + "”的参数“" + p.name +
                                     "”为按值或数组通用型（置入代码下无运行期类型标签，无法安全转码），请改用参考通用型或明确文本型。");
                        }
                    }

                    const bool isUtf16 = (*enc == edk::attrs::BoundaryEncoding::Utf16);
                    auto isSdkType = [](u32 type) -> bool {
                        if (type == 0u || (type & 0x80000000u) != 0u) return false;
                        const u32 kb = edk::ids::KindByte(type);
                        if (kb == 0x41u || edk::ids::AssemblyKindOf(type) == edk::ids::AssemblyKind::Class)
                            return false;
                        const u32 libSlot1 = (type & ~0x20000000u) >> 16;
                        const u32 ord = type & 0xFFFFu;
                        return libSlot1 >= 1u && ord >= 1u;
                    };
                    (void)findLibraryTypeState;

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
                            makeDiag(Severity::Error, "10248", *ti,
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
                                                    makeDiag(Severity::Error, "10247", *ti,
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
                                                    makeDiag(Severity::Error, "10247", *ti,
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
                                                    makeDiag(Severity::Error, "10247", *ti,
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
                                                    makeDiag(Severity::Error, "10247", *ti,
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
                                                makeDiag(Severity::Error, "10247", *ti,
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
                            makeDiag(Severity::Error, "10247", *ti,
                                     "@边界编码（非 UTF-8）纯置入代码子程序“" + h.name +
                                     "”禁止调用运行时核心库命令：" + cname + "。");
                            return;
                        }
                        if (callLib == 0xFFFEu) {
                            if (!reportedBadCalls.emplace(callLib, callCmd).second) return;
                            const auto* callee = model.FindHandler(callCmd);
                            const std::string cname = (callee && !callee->name.empty()) ? callee->name : HexId(callCmd);
                            makeDiag(Severity::Error, "10247", *ti,
                                     "@边界编码（非 UTF-8）纯置入代码子程序“" + h.name +
                                     "”禁止调用其他子程序：" + cname + "。");
                            return;
                        }
                        if (callLib == 0xFFFDu) {
                            if (!reportedBadCalls.emplace(callLib, callCmd).second) return;
                            const auto dit = std::ranges::find(model.dllCommands, callCmd, &program::DllCommand::id);
                            const std::string cname = (dit != model.dllCommands.end() && !dit->name.empty())
                                ? dit->name : HexId(callCmd);
                            makeDiag(Severity::Error, "10247", *ti,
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
                        makeDiag(Severity::Error, "10247", *ti,
                                 "@边界编码（非 UTF-8）纯置入代码子程序“" + h.name +
                                 "”禁止调用外部支持库命令：" + cname + "。");
                    };

                    auto checkUnitId = [&](u32 id) -> bool {
                        if (auto uit = formUnits.find(id); uit != formUnits.end()) {
                            if (reportedBadUnits.insert(id).second) {
                                makeDiag(Severity::Error, "10248", *ti,
                                         "@边界编码（非 UTF-8）纯置入代码子程序“" + h.name +
                                         "”禁止读写窗体或控件属性：" + uit->second + "。");
                            }
                            return true;
                        }
                        const u32 kb = edk::ids::KindByte(id);
                        if (kb == 0x52u || kb == 0x06u || kb == 0x16u) {
                            if (reportedBadUnits.insert(id).second) {
                                makeDiag(Severity::Error, "10248", *ti,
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
                                    makeDiag(Severity::Error, "10248", *ti,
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
                                        makeDiag(Severity::Error, "10247", *ti,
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
                                        makeDiag(Severity::Error, "10247", *ti,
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
                                        makeDiag(Severity::Error, "10248", *ti,
                                                 "@边界编码（非 UTF-8）纯置入代码子程序“" + h.name +
                                                 "”禁止读写窗体、控件或支持库对象属性：" + HexId(sdkOwner) + "。");
                                    }
                                } else if (auto vit = extTextVars.find(acc.id); vit != extTextVars.end()) {
                                    if (reportedBadVars.insert(acc.id).second) {
                                        makeDiag(Severity::Error, "10248", *ti,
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
                        makeDiag(Severity::Error, "10246", *ti,
                                 "子程序“" + h.name + "”标注了非 UTF-8 的 @边界编码，必须包含至少 1 处「置入代码」（仅限纯汇编叶子子程序）。");
                    }
                }
            }
        }
    }

    return diagnostics;
}

CheckResult CheckProgram(const ProgramModel& model, text::Charset charset,
                         const eobjparse::sections::ProgramResource* resource,
                         const eobjparse::sections::LostProgram* savedNames,
                         const eobjparse::sections::ModuleRecords* modules,
                         const eobjparse::sections::PackageInfo* packages,
                         const project::ModuleLoadResult* loadedModules,
                         const LibraryCommandLookup& findLibraryCommand,
                         const LibraryTypeStateLookup& findLibraryTypeState,
                         const eobjparse::sections::SystemInfo* systemInfo, const LibraryNameLookup& findLibraryName,
                         const projection::Input* compileInput,
                         bool isEPackage, bool targetPointer64,
                         const program::SourceIndex* sourceIndex,
                         bool checkDeadLoop) {
    projection::Input defaults;
    defaults.program = &model;
    defaults.resource = resource;
    defaults.systemInfo = systemInfo;
    if (!compileInput) compileInput = &defaults;
    CheckResult result;
    result.targetPointer64 = targetPointer64;
    const eobjparse::sections::CompileConditions noConditions;
    result.diagnostics = DeclarationWarnings(model, charset,
        compileInput->compileConditions ? *compileInput->compileConditions : noConditions);
    const bool isWindowsTarget = !compileInput->compileConditions ||
        !compileInput->compileConditions->target ||
        compileInput->compileConditions->target->windows();
    for (auto& d : CheckExtendedAttributes(model, compileInput->extendedAttributes, charset,
                                           compileInput->libraryAttrSchemas, isWindowsTarget, nullptr,
                                           resource, findLibraryCommand, findLibraryTypeState))
        result.diagnostics.push_back(std::move(d));
    auto argumentInput = *compileInput;
    argumentInput.program = &model;
    argumentInput.resource = resource;
    argumentInput.systemInfo = systemInfo;
    if (findLibraryCommand) argumentInput.findLibraryCommand = findLibraryCommand;
    project::Reachability reach;
    for (auto& error : CollectRequiredCallArguments(argumentInput, charset, modules, packages, reach)) {
        const auto* handler = model.FindHandler(error.handlerId);
        const auto* loc = program::ResolveStatementLocation(
            error.handlerId, error.statementOffset, sourceIndex, compileInput->sourceMap);
        const std::string where = loc
            ? ("子程序 " + Quote(handler->name) + " " + loc->format())
            : ("子程序 " + Quote(handler->name) + " 语句 " + HexId(error.statementOffset));
        auto diag = Error(std::to_string(error.code), where, std::move(error.message));
        diag.targetKind = DiagnosticTargetKind::Statement;
        diag.handlerId = error.handlerId;
        diag.statementOffset = error.statementOffset;
        result.diagnostics.push_back(std::move(diag));
    }
    const auto dllRecords = CheckDllDeclarations(model, findLibraryTypeState, result);
    result.assemblies = model.assemblies.size();
    CheckRecordDeclarations(model, charset, modules, result);
    CheckClassSignatures(model, modules, result);

    Scope global;
    for (const auto& dataType : model.dataTypes)
        AddGlobal(global, {dataType.id, SymbolKind::Type, dataType.name, 0}, result.diagnostics,
                  "全局");
    for (const auto& assembly : model.assemblies) {
        AddGlobal(global, {assembly.id, SymbolKind::Assembly, assembly.name, 0},
                  result.diagnostics, "全局");
        for (const auto& variable : assembly.variableList)
            CheckArrayDeclaration(variable.arrayBounds, false,
                "程序集 " + Quote(assembly.name) + " › 变量 " + VariableLabel(variable), result);
    }
    for (const auto& variable : model.globals) {
        AddGlobal(global, {variable.id, SymbolKind::Global, variable.name, variable.type, variable.dimensions != 0, 0, false, variable.dimensions},
                  result.diagnostics, "全局变量");
        CheckArrayDeclaration(variable.arrayBounds, false, "全局变量 " + VariableLabel(variable), result);
    }
    // 名字表：声明在模块/其它工程，id 已知、类型未知。
    if (savedNames)
        for (const auto& entry : savedNames->savedNames)
            global.Add({entry.id, SymbolKind::External, entry.name, 0},
                       /*allowDuplicateName=*/true);

    std::unordered_set<u32> eventHandlers;
    if (resource) {
        const auto events = project::ResolveEventHandlers(model, *resource);
        for (const auto& binding : events.bindings)
            eventHandlers.insert(binding.handlerId);
        eventHandlers.insert(events.unresolved.begin(), events.unresolved.end());
    }
    std::vector<PendingCallbackDiagnostic> callbackDiagnostics;
    std::unordered_set<u32> invalidHandlers;
    for (const auto& handler : model.handlers) {
        const auto before = result.diagnostics.size();
        ++result.handlers;
        const auto* assembly = model.FindAssembly(handler.assembly);
        const std::string assemblyName = assembly ? assembly->name : "(未归属程序集)";
        const std::string handlerWhere =
            "程序集 " + Quote(assemblyName) + " › 子程序 " + Quote(handler.name);
        const bool externalPackage = packages && result.handlers - 1 < packages->packageNames.size() &&
            !packages->packageNames[result.handlers - 1].empty();
        if (externalPackage && (handler.flags & 8) &&
            (!systemInfo || (systemInfo->target != eobjparse::sections::CompileTarget::WindowsModule &&
                             systemInfo->target != eobjparse::sections::CompileTarget::LinuxModule)))
            result.diagnostics.push_back(Error("10149", handlerWhere,
                "除非在编译易模块时，被公开子程序不能位于其它易包中"));

        Scope assemblyScope(&global);
        if (assembly)
            for (const auto& variable : assembly->variableList)
                assemblyScope.Add({variable.id, SymbolKind::AssemblyVariable, variable.name,
                                   variable.type, variable.dimensions != 0, 0, false, variable.dimensions});

        const bool emitsCode = !externalPackage &&
            (!systemInfo || !std::ranges::contains(reach.unreachable, handler.id));
        Scope handlerScope(&assemblyScope, assembly && assembly->IsClass(),
                           systemInfo && emitsCode);
        u32 parameterIndex = 0;
        const auto addLocal = [&](const program::Variable& variable, SymbolKind kind) {
            const char* group = kind == SymbolKind::Parameter ? "参数 " : "局部变量 ";
            CheckArrayDeclaration(variable.arrayBounds, false,
                handlerWhere + " › " + group + VariableLabel(variable), result);
            const bool array = variable.dimensions != 0 ||
                (kind == SymbolKind::Parameter && (variable.flags & 8) != 0);
            if (handlerScope.HasProjectContext() && (variable.type & 0xf0000000u) == 0x40000000u &&
                !IsKnownType(model, modules, loadedModules, variable.type))
                result.diagnostics.push_back(Error("10001", handlerWhere, "指定数据类型名称未找到。"));
            const auto index = kind == SymbolKind::Parameter ? ++parameterIndex : 0;
            if (handlerScope.Add({variable.id, kind, variable.name, variable.type, array,
                                  index, (variable.flags & 4) != 0, variable.dimensions}))
                return;
            const auto* named = variable.name.empty() ? nullptr : handlerScope.FindByName(variable.name);
            if (named && named->kind != kind &&
                handlerScope.Add({variable.id, kind, variable.name, variable.type, array,
                                  index, (variable.flags & 4) != 0, variable.dimensions}, true))
                return;
            if (named && named->kind == kind) {
                const bool parameter = named->kind == SymbolKind::Parameter;
                result.diagnostics.push_back(Error(parameter ? "10137" : "10138", handlerWhere,
                    "发现子程序参数或局部变量名称“" + std::string(variable.name.c_str()) +
                    (parameter ? "”与子程序另一参数重名。" : "”与子程序另一局部变量重名。")));
                return;
            }
            result.diagnostics.push_back(Error("D1002", handlerWhere, "重复定义：" + VariableLabel(variable)));
        };
        for (const auto& variable : handler.argumentVariables)
            addLocal(variable, SymbolKind::Parameter);
        for (const auto& variable : handler.localVariables)
            addLocal(variable, SymbolKind::Local);

        CheckStatements(model, handler, handlerScope, resource, modules, loadedModules,
                        assemblyName, charset, result, findLibraryCommand, dllRecords,
                        emitsCode,
                        (handler.flags & 4u) || eventHandlers.contains(handler.id), systemInfo != nullptr,
                        callbackDiagnostics, findLibraryName, {&handler, assembly, compileInput, handlerWhere},
                        sourceIndex, checkDeadLoop);

        // 未使用的声明不参与代码生成：类型未定义时只给警告。
        const auto warnUnused = [&](const char* kind, const program::Variable& variable) {
            if (handlerScope.HasProjectContext() && (variable.type & 0xf0000000u) == 0x40000000u)
                return;
            if (variable.type == 0 || IsKnownType(model, modules, loadedModules, variable.type) ||
                result.usedIds.count(variable.id) != 0 ||
                !result.warnedUnusedIds.insert(variable.id).second)
                return;
            result.diagnostics.push_back(Warning(
                "D1003", handlerWhere,
                std::string(kind) + " " + VariableLabel(variable) + " 的类型未定义 " +
                    HexId(variable.type) + "（未使用，仅警告）"));
        };
        for (const auto& variable : handler.argumentVariables)
            warnUnused("参数", variable);
        for (const auto& variable : handler.localVariables)
            warnUnused("局部变量", variable);

        // 结构可疑的记录：原版 IDE 对这类数据可能直接崩溃（实测 环形进度条_EXUI.e）。
        const auto warnSuspicious = [&](const char* kind, const program::Variable& variable) {
            if (!variable.suspiciousRecord ||
                !result.reportedSuspiciousIds.insert(variable.id).second)
                return;
            result.diagnostics.push_back(Error(
                "D1020", handlerWhere,
                std::string(kind) + " " + VariableLabel(variable) + " 的记录结构损坏（类型 " +
                    HexId(variable.type) + "，维数 " + std::to_string(variable.dimensions) +
                    "，记录 " + std::to_string(variable.recordBytes) +
                    " 字节）；原版 IDE 打开此工程会崩溃，无法编译"));
        };
        for (const auto& variable : handler.argumentVariables)
            warnSuspicious("参数", variable);
        for (const auto& variable : handler.localVariables)
            warnSuspicious("局部变量", variable);
        if (std::ranges::any_of(std::span(result.diagnostics).subspan(before), [](const auto& diagnostic) {
                return diagnostic.severity == Severity::Error;
            }))
            invalidHandlers.insert(handler.id);
    }
    // 生成回调包装前，原版先编译目标过程。过程本身的错误优先。
    for (auto& pending : callbackDiagnostics)
        if (!invalidHandlers.contains(pending.target))
            result.diagnostics.push_back(std::move(pending.diagnostic));

    const auto* conditions = compileInput->compileConditions;
    const auto abi = isEPackage ? ExportAbi::EasyPackage :
        (conditions && conditions->target && conditions->target->android()) ? ExportAbi::AndroidLibrary : ExportAbi::WindowsDll;
    for (auto& diagnostic : CheckDllExportSignatures(
             model, systemInfo, compileInput ? compileInput->userInfo : nullptr, packages, abi))
        result.diagnostics.push_back(std::move(diagnostic));

    // 全局变量同理：整个工程都没读过，就只警告。
    for (const auto& variable : model.globals)
        if (variable.type != 0 && !IsKnownType(model, modules, loadedModules, variable.type) &&
            result.usedIds.count(variable.id) == 0 &&
            result.warnedUnusedIds.insert(variable.id).second)
            result.diagnostics.push_back(Warning(
                "D1003", "全局变量 " + VariableLabel(variable),
                "类型未定义 " + HexId(variable.type) + "（未使用，仅警告）"));
    return result;
}

}  // namespace easyc::semantics
