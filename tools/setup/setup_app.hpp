#pragma once

#include "shell.h"
#include <algui/algui.hpp>
#include <algui/algui_extras.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <string>
#include <thread>

namespace setup {

inline constexpr float kPi = 3.14159265358979323846f;
inline constexpr int kWinW = 740;
inline constexpr int kWinH = 488;
inline constexpr float kSideW = 248.0f;
inline constexpr float kStageX = 284.0f;
inline constexpr float kStageW = 420.0f;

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

inline constexpr alg_color kSideBg = rgba(246, 248, 247);
inline constexpr alg_color kCanvasBg = rgba(255, 255, 255);
inline constexpr alg_color kSurfaceSub = rgba(248, 250, 249);
inline constexpr alg_color kDivider = rgba(230, 236, 233);
inline constexpr alg_color kBorder = rgba(224, 231, 227);
inline constexpr alg_color kBorderHover = rgba(190, 203, 197);
inline constexpr alg_color kInkPrimary = rgba(17, 25, 22);
inline constexpr alg_color kInkBody = rgba(66, 80, 74);
inline constexpr alg_color kInkMuted = rgba(112, 127, 121);
inline constexpr alg_color kInkFaint = rgba(154, 168, 162);
inline constexpr alg_color kAccent = rgba(15, 138, 98);
inline constexpr alg_color kAccentHover = rgba(12, 120, 85);
inline constexpr alg_color kAccentPress = rgba(9, 102, 72);
inline constexpr alg_color kAccentTint = rgba(241, 249, 245);
inline constexpr alg_color kAccentSoft = rgba(223, 242, 233);
inline constexpr alg_color kDanger = rgba(208, 52, 52);

alg_layer_filter_desc make_blur(float sigma, float opacity = 1.0f);
void stroke_path(alg_canvas *cv, const algui::PathBuilder &p, alg_color col, float width,
                 float trim_s = -1.0f, float trim_e = 1.0f);
algui::PathBuilder circle_path(float cx, float cy, float r);
algui::PathBuilder round_rect_path(const alg_rect &r, float rad);
void draw_text_w(alg_canvas *cv, alg_widget owner, const char *text, const alg_rect &r, alg_color col,
                 float size_pt, int32_t weight = 400, alg_halign h = ALG_ALIGN_LEFT,
                 alg_valign v = ALG_VALIGN_MIDDLE);
void draw_soft_neutral_shadow(alg_canvas *cv, const alg_rect &r, float rad, float dy, float sigma, uint8_t alpha);
std::string middle_ellipsis_utf8(const std::wstring &src, size_t max_chars);
alg_image resource_image(alg_engine engine, int id);

void draw_icon_windows(alg_canvas *cv, float x, float y, float s, alg_color col);
void draw_icon_linux(alg_canvas *cv, float x, float y, float s, alg_color col);
void draw_icon_android(alg_canvas *cv, float x, float y, float s, alg_color col);
void draw_icon_folder(alg_canvas *cv, float x, float y, float s, alg_color col);
void draw_icon_shield(alg_canvas *cv, float x, float y, float s, alg_color col);
void draw_icon_info(alg_canvas *cv, float cx, float cy, float r, alg_color col);
void draw_icon_layers(alg_canvas *cv, float cx, float cy, float r, alg_color col);
void draw_flat_check(alg_canvas *cv, float cx, float cy, float r, float t, alg_color ring_off, alg_color fill_on);
void draw_pill_switch(alg_canvas *cv, const alg_rect &r, float t, float pressT);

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

    bool optPlatform[3] = {true, false, false};
    bool optDone[3] = {true, true, true};

    float mouseX = -100.0f, mouseY = -100.0f;
    bool mouseInside{};
    HitId hoverHit = kHitNone;
    HitId pressedHit = kHitNone;
    HitId modalPressed = kHitNone;

    ULONGLONG bornTick{}, lastTick{}, doneTick{};
    float timeS = 0.0f;
    float burstAge = 10.0f;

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

    void initSprings();
    void syncEditBounds();
    HitId hitTestStage(float x, float y) const;
    void updatePressTargets();
    void updateHoverTargets();
    void setNotesOpen(bool open);
    void setPage(Page next);
    void toggleLocation();
    void stop();
    void triggerAction(HitId id);
    void refreshTargetProbe(bool keepSourceHint);
    void begin();
    void ready();

    void paintSidebar(alg_canvas *cv, alg_widget owner);
    void paintWindowControls(alg_canvas *cv);
    void paintPrimaryCta(alg_canvas *cv, alg_widget owner, const char *label, bool showArrow);
    void paintLinkWithUnderline(alg_canvas *cv, alg_widget owner, const alg_rect &r, const char *text, float ht,
                                bool isLayersIcon);
    void paintChoosePage(alg_canvas *cv, alg_widget owner, float fade);
    void paintRollingPercent(alg_canvas *cv, alg_widget owner, float x, float y, float value);
    void paintInstallingPage(alg_canvas *cv, alg_widget owner, float fade);
    void paintDonePage(alg_canvas *cv, alg_widget owner, float fade);
    void paintStage(alg_canvas *cv, alg_widget owner);
    void paintModal(alg_canvas *cv, alg_widget owner);

    static int32_t ALG_CALL stageProc(alg_widget self, int32_t ev, const alg_widget_event_info *info, void *u);
    static int32_t ALG_CALL modalProc(alg_widget self, int32_t ev, const alg_widget_event_info *info, void *u);

    void create();
    void tick();
};

} // namespace setup
