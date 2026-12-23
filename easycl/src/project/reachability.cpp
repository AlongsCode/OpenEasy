#include "easyc/project/reachability.hpp"

#include <algorithm>
#include <deque>
#include <map>
#include <set>

#include "easyc/program/calls.hpp"
#include "easyc/program/variables.hpp"
#include "easyc/project/entry.hpp"
#include "easyc/project/events.hpp"
#include "eobjparse/text.hpp"

namespace easyc::project
{

    namespace
    {

        bool IsModuleTarget(eobjparse::sections::CompileTarget target)
        {
            return target == eobjparse::sections::CompileTarget::WindowsModule || target == eobjparse::sections::CompileTarget::LinuxModule;
        }

        // 易模块：导出面在模块外，编译期不可知 → 不做死代码判定。
        Reachability AllReachable(const program::ProgramModel &model, bool degraded)
        {
            Reachability result;
            result.allReachable = true;
            result.degraded = degraded;
            result.moduleTarget = !degraded;
            result.roots.reserve(model.handlers.size());
            for (const auto &handler : model.handlers)
            {
                result.roots.push_back(handler.id);
                result.reachable.insert(handler.id);
            }
            return result;
        }

    } // namespace

    Reachability AnalyzeReachability(const program::ProgramModel &model,
                                     const program::ClassModel &classes, text::Charset charset,
                                     const eobjparse::sections::SystemInfo *systemInfo, const eobjparse::sections::ProgramResource *resource,
                                     const eobjparse::sections::ModuleRecords *modules,
                                     const ExternalDeclarations *external, std::span<const u32> additionalRoots, bool deferDecodeFailures)
    {
        if (systemInfo && IsModuleTarget(systemInfo->target))
            return AllReachable(model, /*degraded=*/false);
        const auto graph = program::BuildCallGraph(model, charset, program::BuildVariableIndex(model));
        return AnalyzeReachableCalls(model, classes, systemInfo, resource, modules, external, graph, additionalRoots, deferDecodeFailures);
    }

