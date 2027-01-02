#include "ide_core/ide_ai_agent_internal.hpp"

#include "easy_lang/ui_dsl.hpp"
#include "ec_core/ec_formatter.h"
#include "ide_core/ide_designer_ops.hpp"
#include "ide_core/ide_ez_project_io.hpp"
#include "ide_core/ide_universal_symbols.hpp"
#include "eobjparse/universal_events.hpp"
#include "eobjparse/universal_layout.hpp"

#include <yyjson.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace easycore_ide::core {

using namespace ai_detail;

namespace fs = std::filesystem;

namespace ai_detail {

bool apply_universal_ui_internal(IdeProjectDoc& doc,
                                 size_t form_idx,
                                 const SdkMetadataIndex& sdk,
                                 const AiHostHooks& hooks,
                                 const std::string& layout_json,
                                 const std::string* style_css,
                                 const char* desc,
                                 std::string& out_err) {
    if (hooks.commit_universal_ui) {
        if (!hooks.commit_universal_ui(form_idx, layout_json, style_css, desc, out_err)) {
            if (out_err.empty()) out_err = "宿主提交全平台界面失败。";
            return false;
        }
        return true;
    }
    auto& form = doc.raw.resource.forms[form_idx];
    auto* lc = eobjparse::universal::layout(doc.raw.resource, form);
    if (!lc) {
        out_err = "未找到全平台布局资源常量。";
        return false;
    }
    lc->decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Text;
    lc->decodedValue.text = layout_json;
    lc->complete = true;
    if (style_css != nullptr) {
        auto* sc = eobjparse::universal::style(doc.raw.resource, form);
        if (sc) {
            sc->decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Text;
            sc->decodedValue.text = *style_css;
            sc->complete = true;
        }
    }
    if (!sync_universal_form(doc.raw, form_idx, sdk)) {
        out_err = "同步全平台组件节点到工程失败（请检查 layout_json 结构）。";
        return false;
    }
    doc.dirty = true;
    return true;
}


bool validate_universal_layout_json(std::string_view json_text,
                                    const eobjparse::Project& proj,
                                    const std::string& owner_form_name,
                                    std::string& out_err) {
    constexpr yyjson_read_flag kJsoncReadFlags =
        YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;
    yyjson_read_err rerr{};
    DocPtr doc(yyjson_read_opts(const_cast<char*>(json_text.data()), json_text.size(),
                                kJsoncReadFlags, nullptr, &rerr),
               &yyjson_doc_free);
    if (!doc) {
        out_err = std::string("layout_json 语法错误（字节偏移 ") + std::to_string(rerr.pos) + "）：" +
                  (rerr.msg ? rerr.msg : "无效 JSON");
        return false;
    }
    yyjson_val* root = yyjson_doc_get_root(doc.get());
    if (!yyjson_is_obj(root)) {
        out_err = "layout_json 根节点必须是 JSON 对象。";
        return false;
    }
    yyjson_val* win = yyjson_obj_get(root, "window");
    if (!yyjson_is_obj(win)) {
        out_err = "layout_json 缺少 \"window\" 对象。";
        return false;
    }

    std::vector<std::string> new_initial_pages;
    auto check_initial_page = [&](yyjson_val* obj) {
        if (!yyjson_is_obj(obj)) return;
        if (yyjson_val* ip = yyjson_obj_get(obj, "initialPage"); yyjson_is_str(ip)) {
            std::string t = trim_copy(std::string_view(yyjson_get_str(ip), yyjson_get_len(ip)));
            if (!t.empty()) new_initial_pages.push_back(std::move(t));
        }
        if (yyjson_val* props = yyjson_obj_get(obj, "props"); yyjson_is_obj(props)) {
            if (yyjson_val* ip = yyjson_obj_get(props, "initialPage"); yyjson_is_str(ip)) {
                std::string t = trim_copy(std::string_view(yyjson_get_str(ip), yyjson_get_len(ip)));
                if (!t.empty()) new_initial_pages.push_back(std::move(t));
            }
        }
    };
    check_initial_page(win);

    auto walk = [&](auto&& self, yyjson_val* children, unsigned depth) -> bool {
        if (!children) return true;
        if (depth > 64) {
            out_err = "layout_json 嵌套层数超过上限 64。";
            return false;
        }
        if (!yyjson_is_arr(children)) {
            out_err = "layout_json 中 children 字段必须是数组。";
            return false;
        }
        size_t i = 0, max = 0;
        yyjson_val* node = nullptr;
        yyjson_arr_foreach(children, i, max, node) {
            if (!yyjson_is_obj(node)) {
                out_err = "layout_json 子节点必须是对象。";
                return false;
            }
            yyjson_val* tv = yyjson_obj_get(node, "type");
            if (!yyjson_is_str(tv) || yyjson_get_len(tv) == 0) {
                out_err = "layout_json 子节点缺少非空字符串字段 \"type\"。";
                return false;
            }
            check_initial_page(node);
            if (yyjson_val* sub = yyjson_obj_get(node, "children")) {
                if (!self(self, sub, depth + 1)) return false;
            }
        }
        return true;
    };
    if (!walk(walk, yyjson_obj_get(win, "children"), 0)) return false;

    // 校验 initialPage 不形成页面循环引用
    if (!new_initial_pages.empty()) {
        eobjparse::universal::InitialPages graph;
        auto collect_links = [&](const std::string& form_name, const std::string& text) {
            DocPtr d(yyjson_read(text.data(), text.size(), kJsoncReadFlags), &yyjson_doc_free);
            if (!d) return;
            yyjson_val* w = yyjson_obj_get(yyjson_doc_get_root(d.get()), "window");
            auto visit = [&](auto&& self, yyjson_val* obj, unsigned depth) -> void {
                if (!yyjson_is_obj(obj) || depth > 64) return;
                for (yyjson_val* holder : {obj, yyjson_obj_get(obj, "props")}) {
                    if (yyjson_is_obj(holder)) {
                        if (yyjson_val* ip = yyjson_obj_get(holder, "initialPage"); yyjson_is_str(ip)) {
                            graph.link(form_name, std::string(yyjson_get_str(ip), yyjson_get_len(ip)));
                        }
                    }
                }
                if (yyjson_val* arr = yyjson_obj_get(obj, "children"); yyjson_is_arr(arr)) {
                    size_t i = 0, m = 0;
                    yyjson_val* ch = nullptr;
                    yyjson_arr_foreach(arr, i, m, ch) self(self, ch, depth + 1);
                }
            };
            visit(visit, w, 0);
        };
        for (const auto& f : proj.resource.forms) {
            if (f.name == owner_form_name) continue;
            if (const auto* lc = eobjparse::universal::layout(proj.resource, f)) {
                collect_links(f.name, lc->decodedValue.text);
            }
        }
        for (const auto& target : new_initial_pages) {
            if (const std::string cyc = graph.cycle(owner_form_name, target); !cyc.empty()) {
                out_err = cyc;
                return false;
            }
        }
    }
    return true;
}

AiToolExecutionResult tool_create_page_or_form(IdeProjectDoc& doc,
                                               const SdkMetadataIndex& sdk,
                                               const AiHostHooks& hooks,
                                               yyjson_val* args) {
    const bool is_uni = doc.raw.systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp;
    const bool is_page = get_arg_bool(args, "is_page").value_or(false);
    const std::string want_name = trim_copy(get_arg_str(args, "name"));
    const int32_t width = static_cast<int32_t>(std::clamp<int64_t>(get_arg_int(args, "width").value_or(400), 80, 4096));
    const int32_t height = static_cast<int32_t>(std::clamp<int64_t>(get_arg_int(args, "height").value_or(280), 60, 4096));
    const bool has_layout = has_arg(args, "layout_json");
    const std::string layout_json = get_arg_str(args, "layout_json");
    const bool has_style = has_arg(args, "style_css");
    const std::string style_css = get_arg_str(args, "style_css");
    const bool set_initial_page = get_arg_bool(args, "set_initial_page").value_or(false);

    if (is_page && !is_uni) {
        return {false, false, make_error_json("仅全平台工程（UniversalApp）支持创建页面（is_page=true）。")};
    }

    const eobjparse::Project backup = doc.raw;
    std::string created_name;
    size_t form_idx = 0, asm_idx = std::string::npos;
    if (!insert_new_form(doc.raw, created_name, form_idx, asm_idx, is_page)) {
        doc.raw = backup;
        return {false, false, make_error_json("新建窗口/页面失败（请检查工程类型与已有窗体）。")};
    }

    if (!want_name.empty() && want_name != created_name) {
        std::string rerr;
        if (!rename_form(doc.raw, form_idx, want_name, rerr)) {
            doc.raw = backup;
            return {false, false, make_error_json("重命名新建窗口/页面失败：" + rerr)};
        }
        created_name = want_name;
        asm_idx = assembly_index_for_form(doc.raw, doc.raw.resource.forms[form_idx]);
    }

    if (is_uni) {
        std::string final_layout = layout_json;
        if (!has_layout || trim_copy(final_layout).empty()) {
            MutDocPtr ld(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
            yyjson_mut_val* lr = yyjson_mut_obj(ld.get());
            yyjson_mut_doc_set_root(ld.get(), lr);
            yyjson_mut_obj_add_int(ld.get(), lr, "version", 1);
            yyjson_mut_val* lw = yyjson_mut_obj_add_obj(ld.get(), lr, "window");
            add_str(ld.get(), lw, "title", created_name);
            yyjson_mut_obj_add_int(ld.get(), lw, "width", width);
            yyjson_mut_obj_add_int(ld.get(), lw, "height", height);
            yyjson_mut_obj_add_arr(ld.get(), lw, "children");
            final_layout = dump_mut_doc(ld.get());
        }
        std::string verr;
        if (!validate_universal_layout_json(final_layout, doc.raw, created_name, verr)) {
            doc.raw = backup;
            return {false, false, make_error_json(verr)};
        }
        std::string cerr;
        if (!apply_universal_ui_internal(doc, form_idx, sdk, hooks, final_layout,
                                         has_style ? &style_css : nullptr, "AI 新建全平台界面", cerr)) {
            doc.raw = backup;
            return {false, false, make_error_json(cerr)};
        }

        if (set_initial_page && is_page && form_idx > 0 && !doc.raw.resource.forms.empty()) {
            auto& main_form = doc.raw.resource.forms[0];
            if (auto* mlc = eobjparse::universal::layout(doc.raw.resource, main_form)) {
                DocPtr md(yyjson_read(mlc->decodedValue.text.data(), mlc->decodedValue.text.size(), 0),
                          &yyjson_doc_free);
                if (md) {
                    MutDocPtr mcopy(yyjson_doc_mut_copy(md.get(), nullptr), &yyjson_mut_doc_free);
                    yyjson_mut_val* mw = yyjson_mut_obj_get(yyjson_mut_doc_get_root(mcopy.get()), "window");
                    if (yyjson_mut_is_obj(mw)) {
                        bool patched_host = false;
                        auto find_host = [&](auto&& self, yyjson_mut_val* arr, unsigned depth) -> void {
                            if (patched_host || !yyjson_mut_is_arr(arr) || depth > 64) return;
                            size_t i = 0, mx = 0;
                            yyjson_mut_val* nd = nullptr;
                            yyjson_mut_arr_foreach(arr, i, mx, nd) {
                                if (!yyjson_mut_is_obj(nd)) continue;
                                const char* t = yyjson_mut_get_str(yyjson_mut_obj_get(nd, "type"));
                                if (t && (std::string_view(t) == "page_host" || std::string_view(t) == "页面容器")) {
                                    yyjson_mut_obj_remove_key(nd, "props");
                                    yyjson_mut_obj_remove_key(nd, "initialPage");
                                    add_str(mcopy.get(), nd, "initialPage", created_name);
                                    patched_host = true;
                                    return;
                                }
                                self(self, yyjson_mut_obj_get(nd, "children"), depth + 1);
                            }
                        };
                        find_host(find_host, yyjson_mut_obj_get(mw, "children"), 0);
                        if (!patched_host) {
                            yyjson_mut_obj_remove_key(mw, "initialPage");
                            add_str(mcopy.get(), mw, "initialPage", created_name);
                        }
                        const std::string updated_main = dump_mut_doc(mcopy.get());
                        std::string cyc_err;
                        if (!validate_universal_layout_json(updated_main, doc.raw, main_form.name, cyc_err)) {
                            doc.raw = backup;
                            return {false, false, make_error_json(cyc_err)};
                        }
                        std::string m_err;
                        if (!apply_universal_ui_internal(doc, 0, sdk, hooks, updated_main, nullptr,
                                                         "AI 设置初始页面", m_err)) {
                            doc.raw = backup;
                            return {false, false, make_error_json(m_err)};
                        }
                    }
                }
            }
        }
    } else if (!doc.raw.resource.forms[form_idx].units.empty()) {
        doc.raw.resource.forms[form_idx].units.front().width = width;
        doc.raw.resource.forms[form_idx].units.front().height = height;
        std::string win_dsl = trim_copy(get_arg_str(args, "ui_dsl"));
        if (win_dsl.empty() && has_layout && trim_copy(layout_json).find("@后端") != std::string::npos) {
            win_dsl = layout_json;
        }
        if (!win_dsl.empty()) {
            std::string derr;
            std::vector<std::pair<std::string, Win32UnitPropList>> dsl_props;
            if (!apply_win32_form_ui_dsl(doc, form_idx, win_dsl, sdk, derr, &dsl_props)) {
                doc.raw = backup;
                return {false, false, make_error_json("新建 Win32 窗体应用 .ui.ez 失败：" + derr)};
            }
            if (!dsl_props.empty() && hooks.apply_win32_properties) {
                std::string perr;
                (void)hooks.apply_win32_properties(form_idx, dsl_props, perr);
            }
        }
    }

    doc.dirty = true;
    if (hooks.on_project_mutated) hooks.on_project_mutated();

    MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
    yyjson_mut_obj_add_uint(m.get(), root, "formIndex", form_idx);
    add_str(m.get(), root, "formName", created_name);
    yyjson_mut_obj_add_bool(m.get(), root, "isPage", is_page);
    if (asm_idx != std::string::npos && asm_idx < doc.raw.program.assemblies.size()) {
        yyjson_mut_obj_add_uint(m.get(), root, "assemblyIndex", asm_idx);
        add_str(m.get(), root, "assemblyName", doc.raw.program.assemblies[asm_idx].name);
    }
    return {true, true, dump_mut_doc(m.get())};
}

AiToolExecutionResult tool_create_assembly(IdeProjectDoc& doc, const AiHostHooks& hooks, yyjson_val* args) {
    const std::string want_name = trim_copy(get_arg_str(args, "name"));
    const bool is_class = get_arg_bool(args, "is_class").value_or(false);

    const eobjparse::Project backup = doc.raw;
    size_t new_idx = std::string::npos;
    // 若要创建的名称对应已有窗口/页面的配套窗口程序集，直接按绑定窗口程序集创建，避免后续 bind_event 撞名生成 "窗口程序集_启动窗口1"
    if (!is_class) {
        const size_t fi = find_form_matching_asm_name(doc.raw, want_name);
        if (fi != std::string::npos) {
            if (!ensure_form_assembly(doc.raw, fi, new_idx) || new_idx >= doc.raw.program.assemblies.size()) {
                doc.raw = backup;
                return {false, false, make_error_json("为窗体创建绑定窗口程序集失败。")};
            }
            doc.dirty = true;
            if (hooks.on_project_mutated) hooks.on_project_mutated();
            MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
            yyjson_mut_val* root = yyjson_mut_obj(m.get());
            yyjson_mut_doc_set_root(m.get(), root);
            yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
            yyjson_mut_obj_add_uint(m.get(), root, "assemblyIndex", new_idx);
            add_str(m.get(), root, "assemblyName", doc.raw.program.assemblies[new_idx].name);
            yyjson_mut_obj_add_bool(m.get(), root, "isClass", false);
            add_str(m.get(), root, "boundForm", doc.raw.resource.forms[fi].name);
            return {true, true, dump_mut_doc(m.get())};
        }
    }

    new_idx = insert_new_assembly(doc.raw, is_class, want_name);
    if (new_idx >= doc.raw.program.assemblies.size()) {
        doc.raw = backup;
        return {false, false, make_error_json("新建程序集失败。")};
    }

    if (!want_name.empty() && doc.raw.program.assemblies[new_idx].name != want_name) {
        std::string rerr;
        if (!rename_assembly(doc.raw, new_idx, want_name, rerr)) {
            doc.raw = backup;
            return {false, false, make_error_json("新建程序集命名冲突：" + rerr)};
        }
    }

    doc.dirty = true;
    if (hooks.on_project_mutated) hooks.on_project_mutated();

    MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
    yyjson_mut_obj_add_uint(m.get(), root, "assemblyIndex", new_idx);
    add_str(m.get(), root, "assemblyName", doc.raw.program.assemblies[new_idx].name);
    yyjson_mut_obj_add_bool(m.get(), root, "isClass", is_class);
    return {true, true, dump_mut_doc(m.get())};
}

AiToolExecutionResult tool_update_universal_ui(IdeProjectDoc& doc,
                                               const SdkMetadataIndex& sdk,
                                               const AiHostHooks& hooks,
                                               yyjson_val* args) {
    if (doc.raw.systemInfo.target != eobjparse::sections::CompileTarget::UniversalApp) {
        return {false, false, make_error_json("当前工程不是全平台程序（UniversalApp），请使用 edit_win32_units 编辑传统窗体。")};
    }
    size_t form_idx = 0;
    std::string err;
    if (!resolve_form_index(doc.raw, args, form_idx, true, err)) return {false, false, make_error_json(err)};

    const auto& form = doc.raw.resource.forms[form_idx];
    if (!eobjparse::universal::is_form(form)) {
        return {false, false, make_error_json("目标窗体不是全平台 AlGUI 页面/窗口。")};
    }
    const bool has_layout = has_arg(args, "layout_json");
    const bool has_style = has_arg(args, "style_css");
    if (!has_layout && !has_style) {
        return {false, false, make_error_json("请至少提供 layout_json 或 style_css 之一。")};
    }

    const auto* existing_lc = eobjparse::universal::layout(doc.raw.resource, form);
    const std::string final_layout = has_layout ? get_arg_str(args, "layout_json")
                                                : (existing_lc ? existing_lc->decodedValue.text : "");
    const std::string style_css = get_arg_str(args, "style_css");
    const std::string desc = trim_copy(get_arg_str(args, "description", "AI 更新全平台界面"));

    std::string verr;
    if (!validate_universal_layout_json(final_layout, doc.raw, form.name, verr)) {
        return {false, false, make_error_json(verr)};
    }

    const eobjparse::Project backup = doc.raw;
    std::string cerr;
    if (!apply_universal_ui_internal(doc, form_idx, sdk, hooks, final_layout,
                                     has_style ? &style_css : nullptr, desc.c_str(), cerr)) {
        doc.raw = backup;
        return {false, false, make_error_json(cerr)};
    }
    doc.dirty = true;
    if (hooks.on_project_mutated) hooks.on_project_mutated();

    MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
    yyjson_mut_obj_add_uint(m.get(), root, "formIndex", form_idx);
    add_str(m.get(), root, "formName", doc.raw.resource.forms[form_idx].name);
    const auto ctrls = universal_controls(doc.raw, &sdk);
    yyjson_mut_val* arr = yyjson_mut_obj_add_arr(m.get(), root, "controls");
    size_t count = 0;
    for (const auto& c : ctrls) {
        if (c.window != doc.raw.resource.forms[form_idx].name) continue;
        yyjson_mut_val* co = yyjson_mut_arr_add_obj(m.get(), arr);
        add_str(m.get(), co, "name", c.name);
        add_str(m.get(), co, "type", c.tag);
        ++count;
    }
    yyjson_mut_obj_add_uint(m.get(), root, "controlCount", count);
    return {true, true, dump_mut_doc(m.get())};
}

AiToolExecutionResult tool_edit_win32_units(IdeProjectDoc& doc,
                                            const SdkMetadataIndex& sdk,
                                            const AiHostHooks& hooks,
                                            yyjson_val* args) {
    if (doc.raw.systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp) {
        return {false, false, make_error_json("全平台程序请使用 update_universal_ui 编辑布局 JSON 与 CSS。")};
    }
    size_t form_idx = 0;
    std::string err;
    if (!resolve_form_index(doc.raw, args, form_idx, true, err)) return {false, false, make_error_json(err)};

    const eobjparse::Project backup = doc.raw;
    const std::string ui_dsl_arg = trim_copy(get_arg_str(args, "ui_dsl"));
    if (!ui_dsl_arg.empty()) {
        std::string derr;
        std::vector<std::pair<std::string, Win32UnitPropList>> dsl_props;
        if (!apply_win32_form_ui_dsl(doc, form_idx, ui_dsl_arg, sdk, derr, &dsl_props)) {
            doc.raw = backup;
            return {false, false, make_error_json("应用 .ui.ez 界面源码失败：" + derr)};
        }
        if (!dsl_props.empty() && hooks.apply_win32_properties) {
            std::string perr;
            (void)hooks.apply_win32_properties(form_idx, dsl_props, perr);
        }
        if (hooks.on_project_mutated) hooks.on_project_mutated();
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
        yyjson_mut_obj_add_uint(m.get(), root, "formIndex", form_idx);
        yyjson_mut_obj_add_uint(m.get(), root, "unitCount", doc.raw.resource.forms[form_idx].units.size());
        if (!dsl_props.empty()) {
            yyjson_mut_val* parr = yyjson_mut_obj_add_arr(m.get(), root, "appliedProperties");
            for (const auto& [un, kvs] : dsl_props) {
                for (const auto& [pk, pv] : kvs) {
                    yyjson_mut_val* po = yyjson_mut_arr_add_obj(m.get(), parr);
                    add_str(m.get(), po, "unit", un);
                    add_str(m.get(), po, "name", pk);
                    add_str(m.get(), po, "value", pv);
                }
            }
        }
        return {true, true, dump_mut_doc(m.get())};
    }

    yyjson_val* ops = yyjson_obj_get(args, "operations");
    if (!yyjson_is_arr(ops) || yyjson_arr_size(ops) == 0) {
        return {false, false, make_error_json("请提供非空的 operations 数组或 ui_dsl 字符串。")};
    }

    const auto& form = doc.raw.resource.forms[form_idx];
    if (form.units.empty()) {
        return {false, false, make_error_json("目标窗体缺少根单元。")};
    }

    std::vector<FormUnitSnapshot> snaps;
    snaps.reserve(form.units.size());
    for (const auto& u : form.units) {
        FormUnitSnapshot s;
        s.id = u.id;
        s.data_type = u.dataType;
        s.parent_id = u.parent;
        s.name = u.name;
        s.left = u.left;
        s.top = u.top;
        s.width = u.width;
        s.height = u.height;
        s.locked = (u.flags & 0x10u) != 0;
        s.tag = u.tag;
        s.visible = (u.flags & static_cast<uint32_t>(edk::form::UnitFlag::Visible)) != 0;
        s.disabled = (u.flags & static_cast<uint32_t>(edk::form::UnitFlag::Disabled)) != 0;
        s.cursor_data.assign(u.cursorData.begin(), u.cursorData.end());
        s.properties.assign(u.properties.begin(), u.properties.end());
        snaps.push_back(std::move(s));
    }

    using PropList = std::vector<std::pair<std::string, std::string>>;
    std::vector<std::pair<std::string, PropList>> pending_props;
    auto collect_op_props = [&](const std::string& target_name, yyjson_val* op) {
        PropList pl;
        auto push_val = [&](const std::string& k, yyjson_val* v) {
            if (!v || k.empty()) return;
            if (yyjson_is_str(v)) pl.emplace_back(k, yyjson_get_str(v));
            else if (yyjson_is_bool(v)) pl.emplace_back(k, yyjson_get_bool(v) ? "真" : "假");
            else if (yyjson_is_int(v)) pl.emplace_back(k, std::to_string(yyjson_get_sint(v)));
            else if (yyjson_is_real(v)) pl.emplace_back(k, std::to_string(yyjson_get_real(v)));
        };
        if (yyjson_val* p = yyjson_obj_get(op, "caption")) push_val("标题", p);
        if (yyjson_val* p = yyjson_obj_get(op, "title"))   push_val("标题", p);
        if (yyjson_val* p = yyjson_obj_get(op, "标题"))    push_val("标题", p);
        if (yyjson_val* p = yyjson_obj_get(op, "text"))    push_val("内容", p);
        if (yyjson_val* p = yyjson_obj_get(op, "内容"))    push_val("内容", p);
        if (yyjson_val* pm = yyjson_obj_get(op, "properties"); yyjson_is_obj(pm)) {
            size_t pi = 0, pmx = 0;
            yyjson_val *pk = nullptr, *pv = nullptr;
            yyjson_obj_foreach(pm, pi, pmx, pk, pv) {
                if (yyjson_is_str(pk)) push_val(yyjson_get_str(pk), pv);
            }
        }
        if (!pl.empty()) pending_props.emplace_back(target_name, std::move(pl));
    };
    auto find_unit_idx = [&](const std::string& uname, std::optional<int64_t> uid) -> size_t {
        if (uid.has_value() && *uid > 0) {
            for (size_t i = 0; i < snaps.size(); ++i)
                if (snaps[i].id == static_cast<uint32_t>(*uid)) return i;
        }
        if (!uname.empty()) {
            for (size_t i = 0; i < snaps.size(); ++i)
                if (snaps[i].name == uname) return i;
        }
        return std::string::npos;
    };

    size_t i = 0, max = 0;
    yyjson_val* op = nullptr;
    yyjson_arr_foreach(ops, i, max, op) {
        if (!yyjson_is_obj(op)) {
            doc.raw = backup;
            return {false, false, make_error_json("operations 元素必须是 JSON 对象。")};
        }
        std::string action = lower_ascii(trim_copy(get_arg_str(op, "action")));
        if (action.empty()) action = lower_ascii(trim_copy(get_arg_str(op, "op")));
        const std::string uname = trim_copy(get_arg_str(op, "name"));
        const auto uid = get_arg_int(op, "id");

        if (action == "add") {
            const std::string type_str = trim_copy(get_arg_str(op, "type"));
            uint32_t dt = 0;
            if (const auto* tm = sdk.find_type_by_name(type_str)) {
                dt = tm->type_id;
            } else if (auto tid = get_arg_int(op, "type_id"); tid && *tid > 0) {
                dt = static_cast<uint32_t>(*tid);
            }
            if (dt == 0) {
                doc.raw = backup;
                return {false, false, make_error_json("未找到控件类型“" + type_str + "”（请先用 search_sdk 核对）。")};
            }
            std::string final_name = uname;
            if (final_name.empty()) {
                for (int seq = 1; seq < 10000; ++seq) {
                    const std::string cand = type_str + std::to_string(seq);
                    if (find_unit_idx(cand, std::nullopt) == std::string::npos) {
                        final_name = cand;
                        break;
                    }
                }
            } else if (find_unit_idx(final_name, std::nullopt) != std::string::npos) {
                doc.raw = backup;
                return {false, false, make_error_json("控件名“" + final_name + "”已存在。")};
            }
            uint32_t parent_id = snaps.front().id;
            if (const std::string pname = trim_copy(get_arg_str(op, "parent")); !pname.empty()) {
                const size_t pidx = find_unit_idx(pname, std::nullopt);
                if (pidx == std::string::npos) {
                    doc.raw = backup;
                    return {false, false, make_error_json("未找到父控件“" + pname + "”。")};
                }
                parent_id = snaps[pidx].id;
            }
            FormUnitSnapshot s;
            s.id = allocate_project_id(doc.raw, edk::ids::kKindFormUnit);
            s.data_type = dt;
            s.parent_id = parent_id;
            s.name = final_name;
            s.left = static_cast<int32_t>(get_arg_int(op, "left").value_or(16));
            s.top = static_cast<int32_t>(get_arg_int(op, "top").value_or(16));
            s.width = static_cast<int32_t>(std::max<int64_t>(8, get_arg_int(op, "width").value_or(88)));
            s.height = static_cast<int32_t>(std::max<int64_t>(8, get_arg_int(op, "height").value_or(32)));
            s.visible = get_arg_bool(op, "visible").value_or(true);
            s.disabled = get_arg_bool(op, "disabled").value_or(false);
            s.locked = get_arg_bool(op, "locked").value_or(false);
            s.tag = get_arg_str(op, "tag");
            const std::string added_name = s.name;
            snaps.push_back(std::move(s));
            collect_op_props(added_name, op);
        } else if (action == "update") {
            const size_t idx = find_unit_idx(uname, uid);
            if (idx == std::string::npos) {
                doc.raw = backup;
                return {false, false, make_error_json("未找到要修改的控件“" + uname + "”。")};
            }
            auto& s = snaps[idx];
            if (const std::string nn = trim_copy(get_arg_str(op, "new_name")); !nn.empty() && nn != s.name) {
                if (find_unit_idx(nn, std::nullopt) != std::string::npos) {
                    doc.raw = backup;
                    return {false, false, make_error_json("目标控件名“" + nn + "”已存在。")};
                }
                s.name = nn;
            }
            if (auto v = get_arg_int(op, "left")) s.left = static_cast<int32_t>(*v);
            if (auto v = get_arg_int(op, "top")) s.top = static_cast<int32_t>(*v);
            if (auto v = get_arg_int(op, "width")) s.width = static_cast<int32_t>(std::max<int64_t>(4, *v));
            if (auto v = get_arg_int(op, "height")) s.height = static_cast<int32_t>(std::max<int64_t>(4, *v));
            if (auto v = get_arg_bool(op, "visible")) s.visible = *v;
            if (auto v = get_arg_bool(op, "disabled")) s.disabled = *v;
            if (auto v = get_arg_bool(op, "locked")) s.locked = *v;
            if (has_arg(op, "tag")) s.tag = get_arg_str(op, "tag");
            if (idx > 0) {
                if (const std::string pname = trim_copy(get_arg_str(op, "parent")); !pname.empty()) {
                    const size_t pidx = find_unit_idx(pname, std::nullopt);
                    if (pidx == std::string::npos || pidx == idx) {
                        doc.raw = backup;
                        return {false, false, make_error_json("父控件“" + pname + "”无效。")};
                    }
                    s.parent_id = snaps[pidx].id;
                }
            }
            collect_op_props(s.name, op);
        } else if (action == "delete") {
            const size_t idx = find_unit_idx(uname, uid);
            if (idx == std::string::npos) {
                doc.raw = backup;
                return {false, false, make_error_json("未找到要删除的控件“" + uname + "”。")};
            }
            if (idx == 0) {
                doc.raw = backup;
                return {false, false, make_error_json("不能删除窗体根单元。")};
            }
            std::unordered_set<uint32_t> to_remove{snaps[idx].id};
            bool changed = true;
            while (changed) {
                changed = false;
                for (const auto& u : snaps) {
                    if (to_remove.contains(u.parent_id) && to_remove.insert(u.id).second) changed = true;
                }
            }
            std::erase_if(snaps, [&](const FormUnitSnapshot& u) { return to_remove.contains(u.id); });
        } else {
            doc.raw = backup;
            return {false, false, make_error_json("不支持的控件操作：" + action + "（仅支持 add/update/delete）。")};
        }
    }

    std::string serr;
    if (!sync_form_units_to_project(doc, form_idx, snaps, serr)) {
        doc.raw = backup;
        return {false, false, make_error_json("同步 Win32 窗体控件失败：" + serr)};
    }
    doc.dirty = true;
    std::string prop_warn;
    if (!pending_props.empty() && hooks.apply_win32_properties) {
        std::string perr;
        if (!hooks.apply_win32_properties(form_idx, pending_props, perr) && !perr.empty()) {
            prop_warn = perr;
        }
    }
    if (hooks.on_project_mutated) hooks.on_project_mutated();

    MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
    yyjson_mut_obj_add_uint(m.get(), root, "formIndex", form_idx);
    yyjson_mut_obj_add_uint(m.get(), root, "unitCount", doc.raw.resource.forms[form_idx].units.size());
    if (!pending_props.empty()) {
        yyjson_mut_val* parr = yyjson_mut_obj_add_arr(m.get(), root, "appliedProperties");
        for (const auto& [un, kvs] : pending_props) {
            for (const auto& [pk, pv] : kvs) {
                yyjson_mut_val* po = yyjson_mut_arr_add_obj(m.get(), parr);
                add_str(m.get(), po, "unit", un);
                add_str(m.get(), po, "name", pk);
                add_str(m.get(), po, "value", pv);
            }
        }
    }
    if (!prop_warn.empty()) add_str(m.get(), root, "propertyWarning", prop_warn);
    return {true, true, dump_mut_doc(m.get())};
}


} // namespace ai_detail

} // namespace easycore_ide::core
