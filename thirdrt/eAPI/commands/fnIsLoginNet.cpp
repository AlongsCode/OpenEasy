#include "../library.hpp"

// 命令 53「是否登入网络」

namespace {

bool fnIsLoginNet() {
#if defined(_WIN32)
    return (::GetSystemMetrics(SM_NETWORK) & 1) != 0;
#else
    return false;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 53, eapi_fnIsLoginNet, fnIsLoginNet,
    (edk::command_desc{"是否登入网络", "IsLoginNet",
        "检测机器是否登入网络（是否存在网络，\"if a network is present\"，参见MSDN中对GetSystemMetrics()参数SM_NETWORK的说明）。成功返回真；失败返回假。实际使用中发现，即使拔掉网线，本命令也返回真。推荐使用“是否与互联网连接()”检测网络是否可用。", 2,
        edk::cmd_state_always_hidden()}))
