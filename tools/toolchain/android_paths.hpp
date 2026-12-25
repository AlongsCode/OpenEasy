#pragma once

// Windows 宿主。EasyCL 和工具链管理器共用相同的 JDK 及 Android SDK/NDK 查找顺序。
#include <windows.h>
#include <algorithm>
#include <cstdlib>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string_view>
#include <vector>

namespace openeasy::android_paths {
namespace fs = std::filesystem;

inline fs::path variable(const wchar_t *name) {
    DWORD length = GetEnvironmentVariableW(name, nullptr, 0);
    if (!length) return {};
    std::wstring result(length, 0);
    auto count = GetEnvironmentVariableW(name, result.data(), length);
    if (count >= length) return {};
    return result.substr(0, count);
}

inline bool file(const fs::path &path) {
    std::error_code ec;
    return fs::is_regular_file(path, ec);
}

inline std::vector<fs::path> directories(const fs::path &dir) {
    std::vector<fs::path> paths;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_directory(ec)) paths.push_back(it->path());
    return paths;
}

// 与 easy_android::util::windows_jdk 一致。JDK 从同一目录取齐，避免混用多个版本。
inline bool complete_jdk(const fs::path &home) {
    if (!home.is_absolute()) return false;
    for (auto tool : {L"java.exe", L"javac.exe", L"jar.exe", L"keytool.exe"})
        if (!file(home / L"bin" / tool)) return false;
    std::ifstream in(home / L"release");
    std::string line;
    constexpr std::string_view prefix = "JAVA_VERSION=\"";
    while (std::getline(in, line))
        if (line.starts_with(prefix)) return std::strtoul(line.c_str() + prefix.size(), nullptr, 10) >= 17;
    return false;
}

inline fs::path managed_jdk() {
    auto base = variable(L"LOCALAPPDATA");
    return base.is_absolute() ? base / L"OpenEasy/jdk-17" : fs::path{};
}

inline fs::path jdk_home() {
    auto home = variable(L"JAVA_HOME");
    if (complete_jdk(home)) return home;
    std::wistringstream paths(variable(L"PATH").wstring());
    std::wstring entry;
    while (std::getline(paths, entry, L';')) {
        if (entry.size() >= 2 && entry.front() == L'"' && entry.back() == L'"')
            entry = entry.substr(1, entry.size() - 2);
        auto bin = fs::path(entry);
        if (bin.filename().empty()) bin = bin.parent_path();
        if (bin.is_absolute() && file(bin / L"javac.exe") && complete_jdk(bin.parent_path()))
            return bin.parent_path();
    }
    home = managed_jdk();
    if (complete_jdk(home)) return home;
    auto base = variable(L"ProgramW6432");
    if (base.empty()) base = variable(L"ProgramFiles");
    if (!base.is_absolute()) return {};
    home = base / L"Android/Android Studio/jbr";
    if (complete_jdk(home)) return home;
    for (auto vendor : {L"Eclipse Adoptium", L"Java", L"Microsoft"}) {
        auto candidates = directories(base / vendor);
        std::sort(candidates.rbegin(), candidates.rend());
        for (const auto &path : candidates)
            if (complete_jdk(path)) return path;
    }
    return {};
}

inline fs::path sdk_home() {
    for (auto key : {L"ANDROID_HOME", L"ANDROID_SDK_ROOT"})
        if (auto sdk = variable(key); !sdk.empty()) return sdk;
    auto base = variable(L"LOCALAPPDATA");
    if (base.empty()) base = variable(L"USERPROFILE");
    return base / L"Android/Sdk";
}

struct VersionDir {
    fs::path path;
    std::vector<unsigned long> version;
    unsigned long major() const { return version.empty() ? 0 : version.front(); }
};

// 打包器按各段数值选择目录，例如 android-37.0，不能按目录名的字典序处理。
inline VersionDir newest(const fs::path &parent, std::wstring_view prefix = {}) {
    VersionDir best;
    for (const auto &dir : directories(parent)) {
        auto name = dir.filename().wstring();
        if (!name.starts_with(prefix) || !iswdigit(name[prefix.size()])) continue;
        std::vector<unsigned long> parts;
        for (size_t i = prefix.size(); i < name.size(); ++i) {
            if (iswdigit(name[i]) && (i == prefix.size() || !iswdigit(name[i - 1])))
                parts.push_back(std::wcstoul(name.c_str() + i, nullptr, 10));
        }
        if (parts > best.version) best = {dir, std::move(parts)};
    }
    return best;
}

inline fs::path ndk_home(const fs::path &root, const fs::path &sdk, bool &forced) {
    forced = true;
    for (auto key : {L"ANDROID_NDK_HOME", L"ANDROID_NDK_ROOT"})
        if (auto dir = variable(key); !dir.empty()) return dir;
    auto tools = root / L"tools";
    std::error_code ec;
    if (!root.empty() && fs::is_directory(tools / L"android-ndk", ec)) return tools / L"android-ndk";
    forced = false;
    for (const auto &dir : directories(sdk / L"ndk"))
        if (file(dir / L"source.properties")) return newest(sdk / L"ndk").path;
    if (root.empty()) return {};
    std::ifstream in(tools / L"android-ndk.path");
    std::string line;
    if (!std::getline(in, line)) return {};
    if (line.starts_with("\xef\xbb\xbf")) line.erase(0, 3);
    auto first = line.find_first_not_of(" \t\r");
    if (first == line.npos) return {};
    auto size = line.find_last_not_of(" \t\r") - first + 1;
    auto data = reinterpret_cast<const char8_t *>(line.data() + first);
    return tools / fs::path(std::u8string_view(data, size));
}

inline bool complete_ndk(const fs::path &ndk, bool arm = true, bool x64 = true, bool armv7a = false) {
    if (ndk.empty()) return false;
    auto host = ndk / L"toolchains/llvm/prebuilt/windows-x86_64";
    return file(host / L"bin/clang++.exe") && file(host / L"bin/ld.lld.exe") &&
           (!arm || file(host / L"sysroot/usr/lib/aarch64-linux-android/28/libc.so")) &&
           (!x64 || file(host / L"sysroot/usr/lib/x86_64-linux-android/28/libc.so")) &&
           (!armv7a || file(host / L"sysroot/usr/lib/arm-linux-androideabi/28/libc.so"));
}
} // namespace openeasy::android_paths
