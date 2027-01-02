#include "library.hpp"
#include "commobj_internal.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <vector>

namespace edk_lib::commobj_lib {

namespace {

namespace abi = edk::abi;
using namespace commobj_detail;

// ============================================================================
// Trim & Fullwidth/Halfwidth Space Helpers (ONLY ASCII ' ' + fullwidth space!)
// ============================================================================
[[nodiscard]] bool is_fullwidth_space_at(const std::uint8_t* p, std::size_t rem, bool utf8) noexcept {
    if (utf8) {
        return rem >= 3u && p[0] == 0xE3u && p[1] == 0x80u && p[2] == 0x80u;
    }
    return rem >= 2u && p[0] == 0xA1u && p[1] == 0xA1u;
}

[[nodiscard]] std::size_t bounded_strlen(const char* s, std::size_t max_len) noexcept {
    if (s == nullptr || max_len == 0u) {
        return 0u;
    }
    const void* nul = std::memchr(s, '\0', max_len);
    if (nul == nullptr) {
        return max_len;
    }
    return static_cast<std::size_t>(static_cast<const char*>(nul) - s);
}

} // namespace

// ============================================================================
// RapidString Transform, Trim, File I/O & Memory Commands
// ============================================================================

void cmd_StrObj_UpperCase(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidStringObj>(args, argc);
    if (obj == nullptr || obj->len <= 0 || obj->data == nullptr) {
        return;
    }

    const std::int32_t raw_start = has_arg(args, argc, 1) ? args[1].m_int : 1;
    const std::int32_t idx = resolve_index(obj->len, adjust_e_pos(raw_start));
    if (idx < 0) {
        return;
    }
    const std::int32_t count = has_arg(args, argc, 2) ? args[2].m_int : obj->len;
    if (count <= 0) {
        return;
    }

    const std::size_t end = static_cast<std::size_t>((std::min)(obj->len - idx, count)) + static_cast<std::size_t>(idx);
    const bool utf8 = edk::os::is_utf8_runtime();
    std::size_t i = static_cast<std::size_t>(idx);
    while (i < end) {
        const std::uint8_t c = obj->data[i];
        if (!utf8 && c >= 0x80u && i + 1u < static_cast<std::size_t>(obj->len)) {
            i += 2u;
            continue;
        }
        if (c >= static_cast<std::uint8_t>('a') && c <= static_cast<std::uint8_t>('z')) {
            obj->data[i] = static_cast<std::uint8_t>(c - 32u);
        }
        ++i;
    }
    result->m_bool = 1;
}

void cmd_StrObj_LowerCase(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidStringObj>(args, argc);
    if (obj == nullptr || obj->len <= 0 || obj->data == nullptr) {
        return;
    }

    const std::int32_t raw_start = has_arg(args, argc, 1) ? args[1].m_int : 1;
    const std::int32_t idx = resolve_index(obj->len, adjust_e_pos(raw_start));
    if (idx < 0) {
        return;
    }
    const std::int32_t count = has_arg(args, argc, 2) ? args[2].m_int : obj->len;
    if (count <= 0) {
        return;
    }

    const std::size_t end = static_cast<std::size_t>((std::min)(obj->len - idx, count)) + static_cast<std::size_t>(idx);
    const bool utf8 = edk::os::is_utf8_runtime();
    std::size_t i = static_cast<std::size_t>(idx);
    while (i < end) {
        const std::uint8_t c = obj->data[i];
        if (!utf8 && c >= 0x80u && i + 1u < static_cast<std::size_t>(obj->len)) {
            i += 2u;
            continue;
        }
        if (c >= static_cast<std::uint8_t>('A') && c <= static_cast<std::uint8_t>('Z')) {
            obj->data[i] = static_cast<std::uint8_t>(c + 32u);
        }
        ++i;
    }
    result->m_bool = 1;
}

void cmd_StrObj_QJCase(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    try {
        auto* obj = get_self_obj<RapidStringObj>(args, argc);
        if (obj == nullptr) {
            return;
        }
        if (obj->len <= 0 || obj->data == nullptr) {
            result->m_bool = 1;
            return;
        }

        const auto src_len = static_cast<std::size_t>(obj->len);
        const bool utf8 = edk::os::is_utf8_runtime();
        std::vector<std::uint8_t> out;
        out.reserve(src_len * (utf8 ? 3u : 2u));

        if (utf8) {
            const std::string_view sv(reinterpret_cast<const char*>(obj->data), src_len);
            std::size_t pos = 0u;
            while (pos < sv.size()) {
                const auto b = static_cast<std::uint8_t>(sv[pos]);
                if (b == 0x20u) {
                    out.push_back(0xE3u);
                    out.push_back(0x80u);
                    out.push_back(0x80u);
                    ++pos;
                } else if (b >= 0x21u && b <= 0x7Eu) {
                    // U+FF01..U+FF5E (ALL ASCII 0x21..0x7E including '\', matching original commobj)
                    const char32_t cp = static_cast<char32_t>(b) + 0xFEE0u;
                    out.push_back(static_cast<std::uint8_t>(0xE0u | (cp >> 12)));
                    out.push_back(static_cast<std::uint8_t>(0x80u | ((cp >> 6) & 0x3Fu)));
                    out.push_back(static_cast<std::uint8_t>(0x80u | (cp & 0x3Fu)));
                    ++pos;
                } else {
                    const std::size_t w = edk::text::utf8_char_bytes(sv, pos);
                    out.insert(out.end(), obj->data + pos, obj->data + pos + w);
                    pos += w;
                }
            }
        } else {
            // GBK (CP936): ' ' -> 0xA1 0xA1; 0x21..0x7E -> 0xA3 (b | 0x80); >=0x80 pair preserved
            std::size_t i = 0u;
            while (i < src_len) {
                const std::uint8_t b = obj->data[i];
                if (b >= 0x80u) {
                    out.push_back(b);
                    if (i + 1u < src_len) {
                        out.push_back(obj->data[i + 1u]);
                        i += 2u;
                    } else {
                        ++i;
                    }
                } else if (b == 0x20u) {
                    out.push_back(0xA1u);
                    out.push_back(0xA1u);
                    ++i;
                } else if (b >= 0x21u && b <= 0x7Eu) {
                    out.push_back(0xA3u);
                    out.push_back(static_cast<std::uint8_t>(b | 0x80u));
                    ++i;
                } else {
                    out.push_back(b);
                    ++i;
                }
            }
        }

        result->m_bool = obj->assign_bytes(out.data(), out.size()) ? 1 : 0;
    } catch (...) {
        result->m_bool = 0;
    }
}

void cmd_StrObj_BJCase(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidStringObj>(args, argc);
    if (obj == nullptr) {
        return;
    }
    if (obj->len <= 0 || obj->data == nullptr) {
        result->m_bool = 1;
        return;
    }

    // Conversion always shrinks or stays same length -> strictly in-place, zero allocations!
    const auto src_len = static_cast<std::size_t>(obj->len);
    const bool utf8 = edk::os::is_utf8_runtime();
    std::size_t r = 0u;
    std::size_t w = 0u;

    if (utf8) {
        const std::string_view sv(reinterpret_cast<const char*>(obj->data), src_len);
        while (r < src_len) {
            const std::uint8_t b0 = obj->data[r];
            if (b0 < 0x80u) {
                obj->data[w++] = b0;
                ++r;
                continue;
            }
            if (b0 == 0xE3u && r + 2u < src_len && obj->data[r + 1u] == 0x80u && obj->data[r + 2u] == 0x80u) {
                obj->data[w++] = 0x20u;
                r += 3u;
                continue;
            }
            if (b0 == 0xEFu && r + 2u < src_len) {
                const std::uint8_t b1 = obj->data[r + 1u];
                const std::uint8_t b2 = obj->data[r + 2u];
                if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u) {
                    const char32_t cp =
                        (static_cast<char32_t>(b0 & 0x0Fu) << 12) |
                        (static_cast<char32_t>(b1 & 0x3Fu) << 6) |
                        static_cast<char32_t>(b2 & 0x3Fu);
                    if (cp >= 0xFF01u && cp <= 0xFF5Eu) {
                        obj->data[w++] = static_cast<std::uint8_t>(cp - 0xFEE0u);
                        r += 3u;
                        continue;
                    }
                }
            }
            const std::size_t cw = edk::text::utf8_char_bytes(sv, r);
            if (w != r) {
                std::memmove(obj->data + w, obj->data + r, cw);
            }
            w += cw;
            r += cw;
        }
    } else {
        // GBK (CP936): 0xA1 0xA1 -> ' '; 0xA3 0xA1..0xFE -> (b1 & 0x7F); other pairs preserved
        while (r < src_len) {
            const std::uint8_t b0 = obj->data[r];
            if (b0 >= 0x80u && r + 1u < src_len) {
                const std::uint8_t b1 = obj->data[r + 1u];
                if (b0 == 0xA1u && b1 == 0xA1u) {
                    obj->data[w++] = 0x20u;
                } else if (b0 == 0xA3u && b1 >= 0xA1u && b1 <= 0xFEu) {
                    obj->data[w++] = static_cast<std::uint8_t>(b1 & 0x7Fu);
                } else {
                    obj->data[w++] = b0;
                    obj->data[w++] = b1;
                }
                r += 2u;
            } else {
                obj->data[w++] = b0;
                ++r;
            }
        }
    }

