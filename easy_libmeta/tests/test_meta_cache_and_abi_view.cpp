#include <easy_libmeta/meta_abi_view.hpp>
#include <easy_libmeta/meta_cache.hpp>
#include <easy_libmeta/meta_json_io.hpp>
#include <easy_libmeta/meta_model.hpp>

#include <edk.hpp>
#include <edk/meta_json.hpp>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace abi  = edk::abi;
namespace attr = edk::attrs;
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

void write_bytes(const fs::path& p, std::string_view data) {
    std::error_code ec;
    if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
    std::ofstream ofs(p, std::ios::binary | std::ios::trunc);
    ofs.write(data.data(), static_cast<std::streamsize>(data.size()));
}

// 1. super_template_info 可选字段往返与向后兼容测试
void test_super_template_info_roundtrip() {
    // 1.1 不含 super_template_info 的既有 v2 清单向后兼容，写回时不输出空键
    const std::string legacy_v2 = R"json({
      "schema_version": 2,
      "format_version": 20260101,
      "guid": "11112222333344445555666677778888",
      "name": "无模板库",
      "file_stem": "notpl",
      "commands": [],
      "types": [],
      "constants": []
    })json";

    lm::LibraryMeta m_empty{};
    std::string err;
    CHECK(lm::parse_library_meta_json(legacy_v2, m_empty, &err));
    CHECK(m_empty.super_template_info.empty());

    const std::string written_empty = lm::write_library_meta_json(m_empty, true);
    CHECK(written_empty.find("super_template_info") == std::string::npos);

    // 1.2 非空 super_template_info（含中文、引号、制表符、换行）无损往返
    m_empty.state = abi::Raw(abi::LibState::HasSuperTemplate) | abi::os_win;
    m_empty.super_template_info = "超级模板示例\t\"v1\"\n第二行说明";

    for (bool pretty : {true, false}) {
        const std::string out_json = lm::write_library_meta_json(m_empty, pretty);
        CHECK(out_json.find("\"super_template_info\"") != std::string::npos);

        lm::LibraryMeta reparsed{};
        CHECK(lm::parse_library_meta_json(out_json, reparsed, &err));
        CHECK(reparsed.super_template_info == m_empty.super_template_info);
        CHECK(reparsed.state == m_empty.state);
    }

    // 1.3 非字符串类型的 super_template_info 必须拒绝
    lm::LibraryMeta bad{};
    err.clear();
    CHECK(!lm::parse_library_meta_json(
        R"({"schema_version": 2, "super_template_info": 12345})", bad, &err));
    CHECK(!err.empty());
}

