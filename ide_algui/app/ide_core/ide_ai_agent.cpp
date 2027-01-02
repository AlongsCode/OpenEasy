#include "ide_core/ide_ai_agent_internal.hpp"

#include "ide_core/ide_settings.hpp"

#include <yyjson.h>

#include <algorithm>
#include <chrono>
#include <exception>
#include <filesystem>
#include <string>
#include <thread>
#include <unordered_set>
#include <utility>
#include <vector>

namespace easycore_ide::core {

using namespace ai_detail;

namespace fs = std::filesystem;

AiAgentSession::AiAgentSession()
    : completion_fn_([](const AiCompletionRequest& req, const AiStreamCallbacks& cbs, std::atomic<bool>* cancel) {
          return stream_ai_completion(req, cbs, cancel);
      }) {}

void AiAgentSession::reset() {
    history_.clear();
    last_turn_snapshot_.reset();
    last_turn_prev_dirty_ = false;
    last_turn_usage_ = {};
    cumulative_usage_ = {};
    last_provider_prompt_tokens_ = 0;
}

void AiAgentSession::set_completion_fn(AiCompletionFn fn) {
    if (fn) {
        completion_fn_ = std::move(fn);
        has_custom_completion_fn_ = true;
    } else {
        completion_fn_ = [](const AiCompletionRequest& req, const AiStreamCallbacks& cbs, std::atomic<bool>* cancel) {
            return stream_ai_completion(req, cbs, cancel);
        };
        has_custom_completion_fn_ = false;
    }
}

void AiAgentSession::set_workspace_knowledge(AiWorkspaceKnowledge knowledge) {
    knowledge_ = std::move(knowledge);
    has_explicit_knowledge_ = true;
}

AiAgentTurnResult AiAgentSession::run_turn(const std::string& user_message,
                                           const IdeAiSettings& settings,
                                           IdeProjectDoc& doc,
                                           const SdkMetadataIndex& sdk,
                                           const AiHostHooks& hooks,
                                           const AiAgentCallbacks& callbacks,
                                           std::atomic<bool>* cancel,
                                           std::vector<AiImageAttachment> images) {
    AiAgentTurnResult res;
    std::string effective_user_msg = user_message;
    if (trim_copy(effective_user_msg).empty()) {
        if (images.empty()) {
            res.error = "用户输入为空。";
            if (callbacks.on_error) callbacks.on_error(res.error);
            return res;
        }
        effective_user_msg = "请结合附图分析并回答。";
    }

    if (!has_explicit_knowledge_) {
        std::string doc_path_copy;
        run_in_host(hooks, [&] { doc_path_copy = doc.path_utf8; });
        std::string proj_dir;
        if (!doc_path_copy.empty()) {
            const fs::path resolved = resolve_ai_project_dir(doc_path_copy);
            if (!resolved.empty()) proj_dir = fs_path_to_utf8(resolved);
        }
        knowledge_ = load_ai_workspace_knowledge({}, {}, proj_dir);
    }

    std::string sys_prompt;
    run_in_host(hooks, [&] { sys_prompt = build_system_prompt(doc, settings); });

    AiChatMessage user_msg;
    user_msg.role = AiMessageRole::User;
    user_msg.content = std::move(effective_user_msg);
    user_msg.images = std::move(images);
    history_.push_back(std::move(user_msg));

    std::vector<AiToolDefinition> tool_defs = builtin_ai_tool_definitions();
    std::unordered_set<std::string> builtin_tool_names;
    builtin_tool_names.reserve(tool_defs.size());
    for (const auto& t : tool_defs) builtin_tool_names.insert(t.name);

    std::unordered_set<std::string> external_tool_names;
    if (hooks.list_external_tools) {
        try {
            auto ext_tools = hooks.list_external_tools(cancel);
            for (auto& et : ext_tools) {
                if (et.name.empty()) continue;
                if (builtin_tool_names.find(et.name) != builtin_tool_names.end()) continue;
                if (external_tool_names.insert(et.name).second) {
                    tool_defs.push_back(std::move(et));
                }
            }
        } catch (...) {
            // 外部 MCP 探测异常不影响内置 AI 主流程
        }
    }

    const int32_t max_steps = std::clamp(settings.max_turns, 1, 1000);
    const IdeAiModelProfile* active_prof = active_ai_profile(settings);
    const int32_t ctx_window = active_prof ? std::clamp(active_prof->context_window, 4096, 2000000) : 128000;
    const int32_t max_out_tokens = active_prof ? std::clamp(active_prof->max_tokens, 16, 65536) : 4096;
    const int64_t auto_prune_threshold = (static_cast<int64_t>(ctx_window) * 55) / 100;
    const int64_t auto_compact_threshold = (static_cast<int64_t>(ctx_window) * 80) / 100;

    bool turn_snapshot_taken = false;
    std::optional<eobjparse::Project> pending_snapshot;
    bool pending_prev_dirty = false;
    bool turn_mutated = false;
    bool force_aggressive_prune = false;
    AiTokenUsage turn_usage;
    AiRepeatToolGuard repeat_guard;
    int32_t auto_continues = 0;
    int32_t empty_nudges = 0;
    constexpr int32_t kMaxAutoContinues = 2;
    constexpr int32_t kMaxEmptyNudges = 2;
    constexpr int32_t kMaxTransientRetries = 3;

    auto is_truncated_finish = [](std::string_view fr) -> bool {
        const std::string low = lower_ascii(trim_copy(fr));
        return low == "length" || low == "max_tokens" || low == "max_output_tokens" || low == "incomplete";
    };
    auto is_transient_failure = [](const AiCompletionResponse& r) -> bool {
        if (r.cancelled) return false;
        if (r.finish_reason == "stream_truncated") return true;
        if (r.http_status == 408 || r.http_status == 429 || r.http_status == 500 ||
            r.http_status == 502 || r.http_status == 503 || r.http_status == 504 ||
            r.http_status == 520 || r.http_status == 522 || r.http_status == 524 ||
            r.http_status == 529) {
            return true;
        }
        if (r.http_status == 0) {
            const std::string err_low = lower_ascii(r.error);
            if (r.error.find("Win32 12002") != std::string::npos ||
                r.error.find("Win32 12029") != std::string::npos ||
                r.error.find("Win32 12030") != std::string::npos ||
                r.error.find("Win32 12031") != std::string::npos ||
                r.error.find("Win32 12152") != std::string::npos ||
                r.error.find("意外断开") != std::string::npos ||
                r.error.find("流式响应中断") != std::string::npos ||
                r.error.find("空响应") != std::string::npos ||
                err_low.find("timeout") != std::string::npos ||
                err_low.find("timed out") != std::string::npos ||
                err_low.find("connection reset") != std::string::npos ||
                err_low.find("temporarily unavailable") != std::string::npos) {
                return true;
            }
        }
        return false;
    };
    auto compute_retry_wait_ms = [&](int32_t retry_idx, int32_t step_idx, int32_t retry_after_ms) -> int32_t {
        if (has_custom_completion_fn_) return 5;
        if (retry_after_ms > 0) {
            return std::clamp(retry_after_ms, 500, 30000);
        }
        const int32_t base = std::min<int32_t>(15000, 1000 * (1 << std::min<int32_t>(retry_idx, 4)));
        // 确定性抖动（-20% .. +20%），避免雪崩重试
        const int32_t jitter_bucket = static_cast<int32_t>(((step_idx * 37 + retry_idx * 17 + 13) % 9) - 4);
        return std::clamp(base + (base * jitter_bucket) / 20, 500, 20000);
    };
    auto sleep_cancellable_ms = [](int32_t ms, std::atomic<bool>* c) {
        int32_t waited = 0;
        while (waited < ms) {
            if (c && c->load()) return;
            const int32_t slice = std::min<int32_t>(50, ms - waited);
            std::this_thread::sleep_for(std::chrono::milliseconds(slice));
            waited += slice;
        }
    };
    auto is_valid_json_object = [](std::string_view raw_json) -> bool {
        const std::string trimmed = trim_copy(raw_json);
        if (trimmed.empty()) return true;
        DocPtr d(yyjson_read(trimmed.data(), trimmed.size(), 0), &yyjson_doc_free);
        return d && yyjson_is_obj(yyjson_doc_get_root(d.get()));
    };
    auto needs_image_offload = [](const std::vector<AiChatMessage>& hist) -> bool {
        size_t img_msgs = 0;
        size_t total_imgs = 0;
        size_t total_bytes = 0;
        for (const auto& m : hist) {
            if (m.images.empty()) continue;
            ++img_msgs;
            total_imgs += m.images.size();
            for (const auto& im : m.images) total_bytes += im.base64_data.size();
        }
        return img_msgs > 2u || total_imgs > 6u || total_bytes > (8u * 1024u * 1024u);
    };

    auto commit_turn_snapshot_if_mutated = [&]() noexcept {
        if (turn_mutated && pending_snapshot.has_value()) {
            last_turn_snapshot_ = std::move(pending_snapshot);
            last_turn_prev_dirty_ = pending_prev_dirty;
            pending_snapshot.reset();
        }
    };
    auto finalize_usage_fields = [&]() {
        last_turn_usage_ = turn_usage;
        res.usage = turn_usage;
        res.cumulative_usage = cumulative_usage_;
        res.estimated_context_tokens = estimate_context_tokens_with_prompt(sys_prompt);
    };
    struct TurnSnapshotScopeGuard {
        decltype(commit_turn_snapshot_if_mutated)& fn;
        ~TurnSnapshotScopeGuard() { fn(); }
    } snapshot_scope_guard{commit_turn_snapshot_if_mutated};

    for (int32_t step = 0; step < max_steps; ++step) {
        if (cancel && cancel->load()) {
            commit_turn_snapshot_if_mutated();
            finalize_usage_fields();
            res.cancelled = true;
            res.project_modified = turn_mutated;
            res.error = "已取消本轮 AI 任务。";
            if (callbacks.on_error) callbacks.on_error(res.error);
            return res;
        }

        // Tier-2：超过 55% 上下文预算或图片超预算时，先执行免模型工具结果剪枝与旧图卸载（零 LLM 成本）
        auto build_projected_history = [&](bool aggressive, AiContextPruneStats* out_ps) -> std::vector<AiChatMessage> {
            const int64_t raw_est = estimate_request_tokens(sys_prompt, history_, tool_defs);
            if (aggressive || raw_est > auto_prune_threshold || needs_image_offload(history_)) {
                AiContextPruneOptions popts;
                popts.aggressive = aggressive;
                return prune_ai_messages_for_request(history_, popts, out_ps);
            }
            return history_;
        };

        AiContextPruneStats prune_stats{};
        std::vector<AiChatMessage> req_history = build_projected_history(force_aggressive_prune, &prune_stats);
        int64_t step_est_ctx = estimate_request_tokens(sys_prompt, req_history, tool_defs);
        if ((prune_stats.pruned_tool_results > 0 || prune_stats.offloaded_images > 0) && callbacks.on_status) {
            callbacks.on_status("已自动折叠较早工具输出/卸载旧图以节省上下文（约 " +
                                std::to_string(step_est_ctx) + " tokens）…");
        }

        // Tier-3：即使经过免模型剪枝后仍超过 80% 上下文窗口，才触发 LLM 历史摘要压缩
        if (step_est_ctx > auto_compact_threshold && history_.size() >= 4) {
            if (callbacks.on_status) callbacks.on_status("上下文接近上限，正在自动压缩较早对话历史…");
            std::string auto_summary;
            if (compact_history(settings, &auto_summary, cancel)) {
                req_history = build_projected_history(force_aggressive_prune, nullptr);
                step_est_ctx = estimate_request_tokens(sys_prompt, req_history, tool_defs);
                if (callbacks.on_status) {
                    callbacks.on_status("已自动压缩较早对话历史（当前约 " + std::to_string(step_est_ctx) + " tokens）。");
                }
            }
            if (cancel && cancel->load()) {
                commit_turn_snapshot_if_mutated();
                finalize_usage_fields();
                res.cancelled = true;
                res.project_modified = turn_mutated;
                res.error = "已取消本轮 AI 任务。";
                if (callbacks.on_error) callbacks.on_error(res.error);
                return res;
            }
        }

        res.steps_executed = step + 1;
        if (callbacks.on_status) {
            callbacks.on_status("正在思考（第 " + std::to_string(step + 1) + " 步）…");
        }

        std::string dynamic_ctx;
        run_in_host(hooks, [&] {
            dynamic_ctx = build_dynamic_project_context(doc, external_tool_names.size());
        });

        auto populate_request_messages = [&](AiCompletionRequest& target_req,
                                             const std::vector<AiChatMessage>& projected) {
            target_req.messages.clear();
            target_req.messages.reserve(projected.size() + 1);
            AiChatMessage sys_msg;
            sys_msg.role = AiMessageRole::System;
            sys_msg.content = sys_prompt;
            target_req.messages.push_back(std::move(sys_msg));
            for (const auto& h : projected) target_req.messages.push_back(h);
            // 动态工程状态仅挂在请求尾部（不污染 System Prompt 前缀，最大化 KV-Cache 命中率）
            if (!dynamic_ctx.empty() && target_req.messages.size() > 1u) {
                auto& tail = target_req.messages.back();
                if (tail.role == AiMessageRole::User || tail.role == AiMessageRole::Tool) {
                    tail.content += dynamic_ctx;
                }
            }
        };

        AiCompletionRequest req;
        req.settings = settings;
        req.tools = tool_defs;
        req.stream = true;
        req.max_tokens = max_out_tokens;
        populate_request_messages(req, req_history);

        bool step_emitted_visible_text = false;
        AiStreamCallbacks stream_cbs;
        stream_cbs.on_text_delta = [&](std::string_view delta) {
            if (!delta.empty()) step_emitted_visible_text = true;
            if (callbacks.on_text_delta) callbacks.on_text_delta(delta);
        };
        stream_cbs.on_reasoning_delta = callbacks.on_reasoning_delta;
        stream_cbs.on_usage = [&](const AiTokenUsage& live_usage) {
            if (!callbacks.on_usage) return;
            AiTokenUsage projected = cumulative_usage_;
            accumulate_token_usage(projected, live_usage);
            const int64_t cur_ctx = live_usage.prompt_tokens > 0 ? live_usage.prompt_tokens : step_est_ctx;
            callbacks.on_usage(live_usage, projected, cur_ctx);
        };

        AiCompletionResponse resp;
        bool overflow_recovered = false;
        for (int32_t retry_idx = 0; retry_idx <= kMaxTransientRetries; ) {
            step_emitted_visible_text = false;
            resp = completion_fn_(req, stream_cbs, cancel);

            // 即便流式过程中被取消或出错，也记录已经收到的部分用量与速度
            if (resp.usage.prompt_tokens > 0 || resp.usage.completion_tokens > 0 ||
                resp.usage.total_tokens > 0 || resp.usage.elapsed_ms > 0.0) {
                if (resp.usage.prompt_tokens > 0) {
                    last_provider_prompt_tokens_ = resp.usage.prompt_tokens;
                }
                accumulate_token_usage(turn_usage, resp.usage);
                accumulate_token_usage(cumulative_usage_, resp.usage);
            }

            if (resp.ok || resp.cancelled || (cancel && cancel->load())) break;

            // 上下文超限自动恢复：遇到 400/413 context_length_exceeded 时，自动裁剪/压缩历史并重试一次
            if (!step_emitted_visible_text && !overflow_recovered &&
                is_ai_context_overflow_error(resp.http_status, resp.error)) {
                overflow_recovered = true;
                force_aggressive_prune = true;
                if (callbacks.on_status) {
                    callbacks.on_status("上下文超出模型上限，正在自动裁剪工具输出并压缩历史后重试…");
                }
                if (history_.size() >= 3) {
                    std::string ovf_summary;
                    (void)compact_history(settings, &ovf_summary, cancel);
                    if (cancel && cancel->load()) {
                        resp.cancelled = true;
                        break;
                    }
                }
                req_history = build_projected_history(true, nullptr);
                step_est_ctx = estimate_request_tokens(sys_prompt, req_history, tool_defs);
                populate_request_messages(req, req_history);
                continue;
            }

            // 若尚未向界面吐出可见正文，且属于可恢复的网络波动/429/5xx/中途静默断流，则按 Retry-After 或抖动指数退避重试
            if (!step_emitted_visible_text && is_transient_failure(resp) && retry_idx < kMaxTransientRetries) {
                const int32_t wait_ms = compute_retry_wait_ms(retry_idx, step, resp.retry_after_ms);
                ++retry_idx;
                if (callbacks.on_status) {
                    callbacks.on_status("网络或服务端波动，正在自动重试（第 " +
                                        std::to_string(retry_idx) + "/" +
                                        std::to_string(kMaxTransientRetries) + " 次）…");
                }
                sleep_cancellable_ms(wait_ms, cancel);
                if (cancel && cancel->load()) {
                    resp.cancelled = true;
                    break;
                }
                continue;
            }
            break;
        }

        if (resp.cancelled || (cancel && cancel->load())) {
            commit_turn_snapshot_if_mutated();
            finalize_usage_fields();
            if (callbacks.on_usage) callbacks.on_usage(resp.usage, cumulative_usage_, res.estimated_context_tokens);
            res.cancelled = true;
            res.project_modified = turn_mutated;
            res.error = resp.error.empty() ? "已取消本轮 AI 任务。" : resp.error;
            if (callbacks.on_error) callbacks.on_error(res.error);
            return res;
        }

        // 流式在已输出部分正文后中途断流：把已收到的半截正文写入历史并自动续接，避免重复输出或直接失败中断
        if (!resp.ok && resp.finish_reason == "stream_truncated" &&
            !trim_copy(resp.text).empty() && auto_continues < kMaxAutoContinues && (step + 1) < max_steps) {
            AiChatMessage partial_asst;
            partial_asst.role = AiMessageRole::Assistant;
            partial_asst.content = resp.text;
            partial_asst.reasoning_content = resp.reasoning;
            history_.push_back(std::move(partial_asst));

            AiChatMessage cont_user;
            cont_user.role = AiMessageRole::User;
            cont_user.content = "上一条回复因网络连接中断未能输出完整，请紧接上文继续完成剩余内容或工具调用，不要重复已输出的部分。";
            history_.push_back(std::move(cont_user));
            ++auto_continues;
            if (callbacks.on_status) {
                callbacks.on_status("流式连接中途断开，正在自动续接（" + std::to_string(auto_continues) +
                                    "/" + std::to_string(kMaxAutoContinues) + "）…");
            }
            continue;
        }

        if (!resp.ok) {
            commit_turn_snapshot_if_mutated();
            finalize_usage_fields();
            res.project_modified = turn_mutated;
            res.error = resp.error.empty() ? "AI 模型调用失败。" : resp.error;
            if (callbacks.on_error) callbacks.on_error(res.error);
            return res;
        }

        const bool truncated = is_truncated_finish(resp.finish_reason);
        const bool empty_reply = resp.tool_calls.empty() && trim_copy(resp.text).empty();

        // 模型只输出了思考过程或空内容就停止：自动轻推一次继续执行，避免无报错静默中断
        if (empty_reply && empty_nudges < kMaxEmptyNudges && (step + 1) < max_steps) {
            AiChatMessage placeholder_asst;
            placeholder_asst.role = AiMessageRole::Assistant;
            placeholder_asst.content = "（继续处理中）";
            placeholder_asst.reasoning_content = resp.reasoning;
            history_.push_back(std::move(placeholder_asst));

            AiChatMessage nudge_user;
            nudge_user.role = AiMessageRole::User;
            nudge_user.content = truncated
                ? "上一条输出在思考阶段达到了单次最大输出 token 上限，未能输出正文或工具调用。请直接精简思考并发起下一步工具调用，或直接给出结论。"
                : "你刚才没有输出正文或工具调用，请继续执行下一步工具调用；如果任务已全部完成，请给出简洁总结。";
            history_.push_back(std::move(nudge_user));
            ++empty_nudges;
            if (callbacks.on_status) {
                callbacks.on_status(truncated ? "思考达到单次输出上限，正在自动续接…"
                                              : "模型未返回正文或工具调用，正在自动续接…");
            }
            continue;
        }

        AiChatMessage asst_msg;
        asst_msg.role = AiMessageRole::Assistant;
        asst_msg.content = resp.text;
        asst_msg.reasoning_content = resp.reasoning;
        asst_msg.tool_calls = resp.tool_calls;
        history_.push_back(std::move(asst_msg));

        const int64_t post_step_ctx = estimate_context_tokens_with_prompt(sys_prompt);
        if (callbacks.on_usage) {
            const int64_t display_ctx = resp.usage.prompt_tokens > 0
                ? std::max(post_step_ctx, resp.usage.prompt_tokens + resp.usage.completion_tokens)
                : post_step_ctx;
            callbacks.on_usage(resp.usage, cumulative_usage_, display_ctx);
        }

        if (resp.tool_calls.empty()) {
            // 输出因单次 max_tokens 截断：自动续接，避免写代码或回复写到一半就提前结束
            if (truncated && auto_continues < kMaxAutoContinues && (step + 1) < max_steps) {
                AiChatMessage cont_user;
                cont_user.role = AiMessageRole::User;
                cont_user.content = "你的上一条输出因单次最大输出 token 限制被截断，请紧接上文直接继续完成剩余内容或工具调用，不要重复已输出的部分。";
                history_.push_back(std::move(cont_user));
                ++auto_continues;
                if (callbacks.on_status) {
                    callbacks.on_status("输出达到单次 token 上限，正在自动续接（" +
                                        std::to_string(auto_continues) + "/" +
                                        std::to_string(kMaxAutoContinues) + "）…");
                }
                continue;
            }
            if (truncated) {
                commit_turn_snapshot_if_mutated();
                finalize_usage_fields();
                res.project_modified = turn_mutated;
                res.final_text = resp.text;
                res.error = "模型输出多次达到单次最大输出 token 上限（" + std::to_string(max_out_tokens) +
                            "），可点击下方「继续」接着执行，或在 AI 设置中调大 max_tokens。";
                if (callbacks.on_error) callbacks.on_error(res.error);
                return res;
            }
            res.ok = true;
            res.project_modified = turn_mutated;
            res.final_text = resp.text;
            commit_turn_snapshot_if_mutated();
            finalize_usage_fields();
            if (callbacks.on_complete) callbacks.on_complete(res.final_text);
            return res;
        }

        for (size_t ti = 0; ti < resp.tool_calls.size(); ++ti) {
            const auto& tc = resp.tool_calls[ti];
            if (cancel && cancel->load()) {
                // 补齐未执行工具的已取消占位结果，保证后续续聊时消息历史仍严格符合 OpenAI/Anthropic 协议约束。
                for (size_t rem = ti; rem < resp.tool_calls.size(); ++rem) {
                    AiChatMessage cmsg;
                    cmsg.role = AiMessageRole::Tool;
                    cmsg.tool_call_id = resp.tool_calls[rem].id;
                    cmsg.tool_name = resp.tool_calls[rem].name;
                    cmsg.content = R"({"ok":false,"cancelled":true,"error":"用户已取消本轮任务"})";
                    history_.push_back(std::move(cmsg));
                }
                commit_turn_snapshot_if_mutated();
                finalize_usage_fields();
                res.cancelled = true;
                res.project_modified = turn_mutated;
                res.error = "已取消本轮 AI 任务。";
                if (callbacks.on_error) callbacks.on_error(res.error);
                return res;
            }

            if (callbacks.on_status) callbacks.on_status("正在执行工具：" + tc.name);
            if (callbacks.on_tool_start) callbacks.on_tool_start(tc.id, tc.name, tc.arguments_json);

            // 若工具参数 JSON 因单次 max_tokens 截断而不完整，直接返回明确的恢复提示让模型拆分重试
            AiToolExecutionResult exec_res;
            std::vector<AiImageAttachment> ext_images;
            if (truncated && !is_valid_json_object(tc.arguments_json)) {
                exec_res.ok = false;
                exec_res.result_json = make_error_json(
                    "工具参数 JSON 因单次 max_tokens 输出截断而不完整，请将改动拆分为更小的单次写入或精简参数后重试。");
            } else if ((external_tool_names.find(tc.name) != external_tool_names.end() ||
                        tc.name.starts_with("mcp__")) &&
                       hooks.execute_external_tool) {
                try {
                    exec_res = hooks.execute_external_tool(tc.name, tc.arguments_json, ext_images, cancel);
                } catch (const std::exception& e) {
                    exec_res.ok = false;
                    exec_res.result_json = make_error_json(std::string("外部 MCP 工具执行异常：") + e.what());
                } catch (...) {
                    exec_res.ok = false;
                    exec_res.result_json = make_error_json("外部 MCP 工具执行发生未知异常。");
                }
            } else {
                // 每轮首次写工具前，在宿主线程留存整轮原子工程快照，支持一键整轮撤销。
                if (!turn_snapshot_taken && is_ai_write_tool(tc.name)) {
                    run_in_host(hooks, [&] {
                        pending_snapshot = doc.raw;
                        pending_prev_dirty = doc.dirty;
                        turn_snapshot_taken = true;
                    });
                }
                exec_res = execute_ai_tool(tc.name, tc.arguments_json, doc, sdk, knowledge_, hooks);
            }
            ++res.tool_calls_executed;
            if (exec_res.mutated_project) {
                turn_mutated = true;
                res.project_modified = true;
            }

            // Tier-1 超大单次工具输出首尾安全截断，防止单条巨型响应撑爆上下文
            const std::string capped_result = truncate_ai_tool_output_utf8(exec_res.result_json);

            if (callbacks.on_tool_finish) {
                callbacks.on_tool_finish(tc.id, tc.name, exec_res.ok, capped_result);
            }

            AiChatMessage tool_msg;
            tool_msg.role = AiMessageRole::Tool;
            tool_msg.tool_call_id = tc.id;
            tool_msg.tool_name = tc.name;
            tool_msg.content = capped_result;

            // 重复工具调用循环守卫：连续相同工具+参数达到 3/5/8 次时逐级注入纠偏提醒
            const std::string loop_reminder = repeat_guard.record_and_maybe_remind(tc.name, tc.arguments_json);
            if (!loop_reminder.empty()) {
                tool_msg.content += loop_reminder;
            }

            // 外部 MCP 工具返回的图片观察（当活跃模型支持视觉时自动附加）
            if (!ext_images.empty() && active_prof && active_prof->supports_vision) {
                for (auto& img : ext_images) {
                    if (!img.base64_data.empty()) tool_msg.images.push_back(std::move(img));
                }
            }

            // 当活跃模型具备视觉能力且 capture_designer_preview 成功时，自动附带预览截图供模型目视检查 UI 布局
            if (exec_res.ok && tc.name == "capture_designer_preview" && active_prof && active_prof->supports_vision) {
                DocPtr rdoc(yyjson_read(exec_res.result_json.data(), exec_res.result_json.size(), 0), &yyjson_doc_free);
                yyjson_val* rroot = rdoc ? yyjson_doc_get_root(rdoc.get()) : nullptr;
                yyjson_val* png_v = rroot ? yyjson_obj_get(rroot, "pngPath") : nullptr;
                if (png_v && yyjson_is_str(png_v)) {
                    const std::string png_path(yyjson_get_str(png_v), yyjson_get_len(png_v));
                    yyjson_val* form_v = yyjson_obj_get(rroot, "formName");
                    const std::string form_label = (form_v && yyjson_is_str(form_v))
                        ? ("设计器预览:" + std::string(yyjson_get_str(form_v), yyjson_get_len(form_v)))
                        : std::string("设计器预览");
                    AiImageAttachment preview_att;
                    std::string img_err;
                    if (encode_image_file_to_attachment(png_path, preview_att, img_err, form_label)) {
                        tool_msg.images.push_back(std::move(preview_att));
                    }
                }
            }

            history_.push_back(std::move(tool_msg));
        }
    }

    commit_turn_snapshot_if_mutated();
    finalize_usage_fields();
    res.project_modified = turn_mutated;
    res.error = "已达到最大工具调用轮数上限（" + std::to_string(max_steps) + "），可点击下方「继续」接着执行。";
    if (callbacks.on_error) callbacks.on_error(res.error);
    return res;
}

bool AiAgentSession::undo_last_turn(IdeProjectDoc& doc,
                                    const AiHostHooks& hooks,
                                    std::string* out_error) {
    if (!last_turn_snapshot_.has_value()) {
        if (out_error) *out_error = "当前没有可撤销的 AI 本轮修改快照。";
        return false;
    }
    eobjparse::Project restored = std::move(*last_turn_snapshot_);
    const bool prev_dirty = last_turn_prev_dirty_;
    last_turn_snapshot_.reset();
    last_turn_prev_dirty_ = false;

    run_in_host(hooks, [&] {
        doc.raw = std::move(restored);
        doc.dirty = prev_dirty;
        if (hooks.on_project_mutated) hooks.on_project_mutated();
    });
    return true;
}

} // namespace easycore_ide::core
