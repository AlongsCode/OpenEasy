#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 113「取写出宽度」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto box = a.unit<CartoonBox>();
    if (!box || !box->scene)
        return;
    auto &s = *box->scene;
    std::wstring line;
    for (int i = 1; i < argc; ++i)
        line += display(args[i]);
    r->m_int = write_text(s, line, s.canvas.cursor.x, s.canvas.cursor.y, false, false).cx;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "欲取其宽度或高度的数据",
        .m_szExplain = "参数值只能为文本、数值、逻辑值或日期时间",
        .m_dtType = abi::sdt_all,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取写出宽度",
    .m_szEgName = "GetTextWidth",
    .m_szExplain = "返回指定数据的文本显示宽度",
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

EDK_DEFINE_NAMED_RAW_CMD(iext2, 113, iext2_fnCartoonGetTextWidth, iext2::run_command<implement>, command)
