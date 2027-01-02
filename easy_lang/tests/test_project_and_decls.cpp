#include "test_easy_lang_harness.hpp"

#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace easy_lang_test {

// 文件分类、*.eproj 与 *.workspace.json JSONC 往返及隔离检查
void test_manifest_and_workspace() {
    using namespace easy_lang;
    CHECK(classify_ez_file("src/main.ez") == EzFileKind::Assembly);
    CHECK(classify_ez_file("src/o.cls.ez") == EzFileKind::Class);
    CHECK(classify_ez_file("forms/w.win.ez") == EzFileKind::WindowAssembly);
    CHECK(classify_ez_file("src/a.global.ez") == EzFileKind::Globals);
    CHECK(classify_ez_file("src/m.type.ez") == EzFileKind::DataTypes);
    CHECK(classify_ez_file("src/c.const.ez") == EzFileKind::Constants);
    CHECK(classify_ez_file("src/n.extern.ez") == EzFileKind::ExternalLibrary);
    CHECK(classify_ez_file("forms/w.ui.ez") == EzFileKind::UiDsl);
    CHECK(classify_ez_file("forms/w.ui.json") == EzFileKind::UiJson);
    CHECK(ez_file_stem("forms/主界面.win.ez") == "主界面" && default_eproj_filename("a/b:c") == "a_b_c.eproj");
    CHECK(fs_path_to_utf8(workspace_file_for_eproj(utf8_to_fs_path("proj/示例.eproj"))) == "proj/.easy/示例.workspace.json");

    // 标准标识与语言版本元数据规范化（"easy" 规范化，兼容旧 "e26" 及大小写）
    CHECK(normalize_project_standard("easy") == std::optional<std::string_view>("easy"));
    CHECK(normalize_project_standard("EASY") == std::optional<std::string_view>("easy"));
    CHECK(normalize_project_standard("e26") == std::optional<std::string_view>("easy"));
    CHECK(normalize_project_standard(" E26 ") == std::optional<std::string_view>("easy"));
    CHECK(!normalize_project_standard("e25").has_value());
    CHECK(!normalize_project_standard("").has_value());
    CHECK(is_supported_project_standard("easy") && is_supported_project_standard("e26") &&
          !is_supported_project_standard("e25"));
    CHECK(language_edition_to_string(LanguageEdition::Easy26) == "e26");
    CHECK(language_edition_to_string(LanguageEdition::Easy27) == "e27");
    CHECK(language_edition_from_string("e26") == LanguageEdition::Easy26);
    CHECK(language_edition_from_string("Easy26") == LanguageEdition::Easy26);
    CHECK(language_edition_from_string("e27") == LanguageEdition::Easy27);
    CHECK(language_edition_from_string("EASY27") == LanguageEdition::Easy27);
    CHECK(!language_edition_from_string("e25").has_value());

    // 规范 "standard": "easy" 与历史 "standard": "e26" 双向兼容，新写出统一输出 "standard": "easy"
    const std::string legacy_manifest_jsonc = R"({
        // 历史 e26 清单（读取时静默兼容并规范为 easy）
        "standard": "e26", "name": "日喝咖啡", "target": "UniversalApp", "version": "1.2.3",
        "entry": { "window": "主界面", "subprogram": "_启动子程序" },
        "libraries": ["ert", "algui", { "stem": "sqlite3", "minVersion": "1.0" }],
        "conditions": { "active": "专业版", "profiles": { "默认": [], "专业版": ["PRO"] } },
        "modules": [{ "path": "modules/helper.ec", "alias": "助手" }],
        "metadata": { "author": "EasyMaxCore", "icon": "@file:assets/app.ico" },
    })";
    EzManifest m1, m2;
    std::string err;
    CHECK(parse_ez_manifest(legacy_manifest_jsonc, m1, &err));
    CHECK(m1.standard == "easy" && m1.edition == LanguageEdition::Easy26);
    const std::string m_written = write_ez_manifest(m1, true);
    CHECK(m_written.find("\"standard\": \"easy\"") != std::string::npos);
    CHECK(m_written.find("\"edition\"") == std::string::npos);
    CHECK(m_written.find("\"sourceDir\"") == std::string::npos);
    CHECK(parse_ez_manifest(m_written, m2, &err));
    CHECK(m2.standard == "easy" && m2.edition == LanguageEdition::Easy26);
    CHECK(m2.name == m1.name && m2.version == m1.version && m2.libraries == m1.libraries && m2.conditions == m1.conditions);

    // 规范 "standard": "easy" + 可选 "edition": "e27" 往返及大小写变体兼容
    EzManifest m_easy, m_e27, m_e27_rt, m_ci;
    CHECK(parse_ez_manifest(R"({"standard":"easy","name":"新工程","target":"WinConsole"})", m_easy, &err));
    CHECK(m_easy.standard == "easy" && m_easy.edition == LanguageEdition::Easy26);
    CHECK(parse_ez_manifest(R"({"standard":"EASY","edition":"e27","name":"演进工程","target":"WinConsole"})", m_e27, &err));
    CHECK(m_e27.standard == "easy" && m_e27.edition == LanguageEdition::Easy27);
    const std::string e27_written = write_ez_manifest(m_e27, true);
    CHECK(e27_written.find("\"standard\": \"easy\"") != std::string::npos);
    CHECK(e27_written.find("\"edition\": \"e27\"") != std::string::npos);
    CHECK(parse_ez_manifest(e27_written, m_e27_rt, &err) && m_e27_rt.edition == LanguageEdition::Easy27);
    CHECK(parse_ez_manifest(R"({"standard":"E26","edition":"e26","name":"兼容工程","target":"WinConsole"})", m_ci, &err));
    CHECK(m_ci.standard == "easy" && m_ci.edition == LanguageEdition::Easy26);

    // 即使手动传入旧 standard="e26"，write_ez_manifest 仍规范输出 "easy"
    EzManifest m_force = m_easy;
    m_force.standard = "e26";
    CHECK(write_ez_manifest(m_force, true).find("\"standard\": \"easy\"") != std::string::npos);

    EzManifest m_coloc;
    CHECK(parse_ez_manifest(R"({"standard":"easy","name":"Alpha","target":"WinConsole","sourceDir":"alpha.src/"})", m_coloc, &err));
    CHECK(m_coloc.effective_forms_dir() == "alpha.src/forms" && m_coloc.effective_assets_dir() == "alpha.src/assets");

    const std::string ws_jsonc = R"({
        "version": 1,
        "openTabs": [{ "file": "src/main.ez", "kind": "code", "pinned": true }],
        "activeTab": "src/main.ez",
        "cursors": { "src/main.ez": { "line": 12, "col": 5, "foldedSubs": ["辅助"] } },
        "breakpoints": [{ "file": "src/main.ez", "line": 15, "condition": "计数 ＞ 3" }],
        "ideEnabledLibraries": ["ert", "algui", "internet", "eGrid"],
        "activeBuildTarget": { "os": "Windows", "arch": "x64", "link": "static", "debug": true }
    })";
    EzWorkspaceState ws1, ws2;
    CHECK(parse_ez_workspace_state(ws_jsonc, ws1, &err) && parse_ez_workspace_state(write_ez_workspace_state(ws1, true), ws2, &err));
    CHECK(ws2.open_tabs == ws1.open_tabs && ws2.cursors == ws1.cursors &&
          ws2.breakpoints == ws1.breakpoints && ws2.ide_enabled_libraries == ws1.ide_enabled_libraries);

    EzManifest bad;
    CHECK(!parse_ez_manifest(R"({"standard":"e25","name":"x","target":"WinForm"})", bad, &err));
    CHECK(!parse_ez_manifest(R"({"standard":"easy","edition":"e99","name":"x","target":"WinForm"})", bad, &err));
    CHECK(!parse_ez_manifest(R"({"standard":"easy","edition":27,"name":"x","target":"WinForm"})", bad, &err));
    CHECK(!parse_ez_manifest(R"({"standard":"easy","name":"x","target":"WinForm","sourceDir":"../escape"})", bad, &err));
    CHECK(!parse_ez_manifest(R"({"standard":"easy","name":"x","target":"WinForm","formsDir":"/abs/forms"})", bad, &err));
    CHECK(!parse_ez_manifest(R"({"standard":"easy","name":"x","target":"WinForm","assetsDir":"C:/assets"})", bad, &err));
}

