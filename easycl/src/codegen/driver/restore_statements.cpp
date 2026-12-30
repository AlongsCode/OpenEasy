#include "restore_statements.hpp"
#include "compile.hpp"
#include "saved_statement.hpp"
#include "universal_types.hpp"
#include "edk/runtime_identity.hpp"
#include "easyc/program/statement.hpp"
#include "easyc/util/reader.hpp"
#include <algorithm>
#include <limits>
#include <stdexcept>

namespace easyc::codegen {
namespace {
using program::EncodedRecordSize;
namespace CallLibrary = eobjparse::program::CallLibrary;
using eobjparse::program::IsFoldedBlockHeader;
using eobjparse::program::IsMaskedStatement;
using eobjparse::program::IsPendingStatementFlags;
using eobjparse::program::IsPureCommentText;
using eobjparse::program::Token;
using eobjparse::program::TokenByte;

constexpr u32 kMaxFoldDepth = 64u;

struct ReplacedRow {
    size_t oldBegin, oldEnd, newBegin, newEnd;
};

void WriteLeU32(edk::bytes& buf, size_t at, u32 value) {
    u8* dst = buf.mutable_data() + at;
    dst[0] = static_cast<u8>(value & 0xFFu);
    dst[1] = static_cast<u8>((value >> 8u) & 0xFFu);
    dst[2] = static_cast<u8>((value >> 16u) & 0xFFu);
    dst[3] = static_cast<u8>((value >> 24u) & 0xFFu);
}

void AppendLeU16(edk::bytes& buf, u16 value) {
    const u8 le[2] = {
        static_cast<u8>(value & 0xFFu),
        static_cast<u8>((value >> 8u) & 0xFFu),
    };
    buf.append(le, sizeof(le));
}

void AppendLeU32(edk::bytes& buf, u32 value) {
    const u8 le[4] = {
        static_cast<u8>(value & 0xFFu),
        static_cast<u8>((value >> 8u) & 0xFFu),
        static_cast<u8>((value >> 16u) & 0xFFu),
        static_cast<u8>((value >> 24u) & 0xFFu),
    };
    buf.append(le, sizeof(le));
}

std::string_view StripCommentLeaderUtf8(std::string_view utf8) noexcept {
    while (!utf8.empty()) {
        if (static_cast<unsigned char>(utf8.front()) <= 0x20u) {
            utf8.remove_prefix(1u);
        } else if (utf8.size() >= 3u &&
                   ((static_cast<unsigned char>(utf8[0]) == 0xE3u &&
                     static_cast<unsigned char>(utf8[1]) == 0x80u &&
                     static_cast<unsigned char>(utf8[2]) == 0x80u) ||
                    (static_cast<unsigned char>(utf8[0]) == 0xEFu &&
                     static_cast<unsigned char>(utf8[1]) == 0xBBu &&
                     static_cast<unsigned char>(utf8[2]) == 0xBFu))) {
            utf8.remove_prefix(3u);
        } else {
            break;
        }
    }
    if (utf8.empty())
        return {};
    if (utf8.front() == '\'') {
        utf8.remove_prefix(1u);
    } else if (utf8.size() >= 3u &&
               static_cast<unsigned char>(utf8[0]) == 0xE2u &&
               static_cast<unsigned char>(utf8[1]) == 0x80u &&
               (static_cast<unsigned char>(utf8[2]) == 0x99u ||
                static_cast<unsigned char>(utf8[2]) == 0x98u)) {
        utf8.remove_prefix(3u);
    }
    if (!utf8.empty() && utf8.front() == ' ')
        utf8.remove_prefix(1u);
    return utf8;
}

edk::bytes BuildPureCommentRecord(u16 flags, std::string_view utf8Source,
                                  std::string_view origCommentRaw, text::Charset charset) {
    const std::string_view stripped = StripCommentLeaderUtf8(utf8Source);
    std::string secondPayload;
    if (!origCommentRaw.empty()) {
        if (stripped.empty()) {
            secondPayload.assign(origCommentRaw);
        } else {
            std::string_view origTrim = origCommentRaw;
            if (origTrim.ends_with('\0')) origTrim.remove_suffix(1u);
            std::string combined(stripped);
            if (!origTrim.empty()) {
                combined += "  ";
                combined += text::DecodeToUtf8(origTrim, charset);
            }
            secondPayload = text::EncodeFromUtf8(combined, charset);
            secondPayload.push_back('\0');
        }
    } else if (!stripped.empty()) {
        secondPayload = text::EncodeFromUtf8(stripped, charset);
        secondPayload.push_back('\0');
    }

    edk::bytes record;
    const u8 tag = TokenByte(Token::CallStatement);
    record.append(&tag, 1u);
    AppendLeU32(record, 0u);
    AppendLeU16(record, CallLibrary::kPendingText);
    AppendLeU16(record, static_cast<u16>(flags & ~0x0040u));
    AppendLeU32(record, 0u);
    AppendLeU32(record, static_cast<u32>(secondPayload.size()));
    if (!secondPayload.empty())
        record.append(secondPayload.data(), secondPayload.size());
    const u8 tail[2] = {TokenByte(Token::NoCallTarget), TokenByte(Token::ArgumentsEnd)};
    record.append(tail, sizeof(tail));
    return record;
}

// Native editing keeps the old references in their insertion order (which
// can differ from source order) and appends references from recompiled rows.
void retainReferenceOrder(const edk::bytes& old, edk::bytes& indexed,
                          const std::vector<ReplacedRow>& edits) {
    if (old.size() % sizeof(u32))
        throw std::runtime_error("invalid saved reference table");
    edk::bytes result;
    for (size_t pos = 0; pos < old.size(); pos += sizeof(u32)) {
        const u32 site = ReadU32At(old, pos);
        const auto next = std::ranges::upper_bound(edits, site, {}, &ReplacedRow::oldEnd);
        if (next != edits.end() && site >= next->oldBegin) continue;
        const u32 mapped = next == edits.begin() ? site :
            static_cast<u32>(site - std::prev(next)->oldEnd + std::prev(next)->newEnd);
        result.append(&mapped, sizeof(mapped));
    }
    for (size_t pos = 0; pos < indexed.size(); pos += sizeof(u32)) {
        const u32 site = ReadU32At(indexed, pos);
        const auto next = std::ranges::upper_bound(edits, site, {}, &ReplacedRow::newEnd);
        if (next != edits.end() && site >= next->newBegin) result.append(&site, sizeof(site));
    }
    indexed = std::move(result);
}

// A pending row has saved source in its first text field and an empty token stream.
// Its second text field is an independent, length-prefixed end-of-line comment.
void restoreHandler(const program::ProgramModel& model, program::Handler& handler,
                    const eobjparse::sections::ProgramResource& resources, const std::vector<const edk::abi::lib_info *>& libraries,
                    text::Charset charset, std::vector<std::string>& errors,
                    const std::map<u32, std::string>& importedHandlers, project::TargetAvailability target,
                    const eobjparse::universal::Scope& scope, program::SourceOffsets* origins,
                    const program::SourceMap* sourceMap, const std::set<u32>* importedPublicHandlers,
                    const ImportedDeclarationVisibility* importedDecls) {
    const edk::bytes::view original(handler.code.statements);
    if (original.empty()) return;
    edk::bytes rewritten;
    size_t copied = 0;
    const auto errorsBefore = errors.size();
    std::vector<ReplacedRow> edits;
    auto restoreRow = [&](size_t at) {
        if (at >= original.size() || original.size() - at < 19 || !eobjparse::program::IsStatementTag(original[at]))
            return;
        const u16 lib = ReadU16At(original, at + 5);
        const u16 flags = ReadU16At(original, at + 7);
        if (!IsPendingStatementFlags(flags) || IsMaskedStatement(flags) ||
            IsFoldedBlockHeader(original[at], lib, flags))
            return;
        const u32 sourceBytes = ReadU32At(original, at + 9);
        if (!sourceBytes) return;
        try {
            if (sourceBytes > original.size() - at - 19)
                throw std::runtime_error("待编译语句文本长度损坏");
            const size_t comment = at + 13 + sourceBytes;
            const u32 commentBytes = ReadU32At(original, comment);
            if (commentBytes > original.size() - comment - 6)
                throw std::runtime_error("待编译语句注释长度损坏");
            const size_t tokens = comment + 4 + commentBytes;
            if (original[tokens] != TokenByte(Token::NoCallTarget) ||
                original[tokens + 1] != TokenByte(Token::ArgumentsEnd)) return;
            auto source = std::string_view(reinterpret_cast<const char*>(original.data() + at + 13),
                                           sourceBytes);
            if (source.ends_with('\0')) source.remove_suffix(1);
            const std::string utf8Source = text::DecodeToUtf8(source, charset);
            const bool pureComment =
                original[at] == TokenByte(Token::CallStatement) && IsPureCommentText(utf8Source);
            edk::bytes record;
            if (pureComment) {
                const std::string_view origCommentRaw = commentBytes
                    ? std::string_view(reinterpret_cast<const char*>(original.data() + comment + 4), commentBytes)
                    : std::string_view{};
                record = BuildPureCommentRecord(flags, utf8Source, origCommentRaw, charset);
            } else {
                try {
                    std::string encoded;
                    if (!scope.locals.empty()) {
                        auto expanded = scope.expand(utf8Source);
                        if (!expanded.empty()) {
                            encoded = text::EncodeFromUtf8(expanded, charset);
                            source = encoded;
                        }
                    }
                    record = CompileSavedStatement(model, handler, resources, libraries, source, charset, original[at], flags,
                                                   importedHandlers, target, scope.locals, importedPublicHandlers, importedDecls);
                } catch (const std::runtime_error& error) {
                    // Each saved row is compiled from its own text and the same declaration model.
                    const auto* loc = program::ResolveHandlerStatementLocation(
                        handler.id, static_cast<u32>(at), origins, sourceMap);
                    std::string where;
                    if (loc) {
                        where = loc->format();
                    } else {
                        size_t stmtNo = 0;
                        for (size_t idx = 0; idx < handler.code.offsets.size(); ++idx) {
                            if (handler.code.offsets[idx] == static_cast<u32>(at)) {
                                stmtNo = idx + 1;
                                break;
                            }
                            if (handler.code.offsets[idx] < static_cast<u32>(at))
                                stmtNo = idx + 1;
                        }
                        where = stmtNo > 0
                            ? ("第 " + std::to_string(stmtNo) + " 条语句，字节偏移 " + std::to_string(at))
                            : ("字节偏移 " + std::to_string(at));
                    }
                    std::string stmt_text = utf8Source;
                    for (char& ch : stmt_text) { if (ch == 10 || ch == 13) ch = ' '; }
                    errors.push_back("子程序“" + handler.name + "”（" + where + "）编译失败：" +
                                     error.what() + "（语句：" + stmt_text + "）");
                    return;
                }
            }
            edk::bytes::view result(record.data(), record.size());
            if (result.size() < 19 || result[0] != original[at] || EncodedRecordSize(result, 0) != result.size())
                throw std::runtime_error("语句编译输出结构无效");
            if (at < copied) throw std::runtime_error("语句偏移重叠");
            rewritten.append(original.data() + copied, at - copied);
            const size_t begin = rewritten.size();
            if (pureComment || !commentBytes) {
                rewritten.append(record.data(), record.size());
            } else {
                const size_t compiledComment = 13 + size_t(ReadU32At(result, 9));
                const size_t afterComment = compiledComment + 4 + ReadU32At(result, compiledComment);
                rewritten.append(record.data(), compiledComment);
                rewritten.append(original.data() + comment, 4 + commentBytes);
                rewritten.append(record.data() + afterComment, record.size() - afterComment);
            }
            copied = tokens + 2;
            edits.push_back({at, copied, begin, rewritten.size()});
        } catch (const std::exception& e) {
            const auto* loc = program::ResolveHandlerStatementLocation(
                handler.id, static_cast<u32>(at), origins, sourceMap);
            const std::string where = loc ? ("（" + loc->format() + "）") : ("（字节偏移 " + std::to_string(at) + "）");
            throw std::runtime_error("子程序“" + handler.name + "”" + where + "语句数据异常：" + e.what());
        }
    };

    // Walk the statement stream recursively so pending rows inside unshielded folded
    // blocks (flags & 0x28 == 0x08, omitted from blob[0] offsets) are restored and their
    // enclosing folded block byte lengths are patched, while masked folded blocks
    // (flags & 0x28 == 0x28, matching e.exe 0x427CB5) are skipped intact.
    auto walkRange = [&](auto&& self, size_t begin, size_t end, u32 depth) -> void {
        if (depth > kMaxFoldDepth)
            throw std::runtime_error("folded block nesting too deep in " + handler.name);
        for (size_t at = begin; at < end;) {
            const size_t span = EncodedRecordSize(original, at);
            if (!span || span > end - at) {
                // Report malformed pending-row length fields before generic stream failure.
                restoreRow(at);
                if (!edits.empty() || handler.code.offsets.empty())
                    throw std::runtime_error("invalid statement in " + handler.name);
                break;
            }
            if (span >= 19) {
                const u8 tag = original[at];
                const u16 lib = ReadU16At(original, at + 5);
                const u16 flags = ReadU16At(original, at + 7);
                if (IsFoldedBlockHeader(tag, lib, flags)) {
                    const u32 payloadLen = ReadU32At(original, at + 1);
                    const size_t payloadBegin = at + span;
                    if (payloadLen > end - payloadBegin)
                        throw std::runtime_error("invalid folded block length in " + handler.name);
                    const size_t payloadEnd = payloadBegin + payloadLen;
                    if (!IsMaskedStatement(flags)) {
                        const size_t editsBefore = edits.size();
                        const size_t prevOldEnd = editsBefore ? edits[editsBefore - 1].oldEnd : 0;
                        const size_t prevNewEnd = editsBefore ? edits[editsBefore - 1].newEnd : 0;
                        self(self, payloadBegin, payloadEnd, depth + 1u);
                        if (edits.size() > editsBefore) {
                            const size_t headerNewPos = at - prevOldEnd + prevNewEnd;
                            const size_t newPayloadBegin = payloadBegin - prevOldEnd + prevNewEnd;
                            const size_t newPayloadEnd = payloadEnd - edits.back().oldEnd + edits.back().newEnd;
                            const size_t newPayloadLen = newPayloadEnd - newPayloadBegin;
                            if (newPayloadLen > (std::numeric_limits<u32>::max)())
                                throw std::runtime_error("folded block exceeds 4GiB in " + handler.name);
                            WriteLeU32(rewritten, headerNewPos + 1, static_cast<u32>(newPayloadLen));
                        }
                    }
                    at = payloadEnd;
                    continue;
                }
            }
            restoreRow(at);
            at += span;
        }
    };

    walkRange(walkRange, 0, original.size(), 0u);
    if (edits.empty() || errors.size() != errorsBefore) return;
    rewritten.append(original.data() + copied, original.size() - copied);
    program::HandlerCode updated;
    updated.statements = std::move(rewritten);
    if (!program::ReindexHandlerCode(updated))
        throw std::runtime_error("cannot rebuild statement indexes in " + handler.name);
    retainReferenceOrder(handler.code.callReferences, updated.callReferences, edits);
    retainReferenceOrder(handler.code.variableReferences, updated.variableReferences, edits);
    retainReferenceOrder(handler.code.constantReferences, updated.constantReferences, edits);
    if (origins) {
        program::SourceOffsets::Runs runs{{0, 0}};
        for (const auto& edit : edits)
            runs.emplace(static_cast<u32>(edit.newEnd), static_cast<u32>(edit.oldEnd));
        origins->passes.push_back(std::move(runs));
    }
    handler.code = std::move(updated);
}
} // namespace

void RestoreSavedStatements(program::ProgramModel& model, const eobjparse::sections::ProgramResource& resources,
                            const std::vector<const edk::abi::lib_info *>& libraries, text::Charset charset,
                            const std::map<u32, std::string>& importedHandlers, project::TargetAvailability target,
                            program::SourceIndex* sources, const program::SourceMap* sourceMap,
                            const std::set<u32>* importedPublicHandlers,
                            const ImportedDeclarationVisibility* importedDecls) {
    std::vector<std::string> errors;
    std::vector<eobjparse::universal::Control> controls;
    if (target.universal) {
        const auto types = universalTypeIndex(libraries);
        controls = eobjparse::universal::controls(resources, [&](const std::string& tag) {
            return resolveUniversalType(types, tag);
        });
    }
    const auto forms = target.universal ? eobjparse::universal::windows(resources)
                                        : std::vector<eobjparse::universal::Window>{};
    std::map<u32, eobjparse::universal::Scope> scopes;
    for (auto& handler : model.handlers) {
        auto [it, inserted] = scopes.try_emplace(handler.assembly);
        if (inserted && target.universal)
            it->second = {controls, forms, handler.assembly};
        restoreHandler(model, handler, resources, libraries, charset, errors, importedHandlers, target,
                       it->second, sources ? sources->find(handler.id) : nullptr, sourceMap,
                       importedPublicHandlers, importedDecls);
    }
    if (!errors.empty())
        throw CompilationError(std::move(errors));
}
} // namespace easyc::codegen

