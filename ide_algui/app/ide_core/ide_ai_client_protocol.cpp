#include "ide_core/ide_ai_client_internal.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <vector>

namespace easycore_ide::core {

namespace {

using namespace ai_client_detail;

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

} // namespace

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

} // namespace easycore_ide::core
