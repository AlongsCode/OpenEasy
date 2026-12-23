#pragma once

// 调用图：扫描语句流与嵌套表达式中的用户调用（lib 0xFFFE）及接收者静态类型。

#include <utility>
#include <vector>

#include "easyc/diagnostic.hpp"
#include "easyc/program/model.hpp"
#include "easyc/program/statement.hpp"
#include "easyc/program/variables.hpp"
#include "easyc/types.hpp"
#include "easyc/util/text.hpp"

namespace easyc::program {

enum class CallKind : u8 {
    Statement,  // 语句级调用（含语句级方法调用）
    Nested,     // 表达式里的调用（参数/接收者/下标里的嵌套调用）
};

struct CallSite {
    u32 caller = 0;        // 调用方子程序 id
    u32 offset = 0;        // 语句流偏移（诊断/去重用）
    CallKind kind = CallKind::Statement;
    u16 library = 0;
    u32 command = 0;       // 库号 0xFFFE 时是子程序 id
    u32 receiverType = 0;  // 方法调用：接收者静态类型（类 id）；0 = 无接收者/未知
    bool hasReceiver = false;  // 是否带接收者（对象.方法），不要求接收者类型已知
};

// 子程序指针（token 0x1E）的取值点：经函数指针的调用是可达边，不能漏。
struct AddressSite {
    u32 owner = 0;      // 取地址的子程序 id
    u32 offset = 0;     // 语句流偏移
    u32 handlerId = 0;  // 被取地址的子程序 id
};

struct CallFailure {
    u32 handlerId = 0;
    Diagnostic diagnostic;
};

struct CallGraph {
    std::vector<CallSite> sites;
    std::vector<AddressSite> addressTaken;
    // {referencing handler ID, referenced variable ID}
    std::vector<std::pair<u32, u32>> variableReferences;
    // 语句流无法解码的子程序（语料里应为空；分析方据此决定是否保守放行）。
    std::vector<CallFailure> failures;
};

// 遍历一个表达式里所有调用节点：含自身、参数、链上的下标表达式、调用接收者。
// 回调参数是 Argument::Kind::Call 的节点。
template <typename Fn>
void ForEachExpressionCall(const Argument& argument, Fn&& fn) {
    using Kind = Argument::Kind;
    if (argument.kind == Kind::Call)
        fn(argument);
    for (const auto& child : argument.args)
        ForEachExpressionCall(child, fn);
    for (const auto& child : argument.accessors)
        ForEachExpressionCall(child, fn);
    for (const auto& child : argument.receiver)
        ForEachExpressionCall(child, fn);
}

// 遍历一个表达式里的子程序指针常量（token 0x1E）：函数指针调用的可达边来源。
template <typename Fn>
void ForEachSubprogramPointer(const Argument& argument, Fn&& fn) {
    using Kind = Argument::Kind;
    if (argument.kind == Kind::Constant &&
        argument.token == static_cast<u8>(eobjparse::program::Token::SubprogramAddress))
        fn(argument);
    for (const auto& child : argument.args)
        ForEachSubprogramPointer(child, fn);
    for (const auto& child : argument.accessors)
        ForEachSubprogramPointer(child, fn);
    for (const auto& child : argument.receiver)
        ForEachSubprogramPointer(child, fn);
}

// 接收者链根的静态类型：根是变量时取声明类型，根是调用结果时未知（0）。
[[nodiscard]] u32 ReceiverType(const VariableIndex& variables, const Argument& receiver);

// 扫描全部子程序。语句流解码失败记进 failures，不中断（与该行回退的语义检查一致）。
[[nodiscard]] CallGraph BuildCallGraph(const ProgramModel& model, text::Charset charset,
                                       const VariableIndex& variables);

}  // namespace easyc::program
