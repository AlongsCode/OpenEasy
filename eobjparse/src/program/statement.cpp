#include "eobjparse/program/statement.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <limits>
#include <unordered_set>

#include "eobjparse/binary_io.hpp"

namespace eobjparse::program {

namespace {

constexpr u32 kMaxDepth = 64u;
constexpr u32 kMaxExprDepth = 16u;
constexpr u32 kMaxStreamDepth = 256u;
constexpr u32 kMaxTokens = 0x40000u;
constexpr u8 kStreamSeparatorLast = 0x56u;

std::string HexId(u32 value) {
    char buffer[16] = {};
    std::snprintf(buffer, sizeof(buffer), "0x%08X", value);
    return buffer;
}

std::string HexByte(u8 value) {
    char buffer[4] = {};
    std::snprintf(buffer, sizeof(buffer), "%02X", value);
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

bool IsCallLikeTag(u8 byte) noexcept {
    return IsStatementTag(byte) || byte == TokenByte(Token::CallExpressionVariant);
}

// 单个令牌的长度（从绝对偏移 at 起）；返回 0 表示越界或结构无法推导。
u32 TokenLength(std::span<const u8> view, std::size_t at, u32 depth) noexcept;

// 引用链：0x38 + u32 声明 ID + 修饰* + 0x37；返回 0 表示结构不完整。
u32 ChainLength(std::span<const u8> view, std::size_t at, u32 depth) noexcept;

// 下标表达式：常量下标（0x3B + u32）、引用链（0x38 起）、嵌套调用（0x21/0x22），
// 以及受 JSON 类型门控的字面量/常量下标（0x1A 文本、0x17 数值、0x24 无符号长整数、0x1B/0x1C 常量）。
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

// 单条语句在流中的“行长度”（到参数结束符 0x01 为止，不含计数注释后的折叠代码块）。
u32 StatementRowLength(std::span<const u8> view, std::size_t at) noexcept {
    if (at >= view.size() || !IsStatementTag(view[at]))
        return 1u;
    const u32 length = FormatLength(view, at + 1u, 0u);
    return length == 0u ? 0u : length + 1u;
}

// 单条语句在流中的总字节数（包含计数注释尾部紧跟的缩略折叠代码块）。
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

Argument DecodeExpression(std::span<const u8> view, std::size_t at, text::Charset charset, u32 depth);
Argument DecodeChain(std::span<const u8> view, std::size_t at, text::Charset charset, u32 depth, u32& span);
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
            node = DecodeChain(view, at, charset, depth + 1u, span);
            node.span = span;
            break;
        default:
            node = DecodeExpression(view, at, charset, depth + 1u);
            break;
    }
    return node;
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
            argument = DecodeChain(view, at + 1u, charset, depth, span);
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
                        DecodeChain(view, at + 1u + head, charset, depth + 1u, receiverSpan);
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

u8 CloseTagFor(u8 openTag) noexcept {
    switch (static_cast<Token>(openTag)) {
        case Token::IfStatement: return TokenByte(Token::IfEnd);
        case Token::IfTrueStatement: return TokenByte(Token::IfTrueEnd);
        case Token::SwitchBegin: return TokenByte(Token::SwitchEnd);
        case Token::LoopBegin: return TokenByte(Token::LoopTail);
        default: return 0u;
    }
}

struct TreeState {
    const std::vector<Statement>& all;
    std::size_t pos = 0;
};

void ParseBlock(TreeState& state, std::vector<StatementNode>& out, u8 closeTag) {
    while (state.pos < state.all.size()) {
        const Statement& statement = state.all[state.pos];
        if (closeTag != 0u && statement.tag == closeTag) {
            ++state.pos;
            return;
        }
        StatementNode node;
        node.statementIndex = static_cast<u32>(state.pos);
        const u8 openTag = statement.tag;
        ++state.pos;
        if (IsBlockOpen(openTag))
            ParseBlock(state, node.children, CloseTagFor(openTag));
        out.push_back(std::move(node));
    }
}

bool IsStreamBlockEnd(u8 byte) noexcept {
    return byte >= TokenByte(Token::LoopTail) && byte <= TokenByte(Token::SwitchEnd);
}

bool IsStreamSeparator(u8 byte) noexcept {
    return byte >= TokenByte(Token::ElseSeparator) && byte <= kStreamSeparatorLast;
}

bool ParseStreamLevel(std::span<const u8> stream, std::size_t& pos, std::size_t end, u32 depth,
                      text::Charset charset, std::vector<Statement>& out,
                      std::size_t maskedEnd = 0u) {
    if (depth > kMaxStreamDepth)
        return false;
    while (pos + 2u < end) {
        const u8 byte = stream[pos];
        if (IsStreamBlockEnd(byte)) {
            ++pos;
            return true;
        }
        if (IsStreamSeparator(byte)) {
            if (pos + 1u < end && IsStreamBlockEnd(stream[pos + 1u])) {
                pos += 2u;
                return true;
            }
            ++pos;
            continue;
        }
        if (byte == TokenByte(Token::ArgumentsEnd)) {
            ++pos;
            continue;
        }
        if (!IsCallStatement(byte)) {
            ++pos;
            continue;
        }
        const u32 length = StatementRowLength(stream, pos);
        if (length == 0u || pos + length > end)
            return false;
        Statement statement;
        statement.offset = static_cast<u32>(pos);
        statement.tag = byte;
        statement.span = length;
        FillStatementFields(stream.subspan(0, pos + length), pos, charset, statement);
        if (pos < maskedEnd && statement.hasCall)
            statement.flags |= 0x0020u;
        std::size_t next = pos + length;
        if (statement.hasCall &&
            IsMaskedFoldedBlockHeader(statement.tag, statement.library, statement.flags) &&
            statement.command <= end - next) {
            maskedEnd = std::max(maskedEnd, next + static_cast<std::size_t>(statement.command));
        }
        out.push_back(std::move(statement));
        if (byte == TokenByte(Token::LoopTail)) {
            pos = next;
            return true;
        }
        if (IsBlockOpen(byte)) {
            std::size_t child = next;
            if (!ParseStreamLevel(stream, child, end, depth + 1u, charset, out, maskedEnd))
                return false;
            next = child;
        }
        pos = next;
    }
    return true;
}

std::expected<std::vector<Statement>, Diagnostic> DecodeRows(
    std::span<const u8> stream, text::Charset charset, u32 base) {
    std::vector<Statement> statements;
    for (std::size_t at = 0u; at < stream.size();) {
        const u32 span = StatementSpan(stream, at);
        if (span == 0u || span > stream.size() - at) {
            return std::unexpected(MakeError(
                "D0001", "语句在偏移 " + std::to_string(base + at) + " 处无法推导长度（tag 0x" +
                             HexByte(stream[at]) + "）"));
        }
        Statement statement;
        statement.offset = static_cast<u32>(at);
        statement.tag = stream[at];
        statement.span = span;
        FillStatementFields(stream, at, charset, statement);
        statements.push_back(std::move(statement));
        at += span;
    }
    return statements;
}

std::expected<std::vector<Statement>, Diagnostic> DecodeExpandedRows(
    std::span<const u8> stream, text::Charset charset, u32 base, u32 depth,
    bool expandMaskedFolded, bool inheritedMask) {
    if (depth > kMaxDepth)
        return std::unexpected(MakeError("E0001", "缩略程序块嵌套过深"));
    auto rows = DecodeRows(stream, charset, base);
    if (!rows)
        return rows;
    const auto folded = [](const Statement& row) {
        return row.hasCall && IsFoldedBlockHeader(row.tag, row.library, row.flags);
    };
    if (base == 0u && !inheritedMask && std::ranges::none_of(*rows, folded))
        return rows;
    std::vector<Statement> expanded;
    for (auto& row : *rows) {
        const u32 start = row.offset;
        row.RebaseOffsets(base);
        if (inheritedMask && row.hasCall)
            row.flags |= 0x0020u;
        if (!folded(row)) {
            expanded.push_back(std::move(row));
            continue;
        }
        if (row.command > row.span) {
            return std::unexpected(MakeError(
                "E0001", "无效的缩略程序块（偏移 " + std::to_string(row.offset) + "）"));
        }
        const u32 length = row.command;
        row.span -= length;
        const u32 tail = start + row.span;
        const bool masked = IsMaskedStatement(row.flags);
        row.flags &= static_cast<u16>(~0x0008u);
        expanded.push_back(std::move(row));
        if (length == 0u || (masked && !expandMaskedFolded))
            continue;
        auto children = DecodeExpandedRows(
            stream.subspan(tail, length), charset, base + tail, depth + 1u,
            expandMaskedFolded, inheritedMask || masked);
        if (!children)
            return std::unexpected(std::move(children.error()));
        expanded.insert(expanded.end(),
                        std::make_move_iterator(children->begin()),
                        std::make_move_iterator(children->end()));
    }
    return expanded;
}

std::expected<std::vector<Statement>, Diagnostic> StripBetweenStatements(
    std::expected<std::vector<Statement>, Diagnostic> decoded) {
    if (!decoded)
        return decoded;
    const auto betweenStatements = [](const Statement& row) {
        const auto kind = ClassOfToken(row.tag);
        return !row.hasCall && kind != TokenClass::Statement && kind != TokenClass::Separator;
    };
    if (!decoded->empty() && betweenStatements(decoded->back()))
        return std::unexpected(MakeError("E0001", "语句流尾部缺少下一条语句"));
    std::erase_if(*decoded, betweenStatements);
    return decoded;
}

// 5 表重建遍历器（严格对应原版 e.exe:0x4EBB20 / 0x4EBD60 / 0x4EBCF0 / 0x4EBE10 / 0x4EC4D0）。
struct IndexWalker {
    std::span<const u8> code;
    bytes table[kDependencyTableCount];
    bool valid = true;

