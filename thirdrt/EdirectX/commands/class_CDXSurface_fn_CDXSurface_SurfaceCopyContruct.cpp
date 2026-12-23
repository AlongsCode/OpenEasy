#include "../library.hpp"

// 命令 109「页面拷贝构造函数」

#ifndef __E_STATIC_LIB
namespace dx_meta_109 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "源页面",
        .m_szExplain = "不复制,只是做一个备份",
        .m_dtType = abi::local_type(10),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "页面拷贝构造函数",
    .m_szEgName = "SurfaceCopyContruct",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 109, edirectx_fn_CDXSurface_SurfaceCopyContruct, dx::entry<109>, dx_meta_109::command)
