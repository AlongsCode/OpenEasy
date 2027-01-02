// 独立沙盒宿主：设计窗体尺寸同步、组件增删、移动、层次调整与选择夹表头点击 RPC

#include "fne_host_internal.hpp"

#include <algorithm>
#include <cwchar>
#include <string>
#include <unordered_map>
#include <vector>

namespace easycore_ide::fne_host {

void handle_sync_form(RpcContext& ctx) {
    const uint32_t form_id = ctx.rd.u32();
    const int32_t w = std::max<int32_t>(120, ctx.rd.i32());
    const int32_t h = std::max<int32_t>(100, ctx.rd.i32());
    const std::string title = ctx.rd.str();
    const bool show_grid = ctx.rd.b();
    const int32_t grid_w = ctx.rd.i32();
    const int32_t grid_h = ctx.rd.i32();
    LiveForm* form = ctx.state.find_form(form_id);
    if (!ctx.rd.ok() || !form || form->units.empty()) {
        ctx.err(-1, "设计窗体不存在");
        return;
    }
    const int32_t eff_gw = grid_w > 0 ? grid_w : 8;
    const int32_t eff_gh = grid_h > 0 ? grid_h : 8;
    const bool size_changed = (form->width != w || form->height != h);
    const bool grid_changed = (form->show_grid != show_grid || form->grid_w != eff_gw || form->grid_h != eff_gh);
    const bool title_changed = (!title.empty() && !form->has_loaded_props && form->title != title);
    form->width = w;
    form->height = h;
    form->show_grid = show_grid;
    form->grid_w = eff_gw;
    form->grid_h = eff_gh;
    if (size_changed || grid_changed || title_changed) {
        if (size_changed) {
            const POINT host_pos = compute_offscreen_host_pos(w, h);
            ::MoveWindow(form->host_hwnd, host_pos.x, host_pos.y, w, h, TRUE);
        }
        HWND fhwnd = form->units.front().hwnd;
        if (fhwnd && ::IsWindow(fhwnd)) {
            if (size_changed) {
                ::MoveWindow(fhwnd, 0, 0, w, h, TRUE);
            }
            if (title_changed) {
                form->title = title;
                ::SetWindowTextW(fhwnd, utf8_to_wide(title).c_str());
            }
            ::InvalidateRect(fhwnd, nullptr, TRUE);
        }
        form->units.front().width = w;
        form->units.front().height = h;
        if (size_changed) {
            reposition_docked_children(*form);
            pump_messages_brief();
            sync_child_rects_from_hwnds(*form);
        }
    }
    write_live_units(ctx.rep, *form);
    ctx.ok();
}

void handle_add_unit(RpcContext& ctx) {
    const uint32_t form_id = ctx.rd.u32();
    const uint32_t data_type = ctx.rd.u32();
    const int32_t x = ctx.rd.i32();
    const int32_t y = ctx.rd.i32();
    const int32_t w = ctx.rd.i32();
    const int32_t h = ctx.rd.i32();
    const uint32_t parent_id = (ctx.rd.remaining() >= 4) ? ctx.rd.u32() : 0u;
    LiveForm* form = ctx.state.find_form(form_id);
    if (!ctx.rd.ok() || !form) {
        ctx.err(-1, "设计窗体不存在");
        return;
    }
    std::string err;
    if (!add_unit_to_form(*form, data_type, x, y, w, h, err, {}, nullptr, parent_id)) {
        ctx.err(-2, err);
        return;
    }
    write_live_units(ctx.rep, *form);
    ctx.ok();
}

void handle_add_unit_with_data(RpcContext& ctx) {
    const uint32_t form_id = ctx.rd.u32();
    const uint32_t data_type = ctx.rd.u32();
    const std::string pref_name = ctx.rd.str();
    const int32_t x = ctx.rd.i32();
    const int32_t y = ctx.rd.i32();
    const int32_t w = ctx.rd.i32();
    const int32_t h = ctx.rd.i32();
    const std::vector<uint8_t> prop_blob = ctx.rd.blob();
    const uint32_t parent_id = (ctx.rd.remaining() >= 4) ? ctx.rd.u32() : 0u;
    UnitBasePropsInput base_props{};
    const UnitBasePropsInput* base_ptr = nullptr;
    if (ctx.rd.ok() && ctx.rd.remaining() > 0) {
        const bool has_base = ctx.rd.b();
        if (has_base && ctx.rd.ok()) {
            base_props.tag = ctx.rd.str();
            base_props.visible = ctx.rd.b();
            base_props.disabled = ctx.rd.b();
            base_props.cursor_data = ctx.rd.blob();
            if (ctx.rd.ok() && ctx.rd.remaining() >= 4) {
                base_props.tab_page = ctx.rd.i32();
            }
            base_ptr = &base_props;
        }
    }
    LiveForm* form = ctx.state.find_form(form_id);
    if (!ctx.rd.ok() || !form) {
        ctx.err(-1, "设计窗体不存在");
        return;
    }
    std::string err;
    if (!add_unit_to_form(*form, data_type, x, y, w, h, err, pref_name, &prop_blob, parent_id, base_ptr)) {
        ctx.err(-2, err);
        return;
    }
    write_live_units(ctx.rep, *form);
    ctx.ok();
}

void handle_remove_unit(RpcContext& ctx) {
    const uint32_t form_id = ctx.rd.u32();
    const uint32_t unit_index = ctx.rd.u32();
    LiveForm* form = ctx.state.find_form(form_id);
    if (!ctx.rd.ok() || !form || unit_index == 0u || unit_index >= form->units.size()) {
        ctx.err(-1, "不可删除主窗口或控件索引越界");
        return;
    }
    std::vector<uint32_t> doomed_ids;
    doomed_ids.push_back(form->units[unit_index].id);
    for (size_t di = 0; di < doomed_ids.size(); ++di) {
        const uint32_t pid = doomed_ids[di];
        for (size_t k = 1; k < form->units.size(); ++k) {
            if (form->units[k].parent_id == pid &&
                std::find(doomed_ids.begin(), doomed_ids.end(), form->units[k].id) == doomed_ids.end()) {
                doomed_ids.push_back(form->units[k].id);
            }
        }
    }
    for (auto it = doomed_ids.rbegin(); it != doomed_ids.rend(); ++it) {
        for (size_t k = 1; k < form->units.size(); ++k) {
            if (form->units[k].id == *it) {
                if (form->units[k].hunit) {
                    destroy_hunit(form->units[k].hunit, form->units[k].data_type);
                } else if (form->units[k].hwnd && ::IsWindow(form->units[k].hwnd)) {
                    ::DestroyWindow(form->units[k].hwnd);
                }
                form->units[k].hunit = 0;
                form->units[k].hwnd = nullptr;
                break;
            }
        }
    }
    form->units.erase(
        std::remove_if(form->units.begin() + 1, form->units.end(), [&](const LiveUnit& lu) {
            return std::find(doomed_ids.begin(), doomed_ids.end(), lu.id) != doomed_ids.end();
        }),
        form->units.end());
    if (!form->units.empty() && form->units.front().hwnd && ::IsWindow(form->units.front().hwnd)) {
        ::InvalidateRect(form->units.front().hwnd, nullptr, TRUE);
    }
    pump_messages_brief();
    write_live_units(ctx.rep, *form);
    ctx.ok();
}

void handle_remove_units_batch(RpcContext& ctx) {
    const uint32_t form_id = ctx.rd.u32();
    const uint32_t id_count = ctx.rd.u32();
    LiveForm* form = ctx.state.find_form(form_id);
    if (!ctx.rd.ok() || !form || form->units.size() <= 1u || id_count == 0u || id_count > 4096u) {
        ctx.err(-1, "批量删除参数无效");
        return;
    }
    std::vector<uint32_t> doomed_ids;
    doomed_ids.reserve(id_count);
    for (uint32_t i = 0; i < id_count && ctx.rd.ok(); ++i) {
        const uint32_t uid = ctx.rd.u32();
        if (uid == 0u || uid == form->units.front().id) continue;
        bool exists = false;
        for (size_t k = 1; k < form->units.size(); ++k) {
            if (form->units[k].id == uid) { exists = true; break; }
        }
        if (exists && std::find(doomed_ids.begin(), doomed_ids.end(), uid) == doomed_ids.end()) {
            doomed_ids.push_back(uid);
        }
    }
    if (!ctx.rd.ok()) {
        ctx.err(-1, "批量删除载荷解析失败");
        return;
    }
    for (size_t di = 0; di < doomed_ids.size(); ++di) {
        const uint32_t pid = doomed_ids[di];
        for (size_t k = 1; k < form->units.size(); ++k) {
            if (form->units[k].parent_id == pid &&
                std::find(doomed_ids.begin(), doomed_ids.end(), form->units[k].id) == doomed_ids.end()) {
                doomed_ids.push_back(form->units[k].id);
            }
        }
    }
    uint32_t removed = 0u;
    for (auto it = doomed_ids.rbegin(); it != doomed_ids.rend(); ++it) {
        for (size_t k = 1; k < form->units.size(); ++k) {
            if (form->units[k].id == *it) {
                if (form->units[k].hunit) {
                    destroy_hunit(form->units[k].hunit, form->units[k].data_type);
                } else if (form->units[k].hwnd && ::IsWindow(form->units[k].hwnd)) {
                    ::DestroyWindow(form->units[k].hwnd);
                }
                form->units[k].hunit = 0;
                form->units[k].hwnd = nullptr;
                ++removed;
                break;
            }
        }
    }
    if (removed > 0u) {
        form->units.erase(
            std::remove_if(form->units.begin() + 1, form->units.end(), [&](const LiveUnit& lu) {
                return std::find(doomed_ids.begin(), doomed_ids.end(), lu.id) != doomed_ids.end();
            }),
            form->units.end());
        if (!form->units.empty() && form->units.front().hwnd && ::IsWindow(form->units.front().hwnd)) {
            ::InvalidateRect(form->units.front().hwnd, nullptr, TRUE);
        }
        pump_messages_brief();
    }
    ctx.rep.u32(removed);
    write_live_units(ctx.rep, *form);
    ctx.ok();
}

void handle_move_unit(RpcContext& ctx) {
    const uint32_t form_id = ctx.rd.u32();
    const uint32_t unit_index = ctx.rd.u32();
    const int32_t x = ctx.rd.i32();
    const int32_t y = ctx.rd.i32();
    const int32_t w = std::max<int32_t>(1, ctx.rd.i32());
    const int32_t h = std::max<int32_t>(1, ctx.rd.i32());
    LiveForm* form = ctx.state.find_form(form_id);
    if (!ctx.rd.ok() || !form || unit_index >= form->units.size()) {
        ctx.err(-1, "控件索引越界");
        return;
    }
    const std::vector<size_t> moved_indices{static_cast<size_t>(unit_index)};
    if (unit_index > 0u) {
        ensure_descendants_parented(*form, moved_indices);
    }
    auto& u = form->units[unit_index];
    u.left = x; u.top = y; u.width = w; u.height = h;
    if (u.hwnd && ::IsWindow(u.hwnd)) {
        if (unit_index > 0u) {
            move_child_in_logical_parent(u.hwnd, find_logical_parent_hwnd(*form, u), x, y, w, h, TRUE);
        } else {
            ::MoveWindow(u.hwnd, x, y, w, h, TRUE);
        }
        if (is_win32_auto_dock_control(u.hwnd)) {
            ::SendMessageW(u.hwnd, WM_SIZE, 0, 0);
        }
    }
    notify_moved_units_and_refresh(*form, moved_indices);
    pump_messages_brief();
    sync_child_rects_from_hwnds(*form);
    write_live_units(ctx.rep, *form);
    ctx.ok();
}

void handle_move_units_batch(RpcContext& ctx) {
    const uint32_t form_id = ctx.rd.u32();
    const uint32_t move_count = ctx.rd.u32();
    LiveForm* form = ctx.state.find_form(form_id);
    if (!ctx.rd.ok() || !form || move_count == 0u || move_count > 4096u) {
        ctx.err(-1, "批量移动参数无效");
        return;
    }
    struct BatchMoveItem {
        size_t  unit_index;
        int32_t x, y, w, h;
    };
    std::vector<BatchMoveItem> batch_items;
    std::vector<size_t> moved_indices;
    batch_items.reserve(move_count);
    moved_indices.reserve(move_count);
    for (uint32_t i = 0; i < move_count && ctx.rd.ok(); ++i) {
        const uint32_t unit_index = ctx.rd.u32();
        const int32_t x = ctx.rd.i32();
        const int32_t y = ctx.rd.i32();
        const int32_t w = std::max<int32_t>(1, ctx.rd.i32());
        const int32_t h = std::max<int32_t>(1, ctx.rd.i32());
        if (unit_index >= form->units.size()) continue;
        batch_items.push_back(BatchMoveItem{static_cast<size_t>(unit_index), x, y, w, h});
        moved_indices.push_back(static_cast<size_t>(unit_index));
    }
    if (!ctx.rd.ok()) {
        ctx.err(-1, "批量移动载荷解析失败");
        return;
    }
    if (!batch_items.empty()) {
        ensure_descendants_parented(*form, moved_indices);
        for (const auto& item : batch_items) {
            auto& u = form->units[item.unit_index];
            u.left = item.x; u.top = item.y; u.width = item.w; u.height = item.h;
            if (u.hwnd && ::IsWindow(u.hwnd)) {
                if (item.unit_index > 0u) {
                    move_child_in_logical_parent(u.hwnd, find_logical_parent_hwnd(*form, u),
                                                 item.x, item.y, item.w, item.h, TRUE);
                } else {
                    ::MoveWindow(u.hwnd, item.x, item.y, item.w, item.h, TRUE);
                }
                if (is_win32_auto_dock_control(u.hwnd)) {
                    ::SendMessageW(u.hwnd, WM_SIZE, 0, 0);
                }
            }
        }
        notify_moved_units_and_refresh(*form, moved_indices);
        pump_messages_brief();
        sync_child_rects_from_hwnds(*form);
    }
    write_live_units(ctx.rep, *form);
    ctx.ok();
}

void handle_set_units_zorder(RpcContext& ctx) {
    const uint32_t form_id = ctx.rd.u32();
    const bool bring_to_front = ctx.rd.b();
    const uint32_t req_count = ctx.rd.u32();
    LiveForm* form = ctx.state.find_form(form_id);
    if (!ctx.rd.ok() || !form || req_count == 0u || req_count > 4096u) {
        ctx.err(-1, "调整层次参数无效");
        return;
    }
    std::vector<size_t> req_indices;
    req_indices.reserve(req_count);
    for (uint32_t i = 0; i < req_count && ctx.rd.ok(); ++i) {
        const uint32_t uidx = ctx.rd.u32();
        if (uidx > 0u && uidx < form->units.size() &&
            std::find(req_indices.begin(), req_indices.end(), static_cast<size_t>(uidx)) == req_indices.end()) {
            req_indices.push_back(static_cast<size_t>(uidx));
        }
    }
    if (!ctx.rd.ok()) {
        ctx.err(-1, "调整层次载荷解析失败");
        return;
    }
    const auto cur_ranks = compute_unit_zorder_ranks(*form);
    std::unordered_map<HWND, std::vector<size_t>> by_parent;
    for (size_t idx : req_indices) {
        HWND chwnd = form->units[idx].hwnd;
        if (!chwnd || !::IsWindow(chwnd)) continue;
        HWND parent = ::GetParent(chwnd);
        if (!parent || !::IsWindow(parent)) continue;
        by_parent[parent].push_back(idx);
    }
    bool any_reordered = false;
    for (auto& [parent, group] : by_parent) {
        std::stable_sort(group.begin(), group.end(), [&](size_t a, size_t b) {
            const uint32_t ra = a < cur_ranks.size() ? cur_ranks[a] : static_cast<uint32_t>(a);
            const uint32_t rb = b < cur_ranks.size() ? cur_ranks[b] : static_cast<uint32_t>(b);
            return ra < rb;
        });
        if (bring_to_front) {
            HWND insert_after = HWND_TOP;
            for (size_t idx : group) {
                HWND chwnd = form->units[idx].hwnd;
                ::SetWindowPos(chwnd, insert_after, 0, 0, 0, 0,
                               SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                insert_after = chwnd;
                any_reordered = true;
            }
        } else {
            for (size_t idx : group) {
                HWND chwnd = form->units[idx].hwnd;
                ::SetWindowPos(chwnd, HWND_BOTTOM, 0, 0, 0, 0,
                               SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                any_reordered = true;
            }
        }
        ::RedrawWindow(parent, nullptr, nullptr,
                       RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    }
    if (any_reordered) {
        pump_messages_brief();
    }
    write_live_units(ctx.rep, *form);
    ctx.ok();
}

void handle_click_tab_header(RpcContext& ctx) {
    const uint32_t form_id = ctx.rd.u32();
    const uint32_t unit_index = ctx.rd.u32();
    const int32_t local_x = ctx.rd.i32();
    const int32_t local_y = ctx.rd.i32();
    LiveForm* form = ctx.state.find_form(form_id);
    if (!ctx.rd.ok() || !form || unit_index == 0u || unit_index >= form->units.size()) {
        ctx.err(-1, "选择夹点击参数无效");
        return;
    }
    auto& u = form->units[unit_index];
    if (!is_tab_unit_type(u.data_type) || !u.hwnd || !::IsWindow(u.hwnd)) {
        ctx.rep.b(false);
        ctx.rep.b(false);
        ctx.rep.i32(-1);
        ctx.ok();
        return;
    }
    POINT pt{local_x, local_y};
    RECT wr{};
    if (::GetWindowRect(u.hwnd, &wr)) {
        pt.x = wr.left + local_x;
        pt.y = wr.top + local_y;
        ::ScreenToClient(u.hwnd, &pt);
    }
    const CoreSlot* tab_lib = lib_for_data_type(u.data_type);
    const bool is_core_tab = (tab_lib == &g_core) || (tab_lib && is_win32_provider(tab_lib->info));
    const int32_t prev = query_tab_cur_sel(u);
    const int32_t cur_tcm = static_cast<int32_t>(::SendMessageW(u.hwnd, TCM_GETCURSEL, 0, 0));
    TCHITTESTINFO hti{};
    hti.pt = pt;
    const int32_t hit = static_cast<int32_t>(
        ::SendMessageW(u.hwnd, TCM_HITTEST, 0, reinterpret_cast<LPARAM>(&hti)));
    bool hit_header = (hit >= 0);
    bool switched = false;
    auto apply_prop_or_tcm = [&](int32_t target_idx) {
        const abi::lib_data_type_info* dt = core_type_for(u.data_type);
        auto set_fn = (dt && u.hunit)
            ? seh_get_interface<abi::pfn_notify_property_changed_t>(
                  dt, abi::InterfaceId::NotifyPropertyChanged)
            : nullptr;
        if (set_fn && is_tab_cur_prop(dt, kHostPublicPropCount + 4)) {
            abi::unit_property_value val{};
            val.m_int = target_idx;
            char* tip_raw = nullptr;
            abi::bool_t need_recreate = 0;
            DWORD set_exc = 0;
            (void)seh_set_property_data(set_fn, u.hunit, 4, &val, &tip_raw, &need_recreate, &set_exc);
        }
        if (query_tab_cur_sel(u) != target_idx) {
            ::SendMessageW(u.hwnd, TCM_SETCURSEL, static_cast<WPARAM>(target_idx), 0);
        }
    };
    auto send_lclick = [&]() {
        const LPARAM lpt = MAKELPARAM(static_cast<short>(pt.x), static_cast<short>(pt.y));
        ::SendMessageW(u.hwnd, WM_LBUTTONDOWN, MK_LBUTTON, lpt);
        ::SendMessageW(u.hwnd, WM_LBUTTONUP, 0, lpt);
        if (::GetCapture() == u.hwnd) ::ReleaseCapture();
    };
    if (hit >= 0) {
        if (is_core_tab) {
            if (hit != prev) {
                apply_prop_or_tcm(hit);
            }
        } else {
            send_lclick();
            const int32_t after_click = query_tab_cur_sel(u);
            const int32_t after_tcm = static_cast<int32_t>(::SendMessageW(u.hwnd, TCM_GETCURSEL, 0, 0));
            if (after_click == prev && after_tcm == cur_tcm && hit != cur_tcm) {
                apply_prop_or_tcm(hit);
            }
        }
        switched = (query_tab_cur_sel(u) != prev);
    } else if (!is_core_tab) {
        wchar_t cls[64]{};
        const int clen = ::GetClassNameW(u.hwnd, cls, 64);
        const bool is_sys_tab = (clen > 0 && _wcsicmp(cls, WC_TABCONTROLW) == 0);
        const int32_t tcm_cnt = is_sys_tab
            ? static_cast<int32_t>(::SendMessageW(u.hwnd, TCM_GETITEMCOUNT, 0, 0))
            : 0;
        if (!is_sys_tab || tcm_cnt <= 0) {
            send_lclick();
            if (query_tab_cur_sel(u) != prev) {
                hit_header = true;
                switched = true;
            }
        }
    }
    if (switched) {
        sync_tab_children_visibility(*form);
        if (u.hwnd && ::IsWindow(u.hwnd)) {
            ::InvalidateRect(u.hwnd, nullptr, TRUE);
            ::UpdateWindow(u.hwnd);
        }
        if (!form->units.empty() && form->units.front().hwnd && ::IsWindow(form->units.front().hwnd)) {
            ::InvalidateRect(form->units.front().hwnd, nullptr, TRUE);
        }
        pump_messages_brief();
        sync_child_rects_from_hwnds(*form);
    }
    const int32_t cur_after = query_tab_cur_sel(u);
    ctx.rep.b(hit_header);
    ctx.rep.b(switched);
    ctx.rep.i32(cur_after);
    if (hit_header) {
        write_live_units(ctx.rep, *form);
    }
    ctx.ok();
}

} // namespace easycore_ide::fne_host
