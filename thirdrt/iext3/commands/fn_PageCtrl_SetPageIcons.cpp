#include "../units/arguments.hpp"

// 命令 43「置子夹图标」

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
    for (int i = 0; i < 3; ++i)
        entry->icons[i] = a.integer(i + 2, -1);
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
        .m_szExplain = "指定欲设置图标的子夹。子夹索引从0开始。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "正常图标",
        .m_szExplain = "对应“图标图片组”属性中的图片索引，在正常情况下（子夹未被点燃也未被选中）显示。如果省略或值"
                       "为-1，表示不使用图标。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "点燃图标",
        .m_szExplain =
            "对应“图标图片组”属性中的图片索引，在子夹被点燃（鼠标悬停）时显示。如果省略或值为-1，将使用正常图标。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "选中图标",
        .m_szExplain = "对应“图标图片组”属性中的图片索引，在子夹被选中时显示。如果省略或值为-1，将使用正常图标。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置子夹图标",
    .m_szEgName = "SetPageIcons",
    .m_szExplain = "为指定子夹设置图标。",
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

EDK_DEFINE_NAMED_RAW_CMD(iext3, 43, iext3_fn_PageCtrl_SetPageIcons, iext3::run_command<&implement>, command)
