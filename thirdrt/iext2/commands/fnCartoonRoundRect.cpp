#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 106「画圆角矩形」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto box = a.unit<CartoonBox>();
    if (!box || !box->scene)
        return;
    auto &s = *box->scene;
    Draw d(s);
    RoundRect(d.dc, a.integer(1), a.integer(2), a.integer(3), a.integer(4), a.integer(5),
              a.integer(6, a.integer(5)));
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
    {
        .m_szName = "圆角宽度",
        .m_szExplain = nullptr,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "圆角高度",
        .m_szExplain = "如果省略本参数，默认与圆角宽度相等",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "画圆角矩形",
    .m_szEgName = "RoundRect",
    .m_szExplain = "在动画框背景上画一个圆角矩形，圆角矩形的内部使用刷子填充",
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

EDK_DEFINE_NAMED_RAW_CMD(iext2, 106, iext2_fnCartoonRoundRect, iext2::run_command<implement>, command)
