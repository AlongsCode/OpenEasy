#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 80「寻找重叠物体」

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
    r->m_int = s.overlap(*p, a.integer(2, int(p->x)), a.integer(3, int(p->y)),
                         a.has(4) ? std::optional(a.text(4)) : std::nullopt, a.integer(5) != 0);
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
        .m_szName = "所需附加文本",
        .m_szExplain = "指定满足条件的物体所必须具有的附加文本，如果附加文本不等同于本参数值，即使另一物体与本物体"
                       "存在事实重叠，也会认为不重叠。如果本参数被省略，默认不要求附加文本匹配",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "仅检查可能碰撞物体",
        .m_szExplain = "本参数指定是否仅仅检查允许碰撞状态为真且类型值不一样的同层次物体，如果被省略，默认值为假",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "寻找重叠物体",
    .m_szEgName = "FindOverlappedObject",
    .m_szExplain = "如果有满足条件的物体与指定物体的非透明部分之间存在重叠，返回该物体的标识值，否则返回-1",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext2, 80, iext2_fnCartoonFindOverlappedObject, iext2::run_command<implement>, command)
