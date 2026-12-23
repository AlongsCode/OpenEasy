#include "../library.hpp"

#include <cstdint>
#include <optional>
#include <string>

#if defined(_WIN32)
#include <shellapi.h>
#endif

// 命令 55「打开特殊系统窗口」

namespace {

#if defined(_WIN32)

bool system32_file_exists(const wchar_t* fileName) {
    const UINT len = ::GetSystemDirectoryW(nullptr, 0);
    if (len == 0) {
        return false;
    }
    std::wstring path(len, L'\0');
    const UINT written = ::GetSystemDirectoryW(path.data(), len);
    if (written == 0 || written >= len) {
        return false;
    }
    path.resize(written);
    if (!path.empty() && path.back() != L'\\') {
        path.push_back(L'\\');
    }
    path += fileName;
    const DWORD attrs = ::GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool shell_open_w(const wchar_t* file, const wchar_t* params = nullptr) noexcept {
    const auto res = reinterpret_cast<std::intptr_t>(
        ::ShellExecuteW(nullptr, L"open", file, params, nullptr, SW_SHOWNORMAL));
    return res > 32;
}

std::wstring query_reg_sz(HKEY root, const wchar_t* subKey, const wchar_t* valueName) {
    DWORD cbData = 0;
    if (::RegGetValueW(
            root, subKey, valueName, RRF_RT_REG_SZ, nullptr, nullptr, &cbData) != ERROR_SUCCESS ||
        cbData < sizeof(wchar_t)) {
        return {};
    }
    const std::size_t wcharCount = (static_cast<std::size_t>(cbData) + sizeof(wchar_t) - 1) / sizeof(wchar_t);
    std::wstring buf(wcharCount, L'\0');
    DWORD bufBytes = static_cast<DWORD>(buf.size() * sizeof(wchar_t));
    if (::RegGetValueW(
            root, subKey, valueName, RRF_RT_REG_SZ, nullptr, buf.data(), &bufBytes) != ERROR_SUCCESS) {
        return {};
    }
    buf.resize(bufBytes / sizeof(wchar_t));
    while (!buf.empty() && buf.back() == L'\0') {
        buf.pop_back();
    }
    return buf;
}

void open_sys_info_dlg() {
    if (shell_open_w(L"msinfo32.exe")) {
        return;
    }
    std::wstring path = query_reg_sz(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Shared Tools\\MSInfo", L"Path");
    if (!path.empty() && shell_open_w(path.c_str())) {
        return;
    }
    std::wstring dir = query_reg_sz(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Shared Tools Location", L"MSInfo");
    if (!dir.empty()) {
        if (dir.back() != L'\\') {
            dir.push_back(L'\\');
        }
        dir += L"MSInfo32.exe";
        shell_open_w(dir.c_str());
    }
}

#endif

void fnOpenSysWindow(std::int32_t windowType, std::optional<std::int32_t> pageIndex) {
#if defined(_WIN32)
    const std::int32_t page = (pageIndex.has_value() && *pageIndex > 0) ? *pageIndex : 0;
    const std::wstring pageStr = std::to_wstring(page);

    switch (windowType) {
    case 0:
        // 控制面板
        shell_open_w(L"control.exe");
        break;
    case 1: {
        // 系统属性
        const std::wstring args = L"sysdm.cpl,," + pageStr;
        shell_open_w(L"control.exe", args.c_str());
        break;
    }
    case 2: {
        // 显示属性
        const std::wstring args = L"desk.cpl,," + pageStr;
        shell_open_w(L"control.exe", args.c_str());
        break;
    }
    case 3: {
        // 辅助功能选项
        if (system32_file_exists(L"access.cpl")) {
            const std::wstring args = L"access.cpl,," + pageStr;
            shell_open_w(L"control.exe", args.c_str());
        } else {
            shell_open_w(L"control.exe", L"/name Microsoft.EaseOfAccessCenter");
        }
        break;
    }
    case 4:
        // 添加打印机向导
        shell_open_w(L"rundll32.exe", L"shell32.dll,SHHelpShortcuts_RunDLL AddPrinter");
        break;
    case 5: {
        // 添加或删除程序
        const std::wstring args = L"appwiz.cpl,," + pageStr;
        shell_open_w(L"control.exe", args.c_str());
        break;
    }
    case 6: {
        // 日期和时间属性
        const std::wstring args = L"timedate.cpl,," + pageStr;
        shell_open_w(L"control.exe", args.c_str());
        break;
    }
    case 7:
        // 字体文件夹
        shell_open_w(L"rundll32.exe", L"shell32.dll,SHHelpShortcuts_RunDLL FontsFolder");
        break;
    case 8: {
        // 游戏控制器
        const std::wstring args = L"joy.cpl,," + pageStr;
        shell_open_w(L"control.exe", args.c_str());
        break;
    }
    case 9: {
        // 鼠标属性
        const std::wstring args = L"main.cpl @0," + pageStr;
        shell_open_w(L"control.exe", args.c_str());
        break;
    }
    case 10: {
        // 键盘属性
        const std::wstring args = L"main.cpl @1," + pageStr;
        shell_open_w(L"control.exe", args.c_str());
        break;
    }
    case 11: {
        // 声音和音频属性
        const std::wstring args = L"mmsys.cpl,," + pageStr;
        shell_open_w(L"control.exe", args.c_str());
        break;
    }
    case 12:
        // ODBC数据源管理器
        if (system32_file_exists(L"odbccp32.cpl")) {
            shell_open_w(L"control.exe", L"odbccp32.cpl");
        } else {
            shell_open_w(L"odbcad32.exe");
        }
        break;
    case 13:
        // 电源选项属性
        shell_open_w(L"control.exe", L"powercfg.cpl");
        break;
    case 14: {
        // 区域和语言选项
        const std::wstring args = L"intl.cpl,," + pageStr;
        shell_open_w(L"control.exe", args.c_str());
        break;
    }
    case 15: {
        // 互联网属性
        const std::wstring args = L"inetcpl.cpl,," + pageStr;
        shell_open_w(L"control.exe", args.c_str());
        break;
    }
    case 16:
        // 用户帐号
        shell_open_w(L"rundll32.exe", L"netplwiz.dll,UsersRunDll");
        break;
    case 17:
        // 系统信息对话框
        open_sys_info_dlg();
        break;
    default:
        break;
    }
#else
    (void)windowType;
    (void)pageIndex;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 55, eapi_fnOpenSysWindow, fnOpenSysWindow,
    (edk::command_desc{"打开特殊系统窗口", "OpenSysWindow",
        "打开特殊的系统窗口，如控制面板。", 3, edk::cmd_state_win_only()}),
    edk::arg("窗口类型", "系统窗口类型，为以下常量值之一：0、#接口常量.控制面板；1、#接口常量.系统属性；2、#接口常量.显示属性；3、#接口常量.辅助功能选项；4、#接口常量.添加打印机向导；5、#接口常量.添加或删除程序；6、#接口常量.日期和时间属性；7、#接口常量.字体文件夹；8、#接口常量.游戏控制器；9、#接口常量.鼠标属性；10、#接口常量.键盘属性；11、#接口常量.声音和音频属性；12、#接口常量.ODBC数据源管理器；13、#接口常量.电源选项属性；14、#接口常量.区域和语言选项；15、#接口常量.互联网属性；16、#接口常量.用户帐号；17、#接口常量.系统信息对话框。"),
    edk::arg("属性页序号", "当有多个属性页时，表示要打开属性页的序号（从0开始）。"))
