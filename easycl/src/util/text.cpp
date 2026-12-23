#include "easyc/util/text.hpp"
#include "easyc/util/library_text.hpp"

#include <cstdint>

#include "edk/text.hpp"

#if defined(_WIN32)
#include <windows.h>
#elif __has_include(<iconv.h>)
#include <cerrno>
#include <iconv.h>
#endif

namespace easyc::text {

#if defined(_WIN32)

namespace {

std::string ConvertCodePage(std::string_view input, UINT from, UINT to) {
    if (input.empty())
        return {};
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

}  // namespace

std::string WideToUtf8(std::wstring_view wide) {
    if (wide.empty())
        return {};
    const int units = static_cast<int>(wide.size());
    const int bytes = ::WideCharToMultiByte(CP_UTF8, 0, wide.data(), units, nullptr, 0, nullptr, nullptr);
    if (bytes <= 0)
        return {};
    std::string output(static_cast<std::size_t>(bytes), '\0');
    if (::WideCharToMultiByte(CP_UTF8, 0, wide.data(), units, output.data(), bytes, nullptr, nullptr) <= 0)
        return {};
    return output;
}

std::wstring Utf8ToWide(std::string_view utf8) {
    if (utf8.empty())
        return {};
    const int length = static_cast<int>(utf8.size());
    const int units = ::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), length, nullptr, 0);
    if (units <= 0)
        return {};
    std::wstring wide(static_cast<std::size_t>(units), L'\0');
    if (::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), length, wide.data(), units) <= 0)
        return {};
    return wide;
}

#elif __has_include(<iconv.h>)

namespace {

std::string ConvertIconv(std::string_view input, const char* from, const char* to) {
    if (input.empty())
        return {};
    iconv_t descriptor = ::iconv_open(to, from);
    if (descriptor == reinterpret_cast<iconv_t>(-1))
        return std::string(input);
    std::string output(input.size() * 2 + 16, '\0');
    char* source = const_cast<char*>(input.data());
    std::size_t sourceLeft = input.size();
    char* target = output.data();
    std::size_t targetLeft = output.size();
    while (sourceLeft > 0) {
        if (::iconv(descriptor, &source, &sourceLeft, &target, &targetLeft) != static_cast<std::size_t>(-1))
            break;
        if (errno != E2BIG)
            break;
        const std::size_t used = static_cast<std::size_t>(target - output.data());
        output.resize(output.size() * 2);
        target = output.data() + used;
        targetLeft = output.size() - used;
    }
    output.resize(static_cast<std::size_t>(target - output.data()));
    ::iconv_close(descriptor);
    return output.empty() ? std::string(input) : output;
}

}  // namespace

#endif

std::string DecodeLibraryText(std::string_view bytes, LibraryLanguage language) {
    if (bytes.empty() || !IsSupportedLibraryLanguage(language)) return {};
    if (language == LibraryLanguage::Utf8) return std::string(bytes);
#if defined(_WIN32)
    return ConvertCodePage(bytes, LibraryCodePage(language), CP_UTF8);
#elif __has_include(<iconv.h>)
    switch (language) {
    case LibraryLanguage::Gbk:      return ConvertIconv(bytes, "GBK", "UTF-8");
    case LibraryLanguage::English:  return ConvertIconv(bytes, "WINDOWS-1252", "UTF-8");
    case LibraryLanguage::Big5:     return ConvertIconv(bytes, "BIG5", "UTF-8");
    case LibraryLanguage::ShiftJis: return ConvertIconv(bytes, "CP932", "UTF-8");
    default: return {};
    }
#else
    return std::string(bytes);
#endif
}

namespace {

bool IsWide(char32_t codepoint) noexcept {
    return (codepoint >= 0x1100u && codepoint <= 0x115Fu) ||   // 韩文字母
           (codepoint >= 0x2E80u && codepoint <= 0xA4CFu) ||   // CJK 部首 ~ 彝文
           (codepoint >= 0xAC00u && codepoint <= 0xD7A3u) ||   // 谚文音节
           (codepoint >= 0xF900u && codepoint <= 0xFAFFu) ||   // CJK 兼容
           (codepoint >= 0xFE30u && codepoint <= 0xFE4Fu) ||   // CJK 兼容形式
           (codepoint >= 0xFF00u && codepoint <= 0xFF60u) ||   // 全角
           (codepoint >= 0xFFE0u && codepoint <= 0xFFE6u) ||
           (codepoint >= 0x20000u && codepoint <= 0x3FFFDu);   // 扩展区
}

}  // namespace

std::size_t DisplayWidth(std::string_view utf8) {
    std::size_t width = 0;
    std::size_t pos = 0;
    while (pos < utf8.size()) {
        const char32_t cp = edk::text::next_code_point(utf8, pos);
        width += IsWide(cp) ? 2u : 1u;
    }
    return width;
}

std::string PadRight(std::string_view utf8, std::size_t width) {
    std::string output(utf8);
    const std::size_t current = DisplayWidth(utf8);
    if (current < width)
        output.append(width - current, ' ');
    return output;
}

}  // namespace easyc::text
