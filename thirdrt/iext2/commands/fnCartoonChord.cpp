#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 102「画弦」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto box = a.unit<CartoonBox>();
    if (!box || !box->scene)
        return;
    auto &s = *box->scene;
    Draw d(s);
    Chord(d.dc, a.integer(1), a.integer(2), a.integer(3), a.integer(4), a.integer(5), a.integer(6), a.integer(7),
          a.integer(8));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "椭圆左上角横坐标",
        .m_szExplain = nullptr,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "椭圆左上角纵坐标",
        .m_szExplain = nullptr,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "椭圆右下角横坐标",
        .m_szExplain = nullptr,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "椭圆右下角纵坐标",
        .m_szExplain = nullptr,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "弧线起始点横坐标",
        .m_szExplain = "弧线从椭圆中心点至此起始点的直线与椭圆圆弧相交处开始绘制",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "弧线起始点纵坐标",
        .m_szExplain = "弧线从椭圆中心点至此起始点的直线与椭圆圆弧相交处开始绘制",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "弧线终止点横坐标",
        .m_szExplain = "弧线在椭圆中心点至此终止点的直线与椭圆圆弧相交处结束绘制",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "弧线终止点纵坐标",
        .m_szExplain = "弧线在椭圆中心点至此终止点的直线与椭圆圆弧相交处结束绘制",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "画弦",
    .m_szEgName = "chord",
    .m_szExplain = "在动画框背景上画一个弦",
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

EDK_DEFINE_NAMED_RAW_CMD(iext2, 102, iext2_fnCartoonChord, iext2::run_command<implement>, command)
