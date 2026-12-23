#pragma once

// 程序段（0x03）语义模型 —— 直接复用 eobjparse::sections::Program 及其全部记录类型，
// 仅在编译期派生类 ProgramModel 上附加模块合并所需的惰性 handlerIdMaps 侧表。

#include <memory>
#include <set>
#include <unordered_map>

#include "easyc/types.hpp"
#include "eobjparse/sections/program.hpp"

namespace easyc::program {

class IdMap;

using LibraryRequirement = eobjparse::sections::LibraryRequirement;
using LibraryDescriptor = eobjparse::sections::LibraryDescriptor;
using Variable = eobjparse::sections::Variable;
using GlobalVariable = eobjparse::sections::Variable;
using HandlerCode = eobjparse::sections::HandlerCode;
using Handler = eobjparse::sections::Handler;
using Assembly = eobjparse::sections::Assembly;
using DataType = eobjparse::sections::DataType;
using DllCommand = eobjparse::sections::DllCommand;

struct ProgramModel : eobjparse::sections::Program {
    using eobjparse::sections::Program::Program;
    ProgramModel() = default;
    ProgramModel(eobjparse::sections::Program&& base) noexcept
        : eobjparse::sections::Program(std::move(base)) {}
    ProgramModel(const eobjparse::sections::Program& base)
        : eobjparse::sections::Program(base) {}

    // 模块合并后的子程序 id 重映射表（handlerId -> IdMap；正常未合并工程为空）。
    std::unordered_map<u32, std::shared_ptr<const IdMap>> handlerIdMaps;
    // 模块合并后来自导入 .ec 的子程序与程序集 id（未合并工程为空）。
    std::set<u32> importedHandlerIds;
    std::set<u32> importedAssemblyIds;

    [[nodiscard]] bool IsImportedHandler(u32 handlerId) const noexcept {
        return importedHandlerIds.contains(handlerId);
    }

    [[nodiscard]] bool IsImportedAssembly(u32 assemblyId) const noexcept {
        return importedAssemblyIds.contains(assemblyId);
    }

    [[nodiscard]] const IdMap* FindHandlerIdMap(u32 handlerId) const noexcept {
        if (const auto it = handlerIdMaps.find(handlerId); it != handlerIdMaps.end())
            return it->second.get();
        return nullptr;
    }

    [[nodiscard]] std::shared_ptr<const IdMap> HandlerIdMapPtr(u32 handlerId) const noexcept {
        if (const auto it = handlerIdMaps.find(handlerId); it != handlerIdMaps.end())
            return it->second;
        return nullptr;
    }
};

}  // namespace easyc::program
