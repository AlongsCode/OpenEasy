#include "../library.hpp"

// 命令 25「测试代理服务器」

namespace {
    bool fnTestProxyServer([[maybe_unused]] std::string_view 地址, [[maybe_unused]] std::int32_t 端口) {
        return bt::test_proxy(地址, 端口);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(btdownload, 25, btdownload_fnTestProxyServer, fnTestProxyServer,
    (edk::command_desc{"测试代理服务器", "TestProxyServer",
        "测试代理服务器是否能成功连上。注：调用此方法要先调用“下载设置”命令设置代理服务器相关内容。", 1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("地址", "本参数表示要连接的IP地址，如www.dywt.com.cn。"),
    edk::arg("端口", "本参数表示要连接的端口。", abi::Raw(abi::ArgState::None), 80))
