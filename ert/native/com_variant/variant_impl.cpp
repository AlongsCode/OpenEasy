#include "com_variant_internal.hpp"

namespace krnln::com {

namespace {

void write_variant_default(EasyMDataInf* ret, VARTYPE target_vt) noexcept {
    if (!ret) {
        return;
    }
    switch (target_vt) {
    case VT_R8:
        write_double(ret, 0.0);
        break;
    case VT_DATE:
        write_date(ret, EASY_MIN_OLE_DATE);
        break;
    case VT_BSTR:
        write_host_empty_text(ret);
        break;
    case VT_BOOL:
        write_bool(ret, false);
        break;
    case VT_VARIANT: {
        EasyVariantStorage* out = alloc_variant_storage();
        write_compound(ret, host_resolve_win32_type(EASY_ORDINAL_VARIANT), out);
        break;
    }
    case VT_UNKNOWN: {
        EasyComObjectStorage* out = alloc_com_obj_storage(nullptr, false);
        write_compound(ret, host_resolve_win32_type(EASY_ORDINAL_COM_OBJECT), out);
        break;
    }
    case static_cast<VARTYPE>(VT_ARRAY | VT_UI1):
        write_host_bin(ret, nullptr, 0);
        break;
    default:
        write_null(ret);
        break;
    }
}

void variant_get_impl(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args, VARTYPE target_vt) noexcept {
    if (!ret) {
        return;
    }
    ensure_com_init_impl();

    EasyMDataInf s0{};
    const VARIANT* src = nullptr;
    if (arg_at(args, argc, 0, s0) && s0.value.compound_data) {
        src = unwrap_variant_byref(static_cast<const VARIANT*>(s0.value.compound_data));
    }

    bool has_index = false;
    int32_t index_1based = 0;
    EasyMDataInf s1{};
    if (arg_at(args, argc, 1, s1) && s1.dt_data_type != EASY_SDT_NULL) {
        has_index = true;
        index_1based = read_slot_i32(s1);
    }

    ScopedVariant tmp;
    const VARIANT* use_ptr = nullptr;

    if (src && (src->vt & VT_ARRAY) != 0) {
        if (has_index) {
            SAFEARRAY* psa = variant_get_psa(*src);
            const VARTYPE elem_vt = static_cast<VARTYPE>(src->vt & VT_TYPEMASK);
            SmallBuf<LONG, 8> indices;
            if (safearray_index_1based(psa, index_1based, indices) &&
                safearray_get_element_as_variant(psa, elem_vt, indices.data(), tmp.v)) {
                if (target_vt == VT_VARIANT || tmp.v.vt == target_vt ||
                    target_vt == static_cast<VARTYPE>(VT_ARRAY | VT_UI1)) {
                    use_ptr = &tmp.v;
                } else if (target_vt == VT_UNKNOWN && tmp.v.vt == VT_DISPATCH) {
                    ComPtr<IUnknown> unk;
                    if (tmp.v.pdispVal) {
                        (void)tmp.v.pdispVal->QueryInterface(IID_IUnknown, unk.put_void());
                    }
                    tmp.clear();
                    tmp.v.vt = VT_UNKNOWN;
                    tmp.v.punkVal = unk.detach();
                    use_ptr = &tmp.v;
                } else if (SUCCEEDED(VariantChangeType(&tmp.v, &tmp.v, 0, target_vt))) {
                    use_ptr = &tmp.v;
                }
            }
        } else {
            if (target_vt == VT_VARIANT) {
                EasyVariantStorage* out = alloc_variant_storage();
                if (out) {
                    (void)VariantCopyInd(as_win_variant(out), src);
                }
                write_compound(ret, host_resolve_win32_type(EASY_ORDINAL_VARIANT), out);
                return;
            }
            if (target_vt == static_cast<VARTYPE>(VT_ARRAY | VT_UI1)) {
                SmallBuf<uint8_t, 256> bytes;
                if (variant_extract_bin_bytes(*src, bytes)) {
                    write_host_bin(ret, bytes.data(), bytes.size());
                } else {
                    write_host_bin(ret, nullptr, 0);
                }
                return;
            }
        }
    } else if (src) {
        if (target_vt == VT_VARIANT || src->vt == target_vt) {
            use_ptr = src;
        } else if (target_vt == VT_UNKNOWN && src->vt == VT_DISPATCH) {
            ComPtr<IUnknown> unk;
            if (src->pdispVal) {
                (void)src->pdispVal->QueryInterface(IID_IUnknown, unk.put_void());
            }
            tmp.v.vt = VT_UNKNOWN;
            tmp.v.punkVal = unk.detach();
            use_ptr = &tmp.v;
        } else if (SUCCEEDED(VariantCopyInd(&tmp.v, src))) {
            if (target_vt == static_cast<VARTYPE>(VT_ARRAY | VT_UI1) || tmp.v.vt == target_vt) {
                use_ptr = &tmp.v;
            } else if (target_vt == VT_UNKNOWN && tmp.v.vt == VT_DISPATCH) {
                ComPtr<IUnknown> unk;
                if (tmp.v.pdispVal) {
                    (void)tmp.v.pdispVal->QueryInterface(IID_IUnknown, unk.put_void());
                }
                tmp.clear();
                tmp.v.vt = VT_UNKNOWN;
                tmp.v.punkVal = unk.detach();
                use_ptr = &tmp.v;
            } else if (SUCCEEDED(VariantChangeType(&tmp.v, &tmp.v, 0, target_vt))) {
                use_ptr = &tmp.v;
            }
        }
    }

    if (use_ptr) {
        switch (target_vt) {
        case VT_R8:
            write_double(ret, use_ptr->dblVal);
            return;
        case VT_DATE:
            write_date(ret, use_ptr->date);
            return;
        case VT_BSTR:
            write_host_text_bstr(ret, use_ptr->bstrVal);
            return;
        case VT_BOOL:
            write_bool(ret, use_ptr->boolVal != VARIANT_FALSE);
            return;
        case VT_VARIANT: {
            EasyVariantStorage* out = alloc_variant_storage();
            if (out) {
                (void)VariantCopyInd(as_win_variant(out), use_ptr);
            }
            write_compound(ret, host_resolve_win32_type(EASY_ORDINAL_VARIANT), out);
            return;
        }
        case VT_UNKNOWN: {
            EasyComObjectStorage* out = alloc_com_obj_storage(use_ptr->punkVal, true);
            write_compound(ret, host_resolve_win32_type(EASY_ORDINAL_COM_OBJECT), out);
            return;
        }
        case static_cast<VARTYPE>(VT_ARRAY | VT_UI1): {
            SmallBuf<uint8_t, 256> bytes;
            if (variant_extract_bin_bytes(*use_ptr, bytes)) {
                write_host_bin(ret, bytes.data(), bytes.size());
            } else {
                write_host_bin(ret, nullptr, 0);
            }
            return;
        }
        default:
            return;
        }
    }

    write_variant_default(ret, target_vt);
}

} // namespace

} // namespace krnln::com

