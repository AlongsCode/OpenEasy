#include "com_variant_internal.hpp"

namespace krnln::com {

namespace {

inline bool unpack_e_array(const void* ary_data, const uint8_t*& out_elems, int32_t& out_count) noexcept {
    out_elems = nullptr;
    out_count = 0;
    if (!ary_data) {
        return false;
    }
    const auto* raw = static_cast<const uint8_t*>(ary_data);
    int32_t dims = 0;
    memcpy(&dims, raw, sizeof(dims));
    if (dims < 1 || dims > 16) {
        return false;
    }
    int64_t total = 1;
    for (int32_t i = 0; i < dims; ++i) {
        int32_t d = 0;
        memcpy(&d, raw + static_cast<size_t>(1 + i) * sizeof(int32_t), sizeof(d));
        if (d < 0) {
            return false;
        }
        if (d == 0) {
            total = 0;
        } else {
            if (total > INT32_MAX / d) {
                return false;
            }
            total *= d;
        }
    }
    out_elems = raw + static_cast<size_t>(1 + dims) * sizeof(int32_t);
    out_count = static_cast<int32_t>(total);
    return true;
}

} // namespace

SAFEARRAY* variant_get_psa(const VARIANT& v) noexcept {
    if ((v.vt & VT_BYREF) != 0) {
        return v.pparray ? *v.pparray : nullptr;
    }
    return v.parray;
}

int32_t safearray_total_count(SAFEARRAY* psa) noexcept {
    if (!psa) {
        return 0;
    }
    const UINT dims = SafeArrayGetDim(psa);
    if (dims < 1u) {
        return 0;
    }
    int64_t total = 1;
    for (UINT d = 1; d <= dims; ++d) {
        LONG lb = 0;
        LONG ub = 0;
        if (FAILED(SafeArrayGetLBound(psa, d, &lb)) || FAILED(SafeArrayGetUBound(psa, d, &ub))) {
            return 0;
        }
        const int64_t span = static_cast<int64_t>(ub) - static_cast<int64_t>(lb) + 1;
        if (span <= 0) {
            return 0;
        }
        if (total > static_cast<int64_t>(INT32_MAX) / span) {
            return INT32_MAX;
        }
        total *= span;
    }
    return static_cast<int32_t>(total);
}

bool safearray_index_1based(SAFEARRAY* psa, int32_t index_1based, SmallBuf<LONG, 8>& out_indices) noexcept {
    out_indices.reset();
    if (!psa || index_1based < 1) {
        return false;
    }
    const UINT dims = SafeArrayGetDim(psa);
    if (dims < 1u || !out_indices.resize(dims)) {
        return false;
    }
    int64_t rem = static_cast<int64_t>(index_1based) - 1;
    for (UINT d = 1; d <= dims; ++d) {
        LONG lb = 0;
        LONG ub = 0;
        if (FAILED(SafeArrayGetLBound(psa, d, &lb)) || FAILED(SafeArrayGetUBound(psa, d, &ub))) {
            return false;
        }
        const int64_t span = static_cast<int64_t>(ub) - static_cast<int64_t>(lb) + 1;
        if (span <= 0) {
            return false;
        }
        if (rem != 0) {
            out_indices[d - 1] = static_cast<LONG>(static_cast<int64_t>(lb) + (rem % span));
            rem /= span;
        } else {
            out_indices[d - 1] = lb;
        }
    }
    return rem == 0;
}

bool variant_extract_bin_bytes(const VARIANT& src, SmallBuf<uint8_t, 256>& out) noexcept {
    out.reset();
    const VARIANT* v = unwrap_variant_byref(&src);
    if (!v || (v->vt & VT_ARRAY) == 0) {
        return false;
    }
    const VARTYPE base = static_cast<VARTYPE>(v->vt & VT_TYPEMASK);
    if (base != VT_UI1 && base != VT_I1) {
        return false;
    }
    SAFEARRAY* psa = variant_get_psa(*v);
    if (!psa) {
        return false;
    }
    void* raw = nullptr;
    if (FAILED(SafeArrayAccessData(psa, &raw))) {
        return false;
    }
    const int32_t count = safearray_total_count(psa);
    bool ok = true;
    if (count > 0 && raw) {
        ok = out.append(static_cast<const uint8_t*>(raw), static_cast<size_t>(count));
    }
    (void)SafeArrayUnaccessData(psa);
    return ok;
}

bool safearray_get_element_as_variant(SAFEARRAY* psa, VARTYPE elem_vt, const LONG* indices, VARIANT& out_var) noexcept {
    (void)VariantClear(&out_var);
    memset(&out_var, 0, sizeof(out_var));
    VariantInit(&out_var);
    if (!psa || !indices) {
        return false;
    }
    if (elem_vt == VT_VARIANT) {
        return SUCCEEDED(SafeArrayGetElement(psa, const_cast<LONG*>(indices), &out_var));
    }
    if (elem_vt == VT_DECIMAL) {
        DECIMAL dec{};
        if (FAILED(SafeArrayGetElement(psa, const_cast<LONG*>(indices), &dec))) {
            return false;
        }
        out_var.decVal = dec;
        out_var.vt = VT_DECIMAL;
        return true;
    }

    void* dst = nullptr;
    switch (elem_vt) {
    case VT_UI1:      dst = &out_var.bVal; break;
    case VT_I1:       dst = &out_var.cVal; break;
    case VT_I2:       dst = &out_var.iVal; break;
    case VT_UI2:      dst = &out_var.uiVal; break;
    case VT_I4:       dst = &out_var.lVal; break;
    case VT_UI4:      dst = &out_var.ulVal; break;
    case VT_INT:      dst = &out_var.intVal; break;
    case VT_UINT:     dst = &out_var.uintVal; break;
    case VT_I8:       dst = &out_var.llVal; break;
    case VT_UI8:      dst = &out_var.ullVal; break;
    case VT_R4:       dst = &out_var.fltVal; break;
    case VT_R8:       dst = &out_var.dblVal; break;
    case VT_CY:       dst = &out_var.cyVal; break;
    case VT_DATE:     dst = &out_var.date; break;
    case VT_BOOL:     dst = &out_var.boolVal; break;
    case VT_ERROR:    dst = &out_var.scode; break;
    case VT_BSTR:     dst = &out_var.bstrVal; break;
    case VT_UNKNOWN:  dst = &out_var.punkVal; break;
    case VT_DISPATCH: dst = &out_var.pdispVal; break;
    default:
        return false;
    }

    if (FAILED(SafeArrayGetElement(psa, const_cast<LONG*>(indices), dst))) {
        return false;
    }
    out_var.vt = elem_vt;
    return true;
}

bool safearray_put_variant_element(SAFEARRAY* psa, VARTYPE elem_vt, const LONG* indices, const VARIANT& val) noexcept {
    if (!psa || !indices) {
        return false;
    }
    void* pv = nullptr;
    auto& mv = const_cast<VARIANT&>(val);
    switch (elem_vt) {
    // Win32 SafeArrayPutElement takes pointer values directly for BSTR / COM interfaces.
    case VT_BSTR:     pv = mv.bstrVal; break;
    case VT_UNKNOWN:  pv = mv.punkVal; break;
    case VT_DISPATCH: pv = mv.pdispVal; break;
    case VT_VARIANT:  pv = &mv; break;
    case VT_DECIMAL:  pv = &mv.decVal; break;
    case VT_UI1:      pv = &mv.bVal; break;
    case VT_I1:       pv = &mv.cVal; break;
    case VT_I2:       pv = &mv.iVal; break;
    case VT_UI2:      pv = &mv.uiVal; break;
    case VT_I4:       pv = &mv.lVal; break;
    case VT_UI4:      pv = &mv.ulVal; break;
    case VT_INT:      pv = &mv.intVal; break;
    case VT_UINT:     pv = &mv.uintVal; break;
    case VT_I8:       pv = &mv.llVal; break;
    case VT_UI8:      pv = &mv.ullVal; break;
    case VT_R4:       pv = &mv.fltVal; break;
    case VT_R8:       pv = &mv.dblVal; break;
    case VT_CY:       pv = &mv.cyVal; break;
    case VT_DATE:     pv = &mv.date; break;
    case VT_BOOL:     pv = &mv.boolVal; break;
    case VT_ERROR:    pv = &mv.scode; break;
    default:
        return false;
    }
    return SUCCEEDED(SafeArrayPutElement(psa, const_cast<LONG*>(indices), pv));
}

bool create_safearray_from_easy_array(
    uint32_t elem_dt,
    const void* ary_data,
    SAFEARRAY*& out_psa,
    VARTYPE& out_vt) noexcept {
    out_psa = nullptr;
    out_vt = VT_EMPTY;

    VARTYPE vt = VT_EMPTY;
    size_t copy_elem_sz = 0;

    if (elem_dt == EASY_SDT_BYTE) {
        vt = VT_UI1; copy_elem_sz = 1;
    } else if (elem_dt == EASY_SDT_SHORT) {
        vt = VT_I2; copy_elem_sz = 2;
    } else if (elem_dt == EASY_SDT_UINT16) {
        vt = VT_UI2; copy_elem_sz = 2;
    } else if (elem_dt == EASY_SDT_INT) {
        vt = VT_I4; copy_elem_sz = 4;
    } else if (elem_dt == EASY_SDT_UINT32) {
        vt = VT_UI4; copy_elem_sz = 4;
    } else if (elem_dt == EASY_SDT_INT64) {
        vt = VT_I8; copy_elem_sz = 8;
    } else if (elem_dt == EASY_SDT_UINT64) {
        vt = VT_UI8; copy_elem_sz = 8;
    } else if (elem_dt == EASY_SDT_INT_PTR) {
        vt = (sizeof(void*) == 8) ? VT_I8 : VT_I4; copy_elem_sz = sizeof(void*);
    } else if (elem_dt == EASY_SDT_PTR) {
        vt = (sizeof(void*) == 8) ? VT_UI8 : VT_UI4; copy_elem_sz = sizeof(void*);
    } else if (elem_dt == EASY_SDT_FLOAT) {
        vt = VT_R4; copy_elem_sz = 4;
    } else if (elem_dt == EASY_SDT_DOUBLE) {
        vt = VT_R8; copy_elem_sz = 8;
    } else if (elem_dt == EASY_SDT_BOOL) {
        vt = VT_BOOL; copy_elem_sz = 0;
    } else if (elem_dt == EASY_SDT_DATE_TIME) {
        vt = VT_DATE; copy_elem_sz = 8;
    } else if (elem_dt == EASY_SDT_TEXT) {
        vt = VT_BSTR; copy_elem_sz = 0;
    } else if (is_com_object_type(elem_dt)) {
        vt = VT_UNKNOWN; copy_elem_sz = 0;
    } else if (is_variant_type(elem_dt)) {
        vt = VT_VARIANT; copy_elem_sz = 0;
    } else {
        return false;
    }

    const uint8_t* elems = nullptr;
    int32_t count = 0;
    if (!unpack_e_array(ary_data, elems, count)) {
        return false;
    }

    SAFEARRAYBOUND bound{};
    bound.cElements = static_cast<ULONG>(count);
    bound.lLbound = 1;
    SAFEARRAY* psa = SafeArrayCreate(vt, 1, &bound);
    if (!psa) {
        return false;
    }

    void* raw = nullptr;
    if (FAILED(SafeArrayAccessData(psa, &raw))) {
        (void)SafeArrayDestroy(psa);
        return false;
    }

    if (count > 0 && elems && raw) {
        const size_t n = static_cast<size_t>(count);
        if (elem_dt == EASY_SDT_TEXT) {
            auto* dst = static_cast<BSTR*>(raw);
            for (size_t i = 0; i < n; ++i) {
                const char* p = nullptr;
                memcpy(&p, elems + i * sizeof(p), sizeof(p));
                dst[i] = host_cstr_to_bstr(p);
            }
        } else if (elem_dt == EASY_SDT_BOOL) {
            auto* dst = static_cast<VARIANT_BOOL*>(raw);
            for (size_t i = 0; i < n; ++i) {
                int32_t b = 0;
                memcpy(&b, elems + i * sizeof(b), sizeof(b));
                dst[i] = b != 0 ? VARIANT_TRUE : VARIANT_FALSE;
            }
        } else if (is_com_object_type(elem_dt)) {
            auto* dst = static_cast<IUnknown**>(raw);
            for (size_t i = 0; i < n; ++i) {
                const EasyComObjectStorage* obj = nullptr;
                memcpy(&obj, elems + i * sizeof(obj), sizeof(obj));
                auto* unk = obj ? static_cast<IUnknown*>(obj->unk) : nullptr;
                dst[i] = unk;
                if (unk) {
                    unk->AddRef();
                }
            }
        } else if (is_variant_type(elem_dt)) {
            auto* dst = static_cast<VARIANT*>(raw);
            for (size_t i = 0; i < n; ++i) {
                VariantInit(&dst[i]);
                const EasyVariantStorage* s = nullptr;
                memcpy(&s, elems + i * sizeof(s), sizeof(s));
                if (s) {
                    (void)VariantCopyInd(&dst[i], as_win_variant(s));
                }
            }
        } else if (copy_elem_sz > 0) {
            memcpy(raw, elems, n * copy_elem_sz);
        }
    }

    (void)SafeArrayUnaccessData(psa);
    out_psa = psa;
    out_vt = vt;
    return true;
}

} // namespace krnln::com

