#include "ide_code_compiler_internal.hpp"

#include "eobjparse/sections/program.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace easycore_ide::core {

// commit_globals_source / commit_datatypes_source / commit_dll_commands_source

bool commit_globals_source(eobjparse::Project& proj,
                           std::string_view source_utf8,
                           const SdkMetadataIndex& sdk,
                           CodeCommitResult& out_result) {
    out_result = CodeCommitResult{};
    out_result.ok = false;
    const auto charset = proj.Charset();

    std::unordered_map<std::string, uint32_t> existing_ids;
    std::vector<eobjparse::sections::Variable> hidden_globals;
    for (const auto& g : proj.program.globals) {
        if (g.flags & 0x0200u) hidden_globals.push_back(g);
        else if (!g.name.empty()) existing_ids.try_emplace(g.name, g.id);
    }

    detail::StagedIdAllocator id_alloc(proj.program.allocatedId);

    std::vector<std::string_view> lines;
    detail::split_lines(source_utf8, lines);
    std::vector<eobjparse::sections::Variable> next_globals = std::move(hidden_globals);
    std::vector<eobjparse::sections::ExtendedAttribute> pending_attrs;
    uint32_t last_global_id = 0u;

    for (size_t i = 0; i < lines.size(); ++i) {
        const int32_t ln = static_cast<int32_t>(i + 1);
        const std::string_view t = trim_ascii_sv(lines[i]);
        if (t.empty() || starts_with_directive(t, ".版本") || t.front() == '\'') continue;
        if (starts_with_directive(t, ".属性")) {
            const detail::PendingAttrSpec spec{
                .target_id = last_global_id,
                .owner_id = 0u,
                .target_kind = eobjparse::sections::AttrTargetKind::Global,
                .has_anchor = true,
                .line_no = ln,
                .sub_ctx = next_globals.empty() ? std::string{} : next_globals.back().name,
                .missing_name_code = "E3003",
                .missing_anchor_code = {},
                .missing_anchor_message = {},
                .dup_code = "E3005",
                .dup_scope_label = "全局变量声明",
            };
            (void)detail::parse_and_queue_pending_attr(t, sdk, spec, pending_attrs, out_result);
            continue;
        }
        if (!starts_with_directive(t, ".全局变量")) continue;

        const auto fields = split_decl_fields(t.substr(std::string_view(".全局变量").size()), 5, true);
        if (fields.empty() || fields[0].empty()) {
            last_global_id = 0u;
            continue;
        }
        // 忽略占位示例行（若用户未修改过）
        if (fields.size() > 4 && fields[4].find("暂无全局变量") != std::string::npos &&
            fields[0] == "示例全局计数") {
            last_global_id = 0u;
            continue;
        }
        eobjparse::sections::Variable v;
        v.decoded = true;
        v.name = fields[0];
        bool dup_global = false;
        for (const auto& prev_g : next_globals) {
            if (!(prev_g.flags & 0x0200u) && prev_g.name == v.name) {
                dup_global = true;
                out_result.diagnostics.push_back({ln, "E3004", "全局变量“" + v.name + "”重复声明", {}});
                break;
            }
        }
        if (!dup_global) {
            if (auto it = existing_ids.find(v.name); it != existing_ids.end()) v.id = it->second;
            else v.id = id_alloc.next(edk::ids::kKindVariable);
        } else {
            v.id = id_alloc.next(edk::ids::kKindVariable);
        }
        std::string type_err;
        v.type = (fields.size() > 1 && !fields[1].empty())
                     ? detail::declaration_type(proj, sdk, fields[1], &type_err)
                     : edk::abi::sdt_int;
        if (v.type == 0u) {
            out_result.diagnostics.push_back({ln, "E3002",
                                              !type_err.empty() ? type_err : ("未知全局变量类型: " + fields[1]), {}});
            v.type = edk::abi::sdt_int;
        }
        if (fields.size() > 2 && fields[2].find("公开") != std::string::npos) v.flags |= 0x0100u;
        if (fields.size() > 3) detail::parse_array_bounds(fields[3], v);
        if (fields.size() > 4 && !fields[4].empty()) {
            v.remark = fields[4];
            v.hadRemarkField = true;
        }
        last_global_id = v.id;
        next_globals.push_back(std::move(v));
    }

    if (detail::has_error_diagnostics(out_result)) {
        out_result.ok = false;
        return false;
    }
    for (const auto& [gn, gid] : existing_ids) {
        (void)gn;
        proj.extendedAttributes.RemoveForTarget(gid, 0u);
    }
    for (auto& ea : pending_attrs) {
        proj.extendedAttributes.Add(std::move(ea));
    }
    id_alloc.commit_to(proj);
    proj.program.globals = std::move(next_globals);
    proj.program.storedGlobalVariableCount = static_cast<uint32_t>(proj.program.globals.size());
    proj.program.globalVariablesRaw = eobjparse::sections::EncodeVariables(proj.program.globals, charset, false);
    out_result.ok = true;
    return true;
}

