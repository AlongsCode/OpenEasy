#pragma once

#include "ide_core/ide_settings.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::core {

enum class AiProtocol : uint8_t {
    OpenAiCompat    = 0, // POST .../chat/completions (SSE)
    Anthropic       = 1, // POST .../messages (SSE)
    OpenAiResponses = 2, // POST .../responses (SSE)
};

AiProtocol parse_ai_protocol(std::string_view text) noexcept;
const char* ai_protocol_name(AiProtocol protocol) noexcept;

struct AiToolDefinition {
    std::string name;
    std::string description;
    std::string parameters_json; // JSON Schema object string
};

struct AiToolCall {
    std::string id;
    std::string name;
    std::string arguments_json;
};

enum class AiMessageRole : uint8_t {
    System    = 0,
    User      = 1,
    Assistant = 2,
    Tool      = 3,
};

struct AiImageAttachment {
    std::string mime_type;   // 例如 "image/png" / "image/jpeg" / "image/webp"
    std::string base64_data; // 标准 Base64（无换行）
    std::string label;       // 展示标签（文件名 / 剪贴板截图 / 设计器预览）
    int32_t     width = 0;
    int32_t     height = 0;
};

struct AiTokenUsage {
    int64_t prompt_tokens = 0;
    int64_t completion_tokens = 0;
    int64_t cached_tokens = 0;
    int64_t total_tokens = 0;
    double  ttft_ms = 0.0;
    double  elapsed_ms = 0.0;
    double  tokens_per_sec = 0.0;
};

struct AiChatMessage {
    AiMessageRole                  role = AiMessageRole::User;
    std::string                    content;
    std::string                    reasoning_content;
    std::vector<AiToolCall>        tool_calls;   // role == Assistant 时填充
    std::string                    tool_call_id; // role == Tool 时填充
    std::string                    tool_name;    // role == Tool 时可选记录工具名
    std::vector<AiImageAttachment> images;       // 多模态图片附件（User 或工具视觉观察）
};

struct AiCompletionRequest {
    IdeAiSettings                 settings;
    std::vector<AiChatMessage>    messages;
    std::vector<AiToolDefinition> tools;
    int32_t                       max_tokens = 4096;
    bool                          stream = true;
};

struct AiStreamCallbacks {
    std::function<void(std::string_view)>    on_text_delta;
    std::function<void(std::string_view)>    on_reasoning_delta;
    std::function<void(const AiTokenUsage&)> on_usage;
};

struct AiCompletionResponse {
    bool                    ok = false;
    bool                    cancelled = false;
    int32_t                 http_status = 0;
    int32_t                 retry_after_ms = 0; // HTTP Retry-After 提示（毫秒，0 表示服务端未返回）
    std::string             text;
    std::string             reasoning;
    std::vector<AiToolCall> tool_calls;
    std::string             finish_reason;
    std::string             error;
    AiTokenUsage            usage;
};

struct AiParsedEndpoint {
    bool        valid = false;
    bool        is_https = false;
    std::string host;
    uint16_t    port = 443;
    std::string path;
    std::string full_url;
    std::string display_url; // 剥离 ?query 与 #fragment 后的安全展示地址（用于 UI / 日志提示）
    std::string error;
};

// 判断主机是否属于环回/局域网/私网/单标签内网地址（免 HTTPS 强制，且默认直连不走代理）
bool is_local_or_private_ai_host(std::string_view host) noexcept;

// 判断该主机是否应绕过代理（私网/环回自动绕过，同时遵循 NO_PROXY / no_proxy）
bool should_bypass_ai_proxy(std::string_view host,
                            uint16_t port = 0,
                            std::string_view no_proxy_override = {});

// 解析并校验 AI 服务地址（环回与局域网/私网地址直接允许 HTTP；公网默认强制 HTTPS，allow_insecure_http=true 时放行）
AiParsedEndpoint resolve_ai_endpoint(std::string_view base_url,
                                     AiProtocol protocol,
                                     bool allow_insecure_http = false);

// 解析并校验 AI 模型列表端点（自动转换为 .../models）
AiParsedEndpoint resolve_ai_models_endpoint(std::string_view base_url,
                                            AiProtocol protocol,
                                            bool allow_insecure_http = false);

