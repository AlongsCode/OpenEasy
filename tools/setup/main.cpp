#include "setup_app.hpp"
#include "setup_deploy.hpp"
#include "../../branding/product.h"
#include "../../branding/window_icon.h"

#include <dwmapi.h>
#include <shellapi.h>
#include <algorithm>
#include <cmath>
#include <cwchar>

namespace setup {

void App::initSprings() {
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

void App::syncEditBounds() {
    if (!pathEdit) return;
    const float dt = clampf(spDrawer.value, 0.0f, 1.0f);
    const bool show = (page == Page::Choose) && !notesOpen && (expanded ? (dt > 0.55f) : (dt > 0.85f));
    const float shake = spPathShake.value;
    alg_rect er{296.0f + shake, 308.0f, 330.0f, 32.0f};
    alg_widget_set_bounds(pathEdit, &er);
    alg_widget_set_visible(pathEdit, show ? 1 : 0);
    if (const char *cur = alg_widget_get_text(pathEdit)) cachedPathText = cur;
}

HitId App::hitTestStage(float x, float y) const {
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

void App::updatePressTargets() {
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

void App::updateHoverTargets() {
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

void App::setNotesOpen(bool open) {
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

void App::setPage(Page next) {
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

void App::toggleLocation() {
    expanded = !expanded;
    alg_spring_set_target(&spDrawer, expanded ? 1.0f : 0.0f);
    if (preview) alg_spring_snap(&spDrawer, expanded ? 1.0f : 0.0f);
    syncEditBounds();
    if (expanded && !preview && pathEdit) alg_widget_set_focus(pathEdit);
    alg_window_invalidate(win);
}

void App::stop() {
    request_deploy_cancel();
    alg_window_invalidate(win);
}

void App::triggerAction(HitId id) {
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

void App::refreshTargetProbe(bool keepSourceHint) {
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

void App::begin() {
    const char *txt = alg_widget_get_text(pathEdit);
    if (txt) cachedPathText = txt;
    const auto check = validate_and_confirm_target(hwnd, cachedPathText);
    dest = check.normalized_dest;
    if (check.status != TargetCheckStatus::ReadyFresh &&
        check.status != TargetCheckStatus::ConfirmOverwrite) {
        if (!expanded) toggleLocation();
        alg_spring_impulse(&spPathShake, 260.0f);
        return;
    }
    const bool overwriteInstall = check.overwrite_install;
    reset_deploy_progress();
    ended = false;
    alg_spring_snap(&spProgress, 0.0f);
    setPage(Page::Installing);
    worker = std::thread([this, overwriteInstall] {
        ok = deploy_payload(dest, false, overwriteInstall, error);
        ended = true;
    });
}

void App::ready() {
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
    registered = finalize_installed_target(hwnd, dest, optPlatform);
}

int32_t ALG_CALL App::stageProc(alg_widget self, int32_t ev, const alg_widget_event_info *info, void *u) {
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

int32_t ALG_CALL App::modalProc(alg_widget self, int32_t ev, const alg_widget_event_info *info, void *u) {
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

void App::create() {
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

void App::tick() {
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
            if (!is_deploy_cancelled()) {
                expanded = true;
                alg_spring_set_target(&spDrawer, 1.0f);
            }
            setPage(Page::Choose);
            if (!is_deploy_cancelled()) MessageBoxW(hwnd, wide(error).c_str(), L"安装未完成", MB_ICONWARNING);
            return;
        }
        const float target = complete ? 100.0f : static_cast<float>(std::min(99, current_deploy_percent()));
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

int run_setup(int argc, wchar_t **argv) {
    bool cliHandled = false;
    const int cliCode = try_handle_cli_deploy_mode(argc, argv, cliHandled);
    if (cliHandled) return cliCode;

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
    request_deploy_cancel();
    if (app.worker.joinable()) app.worker.join();
    if (app.mark) alg_image_destroy(app.mark);
    alg_engine_destroy(app.engine);
    return result;
}

} // namespace setup

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    const auto hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    int argc{};
    auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    const int code = argv ? setup::run_setup(argc, argv) : 2;
    LocalFree(argv);
    if (SUCCEEDED(hr)) CoUninitialize();
    return code;
}
