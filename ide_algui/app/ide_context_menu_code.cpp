#include "ide_context_menu_internal.hpp"
#include "dialogs_assets.h"
#include "dialogs_debug.h"
#include "ide_universal_designer.hpp"
#include "ide_core/ide_lib_hint_table.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace easycore_ide {

std::string format_hover_tip_as_hint_doc(const core::HoverTipResult& res) {
    std::string out = "    ";
    if (!res.kind_tag.empty()) out += "[" + res.kind_tag + "] ";
    out += res.title;
    if (!res.signature.empty()) out += res.signature;
    if (!res.return_type.empty()) out += "  →  " + res.return_type;
    out += "\n";
    if (!res.meta_line.empty()) {
        out += "    " + res.meta_line + "\n";
    }
    if (!res.description.empty()) {
        out += "    说明：" + res.description + "\n";
    }
    return out;
}


bool show_context_help_at_cell(IdeApp& app, alg_widget ce, int32_t row, int32_t col, int32_t caret_b, bool activate_tab) {
    if (!ce || row < 0) return false;
    algui_code_active_param_info active_param{};
    active_param.struct_size = sizeof(active_param);
    const bool in_expanded_param =
        (algui_code_editor_active_param_info(ce, &active_param) != 0 &&
         active_param.row == row &&
         active_param.param_index >= 0 &&
         active_param.callee_utf8[0] != '\0' &&
         active_param.is_key == 0);
    const char* raw_text = nullptr;
    const bool expanded_value = in_expanded_param && active_param.label_hit == 0;
    if (expanded_value) {
        // 展开参数的实参值格：用值文本和值内光标解析符号（#常量/变量/命令等），不能用整条语句文本。
        raw_text = algui_code_editor_active_text(ce);
        const int32_t value_caret = algui_code_editor_active_caret_byte(ce);
        caret_b = value_caret >= 0 ? value_caret : 0;
    } else {
        if (caret_b < 0) caret_b = algui_code_editor_active_caret_byte(ce);
        {
            int32_t ar = -1, ac = -1;
            if (algui_code_editor_active_cell(ce, &ar, &ac) && ar == row && ac == std::max(0, col)) {
                if (alg_widget fw = app.window ? alg_window_focused_widget(app.window) : 0; fw && fw != ce) {
                    raw_text = alg_widget_get_text(fw);
                }
            }
        }
    }
    if (!raw_text) raw_text = algui_code_editor_cell_text(ce, row, std::max(0, col));
    const std::string line_str = raw_text ? std::string(raw_text) : std::string{};
    int32_t dk = algui_code_editor_row_decl_kind(ce, row);

    std::string token = (dk == ALGUI_CODE_DECL_NONE)
        ? extract_symbol_token_for_jump(line_str, caret_b)
        : line_str;
    while (!token.empty() && (token.front() == ' ' || token.front() == '\t')) token.erase(token.begin());
    while (!token.empty() && (token.back() == ' ' || token.back() == '\t')) token.pop_back();
    const bool is_const_ref = (!token.empty() && token[0] == '#');
    const std::string bare = is_const_ref ? token.substr(1) : token;

    // 同步调用跨平台 Hover 解析器，以精准识别成员链（如 按钮1.标题 / _启动窗口.移动）、局部变量与用户子程序
    const eobjparse::sections::Assembly* ed_asm = app.active_assembly();
    if (app.has_loaded_project) {
        for (const auto& d : app.doc_list) {
            if (d.editor == ce && d.asm_index >= 0 &&
                static_cast<size_t>(d.asm_index) < app.project_doc.raw.program.assemblies.size()) {
                ed_asm = &app.project_doc.raw.program.assemblies[static_cast<size_t>(d.asm_index)];
                break;
            }
        }
    }
    LiveEditorContext ctx;
    std::vector<std::string> extra_storage;
    std::vector<std::string_view> extra_views;
    detect_live_editor_context(ce, row, col, app.project_doc.raw, ed_asm, ctx);
    collect_live_extra_sources(app, ce, extra_storage, extra_views);

    // 点击展开参数行：参数名/前缀，以及普通实参值（非 #常量）都绘制当前参数的注释表；
    // 点击 #常量 引用（如 #喜报）仍走符号解析显示常量表。
    if (in_expanded_param && dk == ALGUI_CODE_DECL_NONE &&
        (active_param.label_hit != 0 || !is_const_ref)) {
        const std::string pname = active_param.meta.name_utf8[0] != '\0'
            ? std::string(active_param.meta.name_utf8)
            : ("参数" + std::to_string(active_param.param_index + 1));
        const std::string ptype = active_param.meta.type_utf8[0] != '\0'
            ? std::string(active_param.meta.type_utf8) : std::string("—");
        const std::string callee = active_param.callee_utf8[0] != '\0'
            ? std::string(active_param.callee_utf8) : std::string("—");
        const std::string pflags = active_param.meta.flags_utf8[0] != '\0'
            ? std::string(active_param.meta.flags_utf8) : std::string("—");
        const std::string premark = active_param.meta.remark_utf8[0] != '\0'
            ? std::string(active_param.meta.remark_utf8) : std::string("—");
        std::vector<std::pair<std::string, std::string>> pattrs;
        for (int32_t ai = 0; ai < active_param.meta.attr_count && ai < ALGUI_CODE_PARAM_ATTR_MAX; ++ai) {
            const char* an = active_param.meta.attrs[ai].name_utf8;
            const char* av = active_param.meta.attrs[ai].value_utf8;
            if ((an && an[0]) || (av && av[0])) {
                pattrs.emplace_back(an ? an : "", av ? av : "");
            }
        }
        const bool has_attrs = !pattrs.empty();
        // 修饰属性拆成独立列：只有参数实际带 参考/可空/数组 时才绘制该列，值打对勾。
        std::vector<std::string> flag_cols;
        {
            std::vector<std::string> tokens;
            const char* fl = active_param.meta.flags_utf8;
            std::string_view fs = fl ? std::string_view(fl) : std::string_view();
            size_t pos = 0;
            while (pos < fs.size()) {
                while (pos < fs.size() && (fs[pos] == ' ' || fs[pos] == '\t' ||
                       fs[pos] == ',' || fs.substr(pos).starts_with("，") ||
                       fs.substr(pos).starts_with("、") || fs[pos] == '/' ||
                       fs.substr(pos).starts_with("／") || fs[pos] == '|' ||
                       fs.substr(pos).starts_with("；") || fs[pos] == ';')) {
                    if (static_cast<unsigned char>(fs[pos]) < 0x80) ++pos;
                    else {
                        size_t adv = 1;
                        while (adv < 3 && pos + adv < fs.size() &&
                               (static_cast<unsigned char>(fs[pos + adv]) & 0xC0) == 0x80) ++adv;
                        pos += adv;
                    }
                }
                const size_t st = pos;
                while (pos < fs.size() && fs[pos] != ' ' && fs[pos] != '\t' &&
                       fs[pos] != ',' && !fs.substr(pos).starts_with("，") &&
                       !fs.substr(pos).starts_with("、") && fs[pos] != '/' &&
                       !fs.substr(pos).starts_with("／") && fs[pos] != '|' &&
                       !fs.substr(pos).starts_with("；") && fs[pos] != ';') {
                    if (static_cast<unsigned char>(fs[pos]) < 0x80) ++pos;
                    else {
                        size_t adv = 1;
                        while (adv < 3 && pos + adv < fs.size() &&
                               (static_cast<unsigned char>(fs[pos + adv]) & 0xC0) == 0x80) ++adv;
                        pos += adv;
                    }
                }
                if (pos > st) tokens.emplace_back(fs.substr(st, pos - st));
            }
            auto has_flag = [&](const char* name) {
                if (std::string_view(name) == "可空" && active_param.meta.optional) return true;
                for (const auto& t : tokens) if (t == name) return true;
                return false;
            };
            for (const char* f : {"参考", "可空", "数组"}) {
                if (has_flag(f)) flag_cols.emplace_back(f);
            }
        }
        const int base_cols = 3;
        const int flag_cols_n = static_cast<int>(flag_cols.size());
        const int ncols = base_cols + flag_cols_n + (has_attrs ? 2 : 0) + 1;
        core::HintTableDoc doc;
        doc.fixed_cols = ncols - 1;
        core::HintSeg seg;
        seg.weights.reserve(static_cast<size_t>(ncols));
        seg.weights.push_back(0.16f);
        seg.weights.push_back(0.13f);
        seg.weights.push_back(0.15f);
        for (int i = 0; i < flag_cols_n; ++i) seg.weights.push_back(0.08f);
        if (has_attrs) {
            seg.weights.push_back(0.13f);
            seg.weights.push_back(0.14f);
        }
        float used_w = 0.0f;
        for (float w : seg.weights) used_w += w;
        seg.weights.push_back(std::max(0.15f, 1.0f - used_w));
        seg.col_roles = {core::kHintRoleParam, core::kHintRoleType, core::kHintRoleCmd};
        for (int i = 0; i < flag_cols_n; ++i) seg.col_roles.push_back(core::kHintRoleVar);
        if (has_attrs) { seg.col_roles.push_back(core::kHintRoleVar); seg.col_roles.push_back(core::kHintRoleText); }
        seg.col_roles.push_back(core::kHintRoleNote);
        auto add_cell = [](std::string text, int32_t role) {
            core::HintCell c;
            c.text = std::move(text);
            c.span = 1;
            c.role = role;
            return c;
        };
        core::HintRow head;
        head.kind = 1;
        head.cells.push_back(add_cell("参数名称为", core::kHintRoleCmd));
        head.cells.push_back(add_cell("数据类型", core::kHintRoleCmd));
        head.cells.push_back(add_cell("所处语句", core::kHintRoleCmd));
        for (const auto& f : flag_cols) head.cells.push_back(add_cell(f, core::kHintRoleCmd));
        if (has_attrs) {
            head.cells.push_back(add_cell("属性名", core::kHintRoleCmd));
            head.cells.push_back(add_cell("属性值", core::kHintRoleCmd));
        }
        head.cells.push_back(add_cell("注释", core::kHintRoleCmd));
        seg.rows.push_back(std::move(head));
        core::HintRow data;
        data.kind = 0;
        data.cells.push_back(add_cell(pname, core::kHintRoleParam));
        data.cells.push_back(add_cell(ptype, core::kHintRoleType));
        data.cells.push_back(add_cell(callee, core::kHintRoleCmd));
        for (int i = 0; i < flag_cols_n; ++i) data.cells.push_back(add_cell("✓", core::kHintRoleVar));
        if (has_attrs) {
            data.cells.push_back(add_cell(pattrs[0].first, core::kHintRoleVar));
            data.cells.push_back(add_cell(pattrs[0].second, core::kHintRoleText));
        }
        data.cells.push_back(add_cell(premark, core::kHintRoleNote));
        seg.rows.push_back(std::move(data));
        for (size_t ai = 1; ai < pattrs.size(); ++ai) {
            core::HintRow extra;
            extra.kind = 0;
            extra.cells.push_back(add_cell("", core::kHintRoleParam));
            extra.cells.push_back(add_cell("", core::kHintRoleType));
            extra.cells.push_back(add_cell("", core::kHintRoleCmd));
            for (int i = 0; i < flag_cols_n; ++i) extra.cells.push_back(add_cell("", core::kHintRoleVar));
            extra.cells.push_back(add_cell(pattrs[ai].first, core::kHintRoleVar));
            extra.cells.push_back(add_cell(pattrs[ai].second, core::kHintRoleText));
            extra.cells.push_back(add_cell("", core::kHintRoleNote));
            seg.rows.push_back(std::move(extra));
        }
        doc.segs.push_back(std::move(seg));
        std::string full_text = "参数名称为“" + pname + "”，数据类型为“" + ptype +
                                "”，所处语句为“" + callee + "”，属性为“" + pflags +
                                "”，注释为“" + premark + "”。";
        if (has_attrs) {
            full_text += "扩展属性：";
            for (size_t ai = 0; ai < pattrs.size(); ++ai) {
                if (ai) full_text += "；";
                full_text += pattrs[ai].first + "=" + pattrs[ai].second;
            }
            full_text += "。";
        }
        app.dock_status_visible = true;
        show_ide_hint_doc(app, full_text, std::move(doc), activate_tab);
        return true;
    }

    core::HoverTipRequest hreq;
    hreq.project = app.has_loaded_project ? &app.project_doc.raw : nullptr;
    hreq.assembly = ed_asm;
    hreq.sdk = &app.sdk_meta;
    hreq.handler = ctx.handler;
    hreq.live_active_source = ctx.live_active_source;
    hreq.live_active_sub = ctx.live_active_sub;
    hreq.live_extra_sources = extra_views;
    hreq.decl_kind = static_cast<core::HoverDeclKind>(std::clamp<int32_t>(dk, 0, 16));
    hreq.column = std::max(0, col);
    // 采集声明行（子程序 + 参数 + 各自紧随的 .属性 续行）的多组「属性名/属性值」（列 3/4）
    auto collect_sub_attrs = [&](alg_widget ed, int32_t srow) {
        auto cell_sv = [&](int32_t r, int32_t c) -> std::string {
            const char* t = algui_code_editor_cell_text(ed, r, c);
            return t ? std::string(t) : std::string();
        };
        hreq.sub_attrs.clear();
        hreq.param_attr_names.clear();
        hreq.param_attr_values.clear();
        hreq.param_attrs_list.clear();
        {
            std::string an = cell_sv(srow, 3), av = cell_sv(srow, 4);
            if (!an.empty() || !av.empty()) hreq.sub_attrs.emplace_back(an, av);
        }
        int32_t cur_param = -1;
        for (int32_t r = srow + 1; r < srow + 200; ++r) {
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
    };
    if (dk == ALGUI_CODE_DECL_NONE) {
        hreq.line_utf8 = line_str;
        size_t hb = caret_b >= 0 ? static_cast<size_t>(caret_b) : 0u;
        if (!line_str.empty() && hb >= line_str.size()) hb = line_str.size() - 1;
        hreq.hover_byte = hb;
    } else {
        for (int32_t c = 0; c < 8; ++c) {
            const char* ct = algui_code_editor_cell_text(ce, row, c);
            if (!ct) break;
            hreq.row_cells.emplace_back(ct);
        }
        if (dk == ALGUI_CODE_DECL_SUB) {
            collect_sub_attrs(ce, row);
        } else if (dk == ALGUI_CODE_DECL_PARAM) {
            // 参数行 + 其后的 .属性 续行：采集全部属性（列 3/4）
            auto cell_sv = [&](int32_t r, int32_t c) -> std::string {
                const char* t = algui_code_editor_cell_text(ce, r, c);
                return t ? std::string(t) : std::string();
            };
            std::vector<std::pair<std::string, std::string>> list;
            std::string an = cell_sv(row, 3), av = cell_sv(row, 4);
            hreq.param_attr_names.push_back(an);
            hreq.param_attr_values.push_back(av);
            if (!an.empty() || !av.empty()) list.emplace_back(an, av);
            for (int32_t r = row + 1; r < row + 200; ++r) {
                if (algui_code_editor_row_decl_kind(ce, r) != ALGUI_CODE_DECL_ATTRIBUTE) break;
                an = cell_sv(r, 3); av = cell_sv(r, 4);
                if (!an.empty() || !av.empty()) list.emplace_back(an, av);
            }
            hreq.param_attrs_list.push_back(std::move(list));
        }
    }
    core::HoverTipResult hres = core::resolve_ide_hover_tip(hreq);
    // 代码里引用用户子程序时：从已打开的编辑器里找到该子程序声明行，采集属性后重新生成表格
    if (dk == ALGUI_CODE_DECL_NONE && hres.active && hreq.sub_attrs.empty() && !hres.title.empty()) {
        const std::string want = hres.title;
        bool found = false;
        auto try_find = [&](alg_widget ed) {
            if (!ed || found) return;
            const int32_t rc = algui_code_editor_row_count(ed);
            for (int32_t r = 0; r < rc && r < 20000; ++r) {
                if (algui_code_editor_row_decl_kind(ed, r) != ALGUI_CODE_DECL_SUB) continue;
                const char* nm = algui_code_editor_cell_text(ed, r, 0);
                if (nm && want == nm) {
                    collect_sub_attrs(ed, r);
                    found = true;
                    return;
                }
            }
        };
        try_find(ce);
        if (!found) {
            for (const auto& d : app.doc_list) {
                if (d.editor && d.editor != ce) { try_find(d.editor); if (found) break; }
            }
        }
        if (found && (!hreq.sub_attrs.empty() || !hreq.param_attrs_list.empty())) {
            hres = core::resolve_ide_hover_tip(hreq);
        }
    }

    // 命中支持库对象属性或方法时优先展开完整说明
    if (hres.active && hres.title.find('.') != std::string::npos) {
        const size_t dot = hres.title.rfind('.');
        const std::string_view owner_sv(hres.title.data(), dot);
        const std::string_view mem_sv(hres.title.data() + dot + 1, hres.title.size() - dot - 1);
        const core::SdkTypeMeta* owner_tm = app.sdk_meta.find_type_by_name(owner_sv);
        if (!owner_tm) {
            const std::string_view tag = "所属类型: ";
            if (const size_t pos = hres.meta_line.find(tag); pos != std::string::npos) {
                std::string_view tname = std::string_view(hres.meta_line).substr(pos + tag.size());
                if (const size_t sep = tname.find(" · "); sep != std::string_view::npos) {
                    tname = tname.substr(0, sep);
                }
                owner_tm = app.sdk_meta.find_type_by_name(tname);
            }
        }
        if (owner_tm) {
            if (const auto* prop = app.sdk_meta.find_property(owner_tm->type_id, mem_sv)) {
                app.dock_status_visible = true;
                show_ide_hint_doc(app, core::format_lib_property_hint(*owner_tm, *prop, app.sdk_meta),
                                  core::build_lib_property_table(*owner_tm, *prop, app.sdk_meta), activate_tab);
                return true;
            }
            if (const auto* mc = app.sdk_meta.find_method(owner_tm->type_id, mem_sv)) {
                app.dock_status_visible = true;
                show_ide_hint_doc(app, core::format_lib_command_hint(*mc, app.sdk_meta, owner_tm->name),
                                  core::build_lib_command_table(*mc, app.sdk_meta, owner_tm->name), activate_tab);
                return true;
            }
        }
    }

    // 2b) 库常量（#常量名）
    if (is_const_ref && !bare.empty()) {
        if (const auto* c = app.sdk_meta.find_const(bare)) {
            app.dock_status_visible = true;
            show_ide_hint_doc(app, core::format_lib_constant_hint(*c),
                              core::build_lib_constant_table(*c), activate_tab);
            return true;
        }
        if (const auto* c = app.sdk_meta.find_const(token)) {
            app.dock_status_visible = true;
            show_ide_hint_doc(app, core::format_lib_constant_hint(*c),
                              core::build_lib_constant_table(*c), activate_tab);
            return true;
        }
    }

    // 2c) 支持库命令完整调用格式与参数说明
    if (!bare.empty()) {
        if (const auto* cmd = app.sdk_meta.find_global_command(bare, active_project_target_os(app))) {
            app.dock_status_visible = true;
            show_ide_hint_doc(app, core::format_lib_command_hint(*cmd, app.sdk_meta),
                              core::build_lib_command_table(*cmd, app.sdk_meta), activate_tab);
            return true;
        }
        if (const auto* dt = app.sdk_meta.find_type_by_name(bare)) {
            app.dock_status_visible = true;
            show_ide_hint_doc(app, core::format_lib_datatype_hint(*dt, app.sdk_meta),
                              core::build_lib_datatype_table(*dt, app.sdk_meta), activate_tab);
            return true;
        }
        if (!is_const_ref) {
            if (const auto* c = app.sdk_meta.find_const(bare)) {
                app.dock_status_visible = true;
                show_ide_hint_doc(app, core::format_lib_constant_hint(*c),
                                  core::build_lib_constant_table(*c), activate_tab);
                return true;
            }
        }
    }

    // 2d) 工程用户符号（子程序 / 局部变量 / 程序集变量 / 全局变量 / 自定义类型 / DLL 命令 / 声明格）
    if (hres.active) {
        app.dock_status_visible = true;
        show_ide_hint_doc(app, format_hover_tip_as_hint_doc(hres), hres.table_doc, activate_tab);
        return true;
    }

    sync_status_and_title(app, "当前光标处无可用文档说明（可将光标置于支持库命令、常量、类型或自定义符号上按 F1）");
    return false;
}


bool show_context_help_cmd(IdeApp& app) {
    app.intellisense.hide();
    app.sig_help.hide();
    app.hover_tip.hide();

    // 1) 窗体设计器上下文：定位到左侧「支持库」树中的数据类型定义，并同步刷新底部「提示」文档表
    if (is_active_tab_form(app)) {
        uint32_t dt = 0u;
        std::string tname;
        const auto& units = designer_units(app);
        if (!units.empty()) {
            const size_t uidx = (app.selected_live_unit < units.size()) ? app.selected_live_unit : 0u;
            const auto& u = units[uidx];
            dt = u.data_type;
            tname = u.type_name;
            if (tname.empty() && uidx == 0u) tname = using_universal(app) ? "页面" : "窗口";
        } else {
            tname = using_universal(app) ? "页面" : "窗口";
        }
        if (locate_data_type_in_lib_tree(app, dt, tname)) {
            return true;
        }
        const core::SdkTypeMeta* tm = (dt != 0u) ? app.sdk_meta.find_type_by_id(dt) : nullptr;
        if (!tm && !tname.empty()) tm = app.sdk_meta.find_type_by_name(tname);
        if (tm) {
            app.dock_status_visible = true;
            show_ide_hint_doc(app, core::format_lib_datatype_hint(*tm, app.sdk_meta),
                              core::build_lib_datatype_table(*tm, app.sdk_meta), /*activate_tab=*/true);
            return true;
        }
        app.dock_status_visible = true;
        show_ide_hint(app,
            "    [窗口设计器] 快捷键指南：\n"
            "    Tab / Shift+Tab：按序切换子组件 · Enter / 双击：编辑默认事件 · F4：聚焦属性表\n"
            "    方向键：微调 1px · Ctrl+方向键：8px 步进 · Shift+方向键：调整尺寸 · Esc：返回主窗体\n",
            /*activate_tab=*/true);
        return true;
    }

    // 1.5) 焦点在支持库树：按选中节点的真实元数据重建提示表格（F1 在树上也生效）
    if (app.window && app.lib_tree && alg_window_focused_widget(app.window) == app.lib_tree) {
        const int32_t id = algui_tree_selected(app.lib_tree);
        if (id >= 0 && id < static_cast<int32_t>(app.lib_model.nodes.size())) {
            const auto& nd = app.lib_model.nodes[static_cast<size_t>(id)];
            if (!nd.detail_text.empty()) {
                core::HintTableDoc doc;
                if (build_lib_node_doc(app, nd, &doc)) {
                    show_ide_hint_doc(app, nd.detail_text, std::move(doc), /*activate_tab=*/true);
                } else {
                    show_ide_hint(app, nd.detail_text, /*activate_tab=*/true);
                }
                return true;
            }
        }
    }

    // 2) 代码编辑器上下文：按光标处成员链 / 库常量 / 支持库命令 / 数据类型 / 实时 QuickInfo 展示完整文档
    alg_widget ce = app.active_code_editor();
    if (!ce) return false;

    int32_t row = -1, col = 0;
    if (!algui_code_editor_active_cell(ce, &row, &col) || row < 0) {
        row = app.last_caret_row;
        col = std::max(0, app.last_caret_col);
    }
    if (row < 0) {
        sync_status_and_title(app, "当前光标处无可用文档说明（请将光标置于命令、常量、类型或符号上按 F1）");
        return false;
    }

    return show_context_help_at_cell(app, ce, row, col, algui_code_editor_active_caret_byte(ce));
}

int32_t show_code_editor_context_menu(IdeApp& app, alg_widget ce, const algui_code_context_info& info) {
    if (!ce) return 0;
    app.intellisense.hide();
    app.sig_help.hide();
    app.hover_tip.hide();

    alg_widget m = prepare_context_menu(app);
    if (!m) return 0;

    auto exec_act = [&app, ce](int32_t act, int32_t param, const char* msg, bool refresh_loc = false) {
        if (algui_code_editor_exec_action(ce, act, param)) {
            const bool is_nav_or_fold =
                (act == ALGUI_CODE_ACT_PREV_SUB || act == ALGUI_CODE_ACT_NEXT_SUB ||
                 act == ALGUI_CODE_ACT_GOTO_EXEC_ROW ||
                 act == ALGUI_CODE_ACT_FOLD_ENCLOSING || act == ALGUI_CODE_ACT_UNFOLD_ENCLOSING);
            if (!is_nav_or_fold) {
                mark_code_editor_unsaved(app, ce);
            }
            if (refresh_loc) refresh_locate_toolbar(app);
            if (msg && msg[0]) sync_status_and_title(app, msg);
        }
    };
    const int32_t edit_flags = algui_code_editor_readonly(ce) ? ALGUI_MENU_ITEM_DISABLED : 0;
    auto can_flag = [&](int32_t act, int32_t param = 0) -> int32_t {
        return algui_code_editor_can_exec_action(ce, act, param) ? 0 : ALGUI_MENU_ITEM_DISABLED;
    };

    // 当前标签页键值（区分常量表 / 程序集 / 全局 / 数据类型 / DLL）
    std::string tab_key;
    for (const auto& d : app.doc_list) {
        if (d.editor == ce) { tab_key = d.key; break; }
    }

    // 1) 左侧装订栏（断点/书签栏与行号栏） -> 原版 e.exe MENU 609
    if (info.zone == ALGUI_CODE_CTX_ZONE_MARKS || info.zone == ALGUI_CODE_CTX_ZONE_LINENUM) {
        const uint32_t rflags = info.row >= 0 ? algui_code_editor_row_flags(ce, info.row) : 0u;
        const int32_t bm_id = ctx_menu_add(app, -1, "B.设置或取消书签", "Ctrl+F6",
            ALGUI_MENU_ITEM_CHECK | (info.row < 0 ? ALGUI_MENU_ITEM_DISABLED : 0),
            [&app, ce]() { toggle_bookmark_cmd(app, ce); });
        if (bm_id >= 0) algui_menu_set_item_check(m, bm_id, (rflags & ALGUI_CODE_ROW_BOOKMARK) ? 1 : 0);

        ctx_menu_add(app, -1, "P.到前书签", "Shift+F6", can_flag(ALGUI_CODE_ACT_PREV_BOOKMARK),
            [&app, ce]() { (void)jump_bookmark_cmd(app, ce, false); });
        ctx_menu_add(app, -1, "N.到后书签", "F6", can_flag(ALGUI_CODE_ACT_NEXT_BOOKMARK),
            [&app, ce]() { (void)jump_bookmark_cmd(app, ce, true); });
        ctx_menu_add(app, -1, "K.书签跳转...", "Ctrl+F7", 0,
            [&app]() { open_bookmark_jump_dialog(app, true); });

        algui_menu_add_separator(m, -1);

        const int32_t bp_id = ctx_menu_add(app, -1, "T.设置或清除断点", "F9",
            ALGUI_MENU_ITEM_CHECK | (info.row < 0 ? ALGUI_MENU_ITEM_DISABLED : 0),
            [&app, ce]() { toggle_breakpoint_cmd(app, ce); });
        if (bp_id >= 0) algui_menu_set_item_check(m, bp_id, (rflags & ALGUI_CODE_ROW_BREAKPOINT) ? 1 : 0);

        ctx_menu_add(app, -1, "A.条件断点...", "Ctrl+F9", 0,
            [&app]() { open_cond_breakpoint_dialog(app, true); });
        ctx_menu_add(app, -1, "C.清除所有断点", "Ctrl+Shift+F9",
            can_flag(ALGUI_CODE_ACT_CLEAR_ALL_BREAKPOINTS),
            [&app, ce]() { clear_all_breakpoints_cmd(app, ce); });

        algui_menu_add_separator(m, -1);

        const bool paused = is_debug_session_paused(app) && has_debug_exec_location(app);
        ctx_menu_add(app, -1, "G.到现行执行位置", "Ctrl+.",
            paused ? 0 : can_flag(ALGUI_CODE_ACT_GOTO_EXEC_ROW),
            [&app, exec_act, paused]() {
                if (paused) execute_ide_accel_command(app, IDE_CMD_GOTO_EXEC_ROW);
                else exec_act(ALGUI_CODE_ACT_GOTO_EXEC_ROW, 0, "已定位到现行执行位置");
            });

        return algui_menu_popup(m, info.window_x, info.window_y);
    }

    // 2) 常量表 -> 原版 e.exe MENU 610
    if (tab_key == "code:constants" || info.decl_kind == ALGUI_CODE_DECL_CONSTANT) {
        ctx_menu_add(app, -1, "增强编辑常量 (多行 / 导入文本 / JSON)...", "", edit_flags,
            [&app, ce, row = info.row]() { (void)open_enhanced_constant_editor_dialog(app, ce, row, true); });
        ctx_menu_add(app, -1, "X.新长文本常量...", "", edit_flags,
            [&app]() { insert_long_text_constant_cmd(app); });
        ctx_menu_add(app, -1, "N.新常量", "Ctrl+N", edit_flags,
            [&app]() { insert_current_unit_cmd(app); });
        ctx_menu_add(app, -1, "导入资源...", "", edit_flags,
            [&app]() { (void)open_batch_import_resources_dialog(app, true); });
        algui_menu_add_separator(m, -1);
        ctx_menu_add(app, -1, "U.撤消", "Ctrl+Z", edit_flags, [ce]() { (void)algui_code_editor_undo(ce); });
        ctx_menu_add(app, -1, "R.重复", "Ctrl+Y", edit_flags, [ce]() { (void)algui_code_editor_redo(ce); });
        ctx_menu_add(app, -1, "C.复制", "Ctrl+C", 0, [&app]() { edit_clipboard_copy(app); });
        ctx_menu_add(app, -1, "T.剪切", "Ctrl+X", edit_flags, [&app]() { edit_clipboard_cut(app); });
        ctx_menu_add(app, -1, "P.粘贴", "Ctrl+V", edit_flags, [&app]() { edit_clipboard_paste(app); });
        ctx_menu_add(app, -1, "F.全选", "Ctrl+A", 0, [&app]() { edit_select_all(app); });
        algui_menu_add_separator(m, -1);
        ctx_menu_add(app, -1, "E.删除行", "F10", can_flag(ALGUI_CODE_ACT_DELETE_LINE),
            [exec_act]() { exec_act(ALGUI_CODE_ACT_DELETE_LINE, 0, "已删除当前常量行"); });
        ctx_menu_add(app, -1, "I.插入新行", "Ins", can_flag(ALGUI_CODE_ACT_INSERT_NEW_LINE),
            [exec_act]() { exec_act(ALGUI_CODE_ACT_INSERT_NEW_LINE, 0, "已插入新常量行"); });
        return algui_menu_popup(m, info.window_x, info.window_y);
    }

    // 2b) 图片与声音资源表
    if (tab_key == "code:resources" || info.decl_kind == ALGUI_CODE_DECL_RESOURCE) {
        const uint32_t row_res_id = resolve_resource_id_at_row(app, ce, info.row);
        if (row_res_id != 0u) {
            ctx_menu_add(app, -1, "编辑/替换资源...", "", edit_flags,
                [&app, row_res_id]() { (void)open_image_res_prop_dialog(app, true, nullptr, row_res_id); });
        }
        ctx_menu_add(app, -1, "导入资源...", "", edit_flags,
            [&app]() { (void)open_batch_import_resources_dialog(app, true); });
        algui_menu_add_separator(m, -1);
        ctx_menu_add(app, -1, "U.撤消", "Ctrl+Z", edit_flags, [ce]() { (void)algui_code_editor_undo(ce); });
        ctx_menu_add(app, -1, "R.重复", "Ctrl+Y", edit_flags, [ce]() { (void)algui_code_editor_redo(ce); });
        ctx_menu_add(app, -1, "C.复制", "Ctrl+C", 0, [&app]() { edit_clipboard_copy(app); });
        ctx_menu_add(app, -1, "T.剪切", "Ctrl+X", edit_flags, [&app]() { edit_clipboard_cut(app); });
        ctx_menu_add(app, -1, "P.粘贴", "Ctrl+V", edit_flags, [&app]() { edit_clipboard_paste(app); });
        ctx_menu_add(app, -1, "F.全选", "Ctrl+A", 0, [&app]() { edit_select_all(app); });
        algui_menu_add_separator(m, -1);
        if (row_res_id != 0u) {
            ctx_menu_add(app, -1, "E.删除当前资源", "F10", edit_flags,
                [&app, row_res_id]() {
                    std::string err;
                    if (core::delete_binary_resource(app.project_doc.raw, row_res_id, err)) {
                        app.project_doc.dirty = true;
                        populate_program_tree(app);
                        reload_open_resources_tab(app);
                        show_ide_toast(app, "已删除资源");
                    } else {
                        log_out(app, ALG_CONSOLE_ERROR, "删除资源失败: " + err);
                    }
                });
        } else {
            ctx_menu_add(app, -1, "E.删除行", "F10", can_flag(ALGUI_CODE_ACT_DELETE_LINE),
                [exec_act]() { exec_act(ALGUI_CODE_ACT_DELETE_LINE, 0, "已删除当前资源行"); });
        }
        return algui_menu_popup(m, info.window_x, info.window_y);
    }

    // 3) 程序集代码页 / 声明表正文 -> 原版 e.exe MENU 236
    const bool is_special_decl_page =
        (tab_key == "code:globals" || tab_key == "code:datatypes" ||
         tab_key == "code:dll" || tab_key == "code:resources");
    switch (info.decl_kind) {
        case ALGUI_CODE_DECL_LOCAL:
            ctx_menu_add(app, -1, "N.新局部变量", "Ctrl+L", can_flag(ALGUI_CODE_ACT_INSERT_LOCAL_VAR),
                [exec_act]() { exec_act(ALGUI_CODE_ACT_INSERT_LOCAL_VAR, 0, "已插入新局部变量"); });
            ctx_menu_add(app, -1, "新子程序", "Ctrl+N", 0,
                [&app]() { insert_current_unit_cmd(app); });
            break;
        case ALGUI_CODE_DECL_PARAM:
            ctx_menu_add(app, -1, "N.新参数", "", can_flag(ALGUI_CODE_ACT_INSERT_PARAM),
                [exec_act]() { exec_act(ALGUI_CODE_ACT_INSERT_PARAM, 0, "已插入新子程序参数"); });
            ctx_menu_add(app, -1, "L.新局部变量", "Ctrl+L", can_flag(ALGUI_CODE_ACT_INSERT_LOCAL_VAR),
                [exec_act]() { exec_act(ALGUI_CODE_ACT_INSERT_LOCAL_VAR, 0, "已插入新局部变量"); });
            break;
        case ALGUI_CODE_DECL_ASSEMBLY_VAR:
            ctx_menu_add(app, -1, "N.新程序集变量", "", can_flag(ALGUI_CODE_ACT_INSERT_DECL_AFTER),
                [exec_act]() { exec_act(ALGUI_CODE_ACT_INSERT_DECL_AFTER, 0, "已插入新程序集变量"); });
            ctx_menu_add(app, -1, "新子程序", "Ctrl+N", 0,
                [&app]() { insert_current_unit_cmd(app); });
            if (const auto* cur_asm = find_assembly_for_editor(app, ce); cur_asm && cur_asm->IsClass()) {
                size_t cur_ai = std::string::npos;
                for (size_t i = 0; i < app.project_doc.raw.program.assemblies.size(); ++i) {
                    if (&app.project_doc.raw.program.assemblies[i] == cur_asm) { cur_ai = i; break; }
                }
                if (cur_ai != std::string::npos) {
                    const std::string mname = extract_class_member_name_at_row(ce, info.row);
                    algui_menu_add_separator(m, -1);
                    if (!mname.empty()) {
                        const std::string lbl = "为成员「" + mname + "」生成 取/置 访问方法";
                        ctx_menu_add(app, -1, lbl.c_str(), "", edit_flags,
                            [&app, cur_ai, mname]() { generate_class_accessors_cmd(app, cur_ai, mname, true, true); });
                    }
                    ctx_menu_add(app, -1, "为本类全部成员一键生成访问方法", "", edit_flags,
                        [&app, cur_ai]() { generate_class_accessors_cmd(app, cur_ai, {}, true, true); });
                }
            }
            break;
        case ALGUI_CODE_DECL_GLOBAL:
            ctx_menu_add(app, -1, "N.新全局变量", "Ctrl+G", 0,
                [&app]() { insert_global_var_cmd(app); });
            break;
        case ALGUI_CODE_DECL_DATA_TYPE:
        case ALGUI_CODE_DECL_MEMBER:
            ctx_menu_add(app, -1, "N.新数据成员", "", can_flag(ALGUI_CODE_ACT_INSERT_DECL_AFTER),
                [exec_act]() { exec_act(ALGUI_CODE_ACT_INSERT_DECL_AFTER, 0, "已插入新数据类型成员"); });
            ctx_menu_add(app, -1, "新数据类型", "Ctrl+N", 0,
                [&app]() { insert_current_unit_cmd(app); });
            break;
        case ALGUI_CODE_DECL_DLL_CMD:
        case ALGUI_CODE_DECL_DLL_LIB:
        case ALGUI_CODE_DECL_DLL_API:
        case ALGUI_CODE_DECL_DLL_PARAM:
            ctx_menu_add(app, -1, "N.新动态库参数", "", can_flag(ALGUI_CODE_ACT_INSERT_DECL_AFTER),
                [exec_act]() { exec_act(ALGUI_CODE_ACT_INSERT_DECL_AFTER, 0, "已插入新动态库参数"); });
            ctx_menu_add(app, -1, "新动态库命令", "Ctrl+N", 0,
                [&app]() { insert_current_unit_cmd(app); });
            break;
        default:
            if (tab_key == "code:globals") {
                ctx_menu_add(app, -1, "N.新全局变量", "Ctrl+G", 0,
                    [&app]() { insert_global_var_cmd(app); });
            } else if (tab_key == "code:datatypes") {
                ctx_menu_add(app, -1, "N.新数据类型", "Ctrl+N", 0,
                    [&app]() { insert_current_unit_cmd(app); });
            } else if (tab_key == "code:dll") {
                ctx_menu_add(app, -1, "N.新动态库命令", "Ctrl+N", 0,
                    [&app]() { insert_current_unit_cmd(app); });
            } else {
                ctx_menu_add(app, -1, is_special_decl_page ? "N.新现行组件" : "N.新子程序", "Ctrl+N", 0,
                    [&app]() { insert_current_unit_cmd(app); });
                if (!is_special_decl_page) {
                    ctx_menu_add(app, -1, "L.新局部变量", "Ctrl+L", can_flag(ALGUI_CODE_ACT_INSERT_LOCAL_VAR),
                        [exec_act]() { exec_act(ALGUI_CODE_ACT_INSERT_LOCAL_VAR, 0, "已插入新局部变量"); });
                }
            }
            break;
    }

    algui_menu_add_separator(m, -1);

    ctx_menu_add(app, -1, "U.撤消", "Ctrl+Z", edit_flags, [ce]() { (void)algui_code_editor_undo(ce); });
    ctx_menu_add(app, -1, "R.重复", "Ctrl+Y", edit_flags, [ce]() { (void)algui_code_editor_redo(ce); });
    ctx_menu_add(app, -1, "C.复制", "Ctrl+C", 0, [&app]() { edit_clipboard_copy(app); });
    ctx_menu_add(app, -1, "T.剪切", "Ctrl+X", edit_flags, [&app]() { edit_clipboard_cut(app); });
    ctx_menu_add(app, -1, "P.粘贴", "Ctrl+V", edit_flags, [&app]() { edit_clipboard_paste(app); });
    ctx_menu_add(app, -1, "F.全选", "Ctrl+A", 0, [&app]() { edit_select_all(app); });

    algui_menu_add_separator(m, -1);

    ctx_menu_add(app, -1, "E.删除行", "F10", can_flag(ALGUI_CODE_ACT_DELETE_LINE),
        [exec_act]() { exec_act(ALGUI_CODE_ACT_DELETE_LINE, 0, "已删除代码行", true); });
    ctx_menu_add(app, -1, "I.插入新行", "Ins", can_flag(ALGUI_CODE_ACT_INSERT_NEW_LINE),
        [exec_act]() { exec_act(ALGUI_CODE_ACT_INSERT_NEW_LINE, 0, "已插入新行"); });
    ctx_menu_add(app, -1, "K.编译当前行", "Shift+Enter", can_flag(ALGUI_CODE_ACT_FORMAT_CURRENT_LINE),
        [exec_act]() { exec_act(ALGUI_CODE_ACT_FORMAT_CURRENT_LINE, 0, "已格式化并检查当前语句行"); });

    if (info.row >= 0 && algui_code_editor_can_expand_params(ce, info.row)) {
        const bool exp = algui_code_editor_is_param_expanded(ce, info.row) != 0;
        const int32_t p_row = info.row;
        const int32_t pid = ctx_menu_add(app, -1, exp ? "收起调用参数表" : "展开调用参数表", "+ / -",
            ALGUI_MENU_ITEM_CHECK,
            [ce, p_row]() { (void)algui_code_editor_toggle_param_expand(ce, p_row); });
        if (pid >= 0) algui_menu_set_item_check(m, pid, exp ? 1 : 0);
    }

    algui_menu_add_separator(m, -1);

    struct BlockItem { int32_t kind; const char* label; bool sep_after; };
    static constexpr BlockItem kBlockItems[] = {
        {ALGUI_CODE_WRAP_IF_ELSE,  "如果",       false},
        {ALGUI_CODE_WRAP_IF_TRUE,  "如果真",     false},
        {ALGUI_CODE_WRAP_SWITCH,   "判断",       true},
        {ALGUI_CODE_WRAP_WHILE,    "判断循环首", false},
        {ALGUI_CODE_WRAP_DO_WHILE, "循环判断首", false},
        {ALGUI_CODE_WRAP_COUNTER,  "计次循环首", false},
        {ALGUI_CODE_WRAP_FOR,      "变量循环首", false},
    };

    const int32_t wrap_sub = algui_menu_add_item(
        m, -1, "L.加到当前块首尾", ALGUI_MENU_ITEM_SUB | can_flag(ALGUI_CODE_ACT_WRAP_BLOCK));
    if (wrap_sub >= 0) {
        for (const auto& bi : kBlockItems) {
            const int32_t bk = bi.kind;
            const char* bl = bi.label;
            ctx_menu_add(app, wrap_sub, bl, "", can_flag(ALGUI_CODE_ACT_WRAP_BLOCK, bk),
                [exec_act, bk, bl]() {
                    const std::string msg = std::string("已将当前行包裹进「") + bl + "」流程块";
                    exec_act(ALGUI_CODE_ACT_WRAP_BLOCK, bk, msg.c_str());
                });
            if (bi.sep_after) algui_menu_add_separator(m, wrap_sub);
        }
    }

    const int32_t conv_sub = algui_menu_add_item(
        m, -1, "H.转换为 ->", ALGUI_MENU_ITEM_SUB | can_flag(ALGUI_CODE_ACT_CONVERT_BLOCK));
    if (conv_sub >= 0) {
        for (const auto& bi : kBlockItems) {
            const int32_t bk = bi.kind;
            const char* bl = bi.label;
            ctx_menu_add(app, conv_sub, bl, "", can_flag(ALGUI_CODE_ACT_CONVERT_BLOCK, bk),
                [exec_act, bk, bl]() {
                    const std::string msg = std::string("已将当前流程块转换为「") + bl + "」";
                    exec_act(ALGUI_CODE_ACT_CONVERT_BLOCK, bk, msg.c_str());
                });
            if (bi.sep_after) algui_menu_add_separator(m, conv_sub);
        }
    }

    ctx_menu_add(app, -1, "W.插入判断分支", "", can_flag(ALGUI_CODE_ACT_INSERT_SWITCH_CASE),
        [exec_act]() { exec_act(ALGUI_CODE_ACT_INSERT_SWITCH_CASE, 0, "已插入新判断分支"); });

    algui_menu_add_separator(m, -1);

    const int32_t move_sub = algui_menu_add_item(m, -1, "R.相对光标移动", ALGUI_MENU_ITEM_SUB);
    if (move_sub >= 0) {
        ctx_menu_add(app, move_sub, "到上一子程序", "Alt+↑", can_flag(ALGUI_CODE_ACT_PREV_SUB),
            [exec_act]() { exec_act(ALGUI_CODE_ACT_PREV_SUB, 0, "已定位到上一子程序"); });
        ctx_menu_add(app, move_sub, "到下一子程序", "Alt+↓", can_flag(ALGUI_CODE_ACT_NEXT_SUB),
            [exec_act]() { exec_act(ALGUI_CODE_ACT_NEXT_SUB, 0, "已定位到下一子程序"); });
        algui_menu_add_separator(m, move_sub);
        ctx_menu_add(app, move_sub, "到前书签", "Shift+F6", can_flag(ALGUI_CODE_ACT_PREV_BOOKMARK),
            [&app, ce]() { (void)jump_bookmark_cmd(app, ce, false); });
        ctx_menu_add(app, move_sub, "到后书签", "F6", can_flag(ALGUI_CODE_ACT_NEXT_BOOKMARK),
            [&app, ce]() { (void)jump_bookmark_cmd(app, ce, true); });
    }

    const int32_t jump_row = info.row;
    const int32_t jump_col = info.column;
    int32_t jump_byte = -1;
    if (info.struct_size >= offsetof(algui_code_context_info, byte_offset) + sizeof(info.byte_offset)) {
        jump_byte = info.byte_offset;
    }
    if (jump_byte < 0 && jump_row >= 0) {
        int32_t ar = -1, ac = -1;
        if (algui_code_editor_active_cell(ce, &ar, &ac) && ar == jump_row && ac == std::max(0, jump_col)) {
            jump_byte = algui_code_editor_active_caret_byte(ce);
        }
    }
    if (jump_byte < 0 && jump_row >= 0) {
        algui_code_hover_info hi{};
        hi.struct_size = sizeof(hi);
        if (algui_code_editor_hit_test(ce, info.window_x - 2.0f, info.window_y - 2.0f, &hi) &&
            hi.on_heading == 0 && hi.row == jump_row && hi.column == std::max(0, jump_col)) {
            jump_byte = hi.byte_offset;
        }
    }
    ctx_menu_add(app, -1, "S.跳转到定义处", "Ctrl+B", jump_row < 0 ? ALGUI_MENU_ITEM_DISABLED : 0,
        [&app, ce, jump_row, jump_col, jump_byte]() {
            (void)jump_to_definition_at_row(app, ce, jump_row, jump_col, jump_byte, false);
        });
    ctx_menu_add(app, -1, "查看命令/符号说明", "F1", jump_row < 0 ? ALGUI_MENU_ITEM_DISABLED : 0,
        [&app, ce, jump_row, jump_col, jump_byte]() {
            if (jump_row >= 0) {
                (void)show_context_help_at_cell(app, ce, jump_row, std::max(0, jump_col), jump_byte, true);
            } else {
                (void)show_context_help_cmd(app);
            }
        });
    ctx_menu_add(app, -1, "J.到对应窗口", "Ctrl+U", 0,
        [&app]() { switch_form_and_code_cmd(app); });

    algui_menu_add_separator(m, -1);

    ctx_menu_add(app, -1, "A.收缩", "", can_flag(ALGUI_CODE_ACT_FOLD_ENCLOSING),
        [exec_act]() { exec_act(ALGUI_CODE_ACT_FOLD_ENCLOSING, 0, "已收缩当前块"); });
    ctx_menu_add(app, -1, "X.展开子程序", "", can_flag(ALGUI_CODE_ACT_UNFOLD_ENCLOSING),
        [exec_act]() { exec_act(ALGUI_CODE_ACT_UNFOLD_ENCLOSING, 0, "已展开当前块"); });
    ctx_menu_add(app, -1, "D.展开所有子程序", "", 0,
        [&app, ce]() { algui_code_editor_fold_all(ce, 0); sync_status_and_title(app, "已展开全部子程序与流程块"); });
    ctx_menu_add(app, -1, "Q.收缩所有子程序", "", 0,
        [&app, ce]() { algui_code_editor_fold_all(ce, 1); sync_status_and_title(app, "已收缩全部子程序与流程块"); });
    ctx_menu_add(app, -1, "G.屏蔽", "Ctrl+K", can_flag(ALGUI_CODE_ACT_COMMENT_LINES),
        [exec_act]() { exec_act(ALGUI_CODE_ACT_COMMENT_LINES, 0, "已屏蔽选中代码行"); });
    ctx_menu_add(app, -1, "B.解除屏蔽", "Ctrl+M", can_flag(ALGUI_CODE_ACT_UNCOMMENT_LINES),
        [exec_act]() { exec_act(ALGUI_CODE_ACT_UNCOMMENT_LINES, 0, "已解除选中代码行屏蔽"); });

    return algui_menu_popup(m, info.window_x, info.window_y);
}

} // namespace easycore_ide
