#include "scaffold.hpp"

#include <cstring>
#include <limits>
#include <ostream>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace fne_scaffold {
namespace {

constexpr int kMaxTableSize = 65535;

void CheckTable(std::string_view name, int count, const void* data)
{
    if (count < 0 || count > kMaxTableSize || (count != 0 && !data))
        throw std::runtime_error("Invalid SDK table: " + std::string(name));
}

enum class TypeBuilder { Abi, Enum, Class };

bool IsEnumItem(const abi::lib_data_type_element& row)
{
    return row.m_dtType == abi::sdt_int && !row.m_pArySpec &&
           row.m_dwState == abi::ElementState::HasDefaultValue &&
           row.m_nDefault >= (std::numeric_limits<std::int32_t>::min)() &&
           row.m_nDefault <= (std::numeric_limits<std::int32_t>::max)();
}

TypeBuilder SelectBuilder(const abi::lib_data_type_info& type)
{
    if (type.m_dwUnitBmpID || type.m_nEventCount || type.m_nPropertyCount || type.m_pfnGetInterface)
        return TypeBuilder::Abi;

    const auto flags = static_cast<abi::DataTypeState>(abi::Raw(type.m_dwState) & ~abi::os_all);
    if (flags == abi::DataTypeState::Enum && !type.m_nCmdCount && type.m_nElementCount) {
        for (int i = 0; i < type.m_nElementCount; ++i) {
            if (!IsEnumItem(type.m_pElementBegin[i]))
                return TypeBuilder::Abi;
        }
        return TypeBuilder::Enum;
    }
    if (flags != abi::DataTypeState::None || !type.m_nCmdCount || type.m_nElementCount != 1)
        return TypeBuilder::Abi;

    const auto& item = type.m_pElementBegin[0];
    constexpr auto handleType = sizeof(void*) == 8 ? abi::sdt_int64 : abi::sdt_int;
    if (item.m_dtType == handleType && !item.m_pArySpec && !item.m_szName &&
        !item.m_szEgName && !item.m_szExplain && item.m_dwState == abi::ElementState::None && !item.m_nDefault)
        return TypeBuilder::Class;
    return TypeBuilder::Abi;
}

void WriteOsArgument(std::ostream& out, abi::dword_t os)
{
    if (os == abi::os_win) return;
    out << ", ";
    if (!os) {
        out << "abi::Raw(abi::OsFlag::None)";
        return;
    }
    if (os == abi::os_all) {
        out << "abi::os_all";
        return;
    }
    for (const auto& [flag, label] : {std::pair{abi::os_win, "abi::os_win"},
                                     std::pair{abi::os_linux, "abi::os_linux"},
                                     std::pair{abi::os_unix, "abi::os_unix"}}) {
        if (!(os & flag)) continue;
        out << label;
        os &= ~flag;
        if (os) out << " | ";
    }
}

std::string PropertyOptions(const abi::unit_property& item, abi::lang language)
{
    const char* const start = item.m_szzPickStr;
    if (!start) return "nullptr";

    const char* end = start;
    if (item.m_shtType == abi::PropertyKind::FileName) {
        // 文件选取器规定了四个字段，标题或默认后缀可以为空。
        for (int field = 0; field < 4; ++field)
            end += std::strlen(end) + 1;
        --end; // C++ 字符串本身会补最后一个 NUL。
    } else {
        // 选项列表以空项结束，保留各项分隔符。
        while (*end) {
            end += std::strlen(end) + 1;
            if (end - start > kMaxTableSize)
                throw std::runtime_error("SDK property option list is too long");
        }
    }
    return CppString(std::string_view(start, static_cast<std::size_t>(end - start)), language);
}

void WriteProperties(std::ostream& out, const abi::lib_data_type_info& type,
                     abi::lang language)
{
    if (!type.m_nPropertyCount) return;
    out << "constexpr abi::unit_property properties[] = {\n";
    for (int i = 0; i < type.m_nPropertyCount; ++i) {
        const auto& row = type.m_pPropertyBegin[i];
        out << "    { .m_szName = " << CppString(row.m_szName, language)
            << ", .m_szEgName = " << CppString(row.m_szEgName, language) << ",\n"
            << "      .m_szExplain = " << CppString(row.m_szExplain, language)
            << ", .m_shtType = " << PropertyKindName(row.m_shtType) << ",\n"
            << "      .m_wState = " << PropertyFlags(row.m_wState)
            << ", .m_szzPickStr = " << PropertyOptions(row, language) << " },\n";
    }
    out << "};\n\n";
}

template<class Event>
void WriteEventTable(std::ostream& out, const Event* rows, int count, abi::lang language)
{
    constexpr bool modern = std::is_same_v<Event, abi::event_info2>;
    for (int i = 0; i < count; ++i) {
        const auto& row = rows[i];
        CheckTable("event arguments", row.m_nArgCount, row.m_pEventArgInfo);
        if (row.m_nArgCount == 0) continue;
        out << "constexpr abi::event_arg_info" << (modern ? "2 " : " ")
            << "event" << i << "Arguments[] = {\n";
        for (int a = 0; a < row.m_nArgCount; ++a) {
            const auto& argument = row.m_pEventArgInfo[a];
            out << "    { .m_szName = " << CppString(argument.m_szName, language)
                << ", .m_szExplain = " << CppString(argument.m_szExplain, language) << ",\n"
                << "      .m_dwState = " << EventArgFlags(argument.m_dwState);
            if constexpr (modern) out << ", .m_dtDataType = " << DataTypeName(argument.m_dtDataType);
            out << " },\n";
        }
        out << "};\n\n";
    }

    out << "constexpr abi::event_info" << (modern ? "2 " : " ") << "events[] = {\n";
    for (int i = 0; i < count; ++i) {
        const auto& row = rows[i];
        out << "    { .m_szName = " << CppString(row.m_szName, language)
            << ", .m_szExplain = " << CppString(row.m_szExplain, language) << ",\n"
            << "      .m_dwState = " << EventFlags(row.m_dwState)
            << ", .m_nArgCount = " << row.m_nArgCount << ",\n"
            << "      .m_pEventArgInfo = "
            << (row.m_nArgCount ? "event" + std::to_string(i) + "Arguments" : "nullptr");
        if constexpr (modern) out << ", .m_dtRetDataType = " << DataTypeName(row.m_dtRetDataType);
        out << " },\n";
    }
    out << "};\n\n";
}

bool IsModernEventTable(const abi::lib_data_type_info& type)
{
    // 读两个版本共同的状态字段，再按正确的记录步长遍历。
    static_assert(offsetof(abi::event_info, m_dwState) == offsetof(abi::event_info2, m_dwState));
    abi::EventState state{};
    const auto* bytes = reinterpret_cast<const char*>(type.m_pEventBegin);
    std::memcpy(&state, bytes + offsetof(abi::event_info, m_dwState), sizeof(state));
    return abi::HasFlag(state, abi::EventState::Version2);
}

void WriteEvents(std::ostream& out, const abi::lib_data_type_info& type,
                 abi::lang language)
{
    if (!type.m_nEventCount) return;
    if (IsModernEventTable(type)) {
        WriteEventTable(out, type.m_pEventBegin, type.m_nEventCount, language);
    } else {
        const auto* rows = reinterpret_cast<const abi::event_info*>(type.m_pEventBegin);
        WriteEventTable(out, rows, type.m_nEventCount, language);
    }
}

bool HasNumericDefault(abi::data_type_t type)
{
    switch (type) {
    case abi::sdt_byte:
    case abi::sdt_short:
    case abi::sdt_int:
    case abi::sdt_int64:
    case abi::sdt_int_ptr:
    case abi::sdt_float:
    case abi::sdt_double:
    case abi::sdt_bool:
        return true;
    default:
        return false;
    }
}

std::string ElementDefault(const abi::lib_data_type_element& row, abi::lang language,
                           bool isEnum, abi::ElementState& flags)
{
    if (!isEnum && !abi::HasFlag(flags, abi::ElementState::HasDefaultValue)) return "0";
    if (!row.m_pArySpec) {
        if (HasNumericDefault(row.m_dtType)) {
            if (row.m_nDefault == (std::numeric_limits<std::int64_t>::min)())
                return "(-9223372036854775807LL - 1)";
            return std::to_string(row.m_nDefault);
        }
        if (row.m_dtType == abi::sdt_text)
            return row.m_nDefault ? "reinterpret_cast<std::intptr_t>(" +
                CppString(reinterpret_cast<const char*>(row.m_nDefault), language) + ")" : "0";
    }

    // ABI 只定义非数组数字、逻辑与文本的默认值。
    flags = static_cast<abi::ElementState>(abi::Raw(flags) & ~abi::Raw(abi::ElementState::HasDefaultValue));
    return "0";
}

void WriteElements(std::ostream& out, const abi::lib_data_type_info& type,
                   abi::lang language, TypeBuilder builder)
{
    if (!type.m_nElementCount || builder == TypeBuilder::Class) return;
    for (int i = 0; i < type.m_nElementCount; ++i) {
        const auto* spec = type.m_pElementBegin[i].m_pArySpec;
        if (!spec) continue;
        constexpr unsigned kMaxArrayDimensions = 200;
        if (*spec == 0 || *spec > kMaxArrayDimensions)
            throw std::runtime_error("Invalid SDK array dimensions");
        const auto size = 1 + *spec * sizeof(std::int32_t);
        out << "constexpr abi::byte_t element" << i << "Dimensions[] = {";
        for (std::size_t b = 0; b < size; ++b)
            out << (b == 0 ? "" : ", ") << static_cast<unsigned>(spec[b]);
        out << "};\n\n";
    }

    const bool isEnum = abi::HasFlag(type.m_dwState, abi::DataTypeState::Enum);
    if (builder == TypeBuilder::Enum)
        out << "constexpr std::array elements{\n";
    else
        out << "const abi::lib_data_type_element elements[] = {\n";
    for (int i = 0; i < type.m_nElementCount; ++i) {
        const auto& row = type.m_pElementBegin[i];
        if (isEnum && IsEnumItem(row)) {
            out << "    edk::enum_item(" << CppString(row.m_szName, language) << ", "
                << CppString(row.m_szEgName, language) << ", " << row.m_nDefault << ", "
                << CppString(row.m_szExplain, language) << "),\n";
            continue;
        }
        const auto dimensions = row.m_pArySpec ?
            "element" + std::to_string(i) + "Dimensions" : "nullptr";
        auto flags = row.m_dwState;
        const auto defaultValue = ElementDefault(row, language, isEnum, flags);
        out << "    { .m_dtType = " << DataTypeName(row.m_dtType) << ", .m_pArySpec = " << dimensions << ",\n"
            << "      .m_szName = " << CppString(row.m_szName, language)
            << ", .m_szEgName = " << CppString(row.m_szEgName, language) << ",\n"
            << "      .m_szExplain = " << CppString(row.m_szExplain, language)
            << ", .m_dwState = " << ElementFlags(flags) << ", .m_nDefault = " << defaultValue << " },\n";
    }
    out << "};\n\n";
}

} // namespace

