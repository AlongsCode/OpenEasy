#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace tc {
namespace fs = std::filesystem;
enum Platform : unsigned { Windows = 1, Linux = 2, Android = 4, Git = 8, Harmony = 16 };
struct Component {
    std::wstring id, name, detail;
    unsigned platforms;
    bool ready;
    bool installable = true;
};
struct Context {
    fs::path root, temp;
    std::function<void(const std::wstring &)> log;
    bool preferMirror{};
    std::function<bool()> cancelled;
    std::function<void(float)> progress; // 0..1 确定进度，<0 表示等待/解压等不确定阶段
};
struct SdkInstallStats {
    uint64_t downloadedBytes{};
    size_t crtLibCount{};
    size_t sdkLibCount{};
    size_t cabCount{};
    std::wstring msvcVersion;
    std::wstring sdkVersion;
};
std::string utf8(std::wstring_view text);
std::wstring wide(std::string_view text);
void download(const Context &ctx, const std::wstring &url, const fs::path &dest, const std::wstring &sha256,
              const std::wstring &publisher = {});
std::string download_microsoft_json(const Context &ctx, const std::wstring &url,
                                    size_t maxBytes = 32 * 1024 * 1024,
                                    const std::wstring &expectedSha256 = {});
bool is_microsoft_download_url(const std::wstring &url, bool allowAkaMs = false);
int run(const fs::path &exe, const std::vector<std::wstring> &args, bool elevate = false);
int run_hidden(const fs::path &exe, const std::vector<std::wstring> &args,
               const std::function<bool()> &cancelled = {});
bool local_msvc_ready(const fs::path &root);
bool local_winsdk_ready(const fs::path &root);
void commit_sdk_staging(const fs::path &staging, const fs::path &libRoot);
SdkInstallStats install_msvc_sdk(const Context &ctx, bool needMsvc, bool needSdk, bool skipPrompt = false);
fs::path find_mobile_tool(const fs::path &root, const wchar_t *envVar, const wchar_t *exeName,
                          const wchar_t *crateSubdir);
void scan_desktop(const fs::path &root, std::vector<Component> &out);
void scan_android(const fs::path &root, std::vector<Component> &out);
void scan_harmony(const fs::path &root, std::vector<Component> &out);
void install_desktop(const Context &ctx, const Component &item);
void install_android(const Context &ctx, const Component &item);
void install_harmony(const Context &ctx, const Component &item);
} // namespace tc