using namespace krnln::com;

extern "C" {

void EASY_COM_CDECL easy_variant_init(EasyVariantStorage* storage) {
    try {
        if (!storage) {
            return;
        }
        memset(storage, 0, sizeof(VARIANT));
        VariantInit(as_win_variant(storage));
    } catch (...) {
    }
}

void EASY_COM_CDECL easy_variant_clear(EasyVariantStorage* storage) {
    try {
        if (!storage) {
            return;
        }
        fast_clear_variant_slot(as_win_variant(storage));
    } catch (...) {
    }
}

int32_t EASY_COM_CDECL easy_variant_copy(EasyVariantStorage* dst, const EasyVariantStorage* src) {
    try {
        if (!dst) {
            return 0;
        }
        if (dst == src) {
            return 1;
        }
        VARIANT* dv = as_win_variant(dst);
        if (!src) {
            memset(dv, 0, sizeof(VARIANT));
            return 1;
        }
        const VARIANT* sv = as_win_variant(src);
        if (is_simple_nonowning_vt(sv->vt)) {
            *dv = *sv;
            return 1;
        }
        if (sv->vt == VT_BSTR) {
            memset(dv, 0, sizeof(VARIANT));
            dv->vt = VT_BSTR;
            dv->bstrVal = sv->bstrVal ? SysAllocStringLen(sv->bstrVal, SysStringLen(sv->bstrVal)) : nullptr;
            return (!sv->bstrVal || dv->bstrVal) ? 1 : 0;
        }
        ensure_com_init_impl();
        memset(dv, 0, sizeof(VARIANT));
        VariantInit(dv);
        return SUCCEEDED(VariantCopy(dv, sv)) ? 1 : 0;
    } catch (...) {
        return 0;
    }
}

EasyVariantStorage* EASY_COM_CDECL easy_variant_alloc(void) {
    try {
        ensure_com_init_impl();
        return alloc_variant_storage();
    } catch (...) {
        return nullptr;
    }
}

void EASY_COM_CDECL easy_variant_cmd_copy(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        write_null(ret);
        EasyMDataInf s0{};
        EasyMDataInf s1{};
        if (!arg_at(args, argc, 0, s0) || !arg_at(args, argc, 1, s1)) {
            return;
        }
        auto* dst = static_cast<EasyVariantStorage*>(s0.value.compound_data);
        const auto* src = static_cast<const EasyVariantStorage*>(s1.value.compound_data);
        (void)easy_variant_copy(dst, src);
    } catch (...) {
        write_null(ret);
    }
}

