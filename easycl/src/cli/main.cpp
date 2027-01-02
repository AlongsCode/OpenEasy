// easyc —— 易语言编译器（重写版）的命令行入口。
//
// 命令行解析在 config::ParseCommandLine（cxxopts，和原版同一套库），这里只做分发。
// 约定：命令返回码 0 = 成功，1 = 输入/校验失败，2 = 用法错误。

#include "cli_common.hpp"
#include "mcp_server.hpp"
#include "easyc/config/command_line.hpp"
#include "easyc/config/options.hpp"
#include "easyc/util/text.hpp"

#include <iostream>
#include <string>
#include <vector>

namespace {

using easyc::config::Command;
using easyc::config::CommandLine;

int Run(const std::vector<std::string>& args) {
    easyc::cli::EnableUtf8Console();
    auto parsed = easyc::config::ParseCommandLine(args);
    if (!parsed) {
        std::cerr << "error: " << parsed.error().ToString() << "\n\n"
                  << easyc::config::UsageText();
        return 2;
    }
    const CommandLine& line = *parsed;
    switch (line.command) {
        case Command::Help:
            return easyc::cli::CommandHelp(line);
        case Command::None:
            std::cout << easyc::config::UsageText();
            return 2;
        case Command::Version:
            return easyc::cli::CommandVersion();
        case Command::Doctor:
            return easyc::cli::CommandDoctor(line);
        case Command::Mcp:
            return easyc::cli::RunMcpServer(line.toolchain);
        case Command::Dump:
            easyc::SetGlobalOptions(line.options);
            return easyc::cli::CommandDump(line);
        case Command::Check:
            easyc::SetGlobalOptions(line.options);
            return easyc::cli::CommandCheck(line);
        case Command::Info:
            easyc::SetGlobalOptions(line.options);
            return easyc::cli::CommandInfo(line);
        case Command::Ast:
            easyc::SetGlobalOptions(line.options);
            return easyc::cli::CommandAst(line);
        case Command::Scan:
            easyc::SetGlobalOptions(line.options);
            return easyc::cli::CommandScan(line);
        case Command::Refs:
            easyc::SetGlobalOptions(line.options);
            return easyc::cli::CommandRefs(line);
        case Command::Compile:
            easyc::SetGlobalOptions(line.options);
            return easyc::cli::CommandCompile(line);
        case Command::Ir:
            easyc::SetGlobalOptions(line.options);
            std::cerr << "error: ir 命令已移除（当前仅使用 codegen 后端）\n";
            return 1;
        case Command::Reach:
            easyc::SetGlobalOptions(line.options);
            return easyc::cli::CommandReach(line);
        case Command::Merge:
            easyc::SetGlobalOptions(line.options);
            return easyc::cli::CommandMerge(line);
        case Command::Outline:
        case Command::Source:
        case Command::Search:
            easyc::SetGlobalOptions(line.options);
            return easyc::cli::CommandSourceExport(line, line.command);
        case Command::ExportEz:
            easyc::SetGlobalOptions(line.options);
            return easyc::cli::CommandExportEz(line);
    }
    std::cout << easyc::config::UsageText();
    return 2;
}

}  // namespace

#if defined(_WIN32)

int wmain(int argc, wchar_t** argv) {
    std::vector<std::string> args;
    args.reserve(static_cast<std::size_t>(argc));
    for (int i = 1; i < argc; ++i)  // argv[0] 是程序名，不参与解析
        args.push_back(easyc::text::WideToUtf8(argv[i]));
    return Run(args);
}

#else

int main(int argc, char** argv) {
    std::vector<std::string> args(argv + 1, argv + argc);
    return Run(args);
}

#endif
