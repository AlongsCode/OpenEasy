#include "scaffold.hpp"

#include <ostream>

namespace fne_scaffold {

void WriteComponents(std::ostream& out, const abi::lib_info& library, std::string_view stem) {
    out << "#pragma once\n\n"
        << "#include \"library.hpp\"\n\n"
        << "#include <type_traits>\n\n"
        << "namespace support_components {\n";

    for (int index = 0; index < library.m_nDataTypeCount; ++index) {
        const auto& type = library.m_pDataType[index];
        if (!HasComponentInterface(type)) continue;

        const auto typeName = "Type" + std::to_string(index);
        const std::string_view english = type.m_szEgName ? type.m_szEgName : "";
        auto entry = std::string(stem) + '_' + std::string(IsIdentifier(english) ? english : typeName)
            + "_CreateUnit";
        if (!IsIdentifier(entry)) entry = "Support_" + entry;

        out << "\n// 组件 " << index << "「" << DisplayText(type.m_szName, library.m_nLanguage) << "」\n"
            << "struct " << typeName << " {\n"
            << "    static abi::hunit_t EDK_WINAPI " << entry << R"cpp((
        abi::byte_t* propertyData, std::int32_t propertySize,
        abi::dword_t style, abi::handle_t parent, std::uint32_t id, abi::handle_t menu,
        std::int32_t x, std::int32_t y, std::int32_t width, std::int32_t height,
        abi::dword_t formId, abi::dword_t unitId, abi::handle_t designer, abi::bool_t designMode) {
        // TODO 使用父窗口与属性数据创建组件，并返回组件句柄。
        return {};
    }

)cpp"
            << "    static_assert(std::is_same_v<decltype(&" << entry << "), abi::pfn_create_unit_t>);\n\n"
            << "    static abi::pfn_interface_t EDK_WINAPI GetInterface(abi::InterfaceId interfaceId) {\n"
            << "        if (interfaceId == abi::InterfaceId::CreateUnit)\n"
            << "            return reinterpret_cast<abi::pfn_interface_t>(&" << entry << ");\n"
            << "        return nullptr;\n"
            << "    }\n"
            << "};\n";
    }

    out << "\n} // namespace support_components\n";
}

} // namespace fne_scaffold
