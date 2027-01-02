#include <easy_libmeta/meta_cache.hpp>

#include "meta_json_internal.hpp"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <sstream>
#include <system_error>

namespace easy_libmeta {
namespace {

namespace fs = std::filesystem;
using namespace detail;

// ---- 标准 FIPS 180-4 SHA-256 流式实现（零外部依赖，跨平台） ----

class Sha256Hasher {
public:
    Sha256Hasher() noexcept { reset(); }

    void reset() noexcept {
        state_ = {
            0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
            0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u,
        };
        bit_len_ = 0u;
        buf_len_ = 0u;
    }

    void update(const std::uint8_t* data, std::size_t len) noexcept {
        if (!data || len == 0u) return;
        std::size_t i = 0u;
        if (buf_len_ > 0u) {
            while (i < len && buf_len_ < 64u) {
                buf_[buf_len_++] = data[i++];
            }
            if (buf_len_ == 64u) {
                compress(buf_.data());
                bit_len_ += 512u;
                buf_len_ = 0u;
            }
        }
        while (i + 64u <= len) {
            compress(data + i);
            bit_len_ += 512u;
            i += 64u;
        }
        while (i < len) {
            buf_[buf_len_++] = data[i++];
        }
    }

    [[nodiscard]] std::string final_hex() noexcept {
        const std::uint64_t total_bits = bit_len_ + static_cast<std::uint64_t>(buf_len_) * 8u;
        buf_[buf_len_++] = 0x80u;
        if (buf_len_ > 56u) {
            while (buf_len_ < 64u) buf_[buf_len_++] = 0u;
            compress(buf_.data());
            buf_len_ = 0u;
        }
        while (buf_len_ < 56u) buf_[buf_len_++] = 0u;
        for (int s = 7; s >= 0; --s) {
            buf_[buf_len_++] = static_cast<std::uint8_t>((total_bits >> (static_cast<unsigned>(s) * 8u)) & 0xFFu);
        }
        compress(buf_.data());

        static constexpr char kHex[] = "0123456789abcdef";
        std::string out;
        out.reserve(64u);
        for (std::uint32_t word : state_) {
            for (int shift = 28; shift >= 0; shift -= 4) {
                out.push_back(kHex[(word >> static_cast<unsigned>(shift)) & 0x0Fu]);
            }
        }
        return out;
    }

private:
    static constexpr std::array<std::uint32_t, 64> kRound = {
        0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
        0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
        0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
        0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
        0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
        0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
        0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
        0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
    };

    static constexpr std::uint32_t rotr(std::uint32_t x, unsigned n) noexcept {
        return (x >> n) | (x << (32u - n));
    }

    void compress(const std::uint8_t* block) noexcept {
        std::uint32_t w[64]{};
        for (std::size_t i = 0u; i < 16u; ++i) {
            w[i] = (static_cast<std::uint32_t>(block[i * 4u]) << 24u) |
                   (static_cast<std::uint32_t>(block[i * 4u + 1u]) << 16u) |
                   (static_cast<std::uint32_t>(block[i * 4u + 2u]) << 8u) |
                   static_cast<std::uint32_t>(block[i * 4u + 3u]);
        }
        for (std::size_t i = 16u; i < 64u; ++i) {
            const std::uint32_t s0 = rotr(w[i - 15u], 7u) ^ rotr(w[i - 15u], 18u) ^ (w[i - 15u] >> 3u);
            const std::uint32_t s1 = rotr(w[i - 2u], 17u) ^ rotr(w[i - 2u], 19u) ^ (w[i - 2u] >> 10u);
            w[i] = w[i - 16u] + s0 + w[i - 7u] + s1;
        }

        std::uint32_t a = state_[0];
        std::uint32_t b = state_[1];
        std::uint32_t c = state_[2];
        std::uint32_t d = state_[3];
        std::uint32_t e = state_[4];
        std::uint32_t f = state_[5];
        std::uint32_t g = state_[6];
        std::uint32_t h = state_[7];

        for (std::size_t i = 0u; i < 64u; ++i) {
            const std::uint32_t s1 = rotr(e, 6u) ^ rotr(e, 11u) ^ rotr(e, 25u);
            const std::uint32_t ch = (e & f) ^ ((~e) & g);
            const std::uint32_t temp1 = h + s1 + ch + kRound[i] + w[i];
            const std::uint32_t s0 = rotr(a, 2u) ^ rotr(a, 13u) ^ rotr(a, 22u);
            const std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const std::uint32_t temp2 = s0 + maj;

            h = g;
            g = f;
            f = e;
            e = d + temp1;
            d = c;
            c = b;
            b = a;
            a = temp1 + temp2;
        }

        state_[0] += a;
        state_[1] += b;
        state_[2] += c;
        state_[3] += d;
        state_[4] += e;
        state_[5] += f;
        state_[6] += g;
        state_[7] += h;
    }

