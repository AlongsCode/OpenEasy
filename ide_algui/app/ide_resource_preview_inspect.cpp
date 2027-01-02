#include "ide_resource_preview.hpp"
#include "ide_core/ide_lib_hint_table.hpp"
#include "ide_core/ide_resource_utils.hpp"
#include "platform/ec_os_platform.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

namespace easycore_ide {

namespace {

uint16_t rd_u16_le(const uint8_t* p) noexcept {
    return static_cast<uint16_t>(static_cast<uint16_t>(p[0]) |
                                 (static_cast<uint16_t>(p[1]) << 8u));
}

uint16_t rd_u16_be(const uint8_t* p) noexcept {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8u) |
                                 static_cast<uint16_t>(p[1]));
}

uint32_t rd_u32_le(const uint8_t* p) noexcept {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8u) |
           (static_cast<uint32_t>(p[2]) << 16u) |
           (static_cast<uint32_t>(p[3]) << 24u);
}

uint32_t rd_u32_be(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24u) |
           (static_cast<uint32_t>(p[1]) << 16u) |
           (static_cast<uint32_t>(p[2]) << 8u) |
           static_cast<uint32_t>(p[3]);
}

bool is_empty_resource_span(std::span<const uint8_t> s) noexcept {
    if (s.empty()) return true;
    return s.size() == 4u && s[0] == 0u && s[1] == 0u && s[2] == 0u && s[3] == 0u;
}

bool parse_jpeg_dimensions(const uint8_t* data, size_t size, int32_t& out_w, int32_t& out_h) noexcept {
    if (!data || size < 4u || data[0] != 0xFFu || data[1] != 0xD8u) return false;
    size_t pos = 2u;
    while (pos + 4u <= size) {
        if (data[pos] != 0xFFu) {
            ++pos;
            continue;
        }
        while (pos < size && data[pos] == 0xFFu) ++pos;
        if (pos >= size) break;
        const uint8_t marker = data[pos++];
        if (marker == 0xD9u || marker == 0xDAu) break; // EOI / SOS
        if (marker == 0x01u || (marker >= 0xD0u && marker <= 0xD7u)) continue;
        if (pos + 2u > size) break;
        const uint16_t seg_len = rd_u16_be(data + pos);
        if (seg_len < 2u || pos + seg_len > size) break;
        const bool is_sof = (marker >= 0xC0u && marker <= 0xCFu) &&
                            marker != 0xC4u && marker != 0xC8u && marker != 0xCCu;
        if (is_sof && seg_len >= 7u && pos + 7u <= size) {
            out_h = static_cast<int32_t>(rd_u16_be(data + pos + 3u));
            out_w = static_cast<int32_t>(rd_u16_be(data + pos + 5u));
            return out_w > 0 && out_h > 0;
        }
        pos += seg_len;
    }
    return false;
}

bool parse_webp_dimensions(const uint8_t* data, size_t size, int32_t& out_w, int32_t& out_h) noexcept {
    if (!data || size < 20u) return false;
    if (std::memcmp(data, "RIFF", 4u) != 0 || std::memcmp(data + 8u, "WEBP", 4u) != 0) return false;
    if (std::memcmp(data + 12u, "VP8X", 4u) == 0 && size >= 30u) {
        const uint32_t w_m1 = static_cast<uint32_t>(data[24u]) |
                              (static_cast<uint32_t>(data[25u]) << 8u) |
                              (static_cast<uint32_t>(data[26u]) << 16u);
        const uint32_t h_m1 = static_cast<uint32_t>(data[27u]) |
                              (static_cast<uint32_t>(data[28u]) << 8u) |
                              (static_cast<uint32_t>(data[29u]) << 16u);
        out_w = static_cast<int32_t>(w_m1 + 1u);
        out_h = static_cast<int32_t>(h_m1 + 1u);
        return out_w > 0 && out_h > 0;
    }
    if (std::memcmp(data + 12u, "VP8L", 4u) == 0 && size >= 25u && data[20u] == 0x2Fu) {
        const uint32_t bits = rd_u32_le(data + 21u);
        out_w = static_cast<int32_t>((bits & 0x3FFFu) + 1u);
        out_h = static_cast<int32_t>(((bits >> 14u) & 0x3FFFu) + 1u);
        return out_w > 0 && out_h > 0;
    }
    if (std::memcmp(data + 12u, "VP8 ", 4u) == 0 && size >= 30u &&
        data[23u] == 0x9Du && data[24u] == 0x01u && data[25u] == 0x2Au) {
        out_w = static_cast<int32_t>(rd_u16_le(data + 26u) & 0x3FFFu);
        out_h = static_cast<int32_t>(rd_u16_le(data + 28u) & 0x3FFFu);
        return out_w > 0 && out_h > 0;
    }
    return false;
}

