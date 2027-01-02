#include "ai/ai_subsystem.hpp"
#include "dialog_host.h"
#include "theme.h"

#include <atomic>
#include <cstring>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace easycore_ide::ai {

namespace {

// 外部 MCP / CLI 工具配置弹窗 JSON（标准 {"mcpServers": {...}} 格式）
inline constexpr const char* kAiMcpConfigDialogJson = R"JSON({
  "children": [
    {
      "type": "column",
      "class": "dlg-root",
      "children": [
        {
          "type": "label",
          "class": "dlg-hint",
          "wrap": true,
          "style": { "height": "34px" },
          "text": "以内置 AI 为主，按需挂载外部 stdio MCP/CLI 工具服务（兼容标准 mcpServers JSON；亦自动合并工程根目录 mcp.json）"
        },
        {
          "type": "edit_box",
          "id": "mcp_json_edit",
          "class": "dlg-input",
          "style": { "flex": "1" }
        },
        {
          "type": "column",
          "class": "dlg-card",
          "style": { "height": "78px", "padding": "8px 10px", "gap": "2px" },
          "children": [
            { "type": "label", "id": "mcp_status_lbl", "class": "dlg-hint", "text": "粘贴标准 {\"mcpServers\": {...}} 配置后，可点「探测工具」即时验证连通性与可用工具列表。", "wrap": true, "valign": "middle", "style": { "flex": "1" } }
          ]
        },
        { "type": "box", "class": "dlg-sep" },
        {
          "type": "row",
          "class": "dlg-footer-split",
          "children": [
            { "type": "button", "id": "mcp_btn_probe", "class": "dlg-btn", "text": "探测工具", "command": "probe_mcp", "style": { "width": "88px" } },
            { "type": "button", "id": "mcp_btn_sample", "class": "dlg-btn", "text": "填入示例", "command": "sample_mcp", "style": { "width": "88px" } },
            { "type": "box", "style": { "flex": "1" } },
            { "type": "button", "class": "dlg-btn-primary", "text": "确定(&O)", "command": "ok_mcp", "style": { "width": "84px" } },
            { "type": "button", "class": "dlg-btn", "text": "取消(&C)", "command": "cancel_mcp", "style": { "width": "84px" } }
          ]
        }
      ]
    }
  ]
})JSON";

struct McpDlgState {
    IdeAiHost*     host = nullptr;
    DialogSession* sess = nullptr;
    alg_widget     w_edit = 0;
    alg_widget     w_status = 0;
    alg_widget     w_btn_probe = 0;
    std::function<void(std::vector<core::IdeAiMcpServerConfig>)> on_accept;

    std::atomic<bool>                    probe_cancel{false};
    std::atomic<bool>                    probe_running{false};
    std::atomic<bool>                    probe_done{false};
    std::mutex                           probe_mtx;
    std::vector<core::AiMcpServerStatus> probe_results;
    std::thread                          probe_worker;
    alg_timer                            probe_timer = 0;

    void stop_probe() {
        if (probe_timer && host && host->engine()) {
            alg_timer_cancel(host->engine(), probe_timer);
            probe_timer = 0;
        }
        probe_cancel.store(true);
        if (probe_worker.joinable()) probe_worker.join();
        probe_running.store(false);
    }

    void set_status(const std::string& text, int kind) const {
        if (!w_status) return;
        const bool lt = active_light_theme();
        alg_color col = lt ? alg_color{90, 90, 102, 255} : alg_color{166, 166, 174, 255};
        if (kind == 1) col = lt ? alg_color{24, 128, 68, 255} : alg_color{118, 216, 144, 255};
        else if (kind == 2) col = lt ? alg_color{196, 36, 48, 255} : alg_color{244, 139, 168, 255};
        else if (kind == 3) col = lt ? alg_color{86, 73, 176, 255} : alg_color{145, 132, 238, 255};
        alg_widget_set_style_color_all(w_status, ALG_STYLE_TEXT_COLOR, col);
        alg_widget_set_text(w_status, text.c_str());
    }
};

