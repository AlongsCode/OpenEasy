#include "ide_app.hpp"
#include "dialogs_assets.h"
#include "dialogs_ide.h"
#include "ide_universal_designer.hpp"
#include "ide_core/ide_resource_utils.hpp"
#include "ide_core/ide_text_utils.hpp"
#include "ide_core/ide_universal_symbols.hpp"

#include <cstring>
#include <fstream>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>

namespace easycore_ide {

void reload_open_constants_tab(IdeApp& app);

//  1) 常量多行 / JSON 增强编辑窗口

std::unique_ptr<DialogSession> open_enhanced_constant_editor_dialog(IdeApp& app, alg_widget ce, int32_t row, bool show) {
    if (!ce || row < 0) return nullptr;
    // 若常量表存在未提交的内联改名/新建行，先同步到 project_doc.raw，避免按名查找落空或回写丢失挂起编辑
    if (app.has_loaded_project && !is_debug_readonly(app) && !app.safe_view_only) {
        for (const auto& d : app.doc_list) {
            if (d.kind == DocTabInfo::Kind::Code && d.key == "code:constants" &&
                d.editor == ce && d.dirty) {
                (void)sync_all_code_editors_to_doc(app);
                break;
            }
        }
    }
    const char* cname_raw = algui_code_editor_cell_text(ce, row, 0);
    const char* cval_raw = algui_code_editor_cell_text(ce, row, 1);
    const std::string const_name = cname_raw ? std::string(core::trim_ascii_sv(cname_raw)) : std::string{};
    std::string init_val;
    bool loaded_from_project = false;
    bool loaded_as_text = true;
    bool was_long_text = false;
    if (!const_name.empty()) {
        for (const auto& c : app.project_doc.raw.resource.constants) {
            if (!c.hidden && c.kind == edk::ids::ResourceKind::Constant && c.name == const_name) {
                loaded_from_project = true;
                was_long_text = (c.type & eobjparse::sections::kConstantLongTextFlag) != 0u;
                using CVK = eobjparse::sections::ConstantValue::Kind;
                if (c.decodedValue.kind == CVK::Text) {
                    init_val = ec::core::strip_nul(c.decodedValue.text);
                    loaded_as_text = true;
                } else if (c.decodedValue.kind == CVK::Empty) {
                    init_val.clear();
                    loaded_as_text = true;
                } else {
                    init_val = ec::core::format_constant_display(c);
                    loaded_as_text = false;
                }
                break;
            }
        }
    }
    bool had_quotes = false;
    if (!loaded_from_project) {
        init_val = cval_raw ? std::string(cval_raw) : std::string{};
        std::string_view sv(init_val);
        while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t')) sv.remove_prefix(1);
        while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t')) sv.remove_suffix(1);
        if (core::is_constant_length_placeholder(sv)) {
            init_val.clear();
            was_long_text = true;
        } else if (sv.size() >= 2 && sv.front() == '"' && sv.back() == '"') {
            had_quotes = true;
            init_val = std::string(sv.substr(1, sv.size() - 2));
        } else if (sv.starts_with("“") && sv.ends_with("”") && sv.size() >= 6) {
            had_quotes = true;
            init_val = std::string(sv.substr(3, sv.size() - 6));
        }
    }

    static constexpr const char* kJson = R"json({
  "children": [
    {
      "type": "column",
      "class": "dlg-root",
      "children": [
        {
          "type": "row",
          "class": "dlg-row",
          "children": [
            { "type": "label", "id": "ce_header", "class": "dlg-label", "text": "常量增强编辑", "style": { "flex": "1" } },
            { "type": "button", "class": "dlg-btn", "text": "导入文本(&I)...", "command": "import_txt", "style": { "width": "98px" } },
            { "type": "button", "class": "dlg-btn", "text": "JSON 美化", "command": "json_pretty", "style": { "width": "80px" } },
            { "type": "button", "class": "dlg-btn", "text": "JSON 压缩", "command": "json_minify", "style": { "width": "80px" } },
            { "type": "button", "class": "dlg-btn", "text": "校验 JSON", "command": "json_check", "style": { "width": "80px" } },
            { "type": "button", "class": "dlg-btn", "text": "去首尾空白", "command": "trim", "style": { "width": "84px" } }
          ]
        },
        { "type": "edit_box", "id": "ce_text", "class": "dlg-memo", "style": { "flex": "1" } },
        { "type": "box", "class": "dlg-sep" },
        {
          "type": "row",
          "class": "dlg-footer-split",
          "children": [
            { "type": "label", "id": "ce_status", "class": "dlg-hint", "text": "", "style": { "flex": "1" } },
            { "type": "button", "class": "dlg-btn-primary", "text": "写回常量表", "command": "ok", "style": { "width": "94px" } },
            { "type": "button", "class": "dlg-btn", "text": "取消", "command": "cancel", "style": { "width": "66px" } }
          ]
        }
      ]
    }
  ]
})json";

    struct State {
        IdeApp* app = nullptr;
        alg_widget ce = 0;
        int32_t row = -1;
        std::string const_name;
        std::string initial_val;
        bool had_quotes = false;
        bool loaded_as_text = true;
        bool was_long_text = false;
        alg_widget editor = 0;
        alg_widget status_lbl = 0;
        std::shared_ptr<bool> alive = std::make_shared<bool>(true);

        void sync_stats(const std::string& extra = {}) {
            if (!status_lbl || !editor) return;
            const std::string txt = alg_widget_get_text(editor);
            int32_t lines = 1;
            for (char ch : txt) if (ch == '\n') ++lines;
            std::string s = "UTF-8 字节数：" + std::to_string(txt.size()) + "  ·  行数：" + std::to_string(lines);
            if (!extra.empty()) s += "  ·  " + extra;
            alg_widget_set_text(status_lbl, s.c_str());
            alg_widget_invalidate(status_lbl);
        }
    };
    auto* st = new State{&app, ce, row, const_name, init_val, had_quotes, loaded_as_text, was_long_text};

    const std::string title = const_name.empty()
        ? "常量多行 / JSON 增强编辑"
        : ("常量多行 / JSON 增强编辑 — #" + const_name);

    return open_inline_decl_dialog(
        app, title.c_str(), 780, 480, true, kJson,
        [st, init_val](DialogSession& sess) {
            st->editor = sess.find("ce_text");
            st->status_lbl = sess.find("ce_status");
            if (alg_widget h = sess.find("ce_header")) {
                const std::string ht = st->const_name.empty()
                    ? "当前常量值（支持导入文本、多行与 JSON）"
                    : ("常量名：#" + st->const_name);
                alg_widget_set_text(h, ht.c_str());
            }
            if (st->editor) {
                alg_widget_set_text(st->editor, init_val.c_str());
                alg_widget_set_focus(st->editor);
                algui::EditBox(st->editor).on_change(
                    [](alg_widget, void* u) {
                        if (auto* s = static_cast<State*>(u)) s->sync_stats();
                    },
                    st);
            }
            st->sync_stats();
            sess.cleanup = [st] {
                *st->alive = false;
                delete st;
            };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (!st->editor) return;
            if (std::strcmp(cmd, "import_txt") == 0 && st->app) {
                auto alive = st->alive;
                open_ide_file_dialog(
                    *st->app, ALGUI_FILE_DLG_OPEN, "导入文本文件",
                    "文本文件 (*.txt;*.json;*.md;*.xml;*.ini;*.sql;*.csv)|*.txt;*.json;*.md;*.xml;*.ini;*.sql;*.csv|所有文件 (*.*)|*.*",
                    [st, alive](const std::string& p) {
                        if (!alive || !*alive || p.empty() || !st->editor) return;
                        std::ifstream ifs(core::utf8_to_fs_path(p), std::ios::binary | std::ios::ate);
                        if (!ifs) {
                            st->sync_stats("无法打开文件：" + p);
                            return;
                        }
                        const std::streamoff sz = ifs.tellg();
                        if (sz < 0) {
                            st->sync_stats("无法读取文件大小：" + p);
                            return;
                        }
                        ifs.seekg(0, std::ios::beg);
                        try {
                            std::string raw(static_cast<size_t>(sz), '\0');
                            if (sz > 0) {
                                if (!ifs.read(raw.data(), sz)) {
                                    st->sync_stats("读取文件失败：" + p);
                                    return;
                                }
                                raw.resize(static_cast<size_t>(ifs.gcount()));
                            }
                            std::string detected_enc;
                            std::string content = core::decode_imported_text_file_owned(std::move(raw), &detected_enc);
                            alg_widget_set_text(st->editor, content.c_str());
                            std::string().swap(content);
                            st->was_long_text = true;
                            st->sync_stats("已导入文本文件 (" + detected_enc + ")");
                        } catch (const std::bad_alloc&) {
                            st->sync_stats("内存不足，无法导入该文本文件");
                        } catch (const std::length_error&) {
                            st->sync_stats("文本过长，无法导入该文本文件");
                        }
                    },
                    true, sess.win);
            } else if (std::strcmp(cmd, "json_pretty") == 0 || std::strcmp(cmd, "json_minify") == 0 ||
                std::strcmp(cmd, "json_check") == 0) {
                const std::string cur = alg_widget_get_text(st->editor);
                std::string formatted, err;
                const bool minify = (std::strcmp(cmd, "json_minify") == 0);
                if (core::format_json_text(cur, minify, formatted, err)) {
                    if (std::strcmp(cmd, "json_check") != 0) {
                        alg_widget_set_text(st->editor, formatted.c_str());
                    }
                    st->sync_stats("JSON 语法校验通过 ✓");
                } else {
                    st->sync_stats(err);
                }
            } else if (std::strcmp(cmd, "trim") == 0) {
                std::string cur = alg_widget_get_text(st->editor);
                while (!cur.empty() && (cur.front() == ' ' || cur.front() == '\t' || cur.front() == '\r' || cur.front() == '\n')) cur.erase(cur.begin());
                while (!cur.empty() && (cur.back() == ' ' || cur.back() == '\t' || cur.back() == '\r' || cur.back() == '\n')) cur.pop_back();
                alg_widget_set_text(st->editor, cur.c_str());
                st->sync_stats("已去除首尾空白");
            } else if (std::strcmp(cmd, "ok") == 0 && st->app) {
                if (is_debug_readonly(*st->app) || st->app->safe_view_only) {
                    st->sync_stats("当前为只读模式，无法写回常量");
                    return;
                }
                const std::string new_val = alg_widget_get_text(st->editor);
                // 若原常量为数值/逻辑/日期时间且内容未修改，直接关闭避免误转成文本常量
                if (!st->loaded_as_text && new_val == st->initial_val) {
                    sess.request_close();
                    return;
                }
                auto find_const_idx = [&](const eobjparse::Project& proj) -> int64_t {
                    if (st->const_name.empty()) return -1;
                    for (size_t i = 0; i < proj.resource.constants.size(); ++i) {
                        const auto& c = proj.resource.constants[i];
                        if (!c.hidden && c.kind == edk::ids::ResourceKind::Constant && c.name == st->const_name) {
                            return static_cast<int64_t>(i);
                        }
                    }
                    return -1;
                };
                int64_t idx = find_const_idx(st->app->project_doc.raw);
                if (idx < 0 && !st->const_name.empty()) {
                    (void)sync_all_code_editors_to_doc(*st->app);
                    idx = find_const_idx(st->app->project_doc.raw);
                }
                auto& raw = st->app->project_doc.raw;
                if (idx < 0 && ensure_project_doc_ready(*st->app)) {
                    // 未命名或刚插入的常量行：自动补齐唯一名称并创建新常量条目
                    std::string cname = st->const_name;
                    if (cname.empty()) {
                        cname = core::generate_unique_res_name(raw, edk::ids::ResourceKind::Constant, "常量");
                    }
                    uint32_t max_serial = raw.program.allocatedId;
                    for (const auto& existing_c : raw.resource.constants) {
                        const uint32_t low = existing_c.id & 0x00FFFFFFu;
                        if (low >= max_serial) max_serial = low + 1u;
                    }
                    if (max_serial == 0u) max_serial = 1u;
                    eobjparse::sections::ResourceConstant rc;
                    rc.id = edk::ids::SetLow24((1u << 28u) | edk::ids::kKindResource, max_serial);
                    raw.program.allocatedId = max_serial + 1u;
                    rc.kind = edk::ids::ResourceKind::Constant;
                    rc.type = 0u;
                    rc.hidden = false;
                    rc.name = cname;
                    rc.complete = true;
                    st->const_name = cname;
                    raw.resource.constants.push_back(std::move(rc));
                    raw.resource.present = true;
                    idx = static_cast<int64_t>(raw.resource.constants.size() - 1u);
                }
                if (idx >= 0) {
                    auto apply_to = [&](eobjparse::sections::ResourceConstant& c) {
                        const bool is_long =
                            st->was_long_text || core::constant_text_uses_length_placeholder(new_val);
                        if (is_long) c.type |= eobjparse::sections::kConstantLongTextFlag;
                        else c.type &= static_cast<uint16_t>(~eobjparse::sections::kConstantLongTextFlag);
                        c.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Text;
                        c.decodedValue.text = new_val;
                        c.decodedValue.textHasNul = true;
                        c.decodedValue.textLengthZero = false;
                        c.rawBody.clear();
                        c.rawValue = eobjparse::sections::EncodeConstantValue(c.decodedValue, raw.Charset());
                    };
                    if (raw.systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp &&
                        !raw.resource.forms.empty()) {
                        eobjparse::Project staged;
                        staged.program.allocatedId = raw.program.allocatedId;
                        staged.resource.forms = raw.resource.forms;
                        staged.resource.constants = raw.resource.constants;
                        apply_to(staged.resource.constants[static_cast<size_t>(idx)]);
                        for (size_t fi = 0; fi < staged.resource.forms.size(); ++fi) {
                            const auto& f = staged.resource.forms[fi];
                            if (!eobjparse::universal::style(staged.resource, f) ||
                                !core::sync_universal_form(staged, fi, st->app->sdk_meta)) {
                                st->sync_stats("校验失败：" + f.name + " 的布局或样式无效，请检查 JSON / CSS");
                                return;
                            }
                        }
                        raw.program.allocatedId = staged.program.allocatedId;
                        raw.resource.forms = std::move(staged.resource.forms);
                        raw.resource.constants = std::move(staged.resource.constants);
                        raw.resource.rawConstantCollection.clear();
                        st->app->project_doc.dirty = true;
                        reload_open_constants_tab(*st->app);
                        universal::sync(*st->app);
                    } else {
                        apply_to(raw.resource.constants[static_cast<size_t>(idx)]);
                        raw.resource.rawConstantCollection.clear();
                        st->app->project_doc.dirty = true;
                        populate_program_tree(*st->app);
                        reload_open_constants_tab(*st->app);
                    }
                    show_ide_toast(*st->app, "已写回常量 #" + st->const_name + "（" + std::to_string(new_val.size()) + " 字节）");
                } else {
                    show_ide_toast(*st->app, "请先保存该常量名称后再使用增强写回", 2);
                }
                sess.request_close();
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show);
}

//  2) 长文本常量：导入/显示长文本对话框（双击常量值列触发，写回原常量并保留长文本标记）

std::unique_ptr<DialogSession> open_long_text_constant_dialog(
    IdeApp& app, alg_widget ce, int32_t row, bool show) {
    if (!ce || row < 0) return nullptr;
    if (app.has_loaded_project && !is_debug_readonly(app) && !app.safe_view_only) {
        for (const auto& d : app.doc_list) {
            if (d.kind == DocTabInfo::Kind::Code && d.key == "code:constants" &&
                d.editor == ce && d.dirty) {
                (void)sync_all_code_editors_to_doc(app);
                break;
            }
        }
    }
    const char* cname_raw = algui_code_editor_cell_text(ce, row, 0);
    const std::string const_name = cname_raw ? std::string(core::trim_ascii_sv(cname_raw)) : std::string{};
    std::string init_val;
    bool found_const = false;
    using CVK = eobjparse::sections::ConstantValue::Kind;
    if (!const_name.empty()) {
        for (const auto& c : app.project_doc.raw.resource.constants) {
            if (!c.hidden && c.kind == edk::ids::ResourceKind::Constant && c.name == const_name) {
                found_const = true;
                if (c.decodedValue.kind == CVK::Text) {
                    init_val = ec::core::strip_nul(c.decodedValue.text);
                    // 旧版文本常量导入曾把 GBK 原文直接当 UTF-8 保存，打开时自动按原编码修复显示
                    if (!init_val.empty()) {
                        std::string enc;
                        std::string fixed = core::decode_imported_text_file(init_val, &enc);
                        if (enc != "UTF-8" && enc != "UTF-8 BOM" && !fixed.empty()) {
                            log_out(app, ALG_CONSOLE_INFO,
                                    "已自动修复常量 #" + const_name + " 的文本编码（" + enc + " → UTF-8）");
                            init_val = std::move(fixed);
                        }
                    }
                }
                break;
            }
        }
    }
    if (!found_const) {
        const char* cval_raw = algui_code_editor_cell_text(ce, row, 1);
        std::string_view sv = cval_raw ? core::trim_ascii_sv(cval_raw) : std::string_view{};
        if (!core::is_constant_length_placeholder(sv) && sv.size() >= 2 &&
            sv.front() == '"' && sv.back() == '"') {
            init_val = std::string(sv.substr(1, sv.size() - 2));
        }
    }
    return open_long_text_dialog(
        app, show, nullptr, init_val,
        [&app, const_name](const std::string& new_val) {
            if (is_debug_readonly(app) || app.safe_view_only) return;
            const std::string cname = const_name;
            auto find_idx = [&](const eobjparse::Project& proj) -> int64_t {
                if (cname.empty()) return -1;
                for (size_t i = 0; i < proj.resource.constants.size(); ++i) {
                    const auto& c = proj.resource.constants[i];
                    if (!c.hidden && c.kind == edk::ids::ResourceKind::Constant && c.name == cname) {
                        return static_cast<int64_t>(i);
                    }
                }
                return -1;
            };
            auto& raw = app.project_doc.raw;
            int64_t idx = find_idx(raw);
            if (idx < 0 && !cname.empty()) {
                (void)sync_all_code_editors_to_doc(app);
                idx = find_idx(raw);
            }
            if (idx < 0) {
                show_ide_toast(app, "未找到常量 #" + cname, 2);
                return;
            }
            auto apply_to = [&](eobjparse::sections::ResourceConstant& c) {
                c.type |= eobjparse::sections::kConstantLongTextFlag;
                c.decodedValue.kind = CVK::Text;
                c.decodedValue.text = new_val;
                c.decodedValue.textHasNul = true;
                c.decodedValue.textLengthZero = false;
                c.rawBody.clear();
                c.rawValue = eobjparse::sections::EncodeConstantValue(c.decodedValue, raw.Charset());
                c.complete = true;
            };
            if (raw.systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp &&
                !raw.resource.forms.empty()) {
                eobjparse::Project staged;
                staged.program.allocatedId = raw.program.allocatedId;
                staged.resource.forms = raw.resource.forms;
                staged.resource.constants = raw.resource.constants;
                apply_to(staged.resource.constants[static_cast<size_t>(idx)]);
                for (size_t fi = 0; fi < staged.resource.forms.size(); ++fi) {
                    const auto& f = staged.resource.forms[fi];
                    if (!eobjparse::universal::style(staged.resource, f) ||
                        !core::sync_universal_form(staged, fi, app.sdk_meta)) {
                        show_ide_toast(app, "校验失败：" + f.name + " 的布局或样式无效", 2);
                        log_out(app, ALG_CONSOLE_WARN,
                                "长文本常量 #" + cname + " 写回被拒绝：窗体 " + f.name + " 布局或样式无效");
                        return;
                    }
                }
                raw.program.allocatedId = staged.program.allocatedId;
                raw.resource.forms = std::move(staged.resource.forms);
                raw.resource.constants = std::move(staged.resource.constants);
                raw.resource.rawConstantCollection.clear();
                app.project_doc.dirty = true;
                reload_open_constants_tab(app);
                universal::sync(app);
            } else {
                apply_to(raw.resource.constants[static_cast<size_t>(idx)]);
                raw.resource.rawConstantCollection.clear();
                app.project_doc.dirty = true;
                populate_program_tree(app);
                reload_open_constants_tab(app);
            }
            show_ide_toast(app, "已写回长文本常量 #" + cname + "（" + std::to_string(new_val.size()) + " 字节）");
        },
        "请输入长文本常量");
}

} // namespace easycore_ide