using namespace krnln::com;

extern "C" {

void EASY_COM_CDECL easy_variant_cmd_set(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        write_bool(ret, false);

        EasyMDataInf s0{};
        EasyMDataInf s1{};
        if (!arg_at(args, argc, 0, s0) || !arg_at(args, argc, 1, s1)) {
            return;
        }
        auto* dst_storage = static_cast<EasyVariantStorage*>(s0.value.compound_data);
        if (!dst_storage) {
            return;
        }
        VARIANT* dst = as_win_variant(dst_storage);

        bool has_index = false;
        int32_t index_1based = 0;
        EasyMDataInf s2{};
        if (arg_at(args, argc, 2, s2) && s2.dt_data_type != EASY_SDT_NULL) {
            has_index = true;
            index_1based = read_slot_i32(s2);
        }

        // Fast path for non-indexed scalar/text/empty assignment: skips COM init,
        // ScopedVariant, VariantClear on simple VTs, and extra memset/VariantInit.
        if (!has_index) {
            const uint32_t raw_dt = s1.dt_data_type;
            if (raw_dt == EASY_SDT_NULL) {
                fast_clear_variant_slot(dst);
                write_bool(ret, true);
                return;
            }
            if ((raw_dt & EASY_DT_IS_ARY) == 0) {
                switch (raw_dt) {
                case EASY_SDT_INT:
                    fast_clear_variant_slot(dst);
                    dst->vt = VT_I4;
                    dst->lVal = s1.value.int_val;
                    write_bool(ret, true);
                    return;
                case EASY_SDT_DOUBLE:
                    fast_clear_variant_slot(dst);
                    dst->vt = VT_R8;
                    dst->dblVal = s1.value.double_val;
                    write_bool(ret, true);
                    return;
                case EASY_SDT_BYTE:
                    fast_clear_variant_slot(dst);
                    dst->vt = VT_UI1;
                    dst->bVal = s1.value.byte_val;
                    write_bool(ret, true);
                    return;
                case EASY_SDT_SHORT:
                    fast_clear_variant_slot(dst);
                    dst->vt = VT_I2;
                    dst->iVal = s1.value.short_val;
                    write_bool(ret, true);
                    return;
                case EASY_SDT_UINT16:
                    fast_clear_variant_slot(dst);
                    dst->vt = VT_UI2;
                    dst->uiVal = s1.value.uint16_val;
                    write_bool(ret, true);
                    return;
                case EASY_SDT_UINT32:
                    fast_clear_variant_slot(dst);
                    dst->vt = VT_UI4;
                    dst->ulVal = s1.value.uint_val;
                    write_bool(ret, true);
                    return;
                case EASY_SDT_INT64:
                    fast_clear_variant_slot(dst);
                    dst->vt = VT_I8;
                    dst->llVal = s1.value.int64_val;
                    write_bool(ret, true);
                    return;
                case EASY_SDT_UINT64:
                    fast_clear_variant_slot(dst);
                    dst->vt = VT_UI8;
                    dst->ullVal = s1.value.uint64_val;
                    write_bool(ret, true);
                    return;
                case EASY_SDT_FLOAT:
                    fast_clear_variant_slot(dst);
                    dst->vt = VT_R4;
                    dst->fltVal = s1.value.float_val;
                    write_bool(ret, true);
                    return;
                case EASY_SDT_BOOL:
                    fast_clear_variant_slot(dst);
                    dst->vt = VT_BOOL;
                    dst->boolVal = s1.value.bool_val != 0 ? VARIANT_TRUE : VARIANT_FALSE;
                    write_bool(ret, true);
                    return;
                case EASY_SDT_DATE_TIME:
                    fast_clear_variant_slot(dst);
                    dst->vt = VT_DATE;
                    dst->date = s1.value.date_val;
                    write_bool(ret, true);
                    return;
                case EASY_SDT_TEXT: {
                    BSTR b = host_cstr_to_bstr(s1.value.text_ptr);
                    fast_clear_variant_slot(dst);
                    dst->vt = VT_BSTR;
                    dst->bstrVal = b;
                    write_bool(ret, true);
                    return;
                }
                default:
                    break;
                }
            }
        }

        ensure_com_init_impl();

        // Omitted value argument clears the variant (or clears element if VT_VARIANT array).
        if (s1.dt_data_type == EASY_SDT_NULL) {
            if (has_index) {
                if ((dst->vt & VT_ARRAY) == 0 || (dst->vt & VT_TYPEMASK) != VT_VARIANT) {
                    return;
                }
                SAFEARRAY* psa = variant_get_psa(*dst);
                SmallBuf<LONG, 8> indices;
                if (!safearray_index_1based(psa, index_1based, indices)) {
                    return;
                }
                ScopedVariant empty;
                const bool ok = SUCCEEDED(SafeArrayPutElement(psa, indices.data(), &empty.v));
                write_bool(ret, ok);
                return;
            }
            (void)VariantClear(dst);
            memset(dst, 0, sizeof(VARIANT));
            write_bool(ret, true);
            return;
        }

        uint32_t dt = s1.dt_data_type & ~EASY_DT_IS_ARY;
        bool is_ary = (s1.dt_data_type & EASY_DT_IS_ARY) != 0;
        const bool was_bin = (dt == EASY_SDT_BIN && !is_ary);
        if (was_bin) {
            dt = EASY_SDT_BYTE;
            is_ary = true;
        }

        const VARTYPE elem_vt = static_cast<VARTYPE>(dst->vt & VT_TYPEMASK);
        SAFEARRAY* psa = nullptr;
        SmallBuf<LONG, 8> indices;

        if (has_index) {
            if ((dst->vt & VT_ARRAY) == 0 || (is_ary && elem_vt != VT_VARIANT)) {
                return;
            }
            psa = variant_get_psa(*dst);
            if (!safearray_index_1based(psa, index_1based, indices)) {
                return;
            }
        }

        // Build new value into a temporary first (safe for self-assignment & failure paths).
        ScopedVariant built;

        if (is_ary) {
            SAFEARRAY* new_ary = nullptr;
            VARTYPE ary_vt = VT_EMPTY;
            if (was_bin && s1.value.bin_ptr == nullptr) {
                SAFEARRAYBOUND bound{};
                bound.cElements = 0;
                bound.lLbound = 1;
                new_ary = SafeArrayCreate(VT_UI1, 1, &bound);
                ary_vt = VT_UI1;
                if (!new_ary) {
                    return;
                }
            } else if (!create_safearray_from_easy_array(dt, s1.value.ary_data, new_ary, ary_vt)) {
                return;
            }

            built.v.vt = static_cast<VARTYPE>(VT_ARRAY | ary_vt);
            built.v.parray = new_ary;

            if (psa) {
                const bool ok = SUCCEEDED(SafeArrayPutElement(psa, indices.data(), &built.v));
                write_bool(ret, ok);
            } else {
                (void)VariantClear(dst);
                memset(dst, 0, sizeof(VARIANT));
                *dst = built.v;
                memset(&built.v, 0, sizeof(VARIANT));
                VariantInit(&built.v);
                write_bool(ret, true);
            }
            return;
        }

        if (dt == EASY_SDT_BYTE) {
            built.v.vt = VT_UI1;
            built.v.bVal = s1.value.byte_val;
        } else if (dt == EASY_SDT_SHORT) {
            built.v.vt = VT_I2;
            built.v.iVal = s1.value.short_val;
        } else if (dt == EASY_SDT_UINT16) {
            built.v.vt = VT_UI2;
            built.v.uiVal = s1.value.uint16_val;
        } else if (dt == EASY_SDT_INT) {
            built.v.vt = VT_I4;
            built.v.lVal = s1.value.int_val;
        } else if (dt == EASY_SDT_UINT32) {
            built.v.vt = VT_UI4;
            built.v.ulVal = s1.value.uint_val;
        } else if (dt == EASY_SDT_INT64) {
            built.v.vt = VT_I8;
            built.v.llVal = s1.value.int64_val;
        } else if (dt == EASY_SDT_UINT64) {
            built.v.vt = VT_UI8;
            built.v.ullVal = s1.value.uint64_val;
        } else if (dt == EASY_SDT_INT_PTR) {
#if defined(_WIN64)
            built.v.vt = VT_I8;
            built.v.llVal = static_cast<LONGLONG>(s1.value.intptr_val);
#else
            built.v.vt = VT_I4;
            built.v.lVal = static_cast<LONG>(s1.value.intptr_val);
#endif
        } else if (dt == EASY_SDT_PTR) {
#if defined(_WIN64)
            built.v.vt = VT_UI8;
            built.v.ullVal = static_cast<ULONGLONG>(s1.value.uintptr_val);
#else
            built.v.vt = VT_UI4;
            built.v.ulVal = static_cast<ULONG>(s1.value.uintptr_val);
#endif
        } else if (dt == EASY_SDT_FLOAT) {
            built.v.vt = VT_R4;
            built.v.fltVal = s1.value.float_val;
        } else if (dt == EASY_SDT_DOUBLE) {
            built.v.vt = VT_R8;
            built.v.dblVal = s1.value.double_val;
        } else if (dt == EASY_SDT_BOOL) {
            built.v.vt = VT_BOOL;
            built.v.boolVal = s1.value.bool_val != 0 ? VARIANT_TRUE : VARIANT_FALSE;
        } else if (dt == EASY_SDT_DATE_TIME) {
            built.v.vt = VT_DATE;
            built.v.date = s1.value.date_val;
        } else if (dt == EASY_SDT_TEXT) {
            built.v.vt = VT_BSTR;
            built.v.bstrVal = host_cstr_to_bstr(s1.value.text_ptr);
        } else if (is_com_object_type(dt)) {
            const auto* obj = static_cast<const EasyComObjectStorage*>(s1.value.compound_data);
            auto* unk = obj ? static_cast<IUnknown*>(obj->unk) : nullptr;
            ComPtr<IUnknown> queried;
            if (unk) {
                (void)unk->QueryInterface(IID_IUnknown, queried.put_void());
            }
            built.v.vt = VT_UNKNOWN;
            built.v.punkVal = queried.detach();
        } else if (is_variant_type(dt)) {
            const auto* src_v = static_cast<const VARIANT*>(s1.value.compound_data);
            if (src_v) {
                if (FAILED(VariantCopyInd(&built.v, src_v))) {
                    return;
                }
            }
        } else {
            return;
        }

        if (!psa) {
            (void)VariantClear(dst);
            memset(dst, 0, sizeof(VARIANT));
            *dst = built.v;
            memset(&built.v, 0, sizeof(VARIANT));
            VariantInit(&built.v);
            write_bool(ret, true);
            return;
        }

        if (elem_vt != VT_VARIANT && built.v.vt != elem_vt) {
            if (elem_vt == VT_UNKNOWN && built.v.vt == VT_DISPATCH) {
                ComPtr<IUnknown> unk;
                if (built.v.pdispVal) {
                    (void)built.v.pdispVal->QueryInterface(IID_IUnknown, unk.put_void());
                }
                built.clear();
                built.v.vt = VT_UNKNOWN;
                built.v.punkVal = unk.detach();
            } else if (FAILED(VariantChangeType(&built.v, &built.v, 0, elem_vt))) {
                return;
            }
        }
        if (safearray_put_variant_element(psa, elem_vt, indices.data(), built.v)) {
            write_bool(ret, true);
        }
    } catch (...) {
        write_bool(ret, false);
    }
}

