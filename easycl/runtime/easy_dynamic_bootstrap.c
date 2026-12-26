/* 独立编译（无 Windows SDK 头文件）的动态运行时启动桩（EXE/DLL）。
 * 跨模块接口统一用 char*；宽字符路径转换收敛在下方 OS 适配层；DLL 避开 DllMain 延迟初始化防加载器死锁。 */

#define EASY_DYNAMIC_ABI_FREESTANDING
#include "edk/dynamic_runtime_abi.h"

#ifndef EASY_DYNAMIC_TARGET_DLL
#define EASY_DYNAMIC_TARGET_DLL 0
#endif

#ifndef NULL
#define NULL ((void*)0)
#endif

/* ============================================================================
 *  OS-Private Loader & Synchronization Shim
 * ============================================================================ */

#ifdef _WIN32

#define EASY_OS_STDCALL __stdcall
#define EASY_OS_IMPORT __declspec(dllimport)

/* Clang emits this COFF marker for x87 code even when there is no CRT startup. */
int _fltused = 0;

typedef void* EasyLibHandle;
typedef void* EasyHandle;
typedef uint16_t EasyUtf16;

enum {
    EASY_WIN_CP_ACP = 0u,
    EASY_WIN_CP_UTF8 = 65001u,
    EASY_WIN_MB_ERR_INVALID_CHARS = 0x00000008u,
    EASY_WIN_HEAP_ZERO_MEMORY = 0x00000008u,
    EASY_WIN_LOAD_WITH_ALTERED_SEARCH_PATH = 0x00000008u,
    EASY_WIN_STD_ERROR_HANDLE = 0xFFFFFFF4u,
    EASY_WIN_MB_OK_ICONERROR = 0x00000010u,
    EASY_WIN_DLL_PROCESS_DETACH = 0u,
    EASY_WIN_DLL_PROCESS_ATTACH = 1u,
    EASY_SOURCE_DEBUG_IMAGE_READY = 0x40655944u
};

typedef struct EasyOsCriticalSection {
    void* debugInfo;
    int32_t lockCount;
    int32_t recursionCount;
    void* owningThread;
    void* lockSemaphore;
    uintptr_t spinCount;
} EasyOsCriticalSection;

EASY_OS_IMPORT EasyHandle EASY_OS_STDCALL GetProcessHeap(void);
EASY_OS_IMPORT void* EASY_OS_STDCALL HeapAlloc(EasyHandle heap, uint32_t flags, size_t bytes);
EASY_OS_IMPORT int32_t EASY_OS_STDCALL HeapFree(EasyHandle heap, uint32_t flags, void* mem);
EASY_OS_IMPORT uint32_t EASY_OS_STDCALL GetModuleFileNameW(EasyLibHandle module, EasyUtf16* buffer, uint32_t size);

EASY_OS_IMPORT int32_t EASY_OS_STDCALL MultiByteToWideChar(uint32_t codePage, uint32_t flags,
                                                           const char* src, int32_t srcLen,
                                                           EasyUtf16* dst, int32_t dstLen);
EASY_OS_IMPORT int32_t EASY_OS_STDCALL WideCharToMultiByte(uint32_t codePage, uint32_t flags,
                                                           const EasyUtf16* src, int32_t srcLen,
                                                           char* dst, int32_t dstLen,
                                                           const char* defaultChar, int32_t* usedDefault);
EASY_OS_IMPORT EasyLibHandle EASY_OS_STDCALL LoadLibraryW(const EasyUtf16* fileName);
EASY_OS_IMPORT EasyLibHandle EASY_OS_STDCALL LoadLibraryExW(const EasyUtf16* fileName, EasyHandle reserved, uint32_t flags);
EASY_OS_IMPORT int32_t EASY_OS_STDCALL FreeLibrary(EasyLibHandle module);
EASY_OS_IMPORT void* EASY_OS_STDCALL GetProcAddress(EasyLibHandle module, const char* procName);
EASY_OS_IMPORT EasyHandle EASY_OS_STDCALL GetStdHandle(uint32_t which);
EASY_OS_IMPORT int32_t EASY_OS_STDCALL WriteFile(EasyHandle file, const void* data, uint32_t bytes,
                                                 uint32_t* written, void* overlapped);
EASY_OS_IMPORT __declspec(noreturn) void EASY_OS_STDCALL ExitProcess(uint32_t code);
EASY_OS_IMPORT int32_t EASY_OS_STDCALL MessageBoxA(void* hwnd, const char* text, const char* caption, uint32_t type);
EASY_OS_IMPORT void EASY_OS_STDCALL InitializeCriticalSection(EasyOsCriticalSection* cs);
EASY_OS_IMPORT void EASY_OS_STDCALL EnterCriticalSection(EasyOsCriticalSection* cs);
EASY_OS_IMPORT void EASY_OS_STDCALL LeaveCriticalSection(EasyOsCriticalSection* cs);
EASY_OS_IMPORT void EASY_OS_STDCALL DeleteCriticalSection(EasyOsCriticalSection* cs);
EASY_OS_IMPORT EasyLibHandle EASY_OS_STDCALL GetModuleHandleW(const EasyUtf16* moduleName);
EASY_OS_IMPORT int32_t EASY_OS_STDCALL IsDebuggerPresent(void);
EASY_OS_IMPORT void EASY_OS_STDCALL RaiseException(uint32_t code, uint32_t flags,
                                                   uint32_t argCount, const uintptr_t* args);

