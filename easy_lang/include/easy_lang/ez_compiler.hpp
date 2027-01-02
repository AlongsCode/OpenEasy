#pragma once

#include "easy_lang/ez_project.hpp"
#include "easy_lang/source_map.hpp"
#include "eobjparse/project.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace easy_lang {

// 1. 导出 .e 工程为 Easy 文本目录

struct ExportEzOptions {
    const EzManifest* manifest_override = nullptr;
    std::filesystem::path manifest_path; // Optional explicit *.eproj path; default: out_dir / default_eproj_filename(manifest.name)
    std::string source_dir;              // Optional sourceDir override (e.g. "<stem>.src" for co-located export)
    std::string forms_dir;               // Optional formsDir override; default derived via manifest.effective_forms_dir()
    std::string assets_dir;              // Optional assetsDir override; default derived via manifest.effective_assets_dir()
    bool prefer_ui_dsl = true;           // Emit *.ui.ez via json_to_eui (fallback *.ui.json)
    bool write_win32_blobs = true;       // Emit opaque Win32 FormUnit::properties to <forms_dir>/*.win32.bin
    bool write_assets = true;            // Emit Picture/Sound binaries & program icon to <assets_dir>/

    // Optional handler body statement renderer callback (returns UTF-8 statement lines).
    // Allows easycl's existing statement text formatter to render handler bodies cleanly.
    std::function<std::vector<std::string>(
        const eobjparse::Project& proj,
        const eobjparse::sections::Assembly& assembly,
        const eobjparse::sections::Handler& handler)>
        render_handler_body;

    // Optional type-name resolver for SDK / support library data types.
    std::function<std::string(uint32_t type_id)> resolve_type_name;
};

struct ExportEzResult {
    std::filesystem::path manifest_path;
};

[[nodiscard]] bool export_project_to_ez_dir(
    const eobjparse::Project& proj,
    const std::filesystem::path& out_dir,
    const ExportEzOptions& opts = {},
    std::string* err = nullptr,
    ExportEzResult* out_result = nullptr);

// 2. 加载 Easy 文本目录 / Easy 工程（*.eproj） -> Compilable eobjparse::Project + SourceMap

struct EzDeclLocation {
    enum class Kind : uint8_t {
        Subroutine = 0,
        Parameter,
        LocalVariable,
        AssemblyVariable,
        GlobalVariable,
        DataTypeMember,
        DllParameter,
        DataType,
    };

    Kind kind = Kind::Subroutine;
    uint32_t handler_id = 0;
    uint32_t owner_id = 0;
    uint32_t item_index = 0;
    SourceLocation location;
};

struct EzCompileLoadResult {
    bool ok = true;
    std::filesystem::path root_dir;
    std::filesystem::path manifest_path;
    EzManifest manifest;
    EzProjectScan scan;
    eobjparse::Project project;
    SourceMap source_map;
    std::vector<EzDeclLocation> decl_locations;
    std::map<uint32_t, std::string> decoded_ui_json_by_form_id;
    // Raw UTF-8 `.ez` source text indexed in lockstep with `project.program.assemblies`
    // (empty string for synthetic `.ec` module stub assemblies).
    std::vector<std::string> assembly_sources;
    // Normalized POSIX relative paths (e.g. "src/主窗口.win.ez", "src/主窗口.ui.ez")
    // keyed by `Assembly::id` and `Form::id`.
    std::map<uint32_t, std::string> assembly_rel_paths;
    std::map<uint32_t, std::string> form_rel_paths;
    std::vector<EzDiagnostic> diagnostics;
};

struct EzCompileLoadOptions {
    // Optional external type resolver for support library data types (supports both bare names
    // like "对象"/"标签" and library-qualified names like "iext::透明标签").
    // Returns encoded type ID `((slot + 1) << 16) | type_idx`, or 0 if unresolved.
    std::function<uint32_t(const eobjparse::Project& proj, std::string_view type_name)>
        resolve_external_type;

    // Optional .ec module file path resolver (returns existing file path or empty).
    std::function<std::filesystem::path(const std::filesystem::path& root_dir, std::string_view recorded_path)>
        resolve_module_path;

    // Optional password used when inspecting encrypted .ec modules referenced by *.eproj.
    std::string module_password;

    // Optional per-module passwords (key = module name, stem, filename, or recorded/resolved path).
    // Takes precedence over `module_password` when multiple encrypted .ec modules use different passwords.
    std::vector<std::pair<std::string, std::string>> module_passwords;

    // Optional library descriptor enricher invoked after slot assignment (slot 0 = core runtime,
    // slot >= 1 = manifest dependencies or auto-injected UI providers). Allows callers (such as
    // the IDE) to fill guid/name/major/minor from SDK metadata before form & type resolution.
    std::function<void(size_t slot, eobjparse::sections::LibraryDescriptor& desc)>
        enrich_library;

    // When true, fail with E1002 if *.eproj does not exist (IDE strict open check).
    // Default false preserves easycl's manifest-less directory compatibility.
    bool require_manifest = false;

    // When true, auto-append missing UI provider libraries ("algui" / "win32" with canonical
    // GUIDs) when UI files require them, before resolving Win32 form unit types.
    bool auto_inject_ui_providers = true;

    // When true, missing or unsafe `@file:` Win32 form external binary blobs (`legacyBlob`/`opaqueBlob`)
    // emit hard errors (E2203) instead of non-fatal warnings (W2001).
    bool strict_win32_blobs = false;

    // When true, missing or unsafe `@file:` assets and non-`@file:` `.图片`/`.声音` declarations
    // emit hard errors (E2204) instead of non-fatal warnings (W2002).
    bool strict_assets = false;

    // When true, complete all Pass 1 / Pass 1.5 / Pass 2 declarations, forms, constants,
    // globals, datatypes, DLL commands, extended attributes, modules, and allocatedId,
    // while skipping pending-0x40 statement encoding in handler bodies (callers such as the IDE
    // can then compile `result.assembly_sources` through their own statement compiler).
    bool skip_statement_bodies = false;

    // When true (IDE tolerant open / PreservePending), unresolved external/module data types
    // emit a non-fatal warning (W2005) and fall back to sdt_int instead of failing project open.
    // Default false preserves strict E2001 errors for easycl check/compile.
    bool lenient_unknown_types = false;
};

[[nodiscard]] bool load_ez_project_for_compile(
    const std::filesystem::path& dir_or_manifest,
    EzCompileLoadResult& out,
    const EzCompileLoadOptions& opts = {});

} // namespace easy_lang
