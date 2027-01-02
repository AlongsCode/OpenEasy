#pragma once

// 离线 lib.meta.json v2 模型，字段与 edk/include/edk/meta_json.hpp 的输出一一对应。
// commands/types/constants 是 0 起的稠密数组，下标即 ABI 序号；
// arch_overrides 只记录与主架构不同的类型（取代旧的 sdkprobe64 探测），可用 inherits 继承另一架构。

#include <edk/abi.hpp>
#include <edk/attributes.hpp>
#include <edk/platform.hpp>

#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace easy_libmeta {

inline constexpr std::uint32_t kMetaSchemaVersion = 2u;

struct VersionInfo {
    std::int32_t major = 0;
    std::int32_t minor = 0;
    std::int32_t build = 0;

    [[nodiscard]] bool operator==(const VersionInfo&) const = default;
};

struct RequiresInfo {
    std::int32_t sys_major  = 0;
    std::int32_t sys_minor  = 0;
    std::int32_t core_major = 0;
    std::int32_t core_minor = 0;

    [[nodiscard]] bool operator==(const RequiresInfo&) const = default;
};

struct AuthorInfo {
    std::string name;
    std::string zip_code;
    std::string address;
    std::string phone;
    std::string fax;
    std::string email;
    std::string homepage;
    std::string other;

    [[nodiscard]] bool operator==(const AuthorInfo&) const = default;
};

struct StaticLinkInfo {
    std::string              notify_symbol;
    std::vector<std::string> dependent_libs;

    [[nodiscard]] bool operator==(const StaticLinkInfo&) const = default;
};

struct AttrSchemaMeta {
    std::string   name;
    std::string   alias;
    std::string   group;
    std::string   doc;
    std::string   default_value;
    std::string   enum_options;
    std::string   namespace_name; // JSON key: "namespace"
    std::uint32_t target_mask   = 0u;
    std::uint8_t  value_kind    = 0u;
    std::uint8_t  origin        = static_cast<std::uint8_t>(edk::attrs::Origin::LibraryExtension);
    std::uint16_t flags         = 0u;
    std::int32_t  hook_cmd_slot = edk::attrs::kNoHookCmdSlot;
    std::uint32_t hook_flags    = 0u;

    [[nodiscard]] edk::attrs::AttrSchemaView as_view() const noexcept {
        return edk::attrs::AttrSchemaView{
            name,
            alias,
            default_value,
            enum_options,
            target_mask,
            value_kind,
            flags,
        };
    }

    [[nodiscard]] bool operator==(const AttrSchemaMeta&) const = default;
};

struct TypedDefault {
    enum class Kind : std::uint8_t {
        Int  = 0,
        Bool = 1,
        Text = 2,
    };

    Kind         kind       = Kind::Int;
    std::int64_t int_value  = 0;
    bool         bool_value = false;
    std::string  text_value;

    [[nodiscard]] static TypedDefault make_int(std::int64_t v) noexcept {
        TypedDefault d;
        d.kind = Kind::Int;
        d.int_value = v;
        return d;
    }

    [[nodiscard]] static TypedDefault make_bool(bool v) noexcept {
        TypedDefault d;
        d.kind = Kind::Bool;
        d.bool_value = v;
        return d;
    }

    [[nodiscard]] static TypedDefault make_text(std::string v) {
        TypedDefault d;
        d.kind = Kind::Text;
        d.text_value = std::move(v);
        return d;
    }

    [[nodiscard]] bool operator==(const TypedDefault&) const = default;
};

struct CommandArgMeta {
    std::string                 name;
    std::string                 explain;
    std::int16_t                bitmap_index = 0;
    std::int16_t                bitmap_count = 0;
    edk::abi::data_type_t       type         = 0u;
    std::uint32_t               state        = 0u; // edk::abi::ArgState
    std::optional<TypedDefault> default_value;     // JSON key: "default"

    [[nodiscard]] bool operator==(const CommandArgMeta&) const = default;
};

