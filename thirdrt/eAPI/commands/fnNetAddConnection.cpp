#include "../library.hpp"

#include <string>
#include <string_view>

#if defined(_WIN32)
#include <winnetwk.h>
#endif

// 命令 79「映射网络驱动器」

namespace {

bool fnNetAddConnection(
    [[maybe_unused]] std::string_view 网络资源路径,
    [[maybe_unused]] std::string_view 驱动器) {
#if defined(_WIN32)
    if (网络资源路径.empty() || 驱动器.empty()) {
        return false;
    }

    std::wstring remotePath = edk::os::to_wide(网络资源路径);
    std::wstring device = edk::os::to_wide(驱动器);
    if (remotePath.empty() || device.empty()) {
        return false;
    }

    while (!device.empty() && (device.back() == L'\\' || device.back() == L'/')) {
        device.pop_back();
    }
    if (device.empty()) {
        return false;
    }
    if (device.back() != L':') {
        device.push_back(L':');
    }

    if (!remotePath.starts_with(L"\\\\")) {
        if (remotePath.starts_with(L"\\")) {
            remotePath.insert(0, 1, L'\\');
        } else {
            remotePath.insert(0, L"\\\\");
        }
    }

    NETRESOURCEW nr{};
    nr.dwScope = RESOURCE_GLOBALNET;
    nr.dwType = RESOURCETYPE_ANY;
    nr.dwUsage = RESOURCEUSAGE_CONNECTABLE;
    nr.lpLocalName = device.data();
    nr.lpRemoteName = remotePath.data();
    nr.lpProvider = nullptr;

    return ::WNetAddConnection2W(&nr, nullptr, nullptr, 0) == NO_ERROR;
#else
    return false;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 79, eapi_fnNetAddConnection, fnNetAddConnection,
    (edk::command_desc{"映射网络驱动器", "NetAddConnection",
        "将指定的网络资源映射到本地驱动器。成功返回真；失败返回假。", 2,
        edk::cmd_state_win_only()}),
    edk::arg("网络资源路径", "要映射到本地的网络资源路径。"),
    edk::arg("驱动器", "映射到本地的驱动器名。"))
