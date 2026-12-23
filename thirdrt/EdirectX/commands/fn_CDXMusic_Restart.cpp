#include "../library.hpp"

// 命令 200「重新播放」

#ifndef __E_STATIC_LIB
namespace dx_meta_200 {
constexpr abi::cmd_info command{
    .m_szName = "重新播放",
    .m_szEgName = "Restart",
    .m_szExplain = "重新播放MIDI文件。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 200, edirectx_fn_CDXMusic_Restart, dx::entry<200>, dx_meta_200::command)
