#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 82「是否在区域内」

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
    auto rc = p->bounds();
    OffsetRect(&rc, a.integer(2, rc.left) - rc.left, a.integer(3, rc.top) - rc.top);
    RECT query{a.integer(4), a.integer(5), a.integer(4) + a.integer(6, 1), a.integer(5) + a.integer(7, 1)};
    r->m_bool = intersects(*p, rc, nullptr, query);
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
        .m_szName = "假想横坐标位置",
        .m_szExplain = "物体将被假想已经移动到本参数所指定的横坐标位置，将依据此位置进行检查而忽略物体的当前实际位"
                       "置。如果本参数被省略，默认等同于物体的当前横坐标位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "假想纵坐标位置",
        .m_szExplain = "物体将被假想已经移动到本参数所指定的纵坐标位置，将依据此位置进行检查而忽略物体的当前实际位"
                       "置。如果本参数被省略，默认等同于物体的当前纵坐标位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "矩形左边",
        .m_szExplain = "本参数指定矩形区域左边的横坐标位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "矩形顶边",
        .m_szExplain = "本参数指定矩形区域顶边的纵坐标位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "矩形宽度",
        .m_szExplain = "本参数指定矩形区域的宽度，如果被省略，默认值为1",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "矩形高度",
        .m_szExplain = "本参数指定矩形区域的高度，如果被省略，默认值为1",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "是否在区域内",
    .m_szEgName = "IsInsideRect",
    .m_szExplain = "如果指定物体有非透明部分在指定矩形区域内，返回真，否则返回假",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext2, 82, iext2_fnCartoonIsInsideRect, iext2::run_command<implement>, command)
