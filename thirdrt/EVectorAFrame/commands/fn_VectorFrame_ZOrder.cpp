#include "../components.hpp"

// 命令 43「改变层次」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(43,result,argc,args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "标识",
        .m_szExplain = "标识要调整层次组件的索引或实例名称。",
        .m_dtType = abi::sdt_all,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "精灵索引",
        .m_szExplain = "要调整层次的组件所在的精灵索引。-1表示根精灵。默认值为-1。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "帧索引",
        .m_szExplain = "要调整层次的组件所在的帧索引。默认值为1。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "欲调整到的层次",
        .m_szExplain = "可以为以下常量之一： 1、移至顶层； 2、上移一层； 3、下移一层； 4、移至底层。如果被省略，默认为1。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "改变层次",
    .m_szEgName = "ZOrder",
    .m_szExplain = "改变指定元素的现行所处层次。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EVectorAFrame, 43, evectoraframe_fn_VectorFrame_ZOrder,
    implement, command)
