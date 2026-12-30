#include "ide_core/ide_ai_client.hpp"

#include "platform/ec_os_platform.h"

#include <yyjson.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <unordered_set>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#include <condition_variable>
#include <mutex>
#include <thread>
#endif

namespace easycore_ide::core {

namespace {

std::string trim_copy(std::string_view sv) {
    size_t b = 0, e = sv.size();
    while (b < e && std::isspace(static_cast<unsigned char>(sv[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(sv[e - 1]))) --e;
    return std::string(sv.substr(b, e - b));
}

std::string lower_ascii(std::string_view sv) {
    std::string out(sv);
    for (char& ch : out) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return out;
}

bool parse_ipv4_octets(std::string_view s, uint8_t out[4]) noexcept {
    if (s.empty()) return false;
    size_t pos = 0;
    for (int i = 0; i < 4; ++i) {
        if (pos >= s.size()) return false;
        const size_t dot = (i < 3) ? s.find('.', pos) : s.size();
        if (dot == std::string_view::npos || dot == pos) return false;
        if (i == 3 && s.find('.', pos) != std::string_view::npos) return false;
        const std::string_view part = s.substr(pos, dot - pos);
        if (part.size() > 3) return false;
        uint32_t val = 0;
        for (char c : part) {
            if (c < '0' || c > '9') return false;
            val = val * 10u + static_cast<uint32_t>(c - '0');
        }
        if (val > 255u) return false;
        out[i] = static_cast<uint8_t>(val);
        pos = dot + 1;
    }
    return true;
}

bool is_private_or_loopback_ipv4(const uint8_t ip[4]) noexcept {
    if (ip[0] == 127) return true;                                  // 127.0.0.0/8 loopback
    if (ip[0] == 10) return true;                                   // 10.0.0.0/8 RFC1918
    if (ip[0] == 192 && ip[1] == 168) return true;                  // 192.168.0.0/16 RFC1918
    if (ip[0] == 172 && ip[1] >= 16 && ip[1] <= 31) return true;    // 172.16.0.0/12 RFC1918
    if (ip[0] == 169 && ip[1] == 254) return true;                  // 169.254.0.0/16 link-local
    if (ip[0] == 100 && ip[1] >= 64 && ip[1] <= 127) return true;   // 100.64.0.0/10 CGNAT / Tailscale
    return false;
}

bool is_single_label_hostname(std::string_view host_low) noexcept {
    if (host_low.empty() || host_low.size() > 63) return false;
    if (host_low.find('.') != std::string_view::npos || host_low.find(':') != std::string_view::npos) {
        return false;
    }
    if (host_low.front() == '-' || host_low.back() == '-') return false;
    for (unsigned char c : host_low) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
        if (!ok) return false;
    }
    return true;
}

bool effective_allow_insecure_http(const IdeAiSettings& settings) noexcept {
    if (settings.allow_insecure_http) return true;
    const IdeAiModelProfile* active = active_ai_profile(settings);
    return active && active->allow_insecure_http;
}

std::string normalize_reasoning_effort_local(std::string_view raw) {
    const std::string p = lower_ascii(trim_copy(raw));
    if (p == "off" || p == "none" || p == "disabled") return "off";
    if (p == "low" || p == "minimal") return "low";
    if (p == "medium" || p == "med") return "medium";
    if (p == "high") return "high";
    if (p == "xhigh" || p == "max") return "xhigh";
    return "auto";
}

std::string effective_reasoning_effort(const IdeAiSettings& settings) {
    const std::string flat = normalize_reasoning_effort_local(settings.reasoning_effort);
    if (flat != "auto") return flat;
    if (const IdeAiModelProfile* active = active_ai_profile(settings)) {
        return normalize_reasoning_effort_local(active->reasoning_effort);
    }
    return "auto";
}

bool has_forbidden_url_char(std::string_view sv) noexcept {
    for (unsigned char c : sv) {
        if (c <= 0x20u || c == 0x7Fu) return true;
    }
    return false;
}

bool contains_header_control_chars(std::string_view sv) noexcept {
    for (unsigned char c : sv) {
        if (c < 0x20u || c == 0x7Fu) return true;
    }
    return false;
}

std::string get_env_utf8_local(const char* name) {
    if (!name || !name[0]) return {};
    char buf[2048]{};
    const size_t n = ec_env_get(name, buf, sizeof(buf));
    if (n == 0) return {};
    if (n < sizeof(buf)) return std::string(buf, n);
    std::string big(n + 1, '\0');
    const size_t got = ec_env_get(name, big.data(), big.size());
    big.resize(std::min(got, n));
    return big;
}

std::string_view json_str_view(yyjson_val* obj, const char* key) noexcept {
    if (!obj || !yyjson_is_obj(obj)) return {};
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (!v || !yyjson_is_str(v)) return {};
    return std::string_view(yyjson_get_str(v), yyjson_get_len(v));
}

// 将完整 UTF-8 前缀切出并保留尾部不完整多字节序列到 carry，避免流式回调出现半个汉字乱码。
std::string split_complete_utf8(std::string& carry, std::string_view chunk) {
    carry.append(chunk.data(), chunk.size());
    if (carry.empty()) return {};

    size_t complete_len = carry.size();
    // 最多回溯 3 字节检查尾部是否存在未完结的 UTF-8 起始字节
    const size_t scan_limit = std::min<size_t>(carry.size(), 4u);
    for (size_t back = 1; back <= scan_limit; ++back) {
        const size_t idx = carry.size() - back;
        const unsigned char b = static_cast<unsigned char>(carry[idx]);
        if ((b & 0x80u) == 0u) {
            // 碰到 ASCII 字节，说明前面不存在跨界的未完结序列
            break;
        }
        if ((b & 0xC0u) == 0xC0u) {
            // 找到多字节起始字节，计算它期望的总长度
            size_t expected = 1;
            if ((b & 0xE0u) == 0xC0u) expected = 2;
            else if ((b & 0xF0u) == 0xE0u) expected = 3;
            else if ((b & 0xF8u) == 0xF0u) expected = 4;
            else break; // 非法高字节，直接输出不阻塞
            if (back < expected) {
                complete_len = idx;
            }
            break;
        }
    }

    if (complete_len == 0) return {};
    std::string out(carry.data(), complete_len);
    carry.erase(0, complete_len);
    return out;
}

std::string serialize_json_val(yyjson_val* v) {
    if (!v) return "{}";
    size_t len = 0;
    char* raw = yyjson_val_write_opts(v, 0, nullptr, &len, nullptr);
    if (!raw) return "{}";
    std::string out(raw, len);
    std::free(raw);
    return out;
}

#ifdef _WIN32
std::wstring utf8_to_wide(std::string_view s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}
#endif

bool responses_model_rejects_temperature(std::string_view model) noexcept {
    std::string low = lower_ascii(trim_copy(model));
    if (const size_t slash = low.rfind('/'); slash != std::string::npos) {
        low.erase(0, slash + 1);
    }
    auto has_prefix = [&](std::string_view p) {
        if (!low.starts_with(p)) return false;
        if (low.size() == p.size()) return true;
        const char c = low[p.size()];
        return c == '-' || c == '.' || c == '_' || c == ':';
    };
    return has_prefix("o1") || has_prefix("o3") || has_prefix("o4") || has_prefix("gpt-5");
}

int64_t json_i64(yyjson_val* obj, const char* key) noexcept {
    if (!obj || !yyjson_is_obj(obj)) return 0;
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (!v) return 0;
    if (yyjson_is_int(v)) return std::max<int64_t>(0, yyjson_get_sint(v));
    if (yyjson_is_uint(v)) {
        const uint64_t u = yyjson_get_uint(v);
        return u > static_cast<uint64_t>(INT64_MAX) ? INT64_MAX : static_cast<int64_t>(u);
    }
    if (yyjson_is_num(v)) {
        const double d = yyjson_get_num(v);
        return (std::isfinite(d) && d > 0.0) ? static_cast<int64_t>(d) : 0;
    }
    return 0;
}

bool parse_openai_usage_obj(yyjson_val* usage, AiTokenUsage& dst) noexcept {
    if (!usage || !yyjson_is_obj(usage)) return false;
    bool updated = false;
    if (yyjson_obj_get(usage, "prompt_tokens") != nullptr) {
        dst.prompt_tokens = json_i64(usage, "prompt_tokens");
        updated = true;
    } else if (yyjson_obj_get(usage, "input_tokens") != nullptr) {
        dst.prompt_tokens = json_i64(usage, "input_tokens");
        updated = true;
    }
    if (yyjson_obj_get(usage, "completion_tokens") != nullptr) {
        dst.completion_tokens = json_i64(usage, "completion_tokens");
        updated = true;
    } else if (yyjson_obj_get(usage, "output_tokens") != nullptr) {
        dst.completion_tokens = json_i64(usage, "output_tokens");
        updated = true;
    }
    if (yyjson_obj_get(usage, "total_tokens") != nullptr) {
        dst.total_tokens = json_i64(usage, "total_tokens");
        updated = true;
    }
    if (yyjson_val* ptd = yyjson_obj_get(usage, "prompt_tokens_details"); yyjson_is_obj(ptd)) {
        if (yyjson_obj_get(ptd, "cached_tokens") != nullptr) {
            dst.cached_tokens = json_i64(ptd, "cached_tokens");
            updated = true;
        }
    } else if (yyjson_obj_get(usage, "prompt_cache_hit_tokens") != nullptr) {
        dst.cached_tokens = json_i64(usage, "prompt_cache_hit_tokens");
        updated = true;
    }
    if (updated && dst.total_tokens <= 0 && (dst.prompt_tokens > 0 || dst.completion_tokens > 0)) {
        dst.total_tokens = dst.prompt_tokens + dst.completion_tokens;
    }
    return updated;
}

bool parse_responses_usage_obj(yyjson_val* usage, AiTokenUsage& dst) noexcept {
    if (!usage || !yyjson_is_obj(usage)) return false;
    bool updated = false;
    if (yyjson_obj_get(usage, "input_tokens") != nullptr) {
        dst.prompt_tokens = json_i64(usage, "input_tokens");
        updated = true;
    } else if (yyjson_obj_get(usage, "prompt_tokens") != nullptr) {
        dst.prompt_tokens = json_i64(usage, "prompt_tokens");
        updated = true;
    }
    if (yyjson_obj_get(usage, "output_tokens") != nullptr) {
        dst.completion_tokens = json_i64(usage, "output_tokens");
        updated = true;
    } else if (yyjson_obj_get(usage, "completion_tokens") != nullptr) {
        dst.completion_tokens = json_i64(usage, "completion_tokens");
        updated = true;
    }
    if (yyjson_obj_get(usage, "total_tokens") != nullptr) {
        dst.total_tokens = json_i64(usage, "total_tokens");
        updated = true;
    }
    if (yyjson_val* itd = yyjson_obj_get(usage, "input_tokens_details"); yyjson_is_obj(itd)) {
        if (yyjson_obj_get(itd, "cached_tokens") != nullptr) {
            dst.cached_tokens = json_i64(itd, "cached_tokens");
            updated = true;
        }
    }
    if (updated && dst.total_tokens <= 0 && (dst.prompt_tokens > 0 || dst.completion_tokens > 0)) {
        dst.total_tokens = dst.prompt_tokens + dst.completion_tokens;
    }
    return updated;
}

bool parse_anthropic_usage_obj(yyjson_val* usage, AiTokenUsage& dst) noexcept {
    if (!usage || !yyjson_is_obj(usage)) return false;
    bool updated = false;
    if (yyjson_obj_get(usage, "input_tokens") != nullptr) {
        const int64_t v = json_i64(usage, "input_tokens");
        if (v > 0 || dst.prompt_tokens == 0) dst.prompt_tokens = v;
        updated = true;
    }
    if (yyjson_obj_get(usage, "cache_read_input_tokens") != nullptr) {
        const int64_t v = json_i64(usage, "cache_read_input_tokens");
        if (v > 0 || dst.cached_tokens == 0) dst.cached_tokens = v;
        updated = true;
    }
    if (yyjson_obj_get(usage, "output_tokens") != nullptr) {
        dst.completion_tokens = json_i64(usage, "output_tokens");
        updated = true;
    }
    if (updated) {
        dst.total_tokens = dst.prompt_tokens + dst.completion_tokens;
    }
    return updated;
}

std::filesystem::path fs_path_from_utf8_local(std::string_view utf8) {
    const auto* p = reinterpret_cast<const char8_t*>(utf8.data());
    return std::filesystem::path(p, p + utf8.size());
}

bool detect_image_meta(const uint8_t* data, size_t len, std::string_view ext_lower,
                       std::string& out_mime, int32_t& out_w, int32_t& out_h) {
    out_mime.clear();
    out_w = 0;
    out_h = 0;
    if (len >= 24 && data[0] == 0x89 && data[1] == 0x50 && data[2] == 0x4E && data[3] == 0x47 &&
        data[4] == 0x0D && data[5] == 0x0A && data[6] == 0x1A && data[7] == 0x0A) {
        out_mime = "image/png";
        out_w = static_cast<int32_t>((uint32_t(data[16]) << 24) | (uint32_t(data[17]) << 16) |
                                     (uint32_t(data[18]) << 8) | uint32_t(data[19]));
        out_h = static_cast<int32_t>((uint32_t(data[20]) << 24) | (uint32_t(data[21]) << 16) |
                                     (uint32_t(data[22]) << 8) | uint32_t(data[23]));
        return true;
    }
    if (len >= 3 && data[0] == 0xFF && data[1] == 0xD8 && data[2] == 0xFF) {
        out_mime = "image/jpeg";
        size_t pos = 2;
        while (pos + 4 <= len) {
            while (pos < len && data[pos] == 0xFF) ++pos;
            if (pos >= len) break;
            const uint8_t marker = data[pos++];
            if (marker == 0xD9 || marker == 0xDA) break;
            if (pos + 2 > len) break;
            const uint16_t seg_len = static_cast<uint16_t>((uint16_t(data[pos]) << 8) | uint16_t(data[pos + 1]));
            if (seg_len < 2 || pos + seg_len > len) break;
            if ((marker >= 0xC0 && marker <= 0xC3) || (marker >= 0xC5 && marker <= 0xC7) ||
                (marker >= 0xC9 && marker <= 0xCB) || (marker >= 0xCD && marker <= 0xCF)) {
                if (pos + 7 <= len) {
                    out_h = static_cast<int32_t>((uint16_t(data[pos + 3]) << 8) | uint16_t(data[pos + 4]));
                    out_w = static_cast<int32_t>((uint16_t(data[pos + 5]) << 8) | uint16_t(data[pos + 6]));
                }
                break;
            }
            pos += seg_len;
        }
        return true;
    }
    if (len >= 12 && std::memcmp(data, "RIFF", 4) == 0 && std::memcmp(data + 8, "WEBP", 4) == 0) {
        out_mime = "image/webp";
        return true;
    }
    if (len >= 10 && (std::memcmp(data, "GIF87a", 6) == 0 || std::memcmp(data, "GIF89a", 6) == 0)) {
        out_mime = "image/gif";
        out_w = static_cast<int32_t>(uint16_t(data[6]) | (uint16_t(data[7]) << 8));
        out_h = static_cast<int32_t>(uint16_t(data[8]) | (uint16_t(data[9]) << 8));
        return true;
    }
    if (len >= 26 && data[0] == 'B' && data[1] == 'M') {
        out_mime = "image/bmp";
        int32_t bw = 0, bh = 0;
        std::memcpy(&bw, data + 18, 4);
        std::memcpy(&bh, data + 22, 4);
        out_w = std::abs(bw);
        out_h = std::abs(bh);
        return true;
    }
    if (ext_lower == ".png") { out_mime = "image/png"; return true; }
    if (ext_lower == ".jpg" || ext_lower == ".jpeg") { out_mime = "image/jpeg"; return true; }
    if (ext_lower == ".webp") { out_mime = "image/webp"; return true; }
    if (ext_lower == ".gif") { out_mime = "image/gif"; return true; }
    if (ext_lower == ".bmp") { out_mime = "image/bmp"; return true; }
    return false;
}

bool has_valid_image(const std::vector<AiImageAttachment>& images) noexcept {
    for (const auto& img : images) {
        if (!img.base64_data.empty()) return true;
    }
    return false;
}

std::string make_image_data_uri(const AiImageAttachment& img) {
    const std::string mime = img.mime_type.empty() ? "image/png" : img.mime_type;
    std::string out;
    out.reserve(13 + mime.size() + img.base64_data.size());
    out += "data:";
    out += mime;
    out += ";base64,";
    out += img.base64_data;
    return out;
}

#ifdef _WIN32
// 互斥保护请求句柄：先完成所有 WinHttpSetOption，仅在主线程进入阻塞 I/O 期间允许看门狗关闭句柄，
// 彻底避免关闭后句柄被并发使用/复用；正常结束时通过 condition_variable 立即唤醒退出。
struct WinHttpRequestGuard {
    std::mutex              mu;
    std::condition_variable cv;
    HINTERNET               handle = nullptr;
    bool                    in_io = false;
    bool                    aborted_by_cancel = false;
    bool                    finished = false;
    std::atomic<bool>*      cancel_flag = nullptr;
    std::thread             watcher;

    WinHttpRequestGuard(HINTERNET h, std::atomic<bool>* c) : handle(h), cancel_flag(c) {}

    bool arm_for_io() {
        std::lock_guard<std::mutex> lk(mu);
        if (!handle || (cancel_flag && cancel_flag->load())) return false;
        in_io = true;
        if (cancel_flag && !watcher.joinable()) {
            watcher = std::thread([this] {
                std::unique_lock<std::mutex> wlk(mu);
                for (;;) {
                    if (finished) return;
                    if (cancel_flag->load() && in_io && handle) {
                        WinHttpCloseHandle(handle);
                        handle = nullptr;
                        aborted_by_cancel = true;
                        return;
                    }
                    cv.wait_for(wlk, std::chrono::milliseconds(25), [&] { return finished; });
                }
            });
        }
        return true;
    }

    void disarm_after_io() {
        std::lock_guard<std::mutex> lk(mu);
        in_io = false;
    }

    bool was_aborted() {
        std::lock_guard<std::mutex> lk(mu);
        return aborted_by_cancel;
    }

    ~WinHttpRequestGuard() {
        {
            std::lock_guard<std::mutex> lk(mu);
            finished = true;
            in_io = false;
            if (handle) {
                WinHttpCloseHandle(handle);
                handle = nullptr;
            }
        }
        cv.notify_all();
        if (watcher.joinable()) watcher.join();
    }
};
#endif

} // namespace

AiProtocol parse_ai_protocol(std::string_view text) noexcept {
    const std::string low = lower_ascii(trim_copy(text));
    if (low == "anthropic") return AiProtocol::Anthropic;
    if (low == "openai_responses" || low == "responses") return AiProtocol::OpenAiResponses;
    return AiProtocol::OpenAiCompat;
}

const char* ai_protocol_name(AiProtocol protocol) noexcept {
    switch (protocol) {
        case AiProtocol::Anthropic:       return "anthropic";
        case AiProtocol::OpenAiResponses: return "openai_responses";
        case AiProtocol::OpenAiCompat:
        default:                          return "openai_compat";
    }
}

bool is_local_or_private_ai_host(std::string_view host) noexcept {
    std::string h = lower_ascii(trim_copy(host));
    if (h.size() >= 2 && h.front() == '[' && h.back() == ']') {
        h = h.substr(1, h.size() - 2);
    }
    while (!h.empty() && h.back() == '.') h.pop_back();
    if (h.empty()) return false;

    if (h == "localhost" || h.ends_with(".localhost") || h == "::1" || h == "0:0:0:0:0:0:0:1") {
        return true;
    }
    uint8_t ip4[4]{};
    if (parse_ipv4_octets(h, ip4)) {
        return is_private_or_loopback_ipv4(ip4);
    }
    if (h.find(':') != std::string::npos) {
        if (h.starts_with("::ffff:")) {
            const std::string_view tail = std::string_view(h).substr(7);
            if (parse_ipv4_octets(tail, ip4)) return is_private_or_loopback_ipv4(ip4);
        }
        // IPv6 ULA (fc00::/7) 与链路本地 (fe80::/10)
        if (h.size() >= 2 && h[0] == 'f' && (h[1] == 'c' || h[1] == 'd')) return true;
        if (h.size() >= 3 && h[0] == 'f' && h[1] == 'e' &&
            (h[2] == '8' || h[2] == '9' || h[2] == 'a' || h[2] == 'b')) {
            return true;
        }
        return false;
    }
    if (h.ends_with(".local") || h.ends_with(".lan") || h.ends_with(".internal") ||
        h.ends_with(".home.arpa") || h.ends_with(".intranet")) {
        return true;
    }
    // 无点单标签主机名（如 Docker / 内网 DNS：ollama、vllm、gpu-server）
    return is_single_label_hostname(h);
}

bool should_bypass_ai_proxy(std::string_view host,
                            uint16_t port,
                            std::string_view no_proxy_override) {
    if (is_local_or_private_ai_host(host)) return true;

    std::string raw_np;
    if (!no_proxy_override.empty()) {
        raw_np = std::string(no_proxy_override);
    } else {
        raw_np = get_env_utf8_local("NO_PROXY");
        if (raw_np.empty()) raw_np = get_env_utf8_local("no_proxy");
    }
    if (raw_np.empty()) return false;

    std::string h = lower_ascii(trim_copy(host));
    if (h.size() >= 2 && h.front() == '[' && h.back() == ']') {
        h = h.substr(1, h.size() - 2);
    }
    if (h.empty()) return false;

    size_t pos = 0;
    while (pos <= raw_np.size()) {
        size_t comma = raw_np.find(',', pos);
        if (comma == std::string::npos) comma = raw_np.size();
        std::string item = lower_ascii(trim_copy(std::string_view(raw_np).substr(pos, comma - pos)));
        pos = comma + 1;
        if (item.empty()) continue;
        if (item == "*") return true;

        std::string pat_host = item;
        uint16_t pat_port = 0;
        if (!pat_host.empty() && pat_host.front() == '[') {
            const size_t rb = pat_host.find(']');
            if (rb != std::string::npos) {
                std::string rest = pat_host.substr(rb + 1);
                pat_host = pat_host.substr(1, rb - 1);
                if (rest.size() > 1 && rest.front() == ':') {
                    try { pat_port = static_cast<uint16_t>(std::stoul(rest.substr(1))); } catch (...) {}
                }
            }
        } else if (const size_t colon = pat_host.rfind(':'); colon != std::string::npos &&
                   pat_host.find(':') == colon) {
            try { pat_port = static_cast<uint16_t>(std::stoul(pat_host.substr(colon + 1))); } catch (...) {}
            pat_host.resize(colon);
        }
        if (pat_port != 0 && port != 0 && pat_port != port) continue;
        if (pat_host.empty()) continue;
        if (pat_host.front() == '.') {
            if (h.ends_with(pat_host) || h == pat_host.substr(1)) return true;
        } else {
            if (h == pat_host) return true;
            if (h.size() > pat_host.size() && h.ends_with(pat_host) &&
                h[h.size() - pat_host.size() - 1] == '.') {
                return true;
            }
        }
    }
    return false;
}

AiParsedEndpoint resolve_ai_endpoint(std::string_view base_url,
                                     AiProtocol protocol,
                                     bool allow_insecure_http) {
    AiParsedEndpoint out;
    const std::string trimmed = trim_copy(base_url);
    if (trimmed.empty()) {
        out.error = "请先在 AI 设置中填写接口地址（base_url）。";
        return out;
    }
    if (has_forbidden_url_char(trimmed)) {
        out.error = "接口地址包含非法空白或控制字符。";
        return out;
    }

    const size_t scheme_pos = trimmed.find("://");
    if (scheme_pos == std::string::npos) {
        out.error = "接口地址缺少协议头（请以 https:// 或 http:// 开头）。";
        return out;
    }
    const std::string scheme = lower_ascii(std::string_view(trimmed).substr(0, scheme_pos));
    if (scheme == "https") {
        out.is_https = true;
    } else if (scheme == "http") {
        out.is_https = false;
    } else {
        out.error = "不支持的协议头：" + scheme + "（仅支持 https:// 或 http://）。";
        return out;
    }

    const size_t auth_start = scheme_pos + 3;
    size_t path_start = trimmed.find_first_of("/?#", auth_start);
    const std::string authority = (path_start == std::string::npos)
                                      ? trimmed.substr(auth_start)
                                      : trimmed.substr(auth_start, path_start - auth_start);
    if (authority.empty()) {
        out.error = "接口地址缺少主机名。";
        return out;
    }
    if (authority.find('@') != std::string::npos) {
        out.error = "接口地址不允许在主机段中包含凭据信息（@）。";
        return out;
    }

    std::string host;
    std::string port_str;
    if (authority.front() == '[') {
        const size_t rb = authority.find(']');
        if (rb == std::string::npos) {
            out.error = "IPv6 主机地址缺少闭合方括号。";
            return out;
        }
        host = authority.substr(1, rb - 1);
        if (rb + 1 < authority.size()) {
            if (authority[rb + 1] != ':') {
                out.error = "IPv6 主机地址格式无效。";
                return out;
            }
            port_str = authority.substr(rb + 2);
        }
    } else {
        const size_t colon = authority.rfind(':');
        if (colon != std::string::npos) {
            host = authority.substr(0, colon);
            port_str = authority.substr(colon + 1);
        } else {
            host = authority;
        }
    }

    if (host.empty() || host == "[]") {
        out.error = "接口地址主机名为空。";
        return out;
    }
    const std::string host_low = lower_ascii(host);
    if (!out.is_https && !allow_insecure_http && !is_local_or_private_ai_host(host_low)) {
        out.error = "出于安全要求，公网 AI 接口默认需使用 https://（localhost 与 192.168.x.x / 10.x.x.x / 172.16-31.x.x 等局域网地址已直接允许 http://；若确需公网明文反代，请在设置中勾选「允许公网明文 HTTP」）。";
        return out;
    }

    uint16_t port = out.is_https ? 443u : 80u;
    if (!port_str.empty()) {
        uint32_t parsed = 0;
        for (char c : port_str) {
            if (c < '0' || c > '9') {
                out.error = "接口地址端口无效：" + port_str;
                return out;
            }
            parsed = parsed * 10u + static_cast<uint32_t>(c - '0');
            if (parsed > 65535u) {
                out.error = "接口地址端口超出 1..65535 范围。";
                return out;
            }
        }
        if (parsed == 0u) {
            out.error = "接口地址端口不能为 0。";
            return out;
        }
        port = static_cast<uint16_t>(parsed);
    }

    std::string path;
    std::string query;
    if (path_start != std::string::npos) {
        size_t qpos = trimmed.find('?', path_start);
        size_t fpos = trimmed.find('#', path_start);
        size_t end_path = std::min(qpos, fpos);
        if (end_path == std::string::npos) {
            path = trimmed.substr(path_start);
        } else {
            path = trimmed.substr(path_start, end_path - path_start);
            if (qpos != std::string::npos && (fpos == std::string::npos || qpos < fpos)) {
                query = (fpos == std::string::npos) ? trimmed.substr(qpos) : trimmed.substr(qpos, fpos - qpos);
            }
        }
    }
    while (!path.empty() && path.back() == '/') path.pop_back();
    if (!path.empty() && path.front() != '/') path.insert(path.begin(), '/');

    const std::string suffix = (protocol == AiProtocol::Anthropic)
                                   ? "/messages"
                                   : (protocol == AiProtocol::OpenAiResponses ? "/responses" : "/chat/completions");
    const std::string low_path = lower_ascii(path);
    if (path.empty()) {
        path = "/v1" + suffix;
    } else if (!low_path.ends_with(suffix)) {
        path += suffix;
    }
    const std::string full_path = path + query;

    out.host = host;
    out.port = port;
    out.path = full_path;
    const std::string url_host = (host.find(':') != std::string::npos) ? ("[" + host + "]") : host;
    std::string origin = scheme + "://" + url_host;
    const bool default_port = (out.is_https && port == 443u) || (!out.is_https && port == 80u);
    if (!default_port) {
        origin += ":" + std::to_string(port);
    }
    out.display_url = origin + path;
    out.full_url = origin + full_path;
    out.valid = true;
    return out;
}

AiParsedEndpoint resolve_ai_models_endpoint(std::string_view base_url,
                                            AiProtocol protocol,
                                            bool allow_insecure_http) {
    AiParsedEndpoint ep = resolve_ai_endpoint(base_url, protocol, allow_insecure_http);
    if (!ep.valid) return ep;

    // 剥离 query，仅替换路径尾部端点为 /models
    std::string path = ep.path;
    std::string query;
    if (const size_t qpos = path.find('?'); qpos != std::string::npos) {
        query = path.substr(qpos);
        path.resize(qpos);
    }
    while (!path.empty() && path.back() == '/') path.pop_back();

    const std::string low_path = lower_ascii(path);
    auto strip_tail = [&](std::string_view suf) -> bool {
        if (low_path.ends_with(suf)) {
            path.resize(path.size() - suf.size());
            return true;
        }
        return false;
    };
    if (!strip_tail("/chat/completions") && !strip_tail("/responses") && !strip_tail("/messages")) {
        // 如果用户原本传的就是 /models 则保留
    }
    if (path.empty()) {
        path = "/v1/models";
    } else if (!lower_ascii(path).ends_with("/models")) {
        path += "/models";
    }
    const std::string full_path = path + query;

    const std::string url_host = (ep.host.find(':') != std::string::npos) ? ("[" + ep.host + "]") : ep.host;
    std::string origin = std::string(ep.is_https ? "https://" : "http://") + url_host;
    const bool default_port = (ep.is_https && ep.port == 443u) || (!ep.is_https && ep.port == 80u);
    if (!default_port) origin += ":" + std::to_string(ep.port);

    ep.path = full_path;
    ep.display_url = origin + path;
    ep.full_url = origin + full_path;
    return ep;
}

bool parse_ai_models_response_json(std::string_view response_body,
                                   std::vector<std::string>& out_models,
                                   std::string& out_error) {
    out_models.clear();
    out_error.clear();
    const std::string trimmed = trim_copy(response_body);
    if (trimmed.empty()) {
        out_error = "模型列表接口返回空响应。";
        return false;
    }

    using DocPtr = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;
    DocPtr doc(yyjson_read(trimmed.data(), trimmed.size(), 0), &yyjson_doc_free);
    if (!doc) {
        out_error = "无法解析模型列表 JSON：" + extract_ai_error_summary(trimmed, 0);
        return false;
    }
    yyjson_val* root = yyjson_doc_get_root(doc.get());
    if (!root) {
        out_error = "模型列表 JSON 为空。";
        return false;
    }
    if (yyjson_is_obj(root)) {
        if (yyjson_val* err = yyjson_obj_get(root, "error"); err && !yyjson_is_null(err)) {
            out_error = extract_ai_error_summary(trimmed, 0);
            return false;
        }
    }

    yyjson_val* arr = nullptr;
    if (yyjson_is_obj(root)) {
        arr = yyjson_obj_get(root, "data");
        if (!yyjson_is_arr(arr)) arr = yyjson_obj_get(root, "models");
    } else if (yyjson_is_arr(root)) {
        arr = root;
    }
    if (!yyjson_is_arr(arr)) {
        out_error = "服务端响应不包含模型数组（data/models）。";
        return false;
    }

    std::unordered_set<std::string> seen;
    size_t idx = 0, max = 0;
    yyjson_val* item = nullptr;
    yyjson_arr_foreach(arr, idx, max, item) {
        std::string id;
        if (yyjson_is_str(item)) {
            id = trim_copy(std::string_view(yyjson_get_str(item), yyjson_get_len(item)));
        } else if (yyjson_is_obj(item)) {
            auto sv = json_str_view(item, "id");
            if (sv.empty()) sv = json_str_view(item, "name");
            if (sv.empty()) sv = json_str_view(item, "model");
            id = trim_copy(sv);
        }
        if (!id.empty() && seen.insert(id).second) {
            out_models.push_back(std::move(id));
        }
    }
    if (out_models.empty()) {
        out_error = "服务端返回了空模型列表。";
        return false;
    }
    std::sort(out_models.begin(), out_models.end());
    return true;
}

std::string base64_encode(const uint8_t* data, size_t len) {
    static constexpr char kTable[65] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    if (!data || len == 0) return {};
    std::string out;
    out.reserve(((len + 2u) / 3u) * 4u);
    size_t i = 0;
    while (i + 3u <= len) {
        const uint32_t n = (uint32_t(data[i]) << 16) | (uint32_t(data[i + 1]) << 8) | uint32_t(data[i + 2]);
        out.push_back(kTable[(n >> 18) & 0x3Fu]);
        out.push_back(kTable[(n >> 12) & 0x3Fu]);
        out.push_back(kTable[(n >> 6) & 0x3Fu]);
        out.push_back(kTable[n & 0x3Fu]);
        i += 3u;
    }
    const size_t rem = len - i;
    if (rem == 1u) {
        const uint32_t n = uint32_t(data[i]) << 16;
        out.push_back(kTable[(n >> 18) & 0x3Fu]);
        out.push_back(kTable[(n >> 12) & 0x3Fu]);
        out.push_back('=');
        out.push_back('=');
    } else if (rem == 2u) {
        const uint32_t n = (uint32_t(data[i]) << 16) | (uint32_t(data[i + 1]) << 8);
        out.push_back(kTable[(n >> 18) & 0x3Fu]);
        out.push_back(kTable[(n >> 12) & 0x3Fu]);
        out.push_back(kTable[(n >> 6) & 0x3Fu]);
        out.push_back('=');
    }
    return out;
}

std::string base64_encode(std::string_view bytes) {
    return base64_encode(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
}

bool encode_image_file_to_attachment(const std::string& path_utf8,
                                     AiImageAttachment& out_attachment,
                                     std::string& out_error,
                                     const std::string& label_override) {
    out_attachment = {};
    out_error.clear();
    if (trim_copy(path_utf8).empty()) {
        out_error = "图片路径为空。";
        return false;
    }
    namespace fs = std::filesystem;
    const fs::path fp = fs_path_from_utf8_local(path_utf8);
    std::error_code ec;
    if (!fs::is_regular_file(fp, ec) || ec) {
        out_error = "图片文件不存在或不可读：" + path_utf8;
        return false;
    }
    constexpr uint64_t kMaxImageBytes = 16u * 1024u * 1024u;
    const uint64_t fsz = fs::file_size(fp, ec);
    if (ec || fsz == 0u) {
        out_error = "图片文件为空。";
        return false;
    }
    if (fsz > kMaxImageBytes) {
        out_error = "图片文件超过 16 MiB 上限。";
        return false;
    }
    std::ifstream ifs(fp, std::ios::binary);
    if (!ifs) {
        out_error = "无法打开图片文件：" + path_utf8;
        return false;
    }
    std::vector<uint8_t> bytes(static_cast<size_t>(fsz));
    ifs.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!ifs || static_cast<size_t>(ifs.gcount()) != bytes.size()) {
        out_error = "读取图片文件失败。";
        return false;
    }
    const auto ext_u8 = fp.extension().u8string();
    const std::string ext_low = lower_ascii(std::string_view(
        reinterpret_cast<const char*>(ext_u8.data()), ext_u8.size()));
    std::string mime;
    int32_t w = 0, h = 0;
    if (!detect_image_meta(bytes.data(), bytes.size(), ext_low, mime, w, h)) {
        out_error = "不支持的图片格式（仅支持 PNG / JPEG / WebP / GIF / BMP）。";
        return false;
    }
    out_attachment.mime_type = std::move(mime);
    out_attachment.base64_data = base64_encode(bytes.data(), bytes.size());
    out_attachment.width = w;
    out_attachment.height = h;
    if (!label_override.empty()) {
        out_attachment.label = label_override;
    } else {
        const auto leaf_u8 = fp.filename().u8string();
        out_attachment.label.assign(reinterpret_cast<const char*>(leaf_u8.data()), leaf_u8.size());
    }
    return true;
}

int64_t estimate_text_tokens(std::string_view text) noexcept {
    if (text.empty()) return 0;
    int64_t ascii_bytes = 0;
    int64_t non_ascii_cp = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        const unsigned char b = static_cast<unsigned char>(text[i]);
        if (b < 0x80u) {
            ++ascii_bytes;
        } else if ((b & 0xC0u) != 0x80u) {
            ++non_ascii_cp;
        }
    }
    return (ascii_bytes + 3) / 4 + non_ascii_cp;
}

int64_t estimate_message_tokens(const AiChatMessage& msg) noexcept {
    int64_t total = 6; // role + framing overhead
    total += estimate_text_tokens(msg.content);
    for (const auto& tc : msg.tool_calls) {
        total += 12 + estimate_text_tokens(tc.name) + estimate_text_tokens(tc.arguments_json);
    }
    for (const auto& img : msg.images) {
        if (img.base64_data.empty()) continue;
        if (img.width > 0 && img.height > 0) {
            const int64_t tiles_x = std::max<int64_t>(1, (img.width + 511) / 512);
            const int64_t tiles_y = std::max<int64_t>(1, (img.height + 511) / 512);
            total += std::clamp<int64_t>(85 + tiles_x * tiles_y * 170, 256, 1600);
        } else {
            total += 1000;
        }
    }
    return total;
}

std::string build_ai_request_body_json(const AiCompletionRequest& req, std::string* out_error) {
    const AiProtocol proto = parse_ai_protocol(req.settings.protocol);
    if (trim_copy(req.settings.model).empty()) {
        if (out_error) *out_error = "请先在 AI 设置中填写模型名称（model）。";
        return {};
    }

    using MutDocPtr = std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)>;
    MutDocPtr mdoc(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    if (!mdoc) {
        if (out_error) *out_error = "初始化 JSON 请求文档失败。";
        return {};
    }
    yyjson_mut_val* root = yyjson_mut_obj(mdoc.get());
    yyjson_mut_doc_set_root(mdoc.get(), root);

    const std::string model = trim_copy(req.settings.model);
    yyjson_mut_obj_add_strncpy(mdoc.get(), root, "model", model.data(), model.size());
    yyjson_mut_obj_add_bool(mdoc.get(), root, "stream", req.stream);
    if (proto == AiProtocol::OpenAiCompat && req.stream) {
        yyjson_mut_val* stream_opts = yyjson_mut_obj_add_obj(mdoc.get(), root, "stream_options");
        yyjson_mut_obj_add_bool(mdoc.get(), stream_opts, "include_usage", true);
    }
    const double temp = std::isfinite(req.settings.temperature)
                            ? std::clamp(req.settings.temperature, 0.0, 2.0)
                            : 0.2;
    int32_t max_tokens = std::clamp(req.max_tokens, 16, 65536);
    const std::string effort = effective_reasoning_effort(req.settings);
    if (proto == AiProtocol::OpenAiResponses) {
        if (!responses_model_rejects_temperature(model)) {
            yyjson_mut_obj_add_real(mdoc.get(), root, "temperature", temp);
        }
        yyjson_mut_obj_add_int(mdoc.get(), root, "max_output_tokens", max_tokens);
        if (effort != "auto") {
            yyjson_mut_val* r_obj = yyjson_mut_obj_add_obj(mdoc.get(), root, "reasoning");
            const char* eff_val = (effort == "off") ? "none" : effort.c_str();
            yyjson_mut_obj_add_str(mdoc.get(), r_obj, "effort", eff_val);
            if (effort != "off") {
                yyjson_mut_obj_add_str(mdoc.get(), r_obj, "summary", "auto");
            }
        }
    } else if (proto == AiProtocol::Anthropic) {
        const bool enable_thinking = (effort == "low" || effort == "medium" || effort == "high" || effort == "xhigh");
        if (enable_thinking) {
            int32_t budget = 8192;
            if (effort == "low") budget = 2048;
            else if (effort == "medium") budget = 8192;
            else if (effort == "high") budget = 16384;
            else if (effort == "xhigh") budget = 32768;
            // Anthropic 强制要求 max_tokens > budget_tokens，且启用 thinking 时禁止传非 1.0 的 temperature
            if (max_tokens <= budget) {
                max_tokens = std::min<int32_t>(65536, budget + std::max<int32_t>(2048, req.max_tokens));
            }
            budget = std::clamp<int32_t>(budget, 1024, std::max<int32_t>(1024, max_tokens - 1024));
            yyjson_mut_obj_add_int(mdoc.get(), root, "max_tokens", max_tokens);
            yyjson_mut_val* th = yyjson_mut_obj_add_obj(mdoc.get(), root, "thinking");
            yyjson_mut_obj_add_str(mdoc.get(), th, "type", "enabled");
            yyjson_mut_obj_add_int(mdoc.get(), th, "budget_tokens", budget);
        } else {
            yyjson_mut_obj_add_real(mdoc.get(), root, "temperature", temp);
            yyjson_mut_obj_add_int(mdoc.get(), root, "max_tokens", max_tokens);
            if (effort == "off") {
                yyjson_mut_val* th = yyjson_mut_obj_add_obj(mdoc.get(), root, "thinking");
                yyjson_mut_obj_add_str(mdoc.get(), th, "type", "disabled");
            }
        }
    } else {
        yyjson_mut_obj_add_real(mdoc.get(), root, "temperature", temp);
        yyjson_mut_obj_add_int(mdoc.get(), root, "max_tokens", max_tokens);
        if (effort != "auto") {
            const char* eff_val = (effort == "off") ? "none" : effort.c_str();
            yyjson_mut_obj_add_str(mdoc.get(), root, "reasoning_effort", eff_val);
        }
    }

    auto add_parsed_schema = [&](yyjson_mut_val* parent, const char* key, const std::string& json_str) {
        std::string src = trim_copy(json_str);
        if (src.empty()) src = R"({"type":"object","properties":{}})";
        using DocPtr = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;
        DocPtr sdoc(yyjson_read(src.data(), src.size(), 0), &yyjson_doc_free);
        if (sdoc && yyjson_is_obj(yyjson_doc_get_root(sdoc.get()))) {
            yyjson_mut_val* copied = yyjson_val_mut_copy(mdoc.get(), yyjson_doc_get_root(sdoc.get()));
            yyjson_mut_obj_add_val(mdoc.get(), parent, key, copied);
            return;
        }
        yyjson_mut_val* fallback = yyjson_mut_obj_add_obj(mdoc.get(), parent, key);
        yyjson_mut_obj_add_str(mdoc.get(), fallback, "type", "object");
        yyjson_mut_obj_add_obj(mdoc.get(), fallback, "properties");
    };

    auto append_openai_image_parts = [&](yyjson_mut_val* arr, const std::vector<AiImageAttachment>& imgs) {
        for (const auto& img : imgs) {
            if (img.base64_data.empty()) continue;
            yyjson_mut_val* part = yyjson_mut_arr_add_obj(mdoc.get(), arr);
            yyjson_mut_obj_add_str(mdoc.get(), part, "type", "image_url");
            yyjson_mut_val* iu = yyjson_mut_obj_add_obj(mdoc.get(), part, "image_url");
            const std::string uri = make_image_data_uri(img);
            yyjson_mut_obj_add_strncpy(mdoc.get(), iu, "url", uri.data(), uri.size());
        }
    };

    auto append_responses_image_parts = [&](yyjson_mut_val* arr, const std::vector<AiImageAttachment>& imgs) {
        for (const auto& img : imgs) {
            if (img.base64_data.empty()) continue;
            yyjson_mut_val* part = yyjson_mut_arr_add_obj(mdoc.get(), arr);
            yyjson_mut_obj_add_str(mdoc.get(), part, "type", "input_image");
            const std::string uri = make_image_data_uri(img);
            yyjson_mut_obj_add_strncpy(mdoc.get(), part, "image_url", uri.data(), uri.size());
        }
    };

    auto append_anthropic_image_blocks = [&](yyjson_mut_val* arr, const std::vector<AiImageAttachment>& imgs) {
        for (const auto& img : imgs) {
            if (img.base64_data.empty()) continue;
            yyjson_mut_val* blk = yyjson_mut_arr_add_obj(mdoc.get(), arr);
            yyjson_mut_obj_add_str(mdoc.get(), blk, "type", "image");
            yyjson_mut_val* src = yyjson_mut_obj_add_obj(mdoc.get(), blk, "source");
            yyjson_mut_obj_add_str(mdoc.get(), src, "type", "base64");
            const std::string mime = img.mime_type.empty() ? "image/png" : img.mime_type;
            yyjson_mut_obj_add_strncpy(mdoc.get(), src, "media_type", mime.data(), mime.size());
            yyjson_mut_obj_add_strncpy(mdoc.get(), src, "data", img.base64_data.data(), img.base64_data.size());
        }
    };

    if (proto == AiProtocol::OpenAiCompat) {
        // 仅保留“最后一条 User 消息之后”的同轮工具链 reasoning_content（兼容 DeepSeek 思考模式工具续接），
        // 跨轮历史思考链在序列化层自动剥离，避免污染上下文并保持 KV-Cache 稳定（不修改持久化 history_）。
        size_t last_user_idx = std::string::npos;
        for (size_t idx = 0; idx < req.messages.size(); ++idx) {
            if (req.messages[idx].role == AiMessageRole::User) {
                last_user_idx = idx;
            }
        }
        yyjson_mut_val* msgs = yyjson_mut_obj_add_arr(mdoc.get(), root, "messages");
        size_t i = 0;
        while (i < req.messages.size()) {
            const auto& m = req.messages[i];
            if (m.role == AiMessageRole::Tool) {
                std::vector<AiImageAttachment> tool_images;
                while (i < req.messages.size() && req.messages[i].role == AiMessageRole::Tool) {
                    const auto& tm = req.messages[i];
                    yyjson_mut_val* obj = yyjson_mut_arr_add_obj(mdoc.get(), msgs);
                    yyjson_mut_obj_add_str(mdoc.get(), obj, "role", "tool");
                    yyjson_mut_obj_add_strncpy(mdoc.get(), obj, "content", tm.content.data(), tm.content.size());
                    yyjson_mut_obj_add_strncpy(mdoc.get(), obj, "tool_call_id",
                                               tm.tool_call_id.data(), tm.tool_call_id.size());
                    for (const auto& img : tm.images) {
                        if (!img.base64_data.empty()) tool_images.push_back(img);
                    }
                    ++i;
                }
                if (!tool_images.empty()) {
                    yyjson_mut_val* uobj = yyjson_mut_arr_add_obj(mdoc.get(), msgs);
                    yyjson_mut_obj_add_str(mdoc.get(), uobj, "role", "user");
                    yyjson_mut_val* parts = yyjson_mut_obj_add_arr(mdoc.get(), uobj, "content");
                    yyjson_mut_val* tp = yyjson_mut_arr_add_obj(mdoc.get(), parts);
                    yyjson_mut_obj_add_str(mdoc.get(), tp, "type", "text");
                    yyjson_mut_obj_add_str(mdoc.get(), tp, "text", "[工具返回图像观察，请结合视觉内容分析]");
                    append_openai_image_parts(parts, tool_images);
                }
                continue;
            }
            yyjson_mut_val* obj = yyjson_mut_arr_add_obj(mdoc.get(), msgs);
            const char* role_str = "user";
            switch (m.role) {
                case AiMessageRole::System:    role_str = "system"; break;
                case AiMessageRole::User:      role_str = "user"; break;
                case AiMessageRole::Assistant: role_str = "assistant"; break;
                case AiMessageRole::Tool:      role_str = "tool"; break;
            }
            yyjson_mut_obj_add_str(mdoc.get(), obj, "role", role_str);
            if (m.role == AiMessageRole::User && has_valid_image(m.images)) {
                yyjson_mut_val* parts = yyjson_mut_obj_add_arr(mdoc.get(), obj, "content");
                if (!m.content.empty()) {
                    yyjson_mut_val* tp = yyjson_mut_arr_add_obj(mdoc.get(), parts);
                    yyjson_mut_obj_add_str(mdoc.get(), tp, "type", "text");
                    yyjson_mut_obj_add_strncpy(mdoc.get(), tp, "text", m.content.data(), m.content.size());
                }
                append_openai_image_parts(parts, m.images);
            } else {
                yyjson_mut_obj_add_strncpy(mdoc.get(), obj, "content", m.content.data(), m.content.size());
            }
            if (m.role == AiMessageRole::Assistant && !m.tool_calls.empty()) {
                const bool in_current_turn = (last_user_idx == std::string::npos) || (i > last_user_idx);
                if (in_current_turn && !m.reasoning_content.empty()) {
                    yyjson_mut_obj_add_strncpy(mdoc.get(), obj, "reasoning_content",
                                               m.reasoning_content.data(), m.reasoning_content.size());
                }
                yyjson_mut_val* tcs = yyjson_mut_obj_add_arr(mdoc.get(), obj, "tool_calls");
                for (const auto& tc : m.tool_calls) {
                    yyjson_mut_val* tc_obj = yyjson_mut_arr_add_obj(mdoc.get(), tcs);
                    yyjson_mut_obj_add_strncpy(mdoc.get(), tc_obj, "id", tc.id.data(), tc.id.size());
                    yyjson_mut_obj_add_str(mdoc.get(), tc_obj, "type", "function");
                    yyjson_mut_val* fn = yyjson_mut_obj_add_obj(mdoc.get(), tc_obj, "function");
                    yyjson_mut_obj_add_strncpy(mdoc.get(), fn, "name", tc.name.data(), tc.name.size());
                    const std::string args = tc.arguments_json.empty() ? "{}" : tc.arguments_json;
                    yyjson_mut_obj_add_strncpy(mdoc.get(), fn, "arguments", args.data(), args.size());
                }
            }
            ++i;
        }
        if (!req.tools.empty()) {
            yyjson_mut_val* tools = yyjson_mut_obj_add_arr(mdoc.get(), root, "tools");
            for (const auto& t : req.tools) {
                yyjson_mut_val* tobj = yyjson_mut_arr_add_obj(mdoc.get(), tools);
                yyjson_mut_obj_add_str(mdoc.get(), tobj, "type", "function");
                yyjson_mut_val* fn = yyjson_mut_obj_add_obj(mdoc.get(), tobj, "function");
                yyjson_mut_obj_add_strncpy(mdoc.get(), fn, "name", t.name.data(), t.name.size());
                yyjson_mut_obj_add_strncpy(mdoc.get(), fn, "description", t.description.data(), t.description.size());
                add_parsed_schema(fn, "parameters", t.parameters_json);
            }
        }
    } else if (proto == AiProtocol::OpenAiResponses) {
        // OpenAI Responses /responses 协议：system 走顶层 instructions，对话与工具调用扁平排入 input，tools 顶层平铺。
        std::string instructions;
        for (const auto& m : req.messages) {
            if (m.role == AiMessageRole::System && !m.content.empty()) {
                if (!instructions.empty()) instructions += "\n\n";
                instructions += m.content;
            }
        }
        if (!instructions.empty()) {
            yyjson_mut_obj_add_strncpy(mdoc.get(), root, "instructions", instructions.data(), instructions.size());
        }

        yyjson_mut_val* input = yyjson_mut_obj_add_arr(mdoc.get(), root, "input");
        size_t i = 0;
        while (i < req.messages.size()) {
            const auto& m = req.messages[i];
            if (m.role == AiMessageRole::System) {
                ++i;
                continue;
            }
            if (m.role == AiMessageRole::User) {
                yyjson_mut_val* obj = yyjson_mut_arr_add_obj(mdoc.get(), input);
                yyjson_mut_obj_add_str(mdoc.get(), obj, "type", "message");
                yyjson_mut_obj_add_str(mdoc.get(), obj, "role", "user");
                if (has_valid_image(m.images)) {
                    yyjson_mut_val* parts = yyjson_mut_obj_add_arr(mdoc.get(), obj, "content");
                    if (!m.content.empty()) {
                        yyjson_mut_val* tp = yyjson_mut_arr_add_obj(mdoc.get(), parts);
                        yyjson_mut_obj_add_str(mdoc.get(), tp, "type", "input_text");
                        yyjson_mut_obj_add_strncpy(mdoc.get(), tp, "text", m.content.data(), m.content.size());
                    }
                    append_responses_image_parts(parts, m.images);
                } else {
                    yyjson_mut_obj_add_strncpy(mdoc.get(), obj, "content", m.content.data(), m.content.size());
                }
                ++i;
                continue;
            }
            if (m.role == AiMessageRole::Tool) {
                std::vector<AiImageAttachment> tool_images;
                while (i < req.messages.size() && req.messages[i].role == AiMessageRole::Tool) {
                    const auto& tm = req.messages[i];
                    yyjson_mut_val* obj = yyjson_mut_arr_add_obj(mdoc.get(), input);
                    yyjson_mut_obj_add_str(mdoc.get(), obj, "type", "function_call_output");
                    yyjson_mut_obj_add_strncpy(mdoc.get(), obj, "call_id",
                                               tm.tool_call_id.data(), tm.tool_call_id.size());
                    yyjson_mut_obj_add_strncpy(mdoc.get(), obj, "output",
                                               tm.content.data(), tm.content.size());
                    for (const auto& img : tm.images) {
                        if (!img.base64_data.empty()) tool_images.push_back(img);
                    }
                    ++i;
                }
                if (!tool_images.empty()) {
                    yyjson_mut_val* uobj = yyjson_mut_arr_add_obj(mdoc.get(), input);
                    yyjson_mut_obj_add_str(mdoc.get(), uobj, "type", "message");
                    yyjson_mut_obj_add_str(mdoc.get(), uobj, "role", "user");
                    yyjson_mut_val* parts = yyjson_mut_obj_add_arr(mdoc.get(), uobj, "content");
                    yyjson_mut_val* tp = yyjson_mut_arr_add_obj(mdoc.get(), parts);
                    yyjson_mut_obj_add_str(mdoc.get(), tp, "type", "input_text");
                    yyjson_mut_obj_add_str(mdoc.get(), tp, "text", "[工具返回图像观察，请结合视觉内容分析]");
                    append_responses_image_parts(parts, tool_images);
                }
                continue;
            }
            // Assistant：先放文本消息（如有内容或无工具调用），再为每次工具调用追加 function_call 项。
            if (!m.content.empty() || m.tool_calls.empty()) {
                yyjson_mut_val* obj = yyjson_mut_arr_add_obj(mdoc.get(), input);
                yyjson_mut_obj_add_str(mdoc.get(), obj, "type", "message");
                yyjson_mut_obj_add_str(mdoc.get(), obj, "role", "assistant");
                yyjson_mut_obj_add_strncpy(mdoc.get(), obj, "content", m.content.data(), m.content.size());
            }
            for (const auto& tc : m.tool_calls) {
                yyjson_mut_val* fc = yyjson_mut_arr_add_obj(mdoc.get(), input);
                yyjson_mut_obj_add_str(mdoc.get(), fc, "type", "function_call");
                yyjson_mut_obj_add_strncpy(mdoc.get(), fc, "call_id", tc.id.data(), tc.id.size());
                yyjson_mut_obj_add_strncpy(mdoc.get(), fc, "name", tc.name.data(), tc.name.size());
                const std::string args = tc.arguments_json.empty() ? "{}" : tc.arguments_json;
                yyjson_mut_obj_add_strncpy(mdoc.get(), fc, "arguments", args.data(), args.size());
            }
            ++i;
        }
        if (!req.tools.empty()) {
            yyjson_mut_val* tools = yyjson_mut_obj_add_arr(mdoc.get(), root, "tools");
            for (const auto& t : req.tools) {
                yyjson_mut_val* tobj = yyjson_mut_arr_add_obj(mdoc.get(), tools);
                yyjson_mut_obj_add_str(mdoc.get(), tobj, "type", "function");
                yyjson_mut_obj_add_strncpy(mdoc.get(), tobj, "name", t.name.data(), t.name.size());
                yyjson_mut_obj_add_strncpy(mdoc.get(), tobj, "description", t.description.data(), t.description.size());
                add_parsed_schema(tobj, "parameters", t.parameters_json);
            }
        }
    } else {
        // Anthropic /messages 协议：提取 system 到顶层字段并启用 ephemeral prompt caching 断点，
        // 连续 Tool/User 合并为单条 user 消息避免连续 user 触发 400。
        auto attach_ephemeral_cache = [&](yyjson_mut_val* target_obj) {
            if (!target_obj || !yyjson_mut_is_obj(target_obj)) return;
            yyjson_mut_val* cc = yyjson_mut_obj_add_obj(mdoc.get(), target_obj, "cache_control");
            yyjson_mut_obj_add_str(mdoc.get(), cc, "type", "ephemeral");
        };

        std::string system_text;
        for (const auto& m : req.messages) {
            if (m.role == AiMessageRole::System && !m.content.empty()) {
                if (!system_text.empty()) system_text += "\n\n";
                system_text += m.content;
            }
        }
        if (!system_text.empty()) {
            yyjson_mut_val* sys_arr = yyjson_mut_obj_add_arr(mdoc.get(), root, "system");
            yyjson_mut_val* sys_blk = yyjson_mut_arr_add_obj(mdoc.get(), sys_arr);
            yyjson_mut_obj_add_str(mdoc.get(), sys_blk, "type", "text");
            yyjson_mut_obj_add_strncpy(mdoc.get(), sys_blk, "text", system_text.data(), system_text.size());
            attach_ephemeral_cache(sys_blk);
        }

        yyjson_mut_val* msgs = yyjson_mut_obj_add_arr(mdoc.get(), root, "messages");
        std::vector<yyjson_mut_val*> user_msg_objs;
        size_t i = 0;
        while (i < req.messages.size()) {
            const auto& m = req.messages[i];
            if (m.role == AiMessageRole::System) {
                ++i;
                continue;
            }
            if (m.role == AiMessageRole::Tool || m.role == AiMessageRole::User) {
                // 检查本段是否仅包含单条纯文本 User（无图片、无紧随的 Tool/User）
                size_t next_non_sys = i + 1;
                while (next_non_sys < req.messages.size() &&
                       req.messages[next_non_sys].role == AiMessageRole::System) {
                    ++next_non_sys;
                }
                const bool next_is_user_like =
                    next_non_sys < req.messages.size() &&
                    (req.messages[next_non_sys].role == AiMessageRole::User ||
                     req.messages[next_non_sys].role == AiMessageRole::Tool);
                if (m.role == AiMessageRole::User && !has_valid_image(m.images) && !next_is_user_like) {
                    yyjson_mut_val* obj = yyjson_mut_arr_add_obj(mdoc.get(), msgs);
                    yyjson_mut_obj_add_str(mdoc.get(), obj, "role", "user");
                    yyjson_mut_obj_add_strncpy(mdoc.get(), obj, "content", m.content.data(), m.content.size());
                    user_msg_objs.push_back(obj);
                    ++i;
                    continue;
                }

                yyjson_mut_val* obj = yyjson_mut_arr_add_obj(mdoc.get(), msgs);
                yyjson_mut_obj_add_str(mdoc.get(), obj, "role", "user");
                yyjson_mut_val* content_arr = yyjson_mut_obj_add_arr(mdoc.get(), obj, "content");
                user_msg_objs.push_back(obj);
                while (i < req.messages.size()) {
                    const auto& cur = req.messages[i];
                    if (cur.role == AiMessageRole::System) { ++i; continue; }
                    if (cur.role == AiMessageRole::Tool) {
                        yyjson_mut_val* blk = yyjson_mut_arr_add_obj(mdoc.get(), content_arr);
                        yyjson_mut_obj_add_str(mdoc.get(), blk, "type", "tool_result");
                        yyjson_mut_obj_add_strncpy(mdoc.get(), blk, "tool_use_id",
                                                   cur.tool_call_id.data(), cur.tool_call_id.size());
                        if (has_valid_image(cur.images)) {
                            yyjson_mut_val* tr_arr = yyjson_mut_obj_add_arr(mdoc.get(), blk, "content");
                            if (!cur.content.empty()) {
                                yyjson_mut_val* tb = yyjson_mut_arr_add_obj(mdoc.get(), tr_arr);
                                yyjson_mut_obj_add_str(mdoc.get(), tb, "type", "text");
                                yyjson_mut_obj_add_strncpy(mdoc.get(), tb, "text", cur.content.data(), cur.content.size());
                            }
                            append_anthropic_image_blocks(tr_arr, cur.images);
                        } else {
                            yyjson_mut_obj_add_strncpy(mdoc.get(), blk, "content",
                                                       cur.content.data(), cur.content.size());
                        }
                        ++i;
                        continue;
                    }
                    if (cur.role == AiMessageRole::User) {
                        append_anthropic_image_blocks(content_arr, cur.images);
                        if (!cur.content.empty()) {
                            yyjson_mut_val* tb = yyjson_mut_arr_add_obj(mdoc.get(), content_arr);
                            yyjson_mut_obj_add_str(mdoc.get(), tb, "type", "text");
                            yyjson_mut_obj_add_strncpy(mdoc.get(), tb, "text", cur.content.data(), cur.content.size());
                        }
                        ++i;
                        continue;
                    }
                    break;
                }
                continue;
            }
            // Assistant
            yyjson_mut_val* obj = yyjson_mut_arr_add_obj(mdoc.get(), msgs);
            yyjson_mut_obj_add_str(mdoc.get(), obj, "role", "assistant");
            if (m.tool_calls.empty()) {
                yyjson_mut_obj_add_strncpy(mdoc.get(), obj, "content", m.content.data(), m.content.size());
            } else {
                yyjson_mut_val* blocks = yyjson_mut_obj_add_arr(mdoc.get(), obj, "content");
                if (!m.content.empty()) {
                    yyjson_mut_val* tb = yyjson_mut_arr_add_obj(mdoc.get(), blocks);
                    yyjson_mut_obj_add_str(mdoc.get(), tb, "type", "text");
                    yyjson_mut_obj_add_strncpy(mdoc.get(), tb, "text", m.content.data(), m.content.size());
                }
                for (const auto& tc : m.tool_calls) {
                    yyjson_mut_val* tu = yyjson_mut_arr_add_obj(mdoc.get(), blocks);
                    yyjson_mut_obj_add_str(mdoc.get(), tu, "type", "tool_use");
                    yyjson_mut_obj_add_strncpy(mdoc.get(), tu, "id", tc.id.data(), tc.id.size());
                    yyjson_mut_obj_add_strncpy(mdoc.get(), tu, "name", tc.name.data(), tc.name.size());
                    add_parsed_schema(tu, "input", tc.arguments_json.empty() ? "{}" : tc.arguments_json);
                }
            }
            ++i;
        }
        // 多轮对话时在倒数第 2 条 user 消息末尾放置缓存断点，命中前缀 KV Cache
        if (user_msg_objs.size() >= 2u) {
            yyjson_mut_val* cache_u = user_msg_objs[user_msg_objs.size() - 2u];
            yyjson_mut_val* cval = yyjson_mut_obj_get(cache_u, "content");
            if (yyjson_mut_is_arr(cval) && yyjson_mut_arr_size(cval) > 0) {
                attach_ephemeral_cache(yyjson_mut_arr_get_last(cval));
            } else if (yyjson_mut_is_str(cval)) {
                const std::string txt(yyjson_mut_get_str(cval), yyjson_mut_get_len(cval));
                yyjson_mut_obj_remove_key(cache_u, "content");
                yyjson_mut_val* carr = yyjson_mut_obj_add_arr(mdoc.get(), cache_u, "content");
                yyjson_mut_val* tb = yyjson_mut_arr_add_obj(mdoc.get(), carr);
                yyjson_mut_obj_add_str(mdoc.get(), tb, "type", "text");
                yyjson_mut_obj_add_strncpy(mdoc.get(), tb, "text", txt.data(), txt.size());
                attach_ephemeral_cache(tb);
            }
        }
        if (!req.tools.empty()) {
            yyjson_mut_val* tools = yyjson_mut_obj_add_arr(mdoc.get(), root, "tools");
            yyjson_mut_val* last_tool = nullptr;
            for (const auto& t : req.tools) {
                yyjson_mut_val* tobj = yyjson_mut_arr_add_obj(mdoc.get(), tools);
                yyjson_mut_obj_add_strncpy(mdoc.get(), tobj, "name", t.name.data(), t.name.size());
                yyjson_mut_obj_add_strncpy(mdoc.get(), tobj, "description", t.description.data(), t.description.size());
                add_parsed_schema(tobj, "input_schema", t.parameters_json);
                last_tool = tobj;
            }
            attach_ephemeral_cache(last_tool);
        }
    }

    size_t len = 0;
    char* raw = yyjson_mut_write_opts(mdoc.get(), 0, nullptr, &len, nullptr);
    if (!raw) {
        if (out_error) *out_error = "序列化 AI 请求 JSON 失败。";
        return {};
    }
    std::string out(raw, len);
    std::free(raw);
    return out;
}

std::string extract_ai_error_summary(std::string_view response_body, int32_t http_status) {
    const std::string prefix = http_status > 0 ? ("HTTP " + std::to_string(http_status) + ": ") : "";
    const std::string trimmed = trim_copy(response_body);
    if (trimmed.empty()) {
        return prefix + "服务端返回空错误响应。";
    }
    using DocPtr = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;
    DocPtr doc(yyjson_read(trimmed.data(), trimmed.size(), 0), &yyjson_doc_free);
    if (doc) {
        yyjson_val* root = yyjson_doc_get_root(doc.get());
        if (yyjson_is_obj(root)) {
            auto format_err_obj = [&](yyjson_val* err) -> std::string {
                if (yyjson_is_obj(err)) {
                    const auto msg = json_str_view(err, "message");
                    const auto typ = json_str_view(err, "type");
                    const auto code = json_str_view(err, "code");
                    std::string detail;
                    if (!typ.empty()) { detail += "["; detail += typ; detail += "] "; }
                    else if (!code.empty()) { detail += "["; detail += code; detail += "] "; }
                    if (!msg.empty()) {
                        detail.append(msg.data(), msg.size());
                        return prefix + detail;
                    }
                } else if (yyjson_is_str(err)) {
                    return prefix + std::string(yyjson_get_str(err), yyjson_get_len(err));
                }
                return {};
            };
            if (yyjson_val* err = yyjson_obj_get(root, "error"); err && !yyjson_is_null(err)) {
                if (std::string s = format_err_obj(err); !s.empty()) return s;
            }
            if (yyjson_val* resp = yyjson_obj_get(root, "response"); yyjson_is_obj(resp)) {
                if (yyjson_val* err = yyjson_obj_get(resp, "error"); err && !yyjson_is_null(err)) {
                    if (std::string s = format_err_obj(err); !s.empty()) return s;
                }
            }
            if (const auto msg = json_str_view(root, "message"); !msg.empty()) {
                return prefix + std::string(msg.data(), msg.size());
            }
            if (const auto detail = json_str_view(root, "detail"); !detail.empty()) {
                return prefix + std::string(detail.data(), detail.size());
            }
        }
    }
    // 兜底截断原文（安全避开 UTF-8 多字节中间切断）
    std::string snippet = trimmed;
    if (snippet.size() > 360u) {
        size_t cut = 360u;
        while (cut > 0 && (static_cast<unsigned char>(snippet[cut]) & 0xC0u) == 0x80u) --cut;
        snippet.resize(cut);
        snippet += "...";
    }
    return prefix + snippet;
}

AiSseStreamParser::AiSseStreamParser(AiProtocol protocol, AiStreamCallbacks callbacks)
    : protocol_(protocol), callbacks_(std::move(callbacks)) {}

void AiSseStreamParser::emit_text(std::string_view chunk) {
    if (chunk.empty()) return;
    const std::string ready = split_complete_utf8(utf8_text_carry_, chunk);
    if (ready.empty()) return;
    text_.append(ready);
    if (callbacks_.on_text_delta) callbacks_.on_text_delta(ready);
}

void AiSseStreamParser::emit_reasoning(std::string_view chunk) {
    if (chunk.empty()) return;
    const std::string ready = split_complete_utf8(utf8_reason_carry_, chunk);
    if (ready.empty()) return;
    reasoning_.append(ready);
    if (callbacks_.on_reasoning_delta) callbacks_.on_reasoning_delta(ready);
}

void AiSseStreamParser::emit_usage() {
    has_usage_ = true;
    if (callbacks_.on_usage) callbacks_.on_usage(usage_);
}

void AiSseStreamParser::flush_utf8_carry() {
    if (!utf8_text_carry_.empty()) {
        text_.append(utf8_text_carry_);
        if (callbacks_.on_text_delta) callbacks_.on_text_delta(utf8_text_carry_);
        utf8_text_carry_.clear();
    }
    if (!utf8_reason_carry_.empty()) {
        reasoning_.append(utf8_reason_carry_);
        if (callbacks_.on_reasoning_delta) callbacks_.on_reasoning_delta(utf8_reason_carry_);
        utf8_reason_carry_.clear();
    }
}

void AiSseStreamParser::feed(std::string_view chunk) {
    if (chunk.empty()) return;
    if (raw_capture_.size() < 4u * 1024u * 1024u) {
        const size_t take = std::min(chunk.size(), 4u * 1024u * 1024u - raw_capture_.size());
        raw_capture_.append(chunk.data(), take);
    }
    line_buf_.append(chunk.data(), chunk.size());

    size_t start = 0;
    while (start < line_buf_.size()) {
        const size_t nl = line_buf_.find('\n', start);
        if (nl == std::string::npos) break;
        std::string_view line(line_buf_.data() + start, nl - start);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        process_line(line);
        start = nl + 1;
    }
    if (start > 0) line_buf_.erase(0, start);
}

void AiSseStreamParser::process_line(std::string_view line) {
    if (line.empty()) {
        flush_event();
        return;
    }
    if (line.front() == ':') return; // SSE comment / keepalive
    if (line.starts_with("event:")) {
        std::string_view v = line.substr(6);
        while (!v.empty() && (v.front() == ' ' || v.front() == '\t')) v.remove_prefix(1);
        current_event_.assign(v.data(), v.size());
        return;
    }
    if (line.starts_with("data:")) {
        saw_sse_data_ = true;
        std::string_view v = line.substr(5);
        if (!v.empty() && v.front() == ' ') v.remove_prefix(1);
        if (!current_data_.empty()) current_data_.push_back('\n');
        current_data_.append(v.data(), v.size());
        return;
    }
}

void AiSseStreamParser::flush_event() {
    if (current_data_.empty()) {
        current_event_.clear();
        return;
    }
    const std::string ev = std::move(current_event_);
    const std::string data = std::move(current_data_);
    current_event_.clear();
    current_data_.clear();

    if (protocol_ == AiProtocol::OpenAiCompat) {
        handle_openai_data(data);
    } else if (protocol_ == AiProtocol::OpenAiResponses) {
        handle_openai_responses_data(ev, data);
    } else {
        handle_anthropic_data(ev, data);
    }
}

void AiSseStreamParser::handle_openai_data(std::string_view payload) {
    const std::string trimmed = trim_copy(payload);
    if (trimmed.empty()) return;
    if (trimmed == "[DONE]") {
        saw_done_ = true;
        return;
    }

    using DocPtr = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;
    DocPtr doc(yyjson_read(trimmed.data(), trimmed.size(), 0), &yyjson_doc_free);
    if (!doc) return;
    yyjson_val* root = yyjson_doc_get_root(doc.get());
    if (!yyjson_is_obj(root)) return;

    if (yyjson_val* err = yyjson_obj_get(root, "error"); err && !yyjson_is_null(err)) {
        has_error_ = true;
        error_ = extract_ai_error_summary(trimmed, 0);
        return;
    }

    if (yyjson_val* usage = yyjson_obj_get(root, "usage"); parse_openai_usage_obj(usage, usage_)) {
        emit_usage();
    }

    yyjson_val* choices = yyjson_obj_get(root, "choices");
    if (!yyjson_is_arr(choices) || yyjson_arr_size(choices) == 0) return;
    yyjson_val* choice = yyjson_arr_get_first(choices);
    if (!yyjson_is_obj(choice)) return;

    if (const auto fr = json_str_view(choice, "finish_reason"); !fr.empty()) {
        finish_reason_.assign(fr.data(), fr.size());
    }

    yyjson_val* delta = yyjson_obj_get(choice, "delta");
    if (!yyjson_is_obj(delta)) delta = yyjson_obj_get(choice, "message");
    if (!yyjson_is_obj(delta)) return;

    if (const auto r = json_str_view(delta, "reasoning_content"); !r.empty()) {
        emit_reasoning(r);
    } else if (const auto r2 = json_str_view(delta, "reasoning"); !r2.empty()) {
        emit_reasoning(r2);
    }

    if (const auto c = json_str_view(delta, "content"); !c.empty()) {
        emit_text(c);
    }

    if (yyjson_val* tcs = yyjson_obj_get(delta, "tool_calls"); yyjson_is_arr(tcs)) {
        size_t i = 0, max = 0;
        yyjson_val* tc = nullptr;
        yyjson_arr_foreach(tcs, i, max, tc) {
            if (!yyjson_is_obj(tc)) continue;
            int32_t idx = next_auto_tool_index_;
            if (yyjson_val* iv = yyjson_obj_get(tc, "index"); yyjson_is_int(iv)) {
                idx = static_cast<int32_t>(yyjson_get_sint(iv));
                next_auto_tool_index_ = std::max(next_auto_tool_index_, idx + 1);
            } else {
                ++next_auto_tool_index_;
            }
            PendingTool& slot = pending_tools_[idx];
            if (const auto id = json_str_view(tc, "id"); !id.empty()) {
                slot.id.assign(id.data(), id.size());
            }
            if (yyjson_val* fn = yyjson_obj_get(tc, "function"); yyjson_is_obj(fn)) {
                if (const auto name = json_str_view(fn, "name"); !name.empty()) {
                    slot.name.append(name.data(), name.size());
                }
                if (const auto args = json_str_view(fn, "arguments"); !args.empty()) {
                    slot.arguments.append(args.data(), args.size());
                    slot.has_delta_args = true;
                }
            }
        }
    }
}

void AiSseStreamParser::handle_openai_responses_data(std::string_view event_name, std::string_view payload) {
    const std::string trimmed = trim_copy(payload);
    if (trimmed.empty()) return;
    if (trimmed == "[DONE]") {
        saw_done_ = true;
        return;
    }

    using DocPtr = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;
    DocPtr doc(yyjson_read(trimmed.data(), trimmed.size(), 0), &yyjson_doc_free);
    if (!doc) return;
    yyjson_val* root = yyjson_doc_get_root(doc.get());
    if (!yyjson_is_obj(root)) return;

    std::string_view type = json_str_view(root, "type");
    if (type.empty()) type = event_name;

    if (type == "error" || type == "response.failed") {
        has_error_ = true;
        error_ = extract_ai_error_summary(trimmed, 0);
        return;
    }
    if (yyjson_val* err = yyjson_obj_get(root, "error"); err && !yyjson_is_null(err)) {
        has_error_ = true;
        error_ = extract_ai_error_summary(trimmed, 0);
        return;
    }

    auto resolve_tool_index = [&](yyjson_val* obj, std::string_view item_id_hint = {}) -> int32_t {
        if (yyjson_val* iv = yyjson_obj_get(obj, "output_index"); yyjson_is_int(iv)) {
            const int32_t idx = static_cast<int32_t>(yyjson_get_sint(iv));
            next_auto_tool_index_ = std::max(next_auto_tool_index_, idx + 1);
            if (!item_id_hint.empty()) {
                responses_item_index_[std::string(item_id_hint)] = idx;
            }
            return idx;
        }
        std::string_view iid = item_id_hint.empty() ? json_str_view(obj, "item_id") : item_id_hint;
        if (!iid.empty()) {
            const auto it = responses_item_index_.find(std::string(iid));
            if (it != responses_item_index_.end()) return it->second;
            const int32_t idx = next_auto_tool_index_++;
            responses_item_index_[std::string(iid)] = idx;
            return idx;
        }
        return next_auto_tool_index_++;
    };

    auto extract_message_content = [&](yyjson_val* msg_item) {
        if (!yyjson_is_obj(msg_item)) return;
        yyjson_val* content = yyjson_obj_get(msg_item, "content");
        if (!yyjson_is_arr(content)) return;
        size_t i = 0, max = 0;
        yyjson_val* part = nullptr;
        yyjson_arr_foreach(content, i, max, part) {
            if (!yyjson_is_obj(part)) continue;
            const auto pt = json_str_view(part, "type");
            if (pt == "output_text" || pt == "text") {
                if (const auto t = json_str_view(part, "text"); !t.empty()) emit_text(t);
            } else if (pt == "refusal") {
                if (const auto r = json_str_view(part, "refusal"); !r.empty()) emit_text(r);
            }
        }
    };

    auto extract_reasoning_item = [&](yyjson_val* r_item) {
        if (!yyjson_is_obj(r_item)) return;
        auto emit_arr = [&](const char* arr_key) {
            yyjson_val* arr = yyjson_obj_get(r_item, arr_key);
            if (!yyjson_is_arr(arr)) return;
            size_t i = 0, max = 0;
            yyjson_val* part = nullptr;
            yyjson_arr_foreach(arr, i, max, part) {
                if (!yyjson_is_obj(part)) continue;
                const auto t = json_str_view(part, "text");
                if (t.empty()) continue;
                if (!reasoning_.empty() && reasoning_.back() != '\n') emit_reasoning("\n");
                emit_reasoning(t);
            }
        };
        emit_arr("summary");
        emit_arr("content");
    };

    if (type == "response.output_text.delta" || type == "response.refusal.delta") {
        if (const auto d = json_str_view(root, "delta"); !d.empty()) {
            responses_saw_text_delta_ = true;
            emit_text(d);
        }
        return;
    }
    if (type == "response.output_text.done") {
        if (!responses_saw_text_delta_) {
            if (const auto t = json_str_view(root, "text"); !t.empty()) {
                responses_saw_text_delta_ = true;
                emit_text(t);
            }
        }
        return;
    }
    if (type == "response.reasoning_summary_part.added") {
        if (!reasoning_.empty() && reasoning_.back() != '\n') {
            emit_reasoning("\n");
        }
        return;
    }
    if (type == "response.reasoning_summary_text.delta" ||
        type == "response.reasoning_text.delta" ||
        type == "response.reasoning.delta") {
        if (const auto d = json_str_view(root, "delta"); !d.empty()) {
            responses_saw_reasoning_delta_ = true;
            emit_reasoning(d);
        }
        return;
    }
    if (type == "response.reasoning_summary_text.done" || type == "response.reasoning_text.done") {
        if (!responses_saw_reasoning_delta_) {
            if (const auto t = json_str_view(root, "text"); !t.empty()) {
                responses_saw_reasoning_delta_ = true;
                emit_reasoning(t);
            }
        }
        return;
    }
    if (type == "response.output_item.added") {
        yyjson_val* item = yyjson_obj_get(root, "item");
        if (!yyjson_is_obj(item)) return;
        const auto item_type = json_str_view(item, "type");
        if (item_type == "function_call") {
            const auto item_id = json_str_view(item, "id");
            const int32_t idx = resolve_tool_index(root, item_id);
            PendingTool& slot = pending_tools_[idx];
            const auto call_id = json_str_view(item, "call_id");
            if (!call_id.empty()) {
                slot.id.assign(call_id.data(), call_id.size());
            } else if (!item_id.empty() && slot.id.empty()) {
                slot.id.assign(item_id.data(), item_id.size());
            }
            if (const auto name = json_str_view(item, "name"); !name.empty()) {
                slot.name.assign(name.data(), name.size());
            }
            if (const auto args = json_str_view(item, "arguments"); !args.empty() && !slot.has_delta_args) {
                slot.arguments.assign(args.data(), args.size());
            }
        }
        return;
    }
    if (type == "response.function_call_arguments.delta") {
        const int32_t idx = resolve_tool_index(root);
        PendingTool& slot = pending_tools_[idx];
        if (!slot.has_delta_args) {
            slot.arguments.clear();
            slot.has_delta_args = true;
        }
        if (const auto d = json_str_view(root, "delta"); !d.empty()) {
            slot.arguments.append(d.data(), d.size());
        }
        return;
    }
    if (type == "response.function_call_arguments.done") {
        const int32_t idx = resolve_tool_index(root);
        PendingTool& slot = pending_tools_[idx];
        if (slot.name.empty()) {
            if (const auto name = json_str_view(root, "name"); !name.empty()) {
                slot.name.assign(name.data(), name.size());
            }
        }
        if (const auto args = json_str_view(root, "arguments");
            !args.empty() && (!slot.has_delta_args || trim_copy(slot.arguments).empty())) {
            slot.arguments.assign(args.data(), args.size());
        }
        return;
    }
    if (type == "response.output_item.done") {
        yyjson_val* item = yyjson_obj_get(root, "item");
        if (!yyjson_is_obj(item)) return;
        const auto item_type = json_str_view(item, "type");
        if (item_type == "function_call") {
            const auto item_id = json_str_view(item, "id");
            const int32_t idx = resolve_tool_index(root, item_id);
            PendingTool& slot = pending_tools_[idx];
            const auto call_id = json_str_view(item, "call_id");
            if (!call_id.empty()) {
                slot.id.assign(call_id.data(), call_id.size());
            } else if (!item_id.empty() && slot.id.empty()) {
                slot.id.assign(item_id.data(), item_id.size());
            }
            if (const auto name = json_str_view(item, "name"); !name.empty()) {
                slot.name.assign(name.data(), name.size());
            }
            if (const auto args = json_str_view(item, "arguments");
                !args.empty() && trim_copy(slot.arguments).empty()) {
                slot.arguments.assign(args.data(), args.size());
            }
        } else if (item_type == "message") {
            if (!responses_saw_text_delta_ && text_.empty()) {
                extract_message_content(item);
            }
        } else if (item_type == "reasoning") {
            if (!responses_saw_reasoning_delta_ && reasoning_.empty()) {
                extract_reasoning_item(item);
            }
        }
        return;
    }
    if (type == "response.completed" || type == "response.incomplete") {
        saw_done_ = true;
        yyjson_val* resp = yyjson_obj_get(root, "response");
        if (yyjson_is_obj(resp)) {
            if (yyjson_val* usage = yyjson_obj_get(resp, "usage"); parse_responses_usage_obj(usage, usage_)) {
                emit_usage();
            }
            if (type == "response.incomplete") {
                std::string_view reason;
                if (yyjson_val* inc = yyjson_obj_get(resp, "incomplete_details"); yyjson_is_obj(inc)) {
                    reason = json_str_view(inc, "reason");
                }
                finish_reason_ = reason.empty() ? "incomplete" : std::string(reason);
            } else {
                const auto st = json_str_view(resp, "status");
                if (!st.empty()) finish_reason_.assign(st.data(), st.size());
            }
            // 若网关跳过流式 delta 直接在 completed 中返回整包 output，兜底提取。
            if (text_.empty() && pending_tools_.empty() && reasoning_.empty()) {
                if (yyjson_val* output = yyjson_obj_get(resp, "output"); yyjson_is_arr(output)) {
                    size_t i = 0, max = 0;
                    yyjson_val* item = nullptr;
                    yyjson_arr_foreach(output, i, max, item) {
                        if (!yyjson_is_obj(item)) continue;
                        const auto it = json_str_view(item, "type");
                        if (it == "message") {
                            extract_message_content(item);
                        } else if (it == "reasoning") {
                            extract_reasoning_item(item);
                        } else if (it == "function_call") {
                            PendingTool& slot = pending_tools_[static_cast<int32_t>(i)];
                            const auto cid = json_str_view(item, "call_id");
                            const auto iid = json_str_view(item, "id");
                            slot.id = std::string(!cid.empty() ? cid : iid);
                            slot.name = std::string(json_str_view(item, "name"));
                            slot.arguments = std::string(json_str_view(item, "arguments"));
                        }
                    }
                } else if (const auto ot = json_str_view(resp, "output_text"); !ot.empty()) {
                    emit_text(ot);
                }
            }
        }
        if (!pending_tools_.empty()) {
            finish_reason_ = "tool_calls";
        }
        return;
    }
}

void AiSseStreamParser::handle_anthropic_data(std::string_view event_name, std::string_view payload) {
    const std::string trimmed = trim_copy(payload);
    if (trimmed.empty()) return;

    using DocPtr = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;
    DocPtr doc(yyjson_read(trimmed.data(), trimmed.size(), 0), &yyjson_doc_free);
    if (!doc) return;
    yyjson_val* root = yyjson_doc_get_root(doc.get());
    if (!yyjson_is_obj(root)) return;

    std::string_view type = json_str_view(root, "type");
    if (type.empty()) type = event_name;

    if (type == "error") {
        has_error_ = true;
        error_ = extract_ai_error_summary(trimmed, 0);
        return;
    }
    if (type == "message_stop") {
        saw_done_ = true;
        return;
    }
    if (type == "message_start") {
        if (yyjson_val* msg = yyjson_obj_get(root, "message"); yyjson_is_obj(msg)) {
            if (yyjson_val* usage = yyjson_obj_get(msg, "usage"); parse_anthropic_usage_obj(usage, usage_)) {
                emit_usage();
            }
        }
        return;
    }
    if (type == "message_delta") {
        if (yyjson_val* delta = yyjson_obj_get(root, "delta"); yyjson_is_obj(delta)) {
            if (const auto sr = json_str_view(delta, "stop_reason"); !sr.empty()) {
                finish_reason_.assign(sr.data(), sr.size());
            }
        }
        if (yyjson_val* usage = yyjson_obj_get(root, "usage"); parse_anthropic_usage_obj(usage, usage_)) {
            emit_usage();
        }
        return;
    }
    if (type == "content_block_start") {
        int32_t idx = 0;
        if (yyjson_val* iv = yyjson_obj_get(root, "index"); yyjson_is_int(iv)) {
            idx = static_cast<int32_t>(yyjson_get_sint(iv));
        }
        yyjson_val* cb = yyjson_obj_get(root, "content_block");
        if (!yyjson_is_obj(cb)) return;
        const auto cb_type = json_str_view(cb, "type");
        if (cb_type == "tool_use") {
            PendingTool& slot = pending_tools_[idx];
            if (const auto id = json_str_view(cb, "id"); !id.empty()) {
                slot.id.assign(id.data(), id.size());
            }
            if (const auto name = json_str_view(cb, "name"); !name.empty()) {
                slot.name.assign(name.data(), name.size());
            }
            if (yyjson_val* inp = yyjson_obj_get(cb, "input"); yyjson_is_obj(inp) && yyjson_obj_size(inp) > 0) {
                slot.arguments = serialize_json_val(inp);
            }
        } else if (cb_type == "text") {
            if (const auto t = json_str_view(cb, "text"); !t.empty()) emit_text(t);
        } else if (cb_type == "thinking") {
            if (const auto t = json_str_view(cb, "thinking"); !t.empty()) emit_reasoning(t);
        }
        return;
    }
    if (type == "content_block_delta") {
        int32_t idx = 0;
        if (yyjson_val* iv = yyjson_obj_get(root, "index"); yyjson_is_int(iv)) {
            idx = static_cast<int32_t>(yyjson_get_sint(iv));
        }
        yyjson_val* delta = yyjson_obj_get(root, "delta");
        if (!yyjson_is_obj(delta)) return;
        const auto dtype = json_str_view(delta, "type");
        if (dtype == "text_delta") {
            emit_text(json_str_view(delta, "text"));
        } else if (dtype == "thinking_delta") {
            emit_reasoning(json_str_view(delta, "thinking"));
        } else if (dtype == "input_json_delta") {
            const auto part = json_str_view(delta, "partial_json");
            PendingTool& slot = pending_tools_[idx];
            if (!slot.has_delta_args) {
                slot.arguments.clear();
                slot.has_delta_args = true;
            }
            slot.arguments.append(part.data(), part.size());
        }
        return;
    }
}

bool AiSseStreamParser::try_parse_plain_json_fallback(AiCompletionResponse& out) {
    const std::string trimmed = trim_copy(raw_capture_);
    if (trimmed.empty() || trimmed.front() != '{') return false;

    using DocPtr = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;
    DocPtr doc(yyjson_read(trimmed.data(), trimmed.size(), 0), &yyjson_doc_free);
    if (!doc) return false;
    yyjson_val* root = yyjson_doc_get_root(doc.get());
    if (!yyjson_is_obj(root)) return false;

    if (yyjson_val* err = yyjson_obj_get(root, "error"); err && !yyjson_is_null(err)) {
        out.ok = false;
        out.error = extract_ai_error_summary(trimmed, out.http_status);
        return true;
    }

    if (protocol_ == AiProtocol::OpenAiCompat) {
        if (parse_openai_usage_obj(yyjson_obj_get(root, "usage"), usage_)) emit_usage();
        yyjson_val* choices = yyjson_obj_get(root, "choices");
        if (!yyjson_is_arr(choices) || yyjson_arr_size(choices) == 0) return false;
        yyjson_val* choice = yyjson_arr_get_first(choices);
        if (!yyjson_is_obj(choice)) return false;
        if (const auto fr = json_str_view(choice, "finish_reason"); !fr.empty()) {
            finish_reason_.assign(fr.data(), fr.size());
        }
        yyjson_val* msg = yyjson_obj_get(choice, "message");
        if (!yyjson_is_obj(msg)) return false;
        if (const auto r = json_str_view(msg, "reasoning_content"); !r.empty()) emit_reasoning(r);
        if (const auto c = json_str_view(msg, "content"); !c.empty()) emit_text(c);
        if (yyjson_val* tcs = yyjson_obj_get(msg, "tool_calls"); yyjson_is_arr(tcs)) {
            size_t i = 0, max = 0;
            yyjson_val* tc = nullptr;
            yyjson_arr_foreach(tcs, i, max, tc) {
                if (!yyjson_is_obj(tc)) continue;
                PendingTool& slot = pending_tools_[static_cast<int32_t>(i)];
                slot.id = std::string(json_str_view(tc, "id"));
                if (yyjson_val* fn = yyjson_obj_get(tc, "function"); yyjson_is_obj(fn)) {
                    slot.name = std::string(json_str_view(fn, "name"));
                    slot.arguments = std::string(json_str_view(fn, "arguments"));
                }
            }
        }
        return true;
    }

    if (protocol_ == AiProtocol::OpenAiResponses) {
        if (parse_responses_usage_obj(yyjson_obj_get(root, "usage"), usage_)) emit_usage();
        const auto status = json_str_view(root, "status");
        if (status == "failed") {
            out.ok = false;
            out.error = extract_ai_error_summary(trimmed, out.http_status);
            return true;
        }
        yyjson_val* output = yyjson_obj_get(root, "output");
        const auto top_text = json_str_view(root, "output_text");
        if (!yyjson_is_arr(output) && top_text.empty()) return false;
        if (status == "incomplete") {
            std::string_view reason;
            if (yyjson_val* inc = yyjson_obj_get(root, "incomplete_details"); yyjson_is_obj(inc)) {
                reason = json_str_view(inc, "reason");
            }
            finish_reason_ = reason.empty() ? "incomplete" : std::string(reason);
        } else if (!status.empty()) {
            finish_reason_.assign(status.data(), status.size());
        }
        if (yyjson_is_arr(output)) {
            size_t i = 0, max = 0;
            yyjson_val* item = nullptr;
            yyjson_arr_foreach(output, i, max, item) {
                if (!yyjson_is_obj(item)) continue;
                const auto it = json_str_view(item, "type");
                if (it == "message") {
                    if (yyjson_val* content = yyjson_obj_get(item, "content"); yyjson_is_arr(content)) {
                        size_t j = 0, jmax = 0;
                        yyjson_val* part = nullptr;
                        yyjson_arr_foreach(content, j, jmax, part) {
                            if (!yyjson_is_obj(part)) continue;
                            const auto pt = json_str_view(part, "type");
                            if (pt == "output_text" || pt == "text") {
                                if (const auto t = json_str_view(part, "text"); !t.empty()) emit_text(t);
                            } else if (pt == "refusal") {
                                if (const auto r = json_str_view(part, "refusal"); !r.empty()) emit_text(r);
                            }
                        }
                    }
                } else if (it == "reasoning") {
                    auto emit_arr = [&](const char* arr_key) {
                        yyjson_val* arr = yyjson_obj_get(item, arr_key);
                        if (!yyjson_is_arr(arr)) return;
                        size_t j = 0, jmax = 0;
                        yyjson_val* part = nullptr;
                        yyjson_arr_foreach(arr, j, jmax, part) {
                            if (!yyjson_is_obj(part)) continue;
                            const auto t = json_str_view(part, "text");
                            if (t.empty()) continue;
                            if (!reasoning_.empty() && reasoning_.back() != '\n') emit_reasoning("\n");
                            emit_reasoning(t);
                        }
                    };
                    emit_arr("summary");
                    emit_arr("content");
                } else if (it == "function_call") {
                    PendingTool& slot = pending_tools_[static_cast<int32_t>(i)];
                    const auto cid = json_str_view(item, "call_id");
                    const auto iid = json_str_view(item, "id");
                    slot.id = std::string(!cid.empty() ? cid : iid);
                    slot.name = std::string(json_str_view(item, "name"));
                    slot.arguments = std::string(json_str_view(item, "arguments"));
                }
            }
        }
        if (text_.empty() && !top_text.empty()) {
            emit_text(top_text);
        }
        if (!pending_tools_.empty()) {
            finish_reason_ = "tool_calls";
        }
        return true;
    }

    if (parse_anthropic_usage_obj(yyjson_obj_get(root, "usage"), usage_)) emit_usage();
    yyjson_val* content = yyjson_obj_get(root, "content");
    if (!yyjson_is_arr(content)) return false;
    if (const auto sr = json_str_view(root, "stop_reason"); !sr.empty()) {
        finish_reason_.assign(sr.data(), sr.size());
    }
    size_t i = 0, max = 0;
    yyjson_val* blk = nullptr;
    yyjson_arr_foreach(content, i, max, blk) {
        if (!yyjson_is_obj(blk)) continue;
        const auto bt = json_str_view(blk, "type");
        if (bt == "text") {
            emit_text(json_str_view(blk, "text"));
        } else if (bt == "thinking") {
            emit_reasoning(json_str_view(blk, "thinking"));
        } else if (bt == "tool_use") {
            PendingTool& slot = pending_tools_[static_cast<int32_t>(i)];
            slot.id = std::string(json_str_view(blk, "id"));
            slot.name = std::string(json_str_view(blk, "name"));
            slot.arguments = serialize_json_val(yyjson_obj_get(blk, "input"));
        }
    }
    return true;
}

bool AiSseStreamParser::finish(AiCompletionResponse& out) {
    if (!line_buf_.empty()) {
        std::string_view tail(line_buf_);
        if (!tail.empty() && tail.back() == '\r') tail.remove_suffix(1);
        process_line(tail);
        line_buf_.clear();
    }
    flush_event();

    if (!saw_sse_data_) {
        if (try_parse_plain_json_fallback(out)) {
            if (!out.error.empty()) return false;
        } else if (!trim_copy(raw_capture_).empty()) {
            out.ok = false;
            out.error = "无法解析 AI 服务端响应：" + extract_ai_error_summary(raw_capture_, out.http_status);
            return false;
        } else {
            out.ok = false;
            out.finish_reason = "stream_truncated";
            out.error = "AI 服务端返回了空响应（连接可能被代理提前关闭）。";
            return false;
        }
    }

    flush_utf8_carry();

    if (has_error_) {
        out.ok = false;
        out.error = error_;
        return false;
    }

    out.text = text_;
    out.reasoning = reasoning_;
    out.finish_reason = finish_reason_;
    out.usage.prompt_tokens = usage_.prompt_tokens;
    out.usage.completion_tokens = usage_.completion_tokens;
    out.usage.cached_tokens = usage_.cached_tokens;
    out.usage.total_tokens = usage_.total_tokens;
    out.tool_calls.clear();
    int32_t synth_id = 1;
    for (auto& [idx, pt] : pending_tools_) {
        if (pt.name.empty()) continue;
        AiToolCall tc;
        tc.id = pt.id.empty() ? ("call_" + std::to_string(synth_id++)) : pt.id;
        tc.name = pt.name;
        tc.arguments_json = trim_copy(pt.arguments).empty() ? "{}" : pt.arguments;
        out.tool_calls.push_back(std::move(tc));
    }

    // 流式响应收到数据块后却既未收到 [DONE]/message_stop/response.completed 也未收到任何 finish_reason，
    // 说明上游代理或网络在传输中途静默断流；必须显式标为失败而非误判为“正常完成”。
    if (saw_sse_data_ && !saw_done_ && finish_reason_.empty()) {
        out.finish_reason = "stream_truncated";
        out.ok = false;
        out.error = "AI 流式连接在中途意外断开（未收到结束标记）。";
        return false;
    }

    out.ok = true;
    return true;
}

AiCompletionResponse stream_ai_completion(const AiCompletionRequest& req,
                                          const AiStreamCallbacks& callbacks,
                                          std::atomic<bool>* cancel) {
    AiCompletionResponse resp;
    if (cancel && cancel->load()) {
        resp.cancelled = true;
        resp.error = "已取消 AI 请求。";
        return resp;
    }

    const AiProtocol proto = parse_ai_protocol(req.settings.protocol);
    const AiParsedEndpoint ep = resolve_ai_endpoint(
        req.settings.base_url, proto, effective_allow_insecure_http(req.settings));
    if (!ep.valid) {
        resp.error = ep.error;
        return resp;
    }

    std::string body_err;
    const std::string body = build_ai_request_body_json(req, &body_err);
    if (body.empty()) {
        resp.error = body_err.empty() ? "构造 AI 请求体失败。" : body_err;
        return resp;
    }

    // 拼装 HTTP 头前严审 API Key，杜绝含 \r/\n/\0 或控制字符的 CRLF 头注入。
    const std::string raw_cfg_key = trim_copy(req.settings.api_key);
    if (contains_header_control_chars(raw_cfg_key)) {
        resp.error = "API Key 包含非法换行或控制字符，已拒绝发送请求。";
        return resp;
    }
    if (const auto* active_prof = active_ai_profile(req.settings)) {
        if (contains_header_control_chars(trim_copy(active_prof->api_key))) {
            resp.error = "API Key 包含非法换行或控制字符，已拒绝发送请求。";
            return resp;
        }
    }
    const std::string api_key = resolve_effective_ai_api_key(req.settings);
    if (contains_header_control_chars(api_key)) {
        resp.error = "API Key 包含非法换行或控制字符，已拒绝发送请求。";
        return resp;
    }
    if (raw_cfg_key.empty() && api_key.empty()) {
        const char* env_names[3] = {
            "EASYCORE_AI_API_KEY",
            proto == AiProtocol::Anthropic ? "ANTHROPIC_API_KEY" : "OPENAI_API_KEY",
            proto == AiProtocol::Anthropic ? "OPENAI_API_KEY" : "ANTHROPIC_API_KEY",
        };
        for (const char* en : env_names) {
            const std::string ev = trim_copy(get_env_utf8_local(en));
            if (!ev.empty() && contains_header_control_chars(ev)) {
                resp.error = std::string("环境变量 ") + en + " 包含非法换行或控制字符，已拒绝发送请求。";
                return resp;
            }
        }
    }

#ifndef _WIN32
    (void)callbacks;
    resp.error = "当前 POSIX 构建未启用内置 HTTPS 客户端，请在 Windows 易镜中使用或通过自定义传输注入。";
    return resp;
#else
    using Http = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;
    const bool bypass_proxy = should_bypass_ai_proxy(ep.host, ep.port);
    std::wstring proxy_w;
    if (!bypass_proxy) {
        const char* env_keys[2] = {
            ep.is_https ? "HTTPS_PROXY" : "HTTP_PROXY",
            ep.is_https ? "https_proxy" : "http_proxy",
        };
        for (const char* ek : env_keys) {
            std::string penv = trim_copy(get_env_utf8_local(ek));
            if (!penv.empty() && penv.starts_with("http://") && penv.find('@') == std::string::npos) {
                penv.erase(0, 7);
                while (!penv.empty() && penv.back() == '/') penv.pop_back();
                if (!penv.empty()) {
                    proxy_w = utf8_to_wide(penv);
                    break;
                }
            }
        }
    }

    const DWORD access_type = bypass_proxy
                                  ? WINHTTP_ACCESS_TYPE_NO_PROXY
                                  : (proxy_w.empty() ? WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
                                                     : WINHTTP_ACCESS_TYPE_NAMED_PROXY);
    Http session(
        WinHttpOpen(L"EasyLens-AI/1.0", access_type,
                    proxy_w.empty() ? WINHTTP_NO_PROXY_NAME : proxy_w.c_str(), WINHTTP_NO_PROXY_BYPASS, 0),
        &WinHttpCloseHandle);
    if (!session) {
        resp.error = "无法初始化 WinHTTP (Win32 " + std::to_string(GetLastError()) + ")。";
        return resp;
    }
    WinHttpSetTimeouts(session.get(), 15000, 15000, 30000, 300000);

    std::string connect_host = ep.host;
    if (connect_host.size() >= 2 && connect_host.front() == '[' && connect_host.back() == ']') {
        connect_host = connect_host.substr(1, connect_host.size() - 2);
    }
    const std::wstring host_w = utf8_to_wide(connect_host);
    const std::wstring path_w = utf8_to_wide(ep.path);

    Http conn(WinHttpConnect(session.get(), host_w.c_str(), ep.port, 0), &WinHttpCloseHandle);
    if (!conn) {
        resp.error = "无法连接到 AI 服务主机 " + ep.host + " (Win32 " + std::to_string(GetLastError()) + ")。";
        return resp;
    }

    const DWORD flags = ep.is_https ? WINHTTP_FLAG_SECURE : 0u;
    HINTERNET raw_request = WinHttpOpenRequest(conn.get(), L"POST", path_w.c_str(), nullptr, WINHTTP_NO_REFERER,
                                               WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!raw_request) {
        resp.error = "无法创建 HTTP 请求 (Win32 " + std::to_string(GetLastError()) + ")。";
        return resp;
    }

    WinHttpRequestGuard req_guard(raw_request, cancel);

    // 禁止自动重定向，避免携带鉴权头跳转到第三方主机或降级协议。
    DWORD redirect_policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    if (!WinHttpSetOption(raw_request, WINHTTP_OPTION_REDIRECT_POLICY, &redirect_policy, sizeof(redirect_policy))) {
        resp.error = "无法配置 WinHTTP 重定向策略 (Win32 " + std::to_string(GetLastError()) + ")。";
        return resp;
    }

    std::wstring headers = L"Content-Type: application/json\r\nAccept: text/event-stream\r\n";
    if (proto == AiProtocol::Anthropic) {
        headers += L"anthropic-version: 2023-06-01\r\n";
        if (!api_key.empty()) {
            headers += L"x-api-key: " + utf8_to_wide(api_key) + L"\r\n";
        }
    } else if (!api_key.empty()) {
        headers += L"Authorization: Bearer " + utf8_to_wide(api_key) + L"\r\n";
    }

    auto mark_cancelled = [&]() -> AiCompletionResponse {
        resp.cancelled = true;
        resp.error = "已取消 AI 请求。";
        return resp;
    };

    const auto t_start = std::chrono::steady_clock::now();
    auto ms_since_start = [&]() -> double {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t_start).count();
    };

