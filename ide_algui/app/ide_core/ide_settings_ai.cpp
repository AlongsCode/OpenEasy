#include "ide_core/ide_settings_internal.hpp"

#include "ide_core/ide_project_store.hpp"

#include <yyjson.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace easycore_ide::core {

namespace fs = std::filesystem;

namespace {

bool contains_header_control_chars(std::string_view sv) noexcept {
    for (unsigned char c : sv) {
        if (c < 0x20u || c == 0x7Fu) return true;
    }
    return false;
}

std::string normalize_ai_protocol_str(std::string_view raw) {
    std::string p = settings_detail::lower_ascii_copy(settings_detail::trim_copy(raw));
    if (p == "responses") return "openai_responses";
    if (p == "anthropic" || p == "openai_responses") return p;
    return "openai_compat";
}

IdeAiMcpServerConfig sanitize_ai_mcp_server(IdeAiMcpServerConfig srv) {
    srv.id = normalize_ai_mcp_server_id(srv.id);
    srv.command = settings_detail::trim_copy(srv.command);
    srv.cwd = settings_detail::trim_copy(srv.cwd);
    if (srv.timeout_ms <= 0) srv.timeout_ms = 30000;
    srv.timeout_ms = std::clamp(srv.timeout_ms, 5000, 180000);
    std::map<std::string, std::string> clean_env;
    for (const auto& [k, v] : srv.env) {
        const std::string tk = settings_detail::trim_copy(k);
        if (tk.empty() || tk.find('=') != std::string::npos || contains_header_control_chars(tk)) continue;
        clean_env[tk] = v;
    }
    srv.env = std::move(clean_env);
    return srv;
}

bool read_mcp_servers_from_obj(yyjson_val* map_obj,
                               std::vector<IdeAiMcpServerConfig>& out_servers,
                               std::string* out_error) {
    if (!yyjson_is_obj(map_obj)) {
        if (out_error) *out_error = "mcpServers 必须是 JSON 对象（以服务名称为键）。";
        return false;
    }
    std::vector<IdeAiMcpServerConfig> parsed;
    std::unordered_map<std::string, size_t> seen_idx;
    size_t idx = 0, max = 0;
    yyjson_val* k = nullptr;
    yyjson_val* v = nullptr;
    yyjson_obj_foreach(map_obj, idx, max, k, v) {
        if (!yyjson_is_str(k)) continue;
        const std::string raw_id(yyjson_get_str(k), yyjson_get_len(k));
        if (!yyjson_is_obj(v)) {
            if (out_error) *out_error = "MCP 服务「" + raw_id + "」的配置项必须是对象。";
            return false;
        }
        IdeAiMcpServerConfig srv;
        srv.id = normalize_ai_mcp_server_id(raw_id);
        if (srv.id.empty()) {
            if (out_error) *out_error = "MCP 服务名「" + raw_id + "」无效（请使用字母、数字、下划线或短横线）。";
            return false;
        }
        settings_detail::read_str(v, "command", srv.command);
        srv.command = settings_detail::trim_copy(srv.command);
        if (srv.command.empty()) {
            if (out_error) *out_error = "MCP 服务「" + srv.id + "」缺少必填字段 command。";
            return false;
        }
        if (yyjson_val* args_v = yyjson_obj_get(v, "args"); args_v) {
            if (!yyjson_is_arr(args_v)) {
                if (out_error) *out_error = "MCP 服务「" + srv.id + "」的 args 必须是字符串数组。";
                return false;
            }
            size_t ai = 0, am = 0;
            yyjson_val* aitem = nullptr;
            yyjson_arr_foreach(args_v, ai, am, aitem) {
                if (yyjson_is_str(aitem)) {
                    srv.args.emplace_back(yyjson_get_str(aitem), yyjson_get_len(aitem));
                }
            }
        }
        if (yyjson_val* env_v = yyjson_obj_get(v, "env"); env_v) {
            if (!yyjson_is_obj(env_v)) {
                if (out_error) *out_error = "MCP 服务「" + srv.id + "」的 env 必须是字符串键值对象。";
                return false;
            }
            size_t ei = 0, em = 0;
            yyjson_val* ek = nullptr;
            yyjson_val* ev = nullptr;
            yyjson_obj_foreach(env_v, ei, em, ek, ev) {
                if (!yyjson_is_str(ek)) continue;
                const std::string key(yyjson_get_str(ek), yyjson_get_len(ek));
                if (yyjson_is_str(ev)) {
                    srv.env[key] = std::string(yyjson_get_str(ev), yyjson_get_len(ev));
                } else if (yyjson_is_int(ev)) {
                    srv.env[key] = std::to_string(yyjson_get_sint(ev));
                } else if (yyjson_is_bool(ev)) {
                    srv.env[key] = yyjson_get_bool(ev) ? "true" : "false";
                }
            }
        }
        settings_detail::read_str(v, "cwd", srv.cwd);
        bool enabled_val = true;
        if (yyjson_val* en_v = yyjson_obj_get(v, "enabled"); en_v && yyjson_is_bool(en_v)) {
            enabled_val = yyjson_get_bool(en_v);
        } else if (yyjson_val* dis_v = yyjson_obj_get(v, "disabled"); dis_v && yyjson_is_bool(dis_v)) {
            enabled_val = !yyjson_get_bool(dis_v);
        }
        srv.enabled = enabled_val;
        int t_ms = srv.timeout_ms;
        settings_detail::read_int(v, "timeoutMs", t_ms);
        srv.timeout_ms = t_ms;

        srv = sanitize_ai_mcp_server(std::move(srv));
        if (auto it = seen_idx.find(srv.id); it != seen_idx.end()) {
            parsed[it->second] = std::move(srv);
        } else {
            seen_idx.emplace(srv.id, parsed.size());
            parsed.push_back(std::move(srv));
        }
    }
    out_servers = std::move(parsed);
    return true;
}

void write_mcp_servers_to_mut_obj(yyjson_mut_doc* doc,
                                  yyjson_mut_val* parent,
                                  const char* key_name,
                                  const std::vector<IdeAiMcpServerConfig>& servers) {
    yyjson_mut_obj_remove_key(parent, key_name);
    yyjson_mut_val* map_obj = yyjson_mut_obj_add_obj(doc, parent, key_name);
    for (const auto& raw_srv : servers) {
        const IdeAiMcpServerConfig srv = sanitize_ai_mcp_server(raw_srv);
        if (srv.id.empty() || srv.command.empty()) continue;
        yyjson_mut_val* skey = yyjson_mut_strncpy(doc, srv.id.data(), srv.id.size());
        yyjson_mut_val* item = yyjson_mut_obj(doc);
        yyjson_mut_obj_add(map_obj, skey, item);
        settings_detail::put_or_replace_str(doc, item, "command", srv.command);
        yyjson_mut_val* args_arr = yyjson_mut_obj_add_arr(doc, item, "args");
        for (const auto& a : srv.args) {
            yyjson_mut_arr_add_strncpy(doc, args_arr, a.data(), a.size());
        }
        if (!srv.env.empty()) {
            yyjson_mut_val* env_obj = yyjson_mut_obj_add_obj(doc, item, "env");
            for (const auto& [ek, ev] : srv.env) {
                yyjson_mut_val* ekey = yyjson_mut_strncpy(doc, ek.data(), ek.size());
                yyjson_mut_val* eval = yyjson_mut_strncpy(doc, ev.data(), ev.size());
                yyjson_mut_obj_add(env_obj, ekey, eval);
            }
        }
        if (!srv.cwd.empty()) {
            settings_detail::put_or_replace_str(doc, item, "cwd", srv.cwd);
        }
        if (!srv.enabled) {
            settings_detail::put_or_replace_bool(doc, item, "enabled", false);
        }
        if (srv.timeout_ms != 30000) {
            settings_detail::put_or_replace_int(doc, item, "timeoutMs", srv.timeout_ms);
        }
    }
}

std::string normalize_ai_reasoning_effort_str(std::string_view raw) {
    const std::string p = settings_detail::lower_ascii_copy(settings_detail::trim_copy(raw));
    if (p == "off" || p == "none" || p == "disabled") return "off";
    if (p == "low" || p == "minimal") return "low";
    if (p == "medium" || p == "med") return "medium";
    if (p == "high") return "high";
    if (p == "xhigh" || p == "max") return "xhigh";
    return "auto";
}

IdeAiModelProfile sanitize_ai_profile(IdeAiModelProfile p) {
    p.id = settings_detail::trim_copy(p.id);
    p.name = settings_detail::trim_copy(p.name);
    p.protocol = normalize_ai_protocol_str(p.protocol);
    p.base_url = settings_detail::trim_copy(p.base_url);
    p.api_key = settings_detail::trim_copy(p.api_key);
    if (contains_header_control_chars(p.api_key)) p.api_key.clear();
    p.model = settings_detail::trim_copy(p.model);
    p.context_window = (p.context_window <= 0) ? 128000 : std::clamp(p.context_window, 4096, 2000000);
    p.max_tokens = (p.max_tokens <= 0) ? 8192 : std::clamp(p.max_tokens, 16, 65536);
    p.reasoning_effort = normalize_ai_reasoning_effort_str(p.reasoning_effort);
    return p;
}

IdeAiSettings sanitize_ai_settings(IdeAiSettings s) {
    s.protocol = normalize_ai_protocol_str(s.protocol);
    s.base_url = settings_detail::trim_copy(s.base_url);
    s.api_key = settings_detail::trim_copy(s.api_key);
    if (contains_header_control_chars(s.api_key)) s.api_key.clear();
    s.model = settings_detail::trim_copy(s.model);
    s.reasoning_effort = normalize_ai_reasoning_effort_str(s.reasoning_effort);
    s.max_turns = std::clamp(s.max_turns, 1, 1000);
    if (!std::isfinite(s.temperature)) {
        s.temperature = 0.2;
    } else {
        s.temperature = std::clamp(s.temperature, 0.0, 2.0);
    }
    s.active_profile_id = settings_detail::trim_copy(s.active_profile_id);

    std::unordered_map<std::string, bool> used_ids;
    int next_seq = 1;
    auto alloc_id = [&]() -> std::string {
        for (;;) {
            std::string cand = "profile_" + std::to_string(next_seq++);
            if (used_ids.find(cand) == used_ids.end()) return cand;
        }
    };
    for (auto& p : s.profiles) {
        p = sanitize_ai_profile(std::move(p));
        if (p.id.empty() || used_ids.find(p.id) != used_ids.end()) {
            p.id = alloc_id();
        }
        used_ids.emplace(p.id, true);
        if (p.name.empty()) {
            p.name = !p.model.empty() ? p.model : p.id;
        }
    }

    if (s.profiles.empty()) {
        IdeAiModelProfile def;
        def.id = "default";
        def.name = !s.model.empty() ? s.model : "默认配置";
        def.protocol = s.protocol;
        def.base_url = s.base_url;
        def.api_key = s.api_key;
        def.model = s.model;
        def.context_window = 128000;
        def.max_tokens = 8192;
        def.reasoning_effort = s.reasoning_effort;
        def.supports_vision = false;
        def.allow_insecure_http = s.allow_insecure_http;
        s.profiles.push_back(std::move(def));
        s.active_profile_id = "default";
    }

    std::vector<IdeAiMcpServerConfig> clean_mcp;
    std::unordered_map<std::string, size_t> seen_mcp;
    for (auto& srv : s.mcp_servers) {
        IdeAiMcpServerConfig c = sanitize_ai_mcp_server(std::move(srv));
        if (c.id.empty() || c.command.empty()) continue;
        if (auto it = seen_mcp.find(c.id); it != seen_mcp.end()) {
            clean_mcp[it->second] = std::move(c);
        } else {
            seen_mcp.emplace(c.id, clean_mcp.size());
            clean_mcp.push_back(std::move(c));
        }
    }
    s.mcp_servers = std::move(clean_mcp);

    sync_ai_settings_active_fields(s);
    return s;
}

} // namespace

