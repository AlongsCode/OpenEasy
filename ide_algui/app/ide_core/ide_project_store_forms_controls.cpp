#include <eobjparse/universal_controls.hpp>
#include "ide_project_store_internal.hpp"
#include "ide_universal_symbols.hpp"

#include "easy_lang/ez_project.hpp"
#include "edk/form_layout.hpp"
#include "edk/ids.hpp"
#include "eobjparse/program/statement.hpp"
#include <yyjson.h>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace easycore_ide::core {

bool sync_universal_form(eobjparse::Project& raw, size_t index, const SdkMetadataIndex& sdk) {
    using namespace eobjparse;
    if (index >= raw.resource.forms.size()) return false;
    auto& form = raw.resource.forms[index];
    const auto* layout = universal::layout(raw.resource, form);
    if (!layout || form.units.empty()) return false;
    const auto& text = layout->decodedValue.text;
    std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> doc(
        yyjson_read(text.data(), text.size(),
                    YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS),
        yyjson_doc_free);
    auto* window = yyjson_obj_get(yyjson_doc_get_root(doc.get()), "window");
    if (!yyjson_is_obj(window)) return false;
    const auto types = universal_types(sdk);
    std::unordered_map<std::string_view, const sections::FormUnit*> old;
    for (const auto& unit : form.units) old.emplace(unit.name, &unit);
    std::unordered_set<std::string> names{form.name};
    auto serial = store_detail::next_project_serial(raw);
    std::vector<sections::FormUnit> units{form.units.front()};
    units.front().childIds.clear();
    auto dimension = [](yyjson_val* n, int fallback) {
        return yyjson_is_num(n) ? static_cast<int>(std::clamp(yyjson_get_num(n), -1e6, 1e6)) : fallback;
    };
    units.front().width = dimension(yyjson_obj_get(window, "width"), 400);
    units.front().height = dimension(yyjson_obj_get(window, "height"), 280);
    auto visit = [&](auto&& self, yyjson_val* children, size_t parent, unsigned depth) -> bool {
        if (!children) return true;
        if (depth > 64 || !yyjson_is_arr(children)) return false;
        size_t i, count;
        yyjson_val* node;
        yyjson_arr_foreach(children, i, count, node) {
            if (!yyjson_is_obj(node)) return false;
            auto field = [node](const char* key) {
                const char* value = yyjson_get_str(yyjson_obj_get(node, key));
                return value ? value : "";
            };
            std::string name = field("name");
            if (name.empty()) name = field("id");
            size_t next = parent;
            if (!name.empty()) {
                if (!names.insert(name).second) return false;
                const auto found = old.find(name);
                auto& u = units.emplace_back();
                if (found != old.end()) u = *found->second;
                else {
                    u.id = edk::ids::SetLow24(edk::ids::kKindFormUnit, serial++);
                    u.flags = 1;
                    u.complete = true;
                }
                u.name = std::move(name);
                const auto type = types.resolve(field("type"));
                if (type || !sdk.types().empty()) u.dataType = type;
                u.parent = units[parent].id;
                units[parent].childIds.push_back(u.id);
                u.childIds.clear();
                auto* rect = yyjson_obj_get(node, "rect");
                u.left = dimension(yyjson_arr_get(rect, 0), 0);
                u.top = dimension(yyjson_arr_get(rect, 1), 0);
                u.width = dimension(yyjson_arr_get(rect, 2), 0);
                u.height = dimension(yyjson_arr_get(rect, 3), 0);
                next = units.size() - 1;
            }
            if (!self(self, yyjson_obj_get(node, "children"), next, depth + 1)) return false;
        }
        return true;
    };
    if (!visit(visit, yyjson_obj_get(window, "children"), 0, 0)) return false;
    form.units = std::move(units);
    form.itemOrder.clear();
    form.rawUnitTable.clear();
    raw.program.allocatedId = std::max(raw.program.allocatedId, serial - 1);
    return true;
}

