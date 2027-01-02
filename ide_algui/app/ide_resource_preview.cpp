#include "ide_resource_preview.hpp"
#include "dialogs_assets.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <memory>
#include <new>
#include <string>
#include <vector>

namespace easycore_ide {

namespace {

constexpr uint32_t kResCardMagic = 0x52505643u;  // 'RPVC'
constexpr uint32_t kResStripMagic = 0x52505653u; // 'RPVS'
constexpr size_t   kMaxThumbDecodeBytes = 16u * 1024u * 1024u;
constexpr size_t   kMaxThumbCacheEntries = 12u;
constexpr float    kHoverPollIdleMs = 100.0f;
constexpr float    kHoverPollActiveMs = 50.0f;
constexpr float    kHoverInitialDelayMs = 220.0f;
constexpr float    kHoverReshowDelayMs = 60.0f;
constexpr float    kStripVisibleHeight = 104.0f;

uint64_t quick_payload_fingerprint(std::span<const uint8_t> s) noexcept {
    uint64_t h = 14695981039346656037ull ^ static_cast<uint64_t>(s.size());
    auto mix = [&](const uint8_t* p, size_t n) {
        for (size_t i = 0; i < n; ++i) {
            h ^= static_cast<uint64_t>(p[i]);
            h *= 1099511628211ull;
        }
    };
    if (s.size() <= 128u) {
        mix(s.data(), s.size());
    } else {
        mix(s.data(), 64u);
        mix(s.data() + (s.size() - 64u), 64u);
    }
    return h;
}

bool is_widget_chain_visible(alg_widget w) noexcept {
    if (!w) return false;
    for (alg_widget cur = w; cur != 0; cur = alg_widget_parent(cur)) {
        if (alg_widget_is_visible(cur) == 0) return false;
    }
    return true;
}

bool rect_contains(const alg_rect& r, float x, float y) noexcept {
    return r.w > 0.0f && r.h > 0.0f &&
           x >= r.x && x <= r.x + r.w &&
           y >= r.y && y <= r.y + r.h;
}

struct CachedPreviewItem {
    uint32_t               res_id = 0;
    size_t                 size_bytes = 0;
    uint64_t               fingerprint = 0;
    ResourcePayloadSummary summary;
    alg_image              image = 0;
    bool                   decode_tried = false;
};

struct ResourcePreviewController {
    IdeApp*   app = nullptr;
    alg_widget hover_card = 0;
    alg_widget strip_widget = 0;

    // 悬停状态
    int32_t   hover_node_id = -1;
    int32_t   shown_node_id = -1;
    uint32_t  shown_res_id = 0;
    float     hover_ms = 0.0f;
    float     left_ms = 1.0e6f;
    bool      card_visible = false;
    ResourcePayloadSummary hover_summary;
    alg_image              hover_image = 0; // 借用 cache 中句柄

    // 左侧底部预览条状态（单击选中资源时展示）
    bool                   strip_visible = false;
    uint32_t               strip_res_id = 0;
    ResourcePayloadSummary strip_summary;
    alg_image              strip_image = 0; // 借用 cache 中句柄
    alg_rect               strip_btn_action{};
    alg_rect               strip_btn_close{};
    int32_t                strip_hover_btn = 0; // 0=无, 1=属性/试听, 2=关闭

    std::deque<CachedPreviewItem> cache;

    void destroy_cache() {
        for (auto& item : cache) {
            if (item.image) {
                alg_image_destroy(item.image);
                item.image = 0;
            }
        }
        cache.clear();
        hover_image = 0;
        strip_image = 0;
    }

    ~ResourcePreviewController() {
        destroy_cache();
    }

    void decode_image_if_needed(CachedPreviewItem& item, std::span<const uint8_t> payload, bool want_decode) {
        if (!want_decode || item.decode_tried ||
            item.summary.category != ResourcePayloadCategory::Image ||
            !app || !app->engine || payload.empty() || payload.size() > kMaxThumbDecodeBytes) {
            return;
        }
        item.decode_tried = true;
        item.image = alg_image_load_memory(app->engine, payload.data(), payload.size());
        if (item.image) {
            const alg_size isz = alg_image_size(item.image);
            if (item.summary.image_width <= 0 && isz.w > 0.0f) {
                item.summary.image_width = static_cast<int32_t>(std::lround(isz.w));
            }
            if (item.summary.image_height <= 0 && isz.h > 0.0f) {
                item.summary.image_height = static_cast<int32_t>(std::lround(isz.h));
            }
        }
    }

    const eobjparse::sections::ResourceConstant* find_project_res(
        uint32_t res_id, std::span<const uint8_t>& out_payload) const {
        if (!app || res_id == 0u) return nullptr;
        for (const auto& c : app->project_doc.raw.resource.constants) {
            if (c.hidden || c.id != res_id) continue;
            if (c.kind != edk::ids::ResourceKind::Picture &&
                c.kind != edk::ids::ResourceKind::Sound) {
                continue;
            }
            out_payload = core::binary_resource_payload_span(c);
            return &c;
        }
        return nullptr;
    }

