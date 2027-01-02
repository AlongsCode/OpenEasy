#include "statement_internal.hpp"

#include <algorithm>
#include <iterator>
#include <unordered_set>

#include "eobjparse/binary_io.hpp"

namespace eobjparse::program {

namespace {

using detail::FillStatementFields;
using detail::HexByte;
using detail::kMaxDepth;
using detail::kMaxStreamDepth;
using detail::kStreamSeparatorLast;
using detail::StatementRowLength;
using detail::StatementSpan;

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

} // namespace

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

} // namespace eobjparse::program
