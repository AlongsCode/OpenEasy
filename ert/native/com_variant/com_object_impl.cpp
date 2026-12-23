#include "com_variant_internal.hpp"

namespace krnln::com {

namespace {

// 1. Thread-Local COM Error State (Trivial POD: Zero TLS Destructor Hazard)

struct ComErrState {
    int32_t code;
    wchar_t detail[1024];
};

thread_local ComErrState g_com_err = {};

void set_com_err(int32_t code, const wchar_t* detail = nullptr) noexcept {
    g_com_err.code = code;
    if (detail && *detail != L'\0') {
        size_t i = 0;
        constexpr size_t kMaxChars = (sizeof(g_com_err.detail) / sizeof(g_com_err.detail[0])) - 1u;
        for (; i < kMaxChars && detail[i] != L'\0'; ++i) {
            g_com_err.detail[i] = detail[i];
        }
        g_com_err.detail[i] = L'\0';
    } else {
        g_com_err.detail[0] = L'\0';
    }
}

const wchar_t* get_com_err_wide() noexcept {
    if (g_com_err.detail[0] != L'\0') {
        return g_com_err.detail;
    }
    switch (g_com_err.code) {
    case 0:   return L"";
    case -1:  return L"对象内容为空";
    case -2:  return L"所指定对象不支持自动化接口 (IDispatch)";
    case -3:  return L"未找到所指定的属性或方法";
    case -4:  return L"无法获取所指定对象的类型信息";
    case -5:  return L"所提供的参数数目过多";
    case -6:  return L"所指定对象不是有效的字体或图片对象";
    case -7:  return L"所提供的参数类型不匹配";
    case -8:  return L"无法将返回值转换为指定的数据类型";
    case -9:  return L"被调用方法或属性抛出异常";
    case -10: return L"对象成员不存在";
    case -11: return L"无效的命名参数";
    case -12: return L"参数类型错误";
    case -13: return L"参数数值溢出";
    case -14: return L"所提供的参数数目错误";
    case -15: return L"缺少必需的参数";
    case -16: return L"未知的接口或成员名称";
    case -17: return L"不支持此调用方式";
    default:  return L"未知的 COM 调用错误";
    }
}

int32_t hresult_to_com_err(HRESULT hr) noexcept {
    switch (hr) {
    case DISP_E_EXCEPTION:        return -9;
    case DISP_E_MEMBERNOTFOUND:   return -10;
    case DISP_E_PARAMNOTFOUND:    return -11;
    case DISP_E_TYPEMISMATCH:
    case DISP_E_BADVARTYPE:       return -12;
    case DISP_E_OVERFLOW:         return -13;
    case DISP_E_BADPARAMCOUNT:    return -14;
    case DISP_E_PARAMNOTOPTIONAL: return -15;
    case DISP_E_UNKNOWNNAME:
    case DISP_E_UNKNOWNINTERFACE: return -16;
    case DISP_E_NONAMEDARGS:
    case DISP_E_NOTACOLLECTION:   return -17;
    default:                      return -18;
    }
}

bool is_com_lib_packed_object(uint32_t dt) noexcept {
    if (is_com_object_type(dt)) {
        return false;
    }
    const uintptr_t ret = host_notify(EASY_NAS_GET_LIB_DATA_TYPE_INFO, static_cast<uintptr_t>(dt), 0);
    if (ret == 0 || ret == ~static_cast<uintptr_t>(0)) {
        return false;
    }
    const auto* info = reinterpret_cast<const LibDataTypeInfoPrefix*>(ret);
    return (info->state & 0x01000000u) != 0u;
}

// 2. RAII Guards for ITypeComp Binding, DISPPARAMS Args & EXCEPINFO

struct ScopedTypeBinding {
    ComPtr<ITypeInfo> owner;
    DESCKIND          kind = DESCKIND_NONE;
    BINDPTR           bp{};

    ScopedTypeBinding() noexcept = default;
    ~ScopedTypeBinding() noexcept { reset(); }

    ScopedTypeBinding(const ScopedTypeBinding&) = delete;
    ScopedTypeBinding& operator=(const ScopedTypeBinding&) = delete;

    void reset() noexcept {
        if (owner) {
            if (kind == DESCKIND_FUNCDESC && bp.lpfuncdesc) {
                owner->ReleaseFuncDesc(bp.lpfuncdesc);
            } else if ((kind == DESCKIND_VARDESC || kind == DESCKIND_IMPLICITAPPOBJ) && bp.lpvardesc) {
                owner->ReleaseVarDesc(bp.lpvardesc);
            } else if (kind == DESCKIND_TYPECOMP && bp.lptcomp) {
                bp.lptcomp->Release();
            }
        }
        kind = DESCKIND_NONE;
        memset(&bp, 0, sizeof(bp));
        owner.reset();
    }
};

struct ScopedArgVariants {
    SmallBuf<VARIANT, 8> values;
    SmallBuf<VARIANT, 8> refs;

    bool init(size_t count) noexcept {
        if (!values.resize_zero(count) || !refs.resize_zero(count)) {
            return false;
        }
        for (size_t i = 0; i < count; ++i) {
            VariantInit(&values[i]);
            VariantInit(&refs[i]);
        }
        return true;
    }

    void clear() noexcept {
        for (size_t i = 0; i < values.size(); ++i) {
            if ((values[i].vt & VT_BYREF) == 0) {
                (void)VariantClear(&values[i]);
            }
            (void)VariantClear(&refs[i]);
        }
        values.reset();
        refs.reset();
    }

    ~ScopedArgVariants() noexcept { clear(); }
};

struct ScopedExcepInfo {
    EXCEPINFO info{};

    ScopedExcepInfo() noexcept = default;
    ~ScopedExcepInfo() noexcept { reset(); }

    ScopedExcepInfo(const ScopedExcepInfo&) = delete;
    ScopedExcepInfo& operator=(const ScopedExcepInfo&) = delete;

