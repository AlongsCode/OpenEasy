#pragma once

// 扩展属性 Schema C-ABI：包含系统内置属性与支持库通过 NotifyLib::NasGetAttrSchema (1040) 提供的扩展属性。

#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace edk::abi {
struct mdata_inf;
}
namespace edk::reflect {
struct attr_kv;
struct struct_desc;
}

namespace edk::attrs {

inline constexpr std::uint32_t kAttrSchemaAbiVersionV1 = 1u;
inline constexpr std::uint32_t kAttrSchemaAbiVersion   = 2u;
inline constexpr std::int32_t  kNoHookCmdSlot          = -1;

// 声明式属性启动期挂钩标志位（v2，由支持库在 attr_schema_item::hook_flags 中声明）
enum class HookFlags : std::uint32_t {
    None            = 0u,
    StartupRegister = 1u << 0, // 启动期自动调用本库 hook_cmd_slot 槽位完成免注册挂载
    AllowAsync      = 1u << 1, // 支持挂载到 @异步 子程序
    AllowFallible   = 1u << 2, // 支持挂载到 @可错误 子程序
    CollectStruct   = 1u << 3, // 参数/返回值或目标为自定义数据类型时附带 ReflectStructDesc
    PassOwnerAttrs  = 1u << 4, // 透传所属程序集/类模块的扩展属性（如 @gRPC服务）
};

[[nodiscard]] constexpr std::uint32_t Raw(HookFlags f) noexcept {
    return static_cast<std::uint32_t>(f);
}
[[nodiscard]] constexpr HookFlags operator|(HookFlags a, HookFlags b) noexcept {
    return static_cast<HookFlags>(Raw(a) | Raw(b));
}
[[nodiscard]] constexpr bool HasHookFlag(std::uint32_t flags, HookFlags bit) noexcept {
    return (flags & Raw(bit)) != 0u;
}

// 属性允许挂载的声明目标位掩码
enum class TargetMask : std::uint32_t {
    None        = 0u,
    Assembly    = 1u << 0,  // 普通程序集 / 窗口程序集
    Class       = 1u << 1,  // 类模块
    Handler     = 1u << 2,  // 子程序 / 类方法
    Param       = 1u << 3,  // 子程序参数
    Local       = 1u << 4,  // 局部变量
    AssemblyVar = 1u << 5,  // 程序集变量 / 类成员变量
    Global      = 1u << 6,  // 全局变量
    DataType    = 1u << 7,  // 自定义数据类型
    Member      = 1u << 8,  // 自定义数据类型成员
    DllCommand  = 1u << 9,  // DLL 命令
    DllParam    = 1u << 10, // DLL 命令参数
    All         = 0x7FFu,
};

[[nodiscard]] constexpr std::uint32_t Raw(TargetMask m) noexcept {
    return static_cast<std::uint32_t>(m);
}
[[nodiscard]] constexpr TargetMask operator|(TargetMask a, TargetMask b) noexcept {
    return static_cast<TargetMask>(Raw(a) | Raw(b));
}
[[nodiscard]] constexpr TargetMask operator&(TargetMask a, TargetMask b) noexcept {
    return static_cast<TargetMask>(Raw(a) & Raw(b));
}
[[nodiscard]] constexpr bool HasTarget(std::uint32_t mask, TargetMask bit) noexcept {
    return (mask & Raw(bit)) != 0u;
}

// 属性值的静态类型（驱动 IDE 自动补全、校验与编译期检查）
enum class ValueKind : std::uint8_t {
    None      = 0, // 无需值（标记型，默认 "真"）
    Bool      = 1, // 逻辑型："真" / "假"
    String    = 2, // 文本型：任意 UTF-8 字符串
    Int       = 3, // 整数型：十进制整数
    Enum      = 4, // 枚举型：从 enum_options_utf8（以 '|' 分隔）中选取
    RoutePath = 5, // 路由路径：如 "/api/v1/users/:id"
    Range     = 6, // 范围区间：如 "1..100"
};

enum class Origin : std::uint8_t {
    SystemBuiltin    = 0, // 系统/编译器内置属性
    LibraryExtension = 1, // 支持库扩展属性
};

enum class SchemaFlags : std::uint16_t {
    None       = 0u,
    Repeatable = 1u << 0, // 允许同一声明上重复出现多次
    Required   = 1u << 1, // 属性值不可为空
    Positive   = 1u << 2, // 整数属性值必须严格大于 0（如 超时 / 定时执行）
};

[[nodiscard]] constexpr std::uint16_t Raw(SchemaFlags f) noexcept {
    return static_cast<std::uint16_t>(f);
}
[[nodiscard]] constexpr SchemaFlags operator|(SchemaFlags a, SchemaFlags b) noexcept {
    return static_cast<SchemaFlags>(Raw(a) | Raw(b));
}
[[nodiscard]] constexpr SchemaFlags operator&(SchemaFlags a, SchemaFlags b) noexcept {
    return static_cast<SchemaFlags>(Raw(a) & Raw(b));
}
[[nodiscard]] constexpr bool HasSchemaFlag(std::uint16_t flags, SchemaFlags bit) noexcept {
    return (flags & Raw(bit)) != 0u;
}

// C-ABI 单条属性 Schema 定义（全部字符串均为 UTF-8；v2 字段追加在末尾，保持 v1 前缀兼容）
struct attr_schema_item {
    // ---- v1 fields (6 * ptr + 8) ----
    const char* name_utf8;          // 规范中文名（不含 '@'），如 "JSON名"
    const char* alias_utf8;         // 可选英文别名（不含 '@'，可为 nullptr 或 ""），如 "json_name"
    const char* group_utf8;         // 分组名，如 "JSON 映射"、"语言特性"、"数据校验"
    const char* doc_utf8;           // 说明文档（用于补全提示与悬停气泡）
    const char* default_value_utf8; // 默认值（可为 nullptr 或 ""）
    const char* enum_options_utf8;  // ValueKind::Enum 时的可选列表（'|' 分隔，如 "GET|POST|PUT|DELETE"）
    std::uint32_t target_mask;      // TargetMask 位掩码
    std::uint8_t  value_kind;       // ValueKind
    std::uint8_t  origin;           // Origin
    std::uint16_t flags;            // SchemaFlags
    // ---- v2 fields (+ 8 = 6 * ptr + 16) ----
    std::int32_t  hook_cmd_slot = kNoHookCmdSlot; // -1=无启动期注册槽位；>=0=归属支持库命令槽号
    std::uint32_t hook_flags    = 0u;             // HookFlags 位掩码
};

inline constexpr std::size_t kAttrSchemaItemV1Size = 6u * sizeof(void*) + 8u;
static_assert(sizeof(attr_schema_item) == 6u * sizeof(void*) + 16u,
              "edk::attrs::attr_schema_item must have zero implicit padding");

// C-ABI 属性 Schema 表（由 NotifyLib::NasGetAttrSchema 返回；兼容 v1 与 v2）
struct attr_schema_table {
    std::uint32_t abi_version;      // kAttrSchemaAbiVersion (2)，读取器同时兼容 v1 (1)
    std::uint32_t struct_size;      // sizeof(attr_schema_table)
    const char*   namespace_utf8;   // 命名空间 / 归属库名，如 "系统内置" / "网络服务"
    std::uint32_t count;
    const attr_schema_item* items;
    // ---- v2 fields ----
    std::uint32_t item_size = static_cast<std::uint32_t>(sizeof(attr_schema_item));
    std::uint32_t reserved  = 0u;
};

inline constexpr std::size_t kAttrSchemaTableV1Size = offsetof(attr_schema_table, item_size);
static_assert(sizeof(attr_schema_table) == kAttrSchemaTableV1Size + 8u,
              "edk::attrs::attr_schema_table v2 extension layout mismatch");

// 兼容 v1/v2 的安全属性表校验与单条读取助手
[[nodiscard]] inline bool is_valid_attr_schema_table(const attr_schema_table* tbl,
                                                     std::uint32_t max_count = 4096u) noexcept {
    if (!tbl) return false;
    if (tbl->count > max_count) return false;
    if (tbl->count > 0u && !tbl->items) return false;
    if (tbl->abi_version == kAttrSchemaAbiVersionV1) {
        return tbl->struct_size >= kAttrSchemaTableV1Size;
    }
    if (tbl->abi_version >= kAttrSchemaAbiVersion) {
        return tbl->struct_size >= sizeof(attr_schema_table) &&
               tbl->item_size >= kAttrSchemaItemV1Size;
    }
    return false;
}

[[nodiscard]] inline std::size_t attr_schema_item_stride(const attr_schema_table& tbl) noexcept {
    if (tbl.abi_version >= kAttrSchemaAbiVersion &&
        tbl.struct_size >= sizeof(attr_schema_table) &&
        tbl.item_size >= kAttrSchemaItemV1Size) {
        return tbl.item_size;
    }
    return kAttrSchemaItemV1Size;
}

[[nodiscard]] inline attr_schema_item read_attr_schema_item_at(const attr_schema_table& tbl,
                                                               std::uint32_t idx) noexcept {
    attr_schema_item out{};
    out.hook_cmd_slot = kNoHookCmdSlot;
    out.hook_flags = 0u;
    if (!tbl.items || idx >= tbl.count) return out;
    const std::size_t stride = attr_schema_item_stride(tbl);
    const auto* base = reinterpret_cast<const unsigned char*>(tbl.items) + static_cast<std::size_t>(idx) * stride;
    const auto* v1 = reinterpret_cast<const attr_schema_item*>(base);
    out.name_utf8 = v1->name_utf8;
    out.alias_utf8 = v1->alias_utf8;
    out.group_utf8 = v1->group_utf8;
    out.doc_utf8 = v1->doc_utf8;
    out.default_value_utf8 = v1->default_value_utf8;
    out.enum_options_utf8 = v1->enum_options_utf8;
    out.target_mask = v1->target_mask;
    out.value_kind = v1->value_kind;
    out.origin = v1->origin;
    out.flags = v1->flags;
    if (tbl.abi_version >= kAttrSchemaAbiVersion && stride >= sizeof(attr_schema_item)) {
        out.hook_cmd_slot = v1->hook_cmd_slot;
        out.hook_flags = v1->hook_flags;
    }
    return out;
}

// ============================================================================
// 通用声明式属性启动期挂钩 C-ABI（当 attr_schema_item::hook_cmd_slot >= 0 时由 easycl 调用）
// ============================================================================

inline constexpr std::uint32_t kAttrHookAbiVersion = 1u;

enum class AttrHookTargetKind : std::uint32_t {
    Handler  = 1u, // 子程序 / 类方法
    DataType = 2u, // 自定义数据类型
    Assembly = 3u, // 程序集 / 窗口程序集
    Class    = 4u, // 类模块
};

enum class AttrHookRegFlags : std::uint32_t {
    None        = 0u,
    IsAsync     = 1u << 0, // 目标子程序标记了 @异步
    IsFallible  = 1u << 1, // 目标子程序标记了 @可错误
    IsClassItem = 1u << 2, // 目标属于类模块
    HasReturn   = 1u << 3, // 目标子程序有非空返回值
};

// 通用子程序调用 Thunk（由 easycl 为每个挂钩子程序生成，支持标量/文本/字节集/JSON/自定义结构/@异步/@可错误）
// 返回值：0=成功，1=@可错误 返回错误并写入 out_err，-1=参数个数/类型不匹配
using attr_hook_invoke_fn = std::int32_t (*)(
    std::int32_t               argc,
    const edk::abi::mdata_inf* args,
    edk::abi::mdata_inf*       out_ret,
    void*                      out_err);

// 挂钩子程序参数描述（指针前置，x86=20B / x64=32B，无隐式填充）
struct attr_hook_param_desc {
    const char*                      name_utf8;
    const edk::reflect::struct_desc* struct_desc; // 自定义数据类型描述表（非结构体为 nullptr）
    const edk::reflect::attr_kv*     attrs;       // 参数上的扩展属性（可为 nullptr）
    std::uint32_t                    type_id;     // SDT_* 或 0x41xxxxxx
    std::uint32_t                    attr_count;
};

static_assert(sizeof(attr_hook_param_desc) == 3u * sizeof(void*) + 8u,
              "edk::attrs::attr_hook_param_desc must have zero implicit padding");

// 传给支持库 hook_cmd_slot 的注册载荷（arg[0] = ptrtoint 指针；指针前置，x86=80B / x64=120B）
struct attr_hook_registration {
    const char*                      attr_name_utf8;   // 触发本钩子的属性规范名
    const char*                      attr_value_utf8;  // 触发本钩子的属性值
    const char*                      owner_name_utf8;  // 所属程序集/类名
    const char*                      target_name_utf8; // 目标子程序/数据类型/程序集名
    const edk::reflect::attr_kv*     owner_attrs;      // 所属程序集/类的全部扩展属性
    const edk::reflect::attr_kv*     target_attrs;     // 目标自身的全部扩展属性
    const attr_hook_param_desc*      params;           // Handler 参数表（非 Handler 为 nullptr）
    const edk::reflect::struct_desc* target_struct;    // DataType 自身或 Handler 返回值的 ReflectStructDesc
    attr_hook_invoke_fn              invoke_thunk;     // Handler 通用调用 Thunk（非 Handler 为 nullptr）
    const void*                      reserved_ptr;     // 预留置 nullptr
    std::uint32_t                    abi_version;      // kAttrHookAbiVersion (1)
    std::uint32_t                    struct_size;      // sizeof(attr_hook_registration)
    std::uint32_t                    target_kind;      // AttrHookTargetKind
    std::uint32_t                    reg_flags;        // AttrHookRegFlags
    std::uint32_t                    target_id;        // Handler / DataType / Assembly ID
    std::uint32_t                    owner_attr_count;
    std::uint32_t                    target_attr_count;
    std::uint32_t                    param_count;
    std::uint32_t                    return_type;      // Handler 返回类型 ID（void 为 0）
    std::uint32_t                    reserved_u32;     // 置 0
};

static_assert(sizeof(attr_hook_registration) == 10u * sizeof(void*) + 40u,
              "edk::attrs::attr_hook_registration must have zero implicit padding");

// 系统内置扩展属性表（JSON 映射属性直接作为系统内置属性收录于此）。
[[nodiscard]] inline std::span<const attr_schema_item> builtin_attr_schemas() noexcept {
    static constexpr std::array<attr_schema_item, 17> kBuiltins{{
        {
            "启用条件", "cfg", "条件编译",
            "仅当条件成立时编译该声明。可以重复添加，各行须同时成立。例如 PRO=真、TEST=假，或 Windows 且 x64。",
            "", nullptr,
            Raw(TargetMask::Assembly | TargetMask::Class | TargetMask::Handler |
                TargetMask::DllCommand | TargetMask::Global | TargetMask::AssemblyVar |
                TargetMask::Local | TargetMask::DataType),
            static_cast<std::uint8_t>(ValueKind::String),
            static_cast<std::uint8_t>(Origin::SystemBuiltin),
            Raw(SchemaFlags::Repeatable | SchemaFlags::Required),
        },
        // ---- JSON 映射（系统内置）----
        {
            "JSON名", "json_name", "JSON 映射",
            "指定结构体成员在 JSON 序列化/反序列化时使用的键名（默认与成员名一致）。",
            "", nullptr,
            Raw(TargetMask::Member | TargetMask::Param),
            static_cast<std::uint8_t>(ValueKind::String),
            static_cast<std::uint8_t>(Origin::SystemBuiltin),
            Raw(SchemaFlags::Required),
        },
        {
            "忽略JSON", "json_ignore", "JSON 映射",
            "为真时，JSON.从结构 / JSON.到结构 会自动跳过该结构体成员。",
            "真", "真|假",
            Raw(TargetMask::Member),
            static_cast<std::uint8_t>(ValueKind::Bool),
            static_cast<std::uint8_t>(Origin::SystemBuiltin),
            Raw(SchemaFlags::None),
        },
        {
            "空值省略", "json_omitempty", "JSON 映射",
            "为真时，当该成员为空文本、0、假、空字节集、空数组或空 JSON 时，JSON.从结构 省略输出此键。",
            "真", "真|假",
            Raw(TargetMask::Member),
            static_cast<std::uint8_t>(ValueKind::Bool),
            static_cast<std::uint8_t>(Origin::SystemBuiltin),
            Raw(SchemaFlags::None),
        },
        // ---- 语言特性（系统内置）----
        {
            "可错误", "fallible", "语言特性",
            "标记该子程序为可错误子程序（无异常表开销 Result 语义）：支持“返回错误”，调用其它 @可错误 子程序自动早退传播，调用方须位于 @可错误 子程序或 .尝试/.出错 块内。",
            "真", "真|假",
            Raw(TargetMask::Handler),
            static_cast<std::uint8_t>(ValueKind::Bool),
            static_cast<std::uint8_t>(Origin::SystemBuiltin),
            Raw(SchemaFlags::None),
        },
        {
            "异步", "async", "语言特性",
            "标记该子程序为无栈协程异步子程序：调用其它 @异步 子程序或异步库命令时自动非阻塞挂起并返回真实结果，禁止使用参考参数。",
            "真", "真|假",
            Raw(TargetMask::Handler),
            static_cast<std::uint8_t>(ValueKind::Bool),
            static_cast<std::uint8_t>(Origin::SystemBuiltin),
            Raw(SchemaFlags::None),
        },
        {
            "超时", "timeout", "语言特性",
            "指定子程序或调用的默认超时时间（毫秒，须为正整数）。",
            "5000", nullptr,
            Raw(TargetMask::Handler),
            static_cast<std::uint8_t>(ValueKind::Int),
            static_cast<std::uint8_t>(Origin::SystemBuiltin),
            Raw(SchemaFlags::Positive),
        },
        {
            "定时执行", "interval", "语言特性",
            "标记无参子程序为定时执行任务，属性值为间隔毫秒数（正整数）。全平台界面程序中默认在 UI 线程安全触发（可直接更新界面组件，窗口关闭自动停止）；配合 @异步 或在控制台/服务程序中自动在跨平台后台调度器运行。若返回逻辑型且返回假，将自动停止该定时任务；运行期可用“停止定时任务 / 置定时任务周期”控制。",
            "1000", nullptr,
            Raw(TargetMask::Handler),
            static_cast<std::uint8_t>(ValueKind::Int),
            static_cast<std::uint8_t>(Origin::SystemBuiltin),
            Raw(SchemaFlags::Required | SchemaFlags::Positive),
        },
        {
            "边界编码", "boundary_encoding", "语言特性",
            "指定外部 DLL 命令/参数或纯「置入代码」叶子子程序（仅含置入代码、不调用其他函数且不读写外部文本变量）的文本边界编码（UTF-8 / GBK / UTF-16 / ANSI，默认 UTF-8）。非 UTF-8 编码仅在满足该条件时允许并生效，在入口/出口及内部文本字面量边界自动转码，保持外部纯 UTF-8；GBK 使用代码页 936，ANSI 使用操作系统默认系统 ANSI 代码页，UTF-16 按宽字符 wchar_t* 传递。",
            "UTF-8", "UTF-8|GBK|UTF-16|ANSI",
            Raw(TargetMask::DllCommand | TargetMask::DllParam | TargetMask::Handler),
            static_cast<std::uint8_t>(ValueKind::Enum),
            static_cast<std::uint8_t>(Origin::SystemBuiltin),
            Raw(SchemaFlags::None),
        },
        {
            "对齐长度", "pack", "语言特性",
            "指定自定义数据类型在 DLL/SO 封送、取数据类型标准尺寸、读自内存与写到内存时的 C 结构体对齐方式（自然 / 1 / 2 / 4 / 8 / 16，对应 C ABI 自然对齐或 #pragma pack(N)；省略时沿用默认规则）。",
            "自然", "自然|1|2|4|8|16",
            Raw(TargetMask::DataType),
            static_cast<std::uint8_t>(ValueKind::Enum),
            static_cast<std::uint8_t>(Origin::SystemBuiltin),
            Raw(SchemaFlags::None),
        },
        {
            "调用约定", "calling_convention", "语言特性",
            "指定子程序、DLL命令及公开导出函数的调用约定（默认 / C调用 / 系统调用 / 快速调用 / 对象调用 / 向量调用；亦支持 default / cdecl / stdcall / 标准调用 / winapi / fastcall / thiscall / vectorcall）。Windows x86 默认沿用 stdcall，完整支持上述调用约定；Windows x64 支持默认 C ABI 与 vectorcall；Linux / Android 统一采用目标平台标准 C ABI。",
            "默认", "默认|C调用|系统调用|快速调用|对象调用|向量调用",
            Raw(TargetMask::Handler | TargetMask::DllCommand),
            static_cast<std::uint8_t>(ValueKind::Enum),
            static_cast<std::uint8_t>(Origin::SystemBuiltin),
            Raw(SchemaFlags::None),
        },
        {
            "静态调用", "static_link", "语言特性",
            "为真时将 DLL 命令按静态库或目标文件直接链接进产物（支持 .lib / .obj / .a / .o 及省略后缀的跨平台库名，Windows 自动匹配 .lib，Linux / Android 自动匹配 lib*.a），在调试、普通编译、静态编译及跨平台编译中均直接静态链接，无需运行期动态加载。",
            "真", "真|假",
            Raw(TargetMask::DllCommand),
            static_cast<std::uint8_t>(ValueKind::Bool),
            static_cast<std::uint8_t>(Origin::SystemBuiltin),
            Raw(SchemaFlags::None),
        },
        {
            "易包", "package", "语言特性",
            "指定声明所属的易包/命名空间路径。",
            "", nullptr,
            Raw(TargetMask::Assembly | TargetMask::Class | TargetMask::Handler | TargetMask::DataType),
            static_cast<std::uint8_t>(ValueKind::String),
            static_cast<std::uint8_t>(Origin::SystemBuiltin),
            Raw(SchemaFlags::None),
        },
        {
            "废弃", "deprecated", "语言特性",
            "标记该声明已废弃，可选填写替代方案说明文本。",
            "", nullptr,
            Raw(TargetMask::Assembly | TargetMask::Class | TargetMask::Handler |
                TargetMask::DataType | TargetMask::Member | TargetMask::DllCommand),
            static_cast<std::uint8_t>(ValueKind::String),
            static_cast<std::uint8_t>(Origin::SystemBuiltin),
            Raw(SchemaFlags::None),
        },
        // ---- 数据校验（系统内置）----
        {
            "必填", "required", "数据校验",
            "标记结构体成员或参数为必填项（反序列化或参数校验时不可缺失）。",
            "真", "真|假",
            Raw(TargetMask::Member | TargetMask::Param),
            static_cast<std::uint8_t>(ValueKind::Bool),
            static_cast<std::uint8_t>(Origin::SystemBuiltin),
            Raw(SchemaFlags::None),
        },
        {
            "只读", "readonly", "数据校验",
            "标记结构体成员为只读（反序列化时不覆写该字段）。",
            "真", "真|假",
            Raw(TargetMask::Member),
            static_cast<std::uint8_t>(ValueKind::Bool),
            static_cast<std::uint8_t>(Origin::SystemBuiltin),
            Raw(SchemaFlags::None),
        },
        {
            "范围", "range", "数据校验",
            "指定数值区间或文本长度限制，格式如 1..100 或 1,100。",
            "", nullptr,
            Raw(TargetMask::Member | TargetMask::Param),
            static_cast<std::uint8_t>(ValueKind::Range),
            static_cast<std::uint8_t>(Origin::SystemBuiltin),
            Raw(SchemaFlags::Required),
        },
    }};
    return kBuiltins;
}

[[nodiscard]] inline std::string_view trim_attr_ws(std::string_view v) noexcept {
    while (!v.empty() && static_cast<unsigned char>(v.front()) <= 0x20u)
        v.remove_prefix(1);
    while (!v.empty() && static_cast<unsigned char>(v.back()) <= 0x20u)
        v.remove_suffix(1);
    return v;
}

// 去除外层空白及成对引号（"..." / '...' / “...”）。
[[nodiscard]] inline std::string_view strip_attr_quotes(std::string_view v) noexcept {
    v = trim_attr_ws(v);
    if (v.size() >= 2u && ((v.front() == '"' && v.back() == '"') ||
                           (v.front() == '\'' && v.back() == '\''))) {
        v.remove_prefix(1);
        v.remove_suffix(1);
    } else if (v.size() >= 6u && v.starts_with("\xE2\x80\x9C") && v.ends_with("\xE2\x80\x9D")) {
        v.remove_prefix(3);
        v.remove_suffix(3);
    }
    return v;
}

[[nodiscard]] inline std::string_view normalize_attr_name(std::string_view v) noexcept {
    v = trim_attr_ws(v);
    if (v.starts_with("@"))
        v.remove_prefix(1);
    else if (v.starts_with("\xEF\xBC\xA0"))
        v.remove_prefix(3);
    return trim_attr_ws(v);
}

[[nodiscard]] inline bool ascii_iequals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size())
        return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        unsigned char ca = static_cast<unsigned char>(a[i]);
        unsigned char cb = static_cast<unsigned char>(b[i]);
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<unsigned char>(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<unsigned char>(cb - 'A' + 'a');
        if (ca != cb)
            return false;
    }
    return true;
}