typedef void* (EASY_OS_STDCALL* EasyGetNewInfFn)(void);

static void* EasyOsAlloc(size_t bytes) {
    if (bytes == 0)
        bytes = 1;
    return HeapAlloc(GetProcessHeap(), EASY_WIN_HEAP_ZERO_MEMORY, bytes);
}

static void EasyOsFree(void* ptr) {
    if (ptr != NULL)
        (void)HeapFree(GetProcessHeap(), 0, ptr);
}

static size_t EasyStrLen(const char* text) {
    size_t len = 0;
    if (text == NULL)
        return 0;
    while (text[len] != '\0')
        ++len;
    return len;
}

static EasyUtf16* EasyUtf8ToUtf16(const char* text) {
    if (text == NULL || text[0] == '\0')
        return NULL;
    uint32_t cp = EASY_WIN_CP_UTF8;
    uint32_t flags = EASY_WIN_MB_ERR_INVALID_CHARS;
    int32_t needed = MultiByteToWideChar(cp, flags, text, -1, NULL, 0);
    if (needed <= 0) {
        cp = EASY_WIN_CP_ACP;
        flags = 0;
        needed = MultiByteToWideChar(cp, flags, text, -1, NULL, 0);
    }
    if (needed <= 0)
        return NULL;
    EasyUtf16* wide = (EasyUtf16*)EasyOsAlloc((size_t)needed * sizeof(EasyUtf16));
    if (wide == NULL)
        return NULL;
    if (MultiByteToWideChar(cp, flags, text, -1, wide, needed) <= 0) {
        EasyOsFree(wide);
        return NULL;
    }
    return wide;
}

static char* EasyUtf16ToMultiByte(const EasyUtf16* wide, int32_t wideLen, uint32_t codePage) {
    if (wide == NULL || wideLen == 0)
        return NULL;
    int32_t needed = WideCharToMultiByte(codePage, 0, wide, wideLen, NULL, 0, NULL, NULL);
    if (needed <= 0)
        return NULL;
    char* out = (char*)EasyOsAlloc((size_t)needed + 1u);
    if (out == NULL)
        return NULL;
    int32_t written = WideCharToMultiByte(codePage, 0, wide, wideLen, out, needed, NULL, NULL);
    if (written <= 0) {
        EasyOsFree(out);
        return NULL;
    }
    out[written] = '\0';
    return out;
}

static EasyUtf16* EasyQueryModulePathUtf16(void* moduleHandle, uint32_t* lengthOut) {
    uint32_t cap = 512u;
    if (lengthOut != NULL)
        *lengthOut = 0;
    for (;;) {
        EasyUtf16* buf = (EasyUtf16*)EasyOsAlloc((size_t)cap * sizeof(EasyUtf16));
        if (buf == NULL)
            return NULL;
        uint32_t got = GetModuleFileNameW((EasyLibHandle)moduleHandle, buf, cap);
        if (got == 0) {
            EasyOsFree(buf);
            return NULL;
        }
        if (got < cap - 1u || cap >= 32768u) {
            buf[got] = 0;
            if (lengthOut != NULL)
                *lengthOut = got;
            return buf;
        }
        EasyOsFree(buf);
        cap *= 2u;
    }
}

static char* EasyOsGetSelfDirEncoded(void* moduleHandle, uint32_t codePage) {
    uint32_t len = 0;
    EasyUtf16* wide = EasyQueryModulePathUtf16(moduleHandle, &len);
    if (wide == NULL || len == 0) {
        EasyOsFree(wide);
        return NULL;
    }
    uint32_t slashPos = len;
    while (slashPos > 0) {
        EasyUtf16 ch = wide[slashPos - 1u];
        if (ch == (EasyUtf16)'\\' || ch == (EasyUtf16)'/')
            break;
        --slashPos;
    }
    char* dir = (slashPos > 0) ? EasyUtf16ToMultiByte(wide, (int32_t)slashPos, codePage) : NULL;
    EasyOsFree(wide);
    return dir;
}

static char* EasyOsGetSelfDirUtf8(void* moduleHandle) {
    return EasyOsGetSelfDirEncoded(moduleHandle, EASY_WIN_CP_UTF8);
}

