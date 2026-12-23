#include "../library.hpp"

// 命令 3「加入属性」
// 所属类 support_types::ENode

namespace {
    bool implement(
        edk::self<support_types::ENode> self,
        std::string_view 属性名称,
        edk::any_arg 属性值) {
        auto* node = eds::self_get(self);
        if (!node || !属性名称.data()) {
            return eds::record_result(eds::err::invalid_param);
        }
        return eds::record_result(node->add_attr_any(属性名称, 属性值));
    }
} // namespace

EDK_DEFINE_NAMED_CMD(EDataStructure, 3, edatastructure_fnAddAttr, implement,
    (edk::command_desc{"加入属性", "AddAttr",
        "在节点中加入属性。成功加入返回真，失败返回假。如果失败，可以通过“取失败原因”方法得到出错信息", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("属性名称", "“加入属性”方法中欲加入的新的属性名称"),
    edk::arg("属性值", "“加入属性”方法中欲加入的新的属性值"))