[[nodiscard]] inline bool matches_attr_name(std::string_view schema_name,
                                            std::string_view schema_alias,
                                            std::string_view query) noexcept {
    const std::string_view norm = normalize_attr_name(query);
    if (norm.empty())
        return false;
    if (!schema_name.empty() && ascii_iequals(schema_name, norm))
        return true;
    std::size_t pos = 0;
    while (pos < schema_alias.size()) {
        const std::size_t sep = schema_alias.find('|', pos);
        const std::string_view tok = trim_attr_ws(
            sep == std::string_view::npos ? schema_alias.substr(pos) : schema_alias.substr(pos, sep - pos));
        if (!tok.empty() && ascii_iequals(tok, norm))
            return true;
        if (sep == std::string_view::npos)
            break;
        pos = sep + 1;
    }
    // 兼容历史/简写别名（不改变 attr_schema_item::alias_utf8 主别名字符串，保持 IDE 接口稳定）
    if (schema_name == "边界编码") {
        if (norm == "编码" || ascii_iequals(norm, "encoding"))
            return true;
    } else if (schema_name == "定时执行") {
        if (ascii_iequals(norm, "scheduled"))
            return true;
    } else if (schema_name == "调用约定") {
        if (ascii_iequals(norm, "call_conv") || ascii_iequals(norm, "callconv") || ascii_iequals(norm, "cc"))
            return true;
    } else if (schema_name == "静态调用") {
        if (norm == "静态链接" || ascii_iequals(norm, "static") || ascii_iequals(norm, "static_call"))
            return true;
    }
    return false;
}

