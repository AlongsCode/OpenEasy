#pragma once

#include <compare>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <utility>

#include "easyc/diagnostic.hpp"
#include "easyc/program/source_offsets.hpp"
#include "easyc/types.hpp"

namespace easyc::program {

struct SourceLocation {
    std::string file;
    u32 line = 0;
    u32 col = 0;

    [[nodiscard]] bool valid() const noexcept {
        return !file.empty() && line > 0;
    }

    [[nodiscard]] std::string format() const {
        if (!valid()) return {};
        if (col > 0) return file + ":" + std::to_string(line) + ":" + std::to_string(col);
        return file + ":" + std::to_string(line);
    }

    auto operator<=>(const SourceLocation&) const = default;
};

struct DeclSourceKey {
    DiagnosticTargetKind kind = DiagnosticTargetKind::None;
    u32 handlerId = 0;
    u32 ownerId = 0;
    u32 itemIndex = 0;

    auto operator<=>(const DeclSourceKey&) const = default;
};

struct SourceMap {
    std::map<std::pair<u32, u32>, SourceLocation> statements;
    std::map<DeclSourceKey, SourceLocation> declarations;

    [[nodiscard]] const SourceLocation* findStatement(u32 handlerId, u32 origOffset) const {
        const auto it = statements.find({handlerId, origOffset});
        if (it == statements.end() || !it->second.valid()) return nullptr;
        return &it->second;
    }

    [[nodiscard]] const SourceLocation* findDeclaration(const DeclSourceKey& key) const {
        const auto it = declarations.find(key);
        if (it != declarations.end() && it->second.valid()) return &it->second;

        // Handler-scoped declarations (Subroutine / Parameter / LocalVariable) are uniquely
        // identified by (kind, handlerId, itemIndex); callers may populate or query ownerId
        // as either handler.assembly or 0.
        if (key.handlerId != 0 &&
            (key.kind == DiagnosticTargetKind::Subroutine ||
             key.kind == DiagnosticTargetKind::Parameter ||
             key.kind == DiagnosticTargetKind::LocalVariable)) {
            if (key.ownerId != 0) {
                const auto fallback = declarations.find(
                    DeclSourceKey{key.kind, key.handlerId, 0u, key.itemIndex});
                if (fallback != declarations.end() && fallback->second.valid())
                    return &fallback->second;
            }
            for (auto scan = declarations.lower_bound(DeclSourceKey{key.kind, key.handlerId, 0u, 0u});
                 scan != declarations.end() &&
                 scan->first.kind == key.kind &&
                 scan->first.handlerId == key.handlerId;
                 ++scan) {
                if (scan->first.itemIndex == key.itemIndex && scan->second.valid())
                    return &scan->second;
            }
        }
        return nullptr;
    }

    [[nodiscard]] const SourceLocation* findDeclaration(DiagnosticTargetKind kind, u32 handlerId,
                                                        u32 ownerId = 0, u32 itemIndex = 0) const {
        return findDeclaration(DeclSourceKey{kind, handlerId, ownerId, itemIndex});
    }

