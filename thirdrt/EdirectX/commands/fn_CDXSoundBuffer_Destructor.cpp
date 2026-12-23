#include "../library.hpp"

// 命令 229「析构函数」

#ifndef __E_STATIC_LIB
namespace dx_meta_229 {
constexpr abi::cmd_info command{
    .m_szName = "析构函数",
    .m_szEgName = "destructor",
    .m_szExplain = "",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | abi::CommandState::ObjectFree | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 229, edirectx_fn_CDXSoundBuffer_Destructor, dx::entry<229>, dx_meta_229::command)
