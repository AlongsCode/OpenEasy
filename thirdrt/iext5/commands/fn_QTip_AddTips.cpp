#include "arguments.hpp"
#include "../units/html.hpp"

// 命令 24「批量关联组件」

namespace {
void implement(abi::mdata_inf *result, int argc, abi::mdata_inf *args) {
    using namespace iext5;
    Arguments a{args, argc};
    auto tip = a.unit<Tip>();
    if (!tip)
        return;
    bool success = true;
    for (int i = 1; i < argc; ++i) {
        if (!a.has(i))
            continue;
        if ((args[i].m_dtDataType & abi::dt_is_ary) != 0) {
            edk::array_view<abi::munit> units(args[i].m_pAryData);
            for (size_t j = 0; j < units.size(); ++j) {
                const auto &u = units[j];
                success = tip->bind(window_of(edk::host::notify(abi::NotifySys::NrsGetAndCheckUnitPtr, u.form_id,
                                                                u.unit_id)),
                                    {}) &&
                          success;
            }
        } else
            success = tip->bind(a.hwnd(i), {}) && success;
    }
    result->m_bool = success;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "窗口组件",
        .m_szExplain = "目前已知不支持“分组框”组件。",
        .m_dtType = abi::sdt_all,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveAllType,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "批量关联组件",
    .m_szEgName = "AssociateWindows",
    .m_szExplain = "将多个窗口组件关联到气球提示框控件上。当被关联的窗口组件需要弹出提示窗口之前，会触发“提示框即"
                   "将弹出”事件，用户可在此事件中指定提示文本（如果不指定提示文本，提示框不会弹出）。本方法主要用"
                   "于需要动态指定提示文本的情形。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::AllowAppendNewArg | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext5, 24, iext5_fn_QTip_AddTips, iext5::run_command<&implement>, command)
