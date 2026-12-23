#include "../library.hpp"

// 命令 7「打开映射对话框」

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "网络路径初始值",
        .m_szExplain = "本参数指定出现在“映射网络驱动器”对话框中网络路径编辑框中的初始值",
        .m_dtType = abi::sdt_text,
        .m_nDefault = reinterpret_cast<std::intptr_t>(""),
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
    {
        .m_szName = "网络路径可否输入",
        .m_szExplain = "本参数指定对话框中的网络路径编辑框是否可用",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 1,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
    {
        .m_szName = "重新连接是否可选",
        .m_szExplain = "本参数指定对话框中“登录时重新连接”复选框是否可用",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 1,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
    {
        .m_szName = "是否自动连接",
        .m_szExplain = "本参数指定对话框中“登录时重新连接”复选框是否被选中",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 1,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
    {
        .m_szName = "父窗口句柄",
        .m_szExplain = "本参数指定打开的对话框的父窗口",
        .m_dtType = sizeof(void*) == 8 ? abi::sdt_int_ptr : abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "打开映射对话框",
    .m_szEgName = "OpenMapDlg",
    .m_szExplain = "打开系统“映射网络驱动器”对话框。如果通过该对话框成功映射了一个网络驱动器，返回该驱动器的名称，否则返回空文本",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_text,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(WNet, 7, wnet_fnWNetOpenMapDlg,
    wnet::invoke<wnet::Command::MapDialog>, command)
