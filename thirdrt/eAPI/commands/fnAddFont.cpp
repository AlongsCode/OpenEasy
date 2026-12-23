#include "../library.hpp"

#include <cstdint>
#include <filesystem>
#include <string_view>

#if defined(_WIN32)
#include <windows.h>
#include <shlobj.h>
#ifdef _MSC_VER
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "user32.lib")
#endif
#elif defined(__linux__)
#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <spawn.h>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#ifdef USE_FONTCONFIG
#include <fontconfig/fontconfig.h>
#endif
extern char** environ;
#endif

namespace  {

    namespace fs = std::filesystem;

    // 1. 获取当前用户的字体安装目录（跨平台，均无需提权）
    inline fs::path getUserFontDir() noexcept
    {
#if defined(_WIN32)
        PWSTR localAppData = nullptr;
        if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &localAppData)) || !localAppData) {
            return {};
        }
        fs::path dir;
        try {
            dir = fs::path(localAppData) / L"Microsoft" / L"Windows" / L"Fonts";
        }
        catch (...) {
            dir.clear();
        }
        CoTaskMemFree(localAppData);
        return dir;

#elif defined(__linux__)
        try {
            // 优先遵循 XDG 规范，未设置时回退到 ~/.local/share/fonts
            if (const char* xdgData = std::getenv("XDG_DATA_HOME"); xdgData && xdgData[0] != '\0') {
                return fs::path(xdgData) / "fonts";
            }
            if (const char* home = std::getenv("HOME"); home && home[0] != '\0') {
                return fs::path(home) / ".local" / "share" / "fonts";
            }
        }
        catch (...) {
        }
        return {};

#else
        return {};
#endif
    }

#if defined(__linux__) && !defined(USE_FONTCONFIG)
    // 零依赖解析常见桌面字体文件头（TTF / OTF / TTC），拒绝非字体文件并获取 TTC 内含字体数
    inline std::int32_t probeFontFaceCount(const fs::path& fontPath) noexcept
    {
        std::ifstream ifs(fontPath, std::ios::binary);
        unsigned char hdr[12] = {};
        if (!ifs.read(reinterpret_cast<char*>(hdr), sizeof(hdr))) {
            return 0;
        }

        // TrueType Collection (.ttc): 前 4 字节为 "ttcf"，偏移 8~11 为大端序字体数量
        if (hdr[0] == 't' && hdr[1] == 't' && hdr[2] == 'c' && hdr[3] == 'f') {
            const std::uint32_t count = (static_cast<std::uint32_t>(hdr[8]) << 24) |
                (static_cast<std::uint32_t>(hdr[9]) << 16) |
                (static_cast<std::uint32_t>(hdr[10]) << 8) |
                static_cast<std::uint32_t>(hdr[11]);
            return (count > 0 && count <= 0x7FFFFFFFu) ? static_cast<std::int32_t>(count) : 0;
        }

        // 常见单字体格式魔数：TrueType (00 01 00 00 / "true")、OpenType ("OTTO")、PostScript ("typ1")
        const bool isTtf = (hdr[0] == 0x00 && hdr[1] == 0x01 && hdr[2] == 0x00 && hdr[3] == 0x00);
        const bool isOtf = (hdr[0] == 'O' && hdr[1] == 'T' && hdr[2] == 'T' && hdr[3] == 'O');
        const bool isTrue = (hdr[0] == 't' && hdr[1] == 'r' && hdr[2] == 'u' && hdr[3] == 'e');
        const bool isTyp1 = (hdr[0] == 't' && hdr[1] == 'y' && hdr[2] == 'p' && hdr[3] == '1');

        return (isTtf || isOtf || isTrue || isTyp1) ? 1 : 0;
    }
