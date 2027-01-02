#pragma once

// 变量声明索引：声明 id → 类型/名字/维数。
//
// 语句里的引用保存的是声明 id（见 ids.hpp），但不同消费者（IR、调用图、可达性）
// 都要同一个"引用 id → 声明信息"的查找；这里做一次，避免每个模块各建一套 map。
// 查找先按完整 id，再按低 24 位回退查找（跨工程/模块的引用可能只带低 24 位）。

#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "easyc/program/model.hpp"
#include "easyc/types.hpp"

namespace easyc::program {

struct VariableInfo {
    u32 id = 0;
    u32 type = 0;
    u16 dimensions = 0;
    std::string name;  // UTF-8；匿名声明为空
};

class VariableIndex {
public:
    void Add(u32 id, u32 type, std::string_view name, u16 dimensions = 0);

    [[nodiscard]] const VariableInfo* Find(u32 id) const;
    [[nodiscard]] const std::vector<VariableInfo>& Entries() const { return entries_; }

private:
    std::vector<VariableInfo> entries_;
    std::map<u32, std::size_t> byId_;
    std::map<u32, std::size_t> byLow24_;
};

// 全局变量 + 程序集变量 + 所有子程序的参数/局部变量。声明 id 在工程内唯一，
// 同名同 id 的记录出现多次时保留第一次（声明表顺序：全局 → 程序集 → 子程序）。
[[nodiscard]] VariableIndex BuildVariableIndex(const ProgramModel& model);

}  // namespace easyc::program