bool is_valid_utf8_text_sample(const uint8_t* data, size_t size, size_t& out_offset) noexcept {
    if (!data || size == 0u) return false;
    out_offset = 0u;
    if (size >= 3u && data[0] == 0xEFu && data[1] == 0xBBu && data[2] == 0xBFu) {
        out_offset = 3u;
    }
    const size_t scan_end = std::min<size_t>(size, out_offset + 512u);
    if (out_offset >= scan_end) return false;
    size_t printable = 0u;
    size_t total_cp = 0u;
    for (size_t i = out_offset; i < scan_end;) {
        const uint8_t c = data[i];
        if (c == 0u) return false;
        if (c < 0x80u) {
            if (c < 0x20u && c != '\t' && c != '\r' && c != '\n' && c != '\f' && c != '\v') {
                return false;
            }
            ++printable;
            ++total_cp;
            ++i;
            continue;
        }
        size_t need = 0u;
        if ((c & 0xE0u) == 0xC0u) need = 2u;
        else if ((c & 0xF0u) == 0xE0u) need = 3u;
        else if ((c & 0xF8u) == 0xF0u) need = 4u;
        else return false;
        if (i + need > scan_end) {
            if (scan_end < size) break; // 截断在 512 字节边界的多字节字符允许跳过
            return false;
        }
        for (size_t k = 1u; k < need; ++k) {
            if ((data[i + k] & 0xC0u) != 0x80u) return false;
        }
        ++printable;
        ++total_cp;
        i += need;
    }
    return total_cp > 0u && printable == total_cp;
}

std::string build_utf8_excerpt(const uint8_t* data, size_t size, size_t start_off, size_t max_bytes = 96u) {
    if (!data || start_off >= size) return {};
    std::string out;
    out.reserve(std::min<size_t>(size - start_off, max_bytes) + 8u);
    size_t i = start_off;
    bool truncated = false;
    while (i < size) {
        const uint8_t c = data[i];
        if (c == '\r' || c == '\n') {
            if (c == '\r' && i + 1u < size && data[i + 1u] == '\n') i += 2u;
            else ++i;
            static constexpr std::string_view kSep = " ↵ ";
            if (out.size() + kSep.size() > max_bytes) {
                truncated = true;
                break;
            }
            out.append(kSep);
            continue;
        }
        size_t step = 1u;
        if ((c & 0xE0u) == 0xC0u) step = 2u;
        else if ((c & 0xF0u) == 0xE0u) step = 3u;
        else if ((c & 0xF8u) == 0xF0u) step = 4u;
        if (i + step > size) break;
        if (out.size() + step > max_bytes) {
            truncated = true;
            break;
        }
        out.append(reinterpret_cast<const char*>(data + i), step);
        i += step;
    }
    if (truncated) out += "…";
    return out;
}

