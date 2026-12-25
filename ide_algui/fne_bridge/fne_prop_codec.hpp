#pragma once

#include <edk/abi.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace easycore_ide::fne_codec {

// 原版 e.exe 0x65D708 16 项鼠标指针表
struct PropertyCursorEntry {
    int32_t     id;
    const char* name;
};

inline constexpr std::array<PropertyCursorEntry, 16> kPropertyCursors = {{
    {0,     "默认型"},
    {32512, "标准箭头型"},
    {32515, "十字型"},
    {32513, "文本编辑型"},
    {32514, "沙漏型"},
    {32651, "箭头及问号型"},
    {32650, "箭头及沙漏型"},
    {32648, "禁止符型"},
    {32646, "四向箭头型"},
    {32643, "北<->东箭头型"},
    {32645, "北<->南箭头型"},
    {32642, "北<->西箭头型"},
    {32644, "西<->东箭头型"},
    {32516, "向上箭头型"},
    {32649, "手型"},
    {-1,    "自定义型"},
}};

inline std::vector<uint8_t> cursor_bytes_from_id(uint32_t cursor_id) {
    std::vector<uint8_t> out(4u, 0u);
    std::memcpy(out.data(), &cursor_id, 4u);
    return out;
}

inline bool find_cursor_id_by_name(std::string_view name, int32_t& out_id) noexcept {
    for (const auto& c : kPropertyCursors) {
        if (name == c.name) {
            out_id = c.id;
            return true;
        }
    }
    return false;
}

inline std::string cursor_display_from_bytes(const std::vector<uint8_t>& data) {
    if (data.empty()) return "默认型";
    if (data.size() == 4u) {
        uint32_t id = 0;
        std::memcpy(&id, data.data(), 4u);
        for (const auto& c : kPropertyCursors) {
            if (c.id >= 0 && static_cast<uint32_t>(c.id) == id) return c.name;
        }
        return "默认型";
    }
    char buf[64]{};
    std::snprintf(buf, sizeof(buf), "自定义型 (%u B)", static_cast<unsigned>(data.size()));
    return buf;
}

// ---- 2) 跨平台字体属性编解码（__FONT__|family|point10|weight|italic|underline|strikeout） ----
struct UnitFontSpec {
    std::string family;        // 空表示默认字体
    int32_t     point_size10 = 90; // 1/10 磅（90 = 9pt 小五）
    int32_t     weight = 400;      // 400=常规, 700=粗体
    bool        italic = false;
    bool        underline = false;
    bool        strikeout = false;

    bool is_default() const noexcept { return family.empty(); }
};

inline std::string encode_unit_font_spec(const UnitFontSpec& f) {
    if (f.family.empty()) return "__DEFAULT__";
    std::string safe_fam = f.family;
    for (char& ch : safe_fam) {
        if (ch == '|' || ch == '\r' || ch == '\n') ch = ' ';
    }
    char buf[256]{};
    std::snprintf(buf, sizeof(buf), "__FONT__|%s|%d|%d|%d|%d|%d",
                  safe_fam.c_str(),
                  static_cast<int>(std::clamp(f.point_size10, 40, 2000)),
                  static_cast<int>(std::clamp(f.weight, 100, 900)),
                  f.italic ? 1 : 0,
                  f.underline ? 1 : 0,
                  f.strikeout ? 1 : 0);
    return buf;
}

inline bool decode_unit_font_spec(std::string_view spec, UnitFontSpec& out) {
    out = UnitFontSpec{};
    if (spec.empty() || spec == "__DEFAULT__") {
        out.family.clear();
        return true;
    }
    static constexpr std::string_view kPrefix = "__FONT__|";
    if (!spec.starts_with(kPrefix)) return false;
    std::string_view rest = spec.substr(kPrefix.size());

    auto next_tok = [&](std::string_view& tok) -> bool {
        if (rest.empty()) return false;
        const size_t bar = rest.find('|');
        if (bar == std::string_view::npos) {
            tok = rest;
            rest = {};
        } else {
            tok = rest.substr(0, bar);
            rest.remove_prefix(bar + 1);
        }
        return true;
    };
    auto parse_i32 = [](std::string_view s, int32_t& v) -> bool {
        if (s.empty()) return false;
        int64_t acc = 0;
        bool neg = false;
        size_t i = 0;
        if (s[0] == '-') { neg = true; i = 1; }
        if (i >= s.size()) return false;
        for (; i < s.size(); ++i) {
            if (s[i] < '0' || s[i] > '9') return false;
            acc = acc * 10 + (s[i] - '0');
            if (acc > 1000000) return false;
        }
        v = static_cast<int32_t>(neg ? -acc : acc);
        return true;
    };

    std::string_view t_fam, t_pt, t_wt, t_it, t_ul, t_so;
    if (!next_tok(t_fam) || !next_tok(t_pt) || !next_tok(t_wt) ||
        !next_tok(t_it) || !next_tok(t_ul) || !next_tok(t_so)) {
        return false;
    }
    int32_t pt = 90, wt = 400, it = 0, ul = 0, so = 0;
    if (!parse_i32(t_pt, pt) || !parse_i32(t_wt, wt) ||
        !parse_i32(t_it, it) || !parse_i32(t_ul, ul) || !parse_i32(t_so, so)) {
        return false;
    }
    out.family = std::string(t_fam);
    out.point_size10 = std::clamp(pt, 40, 2000);
    out.weight = std::clamp(wt, 100, 900);
    out.italic = (it != 0);
    out.underline = (ul != 0);
    out.strikeout = (so != 0);
    return !out.family.empty();
}