std::string default_mobile_page_ui_ez(eobjparse::sections::CompileTarget target,
                                      const std::string& project_name_utf8,
                                      const std::string& page_name_utf8,
                                      bool is_main_page) {
    (void)target;
    (void)project_name_utf8;
    const std::string page_name = store_detail::trim_utf8(page_name_utf8).empty()
        ? std::string("主页面") : store_detail::trim_utf8(page_name_utf8);
    const std::string asm_name = is_main_page ? ("窗口程序集_" + page_name) : page_name;
    return
        "@后端: mobile\n"
        "@程序集: " + asm_name + "\n"
        "\n"
        "页面 " + page_name + " {\n"
        "    滚动区域 主滚动区 {\n"
        "        内边距: 16\n"
        "        间距: 12\n"
        "    }\n"
        "}\n";
}

bool insert_new_mobile_page(IdeProjectDoc& doc,
                            std::string& out_page_name,
                            size_t& out_form_idx,
                            size_t& out_asm_idx) {
    out_page_name.clear();
    out_form_idx = 0;
    out_asm_idx = 0;
    auto& raw = doc.raw;
    if (!eobjparse::sections::IsMobileNativeTarget(raw.systemInfo.target)) return false;

    auto name_exists = [&](const std::string& n) -> bool {
        for (const auto& f : raw.resource.forms) if (f.name == n) return true;
        for (const auto& a : raw.program.assemblies) {
            if (a.name == n || a.name == ("窗口程序集_" + n)) return true;
        }
        return doc.mobile_page_uis.count(n) != 0u;
    };

    std::string page_name;
    for (int idx = 2; idx < 1000; ++idx) {
        std::string cand = "页面" + std::to_string(idx);
        if (!name_exists(cand)) {
            page_name = std::move(cand);
            break;
        }
    }
    if (page_name.empty()) return false;

    uint32_t max_form_id = 0x52010000u;
    uint32_t max_unit_id = 0x16010000u;
    for (const auto& f : raw.resource.forms) {
        if (edk::ids::AllType(f.id) == edk::ids::kKindForm && f.id > max_form_id) max_form_id = f.id;
        for (const auto& u : f.units) {
            if (edk::ids::AllType(u.id) == edk::ids::kKindFormUnit && u.id > max_unit_id) max_unit_id = u.id;
        }
    }
    constexpr uint32_t kWinAsmKind =
        static_cast<uint32_t>(edk::ids::AssemblyKind::Window) << edk::ids::kKindShift;
    uint32_t max_asm_id = kWinAsmKind | 0x010000u;
    for (const auto& a : raw.program.assemblies) {
        if (edk::ids::AllType(a.id) == kWinAsmKind && a.id > max_asm_id) max_asm_id = a.id;
    }
    uint32_t max_handler_id = 0x04010000u;
    for (const auto& h : raw.program.handlers) {
        if (edk::ids::AllType(h.id) == edk::ids::kKindSubprogram && h.id > max_handler_id) max_handler_id = h.id;
    }

    const uint32_t serial_floor = store_detail::next_project_serial(raw);
    const uint32_t form_id = edk::ids::SetLow24(
        edk::ids::kKindForm, std::max(edk::ids::Low24(max_form_id) + 1u, serial_floor));
    const uint32_t unit_id = edk::ids::SetLow24(
        edk::ids::kKindFormUnit, std::max(edk::ids::Low24(max_unit_id) + 1u, edk::ids::Low24(form_id) + 1u));
    const uint32_t asm_id = edk::ids::SetLow24(
        kWinAsmKind, std::max(edk::ids::Low24(max_asm_id) + 1u, edk::ids::Low24(unit_id) + 1u));
    const uint32_t init_id = edk::ids::SetLow24(
        edk::ids::kKindSubprogram, std::max(edk::ids::Low24(max_handler_id) + 1u, edk::ids::Low24(asm_id) + 1u));
    const uint32_t back_id = edk::ids::SetLow24(
        edk::ids::kKindSubprogram, edk::ids::Low24(init_id) + 1u);
    raw.program.allocatedId = std::max(edk::ids::Low24(raw.program.allocatedId), edk::ids::Low24(back_id) + 1u);

    eobjparse::sections::Form form;
    form.id = form_id;
    form.name = page_name;
    form.remark = "移动原生页面（@后端: mobile）";
    form.record.assemblyId = asm_id;

    eobjparse::sections::FormUnit root;
    root.id = unit_id;
    root.dataType = eobjparse::universal::kMobilePageDataType;
    root.name = page_name;
    root.left = 0;
    root.top = 0;
    root.width = 390;
    root.height = 844;
    root.parent = 0u;
    root.flags = 1u;
    root.tabIndex = -1;
    root.complete = true;
    form.units.push_back(std::move(root));
    out_form_idx = raw.resource.forms.size();
    raw.resource.forms.push_back(std::move(form));

    eobjparse::sections::Assembly a;
    a.id = asm_id;
    a.owner = form_id;
    a.name = page_name;
    a.members.push_back(init_id);
    a.members.push_back(back_id);
    out_asm_idx = raw.program.assemblies.size();
    raw.program.assemblies.push_back(std::move(a));

    auto make_h = [&](uint32_t id, const std::string& hname, const char* remark) {
        eobjparse::sections::Handler h;
        h.id = id;
        h.assembly = asm_id;
        h.name = hname;
        h.remark = remark;
        h.code.statements = store_detail::make_empty_statement_bytes();
        (void)eobjparse::program::ReindexHandlerBlocks(h.code);
        return h;
    };
    raw.program.handlers.push_back(make_h(init_id, page_name + "_初始化", "页面进入时调用"));
    raw.program.handlers.push_back(make_h(back_id, page_name + "_主要操作", "页面自定义操作回调（返回上页可直接使用内置命令“返回上页”）"));

    doc.mobile_page_uis[page_name] = default_mobile_page_ui_ez(
        raw.systemInfo.target, raw.userInfo.programName, page_name, false);
    doc.dirty = true;
    out_page_name = page_name;
    return true;
}