    [[nodiscard]] const SourceLocation* findHandlerLocation(u32 handlerId, u32 ownerId = 0) const {
        if (const auto* decl = findDeclaration(DiagnosticTargetKind::Subroutine, handlerId, ownerId, 0u))
            return decl;
        for (auto it = statements.lower_bound({handlerId, 0u});
             it != statements.end() && it->first.first == handlerId;
             ++it) {
            if (it->second.valid()) return &it->second;
        }
        return nullptr;
    }
};

[[nodiscard]] inline std::optional<u32> ResolveOriginalOffset(
    u32 handlerId, u32 offset, const SourceIndex* sourceIndex) {
    if (!sourceIndex) return offset;
    if (const auto* handlerOffsets = sourceIndex->find(handlerId))
        return handlerOffsets->original(offset);
    return offset;
}

[[nodiscard]] inline const SourceLocation* ResolveHandlerStatementLocation(
    u32 handlerId, u32 offset, const SourceOffsets* handlerOffsets, const SourceMap* sourceMap) {
    if (!sourceMap || !handlerId) return nullptr;
    const auto orig = handlerOffsets ? handlerOffsets->original(offset) : std::optional<u32>(offset);
    if (!orig) return nullptr;
    return sourceMap->findStatement(handlerId, *orig);
}

[[nodiscard]] inline const SourceLocation* ResolveStatementLocation(
    u32 handlerId, u32 offset, const SourceIndex* sourceIndex, const SourceMap* sourceMap) {
    const SourceOffsets* handlerOffsets = sourceIndex ? sourceIndex->find(handlerId) : nullptr;
    return ResolveHandlerStatementLocation(handlerId, offset, handlerOffsets, sourceMap);
}

[[nodiscard]] inline std::string FormatHandlerStatementLocation(
    u32 handlerId, u32 offset, const SourceOffsets* handlerOffsets, const SourceMap* sourceMap) {
    if (!handlerId) return {};
    const auto orig = handlerOffsets ? handlerOffsets->original(offset) : std::optional<u32>(offset);
    if (sourceMap && orig) {
        if (const auto* loc = sourceMap->findStatement(handlerId, *orig))
            return loc->format();
    }
    return std::format("(0x{:08X} +0x{:X})", handlerId, orig.value_or(offset));
}

[[nodiscard]] inline std::string FormatStatementLocation(
    u32 handlerId, u32 offset, const SourceIndex* sourceIndex = nullptr,
    const SourceMap* sourceMap = nullptr) {
    const SourceOffsets* handlerOffsets = sourceIndex ? sourceIndex->find(handlerId) : nullptr;
    return FormatHandlerStatementLocation(handlerId, offset, handlerOffsets, sourceMap);
}

[[nodiscard]] inline std::string FormatDiagnosticLocation(
    const Diagnostic& diagnostic, const SourceIndex* sourceIndex = nullptr,
    const SourceMap* sourceMap = nullptr) {
    switch (diagnostic.targetKind) {
    case DiagnosticTargetKind::Subroutine:
        if (!diagnostic.handlerId) return {};
        if (sourceMap) {
            if (const auto* loc = sourceMap->findDeclaration(
                    DiagnosticTargetKind::Subroutine, diagnostic.handlerId, diagnostic.ownerId, 0u))
                return loc->format();
        }
        return std::format("(0x{:08X} @sub)", diagnostic.handlerId);
    case DiagnosticTargetKind::Parameter:
        if (!diagnostic.handlerId || diagnostic.itemIndex < 0) return {};
        if (sourceMap) {
            if (const auto* loc = sourceMap->findDeclaration(
                    DiagnosticTargetKind::Parameter, diagnostic.handlerId, diagnostic.ownerId,
                    static_cast<u32>(diagnostic.itemIndex)))
                return loc->format();
        }
        return std::format("(0x{:08X} @param:{})", diagnostic.handlerId, diagnostic.itemIndex);
    case DiagnosticTargetKind::LocalVariable:
        if (!diagnostic.handlerId || diagnostic.itemIndex < 0) return {};
        if (sourceMap) {
            if (const auto* loc = sourceMap->findDeclaration(
                    DiagnosticTargetKind::LocalVariable, diagnostic.handlerId, diagnostic.ownerId,
                    static_cast<u32>(diagnostic.itemIndex)))
                return loc->format();
        }
        return std::format("(0x{:08X} @local:{})", diagnostic.handlerId, diagnostic.itemIndex);
    case DiagnosticTargetKind::AssemblyVariable:
        if (!diagnostic.ownerId || diagnostic.itemIndex < 0) return {};
        if (sourceMap) {
            if (const auto* loc = sourceMap->findDeclaration(
                    DiagnosticTargetKind::AssemblyVariable, 0u, diagnostic.ownerId,
                    static_cast<u32>(diagnostic.itemIndex)))
                return loc->format();
        }
        return std::format("(0x{:08X} @asmvar:{})", diagnostic.ownerId, diagnostic.itemIndex);
    case DiagnosticTargetKind::GlobalVariable:
        if (diagnostic.itemIndex < 0) return {};
        if (sourceMap) {
            if (const auto* loc = sourceMap->findDeclaration(
                    DiagnosticTargetKind::GlobalVariable, 0u, 0u,
                    static_cast<u32>(diagnostic.itemIndex)))
                return loc->format();
        }
        return std::format("(@global:{})", diagnostic.itemIndex);
    case DiagnosticTargetKind::DataType:
        if (!diagnostic.ownerId) return {};
        if (sourceMap) {
            if (const auto* loc = sourceMap->findDeclaration(
                    DiagnosticTargetKind::DataType, 0u, diagnostic.ownerId, 0u))
                return loc->format();
        }
        return std::format("(0x{:08X} @datatype)", diagnostic.ownerId);
    case DiagnosticTargetKind::DataTypeMember:
        if (!diagnostic.ownerId || diagnostic.itemIndex < 0) return {};
        if (sourceMap) {
            if (const auto* loc = sourceMap->findDeclaration(
                    DiagnosticTargetKind::DataTypeMember, 0u, diagnostic.ownerId,
                    static_cast<u32>(diagnostic.itemIndex)))
                return loc->format();
        }
        return std::format("(0x{:08X} @member:{})", diagnostic.ownerId, diagnostic.itemIndex);
    case DiagnosticTargetKind::DllParameter:
        if (!diagnostic.ownerId || diagnostic.itemIndex < 0) return {};
        if (sourceMap) {
            if (const auto* loc = sourceMap->findDeclaration(
                    DiagnosticTargetKind::DllParameter, 0u, diagnostic.ownerId,
                    static_cast<u32>(diagnostic.itemIndex)))
                return loc->format();
        }
        return std::format("(0x{:08X} @dllparam:{})", diagnostic.ownerId, diagnostic.itemIndex);
    case DiagnosticTargetKind::Statement:
        return FormatStatementLocation(diagnostic.handlerId, diagnostic.statementOffset,
                                       sourceIndex, sourceMap);
    case DiagnosticTargetKind::None:
        break;
    }
    return {};
}

}  // namespace easyc::program

namespace easyc {
using program::FormatDiagnosticLocation;
using program::FormatStatementLocation;
}  // namespace easyc
