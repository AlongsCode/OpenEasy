#include "checker_internal.hpp"

#include <algorithm>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "easyc/program/declarations.hpp"
#include "easyc/util/reader.hpp"
#include "edk/abi.hpp"
#include "edk/runtime_identity.hpp"

namespace easyc::semantics::detail {

namespace {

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

std::span<const program::Variable> ClassDeclaredParameters(const ProgramModel& model, const Handler& handler) {
    std::span<const program::Variable> parameters = handler.argumentVariables;
    // 模块合并可能为模块代码补上原本隐含的接收者。
    if (model.FindHandlerIdMap(handler.id) && !parameters.empty() && parameters.front().type == handler.assembly &&
        std::string_view(parameters.front().name.c_str()) == "_自身")
        parameters = parameters.subspan(1);
    return parameters;
}

}  // namespace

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

void AddGlobal(Scope& global, Symbol symbol, std::vector<Diagnostic>& diagnostics,
               const std::string& where) {
    if (symbol.id == 0)
        return;  // 记录缺 id，没有可解析的引用形式
    const std::string label = VariableLabel(symbol);
    if (!global.Add(std::move(symbol), /*allowDuplicateName=*/true))
        diagnostics.push_back(Error("D1002", where, "重复定义：" + label));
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
    const auto hasJsonMember = [&](auto&& visit, u32 type, std::set<u32>& visiting) -> bool {
        const auto record = std::ranges::find(model.dataTypes, type, &program::DataType::id);
        if (record == model.dataTypes.end() || !visiting.insert(type).second)
            return false;
        const auto fields = program::ReadDeclarations(record->membersRaw, record->memberCount, "记录成员");
        if (fields) {
            for (const auto& field : *fields) {
                if (field.body.size() < 4)
                    continue;
                const u32 member = ReadU32At(field.body, 0);
                if (member == edk::abi::kJsonDataType || visit(visit, member, visiting)) {
                    visiting.erase(type);
                    return true;
                }
            }
        } else {
            for (const auto& field : record->memberList) {
                if (field.type == edk::abi::kJsonDataType || visit(visit, field.type, visiting)) {
                    visiting.erase(type);
                    return true;
                }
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
            if ((*params)[index].body.size() < 4)
                continue;
            const u32 type = ReadU32At((*params)[index].body, 0);
            if (type == edk::abi::kJsonDataType) {
                result.diagnostics.push_back(Error("10057", where + " › 参数 " + std::to_string(index + 1),
                    "DLL命令参数的数据类型不能为 JSON。"));
                continue;
            }
            std::set<u32> visitingJson;
            if (hasJsonMember(hasJsonMember, type, visitingJson)) {
                result.diagnostics.push_back(Error("10053", where + " › 参数 " + std::to_string(index + 1),
                    "DLL命令参数的数据类型中不能包含 JSON 成员。"));
                continue;
            }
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

void CheckArrayDeclaration(std::span<const u32> bounds, bool recordMember,
                           const std::string& where, CheckResult& result,
                           DiagnosticTargetKind targetKind,
                           u32 ownerId, u32 itemId, i32 itemIndex) {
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

}  // namespace easyc::semantics::detail

namespace easyc::semantics {

using namespace detail;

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

}  // namespace easyc::semantics