static char* EasyOsGetSelfDirRuntimeCharset(void* moduleHandle, uint32_t flags) {
    const uint32_t cp = (flags & EASY_DYNAMIC_FLAG_UTF8_RUNTIME) ? EASY_WIN_CP_UTF8 : EASY_WIN_CP_ACP;
    return EasyOsGetSelfDirEncoded(moduleHandle, cp);
}

static EasyLibHandle EasyOsLoadLibraryUtf8(const char* pathUtf8) {
    EasyUtf16* widePath = EasyUtf8ToUtf16(pathUtf8);
    if (widePath == NULL)
        return NULL;
    int hasSlash = 0;
    for (size_t i = 0; pathUtf8[i] != '\0'; ++i) {
        if (pathUtf8[i] == '\\' || pathUtf8[i] == '/') {
            hasSlash = 1;
            break;
        }
    }
    EasyLibHandle mod = hasSlash
        ? LoadLibraryExW(widePath, NULL, EASY_WIN_LOAD_WITH_ALTERED_SEARCH_PATH)
        : LoadLibraryW(widePath);
    EasyOsFree(widePath);
    return mod;
}

static void EasyOsUnloadLibrary(EasyLibHandle handle) {
    if (handle != NULL)
        (void)FreeLibrary(handle);
}

static void* EasyOsGetSymbol(EasyLibHandle handle, const char* name) {
    if (handle == NULL || name == NULL)
        return NULL;
    return GetProcAddress(handle, name);
}

static void EasyOsReportFatal(const char* message, uint32_t isConsole) {
    const char* text = (message != NULL) ? message : "Easy dynamic runtime initialization failed.";
    if (isConsole) {
        EasyHandle err = GetStdHandle(EASY_WIN_STD_ERROR_HANDLE);
        if (err != NULL) {
            uint32_t written = 0;
            (void)WriteFile(err, text, (uint32_t)EasyStrLen(text), &written, NULL);
            (void)WriteFile(err, "\r\n", 2u, &written, NULL);
        }
    } else {
        (void)MessageBoxA(NULL, text, "Easy Runtime", EASY_WIN_MB_OK_ICONERROR);
    }
}

static void EasyOsExit(uint32_t code) {
    ExitProcess(code);
}

#else
#error "Unsupported target OS: add POSIX dlopen/pthread shim here."
#endif

/* ============================================================================
 *  Pure-char* Path & Library Loader
 * ============================================================================ */

static void EasyMemCopy(char* dst, const char* src, size_t n) {
    for (size_t i = 0; i < n; ++i)
        dst[i] = src[i];
}

static char* EasyStrConcat3(const char* a, const char* b, const char* c) {
    const size_t la = EasyStrLen(a);
    const size_t lb = EasyStrLen(b);
    const size_t lc = EasyStrLen(c);
    char* out = (char*)EasyOsAlloc(la + lb + lc + 1u);
    if (out == NULL)
        return NULL;
    if (la > 0) EasyMemCopy(out, a, la);
    if (lb > 0) EasyMemCopy(out + la, b, lb);
    if (lc > 0) EasyMemCopy(out + la + lb, c, lc);
    out[la + lb + lc] = '\0';
    return out;
}

/* The compiler stages all dynamic dependencies beside the EXE or DLL.
 * EasyOsGetSelfDirUtf8 returns an absolute path with a trailing separator. */
static EasyLibHandle EasyLoadSibling(const char* dir, const char* name, const char* ext) {
    if (!dir || !*dir || !name || !*name)
        return NULL;
    char* path = EasyStrConcat3(dir, name, ext);
    if (!path)
        return NULL;
    EasyLibHandle mod = EasyOsLoadLibraryUtf8(path);
    EasyOsFree(path);
    return mod;
}

static EasyLibHandle EasyLoadCoreLibrary(const char* selfDir, const EasyDynamicProgramDescriptor* desc,
                                         const EasyDynamicRuntimeApi** apiOut) {
    const char* ext = (desc->flags & EASY_DYNAMIC_FLAG_DEBUG) ? ".fnr" : ".fne";
    EasyLibHandle mod = EasyLoadSibling(selfDir, desc->libraryNames[0], ext);
    if (mod == NULL)
        return NULL;
    EasyGetDynamicRuntimeApiFn getApi =
        (EasyGetDynamicRuntimeApiFn)EasyOsGetSymbol(mod, EASY_DYNAMIC_API_EXPORT_NAME);
    const EasyDynamicRuntimeApi* api = (getApi != NULL) ? getApi() : NULL;
    if (api == NULL ||
        api->abiVersion != EASY_DYNAMIC_RUNTIME_ABI_VERSION ||
        api->structSize < (uint32_t)sizeof(EasyDynamicRuntimeApi)) {
        EasyOsUnloadLibrary(mod);
        return NULL;
    }
    *apiOut = api;
    return mod;
}

