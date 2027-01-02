#include "ide_app.hpp"
#include "ide_core/ide_text_utils.hpp"
#include "ide_core/ide_lib_hint_table.hpp"
#include "ide_core/ide_user_hint_table.hpp"

namespace easycore_ide {

const DocTabInfo* find_doc_tab_for_editor(const IdeApp& app, alg_widget ed) noexcept {
    if (!ed) return nullptr;
    for (const auto& d : app.doc_list) {
        if (d.editor == ed) return &d;
    }
    return nullptr;
}

const char* read_editor_live_cell_text(const IdeApp& app, alg_widget ed,
                                       int32_t row, int32_t col,
                                       bool require_child_focus) {
    if (!ed || row < 0 || col < 0) return nullptr;
    const char* cur = nullptr;
    if (alg_widget fw = app.window ? alg_window_focused_widget(app.window) : 0) {
        const bool focus_ok = require_child_focus ? (alg_widget_parent(fw) == ed) : (fw != ed);
        if (focus_ok) cur = alg_widget_get_text(fw);
    }
    if (!cur) cur = algui_code_editor_cell_text(ed, row, col);
    return cur;
}

const eobjparse::sections::Assembly* resolve_editor_assembly(IdeApp& app, alg_widget ed) {
    const eobjparse::sections::Assembly* ed_asm = app.active_assembly();
    if (const DocTabInfo* d = find_doc_tab_for_editor(app, ed)) {
        if (app.has_loaded_project && d->asm_index >= 0 &&
            static_cast<size_t>(d->asm_index) < app.project_doc.raw.program.assemblies.size()) {
            ed_asm = &app.project_doc.raw.program.assemblies[static_cast<size_t>(d->asm_index)];
        }
    }
    return ed_asm;
}

void collect_live_extra_sources(const IdeApp& app,
                                alg_widget active_editor,
                                std::vector<std::string>& storage,
                                std::vector<std::string_view>& views) {
    storage.clear();
    views.clear();
    bool has_globals = false, has_consts = false, has_types = false, has_dll = false;
    storage.reserve(app.doc_list.size());
    for (const auto& d : app.doc_list) {
        if (d.kind != DocTabInfo::Kind::Code || !d.editor) continue;
        if (d.key == "code:globals") has_globals = true;
        else if (d.key == "code:constants") has_consts = true;
        else if (d.key == "code:datatypes") has_types = true;
        else if (d.key == "code:dll") has_dll = true;
        if (d.editor == active_editor) continue;
        std::string exported = export_code_editor_source_utf8(d.editor);
        if (!exported.empty()) storage.push_back(std::move(exported));
    }
    for (const auto& s : storage) views.emplace_back(s);
    if (!app.has_loaded_project) {
        if (!has_globals) views.emplace_back(kShowcaseGlobalsCode);
        if (!has_consts)  views.emplace_back(kShowcaseConstantsCode);
        if (!has_types)   views.emplace_back(kShowcaseDataTypesCode);
        if (!has_dll)     views.emplace_back(kShowcaseDllCode);
    }
}

bool prepare_live_completion_scope(IdeApp& app,
                                   alg_widget ed,
                                   int32_t row,
                                   int32_t col,
                                   LiveCompletionScope& out,
                                   bool require_loaded_project,
                                   bool abort_if_suppressed,
                                   bool require_statement_role,
                                   bool force_statement_role) {
    out.assembly = resolve_editor_assembly(app, ed);
    detect_live_editor_context(ed, row, col, app.project_doc.raw, out.assembly, out.ctx);
    if (abort_if_suppressed && out.ctx.suppress_completion) return false;
    if (require_statement_role && out.ctx.role != core::CompletionCellRole::Statement) return false;

    collect_live_extra_sources(app, ed, out.extra_storage, out.extra_views);

    out.req = {};
    out.req.project = (!require_loaded_project || app.has_loaded_project) ? &app.project_doc.raw : nullptr;
    out.req.assembly = out.assembly;
    out.req.handler = out.ctx.handler;
    out.req.sdk = &app.sdk_meta;
    out.req.role = force_statement_role ? core::CompletionCellRole::Statement : out.ctx.role;
    out.req.live_active_source = out.ctx.live_active_source;
    out.req.live_active_sub = out.ctx.live_active_sub;
    out.req.live_extra_sources = out.extra_views;
    out.req.attr_target = out.ctx.attr_target;
    out.req.attr_name = out.ctx.attr_name;
    return true;
}

namespace {

bool is_pinyin_match_kind(core::SymbolMatchKind k) noexcept {
    return k == core::SymbolMatchKind::PinyinInitialsExact ||
           k == core::SymbolMatchKind::PinyinFullExact ||
           k == core::SymbolMatchKind::PinyinMixedExact ||
           k == core::SymbolMatchKind::PinyinInitialsPrefix ||
           k == core::SymbolMatchKind::PinyinSyllablePrefix;
}

bool token_has_explicit_pinyin_prefix(std::string_view draft, size_t replace_start) noexcept {
    if (replace_start < draft.size() && (draft[replace_start] == ';' || draft[replace_start] == ':')) {
        return true;
    }
    if (replace_start > 0 && replace_start <= draft.size() &&
        (draft[replace_start - 1] == ';' || draft[replace_start - 1] == ':')) {
        return true;
    }
    return false;
}

// 微软/自然码双拼解码：将偶数长度纯 ASCII 字母串解码为全拼（供 ime_mode == 1 双拼补全使用）
bool decode_shuangpin_token(std::string_view raw, std::string& out_full_pinyin) {
    out_full_pinyin.clear();
    if (raw.size() < 2u || raw.size() > 24u || (raw.size() % 2u) != 0u) return false;
    for (char ch : raw) {
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z'))) return false;
    }
    auto lower_c = [](char ch) noexcept -> char {
        return (ch >= 'A' && ch <= 'Z') ? static_cast<char>(ch - 'A' + 'a') : ch;
    };
    for (size_t i = 0; i < raw.size(); i += 2u) {
        const char c0 = lower_c(raw[i]);
        const char c1 = lower_c(raw[i + 1u]);
        // 零声母（a/e/o 开头）：自然码/微软双拼规则
        if (c0 == 'a' || c0 == 'e' || c0 == 'o') {
            if (c0 == 'a' && c1 == 'a')      out_full_pinyin += "a";
            else if (c0 == 'a' && c1 == 'i') out_full_pinyin += "ai";
            else if (c0 == 'a' && c1 == 'n') out_full_pinyin += "an";
            else if (c0 == 'a' && c1 == 'h') out_full_pinyin += "ang";
            else if (c0 == 'a' && c1 == 'o') out_full_pinyin += "ao";
            else if (c0 == 'e' && c1 == 'e') out_full_pinyin += "e";
            else if (c0 == 'e' && c1 == 'i') out_full_pinyin += "ei";
            else if (c0 == 'e' && c1 == 'n') out_full_pinyin += "en";
            else if (c0 == 'e' && c1 == 'g') out_full_pinyin += "eng";
            else if (c0 == 'e' && c1 == 'r') out_full_pinyin += "er";
            else if (c0 == 'o' && c1 == 'o') out_full_pinyin += "o";
            else if (c0 == 'o' && c1 == 'u') out_full_pinyin += "ou";
            else return false;
            continue;
        }
        const char* init = nullptr;
        bool is_velar_retro = false; // g/k/h/zh/ch/sh -> k=uai, l=uang, x=ua
        bool is_palatal = false;     // j/q/x/y -> v=u, t=ue
        switch (c0) {
            case 'v': init = "zh"; is_velar_retro = true; break;
            case 'i': init = "ch"; is_velar_retro = true; break;
            case 'u': init = "sh"; is_velar_retro = true; break;
            case 'g': init = "g";  is_velar_retro = true; break;
            case 'k': init = "k";  is_velar_retro = true; break;
            case 'h': init = "h";  is_velar_retro = true; break;
            case 'j': init = "j";  is_palatal = true; break;
            case 'q': init = "q";  is_palatal = true; break;
            case 'x': init = "x";  is_palatal = true; break;
            case 'y': init = "y";  is_palatal = true; break;
            default: break;
        }
        if (init) out_full_pinyin += init;
        else out_full_pinyin.push_back(c0);

        const char* fin = nullptr;
        switch (c1) {
            case 'q': fin = "iu"; break;
            case 'w': fin = "ei"; break;
            case 'e': fin = "e"; break;
            case 'r': fin = "uan"; break;
            case 't': fin = is_palatal ? "ue" : "ve"; break;
            case 'y': fin = "un"; break;
            case 'u': fin = "u"; break;
            case 'i': fin = "i"; break;
            case 'o': fin = "uo"; break;
            case 'p': fin = "ie"; break;
            case 'a': fin = "a"; break;
            case 's': fin = is_palatal ? "iong" : "ong"; break;
            case 'd': fin = "ai"; break;
            case 'f': fin = "en"; break;
            case 'g': fin = "eng"; break;
            case 'h': fin = "ang"; break;
            case 'j': fin = "an"; break;
            case 'k': fin = is_velar_retro ? "uai" : "ing"; break;
            case 'l': fin = is_velar_retro ? "uang" : "iang"; break;
            case 'z': fin = "ou"; break;
            case 'x': fin = is_velar_retro ? "ua" : "ia"; break;
            case 'c': fin = "ao"; break;
            case 'v': fin = (is_palatal || c0 == 'n' || c0 == 'l') ? "u" : "ui"; break;
            case 'b': fin = "in"; break;
            case 'n': fin = "iao"; break;
            case 'm': fin = "ian"; break;
            default: return false;
        }
        out_full_pinyin += fin;
    }
    return !out_full_pinyin.empty() && out_full_pinyin != raw;
}

bool extract_ascii_token_before_caret(std::string_view draft, size_t caret,
                                      size_t& out_start, size_t& out_end) noexcept {
    const size_t end = std::min(caret, draft.size());
    size_t start = end;
    while (start > 0) {
        const char ch = draft[start - 1u];
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z')) {
            --start;
        } else {
            break;
        }
    }
    if (start >= end) return false;
    // 确保前面不是标识符内部（数字/下划线/汉字）
    if (start > 0) {
        const unsigned char prev = static_cast<unsigned char>(draft[start - 1u]);
        if (prev >= 0x80u || (prev >= '0' && prev <= '9') || prev == '_') return false;
    }
    out_start = start;
    out_end = end;
    return true;
}

struct ShuangpinSplice {
    std::string draft;
    size_t      caret_byte = 0;
    size_t      token_start = 0;
    size_t      token_end = 0;
};

bool try_splice_shuangpin_draft(std::string_view draft, size_t caret_byte, ShuangpinSplice& out) {
    size_t ts = 0, te = 0;
    std::string decoded_py;
    if (!extract_ascii_token_before_caret(draft, caret_byte, ts, te) ||
        !decode_shuangpin_token(draft.substr(ts, te - ts), decoded_py)) {
        return false;
    }
    out.draft.assign(draft.substr(0, ts));
    out.draft += decoded_py;
    out.caret_byte = out.draft.size();
    out.draft.append(draft.data() + te, draft.size() - te);
    out.token_start = ts;
    out.token_end = te;
    return true;
}

void refresh_intellisense_items_view(IntelliSenseOverlay& ov, alg_window win, alg_widget ed,
                                     bool force_anchor_fallback) {
    if (ov.items.empty()) {
        ov.hide();
        return;
    }
    if (ov.list) {
        algui::ListView lv(ov.list);
        lv.clear_rows();
        for (const auto& it : ov.items) {
            const char* row_cells[3] = {it.label.c_str(), it.detail.c_str(), it.kind_tag.c_str()};
            lv.add_row(row_cells, 3);
        }
    }
    ov.update_header_text();
    if (ov.box && win && ed) {
        alg_rect caret{};
        if (!algui_code_editor_caret_rect(ed, &caret)) {
            if (!force_anchor_fallback) { ov.hide(); return; }
            const alg_rect eb = alg_widget_get_bounds(ed);
            caret = {eb.x + 120.0f, eb.y + 136.0f, 1.0f, 18.0f};
        }
        const alg_size ws = alg_window_client_size(win);
        const float pw = std::min(560.0f, std::max(360.0f, ws.w - 24.0f));
        const float list_h = std::min(228.0f, static_cast<float>(ov.items.size()) * 25.0f + 4.0f);
        const float ph = 24.0f + list_h + 34.0f + 2.0f;
        const float px = std::clamp(caret.x, 8.0f, std::max(8.0f, ws.w - pw - 10.0f));
        float py = caret.y + caret.h + 4.0f;
        if (py + ph > ws.h - 28.0f) py = std::max(36.0f, caret.y - ph - 4.0f);
        const alg_rect br{px, py, pw, ph};
        if (ov.shadow_bg) {
            const alg_rect sr{px - 18.0f, py - 10.0f, pw + 36.0f, ph + 30.0f};
            alg_widget_set_bounds(ov.shadow_bg, &sr);
        }
        alg_widget_set_bounds(ov.box, &br);
        algui_layout_apply(ov.box);
    }
    ov.selected_index = -1;
    ov.update_footer_for_selection();
}

void show_hover_tip_card(IdeApp& app, alg_widget ed,
                         const core::HoverTipResult& tip,
                         const alg_rect& anchor_rect) {
    const bool first_create = (app.hover_tip.widget == 0);
    app.hover_tip.ensure_created(app.window);
    if (first_create) {
        const float sz = static_cast<float>(std::clamp(app.editor_settings.font_size, 12, 15));
        app.hover_tip.sync_font(sz);
    }
    app.hover_tip.show_at(app.window, ed, tip, anchor_rect, app.light_theme);
}

bool is_bare_callable_statement_span(std::string_view prefix, std::string_view suffix) noexcept {
    if (!core::trim_ascii_sv(suffix).empty()) return false;
    prefix = core::trim_ascii_sv(prefix);
    if (prefix.empty()) return true;
    if (prefix.back() == '.') prefix.remove_suffix(1);
    else if (prefix.ends_with("．")) prefix.remove_suffix(3);
    else return false;
    prefix = core::trim_ascii_sv(prefix);
    if (prefix.empty()) return false;
    int bracket_depth = 0;
    for (size_t i = 0; i < prefix.size(); ++i) {
        const unsigned char ch = static_cast<unsigned char>(prefix[i]);
        if (ch == '[') { ++bracket_depth; continue; }
        if (ch == ']') { if (bracket_depth <= 0) return false; --bracket_depth; continue; }
        if (bracket_depth > 0) {
            if (ch == '"' || ch == '\'') return false;
            continue;
        }
        if (ch == ' ' || ch == '\t' || ch == '.') continue;
        if (ch >= 0x80u) {
            const std::string_view rem = prefix.substr(i);
            if (rem.starts_with("．")) { i += 2; continue; }
            if (rem.starts_with("＝") || rem.starts_with("＋") || rem.starts_with("－") ||
                rem.starts_with("×") || rem.starts_with("÷") || rem.starts_with("＞") ||
                rem.starts_with("＜") || rem.starts_with("≠") || rem.starts_with("≥") ||
                rem.starts_with("≤") || rem.starts_with("≈") || rem.starts_with("（") || rem.starts_with("）") ||
                rem.starts_with("“") || rem.starts_with("”") || rem.starts_with("‘") ||
                rem.starts_with("’") || rem.starts_with("，")) {
                return false;
            }
            continue;
        }
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
            (ch >= '0' && ch <= '9') || ch == '_') {
            continue;
        }
        return false;
    }
    return bracket_depth == 0;
}

