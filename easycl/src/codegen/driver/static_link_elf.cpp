#include "driver/static_link_internal.hpp"
#include "../../../../tools/toolchain/desktop_paths.hpp"
#include "easyc/util/text.hpp"
#include <edk/lib_package.hpp>
#include <algorithm>
#include <cstring>
#include <fstream>
#include <stdexcept>

namespace easyc::codegen::link_detail {
namespace {
namespace fs = std::filesystem;
using text::Utf8ToWide;

LldInvocation resolveLldElfInvocation(const fs::path &clangExe, const fs::path &installRoot) {
    const auto found = openeasy::desktop_paths::find_lld_elf(installRoot, clangExe, currentExecutableDir());
    if (!found.exe.empty())
        return {found.exe, found.prefixArgs};
    throw std::runtime_error("找不到 ld.lld.exe 或 lld.exe（Linux ELF 交叉链接器）：请随附到 tools/llvm/bin、加入 PATH 或设 OPENEASY_LLD。");
}

fs::path resolveLinuxSysrootDir(const fs::path &installRoot, const config::TargetSpec &spec) {
    const std::string_view targetSubdir = spec.staticLibSubdir();
    const auto dir = edk::pkg::find_sysroot_dir(installRoot, targetSubdir);
    for (const auto *file : {L"libc.so", L"libc.so.6", L"Scrt1.o"}) {
        if (!fs::is_regular_file(dir / file))
            throw std::runtime_error("Linux x64 工具链缺少 " + text::WideToUtf8((dir / file).wstring()));
    }
    const fs::path ertArchive = edk::pkg::find_static_lib(installRoot, "ert", targetSubdir, false);
    if (ertArchive.empty() || !fs::is_regular_file(ertArchive)) {
        const fs::path expected =
            installRoot / L"libs" / L"ert" / L"native" / Utf8ToWide(targetSubdir) / L"libert_static.a";
        throw std::runtime_error("Linux x64 工具链缺少 " + text::WideToUtf8(expected.wstring()));
    }
    return dir;
}

std::vector<std::string> extractElfDefinedSymbols(const edk::bytes &obj, u8 expectedClass, u16 expectedMachine) {
    auto rd16 = [&](size_t off) -> u16 {
        if (off + 2 > obj.size()) throw std::runtime_error("ELF 目标文件意外截断");
        return static_cast<u16>(static_cast<u16>(obj[off]) | (static_cast<u16>(obj[off + 1]) << 8));
    };
    auto rd32 = [&](size_t off) -> u32 {
        if (off + 4 > obj.size()) throw std::runtime_error("ELF 目标文件意外截断");
        return static_cast<u32>(obj[off]) |
               (static_cast<u32>(obj[off + 1]) << 8) |
               (static_cast<u32>(obj[off + 2]) << 16) |
               (static_cast<u32>(obj[off + 3]) << 24);
    };
    auto rd64 = [&](size_t off) -> u64 {
        return static_cast<u64>(rd32(off)) | (static_cast<u64>(rd32(off + 4)) << 32);
    };

    if (obj.size() < 52 || std::memcmp(obj.data(), "\x7f" "ELF", 4) != 0 ||
        obj[4] != expectedClass || obj[5] != 1)
        throw std::runtime_error("ELF 静态库目标文件头不匹配指定架构");
    const u16 eType = rd16(16);
    const u16 eMachine = rd16(18);
    if (eType != 1u || eMachine != expectedMachine)
        throw std::runtime_error("ELF 静态库目标文件不是指定架构的 ET_REL 可重定位目标");

    std::vector<std::string> symbols;
    const bool is64 = (expectedClass == 2u);
    const u64 shoff = is64 ? rd64(40) : static_cast<u64>(rd32(32));
    const u16 shentsize = is64 ? rd16(58) : rd16(46);
    u64 shnum = is64 ? rd16(60) : rd16(48);
    if (shoff == 0 || shentsize < (is64 ? 64u : 40u))
        return symbols;
    if (shnum == 0)
        shnum = is64 ? rd64(static_cast<size_t>(shoff + 32)) : static_cast<u64>(rd32(static_cast<size_t>(shoff + 20)));
    if (shoff > obj.size() || shnum > (obj.size() - shoff) / shentsize)
        throw std::runtime_error("ELF 节表越界");

    for (u64 i = 0; i < shnum; ++i) {
        const size_t sh = static_cast<size_t>(shoff + i * shentsize);
        const u32 shType = rd32(sh + 4);
        if (shType != 2u) continue; // SHT_SYMTAB
        const u64 symOff = is64 ? rd64(sh + 24) : static_cast<u64>(rd32(sh + 16));
        const u64 symSize = is64 ? rd64(sh + 32) : static_cast<u64>(rd32(sh + 20));
        const u32 strIdx = is64 ? rd32(sh + 40) : rd32(sh + 24);
        const u64 entSize = is64 ? rd64(sh + 56) : static_cast<u64>(rd32(sh + 36));
        const u64 minEnt = is64 ? 24u : 16u;
        if (entSize < minEnt || strIdx >= shnum) continue;
        if (symOff > obj.size() || symSize > obj.size() - symOff) continue;

        const size_t strSh = static_cast<size_t>(shoff + static_cast<u64>(strIdx) * shentsize);
        const u64 strOff = is64 ? rd64(strSh + 24) : static_cast<u64>(rd32(strSh + 16));
        const u64 strSize = is64 ? rd64(strSh + 32) : static_cast<u64>(rd32(strSh + 20));
        if (strOff > obj.size() || strSize > obj.size() - strOff) continue;

        const u64 count = symSize / entSize;
        for (u64 s = 0; s < count; ++s) {
            const size_t entry = static_cast<size_t>(symOff + s * entSize);
            const u32 stName = rd32(entry);
            const u8 stInfo = is64 ? obj[entry + 4] : obj[entry + 12];
            const u16 stShndx = is64 ? rd16(entry + 6) : rd16(entry + 14);
            const u8 bind = stInfo >> 4;
            if ((bind != 1u && bind != 2u && bind != 10u) || stShndx == 0u || stName == 0u || stName >= strSize)
                continue;
            const size_t namePos = static_cast<size_t>(strOff + stName);
            const size_t maxLen = static_cast<size_t>(strSize - stName);
            const void *nul = std::memchr(obj.data() + namePos, '\0', maxLen);
            const size_t len = nul ? static_cast<size_t>(static_cast<const u8 *>(nul) - (obj.data() + namePos)) : maxLen;
            if (len > 0)
                symbols.emplace_back(reinterpret_cast<const char *>(obj.data() + namePos), len);
        }
    }
    return symbols;
}

edk::bytes buildElfStaticArchive(std::string_view memberName, const edk::bytes &obj,
                                 u8 expectedClass, u16 expectedMachine) {
    const auto symbols = extractElfDefinedSymbols(obj, expectedClass, expectedMachine);
    auto appendHeader = [](edk::bytes &out, std::string_view name, std::string_view mode, size_t size) {
        char hdr[60];
        std::memset(hdr, ' ', sizeof(hdr));
        const size_t nlen = std::min<size_t>(name.size(), 16u);
        std::memcpy(hdr, name.data(), nlen);
        hdr[16] = '0'; // mtime
        hdr[28] = '0'; // uid
        hdr[34] = '0'; // gid
        std::memcpy(hdr + 40, mode.data(), std::min<size_t>(mode.size(), 8u));
        const std::string sz = std::to_string(size);
        if (sz.size() > 10u) throw std::runtime_error("归档成员体积超出 GNU ar 头上限");
        std::memcpy(hdr + 48, sz.data(), sz.size());
        hdr[58] = '`';
        hdr[59] = '\n';
        out.insert(out.end(), reinterpret_cast<const u8 *>(hdr), reinterpret_cast<const u8 *>(hdr) + 60);
    };
    auto appendBe32 = [](edk::bytes &out, u32 v) {
        out.push_back(static_cast<u8>((v >> 24) & 0xFFu));
        out.push_back(static_cast<u8>((v >> 16) & 0xFFu));
        out.push_back(static_cast<u8>((v >> 8) & 0xFFu));
        out.push_back(static_cast<u8>(v & 0xFFu));
    };

    edk::bytes archive;
    const char magic[8] = {'!', '<', 'a', 'r', 'c', 'h', '>', '\n'};
    archive.insert(archive.end(), reinterpret_cast<const u8 *>(magic), reinterpret_cast<const u8 *>(magic) + 8);

    if (!symbols.empty()) {
        size_t strBytes = 0;
        for (const auto &s : symbols) strBytes += s.size() + 1u;
        const size_t symtabSize = 4u + 4u * symbols.size() + strBytes;
        const size_t symtabPadded = symtabSize + (symtabSize & 1u);
        const size_t memberOffset = 8u + 60u + symtabPadded;
        if (memberOffset > 0xFFFFFFFFu)
            throw std::runtime_error("归档符号表偏移超出 32 位 ar 索引范围");
        appendHeader(archive, "/", "0", symtabSize);
        appendBe32(archive, static_cast<u32>(symbols.size()));
        for (size_t i = 0; i < symbols.size(); ++i)
            appendBe32(archive, static_cast<u32>(memberOffset));
        for (const auto &s : symbols) {
            archive.insert(archive.end(), reinterpret_cast<const u8 *>(s.data()),
                           reinterpret_cast<const u8 *>(s.data()) + s.size());
            archive.push_back(0u);
        }
        if (symtabSize & 1u)
            archive.push_back('\n');
    }

    const std::string memberField = std::string(memberName) + "/";
    appendHeader(archive, memberField, "100644", obj.size());
    archive.insert(archive.end(), obj.begin(), obj.end());
    if (obj.size() & 1u)
        archive.push_back('\n');
    return archive;
}

} // namespace

edk::bytes linkStaticLinuxX64(const LinkStageDirectory &stage, const EncodedProgram &g,
                              const Libraries &libs, const config::CommandLine &line,
                              const config::TargetSpec &spec, const fs::path &installRoot) {
    {
        std::ofstream ir(stage.path / L"program.ll", std::ios::binary);
        ir.exceptions(std::ios::badbit | std::ios::failbit);
        ir << g.llvmModule;
        ir.close();
    }
    const fs::path clangExe = resolveClangExecutable(installRoot);
    const LldInvocation lld = resolveLldElfInvocation(clangExe, installRoot);
    const fs::path sysrootDir = resolveLinuxSysrootDir(installRoot, spec);

    const std::wstring targetTriple = Utf8ToWide(spec.clangTriple());
    const std::wstring picFlag = L" \"-fPIC\"";

    const std::wstring irCmd =
        quoteArg(clangExe.wstring()) +
        L" \"--target=" + targetTriple + L"\"" + picFlag +
        L" \"-O2\" \"-Wno-override-module\" \"-fno-addrsig\""
        L" \"-ffunction-sections\" \"-fdata-sections\" \"-c\" \"program.ll\" \"-o\" \"program.o\"";
    runProcess(clangExe, irCmd, stage.path, nullptr,
               stage.path / L"clang-linux-ir.log", line.verbose, line.verbose);

    const char *startupSource = spec.isEpk() ? R"C(
extern int EStartup(void);
extern void krnl_ShutdownUserProgram(void);
static int g_epk_started = 0;
void EasyEpkEnsureStarted(void) {
    if (!g_epk_started) {
        g_epk_started = 1;
        EStartup();
    }
}
void EasyEpkShutdown(void) {
    if (g_epk_started) {
        g_epk_started = 0;
        krnl_ShutdownUserProgram();
    }
}
)C" : "extern int EStartup(void);\nextern int krnl_RunStaticExe(int (*)(void));\n"
      "int main(void) { return krnl_RunStaticExe(EStartup); }\n";
    saveBytes(stage.path / L"easycl_startup.c",
              {reinterpret_cast<const unsigned char *>(startupSource), std::strlen(startupSource)});

