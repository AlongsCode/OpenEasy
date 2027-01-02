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

inline UINT active_gbk_cp() noexcept {
    return IsValidCodePage(936u) ? 936u : CP_ACP;
}

} // namespace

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

int32_t set_host_api_impl(const EasyComHostApi* api) noexcept {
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
}

} // namespace krnln::com

using namespace krnln::com;

extern "C" {

int32_t EASY_COM_CDECL easy_com_variant_set_host_api(const EasyComHostApi* api) {
    try {
        return set_host_api_impl(api);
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

} // extern "C"
