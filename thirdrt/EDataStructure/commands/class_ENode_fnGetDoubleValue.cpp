#include "../library.hpp"

// 命令 8「取数值」
// 所属类 support_types::ENode

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc,
    abi::mdata_inf* args) noexcept {
    const auto* node = eds::box_get<support_types::ENode>(args, argc);
    if (!node || argc < 3 || !args[1].m_pText) {
        eds::set_bool_result(result, eds::err::invalid_param);
        return;
    }
    double value = 0.0;
    if (const auto status = node->get_double(args[1].m_pText, value); status != eds::err::ok) {
        eds::set_bool_result(result, status);
        return;
    }
    eds::set_bool_result(result, eds::write_numeric_out(args[2], value));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "属性名称",
        .m_szExplain = "“取数值”方法中欲取值的属性名称",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "属性值",
        .m_szExplain = "“取数值”方法的填充参数。该参数必须为数值型，否则“取数值”方法返回假。方法执行完毕后，该参数的内容为属性的数值，如果方法执行失败，该参数内容无意义",
        .m_dtType = abi::sdt_all,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取数值",
    .m_szEgName = "GetDoubleValue",
    .m_szExplain = "取出节点的数值型属性值。成功返回真，失败返回假。如果失败，可以通过“取失败原因”方法得到出错信息",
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

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 8, edatastructure_fnGetDoubleValue,
    implement, command)
