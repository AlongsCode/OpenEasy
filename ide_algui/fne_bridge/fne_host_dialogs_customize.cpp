// 独立沙盒宿主：列表项目默认对话框与自定义属性模态编辑器 RPC

#include "fne_host_internal.hpp"

#include <algorithm>
#include <cstring>
#include <cwchar>

namespace easycore_ide::fne_host {

namespace {

// [local-patch] 列表框家族（列表框/组合框/选择列表框）的宿主默认设计对话框：
// 统一编辑「列表项目」文本与「项目数值」，提供 新增/删除/上移/下移 等管理功能。
struct ListItemsDlgState {
    HWND owner = nullptr;
    HFONT font = nullptr;
    std::wstring title;
    std::vector<std::string> texts;   // 列表项目
    std::vector<int32_t> values;      // 项目数值（与 texts 一一对应）
    int current = -1;
    bool loading = false;

    static constexpr int kList = 1301, kText = 1302, kValue = 1303,
                         kAdd = 1304, kDel = 1305, kUp = 1306, kDown = 1307;

    std::wstring format_row(size_t i) const {
        std::wstring row = std::to_wstring(i) + L": " +
                           (texts[i].empty() ? L"(空)" : utf8_to_wide(texts[i]));
        if (i < values.size()) row += L"  [" + std::to_wstring(values[i]) + L"]";
        return row;
    }

    void save_cur(HWND dlg) {
        if (loading || current < 0 || current >= static_cast<int>(texts.size())) return;
        const size_t idx = static_cast<size_t>(current);
        auto read_edit = [&](int id) {
            const HWND ed = ::GetDlgItem(dlg, id);
            const int len = ::GetWindowTextLengthW(ed);
            std::wstring w(static_cast<size_t>(std::max(0, len)) + 1, L'\0');
            const int got = ::GetWindowTextW(ed, w.data(), len + 1);
            w.resize(static_cast<size_t>(std::max(0, got)));
            return w;
        };
        texts[idx] = wide_to_utf8(read_edit(kText));
        values[idx] = static_cast<int32_t>(::wcstol(read_edit(kValue).c_str(), nullptr, 10));
    }

    void load_cur(HWND dlg) {
        loading = true;
        const bool has = (current >= 0 && current < static_cast<int>(texts.size()));
        ::EnableWindow(::GetDlgItem(dlg, kText), has);
        ::EnableWindow(::GetDlgItem(dlg, kValue), has);
        ::SetDlgItemTextW(dlg, kText, has ? utf8_to_wide(texts[static_cast<size_t>(current)]).c_str() : L"");
        ::SetDlgItemTextW(dlg, kValue, has ? std::to_wstring(values[static_cast<size_t>(current)]).c_str() : L"");
        loading = false;
    }

    void update_row_label(HWND dlg, int idx) {
        if (idx < 0 || idx >= static_cast<int>(texts.size())) return;
        const HWND lb = ::GetDlgItem(dlg, kList);
        if (!lb) return;
        const int count = static_cast<int>(::SendMessageW(lb, LB_GETCOUNT, 0, 0));
        if (idx >= count) return;
        const int top = static_cast<int>(::SendMessageW(lb, LB_GETTOPINDEX, 0, 0));
        ::SendMessageW(lb, WM_SETREDRAW, FALSE, 0);
        ::SendMessageW(lb, LB_DELETESTRING, static_cast<WPARAM>(idx), 0);
        const std::wstring row = format_row(static_cast<size_t>(idx));
        ::SendMessageW(lb, LB_INSERTSTRING, static_cast<WPARAM>(idx), reinterpret_cast<LPARAM>(row.c_str()));
        ::SendMessageW(lb, LB_SETCURSEL, static_cast<WPARAM>(idx), 0);
        if (top >= 0) ::SendMessageW(lb, LB_SETTOPINDEX, static_cast<WPARAM>(top), 0);
        ::SendMessageW(lb, WM_SETREDRAW, TRUE, 0);
        ::InvalidateRect(lb, nullptr, FALSE);
    }

