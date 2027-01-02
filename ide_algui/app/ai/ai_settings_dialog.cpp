#include "ai/ai_subsystem.hpp"
#include "dialog_host.h"
#include "theme.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <exception>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace easycore_ide::ai {

namespace {

// AI 设置对话框 JSON（多模型预设 + 拉取模型 + 上下文与视觉开关 + 内网/公网 HTTP + 外部 MCP/CLI 工具入口）
inline constexpr const char* kAiSettingsDialogJson = R"JSON({
  "children": [
    {
      "type": "column",
      "class": "dlg-root",
      "children": [
        {
          "type": "label",
          "class": "dlg-hint",
          "text": "管理多个模型预设（顶栏可一键切换且保留对话历史），保存到 settings.json 的 ai 节"
        },
        {
          "type": "column",
          "class": "dlg-card",
          "style": { "height": "426px", "gap": "8px", "padding": "12px" },
          "children": [
            {
              "type": "row",
              "class": "dlg-row",
              "children": [
                { "type": "label", "class": "dlg-label", "text": "模型预设：", "style": { "width": "84px" } },
                { "type": "combo_box", "id": "ai_profile_cb", "class": "dlg-combo", "style": { "flex": "1" } },
                { "type": "button", "id": "ai_btn_prof_add", "class": "dlg-btn-sm", "text": "新增", "command": "prof_add", "style": { "width": "48px" } },
                { "type": "button", "id": "ai_btn_prof_dup", "class": "dlg-btn-sm", "text": "复制", "command": "prof_dup", "style": { "width": "48px" } },
                { "type": "button", "id": "ai_btn_prof_del", "class": "dlg-btn-sm", "text": "删除", "command": "prof_del", "style": { "width": "48px" } }
              ]
            },
            {
              "type": "row",
              "class": "dlg-row",
              "children": [
                { "type": "label", "class": "dlg-label", "text": "预设名称：", "style": { "width": "84px" } },
                { "type": "edit_box", "id": "ai_prof_name", "class": "dlg-input", "style": { "flex": "1" } }
              ]
            },
            {
              "type": "row",
              "class": "dlg-row",
              "children": [
                { "type": "label", "class": "dlg-label", "text": "接口协议：", "style": { "width": "84px" } },
                { "type": "combo_box", "id": "ai_proto", "class": "dlg-combo", "style": { "flex": "1" } }
              ]
            },
            {
              "type": "row",
              "class": "dlg-row",
              "children": [
                { "type": "label", "class": "dlg-label", "text": "Base URL：", "style": { "width": "84px" } },
                { "type": "edit_box", "id": "ai_url", "class": "dlg-input", "style": { "flex": "1" } }
              ]
            },
            {
              "type": "row",
              "class": "dlg-row",
              "children": [
                { "type": "label", "class": "dlg-label", "text": "API Key：", "style": { "width": "84px" } },
                { "type": "edit_box", "id": "ai_key", "class": "dlg-input", "style": { "flex": "1" } }
              ]
            },
            {
              "type": "row",
              "style": { "height": "18px", "align-items": "center" },
              "children": [
                { "type": "box", "style": { "width": "84px" } },
                { "type": "label", "id": "ai_key_hint", "class": "dlg-hint", "text": "留空自动读取环境变量 EASYCORE_AI_API_KEY / OPENAI_API_KEY", "style": { "flex": "1", "height": "18px", "font-size": "11px" } }
              ]
            },
            {
              "type": "row",
              "class": "dlg-row",
              "children": [
                { "type": "label", "class": "dlg-label", "text": "模型名称：", "style": { "width": "84px" } },
                { "type": "combo_box", "id": "ai_model", "class": "dlg-combo", "style": { "flex": "1" } },
                { "type": "button", "id": "ai_btn_fetch_models", "class": "dlg-btn-sm", "text": "拉取模型", "command": "fetch_models", "style": { "width": "76px" } }
              ]
            },
            {
              "type": "row",
              "class": "dlg-row",
              "children": [
                { "type": "label", "class": "dlg-label", "text": "上下文上限：", "style": { "width": "84px" } },
                { "type": "edit_box", "id": "ai_ctx_window", "class": "dlg-input", "style": { "width": "88px" } },
                { "type": "label", "class": "dlg-label", "text": "最大输出：", "style": { "width": "68px" } },
                { "type": "edit_box", "id": "ai_max_tokens", "class": "dlg-input", "style": { "width": "76px" } },
                { "type": "check_box", "id": "ai_vision", "class": "dlg-check", "text": "支持图片(视觉)", "style": { "flex": "1" } }
              ]
            },
            {
              "type": "row",
              "class": "dlg-row",
              "children": [
                { "type": "label", "class": "dlg-label", "text": "思考强度：", "style": { "width": "84px" } },
                { "type": "combo_box", "id": "ai_reasoning_effort", "class": "dlg-combo", "style": { "flex": "1" } }
              ]
            },
            {
              "type": "row",
              "class": "dlg-row",
              "children": [
                { "type": "label", "class": "dlg-label", "text": "最大轮次：", "style": { "width": "84px" } },
                { "type": "edit_box", "id": "ai_max_turns", "class": "dlg-input", "style": { "width": "88px" } },
                { "type": "label", "class": "dlg-hint", "text": "(1~1000)", "style": { "width": "60px" } },
                { "type": "label", "class": "dlg-label", "text": "温度：", "style": { "width": "46px" } },
                { "type": "edit_box", "id": "ai_temp", "class": "dlg-input", "style": { "width": "88px" } },
                { "type": "label", "class": "dlg-hint", "text": "(0.0~2.0)", "style": { "flex": "1" } }
              ]
            },
            {
              "type": "row",
              "style": { "height": "26px", "align-items": "center" },
              "children": [
                { "type": "box", "style": { "width": "84px" } },
                { "type": "check_box", "id": "ai_auto_check", "class": "dlg-check", "text": "改完界面或代码后自动编译检查", "style": { "flex": "1" } }
              ]
            },
            {
              "type": "row",
              "style": { "height": "26px", "align-items": "center" },
              "children": [
                { "type": "box", "style": { "width": "84px" } },
                { "type": "check_box", "id": "ai_allow_http", "class": "dlg-check", "text": "允许公网明文 HTTP（仅自建反代，局域网/本机已默认放行）", "style": { "flex": "1" } }
              ]
            }
          ]
        },
        {
          "type": "column",
          "class": "dlg-card",
          "style": { "flex": "1", "padding": "8px 10px", "gap": "2px" },
          "children": [
            { "type": "label", "id": "ai_test_status", "class": "dlg-hint", "text": "点击「拉取模型」获取远端模型列表，或点击左下角「测试连接」验证接口；支持挂载外部 MCP/CLI 工具。", "wrap": true, "valign": "middle", "style": { "flex": "1" } }
          ]
        },
        { "type": "box", "class": "dlg-sep" },
        {
          "type": "row",
          "class": "dlg-footer-split",
          "children": [
            { "type": "button", "id": "ai_btn_test", "class": "dlg-btn", "text": "测试连接", "command": "test", "style": { "width": "88px" } },
            { "type": "button", "id": "ai_btn_mcp", "class": "dlg-btn", "text": "MCP 工具…", "command": "open_mcp", "style": { "width": "106px" } },
            { "type": "box", "style": { "flex": "1" } },
            { "type": "button", "class": "dlg-btn-primary", "text": "保存(&S)", "command": "ok", "style": { "width": "84px" } },
            { "type": "button", "class": "dlg-btn", "text": "取消(&C)", "command": "cancel", "style": { "width": "84px" } }
          ]
        }
      ]
    }
  ]
})JSON";

