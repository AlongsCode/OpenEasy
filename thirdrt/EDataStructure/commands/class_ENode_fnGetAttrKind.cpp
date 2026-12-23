#include "../library.hpp"

// 命令 7「取属性类型」
// 所属类 support_types::ENode

namespace {
    bool implement(
        edk::self<support_types::ENode> self,
        std::string_view 属性名称,
        edk::byref<std::int32_t> 类型值) {
        const auto* node = eds::self_get(self);
        if (!node || !属性名称.data()) {
            return eds::record_result(eds::err::invalid_param);
        }
        std::int32_t kind = 0;
        if (!eds::record_result(node->get_attr_kind(属性名称, kind))) {
            return false;
        }
        类型值.set(kind);
        return true;
    }
} // namespace

EDK_DEFINE_NAMED_CMD(EDataStructure, 7, edatastructure_fnGetAttrKind, implement,
    (edk::command_desc{"取属性类型", "GetAttrKind",
        "取出节点属性值的数据类型。成功返回真，失败返回假。如果失败，可以通过“取失败原因”方法得到出错信息", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("属性名称", "“取属性类型”方法中欲取类型的属性名称"),
    edk::arg("类型值", "“取属性类型”方法的填充参数。方法执行完毕后，该参数的内容为属性类型的代表数值。0代表数值型，1代表逻辑型，2代表日期型，3代表文本型，4代表字节集型。如果方法执行失败，该参数内容无意义"))
