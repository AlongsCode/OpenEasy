#include "easy_lang/source_map.hpp"

#include <yyjson.h>

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstdlib>

namespace easy_lang {

namespace {

constexpr yyjson_read_flag kJsoncReadFlags =
    YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;

std::string_view strip_bom(std::string_view s) noexcept {
    if (s.size() >= 3 &&
        static_cast<unsigned char>(s[0]) == 0xEFu &&
        static_cast<unsigned char>(s[1]) == 0xBBu &&
        static_cast<unsigned char>(s[2]) == 0xBFu) {
        return s.substr(3);
    }
    return s;
}

std::string format_hex_id(uint32_t id) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "0x%08X", static_cast<unsigned>(id));
    return std::string(buf);
}

bool parse_u32_id(std::string_view key, uint32_t& out) noexcept {
    int base = 10;
    if (key.starts_with("0x") || key.starts_with("0X")) {
        base = 16;
        key.remove_prefix(2);
    }
    if (key.empty()) return false;
    uint32_t val = 0;
    const auto res = std::from_chars(key.data(), key.data() + key.size(), val, base);
    if (res.ec != std::errc{} || res.ptr != key.data() + key.size()) return false;
    out = val;
    return true;
}

uint32_t get_u32_field(yyjson_val* obj, const char* key, uint32_t def = 0) noexcept {
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (!v || !yyjson_is_num(v)) return def;
    if (yyjson_is_uint(v)) return static_cast<uint32_t>(yyjson_get_uint(v));
    if (yyjson_is_sint(v)) {
        const int64_t s = yyjson_get_sint(v);
        return s >= 0 ? static_cast<uint32_t>(s) : def;
    }
    return def;
}

std::string get_str_field(yyjson_val* obj, const char* key, std::string_view def = {}) {
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (!v || !yyjson_is_str(v)) return std::string(def);
    const char* s = yyjson_get_str(v);
    return s ? std::string(s, yyjson_get_len(v)) : std::string(def);
}

} // namespace

std::string format_source_location(const SourceLocation& loc) {
    if (!loc.valid()) return {};
    if (loc.col > 0) {
        return loc.file + ":" + std::to_string(loc.line) + ":" + std::to_string(loc.col);
    }
    return loc.file + ":" + std::to_string(loc.line);
}

std::string normalize_posix_path(std::string_view path) {
    std::string out;
    out.reserve(path.size());
    bool prev_slash = false;
    for (const char ch : path) {
        const char c = (ch == '\\') ? '/' : ch;
        if (c == '/') {
            if (!prev_slash) out.push_back('/');
            prev_slash = true;
        } else {
            out.push_back(c);
            prev_slash = false;
        }
    }
    while (out.starts_with("./")) {
        out.erase(0, 2);
    }
    return out;
}

void SourceMap::clear() {
    version = 1;
    project_root = ".";
    files.clear();
    handlers.clear();
    symbols.clear();
    declarations.clear();
}

uint32_t SourceMap::intern_file(std::string_view file) {
    const std::string norm = normalize_posix_path(file);
    for (size_t i = 0; i < files.size(); ++i) {
        if (files[i] == norm) return static_cast<uint32_t>(i);
    }
    files.push_back(norm);
    return static_cast<uint32_t>(files.size() - 1);
}

void SourceMap::set_handler(uint32_t handler_id, std::string name, const SourceLocation& decl_loc) {
    auto& h = handlers[handler_id];
    h.handler_id = handler_id;
    h.name = std::move(name);
    h.file_index = intern_file(decl_loc.file);
    h.decl_line = decl_loc.line;
    h.decl_col = decl_loc.col;
}

void SourceMap::add_statement(uint32_t handler_id,
                              uint32_t orig_stmt_offset,
                              const SourceLocation& loc,
                              uint32_t span_bytes) {
    auto& h = handlers[handler_id];
    h.handler_id = handler_id;
    if (!loc.file.empty()) {
        const uint32_t idx = intern_file(loc.file);
        if (h.decl_line == 0 && h.statements.empty()) {
            h.file_index = idx;
        }
    }

    const StatementSourceEntry entry{orig_stmt_offset, loc.line, loc.col, span_bytes};
    auto it = std::lower_bound(
        h.statements.begin(), h.statements.end(), orig_stmt_offset,
        [](const StatementSourceEntry& e, uint32_t off) { return e.orig_stmt_offset < off; });
    if (it != h.statements.end() && it->orig_stmt_offset == orig_stmt_offset) {
        *it = entry;
    } else {
        h.statements.insert(it, entry);
    }
}

