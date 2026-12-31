#include "ide_ai_panel.hpp"
#include "ide_app.hpp"
#include "ide_core/ide_ai_mcp.hpp"
#include "ide_core/ide_module_catalog.hpp"
#include "ide_core/ide_universal_symbols.hpp"
#include "ide_universal_designer.hpp"

#include "eobjparse/universal_controls.hpp"
#include <yyjson.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <exception>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <wincodec.h>
#include <process.h>
#else
#include <unistd.h>
#endif

namespace easycore_ide {

namespace {

namespace fs = std::filesystem;

constexpr uint32_t kAiFeedMagic = 0x45434149u; // 'ECAI'

struct AiFeedWidgetState {
    uint32_t magic = 0;
    IdeApp*  app = nullptr;
};

struct FeedEntry {
    enum class Kind : uint8_t {
        User = 0,
        Assistant = 1,
        Tool = 2,
        Error = 3,
        Notice = 4,
    };
    Kind        kind = Kind::Assistant;
    std::string call_id;
    std::string title;     // 工具名或角色标签
    std::string text;      // 主正文
    std::string reasoning; // 可选思考摘要
    std::string detail;    // 工具紧凑结果摘要
    bool        running = false;
    bool        ok = true;
    bool        reasoning_expanded = false;
    std::chrono::steady_clock::time_point started_at{};
    int64_t     elapsed_sec = 0;
};

struct PendingUiEvent {
    enum class Kind : uint8_t {
        TextDelta = 0,
        ReasoningDelta = 1,
        ToolStart = 2,
        ToolFinish = 3,
        Status = 4,
        Complete = 5,
        Error = 6,
        WorkerDone = 7,
        Usage = 8,
        CompactDone = 9,
    };
    Kind               kind = Kind::Status;
    std::string        call_id;
    std::string        tool_name;
    std::string        text;
    bool               ok = true;
    core::AiTokenUsage step_usage{};
    core::AiTokenUsage cumulative_usage{};
    int64_t            estimated_context_tokens = 0;
};

struct UiSyncTask {
    std::function<void()> fn;
    bool                  done = false;
    bool                  aborted = false;
    std::exception_ptr    exception;
};

uint64_t current_process_id() noexcept {
#ifdef _WIN32
    return static_cast<uint64_t>(_getpid());
#else
    return static_cast<uint64_t>(getpid());
#endif
}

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

void style_ai_compact_btn(alg_widget btn, bool lt, bool primary = false, bool danger = false) {
    if (!btn) return;
    alg_color bg{}, hbg{}, pbg{}, fg{}, bd{}, dis_bg{}, dis_fg{}, dis_bd{};
    if (danger) {
        bg  = lt ? alg_color{214, 56, 68, 255}  : alg_color{204, 68, 82, 255};
        hbg = lt ? alg_color{194, 42, 54, 255}  : alg_color{224, 82, 96, 255};
        pbg = lt ? alg_color{170, 32, 44, 255}  : alg_color{180, 52, 66, 255};
        fg  = {255, 255, 255, 255};
        bd  = {0, 0, 0, 0};
    } else if (primary) {
        bg  = lt ? alg_color{86, 73, 176, 255}  : alg_color{113, 96, 232, 255};
        hbg = lt ? alg_color{100, 87, 191, 255} : alg_color{130, 115, 238, 255};
        pbg = lt ? alg_color{67, 55, 148, 255}  : alg_color{93, 77, 214, 255};
        fg  = {255, 255, 255, 255};
        bd  = lt ? alg_color{73, 61, 158, 255}  : alg_color{145, 132, 238, 255};
    } else {
        bg  = lt ? alg_color{255, 255, 255, 255} : alg_color{48, 48, 52, 255};
        hbg = lt ? alg_color{239, 239, 246, 255} : alg_color{59, 59, 65, 255};
        pbg = lt ? alg_color{226, 226, 236, 255} : alg_color{40, 40, 44, 255};
        fg  = lt ? alg_color{30, 30, 36, 255}    : alg_color{228, 228, 230, 255};
        bd  = lt ? alg_color{198, 198, 208, 255} : alg_color{70, 70, 77, 255};
    }
    dis_bg = lt ? alg_color{239, 239, 243, 255} : alg_color{40, 40, 43, 255};
    dis_fg = lt ? alg_color{154, 154, 166, 255} : alg_color{112, 112, 120, 255};
    dis_bd = lt ? alg_color{220, 220, 228, 255} : alg_color{54, 54, 59, 255};

    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, bg, ALG_STATE_NORMAL);
    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, hbg, ALG_STATE_HOVER);
    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, pbg, ALG_STATE_PRESSED);
    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, dis_bg, ALG_STATE_DISABLED);
    alg_widget_set_style_color(btn, ALG_STYLE_TEXT_COLOR, fg, ALG_STATE_NORMAL);
    alg_widget_set_style_color(btn, ALG_STYLE_TEXT_COLOR, fg, ALG_STATE_HOVER);
    alg_widget_set_style_color(btn, ALG_STYLE_TEXT_COLOR, fg, ALG_STATE_PRESSED);
    alg_widget_set_style_color(btn, ALG_STYLE_TEXT_COLOR, dis_fg, ALG_STATE_DISABLED);
    alg_widget_set_style_color(btn, ALG_STYLE_BORDER_COLOR, bd, ALG_STATE_NORMAL);
    alg_widget_set_style_color(btn, ALG_STYLE_BORDER_COLOR, bd, ALG_STATE_HOVER);
    alg_widget_set_style_color(btn, ALG_STYLE_BORDER_COLOR, bd, ALG_STATE_PRESSED);
    alg_widget_set_style_color(btn, ALG_STYLE_BORDER_COLOR, dis_bd, ALG_STATE_DISABLED);
    alg_widget_set_style_number(btn, ALG_STYLE_BORDER_WIDTH, danger ? 0.0f : 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn, ALG_STYLE_PADDING_X, 4.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn, ALG_STYLE_PADDING_Y, 0.0f, ALG_STYLE_ANY_STATE);
}

void style_ai_input_edit(alg_widget ed, bool lt) {
    if (!ed) return;
    alg_widget_set_style_color_all(ed, ALG_STYLE_BACKGROUND,
                                   lt ? alg_color{255, 255, 255, 255} : alg_color{44, 44, 48, 255});
    alg_widget_set_style_color(ed, ALG_STYLE_BORDER_COLOR,
                               lt ? alg_color{204, 206, 218, 255} : alg_color{62, 62, 70, 255}, ALG_STATE_NORMAL);
    alg_widget_set_style_color(ed, ALG_STYLE_BORDER_COLOR,
                               lt ? alg_color{166, 168, 184, 255} : alg_color{86, 86, 98, 255}, ALG_STATE_HOVER);
    alg_widget_set_style_color(ed, ALG_STYLE_BORDER_COLOR,
                               lt ? alg_color{86, 73, 176, 255} : alg_color{145, 132, 238, 255}, ALG_STATE_FOCUSED);
    alg_widget_set_style_color_all(ed, ALG_STYLE_TEXT_COLOR,
                                   lt ? alg_color{30, 30, 36, 255} : alg_color{228, 228, 230, 255});
    alg_widget_set_style_color_all(ed, ALGUI_STYLE_PLACEHOLDER_COLOR,
                                   lt ? alg_color{134, 134, 148, 255} : alg_color{124, 124, 132, 255});
    alg_widget_set_style_color_all(ed, ALGUI_STYLE_CARET_COLOR,
                                   lt ? alg_color{86, 73, 176, 255} : alg_color{145, 132, 238, 255});
    alg_widget_set_style_color_all(ed, ALGUI_STYLE_SELECTION_COLOR,
                                   lt ? alg_color{232, 229, 247, 255} : alg_color{59, 51, 96, 255});
    alg_widget_set_style_number(ed, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ed, ALG_STYLE_BORDER_RADIUS, 6.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ed, ALG_STYLE_PADDING_X, 8.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ed, ALG_STYLE_PADDING_Y, 6.0f, ALG_STYLE_ANY_STATE);
}