[[nodiscard]] inline bool matches_attr_name(const attr_schema_item& item,
                                            std::string_view query) noexcept {
    return matches_attr_name(item.name_utf8 ? std::string_view(item.name_utf8) : std::string_view{},
                             item.alias_utf8 ? std::string_view(item.alias_utf8) : std::string_view{},
                             query);
}

[[nodiscard]] inline const attr_schema_item* find_builtin_attr_schema(std::string_view name) noexcept {
    for (const auto& item : builtin_attr_schemas()) {
        if (matches_attr_name(item, name))
            return &item;
    }
    return nullptr;
}

// 严格解析布尔属性值：
//   - 真值："真" / "是" / "true" / "1" / "yes"（ASCII 大小写不敏感）
//   - 假值："假" / "否" / "false" / "0" / "no"（ASCII 大小写不敏感）
//   - 空串：返回 default_when_empty（默认为 std::nullopt）
//   - 其它任意非空垃圾字符串（如 "abc" / "notabool" / "maybe" / "123"）：一律返回 std::nullopt！
[[nodiscard]] inline std::optional<bool> try_parse_bool_attr_value(
    std::string_view v, std::optional<bool> default_when_empty = std::nullopt) noexcept {
    v = trim_attr_ws(strip_attr_quotes(v));
    if (v.empty())
        return default_when_empty;
    if (v == "真" || v == "是" || v == "1" || ascii_iequals(v, "true") || ascii_iequals(v, "yes"))
        return true;
    if (v == "假" || v == "否" || v == "0" || ascii_iequals(v, "false") || ascii_iequals(v, "no"))
        return false;
    return std::nullopt;
}

