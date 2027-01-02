// Easy (.eproj/.ez/.ui.ez) 工程加载、export-ez 往返、历史 e26 清单兼容、离线 lib.meta.json 与标准 libs/ 目录布局测试

#include <easy_lang/ez_compiler.hpp>
#include <easy_lang/ez_project.hpp>
#include <easy_libmeta/meta_abi_view.hpp>
#include <easy_libmeta/meta_json_io.hpp>
#include <edk/abi.hpp>
#include <edk/platform.hpp>

#include "driver/restore_statements.hpp"
#include "easyc/codegen/compile.hpp"
#include "easyc/config/command_line.hpp"
#include "easyc/config/settings.hpp"
#include "easyc/program/source_map.hpp"
#include "easyc/program/source_offsets.hpp"
#include "easyc/project/ez_bridge.hpp"
#include "easyc/project/support_library.hpp"
#include "easyc/projection/input.hpp"
#include "easyc/rt/offline_meta_loader.hpp"
#include "easyc/rt/support_library_host.hpp"
#include "easyc/semantics/checker.hpp"
#include "easyc/util/text.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace {

namespace fs = std::filesystem;
int g_checks = 0, g_failures = 0;

#define CHECK(cond)                                                          \
    do {                                                                     \
        ++g_checks;                                                          \
        if (!(cond)) {                                                       \
            ++g_failures;                                                    \
            std::cerr << "FAIL " << __LINE__ << ": " << #cond << '\n';       \
        }                                                                    \
    } while (false)

struct TempDir {
    fs::path path;
    explicit TempDir(std::string_view prefix) {
        path = fs::temp_directory_path() / easy_lang::utf8_to_fs_path(
            std::string(prefix) + "_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::error_code ec;
        fs::remove_all(path, ec);
        fs::create_directories(path, ec);
    }
    ~TempDir() { std::error_code ec; fs::remove_all(path, ec); }
};

bool WriteFile(const fs::path& p, std::string_view s) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    f.write(s.data(), static_cast<std::streamsize>(s.size()));
    return f.good();
}

std::string ReadFile(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::ostringstream ss; ss << f.rdbuf(); return ss.str();
}

#if defined(_WIN32)
struct ProcRes { bool ok = false; int code = -1; std::string out; };

ProcRes RunEasycl(const fs::path& exe, const std::vector<std::string>& args) {
    ProcRes r;
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE rd = nullptr, wr = nullptr;
    if (!::CreatePipe(&rd, &wr, &sa, 0)) return r;
    ::SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    auto quote = [](const std::wstring& s) {
        if (s.find_first_of(L" \t\"") == std::wstring::npos && !s.empty()) return s;
        std::wstring q = L"\"";
        for (wchar_t c : s) { if (c == L'"') q += L"\\\""; else q += c; }
        return q + L"\"";
    };
    std::wstring cmd = quote(exe.wstring());
    for (const auto& a : args) cmd += L" " + quote(easyc::text::Utf8ToWide(a));
    STARTUPINFOW si{}; si.cb = sizeof(si); si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = si.hStdError = wr; si.hStdInput = ::GetStdHandle(STD_INPUT_HANDLE);
    PROCESS_INFORMATION pi{};
    const BOOL launched = ::CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    ::CloseHandle(wr);
    if (!launched) { ::CloseHandle(rd); return r; }
    r.ok = true;
    char buf[4096]; DWORD n = 0;
    while (::ReadFile(rd, buf, sizeof(buf), &n, nullptr) && n > 0) r.out.append(buf, n);
    ::CloseHandle(rd);
    ::WaitForSingleObject(pi.hProcess, 60000);
    DWORD code = 1; ::GetExitCodeProcess(pi.hProcess, &code);
    ::CloseHandle(pi.hThread); ::CloseHandle(pi.hProcess);
    r.code = static_cast<int>(code);
    return r;
}
#endif

fs::path EasyclExe() {
#if defined(EASYCL_EXE_PATH)
    fs::path p = easy_lang::utf8_to_fs_path(EASYCL_EXE_PATH);
    std::error_code ec;
    if (fs::is_regular_file(p, ec)) return p;
#endif
    return {};
}

