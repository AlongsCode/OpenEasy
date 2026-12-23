#include "../library.hpp"

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#elif defined(__linux__)
#include <arpa/inet.h>
#include <fstream>
#include <ifaddrs.h>
#include <linux/if_packet.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sstream>
#include <sys/socket.h>
#include <unordered_map>
#endif

// 命令 42「取网卡信息列表」

namespace {

struct AdapterRecord {
    std::string adapterName;
    std::int32_t index = 0;
    std::string macAddress;
    std::string ipAddress;
    std::string maskAddress;
    std::string gateway;
    std::string winsServerAddress;
    std::string dhcpServerAddress;
};

[[maybe_unused]] std::string_view cstr_bounded(const char* s, std::size_t maxLen) noexcept {
    if (!s) {
        return {};
    }
    const auto* end = static_cast<const char*>(std::memchr(s, '\0', maxLen));
    return std::string_view(s, end ? static_cast<std::size_t>(end - s) : maxLen);
}

[[maybe_unused]] std::string format_mac_bytes(const std::uint8_t* addr, std::size_t len) {
    if (!addr || len == 0) {
        return "00-00-00-00-00-00";
    }
    if (len >= 6) {
        char buf[24] = {};
        std::snprintf(buf, sizeof(buf), "%02X-%02X-%02X-%02X-%02X-%02X",
            static_cast<unsigned>(addr[0]), static_cast<unsigned>(addr[1]),
            static_cast<unsigned>(addr[2]), static_cast<unsigned>(addr[3]),
            static_cast<unsigned>(addr[4]), static_cast<unsigned>(addr[5]));
        return buf;
    }
    std::string out;
    out.reserve(len * 3);
    for (std::size_t i = 0; i < len; ++i) {
        char byteBuf[4] = {};
        std::snprintf(byteBuf, sizeof(byteBuf), "%02X", static_cast<unsigned>(addr[i]));
        if (i > 0) {
            out.push_back('-');
        }
        out.append(byteBuf);
    }
    return out;
}

#if defined(__linux__)

std::string normalize_linux_mac(std::string_view raw) {
    while (!raw.empty() && std::isspace(static_cast<unsigned char>(raw.front()))) {
        raw.remove_prefix(1);
    }
    while (!raw.empty() && std::isspace(static_cast<unsigned char>(raw.back()))) {
        raw.remove_suffix(1);
    }
    if (raw.empty()) {
        return {};
    }
    std::string out;
    out.reserve(raw.size());
    for (char ch : raw) {
        if (ch == ':') {
            out.push_back('-');
        } else {
            out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(ch))));
        }
    }
    return out;
}

std::string read_sysfs_mac(std::string_view ifName) {
    std::string path = "/sys/class/net/";
    path.append(ifName);
    path.append("/address");
    std::ifstream ifs(path);
    if (!ifs) {
        return {};
    }
    std::string line;
    if (!std::getline(ifs, line)) {
        return {};
    }
    return normalize_linux_mac(line);
}

std::unordered_map<std::string, std::string> read_default_gateways() {
    std::unordered_map<std::string, std::string> gateways;
    std::unordered_map<std::string, unsigned long> metrics;
    std::ifstream ifs("/proc/net/route");
    if (!ifs) {
        return gateways;
    }
    std::string line;
    std::getline(ifs, line); // header
    while (std::getline(ifs, line)) {
        std::istringstream iss(line);
        std::string iface;
        std::string destHex;
        std::string gwHex;
        std::string flagsHex;
        std::string refCnt;
        std::string use;
        std::string metricStr;
        std::string maskHex;
        if (!(iss >> iface >> destHex >> gwHex >> flagsHex >> refCnt >> use >> metricStr >> maskHex)) {
            continue;
        }
        const unsigned long dest = std::strtoul(destHex.c_str(), nullptr, 16);
        const unsigned long mask = std::strtoul(maskHex.c_str(), nullptr, 16);
        const unsigned long flags = std::strtoul(flagsHex.c_str(), nullptr, 16);
        const unsigned long metric = std::strtoul(metricStr.c_str(), nullptr, 10);
        // RTF_UP (0x1) | RTF_GATEWAY (0x2)
        if (dest != 0 || mask != 0 || (flags & 0x3UL) != 0x3UL) {
            continue;
        }
        const auto gwVal = static_cast<std::uint32_t>(std::strtoul(gwHex.c_str(), nullptr, 16));
        struct in_addr gwAddr {};
        std::memcpy(&gwAddr.s_addr, &gwVal, sizeof(gwAddr.s_addr));
        char ipBuf[INET_ADDRSTRLEN] = {};
        if (!::inet_ntop(AF_INET, &gwAddr, ipBuf, sizeof(ipBuf))) {
            continue;
        }
        const auto it = metrics.find(iface);
        if (it == metrics.end() || metric < it->second) {
            metrics[iface] = metric;
            gateways[iface] = ipBuf;
        }
    }
    return gateways;
}

