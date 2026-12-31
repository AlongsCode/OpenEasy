#include "com_variant_internal.hpp"

namespace krnln::com {

namespace {

// Zero-initialized SRWLOCK: no dynamic C++ static init/destructor hazards.
SRWLOCK g_host_lock = SRWLOCK_INIT;
EasyComHostApi g_host_api = {};
volatile LONG g_host_api_gen = 1;

thread_local bool g_com_initialized = false;
thread_local LONG t_host_api_gen = 0;
thread_local EasyComHostApi t_host_api = {};

inline bool is_simple_nonowning_vt(VARTYPE vt) noexcept {
    switch (vt) {
    case VT_EMPTY:
    case VT_NULL:
    case VT_I2:
    case VT_I4:
    case VT_R4:
    case VT_R8:
    case VT_CY:
    case VT_DATE:
    case VT_ERROR:
    case VT_BOOL:
    case VT_DECIMAL:
    case VT_I1:
    case VT_UI1:
    case VT_UI2:
    case VT_UI4:
    case VT_I8:
    case VT_UI8:
    case VT_INT:
    case VT_UINT:
        return true;
    default:
        return false;
    }
}

inline void fast_clear_variant_slot(VARIANT* v) noexcept {
    if (is_simple_nonowning_vt(v->vt)) {
        v->vt = VT_EMPTY;
        v->ullVal = 0;
        return;
    }
    if (v->vt == VT_BSTR) {
        if (v->bstrVal) {
            SysFreeString(v->bstrVal);
        }
        v->vt = VT_EMPTY;
        v->bstrVal = nullptr;
        return;
    }
    ensure_com_init_impl();
    (void)VariantClear(v);
    memset(v, 0, sizeof(VARIANT));
}

inline UINT active_gbk_cp() noexcept {
    return IsValidCodePage(936u) ? 936u : CP_ACP;
}

inline const VARIANT* unwrap_variant_byref(const VARIANT* v) noexcept {
    int depth = 0;
    while (v && v->vt == (VT_BYREF | VT_VARIANT) && v->pvarVal && depth < 8) {
        v = v->pvarVal;
        ++depth;
    }
    return v;
}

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

// Shared Internal Implementations

EasyComHostApi snapshot_host_api() noexcept {
    const LONG gen = ReadAcquire(&g_host_api_gen);
    if (t_host_api_gen == gen) {
        return t_host_api;
    }
    AcquireSRWLockShared(&g_host_lock);
    const EasyComHostApi copy = g_host_api;
    const LONG locked_gen = g_host_api_gen;
    ReleaseSRWLockShared(&g_host_lock);
    t_host_api = copy;
    t_host_api_gen = locked_gen;
    return copy;
}

void ensure_com_init_impl() noexcept {
    if (g_com_initialized) {
        return;
    }
    const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (hr == S_FALSE) {
        // Thread already had STA COM initialized; balance our refcount immediately.
        CoUninitialize();
    }
    // S_OK (we initialized STA), S_FALSE (already STA), or RPC_E_CHANGED_MODE (already MTA):
    // mark this thread initialized without registering a risky TLS CoUninitialize destructor.
    g_com_initialized = true;
}

bool host_cstr_to_wide(const char* s, WideBuf& out) noexcept {
    if (!s || *s == '\0') {
        return out.assign(L"", 0);
    }
    const size_t len = strlen(s);
    if (len > static_cast<size_t>(INT_MAX)) {
        return false;
    }
    const int slen = static_cast<int>(len);

    auto try_convert = [&](UINT cp, DWORD flags) noexcept -> bool {
        const int needed = MultiByteToWideChar(cp, flags, s, slen, nullptr, 0);
        if (needed <= 0) {
            return false;
        }
        if (!out.resize_chars(static_cast<size_t>(needed))) {
            return false;
        }
        const int written = MultiByteToWideChar(cp, flags, s, slen, out.data(), needed);
        if (written <= 0) {
            return false;
        }
        out.truncate_chars(static_cast<size_t>(written));
        return true;
    };

    if (host_is_utf8()) {
        if (try_convert(CP_UTF8, MB_ERR_INVALID_CHARS)) {
            return true;
        }
        if (try_convert(active_gbk_cp(), MB_ERR_INVALID_CHARS)) {
            return true;
        }
        return try_convert(CP_UTF8, 0);
    }
    return try_convert(active_gbk_cp(), 0);
}

BSTR host_cstr_to_bstr(const char* s) noexcept {
    if (!s || *s == '\0') {
        return SysAllocStringLen(L"", 0);
    }
    const auto* p = reinterpret_cast<const unsigned char*>(s);
    unsigned char or_all = 0;
    size_t len = 0;
    while (const unsigned char c = p[len]) {
        or_all |= c;
        ++len;
    }
    if (or_all < 0x80u && len <= static_cast<size_t>(UINT_MAX)) {
        BSTR b = SysAllocStringLen(nullptr, static_cast<UINT>(len));
        if (b) {
            for (size_t i = 0; i < len; ++i) {
                b[i] = static_cast<wchar_t>(p[i]);
            }
            b[len] = L'\0';
        }
        return b;
    }
    WideBuf w;
    if (!host_cstr_to_wide(s, w)) {
        return SysAllocStringLen(L"", 0);
    }
    if (w.length() > static_cast<size_t>(UINT_MAX)) {
        return nullptr;
    }
    return SysAllocStringLen(w.c_str(), static_cast<UINT>(w.length()));
}

char* alloc_host_empty_text() noexcept {
    auto* p = static_cast<char*>(host_malloc(1));
    if (p) {
        p[0] = '\0';
    }
    return p;
}

char* alloc_host_text_from_wide(const wchar_t* w, size_t wlen) noexcept {
    if (!w || wlen == 0) {
        return alloc_host_empty_text();
    }
    if (wlen > static_cast<size_t>(INT_MAX)) {
        return alloc_host_empty_text();
    }
    unsigned short or_all = 0;
    for (size_t i = 0; i < wlen; ++i) {
        or_all |= static_cast<unsigned short>(w[i]);
    }
    if (or_all < 0x80u) {
        auto* out = static_cast<char*>(host_malloc(wlen + 1));
        if (!out) {
            return nullptr;
        }
        for (size_t i = 0; i < wlen; ++i) {
            out[i] = static_cast<char>(w[i]);
        }
        out[wlen] = '\0';
        return out;
    }
    const UINT cp = host_is_utf8() ? CP_UTF8 : active_gbk_cp();
    const int needed = WideCharToMultiByte(
        cp, 0, w, static_cast<int>(wlen), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) {
        return alloc_host_empty_text();
    }
    auto* out = static_cast<char*>(host_malloc(static_cast<size_t>(needed) + 1));
    if (!out) {
        return nullptr;
    }
    const int written = WideCharToMultiByte(
        cp, 0, w, static_cast<int>(wlen), out, needed, nullptr, nullptr);
    if (written < 0) {
        out[0] = '\0';
    } else {
        out[written] = '\0';
    }
    return out;
}

char* alloc_host_text_from_bstr(BSTR bstr) noexcept {
    if (!bstr) {
        return alloc_host_empty_text();
    }
    const UINT len = SysStringLen(bstr);
    return alloc_host_text_from_wide(bstr, static_cast<size_t>(len));
}

void write_host_text_wide(EasyMDataInf* ret, const wchar_t* w, size_t wlen) noexcept {
    EasyMDataValue val{};
    val.text_ptr = alloc_host_text_from_wide(w, wlen);
    write_slot(ret, EASY_SDT_TEXT, val);
}

void write_host_text_bstr(EasyMDataInf* ret, BSTR bstr) noexcept {
    EasyMDataValue val{};
    val.text_ptr = alloc_host_text_from_bstr(bstr);
    write_slot(ret, EASY_SDT_TEXT, val);
}

void write_host_empty_text(EasyMDataInf* ret) noexcept {
    EasyMDataValue val{};
    val.text_ptr = alloc_host_empty_text();
    write_slot(ret, EASY_SDT_TEXT, val);
}

bool read_easy_bin(const uint8_t* raw_bin, const uint8_t*& out_data, size_t& out_len) noexcept {
    out_data = nullptr;
    out_len = 0;
    if (!raw_bin) {
        return true;
    }
    int32_t len = 0;
    memcpy(&len, raw_bin + 4, sizeof(len));
    if (len <= 0) {
        return true;
    }
    out_data = raw_bin + 8;
    out_len = static_cast<size_t>(len);
    return true;
}

uint8_t* clone_easy_bin(const uint8_t* data, size_t len) noexcept {
    if (len > static_cast<size_t>(INT32_MAX)) {
        return nullptr;
    }
    auto* buf = static_cast<uint8_t*>(host_malloc(8u + len));
    if (!buf) {
        return nullptr;
    }
    const int32_t dims = 1;
    const int32_t n = static_cast<int32_t>(len);
    memcpy(buf, &dims, sizeof(dims));
    memcpy(buf + 4, &n, sizeof(n));
    if (len > 0 && data) {
        memcpy(buf + 8, data, len);
    }
    return buf;
}

void write_host_bin(EasyMDataInf* ret, const uint8_t* data, size_t len) noexcept {
    EasyMDataValue val{};
    val.bin_ptr = clone_easy_bin(data, len);
    write_slot(ret, EASY_SDT_BIN, val);
}

int32_t read_slot_i32(const EasyMDataInf& slot) noexcept {
    switch (slot.dt_data_type) {
    case EASY_SDT_BYTE:      return static_cast<int32_t>(slot.value.byte_val);
    case EASY_SDT_SHORT:     return static_cast<int32_t>(slot.value.short_val);
    case EASY_SDT_UINT16:    return static_cast<int32_t>(slot.value.uint16_val);
    case EASY_SDT_INT:       return slot.value.int_val;
    case EASY_SDT_UINT32:    return static_cast<int32_t>(slot.value.uint_val);
    case EASY_SDT_INT64:     return static_cast<int32_t>(slot.value.int64_val);
    case EASY_SDT_UINT64:    return static_cast<int32_t>(slot.value.uint64_val);
    case EASY_SDT_INT_PTR:   return static_cast<int32_t>(slot.value.intptr_val);
    case EASY_SDT_PTR:       return static_cast<int32_t>(slot.value.uintptr_val);
    case EASY_SDT_FLOAT:     return static_cast<int32_t>(slot.value.float_val);
    case EASY_SDT_DOUBLE:    return static_cast<int32_t>(slot.value.double_val);
    case EASY_SDT_DATE_TIME: return static_cast<int32_t>(slot.value.date_val);
    case EASY_SDT_BOOL:      return slot.value.bool_val != 0 ? 1 : 0;
    case EASY_SDT_SUB_PTR:   return static_cast<int32_t>(slot.value.sub_code_adr);
    case EASY_SDT_TEXT:
        if (slot.value.text_ptr && *slot.value.text_ptr) {
            return static_cast<int32_t>(strtoll(slot.value.text_ptr, nullptr, 10));
        }
        return 0;
    default:
        return 0;
    }
}

CY double_to_currency(double val) noexcept {
    CY out{};
    ScopedVariant sv;
    sv.v.vt = VT_R8;
    sv.v.dblVal = val;
    if (SUCCEEDED(VariantChangeType(&sv.v, &sv.v, 0, VT_CY))) {
        out = sv.v.cyVal;
    }
    return out;
}

double currency_to_double(CY cy) noexcept {
    ScopedVariant sv;
    sv.v.vt = VT_CY;
    sv.v.cyVal = cy;
    if (SUCCEEDED(VariantChangeType(&sv.v, &sv.v, 0, VT_R8))) {
        return sv.v.dblVal;
    }
    return static_cast<double>(cy.int64) / 10000.0;
}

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

EasyVariantStorage* alloc_variant_storage() noexcept {
    auto* storage = static_cast<EasyVariantStorage*>(host_malloc(sizeof(EasyVariantStorage)));
    if (!storage) {
        return nullptr;
    }
    memset(storage, 0, sizeof(EasyVariantStorage));
    VariantInit(as_win_variant(storage));
    return storage;
}

EasyComObjectStorage* alloc_com_obj_storage(IUnknown* unk, bool add_ref) noexcept {
    auto* obj = static_cast<EasyComObjectStorage*>(host_malloc(sizeof(EasyComObjectStorage)));
    if (!obj) {
        return nullptr;
    }
    obj->unk = unk;
    obj->data = nullptr;
    if (unk && add_ref) {
        unk->AddRef();
    }
    return obj;
}

void free_com_obj_storage(EasyComObjectStorage* obj) noexcept {
    if (!obj) {
        return;
    }
    if (obj->unk) {
        static_cast<IUnknown*>(obj->unk)->Release();
        obj->unk = nullptr;
    }
    obj->data = nullptr;
}

} // namespace krnln::com

// Extern "C" Public Exports — Host API, Lifecycle & All 14 `变体型` Commands

using namespace krnln::com;

extern "C" {

int32_t EASY_COM_CDECL easy_com_variant_set_host_api(const EasyComHostApi* api) {
    try {
        if (!api) {
            AcquireSRWLockExclusive(&g_host_lock);
            memset(&g_host_api, 0, sizeof(g_host_api));
            LONG next_gen = g_host_api_gen + 1;
            if (next_gen == 0) next_gen = 1;
            WriteRelease(&g_host_api_gen, next_gen);
            ReleaseSRWLockExclusive(&g_host_lock);
            return 1;
        }
        if (api->abi_version != EASY_COM_HOST_API_VERSION ||
            api->struct_size < sizeof(EasyComHostApi)) {
            return 0;
        }
        AcquireSRWLockExclusive(&g_host_lock);
        g_host_api = *api;
        LONG next_gen = g_host_api_gen + 1;
        if (next_gen == 0) next_gen = 1;
        WriteRelease(&g_host_api_gen, next_gen);
        ReleaseSRWLockExclusive(&g_host_lock);
        return 1;
    } catch (...) {
        return 0;
    }
}

void EASY_COM_CDECL easy_com_variant_get_host_api(EasyComHostApi* out_api) {
    try {
        if (!out_api) {
            return;
        }
        *out_api = snapshot_host_api();
    } catch (...) {
    }
}

void EASY_COM_CDECL easy_com_ensure_init(void) {
    try {
        ensure_com_init_impl();
    } catch (...) {
    }
}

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
