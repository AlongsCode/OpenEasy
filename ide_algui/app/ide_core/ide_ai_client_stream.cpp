#include "ide_core/ide_ai_client_internal.hpp"

#include <algorithm>
#include <memory>
#include <string>
#include <string_view>

namespace easycore_ide::core {

using namespace ai_client_detail;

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
            // 若网关跳过流式 delta 直接在 completed 中返回整包 output，回退直接提取。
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

} // namespace easycore_ide::core