#endif

std::vector<AdapterRecord> enumerate_adapters() {
    std::vector<AdapterRecord> records;

#if defined(_WIN32)
    ULONG bufSize = 0;
    ULONG status = ::GetAdaptersInfo(nullptr, &bufSize);
    std::vector<std::uint8_t> buffer;
    for (int attempt = 0; attempt < 3 && status == ERROR_BUFFER_OVERFLOW && bufSize > 0; ++attempt) {
        buffer.resize(bufSize);
        auto* info = reinterpret_cast<IP_ADAPTER_INFO*>(buffer.data());
        status = ::GetAdaptersInfo(info, &bufSize);
    }
    if (status != ERROR_SUCCESS || buffer.empty()) {
        return records;
    }

    std::int32_t idx = 1;
    for (auto* cur = reinterpret_cast<const IP_ADAPTER_INFO*>(buffer.data()); cur != nullptr; cur = cur->Next) {
        AdapterRecord rec;
        const std::string_view desc = cstr_bounded(cur->Description, sizeof(cur->Description));
        const std::string_view rawName = cstr_bounded(cur->AdapterName, sizeof(cur->AdapterName));
        rec.adapterName = std::string(!desc.empty() ? desc : rawName);
        rec.index = idx++;
        rec.macAddress = format_mac_bytes(cur->Address, cur->AddressLength);
        rec.ipAddress = std::string(cstr_bounded(
            cur->IpAddressList.IpAddress.String, sizeof(cur->IpAddressList.IpAddress.String)));
        rec.maskAddress = std::string(cstr_bounded(
            cur->IpAddressList.IpMask.String, sizeof(cur->IpAddressList.IpMask.String)));
        rec.gateway = std::string(cstr_bounded(
            cur->GatewayList.IpAddress.String, sizeof(cur->GatewayList.IpAddress.String)));
        if (cur->HaveWins) {
            rec.winsServerAddress = std::string(cstr_bounded(
                cur->PrimaryWinsServer.IpAddress.String, sizeof(cur->PrimaryWinsServer.IpAddress.String)));
        }
        if (cur->DhcpEnabled) {
            rec.dhcpServerAddress = std::string(cstr_bounded(
                cur->DhcpServer.IpAddress.String, sizeof(cur->DhcpServer.IpAddress.String)));
        }
        records.push_back(std::move(rec));
    }

#elif defined(__linux__)
    struct ifaddrs* ifap = nullptr;
    if (::getifaddrs(&ifap) != 0 || !ifap) {
        return records;
    }

    const auto gateways = read_default_gateways();

    auto collect = [&](bool includeLoopback) {
        std::vector<AdapterRecord> out;
        auto find_or_add = [&](std::string_view name) -> AdapterRecord& {
            for (auto& existing : out) {
                if (existing.adapterName == name) {
                    return existing;
                }
            }
            AdapterRecord rec;
            rec.adapterName = std::string(name);
            rec.index = static_cast<std::int32_t>(out.size() + 1);
            rec.macAddress = read_sysfs_mac(name);
            if (const auto gwIt = gateways.find(rec.adapterName); gwIt != gateways.end()) {
                rec.gateway = gwIt->second;
            }
            out.push_back(std::move(rec));
            return out.back();
        };

        for (const struct ifaddrs* ifa = ifap; ifa != nullptr; ifa = ifa->ifa_next) {
            if (!ifa->ifa_name || ifa->ifa_name[0] == '\0') {
                continue;
            }
            const bool isLoopback = (ifa->ifa_flags & IFF_LOOPBACK) != 0;
            if (!includeLoopback && isLoopback) {
                continue;
            }
            AdapterRecord& rec = find_or_add(ifa->ifa_name);
            if (ifa->ifa_addr) {
                if (ifa->ifa_addr->sa_family == AF_INET) {
                    if (rec.ipAddress.empty()) {
                        const auto* sin = reinterpret_cast<const struct sockaddr_in*>(ifa->ifa_addr);
                        char ipBuf[INET_ADDRSTRLEN] = {};
                        if (::inet_ntop(AF_INET, &sin->sin_addr, ipBuf, sizeof(ipBuf))) {
                            rec.ipAddress = ipBuf;
                        }
                    }
                    if (rec.maskAddress.empty() && ifa->ifa_netmask &&
                        ifa->ifa_netmask->sa_family == AF_INET) {
                        const auto* maskSin = reinterpret_cast<const struct sockaddr_in*>(ifa->ifa_netmask);
                        char maskBuf[INET_ADDRSTRLEN] = {};
                        if (::inet_ntop(AF_INET, &maskSin->sin_addr, maskBuf, sizeof(maskBuf))) {
                            rec.maskAddress = maskBuf;
                        }
                    }
                } else if (ifa->ifa_addr->sa_family == AF_PACKET && rec.macAddress.empty()) {
                    const auto* sll = reinterpret_cast<const struct sockaddr_ll*>(ifa->ifa_addr);
                    if (sll->sll_halen > 0) {
                        rec.macAddress = format_mac_bytes(sll->sll_addr, sll->sll_halen);
                    }
                }
            }
        }

        for (auto& rec : out) {
            if (rec.macAddress.empty()) {
                rec.macAddress = "00-00-00-00-00-00";
            }
        }
        return out;
    };

    records = collect(false);
    if (records.empty()) {
        records = collect(true);
    }

    ::freeifaddrs(ifap);
#endif

    return records;
}

