#include "libview_core.hpp"
#include "fne_sandbox_client.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace libview {

namespace {

std::string read_file_text(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return {};
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::string format_double_clean(double v) {
    if (!std::isfinite(v)) return "0";
    const double rounded = std::round(v);
    if (std::fabs(v - rounded) < 1e-12 && std::fabs(rounded) < 9e15) {
        return std::to_string(static_cast<std::int64_t>(rounded));
    }
    char buf[64]{};
    std::snprintf(buf, sizeof(buf), "%.12g", v);
    return buf;
}

bool has_ext_ci(const std::filesystem::path& p, std::string_view ext) {
    return edk::pkg::iequals_ascii(edk::pkg::path_to_utf8(p.extension()), ext);
}

} // namespace

// Human-Readable Chinese ABI Decoders

std::string clean_category_name(std::string_view raw) {
    // Legacy EPL categories often carry a 4-digit icon prefix like "0000网络通讯".
    if (raw.size() >= 4 &&
        std::isdigit(static_cast<unsigned char>(raw[0])) &&
        std::isdigit(static_cast<unsigned char>(raw[1])) &&
        std::isdigit(static_cast<unsigned char>(raw[2])) &&
        std::isdigit(static_cast<unsigned char>(raw[3]))) {
        raw.remove_prefix(4);
    }
    while (!raw.empty() && (raw.front() == ' ' || raw.front() == '\t')) raw.remove_prefix(1);
    return std::string(raw);
}

std::string decode_language_name(std::int32_t lang_id) {
    switch (static_cast<edk::abi::lang>(lang_id)) {
        case edk::abi::lang::gbk:     return "GBK (简体中文)";
        case edk::abi::lang::english: return "English (ASCII)";
        case edk::abi::lang::big5:    return "Big5 (繁体中文)";
        case edk::abi::lang::sjis_jp: return "Shift-JIS (日文)";
        case edk::abi::lang::utf8:    return "UTF-8 (现代编码)";
        default:                      return "编码 #" + std::to_string(lang_id);
    }
}

std::string decode_data_type_name(edk::abi::data_type_t dt,
                                  const easy_libmeta::LibraryMeta* self_lib) {
    using SDT = edk::abi::SystemDataType;
    if (dt == 0u) return "无返回值";
    switch (static_cast<SDT>(dt)) {
        case SDT::All:          return "通用型";
        case SDT::Byte:         return "字节型";
        case SDT::Short:        return "短整数型";
        case SDT::Int:          return "整数型";
        case SDT::Int64:        return "长整数型";
        case SDT::Float:        return "小数型";
        case SDT::Double:       return "双精度小数型";
        case SDT::UInt32:       return "正整数型";
        case SDT::UInt64:       return "长正整数型";
        case SDT::UInt16:       return "短正整数型";
        case SDT::PlatformInt:  return "平台整数型";
        case SDT::PlatformUInt: return "平台正整数型";
        case SDT::Bool:         return "逻辑型";
        case SDT::DateTime:     return "日期时间型";
        case SDT::Text:         return "文本型";
        case SDT::Bin:          return "字节集";
        case SDT::SubPtr:       return "子程序指针";
        case SDT::Statement:    return "语句块";
        default: break;
    }

    const auto kind = edk::abi::GetDataTypeKind(dt);
    if (kind == edk::abi::DataTypeKind::Library) {
        const std::uint32_t lib_idx = (dt >> 16) & 0x3FFFu;
        const std::uint32_t type_id = dt & 0xFFFFu;
        if (lib_idx == 0u && self_lib && type_id >= 1u &&
            type_id <= self_lib->types.size()) {
            const auto& tm = self_lib->types[type_id - 1u];
            if (!tm.name.empty()) return tm.name;
        }
        if (lib_idx == 0u) {
            return "本库类型#" + std::to_string(type_id);
        }
        return "外部库#" + std::to_string(lib_idx) + ".类型#" + std::to_string(type_id);
    }
    if (kind == edk::abi::DataTypeKind::User) {
        return "用户类型#" + std::to_string(dt & 0xFFFFu);
    }
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "0x%08X", static_cast<unsigned>(dt));
    return buf;
}

std::string decode_property_kind_name(std::int16_t kind) {
    using PK = edk::abi::PropertyKind;
    switch (static_cast<PK>(kind)) {
        case PK::PickSpecInt:  return "特殊选择整数";
        case PK::Int:          return "整数";
        case PK::Double:       return "双精度小数";
        case PK::Bool:         return "逻辑";
        case PK::DateTime:     return "日期时间";
        case PK::Text:         return "文本";
        case PK::PickInt:      return "备选整数";
        case PK::PickText:     return "备选文本";
        case PK::EditPickText: return "可编辑备选文本";
        case PK::Pic:          return "图片";
        case PK::Icon:         return "图标";
        case PK::Cursor:       return "鼠标指针";
        case PK::Music:        return "音乐";
        case PK::Font:         return "字体";
        case PK::Color:        return "颜色";
        case PK::ColorTrans:   return "颜色(含透明)";
        case PK::FileName:     return "文件名";
        case PK::ColorBack:    return "背景色";
        case PK::DataSource:   return "数据源";
        case PK::DataProvider: return "数据提供者";
        case PK::DataColumn:   return "数据列";
        case PK::QueryText:    return "连接文本";
        case PK::QuerySql:     return "SQL 查询";
        case PK::ImageList:    return "图片组";
        case PK::Customize:    return "定制数据";
        default:               return "属性类型#" + std::to_string(kind);
    }
}

