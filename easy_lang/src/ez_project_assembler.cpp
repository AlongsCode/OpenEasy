#include "ez_compiler_internal.hpp"

#include "easy_lang/ui_dsl.hpp"

#include "edk/abi.hpp"
#include "edk/form_layout.hpp"
#include "eobjparse/archive/loader.hpp"
#include "eobjparse/library_identity.hpp"
#include "eobjparse/text.hpp"
#include "eobjparse/universal_controls.hpp"

#include <algorithm>
#include <functional>
#include <memory>
#include <optional>
#include <unordered_set>

namespace easy_lang::ez_detail {

namespace {

bool is_core_manifest_ref(const EzLibraryRef& ref) {
    const std::string low = to_lower_ascii(strip_lib_stem(ref.stem));
    return low == "ert" || low == "krnln" || low == "krnl" ||
           (!ref.guid.empty() &&
            (same_guid(ref.guid, edk::abi::kErtLibraryGuid) ||
             same_guid(ref.guid, edk::abi::kCoreLibraryGuid)));
}

} // namespace

// ----------------------------------------------------------------------------
// EzLoadContext Library & Form Pairing Helpers
// ----------------------------------------------------------------------------

bool EzLoadContext::has_lib_stem(std::string_view stem) const {
    const std::string want = to_lower_ascii(strip_lib_stem(stem));
    if (want.empty()) return false;
    for (const auto& l : out.project.program.libraries) {
        if (to_lower_ascii(strip_lib_stem(l.file)) == want) return true;
    }
    return false;
}

bool EzLoadContext::has_lib_guid(std::string_view guid) const {
    if (guid.empty()) return false;
    for (const auto& l : out.project.program.libraries) {
        if (!l.guid.empty() && same_guid(l.guid, guid)) return true;
    }
    return false;
}

void EzLoadContext::finalize_and_push_lib(eobjparse::sections::LibraryDescriptor desc) {
    auto& proj = out.project;
    const size_t slot = proj.program.libraries.size();
    if (opts.enrich_library) {
        opts.enrich_library(slot, desc);
    }
    const std::string low = to_lower_ascii(strip_lib_stem(desc.file));
    if (desc.guid.empty()) {
        if (low == "algui") {
            desc.guid = edk::abi::kAlGuiLibraryGuid;
            if (desc.name.empty() || to_lower_ascii(desc.name) == "algui") {
                desc.name = "AlGUI 全平台界面支持库";
            }
            if (desc.major == 0 && desc.minor == 0) desc.major = 1;
        } else if (low == "win32") {
            desc.guid = edk::abi::kWin32LibraryGuid;
            if (desc.name.empty() || to_lower_ascii(desc.name) == "win32") {
                desc.name = "Win32 传统窗口支持库";
            }
            if (desc.major == 0 && desc.minor == 0) desc.major = 1;
        }
    }
    desc.wellFormed = true;
    desc.raw = eobjparse::sections::FormatLibraryDescriptor(desc);
    proj.program.libraries.push_back(std::move(desc));
}

void EzLoadContext::sync_lib_reqs() {
    auto& proj = out.project;
    proj.program.libraryRequirements.assign(proj.program.libraries.size(), {});
    proj.program.libraryRequirementsValid = true;
    const auto req_blobs =
        eobjparse::sections::EncodeLibraryRequirements(proj.program.libraryRequirements);
    proj.program.libMinCmdCountsRaw = req_blobs.commandCounts;
    proj.program.libMinTypeCountsRaw = req_blobs.typeCounts;
    proj.program.libMinConstCountsRaw = req_blobs.constantCounts;
}

void EzLoadContext::pair_window_assembly_with_form(eobjparse::sections::Assembly& a,
                                                   const std::string& rel) {
    if (!a.IsWindow()) return;
    std::optional<size_t> matched_form;
    if (auto ait = form_index_by_asm.find(a.name); ait != form_index_by_asm.end()) {
        matched_form = ait->second;
    } else {
        const std::string form_stem = strip_window_assembly_prefix(a.name);
        if (auto fit = form_index_by_name.find(form_stem); fit != form_index_by_name.end()) {
            matched_form = fit->second;
        } else {
            const std::string file_stem_low = to_lower_ascii(ez_file_stem(rel));
            if (auto sit = form_index_by_stem_lower.find(file_stem_low); sit != form_index_by_stem_lower.end()) {
                matched_form = sit->second;
            }
        }
    }
    if (matched_form) {
        out.project.resource.forms[*matched_form].record.assemblyId = a.id;
        a.owner = out.project.resource.forms[*matched_form].id;
    }
}

// ----------------------------------------------------------------------------
// Stage 1: Populate SystemInfo, UserInfo, CompileConditions, Libraries, Icon
// ----------------------------------------------------------------------------

void init_project_metadata_and_libraries(EzLoadContext& ctx) {
    auto& out = ctx.out;
    auto& proj = out.project;
    out.source_map.project_root = ".";

    proj.hasSystemInfo = true;
    proj.systemInfo.major = 5;
    proj.systemInfo.minor = 9;
    proj.systemInfo.sourceMajor = 5;
    proj.systemInfo.sourceMinor = 1;
    proj.systemInfo.charset = eobjparse::text::Charset::Utf8;
    proj.systemInfo.target = out.manifest.target;
    // Easy 文本目录 / Easy 工程（*.eproj）始终作为源码工程处理（即使 CompileTarget 为 WindowsModule/LinuxModule）。
    proj.systemInfo.fileType = eobjparse::sections::FileType::Source;

    proj.hasUserInfo = true;
    proj.userInfo.programName = out.manifest.name;
    proj.userInfo.programDescription = !out.manifest.metadata.description.empty()
                                           ? out.manifest.metadata.description
                                           : out.manifest.metadata.remark;
    proj.userInfo.author = out.manifest.metadata.author;
    proj.userInfo.email = out.manifest.metadata.email;
    proj.userInfo.homepage = out.manifest.metadata.homepage;
    proj.userInfo.copyright = out.manifest.metadata.copyright;
    proj.userInfo.major = out.manifest.version.major;
    proj.userInfo.minor = out.manifest.version.minor;
    proj.userInfo.build = out.manifest.version.build;
    proj.userInfo.revision = out.manifest.version.revision;

    proj.hasProgram = true;
    proj.program.debugCommand = out.manifest.metadata.debug_args;

    if (out.manifest.metadata.icon.starts_with("@file:")) {
        const std::string icon_rel = normalize_posix_path(out.manifest.metadata.icon.substr(6));
        if (is_safe_project_rel_path(icon_rel)) {
            std::string icon_err;
            (void)read_binary_file(ctx.root_dir / utf8_to_fs_path(icon_rel), proj.program.programIcon, &icon_err);
        }
    }

    // Core slot 0 MUST be ERT with valid GUID & major=1 so easycl::project::RuntimeError passes!
    const EzLibraryRef* explicit_ert = nullptr;
    for (const auto& lib : out.manifest.libraries) {
        if (is_core_manifest_ref(lib)) {
            explicit_ert = &lib;
            break;
        }
    }
    {
        eobjparse::sections::LibraryDescriptor core_desc;
        core_desc.file = "ert";
        core_desc.guid = (explicit_ert && !explicit_ert->guid.empty() &&
                          !same_guid(explicit_ert->guid, edk::abi::kCoreLibraryGuid))
                             ? explicit_ert->guid
                             : std::string(edk::abi::kErtLibraryGuid);
        core_desc.major = 1;
        core_desc.minor = 0;
        core_desc.name = "系统核心支持库";
        core_desc.wellFormed = true;
        if (ctx.opts.enrich_library) {
            ctx.opts.enrich_library(0u, core_desc);
        }
        if (explicit_ert && !explicit_ert->min_version.empty()) {
            EzVersion lv{0, 0, 0, 0};
            if (parse_version_string(explicit_ert->min_version, lv) && (lv.major > 0 || lv.minor > 0)) {
                core_desc.major = lv.major;
                core_desc.minor = lv.minor;
            }
        }
        if (core_desc.guid.empty()) core_desc.guid = edk::abi::kErtLibraryGuid;
        core_desc.raw = eobjparse::sections::FormatLibraryDescriptor(core_desc);
        proj.program.libraries.push_back(std::move(core_desc));
    }

    for (const auto& lib : out.manifest.libraries) {
        if (is_core_manifest_ref(lib)) continue;
        const std::string clean_stem = strip_lib_stem(lib.stem);
        if (clean_stem.empty() && lib.guid.empty()) continue;
        if ((!clean_stem.empty() && ctx.has_lib_stem(clean_stem)) ||
            (!lib.guid.empty() && ctx.has_lib_guid(lib.guid))) {
            continue;
        }
        eobjparse::sections::LibraryDescriptor desc;
        desc.file = clean_stem;
        desc.guid = lib.guid;
        desc.name = clean_stem;
        if (!lib.min_version.empty()) {
            EzVersion lv{0, 0, 0, 0};
            if (parse_version_string(lib.min_version, lv)) {
                desc.major = lv.major;
                desc.minor = lv.minor;
            }
        }
        ctx.finalize_and_push_lib(std::move(desc));
    }
    ctx.sync_lib_reqs();

    if (!out.manifest.conditions.profiles.empty()) {
        proj.compileConditions.present = true;
        proj.compileConditions.activeIndex = -1;
        for (size_t i = 0; i < out.manifest.conditions.profiles.size(); ++i) {
            const auto& p = out.manifest.conditions.profiles[i];
            proj.compileConditions.labels.push_back(p.label);
            std::string joined;
            for (size_t j = 0; j < p.macros.size(); ++j) {
                if (j > 0) joined.push_back(',');
                joined += p.macros[j];
            }
            proj.compileConditions.macros.push_back(std::move(joined));
            if (!out.manifest.conditions.active.empty() && p.label == out.manifest.conditions.active) {
                proj.compileConditions.activeIndex = static_cast<int32_t>(i);
            }
        }
    }

    if (!out.manifest.modules.empty()) {
        proj.moduleRecords.present = true;
        for (const auto& mod : out.manifest.modules) {
            eobjparse::sections::ModuleRecord mr;
            if (!mod.alias.empty()) {
                mr.name = mod.alias;
            } else {
                const std::string stem = fs_path_to_utf8(utf8_to_fs_path(mod.path).stem());
                mr.name = stem.empty() ? mod.path : stem;
            }
            mr.path = mod.path;
            if (mod.re_export) {
                mr.version = 2u;
                mr.flags |= 1u;
                mr.hidden = true;
            }
            proj.moduleRecords.modules.push_back(std::move(mr));
        }
    }
}


// ----------------------------------------------------------------------------
// Stage 3: Pre-split lines & sort sources deterministically
//   0 = startup ordinary assembly (contains entry subprogram)
//   1 = other ordinary assemblies
//   2 = window assemblies
//   3 = class assemblies
//   4 = declaration tables (globals / datatypes / constants / externals)
// Tie-broken lexicographically by normalized POSIX relative path.
// ----------------------------------------------------------------------------

void sort_and_prepare_sources(EzLoadContext& ctx) {
    ctx.cached_lines.reserve(ctx.sources.size());

    const std::string entry_sub_hint =
        ctx.out.manifest.entry.subprogram.empty() ? std::string("_启动子程序") : ctx.out.manifest.entry.subprogram;

    std::vector<int> src_ranks(ctx.sources.size(), 4);
    ctx.src_norm_paths.resize(ctx.sources.size());
    for (size_t sidx = 0; sidx < ctx.sources.size(); ++sidx) {
        ctx.src_norm_paths[sidx] = normalize_posix_path(ctx.sources[sidx].rel_path);
        auto lines = split_source_lines(ctx.sources[sidx].content);
        const EzFileKind fkind = (ctx.sources[sidx].kind != EzFileKind::Unknown)
                                     ? ctx.sources[sidx].kind
                                     : classify_ez_file(ctx.src_norm_paths[sidx]);
        if (fkind == EzFileKind::Assembly || fkind == EzFileKind::WindowAssembly ||
            fkind == EzFileKind::Class) {
            bool explicit_cls = (fkind == EzFileKind::Class);
            bool is_win = (fkind == EzFileKind::WindowAssembly);
            bool has_entry_sub = false;
            for (const auto& ln : lines) {
                if (is_comment_line(ln.trimmed)) continue;
                if (const auto asm_hdr = parse_assembly_header_line(ln.trimmed)) {
                    if (asm_hdr->explicit_class) {
                        explicit_cls = true;
                    } else if (asm_hdr->name.starts_with("窗口程序集_")) {
                        is_win = true;
                    }
                } else if (const auto sub_hdr = parse_sub_header_line(ln.trimmed)) {
                    if (sub_hdr->name == entry_sub_hint) has_entry_sub = true;
                }
            }
            if (explicit_cls) src_ranks[sidx] = 3;
            else if (is_win) src_ranks[sidx] = 2;
            else if (has_entry_sub) src_ranks[sidx] = 0;
            else src_ranks[sidx] = 1;
        }
        ctx.cached_lines[sidx] = std::move(lines);
    }

    ctx.ordered_src.resize(ctx.sources.size());
    for (size_t i = 0; i < ctx.sources.size(); ++i) ctx.ordered_src[i] = i;
    std::sort(ctx.ordered_src.begin(), ctx.ordered_src.end(), [&](size_t a, size_t b) {
        if (src_ranks[a] != src_ranks[b]) return src_ranks[a] < src_ranks[b];
        return ctx.src_norm_paths[a] < ctx.src_norm_paths[b];
    });
}

// ----------------------------------------------------------------------------
// PASS 1.5: Register hidden signature stubs for referenced .ec modules
// so Pass 2 can resolve module public classes & data types (and easycl's
// AnalyzeModuleMerge / MergeModules can bind & rewrite them cleanly).
// ----------------------------------------------------------------------------

void register_ec_module_stubs(EzLoadContext& ctx) {
    auto& proj = ctx.out.project;
    if (proj.moduleRecords.modules.empty()) return;

    auto resolve_ec_file = [&](std::string_view recorded) -> std::filesystem::path {
        if (ctx.opts.resolve_module_path) {
            const auto resolved = ctx.opts.resolve_module_path(ctx.root_dir, recorded);
            std::error_code rec_ec;
            if (!resolved.empty() && std::filesystem::is_regular_file(resolved, rec_ec) && !rec_ec) {
                return resolved;
            }
        }
        if (recorded.empty()) return {};
        const bool installed = recorded.front() == '$';
        std::string bare(installed ? recorded.substr(1) : recorded);
        while (installed && !bare.empty() && (bare.front() == '/' || bare.front() == '\\')) {
            bare.erase(bare.begin());
        }
        if (bare.empty()) return {};
        const std::filesystem::path rec_path = utf8_to_fs_path(bare);
        const std::filesystem::path fname = rec_path.filename();
        std::vector<std::filesystem::path> cands;
        if (!installed && rec_path.is_absolute()) cands.push_back(rec_path);
        if (!fname.empty()) cands.push_back(ctx.root_dir / fname);
        if (!rec_path.is_absolute()) cands.push_back(ctx.root_dir / rec_path);
        if (!fname.empty() && ctx.root_dir.has_parent_path()) {
            cands.push_back(ctx.root_dir.parent_path() / fname);
        }
        for (const auto& cand : cands) {
            std::error_code rec_ec;
            if (!cand.empty() && std::filesystem::is_regular_file(cand, rec_ec) && !rec_ec) {
                return cand;
            }
        }
        return {};
    };

    auto resolve_mod_password = [&](std::string_view recorded,
                                    const std::filesystem::path& resolved,
                                    std::string_view mod_name) -> std::string_view {
        auto norm_key = [](std::string_view s) {
            while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
            while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
            if (!s.empty() && s.front() == '$') {
                s.remove_prefix(1);
                while (!s.empty() && (s.front() == '/' || s.front() == '\\')) s.remove_prefix(1);
            }
            std::string out(s);
            for (char& ch : out) {
                if (ch == '\\') ch = '/';
                else if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
            }
            return out;
        };
        if (!ctx.opts.module_passwords.empty()) {
            const std::string k_rec = norm_key(recorded);
            const std::string k_res = norm_key(fs_path_to_utf8(resolved));
            const std::string k_fn = norm_key(fs_path_to_utf8(resolved.filename()));
            const std::string k_stem = norm_key(fs_path_to_utf8(resolved.stem()));
            const std::string k_name = norm_key(mod_name);
            for (const auto& [k, v] : ctx.opts.module_passwords) {
                if (v.empty()) continue;
                const std::string nk = norm_key(k);
                if (nk.empty()) continue;
                if ((!k_rec.empty() && nk == k_rec) ||
                    (!k_res.empty() && nk == k_res) ||
                    (!k_fn.empty() && nk == k_fn) ||
                    (!k_stem.empty() && nk == k_stem) ||
                    (!k_name.empty() && nk == k_name)) {
                    return v;
                }
            }
        }
        return ctx.opts.module_password;
    };

    for (auto& mr : proj.moduleRecords.modules) {
        const auto ec_path = resolve_ec_file(mr.path);
        if (ec_path.empty()) continue;
        const std::string_view pw = resolve_mod_password(mr.path, ec_path, mr.name);
        auto loaded = eobjparse::archive::LoadArchiveFile(ec_path, pw);
        if (!loaded) continue;
        eobjparse::text::Charset mod_cs = eobjparse::text::Charset::Gbk;
        if (auto sys = eobjparse::sections::ReadSystemInfo(loaded->archive)) {
            mod_cs = sys->charset;
        }
        auto mod_prog = eobjparse::sections::ReadProgram(loaded->archive, mod_cs);
        if (!mod_prog) continue;
        if (auto saved = eobjparse::sections::ReadLostProgram(loaded->archive, mod_cs)) {
            for (auto& a : mod_prog->assemblies) {
                if (!a.name.empty()) continue;
                if (const auto* entry = saved->FindSavedName(a.id); entry && !entry->name.empty()) {
                    a.name = entry->name;
                }
            }
        }

        const bool has_aux2 = loaded->archive.Find(eobjparse::archive::SectionKind::AuxInfo2) != nullptr;
        std::unordered_map<std::string, uint32_t> cls_counts;
        for (const auto& a : mod_prog->assemblies) {
            if (a.IsClass() && !a.name.empty() && (!has_aux2 || a.IsPublicClass())) ++cls_counts[a.name];
        }
        std::unordered_map<std::string, uint32_t> dt_counts;
        for (const auto& dt : mod_prog->dataTypes) {
            if ((dt.flags & 1u) != 0u && !dt.name.empty()) ++dt_counts[dt.name];
        }

        std::unordered_map<uint32_t, uint32_t> mod_type_remap;
        std::unordered_map<uint16_t, uint16_t> mod_lib_remap;
        for (size_t ms = 0; ms < mod_prog->libraries.size(); ++ms) {
            const auto& mlib = mod_prog->libraries[ms];
            for (size_t hs = 0; hs < proj.program.libraries.size(); ++hs) {
                const auto& hlib = proj.program.libraries[hs];
                if (eobjparse::library_identity::same(mlib.file, mlib.guid, hlib.file, hlib.guid)) {
                    mod_lib_remap[static_cast<uint16_t>(ms)] = static_cast<uint16_t>(hs);
                    break;
                }
            }
        }

        const uint32_t cls_prefix = static_cast<uint32_t>(edk::ids::AssemblyKind::Class) << 24u;
        const uint32_t cls_start = ctx.next_seq;
        uint32_t cls_added = 0u;
        for (const auto& a : mod_prog->assemblies) {
            if (!a.IsClass() || a.name.empty()) continue;
            if (has_aux2 && !a.IsPublicClass()) continue;
            if (cls_counts[a.name] != 1u || ctx.user_type_ids.contains(a.name)) continue;
            eobjparse::sections::Assembly stub;
            stub.id = ctx.alloc_id(cls_prefix);
            stub.name = a.name;
            stub.classFlags = a.classFlags | 1u;
            ctx.user_type_ids[stub.name] = stub.id;
            ctx.class_ids[stub.name] = stub.id;
            mod_type_remap[a.id] = stub.id;
            proj.program.assemblies.push_back(std::move(stub));
            ++cls_added;
        }
        if (cls_added > 0u) {
            const eobjparse::sections::ModuleIdRange r{cls_prefix | (cls_start & edk::ids::kLow24Mask), cls_added};
            mr.ranges.push_back(r);
            mr.rawRanges.push_back(r);
        }

        const uint32_t dt_start = ctx.next_seq;
        uint32_t dt_added = 0u;
        std::vector<std::pair<size_t, size_t>> dt_stub_pairs;
        for (size_t dti = 0; dti < mod_prog->dataTypes.size(); ++dti) {
            const auto& dt = mod_prog->dataTypes[dti];
            if ((dt.flags & 1u) == 0u || dt.name.empty()) continue;
            if (dt_counts[dt.name] != 1u || ctx.user_type_ids.contains(dt.name)) continue;
            eobjparse::sections::DataType stub;
            stub.id = ctx.alloc_id(edk::ids::kKindDataType);
            stub.name = dt.name;
            stub.flags = dt.flags | 0x02u;
            ctx.user_type_ids[stub.name] = stub.id;
            mod_type_remap[dt.id] = stub.id;
            dt_stub_pairs.emplace_back(proj.program.dataTypes.size(), dti);
            proj.program.dataTypes.push_back(std::move(stub));
            ++dt_added;
        }
        if (dt_added > 0u) {
            const eobjparse::sections::ModuleIdRange r{edk::ids::kKindDataType | (dt_start & edk::ids::kLow24Mask), dt_added};
            mr.ranges.push_back(r);
            mr.rawRanges.push_back(r);
        }
        auto remap_mod_member_type = [&](uint32_t t) -> uint32_t {
            if (t == 0u || (t & 0x80000000u) != 0u) return t;
            if (const auto it = mod_type_remap.find(t); it != mod_type_remap.end()) {
                return it->second;
            }
            const uint32_t hi = (t >> 16u);
            if (hi > 0u && hi < 0x100u) {
                const uint16_t src_slot = static_cast<uint16_t>(hi - 1u);
                if (const auto it = mod_lib_remap.find(src_slot); it != mod_lib_remap.end()) {
                    return (static_cast<uint32_t>(it->second + 1u) << 16u) | (t & 0xFFFFu);
                }
            }
            return t;
        };
        for (const auto& [stub_idx, mod_dti] : dt_stub_pairs) {
            auto& stub = proj.program.dataTypes[stub_idx];
            const auto& src_dt = mod_prog->dataTypes[mod_dti];
            stub.memberList.reserve(src_dt.memberList.size());
            for (const auto& sm : src_dt.memberList) {
                eobjparse::sections::Variable m = sm;
                m.decoded = true;
                m.id = ctx.alloc_id(edk::ids::kScopeMember | edk::ids::kKindVariable);
                m.type = remap_mod_member_type(sm.type);
                stub.memberList.push_back(std::move(m));
            }
        }
        mr.idSpan = static_cast<std::size_t>(cls_added) + static_cast<std::size_t>(dt_added);
        if (const auto stamp = eobjparse::sections::ReadFileStamp(ec_path)) {
            mr.fileSizeLow = stamp->fileSizeLow;
            mr.lastWriteTimeLow = stamp->lastWriteTimeLow;
            mr.lastWriteTimeHigh = stamp->lastWriteTimeHigh;
        }
    }
}

// ----------------------------------------------------------------------------
// Stage 7: Finalize assembly_sources, PackageInfo, allocatedId, raw blocks,
//          mainMethod, and normalized ProgramResource round-trip.
// ----------------------------------------------------------------------------

void finalize_assembled_project(EzLoadContext& ctx) {
    auto& out = ctx.out;
    auto& proj = out.project;

    // Release string_view references into `sources[sidx].content` before moving out raw sources.
    ctx.cached_lines.clear();

    // Populate raw per-assembly UTF-8 sources aligned 1:1 with `proj.program.assemblies`
    // (`.ec` module stub assemblies remain empty strings).
    out.assembly_sources.assign(proj.program.assemblies.size(), std::string{});
    for (const auto& [sidx, asm_entries] : ctx.file_assemblies) {
        if (asm_entries.empty()) continue;
        if (asm_entries.size() == 1u) {
            const size_t aidx = asm_entries.front().first;
            if (aidx < out.assembly_sources.size()) {
                out.assembly_sources[aidx] = std::move(ctx.sources[sidx].content);
            }
        } else {
            const std::string_view full = strip_bom(ctx.sources[sidx].content);
            std::vector<size_t> line_starts;
            line_starts.push_back(0u);
            for (size_t pos = 0; pos < full.size(); ++pos) {
                if (full[pos] == '\n') line_starts.push_back(pos + 1u);
            }
            for (size_t k = 0; k < asm_entries.size(); ++k) {
                const size_t aidx = asm_entries[k].first;
                if (aidx >= out.assembly_sources.size()) continue;
                const uint32_t start_ln = asm_entries[k].second;
                const size_t start_off =
                    (start_ln >= 1u && static_cast<size_t>(start_ln - 1u) < line_starts.size())
                        ? line_starts[start_ln - 1u]
                        : 0u;
                size_t end_off = full.size();
                if (k + 1u < asm_entries.size()) {
                    const uint32_t next_ln = asm_entries[k + 1u].second;
                    if (next_ln >= 1u && static_cast<size_t>(next_ln - 1u) < line_starts.size()) {
                        end_off = line_starts[next_ln - 1u];
                    }
                }
                if (end_off >= start_off) {
                    const std::string_view slice = full.substr(start_off, end_off - start_off);
                    if (trim_sv(slice).starts_with(".版本")) {
                        out.assembly_sources[aidx] = std::string(slice);
                    } else {
                        out.assembly_sources[aidx] = ".版本 2\n\n" + std::string(slice);
                    }
                }
            }
        }
    }

    // Populate PackageInfo (0x0D) if any handler declared a package name.
    {
        bool any_pkg = false;
        for (const auto& pn : ctx.handler_pkg_names) {
            if (!pn.empty()) {
                any_pkg = true;
                break;
            }
        }
        if (any_pkg) {
            proj.packageInfo.present = true;
            proj.packageInfo.packageNames = std::move(ctx.handler_pkg_names);
            proj.packageInfo.packageNames.resize(proj.program.handlers.size());
        }
    }

    // Finalize allocatedId, counts, raw variable blocks, & entry mainMethod
    uint32_t max_low24 = 0u;
    auto bump_id = [&](uint32_t id) noexcept {
        const uint32_t low = edk::ids::Low24(id);
        if (low > max_low24) max_low24 = low;
    };
    for (const auto& a : proj.program.assemblies) {
        bump_id(a.id);
        for (const auto& v : a.variableList) bump_id(v.id);
    }
    for (const auto& h : proj.program.handlers) {
        bump_id(h.id);
        for (const auto& v : h.argumentVariables) bump_id(v.id);
        for (const auto& v : h.localVariables) bump_id(v.id);
    }
    for (const auto& g : proj.program.globals) bump_id(g.id);
    for (const auto& dt : proj.program.dataTypes) {
        bump_id(dt.id);
        for (const auto& m : dt.memberList) bump_id(m.id);
    }
    for (const auto& cmd : proj.program.dllCommands) {
        bump_id(cmd.id);
        for (const auto& p : cmd.parameterList) bump_id(p.id);
    }
    for (const auto& f : proj.resource.forms) {
        bump_id(f.id);
        for (const auto& u : f.units) bump_id(u.id);
        for (const auto& m : f.menus) bump_id(m.id);
    }
    for (const auto& c : proj.resource.constants) bump_id(c.id);

    const auto cs = proj.systemInfo.charset;
    proj.program.allocatedId = std::max<uint32_t>(ctx.next_seq, max_low24 + 1u);
    proj.program.storedGlobalVariableCount = static_cast<uint32_t>(proj.program.globals.size());
    proj.program.globalVariablesRaw = eobjparse::sections::EncodeVariables(proj.program.globals, cs, false);
    for (auto& a : proj.program.assemblies) {
        a.variableCount = static_cast<uint32_t>(a.variableList.size());
        a.variablesRaw = eobjparse::sections::EncodeVariables(a.variableList, cs, false);
    }
    for (auto& h : proj.program.handlers) {
        h.argumentCount = static_cast<uint32_t>(h.argumentVariables.size());
        h.argumentsRaw = eobjparse::sections::EncodeVariables(h.argumentVariables, cs, false);
        h.localCount = static_cast<uint32_t>(h.localVariables.size());
        h.localsRaw = eobjparse::sections::EncodeVariables(h.localVariables, cs, false);
    }
    for (auto& dt : proj.program.dataTypes) {
        dt.memberCount = static_cast<uint32_t>(dt.memberList.size());
        dt.membersRaw = eobjparse::sections::EncodeVariables(dt.memberList, cs, false);
    }
    for (auto& cmd : proj.program.dllCommands) {
        cmd.parameterCount = static_cast<uint32_t>(cmd.parameterList.size());
        cmd.parametersRaw = eobjparse::sections::EncodeVariables(cmd.parameterList, cs, false);
    }

    auto find_entry_handler = [&](std::string_view name) -> uint32_t {
        if (name.empty()) return 0u;
        for (const auto& h : proj.program.handlers) {
            if (h.name == name) {
                const auto* owner_asm = proj.program.FindAssembly(h.assembly);
                if (!owner_asm || !owner_asm->IsClass()) return h.id;
            }
        }
        return 0u;
    };
    proj.program.mainMethod = find_entry_handler(out.manifest.entry.subprogram);
    if (proj.program.mainMethod == 0u) {
        proj.program.mainMethod = find_entry_handler("_启动子程序");
    }

    if (proj.resource.present && (!proj.resource.forms.empty() || !proj.resource.constants.empty())) {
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
}

} // namespace easy_lang::ez_detail