void collect_row_diagnostic_banner(IdeApp& app,
                                   const DocTabInfo* ed_tab,
                                   int32_t row,
                                   int32_t& out_sev,
                                   std::string& out_banner) {
    out_sev = -1;
    out_banner.clear();
    if (!ed_tab || app.build_diagnostics.empty()) return;
    for (const auto& d : app.build_diagnostics) {
        if (d.kind != 0 && d.kind != 1) continue;
        if (resolve_diagnostic_editor_row(app, *ed_tab, d) != row) continue;
        if (out_sev < 0 || d.kind < out_sev) out_sev = d.kind;
        if (!out_banner.empty()) out_banner.push_back('\n');
        out_banner += (d.kind == 0 ? "● 错误" : "▲ 警告");
        if (!d.code.empty()) out_banner += " [" + d.code + "]";
        out_banner += ": " + d.message;
    }
}

bool show_expanded_param_hover_tip(IdeApp& app,
                                   alg_widget ed,
                                   const algui_code_hover_info& info,
                                   const alg_rect& anchor,
                                   float editor_top_y,
                                   bool modern_hover) {
    LiveCompletionScope scope;
    prepare_live_completion_scope(app, ed, info.row, 0, scope, false);
    const auto sig = core::resolve_call_signature(scope.req, info.heading_utf8);
    // 展开行索引是实参序号；可变参数的追加行复用最后一个形参。
    constexpr auto param_index = [](int column, size_t count, bool variadic) {
        if (column < 0 || !count) return count;
        const auto index = static_cast<size_t>(column);
        return index < count ? index : (variadic ? count - 1 : count);
    };
    static_assert(param_index(5, 2, true) == 1 && param_index(5, 2, false) == 2 &&
                  param_index(0, 0, true) == 0 && param_index(-1, 2, true) == 2);
    const auto index = param_index(info.column, sig.params.size(), sig.variadic);
    if (!sig.active || index >= sig.params.size()) {
        hint_table_overlay_hide(app);
        return false;
    }
    const auto& p = sig.params[index];
    if (modern_hover) {
        hint_table_overlay_hide(app);
        core::HoverTipResult pres;
        pres.active = true;
        pres.kind = core::CompletionKind::Param;
        pres.kind_tag = "参数说明";
        pres.title = p.name.empty() ? ("参数" + std::to_string(std::max(0, info.column) + 1)) : p.name;
        pres.return_type = p.type_name;
        pres.meta_line = sig.callee_name + "  ·  第 " + std::to_string(std::max(0, info.column) + 1) + " 个参数";
        if (!p.flags.empty()) pres.meta_line += "  ·  " + p.flags;
        pres.description = p.remark.empty() ? "（该参数无附加说明）" : p.remark;
        show_hover_tip_card(app, ed, pres, info.anchor_rect);
        return true;
    }
    core::UserVarInfo v;
    v.name = p.name;
    v.type_text = p.type_name;
    v.attrs = p.attrs;
    v.attr_name = p.attr_name;
    v.attr_value = p.attr_value;
    v.tag = "参数";
    v.owner_label = info.heading_utf8;
    v.remark = p.remark;
    v.is_ref = p.flags.find("参考") != std::string::npos;
    v.is_array = p.flags.find("数组") != std::string::npos;
    v.is_optional = p.optional || p.flags.find("可空") != std::string::npos;
    hint_table_overlay_show(app, {}, core::build_user_var_table(v), anchor, v.tag, editor_top_y);
    return hint_table_overlay_visible(app);
}

