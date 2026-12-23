#pragma once
#include <string_view>

namespace eobjparse {
namespace library_identity {
constexpr char lower(char c) noexcept {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
}
constexpr bool equal(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (lower(a[i]) != lower(b[i])) return false;
    return true;
}
constexpr std::string_view stem(std::string_view path) noexcept {
    path.remove_prefix(path.find_last_of("/\\") + 1);
    if (path.size() >= 4 && (equal(path.substr(path.size()-4), ".fne") ||
                            equal(path.substr(path.size()-4), ".fnr"))) path.remove_suffix(4);
    return path;
}
// EPL 5.9 reused two GUIDs. Only the original filenames qualify for an alias.
inline constexpr std::string_view mysql_guid = "7F54B9CE8887428dBA9CEEB94CEF4C72";
inline constexpr std::string_view vector_guid = "730FA7B73AAB409a8554F9553CF2DD87";
inline constexpr std::string_view xplib_guid = "C8DC5E2D48DB4967B7FDDB6E6816E454";
inline constexpr std::string_view twain_guid = "064F904F7E3042C7AB1F506C05BA5A11";

constexpr bool matches(std::string_view value, std::string_view compact) noexcept {
    size_t i = 0;
    for (char c : value) {
        if (c == '{' || c == '}' || c == '-') continue;
        if (i == compact.size() || lower(c) != lower(compact[i++])) return false;
    }
    return i == compact.size();
}
constexpr bool shared_guid(std::string_view guid) noexcept {
    return matches(guid, mysql_guid) || matches(guid, vector_guid);
}
constexpr std::string_view canonical(std::string_view file, std::string_view guid) noexcept {
    if (equal(stem(file), "xplib") && matches(guid, mysql_guid)) return xplib_guid;
    if (equal(stem(file), "twain") && matches(guid, vector_guid)) return twain_guid;
    return guid;
}
constexpr bool same(std::string_view file, std::string_view guid,
                    std::string_view otherFile, std::string_view otherGuid) noexcept {
    if (guid.empty() || otherGuid.empty()) return false;
    if (shared_guid(guid) || shared_guid(otherGuid)) {
        if (stem(file).empty() || !equal(stem(file), stem(otherFile))) return false;
        guid = canonical(file, guid);
        otherGuid = canonical(otherFile, otherGuid);
    }
    return equal(guid, otherGuid);
}
static_assert(!same("xplib", mysql_guid, "mysql", mysql_guid));
static_assert(same("lib/XPliB.fne", mysql_guid, "xplib", xplib_guid));
static_assert(!same("mysql", mysql_guid, "mysql", xplib_guid));
static_assert(!same("twain", vector_guid, "EVectorAFrame", vector_guid));
static_assert(same("twain", twain_guid, "TWAIN.fnr", vector_guid));
static_assert(!same("twain", mysql_guid, "twain", twain_guid));
static_assert(same("renamed", "A1", "original", "a1"));
}
}
