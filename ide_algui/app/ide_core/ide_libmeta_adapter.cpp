#include "ide_libmeta_adapter.hpp"

#include "ide_project_store.hpp"

#include <edk/abi.hpp>
#include <edk/attributes.hpp>
#include <edk/ids.hpp>
#include <edk/platform.hpp>
#include <edk/runtime_identity.hpp>
#include <eobjparse/text.hpp>

#include <cstring>
#include <utility>

namespace easycore_ide::core {

namespace {

uint32_t qualify_sdk_type(uint32_t dt, uint16_t lib_slot) noexcept {
    if (dt == 0u) return 0u;
    if (edk::ids::IsLibraryDataType(dt) && (dt >> 16u) == 0u) {
        return dt | (static_cast<uint32_t>(lib_slot + 1u) << 16u);
    }
    return dt;
}

void push_u16_le(std::vector<uint8_t>& buf, uint16_t v) {
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
}

void push_u32_le(std::vector<uint8_t>& buf, uint32_t v) {
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
}

void push_f64_le(std::vector<uint8_t>& buf, double v) {
    uint64_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    for (int i = 0; i < 8; ++i) {
        buf.push_back(static_cast<uint8_t>((bits >> (i * 8)) & 0xFFu));
    }
}

std::string format_array_dims(const std::vector<int32_t>& dims) {
    if (dims.empty()) return {};
    if (dims.size() == 1u && dims[0] == 0) return "0";
    std::string out;
    for (size_t i = 0; i < dims.size(); ++i) {
        if (dims[i] > 0) {
            if (!out.empty()) out.push_back(',');
            out += std::to_string(dims[i]);
        }
    }
    return out;
}

} // namespace

std::vector<uint8_t> encode_typed_default_token(
    const easy_libmeta::TypedDefault& def,
    eobjparse::text::Charset project_cs) {
    std::vector<uint8_t> tok;
    switch (def.kind) {
        case easy_libmeta::TypedDefault::Kind::Int: {
            tok.reserve(9u);
            tok.push_back(0x17u);
            push_f64_le(tok, static_cast<double>(def.int_value));
            break;
        }
        case easy_libmeta::TypedDefault::Kind::Bool: {
            tok.reserve(3u);
            tok.push_back(0x18u);
            push_u16_le(tok, def.bool_value ? 0xFFFFu : 0x0000u);
            break;
        }
        case easy_libmeta::TypedDefault::Kind::Text: {
            const std::string encoded = eobjparse::text::EncodeFromUtf8(def.text_value, project_cs);
            tok.reserve(5u + encoded.size() + 1u);
            tok.push_back(0x1Au);
            push_u32_le(tok, static_cast<uint32_t>(encoded.size() + 1u));
            tok.insert(tok.end(),
                       reinterpret_cast<const uint8_t*>(encoded.data()),
                       reinterpret_cast<const uint8_t*>(encoded.data() + encoded.size()));
            tok.push_back(0u);
            break;
        }
    }
    return tok;
}

void inject_library_meta_into_sdk(
    SdkMetadataIndex& sdk,
    uint16_t slot,
    const easy_libmeta::LibraryMeta& meta,
    eobjparse::text::Charset project_cs,
    std::string_view arch,
    const std::string& file_path_utf8) {
    // 1. Library-level metadata
    SdkLibraryInfo li;
    li.slot = slot;
    li.state = meta.state;
    li.ext_os_mask = easy_libmeta::resolve_library_os(meta);
    li.language = meta.language;
    li.req_sys_major = meta.requirements.sys_major;
    li.req_sys_minor = meta.requirements.sys_minor;
    li.file_stem = !meta.file_stem.empty() ? meta.file_stem : (slot == 0u ? std::string("ert") : std::string{});
    li.file_path = file_path_utf8;
    li.name = meta.name;
    li.guid = meta.guid;
    li.explain = meta.explain;
    li.major_ver = meta.version.major;
    li.minor_ver = meta.version.minor;
    li.author = meta.author.name;
    li.zip_code = meta.author.zip_code;
    li.address = meta.author.address;
    li.phone = meta.author.phone;
    li.qq_fax = meta.author.fax;
    li.email = meta.author.email;
    li.homepage = meta.author.homepage;
    li.other = meta.author.other;
    li.categories = meta.categories;

    // 2. Commands (with sparse arch_overrides & typed default tokens)
    std::vector<SdkCommandMeta> commands;
    commands.reserve(meta.commands.size());
    for (size_t k = 0; k < meta.commands.size(); ++k) {
        const auto& c = meta.commands[k];
        const int32_t cmd_idx = static_cast<int32_t>(k);
        const auto resolved_sig = easy_libmeta::resolved_command_signature(meta, cmd_idx, arch);

        SdkCommandMeta m;
        m.library_slot = slot;
        m.command_id = static_cast<uint32_t>(c.index >= 0 ? c.index : cmd_idx);
        m.state = c.state;
        m.syntax_key = c.syntax_key;
        const uint32_t raw_ret = resolved_sig ? resolved_sig->return_type : c.return_type;
        m.return_type = qualify_sdk_type(raw_ret, slot);
        m.arg_count = static_cast<int32_t>(c.args.size());
        m.category = c.category;
        m.user_level = c.user_level;
        m.hidden = (c.category == -1) ||
                   edk::abi::HasFlag(static_cast<edk::abi::CommandState>(c.state),
                                     edk::abi::CommandState::Hidden | edk::abi::CommandState::Error);
        m.name = c.name;
        m.english = c.english;
        m.explain = c.explain;

        m.args.reserve(c.args.size());
        for (size_t a_idx = 0; a_idx < c.args.size(); ++a_idx) {
            const auto& a = c.args[a_idx];
            SdkArgMeta am;
            const uint32_t raw_arg_dt =
                (resolved_sig && a_idx < resolved_sig->arg_types.size())
                    ? resolved_sig->arg_types[a_idx]
                    : a.type;
            am.type = qualify_sdk_type(raw_arg_dt, slot);
            am.state = a.state;
            am.name = a.name;
            am.explain = a.explain;
            if (a.default_value.has_value()) {
                am.default_token = encode_typed_default_token(*a.default_value, project_cs);
            }
            m.args.push_back(std::move(am));
        }

        const auto cmd_os = easy_libmeta::resolve_command_os(meta, cmd_idx);
        m.ext_os_mask = cmd_os.mask;
        m.explicit_os_mask = cmd_os.explicit_mask;
        commands.push_back(std::move(m));
    }

    // 3. Data types (properties, arch-overridden elements, events, methods)
    std::vector<SdkTypeMeta> types;
    types.reserve(meta.types.size());
    for (size_t t_idx = 0; t_idx < meta.types.size(); ++t_idx) {
        const auto& dt = meta.types[t_idx];
        const int32_t type_idx = static_cast<int32_t>(t_idx);

        SdkTypeMeta tm;
        tm.library_slot = slot;
        tm.type_id = (static_cast<uint32_t>(slot + 1u) << 16u) | static_cast<uint32_t>(t_idx + 1u);
        tm.state = dt.state;
        tm.name = dt.name;
        tm.english = dt.english;
        tm.explain = dt.explain;
        tm.is_enum = edk::abi::HasFlag(static_cast<edk::abi::DataTypeState>(dt.state),
                                       edk::abi::DataTypeState::Enum);
        tm.is_window_unit = edk::abi::HasFlag(static_cast<edk::abi::DataTypeState>(dt.state),
                                              edk::abi::DataTypeState::WindowUnit);
        tm.hidden = edk::abi::HasFlag(static_cast<edk::abi::DataTypeState>(dt.state),
                                      edk::abi::DataTypeState::Hidden | edk::abi::DataTypeState::Error);

        // Properties
        for (size_t p_idx = 0; p_idx < dt.properties.size(); ++p_idx) {
            const auto& prop = dt.properties[p_idx];
            if (prop.name.empty() ||
                edk::abi::HasFlag(static_cast<edk::abi::PropertyState>(prop.state),
                                  edk::abi::PropertyState::Hidden)) {
                continue;
            }
            SdkPropertyMeta pm;
            pm.owner_type = tm.type_id;
            pm.member_id = static_cast<uint32_t>(p_idx + 1u);
            pm.value_type = edk::abi::UnitPropertyDataType(static_cast<edk::abi::PropertyKind>(prop.kind));
            pm.prop_state = prop.state;
            pm.prop_kind = prop.kind;
            pm.is_element = false;
            pm.name = prop.name;
            pm.english = prop.english;
            pm.explain = prop.explain;
            const auto pk = static_cast<edk::abi::PropertyKind>(prop.kind);
            if (!prop.pick_strings.empty() &&
                (pk == edk::abi::PropertyKind::PickSpecInt ||
                 pk == edk::abi::PropertyKind::PickInt ||
                 pk == edk::abi::PropertyKind::PickText ||
                 pk == edk::abi::PropertyKind::EditPickText)) {
                pm.pick_options = prop.pick_strings;
            }
            tm.properties.push_back(std::move(pm));
        }

        // Elements (with sparse arch_overrides applied)
        if (!dt.elements.empty() &&
            !edk::abi::HasFlag(static_cast<edk::abi::DataTypeState>(dt.state),
                               edk::abi::DataTypeState::NoElementTable)) {
            const auto resolved_el_types = easy_libmeta::resolved_type_element_types(meta, type_idx, arch);
            for (size_t e_idx = 0; e_idx < dt.elements.size(); ++e_idx) {
                const auto& el = dt.elements[e_idx];
                if (el.name.empty() ||
                    edk::abi::HasFlag(static_cast<edk::abi::ElementState>(el.state),
                                      edk::abi::ElementState::Hidden)) {
                    continue;
                }
                SdkPropertyMeta pm;
                pm.owner_type = tm.type_id;
                pm.member_id = static_cast<uint32_t>(e_idx + 1u);
                const uint32_t raw_el_dt =
                    (e_idx < resolved_el_types.size()) ? resolved_el_types[e_idx] : el.type;
                pm.value_type = qualify_sdk_type(raw_el_dt, slot);
                pm.is_element = true;
                pm.element_state = el.state;
                if (el.default_value.has_value()) {
                    switch (el.default_value->kind) {
                        case easy_libmeta::TypedDefault::Kind::Int:
                            pm.default_value = static_cast<int32_t>(el.default_value->int_value);
                            break;
                        case easy_libmeta::TypedDefault::Kind::Bool:
                            pm.default_value = el.default_value->bool_value ? 1 : 0;
                            break;
                        case easy_libmeta::TypedDefault::Kind::Text:
                            pm.default_text = el.default_value->text_value;
                            break;
                    }
                }
                if (!tm.is_enum) {
                    pm.array_spec = format_array_dims(el.array_dims);
                }
                pm.name = el.name;
                pm.english = el.english;
                pm.explain = el.explain;
                tm.properties.push_back(std::move(pm));
            }
        }

        // Events
        tm.events.reserve(dt.events.size());
        for (const auto& ev : dt.events) {
            if (ev.name.empty() ||
                edk::abi::HasFlag(static_cast<edk::abi::EventState>(ev.state),
                                  edk::abi::EventState::Hidden)) {
                continue;
            }
            SdkEventMeta em;
            em.state = ev.state;
            em.return_type = qualify_sdk_type(ev.return_type, slot);
            em.name = ev.name;
            em.explain = ev.explain;
            em.args.reserve(ev.args.size());
            for (const auto& ea : ev.args) {
                SdkEventArgMeta am;
                am.type = qualify_sdk_type(ea.type, slot);
                am.by_ref = edk::abi::HasFlag(static_cast<edk::abi::EventArgState>(ea.state),
                                              edk::abi::EventArgState::ByRef);
                am.name = ea.name;
                am.explain = ea.explain;
                em.args.push_back(std::move(am));
            }
            if (edk::runtime::is_universal_unit(tm.state)) {
                em.decode_universal_description();
            }
            tm.events.push_back(std::move(em));
        }

        // Method command indices
        tm.method_cmd_ids.reserve(dt.method_cmd_ids.size());
        for (int32_t cid : dt.method_cmd_ids) {
            if (cid >= 0) {
                tm.method_cmd_ids.push_back(static_cast<uint32_t>(cid));
            }
        }

        types.push_back(std::move(tm));
    }

    // 4. Library constants
    std::vector<SdkConstMeta> consts;
    consts.reserve(meta.constants.size());
    for (size_t c_idx = 0; c_idx < meta.constants.size(); ++c_idx) {
        const auto& c = meta.constants[c_idx];
        SdkConstMeta cm;
        cm.library_slot = slot;
        cm.encoded_id = (static_cast<uint32_t>(c_idx + 1u) << 16u) | static_cast<uint32_t>(slot + 1u);
        cm.const_type = static_cast<int16_t>(c.kind);
        cm.num_value = (c.kind == edk::abi::ConstType::Bool) ? (c.bool_value ? 1.0 : 0.0) : c.num_value;
        cm.text_value = c.text_value;
        cm.name = c.name;
        cm.english = c.english;
        cm.explain = c.explain;
        consts.push_back(std::move(cm));
    }

    // 5. Extended attribute schemas
    std::vector<SdkAttrSchemaMeta> attr_schemas;
    attr_schemas.reserve(meta.attr_schemas.size());
    const std::string fallback_ns = !meta.name.empty() ? meta.name : li.file_stem;
    for (const auto& as : meta.attr_schemas) {
        if (as.name.empty()) continue;
        SdkAttrSchemaMeta sm;
        sm.library_slot = slot;
        sm.name = as.name;
        sm.alias = as.alias;
        sm.group = as.group;
        sm.doc = as.doc;
        sm.default_value = as.default_value;
        sm.enum_options = as.enum_options;
        sm.namespace_name = !as.namespace_name.empty() ? as.namespace_name : fallback_ns;
        sm.target_mask = as.target_mask;
        sm.value_kind = as.value_kind;
        sm.origin = static_cast<uint8_t>(edk::attrs::Origin::LibraryExtension);
        sm.flags = as.flags;
        sm.hook_cmd_slot = as.hook_cmd_slot;
        sm.hook_flags = as.hook_flags;
        attr_schemas.push_back(std::move(sm));
    }

    // 6. Commit into SdkMetadataIndex with 64-bit ExtOs platform_table
    sdk.replace_library_metadata(
        slot,
        std::move(commands),
        std::move(types),
        std::move(consts),
        std::move(li),
        std::move(attr_schemas),
        meta.platform_table);
}

bool load_library_meta_into_sdk(
    SdkMetadataIndex& sdk,
    uint16_t slot,
    const std::filesystem::path& meta_json_path,
    eobjparse::text::Charset project_cs,
    std::string_view arch,
    std::string* out_err) {
    easy_libmeta::LibraryMeta meta;
    if (!easy_libmeta::load_library_meta_file(meta_json_path, meta, out_err)) {
        return false;
    }
    inject_library_meta_into_sdk(sdk, slot, meta, project_cs, arch, fs_path_to_utf8(meta_json_path));
    return true;
}

} // namespace easycore_ide::core
