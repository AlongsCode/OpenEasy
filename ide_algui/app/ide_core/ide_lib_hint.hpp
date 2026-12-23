#pragma once

#include "ide_code_compiler.hpp"

#include <cstdio>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::core {

// 跨平台支持库树 & 底部「提示」面板格式化器（对齐原版 e.exe / MFC SupportLibrary.cpp）
//   - 无平台 UI 依赖，Windows / Linux 行为一致
//   - 覆盖全部 9 类节点：支持库根、命令类别、全局命令/对象方法、数据类型组、数据类型、
//     成员属性、结构成员/枚举常量值、组件事件、常量组、库常量

inline constexpr const char* kLibCategoryGroupHint =
    "命令类别将支持库中的命令分为若干类，以便于用户寻找所需要的命令。";
inline constexpr const char* kLibDataTypeGroupHint =
    "库定义数据类型列表。";
inline constexpr const char* kLibConstantGroupHint =
    "库常量为支持库所定义的逻辑值、数值或文本，可以直接在程序中使用。";

/// 剥离原版支持库类别字符串前 4 位数字编号（如 "0001流程控制" -> "流程控制"）
inline std::string strip_lib_category_prefix(std::string_view raw) {
    if (raw.size() > 4 &&
        raw[0] >= '0' && raw[0] <= '9' &&
        raw[1] >= '0' && raw[1] <= '9' &&
        raw[2] >= '0' && raw[2] <= '9' &&
        raw[3] >= '0' && raw[3] <= '9') {
        return std::string(raw.substr(4));
    }
    return std::string(raw);
}

