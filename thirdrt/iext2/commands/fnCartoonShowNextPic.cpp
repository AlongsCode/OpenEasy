#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 94「显示下一帧」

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
    if (!p->frames.empty())
        p->frame = (p->frame + 1) % static_cast<int>(p->frames.size());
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
};

constexpr abi::cmd_info command{
    .m_szName = "显示下一帧",
    .m_szEgName = "ShowNextPic",
    .m_szExplain = "如果物体的当前图片为动画图片，那么不管其是否已经开始播放，都会把该物体当前图片帧切换到其下一帧"
                   "，如果已经在动画最后一帧上，将自动回到首帧",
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

EDK_DEFINE_NAMED_RAW_CMD(iext2, 94, iext2_fnCartoonShowNextPic, iext2::run_command<implement>, command)
