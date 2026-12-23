#pragma once

// id 重映射表：模块合并后在解码层将声明 id（变量/常量/子程序/成员）重映射到宿主 id 空间。

#include <map>

#include "easyc/program/statement.hpp"
#include "easyc/types.hpp"

namespace easyc::program {

class IdMap {
public:
    void Add(u32 from, u32 to);

    // 库调用使用从零开始的槽号，库类型的高字则从一开始。
    void AddLibrary(u16 source, u16 target);
    [[nodiscard]] u16 Library(u16 slot) const;
    [[nodiscard]] u32 Type(u32 type) const;
    [[nodiscard]] bool Empty() const { return map_.empty() && libraries_.empty(); }

    // 没登记过的 id 原样返回。
    [[nodiscard]] u32 Apply(u32 id) const;
    [[nodiscard]] bool Contains(u32 id) const;
    [[nodiscard]] std::size_t Size() const { return map_.size(); }
    [[nodiscard]] const std::map<u32, u32>& Entries() const { return map_; }

private:
    std::map<u32, u32> map_;
    std::map<u16, u16> libraries_;
};

// 把表达式/语句里的声明 id 换掉（递归）。
void ApplyIdMap(Argument& argument, const IdMap& map);
void ApplyIdMap(Statement& statement, const IdMap& map);

}  // namespace easyc::program
