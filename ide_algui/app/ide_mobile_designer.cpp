#include "ide_mobile_designer_internal.hpp"
#include "ide_core/ide_project_store.hpp"

#include <algui/algui_edit.h>
#include <algui/algui_extras.hpp>

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace easycore_ide {

bool using_mobile_native(const IdeApp& app) noexcept {
    return !app.empty_workspace && app.has_loaded_project && app.project_doc.loaded &&
           eobjparse::sections::IsMobileNativeTarget(app.project_doc.raw.systemInfo.target);
}

namespace mobile_designer {
namespace detail {

namespace {
std::unordered_map<IdeApp*, std::unique_ptr<MobileStudioState>> g_studios;
} // namespace

// ---- 轻量通用文本与数值解析工具 -----------------------------------------------

std::string trim_copy(std::string_view s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return std::string(s.substr(a, b - a));
}

std::string unquote_value(std::string_view raw) {
    std::string s = trim_copy(raw);
    if (s.size() >= 2 && s.front() == '"' && s.back() == '"') {
        return s.substr(1, s.size() - 2);
    }
    // 中文双引号 “...” (UTF-8: E2 80 9C / E2 80 9D)
    const std::string lq = "\xE2\x80\x9C";
    const std::string rq = "\xE2\x80\x9D";
    if (s.size() >= 6 && s.rfind(lq, 0) == 0 && s.compare(s.size() - 3, 3, rq) == 0) {
        return s.substr(3, s.size() - 6);
    }
    return s;
}

bool parse_bool_zh(std::string_view raw, bool fallback) {
    const std::string v = unquote_value(raw);
    if (v == "真" || v == "true" || v == "True" || v == "1" || v == "是") return true;
    if (v == "假" || v == "false" || v == "False" || v == "0" || v == "否") return false;
    return fallback;
}

float parse_float_or(std::string_view raw, float fallback) {
    const std::string v = unquote_value(raw);
    if (v.empty()) return fallback;
    char* end = nullptr;
    const float f = std::strtof(v.c_str(), &end);
    return (end != v.c_str()) ? f : fallback;
}

bool parse_hex_color(std::string_view raw, alg_color& out) {
    std::string v = unquote_value(raw);
    if (v.size() == 7 && v[0] == '#') {
        auto hex_byte = [](char hi, char lo, uint8_t& b) -> bool {
            auto nib = [](char ch) -> int {
                if (ch >= '0' && ch <= '9') return ch - '0';
                if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
                if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
                return -1;
            };
            const int h = nib(hi), l = nib(lo);
            if (h < 0 || l < 0) return false;
            b = static_cast<uint8_t>((h << 4) | l);
            return true;
        };
        uint8_t r = 0, g = 0, b = 0;
        if (hex_byte(v[1], v[2], r) && hex_byte(v[3], v[4], g) && hex_byte(v[5], v[6], b)) {
            out = {r, g, b, 255};
            return true;
        }
    }
    return false;
}

// 将简单字符串拼接/状态表达式转换为预览文案（例如 `"点击计数（" + 到文本 (点击次数) + "）"` -> `点击计数（0）`）
std::string preview_text_expr(std::string_view raw, std::string_view fallback) {
    std::string s = trim_copy(raw);
    if (s.empty()) return std::string(fallback);
    if ((s.size() >= 2 && s.front() == '"' && s.back() == '"' && s.find('"', 1) == s.size() - 1)) {
        return s.substr(1, s.size() - 2);
    }
    const std::string lq = "\xE2\x80\x9C";
    const std::string rq = "\xE2\x80\x9D";
    if (s.size() >= 6 && s.rfind(lq, 0) == 0 && s.compare(s.size() - 3, 3, rq) == 0 && s.find('+') == std::string::npos) {
        return s.substr(3, s.size() - 6);
    }
    auto resolve_atom = [&](std::string_view tok) -> std::string {
        std::string a = trim_copy(tok);
        if (a.empty()) return {};
        if (a.size() >= 2 && a.front() == '"' && a.back() == '"') return a.substr(1, a.size() - 2);
        if (a.size() >= 6 && a.rfind(lq, 0) == 0 && a.compare(a.size() - 3, 3, rq) == 0) return a.substr(3, a.size() - 6);
        if (a.find("点击次数") != std::string::npos) return "0";
        if (a.find("连续打卡") != std::string::npos) return "7";
        if (a.find("已完成组数") != std::string::npos) return "2";
        if (a.find("目标组数") != std::string::npos) return "4";
        if (a == "状态提示") return "欢迎使用易镜移动原生开发 · 实时编辑";
        if (a == "内核版本") return "MiniERT 0.1.0 (Rust Native)";
        if (a == "平台标识") return "Native Mobile";
        if (a == "体态评级") return "良好";
        if (a == "首推训练名") return "靠墙收下巴";
        if (a == "首推训练说明") return "每天 3 组 × 30 秒，有效改善头前倾与圆肩力线。";
        if (a == "当前场景") return "标准正面/侧面体态";
        if (a == "记录摘要") return "今日已完成基础体态扫描";
        if (a == "相机权限状态") return "已授权";
        return a;
    };
    if (s.find('+') != std::string::npos) {
        std::string out;
        bool in_q = false;
        size_t start = 0;
        for (size_t i = 0; i <= s.size(); ++i) {
            if (i < s.size() && s[i] == '"' && (i == 0 || s[i - 1] != '\\')) in_q = !in_q;
            if (i == s.size() || (!in_q && s[i] == '+')) {
                out += resolve_atom(std::string_view(s).substr(start, i - start));
                start = i + 1;
            }
        }
        return out.empty() ? std::string(fallback) : out;
    }
    return resolve_atom(s);
}

bool is_overlay_type(std::string_view t) {
    return t == "确认弹窗" || t == "顶部轻提示" || t == "加载等待遮罩" ||
           t == "底部玻璃弹窗" || t == "底部毛玻璃弹窗" || t == "底部抽屉弹窗";
}

bool is_mobile_card_type(std::string_view t) {
    return t == "毛玻璃卡片" || t == "半透明卡片" || t == "毛玻璃" ||
           t == "液态玻璃卡片" || t == "液态玻璃" || // 静默兼容读取旧版 .ui.ez 卡片类型名
           t == "E卡片" || t == "卡片";
}

bool is_dock_type(std::string_view t) {
    return t == "底部悬浮玻璃导航栏" || t == "E底部导航栏" || t == "底部导航栏";
}

// ---- MobileUiNode 成员方法与 `.ui.ez` 花括号块解析 ----------------------------

std::string MobileUiNode::prop_raw(std::string_view k1, std::string_view k2, std::string_view fallback) const {
    for (const auto& p : props) {
        if (p.key == k1 || (!k2.empty() && p.key == k2)) {
            return p.raw_value;
        }
    }
    return std::string(fallback);
}

std::string MobileUiNode::prop_str(std::string_view k1, std::string_view k2, std::string_view fallback) const {
    for (const auto& p : props) {
        if (p.key == k1 || (!k2.empty() && p.key == k2)) {
            return preview_text_expr(p.raw_value, fallback);
        }
    }
    return std::string(fallback);
}

bool MobileUiNode::has_prop(std::string_view k) const {
    for (const auto& p : props) {
        if (p.key == k) return true;
    }
    return false;
}

std::string MobileUiNode::event_handler() const {
    for (const auto& p : props) {
        if (p.is_event || p.key == "@点击" || p.key == "点击" || p.key == "确认回调" ||
            p.key == "切换回调" || p.key == "变更回调" || p.key == "刷新回调") {
            return unquote_value(p.raw_value);
        }
    }
    return {};
}

bool MobileUiNode::is_container() const {
    return type == "页面" || type == "弹性下拉刷新" || type == "滚动区域" ||
           type == "纵向布局" || type == "横向布局" || is_mobile_card_type(type) ||
           type == "条件渲染" || type == "循环渲染" || type == "层叠布局" ||
           type == "底部玻璃弹窗" || type == "底部毛玻璃弹窗" || type == "底部抽屉弹窗" ||
           type == "E纵列" || type == "E横行" || type == "E滚动区" ||
           type == "E弹性下拉刷新" || type == "E页面" || type == "@页面" || type == "E根容器" ||
           type == "纵列" || type == "横行" || type == "滚动区";
}

// 解析 `@后端: mobile` 花括号块语法，兼容标准模板及示例工程（含如果真/循环渲染块内控件展开预览）
MobileUiTree parse_mobile_ui_ez(std::string_view src) {
    MobileUiTree tree{};
    struct Frame {
        int32_t node_idx = -1; // -1 表示透明控制块（如 如果真 / 循环渲染），其子节点挂到外层容器
        size_t  start_pos = 0;
    };
    std::vector<Frame> stack;

    auto active_parent = [&]() -> int32_t {
        for (size_t i = stack.size(); i-- > 0;) {
            if (stack[i].node_idx >= 0) return stack[i].node_idx;
        }
        return -1;
    };

    size_t pos = 0;
    const size_t n = src.size();
    while (pos < n) {
        const size_t line_start = pos;
        size_t line_end = src.find('\n', pos);
        if (line_end == std::string_view::npos) line_end = n;
        const size_t next_pos = (line_end < n) ? (line_end + 1) : n;

        std::string_view line = src.substr(line_start, line_end - line_start);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);

        int32_t indent = 0;
        size_t first_non_ws = 0;
        while (first_non_ws < line.size() && (line[first_non_ws] == ' ' || line[first_non_ws] == '\t')) {
            indent += (line[first_non_ws] == '\t') ? 4 : 1;
            ++first_non_ws;
        }
        std::string_view trimmed = line.substr(first_non_ws);
        while (!trimmed.empty() && (trimmed.back() == ' ' || trimmed.back() == '\t')) {
            trimmed.remove_suffix(1);
        }

        if (trimmed.empty() || trimmed.starts_with("//") || trimmed.starts_with("'")) {
            pos = next_pos;
            continue;
        }

        if (trimmed == "}" || trimmed.starts_with("}")) {
            if (!stack.empty()) {
                const Frame f = stack.back();
                stack.pop_back();
                if (f.node_idx >= 0 && static_cast<size_t>(f.node_idx) < tree.nodes.size()) {
                    tree.nodes[static_cast<size_t>(f.node_idx)].close_brace_pos = line_start + first_non_ws;
                    tree.nodes[static_cast<size_t>(f.node_idx)].byte_end = next_pos;
                }
            }
            pos = next_pos;
            continue;
        }

        if (trimmed.back() == '{') {
            std::string head = trim_copy(trimmed.substr(0, trimmed.size() - 1));
            // 透明流程控制块（如果真 / 否则 / 循环渲染）不生成独立实体控件节点，直接预览其内部控件
            if (head.rfind("如果真", 0) == 0 || head.rfind("如果", 0) == 0 ||
                head.rfind("否则", 0) == 0 || head.rfind("循环渲染", 0) == 0) {
                stack.push_back(Frame{-1, line_start});
                pos = next_pos;
                continue;
            }
            if (head.rfind("@页面", 0) == 0 || head.rfind("@视图", 0) == 0) {
                const size_t sp = head.find(' ');
                if (sp != std::string::npos) tree.page_name = trim_copy(head.substr(sp + 1));
                stack.push_back(Frame{-1, line_start});
                pos = next_pos;
                continue;
            }

            std::string type_tok = head;
            std::string ident_tok;
            if (const size_t sp = head.find(' '); sp != std::string::npos) {
                type_tok = trim_copy(head.substr(0, sp));
                ident_tok = unquote_value(head.substr(sp + 1));
            }
            if (const size_t lp = type_tok.find('('); lp != std::string::npos) {
                type_tok = trim_copy(type_tok.substr(0, lp));
            }

            MobileUiNode node{};
            node.index = static_cast<int32_t>(tree.nodes.size());
            node.parent = active_parent();
            node.type = type_tok;
            node.ident = ident_tok;
            node.byte_start = line_start;
            node.byte_end = next_pos;
            node.close_brace_pos = line_end;
            node.indent_spaces = indent;
            if (node.parent >= 0) {
                tree.nodes[static_cast<size_t>(node.parent)].children.push_back(node.index);
            } else if (tree.root_index < 0) {
                tree.root_index = node.index;
                if (node.type == "页面" && !node.ident.empty()) tree.page_name = node.ident;
            }
            if (is_dock_type(node.type) && tree.dock_index < 0) {
                tree.dock_index = node.index;
            }
            tree.nodes.push_back(std::move(node));
            stack.push_back(Frame{tree.nodes.back().index, line_start});
            pos = next_pos;
            continue;
        }

        size_t colon = trimmed.find(':');
        size_t colon_len = 1;
        if (const size_t cn = trimmed.find("\xEF\xBC\x9A"); cn != std::string_view::npos && (colon == std::string_view::npos || cn < colon)) {
            colon = cn;
            colon_len = 3;
        }
        if (colon != std::string_view::npos) {
            const std::string key = trim_copy(trimmed.substr(0, colon));
            const std::string val = trim_copy(trimmed.substr(colon + colon_len));
            if (key == "@后端" || key == "@程序集") {
                pos = next_pos;
                continue;
            }
            const int32_t cur = active_parent();
            if (cur >= 0) {
                MobilePropEntry pe{};
                pe.key = key;
                pe.raw_value = val;
                pe.line_start = line_start;
                pe.line_end = line_end;
                pe.is_event = (!key.empty() && key[0] == '@') || key == "点击" ||
                              key == "切换回调" || key == "变更回调" || key == "确认回调" || key == "刷新回调";
                auto& nd = tree.nodes[static_cast<size_t>(cur)];
                nd.props.push_back(std::move(pe));
                // 多页签工程的 `条件渲染` 默认在预览中展示页签 0，其余非 0 分支折叠以防堆叠
                if (nd.type == "条件渲染" && key == "条件") {
                    if (val.find("== 1") != std::string::npos ||
                        val.find("== 2") != std::string::npos ||
                        val.find("== 3") != std::string::npos ||
                        val.find("== 4") != std::string::npos) {
                        nd.preview_hidden = true;
                    }
                }
            }
        }
        pos = next_pos;
    }

    if (!stack.empty()) {
        tree.parse_error = "存在未闭合的“{”花括号块";
    }
    return tree;
}

// ---- 工作区状态与 `.ui.ez` 双向同步控制 ---------------------------------------

MobileStudioState* get_studio(IdeApp& app) {
    auto it = g_studios.find(&app);
    return it == g_studios.end() ? nullptr : it->second.get();
}

const MobileStudioState* find_studio(const IdeApp& app) {
    auto it = g_studios.find(const_cast<IdeApp*>(&app));
    return (it == g_studios.end() || !it->second) ? nullptr : it->second.get();
}

void cancel_debounce(MobileStudioState& st) {
    if (st.debounce_timer && st.app && st.app->engine) {
        alg_timer_cancel(st.app->engine, st.debounce_timer);
        st.debounce_timer = 0;
    }
}

void update_dsl_badge(MobileStudioState& st) {
    if (!st.dsl_status || !st.app) return;
    const bool lt = st.app->light_theme;
    if (!st.tree.parse_error.empty()) {
        alg_widget_set_text(st.dsl_status, "✗ 括号未闭合");
        alg_widget_set_style_color_all(st.dsl_status, ALG_STYLE_TEXT_COLOR,
                                       lt ? alg_color{196, 36, 48, 255} : alg_color{244, 132, 152, 255});
    } else if (st.dsl_dirty) {
        alg_widget_set_text(st.dsl_status, "● 编辑中");
        alg_widget_set_style_color_all(st.dsl_status, ALG_STYLE_TEXT_COLOR,
                                       lt ? alg_color{176, 108, 0, 255} : alg_color{242, 200, 122, 255});
    } else {
        alg_widget_set_text(st.dsl_status, "● 实时同步");
        alg_widget_set_style_color_all(st.dsl_status, ALG_STYLE_TEXT_COLOR,
                                       lt ? alg_color{22, 138, 76, 255} : alg_color{112, 218, 152, 255});
    }
}

void reparse_and_refresh(MobileStudioState& st, bool sync_editor_text, bool sync_props) {
    st.tree = parse_mobile_ui_ez(st.ui_source);
    if (st.tree.root_index >= 0) {
        st.content_h = measure_and_layout_node(st.tree, st.tree.root_index, 0.0f, 0.0f, 340.0f);
    } else {
        st.content_h = 0.0f;
    }
    if (st.selected_node < 0 || static_cast<size_t>(st.selected_node) >= st.tree.nodes.size()) {
        st.selected_node = st.tree.nodes.empty() ? -1 : 0;
    }
    rebuild_live_units(st);

    if (st.app && st.app->project_doc.loaded) {
        st.app->project_doc.mobile_page_uis[st.page_name] = st.ui_source;
    }
    if (sync_editor_text && st.dsl_editor) {
        st.dsl_syncing = true;
        alg_widget_set_text(st.dsl_editor, st.ui_source.c_str());
        st.dsl_syncing = false;
        st.dsl_dirty = false;
    }
    update_dsl_badge(st);
    if (st.phone_canvas) alg_widget_invalidate(st.phone_canvas);
    if (sync_props && st.app) {
        const size_t sel = (st.selected_node >= 0 && static_cast<size_t>(st.selected_node) < st.live_units.size())
                               ? static_cast<size_t>(st.selected_node)
                               : 0u;
        st.app->selected_live_unit = sel;
        refresh_prop_target_combo(*st.app, sel);
    }
}

void open_paired_code_tab(MobileStudioState& st, const std::string& focus_sub) {
    if (!st.app) return;
    IdeApp& app = *st.app;
    const auto& asms = app.project_doc.raw.program.assemblies;
    int32_t target_asm = 0;
    for (size_t i = 0; i < asms.size(); ++i) {
        if (asms[i].name == st.page_name || asms[i].name == ("窗口程序集_" + st.page_name)) {
            target_asm = static_cast<int32_t>(i);
            break;
        }
    }
    if (target_asm == 0) {
        open_doc_by_key(app, "code:main", 0);
    } else {
        open_doc_by_key(app, "code:asm:" + std::to_string(target_asm), target_asm);
    }
    if (!focus_sub.empty()) {
        sync_status_and_title(app, ("已切换到逻辑代码页（事件子程序：" + focus_sub + "）").c_str());
    }
}

namespace {

void style_studio_btn(alg_widget btn, bool lt, bool primary) {
    if (!btn) return;
    alg_widget_set_font_size(btn, 12.0f);
    alg_widget_set_font_weight(btn, primary ? 600 : 500);
    alg_widget_set_style_number(btn, ALG_STYLE_BORDER_RADIUS, 5.0f, ALG_STYLE_ANY_STATE);
    if (primary) {
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND,
                                   lt ? alg_color{82, 68, 212, 255} : alg_color{112, 96, 236, 255}, ALG_STATE_NORMAL);
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND,
                                   lt ? alg_color{68, 54, 196, 255} : alg_color{130, 114, 246, 255}, ALG_STATE_HOVER);
        alg_widget_set_style_color_all(btn, ALG_STYLE_TEXT_COLOR, {255, 255, 255, 255});
        alg_widget_set_style_number(btn, ALG_STYLE_BORDER_WIDTH, 0.0f, ALG_STYLE_ANY_STATE);
    } else {
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND,
                                   lt ? alg_color{255, 255, 255, 255} : alg_color{46, 48, 56, 255}, ALG_STATE_NORMAL);
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND,
                                   lt ? alg_color{240, 242, 248, 255} : alg_color{58, 60, 70, 255}, ALG_STATE_HOVER);
        alg_widget_set_style_color_all(btn, ALG_STYLE_TEXT_COLOR,
                                       lt ? alg_color{30, 34, 46, 255} : alg_color{232, 235, 244, 255});
        alg_widget_set_style_color_all(btn, ALG_STYLE_BORDER_COLOR,
                                       lt ? alg_color{206, 210, 222, 255} : alg_color{68, 70, 82, 255});
        alg_widget_set_style_number(btn, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    }
}

