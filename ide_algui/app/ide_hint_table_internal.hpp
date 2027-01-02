#pragma once

#include "ide_hint_table.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::hint_detail {

inline constexpr float kHintPadX = 0.0f;
inline constexpr float kHintCellPadX = 6.0f;
inline constexpr float kHintCellPadY = 4.0f;
inline constexpr float kHintSegGap = 0.0f;
inline constexpr float kHintScrollTrackW = 12.0f;
inline constexpr float kHintScrollHitW = 15.0f;
inline constexpr float kHintScrollPadY = 3.0f;

inline constexpr alg_color kLightTipBg{231, 239, 250, 255};
inline constexpr alg_color kLightTipOutline{105, 127, 155, 255};
inline constexpr alg_color kLightTipText{27, 42, 63, 255};
inline constexpr alg_color kLightTipSecondary{59, 78, 101, 255};

using HintLines = std::vector<std::string>;

struct HtParam {
    std::string name;
    std::string type;
    std::string note;
    bool opt = false;
};

struct HintScrollGeo {
    bool  visible = false;
    float max_scroll = 0.0f;
    float track_y = 0.0f;
    float track_h = 0.0f;
    float thumb_y = 0.0f;
    float thumb_h = 0.0f;
};

// ---- 文本与子句解析辅助 ----
std::string ht_trim(std::string_view sv);
bool ht_starts(const std::string& s, const char* p);
bool ht_ends(const std::string& s, const char* p);
std::string ht_quoted(const std::string& s, size_t from, size_t* out_end);
const char* ht_label_at(const std::string& s, size_t pos, size_t* out_colon_end);
size_t ht_find_next_label(const std::string& s, size_t from);
HintLines ht_split_lines(const std::string& text);
HintCell hc(std::string t, int span = 1, int32_t role = -1);
HintRow hhead(std::vector<HintCell> cells);
HintRow hrow(std::vector<HintCell> cells, int kind = 0);
bool ht_q(const std::string& s, const char* key, std::string* out);
bool ht_q_end(const std::string& s, const char* key, std::string* out, size_t* out_end);
std::string ht_strip_en(std::string t);
bool ht_parse_param_line(const std::string& L, HtParam* p);
std::string ht_after_type_clause(const std::string& s);
std::string ht_strip_type_clause(std::string s);

// ---- 固定格式提示文档解析 ----
bool ht_parse_command_doc(const HintLines& lines, HintTableDoc& doc);
bool ht_parse_constant_doc(const HintLines& lines, HintTableDoc& doc);
bool ht_parse_property_doc(const HintLines& lines, HintTableDoc& doc);
bool ht_parse_event_doc(const HintLines& lines, HintTableDoc& doc);
bool ht_parse_datatype_doc(const HintLines& lines, HintTableDoc& doc);
bool ht_parse_root_doc(const HintLines& lines, HintTableDoc& doc);

// ---- 表格排版、命中测试与浮层测量绘制 ----
HintScrollGeo ht_scroll_geo(const HintTableState& st, const alg_rect& b);
const HintCell* ht_cell_at(const HintTableState& st, int row_idx, int cell_idx);
void ht_paint(alg_canvas* cv, alg_widget self, HintTableState& st, IdeApp& app, const alg_rect& b);
bool ht_hit_cell(const HintTableState& st, const alg_rect& b, float lx, float ly,
                 int* out_row, int* out_cell);

bool qi_check(const std::string& h);
bool qi_note(const std::string& h);
alg_size measure_quick_info(IdeApp& app, alg_widget w, HintTableState& st, float maxw, float maxh);
void paint_quick_info(alg_canvas* cv, alg_widget w, const HintTableState& st, alg_rect b, bool light);

} // namespace easycore_ide::hint_detail
