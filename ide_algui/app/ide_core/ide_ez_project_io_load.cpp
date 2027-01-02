#include "ide_ez_project_io_internal.hpp"

#include "../platform/ec_platform_cpp.h"
#include "ide_code_compiler_internal.hpp"
#include "ide_text_utils.hpp"
#include "ide_universal_symbols.hpp"

#include <easy_lang/ez_compiler.hpp>
#include <edk/ids.hpp>
#include <edk/runtime_identity.hpp>
#include <eobjparse/program/statement.hpp>
#include <eobjparse/universal_controls.hpp>

#include <algorithm>
#include <unordered_map>

namespace easycore_ide::core {

namespace {

namespace fs = std::filesystem;

std::string format_commit_diag_err(const CodeCommitResult& res) {
    if (res.diagnostics.empty()) return "未知编译错误";
    std::string out;
    for (size_t i = 0; i < res.diagnostics.size() && i < 4u; ++i) {
        if (i > 0) out += "; ";
        const auto& d = res.diagnostics[i];
        out += "行 " + std::to_string(d.line) + " [" + d.code + "] " + d.message;
    }
    return out;
}

std::string format_ez_load_diag_err(const std::vector<easy_lang::EzDiagnostic>& diags) {
    std::string out;
    size_t emitted = 0u;
    for (const auto& d : diags) {
        if (!d.is_error) continue;
        if (emitted >= 4u) break;
        if (emitted > 0u) out += "; ";
        if (!d.location.file.empty()) {
            out += d.location.file;
            if (d.location.line > 0u) {
                out += ":" + std::to_string(d.location.line);
            }
            out += " ";
        }
        if (!d.code.empty()) {
            out += "[" + d.code + "] ";
        }
        out += d.message;
        ++emitted;
    }
    if (out.empty() && !diags.empty()) {
        out = diags.front().message;
    }
    return out.empty() ? std::string("加载 .ez 工程失败") : out;
}

} // namespace

using namespace ez_io_detail;

bool load_project_from_ez_dir(
    const fs::path& dir_or_eproj,
    const SdkMetadataIndex& sdk,
    IdeProjectDoc& out_doc,
    easy_lang::EzWorkspaceState* out_ws,
    std::string& out_err,
    StatementPolicy stmt_policy) {
    out_err.clear();
    if (out_ws) *out_ws = easy_lang::EzWorkspaceState{};

    const fs::path resolved_manifest = resolve_ez_manifest_path(dir_or_eproj);
    const fs::path load_target = !resolved_manifest.empty() ? resolved_manifest : dir_or_eproj;

    bool is_mobile_manifest = false;
    if (!resolved_manifest.empty()) {
        easy_lang::EzManifest probe_mf;
        if (easy_lang::load_ez_manifest_file(resolved_manifest, probe_mf) &&
            eobjparse::sections::IsMobileNativeTarget(probe_mf.target)) {
            is_mobile_manifest = true;
        }
    }
    const StatementPolicy effective_stmt_policy =
        is_mobile_manifest ? StatementPolicy::PreservePending : stmt_policy;

    easy_lang::EzCompileLoadOptions opts;
    opts.require_manifest = true;
    opts.auto_inject_ui_providers = true;
    opts.strict_win32_blobs = true;
    opts.strict_assets = true;
    opts.skip_statement_bodies = true;
    opts.lenient_unknown_types = (effective_stmt_policy == StatementPolicy::PreservePending);

    opts.enrich_library = [&sdk](size_t slot, eobjparse::sections::LibraryDescriptor& desc) {
        if (slot == 0u) {
            desc.name = "Easy Runtime";
            if (const auto* s0 = sdk.find_library_info(0u)) {
                if (edk::runtime::from_guid(s0->guid) == edk::runtime::CoreKind::Ert) {
                    if (!s0->name.empty()) desc.name = s0->name;
                    desc.major = static_cast<uint32_t>(std::max<int32_t>(0, s0->major_ver));
                    desc.minor = static_cast<uint32_t>(std::max<int32_t>(0, s0->minor_ver));
                }
            }
            return;
        }
        const std::string want = normalize_lib_stem(desc.file);
        if (want.empty()) return;
        for (const auto& [sdk_slot, info] : sdk.library_infos()) {
            (void)sdk_slot;
            if (normalize_lib_stem(info.file_stem) == want) {
                if (desc.guid.empty() && !info.guid.empty()) desc.guid = info.guid;
                if (!info.name.empty()) desc.name = info.name;
                if (desc.major == 0u && desc.minor == 0u) {
                    desc.major = static_cast<uint32_t>(std::max<int32_t>(0, info.major_ver));
                    desc.minor = static_cast<uint32_t>(std::max<int32_t>(0, info.minor_ver));
                }
                break;
            }
        }
    };

    opts.resolve_external_type = [&sdk](const eobjparse::Project& proj, std::string_view type_name) -> uint32_t {
        return resolve_dsl_type_for_project(proj, sdk, type_name);
    };

    bool any_module_resolved = false;
    opts.resolve_module_path = [&any_module_resolved](const fs::path& root_dir, std::string_view recorded) -> fs::path {
        const std::string resolved = resolve_module_reference_path_cached(recorded, fs_path_to_utf8(root_dir));
        if (!resolved.empty()) any_module_resolved = true;
        return resolved.empty() ? fs::path{} : utf8_to_fs_path(resolved);
    };

    easy_lang::EzCompileLoadResult loaded;
    if (!easy_lang::load_ez_project_for_compile(load_target, loaded, opts)) {
        out_err = format_ez_load_diag_err(loaded.diagnostics);
        return false;
    }
    if (!loaded.diagnostics.empty()) {
        out_err = format_ez_load_diag_err(loaded.diagnostics);
    }

    const fs::path manifest_path = !loaded.manifest_path.empty() ? loaded.manifest_path : resolved_manifest;
    const std::string manifest_utf8 = fs_path_to_utf8(manifest_path);
    if (out_ws) {
        fs::path ws_path;
        if (loaded.scan.has_workspace && !loaded.scan.workspace_rel_path.empty()) {
            ws_path = loaded.root_dir / utf8_to_fs_path(loaded.scan.workspace_rel_path);
        } else if (!manifest_path.empty()) {
            ws_path = easy_lang::workspace_file_for_eproj(manifest_path);
        }
        std::error_code ws_ec;
        if (!ws_path.empty() && fs::is_regular_file(ws_path, ws_ec) && !ws_ec) {
            std::string ws_err;
            (void)easy_lang::load_ez_workspace_state_file(ws_path, *out_ws, &ws_err);
        }
    }

    eobjparse::Project proj = std::move(loaded.project);
    proj.resource.present = true;
    sync_library_requirements(proj);

    // Sync AlGUI forms so layout-declared controls bind to live SDK type IDs before compiling assembly code.
    bool resynced_universal_form = false;
    for (size_t fi = 0; fi < proj.resource.forms.size(); ++fi) {
        if (eobjparse::universal::is_form(proj.resource.forms[fi])) {
            (void)sync_universal_form(proj, fi, sdk);
            resynced_universal_form = true;
        }
    }

    // Compile each user assembly body via IDE's statement compiler (preserving comments, blank lines,
    // StatementPolicy, .属性 validation, and PackageInfo).
    // 先将用户程序集源码按 assembly.id 建索引，再把 PASS 1.5 的部分模块类型桩升级为完整模块桩
    // （含公开子程序/类方法/全局变量/DLL/常量），避免数组下标漂移且让后续语句编译直接拿到完整模块签名。
    std::unordered_map<uint32_t, std::string> asm_sources_by_id;
    const size_t initial_asm_count = std::min(proj.program.assemblies.size(), loaded.assembly_sources.size());
    for (size_t i = 0; i < initial_asm_count; ++i) {
        if (!loaded.assembly_sources[i].empty()) {
            asm_sources_by_id.emplace(proj.program.assemblies[i].id, loaded.assembly_sources[i]);
        }
    }
    if (!proj.moduleRecords.modules.empty() && any_module_resolved) {
        sync_missing_module_stubs(proj, fs_path_to_utf8(loaded.root_dir), {}, /*force_upgrade_partial=*/true);
    }

    // 惰性暂存辅助：PreservePending 交互式打开大工程时，除首个用户程序集立即编译外，其余程序集直接把
    // 原始语句行按 0x6A/kPendingText/0x40 暂存进 handler 语句流（O(行数)，跳过全量语法与符号编译），
    // 打开对应代码页可直接无损展示源码，在编辑/保存/构建时再按需实体化编译。
    auto stage_deferred_assembly_source = [&](size_t asm_index, std::string_view src_utf8) -> bool {
        if (asm_index >= proj.program.assemblies.size()) return false;
        auto& a = proj.program.assemblies[asm_index];
        for (const auto& f : proj.resource.forms) {
            if (eobjparse::universal::is_form(f) &&
                (f.record.assemblyId == a.id ||
                 (!f.name.empty() && a.name == "窗口程序集_" + f.name))) {
                return false;
            }
        }

        auto is_decl_kw = [](std::string_view trimmed, std::string_view kw) -> bool {
            if (!trimmed.starts_with(kw)) return false;
            if (trimmed.size() == kw.size()) return true;
            const unsigned char next = static_cast<unsigned char>(trimmed[kw.size()]);
            return next <= 0x20u || next == ',';
        };

        struct StagedSub {
            std::string name;
            std::vector<std::string_view> body_lines;
            bool body_started = false;
        };
        std::vector<std::string_view> lines;
        detail::split_lines(src_utf8, lines);
        std::vector<StagedSub> staged_subs;
        for (std::string_view raw : lines) {
            const std::string_view trimmed = trim_sv(raw);
            if (is_decl_kw(trimmed, ".包名") || is_decl_kw(trimmed, ".布局")) {
                return false;
            }
            if (is_decl_kw(trimmed, ".子程序")) {
                std::string_view rest = trim_sv(trimmed.substr(std::string_view(".子程序").size()));
                if (rest.find("，") != std::string_view::npos) return false;
                const size_t comma = rest.find(',');
                if (comma != std::string_view::npos) rest = rest.substr(0, comma);
                StagedSub sub;
                sub.name = std::string(trim_sv(rest));
                staged_subs.push_back(std::move(sub));
                continue;
            }
            if (staged_subs.empty()) continue;
            auto& sub = staged_subs.back();
            if (is_decl_kw(trimmed, ".参数") || is_decl_kw(trimmed, ".局部变量") ||
                is_decl_kw(trimmed, ".属性")) {
                if (sub.body_started) return false;
                continue;
            }
            if (!sub.body_started && trimmed.empty()) continue;
            sub.body_started = true;
            sub.body_lines.push_back(raw);
        }

        std::vector<eobjparse::sections::Handler*> asm_handlers;
        for (auto& h : proj.program.handlers) {
            if (h.assembly == a.id) asm_handlers.push_back(&h);
        }
        if (staged_subs.size() != asm_handlers.size()) return false;
        for (size_t k = 0; k < staged_subs.size(); ++k) {
            if (staged_subs[k].name != asm_handlers[k]->name) return false;
        }

        const auto charset = proj.Charset();
        std::vector<eobjparse::sections::HandlerCode> next_codes;
        next_codes.resize(asm_handlers.size());
        std::vector<uint8_t> stream;
        for (size_t k = 0; k < staged_subs.size(); ++k) {
            auto& blines = staged_subs[k].body_lines;
            while (!blines.empty() && trim_sv(blines.back()).empty()) {
                blines.pop_back();
            }
            stream.clear();
            stream.reserve(blines.size() * 48u + 32u);
            if (blines.empty()) {
                detail::push_call_header(stream, 0x6Au, 0u,
                                         eobjparse::program::CallLibrary::kPendingText,
                                         1u, {}, {}, charset);
                stream.push_back(0x36u);
                stream.push_back(0x01u);
            } else {
                for (std::string_view ln : blines) {
                    if (trim_sv(ln).empty()) {
                        detail::push_call_header(stream, 0x6Au, 0u,
                                                 eobjparse::program::CallLibrary::kPendingText,
                                                 1u, {}, {}, charset);
                    } else {
                        detail::push_call_header(stream, 0x6Au, 0u,
                                                 eobjparse::program::CallLibrary::kPendingText,
                                                 0x40u, ln, {}, charset);
                    }
                    stream.push_back(0x36u);
                    stream.push_back(0x01u);
                }
            }
            next_codes[k].statements.assign(stream.data(), stream.size());
            if (!eobjparse::program::ReindexHandlerBlocks(next_codes[k])) {
                return false;
            }
        }

        for (size_t k = 0; k < asm_handlers.size(); ++k) {
            auto& h = *asm_handlers[k];
            h.code = std::move(next_codes[k]);
            detail::sync_handler_tables(h, charset);
        }
        if (a.members.empty() && !asm_handlers.empty()) {
            a.members.reserve(asm_handlers.size());
            for (const auto* hp : asm_handlers) a.members.push_back(hp->id);
        }
        a.variableCount = static_cast<uint32_t>(a.variableList.size());
        a.variablesRaw = eobjparse::sections::EncodeVariables(a.variableList, charset, false);
        return true;
    };

    clear_deferred_ez_project(manifest_utf8);
    clear_mobile_preambles(manifest_utf8);
    const bool is_mobile_native = eobjparse::sections::IsMobileNativeTarget(proj.systemInfo.target);
    const StatementPolicy asm_stmt_policy =
        is_mobile_native ? StatementPolicy::PreservePending : effective_stmt_policy;
    bool compiled_first_user_asm = false;
    for (size_t i = 0; i < proj.program.assemblies.size(); ++i) {
        const auto sit = asm_sources_by_id.find(proj.program.assemblies[i].id);
        if (sit == asm_sources_by_id.end() || sit->second.empty()) continue;
        if (is_mobile_native) {
            std::string pre = extract_mobile_preamble(sit->second);
            if (!pre.empty()) {
                store_mobile_preamble(manifest_utf8, proj.program.assemblies[i].id, std::move(pre));
            }
        }
        if (asm_stmt_policy == StatementPolicy::PreservePending && compiled_first_user_asm) {
            if (stage_deferred_assembly_source(i, sit->second)) {
                register_deferred_ez_assembly(manifest_utf8, proj.program.assemblies[i].id);
                continue;
            }
        }
        CodeCommitResult ares;
        if (!commit_assembly_source(
                proj, i, ensure_version_header(sit->second), sdk, ares, asm_stmt_policy)) {
            std::string rel_label = proj.program.assemblies[i].name;
            if (auto it = loaded.assembly_rel_paths.find(proj.program.assemblies[i].id);
                it != loaded.assembly_rel_paths.end() && !it->second.empty()) {
                rel_label = it->second;
            }
            out_err = "编译 " + rel_label + " 失败: " + format_commit_diag_err(ares);
            return false;
        }
        compiled_first_user_asm = true;
    }

    // Ensure form rawUnitTable & rawPayload remain byte-valid after sync_universal_form.
    if (proj.resource.present && !proj.resource.forms.empty() && resynced_universal_form) {
        for (auto& f : proj.resource.forms) {
            for (auto& u : f.units) {
                if (u.cursorData.empty()) u.cursorData.resize(4u);
            }
            if (f.itemOrder.empty()) {
                for (size_t u_idx = 0; u_idx < f.units.size(); ++u_idx) {
                    f.itemOrder.push_back(eobjparse::sections::FormItemRef{false, u_idx});
                }
                for (size_t m_idx = 0; m_idx < f.menus.size(); ++m_idx) {
                    f.itemOrder.push_back(eobjparse::sections::FormItemRef{true, m_idx});
                }
            }
        }
        eobjparse::sections::WriteResourceOptions ropt;
        ropt.rebuildConstantValues = false;
        const auto res_bytes = eobjparse::sections::WriteProgramResource(
            proj.resource, eobjparse::text::Charset::Utf8, ropt);
        if (auto reparsed = eobjparse::sections::ReadProgramResource(
                res_bytes, eobjparse::text::Charset::Utf8)) {
            proj.resource = std::move(*reparsed);
        }
    }

    // Re-bind mainMethod entry point in case commit_assembly_source rebuilt handler records.
    auto find_handler_by_name = [&](std::string_view name) -> uint32_t {
        if (name.empty()) return 0u;
        for (const auto& h : proj.program.handlers) {
            if (h.name == name) {
                const auto* owner_asm = proj.program.FindAssembly(h.assembly);
                if (is_imported_module_handler(proj, h, owner_asm)) continue;
                if (!owner_asm || !owner_asm->IsClass()) return h.id;
            }
        }
        return 0u;
    };
    proj.program.mainMethod = find_handler_by_name(loaded.manifest.entry.subprogram);
    if (proj.program.mainMethod == 0u) {
        proj.program.mainMethod = find_handler_by_name("_启动子程序");
    }

    out_doc = IdeProjectDoc{};
    out_doc.raw = std::move(proj);
    out_doc.project_format = ProjectFormat::EzDir;
    out_doc.path_utf8 = manifest_utf8;
    out_doc.file_sha256 = ec::platform::sha256_file_hex(out_doc.path_utf8);
    out_doc.source_charset = eobjparse::text::Charset::Utf8;
    out_doc.loaded = true;
    out_doc.dirty = false;

    // 移动原生工程：自动扫描 <sourceDir>/*.ui.ez 载入各页面声明，并补齐配对 Form 记录供手机可视化设计器直接打开
    if (eobjparse::sections::IsMobileNativeTarget(out_doc.raw.systemInfo.target)) {
        const fs::path src_dir = loaded.root_dir /
            utf8_to_fs_path(loaded.manifest.effective_source_dir());
        std::vector<std::pair<std::string, std::string>> discovered_pages;
        std::error_code sec;
        if (fs::is_directory(src_dir, sec)) {
            for (const auto& entry : fs::directory_iterator(src_dir, sec)) {
                if (!entry.is_regular_file(sec)) continue;
                const std::string fname = fs_path_to_utf8(entry.path().filename());
                const std::string fname_low = to_lower_ascii(fname);
                constexpr std::string_view kUiExt = ".ui.ez";
                if (fname_low.size() <= kUiExt.size() || !fname_low.ends_with(kUiExt)) continue;
                const std::string stem = fname.substr(0, fname.size() - kUiExt.size());
                std::string ui_text;
                if (read_text_file_utf8_ez(entry.path(), ui_text)) {
                    discovered_pages.emplace_back(stem, std::move(ui_text));
                }
            }
        }
        std::sort(discovered_pages.begin(), discovered_pages.end(),
                  [](const auto& a, const auto& b) {
                      if (a.first == "主页面" && b.first != "主页面") return true;
                      if (b.first == "主页面" && a.first != "主页面") return false;
                      return a.first < b.first;
                  });
        uint32_t next_fid = 0x52010001u;
        uint32_t next_unit_id = 0x16010001u;
        for (const auto& f : out_doc.raw.resource.forms) {
            if (edk::ids::AllType(f.id) == edk::ids::kKindForm && f.id >= next_fid) {
                next_fid = f.id + 1u;
            }
            for (const auto& u : f.units) {
                if (edk::ids::AllType(u.id) == edk::ids::kKindFormUnit && u.id >= next_unit_id) {
                    next_unit_id = u.id + 1u;
                }
            }
        }
        for (auto& [stem, ui_text] : discovered_pages) {
            out_doc.mobile_page_uis[stem] = ui_text;
            bool exists = false;
            for (const auto& f : out_doc.raw.resource.forms) {
                if (f.name == stem) { exists = true; break; }
            }
            if (!exists) {
                eobjparse::sections::Form form;
                form.id = next_fid++;
                form.name = stem;
                form.remark = "移动原生页面（@后端: mobile）";
                for (auto& a : out_doc.raw.program.assemblies) {
                    if (a.name == stem || a.name == ("窗口程序集_" + stem)) {
                        form.record.assemblyId = a.id;
                        a.owner = form.id;
                        break;
                    }
                }
                eobjparse::sections::FormUnit root;
                root.id = next_unit_id++;
                root.dataType = eobjparse::universal::kMobilePageDataType;
                root.name = stem;
                root.width = 390;
                root.height = 844;
                root.flags = 1u;
                root.tabIndex = -1;
                root.complete = true;
                const uint32_t allocated_floor =
                    std::max(edk::ids::Low24(form.id), edk::ids::Low24(root.id));
                if (allocated_floor >= edk::ids::Low24(out_doc.raw.program.allocatedId)) {
                    out_doc.raw.program.allocatedId = allocated_floor + 1u;
                }
                form.units.push_back(std::move(root));
                out_doc.raw.resource.forms.push_back(std::move(form));
            }
        }
    }
    return true;
}

} // namespace easycore_ide::core