    explicit IndexWalker(std::span<const u8> statements) noexcept : code(statements) {}

    static void PutU32(bytes& out, u32 value) {
        const u8 le[4] = {
            static_cast<u8>(value & 0xFFu),
            static_cast<u8>((value >> 8u) & 0xFFu),
            static_cast<u8>((value >> 16u) & 0xFFu),
            static_cast<u8>((value >> 24u) & 0xFFu),
        };
        out.append(le, 4u);
    }

    static void SetU32(bytes& out, std::size_t at, u32 value) {
        WriteU32At(out, at, value);
    }

    bool Need(std::size_t at, std::size_t n) noexcept {
        if (at > code.size() || n > code.size() - at) {
            valid = false;
            return false;
        }
        return true;
    }

    std::size_t TokenSize(std::size_t at) noexcept {
        if (!Need(at, 1u))
            return 0u;
        const u32 n = EncodedRecordSize(code, at);
        if (n == 0u)
            valid = false;
        return (n != 0u && Need(at, n)) ? static_cast<std::size_t>(n) : 0u;
    }

    std::size_t Target(std::size_t at, u32 depth) {
        if (depth > kMaxDepth || !Need(at, 1u)) {
            valid = false;
            return 0u;
        }
        if (code[at] == TokenByte(Token::NoCallTarget))
            return 1u;
        std::size_t n = 5u;
        if (!Need(at, n))
            return 0u;
        while (valid && Need(at + n, 1u)) {
            std::size_t step = 0u;
            switch (static_cast<Token>(code[at + n])) {
                case Token::CallExpression:
                case Token::CallExpressionVariant:
                    step = Call(at + n, 0, depth + 1u);
                    break;
                case Token::ReferenceEnd:
                    return n + 1u;
                case Token::ReferenceBegin:
                    step = Target(at + n, depth + 1u);
                    break;
                case Token::MemberAccess:
                    step = 9u;
                    break;
                case Token::ArrayIndexBegin: {
                    if (!Need(at + n + 1u, 1u))
                        return 0u;
                    const auto innerTag = static_cast<Token>(code[at + n + 1u]);
                    if (innerTag == Token::TextLiteral ||
                        innerTag == Token::NumberLiteral ||
                        innerTag == Token::UInt64Literal ||
                        innerTag == Token::ProjectConstant ||
                        innerTag == Token::LibraryConstant) {
                        if (innerTag == Token::ProjectConstant)
                            PutU32(table[kConstantReferences], static_cast<u32>(at + n + 1u));
                        const std::size_t innerLen = TokenSize(at + n + 1u);
                        if (innerLen == 0u)
                            return 0u;
                        step = 1u + innerLen;
                    } else {
                        step = 1u;
                    }
                    break;
                }
                case Token::IntegerArrayIndex:
                    step = 5u;
                    break;
                default:
                    valid = false;
                    return 0u;
            }
            if (step == 0u || !Need(at + n, step))
                return 0u;
            n += step;
        }
        return 0u;
    }

