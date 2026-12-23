#include "../library.hpp"

// 命令 230「载入Wave文件」

#ifndef __E_STATIC_LIB
namespace dx_meta_230 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "声音句柄",
        .m_szExplain = "DirectSound对象句柄。",
        .m_dtType = abi::local_type(7),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "Wave文件名",
        .m_szExplain = "要播放的Wave文件名。",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "声音缓冲数量",
        .m_szExplain = "声音缓冲创建的数量。默认值为1。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "载入Wave文件",
    .m_szEgName = "Load",
    .m_szExplain = "载入要播放的Wave文件。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 230, edirectx_fn_CDXSoundBuffer_Load, dx::entry<230>, dx_meta_230::command)
