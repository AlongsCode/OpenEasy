#include "../library.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#include <commctrl.h>
#include <objbase.h>
#include <shlobj.h>
#include <shobjidl.h>
#elif defined(__linux__)
#include <cctype>
#include <fstream>
#endif

// 命令 41「取快捷方式目标」

namespace {

struct ShortcutInfo {
    std::string target;
    std::string arguments;
    std::string workDir;
    std::string icon;
    std::int32_t showCmd = 1;
    std::string hotkeyText;
    std::int32_t hotkeyCode = 0;
    std::string comment;
};

void set_out_text(abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, std::string_view val) noexcept {
    if (!args || idx < 0 || idx >= argc) {
        return;
    }
    const abi::data_type_t baseType = args[idx].m_dtDataType & ~abi::dt_is_var;
    if (baseType != abi::sdt_text || !args[idx].m_ppText) {
        return;
    }
    if (*args[idx].m_ppText) {
        edk::host::free(*args[idx].m_ppText);
        *args[idx].m_ppText = nullptr;
    }
    *args[idx].m_ppText = edk::host::clone_text(val);
}

void set_out_int(abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, std::int32_t val) noexcept {
    if (!args || idx < 0 || idx >= argc) {
        return;
    }
    const abi::data_type_t baseType = args[idx].m_dtDataType & ~abi::dt_is_var;
    if (baseType != abi::sdt_int || !args[idx].m_pInt) {
        return;
    }
    *args[idx].m_pInt = val;
}

#if defined(_WIN32)

struct ComInitGuard {
    bool shouldUninit = false;
    bool ok = false;

    ComInitGuard() noexcept {
        const HRESULT hr = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        if (hr == S_OK || hr == S_FALSE) {
            shouldUninit = true;
            ok = true;
        } else if (hr == RPC_E_CHANGED_MODE) {
            shouldUninit = false;
            ok = true;
        }
    }

    ~ComInitGuard() noexcept {
        if (shouldUninit) {
            ::CoUninitialize();
        }
    }

    ComInitGuard(const ComInitGuard&) = delete;
    ComInitGuard& operator=(const ComInitGuard&) = delete;
};

std::string format_win_hotkey(WORD hotkey) {
    if (hotkey == 0) {
        return {};
    }
    const BYTE vk = LOBYTE(hotkey);
    const BYTE mods = HIBYTE(hotkey);

    std::vector<std::string> parts;
    if (mods & HOTKEYF_CONTROL) {
        parts.emplace_back("Ctrl");
    }
    if (mods & HOTKEYF_SHIFT) {
        parts.emplace_back("Shift");
    }
    if (mods & HOTKEYF_ALT) {
        parts.emplace_back("Alt");
    }

    std::string keyName;
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) {
        keyName.push_back(static_cast<char>(vk));
    } else if (vk >= VK_F1 && vk <= VK_F24) {
        keyName = "F" + std::to_string(vk - VK_F1 + 1);
    } else if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) {
        keyName = "Num " + std::to_string(vk - VK_NUMPAD0);
    } else if (vk != 0) {
        UINT scan = ::MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
        if (scan != 0) {
            LONG lParam = static_cast<LONG>(scan << 16);
            if (mods & HOTKEYF_EXT) {
                lParam |= (1L << 24);
            }
            wchar_t nameBuf[64]{};
            if (::GetKeyNameTextW(lParam, nameBuf, static_cast<int>(std::size(nameBuf))) > 0) {
                keyName = edk::os::from_wide(nameBuf);
            }
        }
    }

    if (!keyName.empty()) {
        parts.push_back(std::move(keyName));
    }

    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) {
            out += " + ";
        }
        out += parts[i];
    }
    return out;
}