    void Array(std::size_t at) {
        int depth = 0;
        while (valid && Need(at, 1u)) {
            const auto tag = static_cast<Token>(code[at]);
            if (tag == Token::ArrayLiteralBegin) {
                ++depth;
                ++at;
                continue;
            }
            if (tag == Token::ArrayLiteralEnd) {
                if (--depth == 0)
                    return;
                ++at;
                continue;
            }
            if (tag == Token::SubprogramAddress)
                PutU32(table[kCallReferences], static_cast<u32>(at));
            else if (tag == Token::ProjectConstant)
                PutU32(table[kConstantReferences], static_cast<u32>(at));
            const std::size_t n = TokenSize(at);
            if (n == 0u)
                return;
            at += n;
        }
    }

    std::size_t Call(std::size_t at, int indexRow, u32 depth) {
        if (depth > kMaxDepth || !Need(at, 1u)) {
            valid = false;
            return 0u;
        }
        if (!IsCallLikeTag(code[at]))
            return 1u;
        if (!Need(at, kCallFixedHeaderBytes))
            return 0u;
        if (indexRow == 1)
            PutU32(table[kStatementOffsets], static_cast<u32>(at));
        const u16 library = ReadU16At(code, at + kCallLibraryOffset);
        if (library == CallLibrary::kUserSubprogram || library == CallLibrary::kDllCommand)
            PutU32(table[kCallReferences], static_cast<u32>(at));
        const std::size_t first = ReadU32At(code, at + kCallFirstTextLenOffset);
        if (!Need(at + kCallFirstTextDataOffset, first) ||
            !Need(at + kCallFirstTextDataOffset + first, 4u)) {
            return 0u;
        }
        const std::size_t second = ReadU32At(code, at + kCallFirstTextDataOffset + first);
        if (!Need(at + kCallFixedHeaderBytes + first, second))
            return 0u;
        const std::size_t start = at + kCallFixedHeaderBytes + first + second;
        if (!Need(start, 1u))
            return 0u;
        if (code[start] != TokenByte(Token::NoCallTarget))
            PutU32(table[kVariableReferences], static_cast<u32>(at));
        std::size_t n = Target(start, depth + 1u);
        if (n == 0u)
            return 0u;
        std::size_t cursor = start + n;
        const int nestedRows = ((code[at + kCallFlagsOffset] & 1u) != 0u && indexRow == 1) ? 1 : 0;
        while (valid && Need(cursor, 1u)) {
            const auto tag = static_cast<Token>(code[cursor]);
            if (tag == Token::ArgumentsEnd)
                return cursor - at + 1u;
            if (tag == Token::CallExpression || tag == Token::CallExpressionVariant) {
                if (Call(cursor, nestedRows, depth + 1u) == 0u)
                    return 0u;
            } else {
                if (nestedRows != 0)
                    PutU32(table[kStatementOffsets], static_cast<u32>(cursor));
                if (tag == Token::ArrayLiteralBegin) {
                    Array(cursor);
                } else if (tag == Token::VariableReference) {
                    PutU32(table[kVariableReferences], static_cast<u32>(cursor));
                    if (Target(cursor + 1u, depth + 1u) == 0u)
                        return 0u;
                } else if (tag == Token::SubprogramAddress) {
                    PutU32(table[kCallReferences], static_cast<u32>(cursor));
                } else if (tag == Token::ProjectConstant) {
                    PutU32(table[kConstantReferences], static_cast<u32>(cursor));
                }
            }
            n = TokenSize(cursor);
            if (n == 0u)
                return 0u;
            cursor += n;
        }
        return 0u;
    }