struct CommandMeta {
    std::int32_t                index        = 0;
    std::string                 name;
    std::string                 english;
    std::string                 explain;
    std::string                 symbol;
    std::int16_t                category     = 0;
    std::uint16_t               state        = 0u; // edk::abi::CommandState + legacy OS bits
    edk::abi::data_type_t       return_type  = 0u;
    std::uint16_t               syntax_key   = 0u; // m_wReserved
    std::int16_t                user_level   = edk::abi::Raw(edk::abi::level::simple);
    std::int16_t                bitmap_index = 0;
    std::int16_t                bitmap_count = 0;
    std::vector<CommandArgMeta> args;

    [[nodiscard]] bool operator==(const CommandMeta&) const = default;
};

struct UnitPropertyMeta {
    std::int32_t             index = 0;
    std::string              name;
    std::string              english;
    std::string              explain;
    std::int16_t             kind  = 0;  // edk::abi::PropertyKind (1016 = FileName)
    std::uint16_t            state = 0u; // edk::abi::PropertyState
    // Preserves ALL 4 NUL-separated entries (including empty strings) for PropertyKind::FileName.
    std::vector<std::string> pick_strings;

    [[nodiscard]] bool operator==(const UnitPropertyMeta&) const = default;
};

struct TypeElementMeta {
    std::int32_t                index = 0;
    edk::abi::data_type_t       type  = 0u;
    std::string                 name; // May be empty for unnamed object_handle_element.
    std::string                 english;
    std::string                 explain;
    std::uint32_t               state = 0u; // edk::abi::ElementState
    std::vector<std::int32_t>   array_dims; // Decoded from m_pArySpec
    std::optional<TypedDefault> default_value; // JSON key: "default"

    [[nodiscard]] bool operator==(const TypeElementMeta&) const = default;
};

struct EventArgMeta {
    std::string           name;
    std::string           explain;
    std::uint32_t         state = 0u; // edk::abi::EventArgState
    edk::abi::data_type_t type  = 0u;

    [[nodiscard]] bool operator==(const EventArgMeta&) const = default;
};

struct EventMeta {
    std::int32_t              index       = 0;
    std::string               name;
    std::string               explain;
    std::uint32_t             state       = 0u; // edk::abi::EventState
    edk::abi::data_type_t     return_type = 0u;
    std::vector<EventArgMeta> args;

    [[nodiscard]] bool operator==(const EventMeta&) const = default;
};

struct TypeMeta {
    std::int32_t                  index         = 0;
    std::string                   name;
    std::string                   english;
    std::string                   explain;
    std::uint32_t                 state         = 0u; // edk::abi::DataTypeState + legacy OS bits
    std::uint32_t                 unit_bmp_id   = 0u;
    bool                          has_interface = false;
    std::vector<std::int32_t>     method_cmd_ids;
    std::int32_t                  event_version = 2; // 1 (event_info) | 2 (event_info2)
    std::vector<UnitPropertyMeta> properties;
    std::vector<TypeElementMeta>  elements;
    std::vector<EventMeta>        events;

    [[nodiscard]] bool operator==(const TypeMeta&) const = default;
};

struct ConstantMeta {
    std::int32_t        index      = 0;
    std::string         name;
    std::string         english;
    std::string         explain;
    std::int16_t        layout     = 1;
    edk::abi::ConstType kind       = edk::abi::ConstType::Null;
    double              num_value  = 0.0;
    std::string         num_bits_hex; // Exact IEEE-754 f64 hex for ConstType::Num ("0x...")
    bool                bool_value = false;
    std::string         text_value;

    [[nodiscard]] std::uint64_t num_bits() const noexcept {
        std::uint64_t bits = 0;
        std::memcpy(&bits, &num_value, sizeof(bits));
        return bits;
    }
};

// ---- Sparse architecture-specific ABI overrides (replacing sdkprobe64) ----

struct ArchElementOverride {
    std::int32_t          index = 0;
    edk::abi::data_type_t type  = 0u;

    [[nodiscard]] bool operator==(const ArchElementOverride&) const = default;
};

struct ArchTypeOverride {
    std::int32_t                     index = 0;
    std::vector<ArchElementOverride> elements;

    [[nodiscard]] bool operator==(const ArchTypeOverride&) const = default;
};

struct ArchArgOverride {
    std::int32_t          index = 0;
    edk::abi::data_type_t type  = 0u;

    [[nodiscard]] bool operator==(const ArchArgOverride&) const = default;
};

