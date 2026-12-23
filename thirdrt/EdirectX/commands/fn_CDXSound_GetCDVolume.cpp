#include "../library.hpp"

// 命令 227「取CD输出音量」

#ifndef __E_STATIC_LIB
namespace dx_meta_227 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "声道",
        .m_szExplain = "为以下两个常量值之一：0、#声音常量.左声道；1、#声音常量.右声道。默认值为0。",
        .m_dtType = abi::sdt_byte,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取CD输出音量",
    .m_szEgName = "GetCDVolume",
    .m_szExplain = "取当前CD输出音量。返回100表示最大音量；0表示静音；-1表示取音量失败。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 227, edirectx_fn_CDXSound_GetCDVolume, dx::entry<227>, dx_meta_227::command)
