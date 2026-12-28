// 配置 JSON 往返、兼容兜底、便携路径隔离与 libs/ 包优先级测试
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include "easyc/config/settings.hpp"

#if defined(_WIN32)
#include <windows.h>
#endif

namespace {

namespace fs = std::filesystem;
using namespace easyc::config;

void SetEnv(const char* name, const std::string& value) {
#if defined(_WIN32)
    const std::wstring w = Utf8ToPath(name).wstring();
    ::SetEnvironmentVariableW(w.c_str(), value.empty() ? nullptr : Utf8ToPath(value).wstring().c_str());
#else
    if (value.empty()) ::unsetenv(name);
    else ::setenv(name, value.c_str(), 1);
#endif
}

struct ScopedEnv {
    std::string name, previous;
    ScopedEnv(const char* n, const std::string& v) : name(n), previous(GetEnvUtf8(n)) { SetEnv(n, v); }
    ~ScopedEnv() { SetEnv(name.c_str(), previous); }
};

void TouchFile(const fs::path& path) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary | std::ios::trunc) << "stub";
}

constexpr const char* kCompilerName =
#if defined(_WIN32)
    "easycl.exe";
#else
    "easycl";
#endif

void TestJsonRoundTripAndCompat() {
    AppSettings orig;
    orig.paths = {"C:/工具链/easy-core", "C:/工具链/bin/easycl.exe", "C:/工具链/runtime/lib",
                  {"D:/模块库/一", "D:/模块库/二"}};
    orig.compiler = {2, 7, false, false, false, false};
    orig.designer = {false, 12, 16, false};
    orig.editor = {"Microsoft YaHei UI", 14, 700, true, 6, false, false, false, true};
    orig.supportLibraries.defaultEnabled = {"iext", "spec", "eAPI"};
    orig.ui = {true, false, true, {true, true, 120, 80, 1400, 900}};

    AppSettings restored;
    std::string err;
    assert(ParseSettingsJson(SerializeSettingsJson(orig), restored, &err) && restored == orig);

    // UTF-8 BOM、未知字段、越界值回退默认、支持库名去重
    const std::string compat =
        "\xEF\xBB\xBF{\"future\":{\"a\":[1,null]},"
        "\"designer\":{\"gridWidth\":0,\"gridHeight\":999,\"extra\":42},"
        "\"editor\":{\"fontFamily\":\"  \",\"fontSize\":2,\"fontWeight\":9999,\"statementLead\":-5},"
        "\"compiler\":{\"noiseLevel\":4},"
        "\"supportLibraries\":{\"defaultEnabled\":[\"  iext \",\"\",\"IEXT\",\"spec\"]}}";
    AppSettings parsed;
    assert(ParseSettingsJson(compat, parsed, &err));
    assert(parsed.compiler.noiseLevel == 4 && parsed.compiler.dllStackCheck);
    assert(parsed.designer.gridWidth == kDefaultGridStep && parsed.designer.gridHeight == kDefaultGridStep);
    assert(parsed.editor.fontFamily == "SimSun" && parsed.editor.fontSize == kDefaultEditorFontSize &&
           parsed.editor.fontWeight == 400 && parsed.editor.statementLead == kDefaultStatementLead);
    assert((parsed.supportLibraries.defaultEnabled == std::vector<std::string>{"iext", "spec"}));
}