    if (!req_guard.arm_for_io()) return mark_cancelled();
    const bool sent_and_received =
        WinHttpSendRequest(raw_request, headers.c_str(), static_cast<DWORD>(headers.size()),
                           const_cast<char*>(body.data()), static_cast<DWORD>(body.size()),
                           static_cast<DWORD>(body.size()), 0) &&
        WinHttpReceiveResponse(raw_request, nullptr);
    const DWORD send_err = sent_and_received ? 0u : GetLastError();
    req_guard.disarm_after_io();
    if (!sent_and_received) {
        if (req_guard.was_aborted() || (cancel && cancel->load())) return mark_cancelled();
        resp.error = "请求 AI 服务失败，请检查网络、代理或接口地址 (Win32 " +
                     std::to_string(send_err) + ")。";
        return resp;
    }

    DWORD status_code = 0;
    DWORD status_len = sizeof(status_code);
    if (!req_guard.arm_for_io()) return mark_cancelled();
    const bool got_headers =
        WinHttpQueryHeaders(raw_request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &status_len, WINHTTP_NO_HEADER_INDEX) != FALSE;
    const DWORD hdr_err = got_headers ? 0u : GetLastError();
    req_guard.disarm_after_io();
    if (!got_headers) {
        if (req_guard.was_aborted() || (cancel && cancel->load())) return mark_cancelled();
        resp.error = "未能读取 AI 服务 HTTP 状态码 (Win32 " + std::to_string(hdr_err) + ")。";
        return resp;
    }
    resp.http_status = static_cast<int32_t>(status_code);

