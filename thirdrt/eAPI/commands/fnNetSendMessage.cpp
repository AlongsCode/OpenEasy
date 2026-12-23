#include "../library.hpp"

#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

// 命令 80「发送局域网消息」

namespace {

bool fnNetSendMessage(
    [[maybe_unused]] std::optional<std::string_view> 发送目标,
    [[maybe_unused]] std::string_view 消息,
    [[maybe_unused]] std::optional<std::int32_t> 目标类型) {
#if defined(_WIN32)
    using PFN_NetMessageBufferSend = DWORD(WINAPI*)(
        LPCWSTR servername,
        LPCWSTR msgname,
        LPCWSTR fromname,
        LPBYTE buf,
        DWORD buflen);

    const std::int32_t targetType = 目标类型.value_or(0);
    std::wstring msgName;

    if (targetType == 2) {
        // #接口常量.广播
        msgName = L"*";
    } else if (发送目标.has_value() && !发送目标->empty()) {
        msgName = edk::os::to_wide(*发送目标);
    } else if (targetType == 1) {
        // #接口常量.工作组 (empty -> broadcast)
        msgName = L"*";
    } else {
        // #接口常量.计算机 (empty -> local computer)
        wchar_t compBuf[MAX_COMPUTERNAME_LENGTH + 1] = {};
        DWORD compLen = MAX_COMPUTERNAME_LENGTH + 1;
        if (::GetComputerNameW(compBuf, &compLen) && compLen > 0) {
            msgName.assign(compBuf, compLen);
        }
    }

    if (msgName.empty()) {
        return false;
    }

    std::wstring msgW = edk::os::to_wide(消息);
    const std::size_t byteLen = msgW.size() * sizeof(wchar_t);
    if (byteLen > static_cast<std::size_t>((std::numeric_limits<DWORD>::max)())) {
        return false;
    }

    HMODULE hNetApi = ::GetModuleHandleW(L"netapi32.dll");
    bool loadedHere = false;
    if (!hNetApi) {
        hNetApi = ::LoadLibraryW(L"netapi32.dll");
        loadedHere = (hNetApi != nullptr);
    }
    if (!hNetApi) {
        return false;
    }

    const auto pfnSend = reinterpret_cast<PFN_NetMessageBufferSend>(
        ::GetProcAddress(hNetApi, "NetMessageBufferSend"));

    bool ok = false;
    if (pfnSend) {
        const DWORD status = pfnSend(
            nullptr,
            msgName.c_str(),
            nullptr,
            msgW.empty() ? nullptr : reinterpret_cast<LPBYTE>(msgW.data()),
            static_cast<DWORD>(byteLen));
        ok = (status == 0); // NERR_Success
    }

    if (loadedHere) {
        ::FreeLibrary(hNetApi);
    }
    return ok;
#else
    return false;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 80, eapi_fnNetSendMessage, fnNetSendMessage,
    (edk::command_desc{"发送局域网消息", "NetSendMessage",
        "发送消息到指定的机器（即Windows信使服务，只有启动了Messenger服务的机器才能收到该命令发送的消息）。成功返回真；失败返回假。", 2,
        edk::cmd_state_win_only()}),
    edk::arg("发送目标", "将要接收消息的目标机器，可以为机器名、IP地址、工作组名（具体由目标类型决定）"),
    edk::arg("消息", "将要发送的消息文本。"),
    edk::arg("目标类型", "指定发送目标的类型。为以下常量值之一：0、#接口常量.计算机；1、#接口常量.工作组；2、#接口常量.广播。"))
