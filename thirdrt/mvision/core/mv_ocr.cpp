#include "mv_ocr_internal.hpp"
#include <intrin.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace mv {
namespace {

inline int popcnt16(std::uint16_t v) noexcept {
    return static_cast<int>(__popcnt16(v));
}

void insert_ocr_hit(std::vector<OcrHit>& hits, const OcrHit& item, int min_row_gap) {
    if (hits.size() >= 2000) return;
    std::size_t pos = 0;
    while (pos < hits.size()) {
        const auto& cur = hits[pos];
        if ((item.x >= cur.x || item.y >= cur.y + min_row_gap + cur.h) &&
            (item.y + item.h + min_row_gap >= cur.y)) {
            ++pos;
        } else {
            break;
        }
    }
    hits.insert(hits.begin() + static_cast<std::ptrdiff_t>(pos), item);
}

inline int col_range_sum(const int* pref, int H, int x, int y0, int y1_excl) noexcept {
    if (y0 >= y1_excl) return 0;
    const int* col = pref + static_cast<std::size_t>(x) * H;
    int a = col[y1_excl - 1];
    int b = (y0 > 0) ? col[y0 - 1] : 0;
    return a - b;
}

void erase_rect(std::vector<std::uint8_t>& bin, std::vector<int>& pref,
                int W, int H, int x0, int x1_excl, int y0, int y1_excl) noexcept {
    x0 = std::max(0, x0);
    x1_excl = std::min(W, x1_excl);
    y0 = std::max(0, y0);
    y1_excl = std::min(H, y1_excl);
    if (x0 >= x1_excl || y0 >= y1_excl) return;
    for (int x = x0; x < x1_excl; ++x) {
        std::uint8_t* bcol = bin.data() + static_cast<std::size_t>(x) * H;
        int* pcol = pref.data() + static_cast<std::size_t>(x) * H;
        int base = (y0 > 0) ? pcol[y0 - 1] : 0;
        int removed = pcol[y1_excl - 1] - base;
        std::memset(bcol + y0, 0, static_cast<std::size_t>(y1_excl - y0));
        for (int y = y0; y < y1_excl; ++y) pcol[y] = base;
        if (removed != 0) {
            for (int y = y1_excl; y < H; ++y) pcol[y] -= removed;
        }
    }
}

bool check_exact_margins(const std::vector<std::uint8_t>& /*bin*/, const std::vector<int>& pref,
                         int W, int H, int x, int y, const DictGlyph& g,
                         int min_col_gap, int min_row_gap) noexcept {
    int left = x - g.left_extra;
    int right = x + g.cols + g.right_extra;
    int bot = y + g.total_h;
    int ty0 = std::max(0, y - min_row_gap);
    if (ty0 < y) {
        for (int cx = left; cx < right; ++cx) {
            if (col_range_sum(pref.data(), H, cx, ty0, y) > 0) return false;
        }
    }
    int by1 = std::min(H, bot + min_row_gap);
    if (bot < by1) {
        for (int cx = left; cx < right; ++cx) {
            if (col_range_sum(pref.data(), H, cx, bot, by1) > 0) return false;
        }
    }
    int lx0 = std::max(0, left - min_col_gap);
    for (int cx = lx0; cx < left; ++cx) {
        if (col_range_sum(pref.data(), H, cx, ty0, by1) > 0) return false;
    }
    int rx1 = std::min(W, right + min_col_gap);
    for (int cx = right; cx < rx1; ++cx) {
        if (col_range_sum(pref.data(), H, cx, ty0, by1) > 0) return false;
    }
    return true;
}

std::string_view extract_line_sep(std::string_view color) {
    auto comma = color.find(',');
    return (comma == std::string_view::npos) ? std::string_view{} : color.substr(comma + 1);
}

std::string find_str_common(const std::vector<OcrHit>& hits, int ox, int oy,
                            std::string_view target_str, std::string_view sep, bool with_name) {
    std::vector<std::string> targets;
    std::size_t pos = 0;
    while (pos <= target_str.size()) {
        std::size_t bar = target_str.find('|', pos);
        std::string_view tok = (bar == std::string_view::npos) ? target_str.substr(pos) : target_str.substr(pos, bar - pos);
        if (!tok.empty()) targets.emplace_back(tok);
        if (bar == std::string_view::npos) break;
        pos = bar + 1;
    }
    if (targets.empty() || hits.empty()) return {};

    std::string acc;
    std::string result;
    for (int i = static_cast<int>(hits.size()) - 1; i >= 0; --i) {
        acc = hits[i].word + acc;
        for (int ti = static_cast<int>(targets.size()) - 1; ti >= 0; --ti) {
            if (acc.size() >= targets[ti].size() &&
                acc.compare(0, targets[ti].size(), targets[ti]) == 0) {
                std::string entry = (with_name ? targets[ti] : std::to_string(ti)) +
                                    "," + std::to_string(ox + hits[i].x) +
                                    "," + std::to_string(oy + hits[i].y);
                if (result.empty()) result = std::move(entry);
                else result = entry + "|" + result;
            }
        }
        if (!sep.empty() && i > 0 && hits[i].y >= hits[i - 1].y + hits[i - 1].h) {
            acc = std::string(sep) + acc;
        }
    }
    return result;
}

} // namespace