    void refresh(HWND dlg, int sel) {
        const HWND lb = ::GetDlgItem(dlg, kList);
        ::SendMessageW(lb, LB_RESETCONTENT, 0, 0);
        for (size_t i = 0; i < texts.size(); ++i) {
            const std::wstring row = format_row(i);
            ::SendMessageW(lb, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(row.c_str()));
        }
        current = texts.empty() ? -1 : std::clamp(sel, 0, static_cast<int>(texts.size()) - 1);
        if (current >= 0) ::SendMessageW(lb, LB_SETCURSEL, current, 0);
        load_cur(dlg);
    }
};

INT_PTR CALLBACK list_items_dlg_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp) {
    auto* st = reinterpret_cast<ListItemsDlgState*>(::GetWindowLongPtrW(dlg, DWLP_USER));
    if (msg == WM_INITDIALOG) {
        st = reinterpret_cast<ListItemsDlgState*>(lp);
        ::SetWindowLongPtrW(dlg, DWLP_USER, lp);
        LOGFONTW lf{};
        lf.lfHeight = -14;
        lf.lfWeight = FW_NORMAL;
        lf.lfCharSet = DEFAULT_CHARSET;
        lf.lfQuality = CLEARTYPE_QUALITY;
        wcsncpy_s(lf.lfFaceName, L"Microsoft YaHei UI", _TRUNCATE);
        st->font = ::CreateFontIndirectW(&lf);
        ::SetWindowTextW(dlg, st->title.empty() ? L"列表项目管理" : st->title.c_str());
        RECT rc{0, 0, 442, 338};
        ::AdjustWindowRectEx(&rc, static_cast<DWORD>(::GetWindowLongPtrW(dlg, GWL_STYLE)), FALSE,
                             static_cast<DWORD>(::GetWindowLongPtrW(dlg, GWL_EXSTYLE)));
        const int dw = rc.right - rc.left, dh = rc.bottom - rc.top;
        int x = (::GetSystemMetrics(SM_CXSCREEN) - dw) / 2;
        int y = (::GetSystemMetrics(SM_CYSCREEN) - dh) / 2;
        RECT pr{};
        if (st->owner && ::IsWindow(st->owner) && ::IsWindowVisible(st->owner) && ::GetWindowRect(st->owner, &pr)) {
            x = pr.left + ((pr.right - pr.left) - dw) / 2;
            y = pr.top + ((pr.bottom - pr.top) - dh) / 2;
        }
        ::SetWindowPos(dlg, nullptr, x, y, dw, dh, SWP_NOZORDER);

        auto mk = [&](LPCWSTR cls, LPCWSTR txt, DWORD sty, DWORD ex, int cx, int cy, int cw, int ch, int id) {
            HWND h = ::CreateWindowExW(ex, cls, txt, sty | WS_CHILD | WS_VISIBLE, cx, cy, cw, ch,
                                       dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
            if (h && st->font) ::SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(st->font), FALSE);
            return h;
        };
        mk(L"STATIC", L"项目列表:", 0, 0, 14, 12, 160, 20, -1);
        mk(L"LISTBOX", L"", LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE,
           14, 34, 208, 266, ListItemsDlgState::kList);
        mk(L"STATIC", L"项目文本:", 0, 0, 236, 38, 70, 20, -1);
        mk(L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE,
           308, 34, 120, 24, ListItemsDlgState::kText);
        mk(L"STATIC", L"项目数值:", 0, 0, 236, 74, 70, 20, -1);
        mk(L"EDIT", L"", ES_AUTOHSCROLL | ES_NUMBER | WS_TABSTOP, WS_EX_CLIENTEDGE,
           308, 70, 120, 24, ListItemsDlgState::kValue);
        mk(L"BUTTON", L"新增项目", BS_PUSHBUTTON | WS_TABSTOP, 0, 236, 110, 92, 28, ListItemsDlgState::kAdd);
        mk(L"BUTTON", L"删除项目", BS_PUSHBUTTON | WS_TABSTOP, 0, 336, 110, 92, 28, ListItemsDlgState::kDel);
        mk(L"BUTTON", L"上移", BS_PUSHBUTTON | WS_TABSTOP, 0, 236, 146, 92, 28, ListItemsDlgState::kUp);
        mk(L"BUTTON", L"下移", BS_PUSHBUTTON | WS_TABSTOP, 0, 336, 146, 92, 28, ListItemsDlgState::kDown);
        mk(L"BUTTON", L"确定", BS_DEFPUSHBUTTON | WS_TABSTOP, 0, 236, 292, 92, 28, IDOK);
        mk(L"BUTTON", L"取消", BS_PUSHBUTTON | WS_TABSTOP, 0, 336, 292, 92, 28, IDCANCEL);
        st->refresh(dlg, st->texts.empty() ? -1 : 0);
        return TRUE;
    }
    if (msg == WM_DESTROY && st && st->font) { ::DeleteObject(st->font); st->font = nullptr; return FALSE; }
    if (msg != WM_COMMAND || !st) return FALSE;
    const int id = LOWORD(wp), code = HIWORD(wp);
    if (id == ListItemsDlgState::kList && code == LBN_SELCHANGE) {
        st->save_cur(dlg);
        st->current = static_cast<int>(::SendDlgItemMessageW(dlg, ListItemsDlgState::kList, LB_GETCURSEL, 0, 0));
        st->load_cur(dlg);
        return TRUE;
    }
    if ((id == ListItemsDlgState::kText || id == ListItemsDlgState::kValue) &&
        code == EN_CHANGE && !st->loading && st->current >= 0) {
        st->save_cur(dlg);
        st->update_row_label(dlg, st->current);
        return TRUE;
    }
    switch (id) {
        case ListItemsDlgState::kAdd: {
            st->save_cur(dlg);
            const std::string nm = "项目" + std::to_string(st->texts.size() + 1);
            const int pos = st->current >= 0 ? st->current + 1 : static_cast<int>(st->texts.size());
            st->texts.insert(st->texts.begin() + pos, nm);
            st->values.insert(st->values.begin() + pos, 0);
            st->refresh(dlg, pos);
            return TRUE;
        }
        case ListItemsDlgState::kDel:
            if (st->current >= 0 && st->current < static_cast<int>(st->texts.size())) {
                const int pos = st->current;
                st->texts.erase(st->texts.begin() + pos);
                st->values.erase(st->values.begin() + pos);
                st->refresh(dlg, pos);
            }
            return TRUE;
        case ListItemsDlgState::kUp:
            st->save_cur(dlg);
            if (st->current > 0) {
                std::swap(st->texts[static_cast<size_t>(st->current)], st->texts[static_cast<size_t>(st->current - 1)]);
                std::swap(st->values[static_cast<size_t>(st->current)], st->values[static_cast<size_t>(st->current - 1)]);
                st->refresh(dlg, st->current - 1);
            }
            return TRUE;
        case ListItemsDlgState::kDown:
            st->save_cur(dlg);
            if (st->current >= 0 && st->current + 1 < static_cast<int>(st->texts.size())) {
                std::swap(st->texts[static_cast<size_t>(st->current)], st->texts[static_cast<size_t>(st->current + 1)]);
                std::swap(st->values[static_cast<size_t>(st->current)], st->values[static_cast<size_t>(st->current + 1)]);
                st->refresh(dlg, st->current + 1);
            }
            return TRUE;
        case IDOK:
            st->save_cur(dlg);
            ::EndDialog(dlg, IDOK);
            return TRUE;
        case IDCANCEL:
            ::EndDialog(dlg, IDCANCEL);
            return TRUE;
    }
    return FALSE;
}

bool run_list_items_dialog(HWND owner, const std::string& title_utf8,
                           std::vector<std::string>& io_texts, std::vector<int32_t>& io_values) {
    ListItemsDlgState st{};
    st.owner = owner;
    st.title = utf8_to_wide(title_utf8);
    if (st.title.empty()) st.title = L"列表项目管理";
    st.texts = io_texts;
    st.values = io_values;
    alignas(4) struct {
        DLGTEMPLATE tmpl;
        WORD menu;
        WORD wndClass;
        WORD title;
    } mem{};
    mem.tmpl.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME;
    mem.tmpl.cx = 221;
    mem.tmpl.cy = 169;
    if (::DialogBoxIndirectParamW(::GetModuleHandleW(nullptr), &mem.tmpl, owner, list_items_dlg_proc,
                                  reinterpret_cast<LPARAM>(&st)) == IDOK) {
        io_texts = std::move(st.texts);
        io_values = std::move(st.values);
        return true;
    }
    return false;
}

} // namespace