// 2. .meta-cache.json SHA-256 与指纹缓存命中/失效测试
void test_meta_cache_fingerprints() {
    // 2.1 标准 FIPS 180-4 SHA-256 测试向量
    CHECK(lm::compute_sha256_hex("") ==
          "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(lm::compute_sha256_hex("abc") ==
          "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(lm::compute_sha256_hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    const std::string one_million_a(1000000u, 'a');
    CHECK(lm::compute_sha256_hex(one_million_a) ==
          "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");

    // 2.2 默认缓存路径推导
    CHECK(lm::default_meta_cache_path(fs::path("libs") / "internet" / "lib.meta.json") ==
          (fs::path("libs") / "internet" / ".meta-cache.json"));
    CHECK(lm::default_meta_cache_path(fs::path("flat") / "sqlite3.meta.json") ==
          (fs::path("flat") / ".sqlite3.meta-cache.json"));

    // 2.3 JSONC 解析、规范写回与非法输入拒绝
    const std::string sample_cache_jsonc = "\xEF\xBB\xBF" R"jsonc({
      // 本地指纹缓存
      "schema_version": 1,
      "file_stem": "demo",
      "guid": "{AABBCCDD-1122-3344-5566-778899AABBCC}",
      "arches": {
        "win32": {
          "guid": "aabbccdd112233445566778899aabbcc",
          "file_size": 3,
          "sha256": "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD",
          "source_file": "demo.fne",
        },
      },
    })jsonc";

    lm::MetaCacheDocument parsed_cache{};
    std::string err;
    CHECK(lm::parse_meta_cache_json(sample_cache_jsonc, parsed_cache, &err));
    CHECK(parsed_cache.schema_version == lm::kMetaCacheSchemaVersion);
    CHECK(parsed_cache.file_stem == "demo");
    CHECK(parsed_cache.arches.size() == 1u);
    CHECK(parsed_cache.arches["win32"].sha256 ==
          "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

    lm::MetaCacheDocument bad_cache{};
    CHECK(!lm::parse_meta_cache_json(R"({"schema_version": 99})", bad_cache, &err));
    CHECK(!lm::parse_meta_cache_json(R"({"schema_version": 1, "arches": {"win32": {"sha256": "short"}}})",
                                     bad_cache, &err));

    // 2.4 端到端磁盘缓存命中 / 变更失效测试
    const fs::path tmp = fs::temp_directory_path() / "easy_libmeta_test_meta_cache";
    std::error_code ec;
    fs::remove_all(tmp, ec);

    const fs::path fne32 = tmp / "native" / "win32" / "demo.fne";
    const fs::path fne64 = tmp / "native" / "win64" / "demo.fne";
    const fs::path meta_path = tmp / "lib.meta.json";
    const fs::path cache_path = lm::default_meta_cache_path(meta_path);

    write_bytes(fne32, "MOCK_WIN32_FNE_PAYLOAD_V1");
    write_bytes(fne64, "MOCK_WIN64_FNE_PAYLOAD_V1_EXTRA");

    lm::LibraryMeta dummy_meta{};
    dummy_meta.guid = "aabbccdd112233445566778899aabbcc";
    dummy_meta.name = "演示支持库";
    dummy_meta.file_stem = "demo";
    CHECK(lm::save_library_meta_file(meta_path, dummy_meta, true, &err));

    const std::map<std::string, fs::path> both_arches{
        {"win32", fne32},
        {"win64", fne64},
    };

    // 初始无缓存文件 -> 未命中，但 computed_out 正确回填
    std::map<std::string, lm::ArchBinaryFingerprint> computed;
    CHECK(!lm::is_meta_cache_fresh(cache_path, meta_path, both_arches, dummy_meta.guid, &computed, &err));
    CHECK(computed.size() == 2u);
    CHECK(computed["win32"].file_size == 25u);
    CHECK(computed["win64"].file_size == 31u);

    // 写入缓存后再次检查 -> 命中
    lm::MetaCacheDocument doc{};
    doc.file_stem = "demo";
    doc.guid = dummy_meta.guid;
    doc.arches = computed;
    CHECK(lm::save_meta_cache_file(cache_path, doc, true, &err));

    CHECK(lm::is_meta_cache_fresh(
        cache_path, meta_path, both_arches, "{AABBCCDD-1122-3344-5566-778899AABBCC}", nullptr, &err));

    // 同长度不同内容（SHA-256 变化）-> 必须失效
    write_bytes(fne32, "MOCK_WIN32_FNE_PAYLOAD_V2");
    CHECK(!lm::is_meta_cache_fresh(cache_path, meta_path, both_arches, dummy_meta.guid, nullptr, &err));

    // 恢复 win32 内容 -> 重新命中
    write_bytes(fne32, "MOCK_WIN32_FNE_PAYLOAD_V1");
    CHECK(lm::is_meta_cache_fresh(cache_path, meta_path, both_arches, dummy_meta.guid, nullptr, &err));

    // 架构集合变化（仅剩 win32）-> 必须失效
    const std::map<std::string, fs::path> only_32{{"win32", fne32}};
    CHECK(!lm::is_meta_cache_fresh(cache_path, meta_path, only_32, dummy_meta.guid, nullptr, &err));

    // GUID 不一致 -> 必须失效
    CHECK(!lm::is_meta_cache_fresh(cache_path, meta_path, both_arches, "00000000000000000000000000000000", nullptr, &err));

    // lib.meta.json 被删 -> 必须失效
    fs::remove(meta_path, ec);
    CHECK(!lm::is_meta_cache_fresh(cache_path, meta_path, both_arches, dummy_meta.guid, nullptr, &err));

    fs::remove_all(tmp, ec);
}