// 兼容旧调用方：空串用 default_when_empty，非空非法串返回 false。
[[nodiscard]] inline bool parse_bool_attr_value(std::string_view v, bool default_when_empty = true) noexcept {
    return try_parse_bool_attr_value(v, default_when_empty).value_or(false);
}

// 严格解析十进制整数属性值（全串匹配，拒绝 "abc" / "123x" / 小数 / 溢出）；
// 若 require_positive 为真，进一步要求值 > 0。
[[nodiscard]] inline std::optional<std::int64_t> try_parse_int_attr_value(
    std::string_view v, bool require_positive = false) noexcept {
    v = trim_attr_ws(strip_attr_quotes(v));
    if (v.empty())
        return std::nullopt;
    if (v.front() == '+') {
        v.remove_prefix(1);
        if (v.empty() || v.front() < '0' || v.front() > '9')
            return std::nullopt;
    }
    std::int64_t val = 0;
    const auto [ptr, ec] = std::from_chars(v.data(), v.data() + v.size(), val, 10);
    if (ec != std::errc{} || ptr != v.data() + v.size())
        return std::nullopt;
    if (require_positive && val <= 0)
        return std::nullopt;
    return val;
}

// 严格校验枚举属性值（大小写不敏感匹配 '|' 分隔的可选列表）。
[[nodiscard]] inline bool validate_enum_attr_value(std::string_view v,
                                                   std::string_view enum_options) noexcept {
    v = trim_attr_ws(strip_attr_quotes(v));
    if (v.empty() || enum_options.empty())
        return false;
    std::size_t pos = 0;
    while (pos < enum_options.size()) {
        const std::size_t sep = enum_options.find('|', pos);
        const std::string_view opt = trim_attr_ws(
            sep == std::string_view::npos ? enum_options.substr(pos) : enum_options.substr(pos, sep - pos));
        if (!opt.empty() && ascii_iequals(v, opt))
            return true;
        if (sep == std::string_view::npos)
            break;
        pos = sep + 1;
    }
    return false;
}

