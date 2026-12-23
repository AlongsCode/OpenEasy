#include "../library.hpp"

// 命令 178「取透明掩体」

#ifndef __E_STATIC_LIB
namespace dx_meta_178 {
constexpr abi::cmd_info command{
    .m_szName = "取透明掩体",
    .m_szEgName = "GetAlphaMaskPointer",
    .m_szExplain = "取当前页面的透明掩体",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::ReturnArray | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_byte,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 178, edirectx_fn_CDXSurface_GetAlphaMaskPointer, dx::entry<178>, dx_meta_178::command)
