#include "ide_code_compiler_internal.hpp"

#include "easy_lang/decl_line.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace easycore_ide::core {

std::string format_sdk_default_arg_literal(const SdkArgMeta& arg,
                                           eobjparse::text::Charset cs) {
    const auto& tok = arg.default_token;
    if (tok.empty()) return {};
    if (tok[0] == 0x17u && tok.size() == 9u) {
        double val = 0.0;
        std::memcpy(&val, tok.data() + 1, sizeof(double));
        if (!std::isfinite(val)) return {};
        if (std::fabs(val) < 9007199254740992.0 && std::floor(val) == val) {
            return std::to_string(static_cast<int64_t>(val));
        }
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.15g", val);
        return buf;
    }
    if (tok[0] == 0x18u && tok.size() == 3u) {
        const uint16_t raw = static_cast<uint16_t>(tok[1]) |
                             static_cast<uint16_t>(static_cast<uint16_t>(tok[2]) << 8u);
        return raw != 0u ? "真" : "假";
    }
    if (tok[0] == 0x1Au && tok.size() >= 6u) {
        uint32_t len = 0;
        std::memcpy(&len, tok.data() + 1, sizeof(uint32_t));
        if (len == 0u || static_cast<size_t>(len) > tok.size() - 5u) return {};
        size_t str_len = static_cast<size_t>(len);
        if (str_len > 0u && tok[5u + str_len - 1u] == 0u) --str_len;
        const std::string_view raw_sv(reinterpret_cast<const char*>(tok.data() + 5u), str_len);
        const std::string u8 = eobjparse::text::DecodeToUtf8(raw_sv, cs);
        if (u8.find('\n') != std::string::npos || u8.find('\r') != std::string::npos) {
            return {};
        }
        if (u8.find('"') != std::string::npos) {
            if (u8.find("”") != std::string::npos) return {};
            return "“" + u8 + "”";
        }
        return "\"" + u8 + "\"";
    }
    return {};
}

void SdkEventMeta::decode_universal_description() {
    const auto info = edk::universal::parse_event_description(explain);
    if (info.key.empty()) return;
    key.assign(info.key);
    explain.erase(0, explain.size() - info.text.size());
}

SdkAttrSchemaMeta make_sdk_attr_schema(const edk::attrs::attr_schema_item& item,
                                       uint16_t library_slot,
                                       std::string_view ns_utf8) {
    SdkAttrSchemaMeta sm;
    sm.library_slot   = library_slot;
    sm.name           = item.name_utf8 ? item.name_utf8 : "";
    sm.alias          = item.alias_utf8 ? item.alias_utf8 : "";
    sm.group          = item.group_utf8 ? item.group_utf8 : "";
    sm.doc            = item.doc_utf8 ? item.doc_utf8 : "";
    sm.default_value  = item.default_value_utf8 ? item.default_value_utf8 : "";
    sm.enum_options   = item.enum_options_utf8 ? item.enum_options_utf8 : "";
    sm.namespace_name = std::string(ns_utf8);
    sm.target_mask    = item.target_mask;
    sm.value_kind     = item.value_kind;
    sm.origin         = item.origin;
    sm.flags          = item.flags;
    sm.hook_cmd_slot  = item.hook_cmd_slot;
    sm.hook_flags     = item.hook_flags;
    return sm;
}

edk::runtime::UiKind project_ui_kind(eobjparse::sections::CompileTarget target) noexcept {
    using CT = eobjparse::sections::CompileTarget;
    using UI = edk::runtime::UiKind;
    if (target == CT::UniversalApp) return UI::AlGui;
    if (target == CT::LinuxConsole || target == CT::LinuxModule ||
        eobjparse::sections::IsMobileNativeTarget(target)) {
        return UI::None;
    }
    return UI::Win32;
}