lm::LibraryMeta build_rich_library_meta() {
    lm::LibraryMeta m{};
    m.schema_version = lm::kMetaSchemaVersion;
    m.format_version = abi::lib_format_ver;
    m.guid = "9f8e7d6c5b4a39281716151413121110";
    m.name = "离线投影测试库";
    m.file_stem = "offline_demo";
    m.version = {3, 2, 11};
    m.requirements = {6, 0, 1, 5};
    m.language = abi::Raw(abi::lang::gbk); // 故意设为历史 GBK 以验证 UTF-8 投影与 declared_language()
    m.state = abi::Raw(abi::LibState::HasSuperTemplate) | abi::os_win | abi::os_linux | abi::os_android;
    m.explain = "跨架构离线 ABI 视图测试";
    m.author = {"OpenEasy", "100000", "Beijing", "010-1234", "010-5678", "dev@example.com", "https://example.com", "note"};
    m.categories = {"0000基础", "0001高级"};
    m.depend_files = {"helper.dll", "ca.pem"};
    m.super_template_info = "演示超级模板\t标准窗体";

    m.static_link.notify_symbol = "offline_demo_ProcessNotifyLib";
    m.static_link.dependent_libs = {"ws2_32.lib", "bcrypt.lib"};

    plat::TableSnapshot pt{};
    pt.lib_os = plat::Raw(plat::ExtOs::HarmonyOS | plat::ExtOs::macOS);
    pt.default_cmd_os = plat::Raw(plat::ExtOs::HarmonyOS);
    pt.default_type_os = plat::Raw(plat::ExtOs::HarmonyOS);
    pt.table_flags = plat::Raw(plat::TableFlags::DefaultsRequireLegacyLinux);
    pt.overrides.push_back(plat::platform_override{
        static_cast<std::uint32_t>(plat::EntryKind::Command),
        0u,
        static_cast<std::uint32_t>(plat::OverrideMode::Include),
        0u,
        plat::Raw(plat::ExtOs::iOS),
    });
    m.platform_table = std::move(pt);

    lm::AttrSchemaMeta a0{};
    a0.name = "自动路由";
    a0.alias = "auto_route";
    a0.group = "Web";
    a0.doc = "注册 HTTP 处理函数";
    a0.default_value = "/";
    a0.enum_options = "";
    a0.namespace_name = "离线投影测试库";
    a0.target_mask = attr::Raw(attr::TargetMask::Handler);
    a0.value_kind = static_cast<std::uint8_t>(attr::ValueKind::RoutePath);
    a0.origin = static_cast<std::uint8_t>(attr::Origin::LibraryExtension);
    a0.flags = attr::Raw(attr::SchemaFlags::Required);
    a0.hook_cmd_slot = 0;
    a0.hook_flags = attr::Raw(attr::HookFlags::StartupRegister | attr::HookFlags::AllowAsync);
    m.attr_schemas.push_back(a0);

    // 命令 0：带 3 个参数（句柄随架构变化 + int/bool/text 默认值）
    lm::CommandMeta c0{};
    c0.index = 0;
    c0.name = "创建句柄";
    c0.english = "CreateHandle";
    c0.explain = "返回平台宽度句柄";
    c0.symbol = "offline_create_handle";
    c0.category = 1;
    c0.state = abi::Raw(abi::cmd_os(abi::OsFlag::Windows | abi::OsFlag::Linux));
    c0.return_type = abi::sdt_int;
    c0.syntax_key = 0u;
    c0.user_level = abi::Raw(abi::level::simple);
    c0.args = {
        {"父句柄", "父级句柄", 0, 0, abi::sdt_int, abi::Raw(abi::ArgState::None), std::nullopt},
        {"重试次数", "默认 3", 0, 0, abi::sdt_int, abi::Raw(abi::ArgState::HasDefaultValue), lm::TypedDefault::make_int(3)},
        {"启用缓存", "默认真", 0, 0, abi::sdt_bool, abi::Raw(abi::ArgState::HasDefaultValue), lm::TypedDefault::make_bool(true)},
        {"标签", "默认文本", 0, 0, abi::sdt_text, abi::Raw(abi::ArgState::HasDefaultValue), lm::TypedDefault::make_text("默认标签")},
    };
    m.commands.push_back(std::move(c0));

    // 命令 1：成员方法（无静态符号，验证稀疏空符号槽位）
    lm::CommandMeta c1{};
    c1.index = 1;
    c1.name = "关闭";
    c1.english = "Close";
    c1.explain = "释放句柄";
    c1.symbol = "";
    c1.category = -1;
    c1.state = abi::Raw(abi::cmd_os(abi::OsFlag::All) | abi::CommandState::ObjectFree);
    c1.return_type = abi::sdt_null;
    m.commands.push_back(std::move(c1));

    // 类型 0：复合对象类型（含匿名句柄、2D 数组成员、默认值、成员方法）
    lm::TypeMeta t0{};
    t0.index = 0;
    t0.name = "连接对象";
    t0.english = "ConnObj";
    t0.explain = "带平台句柄的对象";
    t0.state = abi::os_win | abi::os_linux;
    t0.has_interface = false;
    t0.method_cmd_ids = {1};
    t0.event_version = 2;
    t0.elements = {
        {0, abi::sdt_int, "", "", "", abi::Raw(abi::ElementState::Hidden), {}, std::nullopt},
        {1, abi::sdt_double, "矩阵", "matrix", "2x3", abi::Raw(abi::ElementState::None), {2, 3}, std::nullopt},
        {2, abi::sdt_text, "编码", "encoding", "", abi::Raw(abi::ElementState::HasDefaultValue), {}, lm::TypedDefault::make_text("UTF-8")},
    };
    m.types.push_back(std::move(t0));

    // 类型 1：窗口组件类型（含 has_interface=true、FileName 4 段 pick_strings、v2 事件）
    lm::TypeMeta t1{};
    t1.index = 1;
    t1.name = "扩展控件";
    t1.english = "ExtPanel";
    t1.state = abi::os_win | abi::Raw(abi::DataTypeState::WindowUnit | abi::DataTypeState::UniversalUnit);
    t1.unit_bmp_id = 301u;
    t1.has_interface = true;
    t1.event_version = 2;
    t1.properties = {
        {0, "模式", "mode", "", abi::Raw(abi::PropertyKind::PickInt), abi::Raw(abi::PropertyState::OsWindows), {"标准", "兼容"}},
        {1, "配置文件", "cfg_file", "", abi::Raw(abi::PropertyKind::FileName), abi::Raw(abi::PropertyState::OsWindows), {"", "", "json", "1"}},
    };
    t1.events = {
        {0, "已就绪", "触发就绪", abi::Raw(abi::EventState::Version2), abi::sdt_bool, {{"代码", "", abi::Raw(abi::EventArgState::None), abi::sdt_int}}},
    };
    m.types.push_back(std::move(t1));

    // 类型 2：旧版 v1 事件组件
    lm::TypeMeta t2{};
    t2.index = 2;
    t2.name = "旧版控件";
    t2.english = "LegacyPanel";
    t2.state = abi::os_win | abi::Raw(abi::DataTypeState::WindowUnit);
    t2.event_version = 1;
    t2.events = {
        {0, "被单击", "", abi::Raw(abi::EventState::OsWindows | abi::EventState::ReturnInt), abi::sdt_int,
         {{"取消", "", abi::Raw(abi::EventArgState::Bool | abi::EventArgState::ByRef), abi::sdt_bool}}},
    };
    m.types.push_back(std::move(t2));

    // 常量表（含 -0.0、NaN、Bool、Text、Null）
    lm::ConstantMeta k0{};
    k0.index = 0; k0.name = "负零"; k0.english = "NEG_ZERO"; k0.kind = abi::ConstType::Num;
    k0.num_value = -0.0; k0.num_bits_hex = "0x8000000000000000";
    lm::ConstantMeta k1{};
    k1.index = 1; k1.name = "静默非数"; k1.english = "QNAN"; k1.kind = abi::ConstType::Num;
    k1.num_value = std::numeric_limits<double>::quiet_NaN(); k1.num_bits_hex = "0x7ff8000000000000";
    lm::ConstantMeta k2{};
    k2.index = 2; k2.name = "默认真"; k2.english = "K_TRUE"; k2.kind = abi::ConstType::Bool; k2.bool_value = true;
    lm::ConstantMeta k3{};
    k3.index = 3; k3.name = "默认文本"; k3.english = "K_TXT"; k3.kind = abi::ConstType::Text; k3.text_value = "你好OpenEasy";
    lm::ConstantMeta k4{};
    k4.index = 4; k4.name = "空"; k4.english = "K_NULL"; k4.kind = abi::ConstType::Null;
    m.constants = {k0, k1, k2, k3, k4};

    // 架构覆盖：x64 将句柄提升为 sdt_int64，arm64 继承 x64
    m.arch_overrides["x64"] = lm::ArchOverride{
        "",
        {{0, {{0, abi::sdt_int64}}}},
        {{0, abi::sdt_int64, {{0, abi::sdt_int64}}}},
    };
    m.arch_overrides["arm64"] = lm::ArchOverride{"x64", {}, {}};

    return m;
}