    CachedPreviewItem* fetch_or_decode(uint32_t res_id, bool want_image_decode) {
        std::span<const uint8_t> payload;
        const auto* found = find_project_res(res_id, payload);
        if (!found) return nullptr;

        const uint64_t fp = quick_payload_fingerprint(payload);
        for (auto& entry : cache) {
            if (entry.res_id == res_id && entry.size_bytes == payload.size() && entry.fingerprint == fp) {
                entry.summary.name = found->name;
                entry.summary.remark = found->remark;
                entry.summary.is_public = eobjparse::sections::IsConstantPublic(found->type);
                decode_image_if_needed(entry, payload, want_image_decode);
                return &entry;
            }
        }

        CachedPreviewItem item;
        item.res_id = res_id;
        item.size_bytes = payload.size();
        item.fingerprint = fp;
        item.summary = inspect_binary_resource_payload(
            found->id, found->name, found->kind,
            eobjparse::sections::IsConstantPublic(found->type), found->remark, payload);
        decode_image_if_needed(item, payload, want_image_decode);

        while (cache.size() >= kMaxThumbCacheEntries) {
            auto& victim = cache.front();
            if (victim.image) {
                if (hover_image == victim.image) hover_image = 0;
                if (strip_image == victim.image) strip_image = 0;
                alg_image_destroy(victim.image);
            }
            cache.pop_front();
        }
        cache.push_back(std::move(item));
        return &cache.back();
    }
};

struct ResCardWidgetState {
    uint32_t                                 magic = 0;
    std::weak_ptr<ResourcePreviewController> ctrl;
};

struct ResStripWidgetState {
    uint32_t                                 magic = 0;
    std::weak_ptr<ResourcePreviewController> ctrl;
};

std::shared_ptr<ResourcePreviewController> get_controller(const IdeApp& app) noexcept {
    if (!app.res_preview_state) return {};
    return std::static_pointer_cast<ResourcePreviewController>(app.res_preview_state);
}

struct CategoryAccent {
    alg_color   badge_bg;
    alg_color   badge_bd;
    alg_color   badge_fg;
    const char* glyph;
};

CategoryAccent category_accent(ResourcePayloadCategory cat, bool lt) noexcept {
    switch (cat) {
        case ResourcePayloadCategory::Image:
            return lt ? CategoryAccent{{232, 245, 236, 255}, {46, 152, 88, 255}, {24, 118, 62, 255}, "图"}
                      : CategoryAccent{{28, 64, 44, 255}, {76, 198, 126, 255}, {158, 238, 190, 255}, "图"};
        case ResourcePayloadCategory::Audio:
            return lt ? CategoryAccent{{232, 240, 255, 255}, {62, 122, 224, 255}, {34, 88, 186, 255}, "音"}
                      : CategoryAccent{{32, 54, 92, 255}, {102, 166, 248, 255}, {178, 214, 255, 255}, "音"};
        case ResourcePayloadCategory::Text:
            return lt ? CategoryAccent{{242, 236, 255, 255}, {122, 86, 222, 255}, {84, 52, 182, 255}, "文"}
                      : CategoryAccent{{54, 42, 88, 255}, {156, 134, 246, 255}, {214, 200, 255, 255}, "文"};
        case ResourcePayloadCategory::Binary:
            return lt ? CategoryAccent{{255, 243, 224, 255}, {212, 132, 28, 255}, {154, 84, 8, 255}, "BIN"}
                      : CategoryAccent{{76, 54, 24, 255}, {236, 170, 62, 255}, {255, 218, 146, 255}, "BIN"};
        case ResourcePayloadCategory::Empty:
        default:
            return lt ? CategoryAccent{{238, 240, 246, 255}, {168, 174, 192, 255}, {102, 108, 126, 255}, "空"}
                      : CategoryAccent{{52, 54, 62, 255}, {106, 110, 126, 255}, {174, 178, 194, 255}, "空"};
    }
}

void draw_checkerboard_thumb(alg_canvas* cv, const alg_rect& box, alg_image img, bool lt) {
    const alg_color c1 = lt ? alg_color{236, 238, 244, 255} : alg_color{46, 48, 56, 255};
    const alg_color c2 = lt ? alg_color{220, 223, 232, 255} : alg_color{56, 58, 68, 255};
    const alg_color bd = lt ? alg_color{198, 202, 216, 255} : alg_color{76, 80, 94, 255};

    alg_canvas_fill_round_rect(cv, &box, 5.0f, c1);
    alg_canvas_push_clip_rect(cv, &box);
    constexpr float kTile = 8.0f;
    const int cols = static_cast<int>(std::ceil(box.w / kTile));
    const int rows = static_cast<int>(std::ceil(box.h / kTile));
    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            if (((r + c) & 1) == 0) continue;
            const alg_rect cell{box.x + static_cast<float>(c) * kTile,
                                box.y + static_cast<float>(r) * kTile, kTile, kTile};
            alg_canvas_fill_rect(cv, &cell, c2);
        }
    }
    if (img) {
        const alg_size sz = alg_image_size(img);
        if (sz.w > 0.0f && sz.h > 0.0f) {
            const float avail_w = std::max(8.0f, box.w - 8.0f);
            const float avail_h = std::max(8.0f, box.h - 8.0f);
            const float fit = std::min(avail_w / sz.w, avail_h / sz.h);
            const float scale = (fit > 2.0f) ? 2.0f : fit;
            const float dw = std::max(1.0f, std::floor(sz.w * scale));
            const float dh = std::max(1.0f, std::floor(sz.h * scale));
            const alg_rect dst{std::floor(box.x + (box.w - dw) * 0.5f),
                               std::floor(box.y + (box.h - dh) * 0.5f), dw, dh};
            alg_canvas_draw_image(cv, img, &dst, 255u);
        }
    }
    alg_canvas_pop_clip(cv);
    alg_canvas_stroke_round_rect(cv, &box, 5.0f, bd, 1.0f);
}

