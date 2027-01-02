// 独立沙盒宿主：容器父子窗口关系维护、选择夹分页可见性、Z 序计算与几何矩形同步

#include "fne_host_internal.hpp"

#include <algorithm>
#include <cstring>
#include <cwchar>
#include <unordered_set>
#include <utility>

namespace easycore_ide::fne_host {

namespace {

std::vector<uint32_t> build_tab_child_ids(const LiveForm& form, size_t tab_idx,
                                          const std::vector<uint32_t>& ranks) {
    const auto& tab = form.units[tab_idx];
    const int32_t live_cnt = query_tab_count(tab);
    int32_t total_pages = std::max<int32_t>(1, std::max(live_cnt, tab.tab_page_count));
    std::vector<size_t> direct_children;
    for (size_t i = 1; i < form.units.size(); ++i) {
        if (form.units[i].parent_id == tab.id) {
            direct_children.push_back(i);
            const int32_t p = std::max<int32_t>(0, form.units[i].tab_page);
            if (p + 1 > total_pages) total_pages = p + 1;
        }
    }
    std::stable_sort(direct_children.begin(), direct_children.end(), [&](size_t a, size_t b) {
        const uint32_t za = a < ranks.size() ? ranks[a] : static_cast<uint32_t>(a);
        const uint32_t zb = b < ranks.size() ? ranks[b] : static_cast<uint32_t>(b);
        return za < zb;
    });
    std::vector<uint32_t> out;
    for (int32_t p = 0; p < total_pages; ++p) {
        if (p > 0) out.push_back(0u);
        for (size_t ci : direct_children) {
            if (std::max<int32_t>(0, form.units[ci].tab_page) == p) {
                out.push_back(form.units[ci].id);
            }
        }
    }
    return out;
}

} // namespace

void LiveForm::destroy() {
    if (!units.empty() && units.front().hwnd && ::IsWindow(units.front().hwnd)) {
        remove_design_menu_bar_subclass(units.front().hwnd);
    }
    for (size_t i = units.size(); i-- > 0;) {
        if (units[i].hunit) {
            destroy_hunit(units[i].hunit, units[i].data_type);
        } else if (units[i].hwnd && ::IsWindow(units[i].hwnd)) {
            ::DestroyWindow(units[i].hwnd);
        }
    }
    units.clear();
    if (host_hwnd && ::IsWindow(host_hwnd)) {
        ::SetWindowLongPtrW(host_hwnd, GWLP_USERDATA, 0);
        ::DestroyWindow(host_hwnd);
    }
    host_hwnd = nullptr;
}

bool is_win32_auto_dock_control(HWND hwnd) {
    if (!hwnd || !::IsWindow(hwnd)) return false;
    wchar_t cls[64]{};
    if (::GetClassNameW(hwnd, cls, 64) <= 0) return false;
    if (::_wcsicmp(cls, L"ToolbarWindow32") == 0 ||
        ::_wcsicmp(cls, L"msctls_statusbar32") == 0) {
        const LONG style = ::GetWindowLongW(hwnd, GWL_STYLE);
        return (style & CCS_NOPARENTALIGN) == 0;
    }
    return false;
}

void reposition_docked_children(LiveForm& form) {
    if (form.units.size() <= 1) return;
    for (size_t i = 1; i < form.units.size(); ++i) {
        HWND h = form.units[i].hwnd;
        if (is_win32_auto_dock_control(h)) {
            ::SendMessageW(h, WM_SIZE, 0, 0);
        }
    }
}

bool visible_in_design_form(HWND child, HWND root) {
    for (HWND h = child; h; h = ::GetAncestor(h, GA_PARENT)) {
        if (!(::GetWindowLongW(h, GWL_STYLE) & WS_VISIBLE)) return false;
        if (h == root) return true;
    }
    return false;
}

void sync_child_rects_from_hwnds(LiveForm& form) {
    if (form.units.size() <= 1) return;
    HWND root_hwnd = form.units.front().hwnd;
    if (!root_hwnd || !::IsWindow(root_hwnd)) return;
    const uint32_t root_id = form.units.front().id;
    std::unordered_set<HWND> owned_hwnds;
    std::unordered_map<uint32_t, HWND> id_to_hwnd;
    owned_hwnds.reserve(form.units.size());
    id_to_hwnd.reserve(form.units.size());
    owned_hwnds.insert(root_hwnd);
    if (root_id != 0u) id_to_hwnd[root_id] = root_hwnd;
    for (size_t i = 1; i < form.units.size(); ++i) {
        HWND h = form.units[i].hwnd;
        if (h && ::IsWindow(h)) {
            owned_hwnds.insert(h);
            if (form.units[i].id != 0u) id_to_hwnd[form.units[i].id] = h;
        }
    }
    for (size_t i = 1; i < form.units.size(); ++i) {
        auto& u = form.units[i];
        if (!visible_in_design_form(u.hwnd, root_hwnd)) continue;
        HWND logical_parent = nullptr;
        if (u.parent_id != 0u && u.parent_id != root_id) {
            auto it = id_to_hwnd.find(u.parent_id);
            if (it != id_to_hwnd.end() && ::IsWindow(it->second)) {
                logical_parent = it->second;
            }
        } else {
            logical_parent = root_hwnd;
        }
        HWND coord_parent = nullptr;
        if (logical_parent && (::GetParent(u.hwnd) == logical_parent || ::IsChild(logical_parent, u.hwnd))) {
            coord_parent = logical_parent;
        } else if (!logical_parent || logical_parent == root_hwnd) {
            HWND os_parent = ::GetParent(u.hwnd);
            if (os_parent && ::IsWindow(os_parent) && owned_hwnds.find(os_parent) != owned_hwnds.end()) {
                coord_parent = os_parent;
            }
        }
        if (!coord_parent) continue;
        RECT wr{};
        if (!::GetWindowRect(u.hwnd, &wr)) continue;
        const int32_t rw = static_cast<int32_t>(wr.right - wr.left);
        const int32_t rh = static_cast<int32_t>(wr.bottom - wr.top);
        if (rw <= 0 || rh <= 0) continue;
        ::MapWindowPoints(nullptr, coord_parent, reinterpret_cast<LPPOINT>(&wr), 2);
        u.left = static_cast<int32_t>(wr.left);
        u.top = static_cast<int32_t>(wr.top);
        u.width = rw;
        u.height = rh;
    }
}

void sync_form_zorder(const LiveForm& form) {
    if (form.units.size() <= 1) return;
    std::unordered_map<HWND, HWND> prev_by_parent;
    prev_by_parent.reserve(form.units.size());
    for (size_t i = 1; i < form.units.size(); ++i) {
        HWND chwnd = form.units[i].hwnd;
        if (!chwnd || !::IsWindow(chwnd)) continue;
        HWND parent = ::GetParent(chwnd);
        if (!parent || !::IsWindow(parent)) continue;
        auto it = prev_by_parent.find(parent);
        HWND insert_after = (it != prev_by_parent.end()) ? it->second : HWND_TOP;
        ::SetWindowPos(chwnd, insert_after, 0, 0, 0, 0,
                       SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOREDRAW);
        prev_by_parent[parent] = chwnd;
    }
}

std::vector<uint32_t> compute_unit_zorder_ranks(const LiveForm& form) {
    std::vector<uint32_t> ranks(form.units.size(), 0u);
    if (form.units.size() <= 1) return ranks;
    std::unordered_map<HWND, size_t> hwnd_to_idx;
    hwnd_to_idx.reserve(form.units.size());
    std::vector<HWND> parents;
    for (size_t i = 1; i < form.units.size(); ++i) {
        ranks[i] = static_cast<uint32_t>(i);
        HWND chwnd = form.units[i].hwnd;
        if (!chwnd || !::IsWindow(chwnd)) continue;
        hwnd_to_idx[chwnd] = i;
        HWND parent = ::GetParent(chwnd);
        if (parent && ::IsWindow(parent) &&
            std::find(parents.begin(), parents.end(), parent) == parents.end()) {
            parents.push_back(parent);
        }
    }
    for (HWND parent : parents) {
        uint32_t rank = 0;
        for (HWND ch = ::GetTopWindow(parent); ch; ch = ::GetWindow(ch, GW_HWNDNEXT)) {
            auto it = hwnd_to_idx.find(ch);
            if (it != hwnd_to_idx.end()) {
                ranks[it->second] = rank++;
            }
        }
    }
    return ranks;
}

bool is_tab_unit_type(uint32_t data_type) {
    const abi::lib_data_type_info* dt = core_type_for(data_type);
    return dt && abi::HasFlag(dt->m_dwState, abi::DataTypeState::TabUnit);
}

bool is_tab_cur_prop(const abi::lib_data_type_info* dt, int32_t prop_index) {
    if (!dt || !abi::HasFlag(dt->m_dwState, abi::DataTypeState::TabUnit)) return false;
    if (!dt->m_pPropertyBegin || prop_index < kHostPublicPropCount || prop_index >= dt->m_nPropertyCount) {
        return false;
    }
    const auto& p = dt->m_pPropertyBegin[prop_index];
    if (p.m_shtType != abi::PropertyKind::Int) return false;
    if (prop_index == kHostPublicPropCount + 4) return true;
    const char* eg = p.m_szEgName;
    return eg && seh_touch_cstr(eg) && (std::strcmp(eg, "CurTab") == 0 || std::strcmp(eg, "PageIndex") == 0);
}

int32_t query_tab_count(const LiveUnit& u) {
    int32_t cnt = 0;
    if (u.hwnd && ::IsWindow(u.hwnd)) {
        cnt = static_cast<int32_t>(::SendMessageW(u.hwnd, TCM_GETITEMCOUNT, 0, 0));
    }
    if (cnt <= 0) cnt = u.tab_page_count;
    return std::max<int32_t>(0, cnt);
}

int32_t query_tab_cur_sel(const LiveUnit& u) {
    const abi::lib_data_type_info* dt = core_type_for(u.data_type);
    if (dt && u.hunit && is_tab_cur_prop(dt, kHostPublicPropCount + 4)) {
        if (auto get_prop = seh_get_interface<abi::pfn_get_property_data_t>(dt, abi::InterfaceId::GetPropertyData)) {
            abi::unit_property_value val{};
            DWORD exc = 0;
            if (seh_get_property_data(get_prop, u.hunit, 4, &val, &exc) && val.m_int >= 0) {
                return val.m_int;
            }
        }
    }
    if (u.hwnd && ::IsWindow(u.hwnd)) {
        const int32_t sel = static_cast<int32_t>(::SendMessageW(u.hwnd, TCM_GETCURSEL, 0, 0));
        if (sel >= 0) return sel;
    }
    return 0;
}

void sync_tab_children_visibility(LiveForm& form) {
    if (form.units.size() <= 1 || form.syncing_tab_vis) return;
    form.syncing_tab_vis = true;
    std::unordered_map<uint32_t, size_t> id_to_idx;
    id_to_idx.reserve(form.units.size());
    for (size_t i = 0; i < form.units.size(); ++i) {
        if (form.units[i].id != 0u) id_to_idx[form.units[i].id] = i;
    }
    std::unordered_map<size_t, int32_t> tab_cur_sel;
    for (size_t i = 1; i < form.units.size(); ++i) {
        if (is_tab_unit_type(form.units[i].data_type)) {
            const int32_t cnt = query_tab_count(form.units[i]);
            if (cnt > 0) form.units[i].tab_page_count = cnt;
            tab_cur_sel[i] = query_tab_cur_sel(form.units[i]);
        }
    }
    form.units[0].design_visible = true;
    if (tab_cur_sel.empty()) {
        for (size_t i = 1; i < form.units.size(); ++i) form.units[i].design_visible = true;
        form.syncing_tab_vis = false;
        return;
    }
    std::unordered_set<HWND> dirty_tabs;
    for (size_t i = 1; i < form.units.size(); ++i) {
        auto& u = form.units[i];
        auto pit = id_to_idx.find(u.parent_id);
        if (pit == id_to_idx.end()) continue;
        auto tit = tab_cur_sel.find(pit->second);
        if (tit == tab_cur_sel.end()) continue;
        const bool on_cur = (std::max<int32_t>(0, u.tab_page) == tit->second);
        if (u.hwnd && ::IsWindow(u.hwnd)) {
            const bool is_vis = (::GetWindowLongW(u.hwnd, GWL_STYLE) & WS_VISIBLE) != 0;
            if (is_vis != on_cur) {
                ::ShowWindow(u.hwnd, on_cur ? SW_SHOWNA : SW_HIDE);
                HWND th = form.units[pit->second].hwnd;
                if (th && ::IsWindow(th)) dirty_tabs.insert(th);
            }
        }
    }
    for (HWND th : dirty_tabs) {
        ::InvalidateRect(th, nullptr, TRUE);
    }
    for (size_t i = 1; i < form.units.size(); ++i) {
        bool vis = true;
        size_t cur = i;
        for (int hop = 0; hop < 32; ++hop) {
            const uint32_t pid = form.units[cur].parent_id;
            if (pid == 0u || pid == form.units[0].id) break;
            auto pit = id_to_idx.find(pid);
            if (pit == id_to_idx.end() || pit->second == cur) break;
            const size_t pidx = pit->second;
            if (auto tit = tab_cur_sel.find(pidx); tit != tab_cur_sel.end()) {
                if (std::max<int32_t>(0, form.units[cur].tab_page) != tit->second) {
                    vis = false;
                    break;
                }
            }
            cur = pidx;
        }
        form.units[i].design_visible = vis;
    }
    form.syncing_tab_vis = false;
}

void write_tab_child_ids_trailer(fb::WireWriter& rep, const LiveForm& form,
                                 const std::vector<uint32_t>& ranks) {
    std::vector<std::pair<uint32_t, std::vector<uint32_t>>> tab_entries;
    for (size_t i = 1; i < form.units.size(); ++i) {
        if (!is_tab_unit_type(form.units[i].data_type)) continue;
        tab_entries.emplace_back(static_cast<uint32_t>(i), build_tab_child_ids(form, i, ranks));
    }
    rep.u32(static_cast<uint32_t>(tab_entries.size()));
    for (const auto& [uidx, cids] : tab_entries) {
        rep.u32(uidx);
        rep.u32(static_cast<uint32_t>(cids.size()));
        for (uint32_t cid : cids) rep.u32(cid);
    }
}

void write_live_units(fb::WireWriter& w, const LiveForm& form) {
    w.u32(form.form_id);
    w.i32(form.width);
    w.i32(form.height);
    w.u32(static_cast<uint32_t>(form.units.size()));
    for (const auto& u : form.units) {
        w.u32(u.id);
        w.u32(u.parent_id);
        w.u32(u.data_type);
        w.str(u.name);
        w.str(u.type_name);
        w.i32(u.left);
        w.i32(u.top);
        w.i32(u.width);
        w.i32(u.height);
    }
    const auto ranks = compute_unit_zorder_ranks(form);
    for (uint32_t r : ranks) w.u32(r);
    for (const auto& u : form.units) w.u8(u.design_visible ? 1u : 0u);
}

void ensure_container_clip_children(HWND hwnd, const abi::lib_data_type_info* dt, uint32_t data_type) {
    if (!hwnd || !::IsWindow(hwnd) || !dt || data_type == window_root_type()) return;
    if (!abi::HasFlag(dt->m_dwState, abi::DataTypeState::Container)) return;
    if ((::GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TRANSPARENT) != 0) return;
    const LONG_PTR style = ::GetWindowLongPtrW(hwnd, GWL_STYLE);
    if ((style & WS_CLIPCHILDREN) == 0) {
        ::SetWindowLongPtrW(hwnd, GWL_STYLE, style | WS_CLIPCHILDREN);
    }
}

bool is_container_unit_type(uint32_t data_type) {
    const abi::lib_data_type_info* dt = core_type_for(data_type);
    return dt && abi::HasFlag(dt->m_dwState, abi::DataTypeState::Container);
}

HWND find_logical_parent_hwnd(const LiveForm& form, const LiveUnit& u) {
    if (form.units.empty()) return nullptr;
    HWND root_hwnd = form.units.front().hwnd;
    if (u.parent_id != 0u && u.parent_id != form.units.front().id) {
        for (size_t i = 1; i < form.units.size(); ++i) {
            if (form.units[i].id == u.parent_id && form.units[i].hwnd && ::IsWindow(form.units[i].hwnd)) {
                return form.units[i].hwnd;
            }
        }
    }
    return root_hwnd;
}

bool enforce_child_parent_hwnd(HWND chwnd, HWND parent_hwnd, HWND root_hwnd, HWND host_hwnd) {
    if (!chwnd || !::IsWindow(chwnd) || !parent_hwnd || !::IsWindow(parent_hwnd)) {
        return false;
    }
    if (chwnd == parent_hwnd || chwnd == root_hwnd || ::IsChild(chwnd, parent_hwnd)) {
        return false;
    }
    HWND actual_parent = ::GetParent(chwnd);
    if (actual_parent == parent_hwnd) {
        return false;
    }
    if (actual_parent && ::IsWindow(actual_parent) && ::IsChild(parent_hwnd, actual_parent)) {
        return false;
    }
    const LONG_PTR style = ::GetWindowLongPtrW(chwnd, GWL_STYLE);
    const bool is_child_win = (style & WS_CHILD) != 0;
    const bool escaped_to_root = (actual_parent == root_hwnd || actual_parent == host_hwnd);
    if ((parent_hwnd != root_hwnd && (is_child_win || escaped_to_root)) ||
        (parent_hwnd == root_hwnd && actual_parent == host_hwnd && is_child_win)) {
        if (!is_child_win) {
            ::SetWindowLongPtrW(chwnd, GWL_STYLE, (style & ~WS_POPUP) | WS_CHILD);
            ::SetWindowPos(chwnd, nullptr, 0, 0, 0, 0,
                           SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        }
        ::SetParent(chwnd, parent_hwnd);
        return ::GetParent(chwnd) == parent_hwnd;
    }
    return false;
}

void move_child_in_logical_parent(HWND chwnd, HWND logical_parent_hwnd,
                                  int32_t x, int32_t y, int32_t w, int32_t h, BOOL repaint) {
    if (!chwnd || !::IsWindow(chwnd)) return;
    int32_t tx = x;
    int32_t ty = y;
    HWND actual_parent = ::GetParent(chwnd);
    if (logical_parent_hwnd && ::IsWindow(logical_parent_hwnd) &&
        actual_parent && ::IsWindow(actual_parent) &&
        actual_parent != logical_parent_hwnd &&
        ::IsChild(logical_parent_hwnd, actual_parent)) {
        POINT pt{x, y};
        ::MapWindowPoints(logical_parent_hwnd, actual_parent, &pt, 1);
        tx = static_cast<int32_t>(pt.x);
        ty = static_cast<int32_t>(pt.y);
    }
    ::MoveWindow(chwnd, tx, ty, w, h, repaint);
}

bool enforce_form_children_parenting(LiveForm& form, bool repaint) {
    if (form.units.size() <= 1) return false;
    HWND root_hwnd = form.units.front().hwnd;
    if (!root_hwnd || !::IsWindow(root_hwnd)) return false;
    const uint32_t root_id = form.units.front().id;
    std::unordered_map<uint32_t, HWND> id_to_hwnd;
    id_to_hwnd.reserve(form.units.size());
    for (const auto& u : form.units) {
        if (u.id != 0u && u.hwnd && ::IsWindow(u.hwnd)) {
            id_to_hwnd[u.id] = u.hwnd;
        }
    }
    bool any_changed = false;
    for (size_t i = 1; i < form.units.size(); ++i) {
        const auto& u = form.units[i];
        if (!u.hwnd || !::IsWindow(u.hwnd)) continue;
        HWND target_parent = root_hwnd;
        if (u.parent_id != 0u && u.parent_id != root_id) {
            auto it = id_to_hwnd.find(u.parent_id);
            if (it != id_to_hwnd.end() && ::IsWindow(it->second)) {
                target_parent = it->second;
            }
        }
        if (enforce_child_parent_hwnd(u.hwnd, target_parent, root_hwnd, form.host_hwnd)) {
            move_child_in_logical_parent(u.hwnd, target_parent, u.left, u.top,
                                         std::max<int32_t>(1, u.width), std::max<int32_t>(1, u.height),
                                         repaint ? TRUE : FALSE);
            any_changed = true;
        }
    }
    return any_changed;
}

void ensure_descendants_parented(LiveForm& form, const std::vector<size_t>& moved_indices) {
    if (form.units.size() <= 1 || moved_indices.empty()) return;
    HWND root_hwnd = form.units.front().hwnd;
    if (!root_hwnd || !::IsWindow(root_hwnd)) return;
    std::vector<uint32_t> queue_ids;
    std::unordered_set<uint32_t> visited_ids;
    queue_ids.reserve(moved_indices.size());
    for (size_t idx : moved_indices) {
        if (idx == 0u || idx >= form.units.size()) continue;
        const uint32_t uid = form.units[idx].id;
        if (uid != 0u && visited_ids.insert(uid).second) {
            queue_ids.push_back(uid);
        }
    }
    for (size_t qi = 0; qi < queue_ids.size(); ++qi) {
        const uint32_t pid = queue_ids[qi];
        HWND parent_hwnd = nullptr;
        for (const auto& cand : form.units) {
            if (cand.id == pid && cand.hwnd && ::IsWindow(cand.hwnd)) {
                parent_hwnd = cand.hwnd;
                break;
            }
        }
        for (size_t k = 1; k < form.units.size(); ++k) {
            const auto& child = form.units[k];
            if (child.parent_id != pid) continue;
            if (child.id != 0u && visited_ids.insert(child.id).second) {
                queue_ids.push_back(child.id);
            }
            if (parent_hwnd && child.hwnd && ::IsWindow(child.hwnd) &&
                enforce_child_parent_hwnd(child.hwnd, parent_hwnd, root_hwnd, form.host_hwnd)) {
                move_child_in_logical_parent(child.hwnd, parent_hwnd, child.left, child.top,
                                             std::max<int32_t>(1, child.width),
                                             std::max<int32_t>(1, child.height), TRUE);
            }
        }
    }
}

void notify_moved_units_and_refresh(LiveForm& form, const std::vector<size_t>& moved_indices) {
    if (form.units.empty() || moved_indices.empty()) return;
    std::vector<uint32_t> queue_ids;
    std::unordered_set<uint32_t> visited_ids;
    std::vector<size_t> container_moved_indices;
    queue_ids.reserve(moved_indices.size());
    for (size_t idx : moved_indices) {
        if (idx == 0u || idx >= form.units.size()) continue;
        const uint32_t uid = form.units[idx].id;
        if (uid != 0u && visited_ids.insert(uid).second) {
            queue_ids.push_back(uid);
        }
        if (is_container_unit_type(form.units[idx].data_type)) {
            container_moved_indices.push_back(idx);
        }
    }
    std::vector<size_t> desc_unit_indices;
    for (size_t qi = 0; qi < queue_ids.size(); ++qi) {
        const uint32_t pid = queue_ids[qi];
        for (size_t k = 1; k < form.units.size(); ++k) {
            if (form.units[k].parent_id == pid && form.units[k].id != 0u &&
                visited_ids.insert(form.units[k].id).second) {
                queue_ids.push_back(form.units[k].id);
                desc_unit_indices.push_back(k);
            }
        }
    }
    std::vector<HWND> descendant_hwnds;
    std::unordered_set<HWND> seen_desc;
    for (size_t k : desc_unit_indices) {
        HWND ch = form.units[k].hwnd;
        if (ch && ::IsWindow(ch) && seen_desc.insert(ch).second) {
            descendant_hwnds.push_back(ch);
        }
    }
    auto collect_win32_descendants = [&](auto& self_fn, HWND parent, int depth) -> void {
        if (!parent || !::IsWindow(parent) || depth > 16) return;
        for (HWND ch = ::GetWindow(parent, GW_CHILD); ch; ch = ::GetWindow(ch, GW_HWNDNEXT)) {
            if (!::IsWindow(ch)) continue;
            if (seen_desc.insert(ch).second) {
                descendant_hwnds.push_back(ch);
            }
            self_fn(self_fn, ch, depth + 1);
        }
    };
    for (size_t idx : container_moved_indices) {
        HWND mh = form.units[idx].hwnd;
        if (mh && ::IsWindow(mh)) {
            collect_win32_descendants(collect_win32_descendants, mh, 0);
        }
    }
    for (HWND ch : descendant_hwnds) {
        if (!ch || !::IsWindow(ch)) continue;
        ::SetWindowPos(ch, nullptr, 0, 0, 0, 0,
                       SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        if (HWND p = ::GetParent(ch); p && ::IsWindow(p)) {
            POINT cli_org{0, 0};
            ::ClientToScreen(ch, &cli_org);
            ::ScreenToClient(p, &cli_org);
            ::SendMessageW(ch, WM_MOVE, 0,
                           MAKELPARAM(static_cast<short>(cli_org.x), static_cast<short>(cli_org.y)));
        }
        if (is_win32_auto_dock_control(ch)) {
            ::SendMessageW(ch, WM_SIZE, 0, 0);
        }
        if ((::GetWindowLongW(ch, GWL_STYLE) & WS_VISIBLE) != 0) {
            ::RedrawWindow(ch, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
        }
    }
    for (size_t idx : moved_indices) {
        if (idx >= form.units.size()) continue;
        HWND mh = form.units[idx].hwnd;
        if (mh && ::IsWindow(mh)) {
            ::RedrawWindow(mh, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
        }
    }
    HWND root_hwnd = form.units.front().hwnd;
    if (root_hwnd && ::IsWindow(root_hwnd)) {
        ::RedrawWindow(root_hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
    }
}

} // namespace easycore_ide::fne_host
