#include "easyc/program/declarations.hpp"
#include "easyc/project/module_merge.hpp"

#include <algorithm>
#include <cstdio>
#include <optional>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "edk/ids.hpp"
#include "easyc/util/reader.hpp"
#include "easyc/program/calls.hpp"
#include "easyc/program/decode.hpp"
#include "easyc/program/remap.hpp"
#include "eobjparse/sections/program.hpp"
#include <eobjparse/library_identity.hpp>
#include "eobjparse/sections/initial_modules.hpp"

namespace easyc::project {

namespace {

using program::Assembly;
using program::DataType;
using program::DllCommand;
using program::GlobalVariable;
using program::Handler;

// 0x0C 区间分类 → 声明集合（原版 module_import.cpp:1369-1405 的 switch）。
std::optional<ModuleDeclKind> KindOfCategory(u32 category) {
    switch (category) {
        case 1: return ModuleDeclKind::DataType;
        case 4: return ModuleDeclKind::Handler;
        case 5: return ModuleDeclKind::Global;
        case 8: return ModuleDeclKind::Constant;
        case 9: return ModuleDeclKind::Assembly;
        case 10: return ModuleDeclKind::DllCommand;
        default: return std::nullopt;
    }
}

u32 CategoryOf(u32 id) { return (id >> 24) & 0x0Fu; }
u32 Low24Of(u32 id) { return id & edk::ids::kLow24Mask; }

bool InRange(u32 id, u32 rangeId, u32 count) {
    if (CategoryOf(id) != CategoryOf(rangeId))
        return false;
    const u32 low = Low24Of(id);
    const u32 start = Low24Of(rangeId);
    return low >= start && low - start < count;
}

std::string Hex(u32 value) {
    char buffer[16] = {};
    std::snprintf(buffer, sizeof(buffer), "0x%08X", value);
    return buffer;
}

// 无名声明（类/数据类型）的配对键：原版用 "<module class %08X>"（module_import.cpp:1429-1435）。
std::string ClassKey(const Assembly& assembly) {
    return assembly.name.empty() ? "<module class " + Hex(assembly.id) + ">" : assembly.name;
}

// 嵌套编译或剔除符号表的 .ec 会清空类程序集的 name，仅在 remark 中留下 "_-@M<类名>"；
// "_-@M<EPK_...>" 属于易包标记而非类名，需排除。
std::string_view ExtractStrippedModuleName(std::string_view remark) {
    constexpr std::string_view kPrefix = "_-@M<";
    const auto pos = remark.find(kPrefix);
    if (pos == std::string_view::npos)
        return {};
    const auto start = pos + kPrefix.size();
    const auto end = remark.find('>', start);
    if (end == std::string_view::npos || end <= start)
        return {};
    const auto name = remark.substr(start, end - start);
    if (name.starts_with("EPK_"))
        return {};
    return name;
}

// 宿主里被 0x0C 区间覆盖的签名声明。
struct HostSignatures {
    std::vector<const Handler*> handlers;
    std::vector<const Assembly*> assemblies;
    std::vector<const DataType*> dataTypes;
    std::vector<const GlobalVariable*> globals;
    std::vector<const DllCommand*> dllCommands;
    std::vector<const eobjparse::sections::ResourceConstant*> constants;
    std::size_t covered = 0;  // 区间覆盖的声明数（找不到具体记录时按区间计数）
};

// 按类别从一个区间里摘出宿主签名声明；返回摘到的条数。
template <typename T>
std::size_t CollectRange(const std::vector<T>& rows, u32 kindByte, u32 rangeId, u32 count,
                         std::vector<const T*>& out) {
    std::size_t found = 0;
    for (const auto& row : rows) {
        if (CategoryOf(row.id) == kindByte && InRange(row.id, rangeId, count)) {
            out.push_back(&row);
            ++found;
        }
    }
    return found;
}

HostSignatures CollectHostSignatures(const program::ProgramModel& host,
                                     const eobjparse::sections::ProgramResource* hostResource,
                                     const eobjparse::sections::ModuleRecord& record,
                                     std::vector<Diagnostic>& problems) {
    HostSignatures signatures;
    for (const auto& range : record.ranges) {
        const auto kind = KindOfCategory(CategoryOf(range.id));
        if (!kind) {
            signatures.covered += range.count;
            problems.push_back(MakeError(
                "M0101", "易模块记录段：区间 " + Hex(range.id) + " 的声明类别 " +
                             std::to_string(CategoryOf(range.id)) + " 不认识（" +
                             std::to_string(range.count) + " 个 id）"));
            continue;
        }
        std::size_t found = 0;
        switch (*kind) {
            case ModuleDeclKind::Handler:
                found = CollectRange(host.handlers, CategoryOf(range.id), range.id, range.count,
                                     signatures.handlers);
                break;
            case ModuleDeclKind::Assembly:
                found = CollectRange(host.assemblies, CategoryOf(range.id), range.id, range.count,
                                     signatures.assemblies);
                break;
            case ModuleDeclKind::DataType:
                found = CollectRange(host.dataTypes, CategoryOf(range.id), range.id, range.count,
                                     signatures.dataTypes);
                break;
            case ModuleDeclKind::Global:
                found = CollectRange(host.globals, CategoryOf(range.id), range.id, range.count,
                                     signatures.globals);
                break;
            case ModuleDeclKind::DllCommand:
                found = CollectRange(host.dllCommands, CategoryOf(range.id), range.id, range.count,
                                     signatures.dllCommands);
                break;
            case ModuleDeclKind::Constant:
                if (hostResource)
                    found = CollectRange(hostResource->constants, CategoryOf(range.id), range.id,
                                         range.count, signatures.constants);
                else
                    found = range.count;  // 没有资源模型：按区间计数，下面补诊断
                break;
            case ModuleDeclKind::AssemblyVariable:
                break;
        }
        signatures.covered += found;
        if (found != range.count) {
            problems.push_back(MakeError(
                "M0102", "易模块记录段：区间 " + Hex(range.id) + " 声明 " +
                             std::to_string(found) + " 条，与记录里的 " +
                             std::to_string(range.count) + " 条不一致"));
        }
    }
    return signatures;
}

struct ModuleContext {
    const eobjparse::sections::ModuleRecord* record = nullptr;
    const LoadedModule* loaded = nullptr;
    const program::ProgramModel* model = nullptr;
    const eobjparse::sections::ProgramResource* resource = nullptr;  // 指向 modules 里 LoadedModule::resource
    std::vector<const Assembly*> classes;
    std::vector<const GlobalVariable*> globals;
    HostSignatures hostSignatures;
};

std::size_t ModuleDeclarationCount(const ModuleContext& context) {
    std::size_t total = 0;
    if (context.model) {
        total += context.model->assemblies.size();
        total += context.model->handlers.size();
        total += context.model->dataTypes.size();
        total += context.model->globals.size();
        total += context.model->dllCommands.size();
    }
    if (context.resource)
        total += context.resource->constants.size();
    return total;
}

// 在模块的类继承链上找 (类, 名字) 的方法（原版 ModuleFindMethod，module_import.cpp:1179-1200）。
const Handler* FindModuleMethod(const program::ProgramModel& model,
                                const std::map<u32, const Assembly*>& assemblies, u32 owner,
                                const std::string& name, bool& ambiguous, int depth = 0) {
    if (depth > 64)
        return nullptr;  // 类继承成环：保守当找不到
    const Handler* found = nullptr;
    for (const auto& handler : model.handlers) {
        if (handler.assembly != owner || handler.name != name)
            continue;
        if (found) {
            ambiguous = true;
            return nullptr;
        }
        found = &handler;
    }
    if (found)
        return found;
    const auto assembly = assemblies.find(owner);
    if (assembly != assemblies.end()) {
        const u32 base = assembly->second->baseClass;
        if (base != 0 && base != 0xFFFFFFFFu)
            return FindModuleMethod(model, assemblies, base, name, ambiguous, depth + 1);
    }
    return nullptr;
}

// 类型 id 的签名比较：内置/库类型按 id 比，用户类型按宿主签名 → 模块类型的别名比。
bool SameSignatureType(u32 oldType, u32 newType, const std::map<u32, u32>& typeAliases) {
    if (oldType == newType)
        return true;
    const auto mapped = typeAliases.find(oldType);
    return mapped != typeAliases.end() && mapped->second == newType;
}

std::string TypeMismatchDetail(const Handler& old, const Handler& now,
                               const std::map<u32, u32>& typeAliases) {
    std::string detail;
    if (!SameSignatureType(old.resultType, now.resultType, typeAliases))
        detail = "返回类型 " + Hex(old.resultType) + " → " + Hex(now.resultType);
    if (old.argumentVariables.size() != now.argumentVariables.size()) {
        if (!detail.empty())
            detail += "；";
        detail += "参数 " + std::to_string(old.argumentVariables.size()) + " → " +
                  std::to_string(now.argumentVariables.size());
        return detail;
    }
    for (std::size_t index = 0; index < old.argumentVariables.size(); ++index) {
        const u32 before = old.argumentVariables[index].type;
        const u32 after = now.argumentVariables[index].type;
        if (!SameSignatureType(before, after, typeAliases)) {
            if (!detail.empty())
                detail += "；";
            detail += "参数" + std::to_string(index + 1) + " 类型 " + Hex(before) + " → " +
                      Hex(after);
        }
    }
    return detail;
}

void AppendAlias(ModuleMergeStats& stats, ModuleAlias alias) {
    stats.aliases.push_back(std::move(alias));
}

// Resolve against host signatures first, then use their already allocated module IDs.
void ReconnectSavedReferences(const program::ProgramModel& host, const eobjparse::sections::ProgramResource* resources,
                              const eobjparse::sections::LostProgram& names, text::Charset charset, program::IdMap& aliases) {
    using NameKey = std::pair<u32, std::string>;
    std::set<u32> live;
    std::map<NameKey, u32> named;
    const auto index = [&](const auto& declarations) {
        for (const auto& row : declarations) {
            live.insert(row.id);
            // The original walks the declaration table in order (including same-name constants).
            if (!row.name.empty())
                named.try_emplace(NameKey{edk::ids::KindByte(row.id), row.name.c_str()}, row.id);
        }
    };
    index(host.assemblies);
    index(host.dataTypes);
    if (resources)
        index(resources->constants);
    std::map<u32, const Assembly*> assemblies;
    for (const auto& assembly : host.assemblies)
        assemblies.emplace(assembly.id, &assembly);
    for (const auto& handler : host.handlers)
        live.insert(handler.id);

    program::IdMap signatureTypes;
    std::map<u32, std::string> methods;
    for (const auto& saved : names.savedNames) {
        if (saved.name.empty() || live.contains(saved.id))
            continue;
        const u32 kind = edk::ids::KindByte(saved.id);
        if (kind == 4) {
            methods.emplace(saved.id, saved.name);
            continue;
        }
        const auto it = named.find({kind, saved.name.c_str()});
        if (it != named.end() && it->second) {
            signatureTypes.Add(saved.id, it->second);
            aliases.Add(saved.id, aliases.Apply(it->second));
        }
    }
    if (methods.empty())
        return;
    const auto graph = program::BuildCallGraph(host, charset, program::BuildVariableIndex(host));
    const auto reconnect = [&](u32 id, u32 owner, bool explicitReceiver) {
        const auto name = methods.find(id);
        if (name == methods.end() || aliases.Contains(id))
            return;
        bool ambiguous = false;
        const Handler* target = FindModuleMethod(host, assemblies, signatureTypes.Apply(owner),
                                                 name->second, ambiguous);
        if (!target && !ambiguous && !explicitReceiver) {
            for (const auto& h : host.handlers) {
                if (edk::ids::AssemblyKindOf(h.assembly) == edk::ids::AssemblyKind::Class)
                    continue;
                if (std::string_view(h.name.c_str()) == name->second) {
                    if (target)
                        return;
                    target = &h;
                }
            }
        }
        if (target)
            aliases.Add(id, aliases.Apply(target->id));
    };
    for (const auto& call : graph.sites) {
        if (call.library == 0xfffe && methods.contains(call.command))
            reconnect(call.command, call.hasReceiver ? call.receiverType : host.FindHandler(call.caller)->assembly,
                      call.hasReceiver);
    }
    for (const auto& address : graph.addressTaken)
        reconnect(address.handlerId, host.FindHandler(address.owner)->assembly, false);
}

}  // namespace

std::string_view ModuleDeclKindName(ModuleDeclKind kind) {
    switch (kind) {
        case ModuleDeclKind::DataType: return "数据类型";
        case ModuleDeclKind::Handler: return "子程序";
        case ModuleDeclKind::Global: return "全局变量";
        case ModuleDeclKind::Constant: return "常量";
        case ModuleDeclKind::Assembly: return "程序集";
        case ModuleDeclKind::DllCommand: return "Dll 命令";
        case ModuleDeclKind::AssemblyVariable: return "类成员变量";
    }
    return "声明";
}

std::size_t ModuleMergeStats::Matched() const {
    return static_cast<std::size_t>(
        std::count_if(aliases.begin(), aliases.end(),
                      [](const ModuleAlias& alias) { return alias.moduleId != 0; }));
}

std::size_t ModuleMergeStats::Unmatched() const {
    return static_cast<std::size_t>(std::count_if(
        aliases.begin(), aliases.end(), [](const ModuleAlias& alias) {
            return alias.moduleId == 0 && !alias.ambiguous && !alias.container;
        }));
}

std::size_t ModuleMergeStats::Containers() const {
    return static_cast<std::size_t>(
        std::count_if(aliases.begin(), aliases.end(),
                      [](const ModuleAlias& alias) { return alias.container; }));
}

std::size_t ModuleMergeStats::Ambiguous() const {
    return static_cast<std::size_t>(
        std::count_if(aliases.begin(), aliases.end(),
                      [](const ModuleAlias& alias) { return alias.ambiguous; }));
}

std::size_t ModuleMergeStats::SignatureMismatches() const {
    return static_cast<std::size_t>(
        std::count_if(aliases.begin(), aliases.end(),
                      [](const ModuleAlias& alias) { return alias.signatureMismatch; }));
}

ModuleMergeReport AnalyzeModuleMerge(const program::ProgramModel& host,
                                     const eobjparse::sections::ProgramResource* hostResource,
                                     const eobjparse::sections::ModuleRecords& records,
                                     const ModuleLoadResult& modules, text::Charset /*charset*/) {
    ModuleMergeReport report;
    std::vector<ModuleContext> contexts;
    contexts.reserve(records.modules.size());

    for (std::size_t index = 0; index < records.modules.size(); ++index) {
        ModuleContext context;
        context.record = &records.modules[index];
        if (index < modules.modules.size()) {
            context.loaded = &modules.modules[index];
            if (modules.modules[index].loaded) {
                context.model = &modules.modules[index].model;
                // 模块资源段在 LoadModules 里已经读过（带窗体的模块：窗体/组件/菜单/常量）。
                if (modules.modules[index].resource)
                    context.resource = &*modules.modules[index].resource;
            }
        }
        contexts.push_back(std::move(context));
    }

    // 第一步：按 0x0C 区间把宿主签名声明摘出来（每个模块一份）。
    std::vector<Diagnostic> problems;
    for (auto& context : contexts)
        context.hostSignatures = CollectHostSignatures(host, hostResource, *context.record, problems);
    report.diagnostics = std::move(problems);

    // 预先建每个模块的查找结构。
    for (auto& context : contexts) {
        if (!context.model)
            continue;
        for (const auto& assembly : context.model->assemblies)
            if (assembly.IsClass())
                context.classes.push_back(&assembly);
        for (const auto& global : context.model->globals)
            context.globals.push_back(&global);
    }

    for (auto& context : contexts) {
        ModuleMergeStats stats;
        stats.name = context.record->name;
        stats.path = context.record->path;
        stats.loaded = context.model != nullptr;
        stats.hostSignatures = context.hostSignatures.covered;
        stats.moduleDeclarations = ModuleDeclarationCount(context);
        report.hostSignatures += stats.hostSignatures;
        if (context.loaded && !context.loaded->loaded)
            stats.error = context.loaded->error;

        std::map<u32, u32> assemblyAliases;
        std::map<u32, u32> typeAliases;

        if (!context.model) {
            // 模块没加载：宿主签名全部保留（未合并）。
            for (const auto* handler : context.hostSignatures.handlers)
                AppendAlias(stats, {ModuleDeclKind::Handler, handler->id, 0, handler->name,
                                    false, false, "模块未加载"});
            for (const auto* assembly : context.hostSignatures.assemblies)
                AppendAlias(stats, {ModuleDeclKind::Assembly, assembly->id, 0, assembly->name,
                                    false, false, "模块未加载"});
            for (const auto* type : context.hostSignatures.dataTypes)
                AppendAlias(stats, {ModuleDeclKind::DataType, type->id, 0, type->name, false,
                                    false, "模块未加载"});
            for (const auto* global : context.hostSignatures.globals)
                AppendAlias(stats, {ModuleDeclKind::Global, global->id, 0, global->name, false,
                                    false, "模块未加载"});
            for (const auto* command : context.hostSignatures.dllCommands)
                AppendAlias(stats, {ModuleDeclKind::DllCommand, command->id, 0, command->name,
                                    false, false, "模块未加载"});
            for (const auto* constant : context.hostSignatures.constants)
                AppendAlias(stats, {ModuleDeclKind::Constant, constant->id, 0, constant->name,
                                    false, false, "模块未加载"});
            report.unclaimed += stats.hostSignatures;
            report.modules.push_back(std::move(stats));
            continue;
        }

        const auto& module = *context.model;
        std::map<u32, const Assembly*> moduleAssemblies;
        for (const auto& assembly : module.assemblies)
            moduleAssemblies.emplace(assembly.id, &assembly);

        // 程序集：类按名字绑定，无名类按声明顺序配对；非类程序集是模块过程容器，不做别名。
        std::size_t unnamedClassCursor = 0;
        for (const auto* assembly : context.hostSignatures.assemblies) {
            const bool isClass = (assembly->id & 0xF0000000u) == 0x40000000u;
            if (!isClass) {
                ModuleAlias alias{ModuleDeclKind::Assembly, assembly->id, 0, assembly->name,
                                  false, false, "非类程序集：其过程按公开名绑定"};
                alias.container = true;
                AppendAlias(stats, std::move(alias));
                continue;
            }
            const Assembly* target = nullptr;
            bool ambiguous = false;
            if (!assembly->name.empty()) {
                for (const auto* candidate : context.classes) {
                    if (candidate->name != assembly->name)
                        continue;
                    if (target) {
                        ambiguous = true;
                        break;
                    }
                    target = candidate;
                }
                if (!target && !ambiguous) {
                    for (const auto* candidate : context.classes) {
                        if (!candidate->name.empty())
                            continue;
                        if (ExtractStrippedModuleName(candidate->remark) != assembly->name)
                            continue;
                        if (target) {
                            ambiguous = true;
                            break;
                        }
                        target = candidate;
                    }
                }
            } else {
                while (unnamedClassCursor < context.classes.size() &&
                       !context.classes[unnamedClassCursor]->name.empty())
                    ++unnamedClassCursor;
                if (unnamedClassCursor < context.classes.size())
                    target = context.classes[unnamedClassCursor++];
            }
            AppendAlias(stats, {ModuleDeclKind::Assembly, assembly->id,
                                target && !ambiguous ? target->id : 0, assembly->name, ambiguous,
                                false,
                                !target && !ambiguous ? "模块里找不到同名类" : std::string()});
            if (target && !ambiguous && assembly->id != 0)
                assemblyAliases[assembly->id] = target->id;
        }
        // 类成员变量：按名字在已绑定的模块类里找（原版 module_import.cpp:1479-1495）。
        for (const auto* assembly : context.hostSignatures.assemblies) {
            const auto owner = assemblyAliases.find(assembly->id);
            if (owner == assemblyAliases.end())
                continue;
            const Assembly* target = moduleAssemblies.find(owner->second) != moduleAssemblies.end()
                                         ? moduleAssemblies[owner->second]
                                         : nullptr;
            if (!target)
                continue;
            for (const auto& oldVariable : assembly->variableList) {
                u32 moduleId = 0;
                std::string detail = "模块类里找不到同名成员变量";
                for (const auto& variable : target->variableList) {
                    if (variable.name != oldVariable.name)
                        continue;
                    if (moduleId != 0) {
                        detail = "模块类里有重名成员变量";
                        moduleId = 0;
                        break;
                    }
                    moduleId = variable.id;
                    detail.clear();
                }
                AppendAlias(stats, {ModuleDeclKind::AssemblyVariable, oldVariable.id, moduleId,
                                    oldVariable.name, false, false, detail});
            }
        }

        // 数据类型：按名字；无名类型按声明顺序配对（原版 :1498-1534）。
        std::size_t unnamedTypeCursor = 0;
        for (const auto* type : context.hostSignatures.dataTypes) {
            u32 moduleId = 0;
            std::string detail;
            bool ambiguous = false;
            if (!type->name.empty()) {
                for (const auto& candidate : module.dataTypes) {
                    if (candidate.name != type->name)
                        continue;
                    if (moduleId != 0) {
                        ambiguous = true;
                        moduleId = 0;
                        break;
                    }
                    moduleId = candidate.id;
                }
                if (moduleId == 0 && !ambiguous)
                    detail = "模块里找不到同名数据类型";
            } else {
                while (unnamedTypeCursor < module.dataTypes.size() &&
                       !module.dataTypes[unnamedTypeCursor].name.empty())
                    ++unnamedTypeCursor;
                if (unnamedTypeCursor < module.dataTypes.size())
                    moduleId = module.dataTypes[unnamedTypeCursor++].id;
                else
                    detail = "模块里没有可配对的无名数据类型";
            }
            AppendAlias(stats, {ModuleDeclKind::DataType, type->id, moduleId, type->name,
                                ambiguous, false, detail});
            if (moduleId != 0)
                typeAliases[type->id] = moduleId;
        }

        // 类型 id 的签名比较：数据类型别名 + 类程序集别名（类类型也是合法的返回/参数类型）。
        std::map<u32, u32> signatureAliases = assemblyAliases;
        signatureAliases.insert(typeAliases.begin(), typeAliases.end());

        // 子程序：模块过程按公开名；类方法按映射后的类+名字（原版 :1535-1565）。
        std::map<u32, const Assembly*> hostAssemblies;
        for (const auto* assembly : context.hostSignatures.assemblies)
            hostAssemblies[assembly->id] = assembly;
        for (const auto* handler : context.hostSignatures.handlers) {
            const Handler* target = nullptr;
            std::string detail;
            bool ambiguous = false;
            const auto hostAssembly = hostAssemblies.find(handler->assembly);
            const bool classMethod =
                hostAssembly != hostAssemblies.end() &&
                (hostAssembly->second->id & 0xF0000000u) == 0x40000000u;
            if (classMethod) {
                const auto owner = assemblyAliases.find(handler->assembly);
                if (owner == assemblyAliases.end())
                    detail = "所属类未绑定";
                else
                    target = FindModuleMethod(module, moduleAssemblies, owner->second,
                                              handler->name, ambiguous);
                if (!target && !ambiguous && detail.empty())
                    detail = "模块类（含基类）里找不到同名方法";
            } else {
                std::vector<const Handler*> candidates;
                for (const auto& candidate : module.handlers) {
                    if (!candidate.IsPublic() || candidate.name != handler->name)
                        continue;
                    if (candidate.assembly != 0 &&
                        (candidate.assembly & 0xF0000000u) == 0x40000000u)
                        continue;  // 类方法不算模块过程
                    candidates.push_back(&candidate);
                }
                if (candidates.size() == 1) {
                    target = candidates[0];
                } else if (candidates.size() > 1) {
                    // 模块内部合并了重复公开过程（如 ExuiFunction.ec 中的两份 UTA/ATU）时，
                    // 若宿主签名表里按声明顺序也记录了等量同名签名，则按序号一一对应；
                    // 否则先尝试按参数/返回签名精确消歧，仍无法唯一确定才标歧义。
                    std::size_t hostSameCount = 0;
                    std::size_t hostSameRank = 0;
                    for (const auto* other : context.hostSignatures.handlers) {
                        const auto otherAsm = hostAssemblies.find(other->assembly);
                        const bool otherClass =
                            otherAsm != hostAssemblies.end() &&
                            (otherAsm->second->id & 0xF0000000u) == 0x40000000u;
                        if (otherClass || other->name != handler->name)
                            continue;
                        if (other == handler)
                            hostSameRank = hostSameCount;
                        ++hostSameCount;
                    }
                    if (hostSameCount == candidates.size()) {
                        target = candidates[hostSameRank];
                    } else {
                        const Handler* exact = nullptr;
                        bool exactAmbiguous = false;
                        for (const Handler* cand : candidates) {
                            if (TypeMismatchDetail(*handler, *cand, signatureAliases).empty()) {
                                if (exact) {
                                    exactAmbiguous = true;
                                    exact = nullptr;
                                    break;
                                }
                                exact = cand;
                            }
                        }
                        if (exact && !exactAmbiguous) {
                            target = exact;
                        } else {
                            ambiguous = true;
                        }
                    }
                }
                if (!target && !ambiguous)
                    detail = "模块里找不到同名公开子程序";
            }
            bool mismatch = false;
            if (target) {
                const std::string differences = TypeMismatchDetail(*handler, *target, signatureAliases);
                if (!differences.empty()) {
                    mismatch = true;
                    detail = differences;
                }
            }
            AppendAlias(stats, {ModuleDeclKind::Handler, handler->id,
                                target && !ambiguous ? target->id : 0, handler->name, ambiguous,
                                mismatch, detail});
        }

        // Dll 命令：按名字（重名算歧义）。
        for (const auto* command : context.hostSignatures.dllCommands) {
            u32 moduleId = 0;
            bool ambiguous = false;
            std::string detail = "模块里找不到同名 Dll 命令";
            for (const auto& candidate : module.dllCommands) {
                if (candidate.name != command->name)
                    continue;
                if (moduleId != 0) {
                    ambiguous = true;
                    moduleId = 0;
                    detail = "模块里有重名 Dll 命令";
                    break;
                }
                moduleId = candidate.id;
                detail.clear();
            }
            AppendAlias(stats, {ModuleDeclKind::DllCommand, command->id, moduleId, command->name,
                                ambiguous, false, detail});
        }

        // 全局变量：按名字。
        for (const auto* global : context.hostSignatures.globals) {
            u32 moduleId = 0;
            bool ambiguous = false;
            std::string detail = "模块里找不到同名全局变量";
            for (const auto* candidate : context.globals) {
                if (candidate->name != global->name)
                    continue;
                if (moduleId != 0) {
                    ambiguous = true;
                    moduleId = 0;
                    detail = "模块里有重名全局变量";
                    break;
                }
                moduleId = candidate->id;
                detail.clear();
            }
            AppendAlias(stats, {ModuleDeclKind::Global, global->id, moduleId, global->name,
                                ambiguous, false, detail});
        }

        // 资源常量：按名字 + 种类（原版 :1588-1602）。
        for (const auto* constant : context.hostSignatures.constants) {
            u32 moduleId = 0;
            bool ambiguous = false;
            std::string detail = context.resource ? "模块里找不到同名常量" : "模块资源段解析失败";
            if (context.resource) {
                for (const auto& candidate : context.resource->constants) {
                    if (candidate.name != constant->name || candidate.kind != constant->kind)
                        continue;
                    if (moduleId != 0) {
                        ambiguous = true;
                        moduleId = 0;
                        detail = "模块里有重名常量";
                        break;
                    }
                    moduleId = candidate.id;
                    detail.clear();
                }
            }
            AppendAlias(stats, {ModuleDeclKind::Constant, constant->id, moduleId, constant->name,
                                ambiguous, false, detail});
        }

        report.modules.push_back(std::move(stats));
    }

    // 第二个及以后模块重复引用同一批宿主签名？当前语料每个工程只引用一次模块，
    // 区间也不重叠；这里只做去重统计保护（未实现的重复区间在诊断里可见）。
    return report;
}


// ---------------------------------------------------------------------------
// 第二步：在宿主 id 空间重分配模块声明 id，并把别名表/重映射表接进合并模型。
// ---------------------------------------------------------------------------

namespace {

// 声明 id 的高字节（种类/作用域）保留，低 24 位在宿主已用范围之后顺序分配。
// 原版第二步同样是“给模块声明重新分配 id”（native_project_prepare / ModuleNormalize）。
class IdAllocator {
public:
    explicit IdAllocator(u32 nextLow) : next_(nextLow) {}

