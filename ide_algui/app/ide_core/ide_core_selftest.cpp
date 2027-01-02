#include "ide_core_selftest_common.hpp"
#include "ec_core/ec_formatter.h"
#include "ide_core/ide_pinyin.hpp"
#include "ide_core/ide_text_utils.hpp"
#include <edk/lib_package.hpp>
#include "platform/ec_platform_cpp.h"

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::setvbuf(stderr, nullptr, _IONBF, 0);
    namespace fs = std::filesystem;
    using namespace easycore_ide::core;
    using namespace easycore_ide::core_selftest;

    const char* corpus_dir = nullptr;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--corpus") == 0 && i + 1 < argc) corpus_dir = argv[++i];
    }

    bool ok = true;
    auto req = [&](bool cond, const char* what) {
        std::printf("[easy_ide_core_test] %s: %s\n", cond ? "PASS" : "FAIL", what);
        if (!cond) ok = false;
    };

    std::error_code ec;
    const fs::path tmp = fs::temp_directory_path(ec) / "easy_ide_core_selftest";
    fs::remove_all(tmp, ec);
    fs::create_directories(tmp, ec);

    // 跨平台 OS 抽象：GBK/UTF-8 编解码、执行目录、SHA-256 文件摘要与子进程采集
    {
        const std::string sample = "易语言跨平台测试_ABC_123";
        char gbk[256]{}, back[256]{};
        const size_t gn = ec_codec_from_utf8(sample.data(), sample.size(), EC_CHARSET_GBK, gbk, sizeof(gbk));
        const size_t bn = ec_codec_to_utf8(gbk, gn, EC_CHARSET_GBK, back, sizeof(back));
        req(gn > 0 && bn == sample.size() && std::string(back, bn) == sample, "GBK/UTF-8 编解码往返");

        // 导入长文本自动编码识别（UTF-8 / UTF-8 BOM / UTF-16 LE & BE 含与不含 BOM / UTF-32 BOM / GBK / GB18030）
        {
            std::string enc;
            bool dec_ok = true;
            // 1) 空串 & UTF-8 + CRLF/CR 规范化
            dec_ok = dec_ok && decode_imported_text_file("", &enc).empty() && enc == "UTF-8";
            dec_ok = dec_ok && decode_imported_text_file("第一行\r\n第二行\r第三行", &enc) == "第一行\n第二行\n第三行" &&
                     enc == "UTF-8";
            {
                std::string enc2;
                dec_ok = dec_ok && decode_imported_text_file_owned("", &enc2).empty() &&
                         enc2 == "UTF-8";
                dec_ok = dec_ok && decode_imported_text_file_owned("第一行\r\n第二行\r第三行", &enc2) ==
                                      "第一行\n第二行\n第三行" &&
                         enc2 == "UTF-8";
                dec_ok = dec_ok && decode_imported_text_file_owned(
                                      std::string("\xEF\xBB\xBF", 3) + "易镜常量\r\nOK", &enc2) ==
                                      "易镜常量\nOK" &&
                         enc2 == "UTF-8 BOM";
            }
            // 2) UTF-8 BOM
            const std::string utf8_bom = std::string("\xEF\xBB\xBF", 3) + "易镜常量\r\nOK";
            dec_ok = dec_ok && decode_imported_text_file(utf8_bom, &enc) == "易镜常量\nOK" && enc == "UTF-8 BOM";
            // 3) UTF-16 LE BOM（含代理对 U+1F600 😀）
            const unsigned char u16le_bom_bytes[] = {
                0xFF, 0xFE,             // BOM
                0x2D, 0x4E, 0x87, 0x65, // 中文
                0x3D, 0xD8, 0x00, 0xDE, // 😀 (U+1F600)
                0x0D, 0x00, 0x0A, 0x00, // \r\n
                0x41, 0x00              // A
            };
            const std::string u16le_bom(reinterpret_cast<const char*>(u16le_bom_bytes), sizeof(u16le_bom_bytes));
            dec_ok = dec_ok && decode_imported_text_file(u16le_bom, &enc) == "中文\xF0\x9F\x98\x80\nA" &&
                     enc == "UTF-16 LE BOM";
            // 4) UTF-16 BE BOM
            const unsigned char u16be_bom_bytes[] = {
                0xFE, 0xFF,             // BOM
                0x4E, 0x2D, 0x65, 0x87, // 中文
                0x00, 0x0D, 0x00, 0x0A, // \r\n
                0x00, 0x42              // B
            };
            const std::string u16be_bom(reinterpret_cast<const char*>(u16be_bom_bytes), sizeof(u16be_bom_bytes));
            dec_ok = dec_ok && decode_imported_text_file(u16be_bom, &enc) == "中文\nB" && enc == "UTF-16 BE BOM";
            // 5) 无 BOM UTF-16 LE & BE
            const std::string u16le_nobom = u16le_bom.substr(2);
            const std::string u16be_nobom = u16be_bom.substr(2);
            dec_ok = dec_ok && decode_imported_text_file(u16le_nobom, &enc) == "中文\xF0\x9F\x98\x80\nA" &&
                     enc == "UTF-16 LE";
            dec_ok = dec_ok && decode_imported_text_file(u16be_nobom, &enc) == "中文\nB" && enc == "UTF-16 BE";
            // 6) UTF-32 LE BOM（不得被 FF FE 误判为 UTF-16 LE BOM）& UTF-32 BE BOM
            const unsigned char u32le_bytes[] = {
                0xFF, 0xFE, 0x00, 0x00, // UTF-32 LE BOM
                0x60, 0x4F, 0x00, 0x00, // 你 (U+4F60)
                0x7D, 0x59, 0x00, 0x00, // 好 (U+597D)
                0x21, 0x00, 0x00, 0x00  // !
            };
            const unsigned char u32be_bytes[] = {
                0x00, 0x00, 0xFE, 0xFF, // UTF-32 BE BOM
                0x00, 0x00, 0x4F, 0x60, // 你
                0x00, 0x00, 0x59, 0x7D, // 好
                0x00, 0x00, 0x00, 0x21  // !
            };
            dec_ok = dec_ok &&
                     decode_imported_text_file(
                         std::string_view(reinterpret_cast<const char*>(u32le_bytes), sizeof(u32le_bytes)), &enc) == "你好!" &&
                     enc == "UTF-32 LE BOM";
            dec_ok = dec_ok &&
                     decode_imported_text_file(
                         std::string_view(reinterpret_cast<const char*>(u32be_bytes), sizeof(u32be_bytes)), &enc) == "你好!" &&
                     enc == "UTF-32 BE BOM";
            // 7) GBK 文本（含 CRLF）
            const std::string gbk_src = "你好世界\r\n易语言长文本常量";
            char gbk_buf[256]{};
            const size_t gbk_n = ec_codec_from_utf8(gbk_src.data(), gbk_src.size(), EC_CHARSET_GBK, gbk_buf, sizeof(gbk_buf));
            dec_ok = dec_ok && gbk_n > 0 &&
                     decode_imported_text_file(std::string_view(gbk_buf, gbk_n), &enc) == "你好世界\n易语言长文本常量" &&
                     enc == "GBK";
#ifdef _WIN32
            // 8) GB18030 四字节增补汉字（U+20000 𠀀 = 95 32 82 36）
            const unsigned char gb18030_bytes[] = {0x95, 0x32, 0x82, 0x36, 0x0D, 0x0A, 'O', 'K'};
            dec_ok = dec_ok &&
                     decode_imported_text_file(
                         std::string_view(reinterpret_cast<const char*>(gb18030_bytes), sizeof(gb18030_bytes)), &enc) ==
                         "\xF0\xA0\x80\x80\nOK" &&
                     enc == "GB18030";
            // 9) C1 误判防护：GBK 双字节 C2 81（若误走 UTF-8 会成控制字符 U+0081）必须识别为 GBK
            const unsigned char gbk_c1_bytes[] = {0xC2, 0x81};
            const std::string c1_out = decode_imported_text_file(
                std::string_view(reinterpret_cast<const char*>(gbk_c1_bytes), sizeof(gbk_c1_bytes)), &enc);
            dec_ok = dec_ok && enc == "GBK" && c1_out != std::string("\xC2\x81", 2);
#endif
            req(dec_ok, "长文本导入多编码自动识别（UTF-8/16/32/GBK/GB18030）");
        }

        char exe_dir[1024]{};
        const size_t en = ec_executable_dir(exe_dir, sizeof(exe_dir));
        const fs::path probe = tmp / "sha_probe.txt";
        write_test_file(probe, "abc");
        char sha_hex[65]{};
        req(en > 0 && fs::is_directory(utf8_to_fs_path(std::string(exe_dir, en)), ec) &&
                ec_sha256_file_hex(fs_path_to_utf8(probe).c_str(), sha_hex) != 0 &&
                std::strcmp(sha_hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0,
            "可执行目录查询与 SHA-256 文件摘要");

        std::string out;
        int32_t rc = -1;
        auto on_line = [](const char* line, void* user) {
            if (!line || !user) return;
            auto* s = static_cast<std::string*>(user);
            if (!s->empty()) *s += "\n";
            *s += line;
        };
#ifdef _WIN32
        char comspec[512]{};
        const char* exe = (ec_env_get("ComSpec", comspec, sizeof(comspec)) > 0 && comspec[0])
                              ? comspec : "C:\\Windows\\System32\\cmd.exe";
        const char* cmd[] = {"/c", "echo", "EASY_CORE_PROC_OK", nullptr};
        const int32_t pok = ec_process_run_capture(exe, cmd, nullptr, on_line, &out, &rc);
#else
        const char* cmd[] = {"EASY_CORE_PROC_OK", nullptr};
        const int32_t pok = ec_process_run_capture("/bin/echo", cmd, nullptr, on_line, &out, &rc);
#endif
        req(pok != 0 && rc == 0 && out.find("EASY_CORE_PROC_OK") != std::string::npos, "子进程执行与标准输出采集");
    }

    // 加载真实 ERT + Win32 支持库元数据（禁止离线回退数据）
    CoreLibGuard core_lib, win32_lib;
    {
        SdkMetadataIndex empty_sdk;
        req(empty_sdk.commands().empty() && empty_sdk.types().empty() &&
                empty_sdk.constants().empty() && !empty_sdk.has_live_lib_info(0u),
            "默认 SdkMetadataIndex 为空");

        auto load = [&](CoreLibGuard& lib, const fs::path& file, const char* guid) {
            lib.path_utf8 = fs_path_to_utf8(file);
            char err[256]{};
            lib.handle = ec_dynlib_open(lib.path_utf8.c_str(), err, sizeof(err));
            if (!lib.handle) return false;
            auto get = reinterpret_cast<edk::abi::pfn_get_lib_info_t>(
                ec_dynlib_sym(lib.handle, edk::abi::kFuncNameGetLibInfo));
            lib.info = get ? get() : nullptr;
            return lib.info && lib.info->m_szGuid && edk::runtime::same_id(lib.info->m_szGuid, guid);
        };
        const char* arch_dir = (sizeof(void*) == 8) ? "win64" : "win32";
        std::vector<fs::path> roots;
        char env[4096]{};
        if (ec_env_get("EASY_LIB_DIR", env, sizeof(env)) && env[0]) {
            roots.push_back(utf8_to_fs_path(env));
        } else {
            roots.push_back(fs::current_path() / "libs");
            roots.push_back(fs::current_path() / "lib" / arch_dir);
            roots.push_back(fs::current_path() / "bin" / "libs");
            roots.push_back(fs::current_path() / "bin" / "lib" / arch_dir);
        }
        fs::path resolved = roots.front(), ert_file, win32_file;
        for (const auto& root : roots) {
            const fs::path ce = edk::pkg::find_fne_in_root(root, "ert.fne", arch_dir);
            const fs::path cw = edk::pkg::find_fne_in_root(root, "win32.fne", arch_dir);
            if (!ce.empty() && !cw.empty()) {
                resolved = root; ert_file = ce; win32_file = cw;
                break;
            }
        }
        if (ert_file.empty() || win32_file.empty() ||
            !load(core_lib, ert_file, edk::abi::kErtLibraryGuid) ||
            !load(win32_lib, win32_file, edk::abi::kWin32LibraryGuid)) {
            std::printf("[easy_ide_core_test] FATAL: 无法在 %s 加载 ERT/Win32 支持库\n",
                        fs_path_to_utf8(resolved).c_str());
            return 3;
        }
    }

    SdkMetadataIndex sdk;
    sdk.add_library_metadata(0, core_lib.info, eobjparse::text::Charset::Utf8, core_lib.path_utf8);
    sdk.add_library_metadata(1, win32_lib.info, eobjparse::text::Charset::Utf8, win32_lib.path_utf8);
    req(sdk.has_live_lib_info(0) && sdk.has_live_lib_info(1) &&
            sdk.find_command("到文本") && sdk.find_command("信息框"),
        "加载 ERT 与 Win32 元数据");

    // UTF-8 拼音首字母/全拼/多音字/非 GBK 字符匹配
    req(pinyin_initials_utf8("信息框") == "xxk" && pinyin_full_utf8("信息框") == "xinxikuang" &&
            static_cast<bool>(match_symbol_utf8("重新", {}, "cx")) &&
            static_cast<bool>(match_symbol_utf8("重新", {}, "zx")) &&
            static_cast<bool>(match_symbol_utf8("🚀信息𠮷", {}, "🚀信息")),
        "UTF-8 拼音首字母、全拼、多音字与非 GBK 匹配");

    CoreTestContext ctx{ok, tmp, sdk, core_lib, win32_lib};
    run_core_tests_project_io(ctx);
    run_core_tests_completion(ctx);
    run_core_tests_libraries(ctx);
    run_core_tests_designer_debug_build(ctx);
    run_core_tests_compiler(ctx);
    run_core_tests_attrs_flow(ctx);
    run_core_tests_ai_wave3(ctx);
    run_core_tests_git(ctx);
    ok = ctx.ok;

    // 真实 .e 语料解析与程序集反编译（供 test_matrix.py 调用：保留 --corpus / corpus= / RESULT=PASS）
    if (corpus_dir && corpus_dir[0]) {
        std::vector<fs::path> efiles;
        for (const auto& entry : fs::recursive_directory_iterator(utf8_to_fs_path(corpus_dir), ec)) {
            if (ec || !entry.is_regular_file(ec)) continue;
            const auto ext = entry.path().extension();
            if (ext == ".e" || ext == ".E") efiles.push_back(entry.path());
        }
        std::sort(efiles.begin(), efiles.end());
        size_t parsed_ok = 0, formatted_n = 0;
        for (const auto& ef : efiles) {
            IdeProjectDoc doc;
            std::string err;
            if (!load_project_from_file(fs_path_to_utf8(ef), "", doc, err)) {
                std::printf("  [corpus FAIL] %s: %s\n", fs_path_to_utf8(ef).c_str(), err.c_str());
                continue;
            }
            ++parsed_ok;
            for (size_t ai = 0; ai < doc.raw.program.assemblies.size(); ++ai) {
                if (!ec::core::format_assembly_source(doc.raw, ai, &sdk).empty()) ++formatted_n;
            }
        }
        std::printf("[easy_ide_core_test] corpus=%s parsed=%zu/%zu assemblies_formatted=%zu\n",
                    corpus_dir, parsed_ok, efiles.size(), formatted_n);
        req(!efiles.empty() && parsed_ok == efiles.size() && formatted_n >= parsed_ok, "语料库 .e 解析与反编译");
    }

    fs::remove_all(tmp, ec);
    std::printf("[easy_ide_core_test] RESULT=%s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
