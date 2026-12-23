#include "../library.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#include <cwchar>
#include <winnetwk.h>
#endif

// 命令 50「取网络工作组列表」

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

std::vector<OwnedNetResource> enum_wnet_children(NETRESOURCEW* parent, DWORD usage) {
    std::vector<OwnedNetResource> items;
    HANDLE hEnum = nullptr;
    if (::WNetOpenEnumW(RESOURCE_GLOBALNET, RESOURCETYPE_ANY, usage, parent, &hEnum) != NO_ERROR) {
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

bool wcs_ieq(const std::wstring& a, const std::wstring& b) noexcept {
    return ::_wcsicmp(a.c_str(), b.c_str()) == 0;
}

#endif

std::vector<std::string> fnGetGroupList([[maybe_unused]] std::optional<std::string_view> 网络类型) {
    std::vector<std::string> result;

#if defined(_WIN32)
    const bool filterByNetType = (网络类型.has_value() && !网络类型->empty());
    std::wstring targetNetType;
    if (filterByNetType) {
        targetNetType = edk::os::to_wide(*网络类型);
        if (targetNetType.empty()) {
            return result;
        }
    }

    auto collect_groups_from = [&](NETRESOURCEW* providerNr) {
        auto groups = enum_wnet_children(providerNr, RESOURCEUSAGE_CONTAINER);
        for (const auto& grp : groups) {
            if (!grp.remoteName.empty()) {
                result.push_back(edk::os::from_wide(grp.remoteName));
            }
        }
    };

    auto providers = enum_wnet_children(nullptr, RESOURCEUSAGE_CONTAINER);
    bool matchedProvider = false;
    for (auto& prov : providers) {
        if (filterByNetType) {
            const bool matchesRemote = !prov.remoteName.empty() && wcs_ieq(prov.remoteName, targetNetType);
            const bool matchesProvider = !prov.provider.empty() && wcs_ieq(prov.provider, targetNetType);
            if (!matchesRemote && !matchesProvider) {
                continue;
            }
            matchedProvider = true;
        }
        NETRESOURCEW nr = prov.to_raw();
        collect_groups_from(&nr);
    }

    if (filterByNetType && !matchedProvider) {
        NETRESOURCEW nr{};
        nr.dwScope = RESOURCE_GLOBALNET;
        nr.dwType = RESOURCETYPE_ANY;
        nr.dwDisplayType = RESOURCEDISPLAYTYPE_NETWORK;
        nr.dwUsage = RESOURCEUSAGE_CONTAINER;
        nr.lpProvider = targetNetType.data();
        collect_groups_from(&nr);
    }
#endif

    return result;
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 50, eapi_fnGetGroupList, fnGetGroupList,
    (edk::command_desc{"取网络工作组列表", "GetGroupList",
        "取局域网中指定网络类型的工作组列表。成功返回列表数组；失败返回空。", 2,
        edk::cmd_state_win_only(abi::CommandState::ReturnArray)}),
    edk::arg("网络类型", "网络类型名，为空则取所有工作组。"))
