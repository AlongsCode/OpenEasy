#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::core {

enum class DiffLineKind : uint8_t {
    Context = 0, // 未修改上下文行
    Added,       // 仅右侧新增
    Removed,     // 仅左侧删除
    Modified,    // 并排配对修改行（带行内差异高亮区间）
    Empty,       // 并排视图中的空占位行
};

struct DiffInlineSpan {
    uint32_t byte_start = 0;
    uint32_t byte_len = 0;
};

struct DiffSideBySideRow {
    int32_t                     left_line = 0;  // 1-based，0 表示占位空行
    int32_t                     right_line = 0; // 1-based，0 表示占位空行
    DiffLineKind                left_kind = DiffLineKind::Context;
    DiffLineKind                right_kind = DiffLineKind::Context;
    std::string                 left_text;
    std::string                 right_text;
    std::vector<DiffInlineSpan> left_spans;     // 仅 Modified 时记录行内变更字节区间
    std::vector<DiffInlineSpan> right_spans;
    int32_t                     hunk_index = -1; // -1 表示上下文行
};

struct DiffUnifiedRow {
    int32_t                     old_line = 0; // 1-based，Added 行为 0
    int32_t                     new_line = 0; // 1-based，Removed 行为 0
    DiffLineKind                kind = DiffLineKind::Context;
    std::string                 text;
    std::vector<DiffInlineSpan> spans;
    int32_t                     hunk_index = -1;
};

struct DiffHunk {
    int32_t old_start = 0;     // 0-based 行下标
    int32_t old_count = 0;
    int32_t new_start = 0;     // 0-based 行下标
    int32_t new_count = 0;
    int32_t first_sbs_row = 0; // 在 sbs_rows 中的起始行号
    int32_t sbs_row_count = 0;
    int32_t first_uni_row = 0; // 在 uni_rows 中的起始行号
    int32_t uni_row_count = 0;
};

struct DiffDocument {
    std::vector<DiffHunk>          hunks;
    std::vector<DiffSideBySideRow> sbs_rows;
    std::vector<DiffUnifiedRow>    uni_rows;
    int32_t                        added_lines = 0;
    int32_t                        removed_lines = 0;
    bool                           identical = true;
};

// 对两份 UTF-8 文本执行 Myers O(ND) 行级差分，生成并排与行内两套视图及行内差异高亮区间。
DiffDocument compute_text_diff(std::string_view old_utf8, std::string_view new_utf8);

// 仅将 new_utf8 中第 hunk_index 处差异块回滚为 old_utf8 的对应内容，保留原有换行风格。
// 若 hunk_index 越界，返回原始 new_utf8。
std::string revert_diff_hunk(std::string_view old_utf8,
                             std::string_view new_utf8,
                             size_t hunk_index);

} // namespace easycore_ide::core
