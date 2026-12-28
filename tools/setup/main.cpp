#include "shell.h"
#include "../../branding/product.h"
#include "../../branding/window_icon.h"
#include "release.h"
#include <algui/algui.hpp>
#include <algui/algui_extras.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

extern "C" bool setup_payload_ex(bool, bool, const char *, const char *, uint64_t, bool (*)(uint64_t, uint64_t), char *,
                                 size_t);

namespace {
constexpr float kPi = 3.14159265358979323846f;
constexpr int kWinW = 740;
constexpr int kWinH = 488;
constexpr float kSideW = 248.0f;
constexpr float kStageX = 284.0f;
constexpr float kStageW = 420.0f;

std::atomic_int g_percent{};
std::atomic_bool g_cancel{};

bool progress_cb(uint64_t done, uint64_t total) {
    if (total > 0) g_percent = static_cast<int>(done * 100 / total);
    return !g_cancel.load();
}

bool deploy(const fs::path &path, bool remove, bool overwrite, std::string &error) {
    if (running(path)) {
        error = "请先关闭此目录下正在运行的易镜及相关程序。";
        return false;
    }
    char message[2048]{};
    const bool ok = setup_payload_ex(remove, overwrite, utf8(path.native()).c_str(), index_hash, installed_size,
                                     progress_cb, message, sizeof(message));
    error = message;
    return ok;
}

constexpr alg_color rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) { return alg_color{r, g, b, a}; }
inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }

inline alg_color lerp_color(alg_color a, alg_color b, float t) {
    t = clampf(t, 0.0f, 1.0f);
    return alg_color{
        static_cast<uint8_t>(std::lround(lerpf(static_cast<float>(a.r), static_cast<float>(b.r), t))),
        static_cast<uint8_t>(std::lround(lerpf(static_cast<float>(a.g), static_cast<float>(b.g), t))),
        static_cast<uint8_t>(std::lround(lerpf(static_cast<float>(a.b), static_cast<float>(b.b), t))),
        static_cast<uint8_t>(std::lround(lerpf(static_cast<float>(a.a), static_cast<float>(b.a), t))),
    };
}

inline alg_color with_alpha(alg_color c, float mul) {
    c.a = static_cast<uint8_t>(std::lround(clampf(static_cast<float>(c.a) * mul, 0.0f, 255.0f)));
    return c;
}

inline bool pt_in(const alg_rect &r, float x, float y) {
    return x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h;
}

inline alg_layer_filter_desc make_blur(float sigma, float opacity = 1.0f) {
    alg_layer_filter_desc d{};
    d.struct_size = sizeof(d);
    d.flags = ALG_FILTER_BLUR | ALG_FILTER_OPACITY;
    d.opacity = opacity;
    d.blur_sigma_x = sigma;
    d.blur_sigma_y = sigma;
    return d;
}

// Restraint palette — calm architectural neutrals + disciplined forest-jade accent (zero neon / zero bloom)
constexpr alg_color kSideBg = rgba(246, 248, 247);      // #F6F8F7 matte mineral sidebar
constexpr alg_color kCanvasBg = rgba(255, 255, 255);    // #FFFFFF pure paper canvas
constexpr alg_color kSurfaceSub = rgba(248, 250, 249);  // #F8FAF9 subtle recessed well
constexpr alg_color kDivider = rgba(230, 236, 233);     // #E6ECE9 structural hairline
constexpr alg_color kBorder = rgba(224, 231, 227);      // #E0E7E3 card idle border
constexpr alg_color kBorderHover = rgba(190, 203, 197); // #BECBC5 card hover border
constexpr alg_color kInkPrimary = rgba(17, 25, 22);     // #111916 primary ink
constexpr alg_color kInkBody = rgba(66, 80, 74);        // #42504A secondary body
constexpr alg_color kInkMuted = rgba(112, 127, 121);    // #707F79 caption / hint
constexpr alg_color kInkFaint = rgba(154, 168, 162);    // #9AA8A2 inactive step
constexpr alg_color kAccent = rgba(15, 138, 98);        // #0F8A62 disciplined forest jade
constexpr alg_color kAccentHover = rgba(12, 120, 85);   // #0C7855 hover press state
constexpr alg_color kAccentPress = rgba(9, 102, 72);    // #096648 pressed state
constexpr alg_color kAccentTint = rgba(241, 249, 245);  // #F1F9F5 selected flat wash
constexpr alg_color kAccentSoft = rgba(223, 242, 233);  // #DFF2E9 icon well / badge fill
constexpr alg_color kDanger = rgba(208, 52, 52);        // #D03434 restrained danger red

inline void stroke_path(alg_canvas *cv, const algui::PathBuilder &p, alg_color col, float width,
                        float trim_s = -1.0f, float trim_e = 1.0f) {
    alg_path_stroke_desc sd{};
    sd.struct_size = sizeof(sd);
    sd.width = width;
    sd.cap = ALG_CAP_ROUND;
    sd.join = ALG_JOIN_ROUND;
    if (trim_s >= 0.0f) {
        sd.trim_enable = 1;
        sd.trim_start = clampf(trim_s, 0.0f, 1.0f);
        sd.trim_end = clampf(trim_e, 0.0f, 1.0f);
    }
    sd.glow_sigma = 0.0f;
    p.stroke(cv, col, &sd);
}

inline algui::PathBuilder circle_path(float cx, float cy, float r) {
    const float k = r * 0.55228475f;
    algui::PathBuilder p;
    p.move_to(cx, cy - r)
        .cubic_to(cx + k, cy - r, cx + r, cy - k, cx + r, cy)
        .cubic_to(cx + r, cy + k, cx + k, cy + r, cx, cy + r)
        .cubic_to(cx - k, cy + r, cx - r, cy + k, cx - r, cy)
        .cubic_to(cx - r, cy - k, cx - k, cy - r, cx, cy - r)
        .close();
    return p;
}

inline algui::PathBuilder round_rect_path(const alg_rect &r, float rad) {
    const float cr = std::min(rad, std::min(r.w * 0.5f, r.h * 0.5f));
    const float x0 = r.x, y0 = r.y, x1 = r.x + r.w, y1 = r.y + r.h;
    const float cx = (x0 + x1) * 0.5f;
    algui::PathBuilder p;
    p.move_to(cx, y0)
        .line_to(x1 - cr, y0)
        .quad_to(x1, y0, x1, y0 + cr)
        .line_to(x1, y1 - cr)
        .quad_to(x1, y1, x1 - cr, y1)
        .line_to(x0 + cr, y1)
        .quad_to(x0, y1, x0, y1 - cr)
        .line_to(x0, y0 + cr)
        .quad_to(x0, y0, x0 + cr, y0)
        .line_to(cx, y0)
        .close();
    return p;
}

inline void draw_text_w(alg_canvas *cv, alg_widget owner, const char *text, const alg_rect &r, alg_color col,
                        float size_pt, int32_t weight = 400, alg_halign h = ALG_ALIGN_LEFT,
                        alg_valign v = ALG_VALIGN_MIDDLE) {
    if (!text || !text[0] || col.a == 0) return;
    alg_text_effect_desc fx{};
    fx.kind = ALG_TEXT_FX_PLAIN;
    fx.size_pt = size_pt;
    fx.weight = weight;
    fx.fill = col;
    alg_canvas_draw_text_effect(cv, owner, text, &r, h, v, &fx);
}

