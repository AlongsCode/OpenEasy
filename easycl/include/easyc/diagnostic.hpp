#pragma once

// 统一的诊断类型。
//
// 设计约定：
//   * 所有跨层传递的错误都用 Diagnostic，不用异常；expected<T, Diagnostic> 是标准返回形态。
//   * message 一律 UTF-8（内部统一编码），GBK 只出现在 archive 边界。
//   * code 尽量沿用原版数字（10040 / 10044 ...），方便与 e.exe 的报错对照。

#include <cstdint>
#include <string>
#include <string_view>

#include "eobjparse/types.hpp"

namespace easyc {

enum class Severity {
    Note,
    Warning,
    Error,
};

enum class DiagnosticTargetKind : std::uint8_t {
    None = 0,
    Subroutine,       // handlerId
    Parameter,        // handlerId + itemIndex (0-based)
    LocalVariable,    // handlerId + itemIndex (0-based)
    AssemblyVariable, // ownerId (assembly) + itemIndex (0-based)
    GlobalVariable,   // itemIndex (0-based)
    DataTypeMember,   // ownerId (dataType) + itemIndex (0-based)
    DllParameter,     // ownerId (dllCommand) + itemIndex (0-based)
    Statement,        // handlerId + statementOffset
    DataType,         // ownerId (dataType)
};

struct Diagnostic {
    Severity severity = Severity::Error;
    std::string code;     // 例如 "A0001"（归档层）、"10040"（编译器诊断）
    std::string message;  // UTF-8
    DiagnosticTargetKind targetKind = DiagnosticTargetKind::None;
    std::uint32_t handlerId = 0;
    std::uint32_t ownerId = 0;
    std::uint32_t itemId = 0;
    std::int32_t itemIndex = -1;
    std::uint32_t statementOffset = 0;

    [[nodiscard]] std::string ToString() const {
        std::string text = code.empty() ? std::string() : "[" + code + "] ";
        text += message;
        return text;
    }
};

inline Diagnostic MakeError(std::string code, std::string message) {
    return Diagnostic{Severity::Error, std::move(code), std::move(message)};
}

inline Diagnostic FromEobjparse(const eobjparse::Diagnostic& d) {
    return Diagnostic{Severity::Error, d.code, d.message};
}

}  // namespace easyc
