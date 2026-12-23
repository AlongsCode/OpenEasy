#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 81「边界检查」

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
    auto rc = p->bounds();
    OffsetRect(&rc, a.integer(2, rc.left) - rc.left, a.integer(3, rc.top) - rc.top);
    r->m_int = s.border(rc);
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
        .m_szName = "假想横坐标位置",
        .m_szExplain = "物体将被假想已经移动到本参数所指定的横坐标位置，将依据此位置进行检查而忽略物体的当前实际位"
                       "置。如果本参数被省略，默认等同于物体的当前横坐标位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "假想纵坐标位置",
        .m_szExplain = "物体将被假想已经移动到本参数所指定的纵坐标位置，将依据此位置进行检查而忽略物体的当前实际位"
                       "置。如果本参数被省略，默认等同于物体的当前纵坐标位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "边界检查",
    .m_szEgName = "BorderCheck",
    .m_szExplain = "如果指定物体所有非透明部分都完全位于动画框边框外，返回-1; "
                   "如果指定物体非透明部分碰撞到动画框的边框，返回碰撞到边界的类型：1:左边界; 2:上边界; 4:右边界; "
                   "8:下边界。注意有可能同时碰撞到几个边界，所以应该通过检测相应位来查看具体碰撞到了哪些边界; "
                   "如果物体既没有越出也没有碰撞到边界，返回0",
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

EDK_DEFINE_NAMED_RAW_CMD(iext2, 81, iext2_fnCartoonBorderCheck, iext2::run_command<implement>, command)
