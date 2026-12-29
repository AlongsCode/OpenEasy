#include "ide_core/ide_text_utils.hpp"

#include <eobjparse/text.hpp>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>

namespace easycore_ide::core {
namespace {

void append_utf8_cp(std::string& out, uint32_t cp) {
    if (cp == 0u) return;
    if (cp < 0x80u) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800u) {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp < 0x10000u) {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0x10FFFFu) {
        out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else {
        out.append("\xEF\xBF\xBD"); // U+FFFD
    }
}

bool is_valid_utf8_bytes(std::string_view s, bool reject_c1_and_nul) noexcept {
    size_t i = 0;
    const size_t n = s.size();
    while (i < n) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80u) {
            if (reject_c1_and_nul && c == 0u) return false;
            ++i;
            continue;
        }
        size_t need = 0;
        uint32_t cp = 0;
        uint32_t min_cp = 0;
        if ((c & 0xE0u) == 0xC0u) {
            need = 1;
            cp = c & 0x1Fu;
            min_cp = 0x80u;
        } else if ((c & 0xF0u) == 0xE0u) {
            need = 2;
            cp = c & 0x0Fu;
            min_cp = 0x800u;
        } else if ((c & 0xF8u) == 0xF0u) {
            need = 3;
            cp = c & 0x07u;
            min_cp = 0x10000u;
        } else {
            return false;
        }
        if (i + need >= n) return false;
        for (size_t k = 1; k <= need; ++k) {
            const unsigned char cc = static_cast<unsigned char>(s[i + k]);
            if ((cc & 0xC0u) != 0x80u) return false;
            cp = (cp << 6) | (cc & 0x3Fu);
        }
        if (cp < min_cp || cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) return false;
        if (reject_c1_and_nul && cp >= 0x80u && cp <= 0x9Fu) return false;
        i += need + 1;
    }
    return true;
}

uint16_t read_u16(std::string_view raw, size_t off, bool le) noexcept {
    const uint16_t b0 = static_cast<unsigned char>(raw[off]);
    const uint16_t b1 = static_cast<unsigned char>(raw[off + 1]);
    return le ? static_cast<uint16_t>(b0 | (b1 << 8))
              : static_cast<uint16_t>((b0 << 8) | b1);
}

uint32_t read_u32(std::string_view raw, size_t off, bool le) noexcept {
    const uint32_t b0 = static_cast<unsigned char>(raw[off]);
    const uint32_t b1 = static_cast<unsigned char>(raw[off + 1]);
    const uint32_t b2 = static_cast<unsigned char>(raw[off + 2]);
    const uint32_t b3 = static_cast<unsigned char>(raw[off + 3]);
    return le ? (b0 | (b1 << 8) | (b2 << 16) | (b3 << 24))
              : ((b0 << 24) | (b1 << 16) | (b2 << 8) | b3);
}

bool is_plausible_utf32_payload(std::string_view payload, bool le) noexcept {
    if ((payload.size() % 4u) != 0u) return false;
    const size_t limit = std::min<size_t>(payload.size(), 4096u);
    for (size_t i = 0; i + 3u < limit; i += 4u) {
        const uint32_t cp = read_u32(payload, i, le);
        if (cp == 0u || cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) return false;
    }
    return true;
}

std::string decode_utf32_payload(std::string_view payload, bool le) {
    std::string utf8;
    utf8.reserve(payload.size());
    for (size_t i = 0; i + 3u < payload.size(); i += 4u) {
        const uint32_t cp = read_u32(payload, i, le);
        if (cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) {
            utf8.append("\xEF\xBF\xBD");
        } else {
            append_utf8_cp(utf8, cp);
        }
    }
    return utf8;
}

bool is_plausible_utf16_payload(std::string_view payload, bool le) noexcept {
    if (payload.empty() || (payload.size() % 2u) != 0u) return false;
    const size_t limit = std::min<size_t>(payload.size(), 8192u) & ~size_t{1};
    for (size_t i = 0; i + 1u < limit; i += 2u) {
        const uint16_t u1 = read_u16(payload, i, le);
        if (u1 == 0u) return false;
        if (u1 >= 0xDC00u && u1 <= 0xDFFFu) return false; // 孤立低代理
        if (u1 >= 0xD800u && u1 <= 0xDBFFu) {
            if (i + 3u >= limit) {
                if (i + 3u >= payload.size()) return false;
            }
            const uint16_t u2 = read_u16(payload, i + 2u, le);
            if (u2 < 0xDC00u || u2 > 0xDFFFu) return false;
            i += 2u;
            continue;
        }
        if (u1 < 0x20u && u1 != '\t' && u1 != '\n' && u1 != '\r' && u1 != '\f' && u1 != '\v') {
            return false;
        }
    }
    return true;
}

