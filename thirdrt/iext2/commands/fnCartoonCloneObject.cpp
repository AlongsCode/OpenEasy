#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 85「复制物体」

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
    auto clone = *p;
    clone.x = a.integer(2, int(p->x));
    clone.y = a.integer(3, int(p->y));
    clone.visible = a.integer(4, p->visible);
    if (a.has(5))
        clone.extra = a.text(5);
    r->m_int = s.add(std::move(clone));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "被复制物体标识值",
        .m_szExplain = "本参数提供欲复制物体的标识值，该标识值为创建或复制物体时所返回的数值",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "横坐标",
        .m_szExplain =
            "本参数提供所复制出来物体的左边横坐标位置，如果被省略，则默认等同于被复制物体的当前左边横坐标位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "纵坐标",
        .m_szExplain =
            "本参数提供所复制出来物体的顶边纵坐标位置，如果被省略，则默认等同于被复制物体的当前顶边纵坐标位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "是否显示",
        .m_szExplain = "本参数指定是否立即显示所复制出来的物体，如果被省略，则默认等同于被复制物体的当前显示状态",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "附加数据",
        .m_szExplain =
            "本参数提供随同复制出来物体的附加文本数据，如果被省略，则默认等同于被复制物体的当前附加数据",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "复制物体",
    .m_szEgName = "CloneObject",
    .m_szExplain = "创建指定物体的完全复制品，返回该复制物体的标识值",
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

EDK_DEFINE_NAMED_RAW_CMD(iext2, 85, iext2_fnCartoonCloneObject, iext2::run_command<implement>, command)
