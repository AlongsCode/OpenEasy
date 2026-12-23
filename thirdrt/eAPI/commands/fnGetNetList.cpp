#include "../library.hpp"

#include <cstdint>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <winnetwk.h>
#endif

// 命令 49「取网络类型列表」

namespace {

std::vector<std::string> fnGetNetList() {
    std::vector<std::string> result;

#if defined(_WIN32)
    HANDLE hEnum = nullptr;
    if (::WNetOpenEnumW(RESOURCE_GLOBALNET, RESOURCETYPE_ANY, 0, nullptr, &hEnum) != NO_ERROR) {
        return result;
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
                if (entries[i].lpRemoteName && entries[i].lpRemoteName[0] != L'\0') {
                    result.push_back(edk::os::from_wide(entries[i].lpRemoteName));
                } else if (entries[i].lpProvider && entries[i].lpProvider[0] != L'\0') {
                    result.push_back(edk::os::from_wide(entries[i].lpProvider));
                }
            }
        } else if (err == ERROR_MORE_DATA && cbBuffer > buffer.size() && cbBuffer <= kMaxBuffer) {
            buffer.resize(cbBuffer);
        } else {
            break;
        }
    }

    ::WNetCloseEnum(hEnum);
#endif

    return result;
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 49, eapi_fnGetNetList, fnGetNetList,
    (edk::command_desc{"取网络类型列表", "GetNetList",
        "取所有的网络类型。成功返回程序列表数组；失败返回空。", 2,
        edk::cmd_state_win_only(abi::CommandState::ReturnArray)}))
