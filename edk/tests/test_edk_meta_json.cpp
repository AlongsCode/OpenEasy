// edk::meta::export_library_meta_json 导出与解析回归测试
#include <edk/meta_json.hpp>
#include <edk.hpp>

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace abi  = edk::abi;
namespace plat = edk::platform;
namespace meta = edk::meta;

namespace {

// 最小 RFC 8259 JSON DOM 解析器，用于校验导出的元数据结构
struct JsonVal {
    using Array  = std::vector<JsonVal>;
    using Object = std::map<std::string, JsonVal>;
    std::variant<std::nullptr_t, bool, std::int64_t, double, std::string, Array, Object> data = nullptr;

    bool is_null() const { return std::holds_alternative<std::nullptr_t>(data); }
    bool as_bool() const { return std::get<bool>(data); }
    std::int64_t as_i64() const { return std::get<std::int64_t>(data); }
    std::uint64_t as_u64() const { return static_cast<std::uint64_t>(std::get<std::int64_t>(data)); }
    double as_num() const {
        return std::holds_alternative<std::int64_t>(data)
                   ? static_cast<double>(std::get<std::int64_t>(data))
                   : std::get<double>(data);
    }
    const std::string& as_str() const { return std::get<std::string>(data); }
    const Array& as_arr() const { return std::get<Array>(data); }
    const Object& as_obj() const { return std::get<Object>(data); }
    bool has(const std::string& k) const {
        return std::holds_alternative<Object>(data) && as_obj().contains(k);
    }
    const JsonVal& at(const std::string& k) const { return as_obj().at(k); }
    const JsonVal& at(std::size_t i) const { return as_arr().at(i); }
};

struct JsonParser {
    std::string_view s;
    std::size_t p = 0;

    void ws() { while (p < s.size() && (s[p] == ' ' || s[p] == '\t' || s[p] == '\r' || s[p] == '\n')) ++p; }
    char peek() const { return p < s.size() ? s[p] : '\0'; }

    std::string parse_string() {
        assert(peek() == '"');
        ++p;
        std::string out;
        while (p < s.size()) {
            char c = s[p++];
            if (c == '"') return out;
            if (c != '\\') { out.push_back(c); continue; }
            assert(p < s.size());
            switch (char e = s[p++]) {
                case '"': case '\\': case '/': out.push_back(e); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    assert(p + 4 <= s.size());
                    unsigned code = 0;
                    for (int i = 0; i < 4; ++i) {
                        char h = s[p++];
                        code = (code << 4) | (h <= '9' ? h - '0' : (h | 32) - 'a' + 10);
                    }
                    assert(code < 0x80u);
                    out.push_back(static_cast<char>(code));
                    break;
                }
                default: assert(false);
            }
        }
        assert(false);
        return out;
    }

    JsonVal parse_number() {
        const std::size_t start = p;
        bool is_fp = false;
        if (peek() == '-') ++p;
        while (p < s.size() && s[p] >= '0' && s[p] <= '9') ++p;
        if (peek() == '.') { is_fp = true; ++p; while (p < s.size() && s[p] >= '0' && s[p] <= '9') ++p; }
        if (peek() == 'e' || peek() == 'E') {
            is_fp = true; ++p;
            if (peek() == '+' || peek() == '-') ++p;
            while (p < s.size() && s[p] >= '0' && s[p] <= '9') ++p;
        }
        const std::string_view tok = s.substr(start, p - start);
        JsonVal v;
        if (!is_fp) {
            std::int64_t iv = 0;
            auto [ptr, ec] = std::from_chars(tok.data(), tok.data() + tok.size(), iv);
            if (ec == std::errc{} && ptr == tok.data() + tok.size()) { v.data = iv; return v; }
        }
        double dv = 0.0;
        auto [ptr, ec] = std::from_chars(tok.data(), tok.data() + tok.size(), dv);
        assert(ec == std::errc{} && ptr == tok.data() + tok.size());
        v.data = dv;
        return v;
    }

