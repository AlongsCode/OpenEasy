#pragma once

#include "easyc/util/library_text.hpp"
#include "edk/runtime_identity.hpp"
#include "edk/universal_event.hpp"
#include "eobjparse/universal_controls.hpp"
#include <stdexcept>

namespace easyc::codegen {

inline eobjparse::universal::TypeIndex universalTypeIndex(
        const std::vector<const edk::abi::lib_info*>& libraries) {
    using State = edk::abi::DataTypeState;
    eobjparse::universal::TypeIndex types;
    for (size_t i = 0; i < libraries.size(); ++i) {
        const auto* lib = libraries[i];
        if (!lib || !lib->m_pDataType) continue;
        for (int n = 0; n < lib->m_nDataTypeCount; ++n) {
            const auto& dt = lib->m_pDataType[n];
            if (!edk::abi::HasFlag(dt.m_dwState, State::WindowUnit) ||
                !edk::runtime::is_universal_unit(dt.m_dwState) ||
                edk::abi::HasFlag(dt.m_dwState, State::Hidden | State::Error)) continue;
            auto decode = [&](const char* s) { return s ? text::DecodeLibraryText(s, lib->m_nLanguage) : std::string{}; };
            types.add((uint32_t(i + 1) << 16) | uint32_t(n + 1), decode(dt.m_szEgName), decode(dt.m_szName));
        }
    }
    return types;
}

inline uint32_t resolveUniversalType(const eobjparse::universal::TypeIndex& types, const std::string& tag) {
    bool ambiguous = false;
    auto type = types.resolve(tag, &ambiguous);
    if (ambiguous) throw std::runtime_error("全平台组件类型重复，请检查支持库：" + tag);
    return type;
}
} // namespace easyc::codegen
