#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 68「前进」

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
    s.forward(*p, a.integer(2));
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
        .m_szName = "移动距离",
        .m_szExplain = "本参数指定物体向前移动的距离，为负数则表示向后移动，移动方向为该物体的当前角度",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "前进",
    .m_szEgName = "forward",
    .m_szExplain = "向前移动动画框中的指定物体",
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

EDK_DEFINE_NAMED_RAW_CMD(iext2, 68, iext2_fnCartoonForward, iext2::run_command<implement>, command)
