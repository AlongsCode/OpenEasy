#pragma once

#include "easyc/config/command_line.hpp"
#include "easyc/program/model.hpp"
#include "easyc/program/source_map.hpp"
#include "easyc/program/source_offsets.hpp"
#include "easyc/project/ez_bridge.hpp"
#include "easyc/project/module_merge.hpp"
#include "easyc/project/support_library.hpp"
#include "easyc/rt/support_library_host.hpp"
#include "easyc/semantics/checker.hpp"
#include "easyc/util/text.hpp"
#include "eobjparse/archive/loader.hpp"
#include "eobjparse/sections/compile_conditions.hpp"
#include "eobjparse/sections/extended_attributes.hpp"
#include "eobjparse/sections/initial_modules.hpp"
#include "eobjparse/sections/lost_program.hpp"
#include "eobjparse/sections/module_record.hpp"
#include "eobjparse/sections/package_info.hpp"
#include "eobjparse/sections/resource.hpp"
#include "eobjparse/sections/system_info.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace easyc::cli {

using eobjparse::archive::Archive;
using easyc::config::Command;
using easyc::config::CommandLine;
using easyc::program::ProgramModel;
using easyc::text::Charset;

using UnitEventCache = std::map<std::pair<u16, u16>, std::vector<easyc::project::LibraryUnitEvent>>;
using CommandInfoCache = std::map<std::pair<u16, u32>, std::optional<easyc::project::LibraryCommandInfo>>;
using LibraryNamesCache = std::map<std::string, std::optional<easyc::rt::SupportLibraryNames>>;

// 命令都要的"读归档 + 系统信息 + 程序模型"：抽一次，避免 dump/info/ast/refs/ir 各抄一遍。
// ProgramModel 里的视图指向 Archive 的字节块，所以两者必须放在同一个对象里一起返回。
struct LoadedProgram {
    Archive archive;
    Charset charset = Charset::Gbk;
    easyc::program::ProgramModel model;
    std::optional<eobjparse::sections::LostProgram> savedNames;
    // 0x08 初始模块段：易模块相关、要投影进 program 对象的输入（空段也要代表空对象）。
    std::optional<eobjparse::sections::InitialModules> initialModules;
};

// --merge-modules 的结果：合并后的模型 + 是否有模块没加载（宿主的签名声明保守保留）。
struct MergedProgram {
    easyc::project::MergedProject project;
    bool missingModules = false;
};

void EnableUtf8Console();
std::filesystem::path PathFromUtf8(const std::string& text);
std::string AbsoluteSourcePath(const std::string& source);
std::expected<Archive, easyc::Diagnostic> LoadArchiveWithPassword(const CommandLine& line,
                                                                 std::string& password);

std::string Hex(std::uint64_t value, int width);
std::string Mark(bool ok);
std::string OnOff(bool value);
std::string SectionTitle(const eobjparse::archive::Section& section);
void PrintOptions();
int ReportArchiveChecksums(const Archive& archive);
void PrintOmitted(std::size_t count, std::size_t shown, const char* flag);
void PrintCheckWarnings(const easyc::semantics::CheckResult& result, const CommandLine& line,
                        const easyc::program::SourceIndex* sourceIndex = nullptr,
                        const easyc::program::SourceMap* sourceMap = nullptr);
void PrintEzLoadDiagnostics(const std::vector<easy_lang::EzDiagnostic>& diagnostics, std::size_t limit);
std::filesystem::path AnchorEzManifestPath(const easyc::project::LoadedEzProject& loadedEz);

easyc::project::SupportLibraryReport InspectSupportLibrariesOf(
    const easyc::program::ProgramModel& model, const std::string& source, const CommandLine* line = nullptr);
void PrintSupportLibraries(const easyc::project::SupportLibraryReport& report, bool verbose);
std::optional<bool> FindLibraryName(const easyc::project::SupportLibraryReport& report,
                                    LibraryNamesCache& cache, std::string_view name, bool constant,
                                    std::optional<easyc::semantics::LibraryCommandId>* command);
std::optional<u32> FindLibraryTypeState(const easyc::project::SupportLibraryReport& libraries,
                                        u16 library, u16 type, std::string* typeName = nullptr);
std::optional<easyc::project::LibraryCommandInfo> ProbeCommand(
    const easyc::project::SupportLibraryReport& libraries, u16 library, u32 command);
std::optional<easyc::i32> ProbeEnumElement(
    const easyc::project::SupportLibraryReport& libraries, u16 library, u16 type, u32 ordinal);
std::optional<double> ProbeNumericConstant(
    const easyc::project::SupportLibraryReport& libraries, u16 library, u16 ordinal);
std::optional<easyc::project::LibraryConstantValue> ProbeLibraryConstant(
    const easyc::project::SupportLibraryReport& libraries, u16 library, u16 ordinal);
std::optional<easyc::project::LibraryUnitProperty> ProbeUnitProperty(
    const easyc::project::SupportLibraryReport& libraries, u16 library, u16 type, u32 property);
std::optional<easyc::project::LibraryCommandInfo> FindCommandInfo(
    const easyc::project::SupportLibraryReport& libraries, u16 library, u32 command, CommandInfoCache& cache);
std::span<const easyc::project::LibraryUnitEvent> FindUnitEvents(
    const easyc::project::SupportLibraryReport& libraries, u16 library, u16 type, UnitEventCache& cache);

bool SelectTargetDeclarations(const CommandLine& line, LoadedProgram& loaded,
                              const eobjparse::sections::SystemInfo* system,
                              eobjparse::sections::ProgramResource& resource,
                              eobjparse::sections::PackageInfo& packages,
                              eobjparse::sections::CompileConditions& conditions,
                              eobjparse::sections::ExtendedAttributes& attributes,
                              const eobjparse::sections::ModuleRecords* moduleRecords = nullptr);
bool PreparePending(easyc::program::ProgramModel& model, const eobjparse::sections::ProgramResource& resource,
                    Charset charset, const CommandLine& line, const std::optional<MergedProgram>& merged,
                    const eobjparse::sections::SystemInfo* system,
                    easyc::program::SourceIndex* sources = nullptr,
                    const easyc::program::SourceMap* sourceMap = nullptr,
                    bool kReportErrors = true);
bool RequireRuntime(const easyc::project::SupportLibraryReport& libraries);

std::optional<LoadedProgram> LoadProgram(const CommandLine& line, std::string& password);
std::optional<MergedProgram> LoadMergedProgram(const LoadedProgram& loaded,
                                               const std::string& source,
                                               std::string& password,
                                               const eobjparse::sections::ProgramResource* hostResource = nullptr,
                                               const eobjparse::sections::CompileConditions* conditions = nullptr,
                                               const eobjparse::sections::ExtendedAttributes* hostAttributes = nullptr,
                                               const std::vector<std::pair<std::string, std::string>>& modulePasswords = {});
const easyc::program::Handler* ResolveHandler(const easyc::program::ProgramModel& model,
                                              const std::string& spec);

// 子命令入口
int CommandDump(const CommandLine& line);
int CommandInfo(const CommandLine& line);
int CommandScan(const CommandLine& line);
int CommandCheck(CommandLine line);
int CommandCompile(CommandLine line);
int CommandReach(CommandLine line);
int CommandMerge(const CommandLine& line);
int CommandAst(const CommandLine& line);
int CommandRefs(const CommandLine& line);
int CommandSourceExport(const CommandLine& line, Command cmd);
int CommandExportEz(const CommandLine& line);
int CommandHelp(const CommandLine& line);
int CommandVersion();
int CommandDoctor(const CommandLine& line);

}  // namespace easyc::cli
