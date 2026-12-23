#include "../library.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#include <cwchar>
#elif defined(__linux__)
#include <algorithm>
#include <climits>
#include <cstdlib>
#include <dirent.h>
#include <fstream>
#include <sstream>
#include <unordered_set>
#endif

// 命令 5「取驱动器列表」

namespace {

// 0=全部, 1=硬盘(FIXED), 2=光盘(CDROM), 3=可移动(REMOVABLE), 4=网络(REMOTE)
[[nodiscard]] std::int32_t normalize_drive_filter(std::optional<std::int32_t> optType) noexcept {
    if (!optType.has_value()) {
        return 0;
    }
    const std::int32_t v = *optType;
    return (v >= 1 && v <= 4) ? v : 0;
}

#if defined(_WIN32)

[[nodiscard]] bool matches_win_drive_type(UINT dt, std::int32_t filter) noexcept {
    switch (filter) {
    case 1: return dt == DRIVE_FIXED;
    case 2: return dt == DRIVE_CDROM;
    case 3: return dt == DRIVE_REMOVABLE;
    case 4: return dt == DRIVE_REMOTE;
    default:
        return dt == DRIVE_FIXED || dt == DRIVE_CDROM ||
               dt == DRIVE_REMOVABLE || dt == DRIVE_REMOTE;
    }
}

std::vector<std::string> list_drives(std::int32_t filter) {
    std::vector<std::string> result;
    const DWORD needed = ::GetLogicalDriveStringsW(0, nullptr);
    if (needed == 0) {
        return result;
    }
    std::vector<wchar_t> buf(static_cast<std::size_t>(needed) + 1, L'\0');
    const DWORD copied = ::GetLogicalDriveStringsW(needed, buf.data());
    if (copied == 0 || copied > needed) {
        return result;
    }

    const wchar_t* cur = buf.data();
    const wchar_t* end = buf.data() + copied;
    while (cur < end && *cur != L'\0') {
        const std::size_t len = std::wcslen(cur);
        const UINT dt = ::GetDriveTypeW(cur);
        if (matches_win_drive_type(dt, filter)) {
            std::wstring_view wsv(cur, len);
            // 保持与原版 eAPI 一致：返回 "C:" 形式（去掉尾部反斜杠）
            while (!wsv.empty() && (wsv.back() == L'\\' || wsv.back() == L'/')) {
                wsv.remove_suffix(1);
            }
            if (!wsv.empty()) {
                result.push_back(edk::os::from_wide(wsv));
            }
        }
        cur += len + 1;
    }
    return result;
}

#elif defined(__linux__)

[[nodiscard]] std::string unescape_mount_field(std::string_view src) {
    std::string out;
    out.reserve(src.size());
    for (std::size_t i = 0; i < src.size(); ++i) {
        if (src[i] == '\\' && i + 3 < src.size() &&
            src[i + 1] >= '0' && src[i + 1] <= '7' &&
            src[i + 2] >= '0' && src[i + 2] <= '7' &&
            src[i + 3] >= '0' && src[i + 3] <= '7') {
            const int val = (src[i + 1] - '0') * 64 + (src[i + 2] - '0') * 8 + (src[i + 3] - '0');
            out.push_back(static_cast<char>(val));
            i += 3;
        } else {
            out.push_back(src[i]);
        }
    }
    return out;
}

[[nodiscard]] bool is_network_fs(std::string_view fstype) noexcept {
    return fstype == "nfs" || fstype == "nfs4" || fstype == "cifs" ||
           fstype == "smb3" || fstype == "smbfs" || fstype == "fuse.sshfs" ||
           fstype == "glusterfs" || fstype == "ceph" || fstype == "afs" ||
           fstype == "ncpfs" || fstype == "davfs" || fstype == "9p";
}

[[nodiscard]] std::string resolve_base_block_dev(const std::string& devPath) {
    char resolved[PATH_MAX]{};
    std::string target = devPath;
    if (::realpath(devPath.c_str(), resolved) != nullptr) {
        target = resolved;
    }
    const auto slash = target.rfind('/');
    std::string name = (slash == std::string::npos) ? target : target.substr(slash + 1);
    if (name.empty()) {
        return {};
    }
    {
        std::ifstream test("/sys/block/" + name + "/removable");
        if (test.good()) {
            return name;
        }
    }
    if (name.starts_with("nvme") || name.starts_with("mmcblk") || name.starts_with("loop")) {
        const auto p = name.rfind('p');
        if (p != std::string::npos && p + 1 < name.size() &&
            std::all_of(name.begin() + static_cast<std::ptrdiff_t>(p + 1), name.end(),
                        [](unsigned char c) { return c >= '0' && c <= '9'; })) {
            return name.substr(0, p);
        }
    }
    while (!name.empty() && name.back() >= '0' && name.back() <= '9') {
        name.pop_back();
    }
    return name;
}

[[nodiscard]] std::int32_t classify_linux_mount(
    const std::string& dev, std::string_view fstype, std::string& outBaseDev) {
    outBaseDev.clear();
    if (is_network_fs(fstype) || dev.starts_with("//") ||
        (dev.find(":/") != std::string::npos && !dev.starts_with('/'))) {
        return 4; // Remote
    }
    if (!dev.starts_with("/dev/")) {
        return 0; // Virtual/pseudo FS
    }
    if (fstype == "iso9660" || fstype == "udf") {
        outBaseDev = resolve_base_block_dev(dev);
        return 2; // CD-ROM
    }
    const std::string base = resolve_base_block_dev(dev);
    outBaseDev = base;
    if (base.empty() || base.starts_with("loop") || base.starts_with("ram") || base.starts_with("zram")) {
        return 0;
    }
    if (base.starts_with("sr") || base.starts_with("cdrom")) {
        return 2; // CD-ROM
    }
    std::ifstream rem("/sys/block/" + base + "/removable");
    int isRemovable = 0;
    if (rem && (rem >> isRemovable) && isRemovable == 1) {
        return 3; // Removable
    }
    return 1; // Fixed HD
}

std::vector<std::string> list_drives(std::int32_t filter) {
    std::vector<std::string> result;
    std::unordered_set<std::string> seenMounts;
    std::unordered_set<std::string> mountedSrDevs;

    std::ifstream ifs("/proc/mounts");
    std::string line;
    while (std::getline(ifs, line)) {
        std::istringstream iss(line);
        std::string dev, mnt, fstype;
        if (!(iss >> dev >> mnt >> fstype)) {
            continue;
        }
        mnt = unescape_mount_field(mnt);
        std::string baseDev;
        const std::int32_t dtype = classify_linux_mount(dev, fstype, baseDev);
        if (dtype == 0) {
            continue;
        }
        if (dtype == 2 && !baseDev.empty()) {
            mountedSrDevs.insert(baseDev);
        }
        if (filter == 0 || dtype == filter) {
            if (seenMounts.insert(mnt).second) {
                result.push_back(std::move(mnt));
            }
        }
    }

    if (filter == 0 || filter == 2) {
        std::vector<std::string> unmountedSr;
        if (DIR* dir = ::opendir("/sys/block")) {
            while (const dirent* ent = ::readdir(dir)) {
                const std::string_view name(ent->d_name);
                if (name.starts_with("sr") && !mountedSrDevs.contains(std::string(name))) {
                    unmountedSr.emplace_back(name);
                }
            }
            ::closedir(dir);
        }
        std::sort(unmountedSr.begin(), unmountedSr.end());
        for (const auto& name : unmountedSr) {
            result.push_back("/dev/" + name);
        }
    }
    return result;
}

#else

std::vector<std::string> list_drives(std::int32_t) {
    return {};
}

#endif

std::vector<std::string> fnGetDrivesList(std::optional<std::int32_t> 驱动器类型) {
    return list_drives(normalize_drive_filter(驱动器类型));
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 5, eapi_fnGetDrivesList, fnGetDrivesList,
    (edk::command_desc{"取驱动器列表", "GetDrivesList",
        "取当前指定类型的驱动器列表。成功返回驱动器列表数组；失败返回空。", 1,
        edk::cmd_state_cross(abi::CommandState::ReturnArray)}),
    edk::arg("驱动器类型", "驱动器的类型，可以为以下常量值之一：0、#接口常量.所有驱动器；1、#接口常量.硬盘驱动器；2、#接口常量.光盘驱动器；3、#接口常量.可移动驱动器；4、#接口常量.网络驱动器。"))
