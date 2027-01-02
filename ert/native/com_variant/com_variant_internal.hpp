#pragma once

/*
 * Internal C++20 shared header for `krnln_com_variant.lib`.
 *
 * Uses official Windows SDK COM/OLE headers directly (ZERO hand-rolled
 * VARIANT / SAFEARRAY / DECIMAL / DISPPARAMS / EXCEPINFO / vtable structs)
 * and avoids C++ STL runtime (`libcpmt`/`msvcprt`) dependencies so the static
 * library links cleanly in `.fne`, `_static.lib`, `cargo test`, and minimal
 * EasyCL static link configurations.
 */

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <objbase.h>
#include <unknwn.h>
#include <oaidl.h>
#include <oleauto.h>
#include <ocidl.h>
#include <olectl.h>

#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "com_variant_capi.h"

namespace krnln::com {

// 1. Compile-Time ABI Verification against Official Windows SDK Structs

static_assert(sizeof(EasyVariantStorage) == 4 * sizeof(void*),
              "EasyVariantStorage must match 4x intptr_t metadata & EasyCL records.cpp");
static_assert(alignof(EasyVariantStorage) == 8,
              "EasyVariantStorage must be 8-byte aligned for Win32 VARIANT");
static_assert(sizeof(EasyVariantStorage) >= sizeof(VARIANT),
              "EasyVariantStorage must be large enough to contain Win32 VARIANT");
#if defined(_WIN64)
static_assert(sizeof(VARIANT) == 24 && sizeof(EasyVariantStorage) == 32,
              "Win64 VARIANT is 24 B inside 32 B EasyVariantStorage");
#else
static_assert(sizeof(VARIANT) == 16 && sizeof(EasyVariantStorage) == 16,
              "Win32 VARIANT is 16 B inside 16 B EasyVariantStorage");
#endif
static_assert(sizeof(EasyComObjectStorage) == 2 * sizeof(void*),
              "EasyComObjectStorage must be 2*sizeof(void*)");

// Prefix of `edk::abi::lib_data_type_info` to read `m_dwState` safely without
// depending on `edk/include` include paths.
struct LibDataTypeInfoPrefix {
    const char*    name;
    const char*    eg_name;
    const char*    explain;
    int32_t        cmd_count;
    const int32_t* cmds_index;
    uint32_t       state;
};
#if defined(_WIN64)
static_assert(offsetof(LibDataTypeInfoPrefix, state) == 0x28,
              "x64 LIB_DATA_TYPE_INFO::m_dwState must be at +0x28");
#else
static_assert(offsetof(LibDataTypeInfoPrefix, state) == 0x14,
              "x86 LIB_DATA_TYPE_INFO::m_dwState must be at +0x14");
#endif

// 2. Host Callback Snapshot & Allocator / Type / Notify Helpers

EasyComHostApi snapshot_host_api() noexcept;
void ensure_com_init_impl() noexcept;

inline void* host_malloc(size_t bytes) noexcept {
    const size_t n = bytes == 0 ? 1u : bytes;
    const EasyComHostApi api = snapshot_host_api();
    if (api.krnl_malloc) {
        return api.krnl_malloc(n);
    }
    return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, n);
}

inline void host_free(void* ptr) noexcept {
    if (!ptr) {
        return;
    }
    const EasyComHostApi api = snapshot_host_api();
    if (api.krnl_free) {
        api.krnl_free(ptr);
        return;
    }
    HeapFree(GetProcessHeap(), 0, ptr);
}

inline uintptr_t host_notify(int32_t msg, uintptr_t p1, uintptr_t p2) noexcept {
    const EasyComHostApi api = snapshot_host_api();
    if (api.notify_sys) {
        return api.notify_sys(msg, p1, p2);
    }
    return 0;
}

inline bool host_is_utf8() noexcept {
    const EasyComHostApi api = snapshot_host_api();
    if (api.is_utf8_charset) {
        return api.is_utf8_charset() != 0;
    }
    if (api.notify_sys) {
        const uintptr_t lang = api.notify_sys(EASY_NAS_GET_LANG_ID, 0, 0);
        if (lang == 1u) { // Lang::GBK
            return false;
        }
    }
    return true;
}