static EasyLibHandle EasyLoadSupportLibrary(const char* selfDir, const char* libName, void** libInfoOut) {
    EasyLibHandle mod = EasyLoadSibling(selfDir, libName, ".fne");
    if (mod == NULL)
        return NULL;
    EasyGetNewInfFn getNewInf = (EasyGetNewInfFn)EasyOsGetSymbol(mod, "GetNewInf");
    if (getNewInf == NULL) {
        EasyOsUnloadLibrary(mod);
        return NULL;
    }
    void* info = getNewInf();
    if (info == NULL) {
        EasyOsUnloadLibrary(mod);
        return NULL;
    }
    *libInfoOut = info;
    return mod;
}

/* ============================================================================
 *  Bootstrap Runtime State & LLVM Forwarders
 * ============================================================================ */

extern const EasyDynamicProgramDescriptor easy_dyn_program_info;

/* Prefix of edk::abi::lib_info, naturally aligned on both x86 and x64. */
typedef struct EasyLibHeader {
    uint32_t format;
    const char* guid;
    int32_t major;
    int32_t minor;
} EasyLibHeader;

static int EasyMatchesCore(const EasyDynamicProgramDescriptor* desc, const EasyLibHeader* info) {
    if (!info || !info->guid || !desc->coreGuid) return 0;
    const char* a = desc->coreGuid;
    const char* b = info->guid;
    while (*a && *b) {
        if ((*a++ | 32) != (*b++ | 32)) return 0;
    }
    if (*a || *b) return 0;
    return desc->coreMajor == 1 && info->major == 1 &&
           info->minor >= 0 && (uint32_t)info->minor >= desc->coreMinor;
}
extern int EASY_DYN_CC EStartup(void);

typedef int32_t (EASY_DYN_CC* EasyDynamicFreeSafeFn)(void* ptr);

static const EasyDynamicRuntimeApi* g_api = NULL;
static EasyDynamicFreeSafeFn g_freeSafeFunc = NULL;
static uint32_t g_libCount = 0;
static EasyLibHandle* g_libHandles = NULL;
static void** g_libInfos = NULL;
static const EasyDynamicCmdFn** g_libCmdTables = NULL;
static uint32_t* g_libCmdCounts = NULL;
static int g_sharedHostApp = 0;
static EasyDynamicFreeFn g_localFreeFunc = NULL;
static uint32_t g_localDllCmdCount = 0;
static EasyLibHandle* g_localDllModules = NULL;
static void** g_localDllCmdAddrs = NULL;

static void EasyReleaseBootstrapTables(int unloadCore) {
    if (g_localDllModules != NULL) {
        for (uint32_t i = 0; i < g_localDllCmdCount; ++i) {
            if (g_localDllModules[i] != NULL) {
                EasyOsUnloadLibrary(g_localDllModules[i]);
                g_localDllModules[i] = NULL;
            }
        }
        EasyOsFree(g_localDllModules);
        g_localDllModules = NULL;
    }
    EasyOsFree(g_localDllCmdAddrs);
    g_localDllCmdAddrs = NULL;
    g_localDllCmdCount = 0;
    if (g_libHandles != NULL) {
        for (uint32_t i = g_libCount; i > 0; --i) {
            const uint32_t idx = i - 1u;
            if (idx == 0 && !unloadCore)
                continue;
            if (g_libHandles[idx] != NULL) {
                EasyOsUnloadLibrary(g_libHandles[idx]);
                g_libHandles[idx] = NULL;
            }
        }
        EasyOsFree(g_libHandles);
        g_libHandles = NULL;
    }
    EasyOsFree(g_libInfos);
    g_libInfos = NULL;
    EasyOsFree(g_libCmdTables);
    g_libCmdTables = NULL;
    EasyOsFree(g_libCmdCounts);
    g_libCmdCounts = NULL;
    g_libCount = 0;
    g_api = NULL;
    g_freeSafeFunc = NULL;
}

