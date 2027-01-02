/* 供 32 位 easycl.exe 与独立提取流程调用的独立 Win64 支持库探测与元数据导出助手：
 * 1. 兼容既有协议：从 stdin 读取 "<slot>\t<utf8_path>\n"，输出 64 位类型/命令/库信息行（T/C/L）；
 * 2. 扩展全量协议：从 stdin 读取 "META\t<utf8_path>[\t<file_stem>]\n"，加载 64 位 .fne 并向 stdout
 *    输出完整标准 lib.meta.json v2（含 super_template_info、attr_schemas、platform_table 与静态符号）。 */

#include <edk/abi.hpp>

typedef unsigned char      u8;
typedef unsigned short     u16;
typedef short              i16;
typedef int                i32;
typedef unsigned int       u32;
typedef long long          i64;
typedef unsigned long long u64;

typedef void* HANDLE;
typedef void* HMODULE;
typedef u32   DWORD;
typedef i32   BOOL;

#define STD_INPUT_HANDLE              ((DWORD)-10)
#define STD_OUTPUT_HANDLE             ((DWORD)-11)
#define CP_UTF8                       65001u
#define LOAD_WITH_ALTERED_SEARCH_PATH 0x00000008u
#define HEAP_ZERO_MEMORY              0x00000008u

#define MEM_COMMIT                    0x00001000u
#define PAGE_NOACCESS                 0x01u
#define PAGE_READONLY                 0x02u
#define PAGE_READWRITE                0x04u
#define PAGE_WRITECOPY                0x08u
#define PAGE_EXECUTE_READ             0x20u
#define PAGE_EXECUTE_READWRITE        0x40u
#define PAGE_EXECUTE_WRITECOPY        0x80u
#define PAGE_GUARD                    0x100u

typedef struct {
    void* BaseAddress;
    void* AllocationBase;
    DWORD AllocationProtect;
    u16   PartitionId;
    u16   _pad0;
    u64   RegionSize;
    DWORD State;
    DWORD Protect;
    DWORD Type;
    DWORD _pad1;
} MEMORY_BASIC_INFORMATION64;

static_assert(sizeof(MEMORY_BASIC_INFORMATION64) == 48u, "Win64 MEMORY_BASIC_INFORMATION layout mismatch");

// 与 edk/attributes.hpp 及 edk/platform.hpp 逐字节对齐的 freestanding ABI 结构体镜像
struct attr_schema_item64 {
    const char* name_utf8;
    const char* alias_utf8;
    const char* group_utf8;
    const char* doc_utf8;
    const char* default_value_utf8;
    const char* enum_options_utf8;
    u32         target_mask;
    u8          value_kind;
    u8          origin;
    u16         flags;
    i32         hook_cmd_slot;
    u32         hook_flags;
};
static_assert(sizeof(attr_schema_item64) == 64u, "attr_schema_item64 size mismatch");

struct attr_schema_table64 {
    u32                       abi_version;
    u32                       struct_size;
    const char*               namespace_utf8;
    u32                       count;
    const attr_schema_item64* items;
    u32                       item_size;
    u32                       reserved;
};
static_assert(sizeof(attr_schema_table64) == 40u, "attr_schema_table64 size mismatch");
static_assert(offsetof(attr_schema_table64, item_size) == 32u, "attr_schema_table64 v1 size mismatch");

struct platform_override64 {
    u32 kind;
    u32 index;
    u32 mode;
    u32 reserved;
    u64 os_mask;
};
static_assert(sizeof(platform_override64) == 24u, "platform_override64 size mismatch");

struct platform_support_table64 {
    u32                       abi_version;
    u32                       struct_size;
    u64                       lib_os;
    u64                       default_cmd_os;
    u64                       default_type_os;
    u32                       override_count;
    u32                       table_flags;
    const platform_override64* overrides;
};
static_assert(sizeof(platform_support_table64) == 48u, "platform_support_table64 size mismatch");

extern "C" {
__declspec(dllimport) HANDLE  GetStdHandle(DWORD nStdHandle);
__declspec(dllimport) BOOL    ReadFile(HANDLE hFile, void* lpBuffer, DWORD nBytes, DWORD* lpRead, void* lpOverlapped);
__declspec(dllimport) BOOL    WriteFile(HANDLE hFile, const void* lpBuffer, DWORD nBytes, DWORD* lpWritten, void* lpOverlapped);
__declspec(dllimport) HANDLE  GetProcessHeap(void);
__declspec(dllimport) void*   HeapAlloc(HANDLE hHeap, DWORD dwFlags, u64 dwBytes);
__declspec(dllimport) BOOL    HeapFree(HANDLE hHeap, DWORD dwFlags, void* lpMem);
__declspec(dllimport) i32     MultiByteToWideChar(u32 cp, DWORD flags, const char* src, i32 srcLen, u16* dst, i32 dstLen);
__declspec(dllimport) i32     WideCharToMultiByte(u32 cp, DWORD flags, const u16* src, i32 srcLen, char* dst, i32 dstLen, const char* defChar, BOOL* usedDef);
__declspec(dllimport) HMODULE LoadLibraryExW(const u16* path, HANDLE hFile, DWORD flags);
__declspec(dllimport) void*   GetProcAddress(HMODULE hMod, const char* name);
__declspec(dllimport) BOOL    FreeLibrary(HMODULE hMod);
__declspec(dllimport) u64     VirtualQuery(const void* lpAddress, MEMORY_BASIC_INFORMATION64* lpBuffer, u64 dwLength);
__declspec(dllimport) void    ExitProcess(u32 code);
}

