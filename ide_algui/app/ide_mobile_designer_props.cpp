#include "ide_mobile_designer_internal.hpp"

#include <algui/algui_edit.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace easycore_ide::mobile_designer {
namespace detail {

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

    // 容器：页面 / 弹性下拉刷新 / 滚动区域 / 毛玻璃卡片 / 纵向布局 / 条件渲染 / 层叠布局
    const bool is_card = is_mobile_card_type(t);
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

namespace {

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
    if (is_mobile_card_type(type)) {
        return ind + "毛玻璃卡片 卡片" + suf + " {\n" +
               ind2 + "圆角: 22\n" +
               ind2 + "内边距: 16\n" +
               ind2 + "间距: 8\n" +
               ind2 + "文本 卡标题" + suf + " {\n" +
               ind2 + "    内容: \"新毛玻璃卡片\"\n" +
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

} // namespace

bool insert_widget_into_studio(MobileStudioState& st, const std::string& type, int32_t target_node) {
    if (type.empty() || type == "指针") return false;
    if (st.app && (is_debug_readonly(*st.app) || st.app->safe_view_only)) return false;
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
    const std::string canonical_type = is_mobile_card_type(type) ? std::string("毛玻璃卡片") : type;
    int32_t container_idx = target_node;
    if (is_dock_type(canonical_type)) {
        container_idx = st.tree.root_index;
    } else {
        if (container_idx < 0 || static_cast<size_t>(container_idx) >= st.tree.nodes.size()) {
            container_idx = st.tree.root_index;
        }
        while (container_idx >= 0 && !st.tree.nodes[static_cast<size_t>(container_idx)].is_container()) {
            container_idx = st.tree.nodes[static_cast<size_t>(container_idx)].parent;
        }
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
    const std::string snippet = build_widget_snippet(canonical_type, container.indent_spaces + 4, seq);
    st.ui_source.insert(line_head, snippet);
    if (st.app) {
        st.app->project_doc.dirty = true;
        mark_active_form_tab_unsaved(*st.app);
    }
    const size_t prev_count = st.tree.nodes.size();
    reparse_and_refresh(st, true, false);
    if (st.tree.nodes.size() > prev_count) {
        for (size_t i = 0; i < st.tree.nodes.size(); ++i) {
            if (st.tree.nodes[i].byte_start >= line_head) {
                st.selected_node = static_cast<int32_t>(i);
                break;
            }
        }
    }
    reparse_and_refresh(st, false, true);
    if (st.app) {
        sync_status_and_title(*st.app, ("已向页面插入移动组件：" + canonical_type).c_str());
    }
    return true;
}

} // namespace detail

// ============================================================================
//  公开组件树与属性编辑接口
// ============================================================================

bool insert_widget(IdeApp& app, const char* widget_type_utf8) {
    if (!widget_type_utf8 || !*widget_type_utf8 || !using_mobile_native(app)) return false;
    auto* st = detail::get_studio(app);
    if (!st) {
        mount(app, 0);
        st = detail::get_studio(app);
    }
    if (!st) return false;
    return detail::insert_widget_into_studio(*st, widget_type_utf8, st->selected_node);
}

const std::vector<FneLiveUnit>& live_units(const IdeApp& app) {
    static const std::vector<FneLiveUnit> kEmpty;
    const auto* st = detail::find_studio(app);
    return st ? st->live_units : kEmpty;
}

bool read_selected_properties(IdeApp& app, std::vector<FnePropertyItem>& out) {
    out.clear();
    auto* st = detail::get_studio(app);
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
        add(p_i++, p.key.c_str(), detail::unquote_value(p.raw_value),
            edk::abi::PropertyKind::Text,
            p.is_event ? "事件绑定的逻辑子程序名（位于配对 .win.ez）" : "修改后实时写回 .ui.ez 并刷新手机预览");
    }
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
    } else if (detail::is_mobile_card_type(nd.type) || nd.type == "滚动区域" || nd.type == "纵向布局" ||
               nd.type == "横向布局" || nd.type == "E纵列" || nd.type == "E横行") {
        ensure_slot("间距", "子组件之间的像素间距");
        ensure_slot("内边距", "容器内部四周留白");
        if (detail::is_mobile_card_type(nd.type)) ensure_slot("圆角", "卡片圆角半径（建议 18..26）");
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
    if (is_debug_readonly(app) || app.safe_view_only) return false;
    auto* st = detail::get_studio(app);
    if (!st || prop_index < 0) return false;
    if (st->dsl_dirty && st->dsl_editor) {
        detail::cancel_debounce(*st);
        const char* txt = alg_widget_get_text(st->dsl_editor);
        if (txt) st->ui_source = txt;
        st->dsl_dirty = false;
        detail::reparse_and_refresh(*st, false, false);
    }
    if (st->tree.nodes.empty() || !st->tree.parse_error.empty()) return false;
    if (st->selected_node < 0 || static_cast<size_t>(st->selected_node) >= st->tree.nodes.size()) return false;
    const auto& nd = st->tree.nodes[static_cast<size_t>(st->selected_node)];

    std::vector<FnePropertyItem> props;
    if (!read_selected_properties(app, props)) return false;
    std::string key;
    for (const auto& item : props) {
        if (item.index == prop_index) { key = item.name; break; }
    }
    if (key.empty() || key == "组件类型") return false;

    std::string prev_raw;
    for (const auto& pe : nd.props) {
        if (pe.key == key) { prev_raw = detail::trim_copy(pe.raw_value); break; }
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
        const std::string t = detail::trim_copy(single_line);
        if (t == "真" || t == "假" || (!k.empty() && k[0] == '@') ||
            k == "点击" || k == "切换回调" || k == "变更回调" || k == "确认回调" || k == "刷新回调") {
            return t;
        }
        if (!t.empty()) {
            char* end = nullptr;
            (void)std::strtod(t.c_str(), &end);
            if (end && *end == '\0' && (std::isdigit(static_cast<unsigned char>(t.front())) ||
                                        (t.front() == '-' && t.size() > 1 && std::isdigit(static_cast<unsigned char>(t[1]))))) {
                return t;
            }
        }
        if (t.find('"') != std::string::npos || t.find("\xE2\x80\x9C") != std::string::npos) return t;
        if (prev_unquoted_expr && !t.empty() && t.find(' ') == std::string::npos &&
            t.find('\t') == std::string::npos && t.find(':') == std::string::npos) {
            return t;
        }
        return "\"" + t + "\"";
    };

    const std::string formatted = format_val(key, new_value_utf8);

    for (const auto& pe : nd.props) {
        if (pe.key == key && pe.line_end <= st->ui_source.size()) {
            const std::string ind(static_cast<size_t>(nd.indent_spaces + 4), ' ');
            const std::string repl = ind + key + ": " + formatted;
            st->ui_source.replace(pe.line_start, pe.line_end - pe.line_start, repl);
            app.project_doc.dirty = true;
            mark_active_form_tab_unsaved(app);
            detail::reparse_and_refresh(*st, true, true);
            return true;
        }
    }

    size_t brace_nl = st->ui_source.find('\n', nd.byte_start);
    if (brace_nl == std::string::npos) return false;
    const std::string ind(static_cast<size_t>(nd.indent_spaces + 4), ' ');
    const std::string ins = ind + key + ": " + formatted + "\n";
    st->ui_source.insert(brace_nl + 1, ins);
    app.project_doc.dirty = true;
    mark_active_form_tab_unsaved(app);
    detail::reparse_and_refresh(*st, true, true);
    return true;
}

bool erase_selected(IdeApp& app) {
    if (is_debug_readonly(app) || app.safe_view_only) return false;
    auto* st = detail::get_studio(app);
    if (!st) return false;
    if (st->dsl_dirty && st->dsl_editor) {
        detail::cancel_debounce(*st);
        const char* txt = alg_widget_get_text(st->dsl_editor);
        if (txt) st->ui_source = txt;
        st->dsl_dirty = false;
        detail::reparse_and_refresh(*st, false, false);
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
    detail::reparse_and_refresh(*st, true, true);
    sync_status_and_title(app, "已删除选中的移动原生组件");
    return true;
}

} // namespace easycore_ide::mobile_designer