edk::abi::OsFlag project_target_os(eobjparse::sections::CompileTarget target) noexcept {
    using CT = eobjparse::sections::CompileTarget;
    if (target == CT::LinuxConsole || target == CT::LinuxModule) {
        return edk::abi::OsFlag::Linux;
    }
    if (target == CT::AndroidNativeApp) {
        return edk::abi::OsFlag::Android;
    }
    return edk::abi::OsFlag::Windows;
}

edk::abi::OsFlag project_target_os(const eobjparse::Project& project) noexcept {
    const auto base = project_target_os(project.systemInfo.target);
    if (base != edk::abi::OsFlag::Windows)
        return base;
    if (const auto& target = project.compileConditions.target)
        return target->android() ? edk::abi::OsFlag::Android :
               target->windows() ? edk::abi::OsFlag::Windows : edk::abi::OsFlag::Linux;
    return edk::abi::OsFlag::Windows;
}

bool project_windows_enabled(const eobjparse::Project& project) noexcept {
    if (eobjparse::sections::IsMobileNativeTarget(project.systemInfo.target)) return false;
    return project.systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp ||
           project_target_os(project) == edk::abi::OsFlag::Windows;
}

std::span<const eobjparse::sections::Form> visible_forms(const eobjparse::Project& project) noexcept {
    if (!project_windows_enabled(project)) return {};
    return project.resource.forms;
}

std::string strip_spaces_utf8(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        if (s[i] == ' ' || s[i] == '\t') {
            ++i;
        } else if (s.substr(i).starts_with("\xE3\x80\x80")) { // U+3000
            i += 3u;
        } else {
            out.push_back(s[i++]);
        }
    }
    return out;
}

bool is_core_runtime_qualifier(std::string_view source) noexcept {
    return eobjparse::text::CaseInsensitiveEqualUtf8(source, "ert") ||
           eobjparse::text::CaseInsensitiveEqualUtf8(source, "krnln") ||
           source == "系统核心支持库" ||
           source == "核心支持库";
}

bool matches_name_or_compact_utf8(std::string_view source, std::string_view candidate) {
    if (candidate.empty()) return false;
    if (eobjparse::text::CaseInsensitiveEqualUtf8(source, candidate)) return true;
    const std::string compact = strip_spaces_utf8(candidate);
    return compact.size() != candidate.size() &&
           eobjparse::text::CaseInsensitiveEqualUtf8(source, compact);
}

bool matches_library_descriptor_qualifier(uint16_t slot,
                                          const eobjparse::sections::LibraryDescriptor& desc,
                                          std::string_view source) {
    if (source.empty()) return true;
    if (slot == 0u && is_core_runtime_qualifier(source)) return true;
    const std::string_view file_stem = eobjparse::library_identity::stem(desc.file);
    return matches_name_or_compact_utf8(source, file_stem) ||
           matches_name_or_compact_utf8(source, desc.name);
}

std::string_view module_path_stem(std::string_view path) noexcept {
    while (!path.empty() && (path.front() == ' ' || path.front() == '\t')) path.remove_prefix(1);
    while (!path.empty() && (path.back() == ' ' || path.back() == '\t')) path.remove_suffix(1);
    if (!path.empty() && path.front() == '$') path.remove_prefix(1);
    if (const size_t slash = path.find_last_of("/\\"); slash != std::string_view::npos) {
        path.remove_prefix(slash + 1u);
    }
    if (path.size() >= 3u &&
        path[path.size() - 3u] == '.' &&
        (path[path.size() - 2u] == 'e' || path[path.size() - 2u] == 'E') &&
        (path[path.size() - 1u] == 'c' || path[path.size() - 1u] == 'C')) {
        path.remove_suffix(3u);
    }
    return path;
}

bool module_record_matches_qualifier(const eobjparse::sections::ModuleRecord& mod,
                                     std::string_view qualifier) noexcept {
    if (qualifier.empty()) return false;
    if (!mod.name.empty() && eobjparse::text::CaseInsensitiveEqualUtf8(qualifier, mod.name)) {
        return true;
    }
    const std::string_view stem = module_path_stem(mod.path);
    return !stem.empty() && eobjparse::text::CaseInsensitiveEqualUtf8(qualifier, stem);
}

