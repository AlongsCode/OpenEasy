#include "ide_workspace.h"

#include <algorithm>
#include <cmath>
#include <new>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide {

void invalidate_overlay_shadow_on_parent(alg_widget w) {
    if (!w) return;
    alg_widget parent = alg_widget_parent(w);
    if (parent) {
        const alg_rect b = alg_widget_get_bounds(w);
        if (b.w > 0.0f && b.h > 0.0f) {
            const alg_rect exp{b.x - 18.0f, b.y - 12.0f, b.w + 36.0f, b.h + 32.0f};
            alg_widget_invalidate_rect(parent, &exp);
            return;
        }
    }
    alg_widget_invalidate(w);
}

int32_t ALG_CALL overlay_shadow_proc(alg_widget self, int32_t event,
                                     const alg_widget_event_info* info, void*) {
    void* raw = alg_widget_user_data(self);
    if (!raw) return 0;
    if (event == ALG_WE_INIT) {
        auto* st = new (raw) OverlayShadowState();
        st->magic = kOverlayShadowMagic;
        alg_spring_init(&st->fade, 1.0f, 0.12f, 1.0f);
        return 1;
    }
    auto* st = static_cast<OverlayShadowState*>(raw);
    if (event == ALG_WE_DESTROY) {
        st->~OverlayShadowState();
        return 0;
    }
    if (st->magic != kOverlayShadowMagic) return 0;
    if (event == ALG_WE_TICK) {
        const float dt = (info && info->delta > 0.0f) ? std::clamp(info->delta, 1.0f, 50.0f) : 16.0f;
        const int32_t active = alg_spring_step(&st->fade, dt);
        invalidate_overlay_shadow_on_parent(self);
        return active;
    }
    if (event != ALG_WE_PAINT || !info || !info->canvas) return 0;

    const float alpha = std::clamp(st->fade.value, 0.0f, 1.0f);
    if (alpha <= 0.01f) return 1;
    const alg_rect b = alg_widget_get_bounds(self);
    const alg_rect card{
        b.x + st->pad_x,
        b.y + st->pad_top,
        std::max(1.0f, b.w - st->pad_x * 2.0f),
        std::max(1.0f, b.h - st->pad_top - st->pad_bot)
    };
    const uint8_t sh_a = static_cast<uint8_t>(std::lround(
        std::clamp((st->light_theme ? 42.0f : 112.0f) * alpha, 0.0f, 255.0f)));
    alg_canvas_draw_round_rect_shadow(info->canvas, &card, st->radius, 0.0f, 6.0f, 14.0f, 0.0f,
                                      alg_color{0, 0, 0, sh_a});
    return 1;
}

void ensure_overlay_shadow_class_registered(alg_engine engine) {
    if (!engine) return;
    alg_widget_class cls{};
    cls.struct_size = sizeof(cls);
    cls.class_name_utf8 = "easycore.overlay_shadow";
    cls.user_data_size = static_cast<uint32_t>(sizeof(OverlayShadowState));
    cls.flags = 0u; // 纯视觉阴影层：不拦截指针、不抢焦点
    cls.cursor = ALG_CURSOR_ARROW;
    cls.proc = &overlay_shadow_proc;
    (void)alg_widget_class_register(engine, &cls);
}

