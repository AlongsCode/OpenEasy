#include "../components.hpp"

// 命令 25「取操作接口」

namespace {
void implement(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    support_components::execute(25, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "图形索引",
        .m_szExplain = "只能指定当前文档中的图形索引",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveAllType,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取操作接口",
    .m_szEgName = "GetFigureInterface",
    .m_szExplain = "通过本方法所返回的接口对象，可获取或设置图形的属性，或进行其它操作。通过该接口修改了图形属性后，必要时可调用“刷新显示()”方法刷新界面显示。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::local_type(5),
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(Figures, 25, figures_fn_vgc_GetComs,
    implement, command)
