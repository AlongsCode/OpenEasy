#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 61「置碰撞管理」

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
    p->collide = a.integer(2) != 0;
    auto bytes = a.bytes(3);
    p->collision_sound = edk::bytes(bytes.data(), bytes.size());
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
        .m_szName = "是否允许碰撞",
        .m_szExplain =
            "指定当物体向前移动后与同层另外一个不同类型值物体相互交叠时是否启动碰撞处理机制，注意：1."
            "物体是否被显示并不影响到碰撞处理，也就是说如果允许碰撞，即使物体被隐藏也会启动碰撞处理; "
            "2.被碰撞到的物体必须也同时允许碰撞才会触发碰撞机制; "
            "3.只有当物体进行前进动作时(“前进”或“自动前进”命令引发)才会进行碰撞检测，其它情况下不会去检测碰撞",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "碰撞声音",
        .m_szExplain =
            "如果允许碰撞，指定当物体向前移动碰撞到其它物体时播放的声音。如果参数值被省略，则不改变原设置声音",
        .m_dtType = abi::sdt_bin,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置碰撞管理",
    .m_szEgName = "SetCollideMode",
    .m_szExplain = "设置指定物体的前进碰撞管理机制",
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

EDK_DEFINE_NAMED_RAW_CMD(iext2, 61, iext2_fnCartoonSetCollideMode, iext2::run_command<implement>, command)