void ALG_CALL poll_mcp_probe_timer_cb(alg_engine engine, alg_timer tid, void* u) {
    try {
        auto* m = static_cast<McpDlgState*>(u);
        if (!m || !m->probe_done.load()) return;
        alg_timer_cancel(engine, tid);
        m->probe_timer = 0;
        if (m->probe_worker.joinable()) m->probe_worker.join();
        m->probe_running.store(false);
        if (m->w_btn_probe) {
            alg_widget_set_enabled(m->w_btn_probe, 1);
            alg_widget_set_text(m->w_btn_probe, "探测工具");
        }
        std::vector<core::AiMcpServerStatus> results;
        {
            std::lock_guard<std::mutex> lk(m->probe_mtx);
            results = std::move(m->probe_results);
        }
        size_t ok_cnt = 0;
        size_t fail_cnt = 0;
        size_t total_tools = 0;
        std::string summary;
        for (const auto& st : results) {
            if (!summary.empty()) summary += " | ";
            if (!st.enabled) {
                summary += st.id + "(已禁用)";
            } else if (st.connected) {
                ++ok_cnt;
                total_tools += st.tool_names.size();
                summary += "✓ " + st.id + "(" + std::to_string(st.tool_names.size()) + "工具)";
            } else {
                ++fail_cnt;
                summary += "✗ " + st.id + ": " + utf8_truncate_bytes(st.error, 64);
            }
        }
        const int kind = fail_cnt > 0 ? 2 : (ok_cnt > 0 ? 1 : 0);
        if (ok_cnt > 0 && fail_cnt == 0) {
            m->set_status("探测成功（共 " + std::to_string(total_tools) + " 个外部工具）：" + summary, kind);
        } else {
            m->set_status(summary.empty() ? "未探测到启用的 MCP 服务。" : summary, kind);
        }
    } catch (...) {
        // 禁止 C++ 异常跨越 C 定时回调边界
    }
}

void start_mcp_probe_async(McpDlgState& mst) {
    if (mst.probe_running.load()) return;
    const char* raw = mst.w_edit ? alg_widget_get_text(mst.w_edit) : "";
    std::vector<core::IdeAiMcpServerConfig> parsed;
    std::string perr;
    if (!core::parse_ai_mcp_servers_json(raw ? raw : "", parsed, &perr)) {
        mst.set_status("✗ " + perr, 2);
        return;
    }
    if (parsed.empty()) {
        mst.set_status("当前未配置任何 MCP 服务。", 0);
        return;
    }
    if (mst.probe_worker.joinable()) mst.probe_worker.join();
    mst.probe_cancel.store(false);
    mst.probe_done.store(false);
    mst.probe_running.store(true);
    if (mst.w_btn_probe) {
        alg_widget_set_enabled(mst.w_btn_probe, 0);
        alg_widget_set_text(mst.w_btn_probe, "探测中…");
    }
    mst.set_status("正在启动并探测 " + std::to_string(parsed.size()) + " 个外部 MCP 服务…", 3);
    const std::string proj_dir = mst.host ? mst.host->project_dir_utf8() : std::string{};
    McpDlgState* mst_ptr = &mst;
    mst.probe_worker = std::thread([mst_ptr, parsed = std::move(parsed), proj_dir]() {
        struct DoneGuard {
            std::atomic<bool>& flag;
            ~DoneGuard() { flag.store(true); }
        } dg{mst_ptr->probe_done};
        auto res = core::AiMcpManager::probe_servers(parsed, proj_dir, &mst_ptr->probe_cancel);
        std::lock_guard<std::mutex> lk(mst_ptr->probe_mtx);
        mst_ptr->probe_results = std::move(res);
    });
    if (mst.host && mst.host->engine() && !mst.probe_timer) {
        mst.probe_timer = alg_timer_start(mst.host->engine(), 40, 40, &poll_mcp_probe_timer_cb, mst_ptr);
    }
}

