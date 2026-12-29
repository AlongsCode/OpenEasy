#include <easy_libmeta/meta_catalog.hpp>
#include <easy_libmeta/meta_json_io.hpp>
#include <easy_libmeta/meta_model.hpp>

#include <edk.hpp>
#include <edk/meta_json.hpp>
#include <eobjparse/library_identity.hpp>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace abi  = edk::abi;
namespace plat = edk::platform;
namespace lm   = easy_libmeta;
namespace fs   = std::filesystem;

namespace {

int g_checks = 0;
int g_failures = 0;

void check_impl(bool cond, const char* expr, int line) {
    ++g_checks;
    if (!cond) {
        ++g_failures;
        std::fprintf(stderr, "[失败] 行 %d: %s\n", line, expr);
    }
}

#define CHECK(expr) check_impl(static_cast<bool>(expr), #expr, __LINE__)

const char* const kCmdSyms[4] = {
    "inet_register_route", "inet_win32_only", "inet_excluded_ohos", "inet_client_send",
};
const char kStaticDepLibs[] = "ws2_32.lib\0crypt32.lib\0";

const edk::attrs::attr_schema_item kAttrItems[2] = {
    {
        "请求路由", "Route", "HTTP 路由", "绑定子程序到 HTTP 路径",
        "/api/health", nullptr,
        edk::attrs::Raw(edk::attrs::TargetMask::Handler),
        static_cast<std::uint8_t>(edk::attrs::ValueKind::RoutePath),
        static_cast<std::uint8_t>(edk::attrs::Origin::LibraryExtension),
        edk::attrs::Raw(edk::attrs::SchemaFlags::Repeatable | edk::attrs::SchemaFlags::Required),
    },
    {
        "请求方法", "HttpMethod", "HTTP 路由", "限定 HTTP 方法",
        "GET", "GET|POST|PUT|DELETE",
        edk::attrs::Raw(edk::attrs::TargetMask::Handler | edk::attrs::TargetMask::Class),
        static_cast<std::uint8_t>(edk::attrs::ValueKind::Enum),
        static_cast<std::uint8_t>(edk::attrs::Origin::LibraryExtension),
        edk::attrs::Raw(edk::attrs::SchemaFlags::None),
    },
};

const edk::attrs::attr_schema_table kAttrTable = {
    edk::attrs::kAttrSchemaAbiVersion, sizeof(edk::attrs::attr_schema_table),
    "网络服务", 2u, kAttrItems,
};

const plat::platform_override kPlatOverrides[3] = {
    {static_cast<std::uint32_t>(plat::EntryKind::Command), 2u,
     static_cast<std::uint32_t>(plat::OverrideMode::Exclude), 0u, plat::Raw(plat::ExtOs::HarmonyOS)},
    {static_cast<std::uint32_t>(plat::EntryKind::Command), 1u,
     static_cast<std::uint32_t>(plat::OverrideMode::Include), 0u, plat::Raw(plat::ExtOs::HarmonyOS)},
    {static_cast<std::uint32_t>(plat::EntryKind::DataType), 1u,
     static_cast<std::uint32_t>(plat::OverrideMode::Exclude), 0u, plat::Raw(plat::ExtOs::HarmonyOS)},
};

const plat::platform_support_table kPlatTable = plat::make_table(
    plat::ExtOs::HarmonyOS | plat::ExtOs::macOS,
    plat::ExtOs::HarmonyOS, plat::ExtOs::HarmonyOS,
    plat::TableFlags::DefaultsRequireLegacyAndroid, kPlatOverrides, 3u);

abi::notify_ret_t EDK_WINAPI mock_notify(abi::NotifyLib msg, abi::notify_param_t, abi::notify_param_t) {
    switch (msg) {
        case abi::NotifyLib::GetCmdFuncNames: return abi::NotifyPtr(kCmdSyms);
        case abi::NotifyLib::GetNotifyLibFuncName: return abi::NotifyPtr("internet_ProcessNotifyLib");
        case abi::NotifyLib::GetDependentLibs: return abi::NotifyPtr(kStaticDepLibs);
        case abi::NotifyLib::NasGetAttrSchema: return abi::NotifyPtr(&kAttrTable);
        case abi::NotifyLib::NasGetPlatformTable: return abi::NotifyPtr(&kPlatTable);
        default: return abi::nr_err;
    }
}

abi::pfn_interface_t EDK_WINAPI dummy_get_interface(abi::InterfaceId) { return nullptr; }

std::string build_rich_exported_json() {
    static const char kDefaultRoute[] = "/api/\"v1\"\nping";
    const abi::arg_info cmd0_args[4] = {
        {"句柄", "服务句柄", 0, 0, abi::sdt_int, 0, abi::ArgState::None},
        {"端口", "监听端口", 1, 1, abi::sdt_int, 8080, abi::ArgState::HasDefaultValue},
        {"启用TLS", "是否加密", 0, 0, abi::sdt_bool, 1, abi::ArgState::HasDefaultValue},
        {"路径", "默认路由", 0, 0, abi::sdt_text,
         reinterpret_cast<std::intptr_t>(kDefaultRoute), abi::ArgState::HasDefaultValue},
    };
    const abi::cmd_info cmds[4] = {
        {"注册路由", "RegisterRoute", "注册 HTTP 路由\t\"示例\"", 1,
         abi::cmd_os(abi::OsFlag::Windows | abi::OsFlag::Linux | abi::OsFlag::Android),
         abi::sdt_int, 0u, abi::level::simple, 2, 1, 4, cmd0_args},
        {"系统代理", "SysProxy", "Win 专用但显式包含 HarmonyOS", 1,
         abi::cmd_os(abi::OsFlag::Windows), abi::sdt_bool, 0u, abi::level::secondary, 0, 0, 0, nullptr},
        {"_legacy_slot", "_legacy_slot", "墓碑命令", 1,
         abi::cmd_os(abi::OsFlag::Windows | abi::OsFlag::Android) | abi::CommandState::Hidden | abi::CommandState::Error,
         abi::sdt_null, 0u, abi::level::simple, 0, 0, 0, nullptr},
        {"发送请求", "Send", "异步可错误成员方法", -1,
         abi::cmd_os(abi::OsFlag::All) | abi::CommandState::Async | abi::CommandState::Fallible,
         abi::sdt_text, 9u, abi::level::high, 4, 2, 0, nullptr},
    };

    const std::int32_t type0_methods[1] = {3};
    const abi::lib_data_type_element type0_elems[2] = {
        edk::object_handle_element,
        {abi::sdt_int, nullptr, "内部状态", "inner_state", "保留", abi::ElementState::Hidden, 0},
    };
    const abi::byte_t ary_dyn[5] = {1u, 0, 0, 0, 0};
    const abi::byte_t ary_2d[9]  = {2u, 3, 0, 0, 0, 4, 0, 0, 0};
    static const char kElemDefText[] = "UTF-8";
    const abi::lib_data_type_element type1_elems[4] = {
        {abi::sdt_int, ary_dyn, "请求头列表", "headers", "", abi::ElementState::None, 0},
        {abi::sdt_double, ary_2d, "采样矩阵", "matrix", "3x4", abi::ElementState::None, 0},
        {abi::sdt_int, nullptr, "超时毫秒", "timeout_ms", "", abi::ElementState::HasDefaultValue, 5000},
        {abi::sdt_text, nullptr, "字符集", "charset", "", abi::ElementState::HasDefaultValue,
         reinterpret_cast<std::intptr_t>(kElemDefText)},
    };

    static const char kPickIntStr[]     = "HTTP/1.1\0HTTP/2\0HTTP/3\0";
    static const char kFileNameFull[]   = "选择证书\0PEM证书 (*.pem)|*.pem\0pem\0" "0";
    static const char kFileNameSparse[] = "\0\0key\0" "1";
    const abi::unit_property type2_props[4] = {
        {"协议版本", "proto", "", abi::PropertyKind::PickInt,
         static_cast<abi::PropertyState>(abi::cmd_os(abi::os_win | abi::os_android)), kPickIntStr},
        {"TLS证书", "cert", "", abi::PropertyKind::FileName,
         static_cast<abi::PropertyState>(abi::cmd_os(abi::os_win | abi::os_android)), kFileNameFull},
        {"私钥文件", "key", "", abi::PropertyKind::FileName,
         static_cast<abi::PropertyState>(abi::cmd_os(abi::os_win)), kFileNameSparse},
        {"隐藏属性", "hidden_prop", "", abi::PropertyKind::Int,
         abi::PropertyState::OsWindows | abi::PropertyState::Hidden, nullptr},
    };
    const abi::event_arg_info2 v2_ev0_args[2] = {
        {"请求路径", "", abi::EventArgState::None, abi::sdt_text},
        {"已处理", "", abi::EventArgState::ByRef, abi::sdt_bool},
    };
    const abi::event_info2 type2_events[2] = {
        {"收到请求", "", abi::EventState::Version2 | static_cast<abi::EventState>(abi::event_os(abi::os_win | abi::os_android)),
         2, v2_ev0_args, abi::sdt_int},
        {"隐藏v2事件", "", abi::EventState::Version2 | abi::EventState::Hidden, 0, nullptr, abi::sdt_bool},
    };

    const abi::event_arg_info v1_ev0_args[2] = {
        {"状态码", "", abi::EventArgState::None},
        {"取消", "", abi::EventArgState::Bool | abi::EventArgState::ByRef},
    };
    const abi::event_info type3_events_v1[2] = {
        {"连接完成", "", abi::EventState::OsWindows | abi::EventState::ReturnBool, 2, v1_ev0_args},
        {"收到按键", "", abi::EventState::OsWindows | abi::EventState::KeyEvent | abi::EventState::ReturnInt, 0, nullptr},
    };

    const abi::lib_data_type_info types[5] = {
        {"HTTP客户端", "HttpClient", "", 1, type0_methods,
         abi::DataTypeState(abi::os_win | abi::os_linux | abi::os_android), 0u, 0, nullptr, 0, nullptr, nullptr, 2, type0_elems},
        {"请求配置", "RequestConfig", "", 0, nullptr, abi::DataTypeState(abi::os_all), 0u, 0, nullptr, 0, nullptr, nullptr, 4, type1_elems},
        {"全平台网络面板", "UniversalNetPanel", "", 0, nullptr,
         abi::DataTypeState(abi::os_win | abi::os_android) | abi::DataTypeState::WindowUnit | abi::DataTypeState::UniversalUnit,
         201u, 2, type2_events, 4, type2_props, &dummy_get_interface, 0, nullptr},
        {"旧版Win32控件", "LegacyWinNetUnit", "", 0, nullptr,
         abi::DataTypeState(abi::os_win | abi::os_android) | abi::DataTypeState::WindowUnit,
         202u, 2, reinterpret_cast<const abi::event_info2*>(type3_events_v1), 0, nullptr, nullptr, 0, nullptr},
        {"_retired_type", "_retired_type", "", 0, nullptr,
         abi::DataTypeState::Hidden | abi::DataTypeState::Error | abi::DataTypeState::NoElementTable,
         0u, 0, nullptr, 0, nullptr, nullptr, 2, type0_elems},
    };

    const abi::lib_const_info consts[7] = {
        {"空常量", "K_NULL", "", 1, abi::ConstType::Null, nullptr, 0.0},
        {"圆周率", "K_PI", "", 1, abi::ConstType::Num, nullptr, 3.141592653589793},
        {"负零", "K_NEG_ZERO", "", 1, abi::ConstType::Num, nullptr, -0.0},
        {"非数", "K_NAN", "", 1, abi::ConstType::Num, nullptr, std::numeric_limits<double>::quiet_NaN()},
        {"真值", "K_TRUE", "", 1, abi::ConstType::Bool, nullptr, 1.0},
        {"假值", "K_FALSE", "", 1, abi::ConstType::Bool, nullptr, 0.0},
        {"默认代理", "K_UA", "", 2, abi::ConstType::Text, "EasyMax/2.0\t\"UTF-8\"", 0.0},
    };

    static const char kCats[] = "0000HTTP服务\0" "0001客户端\0";
    static const char kDepFiles[] = "libssl.dll\0cacert.pem\0";

    abi::lib_info lib{};
    lib.m_dwLibFormatVer = abi::lib_format_ver;
    lib.m_szGuid = "3b5158792b1848d5ac8e6c358753ddd6";
    lib.m_nMajorVersion = 2;
    lib.m_nMinorVersion = 1;
    lib.m_nBuildNumber = 7;
    lib.m_nRqSysMajorVer = 6;
    lib.m_nRqSysMinorVer = 0;
    lib.m_nRqSysKrnlLibMajorVer = 1;
    lib.m_nRqSysKrnlLibMinorVer = 2;
    lib.m_szName = "网络服务支持库";
    lib.m_nLanguage = abi::lang::utf8;
    lib.m_szExplain = "跨平台 HTTP 服务";
    lib.m_dwState = static_cast<abi::LibState>(abi::os_win | abi::os_linux | abi::os_android);
    lib.m_szAuthor = "EasyMaxCore";
    lib.m_nDataTypeCount = 5;
    lib.m_pDataType = types;
    lib.m_nCategoryCount = 2;
    lib.m_szzCategory = kCats;
    lib.m_nCmdCount = 4;
    lib.m_pBeginCmdInfo = cmds;
    lib.m_pfnNotify = &mock_notify;
    lib.m_nLibConstCount = 7;
    lib.m_pLibConst = consts;
    lib.m_szzDependFiles = kDepFiles;

    const std::string ide_contrib_json = R"json({
      "insertItems": [{
        "id": "internet.newRoute", "label": "插入新路由", "submenu": "网络服务",
        "fields": [
          {"key": "handler", "label": "子程序名", "kind": "text", "default_value": "处理请求", "enum_options": []},
          {"key": "method", "label": "方法", "kind": "enum", "default_value": "GET", "enum_options": ["GET","POST"]},
          {"key": "path", "label": "路径", "kind": "text", "default_value": "/api/hello", "enum_options": []},
          {"key": "is_public", "label": "公开", "kind": "bool", "default_value": "true", "enum_options": []},
          {"key": "require_auth", "label": "鉴权", "kind": "bool", "default_value": "false", "enum_options": []},
          {"key": "timeout_ms", "label": "超时", "kind": "int", "default_value": "5000", "enum_options": []}
        ],
        "template_lines": [
          ".子程序 {{handler}}, 文本型{{#if is_public}}, 公开{{/if}}",
          ".属性 @请求路由, \"{{path}}\"",
          "{{#if method}}.属性 @请求方法, \"{{method}}\"{{/if}}",
          "{{#if require_auth}}",
          ".属性 @需要鉴权, 真",
          "{{/if}}",
          "{{#if timeout_ms}}.属性 @超时, {{timeout_ms}}{{/if}}",
          ".参数 请求, HTTP请求"
        ]
      }],
      "tools": [{"id": "internet.routeInspector", "label": "路由调试台", "location": "bottomPanel", "command": "tools/t.exe", "ext": ""}],
      "customEditors": [{"id": "internet.openapiPreview", "label": "OpenAPI", "location": "editorTab", "command": "tools/e.exe", "ext": ".openapi.json"}]
    })json";

    edk::meta::ExportMetaOptions opts{};
    opts.file_stem = "internet";
    opts.ide_contributes_raw_json = ide_contrib_json;
    opts.pretty = true;
    return edk::meta::export_library_meta_json(lib, opts);
}