    void EraseRowRange(std::size_t first, std::size_t end) {
        auto& offsets = table[kStatementOffsets];
        const std::size_t count = offsets.size() / 4u;
        std::size_t a = 0u;
        while (a < count && ReadU32At(offsets, a * 4u) < first)
            ++a;
        std::size_t b = a;
        while (b < count && ReadU32At(offsets, b * 4u) < end)
            ++b;
        if (b > a)
            offsets.replace(a * 4u, (b - a) * 4u, nullptr, 0u);
    }

    bool Rebuild() {
        std::size_t at = 0u;
        while (at < code.size() && valid) {
            const u8 tag = code[at];
            if (IsBlockHeader(tag)) {
                const u8 kind =
                    tag == TokenByte(Token::LoopBegin)
                        ? static_cast<u8>(BlockKind::Loop)
                        : (tag == TokenByte(Token::IfTrueStatement)
                               ? static_cast<u8>(BlockKind::IfTrue)
                               : (tag == TokenByte(Token::IfStatement)
                                      ? static_cast<u8>(BlockKind::If)
                                      : static_cast<u8>(BlockKind::Switch)));
                table[kBlocks].push_back(kind);
                PutU32(table[kBlocks], static_cast<u32>(at));
                PutU32(table[kBlocks], 0xFFFFFFFFu);
            } else if (IsBlockCloser(tag)) {
                for (std::size_t i = table[kBlocks].size(); i >= kBlockPairRecordBytes;
                     i -= kBlockPairRecordBytes) {
                    const std::size_t entry = i - kBlockPairRecordBytes;
                    if (ReadU32At(table[kBlocks], entry + kBlockPairEndOffset) == 0xFFFFFFFFu) {
                        SetU32(table[kBlocks], entry + kBlockPairEndOffset, static_cast<u32>(at));
                        break;
                    }
                }
            }
            const std::size_t n = Call(at, 1, 0u);
            if (n == 0u)
                return false;
            at += n;
        }
        // 第二遍扫描：剔除计数注释折叠块内部的隐藏语句行偏移（对应原版 e.exe:0x4EBE10）。
        at = 0u;
        while (at < code.size() && valid) {
            const u8 tag = code[at++];
            if (!IsCallLikeTag(tag))
                continue;
            const std::size_t callStart = at - 1u;
            if (!Need(at, 8u))
                return false;
            const std::size_t n = EncodedRecordSize(code, callStart);
            if (n == 0u || !Need(callStart, n))
                return false;
            at = callStart + n;
            const u16 lib = ReadU16At(code, callStart + kCallLibraryOffset);
            const u16 flags = ReadU16At(code, callStart + kCallFlagsOffset);
            if (IsFoldedBlockHeader(tag, lib, flags)) {
                const std::size_t foldLen = ReadU32At(code, callStart + kCallCommandOffset);
                const std::size_t foldEnd = foldLen <= code.size() - at ? at + foldLen : code.size();
                EraseRowRange(at, foldEnd);
            }
        }
        return valid;
    }
};

} // namespace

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
    return IsStatementTag(stream[at]) ? StatementRowLength(stream, at)
                                      : TokenLength(stream, at, 0u);
}

bool IsBlockOpen(u8 tag) noexcept {
    return IsBlockHeader(tag);
}

std::vector<u32> FindUnindexedStatements(const HandlerBlocks<bytes>& code) {
    std::vector<u32> missing;
    const std::span<const u8> stream(code.statements.data(), code.statements.size());
    const auto offsets = DecodeStatementOffsets({code.statementOffsets.data(), code.statementOffsets.size()});
    // 转为集合查询，找出具体缺失项，不让第一个缺失项遮住后续问题。
    const std::unordered_set<u32> indexed(offsets.begin(), offsets.end());
    for (std::size_t at = 0; at < stream.size();) {
        const u8 tag = stream[at];
        if (!IsStatementTag(tag)) {
            ++at;
            continue;
        }
        const u32 length = StatementRowLength(stream, at);
        if (length == 0 || length > stream.size() - at)
            break;  // 损坏的语句交给语法解码报告。
        if (!indexed.contains(static_cast<u32>(at)))
            missing.push_back(static_cast<u32>(at));

        // 对照原版 e.exe 的源码检查，缩略块只核对外层语句。
        const bool folded = IsFoldedBlockHeader(
            tag,
            ReadU16At(stream, at + kCallLibraryOffset),
            ReadU16At(stream, at + kCallFlagsOffset));
        const u32 foldedBytes = folded ? ReadU32At(stream, at + kCallCommandOffset) : 0;
        if (foldedBytes > stream.size() - at - length)
            break;
        at += length + foldedBytes;
    }
    return missing;
}

std::expected<std::vector<Statement>, Diagnostic> DecodeStatements(
    std::span<const u8> stream, text::Charset charset) {
    return DecodeRows(stream, charset, 0u);
}

std::expected<std::vector<Statement>, Diagnostic> DecodeStatementStream(
    std::span<const u8> stream, text::Charset charset) {
    std::vector<Statement> statements;
    std::size_t pos = 0u;
    if (!ParseStreamLevel(stream, pos, stream.size(), 0u, charset, statements)) {
        const u8 tag = pos < stream.size() ? stream[pos] : 0u;
        return std::unexpected(MakeError(
            "D0001", "语句流在偏移 " + std::to_string(pos) + " 处顺序解析失败（tag 0x" +
                         HexByte(tag) + "）"));
    }
    return statements;
}

