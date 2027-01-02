#include "ide_debug_session_internal.hpp"
#include "ide_project_store.hpp"

#include "eobjparse/program/handler_blocks.hpp"
#include "eobjparse/program/statement.hpp"
#include "eobjparse/program/token.hpp"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace easycore_ide::core {

namespace {

// 3. 跨平台纯 C++20 语句令牌扫描器（零 Win32 / 零 ecode_token.h）

struct TokenScanner {
    static constexpr uint32_t kMaxDepth = 64u;
    static constexpr uint32_t kMaxSpan  = 0x40000u;

    static uint32_t read_u32(std::span<const uint8_t> s, size_t at) {
        uint32_t v = 0;
        std::memcpy(&v, s.data() + at, 4);
        return v;
    }

    static uint16_t read_u16(std::span<const uint8_t> s, size_t at) {
        uint16_t v = 0;
        std::memcpy(&v, s.data() + at, 2);
        return v;
    }

    static uint32_t index_len(std::span<const uint8_t> s, size_t at, uint32_t depth) {
        using namespace eobjparse::program;
        if (at >= s.size() || depth > kMaxDepth) return 0u;
        switch (static_cast<Token>(s[at])) {
            case Token::IntegerArrayIndex: return at + 5u <= s.size() ? 5u : 0u;
            case Token::ReferenceBegin:    return chain_len(s, at, depth + 1u);
            case Token::CallExpression:
            case Token::CallExpressionVariant:
                return token_len(s, at, depth + 1u);
            default:
                return 0u;
        }
    }

    static uint32_t chain_len(std::span<const uint8_t> s, size_t at, uint32_t depth) {
        using namespace eobjparse::program;
        if (depth > kMaxDepth || at + 5u > s.size() || s[at] != TokenByte(Token::ReferenceBegin))
            return 0u;
        size_t pos = at + 5u;
        uint32_t guard = 0u;
        while (pos < s.size() && guard++ < kMaxSpan) {
            switch (static_cast<Token>(s[pos])) {
                case Token::ReferenceEnd:
                    return static_cast<uint32_t>(pos - at) + 1u;
                case Token::MemberAccess:
                    pos += 9u;
                    break;
                case Token::IntegerArrayIndex:
                    pos += 5u;
                    break;
                case Token::ArrayIndexBegin: {
                    const uint32_t n = index_len(s, pos + 1u, depth + 1u);
                    if (n == 0u) return 0u;
                    pos += 1u + n;
                    break;
                }
                case Token::ReferenceBegin: {
                    const uint32_t n = chain_len(s, pos, depth + 1u);
                    if (n == 0u) return 0u;
                    pos += n;
                    break;
                }
                case Token::CallExpression:
                case Token::CallExpressionVariant: {
                    const uint32_t n = token_len(s, pos, depth + 1u);
                    if (n == 0u) return 0u;
                    pos += n;
                    break;
                }
                default:
                    return 0u;
            }
            if (pos > s.size()) return 0u;
        }
        return 0u;
    }

    static uint32_t args_len(std::span<const uint8_t> s, size_t at) {
        using namespace eobjparse::program;
        size_t pos = at;
        while (pos < s.size() && pos - at < kMaxSpan) {
            if (s[pos] == TokenByte(Token::ArgumentsEnd))
                return static_cast<uint32_t>(pos - at) + 1u;
            const uint32_t n = token_len(s, pos, 0u);
            if (n == 0u) return 0u;
            pos += n;
        }
        return 0u;
    }

    static bool call_layout(std::span<const uint8_t> s, size_t at,
                            uint32_t& head, uint32_t& target, uint32_t& args) {
        using namespace eobjparse::program;
        if (at > s.size() || s.size() - at < kCallPrefixTargetBase) return false;
        const uint32_t first_len = read_u32(s, at + kCallPrefixTextLenOffset);
        if (first_len > s.size() - at - kCallPrefixSecondLenBase) return false;
        const size_t second_at = at + kCallPrefixSecondLenBase + first_len;
        if (s.size() - second_at < 4u) return false;
        const uint32_t second_len = read_u32(s, second_at);
        if (second_len > s.size() - second_at - 4u) return false;
        head = first_len + second_len + static_cast<uint32_t>(kCallPrefixTargetBase);
        if (head >= s.size() - at) return false;
        target = (s[at + head] == TokenByte(Token::NoCallTarget))
                     ? 1u
                     : chain_len(s, at + head, 1u);
        if (target == 0u) return false;
        args = args_len(s, at + head + target);
        return args != 0u;
    }

