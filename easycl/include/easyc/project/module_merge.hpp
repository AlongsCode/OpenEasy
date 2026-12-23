#pragma once

// 模块声明合并分析：把宿主 0x0C 区间内的模块签名副本映射到 .ec 真实声明 id，供重定位与合并使用。

#include <cstddef>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "easyc/program/model.hpp"
#include "easyc/project/module_loader.hpp"
#include "eobjparse/sections/extended_attributes.hpp"
#include "eobjparse/sections/lost_program.hpp"
#include "eobjparse/sections/module_record.hpp"
#include "eobjparse/sections/resource.hpp"
#include "easyc/types.hpp"
#include "easyc/util/text.hpp"

namespace easyc::project {

// 声明类别（与 0x0C 区间的高 4 位一一对应）。
enum class ModuleDeclKind : u8 {
    DataType = 1,
    Handler = 4,
    Global = 5,
    Constant = 8,
    Assembly = 9,
    DllCommand = 10,
    AssemblyVariable,  // 类里的成员变量，不在 0x0C 区间里（按类名+变量名绑定）
};

[[nodiscard]] std::string_view ModuleDeclKindName(ModuleDeclKind kind);

struct ModuleAlias {
    ModuleDeclKind kind = ModuleDeclKind::Handler;
    u32 hostId = 0;    // 宿主签名声明 id（0x0C 区间里的旧 id）
    u32 moduleId = 0;  // 模块真实声明 id；0 = 未绑定
    std::string name;
    bool ambiguous = false;          // 模块里同名/同签名声明不唯一
    bool signatureMismatch = false;  // 子程序/Dll 签名与宿主签名不一致
    std::string detail;              // 未绑定/歧义/签名差异说明（-v 打印）
    bool container = false;          // 模块过程容器（__HIDDEN_TEMP_MOD__ 这类非类程序集）
};

struct ModuleMergeStats {
    std::string name;  // 模块名（0x0C 记录）
    std::string path;  // 记录里的路径
    bool loaded = false;
    Diagnostic error;  // 加载失败原因（缺失/解密失败）
    std::size_t hostSignatures = 0;     // 归到本模块的宿主签名声明数
    std::size_t moduleDeclarations = 0; // 模块里的声明总数（程序段五类 + 资源常量）
    std::vector<ModuleAlias> aliases;

    [[nodiscard]] std::size_t Matched() const;
    [[nodiscard]] std::size_t Unmatched() const;
    [[nodiscard]] std::size_t Ambiguous() const;
    [[nodiscard]] std::size_t SignatureMismatches() const;
    [[nodiscard]] std::size_t Containers() const;
};

struct ModuleMergeReport {
    std::vector<ModuleMergeStats> modules;
    std::size_t hostSignatures = 0;  // 所有模块区间覆盖的宿主声明总数
    std::size_t unclaimed = 0;       // 落在缺失模块区间里、无法合并的宿主声明
    std::vector<Diagnostic> diagnostics;  // 0x0C 区间/声明集合的结构问题
};

// hostResource 可为空（不分析常量）；charset 用来解模块的声明名与资源常量名。
[[nodiscard]] ModuleMergeReport AnalyzeModuleMerge(const program::ProgramModel& host,
                                                   const eobjparse::sections::ProgramResource* hostResource,
                                                   const eobjparse::sections::ModuleRecords& records,
                                                   const ModuleLoadResult& modules,
                                                   text::Charset charset);

// 合并后的工程：模型里的字节都按值持有（`krnln::bytes`），不再指向宿主/模块归档；
// modules 保留是为了携带模块来源信息（报告/诊断/导出），不是字节生命周期依赖。
struct MergedProject {
    program::ProgramModel model;
    eobjparse::sections::LostProgram savedNames;
    ModuleLoadResult modules;
    ModuleMergeReport report;
    // 合并后的程序资源段：宿主资源 + 各模块资源（窗体/组件/菜单/常量，id 已在新空间重分配）。
    // 资源字节同样按值持有，不依赖宿主的 Archive 或 modules 里的模块归档。
    eobjparse::sections::ProgramResource resource;
    // 合并后的 0x12 扩展属性（宿主扩展属性 + 各 .ec 模块扩展属性，targetId/ownerId 已重映射）。
    eobjparse::sections::ExtendedAttributes extendedAttributes;
    std::expected<std::vector<u32>, Diagnostic> moduleInitializers;
    std::vector<Diagnostic> diagnostics;
    std::size_t removedSignatures = 0;   // 摘掉的宿主签名声明数（有模块真实声明接上的）
    std::size_t preservedSignatures = 0; // 匹配不到真实声明、保守保留的宿主签名数
    std::size_t importedDeclarations = 0;
    std::size_t injectedThis = 0;  // 给模块类方法补的隐式 _自身 参数个数（原版 4E7150 注入）
    std::size_t mergedConstants = 0;    // 宿主签名常量接到模块真实常量的条数
    std::size_t importedForms = 0;      // 合并进来的模块窗体数
    std::size_t importedUnits = 0;      // 合并进来的模块组件数（含窗口自身那条 unit）
    std::size_t importedConstants = 0;  // 合并进来的模块资源常量数
    // 合并进来的模块声明的新 id：它们的实现在 .ec 里，可达性分析当"本工程之外"处理，
    // 不计入未达（与 eobjparse::sections::ModuleRecords 覆盖的宿主签名 id 同一口径，只是 id 已重分配）。
    std::map<u32, std::size_t> implicitArgumentCounts;
    std::shared_ptr<const program::IdMap> hostMap;
    std::vector<std::shared_ptr<const program::IdMap>> moduleMaps;
    std::set<u32> importedHandlerIds;
    std::set<u32> importedAssemblyIds;
};

// 第二步：模块声明在宿主 id 空间重新分配 id（保留 kind/scope 字节），模块内声明引用通过
// Handler::idMap 在解码期重映射（不重写语句流字节）；宿主签名声明摘除、用别名表把宿主旧 id
// 接到模块真实声明（宿主处理器的 idMap），再合并集合；模块资源段（窗体/组件/菜单/常量）
// 也一起合并进 resource（模块资源 id 走同一张重映射表）。
// hostResource 可为空（没有资源模型时不做常量/资源合并）。
// 模块没加载时保留宿主签名（与 AnalyzeModuleMerge 的报告一致）。
[[nodiscard]] MergedProject MergeModules(const program::ProgramModel& host,
                                         const eobjparse::sections::ModuleRecords& records,
                                         ModuleLoadResult modules,
                                         const eobjparse::sections::ProgramResource* hostResource,
                                         text::Charset charset,
                                         const ModuleMergeReport& report,
                                         const eobjparse::sections::LostProgram* savedNames = nullptr,
                                         const eobjparse::sections::ExtendedAttributes* hostAttributes = nullptr);

}  // namespace easyc::project