// ---- Core OCR Engine ----
bool MachineVision::OcrCore(int dict_idx, int x1, int y1, int x2, int y2, std::string_view color, double sim,
                            std::vector<OcrHit>& hits, int& ox, int& oy, const ImageBGRA* override_img) {
    hits.clear();
    if (sim < 0.1 || sim > 1.0) return false;
    const DictBank* bank = GetDictBank(dict_idx);
    if (!bank || bank->glyphs.empty()) return false;

    ImageBGRA captured;
    const ImageBGRA* img = override_img;
    if (!img) {
        if (!CaptureRegion(x1, y1, x2, y2, captured, ox, oy)) return false;
        img = &captured;
    } else {
        ox = x1; oy = y1;
    }

    std::vector<std::uint8_t> bin;
    if (!ocr_detail::binarize_ocr(*img, color, bin)) return false;

    const int W = img->width, H = img->height;
    std::vector<int> pref(static_cast<std::size_t>(W) * H, 0);
    for (int x = 0; x < W; ++x) {
        const std::uint8_t* bcol = bin.data() + static_cast<std::size_t>(x) * H;
        int* pcol = pref.data() + static_cast<std::size_t>(x) * H;
        int s = 0;
        for (int y = 0; y < H; ++y) { s += bcol[y]; pcol[y] = s; }
    }

    const int sim_pct = static_cast<int>(100.0 * sim);
    const int r11 = static_cast<int>(sim * 11.0 + 0.5);
    const int fuzz = (r11 == 11) ? 0 : std::min(3, 11 - r11);

    auto try_glyph = [&](const DictGlyph& g, int x, int y, bool fuzzy) -> bool {
        if (x + g.cols + g.right_extra > W) return false;
        if (x - g.left_extra < 0) return false;
        if (y + g.total_h > H || y + g.trimmed_h > H) return false;
        if (exact_ocr_ != 0 && !check_exact_margins(bin, pref, W, H, x, y, g, min_col_gap_, min_row_gap_))
            return false;

        const int th = g.trimmed_h;
        const std::uint16_t hmask = static_cast<std::uint16_t>((1u << th) - 1u);

        if (!fuzzy) {
            for (int c = 0; c < g.cols; ++c) {
                const std::uint8_t* bcol = bin.data() + static_cast<std::size_t>(x + c) * H + y;
                const std::uint8_t* gcol = g.bits.data() + static_cast<std::size_t>(c) * th;
                if (std::memcmp(bcol, gcol, th) != 0) return false;
            }
            if (g.total_fg != 0) {
                int x_beg = x - g.left_extra;
                int x_end = std::min(W, x + g.cols + g.right_extra);
                int y_end = std::min(H, y + g.total_h);
                int sum = 0;
                for (int cx = x_beg; cx < x_end; ++cx) sum += col_range_sum(pref.data(), H, cx, y, y_end);
                if (sum != static_cast<int>(g.total_fg)) return false;
            }
            return true;
        } else {
            int fg_hit = 0, bg_hit = 0;
            for (int c = 0; c < g.cols; ++c) {
                const std::uint8_t* bcol = bin.data() + static_cast<std::size_t>(x + c) * H + y;
                std::uint16_t imask = 0;
                for (int r = 0; r < th; ++r) {
                    if (bcol[r]) imask |= static_cast<std::uint16_t>(1u << r);
                }
                std::uint16_t gmask = g.col_masks[c];
                fg_hit += popcnt16(static_cast<std::uint16_t>(imask & gmask));
                bg_hit += popcnt16(static_cast<std::uint16_t>((~imask & ~gmask) & hmask));
            }
            int fg_need = sim_pct * static_cast<int>(g.slice_fg);
            int bg_need = sim_pct * (static_cast<int>(g.cols) * th - static_cast<int>(g.slice_fg));
            return (100 * fg_hit >= fg_need) && (100 * bg_hit >= bg_need);
        }
    };

    auto match_at = [&](int pass, int x, int y) -> int {
        int win_h = std::min(11, H - y);
        if (win_h <= 0) return 1;
        int c0 = col_range_sum(pref.data(), H, x, y, y + win_h);
        if (c0 <= 0 || c0 > 11) return 1;
        int c1 = (x + 1 < W) ? col_range_sum(pref.data(), H, x + 1, y, y + win_h) : 0;
        int c2 = (x + 2 < W) ? col_range_sum(pref.data(), H, x + 2, y, y + win_h) : 0;

        auto accept = [&](const DictGlyph& g) -> int {
            OcrHit h;
            h.x = x; h.y = y;
            h.w = g.cols + g.right_extra;
            h.h = g.total_h;
            h.word = g.word;
            insert_ocr_hit(hits, h, min_row_gap_);
            erase_rect(bin, pref, W, H,
                       x - g.left_extra,
                       x + g.cols + g.right_extra + min_col_gap_,
                       y,
                       y + g.total_h + min_row_gap_);
            return g.cols + g.right_extra + min_col_gap_;
        };

        if (pass == 2) {
            if (x + 2 >= W) return 1;
            if (fuzz == 0) {
                int b = (c0 * 12 + c1) * 12 + c2;
                for (int gi : bank->idx3[b]) {
                    const auto& g = bank->glyphs[gi];
                    if (try_glyph(g, x, y, false)) return accept(g);
                }
            } else {
                auto build_vals = [&](int base, int out[8]) -> int {
                    int n = 0;
                    out[n++] = base;
                    for (int d = 1; d <= fuzz; ++d) {
                        if (base - d >= 0) out[n++] = base - d;
                        if (base + d <= win_h) out[n++] = base + d;
                    }
                    return n;
                };
                int v0[8], v1[8], v2[8];
                int n0 = build_vals(c0, v0), n1 = build_vals(c1, v1), n2 = build_vals(c2, v2);
                for (int i0 = 0; i0 < n0; ++i0) {
                    if (v0[i0] < 1 || v0[i0] > 11) continue;
                    for (int i1 = 0; i1 < n1; ++i1) {
                        if (v1[i1] < 0 || v1[i1] > 11) continue;
                        int base_b = (v0[i0] * 12 + v1[i1]) * 12;
                        for (int i2 = 0; i2 < n2; ++i2) {
                            if (v2[i2] < 0 || v2[i2] > 11) continue;
                            for (int gi : bank->idx3[base_b + v2[i2]]) {
                                const auto& g = bank->glyphs[gi];
                                if (try_glyph(g, x, y, true)) return accept(g);
                            }
                        }
                    }
                }
            }
        } else if (pass == 1) {
            if (x + 1 >= W) return 1;
            int b = c0 * 12 + c1;
            for (int gi : bank->idx2[b]) {
                const auto& g = bank->glyphs[gi];
                if (try_glyph(g, x, y, fuzz > 0)) return accept(g);
            }
        } else {
            for (int gi : bank->idx1[c0]) {
                const auto& g = bank->glyphs[gi];
                if (try_glyph(g, x, y, fuzz > 0)) return accept(g);
            }
        }
        return 1;
    };

    if (bank->has3) {
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ) x += match_at(2, x, y);
    }
    if (bank->has2) {
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ) x += match_at(1, x, y);
    }
    if (bank->has1) {
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ) x += match_at(0, x, y);
    }
    return true;
}