    static uint32_t format_len(std::span<const uint8_t> s, size_t at, uint32_t depth) {
        if (depth > kMaxDepth) return 0u;
        uint32_t h = 0, t = 0, a = 0;
        if (!call_layout(s, at, h, t, a)) return 0u;
        return h + t + a;
    }

    static uint32_t token_len(std::span<const uint8_t> s, size_t at, uint32_t depth) {
        using namespace eobjparse::program;
        if (depth > kMaxDepth || at >= s.size()) return 0u;
        switch (static_cast<Token>(s[at])) {
            case Token::ArgumentsEnd:
                return 1u;
            case Token::NumberLiteral:
            case Token::UInt64Literal:
            case Token::DateTimeLiteral:
            case Token::SdkTypeElement:
                return s.size() - at >= 9u ? 9u : 0u;
            case Token::BooleanLiteral:
                return s.size() - at >= 3u ? 3u : 0u;
            case Token::TextLiteral: {
                if (s.size() - at < 5u) return 0u;
                const uint32_t len = read_u32(s, at + 1u);
                return len <= s.size() - at - 5u ? len + 5u : 0u;
            }
            case Token::ProjectConstant:
            case Token::LibraryConstant:
            case Token::SubprogramAddress:
                return s.size() - at >= 5u ? 5u : 0u;
            case Token::VariableReference: {
                const uint32_t n = chain_len(s, at + 1u, depth + 1u);
                return n == 0u ? 0u : n + 1u;
            }
            case Token::ArrayLiteralBegin: {
                size_t pos = at + 1u;
                uint32_t guard = 0u;
                while (pos < s.size() && s[pos] != TokenByte(Token::ArrayLiteralEnd) && guard++ < kMaxSpan) {
                    const uint32_t n = token_len(s, pos, depth + 1u);
                    if (n == 0u) return 0u;
                    pos += n;
                }
                return pos < s.size() ? static_cast<uint32_t>(pos - at) + 1u : 0u;
            }
            case Token::CallExpression:
            case Token::CallExpressionVariant: {
                const uint32_t n = format_len(s, at + 1u, depth + 1u);
                return n == 0u ? 0u : n + 1u;
            }
            default:
                return 1u;
        }
    }
};

} // namespace

