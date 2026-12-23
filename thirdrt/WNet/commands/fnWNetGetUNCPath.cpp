#include "../library.hpp"

// 命令 10「取资源路径」

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "网络驱动器路径",
        .m_szExplain = "",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "取得的资源路径",
        .m_szExplain = "",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
    {
        .m_szName = "取得的连接名称",
        .m_szExplain = "",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveVar,
    },
    {
        .m_szName = "取得的相对路径",
        .m_szExplain = "",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取资源路径",
    .m_szEgName = "GetUNCPath",
    .m_szExplain = "取得指定的网络驱动器的路径所对应的局域网资源路径、连接名称和相对路径。比如将“\\\\Prog5\\共享测试”映射到了驱动器“X:”，那么“X:\\易语言教程.doc”所对应的资源路径为“\\\\Prog5\\共享测试\\易语言教程.doc”，连接名称为“\\\\Prog5\\共享测试”，相对路径为“\\易语言教程.doc”",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(WNet, 10, wnet_fnWNetGetUNCPath,
    wnet::invoke<wnet::Command::Universal>, command)