std::vector<std::string> build_hex_ascii_lines(std::span<const uint8_t> payload, size_t max_bytes = 32u) {
    std::vector<std::string> lines;
    const size_t n = std::min(payload.size(), max_bytes);
    if (n == 0u) return lines;
    for (size_t row = 0u; row < n; row += 16u) {
        const size_t count = std::min<size_t>(16u, n - row);
        std::string hex;
        std::string ascii;
        hex.reserve(54u);
        ascii.reserve(18u);
        for (size_t i = 0u; i < 16u; ++i) {
            if (i == 8u) hex.push_back(' ');
            if (i < count) {
                char buf[4]{};
                std::snprintf(buf, sizeof(buf), "%02X ", static_cast<unsigned>(payload[row + i]));
                hex.append(buf);
                const uint8_t b = payload[row + i];
                ascii.push_back((b >= 0x20u && b <= 0x7Eu) ? static_cast<char>(b) : '.');
            } else {
                hex.append("   ");
            }
        }
        lines.push_back(hex + "| " + ascii);
    }
    return lines;
}

bool looks_like_svg_payload(std::string_view sv) noexcept {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n')) {
        sv.remove_prefix(1u);
    }
    if (sv.starts_with("<svg") || sv.starts_with("<SVG")) return true;
    if (sv.starts_with("<?xml")) {
        const std::string_view head = sv.substr(0u, std::min<size_t>(sv.size(), 512u));
        return head.find("<svg") != std::string_view::npos || head.find("<SVG") != std::string_view::npos;
    }
    return false;
}

bool looks_like_mpeg_audio_frame(const uint8_t* data, size_t size, edk::ids::ResourceKind res_kind) noexcept {
    if (!data || size < 4u) return false;
    if (data[0] != 0xFFu || (data[1] & 0xE0u) != 0xE0u) return false;
    const uint8_t version = (data[1] >> 3u) & 0x03u;
    const uint8_t layer = (data[1] >> 1u) & 0x03u;
    const uint8_t bitrate = (data[2] >> 4u) & 0x0Fu;
    const uint8_t sample = (data[2] >> 2u) & 0x03u;
    if (version == 1u || layer == 0u || bitrate == 0x0Fu || sample == 3u) return false;
    return res_kind == edk::ids::ResourceKind::Sound || size >= 128u;
}

