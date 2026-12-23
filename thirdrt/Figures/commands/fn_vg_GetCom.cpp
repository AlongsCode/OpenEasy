#include "../components.hpp"

// 命令 40「取图形接口」

namespace {
void implement(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    support_components::execute(40, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取图形接口",
    .m_szEgName = "GetFigureInterface",
    .m_szExplain = "通过本方法所返回的接口对象，可以获取或设置图形属性。通过该接口修改图形的属性后，必要时可调用“刷新显示()”方法刷新界面显示。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::local_type(5),
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(Figures, 40, figures_fn_vg_GetCom,
    implement, command)
