// 命令行解析与选项映射测试

#include <iostream>
#include <string>
#include <vector>

#include "easyc/config/command_line.hpp"
#include "easyc/config/options.hpp"

namespace {

int g_failures = 0;
int g_checks = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        ++g_checks;                                                              \
        if (!(cond)) {                                                           \
            ++g_failures;                                                        \
            std::cerr << "FAIL " << __LINE__ << ": " << #cond << '\n';           \
        }                                                                        \
    } while (false)

using easyc::config::Command;
using easyc::config::ParseCommandLine;

void TestValidCommandsAndOptions() {
    const auto dump = ParseCommandLine({"dump", "a.e"});
    CHECK(dump && dump->command == Command::Dump && dump->source == "a.e" &&
          dump->options.dllStackCheck && dump->options.checkByRef &&
          dump->options.boundsCheck && dump->options.checkDeadLoop &&
          dump->options.strictArchive);

    const auto opts = ParseCommandLine({"check", "a.e", "--no-bounds-check", "--no-check-byref",
                                        "--no-dll-stack-check", "--no-check-dead-loop", "--lenient-archive"});
    CHECK(opts && !opts->options.boundsCheck && !opts->options.checkByRef &&
          !opts->options.dllStackCheck && !opts->options.checkDeadLoop &&
          !opts->options.strictArchive);

    const auto flags = ParseCommandLine({"dump", "a.e", "--tables", "-v", "--preview", "16", "--password=123"});
    CHECK(flags && flags->tables && flags->verbose && flags->preview == 16 && flags->password == "123");

    const auto comp = ParseCommandLine({"compile", "blank.e", "-o", "demo.exe"});
    CHECK(comp && comp->command == Command::Compile && !comp->staticLink && comp->SourceOrigin() == "blank.e");
    const auto stat = ParseCommandLine({"compile", "blank.e", "--static", "--toolchain", "VC6", "-o", "demo.exe"});
    CHECK(stat && stat->staticLink && stat->toolchain == "VC6");
    const auto pdir = ParseCommandLine({"compile", "blank.e", "--plugin-dir", "p1", "--plugin-dir", "p2", "-o", "demo.exe"});
    CHECK(pdir && pdir->pluginDirs.size() == 2 && pdir->pluginDirs[0] == "p1" && pdir->pluginDirs[1] == "p2");
    const auto snap = ParseCommandLine({"compile", "s.e", "--source-origin", "项目/原.e",
                                        "--entry-preference", "2", "--noise-level=10", "-o", "o.exe"});
    CHECK(snap && snap->SourceOrigin() == "项目/原.e" && snap->options.entryPreference == 2 &&
          snap->options.noiseLevel == 10);

    // 平台与源码调试参数
    const auto android = ParseCommandLine({"compile", "c.e", "--android-arm64", "-o", "c.so"});
    CHECK(android && android->Android() && android->targetAndroidArm64 && android->staticLink && !android->targetLinuxX64);
    const auto android32 = ParseCommandLine({"compile", "c.e", "--android-armv7a", "-o", "c.so"});
    CHECK(android32 && android32->Android() && android32->targetAndroidArmv7a && android32->staticLink && !android32->targetAndroidArm64);
    constexpr auto kTicket = "0123456789abcdef0123456789abcdef";
    const auto aDbg = ParseCommandLine({"compile", "c.e", "--android-x64", "--source-debug", kTicket, "-o", "c.so"});
    CHECK(aDbg && aDbg->DebugBuild() && !aDbg->debug && aDbg->sourceDebugToken == kTicket);
    const auto lDbg = ParseCommandLine({"compile", "c.e", "--linux-x64", "--source-debug", "-o", "c"});
    CHECK(lDbg && lDbg->DebugBuild() && !lDbg->debug && lDbg->sourceDebugToken == "");
    const auto x64Dyn = ParseCommandLine({"compile", "b.e", "--x64", "-o", "d.exe"});
    CHECK(x64Dyn && x64Dyn->targetX64 && !x64Dyn->staticLink);
    const auto x64Dbg = ParseCommandLine({"compile", "b.e", "--x64", "--debug", "-o", "d.exe"});
    CHECK(x64Dbg && x64Dbg->targetX64 && x64Dbg->debug && !x64Dbg->staticLink);
    const auto x64Stat = ParseCommandLine({"compile", "b.e", "--static", "--x64", "-o", "d.exe"});
    CHECK(x64Stat && x64Stat->targetX64 && x64Stat->staticLink);

    // 诊断上限与信息/导出子命令
    const auto plain = ParseCommandLine({"check", "a.e"});
    CHECK(plain && plain->ErrorLimit() == 20 && plain->WarningLimit() == 20);
    const auto lim = ParseCommandLine({"compile", "a.e", "-o", "a.exe", "-v", "--max-errors=1", "--max-warnings", "0"});
    CHECK(lim && lim->ErrorLimit() == 1 && lim->WarningLimit() == 0);
    const auto verb = ParseCommandLine({"check", "a.e", "-v"});
    CHECK(verb && verb->ErrorLimit() > 20 && verb->WarningLimit() > 20);

    CHECK(ParseCommandLine({"info", "a.e"})->command == Command::Info);
    CHECK(ParseCommandLine({"version"})->command == Command::Version);
    CHECK(ParseCommandLine({"--help"})->command == Command::Help);
    for (const char* cmd : {"check", "ir", "reach"})
        CHECK(ParseCommandLine({cmd, "a.e", "--merge-modules"})->mergeModules);
    CHECK(ParseCommandLine({"ast", "a.e", "--handler", "entry", "--merge-modules"})->mergeModules);

    const auto outline = ParseCommandLine({"outline", "d.e", "--json", "--merge-modules"});
    CHECK(outline && outline->command == Command::Outline && outline->json && outline->mergeModules);
    const auto src = ParseCommandLine({"source", "d.e", "--assembly", "程序集1", "--handler", "_启动子程序", "--forms", "--json"});
    CHECK(src && src->command == Command::Source && src->assembly == "程序集1" && src->handler == "_启动子程序" &&
          src->forms && src->json);
    const auto search = ParseCommandLine({"search", "d.e", "--query", "信息框", "--json"});
    CHECK(search && search->command == Command::Search && search->query == "信息框" && search->json);

    const auto slWin = ParseCommandLine({"compile", "a.e", "--static-lib", "-o", "a.lib"});
    CHECK(slWin && slWin->staticLib && slWin->staticLink && slWin->output == "a.lib");
    const auto slX64 = ParseCommandLine({"compile", "a.e", "--x64", "--static-lib", "-o", "a64.lib"});
    CHECK(slX64 && slX64->staticLib && slX64->staticLink && slX64->targetX64);
    const auto slLin = ParseCommandLine({"compile", "a.e", "--linux-x64", "--static-lib", "-o", "liba.a"});
    CHECK(slLin && slLin->staticLib && slLin->staticLink && slLin->targetLinuxX64);
    const auto slAnd = ParseCommandLine({"compile", "a.e", "--android-arm64", "--static-lib", "-o", "liba.a"});
    CHECK(slAnd && slAnd->staticLib && slAnd->staticLink && slAnd->targetAndroidArm64);
}

