#pragma once

#include "ide_code_compiler.hpp"
#include "ide_hint_doc.hpp"
#include "ide_pinyin.hpp"
#include "eobjparse/project.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::core {

enum class CompletionCellRole : uint8_t {
    Statement = 0,  // 普通代码语句单元格（支持符号/命令、点成员、#常量、&子程序地址、;拼音前缀）
    TypeDecl,       // 声明表的数据类型列（参数/局部/全局/程序集变量/成员/DLL参数）
    ReturnTypeDecl, // 子程序/DLL命令的返回值类型列
    BaseClassDecl,  // 类模块的基类列
    AttrName,       // 扩展属性行（.属性）第 0 列：属性名补全（按父声明目标过滤）
    AttrValue,      // 扩展属性行（.属性）第 1 列：属性值补全（真/假、枚举选项等）
};

enum class CompletionKind : uint8_t {
    Command = 0,    // 核心命令 / 支持库命令 / 子程序 / DLL / 对象方法 / 类方法 -> Purple (f)
    LocalVar,       // 局部变量 -> Blue/Cyan (v)
    Param,          // 参数 -> Blue/Cyan (v)
    AssemblyVar,    // 程序集变量 -> Blue/Cyan (v)
    GlobalVar,      // 全局变量 -> Blue/Cyan (v)
    Constant,       // 工程常量 / 库常量 / 枚举类型 / 枚举成员 -> Amber (#)
    Type,           // 基本类型 / 数据类型 / 类模块 / 支持库类型 -> Teal (T)
    Member,         // 窗口组件 / 窗口 / 结构成员 / 组件属性 -> Sky (P)
    Keyword,        // 流程/关键字 / 子程序指针 -> Indigo (K)
};

struct CompletionCandidate {
    std::string     label;          // 展示名称（如 "信息框" / "标题" / "#换行符"）
    std::string     insert_text;    // 上屏文本（含必要的 # / & 前缀，不含自动括号）
    std::string     detail;         // 签名 / 类型 / 常量值说明
    std::string     return_type;    // 返回值类型（用于 VS 2026 QuickInfo 展示 〈返回类型〉）
    std::string     kind_tag;       // 来源标签（局部变量 / 组件属性 / 库常量 / 核心命令 ...）
    CompletionKind  kind = CompletionKind::Command;
    int32_t         score = 0;
    bool            is_callable = false;
    SymbolMatchKind match_kind = SymbolMatchKind::None;
};

struct CompletionRequest {
    const eobjparse::Project*            project = nullptr;
    const eobjparse::sections::Assembly* assembly = nullptr;
    const eobjparse::sections::Handler*  handler = nullptr;
    const SdkMetadataIndex*              sdk = nullptr;
    std::string_view                     line_utf8;
    size_t                               caret_byte = std::string_view::npos; // npos = 行尾
    CompletionCellRole                   role = CompletionCellRole::Statement;
    size_t                               max_items = 48;

    // 实时未保存代码缓冲（无需保存 .e 即可立即出现在 IntelliSense 与参数签名提示中）
    std::string_view                     live_active_source; // 当前活动代码页导出的 UTF-8 源码
    std::string_view                     live_active_sub;    // 当前光标所在 .子程序 名称（可空）
    std::vector<std::string_view>        live_extra_sources; // 其余打开/默认声明页源码（全局/常量/数据类型/DLL/其他程序集）
    bool                                 manual_trigger = false; // Ctrl+Space 显式呼出时关闭精确匹配静默抑制
    edk::attrs::TargetMask               attr_target = edk::attrs::TargetMask::All; // AttrName 过滤目标
    std::string_view                     attr_name;                                 // AttrValue 当前行的属性名
    bool                                 compact_table = false;                     // 悬停浮层紧凑表格
};

struct CompletionResult {
    size_t                           replace_start = 0; // line_utf8 中待替换区间的 UTF-8 起始字节
    size_t                           replace_end = 0;   // line_utf8 中待替换区间的 UTF-8 结束字节
    std::string                      query_display;
    std::string                      context_label;     // 如 "成员 · 按钮" / "常量" / "数据类型" / "符号与命令"
    std::vector<CompletionCandidate> items;
};

struct SignatureParam {
    std::string name;            // 参数名（如 "提示信息" / "输入数值"）
    std::string type_name;       // 类型名（如 "文本型" / "整数型"，未知可为空）
    std::string flags;           // 修饰符（如 "参考 可空 数组"，可为空）
    std::string remark;          // 备注说明（可为空）
    bool        optional = false;
    std::string default_literal; // 带 AS_HAS_DEFAULT_VALUE 时的默认字面量（如 "0" / "真"），空表示无默认值
    std::string attr_name;       // 声明表「属性名」列（可为空）
    std::string attr_value;      // 声明表「属性值」列（可为空）
    std::vector<std::pair<std::string, std::string>> attrs; // 多条属性名/属性值（首条与 attr_name/value 一致）
};

