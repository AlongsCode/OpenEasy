#include "setup_app.hpp"
#include "setup_deploy.hpp"
#include "../../branding/product.h"
#include "release.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace setup {

void App::paintSidebar(alg_canvas *cv, alg_widget owner) {
    const alg_rect side{0.0f, 0.0f, kSideW, static_cast<float>(kWinH)};
    alg_canvas_fill_rect(cv, &side, kSideBg);

    const float intro = clampf(spIntro.value, 0.0f, 1.0f);
    const float lift = (1.0f - intro) * 8.0f;
    const float mcx = kSideW * 0.5f;
    const float mcy = 102.0f + lift;

    // Crisp architectural rounded-squircle progress border when installing (zero blur/glow)
    if (page == Page::Installing) {
        const alg_rect ringR{mcx - 42.0f, mcy - 42.0f, 84.0f, 84.0f};
        const auto rp = round_rect_path(ringR, 21.0f);
        stroke_path(cv, rp, rgba(220, 229, 225), 2.0f);
        const float prog = std::max(0.03f, clampf(spProgress.value / 100.0f, 0.0f, 1.0f));
        stroke_path(cv, rp, kAccent, 2.2f, 0.0f, prog);
    }

    // Tactile ceramic logo tile with gentle #123 3D hover tilt
    alg_transform_3d tf3d{};
    tf3d.struct_size = sizeof(tf3d);
    tf3d.cx = mcx;
    tf3d.cy = mcy;
    tf3d.perspective = 540.0f;
    tf3d.rotate_y_deg = spTiltX.value;
    tf3d.rotate_x_deg = spTiltY.value;
    const bool hasTilt = std::fabs(spTiltX.value) > 0.06f || std::fabs(spTiltY.value) > 0.06f;
    if (hasTilt) alg_canvas_push_perspective_3d(cv, &tf3d);

    const float lh = clampf(spLogoHover.value, 0.0f, 1.0f);
    const float sc = (0.94f + 0.06f * intro) * (1.0f + lh * 0.025f);
    alg_canvas_push_scale(cv, sc, sc, mcx, mcy);
    const alg_rect med{mcx - 34.0f, mcy - 34.0f, 68.0f, 68.0f};
    alg_canvas_draw_round_rect_shadow(cv, &med, 16.0f, 0.0f, 1.5f + lh * 1.5f, 4.0f + lh * 2.0f, 0.0f,
                                      rgba(17, 25, 22, static_cast<uint8_t>(18 + lh * 10)));
    alg_canvas_fill_round_rect(cv, &med, 16.0f, kCanvasBg);
    alg_canvas_stroke_round_rect(cv, &med, 16.0f, lerp_color(kBorder, kBorderHover, lh), 1.0f);
    if (mark) {
        const alg_rect logo{mcx - 22.0f, mcy - 20.5f, 44.0f, 41.0f};
        alg_canvas_draw_image(cv, mark, &logo, static_cast<uint8_t>(255 * intro));
    }
    alg_canvas_pop_scale(cv);
    if (hasTilt) alg_canvas_pop_transform(cv);

    // Brand title & subtitle
    draw_text_w(cv, owner, OE_PRODUCT, {16.0f, 152.0f + lift, kSideW - 32.0f, 26.0f},
                with_alpha(kInkPrimary, intro), 17.5f, 600, ALG_ALIGN_CENTER);
    draw_text_w(cv, owner, OE_IDE_EN " · " OE_VERSION_LABEL, {16.0f, 179.0f + lift, kSideW - 32.0f, 18.0f},
                with_alpha(kInkMuted, intro), 11.2f, 400, ALG_ALIGN_CENTER);

    // Subtle architectural hairline divider
    const alg_rect rule{28.0f, 214.0f, kSideW - 56.0f, 1.0f};
    alg_canvas_fill_rect(cv, &rule, kDivider);

    // Clean 3-step vertical stepper
    static constexpr const char *kStepTitle[3] = {"安装选项", "正在安装", "安装完成"};
    static constexpr const char *kStepDesc[3] = {"平台与安装位置", "解压并校验文件", "快捷方式与启动"};
    const float railX = 42.0f;
    const float railY0 = 248.0f;
    const float railGap = 54.0f;
    const float stepVal = clampf(spStep.value, 0.0f, 2.0f);

    for (int i = 0; i < 2; ++i) {
        const float y0 = railY0 + static_cast<float>(i) * railGap + 13.0f;
        const float segH = railGap - 26.0f;
        const alg_rect track{railX - 0.75f, y0, 1.5f, segH};
        alg_canvas_fill_round_rect(cv, &track, 0.75f, rgba(220, 229, 225));
        const float fillT = clampf(stepVal - static_cast<float>(i), 0.0f, 1.0f);
        if (fillT > 0.01f) {
            const alg_rect fill{railX - 0.75f, y0, 1.5f, segH * fillT};
            alg_canvas_fill_round_rect(cv, &fill, 0.75f, kAccent);
        }
    }

    const int activeIdx = (page == Page::Choose) ? 0 : (page == Page::Installing ? 1 : 2);
    for (int i = 0; i < 3; ++i) {
        const float cy = railY0 + static_cast<float>(i) * railGap;
        const float doneT = clampf(spStepDone[i].value, 0.0f, 1.0f);
        const bool isActive = (i == activeIdx && doneT < 0.5f);

        if (isActive) {
            const alg_rect outerRing{railX - 13.5f, cy - 13.5f, 27.0f, 27.0f};
            alg_canvas_fill_ellipse(cv, &outerRing, rgba(15, 138, 98, 28));
            const alg_rect node{railX - 10.5f, cy - 10.5f, 21.0f, 21.0f};
            alg_canvas_fill_ellipse(cv, &node, kAccent);
            char num[4];
            std::snprintf(num, sizeof(num), "%d", i + 1);
            draw_text_w(cv, owner, num, {railX - 10.5f, cy - 10.5f, 21.0f, 21.0f}, rgba(255, 255, 255), 11.0f,
                        600, ALG_ALIGN_CENTER);
        } else if (doneT > 0.02f) {
            draw_flat_check(cv, railX, cy, 10.5f, doneT, rgba(204, 214, 210), kAccent);
        } else {
            const alg_rect node{railX - 10.5f, cy - 10.5f, 21.0f, 21.0f};
            alg_canvas_fill_ellipse(cv, &node, kCanvasBg);
            stroke_path(cv, circle_path(railX, cy, 10.5f), rgba(202, 212, 208), 1.25f);
            char num[4];
            std::snprintf(num, sizeof(num), "%d", i + 1);
            draw_text_w(cv, owner, num, {railX - 10.5f, cy - 10.5f, 21.0f, 21.0f}, kInkMuted, 11.0f, 500,
                        ALG_ALIGN_CENTER);
        }

        const alg_color titleC = (i == activeIdx || doneT > 0.5f) ? kInkPrimary : kInkMuted;
        const alg_color descC = (i == activeIdx) ? kInkBody : kInkFaint;
        draw_text_w(cv, owner, kStepTitle[i], {66.0f, cy - 14.0f, 162.0f, 17.0f}, titleC, 12.6f,
                    i == activeIdx ? 600 : 500);
        draw_text_w(cv, owner, kStepDesc[i], {66.0f, cy + 2.0f, 162.0f, 15.0f}, descC, 10.8f, 400);
    }

    // Quiet technical size badge at sidebar bottom
    char meta[96];
    std::snprintf(meta, sizeof(meta), "仅当前用户  ·  约 %.2f GB", static_cast<double>(installed_size) / 1e9);
    const alg_rect pill{24.0f, 436.0f, kSideW - 48.0f, 28.0f};
    alg_canvas_fill_round_rect(cv, &pill, 7.0f, rgba(236, 241, 239));
    alg_canvas_stroke_round_rect(cv, &pill, 7.0f, rgba(224, 231, 227), 1.0f);
    draw_text_w(cv, owner, meta, pill, kInkBody, 11.0f, 400, ALG_ALIGN_CENTER);

    // Crisp 1px vertical structural divider
    const alg_rect sep{kSideW - 1.0f, 0.0f, 1.0f, static_cast<float>(kWinH)};
    alg_canvas_fill_rect(cv, &sep, kDivider);
}