namespace {

typedef struct {
    HANDLE h_out;
    char   buf[4096];
    u32    used;
} out_writer;

void out_flush(out_writer* w) {
    u32 off = 0;
    while (off < w->used) {
        DWORD written = 0;
        if (!WriteFile(w->h_out, w->buf + off, w->used - off, &written, (void*)0) || written == 0) {
            break;
        }
        off += written;
    }
    w->used = 0;
}

void out_char(out_writer* w, char c) {
    if (w->used >= sizeof(w->buf)) out_flush(w);
    w->buf[w->used++] = c;
}

void out_bytes(out_writer* w, const char* s, u32 len) {
    for (u32 i = 0; i < len; ++i) out_char(w, s[i]);
}

void out_cstr(out_writer* w, const char* s) {
    if (!s) return;
    while (*s) out_char(w, *s++);
}

void out_u64_dec(out_writer* w, u64 v) {
    char tmp[24];
    u32 n = 0;
    if (v == 0) {
        out_char(w, '0');
        return;
    }
    while (v > 0) {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    while (n > 0) out_char(w, tmp[--n]);
}

void out_i64_dec(out_writer* w, i64 v) {
    if (v < 0) {
        out_char(w, '-');
        const u64 mag = (u64)(-(v + 1)) + 1u;
        out_u64_dec(w, mag);
    } else {
        out_u64_dec(w, (u64)v);
    }
}

void out_u32_dec(out_writer* w, u32 v) { out_u64_dec(w, (u64)v); }

void out_u32_hex(out_writer* w, u32 v) {
    static const char kHex[] = "0123456789ABCDEF";
    for (int shift = 28; shift >= 0; shift -= 4) {
        out_char(w, kHex[(v >> shift) & 0xFu]);
    }
}

void out_u64_hex_lower(out_writer* w, u64 v) {
    static const char kHex[] = "0123456789abcdef";
    out_char(w, '0');
    out_char(w, 'x');
    for (int shift = 60; shift >= 0; shift -= 4) {
        out_char(w, kHex[(v >> shift) & 0xFu]);
    }
}

bool is_plausible_ptr(u64 addr) {
    return addr >= 0x10000ull && addr <= (~0ull - 0x10000ull);
}

bool is_readable_range(const void* ptr, u64 bytes) {
    if (!ptr || bytes == 0) return false;
    const u64 addr = (u64)ptr;
    if (!is_plausible_ptr(addr)) return false;
    MEMORY_BASIC_INFORMATION64 mbi;
    volatile u8* z = (volatile u8*)&mbi;
    for (u64 i = 0; i < sizeof(mbi); ++i) z[i] = 0;
    if (VirtualQuery(ptr, &mbi, sizeof(mbi)) != sizeof(mbi)) return false;
    if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) != 0) return false;
    constexpr DWORD kReadMask = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                                PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    if ((mbi.Protect & kReadMask) == 0) return false;
    const u64 base = (u64)mbi.BaseAddress;
    return addr >= base && (base + mbi.RegionSize - addr) >= bytes;
}

u32 safe_cstr_len(const char* s, u32 max_len) {
    if (!s || !is_readable_range(s, 1)) return 0;
    u32 n = 0;
    while (n < max_len) {
        if ((n & 0xFFFu) == 0u && !is_readable_range(s + n, 1)) return n;
        if (s[n] == '\0') break;
        ++n;
    }
    return n;
}

u32 language_codepage(edk::abi::lang lang) {
    switch (lang) {
        case edk::abi::lang::Gbk:      return 936u;
        case edk::abi::lang::English:  return 1252u;
        case edk::abi::lang::Big5:     return 950u;
        case edk::abi::lang::ShiftJis: return 932u;
        case edk::abi::lang::Utf8:     return CP_UTF8;
    }
    return CP_UTF8;
}

void out_json_escaped_utf8(out_writer* w, const char* bytes, u32 len) {
    static const char kHex[] = "0123456789abcdef";
    out_char(w, '"');
    for (u32 i = 0; i < len; ++i) {
        const u8 c = (u8)bytes[i];
        switch (c) {
            case '"':  out_bytes(w, "\\\"", 2); break;
            case '\\': out_bytes(w, "\\\\", 2); break;
            case '\b': out_bytes(w, "\\b", 2);  break;
            case '\f': out_bytes(w, "\\f", 2);  break;
            case '\n': out_bytes(w, "\\n", 2);  break;
            case '\r': out_bytes(w, "\\r", 2);  break;
            case '\t': out_bytes(w, "\\t", 2);  break;
            default:
                if (c < 0x20u) {
                    out_bytes(w, "\\u00", 4);
                    out_char(w, kHex[(c >> 4u) & 0x0Fu]);
                    out_char(w, kHex[c & 0x0Fu]);
                } else {
                    out_char(w, (char)c);
                }
                break;
        }
    }
    out_char(w, '"');
}

void out_json_decoded_len(out_writer* w, const char* raw, u32 len, u32 cp) {
    if (!raw || len == 0) {
        out_bytes(w, "\"\"", 2);
        return;
    }
    bool all_ascii = true;
    for (u32 i = 0; i < len; ++i) {
        if (((u8)raw[i]) >= 0x80u) {
            all_ascii = false;
            break;
        }
    }
    if (cp == CP_UTF8 || all_ascii) {
        out_json_escaped_utf8(w, raw, len);
        return;
    }

    HANDLE heap = GetProcessHeap();
    const i32 wlen = MultiByteToWideChar(cp, 0, raw, (i32)len, (u16*)0, 0);
    if (wlen <= 0) {
        out_json_escaped_utf8(w, raw, len);
        return;
    }
    u16* wbuf = (u16*)HeapAlloc(heap, 0, (u64)wlen * sizeof(u16));
    if (!wbuf) {
        out_json_escaped_utf8(w, raw, len);
        return;
    }
    MultiByteToWideChar(cp, 0, raw, (i32)len, wbuf, wlen);

    const i32 u8len = WideCharToMultiByte(CP_UTF8, 0, wbuf, wlen, (char*)0, 0, (const char*)0, (BOOL*)0);
    if (u8len <= 0) {
        HeapFree(heap, 0, wbuf);
        out_json_escaped_utf8(w, raw, len);
        return;
    }
    char* u8buf = (char*)HeapAlloc(heap, 0, (u64)u8len);
    if (!u8buf) {
        HeapFree(heap, 0, wbuf);
        out_json_escaped_utf8(w, raw, len);
        return;
    }
    WideCharToMultiByte(CP_UTF8, 0, wbuf, wlen, u8buf, u8len, (const char*)0, (BOOL*)0);
    out_json_escaped_utf8(w, u8buf, (u32)u8len);
    HeapFree(heap, 0, u8buf);
    HeapFree(heap, 0, wbuf);
}

void out_json_decoded_cstr(out_writer* w, const char* raw, u32 cp) {
    if (!raw || !is_readable_range(raw, 1)) {
        out_bytes(w, "\"\"", 2);
        return;
    }
    const u32 len = safe_cstr_len(raw, 1u << 20);
    out_json_decoded_len(w, raw, len, cp);
}

void out_json_utf8_cstr(out_writer* w, const char* raw) {
    out_json_decoded_cstr(w, raw, CP_UTF8);
}

void out_json_key(out_writer* w, const char* key, bool first) {
    if (!first) out_char(w, ',');
    out_char(w, '"');
    out_cstr(w, key);
    out_bytes(w, "\":", 2);
}

