#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 116「键是否被按下」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto box = a.unit<CartoonBox>();
    if (!box || !box->scene)
        return;
    auto &s = *box->scene;
    r->m_bool = GetAsyncKeyState(a.integer(1)) < 0;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "欲检查的按键",
        .m_szExplain = "本参数提供欲检查其是否被按下的按键的代码值，可用键代码值请查阅核心库中的键代码定义常量",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "键是否被按下",
    .m_szEgName = "IsKeyPressed",
    .m_szExplain = "如果指定键已经被按下，返回真，否则返回假",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext2, 116, iext2_fnCartoonIsKeyPressed, iext2::run_command<implement>, command)
