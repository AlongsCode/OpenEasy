#include "ai/ai_subsystem.hpp"
#include "dialog_host.h"

#include <algorithm>
#include <chrono>
#include <deque>
#include <exception>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace easycore_ide::ai {

namespace {

void ALG_CALL ai_panel_poll_timer_cb(alg_engine, alg_timer, void* user) {
    auto* host = static_cast<IdeAiHost*>(user);
    if (!host) return;
    try {
        pump_ui(*host);
    } catch (...) {
        // 禁止 C++ 异常跨越 C ALG_CALL 边界
    }
}

void reset_session_ui_fields(AiSubsystem& st) {
    st.session.reset();
    st.feed.clear();
    st.expanded_step_groups.clear();
    st.pending_images.clear();
    st.last_step_usage = {};
    st.cumulative_usage = {};
    st.estimated_context_tokens = 0;
    st.active_session_id.clear();
    st.hit_max_turns = false;
    st.status_text.clear();
    st.scroll_y = 0.0f;
    st.max_scroll_y = 0.0f;
    st.auto_scroll = true;
}

} // namespace

void push_ui_event(const std::shared_ptr<AiWorkerChannel>& ch, PendingUiEvent ev) {
    if (!ch) return;
    std::lock_guard<std::mutex> lk(ch->ui_mtx);
    if (ch->shutting_down) return;
    ch->events.push_back(std::move(ev));
}

void stop_poll_timer(IdeAiHost& host, AiSubsystem& st) {
    if (st.poll_timer && host.engine()) {
        alg_timer_cancel(host.engine(), st.poll_timer);
        st.poll_timer = 0;
    }
}

void ensure_poll_timer(IdeAiHost& host, AiSubsystem& st) {
    if (!st.poll_timer && host.engine()) {
        st.poll_timer = alg_timer_start(host.engine(), 30, 30, &ai_panel_poll_timer_cb, &host);
    }
}

void reload_workspace_knowledge(const IdeAiHost& host, AiSubsystem& st) {
    const std::string install_root = resolve_ai_install_root();
    const std::string config_dir = resolve_ai_config_dir();
    const std::string project_dir = host.project_dir_utf8();
    auto kn = core::load_ai_workspace_knowledge(install_root, config_dir, project_dir);
    st.skills_loaded_count = kn.skills.size();
    st.session.set_workspace_knowledge(std::move(kn));
}

