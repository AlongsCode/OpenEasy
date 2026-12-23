#include "../library.hpp"

// 命令 2「取共享资源」

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "欲取的资源类型",
        .m_szExplain = "本参数指定欲取出的资源的类型。该参数可以为“资源类型”枚举常量集合中的一个常量值",
        .m_dtType = abi::local_type(1),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
    {
        .m_szName = "取得的资源",
        .m_szExplain = "命令执行完毕后本变量数组中依次存放取得的资源的路径",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVarArray,
    },
    {
        .m_szName = "取得的资源类型",
        .m_szExplain = "命令执行完毕后本变量数组中依次存放取得的资源的类型，并与取得的资源路径一一对应。该数组成员值可以为以下常量之一：“#资源类型.共享文件夹”或“#资源类型.共享打印机”",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveVarArray,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取共享资源",
    .m_szEgName = "GetSharedRes",
    .m_szExplain = "取出当前局域网中指定类型的共享资源（包括共享文件夹和共享打印机）的路径。返回取得的资源个数",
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

EDK_DEFINE_NAMED_RAW_CMD(WNet, 2, wnet_fnWNetGetSharedRes,
    wnet::invoke<wnet::Command::Shared>, command)
