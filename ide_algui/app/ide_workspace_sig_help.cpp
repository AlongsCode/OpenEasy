#include "ide_workspace.h"

#include <algorithm>
#include <cmath>
#include <new>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide {

// 实时参数签名提示浮层（Signature Help Overlay）

std::string format_signature_help_desc(const core::SignatureHelpResult& sig, bool& out_warn) {
    out_warn = false;
    const int32_t nparams = static_cast<int32_t>(sig.params.size());
    const int32_t eff_active = (sig.variadic && nparams > 0)
        ? std::min(sig.active_param, nparams - 1) : sig.active_param;
    std::string desc;
    if (nparams == 0) {
        desc = "无参数调用";
    } else if (eff_active >= 0 && eff_active < nparams) {
        const auto& ap = sig.params[static_cast<size_t>(eff_active)];
        desc = "参数 " + std::to_string(sig.active_param + 1) + "/" + std::to_string(nparams) +
               " · " + ap.name;
        if (!ap.type_name.empty()) desc += " (" + ap.type_name + ")";
        if (!ap.flags.empty()) desc += " [" + ap.flags + "]";
        if (!ap.remark.empty()) desc += " — " + ap.remark;
    } else {
        desc = "当前为第 " + std::to_string(sig.active_param + 1) +
               " 个实参（声明共 " + std::to_string(nparams) + " 个参数）";
        out_warn = true;
    }
    if (!sig.english.empty()) {
        desc += "   · " + sig.english;
    }
    if (!sig.kind_tag.empty()) {
        desc += "   [" + sig.kind_tag + "]";
    }
    return desc;
}

