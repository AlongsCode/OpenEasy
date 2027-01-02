#pragma once

#include <cstddef>
#include <cstdint>

namespace easycore_ide::core::pinyin_data {

inline constexpr uint32_t kMinCnCharUnicode = 0x4E00u;
inline constexpr uint32_t kMaxCnCharUnicode = 0x9FA5u;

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

extern const char* const kPinYinSm[];
extern const size_t      kPinYinSmCount;
extern const char* const kPinYinYm[];
extern const size_t      kPinYinYmCount;

extern const HanZiInfo all_pinyin[];
extern const size_t    all_pinyin_count;

extern const PinYin2 s_pinyin2[];
extern const size_t  s_pinyin2_count;
extern const PinYin3 s_pinyin3[];
extern const size_t  s_pinyin3_count;
extern const PinYin4 s_pinyin4[];
extern const size_t  s_pinyin4_count;
extern const PinYin5 s_pinyin5[];
extern const size_t  s_pinyin5_count;
extern const PinYin6 s_pinyin6[];
extern const size_t  s_pinyin6_count;
extern const PinYin7 s_pinyin7[];
extern const size_t  s_pinyin7_count;
extern const PinYin8 s_pinyin8[];
extern const size_t  s_pinyin8_count;

const PinYin* lookup_hanzi_pinyins(uint32_t cp, uint8_t& out_count) noexcept;

} // namespace easycore_ide::core::pinyin_data
