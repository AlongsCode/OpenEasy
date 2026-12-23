#include "../units/arguments.hpp"

// 命令 70「子夹是否被隐藏」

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
    r->m_int = !page->visible;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "子夹索引",
        .m_szExplain = "子夹索引从0开始。如果本参数被省略或值为-1，表示针对当前子夹。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "子夹是否被隐藏",
    .m_szEgName = "IsPageHidden",
    .m_szExplain = "查询指定子夹是否被隐藏，返回上一次针对该子夹调用“隐藏子夹”所设置的值。",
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

EDK_DEFINE_NAMED_RAW_CMD(iext3, 70, iext3_fn_PageCtrl_IsPageHidden, iext3::run_command<&implement>, command)
