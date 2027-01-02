#include <eobjparse/universal_controls.hpp>
#include <eobjparse/universal_events.hpp>
#include "ide_project_store_internal.hpp"
#include "ide_window_types.hpp"
#include "ide_universal_symbols.hpp"

#include "edk/ids.hpp"
#include "eobjparse/binary_io.hpp"
#include "eobjparse/program/statement.hpp"
#include "eobjparse/text.hpp"
#include <yyjson.h>

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <memory>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace easycore_ide::core {

namespace store_detail {

size_t total_form_units(const eobjparse::Project& raw) {
    size_t n = 0;
    for (const auto& f : raw.resource.forms) n += f.units.size();
    return n;
}

size_t total_form_menus(const eobjparse::Project& raw) {
    size_t n = 0;
    for (const auto& f : raw.resource.forms) n += f.menus.size();
    return n;
}

} // namespace store_detail

namespace {

void append_form(eobjparse::Project& raw, const std::string& fname, uint32_t& serial) {
    const bool universal = raw.systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp;
    const uint32_t root_uid = edk::ids::SetLow24(edk::ids::kKindUnit, serial++);
    const uint32_t form_id  = edk::ids::SetLow24(edk::ids::kKindForm, serial++);
    raw.program.allocatedId = serial;

    eobjparse::sections::Form form;
    form.id = form_id;
    form.name = fname;
    form.record.assemblyId = 0u;

    eobjparse::sections::FormUnit root;
    root.id = root_uid;
    root.dataType = universal ? form.id : window_root_type(raw);
    root.name = fname;
    root.left = 50;
    root.top = 50;
    root.width = universal ? 400 : 380;
    root.height = universal ? 280 : 250;
    root.parent = 0u;
    root.flags = 1u;
    root.tabIndex = -1;
    root.complete = true;
    form.units.push_back(std::move(root));

    raw.resource.forms.push_back(std::move(form));
    raw.resource.present = true;
    store_detail::ensure_section_slot(raw, eobjparse::archive::SectionKind::ProgramResource);
}

// Compiled references already use form IDs. Only the original text of
// pending expressions needs editing. Stage changes until all indices rebuild.
bool rename_window_references(eobjparse::Project& raw, const std::string& from,
                                     const std::string& to) {
    using namespace eobjparse;
    std::vector<std::pair<size_t, sections::HandlerCode>> updates;
    const auto charset = raw.Charset();
    for (size_t hi = 0; hi < raw.program.handlers.size(); ++hi) {
        const auto& h = raw.program.handlers[hi];
        const auto shadow = [&](const auto& v) { return v.name == from; };
        const auto* a = raw.program.FindAssembly(h.assembly);
        if ((a && std::ranges::any_of(a->variableList, shadow)) ||
            std::ranges::any_of(h.argumentVariables, shadow) ||
            std::ranges::any_of(h.localVariables, shadow)) continue;
        const std::span<const u8> stream(h.code.statements.data(), h.code.statements.size());
        const auto rows = program::DecodeStatements(stream, charset);
        if (!rows) return false;
        ByteWriter out;
        size_t pos = 0;
        for (const auto& row : *rows) {
            if (!row.hasCall || !(row.flags & 0x40u) || row.firstText.empty()) continue;
            // DecodeStatements includes the on-disk terminator in firstText.
            std::string_view textRow(row.firstText);
            if (textRow.ends_with('\0')) textRow.remove_suffix(1);
            const auto updated = universal::Scope::rename_window(textRow, from, to);
            if (updated.empty()) continue;
            const auto len = row.offset + program::kCallFirstTextLenOffset;
            ByteReader reader(stream.subspan(len));
            u32 bytes;
            if (len < pos || !reader.U32(bytes) || bytes > reader.Remaining()) return false;
            const auto encoded = text::EncodeFromUtf8(updated, charset);
            if (text::DecodeToUtf8(encoded, charset) != updated) return false;
            out.Raw(stream.subspan(pos, len - pos));
            out.U32(static_cast<u32>(encoded.size() + 1));
            out.ZeroTerminatedRaw(encoded);
            pos = len + sizeof(u32) + bytes;
        }
        if (!pos) continue;
        out.Raw(stream.subspan(pos));
        sections::HandlerCode next;
        next.statements = std::move(out.buffer);
        if (!program::ReindexHandlerBlocks(next)) return false;
        next.offsets = program::DecodeStatementOffsets({next.statementOffsets.data(), next.statementOffsets.size()});
        updates.emplace_back(hi, std::move(next));
    }
    for (auto& [i, code] : updates) raw.program.handlers[i].code = std::move(code);
    return true;
}

// Stage every affected layout before editing the project or renaming source symbols.
struct PageLinks {
    std::vector<std::pair<eobjparse::sections::ResourceConstant*, std::string>> edits;

    bool prepare(eobjparse::Project& raw, const std::string& from, const std::string& to) {
        const std::unordered_map<std::string, std::string> targets{{from, to}};
        for (const auto& f : raw.resource.forms) {
            auto* c = eobjparse::universal::layout(raw.resource, f);
            if (!c) return false;
            std::string value;
            if (!rewrite_initial_pages(c->decodedValue.text, targets, value)) return false;
            if (!value.empty()) edits.emplace_back(c, std::move(value));
        }
        return true;
    }

    void commit() {
        for (auto& [c, value] : edits) {
            c->decodedValue.text = std::move(value);
            c->rawBody.clear();
            c->rawValue.clear();
        }
    }
};

} // namespace

bool insert_new_form(eobjparse::Project& raw,
                     std::string& out_form_name,
                     size_t& out_form_index,
                     size_t& out_assembly_index,
                     bool page) {
    out_assembly_index = std::string::npos;
    if (!raw.hasProgram) return false;

    const bool universal = raw.systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp;
    if (page && (!universal || raw.resource.forms.empty())) return false;
    if (!universal && !window_root_type(raw)) return false;

    auto form_name_used = [&](const std::string& cand) {
        for (const auto& f : raw.resource.forms) {
            if (f.name == cand) return true;
        }
        return universal && std::ranges::any_of(raw.resource.constants, [&](const auto& c) {
            return c.name == cand + "布局" || c.name == cand + "样式";
        });
    };
    std::string fname;
    if (universal && raw.resource.forms.empty()) fname = "主界面";
    for (int n = 1; fname.empty() && n < 10000; ++n) {
        std::string cand = (page ? "页面" : "窗口") + std::to_string(n);
        if (!form_name_used(cand)) { fname = std::move(cand); break; }
    }
    if (fname.empty()) return false;

    // Win32 defers its assembly until the first event. The AlGUI template includes a ready event.
    out_form_index = raw.resource.forms.size();
    auto serial = store_detail::next_project_serial(raw);
    append_form(raw, fname, serial);
    out_form_name = fname;
    if (!universal) return true;

    auto& created = raw.resource.forms[out_form_index];
    auto add_text = [&](std::string name, std::string text) {
        auto& c = raw.resource.constants.emplace_back();
        c.id = edk::ids::SetLow24(0x18000000u, serial++);
        c.name = std::move(name);
        c.type = 0x10;
        c.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Text;
        c.decodedValue.text = std::move(text);
        c.complete = true;
        return c.id;
    };
    const auto layout = add_text(fname + "布局", R"({"version":1,"window":{"title":")" + fname +
                                 R"(","width":400,"height":280,"children":[]}})");
    const auto style = add_text(fname + "样式", {});
    eobjparse::universal::set_resources(created, layout, style, page);
    raw.program.allocatedId = serial;
    if (!ensure_form_assembly(raw, out_form_index, out_assembly_index)) return false;
    auto& h = raw.program.handlers.emplace_back();
    h.id = edk::ids::SetLow24(edk::ids::kKindSubprogram, ++raw.program.allocatedId);
    h.assembly = created.record.assemblyId;
    h.name = "_" + fname + "_创建完毕";
    h.code.statements = store_detail::make_empty_statement_bytes();
    (void)eobjparse::program::ReindexHandlerBlocks(h.code);
    raw.program.assemblies[out_assembly_index].members.push_back(h.id);
    return true;
}

