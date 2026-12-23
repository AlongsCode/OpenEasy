#include "../library.hpp"

// 命令 14「制做发布文件」

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "文件类型",
        .m_szExplain = "本参数表示要发布文件的类型，1表示目录，2表示文件。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 2,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
    {
        .m_szName = "名称",
        .m_szExplain = "本参数表示目录名或文件名。",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "服务器地址",
        .m_szExplain = "本参数表示Tracker服务器的地址。多个服务器之间用“;”分隔。",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "发布路径",
        .m_szExplain = "本参数表示生成的发布文件的路径。",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "块大小",
        .m_szExplain = "本参数表示每一块的大小。值可以为“块大小”数据类型中的常量值。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "注释",
        .m_szExplain = "本参数表示关于此发布文件的注释。",
        .m_dtType = abi::sdt_text,
        .m_nDefault = reinterpret_cast<std::intptr_t>(""),
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
    {
        .m_szName = "创建者",
        .m_szExplain = "如果被省略，默认为“ebit”。",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "制做发布文件",
    .m_szEgName = "MakeTorrentFile",
    .m_szExplain = "制做发布文件(Torrent文件)。返回0表示成功，-1表示参数错误，-2表示编码出错，-3表示写文件失败, -4表示计算SHA1值失败。",
    .m_shtCategory = 1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(btdownload, 14, btdownload_fnMakeTorrentFile,
    bt::command<14>, command)
