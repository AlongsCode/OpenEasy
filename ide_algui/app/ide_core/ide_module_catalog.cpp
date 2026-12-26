#include "ide_core/ide_module_catalog.hpp"
#include "ide_core/ide_pinyin.hpp"
#include "ide_core/ide_settings.hpp"
#include "ide_core/ide_text_utils.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <mutex>
#include <unordered_set>

namespace easycore_ide::core {

namespace fs = std::filesystem;

namespace {

struct CachedModuleMeta {
    uint64_t           file_size = 0;
    int64_t            mtime_ns = 0;
    std::string        password_used;
    ModuleCatalogEntry entry;
};

std::mutex& catalog_cache_mutex() {
    static std::mutex m;
    return m;
}

std::unordered_map<std::string, CachedModuleMeta>& catalog_cache_map() {
    static std::unordered_map<std::string, CachedModuleMeta> cache;
    return cache;
}

std::string to_lower_ascii_str(std::string_view sv) {
    std::string out(sv);
    for (char& ch : out) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
    return out;
}

bool ends_with_ec_icase(std::string_view sv) noexcept {
    return sv.size() >= 3u &&
           sv[sv.size() - 3u] == '.' &&
           (sv[sv.size() - 2u] == 'e' || sv[sv.size() - 2u] == 'E') &&
           (sv[sv.size() - 1u] == 'c' || sv[sv.size() - 1u] == 'C');
}

std::string strip_ec_extension(std::string_view sv) {
    if (ends_with_ec_icase(sv)) sv.remove_suffix(3u);
    return std::string(sv);
}

std::string extract_filename_part(std::string_view sv) {
    const size_t slash = sv.find_last_of("/\\");
    if (slash != std::string_view::npos) sv.remove_prefix(slash + 1u);
    if (!sv.empty() && sv.front() == '$') sv.remove_prefix(1u);
    return std::string(sv);
}

void collect_summary_symbols(const EcModuleSummary& sum, std::vector<std::string>& out) {
    out.clear();
    std::unordered_set<std::string> seen;
    auto push = [&](const std::string& name) {
        if (name.empty()) return;
        if (seen.insert(name).second) out.push_back(name);
    };
    for (const auto& s : sum.public_subs) push(s.name);
    for (const auto& s : sum.public_classes) push(s.name);
    for (const auto& s : sum.public_types) push(s.name);
    for (const auto& s : sum.public_consts) push(s.name);
    for (const auto& s : sum.public_dlls) push(s.name);
}

int score_symbol_match(const SymbolMatchResult& mr) noexcept {
    if (!mr) return 0;
    if (mr.score > 0) return static_cast<int>(mr.score);
    switch (mr.kind) {
        case SymbolMatchKind::Exact:               return 100;
        case SymbolMatchKind::Prefix:              return 85;
        case SymbolMatchKind::EnglishExact:        return 82;
        case SymbolMatchKind::PinyinInitialsExact: return 78;
        case SymbolMatchKind::PinyinFullExact:     return 76;
        case SymbolMatchKind::PinyinMixedExact:    return 74;
        case SymbolMatchKind::EnglishPrefix:       return 70;
        case SymbolMatchKind::PinyinInitialsPrefix:return 68;
        case SymbolMatchKind::PinyinSyllablePrefix:return 65;
        case SymbolMatchKind::Substring:           return 58;
        case SymbolMatchKind::EnglishSubstring:    return 52;
        default:                                   return 0;
    }
}

bool compare_version_tuples(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b) noexcept {
    const size_t n = std::max(a.size(), b.size());
    for (size_t i = 0; i < n; ++i) {
        const uint32_t va = i < a.size() ? a[i] : 0u;
        const uint32_t vb = i < b.size() ? b[i] : 0u;
        if (va != vb) return va < vb;
    }
    return false;
}

} // namespace

std::string lookup_saved_module_password(
    const std::unordered_map<std::string, std::string>& saved_passwords,
    std::string_view ec_path_utf8,
    std::string_view mod_name_utf8) {
    if (saved_passwords.empty()) return {};
    auto try_key = [&](std::string_view raw) -> std::string {
        const std::string k = normalize_ide_module_pref_key(raw);
        if (k.empty()) return {};
        if (const auto it = saved_passwords.find(k); it != saved_passwords.end() && !it->second.empty()) {
            return it->second;
        }
        return {};
    };
    if (auto pw = try_key(ec_path_utf8); !pw.empty()) return pw;
    const std::string fname = extract_filename_part(ec_path_utf8);
    if (auto pw = try_key(fname); !pw.empty()) return pw;
    if (auto pw = try_key(strip_ec_extension(fname)); !pw.empty()) return pw;
    if (!mod_name_utf8.empty()) {
        if (auto pw = try_key(mod_name_utf8); !pw.empty()) return pw;
    }
    return {};
}

void invalidate_local_ec_module_cache() {
    std::lock_guard<std::mutex> lk(catalog_cache_mutex());
    catalog_cache_map().clear();
}

std::vector<ModuleCatalogEntry> scan_local_ec_modules(
    const std::vector<std::string>& search_dirs,
    const std::unordered_map<std::string, std::string>& saved_passwords,
    bool index_symbols) {
    std::vector<ModuleCatalogEntry> out;
    std::unordered_set<std::string> seen_paths;

    for (const auto& dir_u8 : search_dirs) {
        if (dir_u8.empty()) continue;
        const fs::path dir = utf8_to_fs_path(dir_u8);
        std::error_code ec;
        if (!fs::is_directory(dir, ec) || ec) continue;

        for (const auto& ent : fs::directory_iterator(dir, ec)) {
            if (ec) break;
            if (!ent.is_regular_file(ec) || ec) continue;
            const fs::path p = ent.path().lexically_normal();
            const std::string fname = fs_path_to_utf8(p.filename());
            if (!ends_with_ec_icase(fname)) continue;
            const std::string path_u8 = fs_path_to_utf8(p);
            const std::string key = normalize_ide_module_pref_key(path_u8);
            if (!seen_paths.insert(key).second) continue;

            std::error_code sz_ec, tm_ec;
            const uint64_t fsize = ent.file_size(sz_ec);
            const auto wt = ent.last_write_time(tm_ec);
            const int64_t mtime_ns = tm_ec ? 0 : static_cast<int64_t>(wt.time_since_epoch().count());
            const std::string pw = lookup_saved_module_password(saved_passwords, path_u8, strip_ec_extension(fname));

            ModuleCatalogEntry item;
            bool cache_hit = false;
            if (index_symbols) {
                std::lock_guard<std::mutex> lk(catalog_cache_mutex());
                auto& cmap = catalog_cache_map();
                if (const auto it = cmap.find(key); it != cmap.end()) {
                    if (it->second.file_size == fsize &&
                        it->second.mtime_ns == mtime_ns &&
                        it->second.password_used == pw) {
                        item = it->second.entry;
                        cache_hit = true;
                    }
                }
            }

            if (!cache_hit) {
                item.path = path_u8;
                item.file_name = fname;
                item.display_name = strip_ec_extension(fname);
                item.file_size = fsize;
                item.mtime_ns = mtime_ns;

                if (index_symbols) {
                    EcModuleSummary sum;
                    std::string err;
                    const bool ok = inspect_ec_module_file(path_u8, pw, sum, err);
                    if (ok && sum.loaded) {
                        if (!sum.name.empty()) item.display_name = sum.name;
                        item.version = sum.version;
                        item.author = sum.author;
                        item.description = sum.description;
                        item.encrypted = sum.was_encrypted;
                        item.unlocked = true;
                        item.is_legacy = (sum.runtime_kind == EcRuntimeKind::Legacy);
                        item.suspected_decompiled = sum.suspected_decompiled_recompiled;
                        collect_summary_symbols(sum, item.public_symbols);
                    } else if (sum.needs_password || sum.wrong_password || sum.protected_module) {
                        item.encrypted = true;
                        item.unlocked = false;
                        item.is_legacy = (sum.runtime_kind == EcRuntimeKind::Legacy);
                    }

                    std::lock_guard<std::mutex> lk(catalog_cache_mutex());
                    catalog_cache_map()[key] = CachedModuleMeta{fsize, mtime_ns, pw, item};
                }
            }

            out.push_back(std::move(item));
        }
    }

    std::sort(out.begin(), out.end(), [](const ModuleCatalogEntry& a, const ModuleCatalogEntry& b) {
        return to_lower_ascii_str(a.file_name) < to_lower_ascii_str(b.file_name);
    });
    return out;
}

std::vector<ModuleSearchHit> search_module_catalog(
    const std::vector<ModuleCatalogEntry>& entries,
    std::string_view query_utf8) {
    const std::string_view q = trim_ascii_sv(query_utf8);
    std::vector<ModuleSearchHit> hits;
    if (q.empty()) {
        hits.reserve(entries.size());
        for (size_t i = 0; i < entries.size(); ++i) {
            hits.push_back(ModuleSearchHit{i, 100, {}});
        }
        return hits;
    }

    const std::string q_lower = to_lower_ascii_str(q);
    auto contains_icase = [&](std::string_view hay) -> bool {
        if (q_lower.empty() || hay.size() < q_lower.size()) return false;
        return to_lower_ascii_str(hay).find(q_lower) != std::string::npos;
    };

    for (size_t i = 0; i < entries.size(); ++i) {
        const auto& e = entries[i];
        int best = 0;
        std::string matched_sym;

        const auto mk_name = match_symbol_utf8(e.display_name, strip_ec_extension(e.file_name), q);
        if (mk_name) {
            best = std::max(best, score_symbol_match(mk_name) + 1000);
        }
        const auto mk_file = match_symbol_utf8(e.file_name, {}, q);
        if (mk_file) {
            best = std::max(best, score_symbol_match(mk_file) + 950);
        }
        if (best == 0 && (contains_icase(e.file_name) || contains_icase(e.display_name))) {
            best = 900;
        }

        // 若未直接命中模块名，也搜索该模块内部公开命令/类/常量名（支持未引用 .ec 按命令搜模块）
        if (best == 0) {
            int best_sym_score = 0;
            std::string best_sym;
            for (const auto& sym : e.public_symbols) {
                const auto mk_sym = match_symbol_utf8(sym, {}, q);
                if (mk_sym) {
                    const int sc = score_symbol_match(mk_sym);
                    if (sc > best_sym_score) {
                        best_sym_score = sc;
                        best_sym = sym;
                        if (mk_sym.kind == SymbolMatchKind::Exact) break;
                    }
                } else if (best_sym_score < 200 && contains_icase(sym)) {
                    best_sym_score = 200;
                    best_sym = sym;
                }
            }
            if (best_sym_score > best) {
                best = best_sym_score;
                matched_sym = std::move(best_sym);
            }
        }

        if (best > 0) {
            hits.push_back(ModuleSearchHit{i, best, std::move(matched_sym)});
        }
    }

    std::stable_sort(hits.begin(), hits.end(), [&](const ModuleSearchHit& a, const ModuleSearchHit& b) {
        if (a.score != b.score) return a.score > b.score;
        return to_lower_ascii_str(entries[a.entry_index].file_name) <
               to_lower_ascii_str(entries[b.entry_index].file_name);
    });
    return hits;
}

std::string normalize_module_stem_for_match(std::string_view name_or_path_utf8) {
    std::string s = strip_ec_extension(extract_filename_part(trim_ascii_sv(name_or_path_utf8)));
    if (s.empty()) return {};

    // 剥离尾部 `.ert` 迁移后缀（例如 `精易模块[v11.1.5].ert.ec`）
    if (s.size() > 4u && to_lower_ascii_str(std::string_view(s).substr(s.size() - 4u)) == ".ert") {
        s.resize(s.size() - 4u);
    }

    // 剥离常见括号版本段：`[v11.1.5]`、`【v11.1.5】`、`(v2.0)`、`（v2.0）`
    auto strip_bracket_suffix = [&](std::string_view open, std::string_view close) {
        for (;;) {
            const size_t pos = s.find(open);
            if (pos == std::string::npos) break;
            const size_t end = s.find(close, pos + open.size());
            if (end == std::string::npos) {
                s.resize(pos);
                break;
            }
            s.erase(pos, end + close.size() - pos);
        }
    };
    strip_bracket_suffix("[", "]");
    strip_bracket_suffix("(", ")");
    strip_bracket_suffix("【", "】");
    strip_bracket_suffix("（", "）");

    // 剥离尾部版本号（如 `_v1.33`、`-V2.0`、` v9.1`、`v11.1.5`、`1.3.2`）
    auto is_digit = [](char c) noexcept { return c >= '0' && c <= '9'; };
    while (!s.empty()) {
        // 去除尾部分隔符和空白
        while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '_' ||
                              s.back() == '-' || s.back() == '.')) {
            s.pop_back();
        }
        if (s.empty()) break;

