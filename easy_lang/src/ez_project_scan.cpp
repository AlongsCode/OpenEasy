#include "ez_project_internal.hpp"
#include "easy_lang/ui_dsl.hpp"

#include <algorithm>
#include <unordered_set>

namespace easy_lang {

namespace {

std::vector<std::pair<std::string, std::filesystem::path>> list_eproj_files_in_dir(
    const std::filesystem::path& dir) {
    std::vector<std::pair<std::string, std::filesystem::path>> out;
    std::error_code ec;
    if (dir.empty() || !std::filesystem::is_directory(dir, ec) || ec) {
        return out;
    }
    std::filesystem::directory_iterator it(
        dir, std::filesystem::directory_options::skip_permission_denied, ec);
    std::filesystem::directory_iterator end;
    if (ec) return out;
    for (; it != end; it.increment(ec)) {
        if (ec) {
            ec.clear();
            continue;
        }
        const auto& entry = *it;
        std::error_code entry_ec;
        if (!entry.is_regular_file(entry_ec) || entry_ec) continue;
        if (!is_eproj_path(entry.path())) continue;
        out.emplace_back(fs_path_to_utf8(entry.path().filename()), entry.path());
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
        return a.first < b.first;
    });
    return out;
}

} // namespace

// 1. Compound Suffix Classification & UTF-8 Path Helpers

EzFileKind classify_ez_file(std::string_view path) noexcept {
    using namespace ez_proj_detail;
    const size_t slash = path.find_last_of("/\\");
    const std::string_view name = (slash == std::string_view::npos) ? path : path.substr(slash + 1);
    if (ends_with_ci(name, ".cls.ez"))    return EzFileKind::Class;
    if (ends_with_ci(name, ".win.ez"))    return EzFileKind::WindowAssembly;
    if (ends_with_ci(name, ".global.ez")) return EzFileKind::Globals;
    if (ends_with_ci(name, ".type.ez"))   return EzFileKind::DataTypes;
    if (ends_with_ci(name, ".const.ez"))  return EzFileKind::Constants;
    if (ends_with_ci(name, ".extern.ez")) return EzFileKind::ExternalLibrary;
    if (ends_with_ci(name, ".ui.ez"))     return EzFileKind::UiDsl;
    if (ends_with_ci(name, ".ui.json"))   return EzFileKind::UiJson;
    if (ends_with_ci(name, ".ez"))        return EzFileKind::Assembly;
    return EzFileKind::Unknown;
}

std::string_view ez_file_kind_name(EzFileKind kind) noexcept {
    switch (kind) {
        case EzFileKind::Unknown:         return "Unknown";
        case EzFileKind::Assembly:        return "Assembly";
        case EzFileKind::Class:           return "Class";
        case EzFileKind::WindowAssembly:  return "WindowAssembly";
        case EzFileKind::Globals:         return "Globals";
        case EzFileKind::DataTypes:       return "DataTypes";
        case EzFileKind::Constants:       return "Constants";
        case EzFileKind::ExternalLibrary: return "ExternalLibrary";
        case EzFileKind::UiDsl:           return "UiDsl";
        case EzFileKind::UiJson:          return "UiJson";
    }
    return "Unknown";
}

std::string ez_file_stem(std::string_view path) {
    using namespace ez_proj_detail;
    const size_t slash = path.find_last_of("/\\");
    std::string_view name = (slash == std::string_view::npos) ? path : path.substr(slash + 1);
    static constexpr std::string_view kSuffixes[] = {
        ".global.ez", ".extern.ez", ".const.ez", ".ui.json",
        ".type.ez", ".cls.ez", ".win.ez", ".ui.ez", ".ez",
    };
    for (const std::string_view suf : kSuffixes) {
        if (ends_with_ci(name, suf)) {
            name.remove_suffix(suf.size());
            return std::string(name);
        }
    }
    const size_t dot = name.rfind('.');
    if (dot != std::string_view::npos) name = name.substr(0, dot);
    return std::string(name);
}

std::filesystem::path utf8_to_fs_path(std::string_view utf8) {
    return std::filesystem::path(
        std::u8string_view(reinterpret_cast<const char8_t*>(utf8.data()), utf8.size()));
}

