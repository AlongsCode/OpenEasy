#include "ide_pinyin.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace easycore_ide::core {

namespace {

constexpr uint32_t MIN_CN_CHAR_UNICODE_VALUE = 0x4E00u;
constexpr uint32_t MAX_CN_CHAR_UNICODE_VALUE = 0x9FA5u;

enum class pysm : uint8_t {
    nop,
    b, c, d, f, g, h, j, k, l, m, n, p, q, r, s, t, w, x, y, z,
    ch, sh, zh
};

enum class pyym : uint8_t {
    nop,
    a, ai, an, ang, ao,
    e, ei, en, eng, er,
    g,
    i, ia, ian, iang, iao, ie, in, ing, iong, iu,
    m, n, ng,
    o, ong, ou,
    u, ua, uai, uan, uang, ue, ui, un, uo,
    v, ve,
    ê
};

struct PinYin {
    pysm sm;
    pyym ym;
};

struct HanZiInfo {
    uint8_t  MultiCount;
    uint16_t MultiIndex;
    PinYin   MultiTone;
};

using PinYin2 = PinYin[2];
using PinYin3 = PinYin[3];
using PinYin4 = PinYin[4];
using PinYin5 = PinYin[5];
using PinYin6 = PinYin[6];
using PinYin7 = PinYin[7];
using PinYin8 = PinYin[8];
using PinYin9 = PinYin[9];

constexpr const char* kPinYinSm[] = {
    "", "b", "c", "d", "f", "g", "h", "j", "k", "l", "m", "n",
    "p", "q", "r", "s", "t", "w", "x", "y", "z", "ch", "sh", "zh"
};

constexpr const char* kPinYinYm[] = {
    "", "a", "ai", "an", "ang", "ao",
    "e", "ei", "en", "eng", "er",
    "g",
    "i", "ia", "ian", "iang", "iao", "ie", "in", "ing", "iong", "iu",
    "m", "n", "ng",
    "o", "ong", "ou",
    "u", "ua", "uai", "uan", "uang", "ue", "ui", "un", "uo",
    "v", "ve",
    "e" // 将罕见韵母 ê 归一化为 ASCII 'e'，便于键盘直接键入匹配
};

#include "ide_pinyin_data.inl"

const PinYin* lookup_hanzi_pinyins(uint32_t cp, uint8_t& out_count) noexcept {
    out_count = 0u;
    if (cp < MIN_CN_CHAR_UNICODE_VALUE || cp > MAX_CN_CHAR_UNICODE_VALUE) return nullptr;
    const auto& info = all_pinyin[cp - MIN_CN_CHAR_UNICODE_VALUE];
    if (info.MultiCount == 0u) return nullptr;
    if (info.MultiCount == 1u) {
        out_count = 1u;
        return &info.MultiTone;
    }
    const uint16_t idx = info.MultiIndex;
    switch (info.MultiCount) {
        case 2u: if (idx < s_pinyin2_cout) { out_count = 2u; return s_pinyin2[idx]; } break;
        case 3u: if (idx < s_pinyin3_cout) { out_count = 3u; return s_pinyin3[idx]; } break;
        case 4u: if (idx < s_pinyin4_cout) { out_count = 4u; return s_pinyin4[idx]; } break;
        case 5u: if (idx < s_pinyin5_cout) { out_count = 5u; return s_pinyin5[idx]; } break;
        case 6u: if (idx < s_pinyin6_cout) { out_count = 6u; return s_pinyin6[idx]; } break;
        case 7u: if (idx < s_pinyin7_cout) { out_count = 7u; return s_pinyin7[idx]; } break;
        case 8u: if (idx < s_pinyin8_cout) { out_count = 8u; return s_pinyin8[idx]; } break;
        default: break;
    }
    return nullptr;
}

std::string format_syllable(const PinYin& py) {
    std::string s = kPinYinSm[static_cast<uint8_t>(py.sm)];
    s += kPinYinYm[static_cast<uint8_t>(py.ym)];
    return s;
}

char syllable_first_char(const PinYin& py) noexcept {
    const char* sm = kPinYinSm[static_cast<uint8_t>(py.sm)];
    if (sm[0] != '\0') return sm[0];
    const char* ym = kPinYinYm[static_cast<uint8_t>(py.ym)];
    return ym[0];
}

// UTF-8 码点解码（非法字节按单字节跳过）
void decode_utf8_codepoints(std::string_view utf8, std::vector<uint32_t>& out) {
    out.clear();
    out.reserve(utf8.size());
    const size_t n = utf8.size();
    size_t i = 0;
    while (i < n) {
        const uint8_t b0 = static_cast<uint8_t>(utf8[i]);
        if (b0 < 0x80u) {
            out.push_back(b0);
            ++i;
        } else if ((b0 & 0xE0u) == 0xC0u && i + 1 < n) {
            const uint8_t b1 = static_cast<uint8_t>(utf8[i + 1]);
            if ((b1 & 0xC0u) == 0x80u) {
                out.push_back(((b0 & 0x1Fu) << 6u) | (b1 & 0x3Fu));
                i += 2;
            } else {
                out.push_back(0xFFFDu);
                ++i;
            }
        } else if ((b0 & 0xF0u) == 0xE0u && i + 2 < n) {
            const uint8_t b1 = static_cast<uint8_t>(utf8[i + 1]);
            const uint8_t b2 = static_cast<uint8_t>(utf8[i + 2]);
            if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u) {
                out.push_back(((b0 & 0x0Fu) << 12u) | ((b1 & 0x3Fu) << 6u) | (b2 & 0x3Fu));
                i += 3;
            } else {
                out.push_back(0xFFFDu);
                ++i;
            }
        } else if ((b0 & 0xF8u) == 0xF0u && i + 3 < n) {
            const uint8_t b1 = static_cast<uint8_t>(utf8[i + 1]);
            const uint8_t b2 = static_cast<uint8_t>(utf8[i + 2]);
            const uint8_t b3 = static_cast<uint8_t>(utf8[i + 3]);
            if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u && (b3 & 0xC0u) == 0x80u) {
                out.push_back(((b0 & 0x07u) << 18u) | ((b1 & 0x3Fu) << 12u) |
                              ((b2 & 0x3Fu) << 6u) | (b3 & 0x3Fu));
                i += 4;
            } else {
                out.push_back(0xFFFDu);
                ++i;
            }
        } else {
            out.push_back(0xFFFDu);
            ++i;
        }
    }
}

