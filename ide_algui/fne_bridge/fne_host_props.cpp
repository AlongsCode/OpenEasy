// 独立沙盒宿主：属性解析/编解码、属性读写 RPC、窗体快照与 DSL 导出、设计属性编码转换

#include "fne_host_internal.hpp"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace easycore_ide::fne_host {

using easycore_ide::fne_codec::decode_logfont_bytes;
using easycore_ide::fne_codec::encode_logfont_bytes;

std::string file_name_from_utf8(std::string_view path_utf8) {
    const size_t pos = path_utf8.find_last_of("/\\");
    return std::string(pos == std::string_view::npos ? path_utf8 : path_utf8.substr(pos + 1));
}

std::wstring utf8_to_wide(std::string_view s) {
    return easycore_ide::fne_codec::utf8_to_wide_explicit(s);
}

std::string wide_to_utf8(std::wstring_view w) {
    if (w.empty()) return {};
    const int n = ::WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(static_cast<size_t>(n), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::string decode_lib_str(const char* raw, abi::lang lang_val) {
    return easycore_ide::fne_codec::decode_lib_str(raw, lang_val);
}

std::string encode_lib_str(std::string_view utf8, abi::lang lang_val) {
    return easycore_ide::fne_codec::encode_lib_str(utf8, lang_val);
}

uint32_t rgb_from_colorref(uint32_t clr) noexcept {
    if (clr == kWin32ClrDefault) return kPropColorDefault;
    const uint32_t r = clr & 0xFFu;
    const uint32_t g = (clr >> 8) & 0xFFu;
    const uint32_t b = (clr >> 16) & 0xFFu;
    return (r << 16) | (g << 8) | b;
}

uint32_t colorref_from_rgb(uint32_t rgb) noexcept {
    const uint32_t r = (rgb >> 16) & 0xFFu;
    const uint32_t g = (rgb >> 8) & 0xFFu;
    const uint32_t b = rgb & 0xFFu;
    return (b << 16) | (g << 8) | r;
}

bool parse_strict_int32(const std::string& s, int32_t& out) noexcept {
    if (s.empty()) return false;
    char* endp = nullptr;
    errno = 0;
    const long v = std::strtol(s.c_str(), &endp, 10);
    if (errno != 0 || endp == s.c_str()) return false;
    while (*endp == ' ' || *endp == '\t') ++endp;
    if (*endp != '\0') return false;
    out = static_cast<int32_t>(v);
    return true;
}

bool parse_strict_double(const std::string& s, double& out) noexcept {
    if (s.empty()) return false;
    char* endp = nullptr;
    errno = 0;
    const double v = std::strtod(s.c_str(), &endp);
    if (errno != 0 || endp == s.c_str() || !std::isfinite(v)) return false;
    while (*endp == ' ' || *endp == '\t') ++endp;
    if (*endp != '\0') return false;
    out = v;
    return true;
}

bool parse_strict_bool(const std::string& s, bool& out) noexcept {
    if (s == "真" || s == "1" || s == "true" || s == "TRUE" || s == "True") { out = true; return true; }
    if (s == "假" || s == "0" || s == "false" || s == "FALSE" || s == "False") { out = false; return true; }
    return false;
}

bool parse_hex_rgb(const std::string& s, uint32_t& out_rgb) noexcept {
    if (s.size() == 7 && s[0] == '#') {
        char* endp = nullptr;
        const unsigned long v = std::strtoul(s.c_str() + 1, &endp, 16);
        if (endp == s.c_str() + 7) {
            out_rgb = static_cast<uint32_t>(v & 0x00FFFFFFu);
            return true;
        }
    }
    return false;
}

bool is_property_kind_editable(abi::PropertyKind kind) noexcept {
    switch (kind) {
        case abi::PropertyKind::Bool:
        case abi::PropertyKind::Int:
        case abi::PropertyKind::Double:
        case abi::PropertyKind::DateTime:
        case abi::PropertyKind::PickInt:
        case abi::PropertyKind::PickSpecInt:
        case abi::PropertyKind::PickText:
        case abi::PropertyKind::EditPickText:
        case abi::PropertyKind::Cursor:
        case abi::PropertyKind::Font:
        case abi::PropertyKind::Color:
        case abi::PropertyKind::ColorTrans:
        case abi::PropertyKind::FileName:
        case abi::PropertyKind::ColorBack:
            return true;
        default:
            return abi::IsUnitTextProperty(kind);
    }
}

bool is_property_kind_blob_editable(abi::PropertyKind kind) noexcept {
    switch (kind) {
        case abi::PropertyKind::Pic:
        case abi::PropertyKind::Icon:
        case abi::PropertyKind::Cursor:
        case abi::PropertyKind::Music:
        case abi::PropertyKind::Font:
        case abi::PropertyKind::ImageList:
            return true;
        default:
            return false;
    }
}

std::string unimplemented_kind_label(abi::PropertyKind kind) {
    switch (kind) {
        case abi::PropertyKind::DateTime:  return "(未实现: 日期时间)";
        case abi::PropertyKind::Pic:       return "(未实现: 图片)";
        case abi::PropertyKind::Icon:      return "(未实现: 图标)";
        case abi::PropertyKind::Cursor:    return "(未实现: 鼠标指针)";
        case abi::PropertyKind::Music:     return "(未实现: 音乐)";
        case abi::PropertyKind::Font:      return "(未实现: 字体)";
        case abi::PropertyKind::FileName:  return "(未实现: 文件名)";
        case abi::PropertyKind::ImageList: return "(未实现: 图片组)";
        default:                           return "(只读)";
    }
}

void parse_pick_options(abi::PropertyKind kind, const char* szz, abi::lang lang_val,
                        std::vector<std::string>& choices, std::vector<int32_t>& choice_values) {
    choices.clear();
    choice_values.clear();
    if (!szz || !*szz) return;
    if (kind == abi::PropertyKind::PickSpecInt) {
        const char* p = szz;
        while (*p) {
            const char* val_s = p;
            p += std::strlen(p) + 1;
            if (!*p) break;
            const char* label_s = p;
            p += std::strlen(p) + 1;
            int32_t parsed_val = 0;
            if (parse_strict_int32(val_s, parsed_val)) {
                choice_values.push_back(parsed_val);
                choices.push_back(decode_lib_str(label_s, lang_val));
            }
        }
    } else if (kind == abi::PropertyKind::PickInt) {
        const char* p = szz;
        int32_t idx = 0;
        while (*p) {
            choices.push_back(decode_lib_str(p, lang_val));
            choice_values.push_back(idx++);
            p += std::strlen(p) + 1;
        }
    } else if (kind == abi::PropertyKind::PickText || kind == abi::PropertyKind::EditPickText) {
        const char* p = szz;
        while (*p) {
            choices.push_back(decode_lib_str(p, lang_val));
            p += std::strlen(p) + 1;
        }
    }
}

void write_unit_properties_wire(const LiveForm& form, uint32_t unit_index, fb::WireWriter& rep,
                                std::unordered_map<const abi::lib_data_type_info*, bool>* probe_cache) {
    const auto& u = form.units[unit_index];
    const abi::lib_data_type_info* dt = core_type_for(u.data_type);
    bool table_ok = false;
    if (dt) {
        if (probe_cache) {
            auto it = probe_cache->find(dt);
            if (it != probe_cache->end()) {
                table_ok = it->second;
            } else {
                table_ok = seh_probe_property_table(dt);
                probe_cache->emplace(dt, table_ok);
            }
        } else {
            table_ok = seh_probe_property_table(dt);
        }
    }
    const bool placeholder_mode = (u.is_placeholder || !dt || !table_ok ||
                                   !dt->m_pPropertyBegin || dt->m_nPropertyCount <= 0);
    auto get_prop = (!placeholder_mode && dt)
        ? seh_get_interface<abi::pfn_get_property_data_t>(dt, abi::InterfaceId::GetPropertyData)
        : nullptr;
    struct PropOut {
        int32_t index;
        int16_t kind;
        uint16_t state;
        std::string name, desc, val, extra;
        uint32_t color_argb = kPropColorDefault;
        std::vector<std::string> choices;
        std::vector<int32_t> choice_vals;
        bool is_cust = false, is_ro = false;
    };
    const abi::lang unit_lang = lang_for_data_type(u.data_type);
    std::vector<PropOut> items;
    // 原版 e.exe / MFC 属性表第 0 行恒为合成宿主行「名称」(index = -1)，其后才是 m_pPropertyBegin[0..7] (左边/顶边/宽度/高度/标记/可视/禁止/鼠标指针)
    {
        PropOut name_item{};
        name_item.index = -1;
        name_item.kind = static_cast<int16_t>(abi::PropertyKind::Text);
        name_item.state = 0;
        name_item.name = "名称";
        name_item.desc = "窗口或组件在代码中的唯一标识名称。";
        name_item.val = u.name;
        name_item.is_ro = (unit_index == 0);
        items.push_back(std::move(name_item));
    }
    if (placeholder_mode) {
        const char* host_names[8] = {"左边", "顶边", "宽度", "高度", "标记", "可视", "禁止", "鼠标指针"};
        const int16_t host_kinds[8] = {
            static_cast<int16_t>(abi::PropertyKind::Int),
            static_cast<int16_t>(abi::PropertyKind::Int),
            static_cast<int16_t>(abi::PropertyKind::Int),
            static_cast<int16_t>(abi::PropertyKind::Int),
            static_cast<int16_t>(abi::PropertyKind::Text),
            static_cast<int16_t>(abi::PropertyKind::Bool),
            static_cast<int16_t>(abi::PropertyKind::Bool),
            static_cast<int16_t>(abi::PropertyKind::Cursor),
        };
        for (int32_t i = 0; i < 8; ++i) {
            PropOut item{};
            item.index = i;
            item.kind = host_kinds[i];
            item.name = host_names[i];
            item.desc = "该组件所在支持库未能载入，当前仅保留基础几何与原始属性数据。";
            item.is_ro = false;
            if (i == 0) item.val = std::to_string(u.left);
            else if (i == 1) item.val = std::to_string(u.top);
            else if (i == 2) item.val = std::to_string(u.width);
            else if (i == 3) item.val = std::to_string(u.height);
            else if (i == 4) item.val = u.tag;
            else if (i == 5) item.val = u.visible ? "真" : "假";
            else if (i == 6) item.val = u.disabled ? "真" : "假";
            else if (i == 7) {
                for (const auto& ce : easycore_ide::fne_codec::kPropertyCursors) {
                    item.choices.emplace_back(ce.name);
                    item.choice_vals.push_back(ce.id);
                }
                item.val = easycore_ide::fne_codec::cursor_display_from_bytes(u.cursor_data);
                item.extra = std::to_string(u.cursor_data.size());
            }
            items.push_back(std::move(item));
        }
        PropOut status_item{};
        status_item.index = 8;
        status_item.kind = static_cast<int16_t>(abi::PropertyKind::Text);
        status_item.name = "载入状态";
        status_item.desc = "组件所在支持库缺失或载入失败，原有扩展属性字节已完整保留，不会在保存时丢失。";
        status_item.val = "因所在支持库载入出错而无法创建";
        status_item.is_ro = true;
        items.push_back(std::move(status_item));
    }
    for (int32_t i = 0; !placeholder_mode && i < dt->m_nPropertyCount; ++i) {
        const auto& p = dt->m_pPropertyBegin[i];
        if (abi::HasFlag(p.m_wState, abi::PropertyState::Hidden)) continue;
        PropOut item{};
        item.index = i;
        item.kind = static_cast<int16_t>(p.m_shtType);
        item.state = abi::Raw(p.m_wState);
        item.name = decode_lib_str(p.m_szName, unit_lang);
        item.desc = decode_lib_str(p.m_szExplain, unit_lang);
        item.is_cust = (p.m_shtType == abi::PropertyKind::Customize);
        const bool allow_cannot_init = is_tab_cur_prop(dt, i);
        const bool design_ro = abi::HasFlag(p.m_wState, abi::PropertyState::ReadOnly) ||
                               (abi::HasFlag(p.m_wState, abi::PropertyState::CannotInit) && !allow_cannot_init);
        const bool can_edit_kind = item.is_cust || is_property_kind_editable(p.m_shtType) ||
                                   is_property_kind_blob_editable(p.m_shtType);
        item.is_ro = design_ro || !can_edit_kind;
        parse_pick_options(p.m_shtType, p.m_szzPickStr, unit_lang, item.choices, item.choice_vals);

        if (i < kHostPublicPropCount) {
            const bool editable_host_prop =
                ((i == 0 || i == 1) && unit_index > 0) ||
                (i >= 2 && i <= 7);
            item.is_ro = !editable_host_prop;
            if (i == 0) item.val = std::to_string(u.left);
            else if (i == 1) item.val = std::to_string(u.top);
            else if (i == 2) item.val = std::to_string(u.width);
            else if (i == 3) item.val = std::to_string(u.height);
            else if (i == 4) item.val = u.tag;
            else if (i == 5) item.val = u.visible ? "真" : "假";
            else if (i == 6) item.val = u.disabled ? "真" : "假";
            else if (i == 7) {
                item.choices.clear();
                item.choice_vals.clear();
                for (const auto& ce : easycore_ide::fne_codec::kPropertyCursors) {
                    item.choices.emplace_back(ce.name);
                    item.choice_vals.push_back(ce.id);
                }
                item.val = easycore_ide::fne_codec::cursor_display_from_bytes(u.cursor_data);
                item.extra = std::to_string(u.cursor_data.size());
            }
        } else if (get_prop && u.hunit) {
            if (!can_edit_kind) {
                item.val = unimplemented_kind_label(p.m_shtType);
            } else {
                abi::unit_property_value val{};
                DWORD exc_code = 0;
                if (seh_get_property_data(get_prop, u.hunit, i - kHostPublicPropCount, &val, &exc_code)) {
                    switch (p.m_shtType) {
                        case abi::PropertyKind::Bool:
                            item.val = val.m_bool ? "真" : "假";
                            break;
                        case abi::PropertyKind::Int:
                            item.val = std::to_string(val.m_int);
                            break;
                        case abi::PropertyKind::Double: {
                            char buf[64]{};
                            std::snprintf(buf, sizeof(buf), "%.12g", val.m_double);
                            item.val = buf;
                            break;
                        }
                        case abi::PropertyKind::DateTime:
                            item.val = easycore_ide::fne_codec::format_ole_date_utf8(val.m_dtDateTime);
                            break;
                        case abi::PropertyKind::FileName:
                            if (seh_touch_cstr(val.m_szFileName))
                                item.val = decode_lib_str(val.m_szFileName, unit_lang);
                            break;
                        case abi::PropertyKind::Font: {
                            easycore_ide::fne_codec::UnitFontSpec fs{};
                            const bool data_ok = val.m_data.m_pData && val.m_data.m_nDataSize > 0 &&
                                seh_touch_bytes(val.m_data.m_pData, static_cast<size_t>(val.m_data.m_nDataSize));
                            if (data_ok && decode_logfont_bytes(val.m_data.m_pData, val.m_data.m_nDataSize, unit_lang, fs)) {
                                item.val = easycore_ide::fne_codec::format_unit_font_display(fs);
                                item.extra = easycore_ide::fne_codec::encode_unit_font_spec(fs);
                            } else {
                                item.val = "(默认字体)";
                                item.extra = "__DEFAULT__";
                            }
                            break;
                        }
                        case abi::PropertyKind::Pic:
                        case abi::PropertyKind::Icon:
                        case abi::PropertyKind::Cursor:
                        case abi::PropertyKind::Music:
                        case abi::PropertyKind::ImageList: {
                            const bool data_ok = val.m_data.m_pData && val.m_data.m_nDataSize > 0 &&
                                seh_touch_bytes(val.m_data.m_pData, static_cast<size_t>(val.m_data.m_nDataSize));
                            const size_t nbytes = data_ok ? static_cast<size_t>(val.m_data.m_nDataSize) : 0u;
                            item.val = easycore_ide::fne_codec::format_binary_prop_summary(
                                data_ok ? val.m_data.m_pData : nullptr, nbytes, p.m_shtType);
                            item.extra = std::to_string(nbytes);
                            break;
                        }
                        case abi::PropertyKind::PickInt:
                            if (val.m_int >= 0 && static_cast<size_t>(val.m_int) < item.choices.size())
                                item.val = item.choices[static_cast<size_t>(val.m_int)];
                            else item.val = std::to_string(val.m_int);
                            break;
                        case abi::PropertyKind::PickSpecInt: {
                            bool matched = false;
                            for (size_t k = 0; k < item.choice_vals.size() && k < item.choices.size(); ++k) {
                                if (item.choice_vals[k] == val.m_int) {
                                    item.val = item.choices[k];
                                    matched = true;
                                    break;
                                }
                            }
                            if (!matched) item.val = std::to_string(val.m_int);
                            break;
                        }
                        case abi::PropertyKind::Color:
                        case abi::PropertyKind::ColorTrans:
                        case abi::PropertyKind::ColorBack:
                            item.color_argb = rgb_from_colorref(val.m_clr);
                            if (item.color_argb == kPropColorDefault)
                                item.val = (p.m_shtType == abi::PropertyKind::ColorTrans) ? "透明色" : "默认底色";
                            break;
                        case abi::PropertyKind::Customize:
                            item.val = "(点击 ... 自定义)";
                            break;
                        default:
                            if (abi::IsUnitTextProperty(p.m_shtType)) {
                                if (seh_touch_cstr(val.m_szText))
                                    item.val = decode_lib_str(val.m_szText, unit_lang);
                            } else {
                                item.val = unimplemented_kind_label(p.m_shtType);
                                item.is_ro = true;
                            }
                            break;
                    }
                } else if (exc_code != 0) {
                    item.is_ro = true;
                }
            }
        }
        items.push_back(std::move(item));
    }
    rep.u32(static_cast<uint32_t>(items.size()));
    for (const auto& it : items) {
        rep.i32(it.index);
        rep.u16(static_cast<uint16_t>(it.kind));
        rep.u16(it.state);
        rep.str(it.name);
        rep.str(it.desc);
        rep.str(it.val);
        rep.u32(it.color_argb);
        rep.u32(static_cast<uint32_t>(it.choices.size()));
        for (const auto& ch : it.choices) rep.str(ch);
        rep.u32(static_cast<uint32_t>(it.choice_vals.size()));
        for (int32_t cv : it.choice_vals) rep.i32(cv);
        rep.b(it.is_cust);
        rep.b(it.is_ro);
        rep.str(it.extra);
    }
}

void write_unit_dsl_props_wire(const LiveForm& form, uint32_t unit_index, fb::WireWriter& rep,
                               std::unordered_map<const abi::lib_data_type_info*, bool>& probe_cache) {
    const auto& u = form.units[unit_index];
    const abi::lib_data_type_info* dt = core_type_for(u.data_type);
    bool table_ok = false;
    if (dt) {
        auto it = probe_cache.find(dt);
        if (it != probe_cache.end()) {
            table_ok = it->second;
        } else {
            table_ok = seh_probe_property_table(dt);
            probe_cache.emplace(dt, table_ok);
        }
    }
    if (u.is_placeholder || !u.hunit || !dt || !table_ok ||
        !dt->m_pPropertyBegin || dt->m_nPropertyCount <= kHostPublicPropCount) {
        rep.u32(0u);
        return;
    }
    auto get_prop = seh_get_interface<abi::pfn_get_property_data_t>(dt, abi::InterfaceId::GetPropertyData);
    if (!get_prop) {
        rep.u32(0u);
        return;
    }
    const abi::lang unit_lang = lang_for_data_type(u.data_type);
    std::vector<std::pair<std::string, std::string>> dsl_props;
    for (int32_t i = kHostPublicPropCount; i < dt->m_nPropertyCount; ++i) {
        const auto& p = dt->m_pPropertyBegin[i];
        if (abi::HasFlag(p.m_wState, abi::PropertyState::Hidden) ||
            abi::HasFlag(p.m_wState, abi::PropertyState::ReadOnly) ||
            abi::HasFlag(p.m_wState, abi::PropertyState::CannotInit)) {
            continue;
        }
        const auto kind = p.m_shtType;
        if (kind != abi::PropertyKind::Text &&
            kind != abi::PropertyKind::EditPickText &&
            kind != abi::PropertyKind::Bool &&
            kind != abi::PropertyKind::PickInt &&
            kind != abi::PropertyKind::PickText) {
            continue;
        }
        std::string name = decode_lib_str(p.m_szName, unit_lang);
        if (kind == abi::PropertyKind::Bool) {
            if (name != "是否允许多行" && name != "选中" && name != "默认按钮" &&
                name != "文件必须存在" && name != "文件覆盖提示" &&
                name != "最大化按钮" && name != "最小化按钮") {
                continue;
            }
        } else if (kind == abi::PropertyKind::PickInt || kind == abi::PropertyKind::PickText) {
            if (name != "边框" && name != "位置" && name != "滚动条" &&
                name != "对齐方式" && name != "输入方式" && name != "类型") {
                continue;
            }
        }
        abi::unit_property_value val{};
        DWORD exc_code = 0;
        if (!seh_get_property_data(get_prop, u.hunit, i - kHostPublicPropCount, &val, &exc_code)) {
            continue;
        }
        std::string val_utf8;
        if (kind == abi::PropertyKind::Bool) {
            val_utf8 = val.m_bool ? "真" : "假";
        } else if (kind == abi::PropertyKind::PickInt) {
            std::vector<std::string> choices;
            std::vector<int32_t> choice_vals;
            parse_pick_options(kind, p.m_szzPickStr, unit_lang, choices, choice_vals);
            if (val.m_int >= 0 && static_cast<size_t>(val.m_int) < choices.size())
                val_utf8 = std::move(choices[static_cast<size_t>(val.m_int)]);
            else
                val_utf8 = std::to_string(val.m_int);
        } else if (abi::IsUnitTextProperty(kind)) {
            if (seh_touch_cstr(val.m_szText)) {
                val_utf8 = decode_lib_str(val.m_szText, unit_lang);
            }
        }
        if (!val_utf8.empty()) {
            dsl_props.emplace_back(std::move(name), std::move(val_utf8));
        }
    }
    rep.u32(static_cast<uint32_t>(dsl_props.size()));
    for (const auto& kv : dsl_props) {
        rep.str(kv.first);
        rep.str(kv.second);
    }
}

void handle_export_snapshot(RpcContext& ctx) {
    const uint32_t form_id = ctx.rd.u32();
    LiveForm* form = ctx.state.find_form(form_id);
    if (!ctx.rd.ok() || !form || form->units.empty()) {
        ctx.err(-1, "设计窗体不存在");
        return;
    }
    sync_child_rects_from_hwnds(*form);
    ctx.rep.u32(static_cast<uint32_t>(form->units.size()));
    for (const auto& u : form->units) {
        ctx.rep.u32(u.id);
        ctx.rep.u32(u.data_type);
        ctx.rep.u32(u.parent_id);
        ctx.rep.str(u.name);
        ctx.rep.i32(u.left);
        ctx.rep.i32(u.top);
        ctx.rep.i32(u.width);
        ctx.rep.i32(u.height);
        std::vector<uint8_t> blob;
        if (u.is_placeholder || (!u.hunit && !u.raw_props.empty())) {
            blob = u.raw_props;
        } else {
            const abi::lib_data_type_info* dt = core_type_for(u.data_type);
            auto get_all_fn = seh_get_interface<abi::pfn_get_all_property_data_t>(
                dt, abi::InterfaceId::GetAllPropertyData);
            if (get_all_fn && u.hunit) {
                HGLOBAL hg = seh_get_all_property_data(get_all_fn, u.hunit);
                if (hg) {
                    const SIZE_T sz = ::GlobalSize(hg);
                    const void* locked = ::GlobalLock(hg);
                    if (locked && sz > 0) {
                        blob.resize(sz);
                        std::memcpy(blob.data(), locked, sz);
                    }
                    if (locked) ::GlobalUnlock(hg);
                    ::GlobalFree(hg);
                } else if (!u.raw_props.empty()) {
                    blob = u.raw_props;
                }
            } else if (!u.raw_props.empty()) {
                blob = u.raw_props;
            }
        }
        ctx.rep.blob(blob.data(), blob.size());
        ctx.rep.str(u.tag);
        ctx.rep.b(u.visible);
        ctx.rep.b(u.disabled);
        ctx.rep.blob(u.cursor_data.data(), u.cursor_data.size());
    }
    const auto ranks = compute_unit_zorder_ranks(*form);
    for (uint32_t r : ranks) ctx.rep.u32(r);
    write_tab_child_ids_trailer(ctx.rep, *form, ranks);
    ctx.ok();
}

void handle_read_properties(RpcContext& ctx) {
    const uint32_t form_id = ctx.rd.u32();
    const uint32_t unit_index = ctx.rd.u32();
    LiveForm* form = ctx.state.find_form(form_id);
    if (!ctx.rd.ok() || !form || unit_index >= form->units.size()) {
        ctx.err(-1, "控件索引越界");
        return;
    }
    write_unit_properties_wire(*form, unit_index, ctx.rep);
    ctx.ok();
}

void handle_read_properties_batch(RpcContext& ctx) {
    const uint32_t form_id = ctx.rd.u32();
    const uint32_t req_count = ctx.rd.u32();
    LiveForm* form = ctx.state.find_form(form_id);
    if (!ctx.rd.ok() || !form || form->units.empty()) {
        ctx.err(-1, "设计窗体不存在");
        return;
    }
    std::vector<uint32_t> indices;
    if (req_count == 0u) {
        indices.resize(form->units.size());
        for (uint32_t i = 0; i < static_cast<uint32_t>(form->units.size()); ++i) {
            indices[i] = i;
        }
    } else {
        if (req_count > 4096u) {
            ctx.err(-2, "批量属性请求数量超限");
            return;
        }
        indices.reserve(req_count);
        bool valid = true;
        for (uint32_t i = 0; i < req_count && ctx.rd.ok(); ++i) {
            const uint32_t uidx = ctx.rd.u32();
            if (uidx >= form->units.size()) {
                valid = false;
                break;
            }
            indices.push_back(uidx);
        }
        if (!ctx.rd.ok() || !valid) {
            ctx.err(-1, "控件索引越界");
            return;
        }
    }
    std::unordered_map<const abi::lib_data_type_info*, bool> probe_cache;
    ctx.rep.u32(static_cast<uint32_t>(indices.size()));
    for (uint32_t uidx : indices) {
        write_unit_properties_wire(*form, uidx, ctx.rep, &probe_cache);
    }
    ctx.ok();
}

void handle_export_dsl_snapshot(RpcContext& ctx) {
    const uint32_t form_id = ctx.rd.u32();
    LiveForm* form = ctx.state.find_form(form_id);
    if (!ctx.rd.ok() || !form || form->units.empty()) {
        ctx.err(-1, "设计窗体不存在");
        return;
    }
    sync_child_rects_from_hwnds(*form);
    std::unordered_map<const abi::lib_data_type_info*, bool> probe_cache;
    ctx.rep.u32(static_cast<uint32_t>(form->units.size()));
    for (uint32_t ui = 0; ui < static_cast<uint32_t>(form->units.size()); ++ui) {
        const auto& u = form->units[ui];
        ctx.rep.u32(u.id);
        ctx.rep.u32(u.data_type);
        ctx.rep.u32(u.parent_id);
        ctx.rep.str(u.name);
        ctx.rep.i32(u.left);
        ctx.rep.i32(u.top);
        ctx.rep.i32(u.width);
        ctx.rep.i32(u.height);
        ctx.rep.str(u.tag);
        ctx.rep.b(u.visible);
        ctx.rep.b(u.disabled);
        write_unit_dsl_props_wire(*form, ui, ctx.rep, probe_cache);
    }
    const auto ranks = compute_unit_zorder_ranks(*form);
    for (uint32_t r : ranks) ctx.rep.u32(r);
    write_tab_child_ids_trailer(ctx.rep, *form, ranks);
    ctx.ok();
}

} // namespace easycore_ide::fne_host
