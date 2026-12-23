#include "../library.hpp"

// 命令 199「继续」

#ifndef __E_STATIC_LIB
namespace dx_meta_199 {
constexpr abi::cmd_info command{
    .m_szName = "继续",
    .m_szEgName = "Resume",
    .m_szExplain = "继续播放当前被暂停的MIDI文件。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 199, edirectx_fn_CDXMusic_Resume, dx::entry<199>, dx_meta_199::command)