#endif

    // 2. 激活字体并刷新系统缓存，返回成功加载的字体数量（失败返回 0）
    inline std::int32_t activateFont(const fs::path& targetDir, const fs::path& destPath) noexcept
    {
#if defined(_WIN32)
        const int addedCount = AddFontResourceW(destPath.c_str());
        if (addedCount <= 0) {
            return 0;
        }

        DWORD_PTR dwResult = 0;
        SendMessageTimeoutW(
            HWND_BROADCAST,
            WM_FONTCHANGE,
            0,
            0,
            SMTO_ABORTIFHUNG | SMTO_NORMAL,
            1000,
            &dwResult
        );
        return static_cast<std::int32_t>(addedCount);

#elif defined(__linux__)
        std::int32_t faceCount = 0;

#ifdef USE_FONTCONFIG
        if (!FcInit()) {
            return 0;
        }
        int queriedCount = 0;
        FcBlanks* blanks = FcBlanksCreate();
        if (FcPattern* pat = FcFreeTypeQuery(reinterpret_cast<const FcChar8*>(destPath.c_str()), 0, blanks, &queriedCount)) {
            FcPatternDestroy(pat);
        }
        if (blanks) {
            FcBlanksDestroy(blanks);
        }
        faceCount = queriedCount > 0 ? static_cast<std::int32_t>(queriedCount) : 0;
#else
        faceCount = probeFontFaceCount(destPath);
#endif

        if (faceCount <= 0) {
            return 0;
        }

        // 通过 posix_spawnp 调用 fc-cache 刷新用户字体磁盘缓存，使其他进程也能立刻感知
        std::string dirStr;
        try {
            dirStr = targetDir.string();
        }
        catch (...) {
            return 0;
        }

        char arg0[] = "fc-cache";
        char arg1[] = "-f";
        char* argv[] = { arg0, arg1, dirStr.data(), nullptr };

        pid_t pid = 0;
        if (posix_spawnp(&pid, "fc-cache", nullptr, nullptr, argv, environ) != 0) {
            return 0;
        }

        int status = 0;
        while (waitpid(pid, &status, 0) == -1) {
            if (errno != EINTR) {
                return 0;
            }
        }
        if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
            return 0;
        }

#ifdef USE_FONTCONFIG
        // 同时刷新当前进程内的 Fontconfig 内存配置
        if (FcConfig* cfg = FcConfigGetCurrent()) {
            FcConfigAppFontAddDir(cfg, reinterpret_cast<const FcChar8*>(targetDir.c_str()));
            FcConfigBuildFonts(cfg);
        }
#endif

        return faceCount;

#else
        (void)targetDir;
        (void)destPath;
        return 0;
#endif
    }

} // namespace font_detail

// 统一对外接口：安装字体到当前用户目录，返回成功安装的字体数量（失败返回 0）
std::int32_t fnAddFont(std::string_view fontFileName) 
{
    if (fontFileName.empty()) {
        return 0;
    }

    namespace fs = std::filesystem;
    std::error_code ec;

    fs::path srcPath;
    try {
        srcPath = edk::os::to_path(fontFileName);
    }
    catch (...) {
        return 0;
    }

    if (!fs::is_regular_file(srcPath, ec)) {
        return 0;
    }

    const fs::path fileName = srcPath.filename();
    if (fileName.empty()) {
        return 0;
    }

    const fs::path targetDir = getUserFontDir();
    if (targetDir.empty()) {
        return 0;
    }

    fs::create_directories(targetDir, ec);
    ec.clear();
    if (!fs::is_directory(targetDir, ec)) {
        return 0;
    }

    fs::path destPath;
    try {
        destPath = targetDir / fileName;
    }
    catch (...) {
        return 0;
    }

    bool copiedNewFile = false;
    if (!fs::equivalent(srcPath, destPath, ec)) {
        ec.clear();
        // 目标同名文件已存在时不覆盖并返回 0（与原版 CopyFile(..., TRUE) 行为一致）
        if (!fs::copy_file(srcPath, destPath, fs::copy_options::none, ec)) {
            return 0;
        }
        copiedNewFile = true;
    }

    const std::int32_t addedCount = activateFont(targetDir, destPath);
    if (addedCount <= 0) {
        if (copiedNewFile) {
            fs::remove(destPath, ec);
        }
        return 0;
    }

    return addedCount;
}
EDK_DEFINE_NAMED_CMD(eAPI, 29, eapi_fnAddFont, fnAddFont,
    (edk::command_desc{"安装字体", "AddFont",
        "在Windows系统中添加一种字体资源。添加完毕后，该字体即可由任何Windows应用程序调用。成功返回添加的字体数量；失败返回0。", 1,
        edk::cmd_state_cross()}),
    edk::arg("字体文件名", "字体资源文件的文件名。可以是.FON，.FNT，.TTF或.FOT文件。"))
