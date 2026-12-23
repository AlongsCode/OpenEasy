#include "easyc/program/remap.hpp"

namespace easyc::program {

void IdMap::Add(u32 from, u32 to) {
    if (from == 0 || to == 0 || from == to)
        return;
    map_.emplace(from, to);
}

void IdMap::AddLibrary(u16 source, u16 target) {
    if (source != target)
        libraries_.emplace(source, target);
}

u16 IdMap::Library(u16 slot) const {
    const auto found = libraries_.find(slot);
    return found == libraries_.end() ? slot : found->second;
}

u32 IdMap::Type(u32 type) const {
    const u32 index = type >> 16;
    if (index == 0 || (type & 0xFF000000u))
        return Apply(type);
    return ((u32{Library(static_cast<u16>(index - 1))} + 1) << 16) | (type & 0xFFFFu);
}

u32 IdMap::Apply(u32 id) const {
    const auto found = map_.find(id);
    return found == map_.end() ? id : found->second;
}

bool IdMap::Contains(u32 id) const { return map_.find(id) != map_.end(); }

void ApplyIdMap(Argument& argument, const IdMap& map) {
    using Kind = Argument::Kind;
    switch (argument.kind) {
        case Kind::Variable:
            argument.id = map.Apply(argument.id);
            break;
        case Kind::Constant:
            if (argument.token == 0x1C && (argument.id & 0xFFFFu)) {
                const auto slot = static_cast<u16>((argument.id & 0xFFFFu) - 1);
                argument.id = (argument.id & 0xFFFF0000u) | (u32{map.Library(slot)} + 1);
                break;
            }
            argument.id = map.Apply(argument.id);
            break;
        case Kind::Member:
            // 成员号可能是类成员变量/方法的声明 id（0x15…），也可能是组件属性序号（不会命中）。
            argument.id = map.Apply(argument.id);
            argument.owner = map.Type(argument.owner);  // 所属类型/程序集 id
            break;
        case Kind::Call:
            argument.library = map.Library(argument.library);
            if (argument.library == 0xFFFDu || argument.library == 0xFFFEu)
                argument.command = map.Apply(argument.command);
            break;
        default:
            if (argument.token == eobjparse::program::TokenByte(eobjparse::program::Token::SdkTypeElement))
                argument.owner = map.Type(argument.owner);
            break;
    }
    for (auto& child : argument.args)
        ApplyIdMap(child, map);
    for (auto& child : argument.accessors)
        ApplyIdMap(child, map);
    for (auto& child : argument.receiver)
        ApplyIdMap(child, map);
}

void ApplyIdMap(Statement& statement, const IdMap& map) {
    if (statement.hasCall)
        statement.library = map.Library(statement.library);
    if (statement.hasCall && (statement.library == 0xFFFDu || statement.library == 0xFFFEu))
        statement.command = map.Apply(statement.command);
    for (auto& argument : statement.arguments)
        ApplyIdMap(argument, map);
    ApplyIdMap(statement.receiver, map);
}

}  // namespace easyc::program
