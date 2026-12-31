#include "ide_mobile_designer.hpp"
#include "ide_app.hpp"
#include "ide_core/ide_project_store.hpp"

#include <algui/algui_edit.h>
#include <algui/algui_extras.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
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
namespace {

constexpr const char* kPhoneCanvasClass = "easycore.mobile_phone_canvas";
constexpr alg_rect kZeroRect{0.0f, 0.0f, 0.0f, 0.0f};
constexpr float kDslPanelExpandedW = 324.0f;
constexpr float kDslPanelCollapsedW = 30.0f;

// ---- 轻量通用文本与绘图工具 ---------------------------------------------------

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

bool parse_bool_zh(std::string_view raw, bool fallback = false) {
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

alg_color with_alpha(alg_color c, float factor) noexcept {
    c.a = static_cast<uint8_t>(std::lround(std::clamp(static_cast<float>(c.a) * factor, 0.0f, 255.0f)));
    return c;
}

void draw_text_px(alg_canvas* c, alg_widget owner, const char* text,
                  const alg_rect& r, alg_color color, float size_px, int32_t weight,
                  alg_halign h = ALG_ALIGN_LEFT, alg_valign v = ALG_VALIGN_MIDDLE) {
    if (!c || !text || !*text || r.w <= 1.0f || r.h <= 1.0f || color.a == 0) return;
    alg_text_effect_desc fx{};
    fx.kind = ALG_TEXT_FX_PLAIN;
    fx.size_pt = size_px;
    fx.weight = weight;
    fx.fill = color;
    alg_canvas_push_clip_rect(c, &r);
    (void)alg_canvas_draw_text_effect(c, owner, text, &r, h, v, &fx);
    alg_canvas_pop_clip(c);
}

// ---- @后端: mobile `.ui.ez` 源码 AST 节点 ------------------------------------

// 将简单字符串拼接/状态表达式美化为预览文案（例如 `"点击计数（" + 到文本 (点击次数) + "）"` -> `点击计数（0）`）
std::string preview_text_expr(std::string_view raw, std::string_view fallback = {}) {
    std::string s = trim_copy(raw);
    if (s.empty()) return std::string(fallback);
    // 单纯字符串字面量直接去引号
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
    return t == "确认弹窗" || t == "顶部轻提示" || t == "加载等待遮罩" || t == "底部玻璃弹窗";
}

bool is_dock_type(std::string_view t) {
    return t == "底部悬浮玻璃导航栏" || t == "E底部导航栏" || t == "底部导航栏";
}

struct MobilePropEntry {
    std::string key;
    std::string raw_value;
    size_t      line_start = 0;
    size_t      line_end = 0;
    bool        is_event = false;
};

struct MobileUiNode {
    int32_t                      index = 0;
    int32_t                      parent = -1;
    std::string                  type;          // 例如 "液态玻璃卡片" / "主操作按钮" / "呼吸光晕评分"
    std::string                  ident;         // 可选控件名
    std::vector<MobilePropEntry> props;
    std::vector<int32_t>         children;
    size_t                       byte_start = 0;
    size_t                       byte_end = 0;
    size_t                       close_brace_pos = 0;
    int32_t                      indent_spaces = 4;
    alg_rect                     layout_rect{}; // 相对手机屏幕内容原点 (0,0) 的布局矩形
    bool                         preview_hidden = false;

    std::string prop_raw(std::string_view k1, std::string_view k2 = {}, std::string_view fallback = {}) const {
        for (const auto& p : props) {
            if (p.key == k1 || (!k2.empty() && p.key == k2)) {
                return p.raw_value;
            }
        }
        return std::string(fallback);
    }
    std::string prop_str(std::string_view k1, std::string_view k2 = {}, std::string_view fallback = {}) const {
        for (const auto& p : props) {
            if (p.key == k1 || (!k2.empty() && p.key == k2)) {
                return preview_text_expr(p.raw_value, fallback);
            }
        }
        return std::string(fallback);
    }
    bool has_prop(std::string_view k) const {
        for (const auto& p : props) if (p.key == k) return true;
        return false;
    }
    std::string event_handler() const {
        for (const auto& p : props) {
            if (p.is_event || p.key == "@点击" || p.key == "点击" || p.key == "确认回调" ||
                p.key == "切换回调" || p.key == "变更回调" || p.key == "刷新回调") {
                return unquote_value(p.raw_value);
            }
        }
        return {};
    }
    bool is_container() const {
        return type == "页面" || type == "弹性下拉刷新" || type == "滚动区域" ||
               type == "纵向布局" || type == "横向布局" || type == "液态玻璃卡片" ||
               type == "条件渲染" || type == "循环渲染" || type == "层叠布局" ||
               type == "底部玻璃弹窗" ||
               type == "E纵列" || type == "E横行" || type == "E卡片" || type == "E滚动区" ||
               type == "E弹性下拉刷新" || type == "E页面" || type == "@页面" || type == "E根容器" ||
               type == "纵列" || type == "横行" || type == "卡片" || type == "滚动区";
    }
};

struct MobileUiTree {
    std::vector<MobileUiNode> nodes;
    int32_t                   root_index = -1;
    int32_t                   dock_index = -1; // 页面顶层悬浮底部导航栏（固定悬浮于屏幕底部）
    std::string               page_name;
    std::string               parse_error;
};

// 解析 `@后端: mobile` 花括号块语法，兼容标准模板及旗舰示例（含如果真/循环渲染透传）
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

        // 跳过空行与注释（// 或 '）
        if (trimmed.empty() || trimmed.starts_with("//") || trimmed.starts_with("'")) {
            pos = next_pos;
            continue;
        }

        // 闭合块 `}`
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

        // 开块 `<头部> {`
        if (trimmed.back() == '{') {
            std::string head = trim_copy(trimmed.substr(0, trimmed.size() - 1));
            // 透明流程控制块（如果真 / 否则 / 循环渲染）不生成实体控件节点，让内部控件直出预览
            if (head.rfind("如果真", 0) == 0 || head.rfind("如果", 0) == 0 ||
                head.rfind("否则", 0) == 0 || head.rfind("循环渲染", 0) == 0) {
                stack.push_back(Frame{-1, line_start});
                pos = next_pos;
                continue;
            }
            // `@页面 名称 {` 或 `@视图 名称 {`
            if (head.rfind("@页面", 0) == 0 || head.rfind("@视图", 0) == 0) {
                const size_t sp = head.find(' ');
                if (sp != std::string::npos) tree.page_name = trim_copy(head.substr(sp + 1));
                stack.push_back(Frame{-1, line_start});
                pos = next_pos;
                continue;
            }

            // 拆分类型与可选标识（如 `E按钮 主按钮` 或 `E卡片`）
            std::string type_tok = head;
            std::string ident_tok;
            if (const size_t sp = head.find(' '); sp != std::string::npos) {
                type_tok = trim_copy(head.substr(0, sp));
                ident_tok = unquote_value(head.substr(sp + 1));
            }
            // 去掉可能的括号参数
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

        // 属性行 `键: 值` 或 `键：值`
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
                // 多页签旗舰工程的 `条件渲染` 默认在预览中展示页签 0，其余非 0 分支折叠以防堆叠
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

// ---- 手机界面 Pulsr Liquid Glass 布局计算 -------------------------------------

float measure_and_layout_node(MobileUiTree& tree, int32_t idx, float x, float y, float avail_w) {
    if (idx < 0 || static_cast<size_t>(idx) >= tree.nodes.size()) return 0.0f;
    auto& node = tree.nodes[static_cast<size_t>(idx)];
    const std::string& t = node.type;

    if (node.preview_hidden || is_overlay_type(t)) {
        node.layout_rect = {x, y, 0.0f, 0.0f};
        return 0.0f;
    }
    // 页面根级悬浮底部导航栏由画布固定绘制于屏幕底端，不占滚动流高度
    if (idx == tree.dock_index && node.parent == tree.root_index) {
        node.layout_rect = {12.0f, 0.0f, std::max(120.0f, avail_w - 24.0f), 50.0f};
        return 0.0f;
    }

    if (t == "E顶部栏" || t == "顶部栏") {
        const std::string sub = node.prop_str("副标题", "子标题");
        const float h = sub.empty() ? 44.0f : 56.0f;
        node.layout_rect = {x, y, avail_w, h};
        return h;
    }
    if (is_dock_type(t)) {
        const float h = 50.0f;
        node.layout_rect = {x, y, avail_w, h};
        return h;
    }
    if (t == "间距") {
        const float h = std::clamp(parse_float_or(node.prop_str("高度", "大小"), 12.0f), 4.0f, 48.0f);
        node.layout_rect = {x, y, avail_w, h};
        return h;
    }
    if (t == "文本" || t == "E标签" || t == "标签") {
        const std::string sty = node.prop_str("样式");
        float def_fsz = 13.0f;
        if (sty == "标题") def_fsz = 20.0f;
        else if (sty == "副标题") def_fsz = 14.5f;
        else if (sty == "说明") def_fsz = 11.5f;
        else if (sty == "强调") def_fsz = 13.5f;
        const float fsz = std::clamp(parse_float_or(node.prop_str("字号"), def_fsz), 10.0f, 30.0f);
        const std::string txt = node.prop_str("内容", "文本", "文本标签");
        const float approx_w = static_cast<float>(txt.size()) * (fsz * 0.43f);
        const int lines = std::clamp(static_cast<int>(std::ceil(approx_w / std::max(44.0f, avail_w))), 1, 4);
        const float h = std::max(fsz + 7.0f, static_cast<float>(lines) * (fsz + 5.0f));
        node.layout_rect = {x, y, avail_w, h};
        return h;
    }
    if (t == "胶囊标签" || t == "E状态胶囊" || t == "状态胶囊" || t == "E徽章" || t == "徽章") {
        const float h = 26.0f;
        const std::string txt = node.prop_str("文字", "文本", "标签");
        const float w = std::min(avail_w, std::max(64.0f, static_cast<float>(txt.size()) * 4.8f + 24.0f));
        node.layout_rect = {x, y, w, h};
        return h;
    }
    if (t == "呼吸光晕评分") {
        const float h = 136.0f;
        node.layout_rect = {x, y, avail_w, h};
        return h;
    }
    if (t == "香槟洞察卡") {
        const std::string body = node.prop_str("正文", "内容");
        const float h = body.size() > 60 ? 96.0f : 82.0f;
        node.layout_rect = {x, y, avail_w, h};
        return h;
    }
    if (t == "主操作按钮" || t == "E按钮" || t == "按钮") {
        const bool rich = (t == "主操作按钮") && (!node.prop_str("副标题").empty() || !node.prop_str("眉标").empty());
        const float def_h = rich ? 66.0f : 42.0f;
        const float h = std::clamp(parse_float_or(node.prop_str("高度"), def_h), 34.0f, 82.0f);
        node.layout_rect = {x, y, avail_w, h};
        return h;
    }
    if (t == "E输入框" || t == "输入框") {
        const bool has_lbl = !node.prop_str("标签").empty();
        const float h = has_lbl ? 60.0f : 42.0f;
        node.layout_rect = {x, y, avail_w, h};
        return h;
    }
    if (t == "E开关" || t == "开关") {
        const float h = 40.0f;
        node.layout_rect = {x, y, avail_w, h};
        return h;
    }
    if (t == "E滑块" || t == "滑块") {
        const float h = 48.0f;
        node.layout_rect = {x, y, avail_w, h};
        return h;
    }
    if (t == "临床三色条") {
        const float h = 50.0f;
        node.layout_rect = {x, y, avail_w, h};
        return h;
    }
    if (t == "评分环" || t == "E体态评分环" || t == "体态评分环") {
        const float size = std::min(avail_w, std::clamp(parse_float_or(node.prop_str("直径", "尺寸"), 88.0f), 60.0f, 128.0f));
        node.layout_rect = {x, y, size, size};
        return size;
    }
    if (t == "长按确认表盘") {
        const float size = std::min(avail_w, 64.0f);
        node.layout_rect = {x, y, size, size};
        return size;
    }
    if (t == "E分割线" || t == "分割线") {
        const float h = 10.0f;
        node.layout_rect = {x, y, avail_w, h};
        return h;
    }
    if (t == "E进度条" || t == "进度条") {
        const bool has_lbl = !node.prop_str("标签", "标题").empty();
        const float h = has_lbl ? 34.0f : 18.0f;
        node.layout_rect = {x, y, avail_w, h};
        return h;
    }
    if (t == "E图片" || t == "图片") {
        const float h = std::clamp(parse_float_or(node.prop_str("高度"), 116.0f), 48.0f, 220.0f);
        node.layout_rect = {x, y, avail_w, h};
        return h;
    }

    // 容器：横向布局 / E横行
    if (t == "横向布局" || t == "E横行" || t == "横行") {
        const float gap = std::clamp(parse_float_or(node.prop_str("间距"), 8.0f), 0.0f, 28.0f);
        const float pad = std::clamp(parse_float_or(node.prop_str("内边距"), 0.0f), 0.0f, 24.0f);
        const bool space_between = parse_bool_zh(node.prop_str("两端对齐"), false);
        const auto children = node.children;
        std::vector<int32_t> vis;
        for (int32_t cid : children) {
            if (!tree.nodes[static_cast<size_t>(cid)].preview_hidden && !is_overlay_type(tree.nodes[static_cast<size_t>(cid)].type)) {
                vis.push_back(cid);
            }
        }
        const size_t cnt = vis.size();
        if (cnt == 0) {
            node.layout_rect = {x, y, avail_w, 38.0f};
            return 38.0f;
        }
        const float inner_w = std::max(40.0f, avail_w - pad * 2.0f - gap * static_cast<float>(cnt - 1));
        float fixed_sum = 0.0f;
        size_t flex_cnt = 0;
        std::vector<float> widths(cnt, 0.0f);
        for (size_t i = 0; i < cnt; ++i) {
            const auto& ch = tree.nodes[static_cast<size_t>(vis[i])];
            if (ch.type == "评分环" || ch.type == "E体态评分环" || ch.type == "体态评分环") {
                widths[i] = std::clamp(parse_float_or(ch.prop_str("直径", "尺寸"), 88.0f), 60.0f, 116.0f);
                fixed_sum += widths[i];
            } else if (ch.type == "长按确认表盘") {
                widths[i] = 64.0f;
                fixed_sum += widths[i];
            } else if (ch.type == "胶囊标签" || ch.type == "E状态胶囊" || ch.type == "状态胶囊") {
                const std::string txt = ch.prop_str("文字", "文本", "标签");
                widths[i] = std::clamp(static_cast<float>(txt.size()) * 4.8f + 22.0f, 58.0f, inner_w * 0.48f);
                fixed_sum += widths[i];
            } else {
                ++flex_cnt;
            }
        }
        const float flex_w = (flex_cnt > 0) ? std::max(44.0f, (inner_w - fixed_sum) / static_cast<float>(flex_cnt)) : 0.0f;
        float cx = x + pad;
        float max_h = 0.0f;
        std::vector<float> heights(cnt, 0.0f);
        for (size_t i = 0; i < cnt; ++i) {
            const float cw = (widths[i] > 0.0f) ? widths[i] : flex_w;
            heights[i] = measure_and_layout_node(tree, vis[i], cx, y + pad, cw);
            if (heights[i] > max_h) max_h = heights[i];
            cx += cw + gap;
        }
        // 两端对齐且全为定宽（或 2 个子项）时把末项贴右对齐，并做垂直居中微调
        if (space_between && cnt == 2 && widths[1] > 0.0f) {
            auto& right_nd = tree.nodes[static_cast<size_t>(vis[1])];
            right_nd.layout_rect.x = x + avail_w - pad - right_nd.layout_rect.w;
        }
        for (size_t i = 0; i < cnt; ++i) {
            auto& ch = tree.nodes[static_cast<size_t>(vis[i])];
            if (ch.layout_rect.h < max_h - 2.0f && !ch.is_container()) {
                ch.layout_rect.y = y + pad + (max_h - ch.layout_rect.h) * 0.5f;
            }
        }
        const float total_h = std::max(30.0f, max_h + pad * 2.0f);
        node.layout_rect = {x, y, avail_w, total_h};
        return total_h;
    }

    // 容器：页面 / 弹性下拉刷新 / 滚动区域 / 液态玻璃卡片 / 纵向布局 / 条件渲染 / 层叠布局
    const bool is_card = (t == "液态玻璃卡片" || t == "E卡片" || t == "卡片");
    const bool is_page_shell = (t == "页面" || t == "弹性下拉刷新" || t == "条件渲染" || t == "循环渲染" || t == "层叠布局");
    const float def_pad = is_card ? 15.0f : (t == "滚动区域" ? 14.0f : (is_page_shell ? 0.0f : (node.parent < 0 ? 12.0f : 0.0f)));
    const float pad = std::clamp(parse_float_or(node.prop_str("内边距"), def_pad), 0.0f, 24.0f);
    const float gap = std::clamp(parse_float_or(node.prop_str("间距"), is_card ? 8.0f : (is_page_shell ? 0.0f : 11.0f)), 0.0f, 28.0f);
    const auto children = node.children;
    if (children.empty()) {
        const float h = is_card ? 62.0f : (is_page_shell ? 20.0f : 36.0f);
        node.layout_rect = {x, y, avail_w, h};
        return h;
    }
    float cy = y + pad;
    const float inner_w = std::max(40.0f, avail_w - pad * 2.0f);
    bool any_drawn = false;
    for (size_t i = 0; i < children.size(); ++i) {
        const int32_t cid = children[i];
        const float prev_cy = cy;
        if (any_drawn) cy += gap;
        const float ch = measure_and_layout_node(tree, cid, x + pad, cy, inner_w);
        if (ch > 0.0f) {
            cy += ch;
            any_drawn = true;
        } else {
            cy = prev_cy;
        }
    }
    const float total_h = std::max(is_page_shell ? 0.0f : 34.0f, (cy - y) + pad);
    node.layout_rect = {x, y, avail_w, total_h};
    return total_h;
}

// ---- Pulsr Liquid Glass 手机控件渲染 -----------------------------------------

struct PhoneTheme {
    alg_color bg;
    alg_color card;
    alg_color card_border;
    alg_color text;
    alg_color text_sub;
    alg_color accent;
    alg_color accent_soft;
    alg_color pill_bg;
    alg_color input_bg;
    alg_color track_bg;
    alg_color champagne_bg;
    alg_color champagne_border;
    alg_color champagne_accent;
    alg_color cta_bg;
    alg_color cta_fg;
    alg_color cta_sub;
};

PhoneTheme make_phone_theme(bool dark, bool is_harmony) noexcept {
    const alg_color accent = is_harmony ? alg_color{46, 134, 245, 255} : alg_color{20, 158, 128, 255};
    if (!dark) {
        return PhoneTheme{
            /* bg               */ {242, 241, 238, 255}, // Pulsr Warm Porcelain
            /* card             */ {255, 255, 255, 244},
            /* card_border      */ {226, 224, 218, 255},
            /* text             */ {22, 24, 30, 255},
            /* text_sub         */ {110, 114, 124, 255},
            /* accent           */ accent,
            /* accent_soft      */ with_alpha(accent, 0.14f),
            /* pill_bg          */ {236, 235, 230, 255},
            /* input_bg         */ {246, 245, 242, 255},
            /* track_bg         */ {218, 216, 210, 255},
            /* champagne_bg     */ {250, 244, 231, 248},
            /* champagne_border */ {226, 206, 166, 255},
            /* champagne_accent */ {162, 116, 36, 255},
            /* cta_bg           */ {24, 26, 32, 255},
            /* cta_fg           */ {255, 255, 255, 255},
            /* cta_sub          */ {182, 186, 198, 255},
        };
    }
    return PhoneTheme{
        /* bg               */ {14, 14, 16, 255}, // Pulsr Warm Carbon
        /* card             */ {26, 27, 32, 246},
        /* card_border      */ {48, 50, 62, 255},
        /* text             */ {244, 245, 248, 255},
        /* text_sub         */ {148, 152, 166, 255},
        /* accent           */ accent,
        /* accent_soft      */ with_alpha(accent, 0.24f),
        /* pill_bg          */ {38, 40, 48, 255},
        /* input_bg         */ {32, 34, 42, 255},
        /* track_bg         */ {58, 60, 74, 255},
        /* champagne_bg     */ {44, 38, 28, 246},
        /* champagne_border */ {112, 92, 54, 255},
        /* champagne_accent */ {232, 192, 114, 255},
        /* cta_bg           */ accent,
        /* cta_fg           */ {255, 255, 255, 255},
        /* cta_sub          */ {226, 240, 255, 230},
    };
}

void paint_dock_widget(alg_canvas* c, alg_widget owner, const MobileUiNode& node,
                       const alg_rect& r, const PhoneTheme& pt, bool selected, bool hovered) {
    const std::string raw_tabs = node.prop_str("项目", "选项", "总览|探索|我的");
    const int active_tab = std::max(0, static_cast<int>(parse_float_or(node.prop_str("当前索引", "当前"), 0.0f)));
    std::vector<std::string> tabs;
    const char sep = (raw_tabs.find('|') != std::string::npos) ? '|' : ',';
    size_t p = 0;
    while (p <= raw_tabs.size()) {
        size_t pos = raw_tabs.find(sep, p);
        if (pos == std::string::npos) pos = raw_tabs.size();
        const std::string tok = trim_copy(std::string_view(raw_tabs).substr(p, pos - p));
        if (!tok.empty()) tabs.push_back(tok);
        p = pos + 1;
    }
    if (tabs.empty()) tabs = {"总览", "探索", "我的"};
    alg_canvas_draw_round_rect_shadow(c, &r, 25.0f, 0.0f, 4.0f, 12.0f, 0.0f, {0, 0, 0, 34});
    alg_canvas_fill_round_rect(c, &r, 25.0f, pt.card);
    alg_canvas_stroke_round_rect(c, &r, 25.0f, pt.card_border, 1.0f);
    const float tw = (r.w - 10.0f) / static_cast<float>(tabs.size());
    for (size_t i = 0; i < tabs.size(); ++i) {
        const alg_rect tr{r.x + 5.0f + tw * static_cast<float>(i), r.y + 5.0f, tw, r.h - 10.0f};
        const bool act = (static_cast<int>(i) == active_tab);
        if (act) alg_canvas_fill_round_rect(c, &tr, 20.0f, pt.accent_soft);
        draw_text_px(c, owner, tabs[i].c_str(), tr, act ? pt.accent : pt.text_sub, 12.0f,
                     act ? 700 : 500, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
    }
    if (selected) {
        const alg_rect sr{r.x - 1.5f, r.y - 1.5f, r.w + 3.0f, r.h + 3.0f};
        alg_canvas_stroke_round_rect(c, &sr, 26.0f, {108, 92, 231, 255}, 2.0f);
    } else if (hovered) {
        const alg_rect hr{r.x - 1.0f, r.y - 1.0f, r.w + 2.0f, r.h + 2.0f};
        alg_canvas_stroke_round_rect(c, &hr, 26.0f, {108, 92, 231, 130}, 1.25f);
    }
}

void paint_mobile_node(alg_canvas* c, alg_widget owner, const MobileUiTree& tree, int32_t idx,
                       float ox, float oy, const PhoneTheme& pt, int32_t sel_idx, int32_t hover_idx) {
    if (idx < 0 || static_cast<size_t>(idx) >= tree.nodes.size()) return;
    const auto& node = tree.nodes[static_cast<size_t>(idx)];
    if (node.preview_hidden || is_overlay_type(node.type)) return;
    if (idx == tree.dock_index && node.parent == tree.root_index) return;

    const alg_rect r{ox + node.layout_rect.x, oy + node.layout_rect.y, node.layout_rect.w, node.layout_rect.h};
    const std::string& t = node.type;

    if (t == "液态玻璃卡片" || t == "E卡片" || t == "卡片") {
        const float rad = std::clamp(parse_float_or(node.prop_str("圆角"), 22.0f), 8.0f, 28.0f);
        alg_canvas_fill_round_rect(c, &r, rad, pt.card);
        const alg_rect br{r.x + 0.5f, r.y + 0.5f, r.w - 1.0f, r.h - 1.0f};
        alg_canvas_stroke_round_rect(c, &br, rad, pt.card_border, 1.0f);
    } else if (t == "呼吸光晕评分") {
        const float score = std::clamp(parse_float_or(node.prop_str("总分", "分数"), 92.0f), 0.0f, 100.0f);
        const std::string tag   = node.prop_str("标签", "", "OPENEASY RUNTIME");
        const std::string grade = node.prop_str("等级", "", "极佳");
        const std::string unit  = node.prop_str("单位", "", "分");
        const std::string l_name = node.prop_str("左指标名", "", "原生渲染");
        const std::string l_val  = node.prop_str("左指标值", "", "98");
        const std::string l_sub  = node.prop_str("左副标题");
        const std::string r_name = node.prop_str("右指标名", "", "Rust 内核");
        const std::string r_val  = node.prop_str("右指标值", "", "95");
        const std::string r_sub  = node.prop_str("右副标题");

        alg_canvas_fill_round_rect(c, &r, 22.0f, pt.card);
        alg_canvas_stroke_round_rect(c, &r, 22.0f, pt.card_border, 1.0f);
        // 左侧自适应柔和光晕环（保证在 1360x760 标准窗与 1920x1080 全屏均零裁切）
        const bool compact = (r.w < 276.0f);
        const float side = std::clamp(r.w * (compact ? 0.32f : 0.30f), 68.0f, 88.0f);
        const float pad_l = compact ? 10.0f : 14.0f;
        const alg_rect glow_r{r.x + pad_l - 3.0f, r.y + (r.h - side) * 0.5f - 3.0f, side + 6.0f, side + 6.0f};
        alg_canvas_fill_ellipse(c, &glow_r, with_alpha(pt.accent, 0.11f));
        const alg_rect ring_r{r.x + pad_l, r.y + (r.h - side) * 0.5f, side, side};
        alg_canvas_fill_ring_sector(c, &ring_r, side * 0.38f, -90.0f, 360.0f, pt.track_bg);
        alg_canvas_fill_ring_sector(c, &ring_r, side * 0.38f, -90.0f, 360.0f * (score / 100.0f), pt.accent);
        char sbuf[24]{};
        std::snprintf(sbuf, sizeof(sbuf), "%.0f", score);
        draw_text_px(c, owner, sbuf, {ring_r.x, ring_r.y + side * 0.18f, side, side * 0.38f},
                     pt.text, compact ? 20.0f : 24.0f, 700, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
        const std::string sub_grade = grade + " · " + unit;
        draw_text_px(c, owner, sub_grade.c_str(), {ring_r.x, ring_r.y + side * 0.57f, side, side * 0.22f},
                     pt.accent, compact ? 9.0f : 10.0f, 600, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);

        // 右侧眉标 + 左右双指标玻璃子卡
        const float rx = ring_r.x + side + (compact ? 10.0f : 14.0f);
        const float rw = std::max(72.0f, r.x + r.w - rx - pad_l);
        draw_text_px(c, owner, tag.c_str(), {rx, r.y + 11.0f, rw, 15.0f}, pt.accent,
                     compact ? 8.5f : 9.5f, 700, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
        if (rw < 126.0f) {
            // 窄窗紧凑上下双行指标条，保证两项名称与数值完整无裁切
            const float row_h = (r.h - 40.0f) * 0.5f;
            auto draw_row = [&](float my, const std::string& nm, const std::string& vl) {
                const alg_rect mr{rx, my, rw, row_h - 3.0f};
                alg_canvas_fill_round_rect(c, &mr, 10.0f, pt.pill_bg);
                draw_text_px(c, owner, nm.c_str(), {mr.x + 8.0f, mr.y, mr.w - 38.0f, mr.h},
                             pt.text_sub, 10.0f, 500, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
                draw_text_px(c, owner, vl.c_str(), {mr.x + mr.w - 34.0f, mr.y, 26.0f, mr.h},
                             pt.text, 13.5f, 700, ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE);
            };
            draw_row(r.y + 30.0f, l_name, l_val);
            draw_row(r.y + 30.0f + row_h + 2.0f, r_name, r_val);
        } else {
            const float mgap = compact ? 6.0f : 8.0f;
            const float half_w = (rw - mgap) * 0.5f;
            auto draw_metric = [&](float mx, const std::string& nm, const std::string& vl, const std::string& sb) {
                const alg_rect mr{mx, r.y + 32.0f, half_w, r.h - 44.0f};
                alg_canvas_fill_round_rect(c, &mr, 12.0f, pt.pill_bg);
                draw_text_px(c, owner, nm.c_str(), {mr.x + 6.0f, mr.y + 7.0f, mr.w - 12.0f, 15.0f},
                             pt.text_sub, compact ? 9.5f : 10.5f, 500);
                draw_text_px(c, owner, vl.c_str(), {mr.x + 6.0f, mr.y + 25.0f, mr.w - 12.0f, 24.0f},
                             pt.text, compact ? 16.0f : 19.0f, 700);
                if (!sb.empty()) {
                    draw_text_px(c, owner, sb.c_str(), {mr.x + 6.0f, mr.y + mr.h - 20.0f, mr.w - 12.0f, 15.0f},
                                 pt.text_sub, 9.0f, 500);
                }
            };
            draw_metric(rx, l_name, l_val, l_sub);
            draw_metric(rx + half_w + mgap, r_name, r_val, r_sub);
        }
    } else if (t == "香槟洞察卡") {
        const std::string title = node.prop_str("标题", "", "智能洞察");
        const std::string body  = node.prop_str("正文", "内容", "");
        const std::string act   = node.prop_str("操作文字");
        const bool compact = (r.w < 268.0f);
        alg_canvas_fill_round_rect(c, &r, 18.0f, pt.champagne_bg);
        alg_canvas_stroke_round_rect(c, &r, 18.0f, pt.champagne_border, 1.0f);
        const float btn_w = act.empty() ? 0.0f : (compact ? 56.0f : 66.0f);
        const float tx_w = std::max(60.0f, r.w - 22.0f - (btn_w > 0.0f ? btn_w + 6.0f : 0.0f));
        draw_text_px(c, owner, title.c_str(), {r.x + 12.0f, r.y + 11.0f, tx_w, 20.0f},
                     pt.champagne_accent, compact ? 11.5f : 13.0f, 700);
        draw_text_px(c, owner, body.c_str(), {r.x + 12.0f, r.y + 34.0f, tx_w, r.h - 42.0f},
                     pt.text, compact ? 10.5f : 11.5f, 400, ALG_ALIGN_LEFT, ALG_VALIGN_TOP);
        if (!act.empty()) {
            const alg_rect br{r.x + r.w - btn_w - 10.0f, r.y + (r.h - 26.0f) * 0.5f, btn_w, 26.0f};
            alg_canvas_fill_round_rect(c, &br, 13.0f, pt.champagne_accent);
            draw_text_px(c, owner, act.c_str(), br, {255, 255, 255, 255}, compact ? 10.0f : 11.0f, 600,
                         ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
        }
    } else if (t == "E顶部栏" || t == "顶部栏") {
        const std::string title = node.prop_str("标题", "文本", "主页面");
        const std::string sub   = node.prop_str("副标题", "子标题");
        draw_text_px(c, owner, title.c_str(), {r.x + 2.0f, r.y + 2.0f, r.w - 4.0f, 26.0f}, pt.text, 20.0f, 700);
        if (!sub.empty()) {
            draw_text_px(c, owner, sub.c_str(), {r.x + 2.0f, r.y + 30.0f, r.w - 4.0f, 18.0f}, pt.text_sub, 11.5f, 500);
        }
    } else if (t == "文本" || t == "E标签" || t == "标签") {
        const std::string txt = node.prop_str("内容", "文本", "文本标签");
        const std::string sty = node.prop_str("样式");
        float def_fsz = 12.5f;
        bool def_bold = false;
        alg_color fg = pt.text;
        if (sty == "标题") { def_fsz = std::clamp(r.w * 0.115f, 14.5f, 20.0f); def_bold = true; }
        else if (sty == "副标题") { def_fsz = 13.5f; def_bold = true; }
        else if (sty == "说明") { def_fsz = 11.0f; fg = pt.text_sub; }
        else if (sty == "强调") { def_fsz = 13.0f; def_bold = true; fg = pt.accent; }
        const float fsz = std::clamp(parse_float_or(node.prop_str("字号"), def_fsz), 10.0f, 30.0f);
        const bool bold = parse_bool_zh(node.prop_str("粗体"), def_bold);
        const std::string col_s = node.prop_str("颜色");
        if (col_s == "次色" || col_s == "灰色" || col_s == "次要") fg = pt.text_sub;
        else if (col_s == "主色" || col_s == "强调色") fg = pt.accent;
        else (void)parse_hex_color(col_s, fg);
        const std::string align_s = node.prop_str("对齐");
        const alg_halign ha = (align_s == "居中") ? ALG_ALIGN_CENTER : (align_s == "右对齐" ? ALG_ALIGN_RIGHT : ALG_ALIGN_LEFT);
        draw_text_px(c, owner, txt.c_str(), r, fg, fsz, bold ? 700 : 400, ha, ALG_VALIGN_TOP);
    } else if (t == "胶囊标签" || t == "E状态胶囊" || t == "状态胶囊" || t == "E徽章" || t == "徽章") {
        const std::string txt = node.prop_str("文字", "文本", "标签");
        const bool hi = parse_bool_zh(node.prop_raw("高亮"), t != "胶囊标签");
        alg_canvas_fill_round_rect(c, &r, r.h * 0.5f, hi ? pt.accent_soft : pt.pill_bg);
        alg_canvas_stroke_round_rect(c, &r, r.h * 0.5f, hi ? with_alpha(pt.accent, 0.40f) : pt.card_border, 1.0f);
        draw_text_px(c, owner, txt.c_str(), r, hi ? pt.accent : pt.text, 11.0f, 600, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
    } else if (t == "主操作按钮" || t == "E按钮" || t == "按钮") {
        const std::string label = node.prop_str("文字", "标题", "操作按钮");
        const std::string sub   = node.prop_str("副标题");
        const std::string eye   = node.prop_str("眉标");
        const bool primary = (t == "主操作按钮") || parse_bool_zh(node.prop_str("主色", "主要"), false);
        const float rad = std::clamp(parse_float_or(node.prop_str("圆角"), primary ? 18.0f : 14.0f), 8.0f, 26.0f);
        if (primary) {
            alg_canvas_fill_round_rect(c, &r, rad, pt.cta_bg);
            if (!sub.empty() || !eye.empty()) {
                if (!eye.empty()) {
                    draw_text_px(c, owner, eye.c_str(), {r.x + 16.0f, r.y + 8.0f, r.w - 32.0f, 13.0f},
                                 pt.cta_sub, 8.5f, 600, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
                }
                draw_text_px(c, owner, label.c_str(), {r.x + 16.0f, r.y + (eye.empty() ? 10.0f : 22.0f), r.w - 32.0f, 22.0f},
                             pt.cta_fg, 14.5f, 700, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
                if (!sub.empty()) {
                    draw_text_px(c, owner, sub.c_str(), {r.x + 16.0f, r.y + r.h - 21.0f, r.w - 32.0f, 15.0f},
                                 pt.cta_sub, 10.5f, 400, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
                }
            } else {
                draw_text_px(c, owner, label.c_str(), r, pt.cta_fg, 13.5f, 600, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
            }
        } else {
            alg_canvas_fill_round_rect(c, &r, rad, pt.pill_bg);
            alg_canvas_stroke_round_rect(c, &r, rad, pt.card_border, 1.0f);
            draw_text_px(c, owner, label.c_str(), r, pt.text, 13.0f, 600, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
        }
    } else if (t == "E输入框" || t == "输入框") {
        const std::string lbl = node.prop_str("标签");
        const std::string ph  = node.prop_str("占位提示", "占位", "请输入内容...");
        const std::string val = node.prop_str("内容", "值");
        float box_y = r.y;
        float box_h = r.h;
        if (!lbl.empty()) {
            draw_text_px(c, owner, lbl.c_str(), {r.x + 2.0f, r.y, r.w - 4.0f, 18.0f}, pt.text_sub, 11.5f, 600);
            box_y += 20.0f;
            box_h = std::max(34.0f, r.h - 20.0f);
        }
        const alg_rect box{r.x, box_y, r.w, box_h};
        alg_canvas_fill_round_rect(c, &box, 12.0f, pt.input_bg);
        alg_canvas_stroke_round_rect(c, &box, 12.0f, pt.card_border, 1.0f);
        draw_text_px(c, owner, val.empty() ? ph.c_str() : val.c_str(),
                     {box.x + 12.0f, box.y, std::max(10.0f, box.w - 24.0f), box.h},
                     val.empty() ? pt.text_sub : pt.text, 12.5f, 400);
    } else if (t == "E开关" || t == "开关") {
        const std::string title = node.prop_str("标签", "标题", "功能开关");
        const bool on = parse_bool_zh(node.prop_str("已开启", "值"), true);
        draw_text_px(c, owner, title.c_str(), {r.x + 2.0f, r.y, std::max(40.0f, r.w - 56.0f), r.h}, pt.text, 13.0f, 500);
        const alg_rect sw{r.x + r.w - 46.0f, r.y + (r.h - 26.0f) * 0.5f, 44.0f, 26.0f};
        alg_canvas_fill_round_rect(c, &sw, 13.0f, on ? pt.accent : pt.track_bg);
        const alg_rect knob{on ? (sw.x + sw.w - 23.0f) : (sw.x + 3.0f), sw.y + 3.0f, 20.0f, 20.0f};
        alg_canvas_fill_ellipse(c, &knob, {255, 255, 255, 255});
    } else if (t == "E滑块" || t == "滑块") {
        const std::string title = node.prop_str("标签", "标题", "滑动调节");
        const float min_v = parse_float_or(node.prop_str("最小值"), 0.0f);
        const float max_v = std::max(min_v + 1.0f, parse_float_or(node.prop_str("最大值"), 100.0f));
        const float val = std::clamp(parse_float_or(node.prop_str("当前值", "值"), 68.0f), min_v, max_v);
        const float ratio = (val - min_v) / (max_v - min_v);
        draw_text_px(c, owner, title.c_str(), {r.x + 2.0f, r.y, std::max(40.0f, r.w - 50.0f), 20.0f}, pt.text, 12.5f, 500);
        char pct_buf[16]{};
        std::snprintf(pct_buf, sizeof(pct_buf), "%.0f", val);
        draw_text_px(c, owner, pct_buf, {r.x + r.w - 46.0f, r.y, 44.0f, 20.0f}, pt.accent, 12.0f, 600, ALG_ALIGN_RIGHT);
        const alg_rect track{r.x + 4.0f, r.y + 31.0f, std::max(20.0f, r.w - 8.0f), 6.0f};
        alg_canvas_fill_round_rect(c, &track, 3.0f, pt.track_bg);
        const float fw = track.w * ratio;
        const alg_rect fill{track.x, track.y, std::max(6.0f, fw), track.h};
        alg_canvas_fill_round_rect(c, &fill, 3.0f, pt.accent);
        const alg_rect thumb{track.x + fw - 8.0f, track.y - 5.0f, 16.0f, 16.0f};
        alg_canvas_fill_ellipse(c, &thumb, {255, 255, 255, 255});
        alg_canvas_stroke_round_rect(c, &thumb, 8.0f, pt.accent, 2.0f);
    } else if (t == "临床三色条") {
        const std::string l_lbl = node.prop_str("左标签", "", "正常");
        const std::string m_lbl = node.prop_str("中标签", "", "轻度");
        const std::string r_lbl = node.prop_str("右标签", "", "严重");
        const float min_v = parse_float_or(node.prop_str("最小值"), 0.0f);
        const float max_v = std::max(min_v + 1.0f, parse_float_or(node.prop_str("最大值"), 50.0f));
        const float val = std::clamp(parse_float_or(node.prop_str("当前值"), 18.5f), min_v, max_v);
        const std::string title = node.prop_str("标签", "", node.ident.empty() ? "临床三色指标" : node.ident);
        draw_text_px(c, owner, title.c_str(), {r.x, r.y, r.w - 52.0f, 18.0f}, pt.text, 12.0f, 600);
        char vbuf[24]{};
        std::snprintf(vbuf, sizeof(vbuf), "%.1f", val);
        draw_text_px(c, owner, vbuf, {r.x + r.w - 52.0f, r.y, 52.0f, 18.0f}, pt.accent, 11.5f, 700, ALG_ALIGN_RIGHT);
        const float by = r.y + 23.0f;
        const float seg_w = (r.w - 6.0f) / 3.0f;
        const alg_rect s1{r.x, by, seg_w, 8.0f};
        const alg_rect s2{r.x + seg_w + 3.0f, by, seg_w, 8.0f};
        const alg_rect s3{r.x + (seg_w + 3.0f) * 2.0f, by, seg_w, 8.0f};
        alg_canvas_fill_round_rect(c, &s1, 4.0f, {32, 178, 132, 230});
        alg_canvas_fill_round_rect(c, &s2, 4.0f, {236, 172, 48, 230});
        alg_canvas_fill_round_rect(c, &s3, 4.0f, {226, 78, 86, 230});
        const float ratio = std::clamp((val - min_v) / (max_v - min_v), 0.04f, 0.96f);
        const float mx = r.x + ratio * r.w;
        const alg_rect dot{mx - 6.0f, by - 2.0f, 12.0f, 12.0f};
        alg_canvas_fill_ellipse(c, &dot, {255, 255, 255, 255});
        alg_canvas_stroke_round_rect(c, &dot, 6.0f, pt.text, 2.0f);
        draw_text_px(c, owner, l_lbl.c_str(), {s1.x, by + 11.0f, seg_w, 14.0f}, pt.text_sub, 9.5f, 500, ALG_ALIGN_LEFT);
        draw_text_px(c, owner, m_lbl.c_str(), {s2.x, by + 11.0f, seg_w, 14.0f}, pt.text_sub, 9.5f, 500, ALG_ALIGN_CENTER);
        draw_text_px(c, owner, r_lbl.c_str(), {s3.x, by + 11.0f, seg_w, 14.0f}, pt.text_sub, 9.5f, 500, ALG_ALIGN_RIGHT);
    } else if (t == "长按确认表盘") {
        const std::string lbl = node.prop_str("标签", "", "长按确认");
        const float side = std::min(r.w, r.h);
        const alg_rect dial{r.x + (r.w - side) * 0.5f, r.y + (r.h - side) * 0.5f, side, side};
        alg_canvas_fill_ellipse(c, &dial, pt.accent_soft);
        alg_canvas_stroke_round_rect(c, &dial, side * 0.5f, pt.accent, 2.0f);
        draw_text_px(c, owner, lbl.c_str(), dial, pt.accent, 10.5f, 700, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
    } else if (t == "评分环" || t == "E体态评分环" || t == "体态评分环") {
        const float score = std::clamp(parse_float_or(node.prop_str("分数", "值"), 88.0f), 0.0f, 100.0f);
        const std::string lbl = node.prop_str("标签", "标题", "评分");
        const float side = std::min(r.w, r.h);
        const alg_rect ring_r{r.x + (r.w - side) * 0.5f, r.y + (r.h - side) * 0.5f, side, side};
        const float r_in = side * 0.37f;
        alg_canvas_fill_ring_sector(c, &ring_r, r_in, -90.0f, 360.0f, pt.track_bg);
        alg_canvas_fill_ring_sector(c, &ring_r, r_in, -90.0f, 360.0f * (score / 100.0f), pt.accent);
        char sbuf[16]{};
        std::snprintf(sbuf, sizeof(sbuf), "%.0f", score);
        draw_text_px(c, owner, sbuf, {ring_r.x, ring_r.y + side * 0.22f, side, side * 0.34f}, pt.text, side * 0.26f, 700,
                     ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
        draw_text_px(c, owner, lbl.c_str(), {ring_r.x, ring_r.y + side * 0.56f, side, side * 0.22f}, pt.text_sub, 10.0f, 500,
                     ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
    } else if (is_dock_type(t)) {
        paint_dock_widget(c, owner, node, r, pt, idx == sel_idx, idx == hover_idx);
        return;
    } else if (t == "E分割线" || t == "分割线") {
        const alg_rect line{r.x, r.y + r.h * 0.5f, r.w, 1.0f};
        alg_canvas_fill_rect(c, &line, pt.card_border);
    } else if (t == "间距") {
        // 空白间距组件仅在选中或悬停时显示虚影线
    } else if (t == "E进度条" || t == "进度条") {
        float raw_v = parse_float_or(node.prop_str("进度", "值"), 0.72f);
        const float ratio = (raw_v <= 1.05f) ? std::clamp(raw_v, 0.0f, 1.0f) : std::clamp(raw_v / 100.0f, 0.0f, 1.0f);
        const std::string lbl = node.prop_str("标签", "标题");
        const std::string rt  = node.prop_str("右侧文字");
        float bar_y = r.y + 6.0f;
        if (!lbl.empty()) {
            draw_text_px(c, owner, lbl.c_str(), {r.x, r.y, r.w - 48.0f, 18.0f}, pt.text_sub, 11.5f, 500);
            if (!rt.empty()) {
                draw_text_px(c, owner, rt.c_str(), {r.x + r.w - 48.0f, r.y, 48.0f, 18.0f}, pt.accent, 11.5f, 600, ALG_ALIGN_RIGHT);
            }
            bar_y = r.y + 22.0f;
        }
        const alg_rect tr{r.x, bar_y, r.w, 7.0f};
        alg_canvas_fill_round_rect(c, &tr, 3.5f, pt.track_bg);
        const alg_rect fr{tr.x, tr.y, std::max(8.0f, tr.w * ratio), tr.h};
        alg_canvas_fill_round_rect(c, &fr, 3.5f, pt.accent);
    } else if (t == "E图片" || t == "图片") {
        alg_canvas_fill_round_rect(c, &r, 14.0f, pt.pill_bg);
        alg_canvas_stroke_round_rect(c, &r, 14.0f, pt.card_border, 1.0f);
        draw_text_px(c, owner, "图片占位", r, pt.text_sub, 12.0f, 500, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
    } else if (!node.is_container()) {
        alg_canvas_fill_round_rect(c, &r, 12.0f, pt.pill_bg);
        alg_canvas_stroke_round_rect(c, &r, 12.0f, pt.card_border, 1.0f);
        draw_text_px(c, owner, node.type.c_str(), r, pt.text_sub, 12.0f, 500, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
    }

    for (int32_t ch : node.children) {
        paint_mobile_node(c, owner, tree, ch, ox, oy, pt, sel_idx, hover_idx);
    }

    if (idx == sel_idx && idx > 0) {
        const alg_rect sr{r.x - 1.5f, r.y - 1.5f, r.w + 3.0f, r.h + 3.0f};
        alg_canvas_stroke_round_rect(c, &sr, 12.0f, {108, 92, 231, 255}, 2.0f);
        const std::string badge = node.ident.empty() ? node.type : (node.type + " · " + node.ident);
        const float bw = std::min(r.w + 24.0f, std::max(60.0f, static_cast<float>(badge.size()) * 4.4f + 18.0f));
        const alg_rect pill{sr.x, std::max(oy, sr.y - 18.0f), bw, 17.0f};
        alg_canvas_fill_round_rect(c, &pill, 4.0f, {108, 92, 231, 242});
        draw_text_px(c, owner, badge.c_str(), pill, {255, 255, 255, 255}, 10.0f, 600,
                     ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
    } else if (idx == hover_idx && idx > 0) {
        const alg_rect hr{r.x - 1.0f, r.y - 1.0f, r.w + 2.0f, r.h + 2.0f};
        alg_canvas_stroke_round_rect(c, &hr, 12.0f, {108, 92, 231, 130}, 1.25f);
    }
}

// ---- 每个移动原生设计器状态（绑定到当前活动的页面） ----------------------------

struct MobileStudioState {
    IdeApp*              app = nullptr;
    alg_widget           parent_canvas = 0; // 宿主 easycore.designer
    alg_widget           host_col = 0;      // 顶层列（顶部工具栏 + 主分栏）
    alg_widget           top_bar = 0;
    alg_widget           badge_lbl = 0;
    alg_widget           page_lbl = 0;
    alg_widget           btn_preview_theme = 0;
    alg_widget           btn_new_page = 0;
    alg_widget           btn_view_code = 0;
    alg_widget           btn_compile = 0;
    alg_widget           phone_canvas = 0;
    alg_widget           dsl_host = 0;
    alg_widget           dsl_title = 0;
    alg_widget           dsl_status = 0;
    alg_widget           dsl_apply = 0;
    alg_widget           dsl_toggle = 0;
    alg_widget           dsl_editor = 0;

    std::string          page_name = "主页面";
    int32_t              form_index = 0;
    std::string          ui_source;
    MobileUiTree         tree;
    std::vector<FneLiveUnit> live_units;
    int32_t              selected_node = 0;
    int32_t              hover_node = -1;
    bool                 phone_dark = false;
    bool                 dsl_collapsed = false;
    bool                 dsl_syncing = false;
    bool                 dsl_dirty = false;
    float                scroll_y = 0.0f;
    float                content_h = 0.0f;
    alg_rect             screen_rect{};
    alg_timer            debounce_timer = 0;

    // 最近点击记录（用于双击控件跳代码事件）
    int32_t              last_click_node = -1;
    double               last_click_ms = 0.0;
};

struct PhoneCanvasUserData {
    MobileStudioState* studio = nullptr;
};

std::unordered_map<IdeApp*, std::unique_ptr<MobileStudioState>> g_studios;

MobileStudioState* get_studio(IdeApp& app) {
    auto it = g_studios.find(&app);
    return it == g_studios.end() ? nullptr : it->second.get();
}

void cancel_debounce(MobileStudioState& st) {
    if (st.debounce_timer && st.app && st.app->engine) {
        alg_timer_cancel(st.app->engine, st.debounce_timer);
        st.debounce_timer = 0;
    }
}

void rebuild_live_units(MobileStudioState& st) {
    st.live_units.clear();
    for (size_t i = 0; i < st.tree.nodes.size(); ++i) {
        const auto& nd = st.tree.nodes[i];
        FneLiveUnit u{};
        u.id = 0x71000000u + static_cast<uint32_t>(i);
        u.parent_id = (nd.parent >= 0) ? (0x71000000u + static_cast<uint32_t>(nd.parent)) : 0u;
        u.type_name = nd.type;
        const std::string caption = nd.prop_str("标题", "文本");
        if (!nd.ident.empty()) {
            u.name = nd.ident;
        } else if (i == 0) {
            u.name = st.page_name;
        } else if (!caption.empty()) {
            u.name = nd.type + " \"" + (caption.size() > 18 ? caption.substr(0, 18) + "..." : caption) + "\"";
        } else {
            u.name = nd.type + "#" + std::to_string(i);
        }
        u.left = static_cast<int32_t>(std::lround(nd.layout_rect.x));
        u.top = static_cast<int32_t>(std::lround(nd.layout_rect.y));
        u.width = static_cast<int32_t>(std::lround(nd.layout_rect.w));
        u.height = static_cast<int32_t>(std::lround(nd.layout_rect.h));
        st.live_units.push_back(std::move(u));
    }
    if (st.live_units.empty()) {
        FneLiveUnit root{};
        root.id = 0x71000000u;
        root.name = st.page_name;
        root.type_name = "E页面";
        st.live_units.push_back(std::move(root));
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

void open_paired_code_tab(MobileStudioState& st, const std::string& focus_sub = {}) {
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

std::string build_widget_snippet(const std::string& type, int32_t indent_spaces, int32_t seq) {
    const std::string ind(static_cast<size_t>(std::max(0, indent_spaces)), ' ');
    const std::string ind2 = ind + "    ";
    const std::string suf = std::to_string(seq);
    if (type == "主操作按钮" || type == "E按钮") {
        return ind + "主操作按钮 主按钮" + suf + " {\n" +
               ind2 + "文字: \"立即操作\"\n" +
               ind2 + "副标题: \"原生组件响应\"\n" + ind + "}\n";
    }
    if (type == "文本" || type == "E标签") {
        return ind + "文本 文本" + suf + " {\n" +
               ind2 + "内容: \"新文本内容\"\n" +
               ind2 + "样式: \"正文\"\n" + ind + "}\n";
    }
    if (type == "胶囊标签" || type == "E状态胶囊") {
        return ind + "胶囊标签 胶囊" + suf + " {\n" +
               ind2 + "文字: \"状态就绪\"\n" +
               ind2 + "高亮: 真\n" + ind + "}\n";
    }
    if (type == "输入框" || type == "E输入框") {
        return ind + "输入框 输入框" + suf + " {\n" +
               ind2 + "标签: \"输入项\"\n" +
               ind2 + "占位提示: \"请输入内容...\"\n" +
               ind2 + "内容: \"\"\n" + ind + "}\n";
    }
    if (type == "开关" || type == "E开关") {
        return ind + "开关 开关" + suf + " {\n" +
               ind2 + "标签: \"启用原生动效\"\n" +
               ind2 + "已开启: 真\n" + ind + "}\n";
    }
    if (type == "滑块" || type == "E滑块") {
        return ind + "滑块 滑块" + suf + " {\n" +
               ind2 + "标签: \"参数调节\"\n" +
               ind2 + "当前值: 65\n" +
               ind2 + "最小值: 0\n" +
               ind2 + "最大值: 100\n" + ind + "}\n";
    }
    if (type == "进度条" || type == "E进度条") {
        return ind + "进度条 进度条" + suf + " {\n" +
               ind2 + "标签: \"任务进度\"\n" +
               ind2 + "进度: 0.72\n" +
               ind2 + "右侧文字: \"72%\"\n" + ind + "}\n";
    }
    if (type == "液态玻璃卡片" || type == "E卡片") {
        return ind + "液态玻璃卡片 玻璃卡" + suf + " {\n" +
               ind2 + "圆角: 22\n" +
               ind2 + "内边距: 16\n" +
               ind2 + "间距: 8\n" +
               ind2 + "文本 卡标题" + suf + " {\n" +
               ind2 + "    内容: \"新液态玻璃卡片\"\n" +
               ind2 + "    样式: \"副标题\"\n" +
               ind2 + "}\n" + ind + "}\n";
    }
    if (type == "纵向布局" || type == "E纵列") {
        return ind + "纵向布局 纵列" + suf + " {\n" +
               ind2 + "间距: 8\n" +
               ind2 + "文本 项" + suf + " {\n" +
               ind2 + "    内容: \"纵向布局内容\"\n" +
               ind2 + "    样式: \"正文\"\n" +
               ind2 + "}\n" + ind + "}\n";
    }
    if (type == "横向布局" || type == "E横行") {
        return ind + "横向布局 横行" + suf + " {\n" +
               ind2 + "间距: 8\n" +
               ind2 + "胶囊标签 左标签" + suf + " {\n" +
               ind2 + "    文字: \"选项一\"\n" +
               ind2 + "    高亮: 真\n" +
               ind2 + "}\n" +
               ind2 + "胶囊标签 右标签" + suf + " {\n" +
               ind2 + "    文字: \"选项二\"\n" +
               ind2 + "    高亮: 假\n" +
               ind2 + "}\n" + ind + "}\n";
    }
    if (type == "呼吸光晕评分") {
        return ind + "呼吸光晕评分 评分卡" + suf + " {\n" +
               ind2 + "总分: 90\n" +
               ind2 + "标签: \"HEALTH INDEX\"\n" +
               ind2 + "等级: \"优秀\"\n" +
               ind2 + "左指标名: \"指标一\"\n" +
               ind2 + "左指标值: 92\n" +
               ind2 + "右指标名: \"指标二\"\n" +
               ind2 + "右指标值: 88\n" +
               ind2 + "单位: \"分\"\n" + ind + "}\n";
    }
    if (type == "评分环" || type == "E体态评分环") {
        return ind + "评分环 评分环" + suf + " {\n" +
               ind2 + "分数: 88\n" +
               ind2 + "标签: \"综合评分\"\n" + ind + "}\n";
    }
    if (type == "香槟洞察卡") {
        return ind + "香槟洞察卡 洞察卡" + suf + " {\n" +
               ind2 + "标题: \"智能洞察建议\"\n" +
               ind2 + "正文: \"点击右侧操作按钮立即执行对应业务逻辑。\"\n" +
               ind2 + "操作文字: \"立即查看\"\n" + ind + "}\n";
    }
    if (type == "临床三色条") {
        return ind + "临床三色条 指标条" + suf + " {\n" +
               ind2 + "当前值: 18.5\n" +
               ind2 + "最小值: 0\n" +
               ind2 + "最大值: 50\n" +
               ind2 + "正常阈值: 15\n" +
               ind2 + "严重阈值: 30\n" +
               ind2 + "左标签: \"正常\"\n" +
               ind2 + "中标签: \"轻度\"\n" +
               ind2 + "右标签: \"严重\"\n" + ind + "}\n";
    }
    if (type == "长按确认表盘") {
        return ind + "长按确认表盘 表盘" + suf + " {\n" +
               ind2 + "标签: \"长按打卡\"\n" +
               ind2 + "已确认标签: \"已打卡\"\n" + ind + "}\n";
    }
    if (type == "底部悬浮玻璃导航栏" || type == "E底部导航栏") {
        return ind + "底部悬浮玻璃导航栏 底部导航" + suf + " {\n" +
               ind2 + "当前索引: 0\n" +
               ind2 + "项目: \"总览|探索|我的\"\n" + ind + "}\n";
    }
    if (type == "间距") {
        return ind + "间距 留白" + suf + " {\n" +
               ind2 + "高度: 12\n" + ind + "}\n";
    }
    return ind + type + " 组件" + suf + " {\n" + ind2 + "内容: \"" + type + "\"\n" + ind + "}\n";
}

bool insert_widget_into_studio(MobileStudioState& st, const std::string& type, int32_t target_node) {
    if (type.empty() || type == "指针") return false;
    if (st.app && (st.app->debug_readonly || st.app->safe_view_only)) return false;
    // 插入前先合并右侧 .ui.ez 尚未落盘的防抖编辑
    if (st.dsl_dirty && st.dsl_editor) {
        cancel_debounce(st);
        const char* txt = alg_widget_get_text(st.dsl_editor);
        if (txt) st.ui_source = txt;
        st.dsl_dirty = false;
        reparse_and_refresh(st, false, false);
    }
    if (st.tree.nodes.empty() || !st.tree.parse_error.empty()) {
        if (st.app) sync_status_and_title(*st.app, "当前 .ui.ez 存在未闭合括号，请先修复后再插入组件");
        return false;
    }
    int32_t container_idx = target_node;
    if (is_dock_type(type)) {
        // 底部悬浮玻璃导航栏固定挂在 页面 根容器下
        container_idx = st.tree.root_index;
    } else {
        if (container_idx < 0 || static_cast<size_t>(container_idx) >= st.tree.nodes.size()) {
            container_idx = st.tree.root_index;
        }
        while (container_idx >= 0 && !st.tree.nodes[static_cast<size_t>(container_idx)].is_container()) {
            container_idx = st.tree.nodes[static_cast<size_t>(container_idx)].parent;
        }
        // 若落在根 `页面` 上，优先落入内部的 `滚动区域` 容器，保证生成可编译的页面结构
        if (container_idx == st.tree.root_index && container_idx >= 0 &&
            st.tree.nodes[static_cast<size_t>(container_idx)].type == "页面") {
            for (size_t i = 0; i < st.tree.nodes.size(); ++i) {
                if (st.tree.nodes[i].type == "滚动区域") {
                    container_idx = static_cast<int32_t>(i);
                    break;
                }
            }
        }
    }
    if (container_idx < 0) container_idx = st.tree.root_index;
    if (container_idx < 0) return false;

    const auto& container = st.tree.nodes[static_cast<size_t>(container_idx)];
    const size_t insert_pos = std::min(container.close_brace_pos, st.ui_source.size());
    size_t line_head = st.ui_source.rfind('\n', insert_pos > 0 ? insert_pos - 1 : 0);
    line_head = (line_head == std::string::npos) ? insert_pos : (line_head + 1);

    const int32_t seq = static_cast<int32_t>(st.tree.nodes.size()) + 1;
    const std::string snippet = build_widget_snippet(type, container.indent_spaces + 4, seq);
    st.ui_source.insert(line_head, snippet);
    if (st.app) {
        st.app->project_doc.dirty = true;
        mark_active_form_tab_unsaved(*st.app);
    }
    const size_t prev_count = st.tree.nodes.size();
    reparse_and_refresh(st, true, false);
    if (st.tree.nodes.size() > prev_count) {
        for (size_t i = 0; i < st.tree.nodes.size(); ++i) {
            if (st.tree.nodes[i].byte_start >= line_head && st.tree.nodes[i].type == type) {
                st.selected_node = static_cast<int32_t>(i);
                break;
            }
        }
    }
    reparse_and_refresh(st, false, true);
    if (st.app) {
        sync_status_and_title(*st.app, ("已向页面插入移动组件：" + type).c_str());
    }
    return true;
}

alg_rect pinned_dock_rect(const MobileStudioState& st) noexcept {
    return {
        st.screen_rect.x + 12.0f,
        st.screen_rect.y + st.screen_rect.h - 56.0f,
        std::max(120.0f, st.screen_rect.w - 24.0f),
        50.0f,
    };
}

int32_t hit_test_phone_node(const MobileStudioState& st, float wx, float wy) {
    const alg_rect scr = st.screen_rect;
    if (wx < scr.x || wx > scr.x + scr.w || wy < scr.y || wy > scr.y + scr.h) return -1;
    // 优先命中固定悬浮于底部的玻璃导航栏
    if (st.tree.dock_index >= 0 && static_cast<size_t>(st.tree.dock_index) < st.tree.nodes.size() &&
        st.tree.nodes[static_cast<size_t>(st.tree.dock_index)].parent == st.tree.root_index) {
        const alg_rect dr = pinned_dock_rect(st);
        if (wx >= dr.x && wx <= dr.x + dr.w && wy >= dr.y && wy <= dr.y + dr.h) {
            return st.tree.dock_index;
        }
    }
    const float sx = wx - scr.x;
    const float sy = wy - scr.y + st.scroll_y;
    int32_t best = -1;
    int32_t best_depth = -1;
    for (size_t i = 0; i < st.tree.nodes.size(); ++i) {
        const auto& nd = st.tree.nodes[i];
        if (nd.preview_hidden || is_overlay_type(nd.type)) continue;
        if (static_cast<int32_t>(i) == st.tree.dock_index && nd.parent == st.tree.root_index) continue;
        const auto& r = nd.layout_rect;
        if (r.w <= 0.5f || r.h <= 0.5f) continue;
        if (sx >= r.x && sx <= r.x + r.w && sy >= r.y && sy <= r.y + r.h) {
            int32_t d = 0;
            for (int32_t p = nd.parent; p >= 0 && d < 32; p = st.tree.nodes[static_cast<size_t>(p)].parent) ++d;
            if (d >= best_depth) {
                best_depth = d;
                best = static_cast<int32_t>(i);
            }
        }
    }
    return best;
}

// ---- 手机画布自定义控件过程 ---------------------------------------------------

int32_t ALG_CALL mobile_phone_canvas_proc(alg_widget self, int32_t event,
                                          const alg_widget_event_info* info, void*) {
    auto* ud = static_cast<PhoneCanvasUserData*>(alg_widget_user_data(self));
    if (!ud || !ud->studio || !ud->studio->app) return 0;
    MobileStudioState& st = *ud->studio;
    IdeApp& app = *st.app;

    switch (event) {
        case ALG_WE_WHEEL: {
            if (!info) return 0;
            const float max_scroll = std::max(0.0f, st.content_h - st.screen_rect.h + 24.0f);
            if (max_scroll <= 0.0f) return 0;
            st.scroll_y = std::clamp(st.scroll_y - info->delta * 42.0f, 0.0f, max_scroll);
            alg_widget_invalidate(self);
            return 1;
        }
        case ALG_WE_POINTER_MOVE: {
            if (!info) return 0;
            const alg_rect b = alg_widget_get_bounds(self);
            const int32_t hit = hit_test_phone_node(st, b.x + info->x, b.y + info->y);
            if (hit != st.hover_node) {
                st.hover_node = hit;
                alg_widget_invalidate(self);
            }
            return 1;
        }
        case ALG_WE_POINTER_LEAVE:
            if (st.hover_node != -1) {
                st.hover_node = -1;
                alg_widget_invalidate(self);
            }
            return 1;
        case ALG_WE_POINTER_DOWN: {
            if (!info) return 0;
            alg_widget_set_focus(self);
            const alg_rect b = alg_widget_get_bounds(self);
            const int32_t hit = hit_test_phone_node(st, b.x + info->x, b.y + info->y);

            // 若工具箱已处于放置模式，单击手机画布直接插入控件
            if (!app.armed_tool_name.empty() && app.armed_tool_name != "指针") {
                if (!app.debug_readonly && !app.safe_view_only) {
                    const std::string tool = app.armed_tool_name;
                    (void)insert_widget_into_studio(st, tool, hit >= 0 ? hit : st.selected_node);
                }
                disarm_toolbox_tool(app, true);
                return 1;
            }

            if (hit >= 0) {
                const double now_ms = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now().time_since_epoch()).count();
                const bool is_dbl = (hit == st.last_click_node && (now_ms - st.last_click_ms) < 420.0);
                st.last_click_node = hit;
                st.last_click_ms = now_ms;

                st.selected_node = hit;
                app.selected_live_unit = static_cast<size_t>(hit);
                refresh_prop_target_combo(app, static_cast<size_t>(hit));
                alg_widget_invalidate(self);

                if (is_dbl && static_cast<size_t>(hit) < st.tree.nodes.size()) {
                    const std::string ev = st.tree.nodes[static_cast<size_t>(hit)].event_handler();
                    open_paired_code_tab(st, ev);
                }
            }
            return 1;
        }
        case ALG_WE_KEY_DOWN: {
            if (!info) return 0;
            if (info->key == ALG_KEY_ESCAPE && !app.armed_tool_name.empty()) {
                disarm_toolbox_tool(app, true);
                return 1;
            }
            if (info->key == ALG_KEY_DELETE || info->key == ALG_KEY_BACKSPACE) {
                (void)erase_selected(app);
                return 1;
            }
            return 0;
        }
        case ALG_WE_PAINT: {
            if (!info || !info->canvas) return 0;
            alg_canvas* c = info->canvas;
            const alg_rect b = alg_widget_get_bounds(self);
            const bool lt = app.light_theme;

            // 1) 设计工作室底板 + 细微点阵网格
            const alg_color studio_bg = lt ? alg_color{236, 238, 244, 255} : alg_color{26, 27, 32, 255};
            alg_canvas_fill_rect(c, &b, studio_bg);
            const alg_color dot_c = lt ? alg_color{204, 208, 218, 170} : alg_color{54, 56, 68, 160};
            for (float gx = b.x + 18.0f; gx < b.x + b.w - 8.0f; gx += 22.0f) {
                for (float gy = b.y + 18.0f; gy < b.y + b.h - 8.0f; gy += 22.0f) {
                    const alg_rect dot{gx, gy, 1.5f, 1.5f};
                    alg_canvas_fill_rect(c, &dot, dot_c);
                }
            }

            // 2) 居中自适应钛金属手机边框（兼顾标准窗宽度可读性与全屏旗舰比例）
            const float avail_h = std::max(360.0f, b.h - 24.0f);
            const float avail_w = std::max(280.0f, b.w - 28.0f);
            const float bezel_h = std::min(744.0f, avail_h);
            const float bezel_w = std::min(372.0f, std::min(avail_w, bezel_h * 0.56f));
            const alg_rect bezel{
                std::floor(b.x + (b.w - bezel_w) * 0.5f),
                std::floor(b.y + (b.h - bezel_h) * 0.5f - 4.0f),
                std::floor(bezel_w),
                std::floor(bezel_h),
            };

            // 外投影 + 金属机身边框
            alg_canvas_draw_round_rect_shadow(c, &bezel, 36.0f, 0.0f, 10.0f, 22.0f, 2.0f, {0, 0, 0, lt ? uint8_t{42} : uint8_t{110}});
            alg_canvas_fill_round_rect(c, &bezel, 36.0f, {24, 25, 30, 255});
            const alg_rect outer_stroke{bezel.x + 0.5f, bezel.y + 0.5f, bezel.w - 1.0f, bezel.h - 1.0f};
            alg_canvas_stroke_round_rect(c, &outer_stroke, 36.0f, {92, 96, 110, 220}, 1.5f);

            // 内部屏幕区域
            const float pad = 9.0f;
            const alg_rect full_screen{bezel.x + pad, bezel.y + pad, bezel.w - pad * 2.0f, bezel.h - pad * 2.0f};
            const bool is_harmony = (app.project_doc.raw.systemInfo.target == eobjparse::sections::CompileTarget::HarmonyNativeApp);
            const PhoneTheme pt = make_phone_theme(st.phone_dark, is_harmony);

            alg_canvas_push_clip_round_rect(c, &full_screen, 27.0f);
            alg_canvas_fill_rect(c, &full_screen, pt.bg);

            // 状态栏（9:41 + 自适应灵动胶囊 + 电池，窄屏绝不重叠）
            const float status_h = 32.0f;
            const float pill_w = std::clamp(full_screen.w * 0.27f, 52.0f, 82.0f);
            const float side_w = std::max(44.0f, (full_screen.w - pill_w) * 0.5f - 14.0f);
            const alg_rect time_r{full_screen.x + 14.0f, full_screen.y + 6.0f, side_w, 20.0f};
            draw_text_px(c, self, "9:41", time_r, pt.text, 11.0f, 700, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
            const alg_rect pill{full_screen.x + (full_screen.w - pill_w) * 0.5f, full_screen.y + 8.0f, pill_w, 18.0f};
            alg_canvas_fill_round_rect(c, &pill, 9.0f, {14, 15, 18, 255});
            const alg_rect sig_r{full_screen.x + full_screen.w - side_w - 14.0f, full_screen.y + 6.0f, side_w, 20.0f};
            draw_text_px(c, self, "5G 100%", sig_r, pt.text, 10.0f, 600, ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE);

            // 可滚动内容视口
            const float home_h = 18.0f;
            st.screen_rect = {full_screen.x, full_screen.y + status_h, full_screen.w,
                              std::max(100.0f, full_screen.h - status_h - home_h)};

            if (st.tree.root_index >= 0) {
                st.content_h = measure_and_layout_node(st.tree, st.tree.root_index, 0.0f, 0.0f, st.screen_rect.w);
                const bool has_pinned_dock = (st.tree.dock_index >= 0 &&
                                              static_cast<size_t>(st.tree.dock_index) < st.tree.nodes.size() &&
                                              st.tree.nodes[static_cast<size_t>(st.tree.dock_index)].parent == st.tree.root_index);
                const float bottom_pad = has_pinned_dock ? 72.0f : 24.0f;
                const float max_scroll = std::max(0.0f, st.content_h - st.screen_rect.h + bottom_pad);
                st.scroll_y = std::clamp(st.scroll_y, 0.0f, max_scroll);

                alg_canvas_push_clip_rect(c, &st.screen_rect);
                paint_mobile_node(c, self, st.tree, st.tree.root_index,
                                  st.screen_rect.x, st.screen_rect.y - st.scroll_y,
                                  pt, st.selected_node, st.hover_node);
                // 空白页面（仅含 页面 / 滚动区域 壳容器、无业务控件）时展示柔和的空画布设计引导
                bool has_content_widgets = false;
                for (const auto& nd : st.tree.nodes) {
                    if (nd.type != "页面" && nd.type != "滚动区域" && nd.type != "弹性下拉刷新") {
                        has_content_widgets = true;
                        break;
                    }
                }
                if (!has_content_widgets) {
                    const float dw = std::max(140.0f, st.screen_rect.w - 36.0f);
                    const float dh = 148.0f;
                    const alg_rect drop_r{
                        st.screen_rect.x + (st.screen_rect.w - dw) * 0.5f,
                        st.screen_rect.y + std::max(28.0f, (st.screen_rect.h - dh) * 0.42f),
                        dw, dh};
                    alg_canvas_fill_round_rect(c, &drop_r, 18.0f, with_alpha(pt.card, 0.72f));
                    alg_canvas_stroke_round_rect(c, &drop_r, 18.0f, with_alpha(pt.accent, 0.42f), 1.25f);
                    const alg_rect badge_r{drop_r.x + (drop_r.w - 116.0f) * 0.5f, drop_r.y + 24.0f, 116.0f, 24.0f};
                    alg_canvas_fill_round_rect(c, &badge_r, 12.0f, pt.accent_soft);
                    const std::string badge_txt = "空白页面 · " + st.page_name;
                    draw_text_px(c, self, badge_txt.c_str(), badge_r, pt.accent, 11.0f, 600,
                                 ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
                    draw_text_px(c, self, "双击右侧组件箱添加组件",
                                 {drop_r.x + 12.0f, drop_r.y + 62.0f, drop_r.w - 24.0f, 22.0f},
                                 pt.text, 12.5f, 600, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
                    draw_text_px(c, self, "或点选组件后单击此处放置",
                                 {drop_r.x + 12.0f, drop_r.y + 88.0f, drop_r.w - 24.0f, 20.0f},
                                 pt.text_sub, 11.0f, 400, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
                    draw_text_px(c, self, "也可在右侧 .ui.ez 中直接编排",
                                 {drop_r.x + 12.0f, drop_r.y + 110.0f, drop_r.w - 24.0f, 18.0f},
                                 with_alpha(pt.text_sub, 0.85f), 10.5f, 400, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
                }
                if (has_pinned_dock) {
                    // 底部柔性遮罩衬底，防止滚动卡片从悬浮导航栏下方突兀透出
                    const alg_rect dr = pinned_dock_rect(st);
                    const alg_rect scrim{st.screen_rect.x, dr.y - 8.0f, st.screen_rect.w,
                                         st.screen_rect.y + st.screen_rect.h - (dr.y - 8.0f)};
                    alg_canvas_fill_rect(c, &scrim, with_alpha(pt.bg, 0.92f));
                    paint_dock_widget(c, self, st.tree.nodes[static_cast<size_t>(st.tree.dock_index)],
                                      dr, pt, st.selected_node == st.tree.dock_index,
                                      st.hover_node == st.tree.dock_index);
                }
                alg_canvas_pop_clip(c);
            } else {
                draw_text_px(c, self, "暂无界面元素，请从右侧组件箱添加或在 .ui.ez 中编辑",
                             st.screen_rect, pt.text_sub, 12.5f, 500, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
            }

            // 底部 Home 指示条
            const alg_rect home_bar{full_screen.x + (full_screen.w - 112.0f) * 0.5f,
                                    full_screen.y + full_screen.h - 10.0f, 112.0f, 4.0f};
            alg_canvas_fill_round_rect(c, &home_bar, 2.0f, with_alpha(pt.text, 0.28f));
            alg_canvas_pop_clip(c);

            // 底部画布提示文字
            const alg_rect tip_r{b.x, bezel.y + bezel.h + 4.0f, b.w, 16.0f};
            if (tip_r.y + tip_r.h <= b.y + b.h + 2.0f) {
                draw_text_px(c, self,
                             "单击选中改属性 · 双击跳逻辑事件 · 右侧组件箱双击插入 · Delete 删除 · 滚轮滚动预览",
                             tip_r, lt ? alg_color{102, 108, 124, 220} : alg_color{148, 152, 168, 220},
                             11.0f, 400, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
            }
            return 1;
        }
        default:
            return 0;
    }
}

void ensure_mobile_canvas_registered(alg_engine engine) {
    if (!engine) return;
    alg_widget_class cls{};
    cls.struct_size = sizeof(cls);
    cls.class_name_utf8 = kPhoneCanvasClass;
    cls.user_data_size = static_cast<uint32_t>(sizeof(PhoneCanvasUserData));
    cls.flags = ALG_WCF_INTERACTIVE | ALG_WCF_FOCUSABLE;
    cls.cursor = ALG_CURSOR_ARROW;
    cls.proc = &mobile_phone_canvas_proc;
    (void)alg_widget_class_register(engine, &cls);
}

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

    // 切换页面前先落存上一页已编辑源码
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

// ============================================================================
//  公开接口
// ============================================================================

void mount(IdeApp& app, int32_t tab_index) {
    if (!using_mobile_native(app)) return;
    auto& slot = g_studios[&app];
    if (!slot) {
        slot = std::make_unique<MobileStudioState>();
        slot->app = &app;
    }
    // 同步主设计页标签标题（例如 `主页面:设计`）
    if (app.doc_tabs && !app.doc_list.empty() && !app.project_doc.raw.resource.forms.empty()) {
        const auto& f0 = app.project_doc.raw.resource.forms.front();
        const std::string title = (f0.name.empty() ? std::string("主页面") : f0.name) + ":设计";
        algui_tab_set_page_title(app.doc_tabs, 0, title.c_str());
        app.doc_list[0].title = title;
        app.doc_list[0].form_index = 0;
        app.doc_list[0].form_id = f0.id ? f0.id : 0x52010001u;
        set_form0_tab_visible(app, true);
    }
    load_page_for_tab(*slot, tab_index);
}

void activate(IdeApp& app, int32_t tab_index) {
    mount(app, tab_index);
}

void sync(IdeApp& app) {
    auto* st = get_studio(app);
    if (!st || !using_mobile_native(app)) return;
    if (st->host_col) {
        algui_layout_apply(st->host_col);
        alg_widget_invalidate(st->host_col);
    }
}

void reset(IdeApp& app) {
    auto it = g_studios.find(&app);
    if (it == g_studios.end()) return;
    if (it->second) {
        cancel_debounce(*it->second);
        if (it->second->host_col) {
            alg_widget_destroy(it->second->host_col);
            it->second->host_col = 0;
        }
    }
    g_studios.erase(it);
}

void refresh_theme(IdeApp& app) {
    if (auto* st = get_studio(app)) {
        apply_studio_theme(*st);
    }
}

bool insert_widget(IdeApp& app, const char* widget_type_utf8) {
    if (!widget_type_utf8 || !*widget_type_utf8 || !using_mobile_native(app)) return false;
    auto* st = get_studio(app);
    if (!st) {
        mount(app, 0);
        st = get_studio(app);
    }
    if (!st) return false;
    return insert_widget_into_studio(*st, widget_type_utf8, st->selected_node);
}

const std::vector<FneLiveUnit>& live_units(const IdeApp& app) {
    static const std::vector<FneLiveUnit> kEmpty;
    auto it = g_studios.find(const_cast<IdeApp*>(&app));
    if (it == g_studios.end() || !it->second) return kEmpty;
    return it->second->live_units;
}

bool read_selected_properties(IdeApp& app, std::vector<FnePropertyItem>& out) {
    out.clear();
    auto* st = get_studio(app);
    if (!st || st->tree.nodes.empty()) return false;
    const size_t idx = (app.selected_live_unit < st->tree.nodes.size())
                           ? app.selected_live_unit
                           : (st->selected_node >= 0 && static_cast<size_t>(st->selected_node) < st->tree.nodes.size()
                                  ? static_cast<size_t>(st->selected_node)
                                  : 0u);
    if (st->selected_node != static_cast<int32_t>(idx)) {
        st->selected_node = static_cast<int32_t>(idx);
        if (st->phone_canvas) alg_widget_invalidate(st->phone_canvas);
    }
    const auto& nd = st->tree.nodes[idx];

    auto add = [&](int32_t pidx, const char* name, const std::string& val,
                   edk::abi::PropertyKind kind = edk::abi::PropertyKind::Text,
                   const char* remark = "", bool ro = false) {
        FnePropertyItem it{};
        it.index = pidx;
        it.name = name;
        it.description = remark;
        it.kind = kind;
        it.value_utf8 = val;
        it.is_readonly = ro;
        out.push_back(std::move(it));
    };

    add(-100, "组件类型", nd.type, edk::abi::PropertyKind::Text, "当前选中的移动原生组件类型（只读）", true);
    int32_t p_i = 0;
    for (const auto& p : nd.props) {
        add(p_i++, p.key.c_str(), unquote_value(p.raw_value),
            p.is_event ? edk::abi::PropertyKind::Text : edk::abi::PropertyKind::Text,
            p.is_event ? "事件绑定的逻辑子程序名（位于配对 .win.ez）" : "修改后实时写回 .ui.ez 并刷新手机预览");
    }
    // 为常见属性补齐便捷可写槽位
    auto ensure_slot = [&](const char* key, const char* remark) {
        if (!nd.has_prop(key)) add(p_i++, key, "", edk::abi::PropertyKind::Text, remark);
    };
    if (nd.type == "主操作按钮" || nd.type == "E按钮") {
        ensure_slot("文字", "主操作按钮标题");
        ensure_slot("副标题", "按钮下方辅助说明文字");
        ensure_slot("眉标", "顶部小型英文或标签眉标");
        ensure_slot("点击", "点击时触发的子程序名（位于 .win.ez）");
    } else if (nd.type == "文本" || nd.type == "E标签") {
        ensure_slot("内容", "文本显示内容（支持文本或状态表达式）");
        ensure_slot("样式", "标题 / 副标题 / 正文 / 说明 / 强调");
    } else if (nd.type == "胶囊标签" || nd.type == "E状态胶囊") {
        ensure_slot("文字", "胶囊标签文字");
        ensure_slot("高亮", "真 / 假（或状态变量名）");
        ensure_slot("点击", "点击回调子程序名");
    } else if (nd.type == "液态玻璃卡片" || nd.type == "滚动区域" || nd.type == "纵向布局" || nd.type == "横向布局" ||
               nd.type == "E卡片" || nd.type == "E纵列" || nd.type == "E横行") {
        ensure_slot("间距", "子组件之间的像素间距");
        ensure_slot("内边距", "容器内部四周留白");
        if (nd.type == "液态玻璃卡片" || nd.type == "E卡片") ensure_slot("圆角", "卡片圆角半径（建议 18..26）");
        if (nd.type == "横向布局") ensure_slot("两端对齐", "真 / 假");
    } else if (nd.type == "输入框" || nd.type == "E输入框") {
        ensure_slot("标签", "输入框顶部标题");
        ensure_slot("占位提示", "未输入时的提示文字");
        ensure_slot("内容", "绑定状态或初始文本");
    } else if (nd.type == "开关" || nd.type == "E开关") {
        ensure_slot("标签", "左侧说明标题");
        ensure_slot("已开启", "真 / 假");
    } else if (nd.type == "滑块" || nd.type == "E滑块") {
        ensure_slot("标签", "左侧说明标题");
        ensure_slot("当前值", "当前数值");
        ensure_slot("最小值", "最小值（默认 0）");
        ensure_slot("最大值", "最大值（默认 100）");
    } else if (nd.type == "呼吸光晕评分") {
        ensure_slot("总分", "0..100 综合评分数值");
        ensure_slot("标签", "顶部眉标文字");
        ensure_slot("等级", "评级文案（如 极佳 / 良好）");
    } else if (nd.type == "香槟洞察卡") {
        ensure_slot("标题", "洞察卡片标题");
        ensure_slot("正文", "洞察说明文案");
        ensure_slot("操作文字", "右侧操作按钮文字");
        ensure_slot("点击", "点击回调子程序名");
    } else if (nd.type == "底部悬浮玻璃导航栏" || nd.type == "E底部导航栏") {
        ensure_slot("项目", "以竖线分隔的页签名称（如 总览|探索|我的）");
        ensure_slot("当前索引", "当前选中页签序号（从 0 开始）");
        ensure_slot("切换回调", "切换页签时触发的子程序名");
    } else if (nd.type == "评分环" || nd.type == "E体态评分环") {
        ensure_slot("分数", "0..100 评分数值");
        ensure_slot("标签", "环中心副标题");
    }
    return true;
}

bool apply_selected_property(IdeApp& app, int32_t prop_index, const std::string& new_value_utf8) {
    if (app.debug_readonly || app.safe_view_only) return false;
    auto* st = get_studio(app);
    if (!st || prop_index < 0) return false;
    if (st->dsl_dirty && st->dsl_editor) {
        cancel_debounce(*st);
        const char* txt = alg_widget_get_text(st->dsl_editor);
        if (txt) st->ui_source = txt;
        st->dsl_dirty = false;
        reparse_and_refresh(*st, false, false);
    }
    if (st->tree.nodes.empty() || !st->tree.parse_error.empty()) return false;
    if (st->selected_node < 0 || static_cast<size_t>(st->selected_node) >= st->tree.nodes.size()) return false;
    const auto& nd = st->tree.nodes[static_cast<size_t>(st->selected_node)];

    // 定位对应属性名（既有属性或补齐槽位）
    std::vector<FnePropertyItem> props;
    if (!read_selected_properties(app, props)) return false;
    std::string key;
    for (const auto& item : props) {
        if (item.index == prop_index) { key = item.name; break; }
    }
    if (key.empty() || key == "组件类型") return false;

    std::string prev_raw;
    for (const auto& pe : nd.props) {
        if (pe.key == key) { prev_raw = trim_copy(pe.raw_value); break; }
    }
    const bool prev_unquoted_expr = !prev_raw.empty() && prev_raw.front() != '"' &&
                                    prev_raw.rfind("\xE2\x80\x9C", 0) != 0;

    auto format_val = [&](const std::string& k, const std::string& v) -> std::string {
        std::string single_line;
        single_line.reserve(v.size());
        for (char ch : v) {
            if (ch == '\r') continue;
            if (ch == '\n') { single_line += "\\n"; continue; }
            single_line.push_back(ch);
        }
        const std::string t = trim_copy(single_line);
        if (t == "真" || t == "假" || (!k.empty() && k[0] == '@') ||
            k == "点击" || k == "切换回调" || k == "变更回调" || k == "确认回调" || k == "刷新回调") {
            return t;
        }
        // 严格数字校验（拒绝 "-" / "." / "1.2.3"）
        if (!t.empty()) {
            char* end = nullptr;
            (void)std::strtod(t.c_str(), &end);
            if (end && *end == '\0' && (std::isdigit(static_cast<unsigned char>(t.front())) ||
                                        (t.front() == '-' && t.size() > 1 && std::isdigit(static_cast<unsigned char>(t[1]))))) {
                return t;
            }
        }
        // 若用户输入含引号的复合表达式（如 `"MiniERT：" + 内核版本`），保留原样
        if (t.find('"') != std::string::npos || t.find("\xE2\x80\x9C") != std::string::npos) return t;
        // 若原属性本就是无引号的状态标识符绑定且新值也是单标识符（无空格），保持绑定不被强制套引号
        if (prev_unquoted_expr && !t.empty() && t.find(' ') == std::string::npos &&
            t.find('\t') == std::string::npos && t.find(':') == std::string::npos) {
            return t;
        }
        return "\"" + t + "\"";
    };

    const std::string formatted = format_val(key, new_value_utf8);

    // 情况 1：更新已有属性行
    for (const auto& pe : nd.props) {
        if (pe.key == key && pe.line_end <= st->ui_source.size()) {
            const std::string ind(static_cast<size_t>(nd.indent_spaces + 4), ' ');
            const std::string repl = ind + key + ": " + formatted;
            st->ui_source.replace(pe.line_start, pe.line_end - pe.line_start, repl);
            app.project_doc.dirty = true;
            mark_active_form_tab_unsaved(app);
            reparse_and_refresh(*st, true, true);
            return true;
        }
    }

    // 情况 2：新增属性行（插在块首行 `{` 之后）
    size_t brace_nl = st->ui_source.find('\n', nd.byte_start);
    if (brace_nl == std::string::npos) return false;
    const std::string ind(static_cast<size_t>(nd.indent_spaces + 4), ' ');
    const std::string ins = ind + key + ": " + formatted + "\n";
    st->ui_source.insert(brace_nl + 1, ins);
    app.project_doc.dirty = true;
    mark_active_form_tab_unsaved(app);
    reparse_and_refresh(*st, true, true);
    return true;
}

bool erase_selected(IdeApp& app) {
    if (app.debug_readonly || app.safe_view_only) return false;
    auto* st = get_studio(app);
    if (!st) return false;
    if (st->dsl_dirty && st->dsl_editor) {
        cancel_debounce(*st);
        const char* txt = alg_widget_get_text(st->dsl_editor);
        if (txt) st->ui_source = txt;
        st->dsl_dirty = false;
        reparse_and_refresh(*st, false, false);
    }
    if (st->selected_node <= 0 || static_cast<size_t>(st->selected_node) >= st->tree.nodes.size()) {
        return false;
    }
    const auto& nd = st->tree.nodes[static_cast<size_t>(st->selected_node)];
    if (nd.byte_start >= nd.byte_end || nd.byte_end > st->ui_source.size()) return false;
    const int32_t parent_after = std::max(0, nd.parent);
    st->ui_source.erase(nd.byte_start, nd.byte_end - nd.byte_start);
    st->selected_node = parent_after;
    app.selected_live_units.clear();
    app.project_doc.dirty = true;
    mark_active_form_tab_unsaved(app);
    reparse_and_refresh(*st, true, true);
    sync_status_and_title(app, "已删除选中的移动原生组件");
    return true;
}

bool flush_to_doc(IdeApp& app) {
    auto* st = get_studio(app);
    if (!st || !using_mobile_native(app)) return true;
    cancel_debounce(*st);
    if (st->dsl_editor) {
        const char* txt = alg_widget_get_text(st->dsl_editor);
        if (txt) st->ui_source = txt;
        st->dsl_dirty = false;
    }
    app.project_doc.mobile_page_uis[st->page_name] = st->ui_source;
    return true;
}

void on_page_renamed(IdeApp& app, const std::string& old_name, const std::string& new_name) {
    auto* st = get_studio(app);
    if (!st || new_name.empty()) return;
    if (st->page_name == old_name) {
        st->page_name = new_name;
        if (st->page_lbl) alg_widget_set_text(st->page_lbl, (new_name + ".ui.ez").c_str());
    }
}

bool render_previews(IdeApp& app, const std::string& out_dir_utf8) {
    if (!app.window || out_dir_utf8.empty()) return false;
    std::error_code ec;
    std::filesystem::create_directories(core::utf8_to_fs_path(out_dir_utf8), ec);
    bool ok = true;

    // 1) 新建空白安卓原生程序 (实验性) —— 干净空白手机画布（亮色 IDE）
    if (create_new_project_in_workspace(app, core::ProjectTemplateKind::AndroidNativeApp, "新建程序", {})) {
        if (!app.light_theme) toggle_ide_theme(app);
        (void)alg_window_render_to_png(app.window, nullptr, 0, 0);
        const std::string p = out_dir_utf8 + "/mobile_designer_android_light.png";
        if (!alg_window_render_to_png(app.window, p.c_str(), 0, 0)) ok = false;
    } else {
        ok = false;
    }

    // 2) 打开官方例程「液态玻璃起步演示」 —— 暗色 IDE + 暗色手机预览 + 属性栏联动
    std::filesystem::path demo_eproj;
    {
        const std::filesystem::path rel =
            std::filesystem::path("mobile_rt") / "examples" /
            core::utf8_to_fs_path("液态玻璃起步演示") /
            core::utf8_to_fs_path("液态玻璃起步演示.eproj");
        if (std::filesystem::is_regular_file(rel, ec) && !ec) {
            demo_eproj = rel;
        } else {
            std::filesystem::path probe = core::utf8_to_fs_path(ec::platform::executable_dir());
            for (int depth = 0; depth <= 6 && !probe.empty(); ++depth) {
                const auto cand = probe / rel;
                if (std::filesystem::is_regular_file(cand, ec) && !ec) {
                    demo_eproj = cand;
                    break;
                }
                const auto parent = probe.parent_path();
                if (parent == probe) break;
                probe = parent;
            }
        }
    }
    bool loaded_demo = false;
    if (!demo_eproj.empty()) {
        request_open_eproject(app, core::fs_path_to_utf8(demo_eproj), true);
        loaded_demo = using_mobile_native(app);
    }
    if (!loaded_demo) {
        loaded_demo = create_new_project_in_workspace(
            app, core::ProjectTemplateKind::HarmonyNativeApp, "新建鸿蒙程序", {});
    }
    if (loaded_demo) {
        if (app.light_theme) toggle_ide_theme(app);
        if (auto* st = get_studio(app)) {
            st->phone_dark = true;
            if (st->btn_preview_theme) alg_widget_set_text(st->btn_preview_theme, "☀ 亮色预览");
            for (size_t i = 0; i < st->tree.nodes.size(); ++i) {
                if (st->tree.nodes[i].type == "呼吸光晕评分" || st->tree.nodes[i].type == "香槟洞察卡") {
                    st->selected_node = static_cast<int32_t>(i);
                    app.selected_live_unit = i;
                    refresh_prop_target_combo(app, i);
                    break;
                }
            }
        }
        (void)alg_window_render_to_png(app.window, nullptr, 0, 0);
        const std::string p = out_dir_utf8 + "/mobile_designer_harmony_dark.png";
        if (!alg_window_render_to_png(app.window, p.c_str(), 0, 0)) ok = false;
    } else {
        ok = false;
    }
    return ok;
}

} // namespace mobile_designer
} // namespace easycore_ide