void TestInvalidCombinationsAndErrorCodes() {
    auto errCode = [](std::vector<std::string> argv) -> std::string {
        const auto r = ParseCommandLine(argv);
        return r ? std::string() : r.error().code;
    };
    CHECK(errCode({"dump", "a.e", "--nonsense"}) == "C0001");
    CHECK(errCode({"nope", "a.e"}) == "C0002");
    CHECK(errCode({"dump"}) == "C0003");
    CHECK(errCode({"dump", "a.e", "--merge-modules"}) == "C0005");
    CHECK(ParseCommandLine({"check", "s.e", "--source-origin", "p.e"}).has_value());

    constexpr auto kTicket = "0123456789abcdef0123456789abcdef";
    const std::vector<std::vector<std::string>> badCases = {
        {"info", "s.e", "--source-origin", "p.e"},
        {"check", "s.e", "--plugin-dir", "p1"},
        {"compile", "s.e", "-o", "o.exe", "--entry-preference=3"},
        {"compile", "s.e", "-o", "o.exe", "--noise-level=-1"},
        {"info", "b.e", "--static"},
        {"info", "b.e", "-o", "d.exe"},
        {"compile", "b.e"},
        {"check", "b.e", "--x64", "--linux-x64"},
        {"compile", "b.e", "--x64", "--static", "--debug", "-o", "d.exe"},
        {"compile", "c.e", "--linux-x64", "--source-debug", kTicket, "-o", "c"},
        {"compile", "c.e", "--android-x64", "-o", "c.so", "--source-debug"},
        {"compile", "c.e", "--source-debug", kTicket, "-o", "c.exe"},
        {"compile", "c.e", "--android-arm64", "--source-debug", "invalid", "-o", "c.so"},
        {"reach", "c.e", "--android-arm64", "--linux-x64"},
        {"compile", "c.e", "--android-x64", "--android-arm64", "-o", "c.so"},
        {"compile", "c.e", "--android-armv7a", "--android-arm64", "-o", "c.so"},
        {"compile", "c.e", "--android-armv7a", "--x64", "-o", "c.so"},
        {"info", "b.e", "--toolchain", "tc"},
        {"check", "a.e", "--max-errors=-1"},
        {"check", "a.e", "--max-warnings=1x"},
        {"dump", "a.e", "--max-errors=0"},
        {"search", "d.e"},
        {"dump", "d.e", "--json"},
        {"outline", "d.e", "--query", "x"},
        {"info", "b.e", "--static-lib"},
        {"compile", "b.e", "--static-lib", "--debug", "-o", "b.lib"},
        {"compile", "b.e", "--linux-x64", "--static-lib", "--source-debug", "-o", "libb.a"},
        {"compile", "b.e", "--static-lib", "--check-x64", "-o", "b.lib"},
        {"compile", "b.e", "--static-lib", "--emit-x64-ir", "-o", "b.ll"},
    };
    for (const auto& args : badCases)
        CHECK(!ParseCommandLine(args).has_value());
}

void TestDoctorCommand() {
    auto d1 = ParseCommandLine({"doctor"});
    CHECK(d1.has_value() && d1->command == Command::Doctor && d1->source.empty());
    auto d2 = ParseCommandLine({"doctor", "--toolchain", "D:/OpenEasy"});
    CHECK(d2.has_value() && d2->command == Command::Doctor && d2->toolchain == "D:/OpenEasy");
}

void TestGlobalOptionsOnlyOnce() {
    easyc::CompileOptions first;
    first.boundsCheck = false;
    CHECK(easyc::SetGlobalOptions(first));
    CHECK(!easyc::SetGlobalOptions(easyc::CompileOptions{}));
    CHECK(!easyc::GlobalOptions().boundsCheck);
}

}  // namespace

int main() {
    TestValidCommandsAndOptions();
    TestInvalidCombinationsAndErrorCodes();
    TestDoctorCommand();
    TestGlobalOptionsOnlyOnce();
    std::cout << (g_failures == 0 ? "PASS" : "FAIL") << ": " << (g_checks - g_failures) << '/'
              << g_checks << " checks\n";
    return g_failures == 0 ? 0 : 1;
}