void style_ai_model_combo(alg_widget cb, bool lt, bool configured) {
    if (!cb) return;
    const alg_color bg = lt ? alg_color{255, 255, 255, 255} : alg_color{46, 46, 51, 255};
    const alg_color hbg = lt ? alg_color{244, 244, 250, 255} : alg_color{56, 56, 64, 255};
    const alg_color pbg = lt ? alg_color{235, 233, 248, 255} : alg_color{60, 56, 82, 255};
    const alg_color fbg = lt ? alg_color{250, 250, 255, 255} : alg_color{52, 52, 60, 255};
    const alg_color dis_bg = lt ? alg_color{239, 239, 244, 255} : alg_color{40, 40, 44, 255};
    const alg_color bd = lt ? alg_color{198, 198, 210, 255} : alg_color{68, 68, 76, 255};
    const alg_color hbd = lt ? alg_color{150, 146, 196, 255} : alg_color{104, 98, 152, 255};
    const alg_color fbd = lt ? alg_color{86, 73, 176, 255} : alg_color{145, 132, 238, 255};
    const alg_color fg = configured
        ? (lt ? alg_color{30, 30, 38, 255} : alg_color{228, 228, 234, 255})
        : (lt ? alg_color{150, 102, 24, 255} : alg_color{242, 201, 125, 255});
    const alg_color dis_fg = lt ? alg_color{146, 146, 158, 255} : alg_color{116, 116, 126, 255};
    const alg_color arrow = lt ? alg_color{96, 96, 112, 255} : alg_color{168, 168, 178, 255};
    const alg_color pop_bg = lt ? alg_color{255, 255, 255, 255} : alg_color{42, 42, 47, 255};
    const alg_color pop_bd = lt ? alg_color{192, 194, 208, 255} : alg_color{78, 78, 88, 255};
    const alg_color hover_bg = lt ? alg_color{238, 238, 246, 255} : alg_color{58, 58, 66, 255};
    const alg_color sel_bg = lt ? alg_color{232, 229, 247, 255} : alg_color{66, 58, 108, 255};

    alg_widget_set_style_color_all(cb, ALG_STYLE_BACKGROUND, bg);
    alg_widget_set_style_color(cb, ALG_STYLE_BACKGROUND, hbg, ALG_STATE_HOVER);
    alg_widget_set_style_color(cb, ALG_STYLE_BACKGROUND, pbg, ALG_STATE_PRESSED);
    alg_widget_set_style_color(cb, ALG_STYLE_BACKGROUND, fbg, ALG_STATE_FOCUSED);
    alg_widget_set_style_color(cb, ALG_STYLE_BACKGROUND, dis_bg, ALG_STATE_DISABLED);
    alg_widget_set_style_color_all(cb, ALG_STYLE_BORDER_COLOR, bd);
    alg_widget_set_style_color(cb, ALG_STYLE_BORDER_COLOR, hbd, ALG_STATE_HOVER);
    alg_widget_set_style_color(cb, ALG_STYLE_BORDER_COLOR, fbd, ALG_STATE_PRESSED);
    alg_widget_set_style_color(cb, ALG_STYLE_BORDER_COLOR, fbd, ALG_STATE_FOCUSED);
    alg_widget_set_style_color_all(cb, ALG_STYLE_TEXT_COLOR, fg);
    alg_widget_set_style_color(cb, ALG_STYLE_TEXT_COLOR, dis_fg, ALG_STATE_DISABLED);
    alg_widget_set_style_color_all(cb, ALGUI_STYLE_COMBO_TEXT, fg);
    alg_widget_set_style_color(cb, ALGUI_STYLE_COMBO_TEXT, dis_fg, ALG_STATE_DISABLED);
    alg_widget_set_style_color_all(cb, ALGUI_STYLE_COMBO_ARROW, arrow);
    alg_widget_set_style_color_all(cb, ALGUI_STYLE_COMBO_POPUP_BG, pop_bg);
    alg_widget_set_style_color_all(cb, ALGUI_STYLE_COMBO_POPUP_BORDER, pop_bd);
    alg_widget_set_style_color_all(cb, ALGUI_STYLE_COMBO_HOVER_BG, hover_bg);
    alg_widget_set_style_color_all(cb, ALGUI_STYLE_COMBO_SELECT_BG, sel_bg);
    alg_widget_set_style_number(cb, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(cb, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(cb, ALG_STYLE_PADDING_X, 7.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(cb, ALGUI_STYLE_COMBO_POPUP_ITEMS, 8.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(cb, ALGUI_STYLE_COMBO_POPUP_H, 220.0f, ALG_STYLE_ANY_STATE);
}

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

} // namespace

struct IdeAiPanelState {
    // 面板控件句柄（全部直接挂载在 easycore.ai_panel_root 下，由 layout_ai_panel 精确像素排布）
    alg_widget root = 0;
    alg_widget model_combo = 0;
    alg_widget btn_settings = 0;
    alg_widget btn_history = 0;
    alg_widget btn_undo = 0;
    alg_widget btn_new = 0;
    alg_widget feed_view = 0;
    alg_widget telemetry_lbl = 0;
    alg_widget btn_compact = 0;
    alg_widget img_chip_lbl = 0;
    alg_widget btn_clear_img = 0;
    alg_widget input_edit = 0;
    alg_widget btn_add_img = 0;
    alg_widget hint_lbl = 0;
    alg_widget btn_continue = 0;
    alg_widget btn_send = 0;

    std::vector<std::string> profile_combo_labels;
    std::vector<std::string> profile_combo_ids;
    bool model_combo_syncing = false;

    core::AiTokenUsage last_step_usage{};
    core::AiTokenUsage cumulative_usage{};
    int64_t            estimated_context_tokens = 0;
    bool               compacting = false;

    std::vector<core::AiImageAttachment> pending_images;

    bool hit_max_turns = false;
    bool has_styled = false;
    bool styled_light = false;
    std::string active_session_id;

    // 滚动与反馈展示数据（仅 UI 线程访问）
    std::vector<FeedEntry> feed;
    std::string            status_text;
    float                  scroll_y = 0.0f;
    float                  max_scroll_y = 0.0f;
    float                  content_h = 0.0f;
    bool                   auto_scroll = true;
    bool                   dragging_sb = false;
    float                  drag_sb_offset = 0.0f;
    alg_rect               sb_thumb_rect{};
    alg_rect               sb_track_rect{};
    std::vector<std::pair<alg_rect, size_t>> copy_hit_rects;
    std::vector<std::pair<alg_rect, size_t>> think_hit_rects;
    std::vector<std::pair<alg_rect, size_t>> group_hit_rects;
    std::unordered_set<size_t>               expanded_step_groups;
    int                    hover_copy_idx = -1;
    int                    copied_idx = -1;
    std::chrono::steady_clock::time_point copied_at{};
    std::chrono::steady_clock::time_point turn_started_at{};
    uint32_t               anim_tick = 0;
    size_t                 skills_loaded_count = 0;
    uint32_t               preview_seq = 0;

    // Agent 配置与会话
    core::IdeAiSettings  settings;
    core::AiAgentSession session;
    core::AiMcpManager   mcp_manager;
    bool                 running = false;

    // 线程安全编组 + 后台工作线程
    std::thread::id                        ui_thread_id{};
    std::mutex                             ui_mtx;
    std::condition_variable                ui_cv;
    bool                                   shutting_down = false;
    std::deque<std::shared_ptr<UiSyncTask>> sync_tasks;
    std::deque<PendingUiEvent>             events;
    std::atomic<bool>                      cancel{false};
    std::atomic<bool>                      worker_done{true};
    std::thread                            worker;
    alg_timer                              poll_timer = 0;

    ~IdeAiPanelState() {
        cancel.store(true);
        {
            std::lock_guard<std::mutex> lk(ui_mtx);
            shutting_down = true;
            for (auto& t : sync_tasks) {
                if (t) {
                    t->aborted = true;
                    t->done = true;
                }
            }
            sync_tasks.clear();
        }
        ui_cv.notify_all();
        if (worker.joinable()) {
            worker.join();
        }
        mcp_manager.shutdown();
    }
};

namespace {

std::string resolve_ai_config_dir() {
    const fs::path sp = core::utf8_to_fs_path(core::resolve_ide_settings_path());
    return sp.has_parent_path() ? core::fs_path_to_utf8(sp.parent_path()) : std::string{};
}

fs::path resolve_ai_history_dir() {
    const std::string cfg = resolve_ai_config_dir();
    if (cfg.empty()) return {};
    return core::utf8_to_fs_path(cfg) / "ai_history";
}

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

void save_ai_conversation_to_disk(const IdeApp& app, IdeAiPanelState& st) {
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

    yyjson_mut_obj_add_strcpy(doc, root, "id", st.active_session_id.c_str());
    yyjson_mut_obj_add_strcpy(doc, root, "title", title.c_str());
    yyjson_mut_obj_add_strcpy(doc, root, "project", app.project_doc.path_utf8.c_str());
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

bool load_ai_conversation_from_disk(IdeApp& app, const std::string& session_id) {
    if (!app.ai_panel || app.ai_panel->running || session_id.empty()) return false;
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

    auto& st = *app.ai_panel;
    st.session.restore_history(std::move(hist));
    st.feed = std::move(feed);
    st.expanded_step_groups.clear();
    st.pending_images.clear();
    st.last_step_usage = {};
    st.cumulative_usage = {};
    st.estimated_context_tokens = st.session.history().empty()
        ? 0
        : st.session.estimate_context_tokens(app.project_doc, st.settings);
    st.active_session_id = session_id;
    st.hit_max_turns = false;
    st.status_text.clear();
    st.scroll_y = 0.0f;
    st.max_scroll_y = 0.0f;
    st.auto_scroll = true;
    refresh_ai_panel_header(app);
    if (st.feed_view) alg_widget_invalidate(st.feed_view);
    return true;
}

void restore_latest_project_ai_session(IdeApp& app) {
    if (!app.ai_panel || app.ai_panel->running || app.project_doc.path_utf8.empty()) return;
    const auto all = list_ai_saved_sessions();
    for (const auto& s : all) {
        if (s.project_path == app.project_doc.path_utf8) {
            (void)load_ai_conversation_from_disk(app, s.id);
            return;
        }
    }
}

void show_ai_history_popup(IdeApp& app) {
    if (!app.ai_panel || app.ai_panel->running) return;
    auto& st = *app.ai_panel;
    alg_widget m = prepare_context_menu(app);
    if (!m) return;

    const auto all = list_ai_saved_sessions();
    if (all.empty()) {
        ctx_menu_add(app, -1, "暂无历史对话记录", "", ALGUI_MENU_ITEM_DISABLED, {});
    } else {
        // 当前工程的对话放前面
        std::vector<AiSavedSessionMeta> ordered;
        for (const auto& s : all) {
            if (!app.project_doc.path_utf8.empty() && s.project_path == app.project_doc.path_utf8) {
                ordered.push_back(s);
            }
        }
        for (const auto& s : all) {
            if (app.project_doc.path_utf8.empty() || s.project_path != app.project_doc.path_utf8) {
                ordered.push_back(s);
            }
        }
        const size_t limit = std::min<size_t>(ordered.size(), 15u);
        for (size_t i = 0; i < limit; ++i) {
            const auto& s = ordered[i];
            std::string label = (s.id == st.active_session_id ? "✓ " : "   ") + s.title;
            const std::string tstr = format_session_time_short(s.updated_ms);
            const std::string sid = s.id;
            ctx_menu_add(app, -1, label.c_str(), tstr.c_str(), 0, [&app, sid]() {
                (void)load_ai_conversation_from_disk(app, sid);
            });
        }
        algui_menu_add_separator(m, -1);
        if (!st.active_session_id.empty()) {
            const std::string cur_id = st.active_session_id;
            ctx_menu_add(app, -1, "删除当前对话记录", "", 0, [&app, cur_id]() {
                const fs::path dir = resolve_ai_history_dir();
                if (!dir.empty()) {
                    std::error_code ec;
                    fs::remove(dir / (cur_id + ".json"), ec);
                }
                reset_ai_panel_conversation(app);
            });
        }
        ctx_menu_add(app, -1, "清空全部历史记录", "", 0, [&app]() {
            const fs::path dir = resolve_ai_history_dir();
            if (!dir.empty()) {
                std::error_code ec;
                for (const auto& ent : fs::directory_iterator(dir, ec)) {
                    if (ec) break;
                    if (ent.path().extension() == ".json") fs::remove(ent.path(), ec);
                }
            }
            if (app.ai_panel) app.ai_panel->active_session_id.clear();
            show_ide_toast(app, "已清空 AI 历史对话记录", 0);
        });
    }

    alg_rect br = st.btn_history ? alg_widget_get_bounds(st.btn_history) : alg_rect{40.0f, 80.0f, 0.0f, 0.0f};
    (void)algui_menu_popup(m, br.x, br.y + br.h + 2.0f);
}

std::string resolve_ai_project_dir(const IdeApp& app) {
    if (app.project_doc.path_utf8.empty()) return {};
    const fs::path pp = core::utf8_to_fs_path(app.project_doc.path_utf8);
    return pp.has_parent_path() ? core::fs_path_to_utf8(pp.parent_path()) : std::string{};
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

void reload_ai_workspace_knowledge(IdeApp& app, IdeAiPanelState& st) {
    const std::string install_root = resolve_ai_install_root();
    const std::string config_dir = resolve_ai_config_dir();
    const std::string project_dir = resolve_ai_project_dir(app);
    auto kn = core::load_ai_workspace_knowledge(install_root, config_dir, project_dir);
    st.skills_loaded_count = kn.skills.size();
    st.session.set_workspace_knowledge(std::move(kn));
}

void refresh_open_code_tabs_from_project(IdeApp& app) {
    for (size_t i = 0; i < app.doc_list.size(); ++i) {
        auto& tab = app.doc_list[i];
        if (tab.kind != DocTabInfo::Kind::Code || !tab.editor) continue;
        std::string src;
        if (tab.asm_index >= 0 &&
            static_cast<size_t>(tab.asm_index) < app.project_doc.raw.program.assemblies.size()) {
            src = ec::core::format_assembly_source(
                app.project_doc.raw, static_cast<size_t>(tab.asm_index), &app.sdk_meta);
        } else if (tab.key == "code:globals") {
            src = ec::core::format_globals_source(app.project_doc.raw, &app.sdk_meta);
        } else if (tab.key == "code:datatypes") {
            src = ec::core::format_datatypes_source(app.project_doc.raw, &app.sdk_meta);
        } else if (tab.key == "code:dll") {
            src = ec::core::format_dll_commands_source(app.project_doc.raw, &app.sdk_meta);
        } else if (tab.key == "code:constants") {
            src = ec::core::format_constants_source(app.project_doc.raw, edk::ids::ResourceKind::Constant);
        } else {
            continue;
        }
        int32_t row_count = 0;
        algui_code_editor_load_source(tab.editor, src.c_str(), &row_count);
        tab.dirty = false;
        tab.unsaved = app.project_doc.dirty;
        clear_code_editor_error_marks(tab.editor);
    }
}

void run_external_easycl_check_hook(const core::IdeProjectDoc& doc,
                                    const std::string& easycl_path,
                                    const std::string& toolchain_root,
                                    std::vector<core::BuildDiagnostic>& out_diags,
                                    std::string& out_summary) {
    if (easycl_path.empty()) {
        out_summary = "未检测到 easycl，已仅执行内置语义检查。";
        return;
    }
    std::error_code ec;
    const fs::path tmp_dir = fs::temp_directory_path(ec) / "easylens_ai_check";
    if (ec) {
        out_summary = "无法访问临时目录，跳过外部 easycl check。";
        return;
    }
    fs::create_directories(tmp_dir, ec);
    static std::atomic<uint64_t> s_check_seq{0};
    const uint64_t pid = current_process_id();
    const uint64_t seq = ++s_check_seq;
    const fs::path snap_path =
        tmp_dir / ("ai_check_" + std::to_string(pid) + "_" + std::to_string(seq) + ".e");
    const std::string snap_utf8 = core::fs_path_to_utf8(snap_path);

    struct TempFileGuard {
        fs::path path;
        ~TempFileGuard() {
            if (!path.empty()) {
                std::error_code rm_ec;
                fs::remove(path, rm_ec);
            }
        }
    } snap_guard{snap_path};

    const auto bytes = eobjparse::WriteProjectBytes(doc.raw);
    {
        std::ofstream ofs(snap_path, std::ios::binary | std::ios::trunc);
        if (!ofs) {
            out_summary = "无法写出临时工程快照，跳过外部 easycl check。";
            return;
        }
        ofs.write(reinterpret_cast<const char*>(bytes.data()),
                  static_cast<std::streamsize>(bytes.size()));
        if (!ofs) {
            out_summary = "写出临时工程快照失败，跳过外部 easycl check。";
            return;
        }
    }

    std::vector<std::string> args = {"check", snap_utf8};
    if (!doc.path_utf8.empty()) {
        args.push_back("--source-origin");
        args.push_back(doc.path_utf8);
    }
    if (!toolchain_root.empty()) {
        args.push_back("--toolchain");
        args.push_back(toolchain_root);
    }
    const bool check_dead_loop = core::load_ide_general_settings().check_dead_loop;
    args.push_back(check_dead_loop ? "--check-dead-loop" : "--no-check-dead-loop");

    int32_t exit_code = -1;
    std::vector<std::string> raw_lines;
    const bool launched = ec::platform::run_process_capture(
        easycl_path, args, "",
        [&](const std::string& line) {
            core::BuildDiagnostic diag;
            std::string clean;
            if (core::parse_easycl_diagnostic_line(line, doc, diag, clean)) {
                out_diags.push_back(std::move(diag));
            }
            const std::string trimmed = trim_copy(line);
            if (!trimmed.empty() && raw_lines.size() < 24) {
                raw_lines.push_back(trimmed);
            }
        },
        exit_code);

    if (!launched) {
        out_summary = "启动 easycl check 失败。";
    } else if (exit_code == 0) {
        out_summary = "easycl check 通过（退出码 0）。";
    } else {
        out_summary = "easycl check 返回退出码 " + std::to_string(exit_code) + "。";
        bool has_err = false;
        for (const auto& d : out_diags) {
            if (d.kind == 0) { has_err = true; break; }
        }
        if (!has_err) {
            std::string joined;
            for (const auto& rl : raw_lines) {
                if (!joined.empty()) joined += "\n";
                joined += rl;
            }
            core::BuildDiagnostic fb;
            fb.kind = 0;
            fb.code = "EASYCL";
            fb.file = "easycl";
            fb.message = joined.empty() ? out_summary : joined;
            out_diags.push_back(std::move(fb));
        }
    }
}

core::AiHostHooks build_ai_host_hooks(IdeApp& app) {
    core::AiHostHooks hooks;
    std::weak_ptr<IdeAiPanelState> weak_st = app.ai_panel;
    const std::string easycl_path = core::resolve_easycl_path();
    const std::string toolchain_root = easycl_path.empty() ? std::string{}
                                                           : core::resolve_toolchain_root(easycl_path);

    hooks.run_on_ui_thread = [weak_st](std::function<void()> fn) {
        if (!fn) return;
        auto st = weak_st.lock();
        if (!st) return;
        if (std::this_thread::get_id() == st->ui_thread_id) {
            fn();
            return;
        }
        auto task = std::make_shared<UiSyncTask>();
        task->fn = std::move(fn);
        std::exception_ptr ex;
        {
            std::unique_lock<std::mutex> lk(st->ui_mtx);
            if (st->shutting_down) return;
            st->sync_tasks.push_back(task);
            st->ui_cv.wait(lk, [&] { return task->done || st->shutting_down; });
            ex = task->exception;
        }
        if (ex) {
            std::rethrow_exception(ex);
        }
    };

    hooks.commit_universal_ui = [&app](size_t form_idx,
                                       const std::string& layout_json,
                                       const std::string* style_css,
                                       const char* desc,
                                       std::string& out_err) -> bool {
        if (app.safe_view_only || app.debug_readonly) {
            out_err = "当前工程处于只读或调试锁定状态，拒绝写入全平台界面。";
            return false;
        }
        auto& forms = app.project_doc.raw.resource.forms;
        if (form_idx >= forms.size()) {
            out_err = "目标全平台页面索引越界。";
            return false;
        }
        auto& form = forms[form_idx];
        const bool is_active_uni = using_universal(app) &&
                                   app.active_form_index >= 0 &&
                                   static_cast<size_t>(app.active_form_index) == form_idx &&
                                   app.universal.surface != 0;
        const auto* cur_layout = eobjparse::universal::layout(app.project_doc.raw.resource, form);
        const bool constants_dirty = std::any_of(app.doc_list.begin(), app.doc_list.end(),
            [](const DocTabInfo& t) { return t.key == "code:constants" && t.dirty; });
        if (is_active_uni && !constants_dirty && cur_layout &&
            cur_layout->decodedValue.text == app.universal.json) {
            if (universal::commit(app, layout_json, desc ? desc : "AI 更新界面", style_css)) {
                universal::refresh_source(app);
                return true;
            }
        }

        // 回退写入资源常量并同步节点与画布（覆盖非当前页、代码页激活态或外部改动后的刷新）
        auto* lc = eobjparse::universal::layout(app.project_doc.raw.resource, form);
        if (!lc) {
            out_err = "未找到全平台布局资源常量。";
            return false;
        }
        lc->decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Text;
        lc->decodedValue.text = layout_json;
        lc->complete = true;
        if (style_css != nullptr) {
            if (auto* sc = eobjparse::universal::style(app.project_doc.raw.resource, form)) {
                sc->decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Text;
                sc->decodedValue.text = *style_css;
                sc->complete = true;
            }
        }
        if (!core::sync_universal_form(app.project_doc.raw, form_idx, app.sdk_meta)) {
            out_err = "同步全平台组件树失败（请检查 layout_json 语法与组件名）。";
            return false;
        }
        app.project_doc.dirty = true;
        universal::refresh_constants(app);
        if (is_active_uni) {
            universal::sync(app);
            universal::refresh_source(app);
        }
        return true;
    };

    hooks.capture_designer_preview = [&app](size_t form_idx,
                                            std::string& out_png_path,
                                            int& out_w,
                                            int& out_h,
                                            std::string& out_err) -> bool {
        if (!app.window) {
            out_err = "IDE 主窗口尚未初始化。";
            return false;
        }
        if (form_idx >= app.project_doc.raw.resource.forms.size()) {
            out_err = "窗口/页面索引越界。";
            return false;
        }
        if (using_universal(app) && app.active_form_index >= 0 &&
            static_cast<size_t>(app.active_form_index) == form_idx) {
            universal::sync(app);
        }
        if (alg_widget root = alg_window_root(app.window)) {
            algui_layout_apply(root);
            const alg_rect rb = alg_widget_get_bounds(root);
            out_w = static_cast<int>(std::lround(rb.w));
            out_h = static_cast<int>(std::lround(rb.h));
        }
        std::error_code ec;
        const fs::path dir = fs::temp_directory_path(ec) / "easylens_ai_preview";
        if (ec) {
            out_err = "无法定位临时目录。";
            return false;
        }
        fs::create_directories(dir, ec);
        const uint32_t seq = app.ai_panel ? ++app.ai_panel->preview_seq : 1u;
        const fs::path png = dir / ("preview_" + std::to_string(form_idx) + "_" + std::to_string(seq) + ".png");
        out_png_path = core::fs_path_to_utf8(png);
        if (!alg_window_render_to_png(app.window, out_png_path.c_str(), 0, 0)) {
            out_err = "渲染设计器预览图失败。";
            return false;
        }
        return true;
    };

    hooks.run_external_check = [easycl_path, toolchain_root](const core::IdeProjectDoc& doc,
                                                             std::vector<core::BuildDiagnostic>& out_diags,
                                                             std::string& out_summary) {
        run_external_easycl_check_hook(doc, easycl_path, toolchain_root, out_diags, out_summary);
    };

    hooks.on_project_mutated = [&app]() {
        if (app.safe_view_only || app.debug_readonly) {
            return;
        }
        populate_program_tree(app);
        refresh_open_code_tabs_from_project(app);
        if (using_universal(app)) {
            universal::refresh_constants(app);
            universal::sync(app);
            universal::refresh_source(app);
            refresh_prop_target_combo(app, 0);
        } else if (!app.project_doc.raw.resource.forms.empty() &&
                   app.fne_host.core_loaded() && !app.safe_view_only &&
                   app.active_form_index >= 0 &&
                   static_cast<size_t>(app.active_form_index) < app.project_doc.raw.resource.forms.size()) {
            const auto& form = app.project_doc.raw.resource.forms[static_cast<size_t>(app.active_form_index)];
            if (!form.units.empty()) {
                app.form_w = std::max<int32_t>(120, form.units.front().width);
                app.form_h = std::max<int32_t>(100, form.units.front().height);
            }
            app.form_title = form.name;
            std::string ferr;
            app.fne_host.set_grid_options(app.show_grid, 8, 8);
            (void)app.fne_host.load_form_from_project(alg_native_handle{}, form, ferr);
            sync_native_form(app);
            refresh_designer_frame(app);
            refresh_prop_target_combo(app, 0);
            sync_win32_dsl_panel(app, true);
        }
        refresh_locate_toolbar(app);
        sync_all_doc_tabs_dirty_ui(app);
        sync_status_and_title(app);
        refresh_ai_panel_header(app);
        if (app.window) {
            if (alg_widget root = alg_window_root(app.window)) {
                alg_widget_invalidate(root);
            }
        }
    };

    hooks.list_available_libraries = [&app]() -> std::vector<std::string> {
        std::vector<std::string> out;
        std::unordered_set<std::string> seen;
        for (const auto& s : app.fne_host.scanned_libraries()) {
            const std::string stem = lib_stem_lower(s.file_name);
            if (!stem.empty() && seen.insert(stem).second) {
                out.push_back(stem);
            }
        }
        return out;
    };

    hooks.enable_library = [&app](const std::string& stem, std::string& out_err) -> bool {
        if (app.safe_view_only || app.debug_readonly) {
            out_err = "当前工程处于只读或调试锁定状态，拒绝修改支持库配置。";
            return false;
        }
        std::vector<std::string> stems;
        std::unordered_set<std::string> seen;
        for (const auto& lib : app.project_doc.raw.program.libraries) {
            const std::string s = lib_stem_lower(lib.file);
            if (!s.empty() && seen.insert(s).second) stems.push_back(s);
        }
        const std::string want = lib_stem_lower(stem);
        if (!want.empty() && seen.insert(want).second) stems.push_back(want);
        return apply_support_library_selection(
            app, stems, /*persist_settings=*/false, /*sync_project=*/true,
            &out_err, /*persist_cache=*/true);
    };

    hooks.list_local_modules = [&app]() -> std::vector<core::AiLocalModuleInfo> {
        std::vector<core::AiLocalModuleInfo> out;
        const auto dirs = core::collect_module_search_dirs(app.general_settings.module_dirs);
        const auto entries = core::scan_local_ec_modules(
            dirs, app.general_settings.saved_module_passwords, /*index_symbols=*/false);
        std::unordered_set<std::string> ref_leaves;
        std::unordered_set<std::string> ref_stems;
        auto to_low = [](std::string s) {
            for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            return s;
        };
        auto leaf_of = [](std::string s) {
            if (!s.empty() && s.front() == '$') s.erase(0, 1);
            for (char& ch : s) if (ch == '\\') ch = '/';
            const size_t sl = s.rfind('/');
            return (sl == std::string::npos) ? s : s.substr(sl + 1);
        };
        for (const auto& mr : app.project_doc.raw.moduleRecords.modules) {
            if (!mr.name.empty()) ref_stems.insert(to_low(core::normalize_module_stem_for_match(mr.name)));
            const std::string lf = to_low(leaf_of(mr.path));
            if (!lf.empty()) {
                ref_leaves.insert(lf);
                ref_stems.insert(to_low(core::normalize_module_stem_for_match(lf)));
            }
        }
        out.reserve(entries.size());
        for (const auto& e : entries) {
            core::AiLocalModuleInfo item;
            item.name = e.display_name;
            item.file_name = e.file_name;
            item.path = e.path;
            item.version = e.version;
            item.encrypted = e.encrypted;
            item.is_legacy = e.is_legacy;
            const std::string lf = to_low(e.file_name);
            const std::string st_key = to_low(core::normalize_module_stem_for_match(
                e.display_name.empty() ? e.file_name : e.display_name));
            item.referenced = (ref_leaves.count(lf) != 0u) || (!st_key.empty() && ref_stems.count(st_key) != 0u);
            out.push_back(std::move(item));
        }
        return out;
    };

    hooks.add_module = [&app](const std::string& name_or_path,
                              const std::string& password,
                              std::string& out_name,
                              std::string& out_path,
                              std::string& out_err) -> bool {
        if (app.safe_view_only || app.debug_readonly) {
            out_err = "当前工程处于只读或调试锁定状态，拒绝修改易模块引用。";
            return false;
        }
        std::string spec = name_or_path;
        while (!spec.empty() && std::isspace(static_cast<unsigned char>(spec.front()))) spec.erase(0, 1);
        while (!spec.empty() && std::isspace(static_cast<unsigned char>(spec.back()))) spec.pop_back();
        if (!spec.empty() && spec.front() == '$') spec.erase(0, 1);
        if (spec.empty()) {
            out_err = "模块名或路径不能为空。";
            return false;
        }
        auto to_low = [](std::string s) {
            for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            return s;
        };
        auto leaf_of = [](std::string s) {
            if (!s.empty() && s.front() == '$') s.erase(0, 1);
            for (char& ch : s) if (ch == '\\') ch = '/';
            const size_t sl = s.rfind('/');
            return (sl == std::string::npos) ? s : s.substr(sl + 1);
        };

        std::string ec_path;
        std::error_code ec;
        const std::filesystem::path direct = core::utf8_to_fs_path(spec);
        if (std::filesystem::is_regular_file(direct, ec) && !ec) {
            ec_path = core::fs_path_to_utf8(std::filesystem::weakly_canonical(direct, ec));
            if (ec || ec_path.empty()) ec_path = core::fs_path_to_utf8(direct);
        } else {
            const auto dirs = core::collect_module_search_dirs(app.general_settings.module_dirs);
            const auto entries = core::scan_local_ec_modules(
                dirs, app.general_settings.saved_module_passwords, /*index_symbols=*/false);
            const std::string want_low = to_low(spec);
            const std::string want_leaf = to_low(leaf_of(spec));
            const std::string want_stem = to_low(core::normalize_module_stem_for_match(spec));
            const core::ModuleCatalogEntry* best = nullptr;
            int best_rank = -1;
            std::vector<uint32_t> best_ver;
            for (const auto& e : entries) {
                int rank = -1;
                const std::string p_low = to_low(e.path);
                const std::string f_low = to_low(e.file_name);
                const std::string n_low = to_low(e.display_name);
                const std::string sn_low = to_low(core::normalize_module_stem_for_match(e.display_name));
                const std::string sf_low = to_low(core::normalize_module_stem_for_match(e.file_name));
                if (p_low == want_low || f_low == want_leaf || f_low == want_low) rank = 4;
                else if (!n_low.empty() && n_low == want_low) rank = 3;
                else if (!want_stem.empty() && (sn_low == want_stem || sf_low == want_stem)) rank = 2;
                else if (n_low.find(want_low) != std::string::npos || f_low.find(want_low) != std::string::npos) rank = 1;
                if (rank < 0) continue;
                const auto ver = core::extract_module_version_tuple(e.file_name.empty() ? e.path : e.file_name);
                if (!best || rank > best_rank || (rank == best_rank && ver > best_ver)) {
                    best = &e;
                    best_rank = rank;
                    best_ver = ver;
                }
            }
            if (best) ec_path = best->path;
        }
        if (ec_path.empty()) {
            out_err = "未在本地模块目录找到匹配的 .ec 模块：" + name_or_path + "（可先调 manage_module(action=\"list_local\") 查看）。";
            return false;
        }
        std::string pw = password;
        if (pw.empty()) pw = core::lookup_module_password(app.project_doc, ec_path, name_or_path);
        if (pw.empty()) pw = core::lookup_saved_module_password(app.general_settings.saved_module_passwords, ec_path, name_or_path);
        if (!core::add_module_reference(app.project_doc.raw, ec_path, pw, out_err)) {
            return false;
        }
        if (!pw.empty()) core::remember_module_password(app.project_doc, ec_path, pw);
        app.project_doc.dirty = true;
        if (!app.project_doc.raw.moduleRecords.modules.empty()) {
            out_name = app.project_doc.raw.moduleRecords.modules.back().name;
            out_path = app.project_doc.raw.moduleRecords.modules.back().path;
        } else {
            out_name = name_or_path;
            out_path = ec_path;
        }
        populate_program_tree(app);
        refresh_all_code_editor_syntax_words(app);
        sync_status_and_title(app, ("AI 已引用易模块: " + out_name).c_str());
        if (!app.project_doc.raw.moduleRecords.modules.empty()) {
            core::EcModuleSummary mod_sum;
            std::string mod_err;
            if (core::inspect_ec_module_file(ec_path, pw, mod_sum, mod_err) && mod_sum.is_legacy_unencrypted()) {
                offer_legacy_ec_migration(app, {app.project_doc.raw.moduleRecords.modules.size() - 1u}, app.window);
            }
        }
        return true;
    };

    hooks.remove_module = [&app](const std::string& name_or_path,
                                 std::string& out_name,
                                 std::string& out_err) -> bool {
        if (app.safe_view_only || app.debug_readonly) {
            out_err = "当前工程处于只读或调试锁定状态，拒绝移除易模块引用。";
            return false;
        }
        auto to_low = [](std::string s) {
            for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            return s;
        };
        auto leaf_of = [](std::string s) {
            if (!s.empty() && s.front() == '$') s.erase(0, 1);
            for (char& ch : s) if (ch == '\\') ch = '/';
            const size_t sl = s.rfind('/');
            return (sl == std::string::npos) ? s : s.substr(sl + 1);
        };
        std::string spec = name_or_path;
        if (!spec.empty() && spec.front() == '$') spec.erase(0, 1);
        const std::string want_low = to_low(spec);
        const std::string want_leaf = to_low(leaf_of(spec));
        const std::string want_stem = to_low(core::normalize_module_stem_for_match(spec));
        const auto& mods = app.project_doc.raw.moduleRecords.modules;
        size_t found = std::string::npos;
        for (size_t i = 0; i < mods.size(); ++i) {
            const std::string p_low = to_low(mods[i].path);
            const std::string n_low = to_low(mods[i].name);
            const std::string l_low = to_low(leaf_of(mods[i].path));
            if (p_low == want_low || n_low == want_low || (!want_leaf.empty() && l_low == want_leaf)) {
                found = i;
                break;
            }
        }
        if (found == std::string::npos && !want_stem.empty()) {
            for (size_t i = 0; i < mods.size(); ++i) {
                const std::string ns = to_low(core::normalize_module_stem_for_match(mods[i].name));
                const std::string ps = to_low(core::normalize_module_stem_for_match(leaf_of(mods[i].path)));
                if ((!ns.empty() && ns == want_stem) || (!ps.empty() && ps == want_stem)) {
                    found = i;
                    break;
                }
            }
        }
        if (found == std::string::npos) {
            out_err = "当前工程未引用匹配的易模块：" + name_or_path;
            return false;
        }
        out_name = !mods[found].name.empty() ? mods[found].name : mods[found].path;
        const std::string removed_path = mods[found].path;
        if (!core::remove_module_reference(app.project_doc.raw, found, out_err)) {
            return false;
        }
        core::remember_module_password(app.project_doc, removed_path, "");
        app.project_doc.dirty = true;
        populate_program_tree(app);
        refresh_all_code_editor_syntax_words(app);
        sync_status_and_title(app, ("AI 已移除易模块引用: " + out_name).c_str());
        return true;
    };

    hooks.reload_module = [&app](const std::string& name_or_path,
                                 const std::string& password,
                                 std::string& out_name,
                                 bool& out_changed,
                                 std::string& out_err) -> bool {
        if (app.safe_view_only || app.debug_readonly) {
            out_err = "当前工程处于只读或调试锁定状态，拒绝重载易模块引用。";
            return false;
        }
        auto to_low = [](std::string s) {
            for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            return s;
        };
        auto leaf_of = [](std::string s) {
            if (!s.empty() && s.front() == '$') s.erase(0, 1);
            for (char& ch : s) if (ch == '\\') ch = '/';
            const size_t sl = s.rfind('/');
            return (sl == std::string::npos) ? s : s.substr(sl + 1);
        };
        std::string spec = name_or_path;
        if (!spec.empty() && spec.front() == '$') spec.erase(0, 1);
        const std::string want_low = to_low(spec);
        const std::string want_leaf = to_low(leaf_of(spec));
        const std::string want_stem = to_low(core::normalize_module_stem_for_match(spec));
        const auto& mods = app.project_doc.raw.moduleRecords.modules;
        size_t found = std::string::npos;
        for (size_t i = 0; i < mods.size(); ++i) {
            const std::string p_low = to_low(mods[i].path);
            const std::string n_low = to_low(mods[i].name);
            const std::string l_low = to_low(leaf_of(mods[i].path));
            const std::string ns = to_low(core::normalize_module_stem_for_match(mods[i].name));
            const std::string ps = to_low(core::normalize_module_stem_for_match(leaf_of(mods[i].path)));
            if (p_low == want_low || n_low == want_low || (!want_leaf.empty() && l_low == want_leaf) ||
                (!want_stem.empty() && (ns == want_stem || ps == want_stem))) {
                found = i;
                break;
            }
        }
        if (found == std::string::npos) {
            out_err = "当前工程未引用匹配的易模块：" + name_or_path;
            return false;
        }
        core::ModuleRefreshResult rres;
        if (!core::refresh_module_reference(
                app.project_doc, found, password, rres, out_err, app.general_settings.module_dirs)) {
            return false;
        }
        out_name = !rres.summary.name.empty() ? rres.summary.name : app.project_doc.raw.moduleRecords.modules[found].name;
        out_changed = rres.changed;
        populate_program_tree(app);
        refresh_all_code_editor_syntax_words(app);
        sync_status_and_title(app, ("AI 已重载易模块: " + out_name).c_str());
        return true;
    };

    hooks.apply_win32_properties = [&app](
        size_t form_idx,
        const std::vector<std::pair<std::string, std::vector<std::pair<std::string, std::string>>>>& unit_props,
        std::string& out_err) -> bool {
        if (app.safe_view_only || app.debug_readonly) {
            out_err = "当前工程处于只读状态";
            return false;
        }
        if (form_idx >= app.project_doc.raw.resource.forms.size() || !app.fne_host.core_loaded()) {
            out_err = "原生 Win32 设计器宿主未就绪";
            return false;
        }
        std::string ferr;
        app.fne_host.set_grid_options(app.show_grid, 8, 8);
        if (!app.fne_host.load_form_from_project(
                alg_native_handle{}, app.project_doc.raw.resource.forms[form_idx], ferr)) {
            out_err = ferr.empty() ? "载入目标 Win32 窗体失败" : ferr;
            return false;
        }
        size_t applied_cnt = 0;
        const auto& units = app.fne_host.live_units();
        for (const auto& [uname, kv_list] : unit_props) {
            size_t uidx = std::string::npos;
            for (size_t ui = 0; ui < units.size(); ++ui) {
                if (units[ui].name == uname) {
                    uidx = ui;
                    break;
                }
            }
            if (uidx == std::string::npos && !units.empty() &&
                uname == app.project_doc.raw.resource.forms[form_idx].name) {
                uidx = 0;
            }
            if (uidx == std::string::npos) continue;

            std::vector<FnePropertyItem> props;
            if (!app.fne_host.read_unit_properties(uidx, props)) continue;
            for (const auto& [k, val] : kv_list) {
                auto match_prop = [&](const std::string& want) -> const FnePropertyItem* {
                    for (const auto& p : props) {
                        if (p.name == want) return &p;
                    }
                    return nullptr;
                };
                const FnePropertyItem* target = match_prop(k);
                if (!target && k == "内容") target = match_prop("标题");
                if (!target && k == "标题") target = match_prop("内容");
                if (!target) continue;
                std::string tip;
                bool rec = false;
                if (app.fne_host.set_unit_property(uidx, target->index, val, 0u, &tip, &rec)) {
                    ++applied_cnt;
                }
            }
        }
        if (applied_cnt > 0) {
            std::vector<core::FormUnitSnapshot> snaps;
            if (app.fne_host.export_form_snapshot(snaps) && !snaps.empty()) {
                std::string serr;
                (void)core::sync_form_units_to_project(app.project_doc, form_idx, snaps, serr);
            }
        }
        return true;
    };

    hooks.read_win32_properties = [&app](
        size_t form_idx,
        std::vector<std::vector<std::pair<std::string, std::string>>>& out_unit_props) -> bool {
        if (form_idx >= app.project_doc.raw.resource.forms.size() || !app.fne_host.core_loaded()) {
            return false;
        }
        const auto& form = app.project_doc.raw.resource.forms[form_idx];
        if (app.fne_host.live_units().size() != form.units.size() ||
            static_cast<size_t>(std::max(0, app.active_form_index)) != form_idx) {
            std::string ferr;
            app.fne_host.set_grid_options(app.show_grid, 8, 8);
            if (!app.fne_host.load_form_from_project(alg_native_handle{}, form, ferr)) return false;
        }
        const size_t n = std::min(form.units.size(), app.fne_host.live_units().size());
        out_unit_props.assign(form.units.size(), {});
        for (size_t ui = 0; ui < n; ++ui) {
            std::vector<FnePropertyItem> props;
            if (!app.fne_host.read_unit_properties(ui, props)) continue;
            for (const auto& p : props) {
                if (p.index < 8 || p.is_readonly || p.value_utf8.empty()) continue;
                using PK = edk::abi::PropertyKind;
                bool keep = false;
                switch (p.kind) {
                    case PK::Text:
                    case PK::EditPickText:
                        keep = true;
                        break;
                    case PK::Bool:
                        keep = (p.name == "是否允许多行" || p.name == "选中" || p.name == "默认按钮" ||
                                p.name == "文件必须存在" || p.name == "文件覆盖提示" ||
                                p.name == "最大化按钮" || p.name == "最小化按钮");
                        break;
                    case PK::PickInt:
                    case PK::PickText:
                        keep = (p.name == "边框" || p.name == "位置" || p.name == "滚动条" ||
                                p.name == "对齐方式" || p.name == "输入方式" || p.name == "类型");
                        break;
                    default:
                        break;
                }
                if (keep) out_unit_props[ui].emplace_back(p.name, p.value_utf8);
            }
        }
        return true;
    };

    const std::string mcp_project_dir = resolve_ai_project_dir(app);
    const core::IdeAiSettings mcp_settings_snap = app.ai_panel ? app.ai_panel->settings : core::IdeAiSettings{};
    hooks.list_external_tools = [weak_st, mcp_settings_snap, mcp_project_dir](std::atomic<bool>* cancel) {
        auto st = weak_st.lock();
        if (!st) return std::vector<core::AiToolDefinition>{};
        const auto eff_servers = core::load_effective_ai_mcp_servers(mcp_settings_snap, mcp_project_dir);
        if (eff_servers.empty()) {
            st->mcp_manager.shutdown();
            return std::vector<core::AiToolDefinition>{};
        }
        return st->mcp_manager.sync_and_list_tools(eff_servers, mcp_project_dir, cancel);
    };
    hooks.execute_external_tool = [weak_st](const std::string& tool_name,
                                            const std::string& arguments_json,
                                            std::vector<core::AiImageAttachment>& out_images,
                                            std::atomic<bool>* cancel) {
        auto st = weak_st.lock();
        if (!st) {
            core::AiToolExecutionResult r;
            r.result_json = R"({"ok":false,"error":"AI 面板已关闭"})";
            return r;
        }
        return st->mcp_manager.execute_tool(tool_name, arguments_json, out_images, cancel);
    };

    return hooks;
}

void push_ui_event(const std::shared_ptr<IdeAiPanelState>& st, PendingUiEvent ev) {
    if (!st) return;
    std::lock_guard<std::mutex> lk(st->ui_mtx);
    if (st->shutting_down) return;
    st->events.push_back(std::move(ev));
}

void ALG_CALL ai_panel_poll_timer_cb(alg_engine, alg_timer, void* user) {
    auto* app = static_cast<IdeApp*>(user);
    if (!app) return;
    try {
        pump_ai_panel_ui(*app);
    } catch (...) {
        // 禁止 C++ 异常跨越 C ALG_CALL 边界
    }
}

void stop_ai_poll_timer(IdeApp& app, IdeAiPanelState& st) {
    if (st.poll_timer && app.engine) {
        alg_timer_cancel(app.engine, st.poll_timer);
        st.poll_timer = 0;
    }
}

void ensure_ai_poll_timer(IdeApp& app, IdeAiPanelState& st) {
    if (!st.poll_timer && app.engine) {
        st.poll_timer = alg_timer_start(app.engine, 30, 30, &ai_panel_poll_timer_cb, &app);
    }
}

// ---- 自绘可滚动对话与工具流画布（easycore.ai_chat_feed） --------------------

struct FeedPalette {
    alg_color bg;
    alg_color card_bg;
    alg_color card_border;
    alg_color user_bg;
    alg_color user_border;
    alg_color accent;
    alg_color accent_soft;
    alg_color text;
    alg_color text_dim;
    alg_color text_muted;
    alg_color ok_bg;
    alg_color ok_border;
    alg_color ok_fg;
    alg_color warn_bg;
    alg_color warn_border;
    alg_color warn_fg;
    alg_color err_bg;
    alg_color err_border;
    alg_color err_fg;
    alg_color sb_thumb;
};

FeedPalette make_feed_palette(bool lt) {
    if (lt) {
        return {
            {245, 245, 248, 255}, // bg
            {255, 255, 255, 255}, // card_bg
            {216, 218, 228, 255}, // card_border
            {235, 232, 250, 255}, // user_bg
            {186, 178, 232, 255}, // user_border
            {86, 73, 176, 255},   // accent
            {232, 229, 247, 255}, // accent_soft
            {30, 30, 36, 255},    // text
            {90, 90, 102, 255},   // text_dim
            {134, 134, 148, 255}, // text_muted
            {234, 247, 238, 255}, // ok_bg
            {168, 218, 184, 255}, // ok_border
            {24, 128, 68, 255},   // ok_fg
            {254, 246, 228, 255}, // warn_bg
            {234, 200, 128, 255}, // warn_border
            {162, 98, 10, 255},   // warn_fg
            {254, 238, 240, 255}, // err_bg
            {238, 172, 180, 255}, // err_border
            {196, 36, 48, 255},   // err_fg
            {178, 178, 192, 210}, // sb_thumb
        };
    }
    return {
        {30, 30, 32, 255},    // bg
        {38, 38, 43, 255},    // card_bg
        {58, 58, 66, 255},    // card_border
        {50, 44, 78, 255},    // user_bg
        {102, 90, 176, 255},  // user_border
        {145, 132, 238, 255}, // accent
        {54, 48, 86, 255},    // accent_soft
        {228, 228, 232, 255}, // text
        {166, 166, 174, 255}, // text_dim
        {122, 122, 132, 255}, // text_muted
        {28, 52, 38, 255},    // ok_bg
        {56, 114, 78, 255},   // ok_border
        {118, 216, 144, 255}, // ok_fg
        {54, 46, 28, 255},    // warn_bg
        {126, 102, 50, 255},  // warn_border
        {244, 202, 118, 255}, // warn_fg
        {60, 30, 36, 255},    // err_bg
        {142, 62, 76, 255},   // err_border
        {244, 139, 168, 255}, // err_fg
        {96, 96, 108, 200},   // sb_thumb
    };
}

size_t next_utf8_cp(std::string_view sv, size_t pos) noexcept {
    if (pos >= sv.size()) return sv.size();
    const unsigned char c = static_cast<unsigned char>(sv[pos]);
    size_t step = 1;
    if ((c & 0xE0u) == 0xC0u) step = 2;
    else if ((c & 0xF0u) == 0xE0u) step = 3;
    else if ((c & 0xF8u) == 0xF0u) step = 4;
    return std::min(sv.size(), pos + step);
}

std::vector<std::string> wrap_utf8_lines(alg_canvas* cv, alg_widget owner,
                                         const std::string& text, float max_w) {
    std::vector<std::string> out;
    if (text.empty()) return out;
    const float limit = std::max(48.0f, max_w);

    size_t start = 0;
    while (start <= text.size()) {
        const size_t nl = text.find('\n', start);
        std::string_view para = (nl == std::string::npos)
            ? std::string_view(text).substr(start)
            : std::string_view(text).substr(start, nl - start);
        if (!para.empty() && para.back() == '\r') para.remove_suffix(1);

        if (para.empty()) {
            out.emplace_back();
        } else {
            size_t p = 0;
            while (p < para.size()) {
                // 逐码点二分查找单行最大可容纳前缀（兼顾中英文混排，零右侧裁剪）
                std::vector<size_t> cps;
                for (size_t q = p; q < para.size(); q = next_utf8_cp(para, q)) {
                    cps.push_back(q);
                }
                cps.push_back(para.size());

                size_t lo = 1;
                size_t hi = cps.size() - 1;
                size_t best = 1;
                while (lo <= hi) {
                    const size_t mid = lo + (hi - lo) / 2;
                    std::string cand(para.substr(p, cps[mid] - p));
                    const alg_size sz = alg_canvas_measure_text(cv, owner, cand.c_str(), 0.0f);
                    if (sz.w <= limit) {
                        best = mid;
                        lo = mid + 1;
                    } else {
                        if (mid == 0) break;
                        hi = mid - 1;
                    }
                }
                size_t end_byte = cps[best];
                // 若在 ASCII 单词中间折行且本行存在空格，尽量在空格处自然换行
                if (end_byte < para.size() &&
                    static_cast<unsigned char>(para[end_byte]) < 0x80u &&
                    para[end_byte] != ' ') {
                    size_t sp = para.rfind(' ', end_byte);
                    if (sp != std::string_view::npos && sp > p + 4) {
                        end_byte = sp + 1;
                    }
                }
                std::string_view line = para.substr(p, end_byte - p);
                while (!line.empty() && line.back() == ' ') line.remove_suffix(1);
                out.emplace_back(line);
                p = end_byte;
                while (p < para.size() && para[p] == ' ') ++p;
            }
        }
        if (nl == std::string::npos) break;
        start = nl + 1;
    }
    return out;
}

std::string ellipsize_utf8_width(alg_canvas* cv, alg_widget owner,
                                 const std::string& text, float max_w) {
    if (text.empty() || max_w <= 24.0f) return text;
    if (alg_canvas_measure_text(cv, owner, text.c_str(), 0.0f).w <= max_w) return text;
    std::vector<size_t> cps;
    for (size_t q = 0; q < text.size(); q = next_utf8_cp(text, q)) cps.push_back(q);
    cps.push_back(text.size());
    size_t lo = 0, hi = cps.size() - 1, best = 0;
    while (lo <= hi) {
        const size_t mid = lo + (hi - lo) / 2;
        std::string cand = text.substr(0, cps[mid]) + "…";
        if (alg_canvas_measure_text(cv, owner, cand.c_str(), 0.0f).w <= max_w) {
            best = mid;
            lo = mid + 1;
        } else {
            if (mid == 0) break;
            hi = mid - 1;
        }
    }
    return text.substr(0, cps[best]) + "…";
}

void draw_wrapped_lines(alg_canvas* cv, alg_widget owner,
                        const std::vector<std::string>& lines,
                        float x, float y, float w, float line_h,
                        alg_color col, float size_override = 0.0f) {
    for (size_t i = 0; i < lines.size(); ++i) {
        const alg_rect lr{x, y + static_cast<float>(i) * line_h, w, line_h};
        if (size_override > 0.0f) {
            alg_canvas_draw_text_sized(cv, owner, lines[i].c_str(), &lr, col,
                                       ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, size_override);
        } else {
            alg_canvas_draw_text(cv, owner, lines[i].c_str(), &lr, col,
                                 ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
        }
    }
}

void draw_copy_icon(alg_canvas* cv, const alg_rect& r, alg_color fg, bool hovered, bool copied, alg_color ok_fg) {
    if (hovered) {
        alg_color bg{fg.r, fg.g, fg.b, 32};
        alg_canvas_fill_round_rect(cv, &r, 4.0f, bg);
    }
    if (copied) {
        // 复制成功短时勾号反馈
        const float cx = r.x + r.w * 0.5f;
        const float cy = r.y + r.h * 0.5f;
        algui::PathBuilder pb;
        pb.move_to(cx - 4.0f, cy).line_to(cx - 1.0f, cy + 3.0f).line_to(cx + 4.5f, cy - 3.5f);
        alg_path_stroke_desc sd{};
        sd.struct_size = sizeof(sd);
        sd.width = 1.6f;
        sd.cap = ALG_CAP_ROUND;
        sd.join = ALG_JOIN_ROUND;
        pb.stroke(cv, ok_fg, &sd);
        return;
    }
    // 双层重叠圆角矩形（简洁复制图标）
    const float cx = r.x + r.w * 0.5f;
    const float cy = r.y + r.h * 0.5f;
    const alg_rect back{cx - 4.5f, cy - 2.5f, 7.0f, 8.5f};
    const alg_rect front{cx - 2.0f, cy - 5.5f, 7.0f, 8.5f};
    alg_color back_c{fg.r, fg.g, fg.b, static_cast<uint8_t>(hovered ? 210 : 140)};
    alg_color front_c{fg.r, fg.g, fg.b, static_cast<uint8_t>(hovered ? 245 : 190)};
    alg_canvas_stroke_round_rect(cv, &back, 1.5f, back_c, 1.2f);
    alg_canvas_stroke_round_rect(cv, &front, 1.5f, front_c, 1.35f);
}

void draw_thinking_dots(alg_canvas* cv, float x, float cy, uint32_t tick, alg_color base, bool animate) {
    // 2x2 圆点脉冲动效
    static constexpr float dx[4] = {0.0f, 5.0f, 5.0f, 0.0f};
    static constexpr float dy[4] = {-2.5f, -2.5f, 2.5f, 2.5f};
    const uint32_t phase = animate ? ((tick / 2u) % 4u) : 0u;
    for (uint32_t k = 0; k < 4u; ++k) {
        uint8_t a = 150;
        if (animate) {
            const uint32_t dist = (k + 4u - phase) % 4u;
            a = (dist == 0u) ? 255 : (dist == 1u ? 185 : (dist == 2u ? 115 : 65));
        }
        alg_color c{base.r, base.g, base.b, a};
        alg_rect dot{x + dx[k], cy + dy[k] - 1.6f, 3.2f, 3.2f};
        alg_canvas_fill_ellipse(cv, &dot, c);
    }
}

std::string format_elapsed(int64_t sec) {
    if (sec < 0) sec = 0;
    if (sec < 60) return std::to_string(sec) + "s";
    return std::to_string(sec / 60) + "m " + std::to_string(sec % 60) + "s";
}

bool rect_contains(const alg_rect& r, float px, float py) noexcept {
    return px >= r.x && px <= r.x + r.w && py >= r.y && py <= r.y + r.h;
}

int32_t ALG_CALL ai_feed_proc(alg_widget self, int32_t event,
                              const alg_widget_event_info* info, void*) {
    auto* wst = static_cast<AiFeedWidgetState*>(alg_widget_user_data(self));
    if (!wst) return 0;
    if (event == ALG_WE_INIT) {
        new (wst) AiFeedWidgetState{};
        wst->magic = kAiFeedMagic;
        return 1;
    }
    if (event == ALG_WE_DESTROY) {
        wst->~AiFeedWidgetState();
        return 1;
    }
    if (wst->magic != kAiFeedMagic || !wst->app || !wst->app->ai_panel) return 0;
    IdeApp& app = *wst->app;
    auto& st = *app.ai_panel;

    if (event == ALG_WE_WHEEL && info) {
        if (st.max_scroll_y <= 0.5f) return 0;
        const float step = 42.0f;
        st.scroll_y = std::clamp(st.scroll_y - info->delta * step, 0.0f, st.max_scroll_y);
        st.auto_scroll = (st.scroll_y >= st.max_scroll_y - 4.0f);
        alg_widget_invalidate(self);
        return 1;
    }
    if (event == ALG_WE_POINTER_DOWN && info) {
        const alg_rect b = alg_widget_get_bounds(self);
        const float wx = b.x + info->x;
        const float wy = b.y + info->y;
        // 1) 点消息复制图标
        for (const auto& [rc, idx] : st.copy_hit_rects) {
            if (rect_contains(rc, wx, wy) && idx < st.feed.size()) {
                const auto& entry = st.feed[idx];
                const std::string payload = !entry.text.empty() ? entry.text : entry.reasoning;
                if (!payload.empty() && app.window) {
                    (void)alg_clipboard_set_text(app.window, payload.c_str());
                    st.copied_idx = static_cast<int>(idx);
                    st.copied_at = std::chrono::steady_clock::now();
                    ensure_ai_poll_timer(app, st);
                    show_ide_toast(app, "已复制到剪贴板", 0);
                    alg_widget_invalidate(self);
                }
                return 1;
            }
        }
        // 2) 点折叠步骤组头展开/收起中间思考与工具流
        for (const auto& [rc, grp_key] : st.group_hit_rects) {
            if (rect_contains(rc, wx, wy)) {
                if (st.expanded_step_groups.count(grp_key)) st.expanded_step_groups.erase(grp_key);
                else st.expanded_step_groups.insert(grp_key);
                st.auto_scroll = false;
                alg_widget_invalidate(self);
                return 1;
            }
        }
        // 3) 点思考状态条展开/折叠完整思考过程
        for (const auto& [rc, idx] : st.think_hit_rects) {
            if (rect_contains(rc, wx, wy) && idx < st.feed.size()) {
                st.feed[idx].reasoning_expanded = !st.feed[idx].reasoning_expanded;
                st.auto_scroll = false;
                alg_widget_invalidate(self);
                return 1;
            }
        }
        // 4) 右侧滚动条拖动
        if (st.max_scroll_y > 0.5f && st.sb_track_rect.w > 0.0f &&
            wx >= st.sb_track_rect.x - 6.0f && wx <= st.sb_track_rect.x + st.sb_track_rect.w + 4.0f &&
            wy >= st.sb_track_rect.y && wy <= st.sb_track_rect.y + st.sb_track_rect.h) {
            st.dragging_sb = true;
            if (wy >= st.sb_thumb_rect.y && wy <= st.sb_thumb_rect.y + st.sb_thumb_rect.h) {
                st.drag_sb_offset = wy - st.sb_thumb_rect.y;
            } else {
                st.drag_sb_offset = st.sb_thumb_rect.h * 0.5f;
                const float avail = std::max(1.0f, st.sb_track_rect.h - st.sb_thumb_rect.h);
                const float ratio = std::clamp((wy - st.sb_track_rect.y - st.drag_sb_offset) / avail, 0.0f, 1.0f);
                st.scroll_y = ratio * st.max_scroll_y;
                st.auto_scroll = (st.scroll_y >= st.max_scroll_y - 4.0f);
                alg_widget_invalidate(self);
            }
            return 1;
        }
        return 0;
    }
    if (event == ALG_WE_POINTER_MOVE && info) {
        const alg_rect b = alg_widget_get_bounds(self);
        const float wx = b.x + info->x;
        const float wy = b.y + info->y;
        if (st.dragging_sb) {
            const float avail = std::max(1.0f, st.sb_track_rect.h - st.sb_thumb_rect.h);
            const float ratio = std::clamp((wy - st.sb_track_rect.y - st.drag_sb_offset) / avail, 0.0f, 1.0f);
            st.scroll_y = ratio * st.max_scroll_y;
            st.auto_scroll = (st.scroll_y >= st.max_scroll_y - 4.0f);
            alg_widget_invalidate(self);
            return 1;
        }
        int new_hover = -1;
        for (const auto& [rc, idx] : st.copy_hit_rects) {
            if (rect_contains(rc, wx, wy)) {
                new_hover = static_cast<int>(idx);
                break;
            }
        }
        if (new_hover != st.hover_copy_idx) {
            st.hover_copy_idx = new_hover;
            alg_widget_invalidate(self);
        }
        return 0;
    }
    if (event == ALG_WE_POINTER_LEAVE) {
        if (st.hover_copy_idx != -1) {
            st.hover_copy_idx = -1;
            alg_widget_invalidate(self);
        }
        return 0;
    }
    if (event == ALG_WE_CURSOR_QUERY && info) {
        const alg_rect b = alg_widget_get_bounds(self);
        const float wx = b.x + info->x;
        const float wy = b.y + info->y;
        for (const auto& [rc, _] : st.copy_hit_rects) {
            if (rect_contains(rc, wx, wy)) return ALG_CURSOR_HAND;
        }
        for (const auto& [rc, _] : st.group_hit_rects) {
            if (rect_contains(rc, wx, wy)) return ALG_CURSOR_HAND;
        }
        for (const auto& [rc, _] : st.think_hit_rects) {
            if (rect_contains(rc, wx, wy)) return ALG_CURSOR_HAND;
        }
        if (st.max_scroll_y > 0.5f && st.sb_track_rect.w > 0.0f &&
            wx >= st.sb_track_rect.x - 6.0f && wx <= st.sb_track_rect.x + st.sb_track_rect.w + 4.0f &&
            wy >= st.sb_track_rect.y && wy <= st.sb_track_rect.y + st.sb_track_rect.h) {
            return ALG_CURSOR_HAND;
        }
        return ALG_CURSOR_ARROW;
    }
    if (event == ALG_WE_POINTER_UP && st.dragging_sb) {
        st.dragging_sb = false;
        return 1;
    }

    if (event == ALG_WE_PAINT && info && info->canvas) {
        if (!st.has_styled || st.styled_light != app.light_theme) {
            refresh_ai_panel_theme(app);
        }
        auto* cv = info->canvas;
        const alg_rect b = alg_widget_get_bounds(self);
        const FeedPalette pal = make_feed_palette(app.light_theme);

        alg_canvas_fill_rect(cv, &b, pal.bg);
        st.copy_hit_rects.clear();
        st.think_hit_rects.clear();
        st.group_hit_rects.clear();
        if (b.w < 24.0f || b.h < 24.0f) return 1;

        const auto now_tp = std::chrono::steady_clock::now();
        if (st.copied_idx >= 0 &&
            std::chrono::duration_cast<std::chrono::milliseconds>(now_tp - st.copied_at).count() > 1500) {
            st.copied_idx = -1;
        }

        alg_canvas_push_clip_rect(cv, &b);

        constexpr float kPadX = 10.0f;
        constexpr float kPadY = 10.0f;
        constexpr float kGap = 8.0f;
        const float content_w = std::max(80.0f, b.w - kPadX * 2.0f - 8.0f);

        if (st.feed.empty() && !st.running) {
            st.content_h = 0.0f;
            st.max_scroll_y = 0.0f;
            st.scroll_y = 0.0f;
            st.sb_track_rect = {};
            st.sb_thumb_rect = {};
            alg_canvas_pop_clip(cv);
            return 1;
        }

        auto is_step_entry = [](const FeedEntry& e) noexcept -> bool {
            return e.kind == FeedEntry::Kind::Tool ||
                   (e.kind == FeedEntry::Kind::Assistant && e.text.empty());
        };

        // 第一遍：把连续的工具调用与无正文的中间思考收拢为一个可折叠步骤组（默认收缩）
        constexpr float kBodyLineH = 18.0f;
        constexpr float kReasonLineH = 16.0f;
        constexpr float kThinkRowH = 22.0f;
        constexpr float kGroupHdrH = 28.0f;

        struct MeasuredStepChild {
            size_t                   feed_idx = 0;
            float                    height = 0.0f;
            std::vector<std::string> reason_lines;
        };
        struct DisplayBlock {
            bool                           is_group = false;
            size_t                         start_idx = 0; // group key 或单条 feed 索引
            size_t                         end_idx = 0;
            bool                           expanded = false;
            bool                           group_running = false;
            bool                           group_all_ok = true;
            std::string                    group_summary;
            std::vector<MeasuredStepChild> step_children;
            float                          height = 0.0f;
            float                          think_hdr_h = 0.0f;
            float                          reason_h = 0.0f;
            float                          body_h = 0.0f;
            std::vector<std::string>       reason_lines;
            std::vector<std::string>       body_lines;
        };

        std::vector<DisplayBlock> blocks;
        float total_h = kPadY;

        for (size_t i = 0; i < st.feed.size();) {
            if (is_step_entry(st.feed[i])) {
                size_t j = i + 1;
                while (j < st.feed.size() && is_step_entry(st.feed[j])) ++j;

                DisplayBlock blk{};
                blk.is_group = true;
                blk.start_idx = i;
                blk.end_idx = j;
                blk.expanded = (st.expanded_step_groups.count(i) != 0u);

                size_t tool_cnt = 0;
                int64_t think_sec = 0;
                std::string active_tool;
                bool any_running = false;
                bool any_thinking = false;
                bool all_ok = true;

                for (size_t k = i; k < j; ++k) {
                    const auto& e = st.feed[k];
                    if (e.kind == FeedEntry::Kind::Tool) {
                        ++tool_cnt;
                        if (e.running) {
                            any_running = true;
                            active_tool = e.title;
                        } else if (!e.ok) {
                            all_ok = false;
                        }
                    } else {
                        if (e.running) {
                            any_running = true;
                            any_thinking = true;
                            if (e.started_at.time_since_epoch().count() > 0) {
                                think_sec += std::chrono::duration_cast<std::chrono::seconds>(now_tp - e.started_at).count();
                            }
                        } else {
                            think_sec += e.elapsed_sec;
                        }
                    }
                }
                const bool tail_active = st.running && (j == st.feed.size());
                blk.group_running = any_running || tail_active;
                blk.group_all_ok = all_ok;

                if (blk.group_running) {
                    const int64_t live_sec = (st.turn_started_at.time_since_epoch().count() > 0)
                        ? std::chrono::duration_cast<std::chrono::seconds>(now_tp - st.turn_started_at).count()
                        : think_sec;
                    if (!active_tool.empty()) {
                        blk.group_summary = "执行 " + active_tool;
                        if (tool_cnt > 1) blk.group_summary += " · 第 " + std::to_string(tool_cnt) + " 步";
                    } else if (any_thinking) {
                        blk.group_summary = tool_cnt > 0
                            ? ("思考中 · 已调用 " + std::to_string(tool_cnt) + " 次工具")
                            : "思考中";
                    } else {
                        blk.group_summary = !st.status_text.empty() ? st.status_text : "执行中";
                    }
                    blk.group_summary += "  " + format_elapsed(live_sec);
                } else {
                    if (tool_cnt > 0 && think_sec > 0) {
                        blk.group_summary = "已调用 " + std::to_string(tool_cnt) + " 次工具 · 思考 " + format_elapsed(think_sec);
                    } else if (tool_cnt > 0) {
                        blk.group_summary = "已调用 " + std::to_string(tool_cnt) + " 次工具";
                    } else {
                        blk.group_summary = "已思考 " + format_elapsed(think_sec);
                    }
                }
                blk.group_summary += blk.expanded ? "  v" : "  >";

                blk.height = kGroupHdrH;
                if (blk.expanded) {
                    const float inner_w = std::max(60.0f, content_w - 10.0f);
                    for (size_t k = i; k < j; ++k) {
                        const auto& e = st.feed[k];
                        MeasuredStepChild ch{};
                        ch.feed_idx = k;
                        if (e.kind == FeedEntry::Kind::Tool) {
                            ch.height = 24.0f;
                        } else {
                            ch.height = kThinkRowH;
                            if (e.reasoning_expanded && !e.reasoning.empty()) {
                                ch.reason_lines = wrap_utf8_lines(cv, self, e.reasoning, inner_w - 16.0f);
                                ch.height += static_cast<float>(ch.reason_lines.size()) * kReasonLineH + 4.0f;
                            }
                        }
                        blk.height += 4.0f + ch.height;
                        blk.step_children.push_back(std::move(ch));
                    }
                }

                total_h += blk.height + kGap;
                blocks.push_back(std::move(blk));
                i = j;
                continue;
            }

            const auto& entry = st.feed[i];
            DisplayBlock blk{};
            blk.is_group = false;
            blk.start_idx = i;
            blk.end_idx = i + 1;
            if (entry.kind == FeedEntry::Kind::User) {
                blk.body_lines = wrap_utf8_lines(cv, self, entry.text, content_w - 20.0f);
                blk.body_h = std::max(kBodyLineH, static_cast<float>(blk.body_lines.size()) * kBodyLineH);
                const float bot_pad = !entry.text.empty() ? 28.0f : 10.0f;
                blk.height = 24.0f + blk.body_h + bot_pad;
            } else if (entry.kind == FeedEntry::Kind::Assistant) {
                if (!entry.reasoning.empty()) {
                    blk.think_hdr_h = kThinkRowH;
                    if (entry.reasoning_expanded) {
                        blk.reason_lines = wrap_utf8_lines(cv, self, entry.reasoning, content_w - 24.0f);
                        blk.reason_h = static_cast<float>(blk.reason_lines.size()) * kReasonLineH + 6.0f;
                    }
                }
                blk.body_lines = wrap_utf8_lines(cv, self, entry.text, content_w - 20.0f);
                blk.body_h = std::max(kBodyLineH, static_cast<float>(blk.body_lines.size()) * kBodyLineH);
                const bool has_copy_footer = (!entry.text.empty() || !entry.reasoning.empty());
                blk.height = 24.0f + blk.think_hdr_h + blk.reason_h + blk.body_h + (has_copy_footer ? 28.0f : 10.0f);
            } else {
                blk.body_lines = wrap_utf8_lines(cv, self, entry.text, content_w - 38.0f);
                blk.body_h = std::max(kBodyLineH, static_cast<float>(blk.body_lines.size()) * kBodyLineH);
                blk.height = blk.body_h + 14.0f;
            }
            total_h += blk.height + kGap;
            blocks.push_back(std::move(blk));
            ++i;
        }

        const bool last_is_live_group = !blocks.empty() && blocks.back().is_group && blocks.back().group_running;
        const bool show_status = st.running && !st.status_text.empty() && !last_is_live_group;
        if (show_status) total_h += 28.0f + kGap;
        total_h += kPadY;

        st.content_h = total_h;
        st.max_scroll_y = std::max(0.0f, total_h - b.h);
        if (st.auto_scroll) {
            st.scroll_y = st.max_scroll_y;
        } else {
            st.scroll_y = std::clamp(st.scroll_y, 0.0f, st.max_scroll_y);
        }

        // 第二遍：按 scroll_y 绘制可视块
        float y = b.y + kPadY - st.scroll_y;
        const float x = b.x + kPadX;

        for (const auto& blk : blocks) {
            if (y + blk.height >= b.y - 4.0f && y <= b.y + b.h + 4.0f) {
                if (blk.is_group) {
                    const alg_rect hdr{x, y, content_w, kGroupHdrH};
                    st.group_hit_rects.push_back({hdr, blk.start_idx});
                    const alg_color bg = blk.group_running ? pal.accent_soft
                                                           : (blk.group_all_ok ? pal.card_bg : pal.err_bg);
                    const alg_color bd = blk.group_running ? pal.accent
                                                           : (blk.group_all_ok ? pal.card_border : pal.err_border);
                    const alg_color fg = blk.group_running ? pal.accent
                                                           : (blk.group_all_ok ? pal.text_dim : pal.err_fg);
                    alg_canvas_fill_round_rect(cv, &hdr, 6.0f, bg);
                    alg_canvas_stroke_round_rect(cv, &hdr, 6.0f, bd, 1.0f);

                    float tx = hdr.x + 8.0f;
                    std::string line;
                    if (blk.group_running) {
                        draw_thinking_dots(cv, tx, hdr.y + hdr.h * 0.5f, st.anim_tick, fg, true);
                        tx += 14.0f;
                        line = blk.group_summary;
                    } else {
                        line = std::string(blk.group_all_ok ? "✓ " : "✗ ") + blk.group_summary;
                    }
                    const std::string fit = ellipsize_utf8_width(cv, self, line, hdr.x + hdr.w - tx - 8.0f);
                    const alg_rect tr{tx, hdr.y, hdr.x + hdr.w - tx - 8.0f, hdr.h};
                    alg_canvas_draw_text_sized(cv, self, fit.c_str(), &tr, fg,
                                               ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.5f);

                    if (blk.expanded) {
                        float cy = y + kGroupHdrH + 4.0f;
                        const float cx = x + 10.0f;
                        const float cw = std::max(60.0f, content_w - 10.0f);
                        for (const auto& ch : blk.step_children) {
                            const auto& ce = st.feed[ch.feed_idx];
                            if (ce.kind == FeedEntry::Kind::Tool) {
                                const alg_rect pill{cx, cy, cw, ch.height};
                                const alg_color tbg = ce.running ? pal.warn_bg : (ce.ok ? pal.ok_bg : pal.err_bg);
                                const alg_color tbd = ce.running ? pal.warn_border : (ce.ok ? pal.ok_border : pal.err_border);
                                const alg_color tfg = ce.running ? pal.warn_fg : (ce.ok ? pal.ok_fg : pal.err_fg);
                                alg_canvas_fill_round_rect(cv, &pill, 5.0f, tbg);
                                alg_canvas_stroke_round_rect(cv, &pill, 5.0f, tbd, 1.0f);
                                float px = pill.x + 8.0f;
                                std::string tline;
                                if (ce.running) {
                                    draw_thinking_dots(cv, px, pill.y + pill.h * 0.5f, st.anim_tick, tfg, true);
                                    px += 14.0f;
                                    const int64_t sec = (ce.started_at.time_since_epoch().count() > 0)
                                        ? std::chrono::duration_cast<std::chrono::seconds>(now_tp - ce.started_at).count()
                                        : 0;
                                    tline = ce.title + "  " + format_elapsed(sec);
                                } else {
                                    tline = std::string(ce.ok ? "✓ " : "✗ ") + ce.title;
                                    if (!ce.detail.empty()) tline += "  ·  " + ce.detail;
                                }
                                const std::string tfit = ellipsize_utf8_width(cv, self, tline, pill.x + pill.w - px - 8.0f);
                                const alg_rect ttr{px, pill.y, pill.x + pill.w - px - 8.0f, pill.h};
                                alg_canvas_draw_text_sized(cv, self, tfit.c_str(), &ttr, tfg,
                                                           ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.0f);
                            } else {
                                const alg_rect trow{cx, cy, cw, kThinkRowH - 2.0f};
                                st.think_hit_rects.push_back({trow, ch.feed_idx});
                                const bool tnow = ce.running;
                                const int64_t sec = tnow
                                    ? (ce.started_at.time_since_epoch().count() > 0
                                           ? std::chrono::duration_cast<std::chrono::seconds>(now_tp - ce.started_at).count()
                                           : 0)
                                    : ce.elapsed_sec;
                                draw_thinking_dots(cv, trow.x + 2.0f, trow.y + trow.h * 0.5f, st.anim_tick,
                                                   tnow ? pal.accent : pal.text_muted, tnow);
                                std::string tlbl = (tnow ? "思考中 " : "已思考 ") + format_elapsed(sec);
                                if (!ce.reasoning.empty()) tlbl += ce.reasoning_expanded ? "  v" : "  >";
                                const alg_rect ttxt{trow.x + 16.0f, trow.y, trow.w - 16.0f, trow.h};
                                alg_canvas_draw_text_sized(cv, self, tlbl.c_str(), &ttxt,
                                                           tnow ? pal.text : pal.text_muted,
                                                           ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.0f);
                                if (!ch.reason_lines.empty()) {
                                    draw_wrapped_lines(cv, self, ch.reason_lines,
                                                       cx + 8.0f, cy + kThinkRowH, cw - 12.0f,
                                                       kReasonLineH, pal.text_muted, 11.0f);
                                }
                            }
                            cy += ch.height + 4.0f;
                        }
                    }
                } else {
                    const size_t i = blk.start_idx;
                    const auto& entry = st.feed[i];
                    if (entry.kind == FeedEntry::Kind::User) {
                        const alg_rect box{x, y, content_w, blk.height};
                        alg_canvas_fill_round_rect(cv, &box, 8.0f, pal.user_bg);
                        alg_canvas_stroke_round_rect(cv, &box, 8.0f, pal.user_border, 1.0f);

                        const alg_rect hdr{box.x + 10.0f, box.y + 5.0f, box.w - 20.0f, 16.0f};
                        alg_canvas_draw_text_weighted(cv, self, "你", &hdr, pal.accent,
                                                      ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 600);
                        draw_wrapped_lines(cv, self, blk.body_lines,
                                           box.x + 10.0f, box.y + 23.0f, box.w - 20.0f,
                                           kBodyLineH, pal.text);
                        if (!entry.text.empty()) {
                            const bool is_copied = (st.copied_idx == static_cast<int>(i));
                            const alg_rect cbtn{box.x + 8.0f, box.y + box.h - 24.0f, 20.0f, 20.0f};
                            st.copy_hit_rects.push_back({cbtn, i});
                            draw_copy_icon(cv, cbtn, pal.text_muted, st.hover_copy_idx == static_cast<int>(i),
                                           is_copied, pal.ok_fg);
                            if (is_copied) {
                                const alg_rect clbl{cbtn.x + cbtn.w + 4.0f, cbtn.y, 56.0f, cbtn.h};
                                alg_canvas_draw_text_sized(cv, self, "已复制", &clbl, pal.ok_fg,
                                                           ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.0f);
                            }
                        }
                    } else if (entry.kind == FeedEntry::Kind::Assistant) {
                        const alg_rect box{x, y, content_w, blk.height};
                        alg_canvas_fill_round_rect(cv, &box, 8.0f, pal.card_bg);
                        alg_canvas_stroke_round_rect(cv, &box, 8.0f, pal.card_border, 1.0f);

                        const alg_rect rail{box.x + 1.0f, box.y + 7.0f, 3.0f, std::max(8.0f, box.h - 14.0f)};
                        alg_canvas_fill_round_rect(cv, &rail, 1.5f, pal.accent);

                        const alg_rect hdr{box.x + 10.0f, box.y + 5.0f, box.w - 20.0f, 16.0f};
                        alg_canvas_draw_text_weighted(cv, self, "易镜 AI", &hdr, pal.accent,
                                                      ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 600);
                        const bool has_copy_payload = (!entry.text.empty() || !entry.reasoning.empty());

                        float cy = box.y + 23.0f;
                        if (blk.think_hdr_h > 0.0f) {
                            const alg_rect trow{box.x + 10.0f, cy, box.w - 20.0f, kThinkRowH - 2.0f};
                            st.think_hit_rects.push_back({trow, i});
                            draw_thinking_dots(cv, trow.x + 2.0f, trow.y + trow.h * 0.5f, st.anim_tick,
                                               pal.text_muted, false);
                            std::string tlbl = "已思考 " + format_elapsed(entry.elapsed_sec) +
                                               (entry.reasoning_expanded ? "  v" : "  >");
                            const alg_rect ttxt{trow.x + 16.0f, trow.y, trow.w - 16.0f, trow.h};
                            alg_canvas_draw_text_sized(cv, self, tlbl.c_str(), &ttxt, pal.text_muted,
                                                       ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.5f);
                            cy += blk.think_hdr_h;
                        }
                        if (!blk.reason_lines.empty()) {
                            draw_wrapped_lines(cv, self, blk.reason_lines,
                                               box.x + 12.0f, cy, box.w - 24.0f,
                                               kReasonLineH, pal.text_muted, 11.0f);
                            cy += blk.reason_h;
                        }
                        if (!blk.body_lines.empty()) {
                            draw_wrapped_lines(cv, self, blk.body_lines,
                                               box.x + 10.0f, cy, box.w - 20.0f,
                                               kBodyLineH, pal.text);
                        }
                        if (has_copy_payload) {
                            const bool is_copied = (st.copied_idx == static_cast<int>(i));
                            const alg_rect cbtn{box.x + 8.0f, box.y + box.h - 24.0f, 20.0f, 20.0f};
                            st.copy_hit_rects.push_back({cbtn, i});
                            draw_copy_icon(cv, cbtn, pal.text_muted, st.hover_copy_idx == static_cast<int>(i),
                                           is_copied, pal.ok_fg);
                            if (is_copied) {
                                const alg_rect clbl{cbtn.x + cbtn.w + 4.0f, cbtn.y, 56.0f, cbtn.h};
                                alg_canvas_draw_text_sized(cv, self, "已复制", &clbl, pal.ok_fg,
                                                           ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.0f);
                            }
                        }
                    } else {
                        const bool is_err = (entry.kind == FeedEntry::Kind::Error);
                        const alg_rect box{x, y, content_w, blk.height};
                        alg_canvas_fill_round_rect(cv, &box, 6.0f, is_err ? pal.err_bg : pal.accent_soft);
                        alg_canvas_stroke_round_rect(cv, &box, 6.0f, is_err ? pal.err_border : pal.accent, 1.0f);
                        if (!entry.text.empty()) {
                            const alg_rect cbtn{box.x + box.w - 24.0f, box.y + 4.0f, 20.0f, 20.0f};
                            st.copy_hit_rects.push_back({cbtn, i});
                            draw_copy_icon(cv, cbtn, is_err ? pal.err_fg : pal.accent,
                                           st.hover_copy_idx == static_cast<int>(i),
                                           st.copied_idx == static_cast<int>(i), pal.ok_fg);
                        }
                        draw_wrapped_lines(cv, self, blk.body_lines,
                                           box.x + 10.0f, box.y + 6.0f, box.w - 38.0f,
                                           kBodyLineH, is_err ? pal.err_fg : pal.accent);
                    }
                }
            }
            y += blk.height + kGap;
        }

        if (show_status) {
            const alg_rect sbox{x, y, content_w, 24.0f};
            alg_canvas_fill_round_rect(cv, &sbox, 6.0f, pal.accent_soft);
            draw_thinking_dots(cv, sbox.x + 8.0f, sbox.y + sbox.h * 0.5f, st.anim_tick, pal.accent, true);
            const int64_t sec = (st.turn_started_at.time_since_epoch().count() > 0)
                ? std::chrono::duration_cast<std::chrono::seconds>(now_tp - st.turn_started_at).count()
                : 0;
            const std::string sline = st.status_text + "  " + format_elapsed(sec);
            const alg_rect str{sbox.x + 22.0f, sbox.y, sbox.w - 30.0f, sbox.h};
            alg_canvas_draw_text_sized(cv, self, sline.c_str(), &str, pal.accent,
                                       ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.5f);
        }

        // 右侧细滚动条
        if (st.max_scroll_y > 0.5f && b.h > 28.0f) {
            const float track_h = b.h - 8.0f;
            const float thumb_h = std::clamp(track_h * (b.h / std::max(b.h, total_h)), 24.0f, track_h);
            const float ratio = st.scroll_y / st.max_scroll_y;
            const float thumb_y = b.y + 4.0f + ratio * (track_h - thumb_h);
            st.sb_track_rect = {b.x + b.w - 7.0f, b.y + 4.0f, 5.0f, track_h};
            st.sb_thumb_rect = {b.x + b.w - 7.0f, thumb_y, 5.0f, thumb_h};
            alg_canvas_fill_round_rect(cv, &st.sb_thumb_rect, 2.5f, pal.sb_thumb);
        } else {
            st.sb_track_rect = {};
            st.sb_thumb_rect = {};
        }

        alg_canvas_pop_clip(cv);
        return 1;
    }

    return 0;
}

constexpr float kAiHeaderH = 64.0f;
constexpr size_t kAiMaxPendingImages = 4u;

float compute_ai_composer_height(const IdeAiPanelState& st) noexcept {
    return st.pending_images.empty() ? 138.0f : 164.0f;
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

bool is_supported_image_ext(const fs::path& p) {
    std::string ext = core::fs_path_to_utf8(p.extension());
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".webp" || ext == ".bmp" || ext == ".gif";
}

#ifdef _WIN32
template <typename T>
struct ComPtrGuard {
    T* ptr = nullptr;
    ComPtrGuard() = default;
    ~ComPtrGuard() { reset(); }
    ComPtrGuard(const ComPtrGuard&) = delete;
    ComPtrGuard& operator=(const ComPtrGuard&) = delete;
    void reset(T* p = nullptr) noexcept {
        if (ptr) ptr->Release();
        ptr = p;
    }
    T** put() noexcept {
        reset();
        return &ptr;
    }
    T* operator->() const noexcept { return ptr; }
    explicit operator bool() const noexcept { return ptr != nullptr; }
};

struct CoInitGuard {
    HRESULT hr = E_FAIL;
    CoInitGuard() noexcept { hr = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); }
    ~CoInitGuard() {
        if (hr == S_OK || hr == S_FALSE) ::CoUninitialize();
    }
    bool ok() const noexcept { return SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE; }
};

constexpr UINT kAiMaxImageSide = 1600u;

bool wic_encode_source_to_png_attachment(IWICImagingFactory* factory,
                                         IWICBitmapSource* source,
                                         const std::string& label,
                                         core::AiImageAttachment& out_att,
                                         std::string& out_error) {
    if (!factory || !source) {
        out_error = "WIC 图像源无效。";
        return false;
    }
    UINT w = 0, h = 0;
    if (FAILED(source->GetSize(&w, &h)) || w == 0 || h == 0) {
        out_error = "无法读取图像尺寸。";
        return false;
    }

    ComPtrGuard<IWICBitmapScaler> scaler;
    IWICBitmapSource* encode_src = source;
    UINT out_w = w, out_h = h;
    if (w > kAiMaxImageSide || h > kAiMaxImageSide) {
        const double scale = static_cast<double>(kAiMaxImageSide) /
                             static_cast<double>(std::max(w, h));
        out_w = std::max<UINT>(1u, static_cast<UINT>(std::lround(static_cast<double>(w) * scale)));
        out_h = std::max<UINT>(1u, static_cast<UINT>(std::lround(static_cast<double>(h) * scale)));
        if (SUCCEEDED(factory->CreateBitmapScaler(scaler.put())) &&
            SUCCEEDED(scaler->Initialize(source, out_w, out_h, WICBitmapInterpolationModeFant))) {
            encode_src = scaler.ptr;
        } else {
            out_w = w;
            out_h = h;
        }
    }

    ComPtrGuard<IStream> mem_stream;
    if (FAILED(::CreateStreamOnHGlobal(nullptr, TRUE, mem_stream.put()))) {
        out_error = "创建内存流失败。";
        return false;
    }

    ComPtrGuard<IWICBitmapEncoder> encoder;
    if (FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put())) ||
        FAILED(encoder->Initialize(mem_stream.ptr, WICBitmapEncoderNoCache))) {
        out_error = "初始化 PNG 编码器失败。";
        return false;
    }

    ComPtrGuard<IWICBitmapFrameEncode> frame;
    if (FAILED(encoder->CreateNewFrame(frame.put(), nullptr)) ||
        FAILED(frame->Initialize(nullptr)) ||
        FAILED(frame->SetSize(out_w, out_h))) {
        out_error = "创建 PNG 编码帧失败。";
        return false;
    }

    WICPixelFormatGUID pix_fmt = GUID_WICPixelFormat32bppBGRA;
    (void)frame->SetPixelFormat(&pix_fmt);
    if (FAILED(frame->WriteSource(encode_src, nullptr)) ||
        FAILED(frame->Commit()) ||
        FAILED(encoder->Commit())) {
        out_error = "写入 PNG 图像数据失败。";
        return false;
    }

    HGLOBAL hglob = nullptr;
    if (FAILED(::GetHGlobalFromStream(mem_stream.ptr, &hglob)) || !hglob) {
        out_error = "获取 PNG 内存缓冲失败。";
        return false;
    }
    STATSTG stg{};
    if (FAILED(mem_stream->Stat(&stg, STATFLAG_NONAME))) {
        out_error = "读取 PNG 大小失败。";
        return false;
    }
    const uint64_t byte_len = stg.cbSize.QuadPart;
    if (byte_len == 0 || byte_len > 10u * 1024u * 1024u) {
        out_error = "编码后的图片体积无效或超过 10MB 上限。";
        return false;
    }
    const void* locked = ::GlobalLock(hglob);
    if (!locked) {
        out_error = "锁定 PNG 内存失败。";
        return false;
    }
    std::string b64 = core::base64_encode(
        static_cast<const uint8_t*>(locked), static_cast<size_t>(byte_len));
    ::GlobalUnlock(hglob);

    out_att.mime_type = "image/png";
    out_att.base64_data = std::move(b64);
    out_att.label = label.empty() ? "剪贴板截图.png" : label;
    out_att.width = static_cast<int32_t>(out_w);
    out_att.height = static_cast<int32_t>(out_h);
    return true;
}

bool wic_decode_bytes_to_png_attachment(const uint8_t* data,
                                        size_t size,
                                        const std::string& label,
                                        core::AiImageAttachment& out_att,
                                        std::string& out_error) {
    if (!data || size == 0 || size > 32u * 1024u * 1024u) {
        out_error = "图像字节流为空或超过限制。";
        return false;
    }
    CoInitGuard co;
    if (!co.ok()) {
        out_error = "COM 初始化失败。";
        return false;
    }
    ComPtrGuard<IWICImagingFactory> factory;
    if (FAILED(::CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(factory.put())))) {
        out_error = "无法创建 WIC 图像处理组件。";
        return false;
    }
    ComPtrGuard<IWICStream> wic_stream;
    if (FAILED(factory->CreateStream(wic_stream.put())) ||
        FAILED(wic_stream->InitializeFromMemory(
            const_cast<BYTE*>(reinterpret_cast<const BYTE*>(data)),
            static_cast<DWORD>(size)))) {
        out_error = "初始化 WIC 内存流失败。";
        return false;
    }
    ComPtrGuard<IWICBitmapDecoder> decoder;
    if (FAILED(factory->CreateDecoderFromStream(
            wic_stream.ptr, nullptr, WICDecodeMetadataCacheOnDemand, decoder.put()))) {
        out_error = "WIC 无法解码该图片格式。";
        return false;
    }
    ComPtrGuard<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, frame.put()))) {
        out_error = "读取图像首帧失败。";
        return false;
    }
    return wic_encode_source_to_png_attachment(factory.ptr, frame.ptr, label, out_att, out_error);
}

bool pick_ai_image_files_win32(IdeApp& app, std::vector<std::string>& out_paths) {
    out_paths.clear();
    CoInitGuard co;
    if (!co.ok()) return false;
    ComPtrGuard<IFileOpenDialog> dlg;
    if (FAILED(::CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(dlg.put())))) {
        return false;
    }
    DWORD opts = 0;
    if (SUCCEEDED(dlg->GetOptions(&opts))) {
        (void)dlg->SetOptions(opts | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_ALLOWMULTISELECT);
    }
    static constexpr COMDLG_FILTERSPEC kSpecs[] = {
        {L"图片文件 (*.png;*.jpg;*.jpeg;*.webp;*.bmp)", L"*.png;*.jpg;*.jpeg;*.webp;*.bmp"},
        {L"所有文件 (*.*)", L"*.*"},
    };
    (void)dlg->SetFileTypes(2u, kSpecs);
    (void)dlg->SetFileTypeIndex(1u);
    (void)dlg->SetTitle(L"选择要附带给 AI 的图片");

    HWND owner = app.window ? static_cast<HWND>(alg_window_native_handle(app.window)) : nullptr;
    if (FAILED(dlg->Show(owner))) return false;

    ComPtrGuard<IShellItemArray> items;
    if (FAILED(dlg->GetResults(items.put()))) return false;
    DWORD count = 0;
    if (FAILED(items->GetCount(&count))) return false;
    for (DWORD i = 0; i < count && out_paths.size() < kAiMaxPendingImages; ++i) {
        ComPtrGuard<IShellItem> item;
        if (FAILED(items->GetItemAt(i, item.put()))) continue;
        PWSTR wpath = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &wpath)) && wpath) {
            out_paths.push_back(core::fs_path_to_utf8(fs::path(wpath)));
            ::CoTaskMemFree(wpath);
        }
    }
    return !out_paths.empty();
}
#endif