struct MockErtLib {
    edk::abi::arg_info assignA[2]{}, addA[2]{}, retA[1]{}, ifA[1]{};
    edk::abi::cmd_info cmds[54]{};
    edk::abi::lib_info lib{};
    MockErtLib() {
        for (auto& c : cmds) { c.m_szName = "_unused"; c.m_shtCategory = 1; }
        ifA[0].m_dtType = edk::abi::sdt_bool;
        cmds[1].m_szName = "如果真"; cmds[1].m_wReserved = 2; cmds[1].m_nArgCount = 1; cmds[1].m_pBeginArgInfo = ifA;
        retA[0].m_dtType = edk::abi::sdt_all; retA[0].m_dwState = edk::abi::ArgState::DefaultValueEmpty;
        cmds[13].m_szName = "返回"; cmds[13].m_wReserved = 0x000E; cmds[13].m_nArgCount = 1; cmds[13].m_pBeginArgInfo = retA;
        addA[0].m_dtType = addA[1].m_dtType = edk::abi::sdt_all;
        cmds[19].m_szName = "相加"; cmds[19].m_dtRetValType = edk::abi::sdt_int; cmds[19].m_wReserved = 0x0013; cmds[19].m_nArgCount = 2; cmds[19].m_pBeginArgInfo = addA;
        assignA[0].m_dtType = assignA[1].m_dtType = edk::abi::sdt_all;
        cmds[52].m_szName = "赋值"; cmds[52].m_wReserved = 0x001E; cmds[52].m_nArgCount = 2; cmds[52].m_pBeginArgInfo = assignA;
        lib.m_dwLibFormatVer = edk::abi::lib_format_ver;
        lib.m_szGuid = edk::abi::kErtLibraryGuid; lib.m_nMajorVersion = 1;
        lib.m_szName = "系统核心支持库"; lib.m_nLanguage = edk::abi::lang::utf8;
        lib.m_nCmdCount = 54; lib.m_pBeginCmdInfo = cmds;
    }
};

struct ScopedEnv {
    std::string name, prev;
    static void Set(const char* n, const std::string& v) {
#if defined(_WIN32)
        ::SetEnvironmentVariableW(easyc::text::Utf8ToWide(n).c_str(),
                                  v.empty() ? nullptr : easyc::text::Utf8ToWide(v).c_str());
#else
        if (v.empty()) ::unsetenv(n); else ::setenv(n, v.c_str(), 1);
#endif
    }
    ScopedEnv(const char* n, const std::string& v) : name(n), prev(easyc::config::GetEnvUtf8(n)) { Set(n, v); }
    ~ScopedEnv() { Set(name.c_str(), prev); }
};