// 3. MetaAbiView 跨架构投影、NotifyLib 桥接、移动稳定性与 EDK 导出无损往返测试
void test_meta_abi_view_projection() {
    // 3.1 空视图安全性
    lm::MetaAbiView empty_view;
    CHECK(!empty_view.valid() && !static_cast<bool>(empty_view));
    CHECK(empty_view.data() == nullptr);
    CHECK(empty_view.commands().empty() && empty_view.types().empty() && empty_view.constants().empty());
    CHECK(empty_view.cmd_func_names() == nullptr && empty_view.notify_symbol() == nullptr);
    CHECK(empty_view.dependent_libs_szz() == nullptr && empty_view.attr_schema_table() == nullptr);
    CHECK(empty_view.platform_table() == nullptr && !empty_view.platform_snapshot().has_value());
    CHECK(empty_view.query_notify(abi::NotifyLib::GetCmdFuncNames) == 0u);

    const lm::LibraryMeta meta = build_rich_library_meta();

    // 3.2 按 x86 / x64 / arm64 投影对比
    lm::MetaAbiView view_x86 = lm::MetaAbiView::from_library_meta(meta, "x86");
    lm::MetaAbiView view_x64 = lm::MetaAbiView::from_library_meta(meta, "x64");
    lm::MetaAbiView view_arm64 = lm::MetaAbiView::from_library_meta(meta, "ARM64");

    CHECK(view_x86.valid() && view_x64.valid() && view_arm64.valid());

    // 语言编码投影：默认强制 UTF-8 以匹配 JSON 字符串，同时保留 declared_language()
    CHECK(view_x86.lib_info().m_nLanguage == abi::lang::utf8);
    CHECK(view_x86.declared_language() == abi::lang::gbk);

    lm::MetaAbiViewOptions keep_lang_opts{};
    keep_lang_opts.force_utf8_language = false;
    lm::MetaAbiView view_raw_lang(meta, "x86", keep_lang_opts);
    CHECK(view_raw_lang.lib_info().m_nLanguage == abi::lang::gbk);

    // 架构覆盖生效检查
    CHECK(view_x86.lib_info().m_pBeginCmdInfo[0].m_dtRetValType == abi::sdt_int);
    CHECK(view_x86.lib_info().m_pBeginCmdInfo[0].m_pBeginArgInfo[0].m_dtType == abi::sdt_int);
    CHECK(view_x86.lib_info().m_pDataType[0].m_pElementBegin[0].m_dtType == abi::sdt_int);

    CHECK(view_x64.lib_info().m_pBeginCmdInfo[0].m_dtRetValType == abi::sdt_int64);
    CHECK(view_x64.lib_info().m_pBeginCmdInfo[0].m_pBeginArgInfo[0].m_dtType == abi::sdt_int64);
    CHECK(view_x64.lib_info().m_pDataType[0].m_pElementBegin[0].m_dtType == abi::sdt_int64);

    CHECK(view_arm64.lib_info().m_pBeginCmdInfo[0].m_dtRetValType == abi::sdt_int64);
    CHECK(view_arm64.lib_info().m_pBeginCmdInfo[0].m_pBeginArgInfo[0].m_dtType == abi::sdt_int64);
    CHECK(view_arm64.lib_info().m_pDataType[0].m_pElementBegin[0].m_dtType == abi::sdt_int64);

    // super_template_info 投影（双 NUL 结尾）
    const char* tpl_ptr = view_x64.lib_info().m_szzSuperTemplateInfo;
    CHECK(tpl_ptr != nullptr);
    CHECK(std::string_view(tpl_ptr) == meta.super_template_info);
    CHECK(tpl_ptr[meta.super_template_info.size()] == '\0' &&
          tpl_ptr[meta.super_template_info.size() + 1u] == '\0');
    CHECK(view_x64.super_template_info() == meta.super_template_info);

    // has_interface 占位函数指针检查
    CHECK(view_x64.lib_info().m_pDataType[0].m_pfnGetInterface == nullptr);
    CHECK(view_x64.lib_info().m_pDataType[1].m_pfnGetInterface != nullptr);
    CHECK(view_x64.lib_info().m_pDataType[1].m_pfnGetInterface(abi::InterfaceId::CreateUnit) == nullptr);

    // 直接访问静态符号、扩展属性表、平台表
    CHECK(view_x64.cmd_func_names() != nullptr);
    CHECK(std::string_view(view_x64.cmd_func_names()[0]) == "offline_create_handle");
    CHECK(view_x64.cmd_func_names()[1] == nullptr);
    CHECK(std::string_view(view_x64.notify_symbol()) == "offline_demo_ProcessNotifyLib");
    CHECK(view_x64.dependent_libs_szz() != nullptr);
    CHECK(std::string_view(view_x64.dependent_libs_szz()) == "ws2_32.lib");
    CHECK(std::string_view(view_x64.dependent_libs_szz() + 11) == "bcrypt.lib");

    const auto* atbl = view_x64.attr_schema_table();
    CHECK(atbl != nullptr && attr::is_valid_attr_schema_table(atbl) && atbl->count == 1u);
    const auto aitem = attr::read_attr_schema_item_at(*atbl, 0u);
    CHECK(std::string_view(aitem.name_utf8) == "自动路由");
    CHECK(aitem.hook_cmd_slot == 0 && aitem.hook_flags == meta.attr_schemas[0].hook_flags);

    const auto* ptbl = view_x64.platform_table();
    CHECK(ptbl != nullptr && plat::is_valid_table(ptbl) && ptbl->override_count == 1u);
    CHECK(ptbl->lib_os == plat::Raw(plat::ExtOs::HarmonyOS | plat::ExtOs::macOS));

    // 标准 m_pfnNotify 分发桥接验证
    const auto notify_fn = view_x64.lib_info().m_pfnNotify;
    CHECK(notify_fn != nullptr);
    CHECK(reinterpret_cast<const char* const*>(notify_fn(abi::NotifyLib::GetCmdFuncNames, 0, 0)) ==
          view_x64.cmd_func_names());
    CHECK(reinterpret_cast<const char*>(notify_fn(abi::NotifyLib::GetNotifyLibFuncName, 0, 0)) ==
          view_x64.notify_symbol());
    CHECK(reinterpret_cast<const char*>(notify_fn(abi::NotifyLib::GetDependentLibs, 0, 0)) ==
          view_x64.dependent_libs_szz());
    CHECK(reinterpret_cast<const attr::attr_schema_table*>(notify_fn(abi::NotifyLib::NasGetAttrSchema, 0, 0)) ==
          view_x64.attr_schema_table());
    CHECK(reinterpret_cast<const plat::platform_support_table*>(notify_fn(abi::NotifyLib::NasGetPlatformTable, 0, 0)) ==
          view_x64.platform_table());
    // 未支持的运行期消息必须安全返回 0（不得误触发 ConvertUnitProperty 真分支）
    CHECK(notify_fn(abi::NotifyLib::ConvertUnitProperty, 0, 0) == 0u);
    CHECK(notify_fn(abi::NotifyLib::SysNotifyFunction, 0, 0) == 0u);

    // 3.3 移动后指针地址与 NotifyLib 槽位保持完全稳定
    const abi::lib_info* addr_before = view_x64.data();
    lm::MetaAbiView moved_x64 = std::move(view_x64);
    CHECK(!view_x64.valid());
    CHECK(moved_x64.valid() && moved_x64.data() == addr_before);
    CHECK(moved_x64.lib_info().m_pfnNotify(abi::NotifyLib::NasGetPlatformTable, 0, 0) ==
          abi::NotifyPtr(moved_x64.platform_table()));

    // 3.4 将 MetaAbiView::lib_info() 直接回传给 edk::meta::export_library_meta_json 验证全字段无损往返
    edk::meta::ExportMetaOptions eopts{};
    eopts.file_stem = "offline_demo";
    eopts.pretty = true;
    const std::string exported = edk::meta::export_library_meta_json(moved_x64.lib_info(), eopts);
    CHECK(!exported.empty());

    lm::LibraryMeta roundtripped{};
    std::string err;
    CHECK(lm::parse_library_meta_json(exported, roundtripped, &err));
    CHECK(roundtripped.guid == meta.guid);
    CHECK(roundtripped.name == meta.name);
    CHECK(roundtripped.version == meta.version);
    CHECK(roundtripped.requirements == meta.requirements);
    CHECK(roundtripped.author == meta.author);
    CHECK(roundtripped.categories == meta.categories);
    CHECK(roundtripped.depend_files == meta.depend_files);
    CHECK(roundtripped.static_link == meta.static_link);
    CHECK(roundtripped.attr_schemas == meta.attr_schemas);
    CHECK(roundtripped.platform_table.has_value() &&
          roundtripped.platform_table->lib_os == meta.platform_table->lib_os &&
          roundtripped.platform_table->overrides.size() == 1u);
    CHECK(roundtripped.commands.size() == 2u);
    CHECK(roundtripped.commands[0].return_type == abi::sdt_int64);
    CHECK(roundtripped.commands[0].args[0].type == abi::sdt_int64);
    CHECK(roundtripped.commands[0].args[1].default_value == lm::TypedDefault::make_int(3));
    CHECK(roundtripped.commands[0].args[2].default_value == lm::TypedDefault::make_bool(true));
    CHECK(roundtripped.commands[0].args[3].default_value == lm::TypedDefault::make_text("默认标签"));
    CHECK(roundtripped.commands[0].symbol == "offline_create_handle");
    CHECK(roundtripped.commands[1].symbol.empty());
    CHECK(roundtripped.types.size() == 3u);
    CHECK(roundtripped.types[0].elements[0].type == abi::sdt_int64);
    CHECK(roundtripped.types[0].elements[0].name.empty());
    CHECK(roundtripped.types[0].elements[1].array_dims == (std::vector<std::int32_t>{2, 3}));
    CHECK(roundtripped.types[0].elements[2].default_value == lm::TypedDefault::make_text("UTF-8"));
    CHECK(roundtripped.types[1].has_interface == true);
    CHECK(roundtripped.types[1].properties[1].pick_strings ==
          (std::vector<std::string>{"", "", "json", "1"}));
    CHECK(roundtripped.types[1].event_version == 2 &&
          roundtripped.types[1].events[0].return_type == abi::sdt_bool);
    CHECK(roundtripped.types[2].event_version == 1 &&
          roundtripped.types[2].events[0].return_type == abi::sdt_int);
    CHECK(roundtripped.constants.size() == 5u);
    CHECK(roundtripped.constants[0].num_bits() == 0x8000000000000000ull &&
          std::signbit(roundtripped.constants[0].num_value));
    CHECK(std::isnan(roundtripped.constants[1].num_value));
    CHECK(roundtripped.constants[2].bool_value == true);
    CHECK(roundtripped.constants[3].text_value == "你好OpenEasy");

    // 3.5 NotifyLib 槽位回收测试（反复创建/销毁超过 256 个视图后不得泄漏槽位）
    for (int i = 0; i < 320; ++i) {
        lm::MetaAbiView transient(meta, "x64");
        CHECK(transient.lib_info().m_pfnNotify != nullptr);
    }
    lm::MetaAbiView after_churn(meta, "x64");
    CHECK(after_churn.lib_info().m_pfnNotify != nullptr);
    CHECK(reinterpret_cast<const char*>(
              after_churn.lib_info().m_pfnNotify(abi::NotifyLib::GetNotifyLibFuncName, 0, 0)) ==
          after_churn.notify_symbol());
}

} // namespace

int main() {
    test_super_template_info_roundtrip();
    test_meta_cache_fingerprints();
    test_meta_abi_view_projection();

    if (g_failures > 0) {
        std::fprintf(stderr, "[easy_libmeta_ext_tests] FAIL (%d/%d)\n", g_failures, g_checks);
        return 1;
    }
    std::printf("[easy_libmeta_ext_tests] PASS (%d/%d)\n", g_checks, g_checks);
    return 0;
}