void classify_non_media_payload(const uint8_t* data, size_t size, ResourcePayloadSummary& out) {
    // 1) Windows PE / 驱动 / 动态库 (.exe / .dll / .sys)
    if (size >= 2u && data[0] == 'M' && data[1] == 'Z') {
        out.category = ResourcePayloadCategory::Binary;
        if (size >= 0x40u) {
            const uint32_t pe_off = rd_u32_le(data + 0x3Cu);
            if (pe_off >= 0x40u && pe_off + 24u <= size && std::memcmp(data + pe_off, "PE\0\0", 4u) == 0) {
                const uint16_t machine = rd_u16_le(data + pe_off + 4u);
                const uint16_t opt_size = rd_u16_le(data + pe_off + 20u);
                const uint16_t chars = rd_u16_le(data + pe_off + 22u);
                const char* arch = (machine == 0x8664u) ? "x64"
                                 : (machine == 0x014Cu) ? "x86"
                                 : (machine == 0xAA64u) ? "ARM64"
                                                        : "";
                uint16_t subsystem = 0u;
                if (opt_size >= 70u && pe_off + 24u + 70u <= size) {
                    const uint16_t opt_magic = rd_u16_le(data + pe_off + 24u);
                    if (opt_magic == 0x010Bu || opt_magic == 0x020Bu) {
                        subsystem = rd_u16_le(data + pe_off + 24u + 68u);
                    }
                }
                if (subsystem == 1u) {
                    out.format_tag = "PE/SYS";
                    out.format_detail = "Windows PE / 驱动 (.sys)";
                } else if ((chars & 0x2000u) != 0u) {
                    out.format_tag = "PE/DLL";
                    out.format_detail = "Windows PE / 动态库 (.dll)";
                } else {
                    out.format_tag = "PE/EXE";
                    out.format_detail = "Windows PE / 可执行程序 (.exe/.dll/.sys)";
                }
                if (arch[0] != '\0') {
                    out.format_detail += " · ";
                    out.format_detail += arch;
                }
                return;
            }
        }
        out.format_tag = "PE/MZ";
        out.format_detail = "Windows PE / 驱动 (.exe/.dll/.sys)";
        return;
    }

    // 2) ZIP / 压缩归档
    if (size >= 4u && data[0] == 'P' && data[1] == 'K' &&
        ((data[2] == 0x03u && data[3] == 0x04u) ||
         (data[2] == 0x05u && data[3] == 0x06u) ||
         (data[2] == 0x07u && data[3] == 0x08u))) {
        out.category = ResourcePayloadCategory::Binary;
        out.format_tag = "ZIP";
        out.format_detail = "ZIP 压缩包 (.zip)";
        return;
    }
    if (size >= 6u && data[0] == 0x37u && data[1] == 0x7Au && data[2] == 0xBCu &&
        data[3] == 0xAFu && data[4] == 0x27u && data[5] == 0x1Cu) {
        out.category = ResourcePayloadCategory::Binary;
        out.format_tag = "7Z";
        out.format_detail = "7-Zip 压缩包 (.7z)";
        return;
    }
    if (size >= 6u && std::memcmp(data, "Rar!\x1A\x07", 6u) == 0) {
        out.category = ResourcePayloadCategory::Binary;
        out.format_tag = "RAR";
        out.format_detail = "RAR 压缩包 (.rar)";
        return;
    }
    if (size >= 3u && data[0] == 0x1Fu && data[1] == 0x8Bu && data[2] == 0x08u) {
        out.category = ResourcePayloadCategory::Binary;
        out.format_tag = "GZIP";
        out.format_detail = "GZIP 压缩数据 (.gz)";
        return;
    }
    if (size >= 4u && data[0] == 0x28u && data[1] == 0xB5u && data[2] == 0x2Fu && data[3] == 0xFDu) {
        out.category = ResourcePayloadCategory::Binary;
        out.format_tag = "ZSTD";
        out.format_detail = "Zstandard 压缩数据 (.zst)";
        return;
    }

    // 3) ELF / Mach-O / PDF / SQLite / 易语言 .e/.ec
    if (size >= 5u && data[0] == 0x7Fu && data[1] == 'E' && data[2] == 'L' && data[3] == 'F') {
        out.category = ResourcePayloadCategory::Binary;
        out.format_tag = "ELF";
        out.format_detail = (data[4] == 2u) ? "Linux ELF 二进制 (64位)"
                          : (data[4] == 1u) ? "Linux ELF 二进制 (32位)"
                                            : "Linux ELF 二进制";
        return;
    }
    if (size >= 4u &&
        ((data[0] == 0xFEu && data[1] == 0xEDu && data[2] == 0xFAu && (data[3] == 0xCEu || data[3] == 0xCFu)) ||
         ((data[0] == 0xCEu || data[0] == 0xCFu) && data[1] == 0xFAu && data[2] == 0xEDu && data[3] == 0xFEu))) {
        out.category = ResourcePayloadCategory::Binary;
        out.format_tag = "MACH-O";
        out.format_detail = "macOS Mach-O 二进制";
        return;
    }
    if (size >= 5u && std::memcmp(data, "%PDF-", 5u) == 0) {
        out.category = ResourcePayloadCategory::Binary;
        out.format_tag = "PDF";
        out.format_detail = "PDF 文档 (.pdf)";
        return;
    }
    if (size >= 16u && std::memcmp(data, "SQLite format 3\0", 16u) == 0) {
        out.category = ResourcePayloadCategory::Binary;
        out.format_tag = "SQLITE";
        out.format_detail = "SQLite 数据库";
        return;
    }
    if (size >= 4u && (std::memcmp(data, "CNWT", 4u) == 0 || std::memcmp(data, "WTLE", 4u) == 0)) {
        out.category = ResourcePayloadCategory::Binary;
        out.format_tag = "E/EC";
        out.format_detail = "易语言工程/模块 (.e/.ec)";
        return;
    }

    // 4) UTF-8 文本 / JSON / XML
    size_t text_off = 0u;
    if (is_valid_utf8_text_sample(data, size, text_off)) {
        const std::string_view sv(reinterpret_cast<const char*>(data + text_off),
                                  std::min<size_t>(size - text_off, 512u));
        std::string_view trimmed = sv;
        while (!trimmed.empty() &&
               (trimmed.front() == ' ' || trimmed.front() == '\t' ||
                trimmed.front() == '\r' || trimmed.front() == '\n')) {
            trimmed.remove_prefix(1u);
        }
        out.category = ResourcePayloadCategory::Text;
        out.text_excerpt = build_utf8_excerpt(data, size, text_off);
        if (!trimmed.empty() && (trimmed.front() == '{' || trimmed.front() == '[')) {
            out.format_tag = "JSON";
            out.format_detail = "JSON / UTF-8 文本";
        } else if (trimmed.starts_with("<?xml") || trimmed.starts_with("<")) {
            out.format_tag = "XML";
            out.format_detail = "XML / HTML 文本";
        } else {
            out.format_tag = "UTF-8";
            out.format_detail = "UTF-8 文本数据";
        }
        return;
    }

    out.category = ResourcePayloadCategory::Binary;
    out.format_tag = "BIN";
    out.format_detail = "任意二进制载荷";
}

} // namespace