namespace detail {

inline bool ends_with_sentence_punct(std::string_view s) noexcept {
    if (s.empty()) return false;
    const char last = s.back();
    if (last == '.' || last == '!' || last == '?' || last == ';') return true;
    if (s.ends_with("。") || s.ends_with("！") || s.ends_with("？") || s.ends_with("；")) return true;
    return false;
}

inline const char* system_type_cn(uint32_t dt) noexcept {
    switch (static_cast<edk::abi::SystemDataType>(dt)) {
        case edk::abi::SystemDataType::Byte:         return "字节型";
        case edk::abi::SystemDataType::Short:        return "短整数型";
        case edk::abi::SystemDataType::Int:          return "整数型";
        case edk::abi::SystemDataType::Int64:        return "长整数型";
        case edk::abi::SystemDataType::Float:        return "小数型";
        case edk::abi::SystemDataType::Double:       return "双精度小数型";
        case edk::abi::SystemDataType::Bool:         return "逻辑型";
        case edk::abi::SystemDataType::DateTime:     return "日期时间型";
        case edk::abi::SystemDataType::SubPtr:       return "子程序指针";
        case edk::abi::SystemDataType::Text:         return "文本型";
        case edk::abi::SystemDataType::Bin:          return "字节集";
        case edk::abi::SystemDataType::All:          return "通用型";
        case edk::abi::SystemDataType::Statement:    return "条件语句型";
        case edk::abi::SystemDataType::UInt16:       return "短正整数型";
        case edk::abi::SystemDataType::UInt32:       return "正整数型";
        case edk::abi::SystemDataType::UInt64:       return "长正整数型";
        case edk::abi::SystemDataType::PlatformInt:  return "平台整数型";
        case edk::abi::SystemDataType::PlatformUInt: return "平台正整数型";
        default:                                     return "";
    }
}

inline const char* system_type_en(uint32_t dt) noexcept {
    switch (static_cast<edk::abi::SystemDataType>(dt)) {
        case edk::abi::SystemDataType::Byte:         return "byte";
        case edk::abi::SystemDataType::Short:        return "short";
        case edk::abi::SystemDataType::Int:          return "int";
        case edk::abi::SystemDataType::Int64:        return "int64";
        case edk::abi::SystemDataType::Float:        return "float";
        case edk::abi::SystemDataType::Double:       return "double";
        case edk::abi::SystemDataType::Bool:         return "bool";
        case edk::abi::SystemDataType::DateTime:     return "date";
        case edk::abi::SystemDataType::SubPtr:       return "subptr";
        case edk::abi::SystemDataType::Text:         return "text";
        case edk::abi::SystemDataType::Bin:          return "bin";
        case edk::abi::SystemDataType::All:          return "all";
        case edk::abi::SystemDataType::Statement:    return "statment";
        case edk::abi::SystemDataType::UInt16:       return "uint16";
        case edk::abi::SystemDataType::UInt32:       return "uint32";
        case edk::abi::SystemDataType::UInt64:       return "uint64";
        case edk::abi::SystemDataType::PlatformInt:  return "intptr";
        case edk::abi::SystemDataType::PlatformUInt: return "uintptr";
        default:                                     return "";
    }
}

inline bool lookup_type_names(const SdkMetadataIndex& sdk, uint32_t dt,
                              std::string& out_cn, std::string& out_en) {
    out_cn.clear();
    out_en.clear();
    if (dt == 0u) return false;
    if ((dt & edk::abi::kDataTypeSystemMask) != 0u) {
        out_cn = system_type_cn(dt);
        out_en = system_type_en(dt);
        if (!out_cn.empty()) return true;
    }
    if (const auto* t = sdk.find_type_by_id(dt)) {
        out_cn = t->name;
        out_en = t->english;
        return !out_cn.empty();
    }
    out_cn = sdk.resolve_type_name(dt);
    return !out_cn.empty();
}

inline void append_type_clause(const SdkMetadataIndex& sdk, uint32_t dt, std::string& out) {
    std::string cn, en;
    if (!lookup_type_names(sdk, dt, cn, en)) return;
    out += "类型为“";
    out += cn;
    if (!en.empty()) {
        out += "（";
        out += en;
        out += "）";
    }
    out += "”";
}

inline void append_ext_os_requirements(uint64_t ext_os_mask, std::string& out) {
    out += edk::platform::format_os_list(ext_os_mask, "、");
}

inline void append_os_requirements(uint16_t os_bits, std::string& out) {
    append_ext_os_requirements(edk::platform::from_legacy_cmd_state(os_bits), out);
}

inline const char* library_lang_text(int32_t lang) noexcept {
    switch (static_cast<edk::abi::lang>(lang)) {
        case edk::abi::lang::gbk:     return "中文(大陆)";
        case edk::abi::lang::english: return "英文";
        case edk::abi::lang::big5:    return "中文(港台)";
        case edk::abi::lang::sjis_jp: return "日文";
        case edk::abi::lang::utf8:    return "UTF-8";
        default:                      return "未知语言";
    }
}

inline std::string escape_constant_text(std::string_view value) {
    std::string out;
    bool prev_ctrl = false;
    for (size_t i = 0; i < value.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(value[i]);
        if (c >= 0x20u) {
            out.push_back(static_cast<char>(c));
            prev_ctrl = false;
            continue;
        }
        char buf[32]{};
        std::snprintf(buf, sizeof(buf), "字符（%d）", static_cast<int>(c));
        if (prev_ctrl) out.push_back('+');
        out += buf;
        prev_ctrl = true;
    }
    return out;
}

inline void append_property_pick_list(const SdkPropertyMeta& prop, std::string& out) {
    if (prop.pick_options.empty()) return;
    const auto kind = static_cast<edk::abi::PropertyKind>(prop.prop_kind);
    out += "        可供选择的属性值：\n";
    if (kind == edk::abi::PropertyKind::PickSpecInt) {
        for (size_t i = 0; i < prop.pick_options.size(); i += 2) {
            out += "        ";
            out += prop.pick_options[i];
            out += ". ";
            if (i + 1 < prop.pick_options.size()) out += prop.pick_options[i + 1];
            out += "\n";
        }
    } else {
        for (size_t i = 0; i < prop.pick_options.size(); ++i) {
            out += "        ";
            out += std::to_string(i);
            out += ". ";
            out += prop.pick_options[i];
            out += "\n";
        }
    }
}

inline void append_element_default_clause(const SdkPropertyMeta& el, std::string& out) {
    if (!edk::abi::HasFlag(static_cast<edk::abi::ElementState>(el.element_state),
                           edk::abi::ElementState::HasDefaultValue)) {
        return;
    }
    const int32_t num = el.default_value;
    switch (static_cast<edk::abi::SystemDataType>(el.value_type)) {
        case edk::abi::SystemDataType::Byte:
            out += "，初始值为“" + std::to_string(static_cast<unsigned>(num & 0xFF)) + "”";
            break;
        case edk::abi::SystemDataType::Short:
            out += "，初始值为“" + std::to_string(static_cast<int16_t>(num & 0xFFFF)) + "”";
            break;
        case edk::abi::SystemDataType::UInt16:
            out += "，初始值为“" + std::to_string(static_cast<unsigned>(num & 0xFFFFu)) + "”";
            break;
        case edk::abi::SystemDataType::UInt32:
        case edk::abi::SystemDataType::PlatformUInt:
        case edk::abi::SystemDataType::UInt64:
            out += "，初始值为“" + std::to_string(static_cast<uint32_t>(num)) + "”";
            break;
        case edk::abi::SystemDataType::Int:
        case edk::abi::SystemDataType::PlatformInt:
        case edk::abi::SystemDataType::Int64:
        case edk::abi::SystemDataType::Float:
        case edk::abi::SystemDataType::Double:
            out += "，初始值为“" + std::to_string(num) + "”";
            break;
        case edk::abi::SystemDataType::Bool:
            out += (num != 0) ? "，初始值为“真”" : "，初始值为“假”";
            break;
        case edk::abi::SystemDataType::Text:
            if (!el.default_text.empty()) out += "，初始值为“" + el.default_text + "”";
            break;
        default:
            break;
    }
}

} // namespace detail

