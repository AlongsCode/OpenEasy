#include "eobjparse/program/token.hpp"

namespace eobjparse::program {

std::string_view TokenName(std::uint8_t byte) noexcept {
    switch (static_cast<Token>(byte)) {
        case Token::ArgumentsEnd: return "参数结束";
        case Token::EmptyArgument: return "空参数";
        case Token::NumberLiteral: return "数字";
        case Token::BooleanLiteral: return "逻辑";
        case Token::DateTimeLiteral: return "日期时间";
        case Token::TextLiteral: return "文本";
        case Token::ProjectConstant: return "工程常量";
        case Token::LibraryConstant: return "库常量";
        case Token::VariableReference: return "变量";
        case Token::SubprogramAddress: return "子程序指针";
        case Token::ArrayLiteralBegin: return "数组开始";
        case Token::ArrayLiteralEnd: return "数组结束";
        case Token::CallExpression: return "调用表达式";
        case Token::CallExpressionVariant: return "调用表达式变体";
        case Token::SdkTypeElement: return "库类型元素";
        case Token::UInt64Literal: return "64 位整数";
        case Token::NoCallTarget: return "无目标";
        case Token::ReferenceEnd: return "引用结束";
        case Token::ReferenceBegin: return "引用开始";
        case Token::MemberAccess: return "成员访问";
        case Token::ArrayIndexBegin: return "下标开始";
        case Token::IntegerArrayIndex: return "整数下标";
        case Token::ElseSeparator: return "否则";
        case Token::IfBranchEnd: return "如果分支结束";
        case Token::IfTrueBranchEnd: return "如果真分支结束";
        case Token::CaseBranchEnd: return "分支结束";
        case Token::DefaultBranchEnd: return "默认分支结束";
        case Token::LoopBodyEnd: return "循环体结束";
        case Token::CallStatement: return "调用";
        case Token::IfStatement: return "如果";
        case Token::IfTrueStatement: return "如果真";
        case Token::SwitchBegin: return "判断";
        case Token::CaseStatement: return "判断分支";
        case Token::DefaultSeparator: return "默认";
        case Token::LoopBegin: return "循环";
        case Token::LoopTail: return "循环尾";
        case Token::IfEnd: return "如果结束";
        case Token::IfTrueEnd: return "如果真结束";
        case Token::SwitchEnd: return "判断结束";
        case Token::EditPlaceholder: return "占位";
    }
    return "未知令牌";
}

} // namespace eobjparse::program
