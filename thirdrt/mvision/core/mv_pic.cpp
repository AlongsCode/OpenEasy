#include "mvision.hpp"
#include <emmintrin.h>
#include <intrin.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>
#include <tuple>

namespace mv {

namespace {

struct Anchor {
    int x = 0;
    int y = 0;
    std::uint32_t px = 0;
};

struct PreparedTemplate {
    ImageBGRA img;
    bool transparent = false;
    std::uint32_t trans_color = 0;
    std::vector<Anchor> anchors;
};

static inline bool px_match(std::uint32_t a, std::uint32_t b, int dr, int dg, int db) noexcept {
    return std::abs(static_cast<int>((a >> 16) & 0xFF) - static_cast<int>((b >> 16) & 0xFF)) <= dr &&
           std::abs(static_cast<int>((a >> 8) & 0xFF) - static_cast<int>((b >> 8) & 0xFF)) <= dg &&
           std::abs(static_cast<int>(a & 0xFF) - static_cast<int>(b & 0xFF)) <= db;
}

static inline int color_l1(std::uint32_t a, std::uint32_t b) noexcept {
    return std::abs(static_cast<int>((a >> 16) & 0xFF) - static_cast<int>((b >> 16) & 0xFF)) +
           std::abs(static_cast<int>((a >> 8) & 0xFF) - static_cast<int>((b >> 8) & 0xFF)) +
           std::abs(static_cast<int>(a & 0xFF) - static_cast<int>(b & 0xFF));
}

static PreparedTemplate prepare_template(const ImageBGRA& raw, bool gray_mode) {
    PreparedTemplate pt;
    pt.img = raw;
    if (gray_mode) pt.img.to_gray_inplace();
    else pt.img.clear_alpha();
    if (pt.img.empty()) return pt;

    int W = pt.img.width, H = pt.img.height;
    std::uint32_t c_tl = pt.img.row(0)[0];
    std::uint32_t c_tr = pt.img.row(0)[W - 1];
    std::uint32_t c_bl = pt.img.row(H - 1)[0];
    std::uint32_t c_br = pt.img.row(H - 1)[W - 1];

    if (c_tl == c_tr && c_tr == c_bl && c_bl == c_br) {
        pt.transparent = true;
        pt.trans_color = c_tl;
        auto add_unique = [&](int x, int y, std::uint32_t px) {
            for (const auto& a : pt.anchors) if (a.x == x && a.y == y) return;
            pt.anchors.push_back({x, y, px});
        };
        for (int y = 0; y < H; ++y) {
            const auto* r = pt.img.row(y);
            bool done = false;
            for (int x = 0; x < W; ++x) if (r[x] != c_tl) { add_unique(x, y, r[x]); done = true; break; }
            if (done) break;
        }
        for (int y = 0; y < H; ++y) {
            const auto* r = pt.img.row(y);
            bool done = false;
            for (int x = W - 1; x >= 0; --x) if (r[x] != c_tl) { add_unique(x, y, r[x]); done = true; break; }
            if (done) break;
        }
        for (int y = H - 1; y >= 0; --y) {
            const auto* r = pt.img.row(y);
            bool done = false;
            for (int x = 0; x < W; ++x) if (r[x] != c_tl) { add_unique(x, y, r[x]); done = true; break; }
            if (done) break;
        }
        for (int y = H - 1; y >= 0; --y) {
            const auto* r = pt.img.row(y);
            bool done = false;
            for (int x = W - 1; x >= 0; --x) if (r[x] != c_tl) { add_unique(x, y, r[x]); done = true; break; }
            if (done) break;
        }
    } else {
        pt.transparent = false;
        pt.anchors.push_back({0, 0, c_tl});
        if (W > 1) pt.anchors.push_back({W - 1, 0, c_tr});
        if (H > 1) pt.anchors.push_back({0, H - 1, c_bl});
        if (W > 1 && H > 1) pt.anchors.push_back({W - 1, H - 1, c_br});
    }

    if (!pt.anchors.empty() && W * H >= 16) {
        int step_y = std::max(1, H / 8);
        int step_x = std::max(1, W / 8);
        int best_dist = -1, bx = -1, by = -1;
        std::uint32_t bpx = 0;
        for (int y = 0; y < H; y += step_y) {
            const auto* r = pt.img.row(y);
            for (int x = 0; x < W; x += step_x) {
                if (pt.transparent && r[x] == pt.trans_color) continue;
                int d = color_l1(r[x], pt.anchors[0].px);
                if (d > best_dist) { best_dist = d; bx = x; by = y; bpx = r[x]; }
            }
        }
        if (bx >= 0 && best_dist > 0) {
            bool dup = false;
            for (const auto& a : pt.anchors) if (a.x == bx && a.y == by) { dup = true; break; }
            if (!dup) pt.anchors.insert(pt.anchors.begin(), {bx, by, bpx});
        }
    }
    return pt;
}

static inline bool match_full_template(const ImageBGRA& scr, int sx, int sy,
                                       const PreparedTemplate& pt, int dr, int dg, int db,
                                       __m128i tol_v, __m128i zero_v) noexcept {
    for (const auto& a : pt.anchors) {
        std::uint32_t spx = scr.row(sy + a.y)[sx + a.x];
        if (!px_match(a.px, spx, dr, dg, db)) return false;
    }

    const int tw = pt.img.width, th = pt.img.height;
    if (!pt.transparent && dr == 0 && dg == 0 && db == 0) {
        const std::size_t row_bytes = static_cast<std::size_t>(tw) * 4;
        for (int y = 0; y < th; ++y) {
            if (std::memcmp(scr.row(sy + y) + sx, pt.img.row(y), row_bytes) != 0) return false;
        }
        return true;
    }

    if (!pt.transparent) {
        for (int y = 0; y < th; ++y) {
            const std::uint32_t* sr = scr.row(sy + y) + sx;
            const std::uint32_t* tr = pt.img.row(y);
            int x = 0;
            for (; x + 4 <= tw; x += 4) {
                __m128i sp = _mm_loadu_si128(reinterpret_cast<const __m128i*>(sr + x));
                __m128i tp = _mm_loadu_si128(reinterpret_cast<const __m128i*>(tr + x));
                __m128i diff = _mm_or_si128(_mm_subs_epu8(sp, tp), _mm_subs_epu8(tp, sp));
                __m128i over = _mm_subs_epu8(diff, tol_v);
                if (_mm_movemask_epi8(_mm_cmpeq_epi8(over, zero_v)) != 0xFFFF) return false;
            }
            for (; x < tw; ++x) {
                if (!px_match(tr[x], sr[x], dr, dg, db)) return false;
            }
        }
        return true;
    }

    const std::uint32_t tc = pt.trans_color;
    for (int y = 0; y < th; ++y) {
        const std::uint32_t* sr = scr.row(sy + y) + sx;
        const std::uint32_t* tr = pt.img.row(y);
        for (int x = 0; x < tw; ++x) {
            std::uint32_t tp = tr[x];
            if (tp != tc && !px_match(tp, sr[x], dr, dg, db)) return false;
        }
    }
    return true;
}

static bool search_one_pic(const ImageBGRA& scr, const PreparedTemplate& pt,
                           int dr, int dg, int db, int dir,
                           std::vector<std::pair<int, int>>& hits, bool find_all,
                           const std::atomic<bool>* stop_flag = nullptr) {
    if (pt.img.empty() || pt.img.width > scr.width || pt.img.height > scr.height) return false;
    int max_x = scr.width - pt.img.width;
    int max_y = scr.height - pt.img.height;

    int y_start = (dir == 0 || dir == 2) ? 0 : max_y;
    int y_end   = (y_start == 0) ? max_y + 1 : -1;
    int y_step  = (y_start == 0) ? 1 : -1;
    bool ltr    = (dir < 2);

    std::uint32_t tol_u32 = static_cast<std::uint32_t>(std::min(255, std::max(0, db))) |
                            (static_cast<std::uint32_t>(std::min(255, std::max(0, dg))) << 8) |
                            (static_cast<std::uint32_t>(std::min(255, std::max(0, dr))) << 16) |
                            0xFF000000u;
    __m128i tol_v = _mm_set1_epi32(static_cast<int>(tol_u32));
    __m128i zero_v = _mm_setzero_si128();
    __m128i ones_v = _mm_set1_epi32(-1);

    bool use_sse_anchor = !pt.anchors.empty();
    int a0x = use_sse_anchor ? pt.anchors[0].x : 0;
    int a0y = use_sse_anchor ? pt.anchors[0].y : 0;
    std::uint32_t a0px = use_sse_anchor ? pt.anchors[0].px : 0;
    __m128i a0_v = _mm_set1_epi32(static_cast<int>(a0px));

    bool any = false;
    for (int y = y_start; y != y_end; y += y_step) {
        if (stop_flag && stop_flag->load(std::memory_order_relaxed)) return false;
        const std::uint32_t* arow = scr.row(y + a0y) + a0x;
        if (ltr) {
            int x = 0;
            if (use_sse_anchor) {
                for (; x + 4 <= max_x + 1; x += 4) {
                    __m128i px = _mm_loadu_si128(reinterpret_cast<const __m128i*>(arow + x));
                    __m128i diff = _mm_or_si128(_mm_subs_epu8(px, a0_v), _mm_subs_epu8(a0_v, px));
                    __m128i ok_b = _mm_cmpeq_epi8(_mm_subs_epu8(diff, tol_v), zero_v);
                    int m = _mm_movemask_ps(_mm_castsi128_ps(_mm_cmpeq_epi32(ok_b, ones_v)));
                    while (m) {
                        unsigned long bit = 0;
                        _BitScanForward(&bit, static_cast<unsigned long>(m));
                        int cx = x + static_cast<int>(bit);
                        if (match_full_template(scr, cx, y, pt, dr, dg, db, tol_v, zero_v)) {
                            hits.emplace_back(cx, y);
                            any = true;
                            if (!find_all || hits.size() >= 1500) return true;
                        }
                        m &= m - 1;
                    }
                }
            }
            for (; x <= max_x; ++x) {
                if ((!use_sse_anchor || px_match(a0px, arow[x], dr, dg, db)) &&
                    match_full_template(scr, x, y, pt, dr, dg, db, tol_v, zero_v)) {
                    hits.emplace_back(x, y);
                    any = true;
                    if (!find_all || hits.size() >= 1500) return true;
                }
            }
        } else {
            int x = max_x;
            if (use_sse_anchor) {
                while (x >= 3) {
                    int base = x - 3;
                    __m128i px = _mm_loadu_si128(reinterpret_cast<const __m128i*>(arow + base));
                    __m128i diff = _mm_or_si128(_mm_subs_epu8(px, a0_v), _mm_subs_epu8(a0_v, px));
                    __m128i ok_b = _mm_cmpeq_epi8(_mm_subs_epu8(diff, tol_v), zero_v);
                    int m = _mm_movemask_ps(_mm_castsi128_ps(_mm_cmpeq_epi32(ok_b, ones_v)));
                    while (m) {
                        unsigned long bit = 0;
                        _BitScanReverse(&bit, static_cast<unsigned long>(m));
                        int cx = base + static_cast<int>(bit);
                        if (match_full_template(scr, cx, y, pt, dr, dg, db, tol_v, zero_v)) {
                            hits.emplace_back(cx, y);
                            any = true;
                            if (!find_all || hits.size() >= 1500) return true;
                        }
                        m &= ~(1 << bit);
                    }
                    x -= 4;
                }
            }
            for (; x >= 0; --x) {
                if ((!use_sse_anchor || px_match(a0px, arow[x], dr, dg, db)) &&
                    match_full_template(scr, x, y, pt, dr, dg, db, tol_v, zero_v)) {
                    hits.emplace_back(x, y);
                    any = true;
                    if (!find_all || hits.size() >= 1500) return true;
                }
            }
        }
    }
    return any;
}

static std::vector<std::string> split_pipe(std::string_view s) {
    std::vector<std::string> out;
    if (s.empty()) return out;
    std::size_t pos = 0;
    while (pos <= s.size()) {
        std::size_t bar = s.find('|', pos);
        std::string_view tok = (bar == std::string_view::npos) ? s.substr(pos) : s.substr(pos, bar - pos);
        if (!tok.empty()) out.emplace_back(tok);
        if (bar == std::string_view::npos) break;
        pos = bar + 1;
    }
    return out;
}

static void parse_delta_color(std::string_view delta_color, double sim, bool& gray_mode, int& dr, int& dg, int& db) {
    gray_mode = (delta_color.size() == 2);
    char buf[32]{};
    if (gray_mode) {
        buf[0] = buf[2] = buf[4] = delta_color[0];
        buf[1] = buf[3] = buf[5] = delta_color[1];
    } else {
        std::size_t n = std::min(delta_color.size(), sizeof(buf) - 1);
        std::memcpy(buf, delta_color.data(), n);
    }
    unsigned d = 0;
    std::sscanf(buf, "%x", &d);
    int tol = static_cast<int>((1.0 - sim) * 255.0);
    dr = tol + static_cast<int>((d >> 16) & 0xFF);
    dg = tol + static_cast<int>((d >> 8) & 0xFF);
    db = tol + static_cast<int>(d & 0xFF);
}

static void parse_delta_only(std::string_view delta_color, bool& gray_mode, int& dr, int& dg, int& db) {
    parse_delta_color(delta_color, 1.0, gray_mode, dr, dg, db);
}

// Wildcard matcher (* and ?) case-insensitive for MatchPicName
static bool wildcard_match_ci(const wchar_t* text, const wchar_t* pat) {
    const wchar_t* star = nullptr;
    const wchar_t* ss = text;
    while (*text) {
        if (*pat == L'?' || towlower(*pat) == towlower(*text)) {
            ++pat; ++text;
        } else if (*pat == L'*') {
            star = pat++; ss = text;
        } else if (star) {
            pat = star + 1; text = ++ss;
        } else {
            return false;
        }
    }
    while (*pat == L'*') ++pat;
    return *pat == 0;
}

} // namespace

// ---- Picture Loading & Cache ----
bool MachineVision::LoadPictureCached(std::string_view pic_spec, bool is_mem, ImageBGRA& out) {
    if (is_mem) {
        std::string tmp(pic_spec);
        unsigned long long a64 = 0, s64 = 0;
        if (std::sscanf(tmp.c_str(), "%llu,%llu", &a64, &s64) != 2) return false;
        if (a64 == 0 || s64 < 54) return false;
        const std::uint8_t* ptr = nullptr;
        if (a64 <= 0xFFFFFFFFull) {
            ptr = ResolveBufferPtr(static_cast<std::int32_t>(a64), static_cast<std::size_t>(s64));
        } else {
            ptr = reinterpret_cast<const std::uint8_t*>(static_cast<std::uintptr_t>(a64));
        }
        if (!ptr) return false;
        std::size_t sz = static_cast<std::size_t>(s64);
        if (is_encrypted_res(ptr, sz)) {
            std::vector<std::uint8_t> dec(ptr, ptr + sz);
            std::size_t off = 0, dlen = 0;
            if (!decrypt_res(dec, pic_pwd_, off, dlen)) return false;
            return load_bmp_from_memory(dec.data() + off, dlen, out);
        }
        return load_bmp_from_memory(ptr, sz, out);
    }

    // Check cache first (supports both named LoadPicByte entries and file path entries)
    std::wstring wspec = str_to_wide(pic_spec);
    std::wstring wpath = ResolvePath(pic_spec);
    {
        std::lock_guard<std::mutex> lk(pic_mutex_);
        auto it_named = pic_cache_.find(wspec);
        if (it_named != pic_cache_.end()) {
            out = it_named->second;
            return true;
        }
        if (pic_cache_enabled_) {
            auto it = pic_cache_.find(wpath);
            if (it != pic_cache_.end()) {
                out = it->second;
                return true;
            }
        }
    }

    HANDLE hf = CreateFileW(wpath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER li{};
    if (!GetFileSizeEx(hf, &li) || li.QuadPart <= 0 || li.QuadPart > 256LL * 1024 * 1024) {
        CloseHandle(hf);
        return false;
    }
    std::vector<std::uint8_t> raw(static_cast<std::size_t>(li.QuadPart));
    DWORD read = 0;
    BOOL ok = ::ReadFile(hf, raw.data(), static_cast<DWORD>(raw.size()), &read, nullptr);
    CloseHandle(hf);
    if (!ok || read != raw.size()) return false;

    const std::uint8_t* p = raw.data();
    std::size_t len = raw.size();
    if (is_encrypted_res(p, len)) {
        std::size_t off = 0, dlen = 0;
        if (!decrypt_res(raw, pic_pwd_, off, dlen)) return false;
        p = raw.data() + off;
        len = dlen;
    }

    if (!load_bmp_from_memory(p, len, out)) return false;

    if (pic_cache_enabled_) {
        std::lock_guard<std::mutex> lk(pic_mutex_);
        pic_cache_[wpath] = out;
    }
    return true;
}

static int find_pic_impl(MachineVision& self, int x1, int y1, int x2, int y2,
                         std::string_view pic_spec, std::string_view delta_color,
                         double sim, int dir, bool is_mem, bool find_all, bool with_name,
                         bool mt_en, int mt_limit, int mt_count,
                         int& out_x, int& out_y, std::string& out_ex, std::string* out_first_name = nullptr) {
    out_x = -1; out_y = -1; out_ex.clear();
    if (out_first_name) out_first_name->clear();
    if (sim < 0.1 || sim > 1.0 || dir < 0 || dir > 3) return -1;
    auto names = split_pipe(pic_spec);
    if (names.empty()) return -1;

    ImageBGRA scr; int ox = 0, oy = 0;
    if (!self.CaptureRegion(x1, y1, x2, y2, scr, ox, oy)) return -1;

    bool gray = false;
    int dr = 0, dg = 0, db = 0;
    parse_delta_color(delta_color, sim, gray, dr, dg, db);
    if (gray) scr.to_gray_inplace();
    else scr.clear_alpha();

    int n = static_cast<int>(names.size());
    bool use_mt = (mt_en && mt_limit > 0 && n >= mt_limit && n > 1);
    int nthreads = 1;
    if (use_mt) {
        int hw = static_cast<int>(std::thread::hardware_concurrency());
        if (hw <= 0) hw = 4;
        nthreads = std::min(n, hw);
        if (mt_count > 0) nthreads = std::min(nthreads, mt_count);
        nthreads = std::clamp(nthreads, 1, 64);
    }

    if (nthreads == 1) {
        for (int i = 0; i < n; ++i) {
            ImageBGRA raw;
            if (!self.LoadPictureCached(names[i], is_mem, raw)) continue;
            PreparedTemplate pt = prepare_template(raw, gray);
            std::vector<std::pair<int, int>> hits;
            if (search_one_pic(scr, pt, dr, dg, db, dir, hits, find_all)) {
                if (!find_all) {
                    out_x = ox + hits[0].first;
                    out_y = oy + hits[0].second;
                    if (out_first_name) *out_first_name = names[i];
                    return i;
                }
                for (const auto& [hx, hy] : hits) {
                    if (!out_ex.empty()) out_ex.push_back('|');
                    if (with_name) out_ex += names[i];
                    else out_ex += std::to_string(i);
                    out_ex += "," + std::to_string(ox + hx) + "," + std::to_string(oy + hy);
                }
            }
        }
        return find_all ? (out_ex.empty() ? 0 : 1) : -1;
    }

    struct SliceResult {
        int found_idx = -1;
        int fx = -1, fy = -1;
        std::vector<std::tuple<int, int, int>> all_hits;
    };
    std::vector<SliceResult> results(nthreads);
    std::atomic<bool> stop{false};
    std::vector<std::thread> threads;
    threads.reserve(nthreads);
    int per = n / nthreads;
    for (int t = 0; t < nthreads; ++t) {
        int beg = t * per;
        int end = (t == nthreads - 1) ? n : (beg + per);
        threads.emplace_back([&, t, beg, end]() {
            for (int i = beg; i < end; ++i) {
                if (!find_all && stop.load(std::memory_order_relaxed)) break;
                ImageBGRA raw;
                if (!self.LoadPictureCached(names[i], is_mem, raw)) continue;
                PreparedTemplate pt = prepare_template(raw, gray);
                std::vector<std::pair<int, int>> hits;
                if (search_one_pic(scr, pt, dr, dg, db, dir, hits, find_all, find_all ? nullptr : &stop)) {
                    if (!find_all) {
                        results[t].found_idx = i;
                        results[t].fx = ox + hits[0].first;
                        results[t].fy = oy + hits[0].second;
                        stop.store(true, std::memory_order_relaxed);
                        break;
                    }
                    for (const auto& [hx, hy] : hits) {
                        results[t].all_hits.emplace_back(i, ox + hx, oy + hy);
                    }
                }
            }
        });
    }
    for (auto& th : threads) th.join();

    if (!find_all) {
        for (const auto& r : results) {
            if (r.found_idx >= 0) {
                out_x = r.fx; out_y = r.fy;
                if (out_first_name) *out_first_name = names[r.found_idx];
                return r.found_idx;
            }
        }
        return -1;
    }
    for (const auto& r : results) {
        for (const auto& [idx, hx, hy] : r.all_hits) {
            if (!out_ex.empty()) out_ex.push_back('|');
            if (with_name) out_ex += names[idx];
            else out_ex += std::to_string(idx);
            out_ex += "," + std::to_string(hx) + "," + std::to_string(hy);
        }
    }
    return out_ex.empty() ? 0 : 1;
}

// FindPicSim：max_err = W*H - (sim*W*H/100 + 1)
static int find_pic_sim_impl(MachineVision& self, int x1, int y1, int x2, int y2,
                             std::string_view pic_spec, std::string_view delta_color,
                             int sim, int dir, bool is_mem, bool find_all,
                             int& out_x, int& out_y, std::string& out_ex) {
    out_x = -1; out_y = -1; out_ex.clear();
    if (sim < 0 || sim > 100 || dir < 0 || dir > 3) return -1;
    auto names = split_pipe(pic_spec);
    if (names.empty()) return -1;

    ImageBGRA scr; int ox = 0, oy = 0;
    if (!self.CaptureRegion(x1, y1, x2, y2, scr, ox, oy)) return -1;

    bool gray = false;
    int dr = 0, dg = 0, db = 0;
    parse_delta_only(delta_color, gray, dr, dg, db);
    if (gray) scr.to_gray_inplace();
    else scr.clear_alpha();

    std::uint32_t tol_u32 = static_cast<std::uint32_t>(std::min(255, std::max(0, db))) |
                            (static_cast<std::uint32_t>(std::min(255, std::max(0, dg))) << 8) |
                            (static_cast<std::uint32_t>(std::min(255, std::max(0, dr))) << 16) |
                            0xFF000000u;
    __m128i tol_v = _mm_set1_epi32(static_cast<int>(tol_u32));
    __m128i zero_v = _mm_setzero_si128();
    __m128i ones_v = _mm_set1_epi32(-1);
    static constexpr int kPop4[16] = {0,1,1,2,1,2,2,3,1,2,2,3,2,3,3,4};

    for (int idx = 0; idx < static_cast<int>(names.size()); ++idx) {
        ImageBGRA tpl;
        if (!self.LoadPictureCached(names[idx], is_mem, tpl)) continue;
        if (tpl.empty() || tpl.width > scr.width || tpl.height > scr.height) continue;
        if (gray) tpl.to_gray_inplace();
        else tpl.clear_alpha();

        const int W = tpl.width, H = tpl.height;
        const int area = W * H;
        const int max_err = std::max(0, area - (sim * area / 100 + 1));
        std::uint32_t c00 = tpl.row(0)[0];
        bool trans = (c00 == tpl.row(0)[W - 1] && c00 == tpl.row(H - 1)[0] && c00 == tpl.row(H - 1)[W - 1]);

        int max_x = scr.width - W, max_y = scr.height - H;
        int ys = (dir == 0 || dir == 2) ? 0 : max_y, ye = (ys == 0) ? max_y + 1 : -1, yst = (ys == 0) ? 1 : -1;
        int xs = (dir < 2) ? 0 : max_x, xe = (xs == 0) ? max_x + 1 : -1, xst = (xs == 0) ? 1 : -1;

        for (int y = ys; y != ye; y += yst) {
            for (int x = xs; x != xe; x += xst) {
                int err = 0;
                bool ok = true;
                if (!trans) {
                    for (int ty = 0; ty < H && ok; ++ty) {
                        const std::uint32_t* sr = scr.row(y + ty) + x;
                        const std::uint32_t* tr = tpl.row(ty);
                        int tx = 0;
                        for (; tx + 4 <= W; tx += 4) {
                            __m128i sp = _mm_loadu_si128(reinterpret_cast<const __m128i*>(sr + tx));
                            __m128i tp = _mm_loadu_si128(reinterpret_cast<const __m128i*>(tr + tx));
                            __m128i diff = _mm_or_si128(_mm_subs_epu8(sp, tp), _mm_subs_epu8(tp, sp));
                            __m128i ok_b = _mm_cmpeq_epi8(_mm_subs_epu8(diff, tol_v), zero_v);
                            int m = _mm_movemask_ps(_mm_castsi128_ps(_mm_cmpeq_epi32(ok_b, ones_v)));
                            err += kPop4[(~m) & 0xF];
                            if (err > max_err) { ok = false; break; }
                        }
                        if (!ok) break;
                        for (; tx < W; ++tx) {
                            if (!px_match(tr[tx], sr[tx], dr, dg, db)) {
                                if (++err > max_err) { ok = false; break; }
                            }
                        }
                    }
                } else {
                    for (int ty = 0; ty < H && ok; ++ty) {
                        const std::uint32_t* sr = scr.row(y + ty) + x;
                        const std::uint32_t* tr = tpl.row(ty);
                        for (int tx = 0; tx < W; ++tx) {
                            std::uint32_t tp = tr[tx];
                            if (tp != c00 && !px_match(tp, sr[tx], dr, dg, db)) {
                                if (++err > max_err) { ok = false; break; }
                            }
                        }
                    }
                }
                if (ok) {
                    if (!find_all) {
                        out_x = ox + x; out_y = oy + y;
                        return idx;
                    }
                    if (!out_ex.empty()) out_ex.push_back('|');
                    out_ex += std::to_string(idx) + "," + std::to_string(sim) + "," +
                              std::to_string(ox + x) + "," + std::to_string(oy + y);
                    // Prevent overlapping duplicate explosions if buffer already large
                    if (out_ex.size() > 60000) return 1;
                }
            }
        }
    }
    return find_all ? (out_ex.empty() ? 0 : 1) : -1;
}

// ---- Public FindPic APIs ----
std::int32_t MachineVision::FindPic(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                    std::string_view pic_name, std::string_view delta_color,
                                    double sim, std::int32_t dir, std::int32_t& x, std::int32_t& y) {
    std::string dummy;
    int rx = -1, ry = -1;
    int idx = find_pic_impl(*this, x1, y1, x2, y2, pic_name, delta_color, sim, dir, false, false, false,
                            findpic_mt_enabled_, findpic_mt_limit_, findpic_mt_count_, rx, ry, dummy);
    x = rx; y = ry;
    return idx;
}

std::string MachineVision::FindPicE(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                    std::string_view pic_name, std::string_view delta_color,
                                    double sim, std::int32_t dir) {
    std::int32_t x = -1, y = -1;
    std::int32_t idx = FindPic(x1, y1, x2, y2, pic_name, delta_color, sim, dir, x, y);
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%d|%d|%d", idx, x, y);
    return buf;
}

std::string MachineVision::FindPicEx(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                     std::string_view pic_name, std::string_view delta_color,
                                     double sim, std::int32_t dir) {
    int x = -1, y = -1;
    std::string out;
    find_pic_impl(*this, x1, y1, x2, y2, pic_name, delta_color, sim, dir, false, true, false,
                  findpic_mt_enabled_, findpic_mt_limit_, findpic_mt_count_, x, y, out);
    return out;
}

std::string MachineVision::FindPicS(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                    std::string_view pic_name, std::string_view delta_color,
                                    double sim, std::int32_t dir, std::int32_t& x, std::int32_t& y) {
    int rx = -1, ry = -1;
    std::string dummy, found_name;
    find_pic_impl(*this, x1, y1, x2, y2, pic_name, delta_color, sim, dir, false, false, false,
                  findpic_mt_enabled_, findpic_mt_limit_, findpic_mt_count_, rx, ry, dummy, &found_name);
    x = rx; y = ry;
    return found_name;
}

std::string MachineVision::FindPicExS(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                      std::string_view pic_name, std::string_view delta_color,
                                      double sim, std::int32_t dir) {
    int x = -1, y = -1;
    std::string out;
    find_pic_impl(*this, x1, y1, x2, y2, pic_name, delta_color, sim, dir, false, true, true,
                  findpic_mt_enabled_, findpic_mt_limit_, findpic_mt_count_, x, y, out);
    return out;
}

std::int32_t MachineVision::FindPicMem(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                       std::string_view pic_info, std::string_view delta_color,
                                       double sim, std::int32_t dir, std::int32_t& x, std::int32_t& y) {
    std::string dummy;
    int rx = -1, ry = -1;
    int idx = find_pic_impl(*this, x1, y1, x2, y2, pic_info, delta_color, sim, dir, true, false, false,
                            findpic_mt_enabled_, findpic_mt_limit_, findpic_mt_count_, rx, ry, dummy);
    x = rx; y = ry;
    return idx;
}

std::string MachineVision::FindPicMemE(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                       std::string_view pic_info, std::string_view delta_color,
                                       double sim, std::int32_t dir) {
    std::int32_t x = -1, y = -1;
    std::int32_t idx = FindPicMem(x1, y1, x2, y2, pic_info, delta_color, sim, dir, x, y);
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%d|%d|%d", idx, x, y);
    return buf;
}

std::string MachineVision::FindPicMemEx(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                        std::string_view pic_info, std::string_view delta_color,
                                        double sim, std::int32_t dir) {
    int x = -1, y = -1;
    std::string out;
    find_pic_impl(*this, x1, y1, x2, y2, pic_info, delta_color, sim, dir, true, true, false,
                  findpic_mt_enabled_, findpic_mt_limit_, findpic_mt_count_, x, y, out);
    return out;
}

// ---- Public FindPicSim APIs ----
std::int32_t MachineVision::FindPicSim(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                       std::string_view pic_name, std::string_view delta_color,
                                       std::int32_t sim, std::int32_t dir, std::int32_t& x, std::int32_t& y) {
    int rx = -1, ry = -1;
    std::string dummy;
    int idx = find_pic_sim_impl(*this, x1, y1, x2, y2, pic_name, delta_color, sim, dir, false, false, rx, ry, dummy);
    x = rx; y = ry;
    return idx;
}

std::string MachineVision::FindPicSimE(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                       std::string_view pic_name, std::string_view delta_color,
                                       std::int32_t sim, std::int32_t dir) {
    std::int32_t x = -1, y = -1;
    std::int32_t idx = FindPicSim(x1, y1, x2, y2, pic_name, delta_color, sim, dir, x, y);
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%d|%d|%d", idx, x, y);
    return buf;
}

std::string MachineVision::FindPicSimEx(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                        std::string_view pic_name, std::string_view delta_color,
                                        std::int32_t sim, std::int32_t dir) {
    int x = -1, y = -1;
    std::string out;
    find_pic_sim_impl(*this, x1, y1, x2, y2, pic_name, delta_color, sim, dir, false, true, x, y, out);
    return out;
}

std::int32_t MachineVision::FindPicSimMem(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                          std::string_view pic_info, std::string_view delta_color,
                                          std::int32_t sim, std::int32_t dir, std::int32_t& x, std::int32_t& y) {
    int rx = -1, ry = -1;
    std::string dummy;
    int idx = find_pic_sim_impl(*this, x1, y1, x2, y2, pic_info, delta_color, sim, dir, true, false, rx, ry, dummy);
    x = rx; y = ry;
    return idx;
}

std::string MachineVision::FindPicSimMemE(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                          std::string_view pic_info, std::string_view delta_color,
                                          std::int32_t sim, std::int32_t dir) {
    std::int32_t x = -1, y = -1;
    std::int32_t idx = FindPicSimMem(x1, y1, x2, y2, pic_info, delta_color, sim, dir, x, y);
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%d|%d|%d", idx, x, y);
    return buf;
}

std::string MachineVision::FindPicSimMemEx(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                           std::string_view pic_info, std::string_view delta_color,
                                           std::int32_t sim, std::int32_t dir) {
    int x = -1, y = -1;
    std::string out;
    find_pic_sim_impl(*this, x1, y1, x2, y2, pic_info, delta_color, sim, dir, true, true, x, y, out);
    return out;
}

// ---- Cache, Wildcard & Utility Methods ----
std::int32_t MachineVision::LoadPic(std::string_view pic_name) {
    auto names = split_pipe(pic_name);
    if (names.empty()) return 0;
    bool prev = pic_cache_enabled_;
    pic_cache_enabled_ = true;
    int ok = 1;
    for (const auto& n : names) {
        ImageBGRA img;
        if (!LoadPictureCached(n, false, img)) ok = 0;
    }
    pic_cache_enabled_ = prev;
    return ok;
}

std::int32_t MachineVision::LoadPicByte(std::int32_t addr, std::int32_t size, std::string_view name) {
    if (addr == 0 || size < 54 || name.empty()) return 0;
    const std::uint8_t* ptr = ResolveBufferPtr(addr, static_cast<std::size_t>(size));
    if (!ptr) return 0;
    ImageBGRA img;
    if (is_encrypted_res(ptr, static_cast<std::size_t>(size))) {
        std::vector<std::uint8_t> dec(ptr, ptr + size);
        std::size_t off = 0, dlen = 0;
        if (!decrypt_res(dec, pic_pwd_, off, dlen)) return 0;
        if (!load_bmp_from_memory(dec.data() + off, dlen, img)) return 0;
    } else {
        if (!load_bmp_from_memory(ptr, static_cast<std::size_t>(size), img)) return 0;
    }
    std::lock_guard<std::mutex> lk(pic_mutex_);
    pic_cache_[str_to_wide(name)] = std::move(img);
    return 1;
}

std::int32_t MachineVision::FreePic(std::string_view pic_name) {
    std::lock_guard<std::mutex> lk(pic_mutex_);
    if (pic_name.empty() || pic_name == "*.bmp" || pic_name == "*") {
        pic_cache_.clear();
        return 1;
    }
    auto names = split_pipe(pic_name);
    for (const auto& n : names) {
        pic_cache_.erase(str_to_wide(n));
        pic_cache_.erase(ResolvePath(n));
    }
    return 1;
}

std::string MachineVision::GetPicSize(std::string_view pic_name) {
    ImageBGRA img;
    if (!LoadPictureCached(pic_name, false, img)) return "0,0";
    return std::to_string(img.width) + "," + std::to_string(img.height);
}

std::string MachineVision::MatchPicName(std::string_view pic_name) {
    auto pats = split_pipe(pic_name);
    if (pats.empty()) return {};
    std::string out;
    auto append = [&](const std::string& s) {
        if (!out.empty()) out.push_back('|');
        out += s;
    };
    for (const auto& p : pats) {
        if (p.find('*') != std::string::npos || p.find('?') != std::string::npos) {
            std::wstring wp = str_to_wide(p);
            std::wstring search = ResolvePath("*.*");
            WIN32_FIND_DATAW fd{};
            HANDLE h = FindFirstFileW(search.c_str(), &fd);
            if (h != INVALID_HANDLE_VALUE) {
                do {
                    if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                        if (wildcard_match_ci(fd.cFileName, wp.c_str())) {
                            append(wide_to_utf8(fd.cFileName));
                        }
                    }
                } while (FindNextFileW(h, &fd));
                FindClose(h);
            }
        } else {
            append(p);
        }
    }
    return out;
}

std::string MachineVision::AppendPicAddr(std::string_view pic_info, std::int32_t addr, std::int32_t size) {
    char entry[64];
    std::snprintf(entry, sizeof(entry), "%u,%d", static_cast<unsigned>(addr), size);
    if (pic_info.empty()) return entry;
    std::string out(pic_info);
    out.push_back('|');
    out += entry;
    return out;
}

std::int32_t MachineVision::SetPicPwd(std::string_view pwd) { pic_pwd_.assign(pwd); return 1; }
std::int32_t MachineVision::EnablePicCache(std::int32_t en) {
    pic_cache_enabled_ = (en != 0);
    if (!pic_cache_enabled_) {
        std::lock_guard<std::mutex> lk(pic_mutex_);
        pic_cache_.clear();
    }
    return 1;
}
std::int32_t MachineVision::EnableFindPicMultithread(std::int32_t en) { findpic_mt_enabled_ = (en != 0); return 1; }
std::int32_t MachineVision::SetFindPicMultithreadCount(std::int32_t count) { findpic_mt_count_ = std::max(0, count); return 1; }
std::int32_t MachineVision::SetFindPicMultithreadLimit(std::int32_t limit) { findpic_mt_limit_ = std::max(0, limit); return 1; }

} // namespace mv
