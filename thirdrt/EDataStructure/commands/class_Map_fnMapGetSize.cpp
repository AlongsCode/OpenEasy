#include "../library.hpp"

// 命令 93「取键值数」
// 所属类 support_types::Map

namespace {
    std::int32_t implement(edk::self<support_types::Map> self) {
        const auto* map = eds::self_get(self);
        return map ? map->size() : 0;
    }
} // namespace

EDK_DEFINE_NAMED_CMD(EDataStructure, 93, edatastructure_fnMapGetSize, implement,
    (edk::command_desc{"取键值数", "GetSize",
        "返回对象中“键-值”对的个数。", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}))