void App::paintWindowControls(alg_canvas *cv) {
    // Minimize button with spring hover & tactile press
    {
        const auto r = rectMin();
        const float ht = clampf(spMinHover.value, 0.0f, 1.0f);
        const float pt = clampf(spMinPress.value, 0.0f, 1.0f);
        const float sc = 1.0f - pt * 0.07f;
        alg_canvas_push_scale(cv, sc, sc, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
        if (ht > 0.01f) alg_canvas_fill_round_rect(cv, &r, 6.0f, with_alpha(rgba(238, 242, 240), ht));
        const alg_color c = lerp_color(kInkMuted, kInkPrimary, ht);
        algui::PathBuilder p;
        p.move_to(r.x + 11.0f, r.y + 13.5f).line_to(r.x + 21.0f, r.y + 13.5f);
        stroke_path(cv, p, c, 1.35f);
        alg_canvas_pop_scale(cv);
    }
    // Close button with semantic danger hover & tactile press
    {
        const auto r = rectClose();
        const float ht = clampf(spCloseHover.value, 0.0f, 1.0f);
        const float pt = clampf(spClosePress.value, 0.0f, 1.0f);
        const float sc = 1.0f - pt * 0.07f;
        alg_canvas_push_scale(cv, sc, sc, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
        if (ht > 0.01f) alg_canvas_fill_round_rect(cv, &r, 6.0f, with_alpha(rgba(252, 232, 232), ht));
        const alg_color c = lerp_color(kInkMuted, kDanger, ht);
        algui::PathBuilder p;
        p.move_to(r.x + 11.5f, r.y + 8.5f)
            .line_to(r.x + 20.5f, r.y + 17.5f)
            .move_to(r.x + 20.5f, r.y + 8.5f)
            .line_to(r.x + 11.5f, r.y + 17.5f);
        stroke_path(cv, p, c, 1.4f);
        alg_canvas_pop_scale(cv);
    }
}

// Flat big-tech primary button: solid matte jade, magnetic micro-pull, kinetic arrow glide, one-shot satin sheen
void App::paintPrimaryCta(alg_canvas *cv, alg_widget owner, const char *label, bool showArrow) {
    const auto base = rectPrimary();
    const float ht = clampf(spCtaHover.value, 0.0f, 1.0f);
    const float pt = clampf(spCtaPress.value, 0.0f, 1.0f);
    const float sc = 1.0f - pt * 0.028f;
    const float cx = base.x + base.w * 0.5f + spCtaMagX.value;
    const float cy = base.y + base.h * 0.5f + spCtaMagY.value + pt * 1.0f;
    const alg_rect r{cx - base.w * 0.5f, cy - base.h * 0.5f, base.w, base.h};

    alg_canvas_push_scale(cv, sc, sc, cx, cy);

    // Whisper-quiet neutral contact shadow (zero colored neon glow)
    alg_canvas_draw_round_rect_shadow(cv, &r, 9.0f, 0.0f, 1.5f - pt * 0.8f, 3.0f, 0.0f,
                                      rgba(17, 25, 22, static_cast<uint8_t>(26 + ht * 10)));

    const alg_color fill = lerp_color(lerp_color(kAccent, kAccentHover, ht), kAccentPress, pt);
    alg_canvas_fill_round_rect(cv, &r, 9.0f, fill);

    // Crisp 1px top inner specular edge + silent one-shot hover satin sheen
    alg_canvas_push_clip_round_rect(cv, &r, 9.0f);
    const alg_rect topRim{r.x, r.y, r.w, 1.0f};
    alg_canvas_fill_rect(cv, &topRim, rgba(255, 255, 255, 34));

    const float sh = spCtaSheen.value;
    if (sh > 0.01f && sh < 0.99f) {
        const float sx = lerpf(r.x - 56.0f, r.x + r.w + 32.0f, sh);
        const alg_point quad[4] = {
            {sx, r.y - 2.0f},
            {sx + 38.0f, r.y - 2.0f},
            {sx + 18.0f, r.y + r.h + 2.0f},
            {sx - 20.0f, r.y + r.h + 2.0f},
        };
        const float a = std::sin(sh * kPi) * 0.14f;
        alg_canvas_fill_polygon(cv, quad, 4, with_alpha(rgba(255, 255, 255), a));
    }
    alg_canvas_pop_clip(cv);

    // Crisp label + kinetic gliding arrow
    const float textW = showArrow ? (r.w - 22.0f) : r.w;
    draw_text_w(cv, owner, label, {r.x, r.y, textW, r.h}, rgba(255, 255, 255), 14.0f, 600, ALG_ALIGN_CENTER);
    if (showArrow) {
        const float ax = r.x + r.w - 34.0f + ht * 4.5f;
        const float ay = r.y + r.h * 0.5f;
        algui::PathBuilder arr;
        arr.move_to(ax - 5.0f, ay)
            .line_to(ax + 4.5f, ay)
            .move_to(ax + 0.8f, ay - 3.8f)
            .line_to(ax + 4.8f, ay)
            .line_to(ax + 0.8f, ay + 3.8f);
        stroke_path(cv, arr, rgba(255, 255, 255, 245), 1.65f);
    }
    alg_canvas_pop_scale(cv);
}

void App::paintLinkWithUnderline(alg_canvas *cv, alg_widget owner, const alg_rect &r, const char *text, float ht,
                            bool isLayersIcon) {
    ht = clampf(ht, 0.0f, 1.0f);
    const alg_color col = lerp_color(kInkBody, kAccent, ht);
    if (isLayersIcon)
        draw_icon_layers(cv, r.x + 8.5f, r.y + r.h * 0.5f, 6.8f, col);
    else
        draw_icon_info(cv, r.x + 8.5f, r.y + r.h * 0.5f, 6.5f, col);

    draw_text_w(cv, owner, text, {r.x + 21.0f, r.y, r.w - 21.0f, r.h}, col, 12.6f, 500, ALG_ALIGN_LEFT);

    // #37 Crisp left-to-right spring underline
    if (ht > 0.02f) {
        const float uw = (r.w - 24.0f) * ht;
        const alg_rect ul{r.x + 21.0f, r.y + r.h - 4.0f, uw, 1.5f};
        alg_canvas_fill_round_rect(cv, &ul, 0.75f, with_alpha(kAccent, ht));
    }
}

void App::paintChoosePage(alg_canvas *cv, alg_widget owner, float fade) {
    const float dx = (1.0f - fade) * 10.0f;
    alg_canvas_push_translation(cv, dx, 0.0f);

    // Clean typographic header
    draw_text_w(cv, owner, "Windows x64 安装程序", {kStageX, 34.0f, kStageW, 18.0f}, with_alpha(kInkMuted, fade),
                11.0f, 500);
    draw_text_w(cv, owner, "选择安装选项", {kStageX, 54.0f, kStageW, 28.0f}, with_alpha(kInkPrimary, fade), 21.0f,
                600);
    draw_text_w(cv, owner, "默认包含易镜与核心运行时，可按需附加其他平台编译工具",
                {kStageX, 86.0f, kStageW, 20.0f}, with_alpha(kInkMuted, fade), 12.0f, 400);

    // 3 Flat Architectural Platform Cards (zero heavy shadows, crisp tactile hover/press/select)
    static constexpr const char *kNames[3] = {"Windows", "Linux", "Android"};
    static constexpr const char *kSubs[3] = {"桌面应用编译", "Linux 交叉编译", "安卓应用打包"};
    for (int i = 0; i < 3; ++i) {
        const auto base = rectCard(i);
        const float sel = clampf(spCardSel[i].value, 0.0f, 1.0f);
        const float hv = clampf(spCardHover[i].value, 0.0f, 1.0f);
        const float pr = clampf(spCardPress[i].value, 0.0f, 1.0f);
        const float lift = hv * 1.5f - pr * 1.0f;
        const float sc = 1.0f - pr * 0.026f;
        const alg_rect r{base.x, base.y - lift, base.w, base.h};
        const float cx = r.x + r.w * 0.5f;
        const float cy = r.y + r.h * 0.5f;

        alg_canvas_push_scale(cv, sc, sc, cx, cy);

        // Ultra-subtle neutral hover hairline elevation only (zero dark/colored shadows)
        if (hv > 0.02f) {
            alg_canvas_draw_round_rect_shadow(cv, &r, 10.0f, 0.0f, 2.0f * hv, 4.0f * hv, 0.0f,
                                              rgba(17, 25, 22, static_cast<uint8_t>(14 * hv * fade)));
        }

        const alg_color bg =
            lerp_color(lerp_color(kCanvasBg, rgba(250, 252, 251), hv), kAccentTint, sel);
        alg_canvas_fill_round_rect(cv, &r, 10.0f, with_alpha(bg, fade));

        const alg_color bd = lerp_color(lerp_color(kBorder, kBorderHover, hv), kAccent, sel);
        alg_canvas_stroke_round_rect(cv, &r, 10.0f, with_alpha(bd, fade), lerpf(1.0f, 1.5f, sel));

        // Tactile icon well (subtly scales up on hover)
        const alg_rect well{r.x + 12.0f, r.y + 13.0f, 32.0f, 32.0f};
        const float icoSc = 1.0f + hv * 0.06f;
        alg_canvas_push_scale(cv, icoSc, icoSc, well.x + 16.0f, well.y + 16.0f);
        const alg_color wellBg = lerp_color(rgba(243, 246, 245), kAccentSoft, sel);
        alg_canvas_fill_round_rect(cv, &well, 8.0f, with_alpha(wellBg, fade));
        const alg_color icoCol = lerp_color(kInkBody, kAccent, sel);
        if (i == 0) draw_icon_windows(cv, well.x + 8.0f, well.y + 8.0f, 16.0f, with_alpha(icoCol, fade));
        else if (i == 1) draw_icon_linux(cv, well.x + 7.5f, well.y + 7.5f, 17.0f, with_alpha(icoCol, fade));
        else draw_icon_android(cv, well.x + 7.5f, well.y + 7.5f, 17.0f, with_alpha(icoCol, fade));
        alg_canvas_pop_scale(cv);

        // Top-right flat animated checkmark (zero glow)
        draw_flat_check(cv, r.x + r.w - 20.0f, r.y + 22.0f, 8.5f, sel, rgba(196, 208, 203), kAccent);

        draw_text_w(cv, owner, kNames[i], {r.x + 12.0f, r.y + 53.0f, r.w - 24.0f, 20.0f},
                    with_alpha(kInkPrimary, fade), 13.5f, 600);
        draw_text_w(cv, owner, kSubs[i], {r.x + 12.0f, r.y + 74.0f, r.w - 24.0f, 16.0f},
                    with_alpha(kInkMuted, fade), 10.8f, 400);

        alg_canvas_pop_scale(cv);
    }

    // Collapsible Install Location Drawer Card (flat bordered container + smooth spring height)
    const float dt = clampf(spDrawer.value, 0.0f, 1.0f);
    const float lh = clampf(spLocHover.value, 0.0f, 1.0f);
    const float lp = clampf(spLocPress.value, 0.0f, 1.0f);
    const float cardH = lerpf(56.0f, 114.0f, dt);
    const alg_rect locCard{kStageX, 240.0f, kStageW, cardH};

    alg_canvas_fill_round_rect(cv, &locCard, 10.0f,
                               with_alpha(lerp_color(kSurfaceSub, kCanvasBg, dt), fade));
    alg_canvas_stroke_round_rect(
        cv, &locCard, 10.0f,
        with_alpha(lerp_color(kBorder, kBorderHover, std::max(dt * 0.8f, lh * 0.85f)), fade), 1.0f);

    alg_canvas_push_clip_round_rect(cv, &locCard, 10.0f);

    // Top summary row
    const alg_rect fbadge{kStageX + 12.0f, 253.0f, 30.0f, 30.0f};
    alg_canvas_fill_round_rect(cv, &fbadge, 7.0f, with_alpha(rgba(236, 243, 240), fade));
    draw_icon_folder(cv, fbadge.x + 7.5f, fbadge.y + 7.5f, 15.0f, with_alpha(kAccent, fade));

    std::string locTitle = "安装位置";
    if (targetHasExistingInstall) {
        locTitle = detectedSourceUtf8.empty()
                       ? "安装位置 · 已检测到现有安装"
                       : ("安装位置 · 来自" + detectedSourceUtf8);
    } else if (!detectedSourceUtf8.empty()) {
        locTitle = "安装位置 · 来自" + detectedSourceUtf8;
    }
    draw_text_w(cv, owner, locTitle.c_str(), {kStageX + 52.0f, 249.0f, 276.0f, 16.0f},
                with_alpha(targetHasExistingInstall ? kAccent : kInkMuted, fade), 10.8f,
                targetHasExistingInstall ? 600 : 500);
    const std::string previewPath = middle_ellipsis_utf8(wide(cachedPathText), 40);
    draw_text_w(cv, owner, previewPath.c_str(), {kStageX + 52.0f, 266.0f, 276.0f, 19.0f},
                with_alpha(kInkPrimary, fade), 11.8f, 500);

    // Tactile toggle pill with #55 180-deg spring-rotating chevron
    const alg_rect togPill{624.0f, 255.0f, 68.0f, 26.0f};
    const float togSc = 1.0f - lp * 0.045f;
    alg_canvas_push_scale(cv, togSc, togSc, togPill.x + togPill.w * 0.5f, togPill.y + togPill.h * 0.5f);
    alg_canvas_fill_round_rect(
        cv, &togPill, 6.5f,
        with_alpha(lerp_color(kCanvasBg, rgba(238, 245, 242), std::max(lh, expanded ? 0.5f : 0.0f)), fade));
    alg_canvas_stroke_round_rect(cv, &togPill, 6.5f,
                                 with_alpha(lerp_color(rgba(216, 225, 221), kBorderHover, lh), fade), 1.0f);
    draw_text_w(cv, owner, expanded ? "收起" : "更改", {togPill.x + 9.0f, togPill.y, 38.0f, togPill.h},
                with_alpha(kInkPrimary, fade), 11.5f, 500);
    const float chx = togPill.x + 53.0f;
    const float chy = togPill.y + togPill.h * 0.5f;
    alg_canvas_push_rotation(cv, dt * 180.0f, chx, chy);
    algui::PathBuilder chev;
    chev.move_to(chx - 3.8f, chy - 1.7f).line_to(chx, chy + 2.2f).line_to(chx + 3.8f, chy - 1.7f);
    stroke_path(cv, chev, with_alpha(kInkBody, fade), 1.45f);
    alg_canvas_pop_rotation(cv);
    alg_canvas_pop_scale(cv);

    // Expanded inner drawer controls
    if (dt > 0.03f) {
        const alg_rect div{kStageX + 12.0f, 296.0f, kStageW - 24.0f, 1.0f};
        alg_canvas_fill_rect(cv, &div, with_alpha(kDivider, dt * fade));

        if (!alg_widget_is_visible(pathEdit)) {
            const alg_rect fakeEdit{296.0f + spPathShake.value, 308.0f, 330.0f, 32.0f};
            alg_canvas_fill_round_rect(cv, &fakeEdit, 7.0f, with_alpha(kCanvasBg, dt * fade));
            alg_canvas_stroke_round_rect(cv, &fakeEdit, 7.0f, with_alpha(rgba(213, 223, 219), dt * fade), 1.0f);
            draw_text_w(cv, owner, previewPath.c_str(), {fakeEdit.x + 10.0f, fakeEdit.y, fakeEdit.w - 20.0f, 32.0f},
                        with_alpha(kInkPrimary, dt * fade), 11.5f, 400);
        }

        // Crisp flat Browse button with hover & press feedback
        const auto br = rectBrowse();
        const float bh = clampf(spBrowseHover.value, 0.0f, 1.0f);
        const float bp = clampf(spBrowsePress.value, 0.0f, 1.0f);
        const float bsc = 1.0f - bp * 0.04f;
        alg_canvas_push_scale(cv, bsc, bsc, br.x + br.w * 0.5f, br.y + br.h * 0.5f);
        alg_canvas_fill_round_rect(cv, &br, 7.0f,
                                   with_alpha(lerp_color(kSurfaceSub, rgba(236, 243, 240), bh), dt * fade));
        alg_canvas_stroke_round_rect(cv, &br, 7.0f,
                                     with_alpha(lerp_color(rgba(212, 222, 218), kBorderHover, bh), dt * fade), 1.0f);
        draw_text_w(cv, owner, "浏览…", br, with_alpha(kInkPrimary, dt * fade), 11.8f, 500, ALG_ALIGN_CENTER);
        alg_canvas_pop_scale(cv);
    }
    alg_canvas_pop_clip(cv);

    // Calm flat footnote strip filling collapsed space naturally (cross-fades out smoothly on expand)
    const float trustA = clampf(1.0f - dt * 2.0f, 0.0f, 1.0f) * fade;
    if (trustA > 0.02f) {
        const alg_rect trust{kStageX, 310.0f, kStageW, 36.0f};
        alg_canvas_fill_round_rect(cv, &trust, 8.0f, with_alpha(kSideBg, trustA));
        alg_canvas_stroke_round_rect(cv, &trust, 8.0f, with_alpha(rgba(234, 239, 237), trustA), 1.0f);
        draw_icon_shield(cv, trust.x + 12.0f, trust.y + 10.5f, 15.0f, with_alpha(kAccent, trustA));
        std::string trustMsg;
        if (targetHasExistingInstall) {
            trustMsg = existingVersionUtf8.empty()
                           ? "已检测到现有易镜安装，将覆盖更新并保留个人文件、ecom 与配置"
                           : ("检测到已安装 v" + existingVersionUtf8 + "，将覆盖升级并保留个人文件、ecom 与配置");
        } else {
            trustMsg = "自动写入当前用户 OPENEASY_HOME 以便后续升级定位，可随时卸载";
        }
        draw_text_w(cv, owner, trustMsg.c_str(),
                    {trust.x + 34.0f, trust.y, trust.w - 44.0f, trust.h}, with_alpha(kInkBody, trustA), 11.3f,
                    400);
    }

    // Bottom bar
    paintLinkWithUnderline(cv, owner, rectNotes(), "安装说明", spNotesHover.value, false);
    paintPrimaryCta(cv, owner, targetHasExistingInstall ? "覆盖升级" : "开始安装", true);

    alg_canvas_pop_translation(cv);
}

// Crisp #150 Rolling Counter tabular odometer (pure ink, zero gradient glow)
void App::paintRollingPercent(alg_canvas *cv, alg_widget owner, float x, float y, float value) {
    const float v = clampf(value, 0.0f, 100.0f);
    const int whole = static_cast<int>(std::floor(v + 0.0001f));
    const int digits = (whole >= 100) ? 3 : (whole >= 10 ? 2 : 1);
    const float digitW = 26.5f;
    const float digitH = 48.0f;
    const float divs[3] = {100.0f, 10.0f, 1.0f};
    const int startSlot = 3 - digits;

    float cursorX = x;
    for (int s = startSlot; s < 3; ++s) {
        const float d = divs[s];
        float pos = v / d;
        if (s < 2) {
            const float rem = std::fmod(v, d);
            const float carry = clampf(rem - (d - 1.0f), 0.0f, 1.0f);
            pos = std::floor(v / d) + carry;
        }
        const int cur = static_cast<int>(std::floor(pos)) % 10;
        const int nxt = (cur + 1) % 10;
        const float frac = pos - std::floor(pos);

        const alg_rect slot{cursorX, y, digitW, digitH};
        alg_canvas_push_clip_rect(cv, &slot);
        char c0[2] = {static_cast<char>('0' + cur), '\0'};
        char c1[2] = {static_cast<char>('0' + nxt), '\0'};
        const alg_rect r0{slot.x, slot.y - frac * digitH, digitW, digitH};
        const alg_rect r1{slot.x, slot.y + (1.0f - frac) * digitH, digitW, digitH};
        draw_text_w(cv, owner, c0, r0, kInkPrimary, 40.0f, 600, ALG_ALIGN_CENTER);
        if (frac > 0.01f) draw_text_w(cv, owner, c1, r1, kInkPrimary, 40.0f, 600, ALG_ALIGN_CENTER);
        alg_canvas_pop_clip(cv);
        cursorX += digitW;
    }
    draw_text_w(cv, owner, "%", {cursorX + 4.0f, y + 15.0f, 22.0f, 26.0f}, kAccent, 18.0f, 600);
}

void App::paintInstallingPage(alg_canvas *cv, alg_widget owner, float fade) {
    const float dx = (1.0f - fade) * 10.0f;
    alg_canvas_push_translation(cv, dx, 0.0f);

    // Clean flat status indicator dot (gentle opacity breath, zero neon halo)
    const float breath = preview ? 1.0f : (0.55f + 0.45f * std::sin(timeS * 3.2f));
    const alg_rect pDot{kStageX + 1.0f, 40.0f, 6.0f, 6.0f};
    alg_canvas_fill_ellipse(cv, &pDot, with_alpha(kAccent, breath * fade));
    draw_text_w(cv, owner, is_deploy_cancelled() ? "正在取消" : "安装中", {kStageX + 13.0f, 34.0f, 200.0f, 18.0f},
                with_alpha(kInkMuted, fade), 11.0f, 500);

    const int pct = static_cast<int>(std::lround(clampf(spProgress.value, 0.0f, 100.0f)));
    const char *headline = is_deploy_cancelled() ? "正在取消并清理临时文件…"
                           : pct < 80      ? "正在安装易镜与核心组件"
                           : pct < 98      ? "正在校验安装文件"
                                           : "即将完成安装";
    draw_text_w(cv, owner, headline, {kStageX, 54.0f, kStageW, 28.0f}, with_alpha(kInkPrimary, fade), 21.0f, 600);
    draw_text_w(cv, owner, "请稍候，正在写入文件并检查完整性", {kStageX, 86.0f, kStageW, 20.0f},
                with_alpha(kInkMuted, fade), 12.0f, 400);

    // Crisp rolling percentage + quiet file count badge
    paintRollingPercent(cv, owner, kStageX - 2.0f, 128.0f, spProgress.value);

    char badgeTxt[64];
    std::snprintf(badgeTxt, sizeof(badgeTxt), "共 %d 个文件", release_files);
    const alg_rect badge{kStageX + kStageW - 116.0f, 148.0f, 116.0f, 26.0f};
    alg_canvas_fill_round_rect(cv, &badge, 6.5f, kSideBg);
    alg_canvas_stroke_round_rect(cv, &badge, 6.5f, kBorder, 1.0f);
    draw_text_w(cv, owner, badgeTxt, badge, kInkBody, 11.2f, 500, ALG_ALIGN_CENTER);

    // Clean architectural 6px progress bar (zero outside glow, subtle inner satin sweep)
    const alg_rect track{kStageX, 198.0f, kStageW, 6.0f};
    alg_canvas_fill_round_rect(cv, &track, 3.0f, rgba(232, 238, 235));
    const float prog = clampf(spProgress.value / 100.0f, 0.0f, 1.0f);
    const float fw = std::max(prog > 0.005f ? 8.0f : 0.0f, track.w * prog);
    if (fw > 0.5f) {
        const alg_rect fill{track.x, track.y, fw, track.h};
        alg_canvas_fill_round_rect(cv, &fill, 3.0f, kAccent);

        alg_canvas_push_clip_round_rect(cv, &fill, 3.0f);
        const float sx = lerpf(track.x - 48.0f, track.x + fw + 24.0f, std::fmod(timeS * 0.6f, 1.0f));
        const alg_point sheen[4] = {
            {sx, track.y}, {sx + 34.0f, track.y}, {sx + 26.0f, track.y + track.h}, {sx - 8.0f, track.y + track.h},
        };
        alg_canvas_fill_polygon(cv, sheen, 4, rgba(255, 255, 255, 62));
        alg_canvas_pop_clip(cv);
    }

    // Plain structured info card (flat hairline border, natural clear wording)
    const alg_rect card{kStageX, 228.0f, kStageW, 120.0f};
    alg_canvas_fill_round_rect(cv, &card, 10.0f, kSurfaceSub);
    alg_canvas_stroke_round_rect(cv, &card, 10.0f, kBorder, 1.0f);

    const std::string targetStr = middle_ellipsis_utf8(dest.empty() ? default_path().native() : dest.native(), 36);
    const char *rowKeys[3] = {"安装位置", "文件校验", "安装范围"};
    const char *rowVals[3] = {targetStr.c_str(), "逐文件完整性校验", "仅当前用户，不修改系统 PATH"};
    for (int i = 0; i < 3; ++i) {
        const float ry = card.y + 11.0f + static_cast<float>(i) * 34.0f;
        if (i > 0) {
            const alg_rect sep{card.x + 14.0f, ry - 4.0f, card.w - 28.0f, 1.0f};
            alg_canvas_fill_rect(cv, &sep, kDivider);
        }
        draw_text_w(cv, owner, rowKeys[i], {card.x + 16.0f, ry, 76.0f, 26.0f}, kInkMuted, 11.5f, 500);
        draw_text_w(cv, owner, rowVals[i], {card.x + 96.0f, ry, card.w - 112.0f, 26.0f}, kInkPrimary, 11.8f, 400,
                    ALG_ALIGN_RIGHT);
    }

    // Flat secondary Cancel button with hover danger tint & tactile press
    const auto cr = rectCancel();
    const float ch = clampf(spCancelHover.value, 0.0f, 1.0f);
    const float cp = clampf(spCancelPress.value, 0.0f, 1.0f);
    const float csc = 1.0f - cp * 0.035f;
    alg_canvas_push_scale(cv, csc, csc, cr.x + cr.w * 0.5f, cr.y + cr.h * 0.5f);
    alg_canvas_fill_round_rect(cv, &cr, 8.0f, lerp_color(kCanvasBg, rgba(254, 243, 243), ch));
    alg_canvas_stroke_round_rect(cv, &cr, 8.0f, lerp_color(rgba(212, 222, 218), rgba(235, 168, 168), ch), 1.0f);
    draw_text_w(cv, owner, is_deploy_cancelled() ? "正在取消" : "取消安装", cr, lerp_color(kInkBody, kDanger, ch), 12.6f,
                500, ALG_ALIGN_CENTER);
    alg_canvas_pop_scale(cv);

    alg_canvas_pop_translation(cv);
}

void App::paintDonePage(alg_canvas *cv, alg_widget owner, float fade) {
    const float dx = (1.0f - fade) * 10.0f;
    alg_canvas_push_translation(cv, dx, 0.0f);

    // Flat crisp completion check badge + restrained geometric radial ticks (Apple style, zero glow)
    const float bx = kStageX + 20.0f;
    const float by = 64.0f;
    const float chkT = clampf(spDoneCheck.value, 0.0f, 1.0f);

    if (burstAge < 0.72f) {
        const float ct = clampf(burstAge / 0.72f, 0.0f, 1.0f);
        const float ease = 1.0f - (1.0f - ct) * (1.0f - ct) * (1.0f - ct);
        const float alpha = clampf(1.0f - ct * ct, 0.0f, 1.0f);
        for (int k = 0; k < 8; ++k) {
            const float ang = static_cast<float>(k) * (kPi * 0.25f) + 0.39f;
            const float r0 = 23.0f + ease * 11.0f;
            const float r1 = r0 + (1.0f - ct * 0.65f) * 6.0f;
            algui::PathBuilder tick;
            tick.move_to(bx + std::cos(ang) * r0, by + std::sin(ang) * r0)
                .line_to(bx + std::cos(ang) * r1, by + std::sin(ang) * r1);
            stroke_path(cv, tick, with_alpha(kAccent, alpha * 0.85f), 1.6f);
        }
    }
    draw_flat_check(cv, bx, by, 19.0f, chkT, rgba(204, 214, 210), kAccent);

    draw_text_w(cv, owner, "安装完成", {kStageX + 54.0f, 41.0f, 340.0f, 28.0f}, with_alpha(kInkPrimary, fade),
                21.0f, 600);
    draw_text_w(cv, owner, OE_IDE " " OE_IDE_EN " 已安装到您的电脑", {kStageX + 54.0f, 70.0f, 350.0f, 20.0f},
                with_alpha(kInkMuted, fade), 12.0f, 400);

    // Installed directory strip + interactive kinetic-arrow 打开目录 button
    const alg_rect pChip{kStageX, 112.0f, kStageW, 36.0f};
    alg_canvas_fill_round_rect(cv, &pChip, 8.5f, kSideBg);
    alg_canvas_stroke_round_rect(cv, &pChip, 8.5f, kBorder, 1.0f);
    draw_icon_folder(cv, pChip.x + 12.0f, pChip.y + 10.5f, 15.0f, kAccent);
    const std::string donePath = middle_ellipsis_utf8(dest.empty() ? default_path().native() : dest.native(), 38);
    draw_text_w(cv, owner, donePath.c_str(), {pChip.x + 34.0f, pChip.y, 286.0f, pChip.h}, kInkPrimary, 11.8f, 500);

    const auto fr = rectOpenFolder();
    const float fh = clampf(spFolderHover.value, 0.0f, 1.0f);
    const float fp = clampf(spFolderPress.value, 0.0f, 1.0f);
    const float fsc = 1.0f - fp * 0.04f;
    alg_canvas_push_scale(cv, fsc, fsc, fr.x + fr.w * 0.5f, fr.y + fr.h * 0.5f);
    if (fh > 0.02f) alg_canvas_fill_round_rect(cv, &fr, 6.0f, with_alpha(kAccentSoft, fh));
    const alg_color fcol = lerp_color(kAccent, kAccentHover, fh);
    draw_text_w(cv, owner, "打开目录", {fr.x + 8.0f, fr.y, 54.0f, fr.h}, fcol, 11.5f, 600, ALG_ALIGN_LEFT);
    // Kinetic diagonal arrow (↗) glides cleanly up-right on hover
    const float ax = fr.x + 69.0f + fh * 1.8f;
    const float ay = fr.y + fr.h * 0.5f - fh * 1.8f;
    algui::PathBuilder diag;
    diag.move_to(ax - 3.5f, ay + 3.5f)
        .line_to(ax + 3.2f, ay - 3.2f)
        .move_to(ax - 1.2f, ay - 3.2f)
        .line_to(ax + 3.2f, ay - 3.2f)
        .line_to(ax + 3.2f, ay + 1.2f);
    stroke_path(cv, diag, fcol, 1.4f);
    alg_canvas_pop_scale(cv);

    // 3 Staggered Flat Toggle Cards with macOS/iOS thumb-stretch switches
    static constexpr const char *kOptT[3] = {"创建桌面快捷方式", "添加到开始菜单", "立即启动" OE_IDE};
    static constexpr const char *kOptS[3] = {"在桌面创建快捷方式", "添加到开始菜单便于启动",
                                             "关闭安装程序后立即打开易镜"};
    const ULONGLONG now = GetTickCount64();
    for (int i = 0; i < 3; ++i) {
        float stagger = 1.0f;
        if (!preview && doneTick != 0) {
            const float raw = clampf((static_cast<float>(now - doneTick) - static_cast<float>(i) * 45.0f) / 220.0f,
                                     0.0f, 1.0f);
            const float u = 1.0f - raw;
            stagger = 1.0f - u * u * u;
        }
        const auto base = rectDoneRow(i);
        const alg_rect r{base.x, base.y + (1.0f - stagger) * 10.0f, base.w, base.h};
        const float hv = clampf(spDoneRowHover[i].value, 0.0f, 1.0f);
        const float pr = clampf(spDoneRowPress[i].value, 0.0f, 1.0f);
        const float on = clampf(spDoneOpt[i].value, 0.0f, 1.0f);
        const float rsc = 1.0f - pr * 0.008f;

        alg_canvas_push_scale(cv, rsc, rsc, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
        alg_canvas_fill_round_rect(cv, &r, 9.5f,
                                   with_alpha(lerp_color(kCanvasBg, rgba(249, 251, 250), hv), stagger));
        alg_canvas_stroke_round_rect(cv, &r, 9.5f, with_alpha(lerp_color(kBorder, kBorderHover, hv), stagger),
                                     1.0f);

        draw_text_w(cv, owner, kOptT[i], {r.x + 15.0f, r.y + 6.0f, 290.0f, 19.0f},
                    with_alpha(kInkPrimary, stagger), 12.8f, 600);
        draw_text_w(cv, owner, kOptS[i], {r.x + 15.0f, r.y + 25.0f, 290.0f, 15.0f},
                    with_alpha(kInkMuted, stagger), 10.8f, 400);

        const alg_rect sw{r.x + r.w - 52.0f, r.y + (r.h - 21.0f) * 0.5f, 37.0f, 21.0f};
        draw_pill_switch(cv, sw, on, pr);
        alg_canvas_pop_scale(cv);
    }

    paintLinkWithUnderline(cv, owner, rectManager(), "工具链管理器", spMgrHover.value, true);
    paintPrimaryCta(cv, owner, optDone[2] ? "完成并启动" : "完成", optDone[2]);

    alg_canvas_pop_translation(cv);
}

void App::paintStage(alg_canvas *cv, alg_widget owner) {
    const alg_rect rightBg{kSideW, 0.0f, static_cast<float>(kWinW) - kSideW, static_cast<float>(kWinH)};
    alg_canvas_fill_rect(cv, &rightBg, kCanvasBg);

    paintSidebar(cv, owner);
    paintWindowControls(cv);

    const float fade = clampf(spPageFade.value, 0.0f, 1.0f);
    if (page == Page::Choose) paintChoosePage(cv, owner, fade);
    else if (page == Page::Installing) paintInstallingPage(cv, owner, fade);
    else paintDonePage(cv, owner, fade);

    // Crisp 1px architectural window hairline
    const alg_rect outer{0.5f, 0.5f, static_cast<float>(kWinW) - 1.0f, static_cast<float>(kWinH) - 1.0f};
    alg_canvas_stroke_rect(cv, &outer, rgba(218, 226, 222), 1.0f);
}

void App::paintModal(alg_canvas *cv, alg_widget owner) {
    const float mt = clampf(spModal.value, 0.0f, 1.0f);
    if (mt <= 0.01f) return;

    // Restrained architectural backdrop blur + calm neutral dim
    const alg_rect full{0.0f, 0.0f, static_cast<float>(kWinW), static_cast<float>(kWinH)};
    alg_layer_filter_desc frost{};
    frost.struct_size = sizeof(frost);
    frost.flags = ALG_FILTER_BACKDROP | ALG_FILTER_BLUR;
    frost.opacity = 1.0f;
    frost.blur_sigma_x = 6.0f * mt;
    frost.blur_sigma_y = 6.0f * mt;
    alg_canvas_push_clip_rect(cv, &full);
    alg_canvas_push_filter_layer(cv, &full, &frost);
    alg_canvas_pop_layer(cv);
    alg_canvas_fill_rect(cv, &full, rgba(17, 25, 22, static_cast<uint8_t>(68 * mt)));
    alg_canvas_pop_clip(cv);

    const auto card = rectModalCard();
    const float cx = card.x + card.w * 0.5f;
    const float cy = card.y + card.h * 0.5f;
    const float sc = lerpf(0.95f, 1.0f, mt);

    alg_canvas_push_scale(cv, sc, sc, cx, cy);
    draw_soft_neutral_shadow(cv, card, 12.0f, 10.0f, 14.0f, static_cast<uint8_t>(52 * mt));
    alg_canvas_fill_round_rect(cv, &card, 12.0f, with_alpha(kCanvasBg, mt));
    alg_canvas_stroke_round_rect(cv, &card, 12.0f, with_alpha(kBorder, mt), 1.0f);

    draw_text_w(cv, owner, "安装说明", {card.x + 26.0f, card.y + 22.0f, card.w - 52.0f, 24.0f},
                with_alpha(kInkPrimary, mt), 16.0f, 600);
    const alg_rect sep{card.x + 26.0f, card.y + 54.0f, card.w - 52.0f, 1.0f};
    alg_canvas_fill_rect(cv, &sep, with_alpha(kDivider, mt));

    char b0[220];
    std::snprintf(b0, sizeof(b0), "自动定位已有安装或 OPENEASY_HOME（约 %.2f GB），也可手动修改。",
                  static_cast<double>(installed_size) / 1e9);
    const char *titles[3] = {"安装位置", "目标平台工具链", "后续管理"};
    const char *bodies[3] = {
        b0,
        "勾选平台后安装结束会检查缺项，下载前会展示清单供您确认。",
        "也可暂不勾选，后续随时在易镜「工具 → 工具链管理器」中安装。",
    };
    for (int i = 0; i < 3; ++i) {
        const float iy = card.y + 72.0f + static_cast<float>(i) * 58.0f;
        const alg_rect numR{card.x + 26.0f, iy + 2.0f, 22.0f, 22.0f};
        alg_canvas_fill_ellipse(cv, &numR, with_alpha(kAccentSoft, mt));
        char nbuf[4];
        std::snprintf(nbuf, sizeof(nbuf), "%d", i + 1);
        draw_text_w(cv, owner, nbuf, numR, with_alpha(kAccent, mt), 11.2f, 600, ALG_ALIGN_CENTER);
        draw_text_w(cv, owner, titles[i], {card.x + 58.0f, iy, card.w - 84.0f, 19.0f},
                    with_alpha(kInkPrimary, mt), 12.6f, 600);
        draw_text_w(cv, owner, bodies[i], {card.x + 58.0f, iy + 20.0f, card.w - 84.0f, 20.0f},
                    with_alpha(kInkMuted, mt), 11.5f, 400);
    }

    const auto okR = rectModalOk();
    const float oh = clampf(spModalOkHover.value, 0.0f, 1.0f);
    const float op = clampf(spModalOkPress.value, 0.0f, 1.0f);
    const float osc = 1.0f - op * 0.035f;
    alg_canvas_push_scale(cv, osc, osc, okR.x + okR.w * 0.5f, okR.y + okR.h * 0.5f);
    alg_canvas_fill_round_rect(cv, &okR, 8.0f,
                               with_alpha(lerp_color(lerp_color(kAccent, kAccentHover, oh), kAccentPress, op), mt));
    draw_text_w(cv, owner, "我知道了", okR, with_alpha(rgba(255, 255, 255), mt), 12.6f, 600, ALG_ALIGN_CENTER);
    alg_canvas_pop_scale(cv);

    alg_canvas_pop_scale(cv);
}

} // namespace setup
