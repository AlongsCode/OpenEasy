#include "../library.hpp"

// 命令 201「构造函数」

#ifndef __E_STATIC_LIB
namespace dx_meta_201 {
constexpr abi::cmd_info command{
    .m_szName = "构造函数",
    .m_szEgName = "constructor",
    .m_szExplain = "",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | abi::CommandState::ObjectConstruct | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 201, edirectx_fn_CDXMusicCd_Constructor, dx::entry<201>, dx_meta_201::command)
