#include "eobjparse/text.hpp"

#include <cctype>
#include <cstddef>

// 操作系统相关的旧代码页转换（GBK / Big5 / Shift-JIS <-> UTF-8）。
// UTF-8 与 ASCII 纯用跨平台 C++ 处理，不调用任何系统 API。
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif __has_include(<iconv.h>)
#include <cerrno>
#include <iconv.h>
#endif

namespace eobjparse::text {

namespace {

#if defined(_WIN32)
UINT WinCodePage(Charset charset) noexcept {
    switch (charset) {
    case Charset::Ascii: return 20127u;
    case Charset::Big5:  return 950u;
    case Charset::Sjis:  return 932u;
    case Charset::Utf8:  return CP_UTF8;
    default:             return 936u;
    }
}

std::string ConvertWin(std::string_view input, UINT from, UINT to) {
    if (input.empty() || from == to)
        return std::string(input);
    const int length = static_cast<int>(input.size());
    const int units = ::MultiByteToWideChar(from, 0, input.data(), length, nullptr, 0);
    if (units <= 0)
        return std::string(input);
    std::wstring wide(static_cast<std::size_t>(units), L'\0');
    if (::MultiByteToWideChar(from, 0, input.data(), length, wide.data(), units) <= 0)
        return std::string(input);
    const int bytes = ::WideCharToMultiByte(to, 0, wide.data(), units, nullptr, 0, nullptr, nullptr);
    if (bytes <= 0)
        return std::string(input);
    std::string output(static_cast<std::size_t>(bytes), '\0');
    if (::WideCharToMultiByte(to, 0, wide.data(), units, output.data(), bytes, nullptr, nullptr) <= 0)
        return std::string(input);
    return output;
}
#elif __has_include(<iconv.h>)
const char* PosixCodePage(Charset charset) noexcept {
    switch (charset) {
    case Charset::Ascii: return "ASCII";
    case Charset::Big5:  return "BIG5";
    case Charset::Sjis:  return "SHIFT_JIS";
    case Charset::Utf8:  return "UTF-8";
    default:             return "GBK";
    }
}

std::string ConvertIconv(std::string_view input, const char* from, const char* to) {
    if (input.empty())
        return {};
    iconv_t cd = ::iconv_open(to, from);
    if (cd == reinterpret_cast<iconv_t>(-1))
        return std::string(input);
    std::string output(input.size() * 2 + 16, '\0');
    char* src = const_cast<char*>(input.data());
    std::size_t srcLeft = input.size();
    char* dst = output.data();
    std::size_t dstLeft = output.size();
    while (srcLeft > 0) {
        if (::iconv(cd, &src, &srcLeft, &dst, &dstLeft) != static_cast<std::size_t>(-1))
            break;
        if (errno != E2BIG)
            break;
        const std::size_t used = static_cast<std::size_t>(dst - output.data());
        output.resize(output.size() * 2);
        dst = output.data() + used;
        dstLeft = output.size() - used;
    }
    output.resize(static_cast<std::size_t>(dst - output.data()));
    ::iconv_close(cd);
    return output.empty() ? std::string(input) : output;
}
#endif

std::string ConvertCharset(std::string_view input, Charset from, Charset to) {
    if (input.empty() || from == to)
        return std::string(input);
#if defined(_WIN32)
    return ConvertWin(input, WinCodePage(from), WinCodePage(to));
#elif __has_include(<iconv.h>)
    return ConvertIconv(input, PosixCodePage(from), PosixCodePage(to));
#else
    return std::string(input);
#endif
}

} // namespace

std::string_view CharsetName(Charset charset) noexcept {
    switch (charset) {
    case Charset::Gbk:     return "GBK";
    case Charset::Ascii:   return "ASCII";
    case Charset::Big5:    return "BIG5";
    case Charset::Sjis:    return "SJIS";
    case Charset::Utf8:    return "UTF-8";
    case Charset::Unknown: return "Unknown";
    }
    return "Unknown";
}

std::string DecodeToUtf8(std::string_view bytes, Charset charset) {
    if (bytes.empty())
        return {};
    if (charset == Charset::Utf8 || charset == Charset::Ascii)
        return std::string(bytes);
    return ConvertCharset(bytes, charset, Charset::Utf8);
}

std::string EncodeFromUtf8(std::string_view utf8, Charset charset) {
    if (utf8.empty())
        return {};
    if (charset == Charset::Utf8)
        return std::string(utf8);
    return ConvertCharset(utf8, Charset::Utf8, charset);
}

std::string GbkToUtf8(std::string_view gbk) {
    return DecodeToUtf8(gbk, Charset::Gbk);
}

std::string Utf8ToGbk(std::string_view utf8) {
    return EncodeFromUtf8(utf8, Charset::Gbk);
}

bool CaseInsensitiveEqualUtf8(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size())
        return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        unsigned char ca = static_cast<unsigned char>(a[i]);
        unsigned char cb = static_cast<unsigned char>(b[i]);
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<unsigned char>(ca + 32);
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<unsigned char>(cb + 32);
        if (ca != cb)
            return false;
    }
    return true;
}

std::uint32_t ComputeSavedNameKey(std::string_view utf8Name, Charset charset) {
    const std::string encoded = EncodeFromUtf8(utf8Name, charset);
    std::uint32_t sum = 0;
    for (unsigned char ch : encoded)
        sum += (ch >= 'a' && ch <= 'z') ? static_cast<std::uint32_t>(ch - 32) : ch;
    const std::uint8_t first = encoded.empty() ? 0u : static_cast<std::uint8_t>(encoded[0]);
    return (static_cast<std::uint32_t>(encoded.size() + 1u) << 24u) |
           ((sum & 0xFFFFu) << 8u) | first;
}

} // namespace eobjparse::text
