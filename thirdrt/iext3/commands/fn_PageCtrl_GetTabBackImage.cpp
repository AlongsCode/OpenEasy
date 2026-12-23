#include "../units/arguments.hpp"

// 命令 48「取子夹头底图」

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
        a.output(i + 2, entry->images[i]);
    r->m_int = 1;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "子夹索引",
        .m_szExplain = "指定欲取其背景图片的子夹。子夹索引从0开始。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "正常底图",
        .m_szExplain = "用于接收正常底图在“背景图片组”属性中的图片索引",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveVar,
    },
    {
        .m_szName = "点燃底图",
        .m_szExplain = "用于接收点燃底图在“背景图片组”属性中的图片索引",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveVar,
    },
    {
        .m_szName = "选中底图",
        .m_szExplain = "用于接收选中底图在“背景图片组”属性中的图片索引",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取子夹头底图",
    .m_szEgName = "GetTabBackImage",
    .m_szExplain = "获取指定子夹头的背景图片索引。",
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

EDK_DEFINE_NAMED_RAW_CMD(iext3, 48, iext3_fn_PageCtrl_GetTabBackImage, iext3::run_command<&implement>, command)