inline void draw_soft_neutral_shadow(alg_canvas *cv, const alg_rect &r, float rad, float dy, float sigma,
                                     uint8_t alpha) {
    if (alpha == 0) return;
    const float pad = sigma * 3.0f + 4.0f;
    const alg_rect sr{r.x, r.y + dy, r.w, r.h};
    const alg_rect lb{sr.x - pad, sr.y - pad, sr.w + pad * 2.0f, sr.h + pad * 2.0f};
    const auto flt = make_blur(sigma, 1.0f);
    alg_canvas_push_filter_layer(cv, &lb, &flt);
    alg_canvas_fill_round_rect(cv, &sr, rad, rgba(17, 25, 22, alpha));
    alg_canvas_pop_layer(cv);
}

std::string middle_ellipsis_utf8(const std::wstring &src, size_t max_chars) {
    if (src.size() <= max_chars || max_chars < 12) return utf8(src);
    const size_t head = (max_chars - 1) * 9 / 20;
    const size_t tail = max_chars - 1 - head;
    return utf8(src.substr(0, head) + L"…" + src.substr(src.size() - tail));
}

alg_image resource_image(alg_engine engine, int id) {
    auto module = GetModuleHandleW(nullptr);
    auto res = FindResourceW(module, MAKEINTRESOURCEW(id), RT_RCDATA);
    if (!res) return 0;
    auto data = LoadResource(module, res);
    return data ? alg_image_load_memory(engine, LockResource(data), SizeofResource(module, res)) : 0;
}

// ---- Crisp 1.5px Vector Iconography ----
void draw_icon_windows(alg_canvas *cv, float x, float y, float s, alg_color col) {
    const float g = s * 0.12f;
    const float h = (s - g) * 0.5f;
    const float rad = std::max(1.2f, s * 0.08f);
    const alg_rect q[4] = {
        {x, y, h, h},
        {x + h + g, y, h, h},
        {x, y + h + g, h, h},
        {x + h + g, y + h + g, h, h},
    };
    for (const auto &r : q) alg_canvas_fill_round_rect(cv, &r, rad, col);
}

void draw_icon_linux(alg_canvas *cv, float x, float y, float s, alg_color col) {
    const alg_rect frame{x, y + s * 0.09f, s, s * 0.82f};
    alg_canvas_stroke_round_rect(cv, &frame, 3.5f, col, 1.55f);
    algui::PathBuilder p;
    p.move_to(x + s * 0.25f, y + s * 0.36f)
        .line_to(x + s * 0.44f, y + s * 0.52f)
        .line_to(x + s * 0.25f, y + s * 0.68f)
        .move_to(x + s * 0.52f, y + s * 0.68f)
        .line_to(x + s * 0.76f, y + s * 0.68f);
    stroke_path(cv, p, col, 1.6f);
}

void draw_icon_android(alg_canvas *cv, float x, float y, float s, alg_color col) {
    const float cx = x + s * 0.5f;
    const float cy = y + s * 0.65f;
    const float r = s * 0.42f;
    algui::PathBuilder dome;
    dome.move_to(cx - r, cy)
        .cubic_to(cx - r, cy - r * 1.05f, cx + r, cy - r * 1.05f, cx + r, cy)
        .line_to(cx - r, cy)
        .close();
    stroke_path(cv, dome, col, 1.55f);
    algui::PathBuilder ant;
    ant.move_to(cx - r * 0.48f, cy - r * 0.76f)
        .line_to(cx - r * 0.76f, cy - r * 1.15f)
        .move_to(cx + r * 0.48f, cy - r * 0.76f)
        .line_to(cx + r * 0.76f, cy - r * 1.15f);
    stroke_path(cv, ant, col, 1.45f);
    const alg_rect e1{cx - r * 0.42f - 1.35f, cy - r * 0.38f - 1.35f, 2.7f, 2.7f};
    const alg_rect e2{cx + r * 0.42f - 1.35f, cy - r * 0.38f - 1.35f, 2.7f, 2.7f};
    alg_canvas_fill_ellipse(cv, &e1, col);
    alg_canvas_fill_ellipse(cv, &e2, col);
}

void draw_icon_folder(alg_canvas *cv, float x, float y, float s, alg_color col) {
    algui::PathBuilder p;
    p.move_to(x + 1.0f, y + s * 0.24f)
        .line_to(x + s * 0.38f, y + s * 0.24f)
        .line_to(x + s * 0.50f, y + s * 0.38f)
        .line_to(x + s - 1.0f, y + s * 0.38f)
        .line_to(x + s - 1.0f, y + s * 0.86f)
        .line_to(x + 1.0f, y + s * 0.86f)
        .close();
    stroke_path(cv, p, col, 1.45f);
}

void draw_icon_shield(alg_canvas *cv, float x, float y, float s, alg_color col) {
    const float cx = x + s * 0.5f;
    algui::PathBuilder p;
    p.move_to(cx, y + s * 0.08f)
        .line_to(x + s * 0.88f, y + s * 0.24f)
        .line_to(x + s * 0.84f, y + s * 0.58f)
        .cubic_to(x + s * 0.80f, y + s * 0.78f, cx + s * 0.14f, y + s * 0.90f, cx, y + s * 0.94f)
        .cubic_to(cx - s * 0.14f, y + s * 0.90f, x + s * 0.20f, y + s * 0.78f, x + s * 0.16f, y + s * 0.58f)
        .line_to(x + s * 0.12f, y + s * 0.24f)
        .close();
    stroke_path(cv, p, col, 1.35f);
    algui::PathBuilder chk;
    chk.move_to(cx - s * 0.18f, y + s * 0.52f)
        .line_to(cx - s * 0.03f, y + s * 0.66f)
        .line_to(cx + s * 0.22f, y + s * 0.38f);
    stroke_path(cv, chk, col, 1.35f);
}

void draw_icon_info(alg_canvas *cv, float cx, float cy, float r, alg_color col) {
    stroke_path(cv, circle_path(cx, cy, r), col, 1.3f);
    const alg_rect dot{cx - 0.9f, cy - r * 0.52f, 1.8f, 1.8f};
    alg_canvas_fill_ellipse(cv, &dot, col);
    algui::PathBuilder stem;
    stem.move_to(cx, cy - r * 0.10f).line_to(cx, cy + r * 0.48f);
    stroke_path(cv, stem, col, 1.4f);
}

void draw_icon_layers(alg_canvas *cv, float cx, float cy, float r, alg_color col) {
    algui::PathBuilder top;
    top.move_to(cx, cy - r * 0.76f)
        .line_to(cx + r * 0.86f, cy - r * 0.26f)
        .line_to(cx, cy + r * 0.24f)
        .line_to(cx - r * 0.86f, cy - r * 0.26f)
        .close();
    stroke_path(cv, top, col, 1.3f);
    algui::PathBuilder mid;
    mid.move_to(cx - r * 0.80f, cy + r * 0.24f)
        .line_to(cx, cy + r * 0.70f)
        .line_to(cx + r * 0.80f, cy + r * 0.24f);
    stroke_path(cv, mid, col, 1.3f);
}

// Flat crisp #03 Check Morph — zero outer glow, pure geometric precision
void draw_flat_check(alg_canvas *cv, float cx, float cy, float r, float t, alg_color ring_off, alg_color fill_on) {
    const float ct = clampf(t, 0.0f, 1.0f);
    if (ct < 0.98f) {
        stroke_path(cv, circle_path(cx, cy, r), with_alpha(ring_off, 1.0f - ct * 0.7f), 1.35f);
    }
    if (ct > 0.02f) {
        const float sc = clampf((ct - 0.04f) / 0.96f, 0.0f, 1.0f);
        const float fr = r * (0.45f + 0.55f * sc);
        const alg_rect fr_r{cx - fr, cy - fr, fr * 2.0f, fr * 2.0f};
        alg_canvas_fill_ellipse(cv, &fr_r, with_alpha(fill_on, sc));
        algui::PathBuilder chk;
        chk.move_to(cx - r * 0.40f, cy + r * 0.03f)
            .line_to(cx - r * 0.10f, cy + r * 0.33f)
            .line_to(cx + r * 0.44f, cy - r * 0.28f);
        const float draw_t = clampf((ct - 0.16f) / 0.84f, 0.0f, 1.0f);
        if (draw_t > 0.01f) stroke_path(cv, chk, rgba(255, 255, 255), std::max(1.65f, r * 0.21f), 0.0f, draw_t);
    }
}

