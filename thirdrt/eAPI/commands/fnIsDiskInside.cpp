#include <climits>
#include "../library.hpp"

#include <string>
#include <vector>

#if defined(_WIN32)
#include <cwchar>
#include <winioctl.h>
#elif defined(__linux__)
#include <algorithm>
#include <dirent.h>
#include <fcntl.h>
#include <linux/cdrom.h>
#include <string_view>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

// 命令 9「光驱中是否有盘」

namespace {

bool fnIsDiskInside() {
#if defined(_WIN32)
    const DWORD needed = ::GetLogicalDriveStringsW(0, nullptr);
    if (needed == 0) {
        return false;
    }
    std::vector<wchar_t> buf(static_cast<std::size_t>(needed) + 1, L'\0');
    const DWORD copied = ::GetLogicalDriveStringsW(needed, buf.data());
    if (copied == 0 || copied > needed) {
        return false;
    }

    DWORD oldMode = 0;
    const BOOL modeChanged = ::SetThreadErrorMode(SEM_FAILCRITICALERRORS, &oldMode);

    bool hasDisk = false;
    const wchar_t* cur = buf.data();
    const wchar_t* end = buf.data() + copied;
    while (cur < end && *cur != L'\0') {
        const std::size_t len = std::wcslen(cur);
        if (::GetDriveTypeW(cur) == DRIVE_CDROM) {
            if (::GetVolumeInformationW(
                    cur, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0) != FALSE) {
                hasDisk = true;
                break;
            }
            // Fallback for audio / non-filesystem discs
            wchar_t devPath[8] = { L'\\', L'\\', L'.', L'\\', cur[0], L':', L'\0', L'\0' };
            HANDLE hDev = ::CreateFileW(
                devPath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                nullptr, OPEN_EXISTING, 0, nullptr);
            if (hDev != INVALID_HANDLE_VALUE) {
                DWORD bytesReturned = 0;
                if (::DeviceIoControl(
                        hDev, IOCTL_STORAGE_CHECK_VERIFY2,
                        nullptr, 0, nullptr, 0, &bytesReturned, nullptr) != FALSE) {
                    hasDisk = true;
                }
                ::CloseHandle(hDev);
                if (hasDisk) {
                    break;
                }
            }
        }
        cur += len + 1;
    }

    if (modeChanged) {
        ::SetThreadErrorMode(oldMode, nullptr);
    }
    return hasDisk;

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
    if (::access("/dev/cdrom", F_OK) == 0) {
        devs.emplace_back("/dev/cdrom");
    }

    for (const auto& path : devs) {
        const int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK);
        if (fd < 0) {
            continue;
        }
        const int status = ::ioctl(fd, CDROM_DRIVE_STATUS, CDSL_CURRENT);
        ::close(fd);
        if (status == CDS_DISC_OK) {
            return true;
        }
    }
    return false;

#else
    return false;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 9, eapi_fnIsDiskInside, fnIsDiskInside,
    (edk::command_desc{"光驱中是否有盘", "IsDiskInside",
        "光驱中是否有盘。有盘返回真；否则返回假。", 1, edk::cmd_state_cross()}))