inline std::string format_unit_font_display(const UnitFontSpec& f) {
    if (f.family.empty()) return "(默认字体)";
    std::string out = f.family + ", ";
    if (f.point_size10 % 10 == 0) {
        out += std::to_string(f.point_size10 / 10) + "pt";
    } else {
        char buf[32]{};
        std::snprintf(buf, sizeof(buf), "%.1fpt", static_cast<double>(f.point_size10) / 10.0);
        out += buf;
    }
    if (f.weight >= 600) out += ", 粗体";
    if (f.italic) out += ", 斜体";
    if (f.underline) out += ", 下划线";
    if (f.strikeout) out += ", 删除线";
    return out;
}

// ---- 3) 跨平台 OLE Automation DATE (double, 基准 1899-12-30) <-> UTF-8 文本 ----
namespace detail {

// Howard Hinnant civil-date <-> serial day (1970-01-01 = 0; 1899-12-30 = -25569)
inline constexpr int64_t kOleEpochUnixDays = -25569;

inline int64_t days_from_civil(int y, unsigned m, unsigned d) noexcept {
    y -= (m <= 2u) ? 1 : 0;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153u * (m + (m > 2u ? static_cast<unsigned>(-3) : 9u)) + 2u) / 5u + d - 1u;
    const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return static_cast<int64_t>(era) * 146097 + static_cast<int64_t>(doe) - 719468;
}

inline void civil_from_days(int64_t z, int& y, unsigned& m, unsigned& d) noexcept {
    z += 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    y = static_cast<int>(yoe) + static_cast<int>(era) * 400;
    const unsigned doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
    const unsigned mp = (5u * doy + 2u) / 153u;
    d = doy - (153u * mp + 2u) / 5u + 1u;
    m = mp + (mp < 10u ? 3u : static_cast<unsigned>(-9));
    y += (m <= 2u) ? 1 : 0;
}

inline unsigned days_in_month(int y, unsigned m) noexcept {
    static constexpr unsigned kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m < 1u || m > 12u) return 0u;
    if (m == 2u) {
        const bool leap = (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0));
        return leap ? 29u : 28u;
    }
    return kDays[m - 1u];
}

} // namespace detail

inline std::string format_ole_date_utf8(double ole) {
    if (!std::isfinite(ole) || std::fabs(ole) < 1e-9) return {};
    const int64_t whole_days = static_cast<int64_t>(std::trunc(ole));
    double frac = std::fabs(ole - static_cast<double>(whole_days));
    int64_t total_sec = static_cast<int64_t>(std::llround(frac * 86400.0));
    int64_t adj_days = whole_days;
    if (total_sec >= 86400) {
        total_sec -= 86400;
        adj_days += (whole_days >= 0 ? 1 : -1);
    }
    int y = 1899;
    unsigned m = 12, d = 30;
    detail::civil_from_days(detail::kOleEpochUnixDays + adj_days, y, m, d);
    const int hh = static_cast<int>(total_sec / 3600);
    const int mm = static_cast<int>((total_sec % 3600) / 60);
    const int ss = static_cast<int>(total_sec % 60);
    char buf[48]{};
    if (hh == 0 && mm == 0 && ss == 0) {
        std::snprintf(buf, sizeof(buf), "%04d-%02u-%02u", y, m, d);
    } else {
        std::snprintf(buf, sizeof(buf), "%04d-%02u-%02u %02d:%02d:%02d", y, m, d, hh, mm, ss);
    }
    return buf;
}

