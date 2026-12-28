#include "ide_core/ide_diff_engine.hpp"

#include <algorithm>
#include <cstddef>
#include <unordered_map>

namespace easycore_ide::core {

namespace {

enum class EditOp : uint8_t { Equal = 0, Delete = 1, Insert = 2 };

struct EditEntry {
    EditOp  op = EditOp::Equal;
    int32_t old_idx = -1;
    int32_t new_idx = -1;
};

struct SplitLinesResult {
    std::vector<std::string_view> lines;
    std::string                   eol = "\n";
    bool                          trailing_eol = false;
    bool                          has_utf8_bom = false;
};

SplitLinesResult split_diff_lines(std::string_view text) {
    SplitLinesResult r;
    if (text.size() >= 3 &&
        static_cast<unsigned char>(text[0]) == 0xEFu &&
        static_cast<unsigned char>(text[1]) == 0xBBu &&
        static_cast<unsigned char>(text[2]) == 0xBFu) {
        r.has_utf8_bom = true;
        text.remove_prefix(3);
    }
    if (text.find("\r\n") != std::string_view::npos) {
        r.eol = "\r\n";
    }
    if (text.empty()) return r;

    r.trailing_eol = (text.back() == '\n');
    size_t pos = 0;
    while (pos < text.size()) {
        const size_t nl = text.find('\n', pos);
        if (nl == std::string_view::npos) {
            size_t end = text.size();
            if (end > pos && text[end - 1] == '\r') --end;
            r.lines.push_back(text.substr(pos, end - pos));
            break;
        }
        size_t end = nl;
        if (end > pos && text[end - 1] == '\r') --end;
        r.lines.push_back(text.substr(pos, end - pos));
        pos = nl + 1;
    }
    return r;
}

// 计算两行文本的公共 UTF-8 码点前缀与后缀，输出各自中部变化区间。
void compute_inline_spans(std::string_view a, std::string_view b,
                          std::vector<DiffInlineSpan>& out_a,
                          std::vector<DiffInlineSpan>& out_b) {
    out_a.clear();
    out_b.clear();
    if (a == b) return;

    auto utf8_char_len = [](unsigned char lead) -> size_t {
        if ((lead & 0x80u) == 0u) return 1;
        if ((lead & 0xE0u) == 0xC0u) return 2;
        if ((lead & 0xF0u) == 0xE0u) return 3;
        if ((lead & 0xF8u) == 0xF0u) return 4;
        return 1;
    };

    size_t prefix = 0;
    while (prefix < a.size() && prefix < b.size()) {
        const size_t la = utf8_char_len(static_cast<unsigned char>(a[prefix]));
        const size_t lb = utf8_char_len(static_cast<unsigned char>(b[prefix]));
        if (la != lb || prefix + la > a.size() || prefix + lb > b.size()) break;
        if (a.substr(prefix, la) != b.substr(prefix, lb)) break;
        prefix += la;
    }

    size_t a_end = a.size();
    size_t b_end = b.size();
    while (a_end > prefix && b_end > prefix) {
        // 回退到一个 UTF-8 码点首字节
        size_t pa = a_end - 1;
        while (pa > prefix && (static_cast<unsigned char>(a[pa]) & 0xC0u) == 0x80u) --pa;
        size_t pb = b_end - 1;
        while (pb > prefix && (static_cast<unsigned char>(b[pb]) & 0xC0u) == 0x80u) --pb;
        const size_t la = a_end - pa;
        const size_t lb = b_end - pb;
        if (la != lb || a.substr(pa, la) != b.substr(pb, lb)) break;
        a_end = pa;
        b_end = pb;
    }

    if (a_end > prefix) {
        out_a.push_back({static_cast<uint32_t>(prefix), static_cast<uint32_t>(a_end - prefix)});
    }
    if (b_end > prefix) {
        out_b.push_back({static_cast<uint32_t>(prefix), static_cast<uint32_t>(b_end - prefix)});
    }
}

// Myers O(ND) 算法（在超大规模或差异极大时平滑退化，确保响应时间可控）
std::vector<EditEntry> myers_diff_core(const std::vector<uint64_t>& a_hash,
                                       const std::vector<std::string_view>& a,
                                       int32_t a_off, int32_t n,
                                       const std::vector<uint64_t>& b_hash,
                                       const std::vector<std::string_view>& b,
                                       int32_t b_off, int32_t m) {
    std::vector<EditEntry> result;
    if (n == 0 && m == 0) return result;
    if (n == 0) {
        result.reserve(static_cast<size_t>(m));
        for (int32_t j = 0; j < m; ++j) result.push_back({EditOp::Insert, -1, b_off + j});
        return result;
    }
    if (m == 0) {
        result.reserve(static_cast<size_t>(n));
        for (int32_t i = 0; i < n; ++i) result.push_back({EditOp::Delete, a_off + i, -1});
        return result;
    }

    auto lines_eq = [&](int32_t i, int32_t j) -> bool {
        return a_hash[static_cast<size_t>(a_off + i)] == b_hash[static_cast<size_t>(b_off + j)] &&
               a[static_cast<size_t>(a_off + i)] == b[static_cast<size_t>(b_off + j)];
    };

    const int32_t max_d = std::min<int32_t>(n + m, 2000);
    const int32_t offset = max_d + 1;
    std::vector<int32_t> v(static_cast<size_t>(2 * max_d + 3), 0);
    std::vector<std::vector<int32_t>> trace;
    trace.reserve(64);

    int32_t found_d = -1;
    for (int32_t d = 0; d <= max_d; ++d) {
        trace.push_back(v);
        for (int32_t k = -d; k <= d; k += 2) {
            int32_t x = 0;
            if (k == -d || (k != d && v[static_cast<size_t>(offset + k - 1)] < v[static_cast<size_t>(offset + k + 1)])) {
                x = v[static_cast<size_t>(offset + k + 1)];
            } else {
                x = v[static_cast<size_t>(offset + k - 1)] + 1;
            }
            int32_t y = x - k;
            while (x < n && y < m && lines_eq(x, y)) {
                ++x;
                ++y;
            }
            v[static_cast<size_t>(offset + k)] = x;
            if (x >= n && y >= m) {
                found_d = d;
                break;
            }
        }
        if (found_d >= 0) break;
    }

    if (found_d < 0) {
        // 差异超过 2000 行上限时的安全退化：整块先删后增，保证 O(N+M) 无卡顿
        result.reserve(static_cast<size_t>(n + m));
        for (int32_t i = 0; i < n; ++i) result.push_back({EditOp::Delete, a_off + i, -1});
        for (int32_t j = 0; j < m; ++j) result.push_back({EditOp::Insert, -1, b_off + j});
        return result;
    }

    // 回溯最短编辑脚本
    int32_t x = n;
    int32_t y = m;
    result.reserve(static_cast<size_t>(n + m));
    for (int32_t d = found_d; d > 0; --d) {
        const auto& prev_v = trace[static_cast<size_t>(d)];
        const int32_t k = x - y;
        int32_t prev_k = 0;
        if (k == -d || (k != d && prev_v[static_cast<size_t>(offset + k - 1)] < prev_v[static_cast<size_t>(offset + k + 1)])) {
            prev_k = k + 1;
        } else {
            prev_k = k - 1;
        }
        const int32_t prev_x = prev_v[static_cast<size_t>(offset + prev_k)];
        const int32_t prev_y = prev_x - prev_k;

        while (x > prev_x && y > prev_y) {
            result.push_back({EditOp::Equal, a_off + x - 1, b_off + y - 1});
            --x;
            --y;
        }
        if (x == prev_x) {
            result.push_back({EditOp::Insert, -1, b_off + y - 1});
            --y;
        } else {
            result.push_back({EditOp::Delete, a_off + x - 1, -1});
            --x;
        }
    }
    while (x > 0 && y > 0) {
        result.push_back({EditOp::Equal, a_off + x - 1, b_off + y - 1});
        --x;
        --y;
    }
    std::reverse(result.begin(), result.end());
    return result;
}

uint64_t fnv1a_line(std::string_view sv) noexcept {
    uint64_t h = 14695981039346656037ull;
    for (unsigned char c : sv) {
        h ^= c;
        h *= 1099511628211ull;
    }
    return h;
}

std::vector<EditEntry> compute_edit_script(const std::vector<std::string_view>& a,
                                           const std::vector<std::string_view>& b) {
    const int32_t total_a = static_cast<int32_t>(a.size());
    const int32_t total_b = static_cast<int32_t>(b.size());

    // 先剥离完全相同的公共首尾行，极大缩小 Myers 矩阵规模
    int32_t prefix = 0;
    while (prefix < total_a && prefix < total_b && a[static_cast<size_t>(prefix)] == b[static_cast<size_t>(prefix)]) {
        ++prefix;
    }
    int32_t suffix = 0;
    while (suffix < (total_a - prefix) && suffix < (total_b - prefix) &&
           a[static_cast<size_t>(total_a - 1 - suffix)] == b[static_cast<size_t>(total_b - 1 - suffix)]) {
        ++suffix;
    }

    std::vector<EditEntry> out;
    out.reserve(static_cast<size_t>(total_a + total_b));
    for (int32_t i = 0; i < prefix; ++i) {
        out.push_back({EditOp::Equal, i, i});
    }

    const int32_t mid_n = total_a - prefix - suffix;
    const int32_t mid_m = total_b - prefix - suffix;
    if (mid_n > 0 || mid_m > 0) {
        std::vector<uint64_t> a_hash(a.size(), 0u);
        std::vector<uint64_t> b_hash(b.size(), 0u);
        for (int32_t i = prefix; i < total_a - suffix; ++i) {
            a_hash[static_cast<size_t>(i)] = fnv1a_line(a[static_cast<size_t>(i)]);
        }
        for (int32_t j = prefix; j < total_b - suffix; ++j) {
            b_hash[static_cast<size_t>(j)] = fnv1a_line(b[static_cast<size_t>(j)]);
        }
        auto mid = myers_diff_core(a_hash, a, prefix, mid_n, b_hash, b, prefix, mid_m);
        out.insert(out.end(), mid.begin(), mid.end());
    }

    for (int32_t k = 0; k < suffix; ++k) {
        out.push_back({EditOp::Equal, total_a - suffix + k, total_b - suffix + k});
    }
    return out;
}

} // namespace

DiffDocument compute_text_diff(std::string_view old_utf8, std::string_view new_utf8) {
    DiffDocument doc;
    const auto old_split = split_diff_lines(old_utf8);
    const auto new_split = split_diff_lines(new_utf8);
    const auto& a = old_split.lines;
    const auto& b = new_split.lines;

    const auto ops = compute_edit_script(a, b);
    doc.sbs_rows.reserve(ops.size());
    doc.uni_rows.reserve(ops.size());

    size_t idx = 0;
    int32_t cur_old = 0;
    int32_t cur_new = 0;

    while (idx < ops.size()) {
        if (ops[idx].op == EditOp::Equal) {
            const int32_t oi = ops[idx].old_idx;
            const int32_t ni = ops[idx].new_idx;
            DiffSideBySideRow sbs;
            sbs.left_line = oi + 1;
            sbs.right_line = ni + 1;
            sbs.left_kind = DiffLineKind::Context;
            sbs.right_kind = DiffLineKind::Context;
            sbs.left_text = std::string(a[static_cast<size_t>(oi)]);
            sbs.right_text = std::string(b[static_cast<size_t>(ni)]);
            sbs.hunk_index = -1;
            doc.sbs_rows.push_back(std::move(sbs));

            DiffUnifiedRow uni;
            uni.old_line = oi + 1;
            uni.new_line = ni + 1;
            uni.kind = DiffLineKind::Context;
            uni.text = std::string(b[static_cast<size_t>(ni)]);
            uni.hunk_index = -1;
            doc.uni_rows.push_back(std::move(uni));

            cur_old = oi + 1;
            cur_new = ni + 1;
            ++idx;
            continue;
        }

        // 收集连续的非 Equal 编辑块为一个 Hunk
        doc.identical = false;
        const int32_t hunk_id = static_cast<int32_t>(doc.hunks.size());
        DiffHunk hunk;
        hunk.old_start = cur_old;
        hunk.new_start = cur_new;
        hunk.first_sbs_row = static_cast<int32_t>(doc.sbs_rows.size());
        hunk.first_uni_row = static_cast<int32_t>(doc.uni_rows.size());

        std::vector<int32_t> del_indices;
        std::vector<int32_t> ins_indices;
        while (idx < ops.size() && ops[idx].op != EditOp::Equal) {
            if (ops[idx].op == EditOp::Delete) {
                del_indices.push_back(ops[idx].old_idx);
                cur_old = ops[idx].old_idx + 1;
            } else {
                ins_indices.push_back(ops[idx].new_idx);
                cur_new = ops[idx].new_idx + 1;
            }
            ++idx;
        }

        hunk.old_count = static_cast<int32_t>(del_indices.size());
        hunk.new_count = static_cast<int32_t>(ins_indices.size());
        doc.removed_lines += hunk.old_count;
        doc.added_lines += hunk.new_count;

        const size_t pair_count = std::min(del_indices.size(), ins_indices.size());
        const size_t max_count = std::max(del_indices.size(), ins_indices.size());

        // 并排视图：先将 del 与 ins 逐行配对为 Modified（附带行内高亮），多余项以 Empty 对齐
        for (size_t k = 0; k < max_count; ++k) {
            DiffSideBySideRow sbs;
            sbs.hunk_index = hunk_id;
            if (k < pair_count) {
                const int32_t oi = del_indices[k];
                const int32_t ni = ins_indices[k];
                sbs.left_line = oi + 1;
                sbs.right_line = ni + 1;
                sbs.left_kind = DiffLineKind::Modified;
                sbs.right_kind = DiffLineKind::Modified;
                sbs.left_text = std::string(a[static_cast<size_t>(oi)]);
                sbs.right_text = std::string(b[static_cast<size_t>(ni)]);
                compute_inline_spans(sbs.left_text, sbs.right_text, sbs.left_spans, sbs.right_spans);
            } else if (k < del_indices.size()) {
                const int32_t oi = del_indices[k];
                sbs.left_line = oi + 1;
                sbs.right_line = 0;
                sbs.left_kind = DiffLineKind::Removed;
                sbs.right_kind = DiffLineKind::Empty;
                sbs.left_text = std::string(a[static_cast<size_t>(oi)]);
            } else {
                const int32_t ni = ins_indices[k];
                sbs.left_line = 0;
                sbs.right_line = ni + 1;
                sbs.left_kind = DiffLineKind::Empty;
                sbs.right_kind = DiffLineKind::Added;
                sbs.right_text = std::string(b[static_cast<size_t>(ni)]);
            }
            doc.sbs_rows.push_back(std::move(sbs));
        }

        // 行内统一视图：先输出所有删除行，再输出所有新增行（对配对行附带行内高亮）
        for (size_t k = 0; k < del_indices.size(); ++k) {
            const int32_t oi = del_indices[k];
            DiffUnifiedRow uni;
            uni.old_line = oi + 1;
            uni.new_line = 0;
            uni.kind = DiffLineKind::Removed;
            uni.text = std::string(a[static_cast<size_t>(oi)]);
            uni.hunk_index = hunk_id;
            if (k < pair_count) {
                std::vector<DiffInlineSpan> dummy;
                compute_inline_spans(uni.text, b[static_cast<size_t>(ins_indices[k])], uni.spans, dummy);
            }
            doc.uni_rows.push_back(std::move(uni));
        }
        for (size_t k = 0; k < ins_indices.size(); ++k) {
            const int32_t ni = ins_indices[k];
            DiffUnifiedRow uni;
            uni.old_line = 0;
            uni.new_line = ni + 1;
            uni.kind = DiffLineKind::Added;
            uni.text = std::string(b[static_cast<size_t>(ni)]);
            uni.hunk_index = hunk_id;
            if (k < pair_count) {
                std::vector<DiffInlineSpan> dummy;
                compute_inline_spans(a[static_cast<size_t>(del_indices[k])], uni.text, dummy, uni.spans);
            }
            doc.uni_rows.push_back(std::move(uni));
        }

        hunk.sbs_row_count = static_cast<int32_t>(doc.sbs_rows.size()) - hunk.first_sbs_row;
        hunk.uni_row_count = static_cast<int32_t>(doc.uni_rows.size()) - hunk.first_uni_row;
        doc.hunks.push_back(hunk);
    }

    return doc;
}

std::string revert_diff_hunk(std::string_view old_utf8,
                             std::string_view new_utf8,
                             size_t hunk_index) {
    const DiffDocument doc = compute_text_diff(old_utf8, new_utf8);
    if (hunk_index >= doc.hunks.size()) return std::string(new_utf8);

    const auto old_split = split_diff_lines(old_utf8);
    const auto new_split = split_diff_lines(new_utf8);
    const DiffHunk& h = doc.hunks[hunk_index];

    std::vector<std::string_view> merged;
    merged.reserve(new_split.lines.size() + static_cast<size_t>(h.old_count));
    for (int32_t i = 0; i < h.new_start && i < static_cast<int32_t>(new_split.lines.size()); ++i) {
        merged.push_back(new_split.lines[static_cast<size_t>(i)]);
    }
    for (int32_t i = 0; i < h.old_count; ++i) {
        const int32_t oi = h.old_start + i;
        if (oi >= 0 && oi < static_cast<int32_t>(old_split.lines.size())) {
            merged.push_back(old_split.lines[static_cast<size_t>(oi)]);
        }
    }
    for (int32_t i = h.new_start + h.new_count; i < static_cast<int32_t>(new_split.lines.size()); ++i) {
        merged.push_back(new_split.lines[static_cast<size_t>(i)]);
    }

    std::string out;
    if (new_split.has_utf8_bom) out.append("\xEF\xBB\xBF", 3);
    for (size_t i = 0; i < merged.size(); ++i) {
        out.append(merged[i]);
        if (i + 1 < merged.size() || new_split.trailing_eol) {
            out.append(new_split.eol);
        }
    }
    return out;
}

} // namespace easycore_ide::core
