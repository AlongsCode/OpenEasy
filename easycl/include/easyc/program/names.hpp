#pragma once

// 名字索引：id → 名字。
//
// 语句里的引用形如 `(声明 id 的低 24 位 << 8) | 种类字节`，会丢掉作用域高字节
// （例如局部变量 id 0x250130E8 在语句里是 0x0130E838）。所以除了完整 id，
// 还按低 24 位建一份索引：先查完整 id，再按引用规则还原后查。

#include <map>
#include <string>
#include <string_view>

#include "easyc/types.hpp"

namespace easyc::program {

class NameIndex {
public:
    void Add(u32 id, std::string_view name);
    [[nodiscard]] const std::string* Find(u32 id) const;

private:
    std::map<u32, std::string> byId_;
    std::map<u32, std::string> byLow24_;
};

}  // namespace easyc::program
