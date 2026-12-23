#pragma once
#include "../units/controls.hpp"
#include "arguments.hpp"

namespace vclbase {
inline ValueListItem *editable_row(ValueList &list, int index) {
    if (index < 0 || static_cast<std::size_t>(index) >= list.rows.size())
        return nullptr;
    return &list.rows[index];
}
inline void write_text(const Arguments &arguments, int index, std::string_view value) {
    if (!arguments.has(index) || !arguments.data[index].m_ppText)
        return;
    auto *slot = arguments.data[index].m_ppText;
    auto *copy = edk::host::clone_text(value);
    if (!copy && !value.empty())
        return;
    edk::host::free(std::exchange(*slot, copy));
}
} // namespace vclbase
