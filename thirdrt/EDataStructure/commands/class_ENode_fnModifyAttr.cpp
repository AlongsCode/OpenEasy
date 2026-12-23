#include "../library.hpp"

// 命令 5「修改属性」
// 所属类 support_types::ENode

namespace {
    bool implement(
        edk::self<support_types::ENode> self,
        std::string_view 属性名称,
        edk::any_arg 新属性值) {
        auto* node = eds::self_get(self);
        if (!node || !属性名称.data()) {
            return eds::record_result(eds::err::invalid_param);
        }
        return eds::record_result(node->modify_attr_any(属性名称, 新属性值));
    }
} // namespace

EDK_DEFINE_NAMED_CMD(EDataStructure, 5, edatastructure_fnModifyAttr, implement,
    (edk::command_desc{"修改属性", "ModifyAttr",
        "修改节点的属性值。成功修改返回真，失败返回假。如果失败，可以通过“取失败原因”方法得到出错信息", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("属性名称", "“修改属性”方法中欲修改的属性名称"),
    edk::arg("新属性值", "“修改属性”方法中欲修改的新的属性值"))