void SourceMap::add_symbol(uint32_t symbol_id, const SourceLocation& loc) {
    symbols[symbol_id] = SymbolSourceEntry{
        intern_file(loc.file),
        loc.line,
        loc.col,
    };
}

void SourceMap::add_declaration(std::string key, SourceLocation loc) {
    loc.file = normalize_posix_path(loc.file);
    if (!loc.file.empty()) {
        (void)intern_file(loc.file);
    }
    declarations[std::move(key)] = std::move(loc);
}

std::optional<SourceLocation> SourceMap::find_statement(uint32_t handler_id,
                                                        uint32_t orig_stmt_offset,
                                                        bool exact_only) const {
    const auto hit = handlers.find(handler_id);
    if (hit == handlers.end()) return std::nullopt;
    const auto& h = hit->second;
    if (h.file_index >= files.size() || h.statements.empty()) return std::nullopt;

    auto it = std::upper_bound(
        h.statements.begin(), h.statements.end(), orig_stmt_offset,
        [](uint32_t off, const StatementSourceEntry& e) { return off < e.orig_stmt_offset; });
    if (it == h.statements.begin()) return std::nullopt;
    --it;
    if (exact_only && it->orig_stmt_offset != orig_stmt_offset) return std::nullopt;
    return SourceLocation{files[h.file_index], it->line, it->col};
}

std::optional<SourceLocation> SourceMap::find_handler(uint32_t handler_id) const {
    const auto hit = handlers.find(handler_id);
    if (hit == handlers.end()) return std::nullopt;
    const auto& h = hit->second;
    if (h.file_index >= files.size() || h.decl_line == 0) return std::nullopt;
    return SourceLocation{files[h.file_index], h.decl_line, h.decl_col};
}

std::optional<SourceLocation> SourceMap::find_symbol(uint32_t symbol_id) const {
    const auto it = symbols.find(symbol_id);
    if (it == symbols.end() || it->second.file_index >= files.size()) return std::nullopt;
    return SourceLocation{files[it->second.file_index], it->second.line, it->second.col};
}

std::optional<SourceLocation> SourceMap::find_declaration(std::string_view key) const {
    const auto it = declarations.find(std::string(key));
    if (it == declarations.end()) return std::nullopt;
    return it->second;
}

std::optional<HandlerOffset> SourceMap::find_breakpoint(std::string_view file, uint32_t line) const {
    const std::string norm = normalize_posix_path(file);
    std::optional<uint32_t> target_file_idx;
    for (size_t i = 0; i < files.size(); ++i) {
        if (files[i] == norm) {
            target_file_idx = static_cast<uint32_t>(i);
            break;
        }
    }
    if (!target_file_idx.has_value()) return std::nullopt;

    std::optional<HandlerOffset> best;
    for (const auto& [hid, h] : handlers) {
        if (h.file_index != *target_file_idx) continue;
        for (const auto& st : h.statements) {
            if (st.line >= line) {
                if (!best.has_value() || st.line < best->resolved_line ||
                    (st.line == best->resolved_line && st.orig_stmt_offset < best->orig_stmt_offset)) {
                    best = HandlerOffset{hid, st.orig_stmt_offset, st.line};
                }
            }
        }
    }
    return best;
}

