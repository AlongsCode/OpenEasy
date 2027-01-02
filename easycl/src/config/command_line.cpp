#include "easyc/config/command_line.hpp"

#include <algorithm>
#include <memory>
#include <charconv>

#include "cxxopts/cxxopts.hpp"
#include "easyc/version.hpp"

namespace easyc::config {

namespace {

// 布尔开关：默认值 + implicit_value，支持 `--flag` 不带值。
std::shared_ptr<cxxopts::Value> Bool(bool defaultValue = false) {
    return cxxopts::value<bool>()
        ->default_value(defaultValue ? "true" : "false")
        ->implicit_value("true");
}

cxxopts::Options MakeParser(bool linuxTarget = false, bool hasDestPositional = false) {
    cxxopts::Options parser("easycl", "易语言编译器（重写版）");
    auto sourceDebug = cxxopts::value<std::string>();
    if (linuxTarget) sourceDebug->implicit_value("");
    parser.custom_help("[command] [source.e|file.eproj|ez_dir] [options]");
    parser.positional_help("");
    parser.add_options()
        ("command", "命令：compile / check / doctor / export-ez / dump / info / version",
         cxxopts::value<std::string>()->default_value(""))
        ("source", "源文件（.e）、Easy 工程清单（.eproj）或 Easy 工程目录", cxxopts::value<std::string>()->default_value(""))
        ("dest", "导出目标路径（export-ez：.eproj 文件或目录）", cxxopts::value<std::string>()->default_value(""))
        ("source-origin", "编译内存快照时的原工程路径，用于解析相对依赖",
         cxxopts::value<std::string>()->default_value(""))
        ("o,output", "编译输出文件", cxxopts::value<std::string>()->default_value(""))
        ("entry-preference", "启动入口优先级（1 窗口，2 子程序）", cxxopts::value<std::string>())
        ("noise-level", "原生代码噪声等级（0..10）", cxxopts::value<std::string>())
        ("debug", "生成 IDE 调试载体和同名 .debug.bin 源码映射", Bool())
        ("source-debug", "启用源码调试（Linux 无参数，Android 需 IDE 提供的会话令牌）", sourceDebug)
        ("static", "使用静态链接（默认 x86）", Bool())
        ("static-lib", "编译为静态库归档（Windows 输出 .lib，Linux/Android 输出 .a，仅导出公开子程序）", Bool())
        ("toolchain", "支持库、静态库与链接配置的安装根目录", cxxopts::value<std::string>()->default_value(""))
        ("plugin-dir", "宏(...) 编译插件（plugins\\*.dll）附加搜索目录（可重复指定）",
         cxxopts::value<std::vector<std::string>>())
        ("icon", "覆盖工程图标的 ICO 文件", cxxopts::value<std::string>()->default_value(""))
        ("manifest", "指定 EXE 清单文件", cxxopts::value<std::string>()->default_value(""))
        ("no-manifest", "不写 EXE 清单", Bool())
        ("v,verbose", "显示解析详情（声明表逐条列出）", Bool())
        ("max-errors", "显示的错误条数（check/compile，默认 20，-v 全部）", cxxopts::value<std::string>())
        ("x64", "使用 Windows x64 编译（默认动态链接；配合 --static 静态链接）", cxxopts::value<bool>()->default_value("false"))
        ("linux-x64", "使用 Linux x64 (glibc 2.28) 静态交叉链接", Bool())
        ("android-arm64", "使用 Android NDK 生成 arm64-v8a 应用 .so 或动态链接库 .aar (API 28)", Bool())
        ("android-x64", "使用 Android NDK 生成 x86_64 应用 .so 或动态链接库 .aar (API 28)", Bool())
        ("android-armv7a", "使用 Android NDK 生成 armeabi-v7a 应用 .so 或动态链接库 .aar (API 28)", Bool())
        ("emit-x64-ir", "发射 Windows x64 LLVM IR", cxxopts::value<bool>()->default_value("false"))
        ("check-x64", "检查可达子程序是否含 x86 置入代码", cxxopts::value<bool>()->default_value("false"))
        ("max-warnings", "显示的警告条数（check/compile，默认 20，-v 全部）", cxxopts::value<std::string>())
        ("tables", "解析程序段声明表（dump/info）", Bool())
        ("hex", "语句行尾附原始字节（ast）", Bool())
        ("merge-modules", "先合并易模块声明再分析（check/ast/ir/reach）", Bool())
        ("preview", "段体预览字节数（dump）",
         cxxopts::value<std::size_t>()->default_value("0"))
        ("password", "加密源码（WTLE）的访问密码",
         cxxopts::value<std::string>()->default_value(""))
        ("module-password", "单个加密易模块（WTLE）的访问密码，格式 模块名或路径=密码（可重复指定）",
         cxxopts::value<std::vector<std::string>>())
        ("protect-password", "编译 .ec/.epk 配套模块时的 WTLE 加密密码",
         cxxopts::value<std::string>()->default_value(""))
        ("protect-hint", "编译加密 .ec 时的密码提示文本",
         cxxopts::value<std::string>()->default_value(""))
        ("handler", "子程序名字或 id（ast / refs / source 命令）",
         cxxopts::value<std::string>()->default_value(""))
        ("assembly", "程序集或类名字或 id（source 命令）",
         cxxopts::value<std::string>()->default_value(""))
        ("q,query", "搜索关键字（search 命令）",
         cxxopts::value<std::string>()->default_value(""))
        ("forms", "导出窗口/组件与事件绑定（source 命令）", Bool())
        ("json", "输出结构化 UTF-8 JSON（outline / source / search）", Bool())
        ("dll-stack-check", "DLL 栈检查（默认开）", Bool(true))
        ("no-dll-stack-check", "关闭 DLL 栈检查", Bool())
        ("check-byref", "传址检查（默认开）", Bool(true))
        ("no-check-byref", "关闭传址检查", Bool())
        ("bounds-check", "数组边界检查（默认开）", Bool(true))
        ("no-bounds-check", "关闭数组边界检查", Bool())
        ("check-dead-loop", "死循环检查（默认开）", Bool(true))
        ("no-check-dead-loop", "关闭死循环检查", Bool())
        ("strict-archive", "校验不通过时拒绝（默认）", Bool(true))
        ("lenient-archive", "校验不通过时仅告警", Bool())
        ("nxcompat", "Windows PE 启用 DEP/NX 保护（默认开，降低杀软误报）", Bool(true))
        ("no-nxcompat", "关闭 Windows PE DEP/NX（兼容旧字节集机器码模块）", Bool())
        ("h,help", "显示帮助", Bool());
    if (hasDestPositional) {
        parser.parse_positional({"command", "source", "dest"});
    } else {
        parser.parse_positional({"command", "source"});
    }
    return parser;
}

Command ToCommand(const std::string& text) {
    if (text == "compile")
        return Command::Compile;
    if (text == "dump")
        return Command::Dump;
    if (text == "check")
        return Command::Check;
    if (text == "info")
        return Command::Info;
    if (text == "ast")
        return Command::Ast;
    if (text == "refs")
        return Command::Refs;
    if (text == "scan")
        return Command::Scan;
    if (text == "ir")
        return Command::Ir;
    if (text == "reach")
        return Command::Reach;
    if (text == "merge")
        return Command::Merge;
    if (text == "outline")
        return Command::Outline;
    if (text == "source")
        return Command::Source;
    if (text == "search")
        return Command::Search;
    if (text == "export-ez")
        return Command::ExportEz;
    if (text == "doctor")
        return Command::Doctor;
    if (text == "mcp")
        return Command::Mcp;
    if (text == "version")
        return Command::Version;
    if (text == "help")
        return Command::Help;
    return Command::None;
}

}  // namespace

std::expected<CommandLine, Diagnostic> ParseCommandLine(
    const std::vector<std::string>& args) {
    // 优先处理 `easycl help [subcommand]` 与 `easycl <subcommand> --help/-h`
    if (!args.empty()) {
        if (args.front() == "help") {
            CommandLine line;
            line.command = Command::Help;
            if (args.size() >= 2 && !args[1].empty() && args[1][0] != '-') {
                line.commandText = args[1];
            }
            return line;
        }
        for (const auto& a : args) {
            if (a == "-h" || a == "--help") {
                CommandLine line;
                line.command = Command::Help;
                if (!args.front().empty() && args.front()[0] != '-') {
                    line.commandText = args.front();
                }
                return line;
            }
        }
    }
    const bool isExportEz = !args.empty() && args.front() == "export-ez";
    cxxopts::Options parser = MakeParser(
        std::ranges::find(args, "--linux-x64") != args.end(), isExportEz);
    std::vector<const char*> argv;
    argv.reserve(args.size() + 1);
    argv.push_back("easycl");
    for (const auto& arg : args)
        argv.push_back(arg.c_str());

    cxxopts::ParseResult parsed;
    try {
        parsed = parser.parse(static_cast<int>(argv.size()), argv.data());
    } catch (const cxxopts::exceptions::exception& error) {
        return std::unexpected(
            MakeError("C0001", std::string("命令行参数错误：") + error.what()));
    }

    CommandLine line;
    if (parsed["help"].as<bool>()) {
        line.command = Command::Help;
        line.commandText = parsed["command"].as<std::string>();
        return line;
    }

    line.commandText = parsed["command"].as<std::string>();
    line.source = parsed["source"].as<std::string>();
    const std::string destPositional = parsed["dest"].as<std::string>();
    line.sourceOrigin = parsed["source-origin"].as<std::string>();
    line.output = parsed["output"].as<std::string>();
    line.debug = parsed["debug"].as<bool>();
    line.staticLink = parsed["static"].as<bool>();
    line.staticLib = parsed["static-lib"].as<bool>();
    if (line.staticLib)
        line.staticLink = true;
    line.targetX64 = parsed["x64"].as<bool>();
    line.targetLinuxX64 = parsed["linux-x64"].as<bool>();
    line.targetAndroidArm64 = parsed["android-arm64"].as<bool>();
    line.targetAndroidX64 = parsed["android-x64"].as<bool>();
    line.targetAndroidArmv7a = parsed["android-armv7a"].as<bool>();
    if (line.targetLinuxX64 || line.Android())
        line.staticLink = true;
    line.emitX64Ir = parsed["emit-x64-ir"].as<bool>();
    line.checkX64 = parsed["check-x64"].as<bool>();
    line.toolchain = parsed["toolchain"].as<std::string>();
    if (parsed.count("plugin-dir"))
        line.pluginDirs = parsed["plugin-dir"].as<std::vector<std::string>>();
    line.icon = parsed["icon"].as<std::string>();
    line.manifest = parsed["manifest"].as<std::string>();
    line.omitManifest = parsed["no-manifest"].as<bool>();
    if (line.omitManifest && !line.manifest.empty())
        return std::unexpected(MakeError("C0001", "--manifest 与 --no-manifest 不能同时使用"));
    line.password = parsed["password"].as<std::string>();
    line.protectPassword = parsed["protect-password"].as<std::string>();
    line.protectHint = parsed["protect-hint"].as<std::string>();
    if (parsed.count("module-password")) {
        for (const auto& rawSpec : parsed["module-password"].as<std::vector<std::string>>()) {
            const std::size_t eq = rawSpec.find('=');
            if (eq == std::string::npos || eq == 0u) {
                return std::unexpected(
                    MakeError("C0001", "--module-password 格式须为 模块名或路径=密码：" + rawSpec));
            }
            line.modulePasswords.emplace_back(rawSpec.substr(0u, eq), rawSpec.substr(eq + 1u));
        }
    }
    line.handler = parsed["handler"].as<std::string>();
    line.assembly = parsed["assembly"].as<std::string>();
    line.query = parsed["query"].as<std::string>();
    line.forms = parsed["forms"].as<bool>();
    line.json = parsed["json"].as<bool>();
    line.verbose = parsed["verbose"].as<bool>();
    line.tables = parsed["tables"].as<bool>();
    line.hex = parsed["hex"].as<bool>();
    line.mergeModules = parsed["merge-modules"].as<bool>();
    line.preview = parsed["preview"].as<std::size_t>();

    if (line.commandText.empty()) {
        line.command = Command::None;
        return line;
    }
    line.command = ToCommand(line.commandText);
    if (line.command == Command::None)
        return std::unexpected(MakeError("C0002", "未知命令：" + line.commandText +
                                                       "（可用：compile / check / doctor / mcp / export-ez / outline / source / search / "
                                                       "dump / info / ast / refs / scan / reach / merge / version / help）"));
    if (line.command != Command::Version && line.command != Command::Doctor &&
        line.command != Command::Mcp && line.source.empty())
        return std::unexpected(MakeError("C0003", "命令 " + line.commandText + " 需要源文件（.e）、.eproj 清单或 Easy 工程目录"));
    if (line.command == Command::ExportEz) {
        if (!destPositional.empty() && !line.output.empty())
            return std::unexpected(MakeError("C0001", "export-ez 不能同时指定位置输出路径和 -o"));
        if (!destPositional.empty())
            line.output = destPositional;
        if (line.output.empty())
            return std::unexpected(MakeError("C0003", "export-ez 需要指定输出路径：<input.e> <out.eproj|out_dir>"));
    } else if (!destPositional.empty()) {
        return std::unexpected(MakeError("C0001", "多余的位置参数：" + destPositional));
    }
    for (const auto& [option, limit] : {std::pair{"max-errors", &line.maxErrors},
                                        std::pair{"max-warnings", &line.maxWarnings}}) {
        if (!parsed.count(option))
            continue;
        if (line.command != Command::Compile && line.command != Command::Check)
            return std::unexpected(MakeError("C0005", std::string("--") + option + " 仅用于 check/compile"));
        const auto value = parsed[option].as<std::string>();
        const auto end = value.data() + value.size();
        std::size_t number = 0;
        const auto result = std::from_chars(value.data(), end, number);
        if (result.ec != std::errc{} || result.ptr != end)
            return std::unexpected(MakeError("C0001", std::string("--") + option + " 需要非负整数"));
        *limit = number;
    }
    for (const auto& [option, setting] : {std::pair{"entry-preference", &line.options.entryPreference},
                                          std::pair{"noise-level", &line.options.noiseLevel}}) {
        if (!parsed.count(option)) continue;
        if (line.command != Command::Compile)
            return std::unexpected(MakeError("C0005", std::string("--") + option + " 仅用于 compile"));
        const auto value = parsed[option].as<std::string>();
        const auto end = value.data() + value.size();
        const auto result = std::from_chars(value.data(), end, *setting);
        const bool entry = setting == &line.options.entryPreference;
        if (result.ec != std::errc{} || result.ptr != end ||
            (entry ? (*setting < 1 || *setting > 2) : *setting > 10))
            return std::unexpected(MakeError("C0001", entry ? "--entry-preference 需要 1 或 2" :
                                                           "--noise-level 需要 0..10 的整数"));
    }
    const bool targetAware = line.command == Command::Compile || line.command == Command::Check || line.command == Command::Reach;
    if (parsed.count("source-debug")) {
        line.sourceDebugToken = parsed["source-debug"].as<std::string>();
        if (line.command != Command::Compile || !(line.Android() || line.targetLinuxX64))
            return std::unexpected(MakeError("C0005", "--source-debug 仅用于 Android 或 Linux compile"));
        if (line.targetLinuxX64) {
            if (!line.sourceDebugToken->empty() || !parsed.unmatched().empty())
                return std::unexpected(MakeError("C0001", "Linux --source-debug 不接受编译期令牌"));
        } else if (line.sourceDebugToken->size() != 32 ||
                   line.sourceDebugToken->find_first_not_of("0123456789abcdef") != std::string::npos)
            return std::unexpected(MakeError("C0001", "Android --source-debug 需要 32 个小写十六进制字符"));
    }
    const int androidTargetCount = int(line.targetAndroidArm64) + int(line.targetAndroidArmv7a) + int(line.targetAndroidX64);
    if (line.staticLib && (!targetAware || line.debug || line.sourceDebugToken.has_value() ||
                           line.checkX64 || line.emitX64Ir))
        return std::unexpected(MakeError("C0005", "--static-lib 仅用于静态编译目标（不可与 --debug / --source-debug / --check-x64 / --emit-x64-ir 同时使用）"));
    if (line.Android() && (!targetAware || line.targetX64 || line.targetLinuxX64 ||
                           androidTargetCount > 1 || line.checkX64 || line.emitX64Ir ||
                           line.debug || !line.icon.empty() || !line.manifest.empty()))
        return std::unexpected(MakeError("C0001", "请选择单一 Android 目标，仅用于 compile/check/reach。"));
    if (line.debug && (!targetAware || line.staticLink || line.targetLinuxX64 || line.emitX64Ir || line.checkX64))
        return std::unexpected(MakeError("C0005", "--debug 需要 Windows 动态编译（支持 x86 / --x64）"));
    if (line.targetX64 && (!targetAware || line.targetLinuxX64 || line.checkX64 || line.emitX64Ir))
        return std::unexpected(MakeError("C0001", "--x64 用于 compile/check/reach，不能与其他目标开关同时使用"));
    if (line.targetLinuxX64 && (!targetAware || line.checkX64 || line.emitX64Ir))
        return std::unexpected(MakeError("C0001", "--linux-x64 用于 compile/check/reach，不能与其他目标开关同时使用"));
    if ((line.checkX64 || line.emitX64Ir) && line.command != Command::Compile)
        return std::unexpected(MakeError("C0001", "--check-x64 and --emit-x64-ir require compile"));
    if (parsed.count("source-origin") &&
        ((line.command != Command::Compile && line.command != Command::Check) || line.sourceOrigin.empty()))
        return std::unexpected(MakeError("C0005", "--source-origin 用于 compile/check 和非空工程路径"));
    if (line.staticLink && !targetAware)
        return std::unexpected(MakeError("C0005", "--static 用于 compile/check/reach"));
    if (!line.toolchain.empty() && !targetAware && line.command != Command::ExportEz &&
        line.command != Command::Doctor && line.command != Command::Mcp &&
        line.command != Command::Outline && line.command != Command::Source &&
        line.command != Command::Search)
        return std::unexpected(MakeError("C0005", "--toolchain 用于 compile/check/reach/export-ez/outline/source/search/doctor/mcp"));
    if (!line.pluginDirs.empty() && line.command != Command::Compile)
        return std::unexpected(MakeError("C0005", "--plugin-dir 仅用于 compile"));
    if (line.command == Command::Compile && line.output.empty())
        return std::unexpected(MakeError("C0003", "compile 需要 -o 指定输出文件"));
    if (line.command != Command::Compile && line.command != Command::ExportEz && !line.output.empty())
        return std::unexpected(MakeError("C0005", "-o 仅用于 compile / export-ez"));
    if (line.command == Command::Search && line.query.empty())
        return std::unexpected(MakeError("C0003", "search 需要 -q / --query 指定搜索关键字"));
    if (!line.query.empty() && line.command != Command::Search)
        return std::unexpected(MakeError("C0005", "--query 仅用于 search"));
    if (!line.assembly.empty() && line.command != Command::Source)
        return std::unexpected(MakeError("C0005", "--assembly 仅用于 source"));
    if (line.forms && line.command != Command::Source)
        return std::unexpected(MakeError("C0005", "--forms 仅用于 source"));
    if (line.json && line.command != Command::Outline && line.command != Command::Source &&
        line.command != Command::Search)
        return std::unexpected(MakeError("C0005", "--json 仅用于 outline / source / search"));
    // 合并模型只接进了分析与源码阅读命令；其它命令给了开关就报用法错误，免得静默忽略。
    if (line.mergeModules && line.command != Command::Check && line.command != Command::Ir &&
        line.command != Command::Reach && line.command != Command::Ast &&
        line.command != Command::Outline && line.command != Command::Source &&
        line.command != Command::Search)
        return std::unexpected(MakeError(
            "C0005", "命令 " + line.commandText + " 不支持 --merge-modules（仅 check / ast / ir / reach / outline / source / search）"));

    line.options.dllStackCheck =
        parsed["dll-stack-check"].as<bool>() && !parsed["no-dll-stack-check"].as<bool>();
    line.options.checkByRef =
        parsed["check-byref"].as<bool>() && !parsed["no-check-byref"].as<bool>();
    line.options.boundsCheck =
        parsed["bounds-check"].as<bool>() && !parsed["no-bounds-check"].as<bool>();
    line.options.checkDeadLoop =
        parsed["check-dead-loop"].as<bool>() && !parsed["no-check-dead-loop"].as<bool>();
    line.options.strictArchive =
        parsed["strict-archive"].as<bool>() && !parsed["lenient-archive"].as<bool>();
    line.options.nxCompat =
        parsed["nxcompat"].as<bool>() && !parsed["no-nxcompat"].as<bool>();
    return line;
}

std::string UsageText(std::string_view topic) {
    const std::string header = "easycl " + std::string(kVersion) + " —— OpenEasy 易语言 / Easy 编译器\n\n";
    if (topic == "compile") {
        return header +
               "用法:\n"
               "  easycl compile <file.e|file.eproj|ez_dir> -o <输出文件> [选项]\n\n"
               "目标架构（默认 Windows x86 动态链接）:\n"
               "  --x64                     Windows x64（默认动态链接；配 --static 静态链接）\n"
               "  --static                  静态链接（x86 / --x64）\n"
               "  --static-lib              编译为静态库归档（Windows .lib / Linux·Android .a，仅导出公开子程序）\n"
               "  --linux-x64               Linux x64 (glibc 2.28) 静态交叉链接\n"
               "  --android-arm64           Android arm64-v8a .so / .aar (API 28)\n"
               "  --android-x64             Android x86_64 .so / .aar (API 28)\n"
               "  --android-armv7a          Android armeabi-v7a .so / .aar (API 28)\n\n"
               "常用编译选项:\n"
               "  -o, --output <路径>       输出文件（.exe / .dll / .ec / .epk / .so / .aar / .lib / .a）\n"
               "  --toolchain <目录>        指定 OpenEasy 安装根目录（含 libs/ 与 tools/）\n"
               "  --plugin-dir <目录>       宏(...) 编译插件附加搜索目录（默认搜索工程/系统 plugins\\ 目录，可重复）\n"
               "  --debug                   生成 IDE 调试载体与同名 .debug.bin 源码映射\n"
               "  --source-debug [令牌]     启用源码调试（Linux 无参，Android 需 32 位十六进制令牌）\n"
               "  --icon <路径>             覆盖 EXE 图标（.ico）\n"
               "  --manifest <路径>         指定 EXE 清单文件；--no-manifest 不写清单\n"
               "  --nxcompat / --no-nxcompat 启用或关闭 Windows PE DEP/NX（默认开启）\n"
               "  --entry-preference <1|2>  启动入口优先级（1 窗口，2 子程序）\n"
               "  --noise-level <0..10>     原生代码噪声等级\n"
               "  --password <密码>         加密源码（WTLE）访问密码\n"
               "  --module-password <名=密> 加密易模块密码（可重复）\n"
               "  --protect-password <密码> 编译加密 .ec/.epk 的保护密码；--protect-hint <提示>\n"
               "  --max-errors <N>          错误显示上限（默认 20，-v 全部）；--max-warnings <N>\n"
               "  --no-bounds-check / --no-check-byref / --no-dll-stack-check / --no-check-dead-loop\n";
    }
    if (topic == "check") {
        return header +
               "用法:\n"
               "  easycl check <file.e|file.eproj|ez_dir> [选项]\n\n"
               "常用选项:\n"
               "  --toolchain <目录>        指定 OpenEasy 安装根目录\n"
               "  --x64 / --linux-x64 / --android-arm64 / --android-x64 / --android-armv7a\n"
               "  --static                  按静态链接目标校验\n"
               "  --merge-modules           先将宿主易模块签名声明合并为 .ec 真实声明\n"
               "  --max-errors <N>          错误显示上限（默认 20）；--max-warnings <N>\n"
               "  -v, --verbose             输出全部错误与警告\n"
               "  --password <密码>         加密源码访问密码；--module-password <名=密>\n"
               "  --lenient-archive         归档校验不通过时仅告警\n";
    }
    if (topic == "mcp") {
        return header +
               "用法:\n"
               "  easycl mcp [--toolchain <OpenEasy安装根目录>]\n\n"
               "说明:\n"
               "  以标准 MCP stdio（JSON-RPC 2.0，兼容换行分隔与 Content-Length 帧）启动 OpenEasy MCP 服务端，\n"
               "  供 Cursor / Claude Code / Codex / Antigravity 等外部 AI 工具直接接入。\n\n"
               "暴露工具:\n"
               "  openeasy_doctor           诊断工具链与支持库就绪状态\n"
               "  openeasy_list_libraries   列出已安装支持库及是否自带 SKILL.md\n"
               "  openeasy_search_sdk       检索离线 lib.meta.json（命令/类型/方法/常量/扩展属性）并附带 relatedSkills\n"
               "  openeasy_list_skills      列出通用 AI 技能（ai/skills）与支持库配套技能（libs/*/SKILL.md）\n"
               "  openeasy_read_skill       读取完整 SKILL.md 文档（支持技能名或支持库短名）\n"
               "  openeasy_outline          读取工程结构大纲\n"
               "  openeasy_source           导出可读易语言源码\n"
               "  openeasy_search           全文检索工程源码、注释与声明\n"
               "  openeasy_check            执行工程语义与类型校验\n"
               "  openeasy_compile          编译工程产物\n\n"
               "客户端 mcp.json 配置示例:\n"
               "  {\"mcpServers\":{\"openeasy\":{\"command\":\"easycl.exe\",\"args\":[\"mcp\"]}}}\n";
    }
    if (topic == "outline" || topic == "source" || topic == "search") {
        return header +
               "用法:\n"
               "  easycl outline <file.e|file.eproj> [--json] [--merge-modules]\n"
               "  easycl source  <file.e|file.eproj> [--assembly <名|id>] [--handler <名|id>] [--forms] [--json] [--merge-modules]\n"
               "  easycl search  <file.e|file.eproj> -q <关键字> [--json] [--merge-modules]\n\n"
               "说明:\n"
               "  面向 CLI 与 AI Agent 的结构化源码阅读与检索命令，支持 --json 输出 UTF-8 JSON。\n";
    }
    if (topic == "export-ez") {
        return header +
               "用法:\n"
               "  easycl export-ez <file.e> <out.eproj|out_dir> [--toolchain <目录>] [--password <密码>]\n\n"
               "说明:\n"
               "  将传统二进制 .e 工程导出为纯文本 UTF-8 Easy 工程（*.eproj + *.ez 源码目录）。\n";
    }
    if (topic == "doctor") {
        return header +
               "用法:\n"
               "  easycl doctor [--toolchain <目录>]\n\n"
               "说明:\n"
               "  诊断安装根目录、ERT 核心库、Clang/LLD、MSVC/WinSDK、Linux glibc sysroot、Android JDK/NDK 与 Git 就绪状态。\n";
    }
    return header +
           "用法:\n"
           "  easycl <command> [source.e|file.eproj|ez_dir] [options]\n"
           "  easycl help <command>                  查看指定子命令详细帮助（如 easycl help compile / easycl mcp --help）\n\n"
           "核心命令:\n"
           "  compile   <工程> -o <输出> [目标选项]  按目标架构编译（exe/dll/ec/epk/so/aar/lib/a）\n"
           "  check     <工程> [选项]                校验归档/Easy 工程与语义类型\n"
           "  doctor    [--toolchain <目录>]         诊断安装目录、支持库与各平台编译工具链状态\n"
           "  mcp       [--toolchain <目录>]         启动标准 stdio MCP 服务端（供外部 AI 工具接入）\n"
           "  export-ez <file.e> <out.eproj|dir>     将二进制 .e 工程导出为纯文本 Easy 工程\n"
           "  version                                打印编译器版本\n\n"
           "源码阅读与分析命令（支持 --merge-modules 合并 .ec 模块真实声明）:\n"
           "  outline   <工程> [--json]              输出工程大纲（程序集/类/子程序/窗体/声明）\n"
           "  source    <工程> [--assembly ...] [--handler ...] [--forms] [--json]\n"
           "                                         导出可读易语言源码文本或结构化 JSON\n"
           "  search    <工程> -q <关键字> [--json]  全文检索源码、注释与声明符号\n"
           "  info      <工程> [--tables] [-v]       打印工程配置/用户信息/入口/统计\n"
           "  dump      <工程> [--tables] [--preview N] [-v]  打印段链与声明表\n"
           "  ast       <工程> --handler <名|id> [--hex]      打印子程序语句流\n"
           "  refs      <工程> --handler <名|id>     列出静态调用点\n"
           "  scan      <工程> [-v]                  全量解码语句流并报告失败\n"
           "  reach     <工程> [-v]                  可达性分析（入口/事件/类模型）\n"
           "  merge     <工程> [-v]                  易模块签名声明 → 模块真实声明合并分析\n\n"
           "常用选项分组（完整说明请运行 easycl help compile）:\n"
           "  目标架构:   --x64 | --static | --static-lib | --linux-x64 | --android-arm64 | --android-x64 | --android-armv7a\n"
           "  路径与产物: -o/--output <文件> | --toolchain <目录> | --icon <ico> | --manifest <xml> | --no-manifest\n"
           "  调试与安全: --debug | --source-debug [令牌] | --nxcompat / --no-nxcompat | --password <密码> | --module-password <名=密>\n"
           "  检查与输出: -v/--verbose | --max-errors <N> | --max-warnings <N> | --merge-modules | --json | -h/--help\n";
}

}  // namespace easyc::config
