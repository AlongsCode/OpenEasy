#pragma once

#include "abi.hpp"
#include <string>
#include <string_view>

namespace edk::universal {

// Only meaningful for UniversalUnit. Older libraries used reserved property keys.
inline constexpr auto design_only = static_cast<abi::PropertyState>(1u << 5);
inline constexpr bool design_property(std::string_view key, abi::PropertyState state) noexcept {
    return abi::HasFlag(state, design_only) || key.empty() || key == "name" || key == "layout" ||
           key == "class" || key == "onClick" || key.starts_with("event.");
}

// event_info2 has a display name but no stable key. An optional ASCII prefix in
// m_szExplain survives old metadata bridges without changing the event stride.
struct EventDescription {
    std::string_view key;
    std::string_view text;
};

inline constexpr EventDescription parse_event_description(std::string_view description) noexcept {
    if (description.starts_with("[event:")) {
        const auto end = description.find(']', 7);
        if (end != description.npos && end > 7) {
            auto text = description.substr(end + 1);
            if (text.starts_with(' ')) text.remove_prefix(1);
            return {description.substr(7, end - 7), text};
        }
    }
    return {{}, description};
}

inline std::string event_description(std::string_view key, std::string_view explain) {
    if (key.empty() || key.find(']') != key.npos) return std::string(explain);
    return std::string("[event:").append(key).append("] ").append(explain);
}
} // namespace edk::universal