int32_t ALG_CALL IntelliSenseOverlay::draw_candidate_cell(alg_widget widget, alg_canvas* canvas,
                                                          int32_t id, int32_t column,
                                                          const alg_rect* cell_rect, void* user) {
    auto* self = static_cast<IntelliSenseOverlay*>(user);
    if (!self || !canvas || !cell_rect || id < 0 ||
        static_cast<size_t>(id) >= self->items.size()) {
        return 0;
    }
    const auto& it = self->items[static_cast<size_t>(id)];
    const bool sel = (id == self->selected_index);
    const bool soft_top = (!self->keyboard_engaged && id == 0);
    const bool lt = self->light_theme;
    const CompletionKindVisual kv = completion_kind_visual(it.kind, lt);

    alg_canvas_push_clip_rect(canvas, cell_rect);

    if (!sel && soft_top) {
        const alg_color wash = lt ? alg_color{232, 238, 252, 115} : alg_color{62, 74, 108, 92};
        alg_canvas_fill_rect(canvas, cell_rect, wash);
        if (column == 0) {
            const alg_rect rail{
                cell_rect->x,
                cell_rect->y + 3.0f,
                2.5f,
                std::max(0.0f, cell_rect->h - 6.0f)
            };
            const alg_color rail_c = lt ? alg_color{99, 82, 220, 175} : alg_color{142, 132, 248, 185};
            alg_canvas_fill_round_rect(canvas, &rail, 1.25f, rail_c);
        }
    }

    if (column == 0) {
        // 16×16 彩色圆角分类徽章 + 符号名称
        const float bs = 16.0f;
        const alg_rect br{
            cell_rect->x + 6.0f,
            cell_rect->y + (cell_rect->h - bs) * 0.5f,
            bs, bs
        };
        alg_canvas_fill_round_rect(canvas, &br, 3.5f, kv.badge_bg);
        alg_canvas_stroke_round_rect(canvas, &br, 3.5f, kv.badge_bd, 1.0f);
        alg_canvas_draw_text_sized(canvas, widget, kv.glyph, &br, kv.badge_fg,
                                   ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 10.0f);

        const alg_rect tr{
            br.x + br.w + 7.0f,
            cell_rect->y,
            std::max(0.0f, cell_rect->w - (br.w + 17.0f)),
            cell_rect->h
        };
        const alg_color fg = sel
            ? (lt ? alg_color{18, 22, 42, 255} : alg_color{255, 255, 255, 255})
            : (soft_top
                ? (lt ? alg_color{24, 28, 44, 255} : alg_color{244, 246, 252, 255})
                : (lt ? alg_color{28, 30, 38, 255} : alg_color{236, 238, 244, 255}));
        if (sel) {
            alg_canvas_draw_text_weighted(canvas, widget, it.label.c_str(), &tr, fg,
                                          ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 600);
        } else if (soft_top) {
            alg_canvas_draw_text_weighted(canvas, widget, it.label.c_str(), &tr, fg,
                                          ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 500);
        } else {
            alg_canvas_draw_text(canvas, widget, it.label.c_str(), &tr, fg,
                                 ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
        }
    } else if (column == 1) {
        const alg_rect tr{
            cell_rect->x + 4.0f,
            cell_rect->y,
            std::max(0.0f, cell_rect->w - 8.0f),
            cell_rect->h
        };
        const alg_color fg = sel
            ? (lt ? alg_color{48, 56, 86, 255}  : alg_color{224, 232, 248, 255})
            : (lt ? alg_color{96, 100, 116, 255} : alg_color{172, 178, 192, 255});
        alg_canvas_draw_text(canvas, widget, it.detail.c_str(), &tr, fg,
                             ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
    } else if (column == 2) {
        if (!it.kind_tag.empty()) {
            const float ph = 17.0f;
            const float pw = std::min(cell_rect->w - 16.0f, 76.0f);
            const alg_rect pr{
                cell_rect->x + std::max(2.0f, cell_rect->w - pw - 12.0f),
                cell_rect->y + (cell_rect->h - ph) * 0.5f,
                std::max(24.0f, pw),
                ph
            };
            alg_color pbg = kv.badge_bg;
            pbg.a = lt ? 235 : 205;
            alg_color pbd = kv.badge_bd;
            pbd.a = lt ? 160 : 155;
            alg_canvas_fill_round_rect(canvas, &pr, 4.0f, pbg);
            alg_canvas_stroke_round_rect(canvas, &pr, 4.0f, pbd, 1.0f);
            alg_canvas_draw_text_sized(canvas, widget, it.kind_tag.c_str(), &pr, kv.badge_fg,
                                       ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 10.0f);
        }
    }

    alg_canvas_pop_clip(canvas);
    return 1;
}

void IntelliSenseOverlay::ensure_created(alg_window win) {
    if (box || !win) return;
    alg_widget root = alg_window_root(win);
    const alg_rect zero{0, 0, 0, 0};
    ensure_overlay_shadow_class_registered(alg_widget_engine(root));
    shadow_bg = alg_widget_create_ex(root, "easycore.overlay_shadow", &zero);
    if (shadow_bg) {
        alg_widget_set_visible(shadow_bg, 0);
        alg_widget_set_focusable(shadow_bg, 0);
    }
    box = alg_widget_create_ex(root, ALGUI_CLASS_COLUMN, &zero);
    alg_widget_set_visible(box, 0);
    alg_widget_set_focusable(box, 0);
    alg_widget_set_style_number(box, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(box, ALG_STYLE_BORDER_RADIUS, 6.0f, ALG_STYLE_ANY_STATE);
    algui::Column(box).padding(1.0f).gap(0.0f);

    header_bar = alg_widget_create_ex(box, ALGUI_CLASS_ROW, &zero);
    alg_widget_set_focusable(header_bar, 0);
    algui::Row(header_bar).padding(4.0f).gap(0.0f);
    algui::layout_item(header_bar).height(24.0f);
    header = alg_label_create(header_bar, &zero, "");
    algui::layout_item(header).flex_grow(1.0f).height(16.0f);
    alg_widget_set_font_size(header, 11.5f);
    alg_widget_set_style_number(header, ALG_STYLE_PADDING_X, 6.0f, ALG_STYLE_ANY_STATE);

    list = alg_widget_create_ex(box, ALGUI_CLASS_LIST_VIEW, &zero);
    alg_widget_set_focusable(list, 0);
    algui::layout_item(list).flex_grow(1.0f);
    alg_widget_set_font_size(list, 12.0f);
    const alg_list_column cols[3] = {
        {"命令 / 符号", 178.0f, 112.0f, ALG_ALIGN_LEFT, 0, ALG_LIST_CELL_TEXT},
        {"参数签名 / 说明", 272.0f, 140.0f, ALG_ALIGN_LEFT, 0, ALG_LIST_CELL_TEXT},
        {"来源", 94.0f, 64.0f, ALG_ALIGN_RIGHT, 0, ALG_LIST_CELL_TEXT},
    };
    algui::ListView(list)
        .column_defs(cols, 3)
        .row_height(25.0f)
        .header_height(0.0f)
        .on_select([](alg_widget, int32_t row, void* u) {
            auto* self = static_cast<IntelliSenseOverlay*>(u);
            if (!self || self->syncing_selection || row < 0 ||
                static_cast<size_t>(row) >= self->items.size()) return;
            self->keyboard_engaged = true;
            self->selected_index = row;
            self->apply_completion(static_cast<size_t>(row));
        }, this);
    algui_list_view_on_draw_cell(list, &IntelliSenseOverlay::draw_candidate_cell, this);

    // VS 2026 风格底部 QuickInfo 完整签名栏（显示 〈返回类型〉 名称 (参数列表) [来源]）
    footer_bar = alg_widget_create_ex(box, ALGUI_CLASS_ROW, &zero);
    alg_widget_set_focusable(footer_bar, 0);
    algui::Row(footer_bar).padding(6.0f).gap(0.0f);
    algui::layout_item(footer_bar).height(34.0f);
    footer = alg_label_create(footer_bar, &zero, "");
    algui::layout_item(footer).flex_grow(1.0f).height(22.0f);
    alg_widget_set_font_size(footer, 11.5f);
    alg_widget_set_style_number(footer, ALG_STYLE_PADDING_X, 6.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_text_ellipsis(footer, 1);
}

void IntelliSenseOverlay::apply_theme(bool lt) {
    light_theme = lt;
    if (shadow_bg) {
        if (auto* sh = static_cast<OverlayShadowState*>(alg_widget_user_data(shadow_bg));
            sh && sh->magic == kOverlayShadowMagic) {
            sh->light_theme = lt;
        }
        alg_widget_invalidate(shadow_bg);
    }
    if (!box) return;
    alg_widget_set_style_color_all(box, ALG_STYLE_BACKGROUND,
        lt ? alg_color{250, 250, 254, 255} : alg_color{37, 37, 42, 255});
    alg_widget_set_style_color_all(box, ALG_STYLE_BORDER_COLOR,
        lt ? alg_color{176, 180, 200, 255} : alg_color{92, 96, 114, 255});
    if (header_bar) {
        alg_widget_set_style_color_all(header_bar, ALG_STYLE_BACKGROUND,
            lt ? alg_color{236, 236, 246, 255} : alg_color{46, 46, 54, 255});
    }
    alg_widget_set_style_color_all(header, ALG_STYLE_TEXT_COLOR,
        lt ? alg_color{78, 66, 158, 255} : alg_color{188, 180, 248, 255});
    alg_widget_set_style_color_all(list, ALG_STYLE_BACKGROUND,
        lt ? alg_color{255, 255, 255, 255} : alg_color{33, 34, 39, 255});
    alg_widget_set_style_color_all(list, ALGUI_STYLE_LIST_TEXT_COLOR,
        lt ? alg_color{30, 30, 36, 255} : alg_color{234, 234, 240, 255});
    alg_widget_set_style_color_all(list, ALGUI_STYLE_LIST_STRIPE,
        lt ? alg_color{249, 249, 253, 255} : alg_color{38, 39, 45, 255});
    alg_widget_set_style_color_all(list, ALGUI_STYLE_LIST_SELECT_COLOR,
        lt ? alg_color{218, 228, 252, 255} : alg_color{54, 78, 128, 255});
    if (footer_bar) {
        alg_widget_set_style_color_all(footer_bar, ALG_STYLE_BACKGROUND,
            lt ? alg_color{242, 244, 250, 255} : alg_color{42, 44, 52, 255});
    }
    if (footer) {
        alg_widget_set_style_color_all(footer, ALG_STYLE_TEXT_COLOR,
            lt ? alg_color{42, 48, 68, 255} : alg_color{214, 222, 238, 255});
    }
}

void IntelliSenseOverlay::update_header_text() {
    if (!header) return;
    std::string hdr = "IntelliSense · " + context_label;
    if (!query_display_text.empty()) hdr += " · “" + query_display_text + "”";
    hdr += " (" + std::to_string(items.size()) +
           (keyboard_engaged ? " 项 · ↑↓选择 · Enter/空格上屏 · Esc关闭)"
                             : (top_is_exact_expand
                                    ? " 项 · 空格直接上屏 · Tab/↓进入蓝选 · Enter自动展开 · Esc关闭)"
                                    : " 项 · 空格上屏首项 · Tab/↓进入蓝选 · Enter正常提交 · Esc关闭)"));
    alg_widget_set_text(header, hdr.c_str());
}

void IntelliSenseOverlay::update_footer_for_selection() {
    if (!footer || items.empty()) return;
    if (!keyboard_engaged || selected_index < 0 ||
        static_cast<size_t>(selected_index) >= items.size()) {
        const auto& first = items[0];
        std::string hint = top_is_exact_expand
            ? ("精准匹配「" + first.label + "」（空格直接上屏 · Tab/↓进入蓝选 · Enter自动展开）")
            : ("首项候选「" + first.label + "」（空格直接上屏 · Tab/↓进入蓝选 · Enter按正常语句提交）");
        alg_widget_set_text(footer, hint.c_str());
        alg_widget_invalidate(footer);
        return;
    }
    const auto& it = items[static_cast<size_t>(selected_index)];
    std::string info;
    if (!it.return_type.empty()) {
        info += "〈";
        info += it.return_type;
        info += "〉 ";
    }
    info += it.label;
    if (!it.detail.empty()) {
        info += " ";
        info += it.detail;
    }
    if (!it.kind_tag.empty()) {
        info += "   [";
        info += it.kind_tag;
        info += "]";
    }
    alg_widget_set_text(footer, info.c_str());
    alg_widget_invalidate(footer);
}

void IntelliSenseOverlay::select_index(int32_t idx) {
    if (items.empty() || !list) return;
    const int32_t n = static_cast<int32_t>(items.size());
    keyboard_engaged = true;
    selected_index = std::clamp(idx, 0, n - 1);
    syncing_selection = true;
    algui_list_view_set_selected(list, selected_index);
    algui_list_view_scroll_to_row(list, selected_index);
    syncing_selection = false;
    update_header_text();
    update_footer_for_selection();
    alg_widget_invalidate(box);
}

void IntelliSenseOverlay::move_selection(int32_t delta, bool wrap) {
    if (items.empty()) return;
    const int32_t n = static_cast<int32_t>(items.size());
    if (!keyboard_engaged || selected_index < 0) {
        select_index(delta >= 0 ? 0 : (wrap ? (n - 1) : 0));
        return;
    }
    int32_t next = selected_index + delta;
    if (wrap) {
        next %= n;
        if (next < 0) next += n;
    } else {
        next = std::clamp(next, 0, n - 1);
    }
    select_index(next);
}

bool IntelliSenseOverlay::owns_widget(alg_widget w) const {
    if (!w || !box) return false;
    return w == box || w == list || w == header || w == header_bar || w == footer || w == footer_bar;
}

void IntelliSenseOverlay::hide() {
    if (shadow_bg) {
        invalidate_overlay_shadow_on_parent(shadow_bg);
        alg_widget_set_visible(shadow_bg, 0);
    }
    if (box) alg_widget_set_visible(box, 0);
    target_editor = 0;
    items.clear();
    query_display_text.clear();
    selected_index = -1;
    keyboard_engaged = false;
    top_is_exact_expand = false;
}

bool IntelliSenseOverlay::is_visible() const {
    return box != 0 && alg_widget_is_visible(box) != 0 && !items.empty();
}

alg_rect IntelliSenseOverlay::bounds() const {
    return box ? alg_widget_get_bounds(box) : alg_rect{0, 0, 0, 0};
}

bool IntelliSenseOverlay::accept_selected() {
    if (!is_visible() || !keyboard_engaged || selected_index < 0 ||
        static_cast<size_t>(selected_index) >= items.size()) {
        return false;
    }
    apply_completion(static_cast<size_t>(selected_index));
    return true;
}

void IntelliSenseOverlay::apply_completion(size_t idx) {
    if (!target_editor || idx >= items.size()) { hide(); return; }
    applying = true;
    const auto it = items[idx];
    alg_widget ed = target_editor;
    const size_t s0 = std::min(replace_start, full_draft.size());
    const size_t s1 = std::min(replace_end, full_draft.size());
    std::string next = full_draft.substr(0, s0) + it.insert_text;
    const std::string_view suffix = std::string_view(full_draft).substr(s1);
    int32_t target_caret = static_cast<int32_t>(next.size());
    if (it.is_callable && !core::has_call_parenthesis(suffix)) {
        const bool has_params = !it.detail.empty() && it.detail != "()" &&
                                !it.detail.starts_with("() ") && it.detail != "无参数";
        std::string custom_parens;
        int32_t custom_caret_rel = -1;
        if (auto_fill_params && has_params && build_call_parens) {
            custom_parens = build_call_parens(ed, std::string_view(full_draft).substr(0, s0), it, custom_caret_rel);
        }
        if (!custom_parens.empty()) {
            const size_t base_pos = next.size();
            next += custom_parens;
            target_caret = (custom_caret_rel >= 0)
                ? static_cast<int32_t>(base_pos) + custom_caret_rel
                : static_cast<int32_t>(next.size());
        } else {
            int param_commas = 0;
            if (auto_fill_params && has_params) {
                const size_t lp = it.detail.find('(');
                const size_t rp = (lp != std::string::npos) ? it.detail.find(')', lp + 1) : std::string::npos;
                if (lp != std::string::npos && rp != std::string::npos && rp > lp + 1) {
                    const std::string_view inside(it.detail.data() + lp + 1, rp - lp - 1);
                    int depth = 0;
                    for (char ch : inside) {
                        if (ch == '(' || ch == '[') ++depth;
                        else if (ch == ')' || ch == ']') { if (depth > 0) --depth; }
                        else if (depth == 0 && ch == ',') ++param_commas;
                    }
                    if (param_commas > 5) param_commas = 5;
                }
            }
            next += " (";
            const int32_t first_slot_pos = static_cast<int32_t>(next.size());
            for (int c = 0; c < param_commas; ++c) next += ", ";
            next.push_back(')');
            // 有参数的命令把光标精准落到括号内首参数槽位 `命令 (|, )`；无参命令落到括号后 `命令 ()|`
            target_caret = has_params ? first_slot_pos : static_cast<int32_t>(next.size());
        }
    }
    next.append(suffix.data(), suffix.size());
    hide();
    algui_code_editor_set_active_text_ex(ed, next.c_str(), target_caret);
    applying = false;
    if (on_after_apply) on_after_apply(ed);
}

bool IntelliSenseOverlay::handle_key(int32_t key, int32_t shift, int32_t ctrl, int32_t alt) {
    if (!is_visible()) return false;
    if (ctrl || alt) return false;
    switch (key) {
        case ALG_KEY_DOWN:
            move_selection(1, true);
            return true;
        case ALG_KEY_UP:
            move_selection(-1, true);
            return true;
        case ALG_KEY_PAGE_DOWN:
            move_selection(6, false);
            return true;
        case ALG_KEY_PAGE_UP:
            move_selection(-6, false);
            return true;
        case ALG_KEY_SPACE: {
            if (shift || items.empty()) return false;
            const int32_t target = (keyboard_engaged && selected_index >= 0 &&
                                    static_cast<size_t>(selected_index) < items.size())
                ? selected_index : 0;
            apply_completion(static_cast<size_t>(target));
            return true;
        }
        case ALG_KEY_TAB:
            if (shift) {
                hide();
                return false;
            }
            if (!keyboard_engaged || selected_index < 0) {
                select_index(0);
            }
            return true;
        case ALG_KEY_ENTER:
            if (keyboard_engaged && selected_index >= 0) {
                return accept_selected();
            }
            // 未高亮选中候选时，按 Enter 关闭提示并执行正常回车（与原版一致）
            hide();
            return false;
        case ALG_KEY_ESCAPE:
            hide();
            return true;
        case ALG_KEY_LEFT:
        case ALG_KEY_RIGHT:
        case ALG_KEY_HOME:
        case ALG_KEY_END:
            hide();
            return false;
        default:
            return false;
    }
}

void IntelliSenseOverlay::update_for_draft(alg_window win,
                                           alg_widget editor,
                                           const eobjparse::Project& proj,
                                           const eobjparse::sections::Assembly* cur_asm,
                                           const core::SdkMetadataIndex* sdk,
                                           int32_t row,
                                           int32_t col,
                                           std::string_view draft,
                                           bool lt,
                                           bool force_anchor_fallback,
                                           bool manual_trigger,
                                           const std::vector<std::string_view>& extra_sources,
                                           int32_t explicit_caret_byte,
                                           bool show_all_on_cell_entry) {
    if (applying) return;
    if (!win || !editor) { hide(); return; }
    if (draft.empty() && !manual_trigger && !show_all_on_cell_entry) {
        hide();
        return;
    }

    LiveEditorContext ctx;
    detect_live_editor_context(editor, row, col, proj, cur_asm, ctx);
    if (ctx.suppress_completion) { hide(); return; }
    if (draft.empty() && !manual_trigger) {
        hide();
        return;
    }

    const int32_t live_caret = (explicit_caret_byte >= 0)
        ? explicit_caret_byte : algui_code_editor_active_caret_byte(editor);
    const size_t caret_byte = (live_caret >= 0 && static_cast<size_t>(live_caret) <= draft.size())
        ? static_cast<size_t>(live_caret) : draft.size();
    // 复合条件依赖光标前后的文本确定替换范围，不能按普通枚举整格替换。
    const bool compound_condition = ctx.role == core::CompletionCellRole::AttrValue &&
        eobjparse::sections::IsEnableCondition(ctx.attr_name) &&
        (draft.contains("且") || draft.contains("或") || draft.contains('(') || draft.contains("（"));
    const bool entry_browse = show_all_on_cell_entry && ctx.role != core::CompletionCellRole::Statement &&
                              !compound_condition;

    core::CompletionRequest req;
    req.project = &proj;
    req.assembly = cur_asm;
    req.handler = ctx.handler;
    req.sdk = sdk;
    req.line_utf8 = entry_browse ? std::string_view{} : draft;
    req.caret_byte = entry_browse ? 0u : caret_byte;
    req.role = ctx.role;
    req.max_items = 48;
    req.live_active_source = ctx.live_active_source;
    req.live_active_sub = ctx.live_active_sub;
    req.live_extra_sources = extra_sources;
    req.manual_trigger = manual_trigger || entry_browse;
    req.attr_target = ctx.attr_target;
    req.attr_name = ctx.attr_name;

    core::CompletionResult res = core::collect_ide_completions(req);
    if (res.items.empty()) { hide(); return; }

    const bool was_visible = is_visible();
    ensure_created(win);
    apply_theme(lt);
    target_editor = editor;
    full_draft = std::string(draft);
    replace_start = entry_browse ? 0u : res.replace_start;
    replace_end = entry_browse ? draft.size() : res.replace_end;
    context_label = res.context_label;
    query_display_text = res.query_display;
    items = std::move(res.items);
    keyboard_engaged = false;
    selected_index = -1;
    top_is_exact_expand = false;
    if (!entry_browse && !items.empty() && replace_start < replace_end && replace_end <= full_draft.size()) {
        const auto& top = items[0];
        if (core::is_exact_symbol_match(top.match_kind)) {
            const std::string_view raw_tok =
                std::string_view(full_draft).substr(replace_start, replace_end - replace_start);
            std::string_view qcore = raw_tok;
            if (ctx.role == core::CompletionCellRole::AttrName && !qcore.empty()) {
                if (qcore.front() == '@') qcore.remove_prefix(1);
                else if (qcore.starts_with("\xEF\xBC\xA0")) qcore.remove_prefix(3);
            } else if (!qcore.empty() && (qcore.front() == '#' || qcore.front() == '&')) {
                qcore.remove_prefix(1);
            }
            bool exp_py = false;
            if (!qcore.empty() && (qcore.front() == ';' || qcore.front() == ':')) {
                exp_py = true;
                qcore.remove_prefix(1);
            }
            if (!qcore.empty() &&
                (top.match_kind == core::SymbolMatchKind::Exact || exp_py || qcore.size() >= 2u)) {
                const std::string_view suf = std::string_view(full_draft).substr(replace_end);
                const bool has_paren = core::has_call_parenthesis(suf);
                std::string_view ins_trim = top.insert_text;
                while (!ins_trim.empty() && ins_trim.back() == ' ') ins_trim.remove_suffix(1);
                if (ins_trim != raw_tok || (top.is_callable && !has_paren)) {
                    top_is_exact_expand = true;
                }
            }
        }
    }

    algui::ListView lv(list);
    lv.clear_rows();
    for (const auto& it : items) {
        const char* row_cells[3] = {it.label.c_str(), it.detail.c_str(), it.kind_tag.c_str()};
        lv.add_row(row_cells, 3);
    }
    update_header_text();

    alg_rect caret{};
    if (!algui_code_editor_caret_rect(editor, &caret)) {
        if (!force_anchor_fallback) { hide(); return; }
        const alg_rect eb = alg_widget_get_bounds(editor);
        caret = {eb.x + 120.0f, eb.y + 136.0f, 1.0f, 18.0f};
    }
    const alg_size ws = alg_window_client_size(win);
    const float pw = std::min(560.0f, std::max(360.0f, ws.w - 24.0f));
    const float list_h = std::min(228.0f, static_cast<float>(items.size()) * 25.0f + 4.0f);
    const float ph = 24.0f + list_h + 34.0f + 2.0f;
    float px = std::clamp(caret.x, 8.0f, std::max(8.0f, ws.w - pw - 10.0f));
    float py = caret.y + caret.h + 4.0f;
    if (py + ph > ws.h - 28.0f) py = std::max(36.0f, caret.y - ph - 4.0f);

    const alg_rect br{px, py, pw, ph};
    if (shadow_bg) {
        if (was_visible) invalidate_overlay_shadow_on_parent(shadow_bg);
        const alg_rect sr{px - 18.0f, py - 10.0f, pw + 36.0f, ph + 30.0f};
        alg_widget_set_bounds(shadow_bg, &sr);
        if (!was_visible) {
            if (auto* sh = static_cast<OverlayShadowState*>(alg_widget_user_data(shadow_bg));
                sh && sh->magic == kOverlayShadowMagic) {
                alg_spring_snap(&sh->fade, 0.78f);
                alg_spring_set_target(&sh->fade, 1.0f);
                alg_widget_request_frame(shadow_bg, 16.0f);
            }
        }
        alg_widget_set_visible(shadow_bg, 1);
        alg_widget_invalidate(shadow_bg);
    }
    alg_widget_set_bounds(box, &br);
    algui_layout_apply(box);
    syncing_selection = true;
    algui_list_view_set_selected(list, -1);
    algui_list_view_scroll_to_row(list, 0);
    syncing_selection = false;
    update_footer_for_selection();
    alg_widget_set_visible(box, 1);
    alg_widget_invalidate(box);
}

} // namespace easycore_ide