void draw_category_emblem(alg_canvas* cv, alg_widget owner, const alg_rect& box,
                          const ResourcePayloadSummary& s, bool lt) {
    const CategoryAccent acc = category_accent(s.category, lt);
    alg_canvas_fill_round_rect(cv, &box, 5.0f, acc.badge_bg);
    alg_canvas_stroke_round_rect(cv, &box, 5.0f, acc.badge_bd, 1.0f);
    const alg_rect top_r{box.x + 2.0f, box.y + 8.0f, std::max(8.0f, box.w - 4.0f), box.h * 0.48f};
    alg_canvas_draw_text_sized(cv, owner, acc.glyph, &top_r, acc.badge_fg,
                               ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE,
                               std::strlen(acc.glyph) > 2u ? 13.0f : 18.0f);
    const alg_rect bot_r{box.x + 2.0f, box.y + box.h * 0.56f, std::max(8.0f, box.w - 4.0f), box.h * 0.36f};
    alg_canvas_draw_text_sized(cv, owner, s.format_tag.c_str(), &bot_r, acc.badge_fg,
                               ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 10.5f);
}

void compute_hover_card_rect(ResourcePreviewController& ctrl, int32_t node_id, alg_rect& out_rect) {
    const auto& s = ctrl.hover_summary;
    const bool has_img = (s.category == ResourcePayloadCategory::Image && ctrl.hover_image != 0);
    const bool is_hex_heavy = (s.category == ResourcePayloadCategory::Binary ||
                               s.category == ResourcePayloadCategory::Text);

    const float card_w = is_hex_heavy ? 376.0f : 316.0f;
    float card_h = 32.0f; // 顶距 + 标题行
    if (has_img) {
        card_h += 167.0f;
    } else if (s.category == ResourcePayloadCategory::Audio) {
        card_h += 41.0f + (s.md5_prefix.empty() ? 0.0f : 17.0f);
    } else if (s.category == ResourcePayloadCategory::Empty) {
        card_h += 24.0f;
    } else {
        card_h += 41.0f;
        if (!s.text_excerpt.empty()) card_h += 22.0f;
        if (!s.hex_lines.empty()) {
            card_h += 18.0f + static_cast<float>(s.hex_lines.size()) * 15.5f;
        }
    }
    if (!s.remark.empty()) card_h += 17.0f;
    card_h += 33.0f; // 分隔 + 操作提示 + 底距

    alg_rect tree_r{0.0f, 0.0f, 220.0f, 300.0f};
    alg_rect node_r{0.0f, 40.0f, 220.0f, 24.0f};
    if (ctrl.app && ctrl.app->prog_tree) {
        tree_r = alg_widget_get_bounds(ctrl.app->prog_tree);
        if (node_id >= 0 && algui_tree_node_rect(ctrl.app->prog_tree, node_id, &node_r) == 0) {
            node_r = alg_rect{tree_r.x, tree_r.y + 24.0f, tree_r.w, 24.0f};
        }
    }
    alg_size ws{960.0f, 640.0f};
    if (ctrl.app && ctrl.app->window) ws = alg_window_client_size(ctrl.app->window);

    float x = tree_r.x + tree_r.w + 8.0f;
    if (ws.w > 0.0f && x + card_w > ws.w - 8.0f) x = tree_r.x - card_w - 8.0f;
    if (ws.w > 0.0f) x = std::clamp(x, 8.0f, std::max(8.0f, ws.w - card_w - 8.0f));
    float y = node_r.y - 6.0f;
    if (ws.h > 0.0f) y = std::clamp(y, 8.0f, std::max(8.0f, ws.h - card_h - 8.0f));

    out_rect = alg_rect{std::floor(x), std::floor(y), std::ceil(card_w), std::ceil(card_h)};
}

void hide_card_internal(ResourcePreviewController& ctrl) {
    if (!ctrl.card_visible && ctrl.shown_node_id < 0) return;
    ctrl.card_visible = false;
    ctrl.shown_node_id = -1;
    ctrl.shown_res_id = 0;
    ctrl.hover_image = 0;
    if (ctrl.hover_card) {
        alg_widget_set_visible(ctrl.hover_card, 0);
        alg_widget_set_bounds(ctrl.hover_card, &kZeroRect);
        if (ctrl.app && ctrl.app->window) {
            if (alg_widget root = alg_window_root(ctrl.app->window)) alg_widget_invalidate(root);
        }
    }
}