ResourcePayloadSummary inspect_binary_resource_payload(
    uint32_t res_id,
    std::string_view name,
    edk::ids::ResourceKind res_kind,
    bool is_public,
    std::string_view remark,
    std::span<const uint8_t> payload) {
    ResourcePayloadSummary out;
    out.res_id = res_id;
    out.res_kind = res_kind;
    out.name = std::string(name);
    out.is_public = is_public;
    out.remark = std::string(remark);
    out.action_hint = (res_kind == edk::ids::ResourceKind::Sound)
        ? "双击试听/属性"
        : "双击打开图片/资源属性";

    if (is_empty_resource_span(payload)) {
        out.category = ResourcePayloadCategory::Empty;
        out.format_tag = "空";
        out.format_detail = "空资源（尚未导入数据）";
        out.size_bytes = 0u;
        out.size_human = "0 字节";
        return out;
    }

    const uint8_t* data = payload.data();
    const size_t size = payload.size();
    out.size_bytes = size;
    out.size_human = core::format_res_byte_size(size, true);
    out.hex_lines = build_hex_ascii_lines(payload, 32u);

    char md5_buf[33]{};
    ec_md5_hex(data, size, md5_buf);
    out.md5_hex = md5_buf;
    out.md5_prefix = out.md5_hex.substr(0u, std::min<size_t>(out.md5_hex.size(), 12u));

    // ---- 1) 真实图片格式识别 ----
    if (size >= 8u && data[0] == 0x89u && data[1] == 'P' && data[2] == 'N' && data[3] == 'G' &&
        data[4] == 0x0Du && data[5] == 0x0Au && data[6] == 0x1Au && data[7] == 0x0Au) {
        out.category = ResourcePayloadCategory::Image;
        out.format_tag = "PNG";
        out.format_detail = "PNG 图像";
        if (size >= 24u && std::memcmp(data + 12u, "IHDR", 4u) == 0) {
            out.image_width = static_cast<int32_t>(rd_u32_be(data + 16u));
            out.image_height = static_cast<int32_t>(rd_u32_be(data + 20u));
        }
        return out;
    }
    if (size >= 3u && data[0] == 0xFFu && data[1] == 0xD8u && data[2] == 0xFFu) {
        out.category = ResourcePayloadCategory::Image;
        out.format_tag = "JPEG";
        out.format_detail = "JPEG 图像";
        (void)parse_jpeg_dimensions(data, size, out.image_width, out.image_height);
        return out;
    }
    if (size >= 26u && data[0] == 'B' && data[1] == 'M') {
        const uint32_t dib_sz = rd_u32_le(data + 14u);
        int32_t bw = 0;
        int32_t bh = 0;
        if (dib_sz == 12u) {
            bw = static_cast<int32_t>(rd_u16_le(data + 18u));
            bh = static_cast<int32_t>(rd_u16_le(data + 20u));
        } else if (dib_sz >= 40u && size >= 26u) {
            bw = static_cast<int32_t>(rd_u32_le(data + 18u));
            const int32_t raw_h = static_cast<int32_t>(rd_u32_le(data + 22u));
            bh = raw_h < 0 ? -raw_h : raw_h;
        }
        if (bw > 0 && bw <= 65535 && bh > 0 && bh <= 65535) {
            out.category = ResourcePayloadCategory::Image;
            out.format_tag = "BMP";
            out.format_detail = "BMP 位图";
            out.image_width = bw;
            out.image_height = bh;
            return out;
        }
    }
    if (size >= 10u && data[0] == 'G' && data[1] == 'I' && data[2] == 'F' && data[3] == '8' &&
        (data[4] == '7' || data[4] == '9') && data[5] == 'a') {
        out.category = ResourcePayloadCategory::Image;
        out.format_tag = "GIF";
        out.format_detail = (data[4] == '9') ? "GIF89a 图像" : "GIF87a 图像";
        out.image_width = static_cast<int32_t>(rd_u16_le(data + 6u));
        out.image_height = static_cast<int32_t>(rd_u16_le(data + 8u));
        return out;
    }
    if (size >= 22u && data[0] == 0x00u && data[1] == 0x00u &&
        (data[2] == 0x01u || data[2] == 0x02u) && data[3] == 0x00u) {
        const uint16_t cnt = rd_u16_le(data + 4u);
        if (cnt >= 1u && cnt <= 256u) {
            const bool is_cur = (data[2] == 0x02u);
            out.category = ResourcePayloadCategory::Image;
            out.format_tag = is_cur ? "CUR" : "ICO";
            out.format_detail = std::string(is_cur ? "CUR 光标" : "ICO 图标") +
                                " (" + std::to_string(cnt) + " 帧)";
            out.image_width = data[6u] == 0u ? 256 : static_cast<int32_t>(data[6u]);
            out.image_height = data[7u] == 0u ? 256 : static_cast<int32_t>(data[7u]);
            return out;
        }
    }
    if (size >= 12u && std::memcmp(data, "RIFF", 4u) == 0 && std::memcmp(data + 8u, "WEBP", 4u) == 0) {
        out.category = ResourcePayloadCategory::Image;
        out.format_tag = "WEBP";
        out.format_detail = "WEBP 图像";
        (void)parse_webp_dimensions(data, size, out.image_width, out.image_height);
        return out;
    }
    if (size >= 4u &&
        ((data[0] == 'I' && data[1] == 'I' && data[2] == 42u && data[3] == 0u) ||
         (data[0] == 'M' && data[1] == 'M' && data[2] == 0u && data[3] == 42u))) {
        out.category = ResourcePayloadCategory::Image;
        out.format_tag = "TIFF";
        out.format_detail = "TIFF 图像";
        return out;
    }
    {
        size_t svg_off = 0u;
        if (is_valid_utf8_text_sample(data, size, svg_off) &&
            looks_like_svg_payload(std::string_view(reinterpret_cast<const char*>(data + svg_off),
                                                    std::min<size_t>(size - svg_off, 512u)))) {
            out.category = ResourcePayloadCategory::Image;
            out.format_tag = "SVG";
            out.format_detail = "SVG 矢量图像";
            return out;
        }
    }

    // ---- 2) 音频格式识别 ----
    if (size >= 12u && std::memcmp(data, "RIFF", 4u) == 0 && std::memcmp(data + 8u, "WAVE", 4u) == 0) {
        out.category = ResourcePayloadCategory::Audio;
        out.format_tag = "WAV";
        out.format_detail = core::format_sound_format_label(data, size);
        const core::WavHeaderInfo wav = core::parse_wav_header_info(data, size);
        if (wav.valid && wav.duration_sec > 0.0) {
            char dur[32]{};
            std::snprintf(dur, sizeof(dur), " · 约 %.2f 秒", wav.duration_sec);
            out.format_detail += dur;
        }
        out.action_hint = "双击试听/属性";
        return out;
    }
    if (size >= 4u && std::memcmp(data, "OggS", 4u) == 0) {
        out.category = ResourcePayloadCategory::Audio;
        out.format_tag = "OGG";
        out.format_detail = "OGG 音频";
        out.action_hint = "双击试听/属性";
        return out;
    }
    if (size >= 4u && std::memcmp(data, "fLaC", 4u) == 0) {
        out.category = ResourcePayloadCategory::Audio;
        out.format_tag = "FLAC";
        out.format_detail = "FLAC 无损音频";
        out.action_hint = "双击试听/属性";
        return out;
    }
    if (size >= 4u && std::memcmp(data, "MThd", 4u) == 0) {
        out.category = ResourcePayloadCategory::Audio;
        out.format_tag = "MIDI";
        out.format_detail = "MIDI 音乐序列";
        out.action_hint = "双击试听/属性";
        return out;
    }
    if (size >= 12u && std::memcmp(data, "FORM", 4u) == 0 &&
        (std::memcmp(data + 8u, "AIFF", 4u) == 0 || std::memcmp(data + 8u, "AIFC", 4u) == 0)) {
        out.category = ResourcePayloadCategory::Audio;
        out.format_tag = "AIFF";
        out.format_detail = "AIFF 音频";
        out.action_hint = "双击试听/属性";
        return out;
    }
    if (size >= 16u && data[0] == 0x30u && data[1] == 0x26u && data[2] == 0xB2u &&
        data[3] == 0x75u && data[4] == 0x8Eu && data[5] == 0x66u && data[6] == 0xCFu &&
        data[7] == 0x11u) {
        out.category = ResourcePayloadCategory::Audio;
        out.format_tag = "WMA";
        out.format_detail = "WMA / ASF 音频";
        out.action_hint = "双击试听/属性";
        return out;
    }
    if ((size >= 10u && std::memcmp(data, "ID3", 3u) == 0) ||
        looks_like_mpeg_audio_frame(data, size, res_kind)) {
        out.category = ResourcePayloadCategory::Audio;
        out.format_tag = "MP3";
        out.format_detail = "MP3 音频";
        out.action_hint = "双击试听/属性";
        return out;
    }
    if (size >= 12u && std::memcmp(data + 4u, "ftyp", 4u) == 0) {
        const bool m4a_brand = std::memcmp(data + 8u, "M4A ", 4u) == 0 ||
                               std::memcmp(data + 8u, "M4B ", 4u) == 0;
        if (m4a_brand || res_kind == edk::ids::ResourceKind::Sound) {
            out.category = ResourcePayloadCategory::Audio;
            out.format_tag = "M4A";
            out.format_detail = "M4A / AAC 音频";
            out.action_hint = "双击试听/属性";
            return out;
        }
    }

    // ---- 3) 非媒体任意二进制 / 文本载荷 ----
    classify_non_media_payload(data, size, out);
    return out;
}