std::string SourceMap::to_json(bool pretty) const {
    yyjson_mut_doc* doc = yyjson_mut_doc_new(nullptr);
    if (!doc) return {};

    yyjson_mut_val* root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);

    yyjson_mut_obj_add_uint(doc, root, "version", version);
    yyjson_mut_obj_add_strcpy(doc, root, "projectRoot", project_root.c_str());

    yyjson_mut_val* files_arr = yyjson_mut_arr(doc);
    for (const auto& f : files) {
        yyjson_mut_arr_add_strncpy(doc, files_arr, f.data(), f.size());
    }
    yyjson_mut_obj_add_val(doc, root, "files", files_arr);

    yyjson_mut_val* handlers_obj = yyjson_mut_obj(doc);
    for (const auto& [hid, h] : handlers) {
        const std::string hex = format_hex_id(hid);
        yyjson_mut_val* hobj = yyjson_mut_obj(doc);
        yyjson_mut_obj_add_strncpy(doc, hobj, "name", h.name.data(), h.name.size());
        yyjson_mut_obj_add_uint(doc, hobj, "fileIndex", h.file_index);
        yyjson_mut_obj_add_uint(doc, hobj, "declLine", h.decl_line);
        yyjson_mut_obj_add_uint(doc, hobj, "declCol", h.decl_col);

        yyjson_mut_val* stmts = yyjson_mut_arr(doc);
        for (const auto& s : h.statements) {
            yyjson_mut_val* sobj = yyjson_mut_obj(doc);
            yyjson_mut_obj_add_uint(doc, sobj, "origStmtOffset", s.orig_stmt_offset);
            yyjson_mut_obj_add_uint(doc, sobj, "line", s.line);
            yyjson_mut_obj_add_uint(doc, sobj, "col", s.col);
            yyjson_mut_obj_add_uint(doc, sobj, "spanBytes", s.span_bytes);
            yyjson_mut_arr_append(stmts, sobj);
        }
        yyjson_mut_obj_add_val(doc, hobj, "statements", stmts);

        yyjson_mut_val* k = yyjson_mut_strncpy(doc, hex.data(), hex.size());
        yyjson_mut_obj_add(handlers_obj, k, hobj);
    }
    yyjson_mut_obj_add_val(doc, root, "handlers", handlers_obj);

    yyjson_mut_val* symbols_obj = yyjson_mut_obj(doc);
    for (const auto& [sid, sym] : symbols) {
        const std::string hex = format_hex_id(sid);
        yyjson_mut_val* sobj = yyjson_mut_obj(doc);
        yyjson_mut_obj_add_uint(doc, sobj, "fileIndex", sym.file_index);
        yyjson_mut_obj_add_uint(doc, sobj, "line", sym.line);
        yyjson_mut_obj_add_uint(doc, sobj, "col", sym.col);

        yyjson_mut_val* k = yyjson_mut_strncpy(doc, hex.data(), hex.size());
        yyjson_mut_obj_add(symbols_obj, k, sobj);
    }
    yyjson_mut_obj_add_val(doc, root, "symbols", symbols_obj);

    if (!declarations.empty()) {
        yyjson_mut_val* decls_obj = yyjson_mut_obj(doc);
        for (const auto& [key, loc] : declarations) {
            yyjson_mut_val* dobj = yyjson_mut_obj(doc);
            yyjson_mut_obj_add_strncpy(doc, dobj, "file", loc.file.data(), loc.file.size());
            yyjson_mut_obj_add_uint(doc, dobj, "line", loc.line);
            yyjson_mut_obj_add_uint(doc, dobj, "col", loc.col);

            yyjson_mut_val* k = yyjson_mut_strncpy(doc, key.data(), key.size());
            yyjson_mut_obj_add(decls_obj, k, dobj);
        }
        yyjson_mut_obj_add_val(doc, root, "declarations", decls_obj);
    }

    const yyjson_write_flag flags = pretty ? YYJSON_WRITE_PRETTY_TWO_SPACES : YYJSON_WRITE_NOFLAG;
    size_t len = 0;
    char* raw = yyjson_mut_write(doc, flags, &len);
    std::string out;
    if (raw) {
        out.assign(raw, len);
        std::free(raw);
    }
    yyjson_mut_doc_free(doc);
    if (pretty && !out.empty() && out.back() != '\n') out.push_back('\n');
    return out;
}

