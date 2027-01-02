#include "easyc/program/variables.hpp"

#include "edk/ids.hpp"

namespace easyc::program {

void VariableIndex::Add(u32 id, u32 type, std::string_view name, u16 dimensions) {
    if (id == 0)
        return;
    if (byId_.find(id) != byId_.end())
        return;
    const std::size_t index = entries_.size();
    entries_.push_back(VariableInfo{id, type, dimensions, std::string(name)});
    byId_.emplace(id, index);
    byLow24_.emplace(id & edk::ids::kLow24Mask, index);
}

const VariableInfo* VariableIndex::Find(u32 id) const {
    if (const auto found = byId_.find(id); found != byId_.end())
        return &entries_[found->second];
    // 低 24 位回退：跨工程/模块的引用可能只带低 24 位。
    if (const auto found = byLow24_.find(id & edk::ids::kLow24Mask); found != byLow24_.end())
        return &entries_[found->second];
    return nullptr;
}

VariableIndex BuildVariableIndex(const ProgramModel& model) {
    VariableIndex index;
    for (const auto& global : model.globals)
        index.Add(global.id, global.type, global.name);
    for (const auto& assembly : model.assemblies)
        for (const auto& variable : assembly.variableList)
            index.Add(variable.id, variable.type, variable.name, variable.dimensions);
    for (const auto& handler : model.handlers) {
        for (const auto& variable : handler.argumentVariables)
            index.Add(variable.id, variable.type, variable.name, variable.dimensions);
        for (const auto& variable : handler.localVariables)
            index.Add(variable.id, variable.type, variable.name, variable.dimensions);
    }
    return index;
}

}  // namespace easyc::program
