#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace easycore_ide::core {

enum class SymbolRenameKind : uint8_t {
    Subroutine = 0, // .子程序
    Param,          // .参数（仅当前子程序作用域）
    LocalVar,       // .局部变量（仅当前子程序作用域）
    AssemblyVar,    // .程序集变量（当前程序集作用域，跳过有同名参数/局部的子程序）
    GlobalVar,      // .全局变量（全工程作用域，跳过有同名程序集/局部/参数的遮蔽作用域）
    DllCommand,     // .DLL命令（全工程作用域）
    Constant,       // .常量 / .资源（全工程作用域，仅匹配 #旧名）
    DataType,       // .数据类型 / .类模块（全工程声明表与程序集类型列）
};

struct SymbolRenameRequest {
    SymbolRenameKind kind = SymbolRenameKind::Subroutine;
    std::string      old_name;       // 原符号名（不含 #）
    std::string      new_name;       // 新符号名（不含 #）
    std::string      owner_assembly; // 声明所在程序集/类模块名（用于 程序集::子程序 与类方法范围判定）
    bool             owner_is_class = false;
    std::string      enclosing_sub;  // Param / LocalVar 所在子程序名
};

struct SymbolRenameResult {
    bool        changed = false;
    int32_t     replacements = 0;
    std::string source_utf8;
};

// 判断名称是否为合法、非保留关键字/基础类型的易语言标识符（可用于自动同步重命名）。
bool is_valid_rename_identifier(std::string_view name_utf8);

// ASCII 大小写不敏感、非 ASCII 按字节精确比较。
bool rename_ident_equals(std::string_view a, std::string_view b);

// 在单条易语言语句正文（跳过中英文字符串字面量与单引号注释）中按词法边界替换符号引用。
int32_t rename_symbol_in_statement(std::string_view stmt_utf8,
                                   SymbolRenameKind kind,
                                   std::string_view old_name,
                                   std::string_view new_name,
                                   std::string_view owner_assembly,
                                   bool shadowed_by_var,
                                   std::string& out_stmt);

// 在程序集/类模块源码文本中按作用域与局部遮蔽规则同步重命名符号引用。
// 注意：不修改触发重命名的声明行自身的名称列，仅同步所有引用与类型列。
SymbolRenameResult rename_symbol_in_assembly_source(std::string_view source_utf8,
                                                    const SymbolRenameRequest& req,
                                                    bool is_owner_assembly);

// 在声明表源码（全局变量表 / 自定义数据类型表 / DLL命令表）中同步重命名类型引用（列 1）。
SymbolRenameResult rename_type_in_decl_table_source(std::string_view source_utf8,
                                                    std::string_view old_type,
                                                    std::string_view new_type);

struct FormUnitRenameResult {
    bool    changed = false;
    int32_t event_handlers_renamed = 0;
    int32_t ref_replacements = 0;
    std::string source_utf8;
    std::vector<std::pair<std::string, std::string>> renamed_handlers;
};

// 在程序集源码中同步重命名窗口组件：
// - 所属窗口程序集内：重命名该组件的事件处理子程序（_旧名_<事件名> -> _新名_<事件名>）、
//   裸引用（旧名.属性/方法/对象）与带窗体前缀引用（窗口名.旧名），并同步已改名事件子程序的调用点；
// - 其他程序集内：同步重命名带窗体前缀引用（窗口名.旧名）。
FormUnitRenameResult rename_form_unit_in_assembly_source(std::string_view source_utf8,
                                                         std::string_view form_name,
                                                         std::string_view old_unit_name,
                                                         std::string_view new_unit_name,
                                                         bool is_owner_form_assembly);

} // namespace easycore_ide::core
