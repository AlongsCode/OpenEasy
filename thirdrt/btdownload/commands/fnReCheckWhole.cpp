#include "../library.hpp"

// 命令 22「重新检查完整性」

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "发布文件名",
        .m_szExplain = "本参数表示要检查的发布文件名(torrent)。",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "本地文件路径",
        .m_szExplain = "本参数表示被下载文件的本地保存路径。",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "本地文件名",
        .m_szExplain = "本参数表示被下载文件的本地文件名，如本参数为空则用发布文件中默认的文件名。",
        .m_dtType = abi::sdt_text,
        .m_nDefault = reinterpret_cast<std::intptr_t>(""),
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
    {
        .m_szName = "百分比",
        .m_szExplain = "本参数传回下载了百分之几。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
    {
        .m_szName = "字节数",
        .m_szExplain = "本参数传回已写入硬盘的字节数。",
        .m_dtType = abi::sdt_int64,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
    {
        .m_szName = "任务内容",
        .m_szExplain = "本参数传回任务内容，可用作传入“增加新任务”方法的参数中，以避免效验文件。",
        .m_dtType = abi::sdt_bin,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
    {
        .m_szName = "日志",
        .m_szExplain = "本参数表示检查进度的日志回调函数，详见“其它日志”数据类型的“检查完整性中”成员。",
        .m_dtType = abi::sdt_sub_ptr,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "重新检查完整性",
    .m_szEgName = "ReChcekWhole",
    .m_szExplain = "重新检查下载后文件的完整性。",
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

EDK_DEFINE_NAMED_RAW_CMD(btdownload, 22, btdownload_fnReCheckWhole,
    bt::command<22>, command)