bool scaffold_mobile_native_project_dir(eobjparse::sections::CompileTarget target,
                                        const std::string& project_name_utf8,
                                        const std::filesystem::path& project_dir,
                                        std::filesystem::path& out_manifest_path,
                                        std::string& out_error) {
    out_manifest_path.clear();
    out_error.clear();
    if (!eobjparse::sections::IsMobileNativeTarget(target)) {
        out_error = "指定的目标不是移动原生程序";
        return false;
    }

    const bool is_harmony = (target == eobjparse::sections::CompileTarget::HarmonyNativeApp);
    const std::string proj_name = store_detail::trim_utf8(project_name_utf8).empty()
        ? std::string("新建程序") : store_detail::trim_utf8(project_name_utf8);
    const std::string package_name = is_harmony
        ? "com.openeasy.mobile.harmonyapp" : "com.openeasy.mobile.androidapp";
    const std::string target_str = is_harmony ? "HarmonyApp" : "AndroidApp";

    auto escape_quoted = [](std::string_view s) {
        std::string out;
        out.reserve(s.size() + 8u);
        for (char c : s) {
            if (c == '\\') out += "\\\\";
            else if (c == '"') out += "\\\"";
            else if (c == '\r') out += "\\r";
            else if (c == '\n') out += "\\n";
            else if (c == '\t') out += "\\t";
            else out.push_back(c);
        }
        return out;
    };
    const std::string escaped_name = escape_quoted(proj_name);

    const std::string eproj_content =
        "{\n"
        "  \"standard\": \"easy\",\n"
        "  \"name\": \"" + escaped_name + "\",\n"
        "  \"version\": \"1.0.0.0\",\n"
        "  \"target\": \"" + target_str + "\",\n"
        "  \"packageName\": \"" + package_name + "\",\n"
        "  \"sourceDir\": \"src\",\n"
        "  \"entry\": {\n"
        "    \"source\": \"src/主页面.win.ez\",\n"
        "    \"ui\": \"src/主页面.ui.ez\"\n"
        "  },\n"
        "  \"libraries\": [\n"
        "    { \"stem\": \"mobile_core\", \"minVersion\": \"1.0\" },\n"
        "    { \"stem\": \"mobile_ui\", \"minVersion\": \"1.0\" },\n"
        "    { \"stem\": \"mobile_stdlib\", \"minVersion\": \"1.0\" },\n"
        "    { \"stem\": \"miniert\", \"minVersion\": \"0.1\" }\n"
        "  ]\n"
        "}\n";

    const std::string win_ez_content =
        ".版本 2\n"
        ".程序集 窗口程序集_主页面\n"
        ".移动程序 " + proj_name + ", " + package_name + "\n"
        ".引用支持库 移动核心\n"
        ".引用支持库 移动界面\n"
        ".引用支持库 移动标准库\n"
        ".引用支持库 MiniERT\n"
        "\n"
        "@状态 深色模式, 逻辑型, 假\n"
        "\n"
        ".子程序 初始化\n"
        "    ' 页面首次展示时执行初始化逻辑\n";

    const std::string ui_ez_content = default_mobile_page_ui_ez(target, proj_name, "主页面", true);

    const std::filesystem::path manifest_path =
        project_dir / utf8_to_fs_path(easy_lang::default_eproj_filename(proj_name));
    const std::filesystem::path win_ez_path = project_dir / utf8_to_fs_path("src/主页面.win.ez");
    const std::filesystem::path ui_ez_path = project_dir / utf8_to_fs_path("src/主页面.ui.ez");

    if (!store_detail::write_bytes_atomic(manifest_path,
                            reinterpret_cast<const uint8_t*>(eproj_content.data()),
                            eproj_content.size(), out_error)) {
        return false;
    }
    if (!store_detail::write_bytes_atomic(win_ez_path,
                            reinterpret_cast<const uint8_t*>(win_ez_content.data()),
                            win_ez_content.size(), out_error)) {
        return false;
    }
    if (!store_detail::write_bytes_atomic(ui_ez_path,
                            reinterpret_cast<const uint8_t*>(ui_ez_content.data()),
                            ui_ez_content.size(), out_error)) {
        return false;
    }
    out_manifest_path = manifest_path;
    return true;
}

