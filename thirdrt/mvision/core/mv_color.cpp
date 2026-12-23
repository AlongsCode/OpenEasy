#include "mvision.hpp"
#include <emmintrin.h>
#include <intrin.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace mv {

void rgb_to_hsv_mv(int r, int g, int b, int& out_h, int& out_s, int& out_v) noexcept {
    int mn = std::min({r, g, b});
    int mx = std::max({r, g, b});
    double h = 0.0;
    if (mn == mx) {
        h = 0.0;
    } else if (mx == r) {
        h = static_cast<double>(g - b) / static_cast<double>(mx - mn) * 60.0;
        if (g < b) h += 360.0;
    } else if (mx == g) {
        h = static_cast<double>(b - r) / static_cast<double>(mx - mn) * 60.0 + 120.0;
    } else {
        h = static_cast<double>(r - g) / static_cast<double>(mx - mn) * 60.0 + 240.0;
    }
    if (h >= 360.0) h = 0.0;
    double s = (mx != 0) ? (1.0 - static_cast<double>(mn) / static_cast<double>(mx)) * 100.0 : 0.0;
    double v = (static_cast<double>(mx) / 255.0) * 100.0;
    out_h = static_cast<int>(h + 0.5);
    out_s = static_cast<int>(s + 0.5);
    out_v = static_cast<int>(v + 0.5);
}

int rgb_to_gray_pic(int r, int g, int b) noexcept { return (85 * (r + g + b)) >> 8; }
int rgb_to_gray_ocr(int r, int g, int b) noexcept { return (r + g + b) / 3; }

