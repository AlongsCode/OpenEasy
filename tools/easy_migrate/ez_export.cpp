#include "ez_export_internal.hpp"

#include "ec_core/ec_formatter.h"
#include "easy_lang/ez_project.hpp"
#include "easy_lang/ui_dsl.hpp"
#include "eobjparse/sections/module_record.hpp"
#include "ide_core/ide_project_store.hpp"

#include <windows.h>

#include <algorithm>
#include <fstream>
#include <unordered_map>
#include <unordered_set>

namespace migrate {
namespace {
using namespace ez_detail;

fs::path strip_trailing_separators(const fs::path& p) {
    std::wstring s = p.native();
    while (s.size() > 1 && (s.back() == L'\\' || s.back() == L'/')) {
        if (s.size() == 3 && s[1] == L':') break; // keep drive root (e.g. C:/ or C:\)
        s.pop_back();
    }
    return fs::path(s);
}

Result write_file_bytes(const fs::path& path, std::span<const u8> data) {
    std::error_code ec;
    if (path.has_parent_path()) {
        fs::create_directories(path.parent_path(), ec);
        if (ec) return std::unexpected("无法创建目录：" + utf8(path.parent_path()));
    }
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs) return std::unexpected("无法写入文件：" + utf8(path));
    if (!data.empty()) {
        ofs.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    }
    if (!ofs.good()) return std::unexpected("写入文件失败：" + utf8(path));
    return {};
}

} // namespace