const char* proto_id_from_index(int32_t pi) noexcept {
    if (pi == 1) return "anthropic";
    if (pi == 2) return "openai_responses";
    return "openai_compat";
}

int32_t proto_index_from_enum(core::AiProtocol p) noexcept {
    if (p == core::AiProtocol::Anthropic) return 1;
    if (p == core::AiProtocol::OpenAiResponses) return 2;
    return 0;
}

const char* effort_id_from_index(int32_t idx) noexcept {
    switch (idx) {
        case 1: return "off";
        case 2: return "low";
        case 3: return "medium";
        case 4: return "high";
        case 5: return "xhigh";
        default: return "auto";
    }
}

int32_t effort_index_from_str(std::string_view s) noexcept {
    if (s == "off" || s == "none") return 1;
    if (s == "low" || s == "minimal") return 2;
    if (s == "medium" || s == "med") return 3;
    if (s == "high") return 4;
    if (s == "xhigh" || s == "max") return 5;
    return 0;
}

std::string read_combo_text(alg_widget cb) {
    if (!cb) return {};
    char buf[512]{};
    const int32_t n = algui_combo_box_text(cb, buf, static_cast<int32_t>(sizeof(buf)));
    if (n <= 0) return {};
    const size_t safe_n = static_cast<size_t>(
        std::min<int32_t>(n, static_cast<int32_t>(sizeof(buf) - 1)));
    return trim_copy(std::string_view(buf, safe_n));
}

struct SettingsDlgState {
    IdeAiHost*               host = nullptr;
    DialogSession*           sess = nullptr;
    std::vector<std::string> proto_labels{
        "通用流式接口 (/v1/chat/completions · DeepSeek/Qwen/智谱/Ollama)",
        "Anthropic 流式接口 (/v1/messages · Claude)",
        "Responses 流式接口 (/v1/responses · GPT-5/Codex/通用网关)",
    };
    std::vector<std::string> effort_labels{
        "默认（跟随模型自身设置）",
        "关闭思考 (off / none · 最低延迟)",
        "低 (low · 快速推理 / Claude 2K)",
        "中 (medium · 均衡推理 / Claude 8K)",
        "高 (high · 深度推理 / Claude 16K)",
        "极高 (xhigh · 最强推理 / Claude 32K)",
    };
    std::vector<std::string> profile_labels;
    std::vector<std::string> fetched_models;

    core::IdeAiSettings draft_settings;
    size_t              selected_idx = 0;
    bool                syncing_ui = false;
    uint32_t            next_prof_seq = 1;