    obj->len = static_cast<std::int32_t>(w);
    obj->data[w] = 0u;
    result->m_bool = 1;
}

void cmd_StrObj_TrimLeft(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidStringObj>(args, argc);
    if (obj == nullptr) {
        return;
    }
    if (obj->len <= 0 || obj->data == nullptr) {
        result->m_bool = 1;
        return;
    }

    const auto total = static_cast<std::size_t>(obj->len);
    const bool utf8 = edk::os::is_utf8_runtime();
    const std::size_t fw_len = utf8 ? 3u : 2u;
    std::size_t pos = 0u;
    while (pos < total) {
        if (obj->data[pos] == 0x20u) {
            ++pos;
        } else if (is_fullwidth_space_at(obj->data + pos, total - pos, utf8)) {
            pos += fw_len;
        } else {
            break;
        }
    }
    if (pos > 0u) {
        obj->erase_range(0, static_cast<std::int32_t>(pos));
    }
    result->m_bool = 1;
}

void cmd_StrObj_TrimRight(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidStringObj>(args, argc);
    if (obj == nullptr) {
        return;
    }
    if (obj->len <= 0 || obj->data == nullptr) {
        result->m_bool = 1;
        return;
    }

    const auto total = static_cast<std::size_t>(obj->len);
    const bool utf8 = edk::os::is_utf8_runtime();
    std::size_t end = total;

    if (utf8) {
        while (end > 0u) {
            if (obj->data[end - 1u] == 0x20u) {
                --end;
            } else if (end >= 3u && is_fullwidth_space_at(obj->data + end - 3u, 3u, true)) {
                end -= 3u;
            } else {
                break;
            }
        }
    } else {
        // Scan forward to track last non-space char boundary (GBK trail byte can be 0xA1).
        std::size_t i = 0u;
        std::size_t last_non_space = 0u;
        while (i < total) {
            if (obj->data[i] == 0x20u) {
                ++i;
            } else if (is_fullwidth_space_at(obj->data + i, total - i, false)) {
                i += 2u;
            } else if (obj->data[i] >= 0x80u && i + 1u < total) {
                i += 2u;
                last_non_space = i;
            } else {
                ++i;
                last_non_space = i;
            }
        }
        end = last_non_space;
    }

    obj->len = static_cast<std::int32_t>(end);
    obj->data[end] = 0u;
    result->m_bool = 1;
}