    if (status_code < 200 || status_code >= 300) {
        wchar_t ra_buf[64]{};
        DWORD ra_len = sizeof(ra_buf);
        if (WinHttpQueryHeaders(raw_request, WINHTTP_QUERY_RETRY_AFTER,
                                WINHTTP_HEADER_NAME_BY_INDEX, ra_buf, &ra_len,
                                WINHTTP_NO_HEADER_INDEX) != FALSE && ra_len > 0) {
            std::string ra_ascii;
            const size_t wchars = ra_len / sizeof(wchar_t);
            for (size_t wi = 0; wi < wchars && ra_buf[wi] != L'\0'; ++wi) {
                if (ra_buf[wi] < 0x80) ra_ascii.push_back(static_cast<char>(ra_buf[wi]));
            }
            const std::string ra_trim = trim_copy(ra_ascii);
            bool all_digits = !ra_trim.empty();
            for (char c : ra_trim) {
                if (c < '0' || c > '9') { all_digits = false; break; }
            }
            if (all_digits) {
                try {
                    const long long secs = std::stoll(ra_trim);
                    if (secs > 0) {
                        resp.retry_after_ms = static_cast<int32_t>(std::min<long long>(secs * 1000LL, 60000LL));
                    }
                } catch (...) {}
            }
        }
        std::string err_body;
        std::vector<char> buf(16 * 1024);
        while (err_body.size() < 64u * 1024u) {
            if (!req_guard.arm_for_io()) return mark_cancelled();
            DWORD n = 0;
            const bool read_ok = WinHttpReadData(raw_request, buf.data(), static_cast<DWORD>(buf.size()), &n) != FALSE;
            req_guard.disarm_after_io();
            if (!read_ok) {
                if (req_guard.was_aborted() || (cancel && cancel->load())) return mark_cancelled();
                break;
            }
            if (n == 0) break;
            err_body.append(buf.data(), n);
        }
        resp.error = extract_ai_error_summary(err_body, resp.http_status);
        return resp;
    }