void EASY_COM_CDECL easy_variant_cmd_create_array(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        write_bool(ret, false);
        ensure_com_init_impl();

        EasyMDataInf s0{};
        EasyMDataInf s1{};
        EasyMDataInf s2{};
        if (!arg_at(args, argc, 0, s0) || !arg_at(args, argc, 1, s1) || !arg_at(args, argc, 2, s2)) {
            return;
        }
        auto* dst_storage = static_cast<EasyVariantStorage*>(s0.value.compound_data);
        if (!dst_storage) {
            return;
        }
        const int32_t count = read_slot_i32(s2);
        if (count < 0) {
            return;
        }
        VARTYPE vt = VT_EMPTY;
        switch (read_slot_i32(s1)) {
        case 1:  vt = VT_UI1; break;
        case 2:  vt = VT_I2; break;
        case 3:  vt = VT_I4; break;
        case 4:  vt = VT_R4; break;
        case 5:  vt = VT_R8; break;
        case 6:  vt = VT_BSTR; break;
        case 7:  vt = VT_BOOL; break;
        case 8:  vt = VT_DATE; break;
        case 9:  vt = VT_UNKNOWN; break;
        case 10: vt = VT_VARIANT; break;
        default:
            return;
        }
        SAFEARRAYBOUND bound{};
        bound.cElements = static_cast<ULONG>(count);
        bound.lLbound = 1;
        SAFEARRAY* psa = SafeArrayCreate(vt, 1, &bound);
        if (psa) {
            VARIANT* dst = as_win_variant(dst_storage);
            (void)VariantClear(dst);
            memset(dst, 0, sizeof(VARIANT));
            dst->vt = static_cast<VARTYPE>(vt | VT_ARRAY);
            dst->parray = psa;
            write_bool(ret, true);
        }
    } catch (...) {
        write_bool(ret, false);
    }
}