LineStatements DecodeStatementsByLine(
    std::span<const u8> stream, const std::vector<u32>& offsets, text::Charset charset) {
    LineStatements result;
    if (offsets.empty()) {
        auto decoded = DecodeStatements(stream, charset);
        if (decoded)
            result.statements = std::move(*decoded);
        else
            result.failures.push_back(std::move(decoded.error()));
        return result;
    }

    if (!offsets.empty() && offsets[0] > 0u && offsets[0] <= stream.size()) {
        // 原版 e.exe 的行偏移表从第一条可视语句开始；若子程序以 `.判断开始` 开头，
        // 字节 0 处会有 1 字节的 SwitchBegin (0x6D) 位于 offsets[0] 之前，必须先解码保留。
        auto leading = DecodeStatements(stream.subspan(0u, offsets[0]), charset);
        if (leading) {
            for (auto& statement : *leading)
                result.statements.push_back(std::move(statement));
        }
    }

    for (std::size_t line = 0u; line < offsets.size(); ++line) {
        const u32 start = offsets[line];
        const u32 end = (line + 1u < offsets.size()) ? offsets[line + 1u]
                                                     : static_cast<u32>(stream.size());
        if (start > end || end > stream.size()) {
            result.failures.push_back(
                MakeError("D0001", "第 " + std::to_string(line + 1u) + " 行：语句偏移越界"));
            continue;
        }
        auto decoded = DecodeStatements(stream.subspan(start, end - start), charset);
        if (!decoded) {
            result.failures.push_back(
                MakeError("D0001", "第 " + std::to_string(line + 1u) + " 行：无法推导语句长度"));
            continue;
        }
        for (auto& statement : *decoded) {
            statement.RebaseOffsets(start);
            result.statements.push_back(std::move(statement));
        }
    }
    return result;
}

LineStatements DecodeHandlerCode(
    std::span<const u8> stream, const std::vector<u32>& offsets, text::Charset charset) {
    LineStatements table = DecodeStatementsByLine(stream, offsets, charset);
    auto sequential = DecodeStatementStream(stream, charset);

    LineStatements chosen;
    if (sequential && sequential->size() >= table.statements.size()) {
        chosen.statements = std::move(*sequential);
    } else {
        chosen.statements = std::move(table.statements);
        chosen.failures = std::move(table.failures);
        if (!sequential && chosen.statements.empty())
            chosen.failures.push_back(std::move(sequential.error()));
    }
    if (chosen.statements.empty() && chosen.failures.empty() && !stream.empty()) {
        chosen.failures.push_back(MakeError(
            "D0001", "语句流无法解码（" + std::to_string(stream.size()) + " 字节，tag 0x" +
                         HexByte(stream[0]) + "）"));
    }
    return chosen;
}

LineStatements DecodeHandlerCode(const HandlerBlocks<bytes>& code, text::Charset charset) {
    const std::span<const u8> stream(code.statements.data(), code.statements.size());
    const std::vector<u32> offsets =
        DecodeStatementOffsets(std::span<const u8>(code.statementOffsets.data(), code.statementOffsets.size()));
    return DecodeHandlerCode(stream, offsets, charset);
}

std::expected<std::vector<Statement>, Diagnostic> DecodeStatementsForEmission(
    std::span<const u8> stream, text::Charset charset) {
    auto decoded = StripBetweenStatements(
        DecodeExpandedRows(stream, charset, 0u, 0u, false, false));
    if (!decoded)
        return decoded;
    RemoveCommentedStatements(*decoded, stream);
    return decoded;
}

std::expected<std::vector<Statement>, Diagnostic> DecodeStatementsForSource(
    std::span<const u8> stream, text::Charset charset) {
    return StripBetweenStatements(
        DecodeExpandedRows(stream, charset, 0u, 0u, true, false));
}

std::vector<StatementNode> BuildStatementTree(const std::vector<Statement>& statements) {
    TreeState state{statements, 0u};
    std::vector<StatementNode> roots;
    ParseBlock(state, roots, 0u);
    return roots;
}

void RemoveCommentedStatements(std::vector<Statement>& statements, std::span<const u8> stream) {
    struct Branch {
        Token end;
        bool commented;
    };
    std::vector<Branch> branches;
    std::size_t countedEnd = 0u;
    std::size_t written = 0u;
    for (std::size_t index = 0u; index < statements.size(); ++index) {
        auto& row = statements[index];
        if (row.offset < countedEnd)
            continue;
        const auto tag = static_cast<Token>(row.tag);
        bool commented = row.hasCall && IsMaskedStatement(row.flags) &&
                         (tag == Token::CallStatement || tag == Token::IfStatement ||
                          tag == Token::IfTrueStatement);
        if (row.hasCall && IsMaskedFoldedBlockHeader(row.tag, row.library, row.flags) &&
            row.offset < stream.size()) {
            const u32 rowLen = StatementRowLength(stream, row.offset);
            if (rowLen != 0u && rowLen <= stream.size() - row.offset) {
                const std::size_t begin = static_cast<std::size_t>(row.offset) + rowLen;
                if (row.command <= stream.size() - begin)
                    countedEnd = std::max(countedEnd, begin + static_cast<std::size_t>(row.command));
            }
        }
        if (tag == Token::IfStatement || tag == Token::IfTrueStatement) {
            branches.push_back(
                {tag == Token::IfStatement ? Token::IfEnd : Token::IfTrueEnd, commented});
        } else if (!branches.empty()) {
            const auto branch = branches.back();
            if (tag == branch.end) {
                commented |= branch.commented;
                branches.pop_back();
            } else if ((branch.end == Token::IfEnd &&
                        (tag == Token::ElseSeparator || tag == Token::IfBranchEnd)) ||
                       (branch.end == Token::IfTrueEnd && tag == Token::IfTrueBranchEnd)) {
                commented |= branch.commented;
            }
        }
        if (!commented) {
            if (written != index)
                statements[written] = std::move(row);
            ++written;
        }
    }
    statements.resize(written);
}

