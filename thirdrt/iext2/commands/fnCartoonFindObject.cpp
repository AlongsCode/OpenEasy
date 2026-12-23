#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 78「定位物体」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto box = a.unit<CartoonBox>();
    if (!box || !box->scene)
        return;
    auto &s = *box->scene;
    r->m_int = s.hit({a.integer(1), a.integer(2)});
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "横坐标",
        .m_szExplain = "本参数指定欲检测动画框位置的横坐标值",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "纵坐标",
        .m_szExplain = "本参数指定欲检测动画框位置的纵坐标值",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "定位物体",
    .m_szEgName = "FindObject",
    .m_szExplain = "返回包含指定动画框位置的最顶层物体的标识值，如果没有任何一个物体包含指定位置，返回-1",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext2, 78, iext2_fnCartoonFindObject, iext2::run_command<implement>, command)
