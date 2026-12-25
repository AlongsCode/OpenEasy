#pragma once

#include "abi.hpp"
#include <string_view>

namespace edk::runtime {

// File names locate candidates. The actual LIB_INFO must identify the expected runtime.
enum class CoreKind { Unknown, Legacy, Ert };

constexpr bool same_id(std::string_view value, std::string_view canonical) noexcept {
    while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) value.remove_prefix(1);
    while (!value.empty() && (value.back() == ' ' || value.back() == '\t')) value.remove_suffix(1);
    if (value.size() == canonical.size() + 2 && value.front() == '{' && value.back() == '}') {
        value.remove_prefix(1);
        value.remove_suffix(1);
    }
    if (value.size() != canonical.size()) return false;
    for (size_t i = 0; i < value.size(); ++i) {
        char c = value[i];
        if (c >= 'A' && c <= 'F') c = static_cast<char>(c + ('a' - 'A'));
        if (c != canonical[i]) return false;
    }
    return true;
}

constexpr CoreKind from_guid(std::string_view guid) noexcept {
    if (same_id(guid, abi::kErtLibraryGuid)) return CoreKind::Ert;
    if (same_id(guid, abi::kCoreLibraryGuid)) return CoreKind::Legacy;
    return CoreKind::Unknown;
}

constexpr CoreKind from_stem(std::string_view lower_stem) noexcept {
    if (lower_stem == "ert") return CoreKind::Ert;
    if (lower_stem == "krnln" || lower_stem == "krnl" || lower_stem == "krnln_next")
        return CoreKind::Legacy;
    return CoreKind::Unknown;
}

constexpr bool matches(std::string_view lower_stem, std::string_view guid) noexcept {
    const auto kind = from_guid(guid);
    return kind != CoreKind::Unknown && kind == from_stem(lower_stem);
}

// Some distributed FNEs encode a reference to a historical core type as an
// absolute type ID. Only convert the verified references for these providers.
// The caller supplies the zero-based slot of the Win32 provider in an ERT project.
constexpr std::uint32_t relocate_window_type(std::string_view provider_guid, std::uint32_t type,
                                             std::uint32_t win32_slot) noexcept {
    constexpr std::uint32_t array = 0x20000000u;
    const auto id = type & ~array;
    if (!win32_slot || win32_slot >= 0x1fffu || (id >> 16) != 1u) return type;
    const bool known =
        ((id == 0x00010004u || id == 0x00010021u) && same_id(provider_guid, "0b4337da651b4b619acf61334a7e8b47")) || // eGrid
        (id == 0x00010021u && same_id(provider_guid, "9a3f84d7fdeb4a0486f2711d5104b7f7")) || // EChartBar
        (id == 0x00010003u && same_id(provider_guid, "9909fbb013704cfa8fe7e739db7172de")) || // ExtMenu
        (id == 0x00010030u && (same_id(provider_guid, "f86ec5989e044d42bc98c692c0b54727") || // eExcel2000
                               same_id(provider_guid, "f30a56a231354a4a81ab13b54ef21665") || // eWord2000
                               same_id(provider_guid, "39a8bfa9aff74dc9ac2c9ed581fb0510") || // ePPT2000
                               same_id(provider_guid, "5014d8fa6dca40b68fa626d8183666eb"))) || // HtmlView
        (id == 0x00010004u && (same_id(provider_guid, "23a4e57ba5304de090d70c8962302c3b") || // ELogoPanel
                               same_id(provider_guid, "a00037c3-c1f8-4ae7-a724-475b2314045e") || // Figures
                               same_id(provider_guid, "af6ad80aa4244a59afb3d83ecf5173cc") || // iext2
                               same_id(provider_guid, "da19ac3add2f4121aad84ac5fbcafc71"))) || // shellEx
        (id == 0x0001000au && (same_id(provider_guid, "4aa6f3ade9264fbe8b618a1fcd60364f") || // ESpeechEngine
                               same_id(provider_guid, "707ca37322474f6ca841f0e224f4b620")));   // internet
    return known ? (type & (array | 0xffffu)) | ((win32_slot + 1u) << 16) : type;
}

enum class UiKind { Win32, AlGui, None };

// These two commands accept generic values but dispatch to different form runtimes.
// Unrelated global commands in the same providers are governed by their OS and signature.
constexpr bool window_command_supported(UiKind ui, std::string_view guid, std::string_view command_name) noexcept {
    if (command_name != "载入" && command_name != "是否已创建") return true;
    if (same_id(guid, abi::kAlGuiLibraryGuid)) return ui == UiKind::AlGui;
    if (same_id(guid, abi::kWin32LibraryGuid) || same_id(guid, abi::kCoreLibraryGuid))
        return ui == UiKind::Win32;
    return true;
}

// 全平台声明式组件由 DataTypeState::UniversalUnit 显式标记，不再绑定单一库 GUID，
// 使任意第三方跨平台 UI 支持库都能被 IDE 组件箱与编译器自动发现。
constexpr bool is_universal_unit(abi::DataTypeState dt_state) noexcept {
    return abi::HasFlag(dt_state, abi::DataTypeState::UniversalUnit);
}

constexpr bool is_universal_unit(std::uint32_t dt_state_raw) noexcept {
    return (dt_state_raw & abi::ldt_universal_unit) != 0u;
}

constexpr bool component_supported(UiKind ui, abi::DataTypeState dt_state) noexcept {
    if (ui == UiKind::None) return false;
    return (ui == UiKind::AlGui) == is_universal_unit(dt_state);
}

constexpr bool component_supported(UiKind ui, std::uint32_t dt_state_raw) noexcept {
    return component_supported(ui, static_cast<abi::DataTypeState>(dt_state_raw));
}

} // namespace edk::runtime
