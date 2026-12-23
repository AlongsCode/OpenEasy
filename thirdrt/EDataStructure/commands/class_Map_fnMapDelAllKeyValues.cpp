#include "../library.hpp"

// 命令 96「删除所有键值对」
// 所属类 support_types::Map

namespace {
    bool implement(edk::self<support_types::Map> self) {
        auto* map = eds::self_get(self);
        return map ? map->del_all() : false;
    }
} // namespace

EDK_DEFINE_NAMED_CMD(EDataStructure, 96, edatastructure_fnMapDelAllKeyValues, implement,
    (edk::command_desc{"删除所有键值对", "DelAllKeyValues",
        "", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}))
