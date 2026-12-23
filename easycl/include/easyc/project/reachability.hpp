#pragma once

// 可达性分析：从入口/事件表/类构造析构出发沿调用图求可达子程序集合；易模块或解析失败时保守全可达。

#include <optional>
#include <set>
#include <span>
#include <vector>

#include "easyc/program/classes.hpp"
#include "easyc/program/model.hpp"
#include "eobjparse/sections/module_record.hpp"
#include "eobjparse/sections/resource.hpp"
#include "eobjparse/sections/system_info.hpp"
#include "easyc/types.hpp"
#include "easyc/util/text.hpp"

namespace easyc::program { struct CallGraph; }

namespace easyc::project {

struct Reachability {
    std::vector<u32> roots;       // 入口/事件/类生命周期根
    std::set<u32> reachable;      // 会被执行的子程序 id
    // Present when console EXE analysis can choose which static class objects to create.
    std::optional<std::set<u32>> liveStaticClassObjects;
    std::vector<u32> unreachable; // 未达的本工程声明（声明表顺序）
    std::size_t externalHandlers = 0;  // 模块导入的签名声明：不在本工程，不参与死代码判定
    std::size_t edges = 0;        // 调用图边数（统计用）
    bool allReachable = false;    // 全部按可达处理（易模块目标，或入口不可判定时的保守策略）
    bool moduleTarget = false;    // 易模块目标：不做死代码判定
    bool degraded = false;        // 入口/事件/语句流不完整：已保守放行
};

// 合并模型（--merge-modules）里的模块代码：模块声明已经在宿主 id 空间重新分配，
// 不再落在 0x0C 区间里，用这两个集合按"外部实现"处理（与 modules 覆盖的签名 id 同口径）。
struct ExternalDeclarations {
    const std::set<u32>* handlers = nullptr;    // project::MergedProject::importedHandlerIds
    const std::set<u32>* assemblies = nullptr;  // project::MergedProject::importedAssemblyIds
};

// modules 可为空；非空时把落在模块声明 id 区间（0x0C 段）里的子程序当外部声明，
// 不计入 unreachable——它们的实现在 .ec 里，本工程没有可删的代码。
// external 可为空；合并模型里模块代码的新 id 走这一路。
[[nodiscard]] Reachability AnalyzeReachability(const program::ProgramModel& model,
                                               const program::ClassModel& classes,
                                               text::Charset charset,
                                               const eobjparse::sections::SystemInfo* systemInfo,
                                               const eobjparse::sections::ProgramResource* resource,
                                               const eobjparse::sections::ModuleRecords* modules = nullptr,
                                               const ExternalDeclarations* external = nullptr,
                                               std::span<const u32> additionalRoots = {}, bool deferDecodeFailures = false);

// 使用已编译条件筛选的调用图；普通分析仍自行从存档解码所有调用。
[[nodiscard]] Reachability AnalyzeReachableCalls(const program::ProgramModel& model,
    const program::ClassModel& classes, const eobjparse::sections::SystemInfo* systemInfo, const eobjparse::sections::ProgramResource* resource,
    const eobjparse::sections::ModuleRecords* modules, const ExternalDeclarations* external, const program::CallGraph& graph,
    std::span<const u32> additionalRoots = {}, bool deferDecodeFailures = false, bool pruneStaticClassObjects = false);

}  // namespace easyc::project