void populate_hover_tip_request(IdeApp& app,
                                alg_widget ed,
                                const algui_code_hover_info& info,
                                LiveCompletionScope& scope,
                                core::HoverTipRequest& hreq) {
    if (info.on_heading == 1) {
        hreq.on_heading = true;
        hreq.heading_utf8 = info.heading_utf8;
        return;
    }
    prepare_live_completion_scope(app, ed, info.row, info.column, scope,
                                  /*require_loaded_project=*/true);
    hreq.handler = scope.ctx.handler;
    hreq.live_active_source = scope.ctx.live_active_source;
    hreq.live_active_sub = scope.ctx.live_active_sub;
    hreq.live_extra_sources = scope.extra_views;

    const int32_t dk = algui_code_editor_row_decl_kind(ed, info.row);
    hreq.decl_kind = static_cast<core::HoverDeclKind>(std::clamp<int32_t>(dk, 0, 16));
    hreq.column = info.column;
    if (dk == ALGUI_CODE_DECL_NONE) {
        int32_t ar = -1, ac = -1;
        const bool is_active = algui_code_editor_active_cell(ed, &ar, &ac) &&
                               ar == info.row && ac == 0;
        const char* line_ptr = is_active
            ? read_editor_live_cell_text(app, ed, info.row, 0, /*require_child_focus=*/true)
            : algui_code_editor_cell_text(ed, info.row, 0);
        hreq.line_utf8 = line_ptr ? line_ptr : "";
        hreq.hover_byte = info.byte_offset >= 0 ? static_cast<size_t>(info.byte_offset) : 0u;
        return;
    }
    for (int32_t c = 0; c < 8; ++c) {
        const char* ct = algui_code_editor_cell_text(ed, info.row, c);
        if (!ct) break;
        hreq.row_cells.emplace_back(ct);
    }
    const auto role = hreq.decl_kind;
    if (role == core::HoverDeclKind::Param || role == core::HoverDeclKind::Local ||
        role == core::HoverDeclKind::Global || role == core::HoverDeclKind::Member ||
        role == core::HoverDeclKind::AssemblyVar) {
        const int slot = role == core::HoverDeclKind::Param ? 3 : 4;
        auto& attrs = hreq.param_attrs_list.emplace_back();
        const int end = algui_code_editor_row_count(ed);
        for (int r = info.row; r < end && (r == info.row ||
                algui_code_editor_row_decl_kind(ed, r) == ALGUI_CODE_DECL_ATTRIBUTE); ++r) {
            const auto read = [&](int c) { const char* t = algui_code_editor_cell_text(ed, r, c); return std::string(t ? t : ""); };
            auto name = read(slot), value = read(slot + 1);
            if (!name.empty() || !value.empty()) attrs.emplace_back(name, value);
        }
    }
    if (dk == ALGUI_CODE_DECL_SUB) {
        auto cell_sv = [&](int32_t r, int32_t c) -> std::string {
            const char* t = algui_code_editor_cell_text(ed, r, c);
            return t ? std::string(t) : std::string();
        };
        {
            std::string an = cell_sv(info.row, 3), av = cell_sv(info.row, 4);
            if (!an.empty() || !av.empty()) hreq.sub_attrs.emplace_back(an, av);
        }
        int32_t cur_param = -1;
        for (int32_t r = info.row + 1; r < info.row + 200; ++r) {
            const int32_t k = algui_code_editor_row_decl_kind(ed, r);
            if (k == ALGUI_CODE_DECL_PARAM) {
                std::string an = cell_sv(r, 3), av = cell_sv(r, 4);
                hreq.param_attr_names.push_back(an);
                hreq.param_attr_values.push_back(av);
                std::vector<std::pair<std::string, std::string>> list;
                if (!an.empty() || !av.empty()) list.emplace_back(an, av);
                hreq.param_attrs_list.push_back(std::move(list));
                cur_param = static_cast<int32_t>(hreq.param_attrs_list.size()) - 1;
                continue;
            }
            if (k == ALGUI_CODE_DECL_ATTRIBUTE) {
                std::string an = cell_sv(r, 3), av = cell_sv(r, 4);
                if (an.empty() && av.empty()) continue;
                if (cur_param < 0) hreq.sub_attrs.emplace_back(an, av);
                else hreq.param_attrs_list[static_cast<size_t>(cur_param)].emplace_back(an, av);
                continue;
            }
            break;
        }
    }
}

