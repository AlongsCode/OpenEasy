#pragma once

#include <charconv>
#include <cstdint>
#include <string_view>

// Smaller literals keep the original number token and its numeric semantics.
inline bool EplParseWideUnsignedLiteral(std::string_view text, std::uint64_t &value) {
    if (text.empty())
        return false;
    const char *end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, value);
    return parsed.ptr == end && parsed.ec == std::errc{} && value > (1ull << 53);
}
