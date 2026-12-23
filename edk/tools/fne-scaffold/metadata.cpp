#include "scaffold.hpp"

#include "easyc/util/library_text.hpp"

#include <edk/text.hpp>

#include <bit>
#include <charconv>
#include <cmath>
#include <format>
#include <ostream>
#include <stdexcept>

namespace fne_scaffold {

std::string ReadStringList(const char* item, std::int32_t count) {
    if (!item) return {};

    // 类别表给出条数，依赖文件表以空项结束。编译器给生成的字面量追加最后一个 NUL。
    constexpr std::size_t maxBytes = 1024 * 1024;
    std::string bytes;
    for (std::int32_t index = 0; count < 0 ? *item != '\0' : index < count; ++index) {
        const std::string_view entry(item);
        if (entry.size() >= maxBytes - bytes.size())
            throw std::runtime_error("Support library string list exceeds 1 MiB");
        bytes.append(entry);
        bytes.push_back('\0');
        item += entry.size() + 1;
    }
    return bytes;
}

namespace {

std::string DependencyLiteral(std::string_view paths, abi::lang language) {
    std::string utf8;
    while (!paths.empty() && paths.front() != '\0') {
        const auto path = paths.substr(0, paths.find('\0'));
        // 静态链接器先把依赖路径当作 UTF-8 读。兼容按旧库语言写入的路径。
        if (edk::text::validate_utf8(path).valid)
            utf8 += path;
        else
            utf8 += easyc::text::DecodeLibraryText(path, language);
        utf8.push_back('\0');
        if (path.size() == paths.size()) break;
        paths.remove_prefix(path.size() + 1);
    }
    return CppString(utf8, abi::lang::utf8);
}

std::string ConstantNumber(double value) {
    if (!std::isfinite(value))
        return std::format("std::bit_cast<double>(std::uint64_t{{{:#x}ULL}})",
                           std::bit_cast<std::uint64_t>(value));

    char buffer[64];
    const auto converted = std::to_chars(buffer, buffer + sizeof(buffer), value, std::chars_format::general);
    if (converted.ec != std::errc{})
        throw std::runtime_error("Cannot format a numeric support library constant");
    std::string literal(buffer, converted.ptr);
    if (literal.find_first_of(".eE") == std::string::npos)
        literal += ".0";
    return literal;
}

std::string ConstantType(abi::ConstType type) {
    switch (type) {
    case abi::ConstType::Num: return "abi::ConstType::Num";
    case abi::ConstType::Bool: return "abi::ConstType::Bool";
    case abi::ConstType::Text: return "abi::ConstType::Text";
    }
    return std::format("static_cast<abi::ConstType>({})", abi::Raw(type));
}

} // namespace

void WriteConstant(std::ostream& out, const abi::lib_info& info, std::int32_t index,
                   std::string_view registry_stem) {
    const auto& value = info.m_pLibConst[index];
    const auto name = CppString(value.m_szName, info.m_nLanguage);
    const auto englishName = CppString(value.m_szEgName, info.m_nLanguage);
    const auto explanation = CppString(value.m_szExplain, info.m_nLanguage);
    const auto* text = value.m_shtType == abi::ConstType::Text ? value.m_szText : nullptr;
    const bool numeric = value.m_shtType == abi::ConstType::Num || value.m_shtType == abi::ConstType::Bool;

    out << "#include \"../library.hpp\"\n";
    if (numeric && !std::isfinite(value.m_dbValue)) out << "#include <bit>\n";
    const auto writeConstant = [&](std::string_view macro, std::string_view literal) {
        out << "\n" << macro << '(' << registry_stem << ", " << index << ",\n    " << name << ", " << englishName
            << ", " << literal << ", " << explanation << ");\n";
    };
    if (value.m_shtLayout == 1 && value.m_shtType == abi::ConstType::Num) {
        writeConstant("EDK_DEFINE_CONST_NUM", ConstantNumber(value.m_dbValue));
    } else if (value.m_shtLayout == 1 && value.m_shtType == abi::ConstType::Bool &&
               (value.m_dbValue == 1.0 || (value.m_dbValue == 0.0 && !std::signbit(value.m_dbValue)))) {
        writeConstant("EDK_DEFINE_CONST_BOOL", value.m_dbValue == 1.0 ? "true" : "false");
    } else if (value.m_shtLayout == 1 && value.m_shtType == abi::ConstType::Text) {
        writeConstant("EDK_DEFINE_CONST_TEXT", CppString(text, info.m_nLanguage));
    } else {
        out << "\nnamespace {\n\nconstexpr abi::lib_const_info constant{\n"
            << "    .m_szName = " << name << ",\n"
            << "    .m_szEgName = " << englishName << ",\n"
            << "    .m_szExplain = " << explanation << ",\n"
            << "    .m_shtLayout = " << value.m_shtLayout << ",\n"
            << "    .m_shtType = " << ConstantType(value.m_shtType) << ",\n"
            << "    .m_szText = " << CppString(text, info.m_nLanguage) << ",\n"
            << "    .m_dbValue = " << ConstantNumber(numeric ? value.m_dbValue : 0.0) << ",\n"
            << "};\n\n} // namespace\n\n"
            << "EDK_REG_CONST_RECORD(" << registry_stem << ", " << index << ", constant)\n";
    }
}

void WriteLibrary(std::ostream& out, const abi::lib_info& info, const Symbols& symbols,
                  std::string_view dependent_libs, std::string_view registry_stem) {
    out << "// 支持库身份和宿主通知。各源文件用 EDK 按原编号独立登记。\n"
           "#include \"library.hpp\"\n\n"
           "#ifndef __E_STATIC_LIB\n"
           "extern \"C\" abi::notify_ret_t EDK_WINAPI " << symbols.notify
        << "(abi::NotifyLib, abi::notify_param_t, abi::notify_param_t);\n\nnamespace {\n\n";

    // 使用基础 LIB_INFO。扩展插件和模板回调需要真实功能实现。
    constexpr auto unsupported = abi::LibState::LibInfo2 | abi::LibState::IdePlugin | abi::LibState::HasSuperTemplate;
    const auto flags = static_cast<abi::LibState>(abi::Raw(info.m_dwState) & ~abi::Raw(unsupported));
    const auto stringField = [&](const char* field, const char* value) {
        out << "    ." << field << " = " << CppString(value, info.m_nLanguage) << ",\n";
    };
    out << "constexpr abi::lib_info library = {\n"
           "    .m_dwLibFormatVer = abi::lib_format_ver,\n";
    stringField("m_szGuid", info.m_szGuid);
    out << "    .m_nMajorVersion = " << info.m_nMajorVersion << ",\n"
        << "    .m_nMinorVersion = " << info.m_nMinorVersion << ",\n"
        << "    .m_nBuildNumber = " << info.m_nBuildNumber << ",\n"
        << "    .m_nRqSysMajorVer = abi::kOpenEasySystemMajorVer,\n"
        << "    .m_nRqSysMinorVer = abi::kOpenEasySystemMinorVer,\n"
        << "    .m_nRqSysKrnlLibMajorVer = edk::kErtMajorVer,\n"
        << "    .m_nRqSysKrnlLibMinorVer = edk::kErtMinorVer,\n";
    stringField("m_szName", info.m_szName);
    out << "    .m_nLanguage = abi::lang::utf8,\n";
    stringField("m_szExplain", info.m_szExplain);
    out << "    .m_dwState = " << LibFlags(flags) << ",\n";
    stringField("m_szAuthor", info.m_szAuthor);
    stringField("m_szZipCode", info.m_szZipCode);
    stringField("m_szAddress", info.m_szAddress);
    stringField("m_szPhoto", info.m_szPhoto);
    stringField("m_szFax", info.m_szFax);
    stringField("m_szEmail", info.m_szEmail);
    stringField("m_szHomePage", info.m_szHomePage);
    stringField("m_szOther", info.m_szOther);

    out << "    .m_nDataTypeCount = " << info.m_nDataTypeCount << ",\n"
        << "    .m_nCategoryCount = " << info.m_nCategoryCount << ",\n"
        << "    .m_szzCategory = " << (info.m_nCategoryCount
               ? CppString(ReadStringList(info.m_szzCategory, info.m_nCategoryCount), info.m_nLanguage)
               : "nullptr") << ",\n"
        << "    .m_nCmdCount = " << info.m_nCmdCount << ",\n"
        << "    .m_pfnNotify = &" << symbols.notify << ",\n"
        << "    .m_nLibConstCount = " << info.m_nLibConstCount << ",\n"
        << "    .m_szzDependFiles = " << (info.m_szzDependFiles
               ? CppString(ReadStringList(info.m_szzDependFiles), info.m_nLanguage)
               : "nullptr") << ",\n"
        << "};\n\n} // namespace\n\n"
        << "EDK_DEFINE_SCANNED_GETNEWINF(" << registry_stem << ", library)\n"
           "#endif\n\n"
           "extern \"C\" abi::notify_ret_t EDK_WINAPI " << symbols.notify << "(\n"
           "    abi::NotifyLib message, abi::notify_param_t param1, abi::notify_param_t) {\n"
           "    switch (message) {\n"
           "    case abi::NotifyLib::SysNotifyFunction:\n"
           "        edk::host::set_notify_sys(reinterpret_cast<abi::pfn_notify_sys_t>(param1));\n"
           "        return abi::nr_ok;\n"
           "#ifndef __E_STATIC_LIB\n"
           "    case abi::NotifyLib::GetCmdFuncNames: {\n"
           "        const auto& names = edk_auto_" << registry_stem << "::ensure_ready().cmd_syms;\n"
           "        return names.empty() ? abi::nr_err : reinterpret_cast<abi::notify_ret_t>(names.data());\n"
           "    }\n"
           "    case abi::NotifyLib::GetNotifyLibFuncName:\n"
           "        return reinterpret_cast<abi::notify_ret_t>("
        << CppString(symbols.notify, abi::lang::utf8) << ");\n";
    if (!dependent_libs.empty()) {
        out << "    case abi::NotifyLib::GetDependentLibs:\n"
               "        return reinterpret_cast<abi::notify_ret_t>("
            << DependencyLiteral(dependent_libs, info.m_nLanguage) << ");\n";
    }
    out << "#endif\n"
           "    default:\n"
           "        return abi::nr_err;\n"
           "    }\n"
           "}\n";
}

} // namespace fne_scaffold
