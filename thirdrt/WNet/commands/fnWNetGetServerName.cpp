#include "../library.hpp"

// 命令 3「取所有主机名」

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "取得的主机名",
        .m_szExplain = "命令执行完毕后本变量数组中依次存放取得的主机名",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVarArray,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取所有主机名",
    .m_szEgName = "GetServerName",
    .m_szExplain = "取出 Windows 网络提供程序当前可见的主机名称。返回取得的主机个数",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(WNet, 3, wnet_fnWNetGetServerName,
    wnet::invoke<wnet::Command::Servers>, command)
