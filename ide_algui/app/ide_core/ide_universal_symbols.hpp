#pragma once
#include "ide_code_compiler.hpp"
#include "eobjparse/universal_controls.hpp"

namespace easycore_ide::core {

// Reconcile named layout nodes with native form units before editing or saving.
bool sync_universal_form(eobjparse::Project&, size_t form_index, const SdkMetadataIndex&);

inline bool is_algui_slot(const eobjparse::Project& project, size_t slot) noexcept {
    const auto& libs = project.program.libraries;
    return slot < libs.size() && edk::runtime::same_id(libs[slot].guid, edk::abi::kAlGuiLibraryGuid);
}

inline bool is_universal_design_property(const SdkPropertyMeta& p) noexcept {
    return edk::universal::design_property(p.english, static_cast<edk::abi::PropertyState>(p.prop_state));
}

inline eobjparse::universal::TypeIndex universal_types(const SdkMetadataIndex& sdk) {
    eobjparse::universal::TypeIndex types;
    for (const auto& type : sdk.types()) {
        if (type.is_window_unit && edk::runtime::is_universal_unit(type.state) &&
            !type.hidden && !type.ui_unavailable)
            types.add(type.type_id, type.english, type.name);
    }
    return types;
}

inline std::vector<eobjparse::universal::Control> universal_controls(
        const eobjparse::Project& project, const SdkMetadataIndex* sdk) {
    if (!sdk || project.systemInfo.target != eobjparse::sections::CompileTarget::UniversalApp) return {};
    const auto types = universal_types(*sdk);
    return eobjparse::universal::controls(project.resource, [&](const std::string& tag) {
        return types.resolve(tag);
    });
}

} // namespace easycore_ide::core