namespace {

static bool parse_hex_pair(std::string_view token, unsigned& c_hex, unsigned& d_hex) {
    c_hex = 0; d_hex = 0;
    if (token.empty()) return false;
    char buf[64];
    std::size_t n = std::min(token.size(), sizeof(buf) - 1);
    std::memcpy(buf, token.data(), n);
    buf[n] = '\0';
    std::sscanf(buf, "%x-%x", &c_hex, &d_hex);
    return true;
}

static bool parse_color_list(std::string_view color, double sim, std::vector<ColorItem>& items, bool& invert, bool allow_at) {
    items.clear();
    invert = false;
    if (color.empty()) return false;
    if (color.find('.') != std::string_view::npos) return false;
    if (allow_at && color[0] == '@') {
        invert = true;
        color.remove_prefix(1);
    }
    int tol = static_cast<int>((1.0 - sim) * 255.0);
    std::size_t pos = 0;
    while (pos <= color.size()) {
        std::size_t bar = color.find('|', pos);
        std::string_view tok = (bar == std::string_view::npos) ? color.substr(pos) : color.substr(pos, bar - pos);
        unsigned c = 0, d = 0;
        parse_hex_pair(tok, c, d);
        ColorItem it{};
        it.r = static_cast<std::uint8_t>((c >> 16) & 0xFF);
        it.g = static_cast<std::uint8_t>((c >> 8) & 0xFF);
        it.b = static_cast<std::uint8_t>(c & 0xFF);
        it.dr = tol + static_cast<int>((d >> 16) & 0xFF);
        it.dg = tol + static_cast<int>((d >> 8) & 0xFF);
        it.db = tol + static_cast<int>(d & 0xFF);
        items.push_back(it);
        if (bar == std::string_view::npos) break;
        pos = bar + 1;
    }
    return !items.empty();
}

static inline bool match_single(std::uint32_t px, const ColorItem& it) noexcept {
    int b = static_cast<int>(px & 0xFF);
    int g = static_cast<int>((px >> 8) & 0xFF);
    int r = static_cast<int>((px >> 16) & 0xFF);
    return std::abs(r - static_cast<int>(it.r)) <= it.dr &&
           std::abs(g - static_cast<int>(it.g)) <= it.dg &&
           std::abs(b - static_cast<int>(it.b)) <= it.db;
}

static inline bool match_color_list(std::uint32_t px, const std::vector<ColorItem>& items, bool invert) noexcept {
    const bool want = !invert;
    for (const auto& it : items) {
        if (match_single(px, it) == want) return true;
    }
    return false;
}

static inline int match4_sse2(const std::uint32_t* ptr, __m128i target_v, __m128i tol_v, __m128i zero_v) noexcept {
    __m128i px = _mm_loadu_si128(reinterpret_cast<const __m128i*>(ptr));
    __m128i diff = _mm_or_si128(_mm_subs_epu8(px, target_v), _mm_subs_epu8(target_v, px));
    __m128i ok_bytes = _mm_cmpeq_epi8(_mm_subs_epu8(diff, tol_v), zero_v);
    __m128i ok_px = _mm_cmpeq_epi32(ok_bytes, _mm_set1_epi32(-1));
    return _mm_movemask_ps(_mm_castsi128_ps(ok_px));
}

static inline void prepare_sse2_item(const ColorItem& it, __m128i& target_v, __m128i& tol_v) noexcept {
    std::uint32_t t = static_cast<std::uint32_t>(it.b) |
                      (static_cast<std::uint32_t>(it.g) << 8) |
                      (static_cast<std::uint32_t>(it.r) << 16);
    std::uint32_t d = static_cast<std::uint32_t>(std::min(255, std::max(0, it.db))) |
                      (static_cast<std::uint32_t>(std::min(255, std::max(0, it.dg))) << 8) |
                      (static_cast<std::uint32_t>(std::min(255, std::max(0, it.dr))) << 16) |
                      0xFF000000u;
    target_v = _mm_set1_epi32(static_cast<int>(t));
    tol_v = _mm_set1_epi32(static_cast<int>(d));
}

static void build_color_integral(const ImageBGRA& img, const std::vector<ColorItem>& items, bool invert,
                                 std::vector<int>& integ) {
    int W = img.width, H = img.height;
    int stride = W + 1;
    integ.assign(static_cast<std::size_t>(H + 1) * stride, 0);
    for (int y = 0; y < H; ++y) {
        const std::uint32_t* r = img.row(y);
        int* cur = integ.data() + static_cast<std::size_t>(y + 1) * stride;
        const int* prev = integ.data() + static_cast<std::size_t>(y) * stride;
        int row_sum = 0;
        for (int x = 0; x < W; ++x) {
            row_sum += match_color_list(r[x], items, invert) ? 1 : 0;
            cur[x + 1] = prev[x + 1] + row_sum;
        }
    }
}

static bool parse_multicolor(std::string_view first_color, std::string_view offset_color, double sim,
                             std::vector<ColorItem>& first_items, std::vector<MultiColorOffset>& offsets) {
    bool inv = false;
    if (!parse_color_list(first_color, sim, first_items, inv, false)) return false;
    offsets.clear();
    int tol = static_cast<int>((1.0 - sim) * 255.0);
    if (offset_color.empty()) return true;

    std::size_t pos = 0;
    while (pos <= offset_color.size()) {
        std::size_t comma = offset_color.find(',', pos);
        std::string_view group = (comma == std::string_view::npos) ? offset_color.substr(pos) : offset_color.substr(pos, comma - pos);
        std::vector<std::string_view> parts;
        std::size_t p = 0;
        while (p <= group.size()) {
            std::size_t bar = group.find('|', p);
            parts.push_back((bar == std::string_view::npos) ? group.substr(p) : group.substr(p, bar - p));
            if (bar == std::string_view::npos) break;
            p = bar + 1;
        }
        if (parts.size() >= 3) {
            MultiColorOffset off{};
            off.dx = std::atoi(std::string(parts[0]).c_str());
            off.dy = std::atoi(std::string(parts[1]).c_str());
            for (std::size_t i = 2; i < parts.size(); ++i) {
                std::string_view tok = parts[i];
                bool neg = false;
                if (!tok.empty() && tok[0] == '-') {
                    neg = true;
                    tok.remove_prefix(1);
                }
                unsigned c = 0, d = 0;
                parse_hex_pair(tok, c, d);
                ColorItem it{};
                it.r = static_cast<std::uint8_t>((c >> 16) & 0xFF);
                it.g = static_cast<std::uint8_t>((c >> 8) & 0xFF);
                it.b = static_cast<std::uint8_t>(c & 0xFF);
                it.dr = tol + static_cast<int>((d >> 16) & 0xFF);
                it.dg = tol + static_cast<int>((d >> 8) & 0xFF);
                it.db = tol + static_cast<int>(d & 0xFF);
                it.negate = neg;
                off.colors.push_back(it);
            }
            offsets.push_back(std::move(off));
        }
        if (comma == std::string_view::npos) break;
        pos = comma + 1;
    }
    return true;
}

static inline bool check_multicolor_offsets(const ImageBGRA& img, int x, int y,
                                            const std::vector<MultiColorOffset>& offsets) noexcept {
    const unsigned W = static_cast<unsigned>(img.width);
    const unsigned H = static_cast<unsigned>(img.height);
    for (const auto& off : offsets) {
        unsigned nx = static_cast<unsigned>(x + off.dx);
        unsigned ny = static_cast<unsigned>(y + off.dy);
        if (nx >= W || ny >= H) return false;
        std::uint32_t px = img.row(static_cast<int>(ny))[nx];
        bool passed = false;
        for (const auto& it : off.colors) {
            if (match_single(px, it) != it.negate) { passed = true; break; }
        }
        if (!passed) return false;
    }
    return true;
}

static bool parse_shape_offsets(std::string_view offset_color, std::vector<ShapeOffset>& out) {
    out.clear();
    if (offset_color.empty()) return false;
    std::size_t pos = 0;
    while (pos <= offset_color.size()) {
        std::size_t comma = offset_color.find(',', pos);
        std::string_view tok = (comma == std::string_view::npos) ? offset_color.substr(pos) : offset_color.substr(pos, comma - pos);
        int dx = 0, dy = 0, flag = 0;
        char buf[64];
        std::size_t n = std::min(tok.size(), sizeof(buf) - 1);
        std::memcpy(buf, tok.data(), n); buf[n] = '\0';
        if (std::sscanf(buf, "%d|%d|%d", &dx, &dy, &flag) == 3) {
            out.push_back({dx, dy, flag != 0});
        }
        if (comma == std::string_view::npos) break;
        pos = comma + 1;
    }
    return !out.empty();
}

static inline bool check_shape(const ImageBGRA& img, int x, int y, int tol, const std::vector<ShapeOffset>& offs) noexcept {
    std::uint32_t base = img.row(y)[x];
    int br = (base >> 16) & 0xFF, bg = (base >> 8) & 0xFF, bb = base & 0xFF;
    const unsigned W = static_cast<unsigned>(img.width);
    const unsigned H = static_cast<unsigned>(img.height);
    for (const auto& o : offs) {
        unsigned nx = static_cast<unsigned>(x + o.dx);
        unsigned ny = static_cast<unsigned>(y + o.dy);
        if (nx >= W || ny >= H) return false;
        std::uint32_t px = img.row(static_cast<int>(ny))[nx];
        bool is_same = std::abs(br - static_cast<int>((px >> 16) & 0xFF)) <= tol &&
                       std::abs(bg - static_cast<int>((px >> 8) & 0xFF)) <= tol &&
                       std::abs(bb - static_cast<int>(px & 0xFF)) <= tol;
        if (is_same != o.same) return false;
    }
    return true;
}

} // namespace

