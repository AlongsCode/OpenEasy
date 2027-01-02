#include "driver/static_link_internal.hpp"
#include "../../../../tools/toolchain/android_paths.hpp"
#include "driver/android_aar.hpp"
#include "easyc/util/text.hpp"
#include <edk/lib_package.hpp>
#include <cstring>
#include <stdexcept>

namespace easyc::codegen::link_detail {
namespace {
namespace fs = std::filesystem;
using text::Utf8ToWide;

edk::bytes packageAndroidLibrary(const fs::path &stage, const std::string &cls,
                                 std::wstring_view abi, bool verbose) {
    const auto write = [&](const fs::path &file, const std::string &value) {
        saveBytes(file, {reinterpret_cast<const u8 *>(value.data()), value.size()});
    };
    const auto jdk = openeasy::android_paths::jdk_home();
    if (jdk.empty())
        throw std::runtime_error("导出 Android AAR 需要 JDK 17+，请在工具链管理器中安装，或设置 JAVA_HOME。");
    const auto run = [&](const wchar_t *name, const std::wstring &args) {
        const auto tool = jdk / L"bin" / name;
        runProcess(tool, quoteArg(tool.wstring()) + L" " + args, stage, nullptr,
                   stage / L"aar-build.log", verbose, verbose);
    };
    const auto archive = stage / L"aar";
    const auto jni = archive / L"jni" / abi;
    fs::create_directories(jni);
    fs::rename(stage / L"linked.so", jni / ("liboe_" + cls + ".so"));
    write(archive / L"AndroidManifest.xml",
          "<manifest xmlns:android=\"http://schemas.android.com/apk/res/android\" "
          "package=\"org.alongscode.openeasy.library." + cls + "\">\n"
          "    <uses-sdk android:minSdkVersion=\"28\"/>\n</manifest>\n");
    const auto keep = "-keep class org.alongscode.openeasy.lib." + cls;
    write(archive / L"proguard.txt", keep + " { *; }\n" + keep + "$* { *; }\n");
    run(L"javac.exe", L"-encoding UTF-8 -proc:none --release 8 -classpath . -d classes " + Utf8ToWide(cls) + L".java");
    const std::wstring create = L"--create --date=2020-01-01T00:00:00Z --no-manifest --file ";
    run(L"jar.exe", create + L"aar/classes.jar -C classes .");
    run(L"jar.exe", create + L"library.aar -C aar .");
    return readFile(stage / L"library.aar");
}

} // namespace

// Android 由宿主调用导出的 C 入口。目标库独立存放，禁止扫描 Windows 和 glibc 目录。
edk::bytes linkAndroid(const LinkStageDirectory &stage, const EncodedProgram &program,
                       const Libraries &libs, const config::CommandLine &line,
                       const config::TargetSpec &spec, const fs::path &root) {
    const bool arm64 = spec.arch == config::TargetArch::Arm64;
    const bool armv7a = spec.arch == config::TargetArch::Armv7a;
    const bool x64 = spec.arch == config::TargetArch::X64;
    const std::wstring_view abi = arm64 ? L"arm64-v8a" : (armv7a ? L"armeabi-v7a" : L"x86_64");
    const std::string_view targetSubdir = spec.staticLibSubdir();
    std::vector<fs::path> archives;
    std::vector<fs::path> javaAdapters, nativeRecords;
    bool usesAlGui = false;
    for (const auto slot : program.usedLibraries) {
        if (slot >= libs.files.size() || libs.files[slot].empty())
            throw std::runtime_error("Android 支持库缺少声明，库号 " + std::to_string(slot));
        if (slot < libs.info.size() && libs.info[slot] && libs.info[slot]->m_szGuid &&
            !_stricmp(libs.info[slot]->m_szGuid, edk::abi::kAlGuiLibraryGuid))
            usesAlGui = true;
        // Java EDK 的 FNE 只提供签名。只编译程序实际引用的库，普通 Android 原生库仍走静态链接。
        const auto stem = libs.files[slot].stem();
        const std::string stemUtf8 = text::WideToUtf8(stem.wstring());
        const auto java = edk::pkg::find_android_bundle_dir(root, stemUtf8);
        if (slot < libs.info.size() && libs.info[slot] &&
            (edk::abi::Raw(libs.info[slot]->m_dwState) & edk::abi::os_all) == edk::abi::os_android &&
            !java.empty() && fs::is_regular_file(java / L"manifest.json")) {
            if (!fs::is_regular_file(java / L"adapter.cpp") || !fs::is_regular_file(java / L"library.jar"))
                throw std::runtime_error("请重新安装 Java 支持库：" + stemUtf8);
            javaAdapters.push_back(java / L"adapter.cpp");
            continue;
        }
        // Native libraries may use the same dependency record for manifest-only
        // requirements. They never need the Java bridge or an additional JAR.
        if (program.androidLibrary.empty() && !java.empty()) {
            const auto record = java / L"native.cpp";
            if (fs::is_regular_file(record))
                nativeRecords.push_back(record);
        }
        const auto file = edk::pkg::find_static_lib(root, stemUtf8, targetSubdir, false);
        if (file.empty() || !fs::is_regular_file(file)) {
            const fs::path expected = root / L"libs" / stem / L"native" /
                                      Utf8ToWide(targetSubdir) / (L"lib" + stem.wstring() + L"_static.a");
            throw std::runtime_error("缺少 Android 目标静态库：" + text::WideToUtf8(expected.wstring()));
        }
        archives.push_back(file);
    }
    namespace paths = openeasy::android_paths;
    bool forced{};
    const auto ndk = paths::ndk_home(root, paths::sdk_home(), forced);
    if (ndk.empty() || !paths::complete_ndk(ndk, arm64, x64, armv7a))
        throw std::runtime_error(forced ? "指定的 Android NDK 不完整，请检查 ANDROID_NDK_HOME、ANDROID_NDK_ROOT 或 tools/android-ndk。"
                                        : "未找到完整的 Android NDK，请在工具链管理器中安装，或设置 ANDROID_NDK_HOME。");
    const auto clang = fs::absolute(ndk) / L"toolchains/llvm/prebuilt/windows-x86_64/bin/clang++.exe";
    const auto write = [&](const wchar_t *name, std::string_view text) {
        saveBytes(stage.path / name, {reinterpret_cast<const u8 *>(text.data()), text.size()});
    };
    write(L"program.ll", program.llvmModule);
    const auto &cls = program.androidLibrary;
    if (!cls.empty()) {
        if (usesAlGui || !javaAdapters.empty() || !program.dllIds.empty())
            throw std::runtime_error("AAR 不支持依赖 AlGUI 宿主、Java EDK 或外部 DLL 命令的子程序。");
        const auto sources = android_aar::generate(program);
        write((Utf8ToWide(cls) + L".java").c_str(), sources.java);
        write(L"easy_android.cpp", sources.cpp);
        write(L"android.map", "{ global: JNI_OnLoad; JNI_OnUnload; local: *; };\n");
    } else {
        write(L"easy_android.cpp", R"CPP(
extern "C" int EStartup();
extern "C" int krnl_RunStaticExe(int (*)());
extern "C" __attribute__((visibility("default"))) int easy_android_main() {
    return krnl_RunStaticExe(EStartup);
}
)CPP");
        write(L"android.map", "{ global: easy_android_main; Java_org_alongscode_openeasy_*; JNI_OnLoad*; JNI_OnUnload*; local: *; };\n");
    }
    std::wstring cmd = quoteArg(clang.wstring());
    cmd += L" --target=" + Utf8ToWide(spec.clangTriple());
    if (arm64 || armv7a) cmd += L" -Wl,--pack-dyn-relocs=none";
    cmd += L" -shared -fPIC -O2 -ffunction-sections -fdata-sections -Wno-override-module"
           L" -Wl,--no-undefined,--gc-sections,--version-script=android.map";
    if (!armv7a) cmd += L",-z,max-page-size=16384";
    cmd += L" -static-libstdc++ easy_android.cpp program.ll -Wl,--start-group";
    if (!cls.empty()) {
        const auto sdk = root / L"tools/java-edk";
        if (!fs::is_regular_file(sdk / L"bridge/aar.hpp"))
            throw std::runtime_error("工具链缺少 AAR 导出头文件，请重新同步发行目录。");
        cmd += L" -Wl,-soname,liboe_" + Utf8ToWide(cls) + L".so -std=c++17 -I" +
               quoteArg((sdk / L"include").wstring()) + L" -I" + quoteArg((sdk / L"bridge").wstring());
    }
    if (usesAlGui)
        cmd += L" -Wl,-u,Java_org_alongscode_openeasy_MainActivity_create";
    if (line.sourceDebugToken) {
        const auto runtime = root / L"tools/source_debug/runtime.cpp";
        if (!fs::is_regular_file(runtime))
            throw std::runtime_error("工具链缺少 Android 源码调试运行时，请重新同步发行目录。");
        cmd += L" -std=c++17 -DOE_DEBUG_TOKEN=" + text::Utf8ToWide(*line.sourceDebugToken)
             + L" " + quoteArg(runtime.wstring());
    }
    if (!javaAdapters.empty()) {
        const auto sdk = root / L"tools/java-edk";
        if (!fs::is_regular_file(sdk / L"bridge/bridge.cpp"))
            throw std::runtime_error("工具链缺少 Java EDK 桥接源码，请重新同步发行目录。");
        cmd += L" -std=c++17 -I" + quoteArg((sdk / L"include").wstring())
             + L" -I" + quoteArg((sdk / L"bridge").wstring())
             + L" " + quoteArg((sdk / L"bridge/bridge.cpp").wstring());
        for (const auto &file : javaAdapters)
            cmd += L" " + quoteArg(file.wstring());
    }
    for (const auto &file : nativeRecords)
        cmd += L" " + quoteArg(file.wstring());
    for (const auto &extra : collectProjectInputs(program, line, spec))
        cmd += L" " + quoteArg(extra.wstring());
    for (const auto &file : archives)
        cmd += L" " + quoteArg(file.wstring());
    cmd += L" -Wl,--end-group -ljnigraphics -landroid -llog -ldl -lm -o linked.so";
    runProcess(clang, cmd, stage.path, nullptr, stage.path / L"android-link.log",
               line.verbose && !line.sourceDebugToken, line.verbose);
    auto image = readFile(stage.path / L"linked.so");
    // ELF64 (arm64/x86_64) 或 ELF32 (armeabi-v7a)、little-endian、ET_DYN，架构应与所选 Android ABI 一致。
    const u8 expectedClass = armv7a ? 1u : 2u;
    const u16 expectedMachine = arm64 ? 183u : (armv7a ? 40u : 62u);
    const u16 gotMachine = image.size() >= 20
        ? static_cast<u16>(static_cast<u16>(image[18]) | (static_cast<u16>(image[19]) << 8))
        : 0u;
    if (image.size() < 52 || std::memcmp(image.data(), "\x7f" "ELF", 4) ||
        image[4] != expectedClass || image[5] != 1 ||
        image[16] != 3 || image[17] || gotMachine != expectedMachine)
        throw std::runtime_error("Android 链接产物不是指定架构的 ELF 共享库。");
    if (!cls.empty()) return packageAndroidLibrary(stage.path, cls, abi, line.verbose);
    return image;
}

} // namespace easyc::codegen::link_detail
