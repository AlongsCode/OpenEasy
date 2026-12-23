#include "easyc/program/names.hpp"

#include "edk/ids.hpp"

namespace easyc::program
{

    void NameIndex::Add(u32 id, std::string_view name)
    {
        if (name.empty())
            return;
        byId_.emplace(id, std::string(name));
        byLow24_.emplace(id & edk::ids::kLow24Mask, std::string(name));
    }

    const std::string *NameIndex::Find(u32 id) const
    {
        if (const auto found = byId_.find(id); found != byId_.end())
            return &found->second;
        // 低 24 位兜底：跨工程/模块的引用可能只带低 24 位。
        if (const auto found = byLow24_.find(id & edk::ids::kLow24Mask); found != byLow24_.end())
            return &found->second;
        return nullptr;
    }

} // namespace easyc::program
