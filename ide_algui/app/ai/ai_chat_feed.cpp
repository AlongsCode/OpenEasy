#include "ai/ai_subsystem.hpp"

#include <algui/algui_extras.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <new>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace easycore_ide::ai {

namespace {

constexpr uint32_t kAiFeedMagic = 0x45434149u; // 'ECAI'

constexpr float kFeedPadX = 10.0f;
constexpr float kFeedPadY = 10.0f;
constexpr float kFeedGap = 8.0f;
constexpr float kBodyLineH = 18.0f;
constexpr float kReasonLineH = 16.0f;
constexpr float kThinkRowH = 22.0f;
constexpr float kGroupHdrH = 28.0f;

struct AiFeedWidgetState {
    uint32_t   magic = 0;
    IdeAiHost* host = nullptr;
};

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

void draw_copy_icon(alg_canvas* cv, const alg_rect& r, alg_color fg,
                    bool hovered, bool copied, alg_color ok_fg) {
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

bool is_step_entry(const FeedEntry& e) noexcept {
    return e.kind == FeedEntry::Kind::Tool ||
           (e.kind == FeedEntry::Kind::Assistant && e.text.empty());
}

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

float measure_feed_blocks(alg_canvas* cv,
                          alg_widget self,
                          const AiSubsystem& st,
                          float content_w,
                          std::chrono::steady_clock::time_point now_tp,
                          std::vector<DisplayBlock>& blocks) {
    blocks.clear();
    float total_h = kFeedPadY;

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

            total_h += blk.height + kFeedGap;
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
        total_h += blk.height + kFeedGap;
        blocks.push_back(std::move(blk));
        ++i;
    }

    return total_h;
}

void paint_step_group_block(alg_canvas* cv,
                            alg_widget self,
                            AiSubsystem& st,
                            const FeedPalette& pal,
                            const DisplayBlock& blk,
                            float x,
                            float y,
                            float content_w,
                            std::chrono::steady_clock::time_point now_tp) {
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

    if (!blk.expanded) return;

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

void paint_message_block(alg_canvas* cv,
                         alg_widget self,
                         AiSubsystem& st,
                         const FeedPalette& pal,
                         const DisplayBlock& blk,
                         float x,
                         float y,
                         float content_w) {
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
        return;
    }

    if (entry.kind == FeedEntry::Kind::Assistant) {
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
        return;
    }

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

int32_t handle_feed_pointer_down(alg_widget self,
                                 IdeAiHost& host,
                                 AiSubsystem& st,
                                 const alg_widget_event_info* info) {
    const alg_rect b = alg_widget_get_bounds(self);
    const float wx = b.x + info->x;
    const float wy = b.y + info->y;

    // 1) 点消息复制图标
    for (const auto& [rc, idx] : st.copy_hit_rects) {
        if (rect_contains(rc, wx, wy) && idx < st.feed.size()) {
            const auto& entry = st.feed[idx];
            const std::string payload = !entry.text.empty() ? entry.text : entry.reasoning;
            if (!payload.empty() && host.main_window()) {
                (void)alg_clipboard_set_text(host.main_window(), payload.c_str());
                st.copied_idx = static_cast<int>(idx);
                st.copied_at = std::chrono::steady_clock::now();
                ensure_poll_timer(host, st);
                host.show_toast("已复制到剪贴板", 0);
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

void paint_feed_canvas(alg_widget self,
                       IdeAiHost& host,
                       AiSubsystem& st,
                       alg_canvas* cv) {
    const bool lt = host.is_light_theme();
    if (!st.has_styled || st.styled_light != lt) {
        refresh_panel_theme(host);
    }
    const alg_rect b = alg_widget_get_bounds(self);
    const FeedPalette pal = make_feed_palette(lt);

    alg_canvas_fill_rect(cv, &b, pal.bg);
    st.copy_hit_rects.clear();
    st.think_hit_rects.clear();
    st.group_hit_rects.clear();
    if (b.w < 24.0f || b.h < 24.0f) return;

    const auto now_tp = std::chrono::steady_clock::now();
    if (st.copied_idx >= 0 &&
        std::chrono::duration_cast<std::chrono::milliseconds>(now_tp - st.copied_at).count() > 1500) {
        st.copied_idx = -1;
    }

    alg_canvas_push_clip_rect(cv, &b);

    const float content_w = std::max(80.0f, b.w - kFeedPadX * 2.0f - 8.0f);
    if (st.feed.empty() && !st.running) {
        st.content_h = 0.0f;
        st.max_scroll_y = 0.0f;
        st.scroll_y = 0.0f;
        st.sb_track_rect = {};
        st.sb_thumb_rect = {};
        alg_canvas_pop_clip(cv);
        return;
    }

    std::vector<DisplayBlock> blocks;
    float total_h = measure_feed_blocks(cv, self, st, content_w, now_tp, blocks);

    const bool last_is_live_group = !blocks.empty() && blocks.back().is_group && blocks.back().group_running;
    const bool show_status = st.running && !st.status_text.empty() && !last_is_live_group;
    if (show_status) total_h += 28.0f + kFeedGap;
    total_h += kFeedPadY;

    st.content_h = total_h;
    st.max_scroll_y = std::max(0.0f, total_h - b.h);
    if (st.auto_scroll) {
        st.scroll_y = st.max_scroll_y;
    } else {
        st.scroll_y = std::clamp(st.scroll_y, 0.0f, st.max_scroll_y);
    }

    float y = b.y + kFeedPadY - st.scroll_y;
    const float x = b.x + kFeedPadX;

    for (const auto& blk : blocks) {
        if (y + blk.height >= b.y - 4.0f && y <= b.y + b.h + 4.0f) {
            if (blk.is_group) {
                paint_step_group_block(cv, self, st, pal, blk, x, y, content_w, now_tp);
            } else {
                paint_message_block(cv, self, st, pal, blk, x, y, content_w);
            }
        }
        y += blk.height + kFeedGap;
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
    if (wst->magic != kAiFeedMagic || !wst->host) return 0;
    IdeAiHost& host = *wst->host;
    AiSubsystem* st_ptr = host.ai_subsystem();
    if (!st_ptr) return 0;
    AiSubsystem& st = *st_ptr;

    if (event == ALG_WE_WHEEL && info) {
        if (st.max_scroll_y <= 0.5f) return 0;
        const float step = 42.0f;
        st.scroll_y = std::clamp(st.scroll_y - info->delta * step, 0.0f, st.max_scroll_y);
        st.auto_scroll = (st.scroll_y >= st.max_scroll_y - 4.0f);
        alg_widget_invalidate(self);
        return 1;
    }
    if (event == ALG_WE_POINTER_DOWN && info) {
        return handle_feed_pointer_down(self, host, st, info);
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
        paint_feed_canvas(self, host, st, info->canvas);
        return 1;
    }

    return 0;
}

} // namespace

bool register_chat_feed_class(alg_engine engine) {
    if (!engine) return false;
    alg_widget_class feed_cls{};
    feed_cls.struct_size = sizeof(feed_cls);
    feed_cls.class_name_utf8 = "easycore.ai_chat_feed";
    feed_cls.user_data_size = static_cast<uint32_t>(sizeof(AiFeedWidgetState));
    feed_cls.flags = ALG_WCF_INTERACTIVE;
    feed_cls.cursor = ALG_CURSOR_ARROW;
    feed_cls.proc = &ai_feed_proc;
    return alg_widget_class_register(engine, &feed_cls) != 0;
}

void attach_chat_feed_host(alg_widget feed_view, IdeAiHost* host) {
    if (!feed_view) return;
    if (auto* fst = static_cast<AiFeedWidgetState*>(alg_widget_user_data(feed_view))) {
        fst->host = host;
    }
}

} // namespace easycore_ide::ai