// EDK 导出 -> 解析 -> arch_overrides -> 写回 -> 再解析往返及查询验证
void test_edk_export_roundtrip() {
    const std::string exported = build_rich_exported_json();
    CHECK(!exported.empty());

    lm::LibraryMeta parsed;
    std::string err;
    CHECK(lm::parse_library_meta_json(exported, parsed, &err));

    parsed.arch_overrides["x64"] = lm::ArchOverride{
        "", {{0, {{0, abi::sdt_int64}}}}, {{0, abi::sdt_int64, {{0, abi::sdt_int64}}}}};
    parsed.arch_overrides["x86"] = lm::ArchOverride{
        "", {{0, {{0, abi::sdt_int}}}}, {{0, abi::sdt_int, {{0, abi::sdt_int}}}}};
    parsed.arch_overrides["arm64"] = lm::ArchOverride{"x64", {}, {}};

    const std::string rewritten = lm::write_library_meta_json(parsed, true);
    lm::LibraryMeta meta;
    CHECK(lm::parse_library_meta_json(rewritten, meta, &err));

    CHECK(meta.schema_version == 2u && meta.format_version == abi::lib_format_ver);
    CHECK(meta.guid == "3b5158792b1848d5ac8e6c358753ddd6" && meta.file_stem == "internet");
    CHECK(meta.version == (lm::VersionInfo{2, 1, 7}));
    CHECK(meta.requirements == (lm::RequiresInfo{6, 0, 1, 2}));
    CHECK(meta.categories == (std::vector<std::string>{"0000HTTP服务", "0001客户端"}));
    CHECK(meta.depend_files == (std::vector<std::string>{"libssl.dll", "cacert.pem"}));
    CHECK(meta.static_link.notify_symbol == "internet_ProcessNotifyLib");
    CHECK(meta.static_link.dependent_libs == (std::vector<std::string>{"ws2_32.lib", "crypt32.lib"}));

    // 平台表与属性模式
    CHECK(meta.platform_table.has_value() && meta.platform_table->overrides.size() == 3u);
    CHECK(meta.platform_table->table_flags == plat::Raw(plat::TableFlags::DefaultsRequireLegacyAndroid));
    CHECK(meta.attr_schemas.size() == 2u);
    CHECK(edk::attrs::validate_attr_value(meta.attr_schemas[0].as_view(), "/api/v1/users").ok);
    CHECK(!edk::attrs::validate_attr_value(meta.attr_schemas[0].as_view(), "no_leading_slash").ok);

    // 稠密命令（默认参数与墓碑位）
    CHECK(meta.commands.size() == 4u && meta.commands[2].index == 2);
    CHECK(!meta.commands[0].args[0].default_value.has_value());
    CHECK(meta.commands[0].args[1].default_value == lm::TypedDefault::make_int(8080));
    CHECK(meta.commands[0].args[2].default_value == lm::TypedDefault::make_bool(true));
    CHECK(meta.commands[0].args[3].default_value == lm::TypedDefault::make_text("/api/\"v1\"\nping"));
    CHECK(meta.commands[3].syntax_key == 9u && meta.commands[3].user_level == abi::Raw(abi::level::high));

    // 稠密类型（匿名句柄、数组维、FileName 4项、v1/v2 事件、NoElementTable）
    CHECK(meta.types.size() == 5u);
    CHECK(meta.types[0].elements[0].name.empty() && meta.types[0].elements[0].type == edk::object_handle_element.m_dtType);
    CHECK(meta.types[1].elements[0].array_dims == std::vector<std::int32_t>{0});
    CHECK(meta.types[1].elements[1].array_dims == (std::vector<std::int32_t>{3, 4}));
    CHECK(meta.types[1].elements[2].default_value == lm::TypedDefault::make_int(5000));
    CHECK(meta.types[1].elements[3].default_value == lm::TypedDefault::make_text("UTF-8"));
    CHECK(meta.types[2].properties[1].pick_strings ==
          (std::vector<std::string>{"选择证书", "PEM证书 (*.pem)|*.pem", "pem", "0"}));
    CHECK(meta.types[2].properties[2].pick_strings == (std::vector<std::string>{"", "", "key", "1"}));
    CHECK(meta.types[2].event_version == 2 && meta.types[2].events[0].return_type == abi::sdt_int);
    CHECK(meta.types[3].event_version == 1 && meta.types[3].events[0].return_type == abi::sdt_bool);
    CHECK(meta.types[4].elements.empty());

    // IEEE-754 位保真（-0.0、NaN）
    CHECK(meta.constants.size() == 7u);
    CHECK(meta.constants[1].num_bits() == 0x400921fb54442d18ull);
    CHECK(meta.constants[2].num_bits_hex == "0x8000000000000000" && std::signbit(meta.constants[2].num_value));
    CHECK(std::isnan(meta.constants[3].num_value));
    CHECK(meta.constants[6].text_value == "EasyMax/2.0\t\"UTF-8\"");

    // 架构覆盖与 64 位 ExtOs 规则
    lm::LibraryMetaCatalog catalog;
    CHECK(catalog.add_library(meta));
    const auto x64_sig = catalog.resolved_command_signature("internet", 0, "x64");
    const auto arm_sig = catalog.resolved_command_signature("internet", 0, "ARM64");
    CHECK(x64_sig && x64_sig->return_type == abi::sdt_int64 && x64_sig->arg_types[0] == abi::sdt_int64);
    CHECK(arm_sig && arm_sig->return_type == abi::sdt_int64);
    CHECK(catalog.resolved_type_element_types("internet", 0, "x86") ==
          (std::vector<abi::data_type_t>{abi::sdt_int, abi::sdt_int}));
    CHECK(catalog.resolved_type_element_types("internet", 0, "arm64") ==
          (std::vector<abi::data_type_t>{abi::sdt_int64, abi::sdt_int}));

    CHECK(catalog.is_library_supported("internet", plat::ExtOs::HarmonyOS));
    CHECK(!catalog.is_library_supported("internet", plat::ExtOs::iOS));
    CHECK(catalog.is_command_supported("internet", 0, plat::ExtOs::HarmonyOS));
    CHECK(catalog.is_command_supported("internet", 1, plat::ExtOs::HarmonyOS));
    CHECK(!catalog.is_command_supported("internet", 2, plat::ExtOs::HarmonyOS));
    CHECK(!catalog.is_type_supported("internet", 1, plat::ExtOs::HarmonyOS));
    CHECK(catalog.is_type_supported("internet", 2, plat::ExtOs::HarmonyOS));
    CHECK(catalog.is_property_supported("internet", 2, 0, plat::ExtOs::HarmonyOS));
    CHECK(catalog.is_event_supported("internet", 2, 0, plat::ExtOs::HarmonyOS));
    // 非 UniversalUnit 的旧 Win32 控件不得继承 HarmonyOS
    CHECK(catalog.is_type_supported("internet", 3, plat::ExtOs::Windows));
    CHECK(!catalog.is_type_supported("internet", 3, plat::ExtOs::HarmonyOS));

    // Tier 1 插入模板渲染
    CHECK(catalog.all_insert_items().size() == 1u && catalog.all_tools().size() == 1u &&
          catalog.all_custom_editors().size() == 1u);
    const auto& route_item = meta.ide_contributes.insert_items[0];
    CHECK(lm::render_insert_template(route_item, {}) ==
          ".子程序 处理请求, 文本型, 公开\n.属性 @请求路由, \"/api/hello\"\n.属性 @请求方法, \"GET\"\n"
          ".属性 @超时, 5000\n.参数 请求, HTTP请求");
    CHECK(lm::LibraryMetaCatalog::render_insert_template(
              route_item, {{"handler", "创建订单"}, {"method", "POST"}, {"path", "/api/v1/orders"},
                           {"is_public", "假"}, {"require_auth", "真"}, {"timeout_ms", "0"}}) ==
          ".子程序 创建订单, 文本型\n.属性 @请求路由, \"/api/v1/orders\"\n.属性 @请求方法, \"POST\"\n"
          ".属性 @需要鉴权, 真\n.参数 请求, HTTP请求");
}

