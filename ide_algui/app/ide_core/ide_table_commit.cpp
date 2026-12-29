#include "ide_table_commit.hpp"
#include "ide_code_compiler_internal.hpp"
#include "ide_project_store.hpp"
#include "ide_universal_symbols.hpp"

#include "eobjparse/sections/program.hpp"
#include "eobjparse/sections/resource.hpp"

#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace easycore_ide::core {

namespace {

bool parse_unsigned(std::string_view text, uint64_t& value) {
    const bool hex = text.starts_with("0x") || text.starts_with("0X");
    if (hex) text.remove_prefix(2);
    const char* end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value, hex ? 16 : 10);
    return result.ec == std::errc{} && result.ptr == end;
}

bool parse_wide_uint64(std::string_view text, uint64_t& value) {
    // 0x17 stores binary64. Keep integer spellings outside the safe range
    // in the existing 0x24 token, before strtod can discard the low bits.
    return parse_unsigned(text, value) &&
           value >= (uint64_t{1} << std::numeric_limits<double>::digits);
}

} // namespace

// commit_globals_source / commit_datatypes_source / commit_dll_commands_source / commit_constants_source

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

namespace {

bool parse_resource_directive(std::string_view line,
                              edk::ids::ResourceKind& out_kind,
                              std::string_view& out_rest) {
    struct Entry {
        std::string_view kw;
        edk::ids::ResourceKind kind;
    };
    static constexpr Entry kDirectives[] = {
        {".图片资源", edk::ids::ResourceKind::Picture},
        {".声音资源", edk::ids::ResourceKind::Sound},
        {".图片", edk::ids::ResourceKind::Picture},
        {".声音", edk::ids::ResourceKind::Sound},
        {".资源", edk::ids::ResourceKind::Picture},
    };
    for (const auto& e : kDirectives) {
        if (starts_with_directive(line, e.kw)) {
            out_kind = e.kind;
            out_rest = line.substr(e.kw.size());
            return true;
        }
    }
    return false;
}

bool parse_resource_placeholder_bytes(std::string_view val, size_t& out_bytes) {
    val = trim_ascii_sv(val);
    if (!val.empty() && val.front() != '<') {
        // 新格式：资源表内容列只显示字节数
        std::string_view num = val;
        static constexpr std::string_view kSuffix = "字节";
        if (num.ends_with(kSuffix)) num.remove_suffix(kSuffix.size());
        num = trim_ascii_sv(num);
        if (num.empty()) return false;
        size_t n = 0u;
        const auto res = std::from_chars(num.data(), num.data() + num.size(), n, 10);
        if (res.ec != std::errc{} || res.ptr != num.data() + num.size()) return false;
        out_bytes = n;
        return true;
    }
    if (val.size() < 6u || val.front() != '<' || val.back() != '>') return false;
    std::string_view inner = trim_ascii_sv(val.substr(1u, val.size() - 2u));
    static constexpr std::string_view kPrefixes[] = {"图片", "声音", "二进制", "资源"};
    bool matched_prefix = false;
    for (std::string_view p : kPrefixes) {
        if (inner.starts_with(p)) {
            inner.remove_prefix(p.size());
            matched_prefix = true;
            break;
        }
    }
    if (!matched_prefix) return false;
    inner = trim_ascii_sv(inner);
    static constexpr std::string_view kSuffix = "字节";
    if (!inner.ends_with(kSuffix)) return false;
    inner.remove_suffix(kSuffix.size());
    inner = trim_ascii_sv(inner);
    if (inner.empty()) return false;
    size_t n = 0u;
    const auto res = std::from_chars(inner.data(), inner.data() + inner.size(), n, 10);
    if (res.ec != std::errc{} || res.ptr != inner.data() + inner.size()) return false;
    out_bytes = n;
    return true;
}

} // namespace