const eobjparse::sections::ModuleRecord* find_module_record_for_id(
    const eobjparse::Project& proj,
    uint32_t id) noexcept {
    if (id == 0u || proj.moduleRecords.modules.empty()) return nullptr;
    const uint32_t low = edk::ids::Low24(id);
    for (const auto& mod : proj.moduleRecords.modules) {
        for (const auto& r : mod.ranges) {
            const uint32_t start = edk::ids::Low24(r.id);
            if (low >= start && low - start < r.count) {
                return &mod;
            }
        }
    }
    return nullptr;
}

std::string_view find_module_name_for_id(const eobjparse::Project& proj, uint32_t id) noexcept {
    if (const auto* mod = find_module_record_for_id(proj, id)) return mod->name;
    return {};
}

bool is_imported_module_assembly(const eobjparse::Project& proj,
                                 const eobjparse::sections::Assembly& asm_obj,
                                 std::string_view* out_module_name,
                                 const eobjparse::sections::ModuleRecord** out_module_record) noexcept {
    if (const auto* mod = find_module_record_for_id(proj, asm_obj.id)) {
        if (out_module_name) *out_module_name = mod->name;
        if (out_module_record) *out_module_record = mod;
        return true;
    }
    const auto& assemblies = proj.program.assemblies;
    for (const auto& mod : proj.moduleRecords.modules) {
        for (const auto& r : mod.ranges) {
            for (size_t i = 0; i < assemblies.size(); ++i) {
                if (assemblies[i].id == r.id) {
                    const size_t end = std::min(assemblies.size(), i + static_cast<size_t>(r.count));
                    for (size_t k = i; k < end; ++k) {
                        if (assemblies[k].id == asm_obj.id) {
                            if (out_module_name) *out_module_name = mod.name;
                            if (out_module_record) *out_module_record = &mod;
                            return true;
                        }
                    }
                    break;
                }
            }
        }
    }
    if (asm_obj.name == "__HIDDEN_TEMP_MOD__") {
        if (out_module_name) *out_module_name = {};
        if (out_module_record) *out_module_record = nullptr;
        return true;
    }
    return false;
}

bool is_imported_module_handler(const eobjparse::Project& proj,
                                const eobjparse::sections::Handler& h,
                                const eobjparse::sections::Assembly* owner,
                                std::string_view* out_module_name,
                                const eobjparse::sections::ModuleRecord** out_module_record) noexcept {
    if (const auto* mod = find_module_record_for_id(proj, h.id)) {
        if (out_module_name) *out_module_name = mod->name;
        if (out_module_record) *out_module_record = mod;
        return true;
    }
    if (owner) {
        std::string_view mn;
        const eobjparse::sections::ModuleRecord* mr = nullptr;
        if (is_imported_module_assembly(proj, *owner, &mn, &mr)) {
            if (out_module_name) *out_module_name = mn;
            if (out_module_record) *out_module_record = mr;
            return true;
        }
    }
    if (h.assembly != 0u) {
        if (const auto* mod = find_module_record_for_id(proj, h.assembly)) {
            if (out_module_name) *out_module_name = mod->name;
            if (out_module_record) *out_module_record = mod;
            return true;
        }
    }
    return false;
}

const char* target_os_display_name(edk::platform::ExtOs os) noexcept {
    return edk::platform::display_name(os);
}

const char* target_os_display_name(edk::abi::OsFlag os) noexcept {
    return target_os_display_name(edk::platform::from_legacy_os(os));
}

std::string format_supported_ext_os_list(uint64_t ext_os_mask, bool explicit_mask) {
    if (explicit_mask && ext_os_mask == 0ull) return "无";
    return edk::platform::format_os_list(ext_os_mask, "/");
}

std::string format_supported_os_list(uint16_t os_bits_hi16) {
    return format_supported_ext_os_list(edk::platform::from_legacy_cmd_state(os_bits_hi16));
}

