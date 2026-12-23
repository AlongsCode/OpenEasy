#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 88「取布局」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto box = a.unit<CartoonBox>();
    if (!box || !box->scene)
        return;
    auto &s = *box->scene;
    r->m_pBin = edk::host::clone_bin(s.layout());
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取布局",
    .m_szEgName = "GetLayout",
    .m_szExplain = "返回保存有当前动画框绘画设置和其中所有物体及其内容（包括物体标识值）的数据，注意不包含物体的以"
                   "下部分数据：自动旋转状态、自动前进状态、动画播放当前帧位置、动画播放剩余次数、动画播放完毕是否"
                   "自动销毁、剩余生存时间",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_bin,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext2, 88, iext2_fnCartoonGetLayout, iext2::run_command<implement>, command)