int32_t ALG_CALL signature_tip_proc(alg_widget self, int32_t event,
                                    const alg_widget_event_info* info, void*) {
    void* raw = alg_widget_user_data(self);
    if (!raw) return 0;
    if (event == ALG_WE_INIT) {
        auto* st = new (raw) SignatureTipState();
        st->magic = kSignatureTipMagic;
        alg_spring_init(&st->fade, 1.0f, 0.12f, 1.0f);
        alg_spring_init(&st->pill_x, 0.0f, 0.16f, 0.96f);
        alg_spring_init(&st->pill_w, 0.0f, 0.16f, 0.96f);
        return 1;
    }
    auto* st = static_cast<SignatureTipState*>(raw);
    if (event == ALG_WE_DESTROY) {
        st->~SignatureTipState();
        return 0;
    }
    if (st->magic != kSignatureTipMagic) return 0;
    if (event == ALG_WE_TICK) {
        const float dt = (info && info->delta > 0.0f) ? std::clamp(info->delta, 1.0f, 50.0f) : 16.0f;
        const int32_t a1 = alg_spring_step(&st->fade, dt);
        const int32_t a2 = alg_spring_step(&st->pill_x, dt);
        const int32_t a3 = alg_spring_step(&st->pill_w, dt);
        invalidate_overlay_shadow_on_parent(self);
        return (a1 || a2 || a3) ? 1 : 0;
    }
    if (event != ALG_WE_PAINT || !info || !info->canvas || !st->sig.active) return 0;

    alg_canvas* cv = info->canvas;
    const alg_rect b = alg_widget_get_bounds(self);
    const bool lt = st->light_theme;
    const auto& sig = st->sig;
    const float alpha = std::clamp(st->fade.value, 0.0f, 1.0f);
    const float lift_y = std::clamp((1.0f - alpha) / 0.22f * 2.5f, 0.0f, 3.0f);
    const bool use_fade_layer = (alpha < 0.995f);

    const alg_color bg      = lt ? alg_color{252, 252, 255, 255} : alg_color{39, 40, 48, 255};
    const alg_color border  = lt ? alg_color{168, 172, 198, 255} : alg_color{98, 104, 128, 255};
    const alg_color accent  = lt ? alg_color{86, 73, 176, 255}   : alg_color{148, 134, 240, 255};
    const alg_color ink     = lt ? alg_color{24, 26, 36, 255}    : alg_color{240, 242, 248, 255};
    const alg_color muted   = lt ? alg_color{96, 102, 120, 255}  : alg_color{172, 178, 194, 255};
    const alg_color ret_fg  = lt ? alg_color{22, 124, 138, 255}  : alg_color{78, 206, 180, 255};
    const alg_color act_bg  = lt ? alg_color{232, 224, 255, 255} : alg_color{68, 56, 128, 255};
    const alg_color act_bd  = lt ? alg_color{124, 100, 214, 255} : alg_color{156, 140, 246, 255};
    const alg_color act_fg  = lt ? alg_color{76, 44, 172, 255}   : alg_color{255, 234, 150, 255};
    const alg_color warn_fg = lt ? alg_color{176, 98, 0, 255}    : alg_color{248, 198, 104, 255};

    // 柔和悬浮投影
    const alg_rect sh_box{b.x, b.y + lift_y, b.w, b.h};
    const uint8_t sh_a = static_cast<uint8_t>(std::lround(
        std::clamp((lt ? 40.0f : 108.0f) * alpha, 0.0f, 255.0f)));
    if (sh_a > 2u) {
        alg_canvas_draw_round_rect_shadow(cv, &sh_box, 6.0f, 0.0f, 5.0f, 12.0f, 0.0f,
                                          alg_color{0, 0, 0, sh_a});
    }

    if (lift_y > 0.01f) alg_canvas_push_translation(cv, 0.0f, lift_y);
    if (use_fade_layer) alg_canvas_push_opacity(cv, alpha, &b);

    // 卡片底色、外描边与左侧紫色引导条
    alg_canvas_fill_round_rect(cv, &b, 6.0f, bg);
    alg_canvas_stroke_round_rect(cv, &b, 6.0f, border, 1.0f);
    const alg_rect bar{b.x + 4.0f, b.y + 6.0f, 3.0f, std::max(8.0f, b.h - 12.0f)};
    alg_canvas_fill_round_rect(cv, &bar, 1.5f, accent);

    const alg_rect inner{b.x + 12.0f, b.y + 4.0f, std::max(0.0f, b.w - 20.0f), std::max(0.0f, b.h - 8.0f)};
    alg_canvas_push_clip_rect(cv, &inner);

    // 第 1 行：〈返回类型〉 命令名 (参数1, 【当前参数】, 参数3)   [来源]
    float x = inner.x;
    const float y1 = b.y + 6.0f;
    const float h1 = 22.0f;
    const float max_x = inner.x + inner.w;

    auto draw_seg = [&](const std::string& txt, alg_color fg, int32_t weight) {
        if (txt.empty() || x >= max_x) return;
        const alg_size ms = alg_canvas_measure_text(cv, self, txt.c_str(), 0.0f);
        const float w = std::max(2.0f, ms.w + (weight >= 600 ? 2.0f : 0.5f));
        const alg_rect r{x, y1, std::min(w + 2.0f, max_x - x), h1};
        if (weight >= 600) {
            alg_canvas_draw_text_weighted(cv, self, txt.c_str(), &r, fg, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, weight);
        } else {
            alg_canvas_draw_text(cv, self, txt.c_str(), &r, fg, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
        }
        x += w;
    };

    if (!sig.return_type.empty()) {
        draw_seg("〈" + sig.return_type + "〉 ", ret_fg, 400);
    }
    draw_seg(sig.callee_name, ink, 700);
    draw_seg(" (", muted, 400);

    const int32_t nparams = static_cast<int32_t>(sig.params.size());
    const int32_t eff_active = (sig.variadic && nparams > 0)
        ? std::min(sig.active_param, nparams - 1) : sig.active_param;

    if (nparams == 0) {
        draw_seg("无参数", muted, 400);
    } else {
        struct ParamSpan {
            std::string text;
            float       x0 = 0.0f;
            float       w = 0.0f;
            bool        active = false;
        };
        std::vector<ParamSpan> spans;
        spans.reserve(static_cast<size_t>(nparams));
        const float comma_w = std::max(2.0f, alg_canvas_measure_text(cv, self, ", ", 0.0f).w + 0.5f);
        float px_cur = x;
        float goal_x = 0.0f;
        float goal_w = 0.0f;
        bool has_active_pill = false;

        for (int32_t i = 0; i < nparams; ++i) {
            if (i > 0) px_cur += comma_w;
            const auto& p = sig.params[static_cast<size_t>(i)];
            std::string ptxt;
            const bool add_opt_brackets = p.optional && (p.flags.find("可空") == std::string::npos);
            if (add_opt_brackets) ptxt += "[";
            if (!p.flags.empty()) { ptxt += p.flags; ptxt += " "; }
            ptxt += p.name;
            if (!p.type_name.empty()) { ptxt += ": "; ptxt += p.type_name; }
            if (add_opt_brackets) ptxt += "]";

            if (i == eff_active) {
                const std::string marked = "【" + ptxt + "】";
                const alg_size ms = alg_canvas_measure_text(cv, self, marked.c_str(), 0.0f);
                const float pw = ms.w + 8.0f;
                spans.push_back(ParamSpan{marked, px_cur, pw, true});
                goal_x = (px_cur - 1.0f) - b.x;
                goal_w = pw;
                has_active_pill = true;
                px_cur += pw + 3.0f;
            } else {
                const alg_size ms = alg_canvas_measure_text(cv, self, ptxt.c_str(), 0.0f);
                const float pw = std::max(2.0f, ms.w + 0.5f);
                spans.push_back(ParamSpan{std::move(ptxt), px_cur, pw, false});
                px_cur += pw;
            }
        }

        // 逗号切换形参时，活动参数胶囊通过阻尼弹簧平滑横向滑移
        if (has_active_pill) {
            if (!st->pill_initialized || st->last_callee != sig.callee_name) {
                alg_spring_snap(&st->pill_x, goal_x);
                alg_spring_snap(&st->pill_w, goal_w);
                st->pill_initialized = true;
                st->last_callee = sig.callee_name;
                st->last_active_param = eff_active;
                st->target_pill_x = goal_x;
                st->target_pill_w = goal_w;
            } else if (st->last_active_param != eff_active ||
                       std::fabs(st->target_pill_x - goal_x) > 0.5f ||
                       std::fabs(st->target_pill_w - goal_w) > 0.5f) {
                alg_spring_set_target(&st->pill_x, goal_x);
                alg_spring_set_target(&st->pill_w, goal_w);
                st->last_active_param = eff_active;
                st->target_pill_x = goal_x;
                st->target_pill_w = goal_w;
                alg_widget_request_frame(self, 16.0f);
            }
            const float draw_px = b.x + st->pill_x.value;
            const float draw_pw = std::min(std::max(0.0f, st->pill_w.value), std::max(0.0f, max_x - draw_px));
            if (draw_pw > 2.0f) {
                const alg_rect pill{draw_px, y1 + 1.5f, draw_pw, h1 - 3.0f};
                alg_canvas_fill_round_rect(cv, &pill, 4.0f, act_bg);
                alg_canvas_stroke_round_rect(cv, &pill, 4.0f, act_bd, 1.0f);
            }
        }

        for (int32_t i = 0; i < nparams; ++i) {
            if (i > 0) draw_seg(", ", muted, 400);
            const auto& sp = spans[static_cast<size_t>(i)];
            if (sp.active) {
                const float pill_w_clamped = std::min(sp.w, std::max(0.0f, max_x - x));
                const alg_rect tr{x + 2.0f, y1, std::max(0.0f, pill_w_clamped - 4.0f), h1};
                if (tr.w > 1.0f) {
                    alg_canvas_draw_text_weighted(cv, self, sp.text.c_str(), &tr, act_fg,
                                                  ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 700);
                }
                x += sp.w + 3.0f;
            } else {
                draw_seg(sp.text, muted, 400);
            }
        }
    }
    if (sig.variadic) draw_seg(", ...", muted, 400);
    draw_seg(")", muted, 400);

    // 第 2 行起：当前活动参数说明 + 来源标签（自动软换行，避免右侧截断半个字符）
    const float y2 = b.y + 30.0f;
    const float line_h2 = 17.5f;
    const alg_color desc_fg = st->desc_warn ? warn_fg : muted;
    if (!st->desc_lines.empty()) {
        float dy = y2;
        for (const auto& dl : st->desc_lines) {
            const alg_rect r2{inner.x, dy, inner.w, line_h2};
            alg_canvas_draw_text_sized(cv, self, dl.c_str(), &r2, desc_fg,
                                       ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.0f);
            dy += line_h2;
        }
    } else {
        bool fallback_warn = false;
        const std::string desc = format_signature_help_desc(sig, fallback_warn);
        const alg_rect r2{inner.x, y2, inner.w, line_h2};
        alg_canvas_draw_text_sized(cv, self, desc.c_str(), &r2, fallback_warn ? warn_fg : muted,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.0f);
    }

    alg_canvas_pop_clip(cv);
    if (use_fade_layer) alg_canvas_pop_layer(cv);
    if (lift_y > 0.01f) alg_canvas_pop_translation(cv);
    return 1;
}

void SignatureHelpOverlay::ensure_created(alg_window win) {
    if (widget || !win) return;
    alg_widget root = alg_window_root(win);
    const alg_rect zero{0, 0, 0, 0};
    widget = alg_widget_create_ex(root, "easycore.sig_tip", &zero);
    alg_widget_set_visible(widget, 0);
    alg_widget_set_focusable(widget, 0);
    alg_widget_set_font_size(widget, 12.0f);
}

void SignatureHelpOverlay::sync_font(const std::string& family, float size_pt) {
    if (!widget) return;
    if (!family.empty()) alg_widget_set_font_family(widget, family.c_str());
    alg_widget_set_font_size(widget, std::clamp(size_pt, 11.0f, 18.0f));
    alg_widget_invalidate(widget);
}

void SignatureHelpOverlay::apply_theme(bool lt) {
    light_theme = lt;
    if (!widget) return;
    if (auto* st = static_cast<SignatureTipState*>(alg_widget_user_data(widget))) {
        st->light_theme = lt;
    }
    alg_widget_invalidate(widget);
}

void SignatureHelpOverlay::hide() {
    if (widget) {
        invalidate_overlay_shadow_on_parent(widget);
        alg_widget_set_visible(widget, 0);
    }
    target_editor = 0;
    state = {};
}

bool SignatureHelpOverlay::is_visible() const {
    return widget != 0 && alg_widget_is_visible(widget) != 0 && state.active;
}

alg_rect SignatureHelpOverlay::bounds() const {
    return widget ? alg_widget_get_bounds(widget) : alg_rect{};
}

void SignatureHelpOverlay::update_for_draft(alg_window win,
                                            alg_widget editor,
                                            const eobjparse::Project& proj,
                                            const eobjparse::sections::Assembly* cur_asm,
                                            const core::SdkMetadataIndex* sdk,
                                            int32_t row,
                                            int32_t col,
                                            std::string_view draft,
                                            bool lt,
                                            bool force_anchor_fallback,
                                            const std::vector<std::string_view>& extra_sources,
                                            int32_t explicit_caret_byte,
                                            const IntelliSenseOverlay* is_overlay) {
    if (!win || !editor || draft.empty()) { hide(); return; }

    LiveEditorContext ctx;
    detect_live_editor_context(editor, row, col, proj, cur_asm, ctx);
    if (ctx.suppress_completion || ctx.role != core::CompletionCellRole::Statement) {
        hide();
        return;
    }

    const int32_t live_caret = (explicit_caret_byte >= 0)
        ? explicit_caret_byte : algui_code_editor_active_caret_byte(editor);
    const size_t caret_byte = (live_caret >= 0 && static_cast<size_t>(live_caret) <= draft.size())
        ? static_cast<size_t>(live_caret) : draft.size();

    core::CompletionRequest req;
    req.project = &proj;
    req.assembly = cur_asm;
    req.handler = ctx.handler;
    req.sdk = sdk;
    req.line_utf8 = draft;
    req.caret_byte = caret_byte;
    req.role = core::CompletionCellRole::Statement;
    req.live_active_source = ctx.live_active_source;
    req.live_active_sub = ctx.live_active_sub;
    req.live_extra_sources = extra_sources;

    core::SignatureHelpResult res = core::resolve_signature_help(req);
    if (!res.active) { hide(); return; }

    const bool was_visible = is_visible();
    ensure_created(win);
    light_theme = lt;
    target_editor = editor;
    state = res;
    if (auto* st = static_cast<SignatureTipState*>(alg_widget_user_data(widget))) {
        st->sig = state;
        st->light_theme = lt;
        if (!was_visible) {
            alg_spring_snap(&st->fade, 0.78f);
            alg_spring_set_target(&st->fade, 1.0f);
            st->pill_initialized = false;
            alg_widget_request_frame(widget, 16.0f);
        }
    }

    alg_rect caret{};
    if (!algui_code_editor_caret_rect(editor, &caret)) {
        if (!force_anchor_fallback) { hide(); return; }
        const alg_rect eb = alg_widget_get_bounds(editor);
        caret = {eb.x + 120.0f, eb.y + 136.0f, 1.0f, 18.0f};
    }

    // 估算签名行与说明行所需宽度（说明行自动 1~2 行软换行，既不截断半字又不遮挡上方代码）
    size_t approx_chars = state.callee_name.size() + state.return_type.size() + 12;
    for (const auto& p : state.params) {
        approx_chars += p.name.size() + p.type_name.size() + p.flags.size() + 6;
    }
    bool desc_warn = false;
    const std::string desc_full = format_signature_help_desc(state, desc_warn);
    const float sig_line_w = static_cast<float>(approx_chars) * 6.8f + 72.0f;
    const float desc_one_w = alg_window_measure_text(win, widget, desc_full.c_str(), 0.0f).w * 0.94f + 36.0f;
    const alg_size ws = alg_window_client_size(win);
    const float top_limit = 36.0f;
    const float bot_limit = std::max(top_limit + 60.0f, ws.h - 28.0f);
    const float max_w = std::max(340.0f, std::min(680.0f, ws.w - 24.0f));
    float pw = std::clamp(std::max(sig_line_w, std::min(desc_one_w, 560.0f)), 340.0f, max_w);

    auto layout_for_width = [&](float w, std::vector<std::string>& out_lines) -> float {
        const float inner_w = std::max(120.0f, w - 24.0f);
        out_lines = wrap_hover_text_lines(win, widget, desc_full, inner_w, 2);
        if (out_lines.empty()) out_lines.push_back(desc_full);
        return 34.0f + static_cast<float>(out_lines.size()) * 17.5f + 6.0f;
    };

    std::vector<std::string> wrapped_desc;
    float ph = layout_for_width(pw, wrapped_desc);

    // 位置布局策略（参考 VS / VS Code）：
    // 1) 无补全浮窗时优先放在当前行正下方，绝不遮挡上方已写代码；仅底部空间不足时翻转到上方。
    // 2) 下方存在补全浮窗时，优先停靠在补全浮窗右侧（必要时温和收窄并换行）或左侧，其次才翻到上方。
    float px = std::clamp(caret.x - 16.0f, 8.0f, std::max(8.0f, ws.w - pw - 10.0f));
    float py = caret.y + caret.h + 4.0f;
    const bool has_is = (is_overlay && is_overlay->is_visible());
    if (has_is) {
        const alg_rect ib = is_overlay->bounds();
        const bool is_below_caret = (ib.y >= caret.y + caret.h - 4.0f);
        const float right_x = ib.x + ib.w + 6.0f;
        const float avail_right = ws.w - 8.0f - right_x;
        const float avail_left = ib.x - 14.0f;
        if (is_below_caret) {
            if (avail_right >= 300.0f) {
                const float side_w = std::min(pw, avail_right);
                if (side_w < pw) {
                    pw = side_w;
                    ph = layout_for_width(pw, wrapped_desc);
                }
                px = right_x;
                py = std::clamp(ib.y, top_limit, std::max(top_limit, bot_limit - ph));
            } else if (avail_left >= 300.0f) {
                const float side_w = std::min(pw, avail_left);
                if (side_w < pw) {
                    pw = side_w;
                    ph = layout_for_width(pw, wrapped_desc);
                }
                px = std::max(8.0f, ib.x - pw - 6.0f);
                py = std::clamp(ib.y, top_limit, std::max(top_limit, bot_limit - ph));
            } else if (caret.y - ph - 6.0f >= top_limit) {
                py = caret.y - ph - 6.0f;
            } else {
                py = std::min(bot_limit - ph, ib.y + ib.h + 4.0f);
            }
        } else {
            // 补全浮窗因贴底已翻到光标上方：优先把签名放光标下方；若下方也不足则放补全右侧/左侧
            if (py + ph > bot_limit) {
                if (avail_right >= 300.0f) {
                    const float side_w = std::min(pw, avail_right);
                    if (side_w < pw) {
                        pw = side_w;
                        ph = layout_for_width(pw, wrapped_desc);
                    }
                    px = right_x;
                    py = std::clamp(ib.y + ib.h - ph, top_limit, std::max(top_limit, bot_limit - ph));
                } else if (avail_left >= 300.0f) {
                    const float side_w = std::min(pw, avail_left);
                    if (side_w < pw) {
                        pw = side_w;
                        ph = layout_for_width(pw, wrapped_desc);
                    }
                    px = std::max(8.0f, ib.x - pw - 6.0f);
                    py = std::clamp(ib.y + ib.h - ph, top_limit, std::max(top_limit, bot_limit - ph));
                } else if (ib.y - ph - 4.0f >= top_limit) {
                    py = ib.y - ph - 4.0f;
                }
            }
        }
    } else if (py + ph > bot_limit && caret.y - ph - 6.0f >= top_limit) {
        py = caret.y - ph - 6.0f;
    }
    px = std::clamp(px, 8.0f, std::max(8.0f, ws.w - pw - 8.0f));
    py = std::clamp(py, top_limit, std::max(top_limit, bot_limit - ph));

    if (auto* st = static_cast<SignatureTipState*>(alg_widget_user_data(widget))) {
        st->desc_lines = std::move(wrapped_desc);
        st->desc_warn = desc_warn;
    }

    if (was_visible) invalidate_overlay_shadow_on_parent(widget);
    const alg_rect br{px, py, pw, ph};
    alg_widget_set_bounds(widget, &br);
    alg_widget_set_visible(widget, 1);
    invalidate_overlay_shadow_on_parent(widget);
}

} // namespace easycore_ide