    JsonVal parse_value() {
        ws();
        JsonVal v;
        const char c = peek();
        if (c == '{') {
            ++p; ws();
            JsonVal::Object obj;
            if (peek() == '}') { ++p; v.data = std::move(obj); return v; }
            while (true) {
                ws(); std::string k = parse_string();
                ws(); assert(peek() == ':'); ++p;
                obj.emplace(std::move(k), parse_value());
                ws();
                if (peek() == '}') { ++p; break; }
                assert(peek() == ','); ++p;
            }
            v.data = std::move(obj);
            return v;
        }
        if (c == '[') {
            ++p; ws();
            JsonVal::Array arr;
            if (peek() == ']') { ++p; v.data = std::move(arr); return v; }
            while (true) {
                arr.push_back(parse_value());
                ws();
                if (peek() == ']') { ++p; break; }
                assert(peek() == ','); ++p;
            }
            v.data = std::move(arr);
            return v;
        }
        if (c == '"') { v.data = parse_string(); return v; }
        if (s.substr(p, 4) == "true")  { p += 4; v.data = true; return v; }
        if (s.substr(p, 5) == "false") { p += 5; v.data = false; return v; }
        if (s.substr(p, 4) == "null")  { p += 4; v.data = nullptr; return v; }
        return parse_number();
    }
};

JsonVal parse_json_strict(std::string_view text) {
    assert(meta::is_valid_json(text));
    JsonParser parser{text, 0};
    JsonVal root = parser.parse_value();
    parser.ws();
    assert(parser.p == text.size());
    return root;
}

static const char* const kNotifyCmdSyms[3] = {"demo_fnAlpha", "demo_fnRetired", "demo_fnMethod"};
static const char kStaticDepLibs[] = "ws2_32.lib\0bcrypt.lib\0";

static const edk::attrs::attr_schema_item kAttrItems[2] = {
    {"路由", "route", "网络服务", "绑定 HTTP 路由路径", "/api/health", nullptr,
     edk::attrs::Raw(edk::attrs::TargetMask::Handler),
     static_cast<std::uint8_t>(edk::attrs::ValueKind::RoutePath),
     static_cast<std::uint8_t>(edk::attrs::Origin::LibraryExtension),
     edk::attrs::Raw(edk::attrs::SchemaFlags::Repeatable | edk::attrs::SchemaFlags::Required)},
    {"方法", "http_method", "网络服务", "限定 HTTP 方法", "GET", "GET|POST|PUT|DELETE",
     edk::attrs::Raw(edk::attrs::TargetMask::Handler | edk::attrs::TargetMask::Class),
     static_cast<std::uint8_t>(edk::attrs::ValueKind::Enum),
     static_cast<std::uint8_t>(edk::attrs::Origin::LibraryExtension),
     edk::attrs::Raw(edk::attrs::SchemaFlags::None)},
};
static const edk::attrs::attr_schema_table kAttrTable = {
    edk::attrs::kAttrSchemaAbiVersion, static_cast<std::uint32_t>(sizeof(edk::attrs::attr_schema_table)),
    "演示扩展", 2u, kAttrItems,
};

static const plat::platform_override kPlatOverrides[2] = {
    {static_cast<std::uint32_t>(plat::EntryKind::Command), 1u,
     static_cast<std::uint32_t>(plat::OverrideMode::Exclude), 0u, plat::Raw(plat::ExtOs::HarmonyOS)},
    {static_cast<std::uint32_t>(plat::EntryKind::DataType), 2u,
     static_cast<std::uint32_t>(plat::OverrideMode::Replace), 0u, plat::Raw(plat::ExtOs::Windows)},
};
static const plat::platform_support_table kPlatTable = plat::make_table(
    plat::ExtOs::HarmonyOS | plat::ExtOs::macOS, plat::ExtOs::HarmonyOS, plat::ExtOs::HarmonyOS,
    plat::TableFlags::DefaultsRequireLegacyAndroid, kPlatOverrides, 2u);

static int g_cmd_names_query_count = 0;

static abi::notify_ret_t EDK_WINAPI mock_notify(abi::NotifyLib msg, abi::notify_param_t, abi::notify_param_t) {
    switch (msg) {
        case abi::NotifyLib::GetCmdFuncNames:      ++g_cmd_names_query_count; return abi::NotifyPtr(kNotifyCmdSyms);
        case abi::NotifyLib::GetNotifyLibFuncName: return abi::NotifyPtr("demo_ProcessNotifyLib");
        case abi::NotifyLib::GetDependentLibs:     return abi::NotifyPtr(kStaticDepLibs);
        case abi::NotifyLib::NasGetAttrSchema:     return abi::NotifyPtr(&kAttrTable);
        case abi::NotifyLib::NasGetPlatformTable:  return abi::NotifyPtr(&kPlatTable);
        default:                                   return abi::nr_err;
    }
}