std::string compact_lower_ascii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c == ' ' || c == '\t') continue;
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        out.push_back(c);
    }
    return out;
}

bool ascii_iequal(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        char ca = a[i], cb = b[i];
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb - 'A' + 'a');
        if (ca != cb) return false;
    }
    return true;
}

bool ascii_istarts_with(std::string_view text, std::string_view prefix) noexcept {
    if (prefix.size() > text.size()) return false;
    return ascii_iequal(text.substr(0, prefix.size()), prefix);
}

// 现代汉语高频双读音多音字（在编程标识符中两个读音都极常见，如 换行符=hhf / 长整数型=czsx /
// 取文本长度=qwbcd / 输出调试文本=sctswb / 播放音乐=bfyy / 弹出菜单=tccd / 重定义数组=cdysz）。
// 仅这些字允许前 2 个现代读音参与精准匹配；其余多音字只用首选常用读音（pys[0]），
// 彻底隔绝康熙/Unihan 罕见古音（如 于=xu 把 `xx` 误判为 `小于`、除=shu 把 `ss` 误判为 `删除`）。
bool is_common_modern_dual_polyphone(uint32_t cp) noexcept {
    switch (cp) {
        case 0x884Cu: // 行 xing / hang
        case 0x957Fu: // 长 zhang / chang
        case 0x91CDu: // 重 zhong / chong
        case 0x8C03u: // 调 diao / tiao
        case 0x4E50u: // 乐 le / yue
        case 0x5F39u: // 弹 dan / tan
        case 0x6821u: // 校 xiao / jiao
        case 0x5947u: // 奇 qi / ji
        case 0x7C98u: // 粘 zhan / nian
        case 0x89D2u: // 角 jiao / jue
        case 0x964Du: // 降 jiang / xiang
        case 0x7CFBu: // 系 xi / ji
        case 0x5361u: // 卡 ka / qia
        case 0x7387u: // 率 lv / shuai
        case 0x8840u: // 血 xue / xie
        case 0x85CFu: // 藏 cang / zang
        case 0x76DBu: // 盛 sheng / cheng
        case 0x5708u: // 圈 quan / juan
        case 0x5C4Fu: // 屏 ping / bing
        case 0x7701u: // 省 sheng / xing
        case 0x4F1Au: // 会 hui / kuai
            return true;
        default:
            return false;
    }
}

