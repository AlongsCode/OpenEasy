#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 93「清除监视键」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto box = a.unit<CartoonBox>();
    if (!box || !box->scene)
        return;
    auto &s = *box->scene;
    s.watched.clear();
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "清除监视键",
    .m_szEgName = "ClearListenKey",
    .m_szExplain = "清除当前已经设置的所有监视按键",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext2, 93, iext2_fnCartoonClearListenKey, iext2::run_command<implement>, command)
