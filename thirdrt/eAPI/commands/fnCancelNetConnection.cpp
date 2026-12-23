#include "../library.hpp"

#include <string>
#include <string_view>

#if defined(_WIN32)
#include <winnetwk.h>
#endif

// 命令 82「取消网络驱动器映射」

namespace {

bool fnCancelNetConnection([[maybe_unused]] std::string_view 驱动器) {
#if defined(_WIN32)
    if (驱动器.empty()) {
        return false;
    }

    std::wstring dev = edk::os::to_wide(驱动器);
    if (dev.empty()) {
        return false;
    }

    if (!dev.starts_with(L"\\\\")) {
        while (!dev.empty() && (dev.back() == L'\\' || dev.back() == L'/')) {
            dev.pop_back();
        }
        if (dev.empty()) {
            return false;
        }
        if (dev.back() != L':') {
            dev.push_back(L':');
        }
    }

    return ::WNetCancelConnection2W(dev.c_str(), 0, FALSE) == NO_ERROR;
#else
    return false;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 82, eapi_fnCancelNetConnection, fnCancelNetConnection,
    (edk::command_desc{"取消网络驱动器映射", "CancelNetConnection",
        "取消指定的网络驱动器映射。成功返回真；失败返回假。", 2,
        edk::cmd_state_win_only()}),
    edk::arg("驱动器", "映射到本地的驱动器名。"))