bool start_turn(IdeAiHost& host, const std::string& prompt_utf8) {
    AiSubsystem* st_ptr = host.ai_subsystem();
    if (!st_ptr || !st_ptr->mounted) return false;
    auto& st = *st_ptr;
    if (st.running) return false;

    const std::string prompt = trim_copy(prompt_utf8);
    if (prompt.empty() && st.pending_images.empty()) return false;

    if (!host.has_loaded_project() || host.is_empty_workspace()) {
        host.show_toast("请先新建或打开一个工程后再使用 AI 助手。", 1);
        return false;
    }
    if (host.is_project_readonly()) {
        host.show_toast("当前工程处于只读或调试锁定状态，暂不可执行 AI 修改。", 1);
        return false;
    }

    if (trim_copy(st.settings.base_url).empty() || trim_copy(st.settings.model).empty()) {
        FeedEntry notice;
        notice.kind = FeedEntry::Kind::Notice;
        notice.text = "尚未配置 AI 接口地址或模型名称，已为您打开「AI 模型设置」。";
        st.feed.push_back(std::move(notice));
        st.auto_scroll = true;
        if (st.feed_view) alg_widget_invalidate(st.feed_view);
        (void)open_settings_dialog_ui(host, true);
        return false;
    }

    if (st.worker.joinable()) {
        st.worker.join();
    }

    std::vector<core::AiImageAttachment> turn_images = std::move(st.pending_images);
    st.pending_images.clear();
    const std::string effective_prompt = prompt.empty() ? "请结合附图分析并回答。" : prompt;

    if (!turn_images.empty()) {
        const auto* active_prof = core::active_ai_profile(st.settings);
        if (!active_prof || !active_prof->supports_vision) {
            host.show_toast("当前模型未勾选「支持图片(视觉)」，已尝试附带图片发送。", 1);
        }
    }

    // 开始新一轮对话前刷新分层 AGENTS.md 与 skills（自动检测工程目录切换）
    reload_workspace_knowledge(host, st);

    FeedEntry user_entry;
    user_entry.kind = FeedEntry::Kind::User;
    user_entry.title = "你";
    user_entry.text = effective_prompt;
    if (!turn_images.empty()) {
        user_entry.text += "\n[附图：";
        for (size_t i = 0; i < turn_images.size(); ++i) {
            if (i > 0) user_entry.text += "、";
            user_entry.text += turn_images[i].label.empty() ? "图片" : turn_images[i].label;
            if (turn_images[i].width > 0 && turn_images[i].height > 0) {
                user_entry.text += " " + std::to_string(turn_images[i].width) + "×" +
                                   std::to_string(turn_images[i].height);
            }
        }
        user_entry.text += "]";
    }
    st.feed.push_back(std::move(user_entry));

    st.running = true;
    st.compacting = false;
    st.hit_max_turns = false;
    st.turn_started_at = std::chrono::steady_clock::now();
    st.anim_tick = 0;
    st.status_text = "正在准备 AI 请求…";
    st.auto_scroll = true;
    st.channel->cancel.store(false);
    st.channel->worker_done.store(false);
    {
        std::lock_guard<std::mutex> lk(st.channel->ui_mtx);
        st.channel->shutting_down = false;
    }

    refresh_panel_header(host);
    if (st.feed_view) alg_widget_invalidate(st.feed_view);
    ensure_poll_timer(host, st);

    const core::IdeAiSettings settings_copy = st.settings;
    const core::AiHostHooks hooks = host.build_agent_hooks(st);
    const std::shared_ptr<AiWorkerChannel> ch = st.channel;

    core::AiAgentCallbacks cbs;
    cbs.on_text_delta = [ch](std::string_view delta) {
        push_ui_event(ch, {PendingUiEvent::Kind::TextDelta, {}, {}, std::string(delta), true});
    };
    cbs.on_reasoning_delta = [ch](std::string_view delta) {
        push_ui_event(ch, {PendingUiEvent::Kind::ReasoningDelta, {}, {}, std::string(delta), true});
    };
    cbs.on_tool_start = [ch](const std::string& call_id, const std::string& tool, const std::string&) {
        push_ui_event(ch, {PendingUiEvent::Kind::ToolStart, call_id, tool, {}, true});
    };
    cbs.on_tool_finish = [ch](const std::string& call_id, const std::string& tool,
                              bool ok, const std::string& result_json) {
        push_ui_event(ch, {PendingUiEvent::Kind::ToolFinish, call_id, tool, result_json, ok});
    };
    cbs.on_status = [ch](std::string_view s) {
        push_ui_event(ch, {PendingUiEvent::Kind::Status, {}, {}, std::string(s), true});
    };
    cbs.on_usage = [ch](const core::AiTokenUsage& step_u,
                        const core::AiTokenUsage& cum_u,
                        int64_t est_ctx) {
        PendingUiEvent ev;
        ev.kind = PendingUiEvent::Kind::Usage;
        ev.step_usage = step_u;
        ev.cumulative_usage = cum_u;
        ev.estimated_context_tokens = est_ctx;
        push_ui_event(ch, std::move(ev));
    };
    cbs.on_complete = [ch](const std::string& final_text) {
        push_ui_event(ch, {PendingUiEvent::Kind::Complete, {}, {}, final_text, true});
    };
    cbs.on_error = [ch](const std::string& err) {
        push_ui_event(ch, {PendingUiEvent::Kind::Error, {}, {}, err, false});
    };

    IdeAiHost* host_ptr = &host;
    st.worker = std::thread([host_ptr, st_ptr, ch, effective_prompt, settings_copy, hooks,
                             cbs = std::move(cbs), turn_images = std::move(turn_images)]() mutable {
        struct WorkerFinishGuard {
            std::shared_ptr<AiWorkerChannel> ch;
            ~WorkerFinishGuard() {
                ch->worker_done.store(true);
                push_ui_event(ch, {PendingUiEvent::Kind::WorkerDone, {}, {}, {}, true});
            }
        } finish_guard{ch};

        try {
            (void)st_ptr->session.run_turn(effective_prompt, settings_copy,
                                           host_ptr->project_doc(), host_ptr->sdk_meta(),
                                           hooks, cbs, &ch->cancel, std::move(turn_images));
        } catch (const std::exception& e) {
            push_ui_event(ch, {PendingUiEvent::Kind::Error, {}, {},
                               std::string("AI 执行异常：") + e.what(), false});
        } catch (...) {
            push_ui_event(ch, {PendingUiEvent::Kind::Error, {}, {},
                               "AI 执行过程中发生未知异常。", false});
        }
    });

    return true;
}