// 严格校验路由路径属性值：非空、必须以 '/' 开头、不得包含任何空白字符。
[[nodiscard]] inline bool validate_route_path_attr_value(std::string_view v) noexcept {
    v = trim_attr_ws(strip_attr_quotes(v));
    if (v.empty() || v.front() != '/')
        return false;
    for (char ch : v) {
        if (static_cast<unsigned char>(ch) <= 0x20u)
            return false;
    }
    return true;
}

namespace detail {
[[nodiscard]] inline std::optional<double> parse_strict_number(std::string_view v) noexcept {
    v = trim_attr_ws(v);
    if (v.empty())
        return std::nullopt;
    std::string_view num = v;
    if (num.front() == '+' || num.front() == '-') {
        num.remove_prefix(1);
    }
    if (num.empty() || num.front() == '.' || num.back() == '.')
        return std::nullopt;
    // 禁止十六进制/NaN/Inf、多个小数点以及前导/尾随小数点
    bool seen_dot = false;
    for (char ch : num) {
        if (ch >= '0' && ch <= '9') {
            continue;
        } else if (ch == '.' && !seen_dot) {
            seen_dot = true;
        } else {
            return std::nullopt;
        }
    }
    if (v.front() == '+')
        v.remove_prefix(1);
    double out = 0.0;
    const auto [ptr, ec] = std::from_chars(v.data(), v.data() + v.size(), out, std::chars_format::fixed);
    if (ec != std::errc{} || ptr != v.data() + v.size() || !std::isfinite(out))
        return std::nullopt;
    return out;
}
} // namespace detail