bool load_image_file_attachment_ui(const std::string& path_utf8,
                                   core::AiImageAttachment& out_att,
                                   std::string& out_error) {
    const fs::path p = core::utf8_to_fs_path(path_utf8);
    const std::string leaf = core::fs_path_to_utf8(p.filename());
#ifdef _WIN32
    std::string ext = core::fs_path_to_utf8(p.extension());
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const bool is_bmp = (ext == ".bmp");

    CoInitGuard co;
    ComPtrGuard<IWICImagingFactory> factory;
    if (co.ok() && SUCCEEDED(::CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                                IID_PPV_ARGS(factory.put())))) {
        ComPtrGuard<IWICBitmapDecoder> decoder;
        if (SUCCEEDED(factory->CreateDecoderFromFilename(
                p.wstring().c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, decoder.put()))) {
            ComPtrGuard<IWICBitmapFrameDecode> frame;
            if (SUCCEEDED(decoder->GetFrame(0, frame.put()))) {
                UINT w = 0, h = 0;
                const bool got_sz = SUCCEEDED(frame->GetSize(&w, &h));
                std::error_code ec;
                const uintmax_t fsz = fs::file_size(p, ec);
                const bool need_transcode = is_bmp || (got_sz && (w > kAiMaxImageSide || h > kAiMaxImageSide)) ||
                                            (!ec && fsz > 4u * 1024u * 1024u);
                if (need_transcode) {
                    if (wic_encode_source_to_png_attachment(factory.ptr, frame.ptr, leaf, out_att, out_error)) {
                        return true;
                    }
                }
            }
        }
    }
