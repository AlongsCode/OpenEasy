#include "../library.hpp"

// 命令 46「取键状态」

#ifndef __E_STATIC_LIB
namespace dx_meta_46 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "键值",
        .m_szExplain = "要测试的键值",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取键状态",
    .m_szEgName = "GetKeyState",
    .m_szExplain = "获取给定一个键的状态。返回0表示无状态，1表示此键被放开, 2表示此键被第一次被按下, 3表示此键一直按着。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 46, edirectx_fnCDXInputGetKeyState, dx::entry<46>, dx_meta_46::command)
