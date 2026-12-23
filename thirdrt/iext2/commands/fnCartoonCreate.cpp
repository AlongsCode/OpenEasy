#include "../units/arguments.hpp"
#include "../units/scene.hpp"

// 命令 35「创建物体」

namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    using namespace iext2;
    Arguments a{args, argc};
    auto box = a.unit<CartoonBox>();
    if (!box || !box->scene)
        return;
    auto &s = *box->scene;
    Sprite obj;
    if (auto src = a.unit<CartoonObject>(1))
        obj.init(*src);
    obj.x = a.integer(2);
    obj.y = a.integer(3);
    obj.visible = a.integer(4, 1) != 0;
    obj.extra = a.text(5);
    r->m_int = s.add(std::move(obj));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "初始化数据",
        .m_szExplain = "本参数提供欲创建物体的初始化数据，注意物体一旦创建完毕，即与此初始化数据脱离关系，以后对此"
                       "初始化数据的任何更改均不会影响到已经创建的物体。本参数如果被省略，使用默认初始化数据",
        .m_dtType = abi::local_type(8),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "横坐标",
        .m_szExplain = "本参数提供所创建物体左边的横坐标位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "纵坐标",
        .m_szExplain = "本参数提供所创建物体顶边的纵坐标位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "是否显示",
        .m_szExplain = "本参数指定是否立即显示所创建物体，如果被省略，默认值为真",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "附加数据",
        .m_szExplain = "本参数提供随同所创建物体的附加文本数据，如果被省略，默认值为空文本",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "创建物体",
    .m_szEgName = "CreateObject",
    .m_szExplain = "在动画框中创建指定动画物体，成功返回必定大于零的此新建物体标识值，失败返回-1",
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

EDK_DEFINE_NAMED_RAW_CMD(iext2, 35, iext2_fnCartoonCreate, iext2::run_command<implement>, command)