bool ensure_form_assembly(eobjparse::Project& raw,
                          size_t form_index,
                          size_t& out_assembly_index,
                          bool* out_created) {
    if (out_created) *out_created = false;
    out_assembly_index = std::string::npos;
    if (!raw.hasProgram || form_index >= raw.resource.forms.size()) return false;

    auto& form = raw.resource.forms[form_index];
    out_assembly_index = assembly_index_for_form(raw, form);
    if (out_assembly_index != std::string::npos) {
        form.record.assemblyId = raw.program.assemblies[out_assembly_index].id;
        return true;
    }

    uint32_t serial = store_detail::next_project_serial(raw);
    const uint32_t win_asm_id = edk::ids::SetLow24(
        static_cast<uint32_t>(edk::ids::AssemblyKind::Window) << edk::ids::kKindShift, serial++);
    raw.program.allocatedId = serial;

    const std::string base = (eobjparse::universal::is_page(form) ? "页面程序集" : "窗口程序集") +
        std::string((!form.name.empty() && form.name[0] == '_') ? "" : "_") + form.name;
    std::string aname = base;
    auto asm_name_taken = [&](const std::string& cand) {
        for (const auto& a : raw.program.assemblies) {
            if (a.name == cand) return true;
        }
        return false;
    };
    for (int suffix = 1; asm_name_taken(aname) && suffix < 10000; ++suffix) {
        aname = base + std::to_string(suffix);
    }

    eobjparse::sections::Assembly a;
    a.id = win_asm_id;
    a.owner = form.id;
    a.name = std::move(aname);
    out_assembly_index = raw.program.assemblies.size();
    raw.program.assemblies.push_back(std::move(a));
    form.record.assemblyId = win_asm_id;
    if (out_created) *out_created = true;
    return true;
}