    bool saw_first_delta = false;
    double ttft_ms = 0.0;
    int64_t est_stream_out_tokens = 0;
    double last_live_usage_ms = 0.0;
    AiTokenUsage live_usage{};

    auto fill_speed = [&](AiTokenUsage& u, double now_ms, int64_t fallback_out_tokens) {
        u.ttft_ms = ttft_ms;
        u.elapsed_ms = now_ms;
        const int64_t eff_out = u.completion_tokens > 0 ? u.completion_tokens : fallback_out_tokens;
        const double gen_ms = (saw_first_delta && (now_ms - ttft_ms) >= 50.0) ? (now_ms - ttft_ms) : now_ms;
        if (eff_out > 0 && gen_ms > 1.0) {
            u.tokens_per_sec = static_cast<double>(eff_out) / (gen_ms / 1000.0);
        } else {
            u.tokens_per_sec = 0.0;
        }
    };

    AiStreamCallbacks wrapped_cbs;
    wrapped_cbs.on_text_delta = [&](std::string_view delta) {
        const double now_ms = ms_since_start();
        if (!saw_first_delta && !delta.empty()) {
            saw_first_delta = true;
            ttft_ms = now_ms;
        }
        est_stream_out_tokens += estimate_text_tokens(delta);
        if (callbacks.on_text_delta) callbacks.on_text_delta(delta);
        if (callbacks.on_usage && (now_ms - last_live_usage_ms) >= 250.0) {
            last_live_usage_ms = now_ms;
            AiTokenUsage snap = live_usage;
            if (snap.completion_tokens <= 0) snap.completion_tokens = est_stream_out_tokens;
            fill_speed(snap, now_ms, est_stream_out_tokens);
            callbacks.on_usage(snap);
        }
    };
    wrapped_cbs.on_reasoning_delta = [&](std::string_view delta) {
        const double now_ms = ms_since_start();
        if (!saw_first_delta && !delta.empty()) {
            saw_first_delta = true;
            ttft_ms = now_ms;
        }
        est_stream_out_tokens += estimate_text_tokens(delta);
        if (callbacks.on_reasoning_delta) callbacks.on_reasoning_delta(delta);
        if (callbacks.on_usage && (now_ms - last_live_usage_ms) >= 250.0) {
            last_live_usage_ms = now_ms;
            AiTokenUsage snap = live_usage;
            if (snap.completion_tokens <= 0) snap.completion_tokens = est_stream_out_tokens;
            fill_speed(snap, now_ms, est_stream_out_tokens);
            callbacks.on_usage(snap);
        }
    };
    wrapped_cbs.on_usage = [&](const AiTokenUsage& u) {
        live_usage = u;
        const double now_ms = ms_since_start();
        last_live_usage_ms = now_ms;
        AiTokenUsage snap = u;
        fill_speed(snap, now_ms, est_stream_out_tokens);
        if (callbacks.on_usage) callbacks.on_usage(snap);
    };

