#include "ide_project_store_decls_internal.hpp"

#include "edk/ids.hpp"
#include "eobjparse/library_identity.hpp"
#include "eobjparse/program/statement.hpp"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace easycore_ide::core {

namespace decls_detail {

// 为 raw.moduleRecords.modules[mod_index] 同步该 .ec 模块的全部公开声明签名桩：
// - 严格按类别分配连续 Low24 区间（单段 <= 0xFFFF）写入 rec.ranges/rec.rawRanges，
//   保证 EasyCL AnalyzeModuleMerge/CollectRange 零 M0102 错误且 removeHiddenAssemblies 精准保活；
// - 先分配全部顶层桩 ID，再在第二遍分配成员/参数 ID，绝不在顶层区间内穿插子对象 ID；
// - 刷新替换已有桩时自动重映射宿主声明引用并保留旧 ID 名字表，避免宿主变量/类型悬空。
void sync_module_reference_stubs(eobjparse::Project& raw,
                                 size_t mod_index,
                                 const eobjparse::Project& mod,
                                 bool* out_changed) {
    if (out_changed) *out_changed = false;
    if (mod_index >= raw.moduleRecords.modules.size()) return;
    auto& rec = raw.moduleRecords.modules[mod_index];
    if (rec.legacy) return;

    const auto charset = raw.Charset();
    OldModuleStubSnapshot old_snap;
    const bool had_old_ranges = !rec.ranges.empty();
    if (had_old_ranges) {
        remove_module_reference_stubs(raw, rec, &old_snap);
        rec.ranges.clear();
        rec.rawRanges.clear();
        rec.idSpan = 0u;
    }

    // 1. 收集模块中可被 AnalyzeModuleMerge 无歧义匹配的公开声明
    const bool has_aux2 = mod.auxInfo2.present;
    std::unordered_map<uint32_t, const eobjparse::sections::Assembly*> mod_class_by_id;
    std::unordered_map<std::string, uint32_t> total_cls_counts;
    for (const auto& a : mod.program.assemblies) {
        if (!a.IsClass()) continue;
        mod_class_by_id[a.id] = &a;
        const std::string nm = resolve_module_class_name(mod, a);
        if (!nm.empty()) ++total_cls_counts[nm];
    }
    struct PubClassSpec {
        const eobjparse::sections::Assembly* src = nullptr;
        std::string name;
    };
    std::vector<PubClassSpec> pub_classes;
    std::unordered_set<uint32_t> stubbed_mod_class_ids;
    for (const auto& a : mod.program.assemblies) {
        if (!a.IsClass()) continue;
        if (has_aux2 && !a.IsPublicClass()) continue;
        std::string nm = resolve_module_class_name(mod, a);
        if (nm.empty() || total_cls_counts[nm] != 1u) continue;
        stubbed_mod_class_ids.insert(a.id);
        pub_classes.push_back({&a, std::move(nm)});
    }

    std::unordered_map<std::string, uint32_t> total_dt_counts;
    for (const auto& dt : mod.program.dataTypes) {
        if (!dt.name.empty()) ++total_dt_counts[dt.name];
    }
    std::vector<const eobjparse::sections::DataType*> pub_dts;
    for (const auto& dt : mod.program.dataTypes) {
        if ((dt.flags & 1u) == 0u || dt.name.empty()) continue;
        if (total_dt_counts[dt.name] != 1u) continue;
        pub_dts.push_back(&dt);
    }

    // 统计每个类内的全部方法名出现次数，防止类内重名方法在 FindModuleMethod 中报歧义
    std::unordered_map<uint32_t, std::unordered_map<std::string, uint32_t>> cls_method_counts;
    for (const auto& h : mod.program.handlers) {
        if (stubbed_mod_class_ids.contains(h.assembly) && !h.name.empty()) {
            ++cls_method_counts[h.assembly][h.name];
        }
    }
    struct PubMethodSpec {
        size_t stub_cls_offset = 0u;
        const eobjparse::sections::Handler* src = nullptr;
    };
    std::unordered_map<uint32_t, size_t> mod_cls_to_offset;
    for (size_t i = 0; i < pub_classes.size(); ++i) {
        mod_cls_to_offset[pub_classes[i].src->id] = i;
    }
    std::vector<PubMethodSpec> pub_methods;
    std::vector<const eobjparse::sections::Handler*> pub_subs;
    for (const auto& h : mod.program.handlers) {
        if (!h.IsPublic() || h.name.empty()) continue;
        if (mod_class_by_id.contains(h.assembly)) {
            if (h.name == "_初始化" || h.name == "_销毁") continue;
            auto it = mod_cls_to_offset.find(h.assembly);
            if (it == mod_cls_to_offset.end()) continue;
            if (cls_method_counts[h.assembly][h.name] != 1u) continue;
            pub_methods.push_back({it->second, &h});
        } else {
            pub_subs.push_back(&h);
        }
    }

    std::unordered_map<std::string, uint32_t> total_global_counts;
    for (const auto& g : mod.program.globals) {
        if (!g.name.empty()) ++total_global_counts[g.name];
    }
    std::vector<const eobjparse::sections::Variable*> pub_globals;
    for (const auto& g : mod.program.globals) {
        if ((g.flags & 0x0100u) == 0u || g.name.empty()) continue;
        if (total_global_counts[g.name] != 1u) continue;
        pub_globals.push_back(&g);
    }

    std::unordered_map<std::string, uint32_t> total_dll_counts;
    for (const auto& d : mod.program.dllCommands) {
        if (!d.name.empty()) ++total_dll_counts[d.name];
    }
    std::vector<const eobjparse::sections::DllCommand*> pub_dlls;
    for (const auto& d : mod.program.dllCommands) {
        if (!d.IsPublic() || d.name.empty()) continue;
        if (total_dll_counts[d.name] != 1u) continue;
        pub_dlls.push_back(&d);
    }

    std::unordered_map<std::string, uint32_t> total_const_counts;
    for (const auto& c : mod.resource.constants) {
        if (!c.name.empty()) ++total_const_counts[const_stub_key(c.kind, c.name)];
    }
    std::vector<const eobjparse::sections::ResourceConstant*> pub_consts_val;
    std::vector<const eobjparse::sections::ResourceConstant*> pub_consts_pic;
    std::vector<const eobjparse::sections::ResourceConstant*> pub_consts_snd;
    for (const auto& c : mod.resource.constants) {
        if (c.hidden || !eobjparse::sections::IsConstantPublic(c.type) || c.name.empty()) continue;
        if (total_const_counts[const_stub_key(c.kind, c.name)] != 1u) continue;
        if (c.kind == edk::ids::ResourceKind::Picture) pub_consts_pic.push_back(&c);
        else if (c.kind == edk::ids::ResourceKind::Sound) pub_consts_snd.push_back(&c);
        else pub_consts_val.push_back(&c);
    }

    const bool has_any_new =
        !pub_classes.empty() || !pub_dts.empty() || !pub_methods.empty() || !pub_subs.empty() ||
        !pub_globals.empty() || !pub_dlls.empty() ||
        !pub_consts_val.empty() || !pub_consts_pic.empty() || !pub_consts_snd.empty();
    if (!has_any_new) {
        recompute_module_span_high_water(raw.moduleRecords);
        if (out_changed) *out_changed = had_old_ranges;
        return;
    }

    // 2. 支持库槽位映射（模块支持库槽 -> 宿主支持库槽）
    std::unordered_map<uint16_t, uint16_t> mod_lib_remap;
    for (size_t ms = 0; ms < mod.program.libraries.size(); ++ms) {
        const auto& mlib = mod.program.libraries[ms];
        for (size_t hs = 0; hs < raw.program.libraries.size(); ++hs) {
            const auto& hlib = raw.program.libraries[hs];
            if (eobjparse::library_identity::same(mlib.file, mlib.guid, hlib.file, hlib.guid)) {
                mod_lib_remap[static_cast<uint16_t>(ms)] = static_cast<uint16_t>(hs);
                break;
            }
        }
    }

    uint32_t next_serial = store_detail::next_project_serial(raw);
    auto append_range_chunked = [&](uint32_t hi_bits, uint32_t start_serial, uint32_t count) {
        constexpr uint32_t kMaxChunk = 0xFFFFu;
        uint32_t off = 0u;
        while (off < count) {
            const uint32_t chunk = std::min(count - off, kMaxChunk);
            const eobjparse::sections::ModuleIdRange r{
                edk::ids::SetLow24(hi_bits, start_serial + off), chunk};
            rec.ranges.push_back(r);
            rec.rawRanges.push_back(r);
            rec.idSpan += chunk;
            off += chunk;
        }
    };

    std::unordered_map<uint32_t, uint32_t> mod_type_remap;
    std::unordered_map<uint32_t, uint32_t> mod_id_to_stub_id;
    std::unordered_map<uint32_t, uint32_t> old_to_new;

    // ---- Phase 1: 严格连续分配全部顶层桩 ID（不含成员/参数子 ID） ----

    // 1a) 公开类模块桩 (0x49xxxxxx)
    const size_t cls_base_idx = raw.program.assemblies.size();
    if (!pub_classes.empty()) {
        const uint32_t cls_hi = static_cast<uint32_t>(edk::ids::AssemblyKind::Class) << edk::ids::kKindShift;
        const uint32_t cls_start = next_serial;
        raw.program.assemblies.reserve(raw.program.assemblies.size() + pub_classes.size() + (pub_subs.empty() ? 0u : 1u));
        for (const auto& pc : pub_classes) {
            eobjparse::sections::Assembly stub;
            stub.id = edk::ids::SetLow24(cls_hi, next_serial++);
            stub.classFlags = pc.src->classFlags | 1u | 2u; // bit0=公开, bit1=隐藏
            stub.name = pc.name;
            stub.remark = pc.src->remark;
            mod_type_remap[pc.src->id] = stub.id;
            mod_id_to_stub_id[pc.src->id] = stub.id;
            if (auto it = old_snap.classes.find(stub.name); it != old_snap.classes.end()) {
                old_to_new[it->second] = stub.id;
            }
            raw.program.assemblies.push_back(std::move(stub));
        }
        append_range_chunked(cls_hi, cls_start, static_cast<uint32_t>(pub_classes.size()));
    }

    // 1b) 非类公开子程序容器壳 __HIDDEN_TEMP_MOD__ (0x09xxxxxx)
    size_t container_asm_idx = std::string::npos;
    uint32_t container_asm_id = 0u;
    if (!pub_subs.empty()) {
        const uint32_t cont_serial = next_serial++;
        eobjparse::sections::Assembly cont;
        cont.id = edk::ids::SetLow24(edk::ids::kKindAssembly, cont_serial);
        cont.name = "__HIDDEN_TEMP_MOD__";
        container_asm_id = cont.id;
        container_asm_idx = raw.program.assemblies.size();
        raw.program.assemblies.push_back(std::move(cont));
        append_range_chunked(edk::ids::kKindAssembly, cont_serial, 1u);
    }

    // 1c) 公开自定义数据类型桩 (0x41xxxxxx)
    const size_t dt_base_idx = raw.program.dataTypes.size();
    if (!pub_dts.empty()) {
        const uint32_t dt_start = next_serial;
        raw.program.dataTypes.reserve(raw.program.dataTypes.size() + pub_dts.size());
        for (const auto* src : pub_dts) {
            eobjparse::sections::DataType stub;
            stub.id = edk::ids::SetLow24(edk::ids::kKindDataType, next_serial++);
            stub.flags = src->flags | 0x02u; // bit0=公开, bit1=隐藏
            stub.name = src->name;
            stub.remark = src->remark;
            mod_type_remap[src->id] = stub.id;
            mod_id_to_stub_id[src->id] = stub.id;
            if (auto it = old_snap.datatypes.find(stub.name); it != old_snap.datatypes.end()) {
                old_to_new[it->second] = stub.id;
            }
            raw.program.dataTypes.push_back(std::move(stub));
        }
        append_range_chunked(edk::ids::kKindDataType, dt_start, static_cast<uint32_t>(pub_dts.size()));
    }

    auto remap_mod_type = [&](uint32_t t) -> uint32_t {
        if (t == 0u || (t & 0x80000000u) != 0u) return t;
        if (const auto it = mod_type_remap.find(t); it != mod_type_remap.end()) {
            return it->second;
        }
        const uint32_t hi = (t >> 16u);
        if (hi > 0u && hi < 0x100u) {
            const uint16_t src_slot = static_cast<uint16_t>(hi - 1u);
            if (const auto it = mod_lib_remap.find(src_slot); it != mod_lib_remap.end()) {
                return (static_cast<uint32_t>(it->second + 1u) << 16u) | (t & 0xFFFFu);
            }
        }
        return t;
    };

    // 1d) 公开类方法桩 + 非类公开子程序桩 (0x04xxxxxx)
    const size_t h_base_idx = raw.program.handlers.size();
    const size_t total_pub_handlers = pub_methods.size() + pub_subs.size();
    if (total_pub_handlers > 0u) {
        const uint32_t h_start = next_serial;
        raw.program.handlers.reserve(raw.program.handlers.size() + total_pub_handlers);
        const eobjparse::bytes empty_stmt = store_detail::make_empty_statement_bytes();
        eobjparse::sections::HandlerCode empty_code;
        empty_code.statements = empty_stmt;
        (void)eobjparse::program::ReindexHandlerBlocks(empty_code);
        empty_code.offsets = eobjparse::program::DecodeStatementOffsets(
            {empty_code.statementOffsets.data(), empty_code.statementOffsets.size()});

        for (const auto& pm : pub_methods) {
            auto& owner_cls = raw.program.assemblies[cls_base_idx + pm.stub_cls_offset];
            eobjparse::sections::Handler stub;
            stub.id = edk::ids::SetLow24(edk::ids::kKindSubprogram, next_serial++);
            stub.assembly = owner_cls.id;
            stub.flags = pm.src->flags | 0x08u;
            stub.resultType = remap_mod_type(pm.src->resultType);
            stub.name = pm.src->name;
            stub.remark = pm.src->remark;
            stub.code = empty_code;
            mod_id_to_stub_id[pm.src->id] = stub.id;
            owner_cls.members.push_back(stub.id);
            owner_cls.memberIdsRaw.clear();
            if (auto it = old_snap.methods.find(owner_cls.name + '\x1F' + stub.name);
                it != old_snap.methods.end()) {
                old_to_new[it->second] = stub.id;
            }
            raw.program.handlers.push_back(std::move(stub));
        }
        std::unordered_map<std::string, size_t> sub_seen_rank;
        for (const auto* src : pub_subs) {
            eobjparse::sections::Handler stub;
            stub.id = edk::ids::SetLow24(edk::ids::kKindSubprogram, next_serial++);
            stub.assembly = container_asm_id;
            stub.flags = src->flags | 0x08u;
            stub.resultType = remap_mod_type(src->resultType);
            stub.name = src->name;
            stub.remark = src->remark;
            stub.code = empty_code;
            mod_id_to_stub_id[src->id] = stub.id;
            raw.program.assemblies[container_asm_idx].members.push_back(stub.id);
            raw.program.assemblies[container_asm_idx].memberIdsRaw.clear();
            const size_t rank = sub_seen_rank[stub.name]++;
            if (auto it = old_snap.subs.find(stub.name);
                it != old_snap.subs.end() && rank < it->second.size()) {
                old_to_new[it->second[rank]] = stub.id;
            }
            raw.program.handlers.push_back(std::move(stub));
        }
        if (raw.packageInfo.present) {
            raw.packageInfo.packageNames.resize(raw.program.handlers.size());
        }
        append_range_chunked(edk::ids::kKindSubprogram, h_start, static_cast<uint32_t>(total_pub_handlers));
    }

    // 1e) 公开全局变量桩 (0x05xxxxxx)
    if (!pub_globals.empty()) {
        const uint32_t g_start = next_serial;
        raw.program.globals.reserve(raw.program.globals.size() + pub_globals.size());
        for (const auto* src : pub_globals) {
            eobjparse::sections::Variable stub = *src;
            stub.decoded = true;
            stub.id = edk::ids::SetLow24(edk::ids::kKindVariable, next_serial++);
            stub.flags = static_cast<uint16_t>(src->flags | 0x0200u); // 保留 0x0100 公开位 + 置 0x0200 隐藏位
            stub.type = remap_mod_type(src->type);
            stub.rawBody.clear();
            mod_id_to_stub_id[src->id] = stub.id;
            if (auto it = old_snap.globals.find(stub.name); it != old_snap.globals.end()) {
                old_to_new[it->second] = stub.id;
            }
            raw.program.globals.push_back(std::move(stub));
        }
        raw.program.storedGlobalVariableCount = static_cast<uint32_t>(raw.program.globals.size());
        raw.program.globalVariablesRaw = eobjparse::sections::EncodeVariables(
            raw.program.globals, charset, false);
        append_range_chunked(edk::ids::kKindVariable, g_start, static_cast<uint32_t>(pub_globals.size()));
    }

    // 1f) 公开 DLL 命令桩 (0x0Axxxxxx)
    const size_t dll_base_idx = raw.program.dllCommands.size();
    if (!pub_dlls.empty()) {
        const uint32_t dll_start = next_serial;
        raw.program.dllCommands.reserve(raw.program.dllCommands.size() + pub_dlls.size());
        for (const auto* src : pub_dlls) {
            eobjparse::sections::DllCommand stub;
            stub.id = edk::ids::SetLow24(edk::ids::kKindDllCommand, next_serial++);
            stub.flags = src->flags | eobjparse::sections::kDllCommandHiddenFlag;
            stub.returnType = remap_mod_type(src->returnType);
            stub.name = src->name;
            stub.remark = src->remark;
            stub.library = src->library;
            stub.api = src->api;
            mod_id_to_stub_id[src->id] = stub.id;
            if (auto it = old_snap.dlls.find(stub.name); it != old_snap.dlls.end()) {
                old_to_new[it->second] = stub.id;
            }
            raw.program.dllCommands.push_back(std::move(stub));
        }
        append_range_chunked(edk::ids::kKindDllCommand, dll_start, static_cast<uint32_t>(pub_dlls.size()));
    }

    // 1g) 公开常量 / 图片 / 声音资源桩 (0x18 / 0x28 / 0x38)
    auto append_const_group = [&](const std::vector<const eobjparse::sections::ResourceConstant*>& group,
                                  uint32_t hi_bits,
                                  bool binary_placeholder) {
        if (group.empty()) return;
        const uint32_t c_start = next_serial;
        raw.resource.constants.reserve(raw.resource.constants.size() + group.size());
        for (const auto* src : group) {
            eobjparse::sections::ResourceConstant stub;
            stub.id = edk::ids::SetLow24(hi_bits, next_serial++);
            stub.kind = src->kind;
            stub.type = static_cast<uint16_t>(src->type | eobjparse::sections::kConstantHiddenFlag);
            stub.hidden = true;
            stub.name = src->name;
            stub.remark = src->remark;
            stub.complete = true;
            if (binary_placeholder) {
                stub.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Binary;
            } else {
                stub.decodedValue = src->decodedValue;
            }
            if (auto it = old_snap.consts.find(const_stub_key(stub.kind, stub.name));
                it != old_snap.consts.end()) {
                old_to_new[it->second] = stub.id;
            }
            raw.resource.constants.push_back(std::move(stub));
        }
        raw.resource.rawConstantCollection.clear();
        raw.resource.present = true;
        store_detail::ensure_section_slot(raw, eobjparse::archive::SectionKind::ProgramResource);
        append_range_chunked(hi_bits, c_start, static_cast<uint32_t>(group.size()));
    };
    append_const_group(pub_consts_val, (1u << 28u) | edk::ids::kKindResource, false);
    append_const_group(pub_consts_pic, (2u << 28u) | edk::ids::kKindResource, true);
    append_const_group(pub_consts_snd, (3u << 28u) | edk::ids::kKindResource, true);

    // ---- Phase 2: 分配类基类、数据结构成员、子程序参数、DLL 参数（绝不干扰顶层连续区间） ----

    for (size_t i = 0; i < pub_classes.size(); ++i) {
        const uint32_t src_base = pub_classes[i].src->baseClass;
        if (src_base != 0u && src_base != 0xFFFFFFFFu) {
            if (auto it = mod_type_remap.find(src_base); it != mod_type_remap.end()) {
                raw.program.assemblies[cls_base_idx + i].baseClass = it->second;
            }
        }
    }

    for (size_t i = 0; i < pub_dts.size(); ++i) {
        auto& stub = raw.program.dataTypes[dt_base_idx + i];
        const auto* src = pub_dts[i];
        stub.memberList.reserve(src->memberList.size());
        for (const auto& sm : src->memberList) {
            eobjparse::sections::Variable m = sm;
            m.decoded = true;
            m.id = edk::ids::SetLow24(edk::ids::kScopeMember | edk::ids::kKindVariable, next_serial++);
            m.type = remap_mod_type(sm.type);
            m.rawBody.clear();
            mod_id_to_stub_id[sm.id] = m.id;
            if (!m.name.empty()) {
                if (auto it = old_snap.dt_members.find(stub.name + '\x1F' + m.name);
                    it != old_snap.dt_members.end()) {
                    old_to_new[it->second] = m.id;
                }
            }
            stub.memberList.push_back(std::move(m));
        }
        stub.memberCount = static_cast<uint32_t>(stub.memberList.size());
        stub.membersRaw = eobjparse::sections::EncodeVariables(stub.memberList, charset, false);
    }

    auto populate_handler_args = [&](eobjparse::sections::Handler& stub,
                                     const eobjparse::sections::Handler& src) {
        stub.argumentVariables.reserve(src.argumentVariables.size());
        for (const auto& sa : src.argumentVariables) {
            eobjparse::sections::Variable arg = sa;
            arg.decoded = true;
            arg.id = edk::ids::SetLow24(edk::ids::kScopeLocal | edk::ids::kKindVariable, next_serial++);
            arg.type = remap_mod_type(sa.type);
            arg.rawBody.clear();
            mod_id_to_stub_id[sa.id] = arg.id;
            stub.argumentVariables.push_back(std::move(arg));
        }
        stub.argumentCount = static_cast<uint32_t>(stub.argumentVariables.size());
        stub.argumentsRaw = eobjparse::sections::EncodeVariables(stub.argumentVariables, charset, false);
    };
    for (size_t i = 0; i < pub_methods.size(); ++i) {
        populate_handler_args(raw.program.handlers[h_base_idx + i], *pub_methods[i].src);
    }
    for (size_t i = 0; i < pub_subs.size(); ++i) {
        populate_handler_args(raw.program.handlers[h_base_idx + pub_methods.size() + i], *pub_subs[i]);
    }

    for (size_t i = 0; i < pub_dlls.size(); ++i) {
        auto& stub = raw.program.dllCommands[dll_base_idx + i];
        const auto* src = pub_dlls[i];
        stub.parameterList.reserve(src->parameterList.size());
        for (const auto& sp : src->parameterList) {
            eobjparse::sections::Variable p = sp;
            p.decoded = true;
            p.id = edk::ids::SetLow24(edk::ids::kScopeLocal | edk::ids::kKindVariable, next_serial++);
            p.type = remap_mod_type(sp.type);
            p.rawBody.clear();
            mod_id_to_stub_id[sp.id] = p.id;
            stub.parameterList.push_back(std::move(p));
        }
        stub.parameterCount = static_cast<uint32_t>(stub.parameterList.size());
        stub.parametersRaw = eobjparse::sections::EncodeVariables(stub.parameterList, charset, false);
    }

    // 2.5 同步公开声明对应的扩展属性（@异步、@可错误、@JSON名 等），使 IDE 实时校验/补全/悬停与编译器一致
    if (!mod.extendedAttributes.entries.empty()) {
        bool copied_any_attr = false;
        for (const auto& ea : mod.extendedAttributes.entries) {
            const auto tit = mod_id_to_stub_id.find(ea.targetId);
            if (tit == mod_id_to_stub_id.end()) continue;
            uint32_t mapped_owner = 0u;
            if (ea.ownerId != 0u) {
                const auto oit = mod_id_to_stub_id.find(ea.ownerId);
                if (oit == mod_id_to_stub_id.end()) continue;
                mapped_owner = oit->second;
            }
            auto stub_ea = ea;
            stub_ea.targetId = tit->second;
            stub_ea.ownerId = mapped_owner;
            raw.extendedAttributes.entries.push_back(std::move(stub_ea));
            copied_any_attr = true;
        }
        if (copied_any_attr) {
            raw.extendedAttributes.present = true;
            store_detail::ensure_section_slot(raw, eobjparse::archive::SectionKind::ExtendedAttributes);
        }
    }

    // 3. 若替换了已有桩，自动重映射宿主声明里的类型引用，并登记旧 ID 名字以便合并重连字节码引用
    if (old_snap.had_any && !old_to_new.empty()) {
        auto remap_old = [&](uint32_t& id) -> bool {
            if (auto it = old_to_new.find(id); it != old_to_new.end() && it->second != id) {
                id = it->second;
                return true;
            }
            return false;
        };
        for (auto& a : raw.program.assemblies) {
            (void)remap_old(a.baseClass);
            bool vars_changed = false;
            for (auto& v : a.variableList) {
                if (remap_old(v.type)) { v.rawBody.clear(); vars_changed = true; }
            }
            if (vars_changed) {
                a.variablesRaw = eobjparse::sections::EncodeVariables(a.variableList, charset, false);
            }
        }
        for (auto& h : raw.program.handlers) {
            (void)remap_old(h.resultType);
            bool args_changed = false, locs_changed = false;
            for (auto& v : h.argumentVariables) {
                if (remap_old(v.type)) { v.rawBody.clear(); args_changed = true; }
            }
            for (auto& v : h.localVariables) {
                if (remap_old(v.type)) { v.rawBody.clear(); locs_changed = true; }
            }
            if (args_changed) {
                h.argumentsRaw = eobjparse::sections::EncodeVariables(h.argumentVariables, charset, false);
            }
            if (locs_changed) {
                h.localsRaw = eobjparse::sections::EncodeVariables(h.localVariables, charset, false);
            }
        }
        bool globals_changed = false;
        for (auto& g : raw.program.globals) {
            if (remap_old(g.type)) { g.rawBody.clear(); globals_changed = true; }
        }
        if (globals_changed) {
            raw.program.globalVariablesRaw = eobjparse::sections::EncodeVariables(raw.program.globals, charset, false);
        }
        for (auto& dt : raw.program.dataTypes) {
            bool mems_changed = false;
            for (auto& m : dt.memberList) {
                if (remap_old(m.type)) { m.rawBody.clear(); mems_changed = true; }
            }
            if (mems_changed) {
                dt.membersRaw = eobjparse::sections::EncodeVariables(dt.memberList, charset, false);
            }
        }
        for (auto& d : raw.program.dllCommands) {
            (void)remap_old(d.returnType);
            bool params_changed = false;
            for (auto& p : d.parameterList) {
                if (remap_old(p.type)) { p.rawBody.clear(); params_changed = true; }
            }
            if (params_changed) {
                d.parametersRaw = eobjparse::sections::EncodeVariables(d.parameterList, charset, false);
            }
        }
        for (const auto& [old_id, nm] : old_snap.id_to_name) {
            if (!nm.empty()) {
                raw.lostProgram.SetSavedName(old_id, nm);
                raw.lostProgram.present = true;
            }
        }
        if (raw.lostProgram.present) {
            store_detail::ensure_section_slot(raw, eobjparse::archive::SectionKind::LostProgram);
        }
    }

    if (next_serial > edk::ids::Low24(raw.program.allocatedId)) {
        raw.program.allocatedId = next_serial;
    }
    recompute_module_span_high_water(raw.moduleRecords);
    sync_aux_info2_records(raw);
    if (out_changed) *out_changed = true;
}

} // namespace decls_detail

