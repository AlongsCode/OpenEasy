#include "../units/arguments.hpp"

// 命令 69「隐藏子夹」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext3;
    Arguments a{args, argc};
    auto u = a.unit<Tabs>();
    if (!u)
        return;
    auto page = at(u->pages, u->resolve(a.integer(1, -1)));
    if (!page)
        return;
    page->visible = a.integer(2, 1) == 0;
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
        .m_szExplain = "指定欲隐藏的子夹。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "是否隐藏",
        .m_szExplain = "指定隐藏还是取消隐藏子子夹。",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 1,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "隐藏子夹",
    .m_szEgName = "HidePage",
    .m_szExplain = "隐藏或取消隐藏指定子夹。注意：1、把“显示隐藏子夹”属性设置为“真”，仍然可将“被隐藏的子夹”显示出"
                   "来；2、如果当前只有一个可视子夹，则该子夹不能被隐藏。",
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

EDK_DEFINE_NAMED_RAW_CMD(iext3, 69, iext3_fn_PageCtrl_HidePage, iext3::run_command<&implement>, command)
