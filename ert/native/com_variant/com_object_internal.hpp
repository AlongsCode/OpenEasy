#pragma once

#include "com_variant_internal.hpp"

namespace krnln::com {

void set_com_err(int32_t code, const wchar_t* detail = nullptr) noexcept;
const wchar_t* get_com_err_wide() noexcept;
int32_t hresult_to_com_err(HRESULT hr) noexcept;
bool is_com_lib_packed_object(uint32_t dt) noexcept;

VARTYPE get_vartype_from_typedesc(ITypeInfo* owner, const TYPEDESC* td, int depth = 0) noexcept;
bool make_ref_variant(VARIANT& ref_out, VARIANT& backing) noexcept;
bool fill_data_inf(
    const VARIANT& source,
    uint32_t target_dt,
    EasyMDataInf* output,
    bool by_ref) noexcept;
bool marshal_com_argument_impl(const EasyMDataInf* arg, VARTYPE preferred_vt, VARIANT& out) noexcept;
void finish_com_invoke(
    EasyMDataInf* ret,
    uint32_t ret_dt,
    int32_t err_code,
    const wchar_t* detail = nullptr) noexcept;

} // namespace krnln::com