bool show_card_for_node_internal(ResourcePreviewController& ctrl, int32_t node_id) {
    if (!ctrl.app || !ctrl.hover_card) return false;
    if (node_id < 0 || static_cast<size_t>(node_id) >= ctrl.app->prog_model.nodes.size()) {
        hide_card_internal(ctrl);
        return false;
    }
    const auto& nd = ctrl.app->prog_model.nodes[static_cast<size_t>(node_id)];
    if ((nd.node_kind != TreeNodeKind::PicResource && nd.node_kind != TreeNodeKind::SoundResource) ||
        nd.res_id == 0u) {
        hide_card_internal(ctrl);
        return false;
    }
    auto* entry = ctrl.fetch_or_decode(nd.res_id, /*want_image_decode=*/true);
    if (!entry) {
        hide_card_internal(ctrl);
        return false;
    }
    ctrl.shown_node_id = node_id;
    ctrl.shown_res_id = nd.res_id;
    ctrl.hover_summary = entry->summary;
    ctrl.hover_image = entry->image;
    ctrl.card_visible = true;

    alg_rect card_r{};
    compute_hover_card_rect(ctrl, node_id, card_r);
    alg_widget_set_bounds(ctrl.hover_card, &card_r);
    alg_widget_set_visible(ctrl.hover_card, 1);
    alg_widget_invalidate(ctrl.hover_card);
    if (ctrl.app->window) {
        if (alg_widget root = alg_window_root(ctrl.app->window)) alg_widget_invalidate(root);
    }
    return true;
}

void paint_hover_card(alg_widget self, alg_canvas* cv, IdeApp& app, const ResourcePreviewController& ctrl) {
    const alg_rect b = alg_widget_get_bounds(self);
    const bool lt = app.light_theme;
    const auto& s = ctrl.hover_summary;
    const CategoryAccent acc = category_accent(s.category, lt);

    const alg_color bg      = lt ? alg_color{252, 252, 255, 255} : alg_color{36, 38, 46, 255};
    const alg_color border  = lt ? alg_color{182, 188, 210, 255} : alg_color{86, 92, 114, 255};
    const alg_color divider = lt ? alg_color{224, 228, 240, 255} : alg_color{58, 62, 74, 255};
    const alg_color ink     = lt ? alg_color{24, 26, 36, 255}    : alg_color{242, 244, 250, 255};
    const alg_color sub_ink = lt ? alg_color{74, 80, 98, 255}    : alg_color{192, 198, 214, 255};
    const alg_color muted   = lt ? alg_color{112, 118, 138, 255} : alg_color{146, 152, 170, 255};
    const alg_color code_bg = lt ? alg_color{242, 244, 250, 255} : alg_color{26, 28, 34, 255};
    const alg_color code_fg = lt ? alg_color{44, 54, 84, 255}    : alg_color{176, 212, 248, 255};

    alg_canvas_draw_round_rect_shadow(
        cv, &b, 7.0f, 0.0f, 5.0f, 14.0f, 0.0f,
        alg_color{0, 0, 0, lt ? static_cast<uint8_t>(44) : static_cast<uint8_t>(120)});
    alg_canvas_fill_round_rect(cv, &b, 7.0f, bg);
    alg_canvas_stroke_round_rect(cv, &b, 7.0f, border, 1.0f);

    const alg_rect rail{b.x + 4.0f, b.y + 7.0f, 3.0f, std::max(8.0f, b.h - 14.0f)};
    alg_canvas_fill_round_rect(cv, &rail, 1.5f, acc.badge_bd);

    const alg_rect inner{b.x + 13.0f, b.y + 8.0f, std::max(10.0f, b.w - 23.0f), std::max(10.0f, b.h - 16.0f)};
    alg_canvas_push_clip_rect(cv, &inner);

    float y = inner.y;
    auto draw_row = [&](const std::string& text, alg_color fg, float h, float sz) {
        const alg_rect r{inner.x, y, inner.w, h};
        alg_canvas_draw_text_sized(cv, self, text.c_str(), &r, fg, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, sz);
        y += h;
    };

    const alg_rect pill_r{inner.x + inner.w - 58.0f, y + 1.0f, 58.0f, 18.0f};
    alg_canvas_fill_round_rect(cv, &pill_r, 4.0f, acc.badge_bg);
    alg_canvas_stroke_round_rect(cv, &pill_r, 4.0f, acc.badge_bd, 1.0f);
    alg_canvas_draw_text_sized(cv, self, s.format_tag.c_str(), &pill_r, acc.badge_fg,
                               ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 10.0f);

    const std::string title = "#" + s.name + (s.is_public ? "  [公开]" : "");
    const alg_rect title_r{inner.x, y, std::max(16.0f, pill_r.x - inner.x - 6.0f), 20.0f};
    alg_canvas_draw_text_weighted(cv, self, title.c_str(), &title_r, ink, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 700);
    y += 28.0f;

    const std::string sz_md5 = s.size_human + (s.md5_prefix.empty() ? std::string{} : (" · MD5 " + s.md5_prefix));
    if (s.category == ResourcePayloadCategory::Image && ctrl.hover_image != 0) {
        const alg_rect thumb_box{inner.x, y, inner.w, 116.0f};
        draw_checkerboard_thumb(cv, thumb_box, ctrl.hover_image, lt);
        y += 124.0f;
        std::string dim = s.format_detail;
        if (s.image_width > 0 && s.image_height > 0) {
            dim += " · " + std::to_string(s.image_width) + " × " + std::to_string(s.image_height) + " px";
        }
        draw_row(dim, sub_ink, 18.0f, 11.5f);
        draw_row(sz_md5, muted, 17.0f, 11.0f);
    } else if (s.category == ResourcePayloadCategory::Audio) {
        draw_row(s.format_detail, sub_ink, 18.0f, 11.5f);
        draw_row("大小：" + s.size_human, muted, 17.0f, 11.0f);
        if (!s.md5_prefix.empty()) draw_row("MD5：" + s.md5_prefix + "…", muted, 17.0f, 11.0f);
    } else if (s.category == ResourcePayloadCategory::Empty) {
        draw_row(s.format_detail, muted, 18.0f, 11.5f);
    } else {
        draw_row(s.format_detail, sub_ink, 18.0f, 11.5f);
        draw_row(sz_md5, muted, 17.0f, 11.0f);
        if (!s.text_excerpt.empty()) {
            y += 2.0f;
            draw_row("文本：" + s.text_excerpt, sub_ink, 20.0f, 11.0f);
        }
        if (!s.hex_lines.empty()) {
            y += 4.0f;
            const float box_h = 10.0f + static_cast<float>(s.hex_lines.size()) * 15.5f;
            const alg_rect hbox{inner.x, y, inner.w, box_h};
            alg_canvas_fill_round_rect(cv, &hbox, 4.0f, code_bg);
            alg_canvas_stroke_round_rect(cv, &hbox, 4.0f, divider, 1.0f);
            float hy = y + 5.0f;
            for (const auto& hl : s.hex_lines) {
                const alg_rect lr{hbox.x + 6.0f, hy, std::max(10.0f, hbox.w - 12.0f), 15.5f};
                alg_canvas_draw_text_sized(cv, self, hl.c_str(), &lr, code_fg,
                                           ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 10.0f);
                hy += 15.5f;
            }
            y += box_h + 2.0f;
        }
    }

    if (!s.remark.empty()) draw_row("备注：" + s.remark, muted, 17.0f, 11.0f);

    y += 4.0f;
    const alg_rect sep{inner.x, std::floor(y), inner.w, 1.0f};
    alg_canvas_fill_rect(cv, &sep, divider);
    y += 4.0f;
    draw_row("单击查看详情 · " + s.action_hint, muted, 17.0f, 10.5f);
    alg_canvas_pop_clip(cv);
}