    const std::wstring startupCmd =
        quoteArg(clangExe.wstring()) +
        L" \"--target=" + targetTriple + L"\"" + picFlag +
        L" \"-O2\" \"-fno-addrsig\" \"-c\" \"easycl_startup.c\" \"-o\" \"easycl_startup.o\"";
    runProcess(clangExe, startupCmd, stage.path, nullptr,
               stage.path / L"clang-linux-startup.log", line.verbose, line.verbose);

    std::vector<std::wstring> args = { lld.exe.wstring() };
    args.insert(args.end(), lld.prefixArgs.begin(), lld.prefixArgs.end());
    if (spec.isEpk()) {
        // 仅导出易包生命周期钩子与 __easy_epk_* 符号，避免内部运行时符号与宿主冲突。
        const char *versionScript =
            "{\n"
            "  global:\n"
            "    EasyEpkEnsureStarted;\n"
            "    EasyEpkShutdown;\n"
            "    __easy_epk_*;\n"
            "  local:\n"
            "    *;\n"
            "};\n";
        saveBytes(stage.path / L"exports.map",
                  {reinterpret_cast<const unsigned char *>(versionScript), std::strlen(versionScript)});
        args.push_back(L"-shared");
        args.push_back(L"--gc-sections");
        args.push_back(L"--eh-frame-hdr");
        args.push_back(L"--version-script=exports.map");
        args.push_back(L"-L");
        args.push_back(sysrootDir.wstring());
        args.push_back(L"-o");
        args.push_back(L"linked.elf");
        args.push_back((sysrootDir / L"crti.o").wstring());
        args.push_back((sysrootDir / L"crtbeginS.o").wstring());
    } else {
        args.push_back(L"-pie");
        args.push_back(L"-dynamic-linker");
        args.push_back(L"/lib64/ld-linux-x86-64.so.2");
        args.push_back(L"--gc-sections");
        args.push_back(L"--eh-frame-hdr");
        args.push_back(L"--as-needed");
        args.push_back(L"-L");
        args.push_back(sysrootDir.wstring());
        args.push_back(L"-o");
        args.push_back(L"linked.elf");
        args.push_back((sysrootDir / L"Scrt1.o").wstring());
        args.push_back((sysrootDir / L"crti.o").wstring());
        args.push_back((sysrootDir / L"crtbeginS.o").wstring());
    }
    args.push_back(L"easycl_startup.o");
    args.push_back(L"program.o");
    args.push_back(L"--start-group");
    for (const auto &extra : collectProjectInputs(g, line, spec))
        args.push_back(extra.wstring());
    const bool hasRuntimeDebug = spec.debug == config::SourceDebug::RuntimeHooks;
    if (hasRuntimeDebug) {
        const auto runtime = sysrootDir / L"libeasy_source_debug.a";
        if (!fs::is_regular_file(runtime))
            throw std::runtime_error("工具链缺少 Linux 源码调试运行时，请重新同步发行目录。");
        args.push_back(runtime.wstring());
    }
    bool usesAlGui = false;
    for (size_t i = 0; i < libs.files.size(); ++i) {
        if (!g.usedLibraries.contains(static_cast<u32>(i))) continue;
        if (i < libs.info.size() && libs.info[i] && libs.info[i]->m_szGuid &&
            !_stricmp(libs.info[i]->m_szGuid, edk::abi::kAlGuiLibraryGuid))
            usesAlGui = true;
        const std::wstring stem = libs.files[i].stem().wstring();
        const fs::path libA = edk::pkg::find_static_lib(installRoot, text::WideToUtf8(stem), spec.staticLibSubdir(), false);
        if (libA.empty() || !fs::is_regular_file(libA)) {
            const fs::path expected = installRoot / L"libs" / stem / L"native" /
                                      Utf8ToWide(spec.staticLibSubdir()) / (L"lib" + stem + L"_static.a");
            throw std::runtime_error("缺少 Linux x64 (glibc) 静态支持库: " + text::WideToUtf8(expected.wstring()));
        }
        args.push_back(libA.wstring());
    }
    if (usesAlGui) {
        // 目标系统提供 X11/XCB 的间接依赖。可执行文件自身仍需解析所有未定义引用。
        args.push_back(L"--allow-shlib-undefined");
        for (const auto *name : {L"X11", L"xcb", L"fontconfig", L"freetype"})
            args.push_back(std::wstring(L"-l") + name);
    }
    if ((usesAlGui || hasRuntimeDebug) && !fs::is_regular_file(sysrootDir / L"libc++.a") &&
        fs::is_regular_file(sysrootDir / L"libstdc++.a"))
        args.push_back((sysrootDir / L"libstdc++.a").wstring());
    if (fs::is_regular_file(sysrootDir / L"libc++.a"))
        args.push_back((sysrootDir / L"libc++.a").wstring());
    if (fs::is_regular_file(sysrootDir / L"libc++abi.a"))
        args.push_back((sysrootDir / L"libc++abi.a").wstring());
    args.push_back(L"-lgcc_s");
    args.push_back(L"-lgcc");
    if (fs::is_regular_file(sysrootDir / L"libgcc_eh.a"))
        args.push_back((sysrootDir / L"libgcc_eh.a").wstring());
    args.push_back(L"-lpthread");
    args.push_back(L"-ldl");
    args.push_back(L"-lm");
    args.push_back(L"-lrt");
    args.push_back(L"-lc");
    args.push_back(L"--end-group");
    args.push_back((sysrootDir / L"crtendS.o").wstring());
    args.push_back((sysrootDir / L"crtn.o").wstring());

