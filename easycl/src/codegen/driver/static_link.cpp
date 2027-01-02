#include "driver/static_link.hpp"
#include "../../../../tools/toolchain/desktop_paths.hpp"
#include "driver/llvm_debug_map.hpp"
#include "driver/pe_link_utils.hpp"
#include "driver/static_link_internal.hpp"
#include "dynamic_bootstrap_objs.hpp"
#include "easyc/util/text.hpp"
#include <edk/attributes.hpp>
#include <edk/lib_package.hpp>
#include <algorithm>
#include <cstring>
#include <cwctype>
#include <fstream>
#include <map>
#include <set>
#include <span>
#include <sstream>
#include <stdexcept>

namespace easyc::codegen {
namespace {
namespace fs = std::filesystem;
using text::Utf8ToWide;
using namespace link_detail;

void compileProgramIr(const fs::path &stagePath, const std::string &llvmModule,
                      const fs::path &installRoot, const config::TargetSpec &spec, bool debug, bool verbose) {
    {
        std::ofstream ir(stagePath / L"program.ll", std::ios::binary);
        ir.exceptions(std::ios::badbit | std::ios::failbit);
        ir << llvmModule;
        ir.close();
    }
    const fs::path clangExe = resolveClangExecutable(installRoot);
    std::vector<std::wstring> args{
        clangExe.wstring(),
        L"--target=" + Utf8ToWide(spec.clangTriple()),
        debug ? L"-O0" : L"-O2",
        L"-Wno-override-module",
    };
    if (spec.isX86() && llvmModule.find("x86_vectorcallcc") == std::string::npos)
        args.insert(args.end(), {L"-mno-sse", L"-mno-sse2"});
    args.insert(args.end(), {L"-fno-addrsig", L"-c", L"program.ll", L"-o", L"program.obj"});

    std::wstring cmd;
    for (size_t i = 0; i < args.size(); ++i) {
        if (i) cmd += L' ';
        cmd += quoteArg(args[i]);
    }
    runProcess(clangExe, cmd, stagePath, nullptr,
               stagePath / L"clang-output.log", verbose, verbose);
    if (!fs::is_regular_file(stagePath / L"program.obj")) {
        throw std::runtime_error("Clang 编译结束但未生成目标文件 program.obj（所用编译器：" +
                                 text::WideToUtf8(clangExe.wstring()) + "）");
    }
}

fs::path stageOutputFile(const fs::path &stagePath, const config::TargetSpec &spec, const config::CommandLine &line) {
    if (!spec.isDllLike())
        return L"linked.exe";
    fs::create_directory(stagePath / L"image");
    const auto filename = fs::path(Utf8ToWide(line.output)).filename();
    const bool asciiName = std::ranges::all_of(filename.wstring(), [](wchar_t ch) {
        return ch >= 0x20 && ch <= 0x7E;
    });
    return fs::path(L"image") / (asciiName && !filename.empty() ? filename : fs::path(L"linked.dll"));
}

std::map<std::string, std::string> writeDllExportsDef(const fs::path &defPath,
                                                      const EncodedProgram &g,
                                                      const config::TargetSpec &spec) {
    std::map<std::string, std::string> publicExports;
    std::ofstream def(defPath, std::ios::binary);
    def.exceptions(std::ios::badbit | std::ios::failbit);
    def << "EXPORTS\r\n";
    auto formatDefRhs = [&](const char *prefix, size_t i) -> std::string {
        const auto cc = i < g.exportCallingConventions.size()
            ? static_cast<edk::attrs::CallingConvention>(g.exportCallingConventions[i])
            : ((i < g.exportCdecl.size() && g.exportCdecl[i])
                   ? edk::attrs::CallingConvention::Cdecl
                   : edk::attrs::CallingConvention::Default);
        const std::string sym = std::string(prefix) + std::to_string(i);
        if (spec.isWindows() && cc == edk::attrs::CallingConvention::Vectorcall)
            return sym + "@@" + std::to_string(g.exportBytes.at(i));
        if (!spec.usesX86Stdcall())
            return sym;
        switch (cc) {
        case edk::attrs::CallingConvention::Cdecl:
        case edk::attrs::CallingConvention::Thiscall:
            return sym;
        case edk::attrs::CallingConvention::Fastcall:
            return "@" + sym + "@" + std::to_string(g.exportBytes.at(i));
        case edk::attrs::CallingConvention::Default:
        case edk::attrs::CallingConvention::Stdcall:
        default:
            return "_" + sym + "@" + std::to_string(g.exportBytes.at(i));
        }
    };
    if (spec.isEpk()) {
        // 易包 (.epk) 导出均为纯 ASCII 符号（__easy_epk_<hex> 与生命周期钩子），无需回写 PE 导出名。
        def << "\tEasyEpkEnsureStarted\r\n";
        def << "\tEasyEpkShutdown\r\n";
        for (size_t i = 0; i < g.exportNames.size(); ++i) {
            const std::string &name = g.exportNames[i];
            if (name.empty()) continue;
            def << "\t" << name << "=" << formatDefRhs("easy_epk_export_", i) << "\r\n";
        }
        def.close();
        return publicExports;
    }
    for (size_t i = 0; i < g.exportNames.size(); ++i) {
        const std::string &name = g.exportNames[i];
        if (name.empty()) continue;
        // LINK 会对 .def 中的非 ASCII 导出名做转码，先用等长以上 ASCII 占位名，链接后再原样回写归档字节名。
        const std::string label = "easy_public_" + std::to_string(i) + std::string(name.size(), '_');
        publicExports.emplace(label, name);
        def << "\t" << label << "=" << formatDefRhs("easy_export_", i) << "\r\n";
    }
    def.close();
    return publicExports;
}

bool isLegacyVc6Path(const fs::path &p) {
    std::wstring lower = p.wstring();
    for (wchar_t &ch : lower)
        ch = static_cast<wchar_t>(std::towlower(ch));
    return lower.find(L"\\vc98\\") != std::wstring::npos ||
           lower.find(L"/vc98/") != std::wstring::npos ||
           lower.ends_with(L"\\vc98") || lower.ends_with(L"/vc98");
}

std::vector<std::wstring> collectLibraryDependencies(const Libraries &libs, const std::set<u32> &usedLibraries,
                                                     const std::map<u32, fs::path> &libStaticDirs,
                                                     const fs::path &legacyStaticLibDir) {
    std::vector<std::wstring> deps;
    for (size_t i = 0; i < libs.info.size(); ++i) {
        if (!usedLibraries.contains(static_cast<u32>(i))) continue;
        const edk::abi::lib_info *info = libs.info[i];
        if (!info || !info->m_pfnNotify) continue;
        const auto *rawDeps = reinterpret_cast<const char *>(
            info->m_pfnNotify(edk::abi::NotifyLib::GetDependentLibs, 0, 0));
        if (!readablePtr(rawDeps)) continue;
        const fs::path pkgDir = [&]() -> fs::path {
            if (auto it = libStaticDirs.find(static_cast<u32>(i)); it != libStaticDirs.end())
                return it->second;
            return {};
        }();
        const char *p = rawDeps;
        while (*p) {
            const std::string dep(p);
            p += dep.size() + 1;
            const std::wstring wideDep = decodeNarrowToWide(dep);
            const bool bare = dep.find_first_of("\\/:") == std::string::npos;
            if (!pkgDir.empty() && fs::is_regular_file(pkgDir / wideDep)) {
                deps.push_back((pkgDir / wideDep).wstring());
            } else if (!legacyStaticLibDir.empty() && fs::is_regular_file(legacyStaticLibDir / wideDep)) {
                deps.push_back((legacyStaticLibDir / wideDep).wstring());
            } else {
                const fs::path base = !pkgDir.empty() ? pkgDir : legacyStaticLibDir;
                deps.push_back(bare ? wideDep : (base / wideDep).wstring());
            }
        }
    }
    return deps;
}

std::vector<wchar_t> buildWindowsLinkerEnv(const fs::path &installRoot,
                                           const fs::path &linkerPath,
                                           const std::vector<fs::path> &staticLibDirs,
                                           [[maybe_unused]] const fs::path &stagePath,
                                           bool x64,
                                           bool *hasCrtOut = nullptr) {
    namespace dp = openeasy::desktop_paths;
    std::vector<fs::path> libraryDirs;
    auto appendLib = [&](const fs::path &dir) {
        if (dir.empty() || !fs::is_directory(dir)) return;
        const auto absolute = fs::absolute(dir).lexically_normal();
        if (std::ranges::none_of(libraryDirs, [&](const fs::path &other) {
                return _wcsicmp(other.c_str(), absolute.c_str()) == 0;
            }))
            libraryDirs.push_back(absolute);
    };
    auto appendAmbientLibFiltered = [&]() {
        std::wistringstream inherited(getEnvWide(L"LIB"));
        for (std::wstring dir; std::getline(inherited, dir, L';');) {
            if (dir.empty()) continue;
            const fs::path candidate(dir);
            if (isLegacyVc6Path(candidate)) continue;
            appendLib(candidate);
        }
    };
    const auto hasLibrary = [&](const wchar_t *name) {
        return std::ranges::any_of(libraryDirs, [&](const fs::path &dir) {
            return fs::is_regular_file(dir / name);
        });
    };

    // 1) 优先随包下载的 tools/sdk/lib/<arch>
    const fs::path bundledLib = (installRoot / (x64 ? L"tools\\sdk\\lib\\x64" : L"tools\\sdk\\lib\\x86")).lexically_normal();
    if (fs::is_directory(bundledLib))
        appendLib(bundledLib);

    // 2) 仅当显式处于匹配目标架构的 VS 开发者命令行时才优先沿用环境 LIB；
    // 否则先探测现代 MSVC 与 Windows SDK（与 easy_toolchain 共用 desktop_paths.hpp），
    // 再把过滤掉旧 VC98 的环境 LIB 放最后作为后备路径。
    const auto targetArch = getEnvWide(L"VSCMD_ARG_TGT_ARCH");
    const bool explicitMatchingVsCmd = !targetArch.empty() &&
        (x64 ? (_wcsicmp(targetArch.c_str(), L"x64") == 0 || _wcsicmp(targetArch.c_str(), L"amd64") == 0)
             : _wcsicmp(targetArch.c_str(), L"x86") == 0);
    if (explicitMatchingVsCmd)
        appendAmbientLibFiltered();

    if (!hasLibrary(L"libcmt.lib") || !hasLibrary(L"libvcruntime.lib") || !hasLibrary(L"libcpmt.lib")) {
        if (const auto msvc = dp::find_msvc(installRoot, x64, linkerPath); !msvc.libDir.empty())
            appendLib(msvc.libDir);
    }
    if (!hasLibrary(L"kernel32.lib") || !hasLibrary(L"user32.lib") || !hasLibrary(L"libucrt.lib")) {
        if (const auto sdk = dp::find_windows_sdk(installRoot, x64); !sdk.umLibDir.empty()) {
            appendLib(sdk.umLibDir);
            appendLib(sdk.ucrtLibDir);
        }
    }
    if (targetArch.empty())
        appendAmbientLibFiltered();

    for (const auto &dir : staticLibDirs)
        appendLib(dir);
    if (hasCrtOut) {
        *hasCrtOut = hasLibrary(L"libcmt.lib") && hasLibrary(L"libvcruntime.lib") &&
                     hasLibrary(L"libucrt.lib") && hasLibrary(L"kernel32.lib") &&
                     hasLibrary(L"user32.lib");
    }

    std::wstring libEnv;
    for (const auto &dir : libraryDirs) {
        if (!libEnv.empty()) libEnv += L';';
        libEnv += dir.wstring();
    }
    std::wstring pathEnv;
    if (!linkerPath.empty() && linkerPath.has_parent_path())
        pathEnv += linkerPath.parent_path().wstring() + L";";
    pathEnv += getEnvWide(L"PATH");

    // 显式清空 LINK / _LINK_ / LIBPATH，防止宿主机残留的旧 VC6/易语言环境变量向 lld-link 注入额外参数。
    std::map<std::wstring, std::wstring> overrides{
        {L"LIB", libEnv},
        {L"LIBPATH", L""},
        {L"LINK", L""},
        {L"_LINK_", L""},
        {L"PATH", pathEnv},
    };
    return buildChildEnvironment(overrides);
}

edk::bytes finalizeLinkedImage(const fs::path &stageOutputPath,
                               const std::map<std::string, std::string> &publicExports) {
    if (!fs::is_regular_file(stageOutputPath))
        throw std::runtime_error("linker succeeded without producing output image");
    edk::bytes image = readFile(stageOutputPath);
    if (!publicExports.empty())
        FixDllExportNames(image, publicExports);
    return image;
}

LldInvocation resolveLldLinkInvocation(const fs::path &installRoot) {
    const fs::path selfDir = currentExecutableDir();
    const auto clang = openeasy::desktop_paths::find_clang(installRoot, selfDir);
    const auto found = openeasy::desktop_paths::find_lld_link(installRoot, clang.exe, selfDir);
    if (!found.exe.empty())
        return {found.exe, found.prefixArgs};
    throw std::runtime_error("找不到 lld-link.exe 或 lld.exe（Windows 链接器）：请随附到 tools/llvm/bin、加入 PATH 或设 OPENEASY_LLD_LINK。");
}

} // namespace

edk::bytes LinkStaticArchive(const EncodedProgram &g,
                             const config::CommandLine &line,
                             const config::TargetSpec &spec) {
    LinkStageDirectory stage;
    const fs::path installRoot = resolveInstallRoot(line);

    if (spec.isWindows()) {
        compileProgramIr(stage.path, g.llvmModule, installRoot, spec, false, line.verbose);
        const LldInvocation lld = resolveLldLinkInvocation(installRoot);
        std::vector<std::wstring> args = { lld.exe.wstring() };
        args.insert(args.end(), lld.prefixArgs.begin(), lld.prefixArgs.end());
        args.insert(args.end(), {
            L"/lib",
            L"/nologo",
            L"/out:output.lib",
            L"program.obj",
        });
        for (const auto &extra : collectProjectInputs(g, line, spec))
            args.push_back(extra.wstring());
        std::wstring cmd;
        for (size_t i = 0; i < args.size(); ++i) {
            if (i) cmd += L' ';
            cmd += quoteArg(args[i]);
        }
        runProcess(lld.exe, cmd, stage.path, nullptr,
                   stage.path / L"lld-lib.log", line.verbose, line.verbose);
        const fs::path outLib = stage.path / L"output.lib";
        if (!fs::is_regular_file(outLib))
            throw std::runtime_error("lld-link /lib succeeded without producing output.lib");
        auto archive = readFile(outLib);
        if (archive.size() < 8 || std::memcmp(archive.data(), "!<arch>\n", 8) != 0)
            throw std::runtime_error("生成的 Windows 静态库归档格式无效");
        return archive;
    }

    if (spec.isElf())
        return linkElfStaticArchive(stage, g, line, spec, installRoot);

    throw std::runtime_error("暂不支持为目标平台生成静态库归档：" + std::string(spec.clangTriple()));
}

edk::bytes LinkStatic(const EncodedProgram &g, const Libraries &libs,
                      const config::CommandLine &line,
                      const config::TargetSpec &spec,
                      const edk::bytes &icon, const edk::bytes &manifest) {
    LinkStageDirectory stage;
    const fs::path installRoot = resolveInstallRoot(line);
    if (spec.isAndroid())
        return linkAndroid(stage, g, libs, line, spec, installRoot);
    if (spec.isLinux())
        return linkStaticLinuxX64(stage, g, libs, line, spec, installRoot);
    if (!spec.isWindows())
        throw std::runtime_error("暂不支持直接静态链接目标平台：" + std::string(spec.clangTriple()));

    const bool x64 = spec.is64Bit();
    const bool isDll = spec.isDllLike();
    const bool isConsole = g.kind == eobjparse::sections::CompileTarget::WindowsConsole;

    const std::string_view targetSubdir = spec.staticLibSubdir();
    const fs::path legacyStaticLibDir = installRoot / L"static_lib" / Utf8ToWide(targetSubdir);

    // OpenEasy 统一使用自带或工具链管理器定位的 LLVM LLD，不再读取旧版易语言 tools\link.ini，
    // 避免被第三方链接器包装器（如易核 EasyMaxCore / VC6 link.exe）劫持。

    std::vector<fs::path> libResFiles;
    std::vector<fs::path> libStaticFiles;
    std::map<u32, fs::path> libStaticDirBySlot;
    std::vector<fs::path> staticLibDirs;
    auto pushStaticDir = [&](const fs::path &dir) {
        if (dir.empty() || !fs::is_directory(dir)) return;
        const fs::path norm = dir.lexically_normal();
        if (std::ranges::none_of(staticLibDirs, [&](const fs::path &existing) {
                return _wcsicmp(existing.c_str(), norm.c_str()) == 0;
            })) {
            staticLibDirs.push_back(norm);
        }
    };
    for (size_t i = 0; i < libs.files.size(); ++i) {
        if (!g.usedLibraries.contains(static_cast<u32>(i))) continue;
        const auto &file = libs.files[i];
        const std::wstring stem = file.stem().wstring();
        const std::string stemUtf8 = text::WideToUtf8(stem);
        const std::wstring staticName = stem + L"_static.lib";
        auto staticFile = edk::pkg::find_static_lib(installRoot, stemUtf8, targetSubdir, true);
        if (staticFile.empty() || !fs::is_regular_file(staticFile)) {
            const std::string arch = x64 ? "x64" : "x86";
            throw std::runtime_error("支持库 " + stemUtf8 +
                                     " 未提供 Windows " + arch + " 静态链接版本（缺少 " +
                                     text::WideToUtf8(staticName) + "）。");
        }
        libStaticDirBySlot[static_cast<u32>(i)] = staticFile.parent_path();
        pushStaticDir(staticFile.parent_path());
        libStaticFiles.push_back(std::move(staticFile));
        const fs::path resCandidate = edk::pkg::find_static_res(installRoot, stemUtf8, targetSubdir);
        if (!resCandidate.empty() && fs::is_regular_file(resCandidate))
            libResFiles.push_back(resCandidate);
    }
    if (g.usesOdbc) {
        // ERT 已内置全部 ODBC 接口与动态加载 odbc32.dll，
        // 仅当搜索目录中存在独立的 odbcdb_static.lib 时才附加链接。
        const fs::path odbcLib = edk::pkg::find_static_lib(installRoot, "odbcdb", targetSubdir, true);
        if (!odbcLib.empty() && fs::is_regular_file(odbcLib)) {
            pushStaticDir(odbcLib.parent_path());
            libStaticFiles.push_back(odbcLib);
        }
    }
    pushStaticDir(legacyStaticLibDir);

    compileProgramIr(stage.path, g.llvmModule, installRoot, spec, false, line.verbose);
    const edk::bytes resBytes = BuildAppResourceFile(icon, manifest, libResFiles);
    saveBytes(stage.path / L"app.res", {resBytes.data(), resBytes.size()});

    const fs::path relOutput = stageOutputFile(stage.path, spec, line);
    std::map<std::string, std::string> publicExports;
    if (isDll)
        publicExports = writeDllExportsDef(stage.path / L"exports.def", g, spec);

    const auto depLibs = collectLibraryDependencies(libs, g.usedLibraries, libStaticDirBySlot, legacyStaticLibDir);
    const auto projectInputs = collectProjectInputs(g, line, spec);

    fs::path linkerExe;
    std::vector<std::wstring> args;
    std::vector<wchar_t> childEnv;
    const std::vector<wchar_t> *envPtr = nullptr;

    if (x64) {
        const char *startupSource = isDll ? R"C(
extern int EStartup(void);
extern void krnl_ShutdownUserProgram(void);
extern int _DllMainCRTStartup(void *, unsigned long, void *);
static int started;
int EasyStaticDllEntry(void *module, unsigned long reason, void *reserved) {
    if (reason == 0 && started) {
        started = 0;
        krnl_ShutdownUserProgram();
    }
    if (!_DllMainCRTStartup(module, reason, reserved)) return 0;
    if (reason == 1) {
        started = EStartup() != 0;
        return started;
    }
    return 1;
}
)C" : "extern int EStartup(void);\nextern int krnl_RunStaticExe(int (*)(void));\n"
      "int main(void) { return krnl_RunStaticExe(EStartup); }\n";
        saveBytes(stage.path / L"easycl_startup.c",
                  {reinterpret_cast<const unsigned char *>(startupSource), std::strlen(startupSource)});

        const fs::path clangExe = resolveClangExecutable(installRoot);
        const std::wstring startupCmd =
            quoteArg(clangExe.wstring()) +
            L" \"--target=" + Utf8ToWide(spec.clangTriple()) +
            L"\" \"-O2\" \"-fno-addrsig\" \"-c\" \"easycl_startup.c\" \"-o\" \"easycl_startup.obj\"";
        runProcess(clangExe, startupCmd, stage.path, nullptr,
                   stage.path / L"clang-startup.log", line.verbose, line.verbose);

        const LldInvocation lld = resolveLldLinkInvocation(installRoot);
        linkerExe = lld.exe;
        childEnv = buildWindowsLinkerEnv(installRoot, lld.exe, staticLibDirs, stage.path, true);
        envPtr = &childEnv;
        args = {linkerExe.wstring()};
        args.insert(args.end(), lld.prefixArgs.begin(), lld.prefixArgs.end());
        args.insert(args.end(), {L"easycl_startup.obj", L"program.obj"});
    } else {
        const char *startupSource = isDll ? R"C(
extern const void __eapp_info;
extern void krnl_SetStaticEAppInfo(const void *);
extern int EStartup(void);
extern void krnl_ShutdownUserProgram(void);
extern int __stdcall _DllMainCRTStartup(void *, unsigned long, void *);
static int started;
int __stdcall EasyStaticDllEntry(void *module, unsigned long reason, void *reserved) {
    if (reason == 0 && started) {
        started = 0;
        krnl_ShutdownUserProgram();
    }
    if (!_DllMainCRTStartup(module, reason, reserved)) return 0;
    if (reason == 1) {
        krnl_SetStaticEAppInfo(&__eapp_info);
        started = EStartup() != 0;
        return started;
    }
    return 1;
}
)C" : R"C(
extern const void __eapp_info;
extern void krnl_SetStaticEAppInfo(const void *);
extern int EStartup(void);
extern int krnl_RunStaticExe(int (*)(void));
int main(void) {
    krnl_SetStaticEAppInfo(&__eapp_info);
    return krnl_RunStaticExe(EStartup);
}
)C";
        saveBytes(stage.path / L"easycl_startup.c",
                  {reinterpret_cast<const unsigned char *>(startupSource), std::strlen(startupSource)});
        const fs::path clangExe = resolveClangExecutable(installRoot);
        const std::wstring startupCmd =
            quoteArg(clangExe.wstring()) +
            L" \"--target=" + Utf8ToWide(spec.clangTriple()) +
            L"\" \"-O2\" \"-mno-sse\" \"-mno-sse2\" \"-fno-addrsig\" \"-c\" \"easycl_startup.c\" \"-o\" \"easycl_startup.obj\"";
        runProcess(clangExe, startupCmd, stage.path, nullptr,
                   stage.path / L"clang-startup.log", line.verbose, line.verbose);