int32_t ALG_CALL res_preview_card_proc(alg_widget self, int32_t event,
                                       const alg_widget_event_info* info, void*) {
    auto* st = static_cast<ResCardWidgetState*>(alg_widget_user_data(self));
    if (!st) return 0;
    if (event == ALG_WE_INIT) {
        new (st) ResCardWidgetState{};
        st->magic = kResCardMagic;
        return 1;
    }
    if (event == ALG_WE_DESTROY) {
        if (auto ctrl = st->ctrl.lock()) {
            ctrl->hover_card = 0;
            ctrl->card_visible = false;
            ctrl->destroy_cache();
        }
        st->~ResCardWidgetState();
        return 0;
    }
    if (st->magic != kResCardMagic) return 0;
    auto ctrl = st->ctrl.lock();
    if (!ctrl || !ctrl->app) return 0;
    IdeApp& app = *ctrl->app;

    if (event == ALG_WE_TICK) {
        const float dt = (info && info->delta > 0.0f) ? std::clamp(info->delta, 1.0f, 250.0f) : kHoverPollIdleMs;
        if (ctrl->strip_visible) {
            std::span<const uint8_t> cur_payload;
            if (!app.has_loaded_project || app.empty_workspace ||
                !ctrl->find_project_res(ctrl->strip_res_id, cur_payload)) {
                hide_prog_tree_resource_click_preview(app);
            }
        }
        const bool can_hover = app.window != 0 && app.prog_tree != 0 &&
                               app.has_loaded_project && !app.empty_workspace &&
                               is_widget_chain_visible(app.prog_tree) &&
                               algui_popup_top() == 0;
        if (!can_hover) {
            hide_card_internal(*ctrl);
            ctrl->hover_node_id = -1;
            ctrl->hover_ms = 0.0f;
            alg_widget_request_frame(self, kHoverPollIdleMs);
            return 1;
        }

        float px = 0.0f, py = 0.0f;
        const bool has_ptr = alg_window_pointer_pos(app.window, &px, &py) == 1;
        const alg_rect tree_b = alg_widget_get_bounds(app.prog_tree);
        int32_t hit_res_node = -1;
        if (has_ptr && rect_contains(tree_b, px, py)) {
            const int32_t hit = algui_tree_hit_test(app.prog_tree, px, py);
            if (hit >= 0 && static_cast<size_t>(hit) < app.prog_model.nodes.size()) {
                const auto& nd = app.prog_model.nodes[static_cast<size_t>(hit)];
                if ((nd.node_kind == TreeNodeKind::PicResource ||
                     nd.node_kind == TreeNodeKind::SoundResource) && nd.res_id != 0u) {
                    hit_res_node = hit;
                }
            }
        }

        if (hit_res_node < 0) {
            if (ctrl->card_visible) {
                ctrl->left_ms = 0.0f;
                hide_card_internal(*ctrl);
            } else {
                ctrl->left_ms = std::min(ctrl->left_ms + dt, 1.0e6f);
            }
            ctrl->hover_node_id = -1;
            ctrl->hover_ms = 0.0f;
            alg_widget_request_frame(self, kHoverPollIdleMs);
            return 1;
        }

        if (hit_res_node != ctrl->hover_node_id) {
            ctrl->hover_node_id = hit_res_node;
            ctrl->hover_ms = 0.0f;
        } else {
            ctrl->hover_ms += dt;
        }
        const float need_ms = (ctrl->card_visible || ctrl->left_ms < 320.0f)
            ? kHoverReshowDelayMs : kHoverInitialDelayMs;
        if (ctrl->hover_ms >= need_ms && ctrl->shown_node_id != hit_res_node) {
            (void)show_card_for_node_internal(*ctrl, hit_res_node);
        }
        alg_widget_request_frame(self, kHoverPollActiveMs);
        return 1;
    }

    if (event != ALG_WE_PAINT || !info || !info->canvas || !ctrl->card_visible) return 0;
    paint_hover_card(self, info->canvas, app, *ctrl);
    return 1;
}