// 1. 多文件 .ez 工程检查（0 错误与精确 file:line:col 报错）
void TestMultiFileEzProjectCheck() {
    TempDir tmp("easycl_ez1");
    const fs::path manifest = tmp.path / easy_lang::utf8_to_fs_path("多文件测试.eproj");
    const fs::path mainEz = tmp.path / easy_lang::utf8_to_fs_path("src/启动程序集.ez");
    CHECK(WriteFile(manifest, R"({"standard":"easy","name":"多文件测试","target":"WinConsole","libraries":["ert"]})"));
    CHECK(WriteFile(tmp.path / easy_lang::utf8_to_fs_path("src/全局.global.ez"), ".版本 2\n.全局变量 全局计数, 整数型, 公开\n"));
    CHECK(WriteFile(tmp.path / easy_lang::utf8_to_fs_path("src/工具.cls.ez"),
                    ".版本 2\n.程序集 工具, , 公开\n.程序集变量 内部值, 整数型\n"
                    ".子程序 加一, 整数型, 公开\n.参数 输入值, 整数型\n    内部值 ＝ 输入值 ＋ 1\n    返回 (内部值)\n"));
    CHECK(WriteFile(mainEz,
                    ".版本 2\n.程序集 启动程序集\n.子程序 辅助计算, 整数型\n.参数 甲, 整数型\n    返回 (甲 ＋ 1)\n"
                    ".子程序 _启动子程序, 整数型\n.局部变量 助手, 工具\n.局部变量 结果, 整数型\n"
                    "    全局计数 ＝ 41\n    结果 ＝ 助手.加一 (全局计数)\n    结果 ＝ 辅助计算 (结果)\n    返回 (结果)\n"));

    CHECK(easyc::project::IsEzProjectInput(tmp.path) && easyc::project::IsEzProjectInput(manifest) &&
          !easyc::project::IsEzProjectInput(mainEz));

    MockErtLib mock;
    auto runInProcess = [&]() {
        easyc::project::LoadedEzProject loaded;
        CHECK(easyc::project::LoadEzProject(tmp.path, loaded));
        easyc::program::SourceIndex idx;
        for (const auto& h : loaded.project.program.handlers) idx.handlers.try_emplace(h.id);
        easyc::codegen::RestoreSavedStatements(loaded.project.program, loaded.project.resource, {&mock.lib},
                                               eobjparse::text::Charset::Utf8, {}, {}, &idx, &loaded.sourceMap);
        easyc::projection::Input in;
        in.program = &loaded.project.program; in.resource = &loaded.project.resource;
        in.systemInfo = &loaded.project.system; in.userInfo = &loaded.project.user; in.sourceMap = &loaded.sourceMap;
        return std::pair{easyc::semantics::CheckProgram(
            loaded.project.program, eobjparse::text::Charset::Utf8,
            {
                .resource = &loaded.project.resource,
                .savedNames = &loaded.project.names,
                .packages = &loaded.project.packages,
                .systemInfo = &loaded.project.system,
                .compileInput = &in,
                .sourceIndex = &idx,
            }),
            std::pair{std::move(idx), std::move(loaded.sourceMap)}};
    };
    CHECK(runInProcess().first.ok());

    // 在第 11 行注入缺参错误，验证精确 file:line 诊断
    CHECK(WriteFile(mainEz,
                    ".版本 2\n.程序集 启动程序集\n.子程序 辅助计算, 整数型\n.参数 甲, 整数型\n    返回 (甲 ＋ 1)\n"
                    ".子程序 _启动子程序, 整数型\n.局部变量 助手, 工具\n.局部变量 结果, 整数型\n"
                    "    全局计数 ＝ 41\n    结果 ＝ 助手.加一 (全局计数)\n    辅助计算 ()\n    返回 (结果)\n"));
    auto [errRes, maps] = runInProcess();
    CHECK(!errRes.ok());
    CHECK(std::ranges::any_of(errRes.OfSeverity(easyc::Severity::Error), [&](const auto& d) {
        return d.message.find("src/启动程序集.ez:11:") != std::string::npos ||
               easyc::FormatDiagnosticLocation(d, &maps.first, &maps.second).find("src/启动程序集.ez:11:") != std::string::npos;
    }));
#if defined(_WIN32)
    if (const auto exe = EasyclExe(); !exe.empty() && !easyc::rt::FindSupportLibraryDirectory().empty()) {
        const auto cli = RunEasycl(exe, {"check", easy_lang::fs_path_to_utf8(tmp.path)});
        CHECK(cli.ok && cli.code != 0 && cli.out.find("src/启动程序集.ez:11:") != std::string::npos);
    }
#endif
}

