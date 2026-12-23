#include "../library.hpp"

// 命令 244「打开3D模式」

#ifndef __E_STATIC_LIB
namespace dx_meta_244 {
constexpr abi::cmd_info command{
    .m_szName = "打开3D模式",
    .m_szEgName = "Enable3D",
    .m_szExplain = "",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 244, edirectx_fn_CDXSoundBuffer_Enable3D, dx::entry<244>, dx_meta_244::command)
