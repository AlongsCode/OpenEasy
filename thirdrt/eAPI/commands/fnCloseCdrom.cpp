#include "../library.hpp"

#include <string>
#include <vector>

#if defined(_WIN32)
#include <cwchar>
#include <mmsystem.h>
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

// 命令 7「关闭光驱」

namespace {

#if defined(_WIN32)

bool close_cdrom_drive(wchar_t letter) {
    wchar_t devPath[8] = { L'\\', L'\\', L'.', L'\\', letter, L':', L'\0', L'\0' };
    HANDLE hDev = ::CreateFileW(
        devPath,
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr,
        OPEN_EXISTING,
        0,
        nullptr);
    if (hDev != INVALID_HANDLE_VALUE) {
        DWORD bytesReturned = 0;
        const BOOL loaded = ::DeviceIoControl(
            hDev, IOCTL_STORAGE_LOAD_MEDIA,
            nullptr, 0, nullptr, 0, &bytesReturned, nullptr);
        ::CloseHandle(hDev);
        if (loaded) {
            return true;
        }
    }

    const std::wstring openCmd =
        std::wstring(L"open ") + letter + L": type cdaudio alias eapi_cd_close";
    if (::mciSendStringW(openCmd.c_str(), nullptr, 0, nullptr) == 0) {
        const MCIERROR err = ::mciSendStringW(L"set eapi_cd_close door closed", nullptr, 0, nullptr);
        ::mciSendStringW(L"close eapi_cd_close", nullptr, 0, nullptr);
        if (err == 0) {
            return true;
        }
    }
    return ::mciSendStringW(L"set cdaudio door closed", nullptr, 0, nullptr) == 0;
}

void fnCloseCdrom() {
    const DWORD needed = ::GetLogicalDriveStringsW(0, nullptr);
    if (needed == 0) {
        return;
    }
    std::vector<wchar_t> buf(static_cast<std::size_t>(needed) + 1, L'\0');
    const DWORD copied = ::GetLogicalDriveStringsW(needed, buf.data());
    if (copied == 0 || copied > needed) {
        return;
    }

    const wchar_t* cur = buf.data();
    const wchar_t* end = buf.data() + copied;
    while (cur < end && *cur != L'\0') {
        const std::size_t len = std::wcslen(cur);
        if (::GetDriveTypeW(cur) == DRIVE_CDROM) {
            if (close_cdrom_drive(cur[0])) {
                return;
            }
        }
        cur += len + 1;
    }
}

#elif defined(__linux__)

[[nodiscard]] std::vector<std::string> find_cdrom_devices() {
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
    return devs;
}

void fnCloseCdrom() {
    for (const auto& path : find_cdrom_devices()) {
        const int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK);
        if (fd < 0) {
            continue;
        }
        const int rc = ::ioctl(fd, CDROMCLOSETRAY, 0);
        ::close(fd);
        if (rc == 0) {
            return;
        }
    }
}

#else

void fnCloseCdrom() {}

#endif

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 7, eapi_fnCloseCdrom, fnCloseCdrom,
    (edk::command_desc{"关闭光驱", "CloseCdrom",
        "关闭光驱门。", 1, edk::cmd_state_cross()}))