// ---- GetColor / CmpColor / RGB2BGR ----
std::string MachineVision::GetColor(std::int32_t x, std::int32_t y) {
    ImageBGRA img; int ox = 0, oy = 0;
    if (!CaptureRegion(x, y, x + 1, y + 1, img, ox, oy)) return {};
    if (ox != x || oy != y) return {};
    std::uint32_t px = img.row(0)[0];
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%02x%02x%02x",
                  (px >> 16) & 0xFF, (px >> 8) & 0xFF, px & 0xFF);
    return buf;
}

std::string MachineVision::GetColorBGR(std::int32_t x, std::int32_t y) {
    ImageBGRA img; int ox = 0, oy = 0;
    if (!CaptureRegion(x, y, x + 1, y + 1, img, ox, oy)) return {};
    if (ox != x || oy != y) return {};
    std::uint32_t px = img.row(0)[0];
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%02x%02x%02x",
                  px & 0xFF, (px >> 8) & 0xFF, (px >> 16) & 0xFF);
    return buf;
}

std::string MachineVision::GetColorHSV(std::int32_t x, std::int32_t y) {
    ImageBGRA img; int ox = 0, oy = 0;
    if (!CaptureRegion(x, y, x + 1, y + 1, img, ox, oy)) return "0.0.0";
    if (ox != x || oy != y) return "0.0.0";
    std::uint32_t px = img.row(0)[0];
    int h = 0, s = 0, v = 0;
    rgb_to_hsv_mv((px >> 16) & 0xFF, (px >> 8) & 0xFF, px & 0xFF, h, s, v);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%d.%d.%d", h, s, v);
    return buf;
}

std::int32_t MachineVision::CmpColor(std::int32_t x, std::int32_t y, std::string_view color, double sim) {
    ImageBGRA img; int ox = 0, oy = 0;
    if (!CaptureRegion(x, y, x + 1, y + 1, img, ox, oy)) return 1;
    if (ox != x || oy != y) return 1;
    std::vector<ColorItem> items;
    bool invert = false;
    if (!parse_color_list(color, sim, items, invert, false)) return 1;
    std::uint32_t px = img.row(0)[0];
    for (const auto& it : items) {
        if (match_single(px, it)) return 0;
    }
    return 1;
}

std::string MachineVision::RGB2BGR(std::string_view rgb_color) {
    if (rgb_color.size() < 6) return std::string(rgb_color);
    std::string out(6, '0');
    out[0] = rgb_color[4]; out[1] = rgb_color[5];
    out[2] = rgb_color[2]; out[3] = rgb_color[3];
    out[4] = rgb_color[0]; out[5] = rgb_color[1];
    return out;
}

std::string MachineVision::BGR2RGB(std::string_view bgr_color) {
    return RGB2BGR(bgr_color);
}

