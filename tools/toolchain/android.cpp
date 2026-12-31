#include "manager.h"
#include "android_paths.hpp"
#include <shellapi.h>

namespace tc {
namespace {
using namespace openeasy::android_paths;

constexpr auto jdk_id = L"android-jdk";
constexpr auto platform_id = L"platforms;android-35";
constexpr auto tools_id = L"build-tools;36.0.0";
constexpr auto adb_id = L"platform-tools";
constexpr auto ndk_id = L"ndk;27.3.13750724";
constexpr auto manager_jar = L"lib/sdkmanager-classpath.jar";

void check_capacity(fs::path target, uintmax_t mib) {
    while (!fs::exists(target) && target.has_relative_path())
        target = target.parent_path();
    if (fs::space(target).available < (mib << 20))
        throw std::runtime_error(
            utf8(target.wstring() + L" 至少需保留 " + std::to_wstring(mib) + L" MiB 可用空间"));
}

// 先解压到同卷的新目录，校验完成再改名。拒绝覆盖同名目录，安装中断不动已有文件。
void unpack(const Context &ctx, const fs::path &zip, const fs::path &home, bool jdk) {
    wchar_t system[MAX_PATH]{};
    auto len = GetSystemDirectoryW(system, MAX_PATH);
    if (!len || len >= MAX_PATH || !file(fs::path(system) / L"tar.exe"))
        throw std::runtime_error("需要 Windows 自带的 tar.exe 来解压工具链");
    auto staging = home.parent_path() / (L".openeasy-" + std::to_wstring(GetCurrentProcessId()));
    fs::create_directories(home.parent_path());
    if (!fs::create_directory(staging)) throw std::runtime_error("临时解压目录被占用，请重试");
    try {
        ctx.log(L"正在解压到 " + home.wstring());
        if (run(fs::path(system) / L"tar.exe",
                {L"-xf", zip.wstring(), L"-C", staging.wstring(), L"--strip-components", L"1"}) != 0 ||
            !(jdk ? complete_jdk(staging) : file(staging / manager_jar)))
            throw std::runtime_error("工具解压失败或内容不完整");
        if (ctx.cancelled && ctx.cancelled()) throw std::runtime_error("已取消");
        fs::rename(staging, home);
    } catch (...) {
        std::error_code ec;
        fs::remove_all(staging, ec);
        throw;
    }
    std::error_code ec;
    fs::remove(zip, ec);
}

void install_jdk(const Context &ctx) {
    auto home = managed_jdk();
    if (home.empty() || fs::exists(home)) throw std::runtime_error("请检查本地 OpenEasy JDK 安装目录");
    check_capacity(home, 1024);
    auto zip = ctx.temp / L"temurin-17.zip";
    download(ctx,
             L"https://github.com/adoptium/temurin17-binaries/releases/download/jdk-17.0.21.1%2B2/"
             L"OpenJDK17U-jdk_x64_windows_hotspot_17.0.21.1_2.zip",
             zip, L"eafba0944f777abdc74d5aad16049c9b5a1275b6ce99e2939ba9f7f3e6f08c87");
    unpack(ctx, zip, home, true);
}

fs::path sdk_manager(const Context &ctx, const fs::path &sdk) {
    auto base = sdk / L"cmdline-tools";
    auto home = base / L"19.0";
    for (const auto &dir : {home, base / L"latest", newest(base).path})
        if (!dir.empty() && file(dir / manager_jar)) return dir;
    if (fs::exists(home)) throw std::runtime_error("请先修复 SDK 中的 cmdline-tools/19.0 目录");

    // Google 的下载协议和之后组件的 sdkmanager 授权均由用户亲自确认。
    for (;;) {
        int reply = MessageBoxW(
            nullptr,
            L"安装缺少的组件需要先下载 Google Android SDK 命令行工具。\n\n"
            L"请先阅读 https://developer.android.com/studio#downloads 中的 Android SDK 许可协议。\n"
            L"选择“是”表示已阅读、同意协议并下载。选择“否”在浏览器中查看协议。选择“取消”停止。",
            L"Android SDK 许可协议", MB_YESNOCANCEL | MB_ICONQUESTION | MB_DEFBUTTON3 | MB_SETFOREGROUND);
        if (reply == IDYES) break;
        if (reply != IDNO) throw std::runtime_error("已取消 Android SDK 安装");
        ShellExecuteW(nullptr, L"open", L"https://developer.android.com/studio#downloads", nullptr, nullptr,
                      SW_SHOW);
    }
    auto zip = ctx.temp / L"cmdline-tools.zip";
    // Google repository2-3.xml 中 cmdline-tools;19.0 的 Windows 发行包。
    download(ctx, L"https://dl.google.com/android/repository/commandlinetools-win-13114758_latest.zip", zip,
             L"98b565cb657b012dae6794cefc0f66ae1efb4690c699b78a614b4a6a3505b003");
    unpack(ctx, zip, home, false);
    return home;
}
} // namespace

void scan_android(const fs::path &root, std::vector<Component> &out) {
    const auto jdk = jdk_home(), managed = managed_jdk();
    std::error_code ec;
    const bool target_ok = !managed.empty() && !fs::exists(managed, ec);
    out.push_back({jdk_id, L"Java JDK 17+",
                   !jdk.empty() ? jdk.wstring()
                                : (target_ok ? L"安装 Eclipse Temurin 17（当前用户）"
                                             : L"请检查 LOCALAPPDATA 和 OpenEasy\\jdk-17 目录"),
                   Android, !jdk.empty(), target_ok});

    const auto sdk = sdk_home();
    const auto platform = newest(sdk / L"platforms", L"android-");
    bool platform_ok = platform.major() >= 28 && file(platform.path / L"android.jar");
    bool platform_blocked = !platform_ok && platform.major() >= 35;
    out.push_back({platform_id, L"Android SDK Platform",
                   platform_ok ? platform.path.wstring()
                               : (platform_blocked ? L"请修复缺少 android.jar 的目录 " + platform.path.wstring()
                                                   : L"安装 Android 35 平台"),
                   Android, platform_ok, !platform_blocked});
    auto tools = newest(sdk / L"build-tools");
    bool build_ok = tools.major() >= 35 && file(tools.path / L"aapt2.exe") &&
                    file(tools.path / L"zipalign.exe") && file(tools.path / L"lib/d8.jar") &&
                    file(tools.path / L"lib/apksigner.jar");
    bool tools_blocked = !build_ok && tools.major() >= 36;
    out.push_back({tools_id, L"Android Build Tools",
                   build_ok ? tools.path.wstring()
                            : (tools_blocked ? L"请修复残缺的目录 " + tools.path.wstring()
                                             : L"安装 36.0.0，支持 16 KB 对齐"),
                   Android, build_ok, !tools_blocked});
    auto adb = sdk / L"platform-tools";
    bool adb_ok = file(adb / L"adb.exe") && file(adb / L"AdbWinApi.dll") && file(adb / L"AdbWinUsbApi.dll");
    out.push_back({adb_id, L"ADB 设备调试", adb_ok ? adb.wstring() : L"安装 Android SDK Platform-Tools",
                   Android, adb_ok});

    bool forced{};
    auto ndk = ndk_home(root, sdk, forced);
    bool ndk_ok = complete_ndk(ndk);
    auto desc = ndk_ok ? ndk.wstring() : L"安装 NDK r27d，支持 ARM64 和 x86_64";
    if (!ndk_ok && forced) desc = L"请修复指定的 NDK 路径 " + ndk.wstring();
    out.push_back({ndk_id, L"Android NDK", desc, Android, ndk_ok, !forced});

    const auto mobilec = find_mobile_tool(root, L"OPENEASY_MOBILEC", L"openeasy-mobilec.exe", L"compiler");
    out.push_back({L"mobilec", L"openeasy-mobilec (实验性)",
                   !mobilec.empty() ? mobilec.wstring()
                                    : L"运行 scripts\\sync-bin.ps1 -BuildMobileTools 或重新安装发行包",
                   Android, !mobilec.empty(), false});

    const auto bindgen = find_mobile_tool(root, L"OPENEASY_BINDGEN", L"openeasy-bindgen.exe", L"bindgen");
    out.push_back({L"bindgen", L"openeasy-bindgen (AAR/HAR)",
                   !bindgen.empty() ? bindgen.wstring()
                                    : L"运行 scripts\\sync-bin.ps1 -BuildMobileTools 或重新安装发行包",
                   Android, !bindgen.empty(), false});
}

void install_android(const Context &ctx, const Component &item) {
    if (item.ready || !item.installable) return;
    auto jdk = jdk_home();
    if (item.id == jdk_id) {
        if (jdk.empty()) install_jdk(ctx);
        return;
    }
    if (jdk.empty()) throw std::runtime_error("请先安装 JDK 17 或更高版本");
    auto sdk = sdk_home();
    if (!sdk.is_absolute()) throw std::runtime_error("请为 ANDROID_HOME 指定绝对路径");
    std::vector<Component> items;
    scan_android(ctx.root, items);
    std::vector<std::wstring> packages;
    uintmax_t space = 512;
    for (const auto &part : items) {
        if (part.ready || !part.installable || part.id == jdk_id) continue;
        packages.push_back(part.id);
        space += part.id == ndk_id ? 4096 : part.id == adb_id ? 64 : 256;
    }
    if (packages.empty()) return;
    check_capacity(sdk, space);
    auto manager = sdk_manager(ctx, sdk);
    if (ctx.cancelled && ctx.cancelled()) return;
    // 等同 sdkmanager.bat，避免命令解释器处理含有特殊字符的安装路径。
    std::vector<std::wstring> args{L"-Dcom.android.sdklib.toolsdir=" + manager.wstring(),
                                   L"-classpath",
                                   (manager / manager_jar).wstring(),
                                   L"com.android.sdklib.tool.sdkmanager.SdkManagerCli",
                                   L"--sdk_root=" + sdk.wstring(),
                                   L"--install"};
    args.insert(args.end(), packages.begin(), packages.end());
    ctx.log(L"正在运行 sdkmanager，请在命令行窗口阅读并确认组件协议");
    int code = run(jdk / L"bin/java.exe", args);
    if (code) throw std::runtime_error("sdkmanager 安装未完成，退出码 " + std::to_string(code));

    // 即使用户拒绝协议，某些版本的 sdkmanager 仍可能返回 0。
    items.clear();
    scan_android(ctx.root, items);
    for (const auto &part : items)
        if (!part.ready && std::find(packages.begin(), packages.end(), part.id) != packages.end())
            throw std::runtime_error(utf8(part.name) + " 未安装完整，请检查 SDK 许可、网络和目录权限。");
}
} // namespace tc
