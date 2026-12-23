#include "../library.hpp"

// 命令 35「选择输入设备」

#ifndef __E_STATIC_LIB
namespace dx_meta_35 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "鼠标",
        .m_szExplain = "是否选择鼠标",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "键盘",
        .m_szExplain = "是否选择键盘",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "控制器",
        .m_szExplain = "是否选择控制器",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "选择输入设备",
    .m_szEgName = "SetActiveDevices",
    .m_szExplain = "选择你需要的输入设备,包括键盘，鼠标和控制器, 如果要选择设备需要在窗口的“被激活”事件中调用此函数，如果要取消设备选择需要在窗口的“被取消激活”事件中调用此函数。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 35, edirectx_fnCDXInputSetActiveDevices, dx::entry<35>, dx_meta_35::command)