    std::wstring cmd;
    for (size_t i = 0; i < args.size(); ++i) {
        if (i) cmd += L' ';
        cmd += quoteArg(args[i]);
    }
    runProcess(lld.exe, cmd, stage.path, nullptr,
               stage.path / L"lld-linux.log", line.verbose, line.verbose);
    const fs::path outElf = stage.path / L"linked.elf";
    if (!fs::is_regular_file(outElf))
        throw std::runtime_error("ld.lld succeeded without producing linked.elf");
    return readFile(outElf);
}

edk::bytes linkElfStaticArchive(const LinkStageDirectory &stage,
                                const EncodedProgram &g,
                                const config::CommandLine &line,
                                const config::TargetSpec &spec,
                                const fs::path &installRoot) {
    saveBytes(stage.path / L"program.ll",
              {reinterpret_cast<const u8 *>(g.llvmModule.data()), g.llvmModule.size()});
    const fs::path clangExe = resolveClangExecutable(installRoot);
    const std::wstring targetTriple = Utf8ToWide(spec.clangTriple());
    const std::wstring irCmd =
        quoteArg(clangExe.wstring()) +
        L" \"--target=" + targetTriple + L"\" \"-fPIC\""
        L" \"-O2\" \"-Wno-override-module\" \"-fno-addrsig\""
        L" \"-ffunction-sections\" \"-fdata-sections\" \"-c\" \"program.ll\" \"-o\" \"program.o\"";
    runProcess(clangExe, irCmd, stage.path, nullptr,
               stage.path / L"clang-elf-archive.log", line.verbose, line.verbose);
    const fs::path outObj = stage.path / L"program.o";
    if (!fs::is_regular_file(outObj))
        throw std::runtime_error("clang succeeded without producing program.o");
    const auto objBytes = readFile(outObj);
    const u8 expectedClass = spec.is64Bit() ? 2u : 1u;
    const u16 expectedMachine =
        spec.arch == config::TargetArch::Arm64  ? 183u :
        spec.arch == config::TargetArch::Armv7a ? 40u  :
        spec.arch == config::TargetArch::X64    ? 62u  : 3u;
    return buildElfStaticArchive("program.o", objBytes, expectedClass, expectedMachine);
}

} // namespace easyc::codegen::link_detail
