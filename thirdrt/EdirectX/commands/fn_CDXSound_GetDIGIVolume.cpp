#include "../library.hpp"

// 命令 226「取数字输出音量」

#ifndef __E_STATIC_LIB
namespace dx_meta_226 {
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
    .m_szName = "取数字输出音量",
    .m_szEgName = "GetDIGIVolume",
    .m_szExplain = "取当前数字输出音量。返回100表示最大音量；0表示静音。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 226, edirectx_fn_CDXSound_GetDIGIVolume, dx::entry<226>, dx_meta_226::command)