void out_json_typed_default(out_writer* w, edk::abi::data_type_t dt, bool has_def, i64 raw_def, u32 cp) {
    if (!has_def) {
        out_bytes(w, "null", 4);
        return;
    }
    if (dt == edk::abi::sdt_bool) {
        out_bytes(w, "{\"kind\":\"bool\",\"value\":", 23);
        out_cstr(w, raw_def != 0 ? "true" : "false");
        out_char(w, '}');
        return;
    }
    if (dt == edk::abi::sdt_text) {
        const u64 ptr = (u64)raw_def;
        if (!is_plausible_ptr(ptr) || !is_readable_range((const void*)ptr, 1)) {
            out_bytes(w, "null", 4);
            return;
        }
        out_bytes(w, "{\"kind\":\"text\",\"value\":", 23);
        out_json_decoded_cstr(w, (const char*)ptr, cp);
        out_char(w, '}');
        return;
    }
    out_bytes(w, "{\"kind\":\"int\",\"value\":", 22);
    out_i64_dec(w, raw_def);
    out_char(w, '}');
}

void out_json_double_nul_array(out_writer* w, const char* szz, u32 cp, u32 max_entries) {
    out_char(w, '[');
    if (szz && is_readable_range(szz, 1)) {
        const char* p = szz;
        u32 count = 0;
        while (count < max_entries && is_readable_range(p, 1) && *p != '\0') {
            const u32 len = safe_cstr_len(p, 65536u);
            if (count > 0) out_char(w, ',');
            out_json_decoded_len(w, p, len, cp);
            p += len + 1u;
            ++count;
        }
    }
    out_char(w, ']');
}

HMODULE load_fne_utf8(const char* path_utf8, u32 path_len) {
    if (path_len == 0) return (HMODULE)0;
    const i32 wlen = MultiByteToWideChar(CP_UTF8, 0, path_utf8, (i32)path_len, (u16*)0, 0);
    if (wlen <= 0) return (HMODULE)0;
    HANDLE heap = GetProcessHeap();
    u16* wpath = (u16*)HeapAlloc(heap, HEAP_ZERO_MEMORY, (u64)(wlen + 1) * sizeof(u16));
    if (!wpath) return (HMODULE)0;
    MultiByteToWideChar(CP_UTF8, 0, path_utf8, (i32)path_len, wpath, wlen);
    wpath[wlen] = 0;
    HMODULE mod = LoadLibraryExW(wpath, (HANDLE)0, LOAD_WITH_ALTERED_SEARCH_PATH);
    HeapFree(heap, 0, wpath);
    return mod;
}

bool validate_lib_info(const edk::abi::lib_info* info) {
    if (!info || !edk::abi::is_supported_lib_format_ver(info->m_dwLibFormatVer) ||
        !info->m_szGuid || !is_readable_range(info->m_szGuid, 1) || !*info->m_szGuid ||
        info->m_nMajorVersion <= 0 || info->m_nMinorVersion < 0 ||
        info->m_nDataTypeCount < 0 || (info->m_nDataTypeCount && !info->m_pDataType) ||
        info->m_nCmdCount < 0 || (info->m_nCmdCount && !info->m_pBeginCmdInfo)) {
        return false;
    }
    return true;
}

void probe_one_legacy(out_writer* w, u32 slot, const char* path_utf8, u32 path_len) {
    HMODULE mod = load_fne_utf8(path_utf8, path_len);
    if (!mod) return;

    auto get_inf = reinterpret_cast<edk::abi::pfn_get_lib_info_t>(
        GetProcAddress(mod, edk::abi::kFuncNameGetLibInfo));
    const auto* info = get_inf ? get_inf() : nullptr;
    if (!validate_lib_info(info)) {
        FreeLibrary(mod);
        return;
    }

    if (info->m_pDataType && info->m_nDataTypeCount > 0) {
        for (i32 ti = 0; ti < info->m_nDataTypeCount; ++ti) {
            const auto* t = &info->m_pDataType[ti];
            if (!t->m_pElementBegin || t->m_nElementCount <= 0) continue;
            out_char(w, 'T');
            out_char(w, ' ');
            out_u32_dec(w, slot);
            out_char(w, ' ');
            out_u32_dec(w, (u32)ti);
            out_char(w, ' ');
            out_u32_dec(w, (u32)t->m_nElementCount);
            for (i32 ei = 0; ei < t->m_nElementCount; ++ei) {
                out_char(w, ' ');
                out_u32_hex(w, t->m_pElementBegin[ei].m_dtType);
            }
            out_char(w, '\n');
        }
    }

    if (info->m_pBeginCmdInfo && info->m_nCmdCount > 0) {
        for (i32 ci = 0; ci < info->m_nCmdCount; ++ci) {
            const auto* c = &info->m_pBeginCmdInfo[ci];
            const i32 ac = (c->m_pBeginArgInfo && c->m_nArgCount > 0) ? c->m_nArgCount : 0;
            out_char(w, 'C');
            out_char(w, ' ');
            out_u32_dec(w, slot);
            out_char(w, ' ');
            out_u32_dec(w, (u32)ci);
            out_char(w, ' ');
            out_u32_hex(w, c->m_dtRetValType);
            out_char(w, ' ');
            out_u32_dec(w, (u32)ac);
            for (i32 ai = 0; ai < ac; ++ai) {
                out_char(w, ' ');
                out_u32_hex(w, c->m_pBeginArgInfo[ai].m_dtType);
            }
            out_char(w, '\n');
        }
    }

    out_char(w, 'L');
    out_char(w, ' ');
    out_u32_dec(w, slot);
    out_char(w, ' ');
    out_u32_dec(w, (u32)info->m_nMajorVersion);
    out_char(w, ' ');
    out_u32_dec(w, (u32)info->m_nMinorVersion);
    out_char(w, ' ');
    for (const char* p = info->m_szGuid; *p; ++p) out_char(w, *p);
    out_char(w, '\n');
    FreeLibrary(mod);
}

