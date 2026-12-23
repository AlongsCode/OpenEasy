#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

#include "edk/bytes.hpp"
#include "edk/ids.hpp"
#include "edk/form_layout.hpp"

namespace eobjparse {

using u8  = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;
using i8  = std::int8_t;
using i16 = std::int16_t;
using i32 = std::int32_t;
using i64 = std::int64_t;

using bytes = edk::bytes;
using bytes_view = edk::bytes::view;

struct Diagnostic {
    std::string code;
    std::string message;

    [[nodiscard]] std::string ToString() const {
        if (code.empty()) return message;
        return "[" + code + "] " + message;
    }
};

[[nodiscard]] inline Diagnostic MakeError(std::string code, std::string message) {
    return Diagnostic{std::move(code), std::move(message)};
}

} // namespace eobjparse
