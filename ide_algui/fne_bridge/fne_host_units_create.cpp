// 独立沙盒宿主：组件创建、容器安全重建与设计窗体载入 RPC

#include "fne_host_internal.hpp"

#include <edk/ids.hpp>

#include <algorithm>
#include <cstring>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace easycore_ide::fne_host {

bool add_unit_to_form(LiveForm& form, uint32_t data_type, int32_t x, int32_t y, int32_t w, int32_t h,
                      std::string& out_err,
                      const std::string& preferred_name,
                      const std::vector<uint8_t>* prop_blob,
                      uint32_t requested_parent_id,
                      const UnitBasePropsInput* base_props) {
    if (form.units.empty() || !form.host_hwnd) {
        out_err = "尚未创建设计窗体";
        return false;
    }
    const abi::lib_data_type_info* dt = core_type_for(data_type);
    auto create_fn = abi::GetInterface<abi::pfn_create_unit_t>(dt, abi::InterfaceId::CreateUnit);
    if (!dt || !create_fn) {
        out_err = "该组件没有 ITF_CREATE_UNIT";
        return false;
    }
    HWND parent_hwnd = form.units.front().hwnd;
    uint32_t actual_parent_id = form.units.front().id;
    int32_t new_tab_page = 0;
    const bool is_func_provider = abi::HasFlag(dt->m_dwState, abi::DataTypeState::FunctionProvider);
    if (!is_func_provider && requested_parent_id != 0 && requested_parent_id != actual_parent_id) {
        for (size_t i = 1; i < form.units.size(); ++i) {
            const auto& cand = form.units[i];
            if (cand.id != requested_parent_id || !cand.hwnd || !::IsWindow(cand.hwnd)) continue;
            const abi::lib_data_type_info* cdt = core_type_for(cand.data_type);
            if (cdt && abi::HasFlag(cdt->m_dwState, abi::DataTypeState::Container)) {
                parent_hwnd = cand.hwnd;
                actual_parent_id = cand.id;
                if (abi::HasFlag(cdt->m_dwState, abi::DataTypeState::TabUnit)) {
                    new_tab_page = (base_props && base_props->tab_page >= 0)
                                       ? base_props->tab_page
                                       : std::max<int32_t>(0, query_tab_cur_sel(cand));
                }
                ensure_container_clip_children(parent_hwnd, cdt, cand.data_type);
                break;
            }
        }
    }
    const uint32_t uid = form.next_unit_id++;
    RECT before{}, after{};
    ::GetClientRect(form.units.front().hwnd, &before);
    const bool has_blob = (prop_blob && !prop_blob->empty());
    const abi::hunit_t hu = create_fn(
        has_blob ? const_cast<abi::byte_t*>(prop_blob->data()) : nullptr,
        has_blob ? static_cast<int32_t>(prop_blob->size()) : 0,
        WS_CLIPSIBLINGS, parent_hwnd, static_cast<UINT>(uid & 0xFFFFu), nullptr,
        x, y, w, h, form.form_id, uid, form.host_hwnd, TRUE);
    if (!hu) {
        out_err = "ITF_CREATE_UNIT 返回 0";
        return false;
    }
    HWND chwnd = hwnd_of_hunit(hu, data_type);
    LiveUnit lu;
    lu.id = uid;
    lu.parent_id = actual_parent_id;
    lu.data_type = data_type;
    lu.type_name = decode_lib_str(dt->m_szName, lang_for_data_type(data_type));
    auto ascii_ieq = [](const std::string& a, const std::string& b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i) {
            unsigned char ca = static_cast<unsigned char>(a[i]);
            unsigned char cb = static_cast<unsigned char>(b[i]);
            if (ca >= 'A' && ca <= 'Z') ca = static_cast<unsigned char>(ca + 32);
            if (cb >= 'A' && cb <= 'Z') cb = static_cast<unsigned char>(cb + 32);
            if (ca != cb) return false;
        }
        return true;
    };
    auto name_used = [&](const std::string& cand) {
        for (const auto& existing : form.units) {
            if (ascii_ieq(existing.name, cand)) return true;
        }
        return false;
    };
    if (!preferred_name.empty()) {
        if (!name_used(preferred_name)) {
            lu.name = preferred_name;
        } else {
            std::string base = preferred_name;
            while (!base.empty() && base.back() >= '0' && base.back() <= '9') {
                base.pop_back();
            }
            if (base.empty()) base = lu.type_name;
            for (int n = 1;; ++n) {
                std::string cand = base + std::to_string(n);
                if (!name_used(cand)) { lu.name = std::move(cand); break; }
            }
        }
    } else {
        for (int n = 1;; ++n) {
            std::string cand = lu.type_name + std::to_string(n);
            if (!name_used(cand)) { lu.name = std::move(cand); break; }
        }
    }
    lu.hunit = hu;
    lu.hwnd = chwnd;
    lu.left = x;
    lu.top = y;
    lu.width = w;
    lu.height = h;
    if (base_props) {
        lu.tag = base_props->tag;
        lu.visible = base_props->visible;
        lu.disabled = base_props->disabled;
        lu.cursor_data = base_props->cursor_data.empty()
                             ? std::vector<uint8_t>(4u, 0u)
                             : base_props->cursor_data;
    }
    lu.tab_page = new_tab_page;
    if (is_tab_unit_type(data_type)) {
        lu.tab_page_count = std::max<int32_t>(1, query_tab_count(lu));
    }
    // 先登记新单元再执行 SetParent/MoveWindow/ShowWindow/UpdateWindow，
    // 确保同步回调中 NRS_GET_UNIT_PTR / NAS_IS_EWIN 可立即查到本组件。
    const size_t new_unit_idx = form.units.size();
    form.units.push_back(std::move(lu));
    HWND root_hwnd = form.units.front().hwnd;
    if (chwnd && ::IsWindow(chwnd)) {
        ensure_container_clip_children(chwnd, dt, data_type);
        install_nonvisual_icon_if_needed(chwnd, data_type, dt);
        enforce_child_parent_hwnd(chwnd, parent_hwnd, root_hwnd, form.host_hwnd);
        move_child_in_logical_parent(chwnd, parent_hwnd, x, y, w, h, TRUE);
        ::SetWindowPos(chwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        if (is_win32_auto_dock_control(chwnd)) {
            ::SendMessageW(chwnd, WM_SIZE, 0, 0);
        }
        ::ShowWindow(chwnd, SW_SHOWNA);
        ::UpdateWindow(chwnd);
    }
    if (parent_hwnd && ::IsWindow(parent_hwnd)) {
        ::RedrawWindow(parent_hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
        ::UpdateWindow(parent_hwnd);
    }
    if (root_hwnd && ::IsWindow(root_hwnd) && parent_hwnd != root_hwnd) {
        ::RedrawWindow(root_hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_FRAME);
    }
    sync_tab_children_visibility(form);
    pump_messages_brief();
    if (chwnd && ::IsWindow(chwnd) &&
        enforce_child_parent_hwnd(chwnd, parent_hwnd, root_hwnd, form.host_hwnd)) {
        move_child_in_logical_parent(chwnd, parent_hwnd, x, y, w, h, TRUE);
        ::SetWindowPos(chwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        if (parent_hwnd && ::IsWindow(parent_hwnd)) {
            ::RedrawWindow(parent_hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
        }
    }
    if (is_tab_unit_type(data_type) && new_unit_idx < form.units.size()) {
        form.units[new_unit_idx].tab_page_count =
            std::max<int32_t>(form.units[new_unit_idx].tab_page_count, query_tab_count(form.units[new_unit_idx]));
    }
    if (::GetClientRect(form.units.front().hwnd, &after) && !::EqualRect(&before, &after))
        form.client_changed = true;
    sync_child_rects_from_hwnds(form);
    return true;
}

bool recreate_live_unit(LiveForm& form, size_t unit_index) {
    if (unit_index == 0 || unit_index >= form.units.size() || !form.host_hwnd) return false;
    auto& u = form.units[unit_index];
    const abi::lib_data_type_info* dt = core_type_for(u.data_type);
    auto create_fn = abi::GetInterface<abi::pfn_create_unit_t>(dt, abi::InterfaceId::CreateUnit);
    auto get_all_fn = abi::GetInterface<abi::pfn_get_all_property_data_t>(dt, abi::InterfaceId::GetAllPropertyData);
    if (!create_fn) return false;

    std::vector<uint8_t> prop_blob;
    if (get_all_fn && u.hunit) {
        HGLOBAL hg = reinterpret_cast<HGLOBAL>(get_all_fn(u.hunit));
        if (hg) {
            const SIZE_T sz = ::GlobalSize(hg);
            const void* locked = ::GlobalLock(hg);
            if (locked && sz > 0) {
                prop_blob.resize(sz);
                std::memcpy(prop_blob.data(), locked, sz);
            }
            if (locked) ::GlobalUnlock(hg);
            ::GlobalFree(hg);
        }
    }
    HWND parent_hwnd = form.units.front().hwnd;
    if (u.parent_id != 0) {
        for (const auto& cand : form.units) {
            if (cand.id == u.parent_id && cand.hwnd && ::IsWindow(cand.hwnd)) {
                parent_hwnd = cand.hwnd;
                break;
            }
        }
    }
    // 容器重建前先暂存所有子 HWND，避免旧容器 DestroyWindow 时级联销毁子组件
    struct SavedChild {
        HWND hwnd = nullptr;
        size_t unit_idx = 0;
        int32_t left = 0, top = 0, width = 0, height = 0;
    };
    std::vector<SavedChild> saved_children;
    if (dt && abi::HasFlag(dt->m_dwState, abi::DataTypeState::Container) && u.hwnd && ::IsWindow(u.hwnd)) {
        std::unordered_set<HWND> saved_set;
        for (HWND ch = ::GetTopWindow(u.hwnd); ch; ch = ::GetWindow(ch, GW_HWNDNEXT)) {
            SavedChild sc;
            sc.hwnd = ch;
            for (size_t k = 1; k < form.units.size(); ++k) {
                if (form.units[k].hwnd == ch) {
                    sc.unit_idx = k;
                    sc.left = form.units[k].left;
                    sc.top = form.units[k].top;
                    sc.width = form.units[k].width;
                    sc.height = form.units[k].height;
                    break;
                }
            }
            saved_set.insert(ch);
            saved_children.push_back(sc);
        }
        for (size_t k = 1; k < form.units.size(); ++k) {
            if (form.units[k].parent_id != u.id) continue;
            HWND ch = form.units[k].hwnd;
            if (!ch || !::IsWindow(ch) || saved_set.count(ch) != 0u) continue;
            if (::IsChild(u.hwnd, ch)) {
                SavedChild sc;
                sc.hwnd = ch;
                sc.unit_idx = k;
                sc.left = form.units[k].left;
                sc.top = form.units[k].top;
                sc.width = form.units[k].width;
                sc.height = form.units[k].height;
                saved_set.insert(ch);
                saved_children.push_back(sc);
            }
        }
        for (const auto& sc : saved_children) {
            if (sc.hwnd && ::IsWindow(sc.hwnd)) {
                ::SetParent(sc.hwnd, form.host_hwnd);
            }
        }
    }
    HWND prev_sibling = (u.hwnd && ::IsWindow(u.hwnd)) ? ::GetWindow(u.hwnd, GW_HWNDPREV) : nullptr;

    const UINT ctrl_id = static_cast<UINT>(u.id & 0xFFFFu);
    destroy_hunit(u.hunit, u.data_type);
    u.hunit = 0;
    u.hwnd = nullptr;

    const abi::hunit_t new_hunit = create_fn(
        prop_blob.empty() ? nullptr : prop_blob.data(),
        static_cast<int32_t>(prop_blob.size()),
        WS_CLIPSIBLINGS, parent_hwnd, ctrl_id, nullptr,
        u.left, u.top, std::max<int32_t>(1, u.width), std::max<int32_t>(1, u.height),
        form.form_id, u.id, form.host_hwnd, TRUE);
    HWND new_hwnd = hwnd_of_hunit(new_hunit, u.data_type);
    u.hunit = new_hunit;
    u.hwnd = new_hwnd;
    if (new_hwnd && ::IsWindow(new_hwnd)) {
        ensure_container_clip_children(new_hwnd, dt, u.data_type);
        enforce_child_parent_hwnd(new_hwnd, parent_hwnd, form.units.front().hwnd, form.host_hwnd);
        move_child_in_logical_parent(new_hwnd, parent_hwnd, u.left, u.top,
                                     std::max<int32_t>(1, u.width), std::max<int32_t>(1, u.height), TRUE);
        ::SetWindowPos(new_hwnd, (prev_sibling && ::IsWindow(prev_sibling)) ? prev_sibling : HWND_TOP,
                       0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        if (is_win32_auto_dock_control(new_hwnd)) {
            ::SendMessageW(new_hwnd, WM_SIZE, 0, 0);
        }
        ::ShowWindow(new_hwnd, SW_SHOWNA);
        for (auto it = saved_children.rbegin(); it != saved_children.rend(); ++it) {
            if (it->hwnd && ::IsWindow(it->hwnd)) {
                ::SetParent(it->hwnd, new_hwnd);
                if (it->unit_idx > 0) {
                    move_child_in_logical_parent(it->hwnd, new_hwnd, it->left, it->top,
                                                 std::max<int32_t>(1, it->width),
                                                 std::max<int32_t>(1, it->height), TRUE);
                }
                ::SetWindowPos(it->hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                ::ShowWindow(it->hwnd, SW_SHOWNA);
            }
        }
        sync_tab_children_visibility(form);
        ::RedrawWindow(new_hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
        ::UpdateWindow(new_hwnd);
    }
    pump_messages_brief();
    enforce_form_children_parenting(form, true);
    sync_child_rects_from_hwnds(form);
    return new_hunit != 0 && new_hwnd != nullptr;
}

void handle_create_demo_form(RpcContext& ctx) {
    const uint32_t form_id = ctx.rd.u32();
    const int32_t w = std::max<int32_t>(120, ctx.rd.i32());
    const int32_t h = std::max<int32_t>(100, ctx.rd.i32());
    const std::string title = ctx.rd.str();
    const bool show_grid = ctx.rd.b();
    const int32_t grid_w = ctx.rd.i32();
    const int32_t grid_h = ctx.rd.i32();
    if (!ctx.rd.ok() || !g_core.info) {
        ctx.err(-1, "核心库未载入或参数无效");
        return;
    }
    const uint32_t root_type = window_root_type();
    if (!root_type) {
        ctx.err(-2, "未加载 Win32 基础支持库，无法创建设计窗口");
        return;
    }
    const abi::lib_data_type_info* fdt = core_type_for(root_type);
    auto create_fn = abi::GetInterface<abi::pfn_create_unit_t>(fdt, abi::InterfaceId::CreateUnit);
    if (!create_fn) {
        ctx.err(-2, "窗口提供者缺少 ITF_CREATE_UNIT");
        return;
    }
    auto form = std::make_unique<LiveForm>();
    form->form_id = form_id ? form_id : 0x52010001u;
    form->width = w;
    form->height = h;
    form->show_grid = show_grid;
    form->grid_w = grid_w > 0 ? grid_w : 8;
    form->grid_h = grid_h > 0 ? grid_h : 8;
    const POINT host_pos = compute_offscreen_host_pos(w, h);
    form->host_hwnd = ::CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        L"EasyCoreFneOffscreenHost", L"",
        WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
        host_pos.x, host_pos.y, w, h, nullptr, nullptr, ctx.state.hinst, nullptr);
    if (!form->host_hwnd) {
        ctx.err(-3, "创建离屏宿主窗体失败");
        return;
    }
    ::SetWindowLongPtrW(form->host_hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(form.get()));
    ::ShowWindow(form->host_hwnd, SW_SHOWNOACTIVATE);

    const uint32_t form_uid = 0x06010000u;
    const abi::hunit_t hu = create_fn(nullptr, 0, 0, form->host_hwnd, 1, nullptr,
                                      0, 0, w, h, form->form_id, form_uid, form->host_hwnd, TRUE);
    HWND fhwnd = hwnd_of_hunit(hu);
    if (!hu || !fhwnd || !::IsWindow(fhwnd)) {
        destroy_hunit(hu);
        ctx.err(-4, "创建真实设计窗口失败");
        return;
    }
    ::MoveWindow(fhwnd, 0, 0, w, h, TRUE);
    if (!title.empty()) {
        form->title = title;
        ::SetWindowTextW(fhwnd, utf8_to_wide(title).c_str());
    }
    ::ShowWindow(fhwnd, SW_SHOWNA);
    ::SendMessageW(fhwnd, WM_NCACTIVATE, TRUE, 0);

    LiveUnit root{};
    root.id = form_uid;
    root.parent_id = 0;
    root.data_type = root_type;
    root.name = "_启动窗口";
    root.type_name = "窗口";
    root.hunit = hu;
    root.hwnd = fhwnd;
    root.width = w;
    root.height = h;
    form->units.push_back(std::move(root));
    install_or_refresh_design_menu_bar(*form);

    {
        ScopedCreatingForm creating_guard(ctx.state, form.get());
        std::string ignored;
        if (const uint32_t dt_btn = find_window_type_by_name("按钮"))
            add_unit_to_form(*form, dt_btn, 18, 16, 92, 30, ignored);
        if (const uint32_t dt_edit = find_window_type_by_name("编辑框"))
            add_unit_to_form(*form, dt_edit, 126, 16, 188, 28, ignored);
        if (const uint32_t dt_tab = find_window_type_by_name("选择夹"))
            add_unit_to_form(*form, dt_tab, 18, 60, 296, 126, ignored);

        sync_form_zorder(*form);
        pump_messages_brief();
    }
    write_live_units(ctx.rep, *form);
    ctx.state.put_form(std::move(form));
    ctx.ok();
}

void handle_set_form_menus(RpcContext& ctx) {
    const uint32_t form_id = ctx.rd.u32();
    const uint32_t mcnt = ctx.rd.u32();
    LiveForm* form = ctx.state.find_form(form_id);
    if (!ctx.rd.ok() || !form || mcnt > 256u) {
        ctx.err(-1, "设计窗体或菜单参数无效");
        return;
    }
    std::vector<std::wstring> titles;
    titles.reserve(mcnt);
    for (uint32_t i = 0; i < mcnt && ctx.rd.ok(); ++i) {
        const std::string t = ctx.rd.str();
        if (!t.empty()) titles.push_back(utf8_to_wide(t));
    }
    if (!ctx.rd.ok()) {
        ctx.err(-2, "菜单列表解码失败");
        return;
    }
    form->design_menu_titles = std::move(titles);
    install_or_refresh_design_menu_bar(*form);
    reposition_docked_children(*form);
    pump_messages_brief();
    sync_child_rects_from_hwnds(*form);
    write_live_units(ctx.rep, *form);
    ctx.ok();
}

void handle_load_form(RpcContext& ctx) {
    const uint32_t form_id = ctx.rd.u32();
    const std::string form_name = ctx.rd.str();
    const bool show_grid = ctx.rd.b();
    const int32_t grid_w = ctx.rd.i32();
    const int32_t grid_h = ctx.rd.i32();
    const uint32_t unit_count = ctx.rd.u32();
    struct InUnit {
        uint32_t id, parent, data_type;
        std::string name;
        int32_t left, top, width, height;
        std::vector<uint8_t> props;
        std::string tag;
        bool visible = true;
        bool disabled = false;
        std::vector<uint8_t> cursor_data;
        std::vector<uint32_t> child_ids;
    };
    std::vector<InUnit> in_units;
    in_units.reserve(unit_count);
    for (uint32_t i = 0; i < unit_count && ctx.rd.ok(); ++i) {
        InUnit u;
        u.id = ctx.rd.u32();
        u.parent = ctx.rd.u32();
        u.data_type = ctx.rd.u32();
        u.name = ctx.rd.str();
        u.left = ctx.rd.i32();
        u.top = ctx.rd.i32();
        u.width = ctx.rd.i32();
        u.height = ctx.rd.i32();
        u.props = ctx.rd.blob();
        u.tag = ctx.rd.str();
        u.visible = ctx.rd.b();
        u.disabled = ctx.rd.b();
        u.cursor_data = ctx.rd.blob();
        if (u.cursor_data.empty()) u.cursor_data.assign(4u, 0u);
        in_units.push_back(std::move(u));
    }
    std::vector<std::wstring> menu_titles;
    if (ctx.rd.ok() && ctx.rd.remaining() >= 4) {
        const uint32_t mcnt = ctx.rd.u32();
        if (mcnt <= 256u) {
            menu_titles.reserve(mcnt);
            for (uint32_t mi = 0; mi < mcnt && ctx.rd.ok(); ++mi) {
                const std::string mt = ctx.rd.str();
                if (!mt.empty()) menu_titles.push_back(utf8_to_wide(mt));
            }
        }
    }
    if (ctx.rd.ok() && ctx.rd.remaining() >= 4) {
        const uint32_t cid_units = ctx.rd.u32();
        if (cid_units == in_units.size()) {
            for (uint32_t i = 0; i < cid_units && ctx.rd.ok(); ++i) {
                const uint32_t ccnt = ctx.rd.u32();
                if (ccnt > 65536u) break;
                in_units[i].child_ids.reserve(ccnt);
                for (uint32_t k = 0; k < ccnt && ctx.rd.ok(); ++k) {
                    in_units[i].child_ids.push_back(ctx.rd.u32());
                }
            }
        }
    }
    if (!ctx.rd.ok() || !g_core.info) {
        ctx.err(-1, "核心库未载入或表单数据无效");
        return;
    }
    const uint32_t root_type = window_root_type();
    if (!root_type) {
        ctx.err(-2, "未加载 Win32 基础支持库，无法创建设计窗口");
        return;
    }
    const abi::lib_data_type_info* fdt = core_type_for(root_type);
    auto create_form_fn = abi::GetInterface<abi::pfn_create_unit_t>(fdt, abi::InterfaceId::CreateUnit);
    if (!create_form_fn) {
        ctx.err(-2, "窗口提供者缺少 ITF_CREATE_UNIT");
        return;
    }
    InUnit fallback_root{0x06010000u, 0u, root_type,
                         form_name.empty() ? "_启动窗口" : form_name, 0, 0, 380, 250, {},
                         "", true, false, {0, 0, 0, 0}};
    const InUnit& root = in_units.empty() ? fallback_root : in_units.front();
    if (root.data_type && root.data_type != root_type) {
        ctx.err(-2, "窗口根类型与当前加载的窗口库不匹配");
        return;
    }
    const int32_t rw = std::max<int32_t>(120, root.width > 0 ? root.width : 380);
    const int32_t rh = std::max<int32_t>(100, root.height > 0 ? root.height : 250);
    const uint32_t root_id = root.id ? root.id : 0x06010000u;

    auto form = std::make_unique<LiveForm>();
    form->form_id = form_id ? form_id : 0x52010001u;
    form->width = rw;
    form->height = rh;
    form->show_grid = show_grid;
    form->grid_w = grid_w > 0 ? grid_w : 8;
    form->grid_h = grid_h > 0 ? grid_h : 8;
    form->has_loaded_props = !root.props.empty();
    const POINT host_pos = compute_offscreen_host_pos(rw, rh);
    form->host_hwnd = ::CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        L"EasyCoreFneOffscreenHost", L"",
        WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
        host_pos.x, host_pos.y, rw, rh, nullptr, nullptr, ctx.state.hinst, nullptr);
    if (!form->host_hwnd) {
        ctx.err(-3, "创建离屏宿主窗体失败");
        return;
    }
    ::SetWindowLongPtrW(form->host_hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(form.get()));

    const abi::hunit_t fhu = create_form_fn(
        root.props.empty() ? nullptr : const_cast<abi::byte_t*>(root.props.data()),
        static_cast<int32_t>(root.props.size()),
        0, form->host_hwnd, 1, nullptr,
        0, 0, rw, rh, form->form_id, root_id, form->host_hwnd, TRUE);
    HWND fhwnd = hwnd_of_hunit(fhu);
    if (!fhu || !fhwnd || !::IsWindow(fhwnd)) {
        destroy_hunit(fhu);
        ctx.err(-4, "核心库载入工程设计窗口失败");
        return;
    }
    ::MoveWindow(fhwnd, 0, 0, rw, rh, FALSE);
    if (root.props.empty()) {
        const std::string ft = root.name.empty() ? form_name : root.name;
        if (!ft.empty()) {
            form->title = ft;
            ::SetWindowTextW(fhwnd, utf8_to_wide(ft).c_str());
        }
    }
    ::ShowWindow(fhwnd, SW_SHOWNA);

    std::unordered_map<uint32_t, HWND> id_to_hwnd;
    id_to_hwnd[root_id] = fhwnd;
    uint32_t max_low24 = std::max<uint32_t>(0x010001u, edk::ids::Low24(root_id));

    LiveUnit form_u{};
    form_u.id = root_id;
    form_u.parent_id = 0;
    form_u.data_type = root.data_type ? root.data_type : root_type;
    form_u.name = root.name.empty() ? (form_name.empty() ? "_启动窗口" : form_name) : root.name;
    form_u.type_name = "窗口";
    form_u.hunit = fhu;
    form_u.hwnd = fhwnd;
    form_u.left = root.left;
    form_u.top = root.top;
    form_u.width = rw;
    form_u.height = rh;
    form_u.tag = root.tag;
    form_u.visible = root.visible;
    form_u.disabled = root.disabled;
    form_u.cursor_data = root.cursor_data.empty() ? std::vector<uint8_t>(4u, 0u) : root.cursor_data;
    form->units.resize(in_units.empty() ? 1u : in_units.size());
    form->units[0] = std::move(form_u);
    for (size_t i = 1; i < in_units.size(); ++i) {
        form->units[i].id = in_units[i].id;
        form->units[i].parent_id = in_units[i].parent ? in_units[i].parent : root_id;
        form->units[i].data_type = in_units[i].data_type;
    }
    form->design_menu_titles = std::move(menu_titles);
    install_or_refresh_design_menu_bar(*form, false);

    RECT before{}, after{};
    ::GetClientRect(fhwnd, &before);
    std::unordered_map<uint32_t, int32_t> child_tab_page;
    std::unordered_map<uint32_t, int32_t> tab_sep_pages;
    for (const auto& src : in_units) {
        if (src.child_ids.empty()) continue;
        const bool has_zero = std::find(src.child_ids.begin(), src.child_ids.end(), 0u) != src.child_ids.end();
        if (!has_zero && !is_tab_unit_type(src.data_type)) continue;
        int32_t page = 0;
        for (uint32_t cid : src.child_ids) {
            if (cid == 0u) {
                ++page;
            } else {
                child_tab_page[cid] = page;
            }
        }
        tab_sep_pages[src.id] = page + 1;
    }
    {
        ScopedCreatingForm creating_guard(ctx.state, form.get());
        std::vector<bool> created(in_units.size(), false);
        if (!created.empty()) created[0] = true;
        for (size_t pass = 0; pass < in_units.size(); ++pass) {
            bool progressed = false;
            const bool force_remaining = (pass + 1 == in_units.size());
            for (size_t i = in_units.size(); i-- > 1;) {
                if (created[i]) continue;
                const auto& src = in_units[i];
                const bool needs_parent = (src.parent != 0 && src.parent != root_id);
                if (needs_parent && !force_remaining && id_to_hwnd.find(src.parent) == id_to_hwnd.end()) {
                    continue;
                }
                created[i] = true;
                progressed = true;
                max_low24 = std::max(max_low24, edk::ids::Low24(src.id));
                const abi::lib_data_type_info* dt = core_type_for(src.data_type);
                auto cfn = abi::GetInterface<abi::pfn_create_unit_t>(dt, abi::InterfaceId::CreateUnit);
                HWND parent_hwnd = fhwnd;
                if (auto it = id_to_hwnd.find(src.parent); it != id_to_hwnd.end() && ::IsWindow(it->second)) {
                    parent_hwnd = it->second;
                }
                const int32_t uw = src.width > 0 ? src.width : 80;
                const int32_t uh = src.height > 0 ? src.height : 28;
                abi::hunit_t chu = 0;
                if (dt && cfn) {
                    chu = cfn(
                        src.props.empty() ? nullptr : const_cast<abi::byte_t*>(src.props.data()),
                        static_cast<int32_t>(src.props.size()),
                        WS_CLIPSIBLINGS, parent_hwnd, static_cast<UINT>(src.id & 0xFFFFu), nullptr,
                        src.left, src.top, uw, uh, form->form_id, src.id, form->host_hwnd, TRUE);
                }
                if (!dt || !cfn || !chu) {
                    HWND ph_hwnd = ::CreateWindowExW(
                        0, kMissingUnitPlaceholderClass, L"因所在支持库载入出错而无法创建",
                        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
                        src.left, src.top, uw, uh, parent_hwnd,
                        reinterpret_cast<HMENU>(static_cast<UINT_PTR>(src.id & 0xFFFFu)),
                        ctx.state.hinst, nullptr);
                    if (ph_hwnd && ::IsWindow(ph_hwnd)) {
                        ::ShowWindow(ph_hwnd, SW_SHOWNA);
                        id_to_hwnd[src.id] = ph_hwnd;
                    }
                    LiveUnit lu{};
                    lu.id = src.id;
                    lu.parent_id = src.parent ? src.parent : root_id;
                    lu.data_type = src.data_type;
                    lu.type_name = dt ? decode_lib_str(dt->m_szName, lang_for_data_type(src.data_type))
                                      : std::string("缺失支持库组件");
                    lu.name = src.name.empty() ? ("缺失组件" + std::to_string(i)) : src.name;
                    lu.hunit = 0;
                    lu.hwnd = ph_hwnd;
                    lu.left = src.left;
                    lu.top = src.top;
                    lu.width = uw;
                    lu.height = uh;
                    lu.tag = src.tag;
                    lu.visible = src.visible;
                    lu.disabled = src.disabled;
                    lu.cursor_data = src.cursor_data.empty() ? std::vector<uint8_t>(4u, 0u) : src.cursor_data;
                    lu.is_placeholder = true;
                    lu.raw_props = src.props;
                    if (auto pit = child_tab_page.find(src.id); pit != child_tab_page.end()) {
                        lu.tab_page = pit->second;
                    }
                    if (auto sit = tab_sep_pages.find(src.id); sit != tab_sep_pages.end()) {
                        lu.tab_page_count = sit->second;
                    }
                    form->units[i] = std::move(lu);
                    continue;
                }
                HWND chwnd = hwnd_of_hunit(chu, src.data_type);
                LiveUnit lu{};
                lu.id = src.id;
                lu.parent_id = src.parent ? src.parent : root_id;
                lu.data_type = src.data_type;
                lu.type_name = decode_lib_str(dt->m_szName, lang_for_data_type(src.data_type));
                lu.name = src.name.empty() ? (lu.type_name + std::to_string(i)) : src.name;
                lu.hunit = chu;
                lu.hwnd = chwnd;
                lu.left = src.left;
                lu.top = src.top;
                lu.width = uw;
                lu.height = uh;
                lu.tag = src.tag;
                lu.visible = src.visible;
                lu.disabled = src.disabled;
                lu.cursor_data = src.cursor_data.empty() ? std::vector<uint8_t>(4u, 0u) : src.cursor_data;
                if (auto pit = child_tab_page.find(src.id); pit != child_tab_page.end()) {
                    lu.tab_page = pit->second;
                }
                if (is_tab_unit_type(src.data_type)) {
                    int32_t sep_cnt = 1;
                    if (auto sit = tab_sep_pages.find(src.id); sit != tab_sep_pages.end()) {
                        sep_cnt = sit->second;
                    }
                    lu.tab_page_count = std::max<int32_t>(1, std::max(query_tab_count(lu), sep_cnt));
                }
                form->units[i] = std::move(lu);
                if (chwnd && ::IsWindow(chwnd)) {
                    ensure_container_clip_children(chwnd, dt, src.data_type);
                    install_nonvisual_icon_if_needed(chwnd, src.data_type, dt);
                    enforce_child_parent_hwnd(chwnd, parent_hwnd, fhwnd, form->host_hwnd);
                    move_child_in_logical_parent(chwnd, parent_hwnd, src.left, src.top, uw, uh, FALSE);
                    ::ShowWindow(chwnd, SW_SHOWNA);
                    id_to_hwnd[src.id] = chwnd;
                }
            }
            if (!progressed && !force_remaining) {
                bool any_left = false;
                for (size_t i = 1; i < in_units.size(); ++i) if (!created[i]) { any_left = true; break; }
                if (!any_left) break;
                pass = in_units.size() - 2;
            }
        }
        enforce_form_children_parenting(*form, false);
        sync_form_zorder(*form);
        sync_tab_children_visibility(*form);
        form->next_unit_id = edk::ids::kKindFormUnit | ((max_low24 + 1u) & edk::ids::kLow24Mask);
        reposition_docked_children(*form);
        ::ShowWindow(form->host_hwnd, SW_SHOWNOACTIVATE);
        ::SendMessageW(fhwnd, WM_NCACTIVATE, TRUE, 0);
        pump_messages_brief();
        if (enforce_form_children_parenting(*form, true)) {
            sync_form_zorder(*form);
            pump_messages_brief();
        }
        form->client_changed = ::GetClientRect(fhwnd, &after) && !::EqualRect(&before, &after);
        sync_child_rects_from_hwnds(*form);
    }
    write_live_units(ctx.rep, *form);
    ctx.state.put_form(std::move(form));
    ctx.ok();
}

} // namespace easycore_ide::fne_host
