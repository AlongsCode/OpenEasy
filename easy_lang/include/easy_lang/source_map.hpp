#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace easy_lang {

struct SourceLocation {
    std::string file;
    uint32_t line = 0;
    uint32_t col = 0;

    [[nodiscard]] bool valid() const noexcept { return !file.empty() && line > 0; }
    [[nodiscard]] bool operator==(const SourceLocation&) const = default;
};

struct StatementSourceEntry {
    uint32_t orig_stmt_offset = 0;
    uint32_t line = 0;
    uint32_t col = 0;
    uint32_t span_bytes = 0;

    [[nodiscard]] bool operator==(const StatementSourceEntry&) const = default;
};

struct HandlerSourceMap {
    uint32_t handler_id = 0;
    std::string name;
    uint32_t file_index = 0;
    uint32_t decl_line = 0;
    uint32_t decl_col = 0;
    std::vector<StatementSourceEntry> statements; // Sorted ascending by orig_stmt_offset
};

struct SymbolSourceEntry {
    uint32_t file_index = 0;
    uint32_t line = 0;
    uint32_t col = 0;
};

struct HandlerOffset {
    uint32_t handler_id = 0;
    uint32_t orig_stmt_offset = 0;
    uint32_t resolved_line = 0;
};

[[nodiscard]] std::string format_source_location(const SourceLocation& loc);
[[nodiscard]] std::string normalize_posix_path(std::string_view path);

struct SourceMap {
    uint32_t version = 1;
    std::string project_root = ".";
    std::vector<std::string> files;
    std::map<uint32_t, HandlerSourceMap> handlers;
    std::map<uint32_t, SymbolSourceEntry> symbols;
    std::map<std::string, SourceLocation> declarations;

    void clear();
    uint32_t intern_file(std::string_view file);

    void set_handler(uint32_t handler_id, std::string name, const SourceLocation& decl_loc);
    void add_statement(uint32_t handler_id,
                       uint32_t orig_stmt_offset,
                       const SourceLocation& loc,
                       uint32_t span_bytes = 0);
    void add_symbol(uint32_t symbol_id, const SourceLocation& loc);
    void add_declaration(std::string key, SourceLocation loc);

    [[nodiscard]] std::optional<SourceLocation> find_statement(uint32_t handler_id,
                                                               uint32_t orig_stmt_offset,
                                                               bool exact_only = false) const;
    [[nodiscard]] std::optional<SourceLocation> find_handler(uint32_t handler_id) const;
    [[nodiscard]] std::optional<SourceLocation> find_symbol(uint32_t symbol_id) const;
    [[nodiscard]] std::optional<SourceLocation> find_declaration(std::string_view key) const;
    [[nodiscard]] std::optional<HandlerOffset> find_breakpoint(std::string_view file, uint32_t line) const;

    [[nodiscard]] std::string to_json(bool pretty = true) const;
    [[nodiscard]] static bool from_json(std::string_view jsonc_utf8,
                                        SourceMap& out,
                                        std::string* error = nullptr);
};

} // namespace easy_lang