    void reset() noexcept {
        if (info.bstrSource) {
            SysFreeString(info.bstrSource);
        }
        if (info.bstrDescription) {
            SysFreeString(info.bstrDescription);
        }
        if (info.bstrHelpFile) {
            SysFreeString(info.bstrHelpFile);
        }
        memset(&info, 0, sizeof(info));
    }
};

// 3. TypeInfo / Automation Marshaling & Invocation Helpers

VARTYPE get_vartype_from_typedesc(ITypeInfo* owner, const TYPEDESC* td, int depth = 0) noexcept {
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

void finish_com_invoke(EasyMDataInf* ret, uint32_t ret_dt, int32_t err_code, const wchar_t* detail = nullptr) noexcept {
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

// 4. CLSID / IID / Picture / Font Helpers

bool parse_clsid_or_progid(const WideBuf& text, CLSID& out_clsid) noexcept {
    out_clsid = GUID_NULL;
    if (text.empty()) {
        return false;
    }
    const wchar_t* w = text.c_str();
    if (w[0] == L'{' && SUCCEEDED(CLSIDFromString(w, &out_clsid))) {
        return true;
    }
    if (SUCCEEDED(CLSIDFromProgID(w, &out_clsid))) {
        return true;
    }
    if (SUCCEEDED(CLSIDFromString(w, &out_clsid))) {
        return true;
    }
    return false;
}

bool resolve_iid_from_name(const wchar_t* name, IID& out_iid) noexcept {
    out_iid = GUID_NULL;
    if (!name || *name == L'\0') {
        out_iid = IID_IDispatch;
        return true;
    }
    if (name[0] == L'{') {
        return SUCCEEDED(IIDFromString(name, &out_iid));
    }
    if (_wcsicmp(name, L"IUnknown") == 0)     { out_iid = IID_IUnknown; return true; }
    if (_wcsicmp(name, L"IDispatch") == 0)    { out_iid = IID_IDispatch; return true; }
    if (_wcsicmp(name, L"IPicture") == 0)     { out_iid = IID_IPicture; return true; }
    if (_wcsicmp(name, L"IPictureDisp") == 0) { out_iid = IID_IPictureDisp; return true; }
    if (_wcsicmp(name, L"IFont") == 0)        { out_iid = IID_IFont; return true; }
    if (_wcsicmp(name, L"IFontDisp") == 0)    { out_iid = IID_IFontDisp; return true; }

    HKEY h_root = nullptr;
    if (RegOpenKeyExW(HKEY_CLASSES_ROOT, L"Interface", 0, KEY_READ, &h_root) == ERROR_SUCCESS && h_root) {
        wchar_t subkey[128]{};
        wchar_t val[256]{};
        for (DWORD idx = 0;; ++idx) {
            DWORD sublen = static_cast<DWORD>(sizeof(subkey) / sizeof(subkey[0]));
            if (RegEnumKeyExW(h_root, idx, subkey, &sublen, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) {
                break;
            }
            DWORD val_bytes = sizeof(val);
            DWORD reg_ty = 0;
            if (RegGetValueW(h_root, subkey, nullptr, RRF_RT_REG_SZ, &reg_ty, val, &val_bytes) == ERROR_SUCCESS) {
                val[(sizeof(val) / sizeof(val[0])) - 1] = L'\0';
                if (_wcsicmp(val, name) == 0) {
                    const bool ok = SUCCEEDED(IIDFromString(subkey, &out_iid));
                    RegCloseKey(h_root);
                    return ok;
                }
            }
        }
        RegCloseKey(h_root);
    }

    return SUCCEEDED(IIDFromString(name, &out_iid));
}

int32_t get_font_points(const LOGFONTW& lf) noexcept {
    HDC hdc = GetDC(nullptr);
    int log_y = 96;
    if (hdc) {
        log_y = GetDeviceCaps(hdc, LOGPIXELSY);
        ReleaseDC(nullptr, hdc);
    }
    if (log_y <= 0) {
        return 9;
    }
    const int64_t h = lf.lfHeight < 0 ? -static_cast<int64_t>(lf.lfHeight) : static_cast<int64_t>(lf.lfHeight);
    return static_cast<int32_t>((h * 72 + log_y / 2) / log_y);
}

bool encode_hbitmap_to_bmp(HBITMAP hbmp, SmallBuf<uint8_t, 256>& out) noexcept {
    out.reset();
    if (!hbmp) {
        return false;
    }
    BITMAP bm{};
    if (GetObjectW(hbmp, sizeof(bm), &bm) != sizeof(bm) || bm.bmWidth <= 0 || bm.bmHeight <= 0) {
        return false;
    }
    const uint64_t w = static_cast<uint64_t>(bm.bmWidth);
    const uint64_t h = static_cast<uint64_t>(bm.bmHeight);
    const uint64_t img_bytes64 = w * 4ULL * h;
    constexpr uint32_t kOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    if (img_bytes64 == 0 || img_bytes64 > static_cast<uint64_t>(UINT32_MAX - kOffBits)) {
        return false;
    }
    const size_t img_bytes = static_cast<size_t>(img_bytes64);

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = bm.bmWidth;
    bmi.bmiHeader.biHeight = bm.bmHeight;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    SmallBuf<uint8_t, 256> pixels;
    if (!pixels.resize_zero(img_bytes)) {
        return false;
    }
    HDC hdc = GetDC(nullptr);
    const int lines = GetDIBits(
        hdc, hbmp, 0, static_cast<UINT>(bm.bmHeight), pixels.data(), &bmi, DIB_RGB_COLORS);
    if (hdc) {
        ReleaseDC(nullptr, hdc);
    }
    if (lines <= 0) {
        return false;
    }

    BITMAPFILEHEADER bfh{};
    bfh.bfType = 0x4D42; // "BM"
    bfh.bfSize = kOffBits + static_cast<uint32_t>(img_bytes);
    bfh.bfOffBits = kOffBits;

    if (!out.reserve(static_cast<size_t>(kOffBits) + img_bytes)) {
        return false;
    }
    return out.append(reinterpret_cast<const uint8_t*>(&bfh), sizeof(bfh)) &&
           out.append(reinterpret_cast<const uint8_t*>(&bmi.bmiHeader), sizeof(bmi.bmiHeader)) &&
           out.append(pixels.data(), img_bytes);
}

HGLOBAL bytes_to_hglobal(const uint8_t* data, size_t len) noexcept {
    HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, len > 0 ? len : 1u);
    if (!hg) {
        return nullptr;
    }
    void* dst = GlobalLock(hg);
    if (!dst) {
        GlobalFree(hg);
        return nullptr;
    }
    if (len > 0 && data) {
        memcpy(dst, data, len);
    } else {
        static_cast<uint8_t*>(dst)[0] = 0;
    }
    GlobalUnlock(hg);
    return hg;
}

} // namespace

} // namespace krnln::com

// Extern "C" Public Exports — ComObject Lifecycle, Helpers & All 27 Commands

using namespace krnln::com;

extern "C" {

void EASY_COM_CDECL easy_com_obj_init(EasyComObjectStorage* storage) {
    try {
        if (!storage) {
            return;
        }
        storage->unk = nullptr;
        storage->data = nullptr;
    } catch (...) {
    }
}

void EASY_COM_CDECL easy_com_obj_clear(EasyComObjectStorage* storage) {
    try {
        free_com_obj_storage(storage);
    } catch (...) {
    }
}

void EASY_COM_CDECL easy_com_obj_copy(EasyComObjectStorage* dst, const EasyComObjectStorage* src) {
    try {
        if (!dst || dst == src) {
            return;
        }
        dst->unk = nullptr;
        dst->data = nullptr;
        if (src && src->unk) {
            dst->unk = src->unk;
            static_cast<IUnknown*>(dst->unk)->AddRef();
        }
    } catch (...) {
    }
}

EasyComObjectStorage* EASY_COM_CDECL easy_com_obj_alloc(void* unk, int32_t add_ref) {
    try {
        return alloc_com_obj_storage(static_cast<IUnknown*>(unk), add_ref != 0);
    } catch (...) {
        return nullptr;
    }
}

int32_t EASY_COM_CDECL easy_com_font_from_ifont(void* unk_raw, EasyFontData* out_font, int32_t* out_err_code) {
    try {
        ensure_com_init_impl();
        LOGFONTW lf{};
        int32_t points = 9;
        int32_t err = 0;

        auto* src = static_cast<IUnknown*>(unk_raw);
        ComPtr<IFont> font;
        if (!src) {
            err = -1;
        } else if (FAILED(src->QueryInterface(IID_IFont, font.put_void())) || !font) {
            err = -6;
        } else {
            HFONT hfont = nullptr;
            CY cy_sz{};
            if (FAILED(font->get_hFont(&hfont)) || FAILED(font->get_Size(&cy_sz))) {
                err = -6;
            } else {
                GetObjectW(hfont, sizeof(lf), &lf);
                const long long pts = llround(currency_to_double(cy_sz));
                points = static_cast<int32_t>(pts < 0 ? -pts : pts);
            }
        }

        if (err != 0) {
            GetObjectW(GetStockObject(DEFAULT_GUI_FONT), sizeof(lf), &lf);
            points = get_font_points(lf);
        }

        if (out_err_code) {
            *out_err_code = err;
        }
        if (out_font) {
            size_t flen = 0;
            while (flen < LF_FACESIZE && lf.lfFaceName[flen] != L'\0') {
                ++flen;
            }
            out_font->orient    = lf.lfOrientation;
            out_font->bold      = lf.lfWeight >= FW_BOLD ? 1 : 0;
            out_font->italic    = lf.lfItalic != 0 ? 1 : 0;
            out_font->strikeout = lf.lfStrikeOut != 0 ? 1 : 0;
            out_font->underline = lf.lfUnderline != 0 ? 1 : 0;
            out_font->points    = points;
            out_font->face_name = alloc_host_text_from_wide(lf.lfFaceName, flen);
        }
        return err == 0 ? 1 : 0;
    } catch (...) {
        if (out_err_code) {
            *out_err_code = -6;
        }
        return 0;
    }
}

void* EASY_COM_CDECL easy_com_ifont_from_font(const EasyFontData* font) {
    try {
        if (!font) {
            return nullptr;
        }
        ensure_com_init_impl();

        LOGFONTW stock{};
        GetObjectW(GetStockObject(DEFAULT_GUI_FONT), sizeof(stock), &stock);

        WideBuf wface;
        if (font->face_name && *font->face_name != '\0') {
            (void)host_cstr_to_wide(font->face_name, wface);
        }
        if (wface.empty()) {
            (void)wface.assign_cstr(L"宋体");
        }

        FONTDESC fd{};
        fd.cbSizeofstruct = sizeof(FONTDESC);
        fd.lpstrName      = wface.data();
        fd.cySize         = double_to_currency(font->points < 0 ? 0.0 : static_cast<double>(font->points));
        fd.sWeight        = font->bold != 0 ? static_cast<SHORT>(FW_BOLD) : static_cast<SHORT>(FW_NORMAL);
        fd.sCharset       = static_cast<SHORT>(stock.lfCharSet);
        fd.fItalic        = font->italic != 0 ? TRUE : FALSE;
        fd.fUnderline     = font->underline != 0 ? TRUE : FALSE;
        fd.fStrikethrough = font->strikeout != 0 ? TRUE : FALSE;

        ComPtr<IDispatch> fdisp;
        if (FAILED(OleCreateFontIndirect(&fd, IID_IFontDisp, fdisp.put_void())) || !fdisp) {
            return nullptr;
        }
        ComPtr<IUnknown> unk;
        if (FAILED(fdisp->QueryInterface(IID_IUnknown, unk.put_void())) || !unk) {
            return nullptr;
        }
        return unk.detach();
    } catch (...) {
        return nullptr;
    }
}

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

void EASY_COM_CDECL easy_com_cmd_copy(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        write_null(ret);
        EasyMDataInf s0{};
        EasyMDataInf s1{};
        if (!arg_at(args, argc, 0, s0) || !arg_at(args, argc, 1, s1)) {
            return;
        }
        easy_com_obj_copy(
            static_cast<EasyComObjectStorage*>(s0.value.compound_data),
            static_cast<const EasyComObjectStorage*>(s1.value.compound_data));
    } catch (...) {
        write_null(ret);
    }
}

void EASY_COM_CDECL easy_com_cmd_clear(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        write_null(ret);
        EasyMDataInf s0{};
        if (arg_at(args, argc, 0, s0)) {
            free_com_obj_storage(static_cast<EasyComObjectStorage*>(s0.value.compound_data));
        }
    } catch (...) {
        write_null(ret);
    }
}

void EASY_COM_CDECL easy_com_cmd_create_object(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        write_bool(ret, false);
        ensure_com_init_impl();

        EasyMDataInf s0{};
        EasyMDataInf s1{};
        if (!arg_at(args, argc, 0, s0) || !arg_at(args, argc, 1, s1)) {
            return;
        }
        auto* dst = static_cast<EasyComObjectStorage*>(s0.value.compound_data);
        if (!dst) {
            return;
        }
        free_com_obj_storage(dst);

        WideBuf target;
        if (s1.dt_data_type == EASY_SDT_TEXT) {
            (void)host_cstr_to_wide(s1.value.text_ptr, target);
        }
        CLSID clsid{};
        if (!parse_clsid_or_progid(target, clsid)) {
            return;
        }

        // Optional type library file (arg 2).
        EasyMDataInf s2{};
        if (arg_at(args, argc, 2, s2) && s2.dt_data_type == EASY_SDT_TEXT && s2.value.text_ptr && *s2.value.text_ptr) {
            WideBuf wtlb;
            if (host_cstr_to_wide(s2.value.text_ptr, wtlb) && !wtlb.empty()) {
                ComPtr<ITypeLib> tlib;
                if (SUCCEEDED(LoadTypeLibEx(wtlb.c_str(), REGKIND_NONE, tlib.put())) && tlib) {
                    ComPtr<ITypeInfo> ti;
                    (void)tlib->GetTypeInfoOfGuid(clsid, ti.put());
                }
            }
        }

        ComPtr<IUnknown> unk;
        const HRESULT hr = CoCreateInstance(clsid, nullptr, CLSCTX_ALL, IID_IUnknown, unk.put_void());
        if (FAILED(hr) || !unk) {
            return;
        }
        dst->unk = unk.detach();
        dst->data = nullptr;
        write_bool(ret, true);
    } catch (...) {
        write_bool(ret, false);
    }
}