bool compact_history(IdeAiHost& host) {
    AiSubsystem* st_ptr = host.ai_subsystem();
    if (!st_ptr || !st_ptr->mounted) return false;
    auto& st = *st_ptr;
    if (st.running || st.compacting) return false;
    if (st.session.history().size() < 3u) {
        host.show_toast("当前对话轮次较少，暂无需压缩。", 0);
        return false;
    }

    if (st.worker.joinable()) {
        st.worker.join();
    }

    st.running = true;
    st.compacting = true;
    st.turn_started_at = std::chrono::steady_clock::now();
    st.anim_tick = 0;
    st.status_text = "正在安全压缩较早对话历史…";
    st.channel->cancel.store(false);
    st.channel->worker_done.store(false);
    {
        std::lock_guard<std::mutex> lk(st.channel->ui_mtx);
        st.channel->shutting_down = false;
    }
    refresh_panel_header(host);
    if (st.feed_view) alg_widget_invalidate(st.feed_view);
    ensure_poll_timer(host, st);

    const core::IdeAiSettings settings_copy = st.settings;
    const std::shared_ptr<AiWorkerChannel> ch = st.channel;

    st.worker = std::thread([st_ptr, ch, settings_copy]() {
        struct WorkerFinishGuard {
            std::shared_ptr<AiWorkerChannel> ch;
            ~WorkerFinishGuard() {
                ch->worker_done.store(true);
                push_ui_event(ch, {PendingUiEvent::Kind::WorkerDone, {}, {}, {}, true});
            }
        } finish_guard{ch};

        bool ok = false;
        std::string summary;
        try {
            ok = st_ptr->session.compact_history(settings_copy, &summary, &ch->cancel);
        } catch (const std::exception& e) {
            ok = false;
            summary = std::string("压缩历史异常：") + e.what();
        } catch (...) {
            ok = false;
            summary = "压缩历史发生未知异常。";
        }
        PendingUiEvent ev;
        ev.kind = PendingUiEvent::Kind::CompactDone;
        ev.ok = ok;
        ev.text = std::move(summary);
        push_ui_event(ch, std::move(ev));
    });
    return true;
}

void stop_turn(IdeAiHost& host) {
    AiSubsystem* st = host.ai_subsystem();
    if (!st || !st->running) return;
    st->channel->cancel.store(true);
    st->status_text = "正在中止本轮任务…";
    if (st->feed_view) alg_widget_invalidate(st->feed_view);
}