namespace debug_detail {

const StepSource* StepPlanner::find(uint32_t id) const {
    for (const auto& s : sources) {
        if (s.id == id) return &s;
    }
    return nullptr;
}

uint32_t StepPlanner::call_len(const StepSource& h, uint32_t at) {
    const uint32_t n = TokenScanner::format_len(h.code, at, 0u);
    if (n == 0u || n > h.code.size() - at) {
        valid = false;
        return 0u;
    }
    return n;
}

uint32_t StepPlanner::operand_len(const StepSource& h, uint32_t at) {
    const uint32_t n = TokenScanner::token_len(h.code, at, 0u);
    if (n == 0u || n > h.code.size() - at) {
        valid = false;
        return 0u;
    }
    return n;
}

int StepPlanner::region_len(const StepSource& h, uint32_t at) {
    using namespace eobjparse::program;
    uint32_t p = at;
    int nesting = 0;
    while (p < h.code.size()) {
        const uint8_t tag = h.code[p];
        if (tag == TokenByte(Token::IfStatement))
            nesting += 2;
        else if (tag == TokenByte(Token::IfTrueStatement) ||
                 tag == TokenByte(Token::CaseStatement) ||
                 tag == TokenByte(Token::DefaultSeparator) ||
                 tag == TokenByte(Token::LoopBegin))
            ++nesting;
        else if (ClassOfToken(tag) == TokenClass::Separator) {
            if (nesting == 0) return static_cast<int>(p - at + 1u);
            --nesting;
        }
        const uint32_t n = IsStatementTag(tag) ? (1u + call_len(h, p + 1u)) : 1u;
        if (!valid) return -1;
        p += n;
    }
    valid = false;
    return -1;
}

bool StepPlanner::add_target(uint32_t handler, uint32_t source) {
    const StepSource* h = find(handler);
    if (!h) return false;
    if (std::find(h->mapped.begin(), h->mapped.end(), source) == h->mapped.end())
        return false;
    for (const auto& b : blocked) {
        if (b.handler == handler && b.source == source) return false;
    }
    for (const auto& t : targets) {
        if (t.handler == handler && t.source == source) return false;
    }
    targets.push_back({handler, source});
    return true;
}

bool StepPlanner::reserved_key(const StepSource& h, uint32_t prefix, uint16_t& key) {
    using namespace eobjparse::program;
    if (prefix > h.code.size() || h.code.size() - prefix < kCallPrefixFlagsOffset) {
        valid = false;
        return false;
    }
    const uint16_t lib = TokenScanner::read_u16(h.code, prefix + kCallPrefixLibraryOffset);
    const uint32_t cmd = TokenScanner::read_u32(h.code, prefix);
    if (lib == 0u) {
        // krnln 控制流命令映射：11=到循环尾(12), 12=跳出循环(13), 13=返回(14), 14=结束(15)
        if (cmd == 11u) { key = 12u; return true; }
        if (cmd == 12u) { key = 13u; return true; }
        if (cmd == 13u) { key = 14u; return true; }
        if (cmd == 14u) { key = 15u; return true; }
    }
    return false;
}

bool StepPlanner::target_calls(const StepSource& h, uint32_t at, uint32_t depth) {
    using namespace eobjparse::program;
    if (depth > 64u || at + 5u > h.code.size()) {
        valid = false;
        return false;
    }
    uint32_t p = at + 5u;
    while (p < h.code.size() && valid) {
        switch (static_cast<Token>(h.code[p])) {
            case Token::CallExpression:
            case Token::CallExpressionVariant:
                if (enter_call(h, p + 1u, depth + 1u)) return true;
                p += 1u + call_len(h, p + 1u);
                break;
            case Token::ReferenceEnd:
                return false;
            case Token::ReferenceBegin: {
                if (target_calls(h, p, depth + 1u)) return true;
                const uint32_t cl = TokenScanner::chain_len(h.code, p, 0u);
                if (cl == 0u) { valid = false; return false; }
                p += cl;
                break;
            }
            case Token::MemberAccess:
                p += 9u;
                break;
            case Token::ArrayIndexBegin:
                ++p;
                break;
            case Token::IntegerArrayIndex:
                p += 5u;
                break;
            default:
                valid = false;
                return false;
        }
    }
    if (p >= h.code.size()) valid = false;
    return false;
}

bool StepPlanner::enter_call(const StepSource& h, uint32_t prefix, uint32_t depth) {
    using namespace eobjparse::program;
    if (depth > 64u) {
        valid = false;
        return false;
    }
    uint32_t head = 0, target = 0, args = 0;
    if (!TokenScanner::call_layout(h.code, prefix, head, target, args)) {
        valid = false;
        return false;
    }
    if (TokenScanner::read_u16(h.code, prefix + kCallPrefixLibraryOffset) == CallLibrary::kUserSubprogram) {
        const StepSource* callee = find(TokenScanner::read_u32(h.code, prefix));
        if (callee && callee->enter && !callee->mapped.empty() &&
            add_target(callee->id, callee->mapped[0])) {
            return true;
        }
    }
    uint32_t p = prefix + head + target;
    const uint32_t end_pos = prefix + head + target + args;
    while (p < h.code.size() && p < end_pos && h.code[p] != TokenByte(Token::ArgumentsEnd) && valid) {
        const auto tag = static_cast<Token>(h.code[p]);
        if (tag == Token::VariableReference && target_calls(h, p + 1u, depth + 1u)) return true;
        if ((tag == Token::CallExpression || tag == Token::CallExpressionVariant) &&
            enter_call(h, p + 1u, depth + 1u)) {
            return true;
        }
        p += operand_len(h, p);
    }
    if (p >= end_pos) valid = false;
    return false;
}

bool StepPlanner::scan(uint32_t handler, uint32_t frame_idx, uint32_t offset) {
    using namespace eobjparse::program;
    const StepSource* h = find(handler);
    if (!h) return false;
    uint32_t p = offset;
    while (p < h->code.size() && valid) {
        const uint8_t raw = h->code[p++];
        const auto tag = static_cast<Token>(raw);
        if (tag == Token::ElseSeparator) {
            const int n = region_len(*h, p);
            if (n < 0) return false;
            p += static_cast<uint32_t>(n);
        } else if (tag == Token::CaseBranchEnd) {
            if (p >= h->code.size()) { valid = false; return false; }
            uint8_t end = h->code[p++];
            while (end != TokenByte(Token::DefaultSeparator) && valid) {
                p += call_len(*h, p);
                const int n = region_len(*h, p);
                if (n < 0) return false;
                p += static_cast<uint32_t>(n);
                if (p >= h->code.size()) { valid = false; return false; }
                end = h->code[p++];
            }
            const int n = region_len(*h, p);
            if (n < 0) return false;
            p += static_cast<uint32_t>(n);
        } else if (IsStatementTag(raw)) {
            if (add_target(handler, p - 1u)) return true;
            p += call_len(*h, p);
        } else if ((raw >= TokenByte(Token::EmptyArgument) && raw <= TokenByte(Token::LibraryConstant)) ||
                   tag == Token::SubprogramAddress || tag == Token::ArrayLiteralBegin ||
                   tag == Token::SdkTypeElement || tag == Token::UInt64Literal) {
            --p;
            p += operand_len(*h, p);
        } else if (tag == Token::ReferenceBegin || tag == Token::IntegerArrayIndex) {
            p += 4u;
        } else if (tag == Token::MemberAccess) {
            p += 8u;
        }
    }
    if (!valid) return false;
    if (frame_idx + 1u < frames.size()) {
        const StepFrame& next = frames[frame_idx + 1u];
        const StepSource* caller = find(next.handler);
        if (caller && next.source != 0xFFFFFFFFu) {
            uint32_t after = next.source + 1u;
            after += call_len(*caller, after);
            if (valid) return scan(next.handler, frame_idx + 1u, after);
        }
    }
    return false;
}

bool StepPlanner::plan(uint32_t mode) {
    using namespace eobjparse::program;
    targets.clear();
    valid = true;
    if (frames.empty()) return true;
    if (mode == 1u) {
        const StepSource* h = find(frames[0].handler);
        if (h && frames[0].source != 0xFFFFFFFFu && enter_call(*h, frames[0].source + 1u))
            return valid;
    }
    uint32_t frame_idx = (mode == 3u && frames.size() > 1u) ? 1u : 0u;
    bool normalize = false;
    for (; frame_idx < frames.size() && valid; ++frame_idx) {
        const StepFrame& f = frames[frame_idx];
        const StepSource* h = find(f.handler);
        if (!h || f.source == 0xFFFFFFFFu) return valid;
        uint32_t source = f.source;
        if (normalize) {
            normalize = false;
            uint32_t last = 0u, p = 0u;
            while (p < h->code.size() && p <= source && valid) {
                if (IsStatementTag(h->code[p])) {
                    last = p;
                    p += 1u + call_len(*h, p + 1u);
                } else {
                    ++p;
                }
            }
            source = last;
        }
        if (source >= h->code.size()) {
            valid = false;
            break;
        }
        const auto tag = static_cast<Token>(h->code[source]);
        uint32_t after = source + 1u;
        after += call_len(*h, after);
        if (!valid) break;
        uint16_t key = 0u;
        const bool info = reserved_key(*h, source + 1u, key);
        if (!valid) break;
        if (info && key == 14u) { // 返回
            normalize = true;
            continue;
        }
        if (info && key == 15u) return valid; // 结束
        if (info && (key == 12u || key == 13u)) { // 到循环尾 / 跳出循环
            if (key == 12u) {
                std::vector<uint32_t> loops;
                uint32_t p = 0u;
                while (p < h->code.size() && valid) {
                    const uint8_t t = h->code[p++];
                    if (t == TokenByte(Token::LoopBegin)) {
                        loops.push_back(p - 1u);
                    } else if (t == TokenByte(Token::LoopTail) && !loops.empty()) {
                        const uint32_t start = loops.back();
                        if (start >= after || p < after) loops.pop_back();
                        else { scan(h->id, frame_idx, start); break; }
                    }
                    if (IsStatementTag(t)) p += call_len(*h, p);
                }
            }
            uint32_t depth = 0u, p = after;
            while (p < h->code.size() && valid) {
                const uint8_t t = h->code[p++];
                if (t == TokenByte(Token::LoopBegin)) {
                    ++depth;
                } else if (t == TokenByte(Token::LoopTail)) {
                    if (depth == 0u) {
                        if (key == 13u) p += call_len(*h, p);
                        else --p;
                        scan(h->id, frame_idx, p);
                        break;
                    }
                    --depth;
                }
                if (IsStatementTag(t)) p += call_len(*h, p);
            }
            return valid;
        }
        scan(h->id, frame_idx, after);
        if (!valid) break;
        if (tag == Token::IfStatement || tag == Token::IfTrueStatement || tag == Token::CaseStatement) {
            const int n = region_len(*h, after);
            if (n >= 0) scan(h->id, frame_idx, after + static_cast<uint32_t>(n));
        } else if (tag == Token::LoopBegin) {
            const int n = region_len(*h, after);
            if (n >= 0) {
                uint32_t p = after + static_cast<uint32_t>(n) + 1u;
                p += call_len(*h, p);
                if (valid) scan(h->id, frame_idx, p);
            }
        } else if (tag == Token::LoopTail) {
            for (size_t r = 0; r + kBlockPairRecordBytes <= h->regions.size(); r += kBlockPairRecordBytes) {
                if (h->regions[r] == 3u && TokenScanner::read_u32(h->regions, r + kBlockPairEndOffset) == source) {
                    uint32_t p = TokenScanner::read_u32(h->regions, r + kBlockPairStartOffset) + 1u;
                    p += call_len(*h, p);
                    if (valid) scan(h->id, frame_idx, p);
                    break;
                }
            }
        }
        return valid;
    }
    return valid;
}

bool ParsedDebugPayload::load_file(const std::string& path_utf8, std::string& out_error) {
    handlers.clear();
    points.clear();
    variables.clear();
    fields.clear();
    legacy_bytes.clear();
    llvm_debug_map = false;
    runtime_reports_image = false;

    if (path_utf8.empty()) {
        out_error = "调试映射文件 (.debug.bin) 路径为空";
        return false;
    }
    std::ifstream ifs(utf8_to_fs_path(path_utf8), std::ios::binary);
    if (!ifs) {
        out_error = "无法打开调试映射文件：" + path_utf8;
        return false;
    }
    uint32_t hdr[4]{};
    if (!ifs.read(reinterpret_cast<char*>(hdr), sizeof(hdr))) {
        out_error = "调试映射文件头不完整";
        return false;
    }
    const bool is_llvm = (hdr[0] == protocol::LlvmMapSignature);
    const bool sig_ok = is_llvm || hdr[0] == protocol::MapSignature || hdr[0] == protocol::LegacyMapSignature;
    const bool bytes_ok = is_llvm ? (hdr[1] == 0u) : (hdr[1] >= 88u && hdr[1] <= 128u * 1024u * 1024u);
    if (!sig_ok || !bytes_ok || hdr[2] > 1000000u || hdr[3] > 100000u) {
        out_error = "调试映射文件签名或长度非法";
        return false;
    }
    llvm_debug_map = is_llvm;
    runtime_reports_image = is_llvm || (hdr[0] == protocol::MapSignature);

    handlers.resize(hdr[3]);
    points.resize(hdr[2]);
    legacy_bytes.resize(hdr[1]);
    if (hdr[3] > 0u && !ifs.read(reinterpret_cast<char*>(handlers.data()),
                                 static_cast<std::streamsize>(hdr[3] * sizeof(RawDebugHandler)))) {
        out_error = "调试映射 handler 表截断";
        return false;
    }
    if (hdr[2] > 0u && !ifs.read(reinterpret_cast<char*>(points.data()),
                                 static_cast<std::streamsize>(hdr[2] * sizeof(RawDebugPoint)))) {
        out_error = "调试映射源码点表截断";
        return false;
    }
    uint32_t var_count = 0u;
    if (!ifs.read(reinterpret_cast<char*>(&var_count), sizeof(var_count)) || var_count > 100000u) {
        out_error = "调试映射变量表计数非法";
        return false;
    }
    variables.resize(var_count);
    if (var_count > 0u && !ifs.read(reinterpret_cast<char*>(variables.data()),
                                    static_cast<std::streamsize>(var_count * sizeof(RawDebugVariable)))) {
        out_error = "调试映射变量表截断";
        return false;
    }
    if (hdr[1] > 0u && !ifs.read(reinterpret_cast<char*>(legacy_bytes.data()),
                                 static_cast<std::streamsize>(hdr[1]))) {
        out_error = "调试映射容器字节截断";
        return false;
    }
    if (is_llvm && ifs.peek() != std::char_traits<char>::eof()) {
        uint32_t count = 0;
        if (!ifs.read(reinterpret_cast<char*>(&count), sizeof(count)) || count > 100000) {
            out_error = "调试映射成员计数非法";
            return false;
        }
        fields.resize(count);
        if (!ifs.read(reinterpret_cast<char*>(fields.data()), count * sizeof(wire::DebugField))) {
            out_error = "调试映射成员表截断";
            return false;
        }
    }
    if (ifs.peek() != std::char_traits<char>::eof()) {
        out_error = "调试映射文件尾部存在多余字节";
        return false;
    }
    for (const auto& pt : points) {
        bool found = false;
        for (const auto& h : handlers) {
            if (pt.handler == h.handler && pt.code >= h.start && (pt.code - h.start) < h.size) {
                found = true;
                break;
            }
        }
        if (!found) {
            out_error = "调试映射源码点超出子程序范围";
            return false;
        }
    }
    return true;
}

} // namespace debug_detail