    // 控件句柄按区块分组
    alg_widget w_profile_cb = 0;
    alg_widget w_btn_prof_del = 0;
    alg_widget w_prof_name = 0;
    alg_widget w_proto = 0;
    alg_widget w_url = 0;
    alg_widget w_key = 0;
    alg_widget w_key_hint = 0;
    alg_widget w_model = 0;
    alg_widget w_btn_fetch_models = 0;
    alg_widget w_ctx_window = 0;
    alg_widget w_max_tokens = 0;
    alg_widget w_vision = 0;
    alg_widget w_reasoning_effort = 0;
    alg_widget w_max_turns = 0;
    alg_widget w_temp = 0;
    alg_widget w_auto_check = 0;
    alg_widget w_allow_http = 0;
    alg_widget w_status = 0;
    alg_widget w_btn_test = 0;
    alg_widget w_btn_mcp = 0;
    std::shared_ptr<bool> alive_flag = std::make_shared<bool>(true);

    // 后台连接测试线程
    std::atomic<bool> test_cancel{false};
    std::atomic<bool> test_running{false};
    std::atomic<bool> test_done{false};
    std::mutex        test_mtx;
    bool              test_ok = false;
    std::string       test_msg;
    std::thread       test_worker;
    alg_timer         test_timer = 0;

    // 后台 /models 拉取线程
    std::atomic<bool>        fetch_cancel{false};
    std::atomic<bool>        fetch_running{false};
    std::atomic<bool>        fetch_done{false};
    std::mutex               fetch_mtx;
    bool                     fetch_ok = false;
    std::string              fetch_err;
    std::vector<std::string> fetch_result;
    std::thread              fetch_worker;
    alg_timer                fetch_timer = 0;

    void stop_test_worker() {
        if (test_timer && host && host->engine()) {
            alg_timer_cancel(host->engine(), test_timer);
            test_timer = 0;
        }
        test_cancel.store(true);
        if (test_worker.joinable()) test_worker.join();
        test_running.store(false);
    }

    void stop_fetch_worker() {
        if (fetch_timer && host && host->engine()) {
            alg_timer_cancel(host->engine(), fetch_timer);
            fetch_timer = 0;
        }
        fetch_cancel.store(true);
        if (fetch_worker.joinable()) fetch_worker.join();
        fetch_running.store(false);
    }

    void stop_all_workers() {
        stop_test_worker();
        stop_fetch_worker();
    }

    void ensure_valid_draft() {
        core::sync_ai_settings_active_fields(draft_settings);
        if (draft_settings.profiles.empty()) {
            core::IdeAiModelProfile p;
            p.id = "default";
            p.name = "默认模型";
            draft_settings.profiles.push_back(std::move(p));
            draft_settings.active_profile_id = "default";
            core::sync_ai_settings_active_fields(draft_settings);
        }
        if (selected_idx >= draft_settings.profiles.size()) {
            selected_idx = 0;
        }
    }