bool SourceMap::from_json(std::string_view jsonc_utf8, SourceMap& out, std::string* error) {
    const std::string_view clean = strip_bom(jsonc_utf8);
    yyjson_read_err err{};
    yyjson_doc* doc = yyjson_read_opts(
        const_cast<char*>(clean.data()), clean.size(), kJsoncReadFlags, nullptr, &err);
    if (!doc) {
        if (error) {
            *error = std::string("SourceMap JSONC 解析失败 (byte ") + std::to_string(err.pos) + "): " +
                     (err.msg ? err.msg : "unknown error");
        }
        return false;
    }

    yyjson_val* root = yyjson_doc_get_root(doc);
    if (!root || !yyjson_is_obj(root)) {
        yyjson_doc_free(doc);
        if (error) *error = "SourceMap 根节点必须是 JSON 对象";
        return false;
    }

    SourceMap parsed;
    parsed.version = get_u32_field(root, "version", 1);
    parsed.project_root = get_str_field(root, "projectRoot", ".");

    if (yyjson_val* files_val = yyjson_obj_get(root, "files"); files_val && yyjson_is_arr(files_val)) {
        size_t idx = 0, max = 0;
        yyjson_val* item = nullptr;
        yyjson_arr_foreach(files_val, idx, max, item) {
            if (yyjson_is_str(item)) {
                const char* s = yyjson_get_str(item);
                parsed.files.push_back(normalize_posix_path(std::string_view(s, yyjson_get_len(item))));
            }
        }
    }

    if (yyjson_val* handlers_val = yyjson_obj_get(root, "handlers"); handlers_val && yyjson_is_obj(handlers_val)) {
        size_t idx = 0, max = 0;
        yyjson_val* k = nullptr;
        yyjson_val* v = nullptr;
        yyjson_obj_foreach(handlers_val, idx, max, k, v) {
            uint32_t hid = 0;
            if (!yyjson_is_str(k) || !yyjson_is_obj(v)) continue;
            if (!parse_u32_id(std::string_view(yyjson_get_str(k), yyjson_get_len(k)), hid)) continue;

            HandlerSourceMap hm;
            hm.handler_id = hid;
            hm.name = get_str_field(v, "name");
            hm.file_index = get_u32_field(v, "fileIndex", 0);
            hm.decl_line = get_u32_field(v, "declLine", 0);
            hm.decl_col = get_u32_field(v, "declCol", 0);

            if (yyjson_val* stmts = yyjson_obj_get(v, "statements"); stmts && yyjson_is_arr(stmts)) {
                size_t si = 0, smax = 0;
                yyjson_val* item = nullptr;
                yyjson_arr_foreach(stmts, si, smax, item) {
                    if (!yyjson_is_obj(item)) continue;
                    StatementSourceEntry se;
                    se.orig_stmt_offset = get_u32_field(item, "origStmtOffset", 0);
                    se.line = get_u32_field(item, "line", 0);
                    se.col = get_u32_field(item, "col", 0);
                    se.span_bytes = get_u32_field(item, "spanBytes", 0);
                    hm.statements.push_back(se);
                }
                std::sort(hm.statements.begin(), hm.statements.end(),
                          [](const StatementSourceEntry& a, const StatementSourceEntry& b) {
                              return a.orig_stmt_offset < b.orig_stmt_offset;
                          });
            }
            parsed.handlers[hid] = std::move(hm);
        }
    }

    if (yyjson_val* syms_val = yyjson_obj_get(root, "symbols"); syms_val && yyjson_is_obj(syms_val)) {
        size_t idx = 0, max = 0;
        yyjson_val* k = nullptr;
        yyjson_val* v = nullptr;
        yyjson_obj_foreach(syms_val, idx, max, k, v) {
            uint32_t sid = 0;
            if (!yyjson_is_str(k) || !yyjson_is_obj(v)) continue;
            if (!parse_u32_id(std::string_view(yyjson_get_str(k), yyjson_get_len(k)), sid)) continue;
            parsed.symbols[sid] = SymbolSourceEntry{
                get_u32_field(v, "fileIndex", 0),
                get_u32_field(v, "line", 0),
                get_u32_field(v, "col", 0),
            };
        }
    }

    if (yyjson_val* decls_val = yyjson_obj_get(root, "declarations"); decls_val && yyjson_is_obj(decls_val)) {
        size_t idx = 0, max = 0;
        yyjson_val* k = nullptr;
        yyjson_val* v = nullptr;
        yyjson_obj_foreach(decls_val, idx, max, k, v) {
            if (!yyjson_is_str(k) || !yyjson_is_obj(v)) continue;
            const std::string key(yyjson_get_str(k), yyjson_get_len(k));
            SourceLocation loc;
            loc.file = normalize_posix_path(get_str_field(v, "file"));
            loc.line = get_u32_field(v, "line", 0);
            loc.col = get_u32_field(v, "col", 0);
            parsed.declarations[key] = std::move(loc);
        }
    }

    yyjson_doc_free(doc);
    out = std::move(parsed);
    return true;
}

} // namespace easy_lang
