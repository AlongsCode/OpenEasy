#include "ide_core_selftest_common.hpp"
#include "ec_core/ec_formatter.h"
#include "ide_core/ide_pinyin.hpp"
#include <edk/lib_package.hpp>
#include "platform/ec_platform_cpp.h"

int main(int argc, char** argv) {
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

    // 加载真实 ERT + Win32 支持库元数据（禁止离线兜底）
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
    ok = ctx.ok;

    // 真实 .e 语料解析与程序集反编译（test_matrix.py 契约：保留 --corpus / corpus= / RESULT=PASS）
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
