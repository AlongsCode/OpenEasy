#include "workspace_internal.h"
#include <algorithm>

namespace workspace::detail {

bool is_active_combo_secondary(const Unit &s) {
    auto m = s.combo_master.lock();
    return m && !m->floating && !s.floating && m->edge == s.edge && m->hwnd && IsWindowVisible(m->hwnd);
}

CoolLayout compute_cool_layout(const Unit &s, int bw, int bh) {
    CoolLayout cl{};
    if (s.kind != Kind::Pane || s.band() || s.floating || bw <= 0 || bh <= 0) return cl;
    const int e = s.edge ? s.edge : s.props.side;
    cl.edge = e;
    cl.has_splitter = (e >= 1 && e <= 4);
    cl.has_combo_splitter = is_active_combo_secondary(s);
    cl.has_compact_bar = (s.caption == Compact);
    cl.compact_vertical = cl.has_compact_bar && (e == 3 || e == 4);
    if (cl.has_splitter) {
        switch (e) {
        case 1:
            cl.split_rc = {std::max(0, bw - 6), 0, bw, bh};
            break;
        case 2:
            cl.split_rc = {0, 0, std::min(6, bw), bh};
            break;
        case 3:
            cl.split_rc = {0, std::max(0, bh - 6), bw, bh};
            break;
        case 4:
            cl.split_rc = {0, 0, bw, std::min(6, bh)};
            break;
        }
    }
    if (cl.has_combo_splitter) {
        if (e == 1 || e == 2) {
            cl.combo_split_rc = {e == 2 ? 6 : 0, 0, e == 1 ? std::max(0, bw - 6) : bw, std::min(6, bh)};
        } else {
            cl.combo_split_rc = {0, e == 4 ? 6 : 0, std::min(6, bw), e == 3 ? std::max(0, bh - 6) : bh};
        }
    }
    if (cl.has_compact_bar) {
        if (cl.compact_vertical) {
            // 1:1 real e.exe 5.95 horizontal pane (Bottom/Top): 17px left vertical leading strip
            // with [×] on top, [□] right below, and vertical 3px raised gripper down the left edge.
            const int bar_l = cl.has_combo_splitter ? 6 : 0;
            const int bar_y = (e == 4) ? 6 : 0;
            const int bar_b = (e == 3) ? std::max(0, bh - 6) : bh;
            cl.strip_rc = {bar_l, bar_y, std::min(bw, bar_l + 17), bar_b};
            cl.btn_close_rc = {bar_l + 3, bar_y + 4, bar_l + 14, bar_y + 15};
            cl.btn_float_rc = {bar_l + 3, bar_y + 17, bar_l + 14, bar_y + 28};
            const int grip_b = std::max(bar_y + 32, bar_b - 6);
            cl.grip_rc = {bar_l + 7, bar_y + 32, bar_l + 10, grip_b};
            cl.caption_rc = {bar_l, bar_y + 30, bar_l + 17, std::max(bar_y + 30, bar_b)};
        } else {
            // 1:1 real e.exe 5.95 vertical pane (Left/Right): 17px top horizontal leading strip
            // with 3px horizontal raised gripper and [□][×] buttons on top-right.
            const int bar_y = (cl.has_combo_splitter ? 6 : 0);
            const int bar_l = (e == 2 ? 6 : 0);
            const int bar_r = (e == 1) ? std::max(0, bw - 6) : bw;
            cl.strip_rc = {bar_l, bar_y, bar_r, std::min(bh, bar_y + 17)};
            cl.btn_close_rc = {bar_r - 15, bar_y + 5, bar_r - 4, bar_y + 16};
            cl.btn_float_rc = {bar_r - 28, bar_y + 5, bar_r - 17, bar_y + 16};
            const int grip_r = std::max(bar_l + 6, bar_r - 32);
            cl.grip_rc = {bar_l + 6, bar_y + 9, grip_r, bar_y + 12};
            cl.caption_rc = {bar_l, bar_y, std::max(bar_l, bar_r - 30), bar_y + 17};
        }
    }
    return cl;
}

void draw_cool_button(HDC dc, RECT rc, int kind, bool pushed) {
    if (rc.right - rc.left < 7 || rc.bottom - rc.top < 7) return;
    FillRect(dc, &rc, GetSysColorBrush(COLOR_BTNFACE));
    DrawEdge(dc, &rc, pushed ? BDR_SUNKENOUTER : BDR_RAISEDINNER, BF_RECT);
    const int ox = pushed ? 1 : 0;
    const int oy = pushed ? 1 : 0;
    HBRUSH black = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    if (kind == 0) {
        // [□] miniature floating-window icon (2px title strip + 1px hollow frame)
        RECT box{rc.left + 2 + ox, rc.top + 2 + oy, rc.left + 9 + ox, rc.top + 9 + oy};
        FrameRect(dc, &box, black);
        RECT topbar{box.left, box.top, box.right, box.top + 2};
        FillRect(dc, &topbar, black);
    } else {
        // [×] crisp classic 5x5 bold diagonal cross
        HPEN pen = CreatePen(PS_SOLID, 1, RGB(0, 0, 0));
        HGDIOBJ old = SelectObject(dc, pen);
        const int x0 = rc.left + 3 + ox;
        const int y0 = rc.top + 3 + oy;
        for (int i = 0; i < 5; ++i) {
            SetPixel(dc, x0 + i, y0 + i, RGB(0, 0, 0));
            if (i + 1 < 5) SetPixel(dc, x0 + i + 1, y0 + i, RGB(0, 0, 0));
            SetPixel(dc, x0 + 4 - i, y0 + i, RGB(0, 0, 0));
            if (4 - i - 1 >= 0) SetPixel(dc, x0 + 3 - i, y0 + i, RGB(0, 0, 0));
        }
        SelectObject(dc, old);
        DeleteObject(pen);
    }
}

LRESULT CALLBACK control_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR key, DWORD_PTR data) {
    auto slot = reinterpret_cast<Ref *>(data);
    auto s = *slot;
    if (msg == WM_NCDESTROY) {
        if (s->moving) preview_overlay().hide();
        s->ready = false;
        if (s->mini_frame && IsWindow(s->mini_frame)) {
            HWND mf = s->mini_frame;
            s->mini_frame = nullptr;
            SetWindowLongPtrW(mf, GWLP_USERDATA, 0);
            DestroyWindow(mf);
        }
        remove_frame_hook(*s);
        if (s->owner) {
            if (auto dock = state(s->owner); dock && dock->kind == Kind::Dock && dock->menu_bar == w)
                dock->menu_bar = nullptr;
            RemoveWindowSubclass(s->owner, resize_proc, reinterpret_cast<UINT_PTR>(w));
        }
        RemoveWindowSubclass(w, control_proc, key);
        s->hwnd = nullptr;
        s->menu.reset();
        if (s->doc_tabs) s->doc_tabs->destroy();
        s->doc_tabs.reset();
        if (s->client) unregister_mdi_client(s->client);
        delete slot;
        return DefSubclassProc(w, msg, wp, lp);
    }

    // MenuStrip paints its own continuous EDGE_ETCHED top/bottom borders and 3px BDR_RAISEDINNER
    // gripper across the full width; only intercept HTCAPTION over its gripper area here.
    if (s->menu && !s->floating && !s->id.design && msg == WM_NCHITTEST) {
        const int grip = s->menu->gripper_extent();
        if (grip > 0) {
            RECT r{};
            GetWindowRect(w, &r);
            POINT p{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
            const bool vert = s->vertical_band();
            if (PtInRect(&r, p) && (vert ? p.y < r.top + grip : p.x < r.left + grip)) return HTCAPTION;
        }
    }

    // 1:1 Classic MFC 5.95 CControlBar toolbar capsule NC chrome
    const bool has_band_chrome = !s->menu && s->band() && s->allow_float && !s->floating;
    if (has_band_chrome && (msg == WM_NCCALCSIZE || msg == WM_NCPAINT || msg == WM_NCHITTEST || msg == WM_PRINT)) {
        const bool vert = s->vertical_band();
        const int grip = 9;
        if (msg == WM_NCCALCSIZE) {
            auto &r = *reinterpret_cast<RECT *>(lp);
            if (!vert) {
                r.left = std::min<LONG>(r.right, r.left + grip);
                r.top = std::min<LONG>(r.bottom, r.top + 2);
                r.right = std::max<LONG>(r.left, r.right - 3);
                r.bottom = std::max<LONG>(r.top, r.bottom - 2);
            } else {
                r.top = std::min<LONG>(r.bottom, r.top + grip);
                r.left = std::min<LONG>(r.right, r.left + 2);
                r.right = std::max<LONG>(r.left, r.right - 2);
                r.bottom = std::max<LONG>(r.top, r.bottom - 3);
            }
            return 0;
        }
        RECT r{};
        GetWindowRect(w, &r);
        if (msg == WM_NCHITTEST) {
            if (s->id.design) return DefSubclassProc(w, msg, wp, lp);
            POINT p{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
            if (PtInRect(&r, p) && (!vert ? p.x < r.left + grip : p.y < r.top + grip)) return HTCAPTION;
            return DefSubclassProc(w, msg, wp, lp);
        }
        auto draw_band = [&](HDC dc) {
            const int bw = r.right - r.left;
            const int bh = r.bottom - r.top;
            HBRUSH face = GetSysColorBrush(COLOR_BTNFACE);
            if (!vert) {
                RECT lstrip{0, 0, grip, bh};
                RECT tstrip{0, 0, bw, 2};
                RECT rstrip{std::max(0, bw - 3), 0, bw, bh};
                RECT bstrip{0, std::max(0, bh - 2), bw, bh};
                FillRect(dc, &lstrip, face);
                FillRect(dc, &tstrip, face);
                FillRect(dc, &rstrip, face);
                FillRect(dc, &bstrip, face);
                RECT outer{0, 0, bw, bh};
                DrawEdge(dc, &outer, BDR_RAISEDINNER, BF_RECT);
                RECT gline{4, 3, 7, std::max(3, bh - 3)};
                DrawEdge(dc, &gline, BDR_RAISEDINNER, BF_RECT);
            } else {
                RECT tstrip{0, 0, bw, grip};
                RECT lstrip{0, 0, 2, bh};
                RECT rstrip{std::max(0, bw - 2), 0, bw, bh};
                RECT bstrip{0, std::max(0, bh - 3), bw, bh};
                FillRect(dc, &tstrip, face);
                FillRect(dc, &lstrip, face);
                FillRect(dc, &rstrip, face);
                FillRect(dc, &bstrip, face);
                RECT outer{0, 0, bw, bh};
                DrawEdge(dc, &outer, BDR_RAISEDINNER, BF_RECT);
                RECT gline{3, 4, std::max(3, bw - 3), 7};
                DrawEdge(dc, &gline, BDR_RAISEDINNER, BF_RECT);
            }
        };
        if (msg == WM_PRINT) {
            LRESULT res = DefSubclassProc(w, msg, wp, lp);
            if ((lp & PRF_NONCLIENT) && wp) draw_band(reinterpret_cast<HDC>(wp));
            return res;
        }
        HDC dc = GetWindowDC(w);
        draw_band(dc);
        ReleaseDC(w, dc);
        return 0;
    }

    // 1:1 Classic MFC 5.95 CCoolDialogBar NC chrome (compact gripper + [□]/[×] + 6px edge splitter)
    const bool has_cool_chrome = s->kind == Kind::Pane && !s->band() && !s->floating;
    if (has_cool_chrome && (msg == WM_NCCALCSIZE || msg == WM_NCPAINT || msg == WM_NCHITTEST || msg == WM_PRINT)) {
        const bool is_std = (s->caption == Standard);
        if (msg == WM_NCCALCSIZE) {
            if (is_std) DefSubclassProc(w, msg, wp, lp);
            auto &r = *reinterpret_cast<RECT *>(lp);
            auto cl = compute_cool_layout(*s, r.right - r.left, r.bottom - r.top);
            if (cl.has_splitter) {
                switch (cl.edge) {
                case 1:
                    r.right = std::max<LONG>(r.left, r.right - 6);
                    break;
                case 2:
                    r.left = std::min<LONG>(r.right, r.left + 6);
                    break;
                case 3:
                    r.bottom = std::max<LONG>(r.top, r.bottom - 6);
                    break;
                case 4:
                    r.top = std::min<LONG>(r.bottom, r.top + 6);
                    break;
                }
            }
            if (cl.has_combo_splitter) {
                if (cl.edge == 1 || cl.edge == 2)
                    r.top = std::min<LONG>(r.bottom, r.top + 6);
                else
                    r.left = std::min<LONG>(r.right, r.left + 6);
            }
            if (cl.has_compact_bar) {
                if (cl.compact_vertical) {
                    r.left = std::min<LONG>(r.right, r.left + 17);
                    r.right = std::max<LONG>(r.left, r.right - 2);
                    if (cl.edge == 4)
                        r.bottom = std::max<LONG>(r.top, r.bottom - 2);
                    else
                        r.top = std::min<LONG>(r.bottom, r.top + 2);
                } else {
                    r.top = std::min<LONG>(r.bottom, r.top + 17);
                    r.bottom = std::max<LONG>(r.top, r.bottom - 2);
                }
            }
            return 0;
        }
        RECT r{};
        GetWindowRect(w, &r);
        const int bw = r.right - r.left;
        const int bh = r.bottom - r.top;
        auto cl = compute_cool_layout(*s, bw, bh);
        if (msg == WM_NCHITTEST) {
            if (s->id.design) return DefSubclassProc(w, msg, wp, lp);
            POINT p{static_cast<short>(LOWORD(lp)) - r.left, static_cast<short>(HIWORD(lp)) - r.top};
            if (cl.has_splitter && PtInRect(&cl.split_rc, p)) return HTSIZE;
            if (cl.has_combo_splitter && PtInRect(&cl.combo_split_rc, p))
                return (cl.edge == 1 || cl.edge == 2) ? HTTOP : HTLEFT;
            if (cl.has_compact_bar) {
                if (PtInRect(&cl.btn_close_rc, p)) return HTSYSMENU;
                if (PtInRect(&cl.btn_float_rc, p)) return HTREDUCE;
                if (PtInRect(&cl.caption_rc, p)) return HTCAPTION;
            }
            return DefSubclassProc(w, msg, wp, lp);
        }
        auto draw_cool = [&](HDC dc) {
            HBRUSH face = GetSysColorBrush(COLOR_BTNFACE);
            if (cl.has_compact_bar) {
                FillRect(dc, &cl.strip_rc, face);
                if (cl.compact_vertical) {
                    const int ty = (cl.edge == 4) ? 6 : 0;
                    const int by = (cl.edge == 3) ? std::max(0, bh - 6) : bh;
                    RECT rpad{std::max(0, bw - 2), ty, bw, by};
                    FillRect(dc, &rpad, face);
                    if (cl.edge == 4) {
                        RECT bpad{cl.strip_rc.right, std::max(0, bh - 2), bw, bh};
                        FillRect(dc, &bpad, face);
                    } else {
                        RECT tpad{cl.strip_rc.right, 0, bw, std::min(2, bh)};
                        FillRect(dc, &tpad, face);
                    }
                    if (cl.grip_rc.bottom > cl.grip_rc.top + 4) {
                        DrawEdge(dc, &cl.grip_rc, BDR_RAISEDINNER, BF_RECT);
                    }
                } else {
                    RECT bot{cl.strip_rc.left, std::max(0, bh - 2), cl.strip_rc.right, bh};
                    FillRect(dc, &bot, face);
                    if (cl.grip_rc.right > cl.grip_rc.left + 4) {
                        DrawEdge(dc, &cl.grip_rc, BDR_RAISEDINNER, BF_RECT);
                    }
                }
                draw_cool_button(dc, cl.btn_float_rc, 0, s->compact_btn_down == 0 && s->compact_btn_pushed);
                draw_cool_button(dc, cl.btn_close_rc, 1, s->compact_btn_down == 1 && s->compact_btn_pushed);
            }
            if (cl.has_combo_splitter) {
                FillRect(dc, &cl.combo_split_rc, face);
                DrawEdge(dc, &cl.combo_split_rc, BDR_RAISEDINNER, BF_RECT);
            }
            if (cl.has_splitter) {
                FillRect(dc, &cl.split_rc, face);
                DrawEdge(dc, &cl.split_rc, BDR_RAISEDINNER, BF_RECT);
            }
        };
        if (msg == WM_PRINT) {
            LRESULT res = DefSubclassProc(w, msg, wp, lp);
            if ((lp & PRF_NONCLIENT) && wp) draw_cool(reinterpret_cast<HDC>(wp));
            return res;
        }
        if (is_std) DefSubclassProc(w, msg, wp, lp);
        HDC dc = GetWindowDC(w);
        draw_cool(dc);
        ReleaseDC(w, dc);
        return 0;
    }

    if (s->menu) {
        LRESULT handled_ret = 0;
        if (s->menu->handle_host_message(msg, wp, lp, handled_ret)) return handled_ret;
    }

    if (!s->id.design) {
        const bool pane = s->kind == Kind::Pane;
        if (s->menu) {
            if (msg == layout_menu) {
                fill_single(*s);
                return 0;
            }
            if (msg == WM_MOUSEACTIVATE && s->floating && LOWORD(lp) == HTCLIENT) {
                return MA_NOACTIVATE;
            }
            if (msg == WM_SIZING && s->floating && lp) {
                auto *wr = reinterpret_cast<RECT *>(lp);
                RECT chrome{0, 0, 0, 0};
                AdjustWindowRectEx(&chrome, GetWindowLongW(w, GWL_STYLE), FALSE, GetWindowLongW(w, GWL_EXSTYLE));
                const int dx = (chrome.right - chrome.left);
                const int dy = (chrome.bottom - chrome.top);
                const int cw = std::max<int>(48, (wr->right - wr->left) - dx);
                SIZE need = s->menu->ideal_size(cw);
                const int total_h = need.cy + dy;
                if (wp == WMSZ_TOP || wp == WMSZ_TOPLEFT || wp == WMSZ_TOPRIGHT)
                    wr->top = wr->bottom - total_h;
                else
                    wr->bottom = wr->top + total_h;
                return TRUE;
            }
        }
        if (msg == WM_DESTROY && s->kind == Kind::Dock) {
            s->ready = false;
            if (auto bar = state(s->menu_bar); bar && bar->menu) DestroyWindow(bar->hwnd);
        }
        if (s->kind == Kind::Document && !s->document && msg == WM_WINDOWPOSCHANGING)
            reinterpret_cast<WINDOWPOS *>(lp)->flags &= ~SWP_SHOWWINDOW;
        if (msg == layout_after_show) {
            if (s->kind == Kind::Document && !s->document) ShowWindow(w, SW_HIDE);
            if (s->kind == Kind::Dock) {
                sync_menu(s);
                arrange(s);
            }
            return 0;
        }
        if (msg == initialized) {
            // ShowWindow on an initially hidden parent may only flip WS_VISIBLE,
            // without sending WM_WINDOWPOSCHANGED to its children.
            if ((s->kind == Kind::Document && !s->document) || s->kind == Kind::Dock)
                PostMessageW(w, layout_after_show, 0, 0);
            s->owner = GetParent(w);
            s->form_root = GetAncestor(w, GA_ROOT);
            if (s->kind != Kind::Document) s->ready = true;
            if (s->kind == Kind::Client || s->kind == Kind::Dock) {
                SetWindowSubclass(s->owner, resize_proc, reinterpret_cast<UINT_PTR>(w), 0);
                sync_menu(s);
                fit(*s);
                if (s->client)
                    sync_doc_tabs(*s);
                else
                    arrange(s);
            } else {
                if (pane && !s->measured) measure(*s);
                fill_single(*s);
            }
        }
        if (msg == layout_tabs && s->kind == Kind::Client) {
            sync_doc_tabs(*s);
            return 0;
        }
        if (msg == WM_SIZE && s->ready) {
            if (s->document || pane) fill_single(*s);
            if (s->document || (pane && !s->busy && !s->menu)) s->fire(1);
            if (s->client) sync_doc_tabs(*s);
            if (s->kind == Kind::Dock) arrange(s);
        }
        if (s->document) {
            if (msg == WM_MDIACTIVATE || msg == WM_DESTROY || msg == WM_SIZE || msg == WM_SETTEXT) {
                HWND root = GetAncestor(w, GA_ROOT);
                if (auto manager = s->workspace.lock(); manager && manager->menu_bar)
                    PostMessageW(manager->menu_bar, layout_menu, 0, 0);
                if (auto bar = find_menubar_for_frame(root); bar && bar->hwnd)
                    PostMessageW(bar->hwnd, layout_menu, 0, 0);
                if (HWND mdi_parent = GetParent(s->owner); mdi_parent && IsWindow(mdi_parent)) {
                    if (auto host = state(mdi_parent); host && host->kind == Kind::Client)
                        PostMessageW(mdi_parent, layout_tabs, 0, 0);
                }
            }
            if (msg == WM_MDIACTIVATE && reinterpret_cast<HWND>(lp) == w) s->fire(4);
            if (msg == WM_CLOSE) {
                if (s->closing) return 0;
                s->closing = true;
                if (!s->fire(2)) {
                    s->closing = false;
                    return 0;
                }
            }
            if (msg == WM_DESTROY) {
                s->closing = true;
                s->fire(3);
                s->ready = false;
            }
        }
        if (pane && s->ready && !s->busy) {
            if (msg == WM_SIZING && !s->menu && s->band() && s->floating && lp && find_child_toolbar(w)) {
                auto *wr = reinterpret_cast<RECT *>(lp);
                RECT chrome{0, 0, 0, 0};
                AdjustWindowRectEx(&chrome, GetWindowLongW(w, GWL_STYLE), FALSE, GetWindowLongW(w, GWL_EXSTYLE));
                const int dx = (chrome.right - chrome.left);
                const int dy = (chrome.bottom - chrome.top);
                const int cw = std::max<int>(28, (wr->right - wr->left) - dx);
                SIZE need = sync_child_toolbar(*s, cw);
                if (need.cy > 0) {
                    const int total_h = need.cy + dy;
                    if (wp == WMSZ_TOP || wp == WMSZ_TOPLEFT || wp == WMSZ_TOPRIGHT)
                        wr->top = wr->bottom - total_h;
                    else
                        wr->bottom = wr->top + total_h;
                    return TRUE;
                }
            }
            if (msg == WM_SETCURSOR && !s->floating && !s->band()) {
                const UINT ht = LOWORD(lp);
                if (ht == HTSIZE) {
                    const int e = s->edge ? s->edge : s->props.side;
                    SetCursor(LoadCursorW(nullptr, (e == 1 || e == 2) ? IDC_SIZEWE : IDC_SIZENS));
                    return TRUE;
                }
                if ((ht == HTTOP || ht == HTLEFT) && is_active_combo_secondary(*s)) {
                    SetCursor(LoadCursorW(nullptr, ht == HTTOP ? IDC_SIZENS : IDC_SIZEWE));
                    return TRUE;
                }
            }
            if (msg == WM_NCACTIVATE && s->floating && wp == TRUE && !syncing_nc()) {
                HWND root = s->form_root ? s->form_root : GetAncestor(s->owner, GA_ROOT);
                if (root && IsWindow(root)) {
                    syncing_nc() = true;
                    SendMessageW(root, WM_NCACTIVATE, TRUE, reinterpret_cast<LPARAM>(w));
                    syncing_nc() = false;
                }
            }
            if (msg == WM_NCLBUTTONDBLCLK && wp == HTCAPTION) {
                floating(*s, !s->floating);
                return 0;
            }
            if (msg == WM_NCLBUTTONDOWN && s->floating && wp == HTCAPTION) {
                SetWindowPos(w, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
                POINT p{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
                if (DragDetect(w, p) && s->ready) {
                    track_dock_drag(*s, p);
                }
                return 0;
            }
            if (msg == WM_NCLBUTTONDOWN && !s->floating) {
                if (wp == HTSIZE && !s->band()) {
                    POINT pt{};
                    GetCursorPos(&pt);
                    const int e = s->edge ? s->edge : s->props.side;
                    auto master = is_active_combo_secondary(*s) ? s->combo_master.lock() : s;
                    s->resizing_edge = true;
                    s->split_origin_pos = (e == 1 || e == 2) ? pt.x : pt.y;
                    s->split_origin_size = (e == 1 || e == 2) ? master->width : master->height;
                    SetCapture(w);
                    return 0;
                }
                if ((wp == HTTOP || wp == HTLEFT) && !s->band() && is_active_combo_secondary(*s)) {
                    auto master = s->combo_master.lock();
                    RECT mr{}, sr{};
                    GetWindowRect(master->hwnd, &mr);
                    GetWindowRect(w, &sr);
                    POINT pt{};
                    GetCursorPos(&pt);
                    const bool vert_stack = (s->edge == 1 || s->edge == 2);
                    s->resizing_combo = true;
                    s->split_origin_pos = vert_stack ? pt.y : pt.x;
                    s->split_origin_size = master->combo_permille;
                    s->combo_origin_span = std::max<int>(
                        96, vert_stack ? (sr.bottom - mr.top) : (sr.right - mr.left));
                    SetCapture(w);
                    return 0;
                }
                if ((wp == HTREDUCE || wp == HTSYSMENU) && !s->band() && s->caption == Compact) {
                    s->compact_btn_down = (wp == HTREDUCE) ? 0 : 1;
                    s->compact_btn_pushed = true;
                    SetCapture(w);
                    RedrawWindow(w, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW);
                    return 0;
                }
                if (wp == HTCAPTION) {
                    POINT p{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
                    if (DragDetect(w, p) && s->ready) {
                        track_dock_drag(*s, p);
                    }
                    return 0;
                }
            }
            if (msg == WM_MOUSEMOVE && (s->resizing_edge || s->resizing_combo || s->compact_btn_down >= 0)) {
                POINT pt{};
                GetCursorPos(&pt);
                if (s->resizing_combo) {
                    if (auto master = s->combo_master.lock()) {
                        const bool vert_stack = (s->edge == 1 || s->edge == 2);
                        const int delta = (vert_stack ? pt.y : pt.x) - s->split_origin_pos;
                        const int dperm = MulDiv(delta, 1000, std::max(96, s->combo_origin_span));
                        const int next_p = std::clamp<int>(s->split_origin_size + dperm, 150, 850);
                        if (next_p != master->combo_permille) {
                            master->combo_permille = next_p;
                            arrange(state(s->owner));
                        }
                    }
                    return 0;
                }
                if (s->resizing_edge) {
                    const int e = s->edge ? s->edge : s->props.side;
                    auto master = is_active_combo_secondary(*s) ? s->combo_master.lock() : s;
                    RECT pr = area(s->owner);
                    if (e == 1 || e == 2) {
                        const int delta = (e == 1) ? (pt.x - s->split_origin_pos) : (s->split_origin_pos - pt.x);
                        const int max_w = std::max<int>(80, (pr.right - pr.left) - 100);
                        const int next_w = std::clamp<int>(s->split_origin_size + delta, 64, max_w);
                        if (next_w != master->width) {
                            master->width = next_w;
                            s->width = next_w;
                            arrange(state(s->owner));
                        }
                    } else if (e == 3 || e == 4) {
                        const int delta = (e == 3) ? (pt.y - s->split_origin_pos) : (s->split_origin_pos - pt.y);
                        const int max_h = std::max<int>(80, (pr.bottom - pr.top) - 100);
                        const int next_h = std::clamp<int>(s->split_origin_size + delta, 64, max_h);
                        if (next_h != master->height) {
                            master->height = next_h;
                            s->height = next_h;
                            arrange(state(s->owner));
                        }
                    }
                    return 0;
                }
                if (s->compact_btn_down >= 0) {
                    RECT wr{};
                    GetWindowRect(w, &wr);
                    auto cl = compute_cool_layout(*s, wr.right - wr.left, wr.bottom - wr.top);
                    POINT loc{pt.x - wr.left, pt.y - wr.top};
                    const RECT &target_rc = (s->compact_btn_down == 0) ? cl.btn_float_rc : cl.btn_close_rc;
                    const bool pushed = PtInRect(&target_rc, loc) != FALSE;
                    if (pushed != s->compact_btn_pushed) {
                        s->compact_btn_pushed = pushed;
                        RedrawWindow(w, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW);
                    }
                    return 0;
                }
            }
            if (msg == WM_LBUTTONUP && (s->resizing_edge || s->resizing_combo || s->compact_btn_down >= 0)) {
                if (s->resizing_edge || s->resizing_combo) {
                    s->resizing_edge = false;
                    s->resizing_combo = false;
                    if (GetCapture() == w) ReleaseCapture();
                    return 0;
                }
                const int btn = s->compact_btn_down;
                const bool fire_btn = s->compact_btn_pushed;
                s->compact_btn_down = -1;
                s->compact_btn_pushed = false;
                if (GetCapture() == w) ReleaseCapture();
                RedrawWindow(w, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW);
                if (fire_btn) {
                    if (btn == 0)
                        floating(*s, true);
                    else if (btn == 1)
                        ShowWindow(w, SW_HIDE);
                }
                return 0;
            }
            if (msg == WM_CAPTURECHANGED && (s->resizing_edge || s->resizing_combo || s->compact_btn_down >= 0)) {
                s->resizing_edge = false;
                s->resizing_combo = false;
                if (s->compact_btn_down >= 0) {
                    s->compact_btn_down = -1;
                    s->compact_btn_pushed = false;
                    RedrawWindow(w, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE);
                }
            }
            if (msg == WM_MOVING) {
                s->moving = true;
                if (s->floating) {
                    const bool force_float = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                    POINT pt{};
                    GetCursorPos(&pt);
                    auto t = force_float ? DropTarget{} : compute_drop_target(*s, pt);
                    if (t.valid)
                        preview_overlay().show(t.preview_screen, true);
                    else
                        preview_overlay().hide();
                }
            }
            if (msg == WM_EXITSIZEMOVE && s->moving) {
                s->moving = false;
                preview_overlay().hide();
                if (s->floating) drop(*s);
            }
            if (msg == WM_CAPTURECHANGED && s->moving) {
                preview_overlay().hide();
            }
            if (msg == WM_CLOSE) {
                preview_overlay().hide();
                if (s->floating) floating(*s, false);
                return 0;
            }
            if (msg == WM_SETTEXT && s->floating && s->mini_frame && IsWindow(s->mini_frame) && lp) {
                SetWindowTextW(s->mini_frame, reinterpret_cast<LPCWSTR>(lp));
            }
            if (msg == WM_SHOWWINDOW && lp == 0 && s->floating && s->mini_frame && IsWindow(s->mini_frame)) {
                ShowWindow(s->mini_frame, wp ? SW_SHOWNOACTIVATE : SW_HIDE);
            }
            if (msg == WM_WINDOWPOSCHANGED &&
                (reinterpret_cast<WINDOWPOS *>(lp)->flags & (SWP_SHOWWINDOW | SWP_HIDEWINDOW))) {
                const auto wflags = reinterpret_cast<WINDOWPOS *>(lp)->flags;
                if (s->floating && s->mini_frame && IsWindow(s->mini_frame)) {
                    if (wflags & SWP_SHOWWINDOW) ShowWindow(s->mini_frame, SW_SHOWNOACTIVATE);
                    else if (wflags & SWP_HIDEWINDOW) ShowWindow(s->mini_frame, SW_HIDE);
                }
                if (is_dock_parent(*s)) arrange(state(s->owner));
            }
        }
        if (!s->hwnd) return 0;
    }
    return DefSubclassProc(w, msg, wp, lp);
}

} // namespace workspace::detail
