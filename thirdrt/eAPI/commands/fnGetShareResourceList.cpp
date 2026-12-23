#include "../library.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#include <lmcons.h>
#include <lmerr.h>
#include <lmapibuf.h>
#include <lmshare.h>
#include <winnetwk.h>
#endif

// 命令 81「取网络共享资源列表」

namespace {

#if defined(_WIN32)

struct OwnedNetResource {
    DWORD dwScope = 0;
    DWORD dwType = 0;
    DWORD dwDisplayType = 0;
    DWORD dwUsage = 0;
    std::wstring localName;
    std::wstring remoteName;
    std::wstring comment;
    std::wstring provider;

    [[nodiscard]] NETRESOURCEW to_raw() noexcept {
        NETRESOURCEW nr{};
        nr.dwScope = dwScope;
        nr.dwType = dwType;
        nr.dwDisplayType = dwDisplayType;
        nr.dwUsage = dwUsage;
        nr.lpLocalName = localName.empty() ? nullptr : localName.data();
        nr.lpRemoteName = remoteName.empty() ? nullptr : remoteName.data();
        nr.lpComment = comment.empty() ? nullptr : comment.data();
        nr.lpProvider = provider.empty() ? nullptr : provider.data();
        return nr;
    }
};

std::vector<OwnedNetResource> enum_wnet_children(NETRESOURCEW* parent, DWORD resType, DWORD usage) {
    std::vector<OwnedNetResource> items;
    HANDLE hEnum = nullptr;
    if (::WNetOpenEnumW(RESOURCE_GLOBALNET, resType, usage, parent, &hEnum) != NO_ERROR) {
        return items;
    }

    constexpr std::size_t kMaxBuffer = 16u * 1024u * 1024u;
    std::vector<std::uint8_t> buffer(16384);

    for (;;) {
        DWORD cEntries = static_cast<DWORD>(-1);
        DWORD cbBuffer = static_cast<DWORD>(buffer.size());
        const DWORD err = ::WNetEnumResourceW(hEnum, &cEntries, buffer.data(), &cbBuffer);
        if (err == NO_ERROR) {
            const auto* entries = reinterpret_cast<const NETRESOURCEW*>(buffer.data());
            for (DWORD i = 0; i < cEntries; ++i) {
                OwnedNetResource item;
                item.dwScope = entries[i].dwScope;
                item.dwType = entries[i].dwType;
                item.dwDisplayType = entries[i].dwDisplayType;
                item.dwUsage = entries[i].dwUsage;
                if (entries[i].lpLocalName) item.localName = entries[i].lpLocalName;
                if (entries[i].lpRemoteName) item.remoteName = entries[i].lpRemoteName;
                if (entries[i].lpComment) item.comment = entries[i].lpComment;
                if (entries[i].lpProvider) item.provider = entries[i].lpProvider;
                items.push_back(std::move(item));
            }
        } else if (err == ERROR_MORE_DATA && cbBuffer > buffer.size() && cbBuffer <= kMaxBuffer) {
            buffer.resize(cbBuffer);
        } else {
            break;
        }
    }

    ::WNetCloseEnum(hEnum);
    return items;
}

std::wstring normalize_unc_server(std::wstring server) {
    while (!server.empty() && (server.front() == L'\\' || server.front() == L'/')) {
        server.erase(server.begin());
    }
    while (!server.empty() && (server.back() == L'\\' || server.back() == L'/')) {
        server.pop_back();
    }
    if (server.empty()) {
        return {};
    }
    return L"\\\\" + server;
}

void enum_netshare_fallback(
    const std::wstring& serverUnc,
    DWORD resType,
    std::vector<std::string>& out) {
    std::wstring prefix = serverUnc;
    LPWSTR serverParam = serverUnc.empty() ? nullptr : const_cast<LPWSTR>(serverUnc.c_str());

    if (prefix.empty()) {
        wchar_t compBuf[MAX_COMPUTERNAME_LENGTH + 1] = {};
        DWORD compLen = MAX_COMPUTERNAME_LENGTH + 1;
        if (::GetComputerNameW(compBuf, &compLen) && compLen > 0) {
            prefix = L"\\\\";
            prefix.append(compBuf, compLen);
        }
    }

    DWORD resumeHandle = 0;
    NET_API_STATUS status = NERR_Success;
    do {
        LPBYTE rawBuf = nullptr;
        DWORD entriesRead = 0;
        DWORD totalEntries = 0;
        status = ::NetShareEnum(
            serverParam, 1, &rawBuf, MAX_PREFERRED_LENGTH,
            &entriesRead, &totalEntries, &resumeHandle);
        const bool okStatus = (status == NERR_Success || status == ERROR_MORE_DATA);
        const bool hasEntries = (rawBuf != nullptr && entriesRead > 0);
        if (okStatus && hasEntries) {
            const auto* infos = reinterpret_cast<const SHARE_INFO_1*>(rawBuf);
            for (DWORD i = 0; i < entriesRead; ++i) {
                if ((infos[i].shi1_type & STYPE_SPECIAL) != 0) {
                    continue;
                }
                const DWORD baseType = infos[i].shi1_type & 0xFFu;
                bool match = false;
                if (resType == RESOURCETYPE_DISK) {
                    match = (baseType == STYPE_DISKTREE);
                } else if (resType == RESOURCETYPE_PRINT) {
                    match = (baseType == STYPE_PRINTQ);
                } else {
                    match = (baseType == STYPE_DISKTREE || baseType == STYPE_PRINTQ);
                }
                if (match && infos[i].shi1_netname && infos[i].shi1_netname[0] != L'\0') {
                    std::wstring fullPath;
                    if (!prefix.empty()) {
                        fullPath = prefix + L"\\" + infos[i].shi1_netname;
                    } else {
                        fullPath = infos[i].shi1_netname;
                    }
                    out.push_back(edk::os::from_wide(fullPath));
                }
            }
        }
        if (rawBuf) {
            ::NetApiBufferFree(rawBuf);
        }
        if (!hasEntries) {
            break;
        }
    } while (status == ERROR_MORE_DATA);
}

#endif

std::vector<std::string> fnGetShareResourceList(
    [[maybe_unused]] std::optional<std::string_view> 计算机,
    [[maybe_unused]] std::optional<std::int32_t> 共享资源类型) {
    std::vector<std::string> result;

#if defined(_WIN32)
    DWORD resType = RESOURCETYPE_ANY;
    if (共享资源类型.has_value()) {
        if (*共享资源类型 == 1) {
            resType = RESOURCETYPE_DISK;
        } else if (*共享资源类型 == 2) {
            resType = RESOURCETYPE_PRINT;
        }
    }

    auto collect_shares_from_server = [&](NETRESOURCEW* serverNr) {
        auto shares = enum_wnet_children(serverNr, resType, 0);
        for (const auto& share : shares) {
            if (!share.remoteName.empty()) {
                result.push_back(edk::os::from_wide(share.remoteName));
            }
        }
    };

    if (计算机.has_value() && !计算机->empty()) {
        std::wstring serverUnc = normalize_unc_server(edk::os::to_wide(*计算机));
        if (serverUnc.empty()) {
            return result;
        }

        NETRESOURCEW nr{};
        nr.dwScope = RESOURCE_GLOBALNET;
        nr.dwType = resType;
        nr.dwDisplayType = RESOURCEDISPLAYTYPE_SERVER;
        nr.dwUsage = RESOURCEUSAGE_CONTAINER;
        nr.lpRemoteName = serverUnc.data();
        collect_shares_from_server(&nr);

        if (result.empty()) {
            enum_netshare_fallback(serverUnc, resType, result);
        }
        return result;
    }

    auto providers = enum_wnet_children(nullptr, RESOURCETYPE_ANY, RESOURCEUSAGE_CONTAINER);
    for (auto& prov : providers) {
        NETRESOURCEW provNr = prov.to_raw();
        auto domains = enum_wnet_children(&provNr, RESOURCETYPE_ANY, RESOURCEUSAGE_CONTAINER);
        for (auto& dom : domains) {
            NETRESOURCEW domNr = dom.to_raw();
            auto servers = enum_wnet_children(&domNr, RESOURCETYPE_ANY, RESOURCEUSAGE_CONTAINER);
            for (auto& srv : servers) {
                NETRESOURCEW srvNr = srv.to_raw();
                collect_shares_from_server(&srvNr);
            }
        }
    }

    if (result.empty()) {
        enum_netshare_fallback({}, resType, result);
    }
#endif

    return result;
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 81, eapi_fnGetShareResourceList, fnGetShareResourceList,
    (edk::command_desc{"取网络共享资源列表", "GetShareResourceList",
        "取局域网中指定计算机的共享资源列表。成功返回列表数组；失败返回空。", 2,
        edk::cmd_state_win_only(abi::CommandState::ReturnArray)}),
    edk::arg("计算机", "计算机名称，为空则取所有计算机的共享资源。"),
    edk::arg("共享资源类型", "共享资源类型，可以为以下常量值之一：0、#接口常量.所有共享资源；1、#接口常量.共享目录或文件；2、#接口常量.共享打印机。"))