uint64_t library_ext_os_mask(const SdkLibraryInfo& lib) noexcept {
    if (lib.ext_os_mask != 0ull) return lib.ext_os_mask;
    return edk::platform::resolve_library_os(lib.state, nullptr);
}

bool library_supports_os(const SdkLibraryInfo& lib, edk::platform::ExtOs os) noexcept {
    return library_supports_ext_os(library_ext_os_mask(lib), os);
}

uint64_t query_library_ext_os_mask(const edk::abi::lib_info* info) noexcept {
    if (!info) return 0ull;
    const edk::platform::platform_support_table* tbl = nullptr;
    if (info->m_pfnNotify) {
        const auto ret = info->m_pfnNotify(edk::abi::NotifyLib::NasGetPlatformTable, 0, 0);
        const auto raw = static_cast<uintptr_t>(ret);
        if (ret != 0 && ret != edk::abi::Raw(edk::abi::NotifyResult::Err) &&
            raw >= 0x10000u && raw <= (static_cast<uintptr_t>(-1) - 0x10000u)) {
            const auto* candidate = reinterpret_cast<const edk::platform::platform_support_table*>(raw);
            if (edk::platform::is_valid_table(candidate)) tbl = candidate;
        }
    }
    return edk::platform::resolve_library_os(edk::abi::Raw(info->m_dwState), tbl);
}

bool is_command_supported_on_os(const SdkCommandMeta& cmd,
                                edk::platform::ExtOs target_os,
                                bool live_lib_loaded) noexcept {
    if (cmd.ui_unavailable) return false;
    if (cmd.explicit_os_mask) {
        return edk::platform::HasOs(cmd.ext_os_mask, target_os);
    }
    const uint64_t legacy_ext = edk::platform::from_legacy_cmd_state(cmd.state);
    if (legacy_ext != 0ull) {
        return edk::platform::HasOs(legacy_ext, target_os);
    }
    if (!live_lib_loaded) return true;
    return target_os == edk::platform::ExtOs::Windows;
}

bool is_command_supported_on_os(const SdkCommandMeta& cmd,
                                edk::abi::OsFlag target_os,
                                bool live_lib_loaded) noexcept {
    return is_command_supported_on_os(cmd, edk::platform::from_legacy_os(target_os), live_lib_loaded);
}

bool is_type_supported_on_os(const SdkTypeMeta& type,
                             edk::platform::ExtOs target_os,
                             bool live_lib_loaded) noexcept {
    if (type.ui_unavailable) return false;
    if (type.is_window_unit && target_os != edk::platform::ExtOs::Windows &&
        !edk::runtime::is_universal_unit(type.state)) return false;
    if (type.explicit_os_mask) {
        return edk::platform::HasOs(type.ext_os_mask, target_os);
    }
    const uint64_t legacy_ext = edk::platform::from_legacy_bits(type.state);
    if (legacy_ext != 0ull) {
        return edk::platform::HasOs(legacy_ext, target_os);
    }
    if (!live_lib_loaded) return true;
    return target_os == edk::platform::ExtOs::Windows;
}

bool is_type_supported_on_os(const SdkTypeMeta& type,
                             edk::abi::OsFlag target_os,
                             bool live_lib_loaded) noexcept {
    return is_type_supported_on_os(type, edk::platform::from_legacy_os(target_os), live_lib_loaded);
}

bool is_property_supported_on_os(const SdkPropertyMeta& prop,
                                 edk::platform::ExtOs target_os,
                                 bool legacy_sys) noexcept {
    if (prop.is_element) return true;
    if (prop.explicit_os_mask) {
        return edk::platform::HasOs(prop.ext_os_mask, target_os);
    }
    const uint64_t legacy_ext = edk::platform::from_legacy_cmd_state(prop.prop_state);
    if (legacy_ext != 0ull) {
        return edk::platform::HasOs(legacy_ext, target_os);
    }
    (void)legacy_sys;
    return target_os == edk::platform::ExtOs::Windows;
}