// A page reference is a property of its host, never an arbitrary string in a layout.
bool rewrite_initial_pages(const std::string& text, const std::unordered_map<std::string, std::string>& targets,
                           std::string& updated) {
    updated.clear();
    if (targets.empty()) return true;
    std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> source(
        yyjson_read(text.data(), text.size(),
                    YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS),
        yyjson_doc_free);
    if (!source) return false;
    std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)> doc(
        yyjson_doc_mut_copy(source.get(), nullptr), yyjson_mut_doc_free);
    auto* window = yyjson_mut_obj_get(yyjson_mut_doc_get_root(doc.get()), "window");
    bool changed = false;
    auto visit = [&](auto&& self, yyjson_mut_val* node, int depth) -> bool {
        if (depth > 64 || !yyjson_mut_is_obj(node)) return false;
        const char* tag = yyjson_mut_get_str(yyjson_mut_obj_get(node, "type"));
        auto* initial = yyjson_mut_obj_get(node, "initialPage");
        if ((node == window || (tag && (std::string_view(tag) == "page_host" ||
                                       std::string_view(tag) == "页面容器"))) &&
            yyjson_mut_is_str(initial)) {
            if (auto it = targets.find(yyjson_mut_get_str(initial)); it != targets.end()) {
                if (it->second.empty()) yyjson_mut_obj_remove_key(node, "initialPage");
                else yyjson_mut_set_str(initial, it->second.c_str());
                changed = true;
            }
        }
        size_t i, count;
        yyjson_mut_val* child;
        yyjson_mut_arr_foreach(yyjson_mut_obj_get(node, "children"), i, count, child) {
            if (!self(self, child, depth + 1)) return false;
        }
        return true;
    };
    if (!visit(visit, window, 0)) return false;
    if (!changed) return true;
    std::unique_ptr<char, decltype(&std::free)> json(
        yyjson_mut_write(doc.get(), YYJSON_WRITE_PRETTY_TWO_SPACES, nullptr), std::free);
    if (!json) return false;
    updated = json.get();
    return true;
}