void EASY_COM_CDECL easy_variant_cmd_clear(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        write_null(ret);
        EasyMDataInf s0{};
        if (!arg_at(args, argc, 0, s0)) {
            return;
        }
        easy_variant_clear(static_cast<EasyVariantStorage*>(s0.value.compound_data));
    } catch (...) {
        write_null(ret);
    }
}

void EASY_COM_CDECL easy_variant_cmd_get_type(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        int32_t ty_code = 0;
        EasyMDataInf s0{};
        if (arg_at(args, argc, 0, s0) && s0.value.compound_data) {
            const VARIANT* v = unwrap_variant_byref(static_cast<const VARIANT*>(s0.value.compound_data));
            if (v) {
                const VARTYPE vt = v->vt;
                const VARTYPE base = static_cast<VARTYPE>(vt & VT_TYPEMASK);
                int32_t code = -1;
                switch (base) {
                case VT_EMPTY:
                    code = 0;
                    break;
                case VT_I2:
                case VT_I4:
                case VT_R4:
                case VT_R8:
                case VT_CY:
                case VT_DECIMAL:
                case VT_I1:
                case VT_UI1:
                case VT_UI2:
                case VT_UI4:
                case VT_I8:
                case VT_UI8:
                case VT_INT:
                case VT_UINT:
                case VT_HRESULT:
                    code = 1;
                    break;
                case VT_BSTR:
                case VT_LPSTR:
                case VT_LPWSTR:
                    code = 2;
                    break;
                case VT_BOOL:
                    code = 3;
                    break;
                case VT_DATE:
                case VT_FILETIME:
                    code = 4;
                    break;
                case VT_DISPATCH:
                case VT_UNKNOWN:
                    code = 5;
                    break;
                case VT_ERROR:
                    code = 6;
                    break;
                default:
                    code = -1;
                    break;
                }
                if ((vt & VT_ARRAY) != 0) {
                    if (base == VT_VARIANT) {
                        code = 13;
                    } else if (code > 0) {
                        code += 6;
                    }
                }
                ty_code = code;
            }
        }
        write_int(ret, ty_code);
    } catch (...) {
        write_int(ret, 0);
    }
}

void EASY_COM_CDECL easy_variant_cmd_get_count(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        int32_t count = -1;
        EasyMDataInf s0{};
        if (arg_at(args, argc, 0, s0) && s0.value.compound_data) {
            const VARIANT* v = unwrap_variant_byref(static_cast<const VARIANT*>(s0.value.compound_data));
            if (v && (v->vt & VT_ARRAY) != 0) {
                count = safearray_total_count(variant_get_psa(*v));
            }
        }
        write_int(ret, count);
    } catch (...) {
        write_int(ret, -1);
    }
}