        const LldInvocation lld = resolveLldLinkInvocation(installRoot);
        linkerExe = lld.exe;
        args = {linkerExe.wstring()};
        args.insert(args.end(), lld.prefixArgs.begin(), lld.prefixArgs.end());
        args.insert(args.end(), {
            (stage.path / L"easycl_startup.obj").wstring(),
            (stage.path / L"program.obj").wstring(),
        });
        childEnv = buildWindowsLinkerEnv(installRoot, linkerExe, staticLibDirs, stage.path, false);
        envPtr = &childEnv;

        for (const auto &libFile : libStaticFiles) args.push_back(libFile.wstring());
        for (const auto &dep : depLibs) args.push_back(dep);
        for (const auto &input : projectInputs) args.push_back(input.wstring());
        args.insert(args.end(), {
            L"kernel32.lib", L"user32.lib", L"gdi32.lib", L"comctl32.lib", L"ws2_32.lib",
            L"userenv.lib", L"bcrypt.lib", L"ntdll.lib", L"synchronization.lib",
            L"winmm.lib", L"msimg32.lib", L"winspool.lib", L"comdlg32.lib",
            L"advapi32.lib", L"shell32.lib", L"ole32.lib", L"oleaut32.lib",
            L"uuid.lib", L"odbc32.lib", L"odbccp32.lib",
            L"libcmt.lib", L"libvcruntime.lib", L"libucrt.lib",
            (stage.path / L"app.res").wstring(),
            L"/nologo",
            L"/OPT:REF",
            L"/OPT:ICF",
            L"/machine:I386",
        });
        if (!line.options.nxCompat)
            args.push_back(L"/nxcompat:no");
        if (projectInputs.empty())
            args.push_back(L"/safeseh");
        for (const auto &dir : staticLibDirs)
            args.push_back(L"/LIBPATH:" + dir.wstring());
        if (isDll) {
            args.insert(args.end(), {
                L"/dll",
                L"/entry:EasyStaticDllEntry@12",
                L"/def:" + (stage.path / L"exports.def").wstring(),
            });
        } else if (isConsole) {
            args.insert(args.end(), {L"/subsystem:console", L"/entry:mainCRTStartup"});
        } else {
            args.insert(args.end(), {L"/subsystem:windows", L"/entry:mainCRTStartup"});
        }
        args.push_back(L"/out:" + (stage.path / relOutput).wstring());
    }

    if (x64) {
        for (const auto &libFile : libStaticFiles) args.push_back(libFile.wstring());
        for (const auto &dep : depLibs) args.push_back(dep);
        for (const auto &input : projectInputs) args.push_back(input.wstring());
        args.insert(args.end(), {
            L"kernel32.lib", L"user32.lib", L"gdi32.lib", L"comctl32.lib", L"ws2_32.lib",
            L"userenv.lib", L"bcrypt.lib", L"ntdll.lib", L"synchronization.lib",
            L"winmm.lib", L"msimg32.lib", L"winspool.lib", L"comdlg32.lib",
            L"advapi32.lib", L"shell32.lib", L"ole32.lib", L"oleaut32.lib",
            L"uuid.lib", L"odbc32.lib", L"odbccp32.lib",
            L"libcmt.lib", L"libvcruntime.lib", L"libucrt.lib",
            L"app.res",
            L"/nologo",
            L"/OPT:REF",
            L"/OPT:ICF",
            L"/machine:x64",
        });
        if (!line.options.nxCompat)
            args.push_back(L"/nxcompat:no");
        for (const auto &dir : staticLibDirs)
            args.push_back(L"/LIBPATH:" + dir.wstring());
        if (isDll) {
            args.insert(args.end(), {
                L"/dll", L"/entry:EasyStaticDllEntry", L"/def:exports.def",
            });
        } else if (isConsole) {
            args.insert(args.end(), {L"/subsystem:console", L"/entry:mainCRTStartup"});
        } else {
            args.insert(args.end(), {L"/subsystem:windows", L"/entry:mainCRTStartup"});
        }
        args.push_back(L"/out:" + relOutput.wstring());
    }

    std::wstring cmd;
    for (size_t i = 0; i < args.size(); ++i) {
        if (i) cmd += L' ';
        cmd += quoteArg(args[i]);
    }

    const fs::path logPath = stage.path / L"link-output.log";
    runProcess(linkerExe, cmd, stage.path, envPtr, logPath, line.verbose, line.verbose);

    return finalizeLinkedImage(stage.path / relOutput, publicExports);
}