inline uint32_t host_resolve_win32_type(uint16_t ordinal) noexcept {
    const EasyComHostApi api = snapshot_host_api();
    if (api.resolve_win32_type) {
        return api.resolve_win32_type(ordinal);
    }
    return 0x00010000u | static_cast<uint32_t>(ordinal);
}

inline bool host_is_win32_type(uint32_t dt, uint16_t ordinal) noexcept {
    const EasyComHostApi api = snapshot_host_api();
    if (api.is_win32_type) {
        return api.is_win32_type(dt, ordinal) != 0;
    }
    return dt == (0x00010000u | static_cast<uint32_t>(ordinal));
}

inline bool is_com_object_type(uint32_t dt) noexcept {
    return host_is_win32_type(dt, EASY_ORDINAL_COM_OBJECT);
}

inline bool is_variant_type(uint32_t dt) noexcept {
    return host_is_win32_type(dt, EASY_ORDINAL_VARIANT);
}

inline bool is_library_data_type(uint32_t dt) noexcept {
    return dt != 0u && (dt & 0xC0000000u) == 0u;
}

// 3. Zero-STL-Runtime RAII Containers & COM/OLE Guards

template <typename T, size_t InlineCap>
class SmallBuf {
    static_assert(__is_trivially_copyable(T), "SmallBuf requires trivially copyable T");

public:
    SmallBuf() noexcept = default;
    ~SmallBuf() noexcept { reset(); }

    SmallBuf(const SmallBuf&) = delete;
    SmallBuf& operator=(const SmallBuf&) = delete;

    void reset() noexcept {
        if (heap_) {
            HeapFree(GetProcessHeap(), 0, heap_);
            heap_ = nullptr;
        }
        size_ = 0;
        cap_ = InlineCap;
    }

    bool reserve(size_t need) noexcept {
        if (need <= cap_) {
            return true;
        }
        if (need > SIZE_MAX / sizeof(T)) {
            return false;
        }
        size_t next_cap = cap_ < 16 ? 16 : cap_;
        while (next_cap < need) {
            if (next_cap > SIZE_MAX / 2) {
                next_cap = need;
                break;
            }
            next_cap *= 2;
        }
        if (next_cap > SIZE_MAX / sizeof(T)) {
            next_cap = need;
        }
        const size_t bytes = next_cap * sizeof(T);
        T* next = nullptr;
        if (heap_) {
            next = static_cast<T*>(HeapReAlloc(GetProcessHeap(), 0, heap_, bytes));
        } else {
            next = static_cast<T*>(HeapAlloc(GetProcessHeap(), 0, bytes));
            if (next && size_ > 0) {
                memcpy(next, inline_, size_ * sizeof(T));
            }
        }
        if (!next) {
            return false;
        }
        heap_ = next;
        cap_ = next_cap;
        return true;
    }

    bool resize(size_t count) noexcept {
        if (!reserve(count)) {
            return false;
        }
        size_ = count;
        return true;
    }

    bool resize_zero(size_t count) noexcept {
        if (!reserve(count)) {
            return false;
        }
        if (count > 0) {
            memset(data(), 0, count * sizeof(T));
        }
        size_ = count;
        return true;
    }

    bool push_back(const T& v) noexcept {
        if (size_ == cap_ && !reserve(size_ + 1)) {
            return false;
        }
        data()[size_++] = v;
        return true;
    }

    bool append(const T* src, size_t n) noexcept {
        if (n == 0) {
            return true;
        }
        if (!src || n > SIZE_MAX - size_) {
            return false;
        }
        if (!reserve(size_ + n)) {
            return false;
        }
        memcpy(data() + size_, src, n * sizeof(T));
        size_ += n;
        return true;
    }

    T* data() noexcept { return heap_ ? heap_ : inline_; }
    const T* data() const noexcept { return heap_ ? heap_ : inline_; }
    size_t size() const noexcept { return size_; }
    bool empty() const noexcept { return size_ == 0; }
    T& operator[](size_t i) noexcept { return data()[i]; }
    const T& operator[](size_t i) const noexcept { return data()[i]; }

private:
    T      inline_[InlineCap]{};
    T*     heap_ = nullptr;
    size_t size_ = 0;
    size_t cap_  = InlineCap;
};

