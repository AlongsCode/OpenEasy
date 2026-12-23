#include "../components.hpp"

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "接收拖放控件句柄",
        .m_szExplain = "接收拖放控件句柄",
        .m_dtType = support_components::window_handle_type,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "注册拖放控件",
    .m_szEgName = "RegisterDropTarget",
    .m_szExplain = "注册一个控件，使其可以接收拖放，成功返回真，失败返回假",
    .m_shtCategory = -1,
    .m_wState = abi::cmd_os(abi::OsFlag::Windows),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(edroptarget, 0, edroptarget_fnRegisterDropTarget,
    support_components::register_drop_target, command)