// FindColor 标量实现
int MachineVision::FindColorRef(const ImageBGRA& img, int ox, int oy, std::string_view color,
                                double sim, int dir, int& out_x, int& out_y) const {
    out_x = -1; out_y = -1;
    if (sim < 0.1 || sim > 1.0 || dir < 0 || dir > 8 || img.empty()) return 0;
    std::vector<ColorItem> items;
    bool invert = false;
    if (!parse_color_list(color, sim, items, invert, true)) return 0;

    if (dir == 4) {
        int cx = ox + img.width / 2;
        int cy = oy + img.height / 2;
        double best_d = 1e18;
        bool found = false;
        for (int y = 0; y < img.height; ++y) {
            const std::uint32_t* r = img.row(y);
            for (int x = 0; x < img.width; ++x) {
                if (match_color_list(r[x], items, invert)) {
                    int ax = ox + x, ay = oy + y;
                    double d = std::sqrt(static_cast<double>((cx - ax) * (cx - ax) + (cy - ay) * (cy - ay)));
                    if (d < best_d) { best_d = d; out_x = ax; out_y = ay; found = true; }
                }
            }
        }
        return found ? 1 : 0;
    }

    bool row_major = (dir <= 3);
    int y_start = (dir == 0 || dir == 2 || dir == 5 || dir == 6) ? 0 : img.height - 1;
    int y_end   = (y_start == 0) ? img.height : -1;
    int y_step  = (y_start == 0) ? 1 : -1;
    int x_start = (dir < 2 || dir == 5 || dir == 7) ? 0 : img.width - 1;
    int x_end   = (x_start == 0) ? img.width : -1;
    int x_step  = (x_start == 0) ? 1 : -1;

    if (row_major) {
        for (int y = y_start; y != y_end; y += y_step) {
            const std::uint32_t* r = img.row(y);
            for (int x = x_start; x != x_end; x += x_step) {
                if (match_color_list(r[x], items, invert)) {
                    out_x = ox + x; out_y = oy + y; return 1;
                }
            }
        }
    } else {
        for (int x = x_start; x != x_end; x += x_step) {
            for (int y = y_start; y != y_end; y += y_step) {
                if (match_color_list(img.row(y)[x], items, invert)) {
                    out_x = ox + x; out_y = oy + y; return 1;
                }
            }
        }
    }
    return 0;
}

std::int32_t MachineVision::FindColor(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                      std::string_view color, double sim, std::int32_t dir,
                                      std::int32_t& out_x, std::int32_t& out_y) {
    out_x = -1; out_y = -1;
    if (sim < 0.1 || sim > 1.0 || dir < 0 || dir > 8) return 0;
    if (color.find('.') != std::string_view::npos) return 0;

    if (dir == 4) {
        std::string all = FindColorEx(x1, y1, x2, y2, color, sim, 0);
        auto bar = all.find('|');
        if (bar == std::string::npos) return 0;
        int cx = x1 + (x2 - x1) / 2;
        int cy = y1 + (y2 - y1) / 2;
        double best_d = 60000.0;
        bool found = false;
        const char* px = all.c_str();
        const char* py = all.c_str() + bar + 1;
        while (*px && *py) {
            int vx = std::atoi(px);
            int vy = std::atoi(py);
            double d = std::sqrt(static_cast<double>((cx - vx) * (cx - vx) + (cy - vy) * (cy - vy)));
            if (best_d > d) { best_d = d; out_x = vx; out_y = vy; found = true; }
            const char* nx = std::strchr(px, ',');
            const char* ny = std::strchr(py, ',');
            if (!nx || !ny || nx > all.c_str() + bar) break;
            px = nx + 1;
            py = ny + 1;
        }
        return found ? 1 : 0;
    }

    ImageBGRA img; int ox = 0, oy = 0;
    if (!CaptureRegion(x1, y1, x2, y2, img, ox, oy)) return 0;
    std::vector<ColorItem> items;
    bool invert = false;
    if (!parse_color_list(color, sim, items, invert, true)) return 0;

    if (dir <= 3 && items.size() == 1) {
        __m128i target_v, tol_v, zero_v = _mm_setzero_si128();
        prepare_sse2_item(items[0], target_v, tol_v);
        int y_start = (dir == 0 || dir == 2) ? 0 : img.height - 1;
        int y_end   = (y_start == 0) ? img.height : -1;
        int y_step  = (y_start == 0) ? 1 : -1;
        bool ltr    = (dir < 2);

        for (int y = y_start; y != y_end; y += y_step) {
            const std::uint32_t* r = img.row(y);
            if (ltr) {
                int x = 0;
                for (; x + 4 <= img.width; x += 4) {
                    int m = match4_sse2(r + x, target_v, tol_v, zero_v);
                    if (invert) m = (~m) & 0xF;
                    if (m != 0) {
                        unsigned long bit = 0;
                        _BitScanForward(&bit, static_cast<unsigned long>(m));
                        out_x = ox + x + static_cast<int>(bit);
                        out_y = oy + y;
                        return 1;
                    }
                }
                for (; x < img.width; ++x) {
                    if (match_single(r[x], items[0]) != invert) {
                        out_x = ox + x; out_y = oy + y; return 1;
                    }
                }
            } else {
                int x = img.width - 1;
                while (x >= 3) {
                    int base = x - 3;
                    int m = match4_sse2(r + base, target_v, tol_v, zero_v);
                    if (invert) m = (~m) & 0xF;
                    if (m != 0) {
                        unsigned long bit = 0;
                        _BitScanReverse(&bit, static_cast<unsigned long>(m));
                        out_x = ox + base + static_cast<int>(bit);
                        out_y = oy + y;
                        return 1;
                    }
                    x -= 4;
                }
                for (; x >= 0; --x) {
                    if (match_single(r[x], items[0]) != invert) {
                        out_x = ox + x; out_y = oy + y; return 1;
                    }
                }
            }
        }
        return 0;
    }

    int rx = -1, ry = -1;
    int ret = FindColorRef(img, ox, oy, color, sim, dir, rx, ry);
    out_x = rx; out_y = ry;
    return ret;
}