std::vector<u32> DecodeStatementOffsets(std::span<const u8> blob) {
    std::vector<u32> out;
    out.reserve(blob.size() / 4u);
    for (std::size_t at = 0u; at + 4u <= blob.size(); at += 4u)
        out.push_back(ReadU32At(blob, at));
    return out;
}

bytes EncodeStatementOffsets(const std::vector<u32>& offsets) {
    ByteWriter w;
    for (const u32 off : offsets)
        w.U32(off);
    return std::move(w.buffer);
}

std::vector<BlockPair> DecodeBlockPairs(std::span<const u8> blob) {
    std::vector<BlockPair> out;
    out.reserve(blob.size() / kBlockPairRecordBytes);
    for (std::size_t at = 0u; at + kBlockPairRecordBytes <= blob.size(); at += kBlockPairRecordBytes) {
        BlockPair pair;
        pair.kind = static_cast<BlockKind>(blob[at]);
        pair.startOffset = ReadU32At(blob, at + kBlockPairStartOffset);
        pair.endOffset = ReadU32At(blob, at + kBlockPairEndOffset);
        out.push_back(pair);
    }
    return out;
}

bytes EncodeBlockPairs(const std::vector<BlockPair>& pairs) {
    ByteWriter w;
    for (const auto& pair : pairs) {
        w.U8(static_cast<u8>(pair.kind));
        w.U32(pair.startOffset);
        w.U32(pair.endOffset);
    }
    return std::move(w.buffer);
}

std::vector<CallReference> DecodeCallReferences(
    std::span<const u8> refBlob, std::span<const u8> statements) {
    std::vector<CallReference> out;
    out.reserve(refBlob.size() / 4u);
    for (std::size_t pos = 0u; pos + 4u <= refBlob.size(); pos += 4u) {
        CallReference ref;
        ref.streamOffset = ReadU32At(refBlob, pos);
        if (ref.streamOffset < statements.size()) {
            ref.token = statements[ref.streamOffset];
            const auto tok = static_cast<Token>(ref.token);
            if (tok == Token::SubprogramAddress && statements.size() - ref.streamOffset >= 5u) {
                ref.kind = CallReferenceKind::SubprogramAddress;
                ref.library = CallLibrary::kUserSubprogram;
                ref.targetId = ReadU32At(statements, ref.streamOffset + 1u);
                ref.valid = true;
            } else if (IsCallLikeTag(ref.token) &&
                       statements.size() - ref.streamOffset >= kCallFixedHeaderBytes) {
                ref.targetId = ReadU32At(statements, ref.streamOffset + kCallCommandOffset);
                ref.library = ReadU16At(statements, ref.streamOffset + kCallLibraryOffset);
                if (ref.library == CallLibrary::kUserSubprogram)
                    ref.kind = CallReferenceKind::UserSubprogram;
                else if (ref.library == CallLibrary::kDllCommand)
                    ref.kind = CallReferenceKind::DllCommand;
                else
                    ref.kind = CallReferenceKind::LibraryCommand;
                ref.valid = true;
            }
        }
        out.push_back(ref);
    }
    return out;
}

bytes EncodeCallReferences(const std::vector<CallReference>& refs) {
    ByteWriter w;
    for (const auto& ref : refs)
        w.U32(ref.streamOffset);
    return std::move(w.buffer);
}

std::vector<VariableReference> DecodeVariableReferences(
    std::span<const u8> refBlob, std::span<const u8> statements, text::Charset charset) {
    std::vector<VariableReference> out;
    out.reserve(refBlob.size() / 4u);
    for (std::size_t pos = 0u; pos + 4u <= refBlob.size(); pos += 4u) {
        VariableReference ref;
        ref.streamOffset = ReadU32At(refBlob, pos);
        if (ref.streamOffset < statements.size()) {
            ref.token = statements[ref.streamOffset];
            const auto tok = static_cast<Token>(ref.token);
            if (tok == Token::VariableReference) {
                ref.kind = VariableReferenceKind::ArgumentVariable;
                const std::size_t chainAt = static_cast<std::size_t>(ref.streamOffset) + 1u;
                ref.chainOffset = static_cast<u32>(chainAt);
                if (chainAt < statements.size() &&
                    statements[chainAt] == TokenByte(Token::ReferenceBegin) &&
                    statements.size() - chainAt >= 5u) {
                    ref.variableId = ReadU32At(statements, chainAt + 1u);
                    ref.isCallResultRoot = (ref.variableId == kCallResultReferenceId);
                    u32 span = 0u;
                    ref.chain = DecodeChain(statements, chainAt, charset, 0u, span);
                    ref.valid = (span > 0u);
                }
            } else if (IsCallLikeTag(ref.token) &&
                       statements.size() - ref.streamOffset >= kCallFixedHeaderBytes) {
                ref.kind = VariableReferenceKind::CallReceiver;
                const std::size_t firstAt =
                    static_cast<std::size_t>(ref.streamOffset) + kCallFirstTextDataOffset;
                const u32 firstLen = ReadU32At(statements, ref.streamOffset + kCallFirstTextLenOffset);
                if (firstLen <= statements.size() - firstAt &&
                    statements.size() - (firstAt + firstLen) >= 4u) {
                    const std::size_t secondLenAt = firstAt + firstLen;
                    const u32 secondLen = ReadU32At(statements, secondLenAt);
                    const std::size_t secondAt = secondLenAt + 4u;
                    if (secondLen <= statements.size() - secondAt) {
                        const std::size_t targetAt = secondAt + secondLen;
                        ref.chainOffset = static_cast<u32>(targetAt);
                        if (targetAt < statements.size() &&
                            statements[targetAt] == TokenByte(Token::ReferenceBegin) &&
                            statements.size() - targetAt >= 5u) {
                            ref.variableId = ReadU32At(statements, targetAt + 1u);
                            ref.isCallResultRoot = (ref.variableId == kCallResultReferenceId);
                            u32 span = 0u;
                            ref.chain = DecodeChain(statements, targetAt, charset, 0u, span);
                            ref.valid = (span > 0u);
                        }
                    }
                }
            }
        }
        out.push_back(std::move(ref));
    }
    return out;
}