void EASY_COM_CDECL easy_variant_cmd_get_text(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    if (!ret) {
        return;
    }
    EasyMDataInf s0{};
    EasyMDataInf s1{};
    const bool has_index = arg_at(args, argc, 1, s1) && s1.dt_data_type != EASY_SDT_NULL;
    if (!has_index && arg_at(args, argc, 0, s0) && s0.value.compound_data) {
        const VARIANT* src = static_cast<const VARIANT*>(s0.value.compound_data);
        if (src->vt == VT_BSTR) {
            write_host_text_bstr(ret, src->bstrVal);
            return;
        }
        if (src->vt == VT_EMPTY) {
            write_host_empty_text(ret);
            return;
        }
    }
    try {
        variant_get_impl(ret, argc, args, VT_BSTR);
    } catch (...) {
        write_host_empty_text(ret);
    }
}

void EASY_COM_CDECL easy_variant_cmd_get_num(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    if (!ret) {
        return;
    }
    EasyMDataInf s0{};
    EasyMDataInf s1{};
    const bool has_index = arg_at(args, argc, 1, s1) && s1.dt_data_type != EASY_SDT_NULL;
    if (!has_index && arg_at(args, argc, 0, s0) && s0.value.compound_data) {
        const VARIANT* src = static_cast<const VARIANT*>(s0.value.compound_data);
        switch (src->vt) {
        case VT_R8:    write_double(ret, src->dblVal); return;
        case VT_I4:    write_double(ret, static_cast<double>(src->lVal)); return;
        case VT_I2:    write_double(ret, static_cast<double>(src->iVal)); return;
        case VT_UI1:   write_double(ret, static_cast<double>(src->bVal)); return;
        case VT_R4:    write_double(ret, static_cast<double>(src->fltVal)); return;
        case VT_I8:    write_double(ret, static_cast<double>(src->llVal)); return;
        case VT_UI4:   write_double(ret, static_cast<double>(src->ulVal)); return;
        case VT_UI2:   write_double(ret, static_cast<double>(src->uiVal)); return;
        case VT_UI8:   write_double(ret, static_cast<double>(src->ullVal)); return;
        case VT_I1:    write_double(ret, static_cast<double>(src->cVal)); return;
        case VT_INT:   write_double(ret, static_cast<double>(src->intVal)); return;
        case VT_UINT:  write_double(ret, static_cast<double>(src->uintVal)); return;
        case VT_EMPTY: write_double(ret, 0.0); return;
        default: break;
        }
    }
    try {
        variant_get_impl(ret, argc, args, VT_R8);
    } catch (...) {
        write_double(ret, 0.0);
    }
}

void EASY_COM_CDECL easy_variant_cmd_get_bool(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        variant_get_impl(ret, argc, args, VT_BOOL);
    } catch (...) {
        write_bool(ret, false);
    }
}

void EASY_COM_CDECL easy_variant_cmd_get_date(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        variant_get_impl(ret, argc, args, VT_DATE);
    } catch (...) {
        write_date(ret, EASY_MIN_OLE_DATE);
    }
}

void EASY_COM_CDECL easy_variant_cmd_get_object(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        variant_get_impl(ret, argc, args, VT_UNKNOWN);
    } catch (...) {
        write_variant_default(ret, VT_UNKNOWN);
    }
}

void EASY_COM_CDECL easy_variant_cmd_get_variant(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        variant_get_impl(ret, argc, args, VT_VARIANT);
    } catch (...) {
        write_variant_default(ret, VT_VARIANT);
    }
}

void EASY_COM_CDECL easy_variant_cmd_get_bin(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        variant_get_impl(ret, argc, args, static_cast<VARTYPE>(VT_ARRAY | VT_UI1));
    } catch (...) {
        write_host_bin(ret, nullptr, 0);
    }
}

} // extern "C"
