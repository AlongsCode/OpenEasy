#include "ide_core/ide_ai_client_internal.hpp"

#include "platform/ec_os_platform.h"

#include <algorithm>
#include <cctype>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <unordered_set>

#ifdef _WIN32
#include <windows.h>
#endif

namespace easycore_ide::core {

namespace ai_client_detail {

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

std::string serialize_json_val(yyjson_val* v) {
    if (!v) return "{}";
    size_t len = 0;
    char* raw = yyjson_val_write_opts(v, 0, nullptr, &len, nullptr);
    if (!raw) return "{}";
    std::string out(raw, len);
    std::free(raw);
    return out;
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
std::wstring utf8_to_wide(std::string_view s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}
#endif

} // namespace ai_client_detail

namespace {

using namespace ai_client_detail;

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

bool has_forbidden_url_char(std::string_view sv) noexcept {
    for (unsigned char c : sv) {
        if (c <= 0x20u || c == 0x7Fu) return true;
    }
    return false;
}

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
    // 保底截断原文（安全避开 UTF-8 多字节中间切断）
    std::string snippet = trimmed;
    if (snippet.size() > 360u) {
        size_t cut = 360u;
        while (cut > 0 && (static_cast<unsigned char>(snippet[cut]) & 0xC0u) == 0x80u) --cut;
        snippet.resize(cut);
        snippet += "...";
    }
    return prefix + snippet;
}

} // namespace easycore_ide::core
