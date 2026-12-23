#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 47「趋向色变换」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto box = a.unit<CartoonBox>();
    if (!box || !box->scene)
        return;
    auto &s = *box->scene;
    auto p = s.find(a.integer(1));
    if (!p)
        return;
    p->trend = a.integer(2, 0xffffff);
    p->depth = a.integer(3);
    s.changed();
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "物体标识值",
        .m_szExplain = "本参数提供欲操作物体的标识值，该标识值为创建或复制物体时所返回的数值",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "趋向色",
        .m_szExplain = "指定图片中所有颜色所共同趋向的一个颜色。如果本参数被省略，则使用原有趋向色",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "趋向程度",
        .m_szExplain = "指定图片中所有颜色向趋向色转变的百分比程度，值范围应该在0到100之间。如果为0，表明不作任何"
                       "趋向颜色转换。如果本参数被省略，默认值为0",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "趋向色变换",
    .m_szEgName = "trend",
    .m_szExplain = "将动画框中指定物体的图片向某一颜色进行趋向变换",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext2, 47, iext2_fnCartoonTrend, iext2::run_command<implement>, command)
