#include "../units/arguments.hpp"

// 命令 33「加入组件」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext3;
    Arguments a{args, argc};
    auto u = a.unit<Tabs>();
    if (!u)
        return;
    // 此旧命令在原库中固定返回假。
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "欲加入的组件",
        .m_szExplain = "",
        .m_dtType = abi::sdt_all,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "横向位置",
        .m_szExplain = "指定组件插入后相对在页面区的横向位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
    {
        .m_szName = "纵向位置",
        .m_szExplain = "指定组件插入后相对在页面区的纵向位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
    {
        .m_szName = "子夹索引",
        .m_szExplain = "指定欲加入组件的子夹。子夹索引从0开始。如果本参数省略，将在当前选中子夹中加入组件。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "加入组件",
    .m_szEgName = "AddChild",
    .m_szExplain = "将组件加入到指定子夹中。本命令不再使用，因为内部实现已改动，各子夹不再是一个独立的窗口了。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext3, 33, iext3_fn_PageCtrl_AddChild, iext3::run_command<&implement>, command)