static int EasyBootstrapStart(void* selfModule, int* result) {
    const EasyDynamicProgramDescriptor* desc = &easy_dyn_program_info;
    const uint32_t isConsole = (desc->flags & EASY_DYNAMIC_FLAG_CONSOLE) ? 1u : 0u;
    if (desc->abiVersion != EASY_DYNAMIC_RUNTIME_ABI_VERSION ||
        desc->libraryCount == 0 || desc->libraryNames == NULL || !desc->libraryNames[0]) {
        EasyOsReportFatal("Easy dynamic program descriptor is invalid.", isConsole);
        return 0;
    }

    char* selfDirUtf8 = EasyOsGetSelfDirUtf8(selfModule);
    char* selfDirRuntime = EasyOsGetSelfDirRuntimeCharset(selfModule, desc->flags);

    const EasyDynamicRuntimeApi* api = NULL;
    EasyLibHandle coreHandle = EasyLoadCoreLibrary(selfDirUtf8, desc, &api);
    if (coreHandle == NULL || api == NULL) {
        EasyOsFree(selfDirUtf8);
        EasyOsFree(selfDirRuntime);
        EasyOsReportFatal("Failed to load ERT beside the program.", isConsole);
        return 0;
    }

    EasyGetNewInfFn coreGetNewInf = (EasyGetNewInfFn)EasyOsGetSymbol(coreHandle, "GetNewInf");
    void* coreInfo = (coreGetNewInf != NULL) ? coreGetNewInf() : NULL;
    if (!EasyMatchesCore(desc, (const EasyLibHeader*)coreInfo)) {
        EasyOsUnloadLibrary(coreHandle);
        EasyOsFree(selfDirUtf8);
        EasyOsFree(selfDirRuntime);
        EasyOsReportFatal("Easy core runtime GUID or ABI version mismatch.", isConsole);
        return 0;
    }

    const uint32_t count = desc->libraryCount;
    g_libHandles = (EasyLibHandle*)EasyOsAlloc((size_t)count * sizeof(EasyLibHandle));
    g_libInfos = (void**)EasyOsAlloc((size_t)count * sizeof(void*));
    g_libCmdTables = (const EasyDynamicCmdFn**)EasyOsAlloc((size_t)count * sizeof(const EasyDynamicCmdFn*));
    g_libCmdCounts = (uint32_t*)EasyOsAlloc((size_t)count * sizeof(uint32_t));
    if (!g_libHandles || !g_libInfos || !g_libCmdTables || !g_libCmdCounts) {
        EasyOsUnloadLibrary(coreHandle);
        EasyReleaseBootstrapTables(0);
        EasyOsFree(selfDirUtf8);
        EasyOsFree(selfDirRuntime);
        EasyOsReportFatal("Out of memory initializing Easy dynamic runtime.", isConsole);
        return 0;
    }

    g_api = api;
    g_freeSafeFunc = (EasyDynamicFreeSafeFn)EasyOsGetSymbol(coreHandle, "krnl_MFreeSafe");
    g_libCount = count;
    g_libHandles[0] = coreHandle;
    g_libInfos[0] = coreInfo;
    g_libCmdTables[0] = api->getLibCommandTable(coreInfo, &g_libCmdCounts[0]);

    for (uint32_t i = 1u; i < count; ++i) {
        const char* libName = desc->libraryNames[i];
        if (libName == NULL || libName[0] == '\0') {
            g_libHandles[i] = NULL;
            g_libInfos[i] = NULL;
            g_libCmdTables[i] = NULL;
            g_libCmdCounts[i] = 0;
            continue;
        }
        void* info = NULL;
        EasyLibHandle mod = EasyLoadSupportLibrary(selfDirUtf8, libName, &info);
        if (mod == NULL || info == NULL) {
            char* msg = EasyStrConcat3("Failed to load Easy support library: ",
                                       libName ? libName : "(unknown)", ".fne");
            EasyOsReportFatal(msg, isConsole);
            EasyOsFree(msg);
            EasyReleaseBootstrapTables(1);
            EasyOsFree(selfDirUtf8);
            EasyOsFree(selfDirRuntime);
            return 0;
        }
        g_libHandles[i] = mod;
        g_libInfos[i] = info;
        g_libCmdTables[i] = api->getLibCommandTable(info, &g_libCmdCounts[i]);
    }

    const int isEPackage = (desc->flags & EASY_DYNAMIC_FLAG_EPACKAGE) != 0u;
    if (isEPackage && api->isAppConfigured != NULL && api->isAppConfigured()) {
        g_sharedHostApp = 1;
        EasyOsFree(selfDirUtf8);
        EasyOsFree(selfDirRuntime);
        (void)api->runWithModuleState(&EStartup);
        return 1;
    }

    EasyDynamicAppConfig cfg;
    cfg.structSize = (uint32_t)sizeof(EasyDynamicAppConfig);
    cfg.runMode = (desc->flags & EASY_DYNAMIC_FLAG_DEBUG) ? 2u : 1u;
    cfg.isDll = (desc->flags & EASY_DYNAMIC_FLAG_DLL) ? 1u : 0u;
    cfg.initialId = desc->initialId;
    cfg.formsSize = desc->formsSize;
    cfg.libraryCount = count;
    cfg.dllCommandCount = desc->dllCommandCount;
    cfg.flags = desc->flags;
    cfg.codeBase = desc->codeBase;
    cfg.formsData = desc->formsData;
    cfg.libraries = g_libInfos;
    cfg.dllFiles = desc->dllFiles;
    cfg.dllCommands = desc->dllCommands;
    cfg.appDir = selfDirRuntime;

    const int configured = api->configureApp(&cfg);
    EasyOsFree(selfDirUtf8);
    EasyOsFree(selfDirRuntime);
    if (!configured) {
        EasyReleaseBootstrapTables(1);
        EasyOsReportFatal("Easy core runtime rejected dynamic program configuration.", isConsole);
        return 0;
    }

    const int code = api->runWithModuleState(&EStartup);
    if (result) *result = code;
    return 1;
}