    std::array<std::uint32_t, 8>  state_{};
    std::array<std::uint8_t, 64>  buf_{};
    std::uint64_t                 bit_len_ = 0u;
    std::size_t                   buf_len_ = 0u;
};

[[nodiscard]] std::string path_to_utf8(const fs::path& p) {
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

[[nodiscard]] fs::path utf8_to_path(std::string_view utf8) {
    return fs::path(std::u8string(reinterpret_cast<const char8_t*>(utf8.data()), utf8.size()));
}

[[nodiscard]] std::string ascii_lower(std::string_view sv) {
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

[[nodiscard]] bool is_valid_sha256_hex(std::string_view s) noexcept {
    if (s.size() != 64u) return false;
    for (char c : s) {
        const bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        if (!ok) return false;
    }
    return true;
}

[[nodiscard]] std::string normalize_guid_for_cache(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    for (char c : raw) {
        if (c == '{' || c == '}' || c == '-' || c == ' ') continue;
        if (c >= 'A' && c <= 'Z') {
            out.push_back(static_cast<char>(c - 'A' + 'a'));
        } else {
            out.push_back(c);
        }
    }
    return out;
}

void add_str_mut(yyjson_mut_doc* doc, yyjson_mut_val* obj, const char* key, std::string_view val) {
    yyjson_mut_obj_add_strncpy(doc, obj, key, val.data(), val.size());
}

} // namespace

std::string compute_sha256_hex(std::string_view bytes) {
    Sha256Hasher hasher;
    hasher.update(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size());
    return hasher.final_hex();
}

bool compute_file_sha256_hex(const fs::path& path, std::string& sha256_hex_out,
                             std::uint64_t* file_size_out, std::string* err) {
    sha256_hex_out.clear();
    if (file_size_out) *file_size_out = 0u;

    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        return fail(err, "failed to open binary for sha256: " + path_to_utf8(path));
    }

    Sha256Hasher hasher;
    std::array<char, 65536> buf{};
    std::uint64_t total_size = 0u;
    while (ifs) {
        ifs.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        const std::streamsize got = ifs.gcount();
        if (got > 0) {
            hasher.update(reinterpret_cast<const std::uint8_t*>(buf.data()), static_cast<std::size_t>(got));
            total_size += static_cast<std::uint64_t>(got);
        }
    }
    if (!ifs.eof()) {
        return fail(err, "failed to read binary for sha256: " + path_to_utf8(path));
    }

    sha256_hex_out = hasher.final_hex();
    if (file_size_out) *file_size_out = total_size;
    return true;
}

bool compute_binary_fingerprint(const fs::path& binary_path, std::string_view guid,
                                ArchBinaryFingerprint& out, std::string* err) {
    ArchBinaryFingerprint fp{};
    fp.guid = std::string(guid);
    fp.source_file = path_to_utf8(binary_path.filename());
    if (!compute_file_sha256_hex(binary_path, fp.sha256, &fp.file_size, err)) {
        return false;
    }
    out = std::move(fp);
    return true;
}

fs::path default_meta_cache_path(const fs::path& meta_json_path) {
    const fs::path dir = meta_json_path.parent_path();
    const std::string fname = path_to_utf8(meta_json_path.filename());
    const std::string lower = ascii_lower(fname);
    if (lower.empty() || lower == "lib.meta.json") {
        return dir / utf8_to_path(kMetaCacheFileName);
    }
    constexpr std::string_view kSuffix = ".meta.json";
    if (lower.size() > kSuffix.size() &&
        lower.compare(lower.size() - kSuffix.size(), kSuffix.size(), kSuffix) == 0) {
        const std::string stem = fname.substr(0u, fname.size() - kSuffix.size());
        return dir / utf8_to_path("." + stem + ".meta-cache.json");
    }
    return dir / utf8_to_path(kMetaCacheFileName);
}

bool parse_meta_cache_json(std::string_view json_utf8, MetaCacheDocument& out, std::string* err) {
    if (json_utf8.empty()) {
        return fail(err, "empty .meta-cache.json input");
    }

    yyjson_read_err rerr{};
    std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> doc(
        yyjson_read_opts(const_cast<char*>(json_utf8.data()), json_utf8.size(),
                         kJsoncReadFlags, nullptr, &rerr),
        &yyjson_doc_free);
    if (!doc) {
        return fail(err, std::string("meta-cache JSON parse error at byte ") + std::to_string(rerr.pos) +
                             ": " + (rerr.msg ? rerr.msg : "unknown error"));
    }

    yyjson_val* root = yyjson_doc_get_root(doc.get());
    if (!root || !yyjson_is_obj(root)) {
        return fail(err, ".meta-cache.json root must be a JSON object");
    }

    yyjson_val* sv = yyjson_obj_get(root, "schema_version");
    if (!sv || !yyjson_is_uint(sv)) {
        return fail(err, "missing or invalid required integer field: schema_version");
    }
    const std::uint64_t ver = yyjson_get_uint(sv);
    if (ver != kMetaCacheSchemaVersion) {
        return fail(err, "unsupported meta-cache schema_version: " + std::to_string(ver));
    }

    MetaCacheDocument parsed{};
    parsed.schema_version = static_cast<std::uint32_t>(ver);
    if (!read_opt_string(root, "file_stem", parsed.file_stem, err, "root")) return false;
    if (!read_opt_string(root, "guid", parsed.guid, err, "root")) return false;

    yyjson_val* arches = yyjson_obj_get(root, "arches");
    if (arches && !yyjson_is_null(arches)) {
        if (!yyjson_is_obj(arches)) {
            return fail(err, "arches must be an object");
        }
        std::size_t idx = 0u;
        std::size_t max = 0u;
        yyjson_val* k = nullptr;
        yyjson_val* v = nullptr;
        yyjson_obj_foreach(arches, idx, max, k, v) {
            const std::string arch_name(get_sv(k));
            const std::string ctx = "arches." + arch_name;
            if (!yyjson_is_obj(v)) {
                return fail(err, ctx + " must be an object");
            }
            ArchBinaryFingerprint fp{};
            if (!read_opt_string(v, "guid", fp.guid, err, ctx)) return false;
            if (!read_opt_unsigned(v, "file_size", fp.file_size, err, ctx)) return false;
            if (!read_opt_string(v, "sha256", fp.sha256, err, ctx)) return false;
            if (!read_opt_string(v, "source_file", fp.source_file, err, ctx)) return false;
            if (!fp.sha256.empty()) {
                if (!is_valid_sha256_hex(fp.sha256)) {
                    return fail(err, ctx + ".sha256 must be a 64-character hex string");
                }
                fp.sha256 = ascii_lower(fp.sha256);
            }
            parsed.arches.emplace(arch_name, std::move(fp));
        }
    }

    out = std::move(parsed);
    return true;
}

std::string write_meta_cache_json(const MetaCacheDocument& doc, bool pretty) {
    std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)> jdoc(
        yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    if (!jdoc) return {};

    yyjson_mut_doc* d = jdoc.get();
    yyjson_mut_val* root = yyjson_mut_obj(d);
    yyjson_mut_doc_set_root(d, root);

    yyjson_mut_obj_add_uint(d, root, "schema_version", doc.schema_version);
    if (!doc.file_stem.empty()) {
        add_str_mut(d, root, "file_stem", doc.file_stem);
    }
    if (!doc.guid.empty()) {
        add_str_mut(d, root, "guid", doc.guid);
    }

    yyjson_mut_val* arches = yyjson_mut_obj(d);
    for (const auto& [arch_name, fp] : doc.arches) {
        yyjson_mut_val* entry = yyjson_mut_obj(d);
        add_str_mut(d, entry, "guid", fp.guid);
        yyjson_mut_obj_add_uint(d, entry, "file_size", fp.file_size);
        add_str_mut(d, entry, "sha256", ascii_lower(fp.sha256));
        if (!fp.source_file.empty()) {
            add_str_mut(d, entry, "source_file", fp.source_file);
        }
        yyjson_mut_obj_add(arches, yyjson_mut_strncpy(d, arch_name.data(), arch_name.size()), entry);
    }
    yyjson_mut_obj_add_val(d, root, "arches", arches);

    const yyjson_write_flag wflags = pretty ? YYJSON_WRITE_PRETTY_TWO_SPACES : YYJSON_WRITE_NOFLAG;
    std::size_t len = 0u;
    yyjson_write_err werr{};
    std::unique_ptr<char, decltype(&std::free)> raw(
        yyjson_mut_write_opts(d, wflags, nullptr, &len, &werr), &std::free);
    if (!raw) return {};

    std::string out(raw.get(), len);
    if (pretty) out.push_back('\n');
    return out;
}

bool load_meta_cache_file(const fs::path& path, MetaCacheDocument& out, std::string* err) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        return fail(err, "failed to open meta-cache file: " + path_to_utf8(path));
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    if (!ifs && !ifs.eof()) {
        return fail(err, "failed to read meta-cache file: " + path_to_utf8(path));
    }
    return parse_meta_cache_json(oss.str(), out, err);
}

bool save_meta_cache_file(const fs::path& path, const MetaCacheDocument& doc,
                          bool pretty, std::string* err) {
    const std::string json = write_meta_cache_json(doc, pretty);
    if (json.empty()) {
        return fail(err, "failed to serialize MetaCacheDocument to JSON");
    }
    std::error_code ec;
    if (path.has_parent_path() && !path.parent_path().empty()) {
        fs::create_directories(path.parent_path(), ec);
        if (ec) {
            return fail(err, "failed to create parent directory: " + ec.message());
        }
    }

    fs::path tmp_path = path;
    tmp_path += utf8_to_path(".tmp");
    {
        std::ofstream ofs(tmp_path, std::ios::binary | std::ios::trunc);
        if (!ofs) {
            return fail(err, "failed to open temporary meta-cache file: " + path_to_utf8(tmp_path));
        }
        ofs.write(json.data(), static_cast<std::streamsize>(json.size()));
        if (!ofs) {
            return fail(err, "failed to write temporary meta-cache file: " + path_to_utf8(tmp_path));
        }
    }

    fs::rename(tmp_path, path, ec);
    if (ec) {
        std::error_code copy_ec;
        fs::copy_file(tmp_path, path, fs::copy_options::overwrite_existing, copy_ec);
        std::error_code rm_ec;
        fs::remove(tmp_path, rm_ec);
        if (copy_ec) {
            return fail(err, "failed to replace meta-cache file: " + copy_ec.message());
        }
    }
    return true;
}

bool fingerprint_matches(const ArchBinaryFingerprint& cached,
                         const ArchBinaryFingerprint& current,
                         bool check_guid) noexcept {
    if (cached.sha256.empty() || current.sha256.empty()) return false;
    if (cached.file_size != current.file_size) return false;
    if (!ascii_iequals(cached.sha256, current.sha256)) return false;
    if (check_guid && !cached.guid.empty() && !current.guid.empty()) {
        if (normalize_guid_for_cache(cached.guid) != normalize_guid_for_cache(current.guid)) {
            return false;
        }
    }
    return true;
}

bool is_arch_cache_hit(const MetaCacheDocument& cache, std::string_view arch,
                       const ArchBinaryFingerprint& current, bool check_guid) noexcept {
    if (arch.empty()) return false;
    if (const auto it = cache.arches.find(std::string(arch)); it != cache.arches.end()) {
        return fingerprint_matches(it->second, current, check_guid);
    }
    const std::string lower = ascii_lower(arch);
    for (const auto& [k, v] : cache.arches) {
        if (ascii_lower(k) == lower) {
            return fingerprint_matches(v, current, check_guid);
        }
    }
    return false;
}

bool is_meta_cache_fresh(const fs::path& cache_path,
                         const fs::path& meta_json_path,
                         const std::map<std::string, fs::path>& arch_binaries,
                         std::string_view expected_guid,
                         std::map<std::string, ArchBinaryFingerprint>* computed_out,
                         std::string* err) {
    if (computed_out) computed_out->clear();
    if (arch_binaries.empty()) {
        if (err) *err = "arch_binaries is empty";
        return false;
    }

    std::map<std::string, ArchBinaryFingerprint> current_fps;
    for (const auto& [arch, bin_path] : arch_binaries) {
        ArchBinaryFingerprint fp{};
        if (!compute_binary_fingerprint(bin_path, expected_guid, fp, err)) {
            return false;
        }
        current_fps.emplace(arch, std::move(fp));
    }
    if (computed_out) *computed_out = current_fps;

    std::error_code ec;
    if (!fs::is_regular_file(meta_json_path, ec) || ec) {
        if (err) *err = "target meta file does not exist: " + path_to_utf8(meta_json_path);
        return false;
    }

    MetaCacheDocument cached{};
    if (!load_meta_cache_file(cache_path, cached, err)) {
        return false;
    }

    if (cached.arches.size() != current_fps.size()) {
        if (err) *err = "meta-cache architecture set changed";
        return false;
    }

    if (!expected_guid.empty() && !cached.guid.empty() &&
        normalize_guid_for_cache(cached.guid) != normalize_guid_for_cache(expected_guid)) {
        if (err) *err = "meta-cache top-level guid mismatch";
        return false;
    }

    for (const auto& [arch, fp] : current_fps) {
        if (!is_arch_cache_hit(cached, arch, fp, /*check_guid=*/!expected_guid.empty())) {
            if (err) *err = "meta-cache fingerprint mismatch for arch: " + arch;
            return false;
        }
    }
    return true;
}

} // namespace easy_libmeta
