#include "easyc/program/types.hpp"

namespace easyc::program {

namespace {

struct TypeInfo {
    u32 id;
    std::string_view name;
    std::string_view english;
    u32 size;
};

constexpr TypeInfo kTypes[] = {
    {TypeId(BuiltinType::Byte), "字节型", "byte", 1},
    {TypeId(BuiltinType::Short), "短整数型", "short", 2},
    {TypeId(BuiltinType::Int), "整数型", "int", 4},
    {TypeId(BuiltinType::Int64), "长整数型", "int64", 8},
    {TypeId(BuiltinType::Float), "小数型", "float", 4},
    {TypeId(BuiltinType::Double), "双精度小数型", "double", 8},
    {TypeId(BuiltinType::UInt32), "正整数型", "uint32", 4},
    {TypeId(BuiltinType::UInt64), "长正整数型", "uint64", 8},
    {TypeId(BuiltinType::UInt16), "短正整数型", "uint16", 2},
    {TypeId(BuiltinType::PlatformInt), "平台整数型", "intptr", 0},
    {TypeId(BuiltinType::PlatformUInt), "平台正整数型", "uintptr", 0},
    {TypeId(BuiltinType::Bool), "逻辑型", "bool", 2},
    {TypeId(BuiltinType::DateTime), "日期时间型", "date", 8},
    {TypeId(BuiltinType::Text), "文本型", "text", 4},
    {TypeId(BuiltinType::Bin), "字节集", "bin", 4},
    {TypeId(BuiltinType::SubPtr), "子程序指针", "SubPtr", 4},
    {TypeId(BuiltinType::Statement), "条件语句型", "statement", 0},
    {TypeId(BuiltinType::All), "通用型", "all", 0},
    {TypeId(BuiltinType::None), "无", "null", 0},
};

const TypeInfo* Find(u32 id) {
    for (const auto& type : kTypes)
        if (type.id == id)
            return &type;
    return nullptr;
}

}  // namespace

bool IsBuiltinType(u32 id) { return Find(id) != nullptr; }

std::string_view BuiltinTypeName(u32 id) {
    const TypeInfo* type = Find(id);
    return type ? type->name : std::string_view();
}

std::string_view BuiltinTypeEnglish(u32 id) {
    const TypeInfo* type = Find(id);
    return type ? type->english : std::string_view();
}

u32 BuiltinTypeSize(u32 id) {
    const TypeInfo* type = Find(id);
    return type ? type->size : 0;
}

u32 BuiltinSlotDwords(u32 id, bool pointer64) {
    if (id == TypeId(BuiltinType::Statement))
        return 2;
    if (id == TypeId(BuiltinType::PlatformInt) || id == TypeId(BuiltinType::PlatformUInt) ||
        id == TypeId(BuiltinType::Text) || id == TypeId(BuiltinType::Bin) ||
        id == TypeId(BuiltinType::SubPtr))
        return pointer64 ? 2u : 1u;
    const auto bytes = BuiltinTypeSize(id);
    constexpr auto dwordBytes = static_cast<u32>(sizeof(u32));
    return (bytes + dwordBytes - 1) / dwordBytes;
}

}  // namespace easyc::program
