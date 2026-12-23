#include "../library.hpp"

// 命令 216「置主声音缓冲区格式」

#ifndef __E_STATIC_LIB
namespace dx_meta_216 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "频率",
        .m_szExplain = "声音频率。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "是否16位",
        .m_szExplain = "默认值为真。",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "是否立体声",
        .m_szExplain = "默认值为真。",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置主声音缓冲区格式",
    .m_szEgName = "SetFormat",
    .m_szExplain = "设置主声道缓冲区格式，必须在独占模式下进行此操作。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 216, edirectx_fn_CDXSound_SetFormat, dx::entry<216>, dx_meta_216::command)
