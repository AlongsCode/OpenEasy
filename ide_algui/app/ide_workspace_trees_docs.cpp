#include "ide_app.hpp"
#include "ide_core/ide_lib_discovery.hpp"
#include "ide_core/ide_lib_hint_table.hpp"
#include "ide_core/ide_user_hint_table.hpp"

#include <unordered_set>
#include <utility>
#include <vector>

namespace easycore_ide {

bool build_lib_node_doc(const IdeApp& app, const TreeNode& nd, core::HintTableDoc* out) {
    if (!out || nd.hint_kind <= 0) return false;
    const auto& sdk = app.sdk_meta;
    const uint16_t slot = static_cast<uint16_t>(nd.hint_slot);
    try {
        switch (nd.hint_kind) {
        case 1: { // 支持库根
            const auto* li = sdk.find_library_info(slot);
            if (!li) return false;
            int32_t types = 0, cmds = 0, consts = 0;
            for (const auto& t : sdk.types()) if (t.library_slot == slot) ++types;
            for (const auto& c : sdk.commands()) if (c.library_slot == slot) ++cmds;
            for (const auto& c : sdk.constants()) if (c.library_slot == slot) ++consts;
            *out = core::build_lib_root_table(*li, types, cmds, consts);
            return !out->empty();
        }
        case 2: { // 命令
            const auto* c = sdk.find_command_by_id(slot, nd.hint_id);
            if (!c) return false;
            *out = core::build_lib_command_table(*c, sdk);
            return !out->empty();
        }
        case 3: { // 方法
            const auto* c = sdk.find_command_by_id(slot, nd.hint_id);
            if (!c) return false;
            *out = core::build_lib_command_table(*c, sdk, nd.hint_owner);
            return !out->empty();
        }
        case 4: { // 数据类型
            const auto* t = sdk.find_type_by_id(nd.hint_id);
            if (!t) return false;
            *out = core::build_lib_datatype_table(*t, sdk);
            return !out->empty();
        }
        case 5:
        case 6: { // 属性 / 子成员
            const auto* t = sdk.find_type_by_id(nd.hint_id);
            if (!t) return false;
            const bool want_elem = (nd.hint_kind == 6);
            for (const auto& p : t->properties) {
                if (p.name != nd.hint_name || p.is_element != want_elem) continue;
                *out = core::build_lib_property_table(*t, p, sdk);
                return !out->empty();
            }
            return false;
        }
        case 7: { // 事件
            const auto* t = sdk.find_type_by_id(nd.hint_id);
            if (!t) return false;
            for (const auto& ev : t->events) {
                if (ev.name != nd.hint_name) continue;
                *out = core::build_lib_event_table(*t, ev, sdk);
                return !out->empty();
            }
            return false;
        }
        case 8: { // 常量
            const auto* k = sdk.find_const(nd.hint_name);
            if (!k) return false;
            *out = core::build_lib_constant_table(*k);
            return !out->empty();
        }
        default:
            return false;
        }
    } catch (...) {
        return false;
    }
}

bool build_prog_module_node_doc(const IdeApp& app, const TreeNode& nd, core::HintTableDoc* out) {
    if (!out || nd.hint_kind < 10 || !app.has_loaded_project) return false;
    const auto& raw = app.project_doc.raw;
    const auto& sdk = app.sdk_meta;
    auto type_str = [&](uint32_t dt) -> std::string {
        if (dt == 0u) return {};
        std::string t = ec::core::type_name(raw, dt);
        if (!t.empty() && !t.starts_with("类型_")) return t;
        t = sdk.resolve_type_name(dt);
        if (!t.empty()) return t;
        return ec::core::type_name(raw, dt);
    };
    auto collect_attrs = [&](uint32_t target_id, uint32_t owner_id) {
        std::vector<std::pair<std::string, std::string>> pairs;
        for (const auto* ea : raw.extendedAttributes.FindForTarget(target_id, owner_id)) {
            pairs.emplace_back(ea->name, ea->value);
        }
        return pairs;
    };
    const std::string mod_name = !nd.hint_owner.empty() ? nd.hint_owner : "易模块";
    try {
        switch (nd.hint_kind) {
        case 10: { // 易模块根概要
            if (nd.mod_index < 0 || static_cast<size_t>(nd.mod_index) >= raw.moduleRecords.modules.size()) return false;
            const auto& m = raw.moduleRecords.modules[static_cast<size_t>(nd.mod_index)];
            const std::string resolved = core::resolve_module_reference_path_cached(
                m.path, app.project_doc.path_utf8, app.general_settings.module_dirs);
            auto in_ranges = [&](uint32_t id) {
                const uint32_t hi = id & 0xFF000000u, lo = id & 0x00FFFFFFu;
                for (const auto& r : m.ranges) {
                    if ((r.id & 0xFF000000u) == hi && lo >= (r.id & 0x00FFFFFFu) && lo < (r.id & 0x00FFFFFFu) + r.count)
                        return true;
                }
                return false;
            };
            size_t n_sub = 0, n_cls = 0, n_dt = 0, n_glb = 0, n_dll = 0, n_cst = 0;
            std::unordered_set<uint32_t> cls_ids;
            for (const auto& a : raw.program.assemblies) if (a.IsClass() && in_ranges(a.id)) { ++n_cls; cls_ids.insert(a.id); }
            for (const auto& h : raw.program.handlers) if (in_ranges(h.id) && !cls_ids.contains(h.assembly)) ++n_sub;
            for (const auto& dt : raw.program.dataTypes) if (in_ranges(dt.id)) ++n_dt;
            for (const auto& g : raw.program.globals) if (in_ranges(g.id)) ++n_glb;
            for (const auto& d : raw.program.dllCommands) if (in_ranges(d.id)) ++n_dll;
            for (const auto& c : raw.resource.constants) if (in_ranges(c.id)) ++n_cst;
            core::HintTableDoc doc;
            doc.fixed_cols = 1;
            core::HintSeg sg;
            sg.weights = {0.24f, 0.76f};
            sg.col_roles = {core::kHintRoleCmd, core::kHintRoleText};
            sg.rows.push_back(core::ht::head({core::ht::cell("项目"), core::ht::cell("内容")}));
            auto add_kv = [&](const char* k, const std::string& v, int32_t role = core::kHintRoleText) {
                if (!v.empty()) sg.rows.push_back(core::ht::row({core::ht::cell(k), core::ht::cell(v, 1, role)}));
            };
            add_kv("模块名称", mod_name, core::kHintRoleCmd);
            add_kv("状态", nd.hint_name.empty() ? "已加载" : nd.hint_name, core::kHintRoleVar);
            add_kv("文件路径", !resolved.empty() ? resolved : m.path);
            add_kv("公开接口",
                   "子程序 " + std::to_string(n_sub) + "  ·  类模块 " + std::to_string(n_cls) +
                   "  ·  数据类型 " + std::to_string(n_dt) + "  ·  全局变量 " + std::to_string(n_glb) +
                   "  ·  DLL命令 " + std::to_string(n_dll) + "  ·  常量 " + std::to_string(n_cst),
                   core::kHintRoleNote);
            doc.segs.push_back(std::move(sg));
            *out = std::move(doc);
            return true;
        }
        case 11: { // 公开子程序 / 类公开方法
            const eobjparse::sections::Handler* hp = nullptr;
            for (const auto& h : raw.program.handlers) {
                if (h.id == nd.hint_id) { hp = &h; break; }
            }
            if (!hp) return false;
            core::SignatureHelpResult sig;
            sig.active = true;
            sig.callee_name = nd.hint_name.empty() ? hp->name : (nd.hint_name + "." + hp->name);
            sig.return_type = type_str(hp->resultType);
            sig.explain = hp->remark;
            sig.attrs = collect_attrs(hp->id, 0u);
            for (const auto& a : hp->argumentVariables) {
                core::SignatureParam sp;
                sp.name = a.name;
                sp.type_name = type_str(a.type);
                sp.optional = (a.flags & 0x0004u) != 0u;
                std::string fl;
                if (a.flags & 0x0002u) fl += "参考";
                if (a.flags & 0x0004u) { if (!fl.empty()) fl += " "; fl += "可空"; }
                if ((a.flags & 0x0008u) || !a.arrayBounds.empty()) { if (!fl.empty()) fl += " "; fl += "数组"; }
                sp.flags = std::move(fl);
                sp.remark = a.remark;
                sp.attrs = collect_attrs(a.id, hp->id);
                sig.params.push_back(std::move(sp));
            }
            const std::string owner = nd.hint_name.empty()
                ? ("所属易模块: " + mod_name)
                : ("所属类: " + nd.hint_name + "  ·  所属易模块: " + mod_name);
            *out = core::build_sig_hint_table(sig, owner, hp->remark, /*is_public=*/true);
            return !out->empty();
        }
        case 12: { // 模块公开类
            const eobjparse::sections::Assembly* cls = raw.program.FindAssembly(nd.hint_id);
            if (!cls) return false;
            std::vector<const eobjparse::sections::Handler*> methods;
            for (const auto& h : raw.program.handlers) {
                if (h.assembly == cls->id && h.name != "_初始化" && h.name != "_销毁") methods.push_back(&h);
            }
            core::HintTableDoc doc;
            doc.fixed_cols = 3;
            const std::vector<float> w = {0.22f, 0.10f, 0.16f, 0.52f};
            {
                core::HintSeg sg;
                sg.weights = w;
                sg.col_roles = {core::kHintRoleCmd, core::kHintRoleVar, core::kHintRoleText, core::kHintRoleNote};
                sg.rows.push_back(core::ht::head({core::ht::cell("类名"), core::ht::cell("公开"),
                                                  core::ht::cell("所属易模块"), core::ht::cell("备注")}));
                sg.rows.push_back(core::ht::row({core::ht::cell(cls->name), core::ht::cell("√"),
                                                 core::ht::cell(mod_name),
                                                 core::ht::cell(cls->remark.empty() ? "—" : cls->remark)}));
                doc.segs.push_back(std::move(sg));
            }
            {
                core::HintSeg sg;
                sg.weights = w;
                sg.col_roles = {core::kHintRoleParam, core::kHintRoleRet, core::kHintRoleText, core::kHintRoleNote};
                sg.rows.push_back(core::ht::head({core::ht::cell("公开方法"), core::ht::cell("返回值"),
                                                  core::ht::cell("参数数"), core::ht::cell("备注")}));
                if (methods.empty()) {
                    sg.rows.push_back(core::ht::row({core::ht::cell("该类暂无公开方法。", 4, core::kHintRoleText)}));
                } else {
                    for (const auto* mh : methods) {
                        const std::string rt = type_str(mh->resultType);
                        sg.rows.push_back(core::ht::row({
                            core::ht::cell(mh->name),
                            core::ht::cell(rt.empty() ? "无" : rt),
                            core::ht::cell(std::to_string(mh->argumentVariables.size())),
                            core::ht::cell(mh->remark.empty() ? "—" : mh->remark)}));
                    }
                }
                doc.segs.push_back(std::move(sg));
            }
            *out = std::move(doc);
            return true;
        }
        case 13: { // 模块公开数据类型
            const eobjparse::sections::DataType* dtp = nullptr;
            for (const auto& dt : raw.program.dataTypes) {
                if (dt.id == nd.hint_id) { dtp = &dt; break; }
            }
            if (!dtp) return false;
            core::UserTypeInfo uti;
            uti.name = dtp->name;
            uti.remark = dtp->remark;
            uti.tag = "模块数据类型 · " + mod_name;
            uti.is_public = true;
            for (const auto& m : dtp->memberList) {
                core::UserTypeMember um;
                um.name = m.name;
                um.type_text = type_str(m.type);
                um.remark = m.remark;
                um.is_array = (m.flags & 0x0008u) != 0u || !m.arrayBounds.empty();
                uti.members.push_back(std::move(um));
            }
            *out = core::build_user_datatype_table(uti);
            return !out->empty();
        }
        case 14: { // 模块数据类型成员
            const eobjparse::sections::DataType* dtp = nullptr;
            for (const auto& dt : raw.program.dataTypes) {
                if (dt.id == nd.hint_id) { dtp = &dt; break; }
            }
            if (!dtp) return false;
            for (const auto& m : dtp->memberList) {
                if (m.name != nd.hint_name) continue;
                core::UserVarInfo vi;
                vi.name = m.name;
                vi.type_text = type_str(m.type);
                vi.remark = m.remark;
                vi.attrs = collect_attrs(m.id, dtp->id);
                vi.tag = "模块数据类型成员";
                vi.owner_label = dtp->name + "  ·  所属易模块: " + mod_name;
                vi.is_array = (m.flags & 0x0008u) != 0u || !m.arrayBounds.empty();
                vi.is_byref = (m.flags & 0x0001u) != 0u;
                *out = core::build_user_var_table(vi);
                return !out->empty();
            }
            return false;
        }
        case 15: { // 模块公开全局变量
            for (const auto& g : raw.program.globals) {
                if (g.id != nd.hint_id) continue;
                core::UserVarInfo vi;
                vi.name = g.name;
                vi.type_text = type_str(g.type);
                vi.remark = g.remark;
                vi.attrs = collect_attrs(g.id, 0u);
                vi.tag = "模块全局变量";
                vi.owner_label = "所属易模块: " + mod_name;
                vi.is_public = true;
                vi.is_array = (g.flags & 0x0008u) != 0u || !g.arrayBounds.empty();
                *out = core::build_user_var_table(vi);
                return !out->empty();
            }
            return false;
        }
        case 16: { // 模块公开 DLL 命令
            for (const auto& d : raw.program.dllCommands) {
                if (d.id != nd.hint_id) continue;
                core::SignatureHelpResult sig;
                sig.active = true;
                sig.callee_name = d.name;
                sig.return_type = type_str(d.returnType);
                sig.explain = d.remark;
                sig.attrs = collect_attrs(d.id, 0u);
                for (const auto& p : d.parameterList) {
                    core::SignatureParam sp;
                    sp.name = p.name;
                    sp.type_name = type_str(p.type);
                    std::string fl;
                    if (p.flags & 0x0001u) fl += "传址";
                    if (p.flags & 0x0002u) { if (!fl.empty()) fl += " "; fl += "参考"; }
                    if ((p.flags & 0x0008u) || !p.arrayBounds.empty()) { if (!fl.empty()) fl += " "; fl += "数组"; }
                    sp.flags = std::move(fl);
                    sp.remark = p.remark;
                    sp.attrs = collect_attrs(p.id, d.id);
                    sig.params.push_back(std::move(sp));
                }
                std::string owner = "所属易模块: " + mod_name;
                if (!d.library.empty()) owner += "  ·  库文件: " + d.library;
                if (!d.api.empty()) owner += "  ·  入口: " + d.api;
                *out = core::build_sig_hint_table(sig, owner, d.remark, /*is_public=*/true);
                return !out->empty();
            }
            return false;
        }
        case 17: { // 模块公开常量
            for (const auto& c : raw.resource.constants) {
                if (c.id != nd.hint_id) continue;
                core::UserConstInfo ci;
                ci.name = c.name;
                ci.value = ec::core::format_constant_display(c);
                ci.remark = c.remark;
                ci.tag = "模块公开常量 · " + mod_name;
                ci.is_public = true;
                ci.is_long_text = (c.kind == edk::ids::ResourceKind::Constant) &&
                    ((c.type & eobjparse::sections::kConstantLongTextFlag) != 0u);
                if (ci.is_long_text) {
                    size_t len_bytes = 0;
                    if (core::is_constant_length_placeholder(ci.value, &len_bytes)) {
                        ci.length_text = std::to_string(len_bytes) + " 字节";
                    }
                }
                if (c.kind == edk::ids::ResourceKind::Picture) ci.type_name = "图片资源";
                else if (c.kind == edk::ids::ResourceKind::Sound) ci.type_name = "声音资源";
                else if (ci.is_long_text) ci.type_name = "文本型";
                *out = core::build_user_constant_table(ci);
                return !out->empty();
            }
            return false;
        }
        default:
            return false;
        }
    } catch (...) {
        return false;
    }
}

} // namespace easycore_ide