std::string MachineVision::FindColorE(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                      std::string_view color, double sim, std::int32_t dir) {
    std::int32_t x = -1, y = -1;
    FindColor(x1, y1, x2, y2, color, sim, dir, x, y);
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%d|%d", x, y);
    return buf;
}

std::string MachineVision::FindColorEx(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                       std::string_view color, double sim, std::int32_t dir) {
    if (sim < 0.1 || sim > 1.0 || dir < 0 || dir == 4 || dir > 8) return {};
    ImageBGRA img; int ox = 0, oy = 0;
    if (!CaptureRegion(x1, y1, x2, y2, img, ox, oy)) return {};
    std::vector<ColorItem> items;
    bool invert = false;
    if (!parse_color_list(color, sim, items, invert, true)) return {};

    bool row_major = (dir <= 3);
    int y_start = (dir == 0 || dir == 2 || dir == 5 || dir == 6) ? 0 : img.height - 1;
    int y_end   = (y_start == 0) ? img.height : -1;
    int y_step  = (y_start == 0) ? 1 : -1;
    int x_start = (dir < 2 || dir == 5 || dir == 7) ? 0 : img.width - 1;
    int x_end   = (x_start == 0) ? img.width : -1;
    int x_step  = (x_start == 0) ? 1 : -1;

    std::string xs, ys;
    xs.reserve(256); ys.reserve(256);
    auto append_pt = [&](int ax, int ay) {
        if (xs.size() < 5984) {
            if (!xs.empty()) xs.push_back(',');
            xs += std::to_string(ax);
        }
        if (ys.size() < 5984) {
            if (!ys.empty()) ys.push_back(',');
            ys += std::to_string(ay);
        }
    };

    if (row_major) {
        for (int y = y_start; y != y_end; y += y_step) {
            const std::uint32_t* r = img.row(y);
            for (int x = x_start; x != x_end; x += x_step) {
                if (match_color_list(r[x], items, invert)) append_pt(ox + x, oy + y);
            }
        }
    } else {
        for (int x = x_start; x != x_end; x += x_step) {
            for (int y = y_start; y != y_end; y += y_step) {
                if (match_color_list(img.row(y)[x], items, invert)) append_pt(ox + x, oy + y);
            }
        }
    }
    if (xs.empty()) return {};
    return xs + "|" + ys;
}

std::int32_t MachineVision::GetColorNum(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                        std::string_view color, double sim) {
    if (sim < 0.1 || sim > 1.0) return 0;
    ImageBGRA img; int ox = 0, oy = 0;
    if (!CaptureRegion(x1, y1, x2, y2, img, ox, oy)) return 0;
    std::vector<ColorItem> items;
    bool invert = false;
    if (!parse_color_list(color, sim, items, invert, true)) return 0;

    int count = 0;
    if (items.size() == 1) {
        __m128i target_v, tol_v, zero_v = _mm_setzero_si128();
        prepare_sse2_item(items[0], target_v, tol_v);
        static constexpr int kPop4[16] = {0,1,1,2,1,2,2,3,1,2,2,3,2,3,3,4};
        for (int y = 0; y < img.height; ++y) {
            const std::uint32_t* r = img.row(y);
            int x = 0;
            for (; x + 4 <= img.width; x += 4) {
                int m = match4_sse2(r + x, target_v, tol_v, zero_v);
                if (invert) m = (~m) & 0xF;
                count += kPop4[m];
            }
            for (; x < img.width; ++x) {
                if (match_single(r[x], items[0]) != invert) ++count;
            }
        }
    } else {
        for (int y = 0; y < img.height; ++y) {
            const std::uint32_t* r = img.row(y);
            for (int x = 0; x < img.width; ++x) {
                if (match_color_list(r[x], items, invert)) ++count;
            }
        }
    }
    return count;
}

