#pragma once

#include <edk.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <type_traits>

namespace eapi {

// Unaligned 1-byte-aligned char* slot matching Easy Language's packed (`<{ ... }>`)
// compound struct ABI on both x86 (4B) and x64 (8B) with zero UB or packed-member warnings.
struct PackedCharPtr {
    unsigned char raw[sizeof(char*)]{};

    PackedCharPtr() noexcept = default;
    PackedCharPtr(std::nullptr_t) noexcept {}
    PackedCharPtr(char* p) noexcept { set(p); }

    [[nodiscard]] char* get() const noexcept {
        char* p = nullptr;
        std::memcpy(&p, raw, sizeof(p));
        return p;
    }
    void set(char* p) noexcept {
        std::memcpy(raw, &p, sizeof(p));
    }
    PackedCharPtr& operator=(char* p) noexcept {
        set(p);
        return *this;
    }
    PackedCharPtr& operator=(std::nullptr_t) noexcept {
        set(nullptr);
        return *this;
    }
    operator char*() const noexcept { return get(); }
    operator std::string_view() const noexcept {
        const char* p = get();
        return p ? std::string_view(p) : std::string_view{};
    }
    explicit operator bool() const noexcept { return get() != nullptr; }
};

static_assert(sizeof(PackedCharPtr) == sizeof(char*));
static_assert(alignof(PackedCharPtr) == 1);
static_assert(std::is_standard_layout_v<PackedCharPtr> && std::is_trivially_copyable_v<PackedCharPtr>);

// ============================================================================
// Exact Easy Language Compound Struct Layouts (matching types/*.cpp & easycl `<{...}>`)
// ============================================================================

#pragma pack(push, 1)

// Type 1: 矩形数据 (Rect)
struct Rect {
    std::int32_t Left = 0;
    std::int32_t Top = 0;
    std::int32_t Right = 0;
    std::int32_t Bottom = 0;
};

// Type 2: CPU信息 (CPUInfo)
struct CPUInfo {
    PackedCharPtr Vendor{};
    PackedCharPtr ProcessorName{};
    std::int32_t  ClockFrequency = 0;
    PackedCharPtr Description{};
    std::int32_t  L1Size = 0;
    std::int32_t  L2Size = 0;
    PackedCharPtr SerialNumber{};
    std::int32_t  Bit = 0;
};

// Type 3: 系统信息 (SystemInfo)
struct SystemInfo {
    PackedCharPtr OsName{};
    PackedCharPtr Version{};
    std::int32_t  BuildNumber = 0;
    PackedCharPtr ServicePack{};
    PackedCharPtr CurUserName{};
    PackedCharPtr WindowsFolder{};
    PackedCharPtr SysFolder{};
    std::int32_t  CodePage = 0;
    PackedCharPtr LocalLanguage{};
    std::int32_t  CountryCode = 0;
    PackedCharPtr Country{};
    PackedCharPtr Currency{};
    PackedCharPtr DateFormat{};
    PackedCharPtr TimeFormat{};
    PackedCharPtr TimeZone{};
};

// Type 4: 文件版本信息 (FileVersionInfo)
struct FileVersionInfo {
    PackedCharPtr FileVersion{};
    PackedCharPtr FileDescription{};
    PackedCharPtr InternalName{};
    PackedCharPtr CompanyName{};
    PackedCharPtr LegalCopyright{};
    PackedCharPtr LegalTrademarks{};
    PackedCharPtr OriginalFilename{};
    PackedCharPtr ProductName{};
    PackedCharPtr ProductVersion{};
    PackedCharPtr Language{};
    PackedCharPtr Comments{};
};

// Type 5: BIOS信息 (BIOSInfo)
struct BIOSInfo {
    PackedCharPtr Name{};
    PackedCharPtr Vendor{};
    PackedCharPtr CopyRight{};
    PackedCharPtr ReleaseDate{};
    PackedCharPtr SerialNumber{};
    PackedCharPtr OEMInfo{};
};

// Type 6: 硬盘信息 (HDInfo)
struct HDInfo {
    PackedCharPtr ModuleName{};
    PackedCharPtr Version{};
    PackedCharPtr SerialNumber{};
    std::int32_t  Capacity = 0;
    std::int32_t  BufferSize = 0;
    std::int32_t  NumSectorPerTrack = 0;
    std::int32_t  NumHeaders = 0;
    std::int32_t  NumClys = 0;
};

// Type 7: 网卡信息 (AdapterInfo)
struct AdapterInfo {
    PackedCharPtr AdapterName{};
    std::int32_t  Index = 0;
    PackedCharPtr MacAddress{};
    PackedCharPtr IPAddress{};
    PackedCharPtr MaskAddress{};
    PackedCharPtr Gateway{};
    PackedCharPtr WinsServerAddress{};
    PackedCharPtr DHCPServerAddress{};
};

// Type 8: 进程信息 (ProcessInfo)
struct ProcessInfo {
    std::int32_t  ProcessID = 0;
    PackedCharPtr ExeName{};
    std::int32_t  th32ModuleID = 0;
    std::int32_t  th32ParentProcessID = 0;
    std::int32_t  pcPriClassBase = 0;
    std::int32_t  cntThreads = 0;
};

// Type 9: 显示模式信息 (DisplayInfo)
struct DisplayInfo {
    std::int32_t Width = 0;
    std::int32_t Height = 0;
    std::int32_t Bit = 0;
    std::int32_t Frequency = 0;
};

// Type 10: 打印信息 (PrintInfo)
struct PrintInfo {
    PackedCharPtr DeviceName{};
    std::int32_t  Orientation = 0;
    std::int32_t  PaperSize = 0;
    std::int32_t  PaperWidth = 0;
    std::int32_t  PaperLength = 0;
    std::int32_t  Copies = 0;
};

#pragma pack(pop)

static_assert(std::is_standard_layout_v<Rect> && std::is_trivially_copyable_v<Rect>);
static_assert(std::is_standard_layout_v<CPUInfo> && std::is_trivially_copyable_v<CPUInfo>);
static_assert(std::is_standard_layout_v<SystemInfo> && std::is_trivially_copyable_v<SystemInfo>);
static_assert(std::is_standard_layout_v<FileVersionInfo> && std::is_trivially_copyable_v<FileVersionInfo>);
static_assert(std::is_standard_layout_v<BIOSInfo> && std::is_trivially_copyable_v<BIOSInfo>);
static_assert(std::is_standard_layout_v<HDInfo> && std::is_trivially_copyable_v<HDInfo>);
static_assert(std::is_standard_layout_v<AdapterInfo> && std::is_trivially_copyable_v<AdapterInfo>);
static_assert(std::is_standard_layout_v<ProcessInfo> && std::is_trivially_copyable_v<ProcessInfo>);
static_assert(std::is_standard_layout_v<DisplayInfo> && std::is_trivially_copyable_v<DisplayInfo>);
static_assert(std::is_standard_layout_v<PrintInfo> && std::is_trivially_copyable_v<PrintInfo>);

static_assert(sizeof(Rect) == 16);
static_assert(offsetof(Rect, Bottom) == 12);
static_assert(sizeof(DisplayInfo) == 16);
static_assert(offsetof(DisplayInfo, Frequency) == 12);

#if INTPTR_MAX == INT32_MAX
static_assert(sizeof(CPUInfo) == 32);
static_assert(offsetof(CPUInfo, Bit) == 28);
static_assert(sizeof(SystemInfo) == 60);
static_assert(offsetof(SystemInfo, TimeZone) == 56);
static_assert(sizeof(FileVersionInfo) == 44);
static_assert(offsetof(FileVersionInfo, Comments) == 40);
static_assert(sizeof(BIOSInfo) == 24);
static_assert(offsetof(BIOSInfo, OEMInfo) == 20);
static_assert(sizeof(HDInfo) == 32);
static_assert(offsetof(HDInfo, NumClys) == 28);
static_assert(sizeof(AdapterInfo) == 32);
static_assert(offsetof(AdapterInfo, DHCPServerAddress) == 28);
static_assert(sizeof(ProcessInfo) == 24);
static_assert(offsetof(ProcessInfo, cntThreads) == 20);
static_assert(sizeof(PrintInfo) == 24);
static_assert(offsetof(PrintInfo, Copies) == 20);
#elif INTPTR_MAX == INT64_MAX
static_assert(sizeof(CPUInfo) == 48);
static_assert(offsetof(CPUInfo, Bit) == 44);
static_assert(sizeof(SystemInfo) == 108);
static_assert(offsetof(SystemInfo, TimeZone) == 100);
static_assert(sizeof(FileVersionInfo) == 88);
static_assert(offsetof(FileVersionInfo, Comments) == 80);
static_assert(sizeof(BIOSInfo) == 48);
static_assert(offsetof(BIOSInfo, OEMInfo) == 40);
static_assert(sizeof(HDInfo) == 44);
static_assert(offsetof(HDInfo, NumClys) == 40);
static_assert(sizeof(AdapterInfo) == 60);
static_assert(offsetof(AdapterInfo, DHCPServerAddress) == 52);
static_assert(sizeof(ProcessInfo) == 28);
static_assert(offsetof(ProcessInfo, cntThreads) == 24);
static_assert(sizeof(PrintInfo) == 28);
static_assert(offsetof(PrintInfo, Copies) == 24);
#endif

} // namespace eapi

namespace edk {

inline void set_text_field(eapi::PackedCharPtr& field, std::string_view text) noexcept {
    if (char* old = field.get()) {
        host::free(old);
        field.set(nullptr);
    }
    field.set(host::clone_text(text));
}

inline void free_text_field(eapi::PackedCharPtr& field) noexcept {
    if (char* old = field.get()) {
        host::free(old);
        field.set(nullptr);
    }
}

} // namespace edk
