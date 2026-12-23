#pragma once

// 语义层：符号表与作用域。
//
// 作用域链：全局（类型/程序集/全局变量） → 程序集（程序集变量） → 子程序（参数/局部变量）。
// 查找同时支持完整 id 和"引用形式"（低 24 位），因为语句里的引用会丢高字节。

#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "easyc/types.hpp"

namespace easyc::semantics {

enum class SymbolKind : u8 {
    Type,
    Assembly,
    Handler,
    Global,
    AssemblyVariable,
    Parameter,
    Local,
    Form,
    Constant,
    External,  // 只出现在名字表里（声明在模块/其它工程），类型未知
};

struct Symbol {
    u32 id = 0;
    SymbolKind kind = SymbolKind::Local;
    std::string name;
    u32 type = 0;
    bool array = false;
    u32 parameterIndex = 0;
    bool optional = false;
    u8 dimensions = 0;
};

class Scope {
public:
    explicit Scope(const Scope* parent = nullptr, bool classMethod = false, bool projectContext = false)
        : parent_(parent), classMethod_(classMethod), projectContext_(projectContext) {}

    // 重复 id 或重复名字都拒绝；调用方据此报"重复定义"。
    // allowDuplicateName：全局表里允许同名（不同 id 的窗口程序集变量会被写进全局表）。
    // 名字可以为空（匿名声明）：只进 id/低 24 位索引，不进名字索引——全局变量表里
    // 存在只有 id、名字为空的记录，语句引用它们的 id 时必须能解析。
    bool Add(Symbol symbol, bool allowDuplicateName = false);

    [[nodiscard]] const Symbol* FindById(u32 id) const;
    [[nodiscard]] const Symbol* FindByName(std::string_view name) const;
    [[nodiscard]] const Symbol* FindBySourceName(std::string_view name) const;
    [[nodiscard]] const Scope* Parent() const { return parent_; }
    [[nodiscard]] bool IsClassMethod() const { return classMethod_; }
    [[nodiscard]] bool HasProjectContext() const { return projectContext_; }

private:
    const Scope* parent_ = nullptr;
    bool classMethod_ = false;
    bool projectContext_ = false;
    std::map<u32, Symbol> byId_;
    std::map<u32, Symbol> byLow24_;
    std::map<std::string, u32, std::less<>> byName_;
};

}  // namespace easyc::semantics