std::string fs_path_to_utf8(const std::filesystem::path& path) {
    const auto u8 = path.generic_u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

// 2. Manifest & Workspace Path Resolution

bool is_eproj_path(const std::filesystem::path& path) noexcept {
    try {
        const std::string ext = fs_path_to_utf8(path.extension());
        return ext.size() == 6u && ez_proj_detail::ends_with_ci(ext, ".eproj");
    } catch (...) {
        return false;
    }
}

std::filesystem::path find_eproj_in_dir(const std::filesystem::path& dir) {
    const auto candidates = list_eproj_files_in_dir(dir);
    if (candidates.empty()) return {};

    std::filesystem::path name_dir = dir;
    if (!name_dir.empty() && name_dir.filename().empty()) {
        name_dir = name_dir.parent_path();
    }
    std::string dir_name = fs_path_to_utf8(name_dir.filename());
    if (dir_name == "." || dir_name == "..") {
        std::error_code abs_ec;
        std::filesystem::path abs_dir = std::filesystem::weakly_canonical(dir, abs_ec);
        if (!abs_ec && !abs_dir.empty()) {
            if (abs_dir.filename().empty()) abs_dir = abs_dir.parent_path();
            dir_name = fs_path_to_utf8(abs_dir.filename());
        }
    }

    if (!dir_name.empty()) {
        const std::string preferred = dir_name + ".eproj";
        for (const auto& [fname, fpath] : candidates) {
            if (fname == preferred) return fpath;
        }
        const std::string preferred_ci = ez_proj_detail::to_lower_ascii(preferred);
        for (const auto& [fname, fpath] : candidates) {
            if (ez_proj_detail::to_lower_ascii(fname) == preferred_ci) return fpath;
        }
    }
    return candidates.front().second;
}

std::filesystem::path resolve_eproj_manifest(const std::filesystem::path& path) {
    using namespace ez_proj_detail;

    if (path.empty()) return {};
    std::error_code ec;
    if (std::filesystem::is_directory(path, ec) && !ec) {
        return find_eproj_in_dir(path);
    }
    ec.clear();
    if (!std::filesystem::is_regular_file(path, ec) || ec) {
        return {};
    }
    if (is_eproj_path(path)) {
        return path;
    }
    if (classify_ez_file(fs_path_to_utf8(path)) == EzFileKind::Unknown) {
        return {};
    }

    std::filesystem::path work_path = path;
    if (work_path.is_relative()) {
        std::error_code abs_ec;
        const auto abs = std::filesystem::absolute(work_path, abs_ec);
        if (!abs_ec && !abs.empty()) {
            work_path = abs;
        }
    }

    std::filesystem::path cur = work_path.parent_path();
    for (int depth = 0; depth < 4 && !cur.empty(); ++depth) {
        const auto eprojs = list_eproj_files_in_dir(cur);
        if (!eprojs.empty()) {
            std::error_code rel_ec;
            const auto rel = std::filesystem::relative(work_path, cur, rel_ec);
            const std::string rel_utf8 =
                (!rel_ec && !rel.empty()) ? normalize_posix_path(fs_path_to_utf8(rel)) : std::string{};

            std::filesystem::path forms_match;
            if (!rel_utf8.empty()) {
                for (const auto& [fname, eproj_path] : eprojs) {
                    (void)fname;
                    EzManifest cand_m;
                    if (!load_ez_manifest_file(eproj_path, cand_m)) continue;
                    if (path_is_under_dir(rel_utf8, cand_m.effective_source_dir())) {
                        return eproj_path;
                    }
                    if (forms_match.empty() &&
                        path_is_under_dir(rel_utf8, cand_m.effective_forms_dir())) {
                        forms_match = eproj_path;
                    }
                }
            }
            if (!forms_match.empty()) {
                return forms_match;
            }
            if (eprojs.size() == 1u) {
                return eprojs.front().second;
            }
        }
        const std::filesystem::path parent = cur.parent_path();
        if (parent == cur) break;
        cur = parent;
    }
    return {};
}

std::filesystem::path workspace_file_for_eproj(const std::filesystem::path& manifest_path) {
    const std::filesystem::path parent = manifest_path.parent_path();
    const std::string stem = fs_path_to_utf8(manifest_path.stem());
    const std::string filename =
        stem.empty() ? std::string("workspace.json") : (stem + ".workspace.json");
    return parent / ".easy" / utf8_to_fs_path(filename);
}

std::string default_eproj_filename(std::string_view project_name) {
    using namespace ez_proj_detail;

    const size_t nul = project_name.find('\0');
    if (nul != std::string_view::npos) {
        project_name = project_name.substr(0, nul);
    }
    project_name = trim_sv(project_name);
    if (ends_with_ci(project_name, ".eproj")) {
        project_name.remove_suffix(6);
        project_name = trim_sv(project_name);
    }
    std::string stem;
    stem.reserve(project_name.size());
    for (const char ch : project_name) {
        const unsigned char u = static_cast<unsigned char>(ch);
        if (u < 0x20u || ch == '/' || ch == '\\' || ch == ':' || ch == '*' ||
            ch == '?' || ch == '"' || ch == '<' || ch == '>' || ch == '|') {
            stem.push_back('_');
        } else {
            stem.push_back(ch);
        }
    }
    while (!stem.empty() && (stem.front() == ' ' || stem.front() == '\t')) {
        stem.erase(stem.begin());
    }
    while (!stem.empty() && (stem.back() == ' ' || stem.back() == '\t' || stem.back() == '.')) {
        stem.pop_back();
    }
    if (stem.empty()) stem = "project";
    return stem + ".eproj";
}

// 4. Deterministic Project Directory Scanner & Disk Skeleton Loader

bool scan_ez_project_dir(const std::filesystem::path& root_dir,
                         EzProjectScan& out,
                         std::string* error,
                         const EzManifest* manifest,
                         const std::filesystem::path& manifest_path) {
    using namespace ez_proj_detail;

    std::error_code ec;
    if (!std::filesystem::exists(root_dir, ec) || !std::filesystem::is_directory(root_dir, ec)) {
        if (error) *error = "工程目录不存在或不是目录: " + fs_path_to_utf8(root_dir);
        return false;
    }

    EzProjectScan scan;
    scan.root_dir = root_dir;

    std::filesystem::path resolved_manifest = manifest_path;
    if (resolved_manifest.empty()) {
        resolved_manifest = find_eproj_in_dir(root_dir);
    } else if (resolved_manifest.is_relative() && !resolved_manifest.has_parent_path()) {
        const auto under_root = root_dir / resolved_manifest;
        std::error_code cand_ec;
        if (std::filesystem::is_regular_file(under_root, cand_ec) && !cand_ec) {
            resolved_manifest = under_root;
        }
    }

    ec.clear();
    const bool manifest_exists =
        !resolved_manifest.empty() && std::filesystem::is_regular_file(resolved_manifest, ec) && !ec;
    if (manifest_exists) {
        scan.has_manifest = true;
        std::error_code rel_ec;
        const auto rel_m = std::filesystem::relative(resolved_manifest, root_dir, rel_ec);
        const std::string rel_m_utf8 =
            (!rel_ec && !rel_m.empty()) ? normalize_posix_path(fs_path_to_utf8(rel_m)) : std::string{};
        if (!rel_m_utf8.empty() && !rel_m_utf8.starts_with("..")) {
            scan.manifest_rel_path = rel_m_utf8;
        } else {
            scan.manifest_rel_path = fs_path_to_utf8(resolved_manifest.filename());
        }
    }

    EzManifest local_manifest;
    const EzManifest* eff_manifest = manifest;
    if (!eff_manifest) {
        if (manifest_exists) {
            std::string load_err;
            if (load_ez_manifest_file(resolved_manifest, local_manifest, &load_err)) {
                eff_manifest = &local_manifest;
            }
        }
        if (!eff_manifest) {
            eff_manifest = &local_manifest;
        }
    }

    if (!resolved_manifest.empty()) {
        const auto ws_path = workspace_file_for_eproj(resolved_manifest);
        ec.clear();
        if (std::filesystem::is_regular_file(ws_path, ec) && !ec) {
            scan.has_workspace = true;
            std::error_code rel_ec;
            const auto rel_ws = std::filesystem::relative(ws_path, root_dir, rel_ec);
            const std::string rel_ws_utf8 =
                (!rel_ec && !rel_ws.empty()) ? normalize_posix_path(fs_path_to_utf8(rel_ws)) : std::string{};
            if (!rel_ws_utf8.empty() && !rel_ws_utf8.starts_with("..")) {
                scan.workspace_rel_path = rel_ws_utf8;
            } else {
                scan.workspace_rel_path = ".easy/" + fs_path_to_utf8(ws_path.filename());
            }
        }
    }
    if (!scan.has_workspace) {
        const auto legacy_ws = root_dir / ".easy" / "workspace.json";
        ec.clear();
        if (std::filesystem::is_regular_file(legacy_ws, ec) && !ec) {
            scan.has_workspace = true;
            scan.workspace_rel_path = ".easy/workspace.json";
        }
    }

    const std::string src_dir = eff_manifest->effective_source_dir();
    const std::string forms_dir = eff_manifest->effective_forms_dir();
    const std::string assets_dir = eff_manifest->effective_assets_dir();

    std::vector<std::string> candidates;
    for (const std::string* d : {&src_dir, &forms_dir, &assets_dir}) {
        if (!d->empty() && is_safe_project_rel_path(*d)) {
            candidates.push_back(*d);
        }
    }
    std::sort(candidates.begin(), candidates.end(), [](const std::string& a, const std::string& b) {
        if (a.size() != b.size()) return a.size() < b.size();
        return a < b;
    });
    std::vector<std::string> scan_roots;
    for (const auto& cand : candidates) {
        bool covered = false;
        for (const auto& existing : scan_roots) {
            if (is_same_or_subdir(cand, existing)) {
                covered = true;
                break;
            }
        }
        if (!covered) {
            scan_roots.push_back(cand);
        }
    }

    std::unordered_set<std::string> seen_files;
    for (const auto& rel_root : scan_roots) {
        const std::filesystem::path sub_dir = root_dir / utf8_to_fs_path(rel_root);
        ec.clear();
        if (!std::filesystem::exists(sub_dir, ec) || ec ||
            !std::filesystem::is_directory(sub_dir, ec) || ec) {
            continue;
        }

        std::filesystem::recursive_directory_iterator it(
            sub_dir, std::filesystem::directory_options::skip_permission_denied, ec);
        std::filesystem::recursive_directory_iterator end;
        if (ec) {
            if (error) *error = "遍历工程目录失败: " + ec.message();
            return false;
        }

        for (; it != end; it.increment(ec)) {
            if (ec) {
                ec.clear();
                continue;
            }
            const auto& entry = *it;
            ec.clear();
            if (entry.is_directory(ec) && !ec) {
                const std::string base = fs_path_to_utf8(entry.path().filename());
                if (base == ".easy" || base == ".git" || base == "build" || base.starts_with("build-")) {
                    it.disable_recursion_pending();
                }
                continue;
            }
            ec.clear();
            if (!entry.is_regular_file(ec) || ec) continue;

            ec.clear();
            const auto rel = std::filesystem::relative(entry.path(), root_dir, ec);
            if (ec) {
                ec.clear();
                continue;
            }
            const std::string rel_utf8 = normalize_posix_path(fs_path_to_utf8(rel));
            if (rel_utf8.empty() || !seen_files.insert(rel_utf8).second) {
                continue;
            }

            if (path_is_under_dir(rel_utf8, assets_dir)) {
                scan.asset_files.push_back(rel_utf8);
                continue;
            }

            if (path_is_under_dir(rel_utf8, src_dir) || path_is_under_dir(rel_utf8, forms_dir)) {
                const EzFileKind kind = classify_ez_file(rel_utf8);
                if (kind == EzFileKind::UiDsl || kind == EzFileKind::UiJson) {
                    scan.ui_files.push_back(EzScannedFile{rel_utf8, kind, ez_file_stem(rel_utf8)});
                } else if (kind != EzFileKind::Unknown) {
                    scan.source_files.push_back(EzScannedFile{rel_utf8, kind, ez_file_stem(rel_utf8)});
                } else if (ends_with_ci(rel_utf8, ".bin")) {
                    scan.blob_files.push_back(rel_utf8);
                }
            }
        }
    }

    auto by_rel = [](const EzScannedFile& a, const EzScannedFile& b) { return a.rel_path < b.rel_path; };
    std::sort(scan.source_files.begin(), scan.source_files.end(), by_rel);
    std::sort(scan.ui_files.begin(), scan.ui_files.end(), by_rel);
    std::sort(scan.asset_files.begin(), scan.asset_files.end());
    std::sort(scan.blob_files.begin(), scan.blob_files.end());

    out = std::move(scan);
    return true;
}

std::optional<EzScannedFile> find_paired_ui_file(const EzProjectScan& scan, std::string_view win_ez_rel_path) {
    const std::string norm = normalize_posix_path(win_ez_rel_path);
    const size_t slash = norm.rfind('/');
    const std::string dir = (slash == std::string::npos) ? "" : norm.substr(0, slash + 1);
    const std::string stem = ez_file_stem(norm);

    const std::string want_dsl = dir + stem + ".ui.ez";
    const std::string want_json = dir + stem + ".ui.json";
    std::optional<EzScannedFile> json_fallback;
    for (const auto& ui : scan.ui_files) {
        if (ui.rel_path == want_dsl) return ui;
        if (ui.rel_path == want_json) json_fallback = ui;
    }
    return json_fallback;
}

EzSkeletonResult load_ez_project_skeleton(const std::filesystem::path& root_dir,
                                          EzManifest* out_manifest,
                                          EzProjectScan* out_scan) {
    EzSkeletonResult res;
    std::error_code ec;
    if (!std::filesystem::exists(root_dir, ec) || ec) {
        res.ok = false;
        res.diagnostics.push_back(EzDiagnostic{
            SourceLocation{fs_path_to_utf8(root_dir), 1, 1},
            "E1001",
            "工程路径不存在: " + fs_path_to_utf8(root_dir),
            true});
        return res;
    }

    const std::filesystem::path manifest_path = resolve_eproj_manifest(root_dir);
    std::filesystem::path resolved_root;
    if (!manifest_path.empty()) {
        resolved_root = manifest_path.parent_path();
        if (resolved_root.empty()) resolved_root = ".";
    } else if (std::filesystem::is_directory(root_dir, ec) && !ec) {
        resolved_root = root_dir;
    } else {
        resolved_root = root_dir.parent_path();
        if (resolved_root.empty()) resolved_root = ".";
    }

    std::string err;
    EzManifest manifest;
    if (!manifest_path.empty()) {
        if (!load_ez_manifest_file(manifest_path, manifest, &err)) {
            res.ok = false;
            res.diagnostics.push_back(EzDiagnostic{
                SourceLocation{fs_path_to_utf8(manifest_path.filename()), 1, 1}, "E1002", err, true});
            return res;
        }
    } else {
        std::filesystem::path name_dir = resolved_root;
        if (!name_dir.empty() && name_dir.filename().empty()) {
            name_dir = name_dir.parent_path();
        }
        manifest.name = fs_path_to_utf8(name_dir.filename());
        if (manifest.name.empty() || manifest.name == "." || manifest.name == "..") {
            manifest.name = "untitled";
        }
    }

    EzProjectScan scan;
    if (!scan_ez_project_dir(resolved_root, scan, &err, &manifest, manifest_path)) {
        res.ok = false;
        res.diagnostics.push_back(EzDiagnostic{
            SourceLocation{fs_path_to_utf8(resolved_root), 1, 1}, "E1001", err, true});
        return res;
    }

    std::vector<EzSourceInput> sources;
    sources.reserve(scan.source_files.size());
    for (const auto& sf : scan.source_files) {
        std::string content;
        if (!ez_proj_detail::read_text_file(resolved_root / utf8_to_fs_path(sf.rel_path), content, &err)) {
            res.ok = false;
            res.diagnostics.push_back(EzDiagnostic{SourceLocation{sf.rel_path, 1, 1}, "E1003", err, true});
            return res;
        }
        sources.push_back(EzSourceInput{sf.rel_path, sf.kind, std::move(content)});
    }

    std::vector<EzUiInput> ui_inputs;
    ui_inputs.reserve(scan.ui_files.size());
    for (const auto& uf : scan.ui_files) {
        std::string content;
        if (!ez_proj_detail::read_text_file(resolved_root / utf8_to_fs_path(uf.rel_path), content, &err)) {
            res.ok = false;
            res.diagnostics.push_back(EzDiagnostic{SourceLocation{uf.rel_path, 1, 1}, "E1004", err, true});
            return res;
        }
        ui_inputs.push_back(EzUiInput{uf.rel_path, uf.kind, uf.stem, std::move(content)});
    }

    res = parse_ez_declarations(manifest, sources, ui_inputs);
    res.source_map.project_root = ".";
    if (out_manifest) *out_manifest = std::move(manifest);
    if (out_scan) *out_scan = std::move(scan);
    return res;
}

} // namespace easy_lang
