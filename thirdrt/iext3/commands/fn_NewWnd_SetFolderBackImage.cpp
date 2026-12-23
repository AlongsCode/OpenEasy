#include "../units/arguments.hpp"

// 命令 21「置菜单底图」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext3;
    Arguments a{args, argc};
    auto u = a.unit<Outlook>();
    if (!u)
        return;
    auto entry = at(u->folders, a.integer(1));
    if (!entry)
        return;
    for (int i = 0; i < 4; ++i)
        entry->background[i] = a.integer(i + 2, -1);
    r->m_int = 1;
    u->dirty = true;
    u->refresh();
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "菜单索引",
        .m_szExplain = "索引从 0 开始。如果为-1，表示统一设置现有所有菜单的背景图片。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "正常图片索引",
        .m_szExplain = "索引从0开始。如果本参数省略，默认为-1，表示不指定图片。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "选中图片索引",
        .m_szExplain = "索引从0开始。如果本参数省略，默认为-1，表示不指定图片。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "正常加亮图片索引",
        .m_szExplain = "索引从0开始。如果本参数省略，默认为-1，表示不指定图片。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "选中加亮图片索引",
        .m_szExplain = "索引从0开始。如果本参数省略，默认为-1，表示不指定图片。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置菜单底图",
    .m_szEgName = "SetFolderBackImage",
    .m_szExplain = "设置指定菜单的背景图片。",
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

EDK_DEFINE_NAMED_RAW_CMD(iext3, 21, iext3_fn_NewWnd_SetFolderBackImage, iext3::run_command<&implement>, command)