// 每个候选码点的可选拼音读音集合（固定栈缓冲，零堆分配，最大单音节仅 6 字节如 zhuang）
struct CharSyllables {
    uint32_t codepoint = 0;
    char    readings[8][8]{};
    uint8_t lens[8]{};
    uint8_t count = 0;
    uint8_t primary_count = 0; // 允许参与精准匹配的现代常用读音个数（1 或 2）
    bool    is_hanzi = false;
    char    literal_ascii = 0; // 非汉字 ASCII 字符（小写）
};

uint8_t format_syllable_buf(const PinYin& py, char out[8]) noexcept {
    const char* sm = kPinYinSm[static_cast<uint8_t>(py.sm)];
    const char* ym = kPinYinYm[static_cast<uint8_t>(py.ym)];
    uint8_t n = 0;
    while (*sm && n < 7u) out[n++] = *sm++;
    while (*ym && n < 7u) out[n++] = *ym++;
    out[n] = '\0';
    return n;
}

void fill_char_syllables(uint32_t cp, CharSyllables& cs) noexcept {
    cs.codepoint = cp;
    cs.count = 0;
    cs.primary_count = 0;
    cs.is_hanzi = false;
    cs.literal_ascii = 0;
    uint8_t cnt = 0;
    if (const PinYin* pys = lookup_hanzi_pinyins(cp, cnt); pys && cnt > 0) {
        cs.is_hanzi = true;
        for (uint8_t k = 0; k < cnt && cs.count < 8; ++k) {
            char buf[8];
            const uint8_t len = format_syllable_buf(pys[k], buf);
            if (len == 0) continue;
            bool dup = false;
            for (uint8_t j = 0; j < cs.count; ++j) {
                if (cs.lens[j] == len && std::memcmp(cs.readings[j], buf, len) == 0) {
                    dup = true;
                    break;
                }
            }
            if (!dup) {
                std::memcpy(cs.readings[cs.count], buf, len + 1u);
                cs.lens[cs.count] = len;
                ++cs.count;
            }
        }
        if (cs.count > 0) {
            cs.primary_count = (is_common_modern_dual_polyphone(cp) && cs.count >= 2u) ? 2u : 1u;
        }
    } else if (cp < 0x80u) {
        char c = static_cast<char>(cp);
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        cs.literal_ascii = c;
    }
}

