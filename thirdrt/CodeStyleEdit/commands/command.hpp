#pragma once
#include "../units/editor.hpp"
#include "arguments.hpp"

namespace codestyleedit {

inline LPARAM pointer(const void *address) noexcept {
    return reinterpret_cast<LPARAM>(address);
}

inline const char *string_arg(const Arguments &args, int index) noexcept {
    return args.text(index).data();
}

inline std::int32_t *int_reference(const Arguments &args, int index) noexcept {
    return args.has(index) ? args.data[index].m_pInt : nullptr;
}

template <auto Fn>
void invoke(abi::mdata_inf *result, int argc, abi::mdata_inf *data) noexcept {
    if (result)
        result->m_int64 = 0;
    else
        return;
    try {
        const Arguments args{data, argc};
        if (const auto editor = args.unit<Editor>())
            Fn(*editor, args, *result);
    } catch (const std::exception &e) {
        edk::host::report_error(e.what());
    }
}

} // namespace codestyleedit

#define CODESTYLEEDIT_COMMAND(INDEX, SYMBOL)                                                         \
    EDK_DETAIL_CMD_ENTRY(SYMBOL, ::codestyleedit::invoke<&implement>)                                  \
    EDK_REG_CMD_RECORD(CodeStyleEdit, INDEX, 0, (::edk::cmd_slot{command, &::SYMBOL, EDK_PP_STR(SYMBOL)}))
