#include "../library.hpp"

// 命令 13「分析发布文件」

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "发布文件名",
        .m_szExplain = "本参数表示指定发布文件名(Torrent)。",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "分析发布文件",
    .m_szEgName = "AnalyseTorrentFile",
    .m_szExplain = "分析发布文件(Torrent文件)，取到其中的信息。",
    .m_shtCategory = 1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::local_type(4),
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(btdownload, 13, btdownload_fnAnalyseTorrentFile,
    bt::command<13>, command)