// ---- Public OCR & FindStr APIs ----
std::string MachineVision::Ocr(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                               std::string_view color, double sim) {
    std::vector<OcrHit> hits; int ox = 0, oy = 0;
    if (!OcrCore(now_dict_, x1, y1, x2, y2, color, sim, hits, ox, oy)) return {};
    std::string_view sep = extract_line_sep(color);
    std::string out;
    for (std::size_t i = 0; i < hits.size(); ++i) {
        if (!sep.empty() && i > 0 && hits[i].y >= hits[i - 1].y + hits[i - 1].h) out += sep;
        out += hits[i].word;
    }
    return out;
}

std::string MachineVision::OcrEx(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                 std::string_view color, double sim) {
    std::vector<OcrHit> hits; int ox = 0, oy = 0;
    if (!OcrCore(now_dict_, x1, y1, x2, y2, color, sim, hits, ox, oy)) return {};
    std::string out;
    for (std::size_t i = 0; i < hits.size(); ++i) {
        if (i > 0) out.push_back('|');
        out += hits[i].word + "$" + std::to_string(ox + hits[i].x) + "$" + std::to_string(oy + hits[i].y);
    }
    return out;
}

std::string MachineVision::OcrExOne(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                    std::string_view color, double sim) {
    std::vector<OcrHit> hits; int ox = 0, oy = 0;
    if (!OcrCore(now_dict_, x1, y1, x2, y2, color, sim, hits, ox, oy)) return {};
    if (hits.empty()) return {};
    std::string_view sep = extract_line_sep(color);
    std::string text, coords;
    for (std::size_t i = 0; i < hits.size(); ++i) {
        if (!sep.empty() && i > 0 && hits[i].y >= hits[i - 1].y + hits[i - 1].h) text += sep;
        text += hits[i].word;
        coords += "|" + std::to_string(ox + hits[i].x) + "," + std::to_string(oy + hits[i].y);
    }
    return text + coords;
}

