#include "ide_code_compiler_internal.hpp"

#include "eobjparse/program/statement.hpp"
#include "eobjparse/sections/program.hpp"
#include "eobjparse/sections/resource.hpp"

#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace easycore_ide::core::detail {

namespace {

std::string hex_id_str(uint32_t id) {
    char buf[16]{};
    std::snprintf(buf, sizeof(buf), "0x%08X", id);
    return buf;
}

std::string var_display_label(const eobjparse::sections::Variable& v) {
    return !v.name.empty() ? v.name : hex_id_str(v.id);
}

// 与 easycl/src/semantics/checker.cpp (10247) 对齐的纯置入代码叶子核心库命令白名单
bool is_allowed_boundary_leaf_core_cmd(uint32_t cmd) noexcept {
    switch (cmd) {
        case 0u:   // 如果
        case 1u:   // 如果真
        case 2u:   // 判断
        case 3u:   // 判断循环首
        case 4u:   // 判断循环尾
        case 5u:   // 循环判断首
        case 6u:   // 循环判断尾
        case 7u:   // 计次循环首
        case 8u:   // 计次循环尾
        case 9u:   // 变量循环首
        case 10u:  // 变量循环尾
        case 11u:  // 到循环尾
        case 12u:  // 跳出循环
        case 13u:  // 返回
        case 15u:  // 相乘
        case 16u:  // 相除
        case 19u:  // 相加
        case 20u:  // 相减
        case 21u:  // 负
        case 38u:  // 等于
        case 39u:  // 不等于
        case 40u:  // 小于
        case 41u:  // 大于
        case 42u:  // 小于或等于
        case 43u:  // 大于或等于
        case 45u:  // 并且
        case 46u:  // 或者
        case 47u:  // 取反
        case 52u:  // 赋值
        case 53u:  // 连续赋值
        case 56u:  // 取数组成员数
        case 57u:  // 取数组下标
        case 201u: // 选择
        case 202u: // 多项选择
        case 203u: // 是否为空
        case 205u: // 取数据类型尺寸
        case 417u: // 是否为调试版
        case 656u: // 置入代码
        case 666u: // 十六进制
        case 667u: // 二进制
        case 669u: // 交换变量
        case 670u: // 强制交换变量
        case 673u: // 类自身
        case 685u: // 条件宏是否存在
        case 688u: // 取数据类型标准尺寸
        case 689u: // 取地址
        case 690u: // 取数据地址
        case 691u: // 取子程序地址
        case 738u: // 仅执行分支
        case 807u: // 读自内存
        case 809u: // 取变量地址
        case 810u: // 取变量数据地址
            return true;
        default:
            return false;
    }
}

} // namespace

