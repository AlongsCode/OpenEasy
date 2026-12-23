#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 111「写出」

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
    write_text(s, line, s.canvas.cursor.x, s.canvas.cursor.y, true, false);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "欲写出数据",
        .m_szExplain = "参数值只能为文本、数值、逻辑值或日期时间。如果本参数被省略，则写出一个空行",
        .m_dtType = abi::sdt_all,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "写出",
    .m_szEgName = "write",
    .m_szExplain = "在动画框背景上当前写出位置处写出指定的文本、数值、逻辑值或日期时间。自动调整现行写出位置到所写"
                   "出数据的末位置",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::AllowAppendNewArg | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext2, 111, iext2_fnCartoonWrite, iext2::run_command<implement>, command)