class WideBuf {
public:
    WideBuf() noexcept = default;

    bool assign(const wchar_t* s, size_t len) noexcept {
        if (len == SIZE_MAX) {
            return false;
        }
        buf_.reset();
        if (!buf_.reserve(len + 1u)) {
            return false;
        }
        if (len > 0 && s) {
            if (!buf_.append(s, len)) {
                buf_.reset();
                return false;
            }
        }
        return buf_.push_back(L'\0');
    }

    bool assign_cstr(const wchar_t* s) noexcept {
        return assign(s, s ? wcslen(s) : 0);
    }

    bool append(const wchar_t* s, size_t len) noexcept {
        if (len == 0 || !s) {
            return ensure_nul();
        }
        const size_t base =
            (buf_.size() > 0 && buf_[buf_.size() - 1] == L'\0') ? (buf_.size() - 1) : buf_.size();
        if (len > SIZE_MAX - 1u || base > SIZE_MAX - 1u - len) {
            return false;
        }
        if (!buf_.reserve(base + len + 1u)) {
            return false;
        }
        (void)buf_.resize(base);
        (void)buf_.append(s, len);
        return buf_.push_back(L'\0');
    }

    bool append_cstr(const wchar_t* s) noexcept {
        return append(s, s ? wcslen(s) : 0);
    }

    bool resize_chars(size_t char_count) noexcept {
        if (char_count == SIZE_MAX) {
            return false;
        }
        if (!buf_.resize_zero(char_count + 1u)) {
            return false;
        }
        buf_[char_count] = L'\0';
        return true;
    }

    void truncate_chars(size_t char_count) noexcept {
        if (char_count < length()) {
            (void)buf_.resize(char_count + 1);
            buf_[char_count] = L'\0';
        }
    }

    wchar_t* data() noexcept {
        if (buf_.empty()) {
            (void)buf_.push_back(L'\0');
        }
        return buf_.data();
    }

    const wchar_t* c_str() const noexcept {
        return buf_.empty() ? L"" : buf_.data();
    }

    size_t length() const noexcept {
        return buf_.size() > 0 ? buf_.size() - 1 : 0;
    }

    bool empty() const noexcept {
        return length() == 0;
    }

private:
    bool ensure_nul() noexcept {
        if (buf_.empty()) {
            return buf_.push_back(L'\0');
        }
        if (buf_[buf_.size() - 1] != L'\0') {
            return buf_.push_back(L'\0');
        }
        return true;
    }

    SmallBuf<wchar_t, 128> buf_;
};

template <typename T>
class ComPtr {
public:
    ComPtr() noexcept = default;
    explicit ComPtr(T* p) noexcept : ptr_(p) {}
    ~ComPtr() noexcept { reset(); }

    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;

    ComPtr(ComPtr&& other) noexcept : ptr_(other.ptr_) { other.ptr_ = nullptr; }
    ComPtr& operator=(ComPtr&& other) noexcept {
        if (this != &other) {
            reset(other.detach());
        }
        return *this;
    }

    T* get() const noexcept { return ptr_; }
    T* operator->() const noexcept { return ptr_; }
    explicit operator bool() const noexcept { return ptr_ != nullptr; }

    T** put() noexcept {
        reset();
        return &ptr_;
    }

    void** put_void() noexcept {
        reset();
        return reinterpret_cast<void**>(&ptr_);
    }

    T* detach() noexcept {
        T* p = ptr_;
        ptr_ = nullptr;
        return p;
    }

    void reset(T* next = nullptr) noexcept {
        if (ptr_) {
            ptr_->Release();
        }
        ptr_ = next;
    }

private:
    T* ptr_ = nullptr;
};

struct ScopedVariant {
    VARIANT v;

    ScopedVariant() noexcept {
        memset(&v, 0, sizeof(v));
        VariantInit(&v);
    }

    ~ScopedVariant() noexcept { clear(); }

    ScopedVariant(const ScopedVariant&) = delete;
    ScopedVariant& operator=(const ScopedVariant&) = delete;