void emit_meta_json_one(out_writer* w, const char* path_utf8, u32 path_len,
                        const char* stem_utf8, u32 stem_len) {
    HMODULE mod = load_fne_utf8(path_utf8, path_len);
    if (!mod) return;

    auto get_inf = reinterpret_cast<edk::abi::pfn_get_lib_info_t>(
        GetProcAddress(mod, edk::abi::kFuncNameGetLibInfo));
    const auto* info = get_inf ? get_inf() : nullptr;
    if (!validate_lib_info(info)) {
        FreeLibrary(mod);
        return;
    }

    const u32 cp = language_codepage(info->m_nLanguage);
    const i32 cmd_count = (info->m_pBeginCmdInfo && info->m_nCmdCount > 0) ? info->m_nCmdCount : 0;

    // 探测可选 NotifyLib 扩展表（14 / 15 / 16 / 1040 / 1055）
    const char* const* notify_cmd_syms = nullptr;
    const char* notify_symbol = nullptr;
    const char* dep_libs_szz = nullptr;
    const attr_schema_table64* attr_tbl = nullptr;
    const platform_support_table64* plat_tbl = nullptr;

    if (info->m_pfnNotify) {
        if (cmd_count > 0) {
            const u64 r = (u64)info->m_pfnNotify(edk::abi::NotifyLib::GetCmdFuncNames, 0, 0);
            if (is_plausible_ptr(r) &&
                is_readable_range((const void*)r, (u64)cmd_count * sizeof(const char*))) {
                notify_cmd_syms = reinterpret_cast<const char* const*>(r);
            }
        }
        {
            const u64 r = (u64)info->m_pfnNotify(edk::abi::NotifyLib::GetNotifyLibFuncName, 0, 0);
            if (is_plausible_ptr(r) && is_readable_range((const void*)r, 1)) {
                notify_symbol = reinterpret_cast<const char*>(r);
            }
        }
        {
            const u64 r = (u64)info->m_pfnNotify(edk::abi::NotifyLib::GetDependentLibs, 0, 0);
            if (is_plausible_ptr(r) && is_readable_range((const void*)r, 1)) {
                dep_libs_szz = reinterpret_cast<const char*>(r);
            }
        }
        {
            const u64 r = (u64)info->m_pfnNotify(edk::abi::NotifyLib::NasGetAttrSchema, 0, 0);
            if (is_plausible_ptr(r)) {
                const auto* t = reinterpret_cast<const attr_schema_table64*>(r);
                constexpr u32 kV1TableSize = 32u;
                constexpr u32 kV1ItemSize = 56u;
                if (is_readable_range(t, kV1TableSize) && t->count <= 4096u &&
                    (t->count == 0u || t->items != nullptr)) {
                    const bool valid_v1 = (t->abi_version == 1u && t->struct_size >= kV1TableSize);
                    const bool valid_v2 = (t->abi_version >= 2u &&
                                           is_readable_range(t, sizeof(attr_schema_table64)) &&
                                           t->struct_size >= sizeof(attr_schema_table64) &&
                                           t->item_size >= kV1ItemSize);
                    if (valid_v1 || valid_v2) {
                        const u64 stride = valid_v2 ? (u64)t->item_size : (u64)kV1ItemSize;
                        if (t->count == 0u || is_readable_range(t->items, (u64)t->count * stride)) {
                            attr_tbl = t;
                        }
                    }
                }
            }
        }
        {
            const u64 r = (u64)info->m_pfnNotify(edk::abi::NotifyLib::NasGetPlatformTable, 0, 0);
            if (is_plausible_ptr(r)) {
                const auto* t = reinterpret_cast<const platform_support_table64*>(r);
                if (is_readable_range(t, sizeof(platform_support_table64)) &&
                    t->abi_version == 1u && t->struct_size >= sizeof(platform_support_table64) &&
                    t->override_count <= 4096u &&
                    (t->override_count == 0u ||
                     (t->overrides != nullptr &&
                      is_readable_range(t->overrides, (u64)t->override_count * sizeof(platform_override64))))) {
                    plat_tbl = t;
                }
            }
        }
    }

    out_char(w, '{');
    out_json_key(w, "schema_version", true);  out_u32_dec(w, 2u);
    out_json_key(w, "format_version", false); out_u32_dec(w, info->m_dwLibFormatVer);
    out_json_key(w, "guid", false);           out_json_decoded_cstr(w, info->m_szGuid, cp);
    out_json_key(w, "name", false);           out_json_decoded_cstr(w, info->m_szName, cp);
    out_json_key(w, "file_stem", false);      out_json_escaped_utf8(w, stem_utf8, stem_len);

    out_json_key(w, "version", false);
    out_char(w, '{');
    out_json_key(w, "major", true);  out_i64_dec(w, info->m_nMajorVersion);
    out_json_key(w, "minor", false); out_i64_dec(w, info->m_nMinorVersion);
    out_json_key(w, "build", false); out_i64_dec(w, info->m_nBuildNumber);
    out_char(w, '}');

    out_json_key(w, "requires", false);
    out_char(w, '{');
    out_json_key(w, "sys_major", true);   out_i64_dec(w, info->m_nRqSysMajorVer);
    out_json_key(w, "sys_minor", false);  out_i64_dec(w, info->m_nRqSysMinorVer);
    out_json_key(w, "core_major", false); out_i64_dec(w, info->m_nRqSysKrnlLibMajorVer);
    out_json_key(w, "core_minor", false); out_i64_dec(w, info->m_nRqSysKrnlLibMinorVer);
    out_char(w, '}');

    out_json_key(w, "language", false); out_i64_dec(w, edk::abi::Raw(info->m_nLanguage));
    out_json_key(w, "state", false);    out_u32_dec(w, edk::abi::Raw(info->m_dwState));
    out_json_key(w, "explain", false);  out_json_decoded_cstr(w, info->m_szExplain, cp);

    out_json_key(w, "author", false);
    out_char(w, '{');
    out_json_key(w, "name", true);      out_json_decoded_cstr(w, info->m_szAuthor, cp);
    out_json_key(w, "zip_code", false); out_json_decoded_cstr(w, info->m_szZipCode, cp);
    out_json_key(w, "address", false);  out_json_decoded_cstr(w, info->m_szAddress, cp);
    out_json_key(w, "phone", false);    out_json_decoded_cstr(w, info->m_szPhoto, cp);
    out_json_key(w, "fax", false);      out_json_decoded_cstr(w, info->m_szFax, cp);
    out_json_key(w, "email", false);    out_json_decoded_cstr(w, info->m_szEmail, cp);
    out_json_key(w, "homepage", false); out_json_decoded_cstr(w, info->m_szHomePage, cp);
    out_json_key(w, "other", false);    out_json_decoded_cstr(w, info->m_szOther, cp);
    out_char(w, '}');

    out_json_key(w, "categories", false);
    out_json_double_nul_array(w, info->m_szzCategory, cp,
                              info->m_nCategoryCount > 0 ? (u32)info->m_nCategoryCount : 0u);

    out_json_key(w, "depend_files", false);
    out_json_double_nul_array(w, info->m_szzDependFiles, cp, 65536u);

    // 可选 super_template_info（仅非空时序列化）
    if (info->m_szzSuperTemplateInfo && is_readable_range(info->m_szzSuperTemplateInfo, 1) &&
        *info->m_szzSuperTemplateInfo != '\0') {
        out_json_key(w, "super_template_info", false);
        out_json_decoded_cstr(w, info->m_szzSuperTemplateInfo, cp);
    }

    out_json_key(w, "static_link", false);
    out_char(w, '{');
    out_json_key(w, "notify_symbol", true);   out_json_decoded_cstr(w, notify_symbol, cp);
    out_json_key(w, "dependent_libs", false); out_json_double_nul_array(w, dep_libs_szz, cp, 65536u);
    out_char(w, '}');

    // platform_table
    out_json_key(w, "platform_table", false);
    if (!plat_tbl) {
        out_bytes(w, "null", 4);
    } else {
        out_char(w, '{');
        out_json_key(w, "abi_version", true);      out_u32_dec(w, plat_tbl->abi_version);
        out_json_key(w, "lib_os", false);          out_u64_dec(w, plat_tbl->lib_os);
        out_json_key(w, "default_cmd_os", false);  out_u64_dec(w, plat_tbl->default_cmd_os);
        out_json_key(w, "default_type_os", false); out_u64_dec(w, plat_tbl->default_type_os);
        out_json_key(w, "table_flags", false);     out_u32_dec(w, plat_tbl->table_flags);
        out_json_key(w, "overrides", false);
        out_char(w, '[');
        for (u32 i = 0; i < plat_tbl->override_count; ++i) {
            const auto& ov = plat_tbl->overrides[i];
            if (i > 0) out_char(w, ',');
            out_char(w, '{');
            out_json_key(w, "kind", true);     out_u32_dec(w, ov.kind);
            out_json_key(w, "index", false);   out_u32_dec(w, ov.index);
            out_json_key(w, "mode", false);    out_u32_dec(w, ov.mode);
            out_json_key(w, "os_mask", false); out_u64_dec(w, ov.os_mask);
            out_char(w, '}');
        }
        out_char(w, ']');
        out_char(w, '}');
    }

    // attr_schemas
    out_json_key(w, "attr_schemas", false);
    out_char(w, '[');
    if (attr_tbl && attr_tbl->items && attr_tbl->count > 0u) {
        const bool is_v2 = (attr_tbl->abi_version >= 2u && attr_tbl->struct_size >= sizeof(attr_schema_table64));
        const u64 stride = (is_v2 && attr_tbl->item_size >= 56u) ? (u64)attr_tbl->item_size : 56u;
        const bool has_v2_item = is_v2 && stride >= sizeof(attr_schema_item64);
        const char* ns_ptr = (attr_tbl->namespace_utf8 && is_readable_range(attr_tbl->namespace_utf8, 1) &&
                              *attr_tbl->namespace_utf8 != '\0')
                                 ? attr_tbl->namespace_utf8
                                 : nullptr;
        bool first_attr = true;
        for (u32 i = 0; i < attr_tbl->count; ++i) {
            const auto* raw_item = reinterpret_cast<const attr_schema_item64*>(
                reinterpret_cast<const u8*>(attr_tbl->items) + (u64)i * stride);
            if (!raw_item->name_utf8 || !is_readable_range(raw_item->name_utf8, 1) ||
                *raw_item->name_utf8 == '\0') {
                continue;
            }
            if (!first_attr) out_char(w, ',');
            first_attr = false;
            out_char(w, '{');
            out_json_key(w, "name", true);           out_json_utf8_cstr(w, raw_item->name_utf8);
            out_json_key(w, "alias", false);         out_json_utf8_cstr(w, raw_item->alias_utf8);
            out_json_key(w, "group", false);         out_json_utf8_cstr(w, raw_item->group_utf8);
            out_json_key(w, "doc", false);           out_json_utf8_cstr(w, raw_item->doc_utf8);
            out_json_key(w, "default_value", false); out_json_utf8_cstr(w, raw_item->default_value_utf8);
            out_json_key(w, "enum_options", false);  out_json_utf8_cstr(w, raw_item->enum_options_utf8);
            out_json_key(w, "namespace", false);
            if (ns_ptr) out_json_utf8_cstr(w, ns_ptr);
            else        out_json_decoded_cstr(w, info->m_szName, cp);
            out_json_key(w, "target_mask", false);   out_u32_dec(w, raw_item->target_mask);
            out_json_key(w, "value_kind", false);    out_u32_dec(w, raw_item->value_kind);
            out_json_key(w, "origin", false);        out_u32_dec(w, raw_item->origin);
            out_json_key(w, "flags", false);         out_u32_dec(w, raw_item->flags);
            if (has_v2_item) {
                if (raw_item->hook_cmd_slot >= 0) {
                    out_json_key(w, "hook_cmd_slot", false);
                    out_i64_dec(w, raw_item->hook_cmd_slot);
                }
                if (raw_item->hook_flags != 0u) {
                    out_json_key(w, "hook_flags", false);
                    out_u32_dec(w, raw_item->hook_flags);
                }
            }
            out_char(w, '}');
        }
    }
    out_char(w, ']');

    // commands[]
    out_json_key(w, "commands", false);
    out_char(w, '[');
    for (i32 ci = 0; ci < cmd_count; ++ci) {
        const auto& c = info->m_pBeginCmdInfo[ci];
        if (ci > 0) out_char(w, ',');
        out_char(w, '{');
        out_json_key(w, "index", true);         out_i64_dec(w, ci);
        out_json_key(w, "name", false);         out_json_decoded_cstr(w, c.m_szName, cp);
        out_json_key(w, "english", false);      out_json_decoded_cstr(w, c.m_szEgName, cp);
        out_json_key(w, "explain", false);      out_json_decoded_cstr(w, c.m_szExplain, cp);
        out_json_key(w, "symbol", false);       out_json_decoded_cstr(w, notify_cmd_syms ? notify_cmd_syms[ci] : nullptr, cp);
        out_json_key(w, "category", false);     out_i64_dec(w, c.m_shtCategory);
        out_json_key(w, "state", false);        out_u32_dec(w, edk::abi::Raw(c.m_wState));
        out_json_key(w, "return_type", false);  out_u32_dec(w, c.m_dtRetValType);
        out_json_key(w, "syntax_key", false);   out_u32_dec(w, c.m_wReserved);
        out_json_key(w, "user_level", false);   out_i64_dec(w, edk::abi::Raw(c.m_shtUserLevel));
        out_json_key(w, "bitmap_index", false); out_i64_dec(w, c.m_shtBitmapIndex);
        out_json_key(w, "bitmap_count", false); out_i64_dec(w, c.m_shtBitmapCount);
        out_json_key(w, "args", false);
        out_char(w, '[');
        const i32 ac = (c.m_pBeginArgInfo && c.m_nArgCount > 0 &&
                        is_readable_range(c.m_pBeginArgInfo, (u64)c.m_nArgCount * sizeof(edk::abi::arg_info)))
                           ? c.m_nArgCount
                           : 0;
        for (i32 ai = 0; ai < ac; ++ai) {
            const auto& a = c.m_pBeginArgInfo[ai];
            if (ai > 0) out_char(w, ',');
            out_char(w, '{');
            out_json_key(w, "name", true);          out_json_decoded_cstr(w, a.m_szName, cp);
            out_json_key(w, "explain", false);      out_json_decoded_cstr(w, a.m_szExplain, cp);
            out_json_key(w, "bitmap_index", false); out_i64_dec(w, a.m_shtBitmapIndex);
            out_json_key(w, "bitmap_count", false); out_i64_dec(w, a.m_shtBitmapCount);
            out_json_key(w, "type", false);         out_u32_dec(w, a.m_dtType);
            out_json_key(w, "state", false);        out_u32_dec(w, edk::abi::Raw(a.m_dwState));
            out_json_key(w, "default", false);
            out_json_typed_default(w, a.m_dtType,
                                   edk::abi::HasFlag(a.m_dwState, edk::abi::ArgState::HasDefaultValue),
                                   (i64)a.m_nDefault, cp);
            out_char(w, '}');
        }
        out_char(w, ']');
        out_char(w, '}');
    }
    out_char(w, ']');

    // types[]
    const i32 type_count = (info->m_pDataType && info->m_nDataTypeCount > 0) ? info->m_nDataTypeCount : 0;
    out_json_key(w, "types", false);
    out_char(w, '[');
    for (i32 ti = 0; ti < type_count; ++ti) {
        const auto& dt = info->m_pDataType[ti];
        const i32 ev_count = (dt.m_pEventBegin && dt.m_nEventCount > 0) ? dt.m_nEventCount : 0;
        const bool ev_v2 = (ev_count == 0) ||
                           (is_readable_range(dt.m_pEventBegin, sizeof(edk::abi::event_info)) &&
                            edk::abi::HasFlag(dt.m_pEventBegin[0].m_dwState, edk::abi::EventState::Version2));
        if (ti > 0) out_char(w, ',');
        out_char(w, '{');
        out_json_key(w, "index", true);          out_i64_dec(w, ti);
        out_json_key(w, "name", false);          out_json_decoded_cstr(w, dt.m_szName, cp);
        out_json_key(w, "english", false);       out_json_decoded_cstr(w, dt.m_szEgName, cp);
        out_json_key(w, "explain", false);       out_json_decoded_cstr(w, dt.m_szExplain, cp);
        out_json_key(w, "state", false);         out_u32_dec(w, edk::abi::Raw(dt.m_dwState));
        out_json_key(w, "unit_bmp_id", false);   out_u32_dec(w, dt.m_dwUnitBmpID);
        out_json_key(w, "has_interface", false); out_cstr(w, dt.m_pfnGetInterface != nullptr ? "true" : "false");

        out_json_key(w, "method_cmd_ids", false);
        out_char(w, '[');
        if (dt.m_pnCmdsIndex && dt.m_nCmdCount > 0 &&
            is_readable_range(dt.m_pnCmdsIndex, (u64)dt.m_nCmdCount * sizeof(i32))) {
            for (i32 mi = 0; mi < dt.m_nCmdCount; ++mi) {
                if (mi > 0) out_char(w, ',');
                out_i64_dec(w, dt.m_pnCmdsIndex[mi]);
            }
        }
        out_char(w, ']');

        out_json_key(w, "event_version", false); out_i64_dec(w, ev_v2 ? 2 : 1);

        // properties[]
        out_json_key(w, "properties", false);
        out_char(w, '[');
        const i32 prop_count = (dt.m_pPropertyBegin && dt.m_nPropertyCount > 0 &&
                                is_readable_range(dt.m_pPropertyBegin, (u64)dt.m_nPropertyCount * sizeof(edk::abi::unit_property)))
                                   ? dt.m_nPropertyCount
                                   : 0;
        for (i32 pi = 0; pi < prop_count; ++pi) {
            const auto& pr = dt.m_pPropertyBegin[pi];
            if (pi > 0) out_char(w, ',');
            out_char(w, '{');
            out_json_key(w, "index", true);   out_i64_dec(w, pi);
            out_json_key(w, "name", false);   out_json_decoded_cstr(w, pr.m_szName, cp);
            out_json_key(w, "english", false); out_json_decoded_cstr(w, pr.m_szEgName, cp);
            out_json_key(w, "explain", false); out_json_decoded_cstr(w, pr.m_szExplain, cp);
            out_json_key(w, "kind", false);   out_i64_dec(w, edk::abi::Raw(pr.m_shtType));
            out_json_key(w, "state", false);  out_u32_dec(w, edk::abi::Raw(pr.m_wState));
            out_json_key(w, "pick_strings", false);
            if (pr.m_szzPickStr && is_readable_range(pr.m_szzPickStr, 1)) {
                if (pr.m_shtType == edk::abi::PropertyKind::FileName) {
                    out_char(w, '[');
                    const char* p = pr.m_szzPickStr;
                    for (int k = 0; k < 4; ++k) {
                        if (k > 0) out_char(w, ',');
                        const u32 len = safe_cstr_len(p, 65536u);
                        out_json_decoded_len(w, p, len, cp);
                        p += len + 1u;
                    }
                    out_char(w, ']');
                } else {
                    out_json_double_nul_array(w, pr.m_szzPickStr, cp, 65536u);
                }
            } else {
                out_bytes(w, "[]", 2);
            }
            out_char(w, '}');
        }
        out_char(w, ']');

        // elements[]
        out_json_key(w, "elements", false);
        out_char(w, '[');
        const bool has_elem_table = !edk::abi::HasFlag(dt.m_dwState, edk::abi::DataTypeState::NoElementTable);
        const i32 elem_count = (has_elem_table && dt.m_pElementBegin && dt.m_nElementCount > 0 &&
                                is_readable_range(dt.m_pElementBegin, (u64)dt.m_nElementCount * sizeof(edk::abi::lib_data_type_element)))
                                   ? dt.m_nElementCount
                                   : 0;
        for (i32 ei = 0; ei < elem_count; ++ei) {
            const auto& el = dt.m_pElementBegin[ei];
            if (ei > 0) out_char(w, ',');
            out_char(w, '{');
            out_json_key(w, "index", true);   out_i64_dec(w, ei);
            out_json_key(w, "type", false);   out_u32_dec(w, el.m_dtType);
            out_json_key(w, "name", false);   out_json_decoded_cstr(w, el.m_szName, cp);
            out_json_key(w, "english", false); out_json_decoded_cstr(w, el.m_szEgName, cp);
            out_json_key(w, "explain", false); out_json_decoded_cstr(w, el.m_szExplain, cp);
            out_json_key(w, "state", false);  out_u32_dec(w, edk::abi::Raw(el.m_dwState));
            out_json_key(w, "array_dims", false);
            out_char(w, '[');
            if (el.m_pArySpec && is_readable_range(el.m_pArySpec, 1)) {
                const u8 dims = el.m_pArySpec[0];
                if (dims > 0u && dims <= 200u &&
                    is_readable_range(el.m_pArySpec, 1u + (u64)dims * sizeof(i32))) {
                    for (u8 d = 0; d < dims; ++d) {
                        if (d > 0) out_char(w, ',');
                        const u8* b = el.m_pArySpec + 1u + (u64)d * 4u;
                        const u32 raw_bound = (u32)b[0] | ((u32)b[1] << 8u) |
                                              ((u32)b[2] << 16u) | ((u32)b[3] << 24u);
                        out_i64_dec(w, (i32)raw_bound);
                    }
                }
            }
            out_char(w, ']');
            out_json_key(w, "default", false);
            out_json_typed_default(w, el.m_dtType,
                                   edk::abi::HasFlag(el.m_dwState, edk::abi::ElementState::HasDefaultValue),
                                   (i64)el.m_nDefault, cp);
            out_char(w, '}');
        }
        out_char(w, ']');

        // events[]
        out_json_key(w, "events", false);
        out_char(w, '[');
        if (ev_count > 0) {
            if (ev_v2 && is_readable_range(dt.m_pEventBegin, (u64)ev_count * sizeof(edk::abi::event_info2))) {
                for (i32 evi = 0; evi < ev_count; ++evi) {
                    const auto& ev = dt.m_pEventBegin[evi];
                    if (evi > 0) out_char(w, ',');
                    out_char(w, '{');
                    out_json_key(w, "index", true);        out_i64_dec(w, evi);
                    out_json_key(w, "name", false);        out_json_decoded_cstr(w, ev.m_szName, cp);
                    out_json_key(w, "explain", false);     out_json_decoded_cstr(w, ev.m_szExplain, cp);
                    out_json_key(w, "state", false);       out_u32_dec(w, edk::abi::Raw(ev.m_dwState));
                    out_json_key(w, "return_type", false); out_u32_dec(w, ev.m_dtRetDataType);
                    out_json_key(w, "args", false);
                    out_char(w, '[');
                    const i32 eac = (ev.m_pEventArgInfo && ev.m_nArgCount > 0 &&
                                     is_readable_range(ev.m_pEventArgInfo, (u64)ev.m_nArgCount * sizeof(edk::abi::event_arg_info2)))
                                        ? ev.m_nArgCount
                                        : 0;
                    for (i32 ea = 0; ea < eac; ++ea) {
                        const auto& arg = ev.m_pEventArgInfo[ea];
                        if (ea > 0) out_char(w, ',');
                        out_char(w, '{');
                        out_json_key(w, "name", true);     out_json_decoded_cstr(w, arg.m_szName, cp);
                        out_json_key(w, "explain", false); out_json_decoded_cstr(w, arg.m_szExplain, cp);
                        out_json_key(w, "state", false);   out_u32_dec(w, edk::abi::Raw(arg.m_dwState));
                        out_json_key(w, "type", false);    out_u32_dec(w, arg.m_dtDataType);
                        out_char(w, '}');
                    }
                    out_char(w, ']');
                    out_char(w, '}');
                }
            } else if (!ev_v2 && is_readable_range(dt.m_pEventBegin, (u64)ev_count * sizeof(edk::abi::event_info))) {
                const auto* evs1 = reinterpret_cast<const edk::abi::event_info*>(dt.m_pEventBegin);
                for (i32 evi = 0; evi < ev_count; ++evi) {
                    const auto& ev = evs1[evi];
                    edk::abi::data_type_t ret_dt = edk::abi::sdt_null;
                    if (edk::abi::HasFlag(ev.m_dwState, edk::abi::EventState::ReturnInt)) ret_dt = edk::abi::sdt_int;
                    else if (edk::abi::HasFlag(ev.m_dwState, edk::abi::EventState::ReturnBool)) ret_dt = edk::abi::sdt_bool;
                    if (evi > 0) out_char(w, ',');
                    out_char(w, '{');
                    out_json_key(w, "index", true);        out_i64_dec(w, evi);
                    out_json_key(w, "name", false);        out_json_decoded_cstr(w, ev.m_szName, cp);
                    out_json_key(w, "explain", false);     out_json_decoded_cstr(w, ev.m_szExplain, cp);
                    out_json_key(w, "state", false);       out_u32_dec(w, edk::abi::Raw(ev.m_dwState));
                    out_json_key(w, "return_type", false); out_u32_dec(w, ret_dt);
                    out_json_key(w, "args", false);
                    out_char(w, '[');
                    const i32 eac = (ev.m_pEventArgInfo && ev.m_nArgCount > 0 &&
                                     is_readable_range(ev.m_pEventArgInfo, (u64)ev.m_nArgCount * sizeof(edk::abi::event_arg_info)))
                                        ? ev.m_nArgCount
                                        : 0;
                    for (i32 ea = 0; ea < eac; ++ea) {
                        const auto& arg = ev.m_pEventArgInfo[ea];
                        const edk::abi::data_type_t arg_dt =
                            edk::abi::HasFlag(arg.m_dwState, edk::abi::EventArgState::Bool)
                                ? edk::abi::sdt_bool
                                : edk::abi::sdt_int;
                        if (ea > 0) out_char(w, ',');
                        out_char(w, '{');
                        out_json_key(w, "name", true);     out_json_decoded_cstr(w, arg.m_szName, cp);
                        out_json_key(w, "explain", false); out_json_decoded_cstr(w, arg.m_szExplain, cp);
                        out_json_key(w, "state", false);   out_u32_dec(w, edk::abi::Raw(arg.m_dwState));
                        out_json_key(w, "type", false);    out_u32_dec(w, arg_dt);
                        out_char(w, '}');
                    }
                    out_char(w, ']');
                    out_char(w, '}');
                }
            }
        }
        out_char(w, ']');
        out_char(w, '}');
    }
    out_char(w, ']');

    // constants[]
    const i32 const_count = (info->m_pLibConst && info->m_nLibConstCount > 0 &&
                             is_readable_range(info->m_pLibConst, (u64)info->m_nLibConstCount * sizeof(edk::abi::lib_const_info)))
                                ? info->m_nLibConstCount
                                : 0;
    out_json_key(w, "constants", false);
    out_char(w, '[');
    for (i32 ci = 0; ci < const_count; ++ci) {
        const auto& c = info->m_pLibConst[ci];
        if (ci > 0) out_char(w, ',');
        out_char(w, '{');
        out_json_key(w, "index", true);    out_i64_dec(w, ci);
        out_json_key(w, "name", false);    out_json_decoded_cstr(w, c.m_szName, cp);
        out_json_key(w, "english", false); out_json_decoded_cstr(w, c.m_szEgName, cp);
        out_json_key(w, "explain", false); out_json_decoded_cstr(w, c.m_szExplain, cp);
        out_json_key(w, "layout", false);  out_i64_dec(w, c.m_shtLayout);
        out_json_key(w, "kind", false);    out_i64_dec(w, edk::abi::Raw(c.m_shtType));
        switch (c.m_shtType) {
            case edk::abi::ConstType::Num: {
                const u8* db_bytes = reinterpret_cast<const u8*>(&c.m_dbValue);
                u64 bits = 0u;
                for (u32 bi = 0u; bi < 8u; ++bi) {
                    bits |= ((u64)db_bytes[bi]) << (bi * 8u);
                }
                out_json_key(w, "value", false);        out_bytes(w, "null", 4);
                out_json_key(w, "num_bits_hex", false); out_char(w, '"'); out_u64_hex_lower(w, bits); out_char(w, '"');
                break;
            }
            case edk::abi::ConstType::Bool: {
                const u8* db_bytes = reinterpret_cast<const u8*>(&c.m_dbValue);
                u64 bits = 0u;
                for (u32 bi = 0u; bi < 8u; ++bi) {
                    bits |= ((u64)db_bytes[bi]) << (bi * 8u);
                }
                const bool truthy = (bits & 0x7FFFFFFFFFFFFFFFull) != 0u;
                out_json_key(w, "value", false); out_cstr(w, truthy ? "true" : "false");
                break;
            }
            case edk::abi::ConstType::Text:
                out_json_key(w, "value", false); out_json_decoded_cstr(w, c.m_szText, cp);
                break;
            case edk::abi::ConstType::Null:
            default:
                out_json_key(w, "value", false); out_bytes(w, "null", 4);
                break;
        }
        out_char(w, '}');
    }
    out_char(w, ']');

    out_char(w, '}');
    out_char(w, '\n');
    FreeLibrary(mod);
}