edk::bytes LinkDynamic(const EncodedProgram &g, const config::CommandLine &line,
                       const config::TargetSpec &spec,
                       const edk::bytes &icon, const edk::bytes &manifest,
                       edk::bytes *debugPayloadOut) {
    if (!spec.isWindows())
        throw std::runtime_error("动态链接仅支持 Windows 目标。");
    LinkStageDirectory stage;
    const bool x64 = spec.is64Bit();
    const bool debug = debugPayloadOut != nullptr;
    const bool isDll = spec.isDllLike();
    const bool isConsole = g.kind == eobjparse::sections::CompileTarget::WindowsConsole;

    const fs::path installRoot = resolveInstallRoot(line);
    compileProgramIr(stage.path, g.llvmModule, installRoot, spec, debug, line.verbose);

    const std::span<const unsigned char> bootstrap = x64
        ? (isDll ? std::span<const unsigned char>{embedded::kDynamicBootstrapDllX64}
                 : std::span<const unsigned char>{embedded::kDynamicBootstrapExeX64})
        : (isDll ? std::span<const unsigned char>{embedded::kDynamicBootstrapDllX86}
                 : std::span<const unsigned char>{embedded::kDynamicBootstrapExeX86});
    saveBytes(stage.path / L"dyn_bootstrap.obj", bootstrap);

    const edk::bytes resBytes = BuildAppResourceFile(icon, manifest, {});
    saveBytes(stage.path / L"app.res", {resBytes.data(), resBytes.size()});

    const fs::path relOutput = stageOutputFile(stage.path, spec, line);
    std::map<std::string, std::string> publicExports;
    if (isDll)
        publicExports = writeDllExportsDef(stage.path / L"exports.def", g, spec);

    const auto projectInputs = collectProjectInputs(g, line, spec);

    fs::path linkerExe;
    std::vector<std::wstring> args;
    std::vector<wchar_t> childEnv;
    const std::vector<wchar_t> *envPtr = nullptr;

    if (x64) {
        const LldInvocation lld = resolveLldLinkInvocation(installRoot);
        linkerExe = lld.exe;
        bool freestanding = projectInputs.empty();
        if (!freestanding) {
            bool hasCrt = false;
            childEnv = buildWindowsLinkerEnv(installRoot, lld.exe, {}, stage.path, true, &hasCrt);
            if (!hasCrt)
                freestanding = true;
        }
        if (freestanding)
            childEnv = buildChildEnvironment({{L"LIB", L""}, {L"LIBPATH", L""}, {L"LINK", L""}, {L"_LINK_", L""}});
        envPtr = &childEnv;
        args = {linkerExe.wstring()};
        args.insert(args.end(), lld.prefixArgs.begin(), lld.prefixArgs.end());
        args.insert(args.end(), {L"dyn_bootstrap.obj", L"program.obj"});
        for (const auto &input : projectInputs) args.push_back(input.wstring());
        if (freestanding) {
            const struct {
                const wchar_t *name;
                std::span<const unsigned char> contents;
            } imports[] = {
                {L"easy_win64_kernel32.lib", embedded::kWin32Kernel32ImportX64},
                {L"easy_win64_user32.lib", embedded::kWin32User32ImportX64},
                {L"easy_win64_msvcrt.lib", embedded::kWin32MsvcrtImportX64},
                {L"easy_win64_ntdll.lib", embedded::kWin32NtdllImportX64},
            };
            for (const auto &[name, contents] : imports) {
                saveBytes(stage.path / name, contents);
                args.emplace_back(name);
            }
            args.push_back(L"/nodefaultlib");
        } else {
            args.insert(args.end(), {
                L"libcmt.lib", L"libvcruntime.lib", L"libucrt.lib", L"kernel32.lib", L"user32.lib",
            });
        }
        args.insert(args.end(), {
            L"app.res",
            L"/nologo",
            L"/OPT:REF",
            L"/OPT:ICF",
            L"/machine:x64",
        });
        if (!line.options.nxCompat)
            args.push_back(L"/nxcompat:no");
        if (isDll) {
            args.insert(args.end(), {L"/dll", L"/def:exports.def"});
            if (freestanding)
                args.push_back(L"/entry:DllMain");
        } else {
            args.push_back(isConsole ? L"/subsystem:console" : L"/subsystem:windows");
            args.push_back(freestanding ? L"/entry:EasyDynamicExeEntry" : L"/entry:mainCRTStartup");
        }
        args.push_back(L"/out:" + relOutput.wstring());
    } else {
        // Windows x86 动态/调试编译与 x64 一致，统一直接使用 LLD，不读取旧易语言 tools\link.ini。
        const LldInvocation lld = resolveLldLinkInvocation(installRoot);
        linkerExe = lld.exe;
        bool freestanding = projectInputs.empty();
        if (!freestanding) {
            bool hasCrt = false;
            childEnv = buildWindowsLinkerEnv(installRoot, linkerExe, {}, stage.path, false, &hasCrt);
            if (!hasCrt)
                freestanding = true;
        }
        if (freestanding) {
            std::map<std::wstring, std::wstring> overrides{
                {L"LIB", L""}, {L"LIBPATH", L""}, {L"LINK", L""}, {L"_LINK_", L""},
            };
            if (!linkerExe.empty() && linkerExe.has_parent_path())
                overrides[L"PATH"] = linkerExe.parent_path().wstring() + L";" + getEnvWide(L"PATH");
            childEnv = buildChildEnvironment(overrides);
        }
        envPtr = &childEnv;

        args = {linkerExe.wstring()};
        args.insert(args.end(), lld.prefixArgs.begin(), lld.prefixArgs.end());
        args.insert(args.end(), {
            (stage.path / L"dyn_bootstrap.obj").wstring(),
            (stage.path / L"program.obj").wstring(),
        });
        for (const auto &input : projectInputs) args.push_back(input.wstring());
        if (freestanding) {
            const struct {
                const wchar_t *name;
                std::span<const unsigned char> contents;
            } imports[] = {
                {L"easy_win32_kernel32.lib", embedded::kWin32Kernel32ImportX86},
                {L"easy_win32_user32.lib", embedded::kWin32User32ImportX86},
                {L"easy_win32_msvcrt.lib", embedded::kWin32MsvcrtImportX86},
                {L"easy_win32_ntdll.lib", embedded::kWin32NtdllImportX86},
            };
            for (const auto &[name, contents] : imports) {
                saveBytes(stage.path / name, contents);
                args.emplace_back((stage.path / name).wstring());
            }
            args.push_back(L"/nodefaultlib");
        } else {
            args.insert(args.end(), {
                L"libcmt.lib", L"libvcruntime.lib", L"libucrt.lib", L"kernel32.lib", L"user32.lib",
            });
        }
        args.insert(args.end(), {
            (stage.path / L"app.res").wstring(),
            L"/nologo",
            L"/OPT:REF",
            L"/OPT:ICF",
            L"/machine:I386",
        });
        if (!line.options.nxCompat)
            args.push_back(L"/nxcompat:no");
        if (projectInputs.empty())
            args.push_back(L"/safeseh");
        if (isDll) {
            args.insert(args.end(), {L"/dll", L"/def:" + (stage.path / L"exports.def").wstring()});
            if (freestanding)
                args.push_back(L"/entry:DllMain@12");
        } else {
            args.push_back(isConsole ? L"/subsystem:console" : L"/subsystem:windows");
            args.push_back(freestanding ? L"/entry:EasyDynamicExeEntry" : L"/entry:mainCRTStartup");
        }
        args.push_back(L"/out:" + (stage.path / relOutput).wstring());
    }

    std::wstring cmd;
    for (size_t i = 0; i < args.size(); ++i) {
        if (i) cmd += L' ';
        cmd += quoteArg(args[i]);
    }

    const fs::path logPath = stage.path / L"link-output.log";
    runProcess(linkerExe, cmd, stage.path, envPtr, logPath, line.verbose, line.verbose);

    edk::bytes image = finalizeLinkedImage(stage.path / relOutput, publicExports);
    if (debugPayloadOut) {
        const auto obj = readFile(stage.path / L"program.obj");
        *debugPayloadOut = BuildLlvmDebugPayload(obj, image, g);
    }
    return image;
}

} // namespace easyc::codegen
