#include "../units/arguments.hpp"

// 命令 31「加入子夹」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext3;
    Arguments a{args, argc};
    auto u = a.unit<Tabs>();
    if (!u)
        return;
    r->m_int = -1;
    int pos = a.integer(2, int(u->pages.size()));
    if (pos < 0 || size_t(pos) > u->pages.size())
        return;
    Page p;
    p.text = a.text(1);
    for (int i = 0; i < 3; ++i)
        p.icons[i] = a.integer(3 + i, -1);
    u->pages.insert(u->pages.begin() + pos, std::move(p));
    if (u->pages.size() > 1 && u->num(Tabs::PageIndex) >= pos)
        ++u->num(Tabs::PageIndex);
    r->m_int = pos;
    u->dirty = true;
    u->refresh();
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "子夹标题",
        .m_szExplain = "",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "子夹索引",
        .m_szExplain =
            "指定欲加入的子夹所在位置。如果本参数省略或超出索引范围，将在所有子夹的最后加入新子夹。索引从0开始。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "正常图标",
        .m_szExplain = "对应“图标图片组”属性中的图片索引，在正常情况下（子夹未被点燃也未被选中）显示在标题文本前面"
                       "。如果省略或值为-1，表示不使用图标。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "点燃图标",
        .m_szExplain = "对应“图标图片组”属性中的图片索引，在子夹被点燃（鼠标悬停）时显示在标题文本前面。如果省略或"
                       "值为-1，将使用正常图标。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "选中图标",
        .m_szExplain = "对应“图标图片组”属性中的图片索引，在子夹被选中时显示在标题文本前面。如果省略或值为-"
                       "1，将使用正常图标。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "加入子夹",
    .m_szEgName = "AddPage",
    .m_szExplain = "加入一个新的子夹。如果执行成功，返回新子夹的索引(子夹索引从0开始)，失败则返回-1。",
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

EDK_DEFINE_NAMED_RAW_CMD(iext3, 31, iext3_fn_PageCtrl_AddPage, iext3::run_command<&implement>, command)