bool read_shortcut(std::string_view linkFileName, ShortcutInfo& info) {
    if (linkFileName.empty()) {
        return false;
    }

    const std::wstring linkPathW = edk::os::to_wide(linkFileName);
    if (linkPathW.empty()) {
        return false;
    }

    ComInitGuard com;
    if (!com.ok) {
        return false;
    }

    IShellLinkW* pShellLink = nullptr;
    if (FAILED(::CoCreateInstance(
            CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
            IID_IShellLinkW, reinterpret_cast<void**>(&pShellLink))) || !pShellLink) {
        return false;
    }

    bool ok = false;
    IPersistFile* pPersistFile = nullptr;
    if (SUCCEEDED(pShellLink->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&pPersistFile))) && pPersistFile) {
        if (SUCCEEDED(pPersistFile->Load(linkPathW.c_str(), STGM_READ))) {
            ok = true;
            constexpr int kBufSize = 4096;
            std::wstring buf(static_cast<std::size_t>(kBufSize), L'\0');

            // 1. 目标路径
            buf[0] = L'\0';
            if (pShellLink->GetPath(buf.data(), kBufSize, nullptr, SLGP_UNCPRIORITY) == S_OK && buf[0] != L'\0') {
                info.target = edk::os::from_wide(buf.c_str());
            } else {
                buf[0] = L'\0';
                if (pShellLink->GetPath(buf.data(), kBufSize, nullptr, SLGP_RAWPATH) == S_OK && buf[0] != L'\0') {
                    info.target = edk::os::from_wide(buf.c_str());
                }
            }

            // 2. 参数
            buf[0] = L'\0';
            if (SUCCEEDED(pShellLink->GetArguments(buf.data(), kBufSize)) && buf[0] != L'\0') {
                info.arguments = edk::os::from_wide(buf.c_str());
            }

            // 3. 启始位置（工作目录）
            buf[0] = L'\0';
            if (SUCCEEDED(pShellLink->GetWorkingDirectory(buf.data(), kBufSize)) && buf[0] != L'\0') {
                info.workDir = edk::os::from_wide(buf.c_str());
            }

            // 4. 图标（格式：文件路径,图标序号）
            buf[0] = L'\0';
            int iconIndex = 0;
            if (SUCCEEDED(pShellLink->GetIconLocation(buf.data(), kBufSize, &iconIndex))) {
                const std::string iconFile = edk::os::from_wide(buf.c_str());
                if (!iconFile.empty() || iconIndex != 0) {
                    info.icon = iconFile + "," + std::to_string(iconIndex);
                }
            }

            // 5. 运行方式（1：常规窗口；2：最小化；3：最大化）
            int rawShowCmd = SW_SHOWNORMAL;
            if (SUCCEEDED(pShellLink->GetShowCmd(&rawShowCmd))) {
                switch (rawShowCmd) {
                case SW_SHOWMAXIMIZED:
                    info.showCmd = 3;
                    break;
                case SW_SHOWMINIMIZED:
                case SW_MINIMIZE:
                case SW_SHOWMINNOACTIVE:
                case SW_FORCEMINIMIZE:
                    info.showCmd = 2;
                    break;
                default:
                    info.showCmd = 1;
                    break;
                }
            }

            // 6. 快捷键
            WORD rawHotkey = 0;
            if (SUCCEEDED(pShellLink->GetHotkey(&rawHotkey)) && rawHotkey != 0) {
                info.hotkeyCode = static_cast<std::int32_t>(rawHotkey);
                info.hotkeyText = format_win_hotkey(rawHotkey);
            }

            // 7. 备注
            buf[0] = L'\0';
            if (SUCCEEDED(pShellLink->GetDescription(buf.data(), kBufSize)) && buf[0] != L'\0') {
                info.comment = edk::os::from_wide(buf.c_str());
            }
        }
        pPersistFile->Release();
    }

    pShellLink->Release();
    return ok;
}

#elif defined(__linux__)

std::string_view trim_view(std::string_view sv) noexcept {
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front()))) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back()))) {
        sv.remove_suffix(1);
    }
    return sv;
}

void split_desktop_exec(std::string_view execLine, std::string& target, std::string& args) {
    execLine = trim_view(execLine);
    if (execLine.empty()) {
        return;
    }

    std::size_t i = 0;
    const std::size_t n = execLine.size();

    if (execLine[0] == '"' || execLine[0] == '\'') {
        const char quote = execLine[0];
        i = 1;
        while (i < n && execLine[i] != quote) {
            if (quote == '"' && execLine[i] == '\\' && i + 1 < n) {
                ++i;
            }
            target.push_back(execLine[i]);
            ++i;
        }
        if (i < n && execLine[i] == quote) {
            ++i;
        }
    } else {
        while (i < n && !std::isspace(static_cast<unsigned char>(execLine[i]))) {
            if (execLine[i] == '\\' && i + 1 < n) {
                ++i;
            }
            target.push_back(execLine[i]);
            ++i;
        }
    }

    while (i < n && std::isspace(static_cast<unsigned char>(execLine[i]))) {
        ++i;
    }
    if (i < n) {
        args = std::string(trim_view(execLine.substr(i)));
    }
}