// 2. 离线 lib.meta.json / <stem>.meta.json 探测（不启动 sdkprobe）与标准 libs/ 包目录布局
void TestOfflineMetaAndCanonicalLibsLayout() {
    TempDir tmp("easycl_ez2");
    const std::string kGuid = "9A8B7C6D-5E4F-4321-8765-ABCDEF012345";
    easy_libmeta::LibraryMeta meta;
    meta.schema_version = easy_libmeta::kMetaSchemaVersion;
    meta.format_version = edk::abi::lib_format_ver;
    meta.guid = kGuid; meta.name = "鸿蒙传感器"; meta.file_stem = "harmony_sensor";
    meta.version = {2, 1, 5}; meta.requirements = {5, 0, 1, 0}; meta.language = edk::abi::Raw(edk::abi::lang::utf8);
    meta.commands.push_back({.index = 0, .name = "读取加速度计", .english = "ReadAccel",
                             .category = 1, .return_type = edk::abi::sdt_double,
                             .args = {{.name = "轴", .type = edk::abi::sdt_int}}});
    meta.attr_schemas.push_back({.name = "传感器权限", .alias = "SensorPerm", .target_mask = 1u});
    edk::platform::TableSnapshot tbl;
    tbl.lib_os = tbl.default_cmd_os = tbl.default_type_os = edk::platform::Raw(edk::platform::ExtOs::HarmonyOS);
    tbl.overrides.push_back({0u, 0u, 0u, 0u, tbl.lib_os});
    meta.platform_table = tbl;

    // 缺失 .fne 文件时直接由离线元数据文件 meta.json 探测成功
    CHECK(easy_libmeta::save_library_meta_file(tmp.path / "harmony_sensor.meta.json", meta, true));
    const std::string fakeFne = easy_lang::fs_path_to_utf8(tmp.path / "harmony_sensor.fne");
    std::string err;
    const auto info = easyc::rt::ProbeSupportLibrary(fakeFne, err);
    const auto pt = easyc::rt::ProbeLibraryPlatformTable(fakeFne, kGuid, err);
    const auto cmd = easyc::rt::ProbeSupportCommand(fakeFne, kGuid, 0u, err);
    const auto schemas = easyc::rt::ProbeLibraryAttrSchemas(fakeFne, kGuid, err);
    CHECK(info && info->guid == kGuid && info->commandCount == 1 && info->notifyPresent);
    CHECK(pt && edk::platform::HasOs(pt->lib_os, edk::platform::ExtOs::HarmonyOS) && !edk::platform::HasOs(pt->lib_os, edk::platform::ExtOs::Windows));
    CHECK(cmd && cmd->name == "读取加速度计" && schemas && schemas->size() == 1);

    // 标准 libs/<name>/native/win32/<name>.fne + libs/<name>/lib.meta.json 布局优先级与 InstallRoot 还原
    const fs::path root = tmp.path / "tc", libs = root / "libs", ertWin32 = libs / "ert" / "native" / "win32" / "ert.fne";
    const fs::path fakeComp = root / "easycl" / "easycl.exe";
    CHECK(WriteFile(ertWin32, "stub") && WriteFile(fakeComp, "stub") && WriteFile(root / "lib" / "win32" / "ert.fne", "old"));
    easy_libmeta::LibraryMeta ertMeta = meta;
    ertMeta.guid = edk::abi::kErtLibraryGuid; ertMeta.name = "系统核心支持库"; ertMeta.file_stem = "ert";
    ertMeta.version = {1, 2, 0}; ertMeta.commands[0].name = "返回";
    CHECK(easy_libmeta::save_library_meta_file(libs / "ert" / "lib.meta.json", ertMeta, true));
    CHECK(easyc::rt::ProbeSupportLibrary(easy_lang::fs_path_to_utf8(ertWin32), err)->major == 1);

    std::error_code ec;
#if defined(_WIN32)
    CHECK(fs::equivalent(easyc::rt::InstallRootForLibraries(libs), root, ec) &&
          fs::equivalent(easyc::rt::InstallRootForLibraries(ertWin32.parent_path()), root, ec) &&
          fs::equivalent(easyc::rt::InstallRootForLibraries(root / "lib" / "win32"), root, ec));
#endif
    {
        ScopedEnv c1("EASYCORE_CONFIG", ""), c2("EASYCORE_HOME", ""), c3("EASYCORE_LIB_DIR", "");
        std::string src;
        CHECK(fs::equivalent(easyc::config::Utf8ToPath(easyc::config::ResolveSupportLibraryDir(&src, true, fakeComp)), libs, ec));
        ScopedEnv eH("EASYCORE_HOME", easyc::config::PathToUtf8(root));
        CHECK(fs::equivalent(easyc::config::Utf8ToPath(easyc::config::ResolveSupportLibraryDir(&src, true, tmp.path / "x.exe")), libs, ec));
    }
    easyc::config::CommandLine cl; cl.toolchain = easyc::config::PathToUtf8(root);
    CHECK(fs::equivalent(easyc::codegen::SupportLibraryDirectory(cl), libs, ec));

    easyc::program::ProgramModel pm;
    auto& ld = pm.libraries.emplace_back();
    ld.file = "ert"; ld.guid = edk::abi::kErtLibraryGuid; ld.major = 1; ld.wellFormed = true;
    pm.libraryRequirements = {{1, 0, 0}}; pm.libraryRequirementsValid = true;
    const auto rep = easyc::project::InspectSupportLibraries(pm, easyc::config::PathToUtf8(libs), "",
        [](const std::string& p, std::string& e) { return easyc::rt::ProbeSupportLibrary(p, e); });
    CHECK(rep.probed && rep.Loaded() == 1 && fs::equivalent(easyc::config::Utf8ToPath(rep.libraries[0].resolvedPath), ertWin32, ec));

    // 2b. 离线 MetaAbiView + arch_overrides["x64"] 加载与缺失元数据时明确中文诊断（零 LoadLibrary）
    {
        easy_libmeta::LibraryMeta ovMeta = meta;
        ovMeta.file_stem = "netx";
        ovMeta.guid = "11223344-5566-7788-99AA-BBCCDDEEFF00";
        ovMeta.name = "网络扩展";
        ovMeta.commands.front().return_type = edk::abi::sdt_int;
        ovMeta.arch_overrides["x64"].commands.push_back({.index = 0, .return_type = edk::abi::sdt_int64, .args = {}});
        CHECK(easy_libmeta::save_library_meta_file(libs / "netx" / "lib.meta.json", ovMeta, true));

        easyc::rt::OfflineMetaResolveOptions ropts;
        ropts.libraryDir = libs;
        ropts.toolchainRoot = root;
        ropts.fileName = "netx";
        ropts.expectedGuid = ovMeta.guid;
        easyc::rt::OfflineMetaLoadResult loaded;
        CHECK(easyc::rt::LoadOfflineLibraryMeta(ropts, loaded) && loaded.fromDiskMeta);

        const auto view32 = easy_libmeta::MetaAbiView::from_library_meta(loaded.meta, "x86");
        const auto view64 = easy_libmeta::MetaAbiView::from_library_meta(loaded.meta, "x64");
        CHECK(view32.valid() && view64.valid() &&
              view32.data()->m_pBeginCmdInfo[0].m_dtRetValType == edk::abi::sdt_int &&
              view64.data()->m_pBeginCmdInfo[0].m_dtRetValType == edk::abi::sdt_int64);

        // 缺失 lib.meta.json 且禁用外部提取时，返回清晰中文提示 easy_pkg sync-meta
        easyc::rt::OfflineMetaResolveOptions missOpts;
        missOpts.libraryDir = libs;
        missOpts.fileName = "missing_legacy";
        missOpts.allowExternalProbe = false;
        CHECK(WriteFile(libs / "missing_legacy" / "native" / "win32" / "missing_legacy.fne", "MZstub"));
        easyc::rt::OfflineMetaLoadResult missRes;
        CHECK(!easyc::rt::LoadOfflineLibraryMeta(missOpts, missRes) &&
              missRes.error.find("easy_pkg sync-meta") != std::string::npos);
    }
}

