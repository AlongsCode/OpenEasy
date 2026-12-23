#include "../library.hpp"

#include <string>
#include <unordered_set>
#include <vector>

#if defined(__linux__)
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string_view>
#endif

// 命令 28「取系统字体列表」

namespace {

#if defined(_WIN32)

struct FontEnumContext {
    std::vector<std::string> names;
    std::unordered_set<std::string> seen;
};

int CALLBACK enumFontFamiliesProc(
    const LOGFONTW* lpelfe, const TEXTMETRICW*, DWORD, LPARAM lParam) {
    if (!lpelfe || lpelfe->lfFaceName[0] == L'\0') {
        return 1;
    }
    auto* ctx = reinterpret_cast<FontEnumContext*>(lParam);
    std::string name = edk::os::from_wide(lpelfe->lfFaceName);
    if (!name.empty() && ctx->seen.insert(name).second) {
        ctx->names.push_back(std::move(name));
    }
    return 1;
}

#elif defined(__linux__)

std::string_view trimView(std::string_view s) noexcept {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) {
        s.remove_prefix(1);
    }
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) {
        s.remove_suffix(1);
    }
    return s;
}

bool hasFontExtension(const std::filesystem::path& p) {
    std::string ext = p.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return ext == ".ttf" || ext == ".otf" || ext == ".ttc" ||
           ext == ".pfb" || ext == ".pcf" || ext == ".bdf" ||
           ext == ".woff" || ext == ".woff2";
}

void scanFontDirFallback(
    const std::filesystem::path& dir,
    std::vector<std::string>& out,
    std::unordered_set<std::string>& seen) {
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec)) {
        return;
    }
    std::filesystem::recursive_directory_iterator it(
        dir, std::filesystem::directory_options::skip_permission_denied, ec);
    const std::filesystem::recursive_directory_iterator end;
    while (!ec && it != end) {
        std::error_code fileEc;
        if (it->is_regular_file(fileEc) && !fileEc && hasFontExtension(it->path())) {
            std::string name = it->path().stem().string();
            if (!name.empty() && seen.insert(name).second) {
                out.push_back(std::move(name));
            }
        }
        it.increment(ec);
        if (ec) {
            break;
        }
    }
}

#endif

std::vector<std::string> fnGetFontList() {
#if defined(_WIN32)
    FontEnumContext ctx;
    HDC hdc = ::GetDC(nullptr);
    if (!hdc) {
        return {};
    }
    LOGFONTW lf{};
    lf.lfCharSet = DEFAULT_CHARSET;
    ::EnumFontFamiliesExW(hdc, &lf, enumFontFamiliesProc, reinterpret_cast<LPARAM>(&ctx), 0);
    ::ReleaseDC(nullptr, hdc);
    return ctx.names;

#elif defined(__linux__)
    std::vector<std::string> result;
    std::unordered_set<std::string> seen;

    if (FILE* fp = ::popen("fc-list : family 2>/dev/null", "r")) {
        auto processLine = [&](std::string_view sv) {
            while (!sv.empty()) {
                const std::size_t comma = sv.find(',');
                const std::string_view part = trimView(
                    comma == std::string_view::npos ? sv : sv.substr(0, comma));
                if (!part.empty()) {
                    std::string name(part);
                    if (seen.insert(name).second) {
                        result.push_back(std::move(name));
                    }
                }
                if (comma == std::string_view::npos) {
                    break;
                }
                sv.remove_prefix(comma + 1);
            }
        };

        char buf[1024];
        std::string line;
        while (std::fgets(buf, sizeof(buf), fp)) {
            line.append(buf);
            if (!line.empty() && line.back() != '\n') {
                continue;
            }
            processLine(line);
            line.clear();
        }
        if (!line.empty()) {
            processLine(line);
        }
        ::pclose(fp);
    }

    if (result.empty()) {
        std::vector<std::filesystem::path> dirs = {
            "/usr/share/fonts",
            "/usr/local/share/fonts",
        };
        if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg && xdg[0] != '\0') {
            dirs.push_back(std::filesystem::path(xdg) / "fonts");
        } else if (const char* home = std::getenv("HOME"); home && home[0] != '\0') {
            dirs.push_back(std::filesystem::path(home) / ".local" / "share" / "fonts");
        }
        if (const char* home = std::getenv("HOME"); home && home[0] != '\0') {
            dirs.push_back(std::filesystem::path(home) / ".fonts");
        }
        for (const auto& dir : dirs) {
            scanFontDirFallback(dir, result, seen);
        }
    }

    return result;

#else
    return {};
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 28, eapi_fnGetFontList, fnGetFontList,
    (edk::command_desc{"取系统字体列表", "GetFontList",
        "取系统所有字体的列表。成功返回字体数组；失败返回空。", 1,
        edk::cmd_state_cross(abi::CommandState::ReturnArray)}))
