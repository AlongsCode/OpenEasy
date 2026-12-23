#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 37「销毁所有物体」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto box = a.unit<CartoonBox>();
    if (!box || !box->scene)
        return;
    auto &s = *box->scene;
    s.clear();
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "销毁所有物体",
    .m_szEgName = "DestroyAll",
    .m_szExplain = "销毁动画框中所有已经被创建的物体",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext2, 37, iext2_fnCartoonDestroyAll, iext2::run_command<implement>, command)
