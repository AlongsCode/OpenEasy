/* 供 32 位 easycl.exe 调用的独立 Win64 支持库探测助手：
 * 从 stdin 读取 "<slot>\t<utf8_path>\n"，经 LoadLibraryExW + GetNewInf 输出 64 位类型/命令/库信息行（T/C/L）。 */

#include <edk/abi.hpp>

typedef unsigned short     u16;
typedef int                i32;
typedef unsigned int       u32;
typedef unsigned long long u64;

typedef void* HANDLE;
typedef void* HMODULE;
typedef u32   DWORD;
typedef i32   BOOL;

#define STD_INPUT_HANDLE            ((DWORD)-10)
#define STD_OUTPUT_HANDLE           ((DWORD)-11)
#define CP_UTF8                     65001u
#define LOAD_WITH_ALTERED_SEARCH_PATH 0x00000008u
#define HEAP_ZERO_MEMORY            0x00000008u

extern "C" {
__declspec(dllimport) HANDLE  GetStdHandle(DWORD nStdHandle);
__declspec(dllimport) BOOL    ReadFile(HANDLE hFile, void* lpBuffer, DWORD nBytes, DWORD* lpRead, void* lpOverlapped);
__declspec(dllimport) BOOL    WriteFile(HANDLE hFile, const void* lpBuffer, DWORD nBytes, DWORD* lpWritten, void* lpOverlapped);
__declspec(dllimport) HANDLE  GetProcessHeap(void);
__declspec(dllimport) void*   HeapAlloc(HANDLE hHeap, DWORD dwFlags, u64 dwBytes);
__declspec(dllimport) BOOL    HeapFree(HANDLE hHeap, DWORD dwFlags, void* lpMem);
__declspec(dllimport) i32     MultiByteToWideChar(u32 cp, DWORD flags, const char* src, i32 srcLen, u16* dst, i32 dstLen);
__declspec(dllimport) HMODULE LoadLibraryExW(const u16* path, HANDLE hFile, DWORD flags);
__declspec(dllimport) void*   GetProcAddress(HMODULE hMod, const char* name);
__declspec(dllimport) BOOL    FreeLibrary(HMODULE hMod);
__declspec(dllimport) void    ExitProcess(u32 code);

}

typedef struct {
    HANDLE h_out;
    char   buf[2048];
    u32    used;
} out_writer;

static void out_flush(out_writer* w) {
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

static void out_char(out_writer* w, char c) {
    if (w->used >= sizeof(w->buf)) out_flush(w);
    w->buf[w->used++] = c;
}

static void out_u32_dec(out_writer* w, u32 v) {
    char tmp[16];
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

static void out_u32_hex(out_writer* w, u32 v) {
    static const char kHex[] = "0123456789ABCDEF";
    for (int shift = 28; shift >= 0; shift -= 4) {
        out_char(w, kHex[(v >> shift) & 0xFu]);
    }
}

static void probe_one(out_writer* w, u32 slot, const char* path_utf8, u32 path_len) {
    if (path_len == 0) return;
    i32 wlen = MultiByteToWideChar(CP_UTF8, 0, path_utf8, (i32)path_len, (u16*)0, 0);
    if (wlen <= 0) return;
    HANDLE heap = GetProcessHeap();
    u16* wpath = (u16*)HeapAlloc(heap, HEAP_ZERO_MEMORY, (u64)(wlen + 1) * sizeof(u16));
    if (!wpath) return;
    MultiByteToWideChar(CP_UTF8, 0, path_utf8, (i32)path_len, wpath, wlen);
    wpath[wlen] = 0;

    HMODULE mod = LoadLibraryExW(wpath, (HANDLE)0, LOAD_WITH_ALTERED_SEARCH_PATH);
    HeapFree(heap, 0, wpath);
    if (!mod) return;

    auto get_inf = reinterpret_cast<edk::abi::pfn_get_lib_info_t>(
        GetProcAddress(mod, edk::abi::kFuncNameGetLibInfo));
    const auto* info = get_inf ? get_inf() : nullptr;
    if (!info || !edk::abi::is_supported_lib_format_ver(info->m_dwLibFormatVer) ||
        !info->m_szGuid || !*info->m_szGuid || info->m_nMajorVersion <= 0 || info->m_nMinorVersion < 0 ||
        info->m_nDataTypeCount < 0 || (info->m_nDataTypeCount && !info->m_pDataType) ||
        info->m_nCmdCount < 0 || (info->m_nCmdCount && !info->m_pBeginCmdInfo)) {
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
            i32 ac = (c->m_pBeginArgInfo && c->m_nArgCount > 0) ? c->m_nArgCount : 0;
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
    for (const char* p = info->m_szGuid; *p; ++p)
        out_char(w, *p);
    out_char(w, '\n');
    FreeLibrary(mod);
}

static void process_line(out_writer* w, const char* line, u32 len) {
    while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n')) --len;
    if (len == 0) return;
    u32 tab = 0;
    while (tab < len && line[tab] != '\t') ++tab;
    if (tab == 0 || tab + 1 >= len) return;
    u32 slot = 0;
    for (u32 i = 0; i < tab; ++i) {
        char c = line[i];
        if (c < '0' || c > '9') return;
        slot = slot * 10u + (u32)(c - '0');
    }
    probe_one(w, slot, line + tab + 1, len - tab - 1);
}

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
            u64 new_cap = cap * 2;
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
