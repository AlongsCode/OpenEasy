// 独立沙盒宿主：属性修改写回、二进制属性写回与设计属性字符集转换 RPC

#include "fne_host_internal.hpp"

#include <algorithm>
#include <climits>
#include <cstring>
#include <string>
#include <vector>

namespace easycore_ide::fne_host {

using easycore_ide::fne_codec::encode_logfont_bytes;

void handle_set_property(RpcContext& ctx) {
    const uint32_t form_id = ctx.rd.u32();
    const uint32_t unit_index = ctx.rd.u32();
    const int32_t prop_index = ctx.rd.i32();
    const std::string value_utf8 = ctx.rd.str();
    const uint32_t color_argb = ctx.rd.u32();
    LiveForm* form = ctx.state.find_form(form_id);
    if (!ctx.rd.ok() || !form || unit_index >= form->units.size() || prop_index < -1) {
        ctx.err(-1, "属性参数无效");
        return;
    }
    auto& u = form->units[unit_index];
    if (prop_index < kHostPublicPropCount) {
        bool ok_host = false;
        bool moved_child_unit = false;
        if (prop_index == -1 && unit_index > 0) {
            std::string trimmed = value_utf8;
            while (!trimmed.empty() && (trimmed.front() == ' ' || trimmed.front() == '\t')) trimmed.erase(trimmed.begin());
            while (!trimmed.empty() && (trimmed.back() == ' ' || trimmed.back() == '\t')) trimmed.pop_back();
            bool dup = false;
            for (size_t k = 0; k < form->units.size(); ++k) {
                if (k != unit_index && form->units[k].name == trimmed) { dup = true; break; }
            }
            if (!trimmed.empty() && !dup) {
                u.name = trimmed;
                ok_host = true;
            }
        } else if ((prop_index == 0 || prop_index == 1) && unit_index > 0) {
            int32_t v = 0;
            if (parse_strict_int32(value_utf8, v)) {
                ensure_descendants_parented(*form, {static_cast<size_t>(unit_index)});
                if (prop_index == 0) u.left = v;
                else u.top = v;
                if (u.hwnd && ::IsWindow(u.hwnd)) {
                    move_child_in_logical_parent(u.hwnd, find_logical_parent_hwnd(*form, u),
                                                 u.left, u.top,
                                                 std::max<int32_t>(1, u.width),
                                                 std::max<int32_t>(1, u.height), TRUE);
                }
                moved_child_unit = true;
                ok_host = true;
            }
        } else if (prop_index == 2 || prop_index == 3) {
            int32_t v = 0;
            if (parse_strict_int32(value_utf8, v)) {
                if (unit_index == 0) {
                    if (prop_index == 2) { u.width = std::max<int32_t>(120, v); form->width = u.width; }
                    else { u.height = std::max<int32_t>(100, v); form->height = u.height; }
                    if (form->host_hwnd && ::IsWindow(form->host_hwnd)) {
                        const POINT host_pos = compute_offscreen_host_pos(form->width, form->height);
                        ::MoveWindow(form->host_hwnd, host_pos.x, host_pos.y, form->width, form->height, TRUE);
                    }
                    if (u.hwnd && ::IsWindow(u.hwnd)) {
                        ::MoveWindow(u.hwnd, 0, 0, form->width, form->height, TRUE);
                    }
                } else {
                    ensure_descendants_parented(*form, {static_cast<size_t>(unit_index)});
                    if (prop_index == 2) u.width = std::max<int32_t>(1, v);
                    else u.height = std::max<int32_t>(1, v);
                    if (u.hwnd && ::IsWindow(u.hwnd)) {
                        move_child_in_logical_parent(u.hwnd, find_logical_parent_hwnd(*form, u),
                                                     u.left, u.top, u.width, u.height, TRUE);
                    }
                    moved_child_unit = true;
                }
                ok_host = true;
            }
        } else if (prop_index == 4) {
            u.tag = value_utf8;
            ok_host = true;
        } else if (prop_index == 5) {
            bool b = true;
            if (parse_strict_bool(value_utf8, b)) {
                u.visible = b;
                ok_host = true;
            }
        } else if (prop_index == 6) {
            bool b = false;
            if (parse_strict_bool(value_utf8, b)) {
                u.disabled = b;
                ok_host = true;
            }
        } else if (prop_index == 7) {
            int32_t cid = -1;
            if (easycore_ide::fne_codec::find_cursor_id_by_name(value_utf8, cid) && cid >= 0) {
                u.cursor_data = easycore_ide::fne_codec::cursor_bytes_from_id(static_cast<uint32_t>(cid));
                ok_host = true;
            } else if (parse_strict_int32(value_utf8, cid) && cid >= 0) {
                u.cursor_data = easycore_ide::fne_codec::cursor_bytes_from_id(static_cast<uint32_t>(cid));
                ok_host = true;
            }
        }
        if (!ok_host) {
            ctx.err(-3, "宿主公共属性不可写或数值/名称无效");
            return;
        }
        if (moved_child_unit) {
            notify_moved_units_and_refresh(*form, {static_cast<size_t>(unit_index)});
        } else if (form->units.front().hwnd && ::IsWindow(form->units.front().hwnd)) {
            ::InvalidateRect(form->units.front().hwnd, nullptr, TRUE);
        }
        reposition_docked_children(*form);
        pump_messages_brief();
        sync_child_rects_from_hwnds(*form);
        ctx.rep.b(false);
        ctx.rep.str("");
        write_live_units(ctx.rep, *form);
        ctx.ok();
        return;
    }
    const abi::lib_data_type_info* dt = core_type_for(u.data_type);
    if (!dt || !dt->m_pPropertyBegin || prop_index >= dt->m_nPropertyCount) {
        ctx.err(-2, "属性索引越界");
        return;
    }
    const auto& p = dt->m_pPropertyBegin[prop_index];
    const bool allow_cannot_init = is_tab_cur_prop(dt, prop_index);
    if (abi::HasFlag(p.m_wState, abi::PropertyState::ReadOnly) ||
        (abi::HasFlag(p.m_wState, abi::PropertyState::CannotInit) && !allow_cannot_init) ||
        abi::HasFlag(p.m_wState, abi::PropertyState::Hidden) ||
        !is_property_kind_editable(p.m_shtType)) {
        ctx.err(-3, "属性不可写");
        return;
    }
    auto set_fn = u.hunit ? abi::GetInterface<abi::pfn_notify_property_changed_t>(
                                dt, abi::InterfaceId::NotifyPropertyChanged) : nullptr;
    if (!set_fn) {
        ctx.err(-4, "缺少 ITF_NOTIFY_PROPERTY_CHANGED");
        return;
    }
    const abi::lang unit_lang = lang_for_data_type(u.data_type);
    abi::unit_property_value val{};
    std::string encoded;
    std::vector<uint8_t> font_blob;
    bool valid = true;
    switch (p.m_shtType) {
        case abi::PropertyKind::Bool: {
            bool b = false;
            valid = parse_strict_bool(value_utf8, b);
            val.m_bool = b ? 1 : 0;
            break;
        }
        case abi::PropertyKind::Int: {
            int32_t n = 0;
            valid = parse_strict_int32(value_utf8, n);
            val.m_int = n;
            break;
        }
        case abi::PropertyKind::Double: {
            double d = 0.0;
            valid = parse_strict_double(value_utf8, d);
            val.m_double = d;
            break;
        }
        case abi::PropertyKind::DateTime: {
            double ole = 0.0;
            valid = easycore_ide::fne_codec::parse_ole_date_utf8(value_utf8, ole);
            val.m_dtDateTime = ole;
            break;
        }
        case abi::PropertyKind::FileName: {
            encoded = encode_lib_str(value_utf8, unit_lang);
            val.m_szFileName = encoded.data();
            break;
        }
        case abi::PropertyKind::Font: {
            easycore_ide::fne_codec::UnitFontSpec fs{};
            valid = easycore_ide::fne_codec::decode_unit_font_spec(value_utf8, fs);
            if (valid) {
                font_blob = encode_logfont_bytes(fs, unit_lang);
                val.m_data.m_pData = font_blob.empty() ? nullptr : font_blob.data();
                val.m_data.m_nDataSize = static_cast<int32_t>(font_blob.size());
            }
            break;
        }
        case abi::PropertyKind::PickInt: {
            std::vector<std::string> ch; std::vector<int32_t> cv;
            parse_pick_options(p.m_shtType, p.m_szzPickStr, unit_lang, ch, cv);
            bool matched = false;
            for (size_t k = 0; k < ch.size(); ++k) {
                if (ch[k] == value_utf8) { val.m_int = static_cast<int32_t>(k); matched = true; break; }
            }
            if (!matched) {
                int32_t n = 0;
                valid = parse_strict_int32(value_utf8, n) && (ch.empty() || (n >= 0 && static_cast<size_t>(n) < ch.size()));
                val.m_int = n;
            }
            break;
        }
        case abi::PropertyKind::PickSpecInt: {
            std::vector<std::string> ch; std::vector<int32_t> cv;
            parse_pick_options(p.m_shtType, p.m_szzPickStr, unit_lang, ch, cv);
            bool matched = false;
            for (size_t k = 0; k < ch.size() && k < cv.size(); ++k) {
                if (ch[k] == value_utf8) { val.m_int = cv[k]; matched = true; break; }
            }
            if (!matched) {
                int32_t n = 0;
                valid = parse_strict_int32(value_utf8, n) &&
                        (cv.empty() || std::find(cv.begin(), cv.end(), n) != cv.end());
                val.m_int = n;
            }
            break;
        }
        case abi::PropertyKind::Color:
        case abi::PropertyKind::ColorTrans:
        case abi::PropertyKind::ColorBack: {
            const bool allow_def = (p.m_shtType != abi::PropertyKind::Color);
            if (color_argb == kPropColorDefault || value_utf8 == "默认底色" || value_utf8 == "透明色") {
                valid = allow_def;
                val.m_clr = kWin32ClrDefault;
            } else if (color_argb != kPropColorUnset) {
                val.m_clr = colorref_from_rgb(color_argb & 0x00FFFFFFu);
            } else {
                uint32_t rgb = 0;
                valid = parse_hex_rgb(value_utf8, rgb);
                val.m_clr = colorref_from_rgb(rgb);
            }
            break;
        }
        case abi::PropertyKind::Cursor: {
            int32_t cid = -1;
            if ((easycore_ide::fne_codec::find_cursor_id_by_name(value_utf8, cid) && cid >= 0) ||
                (parse_strict_int32(value_utf8, cid) && cid >= 0)) {
                font_blob = easycore_ide::fne_codec::cursor_bytes_from_id(static_cast<uint32_t>(cid));
                val.m_data.m_pData = font_blob.data();
                val.m_data.m_nDataSize = static_cast<int32_t>(font_blob.size());
            } else {
                valid = false;
            }
            break;
        }
        default:
            encoded = encode_lib_str(value_utf8, unit_lang);
            val.m_szText = encoded.data();
            break;
    }
    if (!valid) {
        ctx.err(-5, "属性值格式不合法");
        return;
    }
    char* tip_raw = nullptr;
    abi::bool_t need_recreate = 0;
    DWORD set_exc = 0;
    if (!seh_set_property_data(set_fn, u.hunit, prop_index - kHostPublicPropCount, &val,
                               &tip_raw, &need_recreate, &set_exc)) {
        ctx.err(-6, "支持库属性修改接口发生异常");
        return;
    }
    std::string tip_utf8 = (tip_raw && seh_touch_cstr(tip_raw)) ? decode_lib_str(tip_raw, unit_lang) : std::string{};
    bool recreated = false;
    if (need_recreate != 0 && unit_index > 0) {
        recreated = recreate_live_unit(*form, unit_index);
    } else {
        if (is_tab_unit_type(u.data_type)) {
            sync_tab_children_visibility(*form);
        }
        if (u.hwnd && ::IsWindow(u.hwnd)) {
            ::InvalidateRect(u.hwnd, nullptr, TRUE);
            ::UpdateWindow(u.hwnd);
        }
    }
    if (form->units.front().hwnd && ::IsWindow(form->units.front().hwnd)) {
        ::InvalidateRect(form->units.front().hwnd, nullptr, TRUE);
    }
    reposition_docked_children(*form);
    pump_messages_brief();
    enforce_form_children_parenting(*form, true);
    sync_child_rects_from_hwnds(*form);
    ctx.rep.b(recreated);
    ctx.rep.str(tip_utf8);
    write_live_units(ctx.rep, *form);
    ctx.ok();
}

void handle_set_property_blob(RpcContext& ctx) {
    const uint32_t form_id = ctx.rd.u32();
    const uint32_t unit_index = ctx.rd.u32();
    const int32_t prop_index = ctx.rd.i32();
    const std::vector<uint8_t> blob = ctx.rd.blob();
    LiveForm* form = ctx.state.find_form(form_id);
    if (!ctx.rd.ok() || !form || unit_index >= form->units.size() || prop_index < 0) {
        ctx.err(-1, "二进制属性参数无效");
        return;
    }
    auto& u = form->units[unit_index];
    if (prop_index == 7) {
        u.cursor_data = blob.empty() ? std::vector<uint8_t>(4u, 0u) : blob;
        ctx.rep.b(false);
        ctx.rep.str("");
        ctx.ok();
        return;
    }
    const abi::lib_data_type_info* dt = core_type_for(u.data_type);
    if (!dt || !dt->m_pPropertyBegin || prop_index < kHostPublicPropCount || prop_index >= dt->m_nPropertyCount) {
        ctx.err(-2, "二进制属性索引越界");
        return;
    }
    const auto& p = dt->m_pPropertyBegin[prop_index];
    if (abi::HasFlag(p.m_wState, abi::PropertyState::ReadOnly) ||
        abi::HasFlag(p.m_wState, abi::PropertyState::CannotInit) ||
        abi::HasFlag(p.m_wState, abi::PropertyState::Hidden) ||
        !is_property_kind_blob_editable(p.m_shtType)) {
        ctx.err(-3, "该属性不支持二进制数据写回");
        return;
    }
    auto set_fn = u.hunit ? abi::GetInterface<abi::pfn_notify_property_changed_t>(
                                dt, abi::InterfaceId::NotifyPropertyChanged) : nullptr;
    if (!set_fn) {
        ctx.err(-4, "缺少 ITF_NOTIFY_PROPERTY_CHANGED");
        return;
    }
    const abi::lang unit_lang = lang_for_data_type(u.data_type);
    abi::unit_property_value val{};
    val.m_data.m_pData = blob.empty() ? nullptr : const_cast<abi::byte_t*>(blob.data());
    val.m_data.m_nDataSize = static_cast<int32_t>(blob.size());
    char* tip_raw = nullptr;
    abi::bool_t need_recreate = 0;
    DWORD set_exc = 0;
    if (!seh_set_property_data(set_fn, u.hunit, prop_index - kHostPublicPropCount, &val,
                               &tip_raw, &need_recreate, &set_exc)) {
        ctx.err(-6, "支持库属性修改接口发生异常");
        return;
    }
    std::string tip_utf8 = (tip_raw && seh_touch_cstr(tip_raw)) ? decode_lib_str(tip_raw, unit_lang) : std::string{};
    bool recreated = false;
    if (need_recreate != 0 && unit_index > 0) {
        recreated = recreate_live_unit(*form, unit_index);
    } else if (u.hwnd && ::IsWindow(u.hwnd)) {
        ::InvalidateRect(u.hwnd, nullptr, TRUE);
        ::UpdateWindow(u.hwnd);
    }
    if (form->units.front().hwnd && ::IsWindow(form->units.front().hwnd)) {
        ::InvalidateRect(form->units.front().hwnd, nullptr, TRUE);
    }
    reposition_docked_children(*form);
    pump_messages_brief();
    enforce_form_children_parenting(*form, true);
    sync_child_rects_from_hwnds(*form);
    ctx.rep.b(recreated);
    ctx.rep.str(tip_utf8);
    write_live_units(ctx.rep, *form);
    ctx.ok();
}

void handle_convert_unit_properties(RpcContext& ctx) {
    const uint32_t data_type = ctx.rd.u32();
    const bool to_gbk = ctx.rd.b();
    std::vector<uint8_t> props = ctx.rd.blob();
    if (!ctx.rd.ok()) {
        ctx.err(-1, "属性转码请求无效");
        return;
    }
    bool converted = false;
    const CoreSlot* lib = lib_for_data_type(data_type);
    const abi::lib_data_type_info* dt = core_type_for(data_type);
    if (lib && lib->module && lib->info && lib->info->m_pDataType && dt &&
        lib->language == abi::lang::utf8 && !props.empty() &&
        props.size() <= static_cast<size_t>(INT32_MAX) &&
        seh_get_interface<abi::pfn_lang_cnv_t>(dt, abi::InterfaceId::LangCnv)) {
        auto fn = reinterpret_cast<PfnWin32ConvertDesignProperties>(
            ::GetProcAddress(lib->module, "win32_ConvertDesignProperties"));
        if (fn) {
            const int32_t type_idx = static_cast<int32_t>(dt - lib->info->m_pDataType);
            int32_t len = static_cast<int32_t>(props.size());
            HGLOBAL hg = seh_convert_design_properties(
                fn, type_idx, props.data(), &len, to_gbk ? 1 : 0);
            if (hg) {
                const SIZE_T gsz = ::GlobalSize(hg);
                if (void* ptr = ::GlobalLock(hg)) {
                    if (len > 0 && static_cast<SIZE_T>(len) <= gsz) {
                        props.assign(
                            static_cast<const uint8_t*>(ptr),
                            static_cast<const uint8_t*>(ptr) + static_cast<size_t>(len));
                        converted = true;
                    }
                    ::GlobalUnlock(hg);
                }
                ::GlobalFree(hg);
            }
        }
    }
    ctx.rep.b(converted);
    ctx.rep.blob(props.data(), props.size());
    ctx.ok();
}

} // namespace easycore_ide::fne_host
