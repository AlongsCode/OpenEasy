#include "scaffold.hpp"

#include <ostream>
#include <unordered_set>

namespace fne_scaffold {
namespace {

using abi::CommandState;

constexpr auto Lifecycle = CommandState::ObjectConstruct | CommandState::ObjectCopy | CommandState::ObjectFree;

bool HasObjectStorage(const abi::lib_data_type_info& type) {
    constexpr auto otherLayouts = abi::DataTypeState::Enum | abi::DataTypeState::WindowUnit |
                                  abi::DataTypeState::NoElementTable;
    if (abi::HasFlag(type.m_dwState, otherLayouts) || type.m_pfnGetInterface ||
        type.m_nEventCount || type.m_nPropertyCount || type.m_nElementCount != 1)
        return false;

    const auto& slot = type.m_pElementBegin[0];
    const bool hidden = abi::HasFlag(slot.m_dwState, abi::ElementState::Hidden) ||
        ((!slot.m_szName || !*slot.m_szName) && (!slot.m_szEgName || !*slot.m_szEgName));
    const bool pointerSized = slot.m_dtType == abi::sdt_int_ptr || slot.m_dtType == abi::sdt_ptr ||
        slot.m_dtType == (sizeof(void*) == 8 ? abi::sdt_int64 : abi::sdt_int) ||
        slot.m_dtType == (sizeof(void*) == 8 ? abi::sdt_uint64 : abi::sdt_uint32);
    return hidden && pointerSized && !slot.m_pArySpec &&
        (!abi::HasFlag(slot.m_dwState, abi::ElementState::HasDefaultValue) || slot.m_nDefault == 0);
}

bool HasObjectLifecycle(const abi::lib_info& library, int typeIndex,
                        const std::vector<int>& owners) {
    const auto& type = library.m_pDataType[typeIndex];
    auto found = CommandState::None;
    for (int index = 0; index < type.m_nCmdCount; ++index) {
        const auto id = type.m_pnCmdsIndex[index];
        const auto& command = library.m_pBeginCmdInfo[id];
        const auto kind = command.m_wState & Lifecycle;
        if (kind == CommandState::None) continue;

        if (owners[id] != typeIndex || command.m_shtCategory != -1 ||
            command.m_dtRetValType != abi::sdt_null || abi::HasFlag(found, kind))
            return false;
        switch (kind) {
        case CommandState::ObjectConstruct:
        case CommandState::ObjectFree:
            if (command.m_nArgCount != 0) return false;
            break;
        case CommandState::ObjectCopy:
            if (command.m_nArgCount != 1 || command.m_pBeginArgInfo[0].m_dtType !=
                    abi::local_type(static_cast<std::uint16_t>(typeIndex)))
                return false;
            break;
        default:
            return false;
        }
        found = found | kind;
    }
    return found == Lifecycle;
}

} // namespace

std::vector<CommandOwner> WriteClasses(std::ostream& out, const abi::lib_info& library) {
    constexpr int unowned = -1;
    constexpr int shared = -2;
    std::vector<int> owners(library.m_nCmdCount, unowned);
    for (int index = 0; index < library.m_nDataTypeCount; ++index) {
        const auto& type = library.m_pDataType[index];
        for (int member = 0; member < type.m_nCmdCount; ++member) {
            auto& owner = owners[type.m_pnCmdsIndex[member]];
            if (owner != index) owner = owner == unowned ? index : shared;
        }
    }

    std::vector<std::string> classNames(library.m_nDataTypeCount);
    std::unordered_set<std::string> used;
    for (int index = 0; index < library.m_nDataTypeCount; ++index) {
        const auto& type = library.m_pDataType[index];
        if (!HasObjectStorage(type) || !HasObjectLifecycle(library, index, owners)) continue;

        std::string name = type.m_szEgName ? type.m_szEgName : "";
        if (!IsIdentifier(name) || used.contains(name)) name = "Type" + std::to_string(index);
        while (!used.insert(name).second) name += '_';
        if (used.size() == 1) out << "\nnamespace support_types {\n";

        out << "\n// 类型 " << index << "「" << DisplayText(type.m_szName, library.m_nLanguage) << "」\n"
            << "struct " << name << " {\n"
            << "    // TODO 添加对象状态和方法。\n"
            << "};\n";
        classNames[index] = "support_types::" + name;
    }
    if (!used.empty()) out << "\n} // namespace support_types\n";

    std::vector<CommandOwner> commandClasses(owners.size());
    for (std::size_t id = 0; id < owners.size(); ++id) {
        const auto type = owners[id];
        if (type >= 0 && !classNames[type].empty()) commandClasses[id] = {classNames[type], type};
    }
    return commandClasses;
}

} // namespace fne_scaffold
