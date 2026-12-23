#pragma once

#include <string>
#include <string_view>

#include <edk/abi.hpp>

namespace easyc::text {

// LIB_INFO::m_nLanguage identifies the encoding of this library's metadata.
// The English SDK uses Windows-1252; the .e archive has its own charset field.
using LibraryLanguage = edk::abi::lang;

[[nodiscard]] constexpr unsigned LibraryCodePage(LibraryLanguage language) noexcept {
    switch (language) {
    case LibraryLanguage::Gbk:      return 936;
    case LibraryLanguage::English:  return 1252;
    case LibraryLanguage::Big5:     return 950;
    case LibraryLanguage::ShiftJis: return 932;
    case LibraryLanguage::Utf8:     return 65001;
    }
    return 0;
}

[[nodiscard]] constexpr unsigned LibraryCodePage(int language) noexcept {
    return LibraryCodePage(static_cast<LibraryLanguage>(language));
}

[[nodiscard]] constexpr bool IsSupportedLibraryLanguage(LibraryLanguage language) noexcept {
    return LibraryCodePage(language) != 0;
}

[[nodiscard]] constexpr bool IsSupportedLibraryLanguage(int language) noexcept {
    return LibraryCodePage(language) != 0;
}

[[nodiscard]] std::string DecodeLibraryText(std::string_view bytes, LibraryLanguage language);
[[nodiscard]] inline std::string DecodeLibraryText(std::string_view bytes, int language) {
    return DecodeLibraryText(bytes, static_cast<LibraryLanguage>(language));
}

} // namespace easyc::text
