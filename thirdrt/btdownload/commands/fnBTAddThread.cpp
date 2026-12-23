#include "../library.hpp"

// 命令 6「增加连接」

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "地址",
        .m_szExplain = "本参数表示要连接的IP地址，如果本参数为空则自动选择。",
        .m_dtType = abi::sdt_text,
        .m_nDefault = reinterpret_cast<std::intptr_t>(""),
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
    {
        .m_szName = "端口号",
        .m_szExplain = "本参数表示端口号。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "增加连接",
    .m_szEgName = "AddConnect",
    .m_szExplain = "增加一个连接。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(btdownload, 6, btdownload_fnBTAddThread,
    bt::command<6>, command)
