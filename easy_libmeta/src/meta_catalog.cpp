#include <easy_libmeta/meta_catalog.hpp>
#include <easy_libmeta/meta_json_io.hpp>

#include <eobjparse/library_identity.hpp>

#include <algorithm>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace easy_libmeta {
namespace {

namespace fs = std::filesystem;

[[nodiscard]] std::string to_ascii_lower(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (char c : sv) {
        if (c >= 'A' && c <= 'Z') {
            out.push_back(static_cast<char>(c - 'A' + 'a'));
        } else {
            out.push_back(c);
        }
    }
    return out;
}

[[nodiscard]] std::string_view trim_ascii_ws(std::string_view sv) noexcept {
    while (!sv.empty() &&
           (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n')) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() &&
           (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n')) {
        sv.remove_suffix(1);
    }
    return sv;
}

[[nodiscard]] std::string path_to_utf8(const fs::path& p) {
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

[[nodiscard]] std::string normalize_guid(std::string_view raw_guid, std::string_view hint_stem = {}) {
    const std::string_view resolved =
        hint_stem.empty() ? raw_guid : eobjparse::library_identity::canonical(hint_stem, raw_guid);
    std::string out;
    out.reserve(resolved.size());
    for (char c : resolved) {
        if (c == '{' || c == '}' || c == '-' || c == ' ') continue;
        if (c >= 'A' && c <= 'Z') {
            out.push_back(static_cast<char>(c - 'A' + 'a'));
        } else {
            out.push_back(c);
        }
    }
    return out;
}

[[nodiscard]] std::string normalize_stem(std::string_view raw_stem) {
    const std::string_view s = eobjparse::library_identity::stem(raw_stem);
    return to_ascii_lower(s);
}

[[nodiscard]] bool is_meta_json_filename(std::string_view filename) noexcept {
    constexpr std::string_view kSuffix = ".meta.json";
    if (filename.size() <= kSuffix.size()) return false;
    const std::string_view tail = filename.substr(filename.size() - kSuffix.size());
    return eobjparse::library_identity::equal(tail, kSuffix);
}

[[nodiscard]] std::string infer_file_stem_from_path(const fs::path& path) {
    const std::string fname = path_to_utf8(path.filename());
    const std::string lower_fname = to_ascii_lower(fname);
    if (lower_fname == "lib.meta.json") {
        if (path.has_parent_path() && !path.parent_path().filename().empty()) {
            return to_ascii_lower(path_to_utf8(path.parent_path().filename()));
        }
        return {};
    }
    constexpr std::string_view kSuffix = ".meta.json";
    if (lower_fname.size() > kSuffix.size() &&
        lower_fname.compare(lower_fname.size() - kSuffix.size(), kSuffix.size(), kSuffix) == 0) {
        return lower_fname.substr(0, lower_fname.size() - kSuffix.size());
    }
    return to_ascii_lower(path_to_utf8(path.stem()));
}

[[nodiscard]] const ArchOverride* find_arch_entry(const LibraryMeta& lib,
                                                  std::string_view arch) noexcept {
    if (arch.empty()) return nullptr;
    if (const auto it = lib.arch_overrides.find(std::string(arch));
        it != lib.arch_overrides.end()) {
        return &it->second;
    }
    const std::string lower = to_ascii_lower(arch);
    for (const auto& [k, v] : lib.arch_overrides) {
        if (to_ascii_lower(k) == lower) {
            return &v;
        }
    }
    return nullptr;
}

// Resolves arch inheritance chain from root ancestor down to `arch` (with cycle guard).
[[nodiscard]] std::vector<const ArchOverride*> collect_arch_chain(const LibraryMeta& lib,
                                                                  std::string_view arch) {
    std::vector<const ArchOverride*> rev;
    std::set<std::string> visited;
    std::string current = to_ascii_lower(arch);
    while (!current.empty()) {
        if (!visited.insert(current).second) break; // cycle protection
        const ArchOverride* entry = find_arch_entry(lib, current);
        if (!entry) break;
        rev.push_back(entry);
        current = to_ascii_lower(entry->inherits);
    }
    std::reverse(rev.begin(), rev.end());
    return rev;
}

// ---- Template rendering helpers ----

[[nodiscard]] std::string lookup_template_var(
    const IdeInsertItem& item,
    const std::map<std::string, std::string>& values,
    std::string_view key)
{
    const std::string k(trim_ascii_ws(key));
    if (const auto it = values.find(k); it != values.end()) {
        return it->second;
    }
    for (const auto& f : item.fields) {
        if (f.key == k) return f.default_value;
    }
    return {};
}

[[nodiscard]] bool is_template_truthy(std::string_view val) noexcept {
    val = trim_ascii_ws(val);
    if (val.empty()) return false;
    if (val == "0" || val == "假" || val == "否") return false;
    if (eobjparse::library_identity::equal(val, "false") ||
        eobjparse::library_identity::equal(val, "no") ||
        eobjparse::library_identity::equal(val, "off")) {
        return false;
    }
    return true;
}

enum class TagKind { None, Var, If, Else, EndIf };

struct ParsedTag {
    TagKind          kind = TagKind::None;
    std::string_view key;
    std::size_t      end_pos = 0; // Index right after "}}"
};

[[nodiscard]] ParsedTag parse_tag_at(std::string_view text, std::size_t open_pos) noexcept {
    if (open_pos + 4 > text.size() || text[open_pos] != '{' || text[open_pos + 1] != '{') {
        return {};
    }
    const std::size_t close_pos = text.find("}}", open_pos + 2);
    if (close_pos == std::string_view::npos) return {};
    const std::string_view inner = trim_ascii_ws(text.substr(open_pos + 2, close_pos - (open_pos + 2)));
    const std::size_t after = close_pos + 2;

    if (inner == "/if") {
        return {TagKind::EndIf, {}, after};
    }
    if (inner == "else") {
        return {TagKind::Else, {}, after};
    }
    if (inner.size() > 3 && inner.substr(0, 3) == "#if" &&
        (inner[3] == ' ' || inner[3] == '\t')) {
        return {TagKind::If, trim_ascii_ws(inner.substr(3)), after};
    }
    if (!inner.empty() && inner[0] != '#' && inner[0] != '/') {
        return {TagKind::Var, inner, after};
    }
    return {};
}

// Checks whether a trimmed line consists solely of one top-level `{{#if ...}}...{{/if}}` span.
[[nodiscard]] bool is_single_line_conditional_only(std::string_view trimmed) noexcept {
    const ParsedTag first = parse_tag_at(trimmed, 0);
    if (first.kind != TagKind::If) return false;

    int depth = 1;
    std::size_t pos = first.end_pos;
    while (pos < trimmed.size()) {
        const std::size_t open = trimmed.find("{{", pos);
        if (open == std::string_view::npos) return false;
        const ParsedTag tag = parse_tag_at(trimmed, open);
        if (tag.kind == TagKind::None) {
            pos = open + 2;
            continue;
        }
        if (tag.kind == TagKind::If) {
            ++depth;
        } else if (tag.kind == TagKind::EndIf) {
            --depth;
            if (depth == 0) {
                return tag.end_pos == trimmed.size();
            }
        }
        pos = tag.end_pos;
    }
    return false;
}

// Renders a single line (or inline fragment), recursively resolving nested
// `{{#if key}}...{{else}}...{{/if}}` and `{{key}}` tags.
void render_inline_segment(
    std::string_view text,
    std::size_t& pos,
    bool emit,
    bool stop_at_branch_end,
    const IdeInsertItem& item,
    const std::map<std::string, std::string>& values,
    std::string& out,
    TagKind& stopped_on)
{
    stopped_on = TagKind::None;
    while (pos < text.size()) {
        const std::size_t open = text.find("{{", pos);
        if (open == std::string_view::npos) {
            if (emit) out.append(text.substr(pos));
            pos = text.size();
            return;
        }
        if (emit && open > pos) {
            out.append(text.substr(pos, open - pos));
        }
        const ParsedTag tag = parse_tag_at(text, open);
        if (tag.kind == TagKind::None) {
            if (emit) out.append("{{");
            pos = open + 2;
            continue;
        }
        if (stop_at_branch_end && (tag.kind == TagKind::Else || tag.kind == TagKind::EndIf)) {
            pos = tag.end_pos;
            stopped_on = tag.kind;
            return;
        }
        pos = tag.end_pos;
        if (tag.kind == TagKind::Var) {
            if (emit) {
                out.append(lookup_template_var(item, values, tag.key));
            }
        } else if (tag.kind == TagKind::If) {
            const bool cond = emit && is_template_truthy(lookup_template_var(item, values, tag.key));
            TagKind branch_stop = TagKind::None;
            render_inline_segment(text, pos, cond, true, item, values, out, branch_stop);
            if (branch_stop == TagKind::Else) {
                TagKind end_stop = TagKind::None;
                render_inline_segment(text, pos, emit && !cond, true, item, values, out, end_stop);
            }
        }
    }
}

[[nodiscard]] std::string render_inline(
    std::string_view line,
    const IdeInsertItem& item,
    const std::map<std::string, std::string>& values)
{
    std::string out;
    out.reserve(line.size());
    std::size_t pos = 0;
    TagKind stopped = TagKind::None;
    render_inline_segment(line, pos, true, false, item, values, out, stopped);
    return out;
}

} // namespace

// ---- 64-bit ExtOs resolution (delegating directly to edk::platform) ----

edk::platform::os_mask_t resolve_library_os(const LibraryMeta& lib) noexcept {
    if (lib.platform_table) {
        const auto tbl = lib.platform_table->as_abi_table();
        return edk::platform::resolve_library_os(lib.state, &tbl);
    }
    return edk::platform::resolve_library_os(lib.state, nullptr);
}

edk::platform::ResolvedOs resolve_command_os(const LibraryMeta& lib,
                                             std::int32_t cmd_index) noexcept {
    if (cmd_index < 0 || static_cast<std::size_t>(cmd_index) >= lib.commands.size()) {
        return edk::platform::ResolvedOs{0ull, false};
    }
    const auto& cmd = lib.commands[static_cast<std::size_t>(cmd_index)];
    if (lib.platform_table) {
        const auto tbl = lib.platform_table->as_abi_table();
        return edk::platform::resolve_command_os(cmd.state, static_cast<std::uint32_t>(cmd_index), &tbl);
    }
    return edk::platform::resolve_command_os(cmd.state, static_cast<std::uint32_t>(cmd_index), nullptr);
}

edk::platform::ResolvedOs resolve_type_os(const LibraryMeta& lib,
                                          std::int32_t type_index) noexcept {
    if (type_index < 0 || static_cast<std::size_t>(type_index) >= lib.types.size()) {
        return edk::platform::ResolvedOs{0ull, false};
    }
    const auto& dt = lib.types[static_cast<std::size_t>(type_index)];
    if (lib.platform_table) {
        const auto tbl = lib.platform_table->as_abi_table();
        return edk::platform::resolve_type_os(dt.state, static_cast<std::uint32_t>(type_index), &tbl);
    }
    return edk::platform::resolve_type_os(dt.state, static_cast<std::uint32_t>(type_index), nullptr);
}

edk::platform::ResolvedOs resolve_property_os(const LibraryMeta& lib,
                                              std::int32_t type_index,
                                              std::int32_t prop_index) noexcept {
    if (type_index < 0 || static_cast<std::size_t>(type_index) >= lib.types.size()) {
        return edk::platform::ResolvedOs{0ull, false};
    }
    const auto& dt = lib.types[static_cast<std::size_t>(type_index)];
    if (prop_index < 0 || static_cast<std::size_t>(prop_index) >= dt.properties.size()) {
        return edk::platform::ResolvedOs{0ull, false};
    }
    const auto owner = resolve_type_os(lib, type_index);
    const auto& prop = dt.properties[static_cast<std::size_t>(prop_index)];
    return edk::platform::resolve_property_os(prop.state, owner.mask);
}

edk::platform::ResolvedOs resolve_event_os(const LibraryMeta& lib,
                                           std::int32_t type_index,
                                           std::int32_t event_index) noexcept {
    if (type_index < 0 || static_cast<std::size_t>(type_index) >= lib.types.size()) {
        return edk::platform::ResolvedOs{0ull, false};
    }
    const auto& dt = lib.types[static_cast<std::size_t>(type_index)];
    if (event_index < 0 || static_cast<std::size_t>(event_index) >= dt.events.size()) {
        return edk::platform::ResolvedOs{0ull, false};
    }
    const auto owner = resolve_type_os(lib, type_index);
    const auto& ev = dt.events[static_cast<std::size_t>(event_index)];
    return edk::platform::resolve_event_os(ev.state, owner.mask);
}

bool is_library_supported(const LibraryMeta& lib, edk::platform::ExtOs target_os) noexcept {
    if (target_os == edk::platform::ExtOs::None) return false;
    return edk::platform::HasOs(resolve_library_os(lib), target_os);
}

bool is_command_supported(const LibraryMeta& lib, std::int32_t cmd_index,
                          edk::platform::ExtOs target_os) noexcept {
    if (target_os == edk::platform::ExtOs::None) return false;
    if (cmd_index < 0 || static_cast<std::size_t>(cmd_index) >= lib.commands.size()) return false;
    if (!is_library_supported(lib, target_os)) return false;
    const auto resolved = resolve_command_os(lib, cmd_index);
    return resolved.explicit_mask ? edk::platform::HasOs(resolved.mask, target_os) : true;
}

bool is_type_supported(const LibraryMeta& lib, std::int32_t type_index,
                       edk::platform::ExtOs target_os) noexcept {
    if (target_os == edk::platform::ExtOs::None) return false;
    if (type_index < 0 || static_cast<std::size_t>(type_index) >= lib.types.size()) return false;
    if (!is_library_supported(lib, target_os)) return false;
    const auto& dt = lib.types[static_cast<std::size_t>(type_index)];
    const auto resolved = resolve_type_os(lib, type_index);
    if (resolved.explicit_mask) {
        return edk::platform::HasOs(resolved.mask, target_os);
    }
    const bool legacy_win_unit =
        ((dt.state & edk::abi::Raw(edk::abi::DataTypeState::WindowUnit)) != 0u) &&
        ((dt.state & edk::abi::Raw(edk::abi::DataTypeState::UniversalUnit)) == 0u);
    return legacy_win_unit ? (target_os == edk::platform::ExtOs::Windows) : true;
}

bool is_property_supported(const LibraryMeta& lib, std::int32_t type_index,
                           std::int32_t prop_index, edk::platform::ExtOs target_os) noexcept {
    if (target_os == edk::platform::ExtOs::None) return false;
    if (type_index < 0 || static_cast<std::size_t>(type_index) >= lib.types.size()) return false;
    const auto& dt = lib.types[static_cast<std::size_t>(type_index)];
    if (prop_index < 0 || static_cast<std::size_t>(prop_index) >= dt.properties.size()) return false;
    if (!is_type_supported(lib, type_index, target_os)) return false;
    const auto resolved = resolve_property_os(lib, type_index, prop_index);
    return resolved.explicit_mask ? edk::platform::HasOs(resolved.mask, target_os) : true;
}

bool is_event_supported(const LibraryMeta& lib, std::int32_t type_index,
                        std::int32_t event_index, edk::platform::ExtOs target_os) noexcept {
    if (target_os == edk::platform::ExtOs::None) return false;
    if (type_index < 0 || static_cast<std::size_t>(type_index) >= lib.types.size()) return false;
    const auto& dt = lib.types[static_cast<std::size_t>(type_index)];
    if (event_index < 0 || static_cast<std::size_t>(event_index) >= dt.events.size()) return false;
    if (!is_type_supported(lib, type_index, target_os)) return false;
    const auto resolved = resolve_event_os(lib, type_index, event_index);
    return resolved.explicit_mask ? edk::platform::HasOs(resolved.mask, target_os) : true;
}

// ---- Sparse arch_overrides resolution ----

std::optional<ResolvedCommandSignature> resolved_command_signature(
    const LibraryMeta& lib, std::int32_t cmd_index, std::string_view arch)
{
    if (cmd_index < 0 || static_cast<std::size_t>(cmd_index) >= lib.commands.size()) {
        return std::nullopt;
    }
    const auto& cmd = lib.commands[static_cast<std::size_t>(cmd_index)];
    ResolvedCommandSignature sig{};
    sig.return_type = cmd.return_type;
    sig.arg_types.reserve(cmd.args.size());
    for (const auto& arg : cmd.args) {
        sig.arg_types.push_back(arg.type);
    }

    const auto chain = collect_arch_chain(lib, arch);
    for (const ArchOverride* ov : chain) {
        for (const auto& cov : ov->commands) {
            if (cov.index != cmd_index) continue;
            if (cov.return_type.has_value()) {
                sig.return_type = *cov.return_type;
            }
            for (const auto& aov : cov.args) {
                if (aov.index >= 0 && static_cast<std::size_t>(aov.index) < sig.arg_types.size()) {
                    sig.arg_types[static_cast<std::size_t>(aov.index)] = aov.type;
                }
            }
        }
    }
    return sig;
}

std::vector<edk::abi::data_type_t> resolved_type_element_types(
    const LibraryMeta& lib, std::int32_t type_index, std::string_view arch)
{
    if (type_index < 0 || static_cast<std::size_t>(type_index) >= lib.types.size()) {
        return {};
    }
    const auto& dt = lib.types[static_cast<std::size_t>(type_index)];
    std::vector<edk::abi::data_type_t> types;
    types.reserve(dt.elements.size());
    for (const auto& el : dt.elements) {
        types.push_back(el.type);
    }

    const auto chain = collect_arch_chain(lib, arch);
    for (const ArchOverride* ov : chain) {
        for (const auto& tov : ov->types) {
            if (tov.index != type_index) continue;
            for (const auto& eov : tov.elements) {
                if (eov.index >= 0 && static_cast<std::size_t>(eov.index) < types.size()) {
                    types[static_cast<std::size_t>(eov.index)] = eov.type;
                }
            }
        }
    }
    return types;
}

// ---- Tier 1 declarative insert template rendering ----

std::string render_insert_template(const IdeInsertItem& item,
                                   const std::map<std::string, std::string>& values) {
    struct BlockFrame {
        bool parent_active = true;
        bool cond          = false;
        bool in_else       = false;

        [[nodiscard]] bool active() const noexcept {
            return parent_active && (in_else ? !cond : cond);
        }
    };

    std::vector<BlockFrame> stack;
    auto is_active = [&]() noexcept -> bool {
        return stack.empty() ? true : stack.back().active();
    };

    std::vector<std::string> rendered_lines;
    rendered_lines.reserve(item.template_lines.size());

    for (const std::string& raw_line : item.template_lines) {
        const std::string_view trimmed = trim_ascii_ws(raw_line);
        const ParsedTag whole = parse_tag_at(trimmed, 0);
        if (whole.kind != TagKind::None && whole.end_pos == trimmed.size()) {
            if (whole.kind == TagKind::If) {
                const bool parent = is_active();
                const bool cond = parent && is_template_truthy(lookup_template_var(item, values, whole.key));
                stack.push_back(BlockFrame{parent, cond, false});
                continue;
            }
            if (whole.kind == TagKind::Else) {
                if (!stack.empty() && !stack.back().in_else) {
                    stack.back().in_else = true;
                }
                continue;
            }
            if (whole.kind == TagKind::EndIf) {
                if (!stack.empty()) {
                    stack.pop_back();
                }
                continue;
            }
        }

        if (!is_active()) continue;

        const bool cond_only = is_single_line_conditional_only(trimmed);
        std::string rendered = render_inline(raw_line, item, values);
        if (cond_only && trim_ascii_ws(rendered).empty()) {
            continue;
        }
        rendered_lines.push_back(std::move(rendered));
    }

    std::string result;
    for (std::size_t i = 0; i < rendered_lines.size(); ++i) {
        if (i > 0) result.push_back('\n');
        result.append(rendered_lines[i]);
    }
    return result;
}

// ---- LibraryMetaCatalog ----

void LibraryMetaCatalog::clear() noexcept {
    libraries_.clear();
    by_guid_.clear();
    by_stem_.clear();
}

void LibraryMetaCatalog::rebuild_indices() {
    by_guid_.clear();
    by_stem_.clear();
    for (std::size_t i = 0; i < libraries_.size(); ++i) {
        const auto& lib = libraries_[i];
        const std::string stem_key = normalize_stem(lib.file_stem);
        if (!stem_key.empty()) {
            by_stem_[stem_key] = i;
        }
        const std::string guid_key = normalize_guid(lib.guid, lib.file_stem);
        if (!guid_key.empty()) {
            by_guid_[guid_key] = i;
        }
    }
}

bool LibraryMetaCatalog::add_library(LibraryMeta meta, std::string* err) {
    const std::string stem_key = normalize_stem(meta.file_stem);
    const std::string guid_key = normalize_guid(meta.guid, meta.file_stem);
    if (stem_key.empty() && guid_key.empty()) {
        if (err) *err = "LibraryMeta must have at least a non-empty guid or file_stem";
        return false;
    }

    std::optional<std::size_t> existing_idx;
    if (!stem_key.empty()) {
        if (const auto it = by_stem_.find(stem_key); it != by_stem_.end()) {
            existing_idx = it->second;
        }
    }
    if (!existing_idx && !guid_key.empty()) {
        if (const auto it = by_guid_.find(guid_key); it != by_guid_.end()) {
            const auto& prev = libraries_[it->second];
            if (stem_key.empty() || prev.file_stem.empty() ||
                normalize_stem(prev.file_stem) == stem_key) {
                existing_idx = it->second;
            }
        }
    }

    if (existing_idx) {
        libraries_[*existing_idx] = std::move(meta);
    } else {
        libraries_.push_back(std::move(meta));
    }
    rebuild_indices();
    return true;
}

bool LibraryMetaCatalog::load_file(const fs::path& path, std::string* err) {
    LibraryMeta meta;
    if (!load_library_meta_file(path, meta, err)) {
        return false;
    }
    if (meta.file_stem.empty()) {
        meta.file_stem = infer_file_stem_from_path(path);
    }
    return add_library(std::move(meta), err);
}

CatalogScanResult LibraryMetaCatalog::scan_directory(const fs::path& dir, bool recursive) {
    CatalogScanResult res{};
    std::error_code ec;
    if (!fs::exists(dir, ec) || !fs::is_directory(dir, ec)) {
        res.errors.push_back("directory does not exist or is not a directory: " + path_to_utf8(dir));
        return res;
    }

    std::vector<fs::path> candidates;
    auto consider_entry = [&](const fs::directory_entry& entry) {
        std::error_code entry_ec;
        if (!entry.is_regular_file(entry_ec) || entry_ec) return;
        const std::string fname = path_to_utf8(entry.path().filename());
        if (is_meta_json_filename(fname)) {
            candidates.push_back(entry.path());
        }
    };

    if (recursive) {
        for (fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec),
                                              end;
             !ec && it != end; it.increment(ec)) {
            consider_entry(*it);
        }
    } else {
        for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
             !ec && it != end; it.increment(ec)) {
            consider_entry(*it);
        }
    }
    if (ec) {
        res.errors.push_back("directory iteration error in " + path_to_utf8(dir) + ": " + ec.message());
    }

    std::sort(candidates.begin(), candidates.end(), [](const fs::path& a, const fs::path& b) {
        return a.generic_u8string() < b.generic_u8string();
    });

    for (const auto& file : candidates) {
        std::string err;
        if (load_file(file, &err)) {
            ++res.loaded;
        } else {
            res.errors.push_back(path_to_utf8(file) + ": " + err);
        }
    }
    return res;
}

const LibraryMeta* LibraryMetaCatalog::find_by_guid(std::string_view guid,
                                                    std::string_view hint_file_stem) const noexcept {
    if (guid.empty()) return nullptr;
    const std::string key = normalize_guid(guid, hint_file_stem);
    if (const auto it = by_guid_.find(key); it != by_guid_.end()) {
        return &libraries_[it->second];
    }
    return nullptr;
}

const LibraryMeta* LibraryMetaCatalog::find_by_stem(std::string_view file_stem) const noexcept {
    if (file_stem.empty()) return nullptr;
    const std::string key = normalize_stem(file_stem);
    if (const auto it = by_stem_.find(key); it != by_stem_.end()) {
        return &libraries_[it->second];
    }
    return nullptr;
}

const LibraryMeta* LibraryMetaCatalog::find(std::string_view guid_or_stem) const noexcept {
    if (const auto* by_s = find_by_stem(guid_or_stem)) return by_s;
    return find_by_guid(guid_or_stem);
}

bool LibraryMetaCatalog::is_library_supported(const LibraryMeta& lib,
                                              edk::platform::ExtOs target_os) const noexcept {
    return easy_libmeta::is_library_supported(lib, target_os);
}

bool LibraryMetaCatalog::is_library_supported(std::string_view guid_or_stem,
                                              edk::platform::ExtOs target_os) const noexcept {
    const auto* lib = find(guid_or_stem);
    return lib ? easy_libmeta::is_library_supported(*lib, target_os) : false;
}

bool LibraryMetaCatalog::is_command_supported(const LibraryMeta& lib, std::int32_t cmd_index,
                                              edk::platform::ExtOs target_os) const noexcept {
    return easy_libmeta::is_command_supported(lib, cmd_index, target_os);
}

bool LibraryMetaCatalog::is_command_supported(std::string_view guid_or_stem, std::int32_t cmd_index,
                                              edk::platform::ExtOs target_os) const noexcept {
    const auto* lib = find(guid_or_stem);
    return lib ? easy_libmeta::is_command_supported(*lib, cmd_index, target_os) : false;
}

bool LibraryMetaCatalog::is_type_supported(const LibraryMeta& lib, std::int32_t type_index,
                                           edk::platform::ExtOs target_os) const noexcept {
    return easy_libmeta::is_type_supported(lib, type_index, target_os);
}

bool LibraryMetaCatalog::is_type_supported(std::string_view guid_or_stem, std::int32_t type_index,
                                           edk::platform::ExtOs target_os) const noexcept {
    const auto* lib = find(guid_or_stem);
    return lib ? easy_libmeta::is_type_supported(*lib, type_index, target_os) : false;
}

bool LibraryMetaCatalog::is_property_supported(const LibraryMeta& lib, std::int32_t type_index,
                                               std::int32_t prop_index,
                                               edk::platform::ExtOs target_os) const noexcept {
    return easy_libmeta::is_property_supported(lib, type_index, prop_index, target_os);
}

bool LibraryMetaCatalog::is_property_supported(std::string_view guid_or_stem,
                                               std::int32_t type_index, std::int32_t prop_index,
                                               edk::platform::ExtOs target_os) const noexcept {
    const auto* lib = find(guid_or_stem);
    return lib ? easy_libmeta::is_property_supported(*lib, type_index, prop_index, target_os) : false;
}

bool LibraryMetaCatalog::is_event_supported(const LibraryMeta& lib, std::int32_t type_index,
                                            std::int32_t event_index,
                                            edk::platform::ExtOs target_os) const noexcept {
    return easy_libmeta::is_event_supported(lib, type_index, event_index, target_os);
}

bool LibraryMetaCatalog::is_event_supported(std::string_view guid_or_stem,
                                            std::int32_t type_index, std::int32_t event_index,
                                            edk::platform::ExtOs target_os) const noexcept {
    const auto* lib = find(guid_or_stem);
    return lib ? easy_libmeta::is_event_supported(*lib, type_index, event_index, target_os) : false;
}

std::optional<ResolvedCommandSignature> LibraryMetaCatalog::resolved_command_signature(
    const LibraryMeta& lib, std::int32_t cmd_index, std::string_view arch) const {
    return easy_libmeta::resolved_command_signature(lib, cmd_index, arch);
}

std::optional<ResolvedCommandSignature> LibraryMetaCatalog::resolved_command_signature(
    std::string_view guid_or_stem, std::int32_t cmd_index, std::string_view arch) const {
    const auto* lib = find(guid_or_stem);
    return lib ? easy_libmeta::resolved_command_signature(*lib, cmd_index, arch) : std::nullopt;
}

std::vector<edk::abi::data_type_t> LibraryMetaCatalog::resolved_type_element_types(
    const LibraryMeta& lib, std::int32_t type_index, std::string_view arch) const {
    return easy_libmeta::resolved_type_element_types(lib, type_index, arch);
}

std::vector<edk::abi::data_type_t> LibraryMetaCatalog::resolved_type_element_types(
    std::string_view guid_or_stem, std::int32_t type_index, std::string_view arch) const {
    const auto* lib = find(guid_or_stem);
    return lib ? easy_libmeta::resolved_type_element_types(*lib, type_index, arch)
               : std::vector<edk::abi::data_type_t>{};
}

std::vector<const IdeInsertItem*> LibraryMetaCatalog::all_insert_items() const {
    std::vector<const IdeInsertItem*> out;
    for (const auto& lib : libraries_) {
        for (const auto& item : lib.ide_contributes.insert_items) {
            out.push_back(&item);
        }
    }
    return out;
}

std::vector<const IdeToolContribution*> LibraryMetaCatalog::all_tools() const {
    std::vector<const IdeToolContribution*> out;
    for (const auto& lib : libraries_) {
        for (const auto& tool : lib.ide_contributes.tools) {
            out.push_back(&tool);
        }
    }
    return out;
}

std::vector<const IdeToolContribution*> LibraryMetaCatalog::all_custom_editors() const {
    std::vector<const IdeToolContribution*> out;
    for (const auto& lib : libraries_) {
        for (const auto& ed : lib.ide_contributes.custom_editors) {
            out.push_back(&ed);
        }
    }
    return out;
}

std::vector<const AttrSchemaMeta*> LibraryMetaCatalog::all_attr_schemas() const {
    std::vector<const AttrSchemaMeta*> out;
    for (const auto& lib : libraries_) {
        for (const auto& schema : lib.attr_schemas) {
            out.push_back(&schema);
        }
    }
    return out;
}

} // namespace easy_libmeta