// 解码单个 UTF-8 码点并推进索引（用于快速首字剪枝，零分配）
uint32_t next_utf8_cp(std::string_view utf8, size_t& i) noexcept {
    const size_t n = utf8.size();
    const uint8_t b0 = static_cast<uint8_t>(utf8[i]);
    if (b0 < 0x80u) { ++i; return b0; }
    if ((b0 & 0xE0u) == 0xC0u && i + 1 < n) {
        const uint8_t b1 = static_cast<uint8_t>(utf8[i + 1]);
        if ((b1 & 0xC0u) == 0x80u) { i += 2; return ((b0 & 0x1Fu) << 6u) | (b1 & 0x3Fu); }
    } else if ((b0 & 0xF0u) == 0xE0u && i + 2 < n) {
        const uint8_t b1 = static_cast<uint8_t>(utf8[i + 1]);
        const uint8_t b2 = static_cast<uint8_t>(utf8[i + 2]);
        if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u) {
            i += 3;
            return ((b0 & 0x0Fu) << 12u) | ((b1 & 0x3Fu) << 6u) | (b2 & 0x3Fu);
        }
    } else if ((b0 & 0xF8u) == 0xF0u && i + 3 < n) {
        const uint8_t b1 = static_cast<uint8_t>(utf8[i + 1]);
        const uint8_t b2 = static_cast<uint8_t>(utf8[i + 2]);
        const uint8_t b3 = static_cast<uint8_t>(utf8[i + 3]);
        if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u && (b3 & 0xC0u) == 0x80u) {
            i += 4;
            return ((b0 & 0x07u) << 18u) | ((b1 & 0x3Fu) << 12u) | ((b2 & 0x3Fu) << 6u) | (b3 & 0x3Fu);
        }
    }
    ++i;
    return 0xFFFDu;
}

// 极速首字剪枝：检查候选词首个有效字是否可能以 q0 开头（过滤掉 ~95% 不匹配命令，零分配）
bool first_char_can_match_pinyin(std::string_view candidate_utf8, char q0) noexcept {
    size_t i = 0;
    const size_t n = candidate_utf8.size();
    while (i < n) {
        const uint32_t cp = next_utf8_cp(candidate_utf8, i);
        if (cp < 0x80u) {
            char c = static_cast<char>(cp);
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            if (c == q0) return true;
            if (c == '_' || c == ' ' || c == '-') continue;
            return false;
        }
        uint8_t cnt = 0;
        if (const PinYin* pys = lookup_hanzi_pinyins(cp, cnt); pys && cnt > 0) {
            for (uint8_t k = 0; k < cnt; ++k) {
                if (syllable_first_char(pys[k]) == q0) return true;
            }
            return false;
        }
        return false;
    }
    return false;
}

// 多音字首字母匹配：判断 query 是否为首字母组合的前缀（或整词）
//   - primary_only = true : 仅匹配每个汉字的现代常用读音（primary_count，1 或 2），避免古音误判精准匹配
bool match_polyphone_initials(const CharSyllables* syms,
                              size_t n,
                              size_t start_idx,
                              std::string_view q,
                              bool whole_only,
                              bool primary_only = false) noexcept {
    if (q.empty()) return false;
    size_t si = start_idx;
    size_t qi = 0;
    while (qi < q.size() && si < n) {
        const auto& cs = syms[si];
        if (cs.is_hanzi && cs.count > 0) {
            const uint8_t lim = primary_only ? cs.primary_count : cs.count;
            bool hit = false;
            for (uint8_t k = 0; k < lim; ++k) {
                if (cs.lens[k] > 0 && cs.readings[k][0] == q[qi]) {
                    hit = true;
                    break;
                }
            }
            if (!hit) return false;
            ++qi;
            ++si;
        } else if (cs.literal_ascii != 0) {
            // 忽略候选里的非字母数字分隔符（如 '_' 仅在查询不含 '_' 时跳过）
            if (cs.literal_ascii == q[qi]) {
                ++qi;
                ++si;
            } else if (cs.literal_ascii == '_' || cs.literal_ascii == ' ' || cs.literal_ascii == '-') {
                ++si;
            } else {
                return false;
            }
        } else {
            return false;
        }
    }
    if (qi < q.size()) return false;
    if (!whole_only) return true;
    // whole_only：确保剩余没有未消费的有效字符
    while (si < n) {
        const auto& cs = syms[si];
        if (cs.is_hanzi && cs.count > 0) return false;
        if (cs.literal_ascii != 0 && cs.literal_ascii != '_' && cs.literal_ascii != ' ') return false;
        ++si;
    }
    return true;
}