bool undo_last_turn(IdeAiHost& host) {
    AiSubsystem* st_ptr = host.ai_subsystem();
    if (!st_ptr || !st_ptr->mounted) return false;
    auto& st = *st_ptr;
    if (st.running || !st.session.can_undo_last_turn()) return false;
    if (host.is_project_readonly()) {
        host.show_toast("当前工程处于只读或调试锁定状态，暂不可撤销 AI 修改。", 1);
        return false;
    }
    std::string err;
    const core::AiHostHooks hooks = host.build_agent_hooks(st);
    if (!st.session.undo_last_turn(host.project_doc(), hooks, &err)) {
        host.show_toast(err.empty() ? "撤销本轮 AI 修改失败。" : err, 2);
        return false;
    }
    FeedEntry notice;
    notice.kind = FeedEntry::Kind::Notice;
    notice.text = "已撤销 AI 上一轮对工程的全部修改并恢复设计器与代码视图。";
    st.feed.push_back(std::move(notice));
    st.auto_scroll = true;
    refresh_panel_header(host);
    if (st.feed_view) alg_widget_invalidate(st.feed_view);
    host.show_toast("已撤销本轮 AI 修改。", 0);
    return true;
}

void reset_conversation(IdeAiHost& host) {
    AiSubsystem* st_ptr = host.ai_subsystem();
    if (!st_ptr || !st_ptr->mounted) return;
    auto& st = *st_ptr;
    if (st.running) return;
    if (!st.feed.empty()) save_conversation_to_disk(host, st);
    reset_session_ui_fields(st);
    refresh_panel_header(host);
    if (st.feed_view) alg_widget_invalidate(st.feed_view);
}

void reset_for_project_change(IdeAiHost& host) {
    AiSubsystem* st_ptr = host.ai_subsystem();
    if (!st_ptr || !st_ptr->mounted) return;
    auto& st = *st_ptr;
    if (!st.running && !st.feed.empty()) save_conversation_to_disk(host, st);
    stop_poll_timer(host, st);
    st.channel->abort_and_clear_pending();
    if (st.worker.joinable()) {
        st.worker.join();
    }
    {
        std::lock_guard<std::mutex> lk(st.channel->ui_mtx);
        st.channel->shutting_down = false;
        st.channel->sync_tasks.clear();
        st.channel->events.clear();
    }
    st.channel->cancel.store(false);
    st.channel->worker_done.store(true);
    st.running = false;
    st.compacting = false;
    st.mcp_manager.shutdown();
    reset_session_ui_fields(st);
    refresh_panel_header(host);
    restore_latest_project_session(host);
    if (st.feed_view) alg_widget_invalidate(st.feed_view);
}