// 严格校验范围属性值：支持 "min..max" 或 "min,max"，两端均为合法数值且 min <= max。
[[nodiscard]] inline bool validate_range_attr_value(std::string_view v) noexcept {
    v = trim_attr_ws(strip_attr_quotes(v));
    if (v.empty() || v.find("...") != std::string_view::npos)
        return false;
    std::string_view lhs, rhs;
    if (const std::size_t dots = v.find(".."); dots != std::string_view::npos) {
        lhs = v.substr(0, dots);
        rhs = v.substr(dots + 2);
        if (rhs.find("..") != std::string_view::npos)
            return false;
    } else if (const std::size_t comma = v.find(','); comma != std::string_view::npos) {
        lhs = v.substr(0, comma);
        rhs = v.substr(comma + 1);
        if (rhs.find(',') != std::string_view::npos)
            return false;
    } else {
        return false;
    }
    const auto lo = detail::parse_strict_number(lhs);
    const auto hi = detail::parse_strict_number(rhs);
    if (!lo || !hi)
        return false;
    return *lo <= *hi;
}

// 外部 DLL 命令/参数的文本边界编码枚举
enum class BoundaryEncoding : std::uint8_t {
    Utf8  = 0,
    Gbk   = 1,
    Utf16 = 2,
    Ansi  = 3,
};

[[nodiscard]] inline std::optional<BoundaryEncoding> try_parse_boundary_encoding(
    std::string_view raw,
    std::optional<BoundaryEncoding> default_when_empty = std::nullopt) noexcept {
    const std::string_view v = trim_attr_ws(strip_attr_quotes(raw));
    if (v.empty())
        return default_when_empty;
    if (ascii_iequals(v, "UTF-8"))
        return BoundaryEncoding::Utf8;
    if (ascii_iequals(v, "GBK"))
        return BoundaryEncoding::Gbk;
    if (ascii_iequals(v, "UTF-16"))
        return BoundaryEncoding::Utf16;
    if (ascii_iequals(v, "ANSI"))
        return BoundaryEncoding::Ansi;
    return std::nullopt;
}

