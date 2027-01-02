#include "workspace_internal.h"
#include <algorithm>
#include <climits>
#include <cstdlib>
#include <map>
#include <utility>

namespace workspace::detail {

DropTarget compute_drop_target(Unit &s, POINT screen_pt) {
    DropTarget t{};
    if (!s.owner || !IsWindow(s.owner)) return t;
    POINT p = screen_pt;
    ScreenToClient(s.owner, &p);
    RECT r = area(s.owner);
    if (!PtInRect(&r, p)) return t;

    const int margin = GetSystemMetrics(SM_CYCAPTION) * 2;
    auto to_screen = [&](RECT cr) {
        MapWindowPoints(s.owner, nullptr, reinterpret_cast<POINT *>(&cr), 2);
        return cr;
    };

    if (s.band()) {
        std::vector<Ref> top_bars, bot_bars;
        int top_end = 0;
        int bot_start = r.bottom;
        int left_end = 0;
        int right_start = r.right;
        if (is_dock_parent(s)) {
            for (auto w = GetWindow(s.owner, GW_CHILD); w; w = GetWindow(w, GW_HWNDNEXT)) {
                auto b = state(w);
                if (!b || b->hwnd == s.hwnd || !b->band() || b->floating || !IsWindowVisible(w)) continue;
                RECT br{};
                GetWindowRect(w, &br);
                MapWindowPoints(nullptr, s.owner, reinterpret_cast<POINT *>(&br), 2);
                if (b->edge == 3) {
                    top_end = std::max<int>(top_end, br.bottom);
                    if (!b->spans_full_row()) top_bars.push_back(b);
                } else if (b->edge == 4) {
                    bot_start = std::min<int>(bot_start, br.top);
                    if (!b->spans_full_row()) bot_bars.push_back(b);
                } else if (b->edge == 1) {
                    left_end = std::max<int>(left_end, br.right);
                } else if (b->edge == 2) {
                    right_start = std::min<int>(right_start, br.left);
                }
            }
        }

        const int top_zone = std::max(margin, top_end + margin / 2);
        const int bot_zone = std::min<int>(r.bottom - margin, bot_start - margin / 2);
        const bool can_vert = !s.menu || s.allow_vert_dock;
        const int left_zone = std::max(margin, left_end + margin / 2);
        const int right_zone = std::min<int>(r.right - margin, right_start - margin / 2);

        const bool in_top = p.y <= top_zone;
        const bool in_bot = p.y >= bot_zone;
        const bool in_left = can_vert && p.x <= left_zone;
        const bool in_right = can_vert && p.x >= right_zone;
        if (!in_top && !in_bot && !in_left && !in_right) return t;

        int chosen = 3;
        if (in_top || in_bot) {
            chosen = in_top ? 3 : 4;
            int dy = in_top ? p.y : (r.bottom - p.y);
            if (in_left && p.x < dy && p.y > top_end) chosen = 1;
            if (in_right && (r.right - p.x) < dy && p.y > top_end) chosen = 2;
        } else {
            chosen = in_left ? 1 : 2;
        }

        t.valid = true;
        t.edge = chosen;

        if (chosen == 1 || chosen == 2) {
            const int thick = s.menu ? s.menu->thickness() : natural_band_height(s);
            RECT cr = r;
            cr.top = top_end;
            cr.bottom = std::max<LONG>(cr.top + 48, bot_start);
            if (chosen == 1) {
                cr.left = left_end;
                cr.right = std::min<LONG>(r.right, cr.left + thick);
            } else {
                cr.right = right_start;
                cr.left = std::max<LONG>(r.left, cr.right - thick);
            }
            t.row_id = s.menu ? -1000 : 0;
            t.col_order = 0;
            t.preview_screen = to_screen(cr);
            return t;
        }

        // Full-row MenuStrip always docks on its own top/bottom row.
        if (s.spans_full_row()) {
            const int h = s.menu->thickness();
            RECT cr{r.left, chosen == 3 ? r.top : (r.bottom - h), r.right, chosen == 3 ? (r.top + h) : r.bottom};
            t.row_id = -1000;
            t.col_order = 0;
            t.preview_screen = to_screen(cr);
            return t;
        }

        // Multi-band Toolbar: check if cursor lands INSIDE an existing row (same-row side-by-side)
        // or between/outside rows (new row)!
        auto &bars = (chosen == 3) ? top_bars : bot_bars;
        struct RowInfo {
            int row_id;
            int top;
            int bottom;
            std::vector<std::pair<RECT, Ref>> items;
        };
        std::map<int, RowInfo> row_map;
        for (auto &b : bars) {
            RECT br{};
            GetWindowRect(b->hwnd, &br);
            MapWindowPoints(nullptr, s.owner, reinterpret_cast<POINT *>(&br), 2);
            auto &ri = row_map[b->row_id];
            if (ri.items.empty()) {
                ri.row_id = b->row_id;
                ri.top = br.top;
                ri.bottom = br.bottom;
            } else {
                ri.top = std::min<int>(ri.top, br.top);
                ri.bottom = std::max<int>(ri.bottom, br.bottom);
            }
            ri.items.push_back({br, b});
        }
        std::vector<RowInfo> rows;
        for (auto &kv : row_map) {
            auto &ri = kv.second;
            std::stable_sort(ri.items.begin(), ri.items.end(),
                             [](const auto &a, const auto &b) { return a.first.left < b.first.left; });
            rows.push_back(std::move(ri));
        }

        const int bw = std::min<int>(natural_band_width(s), std::max<int>(48, r.right - r.left));
        const int bh = natural_band_height(s);

        // Check same-row hit (cursor inside [row.top + 4, row.bottom - 4])
        for (auto &ri : rows) {
            if (p.y >= ri.top + 4 && p.y <= ri.bottom - 4) {
                t.same_row = true;
                t.row_id = ri.row_id;
                int insert_x = r.left;
                int col = -5;
                for (size_t i = 0; i < ri.items.size(); ++i) {
                    const RECT &ir = ri.items[i].first;
                    const int mid_x = (ir.left + ir.right) / 2;
                    if (p.x >= mid_x) {
                        col = ri.items[i].second->col_order + 5;
                        insert_x = ir.right;
                    } else {
                        if (i == 0) {
                            col = ri.items[i].second->col_order - 5;
                            insert_x = ir.left;
                        }
                        break;
                    }
                }
                t.col_order = col;
                int x1 = std::min<int>(insert_x, std::max<int>(r.left, r.right - bw));
                RECT cr{x1, ri.top, std::min<int>(r.right, x1 + bw), ri.bottom};
                t.preview_screen = to_screen(cr);
                return t;
            }
        }

        // Otherwise insert as a NEW row at the appropriate vertical slot.
        int insert_y = (chosen == 3) ? top_end : std::max<int>(r.top, bot_start - bh);
        int new_rid = rows.empty() ? 0 : (rows.back().row_id + 10);
        for (size_t i = 0; i < rows.size(); ++i) {
            int mid_y = (rows[i].top + rows[i].bottom) / 2;
            if ((chosen == 3 && p.y < mid_y) || (chosen == 4 && p.y > mid_y)) {
                new_rid = rows[i].row_id - 5;
                insert_y = (chosen == 3) ? rows[i].top : std::max<int>(r.top, rows[i].bottom - bh);
                break;
            }
        }
        t.same_row = false;
        t.row_id = new_rid;
        t.col_order = 0;
        RECT cr{r.left, insert_y, std::min<int>(r.right, r.left + bw),
                std::min<int>(r.bottom, insert_y + bh)};
        t.preview_screen = to_screen(cr);
        return t;
    }

    // Regular DockPane: match arrange() layering so the dock preview never overlaps
    // top/bottom toolbars or top/bottom docked panes (e.g. 信息面板).
    int band_top = r.top;
    int band_bottom = r.bottom;
    int hpane_top = r.top;
    int hpane_bottom = r.bottom;
    int vband_left = r.left;
    int vband_right = r.right;
    int spane_left = r.left;
    int spane_right = r.right;
    if (is_dock_parent(s)) {
        for (auto w = GetWindow(s.owner, GW_CHILD); w; w = GetWindow(w, GW_HWNDNEXT)) {
            auto b = state(w);
            if (!b || b->hwnd == s.hwnd || b->kind != Kind::Pane || b->floating || !IsWindowVisible(w)) continue;
            RECT br{};
            GetWindowRect(w, &br);
            MapWindowPoints(nullptr, s.owner, reinterpret_cast<POINT *>(&br), 2);
            if (b->band()) {
                if (b->edge == 3) band_top = std::max<int>(band_top, br.bottom);
                else if (b->edge == 4) band_bottom = std::min<int>(band_bottom, br.top);
                else if (b->edge == 1) vband_left = std::max<int>(vband_left, br.right);
                else if (b->edge == 2) vband_right = std::min<int>(vband_right, br.left);
            }
        }
        hpane_top = band_top;
        hpane_bottom = band_bottom;
        spane_left = vband_left;
        spane_right = vband_right;
        for (auto w = GetWindow(s.owner, GW_CHILD); w; w = GetWindow(w, GW_HWNDNEXT)) {
            auto b = state(w);
            if (!b || b->hwnd == s.hwnd || b->kind != Kind::Pane || b->band() || b->floating || !IsWindowVisible(w))
                continue;
            RECT br{};
            GetWindowRect(w, &br);
            MapWindowPoints(nullptr, s.owner, reinterpret_cast<POINT *>(&br), 2);
            if (b->edge == 3) hpane_top = std::max<int>(hpane_top, br.bottom);
            else if (b->edge == 4) hpane_bottom = std::min<int>(hpane_bottom, br.top);
            else if (b->edge == 1) spane_left = std::max<int>(spane_left, br.right);
            else if (b->edge == 2) spane_right = std::min<int>(spane_right, br.left);
        }
    }
    if (hpane_bottom < hpane_top + 48) {
        hpane_top = band_top;
        hpane_bottom = band_bottom;
    }
    if (spane_right < spane_left + 48) {
        spane_left = vband_left;
        spane_right = vband_right;
    }

    const bool in_left = (p.x >= vband_left - 16 && p.x <= spane_left + margin &&
                          p.y >= hpane_top && p.y <= hpane_bottom);
    const bool in_right = (p.x <= vband_right + 16 && p.x >= spane_right - margin &&
                           p.y >= hpane_top && p.y <= hpane_bottom);
    const bool in_top = (p.y >= band_top - 16 && p.y <= hpane_top + margin);
    const bool in_bottom = (p.y <= band_bottom + 16 && p.y >= hpane_bottom - margin);
    if (!in_left && !in_right && !in_top && !in_bottom) return t;

    int best_edge = 0;
    int best_dist = INT_MAX;
    auto consider = [&](bool ok, int edge, int dist) {
        if (ok && dist < best_dist) {
            best_dist = dist;
            best_edge = edge;
        }
    };
    consider(in_left, 1, std::abs(p.x - spane_left));
    consider(in_right, 2, std::abs(spane_right - p.x));
    consider(in_top, 3, std::abs(p.y - hpane_top));
    consider(in_bottom, 4, std::abs(hpane_bottom - p.y));
    if (best_edge == 0) return t;

    t.valid = true;
    t.edge = best_edge;
    const int full_w = std::max<int>(1, r.right - r.left);
    const int full_h = std::max<int>(1, r.bottom - r.top);
    const int avail_w = std::max<int>(80, spane_right - spane_left);
    int pw = s.width;
    if (pw > full_w / 2) pw = std::max<int>(160, full_w / 4);
    pw = std::clamp<int>(pw, 80, avail_w);
    int ph = s.height;
    if (ph > full_h / 2) ph = std::max<int>(120, full_h / 4);
    ph = std::clamp<int>(ph, 80, std::max<int>(80, band_bottom - band_top));

    RECT cr{};
    switch (t.edge) {
    case 1:
        cr = RECT{spane_left, hpane_top, spane_left + pw, hpane_bottom};
        break;
    case 2:
        cr = RECT{spane_right - pw, hpane_top, spane_right, hpane_bottom};
        break;
    case 3:
        cr = RECT{r.left, hpane_top, r.right, std::min<int>(band_bottom, hpane_top + ph)};
        break;
    case 4:
        cr = RECT{r.left, std::max<int>(band_top, hpane_bottom - ph), r.right, hpane_bottom};
        break;
    }
    t.preview_screen = to_screen(cr);
    return t;
}

void commit_dock_target(Unit &s, const DropTarget &t) {
    if (!t.valid) return;
    const bool edge_changed = (s.edge != t.edge);
    if (edge_changed) {
        s.combo_master.reset();
        if (is_dock_parent(s)) {
            for (auto ch = GetWindow(s.owner, GW_CHILD); ch; ch = GetWindow(ch, GW_HWNDNEXT)) {
                if (auto u = state(ch); u && u->combo_master.lock().get() == &s) u->combo_master.reset();
            }
        }
    }
    s.edge = t.edge;
    if (s.band()) {
        s.row_id = t.row_id;
        s.col_order = t.col_order;
        if (is_dock_parent(s) && !s.spans_full_row()) {
            std::vector<Ref> siblings;
            for (auto w = GetWindow(s.owner, GW_CHILD); w; w = GetWindow(w, GW_HWNDNEXT)) {
                auto b = state(w);
                if (b && b->band() && !b->spans_full_row() && b->edge == s.edge &&
                    (!b->floating || b->hwnd == s.hwnd)) {
                    siblings.push_back(b);
                }
            }
            if (auto self_ref = state(s.hwnd)) {
                if (std::find(siblings.begin(), siblings.end(), self_ref) == siblings.end())
                    siblings.push_back(self_ref);
            }
            std::map<int, std::vector<Ref>> by_row;
            for (auto &b : siblings) by_row[b->row_id].push_back(b);
            int nr = 0;
            for (auto &kv : by_row) {
                auto &vec = kv.second;
                std::stable_sort(vec.begin(), vec.end(),
                                 [](const auto &a, const auto &b) { return a->col_order < b->col_order; });
                int nc = 0;
                for (auto &b : vec) {
                    b->row_id = nr;
                    b->col_order = nc;
                    nc += 10;
                }
                nr += 10;
            }
        }
        if (s.floating) {
            floating(s, false);
        } else {
            if (is_dock_parent(s)) arrange(state(s.owner));
            else if (s.menu) place_standalone_menubar(s);
            fill_single(s);
            s.fire(0);
        }
        return;
    }

    auto r = area(s.owner);
    const int full_w = std::max<int>(1, r.right - r.left);
    const int full_h = std::max<int>(1, r.bottom - r.top);
    if (s.edge < 3 && s.width > full_w / 2) s.width = std::max<int>(160, full_w / 4);
    if (s.edge > 2 && s.height > full_h / 2) s.height = std::max<int>(120, full_h / 4);
    if (s.floating) {
        floating(s, false);
    } else if (is_dock_parent(s)) {
        arrange(state(s.owner));
        fill_single(s);
        s.fire(0);
    }
}

void drop(Unit &s) {
    preview_overlay().hide();
    if (GetKeyState(VK_CONTROL) & 0x8000) return;
    POINT pt{};
    GetCursorPos(&pt);
    DropTarget t = compute_drop_target(s, pt);
    if (!t.valid) return;
    commit_dock_target(s, t);
}

// Classic VC6 / MFC 5.95 CDockContext::Track modal drag loop:
//   - Keeps the real pane undisturbed while moving a hollow outline tracker:
//       * thin 2px hollow frame when snapped to a dock target (Ctrl suppresses docking)
//       * thick 4px halftone checkerboard frame when floating
//   - Esc or right-click cancels cleanly; LButtonUp commits dock or float.
void track_dock_drag(Unit &s, POINT start_pt) {
    HWND pane_w = s.hwnd;
    HWND drag_w = outer_hwnd(s);
    if (!s.ready || !IsWindow(pane_w) || !IsWindow(drag_w) || !s.owner || !IsWindow(s.owner)) return;
    if (GetCapture() != nullptr) return;
    Ref guard = state(pane_w);
    if (!guard) return;

    RECT start_wr{};
    GetWindowRect(drag_w, &start_wr);
    int fw = std::max<int>(120, start_wr.right - start_wr.left);
    int fh = std::max<int>(64, start_wr.bottom - start_wr.top);
    if (!s.floating) {
        const DWORD mf_style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME;
        const DWORD mf_ex = WS_EX_TOOLWINDOW;
        if (s.menu) {
            SIZE sz = s.menu->ideal_size(0);
            RECT box{0, 0, sz.cx, sz.cy};
            AdjustWindowRectEx(&box, mf_style, FALSE, mf_ex);
            fw = std::max<int>(120, box.right - box.left);
            fh = std::max<int>(36, box.bottom - box.top);
        } else if (s.band()) {
            RECT box{0, 0, std::max(48, natural_band_width(s) - 12), std::max(24, natural_band_height(s) - 4)};
            AdjustWindowRectEx(&box, mf_style, FALSE, mf_ex);
            fw = std::max<int>(80, box.right - box.left);
            fh = std::max<int>(36, box.bottom - box.top);
        } else {
            RECT cr{};
            GetClientRect(pane_w, &cr);
            RECT box{0, 0, std::clamp<int>(cr.right - cr.left, 160, 560),
                     std::clamp<int>(cr.bottom - cr.top, 100, 460)};
            AdjustWindowRectEx(&box, mf_style, FALSE, mf_ex);
            fw = box.right - box.left;
            fh = box.bottom - box.top;
        }
    }

    int off_x = start_pt.x - start_wr.left;
    int off_y = start_pt.y - start_wr.top;
    if (!s.floating) {
        off_x = std::clamp<int>(off_x, 16, std::max<int>(16, fw - 24));
        off_y = std::clamp<int>(off_y, 6, 16);
    }

    auto calc_float_rect = [&](POINT pt) {
        return RECT{pt.x - off_x, pt.y - off_y, pt.x - off_x + fw, pt.y - off_y + fh};
    };

    auto update_tracker = [&](POINT pt) {
        const bool force_float = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        DropTarget t{};
        if (!force_float) t = compute_drop_target(s, pt);
        if (t.valid) {
            preview_overlay().show(t.preview_screen, true);
        } else if (s.allow_float) {
            preview_overlay().show(calc_float_rect(pt), false);
        } else {
            preview_overlay().hide();
        }
    };

    SetCapture(drag_w);
    POINT end_pt = start_pt;
    POINT live_pt{};
    if (GetCursorPos(&live_pt)) end_pt = live_pt;
    update_tracker(end_pt);

    bool commit = false;
    MSG msg{};
    while (GetCapture() == drag_w && s.ready && IsWindow(pane_w) && IsWindow(drag_w)) {
        if (!GetMessageW(&msg, nullptr, 0, 0)) {
            PostQuitMessage(static_cast<int>(msg.wParam));
            break;
        }
        switch (msg.message) {
        case WM_MOUSEMOVE:
            if (!GetCursorPos(&end_pt)) end_pt = msg.pt;
            update_tracker(end_pt);
            break;
        case WM_KEYDOWN:
            if (msg.wParam == VK_ESCAPE) {
                ReleaseCapture();
                break;
            }
            if (msg.wParam == VK_CONTROL) {
                if (GetCursorPos(&live_pt)) end_pt = live_pt;
                update_tracker(end_pt);
            }
            break;
        case WM_KEYUP:
            if (msg.wParam == VK_CONTROL) {
                if (GetCursorPos(&live_pt)) end_pt = live_pt;
                update_tracker(end_pt);
            }
            break;
        case WM_RBUTTONDOWN:
            ReleaseCapture();
            break;
        case WM_LBUTTONUP:
            if (!GetCursorPos(&end_pt)) end_pt = msg.pt;
            commit = true;
            ReleaseCapture();
            break;
        default:
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            break;
        }
    }

    preview_overlay().hide();
    if (!commit || !s.ready || !IsWindow(pane_w)) return;

    const bool force_float = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    DropTarget t{};
    if (!force_float) t = compute_drop_target(s, end_pt);
    if (t.valid) {
        commit_dock_target(s, t);
    } else if (s.allow_float) {
        const RECT fr = calc_float_rect(end_pt);
        if (!s.floating) floating(s, true);
        HWND host = outer_hwnd(s);
        if (s.ready && s.floating && IsWindow(host)) {
            SetWindowPos(host, HWND_TOP, fr.left, fr.top, fr.right - fr.left, fr.bottom - fr.top,
                         SWP_NOACTIVATE | SWP_SHOWWINDOW);
        }
    }
}

} // namespace workspace::detail