void fill_sample_mcp_json(McpDlgState& mst) {
    static constexpr const char* kSampleJson =
        "{\n"
        "  \"mcpServers\": {\n"
        "    \"filesystem\": {\n"
        "      \"command\": \"npx\",\n"
        "      \"args\": [\"-y\", \"@modelcontextprotocol/server-filesystem\", \".\"],\n"
        "      \"enabled\": false\n"
        "    }\n"
        "  }\n"
        "}\n";
    if (mst.w_edit) alg_widget_set_text(mst.w_edit, kSampleJson);
    mst.set_status("已填入标准 MCP 示例（默认 enabled:false，按需改好命令与参数后改为 true 即可启用）。", 3);
}

void accept_mcp_config(McpDlgState& mst, DialogSession& sess) {
    const char* raw = mst.w_edit ? alg_widget_get_text(mst.w_edit) : "";
    std::vector<core::IdeAiMcpServerConfig> parsed;
    std::string perr;
    if (!core::parse_ai_mcp_servers_json(raw ? raw : "", parsed, &perr)) {
        mst.set_status("✗ " + perr, 2);
        if (mst.w_edit) algui_edit_box_shake(mst.w_edit);
        return;
    }
    if (mst.on_accept) mst.on_accept(std::move(parsed));
    sess.request_close();
}

} // namespace

void open_mcp_config_dialog_ui(IdeAiHost& host,
                               alg_window owner_win,
                               std::vector<core::IdeAiMcpServerConfig> initial_servers,
                               std::function<void(std::vector<core::IdeAiMcpServerConfig>)> on_accept) {
    auto sess = create_modal_dialog_shell(host.engine(),
                                          owner_win ? owner_win : host.main_window(),
                                          "外部 MCP / CLI 工具配置", 640, 476, false);
    if (!sess) return;

    alg_widget root = alg_window_root(sess->win);
    sess->decl_doc = mount_decl_panel(host.engine(), root, kAiMcpConfigDialogJson, current_theme_css());
    if (!sess->decl_doc.ok()) return;

    auto* mst = new McpDlgState{};
    mst->host = &host;
    mst->sess = sess.get();
    mst->w_edit = sess->find("mcp_json_edit");
    mst->w_status = sess->find("mcp_status_lbl");
    mst->w_btn_probe = sess->find("mcp_btn_probe");
    mst->on_accept = std::move(on_accept);

    if (mst->w_edit) {
        algui_edit_box_set_multiline(mst->w_edit, 1);
        alg_widget_set_font_size(mst->w_edit, 12.0f);
        const std::string initial_json = core::format_ai_mcp_servers_json(initial_servers);
        alg_widget_set_text(mst->w_edit, initial_json.c_str());
    }

    sess->cleanup = [mst]() {
        mst->stop_probe();
        delete mst;
    };

    sess->on_command = [mst](DialogSession& s, const char* cmd, const char*) {
        if (std::strcmp(cmd, "cancel_mcp") == 0) {
            s.request_close();
        } else if (std::strcmp(cmd, "sample_mcp") == 0) {
            fill_sample_mcp_json(*mst);
        } else if (std::strcmp(cmd, "probe_mcp") == 0) {
            start_mcp_probe_async(*mst);
        } else if (std::strcmp(cmd, "ok_mcp") == 0) {
            accept_mcp_config(*mst, s);
        }
    };

    DialogSession* raw_ptr = sess.get();
    alg_decl_bind_commands(
        sess->decl_doc.handle(),
        [](alg_widget, const char* cmd, const char* id, void* u) {
            auto* s = static_cast<DialogSession*>(u);
            if (!s || !cmd) return;
            if (s->on_command) s->on_command(*s, cmd, id ? id : "");
        },
        raw_ptr);

    alg_widget_on_key(
        root,
        [](alg_widget, int32_t key, int32_t, int32_t, int32_t, void* u) -> int32_t {
            auto* s = static_cast<DialogSession*>(u);
            if (!s || s->closing || algui_popup_top() != 0) return 0;
            if (key == ALG_KEY_ESCAPE) {
                s->request_close();
                return 1;
            }
            return 0;
        },
        raw_ptr);

    finalize_and_show_dialog(std::move(sess), true);
}

} // namespace easycore_ide::ai
