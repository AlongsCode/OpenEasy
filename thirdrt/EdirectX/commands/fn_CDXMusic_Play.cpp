#include "../library.hpp"

// 命令 196「播放」

#ifndef __E_STATIC_LIB
namespace dx_meta_196 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "MIDI文件名",
        .m_szExplain = "指定要播放的MIDI文件名。",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "播放",
    .m_szEgName = "Play",
    .m_szExplain = "播放指定的MIDI文件。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 196, edirectx_fn_CDXMusic_Play, dx::entry<196>, dx_meta_196::command)
