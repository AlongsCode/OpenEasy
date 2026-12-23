#include "mvision.hpp"
#include <intrin.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

namespace mv {

namespace {

static std::mutex g_shared_dict_mutex;
static std::vector<std::unique_ptr<DictBank>> g_shared_dicts(101);

static inline int hex_val(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static inline int popcnt16(std::uint16_t v) noexcept {
    return static_cast<int>(__popcnt16(v));
}

static bool parse_dict_line(std::string_view raw_line, DictGlyph& g, bool assume_utf8) {
    while (!raw_line.empty() && (raw_line.back() == '\r' || raw_line.back() == '\n'))
        raw_line.remove_suffix(1);
    if (raw_line.size() < 3 || raw_line[0] == '#') return false;

    std::size_t d1 = raw_line.find('$');
    if (d1 == std::string_view::npos || d1 == 0) return false;
    std::string_view hex_sv = raw_line.substr(0, d1);
    int cols = static_cast<int>((hex_sv.size() * 4) / 11);
    if (cols <= 0 || cols > 250) return false;

    std::string_view rest = raw_line.substr(d1 + 1);
    if (rest == "$") return false;

    std::size_t d2 = rest.find('$');
    std::string_view word_sv = (d2 == std::string_view::npos) ? rest : rest.substr(0, d2);
    if (word_sv.empty() || word_sv.size() > 32) return false;

    int left_extra = 0, right_extra = 0, total_fg = 0, total_h = 0;
    if (d2 != std::string_view::npos) {
        std::string_view after_w = rest.substr(d2 + 1);
        std::size_t d3 = after_w.find('$');
        if (d3 != std::string_view::npos) {
            std::string meta(after_w.substr(0, d3));
            std::sscanf(meta.c_str(), "%d.%d.%d", &left_extra, &right_extra, &total_fg);
            std::string hstr(after_w.substr(d3 + 1));
            total_h = std::atoi(hstr.c_str());
        } else {
            std::string hstr(after_w);
            total_h = std::atoi(hstr.c_str());
        }
    }

    std::vector<std::uint8_t> grid(static_cast<std::size_t>(cols) * 11, 0);
    std::size_t hex_idx = 0;
    int bit_in_nib = 0;
    std::uint16_t slice_fg = 0;
    for (int c = 0; c < cols; ++c) {
        for (int r = 0; r < 11; ++r) {
            if (bit_in_nib == 4) { ++hex_idx; bit_in_nib = 0; }
            int hv = (hex_idx < hex_sv.size()) ? hex_val(hex_sv[hex_idx]) : 0;
            if (hv < 0) hv = 0;
            if (((hv << bit_in_nib) & 8) != 0) {
                grid[static_cast<std::size_t>(c) * 11 + r] = 1;
                ++slice_fg;
            }
            ++bit_in_nib;
        }
    }

    int top = 0, bot = 0;
    bool found_top = false;
    for (int r = 0; r < 11 && !found_top; ++r) {
        for (int c = 0; c < cols; ++c) {
            if (grid[static_cast<std::size_t>(c) * 11 + r]) { top = r; found_top = true; break; }
        }
    }
    bool found_bot = false;
    for (int r = 10; r >= 0 && !found_bot; --r) {
        for (int c = 0; c < cols; ++c) {
            if (grid[static_cast<std::size_t>(c) * 11 + r]) { bot = r; found_bot = true; break; }
        }
    }
    int trimmed_h = found_top ? (bot - top + 1) : 1;
    if (total_h <= 0) total_h = trimmed_h;

    g = DictGlyph{};
    g.cols = static_cast<std::uint8_t>(cols);
    g.trimmed_h = static_cast<std::uint8_t>(trimmed_h);
    g.left_extra = static_cast<std::uint8_t>(std::clamp(left_extra, 0, 255));
    g.right_extra = static_cast<std::uint8_t>(std::clamp(right_extra, 0, 255));
    g.total_fg = static_cast<std::uint16_t>(std::clamp(total_fg, 0, 65535));
    g.slice_fg = slice_fg;
    g.total_h = static_cast<std::uint8_t>(std::clamp(total_h, 1, 255));
    g.word = assume_utf8 ? std::string(word_sv) : gbk_to_utf8(word_sv);
    g.raw_line = assume_utf8 ? std::string(raw_line) : gbk_to_utf8(raw_line);
    g.bits.resize(static_cast<std::size_t>(cols) * trimmed_h, 0);
    g.col_masks.assign(cols, 0);

    for (int c = 0; c < cols; ++c) {
        std::uint16_t mask = 0;
        std::uint8_t csum = 0;
        for (int r = 0; r < trimmed_h; ++r) {
            std::uint8_t v = grid[static_cast<std::size_t>(c) * 11 + (top + r)];
            g.bits[static_cast<std::size_t>(c) * trimmed_h + r] = v;
            if (v) { mask |= static_cast<std::uint16_t>(1u << r); ++csum; }
        }
        g.col_masks[c] = mask;
        if (c < 3) g.col_sum[c] = csum;
    }
    return true;
}

static bool binarize_ocr(const ImageBGRA& img, std::string_view color_in, std::vector<std::uint8_t>& bin) {
    if (img.empty()) return false;
    std::string_view spec = color_in;
    auto comma = spec.find(',');
    if (comma != std::string_view::npos) spec = spec.substr(0, comma);

    bool bg_mode = false;
    if (spec.size() >= 2 && (spec[0] == 'b' || spec[0] == 'B') && spec[1] == '@') {
        bg_mode = true;
        spec.remove_prefix(2);
    }

    enum class Mode { RGB, Gray, HSV };
    Mode mode = Mode::RGB;
    if (spec.find('.') != std::string_view::npos) mode = Mode::HSV;
    else if (spec.find('#') != std::string_view::npos) mode = Mode::Gray;

    struct Range { int lo0 = 0, hi0 = 0, lo1 = 0, hi1 = 0, lo2 = 0, hi2 = 0; };
    std::vector<Range> ranges;
    std::size_t pos = 0;
    while (pos <= spec.size() && ranges.size() < 10) {
        std::size_t bar = spec.find('|', pos);
        std::string_view tok = (bar == std::string_view::npos) ? spec.substr(pos) : spec.substr(pos, bar - pos);
        if (!tok.empty()) {
            char buf[64]{};
            std::size_t n = std::min(tok.size(), sizeof(buf) - 1);
            std::memcpy(buf, tok.data(), n);
            Range rg{};
            if (mode == Mode::HSV) {
                int h = 0, s = 0, v = 0, dh = 0, ds = 0, dv = 0;
                std::sscanf(buf, "%d.%d.%d-%d.%d.%d", &h, &s, &v, &dh, &ds, &dv);
                rg.lo0 = std::max(0, h - dh); rg.hi0 = std::min(360, h + dh);
                rg.lo1 = std::max(0, s - ds); rg.hi1 = std::min(100, s + ds);
                rg.lo2 = std::max(0, v - dv); rg.hi2 = std::min(100, v + dv);
            } else if (mode == Mode::Gray) {
                int g = 0, dg = 0;
                std::sscanf(buf, "#%d-%d", &g, &dg);
                rg.lo0 = std::max(0, g - dg); rg.hi0 = std::min(255, g + dg);
            } else {
                unsigned c = 0, d = 0;
                std::sscanf(buf, "%x-%x", &c, &d);
                int r = (c >> 16) & 0xFF, g = (c >> 8) & 0xFF, b = c & 0xFF;
                int dr = (d >> 16) & 0xFF, dg = (d >> 8) & 0xFF, db = d & 0xFF;
                rg.lo0 = std::max(0, r - dr); rg.hi0 = std::min(255, r + dr);
                rg.lo1 = std::max(0, g - dg); rg.hi1 = std::min(255, g + dg);
                rg.lo2 = std::max(0, b - db); rg.hi2 = std::min(255, b + db);
            }
            ranges.push_back(rg);
        }
        if (bar == std::string_view::npos) break;
        pos = bar + 1;
    }

    int W = img.width, H = img.height;
    bin.assign(static_cast<std::size_t>(W) * H, bg_mode ? 1 : 0);
    const std::uint8_t hit_val = bg_mode ? 0 : 1;

    for (int y = 0; y < H; ++y) {
        const std::uint32_t* row = img.row(y);
        for (int x = 0; x < W; ++x) {
            std::uint32_t px = row[x];
            int b = px & 0xFF;
            int g = (px >> 8) & 0xFF;
            int r = (px >> 16) & 0xFF;
            bool matched = false;
            if (mode == Mode::RGB) {
                for (const auto& rg : ranges) {
                    if (r >= rg.lo0 && r <= rg.hi0 &&
                        g >= rg.lo1 && g <= rg.hi1 &&
                        b >= rg.lo2 && b <= rg.hi2) {
                        matched = true; break;
                    }
                }
            } else if (mode == Mode::Gray) {
                int gr = rgb_to_gray_ocr(r, g, b);
                for (const auto& rg : ranges) {
                    if (gr >= rg.lo0 && gr <= rg.hi0) { matched = true; break; }
                }
            } else {
                int h = 0, s = 0, v = 0;
                rgb_to_hsv_mv(r, g, b, h, s, v);
                for (const auto& rg : ranges) {
                    if (h >= rg.lo0 && h <= rg.hi0 &&
                        s >= rg.lo1 && s <= rg.hi1 &&
                        v >= rg.lo2 && v <= rg.hi2) {
                        matched = true; break;
                    }
                }
            }
            if (matched) bin[static_cast<std::size_t>(x) * H + y] = hit_val;
        }
    }
    return true;
}

static void insert_ocr_hit(std::vector<OcrHit>& hits, const OcrHit& item, int min_row_gap) {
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

static inline int col_range_sum(const int* pref, int H, int x, int y0, int y1_excl) noexcept {
    if (y0 >= y1_excl) return 0;
    const int* col = pref + static_cast<std::size_t>(x) * H;
    int a = col[y1_excl - 1];
    int b = (y0 > 0) ? col[y0 - 1] : 0;
    return a - b;
}

static void erase_rect(std::vector<std::uint8_t>& bin, std::vector<int>& pref,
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

static bool check_exact_margins(const std::vector<std::uint8_t>& /*bin*/, const std::vector<int>& pref,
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

static std::string encode_fetch_word(const std::vector<std::uint8_t>& bin, int W, int H, std::string_view word) {
    int y_top = -1, y_bot = -1;
    for (int y = 0; y < H && y_top < 0; ++y) {
        for (int x = 0; x < W; ++x) if (bin[static_cast<std::size_t>(x) * H + y]) { y_top = y; break; }
    }
    if (y_top < 0) return {};
    for (int y = H - 1; y >= y_top && y_bot < 0; --y) {
        for (int x = 0; x < W; ++x) if (bin[static_cast<std::size_t>(x) * H + y]) { y_bot = y + 1; break; }
    }
    if (y_bot <= y_top) return {};

    int x_left_all = -1, x_right_all = -1;
    for (int x = 0; x < W && x_left_all < 0; ++x) {
        for (int y = y_top; y < y_bot; ++y) if (bin[static_cast<std::size_t>(x) * H + y]) { x_left_all = x; break; }
    }
    int max_x_cap = std::min(W, x_left_all + 250);
    for (int x = max_x_cap - 1; x >= x_left_all && x_right_all < 0; --x) {
        for (int y = y_top; y < y_bot; ++y) if (bin[static_cast<std::size_t>(x) * H + y]) { x_right_all = x + 1; break; }
    }

    int y_slice_end = std::min(y_bot, y_top + 11);
    int x_left_11 = -1, x_right_11 = -1;
    for (int x = 0; x < W && x_left_11 < 0; ++x) {
        for (int y = y_top; y < y_slice_end; ++y) if (bin[static_cast<std::size_t>(x) * H + y]) { x_left_11 = x; break; }
    }
    int max_x11_cap = std::min(W, x_left_11 + 250);
    for (int x = max_x11_cap - 1; x >= x_left_11 && x_right_11 < 0; --x) {
        for (int y = y_top; y < y_slice_end; ++y) if (bin[static_cast<std::size_t>(x) * H + y]) { x_right_11 = x + 1; break; }
    }
    if (x_left_11 < 0 || x_right_11 <= x_left_11) return {};
    if (x_right_11 - x_left_11 > 250) x_right_11 = x_left_11 + 250;

    int total_fg = 0;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) if (bin[static_cast<std::size_t>(x) * H + y]) ++total_fg;
    }

    std::string hex;
    int nib = 0, cnt = 0;
    for (int x = x_left_11; x < x_right_11; ++x) {
        for (int r = 0; r < 11; ++r) {
            int y = y_top + r;
            int bit = (y < y_bot && bin[static_cast<std::size_t>(x) * H + y]) ? 1 : 0;
            nib = (nib << 1) | bit;
            if (++cnt == 4) {
                hex.push_back(static_cast<char>(nib > 9 ? ('A' + nib - 10) : ('0' + nib)));
                nib = 0; cnt = 0;
            }
        }
    }
    if (cnt > 0) {
        nib <<= (4 - cnt);
        hex.push_back(static_cast<char>(nib > 9 ? ('A' + nib - 10) : ('0' + nib)));
    }

    int left_extra = x_left_11 - x_left_all;
    int right_extra = x_right_all - x_right_11;
    int total_h = y_bot - y_top;
    char tail[128];
    std::snprintf(tail, sizeof(tail), "$%d.%d.%d$%d", left_extra, right_extra, total_fg, total_h);
    return hex + "$" + std::string(word) + tail;
}

static std::string_view extract_line_sep(std::string_view color) {
    auto comma = color.find(',');
    return (comma == std::string_view::npos) ? std::string_view{} : color.substr(comma + 1);
}

static std::string find_str_common(const std::vector<OcrHit>& hits, int ox, int oy,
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

static int load_dict_from_text(DictBank& bank, std::string_view text) {
    bank.clear();
    const bool file_is_utf8 = is_valid_utf8(text);
    std::size_t pos = 0;
    while (pos < text.size() && bank.glyphs.size() < 23000) {
        std::size_t nl = text.find('\n', pos);
        std::string_view line = (nl == std::string_view::npos) ? text.substr(pos) : text.substr(pos, nl - pos);
        DictGlyph g;
        if (parse_dict_line(line, g, file_is_utf8)) bank.glyphs.push_back(std::move(g));
        if (nl == std::string_view::npos) break;
        pos = nl + 1;
    }
    if (bank.glyphs.empty()) return 0;
    bank.rebuild_index();
    return 1;
}

} // namespace

// ---- DictBank ----
void DictBank::clear() {
    glyphs.clear();
    has3 = has2 = has1 = false;
    idx3.clear();
    idx2.clear();
    idx1.clear();
}

void DictBank::rebuild_index() {
    has3 = has2 = has1 = false;
    idx3.assign(1728, {});
    idx2.assign(144, {});
    idx1.assign(12, {});

    auto area_of = [](const DictGlyph& g) noexcept -> int {
        int h = std::max<int>(g.trimmed_h, g.total_h);
        return static_cast<int>(g.cols) * h;
    };

    for (int i = 0; i < static_cast<int>(glyphs.size()); ++i) {
        const auto& g = glyphs[i];
        if (g.col_sum[0] < 1 || g.col_sum[0] > 11) continue;
        if (g.cols >= 3) {
            if (g.col_sum[1] <= 11 && g.col_sum[2] <= 11) {
                has3 = true;
                int b = (static_cast<int>(g.col_sum[0]) * 12 + g.col_sum[1]) * 12 + g.col_sum[2];
                idx3[b].push_back(i);
            }
        } else if (g.cols == 2) {
            if (g.col_sum[1] <= 11) {
                has2 = true;
                int b = static_cast<int>(g.col_sum[0]) * 12 + g.col_sum[1];
                idx2[b].push_back(i);
            }
        } else if (g.cols == 1) {
            has1 = true;
            idx1[g.col_sum[0]].push_back(i);
        }
    }

    auto sort_buckets = [&](std::vector<std::vector<int>>& table) {
        for (auto& vec : table) {
            if (vec.size() > 1) {
                std::stable_sort(vec.begin(), vec.end(), [&](int a, int b) {
                    return area_of(glyphs[a]) > area_of(glyphs[b]);
                });
            }
        }
    };
    sort_buckets(idx3);
    sort_buckets(idx2);
    sort_buckets(idx1);
}

DictBank* MachineVision::GetDictBank(int index) {
    if (index < 0 || index >= kMaxDicts) return nullptr;
    if (share_dict_ && index < 100) {
        std::lock_guard<std::mutex> lk(g_shared_dict_mutex);
        if (!g_shared_dicts[index]) g_shared_dicts[index] = std::make_unique<DictBank>();
        return g_shared_dicts[index].get();
    }
    if (!dicts_[index]) dicts_[index] = std::make_unique<DictBank>();
    return dicts_[index].get();
}

const DictBank* MachineVision::GetDictBank(int index) const {
    if (index < 0 || index >= kMaxDicts) return nullptr;
    if (share_dict_ && index < 100) {
        std::lock_guard<std::mutex> lk(g_shared_dict_mutex);
        return g_shared_dicts[index].get();
    }
    return dicts_[index].get();
}

// ---- Dict Management ----
std::int32_t MachineVision::SetDict(std::int32_t index, std::string_view dict_name) {
    DictBank* bank = GetDictBank(index);
    if (!bank) return 0;
    std::wstring wpath = ResolvePath(dict_name);
    HANDLE hf = CreateFileW(wpath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf == INVALID_HANDLE_VALUE) return 0;
    LARGE_INTEGER li{};
    if (!GetFileSizeEx(hf, &li) || li.QuadPart <= 0 || li.QuadPart > 64LL * 1024 * 1024) {
        CloseHandle(hf); return 0;
    }
    std::vector<std::uint8_t> raw(static_cast<std::size_t>(li.QuadPart));
    DWORD read = 0;
    BOOL ok = ::ReadFile(hf, raw.data(), static_cast<DWORD>(raw.size()), &read, nullptr);
    CloseHandle(hf);
    if (!ok || read != raw.size()) return 0;

    std::size_t off = 0, len = raw.size();
    if (is_encrypted_res(raw.data(), raw.size())) {
        if (!decrypt_res(raw, dict_pwd_, off, len)) return 0;
    }
    if (len >= 3 && raw[off] == 0xEF && raw[off + 1] == 0xBB && raw[off + 2] == 0xBF) {
        off += 3; len -= 3;
    }
    return load_dict_from_text(*bank, std::string_view(reinterpret_cast<const char*>(raw.data() + off), len));
}

std::int32_t MachineVision::SetDictMem(std::int32_t index, std::int32_t addr, std::int32_t size) {
    DictBank* bank = GetDictBank(index);
    if (!bank || addr == 0 || size <= 0) return 0;
    const std::uint8_t* ptr = ResolveBufferPtr(addr, static_cast<std::size_t>(size));
    if (!ptr) return 0;
    if (is_encrypted_res(ptr, static_cast<std::size_t>(size))) {
        std::vector<std::uint8_t> buf(ptr, ptr + size);
        std::size_t off = 0, len = 0;
        if (!decrypt_res(buf, dict_pwd_, off, len)) return 0;
        return load_dict_from_text(*bank, std::string_view(reinterpret_cast<const char*>(buf.data() + off), len));
    }
    return load_dict_from_text(*bank, std::string_view(reinterpret_cast<const char*>(ptr), static_cast<std::size_t>(size)));
}

std::int32_t MachineVision::SetDictPwd(std::string_view pwd) { dict_pwd_.assign(pwd); return 1; }
std::int32_t MachineVision::SetExportDict(std::int32_t index, std::string_view dict_name) { return SaveDict(index, dict_name); }
std::int32_t MachineVision::UseDict(std::int32_t index) { if (index < 0 || index >= 100) return 0; now_dict_ = index; return 1; }
std::int32_t MachineVision::GetNowDict() { return now_dict_; }

std::int32_t MachineVision::ClearDict(std::int32_t index) {
    DictBank* bank = GetDictBank(index);
    if (!bank) return 0;
    bank->clear();
    return 1;
}

std::int32_t MachineVision::AddDict(std::int32_t index, std::string_view dict_info) {
    DictBank* bank = GetDictBank(index);
    if (!bank || bank->glyphs.size() >= 23000) return 0;
    DictGlyph g;
    if (!parse_dict_line(dict_info, g, is_valid_utf8(dict_info))) return 0;
    bank->glyphs.push_back(std::move(g));
    bank->rebuild_index();
    return 1;
}

std::int32_t MachineVision::SaveDict(std::int32_t index, std::string_view file) {
    const DictBank* bank = GetDictBank(index);
    if (!bank) return 0;
    std::wstring wpath = ResolvePath(file);
    HANDLE hf = CreateFileW(wpath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf == INVALID_HANDLE_VALUE) return 0;
    for (const auto& g : bank->glyphs) {
        std::string line = is_valid_utf8(g.raw_line) ? utf8_to_gbk(g.raw_line) : g.raw_line;
        line += "\r\n";
        DWORD wr = 0;
        ::WriteFile(hf, line.data(), static_cast<DWORD>(line.size()), &wr, nullptr);
    }
    CloseHandle(hf);
    return 1;
}

std::int32_t MachineVision::GetDictCount(std::int32_t index) {
    const DictBank* bank = GetDictBank(index);
    return bank ? static_cast<std::int32_t>(bank->glyphs.size()) : 0;
}

std::string MachineVision::GetDict(std::int32_t index, std::int32_t font_index) {
    const DictBank* bank = GetDictBank(index);
    if (!bank || font_index < 0 || font_index >= static_cast<std::int32_t>(bank->glyphs.size())) return {};
    const auto& g = bank->glyphs[font_index];
    return is_valid_utf8(g.raw_line) ? g.raw_line : gbk_to_utf8(g.raw_line);
}

// 逆向自 sub_10049970：GDI 逐字渲染，输出 '|' 分隔字库条目
std::string MachineVision::GetDictInfo(std::string_view str, std::string_view font_name, std::int32_t font_size, std::int32_t flag) {
    if (str.empty() || font_size <= 0) return {};
    std::wstring wtext = str_to_wide(str);
    std::wstring wfont = str_to_wide(font_name);
    HDC desk_dc = GetWindowDC(GetDesktopWindow());
    int dpi_y = desk_dc ? GetDeviceCaps(desk_dc, LOGPIXELSY) : 96;
    if (desk_dc) ReleaseDC(GetDesktopWindow(), desk_dc);

    LOGFONTW lf{};
    lf.lfHeight = -MulDiv(font_size, dpi_y, 72);
    lf.lfWeight = (flag & 1) ? FW_BOLD : FW_NORMAL;
    lf.lfItalic = (flag & 2) ? TRUE : FALSE;
    lf.lfUnderline = (flag & 4) ? TRUE : FALSE;
    lf.lfStrikeOut = (flag & 8) ? TRUE : FALSE;
    lf.lfQuality = NONANTIALIASED_QUALITY;
    lf.lfCharSet = DEFAULT_CHARSET;
    wcsncpy_s(lf.lfFaceName, wfont.c_str(), LF_FACESIZE - 1);
    HFONT hf = CreateFontIndirectW(&lf);
    if (!hf) return {};

    int box = std::clamp<int>(static_cast<int>(std::abs(lf.lfHeight)) * 2 + 8, 16, 128);
    HDC hdc = CreateCompatibleDC(nullptr);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = box;
    bmi.bmiHeader.biHeight = -box;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP hbmp = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ oldb = SelectObject(hdc, hbmp);
    HGDIOBJ oldf = SelectObject(hdc, hf);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(255, 255, 255));

    std::string result;
    std::vector<std::uint8_t> bin(static_cast<std::size_t>(box) * box, 0);
    const auto* px = static_cast<const std::uint32_t*>(bits);

    for (wchar_t ch : wtext) {
        if (ch == L'$' || ch == L'|') continue;
        RECT rc{0, 0, box, box};
        FillRect(hdc, &rc, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        TextOutW(hdc, 0, 0, &ch, 1);

        std::fill(bin.begin(), bin.end(), 0);
        for (int y = 0; y < box; ++y) {
            for (int x = 0; x < box; ++x) {
                if ((px[y * box + x] & 0xFFFFFF) != 0) bin[static_cast<std::size_t>(x) * box + y] = 1;
            }
        }
        std::wstring single(1, ch);
        std::string entry = encode_fetch_word(bin, box, box, wide_to_utf8(single));
        if (!entry.empty()) {
            if (!result.empty()) result.push_back('|');
            result += entry;
        }
    }

    SelectObject(hdc, oldf);
    SelectObject(hdc, oldb);
    DeleteObject(hbmp);
    DeleteObject(hf);
    DeleteDC(hdc);
    return result;
}

std::string MachineVision::FetchWord(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                     std::string_view color, std::string_view word) {
    if (word.empty() || word == "0" || word.size() > 24 ||
        word.find('$') != std::string_view::npos || word.find('|') != std::string_view::npos) {
        return {};
    }
    ImageBGRA img; int ox = 0, oy = 0;
    if (!CaptureRegion(x1, y1, x2, y2, img, ox, oy)) return {};
    std::vector<std::uint8_t> bin;
    if (!binarize_ocr(img, color, bin)) return {};
    return encode_fetch_word(bin, img.width, img.height, word);
}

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
    if (!binarize_ocr(*img, color, bin)) return false;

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

// 逆向自 sub_1004D160：借用 100 号临时字库槽位实现系统字体找字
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
        if (parse_dict_line(tok, g, true)) tmp->glyphs.push_back(std::move(g));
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

// 逆向自 sub_10047950 + sub_1004B5C0：无字库连通域边界框文本提取
std::string MachineVision::GetWordsNoDict(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                          std::string_view color) {
    ImageBGRA img; int ox = 0, oy = 0;
    if (!CaptureRegion(x1, y1, x2, y2, img, ox, oy)) return {};
    std::vector<std::uint8_t> bin;
    if (!binarize_ocr(img, color, bin)) return {};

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
