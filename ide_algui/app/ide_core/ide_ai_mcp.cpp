#include "ide_core/ide_ai_mcp_internal.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <unordered_set>

namespace easycore_ide::core {

namespace mcp_detail {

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

uint32_t fnv1a_32(std::string_view s) noexcept {
    uint32_t h = 2166136261u;
    for (unsigned char c : s) {
        h ^= c;
        h *= 16777619u;
    }
    return h;
}

std::string sanitize_tool_ident_part(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    for (unsigned char c : raw) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '_' || c == '-') {
            out.push_back(static_cast<char>(c));
        } else if (!out.empty() && out.back() != '_') {
            out.push_back('_');
        }
    }
    while (!out.empty() && out.back() == '_') out.pop_back();
    while (!out.empty() && out.front() == '_') out.erase(out.begin());
    return out;
}

std::string make_mcp_error_json(std::string_view err, std::string_view server, std::string_view tool) {
    MutDocPtr mdoc(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    if (!mdoc) return R"({"ok":false,"error":"MCP 工具调用失败"})";
    yyjson_mut_val* root = yyjson_mut_obj(mdoc.get());
    yyjson_mut_doc_set_root(mdoc.get(), root);
    yyjson_mut_obj_add_bool(mdoc.get(), root, "ok", false);
    if (!server.empty()) yyjson_mut_obj_add_strncpy(mdoc.get(), root, "server", server.data(), server.size());
    if (!tool.empty()) yyjson_mut_obj_add_strncpy(mdoc.get(), root, "tool", tool.data(), tool.size());
    yyjson_mut_obj_add_strncpy(mdoc.get(), root, "error", err.data(), err.size());
    size_t len = 0;
    char* raw = yyjson_mut_write_opts(mdoc.get(), 0, nullptr, &len, nullptr);
    if (!raw) return R"({"ok":false,"error":"MCP 工具调用失败"})";
    std::string out(raw, len);
    std::free(raw);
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

std::string make_server_fingerprint(const IdeAiMcpServerConfig& cfg, std::string_view effective_cwd) {
    std::string fp;
    fp.reserve(256);
    fp += cfg.id;
    fp.push_back('\x1f');
    fp += cfg.command;
    fp.push_back('\x1f');
    for (const auto& a : cfg.args) {
        fp += a;
        fp.push_back('\x1e');
    }
    fp.push_back('\x1f');
    for (const auto& [k, v] : cfg.env) {
        fp += k;
        fp.push_back('=');
        fp += v;
        fp.push_back('\x1e');
    }
    fp.push_back('\x1f');
    fp.append(effective_cwd);
    fp.push_back('\x1f');
    fp += std::to_string(cfg.timeout_ms);
    return fp;
}

} // namespace mcp_detail

using namespace mcp_detail;

std::string make_mcp_namespaced_tool_name(std::string_view server_id, std::string_view raw_tool_name) {
    std::string sid = normalize_ai_mcp_server_id(server_id);
    if (sid.empty()) sid = "srv";
    std::string tname = sanitize_tool_ident_part(raw_tool_name);
    if (tname.empty()) tname = "tool";

    std::string full = "mcp__" + sid + "__" + tname;
    if (full.size() <= 64u) return full;

    char hash_buf[16]{};
    const uint32_t h = fnv1a_32(std::string(server_id) + "\x1f" + std::string(raw_tool_name));
    std::snprintf(hash_buf, sizeof(hash_buf), "_%06x", h & 0xFFFFFFu);
    full.resize(64u - 7u);
    while (!full.empty() && full.back() == '_') full.pop_back();
    full += hash_buf;
    return full;
}

bool AiMcpManager::ServerRuntime::initialize_and_discover(std::atomic<bool>* cancel, std::string& out_error) {
    cached_tools.clear();
    raw_tool_names.clear();
    ns_to_raw_pairs.clear();

    if (!start(out_error)) return false;

    const int32_t init_timeout = std::clamp(config.timeout_ms, 5000, 30000);
    std::string resp_json;
    const char* init_params =
        R"({"protocolVersion":"2024-11-05","capabilities":{},"clientInfo":{"name":"EasyLens-IDE","version":"0.2"}})";
    if (!send_request("initialize", init_params, init_timeout, resp_json, out_error, cancel)) {
        stop();
        return false;
    }
    {
        DocPtr rdoc(yyjson_read(resp_json.data(), resp_json.size(), 0), &yyjson_doc_free);
        yyjson_val* rroot = rdoc ? yyjson_doc_get_root(rdoc.get()) : nullptr;
        if (!rroot || yyjson_obj_get(rroot, "error")) {
            yyjson_val* err_obj = rroot ? yyjson_obj_get(rroot, "error") : nullptr;
            yyjson_val* msg_v = (err_obj && yyjson_is_obj(err_obj)) ? yyjson_obj_get(err_obj, "message") : nullptr;
            out_error = (msg_v && yyjson_is_str(msg_v))
                ? std::string("MCP initialize 失败：") + yyjson_get_str(msg_v)
                : std::string("MCP initialize 返回错误响应。");
            stop();
            return false;
        }
    }
    (void)send_notification("notifications/initialized");

    std::string cursor;
    std::unordered_set<std::string> seen_ns;
    for (int page = 0; page < 16 && cached_tools.size() < 256u; ++page) {
        std::string list_params = "{}";
        if (!cursor.empty()) {
            MutDocPtr pdoc(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
            if (pdoc) {
                yyjson_mut_val* pr = yyjson_mut_obj(pdoc.get());
                yyjson_mut_doc_set_root(pdoc.get(), pr);
                yyjson_mut_obj_add_strncpy(pdoc.get(), pr, "cursor", cursor.data(), cursor.size());
                if (char* s = yyjson_mut_write_opts(pdoc.get(), 0, nullptr, nullptr, nullptr)) {
                    list_params = s;
                    std::free(s);
                }
            }
        }
        if (!send_request("tools/list", list_params, init_timeout, resp_json, out_error, cancel)) {
            stop();
            return false;
        }
        DocPtr ldoc(yyjson_read(resp_json.data(), resp_json.size(), 0), &yyjson_doc_free);
        yyjson_val* lroot = ldoc ? yyjson_doc_get_root(ldoc.get()) : nullptr;
        if (!lroot || !yyjson_is_obj(lroot)) {
            out_error = "MCP tools/list 返回无效 JSON。";
            stop();
            return false;
        }
        if (yyjson_val* err_obj = yyjson_obj_get(lroot, "error")) {
            yyjson_val* msg_v = yyjson_is_obj(err_obj) ? yyjson_obj_get(err_obj, "message") : nullptr;
            out_error = (msg_v && yyjson_is_str(msg_v))
                ? std::string("MCP tools/list 失败：") + yyjson_get_str(msg_v)
                : std::string("MCP tools/list 返回错误。");
            stop();
            return false;
        }
        yyjson_val* result = yyjson_obj_get(lroot, "result");
        yyjson_val* tools_arr = (result && yyjson_is_obj(result)) ? yyjson_obj_get(result, "tools") : nullptr;
        if (tools_arr && yyjson_is_arr(tools_arr)) {
            size_t i = 0, m = 0;
            yyjson_val* item = nullptr;
            yyjson_arr_foreach(tools_arr, i, m, item) {
                if (!yyjson_is_obj(item)) continue;
                yyjson_val* nv = yyjson_obj_get(item, "name");
                if (!nv || !yyjson_is_str(nv)) continue;
                const std::string raw_name(yyjson_get_str(nv), yyjson_get_len(nv));
                if (raw_name.empty()) continue;

                std::string ns_name = make_mcp_namespaced_tool_name(config.id, raw_name);
                if (!seen_ns.insert(ns_name).second) continue;

                std::string desc;
                if (yyjson_val* dv = yyjson_obj_get(item, "description"); dv && yyjson_is_str(dv)) {
                    desc.assign(yyjson_get_str(dv), yyjson_get_len(dv));
                }
                std::string schema = R"({"type":"object","properties":{}})";
                if (yyjson_val* sv = yyjson_obj_get(item, "inputSchema"); sv && yyjson_is_obj(sv)) {
                    schema = serialize_json_val(sv);
                }

                AiToolDefinition def;
                def.name = ns_name;
                def.description = "[MCP:" + config.id + "] " + (desc.empty() ? raw_name : desc);
                def.parameters_json = std::move(schema);
                cached_tools.push_back(std::move(def));
                raw_tool_names.push_back(raw_name);
                ns_to_raw_pairs.emplace_back(std::move(ns_name), raw_name);
            }
        }
        yyjson_val* next_cur = (result && yyjson_is_obj(result)) ? yyjson_obj_get(result, "nextCursor") : nullptr;
        if (next_cur && yyjson_is_str(next_cur) && yyjson_get_len(next_cur) > 0) {
            cursor.assign(yyjson_get_str(next_cur), yyjson_get_len(next_cur));
        } else {
            break;
        }
    }
    return true;
}

AiToolExecutionResult AiMcpManager::ServerRuntime::call_tool(std::string_view raw_tool_name,
                                std::string_view arguments_json,
                                std::vector<AiImageAttachment>& out_images,
                                std::atomic<bool>* cancel) {
    AiToolExecutionResult res;

    // 构造 tools/call params JSON
    MutDocPtr pdoc(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    if (!pdoc) {
        res.result_json = make_mcp_error_json("构造 MCP 工具参数失败", config.id, raw_tool_name);
        return res;
    }
    yyjson_mut_val* proot = yyjson_mut_obj(pdoc.get());
    yyjson_mut_doc_set_root(pdoc.get(), proot);
    yyjson_mut_obj_add_strncpy(pdoc.get(), proot, "name", raw_tool_name.data(), raw_tool_name.size());

    const std::string arg_trim = trim_copy(arguments_json);
    if (!arg_trim.empty()) {
        DocPtr adoc(yyjson_read(arg_trim.data(), arg_trim.size(), 0), &yyjson_doc_free);
        if (adoc && yyjson_is_obj(yyjson_doc_get_root(adoc.get()))) {
            yyjson_mut_val* aval = yyjson_val_mut_copy(pdoc.get(), yyjson_doc_get_root(adoc.get()));
            yyjson_mut_obj_add_val(pdoc.get(), proot, "arguments", aval);
        } else {
            yyjson_mut_obj_add_obj(pdoc.get(), proot, "arguments");
        }
    } else {
        yyjson_mut_obj_add_obj(pdoc.get(), proot, "arguments");
    }

    size_t plen = 0;
    char* praw = yyjson_mut_write_opts(pdoc.get(), 0, nullptr, &plen, nullptr);
    if (!praw) {
        res.result_json = make_mcp_error_json("序列化 MCP 工具参数失败", config.id, raw_tool_name);
        return res;
    }
    std::string params_str(praw, plen);
    std::free(praw);

    std::string resp_json;
    std::string req_err;
    if (!send_request("tools/call", params_str, config.timeout_ms, resp_json, req_err, cancel)) {
        res.result_json = make_mcp_error_json(req_err, config.id, raw_tool_name);
        return res;
    }

    DocPtr rdoc(yyjson_read(resp_json.data(), resp_json.size(), 0), &yyjson_doc_free);
    yyjson_val* rroot = rdoc ? yyjson_doc_get_root(rdoc.get()) : nullptr;
    if (!rroot || !yyjson_is_obj(rroot)) {
        res.result_json = make_mcp_error_json("MCP tools/call 返回无效 JSON", config.id, raw_tool_name);
        return res;
    }
    if (yyjson_val* err_obj = yyjson_obj_get(rroot, "error")) {
        yyjson_val* msg_v = yyjson_is_obj(err_obj) ? yyjson_obj_get(err_obj, "message") : nullptr;
        const std::string emsg = (msg_v && yyjson_is_str(msg_v))
            ? std::string(yyjson_get_str(msg_v), yyjson_get_len(msg_v))
            : std::string("MCP 服务端返回错误");
        res.result_json = make_mcp_error_json(emsg, config.id, raw_tool_name);
        return res;
    }

    yyjson_val* result = yyjson_obj_get(rroot, "result");
    if (!result || !yyjson_is_obj(result)) {
        res.ok = true;
        res.result_json = R"({"ok":true,"content":""})";
        return res;
    }

    bool is_error = false;
    if (yyjson_val* ie = yyjson_obj_get(result, "isError"); ie && yyjson_is_bool(ie)) {
        is_error = yyjson_get_bool(ie);
    }

    std::string text_content;
    size_t img_count = 0;
    if (yyjson_val* content_arr = yyjson_obj_get(result, "content"); content_arr && yyjson_is_arr(content_arr)) {
        size_t i = 0, m = 0;
        yyjson_val* blk = nullptr;
        yyjson_arr_foreach(content_arr, i, m, blk) {
            if (!yyjson_is_obj(blk)) continue;
            yyjson_val* tv = yyjson_obj_get(blk, "type");
            const std::string btype = (tv && yyjson_is_str(tv))
                ? std::string(yyjson_get_str(tv), yyjson_get_len(tv))
                : std::string{};
            if (btype == "text") {
                if (yyjson_val* tx = yyjson_obj_get(blk, "text"); tx && yyjson_is_str(tx)) {
                    if (!text_content.empty()) text_content.push_back('\n');
                    text_content.append(yyjson_get_str(tx), yyjson_get_len(tx));
                }
            } else if (btype == "image") {
                yyjson_val* dv = yyjson_obj_get(blk, "data");
                yyjson_val* mv = yyjson_obj_get(blk, "mimeType");
                if (dv && yyjson_is_str(dv) && yyjson_get_len(dv) > 0) {
                    AiImageAttachment img;
                    img.base64_data.assign(yyjson_get_str(dv), yyjson_get_len(dv));
                    img.mime_type = (mv && yyjson_is_str(mv) && yyjson_get_len(mv) > 0)
                        ? std::string(yyjson_get_str(mv), yyjson_get_len(mv))
                        : std::string("image/png");
                    img.label = "MCP:" + config.id + "/" + std::string(raw_tool_name);
                    out_images.push_back(std::move(img));
                    ++img_count;
                }
            } else if (btype == "resource") {
                if (yyjson_val* rsrc = yyjson_obj_get(blk, "resource"); rsrc && yyjson_is_obj(rsrc)) {
                    if (yyjson_val* rt = yyjson_obj_get(rsrc, "text"); rt && yyjson_is_str(rt)) {
                        if (!text_content.empty()) text_content.push_back('\n');
                        text_content.append(yyjson_get_str(rt), yyjson_get_len(rt));
                    } else if (yyjson_val* ru = yyjson_obj_get(rsrc, "uri"); ru && yyjson_is_str(ru)) {
                        if (!text_content.empty()) text_content.push_back('\n');
                        text_content += "[resource: ";
                        text_content.append(yyjson_get_str(ru), yyjson_get_len(ru));
                        text_content.push_back(']');
                    }
                }
            }
        }
    } else if (yyjson_val* structured = yyjson_obj_get(result, "structuredContent"); structured) {
        text_content = serialize_json_val(structured);
    }

    res.ok = !is_error;
    MutDocPtr odoc(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    if (!odoc) {
        res.result_json = res.ok ? R"({"ok":true})" : R"({"ok":false,"error":"MCP 工具返回错误"})";
        return res;
    }
    yyjson_mut_val* oroot = yyjson_mut_obj(odoc.get());
    yyjson_mut_doc_set_root(odoc.get(), oroot);
    yyjson_mut_obj_add_bool(odoc.get(), oroot, "ok", res.ok);
    yyjson_mut_obj_add_strncpy(odoc.get(), oroot, "server", config.id.data(), config.id.size());
    yyjson_mut_obj_add_strncpy(odoc.get(), oroot, "tool", raw_tool_name.data(), raw_tool_name.size());
    if (is_error) {
        const std::string err_txt = text_content.empty() ? "MCP 工具报告执行错误" : text_content;
        yyjson_mut_obj_add_strncpy(odoc.get(), oroot, "error", err_txt.data(), err_txt.size());
    } else {
        yyjson_mut_obj_add_strncpy(odoc.get(), oroot, "content", text_content.data(), text_content.size());
    }
    if (img_count > 0) {
        yyjson_mut_obj_add_uint(odoc.get(), oroot, "imageCount", static_cast<uint64_t>(img_count));
    }
    size_t olen = 0;
    char* oraw = yyjson_mut_write_opts(odoc.get(), 0, nullptr, &olen, nullptr);
    if (oraw) {
        res.result_json.assign(oraw, olen);
        std::free(oraw);
    }
    return res;
}

AiMcpManager::AiMcpManager() = default;
AiMcpManager::~AiMcpManager() { shutdown(); }

void AiMcpManager::shutdown() {
    std::unordered_map<std::string, std::shared_ptr<ServerRuntime>> to_stop;
    {
        std::lock_guard<std::mutex> lk(mtx_);
        to_stop.swap(servers_);
        tool_routes_.clear();
    }
    for (auto& [id, rt] : to_stop) {
        if (rt) rt->stop();
    }
}

std::vector<AiToolDefinition> AiMcpManager::sync_and_list_tools(
    const std::vector<IdeAiMcpServerConfig>& servers,
    std::string_view default_cwd_utf8,
    std::atomic<bool>* cancel,
    std::vector<AiMcpServerStatus>* out_statuses) {
    if (out_statuses) out_statuses->clear();

    std::unordered_set<std::string> wanted_ids;
    std::vector<std::shared_ptr<ServerRuntime>> stale_to_stop;
    std::vector<std::pair<IdeAiMcpServerConfig, std::string>> to_start;
    std::vector<std::shared_ptr<ServerRuntime>> reused;

    {
        std::lock_guard<std::mutex> lk(mtx_);
        for (const auto& raw_cfg : servers) {
            const std::string nid = normalize_ai_mcp_server_id(raw_cfg.id);
            if (nid.empty() || trim_copy(raw_cfg.command).empty()) continue;
            if (!raw_cfg.enabled) {
                if (out_statuses) {
                    AiMcpServerStatus st;
                    st.id = nid;
                    st.command = raw_cfg.command;
                    st.enabled = false;
                    out_statuses->push_back(std::move(st));
                }
                continue;
            }
            wanted_ids.insert(nid);
            IdeAiMcpServerConfig cfg = raw_cfg;
            cfg.id = nid;
            const std::string eff_cwd = !trim_copy(cfg.cwd).empty()
                ? trim_copy(cfg.cwd)
                : trim_copy(default_cwd_utf8);
            const std::string fp = make_server_fingerprint(cfg, eff_cwd);

            auto it = servers_.find(nid);
            if (it != servers_.end() && it->second && it->second->fingerprint == fp) {
                bool still_alive = false;
                {
                    std::lock_guard<std::mutex> slk(it->second->state_mtx);
                    still_alive = it->second->alive && !it->second->reader_eof;
                }
                if (still_alive) {
                    reused.push_back(it->second);
                    continue;
                }
                stale_to_stop.push_back(it->second);
                servers_.erase(it);
            } else if (it != servers_.end()) {
                stale_to_stop.push_back(it->second);
                servers_.erase(it);
            }
            to_start.emplace_back(std::move(cfg), eff_cwd);
        }

        // 移除配置中已删除或禁用的旧服务
        for (auto it = servers_.begin(); it != servers_.end(); ) {
            if (wanted_ids.find(it->first) == wanted_ids.end()) {
                stale_to_stop.push_back(it->second);
                it = servers_.erase(it);
            } else {
                ++it;
            }
        }
    }

    // 锁外安全关闭过期子进程
    for (auto& old_rt : stale_to_stop) {
        if (old_rt) old_rt->stop();
    }

    std::vector<AiToolDefinition> all_tools;
    std::unordered_map<std::string, RouteEntry> new_routes;

    auto collect_runtime = [&](const std::shared_ptr<ServerRuntime>& rt) {
        for (const auto& def : rt->cached_tools) {
            all_tools.push_back(def);
        }
        for (const auto& [ns_name, raw_name] : rt->ns_to_raw_pairs) {
            new_routes[ns_name] = {rt->config.id, raw_name};
        }
        if (out_statuses) {
            AiMcpServerStatus st;
            st.id = rt->config.id;
            st.command = rt->config.command;
            st.enabled = true;
            st.connected = true;
            st.tool_names = rt->raw_tool_names;
            out_statuses->push_back(std::move(st));
        }
    };

    for (const auto& rt : reused) collect_runtime(rt);

    for (auto& [cfg, eff_cwd] : to_start) {
        if (cancel && cancel->load()) break;
        auto rt = std::make_shared<ServerRuntime>();
        rt->config = cfg;
        rt->effective_cwd = eff_cwd;
        rt->fingerprint = make_server_fingerprint(cfg, eff_cwd);

        std::string init_err;
        if (rt->initialize_and_discover(cancel, init_err)) {
            collect_runtime(rt);
            std::lock_guard<std::mutex> lk(mtx_);
            servers_[cfg.id] = std::move(rt);
        } else if (out_statuses) {
            AiMcpServerStatus st;
            st.id = cfg.id;
            st.command = cfg.command;
            st.enabled = true;
            st.connected = false;
            st.error = init_err;
            out_statuses->push_back(std::move(st));
        }
    }

    {
        std::lock_guard<std::mutex> lk(mtx_);
        tool_routes_ = std::move(new_routes);
    }
    return all_tools;
}

std::vector<AiMcpServerStatus> AiMcpManager::probe_servers(
    const std::vector<IdeAiMcpServerConfig>& servers,
    std::string_view default_cwd_utf8,
    std::atomic<bool>* cancel) {
    AiMcpManager temp_mgr;
    std::vector<AiMcpServerStatus> statuses;
    (void)temp_mgr.sync_and_list_tools(servers, default_cwd_utf8, cancel, &statuses);
    temp_mgr.shutdown();
    return statuses;
}

AiToolExecutionResult AiMcpManager::execute_tool(std::string_view namespaced_name,
                                                 std::string_view arguments_json,
                                                 std::vector<AiImageAttachment>& out_images,
                                                 std::atomic<bool>* cancel) {
    std::shared_ptr<ServerRuntime> rt;
    RouteEntry route;
    {
        std::lock_guard<std::mutex> lk(mtx_);
        auto rit = tool_routes_.find(std::string(namespaced_name));
        if (rit == tool_routes_.end()) {
            AiToolExecutionResult r;
            r.result_json = make_mcp_error_json("未找到对应的外部 MCP 工具：" + std::string(namespaced_name));
            return r;
        }
        route = rit->second;
        auto sit = servers_.find(route.server_id);
        if (sit != servers_.end()) rt = sit->second;
    }

    if (!rt) {
        AiToolExecutionResult r;
        r.result_json = make_mcp_error_json("MCP 服务未运行", route.server_id, route.raw_tool_name);
        return r;
    }

    // 若子进程意外崩溃，自动尝试重启并重新握手一次
    bool need_restart = false;
    {
        std::lock_guard<std::mutex> slk(rt->state_mtx);
        need_restart = !rt->alive || rt->reader_eof;
    }
    if (need_restart) {
        std::string re_err;
        if (!rt->initialize_and_discover(cancel, re_err)) {
            AiToolExecutionResult r;
            r.result_json = make_mcp_error_json("MCP 服务断线重连失败：" + re_err,
                                                route.server_id, route.raw_tool_name);
            return r;
        }
    }

    return rt->call_tool(route.raw_tool_name, arguments_json, out_images, cancel);
}

} // namespace easycore_ide::core