// 多音字全拼/声母混拼匹配（记忆化 DP，O(N*M)）
//   - full_syllable_only = true : 每个汉字必须匹配整音节（或结尾处前缀）
//   - full_syllable_only = false: 每个汉字可匹配首字母或整音节（如 xinxk -> 信息框）
//   - primary_only       = true : 仅匹配每个汉字的首选常用读音（pys[0]）
bool match_polyphone_syllables(const CharSyllables* syms,
                               size_t n,
                               size_t start_idx,
                               std::string_view q,
                               bool full_syllable_only,
                               bool whole_only,
                               bool primary_only = false) {
    const size_t m = q.size();
    if (m == 0 || start_idx >= n) return false;

    const size_t rows = n - start_idx + 1;
    const size_t cols = m + 1;
    const size_t need = rows * cols;
    // 0 = 未访问, 1 = 失败, 2 = 成功（常规标识符用栈缓冲，零堆分配）
    uint8_t stack_memo[512];
    std::vector<uint8_t> heap_memo;
    uint8_t* memo = stack_memo;
    if (need <= sizeof(stack_memo)) {
        std::memset(stack_memo, 0, need);
    } else {
        heap_memo.assign(need, 0u);
        memo = heap_memo.data();
    }

    auto dfs = [&](auto&& self, size_t si, size_t qi) -> bool {
        if (qi == m) {
            if (!whole_only) return true;
            for (size_t k = si; k < n; ++k) {
                if (syms[k].is_hanzi && syms[k].count > 0) return false;
                if (syms[k].literal_ascii != 0 && syms[k].literal_ascii != '_' && syms[k].literal_ascii != ' ')
                    return false;
            }
            return true;
        }
        if (si >= n) return false;

        const size_t cell = (si - start_idx) * cols + qi;
        if (memo[cell] != 0u) return memo[cell] == 2u;

        bool ok = false;
        const auto& cs = syms[si];
        if (static_cast<unsigned char>(q[qi]) >= 0x80u) {
            // 混输时汉字必须原字相等，不能让同音字参与自动替换。
            size_t next = qi;
            const auto cp = next_utf8_cp(q, next);
            ok = cp == cs.codepoint && self(self, si + 1, next);
        } else if (cs.is_hanzi && cs.count > 0) {
            const uint8_t lim = primary_only ? cs.primary_count : cs.count;
            for (uint8_t k = 0; k < lim && !ok; ++k) {
                const std::string_view syl(cs.readings[k], cs.lens[k]);
                if (syl.empty()) continue;

                // 1) 完整音节匹配
                if (qi + syl.size() <= m && q.substr(qi, syl.size()) == syl) {
                    if (self(self, si + 1, qi + syl.size())) ok = true;
                }
                // 2) 查询末尾落在音节内部（非 whole_only 时允许前缀命中，如 "xinx" 命中 "信息框"）
                if (!ok && !whole_only && qi + syl.size() > m &&
                    syl.starts_with(q.substr(qi))) {
                    ok = true;
                }
                // 3) 混拼模式允许单字简拼首字母（如 "xinxk" -> "xin"+"x"+"k"）
                if (!ok && !full_syllable_only && syl[0] == q[qi]) {
                    if (self(self, si + 1, qi + 1)) ok = true;
                }
            }
        } else if (cs.literal_ascii != 0) {
            if (cs.literal_ascii == q[qi]) {
                ok = self(self, si + 1, qi + 1);
            } else if (cs.literal_ascii == '_' || cs.literal_ascii == ' ' || cs.literal_ascii == '-') {
                ok = self(self, si + 1, qi);
            }
        }

        memo[cell] = ok ? 2u : 1u;
        return ok;
    };

    return dfs(dfs, start_idx, 0);
}

} // namespace