void validate_handler_boundary_encoding_gate(
    const eobjparse::Project& proj,
    const SdkMetadataIndex& sdk,
    const eobjparse::sections::Assembly& next_asm,
    const std::vector<eobjparse::sections::Handler>& compiled_handlers,
    const eobjparse::sections::Handler& h,
    const HandlerFlowTraits* traits,
    std::string_view raw_attr_value,
    int32_t attr_line,
    eobjparse::text::Charset charset,
    bool had_stmt_err,
    bool used_universal_layout,
    CodeCommitResult& out_result) {
    const auto enc = edk::attrs::try_parse_boundary_encoding(
        raw_attr_value, edk::attrs::BoundaryEncoding::Utf8);
    if (!enc || *enc == edk::attrs::BoundaryEncoding::Utf8) {
        return;
    }

    const bool is_windows_target = [&]() noexcept -> bool {
        if (proj.compileConditions.target) {
            return proj.compileConditions.target->windows();
        }
        const auto t = proj.systemInfo.target;
        return t != eobjparse::sections::CompileTarget::LinuxConsole &&
               t != eobjparse::sections::CompileTarget::LinuxModule;
    }();
    if (!is_windows_target) {
        const std::string_view trimmed = edk::attrs::trim_attr_ws(edk::attrs::strip_attr_quotes(raw_attr_value));
        out_result.diagnostics.push_back({
            attr_line, "10244",
            "扩展属性“@边界编码 = " + std::string(trimmed) +
                "”仅支持 Windows 目标平台，非 Windows 平台仅支持 UTF-8。",
            h.name, 0});
        return;
    }

    if (traits && traits->is_async) {
        out_result.diagnostics.push_back({
            attr_line, "10245",
            "@边界编码（非 UTF-8）不能与 @异步 组合使用：" + h.name,
            h.name, 0});
        return;
    }
    if (traits && traits->is_fallible) {
        out_result.diagnostics.push_back({
            attr_line, "10245",
            "@边界编码（非 UTF-8）不能与 @可错误 组合使用：" + h.name,
            h.name, 0});
        return;
    }

    for (const auto& p : h.argumentVariables) {
        if (p.type == edk::abi::sdt_all && (!(p.flags & 0x02u) || (p.flags & 0x08u))) {
            out_result.diagnostics.push_back({
                attr_line, "10249",
                "@边界编码（非 UTF-8）纯置入代码子程序“" + h.name + "”的参数“" + p.name +
                    "”为按值或数组通用型（置入代码下无运行期类型标签，无法安全转码），请改用参考通用型或明确文本型。",
                h.name, 0});
        }
    }

    struct TypeInspector {
        const eobjparse::Project& proj;
        const SdkMetadataIndex& sdk;
        const eobjparse::sections::Assembly& next_asm;
        eobjparse::text::Charset charset;

        bool is_window_or_text_sdk_type(uint32_t type) const {
            const uint32_t base = type & ~0x20000000u;
            if (base == edk::abi::kJsonDataType || base == 0x00010004u || base == 0x00030004u) return true;
            if (const auto* tm = sdk.find_type_by_id(base)) {
                if (tm->is_window_unit) return true;
                for (const auto& p : tm->properties) {
                    const uint32_t pt = p.value_type & ~0x20000000u;
                    if (pt == edk::abi::sdt_text || pt == edk::abi::sdt_all || pt == edk::abi::kJsonDataType) {
                        return true;
                    }
                }
            }
            return false;
        }

        bool has_text_or_any(uint32_t type, std::unordered_set<uint32_t>& visited) const {
            const uint32_t base = type & ~0x20000000u;
            if (base == edk::abi::sdt_text || base == edk::abi::sdt_all || is_window_or_text_sdk_type(base)) {
                return true;
            }
            if (edk::ids::KindByte(base) == 0x41u) {
                if (!visited.insert(base).second) return false;
                for (const auto& dt : proj.program.dataTypes) {
                    if (dt.id != base) continue;
                    std::vector<eobjparse::sections::Variable> members = dt.memberList;
                    if (members.empty() && dt.memberCount > 0 && !dt.membersRaw.empty()) {
                        members = eobjparse::sections::DecodeVariables(
                            dt.memberCount, {dt.membersRaw.data(), dt.membersRaw.size()}, charset);
                    }
                    for (const auto& f : members) {
                        if (has_text_or_any(f.type, visited)) return true;
                    }
                    return false;
                }
                return false;
            }
            if (edk::ids::AssemblyKindOf(base) == edk::ids::AssemblyKind::Class) {
                if (!visited.insert(base).second) return false;
                const eobjparse::sections::Assembly* cls =
                    (base == next_asm.id) ? &next_asm : proj.program.FindAssembly(base);
                if (cls) {
                    for (const auto& v : cls->variableList) {
                        if (has_text_or_any(v.type, visited)) return true;
                    }
                    if (cls->baseClass != 0u && has_text_or_any(cls->baseClass, visited)) return true;
                }
            }
            return false;
        }

        bool contains_text_or_any(uint32_t type) const {
            std::unordered_set<uint32_t> visited;
            return has_text_or_any(type, visited);
        }
    };
    const TypeInspector inspector{proj, sdk, next_asm, charset};

    for (const auto& loc : h.localVariables) {
        if ((loc.flags & 0x01u) && inspector.contains_text_or_any(loc.type)) {
            out_result.diagnostics.push_back({
                attr_line, "10248",
                "@边界编码（非 UTF-8）纯置入代码子程序“" + h.name +
                    "”禁止声明文本/通用型静态局部变量：" + var_display_label(loc) + "。",
                h.name, 0});
        }
    }

    if (had_stmt_err) {
        return;
    }

    const bool is_utf16 = (*enc == edk::attrs::BoundaryEncoding::Utf16);

    struct ExprTypeInfo {
        uint32_t type = 0u;
        bool     is_array = false;
        size_t   dims = 0u;
    };

    std::unordered_map<uint32_t, std::pair<std::string, std::string>> ext_text_vars;
    std::unordered_map<uint32_t, ExprTypeInfo> var_types;
    auto register_var = [&](const eobjparse::sections::Variable& v, bool param_flags) {
        const bool is_arr = (param_flags && (v.flags & 0x08u) != 0u) || v.dimensions != 0u || !v.arrayBounds.empty();
        const size_t dims = v.dimensions != 0u ? v.dimensions
            : (!v.arrayBounds.empty() ? v.arrayBounds.size() : (is_arr ? 1u : 0u));
        const uint32_t vt = v.type ? (v.type & ~0x20000000u) : static_cast<uint32_t>(edk::abi::sdt_int);
        var_types[v.id] = {vt, is_arr, dims};
    };
    for (const auto& p : h.argumentVariables) register_var(p, true);
    for (const auto& l : h.localVariables) register_var(l, false);
    for (const auto& g : proj.program.globals) {
        register_var(g, false);
        if (inspector.contains_text_or_any(g.type)) {
            ext_text_vars.emplace(g.id, std::pair{std::string("全局变量"), var_display_label(g)});
        }
    }
    for (const auto& a : proj.program.assemblies) {
        const auto& src_asm = (a.id == next_asm.id) ? next_asm : a;
        const std::string kind = src_asm.IsClass() ? "类成员变量" : "程序集变量";
        for (const auto& v : src_asm.variableList) {
            register_var(v, false);
            if (inspector.contains_text_or_any(v.type)) {
                ext_text_vars.emplace(v.id, std::pair{kind, var_display_label(v)});
            }
        }
    }
    std::unordered_map<uint32_t, std::string> form_units;
    for (const auto& form : proj.resource.forms) {
        form_units.emplace(form.id, form.name.empty() ? hex_id_str(form.id) : form.name);
        for (const auto& unit : form.units) {
            form_units.emplace(unit.id, unit.name.empty() ? hex_id_str(unit.id) : unit.name);
        }
    }

    auto is_allowed_spec_addr_cmd = [&](uint16_t lib, uint32_t cmd) -> bool {
        if (lib == 0u || (cmd != 1u && cmd != 2u && cmd != 3u)) return false;
        if (lib < proj.program.libraries.size()) {
            const auto& desc = proj.program.libraries[lib];
            if (edk::attrs::ascii_iequals(desc.guid, "A512548E76954B6E92C21055517615B0") ||
                edk::attrs::ascii_iequals(desc.file, "spec")) {
                return true;
            }
        }
        if (const auto* li = sdk.find_library_info(lib)) {
            if (edk::attrs::ascii_iequals(li->guid, "A512548E76954B6E92C21055517615B0") ||
                edk::attrs::ascii_iequals(li->file_stem, "spec")) {
                return true;
            }
        }
        return false;
    };

    struct BodyScanner {
        const eobjparse::Project& proj;
        const SdkMetadataIndex& sdk;
        const eobjparse::sections::Assembly& next_asm;
        const std::vector<eobjparse::sections::Handler>& compiled_handlers;
        const eobjparse::sections::Handler& h;
        const TypeInspector& inspector;
        int32_t attr_line;
        eobjparse::text::Charset charset;
        bool is_utf16;
        const std::unordered_map<uint32_t, std::pair<std::string, std::string>>& ext_text_vars;
        const std::unordered_map<uint32_t, ExprTypeInfo>& var_types;
        const std::unordered_map<uint32_t, std::string>& form_units;
        decltype(is_allowed_spec_addr_cmd)& is_spec_addr;
        CodeCommitResult& out_result;

        bool has_inline_code = false;
        bool reported_json_index = false;
        bool reported_utf16_concat = false;
        bool reported_utf16_compare = false;
        bool reported_utf16_copy = false;
        std::unordered_set<uint64_t> reported_bad_calls;
        std::unordered_set<uint32_t> reported_bad_vars;
        std::unordered_set<uint32_t> reported_bad_units;

        ExprTypeInfo resolve_member_type(uint32_t owner_type, uint32_t member_id) const {
            const uint32_t base = owner_type & ~0x20000000u;
            if (edk::ids::KindByte(base) == 0x41u) {
                for (const auto& dt : proj.program.dataTypes) {
                    if (dt.id != base) continue;
                    std::vector<eobjparse::sections::Variable> members = dt.memberList;
                    if (members.empty() && dt.memberCount > 0 && !dt.membersRaw.empty()) {
                        members = eobjparse::sections::DecodeVariables(
                            dt.memberCount, {dt.membersRaw.data(), dt.membersRaw.size()}, charset);
                    }
                    for (const auto& f : members) {
                        if (f.id == member_id) {
                            const bool is_arr = f.dimensions != 0u || !f.arrayBounds.empty();
                            const size_t dims = f.dimensions != 0u ? f.dimensions : f.arrayBounds.size();
                            const uint32_t ft = f.type ? (f.type & ~0x20000000u) : static_cast<uint32_t>(edk::abi::sdt_int);
                            return {ft, is_arr, dims};
                        }
                    }
                    break;
                }
            }
            if (edk::ids::AssemblyKindOf(base) == edk::ids::AssemblyKind::Class) {
                uint32_t cur_cls = base;
                std::unordered_set<uint32_t> seen;
                while (cur_cls != 0u && seen.insert(cur_cls).second) {
                    const eobjparse::sections::Assembly* cls =
                        (cur_cls == next_asm.id) ? &next_asm : proj.program.FindAssembly(cur_cls);
                    if (!cls) break;
                    for (const auto& f : cls->variableList) {
                        if (f.id == member_id) {
                            const bool is_arr = f.dimensions != 0u || !f.arrayBounds.empty();
                            const size_t dims = f.dimensions != 0u ? f.dimensions : f.arrayBounds.size();
                            const uint32_t ft = f.type ? (f.type & ~0x20000000u) : static_cast<uint32_t>(edk::abi::sdt_int);
                            return {ft, is_arr, dims};
                        }
                    }
                    cur_cls = cls->baseClass;
                }
            }
            if (const auto* tm = sdk.find_type_by_id(base)) {
                for (const auto& p : tm->properties) {
                    if (p.member_id == member_id) return {p.value_type & ~0x20000000u, false, 0u};
                }
            }
            if (auto vit = var_types.find(member_id); vit != var_types.end()) {
                return vit->second;
            }
            return {};
        }

        ExprTypeInfo infer_expr_type(const eobjparse::program::Argument& a) const {
            using Kind = eobjparse::program::Argument::Kind;
            ExprTypeInfo cur{};
            if (a.token == eobjparse::program::TokenByte(eobjparse::program::Token::ArrayLiteralBegin)) {
                if (!a.args.empty()) {
                    const auto elem = infer_expr_type(a.args.front());
                    return {elem.type, true, 1u};
                }
                return {0u, true, 1u};
            }
            if (a.kind == Kind::Text) {
                cur = {edk::abi::sdt_text, false, 0u};
            } else if (a.kind == Kind::ByteSet) {
                cur = {edk::abi::sdt_bin, false, 0u};
            } else if (a.kind == Kind::Boolean) {
                cur = {edk::abi::sdt_bool, false, 0u};
            } else if (a.kind == Kind::Number) {
                cur = {edk::abi::sdt_int, false, 0u};
            } else if (a.kind == Kind::UInt64) {
                cur = {edk::abi::sdt_uint64, false, 0u};
            } else if (a.kind == Kind::DateTime) {
                cur = {edk::abi::sdt_date_time, false, 0u};
            } else if (a.kind == Kind::Constant) {
                if (a.token == eobjparse::program::TokenByte(eobjparse::program::Token::SubprogramAddress)) {
                    cur = {edk::abi::sdt_sub_ptr, false, 0u};
                } else if (a.token == eobjparse::program::TokenByte(eobjparse::program::Token::ProjectConstant)) {
                    for (const auto& rc : proj.resource.constants) {
                        if (rc.id != a.id) continue;
                        if (rc.kind != edk::ids::ResourceKind::Constant)
                            cur = {edk::abi::sdt_bin, false, 0u};
                        else if (rc.decodedValue.kind == eobjparse::sections::ConstantValue::Kind::Text)
                            cur = {edk::abi::sdt_text, false, 0u};
                        else if (rc.decodedValue.kind == eobjparse::sections::ConstantValue::Kind::Number)
                            cur = {edk::abi::sdt_int, false, 0u};
                        break;
                    }
                }
            } else if (a.kind == Kind::Variable) {
                if (auto vit = var_types.find(a.id); vit != var_types.end()) {
                    cur = vit->second;
                }
            } else if (a.kind == Kind::Call && a.library == 0u && a.receiver.empty()) {
                if (a.command == 19u) { // 相加
                    bool is_text = false;
                    for (const auto& sub : a.args) {
                        const uint32_t t = infer_expr_type(sub).type;
                        if (t == edk::abi::sdt_text || t == edk::abi::sdt_all) is_text = true;
                    }
                    cur = {is_text ? static_cast<uint32_t>(edk::abi::sdt_text) : static_cast<uint32_t>(edk::abi::sdt_int),
                           false, 0u};
                } else if (a.command == 201u || a.command == 202u || a.command == 738u) { // 选择/多项选择/仅执行分支
                    for (size_t idx = 1u; idx < a.args.size(); ++idx) {
                        if (a.args[idx].kind != Kind::Empty) {
                            cur = infer_expr_type(a.args[idx]);
                            break;
                        }
                    }
                } else if ((a.command >= 38u && a.command <= 43u) || (a.command >= 45u && a.command <= 47u) ||
                           a.command == 807u) {
                    cur = {edk::abi::sdt_bool, false, 0u};
                } else if (a.command == 56u || a.command == 57u || a.command == 205u || a.command == 673u ||
                           (a.command >= 688u && a.command <= 691u) || a.command == 809u || a.command == 810u) {
                    cur = {edk::abi::sdt_int, false, 0u};
                }
            }
            for (const auto& acc : a.accessors) {
                if (acc.kind == Kind::Index) {
                    if (cur.type == edk::abi::kJsonDataType && !cur.is_array) {
                        cur = {edk::abi::kJsonDataType, false, 0u};
                    } else if (cur.is_array) {
                        if (cur.dims <= 1u) {
                            cur.is_array = false;
                            cur.dims = 0u;
                        } else {
                            --cur.dims;
                        }
                    }
                } else if (acc.kind == Kind::Member) {
                    const uint32_t owner = acc.owner != 0u ? (acc.owner & ~0x20000000u) : cur.type;
                    cur = resolve_member_type(owner, acc.id);
                }
            }
            return cur;
        }

        bool is_unsafe_utf16_copy_type(const ExprTypeInfo& info) const {
            if (info.type == 0u) return false;
            if (info.is_array) return inspector.contains_text_or_any(info.type);
            return info.type != edk::abi::sdt_text && inspector.contains_text_or_any(info.type);
        }

        void check_call(uint16_t call_lib, uint32_t call_cmd, bool has_receiver,
                        const std::vector<eobjparse::program::Argument>& call_args) {
            if (call_lib == 0xFFFFu) return;
            const uint64_t key = (static_cast<uint64_t>(call_lib) << 32u) | call_cmd;
            if (call_lib == 0u && !has_receiver) {
                if (call_cmd == 656u) {
                    has_inline_code = true;
                    return;
                }
                if (is_allowed_boundary_leaf_core_cmd(call_cmd)) {
                    if (is_utf16) {
                        if (call_cmd == 19u) { // 相加
                            for (const auto& arg : call_args) {
                                const uint32_t t = infer_expr_type(arg).type;
                                if (t == edk::abi::sdt_text || t == edk::abi::sdt_all) {
                                    if (!reported_utf16_concat) {
                                        reported_utf16_concat = true;
                                        out_result.diagnostics.push_back({
                                            attr_line, "10247",
                                            "@边界编码 UTF-16 纯置入代码子程序“" + h.name +
                                                "”禁止在易语句中使用 + 拼接 UTF-16 文本（仅支持单字节 NUL 文本，请改在置入代码中处理或拆到 UTF-8 包装层）。",
                                            h.name, 0});
                                    }
                                    break;
                                }
                            }
                        } else if (call_cmd >= 38u && call_cmd <= 43u) { // == != < > <= >=
                            for (const auto& arg : call_args) {
                                const uint32_t t = infer_expr_type(arg).type;
                                if (t == edk::abi::sdt_text || t == edk::abi::sdt_all) {
                                    if (!reported_utf16_compare) {
                                        reported_utf16_compare = true;
                                        out_result.diagnostics.push_back({
                                            attr_line, "10247",
                                            "@边界编码 UTF-16 纯置入代码子程序“" + h.name +
                                                "”禁止在易语句中直接比较 UTF-16 文本（比较运算符按单字节扫描，请改在置入代码中处理或拆到 UTF-8 包装层）。",
                                            h.name, 0});
                                    }
                                    break;
                                }
                            }
                        } else if (call_cmd == 52u || call_cmd == 53u) { // 赋值 / 连续赋值
                            for (const auto& arg : call_args) {
                                if (is_unsafe_utf16_copy_type(infer_expr_type(arg))) {
                                    if (!reported_utf16_copy) {
                                        reported_utf16_copy = true;
                                        out_result.diagnostics.push_back({
                                            attr_line, "10247",
                                            "@边界编码 UTF-16 纯置入代码子程序“" + h.name +
                                                "”禁止在易语句中整体拷贝含文本的结构体、文本数组或通用型值（请逐字段/元素操作或改在置入代码中处理）。",
                                            h.name, 0});
                                    }
                                    break;
                                }
                            }
                        } else if (call_cmd == 201u || call_cmd == 202u || call_cmd == 738u) { // 选择/多项选择/仅执行分支
                            for (size_t idx = 1u; idx < call_args.size(); ++idx) {
                                if (is_unsafe_utf16_copy_type(infer_expr_type(call_args[idx]))) {
                                    if (!reported_utf16_copy) {
                                        reported_utf16_copy = true;
                                        out_result.diagnostics.push_back({
                                            attr_line, "10247",
                                            "@边界编码 UTF-16 纯置入代码子程序“" + h.name +
                                                "”禁止在易语句中整体拷贝含文本的结构体、文本数组或通用型值（请逐字段/元素操作或改在置入代码中处理）。",
                                            h.name, 0});
                                    }
                                    break;
                                }
                            }
                        } else if (call_cmd == 13u && call_args.size() == 1u &&
                                   call_args[0].kind != eobjparse::program::Argument::Kind::Empty) { // 返回
                            if (is_unsafe_utf16_copy_type(infer_expr_type(call_args[0]))) {
                                if (!reported_utf16_copy) {
                                    reported_utf16_copy = true;
                                    out_result.diagnostics.push_back({
                                        attr_line, "10247",
                                        "@边界编码 UTF-16 纯置入代码子程序“" + h.name +
                                            "”禁止在易语句中直接返回含文本的结构体、文本数组或通用型值（底层深拷贝按单字节扫描）。",
                                        h.name, 0});
                                }
                            }
                        }
                    }
                    return;
                }
                if (!reported_bad_calls.insert(key).second) return;
                std::string cname = sdk.resolve_command_name(0u, call_cmd);
                if (cname.empty()) cname = "核心库命令#" + std::to_string(call_cmd);
                out_result.diagnostics.push_back({
                    attr_line, "10247",
                    "@边界编码（非 UTF-8）纯置入代码子程序“" + h.name +
                        "”禁止调用运行时核心库命令：" + cname + "。",
                    h.name, 0});
                return;
            }
            if (call_lib == 0xFFFEu) {
                if (!reported_bad_calls.insert(key).second) return;
                std::string cname;
                for (const auto& ch : compiled_handlers) {
                    if (ch.id == call_cmd) { cname = ch.name; break; }
                }
                if (cname.empty()) {
                    if (const auto* callee = proj.program.FindHandler(call_cmd)) cname = callee->name;
                }
                if (cname.empty()) cname = hex_id_str(call_cmd);
                out_result.diagnostics.push_back({
                    attr_line, "10247",
                    "@边界编码（非 UTF-8）纯置入代码子程序“" + h.name +
                        "”禁止调用其他子程序：" + cname + "。",
                    h.name, 0});
                return;
            }
            if (call_lib == 0xFFFDu) {
                if (!reported_bad_calls.insert(key).second) return;
                std::string cname;
                for (const auto& d : proj.program.dllCommands) {
                    if (d.id == call_cmd) { cname = d.name; break; }
                }
                if (cname.empty()) cname = hex_id_str(call_cmd);
                out_result.diagnostics.push_back({
                    attr_line, "10247",
                    "@边界编码（非 UTF-8）纯置入代码子程序“" + h.name +
                        "”禁止调用外部 DLL 命令：" + cname + "。",
                    h.name, 0});
                return;
            }
            if (!has_receiver && is_spec_addr(call_lib, call_cmd)) return;
            if (!reported_bad_calls.insert(key).second) return;
            std::string cname = sdk.resolve_command_name(call_lib, call_cmd);
            if (cname.empty()) {
                std::string lib_name;
                if (call_lib < proj.program.libraries.size() && !proj.program.libraries[call_lib].file.empty()) {
                    lib_name = proj.program.libraries[call_lib].file;
                } else if (const auto* li = sdk.find_library_info(call_lib); li && !li->file_stem.empty()) {
                    lib_name = li->file_stem;
                } else {
                    lib_name = "支持库#" + std::to_string(call_lib);
                }
                cname = lib_name + ".命令#" + std::to_string(call_cmd);
            }
            out_result.diagnostics.push_back({
                attr_line, "10247",
                "@边界编码（非 UTF-8）纯置入代码子程序“" + h.name +
                    "”禁止调用外部支持库命令：" + cname + "。",
                h.name, 0});
        }

        void check_unit_id(uint32_t id) {
            if (auto uit = form_units.find(id); uit != form_units.end()) {
                if (reported_bad_units.insert(id).second) {
                    out_result.diagnostics.push_back({
                        attr_line, "10248",
                        "@边界编码（非 UTF-8）纯置入代码子程序“" + h.name +
                            "”禁止读写窗体或控件属性：" + uit->second + "。",
                        h.name, 0});
                }
                return;
            }
            const uint32_t kb = edk::ids::KindByte(id);
            if (kb == 0x52u || kb == 0x06u || kb == 0x16u) {
                if (reported_bad_units.insert(id).second) {
                    out_result.diagnostics.push_back({
                        attr_line, "10248",
                        "@边界编码（非 UTF-8）纯置入代码子程序“" + h.name +
                            "”禁止读写窗体或控件属性：" + hex_id_str(id) + "。",
                        h.name, 0});
                }
            }
        }

        void report_unit_prop_owner(uint32_t owner_type) {
            if (owner_type == 0u) return;
            if (edk::ids::AllType(owner_type) == edk::ids::kKindForm) {
                check_unit_id(owner_type);
                return;
            }
            if (const auto* tm = sdk.find_type_by_id(owner_type); tm && tm->is_window_unit) {
                if (reported_bad_units.insert(owner_type).second) {
                    out_result.diagnostics.push_back({
                        attr_line, "10248",
                        "@边界编码（非 UTF-8）纯置入代码子程序“" + h.name +
                            "”禁止读写窗体或控件属性：" + (tm->name.empty() ? hex_id_str(owner_type) : tm->name) + "。",
                        h.name, 0});
                }
            }
        }

        void visit_arg(const eobjparse::program::Argument& a) {
            using Kind = eobjparse::program::Argument::Kind;
            ExprTypeInfo cur{};
            if (a.kind == Kind::Call) {
                check_call(a.library, a.command, !a.receiver.empty(), a.args);
            } else if (a.kind == Kind::Variable) {
                if (auto tit = var_types.find(a.id); tit != var_types.end()) {
                    cur = tit->second;
                }
                if (auto vit = ext_text_vars.find(a.id); vit != ext_text_vars.end()) {
                    if (reported_bad_vars.insert(a.id).second) {
                        out_result.diagnostics.push_back({
                            attr_line, "10248",
                            "@边界编码（非 UTF-8）纯置入代码子程序“" + h.name +
                                "”禁止直接读写外部文本/通用型" + vit->second.first + "：" + vit->second.second + "。",
                            h.name, 0});
                    }
                } else {
                    check_unit_id(a.id);
                }
            }
            for (const auto& r : a.receiver) visit_arg(r);
            for (const auto& sub : a.args) visit_arg(sub);
            for (const auto& acc : a.accessors) {
                if (acc.kind == Kind::Member) {
                    if (auto vit = ext_text_vars.find(acc.id); vit != ext_text_vars.end()) {
                        if (reported_bad_vars.insert(acc.id).second) {
                            out_result.diagnostics.push_back({
                                attr_line, "10248",
                                "@边界编码（非 UTF-8）纯置入代码子程序“" + h.name +
                                    "”禁止直接读写外部文本/通用型" + vit->second.first + "：" + vit->second.second + "。",
                                h.name, 0});
                        }
                    } else {
                        check_unit_id(acc.id);
                    }
                    const uint32_t owner_tid = acc.owner != 0u ? (acc.owner & ~0x20000000u) : cur.type;
                    report_unit_prop_owner(owner_tid);
                    cur = resolve_member_type(owner_tid, acc.id);
                } else if (acc.kind == Kind::Index) {
                    const bool has_text_index = !acc.args.empty() && acc.args[0].kind == Kind::Text;
                    if (((cur.type == edk::abi::kJsonDataType && !cur.is_array) || has_text_index) && !reported_json_index) {
                        reported_json_index = true;
                        out_result.diagnostics.push_back({
                            attr_line, "10247",
                            "@边界编码（非 UTF-8）纯置入代码子程序“" + h.name +
                                "”禁止调用运行时 JSON 下标访问。",
                            h.name, 0});
                    } else if (cur.is_array) {
                        if (cur.dims <= 1u) {
                            cur.is_array = false;
                            cur.dims = 0u;
                        } else {
                            --cur.dims;
                        }
                    }
                }
                visit_arg(acc);
            }
        }
    };

    BodyScanner scanner{
        proj, sdk, next_asm, compiled_handlers, h, inspector, attr_line, charset, is_utf16,
        ext_text_vars, var_types, form_units, is_allowed_spec_addr_cmd, out_result};
    if (used_universal_layout) {
        out_result.diagnostics.push_back({
            attr_line, "10248",
            "@边界编码（非 UTF-8）纯置入代码子程序“" + h.name + "”禁止读写窗体或控件属性。",
            h.name, 0});
    }
    if (auto decoded = eobjparse::program::DecodeStatementsForEmission(
            {h.code.statements.data(), h.code.statements.size()}, charset)) {
        for (const auto& row : *decoded) {
            const auto tok = static_cast<eobjparse::program::Token>(row.tag);
            if ((tok == eobjparse::program::Token::CallStatement ||
                 tok == eobjparse::program::Token::CaseStatement ||
                 tok == eobjparse::program::Token::LoopBegin ||
                 tok == eobjparse::program::Token::LoopTail) &&
                (row.flags & 0x20u)) {
                continue;
            }
            if (tok == eobjparse::program::Token::CallStatement && row.hasCall && row.library == 0xFFFFu) {
                continue;
            }
            if (row.hasCall) {
                scanner.check_call(row.library, row.command, row.receiver.kind != eobjparse::program::Argument::Kind::None,
                                   row.arguments);
            }
            if (row.receiver.kind != eobjparse::program::Argument::Kind::None) {
                scanner.visit_arg(row.receiver);
            }
            for (const auto& arg : row.arguments) {
                scanner.visit_arg(arg);
            }
        }
    }

    if (!scanner.has_inline_code) {
        out_result.diagnostics.push_back({
            attr_line, "10246",
            "子程序“" + h.name + "”标注了非 UTF-8 的 @边界编码，必须包含至少 1 处「置入代码」（仅限纯汇编叶子子程序）。",
            h.name, 0});
    }
}

} // namespace easycore_ide::core::detail