#endif
    return core::encode_image_file_to_attachment(path_utf8, out_att, out_error, leaf);
}

void layout_ai_panel(IdeApp& app);

void refresh_ai_telemetry_ui(IdeApp& app) {
    if (!app.ai_panel) return;
    auto& st = *app.ai_panel;
    const bool lt = app.light_theme;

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

void refresh_ai_pending_images_ui(IdeApp& app) {
    if (!app.ai_panel) return;
    auto& st = *app.ai_panel;
    const bool has_imgs = !st.pending_images.empty();
    if (st.img_chip_lbl) {
        alg_widget_set_visible(st.img_chip_lbl, has_imgs ? 1 : 0);
        if (has_imgs) {
            std::string summary = "附图(" + std::to_string(st.pending_images.size()) + ")：";
            const auto& first = st.pending_images.front();
            summary += first.label.empty() ? "图片" : first.label;
            if (first.width > 0 && first.height > 0) {
                summary += " " + std::to_string(first.width) + "×" + std::to_string(first.height);
            }
            if (st.pending_images.size() > 1u) {
                summary += " 等";
            }
            alg_widget_set_text(st.img_chip_lbl, summary.c_str());

            std::string tip = "待随下条消息发送的图片附件：";
            for (const auto& img : st.pending_images) {
                tip += "\n- " + (img.label.empty() ? std::string("图片") : img.label);
                if (img.width > 0 && img.height > 0) {
                    tip += " (" + std::to_string(img.width) + "×" + std::to_string(img.height) + ")";
                }
            }
            algui_tooltip_attach(st.img_chip_lbl, tip.c_str());
        }
    }
    if (st.btn_clear_img) {
        alg_widget_set_visible(st.btn_clear_img, has_imgs ? 1 : 0);
        alg_widget_set_enabled(st.btn_clear_img, st.running ? 0 : 1);
    }
    layout_ai_panel(app);
    if (st.root) alg_widget_invalidate(st.root);
}

void append_pending_image_attachments(IdeApp& app, std::vector<core::AiImageAttachment>&& added) {
    if (!app.ai_panel || added.empty()) return;
    auto& st = *app.ai_panel;
    size_t accepted = 0;
    for (auto& img : added) {
        if (st.pending_images.size() >= kAiMaxPendingImages) break;
        st.pending_images.push_back(std::move(img));
        ++accepted;
    }
    if (accepted == 0) {
        show_ide_toast(app, "单条消息最多附带 4 张图片，请先清除后再添加。", 1);
        return;
    }
    refresh_ai_pending_images_ui(app);
    const auto* prof = core::active_ai_profile(st.settings);
    if (!prof || !prof->supports_vision) {
        show_ide_toast(app, "已添加附图（当前模型未勾选「支持图片(视觉)」，可在设置中开启）。", 1);
    } else {
        const auto& last = st.pending_images.back();
        std::string msg = "已添加附图：" + last.label;
        if (last.width > 0 && last.height > 0) {
            msg += " (" + std::to_string(last.width) + "×" + std::to_string(last.height) + ")";
        }
        show_ide_toast(app, msg, 0);
    }
}

void open_ai_image_picker(IdeApp& app) {
    if (!app.ai_panel || app.ai_panel->running) return;
    if (app.ai_panel->pending_images.size() >= kAiMaxPendingImages) {
        show_ide_toast(app, "单条消息最多附带 4 张图片，请先点击「清图」。", 1);
        return;
    }
#ifdef _WIN32
    std::vector<std::string> paths;
    if (!pick_ai_image_files_win32(app, paths)) return;
    std::vector<core::AiImageAttachment> loaded;
    std::string last_err;
    for (const auto& path : paths) {
        core::AiImageAttachment att;
        std::string err;
        if (load_image_file_attachment_ui(path, att, err)) {
            loaded.push_back(std::move(att));
        } else {
            last_err = err;
        }
    }
    if (!loaded.empty()) {
        append_pending_image_attachments(app, std::move(loaded));
    } else if (!last_err.empty()) {
        show_ide_toast(app, "加载图片失败：" + last_err, 2);
    }
#else
    (void)open_ide_file_dialog(
        app, ALGUI_FILE_DLG_OPEN, "选择图片",
        "图片文件 (*.png;*.jpg;*.jpeg;*.webp;*.bmp)|*.png;*.jpg;*.jpeg;*.webp;*.bmp|所有文件 (*.*)|*.*",
        [&app](const std::string& path) {
            core::AiImageAttachment att;
            std::string err;
            if (load_image_file_attachment_ui(path, att, err)) {
                std::vector<core::AiImageAttachment> one;
                one.push_back(std::move(att));
                append_pending_image_attachments(app, std::move(one));
            } else {
                show_ide_toast(app, "加载图片失败：" + err, 2);
            }
        },
        true, app.window, nullptr, "png");
#endif
}

#ifdef _WIN32
bool try_paste_clipboard_images(IdeApp& app) {
    if (!app.ai_panel || app.ai_panel->running) return false;

    std::vector<std::string> dropped_image_paths;
    std::vector<uint8_t> raw_png_bytes;
    std::vector<uint8_t> raw_dib_bytes;

    {
        if (!::OpenClipboard(nullptr)) return false;
        struct ClipGuard {
            ~ClipGuard() { ::CloseClipboard(); }
        } clip_guard;

        if (::IsClipboardFormatAvailable(CF_HDROP)) {
            if (HANDLE h = ::GetClipboardData(CF_HDROP)) {
                HDROP hdrop = static_cast<HDROP>(h);
                const UINT cnt = ::DragQueryFileW(hdrop, 0xFFFFFFFFu, nullptr, 0);
                for (UINT i = 0; i < cnt && dropped_image_paths.size() < kAiMaxPendingImages; ++i) {
                    const UINT len = ::DragQueryFileW(hdrop, i, nullptr, 0);
                    if (len == 0 || len > 4096u) continue;
                    std::wstring wbuf(len + 1u, L'\0');
                    if (::DragQueryFileW(hdrop, i, wbuf.data(), len + 1u) > 0) {
                        wbuf.resize(len);
                        fs::path fp(wbuf);
                        if (is_supported_image_ext(fp)) {
                            dropped_image_paths.push_back(core::fs_path_to_utf8(fp));
                        }
                    }
                }
            }
        } else if (!::IsClipboardFormatAvailable(CF_UNICODETEXT)) {
            // 仅当剪贴板无纯文本时拦截位图，避免劫持 Word/Excel 等同时写文本与位图的正常粘贴
            static const UINT kFmtPng = ::RegisterClipboardFormatW(L"PNG");
            if (kFmtPng != 0 && ::IsClipboardFormatAvailable(kFmtPng)) {
                if (HGLOBAL h = static_cast<HGLOBAL>(::GetClipboardData(kFmtPng))) {
                    const SIZE_T sz = ::GlobalSize(h);
                    if (sz > 0 && sz <= 32u * 1024u * 1024u) {
                        if (const void* p = ::GlobalLock(h)) {
                            raw_png_bytes.assign(static_cast<const uint8_t*>(p),
                                                 static_cast<const uint8_t*>(p) + sz);
                            ::GlobalUnlock(h);
                        }
                    }
                }
            } else if (::IsClipboardFormatAvailable(CF_DIB)) {
                if (HGLOBAL h = static_cast<HGLOBAL>(::GetClipboardData(CF_DIB))) {
                    const SIZE_T sz = ::GlobalSize(h);
                    if (sz >= sizeof(BITMAPINFOHEADER) && sz <= 48u * 1024u * 1024u) {
                        if (const void* p = ::GlobalLock(h)) {
                            raw_dib_bytes.assign(static_cast<const uint8_t*>(p),
                                                 static_cast<const uint8_t*>(p) + sz);
                            ::GlobalUnlock(h);
                        }
                    }
                }
            }
        }
    }

    if (!dropped_image_paths.empty()) {
        std::vector<core::AiImageAttachment> loaded;
        std::string last_err;
        for (const auto& fp : dropped_image_paths) {
            core::AiImageAttachment att;
            std::string err;
            if (load_image_file_attachment_ui(fp, att, err)) {
                loaded.push_back(std::move(att));
            } else {
                last_err = err;
            }
        }
        if (!loaded.empty()) {
            append_pending_image_attachments(app, std::move(loaded));
            return true;
        }
        if (!last_err.empty()) {
            show_ide_toast(app, "粘贴图片文件失败：" + last_err, 2);
            return true;
        }
        return false;
    }

    if (!raw_png_bytes.empty()) {
        core::AiImageAttachment att;
        std::string err;
        if (wic_decode_bytes_to_png_attachment(raw_png_bytes.data(), raw_png_bytes.size(),
                                               "剪贴板截图.png", att, err)) {
            std::vector<core::AiImageAttachment> one;
            one.push_back(std::move(att));
            append_pending_image_attachments(app, std::move(one));
            return true;
        }
        show_ide_toast(app, "解析剪贴板 PNG 失败：" + err, 2);
        return true;
    }

    if (!raw_dib_bytes.empty()) {
        BITMAPINFOHEADER bih{};
        std::memcpy(&bih, raw_dib_bytes.data(), sizeof(bih));
        if (bih.biSize < sizeof(BITMAPINFOHEADER) || bih.biSize > raw_dib_bytes.size()) {
            show_ide_toast(app, "剪贴板位图头无效。", 2);
            return true;
        }
        uint32_t palette_bytes = 0;
        if (bih.biBitCount <= 8) {
            const uint32_t colors = bih.biClrUsed ? bih.biClrUsed : (1u << bih.biBitCount);
            palette_bytes = colors * sizeof(RGBQUAD);
        } else if (bih.biCompression == BI_BITFIELDS && bih.biSize == sizeof(BITMAPINFOHEADER)) {
            palette_bytes = 3u * sizeof(DWORD);
        }
        const uint64_t off_bits = sizeof(BITMAPFILEHEADER) + static_cast<uint64_t>(bih.biSize) + palette_bytes;
        const uint64_t total_sz = sizeof(BITMAPFILEHEADER) + raw_dib_bytes.size();
        if (off_bits > total_sz || total_sz > 64ull * 1024ull * 1024ull) {
            show_ide_toast(app, "剪贴板位图数据超出限制。", 2);
            return true;
        }
        BITMAPFILEHEADER bfh{};
        bfh.bfType = 0x4D42u;
        bfh.bfSize = static_cast<DWORD>(total_sz);
        bfh.bfOffBits = static_cast<DWORD>(off_bits);
        std::vector<uint8_t> bmp(static_cast<size_t>(total_sz));
        std::memcpy(bmp.data(), &bfh, sizeof(bfh));
        std::memcpy(bmp.data() + sizeof(bfh), raw_dib_bytes.data(), raw_dib_bytes.size());

        core::AiImageAttachment att;
        std::string err;
        if (wic_decode_bytes_to_png_attachment(bmp.data(), bmp.size(), "剪贴板截图.png", att, err)) {
            std::vector<core::AiImageAttachment> one;
            one.push_back(std::move(att));
            append_pending_image_attachments(app, std::move(one));
            return true;
        }
        show_ide_toast(app, "解析剪贴板截图失败：" + err, 2);
        return true;
    }

    return false;
}
#endif

constexpr uint32_t kAiRootMagic = 0x45434152u; // 'ECAR'

struct AiRootWidgetState {
    uint32_t magic = 0;
    IdeApp*  app = nullptr;
};

void set_widget_bounds_if_changed(alg_widget w, const alg_rect& r) {
    if (!w) return;
    const alg_rect cur = alg_widget_get_bounds(w);
    if (std::fabs(cur.x - r.x) <= 0.25f && std::fabs(cur.y - r.y) <= 0.25f &&
        std::fabs(cur.w - r.w) <= 0.25f && std::fabs(cur.h - r.h) <= 0.25f) {
        return;
    }
    alg_widget_set_bounds(w, &r);
}

void layout_ai_panel(IdeApp& app) {
    if (!app.ai_panel || !app.ai_panel->root) return;
    auto& st = *app.ai_panel;

    alg_rect b = alg_widget_get_bounds(st.root);
    if (app.slot_ai) {
        const alg_rect pb = alg_widget_get_bounds(app.slot_ai);
        if (pb.w > 0.5f && pb.h > 0.5f) {
            set_widget_bounds_if_changed(st.root, pb);
            b = pb;
        }
    }
    if (b.w <= 1.0f || b.h <= 1.0f) return;

    constexpr float kPadX = 8.0f;
    constexpr float kBtnGap = 6.0f;
    const float comp_h = compute_ai_composer_height(st);

    const float x0 = b.x;
    const float y0 = b.y;
    const float w = b.w;
    const float h = b.h;
    const float inner_x = x0 + kPadX;
    const float inner_w = std::max(0.0f, w - kPadX * 2.0f);

    // 1) 顶栏：一键模型切换下拉框 + 4 均分按钮
    set_widget_bounds_if_changed(st.model_combo, {inner_x, y0 + 6.0f, inner_w, 24.0f});
    const float avail_btns = std::max(0.0f, inner_w - kBtnGap * 3.0f);
    const float bw1 = std::floor(avail_btns / 4.0f);
    const float bw2 = std::floor(avail_btns / 4.0f);
    const float bw3 = std::floor(avail_btns / 4.0f);
    const float bw4 = std::max(0.0f, avail_btns - bw1 - bw2 - bw3);
    const float btn_y = y0 + 34.0f;
    float bx = inner_x;
    set_widget_bounds_if_changed(st.btn_settings, {bx, btn_y, bw1, 24.0f});
    bx += bw1 + kBtnGap;
    set_widget_bounds_if_changed(st.btn_history, {bx, btn_y, bw2, 24.0f});
    bx += bw2 + kBtnGap;
    set_widget_bounds_if_changed(st.btn_undo, {bx, btn_y, bw3, 24.0f});
    bx += bw3 + kBtnGap;
    set_widget_bounds_if_changed(st.btn_new, {bx, btn_y, bw4, 24.0f});

    // 2) 底栏：遥测/上下文条 + 可选附图条 + 多行输入框 + [+ 图片]/提示/继续/发送
    const float comp_y = std::max(y0 + kAiHeaderH + 1.0f, y0 + h - comp_h);
    const float compact_w = std::min(44.0f, std::max(36.0f, inner_w * 0.22f));
    const float tele_w = std::max(0.0f, inner_w - compact_w - 6.0f);
    set_widget_bounds_if_changed(st.telemetry_lbl, {inner_x, comp_y + 4.0f, tele_w, 20.0f});
    set_widget_bounds_if_changed(st.btn_compact, {inner_x + inner_w - compact_w, comp_y + 4.0f, compact_w, 20.0f});

    float cur_y = comp_y + 28.0f;
    const bool has_imgs = !st.pending_images.empty();
    if (st.img_chip_lbl) alg_widget_set_visible(st.img_chip_lbl, has_imgs ? 1 : 0);
    if (st.btn_clear_img) alg_widget_set_visible(st.btn_clear_img, has_imgs ? 1 : 0);
    if (has_imgs) {
        const float clr_w = 44.0f;
        const float chip_w = std::max(0.0f, inner_w - clr_w - 6.0f);
        set_widget_bounds_if_changed(st.img_chip_lbl, {inner_x, cur_y, chip_w, 20.0f});
        set_widget_bounds_if_changed(st.btn_clear_img, {inner_x + inner_w - clr_w, cur_y, clr_w, 20.0f});
        cur_y += 26.0f;
    }

    set_widget_bounds_if_changed(st.input_edit, {inner_x, cur_y, inner_w, 66.0f});
    const float act_y = cur_y + 72.0f;

    float send_w = std::min(68.0f, std::max(50.0f, std::floor(inner_w * 0.30f)));
    send_w = std::min(send_w, inner_w);
    const float send_x = inner_x + inner_w - send_w;

    const float img_btn_w = inner_w >= 140.0f ? 56.0f : 44.0f;
    if (st.btn_add_img) {
        set_widget_bounds_if_changed(st.btn_add_img, {inner_x, act_y, img_btn_w, 26.0f});
    }
    const float left_after_img = inner_x + img_btn_w + 6.0f;

    const bool show_cont = !st.running && st.hit_max_turns && st.btn_continue != 0;
    float cont_w = 0.0f;
    if (st.btn_continue) {
        alg_widget_set_visible(st.btn_continue, show_cont ? 1 : 0);
        if (show_cont) {
            cont_w = std::min(58.0f, std::max(44.0f, send_x - left_after_img - 6.0f));
            set_widget_bounds_if_changed(st.btn_continue, {send_x - cont_w - 6.0f, act_y, cont_w, 26.0f});
        }
    }
    const float right_edge = show_cont ? (send_x - cont_w - 12.0f) : (send_x - 6.0f);
    const float hint_w = std::max(0.0f, right_edge - left_after_img);
    if (st.hint_lbl) {
        const bool show_status = (st.running || st.hit_max_turns) && hint_w >= 46.0f;
        alg_widget_set_visible(st.hint_lbl, show_status ? 1 : 0);
        set_widget_bounds_if_changed(st.hint_lbl, {left_after_img, act_y, hint_w, 26.0f});
    }
    set_widget_bounds_if_changed(st.btn_send, {send_x, act_y, send_w, 26.0f});

    // 3) 中央可滚动对话流区（完整承接全部剩余垂直空间）
    const float feed_y = y0 + kAiHeaderH + 1.0f;
    const float feed_h = std::max(0.0f, (comp_y - 1.0f) - feed_y);
    set_widget_bounds_if_changed(st.feed_view, {x0, feed_y, w, feed_h});
}

int32_t ALG_CALL ai_panel_root_proc(alg_widget self, int32_t event,
                                    const alg_widget_event_info* info, void*) {
    auto* wst = static_cast<AiRootWidgetState*>(alg_widget_user_data(self));
    if (!wst) return 0;
    if (event == ALG_WE_INIT) {
        new (wst) AiRootWidgetState{};
        wst->magic = kAiRootMagic;
        alg_widget_set_clip_children(self, 1);
        return 1;
    }
    if (event == ALG_WE_DESTROY) {
        wst->~AiRootWidgetState();
        return 1;
    }
    if (wst->magic != kAiRootMagic || !wst->app || !wst->app->ai_panel) return 0;
    IdeApp& app = *wst->app;
    auto& st = *app.ai_panel;

    if (event == ALG_WE_RESIZE) {
        layout_ai_panel(app);
        return 1;
    }
    if (event == ALG_WE_PAINT && info && info->canvas) {
        if (!st.has_styled || st.styled_light != app.light_theme) {
            refresh_ai_panel_theme(app);
        }
        layout_ai_panel(app);

        auto* cv = info->canvas;
        const alg_rect b = alg_widget_get_bounds(self);
        const bool lt = app.light_theme;
        const alg_color panel_bg  = lt ? alg_color{245, 245, 248, 255} : alg_color{34, 34, 36, 255};
        const alg_color header_bg = lt ? alg_color{239, 239, 244, 255} : alg_color{38, 38, 41, 255};
        const alg_color sep_col   = lt ? alg_color{210, 210, 220, 255} : alg_color{56, 56, 62, 255};

        const float comp_h = compute_ai_composer_height(st);
        const float comp_y = std::max(b.y + kAiHeaderH + 1.0f, b.y + b.h - comp_h);

        alg_canvas_fill_rect(cv, &b, panel_bg);
        const alg_rect hdr_r{b.x, b.y, b.w, std::min(kAiHeaderH, b.h)};
        alg_canvas_fill_rect(cv, &hdr_r, header_bg);
        const alg_rect hsep_r{b.x, b.y + kAiHeaderH, b.w, 1.0f};
        alg_canvas_fill_rect(cv, &hsep_r, sep_col);
        const alg_rect csep_r{b.x, comp_y - 1.0f, b.w, 1.0f};
        alg_canvas_fill_rect(cv, &csep_r, sep_col);
        const alg_rect comp_r{b.x, comp_y, b.w, std::max(0.0f, b.y + b.h - comp_y)};
        alg_canvas_fill_rect(cv, &comp_r, header_bg);
        return 1;
    }
    return 0;
}

void ensure_ai_panel_classes_registered(alg_engine engine) {
    static bool registered = false;
    if (registered || !engine) return;
    alg_widget_class feed_cls{};
    feed_cls.struct_size = sizeof(feed_cls);
    feed_cls.class_name_utf8 = "easycore.ai_chat_feed";
    feed_cls.user_data_size = static_cast<uint32_t>(sizeof(AiFeedWidgetState));
    feed_cls.flags = ALG_WCF_INTERACTIVE;
    feed_cls.cursor = ALG_CURSOR_ARROW;
    feed_cls.proc = &ai_feed_proc;
    const bool ok_feed = alg_widget_class_register(engine, &feed_cls) != 0;

    alg_widget_class root_cls{};
    root_cls.struct_size = sizeof(root_cls);
    root_cls.class_name_utf8 = "easycore.ai_panel_root";
    root_cls.user_data_size = static_cast<uint32_t>(sizeof(AiRootWidgetState));
    root_cls.flags = 0u;
    root_cls.cursor = ALG_CURSOR_ARROW;
    root_cls.proc = &ai_panel_root_proc;
    const bool ok_root = alg_widget_class_register(engine, &root_cls) != 0;

    if (ok_feed && ok_root) {
        registered = true;
    }
}

void trigger_send_or_stop(IdeApp& app) {
    if (!app.ai_panel) return;
    if (app.ai_panel->running) {
        stop_ai_panel_turn(app);
        return;
    }
    const char* raw = app.ai_panel->input_edit ? alg_widget_get_text(app.ai_panel->input_edit) : "";
    const std::string prompt = trim_copy(raw ? raw : "");
    if (prompt.empty() && app.ai_panel->pending_images.empty()) {
        show_ide_toast(app, "请先输入需求或附带图片后再发送。", 1);
        return;
    }
    if (start_ai_panel_turn(app, prompt)) {
        if (app.ai_panel->input_edit) alg_widget_set_text(app.ai_panel->input_edit, "");
    }
}

} // namespace