bool is_ascii_pinyin_query(std::string_view query_utf8) noexcept {
    if (query_utf8.empty()) return false;
    bool has_alpha = false;
    for (unsigned char c : query_utf8) {
        if (c >= 0x80u) return false;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
            has_alpha = true;
        } else if (!((c >= '0' && c <= '9') || c == '_' || c == ' ')) {
            return false;
        }
    }
    return has_alpha;
}

std::string pinyin_initials_utf8(std::string_view utf8) {
    std::vector<uint32_t> cps;
    decode_utf8_codepoints(utf8, cps);
    std::string out;
    out.reserve(cps.size());
    for (uint32_t cp : cps) {
        uint8_t cnt = 0;
        if (const PinYin* pys = lookup_hanzi_pinyins(cp, cnt); pys && cnt > 0) {
            const char ch = syllable_first_char(pys[0]);
            if (ch != '\0') out.push_back(ch);
        } else if (cp >= 'A' && cp <= 'Z') {
            out.push_back(static_cast<char>(cp - 'A' + 'a'));
        } else if (cp >= 'a' && cp <= 'z') {
            out.push_back(static_cast<char>(cp));
        }
    }
    return out;
}

std::string pinyin_full_utf8(std::string_view utf8) {
    std::vector<uint32_t> cps;
    decode_utf8_codepoints(utf8, cps);
    std::string out;
    out.reserve(cps.size() * 3u);
    for (uint32_t cp : cps) {
        uint8_t cnt = 0;
        if (const PinYin* pys = lookup_hanzi_pinyins(cp, cnt); pys && cnt > 0) {
            out += format_syllable(pys[0]);
        } else if (cp < 0x80u) {
            char c = static_cast<char>(cp);
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            out.push_back(c);
        }
    }
    return out;
}