void apply_studio_theme(MobileStudioState& st) {
    if (!st.app || !st.host_col) return;
    const bool lt = st.app->light_theme;
    const bool is_harmony = (st.app->project_doc.raw.systemInfo.target == eobjparse::sections::CompileTarget::HarmonyNativeApp);
    const alg_color bar_bg = lt ? alg_color{246, 247, 250, 255} : alg_color{34, 35, 40, 255};
    const alg_color border = lt ? alg_color{216, 220, 230, 255} : alg_color{54, 56, 66, 255};
    const alg_color text   = lt ? alg_color{28, 30, 38, 255}    : alg_color{236, 238, 244, 255};
    const alg_color panel  = lt ? alg_color{250, 251, 253, 255} : alg_color{30, 31, 36, 255};

    alg_widget_set_style_color_all(st.host_col, ALG_STYLE_BACKGROUND, panel);
    if (st.top_bar) {
        alg_widget_set_style_color_all(st.top_bar, ALG_STYLE_BACKGROUND, bar_bg);
        alg_widget_set_style_color_all(st.top_bar, ALG_STYLE_BORDER_COLOR, border);
        alg_widget_set_style_number(st.top_bar, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    }
    if (st.badge_lbl) {
        const alg_color badge_fg = is_harmony
            ? (lt ? alg_color{20, 102, 204, 255} : alg_color{128, 196, 255, 255})
            : (lt ? alg_color{14, 128, 98, 255}  : alg_color{94, 224, 186, 255});
        const alg_color badge_bg = is_harmony
            ? (lt ? alg_color{226, 240, 255, 255} : alg_color{28, 52, 86, 255})
            : (lt ? alg_color{224, 248, 240, 255} : alg_color{22, 64, 54, 255});
        alg_widget_set_style_color_all(st.badge_lbl, ALG_STYLE_BACKGROUND, badge_bg);
        alg_widget_set_style_color_all(st.badge_lbl, ALG_STYLE_TEXT_COLOR, badge_fg);
        alg_widget_set_style_number(st.badge_lbl, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    }
    if (st.page_lbl) alg_widget_set_style_color_all(st.page_lbl, ALG_STYLE_TEXT_COLOR, text);
    style_studio_btn(st.btn_preview_theme, lt, false);
    style_studio_btn(st.btn_new_page, lt, false);
    style_studio_btn(st.btn_view_code, lt, false);
    style_studio_btn(st.btn_compile, lt, true);

    if (st.dsl_host) {
        alg_widget_set_style_color_all(st.dsl_host, ALG_STYLE_BACKGROUND, panel);
        alg_widget_set_style_color_all(st.dsl_host, ALG_STYLE_BORDER_COLOR, border);
        alg_widget_set_style_number(st.dsl_host, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    }
    if (st.dsl_title) alg_widget_set_style_color_all(st.dsl_title, ALG_STYLE_TEXT_COLOR, text);
    style_studio_btn(st.dsl_apply, lt, true);
    style_studio_btn(st.dsl_toggle, lt, false);
    if (st.dsl_editor) {
        alg_widget_set_style_color_all(st.dsl_editor, ALG_STYLE_BACKGROUND,
                                       lt ? alg_color{255, 255, 255, 255} : alg_color{24, 25, 30, 255});
        alg_widget_set_style_color_all(st.dsl_editor, ALG_STYLE_TEXT_COLOR, text);
        alg_widget_set_style_color_all(st.dsl_editor, ALG_STYLE_BORDER_COLOR, border);
        alg_widget_set_style_number(st.dsl_editor, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(st.dsl_editor, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    }
    update_dsl_badge(st);
    if (st.phone_canvas) alg_widget_invalidate(st.phone_canvas);
}

void apply_dsl_collapse(MobileStudioState& st) {
    if (!st.dsl_host) return;
    const bool exp = !st.dsl_collapsed;
    algui::layout_item(st.dsl_host).width(exp ? kDslPanelExpandedW : kDslPanelCollapsedW);
    if (st.dsl_title)  alg_widget_set_visible(st.dsl_title, exp ? 1 : 0);
    if (st.dsl_status) alg_widget_set_visible(st.dsl_status, exp ? 1 : 0);
    if (st.dsl_apply)  alg_widget_set_visible(st.dsl_apply, exp ? 1 : 0);
    if (st.dsl_editor) alg_widget_set_visible(st.dsl_editor, exp ? 1 : 0);
    if (st.dsl_toggle) alg_widget_set_text(st.dsl_toggle, exp ? "›" : "‹");
    if (st.host_col) {
        algui_layout_apply(st.host_col);
        alg_widget_invalidate(st.host_col);
    }
}

void mount_studio_into_canvas(MobileStudioState& st, alg_widget target_canvas) {
    if (!st.app || !target_canvas) return;
    ensure_mobile_canvas_registered(st.app->engine);

    if (st.host_col && st.parent_canvas == target_canvas) {
        alg_widget_set_visible(st.host_col, 1);
        return;
    }
    if (st.host_col) {
        cancel_debounce(st);
        alg_widget_destroy(st.host_col);
        st.host_col = 0;
    }
    st.parent_canvas = target_canvas;

    auto host = algui::column(algui::Ui(target_canvas)).fill_parent(true).gap(0.0f);
    st.host_col = host.handle();

    // 1) 顶部移动设计器工具条
    auto bar = algui::row(algui::Ui(st.host_col)).gap(8.0f).padding(5.0f, 10.0f, 5.0f, 10.0f);
    algui::layout_item(bar.handle()).height(36.0f);
    alg_widget_set_style_string(bar.handle(), ALGUI_STYLE_ALIGN_ITEMS, "center", ALG_STYLE_ANY_STATE);
    st.top_bar = bar.handle();

    const bool is_harmony = (st.app->project_doc.raw.systemInfo.target == eobjparse::sections::CompileTarget::HarmonyNativeApp);
    st.badge_lbl = alg_label_create(st.top_bar, &kZeroRect,
                                    is_harmony ? "  HarmonyOS NEXT · ArkUI (实验性)  "
                                               : "  Android · Jetpack Compose (实验性)  ");
    alg_widget_set_font_size(st.badge_lbl, 11.5f);
    alg_widget_set_font_weight(st.badge_lbl, 600);
    alg_widget_set_text_align(st.badge_lbl, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
    algui::layout_item(st.badge_lbl).width(is_harmony ? 220.0f : 230.0f).height(24.0f);

    st.page_lbl = alg_label_create(st.top_bar, &kZeroRect, (st.page_name + ".ui.ez").c_str());
    alg_widget_set_font_size(st.page_lbl, 12.5f);
    alg_widget_set_font_weight(st.page_lbl, 600);
    algui::layout_item(st.page_lbl).flex_grow(1.0f).height(24.0f);

    st.btn_preview_theme = alg_button_create(st.top_bar, &kZeroRect, st.phone_dark ? "☀ 亮色预览" : "🌙 暗色预览");
    algui::layout_item(st.btn_preview_theme).width(86.0f).height(25.0f);
    alg_widget_on_click(st.btn_preview_theme, [](alg_widget, void* u) {
        auto& s = *static_cast<MobileStudioState*>(u);
        s.phone_dark = !s.phone_dark;
        alg_widget_set_text(s.btn_preview_theme, s.phone_dark ? "☀ 亮色预览" : "🌙 暗色预览");
        if (s.phone_canvas) alg_widget_invalidate(s.phone_canvas);
    }, &st);

    st.btn_new_page = alg_button_create(st.top_bar, &kZeroRect, "+ 新建页面");
    algui::layout_item(st.btn_new_page).width(84.0f).height(25.0f);
    alg_widget_on_click(st.btn_new_page, [](alg_widget, void* u) {
        auto& s = *static_cast<MobileStudioState*>(u);
        if (s.app) insert_new_form_cmd(*s.app, true);
    }, &st);

    st.btn_view_code = alg_button_create(st.top_bar, &kZeroRect, "逻辑代码");
    algui::layout_item(st.btn_view_code).width(76.0f).height(25.0f);
    alg_widget_on_click(st.btn_view_code, [](alg_widget, void* u) {
        open_paired_code_tab(*static_cast<MobileStudioState*>(u));
    }, &st);

    st.btn_compile = alg_button_create(st.top_bar, &kZeroRect, "编译导出");
    algui::layout_item(st.btn_compile).width(78.0f).height(25.0f);
    alg_widget_on_click(st.btn_compile, [](alg_widget, void* u) {
        auto& s = *static_cast<MobileStudioState*>(u);
        if (s.app) {
            (void)flush_to_doc(*s.app);
            prompt_and_build_project(*s.app, core::BuildMode::Dynamic, -1);
        }
    }, &st);

    // 2) 主分栏：左侧手机画布 + 右侧 .ui.ez 源码栏
    auto body_row = algui::row(algui::Ui(st.host_col)).gap(0.0f);
    algui::layout_item(body_row.handle()).flex_grow(1.0f);

    st.phone_canvas = alg_widget_create_ex(body_row.handle(), kPhoneCanvasClass, &kZeroRect);
    algui::layout_item(st.phone_canvas).flex_grow(1.0f);
    if (auto* ud = static_cast<PhoneCanvasUserData*>(alg_widget_user_data(st.phone_canvas))) {
        ud->studio = &st;
    }

    // 右侧可折叠 .ui.ez 源码面板
    auto dsl_col = algui::column(algui::Ui(body_row.handle())).gap(6.0f).padding(8.0f, 8.0f, 8.0f, 8.0f);
    algui::layout_item(dsl_col.handle()).width(kDslPanelExpandedW);
    st.dsl_host = dsl_col.handle();

    auto dsl_hdr = algui::row(algui::Ui(st.dsl_host)).gap(6.0f);
    algui::layout_item(dsl_hdr.handle()).height(26.0f);
    alg_widget_set_style_string(dsl_hdr.handle(), ALGUI_STYLE_ALIGN_ITEMS, "center", ALG_STYLE_ANY_STATE);

    st.dsl_toggle = alg_button_create(dsl_hdr.handle(), &kZeroRect, "›");
    algui::layout_item(st.dsl_toggle).width(22.0f).height(22.0f);
    alg_widget_on_click(st.dsl_toggle, [](alg_widget, void* u) {
        auto& s = *static_cast<MobileStudioState*>(u);
        s.dsl_collapsed = !s.dsl_collapsed;
        apply_dsl_collapse(s);
    }, &st);

    st.dsl_title = alg_label_create(dsl_hdr.handle(), &kZeroRect, "界面声明 (.ui.ez)");
    alg_widget_set_font_size(st.dsl_title, 12.0f);
    alg_widget_set_font_weight(st.dsl_title, 600);
    algui::layout_item(st.dsl_title).flex_grow(1.0f).height(22.0f);

    st.dsl_status = alg_label_create(dsl_hdr.handle(), &kZeroRect, "● 实时同步");
    alg_widget_set_font_size(st.dsl_status, 11.5f);
    alg_widget_set_text_align(st.dsl_status, ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE);
    algui::layout_item(st.dsl_status).width(78.0f).height(22.0f);

    st.dsl_apply = alg_button_create(dsl_hdr.handle(), &kZeroRect, "应用");
    algui::layout_item(st.dsl_apply).width(48.0f).height(22.0f);
    alg_widget_on_click(st.dsl_apply, [](alg_widget, void* u) {
        auto& s = *static_cast<MobileStudioState*>(u);
        if (s.dsl_editor) {
            const char* txt = alg_widget_get_text(s.dsl_editor);
            s.ui_source = txt ? txt : "";
            s.dsl_dirty = false;
            if (s.app) {
                s.app->project_doc.dirty = true;
                mark_active_form_tab_unsaved(*s.app);
            }
            reparse_and_refresh(s, false, true);
        }
    }, &st);

    st.dsl_editor = alg_widget_create_ex(st.dsl_host, ALGUI_CLASS_EDIT_BOX, &kZeroRect);
    algui_edit_box_set_multiline(st.dsl_editor, 1);
    alg_widget_set_font_family(st.dsl_editor, "Consolas");
    alg_widget_set_font_size(st.dsl_editor, 12.0f);
    algui::layout_item(st.dsl_editor).flex_grow(1.0f);
    algui_edit_box_on_change(st.dsl_editor, [](alg_widget, void* u) {
        auto& s = *static_cast<MobileStudioState*>(u);
        if (s.dsl_syncing || !s.app || !s.app->engine) return;
        s.dsl_dirty = true;
        update_dsl_badge(s);
        cancel_debounce(s);
        s.debounce_timer = alg_timer_start(s.app->engine, 200, 0, [](alg_engine, alg_timer, void* pu) {
            auto& ms = *static_cast<MobileStudioState*>(pu);
            ms.debounce_timer = 0;
            if (!ms.dsl_editor) return;
            const char* txt = alg_widget_get_text(ms.dsl_editor);
            ms.ui_source = txt ? txt : "";
            ms.dsl_dirty = false;
            if (ms.app) {
                ms.app->project_doc.dirty = true;
                mark_active_form_tab_unsaved(*ms.app);
            }
            reparse_and_refresh(ms, false, true);
        }, &s);
    }, &st);

    apply_studio_theme(st);
    apply_dsl_collapse(st);
}

void load_page_for_tab(MobileStudioState& st, int32_t tab_index) {
    if (!st.app) return;
    IdeApp& app = *st.app;
    int32_t fi = 0;
    alg_widget target_canvas = app.designer_canvas;
    if (tab_index >= 0 && static_cast<size_t>(tab_index) < app.doc_list.size() &&
        app.doc_list[static_cast<size_t>(tab_index)].kind == DocTabInfo::Kind::Form) {
        const auto& tab = app.doc_list[static_cast<size_t>(tab_index)];
        if (tab.form_index >= 0) fi = tab.form_index;
        if (tab.canvas) target_canvas = tab.canvas;
    }

    const auto& forms = app.project_doc.raw.resource.forms;
    std::string page_name = "主页面";
    if (fi >= 0 && static_cast<size_t>(fi) < forms.size() && !forms[static_cast<size_t>(fi)].name.empty()) {
        page_name = forms[static_cast<size_t>(fi)].name;
    }

    if (st.host_col && !st.page_name.empty() && st.page_name != page_name) {
        (void)flush_to_doc(app);
    }

    st.form_index = fi;
    st.page_name = page_name;
    app.active_form_index = fi;
    app.form_title = page_name;

    if (auto it = app.project_doc.mobile_page_uis.find(page_name);
        it != app.project_doc.mobile_page_uis.end() && !it->second.empty()) {
        st.ui_source = it->second;
    } else {
        st.ui_source = core::default_mobile_page_ui_ez(
            app.project_doc.raw.systemInfo.target,
            app.project_doc.raw.userInfo.programName,
            page_name,
            fi == 0);
        app.project_doc.mobile_page_uis[page_name] = st.ui_source;
    }

    if (app.native_host) alg_widget_set_visible(app.native_host, 0);
    mount_studio_into_canvas(st, target_canvas);
    if (st.page_lbl) alg_widget_set_text(st.page_lbl, (page_name + ".ui.ez").c_str());
    if (st.badge_lbl) {
        const bool is_harmony = (app.project_doc.raw.systemInfo.target == eobjparse::sections::CompileTarget::HarmonyNativeApp);
        alg_widget_set_text(st.badge_lbl,
                            is_harmony ? "  HarmonyOS NEXT · ArkUI (实验性)  "
                                       : "  Android · Jetpack Compose (实验性)  ");
    }
    apply_studio_theme(st);
    st.scroll_y = 0.0f;
    st.selected_node = 0;
    reparse_and_refresh(st, true, true);
    if (st.host_col) {
        algui_layout_apply(st.host_col);
        alg_widget_invalidate(st.host_col);
    }
}

} // namespace
} // namespace detail

// ============================================================================
//  公开生命周期与 `.ui.ez` 同步接口
// ============================================================================

void mount(IdeApp& app, int32_t tab_index) {
    if (!using_mobile_native(app)) return;
    auto& slot = detail::g_studios[&app];
    if (!slot) {
        slot = std::make_unique<detail::MobileStudioState>();
        slot->app = &app;
    }
    if (app.doc_tabs && !app.doc_list.empty() && !app.project_doc.raw.resource.forms.empty()) {
        const auto& f0 = app.project_doc.raw.resource.forms.front();
        const std::string title = (f0.name.empty() ? std::string("主页面") : f0.name) + ":设计";
        algui_tab_set_page_title(app.doc_tabs, 0, title.c_str());
        app.doc_list[0].title = title;
        app.doc_list[0].form_index = 0;
        app.doc_list[0].form_id = f0.id ? f0.id : 0x52010001u;
        set_form0_tab_visible(app, true);
    }
    detail::load_page_for_tab(*slot, tab_index);
}

void activate(IdeApp& app, int32_t tab_index) {
    mount(app, tab_index);
}

void sync(IdeApp& app) {
    auto* st = detail::get_studio(app);
    if (!st || !using_mobile_native(app)) return;
    if (st->host_col) {
        algui_layout_apply(st->host_col);
        alg_widget_invalidate(st->host_col);
    }
}

void reset(IdeApp& app) {
    auto it = detail::g_studios.find(&app);
    if (it == detail::g_studios.end()) return;
    if (it->second) {
        detail::cancel_debounce(*it->second);
        if (it->second->host_col) {
            alg_widget_destroy(it->second->host_col);
            it->second->host_col = 0;
        }
    }
    detail::g_studios.erase(it);
}

void refresh_theme(IdeApp& app) {
    if (auto* st = detail::get_studio(app)) {
        detail::apply_studio_theme(*st);
    }
}

bool flush_to_doc(IdeApp& app) {
    auto* st = detail::get_studio(app);
    if (!st || !using_mobile_native(app)) return true;
    detail::cancel_debounce(*st);
    if (st->dsl_editor) {
        const char* txt = alg_widget_get_text(st->dsl_editor);
        if (txt) st->ui_source = txt;
        st->dsl_dirty = false;
    }
    app.project_doc.mobile_page_uis[st->page_name] = st->ui_source;
    return true;
}

void on_page_renamed(IdeApp& app, const std::string& old_name, const std::string& new_name) {
    auto* st = detail::get_studio(app);
    if (!st || new_name.empty()) return;
    if (st->page_name == old_name) {
        st->page_name = new_name;
        if (st->page_lbl) alg_widget_set_text(st->page_lbl, (new_name + ".ui.ez").c_str());
    }
}

} // namespace mobile_designer
} // namespace easycore_ide
