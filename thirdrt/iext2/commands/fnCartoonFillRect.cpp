#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 105「填充矩形」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto box = a.unit<CartoonBox>();
    if (!box || !box->scene)
        return;
    auto &s = *box->scene;
    Draw d(s);
    RECT rect{a.integer(1), a.integer(2), a.integer(3), a.integer(4)};
    FillRect(d.dc, &rect, (HBRUSH)GetCurrentObject(d.dc, OBJ_BRUSH));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "矩形左上角横坐标",
        .m_szExplain = nullptr,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "矩形左上角纵坐标",
        .m_szExplain = nullptr,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "矩形右下角横坐标",
        .m_szExplain = nullptr,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "矩形右下角纵坐标",
        .m_szExplain = nullptr,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "填充矩形",
    .m_szEgName = "FillRect",
    .m_szExplain = "将动画框背景上指定的矩形区域用当前刷子填充",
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

EDK_DEFINE_NAMED_RAW_CMD(iext2, 105, iext2_fnCartoonFillRect, iext2::run_command<implement>, command)
