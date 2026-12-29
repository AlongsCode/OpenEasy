#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 44「置图片」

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
    p->picture(a.bytes(2), key == -2 ? default_color : key);
    p->next_frame = 0;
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
        .m_szName = "欲设置图片",
        .m_szExplain = "本参数提供欲设置到物体上的图片内容，如果该图片是GIF动画格式，其动画效果将默认关闭，可以使"
                       "用播放动画命令进行播放。如果本参数被省略，默认值为空图片",
        .m_dtType = abi::sdt_bin,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "透明色",
        .m_szExplain = "本参数提供欲设置到物体上图片的透明色，如果提供值为-"
                       "2，则自动取该图片最左上角点的颜色作为透明色。如果提供值为-1或被省略，则为无透明色",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置图片",
    .m_szEgName = "SetPicture",
    .m_szExplain = "设置动画框中指定物体上将显示的的图片内容，可以提供空图片，此时将清除物体上的图片",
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

EDK_DEFINE_NAMED_RAW_CMD(iext2, 44, iext2_fnCartoonSetPicture, iext2::run_command<implement>, command)
