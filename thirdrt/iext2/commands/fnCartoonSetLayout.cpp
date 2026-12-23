#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 89「置布局」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto box = a.unit<CartoonBox>();
    if (!box || !box->scene)
        return;
    auto &s = *box->scene;
    s.restore(a.bytes(1));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "布局数据",
        .m_szExplain = "本参数提供欲置入动画框的布局数据，该数据由\"取布局\"命令所返回",
        .m_dtType = abi::sdt_bin,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置布局",
    .m_szEgName = "SetLayout",
    .m_szExplain = "清除当前动画框内的所有内容，然后使用指定布局数据填充当前动画框，布局数据中未保存的部分将自动使"
                   "用默认初始值",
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

EDK_DEFINE_NAMED_RAW_CMD(iext2, 89, iext2_fnCartoonSetLayout, iext2::run_command<implement>, command)
