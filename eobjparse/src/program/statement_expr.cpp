#include "statement_internal.hpp"

#include <cmath>
#include <cstdio>
#include <limits>

#include "eobjparse/binary_io.hpp"

namespace eobjparse::program {

namespace {

using detail::kMaxDepth;
using detail::kMaxExprDepth;
using detail::kMaxTokens;

std::string HexId(u32 value) {
    char buffer[16] = {};
    std::snprintf(buffer, sizeof(buffer), "0x%08X", value);
    return buffer;
}

std::string FormatNumber(double value) {
    char buffer[64] = {};
    if (value == std::floor(value) && std::fabs(value) < 1e15)
        std::snprintf(buffer, sizeof(buffer), "%.0f", value);
    else
        std::snprintf(buffer, sizeof(buffer), "%.10g", value);
    return buffer;
}

// 单个令牌的长度（从绝对偏移 at 起）；返回 0 表示越界或结构无法推导。
u32 TokenLength(std::span<const u8> view, std::size_t at, u32 depth) noexcept;

// 引用链：0x38 + u32 声明 ID + 修饰* + 0x37；返回 0 表示结构不完整。
u32 ChainLength(std::span<const u8> view, std::size_t at, u32 depth) noexcept;

// 下标表达式：常量下标（0x3B + u32）、引用链（0x38 起）、嵌套调用（0x21/0x22），
// 以及由元数据指定下标类型的字面量/常量下标（0x1A 文本、0x17 数值、0x24 无符号长整数、0x1B/0x1C 常量）。
u32 IndexLength(std::span<const u8> view, std::size_t at, u32 depth) noexcept {
    if (at >= view.size() || depth > kMaxDepth)
        return 0;
    switch (static_cast<Token>(view[at])) {
        case Token::IntegerArrayIndex:
            return at + 5u <= view.size() ? 5u : 0u;
        case Token::ReferenceBegin:
            return ChainLength(view, at, depth + 1u);
        case Token::CallExpression:
        case Token::CallExpressionVariant:
        case Token::TextLiteral:
        case Token::NumberLiteral:
        case Token::UInt64Literal:
        case Token::ProjectConstant:
        case Token::LibraryConstant:
            return TokenLength(view, at, depth + 1u);
        default:
            return 0u;
    }
}

u32 ChainLength(std::span<const u8> view, std::size_t at, u32 depth) noexcept {
    if (depth > kMaxDepth || at + 5u > view.size())
        return 0u;
    if (view[at] != TokenByte(Token::ReferenceBegin))
        return 0u;
    std::size_t pos = at + 5u;
    u32 guard = 0u;
    while (pos < view.size() && guard++ < kMaxTokens) {
        switch (static_cast<Token>(view[pos])) {
            case Token::ReferenceEnd:
                return static_cast<u32>(pos - at) + 1u;
            case Token::MemberAccess:
                pos += 9u; // 0x39 + u32 成员号 + u32 所属类型
                break;
            case Token::IntegerArrayIndex:
                pos += 5u;
                break;
            case Token::ArrayIndexBegin: {
                const u32 inner = IndexLength(view, pos + 1u, depth + 1u);
                if (inner == 0u)
                    return 0u;
                pos += 1u + inner;
                break;
            }
            case Token::ReferenceBegin: {
                const u32 inner = ChainLength(view, pos, depth + 1u);
                if (inner == 0u)
                    return 0u;
                pos += inner;
                break;
            }
            case Token::CallExpression:
            case Token::CallExpressionVariant: {
                const u32 inner = TokenLength(view, pos, depth + 1u);
                if (inner == 0u)
                    return 0u;
                pos += inner;
                break;
            }
            default:
                return 0u;
        }
        if (pos > view.size())
            return 0u;
    }
    return 0u;
}

// 参数列表：按令牌长度推进，直到遇到 0x01 结束符（含结束符本身）；返回 0 表示越界。
u32 ArgumentsLength(std::span<const u8> view, std::size_t at) noexcept {
    std::size_t pos = at;
    for (u32 count = 0u; pos < view.size() && count < kMaxTokens; ++count) {
        if (view[pos] == TokenByte(Token::ArgumentsEnd))
            return static_cast<u32>(pos - at) + 1u;
        const u32 length = TokenLength(view, pos, 0u);
        if (length == 0u)
            return 0u;
        pos += length;
    }
    return 0u;
}

// 解析调用体（不含首字节 tag）的分段：head（前缀 + 两段文本）、目标位长度、参数列表长度。
bool CallLayout(std::span<const u8> view, std::size_t at, u32& head, u32& target, u32& args) noexcept {
    if (at > view.size() || view.size() - at < 16u)
        return false;
    const u32 firstBytes = ReadU32At(view, at + kCallPrefixTextLenOffset);
    if (firstBytes > view.size() - at - kCallPrefixSecondLenBase)
        return false;
    const std::size_t secondAt = at + kCallPrefixSecondLenBase + firstBytes;
    if (view.size() - secondAt < 4u)
        return false;
    const u32 secondBytes = ReadU32At(view, secondAt);
    if (secondBytes > view.size() - secondAt - 4u)
        return false;
    head = firstBytes + secondBytes + static_cast<u32>(kCallPrefixTargetBase);
    if (head >= view.size() - at)
        return false;
    target = view[at + head] == TokenByte(Token::NoCallTarget)
                 ? 1u
                 : ChainLength(view, at + head, 1u);
    if (target == 0u)
        return false;
    args = ArgumentsLength(view, at + head + target);
    return args != 0u;
}

u32 FormatLength(std::span<const u8> view, std::size_t at, u32 depth) noexcept {
    if (depth > kMaxDepth)
        return 0u;
    u32 head = 0u, target = 0u, args = 0u;
    if (!CallLayout(view, at, head, target, args))
        return 0u;
    return head + target + args;
}

u32 TokenLength(std::span<const u8> view, std::size_t at, u32 depth) noexcept {
    if (depth > kMaxDepth || at >= view.size())
        return 0u;
    const auto token = static_cast<Token>(view[at]);
    switch (token) {
        case Token::ArgumentsEnd:
            return 1u;
        case Token::NumberLiteral:
        case Token::UInt64Literal:
        case Token::DateTimeLiteral:
        case Token::SdkTypeElement:
            return view.size() - at >= 9u ? 9u : 0u;
        case Token::BooleanLiteral:
            return view.size() - at >= 3u ? 3u : 0u;
        case Token::TextLiteral: {
            if (view.size() - at < 5u)
                return 0u;
            const u32 len = ReadU32At(view, at + 1u);
            return len <= view.size() - at - 5u ? len + 5u : 0u;
        }
        case Token::ProjectConstant:
        case Token::LibraryConstant:
        case Token::SubprogramAddress:
            return view.size() - at >= 5u ? 5u : 0u;
        case Token::VariableReference: {
            // 0x1D 仅用于参数位包装，本体是紧随其后的 0x38 引用链。
            const u32 length = ChainLength(view, at + 1u, depth + 1u);
            return length == 0u ? 0u : length + 1u;
        }
        case Token::ArrayLiteralBegin: {
            std::size_t pos = at + 1u;
            u32 guard = 0u;
            while (pos < view.size() && view[pos] != TokenByte(Token::ArrayLiteralEnd) &&
                   guard++ < kMaxTokens) {
                const u32 length = TokenLength(view, pos, depth + 1u);
                if (length == 0u)
                    return 0u;
                pos += length;
            }
            if (pos >= view.size())
                return 0u;
            return static_cast<u32>(pos - at) + 1u;
        }
        case Token::CallExpression:
        case Token::CallExpressionVariant: {
            const u32 length = FormatLength(view, at + 1u, depth + 1u);
            return length == 0u ? 0u : length + 1u;
        }
        default:
            return 1u;
    }
}

Argument DecodeExpression(std::span<const u8> view, std::size_t at, text::Charset charset, u32 depth);
std::vector<Argument> DecodeArguments(std::span<const u8> view, std::size_t at, u32 limit,
                                      text::Charset charset, u32 depth);

Argument DecodeIndex(std::span<const u8> view, std::size_t at, text::Charset charset,
                     u32 depth, u32& span) {
    span = IndexLength(view, at, depth);
    Argument node;
    if (span == 0u) {
        node.kind = Argument::Kind::Other;
        return node;
    }
    switch (static_cast<Token>(view[at])) {
        case Token::IntegerArrayIndex:
            node.kind = Argument::Kind::Number;
            node.token = view[at];
            node.id = ReadU32At(view, at + 1u);
            node.text = std::to_string(node.id);
            break;
        case Token::ReferenceBegin:
            node = detail::DecodeChain(view, at, charset, depth + 1u, span);
            node.span = span;
            break;
        default:
            node = DecodeExpression(view, at, charset, depth + 1u);
            break;
    }
    return node;
}

Argument DecodeExpression(std::span<const u8> view, std::size_t at, text::Charset charset, u32 depth) {
    Argument argument;
    if (at >= view.size())
        return argument;
    const auto token = static_cast<Token>(view[at]);
    argument.token = view[at];
    argument.span = TokenLength(view, at, 0u);
    switch (token) {
        case Token::EmptyArgument:
            argument.kind = Argument::Kind::Empty;
            break;
        case Token::NumberLiteral:
            argument.kind = Argument::Kind::Number;
            argument.number = ReadF64At(view, at + 1u);
            argument.text = FormatNumber(argument.number);
            break;
        case Token::BooleanLiteral:
            argument.kind = Argument::Kind::Boolean;
            argument.number = ReadU16At(view, at + 1u) != 0u ? 1.0 : 0.0;
            argument.text = argument.number != 0.0 ? "真" : "假";
            break;
        case Token::UInt64Literal:
            argument.kind = Argument::Kind::UInt64;
            argument.integer = ReadU64At(view, at + 1u);
            argument.text = std::to_string(argument.integer);
            break;
        case Token::DateTimeLiteral:
            argument.kind = Argument::Kind::DateTime;
            argument.number = ReadF64At(view, at + 1u);
            argument.text = "日期(" + std::to_string(ReadU32At(view, at + 1u)) + "," +
                            std::to_string(ReadU32At(view, at + 5u)) + ")";
            break;
        case Token::TextLiteral: {
            argument.kind = Argument::Kind::Text;
            const u32 len = ReadU32At(view, at + 1u);
            if (at + 5u <= view.size() && len <= view.size() - at - 5u) {
                argument.text = text::DecodeToUtf8(
                    std::string_view(reinterpret_cast<const char*>(view.data() + at + 5u), len),
                    charset);
            }
            break;
        }
        case Token::SdkTypeElement:
            argument.owner = ReadU32At(view, at + 1u);
            argument.id = ReadU32At(view, at + 5u);
            argument.text = std::string(TokenName(argument.token));
            break;
        case Token::ProjectConstant:
        case Token::LibraryConstant:
        case Token::SubprogramAddress:
            argument.kind = Argument::Kind::Constant;
            argument.id = ReadU32At(view, at + 1u);
            argument.text = HexId(argument.id);
            break;
        case Token::ArrayLiteralBegin: {
            argument.text = std::string(TokenName(argument.token));
            if (depth < kMaxExprDepth && argument.span >= 2u) {
                argument.args = DecodeArguments(view, at + 1u, argument.span - 2u, charset, depth + 1u);
            }
            break;
        }
        case Token::VariableReference: {
            u32 span = 0u;
            argument = detail::DecodeChain(view, at + 1u, charset, depth, span);
            argument.span = span == 0u ? 0u : span + 1u;
            break;
        }
        case Token::CallExpression:
            if (IsEmptyCallPlaceholder(view, at)) {
                argument.kind = Argument::Kind::Empty;
                argument.callOffset = static_cast<u32>(at);
                argument.command = 0u;
                argument.library = CallLibrary::kPendingText;
                argument.callFlags = ReadU16At(view, at + kCallFlagsOffset);
                argument.span = 19u;
                break;
            }
            [[fallthrough]];
        case Token::CallExpressionVariant: {
            argument.kind = Argument::Kind::Call;
            argument.callOffset = static_cast<u32>(at);
            argument.command = ReadU32At(view, at + kCallCommandOffset);
            argument.library = ReadU16At(view, at + kCallLibraryOffset);
            argument.callFlags = ReadU16At(view, at + kCallFlagsOffset);
            argument.text = "调用 " + HexId(argument.command);
            u32 head = 0u, target = 0u, args = 0u;
            if (depth < kMaxExprDepth && CallLayout(view, at + 1u, head, target, args)) {
                if (target > 1u) {
                    u32 receiverSpan = 0u;
                    Argument receiver =
                        detail::DecodeChain(view, at + 1u + head, charset, depth + 1u, receiverSpan);
                    if (receiverSpan != 0u)
                        argument.receiver.push_back(std::move(receiver));
                }
                argument.args = DecodeArguments(view, at + 1u + head + target,
                                                args > 0u ? args - 1u : 0u, charset, depth + 1u);
            }
            break;
        }
        default:
            argument.kind = Argument::Kind::Other;
            argument.text = std::string(TokenName(view[at]));
            break;
    }
    return argument;
}

std::vector<Argument> DecodeArguments(std::span<const u8> view, std::size_t at, u32 limit,
                                      text::Charset charset, u32 depth) {
    std::vector<Argument> arguments;
    std::size_t pos = at;
    while (pos < view.size() && pos - at < limit) {
        const auto token = static_cast<Token>(view[pos]);
        if (token == Token::ArgumentsEnd)
            break;
        const u32 span = TokenLength(view, pos, 0u);
        if (span == 0u)
            break;
        arguments.push_back(DecodeExpression(view, pos, charset, depth));
        pos += span;
    }
    return arguments;
}

} // namespace

namespace detail {

std::string HexByte(u8 value) {
    char buffer[4] = {};
    std::snprintf(buffer, sizeof(buffer), "%02X", value);
    return buffer;
}

u32 StatementRowLength(std::span<const u8> view, std::size_t at) noexcept {
    if (at >= view.size() || !IsStatementTag(view[at]))
        return 1u;
    const u32 length = FormatLength(view, at + 1u, 0u);
    return length == 0u ? 0u : length + 1u;
}

u32 StatementSpan(std::span<const u8> view, std::size_t at) noexcept {
    if (at >= view.size())
        return 0u;
    if (!IsStatementTag(view[at]))
        return 1u;
    const u32 length = FormatLength(view, at + 1u, 0u);
    if (length == 0u)
        return 0u;
    u32 span = length + 1u;
    const u16 library = ReadU16At(view, at + kCallLibraryOffset);
    const u16 flags = ReadU16At(view, at + kCallFlagsOffset);
    if (IsFoldedBlockHeader(view[at], library, flags)) {
        const u32 command = ReadU32At(view, at + kCallCommandOffset);
        if (command > view.size() - at - span ||
            command > std::numeric_limits<u32>::max() - span) {
            return 0u;
        }
        span += command;
    }
    return span;
}

// 解码引用链：0x38 + u32 声明 ID + 修饰* + 0x37。
// 若根 ID 为 kCallResultReferenceId（0x0500FFFE）且紧跟 0x3A 0x21，则把后续调用作为链根。
Argument DecodeChain(std::span<const u8> view, std::size_t at, text::Charset charset,
                     u32 depth, u32& span) {
    Argument node;
    span = 0u;
    if (at >= view.size())
        return node;
    if (view[at] == TokenByte(Token::NoCallTarget)) {
        node.kind = Argument::Kind::None;
        span = 1u;
        return node;
    }
    if (view[at] != TokenByte(Token::ReferenceBegin)) {
        node.kind = Argument::Kind::Other;
        node.text = HexId(ReadU32At(view, at + 1u));
        span = 1u;
        return node;
    }
    node.kind = Argument::Kind::Variable;
    node.token = view[at];
    node.id = ReadU32At(view, at + 1u);
    node.text = HexId(node.id);
    std::size_t pos = at + 5u;
    if (node.id == kCallResultReferenceId && pos + 2u <= view.size() &&
        view[pos] == TokenByte(Token::ArrayIndexBegin) &&
        view[pos + 1u] == TokenByte(Token::CallExpression)) {
        const u32 callBytes = TokenLength(view, pos + 1u, depth + 1u);
        if (callBytes != 0u) {
            node = DecodeExpression(view, pos + 1u, charset, depth + 1u);
            pos += 1u + callBytes; // 0x3A 在此处仅作为调用结果根的占位标记
        }
    }
    u32 guard = 0u;
    while (pos < view.size() && guard++ < kMaxTokens) {
        switch (static_cast<Token>(view[pos])) {
            case Token::MemberAccess: {
                if (pos + 9u > view.size()) {
                    span = static_cast<u32>(pos - at);
                    return node;
                }
                Argument accessor;
                accessor.kind = Argument::Kind::Member;
                accessor.token = view[pos];
                accessor.id = ReadU32At(view, pos + 1u);
                accessor.owner = ReadU32At(view, pos + 5u);
                node.accessors.push_back(std::move(accessor));
                pos += 9u;
                break;
            }
            case Token::ArrayIndexBegin: {
                ++pos;
                if (depth >= kMaxExprDepth) {
                    span = static_cast<u32>(pos - at);
                    return node;
                }
                u32 innerSpan = 0u;
                Argument accessor;
                accessor.kind = Argument::Kind::Index;
                accessor.token = TokenByte(Token::ArrayIndexBegin);
                accessor.args.push_back(DecodeIndex(view, pos, charset, depth + 1u, innerSpan));
                if (innerSpan == 0u) {
                    span = static_cast<u32>(pos - at);
                    return node;
                }
                node.accessors.push_back(std::move(accessor));
                pos += innerSpan;
                break;
            }
            case Token::IntegerArrayIndex: {
                Argument accessor;
                accessor.kind = Argument::Kind::Index;
                Argument indexNode;
                indexNode.kind = Argument::Kind::Number;
                indexNode.token = view[pos];
                indexNode.id = ReadU32At(view, pos + 1u);
                indexNode.text = std::to_string(indexNode.id);
                accessor.args.push_back(std::move(indexNode));
                node.accessors.push_back(std::move(accessor));
                pos += 5u;
                break;
            }
            case Token::CallExpression:
            case Token::CallExpressionVariant: {
                Argument accessor = DecodeExpression(view, pos, charset, depth + 1u);
                accessor.kind = Argument::Kind::Other;
                accessor.text.clear();
                node.accessors.push_back(std::move(accessor));
                const u32 inner = TokenLength(view, pos, depth + 1u);
                if (inner == 0u) {
                    span = static_cast<u32>(pos - at);
                    return node;
                }
                pos += inner;
                break;
            }
            case Token::ReferenceBegin: {
                u32 innerSpan = 0u;
                Argument nested = DecodeChain(view, pos, charset, depth + 1u, innerSpan);
                if (innerSpan == 0u) {
                    span = static_cast<u32>(pos - at);
                    return node;
                }
                Argument accessor;
                accessor.kind = Argument::Kind::Other;
                accessor.args.push_back(std::move(nested));
                node.accessors.push_back(std::move(accessor));
                pos += innerSpan;
                break;
            }
            case Token::ReferenceEnd:
                ++pos;
                span = static_cast<u32>(pos - at);
                return node;
            default:
                span = static_cast<u32>(pos - at);
                return node;
        }
    }
    span = static_cast<u32>(pos - at);
    return node;
}

void FillStatementFields(std::span<const u8> view, std::size_t at, text::Charset charset,
                         Statement& statement) {
    if (!IsCallStatement(statement.tag))
        return;
    const std::size_t prefix = at + 1u;
    statement.hasCall = true;
    statement.command = ReadU32At(view, prefix + offsetof(CallPrefix, command));
    statement.library = ReadU16At(view, prefix + offsetof(CallPrefix, library));
    statement.flags = ReadU16At(view, prefix + offsetof(CallPrefix, flags));
    const u32 firstBytes = ReadU32At(view, prefix + offsetof(CallPrefix, firstTextBytes));
    const std::size_t firstAt = prefix + sizeof(CallPrefix);
    if (firstAt <= view.size() && firstBytes <= view.size() - firstAt &&
        view.size() - (firstAt + firstBytes) >= 4u) {
        statement.firstText = text::DecodeToUtf8(
            std::string_view(reinterpret_cast<const char*>(view.data() + firstAt), firstBytes),
            charset);
        const u32 secondBytes = ReadU32At(view, firstAt + firstBytes);
        const std::size_t secondAt = firstAt + firstBytes + 4u;
        if (secondBytes <= view.size() - secondAt && secondBytes > 0u &&
            !(secondBytes == 1u && view[secondAt] == 0u)) {
            statement.secondText = text::DecodeToUtf8(
                std::string_view(reinterpret_cast<const char*>(view.data() + secondAt), secondBytes),
                charset);
        }
    }

    u32 head = 0u, target = 0u, args = 0u;
    if (CallLayout(view, prefix, head, target, args)) {
        u32 receiverSpan = 0u;
        statement.receiver = DecodeChain(view, prefix + head, charset, 0u, receiverSpan);
        statement.arguments = DecodeArguments(view, prefix + head + target,
                                              args > 0u ? args - 1u : 0u, charset, 0u);
    }
}

} // namespace detail

bool Argument::IsAbsent() const noexcept {
    return IsAbsentArgument(*this);
}

void Statement::RebaseOffsets(u32 base) noexcept {
    if (base == 0u)
        return;
    offset += base;
    const auto rebaseCall = [base](const auto& self, Argument& arg) -> void {
        if (arg.kind == Argument::Kind::Call ||
            (arg.kind == Argument::Kind::Empty &&
             arg.token == TokenByte(Token::CallExpression))) {
            arg.callOffset += base;
        }
        for (auto* children : {&arg.args, &arg.receiver, &arg.accessors})
            for (auto& child : *children)
                self(self, child);
    };
    rebaseCall(rebaseCall, receiver);
    for (auto& arg : arguments)
        rebaseCall(rebaseCall, arg);
}

std::string_view BlockKindName(BlockKind kind) noexcept {
    switch (kind) {
        case BlockKind::If:     return "如果";
        case BlockKind::IfTrue: return "如果真";
        case BlockKind::Loop:   return "循环";
        case BlockKind::Switch: return "判断";
    }
    return "未知块";
}

bool IsEmptyCallPlaceholder(std::span<const u8> stream, std::size_t at) noexcept {
    return at <= stream.size() && stream.size() - at >= 19u &&
           stream[at] == TokenByte(Token::CallExpression) &&
           ReadU32At(stream, at + kCallCommandOffset) == 0u &&
           ReadU16At(stream, at + kCallLibraryOffset) == CallLibrary::kPendingText &&
           ReadU32At(stream, at + kCallFirstTextLenOffset) == 0u &&
           ReadU32At(stream, at + kCallFirstTextDataOffset) == 0u &&
           stream[at + 17u] == TokenByte(Token::NoCallTarget) &&
           stream[at + 18u] == TokenByte(Token::ArgumentsEnd);
}

bool IsAbsentArgument(const Argument& arg) noexcept {
    return arg.kind == Argument::Kind::Empty ||
           (arg.kind == Argument::Kind::Call &&
            arg.library == CallLibrary::kPendingText &&
            arg.command == 0u &&
            arg.span == 19u &&
            arg.accessors.empty() &&
            arg.receiver.empty() &&
            arg.args.empty());
}

bool IsPureCommentText(std::string_view utf8) noexcept {
    const auto isFullWidthSpaceOrBom = [](std::string_view s, std::size_t pos) noexcept -> bool {
        const auto b0 = static_cast<unsigned char>(s[pos]);
        const auto b1 = static_cast<unsigned char>(s[pos + 1u]);
        const auto b2 = static_cast<unsigned char>(s[pos + 2u]);
        return (b0 == 0xE3u && b1 == 0x80u && b2 == 0x80u) ||
               (b0 == 0xEFu && b1 == 0xBBu && b2 == 0xBFu);
    };
    while (!utf8.empty()) {
        if (static_cast<unsigned char>(utf8.front()) <= 0x20u) {
            utf8.remove_prefix(1u);
        } else if (utf8.size() >= 3u && isFullWidthSpaceOrBom(utf8, 0u)) {
            utf8.remove_prefix(3u);
        } else {
            break;
        }
    }
    while (!utf8.empty()) {
        if (static_cast<unsigned char>(utf8.back()) <= 0x20u) {
            utf8.remove_suffix(1u);
        } else if (utf8.size() >= 3u && isFullWidthSpaceOrBom(utf8, utf8.size() - 3u)) {
            utf8.remove_suffix(3u);
        } else {
            break;
        }
    }
    if (utf8.empty())
        return true;
    if (utf8.front() == '\'')
        return true;
    if (utf8.size() >= 3u &&
        static_cast<unsigned char>(utf8[0]) == 0xE2u &&
        static_cast<unsigned char>(utf8[1]) == 0x80u) {
        const auto b2 = static_cast<unsigned char>(utf8[2]);
        if (b2 == 0x99u || b2 == 0x98u)
            return true;
    }
    return false;
}

u32 EncodedRecordSize(std::span<const u8> stream, std::size_t at) noexcept {
    if (at >= stream.size())
        return 0u;
    return IsStatementTag(stream[at]) ? detail::StatementRowLength(stream, at)
                                      : TokenLength(stream, at, 0u);
}

bool IsBlockOpen(u8 tag) noexcept {
    return IsBlockHeader(tag);
}

} // namespace eobjparse::program