void augment_hover_tip_with_debug_value(IdeApp& app,
                                        const algui_code_hover_info& info,
                                        const core::HoverTipRequest& hreq,
                                        core::HoverTipResult& res) {
    if (info.on_heading || info.byte_offset < 0 || !has_paused_debug_variables(app)) {
        return;
    }
    std::string var_query;
    if (res.active && !res.title.empty()) {
        var_query = res.title;
    } else if (!hreq.line_utf8.empty()) {
        const size_t pos = std::min(hreq.hover_byte, hreq.line_utf8.size());
        auto is_id_byte = [](unsigned char c) {
            return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                   (c >= '0' && c <= '9') || c == '_' || c >= 0x80u;
        };
        size_t b = pos, e = pos;
        while (b > 0 && is_id_byte(static_cast<unsigned char>(hreq.line_utf8[b - 1]))) --b;
        while (e < hreq.line_utf8.size() && is_id_byte(static_cast<unsigned char>(hreq.line_utf8[e]))) ++e;
        if (e > b) var_query.assign(hreq.line_utf8.substr(b, e - b));
    }
    if (var_query.empty()) return;

    std::string dbg_type, dbg_val, frame_lbl;
    if (!evaluate_paused_debug_hover(app, var_query, dbg_type, dbg_val, frame_lbl)) return;
    const auto live_line = "调试 " + frame_lbl + "  " +
                           var_query + " = " + dbg_val + " (" + dbg_type + ")";
    if (!res.active) {
        res.active = true;
        res.kind_tag = "调试变量";
        res.title = var_query;
        res.return_type = dbg_type;
        res.signature = var_query + " = " + dbg_val;
        res.description = live_line;
    } else {
        res.description = live_line + (res.description.empty() ? "" : ("\n" + res.description));
    }
}