void EASY_COM_CDECL easy_com_cmd_get_object(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        write_bool(ret, false);
        ensure_com_init_impl();

        EasyMDataInf s0{};
        EasyMDataInf s1{};
        if (!arg_at(args, argc, 0, s0) || !arg_at(args, argc, 1, s1)) {
            return;
        }
        auto* dst = static_cast<EasyComObjectStorage*>(s0.value.compound_data);
        if (!dst) {
            return;
        }
        free_com_obj_storage(dst);

        WideBuf target;
        if (s1.dt_data_type == EASY_SDT_TEXT) {
            (void)host_cstr_to_wide(s1.value.text_ptr, target);
        }
        if (target.empty()) {
            return;
        }

        ComPtr<IUnknown> unk;
        CLSID clsid{};
        if (parse_clsid_or_progid(target, clsid)) {
            if (SUCCEEDED(GetActiveObject(clsid, nullptr, unk.put())) && unk) {
                dst->unk = unk.detach();
                dst->data = nullptr;
                write_bool(ret, true);
                return;
            }
        }

        if (SUCCEEDED(CoGetObject(target.c_str(), nullptr, IID_IUnknown, unk.put_void())) && unk) {
            dst->unk = unk.detach();
            dst->data = nullptr;
            write_bool(ret, true);
        }
    } catch (...) {
        write_bool(ret, false);
    }
}

