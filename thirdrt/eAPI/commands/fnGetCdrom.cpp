#include "../library.hpp"

#include <string>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#include <cwchar>
#elif defined(__linux__)
#include <algorithm>
#include <dirent.h>
#include <unistd.h>
#endif

// 命令 8「取光驱盘符」

namespace {

std::string fnGetCdrom() {
#if defined(_WIN32)
    const DWORD needed = ::GetLogicalDriveStringsW(0, nullptr);
    if (needed == 0) {
        return {};
    }
    std::vector<wchar_t> buf(static_cast<std::size_t>(needed) + 1, L'\0');
    const DWORD copied = ::GetLogicalDriveStringsW(needed, buf.data());
    if (copied == 0 || copied > needed) {
        return {};
    }

    const wchar_t* cur = buf.data();
    const wchar_t* end = buf.data() + copied;
    while (cur < end && *cur != L'\0') {
        const std::size_t len = std::wcslen(cur);
        if (::GetDriveTypeW(cur) == DRIVE_CDROM) {
            std::wstring_view wsv(cur, len);
            while (!wsv.empty() && (wsv.back() == L'\\' || wsv.back() == L'/')) {
                wsv.remove_suffix(1);
            }
            return edk::os::from_wide(wsv);
        }
        cur += len + 1;
    }
    return {};

#elif defined(__linux__)
    std::vector<std::string> devs;
    if (DIR* dir = ::opendir("/sys/block")) {
        while (const dirent* ent = ::readdir(dir)) {
            const std::string_view name(ent->d_name);
            if (name.starts_with("sr")) {
                devs.push_back("/dev/" + std::string(name));
            }
        }
        ::closedir(dir);
    }
    std::sort(devs.begin(), devs.end());
    if (!devs.empty()) {
        return devs.front();
    }
    if (::access("/dev/cdrom", F_OK) == 0) {
        return "/dev/cdrom";
    }
    return {};

#else
    return {};
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 8, eapi_fnGetCdrom, fnGetCdrom,
    (edk::command_desc{"取光驱盘符", "GetCdrom",
        "取光驱盘符。失败返回空", 1, edk::cmd_state_cross()}))
