#include "../library.hpp"

// 命令 15「发送」

namespace {
void implement(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    edk_lib::sock_lib::cmd_sendto_udp(result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "对方信息",
        .m_szExplain = "接收方IP及端口信息",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::local_type(3),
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
    .m_szEgName = "sendto_udp",
    .m_szExplain = "向指定网络数据报发送数据",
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

EDK_DEFINE_NAMED_RAW_CMD(sock, 15, sock_elib_sendto_udp, implement, command)