bool commit_resources_source(eobjparse::Project& proj,
                             std::string_view source_utf8,
                             CodeCommitResult& out_result) {
    out_result = CodeCommitResult{};
    out_result.ok = false;

    const auto charset = proj.Charset();
    std::vector<eobjparse::sections::ResourceConstant> preserved;
    std::vector<const eobjparse::sections::ResourceConstant*> existing_visible;
    std::unordered_map<std::string, size_t> existing_by_name;
    std::unordered_set<std::string> non_res_visible_names;
    preserved.reserve(proj.resource.constants.size());

    for (const auto& c : proj.resource.constants) {
        const bool is_bin =
            (c.kind == edk::ids::ResourceKind::Picture || c.kind == edk::ids::ResourceKind::Sound);
        if (c.hidden || !is_bin) {
            preserved.push_back(c);
            if (!c.hidden && !c.name.empty()) {
                non_res_visible_names.insert(c.name);
            }
        } else {
            if (!c.name.empty()) {
                existing_by_name.try_emplace(c.name, existing_visible.size());
            }
            existing_visible.push_back(&c);
        }
    }

    detail::StagedIdAllocator id_alloc(proj.program.allocatedId);
    std::vector<std::string_view> lines;
    detail::split_lines(source_utf8, lines);

    std::unordered_set<std::string> incoming_names;
    for (const auto& raw_line : lines) {
        const std::string_view t = trim_ascii_sv(raw_line);
        edk::ids::ResourceKind dk = edk::ids::ResourceKind::Picture;
        std::string_view rest;
        if (!parse_resource_directive(t, dk, rest)) continue;
        const auto fields = split_decl_fields(rest, 4, true);
        if (!fields.empty() && !fields[0].empty()) incoming_names.insert(fields[0]);
    }

    std::unordered_set<size_t> claimed_existing;
    std::unordered_set<std::string> emitted_names;
    size_t visible_row_idx = 0;

    for (size_t i = 0; i < lines.size(); ++i) {
        const int32_t ln = static_cast<int32_t>(i + 1);
        const std::string_view t = trim_ascii_sv(lines[i]);
        if (t.empty() || starts_with_directive(t, ".版本") || t.front() == '\'') continue;

        edk::ids::ResourceKind dir_kind = edk::ids::ResourceKind::Picture;
        std::string_view rest;
        if (!parse_resource_directive(t, dir_kind, rest)) continue;

        const auto fields = split_decl_fields(rest, 4, true);
        if (fields.empty() || fields[0].empty()) {
            out_result.diagnostics.push_back({ln, "E6001", "资源声明缺少名称", {}});
            ++visible_row_idx;
            continue;
        }
        const std::string& name = fields[0];
        if (non_res_visible_names.count(name) != 0u) {
            out_result.diagnostics.push_back({ln, "E6003", "资源“" + name + "”与已有常量重名", name});
            ++visible_row_idx;
            continue;
        }
        if (!emitted_names.insert(name).second) {
            out_result.diagnostics.push_back({ln, "E6003", "资源“" + name + "”重复声明", name});
            ++visible_row_idx;
            continue;
        }

        const std::string_view val_sv = fields.size() > 1 ? trim_ascii_sv(fields[1]) : std::string_view{};
        size_t placeholder_bytes = 0u;
        const bool has_placeholder = parse_resource_placeholder_bytes(val_sv, placeholder_bytes);

        const eobjparse::sections::ResourceConstant* matched = nullptr;
        if (auto it = existing_by_name.find(name);
            it != existing_by_name.end() && !claimed_existing.count(it->second)) {
            claimed_existing.insert(it->second);
            matched = existing_visible[it->second];
        } else if (has_placeholder) {
            // 在资源表第 0 列直接改名时，按同行序/载荷字节数承接原二进制载荷与原始 0x28/0x38 ID
            auto can_claim_renamed = [&](size_t k) -> bool {
                if (k >= existing_visible.size() || claimed_existing.count(k)) return false;
                const auto* old = existing_visible[k];
                if (incoming_names.count(old->name) != 0u) return false;
                return binary_resource_payload_span(*old).size() == placeholder_bytes;
            };
            if (can_claim_renamed(visible_row_idx)) {
                claimed_existing.insert(visible_row_idx);
                matched = existing_visible[visible_row_idx];
            } else {
                for (size_t k = 0; k < existing_visible.size(); ++k) {
                    if (can_claim_renamed(k)) {
                        claimed_existing.insert(k);
                        matched = existing_visible[k];
                        break;
                    }
                }
            }
        }

        eobjparse::sections::ResourceConstant c;
        const bool is_public = (fields.size() > 2 && fields[2].find("公开") != std::string::npos);
        if (matched) {
            c = *matched;
            c.name = name;
            c.type = static_cast<uint16_t>(
                (c.type & ~(eobjparse::sections::kConstantPublicFlag | 0x01u)) |
                (is_public ? eobjparse::sections::kConstantPublicFlag : 0x00u));
            c.hidden = (c.type & eobjparse::sections::kConstantHiddenFlag) != 0u;
            c.remark = fields.size() > 3 ? fields[3] : std::string{};
            if (c.rawValue.empty()) {
                c.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Binary;
                c.rawValue = eobjparse::sections::EncodeConstantValue(c.decodedValue, charset);
            }
            c.rawBody.clear();
            c.complete = true;
        } else {
            const uint32_t hi = (dir_kind == edk::ids::ResourceKind::Sound)
                                    ? ((3u << 28u) | edk::ids::kKindResource)
                                    : ((2u << 28u) | edk::ids::kKindResource);
            c.id = id_alloc.next(hi);
            c.kind = dir_kind;
            c.name = name;
            c.type = is_public ? eobjparse::sections::kConstantPublicFlag : 0x00u;
            c.hidden = false;
            c.remark = fields.size() > 3 ? fields[3] : std::string{};
            c.decodedValue = eobjparse::sections::ConstantValue{};
            c.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Binary;
            c.decodedValue.binary.clear();
            c.rawValue = eobjparse::sections::EncodeConstantValue(c.decodedValue, charset);
            c.rawBody.clear();
            c.complete = true;
        }

        preserved.push_back(std::move(c));
        ++visible_row_idx;
    }

    if (!out_result.diagnostics.empty()) {
        out_result.ok = false;
        return false;
    }

    id_alloc.commit_to(proj);
    proj.resource.present = true;
    proj.resource.constants = std::move(preserved);
    proj.resource.rawConstantCollection.clear();
    out_result.ok = true;
    return true;
}