// macOS/iOS-grade spring pill switch with tactile press anticipation stretch
void draw_pill_switch(alg_canvas *cv, const alg_rect &r, float t, float pressT) {
    t = clampf(t, 0.0f, 1.0f);
    pressT = clampf(pressT, 0.0f, 1.0f);
    const float rad = r.h * 0.5f;
    const alg_color bg = lerp_color(rgba(210, 220, 216), kAccent, t);
    alg_canvas_fill_round_rect(cv, &r, rad, bg);

    const float pad = 2.5f;
    const float d = r.h - pad * 2.0f;
    const float travelStretch = std::sin(t * kPi) * 3.4f;
    const float holdStretch = pressT * 4.2f;
    const float kw = d + std::max(travelStretch, holdStretch);
    const float xLeft = r.x + pad;
    const float xRight = r.x + r.w - pad - kw;
    const float kx = lerpf(xLeft, xRight, t);
    const alg_rect knob{kx, r.y + pad, kw, d};
    alg_canvas_draw_round_rect_shadow(cv, &knob, d * 0.5f, 0.0f, 1.0f, 2.0f, 0.0f, rgba(17, 25, 22, 34));
    alg_canvas_fill_round_rect(cv, &knob, d * 0.5f, rgba(255, 255, 255));
}

enum class Page { Choose, Installing, Done };

enum HitId {
    kHitNone = 0,
    kHitMin,
    kHitClose,
    kHitCardWin,
    kHitCardLinux,
    kHitCardAndroid,
    kHitLocHeader,
    kHitBrowse,
    kHitNotes,
    kHitPrimary,
    kHitCancel,
    kHitOpenFolder,
    kHitOptDesktop,
    kHitOptStart,
    kHitOptRun,
    kHitManager,
    kHitDrag,
    kHitModalOk,
};

struct App {
    alg_engine engine{};
    alg_window win{};
    HWND hwnd{};
    alg_widget root{}, stage{}, pathEdit{}, modal{};
    alg_image mark{};

    Page page = Page::Choose;
    fs::path dest;
    std::string cachedPathText;
    std::string detectedSourceUtf8;
    std::string existingVersionUtf8;
    bool targetHasExistingInstall{};
    std::thread worker;
    std::atomic_bool ended{};
    bool ok{}, expanded{}, registered{}, preview{}, notesOpen{};
    bool winLayeredActive{};
    std::string error;

    bool optPlatform[3] = {true, false, false};  // Windows, Linux, Android
    bool optDone[3] = {true, true, true};        // Desktop, StartMenu, RunIDE

    // Pointer interaction state
    float mouseX = -100.0f, mouseY = -100.0f;
    bool mouseInside{};
    HitId hoverHit = kHitNone;
    HitId pressedHit = kHitNone;
    HitId modalPressed = kHitNone;

    // Clock & choreography
    ULONGLONG bornTick{}, lastTick{}, doneTick{};
    float timeS = 0.0f;
    float burstAge = 10.0f;

    // Component micro-interaction springs
    alg_spring spIntro{};
    alg_spring spTiltX{};
    alg_spring spTiltY{};
    alg_spring spLogoHover{};
    alg_spring spStep{};
    alg_spring spStepDone[3]{};
    alg_spring spCardSel[3]{};
    alg_spring spCardHover[3]{};
    alg_spring spCardPress[3]{};
    alg_spring spDrawer{};
    alg_spring spLocHover{};
    alg_spring spLocPress{};
    alg_spring spPathShake{};
    alg_spring spBrowseHover{};
    alg_spring spBrowsePress{};
    alg_spring spCtaHover{};
    alg_spring spCtaPress{};
    alg_spring spCtaMagX{};
    alg_spring spCtaMagY{};
    alg_spring spCtaSheen{};
    alg_spring spNotesHover{};
    alg_spring spCancelHover{};
    alg_spring spCancelPress{};
    alg_spring spMgrHover{};
    alg_spring spFolderHover{};
    alg_spring spFolderPress{};
    alg_spring spMinHover{};
    alg_spring spMinPress{};
    alg_spring spCloseHover{};
    alg_spring spClosePress{};
    alg_spring spProgress{};
    alg_spring spDoneCheck{};
    alg_spring spDoneOpt[3]{};
    alg_spring spDoneRowHover[3]{};
    alg_spring spDoneRowPress[3]{};
    alg_spring spModal{};
    alg_spring spModalOkHover{};
    alg_spring spModalOkPress{};
    alg_spring spPageFade{};

    // Single source of truth for geometry
    static alg_rect rectMin() { return {660.0f, 10.0f, 32.0f, 26.0f}; }
    static alg_rect rectClose() { return {696.0f, 10.0f, 32.0f, 26.0f}; }
    static alg_rect rectCard(int i) { return {kStageX + static_cast<float>(i) * 144.0f, 122.0f, 132.0f, 102.0f}; }
    static alg_rect rectLocHeader() { return {kStageX, 240.0f, kStageW, 56.0f}; }
    static alg_rect rectBrowse() { return {634.0f, 308.0f, 58.0f, 32.0f}; }
    static alg_rect rectNotes() { return {kStageX, 412.0f, 88.0f, 30.0f}; }
    static alg_rect rectPrimary() { return {536.0f, 406.0f, 168.0f, 42.0f}; }
    static alg_rect rectCancel() { return {604.0f, 410.0f, 100.0f, 36.0f}; }
    static alg_rect rectOpenFolder() { return {612.0f, 116.0f, 86.0f, 28.0f}; }
    static alg_rect rectDoneRow(int i) { return {kStageX, 166.0f + static_cast<float>(i) * 58.0f, kStageW, 48.0f}; }
    static alg_rect rectManager() { return {kStageX, 412.0f, 118.0f, 30.0f}; }
    static alg_rect rectModalCard() { return {(kWinW - 460.0f) * 0.5f, (kWinH - 312.0f) * 0.5f, 460.0f, 312.0f}; }
    static alg_rect rectModalOk() {
        const auto c = rectModalCard();
        return {c.x + c.w - 116.0f, c.y + c.h - 52.0f, 92.0f, 34.0f};
    }