// 3. export-ez（目录导出与同目录 *.eproj 导出）往返与 .ui.ez / .win32.bin 加载
void TestExportEzAndUiDsl() {
    CHECK(easyc::config::ParseCommandLine({"export-ez", "in.e", "out"})->command == easyc::config::Command::ExportEz);
    CHECK(!easyc::config::ParseCommandLine({"export-ez", "in.e"}));

    TempDir tmp("easycl_ez3");
#if defined(_WIN32)
    const fs::path fixtureE = easy_lang::utf8_to_fs_path(EASYCL_TESTS_SOURCE_DIR) / "data" / "console_return.e";
    const fs::path exe = EasyclExe();
    if (!exe.empty() && fs::is_regular_file(fixtureE)) {
        const fs::path outDir = tmp.path / "out_ez";
        const auto exp = RunEasycl(exe, {"export-ez", easy_lang::fs_path_to_utf8(fixtureE), easy_lang::fs_path_to_utf8(outDir)});
        CHECK(exp.ok && exp.code == 0);
        const fs::path mPath = easy_lang::find_eproj_in_dir(outDir);
        easy_lang::EzManifest mf; std::string mErr;
        CHECK(!mPath.empty() && easy_lang::load_ez_manifest_file(mPath, mf, &mErr) &&
              mf.standard == "easy" && mf.edition == easy_lang::LanguageEdition::Easy26 &&
              mf.libraries.front().stem == "ert");
        CHECK(ReadFile(mPath).find("\"standard\": \"easy\"") != std::string::npos);
        easyc::project::LoadedEzProject rel;
        CHECK(easyc::project::LoadEzProject(outDir, rel) && !rel.project.program.handlers.empty() && !rel.sourceMap.statements.empty());

        // 同目录显式 *.eproj -> <stem>.eproj + <stem>.src/
        const fs::path coloc = tmp.path / "shared" / easy_lang::utf8_to_fs_path("控制台回环.eproj");
        const auto cExp = RunEasycl(exe, {"export-ez", easy_lang::fs_path_to_utf8(fixtureE), easy_lang::fs_path_to_utf8(coloc)});
        CHECK(cExp.ok && cExp.code == 0 && fs::is_directory(tmp.path / "shared" / easy_lang::utf8_to_fs_path("控制台回环.src")));
        if (!easyc::rt::FindSupportLibraryDirectory().empty()) {
            CHECK(RunEasycl(exe, {"check", easy_lang::fs_path_to_utf8(outDir)}).code == 0);
            CHECK(RunEasycl(exe, {"check", easy_lang::fs_path_to_utf8(coloc)}).code == 0);
        }
    }
#endif

    // *.ui.ez DSL 与 @文件 外部 Win32 二进制属性加载
    const fs::path uiDir = tmp.path / "ui";
    const std::string blob("\x01\x02\x03\x04BLOB", 8);
    CHECK(WriteFile(uiDir / easy_lang::utf8_to_fs_path("界面.eproj"), R"({"standard":"easy","name":"界面","target":"WinForm","libraries":["ert","win32"]})"));
    CHECK(WriteFile(uiDir / easy_lang::utf8_to_fs_path("forms/主窗口.列表1.win32.bin"), blob));
    CHECK(WriteFile(uiDir / easy_lang::utf8_to_fs_path("src/主窗口.ui.ez"),
                    "@后端: win32\n窗口 主窗口 {\n    宽: 640, 高: 480, 可视: 真\n"
                    "    按钮 列表1 { 左: 10, 顶: 20, 宽: 100, 高: 30, @私有数据: @文件(\"forms/主窗口.列表1.win32.bin\") }\n}\n"));
    CHECK(WriteFile(uiDir / easy_lang::utf8_to_fs_path("src/主窗口.win.ez"),
                    ".版本 2\n.程序集 窗口程序集_主窗口\n.子程序 _主窗口_创建完毕\n    返回 ()\n"));
    easy_lang::EzCompileLoadOptions uiOpts;
    uiOpts.resolve_external_type = [](const eobjparse::Project& proj, std::string_view typeName) -> uint32_t {
        for (std::size_t li = 0; li < proj.program.libraries.size(); ++li) {
            if (proj.program.libraries[li].file == "win32" && typeName == "按钮")
                return (static_cast<uint32_t>(li + 1u) << 16u) | 11u;
        }
        return 0u;
    };
    easy_lang::EzCompileLoadResult uiLoaded;
    CHECK(easy_lang::load_ez_project_for_compile(uiDir, uiLoaded, uiOpts) &&
          uiLoaded.project.resource.forms.size() == 1 &&
          uiLoaded.project.resource.forms[0].units.size() == 2 &&
          uiLoaded.project.resource.forms[0].units[1].dataType == 0x0002000Bu &&
          uiLoaded.project.resource.forms[0].units[1].properties.size() == blob.size());

    // 无窗口 .eproj 常量集合必须填充 rawConstantCollection，且公开位为 bit1 (0x02)
    const fs::path modDir = tmp.path / "const_mod";
    CHECK(WriteFile(modDir / easy_lang::utf8_to_fs_path("常量模块.eproj"),
                    R"({"standard":"easy","name":"常量模块","target":"WinModule","libraries":["ert"]})"));
    CHECK(WriteFile(modDir / easy_lang::utf8_to_fs_path("src/consts.const.ez"),
                    ".版本 2\n.常量 公开值, 42, 公开\n.常量 私有值, 7\n"));
    CHECK(WriteFile(modDir / easy_lang::utf8_to_fs_path("src/mod.ez"),
                    ".版本 2\n.程序集 模块集\n.子程序 取值, 整数型, 公开\n    返回 (#公开值)\n"));
    easy_lang::EzCompileLoadResult modLoaded;
    CHECK(easy_lang::load_ez_project_for_compile(modDir, modLoaded) &&
          modLoaded.project.resource.forms.empty() &&
          modLoaded.project.resource.constants.size() == 2 &&
          !modLoaded.project.resource.rawConstantCollection.empty() &&
          (modLoaded.project.resource.constants[0].type & eobjparse::sections::kConstantPublicFlag) != 0u &&
          eobjparse::sections::IsConstantPublic(modLoaded.project.resource.constants[0].type) &&
          !eobjparse::sections::IsConstantPublic(modLoaded.project.resource.constants[1].type));

    // *.eproj 模块引用 reExport（继续公开）往返：JSON 解析/写回 -> ModuleRecord::flags & 1 / hidden / version=2
    const fs::path reDir = tmp.path / "reexport_mod";
    CHECK(WriteFile(reDir / easy_lang::utf8_to_fs_path("转发模块.eproj"),
                    R"({"standard":"easy","name":"转发模块","target":"WinModule","libraries":["ert"],"modules":[{"path":"./sub.ec","alias":"子模块","reExport":true},{"path":"./priv.ec","alias":"内部模块"}]})"));
    CHECK(WriteFile(reDir / easy_lang::utf8_to_fs_path("src/mod.ez"),
                    ".版本 2\n.程序集 转发集\n.子程序 入口, 整数型, 公开\n    返回 (1)\n"));
    easy_lang::EzCompileLoadResult reLoaded;
    CHECK(easy_lang::load_ez_project_for_compile(reDir, reLoaded) &&
          reLoaded.project.moduleRecords.modules.size() == 2 &&
          reLoaded.project.moduleRecords.modules[0].version == 2u &&
          (reLoaded.project.moduleRecords.modules[0].flags & 1u) != 0u &&
          reLoaded.project.moduleRecords.modules[0].hidden &&
          (reLoaded.project.moduleRecords.modules[1].flags & 1u) == 0u &&
          !reLoaded.project.moduleRecords.modules[1].hidden);
    const std::string emittedManifest = easy_lang::write_ez_manifest(reLoaded.manifest);
    CHECK(emittedManifest.find("\"reExport\": true") != std::string::npos);
    easy_lang::EzManifest reparsed;
    std::string parseErr;
    CHECK(easy_lang::parse_ez_manifest(emittedManifest, reparsed, &parseErr) &&
          reparsed.standard == "easy" &&
          reparsed.modules.size() == 2 &&
          reparsed.modules[0].re_export &&
          !reparsed.modules[1].re_export);
}

