#include "../library.hpp"

// 命令 210「读取CD」

#ifndef __E_STATIC_LIB
namespace dx_meta_210 {
constexpr abi::cmd_info command{
    .m_szName = "读取CD",
    .m_szEgName = "Read",
    .m_szExplain = "读取CD数据。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 210, edirectx_fn_CDXMusicCd_Read, dx::entry<210>, dx_meta_210::command)