    void initSprings() {
        alg_spring_init(&spIntro, preview ? 1.0f : 0.0f, 0.34f, 0.88f);
        alg_spring_set_target(&spIntro, 1.0f);
        alg_spring_init(&spTiltX, 0.0f, 0.26f, 0.78f);
        alg_spring_init(&spTiltY, 0.0f, 0.26f, 0.78f);
        alg_spring_init(&spLogoHover, 0.0f, 0.22f, 0.85f);
        alg_spring_init(&spStep, 0.0f, 0.38f, 0.86f);
        for (int i = 0; i < 3; ++i) {
            alg_spring_init(&spStepDone[i], 0.0f, 0.30f, 0.76f);
            alg_spring_init(&spCardSel[i], optPlatform[i] ? 1.0f : 0.0f, 0.26f, 0.72f);
            alg_spring_init(&spCardHover[i], 0.0f, 0.18f, 0.86f);
            alg_spring_init(&spCardPress[i], 0.0f, 0.16f, 0.78f);
            alg_spring_init(&spDoneOpt[i], optDone[i] ? 1.0f : 0.0f, 0.25f, 0.72f);
            alg_spring_init(&spDoneRowHover[i], 0.0f, 0.18f, 0.86f);
            alg_spring_init(&spDoneRowPress[i], 0.0f, 0.15f, 0.82f);
        }
        alg_spring_init(&spDrawer, 0.0f, 0.28f, 0.86f);
        alg_spring_init(&spLocHover, 0.0f, 0.18f, 0.86f);
        alg_spring_init(&spLocPress, 0.0f, 0.16f, 0.80f);
        alg_spring_init(&spPathShake, 0.0f, 0.25f, 0.26f);
        alg_spring_init(&spBrowseHover, 0.0f, 0.18f, 0.86f);
        alg_spring_init(&spBrowsePress, 0.0f, 0.15f, 0.80f);
        alg_spring_init(&spCtaHover, 0.0f, 0.20f, 0.86f);
        alg_spring_init(&spCtaPress, 0.0f, 0.15f, 0.76f);
        alg_spring_init(&spCtaMagX, 0.0f, 0.24f, 0.78f);
        alg_spring_init(&spCtaMagY, 0.0f, 0.24f, 0.78f);
        alg_spring_init(&spCtaSheen, 0.0f, 0.46f, 0.92f);
        alg_spring_init(&spNotesHover, 0.0f, 0.20f, 0.86f);
        alg_spring_init(&spCancelHover, 0.0f, 0.18f, 0.86f);
        alg_spring_init(&spCancelPress, 0.0f, 0.15f, 0.80f);
        alg_spring_init(&spMgrHover, 0.0f, 0.20f, 0.86f);
        alg_spring_init(&spFolderHover, 0.0f, 0.18f, 0.86f);
        alg_spring_init(&spFolderPress, 0.0f, 0.15f, 0.80f);
        alg_spring_init(&spMinHover, 0.0f, 0.16f, 0.88f);
        alg_spring_init(&spMinPress, 0.0f, 0.14f, 0.82f);
        alg_spring_init(&spCloseHover, 0.0f, 0.16f, 0.88f);
        alg_spring_init(&spClosePress, 0.0f, 0.14f, 0.82f);
        alg_spring_init(&spProgress, 0.0f, 0.34f, 0.90f);
        alg_spring_init(&spDoneCheck, 0.0f, 0.36f, 0.72f);
        alg_spring_init(&spModal, 0.0f, 0.22f, 0.86f);
        alg_spring_init(&spModalOkHover, 0.0f, 0.18f, 0.86f);
        alg_spring_init(&spModalOkPress, 0.0f, 0.15f, 0.80f);
        alg_spring_init(&spPageFade, 1.0f, 0.28f, 0.88f);
    }

    void syncEditBounds() {
        if (!pathEdit) return;
        const float dt = clampf(spDrawer.value, 0.0f, 1.0f);
        const bool show = (page == Page::Choose) && !notesOpen && (expanded ? (dt > 0.55f) : (dt > 0.85f));
        const float shake = spPathShake.value;
        alg_rect er{296.0f + shake, 308.0f, 330.0f, 32.0f};
        alg_widget_set_bounds(pathEdit, &er);
        alg_widget_set_visible(pathEdit, show ? 1 : 0);
        if (const char *cur = alg_widget_get_text(pathEdit)) cachedPathText = cur;
    }

    HitId hitTestStage(float x, float y) const {
        if (pt_in(rectClose(), x, y)) return kHitClose;
        if (pt_in(rectMin(), x, y)) return kHitMin;
        if (page == Page::Choose) {
            for (int i = 0; i < 3; ++i) {
                if (pt_in(rectCard(i), x, y)) return static_cast<HitId>(kHitCardWin + i);
            }
            if (pt_in(rectLocHeader(), x, y)) return kHitLocHeader;
            if (expanded && spDrawer.value > 0.65f && pt_in(rectBrowse(), x, y)) return kHitBrowse;
            if (pt_in(rectNotes(), x, y)) return kHitNotes;
            if (pt_in(rectPrimary(), x, y)) return kHitPrimary;
        } else if (page == Page::Installing) {
            if (pt_in(rectCancel(), x, y)) return kHitCancel;
        } else if (page == Page::Done) {
            if (pt_in(rectOpenFolder(), x, y)) return kHitOpenFolder;
            for (int i = 0; i < 3; ++i) {
                if (pt_in(rectDoneRow(i), x, y)) return static_cast<HitId>(kHitOptDesktop + i);
            }
            if (pt_in(rectManager(), x, y)) return kHitManager;
            if (pt_in(rectPrimary(), x, y)) return kHitPrimary;
        }
        if (x < kSideW || y < 44.0f) return kHitDrag;
        return kHitNone;
    }

    void updatePressTargets() {
        const HitId p = notesOpen ? kHitNone : pressedHit;
        alg_spring_set_target(&spMinPress, p == kHitMin ? 1.0f : 0.0f);
        alg_spring_set_target(&spClosePress, p == kHitClose ? 1.0f : 0.0f);
        for (int i = 0; i < 3; ++i) {
            alg_spring_set_target(&spCardPress[i], p == static_cast<HitId>(kHitCardWin + i) ? 1.0f : 0.0f);
            alg_spring_set_target(&spDoneRowPress[i], p == static_cast<HitId>(kHitOptDesktop + i) ? 1.0f : 0.0f);
        }
        alg_spring_set_target(&spLocPress, p == kHitLocHeader ? 1.0f : 0.0f);
        alg_spring_set_target(&spBrowsePress, p == kHitBrowse ? 1.0f : 0.0f);
        alg_spring_set_target(&spCtaPress, p == kHitPrimary ? 1.0f : 0.0f);
        alg_spring_set_target(&spCancelPress, p == kHitCancel ? 1.0f : 0.0f);
        alg_spring_set_target(&spFolderPress, p == kHitOpenFolder ? 1.0f : 0.0f);
    }

    void updateHoverTargets() {
        const HitId h = notesOpen ? kHitNone : hoverHit;
        alg_spring_set_target(&spMinHover, h == kHitMin ? 1.0f : 0.0f);
        alg_spring_set_target(&spCloseHover, h == kHitClose ? 1.0f : 0.0f);
        for (int i = 0; i < 3; ++i) {
            alg_spring_set_target(&spCardHover[i], h == static_cast<HitId>(kHitCardWin + i) ? 1.0f : 0.0f);
            alg_spring_set_target(&spDoneRowHover[i], h == static_cast<HitId>(kHitOptDesktop + i) ? 1.0f : 0.0f);
        }
        alg_spring_set_target(&spLocHover, h == kHitLocHeader ? 1.0f : 0.0f);
        alg_spring_set_target(&spBrowseHover, h == kHitBrowse ? 1.0f : 0.0f);
        alg_spring_set_target(&spNotesHover, h == kHitNotes ? 1.0f : 0.0f);
        alg_spring_set_target(&spCancelHover, h == kHitCancel ? 1.0f : 0.0f);
        alg_spring_set_target(&spMgrHover, h == kHitManager ? 1.0f : 0.0f);
        alg_spring_set_target(&spFolderHover, h == kHitOpenFolder ? 1.0f : 0.0f);

        const bool ctaHot = (h == kHitPrimary) && (page != Page::Installing);
        if (ctaHot && spCtaHover.target < 0.5f) {
            alg_spring_snap(&spCtaSheen, 0.0f);
            alg_spring_set_target(&spCtaSheen, 1.0f);
        }
        alg_spring_set_target(&spCtaHover, ctaHot ? 1.0f : 0.0f);
        if (ctaHot) {
            const auto r = rectPrimary();
            const float nx = clampf((mouseX - (r.x + r.w * 0.5f)) / (r.w * 0.5f), -1.0f, 1.0f);
            const float ny = clampf((mouseY - (r.y + r.h * 0.5f)) / (r.h * 0.5f), -1.0f, 1.0f);
            alg_spring_set_target(&spCtaMagX, nx * 2.4f);
            alg_spring_set_target(&spCtaMagY, ny * 1.6f);
        } else {
            alg_spring_set_target(&spCtaMagX, 0.0f);
            alg_spring_set_target(&spCtaMagY, 0.0f);
        }

        // Tactile 3D perspective tilt on sidebar logo medallion when hovered
        const alg_rect med{124.0f - 44.0f, 102.0f - 44.0f, 88.0f, 88.0f};
        if (mouseInside && !notesOpen && pt_in(med, mouseX, mouseY)) {
            alg_spring_set_target(&spLogoHover, 1.0f);
            alg_spring_set_target(&spTiltX, ((mouseX - 124.0f) / 44.0f) * 10.0f);
            alg_spring_set_target(&spTiltY, ((102.0f - mouseY) / 44.0f) * 9.0f);
        } else {
            alg_spring_set_target(&spLogoHover, 0.0f);
            alg_spring_set_target(&spTiltX, 0.0f);
            alg_spring_set_target(&spTiltY, 0.0f);
        }
    }