bool is_property_supported_on_os(const SdkPropertyMeta& prop,
                                 edk::abi::OsFlag target_os,
                                 bool legacy_sys) noexcept {
    return is_property_supported_on_os(prop, edk::platform::from_legacy_os(target_os), legacy_sys);
}

bool is_event_supported_on_os(const SdkEventMeta& ev,
                              edk::platform::ExtOs target_os,
                              bool legacy_sys) noexcept {
    if (ev.explicit_os_mask) {
        return edk::platform::HasOs(ev.ext_os_mask, target_os);
    }
    const uint64_t legacy_ext = edk::platform::from_legacy_event_state(ev.state);
    if (legacy_ext != 0ull) {
        return edk::platform::HasOs(legacy_ext, target_os);
    }
    (void)legacy_sys;
    return target_os == edk::platform::ExtOs::Windows;
}

bool is_event_supported_on_os(const SdkEventMeta& ev,
                              edk::abi::OsFlag target_os,
                              bool legacy_sys) noexcept {
    return is_event_supported_on_os(ev, edk::platform::from_legacy_os(target_os), legacy_sys);
}

bool constant_text_uses_length_placeholder(std::string_view text) noexcept {
    if (text.size() > kConstantInlineTextMaxBytes) return true;
    for (char ch : text) {
        if (ch == '\r' || ch == '\n' || ch == '"') return true;
    }
    return false;
}

bool is_constant_length_placeholder(std::string_view val, size_t* out_len) noexcept {
    constexpr std::string_view kPrefix = "<文本长度";
    if (val.size() < kPrefix.size() + 3 || !val.starts_with(kPrefix) || val.back() != '>') return false;
    std::string_view inner = val.substr(kPrefix.size(), val.size() - kPrefix.size() - 1);
    while (!inner.empty() && inner.front() == ' ') inner.remove_prefix(1);
    if (inner.starts_with(":")) {
        inner.remove_prefix(1);
    } else if (inner.starts_with("：")) {
        inner.remove_prefix(std::string_view("：").size());
    } else {
        return false;
    }
    while (!inner.empty() && inner.front() == ' ') inner.remove_prefix(1);
    while (!inner.empty() && inner.back() == ' ') inner.remove_suffix(1);
    if (inner.empty()) return false;
    size_t n = 0;
    for (char ch : inner) {
        if (ch < '0' || ch > '9') return false;
        n = n * 10u + static_cast<size_t>(ch - '0');
    }
    if (out_len) *out_len = n;
    return true;
}