void open_resource_prop_from_strip(IdeApp& app, uint32_t res_id, edk::ids::ResourceKind kind) {
    if (res_id == 0u) return;
    if (kind == edk::ids::ResourceKind::Sound) {
        open_sound_res_prop_dialog(app, true, nullptr, res_id);
    } else {
        open_image_res_prop_dialog(app, true, nullptr, res_id);
    }
}

int32_t ALG_CALL res_preview_strip_proc(alg_widget self, int32_t event,
                                        const alg_widget_event_info* info, void*) {
    auto* st = static_cast<ResStripWidgetState*>(alg_widget_user_data(self));
    if (!st) return 0;
    if (event == ALG_WE_INIT) {
        new (st) ResStripWidgetState{};
        st->magic = kResStripMagic;
        return 1;
    }
    if (event == ALG_WE_DESTROY) {
        if (auto ctrl = st->ctrl.lock()) {
            ctrl->strip_widget = 0;
            ctrl->strip_visible = false;
            ctrl->destroy_cache();
        }
        st->~ResStripWidgetState();
        return 0;
    }
    if (st->magic != kResStripMagic) return 0;
    auto ctrl = st->ctrl.lock();
    if (!ctrl || !ctrl->app) return 0;
    IdeApp& app = *ctrl->app;

    if (event == ALG_WE_POINTER_MOVE && info) {
        const int32_t next_h = rect_contains(ctrl->strip_btn_close, info->x, info->y) ? 2
                             : rect_contains(ctrl->strip_btn_action, info->x, info->y) ? 1 : 0;
        if (next_h != ctrl->strip_hover_btn) {
            ctrl->strip_hover_btn = next_h;
            alg_widget_invalidate(self);
        }
        return 1;
    }
    if (event == ALG_WE_POINTER_LEAVE) {
        if (ctrl->strip_hover_btn != 0) {
            ctrl->strip_hover_btn = 0;
            alg_widget_invalidate(self);
        }
        return 1;
    }
    if (event == ALG_WE_POINTER_DOWN && info && ctrl->strip_visible) {
        if (rect_contains(ctrl->strip_btn_close, info->x, info->y)) {
            hide_prog_tree_resource_click_preview(app);
            return 1;
        }
        if (rect_contains(ctrl->strip_btn_action, info->x, info->y)) {
            const uint32_t rid = ctrl->strip_res_id;
            const auto rkind = ctrl->strip_summary.res_kind;
            defer_ui_task(app, [&app, rid, rkind]() { open_resource_prop_from_strip(app, rid, rkind); });
            return 1;
        }
        return 1;
    }
    if (event == ALG_WE_DOUBLE_CLICK && ctrl->strip_visible && ctrl->strip_res_id != 0u) {
        const uint32_t rid = ctrl->strip_res_id;
        const auto rkind = ctrl->strip_summary.res_kind;
        defer_ui_task(app, [&app, rid, rkind]() { open_resource_prop_from_strip(app, rid, rkind); });
        return 1;
    }
    if (event != ALG_WE_PAINT || !info || !info->canvas || !ctrl->strip_visible) return 0;

    alg_canvas* cv = info->canvas;
    const alg_rect b = alg_widget_get_bounds(self);
    if (b.w < 40.0f || b.h < 40.0f) return 1;

    const bool lt = app.light_theme;
    const auto& s = ctrl->strip_summary;
    const CategoryAccent acc = category_accent(s.category, lt);
    const alg_color card_bg = lt ? alg_color{247, 248, 252, 255} : alg_color{38, 40, 48, 255};
    const alg_color border  = lt ? alg_color{204, 208, 222, 255} : alg_color{66, 70, 84, 255};
    const alg_color ink     = lt ? alg_color{24, 26, 36, 255}    : alg_color{238, 240, 248, 255};
    const alg_color muted   = lt ? alg_color{100, 106, 126, 255} : alg_color{154, 160, 178, 255};
    const alg_color btn_bg  = lt ? alg_color{232, 236, 248, 255} : alg_color{54, 58, 72, 255};
    const alg_color btn_hbg = lt ? alg_color{216, 222, 242, 255} : alg_color{70, 74, 92, 255};

    const alg_rect card{b.x, b.y + 4.0f, b.w, std::max(32.0f, b.h - 4.0f)};
    alg_canvas_fill_round_rect(cv, &card, 6.0f, card_bg);
    alg_canvas_stroke_round_rect(cv, &card, 6.0f, border, 1.0f);

    const float thumb_sz = std::clamp(card.h - 16.0f, 44.0f, 76.0f);
    const alg_rect thumb_r{card.x + 8.0f, card.y + (card.h - thumb_sz) * 0.5f, thumb_sz, thumb_sz};
    if (s.category == ResourcePayloadCategory::Image && ctrl->strip_image != 0) {
        draw_checkerboard_thumb(cv, thumb_r, ctrl->strip_image, lt);
    } else {
        draw_category_emblem(cv, self, thumb_r, s, lt);
    }

    const float rx = thumb_r.x + thumb_r.w + 8.0f;
    const float rw = std::max(24.0f, card.x + card.w - rx - 8.0f);

    ctrl->strip_btn_close = alg_rect{card.x + card.w - 22.0f, card.y + 5.0f, 17.0f, 17.0f};
    if (ctrl->strip_hover_btn == 2) {
        alg_canvas_fill_round_rect(cv, &ctrl->strip_btn_close, 3.0f,
                                   lt ? alg_color{232, 82, 82, 210} : alg_color{188, 60, 60, 220});
    }
    alg_canvas_draw_text_sized(cv, self, "×", &ctrl->strip_btn_close,
                               ctrl->strip_hover_btn == 2 ? alg_color{255, 255, 255, 255} : muted,
                               ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 12.0f);

    alg_canvas_push_clip_rect(cv, &card);
    const alg_rect r1{rx, card.y + 6.0f, std::max(16.0f, ctrl->strip_btn_close.x - rx - 4.0f), 18.0f};
    alg_canvas_draw_text_weighted(cv, self, ("#" + s.name).c_str(), &r1, ink, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 700);

    std::string line2 = s.format_detail;
    if (s.category == ResourcePayloadCategory::Image && s.image_width > 0 && s.image_height > 0) {
        line2 = s.format_tag + " · " + std::to_string(s.image_width) + "×" + std::to_string(s.image_height) + " px";
    }
    const alg_rect r2{rx, card.y + 25.0f, rw, 16.0f};
    alg_canvas_draw_text_sized(cv, self, line2.c_str(), &r2, acc.badge_fg, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.0f);

    std::string line3 = s.size_human;
    if (!s.md5_prefix.empty()) line3 += " · " + s.md5_prefix.substr(0u, 8u);
    const alg_rect r3{rx, card.y + 42.0f, rw, 16.0f};
    alg_canvas_draw_text_sized(cv, self, line3.c_str(), &r3, muted, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 10.5f);

    const char* btn_lbl = (s.res_kind == edk::ids::ResourceKind::Sound ||
                           s.category == ResourcePayloadCategory::Audio)
        ? "试听 / 属性..." : "查看属性...";
    ctrl->strip_btn_action = alg_rect{rx, card.y + card.h - 26.0f, std::min(rw, 88.0f), 20.0f};
    alg_canvas_fill_round_rect(cv, &ctrl->strip_btn_action, 4.0f, ctrl->strip_hover_btn == 1 ? btn_hbg : btn_bg);
    alg_canvas_stroke_round_rect(cv, &ctrl->strip_btn_action, 4.0f, border, 1.0f);
    alg_canvas_draw_text_sized(cv, self, btn_lbl, &ctrl->strip_btn_action, ink, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 10.5f);
    alg_canvas_pop_clip(cv);
    return 1;
}