bool inspect_project_resource_by_id(
    const eobjparse::Project& raw,
    uint32_t res_id,
    ResourcePayloadSummary& out_summary,
    std::span<const uint8_t>* out_payload) {
    if (res_id == 0u) return false;
    for (const auto& c : raw.resource.constants) {
        if (c.hidden || c.id != res_id) continue;
        if (c.kind != edk::ids::ResourceKind::Picture &&
            c.kind != edk::ids::ResourceKind::Sound) {
            continue;
        }
        const auto span = core::binary_resource_payload_span(c);
        if (out_payload) *out_payload = span;
        out_summary = inspect_binary_resource_payload(
            c.id, c.name, c.kind, eobjparse::sections::IsConstantPublic(c.type), c.remark, span);
        return true;
    }
    return false;
}

void build_resource_preview_hint_doc(
    const ResourcePayloadSummary& s,
    std::string& out_plain_text,
    core::HintTableDoc& out_doc) {
    out_plain_text.clear();
    out_doc = core::HintTableDoc{};

    const char* table_kind = (s.res_kind == edk::ids::ResourceKind::Sound) ? "声音资源" : "图片资源";
    const char* cat_name = [&]() {
        switch (s.category) {
            case ResourcePayloadCategory::Empty:  return "空资源";
            case ResourcePayloadCategory::Image:  return "图像载荷";
            case ResourcePayloadCategory::Audio:  return "音频载荷";
            case ResourcePayloadCategory::Text:   return "文本载荷";
            case ResourcePayloadCategory::Binary: return "二进制载荷";
        }
        return "二进制载荷";
    }();

    out_plain_text += "    资源预览：#" + s.name + "  [" + table_kind + " · " + s.format_tag + "]\n";
    out_plain_text += "    识别类型：" + s.format_detail + "（" + cat_name + "）\n";
    if (s.category == ResourcePayloadCategory::Image && s.image_width > 0 && s.image_height > 0) {
        out_plain_text += "    图像尺寸：" + std::to_string(s.image_width) + " × " +
                          std::to_string(s.image_height) + " 像素\n";
    }
    out_plain_text += "    数据大小：" + s.size_human + "\n";
    if (!s.md5_hex.empty()) {
        out_plain_text += "    MD5 摘要：" + s.md5_hex + "\n";
    }
    if (!s.remark.empty()) {
        out_plain_text += "    备注说明：" + s.remark + "\n";
    }
    if (!s.text_excerpt.empty()) {
        out_plain_text += "    文本片段：" + s.text_excerpt + "\n";
    }
    if (!s.hex_lines.empty() &&
        (s.category == ResourcePayloadCategory::Binary || s.category == ResourcePayloadCategory::Text)) {
        out_plain_text += "    前 32 字节 Hex/ASCII：\n";
        for (const auto& hl : s.hex_lines) {
            out_plain_text += "      " + hl + "\n";
        }
    }
    out_plain_text += "    操作提示：" + s.action_hint + "。\n";

    out_doc.fixed_cols = 1;
    core::HintSeg seg;
    seg.weights = {1.0f, 4.0f};
    seg.col_roles = {core::kHintRoleParam, core::kHintRoleText};
    seg.rows.push_back(core::ht::head({
        core::ht::cell("资源属性"),
        core::ht::cell("#" + s.name + "  (" + std::string(table_kind) +
                       (s.is_public ? " · 公开" : "") + ")"),
    }));
    seg.rows.push_back(core::ht::row({
        core::ht::cell("识别类型"),
        core::ht::cell(s.format_detail + "  [" + cat_name + "]"),
    }));
    if (s.category == ResourcePayloadCategory::Image && s.image_width > 0 && s.image_height > 0) {
        seg.rows.push_back(core::ht::row({
            core::ht::cell("图像尺寸"),
            core::ht::cell(std::to_string(s.image_width) + " × " + std::to_string(s.image_height) + " 像素"),
        }));
    }
    seg.rows.push_back(core::ht::row({
        core::ht::cell("数据大小"),
        core::ht::cell(s.size_human),
    }));
    if (!s.md5_hex.empty()) {
        seg.rows.push_back(core::ht::row({
            core::ht::cell("MD5 摘要"),
            core::ht::cell(s.md5_hex),
        }));
    }
    if (!s.remark.empty()) {
        seg.rows.push_back(core::ht::row({
            core::ht::cell("备注"),
            core::ht::cell(s.remark),
        }));
    }
    if (!s.text_excerpt.empty()) {
        seg.rows.push_back(core::ht::row({
            core::ht::cell("文本预览"),
            core::ht::cell(s.text_excerpt),
        }));
    }
    if (!s.hex_lines.empty() &&
        (s.category == ResourcePayloadCategory::Binary || s.category == ResourcePayloadCategory::Text)) {
        std::string joined;
        for (size_t i = 0; i < s.hex_lines.size(); ++i) {
            if (i > 0u) joined.push_back('\n');
            joined += s.hex_lines[i];
        }
        seg.rows.push_back(core::ht::row({
            core::ht::cell("前32字节"),
            core::ht::cell(std::move(joined)),
        }));
    }
    seg.rows.push_back(core::ht::row({
        core::ht::cell("快捷操作"),
        core::ht::cell(s.action_hint + "（左侧预览条可一键打开属性窗口）"),
    }));
    out_doc.segs.push_back(std::move(seg));
}

} // namespace easycore_ide