        // 检查末尾是否为 `[vV]?[0-9]+(\.[0-9]+)*`
        size_t p = s.size();
        bool has_digit = false;
        while (p > 0 && (is_digit(s[p - 1]) || s[p - 1] == '.')) {
            if (is_digit(s[p - 1])) has_digit = true;
            --p;
        }
        if (!has_digit) break;
        const size_t num_start = p;
        bool had_v = false;
        if (p > 0 && (s[p - 1] == 'v' || s[p - 1] == 'V')) {
            --p;
            had_v = true;
        }
        const bool had_dot = (s.find('.', num_start) != std::string::npos);
        const bool sep_before = (p == 0 || s[p - 1] == '_' || s[p - 1] == '-' ||
                                 s[p - 1] == ' ' || static_cast<unsigned char>(s[p - 1]) >= 0x80u);
        // 若带 v/V 或含点号（如 1.33 / v2），且前面有非空基名，则剥离该版本尾缀
        if (p > 0 && (had_v || had_dot) && sep_before) {
            s.resize(p);
            continue;
        }
        break;
    }

    // 去除剩余空格/下划线/短横线并转小写 ASCII
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == ' ' || c == '\t' || c == '_' || c == '-' || c == '.') continue;
        if (c >= 'A' && c <= 'Z') out.push_back(static_cast<char>(c - 'A' + 'a'));
        else out.push_back(static_cast<char>(c));
    }
    return out;
}