void WriteType(std::ostream& out, const abi::lib_info& library, std::int32_t index,
               std::string_view registry_stem)
{
    const auto& type = library.m_pDataType[index];
    const auto language = library.m_nLanguage;
    CheckTable("properties", type.m_nPropertyCount, type.m_pPropertyBegin);
    CheckTable("events", type.m_nEventCount, type.m_pEventBegin);

    out << "#include \"../" << (HasComponentInterface(type) ? "components.hpp" : "library.hpp")
        << "\"\n\n"
        << "// 类型 " << index << "「" << DisplayText(type.m_szName, language) << "」\n"
        << "namespace {\n\n";

    const auto builder = SelectBuilder(type);
    if (type.m_nCmdCount) {
        out << "// 原库成员命令的编号顺序。\n";
        if (builder == TypeBuilder::Class)
            out << "constexpr std::array<std::int32_t, " << type.m_nCmdCount << "> methods{";
        else
            out << "constexpr std::int32_t methods[] = {";
        for (int member = 0; member < type.m_nCmdCount; ++member)
            out << (member ? ", " : "") << type.m_pnCmdsIndex[member];
        out << "};\n\n";
    }
    WriteProperties(out, type, language);
    WriteEvents(out, type, language);
    WriteElements(out, type, language, builder);

    if (builder != TypeBuilder::Abi) {
        const bool isEnum = builder == TypeBuilder::Enum;
        out << "} // namespace\n\n"
            << (isEnum ? "EDK_DEFINE_ENUM(" : "EDK_DEFINE_CLASS_TYPE(")
            << registry_stem << ", " << index << ",\n    " << CppString(type.m_szName, language)
            << ", " << CppString(type.m_szEgName, language)
            << ", " << CppString(type.m_szExplain, language)
            << ", " << (isEnum ? "elements" : "methods");
        WriteOsArgument(out, abi::Raw(type.m_dwState) & abi::os_all);
        out << ")\n";
        return;
    }

    const bool legacyEvents = type.m_nEventCount && !IsModernEventTable(type);
    const auto* events = legacyEvents ? "reinterpret_cast<const abi::event_info2*>(events)" :
        type.m_nEventCount ? "events" : "nullptr";
    out << (legacyEvents ? "const" : "constexpr") << " abi::lib_data_type_info dataType{\n"
        << "    .m_szName = " << CppString(type.m_szName, language) << ",\n"
        << "    .m_szEgName = " << CppString(type.m_szEgName, language) << ",\n"
        << "    .m_szExplain = " << CppString(type.m_szExplain, language) << ",\n"
        << "    .m_nCmdCount = " << type.m_nCmdCount << ",\n"
        << "    .m_pnCmdsIndex = " << (type.m_nCmdCount ? "methods" : "nullptr") << ",\n"
        << "    .m_dwState = " << TypeFlags(type.m_dwState) << ",\n"
        << "    .m_dwUnitBmpID = " << type.m_dwUnitBmpID << "u,\n"
        << "    .m_nEventCount = " << type.m_nEventCount << ",\n"
        << "    .m_pEventBegin = " << events << ",\n"
        << "    .m_nPropertyCount = " << type.m_nPropertyCount << ",\n"
        << "    .m_pPropertyBegin = " << (type.m_nPropertyCount ? "properties" : "nullptr") << ",\n"
        << "    .m_pfnGetInterface = "
        << (HasComponentInterface(type) ? "&support_components::Type" + std::to_string(index) + "::GetInterface"
                                         : "nullptr") << ",\n"
        << "    .m_nElementCount = " << type.m_nElementCount << ",\n"
        << "    .m_pElementBegin = " << (type.m_nElementCount ? "elements" : "nullptr") << "\n"
        << "};\n\n} // namespace\n\n"
        << "EDK_REG_TYPE_RECORD(" << registry_stem << ", " << index << ", dataType)\n";
}

} // namespace fne_scaffold
