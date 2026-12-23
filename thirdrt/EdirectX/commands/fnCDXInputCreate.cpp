#include "../library.hpp"

// 命令 14「初始化」

#ifndef __E_STATIC_LIB
namespace dx_meta_14 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "窗口句柄",
        .m_szExplain = "要获取输入设备的窗口句柄。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "初始化",
    .m_szEgName = "Create",
    .m_szExplain = "初始化输入设备。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 14, edirectx_fnCDXInputCreate, dx::entry<14>, dx_meta_14::command)