std::string MachineVision::GetAveRGB(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2) {
    ImageBGRA img; int ox = 0, oy = 0;
    if (!CaptureRegion(x1, y1, x2, y2, img, ox, oy)) return {};
    std::uint64_t sr = 0, sg = 0, sb = 0;
    for (int y = 0; y < img.height; ++y) {
        const std::uint32_t* r = img.row(y);
        for (int x = 0; x < img.width; ++x) {
            std::uint32_t px = r[x];
            sb += px & 0xFF;
            sg += (px >> 8) & 0xFF;
            sr += (px >> 16) & 0xFF;
        }
    }
    std::uint64_t n = static_cast<std::uint64_t>(img.width) * img.height;
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%02x%02x%02x",
                  static_cast<unsigned>(sr / n), static_cast<unsigned>(sg / n), static_cast<unsigned>(sb / n));
    return buf;
}

std::string MachineVision::GetAveHSV(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2) {
    ImageBGRA img; int ox = 0, oy = 0;
    if (!CaptureRegion(x1, y1, x2, y2, img, ox, oy)) return {};
    std::uint64_t sh = 0, ss = 0, sv = 0;
    for (int y = 0; y < img.height; ++y) {
        const std::uint32_t* r = img.row(y);
        for (int x = 0; x < img.width; ++x) {
            std::uint32_t px = r[x];
            int h = 0, s = 0, v = 0;
            rgb_to_hsv_mv((px >> 16) & 0xFF, (px >> 8) & 0xFF, px & 0xFF, h, s, v);
            sh += h; ss += s; sv += v;
        }
    }
    std::uint64_t n = static_cast<std::uint64_t>(img.width) * img.height;
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%u.%u.%u",
                  static_cast<unsigned>(sh / n), static_cast<unsigned>(ss / n), static_cast<unsigned>(sv / n));
    return buf;
}

std::int32_t MachineVision::FindColorBlock(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                           std::string_view color, double sim,
                                           std::int32_t count, std::int32_t width, std::int32_t height,
                                           std::int32_t& out_x, std::int32_t& out_y) {
    out_x = -1; out_y = -1;
    if (sim < 0.1 || sim > 1.0 || count <= 0 || width <= 0 || height <= 0) return 0;
    ImageBGRA img; int ox = 0, oy = 0;
    if (!CaptureRegion(x1, y1, x2, y2, img, ox, oy)) return 0;
    if (img.width < width || img.height < height) return 0;
    std::vector<ColorItem> items;
    bool invert = false;
    if (!parse_color_list(color, sim, items, invert, true)) return 0;

    std::vector<int> integ;
    build_color_integral(img, items, invert, integ);
    int stride = img.width + 1;
    int max_y = img.height - height;
    int max_x = img.width - width;
    for (int y = 0; y <= max_y; ++y) {
        const int* r0 = integ.data() + static_cast<std::size_t>(y) * stride;
        const int* r1 = integ.data() + static_cast<std::size_t>(y + height) * stride;
        for (int x = 0; x <= max_x; ++x) {
            int s = r1[x + width] - r1[x] - r0[x + width] + r0[x];
            if (s >= count) {
                out_x = ox + x;
                out_y = oy + y;
                return 1;
            }
        }
    }
    return 0;
}

std::string MachineVision::FindColorBlockEx(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                            std::string_view color, double sim,
                                            std::int32_t count, std::int32_t width, std::int32_t height) {
    if (sim < 0.1 || sim > 1.0 || count <= 0 || width <= 0 || height <= 0) return {};
    ImageBGRA img; int ox = 0, oy = 0;
    if (!CaptureRegion(x1, y1, x2, y2, img, ox, oy)) return {};
    if (img.width < width || img.height < height) return {};
    std::vector<ColorItem> items;
    bool invert = false;
    if (!parse_color_list(color, sim, items, invert, true)) return {};

    std::vector<int> integ;
    build_color_integral(img, items, invert, integ);
    int stride = img.width + 1;
    int max_y = img.height - height;
    int max_x = img.width - width;
    std::string xs, ys;
    for (int y = 0; y <= max_y; ++y) {
        const int* r0 = integ.data() + static_cast<std::size_t>(y) * stride;
        const int* r1 = integ.data() + static_cast<std::size_t>(y + height) * stride;
        for (int x = 0; x <= max_x; ++x) {
            int s = r1[x + width] - r1[x] - r0[x + width] + r0[x];
            if (s >= count) {
                if (xs.size() < 5984) {
                    if (!xs.empty()) xs.push_back(',');
                    xs += std::to_string(ox + x);
                }
                if (ys.size() < 5984) {
                    if (!ys.empty()) ys.push_back(',');
                    ys += std::to_string(oy + y);
                }
            }
        }
    }
    if (xs.empty()) return {};
    return xs + "|" + ys;
}