static abi::notify_ret_t EDK_WINAPI bad_notify(abi::NotifyLib msg, abi::notify_param_t, abi::notify_param_t) {
    static const edk::attrs::attr_schema_table kBadAttr{99u, 0u, nullptr, 1u, nullptr};
    static const plat::platform_support_table kBadPlat{99u, 0u, 0ull, 0ull, 0ull, 5u, 0u, nullptr};
    switch (msg) {
        case abi::NotifyLib::NasGetAttrSchema:    return abi::NotifyPtr(&kBadAttr);
        case abi::NotifyLib::NasGetPlatformTable: return abi::NotifyPtr(&kBadPlat);
        case abi::NotifyLib::GetCmdFuncNames:     return 1u; // 非法小整数哨兵，必须忽略
        default:                                  return abi::nr_err;
    }
}

static abi::pfn_interface_t EDK_WINAPI dummy_get_interface(abi::InterfaceId) { return nullptr; }

static void test_full_library_export() {
    static const char kDefaultText[] = "默认\"文本\"\n第二行";
    const abi::arg_info cmd0_args[4] = {
        {"必需参数", "整数入参", 0, 0, abi::sdt_int, 0, abi::ArgState::None},
        {"重试次数", "默认整数", 1, 1, abi::sdt_int, 42, abi::ArgState::HasDefaultValue},
        {"启用缓存", "默认逻辑", 0, 0, abi::sdt_bool, 1, abi::ArgState::HasDefaultValue},
        {"标签文本", "默认文本", 0, 0, abi::sdt_text,
         reinterpret_cast<std::intptr_t>(kDefaultText), abi::ArgState::HasDefaultValue},
    };
    const abi::cmd_info cmds[3] = {
        {"测试命令", "TestCmd", "说明\t\"带引号\"\\斜杠\x01", 1,
         abi::cmd_os(abi::OsFlag::Windows | abi::OsFlag::Linux), abi::sdt_text, 0u, abi::level::simple, 2, 1, 4, cmd0_args},
        {"_retired_slot", "_retired_slot", "", 1,
         abi::cmd_os(abi::OsFlag::Windows) | abi::CommandState::Hidden | abi::CommandState::Error,
         abi::sdt_null, 0u, abi::level::simple, 0, 0, 0, nullptr},
        {"核心方法", "CoreMethod", "带语法键的方法", -1,
         abi::cmd_os(abi::OsFlag::All) | abi::CommandState::Async | abi::CommandState::Fallible,
         abi::sdt_int, 7u, abi::level::high, 4, 2, 0, nullptr},
    };

    const std::int32_t type0_methods[1] = {2};
    const abi::lib_data_type_element type0_elems[2] = {
        edk::object_handle_element,
        {abi::sdt_int, nullptr, "隐藏字段", "hidden_field", "内部保留", abi::ElementState::Hidden, 0},
    };

    const abi::byte_t ary_dyn[5] = {1u, 0, 0, 0, 0};
    const abi::byte_t ary_2d[9]  = {2u, 3, 0, 0, 0, 4, 0, 0, 0};
    static const char kElemDefText[] = "宋体";
    const abi::lib_data_type_element type1_elems[4] = {
        {abi::sdt_int, ary_dyn, "动态列表", "dyn_list", "", abi::ElementState::None, 0},
        {abi::sdt_double, ary_2d, "矩阵", "matrix", "3x4", abi::ElementState::None, 0},
        {abi::sdt_int, nullptr, "字号", "font_size", "", abi::ElementState::HasDefaultValue, 9},
        {abi::sdt_text, nullptr, "字体名", "font_name", "", abi::ElementState::HasDefaultValue,
         reinterpret_cast<std::intptr_t>(kElemDefText)},
    };

    // FileName(1016) 属性需完整保留 4 段，包括前导空串
    static const char kPickIntStr[]    = "左对齐\0居中\0右对齐\0";
    static const char kFileNameFull[]  = "请选择影像：\0影像 (*.avi)|*.avi\0avi\0" "0";
    static const char kFileNameSparse[] = "\0\0cfg\0" "1";
    const abi::unit_property type2_props[4] = {
        {"对齐方式", "align", "文本对齐", abi::PropertyKind::PickInt, abi::PropertyState::OsWindows, kPickIntStr},
        {"影像文件", "video", "完整4项文件名", abi::PropertyKind::FileName, abi::PropertyState::OsWindows, kFileNameFull},
        {"导出配置", "cfg_file", "含空前导项", abi::PropertyKind::FileName, abi::PropertyState::OsWindows, kFileNameSparse},
        {"隐藏属性", "hidden_prop", "", abi::PropertyKind::Int,
         abi::PropertyState::OsWindows | abi::PropertyState::Hidden, nullptr},
    };
    const abi::event_arg_info2 v2_ev0_args[2] = {
        {"消息文本", "UTF-8 内容", abi::EventArgState::None, abi::sdt_text},
        {"是否拦截", "可修改", abi::EventArgState::ByRef, abi::sdt_bool},
    };
    const abi::event_info2 type2_events[2] = {
        {"收到消息", "v2 事件0", abi::EventState::Version2 | abi::EventState::OsWindows, 2, v2_ev0_args, abi::sdt_int},
        {"隐藏v2事件", "必须保留", abi::EventState::Version2 | abi::EventState::Hidden, 0, nullptr, abi::sdt_bool},
    };

    // 2 个旧版 v1 事件（未置 Version2 位），用于检验步长按 event_info 解码
    const abi::event_arg_info v1_ev0_args[2] = {
        {"横坐标", "整数参数", abi::EventArgState::None},
        {"功能键", "逻辑传址", abi::EventArgState::Bool | abi::EventArgState::ByRef},
    };
    const abi::event_info type3_events_v1[2] = {
        {"被单击", "v1 事件0", abi::EventState::OsWindows | abi::EventState::ReturnBool, 2, v1_ev0_args},
        {"按键按下", "v1 事件1", abi::EventState::OsWindows | abi::EventState::KeyEvent | abi::EventState::ReturnInt, 0, nullptr},
    };

    const abi::lib_data_type_info types[5] = {
        {"演示对象", "DemoObj", "", 1, type0_methods, abi::DataTypeState(abi::os_win | abi::os_linux),
         0u, 0, nullptr, 0, nullptr, nullptr, 2, type0_elems},
        {"矩阵记录", "MatrixRec", "", 0, nullptr, abi::DataTypeState(abi::os_all),
         0u, 0, nullptr, 0, nullptr, nullptr, 4, type1_elems},
        {"演示控件", "DemoWidget", "", 0, nullptr, abi::DataTypeState(abi::os_win) | abi::DataTypeState::WindowUnit,
         101u, 2, type2_events, 4, type2_props, &dummy_get_interface, 0, nullptr},
        {"旧版控件", "LegacyWidget", "", 0, nullptr, abi::DataTypeState(abi::os_win) | abi::DataTypeState::WindowUnit,
         102u, 2, reinterpret_cast<const abi::event_info2*>(type3_events_v1), 0, nullptr, nullptr, 0, nullptr},
        {"_retired_type", "_retired_type", "", 0, nullptr,
         abi::DataTypeState::Hidden | abi::DataTypeState::Error | abi::DataTypeState::NoElementTable,
         0u, 0, nullptr, 0, nullptr, nullptr, 2, type0_elems},
    };

    const double nan_val = std::numeric_limits<double>::quiet_NaN();
    const double pi_val = 3.141592653589793;
    const abi::lib_const_info consts[7] = {
        {"空常量", "K_NULL", "", 1, abi::ConstType::Null, nullptr, 0.0},
        {"圆周率", "K_PI", "", 1, abi::ConstType::Num, nullptr, pi_val},
        {"负零", "K_NEG_ZERO", "", 1, abi::ConstType::Num, nullptr, -0.0},
        {"非数", "K_NAN", "", 1, abi::ConstType::Num, nullptr, nan_val},
        {"开启", "K_TRUE", "", 1, abi::ConstType::Bool, nullptr, 1.0},
        {"关闭", "K_FALSE", "", 1, abi::ConstType::Bool, nullptr, 0.0},
        {"问候", "K_HELLO", "", 2, abi::ConstType::Text, "你好\t\"EDK v2\"", 0.0},
    };

    static const char kCats[] = "0000基础命令\0" "0001网络服务\0";
    static const char kDepFiles[] = "helper.dll\0data.pak\0";

    abi::lib_info lib{};
    lib.m_dwLibFormatVer = abi::lib_format_ver;
    lib.m_szGuid = "a1b2c3d4e5f60718293a4b5c6d7e8f90";
    lib.m_nMajorVersion = 2; lib.m_nMinorVersion = 3; lib.m_nBuildNumber = 45;
    lib.m_szName = "演示支持库";
    lib.m_nLanguage = abi::lang::utf8;
    lib.m_dwState = static_cast<abi::LibState>(abi::os_win | abi::os_linux | abi::os_android);
    lib.m_nDataTypeCount = 5; lib.m_pDataType = types;
    lib.m_nCategoryCount = 2; lib.m_szzCategory = kCats;
    lib.m_nCmdCount = 3;      lib.m_pBeginCmdInfo = cmds;
    lib.m_pfnNotify = &mock_notify;
    lib.m_nLibConstCount = 7; lib.m_pLibConst = consts;
    lib.m_szzDependFiles = kDepFiles;

    // 1. 全量导出（notify 查询符号、1040/1055 表、ideContributes 透传）
    g_cmd_names_query_count = 0;
    const std::string contrib_raw =
        R"({"commands":[{"id":"demo.run","title":"运行演示"}],"views":{"sidebar":[{"id":"demo.tree"}]}})";
    meta::ExportMetaOptions opts{};
    opts.file_stem = "demo_v2";
    opts.ide_contributes_raw_json = contrib_raw;
    opts.pretty = true;

    const std::string json_pretty = meta::export_library_meta_json(lib, opts);
    assert(g_cmd_names_query_count == 1 && json_pretty.find(contrib_raw) != std::string::npos);

    const JsonVal root = parse_json_strict(json_pretty);
    assert(root.at("schema_version").as_u64() == 2u);
    assert(root.at("categories").as_arr().size() == 2u && root.at("categories").at(1).as_str() == "0001网络服务");
    assert(root.at("depend_files").at(1).as_str() == "data.pak");
    assert(root.at("static_link").at("notify_symbol").as_str() == "demo_ProcessNotifyLib");
    assert(root.at("static_link").at("dependent_libs").at(1).as_str() == "bcrypt.lib");

    // 平台表（1055）与注解表（1040）
    const auto& pt = root.at("platform_table");
    assert(pt.at("lib_os").as_u64() == plat::Raw(plat::ExtOs::HarmonyOS | plat::ExtOs::macOS));
    assert(pt.at("overrides").as_arr().size() == 2u && pt.at("overrides").at(0).at("mode").as_u64() == 1u);
    const auto& attrs = root.at("attr_schemas").as_arr();
    assert(attrs.size() == 2u && attrs[0].at("namespace").as_str() == "演示扩展");
    assert(attrs[1].at("enum_options").as_str() == "GET|POST|PUT|DELETE");

    // 稠密命令槽位（含转义、各类型默认值、墓碑槽、syntax_key）
    const auto& jcmds = root.at("commands").as_arr();
    assert(jcmds.size() == 3u && jcmds[0].at("symbol").as_str() == "demo_fnAlpha");
    assert(jcmds[0].at("explain").as_str() == std::string("说明\t\"带引号\"\\斜杠\x01"));
    assert(jcmds[0].at("args").at(0).at("default").is_null());
    assert(jcmds[0].at("args").at(1).at("default").at("value").as_i64() == 42);
    assert(jcmds[0].at("args").at(2).at("default").at("value").as_bool() == true);
    assert(jcmds[0].at("args").at(3).at("default").at("value").as_str() == kDefaultText);
    assert(jcmds[1].at("name").as_str() == "_retired_slot");
    assert(jcmds[2].at("category").as_i64() == -1 && jcmds[2].at("syntax_key").as_u64() == 7u);

    // 数据类型：匿名句柄、m_pArySpec、FileName 4 项、v2/v1 事件步长、NoElementTable
    const auto& jtypes = root.at("types").as_arr();
    assert(jtypes.size() == 5u);
    assert(jtypes[0].at("elements").at(0).at("name").as_str().empty());
    assert(jtypes[0].at("elements").at(1).at("state").as_u64() == abi::Raw(abi::ElementState::Hidden));

    const auto& t1_elems = jtypes[1].at("elements").as_arr();
    assert(t1_elems[0].at("array_dims").at(0).as_i64() == 0);
    assert(t1_elems[1].at("array_dims").at(0).as_i64() == 3 && t1_elems[1].at("array_dims").at(1).as_i64() == 4);
    assert(t1_elems[3].at("default").at("value").as_str() == "宋体");

    const auto& t2_props = jtypes[2].at("properties").as_arr();
    assert(t2_props[0].at("pick_strings").at(1).as_str() == "居中");
    assert(t2_props[1].at("pick_strings").as_arr().size() == 4u && t2_props[1].at("pick_strings").at(3).as_str() == "0");
    assert(t2_props[2].at("pick_strings").as_arr().size() == 4u &&
           t2_props[2].at("pick_strings").at(0).as_str().empty() &&
           t2_props[2].at("pick_strings").at(2).as_str() == "cfg");
    assert(jtypes[2].at("event_version").as_i64() == 2 && jtypes[2].at("events").at(1).at("name").as_str() == "隐藏v2事件");

    assert(jtypes[3].at("event_version").as_i64() == 1);
    const auto& t3_evs = jtypes[3].at("events").as_arr();
    assert(t3_evs[0].at("return_type").as_u64() == abi::sdt_bool && t3_evs[0].at("args").at(1).at("type").as_u64() == abi::sdt_bool);
    assert(t3_evs[1].at("name").as_str() == "按键按下" && t3_evs[1].at("return_type").as_u64() == abi::sdt_int);
    assert(jtypes[4].at("elements").as_arr().empty());

    // 常量：IEEE-754 位精确 hex（含 -0.0、NaN -> null）
    const auto& jconsts = root.at("constants").as_arr();
    assert(jconsts[0].at("value").is_null() && !jconsts[0].has("num_bits_hex"));
    assert(std::abs(jconsts[1].at("value").as_num() - pi_val) < 1e-15 &&
           jconsts[1].at("num_bits_hex").as_str() == "0x400921fb54442d18");
    assert(jconsts[2].at("num_bits_hex").as_str() == "0x8000000000000000");
    assert(jconsts[3].at("value").is_null() &&
           jconsts[3].at("num_bits_hex").as_str() == meta::detail::format_double_bits_hex(nan_val));
    assert(jconsts[4].at("value").as_bool() && !jconsts[5].at("value").as_bool());
    assert(jconsts[6].at("layout").as_i64() == 2 && jconsts[6].at("value").as_str() == "你好\t\"EDK v2\"");
    assert(root.at("ideContributes").at("commands").at(0).at("id").as_str() == "demo.run");

    // 2. 显式 cmd_syms 跳过 NotifyLib(14) 查询；紧凑模式无换行；空白 ideContributes 省略
    g_cmd_names_query_count = 0;
    const char* override_syms[3] = {"override_0", "override_1", "override_2"};
    meta::ExportMetaOptions compact_opts{};
    compact_opts.cmd_syms = override_syms;
    compact_opts.ide_contributes_raw_json = "   \t\r\n ";
    compact_opts.pretty = false;
    const std::string json_compact = meta::export_library_meta_json(lib, compact_opts);
    assert(g_cmd_names_query_count == 0 && json_compact.find('\n') == std::string::npos);
    const JsonVal compact_root = parse_json_strict(json_compact);
    assert(!compact_root.has("ideContributes") && compact_root.at("commands").at(2).at("symbol").as_str() == "override_2");

    // 3. 非法 ideContributes 抛 std::invalid_argument
    for (const char* bad_contrib : {"{\"broken\": [1, 2}", "{\"ok\": true} garbage"}) {
        bool threw = false;
        try {
            meta::ExportMetaOptions bad_opts{};
            bad_opts.ide_contributes_raw_json = bad_contrib;
            (void)meta::export_library_meta_json(lib, bad_opts);
        } catch (const std::invalid_argument&) {
            threw = true;
        }
        assert(threw);
    }
}

