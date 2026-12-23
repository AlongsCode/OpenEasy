#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 108「画多边形」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto box = a.unit<CartoonBox>();
    if (!box || !box->scene)
        return;
    auto &s = *box->scene;
    Draw d(s);
    edk::array_view<int> points(args[1].m_pAryData);
    int count = std::clamp(a.integer(2, int(points.size() / 2)), 0, int(points.size() / 2));
    std::vector<POINT> xy;
    for (int i = 0; i < count; ++i)
        xy.push_back({points[i * 2], points[i * 2 + 1]});
    if (count > 1)
        Polygon(d.dc, xy.data(), count);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "多边形顶点",
        .m_szExplain = "本参数数组顺序记录多边形各顶点的横向及纵向坐标值",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "顶点数目",
        .m_szExplain = "本参数指定多边形顶点的总数目。如果被省略，默认为数组中所记录的顶点数目",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "画多边形",
    .m_szEgName = "polygon",
    .m_szExplain = "在动画框背景上画一个多边形，如果所画的多边形没有闭合，将自动闭合",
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

EDK_DEFINE_NAMED_RAW_CMD(iext2, 108, iext2_fnCartoonPolygon, iext2::run_command<implement>, command)