void process_line(out_writer* w, const char* line, u32 len) {
    while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n')) --len;
    if (len == 0) return;

    // 扩展全量 JSON 导出命令："META\t<utf8_path>[\t<file_stem>]"
    if (len > 5u && line[0] == 'M' && line[1] == 'E' && line[2] == 'T' && line[3] == 'A' && line[4] == '\t') {
        const char* rest = line + 5u;
        const u32 rest_len = len - 5u;
        u32 tab2 = 0;
        while (tab2 < rest_len && rest[tab2] != '\t') ++tab2;
        const char* stem = (tab2 + 1u < rest_len) ? (rest + tab2 + 1u) : "";
        const u32 stem_len = (tab2 + 1u < rest_len) ? (rest_len - tab2 - 1u) : 0u;
        emit_meta_json_one(w, rest, tab2, stem, stem_len);
        return;
    }

    // 既有兼容协议："<slot>\t<utf8_path>"
    u32 tab = 0;
    while (tab < len && line[tab] != '\t') ++tab;
    if (tab == 0 || tab + 1 >= len) return;
    u32 slot = 0;
    for (u32 i = 0; i < tab; ++i) {
        const char c = line[i];
        if (c < '0' || c > '9') return;
        slot = slot * 10u + (u32)(c - '0');
    }
    probe_one_legacy(w, slot, line + tab + 1, len - tab - 1);
}

} // namespace