std::string MachineVision::OcrInFile(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                     std::string_view pic_name, std::string_view color, double sim) {
    ImageBGRA full;
    if (!LoadPictureCached(pic_name, false, full) || full.empty()) return {};
    int rx1 = std::max(0, x1), ry1 = std::max(0, y1);
    int rx2 = std::min(full.width, x2), ry2 = std::min(full.height, y2);
    if (rx1 >= rx2 || ry1 >= ry2) return {};
    ImageBGRA sub;
    sub.width = rx2 - rx1; sub.height = ry2 - ry1; sub.stride = sub.width * 4;
    sub.data.resize(static_cast<std::size_t>(sub.stride) * sub.height);
    for (int y = 0; y < sub.height; ++y) {
        std::memcpy(sub.data.data() + static_cast<std::size_t>(y) * sub.stride,
                    full.data.data() + static_cast<std::size_t>(ry1 + y) * full.stride + static_cast<std::size_t>(rx1) * 4,
                    static_cast<std::size_t>(sub.width) * 4);
    }
    std::vector<OcrHit> hits; int ox = rx1, oy = ry1;
    if (!OcrCore(now_dict_, rx1, ry1, rx2, ry2, color, sim, hits, ox, oy, &sub)) return {};
    std::string out;
    for (const auto& h : hits) out += h.word;
    return out;
}

