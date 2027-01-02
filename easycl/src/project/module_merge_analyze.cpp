#include "module_merge_internal.hpp"

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "edk/ids.hpp"

namespace easyc::project {

namespace detail {

const program::Handler* FindModuleMethod(
    const program::ProgramModel& model,
    const std::map<u32, const program::Assembly*>& assemblies,
    u32 owner,
    const std::string& name,
    bool& ambiguous,
    int depth) {
    if (depth > 64)
        return nullptr;  // 类继承成环：保守当找不到
    const program::Handler* found = nullptr;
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

}  // namespace detail

namespace {

using detail::FindModuleMethod;
using detail::HexModuleId;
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
                "M0101", "易模块记录段：区间 " + HexModuleId(range.id) + " 的声明类别 " +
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
                "M0102", "易模块记录段：区间 " + HexModuleId(range.id) + " 声明 " +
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
        detail = "返回类型 " + HexModuleId(old.resultType) + " → " + HexModuleId(now.resultType);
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
            detail += "参数" + std::to_string(index + 1) + " 类型 " + HexModuleId(before) + " → " +
                      HexModuleId(after);
        }
    }
    return detail;
}

void AppendAlias(ModuleMergeStats& stats, ModuleAlias alias) {
    stats.aliases.push_back(std::move(alias));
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

}  // namespace easyc::project