void free_adapter_info_fields(eapi::AdapterInfo& info) noexcept {
    edk::free_text_field(info.AdapterName);
    edk::free_text_field(info.MacAddress);
    edk::free_text_field(info.IPAddress);
    edk::free_text_field(info.MaskAddress);
    edk::free_text_field(info.Gateway);
    edk::free_text_field(info.WinsServerAddress);
    edk::free_text_field(info.DHCPServerAddress);
}

// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, [[maybe_unused]] std::int32_t argc,
    [[maybe_unused]] abi::mdata_inf* args) {
    if (!result) {
        return;
    }

    std::vector<AdapterRecord> records;
    try {
        records = enumerate_adapters();
    } catch (...) {
        records.clear();
    }

    std::vector<eapi::AdapterInfo> items;
    items.reserve(records.size());
    bool allocOk = true;

    for (const auto& rec : records) {
        eapi::AdapterInfo info{};
        info.Index = rec.index;
        info.AdapterName = edk::host::clone_text(rec.adapterName);
        info.MacAddress = edk::host::clone_text(rec.macAddress);
        info.IPAddress = edk::host::clone_text(rec.ipAddress);
        info.MaskAddress = edk::host::clone_text(rec.maskAddress);
        info.Gateway = edk::host::clone_text(rec.gateway);
        info.WinsServerAddress = edk::host::clone_text(rec.winsServerAddress);
        info.DHCPServerAddress = edk::host::clone_text(rec.dhcpServerAddress);
        if (!info.AdapterName || !info.MacAddress || !info.IPAddress || !info.MaskAddress ||
            !info.Gateway || !info.WinsServerAddress || !info.DHCPServerAddress) {
            free_adapter_info_fields(info);
            allocOk = false;
            break;
        }
        items.push_back(info);
    }

    if (!allocOk) {
        for (auto& item : items) {
            free_adapter_info_fields(item);
        }
        result->m_pAryData = edk::make_empty_ary();
        return;
    }

    if (!edk::set_compound_ary_result(result, items)) {
        for (auto& item : items) {
            free_adapter_info_fields(item);
        }
    }
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取网卡信息列表",
    .m_szEgName = "GetApapterList",
    .m_szExplain = "取得本地计算机的网卡信息列表。失败返回空。",
    .m_shtCategory = 2,
    .m_wState = edk::cmd_state_cross(abi::CommandState::ReturnArray),
    .m_dtRetValType = abi::local_type(7),
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eAPI, 42, eapi_fnGetAdapterList,
    implement, command)
