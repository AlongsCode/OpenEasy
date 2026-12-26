#include "ide_core_selftest_common.hpp"
#include "ec_core/ec_formatter.h"
#include "../../fne_bridge/fne_prop_codec.hpp"
#include "../../fne_bridge/fne_text_codec.hpp"
#include "ide_core/ide_lib_discovery.hpp"
#include "ide_core/ide_lib_hint.hpp"
#include "ide_core/ide_lib_trust.hpp"
#include "ide_core/ide_lib_usage.hpp"
#include "ide_core/ide_settings.hpp"
#include "ide_core/ide_universal_symbols.hpp"
#include "eobjparse/program/statement.hpp"
#include <edk/lib_package.hpp>

#include <unordered_map>
#include <unordered_set>

namespace easycore_ide::core_selftest {

void run_core_tests_libraries(CoreTestContext& ctx) {
    namespace fs = std::filesystem;
    using namespace easycore_ide::core;
    auto req = [&](bool cond, const char* what) { ctx.req(cond, what); };
    const fs::path& tmp = ctx.tmp;
    const SdkMetadataIndex& sdk = ctx.sdk;
    const CoreLibGuard& core_lib = ctx.core_lib;
    std::error_code ec;

    // 窗口组件类型跨槽重定位（ERT 下 Win32 迟绑/迁槽更新外部库签名，旧核心保持绝对引用）
    {
        using edk::runtime::relocate_window_type;
        static_assert(relocate_window_type("0B4337DA651B4b619ACF61334A7E8B47", 0x20010004u, 3) == 0x20040004u);
        static_assert(relocate_window_type("9A3F84D7FDEB4a0486F2711D5104B7F7", 0x10021u, 3) == 0x40021u);
        static_assert(relocate_window_type("unknown", 0x10021u, 3) == 0x10021u);

        SdkMetadataIndex view;
        SdkLibraryInfo core, ext, win;
        core.guid = edk::abi::kErtLibraryGuid;
        ext.guid = "9909FBB013704cfa8FE7E739DB7172DE";
        win.guid = edk::abi::kWin32LibraryGuid;
        SdkCommandMeta cmd; cmd.name = "菜单引用"; cmd.library_slot = 1; cmd.return_type = 0x10003u;
        cmd.args = {SdkArgMeta{0x20010003u}, SdkArgMeta{0x10004u}};
        SdkTypeMeta tp; tp.type_id = 0x20001u; tp.library_slot = 1;
        tp.events.resize(1); tp.events[0].args.resize(1); tp.events[0].args[0].type = 0x10003u;
        view.replace_library_metadata(0, {}, {}, {}, core);
        view.replace_library_metadata(1, {cmd}, {tp}, {}, ext);
        auto check = [&](uint32_t mid) {
            const auto* c = view.find_command_by_id(1, 0);
            const auto* u = view.find_type_by_id(0x20001u);
            return c && u && c->return_type == mid && c->args[0].type == (0x20000000u | mid) &&
                   c->args[1].type == 0x10004u && u->events[0].args[0].type == mid;
        };
        bool ok = check(0x10003u) && !view.find_command(cmd.name);
        view.replace_library_metadata(3, {}, {}, {}, win);
        ok = ok && check(0x40003u) && view.find_command(cmd.name) != nullptr;
        view.remove_library_metadata(3);
        view.replace_library_metadata(2, {}, {}, {}, win);
        ok = ok && check(0x30003u);
        core.guid = edk::abi::kCoreLibraryGuid;
        view.replace_library_metadata(0, {}, {}, {}, core);
        req(ok && check(0x10003u), "Win32 槽位绑定/迁移实时重定位外部库窗口引用");
    }

    // 核心库识别、支持库 settings 往返（保留 libDir / 旧 krnln 归一 ert）与元数据缓存（含 ext_os_mask）
    {
        const bool id_ok = is_core_lib_stem("ert") && is_core_lib_stem("libert.so") &&
            is_core_lib_stem("krnln.fnl") && !is_core_lib_stem("spec.fne") &&
            is_core_lib_guid("{D09F2340818511D396F6AAF844C7E325}") &&
            !is_core_lib_guid("A512548E76954B6E92C21055517615B0") &&
            normalize_core_aware_lib_stem("C:\\proj\\CustomUI.FNL") == "customui";

        const std::string cfg = fs_path_to_utf8(tmp / "support_libs.json");
        write_test_file(tmp / "support_libs.json", R"({"paths":{"libDir":"D:/compiler/lib"}})");
        IdeEditorSettings es; es.font_size = 15;
        std::string err;
        IdeSupportLibSettings ls;
        ls.lib_dir = "D:/e595/lib"; ls.core_lib = "ert.fne"; ls.default_enabled = {"spec", "iext", "spec"};
        bool cfg_ok = save_ide_editor_settings(es, &err, cfg) &&
            load_ide_support_lib_settings(cfg).lib_dir == "D:/compiler/lib" &&
            save_ide_support_lib_settings(ls, &err, cfg);
        const auto ll = load_ide_support_lib_settings(cfg);
        cfg_ok = cfg_ok && ll.lib_dir == "D:/e595/lib" && ll.core_lib == "ert.fne" &&
            ll.default_enabled == std::vector<std::string>{"ert", "spec", "iext"} &&
            load_ide_editor_settings(cfg).font_size == 15;
        ls.lib_dir.clear();
        cfg_ok = cfg_ok && save_ide_support_lib_settings(ls, &err, cfg) &&
            load_ide_support_lib_settings(cfg).lib_dir.empty();
        std::ifstream ifs(utf8_to_fs_path(cfg));
        const std::string txt((std::istreambuf_iterator<char>(ifs)), {});
        IdeSupportLibSettings leg; leg.default_enabled = {"krnln", "spec"};
        const std::string lcfg = fs_path_to_utf8(tmp / "support_libs_leg.json");
        cfg_ok = cfg_ok && txt.contains(R"("libDir": "D:/compiler/lib")") &&
            save_ide_support_lib_settings(leg, &err, lcfg) &&
            load_ide_support_lib_settings(lcfg).default_enabled == std::vector<std::string>{"ert", "spec"};

        const std::string cache_p = fs_path_to_utf8(tmp / "lib_meta_cache.json");
        IdeLibCacheEntry ce;
        ce.sha256 = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
        ce.file_name = "spec.fne"; ce.name = "应用接口支持库"; ce.explain = "调试辅助";
        ce.cmd_count = 21; ce.os_mask = edk::abi::os_win | edk::abi::os_android;
        ce.ext_os_mask = edk::platform::Raw(edk::platform::ExtOs::Windows | edk::platform::ExtOs::HarmonyOS);
        ce.categories = {"系统处理", "内存操作"}; ce.trusted = true;
        std::unordered_map<std::string, IdeLibCacheEntry> cin{{ce.sha256, ce}};
        const bool csave = save_ide_lib_meta_cache(cin, &err, cache_p);
        const auto cout = load_ide_lib_meta_cache(cache_p);
        const auto it = cout.find(ce.sha256);
        req(id_ok && cfg_ok && csave && it != cout.end() && it->second.name == "应用接口支持库" &&
                it->second.trusted && it->second.os_mask == ce.os_mask &&
                it->second.ext_os_mask == ce.ext_os_mask && it->second.categories.size() == 2,
            "核心库识别、支持库设置往返与元数据缓存(含 ExtOs)");
    }

    // 多槽位元数据（签名/悬停/编译/卸载）与支持库提示格式化
    {
        namespace abi = edk::abi;
        SdkMetadataIndex msdk;
        msdk.add_library_metadata(0u, core_lib.info, eobjparse::text::Charset::Gbk, core_lib.path_utf8);
        SdkLibraryInfo li;
        li.slot = 1; li.file_stem = "demoext"; li.name = "演示支持库";
        li.major_ver = 2; li.minor_ver = 5; li.author = "测试作者";
        li.state = abi::Raw(abi::OsFlag::Windows) | abi::Raw(abi::OsFlag::Linux);
        li.categories = {"演示工具"};

        SdkCommandMeta gcmd;
        gcmd.library_slot = 1; gcmd.command_id = 0; gcmd.category = 1;
        gcmd.user_level = static_cast<int16_t>(abi::level::simple);
        gcmd.name = "扩展日志输出"; gcmd.english = "ExtLog"; gcmd.explain = "多参数日志";
        gcmd.return_type = abi::Raw(abi::SystemDataType::Text);
        gcmd.state = abi::Raw(abi::CommandState::AllowAppendNewArg) |
                     static_cast<uint16_t>(abi::Raw(abi::OsFlag::Windows) >> 16);
        {
            SdkArgMeta a0; a0.type = abi::Raw(abi::SystemDataType::Text); a0.state = abi::Raw(abi::ArgState::ReceiveVar); a0.name = "目标"; a0.explain = "变量";
            SdkArgMeta a1; a1.type = abi::Raw(abi::SystemDataType::All); a1.state = abi::Raw(abi::ArgState::DefaultValueEmpty); a1.name = "附加项"; a1.explain = "可追加";
            gcmd.args = {a0, a1};
        }
        gcmd.arg_count = 2;

        SdkCommandMeta mcmd;
        mcmd.library_slot = 1; mcmd.command_id = 1; mcmd.category = -1;
        mcmd.user_level = static_cast<int16_t>(abi::level::secondary);
        mcmd.name = "刷新显示"; mcmd.state = static_cast<uint16_t>(abi::Raw(abi::OsFlag::Windows) >> 16);

        SdkTypeMeta ut; ut.type_id = (2u << 16) | 1u; ut.library_slot = 1;
        ut.name = "演示按钮"; ut.english = "DemoButton"; ut.is_window_unit = true;
        ut.state = abi::Raw(abi::OsFlag::Windows); ut.method_cmd_ids = {1u};
        SdkPropertyMeta p1; p1.member_id = 9; p1.name = "对齐方式";
        p1.prop_kind = static_cast<uint16_t>(abi::PropertyKind::PickInt); p1.pick_options = {"左对齐", "居中"};
        SdkPropertyMeta p2; p2.member_id = 10; p2.name = "状态";
        p2.prop_kind = static_cast<uint16_t>(abi::PropertyKind::PickSpecInt); p2.pick_options = {"10", "空闲"};
        ut.properties = {p1, p2};
        SdkEventMeta ev; ev.name = "被点击"; ev.return_type = abi::Raw(abi::SystemDataType::Bool);
        ev.args = {SdkEventArgMeta{abi::Raw(abi::SystemDataType::Bool), true, "取消默认", ""}};
        ut.events = {ev};

        SdkTypeMeta st; st.type_id = (2u << 16) | 2u; st.library_slot = 1; st.name = "演示结构";
        SdkPropertyMeta el; el.is_element = true; el.name = "缓冲区"; el.array_spec = "16";
        el.element_state = abi::Raw(abi::ElementState::HasDefaultValue); el.default_value = 65;
        st.properties = {el};

        SdkTypeMeta et; et.type_id = (2u << 16) | 3u; et.library_slot = 1; et.name = "颜色枚举"; et.is_enum = true;
        SdkPropertyMeta evm; evm.is_element = true; evm.name = "深红"; evm.default_value = 128;
        et.properties = {evm};

        SdkConstMeta lc; lc.encoded_id = (2u << 16) | 2u; lc.library_slot = 1;
        lc.name = "测试换行符"; lc.const_type = static_cast<int16_t>(abi::ConstType::Text); lc.text_value = "\r\n";

        msdk.replace_library_metadata(1u, {gcmd, mcmd}, {ut, st, et}, {lc}, li);

        CompletionRequest cr; cr.sdk = &msdk; cr.line_utf8 = "扩展日志输出 (\"ok\")"; cr.caret_byte = cr.line_utf8.size() - 1;
        const auto sig = resolve_signature_help(cr);
        HoverTipRequest hr; hr.sdk = &msdk; hr.line_utf8 = cr.line_utf8; hr.hover_byte = 0;
        const auto htip = resolve_ide_hover_tip(hr);

        IdeProjectDoc mdoc; CodeCommitResult mcr;
        bool ok = create_new_project(ProjectTemplateKind::WinConsole, "MultiSlot", {}, mdoc) &&
            commit_assembly_source(mdoc.raw, 0,
                ".版本 2\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n.局部变量 s, 文本型\n"
                "扩展日志输出 (s, #测试换行符)\n返回 (0)\n", msdk, mcr) && mcr.ok;

        const std::string rh = format_lib_root_hint(li, 3, 2, 1);
        const std::string gh = format_lib_command_hint(gcmd, msdk);
        const std::string mh = format_lib_command_hint(mcmd, msdk, ut.name);
        const std::string dh = format_lib_datatype_hint(ut, msdk);
        const std::string eh = format_lib_property_hint(st, st.properties[0], msdk);
        const std::string nh = format_lib_property_hint(et, et.properties[0], msdk);
        const std::string vh = format_lib_event_hint(ut, ut.events[0], msdk);
        const std::string ch = format_lib_constant_hint(lc);

        msdk.remove_library_metadata(1u);
        req(ok && strip_lib_category_prefix("0001流程控制") == "流程控制" &&
                sig.active && sig.variadic && sig.library_name == "演示支持库" && sig.category_name == "演示工具" &&
                htip.active && htip.meta_line.contains("演示支持库 -> 演示工具") &&
                rh.contains("演示支持库 （2.5版）") && rh.contains("测试作者") &&
                gh.contains("只能提供变量") && gh.contains("重复添加") &&
                mh.contains("对象．刷新显示") && dh.contains("0. 左对齐") && dh.contains("10. 空闲") &&
                eh.contains("数组维数定义为：16") && nh.contains("值为128") &&
                vh.contains("，传址。") && ch.contains("字符（13）+字符（10）") &&
                !msdk.has_live_lib_info(1u) && msdk.find_command("扩展日志输出") == nullptr,
            "多槽位元数据签名/悬停/编译/卸载与支持库提示格式化");
    }

    // 支持库目录发现（libs/<pkg>/native/<arch>/ + 平铺回退 + 工程目录缺库回退 + .fnl 优先与核心拦截）
    {
        const fs::path base = tmp / "lib_discovery";
        const fs::path libs = base / "libs", proj_a = base / "proj_a", proj_b = base / "proj_b", flat = base / "flat";
        write_test_file(libs / "ert" / "lib.meta.json", "{}");
        write_test_file(libs / "ert" / "native" / "win32" / "ert.fne", "x86");
        write_test_file(libs / "ert" / "native" / "win64" / "ert.fne", "x64");
        write_test_file(libs / "internet" / "native" / "win32" / "internet.fne", "x86");
        write_test_file(libs / "internet" / "native" / "win32" / "internet.fnl", "x86");
        write_test_file(libs / "fb_pkg" / "native" / "win32" / "fb_pkg.fnl", "x64_reject");
        write_test_file(libs / "fb_pkg" / "native" / "win32" / "fb_pkg.fne", "x86");
        write_test_file(libs / "excl" / "native" / "win32" / "excl.fne", "x86");
        write_test_file(libs / "linux_only" / "native" / "linux-x64-glibc" / "liblinux_only.so", "elf");
        write_test_file(flat / "ert.fne", "x86");
        write_test_file(flat / "shared.fne", "x86");
        write_test_file(flat / "comwrap.npk", "com");

        const auto w32 = discover_directory_libraries(fs_path_to_utf8(libs), false, true, false, false,
                                                      {"excl"}, accept_x86_stub_file, "win32");
        std::unordered_map<std::string, DiscoveredLibFile> by_stem;
        for (const auto& i : w32) by_stem[i.stem_lower] = i;
        const auto lx = discover_directory_libraries(fs_path_to_utf8(libs), false, true, false, true,
                                                     {}, {}, "linux-x64-glibc");
        const auto fl = discover_directory_libraries(fs_path_to_utf8(flat), false, true, true, false,
                                                     {}, accept_x86_stub_file, "win32");
        std::unordered_set<std::string> flat_stems;
        std::unordered_map<std::string, DiscoveredLibFile> fl_map;
        for (const auto& i : fl) { if (!i.is_com) flat_stems.insert(i.stem_lower); fl_map[i.stem_lower] = i; }

        write_test_file(proj_a / "ert.fnl", "x86");
        write_test_file(proj_a / "krnln.fne", "x86");
        write_test_file(proj_a / "shared.fnl", "x86");
        write_test_file(proj_a / "only_fne.fne", "x86");
        write_test_file(proj_a / "proj_both.fne", "x86");
        write_test_file(proj_a / "proj_both.FNL", "x86");
        write_test_file(proj_a / "wrong.fne", "x64_reject");
        write_test_file(proj_b / "b_only.fne", "x86");

        const auto pa = discover_project_fallback_libraries(fs_path_to_utf8(proj_a), fs_path_to_utf8(flat),
                                                            flat_stems, accept_x86_stub_file, false);
        std::unordered_map<std::string, DiscoveredLibFile> pa_map;
        for (const auto& i : pa) pa_map[i.stem_lower] = i;
        const auto pb = discover_project_fallback_libraries(fs_path_to_utf8(proj_b), fs_path_to_utf8(flat),
                                                            flat_stems, accept_x86_stub_file, false);
        const auto same = discover_project_fallback_libraries(fs_path_to_utf8(flat) + "/", fs_path_to_utf8(flat),
                                                              flat_stems, accept_x86_stub_file, false);
        flat_stems.insert("only_fne");
        const auto pa2 = discover_project_fallback_libraries(fs_path_to_utf8(proj_a), fs_path_to_utf8(flat),
                                                             flat_stems, accept_x86_stub_file, false);
        req(edk::pkg::is_package_libs_root(libs) && edk::pkg::has_core_ert(libs, "win32") &&
                by_stem.count("ert") == 0 && by_stem.count("excl") == 0 &&
                by_stem["internet"].file_name == "internet.fnl" &&
                by_stem["fb_pkg"].file_name == "fb_pkg.fne" &&
                lx.size() == 1 && lx[0].file_name == "liblinux_only.so" &&
                fl_map.count("shared") == 1 && fl_map["comwrap"].is_com &&
                pa.size() == 2 && pa_map["only_fne"].from_project_dir &&
                pa_map["proj_both"].file_name == "proj_both.FNL" &&
                pb.size() == 1 && same.empty() && pa2.size() == 1 &&
                are_same_directory_path(fs_path_to_utf8(flat), fs_path_to_utf8(flat) + "/"),
            "包目录/平铺目录/工程回退库发现、.fnl 优先与核心/遮蔽隔离");
    }

    // fne_bridge 清单无 activeCodePage=UTF-8、全代码页/LOGFONTA 编解码与嵌套结构体 @边界编码=GBK
    {
        const fs::path manifest = fs::path(__FILE__).parent_path().parent_path().parent_path() /
                                  "fne_bridge" / "easy_fne_host.manifest";
        std::ifstream mifs(manifest, std::ios::binary);
        const std::string mtxt((std::istreambuf_iterator<char>(mifs)), {});
        bool ok = mtxt.contains("Common-Controls") && !mtxt.contains("activeCodePage");
#ifdef _WIN32
        namespace fc = easycore_ide::fne_codec;
        const std::string gbk_u8 = "你好世界_GBK测试";
        const std::string gbk_b = fc::encode_lib_str(gbk_u8, edk::abi::lang::gbk);
        const std::string big5_u8 = "繁體視窗", sjis_u8 = "テスト項目", w1252_u8 = "Caf\xC3\xA9 \xC2\xA9 2026";
        ok = ok && fc::codepage_of_lang(edk::abi::lang::gbk) == 936u &&
            fc::codepage_of_lang(edk::abi::lang::big5) == 950u &&
            fc::codepage_of_lang(edk::abi::lang::sjis_jp) == 932u &&
            fc::codepage_of_lang(edk::abi::lang::english) == 1252u &&
            fc::codepage_of_lang(edk::abi::lang::utf8) == CP_UTF8 &&
            gbk_b == std::string("\xC4\xE3\xBA\xC3\xCA\xC0\xBD\xE7\x5F\x47\x42\x4B\xB2\xE2\xCA\xD4", 16) &&
            fc::decode_lib_str(gbk_b.c_str(), edk::abi::lang::gbk) == gbk_u8 &&
            fc::decode_lib_str(fc::encode_lib_str(big5_u8, edk::abi::lang::big5).c_str(), edk::abi::lang::big5) == big5_u8 &&
            fc::decode_lib_str(fc::encode_lib_str(sjis_u8, edk::abi::lang::sjis_jp).c_str(), edk::abi::lang::sjis_jp) == sjis_u8 &&
            fc::decode_lib_str(fc::encode_lib_str(w1252_u8, edk::abi::lang::english).c_str(), edk::abi::lang::english) == w1252_u8 &&
            fc::decode_lib_str("🚀UTF8", edk::abi::lang::utf8) == "🚀UTF8";

        fc::UnitFontSpec gf{}, gd{}, ld{};
        gf.family = "微软雅黑"; gf.point_size10 = 120; gf.weight = 700;
        const auto lf_b = fc::encode_logfont_bytes(gf, edk::abi::lang::gbk);
        LOGFONTA lf{}; std::memcpy(&lf, lf_b.data(), sizeof(lf));
        LOGFONTA leg_lf{}; leg_lf.lfHeight = -12; leg_lf.lfWeight = 400;
        std::memcpy(leg_lf.lfFaceName, "\xCB\xCE\xCC\xE5", 5);
        const std::string long_face = "超长中文字体名称测试一二三四五六七八九十";
        const std::string tg = fc::encode_logfont_face(long_face, edk::abi::lang::gbk);
        const std::string tu = fc::encode_logfont_face(long_face, edk::abi::lang::utf8);
        ok = ok && lf.lfCharSet == GB2312_CHARSET &&
            fc::decode_logfont_bytes(lf_b.data(), static_cast<int32_t>(lf_b.size()), edk::abi::lang::gbk, gd) &&
            gd.family == "微软雅黑" &&
            fc::decode_logfont_bytes(reinterpret_cast<const uint8_t*>(&leg_lf), sizeof(leg_lf), edk::abi::lang::utf8, ld) &&
            ld.family == "宋体" && tg.size() < LF_FACESIZE && tu.size() < LF_FACESIZE &&
            fc::is_valid_utf8_win32(tu) && long_face.starts_with(tu);
#endif
        IdeProjectDoc ndoc; CodeCommitResult dt_cr, dll_cr;
        ok = ok && create_new_project(ProjectTemplateKind::WinConsole, "NestedDll", {}, ndoc) &&
            commit_datatypes_source(ndoc.raw, ".版本 2\n.数据类型 内层\n    .成员 标题, 文本型\n.数据类型 外层\n    .成员 子项, 内层\n", sdk, dt_cr) &&
            commit_dll_commands_source(ndoc.raw, ".版本 2\n.DLL命令 调嵌套, 整数型, \"user32.dll\", \"Mock\"\n    .属性 边界编码, GBK\n    .参数 数据, 外层, 传址\n", sdk, dll_cr) &&
            dll_cr.ok;
        req(ok, "fne_bridge 清单、多代码页/LOGFONTA 编解码与嵌套结构体 @边界编码=GBK");
    }

    // NasGetPlatformTable (1055) 扩展平台声明表（HarmonyOS ExtOs 继承、Exclude 覆盖与 IPC 快照）
    {
        namespace abi = edk::abi;
        namespace plat = edk::platform;
        static const plat::platform_override kOv[] = {
            {static_cast<uint32_t>(plat::EntryKind::Command), 1u,
             static_cast<uint32_t>(plat::OverrideMode::Exclude), 0u, plat::Raw(plat::ExtOs::HarmonyOS)},
        };
        static const plat::platform_support_table kTbl = plat::make_table(
            plat::ExtOs::HarmonyOS, plat::ExtOs::HarmonyOS, plat::ExtOs::HarmonyOS,
            plat::TableFlags::DefaultsRequireLegacyAndroid, kOv, 1u);
        struct Notify {
            static abi::notify_ret_t
#ifdef _WIN32
            __stdcall
#endif
            call(abi::NotifyLib msg, abi::notify_param_t, abi::notify_param_t) {
                return msg == abi::NotifyLib::NasGetPlatformTable ? abi::NotifyPtr(&kTbl) : 0u;
            }
        };
        abi::cmd_info cmds[3]{};
        cmds[0].m_szName = "跨端命令"; cmds[0].m_shtCategory = 1;
        cmds[0].m_wState = abi::cmd_os(abi::OsFlag::Windows | abi::OsFlag::Android);
        cmds[1].m_szName = "排除鸿蒙"; cmds[1].m_shtCategory = 1;
        cmds[1].m_wState = abi::cmd_os(abi::OsFlag::Windows | abi::OsFlag::Android);
        cmds[2].m_szName = "仅Win"; cmds[2].m_shtCategory = 1; cmds[2].m_wState = abi::cmd_os(abi::OsFlag::Windows);
        abi::unit_property mp{}; mp.m_szName = "标题"; mp.m_wState = abi::prop_os(abi::OsFlag::Windows | abi::OsFlag::Android);
        abi::event_info2 mev{}; mev.m_szName = "被单击"; mev.m_dwState = abi::EventState::Version2 | abi::event_os(abi::OsFlag::Windows | abi::OsFlag::Android);
        abi::lib_data_type_info mt{}; mt.m_szName = "全平台按钮";
        mt.m_dwState = abi::dt_os(abi::OsFlag::Windows | abi::OsFlag::Android) | abi::DataTypeState::WindowUnit | abi::DataTypeState::UniversalUnit;
        mt.m_nPropertyCount = 1; mt.m_pPropertyBegin = &mp; mt.m_nEventCount = 1; mt.m_pEventBegin = &mev;
        abi::lib_info mlib{}; mlib.m_dwLibFormatVer = abi::lib_format_ver; mlib.m_szGuid = "11223344556677889900aabbccddeeff";
        mlib.m_szName = "鸿蒙库"; mlib.m_nLanguage = abi::lang::utf8;
        mlib.m_dwState = abi::lib_os(abi::OsFlag::Windows | abi::OsFlag::Android);
        mlib.m_nCmdCount = 3; mlib.m_pBeginCmdInfo = cmds; mlib.m_nDataTypeCount = 1; mlib.m_pDataType = &mt;
        mlib.m_pfnNotify = &Notify::call;

        SdkMetadataIndex esdk; esdk.set_ui_kind(edk::runtime::UiKind::AlGui);
        esdk.add_library_metadata(1u, &mlib, eobjparse::text::Charset::Utf8, "ohos.fne");
        const auto* li = esdk.find_library_info(1u);
        const auto* c0 = esdk.find_command_by_id(1u, 0u);
        const auto* c1 = esdk.find_command_by_id(1u, 1u);
        const auto* c2 = esdk.find_command_by_id(1u, 2u);
        const auto* dt0 = esdk.find_type_by_id((2u << 16u) | 1u);

        SdkMetadataIndex ipc;
        SdkLibraryInfo oli; oli.name = "纯鸿蒙"; oli.file_stem = "ohos_only";
        SdkCommandMeta ocmd; ocmd.library_slot = 1; ocmd.category = 1; ocmd.name = "鸿蒙独有";
        plat::TableSnapshot osnap;
        osnap.lib_os = osnap.default_cmd_os = osnap.default_type_os = plat::Raw(plat::ExtOs::HarmonyOS);
        ipc.replace_library_metadata(1u, {ocmd}, {}, {}, oli, {}, osnap);

        req(li && library_supports_os(*li, plat::ExtOs::HarmonyOS) && !library_supports_os(*li, plat::ExtOs::iOS) &&
                c0 && esdk.command_available(*c0, plat::ExtOs::HarmonyOS) &&
                c1 && !esdk.command_available(*c1, plat::ExtOs::HarmonyOS) && esdk.command_available(*c1, plat::ExtOs::Android) &&
                c2 && !esdk.command_available(*c2, plat::ExtOs::HarmonyOS) &&
                dt0 && esdk.type_available(*dt0, plat::ExtOs::HarmonyOS) &&
                is_property_supported_on_os(dt0->properties[0], plat::ExtOs::HarmonyOS) &&
                is_event_supported_on_os(dt0->events[0], plat::ExtOs::HarmonyOS) &&
                format_lib_root_hint(*li, 3, 1, 0).contains("HarmonyOS") &&
                ipc.find_global_command("鸿蒙独有", plat::ExtOs::HarmonyOS) != nullptr &&
                ipc.find_global_command("鸿蒙独有", plat::ExtOs::Windows) == nullptr,
            "NasGetPlatformTable(1055) 扩展平台继承、Exclude 覆盖与 IPC 快照过滤");
    }

    // 支持库使用情况扫描（命令/库常量/全声明位置/Win32 FormUnit/AlGUI JSON 组件）与取消引用阻断诊断
    {
        SdkMetadataIndex usdk;
        SdkLibraryInfo net_li; net_li.slot = 1; net_li.file_stem = "mynet"; net_li.name = "网络扩展支持库";
        SdkCommandMeta cmd_h; cmd_h.library_slot = 1; cmd_h.command_id = 0; cmd_h.category = 1; cmd_h.name = "HTTP读文件";
        SdkTypeMeta t_conn; t_conn.type_id = (2u << 16) | 1u; t_conn.library_slot = 1; t_conn.name = "网络会话";
        SdkTypeMeta t_btn; t_btn.type_id = (2u << 16) | 2u; t_btn.library_slot = 1; t_btn.is_window_unit = true;
        t_btn.state = static_cast<uint32_t>(edk::abi::DataTypeState::WindowUnit); t_btn.name = "超级按钮";
        SdkConstMeta c_ua; c_ua.library_slot = 1; c_ua.encoded_id = (1u << 16) | 2u; c_ua.name = "默认请求头";
        usdk.replace_library_metadata(1u, {cmd_h}, {t_conn, t_btn}, {c_ua}, net_li);

        SdkLibraryInfo un_li; un_li.slot = 2; un_li.file_stem = "unused"; un_li.name = "闲置库";
        usdk.replace_library_metadata(2u, {}, {}, {}, un_li);

        SdkLibraryInfo ch_li; ch_li.slot = 3; ch_li.file_stem = "algui_chart"; ch_li.name = "图表库";
        SdkTypeMeta ch_w; ch_w.type_id = (4u << 16) | 1u; ch_w.library_slot = 3; ch_w.is_window_unit = true;
        ch_w.state = static_cast<uint32_t>(edk::abi::DataTypeState::WindowUnit | edk::abi::DataTypeState::UniversalUnit);
        ch_w.name = "折线图"; ch_w.english = "line_chart";
        usdk.replace_library_metadata(3u, {}, {ch_w}, {}, ch_li);

        eobjparse::Project proj; proj.hasSystemInfo = proj.hasProgram = proj.resource.present = true;
        proj.systemInfo.target = eobjparse::sections::CompileTarget::WindowsForm;
        proj.program.libraries = {
            eobjparse::sections::LibraryDescriptor{.file = "ert", .name = "核心库"},
            eobjparse::sections::LibraryDescriptor{.file = "mynet", .name = net_li.name},
            eobjparse::sections::LibraryDescriptor{.file = "unused", .name = un_li.name},
        };
        eobjparse::ByteWriter sw;
        sw.U8(eobjparse::program::TokenByte(eobjparse::program::Token::CallStatement));
        sw.U32(0u); sw.U16(1u); sw.U16(0u); sw.U32(0u); sw.U32(0u);
        sw.U8(eobjparse::program::TokenByte(eobjparse::program::Token::NoCallTarget));
        sw.U8(eobjparse::program::TokenByte(eobjparse::program::Token::LibraryConstant));
        sw.U32(c_ua.encoded_id);
        sw.U8(eobjparse::program::TokenByte(eobjparse::program::Token::ArgumentsEnd));

        auto mk_var = [](uint32_t id, uint32_t type, const char* name) {
            eobjparse::sections::Variable v; v.id = id; v.type = type; v.name = name;
            return v;
        };
        eobjparse::sections::Assembly a0; a0.id = 0x09010001u; a0.name = "启动程序集";
        a0.variableList.push_back(mk_var(0x15010001u, t_conn.type_id, "程序集会话"));
        eobjparse::sections::Handler h0; h0.id = 0x04010001u; h0.assembly = a0.id; h0.name = "子程序1"; h0.resultType = t_conn.type_id;
        h0.argumentVariables.push_back(mk_var(0x25010001u, t_conn.type_id, "入参"));
        h0.localVariables.push_back(mk_var(0x25010002u, t_conn.type_id, "局部"));
        h0.code.statements = sw.buffer; (void)eobjparse::program::ReindexHandlerBlocks(h0.code);
        a0.members.push_back(h0.id);
        proj.program.assemblies.push_back(a0); proj.program.handlers.push_back(h0);
        proj.program.globals.push_back(mk_var(0x05010001u, t_conn.type_id, "连接"));
        eobjparse::sections::DataType dt; dt.id = 0x41010001u; dt.name = "配置";
        dt.memberList.push_back(mk_var(0x35010001u, t_conn.type_id, "默认连接"));
        proj.program.dataTypes.push_back(dt);
        eobjparse::sections::DllCommand dc; dc.id = 0x0A010001u; dc.name = "发包";
        dc.parameterList.push_back(mk_var(0x45010001u, t_conn.type_id, "句柄"));
        proj.program.dllCommands.push_back(dc);
        eobjparse::sections::Form wf; wf.id = 0x52010001u; wf.name = "主窗口";
        wf.units.push_back({0x06010001u, 0x00010001u, 0, "主窗口"});
        wf.units.push_back({0x16010002u, t_btn.type_id, 0, "按钮1"});
        proj.resource.forms.push_back(wf);

        auto has_hit = [](const std::vector<LibraryUsageHit>& list, std::string_view k, std::string_view sym) {
            return std::any_of(list.begin(), list.end(), [&](const auto& it) { return it.kind == k && it.symbol_name == sym; });
        };
        const auto h1 = find_library_usages(proj, usdk, 1u);
        const auto used = compute_used_library_slots(proj, usdk);
        const std::string msg = format_uncheck_blocked_message("网络扩展支持库", h1);

        eobjparse::Project up; up.hasSystemInfo = up.hasProgram = up.resource.present = true;
        up.systemInfo.target = eobjparse::sections::CompileTarget::UniversalApp;
        up.program.libraries = {proj.program.libraries[0], proj.program.libraries[1], proj.program.libraries[2],
                                eobjparse::sections::LibraryDescriptor{.file = "algui_chart", .name = "图表库"}};
        eobjparse::sections::ResourceConstant rc; rc.id = 0x18010001u; rc.name = "布局";
        rc.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Text;
        rc.decodedValue.text = R"({"version":1,"window":{"title":"主","children":[{"type":"line_chart","name":"趋势图1"}]}})";
        up.resource.constants.push_back(rc);
        eobjparse::sections::Form uf; uf.id = 0x52010001u; uf.name = "主界面";
        uf.units.push_back({0x06010001u, uf.id, 0, "主界面"});
        eobjparse::universal::set_resources(uf, rc.id, 0u, false);
        up.resource.forms.push_back(uf);
        const auto h3 = find_library_usages(up, usdk, 3u);
        const auto u_used = compute_used_library_slots(up, usdk);

        req(has_hit(h1, "函数", "HTTP读文件") && has_hit(h1, "常量", "默认请求头") &&
                has_hit(h1, "组件", "超级按钮") && has_hit(h1, "数据类型", "网络会话") &&
                h1.size() >= 10 && find_library_usages(proj, usdk, 2u).empty() &&
                used.count(1u) == 1 && used.count(2u) == 0 &&
                msg.contains("取消引用失败") && msg.contains("等共 ") &&
                has_hit(h3, "组件", "折线图") && u_used.count(3u) == 1 && u_used.count(2u) == 0,
            "支持库使用扫描(命令/常量/声明/Win32/AlGUI 布局)与取消引用诊断");
    }

    // 统一 SHA-256 支持库信任判据（ert-manifest.json 官方基准、篡改检测、未知库拦截与用户显式授信）
    {
        const fs::path man_dir = tmp / "trust_manifest_test";
        fs::create_directories(man_dir / "libs", ec);
        const std::string spec_sha_up = "FF7A39C1DD29B602686F5F4F93F310B08093EFEBAA90E1A6D046ACB795C95376";
        const std::string spec_sha_lo = normalize_sha256_lower(spec_sha_up);
        const std::string fake_sha    = "1111111111111111111111111111111111111111111111111111111111111111";
        const std::string third_sha   = "2222222222222222222222222222222222222222222222222222222222222222";
        write_test_file(man_dir / "ert-manifest.json",
            std::string(R"([
                {"path":"EasyLens.exe","sha256":"AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"},
                {"path":"ToBeDel/krnln.fne","sha256":"BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB"},
                {"path":"libs/spec/native/win32/spec.fne","sha256":")") + spec_sha_up + R"("}
            ])");
        const auto official = load_official_lib_manifest("", fs_path_to_utf8(man_dir / "libs"));
        std::unordered_map<std::string, IdeLibCacheEntry> cache;
        cache[third_sha].sha256 = third_sha;
        cache[third_sha].name = "自定义库";
        cache[third_sha].cmd_count = 7;
        cache[third_sha].trusted = false;

        const bool st_official = evaluate_library_trust("spec.fne", spec_sha_lo, official, cache) == LibTrustStatus::OfficialManifest;
        const bool st_modified = evaluate_library_trust("spec.fne", fake_sha, official, cache) == LibTrustStatus::UntrustedModified;
        const bool st_unknown  = evaluate_library_trust("custom.fne", third_sha, official, cache) == LibTrustStatus::UntrustedUnknown;
        const bool st_invalid  = evaluate_library_trust("custom.fne", "not-a-sha", official, cache) == LibTrustStatus::UntrustedUnknown;
        const bool granted     = grant_library_sha256_trust(cache, third_sha, "custom.fne", "忽略覆盖名");
        const bool st_trusted  = evaluate_library_trust("custom.fne", third_sha, official, cache) == LibTrustStatus::UserTrusted;
        const bool keep_meta   = cache[third_sha].name == "自定义库" && cache[third_sha].cmd_count == 7 && cache[third_sha].trusted;
        const bool ignore_non_lib = official.hashes.count("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa") == 0u &&
                                    official.hashes.count("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb") == 0u;
        req(!official.empty() && st_official && st_modified && st_unknown && st_invalid &&
                granted && st_trusted && keep_meta && ignore_non_lib,
            "SHA-256 支持库信任判据(官方清单/篡改识别/未知拦截/显式授信保留元数据)");
    }
}

} // namespace easycore_ide::core_selftest
