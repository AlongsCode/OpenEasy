#include "../library.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#include <winioctl.h>
#elif defined(__linux__)
#include <dirent.h>
#include <fcntl.h>
#include <fstream>
#include <linux/hdreg.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

// 命令 3「取硬盘信息」

namespace {

struct HdData {
    std::string  moduleName;
    std::string  version;
    std::string  serialNumber;
    std::int32_t capacity = 0;
    std::int32_t bufferSize = 0;
    std::int32_t numSectorPerTrack = 0;
    std::int32_t numHeaders = 0;
    std::int32_t numClys = 0;
};

[[maybe_unused]] [[nodiscard]] std::int32_t clamp_i32(std::uint64_t v) noexcept {
    constexpr auto kMax = static_cast<std::uint64_t>((std::numeric_limits<std::int32_t>::max)());
    return static_cast<std::int32_t>(v > kMax ? kMax : v);
}

[[maybe_unused]] [[nodiscard]] std::string sanitize_trim_ascii(std::string_view sv) {
    std::string s;
    s.reserve(sv.size());
    for (unsigned char ch : sv) {
        if (ch == '\0') {
            break;
        }
        if (ch >= 0x20u && ch <= 0x7Eu) {
            s.push_back(static_cast<char>(ch));
        } else if (ch == '\t' || ch == '\r' || ch == '\n') {
            s.push_back(' ');
        }
    }
    const auto first = s.find_first_not_of(' ');
    if (first == std::string::npos) {
        return {};
    }
    const auto last = s.find_last_not_of(' ');
    return s.substr(first, last - first + 1);
}

#if defined(_WIN32)

[[nodiscard]] std::string decode_ata_string(const std::uint8_t* data, std::size_t len) {
    std::string swapped;
    swapped.reserve(len);
    for (std::size_t i = 0; i + 1 < len; i += 2) {
        swapped.push_back(static_cast<char>(data[i + 1]));
        swapped.push_back(static_cast<char>(data[i]));
    }
    return sanitize_trim_ascii(swapped);
}

[[nodiscard]] std::uint16_t read_u16_le(const std::uint8_t* p) noexcept {
    std::uint16_t v = 0;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

[[nodiscard]] std::uint32_t read_u32_le(const std::uint8_t* p) noexcept {
    std::uint32_t v = 0;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

[[nodiscard]] std::uint64_t read_u64_le(const std::uint8_t* p) noexcept {
    std::uint64_t v = 0;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

[[nodiscard]] std::string extract_descriptor_str(
    const std::vector<std::uint8_t>& buf, DWORD offset) {
    if (offset == 0 || offset == static_cast<DWORD>(-1) ||
        static_cast<std::size_t>(offset) >= buf.size()) {
        return {};
    }
    const std::size_t start = static_cast<std::size_t>(offset);
    std::size_t end = start;
    while (end < buf.size() && buf[end] != 0) {
        ++end;
    }
    return sanitize_trim_ascii(
        std::string_view(reinterpret_cast<const char*>(buf.data() + start), end - start));
}

bool query_smart_identify(HANDLE hDrive, std::int32_t hdIndex, HdData& out) {
    GETVERSIONINPARAMS versionParams{};
    DWORD bytesReturned = 0;
    if (!::DeviceIoControl(
            hDrive, SMART_GET_VERSION, nullptr, 0,
            &versionParams, sizeof(versionParams), &bytesReturned, nullptr)) {
        return false;
    }
    if (versionParams.bIDEDeviceMap == 0) {
        return false;
    }

    SENDCMDINPARAMS inParams{};
    inParams.cBufferSize = IDENTIFY_BUFFER_SIZE;
    inParams.irDriveRegs.bFeaturesReg = 0;
    inParams.irDriveRegs.bSectorCountReg = 1;
    inParams.irDriveRegs.bSectorNumberReg = 1;
    inParams.irDriveRegs.bCylLowReg = 0;
    inParams.irDriveRegs.bCylHighReg = 0;
    inParams.irDriveRegs.bDriveHeadReg = static_cast<BYTE>(0xA0u | ((static_cast<unsigned>(hdIndex) & 1u) << 4));
    inParams.irDriveRegs.bCommandReg = ID_CMD;
    inParams.bDriveNumber = static_cast<BYTE>(hdIndex & 0xFF);

    std::vector<std::uint8_t> outBuf(sizeof(SENDCMDOUTPARAMS) - 1 + IDENTIFY_BUFFER_SIZE, 0);
    if (!::DeviceIoControl(
            hDrive, SMART_RCV_DRIVE_DATA,
            &inParams, static_cast<DWORD>(sizeof(SENDCMDINPARAMS) - 1),
            outBuf.data(), static_cast<DWORD>(outBuf.size()),
            &bytesReturned, nullptr)) {
        return false;
    }
    if (bytesReturned < offsetof(SENDCMDOUTPARAMS, bBuffer) + IDENTIFY_BUFFER_SIZE) {
        return false;
    }

    const auto* scOut = reinterpret_cast<const SENDCMDOUTPARAMS*>(outBuf.data());
    const std::uint8_t* idSector = scOut->bBuffer;

    out.moduleName = decode_ata_string(idSector + 54, 40);
    out.version = decode_ata_string(idSector + 46, 8);
    out.serialNumber = decode_ata_string(idSector + 20, 20);

    const std::uint16_t rawCyls = read_u16_le(idSector + 2);
    const std::uint16_t heads = read_u16_le(idSector + 6);
    const std::uint16_t spt = read_u16_le(idSector + 12);
    const std::uint16_t bufSectors = read_u16_le(idSector + 42);
    const std::uint16_t cmdSet2 = read_u16_le(idSector + 166); // word 83
    std::uint64_t totalSectors = read_u32_le(idSector + 120);  // words 60-61
    if ((cmdSet2 & (1u << 10)) != 0) {
        const std::uint64_t lba48 = read_u64_le(idSector + 200); // words 100-103
        if (lba48 > totalSectors) {
            totalSectors = lba48;
        }
    }

    out.capacity = clamp_i32((totalSectors * 512ULL) / (1024ULL * 1024ULL));
    out.bufferSize = clamp_i32((static_cast<std::uint64_t>(bufSectors) * 512ULL) / (1024ULL * 1024ULL));
    out.numHeaders = static_cast<std::int32_t>(heads);
    out.numSectorPerTrack = static_cast<std::int32_t>(spt);
    if (heads > 0 && spt > 0 && totalSectors > 0) {
        const std::uint64_t denom = static_cast<std::uint64_t>(heads) * static_cast<std::uint64_t>(spt);
        out.numClys = clamp_i32(totalSectors / denom);
    } else {
        out.numClys = static_cast<std::int32_t>(rawCyls);
    }
    return true;
}

bool query_storage_property(HANDLE hDrive, HdData& out) {
    STORAGE_PROPERTY_QUERY query{};
    query.PropertyId = StorageDeviceProperty;
    query.QueryType = PropertyStandardQuery;

    STORAGE_DESCRIPTOR_HEADER header{};
    DWORD bytesReturned = 0;
    if (!::DeviceIoControl(
            hDrive, IOCTL_STORAGE_QUERY_PROPERTY,
            &query, sizeof(query),
            &header, sizeof(header),
            &bytesReturned, nullptr)) {
        return false;
    }
    if (header.Size < sizeof(STORAGE_DEVICE_DESCRIPTOR) || header.Size > 1024u * 1024u) {
        return false;
    }

    std::vector<std::uint8_t> buf(header.Size, 0);
    if (!::DeviceIoControl(
            hDrive, IOCTL_STORAGE_QUERY_PROPERTY,
            &query, sizeof(query),
            buf.data(), static_cast<DWORD>(buf.size()),
            &bytesReturned, nullptr)) {
        return false;
    }
    if (bytesReturned < sizeof(STORAGE_DEVICE_DESCRIPTOR)) {
        return false;
    }
    if (bytesReturned < buf.size()) {
        buf.resize(bytesReturned);
    }

    const auto* desc = reinterpret_cast<const STORAGE_DEVICE_DESCRIPTOR*>(buf.data());
    if (out.moduleName.empty()) {
        std::string product = extract_descriptor_str(buf, desc->ProductIdOffset);
        std::string vendor = extract_descriptor_str(buf, desc->VendorIdOffset);
        if (!product.empty()) {
            out.moduleName = std::move(product);
        } else if (!vendor.empty()) {
            out.moduleName = std::move(vendor);
        }
    }
    if (out.version.empty()) {
        out.version = extract_descriptor_str(buf, desc->ProductRevisionOffset);
    }
    if (out.serialNumber.empty()) {
        out.serialNumber = extract_descriptor_str(buf, desc->SerialNumberOffset);
    }
    return true;
}

bool query_drive_geometry(HANDLE hDrive, HdData& out) {
    alignas(DISK_GEOMETRY_EX) std::uint8_t geoBuf[256]{};
    DWORD bytesReturned = 0;
    if (!::DeviceIoControl(
            hDrive, IOCTL_DISK_GET_DRIVE_GEOMETRY_EX,
            nullptr, 0,
            geoBuf, static_cast<DWORD>(sizeof(geoBuf)),
            &bytesReturned, nullptr)) {
        return false;
    }
    if (bytesReturned < offsetof(DISK_GEOMETRY_EX, Data)) {
        return false;
    }

    const auto* geo = reinterpret_cast<const DISK_GEOMETRY_EX*>(geoBuf);
    if (geo->DiskSize.QuadPart > 0) {
        const auto capMb = clamp_i32(
            static_cast<std::uint64_t>(geo->DiskSize.QuadPart) / (1024ULL * 1024ULL));
        if (out.capacity == 0 || capMb > out.capacity) {
            out.capacity = capMb;
        }
    }
    if (out.numSectorPerTrack == 0) {
        out.numSectorPerTrack = clamp_i32(geo->Geometry.SectorsPerTrack);
    }
    if (out.numHeaders == 0) {
        out.numHeaders = clamp_i32(geo->Geometry.TracksPerCylinder);
    }
    if (out.numClys == 0 && geo->Geometry.Cylinders.QuadPart > 0) {
        out.numClys = clamp_i32(static_cast<std::uint64_t>(geo->Geometry.Cylinders.QuadPart));
    }
    return true;
}

bool fetch_hd_info(std::int32_t hdIndex, HdData& out) {
    if (hdIndex < 0) {
        return false;
    }
    const std::wstring drivePath = L"\\\\.\\PhysicalDrive" + std::to_wstring(hdIndex);

    bool ok = false;
    HANDLE hDrive = ::CreateFileW(
        drivePath.c_str(),
        GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr,
        OPEN_EXISTING,
        0,
        nullptr);
    if (hDrive != INVALID_HANDLE_VALUE) {
        if (query_smart_identify(hDrive, hdIndex, out)) {
            ok = true;
        }
        if (query_storage_property(hDrive, out)) {
            ok = true;
        }
        if (query_drive_geometry(hDrive, out)) {
            ok = true;
        }
        ::CloseHandle(hDrive);
        return ok;
    }

    // Fallback without administrator privileges (metadata-only access)
    hDrive = ::CreateFileW(
        drivePath.c_str(),
        0,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr,
        OPEN_EXISTING,
        0,
        nullptr);
    if (hDrive == INVALID_HANDLE_VALUE) {
        return false;
    }

    if (query_storage_property(hDrive, out)) {
        ok = true;
    }
    if (query_drive_geometry(hDrive, out)) {
        ok = true;
    }
    ::CloseHandle(hDrive);
    return ok;
}

#elif defined(__linux__)

[[nodiscard]] std::string read_sysfs_file(const std::string& path) {
    std::ifstream ifs(path);
    if (!ifs) {
        return {};
    }
    std::string line;
    std::getline(ifs, line);
    return sanitize_trim_ascii(line);
}

[[nodiscard]] bool is_physical_disk_name(std::string_view name) noexcept {
    if (name.starts_with("sd") || name.starts_with("vd") ||
        name.starts_with("hd") || name.starts_with("xvd")) {
        return name.size() >= 3;
    }
    if (name.starts_with("nvme")) {
        return name.find('n', 4) != std::string_view::npos &&
               name.find('c', 4) == std::string_view::npos;
    }
    if (name.starts_with("mmcblk")) {
        return name.find("boot") == std::string_view::npos &&
               name.find("rpmb") == std::string_view::npos;
    }
    return false;
}

bool fetch_hd_info(std::int32_t hdIndex, HdData& out) {
    if (hdIndex < 0) {
        return false;
    }

    std::vector<std::string> disks;
    DIR* dir = ::opendir("/sys/block");
    if (!dir) {
        return false;
    }
    while (const dirent* ent = ::readdir(dir)) {
        const std::string_view name(ent->d_name);
        if (name == "." || name == "..") {
            continue;
        }
        if (is_physical_disk_name(name)) {
            disks.emplace_back(name);
        }
    }
    ::closedir(dir);

    std::sort(disks.begin(), disks.end());
    if (static_cast<std::size_t>(hdIndex) >= disks.size()) {
        return false;
    }

    const std::string& dev = disks[static_cast<std::size_t>(hdIndex)];
    const std::string sysBase = "/sys/block/" + dev;

    out.moduleName = read_sysfs_file(sysBase + "/device/model");
    out.version = read_sysfs_file(sysBase + "/device/firmware_rev");
    if (out.version.empty()) {
        out.version = read_sysfs_file(sysBase + "/device/rev");
    }
    out.serialNumber = read_sysfs_file(sysBase + "/device/serial");
    if (out.serialNumber.empty()) {
        out.serialNumber = read_sysfs_file(sysBase + "/device/wwid");
    }

    const std::string sizeStr = read_sysfs_file(sysBase + "/size");
    if (!sizeStr.empty()) {
        try {
            const std::uint64_t sectors = std::stoull(sizeStr);
            out.capacity = clamp_i32((sectors * 512ULL) / (1024ULL * 1024ULL));
        } catch (...) {
        }
    }

    const std::string devPath = "/dev/" + dev;
    const int fd = ::open(devPath.c_str(), O_RDONLY | O_NONBLOCK);
    if (fd >= 0) {
        hd_driveid hdid{};
        if (::ioctl(fd, HDIO_GET_IDENTITY, &hdid) == 0) {
            if (out.moduleName.empty()) {
                out.moduleName = sanitize_trim_ascii(
                    std::string_view(reinterpret_cast<const char*>(hdid.model), sizeof(hdid.model)));
            }
            if (out.version.empty()) {
                out.version = sanitize_trim_ascii(
                    std::string_view(reinterpret_cast<const char*>(hdid.fw_rev), sizeof(hdid.fw_rev)));
            }
            if (out.serialNumber.empty()) {
                out.serialNumber = sanitize_trim_ascii(
                    std::string_view(reinterpret_cast<const char*>(hdid.serial_no), sizeof(hdid.serial_no)));
            }
            if (hdid.buf_size > 0) {
                out.bufferSize = clamp_i32(
                    (static_cast<std::uint64_t>(hdid.buf_size) * 512ULL) / (1024ULL * 1024ULL));
            }
            if (hdid.sectors > 0) {
                out.numSectorPerTrack = static_cast<std::int32_t>(hdid.sectors);
            }
            if (hdid.heads > 0) {
                out.numHeaders = static_cast<std::int32_t>(hdid.heads);
            }
            if (hdid.cyls > 0) {
                out.numClys = static_cast<std::int32_t>(hdid.cyls);
            }
        }

        hd_geometry geo{};
        if (::ioctl(fd, HDIO_GETGEO, &geo) == 0) {
            if (out.numHeaders == 0) {
                out.numHeaders = static_cast<std::int32_t>(geo.heads);
            }
            if (out.numSectorPerTrack == 0) {
                out.numSectorPerTrack = static_cast<std::int32_t>(geo.sectors);
            }
            if (out.numClys == 0) {
                out.numClys = static_cast<std::int32_t>(geo.cylinders);
            }
        }
        ::close(fd);
    }

    return true;
}

#else

bool fetch_hd_info(std::int32_t, HdData&) {
    return false;
}

#endif

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    if (result) {
        result->m_bool = 0;
    }
    auto* out = edk::get_compound_param<eapi::HDInfo>(args, argc, 0);
    if (!out) {
        return;
    }

    std::int32_t hdIndex = 0;
    if (args && argc >= 2 && args[1].m_dtDataType != abi::sdt_null) {
        hdIndex = args[1].m_int;
    }

    HdData data{};
    const bool ok = fetch_hd_info(hdIndex, data);

    edk::set_text_field(out->ModuleName, data.moduleName);
    edk::set_text_field(out->Version, data.version);
    edk::set_text_field(out->SerialNumber, data.serialNumber);
    out->Capacity = data.capacity;
    out->BufferSize = data.bufferSize;
    out->NumSectorPerTrack = data.numSectorPerTrack;
    out->NumHeaders = data.numHeaders;
    out->NumClys = data.numClys;

    if (result) {
        result->m_bool = ok ? 1 : 0;
    }
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "硬盘信息",
        .m_szExplain = "待取得的硬盘信息。",
        .m_dtType = abi::local_type(6),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "硬盘序号",
        .m_szExplain = "待取得的硬盘信息的硬盘序号。可以为以下常量之一：0、#接口常量.磁盘0；1、#接口常量.磁盘1；2、#接口常量.磁盘2；3、#接口常量.磁盘3。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取硬盘信息",
    .m_szEgName = "GetHDInfo",
    .m_szExplain = "取硬件出厂信息。Win95/98/Me中可能无效。特殊情况下也许只能获取部分硬盘信息，其它未被成功获取的部分，将被设置为空文本或0。",
    .m_shtCategory = 1,
    .m_wState = edk::cmd_state_cross(),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eAPI, 3, eapi_fnGetHDInfo,
    implement, command)