std::string decode_utf16_payload(std::string_view payload, bool le) {
    std::string utf8;
    utf8.reserve(payload.size());
    for (size_t i = 0; i + 1u < payload.size(); i += 2u) {
        const uint16_t u1 = read_u16(payload, i, le);
        uint32_t cp = u1;
        if (u1 >= 0xD800u && u1 <= 0xDBFFu && i + 3u < payload.size()) {
            const uint16_t u2 = read_u16(payload, i + 2u, le);
            if (u2 >= 0xDC00u && u2 <= 0xDFFFu) {
                cp = 0x10000u +
                     ((static_cast<uint32_t>(u1 - 0xD800u) << 10) | static_cast<uint32_t>(u2 - 0xDC00u));
                i += 2u;
            } else {
                cp = 0xFFFDu;
            }
        } else if (u1 >= 0xD800u && u1 <= 0xDFFFu) {
            cp = 0xFFFDu;
        }
        append_utf8_cp(utf8, cp);
    }
    return utf8;
}

std::string sanitize_and_normalize(std::string_view utf8) {
    std::string out;
    out.reserve(utf8.size());
    for (size_t i = 0; i < utf8.size(); ++i) {
        const char ch = utf8[i];
        if (ch == '\0') continue;
        if (ch == '\r') {
            if (i + 1 < utf8.size() && utf8[i + 1] == '\n') ++i;
            out.push_back('\n');
        } else {
            out.push_back(ch);
        }
    }
    return out;
}

// 拥有右值时原地规范化，省掉一份整文件副本。
std::string sanitize_and_normalize(std::string&& utf8) {
    size_t w = 0;
    for (size_t i = 0; i < utf8.size(); ++i) {
        const char ch = utf8[i];
        if (ch == '\0') continue;
        if (ch == '\r') {
            if (i + 1 < utf8.size() && utf8[i + 1] == '\n') ++i;
            utf8[w++] = '\n';
        } else {
            utf8[w++] = ch;
        }
    }
    utf8.resize(w);
    return std::move(utf8);
}

#ifdef _WIN32
bool try_decode_win32_codepage(UINT cp, DWORD flags, std::string_view raw, std::string& out_utf8) {
    if (raw.empty()) {
        out_utf8.clear();
        return true;
    }
    // 分块防御 > 2GB 溢出，同时正常文件单次转换保持多字节边界完整
    if (raw.size() > static_cast<size_t>(INT32_MAX / 2)) return false;
    const int src_len = static_cast<int>(raw.size());
    const int wlen = ::MultiByteToWideChar(cp, flags, raw.data(), src_len, nullptr, 0);
    if (wlen <= 0) return false;
    std::wstring wide(static_cast<size_t>(wlen), L'\0');
    if (::MultiByteToWideChar(cp, flags, raw.data(), src_len, wide.data(), wlen) != wlen) {
        return false;
    }
    const int ulen = ::WideCharToMultiByte(CP_UTF8, 0, wide.data(), wlen, nullptr, 0, nullptr, nullptr);
    if (ulen <= 0) return false;
    out_utf8.assign(static_cast<size_t>(ulen), '\0');
    if (::WideCharToMultiByte(CP_UTF8, 0, wide.data(), wlen, out_utf8.data(), ulen, nullptr, nullptr) != ulen) {
        out_utf8.clear();
        return false;
    }
    return true;
}
#endif

} // namespace

