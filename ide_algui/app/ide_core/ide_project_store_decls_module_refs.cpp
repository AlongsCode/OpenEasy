#include "ide_project_store_decls_internal.hpp"

#include "../platform/ec_platform_cpp.h"

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_set>
#include <utility>
#include <vector>

namespace easycore_ide::core {

namespace {

size_t count_persisted_modules(const eobjparse::sections::ModuleRecords& mr) noexcept {
    size_t n = 0;
    for (const auto& m : mr.modules) {
        if (!m.legacy) ++n;
    }
    return n;
}

} // namespace

bool add_module_reference(eobjparse::Project& raw,
                          const std::string& ec_path_utf8,
                          const std::string& password_utf8,
                          std::string& out_error) {
    out_error.clear();
    const std::string path = store_detail::trim_utf8(ec_path_utf8);
    if (path.empty()) {
        out_error = "易模块路径不能为空";
        return false;
    }

    eobjparse::Project mod;
    EcModuleSummary summary;
    if (!decls_detail::load_ec_module_and_summary(path, password_utf8, mod, summary, out_error)) {
        return false;
    }

    const std::filesystem::path fs_path = utf8_to_fs_path(path);
    std::string mod_name = store_detail::trim_utf8(summary.name);
    if (mod_name.empty()) {
        mod_name = fs_path_to_utf8(fs_path.stem());
    }
    if (mod_name.empty()) {
        mod_name = "未命名模块";
    }

    const std::string new_path_key = store_detail::path_compare_key(path);
    for (const auto& existing : raw.moduleRecords.modules) {
        if (!new_path_key.empty() && store_detail::path_compare_key(existing.path) == new_path_key) {
            out_error = "该易模块文件已引用：" + mod_name;
            return false;
        }
        if (!existing.name.empty() && existing.name == mod_name) {
            out_error = "工程中已存在同名易模块引用：" + mod_name;
            return false;
        }
    }

    eobjparse::sections::ModuleRecord rec;
    rec.version = 2u;
    rec.flags = 0u;
    rec.hidden = false;
    rec.legacy = false;
    rec.name = mod_name;
    rec.path = path;
    if (const auto stamp = eobjparse::sections::ReadFileStamp(fs_path)) {
        rec.fileSizeLow = stamp->fileSizeLow;
        rec.lastWriteTimeLow = stamp->lastWriteTimeLow;
        rec.lastWriteTimeHigh = stamp->lastWriteTimeHigh;
    }

    const size_t new_index = raw.moduleRecords.modules.size();
    raw.moduleRecords.modules.push_back(std::move(rec));
    raw.moduleRecords.present = true;
    eobjparse::sections::SyncModuleRecords2(
        raw.moduleRecords2, count_persisted_modules(raw.moduleRecords));
    store_detail::ensure_section_slot(raw, eobjparse::archive::SectionKind::ModuleRecord);
    store_detail::ensure_section_slot(raw, eobjparse::archive::SectionKind::ModuleRecord2);
    decls_detail::sync_module_reference_stubs(raw, new_index, mod);
    return true;
}

bool remove_module_reference(eobjparse::Project& raw,
                             size_t mod_index,
                             std::string& out_error) {
    out_error.clear();
    if (mod_index >= raw.moduleRecords.modules.size()) {
        out_error = "易模块索引越界";
        return false;
    }

    const bool was_legacy = raw.moduleRecords.modules[mod_index].legacy;
    size_t persisted_idx = 0;
    for (size_t i = 0; i < mod_index; ++i) {
        if (!raw.moduleRecords.modules[i].legacy) ++persisted_idx;
    }

    decls_detail::remove_module_reference_stubs(raw, raw.moduleRecords.modules[mod_index]);
    raw.moduleRecords.modules.erase(
        raw.moduleRecords.modules.begin() + static_cast<std::ptrdiff_t>(mod_index));
    decls_detail::recompute_module_span_high_water(raw.moduleRecords);

    if (!was_legacy && persisted_idx < raw.moduleRecords2.records.size()) {
        raw.moduleRecords2.records.erase(
            raw.moduleRecords2.records.begin() + static_cast<std::ptrdiff_t>(persisted_idx));
    }

    const size_t remaining_persisted = count_persisted_modules(raw.moduleRecords);
    eobjparse::sections::SyncModuleRecords2(raw.moduleRecords2, remaining_persisted);
    if (remaining_persisted == 0u && raw.moduleRecords.modules.empty()) {
        raw.moduleRecords.present = true;
    }
    return true;
}

bool relocate_module_reference(eobjparse::Project& raw,
                               size_t mod_index,
                               const std::string& new_ec_path_utf8,
                               std::string& out_error) {
    out_error.clear();
    if (mod_index >= raw.moduleRecords.modules.size()) {
        out_error = "易模块索引越界";
        return false;
    }
    const std::string new_path = store_detail::trim_utf8(new_ec_path_utf8);
    if (new_path.empty()) {
        out_error = "新的易模块路径不能为空";
        return false;
    }
    const std::filesystem::path new_fs = utf8_to_fs_path(new_path);
    std::error_code fs_ec;
    if (!std::filesystem::is_regular_file(new_fs, fs_ec) || fs_ec) {
        out_error = "指定的易模块文件不存在：" + new_path;
        return false;
    }

    const std::string new_key = store_detail::path_compare_key(new_path);
    for (size_t i = 0; i < raw.moduleRecords.modules.size(); ++i) {
        if (i != mod_index && store_detail::path_compare_key(raw.moduleRecords.modules[i].path) == new_key) {
            out_error = "该易模块路径已被其他模块项引用";
            return false;
        }
    }

    const auto stamp = eobjparse::sections::ReadFileStamp(new_fs);
    if (!stamp) {
        out_error = "无法读取易模块文件大小或时间戳：" + new_path;
        return false;
    }

    auto& rec = raw.moduleRecords.modules[mod_index];
    const bool stamp_changed =
        rec.fileSizeLow != stamp->fileSizeLow ||
        rec.lastWriteTimeLow != stamp->lastWriteTimeLow ||
        rec.lastWriteTimeHigh != stamp->lastWriteTimeHigh;
    rec.path = new_path;
    rec.fileSizeLow = stamp->fileSizeLow;
    rec.lastWriteTimeLow = stamp->lastWriteTimeLow;
    rec.lastWriteTimeHigh = stamp->lastWriteTimeHigh;
    raw.moduleRecords.present = true;
    store_detail::ensure_section_slot(raw, eobjparse::archive::SectionKind::ModuleRecord);
    if (stamp_changed || rec.ranges.empty()) {
        if (auto mod = eobjparse::LoadProjectFile(new_fs, "")) {
            if (stamp_changed || decls_detail::module_has_stubbable_public_declarations(*mod)) {
                decls_detail::sync_module_reference_stubs(raw, mod_index, *mod);
            }
        }
    }
    return true;
}

std::string derive_ert_module_output_path(const std::string& source_ec_path_utf8) {
    const std::string trimmed = store_detail::trim_utf8(source_ec_path_utf8);
    if (trimmed.empty()) return {};
    const std::filesystem::path src = utf8_to_fs_path(trimmed);
    const std::string stem = fs_path_to_utf8(src.stem());
    const std::string ext = fs_path_to_utf8(src.extension());
    std::string out_name;
    auto ends_ci = [](std::string_view s, std::string_view suffix) {
        if (s.size() < suffix.size()) return false;
        for (size_t i = 0; i < suffix.size(); ++i) {
            unsigned char a = static_cast<unsigned char>(s[s.size() - suffix.size() + i]);
            unsigned char b = static_cast<unsigned char>(suffix[i]);
            if (a >= 'A' && a <= 'Z') a = static_cast<unsigned char>(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = static_cast<unsigned char>(b - 'A' + 'a');
            if (a != b) return false;
        }
        return true;
    };
    if (ends_ci(stem, ".ert")) {
        out_name = stem + (ext.empty() ? ".ec" : ext);
    } else {
        out_name = stem + ".ert" + (ext.empty() ? ".ec" : ext);
    }
    const std::filesystem::path dst = src.parent_path() / utf8_to_fs_path(out_name);
    return fs_path_to_utf8(dst);
}

bool update_upgraded_module_reference(eobjparse::Project& raw,
                                      size_t mod_index,
                                      const std::string& new_ec_disk_path_utf8,
                                      const std::string& project_file_or_dir_utf8,
                                      std::string& out_error) {
    out_error.clear();
    if (mod_index >= raw.moduleRecords.modules.size()) {
        out_error = "易模块索引越界";
        return false;
    }
    const std::string disk_path = store_detail::trim_utf8(new_ec_disk_path_utf8);
    if (disk_path.empty()) {
        out_error = "升级后的易模块路径不能为空";
        return false;
    }
    const std::filesystem::path new_fs = utf8_to_fs_path(disk_path);
    std::error_code fs_ec;
    if (!std::filesystem::is_regular_file(new_fs, fs_ec) || fs_ec) {
        out_error = "升级后的易模块文件不存在：" + disk_path;
        return false;
    }
    const auto stamp = eobjparse::sections::ReadFileStamp(new_fs);
    if (!stamp) {
        out_error = "无法读取升级后的易模块文件戳：" + disk_path;
        return false;
    }

    auto& rec = raw.moduleRecords.modules[mod_index];
    std::string recorded = disk_path;
    const std::string old_trimmed = store_detail::trim_utf8(rec.path);
    if (!old_trimmed.empty() && old_trimmed.front() == '$' && !project_file_or_dir_utf8.empty()) {
        std::filesystem::path proj_dir = utf8_to_fs_path(project_file_or_dir_utf8);
        if (!proj_dir.empty()) {
            std::error_code dir_ec;
            if (!std::filesystem::is_directory(proj_dir, dir_ec) || dir_ec) {
                proj_dir = proj_dir.parent_path();
            }
            if (!proj_dir.empty()) {
                const std::string proj_dir_key = store_detail::path_compare_key(fs_path_to_utf8(proj_dir));
                const std::string new_dir_key = store_detail::path_compare_key(fs_path_to_utf8(new_fs.parent_path()));
                if (!proj_dir_key.empty() && proj_dir_key == new_dir_key) {
                    recorded = "$" + fs_path_to_utf8(new_fs.filename());
                }
            }
        }
    }

    rec.path = std::move(recorded);
    rec.fileSizeLow = stamp->fileSizeLow;
    rec.lastWriteTimeLow = stamp->lastWriteTimeLow;
    rec.lastWriteTimeHigh = stamp->lastWriteTimeHigh;
    raw.moduleRecords.present = true;
    store_detail::ensure_section_slot(raw, eobjparse::archive::SectionKind::ModuleRecord);
    if (auto mod = eobjparse::LoadProjectFile(new_fs, "")) {
        if (!rec.ranges.empty() || decls_detail::module_has_stubbable_public_declarations(*mod)) {
            decls_detail::sync_module_reference_stubs(raw, mod_index, *mod);
        }
    }
    return true;
}

std::string normalize_module_password_key(std::string_view path_or_name) {
    return store_detail::path_compare_key(path_or_name);
}

void remember_module_password(IdeProjectDoc& doc,
                              std::string_view ec_path_utf8,
                              std::string_view password_utf8) {
    const std::string norm_key = normalize_module_password_key(ec_path_utf8);
    if (norm_key.empty()) return;

    for (auto it = doc.module_passwords.begin(); it != doc.module_passwords.end(); ) {
        if (it->first == ec_path_utf8 || normalize_module_password_key(it->first) == norm_key) {
            it = doc.module_passwords.erase(it);
        } else {
            ++it;
        }
    }
    if (!password_utf8.empty()) {
        doc.module_passwords.emplace(norm_key, std::string(password_utf8));
    }
}

std::string lookup_module_password(const IdeProjectDoc& doc,
                                   std::string_view ec_path_utf8,
                                   std::string_view mod_name_utf8) {
    if (doc.module_passwords.empty()) return {};

    auto try_key = [&](const std::string& key) -> std::string {
        if (key.empty()) return {};
        if (auto it = doc.module_passwords.find(key); it != doc.module_passwords.end() && !it->second.empty()) {
            return it->second;
        }
        return {};
    };

    const std::string raw_path(ec_path_utf8);
    if (std::string pw = try_key(raw_path); !pw.empty()) return pw;

    const std::string norm_path = normalize_module_password_key(ec_path_utf8);
    if (std::string pw = try_key(norm_path); !pw.empty()) return pw;

    std::string norm_fname;
    std::string norm_stem;
    if (!raw_path.empty()) {
        std::string bare_path = raw_path;
        if (bare_path.front() == '$') {
            bare_path.erase(bare_path.begin());
            while (!bare_path.empty() && (bare_path.front() == '\\' || bare_path.front() == '/')) {
                bare_path.erase(bare_path.begin());
            }
        }
        const std::filesystem::path fs_p = utf8_to_fs_path(bare_path);
        norm_fname = normalize_module_password_key(fs_path_to_utf8(fs_p.filename()));
        norm_stem = normalize_module_password_key(fs_path_to_utf8(fs_p.stem()));
    }
    const std::string norm_name = normalize_module_password_key(mod_name_utf8);

    if (std::string pw = try_key(norm_fname); !pw.empty()) return pw;
    if (std::string pw = try_key(norm_stem); !pw.empty()) return pw;
    if (std::string pw = try_key(norm_name); !pw.empty()) return pw;

    // 回退匹配：兼容调用方直接以未归一化路径或大小写不同的文件名/短名写入 doc.module_passwords
    for (const auto& [k, v] : doc.module_passwords) {
        if (v.empty()) continue;
        const std::string nk = normalize_module_password_key(k);
        if (nk.empty()) continue;
        if ((!norm_path.empty() && nk == norm_path) ||
            (!norm_fname.empty() && nk == norm_fname) ||
            (!norm_stem.empty() && nk == norm_stem) ||
            (!norm_name.empty() && nk == norm_name)) {
            return v;
        }
    }
    return {};
}

std::string resolve_build_password(const IdeProjectDoc& doc) {
    for (const auto& rec : doc.raw.moduleRecords.modules) {
        std::string pw = lookup_module_password(doc, rec.path, rec.name);
        if (!pw.empty()) return pw;
    }
    if (!doc.source_password.empty()) {
        return doc.source_password;
    }
    return {};
}

std::vector<std::pair<std::string, std::string>> resolve_build_module_passwords(const IdeProjectDoc& doc) {
    std::vector<std::pair<std::string, std::string>> out;
    std::unordered_set<std::string> seen_keys;
    for (const auto& rec : doc.raw.moduleRecords.modules) {
        std::string pw = lookup_module_password(doc, rec.path, rec.name);
        if (pw.empty()) continue;
        std::string key = rec.name;
        if (key.empty() && !rec.path.empty()) {
            std::string bare = rec.path;
            if (bare.front() == '$') {
                bare.erase(bare.begin());
                while (!bare.empty() && (bare.front() == '\\' || bare.front() == '/')) {
                    bare.erase(bare.begin());
                }
            }
            key = fs_path_to_utf8(utf8_to_fs_path(bare).filename());
        }
        if (key.empty()) continue;
        const std::string norm = normalize_module_password_key(key);
        if (seen_keys.insert(norm).second) {
            out.emplace_back(std::move(key), std::move(pw));
        }
    }
    return out;
}

bool set_module_reexport(IdeProjectDoc& doc,
                         size_t mod_index,
                         bool reexport,
                         std::string* out_error) {
    if (out_error) out_error->clear();
    if (mod_index >= doc.raw.moduleRecords.modules.size()) {
        if (out_error) *out_error = "易模块索引越界";
        return false;
    }
    auto& rec = doc.raw.moduleRecords.modules[mod_index];
    if (rec.legacy) {
        if (out_error) *out_error = "旧式内嵌易模块不支持设置「继续公开」标志";
        return false;
    }
    if (rec.version < 2u) {
        rec.version = 2u;
    }
    const bool prev = (rec.flags & 1u) != 0u;
    if (reexport) {
        rec.flags |= 1u;
    } else {
        rec.flags &= ~1u;
    }
    // eobjparse::sections::WriteModuleRecords 写出 bit0 时依据 rec.hidden，必须同步保持一致
    rec.hidden = reexport;
    doc.raw.moduleRecords.present = true;
    store_detail::ensure_section_slot(doc.raw, eobjparse::archive::SectionKind::ModuleRecord);
    if (prev != reexport) {
        doc.dirty = true;
    }
    return true;
}

std::vector<std::string> collect_module_search_dirs(
    const std::vector<std::string>& configured_module_dirs) {
    namespace fs = std::filesystem;
    std::vector<std::string> dirs;
    std::unordered_set<std::string> seen;
    auto push_dir = [&](const std::string& raw) {
        const std::string trimmed = store_detail::trim_utf8(raw);
        if (trimmed.empty()) return;
        const std::string key = store_detail::path_compare_key(trimmed);
        if (key.empty() || !seen.insert(key).second) return;
        dirs.push_back(trimmed);
    };
    auto push_env_paths = [&](const char* env_name) {
        const std::string raw = ec::platform::env_get(env_name);
        if (raw.empty()) return;
#ifdef _WIN32
        const char sep = ';';
#else
        const char sep = ':';
#endif
        size_t pos = 0;
        while (pos <= raw.size()) {
            const size_t next = raw.find(sep, pos);
            const std::string part = (next == std::string::npos)
                ? raw.substr(pos) : raw.substr(pos, next - pos);
            push_dir(part);
            if (next == std::string::npos) break;
            pos = next + 1;
        }
    };

    const std::string exe_dir_str = store_detail::trim_utf8(ec::platform::executable_dir());
    const fs::path exe_dir = exe_dir_str.empty() ? fs::path{} : utf8_to_fs_path(exe_dir_str);
    std::error_code pec;
    const bool is_portable = !exe_dir.empty() &&
        ((fs::exists(exe_dir / "portable", pec) && !pec) ||
         (exe_dir.has_parent_path() && fs::exists(exe_dir.parent_path() / "portable", pec) && !pec));

    if (!is_portable) {
        push_env_paths("OPENEASY_MODULE_PATH");
        push_env_paths("EASYCORE_MODULE_PATH");
        push_env_paths("EASYC_MODULE_PATH");
    }
    for (const auto& d : configured_module_dirs) {
        push_dir(d);
    }

    auto try_ecom_under = [&](const fs::path& base) {
        if (base.empty()) return;
        std::error_code ec;
        const fs::path ecom = (base / "ecom").lexically_normal();
        if (fs::is_directory(ecom, ec) && !ec) {
            push_dir(fs_path_to_utf8(ecom));
        }
    };
    if (!exe_dir.empty()) {
        try_ecom_under(exe_dir);
        if (exe_dir.has_parent_path()) {
            try_ecom_under(exe_dir.parent_path());
            if (!is_portable && exe_dir.parent_path().has_parent_path()) {
                try_ecom_under(exe_dir.parent_path().parent_path());
            }
        }
    }
    if (!is_portable) {
        for (const char* env_var : {"OPENEASY_HOME", "EASYCORE_HOME"}) {
            if (const std::string home = store_detail::trim_utf8(ec::platform::env_get(env_var)); !home.empty()) {
                try_ecom_under(utf8_to_fs_path(home));
            }
        }
    }
    return dirs;
}

std::string resolve_module_reference_path(
    std::string_view recorded_path_utf8,
    std::string_view project_file_or_dir_utf8,
    const std::vector<std::string>& configured_module_dirs) {
    namespace fs = std::filesystem;
    const std::string recorded = store_detail::trim_utf8(std::string(recorded_path_utf8));
    if (recorded.empty()) return {};

    const bool installed = recorded.front() == '$';
    std::string bare = installed ? recorded.substr(1) : recorded;
    while (installed && !bare.empty() && (bare.front() == '\\' || bare.front() == '/')) {
        bare.erase(bare.begin());
    }
    if (bare.empty()) return {};

    const fs::path recorded_path = utf8_to_fs_path(bare);
    const fs::path filename = recorded_path.filename();

    fs::path project_dir;
    if (!project_file_or_dir_utf8.empty()) {
        const fs::path p = utf8_to_fs_path(std::string(project_file_or_dir_utf8));
        std::error_code ec;
        if (fs::is_directory(p, ec) && !ec) {
            project_dir = p;
        } else {
            project_dir = p.parent_path();
        }
    }

    std::vector<fs::path> candidates;
    if (!installed && recorded_path.is_absolute()) {
        candidates.push_back(recorded_path);
    }
    if (!project_dir.empty()) {
        if (!filename.empty()) candidates.push_back(project_dir / filename);
        if (!recorded_path.is_absolute()) candidates.push_back(project_dir / recorded_path);
        if (!filename.empty() && project_dir.has_parent_path()) {
            candidates.push_back(project_dir.parent_path() / filename);
        }
    }
    for (const auto& dir_u8 : collect_module_search_dirs(configured_module_dirs)) {
        const fs::path dir = utf8_to_fs_path(dir_u8);
        if (dir.empty()) continue;
        if (!filename.empty()) candidates.push_back(dir / filename);
        if (!recorded_path.is_absolute()) candidates.push_back(dir / recorded_path);
    }

    for (const auto& cand : candidates) {
        std::error_code ec;
        if (!cand.empty() && fs::is_regular_file(cand, ec) && !ec) {
            return fs_path_to_utf8(cand.lexically_normal());
        }
    }
    return {};
}

bool refresh_module_reference(IdeProjectDoc& doc,
                              size_t mod_index,
                              const std::string& password_utf8,
                              ModuleRefreshResult& out_result,
                              std::string& out_error,
                              const std::vector<std::string>& configured_module_dirs) {
    out_result = ModuleRefreshResult{};
    out_error.clear();
    if (mod_index >= doc.raw.moduleRecords.modules.size()) {
        out_error = "易模块索引越界";
        return false;
    }
    auto& rec = doc.raw.moduleRecords.modules[mod_index];
    const std::string resolved_path =
        resolve_module_reference_path(rec.path, doc.path_utf8, configured_module_dirs);
    const std::string& inspect_path = resolved_path.empty() ? rec.path : resolved_path;
    const std::string eff_pw =
        !password_utf8.empty() ? password_utf8 : lookup_module_password(doc, rec.path, rec.name);

    eobjparse::Project mod;
    if (!decls_detail::load_ec_module_and_summary(inspect_path, eff_pw, mod, out_result.summary, out_error)) {
        out_result.needs_password = out_result.summary.needs_password;
        out_result.wrong_password = out_result.summary.wrong_password;
        if (out_result.wrong_password && password_utf8.empty()) {
            remember_module_password(doc, rec.path, "");
        }
        return false;
    }

    const std::filesystem::path fs_path = utf8_to_fs_path(inspect_path);
    if (const auto stamp = eobjparse::sections::ReadFileStamp(fs_path)) {
        if (rec.fileSizeLow != stamp->fileSizeLow ||
            rec.lastWriteTimeLow != stamp->lastWriteTimeLow ||
            rec.lastWriteTimeHigh != stamp->lastWriteTimeHigh) {
            rec.fileSizeLow = stamp->fileSizeLow;
            rec.lastWriteTimeLow = stamp->lastWriteTimeLow;
            rec.lastWriteTimeHigh = stamp->lastWriteTimeHigh;
            out_result.changed = true;
        }
    }

    const std::string next_name = store_detail::trim_utf8(out_result.summary.name);
    if (!next_name.empty() && next_name != rec.name) {
        bool dup = false;
        for (size_t i = 0; i < doc.raw.moduleRecords.modules.size(); ++i) {
            if (i != mod_index && doc.raw.moduleRecords.modules[i].name == next_name) {
                dup = true;
                break;
            }
        }
        if (!dup) {
            rec.name = next_name;
            out_result.changed = true;
        }
    }

    const bool missing_stubs = !rec.legacy && rec.ranges.empty() &&
                               decls_detail::module_has_stubbable_public_declarations(mod);
    if (out_result.changed || missing_stubs) {
        bool stub_changed = false;
        decls_detail::sync_module_reference_stubs(doc.raw, mod_index, mod, &stub_changed);
        if (stub_changed) out_result.changed = true;
    }

    if (out_result.summary.was_encrypted && !eff_pw.empty()) {
        remember_module_password(doc, rec.path, eff_pw);
    } else if (!out_result.summary.was_encrypted) {
        remember_module_password(doc, rec.path, "");
    }

    if (out_result.changed) {
        doc.raw.moduleRecords.present = true;
        store_detail::ensure_section_slot(doc.raw, eobjparse::archive::SectionKind::ModuleRecord);
        doc.dirty = true;
    }
    return true;
}

} // namespace easycore_ide::core