std::expected<EzExportSummary, std::string> export_project_to_ez(
    const Project& project,
    const fs::path& out_path,
    const core::SdkMetadataIndex* sdk,
    Report* report,
    const EzExportOptions& opts) {
    const fs::path clean_out = strip_trailing_separators(out_path);
    if (clean_out.empty()) {
        return std::unexpected("输出路径为空。");
    }

    const bool colocated = easy_lang::is_eproj_path(clean_out);
    fs::path root_dir;
    fs::path manifest_path;
    fs::path final_src_dir;
    std::string manifest_filename;
    std::string eproj_stem;
    std::string src_rel;

    std::error_code ec;
    if (colocated) {
        root_dir = (clean_out.has_parent_path() && !clean_out.parent_path().empty())
                       ? clean_out.parent_path()
                       : fs::path(".");
        manifest_path = clean_out;
        manifest_filename = easy_lang::fs_path_to_utf8(clean_out.filename());
        eproj_stem = easy_lang::fs_path_to_utf8(clean_out.stem());
        if (eproj_stem.empty() || eproj_stem == "." || eproj_stem == ".." ||
            !easy_lang::is_safe_project_rel_path(manifest_filename)) {
            return std::unexpected("无效的 .eproj 输出路径：" + utf8(clean_out));
        }
        src_rel = eproj_stem + ".src";
        if (!easy_lang::is_safe_project_rel_path(src_rel)) {
            return std::unexpected("无效的源码目录名：" + src_rel);
        }
        if (!fs::is_directory(root_dir, ec) || ec) {
            return std::unexpected("输出目录不存在或不可用：" + utf8(root_dir));
        }
        ec.clear();
        if (fs::exists(manifest_path, ec) || ec) {
            return std::unexpected("输出工程文件已存在或不可用，不会覆盖：" + utf8(manifest_path));
        }
        final_src_dir = root_dir / easy_lang::utf8_to_fs_path(src_rel);
        ec.clear();
        if (fs::exists(final_src_dir, ec) || ec) {
            return std::unexpected("输出源码目录已存在或不可用，不会覆盖：" + utf8(final_src_dir));
        }
    } else {
        if (fs::exists(clean_out, ec) || ec) {
            return std::unexpected("输出目录已存在或不可用，不会覆盖：" + utf8(clean_out));
        }
        ec.clear();
        if (clean_out.has_parent_path() && !clean_out.parent_path().empty() &&
            (!fs::is_directory(clean_out.parent_path(), ec) || ec)) {
            return std::unexpected("输出目录的父目录不存在：" + utf8(clean_out.parent_path()));
        }
        root_dir = clean_out;
    }

    easy_lang::EzManifest manifest;
    manifest.standard = "easy";
    if (!project.userInfo.programName.empty()) {
        manifest.name = project.userInfo.programName;
    } else if (!opts.fallback_project_name.empty()) {
        manifest.name = opts.fallback_project_name;
    } else if (colocated && !eproj_stem.empty()) {
        manifest.name = eproj_stem;
    } else {
        manifest.name = "EasyProject";
    }
    if (colocated) {
        manifest.source_dir = src_rel;
    } else {
        manifest_filename = easy_lang::default_eproj_filename(manifest.name);
        manifest_path = clean_out / easy_lang::utf8_to_fs_path(manifest_filename);
    }

    ExportCollector collector;
    collector.src_dir = manifest.effective_source_dir();
    collector.forms_dir = manifest.effective_forms_dir();
    collector.assets_dir = manifest.effective_assets_dir();

    // 1. Determine visible assemblies & forms (excluding .ec module stubs).
    const auto asm_visible = core::compute_program_tree_assembly_visibility(project);
    std::vector<size_t> visible_forms;
    std::unordered_map<size_t, std::string> form_stems;
    std::unordered_map<size_t, size_t> form_to_asm;
    std::unordered_map<size_t, size_t> asm_to_form;
    std::unordered_set<u32> consumed_constant_ids;

    for (size_t fi = 0; fi < project.resource.forms.size(); ++fi) {
        const auto& form = project.resource.forms[fi];
        if (sec::ModuleCoversId(project.moduleRecords, form.id)) continue;
        visible_forms.push_back(fi);
        size_t paired_ai = core::assembly_index_for_form(project, form);
        if (paired_ai != std::string::npos &&
            (paired_ai >= asm_visible.size() || !asm_visible[paired_ai])) {
            paired_ai = std::string::npos;
        }
        const std::string fallback = "窗口" + std::to_string(fi + 1);
        const std::string stem = collector.reserve_form_pair_stem(
            form.name.empty() ? fallback : form.name, fallback, paired_ai != std::string::npos);
        form_stems[fi] = stem;
        if (paired_ai != std::string::npos) {
            form_to_asm[fi] = paired_ai;
            asm_to_form[paired_ai] = fi;
        }
    }

    // 2. Export forms -> <src_dir>/<stem>.ui.ez (+ <forms_dir>/<stem>.<unit>.win32.bin for opaque Win32 properties).
    std::string entry_window_name;
    for (const size_t fi : visible_forms) {
        const auto& form = project.resource.forms[fi];
        const std::string& stem = form_stems.at(fi);
        std::string paired_asm_name;
        if (const auto it = form_to_asm.find(fi); it != form_to_asm.end()) {
            paired_asm_name = project.program.assemblies[it->second].name;
        }
        const auto udesc = eobjparse::universal::describe(form);
        if (udesc.id != 0u) {
            if (udesc.layoutId != 0u) consumed_constant_ids.insert(udesc.layoutId);
            if (udesc.styleId != 0u) consumed_constant_ids.insert(udesc.styleId);
            if (entry_window_name.empty() && !udesc.page && !form.name.empty()) {
                entry_window_name = form.name;
            }
            if (auto r = export_algui_form_ui(project, form, udesc, stem, paired_asm_name, collector, report); !r) {
                return std::unexpected(r.error());
            }
        } else {
            if (entry_window_name.empty() && !form.name.empty()) {
                entry_window_name = form.name;
            }
            if (auto r = export_win32_form_ui(project, form, sdk, stem, paired_asm_name, collector); !r) {
                return std::unexpected(r.error());
            }
        }
    }
    if (entry_window_name.empty() && !visible_forms.empty()) {
        entry_window_name = project.resource.forms[visible_forms.front()].name;
    }

    // 3. Export assemblies -> <src_dir>/*.ez, <src_dir>/*.cls.ez, <src_dir>/*.win.ez (formatted via ec_formatter.h).
    for (size_t ai = 0; ai < project.program.assemblies.size(); ++ai) {
        if (ai < asm_visible.size() && !asm_visible[ai]) continue;
        const auto& a = project.program.assemblies[ai];
        std::string content = ".版本 2\n\n" + ec::core::format_assembly_source(project, ai, sdk);
        if (!content.empty() && content.back() != '\n') content.push_back('\n');

        std::string rel_path;
        if (a.IsClass()) {
            rel_path = collector.reserve_path(collector.src_dir, a.name, "类" + std::to_string(ai + 1), ".cls.ez");
        } else if (a.IsWindow()) {
            if (const auto it = asm_to_form.find(ai); it != asm_to_form.end()) {
                rel_path = collector.src_dir + "/" + form_stems.at(it->second) + ".win.ez";
            } else {
                const std::string stem = strip_window_assembly_prefix(a.name);
                rel_path = collector.reserve_path(collector.src_dir, stem, "窗口" + std::to_string(ai + 1), ".win.ez");
            }
        } else {
            rel_path = collector.reserve_path(collector.src_dir, a.name, "程序集" + std::to_string(ai + 1), ".ez");
        }
        collector.add_text(std::move(rel_path), content);
    }

    // 4. Globals -> <src_dir>/globals.global.ez (via ec_formatter.h).
    {
        bool has_visible_globals = false;
        bool needs_module_filter = false;
        for (const auto& g : project.program.globals) {
            if (g.flags & 0x0200u) continue;
            if (sec::ModuleCoversId(project.moduleRecords, g.id)) {
                needs_module_filter = true;
                continue;
            }
            has_visible_globals = true;
        }
        if (has_visible_globals) {
            std::string src;
            if (!needs_module_filter) {
                src = ec::core::format_globals_source(project, sdk);
            } else {
                Project filtered;
                filtered.program.dataTypes = project.program.dataTypes;
                filtered.program.assemblies = project.program.assemblies;
                filtered.extendedAttributes = project.extendedAttributes;
                for (const auto& g : project.program.globals) {
                    if (!(g.flags & 0x0200u) && !sec::ModuleCoversId(project.moduleRecords, g.id)) {
                        filtered.program.globals.push_back(g);
                    }
                }
                src = ec::core::format_globals_source(filtered, sdk);
            }
            collector.add_text(collector.reserve_path(collector.src_dir, "globals", "globals", ".global.ez"), src);
        }
    }

    // 5. Custom DataTypes -> <src_dir>/types.type.ez (via ec_formatter.h).
    {
        bool has_visible_dt = false;
        bool needs_module_filter = false;
        for (const auto& dt : project.program.dataTypes) {
            if (dt.flags & 0x02u) continue;
            if (sec::ModuleCoversId(project.moduleRecords, dt.id)) {
                needs_module_filter = true;
                continue;
            }
            has_visible_dt = true;
        }
        if (has_visible_dt) {
            std::string src;
            if (!needs_module_filter) {
                src = ec::core::format_datatypes_source(project, sdk);
            } else {
                Project filtered;
                filtered.program.assemblies = project.program.assemblies;
                filtered.extendedAttributes = project.extendedAttributes;
                for (const auto& dt : project.program.dataTypes) {
                    auto copy = dt;
                    if (sec::ModuleCoversId(project.moduleRecords, dt.id)) copy.flags |= 0x02u;
                    filtered.program.dataTypes.push_back(std::move(copy));
                }
                src = ec::core::format_datatypes_source(filtered, sdk);
            }
            collector.add_text(collector.reserve_path(collector.src_dir, "types", "types", ".type.ez"), src);
        }
    }

    // 6. External Native Library Commands -> <src_dir>/extern.extern.ez (via ec_formatter.h).
    {
        bool has_visible_dll = false;
        bool needs_module_filter = false;
        for (const auto& cmd : project.program.dllCommands) {
            if (cmd.flags & 0x04u) continue;
            if (sec::ModuleCoversId(project.moduleRecords, cmd.id)) {
                needs_module_filter = true;
                continue;
            }
            has_visible_dll = true;
        }
        if (has_visible_dll) {
            std::string src;
            if (!needs_module_filter) {
                src = ec::core::format_dll_commands_source(project, sdk);
            } else {
                Project filtered;
                filtered.program.dataTypes = project.program.dataTypes;
                filtered.program.assemblies = project.program.assemblies;
                filtered.extendedAttributes = project.extendedAttributes;
                for (const auto& cmd : project.program.dllCommands) {
                    if (!(cmd.flags & 0x04u) && !sec::ModuleCoversId(project.moduleRecords, cmd.id)) {
                        filtered.program.dllCommands.push_back(cmd);
                    }
                }
                src = ec::core::format_dll_commands_source(filtered, sdk);
            }
            collector.add_text(collector.reserve_path(collector.src_dir, "extern", "extern", ".extern.ez"), src);
        }
    }

    // 7. Constants & Binary/Long-Text Resources -> <src_dir>/consts.const.ez + <assets_dir>/*.
    {
        const std::string consts_src = format_constants_with_assets(project, consumed_constant_ids, collector);
        if (!consts_src.empty()) {
            collector.add_text(collector.reserve_path(collector.src_dir, "consts", "consts", ".const.ez"), consts_src);
        }
    }

    // 8. Project icon -> <assets_dir>/app.ico (if present).
    std::string icon_ref;
    if (!project.program.programIcon.empty()) {
        const std::string icon_rel = collector.reserve_path(collector.assets_dir, "app", "app", ".ico");
        collector.add_bytes(icon_rel, {project.program.programIcon.data(), project.program.programIcon.size()});
        collector.assets.push_back(icon_rel);
        icon_ref = "@file:" + icon_rel;
    }

    // 9. Populate *.eproj manifest via easy_lang::EzManifest.
    manifest.target = project.hasSystemInfo ? project.systemInfo.target : sec::CompileTarget::UniversalApp;
    if (project.hasUserInfo) {
        manifest.version = easy_lang::EzVersion{
            project.userInfo.major, project.userInfo.minor,
            project.userInfo.build, project.userInfo.revision};
    } else {
        manifest.version = easy_lang::EzVersion{1, 0, 0, 0};
    }

    if (const auto* main_h = project.program.FindHandler(project.program.mainMethod)) {
        manifest.entry.subprogram = main_h->name;
    } else {
        for (const auto& h : project.program.handlers) {
            if (h.name == "_启动子程序" && !sec::ModuleCoversId(project.moduleRecords, h.id)) {
                manifest.entry.subprogram = h.name;
                break;
            }
        }
    }
    if ((manifest.target == sec::CompileTarget::WindowsForm ||
         manifest.target == sec::CompileTarget::UniversalApp) &&
        !entry_window_name.empty()) {
        manifest.entry.window = entry_window_name;
    }

    for (const auto& lib : project.program.libraries) {
        easy_lang::EzLibraryRef lr;
        lr.stem = std::string(ids::stem(lib.file.empty() ? lib.name : lib.file));
        lr.guid = lib.guid;
        if (lib.major > 0 || lib.minor > 0) {
            lr.min_version = std::to_string(lib.major) + "." + std::to_string(lib.minor);
        }
        if (!lr.stem.empty()) manifest.libraries.push_back(std::move(lr));
    }
    if (manifest.libraries.empty()) {
        manifest.libraries.push_back(easy_lang::EzLibraryRef{"ert", edk::abi::kErtLibraryGuid, "1.0", false});
    }

    if (project.compileConditions.present) {
        if (const std::string* act = project.compileConditions.ActiveLabel()) {
            manifest.conditions.active = *act;
        }
        for (size_t i = 0; i < project.compileConditions.labels.size(); ++i) {
            easy_lang::EzConditionProfile cp;
            cp.label = project.compileConditions.labels[i];
            if (i < project.compileConditions.macros.size()) {
                std::string_view ml = project.compileConditions.macros[i];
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

    for (const auto& mod : project.moduleRecords.modules) {
        easy_lang::EzModuleRef mr;
        mr.path = normalize_slashes(mod.path);
        if (mr.path.empty() && !mod.name.empty()) mr.path = mod.name + ".ec";
        if (!mod.name.empty() && mod.name != mr.path) mr.alias = mod.name;
        mr.re_export = (!mod.legacy && ((mod.flags & 1u) != 0u || mod.hidden));
        if (!mr.path.empty()) manifest.modules.push_back(std::move(mr));
    }

    core::split_program_description_and_remark(
        project.userInfo.programDescription, manifest.metadata.description, manifest.metadata.remark);
    manifest.metadata.author = project.userInfo.author;
    manifest.metadata.email = project.userInfo.email;
    manifest.metadata.homepage = project.userInfo.homepage;
    manifest.metadata.copyright = project.userInfo.copyright;
    manifest.metadata.icon = icon_ref;
    manifest.metadata.debug_args = project.program.debugCommand;

    const std::string manifest_json = easy_lang::write_ez_manifest(manifest, true);
    if (manifest_json.empty()) {
        return std::unexpected("序列化 " + manifest_filename + " 失败。");
    }
    collector.add_text(manifest_filename, manifest_json);

    // 10. Stage everything into temp dir, self-check manifest, and atomically commit.
    fs::path temp_dir;
    if (colocated) {
        temp_dir = root_dir / (L".easy_migrate_tmp_" + std::to_wstring(GetCurrentProcessId()));
    } else {
        temp_dir = clean_out;
        temp_dir += L".tmp." + std::to_wstring(GetCurrentProcessId());
    }
    ec.clear();
    if (fs::exists(temp_dir, ec) || ec) {
        return std::unexpected("临时输出目录已存在：" + utf8(temp_dir));
    }
    if (!CreateDirectoryW(temp_dir.c_str(), nullptr)) {
        return std::unexpected("无法创建临时输出目录：" + utf8(temp_dir));
    }

    struct TempCleanup {
        fs::path dir;
        bool armed = true;
        ~TempCleanup() {
            if (armed) {
                std::error_code ignore;
                fs::remove_all(dir, ignore);
            }
        }
    } cleanup{temp_dir, true};

    const fs::path temp_src = colocated ? (temp_dir / easy_lang::utf8_to_fs_path(src_rel)) : fs::path{};
    if (colocated) {
        ec.clear();
        fs::create_directories(temp_src, ec);
        if (ec) {
            return std::unexpected("无法创建临时源码目录：" + utf8(temp_src));
        }
    }

    std::sort(collector.files.begin(), collector.files.end(),
              [](const EmittedFile& a, const EmittedFile& b) { return a.rel_path < b.rel_path; });
    std::sort(collector.ui_files.begin(), collector.ui_files.end());
    std::sort(collector.sidecar_blobs.begin(), collector.sidecar_blobs.end());
    std::sort(collector.assets.begin(), collector.assets.end());

    for (const auto& f : collector.files) {
        const fs::path dst = temp_dir / easy_lang::utf8_to_fs_path(f.rel_path);
        if (auto r = write_file_bytes(dst, {f.bytes.data(), f.bytes.size()}); !r) {
            return std::unexpected(r.error());
        }
    }

    // Round-trip verify *.eproj before publishing.
    const fs::path temp_manifest = temp_dir / easy_lang::utf8_to_fs_path(manifest_filename);
    easy_lang::EzManifest verified_manifest;
    std::string m_err;
    if (!easy_lang::load_ez_manifest_file(temp_manifest, verified_manifest, &m_err)) {
        return std::unexpected("生成的 " + manifest_filename + " 未通过校验：" + m_err);
    }
    if (verified_manifest.effective_source_dir() != collector.src_dir ||
        verified_manifest.effective_forms_dir() != collector.forms_dir ||
        verified_manifest.effective_assets_dir() != collector.assets_dir) {
        return std::unexpected("生成的 " + manifest_filename + " 目录配置校验不一致。");
    }

    if (colocated) {
        std::error_code chk_ec;
        if (!fs::is_directory(temp_src, chk_ec) || chk_ec ||
            !fs::is_regular_file(temp_manifest, chk_ec) || chk_ec) {
            return std::unexpected("临时输出校验失败，缺少工程文件或源码目录。");
        }
        if (!MoveFileW(temp_src.c_str(), final_src_dir.c_str())) {
            return std::unexpected("无法提交源码目录，已有路径不会被覆盖：" + utf8(final_src_dir));
        }
        if (!MoveFileW(temp_manifest.c_str(), manifest_path.c_str())) {
            if (!MoveFileW(final_src_dir.c_str(), temp_src.c_str())) {
                std::error_code rb_ec;
                fs::remove_all(final_src_dir, rb_ec);
            }
            return std::unexpected("无法提交工程文件，已有路径不会被覆盖：" + utf8(manifest_path));
        }
        std::error_code rm_ec;
        fs::remove_all(temp_dir, rm_ec);
        cleanup.armed = false;
    } else {
        if (!MoveFileW(temp_dir.c_str(), clean_out.c_str())) {
            return std::unexpected("无法提交输出目录，已有路径不会被覆盖：" + utf8(clean_out));
        }
        cleanup.armed = false;
    }

    EzExportSummary summary;
    summary.manifest_path = manifest_path;
    summary.files.reserve(collector.files.size());
    for (const auto& f : collector.files) summary.files.push_back(f.rel_path);
    summary.ui_files = std::move(collector.ui_files);
    summary.sidecar_blobs = std::move(collector.sidecar_blobs);
    summary.assets = std::move(collector.assets);

    if (report) {
        mut_obj_set_str(report->doc.get(), report->root, "output", easy_lang::fs_path_to_utf8(summary.manifest_path));
        report->put(report->root, "projectFormat", "easy");
        yyjson_mut_obj_add_bool(report->doc.get(), report->root, "upgradedFromLegacy", opts.upgraded_from_legacy);
        report->put(report->root, "fileCount", summary.files.size());
        report->put(report->root, "uiFileCount", summary.ui_files.size());
        report->put(report->root, "sidecarBlobCount", summary.sidecar_blobs.size());
        report->put(report->root, "assetCount", summary.assets.size());
        auto add_str_array = [&](const char* key, const std::vector<std::string>& list) {
            auto* arr = report->array(key);
            for (const auto& s : list) {
                yyjson_mut_arr_add_strncpy(report->doc.get(), arr, s.data(), s.size());
            }
        };
        add_str_array("files", summary.files);
        add_str_array("uiFiles", summary.ui_files);
        add_str_array("sidecarBlobs", summary.sidecar_blobs);
        add_str_array("assets", summary.assets);
    }

    return summary;
}

} // namespace migrate