void handle_invoke_customize(RpcContext& ctx) {
    const uint32_t form_id = ctx.rd.u32();
    const uint32_t unit_index = ctx.rd.u32();
    const int32_t prop_index = ctx.rd.i32();
    const uint64_t owner_raw = (ctx.rd.remaining() >= 8) ? ctx.rd.u64() : 0ull;
    LiveForm* form = ctx.state.find_form(form_id);
    if (!ctx.rd.ok() || !form || unit_index >= form->units.size() || prop_index < kHostPublicPropCount) {
        ctx.err(-1, "自定义属性参数无效");
        return;
    }
    const auto& u = form->units[unit_index];
    const abi::lib_data_type_info* dt = core_type_for(u.data_type);
    auto dlg_fn = (dt && u.hunit) ? seh_get_interface<abi::pfn_dlg_init_customize_data_t>(
                                        dt, abi::InterfaceId::DlgInitCustomizeData) : nullptr;
    const bool is_tab_fallback = (!dlg_fn && dt && u.hunit &&
                                  abi::HasFlag(dt->m_dwState, abi::DataTypeState::TabUnit));
    // [local-patch] 列表框家族（列表框/组合框/选择列表框）无库内定制对话框时，
    // 由宿主默认弹出「列表项目 / 项目数值」编辑器。
    std::string cust_pname;
    bool is_list_fallback = false;
    if (!dlg_fn && !is_tab_fallback && dt && u.hunit && dt->m_pPropertyBegin &&
        prop_index >= 0 && prop_index < dt->m_nPropertyCount &&
        dt->m_pPropertyBegin[prop_index].m_szName) {
        cust_pname = decode_lib_str(dt->m_pPropertyBegin[prop_index].m_szName,
                                    lang_for_data_type(u.data_type));
        is_list_fallback = (cust_pname == "列表项目" || cust_pname == "项目数值");
    }
    if (!dlg_fn && !is_tab_fallback && !is_list_fallback) {
        ctx.err(-2, "缺少 ITF_DLG_INIT_CUSTOMIZE_DATA");
        return;
    }
    HWND owner_hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(owner_raw));
    g_ide_main_hwnd = (owner_hwnd && ::IsWindow(owner_hwnd)) ? owner_hwnd : nullptr;
    ensure_host_main_proxy_window(ctx.state.hinst);
    std::wstring proxy_title = L"自定义属性编辑器";
    if (dt && dt->m_pPropertyBegin && prop_index >= 0 && prop_index < dt->m_nPropertyCount &&
        dt->m_pPropertyBegin[prop_index].m_szName) {
        const std::string pn = decode_lib_str(dt->m_pPropertyBegin[prop_index].m_szName,
                                              lang_for_data_type(u.data_type));
        if (!pn.empty()) {
            proxy_title = L"自定义属性 - " + utf8_to_wide(pn);
        }
    }
    abi::bool_t modified = 0;
    if (dlg_fn) {
        CustomizeProxyHostScope proxy_scope(ctx.state.hinst, g_host_main_proxy_hwnd, g_ide_main_hwnd, proxy_title);
        if (!seh_invoke_customize(dlg_fn, u.hunit, prop_index - kHostPublicPropCount, &modified)) {
            ctx.err(-3, "支持库自定义属性对话框发生异常");
            return;
        }
    } else if (is_list_fallback) {
        // [local-patch] 宿主默认回退：统一编辑「列表项目」（字符串数组）与「项目数值」（i32 数组）
        auto get_prop = abi::GetInterface<abi::pfn_get_property_data_t>(dt, abi::InterfaceId::GetPropertyData);
        auto set_prop = abi::GetInterface<abi::pfn_notify_property_changed_t>(dt, abi::InterfaceId::NotifyPropertyChanged);
        const abi::lang unit_lang = lang_for_data_type(u.data_type);
        // 按属性名在属性表中定位两个定制属性的下标（不同组件的属性顺序可能不同）
        int32_t items_idx = -1, values_idx = -1;
        if (dt->m_pPropertyBegin) {
            for (int32_t pi = 0; pi < dt->m_nPropertyCount; ++pi) {
                if (!dt->m_pPropertyBegin[pi].m_szName) continue;
                const std::string nm = decode_lib_str(dt->m_pPropertyBegin[pi].m_szName, unit_lang);
                if (nm == "列表项目") items_idx = pi;
                else if (nm == "项目数值") values_idx = pi;
            }
        }
        std::vector<std::string> texts;
        std::vector<int32_t> values;
        if (get_prop && items_idx >= 0) {
            abi::unit_property_value cur{};
            if (get_prop(u.hunit, items_idx - kHostPublicPropCount, &cur) &&
                cur.m_data.m_pData && cur.m_data.m_nDataSize > 0) {
                decode_tab_string_array(reinterpret_cast<const uint8_t*>(cur.m_data.m_pData),
                                        cur.m_data.m_nDataSize, unit_lang, texts);
            }
        }
        if (get_prop && values_idx >= 0) {
            abi::unit_property_value cur{};
            if (get_prop(u.hunit, values_idx - kHostPublicPropCount, &cur) &&
                cur.m_data.m_pData && cur.m_data.m_nDataSize >= 4) {
                const int32_t n = cur.m_data.m_nDataSize / 4;
                for (int32_t k = 0; k < n; ++k) {
                    int32_t v = 0;
                    std::memcpy(&v, cur.m_data.m_pData + static_cast<size_t>(k) * 4, sizeof(int32_t));
                    values.push_back(v);
                }
            }
        }
        values.resize(texts.size(), 0);
        const auto before_texts = texts;
        const auto before_values = values;
        if (run_list_items_dialog(g_ide_main_hwnd, cust_pname, texts, values)) {
            const bool items_changed = (texts != before_texts);
            const bool values_changed = (values != before_values);
            if ((items_changed || values_changed) && set_prop) {
                char* tip_raw = nullptr;
                abi::bool_t need_recreate = 0;
                if (values_changed && values_idx >= 0) {
                    std::vector<uint8_t> vb;
                    vb.reserve(values.size() * sizeof(int32_t));
                    for (const int32_t v : values) {
                        const auto* p = reinterpret_cast<const uint8_t*>(&v);
                        vb.insert(vb.end(), p, p + sizeof(int32_t));
                    }
                    abi::unit_property_value nv{};
                    nv.m_data.m_pData = vb.empty() ? nullptr : vb.data();
                    nv.m_data.m_nDataSize = static_cast<int32_t>(vb.size());
                    need_recreate = set_prop(u.hunit, values_idx - kHostPublicPropCount, &nv, &tip_raw);
                }
                if (items_changed && items_idx >= 0) {
                    std::vector<uint8_t> blob = encode_tab_string_array(texts, unit_lang);
                    abi::unit_property_value nv{};
                    nv.m_data.m_pData = blob.empty() ? nullptr : blob.data();
                    nv.m_data.m_nDataSize = static_cast<int32_t>(blob.size());
                    need_recreate |= set_prop(u.hunit, items_idx - kHostPublicPropCount, &nv, &tip_raw);
                }
                modified = 1;
                // 「列表项目/项目数值」修改后需要重建单元，设计器才会重新渲染
                if (need_recreate != 0 && unit_index > 0) {
                    (void)recreate_live_unit(*form, unit_index);
                }
            }
        }
    } else {
        auto get_prop = abi::GetInterface<abi::pfn_get_property_data_t>(dt, abi::InterfaceId::GetPropertyData);
        auto set_prop = abi::GetInterface<abi::pfn_notify_property_changed_t>(dt, abi::InterfaceId::NotifyPropertyChanged);
        const abi::lang unit_lang = lang_for_data_type(u.data_type);
        std::vector<std::string> captions;
        if (get_prop) {
            abi::unit_property_value cur{};
            if (get_prop(u.hunit, prop_index - kHostPublicPropCount, &cur)) {
                decode_tab_string_array(cur.m_data.m_pData, cur.m_data.m_nDataSize, unit_lang, captions);
            }
        }
        std::string pname = "子夹管理";
        if (dt->m_pPropertyBegin && prop_index >= 0 && prop_index < dt->m_nPropertyCount &&
            dt->m_pPropertyBegin[prop_index].m_szName) {
            pname = decode_lib_str(dt->m_pPropertyBegin[prop_index].m_szName, unit_lang);
        }
        const auto before_captions = captions;
        std::vector<int> orig_indices;
        if (run_tab_manage_dialog(g_ide_main_hwnd, pname, captions, &orig_indices) && set_prop) {
            bool order_changed = (orig_indices.size() != before_captions.size());
            for (size_t k = 0; !order_changed && k < orig_indices.size(); ++k) {
                if (orig_indices[k] != static_cast<int>(k)) order_changed = true;
            }
            if (captions != before_captions || order_changed) {
                const int32_t new_cnt = std::max<int32_t>(1, static_cast<int32_t>(captions.size()));
                std::unordered_map<int32_t, int32_t> old_to_new;
                for (size_t ni = 0; ni < orig_indices.size(); ++ni) {
                    if (orig_indices[ni] >= 0) {
                        old_to_new[orig_indices[ni]] = static_cast<int32_t>(ni);
                    }
                }
                const uint32_t tab_id = form->units[unit_index].id;
                for (size_t ci = 1; ci < form->units.size(); ++ci) {
                    if (form->units[ci].parent_id != tab_id) continue;
                    const int32_t old_p = std::max<int32_t>(0, form->units[ci].tab_page);
                    if (auto mit = old_to_new.find(old_p); mit != old_to_new.end()) {
                        form->units[ci].tab_page = mit->second;
                    } else {
                        form->units[ci].tab_page = std::clamp(old_p, 0, new_cnt - 1);
                    }
                }
                form->units[unit_index].tab_page_count = new_cnt;
                std::vector<uint8_t> blob = encode_tab_string_array(captions, unit_lang);
                abi::unit_property_value nv{};
                nv.m_data.m_pData = blob.empty() ? nullptr : blob.data();
                nv.m_data.m_nDataSize = static_cast<int32_t>(blob.size());
                char* tip_raw = nullptr;
                const abi::bool_t need_recreate = set_prop(u.hunit, prop_index - kHostPublicPropCount, &nv, &tip_raw);
                modified = 1;
                if (need_recreate != 0 && unit_index > 0) {
                    (void)recreate_live_unit(*form, unit_index);
                }
            }
        }
    }
    if (modified != 0) {
        sync_tab_children_visibility(*form);
        if (unit_index < form->units.size() && form->units[unit_index].hwnd && ::IsWindow(form->units[unit_index].hwnd)) {
            ::InvalidateRect(form->units[unit_index].hwnd, nullptr, TRUE);
            ::UpdateWindow(form->units[unit_index].hwnd);
        }
        if (!form->units.empty() && form->units.front().hwnd && ::IsWindow(form->units.front().hwnd)) {
            ::InvalidateRect(form->units.front().hwnd, nullptr, TRUE);
        }
    }
    reposition_docked_children(*form);
    pump_messages_brief();
    enforce_form_children_parenting(*form, true);
    sync_child_rects_from_hwnds(*form);
    if (g_ide_main_hwnd && ::IsWindow(g_ide_main_hwnd)) {
        ::SetForegroundWindow(g_ide_main_hwnd);
    }
    ctx.rep.b(true);
    ctx.rep.b(modified != 0);
    if (modified != 0) {
        write_live_units(ctx.rep, *form);
    }
    ctx.ok();
}

} // namespace easycore_ide::fne_host
