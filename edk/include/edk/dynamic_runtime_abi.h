#ifndef EASYC_RT_DYNAMIC_RUNTIME_ABI_H
#define EASYC_RT_DYNAMIC_RUNTIME_ABI_H

/* LLVM 动态产物、动态引导程序与 ERT 之间的纯 C ABI（定宽整数、无 wchar_t，x86/x64 自然对齐无填充）。 */

#ifdef EASY_DYNAMIC_ABI_FREESTANDING
typedef signed char int8_t;
typedef unsigned char uint8_t;
typedef short int16_t;
typedef unsigned short uint16_t;
typedef int int32_t;
typedef unsigned int uint32_t;
typedef long long int64_t;
typedef unsigned long long uint64_t;
typedef __UINTPTR_TYPE__ uintptr_t;
typedef __SIZE_TYPE__ size_t;
#else
#include <stddef.h>
#include <stdint.h>
#endif

#if defined(_WIN32) || defined(_MSC_VER)
#define EASY_DYN_CC __cdecl
#else
#define EASY_DYN_CC
#endif

#define EASY_DYNAMIC_RUNTIME_ABI_VERSION 1u
#define EASY_DYNAMIC_API_EXPORT_NAME "EasyclGetDynamicRuntimeApi"

#ifdef __cplusplus
extern "C" {
#endif

enum EasyDynamicProgramFlags {
    EASY_DYNAMIC_FLAG_DLL = 1u << 0,
    EASY_DYNAMIC_FLAG_CONSOLE = 1u << 1,
    EASY_DYNAMIC_FLAG_UTF8_RUNTIME = 1u << 2,
    EASY_DYNAMIC_FLAG_DEBUG = 1u << 3,
    EASY_DYNAMIC_FLAG_EPACKAGE = 1u << 4
};

#define EASY_DEBUG_SECTION_MAGIC 0x47424445u /* "EDBG" */
#define EASY_DEBUG_SECTION_VERSION 1u

/* Windows (x86/x64) LLVM debug images publish this pool in ImageReady's second word.
 * During a stop the IDE swaps ERT-owned spare buffers into text variables.
 * The first pending entries then own the displaced values, including null.
 * All target pointers are fixed-width uint64_t with zero padding on x86/x64. */
#define EASY_DEBUG_TEXT_MAGIC 0x3354454fu /* "OET3" */
#define EASY_DEBUG_TEXT_SLOTS 32u
#define EASY_DEBUG_TEXT_CAPACITY 16385u
#define EASY_DEBUG_TEXT_BUSY 0xffffffffu
typedef struct EasyDebugTextPool {
    uint32_t magic;
    uint32_t pending;
    uint64_t buffers[EASY_DEBUG_TEXT_SLOTS];
    /* An unfinished expression in a caller may still use the displaced text. */
    uint32_t owner_thread[EASY_DEBUG_TEXT_SLOTS];
    uint64_t release_frame[EASY_DEBUG_TEXT_SLOTS];
} EasyDebugTextPool;

/* Debug-only source frames survive calls into libraries which omit frame pointers
 * and Win64 large frames where [rbp] does not link to the caller's saved rbp.
 * pc is the address of an existing statement marker, never a host pointer. */
#define EASY_DEBUG_THREAD_SLOTS 256u
typedef struct EasyDebugThread {
    uint32_t tid;
    uint32_t reserved;
    uint64_t top;
} EasyDebugThread;
typedef struct EasyDebugFrame {
    uint64_t pc;
    uint64_t bp;
    uint64_t previous;
    uint64_t slot;
} EasyDebugFrame;

typedef struct EasyDebugSectionHeader {
    uint32_t magic;
    uint32_t version;
    uint32_t handlerCount;
    uint32_t pointCount;
    uint32_t globalCount;
    const void* handlers;
    const void* points;
    const void* globals;
} EasyDebugSectionHeader;

typedef struct EasyDebugHandlerRecord {
    uint32_t handlerId;
    const void* startAddr;
} EasyDebugHandlerRecord;

typedef struct EasyDebugPointRecord {
    uint32_t handlerId;
    uint32_t sourceOffset;
    const void* codeAddr;
    uint32_t flags;
} EasyDebugPointRecord;

typedef struct EasyDebugGlobalRecord {
    uint32_t varId;
    uint32_t width;
    uint32_t group;
    const void* addr;
} EasyDebugGlobalRecord;

/*
 * Static descriptor emitted by LLVM IR as @easy_dyn_program_info.
 * Six 32-bit fields (24 bytes, aligned on both 4- and 8-byte boundaries)
 * followed by pointer fields ensure identical zero-padding layout on x86/x64.
 */
typedef struct EasyDynamicProgramDescriptor {
    uint32_t abiVersion;
    uint32_t flags;
    uint32_t initialId;
    uint32_t formsSize;
    uint32_t libraryCount;
    uint32_t dllCommandCount;
    const void* codeBase;
    const void* formsData;
    const char* const* libraryNames; /* UTF-8 library basenames, core first */
    const char* const* dllFiles;     /* Runtime-charset C strings */
    const char* const* dllCommands;  /* Runtime-charset C strings */
    const char* coreGuid;
    uint32_t coreMajor;             /* 0 for archives predating ERT */
    uint32_t coreMinor;
} EasyDynamicProgramDescriptor;

/*
 * Runtime configuration passed by the dynamic bootstrap to ERT before
 * invoking EStartup(). All text fields are pure char* strings.
 */
typedef struct EasyDynamicAppConfig {
    uint32_t structSize;
    uint32_t runMode;         /* 1 = release, 2 = debug */
    uint32_t isDll;           /* 0 = executable, 1 = shared library */
    uint32_t initialId;
    uint32_t formsSize;
    uint32_t libraryCount;
    uint32_t dllCommandCount;
    uint32_t flags;
    const void* codeBase;
    const void* formsData;
    void* const* libraries;   /* Array of LIB_INFO* handles (slot 0 = ERT) */
    const char* const* dllFiles;
    const char* const* dllCommands;
    const char* appDir;       /* Runtime-charset directory of the EXE/DLL (optional) */
} EasyDynamicAppConfig;

typedef void (EASY_DYN_CC* EasyDynamicFreeFn)(void);
typedef int (EASY_DYN_CC* EasyDynamicEntryFn)(void);
typedef void (EASY_DYN_CC* EasyDynamicCmdFn)(void* retData, int32_t argCount, void* argData);

typedef struct EasyDynamicRuntimeApi {
    uint32_t abiVersion;
    uint32_t structSize;

    int (EASY_DYN_CC* configureApp)(const EasyDynamicAppConfig* config);
    int (EASY_DYN_CC* runWithModuleState)(EasyDynamicEntryFn entry);
    void (EASY_DYN_CC* initUserProgram)(void);
    void (EASY_DYN_CC* shutdownUserProgram)(void);
    const EasyDynamicCmdFn* (EASY_DYN_CC* getLibCommandTable)(const void* libInfo, uint32_t* countOut);

    void* (EASY_DYN_CC* mallocMem)(uint32_t size);
    void* (EASY_DYN_CC* reallocMem)(void* ptr, uint32_t size);
    void (EASY_DYN_CC* freeMem)(void* ptr);

    void (EASY_DYN_CC* loadBeginWin)(uint32_t formId);
    void (EASY_DYN_CC* messageLoop)(void);
    void (EASY_DYN_CC* notifyFreeFunc)(EasyDynamicFreeFn callback);
    void (EASY_DYN_CC* reportError)(int32_t errorIndex, uint32_t methodId, uint32_t offset);
    void (EASY_DYN_CC* exitProcess)(int32_t exitCode);

    int64_t (EASY_DYN_CC* readProperty)(uint32_t formId, uint32_t unitId,
                                        int32_t propIndex, int32_t arg);
    void (EASY_DYN_CC* writeProperty)(uint32_t formId, uint32_t unitId,
                                      int32_t propIndex, int32_t arg,
                                      uint32_t val1, uint32_t val2);
    void (EASY_DYN_CC* writePropertyNative)(uint32_t formId, uint32_t unitId,
                                            int32_t propIndex, int32_t arg,
                                            uintptr_t val1, uintptr_t val2);

    void* (EASY_DYN_CC* resolveDllCommand)(uint32_t index);
    char* (EASY_DYN_CC* dir)(char* pattern, int32_t attr, int32_t kind, void** handleOut);
    void (EASY_DYN_CC* findClose)(void* handle);

    /* E-Package (.epk = native PE DLL / ELF .so) runtime hooks */
    int (EASY_DYN_CC* isAppConfigured)(void);
    int (EASY_DYN_CC* epkLoadFile)(const char* filePath, const char* pkgNameOptional);
    int (EASY_DYN_CC* epkLoadData)(const char* pkgName, const void* data, uint32_t size);
    int (EASY_DYN_CC* epkUnload)(const char* pkgName);
    int (EASY_DYN_CC* epkIsLoaded)(const char* pkgName);
    void* (EASY_DYN_CC* epkResolve)(const char* pkgNameUtf8, const char* exportSymAscii, void** cacheSlot);
} EasyDynamicRuntimeApi;

typedef const EasyDynamicRuntimeApi* (EASY_DYN_CC* EasyGetDynamicRuntimeApiFn)(void);

#ifdef __cplusplus
}
#endif

#endif /* EASYC_RT_DYNAMIC_RUNTIME_ABI_H */