extern "C" void sdkprobe64_entry(void) {
    HANDLE h_in  = GetStdHandle(STD_INPUT_HANDLE);
    HANDLE h_out = GetStdHandle(STD_OUTPUT_HANDLE);
    HANDLE heap  = GetProcessHeap();

    u64 cap = 65536;
    u64 len = 0;
    char* in_buf = (char*)HeapAlloc(heap, 0, cap);
    if (!in_buf) ExitProcess(1);

    for (;;) {
        if (len + 4096 > cap) {
            const u64 new_cap = cap * 2;
            char* nb = (char*)HeapAlloc(heap, 0, new_cap);
            if (!nb) ExitProcess(1);
            for (u64 i = 0; i < len; ++i) nb[i] = in_buf[i];
            HeapFree(heap, 0, in_buf);
            in_buf = nb;
            cap = new_cap;
        }
        DWORD nread = 0;
        if (!ReadFile(h_in, in_buf + len, (DWORD)(cap - len), &nread, (void*)0) || nread == 0) {
            break;
        }
        len += nread;
    }

    out_writer w;
    w.h_out = h_out;
    w.used = 0;

    u64 start = 0;
    for (u64 i = 0; i < len; ++i) {
        if (in_buf[i] == '\n') {
            process_line(&w, in_buf + start, (u32)(i - start));
            start = i + 1;
        }
    }
    if (start < len) {
        process_line(&w, in_buf + start, (u32)(len - start));
    }

    out_flush(&w);
    HeapFree(heap, 0, in_buf);
    ExitProcess(0);
}