std::vector<HandlerStatementRow> collect_handler_statement_rows(
    const eobjparse::sections::Handler& h,
    eobjparse::text::Charset charset) {
    std::vector<HandlerStatementRow> rows;
    auto display = eobjparse::program::DecodeHandlerCode(h.code, charset);
    std::vector<eobjparse::program::Statement> statements;
    const bool has_folded = std::any_of(display.statements.begin(), display.statements.end(),
                                        [](const eobjparse::program::Statement& row) {
                                            return row.hasCall && (row.flags & 8u) != 0u;
                                        });
    if (has_folded) {
        const std::span<const uint8_t> stream(h.code.statements.data(), h.code.statements.size());
        if (auto expanded = eobjparse::program::DecodeStatementsForSource(stream, charset)) {
            statements = std::move(*expanded);
        } else {
            statements = std::move(display.statements);
        }
    } else {
        statements = std::move(display.statements);
    }
    rows.reserve(statements.size());
    for (const auto& st : statements) {
        const uint8_t tag = st.tag;
        if ((tag >= 0x51u && tag <= 0x55u) || tag == 0x75u ||
            tag == 0x50u || tag == 0x72u || tag == 0x73u ||
            tag == 0x6Du || tag == 0x6Fu || tag == 0x74u) {
            continue;
        }
        if (!st.hasCall) continue;
        // 跳过纯空行语句（与 ALGUI_CLASS_CODE_EDITOR 非空语句体行 1:1 对齐）
        if (st.library == 0xFFFFu && st.firstText.empty() && st.secondText.empty()) {
            continue;
        }
        // 保存为文本的语句会在编译时重新解析，此时尚无支持库槽号。
        const bool pending = (st.flags & 0x60u) == 0x40u && !st.firstText.empty();
        const bool is_exec = pending || (st.library != 0xFFFFu && (st.flags & 0x20u) == 0u);
        rows.push_back({st.offset, tag, is_exec});
    }
    return rows;
}

} // namespace easycore_ide::core
