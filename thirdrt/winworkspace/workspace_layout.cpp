#include "workspace_internal.h"
#include <algorithm>
#include <cwchar>

namespace workspace::detail {

HWND find_child_toolbar(HWND pane_hwnd) {
    if (!pane_hwnd || !IsWindow(pane_hwnd)) return nullptr;
    HWND first = GetWindow(pane_hwnd, GW_CHILD);
    if (!first || GetWindow(first, GW_HWNDNEXT)) return nullptr;
    wchar_t cls[64]{};
    if (GetClassNameW(first, cls, 64) > 0 && _wcsicmp(cls, TOOLBARCLASSNAMEW) == 0) return first;
    return nullptr;
}

// Synchronize an embedded Win32 ToolbarWindow32 (e.g. iext 工具条) between
// horizontal single-row, vertical single-column (Left/Right dock), and floating multi-row wrap.
SIZE sync_child_toolbar(Unit &pane, int wrap_width) {
    HWND tb = find_child_toolbar(pane.hwnd);
    if (!tb) return {};
    LONG style = GetWindowLongW(tb, GWL_STYLE);
    if (!(style & TBSTYLE_WRAPABLE)) SetWindowLongW(tb, GWL_STYLE, style | TBSTYLE_WRAPABLE);
    const int count = static_cast<int>(SendMessageW(tb, TB_BUTTONCOUNT, 0, 0));
    if (count <= 0) return {};

    const bool vert = pane.vertical_band();
    const DWORD bsz = static_cast<DWORD>(SendMessageW(tb, TB_GETBUTTONSIZE, 0, 0));
    const int btn_w = std::max<int>(22, LOWORD(bsz));
    const int btn_h = std::max<int>(22, HIWORD(bsz));

    if (vert) {
        // Single-column vertical toolbar (1:1 MFC CToolBar vertical dock).
        int total_h = 0;
        for (int i = 0; i < count; ++i) {
            TBBUTTON b{};
            if (!SendMessageW(tb, TB_GETBUTTON, static_cast<WPARAM>(i), reinterpret_cast<LPARAM>(&b))) continue;
            if (b.fsState & TBSTATE_HIDDEN) continue;
            if (!(b.fsState & TBSTATE_WRAP)) {
                SendMessageW(tb, TB_SETSTATE, static_cast<WPARAM>(b.idCommand),
                             MAKELONG(b.fsState | TBSTATE_WRAP, 0));
            }
            total_h += (b.fsStyle & BTNS_SEP) ? 8 : btn_h;
        }
        SendMessageW(tb, TB_AUTOSIZE, 0, 0);
        RECT last{};
        for (int i = count - 1; i >= 0; --i) {
            if (SendMessageW(tb, TB_GETITEMRECT, static_cast<WPARAM>(i), reinterpret_cast<LPARAM>(&last)) &&
                last.bottom > last.top) {
                total_h = std::max<int>(total_h, last.bottom + 2);
                break;
            }
        }
        return {btn_w + 2, std::max<int>(btn_h, total_h)};
    }

    if (pane.floating && wrap_width > 0) {
        // Floating multi-row wrap based on current client width.
        int x = 0;
        int rows = 1;
        int max_x = 0;
        for (int i = 0; i < count; ++i) {
            TBBUTTON b{};
            if (!SendMessageW(tb, TB_GETBUTTON, static_cast<WPARAM>(i), reinterpret_cast<LPARAM>(&b))) continue;
            if (b.fsState & TBSTATE_HIDDEN) continue;
            int iw = (b.fsStyle & BTNS_SEP) ? 8 : btn_w;
            bool need_wrap = false;
            if (i + 1 < count) {
                TBBUTTON nb{};
                int nw = btn_w;
                if (SendMessageW(tb, TB_GETBUTTON, static_cast<WPARAM>(i + 1), reinterpret_cast<LPARAM>(&nb)))
                    nw = (nb.fsStyle & BTNS_SEP) ? 8 : btn_w;
                if (x + iw + nw > wrap_width && x + iw > 0) need_wrap = true;
            }
            BYTE want = need_wrap ? static_cast<BYTE>(b.fsState | TBSTATE_WRAP)
                                  : static_cast<BYTE>(b.fsState & ~TBSTATE_WRAP);
            if (want != b.fsState) SendMessageW(tb, TB_SETSTATE, static_cast<WPARAM>(b.idCommand), MAKELONG(want, 0));
            x += iw;
            max_x = std::max(max_x, x);
            if (need_wrap) {
                x = 0;
                ++rows;
            }
        }
        SendMessageW(tb, TB_AUTOSIZE, 0, 0);
        return {std::max(btn_w, max_x), std::max(btn_h, rows * btn_h + 2)};
    }

    // Horizontal single-row toolbar.
    for (int i = 0; i < count; ++i) {
        TBBUTTON b{};
        if (!SendMessageW(tb, TB_GETBUTTON, static_cast<WPARAM>(i), reinterpret_cast<LPARAM>(&b))) continue;
        if (b.fsState & TBSTATE_WRAP) {
            SendMessageW(tb, TB_SETSTATE, static_cast<WPARAM>(b.idCommand),
                         MAKELONG(b.fsState & ~TBSTATE_WRAP, 0));
        }
    }
    SendMessageW(tb, TB_AUTOSIZE, 0, 0);
    SIZE sz{};
    if (SendMessageW(tb, TB_GETMAXSIZE, 0, reinterpret_cast<LPARAM>(&sz)) && sz.cx > 0) return sz;
    return {btn_w, btn_h};
}

void fill_single(Unit &s) {
    if (s.menu) {
        HWND client = s.id.design ? nullptr : find_mdi_client(s.owner, s.form_root);
        const int eff_edge = s.edge ? s.edge : (s.props.side ? s.props.side : 3);
        s.menu->layout(client, eff_edge, s.floating, s.allow_float);
        return;
    }
    if (s.band() && !s.id.design) {
        RECT cr = area(s.hwnd);
        sync_child_toolbar(s, s.floating ? (cr.right - cr.left) : 0);
    }
    HWND child = GetWindow(s.hwnd, GW_CHILD);
    if (s.props.fill && child && !GetWindow(child, GW_HWNDNEXT)) place(child, area(s.hwnd));
}

void place_standalone_menubar(Unit &s) {
    if (!s.menu || s.id.design || !s.ready || s.floating || !s.owner || is_dock_parent(s)) return;
    if (!s.edge) s.edge = 3;
    if (!s.allow_vert_dock && (s.edge == 1 || s.edge == 2)) s.edge = 3;
    const int thick = s.menu->thickness();
    s.width = thick;
    s.height = thick;
    RECT r = area(s.owner);
    RECT next = r;
    switch (s.edge) {
    case 1:
        next.right = std::min<LONG>(r.right, r.left + thick);
        break;
    case 2:
        next.left = std::max<LONG>(r.left, r.right - thick);
        break;
    case 4:
        next.top = std::max<LONG>(r.top, r.bottom - thick);
        break;
    default:
        next.bottom = std::min<LONG>(r.bottom, r.top + thick);
        break;
    }
    place(s.hwnd, next);
    fill_single(s);
    refit_siblings(s.owner);
}

int nearest(RECT r, POINT p) {
    LONG distance[]{p.x - r.left, r.right - p.x, p.y - r.top, r.bottom - p.y};
    return int(std::min_element(distance, distance + 4) - distance) + 1;
}

// Compute tight content-hugging width/height for toolbar bands (matching MFC CToolBar capsules).
int natural_band_width(const Unit &pane) {
    if (pane.menu) return pane.menu->thickness();
    constexpr int kNcHorz = 12; // 9px left gripper + 3px right border
    HWND first = GetWindow(pane.hwnd, GW_CHILD);
    if (first && !GetWindow(first, GW_HWNDNEXT)) {
        wchar_t cls[64]{};
        if (GetClassNameW(first, cls, 64) > 0 && _wcsicmp(cls, TOOLBARCLASSNAMEW) == 0) {
            SIZE sz{};
            if (SendMessageW(first, TB_GETMAXSIZE, 0, reinterpret_cast<LPARAM>(&sz)) && sz.cx > 0) {
                return std::max<int>(48, sz.cx + kNcHorz + 4);
            }
        }
    }
    if (first && GetWindow(first, GW_HWNDNEXT)) {
        // Multi-control toolbar band (e.g. two ComboBoxes in 导航面板): hug rightmost child.
        int max_right = 0;
        for (HWND ch = first; ch; ch = GetWindow(ch, GW_HWNDNEXT)) {
            if (!(GetWindowLongW(ch, GWL_STYLE) & WS_VISIBLE)) continue;
            RECT cr{};
            GetWindowRect(ch, &cr);
            MapWindowPoints(nullptr, pane.hwnd, reinterpret_cast<POINT *>(&cr), 2);
            max_right = std::max<int>(max_right, cr.right);
        }
        if (max_right > 0) return std::max<int>(48, max_right + 4 + kNcHorz);
    }
    int base = pane.design_w > 0 ? pane.design_w : pane.width;
    return std::max<int>(48, base);
}

int natural_band_height(const Unit &pane) {
    if (pane.menu) return pane.menu->thickness();
    constexpr int kNcVert = 4; // 2px top + 2px bottom BDR_RAISEDINNER chrome
    int base = pane.design_h > 0 ? pane.design_h : pane.height;
    return std::max<int>(27, base + kNcVert);
}

void measure(Unit &pane) {
    RECT r{};
    GetWindowRect(pane.hwnd, &r);
    pane.width = r.right - r.left;
    pane.height = r.bottom - r.top;
    if (!pane.measured) {
        pane.design_w = pane.width;
        pane.design_h = pane.height;
        pane.measured = true;
    }
    POINT tl{r.left, r.top};
    POINT mid{(r.left + r.right) / 2, (r.top + r.bottom) / 2};
    ScreenToClient(pane.owner, &tl);
    ScreenToClient(pane.owner, &mid);
    if (pane.menu) {
        pane.row_id = -1000;
        pane.col_order = 0;
        pane.edge = pane.props.side ? pane.props.side : 3;
        const int thick = pane.menu->thickness();
        pane.width = thick;
        pane.height = thick;
        if (!pane.allow_vert_dock && (pane.edge == 1 || pane.edge == 2)) pane.edge = 3;
    } else {
        pane.edge = pane.props.side ? pane.props.side : nearest(area(pane.owner), mid);
        pane.row_id = (pane.edge >= 3) ? tl.y : tl.x;
        pane.col_order = (pane.edge >= 3) ? tl.x : tl.y;
    }
}

void normalize_band_rows(std::vector<Ref> &bands, int edge) {
    std::vector<Ref> list;
    for (auto &b : bands)
        if (b->band() && b->edge == edge && !b->spans_full_row()) list.push_back(b);
    if (list.empty()) return;
    std::stable_sort(list.begin(), list.end(), [](const Ref &a, const Ref &b) {
        if (a->row_id != b->row_id) return a->row_id < b->row_id;
        return a->col_order < b->col_order;
    });
    // Cluster initial design-time rows within 12px tolerance only on first arrange.
    int cur_row = 0;
    int last_raw = list.front()->row_id;
    int col = 0;
    for (auto &b : list) {
        if (b->row_id - last_raw > 12) {
            cur_row += 10;
            last_raw = b->row_id;
            col = 0;
        }
        b->row_id = cur_row;
        b->col_order = col;
        col += 10;
    }
}

// Keep the design-time rectangle until every sibling has been reparented.
void arrange(const Ref &manager) {
    if (!manager || manager->kind != Kind::Dock || manager->busy || !manager->ready) return;
    manager->busy = true;
    RECT r = area(manager->hwnd);
    std::vector<Ref> panes;
    HWND center{};
    bool first_measure = !manager->bands_normalized;
    for (auto w = GetWindow(manager->hwnd, GW_CHILD); w; w = GetWindow(w, GW_HWNDNEXT)) {
        auto child = state(w);
        if (!child) continue;
        if (child->kind == Kind::Client) center = w;
        if (child->kind == Kind::Pane && !child->floating && (GetWindowLongW(w, GWL_STYLE) & WS_VISIBLE))
            panes.push_back(child);
    }
    for (const auto &pane : panes) {
        if (!pane->measured) {
            measure(*pane);
        }
        if (pane->menu) {
            const int thick = pane->menu->thickness();
            pane->width = thick;
            pane->height = thick;
            if (!pane->allow_vert_dock && (pane->edge == 1 || pane->edge == 2)) pane->edge = 3;
        }
    }
    if (first_measure && !panes.empty()) {
        manager->bands_normalized = true;
        for (int e = 1; e <= 4; ++e) normalize_band_rows(panes, e);
    }

    auto layout_horiz_bands = [&](int edge) {
        std::vector<Ref> list;
        for (auto &p : panes)
            if (p->band() && p->edge == edge) list.push_back(p);
        std::stable_sort(list.begin(), list.end(), [](const Ref &a, const Ref &b) {
            if (a->spans_full_row() != b->spans_full_row()) return a->spans_full_row() > b->spans_full_row();
            if (a->row_id != b->row_id) return a->row_id < b->row_id;
            return a->col_order < b->col_order;
        });

        // Group by logical row_id, then wrap into visual rows when narrow.
        size_t i = 0;
        while (i < list.size()) {
            const int rid = list[i]->row_id;
            const bool full = list[i]->spans_full_row();
            if (full) {
                auto &b = list[i++];
                const int h = std::min<int>(std::max(0L, r.bottom - r.top), b->menu->thickness());
                RECT next = r;
                if (edge == 3) {
                    next.bottom = (r.top += h);
                } else {
                    next.top = (r.bottom -= h);
                }
                place(b->hwnd, next);
                continue;
            }
            std::vector<Ref> row;
            while (i < list.size() && !list[i]->spans_full_row() && list[i]->row_id == rid) row.push_back(list[i++]);

            // Split row into visual sub-rows if total width exceeds available width.
            size_t s = 0;
            while (s < row.size()) {
                int avail = std::max<int>(48, r.right - r.left);
                int used = 0;
                int row_h = 0;
                size_t e_idx = s;
                while (e_idx < row.size()) {
                    int bw = natural_band_width(*row[e_idx]);
                    if (e_idx > s && used + bw > avail) break;
                    used += bw;
                    row_h = std::max(row_h, natural_band_height(*row[e_idx]));
                    ++e_idx;
                }
                row_h = std::min<int>(std::max(0L, r.bottom - r.top), row_h);
                int row_y = (edge == 3) ? r.top : (r.bottom - row_h);
                if (edge == 3)
                    r.top += row_h;
                else
                    r.bottom -= row_h;

                int x = r.left;
                for (size_t k = s; k < e_idx; ++k) {
                    auto &b = row[k];
                    int bw = std::min<int>(natural_band_width(*b), std::max<int>(48, r.right - x));
                    RECT next{x, row_y, x + bw, row_y + row_h};
                    place(b->hwnd, next);
                    x += bw;
                }
                s = e_idx;
            }
        }
    };

    auto layout_vert_bands = [&](int edge) {
        std::vector<Ref> list;
        for (auto &p : panes)
            if (p->band() && p->edge == edge) list.push_back(p);
        std::stable_sort(list.begin(), list.end(), [](const Ref &a, const Ref &b) {
            if (a->spans_full_row() != b->spans_full_row()) return a->spans_full_row() > b->spans_full_row();
            if (a->row_id != b->row_id) return a->row_id < b->row_id;
            return a->col_order < b->col_order;
        });
        for (auto &b : list) {
            int bw = b->menu ? b->menu->thickness() : natural_band_height(*b);
            int bh = std::max(0L, r.bottom - r.top);
            if (!b->menu && find_child_toolbar(b->hwnd)) {
                SIZE tbsz = sync_child_toolbar(*b);
                if (tbsz.cx > 0) bw = std::max<int>(28, tbsz.cx + 4);
                if (tbsz.cy > 0) bh = std::min<int>(bh, tbsz.cy + 12);
            }
            const int w = std::min<int>(std::max(0L, r.right - r.left), bw);
            RECT next = r;
            if (edge == 1)
                next.right = (r.left += w);
            else
                next.left = (r.right -= w);
            if (!b->spans_full_row()) next.bottom = std::min<LONG>(next.bottom, next.top + std::max(48, bh));
            place(b->hwnd, next);
        }
    };

    // 1. Horizontal bands (MenuBar + multi-band toolbars) at Top and Bottom
    layout_horiz_bands(3);
    layout_horiz_bands(4);

    // 2. Non-band horizontal panes at Top and Bottom (supports dual-pane combo split)
    auto is_combo_secondary = [](const Ref &p) -> bool {
        auto m = p->combo_master.lock();
        return m && !m->floating && !p->floating && m->edge == p->edge && m->hwnd && IsWindowVisible(m->hwnd);
    };
    auto find_combo_secondary = [&](const Ref &master) -> Ref {
        for (auto &cand : panes) {
            if (!cand->band() && cand != master && cand->edge == master->edge &&
                cand->combo_master.lock() == master) {
                return cand;
            }
        }
        return {};
    };

    for (auto &pane : panes) {
        if (pane->band() || pane->edge < 3 || is_combo_secondary(pane)) continue;
        RECT next = r;
        int h = std::min<int>(std::max(0L, r.bottom - r.top), pane->height);
        if (pane->edge == 3)
            next.bottom = (r.top += h);
        else
            next.top = (r.bottom -= h);
        if (auto sec = find_combo_secondary(pane)) {
            const int span = std::max<int>(96, next.right - next.left);
            const int split_w = std::clamp<int>(MulDiv(span, pane->combo_permille, 1000), 48, span - 48);
            RECT r1{next.left, next.top, next.left + split_w, next.bottom};
            RECT r2{next.left + split_w, next.top, next.right, next.bottom};
            sec->height = pane->height;
            place(pane->hwnd, r1);
            place(sec->hwnd, r2);
        } else {
            place(pane->hwnd, next);
        }
    }

    // 3. Vertical bands (vertically docked MenuBar / toolbars) at Left and Right
    layout_vert_bands(1);
    layout_vert_bands(2);

    // 4. Side panes at Left and Right (supports 5.95 dual-pane combo split, e.g. 工作夹 + 信息面板)
    for (auto &pane : panes) {
        if (pane->band() || pane->edge >= 3 || is_combo_secondary(pane)) continue;
        RECT next = r;
        int w = std::min<int>(std::max(0L, r.right - r.left), pane->width);
        if (pane->edge == 1)
            next.right = (r.left += w);
        else
            next.left = (r.right -= w);
        if (auto sec = find_combo_secondary(pane)) {
            const int span = std::max<int>(96, next.bottom - next.top);
            const int split_h = std::clamp<int>(MulDiv(span, pane->combo_permille, 1000), 48, span - 48);
            RECT r1{next.left, next.top, next.right, next.top + split_h};
            RECT r2{next.left, next.top + split_h, next.right, next.bottom};
            sec->width = pane->width;
            place(pane->hwnd, r1);
            place(sec->hwnd, r2);
        } else {
            place(pane->hwnd, next);
        }
    }

    // 5. Center MDI client
    if (center) place(center, r);
    manager->busy = false;
}

void sync_doc_tabs(Unit &host) {
    if (host.kind != Kind::Client || host.id.design || !host.client || !IsWindow(host.client)) return;
    // Prune closed or hidden windows from stable tab order (check WS_VISIBLE so docs created
    // in _启动窗口_创建完毕 before the form is shown keep their exact creation order!)
    host.doc_order.erase(
        std::remove_if(host.doc_order.begin(), host.doc_order.end(),
                       [](HWND h) { return !h || !IsWindow(h) || !(GetWindowLongW(h, GWL_STYLE) & WS_VISIBLE); }),
        host.doc_order.end());
    // Append any visible MDI child not yet tracked
    for (HWND ch = GetWindow(host.client, GW_CHILD); ch; ch = GetWindow(ch, GW_HWNDNEXT)) {
        if (!(GetWindowLongW(ch, GWL_STYLE) & WS_VISIBLE)) continue;
        auto doc = state(ch);
        if (!doc || !doc->document) continue;
        if (std::find(host.doc_order.begin(), host.doc_order.end(), ch) == host.doc_order.end())
            host.doc_order.push_back(ch);
    }

    HWND active = reinterpret_cast<HWND>(SendMessageW(host.client, WM_MDIGETACTIVE, 0, 0));
    std::vector<DocTabStrip::Entry> entries;
    entries.reserve(host.doc_order.size());
    int active_idx = -1;
    for (HWND ch : host.doc_order) {
        auto doc = state(ch);
        wchar_t buf[256]{};
        GetWindowTextW(ch, buf, 255);
        std::wstring label = buf[0] ? std::wstring(buf) : (doc ? wide(doc->title) : L"文档");
        if (ch == active) active_idx = static_cast<int>(entries.size());
        entries.push_back({ch, std::move(label), doc ? doc->tab_color : CLR_INVALID});
    }

    const bool show = host.doc_tabs &&
                      ((host.doc_tabs_mode == 1 && !entries.empty()) ||
                       (host.doc_tabs_mode == 0 && entries.size() > 1));
    RECT r = area(host.hwnd);
    if (show) {
        const int th = DocTabStrip::strip_height();
        RECT mr{r.left, r.top, r.right, std::max<LONG>(r.top, r.bottom - th)};
        RECT tr{r.left, mr.bottom, r.right, r.bottom};
        place(host.client, mr);
        host.doc_tabs->set_documents(std::move(entries), active_idx);
        host.doc_tabs->place(tr);
        host.doc_tabs->set_visible(true);
    } else {
        if (host.doc_tabs) host.doc_tabs->set_visible(false);
        place(host.client, r);
    }
}

void fit(Unit &s) {
    if (!s.props.fill || !s.owner) return;
    auto parent = state(s.owner);
    if (parent && parent->kind == Kind::Dock) return;
    RECT r = area(s.owner);
    HWND explicit_sb = (s.kind == Kind::Dock && s.status_bar && IsWindow(s.status_bar) &&
                        IsWindowVisible(s.status_bar))
                           ? s.status_bar
                           : nullptr;
    if (explicit_sb) {
        RECT sr{};
        GetWindowRect(explicit_sb, &sr);
        const int sh = std::max<int>(0, sr.bottom - sr.top);
        if (sh > 0 && sh < (r.bottom - r.top)) {
            if (GetParent(explicit_sb) == s.owner) {
                place(explicit_sb, {r.left, r.bottom - sh, r.right, r.bottom});
            }
            r.bottom -= sh;
        }
    }
    for (auto w = GetWindow(s.owner, GW_CHILD); w; w = GetWindow(w, GW_HWNDNEXT)) {
        if (w == s.hwnd || w == explicit_sb || !IsWindowVisible(w)) continue;
        if (auto bar = state(w); bar && bar->menu && !bar->floating) {
            const int thick = bar->menu->thickness();
            const int e = bar->edge ? bar->edge : 3;
            switch (e) {
            case 1:
                r.left = std::min<LONG>(r.right, r.left + thick);
                break;
            case 2:
                r.right = std::max<LONG>(r.left, r.right - thick);
                break;
            case 4:
                r.bottom = std::max<LONG>(r.top, r.bottom - thick);
                break;
            default:
                r.top = std::min<LONG>(r.bottom, r.top + thick);
                break;
            }
            continue;
        }
        // Automatically reserve bottom space for standard Win32 status bar (msctls_statusbar32)
        if (!explicit_sb) {
            wchar_t cls[64]{};
            if (GetClassNameW(w, cls, 64) > 0 && _wcsicmp(cls, STATUSCLASSNAMEW) == 0) {
                SendMessageW(w, WM_SIZE, 0, 0);
                RECT sr{};
                GetWindowRect(w, &sr);
                const int sh = std::max<int>(0, sr.bottom - sr.top);
                if (sh > 0 && sh < (r.bottom - r.top)) r.bottom -= sh;
            }
        }
    }
    place(s.hwnd, r);
}

void refit_siblings(HWND parent) {
    if (!parent || !IsWindow(parent)) return;
    for (auto w = GetWindow(parent, GW_CHILD); w; w = GetWindow(w, GW_HWNDNEXT)) {
        auto child = state(w);
        if (child && (child->kind == Kind::Client || child->kind == Kind::Dock) && child->ready) {
            fit(*child);
            if (child->kind == Kind::Dock) arrange(child);
        }
    }
}

Ref attach_menubar_internal(HWND frame, HWND host_parent, bool allow_float, bool allow_vert) {
    if (!frame || !IsWindow(frame) || !host_parent || !IsWindow(host_parent)) return {};
    if (auto existing = find_menubar_for_frame(frame)) {
        existing->allow_float = allow_float;
        existing->allow_vert_dock = allow_vert;
        existing->menu->update();
        if (is_dock_parent(*existing))
            arrange(state(existing->owner));
        else
            place_standalone_menubar(*existing);
        fill_single(*existing);
        return existing;
    }

    auto bar = std::make_shared<Unit>();
    bar->kind = Kind::Pane;
    bar->caption = Toolbar;
    bar->dynamic_menu = true;
    bar->allow_float = allow_float;
    bar->allow_vert_dock = allow_vert;
    bar->row_id = -1000;
    bar->col_order = 0;
    bar->edge = 3;
    bar->title = "菜单栏";
    bar->owner = host_parent;
    bar->form_root = frame;
    bar->height = std::max(30, GetSystemMetrics(SM_CYMENU) + 10);
    bar->width = area(host_parent).right;
    HWND w = create_window(*bar, host_parent, 0, 0, 0, 0, bar->width, bar->height);
    if (!w) return {};
    bar->hwnd = w;
    auto slot = std::make_unique<Ref>(bar);
    bar->menu = std::make_unique<MenuStrip>();
    if (SetWindowSubclass(w, control_proc, subclass_id, reinterpret_cast<DWORD_PTR>(slot.get())))
        slot.release();
    if (!slot && bar->menu->attach(frame, w, false) && bar->hwnd) {
        bar->ready = true;
        bar->height = bar->menu->thickness();
        bar->width = bar->menu->thickness();
        menubars().push_back(bar);
        install_frame_hook(*bar);
        if (auto dock = state(host_parent); dock && dock->kind == Kind::Dock) dock->menu_bar = w;
        SetWindowPos(w, nullptr, 0, 0, 0, 0,
                     SWP_FRAMECHANGED | SWP_SHOWWINDOW | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER |
                         SWP_NOACTIVATE);
        if (is_dock_parent(*bar))
            arrange(state(bar->owner));
        else
            place_standalone_menubar(*bar);
        fill_single(*bar);
        return bar;
    }
    if (bar->hwnd) DestroyWindow(w);
    return {};
}

// The window still owns menu commands and accelerators. Only the presentation
// of its menu changes. SetMenu can resize the frame synchronously.
void sync_menu(const Ref &manager) {
    if (manager->kind != Kind::Dock || !manager->ready || manager->updating_menu) return;
    manager->updating_menu = true;
    HWND root = GetAncestor(manager->hwnd, GA_ROOT);
    auto current = state(manager->menu_bar);
    if (!manager->dock_menu) {
        if (current && current->menu && !current->dynamic_menu) DestroyWindow(current->hwnd);
        if (current && !current->dynamic_menu) manager->menu_bar = nullptr;
    } else if (current && current->menu) {
        current->menu->update();
        fill_single(*current);
    } else if (root && GetMenu(root)) {
        if (auto bar = attach_menubar_internal(root, manager->hwnd, true, true)) {
            bar->dynamic_menu = false;
            manager->menu_bar = bar->hwnd;
        }
    }
    manager->updating_menu = false;
}

void dock_bar_to_side(Unit &bar, int side) {
    if (side >= 1 && side <= 4) {
        if (!bar.allow_vert_dock && (side == 1 || side == 2)) side = 3;
        bar.edge = side;
    }
    if (bar.floating) {
        floating(bar, false);
    } else {
        SetWindowPos(bar.hwnd, nullptr, 0, 0, 0, 0,
                     SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        if (is_dock_parent(bar))
            arrange(state(bar.owner));
        else if (bar.menu)
            place_standalone_menubar(bar);
        fill_single(bar);
    }
}

LRESULT CALLBACK frame_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR key, DWORD_PTR data) {
    HWND bar_hwnd = reinterpret_cast<HWND>(data);
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(w, frame_proc, key);
        return DefSubclassProc(w, msg, wp, lp);
    }
    auto bar = state(bar_hwnd);
    if (!bar || !bar->menu) {
        RemoveWindowSubclass(w, frame_proc, key);
        return DefSubclassProc(w, msg, wp, lp);
    }
    if (msg != 0 && msg == detached_menu_swap_msg()) {
        if (!bar->id.design && bar->menu) {
            const int old_thick = bar->menu->thickness();
            bar->menu->adopt_menu(reinterpret_cast<HMENU>(wp));
            if (bar->menu->thickness() != old_thick) {
                fill_single(*bar);
                if (is_dock_parent(*bar)) arrange(state(bar->owner));
                else if (!bar->floating) place_standalone_menubar(*bar);
            }
            return 1;
        }
        return 0;
    }
    if (msg == WM_MENUSELECT) {
        bar->menu->on_menu_select(wp, lp);
    } else if (msg == WM_SYSCHAR) {
        if (bar->menu->mnemonic(wp)) return 0;
    } else if (msg == WM_SYSKEYDOWN && wp == VK_F10 && !(lp & (1 << 30))) {
        if (bar->menu->open_first()) return 0;
    } else if (msg == WM_NCACTIVATE) {
        if (!syncing_nc()) {
            if (wp == FALSE && is_owned_floating(w, reinterpret_cast<HWND>(lp))) {
                bar->menu->on_frame_nc_activate(true);
                sync_owned_mini_frames_active(w, TRUE);
                return DefSubclassProc(w, msg, TRUE, lp);
            }
            bar->menu->on_frame_nc_activate(wp != 0);
            sync_owned_mini_frames_active(w, wp != 0 ? TRUE : FALSE);
        }
    } else if (msg == WM_SIZE || (msg == WM_SHOWWINDOW && wp)) {
        if (bar->ready) {
            if (GetMenu(w)) bar->menu->update();
            if (!bar->floating && !is_dock_parent(*bar)) place_standalone_menubar(*bar);
        }
    }
    return DefSubclassProc(w, msg, wp, lp);
}

LRESULT CALLBACK resize_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR key, DWORD_PTR) {
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(w, resize_proc, key);
    if (msg == WM_SIZE || (msg == WM_SHOWWINDOW && wp)) {
        if (auto child = state(reinterpret_cast<HWND>(key))) {
            sync_menu(child);
            fit(*child);
            arrange(child);
        }
    }
    return DefSubclassProc(w, msg, wp, lp);
}

} // namespace workspace::detail