bool resolve_classic_hover_hint_doc(IdeApp& app,
                                    const algui_code_hover_info& info,
                                    const core::HoverTipRequest& hreq,
                                    core::HoverTipResult& res,
                                    std::string& hint_text,
                                    core::HintTableDoc& hint_doc) {
    bool got_doc = false;
    if (res.kind == core::CompletionKind::Keyword && res.table_doc.empty() && info.on_heading == 0) {
        if (const auto* cmd = app.sdk_meta.find_global_command(res.title, active_project_target_os(app))) {
            res.table_doc = core::build_lib_command_table(*cmd, app.sdk_meta);
            res.kind_tag = "支持库命令";
        }
    }

    if (res.active) {
        if (res.title.find('.') != std::string::npos) {
            const size_t dot = res.title.rfind('.');
            const std::string_view owner_sv(res.title.data(), dot);
            const std::string_view mem_sv(res.title.data() + dot + 1, res.title.size() - dot - 1);
            const core::SdkTypeMeta* owner_tm = app.sdk_meta.find_type_by_name(owner_sv);
            if (!owner_tm) {
                const std::string_view tag = "所属类型: ";
                if (const size_t pos = res.meta_line.find(tag); pos != std::string::npos) {
                    std::string_view tname = std::string_view(res.meta_line).substr(pos + tag.size());
                    if (const size_t sep = tname.find(" · "); sep != std::string_view::npos) {
                        tname = tname.substr(0, sep);
                    }
                    owner_tm = app.sdk_meta.find_type_by_name(tname);
                }
            }
            if (owner_tm) {
                if (const auto* prop = app.sdk_meta.find_property(owner_tm->type_id, mem_sv)) {
                    hint_text = core::format_lib_property_hint(*owner_tm, *prop, app.sdk_meta);
                    hint_doc = core::build_lib_property_table(*owner_tm, *prop, app.sdk_meta);
                    got_doc = true;
                } else if (const auto* mc = app.sdk_meta.find_method(owner_tm->type_id, mem_sv)) {
                    hint_text = core::format_lib_command_hint(*mc, app.sdk_meta, owner_tm->name);
                    hint_doc = core::build_lib_command_table(*mc, app.sdk_meta, owner_tm->name);
                    got_doc = true;
                } else {
                    const auto& events = owner_tm->events;
                    const auto ev = std::find_if(events.begin(), events.end(), [&](const auto& v) { return v.name == mem_sv; });
                    if (ev != events.end()) {
                        hint_doc = core::build_lib_event_table(*owner_tm, *ev, app.sdk_meta);
                        res.kind_tag = "组件事件";
                        got_doc = true;
                    }
                }
            }
        }
        if (!got_doc) {
            hint_doc = std::move(res.table_doc);
            if (hint_doc.empty() && !res.title.empty()) {
                core::HintSeg sg;
                sg.rows.push_back(core::ht::head({core::ht::cell("名称"), core::ht::cell("类型"), core::ht::cell("备注")}));
                sg.rows.push_back(core::ht::row({core::ht::cell(res.title), core::ht::cell(res.return_type), core::ht::cell(res.description)}));
                if (!res.signature.empty()) sg.rows.push_back(core::ht::row({core::ht::cell("签名"), core::ht::cell(res.signature)}));
                if (!res.meta_line.empty()) sg.rows.push_back(core::ht::row({core::ht::cell("所属"), core::ht::cell(res.meta_line)}));
                hint_doc.segs.push_back(std::move(sg));
            }
            got_doc = !hint_doc.empty();
        }
    }

    if (!got_doc && info.on_heading == 0) {
        const int32_t hb = info.byte_offset >= 0 ? info.byte_offset : 0;
        std::string tok = extract_symbol_token_for_jump(hreq.line_utf8, hb);
        while (!tok.empty() && (tok.front() == ' ' || tok.front() == '\t')) tok.erase(tok.begin());
        while (!tok.empty() && (tok.back() == ' ' || tok.back() == '\t')) tok.pop_back();
        const bool is_const_ref = !tok.empty() && tok.front() == '#';
        const std::string bare = is_const_ref ? tok.substr(1) : tok;
        if (is_const_ref && !bare.empty()) {
            if (const auto* c = app.sdk_meta.find_const(bare)) {
                hint_text = core::format_lib_constant_hint(*c);
                hint_doc = core::build_lib_constant_table(*c);
                got_doc = true;
            }
        }
        if (!got_doc && !bare.empty()) {
            if (const auto* cmd = app.sdk_meta.find_global_command(bare, active_project_target_os(app))) {
                hint_text = core::format_lib_command_hint(*cmd, app.sdk_meta);
                hint_doc = core::build_lib_command_table(*cmd, app.sdk_meta);
                got_doc = true;
            }
            if (!got_doc) {
                for (const auto& mc : app.sdk_meta.module_commands()) {
                    if (mc.name != bare) continue;
                    hint_text = "易模块命令：" + mc.name;
                    if (!mc.signature.empty()) hint_text += " " + mc.signature;
                    if (!mc.source.empty()) hint_text += " - " + mc.source;
                    if (!mc.remark.empty()) hint_text += "\n" + mc.remark;
                    core::HintTableDoc d;
                    d.fixed_cols = 1;
                    core::HintSeg sg;
                    sg.weights = {0.22f, 0.78f};
                    sg.col_roles = {core::kHintRoleText, core::kHintRoleText};
                    auto mk = [](const std::string& t) {
                        core::HintCell c;
                        c.text = t;
                        c.span = 1;
                        c.role = -1;
                        return c;
                    };
                    core::HintRow hr;
                    hr.kind = 1;
                    hr.cells = {mk("项目"), mk("内容")};
                    sg.rows.push_back(std::move(hr));
                    auto add_row = [&](const char* k, const std::string& v) {
                        core::HintRow r;
                        r.kind = 0;
                        r.cells = {mk(k), mk(v.empty() ? "—" : v)};
                        sg.rows.push_back(std::move(r));
                    };
                    add_row("命令名", mc.name);
                    add_row("参数", mc.signature);
                    add_row("所属模块", mc.source);
                    add_row("备注", mc.remark);
                    d.segs.push_back(std::move(sg));
                    hint_doc = std::move(d);
                    got_doc = true;
                    break;
                }
            }
            if (!got_doc) {
                if (const auto* dt = app.sdk_meta.find_type_by_name(bare)) {
                    hint_text = core::format_lib_datatype_hint(*dt, app.sdk_meta);
                    hint_doc = core::build_lib_datatype_table(*dt, app.sdk_meta);
                    got_doc = true;
                } else if (!is_const_ref) {
                    if (const auto* c = app.sdk_meta.find_const(bare)) {
                        hint_text = core::format_lib_constant_hint(*c);
                        hint_doc = core::build_lib_constant_table(*c);
                        got_doc = true;
                    }
                }
            }
        }
    }
    return got_doc;
}

} // namespace