void cmd_StrObj_Trim(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidStringObj>(args, argc);
    if (obj == nullptr) {
        return;
    }
    if (obj->len <= 0 || obj->data == nullptr) {
        result->m_bool = 1;
        return;
    }

    cmd_StrObj_TrimRight(result, argc, args);
    if (result->m_bool != 0) {
        cmd_StrObj_TrimLeft(result, argc, args);
    }
}

void cmd_StrObj_TrimAll(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidStringObj>(args, argc);
    if (obj == nullptr) {
        return;
    }
    if (obj->len <= 0 || obj->data == nullptr) {
        result->m_bool = 1;
        return;
    }

    const auto total = static_cast<std::size_t>(obj->len);
    const bool utf8 = edk::os::is_utf8_runtime();
    std::size_t r = 0u;
    std::size_t w = 0u;

    if (utf8) {
        while (r < total) {
            if (obj->data[r] == 0x20u) {
                ++r;
            } else if (is_fullwidth_space_at(obj->data + r, total - r, true)) {
                r += 3u;
            } else {
                obj->data[w++] = obj->data[r++];
            }
        }
    } else {
        while (r < total) {
            const std::uint8_t b = obj->data[r];
            if (b == 0x20u) {
                ++r;
            } else if (is_fullwidth_space_at(obj->data + r, total - r, false)) {
                r += 2u;
            } else if (b >= 0x80u && r + 1u < total) {
                obj->data[w++] = b;
                obj->data[w++] = obj->data[r + 1u];
                r += 2u;
            } else {
                obj->data[w++] = b;
                ++r;
            }
        }
    }

    obj->len = static_cast<std::int32_t>(w);
    obj->data[w] = 0u;
    result->m_bool = 1;
}

