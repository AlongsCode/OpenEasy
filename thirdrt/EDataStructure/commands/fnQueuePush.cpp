#include "../library.hpp"

// 命令 50「压入」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    try {
        const auto* node = eds::get_node_param(args, argc, 1);
        if (!node) {
            eds::set_bool_result(result, eds::err::invalid_param);
            return;
        }
        auto* queue = eds::box_ensure<eds::EQueue>(args, argc);
        if (!queue) {
            eds::set_bool_result(result, eds::err::invalid_param);
            return;
        }
        queue->push(*node);
        eds::set_bool_result(result, eds::err::ok);
    } catch (...) {
        eds::set_bool_result(result, eds::err::unknown);
    }
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "节点值",
        .m_szExplain = "“压入”方法中欲压到队列尾的节点",
        .m_dtType = abi::local_type(0),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "压入",
    .m_szEgName = "QueuePush",
    .m_szExplain = "向队列的尾部压入一个节点。该方法执行成功返回真，执行失败返回假。如果失败，可以通过“取失败原因”方法得到出错信息",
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

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 50, edatastructure_fnQueuePush,
    implement, command)