std::string MachineVision::FindStrEx(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                     std::string_view str, std::string_view color, double sim) {
    std::vector<OcrHit> hits; int ox = 0, oy = 0;
    if (!OcrCore(now_dict_, x1, y1, x2, y2, color, sim, hits, ox, oy)) return {};
    return find_str_common(hits, ox, oy, str, extract_line_sep(color), false);
}

std::string MachineVision::FindStrExS(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                      std::string_view str, std::string_view color, double sim) {
    std::vector<OcrHit> hits; int ox = 0, oy = 0;
    if (!OcrCore(now_dict_, x1, y1, x2, y2, color, sim, hits, ox, oy)) return {};
    return find_str_common(hits, ox, oy, str, extract_line_sep(color), true);
}

std::int32_t MachineVision::FindStr(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                    std::string_view str, std::string_view color, double sim,
                                    std::int32_t& x, std::int32_t& y) {
    x = -1; y = -1;
    std::string ex = FindStrEx(x1, y1, x2, y2, str, color, sim);
    if (ex.empty()) return -1;
    int idx = -1, rx = -1, ry = -1;
    if (std::sscanf(ex.c_str(), "%d,%d,%d", &idx, &rx, &ry) == 3) {
        x = rx; y = ry; return idx;
    }
    return -1;
}

std::string MachineVision::FindStrE(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                    std::string_view str, std::string_view color, double sim) {
    std::int32_t x = -1, y = -1;
    std::int32_t idx = FindStr(x1, y1, x2, y2, str, color, sim, x, y);
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%d|%d|%d", idx, x, y);
    return buf;
}

std::string MachineVision::FindStrS(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                    std::string_view str, std::string_view color, double sim,
                                    std::int32_t& x, std::int32_t& y) {
    x = -1; y = -1;
    std::string exs = FindStrExS(x1, y1, x2, y2, str, color, sim);
    if (exs.empty()) return {};
    auto bar = exs.find('|');
    std::string_view first = (bar == std::string_view::npos) ? std::string_view(exs) : std::string_view(exs).substr(0, bar);
    auto c2 = first.rfind(',');
    if (c2 == std::string_view::npos) return {};
    auto c1 = first.rfind(',', c2 - 1);
    if (c1 == std::string_view::npos) return {};
    x = std::atoi(std::string(first.substr(c1 + 1, c2 - c1 - 1)).c_str());
    y = std::atoi(std::string(first.substr(c2 + 1)).c_str());
    return std::string(first.substr(0, c1));
}

std::int32_t MachineVision::FindStrFast(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                        std::string_view str, std::string_view color, double sim,
                                        std::int32_t& x, std::int32_t& y) {
    return FindStr(x1, y1, x2, y2, str, color, sim, x, y);
}
std::string MachineVision::FindStrFastE(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                        std::string_view str, std::string_view color, double sim) {
    return FindStrE(x1, y1, x2, y2, str, color, sim);
}
std::string MachineVision::FindStrFastEx(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                         std::string_view str, std::string_view color, double sim) {
    return FindStrEx(x1, y1, x2, y2, str, color, sim);
}
std::string MachineVision::FindStrFastS(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                        std::string_view str, std::string_view color, double sim,
                                        std::int32_t& x, std::int32_t& y) {
    return FindStrS(x1, y1, x2, y2, str, color, sim, x, y);
}
std::string MachineVision::FindStrFastExS(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                          std::string_view str, std::string_view color, double sim) {
    return FindStrExS(x1, y1, x2, y2, str, color, sim);
}

