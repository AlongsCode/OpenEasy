#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 38「取物体数」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto box = a.unit<CartoonBox>();
    if (!box || !box->scene)
        return;
    auto &s = *box->scene;
    r->m_int = static_cast<int>(s.objects.size());
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取物体数",
    .m_szEgName = "GetObjectCount",
    .m_szExplain = "返回动画框中所有现存物体的数目",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext2, 38, iext2_fnCartoonGetObjectCount, iext2::run_command<implement>, command)
