#include "../library.hpp"

// 命令 11「取文本值」
// 所属类 support_types::ENode

namespace {
    bool implement(
        edk::self<support_types::ENode> self,
        std::string_view 属性名称,
        edk::byref<std::string> 属性值) {
        const auto* node = eds::self_get(self);
        if (!node || !属性名称.data()) {
            return eds::record_result(eds::err::invalid_param);
        }
        std::string value;
        if (!eds::record_result(node->get_text(属性名称, value))) {
            return false;
        }
        属性值.set(value);
        return true;
    }
} // namespace

EDK_DEFINE_NAMED_CMD(EDataStructure, 11, edatastructure_fnGetTextValue, implement,
    (edk::command_desc{"取文本值", "GetTextValue",
        "取出节点的文本型属性值。成功返回真，失败返回假。如果失败，可以通过“取失败原因”方法得到出错信息", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("属性名称", "“取文本值”方法中欲取值的属性名称"),
    edk::arg("属性值", "“取文本值”方法的填充参数。方法执行完毕后，该参数的内容为属性的文本值，如果方法执行失败，该参数内容无意义"))