// 借用 100 号临时字库槽位实现系统字体找字
std::int32_t MachineVision::FindStrWithFontCore(int x1, int y1, int x2, int y2, std::string_view str,
                                                std::string_view color, double sim, std::string_view font_name,
                                                int font_size, int flag, std::string& out_ex, int& out_x, int& out_y) {
    out_x = -1; out_y = -1; out_ex.clear();
    if (str.empty()) return -1;
    std::string dict_entries = GetDictInfo(str, font_name, font_size, flag);
    if (dict_entries.empty()) return -1;

    DictBank* tmp = GetDictBank(100);
    if (!tmp) return -1;
    tmp->clear();
    std::size_t pos = 0;
    while (pos <= dict_entries.size()) {
        std::size_t bar = dict_entries.find('|', pos);
        std::string_view tok = (bar == std::string_view::npos) ? std::string_view(dict_entries).substr(pos)
                                                               : std::string_view(dict_entries).substr(pos, bar - pos);
        DictGlyph g;
        if (ocr_detail::parse_dict_line(tok, g, true)) tmp->glyphs.push_back(std::move(g));
        if (bar == std::string_view::npos) break;
        pos = bar + 1;
    }
    if (tmp->glyphs.empty()) return -1;
    tmp->rebuild_index();

    std::vector<OcrHit> hits; int ox = 0, oy = 0;
    if (!OcrCore(100, x1, y1, x2, y2, color, sim, hits, ox, oy)) return -1;
    out_ex = find_str_common(hits, ox, oy, str, extract_line_sep(color), false);
    if (out_ex.empty()) return -1;
    int idx = -1, rx = -1, ry = -1;
    if (std::sscanf(out_ex.c_str(), "%d,%d,%d", &idx, &rx, &ry) == 3) {
        out_x = rx; out_y = ry; return idx;
    }
    return -1;
}

std::int32_t MachineVision::FindStrWithFont(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                            std::string_view str, std::string_view color, double sim,
                                            std::string_view font_name, std::int32_t font_size, std::int32_t flag,
                                            std::int32_t& x, std::int32_t& y) {
    std::string ex;
    int rx = -1, ry = -1;
    int idx = FindStrWithFontCore(x1, y1, x2, y2, str, color, sim, font_name, font_size, flag, ex, rx, ry);
    x = rx; y = ry;
    return idx;
}

std::string MachineVision::FindStrWithFontE(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                            std::string_view str, std::string_view color, double sim,
                                            std::string_view font_name, std::int32_t font_size, std::int32_t flag) {
    std::int32_t x = -1, y = -1;
    std::int32_t idx = FindStrWithFont(x1, y1, x2, y2, str, color, sim, font_name, font_size, flag, x, y);
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%d|%d|%d", idx, x, y);
    return buf;
}

std::string MachineVision::FindStrWithFontEx(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                             std::string_view str, std::string_view color, double sim,
                                             std::string_view font_name, std::int32_t font_size, std::int32_t flag) {
    std::string ex; int rx = -1, ry = -1;
    FindStrWithFontCore(x1, y1, x2, y2, str, color, sim, font_name, font_size, flag, ex, rx, ry);
    return ex;
}

// ---- GetWords / GetWordsNoDict / Word Result Parsers ----
std::string MachineVision::GetWords(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                    std::string_view color, double sim) {
    std::vector<OcrHit> hits; int ox = 0, oy = 0;
    if (!OcrCore(now_dict_, x1, y1, x2, y2, color, sim, hits, ox, oy)) return {};
    if (hits.empty()) return {};
    struct WordGroup { int x, y; std::string text; };
    std::vector<WordGroup> groups;
    for (std::size_t i = 0; i < hits.size(); ++i) {
        const auto& h = hits[i];
        if (!groups.empty()) {
            const auto& prev = hits[i - 1];
            bool same_line = std::abs(h.y - prev.y) <= word_line_height_;
            bool close_x = (h.x - (prev.x + prev.w)) <= word_gap_ && h.x >= prev.x;
            if (same_line && close_x) {
                groups.back().text += h.word;
                continue;
            }
        }
        groups.push_back({ox + h.x, oy + h.y, h.word});
    }
    std::string out;
    for (std::size_t i = 0; i < groups.size(); ++i) {
        if (i > 0) out.push_back('|');
        out += std::to_string(groups[i].x) + "," + std::to_string(groups[i].y) + "," + groups[i].text;
    }
    return out;
}