bytes EncodeVariableReferences(const std::vector<VariableReference>& refs) {
    ByteWriter w;
    for (const auto& ref : refs)
        w.U32(ref.streamOffset);
    return std::move(w.buffer);
}

std::vector<ConstantReference> DecodeConstantReferences(
    std::span<const u8> refBlob, std::span<const u8> statements) {
    std::vector<ConstantReference> out;
    out.reserve(refBlob.size() / 4u);
    for (std::size_t pos = 0u; pos + 4u <= refBlob.size(); pos += 4u) {
        ConstantReference ref;
        ref.streamOffset = ReadU32At(refBlob, pos);
        if (ref.streamOffset < statements.size()) {
            ref.token = statements[ref.streamOffset];
            const auto tok = static_cast<Token>(ref.token);
            if ((tok == Token::ProjectConstant || tok == Token::LibraryConstant) &&
                statements.size() - ref.streamOffset >= 5u) {
                ref.constantId = ReadU32At(statements, ref.streamOffset + 1u);
                ref.valid = true;
            }
        }
        out.push_back(ref);
    }
    return out;
}

bytes EncodeConstantReferences(const std::vector<ConstantReference>& refs) {
    ByteWriter w;
    for (const auto& ref : refs)
        w.U32(ref.streamOffset);
    return std::move(w.buffer);
}

HandlerReferences DecodeHandlerReferences(const HandlerBlocks<bytes>& code, text::Charset charset) {
    const std::span<const u8> stmts(code.statements.data(), code.statements.size());
    HandlerReferences out;
    out.aligned =
        (code.statementOffsets.size() % 4u == 0u) &&
        (code.blocks.size() % kBlockPairRecordBytes == 0u) &&
        (code.callReferences.size() % 4u == 0u) &&
        (code.variableReferences.size() % 4u == 0u) &&
        (code.constantReferences.size() % 4u == 0u);
    out.statementOffsets = DecodeStatementOffsets(
        std::span<const u8>(code.statementOffsets.data(), code.statementOffsets.size()));
    out.blocks = DecodeBlockPairs(std::span<const u8>(code.blocks.data(), code.blocks.size()));
    out.calls = DecodeCallReferences(
        std::span<const u8>(code.callReferences.data(), code.callReferences.size()), stmts);
    out.variables = DecodeVariableReferences(
        std::span<const u8>(code.variableReferences.data(), code.variableReferences.size()),
        stmts, charset);
    out.constants = DecodeConstantReferences(
        std::span<const u8>(code.constantReferences.data(), code.constantReferences.size()), stmts);
    return out;
}

bool ReindexHandlerBlocks(HandlerBlocks<bytes>& code) {
    IndexWalker walker(std::span<const u8>(code.statements.data(), code.statements.size()));
    if (!walker.Rebuild())
        return false;
    code.statementOffsets   = std::move(walker.table[kStatementOffsets]);
    code.blocks             = std::move(walker.table[kBlocks]);
    code.callReferences     = std::move(walker.table[kCallReferences]);
    code.variableReferences = std::move(walker.table[kVariableReferences]);
    code.constantReferences = std::move(walker.table[kConstantReferences]);
    return true;
}