bool sync_form_units_to_project(IdeProjectDoc& doc,
                                size_t form_index,
                                const std::vector<FormUnitSnapshot>& units,
                                std::string& out_error) {
    if (!doc.loaded) {
        out_error = "当前没有已加载的工程";
        return false;
    }
    if (form_index >= doc.raw.resource.forms.size()) {
        out_error = "窗体索引越界";
        return false;
    }
    if (units.empty()) {
        out_error = "窗体组件快照为空";
        return false;
    }

    auto& form = doc.raw.resource.forms[form_index];
    std::unordered_map<uint32_t, eobjparse::sections::FormUnit> existing;
    existing.reserve(form.units.size());
    for (const auto& u : form.units) existing.emplace(u.id, u);

    std::vector<eobjparse::sections::FormUnit> updated;
    updated.reserve(units.size());

    uint32_t max_low24 = edk::ids::Low24(doc.raw.program.allocatedId);
    const uint32_t root_id = units.front().id ? units.front().id : 0x06010000u;

    for (size_t i = 0; i < units.size(); ++i) {
        const auto& snap = units[i];
        eobjparse::sections::FormUnit u;
        if (auto it = existing.find(snap.id); it != existing.end()) {
            u = it->second;
        } else {
            u.id = snap.id;
            u.flags = 1u;
            u.tabIndex = (i == 0) ? -1 : static_cast<int32_t>(i - 1);
        }
        u.id = (i == 0 && u.id == 0) ? root_id : snap.id;
        u.dataType = snap.data_type;
        u.name = snap.name;
        u.left = snap.left;
        u.top = snap.top;
        u.width = snap.width;
        u.height = snap.height;
        u.tag = snap.tag;
        if (snap.visible) u.flags |= static_cast<uint32_t>(edk::form::UnitFlag::Visible);
        else u.flags &= ~static_cast<uint32_t>(edk::form::UnitFlag::Visible);
        if (snap.disabled) u.flags |= static_cast<uint32_t>(edk::form::UnitFlag::Disabled);
        else u.flags &= ~static_cast<uint32_t>(edk::form::UnitFlag::Disabled);
        if (snap.locked) {
            u.flags |= 0x10u;
        } else {
            u.flags &= ~0x10u;
        }
        if (!snap.cursor_data.empty()) {
            u.cursorData.assign(snap.cursor_data.data(), snap.cursor_data.size());
        } else if (u.cursorData.empty()) {
            static constexpr uint8_t kZeroCursor[4] = {0, 0, 0, 0};
            u.cursorData.assign(kZeroCursor, 4u);
        }
        u.parent = (i == 0) ? 0u : (snap.parent_id ? snap.parent_id : root_id);
        u.childIds.clear();
        if (!snap.properties.empty()) {
            u.properties.assign(snap.properties.data(), snap.properties.size());
        }
        u.rawPayload.clear();
        u.complete = true;

        max_low24 = std::max(max_low24, edk::ids::Low24(u.id));
        updated.push_back(std::move(u));
    }

    std::unordered_map<uint32_t, size_t> id_to_idx;
    for (size_t i = 0; i < updated.size(); ++i) id_to_idx[updated[i].id] = i;

    // Normalize effective parent index and, if live Z-order ranks diverge from
    // array order (e.g. a newly added control was placed at HWND_TOP), reorder
    // units into top-to-bottom sibling order matching .e / ert runtime.
    std::vector<size_t> parent_idx(updated.size(), 0u);
    std::vector<std::vector<size_t>> children_by_parent(updated.size());
    for (size_t i = 1; i < updated.size(); ++i) {
        const uint32_t pid = updated[i].parent;
        if (auto it = id_to_idx.find(pid); it != id_to_idx.end() && it->second != i) {
            parent_idx[i] = it->second;
        } else {
            parent_idx[i] = 0u;
            updated[i].parent = updated[0].id;
        }
        children_by_parent[parent_idx[i]].push_back(i);
    }
    bool needs_zorder_reorder = false;
    for (const auto& kids : children_by_parent) {
        for (size_t k = 1; k < kids.size(); ++k) {
            const uint32_t z_prev = units[kids[k - 1]].z_order;
            const uint32_t z_curr = units[kids[k]].z_order;
            if (z_prev != 0xFFFFFFFFu && z_curr != 0xFFFFFFFFu && z_prev > z_curr) {
                needs_zorder_reorder = true;
                break;
            }
        }
        if (needs_zorder_reorder) break;
    }
    if (needs_zorder_reorder) {
        for (auto& kids : children_by_parent) {
            std::stable_sort(kids.begin(), kids.end(), [&](size_t a, size_t b) {
                const uint32_t za = units[a].z_order;
                const uint32_t zb = units[b].z_order;
                if (za != zb) return za < zb;
                return a < b;
            });
        }
        std::vector<size_t> new_order;
        new_order.reserve(updated.size());
        std::vector<bool> visited(updated.size(), false);
        auto dfs = [&](auto&& self, size_t idx) -> void {
            if (idx >= updated.size() || visited[idx]) return;
            visited[idx] = true;
            new_order.push_back(idx);
            for (size_t child : children_by_parent[idx]) {
                self(self, child);
            }
        };
        dfs(dfs, 0u);
        for (size_t i = 1; i < updated.size(); ++i) {
            if (!visited[i]) dfs(dfs, i);
        }
        std::vector<eobjparse::sections::FormUnit> reordered;
        reordered.reserve(updated.size());
        for (size_t idx : new_order) {
            reordered.push_back(std::move(updated[idx]));
        }
        updated = std::move(reordered);
        id_to_idx.clear();
        for (size_t i = 0; i < updated.size(); ++i) id_to_idx[updated[i].id] = i;
    }

    for (size_t i = 1; i < updated.size(); ++i) {
        const uint32_t pid = updated[i].parent;
        if (auto it = id_to_idx.find(pid); it != id_to_idx.end() && it->second != i) {
            updated[it->second].childIds.push_back(updated[i].id);
        } else {
            updated[0].childIds.push_back(updated[i].id);
            updated[i].parent = updated[0].id;
        }
    }

    // Preserve / apply 0 page-separator entries in childIds (e.g. 选择夹 / 高级选择夹).
    std::unordered_map<uint32_t, size_t> snap_idx_by_id;
    snap_idx_by_id.reserve(units.size());
    for (size_t k = 0; k < units.size(); ++k) {
        const uint32_t sid = (k == 0 && units[k].id == 0u) ? root_id : units[k].id;
        snap_idx_by_id.try_emplace(sid, k);
    }

    for (size_t i = 0; i < updated.size(); ++i) {
        if (auto sit = snap_idx_by_id.find(updated[i].id);
            sit != snap_idx_by_id.end() && units[sit->second].has_tab_child_ids) {
            const auto& src_children = units[sit->second].child_ids;
            std::unordered_set<uint32_t> remaining;
            remaining.reserve(updated[i].childIds.size());
            for (size_t k = 0; k < updated[i].childIds.size(); ++k) {
                remaining.insert(updated[i].childIds[k]);
            }
            std::vector<uint32_t> rebuilt;
            rebuilt.reserve(src_children.size() + remaining.size());
            for (uint32_t cid : src_children) {
                if (cid == 0u) {
                    rebuilt.push_back(0u);
                } else if (remaining.erase(cid) > 0) {
                    rebuilt.push_back(cid);
                }
            }
            if (!remaining.empty()) {
                // Any untracked surviving child lands on page 0 (before the first 0 separator).
                auto ins = std::find(rebuilt.begin(), rebuilt.end(), 0u);
                for (size_t k = 0; k < updated[i].childIds.size(); ++k) {
                    const uint32_t cid = updated[i].childIds[k];
                    if (remaining.erase(cid) > 0) {
                        ins = rebuilt.insert(ins, cid);
                        ++ins;
                    }
                }
            }
            updated[i].childIds.clear();
            for (uint32_t cid : rebuilt) {
                updated[i].childIds.push_back(cid);
            }
            continue;
        }

        auto old_it = existing.find(updated[i].id);
        if (old_it == existing.end()) continue;
        const auto& old_children = old_it->second.childIds;
        bool has_zero = false;
        for (size_t k = 0; k < old_children.size(); ++k) {
            if (old_children[k] == 0u) {
                has_zero = true;
                break;
            }
        }
        if (!has_zero) continue;

        std::unordered_set<uint32_t> remaining;
        remaining.reserve(updated[i].childIds.size());
        for (size_t k = 0; k < updated[i].childIds.size(); ++k) {
            remaining.insert(updated[i].childIds[k]);
        }

        std::vector<uint32_t> rebuilt;
        rebuilt.reserve(old_children.size() + remaining.size());
        for (size_t k = 0; k < old_children.size(); ++k) {
            const uint32_t cid = old_children[k];
            if (cid == 0u) {
                rebuilt.push_back(0u);
            } else if (remaining.erase(cid) > 0) {
                rebuilt.push_back(cid);
            }
        }
        for (size_t k = 0; k < updated[i].childIds.size(); ++k) {
            const uint32_t cid = updated[i].childIds[k];
            if (remaining.count(cid) > 0) {
                rebuilt.push_back(cid);
            }
        }
        updated[i].childIds.clear();
        for (uint32_t cid : rebuilt) {
            updated[i].childIds.push_back(cid);
        }
    }

    form.units = std::move(updated);
    form.rawUnitTable.clear();
    form.itemOrder.clear();
    doc.raw.resource.present = true;

    if (max_low24 >= edk::ids::Low24(doc.raw.program.allocatedId)) {
        doc.raw.program.allocatedId = max_low24 + 1u;
    }
    return true;
}

} // namespace easycore_ide::core