inline bool parse_ole_date_utf8(std::string_view input, double& out_ole) noexcept {
    while (!input.empty() && (input.front() == ' ' || input.front() == '\t')) input.remove_prefix(1);
    while (!input.empty() && (input.back() == ' ' || input.back() == '\t')) input.remove_suffix(1);
    if (input.empty() || input == "无" || input == "(无)" || input == "0") {
        out_ole = 0.0;
        return true;
    }
    // 依次提取 3..6 组十进制数字（兼容 2026-12-08 / 2026/12/8 / 2026年12月8日 10:30:00）
    int nums[6] = {0, 0, 0, 0, 0, 0};
    int count = 0;
    size_t i = 0;
    while (i < input.size() && count < 6) {
        if (input[i] >= '0' && input[i] <= '9') {
            int val = 0;
            int digits = 0;
            while (i < input.size() && input[i] >= '0' && input[i] <= '9') {
                if (digits < 6) val = val * 10 + (input[i] - '0');
                ++digits;
                ++i;
            }
            nums[count++] = val;
        } else {
            ++i;
        }
    }
    if (count < 3) return false;
    const int y = nums[0];
    const unsigned m = static_cast<unsigned>(nums[1]);
    const unsigned d = static_cast<unsigned>(nums[2]);
    const int hh = count >= 4 ? nums[3] : 0;
    const int mm = count >= 5 ? nums[4] : 0;
    const int ss = count >= 6 ? nums[5] : 0;
    if (y < 100 || y > 9999 || m < 1u || m > 12u) return false;
    if (d < 1u || d > detail::days_in_month(y, m)) return false;
    if (hh < 0 || hh > 23 || mm < 0 || mm > 59 || ss < 0 || ss > 59) return false;

    const int64_t ole_days = detail::days_from_civil(y, m, d) - detail::kOleEpochUnixDays;
    const double time_frac = static_cast<double>(hh * 3600 + mm * 60 + ss) / 86400.0;
    out_ole = (ole_days >= 0) ? (static_cast<double>(ole_days) + time_frac)
                              : (static_cast<double>(ole_days) - time_frac);
    return true;
}

// ---- 4) 图片 / 图标 / 光标 / 声音 / 图片组 二进制摘要展示 ----
inline std::string format_binary_prop_summary(const uint8_t* data, size_t size, edk::abi::PropertyKind kind) {
    if (!data || size == 0u) return "(无)";
    const char* fmt = nullptr;
    if (size >= 8u && data[0] == 0x89 && data[1] == 'P' && data[2] == 'N' && data[3] == 'G') fmt = "PNG";
    else if (size >= 3u && data[0] == 0xFF && data[1] == 0xD8 && data[2] == 0xFF) fmt = "JPEG";
    else if (size >= 2u && data[0] == 'B' && data[1] == 'M') fmt = "BMP";
    else if (size >= 6u && std::memcmp(data, "GIF8", 4) == 0) fmt = "GIF";
    else if (size >= 4u && data[0] == 0 && data[1] == 0 && data[2] == 1 && data[3] == 0) fmt = "ICO";
    else if (size >= 4u && data[0] == 0 && data[1] == 0 && data[2] == 2 && data[3] == 0) fmt = "CUR";
    else if (size >= 12u && std::memcmp(data, "RIFF", 4) == 0 && std::memcmp(data + 8, "WAVE", 4) == 0) fmt = "WAV";
    else if (size >= 12u && std::memcmp(data, "RIFF", 4) == 0 && std::memcmp(data + 8, "WEBP", 4) == 0) fmt = "WEBP";
    else if (size >= 12u && std::memcmp(data, "RIFF", 4) == 0 && std::memcmp(data + 8, "ACON", 4) == 0) fmt = "ANI";
    else if (size >= 4u && std::memcmp(data, "MThd", 4) == 0) fmt = "MIDI";
    else if (size >= 3u && std::memcmp(data, "ID3", 3) == 0) fmt = "MP3";
    else if (size >= 4u && std::memcmp(data, "OggS", 4) == 0) fmt = "OGG";

    if (!fmt) {
        switch (kind) {
            case edk::abi::PropertyKind::Pic:       fmt = "图片"; break;
            case edk::abi::PropertyKind::Icon:      fmt = "图标"; break;
            case edk::abi::PropertyKind::Cursor:    fmt = "光标"; break;
            case edk::abi::PropertyKind::Music:     fmt = "音乐"; break;
            case edk::abi::PropertyKind::ImageList: fmt = "图片组"; break;
            default:                                fmt = "数据"; break;
        }
    }
    char buf[64]{};
    if (size < 1024u) {
        std::snprintf(buf, sizeof(buf), "(%s %u B)", fmt, static_cast<unsigned>(size));
    } else if (size < 1024u * 1024u) {
        std::snprintf(buf, sizeof(buf), "(%s %.1f KB)", fmt, static_cast<double>(size) / 1024.0);
    } else {
        std::snprintf(buf, sizeof(buf), "(%s %.2f MB)", fmt, static_cast<double>(size) / (1024.0 * 1024.0));
    }
    return buf;
}

