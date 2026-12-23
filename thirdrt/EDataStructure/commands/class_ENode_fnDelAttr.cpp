#include "../library.hpp"

// 命令 4「删除属性」
// 所属类 support_types::ENode

namespace {
    bool implement(edk::self<support_types::ENode> self, std::string_view 属性名称) {
        auto* node = eds::self_get(self);
        if (!node || !属性名称.data()) {
            return eds::record_result(eds::err::invalid_param);
        }
        return eds::record_result(node->del_attr(属性名称));
    }
} // namespace

EDK_DEFINE_NAMED_CMD(EDataStructure, 4, edatastructure_fnDelAttr, implement,
    (edk::command_desc{"删除属性", "DelAttr",
        "从节点中删除属性。成功删除返回真，失败返回假。如果失败，可以通过“取失败原因”方法得到出错信息", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("属性名称", "“删除属性”方法中欲删除的属性名称"))