void cmd_StrObj_ReadFromFile(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    try {
        auto* obj = get_self_obj<RapidStringObj>(args, argc);
        if (obj == nullptr || !has_arg(args, argc, 1)) {
            return;
        }
        result->m_bool = read_from_file_impl(*obj, args[1].m_pText) ? 1 : 0;
    } catch (...) {
        result->m_bool = 0;
    }
}

void cmd_StrObj_WriteToFile(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    try {
        const auto* obj = get_self_obj<RapidStringObj>(args, argc);
        if (obj == nullptr || !has_arg(args, argc, 1)) {
            return;
        }
        result->m_bool = write_to_file_impl(*obj, args[1].m_pText) ? 1 : 0;
    } catch (...) {
        result->m_bool = 0;
    }
}

void cmd_StrObj_GetBuffer(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_uintptr = 0u;
    auto* obj = get_self_obj<RapidStringObj>(args, argc);
    if (obj == nullptr) {
        return;
    }

    const std::int32_t req = has_arg(args, argc, 1) ? args[1].m_int : obj->len;
    if (req < 0) {
        return;
    }
    if (!obj->ensure_capacity(static_cast<std::size_t>(req), true)) {
        return;
    }
    result->m_uintptr = reinterpret_cast<std::uintptr_t>(obj->data);
}

void cmd_StrObj_ReleaseBuffer(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidStringObj>(args, argc);
    if (obj == nullptr) {
        return;
    }
    if (obj->data == nullptr) {
        obj->len = 0;
    } else {
        obj->data[obj->cap] = 0u;
        obj->len = static_cast<std::int32_t>(
            bounded_strlen(reinterpret_cast<const char*>(obj->data), obj->cap));
    }
    result->m_bool = 1;
}

void cmd_StrObj_SetMemLength(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidStringObj>(args, argc);
    if (obj == nullptr) {
        return;
    }
    const std::int32_t new_min = has_arg(args, argc, 1) ? args[1].m_int : obj->min_mem_len;
    const std::int32_t new_max = has_arg(args, argc, 2) ? args[2].m_int : obj->max_mem_len;
    result->m_bool = obj->set_mem_length(new_min, new_max) ? 1 : 0;
}

void cmd_StrObj_SetMemGrowSize(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidStringObj>(args, argc);
    if (obj == nullptr || argc < 2) {
        return;
    }
    result->m_bool = obj->set_grow_size(args[1].m_int) ? 1 : 0;
}

} // namespace edk_lib::commobj_lib
