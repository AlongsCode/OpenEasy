#include "../library.hpp"

// 命令 20「下载设置」

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "下载设置信息",
        .m_szExplain = "本参数表示下载的参数信息。",
        .m_dtType = abi::local_type(6),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "下载设置",
    .m_szEgName = "DownloadSet",
    .m_szExplain = "进行一些基本的全局的参数设置。",
    .m_shtCategory = 1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(btdownload, 20, btdownload_fnDownloadGlobeSet,
    bt::command<20>, command)