std::int32_t MachineVision::FindMultiColor(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                           std::string_view first_color, std::string_view offset_color,
                                           double sim, std::int32_t dir,
                                           std::int32_t& out_x, std::int32_t& out_y) {
    out_x = -1; out_y = -1;
    if (sim < 0.1 || sim > 1.0 || dir < 0 || dir > 3) return 0;
    ImageBGRA img; int ox = 0, oy = 0;
    if (!CaptureRegion(x1, y1, x2, y2, img, ox, oy)) return 0;
    std::vector<ColorItem> first_items;
    std::vector<MultiColorOffset> offsets;
    if (!parse_multicolor(first_color, offset_color, sim, first_items, offsets)) return 0;

    int y_start = (dir == 0 || dir == 2) ? 0 : img.height - 1;
    int y_end   = (y_start == 0) ? img.height : -1;
    int y_step  = (y_start == 0) ? 1 : -1;
    bool ltr    = (dir < 2);

    if (first_items.size() == 1) {
        __m128i target_v, tol_v, zero_v = _mm_setzero_si128();
        prepare_sse2_item(first_items[0], target_v, tol_v);
        for (int y = y_start; y != y_end; y += y_step) {
            const std::uint32_t* r = img.row(y);
            if (ltr) {
                int x = 0;
                for (; x + 4 <= img.width; x += 4) {
                    int m = match4_sse2(r + x, target_v, tol_v, zero_v);
                    while (m) {
                        unsigned long bit = 0;
                        _BitScanForward(&bit, static_cast<unsigned long>(m));
                        int cx = x + static_cast<int>(bit);
                        if (check_multicolor_offsets(img, cx, y, offsets)) {
                            out_x = ox + cx; out_y = oy + y; return 1;
                        }
                        m &= m - 1;
                    }
                }
                for (; x < img.width; ++x) {
                    if (match_single(r[x], first_items[0]) && check_multicolor_offsets(img, x, y, offsets)) {
                        out_x = ox + x; out_y = oy + y; return 1;
                    }
                }
            } else {
                int x = img.width - 1;
                while (x >= 3) {
                    int base = x - 3;
                    int m = match4_sse2(r + base, target_v, tol_v, zero_v);
                    while (m) {
                        unsigned long bit = 0;
                        _BitScanReverse(&bit, static_cast<unsigned long>(m));
                        int cx = base + static_cast<int>(bit);
                        if (check_multicolor_offsets(img, cx, y, offsets)) {
                            out_x = ox + cx; out_y = oy + y; return 1;
                        }
                        m &= ~(1 << bit);
                    }
                    x -= 4;
                }
                for (; x >= 0; --x) {
                    if (match_single(r[x], first_items[0]) && check_multicolor_offsets(img, x, y, offsets)) {
                        out_x = ox + x; out_y = oy + y; return 1;
                    }
                }
            }
        }
        return 0;
    }

    int x_start = ltr ? 0 : img.width - 1;
    int x_end   = ltr ? img.width : -1;
    int x_step  = ltr ? 1 : -1;
    for (int y = y_start; y != y_end; y += y_step) {
        const std::uint32_t* r = img.row(y);
        for (int x = x_start; x != x_end; x += x_step) {
            if (match_color_list(r[x], first_items, false) && check_multicolor_offsets(img, x, y, offsets)) {
                out_x = ox + x; out_y = oy + y; return 1;
            }
        }
    }
    return 0;
}

std::string MachineVision::FindMultiColorE(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                           std::string_view first_color, std::string_view offset_color,
                                           double sim, std::int32_t dir) {
    std::int32_t x = -1, y = -1;
    FindMultiColor(x1, y1, x2, y2, first_color, offset_color, sim, dir, x, y);
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%d|%d", x, y);
    return buf;
}

std::string MachineVision::FindMultiColorEx(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                            std::string_view first_color, std::string_view offset_color,
                                            double sim, std::int32_t dir) {
    if (sim < 0.1 || sim > 1.0 || dir < 0 || dir > 3) return {};
    ImageBGRA img; int ox = 0, oy = 0;
    if (!CaptureRegion(x1, y1, x2, y2, img, ox, oy)) return {};
    std::vector<ColorItem> first_items;
    std::vector<MultiColorOffset> offsets;
    if (!parse_multicolor(first_color, offset_color, sim, first_items, offsets)) return {};

    int y_start = (dir == 0 || dir == 2) ? 0 : img.height - 1;
    int y_end   = (y_start == 0) ? img.height : -1;
    int y_step  = (y_start == 0) ? 1 : -1;
    int x_start = (dir < 2) ? 0 : img.width - 1;
    int x_end   = (x_start == 0) ? img.width : -1;
    int x_step  = (x_start == 0) ? 1 : -1;

    std::string xs, ys;
    for (int y = y_start; y != y_end; y += y_step) {
        const std::uint32_t* r = img.row(y);
        for (int x = x_start; x != x_end; x += x_step) {
            if (match_color_list(r[x], first_items, false) && check_multicolor_offsets(img, x, y, offsets)) {
                if (xs.size() < 5984) {
                    if (!xs.empty()) xs.push_back(',');
                    xs += std::to_string(ox + x);
                }
                if (ys.size() < 5984) {
                    if (!ys.empty()) ys.push_back(',');
                    ys += std::to_string(oy + y);
                }
            }
        }
    }
    if (xs.empty()) return {};
    return xs + "|" + ys;
}