bool rename_form(eobjparse::Project& raw,
                 size_t form_index,
                 const std::string& new_name_utf8,
                 std::string& out_error) {
    out_error.clear();
    if (form_index >= raw.resource.forms.size()) {
        out_error = "窗口索引越界";
        return false;
    }
    const std::string name = store_detail::trim_utf8(new_name_utf8);
    if (name.empty()) {
        out_error = "窗口名称不能为空";
        return false;
    }
    if (name.find_first_of("\r\n,") != std::string::npos) {
        out_error = "窗口名称不能包含逗号或换行符";
        return false;
    }
    for (size_t i = 0; i < raw.resource.forms.size(); ++i) {
        if (i != form_index && raw.resource.forms[i].name == name) {
            out_error = "已存在同名窗口：" + name;
            return false;
        }
    }

    auto& form = raw.resource.forms[form_index];
    const std::string old_name = form.name;
    if (old_name == name) return true;
    if (eobjparse::universal::is_form(form)) {
        if (form_index == 0 || name.find_first_of(" .()\t#&\"") != name.npos ||
            name.contains("。") || name.contains("．") || name.contains("（") || name.contains("）")) {
            out_error = form_index == 0 ? "请在属性栏修改主界面的标题" : "窗口名必须是有效的标识符";
            return false;
        }
        const auto ids = eobjparse::universal::describe(form);
        for (const auto& c : raw.resource.constants) {
            if ((c.name == name + "布局" && c.id != ids.layoutId) ||
                (c.name == name + "样式" && c.id != ids.styleId)) {
                out_error = "窗口布局或样式常量重名";
                return false;
            }
        }
        for (const auto& f : raw.resource.forms)
            for (const auto& u : f.units)
                if (u.name == name) { out_error = "窗口名和组件重名"; return false; }
        const auto events = eobjparse::universal::form_events(ids.page);
        auto event_for = [&](const std::string& owner, const std::string& handler) {
            return std::ranges::find_if(events, [&](const auto& e) {
                return handler == "_" + owner + "_" + std::string(e.name);
            });
        };
        for (const auto& h : raw.program.handlers) {
            if (h.assembly == form.record.assemblyId && event_for(name, h.name) != events.end()) {
                out_error = "已有同名事件子程序";
                return false;
            }
        }
        PageLinks links;
        if (ids.page && !links.prepare(raw, old_name, name)) {
            out_error = "无法更新初始页面，请先检查窗口布局";
            return false;
        }
        if (!rename_window_references(raw, old_name, name)) {
            out_error = "无法安全更新窗口引用，请先检查程序代码";
            return false;
        }
        links.commit();
        for (auto& c : raw.resource.constants) {
            if (c.id == ids.layoutId) c.name = name + "布局";
            if (c.id == ids.styleId) c.name = name + "样式";
        }
        for (auto& h : raw.program.handlers) {
            if (h.assembly != form.record.assemblyId) continue;
            if (const auto e = event_for(old_name, h.name); e != events.end())
                h.name = "_" + name + "_" + std::string(e->name);
        }
    }
    form.name = name;
    if (!form.units.empty()) {
        form.units[0].name = name;
        if (form.units[0].complete) {
            form.units[0].rawPayload.clear();
        }
        form.rawUnitTable.clear();
    }

    // 仅跟随改名默认程序集，保留用户自行指定的名称。
    const std::string prefix = eobjparse::universal::is_page(form) ? "页面程序集" : "窗口程序集";
    const uint32_t form_id = form.id;
    const uint32_t linked_asm_id = form.record.assemblyId;
    for (size_t ai = 0; ai < raw.program.assemblies.size(); ++ai) {
        auto& a = raw.program.assemblies[ai];
        const bool is_linked = (linked_asm_id != 0u && a.id == linked_asm_id) ||
                               (a.IsWindow() && form_id != 0u && a.owner == form_id);
        if (!is_linked) continue;

        const bool matches_old =
            a.name == (prefix + "_" + old_name) ||
            (!old_name.empty() && old_name[0] == '_' && a.name == (prefix + old_name)) ||
            a.name == old_name;
        if (matches_old) {
            std::string cand = prefix + "_" + name;
            auto name_taken = [&](const std::string& s) {
                for (size_t j = 0; j < raw.program.assemblies.size(); ++j) {
                    if (j != ai && raw.program.assemblies[j].name == s) return true;
                }
                return false;
            };
            if (name_taken(cand)) {
                for (int suffix = 2; suffix < 10000; ++suffix) {
                    std::string alt = cand + "_" + std::to_string(suffix);
                    if (!name_taken(alt)) {
                        cand = std::move(alt);
                        break;
                    }
                }
            }
            a.name = std::move(cand);
        }
        break;
    }
    return true;
}