static void EasyBootstrapShutdown(int unloadCore) {
    if (g_sharedHostApp) {
        if (g_localFreeFunc != NULL) {
            EasyDynamicFreeFn fn = g_localFreeFunc;
            g_localFreeFunc = NULL;
            fn();
        }
        g_sharedHostApp = 0;
        EasyReleaseBootstrapTables(unloadCore);
        return;
    }
    if (g_api != NULL && g_api->shutdownUserProgram != NULL)
        g_api->shutdownUserProgram();
    EasyReleaseBootstrapTables(unloadCore);
}

/* --- Support library command dispatch & core runtime forwarders --- */

void EASY_DYN_CC easy_dyn_call_lib_cmd(uint32_t libIndex, uint32_t cmdIndex,
                                       void* retData, int32_t argCount, void* argData) {
    if (libIndex < g_libCount && g_libCmdTables != NULL && g_libCmdCounts != NULL) {
        const EasyDynamicCmdFn* table = g_libCmdTables[libIndex];
        if (table != NULL && cmdIndex < g_libCmdCounts[libIndex]) {
            EasyDynamicCmdFn fn = table[cmdIndex];
            if (fn != NULL) {
                fn(retData, argCount, argData);
                return;
            }
        }
    }
    if (g_api != NULL && g_api->reportError != NULL)
        g_api->reportError(0, libIndex, cmdIndex);
}

void EASY_DYN_CC krnl_InitUserProgram(void) {
    if (g_api != NULL && !g_sharedHostApp) g_api->initUserProgram();
}

void EASY_DYN_CC _krnl_MANotifyFreeFunc(EasyDynamicFreeFn callback) {
    if (g_sharedHostApp) {
        g_localFreeFunc = callback;
        return;
    }
    if (g_api != NULL) g_api->notifyFreeFunc(callback);
}

void EASY_DYN_CC krnl_MMessageLoop(void) {
    if (g_api != NULL) g_api->messageLoop();
}

void EASY_DYN_CC krnl_MLoadBeginWin(uint32_t formId) {
    if (g_api != NULL) g_api->loadBeginWin(formId);
}

void* EASY_DYN_CC krnl_MMalloc(uint32_t size) {
    return (g_api != NULL) ? g_api->mallocMem(size) : NULL;
}

void* EASY_DYN_CC krnl_MRealloc(void* ptr, uint32_t size) {
    return (g_api != NULL) ? g_api->reallocMem(ptr, size) : NULL;
}

void EASY_DYN_CC krnl_MFree(void* ptr) {
    if (g_api != NULL) g_api->freeMem(ptr);
}

int32_t EASY_DYN_CC krnl_MFreeSafe(void* ptr) {
    if (g_freeSafeFunc != NULL)
        return g_freeSafeFunc(ptr);
    if (g_api != NULL) {
        g_api->freeMem(ptr);
        return ptr != NULL ? 1 : 0;
    }
    return 0;
}

void EASY_DYN_CC krnl_MExitProcess(int32_t exitCode) {
    if (g_api != NULL) g_api->exitProcess(exitCode);
    EasyOsExit((uint32_t)exitCode);
}

void EASY_DYN_CC krnl_MReportError(int32_t errorIndex, uint32_t methodId, uint32_t offset) {
    if (g_api != NULL) g_api->reportError(errorIndex, methodId, offset);
}

int64_t EASY_DYN_CC krnl_MReadProperty(uint32_t formId, uint32_t unitId,
                                       int32_t propIndex, int32_t arg) {
    return (g_api != NULL) ? g_api->readProperty(formId, unitId, propIndex, arg) : 0;
}

void EASY_DYN_CC krnl_MWriteProperty(uint32_t formId, uint32_t unitId,
                                     int32_t propIndex, int32_t arg,
                                     uint32_t val1, uint32_t val2) {
    if (g_api != NULL) g_api->writeProperty(formId, unitId, propIndex, arg, val1, val2);
}

void EASY_DYN_CC krnl_WritePropertyNative(uint32_t formId, uint32_t unitId,
                                          int32_t propIndex, int32_t arg,
                                          uintptr_t val1, uintptr_t val2) {
    if (g_api != NULL) g_api->writePropertyNative(formId, unitId, propIndex, arg, val1, val2);
}

