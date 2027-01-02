#pragma once

// 易语言声明行具名结构体与统一解析/格式化接口。
// 集中处理列切分、引号保护与全半角分隔符，避免调用方依赖魔法列下标。

#include "edk/ids.hpp"
#include "eobjparse/sections/program.hpp"
#include "eobjparse/sections/resource.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace easy_lang {

// ----------------------------------------------------------------------------
// 具名声明结构体
// ----------------------------------------------------------------------------

struct AssemblyHeaderDecl {
    std::string name;
    std::string remark;
    bool        explicit_class = false; // true 表示原始指令为 `.类`，false 表示 `.程序集`
};

struct ClassHeaderDecl {
    std::string name;
    std::string base_class;
    bool        is_public = false;
    std::string remark;
};

struct AssemblyVarDecl {
    std::string name;
    std::string type_name;
    bool        is_public = false;
    std::string array_bounds_spec;
    std::string remark;
};

struct SubHeaderDecl {
    std::string name;
    std::string return_type;
    bool        is_public = false;
    std::string remark;
};

struct ParamDecl {
    std::string name;
    std::string type_name;
    bool        by_ref = false;
    bool        optional = false;
    bool        is_array = false;
    std::string remark;
};

struct LocalVarDecl {
    std::string name;
    std::string type_name;
    bool        is_static = false;
    std::string array_bounds_spec;
    std::string remark;
};

struct AttrDirectiveDecl {
    std::string name;            // 已去除前导 @/＠，并将 cfg 统一为 "启用条件"
    std::string value;           // 首个逗号后的去空白值文本
    bool        has_value = false;
};

struct GlobalVarDecl {
    std::string name;
    std::string type_name;
    bool        is_public = false;
    std::string array_bounds_spec;
    std::string remark;
};

struct DataTypeHeaderDecl {
    std::string name;
    bool        is_public = false;
    std::string remark;
};

struct DataTypeMemberDecl {
    std::string name;
    std::string type_name;
    bool        by_ref = false;
    std::string array_bounds_spec;
    std::string remark;
};

struct DllCommandDecl {
    std::string name;
    std::string return_type;
    std::string library; // 经典 6 列内联写法时有效；4 列写法留空由 .DLL库 填充
    std::string api;     // 经典 6 列内联写法时有效；4 列写法留空由 .DLL入口 填充
    bool        is_public = false;
    std::string remark;
    bool        is_inline_6col = false;
};

struct DllParamDecl {
    std::string name;
    std::string type_name;
    bool        by_ref = false;
    bool        is_array = false;
    std::string remark;
    bool        is_explicit_dll_param = true; // true = `.DLL参数`, false = `.参数`
};

struct ResourceConstantDecl {
    edk::ids::ResourceKind kind = edk::ids::ResourceKind::Constant;
    std::string            name;
    std::string            raw_value;
    bool                   has_value = false;
    bool                   is_public = false;
    std::string            remark;
};

// ----------------------------------------------------------------------------
// 声明指令识别与单行解析函数
// 返回 std::nullopt 表示该行不是目标声明指令；
// 返回有值时即使 name 为空也表示命中指令（调用方可据此清空属性锚点或报错）。
// ----------------------------------------------------------------------------

[[nodiscard]] bool starts_with_decl_directive(std::string_view line, std::string_view keyword) noexcept;

[[nodiscard]] std::optional<AssemblyHeaderDecl> parse_assembly_header_line(std::string_view line);
[[nodiscard]] std::optional<ClassHeaderDecl> parse_class_header_line(
    std::string_view line,
    bool accept_legacy_assembly = true);
[[nodiscard]] std::optional<AssemblyVarDecl> parse_assembly_var_line(std::string_view line);
[[nodiscard]] std::optional<SubHeaderDecl> parse_sub_header_line(std::string_view line);
[[nodiscard]] std::optional<ParamDecl> parse_param_line(std::string_view line);
[[nodiscard]] std::optional<LocalVarDecl> parse_local_var_line(std::string_view line);
[[nodiscard]] std::optional<AttrDirectiveDecl> parse_attr_directive_line(std::string_view line);

[[nodiscard]] std::optional<GlobalVarDecl> parse_global_var_line(std::string_view line);
[[nodiscard]] std::optional<DataTypeHeaderDecl> parse_datatype_header_line(std::string_view line);
[[nodiscard]] std::optional<DataTypeMemberDecl> parse_datatype_member_line(std::string_view line);
[[nodiscard]] std::optional<DllCommandDecl> parse_dll_command_line(std::string_view line);
[[nodiscard]] std::optional<std::string> parse_dll_library_line(std::string_view line);
[[nodiscard]] std::optional<std::string> parse_dll_entry_line(std::string_view line);
[[nodiscard]] std::optional<DllParamDecl> parse_dll_param_line(
    std::string_view line,
    bool accept_legacy_param = true);
[[nodiscard]] std::optional<ResourceConstantDecl> parse_resource_constant_line(std::string_view line);

// ----------------------------------------------------------------------------
// 规范头格式化辅助（统一普通程序集与 `.类` 指令输出）
// ----------------------------------------------------------------------------

[[nodiscard]] std::string format_assembly_header_line(const AssemblyHeaderDecl& decl);
[[nodiscard]] std::string format_class_header_line(const ClassHeaderDecl& decl);

// ----------------------------------------------------------------------------
// 共享声明辅助（基础类型映射、引号/数组维度/常量字面量解析、可重复属性判定）
// ----------------------------------------------------------------------------

[[nodiscard]] uint32_t builtin_type_id_from_name(std::string_view name) noexcept;
[[nodiscard]] bool is_quoted_decl_literal(std::string_view raw) noexcept;
[[nodiscard]] std::string unquote_decl_literal(std::string_view raw);

[[nodiscard]] std::vector<uint32_t> parse_decl_array_bounds(std::string_view spec);
void apply_decl_array_bounds(std::string_view spec,
                             eobjparse::sections::Variable& v,
                             uint8_t max_dimensions = 127u);
[[nodiscard]] std::string format_decl_array_bounds(const eobjparse::sections::Variable& v);

[[nodiscard]] eobjparse::sections::ConstantValue parse_decl_constant_literal(
    std::string_view raw,
    edk::ids::ResourceKind rkind);

// 依据内置 Schema 与缺库时已知的多路由/RPC 属性规则，判断扩展属性名是否允许在同一声明上重复出现。
[[nodiscard]] bool is_known_repeatable_attr_name(std::string_view name) noexcept;

} // namespace easy_lang
