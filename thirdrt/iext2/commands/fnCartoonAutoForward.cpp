#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 72「自动前进」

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
    p->movement = {
        a.integer(2), std::max(1, a.integer(3)), a.integer(4), a.integer(6),
        a.integer(7), a.integer(8) != 0,         now,          a.integer(5) > 0 ? now + a.integer(5) : 0};
    set_route(*p, edk::array_view<int>(a.has(9) ? args[9].m_pAryData : nullptr), a.integer(10, 1));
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
        .m_szName = "每次前进距离",
        .m_szExplain = "本参数指定每次将物体向前移动的距离，单位为像素点。参数值必须大于0",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "每次前进间隔时间",
        .m_szExplain = "本参数指定物体每前进一次后等待的间隔时间，单位为毫秒",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "最大前进距离",
        .m_szExplain =
            "本参数指定物体自动向前移动的最大距离，单位为像素点。如果值为0，表示不限制距离。如果设置了路线，则将在"
            "本参数设置值和路线的总长度之间取最小值作为最大移动距离。如果本参数被省略，默认值为0",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "最大前进时间",
        .m_szExplain = "本参数指定物体自动向前移动的最大时间，单位为毫秒。如果值为0，表示不限制时间。如果本参数被"
                       "省略，默认值为0",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "碰撞停止",
        .m_szExplain = "指定当物体碰撞到其它物体时是否停止向前移动。如果本参数被省略，默认值为假",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "边界停止",
        .m_szExplain =
            "指定当物体到达或越过动画框边界时是否停止向前移动。参数值为1表示当物体碰撞到边界时停止移动，为2表示当"
            "物体完全越过边界后停止移动。如果本参数被省略，默认值为0，即不处理。注意无论本参数如何设置，一旦物体在"
            "没有限制最大前进距离和最大前进时间且没有设置路线的情况下越过动画框边框外，将自动停止移动",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "自动销毁",
        .m_szExplain = "本参数指定物体自动向前移动停止后，是否自动销毁。如果本参数被省略，默认值为假",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "路线",
        .m_szExplain = "本参数描述物体具体的自动向前移动路线，路线可以是直线或曲线或两者的组合体。如果设置了路线，"
                       "物体的当前角度将在前进过程中被自动调整。参数数组中的数据描述整个前进路线，其每一部分的数据"
                       "格式如下： 1、第1个整数描述此部分路线的类型，0表示为直线，1表示为曲线(二次方贝塞尔曲线); "
                       "2、如果类型为直线，则后续2个整数记录该直线终点坐标位置(相对于路线起点); "
                       "3、如果类型为曲线，则后续4个整数分别记录该曲线的控制点和终点坐标位置(相对于路线起点)。 "
                       "如果本参数被省略，默认值为空数组，此时将按当前角度直线向前移动",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "路线重复次数",
        .m_szExplain = "如果上一参数指定了路线，则本参数指定将此路线重复执行的次数，0表示无限次重复执行。如果本参"
                       "数被省略，默认值为1",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "自动前进",
    .m_szEgName = "AutoForward",
    .m_szExplain = "以当前角度或指定路线自动向前移动动画框中指定物体",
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

EDK_DEFINE_NAMED_RAW_CMD(iext2, 72, iext2_fnCartoonAutoForward, iext2::run_command<implement>, command)
