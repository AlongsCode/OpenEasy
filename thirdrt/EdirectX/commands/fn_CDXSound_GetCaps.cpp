#include "../library.hpp"

// 命令 215「取设备性能」

#ifndef __E_STATIC_LIB
namespace dx_meta_215 {
constexpr abi::cmd_info command{
    .m_szName = "取设备性能",
    .m_szEgName = "GetCaps",
    .m_szExplain = "取声音硬件的设备性能。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 215, edirectx_fn_CDXSound_GetCaps, dx::entry<215>, dx_meta_215::command)
