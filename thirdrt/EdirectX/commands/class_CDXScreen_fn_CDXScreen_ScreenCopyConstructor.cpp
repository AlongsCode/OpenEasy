#include "../library.hpp"

// 命令 102「屏幕拷贝构造函数」

#ifndef __E_STATIC_LIB
namespace dx_meta_102 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "屏幕",
        .m_szExplain = "",
        .m_dtType = abi::local_type(6),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "屏幕拷贝构造函数",
    .m_szEgName = "ScreenCopyContruct",
    .m_szExplain = "默认调用",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | abi::CommandState::ObjectCopy | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 102, edirectx_fn_CDXScreen_ScreenCopyConstructor, dx::entry<102>, dx_meta_102::command)
