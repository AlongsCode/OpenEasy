#include "ez_export.hpp"

#include "easy_lang/ez_project.hpp"
#include <edk/lib_package.hpp>

#include <algorithm>
#include <optional>
#include <vector>

namespace migrate {
namespace {

u32 qualify_sdk_type(u32 dt, u16 lib_slot) noexcept {
    if (dt == 0u) return 0u;
    if (edk::ids::IsLibraryDataType(dt) && (dt >> 16u) == 0u) {
        return dt | (static_cast<u32>(lib_slot + 1u) << 16u);
    }
    return dt;
}

} // namespace

void populate_sdk_from_libmeta(u16 slot,
                               const easy_libmeta::LibraryMeta& meta,
                               core::SdkMetadataIndex& sdk) {
    core::SdkLibraryInfo info;
    info.slot = slot;
    info.state = meta.state;
    info.language = meta.language;
    info.req_sys_major = meta.requirements.sys_major;
    info.req_sys_minor = meta.requirements.sys_minor;
    info.file_stem = meta.file_stem;
    info.name = meta.name;
    info.guid = meta.guid;
    info.explain = meta.explain;
    info.major_ver = meta.version.major;
    info.minor_ver = meta.version.minor;
    info.author = meta.author.name;
    info.zip_code = meta.author.zip_code;
    info.address = meta.author.address;
    info.phone = meta.author.phone;
    info.qq_fax = meta.author.fax;
    info.email = meta.author.email;
    info.homepage = meta.author.homepage;
    info.other = meta.author.other;
    info.categories = meta.categories;

    std::vector<core::SdkCommandMeta> cmds;
    cmds.reserve(meta.commands.size());
    for (const auto& c : meta.commands) {
        core::SdkCommandMeta m;
        m.library_slot = slot;
        m.command_id = static_cast<u32>(c.index);
        m.state = c.state;
        m.syntax_key = c.syntax_key;
        m.return_type = qualify_sdk_type(c.return_type, slot);
        m.arg_count = static_cast<int32_t>(c.args.size());
        m.category = c.category;
        m.user_level = c.user_level;
        m.hidden = c.category == -1 ||
                   edk::abi::HasFlag(static_cast<edk::abi::CommandState>(c.state),
                                     edk::abi::CommandState::Hidden | edk::abi::CommandState::Error);
        m.name = c.name;
        m.english = c.english;
        m.explain = c.explain;
        m.args.reserve(c.args.size());
        for (const auto& a : c.args) {
            core::SdkArgMeta am;
            am.type = qualify_sdk_type(a.type, slot);
            am.state = a.state;
            am.name = a.name;
            am.explain = a.explain;
            m.args.push_back(std::move(am));
        }
        cmds.push_back(std::move(m));
    }

    std::vector<core::SdkTypeMeta> types;
    types.reserve(meta.types.size());
    for (const auto& t : meta.types) {
        core::SdkTypeMeta tm;
        tm.library_slot = slot;
        tm.type_id = (static_cast<u32>(slot + 1u) << 16u) | static_cast<u32>(t.index + 1);
        tm.state = t.state;
        tm.is_enum = edk::abi::HasFlag(static_cast<edk::abi::DataTypeState>(t.state), edk::abi::DataTypeState::Enum);
        tm.is_window_unit = edk::abi::HasFlag(static_cast<edk::abi::DataTypeState>(t.state),
                                              edk::abi::DataTypeState::WindowUnit);
        tm.hidden = edk::abi::HasFlag(static_cast<edk::abi::DataTypeState>(t.state),
                                      edk::abi::DataTypeState::Hidden | edk::abi::DataTypeState::Error);
        tm.name = t.name;
        tm.english = t.english;
        tm.explain = t.explain;

        for (const auto& p : t.properties) {
            if (edk::abi::HasFlag(static_cast<edk::abi::PropertyState>(p.state), edk::abi::PropertyState::Hidden) ||
                p.name.empty()) {
                continue;
            }
            core::SdkPropertyMeta pm;
            pm.owner_type = tm.type_id;
            pm.member_id = static_cast<u32>(p.index + 1);
            pm.value_type = edk::abi::UnitPropertyDataType(static_cast<edk::abi::PropertyKind>(p.kind));
            pm.prop_state = p.state;
            pm.prop_kind = p.kind;
            pm.is_element = false;
            pm.pick_options = p.pick_strings;
            pm.name = p.name;
            pm.english = p.english;
            pm.explain = p.explain;
            tm.properties.push_back(std::move(pm));
        }
        for (const auto& el : t.elements) {
            if (edk::abi::HasFlag(static_cast<edk::abi::ElementState>(el.state), edk::abi::ElementState::Hidden) ||
                el.name.empty()) {
                continue;
            }
            core::SdkPropertyMeta pm;
            pm.owner_type = tm.type_id;
            pm.member_id = static_cast<u32>(el.index + 1);
            pm.value_type = qualify_sdk_type(el.type, slot);
            pm.is_element = true;
            pm.element_state = el.state;
            if (el.default_value.has_value()) {
                if (el.default_value->kind == easy_libmeta::TypedDefault::Kind::Int) {
                    pm.default_value = static_cast<int32_t>(el.default_value->int_value);
                } else if (el.default_value->kind == easy_libmeta::TypedDefault::Kind::Bool) {
                    pm.default_value = el.default_value->bool_value ? 1 : 0;
                } else if (el.default_value->kind == easy_libmeta::TypedDefault::Kind::Text) {
                    pm.default_text = el.default_value->text_value;
                }
            }
            if (!el.array_dims.empty()) {
                for (size_t k = 0; k < el.array_dims.size(); ++k) {
                    if (k > 0) pm.array_spec += ",";
                    pm.array_spec += std::to_string(el.array_dims[k]);
                }
            }
            pm.name = el.name;
            pm.english = el.english;
            pm.explain = el.explain;
            tm.properties.push_back(std::move(pm));
        }

        tm.events.reserve(t.events.size());
        for (const auto& ev : t.events) {
            if (ev.name.empty() ||
                edk::abi::HasFlag(static_cast<edk::abi::EventState>(ev.state), edk::abi::EventState::Hidden)) {
                continue;
            }
            core::SdkEventMeta em;
            em.state = ev.state;
            em.return_type = qualify_sdk_type(ev.return_type, slot);
            em.name = ev.name;
            em.explain = ev.explain;
            em.args.reserve(ev.args.size());
            for (const auto& ea : ev.args) {
                core::SdkEventArgMeta am;
                am.type = qualify_sdk_type(ea.type, slot);
                am.by_ref = edk::abi::HasFlag(static_cast<edk::abi::EventArgState>(ea.state),
                                              edk::abi::EventArgState::ByRef);
                am.name = ea.name;
                am.explain = ea.explain;
                em.args.push_back(std::move(am));
            }
            if (edk::runtime::is_universal_unit(tm.state)) em.decode_universal_description();
            tm.events.push_back(std::move(em));
        }

        for (const int32_t cid : t.method_cmd_ids) {
            if (cid >= 0) tm.method_cmd_ids.push_back(static_cast<u32>(cid));
        }
        types.push_back(std::move(tm));
    }

    std::vector<core::SdkConstMeta> consts;
    consts.reserve(meta.constants.size());
    for (const auto& c : meta.constants) {
        core::SdkConstMeta cm;
        cm.library_slot = slot;
        cm.encoded_id = (static_cast<u32>(c.index + 1) << 16u) | static_cast<u32>(slot + 1u);
        cm.const_type = static_cast<int16_t>(c.kind);
        cm.num_value = c.num_value;
        cm.text_value = c.text_value;
        cm.name = c.name;
        cm.english = c.english;
        cm.explain = c.explain;
        consts.push_back(std::move(cm));
    }

    std::vector<core::SdkAttrSchemaMeta> attrs;
    attrs.reserve(meta.attr_schemas.size());
    for (const auto& a : meta.attr_schemas) {
        core::SdkAttrSchemaMeta sm;
        sm.library_slot = slot;
        sm.name = a.name;
        sm.alias = a.alias;
        sm.group = a.group;
        sm.doc = a.doc;
        sm.default_value = a.default_value;
        sm.enum_options = a.enum_options;
        sm.namespace_name = a.namespace_name;
        sm.target_mask = a.target_mask;
        sm.value_kind = a.value_kind;
        sm.origin = a.origin;
        sm.flags = a.flags;
        attrs.push_back(std::move(sm));
    }

    sdk.replace_library_metadata(slot, std::move(cmds), std::move(types), std::move(consts),
                                 std::move(info), std::move(attrs), meta.platform_table);
}

size_t load_libmeta_catalog_into_sdk(const Project& project,
                                     const easy_libmeta::LibraryMetaCatalog& catalog,
                                     core::SdkMetadataIndex& sdk,
                                     Report* report) {
    size_t loaded = 0;
    for (size_t i = 0; i < project.program.libraries.size(); ++i) {
        const auto slot = static_cast<u16>(i);
        if (sdk.has_live_lib_info(slot)) continue;
        const auto& desc = project.program.libraries[i];
        const easy_libmeta::LibraryMeta* meta = nullptr;
        if (!desc.guid.empty()) {
            meta = catalog.find_by_guid(desc.guid, desc.file);
        }
        if (!meta && !desc.file.empty()) {
            meta = catalog.find_by_stem(desc.file);
        }
        if (!meta) continue;
        populate_sdk_from_libmeta(slot, *meta, sdk);
        ++loaded;
        if (report) {
            auto* item = report->append(report->loaded);
            report->put(item, "environment", "libmeta");
            report->put(item, "slot", slot);
            report->put(item, "file", meta->file_stem + ".meta.json");
            report->put(item, "guid", meta->guid);
            report->put(item, "major", static_cast<uint64_t>(std::max(0, meta->version.major)));
            report->put(item, "minor", static_cast<uint64_t>(std::max(0, meta->version.minor)));
            report->put(item, "commands", meta->commands.size());
            report->put(item, "types", meta->types.size());
            report->put(item, "constants", meta->constants.size());
        }
    }
    return loaded;
}

size_t load_unresolved_extension_fne_metadata(const Project& project,
                                              const std::vector<fs::path>& search_dirs,
                                              app::EdkFneHost& host,
                                              core::SdkMetadataIndex& sdk,
                                              Report& report) {
    if (!host.core_loaded() || project.program.libraries.size() <= 1u || search_dirs.empty()) {
        return 0u;
    }
    size_t loaded = 0u;
    std::string err;
    for (size_t i = 1; i < project.program.libraries.size(); ++i) {
        const auto slot = static_cast<u16>(i);
        if (sdk.has_live_lib_info(slot)) continue;
        const auto& ref = project.program.libraries[i];
        const auto candidates = find_extension_library_candidates(ref.file, ref.guid, search_dirs);
        for (const auto& abs : candidates) {
            const std::string hash = sha256(abs);
            if (hash.empty()) continue;

            std::optional<size_t> pos;
            const auto& scanned = host.scanned_libraries();
            for (size_t idx = 0; idx < scanned.size(); ++idx) {
                const auto& entry = scanned[idx];
                if (entry.is_com || entry.loaded_slot == 0) continue;
                std::error_code entry_ec;
                const auto entry_abs = fs::canonical(easy_lang::utf8_to_fs_path(entry.path_utf8), entry_ec);
                if (!entry_ec && entry_abs == abs) {
                    pos = idx;
                    break;
                }
            }
            if (!pos.has_value()) {
                auto& scanned_mut = host.scanned_libraries_mut();
                pos = scanned_mut.size();
                app::FneLibrarySummary entry{};
                entry.file_name = utf8(abs.filename());
                entry.path_utf8 = utf8(abs);
                entry.loaded_slot = 0xFFFFu;
                scanned_mut.push_back(std::move(entry));
            }
            err.clear();
            if (!host.load_authorized_library_slot(*pos, slot, hash, err)) continue;
            const auto& meta = host.scanned_libraries()[*pos];
            if (!ref.guid.empty() && !meta.guid.empty() &&
                !extension_guid_matches(ref.file, ref.guid, meta.file_name, meta.guid)) {
                host.unload_library_slot(slot);
                continue;
            }
            if (meta.sha256.empty() || !host.populate_library_metadata(slot, sdk, project.Charset())) {
                host.unload_library_slot(slot);
                continue;
            }
            auto* item = report.append(report.loaded);
            report.put(item, "environment", "target");
            report.put(item, "slot", slot);
            report.put(item, "file", meta.file_name);
            report.put(item, "guid", meta.guid);
            report.put(item, "major", static_cast<uint64_t>(std::max(0, meta.major_ver)));
            report.put(item, "minor", static_cast<uint64_t>(std::max(0, meta.minor_ver)));
            report.put(item, "commands", static_cast<uint64_t>(std::max(0, meta.cmd_count)));
            report.put(item, "types", static_cast<uint64_t>(std::max(0, meta.type_count)));
            report.put(item, "constants", static_cast<uint64_t>(std::max(0, meta.const_count)));
            report.put(item, "sha256", meta.sha256);
            ++loaded;
            break;
        }
    }
    return loaded;
}

Result load_ert_target_metadata(const Project& project,
                                const fs::path& target_dir,
                                core::SdkMetadataIndex& sdk,
                                Report& report,
                                const fs::path& extra_search_dir) {
    std::error_code ec;
    const auto home = fs::canonical(target_dir, ec);
    if (ec || !fs::is_directory(home, ec)) {
        return std::unexpected("找不到指定的目标支持库目录：" + utf8(target_dir));
    }

    // 1. Offline EDK v2 *.meta.json catalog (zero native code execution).
    easy_libmeta::LibraryMetaCatalog catalog;
    (void)catalog.scan_directory(home, /*recursive=*/true);
    if (!extra_search_dir.empty()) {
        std::error_code eec;
        if (fs::is_directory(extra_search_dir, eec) && !eec) {
            (void)catalog.scan_directory(extra_search_dir, /*recursive=*/false);
        }
    }
    (void)load_libmeta_catalog_into_sdk(project, catalog, sdk, &report);

    // 2. Fall back to trusted FNE host for any unresolved slots if ert.fne is present.
    bool has_unresolved = false;
    for (size_t i = 0; i < project.program.libraries.size(); ++i) {
        if (!sdk.has_live_lib_info(static_cast<u16>(i))) {
            has_unresolved = true;
            break;
        }
    }
    if (!has_unresolved) return {};

    const auto ert_found = edk::pkg::find_fne_in_root(home, "ert.fne", "win32");
    const auto ert_path = ert_found.empty() ? fs::path{} : fs::canonical(ert_found, ec);
    if (ert_found.empty() || ec || !path_is_within(home, ert_path) || !ids::equal("ert.fne", utf8(ert_path.filename()))) {
        return {};
    }

    app::EdkFneHost host;
    std::string err;
    if (!host.load_core_library(utf8(ert_path), err)) {
        report.problem("warning", "未能通过 FNE 宿主加载目标库元数据（将使用已有离线元数据与回退命名）：" + err);
        return {};
    }
    if (!project.program.libraries.empty() && !sdk.has_live_lib_info(0u)) {
        const auto& core_meta = host.core();
        if (!core_meta.sha256.empty() && host.populate_library_metadata(0u, sdk, project.Charset())) {
            auto* item = report.append(report.loaded);
            report.put(item, "environment", "target");
            report.put(item, "slot", 0u);
            report.put(item, "file", core_meta.file_name);
            report.put(item, "guid", core_meta.guid);
            report.put(item, "major", static_cast<uint64_t>(std::max(0, core_meta.major_ver)));
            report.put(item, "minor", static_cast<uint64_t>(std::max(0, core_meta.minor_ver)));
            report.put(item, "commands", static_cast<uint64_t>(std::max(0, core_meta.cmd_count)));
            report.put(item, "types", static_cast<uint64_t>(std::max(0, core_meta.type_count)));
            report.put(item, "constants", static_cast<uint64_t>(std::max(0, core_meta.const_count)));
            report.put(item, "sha256", core_meta.sha256);
        }
    }

    bool need_ext = false;
    for (size_t i = 1; i < project.program.libraries.size(); ++i) {
        if (!sdk.has_live_lib_info(static_cast<u16>(i))) {
            need_ext = true;
            break;
        }
    }
    if (!need_ext) return {};

    host.scan_library_directory(utf8(home));
    std::vector<fs::path> search_dirs{home};
    if (!extra_search_dir.empty()) search_dirs.push_back(extra_search_dir);
    (void)load_unresolved_extension_fne_metadata(project, search_dirs, host, sdk, report);
    return {};
}

} // namespace migrate