void EASY_COM_CDECL easy_com_cmd_is_empty(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        bool empty = true;
        EasyMDataInf s0{};
        if (arg_at(args, argc, 0, s0) && s0.value.compound_data) {
            const auto* obj = static_cast<const EasyComObjectStorage*>(s0.value.compound_data);
            if (obj->unk) {
                empty = false;
            }
        }
        write_bool(ret, empty);
    } catch (...) {
        write_bool(ret, true);
    }
}

void EASY_COM_CDECL easy_com_cmd_is_equal(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        write_bool(ret, false);
        EasyMDataInf s0{};
        EasyMDataInf s1{};
        if (!arg_at(args, argc, 0, s0) || !arg_at(args, argc, 1, s1)) {
            return;
        }
        const auto* a = static_cast<const EasyComObjectStorage*>(s0.value.compound_data);
        const auto* b = static_cast<const EasyComObjectStorage*>(s1.value.compound_data);
        auto* ua = a ? static_cast<IUnknown*>(a->unk) : nullptr;
        auto* ub = b ? static_cast<IUnknown*>(b->unk) : nullptr;
        if (ua == ub) {
            write_bool(ret, true);
            return;
        }
        if (!ua || !ub) {
            return;
        }
        ComPtr<IUnknown> ca;
        ComPtr<IUnknown> cb;
        if (SUCCEEDED(ua->QueryInterface(IID_IUnknown, ca.put_void())) &&
            SUCCEEDED(ub->QueryInterface(IID_IUnknown, cb.put_void()))) {
            write_bool(ret, ca.get() == cb.get());
        }
    } catch (...) {
        write_bool(ret, false);
    }
}

void EASY_COM_CDECL easy_com_cmd_create_pic_disp_obj(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        write_bool(ret, false);
        ensure_com_init_impl();

        EasyMDataInf s0{};
        EasyMDataInf s1{};
        if (!arg_at(args, argc, 0, s0) || !arg_at(args, argc, 1, s1)) {
            return;
        }
        auto* dst = static_cast<EasyComObjectStorage*>(s0.value.compound_data);
        if (!dst || s1.dt_data_type != EASY_SDT_BIN) {
            return;
        }
        const uint8_t* bytes = nullptr;
        size_t len = 0;
        (void)read_easy_bin(s1.value.bin_ptr, bytes, len);
        if (!bytes || len == 0 || len > static_cast<size_t>(LONG_MAX)) {
            return;
        }

        ComPtr<IDispatch> pic_disp;

        // Path 1: OleLoadPicture directly for BMP / JPG / GIF / ICO / WMF / EMF.
        HGLOBAL hg = bytes_to_hglobal(bytes, len);
        if (hg) {
            ComPtr<IStream> stm;
            if (SUCCEEDED(CreateStreamOnHGlobal(hg, TRUE, stm.put())) && stm) {
                if (FAILED(OleLoadPicture(
                        stm.get(),
                        static_cast<LONG>(len),
                        FALSE,
                        IID_IPictureDisp,
                        pic_disp.put_void()))) {
                    pic_disp.reset();
                }
            } else {
                GlobalFree(hg);
            }
        }

        // Path 2: Optional host image decoder callback (e.g. PNG / PCX / CUR).
        if (!pic_disp) {
            const EasyComHostApi api = snapshot_host_api();
            if (api.decode_picture_handle) {
                int32_t is_icon = 0;
                void* handle = api.decode_picture_handle(bytes, len, &is_icon);
                if (handle) {
                    PICTDESC pd{};
                    pd.cbSizeofstruct = sizeof(PICTDESC);
                    if (is_icon != 0) {
                        pd.picType = PICTYPE_ICON;
                        pd.icon.hicon = static_cast<HICON>(handle);
                        if (FAILED(OleCreatePictureIndirect(&pd, IID_IPictureDisp, TRUE, pic_disp.put_void()))) {
                            DestroyIcon(static_cast<HICON>(handle));
                        }
                    } else {
                        pd.picType = PICTYPE_BITMAP;
                        pd.bmp.hbitmap = static_cast<HBITMAP>(handle);
                        pd.bmp.hpal = nullptr;
                        if (FAILED(OleCreatePictureIndirect(&pd, IID_IPictureDisp, TRUE, pic_disp.put_void()))) {
                            DeleteObject(static_cast<HBITMAP>(handle));
                        }
                    }
                }
            }
        }

        if (!pic_disp) {
            return;
        }
        ComPtr<IUnknown> unk;
        if (FAILED(pic_disp->QueryInterface(IID_IUnknown, unk.put_void())) || !unk) {
            return;
        }

        free_com_obj_storage(dst);
        dst->unk = unk.detach();
        dst->data = nullptr;
        write_bool(ret, true);
    } catch (...) {
        write_bool(ret, false);
    }
}