    AiSseStreamParser parser(proto, wrapped_cbs);
    std::vector<char> buf(16 * 1024);
    for (;;) {
        if (!req_guard.arm_for_io()) return mark_cancelled();
        DWORD n = 0;
        const bool read_ok = WinHttpReadData(raw_request, buf.data(), static_cast<DWORD>(buf.size()), &n) != FALSE;
        const DWORD read_err = read_ok ? 0u : GetLastError();
        req_guard.disarm_after_io();
        if (!read_ok) {
            if (req_guard.was_aborted() || (cancel && cancel->load())) return mark_cancelled();
            resp.error = "读取 AI 流式响应中断 (Win32 " + std::to_string(read_err) + ")。";
            return resp;
        }
        if (n == 0) break;
        parser.feed(std::string_view(buf.data(), n));
    }

    parser.finish(resp);
    const double final_ms = ms_since_start();
    int64_t fallback_out = estimate_text_tokens(resp.text) + estimate_text_tokens(resp.reasoning);
    for (const auto& tc : resp.tool_calls) {
        fallback_out += estimate_text_tokens(tc.name) + estimate_text_tokens(tc.arguments_json);
    }
    fill_speed(resp.usage, final_ms, fallback_out);
    if (callbacks.on_usage) callbacks.on_usage(resp.usage);
    return resp;
#endif
}