std::string normalize_ai_mcp_server_id(std::string_view raw) {
    const std::string t = settings_detail::trim_copy(raw);
    std::string out;
    out.reserve(t.size());
    for (unsigned char c : t) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '_' || c == '-') {
            out.push_back(static_cast<char>(std::tolower(c)));
        } else if (c == ' ' || c == '.' || c == '/' || c == ':') {
            if (!out.empty() && out.back() != '_') out.push_back('_');
        }
    }
    while (!out.empty() && (out.back() == '_' || out.back() == '-')) out.pop_back();
    while (!out.empty() && (out.front() == '_' || out.front() == '-')) out.erase(out.begin());
    if (out.size() > 32) out.resize(32);
    return out;
}

bool parse_ai_mcp_servers_json(std::string_view json_utf8,
                               std::vector<IdeAiMcpServerConfig>& out_servers,
                               std::string* out_error) {
    out_servers.clear();
    std::string raw(json_utf8);
    if (raw.size() >= 3 &&
        static_cast<unsigned char>(raw[0]) == 0xEF &&
        static_cast<unsigned char>(raw[1]) == 0xBB &&
        static_cast<unsigned char>(raw[2]) == 0xBF) {
        raw.erase(0, 3);
    }
    const std::string trimmed = settings_detail::trim_copy(raw);
    if (trimmed.empty()) return true;

    constexpr yyjson_read_flag kFlags =
        YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;
    yyjson_read_err rerr{};
    settings_detail::DocPtr doc(
        yyjson_read_opts(raw.data(), raw.size(), kFlags, nullptr, &rerr), &yyjson_doc_free);
    if (!doc) {
        if (out_error) {
            *out_error = std::string("MCP 配置 JSON 语法错误：") +
                         (rerr.msg ? rerr.msg : "无法解析");
        }
        return false;
    }
    yyjson_val* root = yyjson_doc_get_root(doc.get());
    if (!yyjson_is_obj(root)) {
        if (out_error) *out_error = "MCP 配置根节点必须是 JSON 对象（例如 {\"mcpServers\": {...}}）。";
        return false;
    }
    yyjson_val* map_obj = yyjson_obj_get(root, "mcpServers");
    if (!map_obj) map_obj = yyjson_obj_get(root, "servers");
    if (!map_obj) map_obj = root;
    return read_mcp_servers_from_obj(map_obj, out_servers, out_error);
}