    u32 Allocate(u32 oldId) { return (oldId & 0xFF000000u) | (next_++ & edk::ids::kLow24Mask); }
    [[nodiscard]] u32 Next() const { return next_; }

private:
    u32 next_ = 0;
};

// 宿主各表里用到的最高低 24 位（含模块区间上限与宿主资源 id），新 id 从这里往上排。
// 资源 id 也要算进来：新的模块窗体/组件 id 保留各自的高字节，低 24 位必须避开已有 id。
u32 HostNextLow24(const program::ProgramModel& host, const eobjparse::sections::ModuleRecords& records,
                  const eobjparse::sections::ProgramResource* hostResource) {
    u32 high = std::max(host.allocatedId, records.spanHighWater);
    const auto bump = [&](u32 id) {
        const u32 low = id & edk::ids::kLow24Mask;
        if (low > high)
            high = low;
    };
    for (const auto& global : host.globals)
        bump(global.id);
    for (const auto& assembly : host.assemblies) {
        bump(assembly.id);
        for (const u32 member : assembly.members)
            bump(member);
        for (const auto& variable : assembly.variableList)
            bump(variable.id);
    }
    for (const auto& handler : host.handlers) {
        bump(handler.id);
        for (const auto& variable : handler.argumentVariables)
            bump(variable.id);
        for (const auto& variable : handler.localVariables)
            bump(variable.id);
    }
    auto bumpBlobIds = [&](const edk::bytes& blob, u32 count) {
        if (count <= blob.size() / 8)
            for (u32 i = 0; i < count; ++i)
                bump(ReadU32At(blob, i * 4));
    };
    for (const auto& dataType : host.dataTypes) {
        bump(dataType.id);
        bumpBlobIds(dataType.membersRaw, dataType.memberCount);
        for (const auto& member : dataType.memberList)
            bump(member.id);
    }
    for (const auto& command : host.dllCommands) {
        bump(command.id);
        bumpBlobIds(command.parametersRaw, command.parameterCount);
        for (const auto& param : command.parameterList)
            bump(param.id);
    }
    if (hostResource != nullptr) {
        for (const auto& form : hostResource->forms) {
            bump(form.id);
            for (const auto& unit : form.units)
                bump(unit.id);
            for (const auto& menu : form.menus)
                bump(menu.id);
        }
        for (const auto& constant : hostResource->constants)
            bump(constant.id);
    }
    return high + 1;
}

void MapVariable(program::Variable& variable, const program::IdMap& map) {
    variable.id = map.Apply(variable.id);
    variable.type = map.Type(variable.type);
}

void MapDeclarationTypes(edk::bytes& blob, u32 count, const program::IdMap& map,
                         std::string_view label, std::vector<Diagnostic>& diagnostics) {
    if (!count)
        return;
    auto rows = program::ReadDeclarations(blob, count, label);
    if (!rows) {
        diagnostics.push_back(rows.error());
        return;
    }
    bool changed = false;
    for (auto& row : *rows) {
        if (row.body.size() < 4) {
            diagnostics.push_back(MakeError("M0204", std::string(label) + "缺少类型字段"));
            return;
        }
        const auto mappedId = map.Apply(row.id);
        if (row.id != mappedId) {
            row.id = mappedId;
            changed = true;
        }
        u32 type = 0;
        for (u32 i = 0; i < 4; ++i)
            type |= u32{row.body[i]} << (i * 8);
        const auto mapped = map.Type(type);
        if (mapped != type) {
            row.SetType(mapped);
            changed = true;
        }
    }
    if (changed)
        blob = program::BuildDeclarationBlob(*rows);
}


std::shared_ptr<const program::IdMap> ShareMap(program::IdMap map) {
    if (map.Empty())
        return nullptr;
    return std::make_shared<const program::IdMap>(std::move(map));
}


// 模块的类方法在编译时用了隐式 `_自身`（this）参数，但编译后的 .ec 里没有它的声明记录，
// 语句流里只留下一个 0x25 作用域、参数/局部表里都没有的悬空 id。原版在准备类时注入
// `_自身` 参数（4E7150，移植 native_class_this59.h:10-42：新 id = 0x25000000 | ++counter，
// GBK 名字 "_自身"），导入时通过重定位把旧 id 换到新 id。这里做同一件事：
// 先扫出各模块类方法里这种隐式 this 引用，给它们也分配新 id（进模块重映射表），
// 再把 `_自身` 参数补到处理器的参数表最前面。
std::map<u32, std::vector<u32>> CollectImplicitThisIds(const program::ProgramModel& module,
                                                       const std::set<u32>& classesWithBase,
                                                       text::Charset charset) {
    std::map<u32, std::vector<u32>> result;
    for (const auto& handler : module.handlers) {
        if (classesWithBase.count(handler.assembly) == 0)
            continue;
        auto decoded = program::DecodeHandlerStatements(handler, charset);  // 模块原始 id
        if (!decoded)
            continue;
        std::set<u32> declared;
        for (const auto& variable : handler.argumentVariables)
            declared.insert(variable.id);
        for (const auto& variable : handler.localVariables)
            declared.insert(variable.id);
        std::set<u32> implicit;
        std::function<void(const program::Argument&)> visit = [&](const program::Argument& arg) {
            if (arg.kind == program::Argument::Kind::Variable &&
                (arg.id & 0xF0000000u) == 0x20000000u && declared.count(arg.id) == 0)
                implicit.insert(arg.id);
            for (const auto& child : arg.args)
                visit(child);
            for (const auto& child : arg.accessors)
                visit(child);
            for (const auto& child : arg.receiver)
                visit(child);
        };
        for (const auto& statement : *decoded) {
            // 屏蔽语句（0x20）和待编译语句（0x40）不参与执行，可能残留已删参数的悬空 0x25 ID，
            // 不能当成隐式 _自身 注入参数表头部。
            if ((statement.flags & 0x60u) != 0u)
                continue;
            visit(statement.receiver);
            for (const auto& argument : statement.arguments)
                visit(argument);
        }
        if (!implicit.empty())
            result.emplace(handler.id, std::vector<u32>(implicit.begin(), implicit.end()));
    }
    return result;
}

// 模块里所有声明 id → 宿主 id。程序声明之外，模块资源段（窗体/组件/菜单/常量）的 id 也进表：
// 模块体里的组件/窗体引用靠同一张表在解码期换成新 id（原版 ModuleRelocateForms）。
program::IdMap AllocateModuleIds(const program::ProgramModel& module,
                                 const eobjparse::sections::ProgramResource* moduleResource,
                                 const std::map<u32, std::vector<u32>>& implicitThis,
                                 IdAllocator& allocator) {
    program::IdMap map;
    for (const auto& assembly : module.assemblies) {
        map.Add(assembly.id, allocator.Allocate(assembly.id));
        for (const auto& variable : assembly.variableList)
            map.Add(variable.id, allocator.Allocate(variable.id));
    }
    for (const auto& handler : module.handlers) {
        map.Add(handler.id, allocator.Allocate(handler.id));
        for (const auto& variable : handler.argumentVariables)
            map.Add(variable.id, allocator.Allocate(variable.id));
        for (const auto& variable : handler.localVariables)
            map.Add(variable.id, allocator.Allocate(variable.id));
    }
    for (const auto& dataType : module.dataTypes)
        map.Add(dataType.id, allocator.Allocate(dataType.id));
    for (const auto& global : module.globals)
        map.Add(global.id, allocator.Allocate(global.id));
    for (const auto& command : module.dllCommands)
        map.Add(command.id, allocator.Allocate(command.id));
    auto allocateRows = [&](const edk::bytes& blob, u32 count) {
        if (count <= blob.size() / 8)
            for (u32 i = 0; i < count; ++i) {
                const u32 id = ReadU32At(blob, i * 4);
                map.Add(id, allocator.Allocate(id));
            }
    };
    for (const auto& t : module.dataTypes)
        allocateRows(t.membersRaw, t.memberCount);
    for (const auto& d : module.dllCommands)
        allocateRows(d.parametersRaw, d.parameterCount);
    if (moduleResource != nullptr) {
        for (const auto& form : moduleResource->forms) {
            map.Add(form.id, allocator.Allocate(form.id));
            for (const auto& unit : form.units)
                map.Add(unit.id, allocator.Allocate(unit.id));
            for (const auto& menu : form.menus)
                map.Add(menu.id, allocator.Allocate(menu.id));
        }
        for (const auto& constant : moduleResource->constants)
            map.Add(constant.id, allocator.Allocate(constant.id));
    }
    // 隐式 `_自身` 的旧 id 也分配新 id：模块语句流里的悬空引用靠重映射表接上。
    for (const auto& [handlerId, ids] : implicitThis) {
        (void)handlerId;
        for (const u32 oldId : ids)
            map.Add(oldId, allocator.Allocate(oldId));
    }
    return map;
}

// 从同一源声明一次性生成语义条目和原始记录，以免签名摘除或重排后两张表错位。
void AppendGlobals(MergedProject& merged, const program::ProgramModel& source,
                   const program::IdMap& map, const std::set<u32>& removed,
                   std::vector<program::DeclarationRow>& records) {
    auto rows = program::ReadDeclarations(source.globalVariablesRaw, source.globals.size(), "全局变量");
    if (!rows)
        merged.diagnostics.push_back(rows.error());
    for (std::size_t index = 0; index < source.globals.size(); ++index) {
        const auto& original = source.globals[index];
        if (removed.contains(original.id))
            continue;
        auto global = original;
        global.id = map.Apply(global.id);
        global.type = map.Type(global.type);
        if (rows) {
            auto& row = (*rows)[index];
            if (row.id == original.id) {
                row.id = global.id;
                row.SetType(global.type);
                records.push_back(std::move(row));
            } else {
                merged.diagnostics.push_back(MakeError("M0204", "全局变量声明 ID 与记录表不一致"));
            }
        }
        merged.model.globals.push_back(std::move(global));
    }
}

// 把模块声明拷进合并模型：字段里的 id 用 map 换掉，处理器语句流保留模块原字节，
// 靠 Handler::idMap 在解码期换 id。新 id 记进 imported*，可达性分析据此把模块代码当外部实现。
void AppendModule(program::ProgramModel& out, const program::ProgramModel& module,
                  const program::IdMap& map, std::shared_ptr<const program::IdMap> handlerMap,
                  const std::map<u32, std::vector<u32>>& implicitThis,
                  std::size_t& imported, std::size_t& injectedThis,
                  std::set<u32>& importedHandlers, std::set<u32>& importedAssemblies,
                  std::vector<Diagnostic>& diagnostics) {
    for (const auto& source : module.assemblies) {
        program::Assembly assembly = source;
        assembly.id = map.Apply(assembly.id);
        assembly.owner = map.Apply(assembly.owner);
        assembly.baseClass = map.Apply(assembly.baseClass);
        for (auto& member : assembly.members)
            member = map.Apply(member);
        for (auto& variable : assembly.variableList)
            MapVariable(variable, map);
        importedAssemblies.insert(assembly.id);
        out.assemblies.push_back(std::move(assembly));
        ++imported;
    }
    for (const auto& source : module.handlers) {
        program::Handler handler = source;
        handler.id = map.Apply(handler.id);
        handler.assembly = map.Apply(handler.assembly);
        handler.resultType = map.Type(handler.resultType);
        for (auto& variable : handler.argumentVariables)
            MapVariable(variable, map);
        for (auto& variable : handler.localVariables)
            MapVariable(variable, map);
        if (handlerMap)
            out.handlerIdMaps[handler.id] = handlerMap;
        importedHandlers.insert(handler.id);
        const auto implicit = implicitThis.find(source.id);
        if (implicit != implicitThis.end()) {
            // 插到参数表最前（原版 4EE2D0/4E7150 也是把 _自身 作为第一个参数）。
            std::vector<program::Variable> extras;
            extras.reserve(implicit->second.size());
            for (const u32 oldId : implicit->second) {
                program::Variable variable;
                variable.id = map.Apply(oldId);
                variable.type = map.Apply(source.assembly);
                variable.name = "_自身";
                extras.push_back(std::move(variable));
            }
            handler.argumentVariables.insert(handler.argumentVariables.begin(), extras.begin(),
                                             extras.end());
            handler.argumentCount = static_cast<u32>(handler.argumentVariables.size());
            injectedThis += extras.size();
        }
        out.handlers.push_back(std::move(handler));
        ++imported;
    }
    for (const auto& source : module.dataTypes) {
        program::DataType dataType = source;
        dataType.id = map.Apply(dataType.id);
        MapDeclarationTypes(dataType.membersRaw, dataType.memberCount, map, "记录成员", diagnostics);
        for (auto& member : dataType.memberList)
            MapVariable(member, map);
        out.dataTypes.push_back(std::move(dataType));
        ++imported;
    }
    imported += module.globals.size();
    for (const auto& source : module.dllCommands) {
        program::DllCommand command = source;
        command.id = map.Apply(command.id);
        command.returnType = map.Type(command.returnType);
        MapDeclarationTypes(command.parametersRaw, command.parameterCount, map, "DLL 参数", diagnostics);
        for (auto& param : command.parameterList)
            MapVariable(param, map);
        out.dllCommands.push_back(std::move(command));
        ++imported;
    }
}

// 宿主声明：摘掉已被模块真实声明替换的签名；保留下来的把类型/程序集引用按别名换掉，
// 处理器语句流靠 idMap 在解码期把旧签名 id 接到模块新 id。
void AppendHost(program::ProgramModel& out, const program::ProgramModel& host,
                const std::set<u32>& removed, const program::IdMap& aliases,
                std::shared_ptr<const program::IdMap> handlerMap, std::vector<Diagnostic>& diagnostics) {
    for (const auto& source : host.assemblies) {
        if (removed.count(source.id) != 0)
            continue;
        program::Assembly assembly = source;
        assembly.owner = aliases.Apply(assembly.owner);
        assembly.baseClass = aliases.Apply(assembly.baseClass);
        for (auto& member : assembly.members)
            member = aliases.Apply(member);
        for (auto& variable : assembly.variableList)
            MapVariable(variable, aliases);
        out.assemblies.push_back(std::move(assembly));
    }
    for (const auto& source : host.handlers) {
        if (removed.count(source.id) != 0)
            continue;
        program::Handler handler = source;
        handler.assembly = aliases.Apply(handler.assembly);
        handler.resultType = aliases.Apply(handler.resultType);
        for (auto& variable : handler.argumentVariables)
            MapVariable(variable, aliases);
        for (auto& variable : handler.localVariables)
            MapVariable(variable, aliases);
        if (handlerMap)
            out.handlerIdMaps[handler.id] = handlerMap;
        out.handlers.push_back(std::move(handler));
    }
    for (const auto& source : host.dataTypes) {
        if (removed.count(source.id) != 0)
            continue;
        auto dataType = source;
        MapDeclarationTypes(dataType.membersRaw, dataType.memberCount, aliases, "记录成员", diagnostics);
        for (auto& member : dataType.memberList)
            MapVariable(member, aliases);
        out.dataTypes.push_back(std::move(dataType));
    }
    for (const auto& source : host.dllCommands) {
        if (removed.count(source.id) != 0)
            continue;
        program::DllCommand command = source;
        command.returnType = aliases.Type(command.returnType);
        MapDeclarationTypes(command.parametersRaw, command.parameterCount, aliases, "DLL 参数", diagnostics);
        for (auto& param : command.parameterList)
            MapVariable(param, aliases);
        out.dllCommands.push_back(std::move(command));
    }
}

// 模块资源段（窗体/组件/菜单/常量）拷进合并资源模型：id 全部经 moduleMap 重分配，
// 资源体里的视图（unit.properties / menu.raw / constant.value）仍指向模块归档（modules 持有）。
// 对照原版 ModuleStoreForms / ModuleRelocateForms（module_import.cpp:883-1020）。
void AppendModuleResource(eobjparse::sections::ProgramResource& out, const eobjparse::sections::ProgramResource& moduleResource,
                          const program::IdMap& map) {
    for (const auto& source : moduleResource.forms) {
        eobjparse::sections::Form form = source;
        form.id = map.Apply(form.id);
        form.record.assemblyId = map.Apply(form.record.assemblyId);
        for (auto& unit : form.units) {
            unit.id = map.Apply(unit.id);
            unit.dataType = map.Type(unit.dataType);
            if (unit.complete) {
                unit.parent = map.Apply(unit.parent);
                for (u32& child : unit.childIds)
                    child = map.Apply(child);
            }
        }
        for (auto& menu : form.menus) {
            menu.id = map.Apply(menu.id);
            menu.dataType = map.Type(menu.dataType);
        }
        out.forms.push_back(std::move(form));
    }
    for (const auto& source : moduleResource.constants) {
        eobjparse::sections::ResourceConstant constant = source;
        constant.id = map.Apply(constant.id);
        out.constants.push_back(std::move(constant));
    }
}

}  // namespace

MergedProject MergeModules(const program::ProgramModel& host, const eobjparse::sections::ModuleRecords& records,
                           ModuleLoadResult modules, const eobjparse::sections::ProgramResource* hostResource,
                           text::Charset charset, const ModuleMergeReport& report, const eobjparse::sections::LostProgram* savedNames,
                           const eobjparse::sections::ExtendedAttributes* hostAttributes) {
    MergedProject merged;
    merged.report = report;
    merged.modules = std::move(modules);
    merged.moduleMaps.resize(merged.modules.modules.size());
    if (hostResource != nullptr)
        merged.resource = *hostResource;

    std::vector<program::DeclarationRow> globalRecords;
    merged.model.libraries = host.libraries;
    merged.model.libMinCmdCountsRaw = host.libMinCmdCountsRaw;
    merged.model.libMinTypeCountsRaw = host.libMinTypeCountsRaw;
    merged.model.libMinConstCountsRaw = host.libMinConstCountsRaw;
    merged.model.libraryRequirements = host.libraryRequirements;
    merged.model.libraryRequirementsValid = host.libraryRequirementsValid;
    merged.model.programIcon = host.programIcon;
    merged.model.flags = host.flags;
    merged.model.debugCommand = host.debugCommand;
    merged.model.hasProgramGuid = host.hasProgramGuid;
    merged.model.programGuid = host.programGuid;
    merged.model.reservedTail = host.reservedTail;
    IdAllocator allocator(HostNextLow24(host, records, hostResource));
    program::IdMap hostAliases;      // 宿主签名旧 id → 模块内真实声明的新 id（跨模块合并成一张表）
    std::set<u32> removed;           // 已摘掉的宿主签名声明 id
    std::set<u32> removedConstants;  // 已被模块真实常量替换的宿主签名常量 id

    for (std::size_t index = 0; index < report.modules.size(); ++index) {
        const ModuleMergeStats& stats = report.modules[index];
        if (index >= merged.modules.modules.size() || !merged.modules.modules[index].loaded) {
            // 模块没加载：宿主签名保留（merge 分析报 unclaimed），不摘除。
            continue;
        }
        const LoadedModule& loadedModule = merged.modules.modules[index];
        const program::ProgramModel& moduleModel = loadedModule.model;
        // 模块自己的资源段：常量用于把宿主签名常量接到真实声明；窗体/组件/菜单 id 也进
        // moduleMap，模块体里的组件/窗体引用在解码期就会换成新 id（原版 ModuleRelocateForms）。
        // 资源段在 LoadModules 里已解析；读不出来只影响模块自己的窗体/组件引用。
        const eobjparse::sections::ProgramResource* moduleResource =
            loadedModule.resource ? &*loadedModule.resource : nullptr;
        if (moduleResource == nullptr && loadedModule.loaded &&
            !loadedModule.resourceError.message.empty()) {
            merged.diagnostics.push_back(MakeError(
                "M0203", "易模块合并：模块 " + stats.name + " 的程序资源段读取失败（" +
                             loadedModule.resourceError.message +
                             "），模块窗体/组件/常量引用无法解析"));
        }
        std::set<u32> classAssemblies;
        for (const auto& assembly : moduleModel.assemblies)
            if (assembly.IsClass())
                classAssemblies.insert(assembly.id);
        // 编译后的 .ec 里类方法的隐式 `_自身` 没有声明记录（只有语句流里的悬空 id），
        // 根类和派生类都可能出现；扫到才补，见 CollectImplicitThisIds。
        const auto implicitThis =
            CollectImplicitThisIds(moduleModel, classAssemblies, charset);
        program::IdMap moduleMap =
            AllocateModuleIds(moduleModel, moduleResource, implicitThis, allocator);
        if (merged.moduleInitializers) {
            const auto initial = eobjparse::sections::ReadInitialModules(loadedModule.archive, charset).and_then(
                [](const eobjparse::sections::InitialModules& info) { return info.ValidatedHandlerIds(); });
            if (!initial) {
                merged.moduleInitializers = std::unexpected(FromEobjparse(initial.error()));
            } else {
                // 模块内已有的初始化器先执行，模块自身入口接在其后。
                for (u32 id : *initial)
                    merged.moduleInitializers->push_back(moduleMap.Apply(id));
                if (moduleModel.mainMethod != 0)
                    merged.moduleInitializers->push_back(moduleMap.Apply(moduleModel.mainMethod));
            }
        }
        // 同一个支持库在模块和宿主中的排列可以不同，按描述符 GUID 对齐。
        for (std::size_t slot = 0; slot < moduleModel.libraries.size(); ++slot) {
            const auto& guid = moduleModel.libraries[slot].guid;
            if (guid.empty())
                continue;
            auto& libraries = merged.model.libraries;
            auto target = std::ranges::find_if(libraries, [&](const auto& entry) {
                return eobjparse::library_identity::same(moduleModel.libraries[slot].file, guid,
                                                         entry.file, entry.guid);
            });
            const auto destination = static_cast<u16>(target - libraries.begin());
            if (target == libraries.end())
                libraries.push_back(moduleModel.libraries[slot]);
            moduleMap.AddLibrary(static_cast<u16>(slot), destination);
            auto& requirements = merged.model.libraryRequirements;
            requirements.resize(libraries.size());
            if (slot < moduleModel.libraryRequirements.size()) {
                const auto& from = moduleModel.libraryRequirements[slot];
                auto& to = requirements[destination];
                to.commands = std::max(to.commands, from.commands);
                to.types = std::max(to.types, from.types);
                to.constants = std::max(to.constants, from.constants);
            }
        }
        for (const auto& alias : stats.aliases) {
            if (alias.container) {
                removed.insert(alias.hostId);  // __HIDDEN_TEMP_MOD__ 容器：由模块自己的程序集替代
                continue;
            }
            if (alias.kind == ModuleDeclKind::Constant) {
                // 宿主签名常量 → 模块真实常量：宿主语句流里的常量引用在解码期换 id，
                // 合并资源里换掉签名记录（值以模块为准）。名字+种类已由 AnalyzeModuleMerge 对上。
                if (alias.moduleId != 0) {
                    hostAliases.Add(alias.hostId, moduleMap.Apply(alias.moduleId));
                    removedConstants.insert(alias.hostId);
                    ++merged.mergedConstants;
                }
                continue;
            }
            if (alias.moduleId == 0)
                continue;  // 匹配不到：保守保留宿主签名
            hostAliases.Add(alias.hostId, moduleMap.Apply(alias.moduleId));
            removed.insert(alias.hostId);
            if (alias.kind == ModuleDeclKind::DataType) {
                auto findDt = [](const program::ProgramModel& pm, u32 id) -> const DataType* {
                    for (const auto& dt : pm.dataTypes) {
                        if (dt.id == id) return &dt;
                    }
                    return nullptr;
                };
                const auto* hostDt = findDt(host, alias.hostId);
                const auto* modDt = findDt(moduleModel, alias.moduleId);
                if (hostDt && modDt && !hostDt->memberList.empty() && !modDt->memberList.empty()) {
                    for (std::size_t mi = 0; mi < hostDt->memberList.size(); ++mi) {
                        const auto& hm = hostDt->memberList[mi];
                        const program::Variable* matched = nullptr;
                        if (!hm.name.empty()) {
                            for (const auto& mm : modDt->memberList) {
                                if (mm.name == hm.name) {
                                    matched = &mm;
                                    break;
                                }
                            }
                        } else if (mi < modDt->memberList.size()) {
                            matched = &modDt->memberList[mi];
                        }
                        if (matched && hm.id != 0u && matched->id != 0u) {
                            hostAliases.Add(hm.id, moduleMap.Apply(matched->id));
                        }
                    }
                }
            }
        }
        AppendGlobals(merged, moduleModel, moduleMap, {}, globalRecords);
        for (const auto& [handler, implicitIds] : implicitThis)
            merged.implicitArgumentCounts.emplace(moduleMap.Apply(handler), implicitIds.size());
        const auto handlerMap = ShareMap(moduleMap);
        merged.moduleMaps[index] = handlerMap;
        AppendModule(merged.model, moduleModel, moduleMap, handlerMap, implicitThis,
                     merged.importedDeclarations, merged.injectedThis,
                     merged.importedHandlerIds, merged.importedAssemblyIds, merged.diagnostics);
        merged.model.importedHandlerIds = merged.importedHandlerIds;
        merged.model.importedAssemblyIds = merged.importedAssemblyIds;
        if (moduleResource != nullptr) {
            const std::size_t forms = merged.resource.forms.size();
            const std::size_t units = merged.resource.TotalUnits();
            AppendModuleResource(merged.resource, *moduleResource, moduleMap);
            merged.importedForms += merged.resource.forms.size() - forms;
            merged.importedUnits += merged.resource.TotalUnits() - units;
            merged.importedConstants += moduleResource->constants.size();
        }
        // 合并 .ec 模块的 0x12 扩展属性段，并将 targetId / ownerId 通过 moduleMap 重映射到合并后的 ID 空间。
        if (!loadedModule.extendedAttributes.entries.empty()) {
            merged.extendedAttributes.present = true;
            for (const auto& entry : loadedModule.extendedAttributes.entries) {
                auto remapped = entry;
                remapped.targetId = moduleMap.Apply(remapped.targetId);
                if (remapped.ownerId != 0u)
                    remapped.ownerId = moduleMap.Apply(remapped.ownerId);
                merged.extendedAttributes.entries.push_back(std::move(remapped));
            }
        }
    }

    // 宿主签名常量已被模块真实常量替换：合并资源里摘掉签名记录（否则同名两份、值以签名占位为准）。
    if (!removedConstants.empty())
        std::erase_if(merged.resource.constants, [&](const eobjparse::sections::ResourceConstant& constant) {
            return removedConstants.count(constant.id) != 0;
        });

    if (savedNames)
        merged.savedNames = *savedNames;
    // The host bytecode keeps the old member ID when its signature type is detached.
    // The reference walker reconnects that ID by name inside the imported type.
    for (const auto& type : host.dataTypes) {
        if (removed.contains(type.id))
            for (const auto& member : eobjparse::sections::DecodeVariables(
                     type.memberCount, {type.membersRaw.data(), type.membersRaw.size()}, charset))
                merged.savedNames.SetSavedName(member.id, member.name);
    }
    ReconnectSavedReferences(host, hostResource, merged.savedNames, charset, hostAliases);
    const auto hostHandlerMap = ShareMap(hostAliases);
    merged.hostMap = hostHandlerMap;
    merged.model.mainMethod = hostAliases.Apply(host.mainMethod);
    AppendGlobals(merged, host, hostAliases, removed, globalRecords);
    merged.model.storedGlobalVariableCount = static_cast<u32>(globalRecords.size());
    merged.model.globalVariablesRaw = program::BuildDeclarationBlob(globalRecords);
    // 若仍有宿主签名子程序未替换而被保留，须同步保留其所属容器程序集，避免后端报 missing method owner。
    for (const auto& source : host.handlers) {
        if (!removed.contains(source.id) && removed.contains(source.assembly))
            removed.erase(source.assembly);
    }
    AppendHost(merged.model, host, removed, hostAliases, hostHandlerMap, merged.diagnostics);
    if (hostAttributes && !hostAttributes->entries.empty()) {
        merged.extendedAttributes.present = true;
        for (const auto& entry : hostAttributes->entries) {
            if (removed.contains(entry.targetId) ||
                (entry.ownerId != 0u && removed.contains(entry.ownerId)))
                continue;
            auto remapped = entry;
            remapped.targetId = hostAliases.Apply(remapped.targetId);
            if (remapped.ownerId != 0u)
                remapped.ownerId = hostAliases.Apply(remapped.ownerId);
            merged.extendedAttributes.entries.push_back(std::move(remapped));
        }
    }
    merged.removedSignatures = removed.size();
    for (const auto& stats : report.modules) {
        if (!stats.loaded)
            continue;  // 模块没加载：签名原样保留，不计"匹配不到真实声明"（那是 unclaimed）
        for (const auto& alias : stats.aliases)
            if (alias.moduleId == 0 && !alias.ambiguous && !alias.container &&
                alias.kind != ModuleDeclKind::Constant)
                ++merged.preservedSignatures;
    }
    merged.model.allocatedId = allocator.Next() - 1;

    if (merged.preservedSignatures != 0) {
        Diagnostic warning = MakeError(
            "M0202", "易模块合并：有 " + std::to_string(merged.preservedSignatures) +
                         " 条宿主签名声明匹配不到模块真实声明，已保守保留（语义检查仍能解析引用）");
        warning.severity = Severity::Warning;
        merged.diagnostics.push_back(std::move(warning));
    }
    return merged;
}

}  // namespace easyc::project