bool delete_form(eobjparse::Project& raw,
                 size_t form_index,
                 std::string& out_error) {
    out_error.clear();
    if (form_index >= raw.resource.forms.size()) {
        out_error = "窗口索引越界";
        return false;
    }
    if (form_index == 0 && eobjparse::universal::is_form(raw.resource.forms.front())) {
        out_error = "全平台程序需要保留主界面";
        return false;
    }
    const bool is_winform_target =
        !raw.hasSystemInfo ||
        raw.systemInfo.target == eobjparse::sections::CompileTarget::WindowsForm;
    if (is_winform_target && raw.resource.forms.size() <= 1u) {
        out_error = "Windows 窗口程序至少需要保留一个窗口，不能删除最后一个窗口";
        return false;
    }

    const auto& form = raw.resource.forms[form_index];
    const uint32_t form_id = form.id;
    const uint32_t linked_asm_id = form.record.assemblyId;

    std::unordered_set<uint32_t> removed_asm_ids;
    std::unordered_set<uint32_t> removed_member_ids;
    for (const auto& a : raw.program.assemblies) {
        const bool is_linked = (linked_asm_id != 0u && a.id == linked_asm_id) ||
                               (a.IsWindow() && form_id != 0u && a.owner == form_id);
        if (is_linked) {
            removed_asm_ids.insert(a.id);
            for (uint32_t mid : a.members) removed_member_ids.insert(mid);
        }
    }
    if (!is_winform_target && !removed_asm_ids.empty() &&
        removed_asm_ids.size() >= raw.program.assemblies.size()) {
        out_error = "不能删除工程中唯一剩余的程序集";
        return false;
    }

    if (eobjparse::universal::is_page(form)) {
        PageLinks links;
        if (!links.prepare(raw, form.name, {})) {
            out_error = "无法清除初始页面，请先检查窗口布局";
            return false;
        }
        links.commit();
    }
    std::unordered_set<uint32_t> erased_handlers;
    store_detail::erase_handlers_and_sync_pkg(raw, removed_asm_ids, removed_member_ids, erased_handlers);
    if (raw.program.mainMethod != 0u && erased_handlers.count(raw.program.mainMethod) != 0u) {
        raw.program.mainMethod = 0u;
    }

    raw.program.assemblies.erase(
        std::remove_if(raw.program.assemblies.begin(), raw.program.assemblies.end(),
                       [&](const eobjparse::sections::Assembly& a) {
                           return removed_asm_ids.count(a.id) != 0u;
                       }),
        raw.program.assemblies.end());

    if (const auto resources = eobjparse::universal::describe(form); resources.id) {
        std::erase_if(raw.resource.constants, [&](const auto& c) {
            return c.id == resources.layoutId || c.id == resources.styleId;
        });
    }
    raw.resource.forms.erase(raw.resource.forms.begin() + static_cast<std::ptrdiff_t>(form_index));
    return true;
}

namespace store_detail {

// One-time import for the pre-release designer. A project with native
// forms never depends on assembly names, including after the first save.
bool upgrade_designer_forms(eobjparse::Project& raw, std::string& error) {
    using namespace eobjparse;
    if (raw.systemInfo.target != sections::CompileTarget::UniversalApp ||
        !raw.resource.forms.empty() || !raw.hasProgram) return true;
    auto& assemblies = raw.program.assemblies;
    auto find_assembly = [&](const std::string& name) {
        return std::ranges::find(assemblies, "窗口程序集_" + name, &sections::Assembly::name);
    };
    const auto& constants = raw.resource.constants;
    if (find_assembly("主界面") == assemblies.end() ||
        std::ranges::find(constants, "主界面布局", &sections::ResourceConstant::name) == constants.end()) return true;
    std::vector<std::string> names{"主界面"};
    for (const auto& c : constants) {
        if (!c.name.starts_with("窗口") || !c.name.ends_with("布局")) continue;
        auto name = c.name.substr(0, c.name.size() - std::string_view("布局").size());
        if (find_assembly(name) != assemblies.end()) names.push_back(std::move(name));
    }
    const SdkMetadataIndex pending;
    for (const auto& name : names) {
        auto a = find_assembly(name);
        const auto layout = std::ranges::find(constants, name + "布局", &sections::ResourceConstant::name);
        const auto style = std::ranges::find(constants, name + "样式", &sections::ResourceConstant::name);
        if (layout == constants.end() || style == constants.end() || !a->IsOrdinary() || a->owner) {
            error = "旧设计窗口的程序集或布局资源不完整：" + name;
            return false;
        }
        auto serial = next_project_serial(raw);
        append_form(raw, name, serial);
        auto& f = raw.resource.forms.back();
        universal::set_resources(f, layout->id, style->id);
        const auto old = a->id;
        a->owner = f.id;
        a->id = f.record.assemblyId = edk::ids::SetLow24(
            static_cast<u32>(edk::ids::AssemblyKind::Window) << edk::ids::kKindShift, old);
        for (auto& h : raw.program.handlers) if (h.assembly == old) h.assembly = a->id;
        for (auto& attr : raw.extendedAttributes.entries) {
            if (attr.ownerId == old) attr.ownerId = a->id;
            if (attr.targetId == old) attr.targetId = a->id;
        }
        if (!sync_universal_form(raw, raw.resource.forms.size() - 1, pending)) {
            error = "无法导入旧设计窗口的布局：" + name;
            return false;
        }
    }
    return true;
}

} // namespace store_detail

} // namespace easycore_ide::core