SymbolMatchResult match_symbol_utf8(std::string_view candidate_utf8,
                                    std::string_view english_utf8,
                                    std::string_view query_utf8,
                                    bool explicit_pinyin_only,
                                    bool whole_only) {
    if (candidate_utf8.empty() || query_utf8.empty()) return {};

    // 1. 原文精确/前缀匹配（忽略 ASCII 大小写，非显式拼音前缀时优先）
    if (!explicit_pinyin_only) {
        if (ascii_iequal(candidate_utf8, query_utf8)) {
            return {SymbolMatchKind::Exact, 1000};
        }
        if (!whole_only && ascii_istarts_with(candidate_utf8, query_utf8)) {
            return {SymbolMatchKind::Prefix, 880};
        }
        if (!english_utf8.empty()) {
            if (ascii_iequal(english_utf8, query_utf8)) {
                return {SymbolMatchKind::EnglishExact, 840};
            }
            if (!whole_only && ascii_istarts_with(english_utf8, query_utf8)) {
                return {SymbolMatchKind::EnglishPrefix, 740};
            }
        }
    }

    // 2. 保留汉字原文，允许同一标识符内穿插首字母或全拼（如“取文本zb”）。
    const bool ascii_py = is_ascii_pinyin_query(query_utf8);
    const bool mixed = !ascii_py &&
        query_utf8.find_first_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ") != std::string_view::npos &&
        std::any_of(query_utf8.begin(), query_utf8.end(), [](unsigned char ch) { return ch >= 0x80u; });
    if (ascii_py || mixed) {
        size_t first = 0;
        const bool literal_first = static_cast<unsigned char>(query_utf8.front()) >= 0x80u;
        if (literal_first) {
            next_utf8_cp(query_utf8, first);
            if (!candidate_utf8.starts_with(query_utf8.substr(0, first))) return {};
        }
        char qbuf[64];
        std::string qheap;
        std::string_view q;
        if (query_utf8.size() <= sizeof(qbuf)) {
            size_t qn = 0;
            for (char c : query_utf8) {
                if (c == ' ' || c == '\t') continue;
                if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
                qbuf[qn++] = c;
            }
            q = std::string_view(qbuf, qn);
        } else {
            qheap = compact_lower_ascii(query_utf8);
            q = qheap;
        }
        if (!q.empty() && (literal_first || first_char_can_match_pinyin(candidate_utf8, q[0]))) {
            CharSyllables stack_syms[48];
            std::vector<CharSyllables> heap_syms;
            CharSyllables* syms_ptr = stack_syms;
            size_t sym_count = 0;
            bool has_hanzi = false;
            size_t ci = 0;
            const size_t cn = candidate_utf8.size();
            while (ci < cn) {
                const uint32_t cp = next_utf8_cp(candidate_utf8, ci);
                if (sym_count < 48 && heap_syms.empty()) {
                    fill_char_syllables(cp, stack_syms[sym_count]);
                    if (stack_syms[sym_count].is_hanzi) has_hanzi = true;
                    ++sym_count;
                } else {
                    if (heap_syms.empty()) {
                        heap_syms.reserve(64);
                        heap_syms.insert(heap_syms.end(), stack_syms, stack_syms + sym_count);
                    }
                    CharSyllables cs;
                    fill_char_syllables(cp, cs);
                    if (cs.is_hanzi) has_hanzi = true;
                    heap_syms.push_back(cs);
                    syms_ptr = heap_syms.data();
                    sym_count = heap_syms.size();
                }
            }

            // 允许跳过候选开头的前导下划线（如 `__启动窗口_创建完毕` 直接键入 `qdc` 命中）
            size_t lead = 0;
            if (q[0] != '_') {
                while (lead < sym_count && syms_ptr[lead].literal_ascii == '_') ++lead;
            }
            if (has_hanzi && lead < sym_count) {
                const int32_t lead_penalty = (lead > 0) ? 15 : 0;
                if (mixed && match_polyphone_syllables(syms_ptr, sym_count, lead, q, false, true, true)) {
                    return {SymbolMatchKind::PinyinMixedExact, 810 - lead_penalty};
                }
                if (match_polyphone_initials(syms_ptr, sym_count, lead, q, true, true)) {
                    return {SymbolMatchKind::PinyinInitialsExact, 820 - lead_penalty};
                }
                if (match_polyphone_syllables(syms_ptr, sym_count, lead, q, true, true, true)) {
                    return {SymbolMatchKind::PinyinFullExact, 800 - lead_penalty};
                }
                if (!whole_only) {
                    if (match_polyphone_initials(syms_ptr, sym_count, lead, q, false, true)) {
                        return {SymbolMatchKind::PinyinInitialsPrefix, 720 - lead_penalty};
                    }
                    if (match_polyphone_syllables(syms_ptr, sym_count, lead, q, false, false, true)) {
                        return {SymbolMatchKind::PinyinSyllablePrefix, 660 - lead_penalty};
                    }
                    if (match_polyphone_initials(syms_ptr, sym_count, lead, q, false, false)) {
                        return {SymbolMatchKind::PinyinInitialsPrefix, 640 - lead_penalty};
                    }
                    if (match_polyphone_syllables(syms_ptr, sym_count, lead, q, false, false, false)) {
                        return {SymbolMatchKind::PinyinSyllablePrefix, 600 - lead_penalty};
                    }
                } else {
                    if (match_polyphone_initials(syms_ptr, sym_count, lead, q, true, false)) {
                        return {SymbolMatchKind::PinyinInitialsPrefix, 640 - lead_penalty};
                    }
                    if (match_polyphone_syllables(syms_ptr, sym_count, lead, q, true, true, false)) {
                        return {SymbolMatchKind::PinyinSyllablePrefix, 600 - lead_penalty};
                    }
                }
            }
        }
    }

    // 按原版规则仅匹配词首原文或拼音前缀，不做任意位置子串匹配
    return {};
}

} // namespace easycore_ide::core