// ---- 5) 多选组件公共属性求交集（纯跨平台，支持同类型与跨类型组件批量编辑） ----
struct MultiPropInput {
    int32_t                  index = 0;
    edk::abi::PropertyKind   kind = edk::abi::PropertyKind::Text;
    std::string              name;
    std::string              value_utf8;
    uint32_t                 color_argb = 0xFF000000u;
    bool                     is_customize = false;
    bool                     is_readonly = false;
};

struct MultiPropIntersectionRow {
    size_t primary_prop_pos = 0; // 在第 0 个选中组件属性表中的下标
    bool   mixed = false;        // 多个选中组件当前值是否不一致
    std::vector<std::pair<size_t, int32_t>> targets; // (unit_index, prop_index)
    bool   any_editable = false; // 至少一个选中组件的该属性可编辑
};

inline std::vector<MultiPropIntersectionRow> intersect_multi_unit_properties(
    const std::vector<size_t>& unit_indices,
    const std::vector<std::vector<MultiPropInput>>& per_unit_props)
{
    std::vector<MultiPropIntersectionRow> out;
    if (unit_indices.size() < 2u || unit_indices.size() != per_unit_props.size()) return out;

    struct PropKey {
        std::string_view name;
        int16_t          kind;
        bool operator==(const PropKey& o) const noexcept {
            return kind == o.kind && name == o.name;
        }
    };
    struct PropKeyHash {
        size_t operator()(const PropKey& k) const noexcept {
            const size_t h1 = std::hash<std::string_view>{}(k.name);
            const size_t h2 = std::hash<int16_t>{}(k.kind);
            return h1 ^ (h2 + 0x9e3779b9u + (h1 << 6) + (h1 >> 2));
        }
    };

    const size_t unit_count = unit_indices.size();
    std::vector<std::unordered_map<PropKey, size_t, PropKeyHash>> unit_maps(unit_count - 1u);
    for (size_t u = 1u; u < unit_count; ++u) {
        const auto& props_u = per_unit_props[u];
        auto& mp = unit_maps[u - 1u];
        mp.reserve(props_u.size());
        for (size_t j = 0; j < props_u.size(); ++j) {
            const auto& pu = props_u[j];
            if (pu.is_customize) continue;
            mp.try_emplace(PropKey{pu.name, static_cast<int16_t>(pu.kind)}, j);
        }
    }

    const auto& first = per_unit_props.front();
    out.reserve(first.size());
    for (size_t i = 0; i < first.size(); ++i) {
        const auto& p0 = first[i];
        // 名称(index == -1) 必须唯一；自定义模态窗仅针对单 hunit，不在多选公共表里展示
        if (p0.index == -1 || p0.is_customize) continue;
        const PropKey key{p0.name, static_cast<int16_t>(p0.kind)};
        const bool is_color = (p0.kind == edk::abi::PropertyKind::Color ||
                               p0.kind == edk::abi::PropertyKind::ColorTrans ||
                               p0.kind == edk::abi::PropertyKind::ColorBack);
        MultiPropIntersectionRow row{};
        row.primary_prop_pos = i;
        row.mixed = false;
        row.any_editable = !p0.is_readonly;
        row.targets.reserve(unit_count);
        row.targets.emplace_back(unit_indices[0], p0.index);
        bool all_have = true;
        for (size_t u = 1u; u < unit_count; ++u) {
            const auto& mp = unit_maps[u - 1u];
            const auto it = mp.find(key);
            if (it == mp.end()) {
                all_have = false;
                break;
            }
            const auto& pu = per_unit_props[u][it->second];
            row.targets.emplace_back(unit_indices[u], pu.index);
            if (!pu.is_readonly) row.any_editable = true;
            if (!row.mixed) {
                if (is_color) {
                    if (pu.color_argb != p0.color_argb) row.mixed = true;
                } else if (pu.value_utf8 != p0.value_utf8) {
                    row.mixed = true;
                }
            }
        }
        if (all_have) {
            out.push_back(std::move(row));
        }
    }
    return out;
}

} // namespace easycore_ide::fne_codec