void EASY_COM_CDECL easy_com_cmd_create_font_disp_obj(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        write_bool(ret, false);
        ensure_com_init_impl();

        EasyMDataInf s0{};
        EasyMDataInf s1{};
        if (!arg_at(args, argc, 0, s0) || !arg_at(args, argc, 1, s1)) {
            return;
        }
        auto* dst = static_cast<EasyComObjectStorage*>(s0.value.compound_data);
        const auto* input = static_cast<const EasyFontData*>(s1.value.compound_data);
        if (!dst || !input) {
            return;
        }

        void* unk = easy_com_ifont_from_font(input);
        if (!unk) {
            return;
        }
        free_com_obj_storage(dst);
        dst->unk = unk;
        dst->data = nullptr;
        write_bool(ret, true);
    } catch (...) {
        write_bool(ret, false);
    }
}

void EASY_COM_CDECL easy_com_cmd_get_pic(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        ensure_com_init_impl();
        EasyMDataInf s0{};
        if (arg_at(args, argc, 0, s0) && s0.value.compound_data) {
            const auto* obj = static_cast<const EasyComObjectStorage*>(s0.value.compound_data);
            if (obj->unk) {
                ComPtr<IPicture> pic;
                if (SUCCEEDED(static_cast<IUnknown*>(obj->unk)->QueryInterface(IID_IPicture, pic.put_void())) && pic) {
                    ComPtr<IStream> stm;
                    if (SUCCEEDED(CreateStreamOnHGlobal(nullptr, TRUE, stm.put())) && stm) {
                        LONG written = 0;
                        if (SUCCEEDED(pic->SaveAsFile(stm.get(), TRUE, &written)) && written > 0) {
                            HGLOBAL hg = nullptr;
                            if (SUCCEEDED(GetHGlobalFromStream(stm.get(), &hg)) && hg) {
                                const void* p = GlobalLock(hg);
                                if (p) {
                                    write_host_bin(ret, static_cast<const uint8_t*>(p), static_cast<size_t>(written));
                                    GlobalUnlock(hg);
                                    return;
                                }
                            }
                        }
                    }

                    // Fallback: extract HBITMAP and serialize as 32-bpp BMP.
                    SHORT pic_type = PICTYPE_NONE;
                    OLE_HANDLE hpic = 0;
                    if (SUCCEEDED(pic->get_Type(&pic_type)) && pic_type == PICTYPE_BITMAP &&
                        SUCCEEDED(pic->get_Handle(&hpic)) && hpic != 0) {
                        SmallBuf<uint8_t, 256> bmp_bytes;
                        auto hbmp = reinterpret_cast<HBITMAP>(static_cast<ULONG_PTR>(hpic));
                        if (encode_hbitmap_to_bmp(hbmp, bmp_bytes)) {
                            write_host_bin(ret, bmp_bytes.data(), bmp_bytes.size());
                            return;
                        }
                    }
                }
            }
        }
        write_host_bin(ret, nullptr, 0);
    } catch (...) {
        write_host_bin(ret, nullptr, 0);
    }
}

void EASY_COM_CDECL easy_com_cmd_get_font(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        if (!ret) {
            return;
        }
        ensure_com_init_impl();

        void* src_unk = nullptr;
        EasyMDataInf s0{};
        if (arg_at(args, argc, 0, s0) && s0.value.compound_data) {
            src_unk = static_cast<const EasyComObjectStorage*>(s0.value.compound_data)->unk;
        }

        auto* out = static_cast<EasyFontData*>(host_malloc(sizeof(EasyFontData)));
        int32_t err = 0;
        if (out) {
            memset(out, 0, sizeof(EasyFontData));
            (void)easy_com_font_from_ifont(src_unk, out, &err);
        } else {
            err = src_unk ? -6 : -1;
        }
        write_compound(ret, host_resolve_win32_type(EASY_ORDINAL_FONT), out);
        set_com_err(err);
    } catch (...) {
        write_null(ret);
    }
}

void EASY_COM_CDECL easy_com_cmd_get_error_text(EasyMDataInf* ret, int32_t /*argc*/, const EasyMDataInf* /*args*/) {
    try {
        const wchar_t* w = get_com_err_wide();
        write_host_text_wide(ret, w, wcslen(w));
    } catch (...) {
        write_host_empty_text(ret);
    }
}

