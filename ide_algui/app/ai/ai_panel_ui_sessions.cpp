#include "ai/ai_panel_ui_internal.hpp"
#include "platform/ec_platform_cpp.h"

#include <algui/algui_extras.hpp>
#include <yyjson.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace easycore_ide::ai {

namespace {

namespace fs = std::filesystem;

struct AiSavedSessionMeta {
    std::string id;
    std::string title;
    std::string project_path;
    int64_t     updated_ms = 0;
};

int64_t unix_now_ms() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

std::string format_session_time_short(int64_t ms) {
    if (ms <= 0) return {};
    const std::time_t tt = static_cast<std::time_t>(ms / 1000);
    std::tm tm_val{};
#ifdef _WIN32
    localtime_s(&tm_val, &tt);
#else
    localtime_r(&tt, &tm_val);
#endif
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%02d-%02d %02d:%02d",
                  tm_val.tm_mon + 1, tm_val.tm_mday, tm_val.tm_hour, tm_val.tm_min);
    return buf;
}

fs::path resolve_ai_history_dir() {
    const std::string cfg = resolve_ai_config_dir();
    if (cfg.empty()) return {};
    return core::utf8_to_fs_path(cfg) / "ai_history";
}

std::vector<AiSavedSessionMeta> list_ai_saved_sessions() {
    std::vector<AiSavedSessionMeta> out;
    const fs::path dir = resolve_ai_history_dir();
    if (dir.empty()) return out;
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return out;
    for (const auto& ent : fs::directory_iterator(dir, ec)) {
        if (ec) break;
        if (!ent.is_regular_file(ec) || ent.path().extension() != ".json") continue;
        std::ifstream ifs(ent.path(), std::ios::binary);
        if (!ifs) continue;
        std::string raw((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        yyjson_doc* doc = yyjson_read(raw.data(), raw.size(), 0);
        if (!doc) continue;
        yyjson_val* root = yyjson_doc_get_root(doc);
        if (root && yyjson_is_obj(root)) {
            AiSavedSessionMeta m;
            if (auto* v = yyjson_obj_get(root, "id"); v && yyjson_is_str(v)) m.id = yyjson_get_str(v);
            else m.id = core::fs_path_to_utf8(ent.path().stem());
            if (auto* v = yyjson_obj_get(root, "title"); v && yyjson_is_str(v)) m.title = yyjson_get_str(v);
            if (auto* v = yyjson_obj_get(root, "project"); v && yyjson_is_str(v)) m.project_path = yyjson_get_str(v);
            if (auto* v = yyjson_obj_get(root, "updated_ms"); v && yyjson_is_int(v)) m.updated_ms = yyjson_get_sint(v);
            if (!m.id.empty()) out.push_back(std::move(m));
        }
        yyjson_doc_free(doc);
    }
    std::sort(out.begin(), out.end(),
              [](const auto& a, const auto& b) { return a.updated_ms > b.updated_ms; });
    return out;
}

} // namespace

// ---- Shared text / path / formatting helpers ----

std::string strip_url_query_and_fragment(std::string_view url) {
    const size_t pos = url.find_first_of("?#");
    return std::string(pos == std::string_view::npos ? url : url.substr(0, pos));
}

std::string trim_copy(std::string_view sv) {
    while (!sv.empty() &&
           (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n')) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() &&
           (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n')) {
        sv.remove_suffix(1);
    }
    return std::string(sv);
}

std::string utf8_truncate_bytes(std::string_view sv, size_t max_bytes) {
    if (sv.size() <= max_bytes) return std::string(sv);
    size_t n = max_bytes;
    while (n > 0 && (static_cast<unsigned char>(sv[n]) & 0xC0u) == 0x80u) {
        --n;
    }
    return std::string(sv.substr(0, n)) + "…";
}

std::string format_compact_tokens(int64_t n) {
    if (n <= 0) return "0";
    if (n < 1000) return std::to_string(n);
    char buf[32]{};
    if (n < 100000) {
        const double k = static_cast<double>(n) / 1000.0;
        std::snprintf(buf, sizeof(buf), "%.1f", k);
        std::string s(buf);
        if (s.size() >= 2 && s.substr(s.size() - 2) == ".0") s.resize(s.size() - 2);
        return s + "k";
    }
    if (n < 1000000) {
        return std::to_string((n + 500) / 1000) + "k";
    }
    const double m = static_cast<double>(n) / 1000000.0;
    std::snprintf(buf, sizeof(buf), "%.1f", m);
    std::string s(buf);
    if (s.size() >= 2 && s.substr(s.size() - 2) == ".0") s.resize(s.size() - 2);
    return s + "M";
}

std::string summarize_tool_result(std::string_view tool_name, bool ok, std::string_view result_json) {
    yyjson_doc* doc = yyjson_read(result_json.data(), result_json.size(), 0);
    if (!doc) return ok ? "已完成" : "执行失败";
    std::string out;
    yyjson_val* root = yyjson_doc_get_root(doc);
    if (root && yyjson_is_obj(root)) {
        if (!ok) {
            if (yyjson_val* err = yyjson_obj_get(root, "error"); err && yyjson_is_str(err)) {
                out = utf8_truncate_bytes(yyjson_get_str(err), 72);
            } else {
                out = "执行失败";
            }
        } else if (tool_name == "check_project") {
            const uint64_t errs = yyjson_get_uint(yyjson_obj_get(root, "errorCount"));
            const uint64_t warns = yyjson_get_uint(yyjson_obj_get(root, "warningCount"));
            out = std::to_string(errs) + " 错误 · " + std::to_string(warns) + " 警告";
        } else if (tool_name == "update_universal_ui") {
            if (yyjson_val* fn = yyjson_obj_get(root, "formName"); fn && yyjson_is_str(fn)) {
                out = std::string("页面 ") + yyjson_get_str(fn);
            } else {
                out = "界面已更新";
            }
        } else if (tool_name == "edit_assembly") {
            if (yyjson_val* an = yyjson_obj_get(root, "assemblyName"); an && yyjson_is_str(an)) {
                out = std::string(yyjson_get_str(an));
            } else {
                out = "代码已提交";
            }
        } else if (tool_name == "read_skill") {
            if (yyjson_val* nm = yyjson_obj_get(root, "name"); nm && yyjson_is_str(nm)) {
                out = std::string(yyjson_get_str(nm));
            } else {
                out = "已加载技能";
            }
        } else if (tool_name == "get_project_overview") {
            if (yyjson_val* t = yyjson_obj_get(root, "target"); t && yyjson_is_str(t)) {
                out = std::string(yyjson_get_str(t));
            } else {
                out = "已读取工程";
            }
        } else if (tool_name == "capture_designer_preview") {
            const int64_t w = yyjson_get_int(yyjson_obj_get(root, "width"));
            const int64_t h = yyjson_get_int(yyjson_obj_get(root, "height"));
            out = (w > 0 && h > 0) ? (std::to_string(w) + "×" + std::to_string(h)) : "已截图";
        } else if (tool_name == "bind_event") {
            if (yyjson_val* hn = yyjson_obj_get(root, "handlerName"); hn && yyjson_is_str(hn)) {
                out = std::string(yyjson_get_str(hn));
            } else {
                out = "已绑定事件";
            }
        } else if (tool_name.starts_with("mcp__")) {
            if (yyjson_val* ct = yyjson_obj_get(root, "content"); ct && yyjson_is_str(ct) && yyjson_get_len(ct) > 0) {
                std::string snippet(yyjson_get_str(ct), yyjson_get_len(ct));
                for (char& ch : snippet) {
                    if (ch == '\r' || ch == '\n' || ch == '\t') ch = ' ';
                }
                out = utf8_truncate_bytes(trim_copy(snippet), 64);
            } else {
                const uint64_t ic = yyjson_get_uint(yyjson_obj_get(root, "imageCount"));
                out = ic > 0 ? ("MCP 返回 " + std::to_string(ic) + " 张图片") : "MCP 完成";
            }
        } else {
            out = "完成";
        }
    }
    yyjson_doc_free(doc);
    return out.empty() ? (ok ? "完成" : "失败") : out;
}

std::string resolve_ai_config_dir() {
    const fs::path sp = core::utf8_to_fs_path(core::resolve_ide_settings_path());
    return sp.has_parent_path() ? core::fs_path_to_utf8(sp.parent_path()) : std::string{};
}

std::string resolve_ai_install_root() {
    const std::string exe_dir = ec::platform::executable_dir();
    if (exe_dir.empty()) return {};
    std::error_code ec;
    fs::path cur = core::utf8_to_fs_path(exe_dir);
    for (int i = 0; i < 5 && !cur.empty(); ++i) {
        if (fs::is_regular_file(cur / "ai" / "AGENTS.md", ec) ||
            fs::is_directory(cur / "ai" / "skills", ec) ||
            fs::is_regular_file(cur / "tools" / "ai" / "AGENTS.md", ec) ||
            fs::is_directory(cur / "tools" / "ai" / "skills", ec)) {
            return core::fs_path_to_utf8(cur);
        }
        if (!cur.has_parent_path() || cur == cur.parent_path()) break;
        cur = cur.parent_path();
    }
    return exe_dir;
}

// ---- Conversation history persistence & popup ----

void save_conversation_to_disk(const IdeAiHost& host, AiSubsystem& st) {
    if (st.feed.empty()) return;
    const fs::path dir = resolve_ai_history_dir();
    if (dir.empty()) return;
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (ec) return;

    const int64_t now_ms = unix_now_ms();
    if (st.active_session_id.empty()) {
        st.active_session_id = std::to_string(now_ms);
    }

    std::string title = "未命名对话";
    for (const auto& f : st.feed) {
        if (f.kind == FeedEntry::Kind::User && !f.text.empty()) {
            std::string t = trim_copy(f.text);
            for (char& ch : t) {
                if (ch == '\r' || ch == '\n' || ch == '\t') ch = ' ';
            }
            title = utf8_truncate_bytes(t, 42);
            break;
        }
    }

    yyjson_mut_doc* doc = yyjson_mut_doc_new(nullptr);
    if (!doc) return;
    yyjson_mut_val* root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);

    const std::string proj_path = host.project_path_utf8();
    yyjson_mut_obj_add_strcpy(doc, root, "id", st.active_session_id.c_str());
    yyjson_mut_obj_add_strcpy(doc, root, "title", title.c_str());
    yyjson_mut_obj_add_strcpy(doc, root, "project", proj_path.c_str());
    yyjson_mut_obj_add_int(doc, root, "updated_ms", now_ms);

    yyjson_mut_val* jfeed = yyjson_mut_arr(doc);
    for (const auto& f : st.feed) {
        yyjson_mut_val* item = yyjson_mut_obj(doc);
        yyjson_mut_obj_add_int(doc, item, "kind", static_cast<int>(f.kind));
        yyjson_mut_obj_add_strcpy(doc, item, "title", f.title.c_str());
        yyjson_mut_obj_add_strcpy(doc, item, "text", f.text.c_str());
        if (!f.reasoning.empty()) {
            yyjson_mut_obj_add_strcpy(doc, item, "reasoning", f.reasoning.c_str());
        }
        if (!f.detail.empty()) {
            yyjson_mut_obj_add_strcpy(doc, item, "detail", f.detail.c_str());
        }
        yyjson_mut_obj_add_bool(doc, item, "ok", f.ok);
        if (f.elapsed_sec > 0) {
            yyjson_mut_obj_add_int(doc, item, "elapsed_sec", f.elapsed_sec);
        }
        yyjson_mut_arr_append(jfeed, item);
    }
    yyjson_mut_obj_add_val(doc, root, "feed", jfeed);

    yyjson_mut_val* jhist = yyjson_mut_arr(doc);
    for (const auto& m : st.session.history()) {
        yyjson_mut_val* item = yyjson_mut_obj(doc);
        yyjson_mut_obj_add_int(doc, item, "role", static_cast<int>(m.role));
        yyjson_mut_obj_add_strcpy(doc, item, "content", m.content.c_str());
        if (!m.reasoning_content.empty()) {
            yyjson_mut_obj_add_strcpy(doc, item, "reasoning", m.reasoning_content.c_str());
        }
        if (!m.tool_call_id.empty()) {
            yyjson_mut_obj_add_strcpy(doc, item, "tool_call_id", m.tool_call_id.c_str());
        }
        if (!m.tool_name.empty()) {
            yyjson_mut_obj_add_strcpy(doc, item, "tool_name", m.tool_name.c_str());
        }
        if (!m.tool_calls.empty()) {
            yyjson_mut_val* jtc = yyjson_mut_arr(doc);
            for (const auto& tc : m.tool_calls) {
                yyjson_mut_val* obj = yyjson_mut_obj(doc);
                yyjson_mut_obj_add_strcpy(doc, obj, "id", tc.id.c_str());
                yyjson_mut_obj_add_strcpy(doc, obj, "name", tc.name.c_str());
                yyjson_mut_obj_add_strcpy(doc, obj, "args", tc.arguments_json.c_str());
                yyjson_mut_arr_append(jtc, obj);
            }
            yyjson_mut_obj_add_val(doc, item, "tool_calls", jtc);
        }
        yyjson_mut_arr_append(jhist, item);
    }
    yyjson_mut_obj_add_val(doc, root, "history", jhist);

    size_t len = 0;
    char* json = yyjson_mut_write(doc, 0, &len);
    yyjson_mut_doc_free(doc);
    if (!json) return;

    const fs::path dst = dir / (st.active_session_id + ".json");
    {
        std::ofstream ofs(dst, std::ios::binary | std::ios::trunc);
        if (ofs) ofs.write(json, static_cast<std::streamsize>(len));
    }
    std::free(json);

    // 最多保留最近 30 条记录，超出的按修改时间清理旧文件
    std::vector<std::pair<fs::file_time_type, fs::path>> files;
    for (const auto& ent : fs::directory_iterator(dir, ec)) {
        if (ec) break;
        if (!ent.is_regular_file(ec) || ent.path().extension() != ".json") continue;
        const auto mt = ent.last_write_time(ec);
        if (!ec) files.push_back({mt, ent.path()});
    }
    if (files.size() > 30u) {
        std::sort(files.begin(), files.end(),
                  [](const auto& a, const auto& b) { return a.first > b.first; });
        for (size_t i = 30u; i < files.size(); ++i) {
            fs::remove(files[i].second, ec);
        }
    }
}

bool load_conversation_from_disk(IdeAiHost& host, const std::string& session_id) {
    AiSubsystem* st_ptr = host.ai_subsystem();
    if (!st_ptr || st_ptr->running || session_id.empty()) return false;
    const fs::path dir = resolve_ai_history_dir();
    if (dir.empty()) return false;
    const fs::path p = dir / (session_id + ".json");
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs) return false;
    std::string raw((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    yyjson_doc* doc = yyjson_read(raw.data(), raw.size(), 0);
    if (!doc) return false;

    yyjson_val* root = yyjson_doc_get_root(doc);
    if (!root || !yyjson_is_obj(root)) {
        yyjson_doc_free(doc);
        return false;
    }

    std::vector<FeedEntry> feed;
    if (yyjson_val* jfeed = yyjson_obj_get(root, "feed"); jfeed && yyjson_is_arr(jfeed)) {
        size_t idx = 0, max = 0;
        yyjson_val* item = nullptr;
        yyjson_arr_foreach(jfeed, idx, max, item) {
            if (!yyjson_is_obj(item)) continue;
            FeedEntry e;
            const int k = yyjson_get_int(yyjson_obj_get(item, "kind"));
            if (k >= 0 && k <= 4) e.kind = static_cast<FeedEntry::Kind>(k);
            if (auto* v = yyjson_obj_get(item, "title"); v && yyjson_is_str(v)) e.title = yyjson_get_str(v);
            if (auto* v = yyjson_obj_get(item, "text"); v && yyjson_is_str(v)) e.text = yyjson_get_str(v);
            if (auto* v = yyjson_obj_get(item, "reasoning"); v && yyjson_is_str(v)) e.reasoning = yyjson_get_str(v);
            if (auto* v = yyjson_obj_get(item, "detail"); v && yyjson_is_str(v)) e.detail = yyjson_get_str(v);
            if (auto* v = yyjson_obj_get(item, "ok"); v && yyjson_is_bool(v)) e.ok = yyjson_get_bool(v);
            if (auto* v = yyjson_obj_get(item, "elapsed_sec"); v && yyjson_is_int(v)) e.elapsed_sec = yyjson_get_sint(v);
            e.running = false;
            e.reasoning_expanded = false;
            feed.push_back(std::move(e));
        }
    }

    std::vector<core::AiChatMessage> hist;
    if (yyjson_val* jhist = yyjson_obj_get(root, "history"); jhist && yyjson_is_arr(jhist)) {
        size_t idx = 0, max = 0;
        yyjson_val* item = nullptr;
        yyjson_arr_foreach(jhist, idx, max, item) {
            if (!yyjson_is_obj(item)) continue;
            core::AiChatMessage m;
            const int r = yyjson_get_int(yyjson_obj_get(item, "role"));
            if (r >= 0 && r <= 3) m.role = static_cast<core::AiMessageRole>(r);
            if (auto* v = yyjson_obj_get(item, "content"); v && yyjson_is_str(v)) m.content = yyjson_get_str(v);
            if (auto* v = yyjson_obj_get(item, "reasoning"); v && yyjson_is_str(v)) m.reasoning_content = yyjson_get_str(v);
            if (auto* v = yyjson_obj_get(item, "tool_call_id"); v && yyjson_is_str(v)) m.tool_call_id = yyjson_get_str(v);
            if (auto* v = yyjson_obj_get(item, "tool_name"); v && yyjson_is_str(v)) m.tool_name = yyjson_get_str(v);
            if (yyjson_val* jtc = yyjson_obj_get(item, "tool_calls"); jtc && yyjson_is_arr(jtc)) {
                size_t ti = 0, tmax = 0;
                yyjson_val* tc = nullptr;
                yyjson_arr_foreach(jtc, ti, tmax, tc) {
                    if (!yyjson_is_obj(tc)) continue;
                    core::AiToolCall c;
                    if (auto* v = yyjson_obj_get(tc, "id"); v && yyjson_is_str(v)) c.id = yyjson_get_str(v);
                    if (auto* v = yyjson_obj_get(tc, "name"); v && yyjson_is_str(v)) c.name = yyjson_get_str(v);
                    if (auto* v = yyjson_obj_get(tc, "args"); v && yyjson_is_str(v)) c.arguments_json = yyjson_get_str(v);
                    m.tool_calls.push_back(std::move(c));
                }
            }
            hist.push_back(std::move(m));
        }
    }
    yyjson_doc_free(doc);

    auto& st = *st_ptr;
    st.session.restore_history(std::move(hist));
    st.feed = std::move(feed);
    st.expanded_step_groups.clear();
    st.pending_images.clear();
    st.last_step_usage = {};
    st.cumulative_usage = {};
    st.estimated_context_tokens = st.session.history().empty()
        ? 0
        : st.session.estimate_context_tokens(host.project_doc(), st.settings);
    st.active_session_id = session_id;
    st.hit_max_turns = false;
    st.status_text.clear();
    st.scroll_y = 0.0f;
    st.max_scroll_y = 0.0f;
    st.auto_scroll = true;
    refresh_panel_header(host);
    if (st.feed_view) alg_widget_invalidate(st.feed_view);
    return true;
}

void restore_latest_project_session(IdeAiHost& host) {
    AiSubsystem* st = host.ai_subsystem();
    const std::string proj_path = host.project_path_utf8();
    if (!st || st->running || proj_path.empty()) return;
    const auto all = list_ai_saved_sessions();
    for (const auto& s : all) {
        if (s.project_path == proj_path) {
            (void)load_conversation_from_disk(host, s.id);
            return;
        }
    }
}

void show_history_popup(IdeAiHost& host) {
    AiSubsystem* st_ptr = host.ai_subsystem();
    if (!st_ptr || st_ptr->running) return;
    auto& st = *st_ptr;
    alg_widget m = host.prepare_context_menu();
    if (!m) return;

    const auto all = list_ai_saved_sessions();
    if (all.empty()) {
        host.add_context_menu_item(-1, "暂无历史对话记录", "", ALGUI_MENU_ITEM_DISABLED, {});
    } else {
        const std::string cur_proj = host.project_path_utf8();
        // 当前工程的对话放前面
        std::vector<AiSavedSessionMeta> ordered;
        for (const auto& s : all) {
            if (!cur_proj.empty() && s.project_path == cur_proj) {
                ordered.push_back(s);
            }
        }
        for (const auto& s : all) {
            if (cur_proj.empty() || s.project_path != cur_proj) {
                ordered.push_back(s);
            }
        }
        const size_t limit = std::min<size_t>(ordered.size(), 15u);
        for (size_t i = 0; i < limit; ++i) {
            const auto& s = ordered[i];
            std::string label = (s.id == st.active_session_id ? "✓ " : "   ") + s.title;
            const std::string tstr = format_session_time_short(s.updated_ms);
            const std::string sid = s.id;
            host.add_context_menu_item(-1, label.c_str(), tstr.c_str(), 0, [&host, sid]() {
                (void)load_conversation_from_disk(host, sid);
            });
        }
        algui_menu_add_separator(m, -1);
        if (!st.active_session_id.empty()) {
            const std::string cur_id = st.active_session_id;
            host.add_context_menu_item(-1, "删除当前对话记录", "", 0, [&host, cur_id]() {
                const fs::path dir = resolve_ai_history_dir();
                if (!dir.empty()) {
                    std::error_code ec;
                    fs::remove(dir / (cur_id + ".json"), ec);
                }
                reset_conversation(host);
            });
        }
        host.add_context_menu_item(-1, "清空全部历史记录", "", 0, [&host]() {
            const fs::path dir = resolve_ai_history_dir();
            if (!dir.empty()) {
                std::error_code ec;
                for (const auto& ent : fs::directory_iterator(dir, ec)) {
                    if (ec) break;
                    if (ent.path().extension() == ".json") fs::remove(ent.path(), ec);
                }
            }
            if (auto* sub = host.ai_subsystem()) sub->active_session_id.clear();
            host.show_toast("已清空 AI 历史对话记录", 0);
        });
    }

    alg_rect br = st.btn_history ? alg_widget_get_bounds(st.btn_history) : alg_rect{40.0f, 80.0f, 0.0f, 0.0f};
    (void)algui_menu_popup(m, br.x, br.y + br.h + 2.0f);
}

void refresh_telemetry_ui(IdeAiHost& host) {
    AiSubsystem* st_ptr = host.ai_subsystem();
    if (!st_ptr) return;
    auto& st = *st_ptr;
    const bool lt = host.is_light_theme();

    const auto* prof = core::active_ai_profile(st.settings);
    const int64_t ctx_limit = prof ? std::clamp<int64_t>(prof->context_window, 4096, 2000000) : 128000;
    const int64_t ctx_used = std::max<int64_t>(0, st.estimated_context_tokens);
    const int pct = std::clamp<int>(
        static_cast<int>(std::lround(100.0 * static_cast<double>(ctx_used) / static_cast<double>(ctx_limit))),
        0, 999);

    std::string text;
    if (st.last_step_usage.tokens_per_sec > 0.05) {
        char spd[32]{};
        std::snprintf(spd, sizeof(spd), "%.1f tok/s", st.last_step_usage.tokens_per_sec);
        text += spd;
    }
    if (st.cumulative_usage.prompt_tokens > 0 || st.cumulative_usage.completion_tokens > 0) {
        if (!text.empty()) text += " · ";
        text += "↑" + format_compact_tokens(st.cumulative_usage.prompt_tokens) +
                " ↓" + format_compact_tokens(st.cumulative_usage.completion_tokens);
    }
    if (!text.empty()) text += " · ";
    text += "上下文 " + format_compact_tokens(ctx_used) + "/" +
            format_compact_tokens(ctx_limit) + " (" + std::to_string(pct) + "%)";

    if (st.telemetry_lbl) {
        alg_widget_set_text(st.telemetry_lbl, text.c_str());
        alg_color col = lt ? alg_color{104, 104, 118, 255} : alg_color{148, 148, 158, 255};
        if (pct >= 95) {
            col = lt ? alg_color{196, 36, 48, 255} : alg_color{244, 139, 168, 255};
        } else if (pct >= 80) {
            col = lt ? alg_color{162, 98, 10, 255} : alg_color{244, 202, 118, 255};
        }
        alg_widget_set_style_color_all(st.telemetry_lbl, ALG_STYLE_TEXT_COLOR, col);

        std::string tip = "上下文估算：" + std::to_string(ctx_used) + " / " + std::to_string(ctx_limit) +
                          " tokens (" + std::to_string(pct) + "%)";
        if (st.cumulative_usage.total_tokens > 0 || st.cumulative_usage.prompt_tokens > 0) {
            tip += "\n累计输入：" + std::to_string(st.cumulative_usage.prompt_tokens) +
                   " · 输出：" + std::to_string(st.cumulative_usage.completion_tokens);
            if (st.cumulative_usage.cached_tokens > 0) {
                tip += " · 缓存命中：" + std::to_string(st.cumulative_usage.cached_tokens);
            }
        }
        if (st.last_step_usage.ttft_ms > 0.5) {
            char buf[64]{};
            std::snprintf(buf, sizeof(buf), "\n最近首字延迟(TTFT)：%.0f ms · 速率：%.1f tok/s",
                          st.last_step_usage.ttft_ms, st.last_step_usage.tokens_per_sec);
            tip += buf;
        }
        tip += "\n超过 80% 时将自动安全压缩较早历史（不拆分工具调用对）。";
        algui_tooltip_attach(st.telemetry_lbl, tip.c_str());
    }

    if (st.btn_compact) {
        const bool can_compact = !st.running && !st.compacting && st.session.history().size() >= 3u;
        alg_widget_set_enabled(st.btn_compact, can_compact ? 1 : 0);
        alg_widget_set_text(st.btn_compact, st.compacting ? "压缩中" : "压缩");
    }
}

} // namespace easycore_ide::ai