    void clear() noexcept {
        (void)VariantClear(&v);
        memset(&v, 0, sizeof(v));
        VariantInit(&v);
    }
};

struct ScopedBstr {
    BSTR bstr = nullptr;

    ScopedBstr() noexcept = default;
    ~ScopedBstr() noexcept { reset(); }

    ScopedBstr(const ScopedBstr&) = delete;
    ScopedBstr& operator=(const ScopedBstr&) = delete;

    BSTR* put() noexcept {
        reset();
        return &bstr;
    }

    void reset(BSTR next = nullptr) noexcept {
        if (bstr) {
            SysFreeString(bstr);
        }
        bstr = next;
    }
};

// 4. Safe Unaligned `EasyMDataInf` Readers & Writers

inline EasyMDataInf read_slot(const EasyMDataInf* p) noexcept {
    EasyMDataInf slot{};
    if (p) {
        memcpy(&slot, p, sizeof(slot));
    }
    return slot;
}

inline bool arg_at(const EasyMDataInf* args, int32_t argc, int32_t idx, EasyMDataInf& out) noexcept {
    if (!args || idx < 0 || idx >= argc) {
        return false;
    }
    out = read_slot(args + idx);
    return true;
}

inline void write_slot(EasyMDataInf* ret, uint32_t dt, const EasyMDataValue& val) noexcept {
    if (!ret) {
        return;
    }
    EasyMDataInf out{};
    out.value = val;
    out.dt_data_type = dt;
    memcpy(ret, &out, sizeof(out));
}

inline void write_null(EasyMDataInf* ret) noexcept {
    if (!ret) {
        return;
    }
    EasyMDataInf zero{};
    memcpy(ret, &zero, sizeof(zero));
}

inline void write_byte(EasyMDataInf* ret, uint8_t v) noexcept {
    EasyMDataValue val{};
    val.byte_val = v;
    write_slot(ret, EASY_SDT_BYTE, val);
}

inline void write_short(EasyMDataInf* ret, int16_t v) noexcept {
    EasyMDataValue val{};
    val.short_val = v;
    write_slot(ret, EASY_SDT_SHORT, val);
}

inline void write_uint16(EasyMDataInf* ret, uint16_t v) noexcept {
    EasyMDataValue val{};
    val.uint16_val = v;
    write_slot(ret, EASY_SDT_UINT16, val);
}

inline void write_int(EasyMDataInf* ret, int32_t v) noexcept {
    EasyMDataValue val{};
    val.int_val = v;
    write_slot(ret, EASY_SDT_INT, val);
}

inline void write_uint32(EasyMDataInf* ret, uint32_t v) noexcept {
    EasyMDataValue val{};
    val.uint_val = v;
    write_slot(ret, EASY_SDT_UINT32, val);
}

inline void write_int64(EasyMDataInf* ret, int64_t v) noexcept {
    EasyMDataValue val{};
    val.int64_val = v;
    write_slot(ret, EASY_SDT_INT64, val);
}

inline void write_uint64(EasyMDataInf* ret, uint64_t v) noexcept {
    EasyMDataValue val{};
    val.uint64_val = v;
    write_slot(ret, EASY_SDT_UINT64, val);
}

inline void write_intptr(EasyMDataInf* ret, intptr_t v) noexcept {
    EasyMDataValue val{};
    val.intptr_val = v;
    write_slot(ret, EASY_SDT_INT_PTR, val);
}

inline void write_uintptr(EasyMDataInf* ret, uintptr_t v) noexcept {
    EasyMDataValue val{};
    val.uintptr_val = v;
    write_slot(ret, EASY_SDT_PTR, val);
}

inline void write_float(EasyMDataInf* ret, float v) noexcept {
    EasyMDataValue val{};
    val.float_val = v;
    write_slot(ret, EASY_SDT_FLOAT, val);
}

inline void write_double(EasyMDataInf* ret, double v) noexcept {
    EasyMDataValue val{};
    val.double_val = v;
    write_slot(ret, EASY_SDT_DOUBLE, val);
}