void EASY_COM_CDECL easy_variant_cmd_set_type(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        write_bool(ret, false);
        ensure_com_init_impl();

        EasyMDataInf s0{};
        EasyMDataInf s1{};
        if (!arg_at(args, argc, 0, s0) || !arg_at(args, argc, 1, s1)) {
            return;
        }
        auto* dst_storage = static_cast<EasyVariantStorage*>(s0.value.compound_data);
        if (!dst_storage) {
            return;
        }
        VARIANT* dst = as_win_variant(dst_storage);
        (void)VariantClear(dst);
        memset(dst, 0, sizeof(VARIANT));
        VariantInit(dst);

        const int32_t n_type = read_slot_i32(s1);
        if (n_type == 0) {
            write_bool(ret, true);
            return;
        }

        static constexpr VARTYPE kVtMap[6] = {
            VT_I4, VT_BSTR, VT_BOOL, VT_DATE, VT_DISPATCH, VT_ERROR
        };

        VARTYPE vt = VT_EMPTY;
        if (n_type == 13) {
            vt = static_cast<VARTYPE>(VT_ARRAY | VT_VARIANT);
        } else if (n_type >= 1 && n_type <= 6) {
            vt = kVtMap[n_type - 1];
        } else if (n_type >= 7 && n_type <= 12) {
            vt = static_cast<VARTYPE>(kVtMap[n_type - 7] | VT_ARRAY);
        } else {
            return;
        }

        if ((vt & VT_ARRAY) != 0) {
            SAFEARRAYBOUND bound{};
            bound.cElements = 0;
            bound.lLbound = 1;
            SAFEARRAY* psa = SafeArrayCreate(static_cast<VARTYPE>(vt & VT_TYPEMASK), 1, &bound);
            if (!psa) {
                return;
            }
            dst->vt = vt;
            dst->parray = psa;
            write_bool(ret, true);
            return;
        }
        if (vt == VT_DISPATCH) {
            dst->vt = VT_DISPATCH;
            dst->pdispVal = nullptr;
            write_bool(ret, true);
            return;
        }
        if (vt == VT_ERROR) {
            dst->vt = VT_ERROR;
            dst->scode = 0;
            write_bool(ret, true);
            return;
        }
        const bool ok = SUCCEEDED(VariantChangeType(dst, dst, 0, vt));
        write_bool(ret, ok);
    } catch (...) {
        write_bool(ret, false);
    }
}

} // extern "C"
