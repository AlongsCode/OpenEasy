#include "../library.hpp"

// 命令 8「打开中断对话框」

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "父窗口句柄",
        .m_szExplain = "本参数指定打开的对话框的父窗口",
        .m_dtType = sizeof(void*) == 8 ? abi::sdt_int_ptr : abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "打开中断对话框",
    .m_szEgName = "OpenCancelMapDlg",
    .m_szExplain = "打开系统“中断网络驱动器”对话框",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(WNet, 8, wnet_fnWNetOpenCancelMapDlg,
    wnet::invoke<wnet::Command::DisconnectDialog>, command)