void refresh_editor_overlays(IdeApp& app,
                             alg_widget ed,
                             int32_t row,
                             int32_t col,
                             std::string_view draft,
                             int32_t caret_byte,
                             bool manual_trigger,
                             bool update_intellisense,
                             bool force_anchor_fallback,
                             bool show_all_on_cell_entry) {
    if (is_debug_readonly(app)) return;
    if (!app.window || !ed) return;
    algui_code_active_param_info active_param{};
    active_param.struct_size = sizeof(active_param);
    const bool in_expanded_param =
        (algui_code_editor_active_param_info(ed, &active_param) != 0 &&
         active_param.row == row &&
         active_param.param_index >= 0 &&
         active_param.callee_utf8[0] != '\0' &&
         active_param.is_key == 0 &&
         active_param.editing != 0);
    const bool may_need_sig = (draft.find('(') != std::string_view::npos ||
                               draft.find("（") != std::string_view::npos);
    const bool need_intellisense = update_intellisense && (manual_trigger || app.general_settings.auto_complete);
    if (!need_intellisense && !may_need_sig && !in_expanded_param) {
        if (update_intellisense) app.intellisense.hide();
        app.sig_help.hide();
        return;
    }

    std::vector<std::string> extra_storage;
    std::vector<std::string_view> extra_views;
    collect_live_extra_sources(app, ed, extra_storage, extra_views);

    if (update_intellisense) {
        if (!manual_trigger && !app.general_settings.auto_complete) {
            app.intellisense.hide();
        } else {
            const int32_t ime_mode = std::clamp(app.general_settings.ime_mode, 0, 2);
            bool used_shuangpin = false;
            if (ime_mode == 1 && !draft.empty()) {
                const int32_t live_cb = (caret_byte >= 0) ? caret_byte : algui_code_editor_active_caret_byte(ed);
                const size_t cb = (live_cb >= 0 && static_cast<size_t>(live_cb) <= draft.size())
                                      ? static_cast<size_t>(live_cb)
                                      : draft.size();
                ShuangpinSplice sp;
                if (try_splice_shuangpin_draft(draft, cb, sp)) {
                    app.intellisense.update_for_draft(app.window, ed, app.project_doc.raw, app.active_assembly(),
                                                      &app.sdk_meta, row, col, sp.draft, app.light_theme,
                                                      force_anchor_fallback, manual_trigger, extra_views,
                                                      static_cast<int32_t>(sp.caret_byte), show_all_on_cell_entry);
                    if (app.intellisense.is_visible() && !app.intellisense.items.empty()) {
                        app.intellisense.full_draft = std::string(draft);
                        app.intellisense.replace_start = sp.token_start;
                        app.intellisense.replace_end = sp.token_end;
                        used_shuangpin = true;
                    }
                }
            }
            if (!used_shuangpin) {
                app.intellisense.update_for_draft(app.window, ed, app.project_doc.raw, app.active_assembly(),
                                                  &app.sdk_meta, row, col, draft, app.light_theme,
                                                  force_anchor_fallback, manual_trigger, extra_views,
                                                  caret_byte, show_all_on_cell_entry);
            }
            if (ime_mode == 2 && app.intellisense.is_visible() &&
                !token_has_explicit_pinyin_prefix(draft, app.intellisense.replace_start)) {
                auto& items = app.intellisense.items;
                const size_t before = items.size();
                items.erase(std::remove_if(items.begin(), items.end(), [](const core::CompletionCandidate& c) {
                                return is_pinyin_match_kind(c.match_kind);
                            }),
                            items.end());
                if (items.size() != before) {
                    app.intellisense.top_is_exact_expand = false;
                    refresh_intellisense_items_view(app.intellisense, app.window, ed, force_anchor_fallback);
                }
            }
        }
    }
    if (app.editor_settings.auto_signature_help) {
        if (may_need_sig) {
            app.sig_help.update_for_draft(app.window, ed, app.project_doc.raw, app.active_assembly(),
                                          &app.sdk_meta, row, col, draft, app.light_theme,
                                          force_anchor_fallback, extra_views, caret_byte, &app.intellisense);
        } else {
            app.sig_help.hide();
        }
        if (in_expanded_param && !app.sig_help.is_visible()) {
            std::string syn = std::string(active_param.callee_utf8) + "(";
            for (int32_t pi = 0; pi < active_param.param_index; ++pi) syn += ", ";
            app.sig_help.update_for_draft(app.window, ed, app.project_doc.raw, app.active_assembly(),
                                          &app.sdk_meta, row, 0, syn, app.light_theme,
                                          force_anchor_fallback, extra_views,
                                          static_cast<int32_t>(syn.size()), &app.intellisense);
        }
    } else {
        app.sig_help.hide();
    }
    if (app.intellisense.is_visible() || app.sig_help.is_visible()) {
        app.hover_tip.hide();
        hint_table_overlay_hide(app);
    }
}

bool show_code_editor_hover_tip(IdeApp& app, alg_widget ed, const algui_code_hover_info& info) {
    if (!app.window || !ed || !info.active || info.row < 0) {
        app.hover_tip.hide();
        if (!app.editor_settings.auto_signature_help) app.sig_help.hide();
        hint_table_overlay_hide(app);
        return false;
    }
    if (app.intellisense.is_visible() || app.sig_help.is_visible()) {
        app.hover_tip.hide();
        hint_table_overlay_hide(app);
        return false;
    }

    const bool modern_hover = (app.editor_settings.hover_tip_style == 1);
    const eobjparse::sections::Assembly* ed_asm = resolve_editor_assembly(app, ed);
    const DocTabInfo* ed_tab = find_doc_tab_for_editor(app, ed);

    int32_t row_diag_sev = -1;
    std::string row_diag_banner;
    collect_row_diagnostic_banner(app, ed_tab, info.row, row_diag_sev, row_diag_banner);

    if (info.on_heading == 3) {
        hint_table_overlay_hide(app);
        if (row_diag_banner.empty()) {
            app.hover_tip.hide();
            return false;
        }
        core::HoverTipResult dres;
        dres.active = true;
        dres.diag_severity = row_diag_sev;
        dres.diag_banner = std::move(row_diag_banner);
        show_hover_tip_card(app, ed, dres, info.anchor_rect);
        return true;
    }

    app.hover_tip.hide();
    if (!app.editor_settings.auto_signature_help) app.sig_help.hide();
    const auto editor_bounds = alg_widget_get_bounds(ed);
    auto anchor = info.anchor_rect;
    float x{}, y{};
    // 命中框可能覆盖整格或只有一个字形。实际停留点用窗口逻辑坐标，不以格中心定位。
    if (alg_window_pointer_pos(app.window, &x, &y) &&
        x >= editor_bounds.x && x < editor_bounds.x + editor_bounds.w &&
        y >= editor_bounds.y && y < editor_bounds.y + editor_bounds.h) {
        anchor = {x, y, 0, 0};
    }

    if (info.on_heading == 2) {
        return show_expanded_param_hover_tip(app, ed, info, anchor, editor_bounds.y, modern_hover);
    }

    core::HoverTipRequest hreq;
    hreq.project = app.has_loaded_project ? &app.project_doc.raw : nullptr;
    hreq.assembly = ed_asm;
    hreq.sdk = &app.sdk_meta;
    hreq.compact_table = !modern_hover;

    LiveCompletionScope scope;
    populate_hover_tip_request(app, ed, info, scope, hreq);

    core::HoverTipResult res;
    if (info.on_heading != 0 || info.byte_offset >= 0 ||
        algui_code_editor_row_decl_kind(ed, info.row) != ALGUI_CODE_DECL_NONE) {
        res = core::resolve_ide_hover_tip(hreq);
    }
    augment_hover_tip_with_debug_value(app, info, hreq, res);
    if (!row_diag_banner.empty()) {
        res.active = true;
        res.diag_severity = row_diag_sev;
        res.diag_banner = std::move(row_diag_banner);
    }

    if (modern_hover) {
        hint_table_overlay_hide(app);
        if (!res.active) {
            app.hover_tip.hide();
            return false;
        }
        show_hover_tip_card(app, ed, res, info.anchor_rect);
        return true;
    }

    // 传统视觉悬停：用与「提示」面板/点击提示一致的结构化文档，带自定义属性自动切表，无属性用经典精简框。
    std::string hint_text;
    core::HintTableDoc hint_doc;
    if (!resolve_classic_hover_hint_doc(app, info, hreq, res, hint_text, hint_doc)) {
        app.hover_tip.hide();
        if (!app.editor_settings.auto_signature_help) app.sig_help.hide();
        hint_table_overlay_hide(app);
        return false;
    }
    hint_table_overlay_show(app, hint_text, hint_doc, anchor, res.kind_tag, editor_bounds.y);
    return hint_table_overlay_visible(app);
}