/// 支持库根节点的说明块（对齐原版 e.exe / MFC BuildLibraryHint）
inline std::string format_lib_root_hint(const SdkLibraryInfo& info,
                                        int32_t type_count,
                                        int32_t cmd_count,
                                        int32_t const_count) {
    std::string out = "    支持库名称及版本：";
    out += info.name.empty() ? info.file_stem : info.name;
    if (info.major_ver > 0 || info.minor_ver > 0) {
        out += " （" + std::to_string(info.major_ver) + "." + std::to_string(info.minor_ver) + "版）";
    }
    out += "\n    所支持语言：";
    out += detail::library_lang_text(info.language);
    out += "\n";

    if (!info.explain.empty()) {
        out += "    " + info.explain + "\n";
    }

    out += "    ";
    out += ((info.state & 1u) != 0u || info.slot == 0u) ? "本库为易语言系统的基本库之一" : "本库为一般支持库";
    if (info.req_sys_major > 0) {
        out += "，需要易系统" + std::to_string(info.req_sys_major) + "." +
               std::to_string(info.req_sys_minor) + "版本的支持";
    }
    if (type_count > 0) out += "，提供了" + std::to_string(type_count) + "种库定义数据类型";
    if (cmd_count > 0) out += "，提供了" + std::to_string(cmd_count) + "种命令";
    if (const_count > 0) out += "，提供了" + std::to_string(const_count) + "个库定义常量";
    out += "。\n";

    out += "    操作系统需求： ";
    detail::append_ext_os_requirements(library_ext_os_mask(info), out);
    out += "\n";

    if (!info.guid.empty()) {
        out += "    数字签名 (GUID)： " + info.guid + "\n";
    }
    if (!info.file_path.empty()) {
        out += "    支持库文件名： " + info.file_path + "\n";
    }

    if (!info.author.empty() || !info.address.empty() || !info.email.empty()) {
        out += "\n----- 支持库的作者信息 -----\n";
        const std::pair<const char*, const std::string&> fields[] = {
            {"作者姓名：", info.author},
            {"邮政编码：", info.zip_code},
            {"通信地址：", info.address},
            {"电话号码：", info.phone},
            {"QQ号码：",   info.qq_fax},
            {"电子信箱：", info.email},
            {"主页地址：", info.homepage},
            {"其它信息：", info.other},
        };
        for (const auto& [lbl, val] : fields) {
            if (!val.empty()) {
                out += lbl;
                out += val;
                out.push_back('\n');
            }
        }
    }
    return out;
}