// 无字库连通域边界框文本提取
std::string MachineVision::GetWordsNoDict(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                          std::string_view color) {
    ImageBGRA img; int ox = 0, oy = 0;
    if (!CaptureRegion(x1, y1, x2, y2, img, ox, oy)) return {};
    std::vector<std::uint8_t> bin;
    if (!ocr_detail::binarize_ocr(img, color, bin)) return {};

    const int W = img.width, H = img.height;
    const int cg = std::max(1, col_gap_nodict_);
    const int rg = std::max(1, row_gap_nodict_);
    struct Box { int x, y, w, h; };
    std::vector<Box> boxes;

    auto get_px = [&](int x, int y) -> bool {
        if (x < 0 || x >= W || y < 0 || y >= H) return false;
        return bin[static_cast<std::size_t>(x) * H + y] != 0;
    };

    for (int x = 0; x < W; ++x) {
        for (int y = 0; y < H; ++y) {
            if (!get_px(x, y)) continue;
            // 按水平 cg / 垂直 rg 间距扩张边界框，直到外围无前景像素
            int bx0 = x, bx1 = x + 1, by0 = y, by1 = y + 1;
            bool grew = true;
            while (grew) {
                grew = false;
                for (int nx = bx1; nx < std::min(W, bx1 + cg); ++nx) {
                    bool hit = false;
                    for (int ny = std::max(0, by0 - rg); ny < std::min(H, by1 + rg); ++ny) {
                        if (get_px(nx, ny)) { hit = true; break; }
                    }
                    if (hit) { bx1 = nx + 1; grew = true; }
                }
                for (int ny = by0 - 1; ny >= std::max(0, by0 - rg); --ny) {
                    bool hit = false;
                    for (int nx = bx0; nx < bx1; ++nx) {
                        if (get_px(nx, ny)) { hit = true; break; }
                    }
                    if (hit) { by0 = ny; grew = true; }
                }
                for (int ny = by1; ny < std::min(H, by1 + rg); ++ny) {
                    bool hit = false;
                    for (int nx = bx0; nx < bx1; ++nx) {
                        if (get_px(nx, ny)) { hit = true; break; }
                    }
                    if (hit) { by1 = ny + 1; grew = true; }
                }
            }
            for (int cx = bx0; cx < bx1; ++cx) {
                for (int cy = by0; cy < by1; ++cy) bin[static_cast<std::size_t>(cx) * H + cy] = 0;
            }
            Box nb{bx0, by0, bx1 - bx0, by1 - by0};
            std::size_t ip = 0;
            while (ip < boxes.size()) {
                const auto& cur = boxes[ip];
                if ((nb.x >= cur.x || nb.y >= cur.y + rg + cur.h) && (nb.y + nb.h + rg >= cur.y)) ++ip;
                else break;
            }
            boxes.insert(boxes.begin() + static_cast<std::ptrdiff_t>(ip), nb);
            if (boxes.size() >= 1000) break;
        }
        if (boxes.size() >= 1000) break;
    }

    if (boxes.empty()) return {};
    // 按 word_gap_nodict_ / word_line_height_nodict_ 合并相邻字框为词组
    std::string xs, ys;
    for (std::size_t i = 0; i < boxes.size(); ++i) {
        if (i > 0) {
            const auto& prev = boxes[i - 1];
            const auto& cur = boxes[i];
            int prev_bot = prev.y + prev.h;
            if (cur.y >= prev_bot + rg) {
                if (cur.y <= prev_bot + rg + word_line_height_nodict_ &&
                    (x2 + cur.x - prev.x - prev.w - ox) <= word_gap_nodict_) {
                    continue;
                }
            } else if (cur.x <= word_gap_nodict_ + prev.x + prev.w) {
                continue;
            }
        }
        if (!xs.empty()) { xs.push_back(','); ys.push_back(','); }
        xs += std::to_string(ox + boxes[i].x);
        ys += std::to_string(oy + boxes[i].y);
    }
    return xs.empty() ? std::string{} : (xs + "|" + ys);
}