std::string decode_user_level_name(std::int16_t lvl) {
    switch (static_cast<edk::abi::level>(lvl)) {
        case edk::abi::level::simple:    return "初级";
        case edk::abi::level::secondary: return "中级";
        case edk::abi::level::high:      return "高级";
        default:                         return "级别 " + std::to_string(lvl);
    }
}

std::string decode_const_type_name(edk::abi::ConstType kind) {
    switch (kind) {
        case edk::abi::ConstType::Num:  return "数值";
        case edk::abi::ConstType::Bool: return "逻辑";
        case edk::abi::ConstType::Text: return "文本";
        case edk::abi::ConstType::Null:
        default:                        return "空";
    }
}

std::string format_const_value(const easy_libmeta::ConstantMeta& c) {
    switch (c.kind) {
        case edk::abi::ConstType::Num:  return format_double_clean(c.num_value);
        case edk::abi::ConstType::Bool: return c.bool_value ? "真 (true)" : "假 (false)";
        case edk::abi::ConstType::Text: return "\"" + c.text_value + "\"";
        case edk::abi::ConstType::Null:
        default:                        return "(空)";
    }
}

std::string format_typed_default(const easy_libmeta::TypedDefault& d) {
    switch (d.kind) {
        case easy_libmeta::TypedDefault::Kind::Int:  return std::to_string(d.int_value);
        case easy_libmeta::TypedDefault::Kind::Bool: return d.bool_value ? "真" : "假";
        case easy_libmeta::TypedDefault::Kind::Text: return "\"" + d.text_value + "\"";
        default: return {};
    }
}

