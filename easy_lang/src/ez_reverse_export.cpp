#include "ez_compiler_internal.hpp"

#include "easy_lang/decl_line.hpp"
#include "easy_lang/ui_dsl.hpp"

#include "edk/abi.hpp"
#include "edk/form_layout.hpp"
#include "eobjparse/library_identity.hpp"
#include "eobjparse/universal_controls.hpp"

#include <algorithm>
#include <cstring>
#include <functional>
#include <optional>
#include <sstream>
#include <unordered_set>

namespace easy_lang::ez_detail {

namespace {

std::string infer_asset_extension(const uint8_t* data, size_t size, edk::ids::ResourceKind kind) {
    if (data && size >= 8 &&
        data[0] == 0x89u && data[1] == 'P' && data[2] == 'N' && data[3] == 'G') {
        return ".png";
    }
    if (data && size >= 3 && data[0] == 0xFFu && data[1] == 0xD8u && data[2] == 0xFFu) {
        return ".jpg";
    }
    if (data && size >= 6 &&
        (std::memcmp(data, "GIF87a", 6) == 0 || std::memcmp(data, "GIF89a", 6) == 0)) {
        return ".gif";
    }
    if (data && size >= 2 && data[0] == 'B' && data[1] == 'M') {
        return ".bmp";
    }
    if (data && size >= 4 && data[0] == 0 && data[1] == 0 && data[2] == 1 && data[3] == 0) {
        return ".ico";
    }
    if (data && size >= 12 &&
        std::memcmp(data, "RIFF", 4) == 0 && std::memcmp(data + 8, "WEBP", 4) == 0) {
        return ".webp";
    }
    if (data && size >= 12 &&
        std::memcmp(data, "RIFF", 4) == 0 && std::memcmp(data + 8, "WAVE", 4) == 0) {
        return ".wav";
    }
    if (data && size >= 4 && std::memcmp(data, "OggS", 4) == 0) {
        return ".ogg";
    }
    if (data && size >= 4 && std::memcmp(data, "fLaC", 4) == 0) {
        return ".flac";
    }
    if (data && size >= 4 && std::memcmp(data, "MThd", 4) == 0) {
        return ".mid";
    }
    if (data && ((size >= 3 && std::memcmp(data, "ID3", 3) == 0) ||
                 (size >= 2 && data[0] == 0xFFu && (data[1] & 0xE0u) == 0xE0u))) {
        return ".mp3";
    }
    if (kind == edk::ids::ResourceKind::Sound) return ".snd.bin";
    return ".bin";
}

std::string type_name_from_id(uint32_t type_id,
                              const eobjparse::Project& proj,
                              const std::function<std::string(uint32_t)>& resolver) {
    if (type_id == 0u) return {};
    using SDT = edk::abi::SystemDataType;
    switch (static_cast<SDT>(type_id)) {
        case SDT::Byte:         return "字节型";
        case SDT::Short:        return "短整数型";
        case SDT::Int:          return "整数型";
        case SDT::Int64:        return "长整数型";
        case SDT::Float:        return "小数型";
        case SDT::Double:       return "双精度小数型";
        case SDT::Bool:         return "逻辑型";
        case SDT::DateTime:     return "日期时间型";
        case SDT::SubPtr:       return "子程序指针";
        case SDT::Text:         return "文本型";
        case SDT::Bin:          return "字节集";
        case SDT::All:          return "通用型";
        case SDT::Statement:    return "条件语句型";
        case SDT::UInt16:       return "短正整数型";
        case SDT::UInt32:       return "正整数型";
        case SDT::UInt64:       return "长正整数型";
        case SDT::PlatformInt:  return "平台整数型";
        case SDT::PlatformUInt: return "平台正整数型";
        default: break;
    }
    for (const auto& dt : proj.program.dataTypes) {
        if (dt.id == type_id) return dt.name;
    }
    for (const auto& a : proj.program.assemblies) {
        if (a.id == type_id) return a.name;
    }
    if (resolver) {
        if (std::string resolved = resolver(type_id); !resolved.empty()) {
            return resolved;
        }
    }
    return "整数型";
}

std::string format_constant_literal(const eobjparse::sections::ConstantValue& cv) {
    using Kind = eobjparse::sections::ConstantValue::Kind;
    switch (cv.kind) {
        case Kind::Boolean:
            return cv.booleanRaw != 0 ? "真" : "假";
        case Kind::Number: {
            std::ostringstream oss;
            oss.precision(15);
            oss << cv.number;
            return oss.str();
        }
        case Kind::UInt64:
            return std::to_string(cv.uint64Value);
        case Kind::Text:
            return "\xE2\x80\x9C" + cv.text + "\xE2\x80\x9D";
        case Kind::DateTime: {
            std::ostringstream oss;
            oss.precision(15);
            oss << cv.dateTime;
            return oss.str();
        }
        case Kind::Empty:
        case Kind::Raw:
        case Kind::Binary:
        default:
            return {};
    }
}

void emit_extended_attrs_for(std::ostringstream& out,
                             const eobjparse::sections::ExtendedAttributes& attrs,
                             uint32_t target_id,
                             uint32_t owner_id,
                             std::string_view indent) {
    for (const auto& attr : attrs.entries) {
        if (attr.targetId == target_id && attr.ownerId == owner_id) {
            out << indent << ".属性 @" << attr.name;
            if (!attr.value.empty()) {
                out << ", " << attr.value;
            }
            out << "\n";
        }
    }
}

void build_win32_menu_json_tree(yyjson_mut_doc* doc,
                                yyjson_mut_val* arr,
                                const std::vector<eobjparse::sections::FormMenu>& menus,
                                size_t& idx,
                                int32_t parent_level) {
    while (idx < menus.size()) {
        const auto& m = menus[idx];
        if (m.level <= parent_level) break;
        const int32_t my_level = m.level;
        ++idx;

        yyjson_mut_val* node = yyjson_mut_obj(doc);
        if (!m.name.empty()) add_str_field(doc, node, "name", m.name);
        if (!m.caption.empty()) add_str_field(doc, node, "caption", m.caption);
        if (m.hotKey != 0) yyjson_mut_obj_add_uint(doc, node, "hotKey", m.hotKey);
        if (edk::form::HasMenuFlag(m.flags, edk::form::MenuFlag::Checked)) {
            yyjson_mut_obj_add_bool(doc, node, "checked", true);
        }
        if (edk::form::HasMenuFlag(m.flags, edk::form::MenuFlag::Disabled)) {
            yyjson_mut_obj_add_bool(doc, node, "disabled", true);
        }
        if (edk::form::HasMenuFlag(m.flags, edk::form::MenuFlag::Hidden)) {
            yyjson_mut_obj_add_bool(doc, node, "visible", false);
        }
        if (!m.remark.empty()) add_str_field(doc, node, "remark", m.remark);

        if (idx < menus.size() && menus[idx].level > my_level) {
            yyjson_mut_val* children = yyjson_mut_arr(doc);
            build_win32_menu_json_tree(doc, children, menus, idx, my_level);
            if (yyjson_mut_arr_size(children) > 0) {
                yyjson_mut_obj_add_val(doc, node, "children", children);
            }
        }
        yyjson_mut_arr_append(arr, node);
    }
}

bool build_and_write_form_ui(const eobjparse::Project& proj,
                             const eobjparse::sections::Form& form,
                             const std::filesystem::path& out_dir,
                             const std::string& src_dir,
                             const std::string& forms_dir,
                             const ExportEzOptions& opts,
                             std::string* err) {
    const std::string stem = sanitize_filename_component(form.name, "Form");
    std::string paired_asm;
    if (const auto* a = proj.program.FindAssembly(form.record.assemblyId)) {
        paired_asm = a->name;
    }

    yyjson_mut_doc* doc = yyjson_mut_doc_new(nullptr);
    if (!doc) {
        if (err) *err = "分配 JSON 文档失败";
        return false;
    }
    yyjson_mut_val* root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_obj_add_uint(doc, root, "version", 1);

    const auto algui_info = eobjparse::universal::describe(form);
    const bool is_algui = (algui_info.id != 0);

    if (is_algui) {
        add_str_field(doc, root, "backend", "algui");
        add_str_field(doc, root, "kind", algui_info.page ? "algui_page" : "algui_window");
        add_str_field(doc, root, "name", form.name);
        if (!paired_asm.empty()) add_str_field(doc, root, "assembly", paired_asm);

        yyjson_doc* layout_doc = nullptr;
        if (const auto* lc = eobjparse::universal::layout(proj.resource, form)) {
            const std::string_view lt = strip_bom(lc->decodedValue.text);
            layout_doc = yyjson_read_opts(const_cast<char*>(lt.data()), lt.size(),
                                          kJsoncReadFlags, nullptr, nullptr);
        }
        yyjson_mut_val* win_obj = nullptr;
        if (layout_doc) {
            yyjson_val* lroot = yyjson_doc_get_root(layout_doc);
            if (yyjson_val* lw = (lroot && yyjson_is_obj(lroot)) ? yyjson_obj_get(lroot, "window") : nullptr;
                lw && yyjson_is_obj(lw)) {
                win_obj = yyjson_val_mut_copy(doc, lw);
            } else if (lroot && yyjson_is_obj(lroot)) {
                win_obj = yyjson_val_mut_copy(doc, lroot);
            }
            yyjson_doc_free(layout_doc);
        }
        if (!win_obj) {
            win_obj = yyjson_mut_obj(doc);
            add_str_field(doc, win_obj, "title", form.name);
        }
        yyjson_mut_obj_add_val(doc, root, "window", win_obj);

        if (const auto* sc = eobjparse::universal::style(proj.resource, form);
            sc && !sc->decodedValue.text.empty()) {
            add_str_field(doc, root, "styleCss", sc->decodedValue.text);
        }
    } else {
        // Win32 form
        add_str_field(doc, root, "backend", "win32");
        add_str_field(doc, root, "kind", "win32_form");
        add_str_field(doc, root, "name", form.name);
        if (!paired_asm.empty()) add_str_field(doc, root, "assembly", paired_asm);

        yyjson_mut_val* win_obj = yyjson_mut_obj(doc);
        auto emit_unit = [&](auto&& self, const eobjparse::sections::FormUnit& u, bool is_root,
                             std::optional<int32_t> tab_page) -> yyjson_mut_val* {
            yyjson_mut_val* obj = is_root ? win_obj : yyjson_mut_obj(doc);
            if (!is_root) {
                const std::string tname = type_name_from_id(u.dataType, proj, opts.resolve_type_name);
                add_str_field(doc, obj, "type", tname.empty() ? "组件" : tname);
                add_str_field(doc, obj, "name", u.name);
            }
            if (u.complete) {
                yyjson_mut_val* rect = yyjson_mut_arr(doc);
                yyjson_mut_arr_add_sint(doc, rect, u.left);
                yyjson_mut_arr_add_sint(doc, rect, u.top);
                yyjson_mut_arr_add_sint(doc, rect, u.width);
                yyjson_mut_arr_add_sint(doc, rect, u.height);
                yyjson_mut_obj_add_val(doc, obj, "rect", rect);
                if (!edk::form::HasUnitFlag(u.flags, edk::form::UnitFlag::Visible)) {
                    yyjson_mut_obj_add_bool(doc, obj, "visible", false);
                }
                if (edk::form::HasUnitFlag(u.flags, edk::form::UnitFlag::Disabled)) {
                    yyjson_mut_obj_add_bool(doc, obj, "disabled", true);
                }
                if (edk::form::HasUnitFlag(u.flags, edk::form::UnitFlag::TabStop)) {
                    yyjson_mut_obj_add_bool(doc, obj, "tabStop", true);
                }
                if (u.tabIndex != 0) yyjson_mut_obj_add_sint(doc, obj, "tabIndex", u.tabIndex);
                if (!u.tag.empty()) add_str_field(doc, obj, "tag", u.tag);
            }
            if (tab_page.has_value()) {
                yyjson_mut_obj_add_sint(doc, obj, "tabPage", *tab_page);
            }
            if (!u.remark.empty()) add_str_field(doc, obj, "remark", u.remark);

            if (opts.write_win32_blobs && !u.properties.empty()) {
                const std::string uname = sanitize_filename_component(
                    u.name.empty() ? (is_root ? "root" : ("unit_" + std::to_string(u.id))) : u.name,
                    "unit");
                const std::string blob_rel = forms_dir + "/" + stem + "." + uname + ".win32.bin";
                if (!write_bytes_file(out_dir / utf8_to_fs_path(blob_rel),
                                      u.properties.data(), u.properties.size(), err)) {
                    return nullptr;
                }
                const std::string ref = "@file:" + blob_rel;
                add_str_field(doc, obj, "legacyBlob", ref);
            }

            if (!u.childIds.empty()) {
                const bool has_tab_seps =
                    std::find(u.childIds.begin(), u.childIds.end(), 0u) != u.childIds.end();
                int32_t cur_tab_page = 0;
                yyjson_mut_val* children = yyjson_mut_arr(doc);
                for (uint32_t cid : u.childIds) {
                    if (cid == 0u) {
                        ++cur_tab_page;
                        continue;
                    }
                    for (const auto& cand : form.units) {
                        if (cand.id == cid) {
                            yyjson_mut_val* cobj = self(
                                self, cand, false,
                                has_tab_seps ? std::optional<int32_t>(cur_tab_page) : std::nullopt);
                            if (!cobj) return nullptr;
                            yyjson_mut_arr_append(children, cobj);
                            break;
                        }
                    }
                }
                if (yyjson_mut_arr_size(children) > 0) {
                    yyjson_mut_obj_add_val(doc, obj, "children", children);
                }
            }
            return obj;
        };

        if (!form.units.empty()) {
            std::unordered_set<uint32_t> referenced_children;
            for (const auto& u : form.units) {
                for (uint32_t cid : u.childIds) {
                    if (cid != 0) referenced_children.insert(cid);
                }
            }
            if (!emit_unit(emit_unit, form.units.front(), true, std::nullopt)) {
                yyjson_mut_doc_free(doc);
                return false;
            }
            // Attach any orphan non-root units directly under window.children
            yyjson_mut_val* existing_children = yyjson_mut_obj_get(win_obj, "children");
            for (size_t ui = 1; ui < form.units.size(); ++ui) {
                if (referenced_children.contains(form.units[ui].id)) continue;
                if (!existing_children) {
                    existing_children = yyjson_mut_arr(doc);
                    yyjson_mut_obj_add_val(doc, win_obj, "children", existing_children);
                }
                yyjson_mut_val* cobj = emit_unit(emit_unit, form.units[ui], false, std::nullopt);
                if (!cobj) {
                    yyjson_mut_doc_free(doc);
                    return false;
                }
                yyjson_mut_arr_append(existing_children, cobj);
            }
        }
        yyjson_mut_obj_add_val(doc, root, "window", win_obj);

        if (!form.menus.empty()) {
            yyjson_mut_val* menus_arr = yyjson_mut_arr(doc);
            size_t midx = 0;
            build_win32_menu_json_tree(doc, menus_arr, form.menus, midx, -1);
            if (yyjson_mut_arr_size(menus_arr) > 0) {
                yyjson_mut_obj_add_val(doc, root, "menus", menus_arr);
            }
        }
    }

    const std::string ui_json = serialize_mut_doc(doc, true);
    yyjson_mut_doc_free(doc);

    if (opts.prefer_ui_dsl) {
        UiConvertOptions conv_opts;
        conv_opts.pretty = true;
        conv_opts.default_backend = is_algui ? "algui" : "win32";
        const auto conv = json_to_eui(ui_json, conv_opts);
        if (conv.ok) {
            return write_text_file(out_dir / utf8_to_fs_path(src_dir + "/" + stem + ".ui.ez"),
                                   conv.output, err);
        }
    }
    return write_text_file(out_dir / utf8_to_fs_path(src_dir + "/" + stem + ".ui.json"), ui_json, err);
}

} // namespace

// ----------------------------------------------------------------------------
// Reverse Export: In-Memory / Binary eobjparse::Project -> Easy 文本目录 / Easy 工程（*.eproj）
// ----------------------------------------------------------------------------

bool export_project_to_ez_dir_impl(const eobjparse::Project& proj,
                                   const std::filesystem::path& out_dir,
                                   const ExportEzOptions& opts,
                                   std::string* err,
                                   ExportEzResult* out_result) {
    if (out_result) *out_result = ExportEzResult{};
    std::error_code ec;
    std::filesystem::create_directories(out_dir, ec);
    if (ec) {
        if (err) *err = "无法创建输出目录: " + fs_path_to_utf8(out_dir);
        return false;
    }

    // Collect hidden AlGUI layout/style constant IDs so they are NOT duplicated into consts.const.ez.
    std::unordered_set<uint32_t> algui_internal_const_ids;
    for (const auto& form : proj.resource.forms) {
        const auto w = eobjparse::universal::describe(form);
        if (w.id != 0) {
            if (w.layoutId != 0) algui_internal_const_ids.insert(w.layoutId);
            if (w.styleId != 0) algui_internal_const_ids.insert(w.styleId);
        }
    }

    // 1. Build *.eproj manifest
    EzManifest manifest;
    if (opts.manifest_override) {
        manifest = *opts.manifest_override;
        const auto norm_std = normalize_project_standard(manifest.standard);
        manifest.standard = std::string(norm_std.value_or(kCanonicalProjectStandard));
    } else {
        manifest.standard = std::string(kCanonicalProjectStandard);
        manifest.edition = LanguageEdition::Easy26;
        manifest.name = strip_all_nuls(proj.userInfo.programName);
        if (manifest.name.empty()) manifest.name = "EasyProject";
        manifest.target = proj.hasSystemInfo ? proj.systemInfo.target
                                             : eobjparse::sections::CompileTarget::UniversalApp;
        manifest.version = EzVersion{
            proj.userInfo.major, proj.userInfo.minor, proj.userInfo.build, proj.userInfo.revision};
        if (manifest.version.major == 0 && manifest.version.minor == 0 &&
            manifest.version.build == 0 && manifest.version.revision == 0) {
            manifest.version.major = 1;
        }
        manifest.metadata.author = strip_all_nuls(proj.userInfo.author);
        manifest.metadata.email = strip_all_nuls(proj.userInfo.email);
        manifest.metadata.homepage = strip_all_nuls(proj.userInfo.homepage);
        manifest.metadata.copyright = strip_all_nuls(proj.userInfo.copyright);
        manifest.metadata.description = strip_all_nuls(proj.userInfo.programDescription);
        manifest.metadata.debug_args = strip_all_nuls(proj.program.debugCommand);

        if (const auto* main_h = proj.program.FindHandler(proj.program.mainMethod)) {
            manifest.entry.subprogram = strip_all_nuls(main_h->name);
        } else {
            for (const auto& h : proj.program.handlers) {
                const std::string clean_h = strip_all_nuls(h.name);
                if (clean_h == "_启动子程序") {
                    manifest.entry.subprogram = clean_h;
                    break;
                }
            }
        }
        if (!proj.resource.forms.empty() &&
            (manifest.target == eobjparse::sections::CompileTarget::WindowsForm ||
             manifest.target == eobjparse::sections::CompileTarget::UniversalApp)) {
            for (const auto& f : proj.resource.forms) {
                const std::string clean_f = strip_all_nuls(f.name);
                if (clean_f == "_启动窗口") {
                    manifest.entry.window = clean_f;
                    break;
                }
            }
            if (manifest.entry.window.empty()) {
                manifest.entry.window = strip_all_nuls(proj.resource.forms.front().name);
            }
        }

        // Real project dependencies: normalize core slot 0 (krnln/ert) -> "ert" for Easy projects (*.eproj).
        bool emitted_core = false;
        for (size_t i = 0; i < proj.program.libraries.size(); ++i) {
            const auto& lib = proj.program.libraries[i];
            if (is_core_library_ref(lib)) {
                if (!emitted_core) {
                    manifest.libraries.push_back(EzLibraryRef{"ert", "", "", false});
                    emitted_core = true;
                }
                continue;
            }
            EzLibraryRef lr;
            lr.stem = eobjparse::library_identity::stem(lib.file.empty() ? lib.name : lib.file);
            lr.guid = lib.guid;
            if (lib.major > 0 || lib.minor > 0) {
                lr.min_version = std::to_string(lib.major) + "." + std::to_string(lib.minor);
            }
            if (!lr.stem.empty()) manifest.libraries.push_back(std::move(lr));
        }
        if (!emitted_core) {
            manifest.libraries.insert(manifest.libraries.begin(), EzLibraryRef{"ert", "", "", false});
        }

        if (proj.compileConditions.present) {
            if (const std::string* act = proj.compileConditions.ActiveLabel()) {
                manifest.conditions.active = *act;
            }
            for (size_t i = 0; i < proj.compileConditions.labels.size(); ++i) {
                EzConditionProfile cp;
                cp.label = proj.compileConditions.labels[i];
                if (i < proj.compileConditions.macros.size()) {
                    std::string_view ml = proj.compileConditions.macros[i];
                    size_t pos = 0;
                    while (pos < ml.size()) {
                        size_t comma = ml.find(',', pos);
                        if (comma == std::string_view::npos) comma = ml.size();
                        const std::string_view m = trim_sv(ml.substr(pos, comma - pos));
                        if (!m.empty()) cp.macros.emplace_back(m);
                        pos = (comma < ml.size()) ? (comma + 1) : ml.size();
                    }
                }
                manifest.conditions.profiles.push_back(std::move(cp));
            }
        }

        if (!proj.moduleRecords.modules.empty()) {
            for (const auto& mod : proj.moduleRecords.modules) {
                EzModuleRef mr;
                mr.path = normalize_posix_path(mod.path.empty() ? mod.name : mod.path);
                if (!mod.name.empty() && mod.name != mr.path) mr.alias = mod.name;
                mr.re_export = (!mod.legacy && ((mod.flags & 1u) != 0u || mod.hidden));
                if (!mr.path.empty()) manifest.modules.push_back(std::move(mr));
            }
        }
    }

    if (!opts.source_dir.empty()) manifest.source_dir = opts.source_dir;
    if (!opts.forms_dir.empty()) manifest.forms_dir = opts.forms_dir;
    if (!opts.assets_dir.empty()) manifest.assets_dir = opts.assets_dir;

    if (!manifest.source_dir.empty() && !is_safe_project_rel_path(manifest.source_dir)) {
        if (err) *err = "不安全的 sourceDir 路径: " + manifest.source_dir;
        return false;
    }
    if (!manifest.forms_dir.empty() && !is_safe_project_rel_path(manifest.forms_dir)) {
        if (err) *err = "不安全的 formsDir 路径: " + manifest.forms_dir;
        return false;
    }
    if (!manifest.assets_dir.empty() && !is_safe_project_rel_path(manifest.assets_dir)) {
        if (err) *err = "不安全的 assetsDir 路径: " + manifest.assets_dir;
        return false;
    }

    const std::string src_dir = manifest.effective_source_dir();
    const std::string forms_dir = manifest.effective_forms_dir();
    const std::string assets_dir = manifest.effective_assets_dir();

    if (!opts.manifest_override && opts.write_assets && !proj.program.programIcon.empty()) {
        const std::string icon_rel = assets_dir + "/app.ico";
        if (!write_bytes_file(out_dir / utf8_to_fs_path(icon_rel),
                              proj.program.programIcon.data(),
                              proj.program.programIcon.size(), err)) {
            return false;
        }
        manifest.metadata.icon = "@file:" + icon_rel;
    }

    std::filesystem::path target_manifest_path = opts.manifest_path;
    if (target_manifest_path.empty()) {
        target_manifest_path = out_dir / utf8_to_fs_path(default_eproj_filename(manifest.name));
    } else if (target_manifest_path.is_relative() && !target_manifest_path.has_parent_path()) {
        target_manifest_path = out_dir / target_manifest_path;
    }

    if (!save_ez_manifest_file(target_manifest_path, manifest, err)) {
        return false;
    }
    if (out_result) {
        out_result->manifest_path = target_manifest_path;
    }

    // 2. Assemblies (Ordinary -> <src_dir>/<name>.ez, Class -> <src_dir>/<name>.cls.ez, Window -> <src_dir>/<stem>.win.ez)
    std::vector<const eobjparse::sections::Assembly*> sorted_asms;
    sorted_asms.reserve(proj.program.assemblies.size());
    for (const auto& a : proj.program.assemblies) sorted_asms.push_back(&a);
    std::sort(sorted_asms.begin(), sorted_asms.end(),
              [](const auto* a, const auto* b) { return a->name < b->name; });

    auto fmt_type = [&](uint32_t tid) { return type_name_from_id(tid, proj, opts.resolve_type_name); };

    for (const auto* a : sorted_asms) {
        std::ostringstream out;
        out << ".版本 2\n\n";
        if (a->IsClass()) {
            ClassHeaderDecl cls_hdr;
            cls_hdr.name = a->name;
            if (a->baseClass != 0 && a->baseClass != 0xFFFFFFFFu) {
                cls_hdr.base_class = fmt_type(a->baseClass);
            }
            cls_hdr.is_public = a->IsPublicClass();
            cls_hdr.remark = a->remark;
            out << format_class_header_line(cls_hdr) << "\n";
        } else {
            AssemblyHeaderDecl asm_hdr;
            asm_hdr.name = a->name;
            asm_hdr.remark = a->remark;
            out << format_assembly_header_line(asm_hdr) << "\n";
        }
        emit_extended_attrs_for(out, proj.extendedAttributes, a->id, 0, "    ");

        for (const auto& v : a->variableList) {
            out << ".程序集变量 " << v.name << ", " << fmt_type(v.type)
                << ", " << ((v.flags & 0x0100u) ? "公开" : "")
                << ", " << format_decl_array_bounds(v);
            if (!v.remark.empty()) out << ", " << v.remark;
            out << "\n";
            emit_extended_attrs_for(out, proj.extendedAttributes, v.id, a->id, "    ");
        }

        // Preserve order in a->members, plus any handlers linked via h.assembly == a->id not in members.
        std::vector<const eobjparse::sections::Handler*> asm_handlers;
        std::unordered_set<uint32_t> seen_hids;
        for (const uint32_t hid : a->members) {
            if (const auto* h = proj.program.FindHandler(hid); h && seen_hids.insert(h->id).second) {
                asm_handlers.push_back(h);
            }
        }
        for (const auto& h : proj.program.handlers) {
            if (h.assembly == a->id && seen_hids.insert(h.id).second) {
                asm_handlers.push_back(&h);
            }
        }

        for (const auto* h : asm_handlers) {
            out << "\n.子程序 " << h->name << ", " << fmt_type(h->resultType)
                << ", " << (h->IsPublic() ? "公开" : "");
            if (!h->remark.empty()) out << ", " << h->remark;
            out << "\n";
            emit_extended_attrs_for(out, proj.extendedAttributes, h->id, 0, "    ");

            for (const auto& p : h->argumentVariables) {
                std::string mods;
                if (p.flags & 0x02u) mods += "参考";
                if (p.flags & 0x04u) { if (!mods.empty()) mods += " "; mods += "可空"; }
                if (p.flags & 0x08u) { if (!mods.empty()) mods += " "; mods += "数组"; }
                out << ".参数 " << p.name << ", " << fmt_type(p.type) << ", " << mods;
                if (!p.remark.empty()) out << ", " << p.remark;
                out << "\n";
                emit_extended_attrs_for(out, proj.extendedAttributes, p.id, h->id, "    ");
            }

            for (const auto& l : h->localVariables) {
                out << ".局部变量 " << l.name << ", " << fmt_type(l.type)
                    << ", " << ((l.flags & 0x01u) ? "静态" : "")
                    << ", " << format_decl_array_bounds(l);
                if (!l.remark.empty()) out << ", " << l.remark;
                out << "\n";
                emit_extended_attrs_for(out, proj.extendedAttributes, l.id, h->id, "    ");
            }

            if (opts.render_handler_body) {
                const auto body_lines = opts.render_handler_body(proj, *a, *h);
                if (!body_lines.empty()) {
                    out << "\n";
                    for (const auto& ln : body_lines) {
                        out << ln << "\n";
                    }
                }
            }
        }

        std::string rel;
        if (a->IsClass()) {
            rel = src_dir + "/" + sanitize_filename_component(a->name, "Class") + ".cls.ez";
        } else if (a->IsWindow()) {
            const std::string stem = strip_window_assembly_prefix(a->name);
            rel = src_dir + "/" + sanitize_filename_component(stem, "Window") + ".win.ez";
        } else {
            rel = src_dir + "/" + sanitize_filename_component(a->name, "Assembly") + ".ez";
        }
        if (!write_text_file(out_dir / utf8_to_fs_path(rel), out.str(), err)) {
            return false;
        }
    }

    // 3. Forms -> <src_dir>/<form>.ui.ez (or .ui.json) + optional <forms_dir>/*.win32.bin
    for (const auto& form : proj.resource.forms) {
        if (!build_and_write_form_ui(proj, form, out_dir, src_dir, forms_dir, opts, err)) {
            return false;
        }
    }

    // 4. Globals -> <src_dir>/globals.global.ez
    if (!proj.program.globals.empty()) {
        std::ostringstream out;
        out << ".版本 2\n\n";
        for (const auto& g : proj.program.globals) {
            out << ".全局变量 " << g.name << ", " << fmt_type(g.type)
                << ", " << (((g.flags & 0x0100u) || (g.flags & 0x01u)) ? "公开" : "")
                << ", " << format_decl_array_bounds(g);
            if (!g.remark.empty()) out << ", " << g.remark;
            out << "\n";
            emit_extended_attrs_for(out, proj.extendedAttributes, g.id, 0, "    ");
        }
        if (!write_text_file(out_dir / utf8_to_fs_path(src_dir + "/globals.global.ez"), out.str(), err)) {
            return false;
        }
    }

    // 5. DataTypes -> <src_dir>/types.type.ez
    if (!proj.program.dataTypes.empty()) {
        std::ostringstream out;
        out << ".版本 2\n\n";
        for (size_t i = 0; i < proj.program.dataTypes.size(); ++i) {
            const auto& dt = proj.program.dataTypes[i];
            if (i > 0) out << "\n";
            out << ".数据类型 " << dt.name << ", " << ((dt.flags & 0x01u) ? "公开" : "");
            if (!dt.remark.empty()) out << ", " << dt.remark;
            out << "\n";
            emit_extended_attrs_for(out, proj.extendedAttributes, dt.id, 0, "    ");
            for (const auto& m : dt.memberList) {
                out << "    .成员 " << m.name << ", " << fmt_type(m.type)
                    << ", " << ((m.flags & 0x01u) ? "传址" : "")
                    << ", " << format_decl_array_bounds(m);
                if (!m.remark.empty()) out << ", " << m.remark;
                out << "\n";
                emit_extended_attrs_for(out, proj.extendedAttributes, m.id, dt.id, "        ");
            }
        }
        if (!write_text_file(out_dir / utf8_to_fs_path(src_dir + "/types.type.ez"), out.str(), err)) {
            return false;
        }
    }

    // 6. Constants / Resources -> <src_dir>/consts.const.ez + <assets_dir>/
    {
        std::ostringstream out;
        bool any_const = false;
        std::unordered_set<std::string> used_asset_paths;
        auto alloc_asset_rel = [&](std::string_view raw_name, std::string_view fallback, std::string_view ext) {
            const std::string base = sanitize_filename_component(raw_name, fallback);
            std::string rel = assets_dir + "/" + base + std::string(ext);
            for (int suffix = 2; used_asset_paths.contains(rel); ++suffix) {
                rel = assets_dir + "/" + base + "_" + std::to_string(suffix) + std::string(ext);
            }
            used_asset_paths.insert(rel);
            return rel;
        };
        for (const auto& rc : proj.resource.constants) {
            if (algui_internal_const_ids.contains(rc.id)) continue;
            if (!any_const) {
                out << ".版本 2\n\n";
                any_const = true;
            }
            const char* kw = ".常量";
            std::string val_text;
            if (rc.kind == edk::ids::ResourceKind::Picture || rc.kind == edk::ids::ResourceKind::Sound) {
                kw = (rc.kind == edk::ids::ResourceKind::Picture) ? ".图片" : ".声音";
                const uint8_t* bin_ptr = nullptr;
                size_t bin_size = 0u;
                if (rc.decodedValue.kind == eobjparse::sections::ConstantValue::Kind::Binary) {
                    bin_ptr = rc.decodedValue.binary.data();
                    bin_size = rc.decodedValue.binary.size();
                } else if (!rc.rawValue.empty()) {
                    bin_ptr = rc.rawValue.data();
                    bin_size = rc.rawValue.size();
                    if (bin_size >= 4u) {
                        const uint32_t declared =
                            static_cast<uint32_t>(bin_ptr[0]) |
                            (static_cast<uint32_t>(bin_ptr[1]) << 8u) |
                            (static_cast<uint32_t>(bin_ptr[2]) << 16u) |
                            (static_cast<uint32_t>(bin_ptr[3]) << 24u);
                        if (declared == bin_size - 4u) {
                            bin_ptr += 4u;
                            bin_size -= 4u;
                        }
                    }
                }
                if (opts.write_assets && bin_ptr && bin_size > 0u) {
                    const std::string ext = infer_asset_extension(bin_ptr, bin_size, rc.kind);
                    const std::string asset_rel = alloc_asset_rel(rc.name, "res", ext);
                    if (!write_bytes_file(out_dir / utf8_to_fs_path(asset_rel),
                                          bin_ptr, bin_size, err)) {
                        return false;
                    }
                    val_text = "\"@file:" + asset_rel + "\"";
                } else {
                    val_text = format_constant_literal(rc.decodedValue);
                }
            } else if (opts.write_assets &&
                       rc.decodedValue.kind == eobjparse::sections::ConstantValue::Kind::Text) {
                const std::string& txt = rc.decodedValue.text;
                const bool externalize_text =
                    (rc.type & eobjparse::sections::kConstantLongTextFlag) != 0u ||
                    txt.size() > 200u ||
                    txt.find('\r') != std::string::npos ||
                    txt.find('\n') != std::string::npos ||
                    txt.find('"') != std::string::npos ||
                    txt.find('\0') != std::string::npos ||
                    txt.starts_with("@file:");
                if (externalize_text) {
                    const std::string asset_rel = alloc_asset_rel(rc.name, "const", ".txt");
                    if (!write_bytes_file(out_dir / utf8_to_fs_path(asset_rel),
                                          txt.data(), txt.size(), err)) {
                        return false;
                    }
                    val_text = "\"@file:" + asset_rel + "\"";
                } else {
                    val_text = format_constant_literal(rc.decodedValue);
                }
            } else {
                val_text = format_constant_literal(rc.decodedValue);
            }
            out << kw << " " << rc.name << ", " << val_text
                << ", " << (eobjparse::sections::IsConstantPublic(rc.type) ? "公开" : "");
            if (!rc.remark.empty()) out << ", " << rc.remark;
            out << "\n";
        }
        if (any_const) {
            if (!write_text_file(out_dir / utf8_to_fs_path(src_dir + "/consts.const.ez"), out.str(), err)) {
                return false;
            }
        }
    }

    // 7. External Library Commands -> <src_dir>/extern.extern.ez
    if (!proj.program.dllCommands.empty()) {
        std::ostringstream out;
        out << ".版本 2\n\n";
        for (size_t i = 0; i < proj.program.dllCommands.size(); ++i) {
            const auto& cmd = proj.program.dllCommands[i];
            if (i > 0) out << "\n";
            out << ".DLL命令 " << cmd.name << ", " << fmt_type(cmd.returnType)
                << ", " << (cmd.IsPublic() ? "公开" : "");
            if (!cmd.remark.empty()) out << ", " << cmd.remark;
            out << "\n";
            emit_extended_attrs_for(out, proj.extendedAttributes, cmd.id, 0, "    ");
            if (!cmd.library.empty()) out << "    .DLL库 " << cmd.library << "\n";
            if (!cmd.api.empty())     out << "    .DLL入口 " << cmd.api << "\n";
            for (const auto& p : cmd.parameterList) {
                out << "    .DLL参数 " << p.name << ", " << fmt_type(p.type)
                    << ", " << ((p.flags & 0x02u) ? "传址" : "")
                    << ", " << ((p.flags & 0x08u) ? "数组" : "");
                if (!p.remark.empty()) out << ", " << p.remark;
                out << "\n";
                emit_extended_attrs_for(out, proj.extendedAttributes, p.id, cmd.id, "        ");
            }
        }
        if (!write_text_file(out_dir / utf8_to_fs_path(src_dir + "/extern.extern.ez"), out.str(), err)) {
            return false;
        }
    }

    return true;
}

} // namespace easy_lang::ez_detail
