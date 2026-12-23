#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 76「自动方向键移动」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto box = a.unit<CartoonBox>();
    if (!box || !box->scene)
        return;
    auto &s = *box->scene;
    s.keyboard_id = a.integer(1);
    s.key_step = a.integer(2, 10);
    s.key_interval = std::max(1, a.integer(3, 10));
    s.avoid = a.integer(4);
    s.turn_on_move = a.integer(5);
    constexpr int keys[]{VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, 0, 0};
    for (int i = 0; i < 6; ++i)
        s.keys[i] = a.integer(i + 6, keys[i]);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "物体标识值",
        .m_szExplain = "本参数提供欲操作物体的标识值，该标识值为创建或复制物体时所返回的数值，为0表示取消对当前已"
                       "被自动方向键控制移动物体的支持。如果参数被省略，默认值为0",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "一次移动距离",
        .m_szExplain = "本参数指定当方向键被按下一次后物体移动的距离，单位为像素点。如果参数被省略，默认值为10",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "每次移动间隔时间",
        .m_szExplain = "本参数指定每将物体移动一次等待的间隔时间，单位为毫秒，如果被省略，默认值为10",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "避免碰撞",
        .m_szExplain = "本参数指定是否避免被控制物体与其它允许碰撞状态为真的同层不同类型值物体之间产生碰撞事件。如"
                       "果本参数被省略，默认值为假",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "移动时外形变换",
        .m_szExplain =
            "本参数可以为以下值之一：0.不作任何变换; 1.如果物体的当前图片为动画图片，则每移动一下将其播放1次; "
            "2.如果物体的当前图片为动画图片，则每移动一下播放其下1帧，如果已经在动画最后一帧上，将自动回到首帧。 "
            "如果本参数被省略，默认值为0",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "上移键",
        .m_szExplain = "本参数提供上移键的键代码，如果被省略或者为0，则不支持上移。可用键代码值请查阅核心库中的键"
                       "代码定义常量，下同",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "下移键",
        .m_szExplain = "本参数提供下移键的键代码，如果被省略或者为0，则不支持下移",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "左移键",
        .m_szExplain = "本参数提供左移键的键代码，如果被省略或者为0，则不支持左移",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "右移键",
        .m_szExplain = "本参数提供右移键的键代码，如果被省略或者为0，则不支持右移",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "左转键",
        .m_szExplain = "本参数提供向左转向键的键代码，如果被省略或者为0，则不支持向左转向。注意如果本参数设置了有"
                       "效键值，那么物体的旋转跟随状态将被自动设置为真",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "右转键",
        .m_szExplain = "本参数提供向右转向键的键代码，如果被省略或者为0，则不支持向右转向。注意如果本参数设置了有"
                       "效键值，那么物体的旋转跟随状态将被自动设置为真",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "自动方向键移动",
    .m_szEgName = "AutoControlMove",
    .m_szExplain = "设置指定物体将获得方向键控制移动的自动支持，同一时间只有一个物体能够获得此支持。注意：1、方向"
                   "键控制下的移动动作属于前进动作，将进行碰撞检测；2、任何情况下，物体将不会被移出动画框边界外",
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

EDK_DEFINE_NAMED_RAW_CMD(iext2, 76, iext2_fnCartoonSetAutoKey, iext2::run_command<implement>, command)