std::vector<uint32_t> extract_module_version_tuple(std::string_view name_or_path_utf8) {
    const std::string s = strip_ec_extension(extract_filename_part(trim_ascii_sv(name_or_path_utf8)));
    std::vector<uint32_t> best;
    const size_t n = s.size();
    for (size_t i = 0; i < n; ) {
        const bool is_v = (s[i] == 'v' || s[i] == 'V') && i + 1 < n && std::isdigit(static_cast<unsigned char>(s[i + 1]));
        const bool is_d = std::isdigit(static_cast<unsigned char>(s[i])) != 0;
        if (!is_v && !is_d) {
            ++i;
            continue;
        }
        size_t j = is_v ? (i + 1) : i;
        std::vector<uint32_t> cur;
        while (j < n && std::isdigit(static_cast<unsigned char>(s[j]))) {
            uint32_t num = 0;
            while (j < n && std::isdigit(static_cast<unsigned char>(s[j]))) {
                num = num * 10u + static_cast<uint32_t>(s[j] - '0');
                ++j;
            }
            cur.push_back(num);
            if (j < n && s[j] == '.' && j + 1 < n && std::isdigit(static_cast<unsigned char>(s[j + 1]))) {
                ++j;
            } else {
                break;
            }
        }
        // 优先取带 v/V 或含多段版本号（如 11.1.5）的数字组
        if (!cur.empty() && (is_v || cur.size() >= 2u || best.empty())) {
            if (cur.size() > best.size() || (cur.size() == best.size() && compare_version_tuples(best, cur))) {
                best = std::move(cur);
            }
        }
        i = std::max(i + 1, j);
    }
    return best;
}