namespace {

uint32_t resolve_type_name_impl(const eobjparse::Project& proj,
                                const SdkMetadataIndex& sdk,
                                std::string_view type_name_utf8,
                                std::string* out_unsupported_reason,
                                const detail::ProjectSymbolIndex* sym_index) {
    if (out_unsupported_reason) out_unsupported_reason->clear();
    const std::string_view t = trim_ascii_sv(type_name_utf8);
    if (t.empty()) return 0u;
    const auto target_os = project_target_os(proj);

    if (const uint32_t builtin = easy_lang::builtin_type_id_from_name(t); builtin != 0u) {
        return builtin;
    }
    if (t == "JSON" || t == "Json" || t == "json") {
        if (const auto* jt = sdk.find_type_by_id(edk::abi::kJsonDataType)) {
            if (!sdk.type_available(*jt, target_os)) {
                if (out_unsupported_reason) {
                    *out_unsupported_reason = detail::format_unsupported_type_os_reason(*jt, target_os);
                }
                return 0u;
            }
        }
        return edk::abi::kJsonDataType;
    }

    // 用户自定义数据类型/类模块优先于隐藏的易模块声明桩，避免同名覆盖
    if (sym_index) {
        const std::string t_key(t);
        if (const auto it = sym_index->datatype_by_name.find(t_key);
            it != sym_index->datatype_by_name.end() && !(it->second->flags & 0x02u)) {
            return it->second->id;
        }
        if (const auto it = sym_index->class_by_name.find(t_key);
            it != sym_index->class_by_name.end() &&
            !(it->second->classFlags & 2u) &&
            !sym_index->imported_asm_mod_index.contains(it->second->id)) {
            return it->second->id;
        }
        if (const auto it = sym_index->datatype_by_name.find(t_key);
            it != sym_index->datatype_by_name.end()) {
            return it->second->id;
        }
        if (const auto it = sym_index->class_by_name.find(t_key);
            it != sym_index->class_by_name.end()) {
            return it->second->id;
        }
    } else {
        for (const auto& dt : proj.program.dataTypes) {
            if (!(dt.flags & 0x02u) && dt.name == t) return dt.id;
        }
        for (const auto& a : proj.program.assemblies) {
            if (a.IsClass() && !(a.classFlags & 2u) && !is_imported_module_assembly(proj, a) && a.name == t) return a.id;
        }
        for (const auto& dt : proj.program.dataTypes) {
            if (dt.name == t) return dt.id;
        }
        for (const auto& a : proj.program.assemblies) {
            if (a.IsClass() && a.name == t) return a.id;
        }
    }
    if (const auto* st = sdk.find_type_by_name(t)) {
        if (sdk.type_available(*st, target_os)) {
            return st->type_id;
        }
        const std::string low = to_lower_ascii(t);
        for (const auto& cand : sdk.types()) {
            if (cand.hidden || cand.ui_unavailable) continue;
            if (cand.name != t && (cand.english.empty() || to_lower_ascii(cand.english) != low)) continue;
            if (sdk.type_available(cand, target_os)) {
                return cand.type_id;
            }
        }
        if (out_unsupported_reason) {
            *out_unsupported_reason = detail::format_unsupported_type_os_reason(*st, target_os);
        }
        return 0u;
    }
    if (out_unsupported_reason) {
        for (const auto& item : sdk.types()) {
            if (!item.ui_unavailable || item.hidden || item.name != t) continue;
            *out_unsupported_reason = "组件「" + item.name + "」与当前工程的窗口体系不兼容";
            return 0u;
        }
    }
    if (t.starts_with("类型_")) {
        char* endp = nullptr;
        const unsigned long v = std::strtoul(std::string(t.substr(std::string_view("类型_").size())).c_str(),
                                             &endp, 16);
        if (endp && *endp == '\0') return static_cast<uint32_t>(v);
    }
    return 0u;
}

} // namespace

namespace detail {

void parse_array_bounds(std::string_view text, eobjparse::sections::Variable& v) {
    easy_lang::apply_decl_array_bounds(text, v, 200u);
}

// 保存声明时仍需写入原库类型 ID，不能让目标切换把 Win32 类型变成整数。
uint32_t declaration_type(const eobjparse::Project& proj,
                          const SdkMetadataIndex& sdk,
                          std::string_view name,
                          std::string* error,
                          const ProjectSymbolIndex* sym_index) {
    const auto id = resolve_type_name_impl(proj, sdk, name, error, sym_index);
    if (id || project_windows_enabled(proj)) return id;
    for (const auto& type : sdk.types()) {
        if (type.hidden || !type.is_window_unit || edk::runtime::is_universal_unit(type.state)) continue;
        if (type.name == name || (!type.english.empty() && eobjparse::text::CaseInsensitiveEqualUtf8(type.english, name)))
            return type.type_id;
    }
    return 0;
}

} // namespace detail

uint32_t allocate_project_id(eobjparse::Project& proj, uint32_t kind_high_byte) {
    return detail::StagedIdAllocator::next_from(proj.program.allocatedId, kind_high_byte);
}

uint32_t resolve_type_name(const eobjparse::Project& proj,
                           const SdkMetadataIndex& sdk,
                           std::string_view type_name_utf8,
                           std::string* out_unsupported_reason) {
    return resolve_type_name_impl(proj, sdk, type_name_utf8, out_unsupported_reason, nullptr);
}

} // namespace easycore_ide::core