/// 命令 / 对象成员方法完整说明块（对齐原版 e.exe / MFC BuildCommandHint）
inline std::string format_lib_command_hint(const SdkCommandMeta& cmd,
                                           const SdkMetadataIndex& sdk,
                                           std::string_view owner_type_name = {}) {
    const auto* li = sdk.find_library_info(cmd.library_slot);
    const std::string lib_name = (li && !li->name.empty())
        ? li->name
        : (cmd.library_slot == 0u ? "系统核心支持库" : ("支持库槽" + std::to_string(cmd.library_slot)));

    const bool is_member = (cmd.category == -1) || !owner_type_name.empty();
    std::string cat_or_owner;
    if (is_member) {
        if (!owner_type_name.empty()) {
            cat_or_owner = std::string(owner_type_name);
        } else {
            for (const auto& t : sdk.types()) {
                if (t.library_slot != cmd.library_slot) continue;
                for (uint32_t mid : t.method_cmd_ids) {
                    if (mid == cmd.command_id) { cat_or_owner = t.name; break; }
                }
                if (!cat_or_owner.empty()) break;
            }
        }
    } else if (li && cmd.category > 0 && static_cast<size_t>(cmd.category) <= li->categories.size()) {
        cat_or_owner = strip_lib_category_prefix(li->categories[static_cast<size_t>(cmd.category - 1)]);
    }

    std::string out = "    调用格式： ";
    std::string ret_cn, ret_en;
    if (cmd.return_type != 0u && detail::lookup_type_names(sdk, cmd.return_type, ret_cn, ret_en)) {
        out += "〈" + ret_cn + "〉";
    } else {
        out += "〈无返回值〉";
    }
    out += " ";
    if (is_member) out += "对象．";
    out += cmd.name + " （";

    for (size_t i = 0; i < cmd.args.size(); ++i) {
        const auto& arg = cmd.args[i];
        const auto astate = static_cast<edk::abi::ArgState>(arg.state);
        const bool opt = edk::abi::HasFlag(astate, edk::abi::ArgState::DefaultValueEmpty) ||
                         edk::abi::HasFlag(astate, edk::abi::ArgState::HasDefaultValue);
        if (opt) out += "［";
        std::string acn, aen;
        if (detail::lookup_type_names(sdk, arg.type, acn, aen) && !acn.empty()) out += acn;
        if (edk::abi::HasFlag(astate, edk::abi::ArgState::ReceiveVar))             out += "变量";
        else if (edk::abi::HasFlag(astate, edk::abi::ArgState::ReceiveVarArray))   out += "变量数组";
        else if (edk::abi::HasFlag(astate, edk::abi::ArgState::ReceiveVarOrArray)) out += "变量/变量数组";
        else if (edk::abi::HasFlag(astate, edk::abi::ArgState::ReceiveArrayData))  out += "数组";
        else if (edk::abi::HasFlag(astate, edk::abi::ArgState::ReceiveAllType))    out += "数组/非数组";
        out += " ";
        out += arg.name.empty() ? ("参数" + std::to_string(i + 1)) : arg.name;
        if (opt) out += "］";
        if (i + 1 < cmd.args.size()) out += "，";
    }
    const auto cstate = static_cast<edk::abi::CommandState>(cmd.state);
    if (edk::abi::HasFlag(cstate, edk::abi::CommandState::AllowAppendNewArg)) {
        if (!cmd.args.empty()) out += "，";
        out += "... ";
    }
    out += "） - " + lib_name;
    if (!cat_or_owner.empty()) out += "->" + cat_or_owner;
    out += "\n";

    if (!cmd.english.empty()) {
        out += "    英文名称：" + cmd.english + "\n";
    }
    if (edk::abi::HasFlag(cstate, edk::abi::CommandState::Hidden)) {
        out += "    本命令已经被隐藏。\n";
    }
    if (edk::abi::HasFlag(cstate, edk::abi::CommandState::Error)) {
        out += "    注意：本命令在其现行所在的支持库中不被支持！\n";
    }
    if (edk::abi::HasFlag(cstate, edk::abi::CommandState::DisabledInRelease)) {
        out += "    本命令仅在易程序的调试版本中被执行，在发布版本中将被直接跳过。\n";
    }

    out += "    ";
    if (!cmd.explain.empty()) {
        out += cmd.explain;
        if (!detail::ends_with_sentence_punct(out)) out += "。";
    }
    if (cmd.user_level == static_cast<int16_t>(edk::abi::level::simple)) {
        out += is_member ? "本命令为初级对象成员命令。" : "本命令为初级命令。";
    } else if (cmd.user_level == static_cast<int16_t>(edk::abi::level::secondary)) {
        out += is_member ? "本命令为中级对象成员命令。" : "本命令为中级命令。";
    } else {
        out += is_member ? "本命令为高级对象成员命令。" : "本命令为高级命令。";
    }
    if ((cmd.state & 3u) != 0u) {
        out += "必须与其它命令配合使用此命令。";
    }
    if (edk::abi::HasFlag(cstate, edk::abi::CommandState::AllowAppendNewArg)) {
        out += "命令参数表中最后一个参数可以被重复添加。";
    }
    out += "\n";

    for (size_t i = 0; i < cmd.args.size(); ++i) {
        const auto& arg = cmd.args[i];
        const auto astate = static_cast<edk::abi::ArgState>(arg.state);
        out += "    参数<" + std::to_string(i + 1) + ">的名称为“" +
               (arg.name.empty() ? ("参数" + std::to_string(i + 1)) : arg.name) + "”，";
        detail::append_type_clause(sdk, arg.type, out);
        if (edk::abi::HasFlag(astate, edk::abi::ArgState::HasDefaultValue) ||
            edk::abi::HasFlag(astate, edk::abi::ArgState::DefaultValueEmpty)) {
            out += "，可以被省略";
        }
        if (edk::abi::HasFlag(astate, edk::abi::ArgState::ReceiveVarArray)) {
            out += "，提供参数数据时只能提供变量数组";
        } else if (edk::abi::HasFlag(astate, edk::abi::ArgState::ReceiveVarOrArray)) {
            out += "，提供参数数据时只能提供变量及变量数组";
        } else if (edk::abi::HasFlag(astate, edk::abi::ArgState::ReceiveVar)) {
            out += "，提供参数数据时只能提供变量";
        }
        if (edk::abi::HasFlag(astate, edk::abi::ArgState::ReceiveAllType)) {
            out += "，提供参数数据时可以同时提供数组或非数组数据";
        } else if (edk::abi::HasFlag(astate, edk::abi::ArgState::ReceiveArrayData)) {
            out += "，提供参数数据时只能提供数组数据";
        }
        if (!detail::ends_with_sentence_punct(out)) out += "。";
        if (!arg.explain.empty()) {
            out += arg.explain;
            if (!detail::ends_with_sentence_punct(out)) out += "。";
        }
        out += "\n";
    }

    out += "\n    操作系统需求： ";
    if (cmd.explicit_os_mask) {
        out += (cmd.ext_os_mask != 0ull) ? edk::platform::format_os_list(cmd.ext_os_mask, "、") : std::string("无");
    } else {
        detail::append_os_requirements(cmd.state, out);
    }
    out += "\n";
    return out;
}