void refresh_ai_panel_header(IdeApp& app) {
    if (!app.ai_panel) return;
    auto& st = *app.ai_panel;
    const bool lt = app.light_theme;

    core::sync_ai_settings_active_fields(st.settings);

    const bool has_model = !trim_copy(st.settings.model).empty();
    const bool has_url = !trim_copy(st.settings.base_url).empty();

    if (st.model_combo) {
        st.profile_combo_labels.clear();
        st.profile_combo_ids.clear();
        int32_t active_idx = 0;

        for (size_t i = 0; i < st.settings.profiles.size(); ++i) {
            const auto& p = st.settings.profiles[i];
            const bool p_ok = !trim_copy(p.base_url).empty() && !trim_copy(p.model).empty();
            std::string item = p_ok ? "● " : "○ ";
            const std::string p_name = trim_copy(p.name);
            const std::string p_model = trim_copy(p.model);
            if (!p_name.empty() && !p_model.empty() && p_name != p_model) {
                item += p_name + " · " + p_model;
            } else if (!p_model.empty()) {
                item += p_model;
            } else if (!p_name.empty()) {
                item += p_name + "（未配置）";
            } else {
                item += "未配置 API（点击「设置」）";
            }
            if (p.supports_vision) item += " [图]";
            st.profile_combo_labels.push_back(std::move(item));
            st.profile_combo_ids.push_back(p.id);
            if (p.id == st.settings.active_profile_id) {
                active_idx = static_cast<int32_t>(i);
            }
        }
        if (st.profile_combo_labels.empty()) {
            st.profile_combo_labels.push_back("○ 未配置 API（点击「设置」）");
            st.profile_combo_ids.push_back({});
        }

        st.model_combo_syncing = true;
        const alg_item_model m = make_string_vec_model(&st.profile_combo_labels);
        algui_combo_box_set_model(st.model_combo, &m);
        algui_combo_box_set_selected(st.model_combo, active_idx);
        st.model_combo_syncing = false;

        style_ai_model_combo(st.model_combo, lt, has_model && has_url);
        alg_widget_set_enabled(st.model_combo, st.running ? 0 : 1);

        if (const auto* ap = core::active_ai_profile(st.settings)) {
            std::string tip = "当前模型预设：" + (ap->name.empty() ? ap->id : ap->name) +
                              "\n模型：" + (ap->model.empty() ? std::string("未设置") : ap->model) +
                              "\n协议：" + ap->protocol +
                              " · 上下文上限：" + format_compact_tokens(ap->context_window) +
                              (ap->supports_vision ? " · 支持视觉" : " · 仅文本");
            if (!ap->reasoning_effort.empty() && ap->reasoning_effort != "auto") {
                tip += " · 思考强度：" + ap->reasoning_effort;
            }
            tip += "\n下拉可直接切换模型且保留对话历史。";
            algui_tooltip_attach(st.model_combo, tip.c_str());
        }
    }

    const bool can_undo = !st.running && st.session.can_undo_last_turn();
    if (st.btn_undo) alg_widget_set_enabled(st.btn_undo, can_undo ? 1 : 0);
    if (st.btn_history) alg_widget_set_enabled(st.btn_history, st.running ? 0 : 1);
    if (st.btn_new) alg_widget_set_enabled(st.btn_new, st.running ? 0 : 1);
    if (st.btn_settings) alg_widget_set_enabled(st.btn_settings, st.running ? 0 : 1);
    if (st.btn_add_img) alg_widget_set_enabled(st.btn_add_img, st.running ? 0 : 1);
    if (st.btn_clear_img) alg_widget_set_enabled(st.btn_clear_img, st.running ? 0 : 1);

    if (st.btn_continue) {
        style_ai_compact_btn(st.btn_continue, lt, true, false);
        alg_widget_set_visible(st.btn_continue, (!st.running && st.hit_max_turns) ? 1 : 0);
    }
    if (st.btn_send) {
        alg_widget_set_text(st.btn_send, st.running ? "停止" : "发送");
        style_ai_compact_btn(st.btn_send, lt, !st.running && !st.hit_max_turns, st.running);
        algui_tooltip_attach(st.btn_send,
                             st.running ? "停止当前生成（Ctrl+Enter）"
                                        : "发送消息（Ctrl+Enter）\n输入框支持 Ctrl+V 直接粘贴截图");
    }
    if (st.hint_lbl) {
        alg_widget_set_text(st.hint_lbl,
                            st.running ? (st.compacting ? "压缩历史中…" : "AI 运行中")
                                       : (st.hit_max_turns ? "任务已暂停，可点继续" : ""));
    }
    refresh_ai_telemetry_ui(app);
    refresh_ai_pending_images_ui(app);
}