// 自定义数据类型 C 结构体封送/内存读写对齐模式（对应 @对齐长度 / @pack）。
enum class StructPackMode : std::uint8_t {
    Default = 0, // 未声明属性：保持传统默认规则（Win32 x86 pack(1)，x64/ELF 自然对齐）
    Natural = 1, // 显式"自然"：全平台按目标 C ABI 自然对齐
    Pack1   = 2, // #pragma pack(1)
    Pack2   = 3, // #pragma pack(2)
    Pack4   = 4, // #pragma pack(4)
    Pack8   = 5, // #pragma pack(8)
    Pack16  = 6, // #pragma pack(16)
};

[[nodiscard]] inline std::uint32_t struct_pack_limit(StructPackMode mode, bool default_natural) noexcept {
    switch (mode) {
        case StructPackMode::Default: return default_natural ? 0u : 1u;
        case StructPackMode::Natural: return 0u;
        case StructPackMode::Pack1:   return 1u;
        case StructPackMode::Pack2:   return 2u;
        case StructPackMode::Pack4:   return 4u;
        case StructPackMode::Pack8:   return 8u;
        case StructPackMode::Pack16:  return 16u;
    }
    return default_natural ? 0u : 1u;
}

[[nodiscard]] inline std::optional<StructPackMode> try_parse_struct_pack(
    std::string_view raw,
    StructPackMode default_when_empty = StructPackMode::Natural) noexcept {
    const std::string_view v = trim_attr_ws(strip_attr_quotes(raw));
    if (v.empty())
        return default_when_empty;
    if (v == "自然" || ascii_iequals(v, "natural") || v == "0")
        return StructPackMode::Natural;
    if (v == "1")  return StructPackMode::Pack1;
    if (v == "2")  return StructPackMode::Pack2;
    if (v == "4")  return StructPackMode::Pack4;
    if (v == "8")  return StructPackMode::Pack8;
    if (v == "16") return StructPackMode::Pack16;
    return std::nullopt;
}

// 子程序 / DLL命令 / 导出函数调用约定（对应 @调用约定 / @calling_convention）。
enum class CallingConvention : std::uint8_t {
    Default    = 0, // 平台默认（Windows x86 沿用 stdcall / DLL 按 @ 前缀规则；x64/ELF 为标准 C ABI）
    Cdecl      = 1, // C调用 / cdecl
    Stdcall    = 2, // 系统调用 / 标准调用 / stdcall / winapi
    Fastcall   = 3, // 快速调用 / fastcall / __fastcall
    Thiscall   = 4, // 对象调用 / thiscall / __thiscall
    Vectorcall = 5, // 向量调用 / vectorcall / __vectorcall
};

[[nodiscard]] inline std::optional<CallingConvention> try_parse_calling_convention(
    std::string_view raw,
    CallingConvention default_when_empty = CallingConvention::Default) noexcept {
    const std::string_view v = trim_attr_ws(strip_attr_quotes(raw));
    if (v.empty())
        return default_when_empty;
    if (v == "默认" || ascii_iequals(v, "default") || ascii_iequals(v, "auto"))
        return CallingConvention::Default;
    if (v == "C调用" || v == "c调用" || ascii_iequals(v, "cdecl") ||
        ascii_iequals(v, "__cdecl") || ascii_iequals(v, "c"))
        return CallingConvention::Cdecl;
    if (v == "系统调用" || v == "标准调用" || ascii_iequals(v, "stdcall") ||
        ascii_iequals(v, "__stdcall") || ascii_iequals(v, "winapi"))
        return CallingConvention::Stdcall;
    if (v == "快速调用" || ascii_iequals(v, "fastcall") || ascii_iequals(v, "__fastcall"))
        return CallingConvention::Fastcall;
    if (v == "对象调用" || v == "成员调用" || ascii_iequals(v, "thiscall") || ascii_iequals(v, "__thiscall"))
        return CallingConvention::Thiscall;
    if (v == "向量调用" || ascii_iequals(v, "vectorcall") || ascii_iequals(v, "__vectorcall"))
        return CallingConvention::Vectorcall;
    return std::nullopt;
}

// 与 easycl / ide_algui 共享的轻量 Schema 视图（非拥有，可直接从 attr_schema_item 或库表构造）
struct AttrSchemaView {
    std::string_view name;
    std::string_view alias;
    std::string_view default_value;
    std::string_view enum_options;
    std::uint32_t    target_mask = 0u;
    std::uint8_t     value_kind  = static_cast<std::uint8_t>(ValueKind::String);
    std::uint16_t    flags       = 0u;

    [[nodiscard]] static constexpr AttrSchemaView from_item(const attr_schema_item& it) noexcept {
        return AttrSchemaView{
            it.name_utf8 ? std::string_view(it.name_utf8) : std::string_view{},
            it.alias_utf8 ? std::string_view(it.alias_utf8) : std::string_view{},
            it.default_value_utf8 ? std::string_view(it.default_value_utf8) : std::string_view{},
            it.enum_options_utf8 ? std::string_view(it.enum_options_utf8) : std::string_view{},
            it.target_mask,
            it.value_kind,
            it.flags,
        };
    }
};

struct ValidationResult {
    bool ok = true;
    std::string message;
};

