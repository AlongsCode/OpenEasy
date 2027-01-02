#include "statement_internal.hpp"

#include <algorithm>
#include <iterator>
#include <utility>

#include "eobjparse/binary_io.hpp"

namespace eobjparse::program {

namespace {

using detail::DecodeChain;
using detail::IsCallLikeTag;
using detail::kMaxDepth;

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