static void* EasyResolveLocalDllCommand(uint32_t index) {
    const EasyDynamicProgramDescriptor* desc = &easy_dyn_program_info;
    if (index >= desc->dllCommandCount || desc->dllFiles == NULL || desc->dllCommands == NULL)
        return NULL;
    if (g_localDllCmdAddrs == NULL) {
        g_localDllCmdCount = desc->dllCommandCount;
        g_localDllModules = (EasyLibHandle*)EasyOsAlloc((size_t)g_localDllCmdCount * sizeof(EasyLibHandle));
        g_localDllCmdAddrs = (void**)EasyOsAlloc((size_t)g_localDllCmdCount * sizeof(void*));
        if (g_localDllModules == NULL || g_localDllCmdAddrs == NULL)
            return NULL;
    }
    if (g_localDllCmdAddrs[index] != NULL)
        return g_localDllCmdAddrs[index];
    const char* dllFile = desc->dllFiles[index];
    const char* cmdName = desc->dllCommands[index];
    if (dllFile == NULL || dllFile[0] == '\0' || cmdName == NULL || cmdName[0] == '\0')
        return NULL;
    EasyLibHandle mod = EasyOsLoadLibraryUtf8(dllFile);
    if (mod == NULL)
        return NULL;
    const char* procKey = cmdName;
    if (cmdName[0] == '#') {
        uintptr_t ord = 0;
        for (size_t i = 1; cmdName[i] >= '0' && cmdName[i] <= '9'; ++i)
            ord = ord * 10u + (uintptr_t)(cmdName[i] - '0');
        if (ord > 0 && ord <= 0xFFFFu)
            procKey = (const char*)ord;
    }
    void* addr = EasyOsGetSymbol(mod, procKey);
    if (addr == NULL) {
        EasyOsUnloadLibrary(mod);
        return NULL;
    }
    g_localDllModules[index] = mod;
    g_localDllCmdAddrs[index] = addr;
    return addr;
}

void* EASY_DYN_CC _GetDllCmdAdr(uint32_t index) {
    if (g_sharedHostApp)
        return EasyResolveLocalDllCommand(index);
    return (g_api != NULL) ? g_api->resolveDllCommand(index) : NULL;
}

void* EASY_DYN_CC krnl_ResolveDllCommand(uint32_t index) {
    return _GetDllCmdAdr(index);
}

char* EASY_DYN_CC _krnl_MADir(char* pattern, int32_t attr, int32_t kind, void** handleOut) {
    return (g_api != NULL) ? g_api->dir(pattern, attr, kind, handleOut) : NULL;
}

void EASY_DYN_CC _krnl_MAFindClose(void* handle) {
    if (g_api != NULL) g_api->findClose(handle);
}

void* EASY_DYN_CC krnl_EpkResolve(const char* pkgNameUtf8, const char* exportSymAscii, void** cacheSlot) {
    return (g_api != NULL && g_api->epkResolve != NULL)
        ? g_api->epkResolve(pkgNameUtf8, exportSymAscii, cacheSlot)
        : NULL;
}

#if defined(_WIN32)
EASY_OS_IMPORT uint32_t EASY_OS_STDCALL GetCurrentThreadId(void);

/* Only the paused thread can prove it has returned to the caller's next
 * statement. x86/x64 frames grow downwards. A null frame means program shutdown. */
