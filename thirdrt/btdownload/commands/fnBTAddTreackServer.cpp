#include "../library.hpp"

// 命令 26「添加服务器」

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "地址",
        .m_szExplain = "本参数表示备用服务器(Tracker)的IP地址。",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "端口",
        .m_szExplain = "本参数表示要连接的端口。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 6969,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "添加服务器",
    .m_szEgName = "AddTreckerServer",
    .m_szExplain = "手动添加服务器(Tracker)。注：有些BT的Tracker服务器有备用的，并不在发布文件中，所以要有此方法。",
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

EDK_DEFINE_NAMED_RAW_CMD(btdownload, 26, btdownload_fnBTAddTreackServer,
    bt::command<26>, command)
