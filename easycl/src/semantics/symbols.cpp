#include "easyc/semantics/symbols.hpp"

#include <algorithm>

#include "edk/ids.hpp"

namespace easyc::semantics {

bool Scope::Add(Symbol symbol, bool allowDuplicateName) {
    // id 必须有；名字可以为空——全局变量表里存在"只有 id、没有名字"的匿名记录，
    // 引用方只带 id，所以这类符号要按 id/低 24 位可查，只是不进名字索引。
    if (symbol.id == 0)
        return false;
    if (byId_.find(symbol.id) != byId_.end())
        return false;
    if (!symbol.name.empty() && !allowDuplicateName &&
        byName_.find(symbol.name) != byName_.end())
        return false;
    const u32 low24 = symbol.id & edk::ids::kLow24Mask;
    const auto low = byLow24_.find(low24);
    if (low != byLow24_.end() && low->second.kind == symbol.kind)
        return false;  // 同一种类的低 24 位冲突：引用会歧义
    byLow24_.emplace(low24, symbol);
    if (!symbol.name.empty())
        byName_.try_emplace(symbol.name, symbol.id);
    byId_.emplace(symbol.id, std::move(symbol));
    return true;
}

const Symbol* Scope::FindById(u32 id) const {
    if (const auto found = byId_.find(id); found != byId_.end())
        return &found->second;
    // 低 24 位回退：引用可能只保留低 24 位（模块/跨工程）。
    if (const auto found = byLow24_.find(id & edk::ids::kLow24Mask); found != byLow24_.end())
        return &found->second;
    return parent_ ? parent_->FindById(id) : nullptr;
}

const Symbol* Scope::FindByName(std::string_view name) const {
    if (const auto found = byName_.find(name); found != byName_.end())
        return FindById(found->second);
    return parent_ ? parent_->FindByName(name) : nullptr;
}

const Symbol* Scope::FindBySourceName(std::string_view name) const {
    if (const auto exact = byName_.find(name); exact != byName_.end())
        return FindById(exact->second);
    const auto fold = [](unsigned char ch) {
        return ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch;
    };
    const auto found = std::ranges::find_if(byName_, [&](const auto& entry) {
        return std::ranges::equal(entry.first, name, {}, fold, fold);
    });
    return found != byName_.end() ? FindById(found->second) :
        parent_ ? parent_->FindBySourceName(name) : nullptr;
}

}  // namespace easyc::semantics
