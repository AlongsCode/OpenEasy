#include "../units/arguments.hpp"

// 命令 47「置子夹头底色」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext3;
    Arguments a{args, argc};
    auto u = a.unit<Tabs>();
    if (!u)
        return;
    auto entry = at(u->pages, a.integer(1));
    if (!entry)
        return;
    int normal = a.integer(2, -1);
    entry->colors[0] = normal;
    entry->colors[1] = a.integer(3, normal);
    entry->colors[2] = a.integer(4, normal);
    r->m_int = 1;
    u->dirty = true;
    u->refresh();
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "子夹索引",
        .m_szExplain = "指定欲设置其子夹头底色的子夹。子夹索引从0开始。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "正常底色",
        .m_szExplain = "在子夹未被点燃也未被选中时显示。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "点燃底色",
        .m_szExplain = "在子夹被点燃（鼠标在子夹头区域）时显示。如果省略，则显示正常底色。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "选中底色",
        .m_szExplain = "在子夹被选中时显示。如果省略，则显示正常底色。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置子夹头底色",
    .m_szEgName = "SetTabBackColors",
    .m_szExplain = "为指定子夹的子夹头设置底色。每个子夹都可以分别设置不同的子夹头底色。没有调用本方法设置底色的子"
                   "夹，将使用“子夹头正常底色”“子夹头点燃底色”“子夹头选中底色”等属性所指定的颜色。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext3, 47, iext3_fn_PageCtrl_SetTabBackColors, iext3::run_command<&implement>, command)
