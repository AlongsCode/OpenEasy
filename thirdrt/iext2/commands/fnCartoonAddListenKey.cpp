#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 92「添加监视键」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto box = a.unit<CartoonBox>();
    if (!box || !box->scene)
        return;
    auto &s = *box->scene;
    for (int i = 2; i < argc; ++i)
        s.watched[a.integer(i)] = {std::max(1, a.integer(1, 10)), 0};
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "检测间隔时间",
        .m_szExplain = "本参数提供检测后面参数中所列出的所有监视按键时的间隔延迟时间，单位为毫秒，时间越长，所对应"
                       "键的监视按键事件发送周期就越长。如果本参数被省略，默认值为10毫秒",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "欲监视的按键",
        .m_szExplain = "本参数提供欲监视按键的代码值，可用键代码值请查阅核心库中的键代码定义常量",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "添加监视键",
    .m_szEgName = "AddListenKey",
    .m_szExplain = "添加需要被监视的按键，添加后这些键如果被按下，将一直发送监视键被按下事件。监视键被按下事件与普"
                   "通的按下某键事件相比有以下不同：假设你在按下A键后再同时按下B键，然后放开B键但仍然保持A键的按下"
                   "状态，那么普通的按下某键事件将不会再发送A键被按下事件，但如果此时A键已被设置为监视键，那么将继"
                   "续定时重复发送A监视键被按下事件",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::AllowAppendNewArg,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext2, 92, iext2_fnCartoonAddListenKey, iext2::run_command<implement>, command)