bool fetch_ai_models(const IdeAiSettings& settings,
                     std::vector<std::string>& out_models,
                     std::string& out_error,
                     std::atomic<bool>* cancel) {
    out_models.clear();
    out_error.clear();
    if (cancel && cancel->load()) {
        out_error = "已取消拉取模型列表。";
        return false;
    }

    const AiProtocol proto = parse_ai_protocol(settings.protocol);
    const AiParsedEndpoint ep = resolve_ai_models_endpoint(
        settings.base_url, proto, effective_allow_insecure_http(settings));
    if (!ep.valid) {
        out_error = ep.error;
        return false;
    }

    const std::string raw_cfg_key = trim_copy(settings.api_key);
    if (contains_header_control_chars(raw_cfg_key)) {
        out_error = "API Key 包含非法换行或控制字符，已拒绝发送请求。";
        return false;
    }
    if (const auto* active_prof = active_ai_profile(settings)) {
        if (contains_header_control_chars(trim_copy(active_prof->api_key))) {
            out_error = "API Key 包含非法换行或控制字符，已拒绝发送请求。";
            return false;
        }
    }
    const std::string api_key = resolve_effective_ai_api_key(settings);
    if (contains_header_control_chars(api_key)) {
        out_error = "API Key 包含非法换行或控制字符，已拒绝发送请求。";
        return false;
    }

#ifndef _WIN32
    out_error = "当前 POSIX 构建未启用内置 HTTPS 客户端，请在 Windows 易镜中使用。";
    return false;
#else
    using Http = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;
    const bool bypass_proxy = should_bypass_ai_proxy(ep.host, ep.port);
    std::wstring proxy_w;
    if (!bypass_proxy) {
        const char* env_keys[2] = {
            ep.is_https ? "HTTPS_PROXY" : "HTTP_PROXY",
            ep.is_https ? "https_proxy" : "http_proxy",
        };
        for (const char* ek : env_keys) {
            std::string penv = trim_copy(get_env_utf8_local(ek));
            if (!penv.empty() && penv.starts_with("http://") && penv.find('@') == std::string::npos) {
                penv.erase(0, 7);
                while (!penv.empty() && penv.back() == '/') penv.pop_back();
                if (!penv.empty()) {
                    proxy_w = utf8_to_wide(penv);
                    break;
                }
            }
        }
    }

    const DWORD access_type = bypass_proxy
                                  ? WINHTTP_ACCESS_TYPE_NO_PROXY
                                  : (proxy_w.empty() ? WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
                                                     : WINHTTP_ACCESS_TYPE_NAMED_PROXY);
    Http session(
        WinHttpOpen(L"EasyLens-AI/1.0", access_type,
                    proxy_w.empty() ? WINHTTP_NO_PROXY_NAME : proxy_w.c_str(), WINHTTP_NO_PROXY_BYPASS, 0),
        &WinHttpCloseHandle);
    if (!session) {
        out_error = "无法初始化 WinHTTP (Win32 " + std::to_string(GetLastError()) + ")。";
        return false;
    }
    WinHttpSetTimeouts(session.get(), 15000, 15000, 20000, 30000);

    std::string connect_host = ep.host;
    if (connect_host.size() >= 2 && connect_host.front() == '[' && connect_host.back() == ']') {
        connect_host = connect_host.substr(1, connect_host.size() - 2);
    }
    const std::wstring host_w = utf8_to_wide(connect_host);
    const std::wstring path_w = utf8_to_wide(ep.path);

    Http conn(WinHttpConnect(session.get(), host_w.c_str(), ep.port, 0), &WinHttpCloseHandle);
    if (!conn) {
        out_error = "无法连接到 AI 服务主机 " + ep.host + " (Win32 " + std::to_string(GetLastError()) + ")。";
        return false;
    }

    const DWORD flags = ep.is_https ? WINHTTP_FLAG_SECURE : 0u;
    HINTERNET raw_request = WinHttpOpenRequest(conn.get(), L"GET", path_w.c_str(), nullptr, WINHTTP_NO_REFERER,
                                               WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!raw_request) {
        out_error = "无法创建 HTTP 请求 (Win32 " + std::to_string(GetLastError()) + ")。";
        return false;
    }

    WinHttpRequestGuard req_guard(raw_request, cancel);

    DWORD redirect_policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    if (!WinHttpSetOption(raw_request, WINHTTP_OPTION_REDIRECT_POLICY, &redirect_policy, sizeof(redirect_policy))) {
        out_error = "无法配置 WinHTTP 重定向策略 (Win32 " + std::to_string(GetLastError()) + ")。";
        return false;
    }

    std::wstring headers = L"Accept: application/json\r\n";
    if (proto == AiProtocol::Anthropic) {
        headers += L"anthropic-version: 2023-06-01\r\n";
        if (!api_key.empty()) {
            headers += L"x-api-key: " + utf8_to_wide(api_key) + L"\r\n";
        }
    } else if (!api_key.empty()) {
        headers += L"Authorization: Bearer " + utf8_to_wide(api_key) + L"\r\n";
    }

    if (!req_guard.arm_for_io()) {
        out_error = "已取消拉取模型列表。";
        return false;
    }
    const bool sent_and_received =
        WinHttpSendRequest(raw_request, headers.c_str(), static_cast<DWORD>(headers.size()),
                           WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(raw_request, nullptr);
    const DWORD send_err = sent_and_received ? 0u : GetLastError();
    req_guard.disarm_after_io();
    if (!sent_and_received) {
        if (req_guard.was_aborted() || (cancel && cancel->load())) {
            out_error = "已取消拉取模型列表。";
            return false;
        }
        out_error = "拉取模型列表失败，请检查网络或 Base URL (Win32 " + std::to_string(send_err) + ")。";
        return false;
    }

    DWORD status_code = 0;
    DWORD status_len = sizeof(status_code);
    if (!req_guard.arm_for_io()) {
        out_error = "已取消拉取模型列表。";
        return false;
    }
    const bool got_headers =
        WinHttpQueryHeaders(raw_request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &status_len, WINHTTP_NO_HEADER_INDEX) != FALSE;
    const DWORD hdr_err = got_headers ? 0u : GetLastError();
    req_guard.disarm_after_io();
    if (!got_headers) {
        if (req_guard.was_aborted() || (cancel && cancel->load())) {
            out_error = "已取消拉取模型列表。";
            return false;
        }
        out_error = "未能读取模型列表 HTTP 状态码 (Win32 " + std::to_string(hdr_err) + ")。";
        return false;
    }

    std::string body;
    std::vector<char> buf(16 * 1024);
    while (body.size() < 4u * 1024u * 1024u) {
        if (!req_guard.arm_for_io()) {
            out_error = "已取消拉取模型列表。";
            return false;
        }
        DWORD n = 0;
        const bool read_ok = WinHttpReadData(raw_request, buf.data(), static_cast<DWORD>(buf.size()), &n) != FALSE;
        const DWORD read_err = read_ok ? 0u : GetLastError();
        req_guard.disarm_after_io();
        if (!read_ok) {
            if (req_guard.was_aborted() || (cancel && cancel->load())) {
                out_error = "已取消拉取模型列表。";
                return false;
            }
            out_error = "读取模型列表响应中断 (Win32 " + std::to_string(read_err) + ")。";
            return false;
        }
        if (n == 0) break;
        body.append(buf.data(), n);
    }

    if (status_code < 200 || status_code >= 300) {
        out_error = extract_ai_error_summary(body, static_cast<int32_t>(status_code));
        return false;
    }

    return parse_ai_models_response_json(body, out_models, out_error);
#endif
}

bool test_ai_connection(const IdeAiSettings& settings,
                        std::string& out_message,
                        std::atomic<bool>* cancel) {
    const AiProtocol proto = parse_ai_protocol(settings.protocol);
    const AiParsedEndpoint ep = resolve_ai_endpoint(
        settings.base_url, proto, effective_allow_insecure_http(settings));
    if (!ep.valid) {
        out_message = ep.error;
        return false;
    }
    if (trim_copy(settings.model).empty()) {
        out_message = "请先填写模型名称（model）。";
        return false;
    }

    AiCompletionRequest req;
    req.settings = settings;
    req.max_tokens = (proto == AiProtocol::OpenAiResponses) ? 64 : 16;
    req.stream = true;
    req.messages.push_back({AiMessageRole::User, "Reply with OK.", {}, {}, {}, {}});

    const AiCompletionResponse resp = stream_ai_completion(req, {}, cancel);
    if (!resp.ok) {
        out_message = resp.error.empty() ? "连接测试失败。" : resp.error;
        return false;
    }
    out_message = "连接成功 (" + ep.display_url + " / " + trim_copy(settings.model) + ")";
    return true;
}

} // namespace easycore_ide::core