// 解析 GET /models 响应 JSON（兼容 OpenAI / Anthropic data[].id 与 Ollama models[].name）
bool parse_ai_models_response_json(std::string_view response_body,
                                   std::vector<std::string>& out_models,
                                   std::string& out_error);

// 标准 Base64 编码与磁盘图片编码为多模态附件（跨平台纯 C++，限 16 MiB）
std::string base64_encode(const uint8_t* data, size_t len);
std::string base64_encode(std::string_view bytes);
bool encode_image_file_to_attachment(const std::string& path_utf8,
                                     AiImageAttachment& out_attachment,
                                     std::string& out_error,
                                     const std::string& label_override = {});

// 轻量中英文混合 token 估算（用于上下文窗口计量与无 usage 字段时的速率回退估算）
int64_t estimate_text_tokens(std::string_view text) noexcept;
int64_t estimate_message_tokens(const AiChatMessage& msg) noexcept;

// 构造 OpenAI Chat Completions / Responses 或 Anthropic 协议 JSON 请求体（纯内存，离线可单测）
std::string build_ai_request_body_json(const AiCompletionRequest& req, std::string* out_error = nullptr);

// 从 HTTP 非 200 响应体提取简明中文/服务端错误摘要
std::string extract_ai_error_summary(std::string_view response_body, int32_t http_status);

// 跨分片 UTF-8 安全、支持 CRLF/LF 混用与非流式 JSON 回退解析的多协议 SSE 流式解析器
class AiSseStreamParser {
public:
    explicit AiSseStreamParser(AiProtocol protocol, AiStreamCallbacks callbacks = {});

    void feed(std::string_view chunk);
    bool finish(AiCompletionResponse& out_response);

private:
    void process_line(std::string_view line);
    void flush_event();
    void handle_openai_data(std::string_view payload);
    void handle_openai_responses_data(std::string_view event_name, std::string_view payload);
    void handle_anthropic_data(std::string_view event_name, std::string_view payload);
    void emit_text(std::string_view chunk);
    void emit_reasoning(std::string_view chunk);
    void emit_usage();
    void flush_utf8_carry();
    bool try_parse_plain_json_fallback(AiCompletionResponse& out_response);

    AiProtocol        protocol_ = AiProtocol::OpenAiCompat;
    AiStreamCallbacks callbacks_;

    std::string line_buf_;
    std::string raw_capture_;
    std::string current_event_;
    std::string current_data_;
    bool        saw_sse_data_ = false;
    bool        saw_done_ = false;
    bool        has_error_ = false;
    std::string error_;

    std::string  utf8_text_carry_;
    std::string  utf8_reason_carry_;
    std::string  text_;
    std::string  reasoning_;
    std::string  finish_reason_;
    AiTokenUsage usage_;
    bool         has_usage_ = false;

    struct PendingTool {
        std::string id;
        std::string name;
        std::string arguments;
        bool        has_delta_args = false;
    };
    std::map<int32_t, PendingTool> pending_tools_;
    std::map<std::string, int32_t> responses_item_index_;
    int32_t                        next_auto_tool_index_ = 0;
    bool                           responses_saw_text_delta_ = false;
    bool                           responses_saw_reasoning_delta_ = false;
};

// 执行一次真实流式 HTTP 补全请求（Windows 基于 WinHTTP；POSIX 返回友好占位错误）
AiCompletionResponse stream_ai_completion(const AiCompletionRequest& req,
                                          const AiStreamCallbacks& callbacks = {},
                                          std::atomic<bool>* cancel = nullptr);

// 拉取远端模型列表（GET .../models）
bool fetch_ai_models(const IdeAiSettings& settings,
                     std::vector<std::string>& out_models,
                     std::string& out_error,
                     std::atomic<bool>* cancel = nullptr);

// 轻量连通测试（验证地址、密钥、模型与流式响应）
bool test_ai_connection(const IdeAiSettings& settings,
                        std::string& out_message,
                        std::atomic<bool>* cancel = nullptr);

} // namespace easycore_ide::core