    Reachability AnalyzeReachableCalls(const program::ProgramModel &model,
                                       const program::ClassModel &classes, const eobjparse::sections::SystemInfo *systemInfo,
                                       const eobjparse::sections::ProgramResource *resource, const eobjparse::sections::ModuleRecords *modules,
                                       const ExternalDeclarations *external, const program::CallGraph &graph, std::span<const u32> additionalRoots, bool deferDecodeFailures, bool pruneStaticClassObjects)
    {
        if (systemInfo && IsModuleTarget(systemInfo->target))
            return AllReachable(model, /*degraded=*/false);
        if (!deferDecodeFailures && !graph.failures.empty())
            return AllReachable(model, /*degraded=*/true); // 语句流不完整：不能安全判断

        std::set<u32> declaredHandlers;
        for (const auto &handler : model.handlers)
            declaredHandlers.insert(handler.id);

        Reachability result;
        result.roots.assign(additionalRoots.begin(), additionalRoots.end());
        std::map<u32, std::vector<u32>> edges;
        const auto addEdge = [&](u32 from, u32 to)
        {
            if (!from || !to || declaredHandlers.count(to) == 0)
                return;
            auto &list = edges[from];
            if (std::find(list.begin(), list.end(), to) == list.end())
                list.push_back(to);
        };

        // 调用边：方法调用且接收者静态类型是类时，走虚拟方法覆盖边。
        for (const auto &site : graph.sites)
        {
            if (site.library != 0xFFFEu)
                continue;
            if (site.receiverType != 0 && classes.IsClass(site.receiverType))
            {
                for (const u32 target : classes.VirtualTargets(site.receiverType, site.command))
                    addEdge(site.caller, target);
            }
            else
            {
                addEdge(site.caller, site.command);
            }
        }
        for (const auto &site : graph.addressTaken)
            addEdge(site.owner, site.handlerId);

        // 类生命周期：类类型变量声明处 → 构造链/析构链；全局/程序集变量的构造从模块初始化开始。
        // 若类的构造/析构链（或其直接辅助子程序）使用原生置入代码（常见于 COM/对象 包装类
        // 在 _初始化 中直接读取自身虚表 [vtable+8]/[vtable+12]/[vtable+16] 作为 QueryInterface/
        // AddRef/Release），须从当前实例化的 owner（或 roots）连边保留这些虚表槽位，
        // 避免从基类 _初始化 误把未达派生类拖入可达集，也防止死代码裁剪把槽位填成 ptr null。
        std::set<u32> handlersWithMachineCode;
        for (const auto &site : graph.sites)
        {
            if (site.library == 0u && site.command == 656u) // 核心库 置入代码
                handlersWithMachineCode.insert(site.caller);
        }
        const auto lifecycleUsesMachineCode = [&](u32 handlerId)
        {
            if (handlersWithMachineCode.count(handlerId) != 0)
                return true;
            if (const auto it = edges.find(handlerId); it != edges.end())
            {
                for (const u32 callee : it->second)
                    if (handlersWithMachineCode.count(callee) != 0)
                        return true;
            }
            return false;
        };
        std::map<u32, std::vector<u32>> ownerInstantiatedClasses;
        std::vector<u32> rootInstantiatedClasses;
        const auto addLifecycle = [&](u32 owner, u32 type)
        {
            const program::ClassInfo *classInfo = classes.Find(type);
            if (!classInfo)
                return;
            if (owner)
            {
                auto &list = ownerInstantiatedClasses[owner];
                if (std::find(list.begin(), list.end(), classInfo->classId) == list.end())
                    list.push_back(classInfo->classId);
            }
            else if (std::find(rootInstantiatedClasses.begin(), rootInstantiatedClasses.end(), classInfo->classId) ==
                     rootInstantiatedClasses.end())
            {
                rootInstantiatedClasses.push_back(classInfo->classId);
            }
            const auto ctors = classes.ConstructorChain(classInfo->classId);
            const auto dtors = classes.DestructorChain(classInfo->classId);
            const auto attach = [&](u32 id)
            {
                if (owner)
                    addEdge(owner, id);
                else
                    result.roots.push_back(id);
            };
            bool hasNativeLifecycle = false;
            for (const u32 id : ctors)
            {
                attach(id);
                if (lifecycleUsesMachineCode(id))
                    hasNativeLifecycle = true;
            }
            for (const u32 id : dtors)
            {
                attach(id);
                if (lifecycleUsesMachineCode(id))
                    hasNativeLifecycle = true;
            }
            if (hasNativeLifecycle)
            {
                for (std::size_t idx = 0; idx < classInfo->methods.size(); ++idx)
                {
                    const auto &method = classInfo->methods[idx];
                    if (idx < 3 ||
                        eobjparse::text::CaseInsensitiveEqualUtf8(method.name, "AddRef") ||
                        eobjparse::text::CaseInsensitiveEqualUtf8(method.name, "Release") ||
                        eobjparse::text::CaseInsensitiveEqualUtf8(method.name, "QueryInterface"))
                        attach(method.handlerId);
                }
            }
        };
        std::map<u32, u32> staticClasses;
        std::map<u32, u32> staticVarTypes;
        const auto addStaticLifecycle = [&](const auto &variable)
        {
            staticVarTypes.emplace(variable.id, variable.type);
            if (pruneStaticClassObjects && classes.IsClass(variable.type))
                staticClasses.emplace(variable.id, variable.type);
            else
                addLifecycle(0, variable.type);
        };
        for (const auto &global : model.globals)
            addStaticLifecycle(global);
        for (const auto &assembly : model.assemblies)
            for (const auto &variable : assembly.variableList)
                if (assembly.IsClass())
                {
                    staticVarTypes.emplace(variable.id, variable.type);
                    addLifecycle(0, variable.type);
                }
                else
                {
                    addStaticLifecycle(variable);
                }
        // Native static EXEs only create referenced static class objects. Each
        // reference therefore activates the object's constructor and destructor.
        for (const auto &[owner, variable] : graph.variableReferences)
            if (const auto it = staticClasses.find(variable); it != staticClasses.end())
                addLifecycle(owner, it->second);
        // Track external class types referenced by 置入代码 handlers (param/local/var):
        // raw x86 machine code can dispatch polymorphically through ANY vtable slot of a
        // base class parameter (e.g. `随机数::数组_随机数据整数(engine: 随机数引擎)` calling
        // `call dword ptr [eax+52]` on an instantiated `mt19937`). Keep all virtual methods
        // of every *instantiated* class deriving from such a base, without leaking uninstantiated
        // sibling classes or pulling in unused methods of unrelated classes like `String`.
        std::map<u32, std::vector<u32>> handlerNativeClassRefs;
        const auto addNativeClassRef = [&](u32 handlerId, u32 handlerAssembly, u32 typeId)
        {
            const program::ClassInfo *ci = classes.Find(typeId);
            if (!ci || ci->classId == handlerAssembly)
                return;
            auto &list = handlerNativeClassRefs[handlerId];
            if (std::find(list.begin(), list.end(), ci->classId) == list.end())
                list.push_back(ci->classId);
        };
        for (const auto &handler : model.handlers)
        {
            const bool isNative = handlersWithMachineCode.contains(handler.id);
            for (const auto &variable : handler.argumentVariables)
            {
                addLifecycle(handler.id, variable.type);
                if (isNative)
                    addNativeClassRef(handler.id, handler.assembly, variable.type);
            }
            for (const auto &variable : handler.localVariables)
            {
                addLifecycle(handler.id, variable.type);
                if (isNative)
                    addNativeClassRef(handler.id, handler.assembly, variable.type);
            }
        }
        for (const auto &[owner, variable] : graph.variableReferences)
        {
            if (!handlersWithMachineCode.contains(owner))
                continue;
            const auto varIt = staticVarTypes.find(variable);
            if (varIt == staticVarTypes.end())
                continue;
            if (const auto *h = model.FindHandler(owner))
                addNativeClassRef(owner, h->assembly, varIt->second);
        }

        // 入口与事件表：应用目标的运行期入口。
        if (resource)
        {
            const EventHandlers events = ResolveEventHandlers(model, *resource);
            for (const auto &binding : events.bindings)
                result.roots.push_back(binding.handlerId);
            if (!deferDecodeFailures)
                for (const u32 id : events.unresolved)
                    result.roots.push_back(id); // 名字像事件处理器、组件名对不上：保守当入口
        }
        const auto entry = ResolveEntry(model, systemInfo, resource);
        if (entry)
        {
            if (entry->kind == EntryKind::Procedure)
                result.roots.push_back(entry->id);
            // 窗口入口的代码在事件表里（启动窗体的 _创建完毕 等），上面已经收集。
        }
        else
        {
            result.degraded = true;
            for (const auto &handler : model.handlers)
                if (handler.name == "_启动子程序" &&
                    !model.IsImportedHandler(handler.id) &&
                    !model.IsImportedAssembly(handler.assembly) &&
                    !(external && external->handlers && external->handlers->count(handler.id) != 0) &&
                    !(external && external->assemblies && external->assemblies->count(handler.assembly) != 0))
                    result.roots.push_back(handler.id);
        }
        if (systemInfo && systemInfo->target == eobjparse::sections::CompileTarget::WindowsDll)
        {
            for (const auto &handler : model.handlers)
            {
                const auto *owner = model.FindAssembly(handler.assembly);
                if (handler.IsPublic() && owner && owner->IsOrdinary())
                    result.roots.push_back(handler.id);
            }
        }
        if (result.roots.empty() && !deferDecodeFailures)
            return AllReachable(model, /*degraded=*/true); // 没有可识别入口：保守全放行

        std::deque<u32> pending;
        const auto mark = [&](u32 id)
        {
            if (id && result.reachable.insert(id).second)
                pending.push_back(id);
        };
        std::set<u32> liveInstantiatedClasses;
        std::set<u32> nativeDispatchedBases;
        std::set<u32> retainedAllMethods;
        const auto retainAllMethods = [&](u32 classId)
        {
            if (!retainedAllMethods.insert(classId).second)
                return;
            if (const program::ClassInfo *ci = classes.Find(classId))
            {
                for (const auto &method : ci->methods)
                    if (declaredHandlers.count(method.handlerId) != 0)
                        mark(method.handlerId);
            }
        };
        const auto activateClass = [&](u32 classId)
        {
            if (!liveInstantiatedClasses.insert(classId).second)
                return;
            if (const program::ClassInfo *ci = classes.Find(classId))
            {
                for (const u32 ancestor : ci->chain)
                {
                    if (nativeDispatchedBases.contains(ancestor))
                    {
                        retainAllMethods(classId);
                        break;
                    }
                }
            }
        };
        const auto activateNativeBase = [&](u32 baseClassId)
        {
            if (!nativeDispatchedBases.insert(baseClassId).second)
                return;
            for (const u32 liveClass : liveInstantiatedClasses)
            {
                if (const program::ClassInfo *ci = classes.Find(liveClass))
                {
                    if (std::find(ci->chain.begin(), ci->chain.end(), baseClassId) != ci->chain.end())
                        retainAllMethods(liveClass);
                }
            }
        };
        for (const u32 cid : rootInstantiatedClasses)
            activateClass(cid);
        for (const u32 id : result.roots)
            mark(id);
        while (!pending.empty())
        {
            const u32 current = pending.front();
            pending.pop_front();
            if (const auto found = edges.find(current); found != edges.end())
            {
                for (const u32 next : found->second)
                    mark(next);
            }
            if (const auto instIt = ownerInstantiatedClasses.find(current); instIt != ownerInstantiatedClasses.end())
            {
                for (const u32 cid : instIt->second)
                    activateClass(cid);
            }
            if (const auto refIt = handlerNativeClassRefs.find(current); refIt != handlerNativeClassRefs.end())
            {
                for (const u32 baseId : refIt->second)
                    activateNativeBase(baseId);
            }
            // 类方法本身含置入代码，或直接调用了含置入代码的辅助子程序（如精易模块的
            // `类_取内部方法地址`，通过 `[ebp+0] -> [caller_ebp+8]` 读取自身虚表槽位），
            // 需要保留该类全部虚表方法，避免回调槽位被裁剪成 null。
            if (lifecycleUsesMachineCode(current))
            {
                if (const auto *h = model.FindHandler(current))
                {
                    if (const program::ClassInfo *ci = classes.Find(h->assembly))
                    {
                        if (!handlersWithMachineCode.contains(current))
                        {
                            retainAllMethods(ci->classId);
                        }
                        else if (ci->chain.size() > 1)
                        {
                            for (std::size_t idx = 0; idx < ci->methods.size(); ++idx)
                            {
                                const auto &method = ci->methods[idx];
                                if (method.handlerId != current)
                                    continue;
                                const bool isComSlot = idx < 3 ||
                                    eobjparse::text::CaseInsensitiveEqualUtf8(method.name, "AddRef") ||
                                    eobjparse::text::CaseInsensitiveEqualUtf8(method.name, "Release") ||
                                    eobjparse::text::CaseInsensitiveEqualUtf8(method.name, "QueryInterface");
                                if (!isComSlot)
                                    retainAllMethods(ci->classId);
                                break;
                            }
                        }
                    }
                }
            }
        }

        if (pruneStaticClassObjects && !result.degraded &&
            std::ranges::none_of(graph.failures, [&](const auto &failure) {
                return result.reachable.contains(failure.handlerId);
            }))
        {
            result.liveStaticClassObjects.emplace();
            for (const auto &[owner, variable] : graph.variableReferences)
                if (staticClasses.contains(variable) && result.reachable.contains(owner))
                    result.liveStaticClassObjects->insert(variable);
        }
        else if (pruneStaticClassObjects)
        {
            // Incomplete reachable code: keep the original conservative lifetimes.
            return AnalyzeReachableCalls(model, classes, systemInfo, resource, modules,
                                         external, graph, additionalRoots, deferDecodeFailures, false);
        }

        for (const auto &[from, list] : edges)
            result.edges += list.size();
        // 模块导入的签名声明（0x0C 段 id 区间）：实现在 .ec 里，本工程没有可删的代码。
        // 合并模型把模块声明换成了真实声明的新 id，用 external 集合按同一口径处理。
        const auto isImported = [&](u32 id)
        {
            if (modules != nullptr && eobjparse::sections::ModuleCoversId(*modules, id))
                return true;
            if (external == nullptr)
                return false;
            return (external->handlers != nullptr && external->handlers->count(id) != 0) ||
                   (external->assemblies != nullptr && external->assemblies->count(id) != 0);
        };
        for (const auto &handler : model.handlers)
        {
            if (result.reachable.count(handler.id) != 0)
                continue;
            if (isImported(handler.id) || isImported(handler.assembly))
            {
                ++result.externalHandlers;
                continue;
            }
            result.unreachable.push_back(handler.id);
        }
        return result;
    }

} // namespace easyc::project
