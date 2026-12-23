#pragma once

#include "fne_prop_codec.hpp"

#include <edk/abi.hpp>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::fne_codec {

// Aligned with Track B (easycl) & EDK abi::lang:
//   utf8(5) -> CP_UTF8 (65001)
//   gbk(1)  -> 936
//   english(2) -> 1252 (Windows-1252)
//   big5(3) -> 950
//   sjis_jp(4) -> 932
inline UINT codepage_of_lang(edk::abi::lang lang_val) noexcept {
    switch (lang_val) {
        case edk::abi::lang::utf8:    return CP_UTF8;
        case edk::abi::lang::english: return 1252u;
        case edk::abi::lang::big5:    return 950u;
        case edk::abi::lang::sjis_jp: return 932u;
        case edk::abi::lang::gbk:
        default:                      return 936u;
    }
}

inline BYTE logfont_charset_of_lang(edk::abi::lang lang_val) noexcept {
    switch (lang_val) {
        case edk::abi::lang::utf8:    return DEFAULT_CHARSET;
        case edk::abi::lang::english: return ANSI_CHARSET;
        case edk::abi::lang::big5:    return CHINESEBIG5_CHARSET;
        case edk::abi::lang::sjis_jp: return SHIFTJIS_CHARSET;
        case edk::abi::lang::gbk:
        default:                      return GB2312_CHARSET;
    }
}

inline bool is_valid_utf8_win32(std::string_view s) noexcept {
    if (s.empty()) return true;
    return ::MultiByteToWideChar(
               CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), nullptr, 0) > 0;
}