std::string format_sdk_default_call_parens(const core::CompletionRequest& req,
                                           std::string_view callee_expr) {
    const core::SignatureHelpResult sig = core::resolve_call_signature(req, callee_expr);
    // SDK 命令与 SDK 对象方法按全部参数槽位填充默认值或逗号空槽（如 `信息框` -> ` (, 0, , )`）。
    if (!sig.active || !sig.is_sdk || sig.params.empty() ||
        (sig.syntax_key >= 1u && sig.syntax_key <= 11u)) {
        return {};
    }
    std::string out = " (";
    for (size_t i = 0; i < sig.params.size(); ++i) {
        if (i > 0u) out += ", ";
        out += sig.params[i].default_literal;
    }
    out.push_back(')');
    return out;
}

std::string build_bare_callable_parens(const IdeApp& app,
                                       const core::CompletionRequest& req,
                                       std::string_view prefix,
                                       std::string_view callee_name) {
    (void)app;
    std::string_view trimmed = prefix;
    while (!trimmed.empty() && (trimmed.front() == ' ' || trimmed.front() == '\t')) {
        trimmed.remove_prefix(1);
    }
    std::string full_expr(trimmed);
    full_expr.append(callee_name.data(), callee_name.size());
    std::string sdk_parens = format_sdk_default_call_parens(req, full_expr);
    return sdk_parens.empty() ? std::string(" ()") : sdk_parens;
}

bool compute_exact_auto_expand_for_editor(IdeApp& app,
                                          alg_widget ed,
                                          int32_t row,
                                          int32_t col,
                                          std::string_view draft,
                                          int32_t caret_byte,
                                          ExactExpandTrigger trigger,
                                          std::string& out_next,
                                          int32_t& out_caret,
                                          bool& out_consume_space,
                                          bool& out_open_sig_help) {
    out_next.clear();
    out_caret = -1;
    out_consume_space = false;
    out_open_sig_help = false;
    if (!ed || row < 0 || col < 0 || draft.empty()) return false;

    LiveCompletionScope scope;
    if (!prepare_live_completion_scope(app, ed, row, col, scope,
                                       false, /*abort_if_suppressed=*/true)) {
        return false;
    }

    const size_t cb = (caret_byte >= 0 && static_cast<size_t>(caret_byte) <= draft.size())
        ? static_cast<size_t>(caret_byte) : draft.size();
    scope.req.line_utf8 = draft;
    scope.req.caret_byte = cb;

    core::ExactAutoExpandResult exp = core::resolve_exact_auto_expand(scope.req);
    const int32_t ime_mode = std::clamp(app.general_settings.ime_mode, 0, 2);
    if (ime_mode == 1) {
        ShuangpinSplice sp;
        if (try_splice_shuangpin_draft(draft, cb, sp)) {
            core::CompletionRequest sp_req = scope.req;
            sp_req.line_utf8 = sp.draft;
            sp_req.caret_byte = sp.caret_byte;
            core::ExactAutoExpandResult sp_exp = core::resolve_exact_auto_expand(sp_req);
            if (sp_exp.active) {
                sp_exp.replace_start = sp.token_start;
                sp_exp.replace_end = sp.token_end;
                exp = std::move(sp_exp);
            }
        }
    }
    if (!exp.active) return false;
    if (ime_mode == 2 && is_pinyin_match_kind(exp.match_kind) &&
        !token_has_explicit_pinyin_prefix(draft, exp.replace_start)) {
        return false;
    }

    const size_t s0 = std::min(exp.replace_start, draft.size());
    const size_t s1 = std::min(exp.replace_end, draft.size());
    const std::string_view prefix = draft.substr(0, s0);
    const std::string_view raw_tok = draft.substr(s0, s1 - s0);
    const std::string_view suffix = draft.substr(s1);

    if (trigger == ExactExpandTrigger::Space) {
        if (exp.is_callable && !exp.suffix_has_paren) {
            out_next.assign(prefix);
            out_next += exp.insert_text;
            out_next += " ()";
            out_caret = static_cast<int32_t>(exp.has_params ? (out_next.size() - 1u) : out_next.size());
            out_next.append(suffix.data(), suffix.size());
            out_consume_space = true;
            out_open_sig_help = exp.has_params;
            return true;
        }
        out_next.assign(prefix);
        out_next += exp.insert_text;
        out_caret = static_cast<int32_t>(out_next.size());
        out_next.append(suffix.data(), suffix.size());
        out_consume_space = (scope.ctx.role != core::CompletionCellRole::Statement) ||
                            (!exp.insert_text.empty() && exp.insert_text.back() == ' ');
        out_open_sig_help = false;
        return out_next != draft;
    }

    // Enter 与 BlurCommit（点击别处 / Tab / 方向键切行）：
    // - 流控块起始词（如 如果真 / 判断 / 并发）：只把拼音展开为中文词（如 rgz -> 如果真），
    //   不提前补 `()`，以便 enter_source_statement 生成完整块并将光标落入 `(|)`；
    // - 常规可调用命令/子程序/方法（如 xxk / xinxikuang / 信息框 / MsgBox）：展开为 `信息框 ()`。
    std::string_view ins = exp.insert_text;
    while (!ins.empty() && ins.back() == ' ') ins.remove_suffix(1);
    if (exp.is_block_keyword) {
        if (ins == raw_tok) return false;
        out_next.assign(prefix);
        out_next.append(ins.data(), ins.size());
        out_caret = static_cast<int32_t>(out_next.size());
        out_next.append(suffix.data(), suffix.size());
        return out_next != draft;
    }
    if (exp.is_callable && !exp.suffix_has_paren) {
        out_next.assign(prefix);
        out_next.append(ins.data(), ins.size());
        if (scope.ctx.role == core::CompletionCellRole::Statement &&
            is_bare_callable_statement_span(prefix, suffix)) {
            out_next += build_bare_callable_parens(app, scope.req, prefix, ins);
        } else {
            out_next += " ()";
        }
        out_caret = static_cast<int32_t>(out_next.size());
        out_next.append(suffix.data(), suffix.size());
        return out_next != draft;
    }
    if (ins == raw_tok) return false;
    out_next.assign(prefix);
    out_next.append(ins.data(), ins.size());
    out_caret = static_cast<int32_t>(out_next.size());
    out_next.append(suffix.data(), suffix.size());
    return out_next != draft;
}

