#pragma once

#include <map>
#include <set>

// 后端发射输入：直接引用已解析的 ProgramModel / 资源段，模型内字节均按值持有（edk::bytes）。

#include <functional>
#include <optional>
#include <span>
#include <string>

#include "easyc/util/text.hpp"
#include "eobjparse/archive/format.hpp"
#include "easyc/program/model.hpp"
#include "easyc/program/source_map.hpp"
#include "easyc/projection/settings.hpp"
#include "easyc/project/compile_conditions.hpp"
#include "eobjparse/sections/extended_attributes.hpp"
#include "eobjparse/sections/initial_modules.hpp"
#include "eobjparse/sections/lost_program.hpp"
#include "eobjparse/sections/resource.hpp"
#include "easyc/project/support_library.hpp"
#include "eobjparse/sections/system_info.hpp"
#include "eobjparse/sections/user_info.hpp"

namespace easyc::projection {

// 发射器的输入：全部是 easyc 已解析的模型（字节按值持有），不复制、不转布局。
struct Input {
    text::Charset runtimeCharset = text::Charset::Gbk;
    bool debugBuild = false;
    // 目标 Clang/LLVM 主版本号（0 表示默认按 LLVM 21+ 规则发射；<=20 时 @llvm.coro.end 返回 i1，>=21 时返回 void）。
    int llvmMajorVersion = 0;
    // 归档（解析来源；模型字节已自持有，后端不需要依赖它存活）。
    const eobjparse::archive::Archive* archive = nullptr;
    // 程序段模型（调用前先跑 program::PrepareStaticLocals，后端的全局变量集合是迁移后的）。
    const program::ProgramModel* program = nullptr;
    // 以下段模型按需提供；缺失时表示工程没有该段（后端按"空"处理）。
    const eobjparse::sections::SystemInfo* systemInfo = nullptr;
    const eobjparse::sections::UserInfo* userInfo = nullptr;
    const eobjparse::sections::ProgramResource* resource = nullptr;
    const eobjparse::sections::InitialModules* initialModules = nullptr;
    std::span<const u32> importedInitializers;
    const eobjparse::sections::LostProgram* savedNames = nullptr;
    const std::map<u32, std::string>* importedHandlerModules = nullptr;
    const std::set<u32>* importedPublicHandlers = nullptr;
    const eobjparse::sections::CompileConditions* compileConditions = nullptr;
    const eobjparse::sections::ExtendedAttributes* extendedAttributes = nullptr;
    std::vector<project::LibraryAttrSchema> libraryAttrSchemas;
    // 各支持库在元数据中声明的原始语言编码（用于离线 MetaAbiView 在字符串统一 UTF-8 后保留非 UTF-8 边界自动转码判定）。
    std::vector<edk::abi::lang> libraryDeclaredLanguages;

    // 源文件路径（原版会把路径写进产物；字节对拍时路径要固定，否则产物必有差异）。
    std::string sourcePath;
    // 宏(...) 编译期插件搜索目录（按优先级排列，查找 <dir>\<插件名>.dll）。
    std::vector<std::string> pluginSearchDirs;
    const program::SourceMap* sourceMap = nullptr;

    Settings settings;
    std::function<std::optional<double>(u16, u16)> findNumericConstant;
    std::function<std::optional<project::LibraryConstantValue>(u16, u16)> findLibraryConstant;
    std::function<std::optional<i32>(u16, u16, u32)> findEnumElement;
    project::UnitEventLookup findUnitEvents;
    std::function<std::optional<project::LibraryUnitProperty>(u16, u16, u32)> findUnitProperty;

    std::function<std::optional<project::LibraryObjectLayout>(u16, u16)> findObjectLayout;
    std::function<std::optional<u32>(u16, u16)> findLibraryTypeState;

    // 调用方绑定已校验的支持库，按项目库号与命令号查询 32 位 SDK 元数据。
    std::function<std::optional<project::LibraryCommandInfo>(u16, u32)> findLibraryCommand;
};

}  // namespace easyc::projection
