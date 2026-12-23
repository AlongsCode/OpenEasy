#include "../library.hpp"

// 命令 48「清空」

namespace {
// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    if (result) *result = {};
    if (auto* queue = eds::box_get<eds::EQueue>(args, argc)) {
        queue->clear();
    }
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "清空",
    .m_szEgName = "QueueClear",
    .m_szExplain = "删除队列中的所有节点",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EDataStructure, 48, edatastructure_fnQueueClear,
    implement, command)