struct SignatureHelpResult {
    bool                        active = false;
    std::string                 callee_name;      // 被调用命令/子程序/方法名
    std::string                 return_type;      // 返回值类型（可为空）
    std::string                 kind_tag;         // 来源标签（核心命令 / 子程序 / DLL / 对象方法 ...）
    std::string                 english;          // 英文别名（可为空）
    std::string                 explain;          // 命令中文说明（来自支持库 LIB_INFO）
    std::string                 library_name;     // 所属支持库名称（如“系统核心支持库”/“应用接口支持库”）
    std::string                 category_name;    // 所属支持库命令分类名（可为空）
    std::vector<SignatureParam> params;
    int32_t                     active_param = 0; // 当前光标所在的 0-based 参数索引
    bool                        variadic = false; // 是否支持可变追加参数
    size_t                      open_paren_byte = 0;
    bool                        is_sdk = false;   // true = 核心命令 / 支持库命令 / SDK 对象方法
    uint16_t                    syntax_key = 0;   // SDK 语法保留键（1..11 为流程控制结构）
    std::string                 attr_name;        // 子程序声明表「属性名」列（可为空）
    std::string                 attr_value;       // 子程序声明表「属性值」列（可为空）
    std::vector<std::pair<std::string, std::string>> attrs; // 多条子程序属性（首条与 attr_name/value 一致）
};

inline bool has_call_parenthesis(std::string_view suffix) noexcept {
    const auto pos = suffix.find_first_not_of(" \t");
    if (pos == std::string_view::npos) return false;
    suffix.remove_prefix(pos);
    return suffix.starts_with("(") || suffix.starts_with("（");
}

// 判断 SymbolMatchKind 是否属于「精准匹配」（原文 / 英文名 / 首字母 / 全拼 / 汉字混拼）
// 仅精准匹配自动展开，前缀匹配不自动替换。
inline bool is_exact_symbol_match(SymbolMatchKind kind) noexcept {
    return kind == SymbolMatchKind::Exact ||
           kind == SymbolMatchKind::EnglishExact ||
           kind == SymbolMatchKind::PinyinInitialsExact ||
           kind == SymbolMatchKind::PinyinMixedExact ||
           kind == SymbolMatchKind::PinyinFullExact;
}

struct ExactAutoExpandResult {
    bool            active = false;
    size_t          replace_start = 0;       // line_utf8 中待替换区间起始 UTF-8 字节
    size_t          replace_end = 0;         // line_utf8 中待替换区间结束 UTF-8 字节
    std::string     label;                   // 精准命中符号展示名（如 "信息框"）
    std::string     insert_text;             // 上屏文本（不含自动括号，如 "信息框" / "#换行符" / "＜"）
    std::string     detail;                  // 签名 / 说明
    CompletionKind  kind = CompletionKind::Command;
    SymbolMatchKind match_kind = SymbolMatchKind::None;
    bool            is_callable = false;
    bool            has_params = false;      // true -> 光标落括号内 `信息框 (|)`；false -> 括号后 `结束 ()|`
    bool            suffix_has_paren = false;// 光标右侧是否已有 `(` / ` (` / `（`
    bool            is_block_keyword = false;// 如果/如果真/判断/计次循环首/.../尝试/出错/并发
};

// 跨平台 UTF-8 上下文感知智能补全入口（消费实时未保存缓冲 + eobjparse::Project + SdkMetadataIndex + ide_pinyin）
CompletionResult collect_ide_completions(const CompletionRequest& req);

// 精准匹配自动展开入口（与原版 e.exe 一致）：
//   - xxk / xinxikuang / 信息框 / MsgBox -> active=true（空格/回车/失焦提交自动变为 信息框 ()）
//   - xx / xinxi / 信息 / Msg -> 前缀匹配，active=false（保留原输入，须按 ↓ 手动选择）
ExactAutoExpandResult resolve_exact_auto_expand(const CompletionRequest& req);

// 跨平台 UTF-8 实时参数签名提示入口（括号嵌套 + 字符串/注释感知 + 逗号计数）
SignatureHelpResult resolve_signature_help(const CompletionRequest& req);