/// 单个成员属性 / 结构成员 / 枚举常量值的说明块（对齐原版 e.exe / MFC BuildMemberHint）
inline std::string format_lib_property_hint(const SdkTypeMeta& owner,
                                            const SdkPropertyMeta& prop,
                                            const SdkMetadataIndex& sdk) {
    std::string out;
    if (!prop.is_element) {
        out = "    成员属性“" + prop.name + "”所在数据类型为“" + owner.name + "”";
        if (!prop.english.empty() && prop.english != prop.name) out += "，英文名称为“" + prop.english + "”";
        std::string clause;
        detail::append_type_clause(sdk, prop.value_type, clause);
        if (!clause.empty()) out += "，" + clause + "。";
        const auto pstate = static_cast<edk::abi::PropertyState>(prop.prop_state);
        if (edk::abi::HasFlag(pstate, edk::abi::PropertyState::CannotInit)) {
            out += "\n    本属性在设计时不可用，在运行时可读可写。";
        } else if (edk::abi::HasFlag(pstate, edk::abi::PropertyState::ReadOnly)) {
            out += "\n    本属性只可读。";
        }
        if (!prop.explain.empty()) {
            out += "\n    " + prop.explain;
            if (!detail::ends_with_sentence_punct(out)) out += "。";
        }
        if (!prop.pick_options.empty()) {
            out += "\n";
            detail::append_property_pick_list(prop, out);
        }
    } else {
        out = "    ";
        if (owner.is_enum) {
            out += "枚举常量值“" + prop.name + "”所处集合数据类型为“" + owner.name + "”";
        } else {
            out += "成员“" + prop.name + "”所在数据类型为“" + owner.name + "”";
        }
        if (!prop.english.empty()) out += "，英文名称为“" + prop.english + "”";
        if (!owner.is_enum && !prop.array_spec.empty()) {
            out += "，数组维数定义为：" + prop.array_spec;
        }
        std::string clause;
        detail::append_type_clause(sdk, prop.value_type, clause);
        if (!clause.empty()) out += "，" + clause;
        if (owner.is_enum) {
            out += "，值为" + std::to_string(prop.default_value);
        } else {
            detail::append_element_default_clause(prop, out);
        }
        out += "。";
        if (!prop.explain.empty()) {
            out += "\n    " + prop.explain;
            if (!detail::ends_with_sentence_punct(out)) out += "。";
        }
    }
    if (!out.empty() && out.back() != '\n') out.push_back('\n');
    return out;
}