void EASY_DYN_CC easy_dyn_debug_flush(EasyDebugTextPool* pool, void* frame) {
    uint32_t count = __atomic_load_n(&pool->pending, __ATOMIC_ACQUIRE);
    if ((frame && !count) || count > EASY_DEBUG_TEXT_SLOTS ||
        !__atomic_compare_exchange_n(&pool->pending, &count, EASY_DEBUG_TEXT_BUSY,
                                     0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
        return;
    if (!frame) {
        pool->magic = 0;
        count = EASY_DEBUG_TEXT_SLOTS;
    }
    const uint32_t tid = GetCurrentThreadId();
    uint32_t kept = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const uint64_t old = pool->buffers[i];
        if (frame && old && (pool->owner_thread[i] != tid ||
                             (uint64_t)(uintptr_t)frame < pool->release_frame[i])) {
            /* Keep pending entries contiguous, returning spares to the tail. */
            pool->buffers[i] = pool->buffers[kept];
            pool->buffers[kept] = old;
            pool->owner_thread[kept] = pool->owner_thread[i];
            pool->release_frame[kept++] = pool->release_frame[i];
            continue;
        }
        if (old) krnl_MFree((void*)(uintptr_t)old);
        pool->buffers[i] = frame ? (uint64_t)(uintptr_t)krnl_MMalloc(EASY_DEBUG_TEXT_CAPACITY) : 0u;
    }
    __atomic_store_n(&pool->pending, kept, __ATOMIC_RELEASE);
}

static EasyDebugThread* debug_threads;

/* One slot per active source thread. Only the owner touches its frame chain.
 * The debugger reads it while all target threads are suspended. */
void EASY_DYN_CC easy_dyn_debug_enter(EasyDebugFrame* frame, void* bp) {
    frame->slot = 0u;
    if (!debug_threads) return;
    const uint32_t tid = GetCurrentThreadId();
    EasyDebugThread* slot = 0;
    for (uint32_t i = 0; i < EASY_DEBUG_THREAD_SLOTS; ++i) {
        EasyDebugThread* t = &debug_threads[((tid >> 2) + i) % EASY_DEBUG_THREAD_SLOTS];
        if (__atomic_load_n(&t->tid, __ATOMIC_ACQUIRE) == tid) {
            slot = t;
            break;
        }
    }
    if (!slot) {
        for (uint32_t i = 0; i < EASY_DEBUG_THREAD_SLOTS; ++i) {
            EasyDebugThread* t = &debug_threads[((tid >> 2) + i) % EASY_DEBUG_THREAD_SLOTS];
            uint32_t empty = 0;
            if (__atomic_compare_exchange_n(&t->tid, &empty, tid, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) {
                slot = t;
                break;
            }
        }
    }
    if (!slot) return; /* Native unwinding remains available. */
    frame->pc = 0u;
    frame->bp = (uint64_t)(uintptr_t)bp;
    frame->slot = (uint64_t)(uintptr_t)slot;
    frame->previous = slot->top;
    slot->top = (uint64_t)(uintptr_t)frame;
    __atomic_thread_fence(__ATOMIC_RELEASE);
}

void EASY_DYN_CC easy_dyn_debug_leave(EasyDebugFrame* frame) {
    EasyDebugThread* slot = (EasyDebugThread*)(uintptr_t)frame->slot;
    if (!slot) return;
    slot->top = frame->previous;
    __atomic_thread_fence(__ATOMIC_RELEASE);
    if (!frame->previous) __atomic_store_n(&slot->tid, 0, __ATOMIC_RELEASE);
}

void EASY_DYN_CC easy_dyn_debug_ready(const void* debugSectionAnchor, EasyDebugTextPool* pool,
                                      EasyDebugThread* threads) {
    (void)debugSectionAnchor;
    if (!IsDebuggerPresent())
        return;
    for (uint32_t i = 0; i < EASY_DEBUG_TEXT_SLOTS; ++i)
        pool->buffers[i] = (uint64_t)(uintptr_t)krnl_MMalloc(EASY_DEBUG_TEXT_CAPACITY);
    pool->magic = EASY_DEBUG_TEXT_MAGIC;
    const uintptr_t imageBase = (uintptr_t)GetModuleHandleW(NULL);
    debug_threads = threads;
    uintptr_t fields[4];
    fields[0] = imageBase;
    fields[1] = (uintptr_t)pool;
    fields[2] = imageBase;
    fields[3] = (uintptr_t)threads;
    RaiseException(EASY_SOURCE_DEBUG_IMAGE_READY, 0u, 4u, fields);
}
#endif

/* ============================================================================
 *  Target Entry Point: EXE vs DLL
 * ============================================================================ */

#if EASY_DYNAMIC_TARGET_DLL

static void* g_selfModule = NULL;
static EasyOsCriticalSection g_initLock;
static int g_lockInitialized = 0;
static volatile int g_started = 0;
static int g_initializing = 0;
static int g_startFailed = 0;

void EASY_DYN_CC easy_dyn_ensure_started(void) {
    if (g_started)
        return;
    if (!g_lockInitialized)
        return;
    EnterCriticalSection(&g_initLock);
    if (!g_started && !g_initializing && !g_startFailed) {
        g_initializing = 1;
        if (EasyBootstrapStart(g_selfModule, NULL))
            g_started = 1;
        else
            g_startFailed = 1;
        g_initializing = 0;
    }
    LeaveCriticalSection(&g_initLock);
}

void EASY_DYN_CC EasyEpkEnsureStarted(void) {
    easy_dyn_ensure_started();
}

void EASY_DYN_CC EasyEpkShutdown(void) {
    if (!g_lockInitialized)
        return;
    EnterCriticalSection(&g_initLock);
    if (g_started) {
        g_started = 0;
        g_startFailed = 0;
        EasyBootstrapShutdown(1);
    }
    LeaveCriticalSection(&g_initLock);
}

int32_t EASY_OS_STDCALL DllMain(void* module, uint32_t reason, void* reserved) {
    if (reason == EASY_WIN_DLL_PROCESS_ATTACH) {
        g_selfModule = module;
        InitializeCriticalSection(&g_initLock);
        g_lockInitialized = 1;
        return 1;
    }
    if (reason == EASY_WIN_DLL_PROCESS_DETACH) {
        if (reserved == NULL) {
            if (g_started) {
                g_started = 0;
                EasyBootstrapShutdown(1);
            }
            if (g_lockInitialized) {
                g_lockInitialized = 0;
                DeleteCriticalSection(&g_initLock);
            }
        }
        return 1;
    }
    return 1;
}

#else

void EASY_DYN_CC easy_dyn_ensure_started(void) {}

int EASY_DYN_CC main(void) {
    int result = 0;
    if (!EasyBootstrapStart(NULL, &result))
        return 1;
    EasyBootstrapShutdown(0);
    return result;
}

void EASY_DYN_CC EasyDynamicExeEntry(void) {
    ExitProcess((uint32_t)main());
}

#endif
