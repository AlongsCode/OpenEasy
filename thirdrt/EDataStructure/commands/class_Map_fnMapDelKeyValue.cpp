#include "../library.hpp"

// 命令 95「删除键值对」
// 所属类 support_types::Map

namespace {
    bool implement(edk::self<support_types::Map> self, edk::bytes_view 键) {
        auto* map = eds::self_get(self);
        return map ? map->del_key_value(键) : false;
    }
} // namespace

EDK_DEFINE_NAMED_CMD(EDataStructure, 95, edatastructure_fnMapDelKeyValue, implement,
    (edk::command_desc{"删除键值对", "DelKeyValue",
        "删除对象中指定的键及其值。成功返回真，失败返回假。", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("键"))