bool TranscodeHandlerCode(HandlerBlocks<bytes>& code, text::Charset from, text::Charset to) {
    if (from == to || code.statements.empty())
        return true;

    const std::span<const u8> src(code.statements.data(), code.statements.size());
    bytes out;
    out.reserve(src.size() + src.size() / 4u);

    std::vector<std::pair<std::size_t, std::ptrdiff_t>> deltas;
    struct FoldPatch {
        std::size_t outputField = 0u;
        u32 begin = 0u;
        u32 end = 0u;
    };
    std::vector<FoldPatch> folds;
    std::size_t foldField = 0u;
    u32 foldCallDepth = 0u;
    std::size_t at = 0u;

    auto translateOffset = [&](u32 pos) -> u32 {
        const auto next = std::upper_bound(
            deltas.begin(), deltas.end(), static_cast<std::size_t>(pos),
            [](std::size_t offset, const auto& entry) { return offset < entry.first; });
        if (next == deltas.begin())
            return pos;
        return static_cast<u32>(static_cast<std::ptrdiff_t>(pos) + std::prev(next)->second);
    };

    auto need = [&](std::size_t n) noexcept -> bool {
        return at <= src.size() && n <= src.size() - at;
    };

    auto copyRaw = [&](std::size_t n) -> bool {
        if (!need(n))
            return false;
        if (n > 0u)
            out.append(src.data() + at, n);
        at += n;
        return true;
    };

    auto appendU32 = [&](u32 v) {
        const u8 le[4] = {
            static_cast<u8>(v & 0xFFu),
            static_cast<u8>((v >> 8u) & 0xFFu),
            static_cast<u8>((v >> 16u) & 0xFFu),
            static_cast<u8>((v >> 24u) & 0xFFu),
        };
        out.append(le, 4u);
    };

    auto transcodeLenPrefixedText = [&]() -> bool {
        if (!need(4u))
            return false;
        const u32 len = ReadU32At(src, at);
        at += 4u;
        if (!need(len))
            return false;
        const std::string_view raw(reinterpret_cast<const char*>(src.data() + at), len);
        at += len;
        const bool asciiOnly = std::all_of(
            raw.begin(), raw.end(), [](unsigned char ch) { return ch < 0x80u; });
        if (asciiOnly) {
            appendU32(len);
            if (len > 0u)
                out.append(reinterpret_cast<const u8*>(raw.data()), len);
        } else {
            const std::string utf8 = text::DecodeToUtf8(raw, from);
            const std::string encoded = (to == text::Charset::Utf8) ? utf8 : text::EncodeFromUtf8(utf8, to);
            appendU32(static_cast<u32>(encoded.size()));
            if (!encoded.empty())
                out.append(reinterpret_cast<const u8*>(encoded.data()), encoded.size());
        }
        const std::ptrdiff_t delta =
            static_cast<std::ptrdiff_t>(out.size()) - static_cast<std::ptrdiff_t>(at);
        if (delta != (deltas.empty() ? 0 : deltas.back().second))
            deltas.emplace_back(at, delta);
        return true;
    };

    while (at < src.size()) {
        const auto tag = static_cast<Token>(src[at]);
        if (!copyRaw(1u))
            return false;
        switch (tag) {
            case Token::CallStatement:
            case Token::IfStatement:
            case Token::IfTrueStatement:
            case Token::CaseStatement:
            case Token::LoopBegin:
            case Token::LoopTail:
                if (!need(8u))
                    return false;
                if (IsFoldedBlockHeader(TokenByte(tag),
                                        ReadU16At(src, at + kCallPrefixLibraryOffset),
                                        ReadU16At(src, at + kCallPrefixFlagsOffset))) {
                    foldField = out.size();
                    foldCallDepth = 1u;
                }
                if (!copyRaw(8u) || !transcodeLenPrefixedText() || !transcodeLenPrefixedText())
                    return false;
                break;
            case Token::CallExpression:
            case Token::CallExpressionVariant:
                if (foldCallDepth > 0u)
                    ++foldCallDepth;
                if (!copyRaw(8u) || !transcodeLenPrefixedText() || !transcodeLenPrefixedText())
                    return false;
                break;
            case Token::ArgumentsEnd:
                if (foldCallDepth > 0u && --foldCallDepth == 0u) {
                    const u32 foldLen = ReadU32At(out, foldField);
                    if (!need(foldLen))
                        return false;
                    folds.push_back({foldField, static_cast<u32>(at), static_cast<u32>(at + foldLen)});
                }
                break;
            case Token::TextLiteral:
                if (!transcodeLenPrefixedText())
                    return false;
                break;
            case Token::NumberLiteral:
            case Token::DateTimeLiteral:
            case Token::SdkTypeElement:
            case Token::UInt64Literal:
            case Token::MemberAccess:
                if (!copyRaw(8u))
                    return false;
                break;
            case Token::BooleanLiteral:
                if (!copyRaw(2u))
                    return false;
                break;
            case Token::ProjectConstant:
            case Token::LibraryConstant:
            case Token::SubprogramAddress:
            case Token::ReferenceBegin:
            case Token::IntegerArrayIndex:
                if (!copyRaw(4u))
                    return false;
                break;
            default:
                break;
        }
    }
    if (foldCallDepth != 0u)
        return false;

    if (!deltas.empty()) {
        for (const auto& fold : folds) {
            const u32 newLen = translateOffset(fold.end) - translateOffset(fold.begin);
            WriteU32At(out, fold.outputField, newLen);
        }
        auto relocateU32Blob = [&](bytes& blob) {
            for (std::size_t pos = 0u; pos + 4u <= blob.size(); pos += 4u) {
                const u32 oldOff = ReadU32At(blob, pos);
                if (oldOff <= src.size())
                    WriteU32At(blob, pos, translateOffset(oldOff));
            }
        };
        relocateU32Blob(code.statementOffsets);
        relocateU32Blob(code.callReferences);
        relocateU32Blob(code.variableReferences);
        relocateU32Blob(code.constantReferences);
        for (std::size_t pos = 0u; pos + kBlockPairRecordBytes <= code.blocks.size();
             pos += kBlockPairRecordBytes) {
            const u32 sOff = ReadU32At(code.blocks, pos + kBlockPairStartOffset);
            if (sOff <= src.size())
                WriteU32At(code.blocks, pos + kBlockPairStartOffset, translateOffset(sOff));
            const u32 eOff = ReadU32At(code.blocks, pos + kBlockPairEndOffset);
            if (eOff <= src.size())
                WriteU32At(code.blocks, pos + kBlockPairEndOffset, translateOffset(eOff));
        }
    }

    code.statements = std::move(out);
    (void)ReindexHandlerBlocks(code);
    return true;
}

} // namespace eobjparse::program