void ensure_preview_classes_registered(alg_engine engine) {
    if (!engine) return;
    static alg_engine s_reg_engine = 0;
    if (s_reg_engine == engine) return;

    alg_widget_class card_cls{};
    card_cls.struct_size = sizeof(card_cls);
    card_cls.class_name_utf8 = "easycore.res_preview_card";
    card_cls.user_data_size = sizeof(ResCardWidgetState);
    card_cls.flags = 0; // 点击穿透、不抢焦点
    card_cls.cursor = ALG_CURSOR_ARROW;
    card_cls.proc = res_preview_card_proc;
    (void)alg_widget_class_register(engine, &card_cls);

    alg_widget_class strip_cls{};
    strip_cls.struct_size = sizeof(strip_cls);
    strip_cls.class_name_utf8 = "easycore.res_preview_strip";
    strip_cls.user_data_size = sizeof(ResStripWidgetState);
    strip_cls.flags = ALG_WCF_INTERACTIVE;
    strip_cls.cursor = ALG_CURSOR_ARROW;
    strip_cls.proc = res_preview_strip_proc;
    (void)alg_widget_class_register(engine, &strip_cls);

    s_reg_engine = engine;
}

} // namespace

void mount_prog_tree_resource_preview(IdeApp& app) {
    if (!app.engine || !app.window || !app.prog_tree) return;
    ensure_preview_classes_registered(app.engine);

    auto ctrl = get_controller(app);
    if (!ctrl) {
        ctrl = std::make_shared<ResourcePreviewController>();
        ctrl->app = &app;
        app.res_preview_state = ctrl;
    }

    if (!ctrl->strip_widget) {
        if (alg_widget parent_col = alg_widget_parent(app.prog_tree)) {
            ctrl->strip_widget = alg_widget_create_ex(parent_col, "easycore.res_preview_strip", &kZeroRect);
            if (ctrl->strip_widget) {
                if (auto* st = static_cast<ResStripWidgetState*>(alg_widget_user_data(ctrl->strip_widget))) {
                    st->ctrl = ctrl;
                }
                alg_widget_set_focusable(ctrl->strip_widget, 0);
                alg_widget_set_font_family(ctrl->strip_widget, ALGUI_EC_BODY_FONT_UTF8);
                alg_widget_set_font_size(ctrl->strip_widget, 12.0f);
                algui::layout_item(ctrl->strip_widget).height(0.0f);
                alg_widget_set_visible(ctrl->strip_widget, 0);
            }
        }
    }

    if (!ctrl->hover_card) {
        if (alg_widget root = alg_window_root(app.window)) {
            ctrl->hover_card = alg_widget_create_ex(root, "easycore.res_preview_card", &kZeroRect);
            if (ctrl->hover_card) {
                if (auto* st = static_cast<ResCardWidgetState*>(alg_widget_user_data(ctrl->hover_card))) {
                    st->ctrl = ctrl;
                }
                alg_widget_set_focusable(ctrl->hover_card, 0);
                alg_widget_set_font_family(ctrl->hover_card, ALGUI_EC_BODY_FONT_UTF8);
                alg_widget_set_font_size(ctrl->hover_card, 12.0f);
                alg_widget_set_visible(ctrl->hover_card, 0);
                alg_widget_request_frame(ctrl->hover_card, kHoverPollIdleMs);
            }
        }
    }
}

