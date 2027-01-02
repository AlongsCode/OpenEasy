#include "ide_ez_project_io_internal.hpp"

#include "../ec_core/ec_formatter.h"
#include "ide_lib_usage.hpp"
#include "ide_text_utils.hpp"

#include <easy_lang/ui_dsl.hpp>
#include <edk/abi.hpp>
#include <edk/ids.hpp>
#include <edk/runtime_identity.hpp>
#include <eobjparse/universal_controls.hpp>

#include <algorithm>
#include <memory>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace easycore_ide::core {

namespace {
namespace fs = std::filesystem;
} // namespace

using namespace ez_io_detail;

bool save_project_as_ez_dir(
    const IdeProjectDoc& doc,
    const SdkMetadataIndex& sdk,
    const fs::path& target_dir_or_eproj,
    const EzSaveOptions& opts,
    std::string& out_err,
    fs::path* out_manifest_path) {
    out_err.clear();
    if (out_manifest_path) out_manifest_path->clear();
    if (target_dir_or_eproj.empty()) {
        out_err = "目标工程路径为空";
        return false;
    }

    const auto& raw = doc.raw;
    std::error_code ec;
    fs::path root_dir;
    fs::path manifest_path;
    if (easy_lang::is_eproj_path(target_dir_or_eproj) && !fs::is_directory(target_dir_or_eproj, ec)) {
        manifest_path = target_dir_or_eproj;
        root_dir = manifest_path.has_parent_path() ? manifest_path.parent_path() : fs::path(".");
    } else {
        const fs::path existing = resolve_ez_manifest_path(target_dir_or_eproj);
        if (!existing.empty()) {
            manifest_path = existing;
            root_dir = manifest_path.has_parent_path() ? manifest_path.parent_path() : fs::path(".");
        } else {
            root_dir = target_dir_or_eproj;
        }
    }

    // 1. Build *.eproj manifest with real dependencies ONLY (`compute_used_library_slots`)
    easy_lang::EzManifest manifest;
    manifest.standard = "easy";
    if (!raw.userInfo.programName.empty()) {
        manifest.name = raw.userInfo.programName;
    } else if (!manifest_path.empty()) {
        manifest.name = fs_path_to_utf8(manifest_path.stem());
    } else {
        fs::path name_dir = root_dir;
        if (!name_dir.empty() && name_dir.filename().empty()) {
            name_dir = name_dir.parent_path();
        }
        manifest.name = fs_path_to_utf8(name_dir.filename());
    }
    if (manifest.name.empty()) manifest.name = "EasyApp";

    if (manifest_path.empty()) {
        manifest_path = root_dir / utf8_to_fs_path(easy_lang::default_eproj_filename(manifest.name));
    }

    // Preserve existing sourceDir/formsDir/assetsDir when re-saving an existing *.eproj
    const bool is_mobile_project = eobjparse::sections::IsMobileNativeTarget(raw.systemInfo.target);
    easy_lang::EzManifest existing_manifest;
    bool has_existing_manifest = false;
    std::string existing_mobile_eproj_raw;
    ec.clear();
    if (fs::is_regular_file(manifest_path, ec) && !ec) {
        has_existing_manifest = easy_lang::load_ez_manifest_file(manifest_path, existing_manifest);
        if (is_mobile_project) {
            (void)read_text_file_utf8_ez(manifest_path, existing_mobile_eproj_raw);
        }
    } else if (is_mobile_project && !doc.path_utf8.empty()) {
        const fs::path orig_manifest = resolve_ez_manifest_path(utf8_to_fs_path(doc.path_utf8));
        if (!orig_manifest.empty()) {
            (void)read_text_file_utf8_ez(orig_manifest, existing_mobile_eproj_raw);
        }
    }
    const bool inherit_dirs = has_existing_manifest &&
        (opts.source_dir.empty() || opts.source_dir == existing_manifest.source_dir);
    manifest.source_dir = !opts.source_dir.empty()
        ? opts.source_dir
        : (inherit_dirs ? existing_manifest.source_dir : std::string{});
    manifest.forms_dir = !opts.forms_dir.empty()
        ? opts.forms_dir
        : (inherit_dirs ? existing_manifest.forms_dir : std::string{});
    manifest.assets_dir = !opts.assets_dir.empty()
        ? opts.assets_dir
        : (inherit_dirs ? existing_manifest.assets_dir : std::string{});

    if (!manifest.source_dir.empty() && !easy_lang::is_safe_project_rel_path(manifest.source_dir)) {
        out_err = "不安全的 sourceDir 路径：" + manifest.source_dir;
        return false;
    }
    if (!manifest.forms_dir.empty() && !easy_lang::is_safe_project_rel_path(manifest.forms_dir)) {
        out_err = "不安全的 formsDir 路径：" + manifest.forms_dir;
        return false;
    }
    if (!manifest.assets_dir.empty() && !easy_lang::is_safe_project_rel_path(manifest.assets_dir)) {
        out_err = "不安全的 assetsDir 路径：" + manifest.assets_dir;
        return false;
    }

    auto dir_to_prefix = [](std::string rel) -> std::string {
        while (!rel.empty() && rel.back() == '/') rel.pop_back();
        if (!rel.empty()) rel.push_back('/');
        return rel;
    };
    const std::string src_dir_rel = manifest.effective_source_dir();
    const std::string forms_dir_rel = manifest.effective_forms_dir();
    const std::string assets_dir_rel = manifest.effective_assets_dir();
    const std::string src_prefix = dir_to_prefix(src_dir_rel);
    const std::string forms_prefix = dir_to_prefix(forms_dir_rel);
    const std::string assets_prefix = dir_to_prefix(assets_dir_rel);

    ec.clear();
    fs::create_directories(root_dir / utf8_to_fs_path(src_dir_rel), ec);
    if (ec) {
        out_err = "无法创建 Easy 源码目录：" + fs_path_to_utf8(root_dir / utf8_to_fs_path(src_dir_rel)) +
                  " (" + ec.message() + ")";
        return false;
    }

    std::unordered_set<std::string> used_paths;
    manifest.version.major = raw.userInfo.major;
    manifest.version.minor = raw.userInfo.minor;
    manifest.version.build = raw.userInfo.build;
    manifest.version.revision = raw.userInfo.revision;
    if (manifest.version.major == 0 && manifest.version.minor == 0 &&
        manifest.version.build == 0 && manifest.version.revision == 0) {
        manifest.version.major = 1;
    }
    manifest.target = raw.systemInfo.target;

    if (!raw.resource.forms.empty()) {
        manifest.entry.window = raw.resource.forms.front().name;
    }
    if (raw.program.mainMethod != 0u) {
        if (const auto* main_h = raw.program.FindHandler(raw.program.mainMethod)) {
            manifest.entry.subprogram = main_h->name;
        }
    }

    // Real project dependencies ONLY — strictly excludes unused IDE-checked libraries!
    // Mobile native projects (`AndroidApp` / `HarmonyApp` / `MobileApp`) compile via `openeasy-mobilec`
    // rather than desktop bytecode slots, so preserve all non-desktop library references instead of pruning.
    if (is_mobile_project) {
        auto is_desktop_lib = [](const std::string& stem, std::string_view guid) -> bool {
            if (stem.empty() || stem == "ert" || stem == "krnln" ||
                stem == "win32" || stem == "algui") {
                return true;
            }
            if (!guid.empty() &&
                (edk::runtime::same_id(guid, edk::abi::kErtLibraryGuid) ||
                 edk::runtime::same_id(guid, edk::abi::kCoreLibraryGuid) ||
                 edk::runtime::same_id(guid, edk::abi::kWin32LibraryGuid) ||
                 edk::runtime::same_id(guid, edk::abi::kAlGuiLibraryGuid))) {
                return true;
            }
            return false;
        };
        std::unordered_set<std::string> seen_mobile_stems;
        for (const auto& lib : raw.program.libraries) {
            const std::string stem = normalize_lib_stem(lib.file);
            if (is_desktop_lib(stem, lib.guid)) continue;
            if (!seen_mobile_stems.insert(stem).second) continue;
            easy_lang::EzLibraryRef ref;
            ref.stem = stem;
            ref.guid = lib.guid;
            if (lib.major > 0u || lib.minor > 0u) {
                ref.min_version = std::to_string(lib.major) + "." + std::to_string(lib.minor);
            }
            manifest.libraries.push_back(std::move(ref));
        }
        if (manifest.libraries.empty() && has_existing_manifest) {
            for (const auto& lib : existing_manifest.libraries) {
                const std::string stem = normalize_lib_stem(lib.stem);
                if (is_desktop_lib(stem, lib.guid)) continue;
                if (!seen_mobile_stems.insert(stem).second) continue;
                easy_lang::EzLibraryRef ref = lib;
                ref.stem = stem;
                manifest.libraries.push_back(std::move(ref));
            }
        }
        if (manifest.libraries.empty()) {
            manifest.libraries.push_back(easy_lang::EzLibraryRef{"mobile_core", "", "1.0", false});
            manifest.libraries.push_back(easy_lang::EzLibraryRef{"mobile_ui", "", "1.0", false});
            manifest.libraries.push_back(easy_lang::EzLibraryRef{"mobile_stdlib", "", "1.0", false});
            manifest.libraries.push_back(easy_lang::EzLibraryRef{"miniert", "", "0.1", false});
        }
    } else {
        const std::set<uint32_t> used_slots = compute_used_library_slots(raw, sdk);
        if (raw.program.libraries.empty()) {
            easy_lang::EzLibraryRef core_ref;
            core_ref.stem = "ert";
            core_ref.guid = edk::abi::kErtLibraryGuid;
            core_ref.min_version = "1.0";
            manifest.libraries.push_back(std::move(core_ref));
        } else {
            for (size_t slot = 0; slot < raw.program.libraries.size(); ++slot) {
                if (slot != 0u && used_slots.count(static_cast<uint32_t>(slot)) == 0u) {
                    continue;
                }
                const auto& lib = raw.program.libraries[slot];
                easy_lang::EzLibraryRef ref;
                ref.stem = normalize_lib_stem(lib.file);
                if (ref.stem.empty() && slot == 0u) ref.stem = "ert";
                ref.guid = lib.guid;
                if (lib.major > 0u || lib.minor > 0u) {
                    ref.min_version = std::to_string(lib.major) + "." + std::to_string(lib.minor);
                }
                manifest.libraries.push_back(std::move(ref));
            }
        }
    }

    // Conditions
    if (raw.compileConditions.present && !raw.compileConditions.labels.empty()) {
        if (const auto* act = raw.compileConditions.ActiveLabel()) {
            manifest.conditions.active = *act;
        }
        const size_t n = raw.compileConditions.labels.size();
        for (size_t i = 0; i < n; ++i) {
            easy_lang::EzConditionProfile prof;
            prof.label = raw.compileConditions.labels[i];
            if (i < raw.compileConditions.macros.size()) {
                prof.macros = split_macro_list(raw.compileConditions.macros[i]);
            }
            manifest.conditions.profiles.push_back(std::move(prof));
        }
    }

    // Modules
    for (const auto& mod : raw.moduleRecords.modules) {
        easy_lang::EzModuleRef mref;
        mref.path = !mod.path.empty() ? mod.path : mod.name;
        if (!mod.name.empty() && mod.name != mref.path) mref.alias = mod.name;
        mref.re_export = (!mod.legacy && ((mod.flags & 1u) != 0u || mod.hidden));
        manifest.modules.push_back(std::move(mref));
    }

    // Metadata & program icon
    manifest.metadata.author = raw.userInfo.author;
    manifest.metadata.email = raw.userInfo.email;
    manifest.metadata.homepage = raw.userInfo.homepage;
    manifest.metadata.copyright = raw.userInfo.copyright;
    manifest.metadata.description = raw.userInfo.programDescription;
    manifest.metadata.debug_args = raw.program.debugCommand;
    if (!raw.program.programIcon.empty()) {
        const std::string icon_rel = alloc_unique_rel_path(used_paths, assets_prefix, "app", ".ico");
        if (!write_bytes_atomic_ez(root_dir / utf8_to_fs_path(icon_rel),
                                   raw.program.programIcon.data(),
                                   raw.program.programIcon.size(),
                                   out_err)) {
            return false;
        }
        manifest.metadata.icon = "@file:" + icon_rel;
    }

    // 2. Export Forms (`<sourceDir>/<win>.ui.ez` or `.ui.json`, plus `<formsDir>/<win>.<unit>.bin` for Win32 blobs)
    std::unordered_set<uint32_t> ui_resource_const_ids;
    std::unordered_map<uint32_t, std::string> form_stem_by_id;

    for (size_t fi = 0; fi < raw.resource.forms.size(); ++fi) {
        const auto& form = raw.resource.forms[fi];
        const std::string base_stem = sanitize_filename_stem(form.name, "窗口" + std::to_string(fi + 1));
        const bool is_mobile_form = is_mobile_project;
        const std::string ui_ext = (is_mobile_form || opts.emit_ui_dsl) ? ".ui.ez" : ".ui.json";
        const std::string ui_rel = alloc_unique_rel_path(used_paths, src_prefix, base_stem, ui_ext);
        // Recover final deduplicated stem so paired `<stem>.win.ez` matches `<stem>.ui.ez`
        std::string paired_stem = ui_rel.substr(src_prefix.size());
        paired_stem.resize(paired_stem.size() - ui_ext.size());
        if (form.id != 0u) form_stem_by_id[form.id] = paired_stem;

        std::string paired_asm_name;
        if (const size_t aidx = assembly_index_for_form(raw, form); aidx < raw.program.assemblies.size()) {
            paired_asm_name = raw.program.assemblies[aidx].name;
        }

        if (is_mobile_form) {
            std::string mobile_ui;
            if (auto mit = doc.mobile_page_uis.find(form.name); mit != doc.mobile_page_uis.end() && !mit->second.empty()) {
                mobile_ui = mit->second;
            } else {
                mobile_ui = default_mobile_page_ui_ez(
                    raw.systemInfo.target, raw.userInfo.programName, form.name, fi == 0u);
            }
            if (!write_text_atomic_ez(root_dir / utf8_to_fs_path(ui_rel), mobile_ui, out_err)) {
                return false;
            }
            continue;
        }

        const auto algui_desc = eobjparse::universal::describe(form);
        const bool is_algui_form =
            (algui_desc.id != 0u) ||
            (raw.systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp);

        std::string ui_json_str;
        if (is_algui_form) {
            if (algui_desc.layoutId != 0u) ui_resource_const_ids.insert(algui_desc.layoutId);
            if (algui_desc.styleId != 0u) ui_resource_const_ids.insert(algui_desc.styleId);

            const auto* layout_c = eobjparse::universal::layout(raw.resource, form);
            const auto* style_c = eobjparse::universal::style(raw.resource, form);

            std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)> mdoc(
                yyjson_mut_doc_new(nullptr), yyjson_mut_doc_free);
            yyjson_mut_val* root = yyjson_mut_obj(mdoc.get());
            yyjson_mut_doc_set_root(mdoc.get(), root);

            int64_t ver = 1;
            yyjson_mut_val* win_val = nullptr;
            if (layout_c && !layout_c->decodedValue.text.empty()) {
                const std::string& ltxt = layout_c->decodedValue.text;
                std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> ldoc(
                    yyjson_read(ltxt.data(), ltxt.size(), kJsoncFlags), yyjson_doc_free);
                if (ldoc) {
                    yyjson_val* lr = yyjson_doc_get_root(ldoc.get());
                    if (yyjson_val* lv = yyjson_obj_get(lr, "version"); yyjson_is_int(lv)) {
                        ver = yyjson_get_sint(lv);
                    }
                    if (yyjson_val* lw = yyjson_obj_get(lr, "window"); yyjson_is_obj(lw)) {
                        win_val = yyjson_val_mut_copy(mdoc.get(), lw);
                    }
                }
            }
            if (!win_val) {
                win_val = yyjson_mut_obj(mdoc.get());
                yyjson_mut_obj_add_strcpy(mdoc.get(), win_val, "title", form.name.c_str());
                yyjson_mut_obj_add_sint(mdoc.get(), win_val, "width", form.units.empty() ? 400 : form.units.front().width);
                yyjson_mut_obj_add_sint(mdoc.get(), win_val, "height", form.units.empty() ? 280 : form.units.front().height);
                yyjson_mut_obj_add_val(mdoc.get(), win_val, "children", yyjson_mut_arr(mdoc.get()));
            }

            yyjson_mut_obj_add_sint(mdoc.get(), root, "version", ver);
            yyjson_mut_obj_add_str(mdoc.get(), root, "backend", "algui");
            yyjson_mut_obj_add_str(mdoc.get(), root, "kind",
                                   eobjparse::universal::is_page(form) ? "algui_page" : "algui_window");
            yyjson_mut_obj_add_strcpy(mdoc.get(), root, "name", form.name.c_str());
            if (!paired_asm_name.empty()) {
                yyjson_mut_obj_add_strcpy(mdoc.get(), root, "assembly", paired_asm_name.c_str());
            }
            if (style_c && !style_c->decodedValue.text.empty()) {
                yyjson_mut_obj_add_strcpy(mdoc.get(), root, "styleCss", style_c->decodedValue.text.c_str());
            }
            yyjson_mut_obj_add_val(mdoc.get(), root, "window", win_val);
            ui_json_str = serialize_yyjson_mut(mdoc.get(), true);
        } else {
            // Win32 form export
            std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)> mdoc(
                yyjson_mut_doc_new(nullptr), yyjson_mut_doc_free);
            yyjson_mut_val* root = yyjson_mut_obj(mdoc.get());
            yyjson_mut_doc_set_root(mdoc.get(), root);

            yyjson_mut_obj_add_sint(mdoc.get(), root, "version", 1);
            yyjson_mut_obj_add_str(mdoc.get(), root, "backend", "win32");
            yyjson_mut_obj_add_str(mdoc.get(), root, "kind", "win32_form");
            yyjson_mut_obj_add_strcpy(mdoc.get(), root, "name", form.name.c_str());
            if (!paired_asm_name.empty()) {
                yyjson_mut_obj_add_strcpy(mdoc.get(), root, "assembly", paired_asm_name.c_str());
            }

            std::unordered_map<uint32_t, std::vector<size_t>> children_by_parent;
            std::vector<std::string> used_ext_libs;
            // 从各父组件 childIds 里的 0 分页分隔符还原子组件所属子夹，
            // 保存为 JSON 时带上 tabPage，保证「子夹: N」不丢失。
            std::unordered_map<uint32_t, int32_t> tab_page_of_unit;
            for (const auto& pu : form.units) {
                if (pu.childIds.empty()) continue;
                if (std::find(pu.childIds.begin(), pu.childIds.end(), 0u) == pu.childIds.end()) continue;
                int32_t page = 0;
                for (uint32_t cid : pu.childIds) {
                    if (cid == 0u) {
                        ++page;
                        continue;
                    }
                    tab_page_of_unit[cid] = page;
                }
            }
            yyjson_mut_val* win_obj = nullptr;
            if (!form.units.empty()) {
                const uint32_t root_id = form.units.front().id;
                std::unordered_set<uint32_t> known_ids;
                for (const auto& u : form.units) known_ids.insert(u.id);
                for (size_t ui = 1; ui < form.units.size(); ++ui) {
                    uint32_t pid = form.units[ui].parent;
                    if (pid == 0u || !known_ids.count(pid)) pid = root_id;
                    children_by_parent[pid].push_back(ui);
                }
                win_obj = build_win32_unit_json(
                    mdoc.get(), form, 0, children_by_parent, sdk, root_dir, forms_prefix, paired_stem, used_paths, used_ext_libs, tab_page_of_unit, true, out_err);
                if (!win_obj) return false;
            } else {
                win_obj = yyjson_mut_obj(mdoc.get());
            }
            if (!used_ext_libs.empty()) {
                yyjson_mut_val* using_arr = yyjson_mut_arr(mdoc.get());
                for (const std::string& lib_stem : used_ext_libs) {
                    yyjson_mut_arr_add_strcpy(mdoc.get(), using_arr, lib_stem.c_str());
                }
                yyjson_mut_obj_add_val(mdoc.get(), root, "using", using_arr);
            }
            yyjson_mut_obj_add_val(mdoc.get(), root, "window", win_obj);
            if (!form.menus.empty()) {
                yyjson_mut_obj_add_val(mdoc.get(), root, "menus", build_win32_menus_json(mdoc.get(), form.menus));
            }
            ui_json_str = serialize_yyjson_mut(mdoc.get(), true);
        }

        if (opts.emit_ui_dsl) {
            easy_lang::UiConvertOptions uopts;
            uopts.pretty = true;
            uopts.default_backend = is_algui_form ? "algui" : "win32";
            const auto conv = easy_lang::json_to_eui(ui_json_str, uopts);
            if (!conv.ok) {
                out_err = "转换窗口「" + form.name + "」为 .ui.ez 失败: " + conv.error;
                return false;
            }
            if (!write_text_atomic_ez(root_dir / utf8_to_fs_path(ui_rel), conv.output, out_err)) {
                return false;
            }
        } else {
            if (!write_text_atomic_ez(root_dir / utf8_to_fs_path(ui_rel), ui_json_str, out_err)) {
                return false;
            }
        }
    }

    // 3. Export Assemblies (`<sourceDir>/*.ez`, `*.cls.ez`, `*.win.ez`)
    const auto visible = compute_program_tree_assembly_visibility(raw);
    for (size_t i = 0; i < raw.program.assemblies.size(); ++i) {
        if (i < visible.size() && visible[i] == 0u) continue;
        const auto& a = raw.program.assemblies[i];

        std::string suffix = ".ez";
        std::string stem;
        if (a.IsWindow() || (a.owner != 0u && form_stem_by_id.count(a.owner) > 0u)) {
            suffix = ".win.ez";
            if (auto it = form_stem_by_id.find(a.owner); it != form_stem_by_id.end()) {
                stem = it->second;
            }
        } else if (a.IsClass()) {
            suffix = ".cls.ez";
        }
        if (stem.empty()) {
            stem = sanitize_filename_stem(a.name, "asm_" + std::to_string(i + 1));
        }

        const std::string rel = alloc_unique_rel_path(used_paths, src_prefix, stem, suffix);
        const fs::path dst_file = root_dir / utf8_to_fs_path(rel);
        std::string body = ensure_version_header(ec::core::format_assembly_source(raw, i, &sdk));
        if (is_mobile_project) {
            std::string mobile_preamble;
            std::string existing_src;
            if (read_text_file_utf8_ez(dst_file, existing_src)) {
                mobile_preamble = extract_mobile_preamble(existing_src);
            }
            if (mobile_preamble.empty() && !doc.path_utf8.empty()) {
                const fs::path orig_root = resolve_ez_project_root(utf8_to_fs_path(doc.path_utf8));
                if (!orig_root.empty() && read_text_file_utf8_ez(orig_root / utf8_to_fs_path(rel), existing_src)) {
                    mobile_preamble = extract_mobile_preamble(existing_src);
                }
            }
            if (mobile_preamble.empty() && !doc.path_utf8.empty()) {
                mobile_preamble = lookup_mobile_preamble(doc.path_utf8, a.id);
            }
            if (!mobile_preamble.empty()) {
                body = inject_mobile_preamble(std::move(body), mobile_preamble);
                store_mobile_preamble(fs_path_to_utf8(manifest_path), a.id, std::move(mobile_preamble));
            }
        }
        if (!write_text_atomic_ez(dst_file, body, out_err)) {
            return false;
        }
    }

    // 4. Export Globals (`<sourceDir>/globals.global.ez`) — 排除隐藏的易模块全局变量桩
    if (std::any_of(raw.program.globals.begin(), raw.program.globals.end(),
                    [](const auto& g) { return (g.flags & 0x0200u) == 0u; })) {
        const std::string rel = alloc_unique_rel_path(used_paths, src_prefix, "globals", ".global.ez");
        const std::string body = ensure_version_header(ec::core::format_globals_source(raw, &sdk));
        if (!write_text_atomic_ez(root_dir / utf8_to_fs_path(rel), body, out_err)) {
            return false;
        }
    }

    // 5. Export DataTypes (`<sourceDir>/types.type.ez`) — 排除隐藏的易模块数据类型桩
    if (std::any_of(raw.program.dataTypes.begin(), raw.program.dataTypes.end(),
                    [](const auto& dt) { return (dt.flags & 0x02u) == 0u; })) {
        const std::string rel = alloc_unique_rel_path(used_paths, src_prefix, "types", ".type.ez");
        const std::string body = ensure_version_header(ec::core::format_datatypes_source(raw, &sdk));
        if (!write_text_atomic_ez(root_dir / utf8_to_fs_path(rel), body, out_err)) {
            return false;
        }
    }

    // 6. Export External / DLL Commands (`<sourceDir>/extern.extern.ez`) — 排除隐藏的易模块 DLL 桩
    if (std::any_of(raw.program.dllCommands.begin(), raw.program.dllCommands.end(),
                    [](const auto& d) { return (d.flags & 0x04u) == 0u; })) {
        const std::string rel = alloc_unique_rel_path(used_paths, src_prefix, "extern", ".extern.ez");
        const std::string body = ensure_version_header(ec::core::format_dll_commands_source(raw, &sdk));
        if (!write_text_atomic_ez(root_dir / utf8_to_fs_path(rel), body, out_err)) {
            return false;
        }
    }

    // 7. Export Constants & Binary Assets (`<sourceDir>/consts.const.ez` + `<assetsDir>/*`)
    {
        std::string const_buf;
        for (size_t ci = 0; ci < raw.resource.constants.size(); ++ci) {
            const auto& c = raw.resource.constants[ci];
            if (c.hidden) continue;
            if (ui_resource_const_ids.count(c.id) > 0u) continue;
            const std::string cname = ec::core::clean_field(c.name);
            if (cname.empty()) continue;
            const std::string pub = eobjparse::sections::IsConstantPublic(c.type) ? "公开" : "";
            const std::string rem = ec::core::clean_field(c.remark);

            auto append_decl = [&](std::string_view directive, const std::string& val_expr) {
                const_buf += std::string(directive) + " " + cname + ", " + val_expr;
                if (!pub.empty() || !rem.empty()) {
                    const_buf += ", " + pub;
                    if (!rem.empty()) const_buf += ", " + rem;
                }
                const_buf.push_back('\n');
            };

            if (c.kind == edk::ids::ResourceKind::Picture || c.kind == edk::ids::ResourceKind::Sound) {
                const auto& bin = !c.decodedValue.binary.empty() ? c.decodedValue.binary : c.rawValue;
                const std::string ext = guess_binary_asset_ext(c.kind, bin);
                const std::string ast_stem = sanitize_filename_stem(
                    cname, (c.kind == edk::ids::ResourceKind::Picture ? "pic_" : "snd_") + std::to_string(ci + 1));
                const std::string rel = alloc_unique_rel_path(used_paths, assets_prefix, ast_stem, ext);
                if (!write_bytes_atomic_ez(root_dir / utf8_to_fs_path(rel), bin.data(), bin.size(), out_err)) {
                    return false;
                }
                append_decl(c.kind == edk::ids::ResourceKind::Picture ? ".图片" : ".声音",
                            "\"@file:" + rel + "\"");
                continue;
            }

            if (c.kind == edk::ids::ResourceKind::Constant) {
                using CVK = eobjparse::sections::ConstantValue::Kind;
                if (c.decodedValue.kind == CVK::Text && text_constant_needs_asset_file(c.decodedValue.text)) {
                    const std::string ast_stem = sanitize_filename_stem(cname, "const_" + std::to_string(ci + 1));
                    const std::string rel = alloc_unique_rel_path(used_paths, assets_prefix, ast_stem, ".txt");
                    if (!write_text_atomic_ez(root_dir / utf8_to_fs_path(rel), c.decodedValue.text, out_err)) {
                        return false;
                    }
                    append_decl(".常量", "\"@file:" + rel + "\"");
                } else {
                    std::string val_expr;
                    switch (c.decodedValue.kind) {
                        case CVK::Empty:    val_expr = ""; break;
                        case CVK::Number:   val_expr = ec::core::format_double_val(c.decodedValue.number); break;
                        case CVK::Boolean:  val_expr = (c.decodedValue.booleanRaw != 0) ? "真" : "假"; break;
                        case CVK::DateTime: val_expr = ec::core::format_ole_date_val(c.decodedValue.dateTime); break;
                        case CVK::Text:     val_expr = "\"" + c.decodedValue.text + "\""; break;
                        case CVK::UInt64:   val_expr = std::to_string(c.decodedValue.uint64Value); break;
                        default:            val_expr = ec::core::format_constant_display(c); break;
                    }
                    append_decl(".常量", val_expr);
                }
            }
        }
        if (!const_buf.empty()) {
            const std::string rel = alloc_unique_rel_path(used_paths, src_prefix, "consts", ".const.ez");
            if (!write_text_atomic_ez(root_dir / utf8_to_fs_path(rel),
                                      ensure_version_header(std::move(const_buf)), out_err)) {
                return false;
            }
        }
    }

    // 8. Clean up orphaned managed source files in exclusive sourceDir (e.g. after renaming/deleting an assembly
    //    or consolidating split *.global.ez / *.type.ez / *.extern.ez files) so they are never reloaded as duplicates.
    {
        const fs::path src_dir_abs = root_dir / utf8_to_fs_path(src_dir_rel);
        std::string norm_src_dir = src_dir_rel;
        std::replace(norm_src_dir.begin(), norm_src_dir.end(), '\\', '/');
        while (!norm_src_dir.empty() && norm_src_dir.back() == '/') norm_src_dir.pop_back();

        bool shared_with_sibling_eproj = false;
        std::error_code sec;
        for (const auto& entry : fs::directory_iterator(root_dir, sec)) {
            if (sec) break;
            if (!entry.is_regular_file(sec)) continue;
            if (!easy_lang::is_eproj_path(entry.path())) continue;
            std::error_code eq_ec;
            if (fs::equivalent(entry.path(), manifest_path, eq_ec) && !eq_ec) continue;
            easy_lang::EzManifest other_mf;
            if (easy_lang::load_ez_manifest_file(entry.path(), other_mf)) {
                std::string other_src = other_mf.effective_source_dir();
                std::replace(other_src.begin(), other_src.end(), '\\', '/');
                while (!other_src.empty() && other_src.back() == '/') other_src.pop_back();
                if (to_lower_ascii(other_src) == to_lower_ascii(norm_src_dir)) {
                    shared_with_sibling_eproj = true;
                    break;
                }
            }
        }

        if (!shared_with_sibling_eproj && fs::is_directory(src_dir_abs, sec) && !sec) {
            auto is_managed_source_file = [](const fs::path& p) -> bool {
                const std::string low = to_lower_ascii(fs_path_to_utf8(p.filename()));
                return low.ends_with(".ez") || low.ends_with(".ui.json");
            };
            std::vector<fs::path> stale_files;
            for (fs::recursive_directory_iterator it(src_dir_abs, sec), end; it != end && !sec; it.increment(sec)) {
                const fs::path cur = it->path();
                const std::string fname_low = to_lower_ascii(fs_path_to_utf8(cur.filename()));
                if (it->is_directory(sec)) {
                    if (fname_low == ".easy" || fname_low == ".git" || fname_low == ".openeasy_backup") {
                        it.disable_recursion_pending();
                    }
                    continue;
                }
                if (!it->is_regular_file(sec) || !is_managed_source_file(cur)) continue;
                std::error_code rel_ec;
                const fs::path rel_p = fs::relative(cur, root_dir, rel_ec);
                if (rel_ec) continue;
                std::string rel_str = fs_path_to_utf8(rel_p);
                std::replace(rel_str.begin(), rel_str.end(), '\\', '/');
                if (used_paths.count(to_lower_ascii(rel_str)) == 0u) {
                    stale_files.push_back(cur);
                }
            }
            for (const auto& stale : stale_files) {
                std::error_code rm_ec;
                fs::remove(stale, rm_ec);
            }
        }
    }

    // 9. Save `*.eproj` manifest (preserving mobile extra fields such as `packageName`, `entry`, `externalBindings`, `"target": "MobileApp"`)
    bool wrote_mobile_manifest = false;
    if (is_mobile_project && !existing_mobile_eproj_raw.empty()) {
        const std::string fresh_json = easy_lang::write_ez_manifest(manifest, true);
        std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> fresh_doc(
            yyjson_read(fresh_json.data(), fresh_json.size(), kJsoncFlags), yyjson_doc_free);
        std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> old_doc(
            yyjson_read(existing_mobile_eproj_raw.data(), existing_mobile_eproj_raw.size(), kJsoncFlags),
            yyjson_doc_free);
        yyjson_val* old_root = old_doc ? yyjson_doc_get_root(old_doc.get()) : nullptr;
        if (fresh_doc && old_root && yyjson_is_obj(old_root)) {
            std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)> mdoc(
                yyjson_doc_mut_copy(fresh_doc.get(), nullptr), yyjson_mut_doc_free);
            yyjson_mut_val* root = mdoc ? yyjson_mut_doc_get_root(mdoc.get()) : nullptr;
            if (root && yyjson_mut_is_obj(root)) {
                if (manifest.target == eobjparse::sections::CompileTarget::AndroidNativeApp) {
                    if (yyjson_val* old_target = yyjson_obj_get(old_root, "target");
                        old_target && yyjson_is_str(old_target)) {
                        const std::string_view tsv(yyjson_get_str(old_target), yyjson_get_len(old_target));
                        if (to_lower_ascii(trim_sv(tsv)) == "mobileapp") {
                            yyjson_mut_obj_remove_key(root, "target");
                            yyjson_mut_obj_add_str(mdoc.get(), root, "target", "MobileApp");
                        }
                    }
                }
                if (yyjson_val* old_entry = yyjson_obj_get(old_root, "entry");
                    old_entry && yyjson_is_obj(old_entry)) {
                    yyjson_mut_val* cur_entry = yyjson_mut_obj_get(root, "entry");
                    if (!cur_entry || !yyjson_mut_is_obj(cur_entry)) {
                        yyjson_mut_obj_remove_key(root, "entry");
                        yyjson_mut_obj_add_val(mdoc.get(), root, "entry",
                                               yyjson_val_mut_copy(mdoc.get(), old_entry));
                    } else {
                        size_t eidx = 0, emax = 0;
                        yyjson_val* ek = nullptr;
                        yyjson_val* ev = nullptr;
                        yyjson_obj_foreach(old_entry, eidx, emax, ek, ev) {
                            if (!yyjson_is_str(ek)) continue;
                            const char* kstr = yyjson_get_str(ek);
                            const size_t klen = yyjson_get_len(ek);
                            if (yyjson_mut_obj_getn(cur_entry, kstr, klen) == nullptr) {
                                yyjson_mut_obj_put(
                                    cur_entry,
                                    yyjson_mut_strncpy(mdoc.get(), kstr, klen),
                                    yyjson_val_mut_copy(mdoc.get(), ev));
                            }
                        }
                    }
                }
                size_t oidx = 0, omax = 0;
                yyjson_val* ok = nullptr;
                yyjson_val* ov = nullptr;
                yyjson_obj_foreach(old_root, oidx, omax, ok, ov) {
                    if (!yyjson_is_str(ok)) continue;
                    const char* kstr = yyjson_get_str(ok);
                    const size_t klen = yyjson_get_len(ok);
                    const std::string_view ksv(kstr, klen);
                    if (ksv == "standard" || ksv == "name" || ksv == "target" ||
                        ksv == "sourceDir" || ksv == "formsDir" || ksv == "assetsDir" ||
                        ksv == "version" || ksv == "entry" || ksv == "libraries" ||
                        ksv == "conditions" || ksv == "modules" || ksv == "sources" ||
                        ksv == "metadata" || ksv == "build") {
                        continue;
                    }
                    if (yyjson_mut_obj_getn(root, kstr, klen) == nullptr) {
                        yyjson_mut_obj_put(
                            root,
                            yyjson_mut_strncpy(mdoc.get(), kstr, klen),
                            yyjson_val_mut_copy(mdoc.get(), ov));
                    }
                }
                std::string merged_json = serialize_yyjson_mut(mdoc.get(), true);
                if (!merged_json.empty()) {
                    if (merged_json.back() != '\n') merged_json.push_back('\n');
                    if (!write_text_atomic_ez(manifest_path, merged_json, out_err)) {
                        return false;
                    }
                    wrote_mobile_manifest = true;
                }
            }
        }
    }
    if (!wrote_mobile_manifest) {
        if (!easy_lang::save_ez_manifest_file(manifest_path, manifest, &out_err)) {
            return false;
        }
    }

    // 9. Save `.easy/<stem>.workspace.json` (IDE-local state, separate from `*.eproj`)
    if (opts.write_workspace_state) {
        easy_lang::EzWorkspaceState ws;
        ws.version = 1;
        ws.open_tabs = opts.open_tabs;
        ws.active_tab = opts.active_tab;
        std::unordered_set<std::string> seen_ide_libs;
        for (const auto& raw_lib : opts.ide_enabled_libraries) {
            const std::string stem = normalize_lib_stem(raw_lib);
            if (!stem.empty() && seen_ide_libs.insert(stem).second) {
                ws.ide_enabled_libraries.push_back(stem);
            }
        }
        ws.active_condition_profile = opts.active_condition_profile;
        ws.active_build_target = opts.active_build_target;
        const fs::path ws_path = easy_lang::workspace_file_for_eproj(manifest_path);
        if (!easy_lang::save_ez_workspace_state_file(ws_path, ws, &out_err)) {
            return false;
        }
    }

    // 10. Create `.gitignore` ignoring `.easy/` and `debug_out/` if absent
    if (opts.write_gitignore) {
        const fs::path gi = root_dir / ".gitignore";
        ec.clear();
        if (!fs::exists(gi, ec)) {
            (void)write_text_atomic_ez(gi, ".easy/\ndebug_out/\nbuild/\n*.exe\n*.dll\n", out_err);
            out_err.clear();
        }
    }

    if (out_manifest_path) *out_manifest_path = manifest_path;
    return true;
}

} // namespace easycore_ide::core