// 具名声明结构体单行解析与 `.类`（含无基类私有类）统一导出/往返单测
void test_decl_line_and_class_roundtrip() {
    using namespace easy_lang;

    // 1. AssemblyHeaderDecl & ClassHeaderDecl（含 `.类` 与旧 `.程序集 类名, 基类, 公开` 静默兼容）
    {
        const auto a1 = parse_assembly_header_line(".程序集 启动程序集, , , 入口模块");
        CHECK(a1 && !a1->explicit_class && a1->name == "启动程序集" && a1->remark == "入口模块");
        CHECK(!parse_assembly_header_line(".程序集变量 计数, 整数型").has_value());

        const auto c_priv = parse_class_header_line(".类 私有工具类");
        CHECK(c_priv && c_priv->name == "私有工具类" && c_priv->base_class.empty() &&
              !c_priv->is_public && c_priv->remark.empty());
        CHECK(format_class_header_line(*c_priv) == ".类 私有工具类");

        const auto c_pub_nobase = parse_class_header_line(".类 公开基类, , 公开");
        CHECK(c_pub_nobase && c_pub_nobase->name == "公开基类" && c_pub_nobase->base_class.empty() &&
              c_pub_nobase->is_public && c_pub_nobase->remark.empty());
        CHECK(format_class_header_line(*c_pub_nobase) == ".类 公开基类, , 公开");

        const auto c_derived = parse_class_header_line("  .类 订单服务， 公开基类， 公开， 核心备注, 含逗号");
        CHECK(c_derived && c_derived->name == "订单服务" && c_derived->base_class == "公开基类" &&
              c_derived->is_public && c_derived->remark == "核心备注, 含逗号");
        CHECK(format_class_header_line(*c_derived) == ".类 订单服务, 公开基类, 公开, 核心备注, 含逗号");

        const auto c_legacy = parse_class_header_line(".程序集 旧式类, 公开基类, 公开, 旧备注", true);
        CHECK(c_legacy && c_legacy->name == "旧式类" && c_legacy->base_class == "公开基类" &&
              c_legacy->is_public && c_legacy->remark == "旧备注");
        CHECK(!parse_class_header_line(".程序集 旧式类, 公开基类, 公开", false).has_value());
    }

    // 2. AssemblyVarDecl / SubHeaderDecl / ParamDecl / LocalVarDecl / AttrDirectiveDecl
    {
        const auto av = parse_assembly_var_line(".程序集变量 矩阵, 整数型, 公开, \"2, 3\", 网格备注, 含逗号");
        CHECK(av && av->name == "矩阵" && av->type_name == "整数型" && av->is_public &&
              av->array_bounds_spec == "\"2, 3\"" && av->remark == "网格备注, 含逗号");
        CHECK(parse_decl_array_bounds(av->array_bounds_spec) == std::vector<uint32_t>({2u, 3u}));

        const auto empty_av = parse_assembly_var_line(".程序集变量 , 整数型");
        CHECK(empty_av && empty_av->name.empty() && empty_av->type_name == "整数型");

        const auto sub = parse_sub_header_line(".子程序 计算, 整数型, 公开, 普通备注（含[4, 5，0]逗号）");
        CHECK(sub && sub->name == "计算" && sub->return_type == "整数型" && sub->is_public &&
              sub->remark == "普通备注（含[4, 5，0]逗号）");

        const auto pm = parse_param_line(".参数 数据, 字节集, 参考 可空 数组, 缓冲说明");
        CHECK(pm && pm->name == "数据" && pm->type_name == "字节集" &&
              pm->by_ref && pm->optional && pm->is_array && pm->remark == "缓冲说明");

        const auto lv = parse_local_var_line(".局部变量 缓存, 文本型, 静态, “4，8”, 局部备注");
        CHECK(lv && lv->name == "缓存" && lv->type_name == "文本型" && lv->is_static &&
              parse_decl_array_bounds(lv->array_bounds_spec) == std::vector<uint32_t>({4u, 8u}) &&
              lv->remark == "局部备注");

        const auto attr_cfg = parse_attr_directive_line("    .属性 @cfg, Windows 且 x64");
        CHECK(attr_cfg && attr_cfg->name == "启用条件" && attr_cfg->has_value &&
              attr_cfg->value == "Windows 且 x64");

        const auto attr_range = parse_attr_directive_line(".属性 范围, 1,100");
        CHECK(attr_range && attr_range->name == "范围" && attr_range->has_value &&
              attr_range->value == "1,100");

        const auto attr_empty_name = parse_attr_directive_line(".属性 @ , 无名");
        CHECK(attr_empty_name && attr_empty_name->name.empty() && attr_empty_name->value == "无名");

        CHECK(is_known_repeatable_attr_name("启用条件"));
        CHECK(is_known_repeatable_attr_name("@cfg"));
        CHECK(is_known_repeatable_attr_name("GET"));
        CHECK(is_known_repeatable_attr_name("eRPC方法"));
        CHECK(!is_known_repeatable_attr_name("异步"));
        CHECK(builtin_type_id_from_name("无符号长整数型") == edk::abi::Raw(edk::abi::SystemDataType::UInt64));
        CHECK(builtin_type_id_from_name("指针型") == edk::abi::Raw(edk::abi::SystemDataType::PlatformUInt));
    }

    // 3. GlobalVarDecl / DataTypeHeaderDecl / DataTypeMemberDecl / DllCommandDecl / DllParamDecl / ResourceConstantDecl
    {
        const auto gv = parse_global_var_line(".全局变量 全局表, 整数型, 公开, \"0\", 全局说明");
        CHECK(gv && gv->name == "全局表" && gv->type_name == "整数型" && gv->is_public &&
              parse_decl_array_bounds(gv->array_bounds_spec) == std::vector<uint32_t>({0u}) &&
              gv->remark == "全局说明");

        const auto dt = parse_datatype_header_line(".数据类型 节点, 公开, 结构备注");
        CHECK(dt && dt->name == "节点" && dt->is_public && dt->remark == "结构备注");

        const auto dm = parse_datatype_member_line(".成员 指针, 整数型, 传址, \"3\", 成员备注");
        CHECK(dm && dm->name == "指针" && dm->type_name == "整数型" && dm->by_ref &&
              parse_decl_array_bounds(dm->array_bounds_spec) == std::vector<uint32_t>({3u}) &&
              dm->remark == "成员备注");

        const auto dll6 = parse_dll_command_line(".DLL命令 弹窗, 整数型, \"user32.dll\", \"MessageBoxW\", 公开, 提示");
        CHECK(dll6 && dll6->is_inline_6col && dll6->name == "弹窗" && dll6->return_type == "整数型" &&
              dll6->library == "user32.dll" && dll6->api == "MessageBoxW" && dll6->is_public &&
              dll6->remark == "提示");

        const auto dll4 = parse_dll_command_line(".DLL命令 取毫秒, 整数型, 公开, 计时");
        CHECK(dll4 && !dll4->is_inline_6col && dll4->name == "取毫秒" && dll4->return_type == "整数型" &&
              dll4->is_public && dll4->remark == "计时");

        const auto dp = parse_dll_param_line(".DLL参数 缓冲, 字节型, 传址, 数组, 输出缓冲");
        CHECK(dp && dp->is_explicit_dll_param && dp->name == "缓冲" && dp->type_name == "字节型" &&
              dp->by_ref && dp->is_array && dp->remark == "输出缓冲");

        const auto rc = parse_resource_constant_line(".常量 标题, “你好, 世界”, 公开, 常量说明");
        CHECK(rc && rc->kind == edk::ids::ResourceKind::Constant && rc->name == "标题" &&
              rc->has_value && rc->raw_value == "“你好, 世界”" && rc->is_public &&
              rc->remark == "常量说明");
    }

    // 4. `.类` 无基类私有类 + 公开基类 + 私有子类 + 公开派生类 + 旧 `.程序集` 兼容的双向导出与往返
    {
        const auto tag = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
        const auto src_root = std::filesystem::temp_directory_path() / ("easy_lang_cls_src_" + tag);
        const auto rev_root = std::filesystem::temp_directory_path() / ("easy_lang_cls_rev_" + tag);
        std::error_code ec;
        std::filesystem::remove_all(src_root, ec);
        std::filesystem::remove_all(rev_root, ec);

        write_file_utf8(src_root / "cls_rt.eproj",
                        R"({"standard":"easy","name":"ClsRoundtrip","target":"WinConsole","entry":{"subprogram":"_启动子程序"},"libraries":["ert"]})");
        write_file_utf8(src_root / "src" / "main.ez",
                        ".版本 2\n.程序集 启动程序集\n.子程序 _启动子程序, 整数型, 公开\n    .局部变量 工具, 私有工具类\n    .局部变量 服务, 订单服务\n    返回 (0)\n");
        // 无基类私有类（同时验证纯 `.类` 和旧 `.程序集` 兼容写法）
        write_file_utf8(src_root / "src" / "priv_helper.cls.ez",
                        ".版本 2\n.类 私有工具类\n.子程序 执行, 整数型\n    返回 (1)\n");
        write_file_utf8(src_root / "src" / "legacy_priv.cls.ez",
                        ".版本 2\n.程序集 旧式私有类\n.子程序 计算, 整数型\n    返回 (2)\n");
        write_file_utf8(src_root / "src" / "base.cls.ez",
                        ".版本 2\n.类 公开基类, , 公开\n");
        write_file_utf8(src_root / "src" / "priv_child.cls.ez",
                        ".版本 2\n.类 私有子类, 公开基类\n");
        write_file_utf8(src_root / "src" / "order.cls.ez",
                        ".版本 2\n.程序集 订单服务, 公开基类, 公开, 核心服务\n");

        EzCompileLoadResult loaded;
        EzCompileLoadOptions copts;
        copts.require_manifest = true;
        CHECK(load_ez_project_for_compile(src_root / "cls_rt.eproj", loaded, copts) && loaded.ok);

        auto find_asm = [](const eobjparse::Project& p, std::string_view name) -> const eobjparse::sections::Assembly* {
            for (const auto& a : p.program.assemblies) {
                if (a.name == name) return &a;
            }
            return nullptr;
        };

        const auto* a_priv = find_asm(loaded.project, "私有工具类");
        const auto* a_legacy = find_asm(loaded.project, "旧式私有类");
        const auto* a_base = find_asm(loaded.project, "公开基类");
        const auto* a_child = find_asm(loaded.project, "私有子类");
        const auto* a_order = find_asm(loaded.project, "订单服务");
        CHECK(a_priv && a_priv->IsClass() && !a_priv->IsPublicClass() && a_priv->baseClass == 0u);
        CHECK(a_legacy && a_legacy->IsClass() && !a_legacy->IsPublicClass() && a_legacy->baseClass == 0u);
        CHECK(a_base && a_base->IsClass() && a_base->IsPublicClass() && a_base->baseClass == 0u);
        CHECK(a_child && a_child->IsClass() && !a_child->IsPublicClass() && a_child->baseClass == a_base->id);
        CHECK(a_order && a_order->IsClass() && a_order->IsPublicClass() && a_order->baseClass == a_base->id &&
              a_order->remark == "核心服务");

        // 4a. 检查 format_ez_project_skeleton 对所有类统一输出 `.类`（无基类私有类不退化为 `.程序集`）
        const auto skel_files = format_ez_project_skeleton(loaded.project, &loaded.manifest);
        auto find_exported = [&](std::string_view rel) -> std::string {
            for (const auto& f : skel_files) {
                if (f.rel_path == rel) return f.content;
            }
            return {};
        };
        const std::string skel_priv = find_exported("src/私有工具类.cls.ez");
        const std::string skel_legacy = find_exported("src/旧式私有类.cls.ez");
        const std::string skel_base = find_exported("src/公开基类.cls.ez");
        const std::string skel_child = find_exported("src/私有子类.cls.ez");
        const std::string skel_order = find_exported("src/订单服务.cls.ez");
        CHECK(skel_priv.find(".类 私有工具类\n") != std::string::npos &&
              skel_priv.find(".程序集 私有工具类") == std::string::npos);
        CHECK(skel_legacy.find(".类 旧式私有类\n") != std::string::npos &&
              skel_legacy.find(".程序集 旧式私有类") == std::string::npos);
        CHECK(skel_base.find(".类 公开基类, , 公开\n") != std::string::npos);
        CHECK(skel_child.find(".类 私有子类, 公开基类\n") != std::string::npos);
        CHECK(skel_order.find(".类 订单服务, 公开基类, 公开, 核心服务\n") != std::string::npos);

        // 即使把导出的无基类私有类按普通 EzFileKind::Assembly 解析，因带 `.类` 指令仍被准确识别为类
        const auto as_plain_ez = parse_ez_declarations(loaded.manifest, {
            {"src/plain.ez", EzFileKind::Assembly, skel_priv},
        });
        CHECK(as_plain_ez.ok && as_plain_ez.project.program.assemblies.size() == 1u &&
              as_plain_ez.project.program.assemblies[0].IsClass() &&
              !as_plain_ez.project.program.assemblies[0].IsPublicClass() &&
              as_plain_ez.project.program.assemblies[0].baseClass == 0u);

        // 4b. 检查 export_project_to_ez_dir 同样统一输出 `.类` 并可无损重读
        ExportEzOptions rev_opts;
        ExportEzResult rev_res;
        std::string rev_err;
        CHECK(export_project_to_ez_dir(loaded.project, rev_root, rev_opts, &rev_err, &rev_res));
        bool ok_read = false;
        const std::string rev_priv = read_file_utf8(rev_root / utf8_to_fs_path("src/私有工具类.cls.ez"), &ok_read);
        CHECK(ok_read && rev_priv.find(".类 私有工具类\n") != std::string::npos &&
              rev_priv.find(".程序集 私有工具类") == std::string::npos);
        const std::string rev_legacy = read_file_utf8(rev_root / utf8_to_fs_path("src/旧式私有类.cls.ez"), &ok_read);
        CHECK(ok_read && rev_legacy.find(".类 旧式私有类\n") != std::string::npos);
        const std::string rev_order = read_file_utf8(rev_root / utf8_to_fs_path("src/订单服务.cls.ez"), &ok_read);
        CHECK(ok_read && rev_order.find(".类 订单服务, 公开基类, 公开, 核心服务\n") != std::string::npos);

        EzCompileLoadResult reloaded;
        CHECK(load_ez_project_for_compile(rev_res.manifest_path, reloaded, copts) && reloaded.ok);
        const auto* r_priv = find_asm(reloaded.project, "私有工具类");
        const auto* r_legacy = find_asm(reloaded.project, "旧式私有类");
        const auto* r_base = find_asm(reloaded.project, "公开基类");
        const auto* r_child = find_asm(reloaded.project, "私有子类");
        const auto* r_order = find_asm(reloaded.project, "订单服务");
        CHECK(r_priv && r_priv->IsClass() && !r_priv->IsPublicClass() && r_priv->baseClass == 0u);
        CHECK(r_legacy && r_legacy->IsClass() && !r_legacy->IsPublicClass() && r_legacy->baseClass == 0u);
        CHECK(r_base && r_base->IsClass() && r_base->IsPublicClass());
        CHECK(r_child && r_child->IsClass() && !r_child->IsPublicClass() && r_child->baseClass == r_base->id);
        CHECK(r_order && r_order->IsClass() && r_order->IsPublicClass() && r_order->baseClass == r_base->id &&
              r_order->remark == "核心服务");

        std::filesystem::remove_all(src_root, ec);
        std::filesystem::remove_all(rev_root, ec);
    }
}