void TestPortableEnvAndLibsPrecedence() {
    const fs::path root = fs::temp_directory_path() / "easyc_settings_test_root";
    std::error_code ec;
    fs::remove_all(root, ec);

    const fs::path fakeExe = root / "bin" / "open-easy-core-2026.exe";
    const fs::path fakeCompiler = root / "bin" / "easycl" / kCompilerName;
    const fs::path fakeRuntimeLib = root / "bin" / "lib" / "win32" / "ert.fne";
    TouchFile(fakeExe);
    TouchFile(fakeCompiler);
    TouchFile(fakeRuntimeLib.parent_path() / "krnln.fne");
    TouchFile(root / "old" / "lib" / "win32" / "ert.fne");
    fs::create_directories(root / "config");
    fs::create_directories(root / "ecom");

    {
        ScopedEnv c1("EASYCORE_CONFIG", ""), c2("EASYCORE_HOME", ""), c3("EASYCORE_LIB_DIR", ""),
                  c4("EASYCORE_COMPILER", ""), c5("EASYCORE_MODULE_PATH", ""), c6("EASYC_MODULE_PATH", ""),
                  o1("EASYC_E_DIR", PathToUtf8(root / "old")),
                  o2("OPEN_EASY_E_DIR", PathToUtf8(root / "old"));

        // 便携模式优先 <root>/config/，且不把旧 krnln 或旧环境变量当作 ERT 工具链
        assert(ResolveSettingsPath(fakeExe) == (root / "config" / "settings.json").lexically_normal());
        std::string source;
        assert(ResolveSupportLibraryDir(&source, true, fakeCompiler).empty());

        TouchFile(fakeRuntimeLib);
        assert(fs::equivalent(Utf8ToPath(ResolveSupportLibraryDir(&source, true, fakeExe)),
                              fakeRuntimeLib.parent_path(), ec));
        assert(fs::equivalent(Utf8ToPath(ResolveCompilerPath(&source, fakeExe)), fakeCompiler, ec));

        // settings.json 覆盖
        const fs::path ovDir = root / "custom-override";
        TouchFile(ovDir / "lib" / "ert.fne");
        TouchFile(ovDir / kCompilerName);
        fs::create_directories(ovDir / "mods");
        AppSettings saved;
        saved.paths.libDir = PathToUtf8(ovDir / "lib");
        saved.paths.compiler = PathToUtf8(ovDir / kCompilerName);
        saved.paths.moduleDirs = {PathToUtf8(ovDir / "mods")};
        assert(SaveSettings(saved, nullptr, fakeExe) && LoadSettings(fakeExe) == saved);
        assert(fs::equivalent(Utf8ToPath(ResolveSupportLibraryDir(&source, true, fakeExe)), ovDir / "lib", ec));
        assert(fs::equivalent(Utf8ToPath(ResolveCompilerPath(&source, fakeExe)), ovDir / kCompilerName, ec));
        assert(fs::equivalent(Utf8ToPath(ResolveModuleDirs(fakeExe).front()), ovDir / "mods", ec));

        // 环境变量高于 settings.json
        const fs::path envDir = root / "env-override";
        TouchFile(envDir / "ert.fne");
        TouchFile(envDir / kCompilerName);
        const fs::path envCfg = root / "alt-config" / "custom.json";
        ScopedEnv eLib("EASYCORE_LIB_DIR", PathToUtf8(envDir)),
                  eComp("EASYCORE_COMPILER", PathToUtf8(envDir / kCompilerName)),
                  eCfg("EASYCORE_CONFIG", PathToUtf8(envCfg));
        assert(ResolveSettingsPath(fakeExe) == envCfg.lexically_normal());
        assert(fs::equivalent(Utf8ToPath(ResolveSupportLibraryDir(&source, true, fakeExe)), envDir, ec));
        assert(fs::equivalent(Utf8ToPath(ResolveCompilerPath(&source, fakeExe)), envDir / kCompilerName, ec));
    }

    // 标准单库单目录 libs/ 优先于旧版 lib/win32/
    const fs::path pkgRoot = fs::temp_directory_path() / "easycl_settings_pkg_test"; fs::remove_all(pkgRoot, ec);
    const fs::path pkgComp = pkgRoot / "easycl" / kCompilerName;
    TouchFile(pkgComp);
    TouchFile(pkgRoot / "libs" / "ert" / "native" / "win32" / "ert.fne");
    TouchFile(pkgRoot / "lib" / "win32" / "ert.fne");
    {
        ScopedEnv c1("EASYCORE_CONFIG", ""), c2("EASYCORE_HOME", ""), c3("EASYCORE_LIB_DIR", ""),
                  c4("OPENEASY_CONFIG", ""), c5("OPENEASY_HOME", ""), c6("OPENEASY_LIB_DIR", "");
        std::string source;
        assert(fs::equivalent(Utf8ToPath(ResolveSupportLibraryDir(&source, true, pkgComp)), pkgRoot / "libs", ec));
        assert(fs::equivalent(Utf8ToPath(ResolveHomeDir(&source, pkgComp)), pkgRoot, ec));

        // 随附 libs/ 优先于历史遗留 EASYCORE_HOME，防旧装劫持新安装目录
        const fs::path legacyRoot = fs::temp_directory_path() / "easycl_settings_legacy_root"; fs::remove_all(legacyRoot, ec);
        TouchFile(legacyRoot / "libs" / "ert" / "native" / "win32" / "ert.fne");
        {
            ScopedEnv legacyHome("EASYCORE_HOME", PathToUtf8(legacyRoot));
            assert(fs::equivalent(Utf8ToPath(ResolveSupportLibraryDir(&source, true, pkgComp)), pkgRoot / "libs", ec));
            assert(fs::equivalent(Utf8ToPath(ResolveHomeDir(&source, pkgComp)), pkgRoot, ec));
        }

        // OPENEASY_HOME 生效且高于历史 EASYCORE_HOME
        const fs::path openRoot = fs::temp_directory_path() / "easycl_settings_openeasy_root"; fs::remove_all(openRoot, ec);
        TouchFile(openRoot / "libs" / "ert" / "native" / "win32" / "ert.fne");
        {
            ScopedEnv oeHome("OPENEASY_HOME", PathToUtf8(openRoot)),
                      legacyHome("EASYCORE_HOME", PathToUtf8(legacyRoot));
            assert(fs::equivalent(Utf8ToPath(ResolveSupportLibraryDir(&source, true, pkgComp)), openRoot / "libs", ec));
            assert(fs::equivalent(Utf8ToPath(ResolveHomeDir(&source, pkgComp)), openRoot, ec));

            // portable 标记彻底锁定当前便携目录，屏蔽 OPENEASY_HOME 与 OPENEASY_LIB_DIR
            TouchFile(pkgRoot / "portable");
            ScopedEnv oeLib("OPENEASY_LIB_DIR", PathToUtf8(openRoot / "libs"));
            assert(fs::equivalent(Utf8ToPath(ResolveSupportLibraryDir(&source, true, pkgComp)), pkgRoot / "libs", ec));
            assert(fs::equivalent(Utf8ToPath(ResolveHomeDir(&source, pkgComp)), pkgRoot, ec));
            fs::remove(pkgRoot / "portable", ec);
        }
        fs::remove_all(openRoot, ec);
        fs::remove_all(legacyRoot, ec);
    }
    fs::remove_all(pkgRoot, ec);
    fs::remove_all(root, ec);
}

}  // namespace

int main() {
    TestJsonRoundTripAndCompat();
    TestPortableEnvAndLibsPrecedence();
    std::cout << "settings_tests PASS\n";
    return 0;
}
