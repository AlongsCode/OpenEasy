#include "../library.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#if defined(__linux__)
#include <fstream>
#endif

// 命令 15「取BIOS信息」

namespace {

struct BiosData {
    std::string name;
    std::string vendor;
    std::string copyRight;
    std::string releaseDate;
    std::string serialNumber;
    std::string oemInfo;
};

[[maybe_unused]] [[nodiscard]] std::string sanitize_trim(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (unsigned char ch : sv) {
        if (ch == '\0') {
            break;
        }
        if (ch >= 0x20u && ch != 0x7Fu) {
            out.push_back(static_cast<char>(ch));
        } else if (ch == '\t' || ch == '\r' || ch == '\n') {
            out.push_back(' ');
        }
    }
    const auto first = out.find_first_not_of(' ');
    if (first == std::string::npos) {
        return {};
    }
    const auto last = out.find_last_not_of(' ');
    return out.substr(first, last - first + 1);
}

[[maybe_unused]] [[nodiscard]] bool is_placeholder_dmi(std::string_view s) noexcept {
    return s.empty() || s == "None" || s == "Default string" ||
           s == "To be filled by O.E.M." || s == "Not Specified" ||
           s == "System Serial Number" || s == "O.E.M.";
}

#if defined(_WIN32)

[[nodiscard]] std::string get_smbios_string(
    const std::vector<std::uint8_t>& buf,
    std::size_t structStart,
    std::size_t structLen,
    std::size_t tableEnd,
    std::uint8_t index) {
    if (index == 0) {
        return {};
    }
    std::size_t pos = structStart + structLen;
    std::uint8_t cur = 1;
    while (pos < tableEnd && buf[pos] != 0) {
        const std::size_t strStart = pos;
        while (pos < tableEnd && buf[pos] != 0) {
            ++pos;
        }
        if (cur == index) {
            return sanitize_trim(
                std::string_view(reinterpret_cast<const char*>(buf.data() + strStart), pos - strStart));
        }
        ++cur;
        if (pos < tableEnd) {
            ++pos; // skip single NUL between strings
        }
    }
    return {};
}

[[nodiscard]] std::string read_reg_sz(HKEY root, const wchar_t* subKey, const wchar_t* valueName) {
    HKEY hKey = nullptr;
    if (::RegOpenKeyExW(root, subKey, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &hKey) != ERROR_SUCCESS) {
        if (::RegOpenKeyExW(root, subKey, 0, KEY_QUERY_VALUE, &hKey) != ERROR_SUCCESS) {
            return {};
        }
    }

    DWORD type = 0;
    DWORD bytes = 0;
    std::string out;
    if (::RegQueryValueExW(hKey, valueName, nullptr, &type, nullptr, &bytes) == ERROR_SUCCESS &&
        bytes >= sizeof(wchar_t) &&
        (type == REG_SZ || type == REG_EXPAND_SZ || type == REG_MULTI_SZ)) {
        std::wstring buf(bytes / sizeof(wchar_t) + 2, L'\0');
        DWORD actual = static_cast<DWORD>(buf.size() * sizeof(wchar_t));
        if (::RegQueryValueExW(
                hKey, valueName, nullptr, &type,
                reinterpret_cast<LPBYTE>(buf.data()), &actual) == ERROR_SUCCESS) {
            const std::size_t chars = actual / sizeof(wchar_t);
            if (type == REG_MULTI_SZ) {
                std::string joined;
                std::size_t i = 0;
                while (i < chars && buf[i] != L'\0') {
                    std::size_t j = i;
                    while (j < chars && buf[j] != L'\0') {
                        ++j;
                    }
                    std::string part = sanitize_trim(edk::os::from_wide(std::wstring_view(buf.data() + i, j - i)));
                    if (!part.empty()) {
                        if (!joined.empty()) {
                            joined += " ";
                        }
                        joined += part;
                    }
                    i = j + 1;
                }
                out = std::move(joined);
            } else {
                std::wstring_view wsv(buf.data(), chars);
                while (!wsv.empty() && wsv.back() == L'\0') {
                    wsv.remove_suffix(1);
                }
                out = sanitize_trim(edk::os::from_wide(wsv));
            }
        }
    }
    ::RegCloseKey(hKey);
    return out;
}

void fetch_bios_info(BiosData& out) {
    // 1. Parse SMBIOS via GetSystemFirmwareTable('RSMB', 0, ...)
    constexpr DWORD kRsmb = 0x52534D42u; // 'RSMB'
    const UINT needed = ::GetSystemFirmwareTable(kRsmb, 0, nullptr, 0);
    std::string sysMfr;
    std::string sysProd;
    std::string boardSerial;

    if (needed > 8) {
        std::vector<std::uint8_t> buf(needed, 0);
        const UINT got = ::GetSystemFirmwareTable(kRsmb, 0, buf.data(), needed);
        if (got > 8) {
            std::uint32_t tableLen = 0;
            std::memcpy(&tableLen, buf.data() + 4, sizeof(tableLen));
            const std::size_t tableEnd = (std::min)(
                static_cast<std::size_t>(got),
                static_cast<std::size_t>(8) + static_cast<std::size_t>(tableLen));

            std::size_t off = 8;
            while (off + 4 <= tableEnd) {
                const std::uint8_t type = buf[off];
                const std::uint8_t len = buf[off + 1];
                if (len < 4 || off + len > tableEnd) {
                    break;
                }

                if (type == 0) { // BIOS Information
                    if (len > 0x04 && out.vendor.empty()) {
                        out.vendor = get_smbios_string(buf, off, len, tableEnd, buf[off + 0x04]);
                    }
                    if (len > 0x05 && out.name.empty()) {
                        out.name = get_smbios_string(buf, off, len, tableEnd, buf[off + 0x05]);
                    }
                    if (len > 0x08 && out.releaseDate.empty()) {
                        out.releaseDate = get_smbios_string(buf, off, len, tableEnd, buf[off + 0x08]);
                    }
                } else if (type == 1) { // System Information
                    if (len > 0x04 && sysMfr.empty()) {
                        sysMfr = get_smbios_string(buf, off, len, tableEnd, buf[off + 0x04]);
                    }
                    if (len > 0x05 && sysProd.empty()) {
                        sysProd = get_smbios_string(buf, off, len, tableEnd, buf[off + 0x05]);
                    }
                    if (len > 0x07 && is_placeholder_dmi(out.serialNumber)) {
                        std::string ser = get_smbios_string(buf, off, len, tableEnd, buf[off + 0x07]);
                        if (!ser.empty()) {
                            out.serialNumber = std::move(ser);
                        }
                    }
                } else if (type == 2) { // Baseboard Information
                    if (len > 0x07 && boardSerial.empty()) {
                        boardSerial = get_smbios_string(buf, off, len, tableEnd, buf[off + 0x07]);
                    }
                } else if (type == 11) { // OEM Strings
                    if (len > 0x04 && out.oemInfo.empty()) {
                        const std::uint8_t count = buf[off + 0x04];
                        for (std::uint16_t idx = 1; idx <= count; ++idx) {
                            std::string s = get_smbios_string(
                                buf, off, len, tableEnd, static_cast<std::uint8_t>(idx));
                            if (!is_placeholder_dmi(s)) {
                                out.oemInfo = std::move(s);
                                break;
                            }
                        }
                    }
                } else if (type == 127) { // End-of-Table
                    break;
                }

                // Advance past formatted area + NUL-terminated string-set ending with \0\0
                std::size_t next = off + len;
                while (next + 1 < tableEnd && !(buf[next] == 0 && buf[next + 1] == 0)) {
                    ++next;
                }
                if (next + 1 >= tableEnd) {
                    break;
                }
                off = next + 2;
            }
        }
    }

    if (is_placeholder_dmi(out.serialNumber) && !is_placeholder_dmi(boardSerial)) {
        out.serialNumber = boardSerial;
    }

    // 2. Registry fallback / enrichment (HKLM\HARDWARE\DESCRIPTION\System\BIOS)
    constexpr const wchar_t* kBiosReg = L"HARDWARE\\DESCRIPTION\\System\\BIOS";
    constexpr const wchar_t* kSysReg = L"HARDWARE\\DESCRIPTION\\System";

    if (out.vendor.empty()) {
        out.vendor = read_reg_sz(HKEY_LOCAL_MACHINE, kBiosReg, L"BIOSVendor");
    }
    if (out.name.empty()) {
        out.name = read_reg_sz(HKEY_LOCAL_MACHINE, kBiosReg, L"BIOSVersion");
    }
    if (out.releaseDate.empty()) {
        out.releaseDate = read_reg_sz(HKEY_LOCAL_MACHINE, kBiosReg, L"BIOSReleaseDate");
    }

    const std::string sysBiosVer = read_reg_sz(HKEY_LOCAL_MACHINE, kSysReg, L"SystemBiosVersion");
    if (!sysBiosVer.empty()) {
        out.copyRight = sysBiosVer;
        if (out.name.empty()) {
            out.name = sysBiosVer;
        }
    } else if (!out.name.empty()) {
        out.copyRight = out.name;
    }

    if (out.oemInfo.empty()) {
        if (sysMfr.empty()) {
            sysMfr = read_reg_sz(HKEY_LOCAL_MACHINE, kBiosReg, L"SystemManufacturer");
        }
        if (sysProd.empty()) {
            sysProd = read_reg_sz(HKEY_LOCAL_MACHINE, kBiosReg, L"SystemProductName");
        }
        if (!is_placeholder_dmi(sysMfr) && !is_placeholder_dmi(sysProd)) {
            out.oemInfo = sysMfr + " " + sysProd;
        } else if (!is_placeholder_dmi(sysProd)) {
            out.oemInfo = sysProd;
        } else if (!is_placeholder_dmi(sysMfr)) {
            out.oemInfo = sysMfr;
        }
    }
}

#elif defined(__linux__)

[[nodiscard]] std::string read_dmi_file(const char* path) {
    std::ifstream ifs(path);
    if (!ifs) {
        return {};
    }
    std::string line;
    std::getline(ifs, line);
    return sanitize_trim(line);
}

void fetch_bios_info(BiosData& out) {
    out.vendor = read_dmi_file("/sys/class/dmi/id/bios_vendor");
    out.name = read_dmi_file("/sys/class/dmi/id/bios_version");
    out.releaseDate = read_dmi_file("/sys/class/dmi/id/bios_date");

    out.serialNumber = read_dmi_file("/sys/class/dmi/id/product_serial");
    if (is_placeholder_dmi(out.serialNumber)) {
        std::string boardSer = read_dmi_file("/sys/class/dmi/id/board_serial");
        if (!is_placeholder_dmi(boardSer)) {
            out.serialNumber = std::move(boardSer);
        }
    }
    if (is_placeholder_dmi(out.serialNumber)) {
        std::string chassisSer = read_dmi_file("/sys/class/dmi/id/chassis_serial");
        if (!is_placeholder_dmi(chassisSer)) {
            out.serialNumber = std::move(chassisSer);
        }
    }

    const std::string sysVendor = read_dmi_file("/sys/class/dmi/id/sys_vendor");
    const std::string prodName = read_dmi_file("/sys/class/dmi/id/product_name");
    if (!is_placeholder_dmi(sysVendor) && !is_placeholder_dmi(prodName)) {
        out.oemInfo = sysVendor + " " + prodName;
    } else if (!is_placeholder_dmi(prodName)) {
        out.oemInfo = prodName;
    } else if (!is_placeholder_dmi(sysVendor)) {
        out.oemInfo = sysVendor;
    }

    const std::string biosRelease = read_dmi_file("/sys/class/dmi/id/bios_release");
    if (!out.vendor.empty() && !out.name.empty()) {
        out.copyRight = out.vendor + " " + out.name;
    } else if (!biosRelease.empty()) {
        out.copyRight = biosRelease;
    } else {
        out.copyRight = out.name;
    }

    // Fallback for ARM/device-tree systems without DMI
    if (out.name.empty() && out.vendor.empty()) {
        const std::string dtModel = read_dmi_file("/proc/device-tree/model");
        if (!dtModel.empty()) {
            out.name = dtModel;
            out.oemInfo = dtModel;
        }
        if (out.serialNumber.empty()) {
            out.serialNumber = read_dmi_file("/proc/device-tree/serial-number");
        }
    }
}

#else

void fetch_bios_info(BiosData&) {}

#endif

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    if (result) {
        *result = {};
    }
    auto* out = edk::get_compound_param<eapi::BIOSInfo>(args, argc, 0);
    if (!out) {
        return;
    }

    BiosData data{};
    fetch_bios_info(data);

    edk::set_text_field(out->Name, data.name);
    edk::set_text_field(out->Vendor, data.vendor);
    edk::set_text_field(out->CopyRight, data.copyRight);
    edk::set_text_field(out->ReleaseDate, data.releaseDate);
    edk::set_text_field(out->SerialNumber, data.serialNumber);
    edk::set_text_field(out->OEMInfo, data.oemInfo);
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "BIOS信息",
        .m_szExplain = "待取得的BIOS信息。",
        .m_dtType = abi::local_type(5),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取BIOS信息",
    .m_szEgName = "GetBiosInfo",
    .m_szExplain = "取BIOS信息。",
    .m_shtCategory = 1,
    .m_wState = edk::cmd_state_cross(),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eAPI, 15, eapi_fnGetBiosInfo,
    implement, command)