// 每像素最多消耗一个待匹配色项，全部命中返回 1
std::int32_t MachineVision::FindMulColor(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                         std::string_view color, double sim) {
    if (sim < 0.1 || sim > 1.0) return 0;
    ImageBGRA img; int ox = 0, oy = 0;
    if (!CaptureRegion(x1, y1, x2, y2, img, ox, oy)) return 0;
    std::vector<ColorItem> rem;
    bool invert = false;
    if (!parse_color_list(color, sim, rem, invert, true)) return 0;
    const bool want = !invert;

    for (int y = 0; y < img.height && !rem.empty(); ++y) {
        const std::uint32_t* r = img.row(y);
        for (int x = 0; x < img.width && !rem.empty(); ++x) {
            std::uint32_t px = r[x];
            for (std::size_t i = 0; i < rem.size(); ++i) {
                if (match_single(px, rem[i]) == want) {
                    rem[i] = rem.back();
                    rem.pop_back();
                    break;
                }
            }
        }
    }
    return rem.empty() ? 1 : 0;
}

std::int32_t MachineVision::FindShape(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                      std::string_view offset_color, double sim, std::int32_t dir,
                                      std::int32_t& out_x, std::int32_t& out_y) {
    out_x = -1; out_y = -1;
    if (sim < 0.1 || sim > 1.0 || dir < 0 || dir > 3) return 0;
    ImageBGRA img; int ox = 0, oy = 0;
    if (!CaptureRegion(x1, y1, x2, y2, img, ox, oy)) return 0;
    std::vector<ShapeOffset> offs;
    if (!parse_shape_offsets(offset_color, offs)) return 0;
    int tol = static_cast<int>((1.0 - sim) * 255.0);

    int y_start = (dir == 0 || dir == 2) ? 0 : img.height - 1;
    int y_end   = (y_start == 0) ? img.height : -1;
    int y_step  = (y_start == 0) ? 1 : -1;
    int x_start = (dir < 2) ? 0 : img.width - 1;
    int x_end   = (x_start == 0) ? img.width : -1;
    int x_step  = (x_start == 0) ? 1 : -1;

    for (int y = y_start; y != y_end; y += y_step) {
        for (int x = x_start; x != x_end; x += x_step) {
            if (check_shape(img, x, y, tol, offs)) {
                out_x = ox + x; out_y = oy + y; return 1;
            }
        }
    }
    return 0;
}

std::string MachineVision::FindShapeE(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                      std::string_view offset_color, double sim, std::int32_t dir) {
    std::int32_t x = -1, y = -1;
    FindShape(x1, y1, x2, y2, offset_color, sim, dir, x, y);
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%d|%d", x, y);
    return buf;
}

std::string MachineVision::FindShapeEx(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                       std::string_view offset_color, double sim, std::int32_t dir) {
    if (sim < 0.1 || sim > 1.0 || dir < 0 || dir > 3) return {};
    ImageBGRA img; int ox = 0, oy = 0;
    if (!CaptureRegion(x1, y1, x2, y2, img, ox, oy)) return {};
    std::vector<ShapeOffset> offs;
    if (!parse_shape_offsets(offset_color, offs)) return {};
    int tol = static_cast<int>((1.0 - sim) * 255.0);

    int y_start = (dir == 0 || dir == 2) ? 0 : img.height - 1;
    int y_end   = (y_start == 0) ? img.height : -1;
    int y_step  = (y_start == 0) ? 1 : -1;
    int x_start = (dir < 2) ? 0 : img.width - 1;
    int x_end   = (x_start == 0) ? img.width : -1;
    int x_step  = (x_start == 0) ? 1 : -1;

    std::string xs, ys;
    for (int y = y_start; y != y_end; y += y_step) {
        for (int x = x_start; x != x_end; x += x_step) {
            if (check_shape(img, x, y, tol, offs)) {
                if (xs.size() < 5984) {
                    if (!xs.empty()) xs.push_back(',');
                    xs += std::to_string(ox + x);
                }
                if (ys.size() < 5984) {
                    if (!ys.empty()) ys.push_back(',');
                    ys += std::to_string(oy + y);
                }
            }
        }
    }
    if (xs.empty()) return {};
    return xs + "|" + ys;
}

} // namespace mv
