#include "../library.hpp"

// 命令 38「置刷新时间」

#ifndef __E_STATIC_LIB
namespace dx_meta_38 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "刷新时间",
        .m_szExplain = "刷新时间,如果本参数为0，则说明设备不需要刷新。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置刷新时间",
    .m_szEgName = "RefreshTime",
    .m_szExplain = "多长时间刷新一次输入设备的状态。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 38, edirectx_fnCDXInputSetRefreshTime, dx::entry<38>, dx_meta_38::command)