std::int32_t MachineVision::GetWordResultCount(std::string_view str) {
    if (str.empty()) return 0;
    int cnt = 1;
    for (char c : str) if (c == '|') ++cnt;
    return cnt;
}

std::int32_t MachineVision::GetWordResultPos(std::string_view str, std::int32_t index, std::int32_t& x, std::int32_t& y) {
    x = -1; y = -1;
    if (str.empty() || index < 0) return 0;
    int cur = 0;
    std::size_t pos = 0;
    while (pos <= str.size()) {
        std::size_t bar = str.find('|', pos);
        std::string_view tok = (bar == std::string_view::npos) ? str.substr(pos) : str.substr(pos, bar - pos);
        if (cur == index) {
            std::string s(tok);
            int rx = 0, ry = 0;
            if (std::sscanf(s.c_str(), "%d,%d,", &rx, &ry) == 2) { x = rx; y = ry; return 1; }
            return 0;
        }
        if (bar == std::string_view::npos) break;
        pos = bar + 1; ++cur;
    }
    return 0;
}

std::string MachineVision::GetWordResultStr(std::string_view str, std::int32_t index) {
    if (str.empty() || index < 0) return {};
    int cur = 0;
    std::size_t pos = 0;
    while (pos <= str.size()) {
        std::size_t bar = str.find('|', pos);
        std::string_view tok = (bar == std::string_view::npos) ? str.substr(pos) : str.substr(pos, bar - pos);
        if (cur == index) {
            auto c1 = tok.find(',');
            if (c1 == std::string_view::npos) return {};
            auto c2 = tok.find(',', c1 + 1);
            if (c2 == std::string_view::npos) return {};
            return std::string(tok.substr(c2 + 1));
        }
        if (bar == std::string_view::npos) break;
        pos = bar + 1; ++cur;
    }
    return {};
}

std::int32_t MachineVision::SetExactOcr(std::int32_t exact_ocr) { exact_ocr_ = exact_ocr ? 1 : 0; return 1; }
std::int32_t MachineVision::SetMinRowGap(std::int32_t row_gap) { min_row_gap_ = std::max(0, row_gap); return 1; }
std::int32_t MachineVision::SetMinColGap(std::int32_t col_gap) { min_col_gap_ = std::max(0, col_gap); return 1; }
std::int32_t MachineVision::SetWordLineHeight(std::int32_t line_height) { word_line_height_ = std::max(1, line_height); return 1; }
std::int32_t MachineVision::SetWordGap(std::int32_t word_gap) { word_gap_ = std::max(0, word_gap); return 1; }
std::int32_t MachineVision::SetRowGapNoDict(std::int32_t row_gap) { row_gap_nodict_ = std::max(0, row_gap); return 1; }
std::int32_t MachineVision::SetColGapNoDict(std::int32_t col_gap) { col_gap_nodict_ = std::max(0, col_gap); return 1; }
std::int32_t MachineVision::SetWordLineHeightNoDict(std::int32_t line_height) { word_line_height_nodict_ = std::max(1, line_height); return 1; }
std::int32_t MachineVision::SetWordGapNoDict(std::int32_t word_gap) { word_gap_nodict_ = std::max(0, word_gap); return 1; }
std::int32_t MachineVision::EnableShareDict(std::int32_t en) { share_dict_ = (en != 0); return 1; }

} // namespace mv
