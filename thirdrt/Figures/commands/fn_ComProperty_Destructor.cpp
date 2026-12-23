#include "../components.hpp"

// 命令 62「析构函数」

namespace {
void implement(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    support_components::execute(62, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "析构函数",
    .m_szEgName = "Destructor",
    .m_szExplain = "",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | abi::CommandState::ObjectFree | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(Figures, 62, figures_fn_ComProperty_Destructor,
    implement, command)
