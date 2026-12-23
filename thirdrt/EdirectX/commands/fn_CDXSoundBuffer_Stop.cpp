#include "../library.hpp"

// 命令 234「停止」

#ifndef __E_STATIC_LIB
namespace dx_meta_234 {
constexpr abi::cmd_info command{
    .m_szName = "停止",
    .m_szEgName = "Stop",
    .m_szExplain = "停止播放Wave文件。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 234, edirectx_fn_CDXSoundBuffer_Stop, dx::entry<234>, dx_meta_234::command)