static void test_minimal_and_malformed_notify() {
    abi::lib_info empty{};
    empty.m_dwLibFormatVer = abi::lib_format_ver;
    empty.m_nLanguage = abi::lang::utf8;
    const JsonVal empty_root = parse_json_strict(meta::export_library_meta_json(empty));
    assert(empty_root.at("platform_table").is_null() && empty_root.at("commands").as_arr().empty() &&
           !empty_root.has("ideContributes"));

    // 宿主返回非法版本/哨兵指针时安全忽略
    abi::cmd_info one_cmd{};
    one_cmd.m_szName = "空命令";
    empty.m_nCmdCount = 1;
    empty.m_pBeginCmdInfo = &one_cmd;
    empty.m_pfnNotify = &bad_notify;
    const JsonVal bad_root = parse_json_strict(meta::export_library_meta_json(empty));
    assert(bad_root.at("platform_table").is_null() &&
           bad_root.at("attr_schemas").as_arr().empty() &&
           bad_root.at("commands").at(0).at("symbol").as_str().empty());
}

// v2 hook_cmd_slot/hook_flags 导出与手工构造的 v1 紧缩步长 attr_schema_table 向后兼容测试
static void test_attr_schema_v1_v2_and_hooks() {
    namespace attrs = edk::attrs;

    // 1. v2 attr_schema_item（含 hook_cmd_slot = 243 与 hook_flags）导出 lib.meta.json
    const std::uint32_t expected_hook_flags =
        attrs::Raw(attrs::HookFlags::StartupRegister | attrs::HookFlags::AllowAsync);
    static const attrs::attr_schema_item kV2Items[2] = {
        {
            "gRPC方法", "grpc_method", "RPC服务", "声明式 gRPC 方法",
            "/svc/Method", nullptr,
            attrs::Raw(attrs::TargetMask::Handler),
            static_cast<std::uint8_t>(attrs::ValueKind::RoutePath),
            static_cast<std::uint8_t>(attrs::Origin::LibraryExtension),
            attrs::Raw(attrs::SchemaFlags::Required),
            243,
            attrs::Raw(attrs::HookFlags::StartupRegister | attrs::HookFlags::AllowAsync),
        },
        {
            "普通元数据", "plain_meta", "RPC服务", "无启动期挂钩槽位",
            "", nullptr,
            attrs::Raw(attrs::TargetMask::Assembly),
            static_cast<std::uint8_t>(attrs::ValueKind::String),
            static_cast<std::uint8_t>(attrs::Origin::LibraryExtension),
            attrs::Raw(attrs::SchemaFlags::None),
        },
    };
    static const attrs::attr_schema_table kV2Table = {
        attrs::kAttrSchemaAbiVersion,
        static_cast<std::uint32_t>(sizeof(attrs::attr_schema_table)),
        "gRPC扩展",
        2u,
        kV2Items,
        static_cast<std::uint32_t>(sizeof(attrs::attr_schema_item)),
        0u,
    };

    assert(attrs::is_valid_attr_schema_table(&kV2Table));
    assert(attrs::attr_schema_item_stride(kV2Table) == sizeof(attrs::attr_schema_item));
    const auto r0 = attrs::read_attr_schema_item_at(kV2Table, 0u);
    assert(std::string_view(r0.name_utf8) == "gRPC方法");
    assert(r0.hook_cmd_slot == 243 && r0.hook_flags == expected_hook_flags);
    const auto r1 = attrs::read_attr_schema_item_at(kV2Table, 1u);
    assert(std::string_view(r1.name_utf8) == "普通元数据");
    assert(r1.hook_cmd_slot == attrs::kNoHookCmdSlot && r1.hook_flags == 0u);

    auto notify_v2 = [](abi::NotifyLib msg, abi::notify_param_t, abi::notify_param_t) -> abi::notify_ret_t {
        if (msg == abi::NotifyLib::NasGetAttrSchema) return abi::NotifyPtr(&kV2Table);
        return abi::nr_err;
    };
    abi::lib_info lib_v2{};
    lib_v2.m_dwLibFormatVer = abi::lib_format_ver;
    lib_v2.m_szGuid = "11223344556677889900aabbccddeeff";
    lib_v2.m_szName = "gRPC库";
    lib_v2.m_nLanguage = abi::lang::utf8;
    lib_v2.m_pfnNotify = notify_v2;

    const std::string json_v2 = meta::export_library_meta_json(lib_v2);
    assert(json_v2.find("\"hook_cmd_slot\": 243") != std::string::npos);
    assert(json_v2.find("\"hook_flags\"") != std::string::npos);
    const JsonVal root_v2 = parse_json_strict(json_v2);
    const auto& jattrs_v2 = root_v2.at("attr_schemas").as_arr();
    assert(jattrs_v2.size() == 2u);
    assert(jattrs_v2[0].at("name").as_str() == "gRPC方法");
    assert(jattrs_v2[0].at("hook_cmd_slot").as_i64() == 243);
    assert(jattrs_v2[0].at("hook_flags").as_u64() == expected_hook_flags);
    assert(!jattrs_v2[1].has("hook_cmd_slot") && !jattrs_v2[1].has("hook_flags"));

    // 2. 手工构造 v1 attr_schema_table（abi_version = 1, struct_size = kAttrSchemaTableV1Size, 紧缩 v1 stride 数组）
    struct LegacyAttrSchemaItemV1 {
        const char*   name_utf8;
        const char*   alias_utf8;
        const char*   group_utf8;
        const char*   doc_utf8;
        const char*   default_value_utf8;
        const char*   enum_options_utf8;
        std::uint32_t target_mask;
        std::uint8_t  value_kind;
        std::uint8_t  origin;
        std::uint16_t flags;
    };
    struct LegacyAttrSchemaTableV1 {
        std::uint32_t                 abi_version;
        std::uint32_t                 struct_size;
        const char*                   namespace_utf8;
        std::uint32_t                 count;
        const LegacyAttrSchemaItemV1* items;
    };
    static_assert(sizeof(LegacyAttrSchemaItemV1) == attrs::kAttrSchemaItemV1Size);
    static_assert(sizeof(LegacyAttrSchemaTableV1) == attrs::kAttrSchemaTableV1Size);

    static const LegacyAttrSchemaItemV1 kV1Items[2] = {
        {
            "旧版路由", "legacy_route", "旧版网络", "v1 第一项",
            "/v1", nullptr,
            attrs::Raw(attrs::TargetMask::Handler),
            static_cast<std::uint8_t>(attrs::ValueKind::RoutePath),
            static_cast<std::uint8_t>(attrs::Origin::LibraryExtension),
            attrs::Raw(attrs::SchemaFlags::Repeatable),
        },
        {
            "旧版方法", "legacy_method", "旧版网络", "v1 第二项（验证紧缩 stride）",
            "GET", "GET|POST",
            attrs::Raw(attrs::TargetMask::Handler | attrs::TargetMask::DataType),
            static_cast<std::uint8_t>(attrs::ValueKind::Enum),
            static_cast<std::uint8_t>(attrs::Origin::LibraryExtension),
            attrs::Raw(attrs::SchemaFlags::Required),
        },
    };
    static const LegacyAttrSchemaTableV1 kV1Table = {
        attrs::kAttrSchemaAbiVersionV1,
        static_cast<std::uint32_t>(attrs::kAttrSchemaTableV1Size),
        "旧版支持库",
        2u,
        kV1Items,
    };

    const auto* v1_as_tbl = reinterpret_cast<const attrs::attr_schema_table*>(&kV1Table);
    assert(attrs::is_valid_attr_schema_table(v1_as_tbl));
    assert(attrs::attr_schema_item_stride(*v1_as_tbl) == attrs::kAttrSchemaItemV1Size);

    const auto v1_it0 = attrs::read_attr_schema_item_at(*v1_as_tbl, 0u);
    assert(std::string_view(v1_it0.name_utf8) == "旧版路由");
    assert(std::string_view(v1_it0.alias_utf8) == "legacy_route");
    assert(v1_it0.target_mask == attrs::Raw(attrs::TargetMask::Handler));
    assert(v1_it0.value_kind == static_cast<std::uint8_t>(attrs::ValueKind::RoutePath));
    assert(v1_it0.flags == attrs::Raw(attrs::SchemaFlags::Repeatable));
    assert(v1_it0.hook_cmd_slot == -1 && v1_it0.hook_flags == 0u);

    const auto v1_it1 = attrs::read_attr_schema_item_at(*v1_as_tbl, 1u);
    assert(std::string_view(v1_it1.name_utf8) == "旧版方法");
    assert(std::string_view(v1_it1.alias_utf8) == "legacy_method");
    assert(std::string_view(v1_it1.enum_options_utf8) == "GET|POST");
    assert(v1_it1.target_mask == attrs::Raw(attrs::TargetMask::Handler | attrs::TargetMask::DataType));
    assert(v1_it1.flags == attrs::Raw(attrs::SchemaFlags::Required));
    assert(v1_it1.hook_cmd_slot == -1 && v1_it1.hook_flags == 0u);

    // 通过 export_library_meta_json 导出 v1 表，同样可按紧缩步长正确序列化
    auto notify_v1 = [](abi::NotifyLib msg, abi::notify_param_t, abi::notify_param_t) -> abi::notify_ret_t {
        if (msg == abi::NotifyLib::NasGetAttrSchema) return abi::NotifyPtr(&kV1Table);
        return abi::nr_err;
    };
    abi::lib_info lib_v1{};
    lib_v1.m_dwLibFormatVer = abi::lib_format_ver;
    lib_v1.m_szGuid = "ffeeddccbbaa00998877665544332211";
    lib_v1.m_szName = "旧版库";
    lib_v1.m_nLanguage = abi::lang::utf8;
    lib_v1.m_pfnNotify = notify_v1;
    const JsonVal root_v1 = parse_json_strict(meta::export_library_meta_json(lib_v1));
    const auto& jattrs_v1 = root_v1.at("attr_schemas").as_arr();
    assert(jattrs_v1.size() == 2u);
    assert(jattrs_v1[0].at("name").as_str() == "旧版路由" && !jattrs_v1[0].has("hook_cmd_slot"));
    assert(jattrs_v1[1].at("name").as_str() == "旧版方法" &&
           jattrs_v1[1].at("enum_options").as_str() == "GET|POST" &&
           !jattrs_v1[1].has("hook_cmd_slot"));

    // 非法 v2 表（item_size 小于 v1 下限）必须被拒绝
    attrs::attr_schema_table bad_v2 = kV2Table;
    bad_v2.item_size = static_cast<std::uint32_t>(attrs::kAttrSchemaItemV1Size - 1u);
    assert(!attrs::is_valid_attr_schema_table(&bad_v2));
}

} // namespace

int main() {
    test_full_library_export();
    test_minimal_and_malformed_notify();
    test_attr_schema_v1_v2_and_hooks();
    std::puts("[test_edk_meta_json] PASS");
    return 0;
}