void refresh_ai_panel_theme(IdeApp& app) {
    if (!app.ai_panel) return;
    auto& st = *app.ai_panel;
    const bool lt = app.light_theme;
    st.has_styled = true;
    st.styled_light = lt;

    const alg_color muted_fg = lt ? alg_color{128, 128, 142, 255} : alg_color{138, 138, 148, 255};
    const alg_color chip_fg  = lt ? alg_color{86, 73, 176, 255}   : alg_color{168, 156, 245, 255};
    if (st.hint_lbl) alg_widget_set_style_color_all(st.hint_lbl, ALG_STYLE_TEXT_COLOR, muted_fg);
    if (st.img_chip_lbl) alg_widget_set_style_color_all(st.img_chip_lbl, ALG_STYLE_TEXT_COLOR, chip_fg);

    style_ai_compact_btn(st.btn_settings, lt, false, false);
    style_ai_compact_btn(st.btn_history, lt, false, false);
    style_ai_compact_btn(st.btn_undo, lt, false, false);
    style_ai_compact_btn(st.btn_new, lt, false, false);
    style_ai_compact_btn(st.btn_compact, lt, false, false);
    style_ai_compact_btn(st.btn_clear_img, lt, false, false);
    style_ai_compact_btn(st.btn_add_img, lt, false, false);
    style_ai_input_edit(st.input_edit, lt);
    refresh_ai_panel_header(app);
    layout_ai_panel(app);
    if (st.root) alg_widget_invalidate(st.root);
    if (st.feed_view) alg_widget_invalidate(st.feed_view);
}

