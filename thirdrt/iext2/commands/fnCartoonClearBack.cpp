#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 97「清除背景」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto box = a.unit<CartoonBox>();
    if (!box || !box->scene)
        return;
    auto &s = *box->scene;
    auto x = a.integer(1), y = a.integer(2);
    s.background({x, y, x + a.integer(3, s.canvas.width), y + a.integer(4, s.canvas.height)});
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "清除区左上角横坐标",
        .m_szExplain = "如果被省略，默认为 0 ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "清除区左上角纵坐标",
        .m_szExplain = "如果被省略，默认为 0 ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "清除区宽度",
        .m_szExplain = "如果被省略，默认为清除区左边到动画框右边之间的宽度",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "清除区高度",
        .m_szExplain = "如果被省略，默认为清除区顶边到动画框底边之间的高度",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "清除背景",
    .m_szEgName = "ClearBack",
    .m_szExplain = "清除动画框背景上指定区域的内容并将当前文本写出位置移动到被清除区左上角",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext2, 97, iext2_fnCartoonClearBack, iext2::run_command<implement>, command)
