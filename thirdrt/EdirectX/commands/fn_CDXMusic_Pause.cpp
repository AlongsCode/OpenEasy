#include "../library.hpp"

// 命令 198「暂停」

#ifndef __E_STATIC_LIB
namespace dx_meta_198 {
constexpr abi::cmd_info command{
    .m_szName = "暂停",
    .m_szEgName = "Pause",
    .m_szExplain = "暂停当前播放的MIDI文件。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 198, edirectx_fn_CDXMusic_Pause, dx::entry<198>, dx_meta_198::command)