// JSONC 变体（BOM、注释、尾逗号、分组属性、tier1/tier2）与非法输入拒绝
void test_jsonc_variants_and_errors() {
    const std::string jsonc = "\xEF\xBB\xBF" R"jsonc({
      // JSONC 测试
      "schema_version": 2, "format_version": 20260101,
      "guid": "{7F54B9CE-8887-428d-BA9C-EEB94CEF4C72}",
      "name": "MySQL", "file_stem": "mysql", "state": 0,
      "platform_table": {
        "abi_version": 1, "lib_os": 16, "default_cmd_os": 16, "default_type_os": 16, "table_flags": 0,
        "overrides": [
          {"kind": "command", "index": 0, "mode": "exclude", "os_mask": 16,},
          {"kind": "type", "index": 0, "mode": "replace", "os_mask": 1,},
        ],
      },
      "attr_schemas": [{"namespace": "数据库", "items": [{"name": "表名", "alias": "table", "value_kind": 2}]}],
      "commands": [{"index": 0, "name": "连接", "return_type": 2147484417, "args": [],}],
      "types": [{"index": 0, "name": "记录集", "elements": [{"index": 0, "type": 2147484417, "default": 42,}]}],
      "constants": [{"index": 0, "name": "版本", "kind": 1, "value": 1.5, "num_bits_hex": "3FF8000000000000",}],
      "ideContributes": {
        "tier1": {
          "insertActions": [{"id": "mysql.select", "label": "插入查询",
                             "inputs": [{"id": "tbl", "label": "表名", "kind": "text", "default": "users"}],
                             "template": ["查询 ({{tbl}})"]}],
          "attrBadges": [{"attr": "表名", "badge": "SQL", "color": "#10B981"}],
        },
        "tier2": {
          "tools": [{"id": "mysql.browser", "title": "表浏览器", "placement": "rightPane",
                     "transport": "stdio-jsonrpc", "executable": {"windows-x64": "tools/mysql_tool.exe"}}],
        },
      },
    })jsonc";

    lm::LibraryMeta meta;
    std::string err;
    CHECK(lm::parse_library_meta_json(jsonc, meta, &err));
    CHECK(lm::is_library_supported(meta, plat::ExtOs::HarmonyOS));
    CHECK(!lm::is_library_supported(meta, plat::ExtOs::Windows));
    CHECK(!lm::is_command_supported(meta, 0, plat::ExtOs::HarmonyOS));
    CHECK(meta.attr_schemas.size() == 1u && meta.attr_schemas[0].namespace_name == "数据库");
    CHECK(meta.types[0].elements[0].default_value == lm::TypedDefault::make_int(42));
    CHECK(meta.constants[0].num_bits_hex == "0x3ff8000000000000");
    CHECK(lm::render_insert_template(meta.ide_contributes.insert_items[0], {}) == "查询 (users)");
    CHECK(meta.ide_contributes.attr_badges.size() == 1u && meta.ide_contributes.tools[0].location == "rightPane");

    lm::LibraryMeta bad;
    CHECK(!lm::parse_library_meta_json(R"({"schema_version": 1})", bad, &err));
    CHECK(!lm::parse_library_meta_json(R"({"name": "missing"})", bad, &err));
    CHECK(!lm::parse_library_meta_json(R"({"schema_version": 2, "commands": [{"index": 0}, {"index": 2}]})", bad, &err));
    CHECK(!lm::parse_library_meta_json(R"({"schema_version": 2, "constants": [{"index": 0, "kind": 1, "num_bits_hex": "0xZZZZ"}]})", bad, &err));
}