bool commit_datatypes_source(eobjparse::Project& proj,
                             std::string_view source_utf8,
                             const SdkMetadataIndex& sdk,
                             CodeCommitResult& out_result) {
    out_result = CodeCommitResult{};
    out_result.ok = false;
    const auto charset = proj.Charset();

    struct ExistingDt {
        uint32_t id = 0;
        std::unordered_map<std::string, uint32_t> members;
    };
    std::unordered_map<std::string, ExistingDt> existing;
    std::vector<eobjparse::sections::DataType> hidden_dts;
    for (const auto& dt : proj.program.dataTypes) {
        if (dt.flags & 0x02u) { hidden_dts.push_back(dt); continue; }
        ExistingDt e;
        e.id = dt.id;
        for (const auto& m : dt.memberList) e.members.try_emplace(m.name, m.id);
        existing.emplace(dt.name, std::move(e));
    }

    detail::StagedIdAllocator id_alloc(proj.program.allocatedId);

    std::vector<std::string_view> lines;
    detail::split_lines(source_utf8, lines);

    // Pass 1: Pre-register all .数据类型 names & IDs so members can forward-reference
    // structs declared later in the same file (e.g. 公开程序集 -> 公开函数 -> 函数参数).
    std::unordered_map<std::string, uint32_t> forward_dt_ids;
    for (size_t i = 0; i < lines.size(); ++i) {
        const std::string_view t = trim_ascii_sv(lines[i]);
        if (!starts_with_directive(t, ".数据类型")) continue;
        const auto fields = split_decl_fields(t.substr(std::string_view(".数据类型").size()), 3);
        if (fields.empty() || fields[0].empty()) continue;
        if (fields[0] == "示例结构" && fields.size() > 2 &&
            fields[2].find("暂无自定义数据类型") != std::string::npos) {
            continue;
        }
        if (forward_dt_ids.find(fields[0]) == forward_dt_ids.end()) {
            if (auto it = existing.find(fields[0]); it != existing.end()) {
                forward_dt_ids.emplace(fields[0], it->second.id);
            } else {
                forward_dt_ids.emplace(fields[0], id_alloc.next(edk::ids::kKindDataType));
            }
        }
    }

    std::vector<eobjparse::sections::DataType> next_dts = std::move(hidden_dts);
    std::vector<eobjparse::sections::ExtendedAttribute> pending_attrs;
    bool skip_placeholder = false;
    uint32_t last_attr_target = 0u;
    uint32_t last_attr_owner = 0u;
    auto last_attr_kind = eobjparse::sections::AttrTargetKind::DataType;

    for (size_t i = 0; i < lines.size(); ++i) {
        const int32_t ln = static_cast<int32_t>(i + 1);
        const std::string_view t = trim_ascii_sv(lines[i]);
        if (t.empty() || starts_with_directive(t, ".版本") || t.front() == '\'') continue;

        if (starts_with_directive(t, ".属性")) {
            if (skip_placeholder) continue;
            const detail::PendingAttrSpec spec{
                .target_id = last_attr_target,
                .owner_id = last_attr_owner,
                .target_kind = last_attr_kind,
                .has_anchor = true,
                .line_no = ln,
                .sub_ctx = next_dts.empty() ? std::string{} : next_dts.back().name,
                .missing_name_code = "E4005",
                .missing_anchor_code = "E4006",
                .missing_anchor_message = "'.属性' 必须紧跟在 '.数据类型' 或 '.成员' 之下",
                .dup_code = "E4007",
                .dup_scope_label = "数据类型声明",
            };
            (void)detail::parse_and_queue_pending_attr(t, sdk, spec, pending_attrs, out_result);
            continue;
        }

        if (starts_with_directive(t, ".数据类型")) {
            const auto fields = split_decl_fields(t.substr(std::string_view(".数据类型").size()), 3);
            if (fields.empty() || fields[0].empty()) {
                out_result.diagnostics.push_back({ln, "E4001", "数据类型声明缺少名称", {}});
                skip_placeholder = true;
                last_attr_target = 0u;
                continue;
            }
            if (fields[0] == "示例结构" && fields.size() > 2 &&
                fields[2].find("暂无自定义数据类型") != std::string::npos) {
                skip_placeholder = true;
                last_attr_target = 0u;
                continue;
            }
            skip_placeholder = false;
            eobjparse::sections::DataType dt;
            dt.name = fields[0];
            bool dup_dt = false;
            for (const auto& prev_dt : next_dts) {
                if (!(prev_dt.flags & 0x02u) && prev_dt.name == dt.name) {
                    dup_dt = true;
                    out_result.diagnostics.push_back({ln, "E4007", "数据类型“" + dt.name + "”重复声明", dt.name});
                    break;
                }
            }
            if (!dup_dt) {
                if (auto fit = forward_dt_ids.find(dt.name); fit != forward_dt_ids.end()) dt.id = fit->second;
                else if (auto it = existing.find(dt.name); it != existing.end()) dt.id = it->second.id;
                else dt.id = id_alloc.next(edk::ids::kKindDataType);
            } else {
                dt.id = id_alloc.next(edk::ids::kKindDataType);
            }
            if (fields.size() > 1 && fields[1].find("公开") != std::string::npos) dt.flags |= 0x01u;
            if (fields.size() > 2) dt.remark = fields[2];
            last_attr_target = dt.id;
            last_attr_owner = 0u;
            last_attr_kind = eobjparse::sections::AttrTargetKind::DataType;
            next_dts.push_back(std::move(dt));
            continue;
        }

        if (starts_with_directive(t, ".成员")) {
            if (skip_placeholder) continue;
            if (next_dts.empty()) {
                out_result.diagnostics.push_back({ln, "E4002", "'.成员' 必须位于 '.数据类型' 之下", {}});
                continue;
            }
            auto& dt = next_dts.back();
            const auto fields = split_decl_fields(t.substr(std::string_view(".成员").size()), 5, true);
            if (fields.empty() || fields[0].empty()) {
                last_attr_target = 0u;
                continue;
            }
            eobjparse::sections::Variable m;
            m.decoded = true;
            m.name = fields[0];
            bool dup_member = false;
            for (const auto& prev_m : dt.memberList) {
                if (prev_m.name == m.name) {
                    dup_member = true;
                    out_result.diagnostics.push_back({
                        ln, "E4008", "成员“" + m.name + "”在数据类型“" + dt.name + "”中重复声明", dt.name});
                    break;
                }
            }
            uint32_t reused = 0u;
            if (!dup_member) {
                if (auto it = existing.find(dt.name); it != existing.end()) {
                    if (auto mit = it->second.members.find(m.name); mit != it->second.members.end())
                        reused = mit->second;
                }
            }
            m.id = reused ? reused : id_alloc.next(edk::ids::kScopeMember | edk::ids::kKindVariable);
            std::string type_err;
            m.type = (fields.size() > 1 && !fields[1].empty())
                         ? detail::declaration_type(proj, sdk, fields[1], &type_err)
                         : edk::abi::sdt_int;
            if (m.type == 0u && type_err.empty()) {
                // 允许引用同页定义的数据类型（含前向引用）
                if (auto fit = forward_dt_ids.find(fields[1]); fit != forward_dt_ids.end()) {
                    m.type = fit->second;
                } else {
                    for (const auto& prev_dt : next_dts) {
                        if (prev_dt.name == fields[1]) { m.type = prev_dt.id; break; }
                    }
                }
            }
            if (m.type == 0u) {
                out_result.diagnostics.push_back({ln, "E4004",
                                                  !type_err.empty() ? type_err : ("未知成员类型: " + fields[1]),
                                                  dt.name});
                m.type = edk::abi::sdt_int;
            }
            if (fields.size() > 2 && fields[2].find("传址") != std::string::npos) m.flags |= 0x01u;
            if (fields.size() > 3) detail::parse_array_bounds(fields[3], m);
            if (fields.size() > 4 && !fields[4].empty()) {
                m.remark = fields[4];
                m.hadRemarkField = true;
            }
            last_attr_target = m.id;
            last_attr_owner = dt.id;
            last_attr_kind = eobjparse::sections::AttrTargetKind::Member;
            dt.memberList.push_back(std::move(m));
        }
    }

    if (detail::has_error_diagnostics(out_result)) {
        out_result.ok = false;
        return false;
    }

    for (const auto& [dtn, edt] : existing) {
        (void)dtn;
        proj.extendedAttributes.RemoveForTarget(edt.id, 0u);
        proj.extendedAttributes.RemoveForOwner(edt.id);
    }
    for (auto& ea : pending_attrs) {
        proj.extendedAttributes.Add(std::move(ea));
    }

    for (auto& dt : next_dts) {
        dt.memberCount = static_cast<uint32_t>(dt.memberList.size());
        dt.membersRaw = eobjparse::sections::EncodeVariables(dt.memberList, charset, false);
    }
    id_alloc.commit_to(proj);
    proj.program.dataTypes = std::move(next_dts);
    out_result.ok = true;
    return true;
}