struct ArchCommandOverride {
    std::int32_t                         index = 0;
    std::optional<edk::abi::data_type_t> return_type;
    std::vector<ArchArgOverride>         args;

    [[nodiscard]] bool operator==(const ArchCommandOverride&) const = default;
};

struct ArchOverride {
    std::string                      inherits; // Optional parent arch key (e.g. "x64")
    std::vector<ArchTypeOverride>    types;
    std::vector<ArchCommandOverride> commands;

    [[nodiscard]] bool empty() const noexcept {
        return inherits.empty() && types.empty() && commands.empty();
    }

    [[nodiscard]] bool operator==(const ArchOverride&) const = default;
};

// ---- Two-tier IDE extension contributions ----

struct IdeInsertField {
    std::string              key;
    std::string              label;
    std::string              kind = "text"; // "text" | "bool" | "int" | "enum"
    std::string              default_value;
    std::vector<std::string> enum_options;

    [[nodiscard]] bool operator==(const IdeInsertField&) const = default;
};

struct IdeInsertItem {
    std::string                 id;
    std::string                 label;
    std::string                 submenu;
    std::vector<IdeInsertField> fields;
    std::vector<std::string>    template_lines;
    std::vector<std::string>    menu;
    std::string                 when;

    [[nodiscard]] bool operator==(const IdeInsertItem&) const = default;
};

struct IdeToolContribution {
    std::string                        id;
    std::string                        label;
    std::string                        location;
    std::string                        command;
    std::string                        ext;
    // 以下为可选的远程工具进程字段
    std::string                        icon;
    std::string                        transport;
    std::map<std::string, std::string> executable;
    std::vector<std::string>           permissions;

    [[nodiscard]] bool operator==(const IdeToolContribution&) const = default;
};

struct IdeAttrBadge {
    std::string attr;
    std::string badge;
    std::string color;

    [[nodiscard]] bool operator==(const IdeAttrBadge&) const = default;
};

struct IdeContributes {
    std::vector<IdeInsertItem>       insert_items;   // Tier 1 declarative insertItems[]
    std::vector<IdeToolContribution> tools;          // Tier 2 interactive tools[]
    std::vector<IdeToolContribution> custom_editors; // Tier 2 interactive customEditors[]
    std::vector<IdeAttrBadge>        attr_badges;    // Optional Tier 1 attrBadges[]

    [[nodiscard]] bool empty() const noexcept {
        return insert_items.empty() && tools.empty() &&
               custom_editors.empty() && attr_badges.empty();
    }

    [[nodiscard]] bool operator==(const IdeContributes&) const = default;
};

// ---- Resolved command signature with arch_overrides applied ----

struct ResolvedCommandSignature {
    edk::abi::data_type_t              return_type = 0u;
    std::vector<edk::abi::data_type_t> arg_types;

    [[nodiscard]] bool operator==(const ResolvedCommandSignature&) const = default;
};

// ---- Top-level LibraryMeta document ----

struct LibraryMeta {
    std::uint32_t                                schema_version = kMetaSchemaVersion;
    std::uint32_t                                format_version = edk::abi::lib_format_ver;
    std::string                                  guid;
    std::string                                  name;
    std::string                                  file_stem;
    VersionInfo                                  version;
    RequiresInfo                                 requirements; // JSON key: "requires"
    std::int32_t                                 language = edk::abi::Raw(edk::abi::lang::utf8);
    std::uint32_t                                state    = 0u;
    std::string                                  explain;
    AuthorInfo                                   author;
    std::vector<std::string>                     categories;
    std::vector<std::string>                     depend_files;
    std::string                                  super_template_info;
    StaticLinkInfo                               static_link;
    std::optional<edk::platform::TableSnapshot>  platform_table;
    std::vector<AttrSchemaMeta>                  attr_schemas;
    std::vector<CommandMeta>                     commands;       // Dense 0-based
    std::vector<TypeMeta>                        types;          // Dense 0-based
    std::vector<ConstantMeta>                    constants;      // Dense 0-based
    std::map<std::string, ArchOverride>          arch_overrides; // "x64", "x86", "arm64", ...
    IdeContributes                               ide_contributes;
};

} // namespace easy_libmeta