    void setNotesOpen(bool open) {
        notesOpen = open;
        modalPressed = kHitNone;
        alg_spring_set_target(&spModalOkPress, 0.0f);
        alg_spring_set_target(&spModal, open ? 1.0f : 0.0f);
        if (preview) alg_spring_snap(&spModal, open ? 1.0f : 0.0f);
        if (modal) alg_widget_set_visible(modal, (open || spModal.value > 0.02f) ? 1 : 0);
        if (open) {
            hoverHit = kHitNone;
            pressedHit = kHitNone;
            alg_widget_set_focus(modal);
        }
        syncEditBounds();
        updatePressTargets();
        updateHoverTargets();
        alg_window_invalidate(win);
    }

    void setPage(Page next) {
        page = next;
        hoverHit = kHitNone;
        pressedHit = kHitNone;
        if (preview) {
            alg_spring_snap(&spPageFade, 1.0f);
        } else {
            alg_spring_snap(&spPageFade, 0.0f);
            alg_spring_set_target(&spPageFade, 1.0f);
        }
        const float stepTarget = (page == Page::Choose) ? 0.0f : (page == Page::Installing ? 1.0f : 2.0f);
        alg_spring_set_target(&spStep, stepTarget);
        alg_spring_set_target(&spStepDone[0], page != Page::Choose ? 1.0f : 0.0f);
        alg_spring_set_target(&spStepDone[1], page == Page::Done ? 1.0f : 0.0f);
        alg_spring_set_target(&spStepDone[2], page == Page::Done ? 1.0f : 0.0f);
        if (preview) {
            alg_spring_snap(&spStep, stepTarget);
            alg_spring_snap(&spStepDone[0], page != Page::Choose ? 1.0f : 0.0f);
            alg_spring_snap(&spStepDone[1], page == Page::Done ? 1.0f : 0.0f);
            alg_spring_snap(&spStepDone[2], page == Page::Done ? 1.0f : 0.0f);
        }
        syncEditBounds();
        updatePressTargets();
        updateHoverTargets();
        alg_window_invalidate(win);
    }

    void toggleLocation() {
        expanded = !expanded;
        alg_spring_set_target(&spDrawer, expanded ? 1.0f : 0.0f);
        if (preview) alg_spring_snap(&spDrawer, expanded ? 1.0f : 0.0f);
        syncEditBounds();
        if (expanded && !preview && pathEdit) alg_widget_set_focus(pathEdit);
        alg_window_invalidate(win);
    }

    void stop() {
        g_cancel = true;
        alg_window_invalidate(win);
    }

    void triggerAction(HitId id) {
        if (id == kHitMin) return alg_window_minimize(win);
        if (id == kHitClose) return alg_window_inject_close(win);
        if (worker.joinable()) {
            if (id == kHitCancel) stop();
            return;
        }
        if (page == Page::Choose) {
            if (id >= kHitCardWin && id <= kHitCardAndroid) {
                const int idx = id - kHitCardWin;
                optPlatform[idx] = !optPlatform[idx];
                alg_spring_set_target(&spCardSel[idx], optPlatform[idx] ? 1.0f : 0.0f);
                return;
            }
            if (id == kHitLocHeader) {
                toggleLocation();
                return;
            }
            if (id == kHitBrowse) {
                auto dir = browse(hwnd, L"选择安装位置");
                if (!dir.empty()) {
                    // 若用户选择的目录本身已是现有易镜根目录，不再额外追加一层 EasyMaxCore 子目录
                    if (!is_existing_easylens_dir(dir) && _wcsicmp(dir.filename().c_str(), OE_INSTALL_DIR_W)) {
                        dir /= OE_INSTALL_DIR_W;
                    }
                    cachedPathText = utf8(dir.native());
                    alg_widget_set_text(pathEdit, cachedPathText.c_str());
                    refreshTargetProbe(false);
                    alg_widget_invalidate(pathEdit);
                    alg_window_invalidate(win);
                }
                return;
            }
            if (id == kHitNotes) {
                setNotesOpen(true);
                return;
            }
            if (id == kHitPrimary) {
                begin();
                return;
            }
        } else if (page == Page::Done) {
            if (id == kHitOpenFolder) {
                launch(dest);
                return;
            }
            if (id == kHitManager) {
                launch(dest / L"tools/easy_toolchain.exe");
                return;
            }
            if (id >= kHitOptDesktop && id <= kHitOptRun) {
                const int idx = id - kHitOptDesktop;
                optDone[idx] = !optDone[idx];
                alg_spring_set_target(&spDoneOpt[idx], optDone[idx] ? 1.0f : 0.0f);
                return;
            }
            if (id == kHitPrimary) {
                if (registered && !create_shortcuts(dest, optDone[0], optDone[1])) {
                    MessageBoxW(hwnd, L"部分快捷方式未能创建。", OE_PRODUCT_W, MB_ICONWARNING);
                }
                if (optDone[2]) launch(dest / OE_IDE_EXE_W);
                alg_window_request_close(win);
                return;
            }
        }
    }

    void refreshTargetProbe(bool keepSourceHint) {
        if (!keepSourceHint) detectedSourceUtf8.clear();
        existingVersionUtf8.clear();
        targetHasExistingInstall = false;
        fs::path p = fs::path(wide(cachedPathText)).lexically_normal();
        if (p.has_relative_path() && p.filename().empty()) p = p.parent_path();
        if (p.empty() || !p.is_absolute() || p == p.root_path()) return;
        std::wstring ver;
        if (is_existing_easylens_dir(p, &ver)) {
            targetHasExistingInstall = true;
            existingVersionUtf8 = utf8(ver);
        }
    }