// 多文件扫描、两遍声明解析（跨文件前向引用/类继承/窗口配对）、同目录多工程隔离与导出往返
void test_multifile_project_and_isolation() {
    using namespace easy_lang;
    const auto tag = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    const auto tmp_root = std::filesystem::temp_directory_path() / ("easy_lang_test_" + tag);
    const auto export_root = std::filesystem::temp_directory_path() / ("easy_lang_export_" + tag);
    const auto shared_root = std::filesystem::temp_directory_path() / ("easy_lang_coloc_" + tag);

    std::error_code ec;
    std::filesystem::remove_all(tmp_root, ec);
    std::filesystem::remove_all(export_root, ec);
    std::filesystem::remove_all(shared_root, ec);

    // 1. 标准目录工程：跨文件前向引用 + 类继承 + 窗口配对 + 扩展属性 + 导出往返
    write_file_utf8(tmp_root / utf8_to_fs_path("示例工程.eproj"),
                    R"({"standard":"easy","name":"示例工程","target":"WinForm","entry":{"window":"主窗口","subprogram":"_启动子程序"},"libraries":["algui"]})");
    write_file_utf8(tmp_root / ".easy" / "build" / "ignored.ez", ".版本 2\n.程序集 忽略\n");
    write_file_utf8(tmp_root / "src" / "app.global.ez", ".版本 2\n.全局变量 当前订单, 订单信息, 公开\n    .属性 @JSON名, current_order\n");
    write_file_utf8(tmp_root / "src" / "models.type.ez", ".版本 2\n.数据类型 订单信息, 公开\n    .成员 编号, 整数型\n    .成员 标签, 文本型, , \"0\"\n");
    write_file_utf8(tmp_root / "src" / "base.cls.ez", ".版本 2\n.程序集 基础实体, , 公开\n");
    write_file_utf8(tmp_root / "src" / "order.cls.ez", ".版本 2\n.程序集 订单服务, 基础实体, 公开\n.子程序 加载, 逻辑型, 公开\n    返回 (真)\n");
    write_file_utf8(tmp_root / "src" / "app.const.ez", ".版本 2\n.常量 应用名称, “示例”, 公开\n.图片 图标_确认, \"@file:assets/ok.png\", 公开\n");
    write_file_utf8(tmp_root / "src" / "native.extern.ez",
                    ".版本 2\n.DLL命令 取系统毫秒, 整数型, 公开\n    .属性 @启用条件, Windows\n    .DLL库 kernel32.dll\n    .DLL入口 GetTickCount\n    .DLL参数 缓冲, 字节型, 传址, 数组\n        .属性 @边界编码, GBK\n");
    write_file_utf8(tmp_root / "src" / "main.ez",
                    ".版本 2\n.程序集 启动程序集\n.子程序 _启动子程序, 整数型, 公开\n    .局部变量 服务, 订单服务\n    .局部变量 缓冲, 字节型, , \"16\"\n    返回 (0)\n");
    write_file_utf8(tmp_root / utf8_to_fs_path("forms/主窗口.win.ez"), ".版本 2\n.程序集 窗口程序集_主窗口\n.子程序 _按钮_确定_被单击\n    返回 ()\n");
    write_file_utf8(tmp_root / utf8_to_fs_path("forms/主窗口.ui.ez"), "@后端: win32\n窗口 主窗口 { 标题: \"示例\", 宽: 640, 高: 480 }\n");
    write_file_utf8(tmp_root / "assets" / "ok.png", "PNGDATA");
    write_file_utf8(tmp_root / utf8_to_fs_path("forms/主窗口.列表1.bin"), "BLOB");

    EzProjectScan scan;
    std::string err;
    CHECK(scan_ez_project_dir(tmp_root, scan, &err) && scan.source_files.size() == 8 && scan.ui_files.size() == 1);
    CHECK(find_paired_ui_file(scan, "forms/主窗口.win.ez")->rel_path == "forms/主窗口.ui.ez");

    EzManifest loaded_manifest;
    const auto skel = load_ez_project_skeleton(tmp_root, &loaded_manifest);
    CHECK(skel.ok && skel.project.program.libraries.size() == 2 && skel.project.program.libraries[0].file == "ert");
    CHECK(skel.project.program.globals[0].type == skel.project.program.dataTypes[0].id);

    const eobjparse::sections::Assembly* cls_base = nullptr;
    const eobjparse::sections::Assembly* cls_order = nullptr;
    const eobjparse::sections::Assembly* win_asm = nullptr;
    for (const auto& a : skel.project.program.assemblies) {
        if (a.name == "基础实体") cls_base = &a;
        if (a.name == "订单服务") cls_order = &a;
        if (a.name == "窗口程序集_主窗口") win_asm = &a;
    }
    CHECK(cls_base && cls_order && cls_order->baseClass == cls_base->id);
    CHECK(win_asm && win_asm->IsWindow() && skel.project.resource.forms[0].record.assemblyId == win_asm->id);
    const auto* main_h = skel.project.program.FindHandler(skel.project.program.mainMethod);
    CHECK(main_h && main_h->localVariables[0].type == cls_order->id);
    CHECK(skel.project.extendedAttributes.FindFirst(skel.project.program.dllCommands[0].id, 0, "启用条件") != nullptr);
    CHECK(skel.source_map.find_declaration("datatype:订单信息")->file == "src/models.type.ez");

    CHECK(write_ez_project_skeleton(export_root, skel.project, &loaded_manifest, &err));
    const auto reloaded = load_ez_project_skeleton(export_root);
    CHECK(reloaded.ok && reloaded.project.program.assemblies.size() == skel.project.program.assemblies.size() &&
          (reloaded.project.program.dllCommands[0].parameterList[0].flags & 0x0Au) == 0x0Au);

    // 验证反向导出（export_project_to_ez_dir）写出规范 "standard": "easy" 并可无损重读
    {
        const auto rev_root = std::filesystem::temp_directory_path() / ("easy_lang_rev_export_" + tag);
        std::filesystem::remove_all(rev_root, ec);
        ExportEzOptions rev_opts;
        ExportEzResult rev_res;
        std::string rev_err;
        CHECK(export_project_to_ez_dir(skel.project, rev_root, rev_opts, &rev_err, &rev_res));
        CHECK(!rev_res.manifest_path.empty());
        bool read_ok = false;
        const std::string rev_manifest_text = read_file_utf8(rev_res.manifest_path, &read_ok);
        CHECK(read_ok && rev_manifest_text.find("\"standard\": \"easy\"") != std::string::npos);
        EzManifest rev_m;
        CHECK(load_ez_manifest_file(rev_res.manifest_path, rev_m, &rev_err) && rev_m.standard == "easy");
        std::filesystem::remove_all(rev_root, ec);
    }

    // 未知类型诊断 E2001
    EzManifest bad_m;
    bad_m.name = "Bad";
    const auto bad_skel = parse_ez_declarations(bad_m, {{"src/bad.global.ez", EzFileKind::Globals, ".版本 2\n.全局变量 X, 不存在\n"}});
    CHECK(!bad_skel.ok && !bad_skel.diagnostics.empty() && bad_skel.diagnostics[0].code == "E2001");

    // 跨文件重名 .数据类型（E2003）、重复 .成员（E2004）与空名 .数据类型不穿透成员到前一结构
    {
        const auto dup_dt = parse_ez_declarations(bad_m, {
            {"src/a.type.ez", EzFileKind::DataTypes, ".版本 2\n.数据类型 重复结构, 公开\n    .成员 编号, 整数型\n"},
            {"src/proto_gen/b.type.ez", EzFileKind::DataTypes, ".版本 2\n.数据类型 重复结构, 公开\n    .成员 名称, 文本型\n"},
        });
        CHECK(!dup_dt.ok && !dup_dt.diagnostics.empty() && dup_dt.diagnostics[0].code == "E2003" &&
              dup_dt.project.program.dataTypes.size() == 1 && dup_dt.project.program.dataTypes[0].memberList.size() == 1);

        const auto dup_mem = parse_ez_declarations(bad_m, {
            {"src/m.type.ez", EzFileKind::DataTypes, ".版本 2\n.数据类型 账单\n    .成员 金额, 整数型\n    .成员 金额, 双精度小数型\n"},
        });
        CHECK(!dup_mem.ok && !dup_mem.diagnostics.empty() && dup_mem.diagnostics[0].code == "E2004" &&
              dup_mem.project.program.dataTypes.size() == 1 && dup_mem.project.program.dataTypes[0].memberList.size() == 1);

        const auto empty_dt = parse_ez_declarations(bad_m, {
            {"src/e.type.ez", EzFileKind::DataTypes,
             ".版本 2\n.数据类型 正常结构\n    .成员 甲, 整数型\n.数据类型 \n    .成员 孤立成员, 文本型\n"},
        });
        CHECK(empty_dt.project.program.dataTypes.size() == 1 &&
              empty_dt.project.program.dataTypes[0].memberList.size() == 1 &&
              empty_dt.project.program.dataTypes[0].memberList[0].name == "甲");
    }

    // load_ez_project_for_compile 同样拦截重名 .数据类型 并记录 DataType 声明位置
    {
        const auto dt_root = std::filesystem::temp_directory_path() / "easy_lang_dt_bugfix_test";
        std::filesystem::remove_all(dt_root, ec);
        write_file_utf8(dt_root / "dt.eproj",
                        R"({"standard":"easy","name":"DtTest","target":"WinConsole","entry":{"subprogram":"_启动子程序"},"libraries":["ert"]})");
        write_file_utf8(dt_root / "src" / "main.ez", ".版本 2\n.程序集 启动\n.子程序 _启动子程序, 整数型, 公开\n    返回 (0)\n");
        write_file_utf8(dt_root / "src" / "proto_gen" / "user.type.ez",
                        ".版本 2\n.数据类型 用户模型, 公开\n    .成员 编号, 整数型\n");
        EzCompileLoadResult ok_res;
        EzCompileLoadOptions copts;
        copts.require_manifest = true;
        CHECK(load_ez_project_for_compile(dt_root / "dt.eproj", ok_res, copts) && ok_res.ok);
        bool found_dt_loc = false;
        for (const auto& dl : ok_res.decl_locations) {
            if (dl.kind == EzDeclLocation::Kind::DataType && dl.location.file == "src/proto_gen/user.type.ez") {
                found_dt_loc = true;
                break;
            }
        }
        CHECK(found_dt_loc);

        write_file_utf8(dt_root / "src" / "types.type.ez",
                        ".版本 2\n.数据类型 用户模型, 公开\n    .成员 冲突, 文本型\n");
        EzCompileLoadResult dup_res;
        CHECK(!load_ez_project_for_compile(dt_root / "dt.eproj", dup_res, copts) && !dup_res.ok &&
              !dup_res.diagnostics.empty() && dup_res.diagnostics[0].code == "E2003");
        std::filesystem::remove_all(dt_root, ec);
    }

    // 2. 同目录多 .eproj 隔离（alpha.src vs beta.src 与无关兄弟目录）
    const auto alpha_eproj = shared_root / "alpha.eproj";
    const auto beta_eproj = shared_root / "beta.eproj";
    write_file_utf8(alpha_eproj, R"({"standard":"easy","name":"Alpha","target":"WinConsole","sourceDir":"alpha.src","entry":{"subprogram":"_启动子程序"},"libraries":["ert"]})");
    write_file_utf8(beta_eproj, R"({"standard":"easy","name":"Beta","target":"WinConsole","sourceDir":"beta.src","entry":{"subprogram":"_启动子程序"},"libraries":["ert"]})");
    write_file_utf8(shared_root / "alpha.src" / "main.ez", ".版本 2\n.程序集 Alpha启动\n.子程序 _启动子程序, 整数型, 公开\n    返回 (0)\n");
    write_file_utf8(shared_root / "beta.src" / "main.ez", ".版本 2\n.程序集 Beta启动\n.子程序 _启动子程序, 整数型, 公开\n    返回 (1)\n");
    write_file_utf8(shared_root / "beta.src" / "secret.global.ez", ".版本 2\n.全局变量 Beta专属, 整数型, 公开\n");
    write_file_utf8(shared_root / utf8_to_fs_path("图库/rogue.ez"), ".版本 2\n.程序集 外部误扫\n");

    CHECK(resolve_eproj_manifest(shared_root / "alpha.src" / "main.ez") == alpha_eproj);
    CHECK(resolve_eproj_manifest(shared_root / utf8_to_fs_path("图库/rogue.ez")).empty());

    EzCompileLoadResult alpha_res, beta_res, missing_res;
    EzCompileLoadOptions compile_opts;
    compile_opts.require_manifest = true;
    CHECK(load_ez_project_for_compile(alpha_eproj, alpha_res, compile_opts) && alpha_res.ok);
    CHECK(alpha_res.project.program.globals.empty() && alpha_res.project.program.assemblies.size() == 1);
    CHECK(load_ez_project_for_compile(shared_root / "beta.src" / "main.ez", beta_res, compile_opts) && beta_res.ok);
    CHECK(beta_res.manifest_path == beta_eproj && beta_res.project.program.globals[0].name == "Beta专属");
    std::filesystem::create_directories(export_root / "empty_missing", ec);
    CHECK(!load_ez_project_for_compile(export_root / "empty_missing", missing_res, compile_opts) &&
          !missing_res.diagnostics.empty() && missing_res.diagnostics[0].code == "E1002");

    std::filesystem::remove_all(tmp_root, ec);
    std::filesystem::remove_all(export_root, ec);
    std::filesystem::remove_all(shared_root, ec);
}

} // namespace easy_lang_test
