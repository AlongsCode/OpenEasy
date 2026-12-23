#include "convert.hpp"
#include <array>
#include <cstdint>
namespace cncnv {
namespace {
using Byte = std::uint8_t;
using Word = std::uint16_t;
constexpr Byte big5Gbk[] = {
#include "big5Gbk.inc"
};
constexpr Byte gbkBig5[] = {
#include "gbkBig5.inc"
};
constexpr Byte gbkSimplified[] = {
#include "gbkSimplified.inc"
};
constexpr Byte gbkTraditional[] = {
#include "gbkTraditional.inc"
};
constexpr Byte sjisTable[] = {
#include "sjisTable.inc"
};
static inline Word readPair(const Byte *bytes) {
    return Word(bytes[0] | (bytes[1] << 8));
}

static inline void writePair(Byte *bytes, Word code) {
    bytes[0] = Byte(code);
    bytes[1] = Byte(code >> 8);
}

static int gbkIndex(int lead, int trail) {
    if (lead < 0x81 || lead > 0xfe)
        return -1;
    int row = (lead - 0x81) * 190;
    if (trail >= 0x40 && trail <= 0x7e)
        return row + trail - 0x40;
    if (trail >= 0x80 && trail <= 0xfe)
        return row + trail - 0x41;
    return -1;
}

static int big5Index(int lead, int trail) {
    if (lead < 0xa0 || lead > 0xfe)
        return -1;
    int row = (lead - 0xa0) * 157;
    if (trail >= 0x40 && trail <= 0x7e)
        return row + trail - 0x40;
    if (trail >= 0xa1 && trail <= 0xfe)
        return row + trail - 0x62;
    return -1;
}

static void convertChinese(Byte *text, const Byte *table, bool big5) {
    while (*text) {
        if (*text < 0x80) {
            ++text;
            continue;
        }
        if (!text[1])
            break;
        int index = big5 ? big5Index(text[0], text[1]) : gbkIndex(text[0], text[1]);
        if (index >= 0)
            writePair(text, readPair(table + index * 2));
        text += 2;
    }
}

struct Pair {
    Word from, to;
};
static constexpr Pair fixedSjis[] = {{0x4581, 0xa2a1}, {0x4181, 0xaca3}, {0x8d81, 0xa2a3}, {0x4081, 0xa0a3},
                                     {0x4c97, 0xd0d3}, {0x7581, 0xb0a1}, {0x7681, 0xb1a1}, {0xe391, 0xfab4}};
static constexpr Pair variants[] = {
    {0xe2ce, 0xd285}, {0xc785, 0xd285}, {0xa7b2, 0x5ce3}, {0x8fc0, 0x5ce3}, {0xbdb2, 0x699a}, {0xe9b2, 0xcb96},
    {0xa7bb, 0xf591}, {0xf491, 0xf591}, {0xa7bc, 0xaa8a}, {0xf8be, 0x7ebd}, {0x5ebd, 0x7ebd}, {0xcabf, 0x669c},
    {0xa6c0, 0x7997}, {0xfac0, 0xb795}, {0x769a, 0xb795}, {0xadc1, 0x60e6}, {0xa0e7, 0x60e6}, {0xbfc3, 0xb09a},
    {0xf4c6, 0x9986}, {0xa286, 0x9986}, {0xa6c9, 0xfb92}, {0xe6c9, 0x689c}, {0xddca, 0x6caf}, {0xb5cb, 0x68d5},
    {0x66d5, 0x68d5}, {0xeacb, 0x729a}, {0x719a, 0x729a}, {0xcccd, 0xd785}, {0xdbce, 0x419b}, {0xe9d3, 0xd88a},
    {0xca8a, 0xd88a}, {0xb5d4, 0x46bf}, {0x89be, 0x46bf}, {0xb5d6, 0x8e82}, {0xdad6, 0x5cd0}, {0x8ab1, 0x5cd0}};

static Word toSjis(const Byte *text) {
    Word value = readPair(text);
    for (const auto &entry : fixedSjis)
        if (entry.to == value)
            return entry.from;
    for (const auto &entry : variants) {
        if (entry.from == value) {
            value = entry.to;
            break;
        }
    }
    // 原表中的重复映射取首次出现的位置。
    static const auto reverse_sjis = [] {
        std::array<Word, 65536> result{};
        for (size_t i = 0; i < sizeof(sjisTable) / 2; ++i) {
            const Word target = readPair(sjisTable + 2 * i);
            if (result[target])
                continue;
            const int lead = int(i / 188) + 0x81, trail = int(i % 188) + 0x40;
            result[target] = Word((lead + (lead >= 0xa0 ? 0x40 : 0)) | ((trail + (trail >= 0x7f)) << 8));
        }
        return result;
    }();
    for (int attempt = 0; attempt != 2; ++attempt) {
        if (auto mapped = reverse_sjis[value])
            return mapped;
        int index = gbkIndex(text[0], text[1]);
        if (index < 0)
            break;
        Word traditional = readPair(gbkTraditional + 2 * index);
        if (traditional == value)
            break;
        value = traditional;
    }
    return 0x3f3f;
}

static Word fromSjis(const Byte *text) {
    Word value = readPair(text);
    for (const auto &entry : fixedSjis)
        if (entry.from == value)
            return entry.to;
    int lead = text[0] - (text[0] >= 0xe0 ? 0x40 : 0);
    int trail = text[1] - (text[1] > 0x7f);
    return readPair(sjisTable + 2 * (188 * (lead - 0x81) + trail - 0x40));
}

static int convert_buffer(Byte *text, int mode) {
    if (mode < 1 || mode > 7)
        return 0;
    if (!text)
        return 1;
    if (mode <= 5) {
        if (mode == 2 || mode == 5)
            convertChinese(text, big5Gbk, true);
        if (mode != 2)
            convertChinese(text, mode == 1 ? gbkBig5 : mode == 4 ? gbkTraditional : gbkSimplified, false);
        return 1;
    }
    while (*text) {
        int lead = text[0];
        if (lead < 0x80) {
            ++text;
            continue;
        }
        int trail = text[1];
        if (!trail)
            break;
        if (mode == 7 && ((lead < 0x81 || (lead > 0x9f && lead < 0xe0) || lead > 0xfc) ||
                          (trail < 0x40 || trail == 0x7f || trail > 0xfc))) {
            *text++ = '?';
            continue;
        }
        writePair(text, mode == 7 ? fromSjis(text) : toSjis(text));
        text += 2;
    }
    return 1;
}

} // namespace
std::string convert(std::string_view input, int mode) {
    std::string result(input);
    if (!result.empty())
        convert_buffer(reinterpret_cast<Byte *>(result.data()), mode);
    return result;
}
} // namespace cncnv