bool sync_module_reference_stubs_from_disk(
    eobjparse::Project& raw,
    size_t mod_index,
    const std::string& resolved_ec_path_utf8,
    const std::string& password_utf8,
    bool* out_changed) {
    if (out_changed) *out_changed = false;
    if (mod_index >= raw.moduleRecords.modules.size()) return false;
    if (raw.moduleRecords.modules[mod_index].legacy) return false;
    const std::filesystem::path fs_path = utf8_to_fs_path(resolved_ec_path_utf8);
    if (fs_path.empty()) return false;
    auto loaded = eobjparse::LoadProjectFile(fs_path, password_utf8);
    if (!loaded) return false;
    decls_detail::sync_module_reference_stubs(raw, mod_index, *loaded, out_changed);
    return true;
}

void sync_missing_module_stubs(
    eobjparse::Project& raw,
    std::string_view project_file_or_dir_utf8,
    const std::vector<std::string>& configured_module_dirs,
    bool force_upgrade_partial) {
    for (size_t i = 0; i < raw.moduleRecords.modules.size(); ++i) {
        const auto& rec = raw.moduleRecords.modules[i];
        if (rec.legacy) continue;
        if (!force_upgrade_partial && !rec.ranges.empty()) continue;
        const std::string resolved = resolve_module_reference_path(
            rec.path, project_file_or_dir_utf8, configured_module_dirs);
        if (resolved.empty()) continue;
        auto loaded = eobjparse::LoadProjectFile(utf8_to_fs_path(resolved), "");
        if (!loaded) continue;
        if (!force_upgrade_partial && !decls_detail::module_has_stubbable_public_declarations(*loaded)) continue;
        decls_detail::sync_module_reference_stubs(raw, i, *loaded);
    }
}

} // namespace easycore_ide::core
