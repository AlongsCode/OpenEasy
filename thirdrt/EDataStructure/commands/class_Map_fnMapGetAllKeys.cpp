#include "../library.hpp"

// 命令 94「取所有键」
// 所属类 support_types::Map

namespace {
    std::vector<edk::bytes> implement(edk::self<support_types::Map> self) {
        const auto* map = eds::self_get(self);
        return map ? map->get_all_keys() : std::vector<edk::bytes>{};
    }
} // namespace

EDK_DEFINE_NAMED_CMD(EDataStructure, 94, edatastructure_fnMapGetAllKeys, implement,
    (edk::command_desc{"取所有键", "GetAllKeys",
        "返回由所有键组合的字节集数组。", -1, abi::CommandState::ReturnArray | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}))