/// 单个组件事件的说明块（对齐原版 e.exe / MFC BuildMemberHint::Event）
inline std::string format_lib_event_hint(const SdkTypeMeta& /*owner*/,
                                         const SdkEventMeta& ev,
                                         const SdkMetadataIndex& sdk) {
    std::string out = "    事件名称：" + ev.name;
    if (!ev.explain.empty()) {
        out += "\n    " + ev.explain;
        if (!detail::ends_with_sentence_punct(out)) out += "。";
    }
    out += "\n    此事件的用户处理子程序";
    if (ev.return_type == 0u) {
        out += "不需要返回数据。";
    } else {
        std::string cn, en;
        if (detail::lookup_type_names(sdk, ev.return_type, cn, en)) {
            out += "所需返回数据的类型为“" + cn;
            if (!en.empty()) out += "（" + en + "）";
            out += "”。";
        }
    }
    for (size_t i = 0; i < ev.args.size(); ++i) {
        const auto& a = ev.args[i];
        out += "\n    事件参数<" + std::to_string(i + 1) + ">的名称为“" + a.name + "”，";
        detail::append_type_clause(sdk, a.type, out);
        if (a.by_ref) out += "，传址";
        out += "。";
        if (!a.explain.empty()) {
            out += a.explain;
            if (!detail::ends_with_sentence_punct(out)) out += "。";
        }
    }
    out.push_back('\n');
    return out;
}