std::string format_ai_mcp_servers_json(const std::vector<IdeAiMcpServerConfig>& servers) {
    settings_detail::MutDocPtr mdoc(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    if (!mdoc) return "{\n  \"mcpServers\": {}\n}\n";
    yyjson_mut_val* root = yyjson_mut_obj(mdoc.get());
    yyjson_mut_doc_set_root(mdoc.get(), root);
    write_mcp_servers_to_mut_obj(mdoc.get(), root, "mcpServers", servers);
    size_t len = 0;
    char* raw = yyjson_mut_write_opts(mdoc.get(), YYJSON_WRITE_PRETTY_TWO_SPACES, nullptr, &len, nullptr);
    if (!raw) return "{\n  \"mcpServers\": {}\n}\n";
    std::string out(raw, len);
    std::free(raw);
    if (out.empty() || out.back() != '\n') out.push_back('\n');
    return out;
}

std::vector<IdeAiMcpServerConfig> load_effective_ai_mcp_servers(
    const IdeAiSettings& settings,
    std::string_view project_dir_utf8) {
    std::vector<IdeAiMcpServerConfig> merged;
    std::unordered_map<std::string, size_t> by_id;
    auto merge_list = [&](const std::vector<IdeAiMcpServerConfig>& list) {
        for (const auto& item : list) {
            IdeAiMcpServerConfig c = sanitize_ai_mcp_server(item);
            if (c.id.empty() || c.command.empty()) continue;
            if (auto it = by_id.find(c.id); it != by_id.end()) {
                merged[it->second] = std::move(c);
            } else {
                by_id.emplace(c.id, merged.size());
                merged.push_back(std::move(c));
            }
        }
    };
    merge_list(settings.mcp_servers);

    const std::string pdir = settings_detail::trim_copy(project_dir_utf8);
    if (!pdir.empty()) {
        const fs::path base = utf8_to_fs_path(pdir);
        const fs::path candidates[2] = {
            base / ".easylens" / "mcp.json",
            base / "mcp.json",
        };
        for (const auto& cand : candidates) {
            if (!settings_detail::is_regular_file_safe(cand)) continue;
            std::ifstream ifs(cand, std::ios::binary);
            if (!ifs) continue;
            std::ostringstream ss;
            ss << ifs.rdbuf();
            std::vector<IdeAiMcpServerConfig> local_list;
            if (parse_ai_mcp_servers_json(ss.str(), local_list, nullptr)) {
                merge_list(local_list);
            }
        }
    }
    return merged;
}

const IdeAiModelProfile* active_ai_profile(const IdeAiSettings& settings) noexcept {
    if (settings.profiles.empty()) return nullptr;
    if (!settings.active_profile_id.empty()) {
        for (const auto& p : settings.profiles) {
            if (p.id == settings.active_profile_id) return &p;
        }
    }
    return &settings.profiles.front();
}

void sync_ai_settings_active_fields(IdeAiSettings& settings) {
    const IdeAiModelProfile* active = active_ai_profile(settings);
    if (!active) return;
    settings.active_profile_id = active->id;
    settings.protocol = active->protocol;
    settings.base_url = active->base_url;
    settings.api_key = active->api_key;
    settings.model = active->model;
    settings.reasoning_effort = active->reasoning_effort;
    settings.allow_insecure_http = active->allow_insecure_http;
}

bool switch_active_ai_profile(IdeAiSettings& settings, std::string_view id_or_name) {
    const std::string want = settings_detail::trim_copy(id_or_name);
    if (want.empty() || settings.profiles.empty()) return false;
    const IdeAiModelProfile* found = nullptr;
    for (const auto& p : settings.profiles) {
        if (p.id == want) {
            found = &p;
            break;
        }
    }
    if (!found) {
        for (const auto& p : settings.profiles) {
            if (p.name == want) {
                found = &p;
                break;
            }
        }
    }
    if (!found) return false;
    settings.active_profile_id = found->id;
    sync_ai_settings_active_fields(settings);
    return true;
}

IdeAiSettings load_ide_ai_settings(const std::string& path_override_utf8) {
    IdeAiSettings out;
    const std::string path_str = path_override_utf8.empty() ? resolve_ide_settings_path() : path_override_utf8;
    const fs::path p = utf8_to_fs_path(path_str);
    auto doc = settings_detail::read_json_doc_allow_comments(p);
    if (!doc) return sanitize_ai_settings(out);
    yyjson_val* root = yyjson_doc_get_root(doc.get());
    if (!yyjson_is_obj(root)) return sanitize_ai_settings(out);

    if (yyjson_val* ai = yyjson_obj_get(root, "ai"); yyjson_is_obj(ai)) {
        settings_detail::read_str(ai, "protocol", out.protocol);
        settings_detail::read_str(ai, "baseUrl", out.base_url);
        settings_detail::read_str(ai, "apiKey", out.api_key);
        settings_detail::read_str(ai, "model", out.model);
        settings_detail::read_str(ai, "reasoningEffort", out.reasoning_effort);
        int max_turns = out.max_turns;
        settings_detail::read_int(ai, "maxTurns", max_turns);
        out.max_turns = max_turns;
        if (yyjson_val* tv = yyjson_obj_get(ai, "temperature"); yyjson_is_num(tv)) {
            out.temperature = yyjson_get_num(tv);
        }
        settings_detail::read_bool(ai, "autoCheck", out.auto_check);
        settings_detail::read_bool(ai, "allowInsecureHttp", out.allow_insecure_http);
        settings_detail::read_str(ai, "activeProfileId", out.active_profile_id);

        if (yyjson_val* arr = yyjson_obj_get(ai, "profiles"); yyjson_is_arr(arr)) {
            size_t idx = 0, max = 0;
            yyjson_val* item = nullptr;
            yyjson_arr_foreach(arr, idx, max, item) {
                if (!yyjson_is_obj(item)) continue;
                IdeAiModelProfile prof;
                settings_detail::read_str(item, "id", prof.id);
                settings_detail::read_str(item, "name", prof.name);
                settings_detail::read_str(item, "protocol", prof.protocol);
                settings_detail::read_str(item, "baseUrl", prof.base_url);
                settings_detail::read_str(item, "apiKey", prof.api_key);
                settings_detail::read_str(item, "model", prof.model);
                int ctx_win = prof.context_window;
                settings_detail::read_int(item, "contextWindow", ctx_win);
                prof.context_window = ctx_win;
                int max_tok = prof.max_tokens;
                settings_detail::read_int(item, "maxTokens", max_tok);
                prof.max_tokens = max_tok;
                settings_detail::read_str(item, "reasoningEffort", prof.reasoning_effort);
                settings_detail::read_bool(item, "supportsVision", prof.supports_vision);
                settings_detail::read_bool(item, "allowInsecureHttp", prof.allow_insecure_http);
                out.profiles.push_back(std::move(prof));
            }
        }
        if (yyjson_val* mcps = yyjson_obj_get(ai, "mcpServers"); yyjson_is_obj(mcps)) {
            std::vector<IdeAiMcpServerConfig> loaded_mcps;
            if (read_mcp_servers_from_obj(mcps, loaded_mcps, nullptr)) {
                out.mcp_servers = std::move(loaded_mcps);
            }
        }
    }
    return sanitize_ai_settings(out);
}

bool save_ide_ai_settings(const IdeAiSettings& raw_settings,
                          std::string* out_error,
                          const std::string& path_override_utf8) {
    if (contains_header_control_chars(settings_detail::trim_copy(raw_settings.api_key))) {
        if (out_error) *out_error = "API Key 包含非法换行或控制字符，禁止保存。";
        return false;
    }
    for (const auto& p : raw_settings.profiles) {
        if (contains_header_control_chars(settings_detail::trim_copy(p.api_key))) {
            if (out_error) *out_error = "模型预设「" + (p.name.empty() ? p.id : p.name) + "」的 API Key 包含非法换行或控制字符，禁止保存。";
            return false;
        }
    }
    const IdeAiSettings s = sanitize_ai_settings(raw_settings);
    const std::string path_str = path_override_utf8.empty() ? resolve_ide_settings_path() : path_override_utf8;
    const fs::path target = utf8_to_fs_path(path_str);
    if (target.empty()) {
        if (out_error) *out_error = "配置文件路径为空";
        return false;
    }

    auto mdoc = settings_detail::load_or_create_settings_mut_doc(target, out_error);
    if (!mdoc) return false;

    yyjson_mut_val* root = yyjson_mut_doc_get_root(mdoc.get());
    yyjson_mut_val* ai = yyjson_mut_obj_get(root, "ai");
    if (!yyjson_mut_is_obj(ai)) {
        yyjson_mut_obj_remove_key(root, "ai");
        ai = yyjson_mut_obj_add_obj(mdoc.get(), root, "ai");
    }
    settings_detail::put_or_replace_str(mdoc.get(), ai, "protocol", s.protocol);
    settings_detail::put_or_replace_str(mdoc.get(), ai, "baseUrl", s.base_url);
    settings_detail::put_or_replace_str(mdoc.get(), ai, "apiKey", s.api_key);
    settings_detail::put_or_replace_str(mdoc.get(), ai, "model", s.model);
    if (s.reasoning_effort != "auto") {
        settings_detail::put_or_replace_str(mdoc.get(), ai, "reasoningEffort", s.reasoning_effort);
    } else {
        yyjson_mut_obj_remove_key(ai, "reasoningEffort");
    }
    settings_detail::put_or_replace_int(mdoc.get(), ai, "maxTurns", s.max_turns);
    yyjson_mut_obj_remove_key(ai, "temperature");
    yyjson_mut_obj_add_real(mdoc.get(), ai, "temperature", s.temperature);
    settings_detail::put_or_replace_bool(mdoc.get(), ai, "autoCheck", s.auto_check);
    settings_detail::put_or_replace_bool(mdoc.get(), ai, "allowInsecureHttp", s.allow_insecure_http);
    settings_detail::put_or_replace_str(mdoc.get(), ai, "activeProfileId", s.active_profile_id);

    yyjson_mut_obj_remove_key(ai, "profiles");
    yyjson_mut_val* profs_arr = yyjson_mut_obj_add_arr(mdoc.get(), ai, "profiles");
    for (const auto& p : s.profiles) {
        yyjson_mut_val* item = yyjson_mut_arr_add_obj(mdoc.get(), profs_arr);
        settings_detail::put_or_replace_str(mdoc.get(), item, "id", p.id);
        settings_detail::put_or_replace_str(mdoc.get(), item, "name", p.name);
        settings_detail::put_or_replace_str(mdoc.get(), item, "protocol", p.protocol);
        settings_detail::put_or_replace_str(mdoc.get(), item, "baseUrl", p.base_url);
        settings_detail::put_or_replace_str(mdoc.get(), item, "apiKey", p.api_key);
        settings_detail::put_or_replace_str(mdoc.get(), item, "model", p.model);
        settings_detail::put_or_replace_int(mdoc.get(), item, "contextWindow", p.context_window);
        settings_detail::put_or_replace_int(mdoc.get(), item, "maxTokens", p.max_tokens);
        if (p.reasoning_effort != "auto") {
            settings_detail::put_or_replace_str(mdoc.get(), item, "reasoningEffort", p.reasoning_effort);
        }
        settings_detail::put_or_replace_bool(mdoc.get(), item, "supportsVision", p.supports_vision);
        if (p.allow_insecure_http) {
            settings_detail::put_or_replace_bool(mdoc.get(), item, "allowInsecureHttp", true);
        }
    }
    if (!s.mcp_servers.empty()) {
        write_mcp_servers_to_mut_obj(mdoc.get(), ai, "mcpServers", s.mcp_servers);
    } else {
        yyjson_mut_obj_remove_key(ai, "mcpServers");
    }

    return settings_detail::write_mut_doc_atomic(mdoc.get(), target, "序列化 settings.json 失败", out_error);
}

std::string resolve_effective_ai_api_key(const IdeAiSettings& settings) {
    const std::string flat_k = settings_detail::trim_copy(settings.api_key);
    if (contains_header_control_chars(flat_k)) return {};
    const IdeAiModelProfile* active = active_ai_profile(settings);
    const std::string prof_k = active ? settings_detail::trim_copy(active->api_key) : std::string{};
    if (contains_header_control_chars(prof_k)) return {};
    if (!flat_k.empty()) return flat_k;
    if (!prof_k.empty()) return prof_k;

    auto clean_env = [](const char* name) -> std::string {
        std::string k = settings_detail::trim_copy(settings_detail::get_env_utf8(name));
        if (k.empty() || contains_header_control_chars(k)) return {};
        return k;
    };
    if (std::string k = clean_env("EASYCORE_AI_API_KEY"); !k.empty()) return k;
    const std::string proto = !settings_detail::trim_copy(settings.protocol).empty()
        ? settings_detail::lower_ascii_copy(settings_detail::trim_copy(settings.protocol))
        : (active ? settings_detail::lower_ascii_copy(settings_detail::trim_copy(active->protocol)) : std::string{});
    const bool is_anthropic = proto == "anthropic";
    if (is_anthropic) {
        if (std::string k = clean_env("ANTHROPIC_API_KEY"); !k.empty()) return k;
        if (std::string k = clean_env("OPENAI_API_KEY"); !k.empty()) return k;
    } else {
        if (std::string k = clean_env("OPENAI_API_KEY"); !k.empty()) return k;
        if (std::string k = clean_env("ANTHROPIC_API_KEY"); !k.empty()) return k;
    }
    return {};
}

} // namespace easycore_ide::core
