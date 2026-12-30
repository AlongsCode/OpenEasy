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
        ("source", "源文件（.e）、e26 工程清单（.eproj）或 e26 工程目录", cxxopts::value<std::string>()->default_value(""))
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
    if (text == "version")
        return Command::Version;
    return Command::None;
}

}  // namespace

std::expected<CommandLine, Diagnostic> ParseCommandLine(
    const std::vector<std::string>& args) {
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
                                                       "（可用：compile / doctor / export-ez / outline / source / search / "
                                                       "dump / check / info / ast / refs / "
                                                       "scan / reach / merge / version）"));
    if (line.command != Command::Version && line.command != Command::Doctor && line.source.empty())
        return std::unexpected(MakeError("C0003", "命令 " + line.commandText + " 需要源文件（.e）、.eproj 清单或 e26 工程目录"));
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
    if (!line.toolchain.empty() && !targetAware && line.command != Command::ExportEz && line.command != Command::Doctor)
        return std::unexpected(MakeError("C0005", "--toolchain 用于 compile/check/reach/export-ez/doctor"));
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

std::string UsageText() {
    cxxopts::Options parser = MakeParser();
    return "easycl " + std::string(kVersion) + " —— 易语言编译器（重写版）\n\n"
           "命令:\n"
           "  easycl compile <file.e|file.eproj|ez_dir> -o <out.exe|out.dll|out.ec|out.epk|out.so|out.aar>  按目标架构编译\n"
           "  easycl export-ez <file.e> <out.eproj|out_dir>                将 .e 工程导出为 e26 工程（*.eproj + .ez 源码）\n"
           "  easycl outline <file.e> [--json] [--merge-modules]           AI/CLI 工程大纲（程序集/类/子程序/窗体/声明）\n"
           "  easycl source  <file.e> [--assembly <名|id>] [--handler <名|id>] [--forms] [--json] [--merge-modules]\n"
           "                                                               导出可读易语言源码文本或结构化 JSON\n"
           "  easycl search  <file.e> -q <文本> [--json] [--merge-modules] 全文检索源码、注释与声明符号\n"
           "  easycl dump  <file.e> [--tables] [-v]   打印段链；--tables 解析声明表\n"
           "  easycl info  <file.e> [-v]             打印工程配置/用户信息/入口/统计\n"
           "  easycl ast   <file.e> --handler <名字|id> [--merge-modules]  打印子程序语句流\n"
           "  easycl refs  <file.e> --handler <name|id>   list static call sites\n"
           "  easycl scan  <file.e> [-v]             全量解码语句流，报告失败\n"
           "  easycl ir    <file.e> [--handler <名字|id>] [--merge-modules]  打印共享发射操作流\n"
           "  easycl reach <file.e> [-v] [--merge-modules]  可达性分析（入口/事件/类模型）\n"
           "  easycl merge <file.e> [-v]             易模块签名声明 → 模块真实声明合并分析\n"
           "  easycl check <file.e|file.eproj|ez_dir> [--merge-modules]  校验归档/e26 工程与语义\n"
           "  easycl version                         打印版本\n\n"
           "  --merge-modules：check/ast/ir/reach 先把宿主里的易模块签名声明换成 .ec 里的真实声明\n"
           "                   （按需加载模块；默认关闭，行为与基线一致）\n\n" +
           parser.help();
}

}  // namespace easyc::config
