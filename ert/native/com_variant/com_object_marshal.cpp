#include "com_object_internal.hpp"

namespace krnln::com {

VARTYPE get_vartype_from_typedesc(ITypeInfo* owner, const TYPEDESC* td, int depth) noexcept {
    if (!td || depth > 16) {
        return VT_VARIANT;
    }
    const VARTYPE base = static_cast<VARTYPE>(td->vt & VT_TYPEMASK);
    switch (base) {
    case VT_INT:
        return VT_I4;
    case VT_UINT:
        return VT_UI4;
    case VT_PTR:
        return static_cast<VARTYPE>(get_vartype_from_typedesc(owner, td->lptdesc, depth + 1) | VT_BYREF);
    case VT_SAFEARRAY:
        return static_cast<VARTYPE>(get_vartype_from_typedesc(owner, td->lptdesc, depth + 1) | VT_ARRAY);
    case VT_CARRAY:
        if (!td->lpadesc) {
            return static_cast<VARTYPE>(VT_VARIANT | VT_ARRAY);
        }
        return static_cast<VARTYPE>(
            get_vartype_from_typedesc(owner, &td->lpadesc->tdescElem, depth + 1) | VT_ARRAY);
    case VT_USERDEFINED: {
        VARTYPE res = VT_UNKNOWN;
        if (owner) {
            ComPtr<ITypeInfo> target;
            if (SUCCEEDED(owner->GetRefTypeInfo(td->hreftype, target.put())) && target) {
                TYPEATTR* attr = nullptr;
                if (SUCCEEDED(target->GetTypeAttr(&attr)) && attr) {
                    switch (attr->typekind) {
                    case TKIND_ENUM:
                        res = VT_I4;
                        break;
                    case TKIND_DISPATCH:
                        res = VT_DISPATCH;
                        break;
                    case TKIND_ALIAS:
                        res = get_vartype_from_typedesc(target.get(), &attr->tdescAlias, depth + 1);
                        break;
                    default:
                        break;
                    }
                    target->ReleaseTypeAttr(attr);
                }
            }
        }
        return res;
    }
    default:
        return base;
    }
}

bool make_ref_variant(VARIANT& ref_out, VARIANT& backing) noexcept {
    switch (backing.vt) {
    case VT_VARIANT:  ref_out.pvarVal   = &backing; break;
    case VT_I2:       ref_out.piVal     = &backing.iVal; break;
    case VT_I4:       ref_out.plVal     = &backing.lVal; break;
    case VT_R4:       ref_out.pfltVal   = &backing.fltVal; break;
    case VT_R8:       ref_out.pdblVal   = &backing.dblVal; break;
    case VT_CY:       ref_out.pcyVal    = &backing.cyVal; break;
    case VT_DATE:     ref_out.pdate     = &backing.date; break;
    case VT_BSTR:     ref_out.pbstrVal  = &backing.bstrVal; break;
    case VT_DISPATCH: ref_out.ppdispVal = &backing.pdispVal; break;
    case VT_ERROR:    ref_out.pscode    = &backing.scode; break;
    case VT_BOOL:     ref_out.pboolVal  = &backing.boolVal; break;
    case VT_UNKNOWN:  ref_out.ppunkVal  = &backing.punkVal; break;
    case VT_DECIMAL:  ref_out.pdecVal   = &backing.decVal; break;
    case VT_I1:       ref_out.pcVal     = &backing.cVal; break;
    case VT_UI1:      ref_out.pbVal     = &backing.bVal; break;
    case VT_UI2:      ref_out.puiVal    = &backing.uiVal; break;
    case VT_UI4:      ref_out.pulVal    = &backing.ulVal; break;
    case VT_I8:       ref_out.pllVal    = &backing.llVal; break;
    case VT_UI8:      ref_out.pullVal   = &backing.ullVal; break;
    case VT_INT:      ref_out.pintVal   = &backing.intVal; break;
    case VT_UINT:     ref_out.puintVal  = &backing.uintVal; break;
    case VT_HRESULT:  ref_out.plVal     = &backing.lVal; break;
    default:
        return false;
    }
    ref_out.vt = static_cast<VARTYPE>(backing.vt | VT_BYREF);
    return true;
}

bool fill_data_inf(
    const VARIANT& source,
    uint32_t target_dt,
    EasyMDataInf* output,
    bool by_ref) noexcept {
    if (!output) {
        return false;
    }
    if ((source.vt & VT_TYPEMASK) == VT_RECORD) {
        return false;
    }

    if (is_com_lib_packed_object(target_dt)) {
        target_dt = EASY_TYPE_COM_OBJECT;
    } else if (is_variant_type(target_dt)) {
        if (by_ref) {
            const EasyMDataInf slot = read_slot(output);
            if (slot.value.pp_compound_data && *slot.value.pp_compound_data) {
                VARIANT* dst = as_win_variant(static_cast<EasyVariantStorage*>(*slot.value.pp_compound_data));
                (void)VariantClear(dst);
                memset(dst, 0, sizeof(VARIANT));
                VariantInit(dst);
                (void)VariantCopyInd(dst, &source);
            }
        } else {
            EasyVariantStorage* dst = alloc_variant_storage();
            if (!dst) {
                return false;
            }
            (void)VariantCopyInd(as_win_variant(dst), &source);
            write_compound(output, host_resolve_win32_type(EASY_ORDINAL_VARIANT), dst);
        }
        return true;
    }

    if (target_dt == EASY_SDT_BIN) {
        SmallBuf<uint8_t, 256> bytes;
        (void)variant_extract_bin_bytes(source, bytes);
        if (by_ref) {
            const EasyMDataInf slot = read_slot(output);
            if (slot.value.pp_bin) {
                host_free(*slot.value.pp_bin);
                *slot.value.pp_bin = clone_easy_bin(bytes.data(), bytes.size());
            }
        } else {
            write_host_bin(output, bytes.data(), bytes.size());
        }
        return true;
    }

    ScopedVariant sv;
    if (FAILED(VariantCopyInd(&sv.v, &source))) {
        return false;
    }

    VARTYPE target_vt = VT_EMPTY;
    if (target_dt == EASY_SDT_BYTE)           target_vt = VT_UI1;
    else if (target_dt == EASY_SDT_SHORT)     target_vt = VT_I2;
    else if (target_dt == EASY_SDT_UINT16)    target_vt = VT_UI2;
    else if (target_dt == EASY_SDT_INT)       target_vt = VT_I4;
    else if (target_dt == EASY_SDT_UINT32)    target_vt = VT_UI4;
    else if (target_dt == EASY_SDT_INT64)     target_vt = VT_I8;
    else if (target_dt == EASY_SDT_UINT64)    target_vt = VT_UI8;
    else if (target_dt == EASY_SDT_INT_PTR)   target_vt = (sizeof(void*) == 8) ? VT_I8 : VT_I4;
    else if (target_dt == EASY_SDT_PTR)       target_vt = (sizeof(void*) == 8) ? VT_UI8 : VT_UI4;
    else if (target_dt == EASY_SDT_FLOAT)     target_vt = VT_R4;
    else if (target_dt == EASY_SDT_DOUBLE)    target_vt = VT_R8;
    else if (target_dt == EASY_SDT_DATE_TIME) target_vt = VT_DATE;
    else if (target_dt == EASY_SDT_BOOL)      target_vt = VT_BOOL;
    else if (target_dt == EASY_SDT_TEXT)      target_vt = VT_BSTR;
    else if (is_com_object_type(target_dt))   target_vt = VT_UNKNOWN;
    else return false;

    if (sv.v.vt != target_vt) {
        if (is_com_object_type(target_dt) && sv.v.vt == VT_DISPATCH) {
            ComPtr<IUnknown> unk;
            if (sv.v.pdispVal) {
                (void)sv.v.pdispVal->QueryInterface(IID_IUnknown, unk.put_void());
            }
            sv.clear();
            sv.v.vt = VT_UNKNOWN;
            sv.v.punkVal = unk.detach();
        } else if (FAILED(VariantChangeType(&sv.v, &sv.v, 0, target_vt))) {
            return false;
        }
    }

    if (target_dt == EASY_SDT_BYTE) {
        if (by_ref) {
            const EasyMDataInf slot = read_slot(output);
            if (slot.value.p_byte) *slot.value.p_byte = sv.v.bVal;
        } else {
            write_byte(output, sv.v.bVal);
        }
        return true;
    }
    if (target_dt == EASY_SDT_SHORT) {
        if (by_ref) {
            const EasyMDataInf slot = read_slot(output);
            if (slot.value.p_short) *slot.value.p_short = sv.v.iVal;
        } else {
            write_short(output, sv.v.iVal);
        }
        return true;
    }
    if (target_dt == EASY_SDT_UINT16) {
        if (by_ref) {
            const EasyMDataInf slot = read_slot(output);
            if (slot.value.p_uint16) *slot.value.p_uint16 = sv.v.uiVal;
        } else {
            write_uint16(output, sv.v.uiVal);
        }
        return true;
    }
    if (target_dt == EASY_SDT_INT) {
        if (by_ref) {
            const EasyMDataInf slot = read_slot(output);
            if (slot.value.p_int) *slot.value.p_int = sv.v.lVal;
        } else {
            write_int(output, sv.v.lVal);
        }
        return true;
    }
    if (target_dt == EASY_SDT_UINT32) {
        if (by_ref) {
            const EasyMDataInf slot = read_slot(output);
            if (slot.value.p_uint) *slot.value.p_uint = sv.v.ulVal;
        } else {
            write_uint32(output, sv.v.ulVal);
        }
        return true;
    }
    if (target_dt == EASY_SDT_INT64) {
        if (by_ref) {
            const EasyMDataInf slot = read_slot(output);
            if (slot.value.p_int64) *slot.value.p_int64 = sv.v.llVal;
        } else {
            write_int64(output, sv.v.llVal);
        }
        return true;
    }
    if (target_dt == EASY_SDT_UINT64) {
        if (by_ref) {
            const EasyMDataInf slot = read_slot(output);
            if (slot.value.p_uint64) *slot.value.p_uint64 = sv.v.ullVal;
        } else {
            write_uint64(output, sv.v.ullVal);
        }
        return true;
    }
    if (target_dt == EASY_SDT_INT_PTR) {
#if defined(_WIN64)
        const intptr_t v = static_cast<intptr_t>(sv.v.llVal);
#else
        const intptr_t v = static_cast<intptr_t>(sv.v.lVal);
#endif
        if (by_ref) {
            const EasyMDataInf slot = read_slot(output);
            if (slot.value.p_intptr) *slot.value.p_intptr = v;
        } else {
            write_intptr(output, v);
        }
        return true;
    }
    if (target_dt == EASY_SDT_PTR) {
#if defined(_WIN64)
        const uintptr_t v = static_cast<uintptr_t>(sv.v.ullVal);
#else
        const uintptr_t v = static_cast<uintptr_t>(sv.v.ulVal);
#endif
        if (by_ref) {
            const EasyMDataInf slot = read_slot(output);
            if (slot.value.p_uintptr) *slot.value.p_uintptr = v;
        } else {
            write_uintptr(output, v);
        }
        return true;
    }
    if (target_dt == EASY_SDT_FLOAT) {
        if (by_ref) {
            const EasyMDataInf slot = read_slot(output);
            if (slot.value.p_float) *slot.value.p_float = sv.v.fltVal;
        } else {
            write_float(output, sv.v.fltVal);
        }
        return true;
    }
    if (target_dt == EASY_SDT_DOUBLE) {
        if (by_ref) {
            const EasyMDataInf slot = read_slot(output);
            if (slot.value.p_double) *slot.value.p_double = sv.v.dblVal;
        } else {
            write_double(output, sv.v.dblVal);
        }
        return true;
    }
    if (target_dt == EASY_SDT_DATE_TIME) {
        if (by_ref) {
            const EasyMDataInf slot = read_slot(output);
            if (slot.value.p_date) *slot.value.p_date = sv.v.date;
        } else {
            write_date(output, sv.v.date);
        }
        return true;
    }
    if (target_dt == EASY_SDT_BOOL) {
        const bool b = sv.v.boolVal != VARIANT_FALSE;
        if (by_ref) {
            const EasyMDataInf slot = read_slot(output);
            if (slot.value.p_bool) *slot.value.p_bool = b ? 1 : 0;
        } else {
            write_bool(output, b);
        }
        return true;
    }
    if (target_dt == EASY_SDT_TEXT) {
        char* cloned = alloc_host_text_from_bstr(sv.v.bstrVal);
        if (by_ref) {
            const EasyMDataInf slot = read_slot(output);
            if (slot.value.pp_text) {
                host_free(*slot.value.pp_text);
                *slot.value.pp_text = cloned;
            } else {
                host_free(cloned);
            }
        } else {
            EasyMDataValue val{};
            val.text_ptr = cloned;
            write_slot(output, EASY_SDT_TEXT, val);
        }
        return true;
    }
    if (is_com_object_type(target_dt)) {
        EasyComObjectStorage* dst = nullptr;
        if (by_ref) {
            const EasyMDataInf slot = read_slot(output);
            if (!slot.value.pp_compound_data || !*slot.value.pp_compound_data) {
                return false;
            }
            dst = static_cast<EasyComObjectStorage*>(*slot.value.pp_compound_data);
            (void)host_notify(EASY_NRS_FREE_COM_OBJECT, reinterpret_cast<uintptr_t>(dst), 0);
            free_com_obj_storage(dst);
        } else {
            dst = alloc_com_obj_storage(nullptr, false);
            if (!dst) {
                return false;
            }
            write_compound(output, host_resolve_win32_type(EASY_ORDINAL_COM_OBJECT), dst);
        }
        dst->unk = sv.v.punkVal;
        if (dst->unk) {
            static_cast<IUnknown*>(dst->unk)->AddRef();
        }
        return true;
    }
    return false;
}

bool marshal_com_argument_impl(const EasyMDataInf* arg, VARTYPE preferred_vt, VARIANT& out) noexcept {
    (void)VariantClear(&out);
    memset(&out, 0, sizeof(out));
    VariantInit(&out);
    if (!arg) {
        return false;
    }

    const EasyMDataInf slot = read_slot(arg);
    const bool by_ref = (slot.dt_data_type & EASY_DT_IS_VAR) != 0;
    const uint32_t raw_dt = slot.dt_data_type & ~EASY_DT_IS_VAR;

    if (raw_dt == EASY_SDT_NULL) {
        out.vt = VT_ERROR;
        out.scode = DISP_E_PARAMNOTFOUND;
        return true;
    }

    if (raw_dt == EASY_SDT_BIN) {
        const uint8_t* raw_bin = nullptr;
        if (by_ref) {
            raw_bin = slot.value.pp_bin ? *slot.value.pp_bin : nullptr;
        } else {
            raw_bin = slot.value.bin_ptr;
        }
        const uint8_t* data = nullptr;
        size_t len = 0;
        (void)read_easy_bin(raw_bin, data, len);
        if (len > static_cast<size_t>(ULONG_MAX)) {
            return false;
        }
        SAFEARRAYBOUND bound{};
        bound.cElements = static_cast<ULONG>(len);
        bound.lLbound = 0;
        SAFEARRAY* psa = SafeArrayCreate(VT_UI1, 1, &bound);
        if (!psa) {
            return false;
        }
        void* p = nullptr;
        if (SUCCEEDED(SafeArrayAccessData(psa, &p))) {
            if (len > 0 && data && p) {
                memcpy(p, data, len);
            }
            (void)SafeArrayUnaccessData(psa);
        }
        out.vt = static_cast<VARTYPE>(VT_ARRAY | VT_UI1);
        out.parray = psa;
        return true;
    }

    if (is_variant_type(raw_dt)) {
        const VARIANT* src = nullptr;
        if (by_ref) {
            if (slot.value.pp_compound_data && *slot.value.pp_compound_data) {
                src = as_win_variant(static_cast<const EasyVariantStorage*>(*slot.value.pp_compound_data));
            }
        } else if (slot.value.compound_data) {
            src = as_win_variant(static_cast<const EasyVariantStorage*>(slot.value.compound_data));
        }
        if (src) {
            return SUCCEEDED(VariantCopyInd(&out, src));
        }
        return true;
    }

    if (is_com_object_type(raw_dt) || is_com_lib_packed_object(raw_dt)) {
        const EasyComObjectStorage* obj = nullptr;
        if (by_ref) {
            if (slot.value.pp_compound_data && *slot.value.pp_compound_data) {
                obj = static_cast<const EasyComObjectStorage*>(*slot.value.pp_compound_data);
            }
        } else if (slot.value.compound_data) {
            obj = static_cast<const EasyComObjectStorage*>(slot.value.compound_data);
        }
        auto* unk = obj ? static_cast<IUnknown*>(obj->unk) : nullptr;
        if (preferred_vt == VT_DISPATCH) {
            ComPtr<IDispatch> disp;
            if (unk && SUCCEEDED(unk->QueryInterface(IID_IDispatch, disp.put_void()))) {
                out.vt = VT_DISPATCH;
                out.pdispVal = disp.detach();
                return true;
            }
            out.vt = VT_DISPATCH;
            out.pdispVal = nullptr;
            return true;
        }
        if (preferred_vt == VT_VARIANT || preferred_vt == VT_EMPTY) {
            ComPtr<IDispatch> disp;
            if (unk && SUCCEEDED(unk->QueryInterface(IID_IDispatch, disp.put_void()))) {
                out.vt = VT_DISPATCH;
                out.pdispVal = disp.detach();
                return true;
            }
        }
        out.vt = VT_UNKNOWN;
        out.punkVal = unk;
        if (unk) {
            unk->AddRef();
        }
        return true;
    }

    switch (raw_dt) {
    case EASY_SDT_BYTE:
        out.vt = VT_UI1;
        out.bVal = by_ref ? (slot.value.p_byte ? *slot.value.p_byte : 0u) : slot.value.byte_val;
        return true;
    case EASY_SDT_SHORT:
        out.vt = VT_I2;
        out.iVal = by_ref ? (slot.value.p_short ? *slot.value.p_short : 0) : slot.value.short_val;
        return true;
    case EASY_SDT_UINT16:
        out.vt = VT_UI2;
        out.uiVal = by_ref ? (slot.value.p_uint16 ? *slot.value.p_uint16 : 0u) : slot.value.uint16_val;
        return true;
    case EASY_SDT_INT:
        out.vt = VT_I4;
        out.lVal = by_ref ? (slot.value.p_int ? *slot.value.p_int : 0) : slot.value.int_val;
        return true;
    case EASY_SDT_UINT32:
        out.vt = VT_UI4;
        out.ulVal = by_ref ? (slot.value.p_uint ? *slot.value.p_uint : 0u) : slot.value.uint_val;
        return true;
    case EASY_SDT_INT64: {
        const int64_t v = by_ref ? (slot.value.p_int64 ? *slot.value.p_int64 : 0) : slot.value.int64_val;
        if (preferred_vt == VT_CY) {
            out.vt = VT_CY;
            out.cyVal.int64 = static_cast<LONGLONG>(static_cast<uint64_t>(v) * 10000ULL);
        } else if (preferred_vt == VT_I8) {
            out.vt = VT_I8;
            out.llVal = v;
        } else {
            out.vt = VT_I4;
            out.lVal = static_cast<LONG>(v);
        }
        return true;
    }
    case EASY_SDT_UINT64:
        out.vt = VT_UI8;
        out.ullVal = by_ref ? (slot.value.p_uint64 ? *slot.value.p_uint64 : 0u) : slot.value.uint64_val;
        return true;
    case EASY_SDT_INT_PTR: {
        const intptr_t v = by_ref ? (slot.value.p_intptr ? *slot.value.p_intptr : 0) : slot.value.intptr_val;
#if defined(_WIN64)
        out.vt = VT_I8;
        out.llVal = static_cast<LONGLONG>(v);
#else
        out.vt = VT_I4;
        out.lVal = static_cast<LONG>(v);
#endif
        return true;
    }
    case EASY_SDT_PTR: {
        const uintptr_t v = by_ref ? (slot.value.p_uintptr ? *slot.value.p_uintptr : 0u) : slot.value.uintptr_val;
#if defined(_WIN64)
        out.vt = VT_UI8;
        out.ullVal = static_cast<ULONGLONG>(v);
#else
        out.vt = VT_UI4;
        out.ulVal = static_cast<ULONG>(v);
#endif
        return true;
    }
    case EASY_SDT_FLOAT:
        out.vt = VT_R4;
        out.fltVal = by_ref ? (slot.value.p_float ? *slot.value.p_float : 0.0f) : slot.value.float_val;
        return true;
    case EASY_SDT_DOUBLE:
        out.vt = VT_R8;
        out.dblVal = by_ref ? (slot.value.p_double ? *slot.value.p_double : 0.0) : slot.value.double_val;
        return true;
    case EASY_SDT_BOOL: {
        const int32_t b = by_ref ? (slot.value.p_bool ? *slot.value.p_bool : 0) : slot.value.bool_val;
        out.vt = VT_BOOL;
        out.boolVal = b != 0 ? VARIANT_TRUE : VARIANT_FALSE;
        return true;
    }
    case EASY_SDT_DATE_TIME:
        out.vt = VT_DATE;
        out.date = by_ref ? (slot.value.p_date ? *slot.value.p_date : 0.0) : slot.value.date_val;
        return true;
    case EASY_SDT_TEXT: {
        const char* p = by_ref ? (slot.value.pp_text ? *slot.value.pp_text : nullptr) : slot.value.text_ptr;
        out.vt = VT_BSTR;
        out.bstrVal = host_cstr_to_bstr(p);
        return true;
    }
    default:
        return false;
    }
}

void finish_com_invoke(EasyMDataInf* ret, uint32_t ret_dt, int32_t err_code, const wchar_t* detail) noexcept {
    if (err_code != 0 && ret) {
        if (ret_dt == EASY_SDT_TEXT) {
            write_host_empty_text(ret);
        } else if (ret_dt == EASY_SDT_DOUBLE) {
            write_double(ret, 0.0);
        } else if (ret_dt == EASY_SDT_BOOL) {
            write_bool(ret, false);
        } else if (ret_dt == EASY_SDT_DATE_TIME) {
            write_date(ret, EASY_MIN_OLE_DATE);
        } else if (is_com_object_type(ret_dt)) {
            EasyComObjectStorage* p = alloc_com_obj_storage(nullptr, false);
            write_compound(ret, host_resolve_win32_type(EASY_ORDINAL_COM_OBJECT), p);
        } else if (is_variant_type(ret_dt)) {
            EasyVariantStorage* p = alloc_variant_storage();
            write_compound(ret, host_resolve_win32_type(EASY_ORDINAL_VARIANT), p);
        } else if (ret_dt == EASY_SDT_BIN) {
            write_host_bin(ret, nullptr, 0);
        } else {
            write_null(ret);
        }
    }
    set_com_err(err_code, detail);
}

} // namespace krnln::com

using namespace krnln::com;

extern "C" {

int32_t EASY_COM_CDECL easy_com_marshal_arg_to_variant(
    const EasyMDataInf* arg,
    uint16_t preferred_vt,
    EasyVariantStorage* out_var) {
    try {
        if (!arg || !out_var) {
            return 0;
        }
        ensure_com_init_impl();
        return marshal_com_argument_impl(arg, static_cast<VARTYPE>(preferred_vt), *as_win_variant(out_var)) ? 1 : 0;
    } catch (...) {
        return 0;
    }
}

} // extern "C"