inline std::wstring utf8_to_wide_explicit(std::string_view s) {
    if (s.empty()) return {};
    const int n = ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(static_cast<size_t>(n), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

inline std::string wide_to_cp_explicit(std::wstring_view w, UINT cp) {
    if (w.empty()) return {};
    const int n = ::WideCharToMultiByte(cp, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(static_cast<size_t>(n), '\0');
    ::WideCharToMultiByte(cp, 0, w.data(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

inline std::string decode_cp_to_utf8(std::string_view raw, UINT cp) {
    if (raw.empty()) return {};
    if (cp == CP_UTF8) return std::string(raw);
    const int wlen = ::MultiByteToWideChar(cp, 0, raw.data(), static_cast<int>(raw.size()), nullptr, 0);
    if (wlen <= 0) return std::string(raw);
    std::wstring w(static_cast<size_t>(wlen), L'\0');
    if (::MultiByteToWideChar(cp, 0, raw.data(), static_cast<int>(raw.size()), w.data(), wlen) <= 0) {
        return std::string(raw);
    }
    return wide_to_cp_explicit(w, CP_UTF8);
}

inline std::string encode_utf8_to_cp(std::string_view utf8, UINT cp) {
    if (utf8.empty()) return {};
    if (cp == CP_UTF8) return std::string(utf8);
    const std::wstring w = utf8_to_wide_explicit(utf8);
    if (w.empty()) return std::string(utf8);
    return wide_to_cp_explicit(w, cp);
}

inline std::string decode_lib_str(const char* raw, edk::abi::lang lang_val) {
    if (!raw || !*raw) return {};
    return decode_cp_to_utf8(std::string_view(raw), codepage_of_lang(lang_val));
}

inline std::string encode_lib_str(std::string_view utf8, edk::abi::lang lang_val) {
    if (utf8.empty()) return {};
    return encode_utf8_to_cp(utf8, codepage_of_lang(lang_val));
}

// Character-boundary-safe encoding of a font face name into LOGFONTA::lfFaceName (max LF_FACESIZE - 1 bytes).
inline std::string encode_logfont_face(std::string_view family_utf8, edk::abi::lang unit_lang) {
    if (family_utf8.empty()) return {};
    const UINT cp = codepage_of_lang(unit_lang);
    std::wstring w = utf8_to_wide_explicit(family_utf8);
    if (w.empty()) return {};
    while (!w.empty()) {
        std::string enc = wide_to_cp_explicit(w, cp);
        if (enc.size() < LF_FACESIZE) return enc;
        // Shrink by one full Unicode scalar value (handle UTF-16 surrogate pair cleanly).
        if (w.size() >= 2 && w.back() >= 0xDC00u && w.back() <= 0xDFFFu &&
            w[w.size() - 2] >= 0xD800u && w[w.size() - 2] <= 0xDBFFu) {
            w.resize(w.size() - 2);
        } else {
            w.pop_back();
        }
    }
    return {};
}

inline bool decode_logfont_bytes(const uint8_t* data, int32_t size, edk::abi::lang unit_lang,
                                 UnitFontSpec& out) {
    out = UnitFontSpec{};
    if (!data || size != static_cast<int32_t>(sizeof(LOGFONTA))) return false;
    LOGFONTA lf{};
    std::memcpy(&lf, data, sizeof(LOGFONTA));
    char face_buf[LF_FACESIZE + 1]{};
    std::memcpy(face_buf, lf.lfFaceName, LF_FACESIZE);
    const std::string_view face_sv(face_buf);
    if (unit_lang == edk::abi::lang::utf8) {
        // Migrated legacy .e projects using UTF-8 win32.fne may retain original CP936 bytes in LOGFONTA::lfFaceName
        // (matching ert ui_common.rs decode_utf8_or_gbk).
        out.family = is_valid_utf8_win32(face_sv) ? std::string(face_sv) : decode_cp_to_utf8(face_sv, 936u);
    } else {
        out.family = decode_lib_str(face_buf, unit_lang);
    }
    const int32_t abs_h = std::abs(static_cast<int32_t>(lf.lfHeight));
    out.point_size10 = abs_h > 0
        ? std::clamp(static_cast<int32_t>(std::lround(static_cast<double>(abs_h) * 720.0 / 96.0)), 40, 2000)
        : 90;
    out.weight = (lf.lfWeight > 0) ? std::clamp<int32_t>(static_cast<int32_t>(lf.lfWeight), 100, 900) : 400;
    out.italic = (lf.lfItalic != 0);
    out.underline = (lf.lfUnderline != 0);
    out.strikeout = (lf.lfStrikeOut != 0);
    return !out.family.empty();
}

inline std::vector<uint8_t> encode_logfont_bytes(const UnitFontSpec& spec, edk::abi::lang unit_lang) {
    if (spec.is_default()) return {};
    LOGFONTA lf{};
    lf.lfHeight = -static_cast<LONG>(std::max<int32_t>(
        1, static_cast<int32_t>(std::lround(static_cast<double>(spec.point_size10) * 96.0 / 720.0))));
    lf.lfWeight = std::clamp<int32_t>(spec.weight, 100, 900);
    lf.lfItalic = spec.italic ? 1 : 0;
    lf.lfUnderline = spec.underline ? 1 : 0;
    lf.lfStrikeOut = spec.strikeout ? 1 : 0;
    lf.lfCharSet = logfont_charset_of_lang(unit_lang);
    lf.lfOutPrecision = OUT_STROKE_PRECIS;
    lf.lfClipPrecision = CLIP_STROKE_PRECIS;
    lf.lfQuality = DRAFT_QUALITY;
    lf.lfPitchAndFamily = DEFAULT_PITCH;
    const std::string enc = encode_logfont_face(spec.family, unit_lang);
    const size_t n = std::min<size_t>(enc.size(), LF_FACESIZE - 1u);
    if (n > 0) std::memcpy(lf.lfFaceName, enc.data(), n);
    lf.lfFaceName[n] = '\0';
    std::vector<uint8_t> out(sizeof(LOGFONTA), 0u);
    std::memcpy(out.data(), &lf, sizeof(LOGFONTA));
    return out;
}

} // namespace easycore_ide::fne_codec

#endif // _WIN32