// 目录扫描与 EPL 5.9 同 GUID（mysql/xplib）消歧
void test_catalog_scan_and_shared_guid() {
    const fs::path tmp = fs::temp_directory_path() / "easy_libmeta_test_scan_dir";
    std::error_code ec;
    fs::remove_all(tmp, ec);
    fs::create_directories(tmp / "nested_xplib", ec);

    lm::LibraryMeta mysql{};
    mysql.guid = std::string(eobjparse::library_identity::mysql_guid);
    mysql.name = "MySQL";
    mysql.file_stem = "mysql";
    CHECK(lm::save_library_meta_file(tmp / "mysql.meta.json", mysql));

    lm::LibraryMeta xplib{};
    xplib.guid = std::string(eobjparse::library_identity::mysql_guid);
    xplib.name = "XP风格支持库";
    xplib.file_stem = "xplib";
    CHECK(lm::save_library_meta_file(tmp / "nested_xplib" / "lib.meta.json", xplib));

    std::ofstream(tmp / "other.json", std::ios::binary) << R"({"not": "a meta file"})";

    lm::LibraryMetaCatalog cat;
    const auto scan = cat.scan_directory(tmp, true);
    CHECK(scan.loaded == 2u && scan.errors.empty() && cat.size() == 2u);
    CHECK(cat.find_by_stem("MySQL.fne")->name == "MySQL");
    CHECK(cat.find_by_stem("lib/XPliB.FNE")->name == "XP风格支持库");
    CHECK(cat.find_by_guid("{7F54B9CE-8887-428d-BA9C-EEB94CEF4C72}", "mysql")->file_stem == "mysql");
    CHECK(cat.find_by_guid("7f54b9ce8887428dba9ceeb94cef4c72", "xplib")->file_stem == "xplib");

    fs::remove_all(tmp, ec);
}