bool read_shortcut(std::string_view linkFileName, ShortcutInfo& info) {
    if (linkFileName.empty()) {
        return false;
    }

    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path linkPath = edk::os::to_path(linkFileName);

    // 1. 支持符号链接
    if (fs::is_symlink(linkPath, ec)) {
        const fs::path rawTarget = fs::read_symlink(linkPath, ec);
        if (ec) {
            return false;
        }
        const fs::path resolved = rawTarget.is_relative()
            ? (linkPath.parent_path() / rawTarget).lexically_normal()
            : rawTarget;
        info.target = edk::os::from_path(resolved);
        info.workDir = edk::os::from_path(resolved.parent_path());
        info.showCmd = 1;
        return !info.target.empty();
    }

    // 2. 解析 XDG .desktop 文件的 [Desktop Entry] 节
    std::ifstream ifs(linkPath, std::ios::binary);
    if (!ifs.is_open()) {
        return false;
    }

    bool inDesktopEntry = false;
    bool foundDesktopEntry = false;
    std::string execVal;
    std::string urlVal;

    std::string line;
    while (std::getline(ifs, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const std::string_view sv = trim_view(line);
        if (sv.empty() || sv.front() == '#') {
            continue;
        }
        if (sv.front() == '[' && sv.back() == ']') {
            inDesktopEntry = (sv == "[Desktop Entry]");
            if (inDesktopEntry) {
                foundDesktopEntry = true;
            }
            continue;
        }
        if (!inDesktopEntry) {
            continue;
        }

        const std::size_t eq = sv.find('=');
        if (eq == std::string_view::npos) {
            continue;
        }
        const std::string_view key = trim_view(sv.substr(0, eq));
        const std::string_view val = trim_view(sv.substr(eq + 1));

        if (key == "Exec" && execVal.empty()) {
            execVal = std::string(val);
        } else if (key == "URL" && urlVal.empty()) {
            urlVal = std::string(val);
        } else if (key == "Path" && info.workDir.empty()) {
            info.workDir = std::string(val);
        } else if (key == "Icon" && info.icon.empty()) {
            info.icon = std::string(val);
        } else if (key == "Comment" && info.comment.empty()) {
            info.comment = std::string(val);
        }
    }

    if (!foundDesktopEntry) {
        return false;
    }

    if (!execVal.empty()) {
        split_desktop_exec(execVal, info.target, info.arguments);
    } else if (!urlVal.empty()) {
        info.target = urlVal;
    }
    info.showCmd = 1;
    return !info.target.empty();
}

#else

bool read_shortcut(std::string_view, ShortcutInfo&) {
    return false;
}

#endif

void implement(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    if (result) {
        *result = {};
    }
    if (!args || argc < 1) {
        if (result) {
            result->m_pText = edk::host::clone_text("");
        }
        return;
    }

    const abi::data_type_t firstType = args[0].m_dtDataType & ~abi::dt_is_var;
    if (firstType != abi::sdt_text || !args[0].m_pText || args[0].m_pText[0] == '\0') {
        if (result) {
            result->m_pText = edk::host::clone_text("");
        }
        return;
    }

    ShortcutInfo info;
    if (!read_shortcut(args[0].m_pText, info)) {
        if (result) {
            result->m_pText = edk::host::clone_text("");
        }
        return;
    }

    if (result) {
        result->m_pText = edk::host::clone_text(info.target);
    }

    set_out_text(args, argc, 1, info.target);
    set_out_text(args, argc, 2, info.arguments);
    set_out_text(args, argc, 3, info.workDir);
    set_out_text(args, argc, 4, info.icon);
    set_out_int(args, argc, 5, info.showCmd);

    if (argc > 6) {
        const abi::data_type_t hkType = args[6].m_dtDataType & ~abi::dt_is_var;
        if (hkType == abi::sdt_text) {
            set_out_text(args, argc, 6, info.hotkeyText);
        } else if (hkType == abi::sdt_int) {
            set_out_int(args, argc, 6, info.hotkeyCode);
        }
    }

    set_out_text(args, argc, 7, info.comment);
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "快捷方式文件名",
        .m_szExplain = "",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "目标",
        .m_szExplain = "",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveVar,
    },
    {
        .m_szName = "参数",
        .m_szExplain = "",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveVar,
    },
    {
        .m_szName = "启始位置",
        .m_szExplain = "",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveVar,
    },
    {
        .m_szName = "图标",
        .m_szExplain = "返回的文本格式为：图标所属文件 + , + 图标序号（0为第一个），例如：“c:\\x.exe,1”。",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveVar,
    },
    {
        .m_szName = "运行方式",
        .m_szExplain = "1：常规窗口；2：最小化；3：最大化",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveVar,
    },
    {
        .m_szName = "快捷键",
        .m_szExplain = "可以传入文本型或整数型型变量。如果为文本型，返回快捷键文本形式，如“Ctrl + Shift + Alt + A”。如果为整数型，返回一个表示该快捷键的数值（参见http://msdn.microsoft.com/en-us/library/bb774926(VS.85).aspx）。",
        .m_dtType = abi::sdt_all,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveVar,
    },
    {
        .m_szName = "备注",
        .m_szExplain = "",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取快捷方式目标",
    .m_szEgName = "GetShortCutTarget",
    .m_szExplain = "获取指定快捷方式（.lnk）的目标和参数。成功返回目标，失败返回空。只有第一个参数为输入参数，后面的其它参数均为输出参数（可省略）。",
    .m_shtCategory = 1,
    .m_wState = edk::cmd_state_cross(),
    .m_dtRetValType = abi::sdt_text,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eAPI, 41, eapi_fnGetShortCutTarget,
    implement, command)
