#pragma once

#include <edk/abi.hpp>
#include <cstddef>
#include <cstdint>
#include <type_traits>

// Static runtime ABI mirror for __eapp_info (LLVM emits target-width pointers via %EasyStaticAppInfo).
struct EAppInfo {
    std::uint32_t runMode;
    std::int32_t isDll;
    std::uint32_t initialId;
    const void* codeBase;
    const void* constData;
    std::uint32_t constDataSize;
    std::uint8_t* formArchive;
    std::uint32_t formArchiveSize;
    int libraryCount;
    const edk::abi::lib_info** libraries;
    int dllCommandCount;
    const char* const* dllFiles;
    const char* const* dllCommands;
};

static_assert(std::is_standard_layout_v<EAppInfo> && std::is_trivially_copyable_v<EAppInfo>);
#if UINTPTR_MAX == 0xFFFFFFFFu
static_assert(sizeof(EAppInfo) == 0x34 && sizeof(void*) == 4);
static_assert(offsetof(EAppInfo, runMode) == 0x00 && offsetof(EAppInfo, isDll) == 0x04 &&
              offsetof(EAppInfo, initialId) == 0x08 && offsetof(EAppInfo, codeBase) == 0x0C &&
              offsetof(EAppInfo, constData) == 0x10 && offsetof(EAppInfo, constDataSize) == 0x14 &&
              offsetof(EAppInfo, formArchive) == 0x18 && offsetof(EAppInfo, formArchiveSize) == 0x1C &&
              offsetof(EAppInfo, libraryCount) == 0x20 && offsetof(EAppInfo, libraries) == 0x24 &&
              offsetof(EAppInfo, dllCommandCount) == 0x28 && offsetof(EAppInfo, dllFiles) == 0x2C &&
              offsetof(EAppInfo, dllCommands) == 0x30);
#elif UINTPTR_MAX == 0xFFFFFFFFFFFFFFFFull
static_assert(sizeof(EAppInfo) == 0x58 && sizeof(void*) == 8);
static_assert(offsetof(EAppInfo, runMode) == 0x00 && offsetof(EAppInfo, isDll) == 0x04 &&
              offsetof(EAppInfo, initialId) == 0x08 && offsetof(EAppInfo, codeBase) == 0x10 &&
              offsetof(EAppInfo, constData) == 0x18 && offsetof(EAppInfo, constDataSize) == 0x20 &&
              offsetof(EAppInfo, formArchive) == 0x28 && offsetof(EAppInfo, formArchiveSize) == 0x30 &&
              offsetof(EAppInfo, libraryCount) == 0x34 && offsetof(EAppInfo, libraries) == 0x38 &&
              offsetof(EAppInfo, dllCommandCount) == 0x40 && offsetof(EAppInfo, dllFiles) == 0x48 &&
              offsetof(EAppInfo, dllCommands) == 0x50);
#endif
