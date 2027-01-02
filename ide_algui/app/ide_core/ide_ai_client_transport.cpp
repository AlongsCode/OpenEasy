#include "ide_core/ide_ai_client_internal.hpp"

#include <algorithm>
#include <chrono>
#include <memory>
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

using namespace ai_client_detail;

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