// 返回 true 表示当前按键已被精准展开消费（例如 `xxk` + 空格 展开为 `信息框 (|)` 时吞掉空格，
// 避免在括号里多打一个空格）；返回 false 表示更新草稿后继续交由编辑器默认按键处理。
bool try_auto_expand_exact_in_editor(IdeApp& app, alg_widget ed, ExactExpandTrigger trigger) {
    if (!ed || app.intellisense.applying) return false;
    const char* live_txt = algui_code_editor_active_text(ed);
    if (!live_txt || !live_txt[0]) return false;
    int32_t r = -1, c = -1;
    if (!algui_code_editor_active_cell(ed, &r, &c) || r < 0 || c < 0) return false;
    const int32_t cb = algui_code_editor_active_caret_byte(ed);
    // 快速短路：光标前若不是标识符/拼音字符（如空行、右括号、引号、空白、运算符），必无精准展开词，避免整页导出
    const std::string_view live_sv(live_txt);
    const size_t pos = (cb >= 0 && static_cast<size_t>(cb) <= live_sv.size())
        ? static_cast<size_t>(cb) : live_sv.size();
    if (pos == 0) return false;
    const unsigned char prev_ch = static_cast<unsigned char>(live_sv[pos - 1]);
    if (prev_ch < 0x80u &&
        !((prev_ch >= 'a' && prev_ch <= 'z') || (prev_ch >= 'A' && prev_ch <= 'Z') ||
          (prev_ch >= '0' && prev_ch <= '9') || prev_ch == '_')) {
        return false;
    }

    std::string next;
    int32_t next_caret = -1;
    bool consume_space = false;
    bool open_sig_help = false;
    if (!compute_exact_auto_expand_for_editor(app, ed, r, c, live_txt, cb, trigger,
                                              next, next_caret, consume_space, open_sig_help)) {
        return false;
    }

    app.intellisense.applying = true;
    app.intellisense.hide();
    algui_code_editor_set_active_text_ex(ed, next.c_str(), next_caret);
    app.intellisense.applying = false;
    if (open_sig_help) {
        refresh_editor_overlays(app, ed, r, c, next, next_caret, false, /*update_intellisense=*/false);
    }
    return consume_space;
}

// 规整单行语句中所有可解析的 SDK 命令与对象方法调用参数槽与默认值
// （如 `信息框()` -> `信息框 (, 0, , )`、`信息框 ("测试", , "标题")` -> `信息框 ("测试", 0, "标题", )`）。
bool normalize_statement_draft_for_editor(IdeApp& app,
                                          alg_widget ed,
                                          int32_t row,
                                          int32_t col,
                                          std::string_view draft,
                                          std::string& out_next,
                                          bool pad_missing_trailing_slots) {
    out_next.clear();
    if (!ed || row < 0 || col != 0 || draft.empty()) return false;
    if (algui_code_editor_row_decl_kind(ed, row) != ALGUI_CODE_DECL_NONE) return false;
    if (draft.find('(') == std::string_view::npos && draft.find("（") == std::string_view::npos) {
        return false;
    }

    LiveCompletionScope scope;
    if (!prepare_live_completion_scope(app, ed, row, col, scope,
                                       false, /*abort_if_suppressed=*/true,
                                       /*require_statement_role=*/true)) {
        return false;
    }
    scope.req.line_utf8 = draft;
    scope.req.caret_byte = draft.size();

    const auto norm = core::normalize_statement_call_args(scope.req, draft, pad_missing_trailing_slots);
    if (!norm.changed) return false;
    out_next = norm.text;
    return true;
}

bool try_normalize_statement_calls_in_editor(IdeApp& app, alg_widget ed) {
    if (!ed || app.intellisense.applying) return false;
    const char* live_txt = algui_code_editor_active_text(ed);
    if (!live_txt || !live_txt[0]) return false;
    int32_t r = -1, c = -1;
    if (!algui_code_editor_active_cell(ed, &r, &c) || r < 0 || c != 0) return false;
    if (algui_code_editor_row_decl_kind(ed, r) != ALGUI_CODE_DECL_NONE) return false;

    const std::string_view live_sv(live_txt);
    const int32_t cb = algui_code_editor_active_caret_byte(ed);
    const size_t pos = (cb >= 0 && static_cast<size_t>(cb) <= live_sv.size())
        ? static_cast<size_t>(cb) : live_sv.size();
    const std::string_view tail_sv = live_sv.substr(pos);
    // 仅在行尾或光标仍紧贴自动补全括号/参数槽尾缀时执行整行调用规整；
    // 若用户手动将光标点入既有 `信息框 (|)` 中间按回车，则保留与原版一致的拆行语义。
    const bool in_auto_close = (algui_code_editor_edit_state(ed) & ALGUI_CODE_IN_AUTO_CLOSE_TAIL) != 0;
    const bool at_commit_tail = tail_sv.empty() || in_auto_close;
    if (!at_commit_tail) return false;

    std::string next;
    if (!normalize_statement_draft_for_editor(app, ed, r, c, live_sv, next, true)) return false;

    app.intellisense.applying = true;
    app.intellisense.hide();
    algui_code_editor_set_active_text_ex(ed, next.c_str(), static_cast<int32_t>(next.size()));
    app.intellisense.applying = false;
    return true;
}

} // namespace easycore_ide