void mount_ai_panel(IdeApp& app) {
    if (!app.slot_ai || !app.engine) return;
    ensure_ai_panel_classes_registered(app.engine);

    auto st = std::make_shared<IdeAiPanelState>();
    st->ui_thread_id = std::this_thread::get_id();
    st->settings = core::load_ide_ai_settings();
    app.ai_panel = st;
    reload_ai_workspace_knowledge(app, *st);

    // 根自布局容器，按 slot_ai 客户区排布避免窄宽裁切
    st->root = alg_widget_create_ex(app.slot_ai, "easycore.ai_panel_root", &kZeroRect);
    if (st->root) {
        if (auto* rst = static_cast<AiRootWidgetState*>(alg_widget_user_data(st->root))) {
            rst->app = &app;
        }
    }

    // 1) 顶栏控件：一键模型预设切换下拉框 + 4 均分按钮
    st->model_combo = alg_widget_create_ex(st->root, ALGUI_CLASS_COMBO_BOX, &kZeroRect);
    if (st->model_combo) {
        alg_widget_set_font_size(st->model_combo, 11.5f);
        alg_widget_set_font_weight(st->model_combo, 600);
        alg_widget_set_focusable(st->model_combo, 0);
        algui_combo_box_on_change(st->model_combo, [](alg_widget, int32_t id, void* u) {
            auto* a = static_cast<IdeApp*>(u);
            if (!a || !a->ai_panel) return;
            auto& s = *a->ai_panel;
            if (s.model_combo_syncing || s.running) return;
            if (id < 0 || static_cast<size_t>(id) >= s.profile_combo_ids.size()) return;
            const std::string target_id = s.profile_combo_ids[static_cast<size_t>(id)];
            if (target_id.empty()) return;
            if (core::switch_active_ai_profile(s.settings, target_id)) {
                std::string save_err;
                (void)core::save_ide_ai_settings(s.settings, &save_err);
                if (!s.session.history().empty()) {
                    s.estimated_context_tokens = s.session.estimate_context_tokens(a->project_doc, s.settings);
                }
                refresh_ai_panel_header(*a);
                const auto* ap = core::active_ai_profile(s.settings);
                const std::string disp = ap
                    ? (!ap->model.empty() ? ap->model : ap->name)
                    : target_id;
                show_ide_toast(*a, "已切换 AI 模型：" + disp, 0);
            }
        }, &app);
    }

    st->btn_settings = alg_button_create(st->root, &kZeroRect, "设置");
    alg_widget_set_font_size(st->btn_settings, 11.5f);
    alg_widget_set_focusable(st->btn_settings, 0);
    algui_tooltip_attach(st->btn_settings, "管理多个 AI 模型预设、接口协议、密钥与视觉能力");
    alg_widget_on_click(st->btn_settings, [](alg_widget, void* u) {
        (void)open_ai_settings_dialog(*static_cast<IdeApp*>(u), true);
    }, &app);

    st->btn_history = alg_button_create(st->root, &kZeroRect, "历史");
    alg_widget_set_font_size(st->btn_history, 11.5f);
    alg_widget_set_focusable(st->btn_history, 0);
    algui_tooltip_attach(st->btn_history, "查看并切换历史对话记录");
    alg_widget_on_click(st->btn_history, [](alg_widget, void* u) {
        show_ai_history_popup(*static_cast<IdeApp*>(u));
    }, &app);

    st->btn_undo = alg_button_create(st->root, &kZeroRect, "撤销");
    alg_widget_set_font_size(st->btn_undo, 11.5f);
    alg_widget_set_focusable(st->btn_undo, 0);
    algui_tooltip_attach(st->btn_undo, "回滚 AI 上一轮对工程的全部修改");
    alg_widget_on_click(st->btn_undo, [](alg_widget, void* u) {
        (void)undo_ai_panel_last_turn(*static_cast<IdeApp*>(u));
    }, &app);

    st->btn_new = alg_button_create(st->root, &kZeroRect, "新对话");
    alg_widget_set_font_size(st->btn_new, 11.5f);
    alg_widget_set_focusable(st->btn_new, 0);
    algui_tooltip_attach(st->btn_new, "开启新会话（旧记录保留在历史中）");
    alg_widget_on_click(st->btn_new, [](alg_widget, void* u) {
        reset_ai_panel_conversation(*static_cast<IdeApp*>(u));
    }, &app);

    // 2) 中央可滚动对话与工具流区域
    st->feed_view = alg_widget_create_ex(st->root, "easycore.ai_chat_feed", &kZeroRect);
    if (st->feed_view) {
        if (auto* fst = static_cast<AiFeedWidgetState*>(alg_widget_user_data(st->feed_view))) {
            fst->app = &app;
        }
        alg_widget_set_font_size(st->feed_view, 12.0f);
    }

    // 3) 底栏：Token/速率/上下文遥测条 + 安全压缩按钮 + 附图条 + 多行输入 + [+ 图片]/发送
    st->telemetry_lbl = alg_label_create(st->root, &kZeroRect, "上下文 0/128k (0%)");
    alg_widget_set_font_size(st->telemetry_lbl, 10.5f);
    alg_widget_set_text_align(st->telemetry_lbl, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);

    st->btn_compact = alg_button_create(st->root, &kZeroRect, "压缩");
    alg_widget_set_font_size(st->btn_compact, 10.5f);
    alg_widget_set_focusable(st->btn_compact, 0);
    algui_tooltip_attach(st->btn_compact, "安全压缩较早对话轮次释放上下文（保留最近工具调用对完整）");
    alg_widget_on_click(st->btn_compact, [](alg_widget, void* u) {
        (void)compact_ai_panel_history(*static_cast<IdeApp*>(u));
    }, &app);

    st->img_chip_lbl = alg_label_create(st->root, &kZeroRect, "");
    alg_widget_set_font_size(st->img_chip_lbl, 11.0f);
    alg_widget_set_text_align(st->img_chip_lbl, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
    alg_widget_set_visible(st->img_chip_lbl, 0);

    st->btn_clear_img = alg_button_create(st->root, &kZeroRect, "清图");
    alg_widget_set_font_size(st->btn_clear_img, 10.5f);
    alg_widget_set_focusable(st->btn_clear_img, 0);
    alg_widget_set_visible(st->btn_clear_img, 0);
    algui_tooltip_attach(st->btn_clear_img, "清除当前待发送的图片附件");
    alg_widget_on_click(st->btn_clear_img, [](alg_widget, void* u) {
        auto* a = static_cast<IdeApp*>(u);
        if (!a || !a->ai_panel || a->ai_panel->running) return;
        a->ai_panel->pending_images.clear();
        refresh_ai_pending_images_ui(*a);
    }, &app);

    st->input_edit = alg_widget_create_ex(st->root, ALGUI_CLASS_EDIT_BOX, &kZeroRect);
    alg_widget_set_font_size(st->input_edit, 12.0f);
    algui_edit_box_set_multiline(st->input_edit, 1);
    alg_widget_set_style_number(st->input_edit, ALGUI_STYLE_WORD_WRAP, 1.0f, ALG_STYLE_ANY_STATE);
    algui_edit_box_set_placeholder(st->input_edit, "描述需求，Ctrl+Enter 发送，Ctrl+V 粘贴截图...");
    alg_widget_on_key(st->input_edit, [](alg_widget, int32_t key, int32_t shift, int32_t ctrl,
                                         int32_t alt, void* u) -> int32_t {
        auto* a = static_cast<IdeApp*>(u);
        if (!a) return 0;
        if (key == ALG_KEY_ENTER && ctrl && !alt) {
            trigger_send_or_stop(*a);
            return 1;
        }
#ifdef _WIN32
        if (ctrl && !alt && !shift && key == ALG_KEY_NONE &&
            (::GetKeyState('V') & 0x8000) != 0) {
            if (try_paste_clipboard_images(*a)) {
                return 1;
            }
        }
#else
        (void)shift;
#endif
        return 0;
    }, &app);

    st->btn_add_img = alg_button_create(st->root, &kZeroRect, "+ 图片");
    alg_widget_set_font_size(st->btn_add_img, 11.0f);
    alg_widget_set_focusable(st->btn_add_img, 0);
    algui_tooltip_attach(st->btn_add_img, "选择本地图片（PNG/JPG/WebP/BMP），也支持在输入框直接 Ctrl+V 粘贴截图");
    alg_widget_on_click(st->btn_add_img, [](alg_widget, void* u) {
        open_ai_image_picker(*static_cast<IdeApp*>(u));
    }, &app);

    st->hint_lbl = alg_label_create(st->root, &kZeroRect, "");
    alg_widget_set_font_size(st->hint_lbl, 11.0f);
    alg_widget_set_text_align(st->hint_lbl, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
    alg_widget_set_visible(st->hint_lbl, 0);

    st->btn_continue = alg_button_create(st->root, &kZeroRect, "继续");
    alg_widget_set_font_size(st->btn_continue, 12.0f);
    alg_widget_set_font_weight(st->btn_continue, 600);
    alg_widget_set_focusable(st->btn_continue, 0);
    alg_widget_set_visible(st->btn_continue, 0);
    algui_tooltip_attach(st->btn_continue, "沿当前上下文继续执行下一批轮次");
    alg_widget_on_click(st->btn_continue, [](alg_widget, void* u) {
        (void)start_ai_panel_turn(*static_cast<IdeApp*>(u), "请继续完成刚才未完成的任务。");
    }, &app);

    st->btn_send = alg_button_create(st->root, &kZeroRect, "发送");
    alg_widget_set_font_size(st->btn_send, 12.0f);
    alg_widget_set_font_weight(st->btn_send, 600);
    alg_widget_set_focusable(st->btn_send, 0);
    algui_tooltip_attach(st->btn_send, "发送消息（Ctrl+Enter）\n输入框支持 Ctrl+V 直接粘贴截图");
    alg_widget_on_click(st->btn_send, [](alg_widget, void* u) {
        trigger_send_or_stop(*static_cast<IdeApp*>(u));
    }, &app);

    refresh_ai_panel_theme(app);
    restore_latest_project_ai_session(app);
}

void show_ai_panel(IdeApp& app, bool focus_input) {
    if (!app.dock || !app.slot_ai) return;
    algui::DockPane(app.dock).set_pane_visible(app.slot_ai, true).select(app.slot_ai);
    layout_ai_panel(app);
    refresh_ai_panel_theme(app);
    if (focus_input && app.ai_panel && app.ai_panel->input_edit) {
        algui_edit_box_focus(app.ai_panel->input_edit);
    }
}

bool start_ai_panel_turn(IdeApp& app, const std::string& prompt_utf8) {
    if (!app.ai_panel) return false;
    auto& st = *app.ai_panel;
    if (st.running) return false;

    const std::string prompt = trim_copy(prompt_utf8);
    if (prompt.empty() && st.pending_images.empty()) return false;

    if (!app.has_loaded_project || app.empty_workspace) {
        show_ide_toast(app, "请先新建或打开一个工程后再使用 AI 助手。", 1);
        return false;
    }
    if (app.safe_view_only || app.debug_readonly) {
        show_ide_toast(app, "当前工程处于只读或调试锁定状态，暂不可执行 AI 修改。", 1);
        return false;
    }

    if (trim_copy(st.settings.base_url).empty() || trim_copy(st.settings.model).empty()) {
        FeedEntry notice;
        notice.kind = FeedEntry::Kind::Notice;
        notice.text = "尚未配置 AI 接口地址或模型名称，已为您打开「AI 模型设置」。";
        st.feed.push_back(std::move(notice));
        st.auto_scroll = true;
        if (st.feed_view) alg_widget_invalidate(st.feed_view);
        (void)open_ai_settings_dialog(app, true);
        return false;
    }

    // 若上一轮工作线程已结束，先干净回收
    if (st.worker.joinable()) {
        st.worker.join();
    }

    std::vector<core::AiImageAttachment> turn_images = std::move(st.pending_images);
    st.pending_images.clear();
    const std::string effective_prompt = prompt.empty() ? "请结合附图分析并回答。" : prompt;

    if (!turn_images.empty()) {
        const auto* active_prof = core::active_ai_profile(st.settings);
        if (!active_prof || !active_prof->supports_vision) {
            show_ide_toast(app, "当前模型未勾选「支持图片(视觉)」，已尝试附带图片发送。", 1);
        }
    }

    // 开轮前刷新分层 AGENTS.md + skills（自动感知工程目录切换）
    reload_ai_workspace_knowledge(app, st);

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
    st.cancel.store(false);
    st.worker_done.store(false);
    {
        std::lock_guard<std::mutex> lk(st.ui_mtx);
        st.shutting_down = false;
    }

    refresh_ai_panel_header(app);
    if (st.feed_view) alg_widget_invalidate(st.feed_view);
    ensure_ai_poll_timer(app, st);

    const core::IdeAiSettings settings_copy = st.settings;
    const core::AiHostHooks hooks = build_ai_host_hooks(app);
    std::shared_ptr<IdeAiPanelState> st_ptr = app.ai_panel;

    core::AiAgentCallbacks cbs;
    cbs.on_text_delta = [st_ptr](std::string_view delta) {
        push_ui_event(st_ptr, {PendingUiEvent::Kind::TextDelta, {}, {}, std::string(delta), true});
    };
    cbs.on_reasoning_delta = [st_ptr](std::string_view delta) {
        push_ui_event(st_ptr, {PendingUiEvent::Kind::ReasoningDelta, {}, {}, std::string(delta), true});
    };
    cbs.on_tool_start = [st_ptr](const std::string& call_id, const std::string& tool, const std::string&) {
        push_ui_event(st_ptr, {PendingUiEvent::Kind::ToolStart, call_id, tool, {}, true});
    };
    cbs.on_tool_finish = [st_ptr](const std::string& call_id, const std::string& tool,
                                  bool ok, const std::string& result_json) {
        push_ui_event(st_ptr, {PendingUiEvent::Kind::ToolFinish, call_id, tool, result_json, ok});
    };
    cbs.on_status = [st_ptr](std::string_view s) {
        push_ui_event(st_ptr, {PendingUiEvent::Kind::Status, {}, {}, std::string(s), true});
    };
    cbs.on_usage = [st_ptr](const core::AiTokenUsage& step_u,
                            const core::AiTokenUsage& cum_u,
                            int64_t est_ctx) {
        PendingUiEvent ev;
        ev.kind = PendingUiEvent::Kind::Usage;
        ev.step_usage = step_u;
        ev.cumulative_usage = cum_u;
        ev.estimated_context_tokens = est_ctx;
        push_ui_event(st_ptr, std::move(ev));
    };
    cbs.on_complete = [st_ptr](const std::string& final_text) {
        push_ui_event(st_ptr, {PendingUiEvent::Kind::Complete, {}, {}, final_text, true});
    };
    cbs.on_error = [st_ptr](const std::string& err) {
        push_ui_event(st_ptr, {PendingUiEvent::Kind::Error, {}, {}, err, false});
    };

    st.worker = std::thread([&app, st_ptr, effective_prompt, settings_copy, hooks,
                             cbs = std::move(cbs), turn_images = std::move(turn_images)]() mutable {
        struct WorkerFinishGuard {
            std::shared_ptr<IdeAiPanelState> st;
            ~WorkerFinishGuard() {
                st->worker_done.store(true);
                push_ui_event(st, {PendingUiEvent::Kind::WorkerDone, {}, {}, {}, true});
            }
        } finish_guard{st_ptr};

        try {
            (void)st_ptr->session.run_turn(effective_prompt, settings_copy, app.project_doc, app.sdk_meta,
                                           hooks, cbs, &st_ptr->cancel, std::move(turn_images));
        } catch (const std::exception& e) {
            push_ui_event(st_ptr, {PendingUiEvent::Kind::Error, {}, {},
                                   std::string("AI 执行异常：") + e.what(), false});
        } catch (...) {
            push_ui_event(st_ptr, {PendingUiEvent::Kind::Error, {}, {},
                                   "AI 执行过程中发生未知异常。", false});
        }
    });

    return true;
}

bool compact_ai_panel_history(IdeApp& app) {
    if (!app.ai_panel) return false;
    auto& st = *app.ai_panel;
    if (st.running || st.compacting) return false;
    if (st.session.history().size() < 3u) {
        show_ide_toast(app, "当前对话轮次较少，暂无需压缩。", 0);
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
    st.cancel.store(false);
    st.worker_done.store(false);
    {
        std::lock_guard<std::mutex> lk(st.ui_mtx);
        st.shutting_down = false;
    }
    refresh_ai_panel_header(app);
    if (st.feed_view) alg_widget_invalidate(st.feed_view);
    ensure_ai_poll_timer(app, st);

    const core::IdeAiSettings settings_copy = st.settings;
    std::shared_ptr<IdeAiPanelState> st_ptr = app.ai_panel;

    st.worker = std::thread([st_ptr, settings_copy]() {
        struct WorkerFinishGuard {
            std::shared_ptr<IdeAiPanelState> st;
            ~WorkerFinishGuard() {
                st->worker_done.store(true);
                push_ui_event(st, {PendingUiEvent::Kind::WorkerDone, {}, {}, {}, true});
            }
        } finish_guard{st_ptr};

        bool ok = false;
        std::string summary;
        try {
            ok = st_ptr->session.compact_history(settings_copy, &summary, &st_ptr->cancel);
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
        push_ui_event(st_ptr, std::move(ev));
    });
    return true;
}

void stop_ai_panel_turn(IdeApp& app) {
    if (!app.ai_panel || !app.ai_panel->running) return;
    app.ai_panel->cancel.store(true);
    app.ai_panel->status_text = "正在中止本轮任务…";
    if (app.ai_panel->feed_view) alg_widget_invalidate(app.ai_panel->feed_view);
}

bool undo_ai_panel_last_turn(IdeApp& app) {
    if (!app.ai_panel) return false;
    auto& st = *app.ai_panel;
    if (st.running || !st.session.can_undo_last_turn()) return false;
    if (app.safe_view_only || app.debug_readonly) {
        show_ide_toast(app, "当前工程处于只读或调试锁定状态，暂不可撤销 AI 修改。", 1);
        return false;
    }
    std::string err;
    const core::AiHostHooks hooks = build_ai_host_hooks(app);
    if (!st.session.undo_last_turn(app.project_doc, hooks, &err)) {
        show_ide_toast(app, err.empty() ? "撤销本轮 AI 修改失败。" : err, 2);
        return false;
    }
    FeedEntry notice;
    notice.kind = FeedEntry::Kind::Notice;
    notice.text = "已撤销 AI 上一轮对工程的全部修改并恢复设计器与代码视图。";
    st.feed.push_back(std::move(notice));
    st.auto_scroll = true;
    refresh_ai_panel_header(app);
    if (st.feed_view) alg_widget_invalidate(st.feed_view);
    show_ide_toast(app, "已撤销本轮 AI 修改。", 0);
    return true;
}

void reset_ai_panel_conversation(IdeApp& app) {
    if (!app.ai_panel) return;
    auto& st = *app.ai_panel;
    if (st.running) return;
    if (!st.feed.empty()) save_ai_conversation_to_disk(app, st);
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
    refresh_ai_panel_header(app);
    if (st.feed_view) alg_widget_invalidate(st.feed_view);
}

void reset_ai_panel_for_project_change(IdeApp& app) {
    if (!app.ai_panel) return;
    auto& st = *app.ai_panel;
    if (!st.running && !st.feed.empty()) save_ai_conversation_to_disk(app, st);
    stop_ai_poll_timer(app, st);
    st.cancel.store(true);
    {
        std::lock_guard<std::mutex> lk(st.ui_mtx);
        st.shutting_down = true;
        for (auto& task : st.sync_tasks) {
            if (task) {
                task->aborted = true;
                task->done = true;
            }
        }
        st.sync_tasks.clear();
        st.events.clear();
    }
    st.ui_cv.notify_all();
    if (st.worker.joinable()) {
        st.worker.join();
    }
    {
        std::lock_guard<std::mutex> lk(st.ui_mtx);
        st.shutting_down = false;
        st.sync_tasks.clear();
        st.events.clear();
    }
    st.cancel.store(false);
    st.worker_done.store(true);
    st.running = false;
    st.compacting = false;
    st.mcp_manager.shutdown();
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
    refresh_ai_panel_header(app);
    restore_latest_project_ai_session(app);
    if (st.feed_view) alg_widget_invalidate(st.feed_view);
}

void pump_ai_panel_ui(IdeApp& app) {
    if (!app.ai_panel) return;
    auto& st = *app.ai_panel;

    // 1) 执行工作线程同步投递到主线程的全部读写工具任务
    for (;;) {
        std::shared_ptr<UiSyncTask> task;
        {
            std::lock_guard<std::mutex> lk(st.ui_mtx);
            if (st.sync_tasks.empty() || st.shutting_down) break;
            task = std::move(st.sync_tasks.front());
            st.sync_tasks.pop_front();
        }
        struct TaskDoneGuard {
            IdeAiPanelState&             st;
            std::shared_ptr<UiSyncTask>& task;
            ~TaskDoneGuard() {
                {
                    std::lock_guard<std::mutex> lk(st.ui_mtx);
                    if (task) task->done = true;
                }
                st.ui_cv.notify_all();
            }
        } done_guard{st, task};

        if (task && task->fn) {
            if (st.running && (app.safe_view_only || app.debug_readonly)) {
                st.cancel.store(true);
                std::lock_guard<std::mutex> lk(st.ui_mtx);
                task->aborted = true;
                task->exception = std::make_exception_ptr(
                    std::runtime_error("工程已进入只读或调试锁定状态，已中止 AI 操作。"));
            } else {
                try {
                    task->fn();
                } catch (...) {
                    std::lock_guard<std::mutex> lk(st.ui_mtx);
                    task->exception = std::current_exception();
                }
            }
        }
    }

    // 2) 批量消费流式文本/思考/工具/用量状态事件并刷到 UI 状态
    std::deque<PendingUiEvent> batch;
    {
        std::lock_guard<std::mutex> lk(st.ui_mtx);
        batch.swap(st.events);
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
                    : st.session.estimate_context_tokens(app.project_doc, st.settings);
                telemetry_changed = true;
                if (ev.ok) {
                    FeedEntry notice;
                    notice.kind = FeedEntry::Kind::Notice;
                    notice.text = "已安全压缩较早对话历史（保留最近工具调用对完整）：\n" +
                                  utf8_truncate_bytes(ev.text, 220);
                    st.feed.push_back(std::move(notice));
                    st.auto_scroll = true;
                    show_ide_toast(app, "已压缩较早对话历史，释放上下文空间。", 0);
                } else {
                    show_ide_toast(app, ev.text.empty() ? "当前历史无需压缩或已取消。" : ev.text, 1);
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
        refresh_ai_telemetry_ui(app);
    }

    if (finished_now || (st.running && st.worker_done.load())) {
        if (st.worker.joinable()) {
            st.worker.join();
        }
        st.running = false;
        st.compacting = false;
        st.status_text.clear();
        if (!st.session.history().empty()) {
            st.estimated_context_tokens = st.session.estimate_context_tokens(app.project_doc, st.settings);
        }
        save_ai_conversation_to_disk(app, st);
        if (st.copied_idx < 0) stop_ai_poll_timer(app, st);
        refresh_ai_panel_header(app);
        dirty = true;
    }

    if (st.running) {
        ++st.anim_tick;
        if ((st.anim_tick % 3u) == 0u) dirty = true;
    } else if (st.copied_idx >= 0) {
        if (std::chrono::duration_cast<std::chrono::milliseconds>(now_tp - st.copied_at).count() > 1500) {
            st.copied_idx = -1;
            stop_ai_poll_timer(app, st);
            dirty = true;
        }
    }

    if (dirty && st.feed_view) {
        alg_widget_invalidate(st.feed_view);
    }
}

bool is_ai_panel_running(const IdeApp& app) noexcept {
    return app.ai_panel && app.ai_panel->running;
}

bool can_undo_ai_panel_turn(const IdeApp& app) noexcept {
    return app.ai_panel && !app.ai_panel->running && app.ai_panel->session.can_undo_last_turn();
}

void shutdown_ai_panel(IdeApp& app) {
    if (!app.ai_panel) return;
    auto& st = *app.ai_panel;
    stop_ai_poll_timer(app, st);
    st.cancel.store(true);
    {
        std::lock_guard<std::mutex> lk(st.ui_mtx);
        st.shutting_down = true;
        for (auto& task : st.sync_tasks) {
            if (task) {
                task->aborted = true;
                task->done = true;
            }
        }
        st.sync_tasks.clear();
        st.events.clear();
    }
    st.ui_cv.notify_all();
    if (st.worker.joinable()) {
        st.worker.join();
    }
    st.running = false;
    st.compacting = false;
    st.mcp_manager.shutdown();
}

namespace {

void open_ai_mcp_config_dialog(IdeApp& app,
                               alg_window owner_win,
                               std::vector<core::IdeAiMcpServerConfig> initial_servers,
                               std::function<void(std::vector<core::IdeAiMcpServerConfig>)> on_accept) {
    auto sess = create_modal_dialog_shell(app.engine, owner_win ? owner_win : app.window,
                                          "外部 MCP / CLI 工具配置", 640, 476, false);
    if (!sess) return;

    alg_widget root = alg_window_root(sess->win);
    sess->decl_doc = mount_decl_panel(app.engine, root, kAiMcpConfigDialogJson, current_theme_css());
    if (!sess->decl_doc.ok()) return;

    struct McpDlgState {
        IdeApp* app = nullptr;
        DialogSession* sess = nullptr;
        alg_widget w_edit = 0;
        alg_widget w_status = 0;
        alg_widget w_btn_probe = 0;
        std::function<void(std::vector<core::IdeAiMcpServerConfig>)> on_accept;

        std::atomic<bool> probe_cancel{false};
        std::atomic<bool> probe_running{false};
        std::atomic<bool> probe_done{false};
        std::mutex probe_mtx;
        std::vector<core::AiMcpServerStatus> probe_results;
        std::thread probe_worker;
        alg_timer probe_timer = 0;

        void stop_probe() {
            if (probe_timer && app && app->engine) {
                alg_timer_cancel(app->engine, probe_timer);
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

    auto* mst = new McpDlgState{};
    mst->app = &app;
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
            return;
        }
        if (std::strcmp(cmd, "sample_mcp") == 0) {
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
            if (mst->w_edit) alg_widget_set_text(mst->w_edit, kSampleJson);
            mst->set_status("已填入标准 MCP 示例（默认 enabled:false，按需改好命令与参数后改为 true 即可启用）。", 3);
            return;
        }
        if (std::strcmp(cmd, "probe_mcp") == 0) {
            if (mst->probe_running.load()) return;
            const char* raw = mst->w_edit ? alg_widget_get_text(mst->w_edit) : "";
            std::vector<core::IdeAiMcpServerConfig> parsed;
            std::string perr;
            if (!core::parse_ai_mcp_servers_json(raw ? raw : "", parsed, &perr)) {
                mst->set_status("✗ " + perr, 2);
                return;
            }
            if (parsed.empty()) {
                mst->set_status("当前未配置任何 MCP 服务。", 0);
                return;
            }
            if (mst->probe_worker.joinable()) mst->probe_worker.join();
            mst->probe_cancel.store(false);
            mst->probe_done.store(false);
            mst->probe_running.store(true);
            if (mst->w_btn_probe) {
                alg_widget_set_enabled(mst->w_btn_probe, 0);
                alg_widget_set_text(mst->w_btn_probe, "探测中…");
            }
            mst->set_status("正在启动并探测 " + std::to_string(parsed.size()) + " 个外部 MCP 服务…", 3);
            const std::string proj_dir = mst->app ? resolve_ai_project_dir(*mst->app) : std::string{};
            mst->probe_worker = std::thread([mst, parsed = std::move(parsed), proj_dir]() {
                struct DoneGuard {
                    std::atomic<bool>& flag;
                    ~DoneGuard() { flag.store(true); }
                } dg{mst->probe_done};
                auto res = core::AiMcpManager::probe_servers(parsed, proj_dir, &mst->probe_cancel);
                std::lock_guard<std::mutex> lk(mst->probe_mtx);
                mst->probe_results = std::move(res);
            });
            if (mst->app && mst->app->engine && !mst->probe_timer) {
                mst->probe_timer = alg_timer_start(
                    mst->app->engine, 40, 40,
                    [](alg_engine engine, alg_timer tid, void* u) {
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
                        } catch (...) {}
                    },
                    mst);
            }
            return;
        }
        if (std::strcmp(cmd, "ok_mcp") == 0) {
            const char* raw = mst->w_edit ? alg_widget_get_text(mst->w_edit) : "";
            std::vector<core::IdeAiMcpServerConfig> parsed;
            std::string perr;
            if (!core::parse_ai_mcp_servers_json(raw ? raw : "", parsed, &perr)) {
                mst->set_status("✗ " + perr, 2);
                if (mst->w_edit) algui_edit_box_shake(mst->w_edit);
                return;
            }
            if (mst->on_accept) mst->on_accept(std::move(parsed));
            s.request_close();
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

} // namespace

// AI 模型设置弹窗（open_ai_settings_dialog · 多预设管理 + 拉取 /models + 上下文与视觉开关 + 内网/公网 HTTP + MCP 工具）

std::unique_ptr<DialogSession> open_ai_settings_dialog(IdeApp& app, bool show) {
    auto sess = create_modal_dialog_shell(app.engine, app.window, "AI 模型设置", 624, 610, false);
    if (!sess) return nullptr;

    alg_widget root = alg_window_root(sess->win);
    sess->decl_doc = mount_decl_panel(app.engine, root, kAiSettingsDialogJson, current_theme_css());
    if (!sess->decl_doc.ok()) return nullptr;

    struct DlgState {
        IdeApp*                  app = nullptr;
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
            if (test_timer && app && app->engine) {
                alg_timer_cancel(app->engine, test_timer);
                test_timer = 0;
            }
            test_cancel.store(true);
            if (test_worker.joinable()) {
                test_worker.join();
            }
            test_running.store(false);
        }

        void stop_fetch_worker() {
            if (fetch_timer && app && app->engine) {
                alg_timer_cancel(app->engine, fetch_timer);
                fetch_timer = 0;
            }
            fetch_cancel.store(true);
            if (fetch_worker.joinable()) {
                fetch_worker.join();
            }
            fetch_running.store(false);
        }

        void stop_all_workers() {
            stop_test_worker();
            stop_fetch_worker();
        }

        static const char* proto_id_from_index(int32_t pi) noexcept {
            if (pi == 1) return "anthropic";
            if (pi == 2) return "openai_responses";
            return "openai_compat";
        }

        static int32_t proto_index_from_enum(core::AiProtocol p) noexcept {
            if (p == core::AiProtocol::Anthropic) return 1;
            if (p == core::AiProtocol::OpenAiResponses) return 2;
            return 0;
        }

        static const char* effort_id_from_index(int32_t idx) noexcept {
            switch (idx) {
                case 1: return "off";
                case 2: return "low";
                case 3: return "medium";
                case 4: return "high";
                case 5: return "xhigh";
                default: return "auto";
            }
        }

        static int32_t effort_index_from_str(std::string_view s) noexcept {
            if (s == "off" || s == "none") return 1;
            if (s == "low" || s == "minimal") return 2;
            if (s == "medium" || s == "med") return 3;
            if (s == "high") return 4;
            if (s == "xhigh" || s == "max") return 5;
            return 0;
        }

        static std::string read_combo_text(alg_widget cb) {
            if (!cb) return {};
            char buf[512]{};
            const int32_t n = algui_combo_box_text(cb, buf, static_cast<int32_t>(sizeof(buf)));
            if (n <= 0) return {};
            const size_t safe_n = static_cast<size_t>(
                std::min<int32_t>(n, static_cast<int32_t>(sizeof(buf) - 1)));
            return trim_copy(std::string_view(buf, safe_n));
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
    };

    auto* dst = new DlgState{};
    dst->app = &app;
    dst->sess = sess.get();

    dst->w_profile_cb = sess->find("ai_profile_cb");
    dst->w_btn_prof_del = sess->find("ai_btn_prof_del");
    dst->w_prof_name = sess->find("ai_prof_name");
    dst->w_proto = sess->find("ai_proto");
    dst->w_url = sess->find("ai_url");
    dst->w_key = sess->find("ai_key");
    dst->w_key_hint = sess->find("ai_key_hint");
    dst->w_model = sess->find("ai_model");
    dst->w_btn_fetch_models = sess->find("ai_btn_fetch_models");
    dst->w_ctx_window = sess->find("ai_ctx_window");
    dst->w_max_tokens = sess->find("ai_max_tokens");
    dst->w_vision = sess->find("ai_vision");
    dst->w_reasoning_effort = sess->find("ai_reasoning_effort");
    dst->w_max_turns = sess->find("ai_max_turns");
    dst->w_temp = sess->find("ai_temp");
    dst->w_auto_check = sess->find("ai_auto_check");
    dst->w_allow_http = sess->find("ai_allow_http");
    dst->w_status = sess->find("ai_test_status");
    dst->w_btn_test = sess->find("ai_btn_test");
    dst->w_btn_mcp = sess->find("ai_btn_mcp");

    dst->draft_settings = app.ai_panel ? app.ai_panel->settings : core::load_ide_ai_settings();
    dst->ensure_valid_draft();
    dst->selected_idx = 0;
    for (size_t i = 0; i < dst->draft_settings.profiles.size(); ++i) {
        if (dst->draft_settings.profiles[i].id == dst->draft_settings.active_profile_id) {
            dst->selected_idx = i;
            break;
        }
    }

    if (dst->w_proto) {
        const alg_item_model m = make_string_vec_model(&dst->proto_labels);
        algui_combo_box_set_model(dst->w_proto, &m);
        algui_combo_box_on_change(dst->w_proto, [](alg_widget, int32_t, void* u) {
            auto* d = static_cast<DlgState*>(u);
            if (!d || d->syncing_ui) return;
            d->refresh_env_key_hint();
        }, dst);
    }
    if (dst->w_reasoning_effort) {
        const alg_item_model em = make_string_vec_model(&dst->effort_labels);
        algui_combo_box_set_model(dst->w_reasoning_effort, &em);
    }
    if (dst->w_profile_cb) {
        algui_combo_box_on_change(dst->w_profile_cb, [](alg_widget, int32_t id, void* u) {
            auto* d = static_cast<DlgState*>(u);
            if (!d || d->syncing_ui) return;
            if (id < 0 || static_cast<size_t>(id) >= d->draft_settings.profiles.size()) return;
            d->flush_current_profile_from_ui();
            d->selected_idx = static_cast<size_t>(id);
            d->draft_settings.active_profile_id = d->draft_settings.profiles[d->selected_idx].id;
            core::sync_ai_settings_active_fields(d->draft_settings);
            d->rebuild_profile_combo();
            d->load_selected_profile_to_ui();
        }, dst);
    }
    if (dst->w_prof_name) {
        algui_edit_box_set_placeholder(dst->w_prof_name, "例如 DeepSeek-V3 / Claude Sonnet / GPT-4o 视觉");
    }
    if (dst->w_url) {
        algui_edit_box_set_placeholder(dst->w_url, "https://api.deepseek.com/v1 或 http://192.168.1.x:11434/v1");
    }
    if (dst->w_key) {
        algui_edit_box_set_password(dst->w_key, 1);
        algui_edit_box_set_placeholder(dst->w_key, "留空时自动读取环境变量 EASYCORE_AI_API_KEY");
    }
    if (dst->w_model) {
        algui_combo_box_set_editable(dst->w_model, 1);
        alg_widget_set_style_number(dst->w_model, ALGUI_STYLE_COMBO_POPUP_ITEMS, 10.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(dst->w_model, ALGUI_STYLE_COMBO_POPUP_H, 240.0f, ALG_STYLE_ANY_STATE);
        if (alg_widget ed = algui_combo_box_edit_part(dst->w_model)) {
            algui_edit_box_set_placeholder(ed, "如 deepseek-chat / gpt-5 / qwen-plus / claude-sonnet-4-5");
        }
    }
    if (dst->w_ctx_window) {
        algui_edit_box_set_placeholder(dst->w_ctx_window, "128000");
    }
    if (dst->w_max_tokens) {
        algui_edit_box_set_placeholder(dst->w_max_tokens, "4096");
    }
    if (dst->w_max_turns) {
        algui_edit_box_set_placeholder(dst->w_max_turns, "32");
        const std::string s = std::to_string(std::clamp(dst->draft_settings.max_turns, 1, 1000));
        alg_widget_set_text(dst->w_max_turns, s.c_str());
    }
    if (dst->w_temp) {
        algui_edit_box_set_placeholder(dst->w_temp, "0.2");
        char buf[32]{};
        std::snprintf(buf, sizeof(buf), "%.2g", std::clamp(dst->draft_settings.temperature, 0.0, 2.0));
        alg_widget_set_text(dst->w_temp, buf);
    }
    if (dst->w_auto_check) {
        algui_check_box_set_checked(dst->w_auto_check, dst->draft_settings.auto_check ? 1 : 0);
    }

    dst->rebuild_profile_combo();
    dst->load_selected_profile_to_ui();

    sess->cleanup = [dst]() {
        if (dst->alive_flag) *dst->alive_flag = false;
        dst->stop_all_workers();
        delete dst;
    };

    sess->on_command = [dst](DialogSession& s, const char* cmd, const char*) {
        if (std::strcmp(cmd, "cancel") == 0) {
            s.request_close();
            return;
        }
        if (std::strcmp(cmd, "open_mcp") == 0) {
            dst->flush_current_profile_from_ui();
            if (!dst->app) return;
            std::weak_ptr<bool> weak_alive = dst->alive_flag;
            open_ai_mcp_config_dialog(
                *dst->app, s.win, dst->draft_settings.mcp_servers,
                [dst, weak_alive](std::vector<core::IdeAiMcpServerConfig> updated) {
                    auto alive = weak_alive.lock();
                    if (!alive || !*alive) return;
                    dst->draft_settings.mcp_servers = std::move(updated);
                    dst->refresh_mcp_button_label();
                    dst->set_status("✓ 已更新外部 MCP 工具配置（共 " +
                                        std::to_string(dst->draft_settings.mcp_servers.size()) +
                                        " 个服务，点击「保存」写入配置文件）。",
                                    1);
                });
            return;
        }
        if (std::strcmp(cmd, "prof_add") == 0) {
            dst->flush_current_profile_from_ui();
            core::IdeAiModelProfile p;
            p.id = dst->make_unique_profile_id();
            p.name = "新模型预设 " + std::to_string(dst->draft_settings.profiles.size() + 1u);
            p.protocol = "openai_compat";
            p.context_window = 128000;
            p.max_tokens = 4096;
            p.supports_vision = false;
            dst->draft_settings.profiles.push_back(std::move(p));
            dst->selected_idx = dst->draft_settings.profiles.size() - 1u;
            dst->draft_settings.active_profile_id = dst->draft_settings.profiles[dst->selected_idx].id;
            core::sync_ai_settings_active_fields(dst->draft_settings);
            dst->rebuild_profile_combo();
            dst->load_selected_profile_to_ui();
            dst->set_status("已新增模型预设，请填写 Base URL、模型名称与参数。", 3);
            if (dst->w_prof_name) alg_widget_set_focus(dst->w_prof_name);
            return;
        }
        if (std::strcmp(cmd, "prof_dup") == 0) {
            dst->flush_current_profile_from_ui();
            core::IdeAiModelProfile copy = dst->draft_settings.profiles[dst->selected_idx];
            copy.id = dst->make_unique_profile_id();
            copy.name = (copy.name.empty() ? std::string("模型预设") : copy.name) + " 副本";
            dst->draft_settings.profiles.push_back(std::move(copy));
            dst->selected_idx = dst->draft_settings.profiles.size() - 1u;
            dst->draft_settings.active_profile_id = dst->draft_settings.profiles[dst->selected_idx].id;
            core::sync_ai_settings_active_fields(dst->draft_settings);
            dst->rebuild_profile_combo();
            dst->load_selected_profile_to_ui();
            dst->set_status("已复制当前模型预设。", 1);
            return;
        }
        if (std::strcmp(cmd, "prof_del") == 0) {
            dst->flush_current_profile_from_ui();
            if (dst->draft_settings.profiles.size() <= 1u) {
                dst->set_status("✗ 至少需保留 1 个模型预设。", 2);
                return;
            }
            dst->draft_settings.profiles.erase(
                dst->draft_settings.profiles.begin() + static_cast<std::ptrdiff_t>(dst->selected_idx));
            if (dst->selected_idx >= dst->draft_settings.profiles.size()) {
                dst->selected_idx = dst->draft_settings.profiles.size() - 1u;
            }
            dst->draft_settings.active_profile_id = dst->draft_settings.profiles[dst->selected_idx].id;
            core::sync_ai_settings_active_fields(dst->draft_settings);
            dst->rebuild_profile_combo();
            dst->load_selected_profile_to_ui();
            dst->set_status("已删除该模型预设（点击「保存」后写入配置文件）。", 0);
            return;
        }
        if (std::strcmp(cmd, "fetch_models") == 0) {
            if (dst->fetch_running.load()) return;
            dst->flush_current_profile_from_ui();
            const core::IdeAiSettings draft = dst->draft_settings;
            const auto ep = core::resolve_ai_models_endpoint(
                draft.base_url, core::parse_ai_protocol(draft.protocol), draft.allow_insecure_http);
            if (!ep.valid) {
                dst->set_status("✗ " + ep.error, 2);
                if (dst->w_url) {
                    alg_widget_set_focus(dst->w_url);
                    algui_edit_box_shake(dst->w_url);
                }
                return;
            }
            if (dst->fetch_worker.joinable()) dst->fetch_worker.join();
            dst->fetch_cancel.store(false);
            dst->fetch_done.store(false);
            dst->fetch_running.store(true);
            if (dst->w_btn_fetch_models) {
                alg_widget_set_enabled(dst->w_btn_fetch_models, 0);
                alg_widget_set_text(dst->w_btn_fetch_models, "拉取中…");
            }
            const std::string show_url =
                !ep.display_url.empty() ? ep.display_url : strip_url_query_and_fragment(ep.full_url);
            dst->set_status("正在从 " + show_url + " 拉取模型列表…", 3);

            dst->fetch_worker = std::thread([dst, draft]() {
                struct DoneGuard {
                    std::atomic<bool>& flag;
                    ~DoneGuard() { flag.store(true); }
                } done_guard{dst->fetch_done};

                std::vector<std::string> models;
                std::string err;
                bool ok = false;
                try {
                    ok = core::fetch_ai_models(draft, models, err, &dst->fetch_cancel);
                } catch (const std::exception& e) {
                    ok = false;
                    err = std::string("拉取模型异常：") + e.what();
                } catch (...) {
                    ok = false;
                    err = "拉取模型发生未知异常。";
                }
                {
                    std::lock_guard<std::mutex> lk(dst->fetch_mtx);
                    dst->fetch_ok = ok;
                    dst->fetch_err = std::move(err);
                    dst->fetch_result = std::move(models);
                }
            });

            if (dst->app && dst->app->engine && !dst->fetch_timer) {
                dst->fetch_timer = alg_timer_start(
                    dst->app->engine, 40, 40,
                    [](alg_engine engine, alg_timer tid, void* u) {
                        try {
                            auto* d = static_cast<DlgState*>(u);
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
                                const std::string prev_text = DlgState::read_combo_text(d->w_model);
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
                    },
                    dst);
            }
            return;
        }
        if (std::strcmp(cmd, "test") == 0) {
            if (dst->test_running.load()) return;
            dst->flush_current_profile_from_ui();
            const core::IdeAiSettings draft = dst->draft_settings;
            const auto ep = core::resolve_ai_endpoint(
                draft.base_url, core::parse_ai_protocol(draft.protocol), draft.allow_insecure_http);
            if (!ep.valid) {
                dst->set_status("✗ " + ep.error, 2);
                return;
            }
            if (draft.model.empty()) {
                dst->set_status("✗ 请先填写模型名称（例如 deepseek-chat / claude-sonnet-4-5）。", 2);
                return;
            }
            if (dst->test_worker.joinable()) dst->test_worker.join();
            dst->test_cancel.store(false);
            dst->test_done.store(false);
            dst->test_running.store(true);
            if (dst->w_btn_test) {
                alg_widget_set_enabled(dst->w_btn_test, 0);
                alg_widget_set_text(dst->w_btn_test, "测试中…");
            }
            const std::string show_url =
                !ep.display_url.empty() ? ep.display_url : strip_url_query_and_fragment(ep.full_url);
            dst->set_status("正在后台测试连接到 " + show_url + " …", 3);

            dst->test_worker = std::thread([dst, draft]() {
                struct DoneGuard {
                    std::atomic<bool>& flag;
                    ~DoneGuard() { flag.store(true); }
                } done_guard{dst->test_done};

                bool ok = false;
                std::string msg;
                try {
                    ok = core::test_ai_connection(draft, msg, &dst->test_cancel);
                } catch (const std::exception& e) {
                    ok = false;
                    msg = std::string("连接测试异常：") + e.what();
                } catch (...) {
                    ok = false;
                    msg = "连接测试发生未知异常。";
                }
                {
                    std::lock_guard<std::mutex> lk(dst->test_mtx);
                    dst->test_ok = ok;
                    dst->test_msg = std::move(msg);
                }
            });

            if (dst->app && dst->app->engine && !dst->test_timer) {
                dst->test_timer = alg_timer_start(
                    dst->app->engine, 40, 40,
                    [](alg_engine engine, alg_timer tid, void* u) {
                        try {
                            auto* d = static_cast<DlgState*>(u);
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
                    },
                    dst);
            }
            return;
        }
        if (std::strcmp(cmd, "ok") == 0) {
            dst->flush_current_profile_from_ui();
            const core::IdeAiSettings draft = dst->draft_settings;
            for (size_t i = 0; i < draft.profiles.size(); ++i) {
                const auto& prof = draft.profiles[i];
                if (!prof.base_url.empty()) {
                    const auto ep = core::resolve_ai_endpoint(
                        prof.base_url, core::parse_ai_protocol(prof.protocol), prof.allow_insecure_http);
                    if (!ep.valid) {
                        dst->set_status("✗ 预设「" + prof.name + "」地址无效：" + ep.error, 2);
                        if (i == dst->selected_idx && dst->w_url) {
                            alg_widget_set_focus(dst->w_url);
                            algui_edit_box_shake(dst->w_url);
                        }
                        return;
                    }
                }
            }
            std::string save_err;
            if (!core::save_ide_ai_settings(draft, &save_err)) {
                dst->set_status("✗ 保存配置失败：" + save_err, 2);
                return;
            }
            if (dst->app && dst->app->ai_panel) {
                const bool mcp_changed = dst->app->ai_panel->settings.mcp_servers != draft.mcp_servers;
                dst->app->ai_panel->settings = draft;
                if (mcp_changed && !dst->app->ai_panel->running) {
                    dst->app->ai_panel->mcp_manager.shutdown();
                }
                if (!dst->app->ai_panel->session.history().empty()) {
                    dst->app->ai_panel->estimated_context_tokens =
                        dst->app->ai_panel->session.estimate_context_tokens(dst->app->project_doc, draft);
                }
                refresh_ai_panel_header(*dst->app);
            }
            if (dst->app) {
                show_ide_toast(*dst->app, "AI 模型设置已保存。", 0);
            }
            s.request_close();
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

void reload_ai_panel_skills(IdeApp& app) {
    if (!app.ai_panel) return;
    reload_ai_workspace_knowledge(app, *app.ai_panel);
}

} // namespace easycore_ide