// 按被调用表达式直接解析完整参数签名与描述（供语句参数 `+`/`-` 展开表复用）
SignatureHelpResult resolve_call_signature(const CompletionRequest& req, std::string_view callee_expr);

struct StatementNormalizeResult {
    bool        changed = false;
    std::string text;
};

// 对齐原版 e.exe / MFC EmitArguments：将单行语句中所有可解析的 SDK 命令与 SDK 对象方法调用
// 按声明参数表补齐全部参数槽位，并为所有缺失或被删空的 HAS_DEFAULT_VALUE 参数自动回填默认值
// （如 `信息框()` -> `信息框 (, 0, , )`、`信息框 ("你好", , "标题")` -> `信息框 ("你好", 0, "标题", )`）。
// pad_missing_trailing_slots=false 时仅回填已存在且被删空的带默认值槽位，不追加尾部省略槽。
StatementNormalizeResult normalize_statement_call_args(
    const CompletionRequest& req,
    std::string_view stmt_utf8,
    bool pad_missing_trailing_slots = true);

// 代码页鼠标悬停提示（QuickInfo）的声明行类型，与 ALGUI_CODE_DECL_* 数值一一对应
enum class HoverDeclKind : uint8_t {
    None = 0,
    Assembly,
    Class,
    AssemblyVar,
    Sub,
    Param,
    Local,
    Global,
    DataType,
    Member,
    DllCmd,
    DllLib,
    DllApi,
    DllParam,
    Constant,
    Resource,
    Attribute,
};

struct HoverTipRequest {
    const eobjparse::Project*            project = nullptr;
    const eobjparse::sections::Assembly* assembly = nullptr;
    const eobjparse::sections::Handler*  handler = nullptr;
    const SdkMetadataIndex*              sdk = nullptr;

    // 实时未保存代码缓冲
    std::string_view                     live_active_source;
    std::string_view                     live_active_sub;
    std::vector<std::string_view>        live_extra_sources;

    // 悬停命中上下文
    HoverDeclKind                        decl_kind = HoverDeclKind::None;
    int32_t                              column = 0;
    bool                                 on_heading = false;
    std::string_view                     heading_utf8;   // 表头文字（如 "变量名" / "返回值类型"）
    std::string_view                     line_utf8;      // 语句行文本（decl_kind == None 时）
    size_t                               hover_byte = 0; // 语句行 UTF-8 字节偏移
    std::vector<std::string>             row_cells;      // 声明表当前行各列单元格文本
    // 子程序声明表下方参数行的「属性名/属性值」列（按参数顺序，app 层从编辑器单元格采集）
    std::vector<std::string>             param_attr_names;
    std::vector<std::string>             param_attr_values;
    // 多条属性（声明行 + 紧随的 .属性 续行，按真实顺序）
    std::vector<std::pair<std::string, std::string>> sub_attrs;
    std::vector<std::vector<std::pair<std::string, std::string>>> param_attrs_list;
    bool                                 compact_table = false; // 悬停浮层用紧凑表格
};

struct HoverTipResult {
    bool           active = false;
    CompletionKind kind = CompletionKind::Command; // 用于徽章与左侧色条配色
    bool           is_header_guide = false;        // 声明表表头说明使用 "i" 信息徽章
    std::string    kind_tag;       // 来源标签（局部变量 / 核心命令 / 数据类型 / 表头说明 ...）
    std::string    title;          // 主符号/标题名（如 "信息框" / "标题文本" / "#换行符" / "变量名"）
    std::string    return_type;    // 返回值或变量类型（如 "整数型" / "文本型[0]"）
    std::string    signature;      // 参数签名或常量值（如 "(提示信息, [按钮])" / "= \"EasyCore IDE\""）
    std::string    meta_line;      // 次级元信息（英文名、所属支持库/分类、修饰符、库文件/导出函数）
    std::string    description;    // 详细说明 / 备注 / 成员摘要 / 表头指南
    std::string    expr_matched;   // 语句行中实际提取命中的表达式（供测试与定位核验）
    int32_t        diag_severity = -1; // -1 = 无诊断, 0 = 编译错误, 1 = 编译警告
    std::string    diag_banner;        // 置顶编译诊断条文本（可多行）
    HintTableDoc   table_doc;          // 真实结构生成的提示表格文档（空则回退文本解析）
};

// 跨平台 UTF-8 鼠标悬停提示解析入口（覆盖 MFC 全 10 类悬停语义：语句表达式/命令/子程序/DLL/变量/常量/成员链/指针/流程/类型/表头/声明格）
HoverTipResult resolve_ide_hover_tip(const HoverTipRequest& req);

} // namespace easycore_ide::core