/// 数据类型的完整说明块（对齐原版 e.exe / MFC BuildDataTypeHint）
inline std::string format_lib_datatype_hint(const SdkTypeMeta& dt,
                                            const SdkMetadataIndex& sdk) {
    std::string out = "    数据类型名称：" + dt.name;
    if (!dt.english.empty()) out += "    英文名称：" + dt.english;
    out += "\n    ";

    const auto dstate = static_cast<edk::abi::DataTypeState>(dt.state);
    if (edk::abi::HasFlag(dstate, edk::abi::DataTypeState::Hidden)) {
        out += "注意：本数据类型已经被隐藏。";
    }
    if (edk::abi::HasFlag(dstate, edk::abi::DataTypeState::Error)) {
        out += "注意：本数据类型在其现行所在的支持库中不被支持！";
    }
    if (dt.is_window_unit) {
        if (edk::abi::HasFlag(dstate, edk::abi::DataTypeState::Container)) {
            out += "本数据类型为容器窗口组件型";
        } else if (edk::abi::HasFlag(dstate, edk::abi::DataTypeState::FunctionProvider)) {
            out += "本数据类型为功能窗口组件型";
        } else {
            out += "本数据类型为窗口组件型";
        }
        if (edk::abi::HasFlag(dstate, edk::abi::DataTypeState::CannotGetFocus)) {
            out += "，不能接受输入焦点";
        }
    } else if (dt.is_enum) {
        out += "本数据类型为枚举常量集合类型";
    } else {
        out += "本数据类型为普通类型";
    }

    size_t prop_cnt = 0;
    size_t elem_cnt = 0;
    for (const auto& p : dt.properties) {
        if (p.is_element) ++elem_cnt;
        else ++prop_cnt;
    }
    bool has_part = false;
    auto add_count = [&](size_t n, const char* unit) {
        if (n == 0) return;
        out += has_part ? "， " : "，共包含 ";
        out += std::to_string(n) + " 个" + unit;
        has_part = true;
    };
    add_count(dt.method_cmd_ids.size(), "成员命令");
    add_count(prop_cnt, "成员属性");
    add_count(elem_cnt, dt.is_enum ? "枚举常量值" : "子成员");
    add_count(dt.events.size(), dt.is_window_unit ? "组件事件" : "对象事件");
    out += "。\n    操作系统需求： ";
    if (dt.explicit_os_mask) {
        out += (dt.ext_os_mask != 0ull) ? edk::platform::format_os_list(dt.ext_os_mask, "、") : std::string("无");
    } else {
        detail::append_os_requirements(static_cast<uint16_t>(dt.state >> 16), out);
    }
    out += "\n";

    if (!dt.explain.empty()) {
        out += "    " + dt.explain;
        if (!detail::ends_with_sentence_punct(out)) out += "。";
        out += "\n";
    }

    // 成员属性列表
    size_t prop_idx = 0;
    for (const auto& p : dt.properties) {
        if (p.is_element) continue;
        ++prop_idx;
        out += "    成员属性<" + std::to_string(prop_idx) + ">的中文名称为“" + p.name + "”，";
        if (!p.english.empty() && p.english != p.name) out += "英文名称为“" + p.english + "”，";
        detail::append_type_clause(sdk, p.value_type, out);
        out += "。\n";
        const auto pstate = static_cast<edk::abi::PropertyState>(p.prop_state);
        if (edk::abi::HasFlag(pstate, edk::abi::PropertyState::CannotInit)) {
            out += "    本属性在设计时不可用，在运行时可读可写。\n";
        } else if (edk::abi::HasFlag(pstate, edk::abi::PropertyState::ReadOnly)) {
            out += "    本属性只可读。\n";
        }
        if (!p.explain.empty()) {
            out += "    " + p.explain;
            if (!detail::ends_with_sentence_punct(out)) out += "。";
            out += "\n";
        }
        detail::append_property_pick_list(p, out);
    }

    // 结构成员 / 枚举常量值列表
    size_t el_idx = 0;
    for (const auto& el : dt.properties) {
        if (!el.is_element) continue;
        ++el_idx;
        out += dt.is_enum ? ("    枚举常量值<" + std::to_string(el_idx) + ">的中文名称为“" + el.name + "”，")
                          : ("    成员<" + std::to_string(el_idx) + ">的中文名称为“" + el.name + "”，");
        if (!el.english.empty()) out += "英文名称为“" + el.english + "”，";
        if (!dt.is_enum && !el.array_spec.empty()) out += "数组维数定义为：" + el.array_spec + "，";
        detail::append_type_clause(sdk, el.value_type, out);
        if (dt.is_enum) out += "，值为" + std::to_string(el.default_value);
        else detail::append_element_default_clause(el, out);
        out += "。\n";
        if (!el.explain.empty()) {
            out += "    " + el.explain;
            if (!detail::ends_with_sentence_punct(out)) out += "。";
            out += "\n";
        }
    }

    // 组件事件列表
    if (dt.is_window_unit || !dt.events.empty()) {
        out += "\n    组件事件列表：\n";
        for (size_t i = 0; i < dt.events.size(); ++i) {
            out += "事件 " + std::to_string(i + 1) + " ：\n";
            out += format_lib_event_hint(dt, dt.events[i], sdk);
        }
    }
    return out;
}

/// 库常量的完整说明块（对齐原版 e.exe / MFC BuildConstantHint）
inline std::string format_lib_constant_hint(const SdkConstMeta& c) {
    std::string out = "    名称：" + c.name;
    if (!c.english.empty()) out += "    英文名称：" + c.english;
    out += "\n";
    if (!c.explain.empty()) {
        out += "    " + c.explain;
        if (!detail::ends_with_sentence_punct(out)) out += "。";
        out += "\n";
    }
    out += "    类型：";
    switch (static_cast<edk::abi::ConstType>(c.const_type)) {
        case edk::abi::ConstType::Num: {
            char vbuf[64]{};
            std::snprintf(vbuf, sizeof(vbuf), "%g", c.num_value);
            out += "数值型    值：";
            out += vbuf;
            break;
        }
        case edk::abi::ConstType::Bool:
            out += "逻辑型    值：";
            out += (c.num_value != 0.0) ? "真" : "假";
            break;
        case edk::abi::ConstType::Text:
            out += "文本型    值：“";
            out += detail::escape_constant_text(c.text_value);
            out += "”";
            break;
        default:
            out += "未知";
            break;
    }
    out += "\n";
    return out;
}

} // namespace easycore_ide::core
