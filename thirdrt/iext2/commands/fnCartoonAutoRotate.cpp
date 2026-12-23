#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 74「自动旋转」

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
    auto now = GetTickCount64();
    p->follow = true;
    p->rotation = {a.integer(2),
                   std::max(1, a.integer(3)),
                   a.integer(4),
                   0,
                   0,
                   false,
                   now,
                   a.integer(5) > 0 ? now + a.integer(5) : 0};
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
        .m_szName = "每次旋转距离",
        .m_szExplain =
            "本参数指定每次将物体旋转的角度数，单位为度，为负值表示逆时针旋转，绝对值越大物体将被旋转得越快",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "每次旋转间隔时间",
        .m_szExplain = "本参数指定每将物体旋转一次等待的间隔时间，单位为毫秒",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "总旋转距离",
        .m_szExplain = "本参数指定欲将物体旋转的总角度数，单位为度。如果被省略或值为0，默认为无限距离旋转",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "总旋转时间",
        .m_szExplain = "本参数指定欲将物体旋转的最大时间，单位为毫秒。如果被省略或值为0，默认为无限时旋转",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "自动旋转",
    .m_szEgName = "AutoRotate",
    .m_szExplain = "自动旋转动画框中指定物体，注意：该物体的旋转跟随状态会被自动设置为真",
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

EDK_DEFINE_NAMED_RAW_CMD(iext2, 74, iext2_fnCartoonAutoRotate, iext2::run_command<implement>, command)
