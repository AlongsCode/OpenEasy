#pragma once
#include "native.hpp"
namespace THIRDRT_UNIT_NAMESPACE {
template <auto Fn> void EDK_CDECL run_command(abi::mdata_inf *result, int argc, abi::mdata_inf *args) noexcept {
    abi::mdata_inf unused{};
    if (!result)
        result = &unused;
    result->m_int64 = 0;
    try {
        Fn(result, argc, args);
    } catch (const std::exception &e) {
        edk::host::report_error(e.what());
    }
}
struct Arguments {
    abi::mdata_inf *data;
    int size;
    bool has(int i) const {
        return i >= 0 && i < size && data && data[i].m_dtDataType != abi::sdt_null;
    }
    int integer(int i, int fallback = 0) const {
        return has(i) ? data[i].m_int : fallback;
    }
    std::string_view text(int i) const {
        return has(i) && data[i].m_pText ? data[i].m_pText : "";
    }
    edk::bytes_view bytes(int i) const {
        return has(i) ? edk::bin_to_span(data[i].m_pBin) : edk::bytes_view{};
    }
    void output(int i, int value) const {
        if (has(i) && data[i].m_pInt)
            *data[i].m_pInt = value;
    }
    HWND hwnd(int i) const {
        if (!has(i))
            return nullptr;
        auto id = data[i].m_unit;
        return window_of(edk::host::notify(abi::NotifySys::NrsGetAndCheckUnitPtr, id.form_id, id.unit_id));
    }
    template <class T> std::shared_ptr<T> unit(int i = 0) const {
        if (i < 0 || i >= size || !data || (i && !has(i)))
            return {};
        auto id = data[i].m_unit;
        auto h = edk::host::notify(abi::NotifySys::NrsGetAndCheckUnitPtr, id.form_id, id.unit_id);
        return std::dynamic_pointer_cast<T>(find(window_of(h)));
    }
};
} // namespace THIRDRT_UNIT_NAMESPACE
