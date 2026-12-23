#include "../library.hpp"

// 命令 4「发送」

namespace {
void implement(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    edk_lib::sock_lib::cmd_send_server(result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "客户端句柄",
        .m_szExplain = "通过“网络服务器.监听()”得到的客户端句柄",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "数据",
        .m_szExplain = "准备发送的数据",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_all,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "等待时间",
        .m_szExplain = "等待连接的时间范围 0 无限等待，-1 不等待 其它 具体等待时间（毫秒）",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "发送",
    .m_szEgName = "send_server",
    .m_szExplain = "向指定客户端发送数据",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(sock, 4, sock_elib_send_server, implement, command)
