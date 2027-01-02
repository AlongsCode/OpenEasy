#include "ide_hint_table_internal.hpp"
#include <algui/algui_desktop.h>

#include "ide_app.hpp"
#include "ide_core/ide_settings.hpp"

#include <algorithm>
#include <cmath>
#include <new>
#include <string_view>
#include <utility>

namespace easycore_ide {

namespace {

using namespace hint_detail;

// 自定义属性按所属对象和实际值判定；公开、参考、可空、数组等不是自定义属性。
bool use_attribute_grid(const HintTableDoc& doc, std::string_view kind) {
    for (const auto& segment : doc.segs) {
        int attr=-1;
        for (const auto& row : segment.rows) {
            const auto& cells=row.cells;
            if (cells.empty()) continue;
            if (row.kind==1) {
                attr=-1;
                const auto& name=cells.front().text;
                if (name!="子程序名" && name!="命令名" && name!="命令名称" && name!="参数名" && name!="参数名称" &&
                    !(name=="变量名" && kind.ends_with("参数"))) continue;
                for (size_t j=1;j+1<cells.size();++j)
                    if (cells[j].text=="属性名" && cells[j+1].text=="属性值") attr=static_cast<int>(j);
            } else if (attr>=0 && static_cast<size_t>(attr+1)<cells.size()) {
                const auto present=[](const HintCell& c){return !c.text.empty() && c.text!="—";};
                if (present(cells[attr]) || present(cells[attr+1])) return true;
            }
        }
    }
    return false;
}

// 独立的悬停视图：只消费结构化单元格，不解析给人看的说明文字。
// 首行名称、类型、种类；参数共享列宽，属性续行紧跟所属参数。
HintTableDoc classic_info_rows(const HintTableDoc& input, std::string kind) {
    HintTableDoc doc;
    auto& out = doc.segs.emplace_back().rows;
    auto add = [&](int style, std::string left, std::string mid = {}, std::string right = {}) {
        if (left.empty() && mid.empty() && right.empty()) return;
        HintRow r; r.kind = style;
        for (const auto* v : {&left, &mid, &right}) { HintCell c; c.text = *v; r.cells.push_back(std::move(c)); }
        r.cells.resize(6);
        out.push_back(std::move(r));
    };
    const bool single_param = kind == "参数" || kind == "子程序参数" || kind == "动态库参数";
    struct Attribute { std::string subject, name, value; };
    std::vector<Attribute> attrs;
    std::string subject;
    const auto check = [](HintRow& row,const std::string& flags) {
        const char* names[] = {"参考","可空","数组"};
        for (int i=0;i<3;++i) if (flags.find(names[i])!=std::string::npos) row.cells[3+i].text="✓";
    };
    std::string owner;
    for (const auto& sg : input.segs) {
        const HintRow* header = nullptr;
        for (const auto& r : sg.rows) {
            if (r.cells.empty()) continue;
            if (r.kind == 1) { header = &r; continue; }
            auto at = [&](size_t i) -> std::string {
                return i >= r.cells.size() || r.cells[i].text == "—" ? std::string{} : r.cells[i].text;
            };
            const auto key = at(0);
            if (r.cells.size() == 2 && (key == "所属" || key == "来源" || key == "所属模块" || key == "所属程序集")) { owner = at(1); continue; }
            if (r.cells.size() == 2 && key == "类型" && !header) continue;
            if (!header || header->cells.front().text == "项目") {
                if (key == "命令名") add(1, at(1), {}, "模块命令");
                else if (at(1).empty() && r.cells.size() == 2) continue;
                else if (key == "备注") add(0, at(1));
                else add(out.empty() ? 1 : 2, key, at(1), at(2));
                continue;
            }
            const auto& head = header->cells.front().text;
            if (head == "英文名称") { if (!at(2).empty()) owner = at(2); continue; }
            const bool child = head == "参数名" || head == "参数名称" || head == "成员名称" || head == "成员名";
            const bool first = out.empty();
            if (head == "属性名" && first) { add(1,key,at(1),"属性"); continue; }
            std::string type, note, attr, value, flags, detail;
            auto join = [](std::string& dst, const std::string& s){ if (!dst.empty()) dst += "  "; dst += s; };
            for (size_t i = 1; i < header->cells.size() && i < r.cells.size(); ++i) {
                const auto& h = header->cells[i].text;
                auto v = at(i); if (v.empty()) continue;
                if (h == "备注" || h == "说明" || h == "注释") note = v;
                else if (h == "属性名") attr = v;
                else if (h == "属性值") value = v;
                else if (h == "类型" || h == "数据类型" || h.starts_with("返回值")) type = v;
                else if (v == "✓" || v == "√") join(flags, h == "传址" ? "参考" : h);
                else if (h.starts_with("所属") || h == "命令所属") owner = v;
                else if (h != "英文名称") join(detail, h + "  " + v);
            }
            if (!key.empty()) subject = child ? key : (head == "子程序名" ? "子程序" : key);
            if (single_param && first && !key.empty()) {
                add(4, "参数名", "数据类型", "备注");
                add(2,key,type,note); check(out.back(),flags);
            } else if (!key.empty()) {
                if (first) {
                    if (kind.empty()) kind = head == "子程序名" ? "支持库命令" : head;
                    if (head.starts_with("子程序") || head.starts_with("命令")) type = "返回值类型：" + (type.empty() || type == "无返回值" ? std::string("无") : type);
                    add(1, key, type, input.source_library.empty() ? kind : input.source_library);
                    if (!note.starts_with("本命令为初级") && !note.starts_with("本命令为中级") && !note.starts_with("本命令为高级")) add(0, note);
                    if (flags.find("公开")!=std::string::npos) out.front().cells[2].text += "  ·  公开";
                    if (flags.find("静态")!=std::string::npos) out.front().cells[2].text += "  ·  静态";
                    if (flags.find("参考")!=std::string::npos || flags.find("数组")!=std::string::npos || flags.find("可空")!=std::string::npos) {
                        add(4,"变量名","数据类型"); add(2,key,type); check(out.back(),flags);
                    }
                } else {
                    if (child && &r == &sg.rows[1]) add(4, head.starts_with("参数") ? "参数名" : "成员名", "数据类型", "");
                    add(2, key, type, note);
                    check(out.back(), flags);
                }
            }
            if (!attr.empty() || !value.empty()) {
                attrs.push_back({subject,attr,value});
            }
            add(3, detail);
        }
    }
    if (const auto pos=owner.find(" -> "); pos!=std::string::npos) {
        auto next=owner.find_first_not_of("0123456789",pos+4);
        if (next!=std::string::npos) owner.replace(pos,next-pos,"  /  ");
    }
    if (!attrs.empty()) {
        const bool grouped = std::any_of(attrs.begin(), attrs.end(), [&](const auto& v){ return v.subject != attrs.front().subject; });
        add(6,grouped ? "所属" : "", "属性名", "属性值");
        std::string prior;
        for (const auto& v : attrs) {
            add(7, grouped && v.subject != prior ? v.subject : "", v.name, v.value);
            prior = v.subject;
        }
    }
    if (!input.source_library.empty() && owner.starts_with(input.source_library)) {
        owner.erase(0,input.source_library.size());
        if (owner.starts_with("  /  ")) owner.erase(0,5);
        else if (owner.starts_with("->")) owner.erase(0,2);
    }
    if (!owner.empty() && owner != kind) add(5, owner);
    return doc;
}

// 悬停专用视图：保留声明行及它的属性续行，不更改点击提示的段和跨度。
// kind 1 表头，2 声明，3 同一声明的后续属性，5 来源，6 字段/值。
HintTableDoc quick_info_rows(const HintTableDoc& input, std::string kind) {
    HintTableDoc doc;
    auto& out=doc.segs.emplace_back().rows;
    std::string owner;
    for (const auto& sg : input.segs) {
        bool meta=false;
        int header=-1;
        for (auto r : sg.rows) {
            if (r.cells.empty()) continue;
            auto& c=r.cells;
            const auto key=c[0].text;
            if (r.kind==1) {
                meta=key=="英文名称";
                if (meta) continue;
                if (key=="常量名" && kind.find("资源")!=std::string::npos) c[0].text="资源名";
                if (key=="变量名") {
                    if (kind.find("参数")!=std::string::npos) c[0].text="参数名";
                    else if (kind.ends_with("变量")) c[0].text=kind;
                }
                if (key=="子程序名" && !input.source_library.empty()) c[0].text="命令名";
                for (auto& h:c) if (h.text=="类型") h.text="数据类型";
                header=static_cast<int>(out.size());
            } else if (meta) {
                if (c.size()>2) owner=c[2].text;
                continue;
            } else if (c.size()==2 && (key=="所属" || key=="来源" || key=="所属模块" || key=="所属程序集")) {
                owner=c[1].text; continue;
            } else if (header<0) {
                if (key=="类型" && c.size()==2 && (c[1].text==kind || kind.find("参数")!=std::string::npos)) continue;
                r.kind=6;
            } else {
                const auto& h=out[header].cells;
                r.kind=key.empty() && out.size()>static_cast<size_t>(header+1) ? 3 : 2;
                c.resize(h.size());
                for (size_t j=0;j<c.size();++j) {
                    if (qi_check(h[j].text) && c[j].text=="—") c[j].text.clear();
                    if (c[j].text=="√") c[j].text="✓";
                    if (c[j].text=="—" && h[j].text=="备注") c[j].text.clear();
                }
            }
            out.push_back(std::move(r));
        }
    }
    if (!input.source_library.empty()) {
        const auto sep=owner.find(" -> ");
        if (sep!=std::string::npos) {
            const auto digits=owner.find_first_not_of("0123456789",sep+4);
            owner.replace(sep,digits==sep+8 ? 8 : 4," / ");
        }
    }
    if (!input.source_library.empty() && !owner.starts_with(input.source_library))
        owner=input.source_library+(owner.empty()?std::string{}:"  ·  "+owner);
    if (!owner.empty()) { HintRow r; r.kind=5; r.cells.push_back({owner}); out.push_back(std::move(r)); }
    return doc;
}

alg_widget hint_table_overlay_widget(IdeApp& app) {
    if (!app.window) return 0;
    alg_widget root = alg_window_root(app.window);
    if (!root) return 0;
    if (app.hint_table_overlay) {
        // AlGUI 按子控件创建顺序绘制。新文档后仅重建一次浮层，不在 MOVE/PAINT 调整树。
        const auto count = alg_widget_child_count(root);
        if (count > 0 && alg_widget_child_at(root, count-1) == app.hint_table_overlay)
            return app.hint_table_overlay;
        hint_table_overlay_hide(app);
        alg_widget_destroy(app.hint_table_overlay);
        app.hint_table_overlay = 0;
    }
    const alg_rect zero{0, 0, 0, 0};
    app.hint_table_overlay = alg_widget_create_ex(root, "easycore.hint_table", &zero);
    if (!app.hint_table_overlay) return 0;
    alg_widget_set_visible(app.hint_table_overlay, 0);
    alg_widget_set_focusable(app.hint_table_overlay, 0);
    if (auto* st = static_cast<HintTableState*>(alg_widget_user_data(app.hint_table_overlay));
        st && st->magic == kHintTableMagic) {
        st->app = &app;
        st->overlay = true;
    }
    return app.hint_table_overlay;
}

} // namespace

int32_t ALG_CALL hint_table_proc(alg_widget self, int32_t event,
                                 const alg_widget_event_info* info, void*) {
    using namespace hint_detail;
    void* raw = alg_widget_user_data(self);
    if (!raw) return 0;
    if (event == ALG_WE_INIT) {
        auto* s = new (raw) HintTableState();
        s->magic = kHintTableMagic;
        return 1;
    }
    auto* st = static_cast<HintTableState*>(raw);
    if (event == ALG_WE_DESTROY) {
        st->~HintTableState();
        return 0;
    }
    if (st->magic != kHintTableMagic || !st->app) return 0;
    IdeApp& app = *st->app;
    const alg_rect b = alg_widget_get_bounds(self);

    if (st->overlay) {
        if (event == ALG_WE_POINTER_MOVE || event == ALG_WE_POINTER_LEAVE ||
            event == ALG_WE_POINTER_DOWN || event == ALG_WE_POINTER_DOWN_RIGHT ||
            event == ALG_WE_DOUBLE_CLICK) {
            // 悬停浮层：鼠标一动就立刻收起，不抢编辑区操作。
            hint_table_overlay_hide(app);
            return 1;
        }
        if (event == ALG_WE_PAINT) {
            if (!info || !info->canvas) return 0;
            paint_quick_info(info->canvas, self, *st, b, app.light_theme);
            return 1;
        }
    }

    switch (event) {
    case ALG_WE_WHEEL: {
        if (!info) return 0;
        const float step = 54.0f;
        st->scroll = std::clamp(st->scroll - info->delta * step, 0.0f,
                                std::max(0.0f, st->content_h - b.h));
        alg_widget_invalidate(self);
        return 1;
    }
    case ALG_WE_POINTER_DOWN: {
        if (!info) return 0;
        const HintScrollGeo sg = ht_scroll_geo(*st, b);
        if (sg.visible && info->x >= b.w - kHintScrollHitW && info->x <= b.w &&
            info->y >= 0.0f && info->y <= b.h) {
            st->sb_dragging = true;
            st->sb_hover = true;
            if (info->y >= sg.thumb_y && info->y <= sg.thumb_y + sg.thumb_h) {
                st->sb_drag_offset = info->y - sg.thumb_y;
            } else {
                st->sb_drag_offset = sg.thumb_h * 0.5f;
                const float avail = std::max(1.0f, sg.track_h - sg.thumb_h);
                const float ratio = std::clamp((info->y - sg.track_y - st->sb_drag_offset) / avail, 0.0f, 1.0f);
                st->scroll = ratio * sg.max_scroll;
            }
            alg_widget_invalidate(self);
            return 1;
        }
        int r = -1, c = -1;
        if (ht_hit_cell(*st, b, info->x, info->y, &r, &c)) {
            const auto& lr = st->rows[static_cast<size_t>(r)];
            st->sel_seg = lr.seg;
            st->sel_row = lr.row;
            st->sel_col = c;
            alg_widget_invalidate(self);
            return 1;
        }
        return 0;
    }
    case ALG_WE_POINTER_MOVE: {
        if (!info) return 0;
        const HintScrollGeo sg = ht_scroll_geo(*st, b);
        if (st->sb_dragging) {
            if (sg.visible) {
                const float avail = std::max(1.0f, sg.track_h - sg.thumb_h);
                const float ratio = std::clamp((info->y - sg.track_y - st->sb_drag_offset) / avail, 0.0f, 1.0f);
                st->scroll = ratio * sg.max_scroll;
                alg_widget_invalidate(self);
            }
            return 1;
        }
        const bool over_sb = sg.visible && info->x >= b.w - kHintScrollHitW && info->x <= b.w &&
                             info->y >= 0.0f && info->y <= b.h;
        if (over_sb != st->sb_hover) {
            st->sb_hover = over_sb;
            alg_widget_invalidate(self);
        }
        return 0;
    }
    case ALG_WE_POINTER_UP: {
        if (st->sb_dragging) {
            st->sb_dragging = false;
            const HintScrollGeo sg = ht_scroll_geo(*st, b);
            st->sb_hover = info && sg.visible && info->x >= b.w - kHintScrollHitW && info->x <= b.w &&
                           info->y >= 0.0f && info->y <= b.h;
            alg_widget_invalidate(self);
            return 1;
        }
        return 0;
    }
    case ALG_WE_POINTER_LEAVE: {
        if (st->sb_hover && !st->sb_dragging) {
            st->sb_hover = false;
            alg_widget_invalidate(self);
        }
        return 0;
    }
    case ALG_WE_DOUBLE_CLICK: {
        if (!info) return 0;
        const HintScrollGeo sg = ht_scroll_geo(*st, b);
        if (sg.visible && info->x >= b.w - kHintScrollHitW && info->x <= b.w) {
            return 1;
        }
        int r = -1, c = -1;
        if (ht_hit_cell(*st, b, info->x, info->y, &r, &c)) {
            const HintCell* cell = ht_cell_at(*st, r, c);
            if (cell && !cell->text.empty() && app.window) {
                alg_clipboard_set_text(app.window, cell->text.c_str());
                return 1;
            }
        }
        return 0;
    }
    case ALG_WE_POINTER_DOWN_RIGHT: {
        float wx = 0.0f, wy = 0.0f;
        if (app.window) (void)alg_window_pointer_pos(app.window, &wx, &wy);
        (void)show_hint_panel_context_menu(app, wx, wy);
        return 1;
    }
    case ALG_WE_PAINT: {
        if (!info || !info->canvas) return 0;
        ht_paint(info->canvas, self, *st, app, b);
        return 1;
    }
    default:
        break;
    }
    return 0;
}

void hint_table_set_source(IdeApp& app, const std::string& hint_utf8) {
    if (!app.hint_table_view) return;
    if (auto* st = static_cast<HintTableState*>(alg_widget_user_data(app.hint_table_view));
        st && st->magic == kHintTableMagic) {
        if (!app.hint_doc.empty()) {
            // 优先用真实结构生成的表格文档（SDK 元数据 / 签名参数），不靠文本解析
            if (st->source_text != hint_utf8 || st->doc_dirty || st->doc.empty()) {
                st->source_text = hint_utf8;
                st->doc = app.hint_doc;
                st->doc_dirty = false;
                st->laid_out = false; // 文档变了必须重排，否则沿用旧布局
                st->scroll = 0.0f;
                st->sb_dragging = false;
                st->sel_seg = st->sel_row = st->sel_col = -1;
            }
        } else if (st->source_text != hint_utf8) {
            st->source_text = hint_utf8;
            st->doc_dirty = true;
            st->laid_out = false;
            st->scroll = 0.0f;
            st->sb_dragging = false;
            st->sel_seg = st->sel_row = st->sel_col = -1;
        }
        alg_widget_invalidate(app.hint_table_view);
    }
}

void hint_table_set_doc(IdeApp& app, const std::string& hint_utf8, const core::HintTableDoc& doc) {
    if (!app.hint_table_view) return;
    if (auto* st = static_cast<HintTableState*>(alg_widget_user_data(app.hint_table_view));
        st && st->magic == kHintTableMagic) {
        st->source_text = hint_utf8;
        st->doc = doc;
        st->doc_dirty = false;
        st->laid_out = false; // 强制重排：新文档绝不复用旧布局
        st->scroll = 0.0f;
        st->sb_dragging = false;
        st->sel_seg = st->sel_row = st->sel_col = -1;
        alg_widget_invalidate(app.hint_table_view);
    }
}

void hint_table_refresh_settings(IdeApp& app) {
    if (!app.hint_table_view) return;
    const auto& g = app.general_settings;
    alg_widget_set_font_family(app.hint_table_view,
        g.hint_table_font_family.empty() ? core::default_ide_hint_table_font_family()
                                         : g.hint_table_font_family.c_str());
    alg_widget_set_font_size(app.hint_table_view,
        static_cast<float>(std::clamp(g.hint_table_font_size, 8, 32)));
    alg_widget_set_font_weight(app.hint_table_view, 400);
    if (auto* st = static_cast<HintTableState*>(alg_widget_user_data(app.hint_table_view));
        st && st->magic == kHintTableMagic) {
        st->laid_out = false;
        st->scroll = std::min(st->scroll, std::max(0.0f, st->content_h));
    }
    alg_widget_invalidate(app.hint_table_view);
}

bool hint_table_mode_active(const IdeApp& app) {
    return app.general_settings.hint_view_mode == 1;
}

void apply_hint_view_mode(IdeApp& app, bool table_mode, bool persist) {
    app.general_settings.hint_view_mode = table_mode ? 1 : 0;
    if (persist) (void)core::save_ide_general_settings(app.general_settings);
    if (app.hint_memo) {
        alg_widget_set_visible(app.hint_memo, table_mode ? 0 : 1);
        algui::layout_item(app.hint_memo).flex_grow(table_mode ? 0.0f : 1.0f);
    }
    if (app.hint_table_view) {
        alg_widget_set_visible(app.hint_table_view, table_mode ? 1 : 0);
        algui::layout_item(app.hint_table_view).flex_grow(table_mode ? 1.0f : 0.0f);
        if (table_mode) {
            // 文本模式可能刚更新过编辑框，切到表格时以编辑框最新文本为准
            std::string src = app.hint_raw_text;
            if (src.empty() && app.hint_memo) {
                const char* t = alg_widget_get_text(app.hint_memo);
                if (t) src = t;
            }
            hint_table_set_source(app, src);
            hint_table_refresh_settings(app);
        }
        alg_widget_invalidate(app.hint_table_view);
    }
    if (app.window) alg_widget_invalidate(alg_window_root(app.window));
}

void hint_table_overlay_show(IdeApp& app, const std::string& hint_utf8,
                             const core::HintTableDoc& doc, const alg_rect& anchor_rect,
                             std::string kind, float /*editor_top*/) {
    using namespace hint_detail;
    hint_table_overlay_hide(app);
    alg_widget w = hint_table_overlay_widget(app);
    if (!w) return;
    auto* st = static_cast<HintTableState*>(alg_widget_user_data(w));
    if (!st || st->magic != kHintTableMagic) return;
    st->app = &app;
    st->overlay = true;
    (void)hint_utf8;
    st->attribute_grid = use_attribute_grid(doc,kind);
    st->doc = st->attribute_grid ? quick_info_rows(doc,std::move(kind)) : classic_info_rows(doc,std::move(kind));
    if (st->doc.segs.front().rows.empty()) { hint_table_overlay_hide(app); return; }
    st->doc_dirty = false;
    st->laid_out = false;
    st->lay_w = -1.0f;
    st->scroll = 0.0f;
    st->content_h = 0.0f;
    st->table_w = 0.0f;
    st->rows.clear();
    st->sel_seg = st->sel_row = st->sel_col = -1;
    st->sb_dragging = st->sb_hover = false;
    st->overlay_anchor = anchor_rect;
    st->overlay_size = alg_size{-1, -1};
    // 字体跟随编辑器字体设置。
    const auto& es = app.editor_settings;
    const std::string& fam = es.font_family.empty() ? std::string(core::default_ide_code_font_family()) : es.font_family;
    alg_widget_set_font_family(w, fam.c_str());
    alg_widget_set_font_size(w, static_cast<float>(std::clamp(es.font_size, 11, 20)));
    alg_widget_set_font_weight(w, 400);
    alg_widget_set_text_wrap(w, 1);
    const auto ws = alg_window_client_size(app.window);
    if (ws.w <= 0 || ws.h <= 0) return;
    // 仅在显示器边界转换坐标。所有排版、字号、间距都保持 AlGUI 逻辑单位。
    const float scale = alg_window_dpi_scale(app.window);
    const auto origin = alg_window_client_to_screen(app.window,{0,0});
    const float ax = anchor_rect.x;
    alg_rect work{0,0,ws.w,ws.h};
    alg_monitor_info screens[16]{};
    const int count = std::min(16, alg_window_monitors(app.window,screens,16));
    for (int i=0; i<count && scale>0; ++i) {
        const auto& m = screens[i]; const auto& r = m.work_area;
        const float px = (origin.x+ax)*scale, py = (origin.y+anchor_rect.y+anchor_rect.h*.5f)*scale;
        if (px<m.bounds.x || px>=m.bounds.x+m.bounds.w || py<m.bounds.y || py>=m.bounds.y+m.bounds.h || r.w<1 || r.h<1) continue;
        work={r.x/scale-origin.x,r.y/scale-origin.y,r.w/scale,r.h/scale};
        break;
    }
    auto layout = [&](alg_rect area) {
        const float above=anchor_rect.y-area.y-18, below=area.y+area.h-anchor_rect.y-anchor_rect.h-26;
        const float limit=std::max(42.f,std::max(above,below));
        auto size=measure_quick_info(app,w,*st,area.w-16,limit);
        if (st->content_h>limit && area.h-16>limit)
            size=measure_quick_info(app,w,*st,area.w-16,area.h-16);
        const bool placeBelow=below>=size.h || (above<size.h && below>=above);
        const float x=std::clamp(ax,area.x+8,std::max(area.x+8,area.x+area.w-size.w-8));
        const float y=std::clamp(placeBelow ? anchor_rect.y+anchor_rect.h+18 : anchor_rect.y-size.h-10,
                                 area.y+8,std::max(area.y+8,area.y+area.h-size.h-8));
        return alg_rect{std::floor(x),std::floor(y),size.w,size.h};
    };
    auto box=layout(work);
    if (scale>0 && (box.x<0 || box.y<0 || box.x+box.w>ws.w || box.y+box.h>ws.h)) {
        // 不使用菜单弹层：它会安装全窗鼠标捕获板，导致编辑器收不到移动事件。
        alg_window_desc wd{}; wd.struct_size=sizeof(wd); wd.flags=ALG_WINDOW_FRAMELESS|ALG_WINDOW_POPUP;
        wd.width=static_cast<int>(std::ceil(box.w)); wd.height=static_cast<int>(std::ceil(box.h));
        if (auto win=alg_window_create(app.engine,&wd)) {
            alg_window_set_background_color(win,app.light_theme ? kLightTipBg : alg_color{35,37,42,255});
            const auto place=[&](){
                const alg_desktop_rect target{static_cast<int>(std::lround((origin.x+box.x)*scale)),
                    static_cast<int>(std::lround((origin.y+box.y)*scale)),static_cast<int>(std::ceil(box.w*scale)),
                    static_cast<int>(std::ceil(box.h*scale))};
                return alg_window_restore_bounds(win,&target)!=0;
            };
            bool placed=place();
            const float actual=alg_window_dpi_scale(win);
            if (placed && actual>0 && std::abs(actual-scale)>.001f) {
                const float k=scale/actual;
                const auto logical=[&](float v,float base){return base+(v-base)*k;};
                box=layout({logical(work.x,ax),logical(work.y,anchor_rect.y),work.w*k,work.h*k});
                box.x= ax+(box.x-ax)/k; box.y=anchor_rect.y+(box.y-anchor_rect.y)/k;
                box.w/=k; box.h/=k; placed=place();
            }
            const auto size=alg_window_client_size(win);
            const alg_rect local{0,0,size.w,size.h};
            if (placed && size.w>0 && size.h>0) {
                const auto child=alg_widget_create_ex(alg_window_root(win),"easycore.hint_table",&local);
                auto* copy=child ? static_cast<HintTableState*>(alg_widget_user_data(child)) : nullptr;
                if (copy && copy->magic==kHintTableMagic) {
                    *copy=*st; copy->detached=0;
                    alg_widget_set_font_family(child,fam.c_str());
                    alg_widget_set_font_size(child,static_cast<float>(std::clamp(es.font_size,11,20)));
                    alg_widget_set_font_weight(child,400); alg_widget_set_text_wrap(child,1);
                    alg_widget_set_focusable(child,0); alg_widget_set_visible(child,1);
                    alg_widget_set_bounds(w,&box); st->detached=win;
                    alg_window_show_no_activate(win); alg_widget_invalidate(child); return;
                }
            }
            alg_window_destroy(win);
        }
        box=layout({0,0,ws.w,ws.h});
    }
    alg_widget_set_bounds(w,&box);
    alg_widget_set_visible(w, 1);
    alg_widget_invalidate(w);
}

void hint_table_overlay_hide(IdeApp& app) {
    const auto w=app.hint_table_overlay;
    if (!w) return;
    if (alg_widget_is_visible(w)) {
        // set_visible 只改变命中与绘制状态。移动或销毁前提交完整旧矩形，
        // 否则编辑器局部刷新只能擦掉交叠部分，侧栏和其他面板会留下旧像素。
        alg_widget_invalidate(w);
        alg_widget_set_visible(w,0);
    }
    auto* st=static_cast<HintTableState*>(alg_widget_user_data(w));
    if (st && st->magic==kHintTableMagic && st->detached) {
        const auto popup=st->detached; st->detached=0;
        alg_window_destroy(popup);
    }
}

bool hint_table_overlay_visible(const IdeApp& app) {
    const auto w=app.hint_table_overlay;
    if (!w) return false;
    const auto* st=static_cast<const HintTableState*>(alg_widget_user_data(w));
    return alg_widget_is_visible(w) || (st && st->magic==kHintTableMagic && st->detached);
}

} // namespace easycore_ide
