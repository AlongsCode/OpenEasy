#include "../library.hpp"

// 命令 3「接收」

namespace {
void implement(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    edk_lib::sock_lib::cmd_recv_server(result, argc, args);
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
        .m_szName = "等待时间",
        .m_szExplain = "等待连接的时间范围 0 无限等待，-1 不等待 其它 具体等待时间（毫秒）",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "是否成功",
        .m_szExplain = "如果提供本参数，在接收数据成功的情况下，其值将被改写为真；在接收数据失败的情况下（如尚未连接或连接已断开或其它未知原因），其值将被改写为假。",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "接收",
    .m_szEgName = "recv_server",
    .m_szExplain = "接收来自客户端的数据，每次接受的最大长度为20480个字节。如果出错，将向第三个参数写入假，并返回空字节集。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bin,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(sock, 3, sock_elib_recv_server, implement, command)