[[nodiscard]] inline std::string_view target_mask_label(TargetMask bit) noexcept {
    switch (bit) {
        case TargetMask::Assembly:    return "程序集";
        case TargetMask::Class:       return "类模块";
        case TargetMask::Handler:     return "子程序";
        case TargetMask::Param:       return "子程序参数";
        case TargetMask::Local:       return "局部变量";
        case TargetMask::AssemblyVar: return "程序集变量";
        case TargetMask::Global:      return "全局变量";
        case TargetMask::DataType:    return "自定义数据类型";
        case TargetMask::Member:      return "数据类型成员";
        case TargetMask::DllCommand:  return "DLL命令";
        case TargetMask::DllParam:    return "DLL参数";
        default:                      return "未知目标";
    }
}

[[nodiscard]] inline std::string format_target_mask(std::uint32_t mask) {
    static constexpr TargetMask kOrdered[] = {
        TargetMask::Assembly, TargetMask::Class, TargetMask::Handler, TargetMask::Param,
        TargetMask::Local, TargetMask::AssemblyVar, TargetMask::Global, TargetMask::DataType,
        TargetMask::Member, TargetMask::DllCommand, TargetMask::DllParam,
    };
    std::string out;
    for (TargetMask bit : kOrdered) {
        if (!HasTarget(mask, bit))
            continue;
        if (!out.empty())
            out += "、";
        out.append(target_mask_label(bit));
    }
    return out;
}

[[nodiscard]] inline ValidationResult validate_attr_target(const AttrSchemaView& schema,
                                                           TargetMask actual_target) {
    if (actual_target == TargetMask::None || HasTarget(schema.target_mask, actual_target))
        return {true, {}};
    std::string msg = "扩展属性“@";
    msg.append(schema.name);
    msg += "”不能用于";
    msg.append(target_mask_label(actual_target));
    const std::string allowed = format_target_mask(schema.target_mask);
    if (!allowed.empty()) {
        msg += "，仅允许用于：";
        msg += allowed;
    }
    msg += "。";
    return {false, std::move(msg)};
}

[[nodiscard]] inline ValidationResult validate_attr_value(const AttrSchemaView& schema,
                                                          std::string_view raw_value) {
    const std::string_view unquoted = strip_attr_quotes(raw_value);
    const std::string_view trimmed = trim_attr_ws(unquoted);
    const bool required = HasSchemaFlag(schema.flags, SchemaFlags::Required);
    const auto kind = static_cast<ValueKind>(schema.value_kind);

    if (trimmed.empty()) {
        if (required) {
            std::string msg = "扩展属性“@";
            msg.append(schema.name);
            msg += "”的值不能为空。";
            return {false, std::move(msg)};
        }
        return {true, {}};
    }

    switch (kind) {
        case ValueKind::None:
        case ValueKind::Bool: {
            if (!try_parse_bool_attr_value(raw_value)) {
                std::string msg = "扩展属性“@";
                msg.append(schema.name);
                msg += "”的值“";
                msg.append(trimmed);
                msg += "”无效，布尔属性仅支持 真/假/true/false/1/0/yes/no。";
                return {false, std::move(msg)};
            }
            return {true, {}};
        }
        case ValueKind::Int: {
            const bool require_positive = HasSchemaFlag(schema.flags, SchemaFlags::Positive);
            if (!try_parse_int_attr_value(raw_value, require_positive)) {
                const bool is_valid_any_int = try_parse_int_attr_value(raw_value, false).has_value();
                std::string msg = "扩展属性“@";
                msg.append(schema.name);
                msg += "”的值“";
                msg.append(trimmed);
                if (require_positive && is_valid_any_int)
                    msg += "”必须为正整数（> 0）。";
                else
                    msg += "”不是有效的整数。";
                return {false, std::move(msg)};
            }
            return {true, {}};
        }
        case ValueKind::Enum: {
            if (schema.name == "调用约定") {
                if (!try_parse_calling_convention(raw_value)) {
                    std::string msg = "扩展属性“@";
                    msg.append(schema.name);
                    msg += "”的值“";
                    msg.append(trimmed);
                    msg += "”无效，可选值：默认|C调用|系统调用|快速调用|对象调用|向量调用（亦支持 default/cdecl/stdcall/fastcall/thiscall/vectorcall）。";
                    return {false, std::move(msg)};
                }
                return {true, {}};
            }
            if (!schema.enum_options.empty() &&
                !validate_enum_attr_value(raw_value, schema.enum_options)) {
                std::string msg = "扩展属性“@";
                msg.append(schema.name);
                msg += "”的值“";
                msg.append(trimmed);
                msg += "”无效，可选值：";
                msg.append(schema.enum_options);
                msg += "。";
                return {false, std::move(msg)};
            }
            return {true, {}};
        }
        case ValueKind::RoutePath: {
            if (!validate_route_path_attr_value(raw_value)) {
                std::string msg = "扩展属性“@";
                msg.append(schema.name);
                msg += "”的路由路径“";
                msg.append(trimmed);
                msg += "”无效，必须以 / 开头且不能包含空白字符。";
                return {false, std::move(msg)};
            }
            return {true, {}};
        }
        case ValueKind::Range: {
            if (!validate_range_attr_value(raw_value)) {
                std::string msg = "扩展属性“@";
                msg.append(schema.name);
                msg += "”的范围“";
                msg.append(trimmed);
                msg += "”无效，请使用 最小值..最大值 或 最小值,最大值（且最小值 <= 最大值）。";
                return {false, std::move(msg)};
            }
            return {true, {}};
        }
        case ValueKind::String:
        default:
            return {true, {}};
    }
}

[[nodiscard]] inline ValidationResult validate_attr_target(const attr_schema_item& item,
                                                           TargetMask actual_target) {
    return validate_attr_target(AttrSchemaView::from_item(item), actual_target);
}

[[nodiscard]] inline ValidationResult validate_attr_value(const attr_schema_item& item,
                                                          std::string_view raw_value) {
    return validate_attr_value(AttrSchemaView::from_item(item), raw_value);
}

} // namespace edk::attrs
