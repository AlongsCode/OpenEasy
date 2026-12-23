#include "../library.hpp"

// 命令 6「取全部属性名」
// 所属类 support_types::ENode

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc,
    abi::mdata_inf* args) noexcept {
    const auto* node = eds::box_get<support_types::ENode>(args, argc);
    if (!node) {
        eds::set_bool_result(result, eds::err::invalid_param);
        return;
    }
    try {
        const auto names = node->get_all_attr_names();
        eds::set_bool_result(result, eds::write_text_array_out(args, argc, 1, names));
    } catch (...) {
        eds::set_bool_result(result, eds::err::unknown);
    }
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "属性名称数组",
        .m_szExplain = "“取全部属性名”方法的填充参数。方法执行完毕后，该参数的内容为全部属性名称的数组。如果方法执行失败，该参数内容无意义",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVarArray,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取全部属性名",
    .m_szEgName = "GetAllAttrName",
    .m_szExplain = "取出节点的全部属性名称。成功返回真，失败返回假。如果失败，可以通过“取失败原因”方法得到出错信息",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 6, edatastructure_fnGetAllAttrName,
    implement, command)