bool commit_dll_commands_source(eobjparse::Project& proj,
                                std::string_view source_utf8,
                                const SdkMetadataIndex& sdk,
                                CodeCommitResult& out_result) {
    out_result = CodeCommitResult{};
    out_result.ok = false;
    const auto charset = proj.Charset();

    struct ExistingDll {
        uint32_t id = 0;
        std::unordered_map<std::string, uint32_t> params;
    };
    std::unordered_map<uint32_t, ExistingDll> existing;
    std::unordered_map<std::string, std::vector<uint32_t>> existing_dll_ids;
    std::unordered_map<std::string, size_t> dll_occurrences;
    std::unordered_map<uint32_t, int32_t> dll_lines;
    std::vector<eobjparse::sections::DllCommand> hidden_dlls;
    for (const auto& cmd : proj.program.dllCommands) {
        if (cmd.flags & 0x04u) { hidden_dlls.push_back(cmd); continue; }
        ExistingDll ed;
        ed.id = cmd.id;
        for (const auto& p : cmd.parameterList) ed.params.try_emplace(p.name, p.id);
        existing_dll_ids[cmd.name].push_back(cmd.id);
        existing.emplace(cmd.id, std::move(ed));
    }

    detail::StagedIdAllocator id_alloc(proj.program.allocatedId);

    std::vector<std::string_view> lines;
    detail::split_lines(source_utf8, lines);
    std::vector<eobjparse::sections::DllCommand> next_dlls = std::move(hidden_dlls);
    std::vector<eobjparse::sections::ExtendedAttribute> pending_attrs;
    bool skip_placeholder = false;
    uint32_t last_attr_target = 0u;
    uint32_t last_attr_owner = 0u;
    auto last_attr_kind = eobjparse::sections::AttrTargetKind::DllCommand;

    for (size_t i = 0; i < lines.size(); ++i) {
        const int32_t ln = static_cast<int32_t>(i + 1);
        const std::string_view t = trim_ascii_sv(lines[i]);
        if (t.empty() || starts_with_directive(t, ".版本") || t.front() == '\'') continue;

        if (starts_with_directive(t, ".属性")) {
            if (skip_placeholder) continue;
            const detail::PendingAttrSpec spec{
                .target_id = last_attr_target,
                .owner_id = last_attr_owner,
                .target_kind = last_attr_kind,
                .has_anchor = true,
                .line_no = ln,
                .sub_ctx = next_dlls.empty() ? std::string{} : next_dlls.back().name,
                .missing_name_code = "E5004",
                .missing_anchor_code = {},
                .missing_anchor_message = {},
                .dup_code = "E5007",
                .dup_scope_label = "动态库声明",
            };
            (void)detail::parse_and_queue_pending_attr(t, sdk, spec, pending_attrs, out_result);
            continue;
        }

        if (starts_with_directive(t, ".DLL命令")) {
            auto is_quoted_field = [](std::string_view s) {
                const auto tv = trim_ascii_sv(s);
                return (tv.size() >= 2 && tv.front() == '"' && tv.back() == '"') ||
                       (tv.size() >= 6 && tv.starts_with("“") && tv.ends_with("”"));
            };
            auto unquote_field = [](std::string_view s) -> std::string {
                std::string_view tv = trim_ascii_sv(s);
                if (tv.size() >= 2 && tv.front() == '"' && tv.back() == '"') {
                    tv = tv.substr(1, tv.size() - 2);
                } else if (tv.size() >= 6 && tv.starts_with("“") && tv.ends_with("”")) {
                    tv = tv.substr(3, tv.size() - 6);
                }
                return std::string(tv);
            };

            const auto fields = split_decl_fields(t.substr(std::string_view(".DLL命令").size()), 6, true);
            if (fields.empty() || fields[0].empty()) {
                out_result.diagnostics.push_back({ln, "E5001", "动态库命令缺少名称", {}});
                skip_placeholder = true;
                last_attr_target = 0u;
                continue;
            }
            if (fields[0] == "示例API" && fields.size() > 3 &&
                (fields[3].find("暂无外部 DLL 命令") != std::string::npos ||
                 fields[3].find("暂无外部动态库命令") != std::string::npos)) {
                skip_placeholder = true;
                last_attr_target = 0u;
                continue;
            }
            skip_placeholder = false;
            eobjparse::sections::DllCommand cmd;
            cmd.name = fields[0];
            const auto occurrence = dll_occurrences[cmd.name]++;
            const auto& prev_ids = existing_dll_ids[cmd.name];
            cmd.id = occurrence < prev_ids.size() ? prev_ids[occurrence] : id_alloc.next(edk::ids::kKindDllCommand);
            dll_lines[cmd.id] = ln;
            if (fields.size() > 1 && !fields[1].empty()) {
                std::string type_err;
                cmd.returnType = detail::declaration_type(proj, sdk, fields[1], &type_err);
                if (cmd.returnType == 0u) {
                    out_result.diagnostics.push_back({ln, "E5002",
                                                      !type_err.empty() ? type_err : ("未知动态库命令返回类型: " + fields[1]),
                                                      cmd.name});
                }
            }
            // 兼容标准易语言 6 列写法：.DLL命令 名称, 返回类型, "库名.dll", "入口名", 公开, 备注
            // 以及 IDE 表格 4 列写法：.DLL命令 名称, 返回类型, 公开, 备注（后续紧跟 .DLL库 / .DLL入口）
            const bool std_six_col =
                (fields.size() >= 3 && is_quoted_field(fields[2])) ||
                fields.size() >= 5 ||
                (fields.size() >= 4 && is_quoted_field(fields[3]) && fields[2].find("公开") == std::string::npos);
            if (std_six_col) {
                if (fields.size() > 2) cmd.library = unquote_field(fields[2]);
                if (fields.size() > 3) cmd.api = unquote_field(fields[3]);
                if (fields.size() > 4 && fields[4].find("公开") != std::string::npos) cmd.flags |= eobjparse::sections::kDllCommandPublicFlag;
                if (fields.size() > 5) cmd.remark = fields[5];
            } else {
                if (fields.size() > 2 && fields[2].find("公开") != std::string::npos) cmd.flags |= eobjparse::sections::kDllCommandPublicFlag;
                if (fields.size() > 3) cmd.remark = fields[3];
            }
            last_attr_target = cmd.id;
            last_attr_owner = 0u;
            last_attr_kind = eobjparse::sections::AttrTargetKind::DllCommand;
            next_dlls.push_back(std::move(cmd));
            continue;
        }
        if (skip_placeholder || next_dlls.empty()) continue;

        if (starts_with_directive(t, ".DLL库")) {
            std::string_view v = trim_ascii_sv(t.substr(std::string_view(".DLL库").size()));
            if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
            next_dlls.back().library = std::string(v);
            continue;
        }
        if (starts_with_directive(t, ".DLL入口")) {
            std::string_view v = trim_ascii_sv(t.substr(std::string_view(".DLL入口").size()));
            if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
            next_dlls.back().api = std::string(v);
            continue;
        }
        const bool is_dll_param = starts_with_directive(t, ".DLL参数");
        const bool is_std_param = !is_dll_param && starts_with_directive(t, ".参数");
        if (is_dll_param || is_std_param) {
            auto& cmd = next_dlls.back();
            const size_t prefix_len = is_dll_param ? std::string_view(".DLL参数").size() : std::string_view(".参数").size();
            const auto fields = split_decl_fields(t.substr(prefix_len), 5);
            if (fields.empty() || fields[0].empty()) {
                last_attr_target = 0u;
                continue;
            }
            eobjparse::sections::Variable p;
            p.decoded = true;
            p.name = fields[0];
            bool dup_dll_param = false;
            for (const auto& prev_p : cmd.parameterList) {
                if (prev_p.name == p.name) {
                    dup_dll_param = true;
                    out_result.diagnostics.push_back({
                        ln, "W5006", "动态库参数“" + p.name + "”在动态库命令“" + cmd.name + "”中重复声明", cmd.name, 1});
                    break;
                }
            }
            uint32_t reused = 0u;
            if (!dup_dll_param) {
                if (auto it = existing.find(cmd.id); it != existing.end()) {
                    if (auto pit = it->second.params.find(p.name); pit != it->second.params.end())
                        reused = pit->second;
                }
            }
            p.id = reused ? reused : id_alloc.next(edk::ids::kScopeDllParam | edk::ids::kKindVariable);
            std::string type_err;
            p.type = (fields.size() > 1 && !fields[1].empty())
                         ? detail::declaration_type(proj, sdk, fields[1], &type_err)
                         : edk::abi::sdt_int;
            if (p.type == 0u) {
                out_result.diagnostics.push_back({ln, "E5003",
                                                  !type_err.empty() ? type_err : ("未知动态库参数类型: " + fields[1]),
                                                  cmd.name});
                p.type = edk::abi::sdt_int;
            }
            if (is_dll_param) {
                if (fields.size() > 2 && (fields[2].find("传址") != std::string::npos || fields[2].find("参考") != std::string::npos))
                    p.flags |= 0x02u;
                if (fields.size() > 3 && fields[3].find("数组") != std::string::npos) p.flags |= 0x08u;
                if (fields.size() > 4 && !fields[4].empty()) {
                    p.remark = fields[4];
                    p.hadRemarkField = true;
                }
            } else {
                // 标准 .参数 名称, 类型, [传址/参考/数组], 备注（也兼容 5 列）
                if (fields.size() > 2) {
                    if (fields[2].find("传址") != std::string::npos || fields[2].find("参考") != std::string::npos)
                        p.flags |= 0x02u;
                    if (fields[2].find("数组") != std::string::npos) p.flags |= 0x08u;
                }
                if (fields.size() > 4) {
                    if (fields[3].find("数组") != std::string::npos) p.flags |= 0x08u;
                    if (!fields[4].empty()) { p.remark = fields[4]; p.hadRemarkField = true; }
                } else if (fields.size() > 3 && !fields[3].empty()) {
                    if (trim_ascii_sv(fields[3]) == "数组") {
                        p.flags |= 0x08u;
                    } else {
                        p.remark = fields[3];
                        p.hadRemarkField = true;
                    }
                }
            }
            last_attr_target = p.id;
            last_attr_owner = cmd.id;
            last_attr_kind = eobjparse::sections::AttrTargetKind::DllParam;
            cmd.parameterList.push_back(std::move(p));
        }
    }

    for (const auto& cmd : next_dlls) {
        if (!(cmd.flags & 0x04u) && dll_occurrences[cmd.name] > 1 && !detail::has_condition(pending_attrs, cmd.id)) {
            out_result.diagnostics.push_back({dll_lines.at(cmd.id), "E5005",
                "动态库命令“" + cmd.name + "”重复声明，同名实现应分别指定启用条件", cmd.name});
        }
    }

    if (detail::has_error_diagnostics(out_result)) {
        out_result.ok = false;
        return false;
    }

    for (const auto& [dn, ed] : existing) {
        (void)dn;
        proj.extendedAttributes.RemoveForTarget(ed.id, 0u);
        proj.extendedAttributes.RemoveForOwner(ed.id);
    }
    for (auto& ea : pending_attrs) {
        proj.extendedAttributes.Add(std::move(ea));
    }

    for (auto& cmd : next_dlls) {
        cmd.parameterCount = static_cast<uint32_t>(cmd.parameterList.size());
        cmd.parametersRaw = eobjparse::sections::EncodeVariables(cmd.parameterList, charset, false);
    }
    id_alloc.commit_to(proj);
    proj.program.dllCommands = std::move(next_dlls);
    out_result.ok = true;
    return true;
}

} // namespace easycore_ide::core