// 4. 读取历史 "standard": "e26" 工程清单的向后兼容，以及写出统一为 "standard": "easy"
void TestLegacyE26ManifestCompatibility() {
    TempDir tmp("easycl_ez_legacy_e26");
    const fs::path legacyManifest = tmp.path / easy_lang::utf8_to_fs_path("历史工程.eproj");
    CHECK(WriteFile(legacyManifest,
                    R"({"standard":"e26","name":"历史工程","target":"WinConsole","libraries":["ert"]})"));
    CHECK(WriteFile(tmp.path / easy_lang::utf8_to_fs_path("src/启动程序集.ez"),
                    ".版本 2\n.程序集 启动程序集\n.子程序 _启动子程序, 整数型\n    返回 (0)\n"));

    easy_lang::EzManifest mf;
    std::string err;
    CHECK(easy_lang::load_ez_manifest_file(legacyManifest, mf, &err) &&
          mf.standard == "easy" &&
          mf.edition == easy_lang::LanguageEdition::Easy26);

    const std::string rewritten = easy_lang::write_ez_manifest(mf);
    CHECK(rewritten.find("\"standard\": \"easy\"") != std::string::npos &&
          rewritten.find("\"standard\": \"e26\"") == std::string::npos);

    easy_lang::EzCompileLoadResult compileLoaded;
    CHECK(easy_lang::load_ez_project_for_compile(tmp.path, compileLoaded) &&
          compileLoaded.manifest.standard == "easy" &&
          compileLoaded.manifest.edition == easy_lang::LanguageEdition::Easy26);

    easyc::project::LoadedEzProject loaded;
    CHECK(easyc::project::LoadEzProject(tmp.path, loaded) &&
          !loaded.project.program.handlers.empty());

    easy_lang::EzManifest upperMf;
    CHECK(easy_lang::parse_ez_manifest(
              R"({"standard":" E26 ","edition":"e27","name":"版本演进","target":"WinConsole","libraries":["ert"]})",
              upperMf, &err) &&
          upperMf.standard == "easy" &&
          upperMf.edition == easy_lang::LanguageEdition::Easy27);
}

}  // namespace

int main() {
    TestMultiFileEzProjectCheck();
    TestOfflineMetaAndCanonicalLibsLayout();
    TestExportEzAndUiDsl();
    TestLegacyE26ManifestCompatibility();
    std::cout << (g_failures == 0 ? "PASS" : "FAIL") << ": " << (g_checks - g_failures) << '/'
              << g_checks << " checks\n";
    return g_failures == 0 ? 0 : 1;
}
