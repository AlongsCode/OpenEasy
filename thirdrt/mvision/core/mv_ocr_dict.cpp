#include "mv_ocr_internal.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

namespace mv {
namespace {

std::mutex g_shared_dict_mutex;
std::vector<std::unique_ptr<DictBank>> g_shared_dicts(101);

inline int hex_val(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

std::string encode_fetch_word(const std::vector<std::uint8_t>& bin, int W, int H, std::string_view word) {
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

int load_dict_from_text(DictBank& bank, std::string_view text) {
    bank.clear();
    const bool file_is_utf8 = is_valid_utf8(text);
    std::size_t pos = 0;
    while (pos < text.size() && bank.glyphs.size() < 23000) {
        std::size_t nl = text.find('\n', pos);
        std::string_view line = (nl == std::string_view::npos) ? text.substr(pos) : text.substr(pos, nl - pos);
        DictGlyph g;
        if (ocr_detail::parse_dict_line(line, g, file_is_utf8)) bank.glyphs.push_back(std::move(g));
        if (nl == std::string_view::npos) break;
        pos = nl + 1;
    }
    if (bank.glyphs.empty()) return 0;
    bank.rebuild_index();
    return 1;
}

} // namespace

namespace ocr_detail {

bool parse_dict_line(std::string_view raw_line, DictGlyph& g, bool assume_utf8) {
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

bool binarize_ocr(const ImageBGRA& img, std::string_view color_in, std::vector<std::uint8_t>& bin) {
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

} // namespace ocr_detail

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
    if (!ocr_detail::parse_dict_line(dict_info, g, is_valid_utf8(dict_info))) return 0;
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

// GDI 逐字渲染，输出 '|' 分隔字库条目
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
    if (!ocr_detail::binarize_ocr(img, color, bin)) return {};
    return encode_fetch_word(bin, img.width, img.height, word);
}

} // namespace mv
