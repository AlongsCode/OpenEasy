#include "../library.hpp"

// 命令 241「是否正在播放」

#ifndef __E_STATIC_LIB
namespace dx_meta_241 {
constexpr abi::cmd_info command{
    .m_szName = "是否正在播放",
    .m_szEgName = "Playing",
    .m_szExplain = "检查是否正在播放Wave文件。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 241, edirectx_fn_CDXSoundBuffer_Playing, dx::entry<241>, dx_meta_241::command)