    void begin() {
        const char *txt = alg_widget_get_text(pathEdit);
        if (txt) cachedPathText = txt;
        dest = fs::path(wide(cachedPathText)).lexically_normal();
        if (dest.has_relative_path() && dest.filename().empty()) dest = dest.parent_path();
        if (!dest.is_absolute() || dest == dest.root_path()) {
            if (!expanded) toggleLocation();
            alg_spring_impulse(&spPathShake, 260.0f);
            MessageBoxW(hwnd, L"请选择安装文件夹，不能直接安装到磁盘根目录。", L"安装位置", MB_ICONWARNING);
            return;
        }
        std::error_code ec;
        auto disk = fs::space(dest.root_path(), ec);
        if (!ec && disk.available < installed_size + (32ULL << 20)) {
            if (!expanded) toggleLocation();
            alg_spring_impulse(&spPathShake, 260.0f);
            MessageBoxW(hwnd, L"安装盘剩余空间不足。", OE_PRODUCT_W, MB_ICONWARNING);
            return;
        }
        bool overwriteInstall = false;
        if (fs::exists(dest, ec)) {
            if (!fs::is_directory(dest, ec)) {
                if (!expanded) toggleLocation();
                alg_spring_impulse(&spPathShake, 260.0f);
                MessageBoxW(hwnd, L"安装路径已存在且不是目录，请重新选择安装位置。", L"安装位置", MB_ICONWARNING);
                return;
            }
            const bool hasEntries = fs::directory_iterator(dest, ec) != fs::directory_iterator();
            if (!ec && hasEntries) {
                std::wstring existingVer;
                const bool isExistingInstall = is_existing_easylens_dir(dest, &existingVer);
                if (isExistingInstall) {
                    // 检测到目标目录已安装易镜：弹出覆盖升级确认，清晰告知保留个人文件、ecom 模块与配置
                    std::wstring prompt = L"检测到以下目录已安装" OE_IDE_W L"：\n" + dest.native();
                    if (!existingVer.empty()) {
                        prompt += L"\n当前版本：v" + existingVer + L"  →  目标版本：" OE_WIDE_LITERAL(OE_VERSION_LABEL);
                    }
                    prompt +=
                        L"\n\n覆盖安装将自动更新程序文件，并保留您的个人文件、ecom 模块与配置。\n"
                        L"是否立即覆盖安装到此目录？（选择“否”可重新选择其他安装路径）";
                    if (MessageBoxW(hwnd, prompt.c_str(), L"检测到已安装易镜 — 覆盖升级确认",
                                    MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON1) != IDYES) {
                        if (!expanded) toggleLocation();
                        alg_spring_impulse(&spPathShake, 260.0f);
                        return;
                    }
                    overwriteInstall = true;
                } else {
                    const std::wstring prompt =
                        L"目标目录已有其他文件：\n" + dest.native() +
                        L"\n\n继续覆盖安装将仅替换易镜自身程序文件，保留您原有的其他文件。\n是否继续覆盖安装到此目录？";
                    if (MessageBoxW(hwnd, prompt.c_str(), L"覆盖安装确认",
                                    MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) {
                        if (!expanded) toggleLocation();
                        alg_spring_impulse(&spPathShake, 260.0f);
                        return;
                    }
                    overwriteInstall = true;
                }
            }
        }
        g_cancel = false;
        g_percent = 0;
        ended = false;
        alg_spring_snap(&spProgress, 0.0f);
        setPage(Page::Installing);
        worker = std::thread([this, overwriteInstall] {
            ok = deploy(dest, false, overwriteInstall, error);
            ended = true;
        });
    }

    void ready() {
        doneTick = preview ? 0 : GetTickCount64();
        burstAge = preview ? 10.0f : 0.0f;
        if (preview) {
            alg_spring_snap(&spDoneCheck, 1.0f);
        } else {
            alg_spring_snap(&spDoneCheck, 0.0f);
            alg_spring_set_target(&spDoneCheck, 1.0f);
        }
        setPage(Page::Done);
        if (preview) return;
        registered = register_install(dest);
        if (!registered) {
            MessageBoxW(hwnd, L"未能登记此安装目录。可直接运行其中的 Uninstall.exe 卸载。", OE_PRODUCT_W,
                        MB_ICONWARNING);
        }
        std::wstring targets;
        static constexpr const wchar_t *kIds[3] = {L"windows", L"linux", L"android"};
        for (int i = 0; i < 3; ++i) {
            if (!optPlatform[i]) continue;
            if (!targets.empty()) targets += L',';
            targets += kIds[i];
        }
        if (!targets.empty()) {
            launch(dest / L"tools/easy_toolchain.exe", (L"--select " + targets + L" --install").c_str());
        }
    }

    // ---- Rendering (Minimalist, Flat, Big-Tech, Zero Light Pollution) ----
    void paintSidebar(alg_canvas *cv, alg_widget owner) {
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

    void paintWindowControls(alg_canvas *cv) {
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
    void paintPrimaryCta(alg_canvas *cv, alg_widget owner, const char *label, bool showArrow) {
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

    void paintLinkWithUnderline(alg_canvas *cv, alg_widget owner, const alg_rect &r, const char *text, float ht,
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

    void paintChoosePage(alg_canvas *cv, alg_widget owner, float fade) {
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
    void paintRollingPercent(alg_canvas *cv, alg_widget owner, float x, float y, float value) {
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

    void paintInstallingPage(alg_canvas *cv, alg_widget owner, float fade) {
        const float dx = (1.0f - fade) * 10.0f;
        alg_canvas_push_translation(cv, dx, 0.0f);

        // Clean flat status indicator dot (gentle opacity breath, zero neon halo)
        const float breath = preview ? 1.0f : (0.55f + 0.45f * std::sin(timeS * 3.2f));
        const alg_rect pDot{kStageX + 1.0f, 40.0f, 6.0f, 6.0f};
        alg_canvas_fill_ellipse(cv, &pDot, with_alpha(kAccent, breath * fade));
        draw_text_w(cv, owner, g_cancel.load() ? "正在取消" : "安装中", {kStageX + 13.0f, 34.0f, 200.0f, 18.0f},
                    with_alpha(kInkMuted, fade), 11.0f, 500);

        const int pct = static_cast<int>(std::lround(clampf(spProgress.value, 0.0f, 100.0f)));
        const char *headline = g_cancel.load() ? "正在取消并清理临时文件…"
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
        draw_text_w(cv, owner, g_cancel.load() ? "正在取消" : "取消安装", cr, lerp_color(kInkBody, kDanger, ch), 12.6f,
                    500, ALG_ALIGN_CENTER);
        alg_canvas_pop_scale(cv);

        alg_canvas_pop_translation(cv);
    }

    void paintDonePage(alg_canvas *cv, alg_widget owner, float fade) {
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

    void paintStage(alg_canvas *cv, alg_widget owner) {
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

    void paintModal(alg_canvas *cv, alg_widget owner) {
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

    // ---- Widget Procs ----
    static int32_t ALG_CALL stageProc(alg_widget self, int32_t ev, const alg_widget_event_info *info, void *u) {
        auto &a = *static_cast<App *>(u);
        switch (ev) {
        case ALG_WE_PAINT:
            if (!info || !info->canvas) return 0;
            a.paintStage(info->canvas, self);
            return 1;
        case ALG_WE_CURSOR_QUERY: {
            if (a.notesOpen) return ALG_CURSOR_ARROW;
            const HitId h = a.hitTestStage(info->x, info->y);
            return (h != kHitNone && h != kHitDrag) ? ALG_CURSOR_HAND : ALG_CURSOR_ARROW;
        }
        case ALG_WE_POINTER_MOVE:
            a.mouseInside = true;
            a.mouseX = info->x;
            a.mouseY = info->y;
            a.hoverHit = a.hitTestStage(info->x, info->y);
            a.updateHoverTargets();
            alg_widget_invalidate(self);
            return 1;
        case ALG_WE_POINTER_LEAVE:
            a.mouseInside = false;
            a.hoverHit = kHitNone;
            a.pressedHit = kHitNone;
            a.updatePressTargets();
            a.updateHoverTargets();
            alg_widget_invalidate(self);
            return 1;
        case ALG_WE_POINTER_DOWN: {
            if (a.notesOpen) return 1;
            a.mouseInside = true;
            a.mouseX = info->x;
            a.mouseY = info->y;
            const HitId h = a.hitTestStage(info->x, info->y);
            if (h == kHitDrag) {
                ReleaseCapture();
                SendMessageW(a.hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                return 1;
            }
            a.pressedHit = h;
            a.updatePressTargets();
            alg_widget_invalidate(self);
            return 1;
        }
        case ALG_WE_POINTER_UP: {
            if (a.notesOpen) return 1;
            const HitId was = a.pressedHit;
            a.pressedHit = kHitNone;
            a.updatePressTargets();
            const HitId now = a.hitTestStage(info->x, info->y);
            a.hoverHit = now;
            a.updateHoverTargets();
            if (was != kHitNone && was == now) a.triggerAction(was);
            alg_widget_invalidate(self);
            return 1;
        }
        case ALG_WE_KEY_DOWN:
            if (info->key == ALG_KEY_ESCAPE && a.notesOpen) {
                a.setNotesOpen(false);
                return 1;
            }
            return 0;
        default:
            return 0;
        }
    }

    static int32_t ALG_CALL modalProc(alg_widget self, int32_t ev, const alg_widget_event_info *info, void *u) {
        auto &a = *static_cast<App *>(u);
        switch (ev) {
        case ALG_WE_PAINT:
            if (!info || !info->canvas) return 0;
            a.paintModal(info->canvas, self);
            return 1;
        case ALG_WE_CURSOR_QUERY:
            return pt_in(rectModalOk(), info->x, info->y) ? ALG_CURSOR_HAND : ALG_CURSOR_ARROW;
        case ALG_WE_POINTER_MOVE:
            alg_spring_set_target(&a.spModalOkHover, pt_in(rectModalOk(), info->x, info->y) ? 1.0f : 0.0f);
            alg_widget_invalidate(self);
            return 1;
        case ALG_WE_POINTER_DOWN:
            if (pt_in(rectModalOk(), info->x, info->y)) {
                a.modalPressed = kHitModalOk;
                alg_spring_set_target(&a.spModalOkPress, 1.0f);
            } else if (!pt_in(rectModalCard(), info->x, info->y)) {
                a.setNotesOpen(false);
            }
            alg_widget_invalidate(self);
            return 1;
        case ALG_WE_POINTER_UP: {
            const bool fire = (a.modalPressed == kHitModalOk) && pt_in(rectModalOk(), info->x, info->y);
            a.modalPressed = kHitNone;
            alg_spring_set_target(&a.spModalOkPress, 0.0f);
            if (fire) a.setNotesOpen(false);
            alg_widget_invalidate(self);
            return 1;
        }
        case ALG_WE_KEY_DOWN:
            if (info->key == ALG_KEY_ESCAPE || info->key == ALG_KEY_ENTER || info->key == ALG_KEY_SPACE) {
                a.setNotesOpen(false);
                return 1;
            }
            return 0;
        default:
            return 0;
        }
    }

    void create() {
        apply_product_icon(hwnd);
        // Windows 11 native DWM rounded corners (DWMWCP_ROUND = 2)
        DWORD roundPref = 2;
        DwmSetWindowAttribute(hwnd, 33, &roundPref, sizeof(roundPref));

        if (!preview) {
            SetWindowLongPtrW(hwnd, GWL_EXSTYLE, GetWindowLongPtrW(hwnd, GWL_EXSTYLE) | WS_EX_LAYERED);
            SetLayeredWindowAttributes(hwnd, 0, 0, LWA_ALPHA);
            winLayeredActive = true;
        }

        bornTick = GetTickCount64();
        lastTick = bornTick;
        timeS = preview ? 1.6f : 0.0f;
        mark = resource_image(engine, 101);
        const auto detected = detect_default_install_target();
        cachedPathText = utf8(detected.path.native());
        detectedSourceUtf8 = utf8(detected.source_hint);
        existingVersionUtf8 = utf8(detected.existing_version);
        targetHasExistingInstall = detected.existing_install;
        initSprings();

        alg_widget_class stageCls{};
        stageCls.struct_size = sizeof(stageCls);
        stageCls.class_name_utf8 = "setup.stage";
        stageCls.flags = ALG_WCF_INTERACTIVE | ALG_WCF_FOCUSABLE | ALG_WCF_EXPLICIT_CURSOR;
        stageCls.cursor = ALG_CURSOR_ARROW;
        stageCls.proc = &stageProc;
        stageCls.user = this;
        alg_widget_class_register(engine, &stageCls);

        alg_widget_class modalCls{};
        modalCls.struct_size = sizeof(modalCls);
        modalCls.class_name_utf8 = "setup.modal";
        modalCls.flags = ALG_WCF_INTERACTIVE | ALG_WCF_FOCUSABLE | ALG_WCF_EXPLICIT_CURSOR;
        modalCls.cursor = ALG_CURSOR_ARROW;
        modalCls.proc = &modalProc;
        modalCls.user = this;
        alg_widget_class_register(engine, &modalCls);

        const alg_rect full{0.0f, 0.0f, static_cast<float>(kWinW), static_cast<float>(kWinH)};
        stage = alg_widget_create_ex(root, "setup.stage", &full);

        const alg_rect editR{296.0f, 308.0f, 330.0f, 32.0f};
        pathEdit = alg_widget_create_ex(stage, ALGUI_CLASS_EDIT_BOX, &editR);
        alg_widget_set_text(pathEdit, cachedPathText.c_str());
        alg_widget_set_font_size(pathEdit, 11.5f);
        alg_widget_set_style_number(pathEdit, ALG_STYLE_PADDING_X, 10.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_color_all(pathEdit, ALG_STYLE_BACKGROUND, kCanvasBg);
        alg_widget_set_style_color_all(pathEdit, ALG_STYLE_TEXT_COLOR, kInkPrimary);
        alg_widget_set_style_color_all(pathEdit, ALG_STYLE_BORDER_COLOR, rgba(213, 223, 219));
        alg_widget_set_style_color(pathEdit, ALG_STYLE_BORDER_COLOR, kAccent, ALG_STATE_FOCUSED);
        alg_widget_set_style_number(pathEdit, ALG_STYLE_BORDER_RADIUS, 7.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_visible(pathEdit, 0);

        modal = alg_widget_create_ex(stage, "setup.modal", &full);
        alg_widget_set_visible(modal, 0);

        const alg_rect dragBand{0.0f, 0.0f, 650.0f, 44.0f};
        alg_window_set_drag_band(win, &dragBand);

        setPage(Page::Choose);
        alg_window_on_close_request(
            win,
            [](alg_window, void *p) -> int32_t {
                auto &a = *static_cast<App *>(p);
                if (!a.worker.joinable()) return 1;
                a.stop();
                return 0;
            },
            this);
    }

    void tick() {
        const ULONGLONG now = GetTickCount64();
        const float dtMs = clampf(static_cast<float>(now - lastTick), 1.0f, 50.0f);
        lastTick = now;
        timeS += dtMs * 0.001f;

        // Crisp 160ms native cubic window entrance
        if (winLayeredActive) {
            const float f = clampf(static_cast<float>(now - bornTick) / 160.0f, 0.0f, 1.0f);
            const float ease = 1.0f - (1.0f - f) * (1.0f - f) * (1.0f - f);
            const uint8_t alpha = static_cast<uint8_t>(std::lround(ease * 255.0f));
            SetLayeredWindowAttributes(hwnd, 0, alpha, LWA_ALPHA);
            if (f >= 1.0f) {
                SetWindowLongPtrW(hwnd, GWL_EXSTYLE, GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & ~WS_EX_LAYERED);
                winLayeredActive = false;
            }
        }

        alg_spring_step(&spIntro, dtMs);
        alg_spring_step(&spTiltX, dtMs);
        alg_spring_step(&spTiltY, dtMs);
        alg_spring_step(&spLogoHover, dtMs);
        alg_spring_step(&spStep, dtMs);
        for (int i = 0; i < 3; ++i) {
            alg_spring_step(&spStepDone[i], dtMs);
            alg_spring_step(&spCardSel[i], dtMs);
            alg_spring_step(&spCardHover[i], dtMs);
            alg_spring_step(&spCardPress[i], dtMs);
            alg_spring_step(&spDoneOpt[i], dtMs);
            alg_spring_step(&spDoneRowHover[i], dtMs);
            alg_spring_step(&spDoneRowPress[i], dtMs);
        }
        const bool drawerMoving = alg_spring_step(&spDrawer, dtMs) != 0;
        alg_spring_step(&spLocHover, dtMs);
        alg_spring_step(&spLocPress, dtMs);
        const bool shakeMoving = alg_spring_step(&spPathShake, dtMs) != 0;
        alg_spring_step(&spBrowseHover, dtMs);
        alg_spring_step(&spBrowsePress, dtMs);
        alg_spring_step(&spCtaHover, dtMs);
        alg_spring_step(&spCtaPress, dtMs);
        alg_spring_step(&spCtaMagX, dtMs);
        alg_spring_step(&spCtaMagY, dtMs);
        alg_spring_step(&spCtaSheen, dtMs);
        alg_spring_step(&spNotesHover, dtMs);
        alg_spring_step(&spCancelHover, dtMs);
        alg_spring_step(&spCancelPress, dtMs);
        alg_spring_step(&spMgrHover, dtMs);
        alg_spring_step(&spFolderHover, dtMs);
        alg_spring_step(&spFolderPress, dtMs);
        alg_spring_step(&spMinHover, dtMs);
        alg_spring_step(&spMinPress, dtMs);
        alg_spring_step(&spCloseHover, dtMs);
        alg_spring_step(&spClosePress, dtMs);
        alg_spring_step(&spProgress, dtMs);
        alg_spring_step(&spDoneCheck, dtMs);
        const bool modalMoving = alg_spring_step(&spModal, dtMs) != 0;
        alg_spring_step(&spModalOkHover, dtMs);
        alg_spring_step(&spModalOkPress, dtMs);
        alg_spring_step(&spPageFade, dtMs);

        if (burstAge < 2.0f) burstAge += dtMs * 0.001f;

        if (drawerMoving || shakeMoving || modalMoving) {
            syncEditBounds();
        }
        if (modal && !notesOpen && spModal.value <= 0.01f && alg_widget_is_visible(modal)) {
            alg_widget_set_visible(modal, 0);
        }
        if (pathEdit && alg_widget_is_visible(pathEdit)) {
            if (const char *cur = alg_widget_get_text(pathEdit); cur && cachedPathText != cur) {
                cachedPathText = cur;
                refreshTargetProbe(false);
            }
        }

        if (page == Page::Installing && worker.joinable()) {
            const bool complete = ended.load();
            if (complete && !ok) {
                worker.join();
                if (!g_cancel) {
                    expanded = true;
                    alg_spring_set_target(&spDrawer, 1.0f);
                }
                setPage(Page::Choose);
                if (!g_cancel) MessageBoxW(hwnd, wide(error).c_str(), L"安装未完成", MB_ICONWARNING);
                return;
            }
            const float target = complete ? 100.0f : static_cast<float>(std::min(99, g_percent.load()));
            alg_spring_set_target(&spProgress, target);
            if (complete && spProgress.value >= 99.6f) {
                alg_spring_snap(&spProgress, 100.0f);
                worker.join();
                ready();
                return;
            }
        }

        alg_widget_invalidate(stage);
        if (modal && alg_widget_is_visible(modal)) alg_widget_invalidate(modal);
    }
};

int run(int argc, wchar_t **argv) {
    if (argc == 1 && !_wcsicmp(executable().filename().c_str(), L"Uninstall.exe"))
        return launch_remover(executable().parent_path());
    if (argc == 3) {
        const bool silent = !wcscmp(argv[1], L"--silent-remove");
        const bool remove = silent || !wcscmp(argv[1], L"--remove");
        const bool extractOverwrite = !wcscmp(argv[1], L"--extract-overwrite");
        if (remove || !wcscmp(argv[1], L"--extract") || extractOverwrite) {
            auto root = fs::path(argv[2]).lexically_normal();
            if (root.has_relative_path() && root.filename().empty()) root = root.parent_path();
            std::string error;
            if (remove && running(root))
                error = "请先关闭此目录下正在运行的易镜及相关程序。";
            else if (remove && !silent)
                Sleep(400);
            const bool ok = error.empty() && deploy(root, remove, extractOverwrite, error);
            if (ok && remove) unregister_install(root);
            if (remove && !silent) {
                MessageBoxW(nullptr, ok ? L"卸载完成，已保留个人文件。" : wide(error).c_str(), OE_PRODUCT_W,
                            ok ? MB_OK : MB_ICONERROR);
            }
            return ok ? 0 : 1;
        }
    }
    const bool shot = argc == 3 && (!wcscmp(argv[1], L"--preview") || !wcscmp(argv[1], L"--preview-path") ||
                                    !wcscmp(argv[1], L"--preview-progress") || !wcscmp(argv[1], L"--preview-done") ||
                                    !wcscmp(argv[1], L"--preview-notes"));
    if (argc != 1 && !shot) return 2;

    App app;
    alg_engine_desc ed{sizeof(ed), "Microsoft YaHei UI", 14};
    app.engine = alg_engine_create(&ed);
    if (!app.engine) return 3;
    if (algui_extras_register(app.engine) <= 0) {
        alg_engine_destroy(app.engine);
        return 3;
    }
    alg_window_desc desc{
        sizeof(desc), "安装 " OE_PRODUCT " " OE_VERSION_LABEL, kWinW, kWinH, ALG_WINDOW_FIXED_SIZE | ALG_WINDOW_FRAMELESS, 0};
    app.win = alg_window_create(app.engine, &desc);
    if (!app.win) {
        alg_engine_destroy(app.engine);
        return 4;
    }
    app.hwnd = static_cast<HWND>(alg_window_native_handle(app.win));
    app.root = alg_window_root(app.win);
    alg_window_set_background_color(app.win, kCanvasBg);
    app.preview = shot;
    app.create();
    if (shot) {
        if (!wcscmp(argv[1], L"--preview-path")) app.toggleLocation();
        if (!wcscmp(argv[1], L"--preview-notes")) app.setNotesOpen(true);
        if (!wcscmp(argv[1], L"--preview-progress")) {
            app.dest = default_path();
            app.setPage(Page::Installing);
            alg_spring_snap(&app.spProgress, 64.0f);
        }
        if (!wcscmp(argv[1], L"--preview-done")) {
            app.dest = default_path();
            app.ready();
        }
    }
    auto timer = alg_timer_start(
        app.engine, 16, 16, [](alg_engine, alg_timer, void *p) { static_cast<App *>(p)->tick(); }, &app);
    int result = 0;
    if (shot) {
        result = alg_window_render_to_png(app.win, utf8(argv[2]).c_str(), kWinW, kWinH) ? 0 : 5;
    } else if (timer) {
        alg_window_show(app.win);
        result = alg_run(app.engine);
    } else {
        result = 6;
    }
    g_cancel = true;
    if (app.worker.joinable()) app.worker.join();
    if (app.mark) alg_image_destroy(app.mark);
    alg_engine_destroy(app.engine);
    return result;
}
} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    const auto hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    int argc{};
    auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    const int code = argv ? run(argc, argv) : 2;
    LocalFree(argv);
    if (SUCCEEDED(hr)) CoUninitialize();
    return code;
}