void pump_ui(IdeAiHost& host) {
    AiSubsystem* st_ptr = host.ai_subsystem();
    if (!st_ptr || !st_ptr->mounted) return;
    auto& st = *st_ptr;
    auto& ch = *st.channel;

    // 1) 执行工作线程同步投递到主线程的全部读写工具任务
    for (;;) {
        std::shared_ptr<UiSyncTask> task;
        {
            std::lock_guard<std::mutex> lk(ch.ui_mtx);
            if (ch.sync_tasks.empty() || ch.shutting_down) break;
            task = std::move(ch.sync_tasks.front());
            ch.sync_tasks.pop_front();
        }
        struct TaskDoneGuard {
            AiWorkerChannel&             ch;
            std::shared_ptr<UiSyncTask>& task;
            ~TaskDoneGuard() {
                {
                    std::lock_guard<std::mutex> lk(ch.ui_mtx);
                    if (task) task->done = true;
                }
                ch.ui_cv.notify_all();
            }
        } done_guard{ch, task};

        if (task && task->fn) {
            if (st.running && host.is_project_readonly()) {
                ch.cancel.store(true);
                std::lock_guard<std::mutex> lk(ch.ui_mtx);
                task->aborted = true;
                task->exception = std::make_exception_ptr(
                    std::runtime_error("工程已进入只读或调试锁定状态，已中止 AI 操作。"));
            } else {
                try {
                    task->fn();
                } catch (...) {
                    std::lock_guard<std::mutex> lk(ch.ui_mtx);
                    task->exception = std::current_exception();
                }
            }
        }
    }

    // 2) 批量消费流式文本/思考/工具/用量状态事件并刷到 UI 状态
    std::deque<PendingUiEvent> batch;
    {
        std::lock_guard<std::mutex> lk(ch.ui_mtx);
        batch.swap(ch.events);
    }

    const auto now_tp = std::chrono::steady_clock::now();
    auto freeze_elapsed = [&](FeedEntry& e) {
        if (e.elapsed_sec == 0 && e.started_at.time_since_epoch().count() > 0) {
            e.elapsed_sec = std::max<int64_t>(
                1, std::chrono::duration_cast<std::chrono::seconds>(now_tp - e.started_at).count());
        }
    };
    auto ensure_streaming_assistant = [&]() -> FeedEntry& {
        if (!st.feed.empty() && st.feed.back().kind == FeedEntry::Kind::Assistant && st.feed.back().running) {
            return st.feed.back();
        }
        FeedEntry e;
        e.kind = FeedEntry::Kind::Assistant;
        e.title = "易镜 AI";
        e.running = true;
        e.started_at = now_tp;
        st.feed.push_back(std::move(e));
        return st.feed.back();
    };

    bool dirty = false;
    bool finished_now = false;
    bool telemetry_changed = false;
    for (auto& ev : batch) {
        if (ev.kind != PendingUiEvent::Kind::Usage) {
            dirty = true;
        }
        switch (ev.kind) {
            case PendingUiEvent::Kind::TextDelta: {
                auto& a = ensure_streaming_assistant();
                if (a.text.empty() && !a.reasoning.empty()) freeze_elapsed(a);
                a.text += ev.text;
                st.auto_scroll = true;
                break;
            }
            case PendingUiEvent::Kind::ReasoningDelta: {
                ensure_streaming_assistant().reasoning += ev.text;
                st.auto_scroll = true;
                break;
            }
            case PendingUiEvent::Kind::ToolStart: {
                if (!st.feed.empty() && st.feed.back().kind == FeedEntry::Kind::Assistant) {
                    freeze_elapsed(st.feed.back());
                    st.feed.back().running = false;
                    if (st.feed.back().text.empty() && st.feed.back().reasoning.empty()) {
                        st.feed.pop_back();
                    }
                }
                FeedEntry t;
                t.kind = FeedEntry::Kind::Tool;
                t.call_id = ev.call_id;
                t.title = ev.tool_name;
                t.running = true;
                t.ok = true;
                t.started_at = now_tp;
                st.feed.push_back(std::move(t));
                st.auto_scroll = true;
                break;
            }
            case PendingUiEvent::Kind::ToolFinish: {
                bool updated = false;
                for (auto it = st.feed.rbegin(); it != st.feed.rend(); ++it) {
                    if (it->kind == FeedEntry::Kind::Tool &&
                        ((!ev.call_id.empty() && it->call_id == ev.call_id) ||
                         (it->running && it->title == ev.tool_name))) {
                        it->running = false;
                        it->ok = ev.ok;
                        freeze_elapsed(*it);
                        it->detail = summarize_tool_result(ev.tool_name, ev.ok, ev.text);
                        updated = true;
                        break;
                    }
                }
                if (!updated) {
                    FeedEntry t;
                    t.kind = FeedEntry::Kind::Tool;
                    t.call_id = ev.call_id;
                    t.title = ev.tool_name;
                    t.running = false;
                    t.ok = ev.ok;
                    t.detail = summarize_tool_result(ev.tool_name, ev.ok, ev.text);
                    st.feed.push_back(std::move(t));
                }
                st.auto_scroll = true;
                break;
            }
            case PendingUiEvent::Kind::Status: {
                st.status_text = std::move(ev.text);
                break;
            }
            case PendingUiEvent::Kind::Usage: {
                st.last_step_usage = ev.step_usage;
                st.cumulative_usage = ev.cumulative_usage;
                st.estimated_context_tokens = ev.estimated_context_tokens;
                telemetry_changed = true;
                break;
            }
            case PendingUiEvent::Kind::CompactDone: {
                st.compacting = false;
                st.estimated_context_tokens = st.session.history().empty()
                    ? 0
                    : st.session.estimate_context_tokens(host.project_doc(), st.settings);
                telemetry_changed = true;
                if (ev.ok) {
                    FeedEntry notice;
                    notice.kind = FeedEntry::Kind::Notice;
                    notice.text = "已安全压缩较早对话历史（保留最近工具调用对完整）：\n" +
                                  utf8_truncate_bytes(ev.text, 220);
                    st.feed.push_back(std::move(notice));
                    st.auto_scroll = true;
                    host.show_toast("已压缩较早对话历史，释放上下文空间。", 0);
                } else {
                    host.show_toast(ev.text.empty() ? "当前历史无需压缩或已取消。" : ev.text, 1);
                }
                break;
            }
            case PendingUiEvent::Kind::Complete: {
                if (!st.feed.empty() && st.feed.back().kind == FeedEntry::Kind::Assistant) {
                    freeze_elapsed(st.feed.back());
                    st.feed.back().running = false;
                    if (st.feed.back().text.empty() && !ev.text.empty()) {
                        st.feed.back().text = ev.text;
                    }
                } else if (!ev.text.empty()) {
                    FeedEntry e;
                    e.kind = FeedEntry::Kind::Assistant;
                    e.title = "易镜 AI";
                    e.text = ev.text;
                    e.running = false;
                    st.feed.push_back(std::move(e));
                }
                st.status_text.clear();
                st.auto_scroll = true;
                break;
            }
            case PendingUiEvent::Kind::Error: {
                if (!st.feed.empty() && st.feed.back().kind == FeedEntry::Kind::Assistant) {
                    freeze_elapsed(st.feed.back());
                    st.feed.back().running = false;
                }
                FeedEntry e;
                e.kind = FeedEntry::Kind::Error;
                e.text = ev.text.empty() ? "AI 请求失败。" : ev.text;
                if (!st.session.history().empty()) {
                    st.hit_max_turns = true;
                }
                st.feed.push_back(std::move(e));
                st.status_text.clear();
                st.auto_scroll = true;
                break;
            }
            case PendingUiEvent::Kind::WorkerDone: {
                finished_now = true;
                break;
            }
        }
    }

    if (telemetry_changed) {
        refresh_telemetry_ui(host);
    }

    if (finished_now || (st.running && ch.worker_done.load())) {
        if (st.worker.joinable()) {
            st.worker.join();
        }
        st.running = false;
        st.compacting = false;
        st.status_text.clear();
        if (!st.session.history().empty()) {
            st.estimated_context_tokens = st.session.estimate_context_tokens(host.project_doc(), st.settings);
        }
        save_conversation_to_disk(host, st);
        if (st.copied_idx < 0) stop_poll_timer(host, st);
        refresh_panel_header(host);
        dirty = true;
    }

    if (st.running) {
        ++st.anim_tick;
        if ((st.anim_tick % 3u) == 0u) dirty = true;
    } else if (st.copied_idx >= 0) {
        if (std::chrono::duration_cast<std::chrono::milliseconds>(now_tp - st.copied_at).count() > 1500) {
            st.copied_idx = -1;
            stop_poll_timer(host, st);
            dirty = true;
        }
    }

    if (dirty && st.feed_view) {
        alg_widget_invalidate(st.feed_view);
    }
}

void shutdown_subsystem(IdeAiHost& host) {
    AiSubsystem* st = host.ai_subsystem();
    if (!st) return;
    stop_poll_timer(host, *st);
    st->channel->abort_and_clear_pending();
    if (st->worker.joinable()) {
        st->worker.join();
    }
    st->running = false;
    st->compacting = false;
    st->mcp_manager.shutdown();
}

} // namespace easycore_ide::ai
