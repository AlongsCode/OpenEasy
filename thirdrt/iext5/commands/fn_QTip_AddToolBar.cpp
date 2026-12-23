#include "arguments.hpp"
#include "../units/html.hpp"

// 命令 21「关联工具条」

namespace {
void implement(abi::mdata_inf *result, int argc, abi::mdata_inf *args) {
    using namespace iext5;
    Arguments a{args, argc};
    auto tip = a.unit<Tip>();
    if (!tip)
        return;
    Tip::Binding binding{};
    binding.toolbar = true;
    result->m_bool = tip->bind(a.hwnd(1), std::move(binding));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "工具条",
        .m_szExplain = "",
        .m_dtType = abi::sdt_all,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "关联工具条",
    .m_szEgName = "AssociateToolBar",
    .m_szExplain = "将信息提示框关联到“工具条”控件上，当鼠标移动到工具条按钮方上时，信息框会自动弹出。信息框中的提"
                   "示文本将自动使用在“工具条”控件的“工具条按钮”属性中设置的“动态提示”文本。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext5, 21, iext5_fn_QTip_AddToolBar, iext5::run_command<&implement>, command)
