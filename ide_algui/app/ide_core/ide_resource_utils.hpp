#pragma once

#include "ide_project_store.hpp"
#include "edk/ids.hpp"
#include "eobjparse/project.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace easycore_ide::core {

inline std::string format_grouped_u64(uint64_t val) {
    const std::string raw = std::to_string(val);
    std::string out;
    out.reserve(raw.size() + raw.size() / 3u);
    const size_t n = raw.size();
    for (size_t i = 0; i < n; ++i) {
        if (i > 0u && ((n - i) % 3u == 0u)) out.push_back(',');
        out.push_back(raw[i]);
    }
    return out;
}

inline std::string format_res_byte_size(size_t bytes, bool verbose) {
    if (bytes == 0u) return "0 字节";
    const std::string grouped = format_grouped_u64(static_cast<uint64_t>(bytes)) + " 字节";
    if (bytes < 1024u) return grouped;
    char buf[48]{};
    if (bytes < 1024u * 1024u) {
        std::snprintf(buf, sizeof(buf), "%.1f KB", static_cast<double>(bytes) / 1024.0);
        if (verbose) return grouped + " (" + buf + ")";
        return bytes < 100000u ? grouped : std::string(buf);
    }
    std::snprintf(buf, sizeof(buf), "%.2f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    return verbose ? (grouped + " (" + buf + ")") : std::string(buf);
}

inline bool read_binary_res_file(const std::string& path_utf8,
                                 std::vector<uint8_t>& out_bytes,
                                 std::string& out_error) {
    out_bytes.clear();
    out_error.clear();
    const std::filesystem::path fsp = utf8_to_fs_path(path_utf8);
    std::ifstream ifs(fsp, std::ios::binary | std::ios::ate);
    if (!ifs) {
        out_error = "无法打开文件：" + path_utf8;
        return false;
    }
    const std::streamoff sz = ifs.tellg();
    if (sz < 0) {
        out_error = "无法读取文件大小：" + path_utf8;
        return false;
    }
    constexpr std::streamoff kMaxResBytes = static_cast<std::streamoff>(256u * 1024u * 1024u);
    if (sz > kMaxResBytes) {
        out_error = "资源文件超过 256 MB 上限（" + format_res_byte_size(static_cast<size_t>(sz), false) +
                    "），超大文件建议改为随程序外部文件读取：" + path_utf8;
        return false;
    }
    const size_t n = static_cast<size_t>(sz);
    try {
        out_bytes.resize(n);
    } catch (const std::bad_alloc&) {
        out_bytes.clear();
        out_error = "内存不足，无法加载该资源文件（" + format_res_byte_size(n, false) + "）：" + path_utf8;
        return false;
    }
    ifs.seekg(0, std::ios::beg);
    if (n > 0u) {
        ifs.read(reinterpret_cast<char*>(out_bytes.data()), static_cast<std::streamsize>(n));
        if (ifs.gcount() != static_cast<std::streamsize>(n)) {
            out_bytes.clear();
            out_error = "读取文件内容不完整：" + path_utf8;
            return false;
        }
    }
    return true;
}

inline bool write_binary_res_file(const std::string& path_utf8,
                                  const std::vector<uint8_t>& bytes,
                                  std::string& out_error) {
    out_error.clear();
    const std::filesystem::path fsp = utf8_to_fs_path(path_utf8);
    std::ofstream ofs(fsp, std::ios::binary | std::ios::trunc);
    if (!ofs) {
        out_error = "无法创建输出文件：" + path_utf8;
        return false;
    }
    if (!bytes.empty()) {
        ofs.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }
    ofs.flush();
    if (!ofs.good()) {
        out_error = "写入文件失败：" + path_utf8;
        return false;
    }
    return true;
}

inline std::string generate_unique_res_name(const eobjparse::Project& raw,
                                            edk::ids::ResourceKind /*kind*/,
                                            const char* prefix) {
    for (int idx = 1; idx < 100000; ++idx) {
        const std::string cand = std::string(prefix) + std::to_string(idx);
        bool used = false;
        for (const auto& c : raw.resource.constants) {
            if (!c.hidden && c.name == cand) {
                used = true;
                break;
            }
        }
        if (!used) return cand;
    }
    return std::string(prefix) + "_new";
}

struct WavHeaderInfo {
    bool     valid = false;
    uint16_t audio_format = 0;
    uint16_t channels = 0;
    uint32_t sample_rate = 0;
    uint32_t byte_rate = 0;
    uint16_t bits_per_sample = 0;
    uint32_t data_bytes = 0;
    double   duration_sec = 0.0;
};

inline WavHeaderInfo parse_wav_header_info(const uint8_t* data, size_t size) noexcept {
    WavHeaderInfo info;
    if (!data || size < 44u) return info;
    if (std::memcmp(data, "RIFF", 4) != 0 || std::memcmp(data + 8, "WAVE", 4) != 0) return info;
    auto rd_u16 = [](const uint8_t* p) noexcept -> uint16_t {
        return static_cast<uint16_t>(static_cast<uint16_t>(p[0]) |
                                     (static_cast<uint16_t>(p[1]) << 8u));
    };
    auto rd_u32 = [](const uint8_t* p) noexcept -> uint32_t {
        return static_cast<uint32_t>(p[0]) |
               (static_cast<uint32_t>(p[1]) << 8u) |
               (static_cast<uint32_t>(p[2]) << 16u) |
               (static_cast<uint32_t>(p[3]) << 24u);
    };
    bool has_fmt = false;
    size_t pos = 12u;
    while (pos + 8u <= size) {
        const uint8_t* hdr = data + pos;
        const uint32_t csize = rd_u32(hdr + 4u);
        const size_t body_pos = pos + 8u;
        if (csize > size - body_pos) break;
        if (std::memcmp(hdr, "fmt ", 4) == 0 && csize >= 16u) {
            const uint8_t* f = data + body_pos;
            info.audio_format = rd_u16(f + 0u);
            info.channels = rd_u16(f + 2u);
            info.sample_rate = rd_u32(f + 4u);
            info.byte_rate = rd_u32(f + 8u);
            info.bits_per_sample = rd_u16(f + 14u);
            has_fmt = (info.sample_rate > 0u);
        } else if (std::memcmp(hdr, "data", 4) == 0) {
            info.data_bytes = csize;
        }
        const size_t rem_after_chunk = (size - body_pos) - static_cast<size_t>(csize);
        const size_t pad = (csize & 1u) ? 1u : 0u;
        if (pad > rem_after_chunk) break;
        pos = body_pos + static_cast<size_t>(csize) + pad;
    }
    if (has_fmt) {
        info.valid = true;
        if (info.byte_rate > 0u && info.data_bytes > 0u) {
            info.duration_sec = static_cast<double>(info.data_bytes) / static_cast<double>(info.byte_rate);
        }
    }
    return info;
}

inline std::string format_sound_format_label(const uint8_t* data, size_t size) {
    if (!data || size == 0u) return "(未导入声音资源)";
    const char* fmt = detect_binary_resource_format(data, size, edk::ids::ResourceKind::Sound);
    const WavHeaderInfo wav = parse_wav_header_info(data, size);
    if (wav.valid) {
        char buf[96]{};
        const double khz = static_cast<double>(wav.sample_rate) / 1000.0;
        const char* tag = (wav.audio_format == 1u) ? "WAVE PCM" : "WAVE";
        if (wav.bits_per_sample > 0u) {
            std::snprintf(buf, sizeof(buf), "%s (%.1f kHz, %u-bit, %uch)",
                          tag, khz, static_cast<unsigned>(wav.bits_per_sample),
                          static_cast<unsigned>(wav.channels));
        } else {
            std::snprintf(buf, sizeof(buf), "%s (%.1f kHz, %uch)",
                          tag, khz, static_cast<unsigned>(wav.channels));
        }
        return std::string(buf);
    }
    return fmt ? std::string(fmt) : std::string("二进制声音");
}

inline std::string format_sound_size_label(const uint8_t* data, size_t size) {
    if (!data || size == 0u) return "0 字节";
    std::string out = format_res_byte_size(size, true);
    const WavHeaderInfo wav = parse_wav_header_info(data, size);
    if (wav.valid && wav.duration_sec > 0.0) {
        char buf[32]{};
        std::snprintf(buf, sizeof(buf), " (约 %.2f 秒)", wav.duration_sec);
        out += buf;
    }
    return out;
}

} // namespace easycore_ide::core