std::string format_byte_size(std::uint64_t bytes) {
    char buf[48]{};
    if (bytes < 1024ull) {
        std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
    } else if (bytes < 1024ull * 1024ull) {
        std::snprintf(buf, sizeof(buf), "%.1f KB", static_cast<double>(bytes) / 1024.0);
    } else {
        std::snprintf(buf, sizeof(buf), "%.2f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    }
    return buf;
}

std::vector<std::string> decode_lib_state_tags(std::uint32_t state) {
    using LS = edk::abi::LibState;
    std::vector<std::string> out;
    if (edk::abi::HasFlag(state, LS::FuncNoRunCode))    out.emplace_back("纯编译期/无运行代码");
    if (edk::abi::HasFlag(state, LS::NoEditInfo))       out.emplace_back("无静态编辑信息");
    if (edk::abi::HasFlag(state, LS::IsDbLib))          out.emplace_back("数据库支持库");
    if (edk::abi::HasFlag(state, LS::HasSuperTemplate)) out.emplace_back("含超级模板");
    if (edk::abi::HasFlag(state, LS::LibInfo2))         out.emplace_back("LibInfo2");
    if (edk::abi::HasFlag(state, LS::IdePlugin))        out.emplace_back("IDE 插件库");
    return out;
}

std::vector<std::string> decode_cmd_state_tags(std::uint16_t state) {
    using CS = edk::abi::CommandState;
    std::vector<std::string> out;
    if (edk::abi::HasFlag(state, CS::Async))             out.emplace_back("异步");
    if (edk::abi::HasFlag(state, CS::Fallible))          out.emplace_back("可错误");
    if (edk::abi::HasFlag(state, CS::ReturnArray))       out.emplace_back("返回数组");
    if (edk::abi::HasFlag(state, CS::AllowAppendNewArg)) out.emplace_back("变参");
    if (edk::abi::HasFlag(state, CS::ObjectConstruct))   out.emplace_back("构造");
    if (edk::abi::HasFlag(state, CS::ObjectCopy))        out.emplace_back("复制构造");
    if (edk::abi::HasFlag(state, CS::ObjectFree))        out.emplace_back("析构");
    if (edk::abi::HasFlag(state, CS::Hidden))            out.emplace_back("隐藏");
    if (edk::abi::HasFlag(state, CS::DisabledInRelease)) out.emplace_back("仅调试版");
    if (edk::abi::HasFlag(state, CS::Error))             out.emplace_back("废弃/错误");
    return out;
}

std::vector<std::string> decode_arg_state_tags(std::uint32_t state) {
    using AS = edk::abi::ArgState;
    std::vector<std::string> out;
    if (edk::abi::HasFlag(state, AS::DefaultValueEmpty)) out.emplace_back("可空");
    if (edk::abi::HasFlag(state, AS::HasDefaultValue))   out.emplace_back("有默认值");
    if (edk::abi::HasFlag(state, AS::ReceiveVar))        out.emplace_back("传址/变量");
    if (edk::abi::HasFlag(state, AS::ReceiveVarArray))   out.emplace_back("变量数组");
    if (edk::abi::HasFlag(state, AS::ReceiveVarOrArray)) out.emplace_back("变量或数组");
    if (edk::abi::HasFlag(state, AS::ReceiveArrayData))  out.emplace_back("接收数组");
    if (edk::abi::HasFlag(state, AS::ReceiveAllType))    out.emplace_back("任意类型");
    if (edk::abi::HasFlag(state, AS::ReceiveVarOrOther)) out.emplace_back("参考传值");
    return out;
}

std::vector<std::string> decode_type_state_tags(std::uint32_t state) {
    using DTS = edk::abi::DataTypeState;
    std::vector<std::string> out;
    if (edk::abi::HasFlag(state, DTS::UniversalUnit))        out.emplace_back("跨平台万能组件");
    if (edk::abi::HasFlag(state, DTS::WindowUnit))           out.emplace_back("Win32 窗口组件");
    if (edk::abi::HasFlag(state, DTS::Container))            out.emplace_back("容器");
    if (edk::abi::HasFlag(state, DTS::Enum))                 out.emplace_back("枚举");
    if (edk::abi::HasFlag(state, DTS::TabUnit))              out.emplace_back("选择夹组件");
    if (edk::abi::HasFlag(state, DTS::FunctionProvider))     out.emplace_back("功能组件");
    if (edk::abi::HasFlag(state, DTS::MsgFilterControl))     out.emplace_back("消息过滤");
    if (edk::abi::HasFlag(state, DTS::CannotGetFocus))       out.emplace_back("不可获焦");
    if (edk::abi::HasFlag(state, DTS::HasPropertyConverter)) out.emplace_back("属性转换器");
    if (edk::abi::HasFlag(state, DTS::Hidden))               out.emplace_back("隐藏");
    return out;
}

std::vector<std::string> decode_prop_state_tags(std::uint16_t state) {
    using PS = edk::abi::PropertyState;
    std::vector<std::string> out;
    if (edk::abi::HasFlag(state, PS::ReadOnly))   out.emplace_back("只读");
    if (edk::abi::HasFlag(state, PS::CannotInit)) out.emplace_back("不可初始设置");
    if (edk::abi::HasFlag(state, PS::GroupLine))  out.emplace_back("分组线");
    if (edk::abi::HasFlag(state, PS::HasIndent))  out.emplace_back("缩进");
    if (edk::abi::HasFlag(state, PS::Hidden))     out.emplace_back("隐藏");
    return out;
}

std::vector<std::string> decode_event_state_tags(std::uint32_t state) {
    using ES = edk::abi::EventState;
    std::vector<std::string> out;
    if (edk::abi::HasFlag(state, ES::Version2))   out.emplace_back("v2 事件");
    else                                          out.emplace_back("v1 事件");
    if (edk::abi::HasFlag(state, ES::KeyEvent))   out.emplace_back("按键事件");
    if (edk::abi::HasFlag(state, ES::ReturnInt))  out.emplace_back("返回整数");
    if (edk::abi::HasFlag(state, ES::ReturnBool)) out.emplace_back("返回逻辑");
    if (edk::abi::HasFlag(state, ES::Hidden))     out.emplace_back("隐藏");
    return out;
}

std::vector<std::string> decode_attr_target_tags(std::uint32_t mask) {
    using T = edk::attrs::TargetMask;
    std::vector<std::string> out;
    if (edk::attrs::HasTarget(mask, T::Assembly))    out.emplace_back("程序集");
    if (edk::attrs::HasTarget(mask, T::Class))       out.emplace_back("类模块");
    if (edk::attrs::HasTarget(mask, T::Handler))     out.emplace_back("子程序");
    if (edk::attrs::HasTarget(mask, T::Param))       out.emplace_back("参数");
    if (edk::attrs::HasTarget(mask, T::Local))       out.emplace_back("局部变量");
    if (edk::attrs::HasTarget(mask, T::AssemblyVar)) out.emplace_back("成员变量");
    if (edk::attrs::HasTarget(mask, T::Global))      out.emplace_back("全局变量");
    if (edk::attrs::HasTarget(mask, T::DataType))    out.emplace_back("数据类型");
    if (edk::attrs::HasTarget(mask, T::Member))      out.emplace_back("结构成员");
    if (edk::attrs::HasTarget(mask, T::DllCommand))  out.emplace_back("DLL 命令");
    if (edk::attrs::HasTarget(mask, T::DllParam))    out.emplace_back("DLL 参数");
    return out;
}

std::string decode_attr_value_kind(std::uint8_t value_kind) {
    using VK = edk::attrs::ValueKind;
    switch (static_cast<VK>(value_kind)) {
        case VK::None:      return "无参标记 (Flag)";
        case VK::Bool:      return "逻辑 (Bool)";
        case VK::String:    return "文本 (String)";
        case VK::Int:       return "整数 (Int)";
        case VK::Enum:      return "枚举 (Enum)";
        case VK::RoutePath: return "路由路径 (Route)";
        case VK::Range:     return "范围区间 (Range)";
        default:            return "类型#" + std::to_string(value_kind);
    }
}

std::string decode_type_primary_kind(const easy_libmeta::TypeMeta& t) {
    using DTS = edk::abi::DataTypeState;
    if (edk::abi::HasFlag(t.state, DTS::UniversalUnit)) return "万能组件";
    if (edk::abi::HasFlag(t.state, DTS::WindowUnit))    return "窗口组件";
    if (edk::abi::HasFlag(t.state, DTS::Enum))          return "枚举";
    if (edk::abi::HasFlag(t.state, DTS::Container))     return "容器组件";
    if (!t.properties.empty() || !t.events.empty())     return "组件";
    return "复合类型";
}

std::string format_command_signature(const easy_libmeta::LibraryMeta& lib,
                                     const easy_libmeta::CommandMeta& cmd,
                                     std::string_view arch) {
    edk::abi::data_type_t ret_dt = cmd.return_type;
    std::vector<edk::abi::data_type_t> arg_dts;
    arg_dts.reserve(cmd.args.size());
    for (const auto& a : cmd.args) arg_dts.push_back(a.type);

    if (!arch.empty()) {
        if (auto resolved = easy_libmeta::resolved_command_signature(lib, cmd.index, arch)) {
            ret_dt = resolved->return_type;
            if (resolved->arg_types.size() == arg_dts.size()) {
                arg_dts = resolved->arg_types;
            }
        }
    }

    std::string out;
    if (edk::abi::HasFlag(cmd.state, edk::abi::CommandState::Async)) out += "[异步] ";
    if (edk::abi::HasFlag(cmd.state, edk::abi::CommandState::Fallible)) out += "[可错误] ";

    std::string ret = decode_data_type_name(ret_dt, &lib);
    if (edk::abi::HasFlag(cmd.state, edk::abi::CommandState::ReturnArray)) ret += "[]";
    out += ret + " " + cmd.name + " (";

    for (std::size_t i = 0; i < cmd.args.size(); ++i) {
        if (i > 0) out += ", ";
        const auto& a = cmd.args[i];
        const bool optional = edk::abi::HasFlag(a.state, edk::abi::ArgState::DefaultValueEmpty) ||
                              edk::abi::HasFlag(a.state, edk::abi::ArgState::HasDefaultValue);
        const bool by_ref = edk::abi::HasFlag(a.state, edk::abi::ArgState::ReceiveVar) ||
                            edk::abi::HasFlag(a.state, edk::abi::ArgState::ReceiveVarArray) ||
                            edk::abi::HasFlag(a.state, edk::abi::ArgState::ReceiveVarOrArray);
        const bool is_arr = edk::abi::HasFlag(a.state, edk::abi::ArgState::ReceiveArrayData) ||
                            edk::abi::HasFlag(a.state, edk::abi::ArgState::ReceiveVarArray);
        if (optional) out += "[";
        if (by_ref) out += "参考 ";
        out += decode_data_type_name(arg_dts[i], &lib);
        if (is_arr) out += "[]";
        if (!a.name.empty()) {
            out += " ";
            out += a.name;
        }
        if (a.default_value) {
            out += " = ";
            out += format_typed_default(*a.default_value);
        }
        if (optional) out += "]";
    }
    if (edk::abi::HasFlag(cmd.state, edk::abi::CommandState::AllowAppendNewArg)) {
        if (!cmd.args.empty()) out += ", ";
        out += "...";
    }
    out += ")";
    return out;
}

ArchDiffInfo inspect_command_arch_diff(const easy_libmeta::LibraryMeta& lib,
                                       std::int32_t cmd_index,
                                       std::string_view arch) {
    ArchDiffInfo diff{};
    diff.arch_name = std::string(arch);
    if (cmd_index < 0 || static_cast<std::size_t>(cmd_index) >= lib.commands.size()) return diff;
    const auto& cmd = lib.commands[static_cast<std::size_t>(cmd_index)];
    auto resolved = easy_libmeta::resolved_command_signature(lib, cmd_index, arch);
    if (!resolved) return diff;

    if (resolved->return_type != cmd.return_type) {
        diff.has_diff = true;
        diff.ret_changed = true;
        diff.x86_ret = decode_data_type_name(cmd.return_type, &lib);
        diff.x64_ret = decode_data_type_name(resolved->return_type, &lib);
    }
    const std::size_t n = std::min(cmd.args.size(), resolved->arg_types.size());
    for (std::size_t i = 0; i < n; ++i) {
        if (resolved->arg_types[i] != cmd.args[i].type) {
            diff.has_diff = true;
            diff.arg_diffs.push_back({
                static_cast<int>(i),
                {decode_data_type_name(cmd.args[i].type, &lib),
                 decode_data_type_name(resolved->arg_types[i], &lib)},
            });
        }
    }
    return diff;
}

std::string format_load_source_label(LoadSource src) {
    switch (src) {
        case LoadSource::OfflineMetaJson: return "离线清单 · lib.meta.json";
        case LoadSource::SandboxProbe32:  return "x86 隔离沙盒实测";
        case LoadSource::SandboxProbe64:  return "x64 隔离沙盒实测";
        default:                          return "未加载";
    }
}

// Workspace Discovery & Package Scanning

std::filesystem::path discover_libs_root(const std::filesystem::path& exe_dir) {
    namespace fs = std::filesystem;
    std::vector<fs::path> candidates;
    if (!exe_dir.empty()) {
        candidates.push_back(exe_dir / "libs");
        candidates.push_back(exe_dir.parent_path() / "libs");
        candidates.push_back(exe_dir.parent_path() / "bin" / "libs");
        candidates.push_back(exe_dir.parent_path().parent_path() / "bin" / "libs");
        candidates.push_back(exe_dir.parent_path().parent_path().parent_path() / "bin" / "libs");
    }
    std::error_code ec;
    const fs::path cwd = fs::current_path(ec);
    if (!ec) {
        candidates.push_back(cwd / "bin" / "libs");
        candidates.push_back(cwd / "libs");
    }
    for (const auto& c : candidates) {
        if (edk::pkg::is_package_libs_root(c)) {
            std::error_code cec;
            return fs::weakly_canonical(c, cec);
        }
    }
    return {};
}

PackageScan scan_package_directory(const std::filesystem::path& package_dir) {
    namespace fs = std::filesystem;
    PackageScan scan{};
    scan.package_dir = package_dir;
    if (package_dir.empty()) return scan;

    std::error_code ec;
    const fs::path meta_p = package_dir / edk::pkg::utf8_to_path(edk::pkg::kMetaFileName);
    if (fs::is_regular_file(meta_p, ec) && !ec) {
        scan.has_meta_json = true;
        scan.meta_json_path = meta_p;
        scan.meta_json_bytes = fs::file_size(meta_p, ec);
    }

    const fs::path android_dir = package_dir / edk::pkg::utf8_to_path(edk::pkg::kAndroidDirName);
    const fs::path android_manifest = android_dir / "manifest.json";
    if (fs::is_regular_file(android_manifest, ec) && !ec) {
        scan.has_android_bundle = true;
        scan.android_manifest_path = android_manifest;
    }

    struct TargetSpec {
        const char* id;
        const char* display;
        const char* short_tag;
    };
    static constexpr TargetSpec kTargets[] = {
        {"win32",             "Windows x86",     "Win32"},
        {"win64",             "Windows x64",     "Win64"},
        {"linux-x64-glibc",   "Linux x64",       "Linux"},
        {"android-arm64-v8a", "Android ARM64",   "ARM64"},
        {"android-x86_64",    "Android x86_64",  "And64"},
        {"harmony-arm64",     "HarmonyOS ARM64", "OHOS"},
        {"ios-arm64",         "iOS ARM64",       "iOS"},
    };

    const fs::path native_dir = package_dir / edk::pkg::utf8_to_path(edk::pkg::kNativeDirName);
    for (const auto& ts : kTargets) {
        TargetArtifacts ta{};
        ta.target_id = ts.id;
        ta.display_name = ts.display;
        ta.short_tag = ts.short_tag;
        ta.dir_path = native_dir / ts.id;

        std::error_code dec;
        if (fs::is_directory(ta.dir_path, dec) && !dec) {
            for (const auto& entry : fs::directory_iterator(ta.dir_path, dec)) {
                if (dec) break;
                std::error_code fec;
                if (!entry.is_regular_file(fec) || fec) continue;
                ArtifactFile af{};
                af.full_path = entry.path();
                af.filename = edk::pkg::path_to_utf8(entry.path().filename());
                af.bytes = entry.file_size(fec);
                if (has_ext_ci(af.full_path, ".fne") || has_ext_ci(af.full_path, ".fnl")) {
                    af.is_fne = true;
                    af.pe_bitness = inspect_pe_file(af.full_path).bitness;
                }
                ta.files.push_back(std::move(af));
            }
            std::sort(ta.files.begin(), ta.files.end(),
                      [](const ArtifactFile& a, const ArtifactFile& b) {
                          return a.filename < b.filename;
                      });
            ta.present = !ta.files.empty();
        }
        scan.targets.push_back(std::move(ta));
    }
    return scan;
}

std::filesystem::path infer_package_dir_from_path(const std::filesystem::path& file_path) {
    namespace fs = std::filesystem;
    if (file_path.empty()) return {};
    std::error_code ec;
    fs::path cur = fs::is_directory(file_path, ec) ? file_path : file_path.parent_path();
    for (int depth = 0; depth < 4 && !cur.empty(); ++depth) {
        const fs::path meta_p = cur / edk::pkg::utf8_to_path(edk::pkg::kMetaFileName);
        const fs::path native_p = cur / edk::pkg::utf8_to_path(edk::pkg::kNativeDirName);
        if ((fs::is_regular_file(meta_p, ec) && !ec) ||
            (fs::is_directory(native_p, ec) && !ec)) {
            return cur;
        }
        if (cur == cur.parent_path()) break;
        cur = cur.parent_path();
    }
    return {};
}

std::vector<SidebarEntry> scan_installed_libraries(const std::filesystem::path& libs_root) {
    namespace fs = std::filesystem;
    std::vector<SidebarEntry> entries;
    if (libs_root.empty()) return entries;
    std::error_code ec;
    if (!fs::is_directory(libs_root, ec) || ec) return entries;

    for (const auto& dir_ent : fs::directory_iterator(libs_root, ec)) {
        if (ec) break;
        std::error_code dec;
        if (!dir_ent.is_directory(dec) || dec) continue;
        const fs::path pkg = dir_ent.path();
        SidebarEntry item{};
        item.package_dir = pkg;
        item.stem = edk::pkg::path_to_utf8(pkg.filename());
        item.display_name = item.stem;

        const fs::path meta_p = pkg / edk::pkg::utf8_to_path(edk::pkg::kMetaFileName);
        if (fs::is_regular_file(meta_p, dec) && !dec) {
            item.meta_path = meta_p;
            easy_libmeta::LibraryMeta m;
            if (easy_libmeta::load_library_meta_file(meta_p, m, nullptr)) {
                if (!m.name.empty()) item.display_name = m.name;
                item.guid = m.guid;
                item.version_str = "v" + std::to_string(m.version.major) + "." +
                                   std::to_string(m.version.minor);
                item.cmd_count = static_cast<int>(m.commands.size());
                item.type_count = static_cast<int>(m.types.size());
                item.const_count = static_cast<int>(m.constants.size());
                item.os_mask = easy_libmeta::resolve_library_os(m);
                item.has_ide_contributes = !m.ide_contributes.empty();
                item.has_attr_schemas = !m.attr_schemas.empty();
            }
        }

        const fs::path native = pkg / "native";
        item.fne32_path = edk::pkg::probe_fne_in_flat_dir(native / "win32", item.stem);
        item.fne64_path = edk::pkg::probe_fne_in_flat_dir(native / "win64", item.stem);
        item.has_win32 = !item.fne32_path.empty() || (fs::is_directory(native / "win32", dec) && !dec);
        item.has_win64 = !item.fne64_path.empty() || (fs::is_directory(native / "win64", dec) && !dec);
        item.has_linux = fs::is_directory(native / "linux-x64-glibc", dec) && !dec;
        item.has_android = (fs::is_directory(native / "android-arm64-v8a", dec) && !dec) ||
                           (fs::is_regular_file(pkg / "android" / "manifest.json", dec) && !dec);

        if (!item.meta_path.empty() || !item.fne32_path.empty() || !item.fne64_path.empty()) {
            entries.push_back(std::move(item));
        }
    }

    // Prioritize core & popular libraries cleanly, then alphabetical by stem.
    std::sort(entries.begin(), entries.end(), [](const SidebarEntry& a, const SidebarEntry& b) {
        auto rank = [](const SidebarEntry& e) -> int {
            if (edk::pkg::iequals_ascii(e.stem, "krnln")) return 0;
            if (edk::pkg::iequals_ascii(e.stem, "ert")) return 1;
            if (edk::pkg::iequals_ascii(e.stem, "internet")) return 2;
            if (edk::pkg::iequals_ascii(e.stem, "spec")) return 3;
            if (edk::pkg::iequals_ascii(e.stem, "dp1")) return 4;
            return 10;
        };
        const int ra = rank(a), rb = rank(b);
        if (ra != rb) return ra < rb;
        return edk::pkg::lower_ascii(a.stem) < edk::pkg::lower_ascii(b.stem);
    });
    return entries;
}

// Unified Loader & Metrics

void compute_library_metrics(LoadedLibrary& out) {
    out.os_mask = easy_libmeta::resolve_library_os(out.meta);
    out.platform_count = 0;
    for (edk::platform::ExtOs os : {
             edk::platform::ExtOs::Windows,
             edk::platform::ExtOs::Linux,
             edk::platform::ExtOs::Unix,
             edk::platform::ExtOs::Android,
             edk::platform::ExtOs::HarmonyOS,
             edk::platform::ExtOs::iOS,
             edk::platform::ExtOs::macOS}) {
        if (edk::platform::HasOs(out.os_mask, os)) ++out.platform_count;
    }

    out.ui_unit_count = 0;
    out.universal_unit_count = 0;
    out.enum_type_count = 0;
    for (const auto& t : out.meta.types) {
        if (edk::abi::HasFlag(t.state, edk::abi::DataTypeState::UniversalUnit)) {
            ++out.universal_unit_count;
        } else if (edk::abi::HasFlag(t.state, edk::abi::DataTypeState::WindowUnit)) {
            ++out.ui_unit_count;
        }
        if (edk::abi::HasFlag(t.state, edk::abi::DataTypeState::Enum)) {
            ++out.enum_type_count;
        }
    }

    out.async_cmd_count = 0;
    out.fallible_cmd_count = 0;
    out.visible_cmd_count = 0;
    for (const auto& c : out.meta.commands) {
        if (edk::abi::HasFlag(c.state, edk::abi::CommandState::Async)) ++out.async_cmd_count;
        if (edk::abi::HasFlag(c.state, edk::abi::CommandState::Fallible)) ++out.fallible_cmd_count;
        if (!edk::abi::HasFlag(c.state, edk::abi::CommandState::Hidden)) ++out.visible_cmd_count;
    }

    out.arch_diff_cmd_count = 0;
    out.arch_diff_type_count = 0;
    if (auto it = out.meta.arch_overrides.find("x64"); it != out.meta.arch_overrides.end()) {
        out.arch_diff_cmd_count = static_cast<int>(it->second.commands.size());
        out.arch_diff_type_count = static_cast<int>(it->second.types.size());
    }
}

bool load_library_target(const std::filesystem::path& target_path,
                         const LoadOptions& opts,
                         LoadedLibrary& out,
                         std::string& out_error) {
    namespace fs = std::filesystem;
    const auto t0 = std::chrono::steady_clock::now();
    out = LoadedLibrary{};
    out_error.clear();

    if (target_path.empty()) {
        out_error = "目标路径为空";
        return false;
    }
    std::error_code ec;
    const fs::path norm = fs::weakly_canonical(target_path, ec);
    const fs::path actual = ec ? target_path : norm;
    out.opened_path = actual;

    if (!fs::exists(actual, ec) || ec) {
        out_error = "找不到目标文件或目录: " + edk::pkg::path_to_utf8(actual);
        return false;
    }

    const fs::path pkg_dir = infer_package_dir_from_path(actual);
    if (!pkg_dir.empty()) {
        out.package = scan_package_directory(pkg_dir);
    }

    auto populate_binary_deps = [&]() {
        out.binary_deps.clear();
        std::vector<fs::path> seen;
        auto try_add = [&](const fs::path& p, const std::string& label) {
            std::error_code dec;
            const fs::path cp = fs::weakly_canonical(p, dec);
            const fs::path key = dec ? p : cp;
            for (const auto& s : seen) {
                if (s == key) return;
            }
            if (!fs::is_regular_file(key, dec) || dec) return;
            const std::string ext = edk::pkg::lower_ascii(edk::pkg::path_to_utf8(key.extension()));
            if (ext != ".fne" && ext != ".fnl" && ext != ".dll" && ext != ".so") return;
            BinaryDepsInfo info = inspect_binary_dependencies(key, label);
            if (info.ok) {
                seen.push_back(key);
                out.binary_deps.push_back(std::move(info));
            }
        };

        if (!out.probed_fne_path.empty()) {
            try_add(out.probed_fne_path, edk::pkg::path_to_utf8(out.probed_fne_path.filename()));
        }
        for (const auto& t : out.package.targets) {
            for (const auto& f : t.files) {
                try_add(f.full_path, t.short_tag + " · " + f.filename);
            }
        }
    };

    auto finish_ok = [&]() -> bool {
        populate_binary_deps();
        compute_library_metrics(out);
        const auto t1 = std::chrono::steady_clock::now();
        out.load_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
        return true;
    };

    // Case 1: Package directory (`libs/<name>/`)
    if (fs::is_directory(actual, ec) && !ec) {
        out.package = scan_package_directory(actual);
        if (!opts.force_sandbox_probe && out.package.has_meta_json) {
            std::string perr;
            if (!easy_libmeta::load_library_meta_file(out.package.meta_json_path, out.meta, &perr)) {
                out_error = "解析 lib.meta.json 失败: " + perr;
                return false;
            }
            out.raw_json = read_file_text(out.package.meta_json_path);
            out.file_bytes = out.package.meta_json_bytes;
            out.source = LoadSource::OfflineMetaJson;
            return finish_ok();
        }
        // Fallback: probe win64 or win32 .fne inside package dir
        fs::path fne;
        for (const auto& t : out.package.targets) {
            if (t.target_id == "win64" || t.target_id == "win32") {
                for (const auto& f : t.files) {
                    if (f.is_fne) { fne = f.full_path; break; }
                }
            }
            if (!fne.empty()) break;
        }
        if (fne.empty()) {
            out_error = "该目录既无 lib.meta.json 也无可探测的 .fne 支持库文件";
            return false;
        }
        LoadOptions sub = opts;
        sub.force_sandbox_probe = true;
        return load_library_target(fne, sub, out, out_error);
    }

    // Case 2: Offline JSON file (`lib.meta.json` / `*.meta.json` / `*.json`)
    if (has_ext_ci(actual, ".json")) {
        std::string perr;
        if (!easy_libmeta::load_library_meta_file(actual, out.meta, &perr)) {
            out_error = "解析 EDK v2 元数据失败: " + perr;
            return false;
        }
        out.raw_json = read_file_text(actual);
        out.file_bytes = fs::file_size(actual, ec);
        out.source = LoadSource::OfflineMetaJson;
        return finish_ok();
    }

    // Case 3: Native binary `.fne` / `.fnl` -> ALWAYS inspect PE + SHA-256 + run isolated sandbox probe!
    if (has_ext_ci(actual, ".fne") || has_ext_ci(actual, ".fnl")) {
        const PeProbeInfo pe = inspect_pe_file(actual);
        out.probed_fne_path = actual;
        out.pe_bitness = pe.bitness;
        out.file_bytes = pe.bytes;
        out.sha256_hex = compute_file_sha256_hex(actual);

        const SandboxProbeResult pr = probe_fne_in_sandbox(
            actual, opts.exe_dir, /*pretty_json=*/true, opts.sandbox_timeout_ms);
        if (!pr.ok) {
            // If sandbox failed AND sibling lib.meta.json exists (and not forced), report error clearly.
            out_error = pr.error;
            return false;
        }

        std::string perr;
        if (!easy_libmeta::parse_library_meta_json(pr.meta_json, out.meta, &perr)) {
            out_error = "沙盒返回的元数据解析失败: " + perr;
            return false;
        }
        out.raw_json = pr.meta_json;
        out.sandbox_isolated = pr.sandbox_isolated;
        out.source = (pr.bitness == 32u) ? LoadSource::SandboxProbe32 : LoadSource::SandboxProbe64;

        // If this .fne sits inside a canonical package with lib.meta.json, enrich arch_overrides & ideContributes!
        if (out.package.has_meta_json) {
            easy_libmeta::LibraryMeta offline;
            if (easy_libmeta::load_library_meta_file(out.package.meta_json_path, offline, nullptr)) {
                if (out.meta.arch_overrides.empty() && !offline.arch_overrides.empty()) {
                    out.meta.arch_overrides = std::move(offline.arch_overrides);
                }
                if (out.meta.ide_contributes.empty() && !offline.ide_contributes.empty()) {
                    out.meta.ide_contributes = std::move(offline.ide_contributes);
                }
            }
        }
        return finish_ok();
    }

    out_error = "不支持的文件类型（支持 .fne / .fnl / lib.meta.json 或支持库包目录）";
    return false;
}

// CLI Dump Formatter

std::string format_cli_dump(const LoadedLibrary& lib) {
    std::ostringstream ss;
    ss << "==========================================================\n";
    ss << "EasyLibView Support Library Report\n";
    ss << "==========================================================\n";
    ss << "Name       : " << lib.meta.name << " (" << lib.meta.file_stem << ")\n";
    ss << "Version    : v" << lib.meta.version.major << "." << lib.meta.version.minor
       << "." << lib.meta.version.build << " (FormatVer=" << lib.meta.format_version << ")\n";
    ss << "GUID       : " << lib.meta.guid << "\n";
    ss << "Encoding   : " << decode_language_name(lib.meta.language) << "\n";
    ss << "Source     : " << format_load_source_label(lib.source);
    if (lib.pe_bitness != 0) ss << " [PE " << lib.pe_bitness << "-bit]";
    if (lib.sandbox_isolated) ss << " [JobObject Isolated]";
    ss << "\n";
    ss << "Platforms  : " << edk::platform::format_os_list(lib.os_mask, " / ") << "\n";
    ss << "Counts     : commands=" << lib.meta.commands.size()
       << ", types=" << lib.meta.types.size()
       << ", constants=" << lib.meta.constants.size()
       << ", attrs=" << lib.meta.attr_schemas.size()
       << ", x64_cmd_diffs=" << lib.arch_diff_cmd_count
       << ", ide_inserts=" << lib.meta.ide_contributes.insert_items.size() << "\n";
    if (!lib.sha256_hex.empty()) {
        ss << "SHA-256    : " << lib.sha256_hex << "\n";
    }
    if (!lib.package.targets.empty()) {
        ss << "Package    : ";
        bool first = true;
        for (const auto& t : lib.package.targets) {
            if (!t.present) continue;
            if (!first) ss << ", ";
            first = false;
            ss << t.target_id << "(" << t.files.size() << ")";
        }
        ss << "\n";
    }
    if (!lib.meta.commands.empty()) {
        ss << "Sample Cmd : " << format_command_signature(lib.meta, lib.meta.commands.front()) << "\n";
    }
    return ss.str();
}

} // namespace libview
