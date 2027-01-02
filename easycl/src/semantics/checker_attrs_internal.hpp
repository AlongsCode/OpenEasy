#pragma once

// 扩展属性（0x12 段）语义校验内部共享结构与跨编译单元声明。
// 仅限 easycl/src/semantics/checker_attrs*.cpp 与 checker_boundary_encoding.cpp 包含。

#include <string>
#include <string_view>
#include <vector>

#include "checker_internal.hpp"
#include "edk/attributes.hpp"

namespace easyc::semantics::detail {

struct AttrTargetInfo {
    edk::attrs::TargetMask mask = edk::attrs::TargetMask::None;
    std::string where;
    const program::Handler* handler = nullptr;
    const program::Assembly* ownerAssembly = nullptr;
    DiagnosticTargetKind diagKind = DiagnosticTargetKind::None;
    u32 handlerId = 0;
    u32 ownerId = 0;
    u32 targetId = 0;
    i32 itemIndex = -1;
};

bool HandlerHasBoolAttr(const eobjparse::sections::ExtendedAttributes& attributes,
                        const program::Handler& handler,
                        std::string_view attrName,
                        std::string_view attrAlias);

void AppendAttrDiagnostic(std::vector<Diagnostic>& diagnostics,
                          Severity severity,
                          std::string code,
                          const AttrTargetInfo& target,
                          std::string message);

void CheckBoundaryEncodingLeafHandler(
    const ProgramModel& model,
    const eobjparse::sections::ExtendedAttributes& attributes,
    const AttrTargetInfo& target,
    edk::attrs::BoundaryEncoding encoding,
    text::Charset charset,
    const eobjparse::sections::ProgramResource* resource,
    const LibraryCommandLookup& findLibraryCommand,
    std::vector<Diagnostic>& diagnostics);

}  // namespace easyc::semantics::detail