std::string decode_imported_text_file(std::string_view raw, std::string* out_encoding) {
    auto set_enc = [&](const char* name) {
        if (out_encoding != nullptr) *out_encoding = name;
    };

    if (raw.empty()) {
        set_enc("UTF-8");
        return {};
    }

    const unsigned char b0 = static_cast<unsigned char>(raw[0]);
    const unsigned char b1 = raw.size() >= 2u ? static_cast<unsigned char>(raw[1]) : 0u;
    const unsigned char b2 = raw.size() >= 3u ? static_cast<unsigned char>(raw[2]) : 0u;
    const unsigned char b3 = raw.size() >= 4u ? static_cast<unsigned char>(raw[3]) : 0u;

    // 1. UTF-32 BOM（必须在 UTF-16 LE BOM `FF FE` 之前检查，避免前缀冲突）
    if (raw.size() >= 4u && b0 == 0xFFu && b1 == 0xFEu && b2 == 0x00u && b3 == 0x00u &&
        is_plausible_utf32_payload(raw.substr(4), true)) {
        set_enc("UTF-32 LE BOM");
        return sanitize_and_normalize(decode_utf32_payload(raw.substr(4), true));
    }
    if (raw.size() >= 4u && b0 == 0x00u && b1 == 0x00u && b2 == 0xFEu && b3 == 0xFFu &&
        is_plausible_utf32_payload(raw.substr(4), false)) {
        set_enc("UTF-32 BE BOM");
        return sanitize_and_normalize(decode_utf32_payload(raw.substr(4), false));
    }

    // 2. UTF-8 BOM
    if (raw.size() >= 3u && b0 == 0xEFu && b1 == 0xBBu && b2 == 0xBFu) {
        const std::string_view body = raw.substr(3);
        if (is_valid_utf8_bytes(body, false)) {
            set_enc("UTF-8 BOM");
            return sanitize_and_normalize(body);
        }
    }

    // 3. UTF-16 LE / BE BOM
    if (raw.size() >= 2u && ((b0 == 0xFFu && b1 == 0xFEu) || (b0 == 0xFEu && b1 == 0xFFu))) {
        const bool le = (b0 == 0xFFu);
        set_enc(le ? "UTF-16 LE BOM" : "UTF-16 BE BOM");
        return sanitize_and_normalize(decode_utf16_payload(raw.substr(2), le));
    }

    // 4. 无 BOM UTF-16 LE / BE 启发式识别（仅在偶数长度且采样段出现 NUL 字节时触发）
    if (raw.size() >= 2u && (raw.size() % 2u) == 0u) {
        const size_t sample = std::min<size_t>(raw.size(), 4096u) & ~size_t{1};
        size_t even_nul = 0;
        size_t odd_nul = 0;
        size_t zero_u16 = 0;
        for (size_t i = 0; i < sample; i += 2u) {
            const bool e0 = (raw[i] == '\0');
            const bool o0 = (raw[i + 1] == '\0');
            if (e0) ++even_nul;
            if (o0) ++odd_nul;
            if (e0 && o0) ++zero_u16;
        }
        if ((even_nul + odd_nul) > 0u && zero_u16 == 0u) {
            const bool prefer_le = (odd_nul >= even_nul);
            if (is_plausible_utf16_payload(raw, prefer_le)) {
                set_enc(prefer_le ? "UTF-16 LE" : "UTF-16 BE");
                return sanitize_and_normalize(decode_utf16_payload(raw, prefer_le));
            }
            if (is_plausible_utf16_payload(raw, !prefer_le)) {
                set_enc(!prefer_le ? "UTF-16 LE" : "UTF-16 BE");
                return sanitize_and_normalize(decode_utf16_payload(raw, !prefer_le));
            }
        }
    }

    // 5. 纯 ASCII 或严格 UTF-8（剔除 C1 控制码避免部分 GBK 双字节误判为 UTF-8）
    if (is_valid_utf8_bytes(raw, true)) {
        set_enc("UTF-8");
        return sanitize_and_normalize(raw);
    }

    // 6. 东亚多字节代码页自动回退：GBK -> GB18030 -> Big5 -> Shift-JIS -> 宽松 GB18030/GBK
#ifdef _WIN32
    std::string decoded;
    if (try_decode_win32_codepage(936u, MB_ERR_INVALID_CHARS, raw, decoded)) {
        set_enc("GBK");
        return sanitize_and_normalize(std::move(decoded));
    }
    if (try_decode_win32_codepage(54936u, MB_ERR_INVALID_CHARS, raw, decoded)) {
        set_enc("GB18030");
        return sanitize_and_normalize(std::move(decoded));
    }
    if (try_decode_win32_codepage(950u, MB_ERR_INVALID_CHARS, raw, decoded)) {
        set_enc("Big5");
        return sanitize_and_normalize(std::move(decoded));
    }
    if (try_decode_win32_codepage(932u, MB_ERR_INVALID_CHARS, raw, decoded)) {
        set_enc("Shift-JIS");
        return sanitize_and_normalize(std::move(decoded));
    }
    if (try_decode_win32_codepage(54936u, 0u, raw, decoded)) {
        set_enc("GB18030");
        return sanitize_and_normalize(std::move(decoded));
    }
    if (try_decode_win32_codepage(936u, 0u, raw, decoded)) {
        set_enc("GBK");
        return sanitize_and_normalize(std::move(decoded));
    }
#endif
    set_enc("GBK");
    return sanitize_and_normalize(eobjparse::text::GbkToUtf8(raw));
}

std::string decode_imported_text_file_owned(std::string raw, std::string* out_encoding) {
    auto set_enc = [&](const char* name) {
        if (out_encoding != nullptr) *out_encoding = name;
    };
    if (raw.empty()) {
        set_enc("UTF-8");
        return raw;
    }
    auto normalize_prefix_in_place = [](std::string& s, size_t off) {
        size_t w = 0;
        for (size_t i = off; i < s.size(); ++i) {
            const char ch = s[i];
            if (ch == '\0') continue;
            if (ch == '\r') {
                if (i + 1 < s.size() && s[i + 1] == '\n') ++i;
                s[w++] = '\n';
            } else {
                s[w++] = ch;
            }
        }
        s.resize(w);
    };
    const bool utf8_bom = raw.size() >= 3u &&
        static_cast<unsigned char>(raw[0]) == 0xEFu &&
        static_cast<unsigned char>(raw[1]) == 0xBBu &&
        static_cast<unsigned char>(raw[2]) == 0xBFu;
    if (utf8_bom) {
        const std::string_view body(raw.data() + 3, raw.size() - 3);
        if (is_valid_utf8_bytes(body, false)) {
            normalize_prefix_in_place(raw, 3);
            set_enc("UTF-8 BOM");
            return raw;
        }
    } else if (is_valid_utf8_bytes(raw, true)) {
        normalize_prefix_in_place(raw, 0);
        set_enc("UTF-8");
        return raw;
    }
    std::string enc;
    std::string decoded = decode_imported_text_file(raw, &enc);
    if (out_encoding != nullptr) *out_encoding = enc;
    return decoded;
}


} // namespace easycore_ide::core