void EASY_COM_CDECL easy_com_cmd_view_obj_inf(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        write_null(ret);
        ensure_com_init_impl();

        EasyMDataInf s0{};
        if (!arg_at(args, argc, 0, s0) || !s0.value.compound_data) {
            return;
        }
        const auto* obj = static_cast<const EasyComObjectStorage*>(s0.value.compound_data);
        if (!obj->unk) {
            return;
        }

        ComPtr<IDispatch> disp;
        if (FAILED(static_cast<IUnknown*>(obj->unk)->QueryInterface(IID_IDispatch, disp.put_void())) || !disp) {
            return;
        }

        ComPtr<ITypeInfo> ti;
        if (FAILED(disp->GetTypeInfo(0, GetUserDefaultLCID(), ti.put())) || !ti) {
            return;
        }

        TYPEATTR* attr = nullptr;
        if (FAILED(ti->GetTypeAttr(&attr)) || !attr) {
            return;
        }

        ScopedBstr type_name;
        (void)ti->GetDocumentation(MEMBERID_NIL, type_name.put(), nullptr, nullptr, nullptr);

        WideBuf summary;
        (void)summary.assign_cstr(L"COM Interface: ");
        if (type_name.bstr && SysStringLen(type_name.bstr) > 0) {
            (void)summary.append(type_name.bstr, SysStringLen(type_name.bstr));
        } else {
            (void)summary.append_cstr(L"(unnamed)");
        }
        (void)summary.append_cstr(L"\r\n\r\nMembers:\r\n");

        const UINT max_show = attr->cFuncs < 40u ? attr->cFuncs : 40u;
        for (UINT i = 0; i < max_show; ++i) {
            FUNCDESC* fd = nullptr;
            if (SUCCEEDED(ti->GetFuncDesc(i, &fd)) && fd) {
                ScopedBstr mname;
                if (SUCCEEDED(ti->GetDocumentation(fd->memid, mname.put(), nullptr, nullptr, nullptr)) && mname.bstr) {
                    (void)summary.append_cstr(L"  - ");
                    (void)summary.append(mname.bstr, SysStringLen(mname.bstr));
                    (void)summary.append_cstr(L"\r\n");
                }
                ti->ReleaseFuncDesc(fd);
            }
        }
        if (attr->cFuncs > max_show) {
            (void)summary.append_cstr(L"  ...\r\n");
        }
        ti->ReleaseTypeAttr(attr);

        MessageBoxW(GetActiveWindow(), summary.c_str(), L"COM Object Info", MB_OK | MB_ICONINFORMATION);
    } catch (...) {
        write_null(ret);
    }
}

void EASY_COM_CDECL easy_com_cmd_query_interface(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        write_bool(ret, false);
        ensure_com_init_impl();

        EasyMDataInf s0{};
        EasyMDataInf s1{};
        if (!arg_at(args, argc, 0, s0) || !arg_at(args, argc, 1, s1)) {
            return;
        }
        auto* dst = static_cast<EasyComObjectStorage*>(s0.value.compound_data);
        if (!dst) {
            return;
        }

        WideBuf if_name;
        bool has_if_name = false;
        EasyMDataInf s2{};
        if (arg_at(args, argc, 2, s2) && s2.dt_data_type == EASY_SDT_TEXT) {
            (void)host_cstr_to_wide(s2.value.text_ptr, if_name);
            has_if_name = true;
        }

        const uint32_t src_dt = s1.dt_data_type;
        IUnknown* src_unk = nullptr;
        if (is_com_object_type(src_dt) || is_com_lib_packed_object(src_dt)) {
            const auto* src_obj = static_cast<const EasyComObjectStorage*>(s1.value.compound_data);
            src_unk = src_obj ? static_cast<IUnknown*>(src_obj->unk) : nullptr;
        } else if (is_library_data_type(src_dt)) {
            const EasyUnitRef unit = s1.value.unit;
            const uintptr_t h = host_notify(
                EASY_NRS_GET_UNIT_PTR,
                static_cast<uintptr_t>(unit.form_id),
                static_cast<uintptr_t>(unit.unit_id));
            if (h != 0 && h != ~static_cast<uintptr_t>(0)) {
                IID iid{};
                if (resolve_iid_from_name(has_if_name ? if_name.c_str() : nullptr, iid)) {
                    (void)host_notify(
                        EASY_NRS_GET_COM_INTERFACE_IID,
                        static_cast<uintptr_t>(src_dt),
                        reinterpret_cast<uintptr_t>(&iid));
                }
            }
            return;
        }

        if (!src_unk) {
            return;
        }

        IID target_iid{};
        if (!resolve_iid_from_name(has_if_name ? if_name.c_str() : nullptr, target_iid)) {
            return;
        }

        ComPtr<IUnknown> queried;
        if (FAILED(src_unk->QueryInterface(target_iid, queried.put_void())) || !queried) {
            return;
        }
        free_com_obj_storage(dst);
        dst->unk = queried.detach();
        dst->data = nullptr;
        write_bool(ret, true);
    } catch (...) {
        write_bool(ret, false);
    }
}