// 模板条件分支与嵌套
void test_template_conditionals() {
    lm::IdeInsertItem item{};
    item.fields = {{"a", "A", "bool", "true", {}}, {"b", "B", "bool", "false", {}}, {"x", "X", "text", "defX", {}}};
    item.template_lines = {"HEAD={{x}}", "", "{{#if a}}", "A_ON{{#if b}}+B_ON{{else}}+B_OFF{{/if}}", "{{else}}", "A_OFF", "{{/if}}", "TAIL"};
    CHECK(lm::render_insert_template(item, {}) == "HEAD=defX\n\nA_ON+B_OFF\nTAIL");
    CHECK(lm::render_insert_template(item, {{"a", "true"}, {"b", "1"}, {"x", "hi"}}) == "HEAD=hi\n\nA_ON+B_ON\nTAIL");
    CHECK(lm::render_insert_template(item, {{"a", "false"}, {"b", "1"}}) == "HEAD=defX\n\nA_OFF\nTAIL");
}

// hook_cmd_slot 与 hook_flags 序列化/反序列化无损往返及默认值（-1 / 0）回归
void test_attr_schema_hook_slot_roundtrip() {
    namespace attrs = edk::attrs;
    const std::uint32_t grpc_flags =
        attrs::Raw(attrs::HookFlags::StartupRegister | attrs::HookFlags::AllowAsync | attrs::HookFlags::PassOwnerAttrs);

    // 1. JSON 解析（扁平 + 分组，含显式槽号 243、边界槽号 0、以及未指定字段）-> 写回 -> 再解析
    const std::string src_json = R"json({
      "schema_version": 2,
      "format_version": 20260101,
      "guid": "aabbccddeeff00112233445566778899",
      "name": "测试挂钩支持库",
      "file_stem": "hookdemo",
      "attr_schemas": [
        {
          "name": "gRPC方法",
          "alias": "grpc_method",
          "group": "gRPC",
          "doc": "绑定 gRPC 方法",
          "default_value": "",
          "enum_options": "",
          "namespace": "gRPC扩展",
          "target_mask": 4,
          "value_kind": 2,
          "origin": 1,
          "flags": 2,
          "hook_cmd_slot": 243,
          "hook_flags": 19
        },
        {
          "name": "零号槽属性",
          "alias": "slot_zero",
          "namespace": "gRPC扩展",
          "target_mask": 128,
          "value_kind": 2,
          "hook_cmd_slot": 0
        },
        {
          "name": "普通标记",
          "alias": "plain_tag",
          "namespace": "gRPC扩展",
          "target_mask": 1,
          "value_kind": 2
        },
        {
          "namespace": "ORM扩展",
          "items": [
            {
              "name": "数据表",
              "alias": "table",
              "target_mask": 128,
              "value_kind": 2,
              "hook_cmd_slot": 12,
              "hook_flags": 9
            },
            {
              "name": "主键",
              "alias": "pk",
              "target_mask": 256,
              "value_kind": 1
            }
          ]
        }
      ],
      "commands": [],
      "types": [],
      "constants": []
    })json";

    lm::LibraryMeta parsed;
    std::string err;
    CHECK(lm::parse_library_meta_json(src_json, parsed, &err));
    CHECK(parsed.attr_schemas.size() == 5u);

    CHECK(parsed.attr_schemas[0].name == "gRPC方法");
    CHECK(parsed.attr_schemas[0].hook_cmd_slot == 243);
    CHECK(parsed.attr_schemas[0].hook_flags == grpc_flags);

    CHECK(parsed.attr_schemas[1].name == "零号槽属性");
    CHECK(parsed.attr_schemas[1].hook_cmd_slot == 0);
    CHECK(parsed.attr_schemas[1].hook_flags == 0u);

    CHECK(parsed.attr_schemas[2].name == "普通标记");
    CHECK(parsed.attr_schemas[2].hook_cmd_slot == -1);
    CHECK(parsed.attr_schemas[2].hook_flags == 0u);

    CHECK(parsed.attr_schemas[3].name == "数据表");
    CHECK(parsed.attr_schemas[3].namespace_name == "ORM扩展");
    CHECK(parsed.attr_schemas[3].hook_cmd_slot == 12);
    CHECK(parsed.attr_schemas[3].hook_flags == attrs::Raw(attrs::HookFlags::StartupRegister | attrs::HookFlags::CollectStruct));

    CHECK(parsed.attr_schemas[4].name == "主键");
    CHECK(parsed.attr_schemas[4].hook_cmd_slot == -1);
    CHECK(parsed.attr_schemas[4].hook_flags == 0u);

    // 写回（pretty 与 compact）并重新解析，验证完全无损往返
    for (bool pretty : {true, false}) {
        const std::string written = lm::write_library_meta_json(parsed, pretty);
        CHECK(!written.empty());
        CHECK(written.find("\"hook_cmd_slot\"") != std::string::npos);
        CHECK(written.find("\"hook_flags\"") != std::string::npos);

        lm::LibraryMeta reparsed;
        CHECK(lm::parse_library_meta_json(written, reparsed, &err));
        CHECK(reparsed.attr_schemas == parsed.attr_schemas);
        CHECK(reparsed.attr_schemas[0].hook_cmd_slot == 243 && reparsed.attr_schemas[0].hook_flags == grpc_flags);
        CHECK(reparsed.attr_schemas[1].hook_cmd_slot == 0 && reparsed.attr_schemas[1].hook_flags == 0u);
        CHECK(reparsed.attr_schemas[2].hook_cmd_slot == -1 && reparsed.attr_schemas[2].hook_flags == 0u);
        CHECK(reparsed.attr_schemas[3].hook_cmd_slot == 12 && reparsed.attr_schemas[3].hook_flags == 9u);
        CHECK(reparsed.attr_schemas[4].hook_cmd_slot == -1 && reparsed.attr_schemas[4].hook_flags == 0u);
    }

    // 2. 非法类型拒绝
    lm::LibraryMeta bad;
    CHECK(!lm::parse_library_meta_json(
        R"({"schema_version": 2, "attr_schemas": [{"name": "x", "hook_cmd_slot": "not_int"}]})", bad, &err));
    CHECK(!lm::parse_library_meta_json(
        R"({"schema_version": 2, "attr_schemas": [{"name": "x", "hook_flags": -1}]})", bad, &err));
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 3 && std::string_view(argv[1]) == "--verify-dir") {
        lm::LibraryMetaCatalog cat;
        const auto scan = cat.scan_directory(fs::path(argv[2]), true);
        for (const auto& e : scan.errors) std::fprintf(stderr, "[verify-dir ERROR] %s\n", e.c_str());
        if (!scan.errors.empty() || scan.loaded == 0u) return 1;
        for (const auto& lib : cat.libraries()) {
            const std::string text = lm::write_library_meta_json(lib, false);
            lm::LibraryMeta reparsed;
            std::string err;
            if (!lm::parse_library_meta_json(text, reparsed, &err)) {
                std::fprintf(stderr, "[verify-dir ROUNDTRIP ERROR] %s: %s\n", lib.file_stem.c_str(), err.c_str());
                return 1;
            }
            if (reparsed.commands.size() != lib.commands.size() || reparsed.types.size() != lib.types.size() ||
                reparsed.constants.size() != lib.constants.size() || reparsed.attr_schemas.size() != lib.attr_schemas.size()) {
                std::fprintf(stderr, "[verify-dir COUNT MISMATCH] %s\n", lib.file_stem.c_str());
                return 1;
            }
        }
        std::printf("[verify-dir] PASS (%zu manifests parsed & round-tripped cleanly)\n", scan.loaded);
        return 0;
    }

    test_edk_export_roundtrip();
    test_jsonc_variants_and_errors();
    test_catalog_scan_and_shared_guid();
    test_template_conditionals();
    test_attr_schema_hook_slot_roundtrip();

    if (g_failures > 0) {
        std::fprintf(stderr, "[easy_libmeta_tests] FAIL (%d/%d)\n", g_failures, g_checks);
        return 1;
    }
    std::printf("[easy_libmeta_tests] PASS (%d/%d)\n", g_checks, g_checks);
    return 0;
}