    std::string make_unique_profile_id() {
        for (;;) {
            const std::string cand = "profile-" + std::to_string(next_prof_seq++);
            bool exists = false;
            for (const auto& p : draft_settings.profiles) {
                if (p.id == cand) {
                    exists = true;
                    break;
                }
            }
            if (!exists) return cand;
        }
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

    void refresh_env_key_hint() const {
        if (!w_key_hint) return;
        core::IdeAiSettings probe;
        const int32_t pi = w_proto ? algui_combo_box_selected(w_proto) : 0;
        probe.protocol = proto_id_from_index(pi);
        const bool has_env = !core::resolve_effective_ai_api_key(probe).empty();
        if (has_env) {
            alg_widget_set_text(w_key_hint, "✓ 已检测到环境变量密钥（API Key 留空即可自动使用）");
        } else if (pi == 1) {
            alg_widget_set_text(w_key_hint, "留空自动读取环境变量 EASYCORE_AI_API_KEY / ANTHROPIC_API_KEY");
        } else {
            alg_widget_set_text(w_key_hint, "留空自动读取环境变量 EASYCORE_AI_API_KEY / OPENAI_API_KEY");
        }
    }

    void refresh_mcp_button_label() const {
        if (!w_btn_mcp) return;
        size_t enabled_cnt = 0;
        for (const auto& s : draft_settings.mcp_servers) {
            if (s.enabled && !trim_copy(s.command).empty()) ++enabled_cnt;
        }
        const std::string lbl = enabled_cnt > 0
            ? ("MCP 工具 (" + std::to_string(enabled_cnt) + ")")
            : (draft_settings.mcp_servers.empty() ? std::string("MCP 工具…")
                                                  : ("MCP 工具 (" + std::to_string(draft_settings.mcp_servers.size()) + ")"));
        alg_widget_set_text(w_btn_mcp, lbl.c_str());
    }

    void flush_current_profile_from_ui() {
        ensure_valid_draft();
        auto& p = draft_settings.profiles[selected_idx];

        const char* nm = w_prof_name ? alg_widget_get_text(w_prof_name) : "";
        const int32_t pi = w_proto ? algui_combo_box_selected(w_proto) : 0;
        const char* u = w_url ? alg_widget_get_text(w_url) : "";
        const char* k = w_key ? alg_widget_get_text(w_key) : "";
        const std::string m = read_combo_text(w_model);
        const char* cw = w_ctx_window ? alg_widget_get_text(w_ctx_window) : "128000";
        const char* mx = w_max_tokens ? alg_widget_get_text(w_max_tokens) : "4096";
        const char* mt = w_max_turns ? alg_widget_get_text(w_max_turns) : "32";
        const char* tp = w_temp ? alg_widget_get_text(w_temp) : "0.2";

        p.name = trim_copy(nm ? nm : "");
        p.protocol = proto_id_from_index(pi);
        p.base_url = trim_copy(u ? u : "");
        p.api_key = trim_copy(k ? k : "");
        p.model = m;
        if (p.name.empty()) {
            p.name = !p.model.empty() ? p.model : "默认模型";
        }
        try {
            p.context_window = std::clamp(std::stoi(cw ? cw : "128000"), 4096, 2000000);
        } catch (...) {
            p.context_window = 128000;
        }
        try {
            p.max_tokens = std::clamp(std::stoi(mx ? mx : "4096"), 16, 65536);
        } catch (...) {
            p.max_tokens = 4096;
        }
        p.supports_vision = w_vision ? (algui_check_box_is_checked(w_vision) != 0) : false;
        p.reasoning_effort = effort_id_from_index(
            w_reasoning_effort ? algui_combo_box_selected(w_reasoning_effort) : 0);
        p.allow_insecure_http = w_allow_http ? (algui_check_box_is_checked(w_allow_http) != 0) : false;

        try {
            draft_settings.max_turns = std::clamp(std::stoi(mt ? mt : "32"), 1, 1000);
        } catch (...) {
            draft_settings.max_turns = 32;
        }
        try {
            draft_settings.temperature = std::clamp(std::stod(tp ? tp : "0.2"), 0.0, 2.0);
        } catch (...) {
            draft_settings.temperature = 0.2;
        }
        draft_settings.auto_check = w_auto_check ? (algui_check_box_is_checked(w_auto_check) != 0) : true;

        draft_settings.active_profile_id = p.id;
        core::sync_ai_settings_active_fields(draft_settings);
    }

    void rebuild_profile_combo() {
        ensure_valid_draft();
        profile_labels.clear();
        for (const auto& p : draft_settings.profiles) {
            std::string label = !trim_copy(p.name).empty() ? trim_copy(p.name) : p.id;
            if (!trim_copy(p.model).empty() && trim_copy(p.model) != label) {
                label += " (" + trim_copy(p.model) + ")";
            }
            if (p.supports_vision) label += " [图]";
            profile_labels.push_back(std::move(label));
        }
        if (w_profile_cb) {
            syncing_ui = true;
            const alg_item_model m = make_string_vec_model(&profile_labels);
            algui_combo_box_set_model(w_profile_cb, &m);
            algui_combo_box_set_selected(w_profile_cb, static_cast<int32_t>(selected_idx));
            syncing_ui = false;
        }
        if (w_btn_prof_del) {
            alg_widget_set_enabled(w_btn_prof_del, draft_settings.profiles.size() > 1u ? 1 : 0);
        }
    }

    void load_selected_profile_to_ui() {
        ensure_valid_draft();
        const auto& p = draft_settings.profiles[selected_idx];
        syncing_ui = true;
        if (w_prof_name) alg_widget_set_text(w_prof_name, p.name.c_str());
        if (w_proto) {
            algui_combo_box_set_selected(
                w_proto, proto_index_from_enum(core::parse_ai_protocol(p.protocol)));
        }
        if (w_url) alg_widget_set_text(w_url, p.base_url.c_str());
        if (w_key) alg_widget_set_text(w_key, p.api_key.c_str());
        if (w_model) algui_combo_box_set_text(w_model, p.model.c_str());
        if (w_ctx_window) {
            const std::string s = std::to_string(std::clamp(p.context_window, 4096, 2000000));
            alg_widget_set_text(w_ctx_window, s.c_str());
        }
        if (w_max_tokens) {
            const std::string s = std::to_string(std::clamp(p.max_tokens, 16, 65536));
            alg_widget_set_text(w_max_tokens, s.c_str());
        }
        if (w_vision) {
            algui_check_box_set_checked(w_vision, p.supports_vision ? 1 : 0);
        }
        if (w_reasoning_effort) {
            algui_combo_box_set_selected(w_reasoning_effort, effort_index_from_str(p.reasoning_effort));
        }
        if (w_allow_http) {
            algui_check_box_set_checked(w_allow_http, p.allow_insecure_http ? 1 : 0);
        }
        syncing_ui = false;
        refresh_env_key_hint();
        refresh_mcp_button_label();
    }
};

// ---- Section builders: 拆分原 772 行 open_ai_settings_dialog 为清晰区块 ----

void bind_dialog_widgets(SettingsDlgState& dst, const DialogSession& sess) {
    dst.w_profile_cb = sess.find("ai_profile_cb");
    dst.w_btn_prof_del = sess.find("ai_btn_prof_del");
    dst.w_prof_name = sess.find("ai_prof_name");
    dst.w_proto = sess.find("ai_proto");
    dst.w_url = sess.find("ai_url");
    dst.w_key = sess.find("ai_key");
    dst.w_key_hint = sess.find("ai_key_hint");
    dst.w_model = sess.find("ai_model");
    dst.w_btn_fetch_models = sess.find("ai_btn_fetch_models");
    dst.w_ctx_window = sess.find("ai_ctx_window");
    dst.w_max_tokens = sess.find("ai_max_tokens");
    dst.w_vision = sess.find("ai_vision");
    dst.w_reasoning_effort = sess.find("ai_reasoning_effort");
    dst.w_max_turns = sess.find("ai_max_turns");
    dst.w_temp = sess.find("ai_temp");
    dst.w_auto_check = sess.find("ai_auto_check");
    dst.w_allow_http = sess.find("ai_allow_http");
    dst.w_status = sess.find("ai_test_status");
    dst.w_btn_test = sess.find("ai_btn_test");
    dst.w_btn_mcp = sess.find("ai_btn_mcp");
}

void init_profile_section(SettingsDlgState& dst) {
    if (dst.w_profile_cb) {
        algui_combo_box_on_change(dst.w_profile_cb, [](alg_widget, int32_t id, void* u) {
            auto* d = static_cast<SettingsDlgState*>(u);
            if (!d || d->syncing_ui) return;
            if (id < 0 || static_cast<size_t>(id) >= d->draft_settings.profiles.size()) return;
            d->flush_current_profile_from_ui();
            d->selected_idx = static_cast<size_t>(id);
            d->draft_settings.active_profile_id = d->draft_settings.profiles[d->selected_idx].id;
            core::sync_ai_settings_active_fields(d->draft_settings);
            d->rebuild_profile_combo();
            d->load_selected_profile_to_ui();
        }, &dst);
    }
    if (dst.w_prof_name) {
        algui_edit_box_set_placeholder(dst.w_prof_name, "例如 DeepSeek-V3 / Claude Sonnet / GPT-4o 视觉");
    }
}

void init_endpoint_section(SettingsDlgState& dst) {
    if (dst.w_proto) {
        const alg_item_model m = make_string_vec_model(&dst.proto_labels);
        algui_combo_box_set_model(dst.w_proto, &m);
        algui_combo_box_on_change(dst.w_proto, [](alg_widget, int32_t, void* u) {
            auto* d = static_cast<SettingsDlgState*>(u);
            if (!d || d->syncing_ui) return;
            d->refresh_env_key_hint();
        }, &dst);
    }
    if (dst.w_url) {
        algui_edit_box_set_placeholder(dst.w_url, "https://api.deepseek.com/v1 或 http://192.168.1.x:11434/v1");
    }
    if (dst.w_key) {
        algui_edit_box_set_password(dst.w_key, 1);
        algui_edit_box_set_placeholder(dst.w_key, "留空时自动读取环境变量 EASYCORE_AI_API_KEY");
    }
    if (dst.w_model) {
        algui_combo_box_set_editable(dst.w_model, 1);
        alg_widget_set_style_number(dst.w_model, ALGUI_STYLE_COMBO_POPUP_ITEMS, 10.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(dst.w_model, ALGUI_STYLE_COMBO_POPUP_H, 240.0f, ALG_STYLE_ANY_STATE);
        if (alg_widget ed = algui_combo_box_edit_part(dst.w_model)) {
            algui_edit_box_set_placeholder(ed, "如 deepseek-chat / gpt-5 / qwen-plus / claude-sonnet-4-5");
        }
    }
}

void init_parameters_section(SettingsDlgState& dst) {
    if (dst.w_reasoning_effort) {
        const alg_item_model em = make_string_vec_model(&dst.effort_labels);
        algui_combo_box_set_model(dst.w_reasoning_effort, &em);
    }
    if (dst.w_ctx_window) {
        algui_edit_box_set_placeholder(dst.w_ctx_window, "128000");
    }
    if (dst.w_max_tokens) {
        algui_edit_box_set_placeholder(dst.w_max_tokens, "4096");
    }
    if (dst.w_max_turns) {
        algui_edit_box_set_placeholder(dst.w_max_turns, "32");
        const std::string s = std::to_string(std::clamp(dst.draft_settings.max_turns, 1, 1000));
        alg_widget_set_text(dst.w_max_turns, s.c_str());
    }
    if (dst.w_temp) {
        algui_edit_box_set_placeholder(dst.w_temp, "0.2");
        char buf[32]{};
        std::snprintf(buf, sizeof(buf), "%.2g", std::clamp(dst.draft_settings.temperature, 0.0, 2.0));
        alg_widget_set_text(dst.w_temp, buf);
    }
    if (dst.w_auto_check) {
        algui_check_box_set_checked(dst.w_auto_check, dst.draft_settings.auto_check ? 1 : 0);
    }
}

// ---- Command handlers ----

void handle_open_mcp_command(SettingsDlgState& dst, DialogSession& s) {
    dst.flush_current_profile_from_ui();
    if (!dst.host) return;
    std::weak_ptr<bool> weak_alive = dst.alive_flag;
    SettingsDlgState* dst_ptr = &dst;
    open_mcp_config_dialog_ui(
        *dst.host, s.win, dst.draft_settings.mcp_servers,
        [dst_ptr, weak_alive](std::vector<core::IdeAiMcpServerConfig> updated) {
            auto alive = weak_alive.lock();
            if (!alive || !*alive) return;
            dst_ptr->draft_settings.mcp_servers = std::move(updated);
            dst_ptr->refresh_mcp_button_label();
            dst_ptr->set_status("✓ 已更新外部 MCP 工具配置（共 " +
                                    std::to_string(dst_ptr->draft_settings.mcp_servers.size()) +
                                    " 个服务，点击「保存」写入配置文件）。",
                                1);
        });
}

void handle_profile_add_command(SettingsDlgState& dst) {
    dst.flush_current_profile_from_ui();
    core::IdeAiModelProfile p;
    p.id = dst.make_unique_profile_id();
    p.name = "新模型预设 " + std::to_string(dst.draft_settings.profiles.size() + 1u);
    p.protocol = "openai_compat";
    p.context_window = 128000;
    p.max_tokens = 4096;
    p.supports_vision = false;
    dst.draft_settings.profiles.push_back(std::move(p));
    dst.selected_idx = dst.draft_settings.profiles.size() - 1u;
    dst.draft_settings.active_profile_id = dst.draft_settings.profiles[dst.selected_idx].id;
    core::sync_ai_settings_active_fields(dst.draft_settings);
    dst.rebuild_profile_combo();
    dst.load_selected_profile_to_ui();
    dst.set_status("已新增模型预设，请填写 Base URL、模型名称与参数。", 3);
    if (dst.w_prof_name) alg_widget_set_focus(dst.w_prof_name);
}

void handle_profile_dup_command(SettingsDlgState& dst) {
    dst.flush_current_profile_from_ui();
    core::IdeAiModelProfile copy = dst.draft_settings.profiles[dst.selected_idx];
    copy.id = dst.make_unique_profile_id();
    copy.name = (copy.name.empty() ? std::string("模型预设") : copy.name) + " 副本";
    dst.draft_settings.profiles.push_back(std::move(copy));
    dst.selected_idx = dst.draft_settings.profiles.size() - 1u;
    dst.draft_settings.active_profile_id = dst.draft_settings.profiles[dst.selected_idx].id;
    core::sync_ai_settings_active_fields(dst.draft_settings);
    dst.rebuild_profile_combo();
    dst.load_selected_profile_to_ui();
    dst.set_status("已复制当前模型预设。", 1);
}

void handle_profile_del_command(SettingsDlgState& dst) {
    dst.flush_current_profile_from_ui();
    if (dst.draft_settings.profiles.size() <= 1u) {
        dst.set_status("✗ 至少需保留 1 个模型预设。", 2);
        return;
    }
    dst.draft_settings.profiles.erase(
        dst.draft_settings.profiles.begin() + static_cast<std::ptrdiff_t>(dst.selected_idx));
    if (dst.selected_idx >= dst.draft_settings.profiles.size()) {
        dst.selected_idx = dst.draft_settings.profiles.size() - 1u;
    }
    dst.draft_settings.active_profile_id = dst.draft_settings.profiles[dst.selected_idx].id;
    core::sync_ai_settings_active_fields(dst.draft_settings);
    dst.rebuild_profile_combo();
    dst.load_selected_profile_to_ui();
    dst.set_status("已删除该模型预设（点击「保存」后写入配置文件）。", 0);
}

void ALG_CALL poll_fetch_models_timer_cb(alg_engine engine, alg_timer tid, void* u) {
    try {
        auto* d = static_cast<SettingsDlgState*>(u);
        if (!d || !d->fetch_done.load()) return;
        alg_timer_cancel(engine, tid);
        d->fetch_timer = 0;
        if (d->fetch_worker.joinable()) d->fetch_worker.join();
        d->fetch_running.store(false);

        bool ok = false;
        std::string err;
        std::vector<std::string> models;
        {
            std::lock_guard<std::mutex> lk(d->fetch_mtx);
            ok = d->fetch_ok;
            err = d->fetch_err;
            models = std::move(d->fetch_result);
        }
        if (d->w_btn_fetch_models) {
            alg_widget_set_enabled(d->w_btn_fetch_models, 1);
            alg_widget_set_text(d->w_btn_fetch_models, "拉取模型");
        }
        if (ok && !models.empty()) {
            const std::string prev_text = read_combo_text(d->w_model);
            d->fetched_models = std::move(models);
            if (d->w_model) {
                const alg_item_model mm = make_string_vec_model(&d->fetched_models);
                algui_combo_box_set_model(d->w_model, &mm);
                if (!prev_text.empty()) {
                    algui_combo_box_set_text(d->w_model, prev_text.c_str());
                } else {
                    algui_combo_box_set_text(d->w_model, d->fetched_models.front().c_str());
                }
                algui_combo_box_set_open(d->w_model, 1);
            }
            d->set_status("✓ 已拉取 " + std::to_string(d->fetched_models.size()) +
                              " 个可用模型，请在「模型名称」下拉列表中选择。",
                          1);
        } else {
            d->set_status("✗ " + (err.empty() ? std::string("未获取到可用模型列表。") : err), 2);
        }
    } catch (...) {
        // 禁止 C++ 异常跨越 C 定时回调边界
    }
}

void handle_fetch_models_command(SettingsDlgState& dst) {
    if (dst.fetch_running.load()) return;
    dst.flush_current_profile_from_ui();
    const core::IdeAiSettings draft = dst.draft_settings;
    const auto ep = core::resolve_ai_models_endpoint(
        draft.base_url, core::parse_ai_protocol(draft.protocol), draft.allow_insecure_http);
    if (!ep.valid) {
        dst.set_status("✗ " + ep.error, 2);
        if (dst.w_url) {
            alg_widget_set_focus(dst.w_url);
            algui_edit_box_shake(dst.w_url);
        }
        return;
    }
    if (dst.fetch_worker.joinable()) dst.fetch_worker.join();
    dst.fetch_cancel.store(false);
    dst.fetch_done.store(false);
    dst.fetch_running.store(true);
    if (dst.w_btn_fetch_models) {
        alg_widget_set_enabled(dst.w_btn_fetch_models, 0);
        alg_widget_set_text(dst.w_btn_fetch_models, "拉取中…");
    }
    const std::string show_url =
        !ep.display_url.empty() ? ep.display_url : strip_url_query_and_fragment(ep.full_url);
    dst.set_status("正在从 " + show_url + " 拉取模型列表…", 3);

    SettingsDlgState* dst_ptr = &dst;
    dst.fetch_worker = std::thread([dst_ptr, draft]() {
        struct DoneGuard {
            std::atomic<bool>& flag;
            ~DoneGuard() { flag.store(true); }
        } done_guard{dst_ptr->fetch_done};

        std::vector<std::string> models;
        std::string err;
        bool ok = false;
        try {
            ok = core::fetch_ai_models(draft, models, err, &dst_ptr->fetch_cancel);
        } catch (const std::exception& e) {
            ok = false;
            err = std::string("拉取模型异常：") + e.what();
        } catch (...) {
            ok = false;
            err = "拉取模型发生未知异常。";
        }
        {
            std::lock_guard<std::mutex> lk(dst_ptr->fetch_mtx);
            dst_ptr->fetch_ok = ok;
            dst_ptr->fetch_err = std::move(err);
            dst_ptr->fetch_result = std::move(models);
        }
    });

    if (dst.host && dst.host->engine() && !dst.fetch_timer) {
        dst.fetch_timer = alg_timer_start(dst.host->engine(), 40, 40, &poll_fetch_models_timer_cb, dst_ptr);
    }
}

void ALG_CALL poll_test_connection_timer_cb(alg_engine engine, alg_timer tid, void* u) {
    try {
        auto* d = static_cast<SettingsDlgState*>(u);
        if (!d || !d->test_done.load()) return;
        alg_timer_cancel(engine, tid);
        d->test_timer = 0;
        if (d->test_worker.joinable()) d->test_worker.join();
        d->test_running.store(false);
        bool ok = false;
        std::string msg;
        {
            std::lock_guard<std::mutex> lk(d->test_mtx);
            ok = d->test_ok;
            msg = d->test_msg;
        }
        if (d->w_btn_test) {
            alg_widget_set_enabled(d->w_btn_test, 1);
            alg_widget_set_text(d->w_btn_test, "测试连接");
        }
        d->set_status((ok ? "✓ " : "✗ ") + msg, ok ? 1 : 2);
    } catch (...) {
        // 禁止 C++ 异常跨越 C 定时回调边界
    }
}

void handle_test_connection_command(SettingsDlgState& dst) {
    if (dst.test_running.load()) return;
    dst.flush_current_profile_from_ui();
    const core::IdeAiSettings draft = dst.draft_settings;
    const auto ep = core::resolve_ai_endpoint(
        draft.base_url, core::parse_ai_protocol(draft.protocol), draft.allow_insecure_http);
    if (!ep.valid) {
        dst.set_status("✗ " + ep.error, 2);
        return;
    }
    if (draft.model.empty()) {
        dst.set_status("✗ 请先填写模型名称（例如 deepseek-chat / claude-sonnet-4-5）。", 2);
        return;
    }
    if (dst.test_worker.joinable()) dst.test_worker.join();
    dst.test_cancel.store(false);
    dst.test_done.store(false);
    dst.test_running.store(true);
    if (dst.w_btn_test) {
        alg_widget_set_enabled(dst.w_btn_test, 0);
        alg_widget_set_text(dst.w_btn_test, "测试中…");
    }
    const std::string show_url =
        !ep.display_url.empty() ? ep.display_url : strip_url_query_and_fragment(ep.full_url);
    dst.set_status("正在后台测试连接到 " + show_url + " …", 3);

    SettingsDlgState* dst_ptr = &dst;
    dst.test_worker = std::thread([dst_ptr, draft]() {
        struct DoneGuard {
            std::atomic<bool>& flag;
            ~DoneGuard() { flag.store(true); }
        } done_guard{dst_ptr->test_done};

        bool ok = false;
        std::string msg;
        try {
            ok = core::test_ai_connection(draft, msg, &dst_ptr->test_cancel);
        } catch (const std::exception& e) {
            ok = false;
            msg = std::string("连接测试异常：") + e.what();
        } catch (...) {
            ok = false;
            msg = "连接测试发生未知异常。";
        }
        {
            std::lock_guard<std::mutex> lk(dst_ptr->test_mtx);
            dst_ptr->test_ok = ok;
            dst_ptr->test_msg = std::move(msg);
        }
    });

    if (dst.host && dst.host->engine() && !dst.test_timer) {
        dst.test_timer = alg_timer_start(dst.host->engine(), 40, 40, &poll_test_connection_timer_cb, dst_ptr);
    }
}

void handle_save_command(SettingsDlgState& dst, DialogSession& s) {
    dst.flush_current_profile_from_ui();
    const core::IdeAiSettings draft = dst.draft_settings;
    for (size_t i = 0; i < draft.profiles.size(); ++i) {
        const auto& prof = draft.profiles[i];
        if (!prof.base_url.empty()) {
            const auto ep = core::resolve_ai_endpoint(
                prof.base_url, core::parse_ai_protocol(prof.protocol), prof.allow_insecure_http);
            if (!ep.valid) {
                dst.set_status("✗ 预设「" + prof.name + "」地址无效：" + ep.error, 2);
                if (i == dst.selected_idx && dst.w_url) {
                    alg_widget_set_focus(dst.w_url);
                    algui_edit_box_shake(dst.w_url);
                }
                return;
            }
        }
    }
    std::string save_err;
    if (!core::save_ide_ai_settings(draft, &save_err)) {
        dst.set_status("✗ 保存配置失败：" + save_err, 2);
        return;
    }
    if (dst.host) {
        if (auto* st = dst.host->ai_subsystem()) {
            const bool mcp_changed = st->settings.mcp_servers != draft.mcp_servers;
            st->settings = draft;
            st->settings_loaded = true;
            if (mcp_changed && !st->running) {
                st->mcp_manager.shutdown();
            }
            if (!st->session.history().empty()) {
                st->estimated_context_tokens =
                    st->session.estimate_context_tokens(dst.host->project_doc(), draft);
            }
            if (st->mounted) {
                refresh_panel_header(*dst.host);
            }
        }
        dst.host->show_toast("AI 模型设置已保存。", 0);
    }
    s.request_close();
}

void dispatch_settings_command(SettingsDlgState& dst, DialogSession& s, const char* cmd) {
    if (std::strcmp(cmd, "cancel") == 0) {
        s.request_close();
    } else if (std::strcmp(cmd, "open_mcp") == 0) {
        handle_open_mcp_command(dst, s);
    } else if (std::strcmp(cmd, "prof_add") == 0) {
        handle_profile_add_command(dst);
    } else if (std::strcmp(cmd, "prof_dup") == 0) {
        handle_profile_dup_command(dst);
    } else if (std::strcmp(cmd, "prof_del") == 0) {
        handle_profile_del_command(dst);
    } else if (std::strcmp(cmd, "fetch_models") == 0) {
        handle_fetch_models_command(dst);
    } else if (std::strcmp(cmd, "test") == 0) {
        handle_test_connection_command(dst);
    } else if (std::strcmp(cmd, "ok") == 0) {
        handle_save_command(dst, s);
    }
}

} // namespace

std::unique_ptr<DialogSession> open_settings_dialog_ui(IdeAiHost& host, bool show) {
    auto sess = create_modal_dialog_shell(host.engine(), host.main_window(), "AI 模型设置", 624, 610, false);
    if (!sess) return nullptr;

    alg_widget root = alg_window_root(sess->win);
    sess->decl_doc = mount_decl_panel(host.engine(), root, kAiSettingsDialogJson, current_theme_css());
    if (!sess->decl_doc.ok()) return nullptr;

    auto* dst = new SettingsDlgState{};
    dst->host = &host;
    dst->sess = sess.get();

    bind_dialog_widgets(*dst, *sess);

    const AiSubsystem* st = host.ai_subsystem();
    dst->draft_settings = (st && st->settings_loaded) ? st->settings : core::load_ide_ai_settings();
    dst->ensure_valid_draft();
    dst->selected_idx = 0;
    for (size_t i = 0; i < dst->draft_settings.profiles.size(); ++i) {
        if (dst->draft_settings.profiles[i].id == dst->draft_settings.active_profile_id) {
            dst->selected_idx = i;
            break;
        }
    }

    init_profile_section(*dst);
    init_endpoint_section(*dst);
    init_parameters_section(*dst);

    dst->rebuild_profile_combo();
    dst->load_selected_profile_to_ui();

    sess->cleanup = [dst]() {
        if (dst->alive_flag) *dst->alive_flag = false;
        dst->stop_all_workers();
        delete dst;
    };

    sess->on_command = [dst](DialogSession& s, const char* cmd, const char*) {
        dispatch_settings_command(*dst, s, cmd);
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
            if (key == ALG_KEY_ENTER) {
                alg_widget foc = alg_window_focused_widget(s->win);
                if (foc != 0 && alg_widget_kind_of(foc) == ALG_WIDGET_BUTTON) return 0;
                if (s->on_command) {
                    s->on_command(*s, "ok", "");
                    return 1;
                }
            }
            return 0;
        },
        raw_ptr);

    if (show) {
        finalize_and_show_dialog(std::move(sess), true);
        return nullptr;
    }
    return sess;
}

} // namespace easycore_ide::ai