void EASY_COM_CDECL easy_com_cmd_invoke(
    EasyMDataInf* ret,
    int32_t argc,
    const EasyMDataInf* args,
    uint32_t ret_dt,
    int32_t mode) {
    try {
        ensure_com_init_impl();
        if (!args || argc < 2) {
            finish_com_invoke(ret, ret_dt, -5);
            return;
        }

        const EasyMDataInf s0 = read_slot(args + 0);
        const auto* obj = static_cast<const EasyComObjectStorage*>(s0.value.compound_data);
        auto* source = obj ? static_cast<IUnknown*>(obj->unk) : nullptr;
        if (!source) {
            finish_com_invoke(ret, ret_dt, -1);
            return;
        }

        ComPtr<IDispatch> dispatch;
        if (FAILED(source->QueryInterface(IID_IDispatch, dispatch.put_void())) || !dispatch) {
            finish_com_invoke(ret, ret_dt, -2);
            return;
        }

        const EasyMDataInf s1 = read_slot(args + 1);
        WideBuf wname;
        if (s1.dt_data_type == EASY_SDT_TEXT) {
            (void)host_cstr_to_wide(s1.value.text_ptr, wname);
        }
        if (wname.empty()) {
            finish_com_invoke(ret, ret_dt, -3);
            return;
        }

        const LCID locale = GetUserDefaultLCID();

        DISPID dispid = DISPID_UNKNOWN;
        WORD invoke_flags = 0;
        int32_t expected = 0;
        bool accepts_extra = true;
        bool has_type_binding = false;
        ELEMDESC* params = nullptr;
        ScopedTypeBinding binding;

        // 1. Prefer ITypeInfo / ITypeComp binding for accurate ByRef & parameter types.
        ComPtr<ITypeInfo> ti;
        ComPtr<ITypeComp> tc;
        if (SUCCEEDED(dispatch->GetTypeInfo(0, locale, ti.put())) && ti &&
            SUCCEEDED(ti->GetTypeComp(tc.put())) && tc) {
            static constexpr WORD kGetModes[]  = { INVOKE_PROPERTYGET, INVOKE_FUNC };
            static constexpr WORD kSetModes[]  = { INVOKE_PROPERTYPUT, INVOKE_PROPERTYPUTREF };
            static constexpr WORD kCallModes[] = {
                INVOKE_FUNC, INVOKE_PROPERTYGET, INVOKE_PROPERTYPUT, INVOKE_PROPERTYPUTREF
            };

            const WORD* modes = kCallModes;
            size_t mode_count = sizeof(kCallModes) / sizeof(kCallModes[0]);
            if (mode == EASY_COM_MODE_GET_PROPERTY) {
                modes = kGetModes;
                mode_count = sizeof(kGetModes) / sizeof(kGetModes[0]);
            } else if (mode == EASY_COM_MODE_SET_PROPERTY) {
                modes = kSetModes;
                mode_count = sizeof(kSetModes) / sizeof(kSetModes[0]);
            }

            const ULONG hash = LHashValOfNameSys(SYS_WIN32, locale, wname.c_str());

            for (size_t mi = 0; mi < mode_count; ++mi) {
                binding.reset();
                if (SUCCEEDED(tc->Bind(
                        wname.data(),
                        hash,
                        modes[mi],
                        binding.owner.put(),
                        &binding.kind,
                        &binding.bp))) {
                    if (binding.kind == DESCKIND_FUNCDESC && binding.bp.lpfuncdesc) {
                        const FUNCDESC* fn_desc = binding.bp.lpfuncdesc;
                        dispid = fn_desc->memid;
                        invoke_flags = static_cast<WORD>(fn_desc->invkind);
                        expected = fn_desc->cParams;
                        accepts_extra = (fn_desc->cParamsOpt == -1);
                        params = fn_desc->lprgelemdescParam;
                        has_type_binding = true;
                        break;
                    }
                    if ((binding.kind == DESCKIND_VARDESC || binding.kind == DESCKIND_IMPLICITAPPOBJ) &&
                        binding.bp.lpvardesc) {
                        VARDESC* vd = binding.bp.lpvardesc;
                        dispid = vd->memid;
                        invoke_flags = INVOKE_PROPERTYGET;
                        expected = 0;
                        accepts_extra = false;
                        if (mode == EASY_COM_MODE_SET_PROPERTY) {
                            expected = 1;
                            params = &vd->elemdescVar;
                            const VARTYPE vt = static_cast<VARTYPE>(
                                get_vartype_from_typedesc(binding.owner.get(), &params->tdesc) & ~VT_BYREF);
                            invoke_flags = ((vt & VT_ARRAY) != 0 || vt == VT_UNKNOWN || vt == VT_DISPATCH)
                                               ? static_cast<WORD>(INVOKE_PROPERTYPUTREF)
                                               : static_cast<WORD>(INVOKE_PROPERTYPUT);
                        }
                        has_type_binding = true;
                        break;
                    }
                    binding.reset();
                }
            }
        }

        // 2. Fallback to IDispatch::GetIDsOfNames.
        if (!has_type_binding) {
            LPOLESTR name_ptr = wname.data();
            if (FAILED(dispatch->GetIDsOfNames(IID_NULL, &name_ptr, 1, locale, &dispid))) {
                finish_com_invoke(ret, ret_dt, -3);
                return;
            }
            if (mode == EASY_COM_MODE_GET_PROPERTY) {
                invoke_flags = DISPATCH_PROPERTYGET;
            } else if (mode == EASY_COM_MODE_SET_PROPERTY) {
                invoke_flags = DISPATCH_PROPERTYPUT;
            } else {
                invoke_flags = DISPATCH_METHOD | DISPATCH_PROPERTYGET;
            }
        }

        // Trim trailing omitted arguments.
        int32_t count = argc - 2;
        while (count > 0) {
            const EasyMDataInf tail = read_slot(args + (count + 1));
            if (tail.dt_data_type == EASY_SDT_NULL) {
                --count;
            } else {
                break;
            }
        }

        if (has_type_binding && count > expected && (!accepts_extra || expected == 0)) {
            finish_com_invoke(ret, ret_dt, -5);
            return;
        }

        const size_t ucount = static_cast<size_t>(count);
        ScopedArgVariants arg_vars;
        if (!arg_vars.init(ucount)) {
            finish_com_invoke(ret, ret_dt, -18);
            return;
        }

        for (size_t i = 0; i < ucount; ++i) {
            const int32_t orig = count - static_cast<int32_t>(i) - 1;
            const EasyMDataInf* a = args + (orig + 2);
            const EasyMDataInf slot = read_slot(a);
            if ((slot.dt_data_type & ~EASY_DT_IS_VAR) == EASY_SDT_NULL) {
                arg_vars.values[i].vt = VT_ERROR;
                arg_vars.values[i].scode = DISP_E_PARAMNOTFOUND;
                continue;
            }

            VARTYPE requested = VT_VARIANT;
            USHORT param_flags = 0;
            if (has_type_binding && params && expected > 0) {
                const int32_t pidx = orig < expected ? orig : (expected - 1);
                requested = get_vartype_from_typedesc(binding.owner.get(), &params[pidx].tdesc);
                param_flags = params[pidx].paramdesc.wParamFlags;
            }

            const bool by_ref = (requested & VT_BYREF) != 0;
            VARIANT& backing = by_ref ? arg_vars.refs[i] : arg_vars.values[i];
            if (!marshal_com_argument_impl(a, static_cast<VARTYPE>(requested & VT_TYPEMASK), backing)) {
                finish_com_invoke(ret, ret_dt, -7);
                return;
            }

            const bool is_out_var =
                by_ref &&
                ((param_flags & PARAMFLAG_FOUT) != 0) &&
                ((slot.dt_data_type & EASY_DT_IS_VAR) != 0);

            if (backing.vt == VT_EMPTY && !is_out_var) {
                arg_vars.values[i].vt = VT_ERROR;
                arg_vars.values[i].scode = DISP_E_PARAMNOTFOUND;
            } else if (by_ref) {
                if ((requested & VT_ARRAY) != 0) {
                    if ((arg_vars.refs[i].vt & (VT_ARRAY | VT_BYREF)) == VT_ARRAY) {
                        arg_vars.values[i].vt = static_cast<VARTYPE>(
                            (arg_vars.refs[i].vt & VT_TYPEMASK) | VT_BYREF | VT_ARRAY);
                        arg_vars.values[i].pparray = &arg_vars.refs[i].parray;
                        continue;
                    }
                } else if (arg_vars.refs[i].vt != VT_ERROR) {
                    const VARTYPE base = static_cast<VARTYPE>(requested & VT_TYPEMASK);
                    if (base == VT_VARIANT) {
                        arg_vars.values[i].vt = VT_VARIANT | VT_BYREF;
                        arg_vars.values[i].pvarVal = &arg_vars.refs[i];
                        continue;
                    }
                    if (base != VT_RECORD) {
                        bool converted = (arg_vars.refs[i].vt == base);
                        if (!converted) {
                            if (base == VT_UNKNOWN && arg_vars.refs[i].vt == VT_DISPATCH) {
                                ComPtr<IUnknown> unk;
                                if (arg_vars.refs[i].pdispVal) {
                                    (void)arg_vars.refs[i].pdispVal->QueryInterface(IID_IUnknown, unk.put_void());
                                }
                                (void)VariantClear(&arg_vars.refs[i]);
                                arg_vars.refs[i].vt = VT_UNKNOWN;
                                arg_vars.refs[i].punkVal = unk.detach();
                                converted = true;
                            } else if (base == VT_DISPATCH && arg_vars.refs[i].vt == VT_UNKNOWN) {
                                ComPtr<IDispatch> d;
                                if (arg_vars.refs[i].punkVal) {
                                    (void)arg_vars.refs[i].punkVal->QueryInterface(IID_IDispatch, d.put_void());
                                }
                                (void)VariantClear(&arg_vars.refs[i]);
                                arg_vars.refs[i].vt = VT_DISPATCH;
                                arg_vars.refs[i].pdispVal = d.detach();
                                converted = true;
                            } else {
                                converted = SUCCEEDED(VariantChangeType(&arg_vars.refs[i], &arg_vars.refs[i], 0, base));
                            }
                        }
                        if (converted && make_ref_variant(arg_vars.values[i], arg_vars.refs[i])) {
                            continue;
                        }
                    }
                }
                arg_vars.values[i] = arg_vars.refs[i];
                memset(&arg_vars.refs[i], 0, sizeof(VARIANT));
                VariantInit(&arg_vars.refs[i]);
            }
        }

        DISPID put_id = DISPID_PROPERTYPUT;
        const bool is_put = (invoke_flags & (DISPATCH_PROPERTYPUT | DISPATCH_PROPERTYPUTREF)) != 0;
        if (is_put && ucount == 0) {
            finish_com_invoke(ret, ret_dt, -14);
            return;
        }
        const bool has_put_named = is_put && ucount > 0;
        DISPPARAMS dp{};
        dp.rgvarg            = ucount > 0 ? arg_vars.values.data() : nullptr;
        dp.rgdispidNamedArgs = has_put_named ? &put_id : nullptr;
        dp.cArgs             = static_cast<UINT>(ucount);
        dp.cNamedArgs        = has_put_named ? 1u : 0u;

        ScopedVariant returned;
        ScopedExcepInfo excep;
        UINT arg_err = UINT_MAX;

        HRESULT hr = dispatch->Invoke(
            dispid,
            IID_NULL,
            locale,
            invoke_flags,
            &dp,
            mode == EASY_COM_MODE_SET_PROPERTY ? nullptr : &returned.v,
            &excep.info,
            &arg_err);

        // Retry with DISPATCH_PROPERTYPUTREF when typelib-less PROPERTYPUT fails on an object value.
        if (FAILED(hr) &&
            !has_type_binding &&
            mode == EASY_COM_MODE_SET_PROPERTY &&
            invoke_flags == DISPATCH_PROPERTYPUT &&
            ucount > 0 &&
            (arg_vars.values[0].vt == VT_DISPATCH || arg_vars.values[0].vt == VT_UNKNOWN)) {
            excep.reset();
            hr = dispatch->Invoke(
                dispid,
                IID_NULL,
                locale,
                DISPATCH_PROPERTYPUTREF,
                &dp,
                nullptr,
                &excep.info,
                &arg_err);
        }

        WideBuf excep_msg;
        if (hr == DISP_E_EXCEPTION) {
            if (excep.info.pfnDeferredFillIn) {
                (void)excep.info.pfnDeferredFillIn(&excep.info);
            }
            if (excep.info.bstrDescription) {
                (void)excep_msg.assign(excep.info.bstrDescription, SysStringLen(excep.info.bstrDescription));
            } else if (excep.info.bstrSource) {
                (void)excep_msg.assign(excep.info.bstrSource, SysStringLen(excep.info.bstrSource));
            }
        }
        excep.reset();

        if (FAILED(hr)) {
            finish_com_invoke(ret, ret_dt, hresult_to_com_err(hr), excep_msg.empty() ? nullptr : excep_msg.c_str());
            return;
        }

        // Write back ByRef PARAMFLAG_FOUT parameters.
        if (has_type_binding && params && expected > 0) {
            for (size_t i = 0; i < ucount; ++i) {
                const int32_t orig = count - static_cast<int32_t>(i) - 1;
                const int32_t pidx = orig < expected ? orig : (expected - 1);
                const EasyMDataInf* a_ptr = args + (orig + 2);
                const EasyMDataInf a_slot = read_slot(a_ptr);
                if ((arg_vars.values[i].vt & VT_BYREF) != 0 &&
                    (a_slot.dt_data_type & EASY_DT_IS_VAR) != 0 &&
                    (params[pidx].paramdesc.wParamFlags & PARAMFLAG_FOUT) != 0) {
                    (void)fill_data_inf(
                        arg_vars.values[i],
                        a_slot.dt_data_type & ~EASY_DT_IS_VAR,
                        const_cast<EasyMDataInf*>(a_ptr),
                        true);
                }
            }
        }

        arg_vars.clear();
        binding.reset();

        if (mode == EASY_COM_MODE_SET_PROPERTY) {
            write_bool(ret, true);
            set_com_err(0);
            return;
        }

        if (ret_dt != EASY_SDT_NULL) {
            if (!fill_data_inf(returned.v, ret_dt, ret, false)) {
                finish_com_invoke(ret, ret_dt, -8);
                return;
            }
        } else {
            write_null(ret);
        }
        set_com_err(0);
    } catch (...) {
        finish_com_invoke(ret, ret_dt, -18);
    }
}

} // extern "C"