void show_prog_tree_resource_click_preview(IdeApp& app, uint32_t res_id, bool activate_hint_tab) {
    if (res_id == 0u) return;
    auto ctrl = get_controller(app);
    if (!ctrl) {
        mount_prog_tree_resource_preview(app);
        ctrl = get_controller(app);
    }

    ResourcePayloadSummary summary;
    alg_image decoded_img = 0;
    if (ctrl) {
        hide_card_internal(*ctrl);
        if (auto* entry = ctrl->fetch_or_decode(res_id, /*want_image_decode=*/true)) {
            summary = entry->summary;
            decoded_img = entry->image;
        } else {
            return;
        }
    } else if (!inspect_project_resource_by_id(app.project_doc.raw, res_id, summary)) {
        return;
    }

    std::string plain_hint;
    core::HintTableDoc hint_doc;
    build_resource_preview_hint_doc(summary, plain_hint, hint_doc);
    show_ide_hint_doc(app, plain_hint, std::move(hint_doc),
                      /*activate_tab=*/activate_hint_tab, /*update_status=*/true);

    if (ctrl && ctrl->strip_widget) {
        ctrl->strip_res_id = res_id;
        ctrl->strip_summary = summary;
        ctrl->strip_image = decoded_img;
        const bool was_visible = ctrl->strip_visible;
        ctrl->strip_visible = true;
        if (!was_visible) {
            algui::layout_item(ctrl->strip_widget).height(kStripVisibleHeight);
            alg_widget_set_visible(ctrl->strip_widget, 1);
            if (alg_widget p = alg_widget_parent(ctrl->strip_widget)) {
                algui_layout_apply(p);
                alg_widget_invalidate(p);
            }
        }
        alg_widget_invalidate(ctrl->strip_widget);
    }
}

void hide_prog_tree_resource_click_preview(IdeApp& app) {
    auto ctrl = get_controller(app);
    if (!ctrl || !ctrl->strip_visible) return;
    ctrl->strip_visible = false;
    ctrl->strip_res_id = 0;
    ctrl->strip_image = 0;
    ctrl->strip_hover_btn = 0;
    if (ctrl->strip_widget) {
        algui::layout_item(ctrl->strip_widget).height(0.0f);
        alg_widget_set_visible(ctrl->strip_widget, 0);
        if (alg_widget p = alg_widget_parent(ctrl->strip_widget)) {
            algui_layout_apply(p);
            alg_widget_invalidate(p);
        }
    }
}

void hide_prog_tree_resource_hover_preview(IdeApp& app) {
    if (auto ctrl = get_controller(app)) {
        hide_card_internal(*ctrl);
        ctrl->hover_node_id = -1;
        ctrl->hover_ms = 0.0f;
    }
}

void clear_prog_tree_resource_preview_cache(IdeApp& app) {
    if (auto ctrl = get_controller(app)) {
        hide_card_internal(*ctrl);
        hide_prog_tree_resource_click_preview(app);
        ctrl->destroy_cache();
    }
}

bool show_prog_tree_resource_hover_preview_for_node(IdeApp& app, int32_t node_id) {
    auto ctrl = get_controller(app);
    if (!ctrl) {
        mount_prog_tree_resource_preview(app);
        ctrl = get_controller(app);
    }
    return ctrl ? show_card_for_node_internal(*ctrl, node_id) : false;
}

bool is_prog_tree_resource_hover_preview_visible(const IdeApp& app) noexcept {
    const auto ctrl = get_controller(app);
    return ctrl && ctrl->card_visible && ctrl->hover_card != 0 &&
           alg_widget_is_visible(ctrl->hover_card) != 0;
}

bool is_prog_tree_resource_strip_visible(const IdeApp& app) noexcept {
    const auto ctrl = get_controller(app);
    return ctrl && ctrl->strip_visible && ctrl->strip_widget != 0 &&
           alg_widget_is_visible(ctrl->strip_widget) != 0;
}

} // namespace easycore_ide
