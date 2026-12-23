#include "../library.hpp"

#include <string>
#include <vector>

// 命令 13「取没有响应程序列表」

namespace {

#if defined(_WIN32)
BOOL CALLBACK enumHungWindowsProc(HWND hWnd, LPARAM lParam) {
    if (!::IsWindow(hWnd) || !::IsWindowVisible(hWnd)) {
        return TRUE;
    }

    DWORD processId = 0;
    ::GetWindowThreadProcessId(hWnd, &processId);
    if (processId == 0) {
        return TRUE;
    }

    bool active = true;
    HANDLE hProcess = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId);
    if (hProcess) {
        DWORD exitCode = 0;
        if (!::GetExitCodeProcess(hProcess, &exitCode) || exitCode != STILL_ACTIVE) {
            active = false;
        }
        ::CloseHandle(hProcess);
    } else if (::GetLastError() != ERROR_ACCESS_DENIED) {
        active = false;
    }

    if (!active || !::IsHungAppWindow(hWnd)) {
        return TRUE;
    }

    const int titleLen = ::GetWindowTextLengthW(hWnd);
    if (titleLen <= 0) {
        return TRUE;
    }

    std::wstring title(static_cast<std::size_t>(titleLen) + 1u, L'\0');
    const int copied = ::GetWindowTextW(hWnd, title.data(), titleLen + 1);
    if (copied > 0) {
        title.resize(static_cast<std::size_t>(copied));
        auto* list = reinterpret_cast<std::vector<std::string>*>(lParam);
        list->push_back(edk::os::from_wide(title));
    }
    return TRUE;
}
#endif

std::vector<std::string> fnGetHungProgramList() {
    std::vector<std::string> result;
#if defined(_WIN32)
    ::EnumWindows(enumHungWindowsProc, reinterpret_cast<LPARAM>(&result));
#endif
    return result;
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 13, eapi_fnGetHungProgramList, fnGetHungProgramList,
    (edk::command_desc{"取没有响应程序列表", "GetHungProgramList",
        "取没有响应程序列表。成功返回程序标题数组，失败返回空。", 1,
        edk::cmd_state_win_only(abi::CommandState::ReturnArray)}))