std::optional<ModuleAutoMatchResult> find_best_module_replacement(
    std::string_view missing_name_utf8,
    std::string_view missing_path_utf8,
    const std::vector<ModuleCatalogEntry>& candidates) {
    if (candidates.empty()) return std::nullopt;

    const std::string target_fname_low = to_lower_ascii_str(extract_filename_part(missing_path_utf8));
    const std::string target_stem_from_path = normalize_module_stem_for_match(missing_path_utf8);
    const std::string target_stem_from_name = normalize_module_stem_for_match(missing_name_utf8);
    const std::string primary_stem = !target_stem_from_path.empty() ? target_stem_from_path : target_stem_from_name;
    if (primary_stem.empty() && target_fname_low.empty()) return std::nullopt;

    // 1. 精确文件名匹配优先
    for (const auto& c : candidates) {
        if (!target_fname_low.empty() && to_lower_ascii_str(c.file_name) == target_fname_low) {
            return ModuleAutoMatchResult{c.path, c.file_name, "按同名文件匹配"};
        }
    }

    // 2. 版本无关基名匹配（如 精易模块[v9.1.0].ec -> 精易模块[v11.1.5].ec），多版本优先选最高版本
    struct ScoredCand {
        const ModuleCatalogEntry* entry = nullptr;
        int                       tier = 0; // 3 = exact stem, 2 = display_name stem, 1 = prefix stem
        bool                      prefer_ert = false;
        std::vector<uint32_t>     ver;
    };
    std::vector<ScoredCand> matches;
    for (const auto& c : candidates) {
        const std::string c_file_stem = normalize_module_stem_for_match(c.file_name);
        const std::string c_disp_stem = normalize_module_stem_for_match(c.display_name);

        int tier = 0;
        if (!primary_stem.empty() && c_file_stem == primary_stem) {
            tier = 3;
        } else if (!target_stem_from_name.empty() &&
                   (c_file_stem == target_stem_from_name || c_disp_stem == target_stem_from_name)) {
            tier = 2;
        } else if (!primary_stem.empty() && primary_stem.size() >= 4u &&
                   (c_file_stem.starts_with(primary_stem) || primary_stem.starts_with(c_file_stem))) {
            tier = 1;
        }
        if (tier == 0) continue;

        auto ver = extract_module_version_tuple(c.file_name);
        if (ver.empty() && !c.version.empty()) ver = extract_module_version_tuple(c.version);
        matches.push_back(ScoredCand{&c, tier, !c.is_legacy, std::move(ver)});
    }

    if (matches.empty()) return std::nullopt;

    std::sort(matches.begin(), matches.end(), [](const ScoredCand& a, const ScoredCand& b) {
        if (a.tier != b.tier) return a.tier > b.tier;
        if (a.prefer_ert != b.prefer_ert) return a.prefer_ert;
        if (compare_version_tuples(a.ver, b.ver)) return false;
        if (compare_version_tuples(b.ver, a.ver)) return true;
        return a.entry->mtime_ns > b.entry->mtime_ns;
    });

    const auto& win = matches.front();
    std::string reason = win.tier >= 2 ? "按模块基名智能匹配最新版" : "按模块前缀模糊匹配";
    if (!win.ver.empty()) {
        reason += " (v";
        for (size_t i = 0; i < win.ver.size(); ++i) {
            if (i > 0) reason.push_back('.');
            reason += std::to_string(win.ver[i]);
        }
        reason.push_back(')');
    }
    return ModuleAutoMatchResult{win.entry->path, win.entry->file_name, std::move(reason)};
}

} // namespace easycore_ide::core
