#include "easy_lang/decl_line.hpp"
#include "easy_lang/lexer.hpp"

#include "edk/abi.hpp"
#include "edk/attributes.hpp"
#include "eobjparse/sections/compile_conditions.hpp"
#include "eobjparse/sections/extended_attributes.hpp"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <limits>

namespace easy_lang {

namespace {

std::string_view trim_decl_sv(std::string_view s) noexcept {
    while (!s.empty()) {
        if (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n') {
            s.remove_prefix(1);
        } else if (s.starts_with("\xE3\x80\x80")) { // full-width space U+3000
            s.remove_prefix(3);
        } else {
            break;
        }
    }
    while (!s.empty()) {
        if (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n') {
            s.remove_suffix(1);
        } else if (s.size() >= 3u && s.ends_with("\xE3\x80\x80")) {
            s.remove_suffix(3);
        } else {
            break;
        }
    }
    return s;
}

std::string trim_decl_str(std::string_view s) {
    return std::string(trim_decl_sv(s));
}

// 仅在实现文件内部按列切分，外部调用方只访问具名字段。
std::vector<std::string> split_decl_columns_impl(std::string_view text, size_t max_fields) {
    std::vector<std::string> out;
    while (out.size() + 1u < max_fields) {
        size_t comma = std::string_view::npos;
        size_t comma_len = 1u;
        bool in_ascii = false;
        int cn_depth = 0;
        for (size_t i = 0; i < text.size(); ++i) {
            if (text[i] == '"' && cn_depth == 0) {
                in_ascii = !in_ascii;
            } else if (!in_ascii && text.substr(i).starts_with("\xE2\x80\x9C")) { // “
                ++cn_depth;
                i += 2u;
            } else if (!in_ascii && cn_depth > 0 && text.substr(i).starts_with("\xE2\x80\x9D")) { // ”
                --cn_depth;
                i += 2u;
            } else if (!in_ascii && cn_depth == 0 && text[i] == ',') {
                comma = i;
                comma_len = 1u;
                break;
            } else if (!in_ascii && cn_depth == 0 && text.substr(i).starts_with("\xEF\xBC\x8C")) { // ，
                comma = i;
                comma_len = 3u;
                break;
            }
        }
        if (comma == std::string_view::npos) break;
        out.push_back(trim_decl_str(text.substr(0, comma)));
        text.remove_prefix(comma + comma_len);
    }
    out.push_back(trim_decl_str(text));
    return out;
}

bool parse_unsigned_literal(std::string_view text, uint64_t& value) noexcept {
    if (text.empty()) return false;
    const bool hex = text.starts_with("0x") || text.starts_with("0X");
    if (hex) text.remove_prefix(2);
    if (text.empty()) return false;
    const char* end = text.data() + text.size();
    const auto res = std::from_chars(text.data(), end, value, hex ? 16 : 10);
    return res.ec == std::errc{} && res.ptr == end;
}

bool parse_wide_uint64_literal(std::string_view text, uint64_t& value) noexcept {
    return parse_unsigned_literal(text, value) &&
           value >= (uint64_t{1} << std::numeric_limits<double>::digits);
}

} // namespace

// ----------------------------------------------------------------------------
// 声明指令识别与单行解析函数
// ----------------------------------------------------------------------------

bool starts_with_decl_directive(std::string_view line, std::string_view keyword) noexcept {
    if (!line.starts_with(keyword)) return false;
    line.remove_prefix(keyword.size());
    return line.empty() || line.front() == ' ' || line.front() == '\t' ||
           line.front() == ',' || line.front() == '(' ||
           line.starts_with("\xEF\xBC\x8C") || // ，
           line.starts_with("\xE3\x80\x80") || // full-width space
           line.starts_with("\xEF\xBC\x88");   // （
}

std::optional<AssemblyHeaderDecl> parse_assembly_header_line(std::string_view line) {
    const std::string_view t = trim_decl_sv(line);
    const bool explicit_class = starts_with_decl_directive(t, ".类");
    const bool is_assembly = !explicit_class &&
                             starts_with_decl_directive(t, ".程序集") &&
                             !starts_with_decl_directive(t, ".程序集变量");
    if (!explicit_class && !is_assembly) return std::nullopt;

    const size_t kw_len = explicit_class ? std::string_view(".类").size()
                                         : std::string_view(".程序集").size();
    const auto cols = split_decl_columns_impl(t.substr(kw_len), 4u);
    AssemblyHeaderDecl out;
    out.explicit_class = explicit_class;
    if (!cols.empty()) out.name = cols[0];
    if (cols.size() > 3u) out.remark = cols[3];
    return out;
}

std::optional<ClassHeaderDecl> parse_class_header_line(std::string_view line,
                                                       bool accept_legacy_assembly) {
    const std::string_view t = trim_decl_sv(line);
    const bool explicit_class = starts_with_decl_directive(t, ".类");
    const bool legacy_assembly = !explicit_class && accept_legacy_assembly &&
                                 starts_with_decl_directive(t, ".程序集") &&
                                 !starts_with_decl_directive(t, ".程序集变量");
    if (!explicit_class && !legacy_assembly) return std::nullopt;

    const size_t kw_len = explicit_class ? std::string_view(".类").size()
                                         : std::string_view(".程序集").size();
    const auto cols = split_decl_columns_impl(t.substr(kw_len), 4u);
    ClassHeaderDecl out;
    if (!cols.empty()) out.name = cols[0];
    if (cols.size() > 1u) out.base_class = cols[1];
    if (cols.size() > 2u && cols[2].find("公开") != std::string::npos) out.is_public = true;
    if (cols.size() > 3u) out.remark = cols[3];
    return out;
}

std::optional<AssemblyVarDecl> parse_assembly_var_line(std::string_view line) {
    const std::string_view t = trim_decl_sv(line);
    if (!starts_with_decl_directive(t, ".程序集变量")) return std::nullopt;

    const auto cols = split_decl_columns_impl(t.substr(std::string_view(".程序集变量").size()), 5u);
    AssemblyVarDecl out;
    if (!cols.empty()) out.name = cols[0];
    if (cols.size() > 1u) out.type_name = cols[1];
    if (cols.size() > 2u && cols[2].find("公开") != std::string::npos) out.is_public = true;
    if (cols.size() > 3u) out.array_bounds_spec = cols[3];
    if (cols.size() > 4u) out.remark = cols[4];
    return out;
}

std::optional<SubHeaderDecl> parse_sub_header_line(std::string_view line) {
    const std::string_view t = trim_decl_sv(line);
    if (!starts_with_decl_directive(t, ".子程序")) return std::nullopt;

    // 固定 4 列（名称, 返回值, 公开, 备注），保留备注内的逗号，易包由 .属性 易包 控制
    const auto cols = split_decl_columns_impl(t.substr(std::string_view(".子程序").size()), 4u);
    SubHeaderDecl out;
    if (!cols.empty()) out.name = cols[0];
    if (cols.size() > 1u) out.return_type = cols[1];
    if (cols.size() > 2u && cols[2].find("公开") != std::string::npos) out.is_public = true;
    if (cols.size() > 3u) out.remark = cols[3];
    return out;
}

std::optional<ParamDecl> parse_param_line(std::string_view line) {
    const std::string_view t = trim_decl_sv(line);
    if (!starts_with_decl_directive(t, ".参数")) return std::nullopt;

    const auto cols = split_decl_columns_impl(t.substr(std::string_view(".参数").size()), 4u);
    ParamDecl out;
    if (!cols.empty()) out.name = cols[0];
    if (cols.size() > 1u) out.type_name = cols[1];
    if (cols.size() > 2u) {
        if (cols[2].find("参考") != std::string::npos || cols[2].find("传址") != std::string::npos) {
            out.by_ref = true;
        }
        if (cols[2].find("可空") != std::string::npos) out.optional = true;
        if (cols[2].find("数组") != std::string::npos) out.is_array = true;
    }
    if (cols.size() > 3u) out.remark = cols[3];
    return out;
}

std::optional<LocalVarDecl> parse_local_var_line(std::string_view line) {
    const std::string_view t = trim_decl_sv(line);
    if (!starts_with_decl_directive(t, ".局部变量")) return std::nullopt;

    const auto cols = split_decl_columns_impl(t.substr(std::string_view(".局部变量").size()), 5u);
    LocalVarDecl out;
    if (!cols.empty()) out.name = cols[0];
    if (cols.size() > 1u) out.type_name = cols[1];
    if (cols.size() > 2u && cols[2].find("静态") != std::string::npos) out.is_static = true;
    if (cols.size() > 3u) out.array_bounds_spec = cols[3];
    if (cols.size() > 4u) out.remark = cols[4];
    return out;
}

std::optional<AttrDirectiveDecl> parse_attr_directive_line(std::string_view line) {
    const std::string_view t = trim_decl_sv(line);
    if (!starts_with_decl_directive(t, ".属性")) return std::nullopt;

    const auto cols = split_decl_columns_impl(t.substr(std::string_view(".属性").size()), 2u);
    AttrDirectiveDecl out;
    if (!cols.empty()) {
        out.name = eobjparse::sections::NormalizeAttributeName(cols[0]);
        if (eobjparse::sections::IsEnableCondition(out.name)) {
            out.name = "启用条件";
        }
    }
    if (cols.size() > 1u) {
        out.has_value = true;
        out.value = cols[1];
    }
    return out;
}

std::optional<GlobalVarDecl> parse_global_var_line(std::string_view line) {
    const std::string_view t = trim_decl_sv(line);
    if (!starts_with_decl_directive(t, ".全局变量")) return std::nullopt;

    const auto cols = split_decl_columns_impl(t.substr(std::string_view(".全局变量").size()), 5u);
    GlobalVarDecl out;
    if (!cols.empty()) out.name = cols[0];
    if (cols.size() > 1u) out.type_name = cols[1];
    if (cols.size() > 2u && cols[2].find("公开") != std::string::npos) out.is_public = true;
    if (cols.size() > 3u) out.array_bounds_spec = cols[3];
    if (cols.size() > 4u) out.remark = cols[4];
    return out;
}

std::optional<DataTypeHeaderDecl> parse_datatype_header_line(std::string_view line) {
    const std::string_view t = trim_decl_sv(line);
    if (!starts_with_decl_directive(t, ".数据类型")) return std::nullopt;

    const auto cols = split_decl_columns_impl(t.substr(std::string_view(".数据类型").size()), 3u);
    DataTypeHeaderDecl out;
    if (!cols.empty()) out.name = cols[0];
    if (cols.size() > 1u && cols[1].find("公开") != std::string::npos) out.is_public = true;
    if (cols.size() > 2u) out.remark = cols[2];
    return out;
}

std::optional<DataTypeMemberDecl> parse_datatype_member_line(std::string_view line) {
    const std::string_view t = trim_decl_sv(line);
    if (!starts_with_decl_directive(t, ".成员")) return std::nullopt;

    const auto cols = split_decl_columns_impl(t.substr(std::string_view(".成员").size()), 5u);
    DataTypeMemberDecl out;
    if (!cols.empty()) out.name = cols[0];
    if (cols.size() > 1u) out.type_name = cols[1];
    if (cols.size() > 2u && cols[2].find("传址") != std::string::npos) out.by_ref = true;
    if (cols.size() > 3u) out.array_bounds_spec = cols[3];
    if (cols.size() > 4u) out.remark = cols[4];
    return out;
}

std::optional<DllCommandDecl> parse_dll_command_line(std::string_view line) {
    const std::string_view t = trim_decl_sv(line);
    if (!starts_with_decl_directive(t, ".DLL命令")) return std::nullopt;

    const std::string_view rest = t.substr(std::string_view(".DLL命令").size());
    const auto cols6 = split_decl_columns_impl(rest, 6u);
    DllCommandDecl out;
    if (!cols6.empty()) out.name = cols6[0];
    if (cols6.size() > 1u) out.return_type = cols6[1];
    if (cols6.size() >= 3u && is_quoted_decl_literal(cols6[2])) {
        // 经典 6 列内联写法：.DLL命令 名称, 返回值, "库文件", "入口名", [公开], [备注]
        out.is_inline_6col = true;
        out.library = unquote_decl_literal(cols6[2]);
        if (cols6.size() > 3u) out.api = unquote_decl_literal(cols6[3]);
        if (cols6.size() > 4u && cols6[4].find("公开") != std::string::npos) out.is_public = true;
        if (cols6.size() > 5u) out.remark = cols6[5];
    } else {
        const auto cols4 = split_decl_columns_impl(rest, 4u);
        if (cols4.size() > 2u && cols4[2].find("公开") != std::string::npos) out.is_public = true;
        if (cols4.size() > 3u) out.remark = cols4[3];
    }
    return out;
}

std::optional<std::string> parse_dll_library_line(std::string_view line) {
    const std::string_view t = trim_decl_sv(line);
    if (!starts_with_decl_directive(t, ".DLL库")) return std::nullopt;
    return unquote_decl_literal(t.substr(std::string_view(".DLL库").size()));
}

std::optional<std::string> parse_dll_entry_line(std::string_view line) {
    const std::string_view t = trim_decl_sv(line);
    if (!starts_with_decl_directive(t, ".DLL入口")) return std::nullopt;
    return unquote_decl_literal(t.substr(std::string_view(".DLL入口").size()));
}

std::optional<DllParamDecl> parse_dll_param_line(std::string_view line,
                                                 bool accept_legacy_param) {
    const std::string_view t = trim_decl_sv(line);
    const bool is_dll_param = starts_with_decl_directive(t, ".DLL参数");
    const bool is_legacy_param = !is_dll_param && accept_legacy_param &&
                                 starts_with_decl_directive(t, ".参数");
    if (!is_dll_param && !is_legacy_param) return std::nullopt;

    const size_t kw_len = is_dll_param ? std::string_view(".DLL参数").size()
                                       : std::string_view(".参数").size();
    const auto cols = split_decl_columns_impl(t.substr(kw_len), is_dll_param ? 5u : 4u);
    DllParamDecl out;
    out.is_explicit_dll_param = is_dll_param;
    if (!cols.empty()) out.name = cols[0];
    if (cols.size() > 1u) out.type_name = cols[1];
    if (cols.size() > 2u &&
        (cols[2].find("传址") != std::string::npos || cols[2].find("参考") != std::string::npos)) {
        out.by_ref = true;
    }
    if ((cols.size() > 2u && cols[2].find("数组") != std::string::npos) ||
        (is_dll_param && cols.size() > 3u && cols[3].find("数组") != std::string::npos)) {
        out.is_array = true;
    }
    const size_t remark_col = is_dll_param ? 4u : 3u;
    if (cols.size() > remark_col) out.remark = cols[remark_col];
    return out;
}

std::optional<ResourceConstantDecl> parse_resource_constant_line(std::string_view line) {
    const std::string_view t = trim_decl_sv(line);
    edk::ids::ResourceKind rkind = edk::ids::ResourceKind::Constant;
    size_t kw_len = 0u;
    if (starts_with_decl_directive(t, ".常量")) {
        rkind = edk::ids::ResourceKind::Constant;
        kw_len = std::string_view(".常量").size();
    } else if (starts_with_decl_directive(t, ".图片资源")) {
        rkind = edk::ids::ResourceKind::Picture;
        kw_len = std::string_view(".图片资源").size();
    } else if (starts_with_decl_directive(t, ".图片")) {
        rkind = edk::ids::ResourceKind::Picture;
        kw_len = std::string_view(".图片").size();
    } else if (starts_with_decl_directive(t, ".资源")) {
        rkind = edk::ids::ResourceKind::Picture;
        kw_len = std::string_view(".资源").size();
    } else if (starts_with_decl_directive(t, ".声音资源")) {
        rkind = edk::ids::ResourceKind::Sound;
        kw_len = std::string_view(".声音资源").size();
    } else if (starts_with_decl_directive(t, ".声音")) {
        rkind = edk::ids::ResourceKind::Sound;
        kw_len = std::string_view(".声音").size();
    } else {
        return std::nullopt;
    }

    const auto cols = split_decl_columns_impl(t.substr(kw_len), 4u);
    ResourceConstantDecl out;
    out.kind = rkind;
    if (!cols.empty()) out.name = cols[0];
    if (cols.size() > 1u) {
        out.has_value = true;
        out.raw_value = cols[1];
    }
    if (cols.size() > 2u && cols[2].find("公开") != std::string::npos) out.is_public = true;
    if (cols.size() > 3u) out.remark = cols[3];
    return out;
}

// ----------------------------------------------------------------------------
// 规范头格式化辅助
// ----------------------------------------------------------------------------

std::string format_assembly_header_line(const AssemblyHeaderDecl& decl) {
    std::string out = ".程序集 ";
    out += decl.name;
    if (!decl.remark.empty()) {
        out += ", , , ";
        out += decl.remark;
    }
    return out;
}

std::string format_class_header_line(const ClassHeaderDecl& decl) {
    std::string out = ".类 ";
    out += decl.name;
    if (!decl.remark.empty()) {
        out += ", ";
        out += decl.base_class;
        out += ", ";
        if (decl.is_public) out += "公开";
        out += ", ";
        out += decl.remark;
    } else if (decl.is_public) {
        out += ", ";
        out += decl.base_class;
        out += ", 公开";
    } else if (!decl.base_class.empty()) {
        out += ", ";
        out += decl.base_class;
    }
    return out;
}

// ----------------------------------------------------------------------------
// 共享声明辅助
// ----------------------------------------------------------------------------

uint32_t builtin_type_id_from_name(std::string_view name) noexcept {
    using SDT = edk::abi::SystemDataType;
    if (name == "字节型")       return edk::abi::Raw(SDT::Byte);
    if (name == "短整数型")     return edk::abi::Raw(SDT::Short);
    if (name == "整数型")       return edk::abi::Raw(SDT::Int);
    if (name == "长整数型")     return edk::abi::Raw(SDT::Int64);
    if (name == "小数型")       return edk::abi::Raw(SDT::Float);
    if (name == "双精度小数型") return edk::abi::Raw(SDT::Double);
    if (name == "逻辑型")       return edk::abi::Raw(SDT::Bool);
    if (name == "日期时间型")   return edk::abi::Raw(SDT::DateTime);
    if (name == "子程序指针")   return edk::abi::Raw(SDT::SubPtr);
    if (name == "文本型")       return edk::abi::Raw(SDT::Text);
    if (name == "字节集")       return edk::abi::Raw(SDT::Bin);
    if (name == "通用型")       return edk::abi::Raw(SDT::All);
    if (name == "条件语句型")   return edk::abi::Raw(SDT::Statement);
    if (name == "短正整数型" || name == "无符号短整数型")   return edk::abi::Raw(SDT::UInt16);
    if (name == "正整数型" || name == "无符号整数型")       return edk::abi::Raw(SDT::UInt32);
    if (name == "长正整数型" || name == "无符号长整数型")   return edk::abi::Raw(SDT::UInt64);
    if (name == "平台整数型" || name == "整数指针型")       return edk::abi::Raw(SDT::PlatformInt);
    if (name == "平台正整数型" || name == "无符号平台整数型" || name == "指针型")
                                                            return edk::abi::Raw(SDT::PlatformUInt);
    return 0u;
}

bool is_quoted_decl_literal(std::string_view raw) noexcept {
    raw = trim_decl_sv(raw);
    return (raw.size() >= 2u && raw.front() == '"' && raw.back() == '"') ||
           (raw.size() >= 6u &&
            raw.starts_with("\xE2\x80\x9C") && raw.ends_with("\xE2\x80\x9D"));
}

std::string unquote_decl_literal(std::string_view raw) {
    raw = trim_decl_sv(raw);
    if (raw.size() >= 2u && raw.front() == '"' && raw.back() == '"') {
        return std::string(raw.substr(1u, raw.size() - 2u));
    }
    if (raw.size() >= 6u &&
        raw.starts_with("\xE2\x80\x9C") && raw.ends_with("\xE2\x80\x9D")) {
        return std::string(raw.substr(3u, raw.size() - 6u));
    }
    return std::string(raw);
}

std::vector<uint32_t> parse_decl_array_bounds(std::string_view spec) {
    std::vector<uint32_t> bounds;
    std::string_view text = trim_decl_sv(spec);
    if (text.size() >= 2u && text.front() == '"' && text.back() == '"') {
        text = trim_decl_sv(text.substr(1u, text.size() - 2u));
    } else if (text.size() >= 6u &&
               text.starts_with("\xE2\x80\x9C") && text.ends_with("\xE2\x80\x9D")) {
        text = trim_decl_sv(text.substr(3u, text.size() - 6u));
    }
    if (text.empty()) return bounds;

    std::string norm;
    norm.reserve(text.size());
    for (size_t i = 0; i < text.size();) {
        if (text.substr(i).starts_with("\xEF\xBC\x8C")) { // ，
            norm.push_back(',');
            i += 3u;
        } else {
            norm.push_back(text[i++]);
        }
    }

    size_t pos = 0u;
    while (pos < norm.size()) {
        size_t comma = norm.find(',', pos);
        if (comma == std::string::npos) comma = norm.size();
        const std::string_view seg = trim_decl_sv(std::string_view(norm).substr(pos, comma - pos));
        if (!seg.empty()) {
            uint32_t bound = 0u;
            const auto res = std::from_chars(seg.data(), seg.data() + seg.size(), bound, 10);
            if (res.ec == std::errc{} && res.ptr == seg.data() + seg.size()) {
                bounds.push_back(bound);
            }
        }
        pos = (comma < norm.size()) ? (comma + 1u) : norm.size();
    }
    return bounds;
}

void apply_decl_array_bounds(std::string_view spec,
                             eobjparse::sections::Variable& v,
                             uint8_t max_dimensions) {
    v.arrayBounds = parse_decl_array_bounds(spec);
    v.dimensions = static_cast<uint8_t>(std::min<size_t>(v.arrayBounds.size(), max_dimensions));
}

std::string format_decl_array_bounds(const eobjparse::sections::Variable& v) {
    if (v.arrayBounds.empty()) return {};
    std::string out = "\"";
    for (size_t i = 0; i < v.arrayBounds.size(); ++i) {
        if (i > 0u) out.push_back(',');
        out += std::to_string(v.arrayBounds[i]);
    }
    out.push_back('"');
    return out;
}

eobjparse::sections::ConstantValue parse_decl_constant_literal(std::string_view raw,
                                                               edk::ids::ResourceKind rkind) {
    eobjparse::sections::ConstantValue cv;
    raw = trim_decl_sv(raw);
    if (rkind == edk::ids::ResourceKind::Picture || rkind == edk::ids::ResourceKind::Sound) {
        cv.kind = eobjparse::sections::ConstantValue::Kind::Text;
        cv.text = unquote_decl_literal(raw);
        return cv;
    }
    if (raw.empty()) {
        cv.kind = eobjparse::sections::ConstantValue::Kind::Empty;
        return cv;
    }
    if (raw == "真" || raw == "true") {
        cv.kind = eobjparse::sections::ConstantValue::Kind::Boolean;
        cv.booleanRaw = 1;
        return cv;
    }
    if (raw == "假" || raw == "false") {
        cv.kind = eobjparse::sections::ConstantValue::Kind::Boolean;
        cv.booleanRaw = 0;
        return cv;
    }
    if (is_quoted_decl_literal(raw)) {
        cv.kind = eobjparse::sections::ConstantValue::Kind::Text;
        cv.text = unquote_decl_literal(raw);
        return cv;
    }
    if (raw.size() >= 2u && raw.front() == '[' && raw.back() == ']') {
        double serial = 0.0;
        if (parse_ole_datetime(raw.substr(1u, raw.size() - 2u), serial)) {
            cv.kind = eobjparse::sections::ConstantValue::Kind::DateTime;
            cv.dateTime = serial;
            return cv;
        }
    }
    std::string cleaned(raw);
    std::erase(cleaned, '_');
    uint64_t wide = 0u;
    if (parse_wide_uint64_literal(cleaned, wide)) {
        cv.kind = eobjparse::sections::ConstantValue::Kind::UInt64;
        cv.uint64Value = wide;
        return cv;
    }
    if ((cleaned.starts_with("0x") || cleaned.starts_with("0X")) &&
        parse_unsigned_literal(cleaned, wide)) {
        cv.kind = eobjparse::sections::ConstantValue::Kind::Number;
        cv.number = static_cast<double>(wide);
        return cv;
    }
    char* endp = nullptr;
    const double d = std::strtod(cleaned.c_str(), &endp);
    if (endp && *endp == '\0' && !cleaned.empty()) {
        cv.kind = eobjparse::sections::ConstantValue::Kind::Number;
        cv.number = d;
        return cv;
    }
    cv.kind = eobjparse::sections::ConstantValue::Kind::Text;
    cv.text = std::string(raw);
    return cv;
}

bool is_known_repeatable_attr_name(std::string_view name) noexcept {
    const std::string_view norm = edk::attrs::normalize_attr_name(name);
    if (norm.empty()) return false;
    if (eobjparse::sections::IsEnableCondition(norm)) return true;
    if (const auto* builtin = edk::attrs::find_builtin_attr_schema(norm)) {
        return edk::attrs::HasSchemaFlag(builtin->flags, edk::attrs::SchemaFlags::Repeatable);
    }
    // 缺库时保留已知支持库多路由 / 中间件 / RPC 声明的可重复编辑语义。
    static constexpr std::string_view kKnownRepeatable[] = {
        "GET", "POST", "PUT", "DELETE", "PATCH", "HEAD", "OPTIONS", "ANY",
        "路由", "中间件", "route", "middleware",
        "eRPC方法", "eRPC中间件", "eRPC事件",
        "erpc_method", "erpc_middleware", "erpc_event",
        "RPC方法", "RPC中间件", "RPC事件",
        "RpcMethod", "RpcMiddleware", "RpcEvent",
    };
    for (const std::string_view item : kKnownRepeatable) {
        if (norm == item) return true;
    }
    return false;
}

} // namespace easy_lang