inline void write_bool(EasyMDataInf* ret, bool v) noexcept {
    EasyMDataValue val{};
    val.bool_val = v ? 1 : 0;
    write_slot(ret, EASY_SDT_BOOL, val);
}

inline void write_date(EasyMDataInf* ret, double v) noexcept {
    EasyMDataValue val{};
    val.date_val = v;
    write_slot(ret, EASY_SDT_DATE_TIME, val);
}

inline void write_compound(EasyMDataInf* ret, uint32_t dt, void* ptr) noexcept {
    EasyMDataValue val{};
    val.compound_data = ptr;
    write_slot(ret, dt, val);
}

// 5. Shared Conversion / Encoding / Binary / VARIANT / SAFEARRAY Helpers

inline VARIANT* as_win_variant(EasyVariantStorage* s) noexcept {
    return reinterpret_cast<VARIANT*>(s);
}

inline const VARIANT* as_win_variant(const EasyVariantStorage* s) noexcept {
    return reinterpret_cast<const VARIANT*>(s);
}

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

inline const VARIANT* unwrap_variant_byref(const VARIANT* v) noexcept {
    int depth = 0;
    while (v && v->vt == (VT_BYREF | VT_VARIANT) && v->pvarVal && depth < 8) {
        v = v->pvarVal;
        ++depth;
    }
    return v;
}

// Encoding helpers (UTF-8 vs GBK driven by `host_is_utf8()`).
bool host_cstr_to_wide(const char* s, WideBuf& out) noexcept;
BSTR host_cstr_to_bstr(const char* s) noexcept;
char* alloc_host_text_from_wide(const wchar_t* w, size_t wlen) noexcept;
char* alloc_host_text_from_bstr(BSTR bstr) noexcept;
char* alloc_host_empty_text() noexcept;

void write_host_text_wide(EasyMDataInf* ret, const wchar_t* w, size_t wlen) noexcept;
void write_host_text_bstr(EasyMDataInf* ret, BSTR bstr) noexcept;
void write_host_empty_text(EasyMDataInf* ret) noexcept;

// Binary (`SDT_BIN`: `[int32_t dims=1, int32_t len, uint8_t payload...]`) helpers.
bool read_easy_bin(const uint8_t* raw_bin, const uint8_t*& out_data, size_t& out_len) noexcept;
uint8_t* clone_easy_bin(const uint8_t* data, size_t len) noexcept;
void write_host_bin(EasyMDataInf* ret, const uint8_t* data, size_t len) noexcept;

// Numeric coercion from an `EasyMDataInf` slot (matching `ert::runtime::value::read_i32`).
int32_t read_slot_i32(const EasyMDataInf& slot) noexcept;

// OLE CURRENCY <-> double helpers.
CY double_to_currency(double val) noexcept;
double currency_to_double(CY cy) noexcept;

// SAFEARRAY & VARIANT helpers shared between `variant_impl.cpp` and `com_object_impl.cpp`.
SAFEARRAY* variant_get_psa(const VARIANT& v) noexcept;
int32_t safearray_total_count(SAFEARRAY* psa) noexcept;
bool safearray_index_1based(SAFEARRAY* psa, int32_t index_1based, SmallBuf<LONG, 8>& out_indices) noexcept;
bool variant_extract_bin_bytes(const VARIANT& src, SmallBuf<uint8_t, 256>& out) noexcept;
bool safearray_get_element_as_variant(SAFEARRAY* psa, VARTYPE elem_vt, const LONG* indices, VARIANT& out_var) noexcept;
bool safearray_put_variant_element(SAFEARRAY* psa, VARTYPE elem_vt, const LONG* indices, const VARIANT& val) noexcept;
bool create_safearray_from_easy_array(uint32_t elem_dt, const void* ary_data, SAFEARRAY*& out_psa, VARTYPE& out_vt) noexcept;

// Allocation helpers for compound return values.
EasyVariantStorage* alloc_variant_storage() noexcept;
EasyComObjectStorage* alloc_com_obj_storage(IUnknown* unk, bool add_ref) noexcept;
void free_com_obj_storage(EasyComObjectStorage* obj) noexcept;

} // namespace krnln::com