bool commit_constants_source(eobjparse::Project& proj,
                             edk::ids::ResourceKind kind,
                             std::string_view source_utf8,
                             CodeCommitResult& out_result,
                             const SdkMetadataIndex* sdk) {
    out_result = CodeCommitResult{};
    out_result.ok = false;
    if (kind != edk::ids::ResourceKind::Constant) {
        return commit_resources_source(proj, source_utf8, out_result);
    }

    const auto charset = proj.Charset();
    std::unordered_map<std::string, eobjparse::sections::ResourceConstant> existing;
    std::vector<const eobjparse::sections::ResourceConstant*> existing_visible;
    std::vector<eobjparse::sections::ResourceConstant> preserved;
    for (const auto& c : proj.resource.constants) {
        if (c.hidden || c.kind != kind) {
            preserved.push_back(c);
        } else {
            existing_visible.push_back(&c);
            if (!c.name.empty()) existing.emplace(c.name, c);
        }
    }

    detail::StagedIdAllocator id_alloc(proj.program.allocatedId);

    std::vector<std::string_view> lines;
    detail::split_lines(source_utf8, lines);

    std::unordered_set<std::string> incoming_names;
    for (size_t i = 0; i < lines.size(); ++i) {
        const std::string_view t = trim_ascii_sv(lines[i]);
        if (!starts_with_directive(t, ".常量")) continue;
        const auto fields = split_decl_fields(t.substr(std::string_view(".常量").size()), 4, true);
        if (!fields.empty() && !fields[0].empty()) incoming_names.insert(fields[0]);
    }
    std::unordered_set<size_t> claimed_existing;
    auto text_byte_len = [](const std::string& s) noexcept -> size_t {
        const size_t p = s.find('\0');
        return p == std::string::npos ? s.size() : p;
    };
    size_t visible_row_idx = 0;

    for (size_t i = 0; i < lines.size(); ++i) {
        const int32_t ln = static_cast<int32_t>(i + 1);
        const std::string_view t = trim_ascii_sv(lines[i]);
        if (t.empty() || starts_with_directive(t, ".版本") || t.front() == '\'') continue;
        if (!starts_with_directive(t, ".常量")) continue;

        const auto fields = split_decl_fields(t.substr(std::string_view(".常量").size()), 4, true);
        if (fields.empty() || fields[0].empty()) {
            out_result.diagnostics.push_back({ln, "E6001", "常量声明缺少名称", {}});
            ++visible_row_idx;
            continue;
        }
        if (fields[0] == "程序版本" && fields.size() > 3 &&
            fields[3].find("暂无工程常量") != std::string::npos) {
            continue;
        }

        eobjparse::sections::ResourceConstant c;
        c.kind = edk::ids::ResourceKind::Constant;
        c.name = fields[0];
        bool dup_const = false;
        for (const auto& prev_c : preserved) {
            if (!prev_c.hidden && prev_c.name == c.name) {
                dup_const = true;
                out_result.diagnostics.push_back(
                    {ln, "E6003",
                     prev_c.kind == edk::ids::ResourceKind::Constant
                         ? ("常量“" + c.name + "”重复声明")
                         : ("常量“" + c.name + "”与已有资源重名"),
                     c.name});
                break;
            }
        }
        if (!dup_const) {
            if (auto it = existing.find(c.name); it != existing.end()) c.id = it->second.id;
            else c.id = id_alloc.next(0x18000000u);
        } else {
            c.id = id_alloc.next(0x18000000u);
        }
        c.type = (fields.size() > 2 && fields[2].find("公开") != std::string::npos) ? eobjparse::sections::kConstantPublicFlag : 0x00u;
        if (fields.size() > 3) c.remark = fields[3];

        const std::string_view val_sv = fields.size() > 1 ? trim_ascii_sv(fields[1]) : std::string_view{};
        using CVK = eobjparse::sections::ConstantValue::Kind;
        bool reused_raw_value = false;
        size_t placeholder_len = 0;
        if (val_sv.empty()) {
            c.decodedValue.kind = CVK::Empty;
        } else if (is_constant_length_placeholder(val_sv, &placeholder_len)) {
            const eobjparse::sections::ResourceConstant* matched = nullptr;
            if (auto it = existing.find(c.name);
                it != existing.end() && it->second.decodedValue.kind == CVK::Text) {
                matched = &it->second;
                for (size_t k = 0; k < existing_visible.size(); ++k) {
                    if (existing_visible[k]->name == c.name) {
                        claimed_existing.insert(k);
                        break;
                    }
                }
            } else {
                // 支持在常量表第 0 列重命名长文本常量时按同行序/字节长度承接原文本
                auto can_claim_renamed = [&](size_t k) -> bool {
                    if (k >= existing_visible.size() || claimed_existing.count(k)) return false;
                    const auto* old = existing_visible[k];
                    if (incoming_names.count(old->name)) return false;
                    return old->decodedValue.kind == CVK::Text &&
                           text_byte_len(old->decodedValue.text) == placeholder_len;
                };
                if (can_claim_renamed(visible_row_idx)) {
                    claimed_existing.insert(visible_row_idx);
                    matched = existing_visible[visible_row_idx];
                } else {
                    for (size_t k = 0; k < existing_visible.size(); ++k) {
                        if (can_claim_renamed(k)) {
                            claimed_existing.insert(k);
                            matched = existing_visible[k];
                            break;
                        }
                    }
                }
                if (matched && !dup_const) c.id = matched->id;
            }
            if (matched) {
                c.decodedValue = matched->decodedValue;
                if ((matched->type & eobjparse::sections::kConstantLongTextFlag) != 0u ||
                    constant_text_uses_length_placeholder(c.decodedValue.text)) {
                    c.type |= eobjparse::sections::kConstantLongTextFlag;
                }
                if (!matched->rawValue.empty()) {
                    c.rawValue = matched->rawValue;
                    reused_raw_value = true;
                }
            } else {
                out_result.diagnostics.push_back(
                    {ln, "E6002", "长文本占位符未关联原常量内容，请双击单元格在多行编辑器中输入: " + c.name, c.name});
                ++visible_row_idx;
                continue;
            }
        } else if (val_sv == "真" || val_sv == "假") {
            c.decodedValue.kind = CVK::Boolean;
            c.decodedValue.booleanRaw = (val_sv == "真") ? 0xFFFFu : 0x0000u;
        } else if (detail::is_quoted_easy_literal(val_sv)) {
            c.decodedValue.kind = CVK::Text;
            c.decodedValue.text = unquote_easy_literal(val_sv);
            c.decodedValue.textHasNul = true;
            c.decodedValue.textLengthZero = false;
            if (constant_text_uses_length_placeholder(c.decodedValue.text)) {
                c.type |= eobjparse::sections::kConstantLongTextFlag;
            }
        } else if (val_sv.size() >= 2 && val_sv.front() == '[' && val_sv.back() == ']') {
            double serial = 0.0;
            if (!easy_lang::parse_statement_ole_datetime(val_sv.substr(1, val_sv.size() - 2), serial)) {
                out_result.diagnostics.push_back({ln, "E6002", "无效的日期时间常量值: " + std::string(val_sv), c.name});
                ++visible_row_idx;
                continue;
            }
            c.decodedValue.kind = CVK::DateTime;
            c.decodedValue.dateTime = serial;
        } else {
            uint64_t u64 = 0;
            if (parse_wide_uint64(val_sv, u64)) {
                c.decodedValue.kind = CVK::UInt64;
                c.decodedValue.uint64Value = u64;
            } else {
                char* endp = nullptr;
                const std::string vs(val_sv);
                const double d = std::strtod(vs.c_str(), &endp);
                if (endp && *endp == '\0') {
                    c.decodedValue.kind = CVK::Number;
                    c.decodedValue.number = d;
                } else {
                    // 未加引号的文本回退存为文本常量
                    c.decodedValue.kind = CVK::Text;
                    c.decodedValue.text = vs;
                    c.decodedValue.textHasNul = true;
                    c.decodedValue.textLengthZero = false;
                    if (constant_text_uses_length_placeholder(c.decodedValue.text)) {
                        c.type |= eobjparse::sections::kConstantLongTextFlag;
                    }
                }
            }
        }

        if (!reused_raw_value) {
            c.rawValue = eobjparse::sections::EncodeConstantValue(c.decodedValue, charset);
        }
        c.rawBody.clear();
        c.complete = true;
        preserved.push_back(std::move(c));
        ++visible_row_idx;
    }

    if (!out_result.diagnostics.empty()) {
        out_result.ok = false;
        return false;
    }

    if (proj.systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp &&
        !proj.resource.forms.empty()) {
        // Commit the edited text and component identities together. Do not
        // detach a designer from its resources on an invalid constants edit.
        eobjparse::Project staged;
        staged.program.allocatedId = id_alloc.cursor;
        staged.resource.forms = proj.resource.forms;
        staged.resource.constants = std::move(preserved);
        for (size_t i = 0; i < staged.resource.forms.size(); ++i) {
            const auto& f = staged.resource.forms[i];
            if (!eobjparse::universal::style(staged.resource, f) ||
                !(sdk ? sync_universal_form(staged, i, *sdk)
                      : sync_universal_form(staged, i, SdkMetadataIndex{}))) {
                out_result.ok = false;
                out_result.diagnostics.push_back({1, "E6005", f.name + " 的布局或样式无效，请保留设计器所用的文本常量", {}});
                return false;
            }
        }
        proj.resource.forms = std::move(staged.resource.forms);
        preserved = std::move(staged.resource.constants);
        id_alloc.cursor = staged.program.allocatedId;
    }
    id_alloc.commit_to(proj);
    proj.resource.present = true;
    proj.resource.constants = std::move(preserved);
    proj.resource.rawConstantCollection.clear();
    out_result.ok = true;
    return true;
}

} // namespace easycore_ide::core
