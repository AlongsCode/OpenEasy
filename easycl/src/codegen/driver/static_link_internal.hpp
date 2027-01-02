#pragma once

#include "driver/static_link.hpp"
#include <filesystem>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace easyc::codegen::link_detail {

// 每次编译独享的临时工作目录，作用域结束自动清理。
struct LinkStageDirectory {
    std::filesystem::path path;

    LinkStageDirectory();
    ~LinkStageDirectory();
    LinkStageDirectory(const LinkStageDirectory &) = delete;
    LinkStageDirectory &operator=(const LinkStageDirectory &) = delete;
};

struct LldInvocation {
    std::filesystem::path exe;
    std::vector<std::wstring> prefixArgs;
};

bool readablePtr(const void *p);
edk::bytes readFile(const std::filesystem::path &path);
void saveBytes(const std::filesystem::path &file, std::span<const unsigned char> bytes);
std::wstring decodeNarrowToWide(const std::string &raw);
std::wstring quoteArg(const std::wstring &arg);
std::wstring getEnvWide(const wchar_t *name);
std::vector<wchar_t> buildChildEnvironment(const std::map<std::wstring, std::wstring> &overrides);

void runProcess(const std::filesystem::path &executable,
                const std::wstring &commandLine,
                const std::filesystem::path &cwd,
                const std::vector<wchar_t> *envBlock,
                const std::filesystem::path &logPath,
                bool showCommandLine,
                bool printLogOnSuccess);

std::filesystem::path currentExecutableDir();
std::filesystem::path resolveClangExecutable(const std::filesystem::path &installRoot);
std::filesystem::path resolveInstallRoot(const config::CommandLine &line);
std::vector<std::filesystem::path> collectProjectInputs(const EncodedProgram &g,
                                                        const config::CommandLine &line,
                                                        const config::TargetSpec &spec);

edk::bytes linkStaticLinuxX64(const LinkStageDirectory &stage,
                              const EncodedProgram &g,
                              const Libraries &libs,
                              const config::CommandLine &line,
                              const config::TargetSpec &spec,
                              const std::filesystem::path &installRoot);

edk::bytes linkElfStaticArchive(const LinkStageDirectory &stage,
                                const EncodedProgram &g,
                                const config::CommandLine &line,
                                const config::TargetSpec &spec,
                                const std::filesystem::path &installRoot);

edk::bytes linkAndroid(const LinkStageDirectory &stage,
                       const EncodedProgram &program,
                       const Libraries &libs,
                       const config::CommandLine &line,
                       const config::TargetSpec &spec,
                       const std::filesystem::path &root);

} // namespace easyc::codegen::link_detail
