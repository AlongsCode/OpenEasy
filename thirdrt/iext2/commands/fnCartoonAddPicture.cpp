#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 117「添加图片」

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
    int key = a.integer(3, -1);
    p->picture(a.bytes(2), key == -2 ? default_color : key, a.integer(4), true);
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
        .m_szName = "欲添加图片",
        .m_szExplain = "本参数提供欲添加到物体上的图片内容，如果该图片是GIF动画格式，则其中的所有帧都将被添加上去",
        .m_dtType = abi::sdt_bin,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "透明色",
        .m_szExplain = "本参数提供该图片的透明色，如果提供值为-"
                       "2，则自动取该图片最左上角点的颜色作为透明色。如果提供值为-1或被省略，则为无透明色",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "间隔时间",
        .m_szExplain =
            "本参数指定显示本张图片后到显示下张图片之间需要等待的间隔时间，单位为毫秒，如果被省略，默认值为10",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "添加图片",
    .m_szEgName = "AddPicture",
    .m_szExplain = "在动画框中指定物体上添加一张图片，从而使其与已有图片共同形成动画效果",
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

EDK_DEFINE_NAMED_RAW_CMD(iext2, 117, iext2_fnCartoonAddPicture, iext2::run_command<implement>, command)
