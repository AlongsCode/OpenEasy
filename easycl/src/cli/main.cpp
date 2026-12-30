#include "easyc/codegen/compile.hpp"
#include <edk/attributes.hpp>
#include <edk/lib_package.hpp>
#include <edk/runtime_identity.hpp>
#include "easyc/config/settings.hpp"
#include "easyc/project/core_identity.hpp"
#include "easyc/project/ez_bridge.hpp"
#include "eobjparse/project.hpp"
#include "eobjparse/universal_controls.hpp"
#include "mcp_server.hpp"
#include "source_export.hpp"
// easyc —— 易语言编译器（重写版）的命令行入口。
//
// 命令行解析在 config::ParseCommandLine（cxxopts，和原版同一套库），这里只做分发。
// 约定：命令返回码 0 = 成功，1 = 输入/校验失败，2 = 用法错误。

#include <algorithm>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "eobjparse/archive/loader.hpp"
#include "easyc/command/builtin.hpp"
#include "easyc/config/command_line.hpp"
#include "easyc/config/target_spec.hpp"
#include "easyc/projection/input.hpp"
#include "easyc/program/calls.hpp"
#include "easyc/program/decode.hpp"
#include "easyc/program/classes.hpp"
#include "easyc/program/variables.hpp"
#include "easyc/project/module_merge.hpp"
#include "easyc/project/reachability.hpp"
#include "easyc/semantics/checker.hpp"
#include "easyc/config/options.hpp"
#include "eobjparse/sections/program.hpp"
#include "easyc/program/names.hpp"
#include "easyc/program/statement.hpp"
#include "easyc/program/static_locals.hpp"
#include "easyc/program/types.hpp"
#include "easyc/project/compile_conditions.hpp"
#include "easyc/project/entry.hpp"
#include "easyc/project/events.hpp"
#include "eobjparse/sections/initial_modules.hpp"
#include "eobjparse/sections/aux_info3.hpp"
#include "easyc/project/module_loader.hpp"
#include "eobjparse/sections/module_record.hpp"
#include "eobjparse/sections/lost_program.hpp"
#include "easyc/project/package_functions.hpp"
#include "eobjparse/sections/resource.hpp"
#include "easyc/project/support_library.hpp"
#include "eobjparse/sections/system_info.hpp"
#include "eobjparse/sections/user_info.hpp"
#include "easyc/rt/support_library_host.hpp"
#include "easyc/util/prompt.hpp"
#include "easyc/util/text.hpp"
#include "easyc/version.hpp"

#if defined(_WIN32)
#include <windows.h>
#include "../../../tools/toolchain/android_paths.hpp"
#include "../../../tools/toolchain/desktop_paths.hpp"
#endif

namespace {

using eobjparse::archive::Archive;
using easyc::config::Command;
using easyc::config::CommandLine;
using easyc::program::ProgramModel;
using easyc::project::EntryPoint;
using eobjparse::sections::SystemInfo;
using eobjparse::sections::UserInfo;
using easyc::text::Charset;
using easyc::i32;
using easyc::u16;
using easyc::u32;

void EnableUtf8Console() {
#if defined(_WIN32)
    ::SetConsoleOutputCP(CP_UTF8);
#endif
}

std::filesystem::path PathFromUtf8(const std::string& text) {
#if defined(_WIN32)
    return std::filesystem::path(easyc::text::Utf8ToWide(text));
#else
    return std::filesystem::path(text);
#endif
}

// 密码来源优先级：--password= / EASYC_PASSWORD 环境变量 / 交互提示。
std::expected<Archive, easyc::Diagnostic> LoadArchiveWithPassword(const CommandLine& line,
                                                                 std::string& password) {
    if (password.empty()) {
#if defined(_WIN32)
        wchar_t buffer[512] = {};
        const DWORD length = ::GetEnvironmentVariableW(L"EASYC_PASSWORD", buffer, 512);
        if (length > 0 && length < 512)
            password = easyc::text::WideToUtf8(buffer);
#else
        if (const char* env = std::getenv("EASYC_PASSWORD"); env && *env)
            password = env;
#endif
    }
    auto loaded = eobjparse::archive::LoadArchiveFile(PathFromUtf8(line.source), password);
    if (loaded)
        return std::move(loaded->archive);
    if (loaded.error().code != "A0012")
        return std::unexpected(easyc::FromEobjparse(loaded.error()));
    password = easyc::util::PromptPassword("该 .e 已加密，请输入访问密码：");
    if (password.empty())
        return std::unexpected(easyc::FromEobjparse(loaded.error()));  // 用户放弃：保留"需要密码"的原始报错
    auto unlocked = eobjparse::archive::LoadArchiveFile(PathFromUtf8(line.source), password);
    if (!unlocked)
        return std::unexpected(easyc::FromEobjparse(unlocked.error()));
    return std::move(unlocked->archive);
}

std::string Hex(std::uint64_t value, int width) {
    std::ostringstream stream;
    stream << "0x" << std::hex << std::uppercase << std::setw(width) << std::setfill('0') << value;
    return stream.str();
}

std::string Mark(bool ok) { return ok ? "OK" : "FAIL"; }
std::string OnOff(bool value) { return value ? "on" : "off"; }

std::string SectionTitle(const eobjparse::archive::Section& section) {
    if (!section.name.empty())
        return section.name;
    if (section.kind)
        return std::string(eobjparse::archive::SectionKindName(*section.kind));
    return "未知段";
}

void PrintOptions() {
    const auto& options = easyc::GlobalOptions();
    std::cout << "选项: bounds-check=" << OnOff(options.boundsCheck)
              << " check-byref=" << OnOff(options.checkByRef)
              << " dll-stack-check=" << OnOff(options.dllStackCheck)
              << " check-dead-loop=" << OnOff(options.checkDeadLoop)
              << " strict-archive=" << OnOff(options.strictArchive) << '\n';
}

void PrintSectionTable(const Archive& archive) {
    std::cout << easyc::text::PadRight("偏移", 12) << easyc::text::PadRight("序号", 6)
              << easyc::text::PadRight("段标识", 12) << easyc::text::PadRight("名称", 24)
              << easyc::text::PadRight("尺寸", 10) << easyc::text::PadRight("记录校验", 10)
              << "段体校验" << '\n';
    for (const auto& section : archive.sections) {
        std::cout << easyc::text::PadRight(Hex(section.headerOffset, 8), 12)
                  << easyc::text::PadRight(std::to_string(section.sequence), 6)
                  << easyc::text::PadRight(Hex(section.id, 8), 12)
                  << easyc::text::PadRight(SectionTitle(section), 24)
                  << easyc::text::PadRight(std::to_string(section.data.size()), 10)
                  << easyc::text::PadRight(Mark(section.recordChecksumOk), 10)
                  << Mark(section.dataChecksumOk) << '\n';
    }
}

void PrintPreview(const Archive& archive, std::size_t limit) {
    if (limit == 0)
        return;
    std::cout << "\n段体预览（每段前 " << limit << " 字节）:\n";
    for (const auto& section : archive.sections) {
        if (section.data.empty())
            continue;
        std::cout << "  " << easyc::text::PadRight(SectionTitle(section), 24) << ':';
        const std::size_t count = std::min(limit, section.data.size());
        for (std::size_t i = 0; i < count; ++i) {
            std::ostringstream byte;
            byte << ' ' << std::hex << std::uppercase << std::setw(2) << std::setfill('0')
                 << static_cast<unsigned>(section.data[i]);
            std::cout << byte.str();
        }
        if (section.data.size() > count)
            std::cout << " ...";
        std::cout << '\n';
    }
}

void PrintCompileParts(const Archive& archive) {
    std::cout << "\n参与编译的段:\n"
              << "  " << easyc::text::PadRight("序号", 6) << easyc::text::PadRight("段名", 26)
              << easyc::text::PadRight("角色", 10) << "尺寸\n";
    std::size_t compileCount = 0;
    std::uint64_t compileBytes = 0;
    for (const auto& section : archive.sections) {
        const auto role =
            section.kind ? eobjparse::archive::RoleOf(*section.kind) : std::optional<eobjparse::archive::SectionRole>{};
        const std::string_view roleName =
            role ? eobjparse::archive::SectionRoleName(*role) : std::string_view("未知");
        std::cout << "  " << easyc::text::PadRight(std::to_string(section.sequence), 6)
                  << easyc::text::PadRight(SectionTitle(section), 26)
                  << easyc::text::PadRight(roleName, 10) << section.data.size() << '\n';
        if (role && *role == eobjparse::archive::SectionRole::Compile) {
            ++compileCount;
            compileBytes += section.data.size();
        }
    }
    std::cout << "  其中参与编译 " << compileCount << " 段，共 " << compileBytes << " 字节\n";
}

void PrintSystemInfo(const std::optional<SystemInfo>& info) {
    std::cout << "\n工程配置（系统信息段）:\n";
    if (!info) {
        std::cout << "  （没有系统信息段，按窗口工程处理）\n";
        return;
    }
    std::cout << "  编译器版本: 易语言 " << info->major << '.' << info->minor
              << "   源码版本: " << info->sourceMajor << '.' << info->sourceMinor << '\n'
              << "  文件类型: " << eobjparse::sections::FileTypeName(info->fileType)
              << "   编译目标: " << eobjparse::sections::CompileTargetName(info->target)
              << "   字符集: " << easyc::text::CharsetName(info->charset) << '\n';
}

void PrintUserInfo(const std::optional<UserInfo>& info, bool verbose) {
    std::cout << "\n用户信息（用户信息段）:\n";
    if (!info) {
        std::cout << "  （没有用户信息段）\n";
        return;
    }
    const auto line = [&](std::string_view label, const std::string& value, bool detail) {
        if (!detail && value.empty())
            return;
        std::cout << "  " << easyc::text::PadRight(label, 16) << value << '\n';
    };
    line("程序名称", info->programName.empty() ? "（未命名）" : info->programName, true);
    line("程序说明", info->programDescription, verbose);
    line("作者", info->author, verbose);
    line("版权", info->copyright, verbose);
    line("版本", std::to_string(info->major) + '.' + std::to_string(info->minor) + '.' +
                     std::to_string(info->build) + '.' + std::to_string(info->revision),
         true);
    std::cout << "  写版本信息: " << OnOff(info->writeVersionInApp)
              << "   导出类公开方法: " << OnOff(info->exportPublicClassMethods) << '\n';
    if (verbose) {
        line("邮编", info->postalCode, true);
        line("地址", info->address, true);
        line("电话", info->phone, true);
        line("传真", info->fax, true);
        line("邮件", info->email, true);
        line("主页", info->homepage, true);
        line("编译插件", info->compilerPlugin, true);
    }
}

void PrintLibraries(const ProgramModel& model) {
    for (const auto& library : model.libraries) {
        std::cout << "  库: " << library.file << ' ' << library.major << '.' << library.minor << ' '
                  << library.name;
        if (!library.wellFormed)
            std::cout << "（描述符不是 5 段）";
        std::cout << '\n';
    }
}

void PrintEntry(const std::expected<EntryPoint, easyc::Diagnostic>& entry) {
    std::cout << "\n入口: ";
    if (!entry) {
        std::cout << "无法确定（" << entry.error().message << "）\n";
        return;
    }
    if (entry->kind == easyc::project::EntryKind::None) {
        std::cout << "无（易模块）\n";
        return;
    }
    std::cout << entry->name << "（" << easyc::project::EntryKindName(entry->kind) << "，"
              << Hex(entry->id, 8);
    if (entry->assembly != 0)
        std::cout << "，程序集 " << Hex(entry->assembly, 8);
    std::cout << "）\n";
}

std::string TypeLabel(u32 id) {
    const std::string_view name = easyc::program::BuiltinTypeName(id);
    if (name.empty())
        return Hex(id, 8);
    return std::string(name) + " " + Hex(id, 8);
}

void PrintVariableList(const std::vector<easyc::program::Variable>& variables,
                       std::string_view label) {
    if (variables.empty())
        return;
    std::cout << "      " << label << "(" << variables.size() << "): ";
    for (std::size_t i = 0; i < variables.size(); ++i) {
        if (i != 0)
            std::cout << ", ";
        std::cout << variables[i].name << ' ' << TypeLabel(variables[i].type) << " #" << Hex(variables[i].id, 8);
        if (variables[i].dimensions > 0)
            std::cout << "[" << static_cast<unsigned>(variables[i].dimensions) << "维]";
    }
    std::cout << '\n';
}

void PrintProgramSummary(const ProgramModel& model) {
    std::cout << "  allocatedId: " << model.allocatedId << "   flag: " << Hex(model.flags, 8)
              << "   mainMethod: " << Hex(model.mainMethod, 8) << '\n';
    PrintLibraries(model);
    std::cout << "  程序集 " << model.assemblies.size() << " / 子程序 " << model.handlers.size()
              << " / 全局变量 " << model.globals.size() << " / 数据类型 "
              << model.dataTypes.size() << " / Dll 命令 " << model.dllCommands.size() << '\n';
}

// 投影前置的静态局部变量迁移（原版 PrepareStaticLocals）：只统计，不改变本命令的语义输出。
void PrintStaticLocals(const ProgramModel& model) {
    auto migration = easyc::program::PrepareStaticLocals(model);
    std::cout << "\n静态局部变量（投影前置迁移）: ";
    if (!migration) {
        std::cout << "不迁移（" << migration.error().ToString() << "）\n";
        return;
    }
    const auto& stats = migration->stats;
    std::cout << stats.movedLocals << " 个 / 涉及子程序 " << stats.rewrittenHandlers << " 个";
    if (stats.movedLocals != 0)
        std::cout << "   全局变量 " << stats.globalsBefore << " → " << stats.globalsAfter;
    std::cout << '\n';
}

void PrintProgramDetails(const ProgramModel& model) {
    if (!model.assemblies.empty()) {
        std::cout << "\n程序集:\n";
        for (const auto& assembly : model.assemblies) {
            std::cout << "  " << Hex(assembly.id, 8) << "  "
                      << easyc::text::PadRight(assembly.name, 28) << " 变量 "
                      << assembly.variableList.size() << "  成员 " << assembly.members.size()
                      << '\n';
            PrintVariableList(assembly.variableList, "变量");
            if (!assembly.remark.empty())
                std::cout << "      备注: " << assembly.remark << '\n';
        }
    }
    if (!model.handlers.empty()) {
        std::cout << "\n子程序:\n";
        for (const auto& handler : model.handlers) {
            std::cout << "  " << Hex(handler.id, 8) << "  "
                      << easyc::text::PadRight(handler.name, 28) << " 程序集 "
                      << Hex(handler.assembly, 8) << "  参数 " << handler.argumentCount
                      << "  局部 " << handler.localCount << "  标志 " << Hex(handler.flags, 4)
                      << (handler.IsPublic() ? " 公开" : "") << "  语句流 "
                      << handler.code.statements.size() << " 字节\n";
            PrintVariableList(handler.argumentVariables, "参数");
            PrintVariableList(handler.localVariables, "局部");
            if (!handler.remark.empty())
                std::cout << "      备注: " << handler.remark << '\n';
        }
    }
    if (!model.globals.empty()) {
        std::cout << "\n全局变量:\n";
        for (const auto& variable : model.globals)
            std::cout << "  " << Hex(variable.id, 8) << "  "
                      << easyc::text::PadRight(variable.name, 28) << " 类型 "
                      << TypeLabel(variable.type) << "  标志 " << Hex(variable.flags, 4) << '\n';
    }
    if (!model.dataTypes.empty()) {
        std::cout << "\n数据类型:\n";
        for (const auto& dataType : model.dataTypes)
            std::cout << "  " << Hex(dataType.id, 8) << "  "
                      << easyc::text::PadRight(dataType.name, 28) << " 成员 "
                      << dataType.memberCount << "  标志 " << Hex(dataType.flags, 8) << '\n';
    }
    if (!model.dllCommands.empty()) {
        std::cout << "\nDll 命令:\n";
        for (const auto& command : model.dllCommands)
            std::cout << "  " << Hex(command.id, 8) << "  "
                      << easyc::text::PadRight(command.name, 28) << " " << command.library << '!'
                      << command.api << "  参数 " << command.parameterCount << "  返回 "
                      << Hex(command.returnType, 8) << '\n';
    }
}

bool PrintProgramTables(const Archive& archive, Charset charset, bool verbose) {
    auto model = eobjparse::sections::ReadProgram(archive, charset);
    if (!model) {
        std::cerr << "error: " << model.error().ToString() << '\n';
        return false;
    }
    std::cout << "\n程序段:\n";
    PrintProgramSummary(*model);
    if (verbose)
        PrintProgramDetails(*model);
    return true;
}

// 易模块记录段2（0x0F）：与 0x0C 同源的每模块一条记录。记录体字段语义未知，
// 这里只打印记录帧（flag / 不透明体长度 / 尾串），不编造字段含义。
void PrintModuleRecords2(const Archive& archive, Charset charset, u32 primaryCount, bool verbose) {
    if (!archive.Find(eobjparse::archive::SectionKind::ModuleRecord2))
        return;  // 没有该段：不打印（大部分桌面版另存的工程都没有）
    auto records = eobjparse::sections::ReadModuleRecords2(archive, primaryCount, charset);
    if (!records) {
        std::cerr << "warning: " << records.error().ToString() << '\n';
        return;
    }
    std::cout << "\n易模块记录段2: " << records->records.size() << " 条记录（易模块记录段 "
              << primaryCount << " 个模块）";
    if (!records->countMatchesPrimary)
        std::cout << "；数量不一致，原版会跳过本段";
    std::cout << '\n';
    if (!verbose)
        return;
    for (std::size_t index = 0; index < records->records.size(); ++index) {
        const auto& record = records->records[index];
        const std::size_t credBytes =
            record.hasCredentialRecord ? eobjparse::sections::kModuleCredentialTotalBytes : 0u;
        std::cout << "  [" << index << "] flag=" << Hex(record.hasCredentialRecord, 8) << " 体 "
                  << credBytes << " 字节 尾串 \"" << record.deadTrailingString << "\"";
        if (record.hasCredentialRecord != 0) {
            std::cout << "  体前 8 字节:";
            for (std::size_t i = 0; i < 8 && i < record.credential.streamState.size(); ++i)
                std::cout << ' ' << Hex(record.credential.streamState[i], 2);
        }
        std::cout << '\n';
    }
}

// 初始模块段（0x08，易模块相关）：初始模块名 + 不透明 blob。原版/桌面版即使遇到空段也保留
// 空对象，5.9 投影要写出这个对象（native_ide_project_snapshot59.cpp:253-259）。
void PrintInitialModules(
    const std::expected<eobjparse::sections::InitialModules, eobjparse::Diagnostic>& modules,
    bool verbose) {
    std::cout << "\n初始模块（初始模块段）: ";
    if (!modules) {
        std::cout << "读取失败（" << modules.error().message << "）\n";
        return;
    }
    std::cout << modules->Count() << " 个";
    if (!modules->rawHandlerIds.empty())
        std::cout << "，blob " << modules->rawHandlerIds.size() << " 字节";
    std::cout << '\n';
    if (!verbose)
        return;
    for (const auto& name : modules->names)
        std::cout << "  " << name << '\n';
}

// 编译条件信息段（0x11）：激活索引 + 标签数组 + 宏数组。标签只是 IDE 显示名，
// 宏文本才是编译输入。此处只显示归档中保存的方案。
void PrintCompileConditions(const Archive& archive, Charset charset, bool verbose) {
    auto conditions = eobjparse::sections::ReadCompileConditions(archive, charset);
    if (!conditions) {
        std::cerr << "warning: " << conditions.error().ToString() << '\n';
        return;
    }
    if (!conditions->present)
        return;  // 没配置编译条件：不打印（语料里绝大多数工程都没有）
    std::cout << "\n编译条件信息段: " << conditions->labels.size() << " 项";
    if (conditions->HasActive()) {
        std::cout << "，激活第 " << (conditions->activeIndex + 1) << " 项「"
                  << conditions->labels[static_cast<std::size_t>(conditions->activeIndex)]
                  << "」 宏 \"" << *conditions->ActiveMacros() << "\"";
    } else if (conditions->activeIndex < 0) {
        std::cout << "，没有激活项";
    } else {
        std::cout << "，激活索引 " << conditions->activeIndex << " 越界";
    }
    if (!conditions->extraTrailing.empty())
        std::cout << "，段尾 " << conditions->extraTrailing.size() << " 字节未解释";
    std::cout << '\n';
    if (!verbose)
        return;
    for (std::size_t index = 0; index < conditions->labels.size(); ++index) {
        std::cout << (static_cast<i32>(index) == conditions->activeIndex ? "  * " : "    ")
                  << easyc::text::PadRight(conditions->labels[index], 22) << " 宏 \""
                  << conditions->macros[index] << "\"\n";
    }
}

int CommandDump(const CommandLine& line) {
    std::string password = line.password;
    auto archive = LoadArchiveWithPassword(line, password);
    if (!archive) {
        std::cerr << "error: " << archive.error().ToString() << '\n';
        return 1;
    }
    std::cout << "文件: " << line.source << '\n'
              << "段数: " << archive->sections.size() << '\n'
              << "尾部字节: " << archive->trailingBytes << '\n';
    PrintOptions();
    PrintSectionTable(*archive);
    PrintPreview(*archive, line.preview);

    auto systemInfo = eobjparse::sections::ReadSystemInfo(*archive);
    if (systemInfo)
        PrintSystemInfo(*systemInfo);
    const Charset charset = systemInfo ? systemInfo->charset : Charset::Gbk;
    if (line.tables) {
        if (!PrintProgramTables(*archive, charset, line.verbose))
            return 1;
        const auto moduleRecords = eobjparse::sections::ReadModuleRecords(*archive, charset);
        PrintModuleRecords2(*archive, charset,
                            moduleRecords ? static_cast<u32>(moduleRecords->modules.size()) : 0,
                            line.verbose);
        PrintCompileConditions(*archive, charset, line.verbose);
    }
    return 0;
}

using UnitEventCache = std::map<std::pair<u16, u16>, std::vector<easyc::project::LibraryUnitEvent>>;
std::span<const easyc::project::LibraryUnitEvent> FindUnitEvents(
    const easyc::project::SupportLibraryReport& libraries, u16 library, u16 type, UnitEventCache& cache);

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

std::string AbsoluteSourcePath(const std::string& source) {
    const auto path = std::filesystem::absolute(easyc::text::Utf8ToWide(source)).lexically_normal();
    return easyc::text::WideToUtf8(path.wstring());
}

std::optional<LoadedProgram> LoadProgram(const CommandLine& line, std::string& password);

// --merge-modules 的结果：合并后的模型 + 是否有模块没加载（宿主的签名声明保守保留）。
struct MergedProgram {
    easyc::project::MergedProject project;
    bool missingModules = false;
};

// 读 0x0C 段、按需加载 .ec、把宿主签名声明换成模块真实声明。
// 缺模块的工程照常返回：MergeModules 跳过加载失败的模块并保留宿主签名（与默认模型一致）。
std::optional<MergedProgram> LoadMergedProgram(const LoadedProgram& loaded,
                                               const std::string& source,
                                               std::string& password,
                                               const eobjparse::sections::ProgramResource* hostResource = nullptr,
                                               const eobjparse::sections::CompileConditions* conditions = nullptr,
                                               const eobjparse::sections::ExtendedAttributes* hostAttributes = nullptr,
                                               const std::vector<std::pair<std::string, std::string>>& modulePasswords = {});

// 支持库依赖（原版 ECodeLoadOrdinaryLibrary / ELibDir / ECodeLibraryCountsValid）：
// 程序段里的库描述符 -> 候选 .fnl/.fne（安装目录、工程目录）-> Windows 下经 32 位
// sdkprobe.exe 读 LIB_INFO -> 描述符校验 + "本工程用量是否超出已安装库容量"。
easyc::project::SupportLibraryReport InspectSupportLibrariesOf(
    const easyc::program::ProgramModel& model, const std::string& source, const CommandLine* line = nullptr) {
    const auto projectDirectory =
        std::filesystem::path(easyc::text::Utf8ToWide(source)).parent_path();
    const std::string projectPath = projectDirectory.empty()
                                        ? std::string()
                                        : easyc::text::WideToUtf8(projectDirectory.wstring());
    std::string librarySource;
    std::string libraryDirectory;
    if (line && !line->toolchain.empty()) {
        libraryDirectory = easyc::text::WideToUtf8(easyc::codegen::SupportLibraryDirectory(*line).wstring());
        librarySource = "--toolchain";
    } else {
        libraryDirectory = easyc::rt::FindSupportLibraryDirectory(&librarySource);
    }
    auto report = easyc::project::InspectSupportLibraries(
        model, libraryDirectory, projectPath,
        [](const std::string& path, std::string& error) {
            return easyc::rt::ProbeSupportLibrary(path, error);
        });
    report.libraryDirectorySource = std::move(librarySource);
    return report;
}

void PrintSupportLibraries(const easyc::project::SupportLibraryReport& report, bool verbose) {
    using easyc::project::SupportLibraryState;
    if (report.libraries.empty())
        return;
    std::cout << "\n支持库（程序段引用）: " << report.libraries.size() << " 个（已加载 "
              << report.Loaded() << " / 缺失文件 " << report.MissingFiles() << " / 异常 "
              << report.Failed() << "）";
    if (!report.probed && report.libraries.size() != report.MissingFiles()) {
        std::cout << "；没有加载 .fne（"
                  << (report.probeError.empty() ? "缺少 32 位 SDK 助手" : report.probeError) << "）";
    }
    if (!report.requirementsKnown)
        std::cout << "；库需求向量与库数不一致，用量未校验";
    if (report.libraryDirectory.empty()) {
        std::cout << "；找不到 ERT，请检查工具链 libs/ert/native/win32/ert.fne（或旧版 lib/win32/ert.fne）";
    } else if (verbose) {
        std::cout << "；库目录 " << report.libraryDirectory;
        if (!report.libraryDirectorySource.empty())
            std::cout << "（来自 " << report.libraryDirectorySource << "）";
    }
    std::cout << '\n';
    for (const auto& status : report.libraries) {
        const bool problem = status.state != SupportLibraryState::Loaded;
        if (!verbose && !problem)
            continue;
        std::cout << "  " << (status.index + 1) << "  "
                  << easyc::text::PadRight(status.fileName, 20)
                  << easyc::project::SupportLibraryStateName(status.state);
        if (!status.installed.guid.empty())
            std::cout << "  " << status.installed.name << " " << status.installed.major << "."
                      << status.installed.minor << "." << status.installed.build << " 容量 "
                      << status.installed.commandCount << "/" << status.installed.dataTypeCount
                      << "/" << status.installed.constantCount;
        if (status.requirement.Any())
            std::cout << "  需求 " << status.requirement.commands << "/"
                      << status.requirement.types << "/" << status.requirement.constants;
        if (!status.detail.empty())
            std::cout << "：" << status.detail;
        std::cout << '\n';
        if (verbose && !status.resolvedPath.empty())
            std::cout << "      文件: " << status.resolvedPath << '\n';
        if (verbose && status.resolvedPath.empty() && !status.candidates.empty()) {
            std::cout << "      候选:";
            for (const auto& candidate : status.candidates)
                std::cout << ' ' << candidate;
            std::cout << '\n';
        }
    }
}

int ReportArchiveChecksums(const Archive& archive) {
    const bool strict = easyc::GlobalOptions().strictArchive;
    int failures = 0;
    for (const auto& section : archive.sections) {
        if (!section.recordChecksumOk) {
            std::cerr << (strict ? "error: " : "warning: ") << "段 " << section.sequence << "（"
                      << Hex(section.id, 8) << "）记录校验不符\n";
            ++failures;
        }
        if (!section.dataChecksumOk) {
            std::cerr << (strict ? "error: " : "warning: ") << "段 " << section.sequence << "（"
                      << Hex(section.id, 8) << "）段体校验不符\n";
            ++failures;
        }
    }
    if (archive.trailingBytes != 0)
        std::cerr << "warning: 段链结束后还有 " << archive.trailingBytes << " 字节\n";
    return failures;
}

using CommandInfoCache = std::map<std::pair<u16, u32>, std::optional<easyc::project::LibraryCommandInfo>>;
using LibraryNamesCache = std::map<std::string, std::optional<easyc::rt::SupportLibraryNames>>;

std::optional<bool> FindLibraryName(const easyc::project::SupportLibraryReport& report,
                                   LibraryNamesCache& cache, std::string_view name, bool constant,
                                   std::optional<easyc::semantics::LibraryCommandId>* command) {
    bool complete = true;
    const auto fold = [](unsigned char ch) {
        return ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch;
    };
    for (const auto& library : report.libraries) {
        if (library.state != easyc::project::SupportLibraryState::Loaded) {
            complete = false;
            continue;
        }
        const auto [entry, added] = cache.try_emplace(library.resolvedPath);
        if (added) {
            std::string error;
            entry->second = easyc::rt::ProbeSupportLibraryNames(
                library.resolvedPath, library.installed.guid, error);
        }
        if (!entry->second) {
            complete = false;
            continue;
        }
        const auto& names = constant ? entry->second->constants : entry->second->commands;
        const auto match = std::ranges::find_if(names, [&](const auto& candidate) {
            return std::ranges::equal(candidate, name, {}, fold, fold);
        });
        if (match != names.end()) {
            if (command && !constant)
                *command = std::pair{static_cast<u16>(&library - report.libraries.data()),
                                    static_cast<u32>(match - names.begin())};
            return true;
        }
    }
    return complete ? std::optional<bool>{false} : std::nullopt;
}

std::optional<u32> FindLibraryTypeState(const easyc::project::SupportLibraryReport& libraries,
                                        u16 library, u16 type, std::string* typeName = nullptr);

std::optional<easyc::project::LibraryCommandInfo> FindCommandInfo(
    const easyc::project::SupportLibraryReport& libraries, u16 library, u32 command, CommandInfoCache& cache);

std::optional<easyc::project::LibraryConstantValue> ProbeLibraryConstant(
    const easyc::project::SupportLibraryReport& libraries, u16 library, u16 ordinal);

std::optional<easyc::project::LibraryUnitProperty> ProbeUnitProperty(
    const easyc::project::SupportLibraryReport& libraries, u16 library, u16 type, u32 property);

void PrintOmitted(std::size_t count, std::size_t shown, const char* flag) {
    if (count > shown)
        std::cerr << "  …（另有 " << count - shown << " 条，可调整 " << flag << " 或用 -v 查看）\n";
}

void PrintCheckWarnings(const easyc::semantics::CheckResult& result, const CommandLine& line,
                        const easyc::program::SourceIndex* sourceIndex = nullptr,
                        const easyc::program::SourceMap* sourceMap = nullptr) {
    std::size_t count = 0;
    for (const auto& warning : result.OfSeverity(easyc::Severity::Warning)) {
        const auto text = easyc::semantics::DeclarationWarningText(warning);
        if (text.empty() && !line.verbose && !line.maxWarnings)
            continue;
        if (++count > line.WarningLimit())
            continue;
        const auto locTag = easyc::semantics::FormatDiagnosticLocationTag(warning, sourceIndex, sourceMap);
        if (!text.empty())
            std::cerr << text << locTag << '\n';
        else
            std::cerr << "  warning: " << warning.ToString() << locTag << '\n';
    }
    PrintOmitted(count, line.WarningLimit(), "--max-warnings");
}

bool SelectTargetDeclarations(const CommandLine& line, LoadedProgram& loaded,
                              const eobjparse::sections::SystemInfo* system,
                              eobjparse::sections::ProgramResource& resource,
                              eobjparse::sections::PackageInfo& packages,
                              eobjparse::sections::CompileConditions& conditions,
                              eobjparse::sections::ExtendedAttributes& attributes,
                              const eobjparse::sections::ModuleRecords* moduleRecords = nullptr) {
    using namespace eobjparse::sections;
    auto cc = ReadCompileConditions(loaded.archive, loaded.charset);
    auto attrs = ReadExtendedAttributes(loaded.archive);
    if (!cc || !attrs) {
        std::cerr << "error: " << (cc ? attrs.error().ToString() : cc.error().ToString()) << '\n';
        return false;
    }
    conditions = std::move(*cc);
    conditions.target = easyc::project::TargetMacros(line, system);
    if (line.WarningLimit()) {
        for (const auto& macro : BuiltinCompileMacros())
            if (conditions.ShadowsBuiltin(macro))
                std::cerr << "警告：自定义宏 “" << macro.name << "” 与内置宏同名，沿用工程方案。请重命名自定义宏。\n";
    }
    attributes = std::move(*attrs);
    if (line.verbose) {
        std::cout << "目标内置宏：";
        for (const auto& macro : BuiltinCompileMacros())
            if (macro.enabled(*conditions.target) && !conditions.ShadowsBuiltin(macro)) std::cout << ' ' << macro.name;
        std::cout << '\n';
    }
    if (!loaded.savedNames) loaded.savedNames.emplace();
    if (auto result = easyc::project::FilterConditionalMethods(loaded.model, resource, packages,
            *loaded.savedNames, conditions, &attributes, loaded.charset,
            system && system->target == CompileTarget::UniversalApp, nullptr, moduleRecords); !result) {
        std::cerr << "错误(10203): " << result.error() << '\n';
        return false;
    }
    return true;
}

bool PreparePending(easyc::program::ProgramModel& model, const eobjparse::sections::ProgramResource& resource,
                    Charset charset, const CommandLine& line, const std::optional<MergedProgram>& merged,
                    const eobjparse::sections::SystemInfo* system,
                    easyc::program::SourceIndex* sources = nullptr,
                    const easyc::program::SourceMap* sourceMap = nullptr,
                    bool kReportErrors = true) {
    try {
        easyc::codegen::PreparePendingForAnalysis(model, resource, charset, line,
                                                  merged ? &merged->project : nullptr, system,
                                                  sources, sourceMap);
        return true;
    } catch (const easyc::codegen::CompilationError& error) {
        for (size_t i = 0; i < std::min(error.diagnostics.size(), line.ErrorLimit()); ++i)
            if (kReportErrors) std::cerr << error.diagnostics[i] << std::endl;
    } catch (const std::exception& error) {
        std::cerr << "easycl: " << error.what() << std::endl;
    }
    return false;
}

bool RequireRuntime(const easyc::project::SupportLibraryReport& libraries) {
    if (!libraries.libraries.empty() &&
        libraries.libraries.front().state == easyc::project::SupportLibraryState::Loaded)
        return true;
    std::cerr << "错误：无法验证 ERT 核心运行时，请检查工具链 libs/ert/native/win32/ert.fne（或旧版 lib/win32/ert.fne）。\n";
    return false;
}

void PrintEzLoadDiagnostics(const std::vector<easy_lang::EzDiagnostic>& diagnostics, std::size_t limit) {
    std::size_t shown = 0;
    for (const auto& d : diagnostics) {
        if (!d.is_error) continue;
        if (shown >= limit) continue;
        ++shown;
        const std::string where = easy_lang::format_source_location(d.location);
        std::cerr << "  [" << d.code << "] ";
        if (!where.empty()) std::cerr << where << " ";
        std::cerr << d.message << '\n';
    }
}

std::filesystem::path AnchorEzManifestPath(const easyc::project::LoadedEzProject& loadedEz) {
    std::filesystem::path manifest = !loadedEz.manifestPath.empty()
                                         ? loadedEz.manifestPath
                                         : easy_lang::find_eproj_in_dir(loadedEz.rootDir);
    if (manifest.empty()) {
        manifest = loadedEz.rootDir /
                   easy_lang::utf8_to_fs_path(
                       easy_lang::default_eproj_filename(loadedEz.project.user.programName));
    } else if (!manifest.has_parent_path() && !loadedEz.rootDir.empty()) {
        manifest = loadedEz.rootDir / manifest;
    }
    return manifest;
}

int CommandCheckEz(CommandLine line) {
    easyc::project::EzLoadOptions ezOpts;
    if (!line.toolchain.empty()) {
        ezOpts.supportLibraryDir =
            easyc::text::WideToUtf8(easyc::codegen::SupportLibraryDirectory(line).wstring());
    }
    ezOpts.modulePassword = line.password;
    ezOpts.modulePasswords = line.modulePasswords;
    easyc::project::LoadedEzProject loadedEz;
    if (!easyc::project::LoadEzProject(PathFromUtf8(line.source), loadedEz, ezOpts)) {
        PrintEzLoadDiagnostics(loadedEz.diagnostics, line.ErrorLimit());
        return 1;
    }
    const std::string anchorPath = easy_lang::fs_path_to_utf8(AnchorEzManifestPath(loadedEz));
    if (line.sourceOrigin.empty()) line.sourceOrigin = anchorPath;

    auto& project = loadedEz.project;
    auto& model = project.program;
    auto& resource = project.resource;
    auto& systemInfo = project.system;
    auto& packages = project.packages;
    auto& conditions = project.conditions;
    auto& extAttrs = project.extendedAttributes;
    const Charset charset = systemInfo.charset;

    if (auto issue = easyc::project::RuntimeError(model); !issue.empty()) {
        std::cerr << "easycl: " << issue << '\n';
        return 1;
    }

    std::cout << "OK: e26 工程 "
              << (project.user.programName.empty() ? loadedEz.rootDir.filename().string() : project.user.programName)
              << "（" << loadedEz.sourceFileCount << " 个源文件）\n";

    if (systemInfo.fileType == eobjparse::sections::FileType::Source) {
        const auto issues = eobjparse::sections::CheckSourceStatementIndices(model);
        if (!issues.empty()) {
            const auto limit = std::min(issues.size(), line.ErrorLimit());
            for (std::size_t i = 0; i < limit; ++i)
                std::cerr << "错误：" << issues[i].diagnostic.ToString() << '\n';
            PrintOmitted(issues.size(), limit, "--max-errors");
            return 1;
        }
    }

    auto libraries = InspectSupportLibrariesOf(model, line.SourceOrigin(), &line);
    PrintSupportLibraries(libraries, line.verbose);
    if (!RequireRuntime(libraries))
        return 1;

    easyc::program::SourceIndex sourceIndex;
    for (const auto& h : model.handlers)
        sourceIndex.handlers.try_emplace(h.id);

    conditions.target = easyc::project::TargetMacros(line, &systemInfo);
    if (line.WarningLimit()) {
        for (const auto& macro : eobjparse::sections::BuiltinCompileMacros())
            if (conditions.ShadowsBuiltin(macro))
                std::cerr << "警告：自定义宏 “" << macro.name << "” 与内置宏同名，沿用工程方案。请重命名自定义宏。\n";
    }
    if (auto result = easyc::project::FilterConditionalMethods(
            model, resource, packages, project.names, conditions, &extAttrs, charset,
            systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp,
            &sourceIndex, &project.modules, &loadedEz.sourceMap);
        !result) {
        std::cerr << "错误(10203): " << result.error() << '\n';
        return 1;
    }

    if (const auto formErr = eobjparse::universal::form_target_error(resource, systemInfo.target);
        !formErr.empty()) {
        std::cerr << "错误(10202): " << formErr << '\n';
        return 1;
    }

    auto loadedModules = easyc::project::LoadModules(
        project.modules, loadedEz.rootDir, charset, line.password, line.modulePasswords);
    bool missingModule = false;
    for (const auto& module : loadedModules.modules) {
        if (module.loaded) {
            if (auto issue = easyc::project::RuntimeError(module.model); !issue.empty()) {
                std::cerr << "模块“" << module.name << "”：" << issue << '\n';
                return 1;
            }
            continue;
        }
        missingModule = true;
        std::cerr << "error: " << module.error.ToString() << '\n';
    }

    std::optional<MergedProgram> mergedEz;
    if (!project.modules.modules.empty() && loadedModules.Loaded() > 0 && !missingModule) {
        auto report = easyc::project::AnalyzeModuleMerge(
            model, &resource, project.modules, loadedModules, charset);
        auto mergedProj = easyc::project::MergeModules(
            model, project.modules, std::move(loadedModules), &resource, charset,
            report, &project.names, &extAttrs);
        mergedEz.emplace(MergedProgram{std::move(mergedProj), false});
        easyc::project::RemapHostPackageNames(packages, model, mergedEz->project.model);
        libraries = InspectSupportLibrariesOf(mergedEz->project.model, line.SourceOrigin(), &line);
        if (!RequireRuntime(libraries))
            return 1;
    }

    auto& checkedModel = mergedEz ? mergedEz->project.model : model;
    const auto& checkedResource = mergedEz ? mergedEz->project.resource : resource;
    const auto& checkedNames = mergedEz ? mergedEz->project.savedNames : project.names;
    const auto& checkedExtAttrs = mergedEz ? mergedEz->project.extendedAttributes : extAttrs;

    const bool pending_ok = PreparePending(checkedModel, checkedResource, charset, line, mergedEz, &systemInfo,
                        &sourceIndex, &loadedEz.sourceMap, /*kReportErrors=*/true);

    CommandInfoCache commandCache;
    const auto findLibraryCommand = [&](u16 library, u32 command) {
        return FindCommandInfo(libraries, library, command, commandCache);
    };
    LibraryNamesCache namesCache;
    easyc::projection::Input input;
    input.program = &checkedModel;
    input.sourcePath = AbsoluteSourcePath(line.SourceOrigin());
    input.savedNames = &checkedNames;
    input.resource = &checkedResource;
    input.systemInfo = &systemInfo;
    input.userInfo = &project.user;
    input.compileConditions = &conditions;
    input.extendedAttributes = &checkedExtAttrs;
    input.sourceMap = &loadedEz.sourceMap;
    if (!checkedExtAttrs.entries.empty()) {
        const bool needsLibSchemas = std::ranges::any_of(checkedExtAttrs.entries, [](const auto& ea) {
            return edk::attrs::find_builtin_attr_schema(ea.name) == nullptr;
        });
        if (needsLibSchemas) {
            for (const auto& binding : libraries.libraries) {
                if (binding.state != easyc::project::SupportLibraryState::Loaded ||
                    !binding.installed.notifyPresent)
                    continue;
                std::string probeError;
                if (auto schemas = easyc::rt::ProbeLibraryAttrSchemas(
                        binding.resolvedPath, binding.installed.guid, probeError)) {
                    for (auto& s : *schemas)
                        input.libraryAttrSchemas.push_back(std::move(s));
                }
            }
        }
    }
    input.debugBuild = line.debug;
    input.findLibraryCommand = findLibraryCommand;
    input.findLibraryConstant = [&](u16 lib, u16 ordinal) { return ProbeLibraryConstant(libraries, lib, ordinal); };
    std::map<std::tuple<u16, u16, u32>, std::optional<easyc::project::LibraryUnitProperty>> unitPropertyCache;
    input.findUnitProperty = [&](u16 lib, u16 type, u32 property) {
        const auto key = std::tuple{lib, type, property};
        const auto [it, added] = unitPropertyCache.try_emplace(key);
        if (added)
            it->second = ProbeUnitProperty(libraries, lib, type, property);
        return it->second;
    };
    const auto targetSpec = easyc::config::TargetSpec::FromCommandLine(line, &systemInfo);
    auto semantics = easyc::semantics::CheckProgram(
        checkedModel, charset, &checkedResource, &checkedNames,
        mergedEz ? nullptr : &project.modules,
        &packages, mergedEz ? nullptr : &loadedModules, findLibraryCommand,
        [&](u16 library, u16 type) { return FindLibraryTypeState(libraries, library, type); },
        &systemInfo,
        [&](std::string_view name, bool constant, auto* command) {
            return FindLibraryName(libraries, namesCache, name, constant, command);
        },
        &input, false, targetSpec.is64Bit(), &sourceIndex, line.options.checkDeadLoop);
    {
        std::map<u16, std::optional<edk::platform::TableSnapshot>> platformTableCache;
        const auto findLibMeta = [&](u16 slot) -> std::optional<easyc::semantics::LibraryMetadataSummary> {
            if (slot >= libraries.libraries.size())
                return std::nullopt;
            const auto& binding = libraries.libraries[slot];
            if (binding.state != easyc::project::SupportLibraryState::Loaded)
                return std::nullopt;
            auto [it, inserted] = platformTableCache.try_emplace(slot);
            if (inserted && binding.installed.notifyPresent) {
                std::string probeError;
                it->second = easyc::rt::ProbeLibraryPlatformTable(
                    binding.resolvedPath, binding.installed.guid, probeError);
            }
            return easyc::semantics::LibraryMetadataSummary{
                binding.installed.name, binding.installed.state, it->second};
        };
        const auto findLibTypeMeta = [&](u16 slot, u16 ordinal)
            -> std::optional<easyc::semantics::LibraryTypeMetadataSummary> {
            std::string name;
            const auto state = FindLibraryTypeState(libraries, slot, ordinal, &name);
            if (!state)
                return std::nullopt;
            return easyc::semantics::LibraryTypeMetadataSummary{std::move(name), *state};
        };
        for (auto& pd : easyc::semantics::CheckTargetPlatformSupport(
                 input, charset, targetSpec.toExtOs(),
                 findLibMeta, findLibTypeMeta,
                 &project.modules, &packages)) {
            semantics.diagnostics.push_back(std::move(pd.diagnostic));
        }
    }

    auto errors = semantics.OfSeverity(easyc::Severity::Error);
    auto warnings = semantics.OfSeverity(easyc::Severity::Warning);
    const auto errorCount = static_cast<std::size_t>(std::ranges::distance(errors));
    std::cout << "语义: 程序集 " << semantics.assemblies << " / 子程序 " << semantics.handlers
              << " / 语句 " << semantics.statements << " / 未解析引用 "
              << semantics.unresolvedReferences << " / 错误 " << errorCount
              << " / 警告 " << std::ranges::distance(warnings) << '\n';
    PrintCheckWarnings(semantics, line, &sourceIndex, &loadedEz.sourceMap);
    if (!semantics.ok()) {
        const std::size_t limit = std::min(errorCount, line.ErrorLimit());
        for (const auto& error : errors | std::views::take(limit)) {
            const std::string loc = easyc::FormatDiagnosticLocation(error, &sourceIndex, &loadedEz.sourceMap);
            std::cerr << "  " << error.ToString();
            if (!loc.empty() && error.message.find(loc) == std::string::npos)
                std::cerr << ' ' << loc;
            std::cerr << '\n';
        }
        PrintOmitted(errorCount, limit, "--max-errors");
        return 1;
    }
    return (missingModule || !pending_ok) ? 1 : 0;
}

int CommandCheck(CommandLine line) {
    if (easyc::project::IsEzProjectInput(PathFromUtf8(line.source)))
        return CommandCheckEz(std::move(line));
    std::string password = line.password;
    auto loaded = LoadProgram(line, password);
    if (!loaded)
        return 1;
    const Archive& archive = loaded->archive;
    const int failures = ReportArchiveChecksums(archive);
    if (failures != 0) {
        if (easyc::GlobalOptions().strictArchive)
            return 1;
        std::cout << "lenient: " << failures << " 处校验不符，已按 --lenient-archive 仅报告\n";
        return 0;
    }
    std::cout << "OK: " << archive.sections.size() << " 个段，校验全部通过\n";
    const auto systemInfo = eobjparse::sections::ReadSystemInfo(archive);
    if (systemInfo && systemInfo->fileType == eobjparse::sections::FileType::Source) {
        const auto issues = eobjparse::sections::CheckSourceStatementIndices(loaded->model);
        if (!issues.empty()) {
            const auto limit = std::min(issues.size(), line.ErrorLimit());
            for (std::size_t i = 0; i < limit; ++i)
                std::cerr << "错误：" << issues[i].diagnostic.ToString() << '\n';
            PrintOmitted(issues.size(), limit, "--max-errors");
            return 1;
        }
    }

    // ERT 是必需的运行时，其他支持库的可用性按实际引用判断。
    const std::string& projectOrigin = line.SourceOrigin();
    auto libraries = InspectSupportLibrariesOf(loaded->model, projectOrigin, &line);
    PrintSupportLibraries(libraries, line.verbose);
    if (!RequireRuntime(libraries))
        return 1;

    // 语义检查（M3 第一步）：名字解析 + 类型检查，不生成代码。
    // --merge-modules：先把宿主里的易模块签名声明换成 .ec 里的真实声明再检查。
    const Charset charset = loaded->charset;
    auto resource = eobjparse::sections::ReadProgramResource(archive, charset);
    const eobjparse::sections::ProgramResource* resourceModel = resource ? &*resource : nullptr;
    const eobjparse::sections::LostProgram* saved =
        loaded->savedNames ? &*loaded->savedNames : nullptr;
    auto modules = eobjparse::sections::ReadProjectModules(archive, charset, loaded->model);
    const eobjparse::sections::ModuleRecords* moduleRecords = modules ? &*modules : nullptr;
    auto packages = eobjparse::sections::ReadPackageInfo(archive, loaded->model.handlers.size(), charset);
    if (!packages) {
        std::cerr << "error: " << packages.error().ToString() << '\n';
        return 1;
    }
    eobjparse::sections::CompileConditions conditions;
    eobjparse::sections::ExtendedAttributes extAttrs;
    eobjparse::sections::ProgramResource emptyResource;
    if (!SelectTargetDeclarations(line, *loaded, systemInfo ? &*systemInfo : nullptr,
                                  resource ? *resource : emptyResource, *packages, conditions, extAttrs, moduleRecords)) return 1;
    saved = &*loaded->savedNames;

    std::optional<MergedProgram> merged;
    std::optional<easyc::project::ModuleLoadResult> loadedModules;
    bool missingModule = false;
    if (line.mergeModules) {
        merged = LoadMergedProgram(*loaded, projectOrigin, password, resourceModel,
            systemInfo && systemInfo->target == eobjparse::sections::CompileTarget::UniversalApp ? nullptr : &conditions,
            &extAttrs, line.modulePasswords);
        if (!merged)
            return 1;
        missingModule = merged->missingModules;
        saved = &merged->project.savedNames;
        extAttrs = std::move(merged->project.extendedAttributes);
    } else {
        const auto projectDirectory =
            std::filesystem::path(easyc::text::Utf8ToWide(projectOrigin)).parent_path();
        static const eobjparse::sections::ModuleRecords kNoModules;
        loadedModules = easyc::project::LoadModules(moduleRecords ? *moduleRecords : kNoModules,
                                                    projectDirectory, charset, line.password, line.modulePasswords);
        for (const auto& module : loadedModules->modules) {
            if (module.loaded) {
                if (auto issue = easyc::project::RuntimeError(module.model); !issue.empty()) {
                    std::cerr << "模块“" << module.name << "”：" << issue << '\n';
                    return 1;
                }
                continue;
            }
            missingModule = true;
            std::cerr << "error: " << module.error.ToString() << '\n';
        }
        if (missingModule)
            std::cerr << "  提示：缺失模块里的声明无法解析，相关类型会报未定义。\n";
    }

    auto& model = merged ? merged->project.model : loaded->model;
    if (merged)
        std::cout << "模型: 合并（导入声明 " << merged->project.importedDeclarations
                  << " 条 / 摘除签名 " << merged->project.removedSignatures << " 条 / 保留签名 "
                  << merged->project.preservedSignatures << " 条）\n";
    // 合并模型的资源段也合并了（模块窗体/组件/菜单/常量），组件引用要按合并后的 id 解析。
    const eobjparse::sections::ProgramResource* checkedResource =
        merged ? &merged->project.resource : resourceModel;
    if (systemInfo && checkedResource) {
        const auto error = eobjparse::universal::form_target_error(*checkedResource, systemInfo->target);
        if (!error.empty()) {
            std::cerr << "错误(10202): " << error << '\n';
            return 1;
        }
    }
    if (merged) {
        libraries = InspectSupportLibrariesOf(model, projectOrigin, &line);
        if (!RequireRuntime(libraries))
            return 1;
        easyc::project::RemapHostPackageNames(*packages, loaded->model, model);
    }
    const bool pending_ok = PreparePending(model, checkedResource ? *checkedResource : emptyResource, charset, line, merged,
                        systemInfo ? &*systemInfo : nullptr, nullptr, nullptr, /*kReportErrors=*/true);
    CommandInfoCache commandCache;
    const auto findLibraryCommand = [&](u16 library, u32 command) {
        return FindCommandInfo(libraries, library, command, commandCache);
    };
    LibraryNamesCache namesCache;
    const auto user = eobjparse::sections::ReadUserInfo(archive, charset);
    easyc::projection::Input input;
    input.program = &model;
    input.sourcePath = AbsoluteSourcePath(projectOrigin);
    input.savedNames = saved;
    input.resource = checkedResource;
    input.systemInfo = systemInfo ? &*systemInfo : nullptr;
    input.userInfo = user ? &*user : nullptr;
    input.compileConditions = &conditions;
    input.extendedAttributes = &extAttrs;
    if (!extAttrs.entries.empty()) {
        const bool needsLibSchemas = std::ranges::any_of(extAttrs.entries, [](const auto& ea) {
            return edk::attrs::find_builtin_attr_schema(ea.name) == nullptr;
        });
        if (needsLibSchemas) {
            for (const auto& binding : libraries.libraries) {
                if (binding.state != easyc::project::SupportLibraryState::Loaded ||
                    !binding.installed.notifyPresent)
                    continue;
                std::string probeError;
                if (auto schemas = easyc::rt::ProbeLibraryAttrSchemas(
                        binding.resolvedPath, binding.installed.guid, probeError)) {
                    for (auto& s : *schemas)
                        input.libraryAttrSchemas.push_back(std::move(s));
                }
            }
        }
    }
    input.debugBuild = line.debug;
    input.findLibraryCommand = findLibraryCommand;
    input.findLibraryConstant = [&](u16 lib, u16 ordinal) { return ProbeLibraryConstant(libraries, lib, ordinal); };
    std::map<std::tuple<u16, u16, u32>, std::optional<easyc::project::LibraryUnitProperty>> unitPropertyCache;
    input.findUnitProperty = [&](u16 lib, u16 type, u32 property) {
        const auto key = std::tuple{lib, type, property};
        const auto [it, added] = unitPropertyCache.try_emplace(key);
        if (added)
            it->second = ProbeUnitProperty(libraries, lib, type, property);
        return it->second;
    };
    const auto targetSpec = easyc::config::TargetSpec::FromCommandLine(
        line, systemInfo ? &*systemInfo : nullptr);
    auto semantics = easyc::semantics::CheckProgram(
        model, charset, checkedResource, saved, merged ? nullptr : moduleRecords,
        &*packages, merged ? nullptr : &*loadedModules, findLibraryCommand,
        [&](u16 library, u16 type) { return FindLibraryTypeState(libraries, library, type); },
        systemInfo ? &*systemInfo : nullptr,
        [&](std::string_view name, bool constant, auto* command) { return FindLibraryName(libraries, namesCache, name, constant, command); }, &input,
        false, targetSpec.is64Bit(), nullptr, line.options.checkDeadLoop);
    {
        std::map<u16, std::optional<edk::platform::TableSnapshot>> platformTableCache;
        const auto findLibMeta = [&](u16 slot) -> std::optional<easyc::semantics::LibraryMetadataSummary> {
            if (slot >= libraries.libraries.size())
                return std::nullopt;
            const auto& binding = libraries.libraries[slot];
            if (binding.state != easyc::project::SupportLibraryState::Loaded)
                return std::nullopt;
            auto [it, inserted] = platformTableCache.try_emplace(slot);
            if (inserted && binding.installed.notifyPresent) {
                std::string probeError;
                it->second = easyc::rt::ProbeLibraryPlatformTable(
                    binding.resolvedPath, binding.installed.guid, probeError);
            }
            return easyc::semantics::LibraryMetadataSummary{
                binding.installed.name, binding.installed.state, it->second};
        };
        const auto findLibTypeMeta = [&](u16 slot, u16 ordinal)
            -> std::optional<easyc::semantics::LibraryTypeMetadataSummary> {
            std::string name;
            const auto state = FindLibraryTypeState(libraries, slot, ordinal, &name);
            if (!state)
                return std::nullopt;
            return easyc::semantics::LibraryTypeMetadataSummary{std::move(name), *state};
        };
        for (auto& pd : easyc::semantics::CheckTargetPlatformSupport(
                 input, charset, targetSpec.toExtOs(),
                 findLibMeta, findLibTypeMeta,
                 merged ? nullptr : moduleRecords, &*packages)) {
            semantics.diagnostics.push_back(std::move(pd.diagnostic));
        }
    }
    auto errors = semantics.OfSeverity(easyc::Severity::Error);
    auto warnings = semantics.OfSeverity(easyc::Severity::Warning);
    const auto errorCount = static_cast<std::size_t>(std::ranges::distance(errors));
    std::cout << "语义: 程序集 " << semantics.assemblies << " / 子程序 " << semantics.handlers
              << " / 语句 " << semantics.statements << " / 未解析引用 "
              << semantics.unresolvedReferences << " / 错误 " << errorCount
              << " / 警告 " << std::ranges::distance(warnings) << '\n';
    // -v 列出全部警告（与下面的诊断同口径）：语料回归要按引用 id 统计 D1001，
    // 截断会把"剩下哪些未解析引用"藏起来。
    PrintCheckWarnings(semantics, line);
    if (!semantics.ok()) {
        const std::size_t limit = std::min(errorCount, line.ErrorLimit());
        for (const auto& error : errors | std::views::take(limit))
            std::cerr << "  " << error.ToString() << " " << easyc::program::FormatDiagnosticLocation(error) << '\n';
        PrintOmitted(errorCount, limit, "--max-errors");
        return 1;
    }
    return (missingModule || !pending_ok) ? 1 : 0;
}

int CommandInfo(const CommandLine& line) {
    std::string password = line.password;
    auto archive = LoadArchiveWithPassword(line, password);
    if (!archive) {
        std::cerr << "error: " << archive.error().ToString() << '\n';
        return 1;
    }
    std::cout << "文件: " << line.source << "（" << archive->sections.size() << " 个段）\n";
    PrintOptions();
    PrintCompileParts(*archive);

    auto systemInfoResult = eobjparse::sections::ReadSystemInfo(*archive);
    std::optional<SystemInfo> systemInfo;
    if (systemInfoResult)
        systemInfo = *systemInfoResult;
    PrintSystemInfo(systemInfo);
    const Charset charset = systemInfo ? systemInfo->charset : Charset::Gbk;

    auto userInfoResult = eobjparse::sections::ReadUserInfo(*archive, charset);
    std::optional<UserInfo> userInfo;
    if (userInfoResult)
        userInfo = *userInfoResult;
    PrintUserInfo(userInfo, line.verbose);

    auto model = eobjparse::sections::ReadProgram(*archive, charset);
    if (!model) {
        std::cerr << "error: " << model.error().ToString() << '\n';
        return 1;
    }
    std::cout << "\n程序段:\n";
    PrintProgramSummary(*model);
    PrintStaticLocals(*model);

    const SystemInfo* info = systemInfo ? &*systemInfo : nullptr;
    // 入口要在程序资源段里找窗体（原版按窗体名 `_启动窗口`，不是窗口程序集名）。
    const auto resource = eobjparse::sections::ReadProgramResource(*archive, charset);
    PrintEntry(easyc::project::ResolveEntry(*model, info, resource ? &*resource : nullptr));

    auto savedNames = eobjparse::sections::ReadLostProgram(*archive, charset);
    if (savedNames) {
        std::cout << "\n名字表（可丢失程序段）: " << savedNames->savedNames.size() << " 条\n";
        if (line.verbose) {
            const std::size_t limit = std::min<std::size_t>(savedNames->savedNames.size(), 50);
            for (std::size_t i = 0; i < limit; ++i) {
                const auto& entry = savedNames->savedNames[i];
                std::cout << "  " << Hex(entry.id, 8) << "  " << entry.name << '\n';
            }
            if (savedNames->savedNames.size() > limit)
                std::cout << "  …（其余 " << savedNames->savedNames.size() - limit << " 条略）\n";
        }
    } else {
        std::cerr << "warning: " << savedNames.error().ToString() << '\n';
    }

    auto modules = eobjparse::sections::ReadModuleRecords(*archive, charset);
    if (modules) {
        std::cout << "\n模块（易模块记录段）: " << modules->modules.size() << " 个";
        if (modules->spanHighWater != 0)
            std::cout << "   已声明 id 区间上限 " << Hex(modules->spanHighWater, 6);
        std::cout << '\n';
        for (const auto& record : modules->modules) {
            std::cout << "  " << easyc::text::PadRight(record.name, 22);
            if (record.ranges.size() != 0) {
                std::cout << " 区间 " << record.ranges.size() << " 段 / " << record.idSpan << " 个 id";
                if (line.verbose) {
                    std::cout << " [";
                    for (std::size_t i = 0; i < record.ranges.size(); ++i) {
                        if (i != 0)
                            std::cout << ", ";
                        std::cout << Hex(record.ranges[i].id & 0x00FFFFFFu, 6) << "+"
                                  << record.ranges[i].count;
                    }
                    std::cout << "]";
                }
            }
            if (!record.path.empty())
                std::cout << "  → " << record.path;
            if (record.hidden)
                std::cout << "（隐藏）";
            std::cout << '\n';
        }
        if (line.verbose) {
            const auto directory =
                std::filesystem::path(easyc::text::Utf8ToWide(line.source)).parent_path();
            const auto loaded =
                easyc::project::LoadModules(*modules, directory, charset, line.password, line.modulePasswords);
            std::cout << "  模块加载: " << loaded.Loaded() << " 个成功 / " << loaded.Missing()
                      << " 个缺失\n";
            for (const auto& module : loaded.modules) {
                std::cout << "    " << easyc::text::PadRight(module.name, 22);
                if (module.loaded)
                    std::cout << " 程序集 " << module.assemblies << " / 子程序 "
                              << module.handlers << " / 类型 " << module.dataTypes << " / 全局 "
                              << module.globals;
                else
                    std::cout << ' ' << module.error.ToString();
                std::cout << '\n';
            }
        }
    } else {
        std::cerr << "warning: " << modules.error().ToString() << '\n';
    }

    PrintModuleRecords2(*archive, charset,
                        modules ? static_cast<u32>(modules->modules.size()) : 0, line.verbose);
    PrintInitialModules(eobjparse::sections::ReadInitialModules(*archive, charset), line.verbose);
    PrintCompileConditions(*archive, charset, line.verbose);
    PrintSupportLibraries(InspectSupportLibrariesOf(*model, line.source), line.verbose);

    auto protection = eobjparse::sections::ReadAuxInfo3(*archive, charset);
    std::cout << "\n模块保护（辅助信息段3）: ";
    if (!protection) {
        std::cout << "读取失败（" << protection.error().message << "）\n";
    } else if (protection->HasPassword()) {
        std::cout << "有密码（" << protection->password.size() << " 字节）";
        if (!protection->hint.empty())
            std::cout << "   提示: " << protection->hint;
        std::cout << '\n';
    } else {
        std::cout << "无密码";
        if (!protection->hint.empty())
            std::cout << "   提示: " << protection->hint;
        std::cout << '\n';
    }

    if (resource) {
        std::size_t pictureCount = 0;
        std::size_t soundCount = 0;
        for (const auto& constant : resource->constants) {
            if (constant.hidden || constant.name.empty())
                continue;
            if (constant.kind == edk::ids::ResourceKind::Picture)
                ++pictureCount;
            else if (constant.kind == edk::ids::ResourceKind::Sound)
                ++soundCount;
        }
        std::cout << "\n程序资源段: 窗口 " << resource->forms.size() << " / 组件 "
                  << resource->TotalUnits() << " / 菜单记录 " << resource->TotalMenus()
                  << " / 常量 " << resource->constants.size() << " / 图片 "
                  << pictureCount << " / 声音 " << soundCount << "\n";
        for (const auto& form : resource->forms) {
            std::cout << "  窗口 \"" << form.DisplayName() << "\"  " << Hex(form.id, 8) << "  程序集 "
                      << Hex(form.record.assemblyId, 8) << "  组件 " << form.units.size() << "\n";
            if (!line.verbose)
                continue;
            for (const auto& unit : form.units) {
                std::cout << "    " << Hex(unit.id, 8) << ' '
                          << easyc::text::PadRight(unit.name, 20) << " 类型 "
                          << Hex(unit.dataType, 8);
                if (unit.complete) {
                    std::cout << " 父 " << Hex(unit.parent, 8) << " 位置 (" << unit.left
                              << ',' << unit.top << ") 尺寸 " << unit.width << 'x'
                              << unit.height;
                    if (edk::form::HasUnitFlag(unit.flags,
                                               edk::form::UnitFlag::Disabled))
                        std::cout << " 禁止";
                } else {
                    std::cout << "（布局未解出）";
                }
                std::cout << "\n";
            }
            for (const auto& menu : form.menus)
                std::cout << "    " << Hex(menu.id, 8) << "  菜单记录 " << menu.rawPayload.size()
                          << " 字节\n";
        }
        if (line.verbose) {
            for (const auto& constant : resource->constants)
                std::cout << "  常量 " << Hex(constant.id, 8) << " 类型 "
                          << Hex(constant.type, 4) << ' ' << constant.name
                          << (constant.remark.empty() ? "" : ("  // " + constant.remark))
                          << "  值 " << constant.rawValue.size() << " 字节\n";
            for (const auto& warning : resource->warnings)
                std::cerr << "warning: " << warning.ToString() << '\n';
        }
    } else {
        std::cerr << "warning: " << resource.error().ToString() << '\n';
    }

    // 事件处理子程序：源文件里的组件事件表是编译产物（编译器先清空再按名字重算），
    // 这里用编译器同款命名约定 `_组件名_事件名` 重算一遍。
    if (resource) {
        const auto events = easyc::project::ResolveEventHandlers(*model, *resource);
        std::cout << "\n事件绑定（按 `_组件名_事件名` 命名约定）: " << events.bindings.size()
                  << " 个";
        if (!events.unresolved.empty())
            std::cout << "，未匹配组件的候选 " << events.unresolved.size() << " 个";
        std::cout << '\n';
        if (line.verbose) {
            for (const auto& binding : events.bindings) {
                const auto* handler = model->FindHandler(binding.handlerId);
                std::cout << "  "
                          << easyc::text::PadRight(handler ? handler->name : Hex(binding.handlerId, 8),
                                                   28)
                          << " 窗口 " << Hex(binding.formId, 8) << " "
                          << easyc::project::EventOwnerName(binding.owner) << " \""
                          << binding.unitName << "\" 事件 \"" << binding.eventName << "\"";
                if (binding.builtinEventIndex != 0)
                    std::cout << "（内置窗口事件 " << binding.builtinEventIndex << "）";
                std::cout << '\n';
            }
            for (const u32 handlerId : events.unresolved) {
                const auto* handler = model->FindHandler(handlerId);
                std::cout << "  "
                          << easyc::text::PadRight(handler ? handler->name : Hex(handlerId, 8), 28)
                          << " 候选（组件/窗口名未匹配：可能是改名过的反编译工程）\n";
            }
        }
    }

    if (line.verbose)
        PrintProgramDetails(*model);
    return 0;
}

// id → 名字：全局变量、子程序参数/局部变量、程序集变量，最后是名字表。
using NameLookup = easyc::program::NameIndex;

// 子程序 id → 名：ast 渲染 0xFFFE 调用、refs 报告调用点都用它。
std::map<u32, std::string> BuildHandlerNames(const ProgramModel& model) {
    std::map<u32, std::string> names;
    for (const auto& handler : model.handlers)
        if (!handler.name.empty())
            names.emplace(handler.id, handler.name);
    return names;
}

// Dll 命令 id → 名：ast 渲染 0xFFFD 调用用。
std::map<u32, std::string> BuildDllCommandNames(const ProgramModel& model) {
    std::map<u32, std::string> names;
    for (const auto& command : model.dllCommands)
        if (!command.name.empty())
            names.emplace(command.id, command.name);
    return names;
}

// 名字查找表的构造（全局/参数/局部/程序集变量 + 名字表）。
NameLookup BuildNameLookup(const ProgramModel& model,
                           const eobjparse::sections::LostProgram* savedNames) {
    NameLookup lookup;
    for (const auto& variable : model.globals)
        lookup.Add(variable.id, variable.name);
    for (const auto& handler : model.handlers) {
        for (const auto& variable : handler.argumentVariables)
            lookup.Add(variable.id, variable.name);
        for (const auto& variable : handler.localVariables)
            lookup.Add(variable.id, variable.name);
    }
    for (const auto& assembly : model.assemblies)
        for (const auto& variable : assembly.variableList)
            lookup.Add(variable.id, variable.name);
    if (savedNames)
        for (const auto& entry : savedNames->savedNames)
            lookup.Add(entry.id, entry.name);
    return lookup;
}

// 命令显示名：内置表覆盖核心运行时的保留命令；子程序/Dll 命令按声明名。
// 库号族的含义来自原版调用分派（0x41E344 一带）：0xFFFE = 子程序、0xFFFD = Dll 命令。
std::string CommandName(u16 library, u32 command, const struct RenderContext& context);
std::string RenderArgument(const easyc::program::Argument& argument,
                           const struct RenderContext& context);

// 组件名索引：语句里的组件引用就是组件/窗体 id（0x16…/0x52…），按低 24 位对撞。
struct UnitLookup {
    std::map<u32, std::string> byLow24;

    void Add(u32 id, const std::string& name) {
        byLow24.emplace(id & 0x00FFFFFFu, name.empty() ? Hex(id, 8) : name);
    }
    [[nodiscard]] const std::string* Find(u32 id) const {
        const auto found = byLow24.find(id & 0x00FFFFFFu);
        return found == byLow24.end() ? nullptr : &found->second;
    }
};

struct RenderContext {
    const NameLookup* names = nullptr;
    const UnitLookup* units = nullptr;
    const std::map<u32, std::string>* handlers = nullptr;      // 子程序 id → 名
    const std::map<u32, std::string>* dllCommands = nullptr;   // Dll 命令 id → 名
};

std::string CommandName(u16 library, u32 command, const RenderContext& context) {
    if (const auto* info = easyc::command::FindBuiltinCommand(library, command))
        return std::string(info->name);
    switch (library) {
        case 0xFFFE:
            if (context.handlers) {
                if (const auto found = context.handlers->find(command);
                    found != context.handlers->end())
                    return found->second;
            }
            return "子程序" + Hex(command, 8);
        case 0xFFFD:
            if (context.dllCommands) {
                if (const auto found = context.dllCommands->find(command);
                    found != context.dllCommands->end())
                    return found->second;
            }
            return "Dll命令" + Hex(command, 8);
        case 0xFFFF:
            return "空行";
        default:
            return "命令 " + Hex(command, 8) + "/库" + std::to_string(library);
    }
}

// 语句级显示名：0xFFFF 族里，有第二段文本的是注释行，没有的是空行。
std::string StatementCommandName(const easyc::program::Statement& statement,
                                 const RenderContext& context) {
    if (statement.library == 0xFFFF)
        return statement.secondText.empty() ? "空行" : "注释";
    return CommandName(statement.library, statement.command, context);
}

std::string QuoteText(const std::string& text) {
    std::string quoted = "\"";
    for (char ch : text) {
        if (ch == '"' || ch == '\\')
            quoted.push_back('\\');
        quoted.push_back(ch);
    }
    quoted.push_back('"');
    return quoted;
}

// 引用链上的成员访问 0x39：成员号 + 成员所属上下文（第二个 u32）。
//
// 第二个 u32 的含义按成员号的空间分（原版 `EProgram_GetMemberDescription`，0x4622E0；
// VC6 参考源码 build/ref/vc6_utf8/ecode_format_preview.inl:182-333，桌面版/2026 版同）：
//   * 成员号是组件 id（category 0x06）→ 第二个 u32 是窗体 id，显示组件名；
//   * 成员号 kind 0x15 → 第二个 u32 是程序集 id，成员是程序集变量（名字表里有）；
//   * 其余：第二个 u32 是窗体 id 或类型 id，成员号是属性/成员序号（1 起）。
// 属性名要支持库元数据（UNIT_PROPERTY 表），没接入前只显示序号。
std::string RenderMember(const easyc::program::Argument& accessor,
                         const RenderContext& context) {
    const u32 member = accessor.id;
    const u32 owner = accessor.owner;
    if ((member & 0x0F000000u) == 0x06000000u) {
        if (context.units) {
            if (const std::string* unit = context.units->Find(member))
                return "." + *unit;
        }
        return ".组件" + Hex(member, 8);
    }
    if ((member & 0xFF000000u) == 0x15000000u) {
        if (context.names) {
            if (const std::string* name = context.names->Find(member))
                return "." + *name;
        }
        return ".成员" + Hex(member, 8);
    }
    // 窗体自身的属性（所属是窗体 id）或库类型的属性（所属是库类型 id）：序号从 1 起。
    if ((owner & 0xF0000000u) == 0x50000000u || (owner & 0xC0000000u) == 0)
        return ".属性" + std::to_string(member);
    return ".成员" + Hex(member, 8);
}

std::string RenderAccessors(const easyc::program::Argument& argument,
                            const RenderContext& context) {
    std::string text;
    for (const auto& accessor : argument.accessors) {
        using Kind = easyc::program::Argument::Kind;
        switch (accessor.kind) {
            case Kind::Member:
                text += RenderMember(accessor, context);
                break;
            case Kind::Index:
                text += "[";
                if (!accessor.args.empty())
                    text += RenderArgument(accessor.args[0], context);
                text += "]";
                break;
            case Kind::Other:
                text += "(";
                if (!accessor.args.empty())
                    text += RenderArgument(accessor.args[0], context);
                text += ")";
                break;
            default:
                text += RenderArgument(accessor, context);
                break;
        }
    }
    return text;
}

// 表达式渲染（递归）。变量 → 组件属性 → id，逐级回退。
std::string RenderArgument(const easyc::program::Argument& argument,
                           const RenderContext& context) {
    using Kind = easyc::program::Argument::Kind;
    switch (argument.kind) {
        case Kind::None:
        case Kind::Empty:
            return {};
        case Kind::Text:
            return QuoteText(argument.text);
        case Kind::Variable:
        case Kind::Constant: {
            std::string name = argument.text;
            bool resolved = false;
            if (context.names) {
                if (const std::string* found = context.names->Find(argument.id)) {
                    name = *found;
                    resolved = true;
                }
            }
            if (!resolved && argument.kind == Kind::Variable && context.units) {
                if (const std::string* unit = context.units->Find(argument.id)) {
                    name = *unit;
                    resolved = true;
                }
            }
            return name + RenderAccessors(argument, context);
        }
        case Kind::Call: {
            std::string text;
            if (!argument.receiver.empty())  // 表达式里的 `对象.方法(...)`：目标位是接收者
                text = RenderArgument(argument.receiver[0], context) + ".";
            text += CommandName(argument.library, argument.command, context);
            text += "(";
            for (std::size_t i = 0; i < argument.args.size(); ++i) {
                if (i != 0)
                    text += ", ";
                text += RenderArgument(argument.args[i], context);
            }
            text += ")";
            // 调用结果作链根：`调用(...).成员` / `调用(...)[下标]`（占位根 0x0500FFFE）。
            return text + RenderAccessors(argument, context);
        }
        default:
            return argument.text;
    }
}

std::string JoinArguments(const std::vector<easyc::program::Argument>& arguments,
                          const RenderContext& context) {
    std::string text;
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        if (i != 0)
            text += ", ";
        text += RenderArgument(arguments[i], context);
    }
    return text;
}

// 语句渲染成源码形状。无法可靠还原时退回命令名 + 参数列表。
std::string RenderStatement(const easyc::program::Statement& statement,
                            const RenderContext& context) {
    using eobjparse::program::Token;
    if (statement.library == 0xFFFF)
        return statement.secondText.empty() ? std::string() : "' " + statement.secondText;

    const auto token = static_cast<eobjparse::program::Token>(statement.tag);
    switch (token) {
        case eobjparse::program::Token::CallStatement: {
            // 赋值/连续赋值：第一个参数是左值（含成员/下标链），第二个是右值。
            if ((statement.command == 52 || statement.command == 53) &&
                statement.arguments.size() >= 2) {
                std::string text = RenderArgument(statement.arguments[0], context);
                text += " = " + RenderArgument(statement.arguments[1], context);
                for (std::size_t i = 2; i < statement.arguments.size(); ++i)
                    text += ", " + RenderArgument(statement.arguments[i], context);
                return text;
            }
            // 有接收者 = 成员调用：接收者.方法(参数)。类方法就是库号 0xFFFE +
            // 子程序 id，对象在接收者里（证据见 docs/format-e.md「语句流」）。
            std::string name;
            if (statement.receiver.kind != easyc::program::Argument::Kind::None) {
                name = RenderArgument(statement.receiver, context) + "." +
                       CommandName(statement.library, statement.command, context);
            } else {
                name = CommandName(statement.library, statement.command, context);
            }
            return name + "(" + JoinArguments(statement.arguments, context) + ")";
        }
        case eobjparse::program::Token::IfStatement:
        case eobjparse::program::Token::IfTrueStatement:
        case eobjparse::program::Token::CaseStatement:
        case eobjparse::program::Token::LoopBegin:
        case eobjparse::program::Token::LoopTail:
            if (statement.arguments.empty())
                return StatementCommandName(statement, context);
            return StatementCommandName(statement, context) + " (" +
                   JoinArguments(statement.arguments, context) + ")";
        default:
            // 纯标记（否则/结束/分支结束/循环体结束…）由 tag 列显示，这里不重复。
            return {};
    }
}

// 语句流原始字节（--hex）：格式取证用，不做任何解释。
std::string RawHex(edk::bytes::view stream, u32 offset, u32 span) {
    std::ostringstream text;
    const std::size_t end = std::min<std::size_t>(static_cast<std::size_t>(offset) + span,
                                                  stream.size());
    for (std::size_t at = offset; at < end; ++at) {
        if (at != offset)
            text << ' ';
        text << std::uppercase << std::hex << std::setw(2) << std::setfill('0')
             << static_cast<unsigned>(stream[at]);
    }
    return text.str();
}

void PrintStatementLine(const easyc::program::Statement& statement, std::size_t depth,
                        const RenderContext& context, bool verbose, edk::bytes::view stream,
                        bool hex) {
    std::cout << std::string(depth * 2, ' ')
              << easyc::text::PadRight(Hex(statement.offset, 4), 8)
              << easyc::text::PadRight(eobjparse::program::TokenName(statement.tag), 12)
              << RenderStatement(statement, context);
    if (statement.hasCall && !statement.secondText.empty() && statement.library != 0xFFFF)
        std::cout << "  ' " << statement.secondText;
    if (verbose) {
        std::cout << "   [span " << statement.span;
        if (statement.hasCall)
            std::cout << " cmd=" << Hex(statement.command, 8) << " lib=" << statement.library
                      << " flags=" << Hex(statement.flags, 4);
        std::cout << ']';
    }
    if (hex)
        std::cout << "   {" << RawHex(stream, statement.offset, statement.span) << '}';
    std::cout << '\n';
}

void PrintNodes(const std::vector<easyc::program::Statement>& statements,
                const std::vector<easyc::program::Node>& nodes, std::size_t depth,
                const RenderContext& context, bool verbose, edk::bytes::view stream,
                bool hex) {
    for (const auto& node : nodes) {
        PrintStatementLine(statements[node.statementIndex], depth, context, verbose, stream, hex);
        PrintNodes(statements, node.children, depth + 1, context, verbose, stream, hex);
    }
}
// 命令都要的"读归档 + 系统信息 + 程序模型"：抽一次，避免 dump/info/ast/refs/ir 各抄一遍。
// ProgramModel 里的视图指向 Archive 的字节块，所以两者必须放在同一个对象里一起返回。
std::optional<LoadedProgram> LoadProgram(const CommandLine& line, std::string& password) {
    auto archive = LoadArchiveWithPassword(line, password);
    if (!archive) {
        std::cerr << "error: " << archive.error().ToString() << '\n';
        return std::nullopt;
    }
    auto systemInfo = eobjparse::sections::ReadSystemInfo(*archive);
    const Charset charset = systemInfo ? systemInfo->charset : Charset::Gbk;
    auto model = eobjparse::sections::ReadProgram(*archive, charset);
    if (!model) {
        std::cerr << "error: " << model.error().ToString() << '\n';
        return std::nullopt;
    }
    if (line.command == Command::Check || line.command == Command::Reach || line.command == Command::Ir) {
        if (auto issue = easyc::project::RuntimeError(*model); !issue.empty()) {
            std::cerr << "easycl: " << issue << '\n';
            return std::nullopt;
        }
    }
    // Re-select the source entry before reachability and module preparation.
    if (systemInfo && systemInfo->fileType == eobjparse::sections::FileType::Source &&
        (systemInfo->target == eobjparse::sections::CompileTarget::WindowsConsole ||
         systemInfo->target == eobjparse::sections::CompileTarget::WindowsForm))
        model->mainMethod = 0;
    const auto* eventNames = archive->Find(eobjparse::archive::SectionKind::AuxInfo1);
    if (eventNames && eventNames->dataSize >= 16 && systemInfo &&
        systemInfo->fileType == eobjparse::sections::FileType::Source &&
        (line.command == Command::Compile || line.command == Command::Check || line.command == Command::Ir ||
         line.command == Command::Reach)) {
        if (auto resource = eobjparse::sections::ReadProgramResource(*archive, charset)) {
            std::optional<easyc::project::SupportLibraryReport> libraries;
            UnitEventCache cache;
            const auto getLibraries = [&]() -> const easyc::project::SupportLibraryReport& {
                if (!libraries)
                    libraries = InspectSupportLibrariesOf(*model, line.source, &line);
                return *libraries;
            };
            easyc::project::RestoreSourceEventNames(*model, *resource, eventNames->data, [&](u16 lib, u16 type) {
                return FindUnitEvents(getLibraries(), lib, type, cache);
            }, [&, states = std::map<std::pair<u16, u16>, std::optional<u32>>{}](u16 lib, u16 type) mutable {
                const auto [entry, added] = states.try_emplace({lib, type});
                if (added)
                    entry->second = FindLibraryTypeState(getLibraries(), lib, type);
                return entry->second;
            });
        }
    }
    LoadedProgram loaded{std::move(*archive), charset, std::move(*model), std::nullopt};
    if (auto saved = eobjparse::sections::ReadLostProgram(loaded.archive, charset))
        loaded.savedNames = std::move(*saved);
    if (auto initial = eobjparse::sections::ReadInitialModules(loaded.archive, charset))
        loaded.initialModules = std::move(*initial);
    return loaded;
}

std::optional<MergedProgram> LoadMergedProgram(const LoadedProgram& loaded,
                                               const std::string& source,
                                               std::string& password,
                                               const eobjparse::sections::ProgramResource* hostResource,
                                               const eobjparse::sections::CompileConditions* conditions,
                                               const eobjparse::sections::ExtendedAttributes* hostAttributes,
                                               const std::vector<std::pair<std::string, std::string>>& modulePasswords) {
    auto records = eobjparse::sections::ReadProjectModules(loaded.archive, loaded.charset, loaded.model);
    if (!records) {
        std::cerr << "error: " << records.error().ToString() << '\n';
        return std::nullopt;
    }
    // check 和 reach 已按目标过滤窗体及事件，合并时不能从归档重新引入它们。
    std::optional<eobjparse::sections::ProgramResource> fromArchive;
    if (!hostResource) {
        auto resource = eobjparse::sections::ReadProgramResource(loaded.archive, loaded.charset);
        if (resource) hostResource = &fromArchive.emplace(std::move(*resource));
        else std::cerr << "warning: " << resource.error().ToString() << '\n';
    }
    const auto projectDirectory =
        std::filesystem::path(easyc::text::Utf8ToWide(source)).parent_path();
    auto modules = easyc::project::LoadModules(*records, projectDirectory, loaded.charset,
                                               password, modulePasswords);
    MergedProgram result;
    result.missingModules = modules.Missing() != 0;
    const bool ertHost = easyc::project::RuntimeError(loaded.model).empty();
    for (const auto& module : modules.modules) {
        if (module.loaded) {
            if (ertHost) {
                if (auto issue = easyc::project::RuntimeError(module.model); !issue.empty()) {
                    std::cerr << "模块“" << module.name << "”：" << issue << '\n';
                    return std::nullopt;
                }
            }
            continue;
        }
        std::cerr << "error: " << module.error.ToString() << '\n';
    }
    if (result.missingModules)
        std::cerr << "  提示：缺失模块里的声明无法解析，相关类型会报未定义。\n";
    const auto report = easyc::project::AnalyzeModuleMerge(
        loaded.model, hostResource, *records, modules, loaded.charset);
    for (const auto& diagnostic : report.diagnostics)
        std::cerr << "warning: " << diagnostic.ToString() << '\n';
    result.project = easyc::project::MergeModules(loaded.model, *records, std::move(modules),
                                                  hostResource, loaded.charset, report,
                                                  loaded.savedNames ? &*loaded.savedNames : nullptr,
                                                  hostAttributes);
    for (const auto& diagnostic : result.project.diagnostics)
        std::cerr << "warning: " << diagnostic.ToString() << '\n';
    if (conditions && conditions->target && !conditions->target->windows() && !result.project.resource.forms.empty()) {
        eobjparse::sections::PackageInfo pending;
        if (auto r = easyc::project::FilterConditionalMethods(result.project.model, result.project.resource,
                pending, result.project.savedNames, *conditions, nullptr, loaded.charset); !r) {
            std::cerr << "错误(10203): " << r.error() << '\n';
            return std::nullopt;
        }
    }
    return result;
}

// --handler 解析：名字 / 0x 十六进制 / 十进制 id 三种写法。
const easyc::program::Handler* ResolveHandler(const easyc::program::ProgramModel& model,
                                              const std::string& spec) {
    if (spec.empty())
        return nullptr;
    u32 wanted = 0;
    bool byId = false;
    try {
        std::size_t used = 0;
        if (spec.size() > 2 && spec[0] == '0' && (spec[1] == 'x' || spec[1] == 'X')) {
            wanted = static_cast<u32>(std::stoul(spec.substr(2), &used, 16));
            byId = used == spec.size() - 2;
        } else if (spec.find_first_not_of("0123456789") == std::string::npos) {
            wanted = static_cast<u32>(std::stoul(spec, &used, 10));
            byId = used == spec.size();
        }
    } catch (const std::exception&) {
        byId = false;
    }
    for (const auto& handler : model.handlers)
        if (byId ? handler.id == wanted : handler.name == spec)
            return &handler;
    return nullptr;
}

int CommandAst(const CommandLine& line) {
    std::string password = line.password;
    auto loaded = LoadProgram(line, password);
    if (!loaded)
        return 1;
    if (line.handler.empty()) {
        std::cerr << "error: 用 --handler <名字|id> 指定子程序\n";
        return 2;
    }
    std::optional<MergedProgram> merged;
    if (line.mergeModules) {
        merged = LoadMergedProgram(*loaded, line.source, password, nullptr, nullptr, nullptr, line.modulePasswords);
        if (!merged)
            return 1;
    }
    const auto& model = merged ? merged->project.model : loaded->model;
    const auto* target = ResolveHandler(model, line.handler);
    if (!target) {
        std::cerr << "error: 找不到子程序 " << line.handler << '\n';
        return 1;
    }

    auto statements = easyc::program::DecodeHandlerStatements(*target, loaded->charset,
                                                              model.FindHandlerIdMap(target->id));
    if (!statements) {
        std::cerr << "error: " << statements.error().ToString() << '\n';
        return 1;
    }
    std::cout << "子程序 " << target->name << "（" << Hex(target->id, 8) << "）  语句 "
              << statements->size() << " 条 / " << target->code.statements.size() << " 字节\n";
    const eobjparse::sections::LostProgram* saved =
        merged ? &merged->project.savedNames : loaded->savedNames ? &*loaded->savedNames : nullptr;
    const NameLookup lookup = BuildNameLookup(model, saved);
    const auto handlerNames = BuildHandlerNames(model);
    const auto dllCommandNames = BuildDllCommandNames(model);

    UnitLookup units;
    const auto addUnits = [&](const eobjparse::sections::ProgramResource& resource) {
        for (const auto& form : resource.forms) {
            units.Add(form.id, form.name);
            for (const auto& unit : form.units)
                if (!unit.name.empty())
                    units.Add(unit.id, unit.name);
        }
    };
    if (merged)
        addUnits(merged->project.resource);
    else if (auto resource = eobjparse::sections::ReadProgramResource(loaded->archive, loaded->charset))
        addUnits(*resource);
    const RenderContext context{&lookup, &units, &handlerNames, &dllCommandNames};

    const auto tree = easyc::program::BuildTree(*statements);
    PrintNodes(*statements, tree, 1, context, line.verbose, target->code.statements, line.hex);
    return 0;
}

// 统计某子程序在语句流里的静态调用点。
//
// 调用子程序的编码是「库号 0xFFFE + command = 子程序 id」：
//   * 普通调用：目标位为 0x36（无接收者），command 在语句前缀里；
//   * 类方法调用（对象.方法）：目标位是接收者引用链，command 仍是子程序 id
//     （证据见 docs/format-e.md「语句流」）。
// 所以两种都要统计；旧实现只走参数里的嵌套调用，连普通语句级调用都漏了。
int CommandRefs(const CommandLine& line) {
    std::string password = line.password;
    auto loaded = LoadProgram(line, password);
    if (!loaded)
        return 1;
    if (line.handler.empty()) {
        std::cerr << "error: 需要 --handler <子程序名或 id>\n";
        return 2;
    }
    const auto* target = ResolveHandler(loaded->model, line.handler);
    if (!target) {
        std::cerr << "error: 找不到子程序：" << line.handler << '\n';
        return 1;
    }
    const u32 targetId = target->id;
    std::cout << "目标: " << target->name << "（" << Hex(target->id, 8) << "）"
              << "  程序集 " << Hex(target->assembly, 8) << "  标志 "
              << Hex(target->flags, 4) << (target->IsPublic() ? " 公开" : " 私有") << '\n';
    for (const auto& assembly : loaded->model.assemblies) {
        if (assembly.id != target->assembly)
            continue;
        const bool member =
            std::find(assembly.members.begin(), assembly.members.end(), target->id) !=
            assembly.members.end();
        if (assembly.IsClass())
            std::cout << "  类方法表: " << (member ? "有（可被 对象.方法 调用）" : "无") << '\n';
        else
            std::cout << "  程序集成员表: " << (member ? "有" : "无") << '\n';
        break;
    }

    // 接收者/名字的显示：与 ast 共用一套渲染上下文。
    const eobjparse::sections::LostProgram* saved =
        loaded->savedNames ? &*loaded->savedNames : nullptr;
    const NameLookup lookup = BuildNameLookup(loaded->model, saved);
    const auto handlerNames = BuildHandlerNames(loaded->model);
    const auto dllCommandNames = BuildDllCommandNames(loaded->model);
    const auto resource = eobjparse::sections::ReadProgramResource(loaded->archive, loaded->charset);
    UnitLookup units;
    if (resource)
        for (const auto& form : resource->forms) {
            units.Add(form.id, form.name);
            for (const auto& unit : form.units)
                if (!unit.name.empty())
                    units.Add(unit.id, unit.name);
        }
    const RenderContext context{&lookup, &units, &handlerNames, &dllCommandNames};

    // 调用图抽取在 program::BuildCallGraph（表达式遍历不再在 CLI 里重复实现）；
    // 这里用它统计三类调用点，再按语句打印语句级调用（嵌套调用只计数，与之前一致）。
    const easyc::program::VariableIndex variables =
        easyc::program::BuildVariableIndex(loaded->model);
    const auto graph =
        easyc::program::BuildCallGraph(loaded->model, loaded->charset, variables);
    std::size_t statementCalls = 0;
    std::size_t methodCalls = 0;
    std::size_t nestedCalls = 0;
    for (const auto& site : graph.sites) {
        if (site.library != 0xFFFEu || site.command != targetId)
            continue;
        if (site.kind == easyc::program::CallKind::Nested)
            ++nestedCalls;
        else if (site.hasReceiver)
            ++methodCalls;
        else
            ++statementCalls;
    }
    for (const auto& handler : loaded->model.handlers) {
        auto statements = easyc::program::DecodeHandlerStatements(
            handler, loaded->charset, loaded->model.FindHandlerIdMap(handler.id));
        if (!statements)
            continue;
        for (const auto& statement : *statements) {
            if (!statement.hasCall || statement.library != 0xFFFEu ||
                statement.command != targetId)
                continue;
            const bool method = statement.receiver.kind != easyc::program::Argument::Kind::None;
            std::cout << "  <- " << handler.name << "  语句 +" << Hex(statement.offset, 4)
                      << (method ? "  方法调用 " + RenderArgument(statement.receiver, context)
                                 : std::string("  普通调用"))
                      << '\n';
        }
    }
    std::cout << "静态调用点: " << statementCalls + methodCalls + nestedCalls << " 处（普通 "
              << statementCalls << " / 方法 " << methodCalls << " / 嵌套 " << nestedCalls
              << "）\n";

    // 事件绑定：窗口程序集里 `_组件名_事件名` 的子程序是窗体/组件事件的处理器，
    // 编译器在打包窗体时按同一套命名约定重算绑定（见 project/events.hpp）。
    if (resource) {
        const auto events = easyc::project::ResolveEventHandlers(loaded->model, *resource);
        for (const auto& binding : events.bindings) {
            if (binding.handlerId != targetId)
                continue;
            std::cout << "  事件绑定: 窗口 " << Hex(binding.formId, 8) << " "
                      << easyc::project::EventOwnerName(binding.owner) << " \""
                      << binding.unitName << "\" 事件 \"" << binding.eventName << "\"\n";
        }
        if (std::find(events.unresolved.begin(), events.unresolved.end(), targetId) !=
            events.unresolved.end())
            std::cout << "  事件绑定: 名字符合约定，但组件/窗口名未匹配（菜单记录的名字还没解析）\n";
    }
    return 0;
}

const easyc::project::SupportLibraryStatus* LoadedLibrary(
    const easyc::project::SupportLibraryReport& libraries, u16 slot) {
    if (slot >= libraries.libraries.size())
        return nullptr;
    const auto& binding = libraries.libraries[slot];
    return binding.state == easyc::project::SupportLibraryState::Loaded ? &binding : nullptr;
}

u32 LoadedWin32Slot(const easyc::project::SupportLibraryReport& libraries) {
    const auto* core = LoadedLibrary(libraries, 0);
    if (!core || edk::runtime::from_guid(core->installed.guid) != edk::runtime::CoreKind::Ert)
        return 0;
    for (const auto& binding : libraries.libraries)
        if (binding.state == easyc::project::SupportLibraryState::Loaded &&
            edk::runtime::same_id(binding.installed.guid, edk::abi::kWin32LibraryGuid))
            return static_cast<u32>(binding.index);
    return 0;
}

std::optional<u32> FindLibraryTypeState(const easyc::project::SupportLibraryReport& libraries,
                                        u16 library, u16 type, std::string* typeName) {
    const auto* binding = LoadedLibrary(libraries, library);
    if (!binding)
        return std::nullopt;
    std::string error;
    return easyc::rt::ProbeLibraryTypeState(binding->resolvedPath, binding->installed.guid, type, error, typeName);
}

std::optional<easyc::project::LibraryCommandInfo> ProbeCommand(
    const easyc::project::SupportLibraryReport& libraries, u16 library, u32 command) {
    const auto* binding = LoadedLibrary(libraries, library);
    if (!binding)
        return std::nullopt;
    std::string error;
    auto info = easyc::rt::ProbeSupportCommand(binding->resolvedPath, binding->installed.guid, command, error);
    if (const auto slot = LoadedWin32Slot(libraries); slot && info) {
        const auto& guid = binding->installed.guid;
        info->returnType = edk::runtime::relocate_window_type(guid, info->returnType, slot);
        for (auto& arg : info->arguments)
            arg.type = edk::runtime::relocate_window_type(guid, arg.type, slot);
    }
    return info;
}

std::optional<easyc::i32> ProbeEnumElement(
    const easyc::project::SupportLibraryReport& libraries, u16 library, u16 type, u32 ordinal) {
    const auto* binding = LoadedLibrary(libraries, library);
    if (!binding)
        return std::nullopt;
    std::string error;
    return easyc::rt::ProbeEnumElement(binding->resolvedPath, binding->installed.guid, type, ordinal, error);
}

std::optional<double> ProbeNumericConstant(
    const easyc::project::SupportLibraryReport& libraries, u16 library, u16 ordinal) {
    const auto* binding = LoadedLibrary(libraries, library);
    if (!binding)
        return std::nullopt;
    std::string error;
    return easyc::rt::ProbeNumericConstant(binding->resolvedPath, binding->installed.guid, ordinal, error);
}

std::optional<easyc::project::LibraryConstantValue> ProbeLibraryConstant(
    const easyc::project::SupportLibraryReport& libraries, u16 library, u16 ordinal) {
    const auto* binding = LoadedLibrary(libraries, library);
    if (!binding)
        return std::nullopt;
    std::string error;
    return easyc::rt::ProbeLibraryConstant(binding->resolvedPath, binding->installed.guid, ordinal, error);
}

std::optional<easyc::project::LibraryUnitProperty> ProbeUnitProperty(
    const easyc::project::SupportLibraryReport& libraries, u16 library, u16 type, u32 property) {
    const auto* binding = LoadedLibrary(libraries, library);
    if (!binding)
        return std::nullopt;
    std::string error;
    return easyc::rt::ProbeUnitProperty(binding->resolvedPath, binding->installed.guid, type, property, error);
}

std::optional<easyc::project::LibraryCommandInfo> FindCommandInfo(
    const easyc::project::SupportLibraryReport& libraries, u16 library, u32 command, CommandInfoCache& cache) {
    const auto [entry, added] = cache.try_emplace({library, command});
    if (added)
        entry->second = ProbeCommand(libraries, library, command);
    return entry->second;
}

std::span<const easyc::project::LibraryUnitEvent> FindUnitEvents(
    const easyc::project::SupportLibraryReport& libraries, u16 library, u16 type, UnitEventCache& cache) {
    const auto [entry, added] = cache.try_emplace({library, type});
    if (added) {
        if (const auto* binding = LoadedLibrary(libraries, library)) {
            std::string error;
            if (auto events = easyc::rt::ProbeUnitEvents(binding->resolvedPath, binding->installed.guid, type, error)) {
                if (const auto slot = LoadedWin32Slot(libraries)) {
                    const auto& guid = binding->installed.guid;
                    for (auto& event : *events) {
                        event.resultType = edk::runtime::relocate_window_type(guid, event.resultType, slot);
                        for (auto& arg : event.arguments)
                            arg.type = edk::runtime::relocate_window_type(guid, arg.type, slot);
                    }
                }
                entry->second = std::move(*events);
            }
        }
    }
    return entry->second;
}

int CommandCompile(CommandLine line) {
    std::string password = line.password;
    if (easyc::project::IsEzProjectInput(PathFromUtf8(line.source))) {
        easyc::project::EzLoadOptions ezOpts;
        if (!line.toolchain.empty()) {
            ezOpts.supportLibraryDir =
                easyc::text::WideToUtf8(easyc::codegen::SupportLibraryDirectory(line).wstring());
        }
        ezOpts.modulePassword = password;
        ezOpts.modulePasswords = line.modulePasswords;
        easyc::project::LoadedEzProject loadedEz;
        if (!easyc::project::LoadEzProject(PathFromUtf8(line.source), loadedEz, ezOpts)) {
            PrintEzLoadDiagnostics(loadedEz.diagnostics, line.ErrorLimit());
            return 1;
        }
        if (line.sourceOrigin.empty())
            line.sourceOrigin = easy_lang::fs_path_to_utf8(AnchorEzManifestPath(loadedEz));
        try {
            easyc::codegen::Compile(loadedEz.project, line, password, nullptr);
            if (line.emitX64Ir) {
                auto output = std::filesystem::path(easyc::text::Utf8ToWide(line.output));
                std::cout << easyc::text::WideToUtf8(output.replace_extension(L".ll").wstring()) << '\n';
            } else if (!line.checkX64) {
                std::cout << line.output << '\n';
            }
            return 0;
        } catch (const easyc::codegen::CompilationError& error) {
            const auto limit = std::min(error.diagnostics.size(), line.ErrorLimit());
            for (std::size_t i = 0; i < limit; ++i)
                std::cerr << error.diagnostics[i] << '\n';
            PrintOmitted(error.diagnostics.size(), limit, "--max-errors");
        } catch (const std::exception& error) {
            if (line.ErrorLimit())
                std::cerr << "easycl: " << error.what() << '\n';
            else
                PrintOmitted(1, 0, "--max-errors");
        } catch (const char* error) {
            if (line.ErrorLimit())
                std::cerr << "easycl: " << error << '\n';
            else
                PrintOmitted(1, 0, "--max-errors");
        }
        return 1;
    }
    auto archive = LoadArchiveWithPassword(line, password);
    if (!archive) {
        std::cerr << archive.error().ToString() << '\n';
        return 1;
    }
    if (ReportArchiveChecksums(*archive) && line.options.strictArchive) return 1;
    try {
        auto project = easyc::project::ReadProject(*archive);
        if (!project) {
            std::cerr << project.error().ToString() << '\n';
            return 1;
        }
        easyc::codegen::Compile(*project, line, password, &*archive);
        if (line.emitX64Ir) {
            auto output = std::filesystem::path(easyc::text::Utf8ToWide(line.output));
            std::cout << easyc::text::WideToUtf8(output.replace_extension(L".ll").wstring()) << '\n';
        } else if (!line.checkX64) {
            std::cout << line.output << '\n';
        }
        return 0;
    } catch (const easyc::codegen::CompilationError& error) {
        const auto limit = std::min(error.diagnostics.size(), line.ErrorLimit());
        for (std::size_t i = 0; i < limit; ++i)
            std::cerr << error.diagnostics[i] << '\n';
        PrintOmitted(error.diagnostics.size(), limit, "--max-errors");
    } catch (const std::exception& error) {
        if (line.ErrorLimit())
            std::cerr << "easycl: " << error.what() << '\n';
        else
            PrintOmitted(1, 0, "--max-errors");
    } catch (const char* error) {
        if (line.ErrorLimit())
            std::cerr << "easycl: " << error << '\n';
        else
            PrintOmitted(1, 0, "--max-errors");
    }
    return 1;
}
int CommandReach(CommandLine line) {
    std::string password = line.password;
    auto loaded = LoadProgram(line, password);
    if (!loaded)
        return 1;
    easyc::program::ProgramModel runtime;
    runtime.libraries.push_back(loaded->model.libraries.front());
    if (!RequireRuntime(InspectSupportLibrariesOf(runtime, line.source, &line)))
        return 1;
    auto resource = eobjparse::sections::ReadProgramResource(loaded->archive, loaded->charset);
    eobjparse::sections::ProgramResource emptyResource;
    eobjparse::sections::PackageInfo packages;
    eobjparse::sections::CompileConditions conditions;
    eobjparse::sections::ExtendedAttributes attributes;
    auto systemInfo = eobjparse::sections::ReadSystemInfo(loaded->archive);
    const auto targetSpec = easyc::config::TargetSpec::FromCommandLine(
        line, systemInfo ? &*systemInfo : nullptr);
    if (targetSpec.isLinux() && systemInfo && systemInfo->target == eobjparse::sections::CompileTarget::WindowsConsole)
        systemInfo->target = eobjparse::sections::CompileTarget::LinuxConsole;
    const auto* info = systemInfo ? &*systemInfo : nullptr;
    const auto modules = eobjparse::sections::ReadProjectModules(loaded->archive, loaded->charset, loaded->model);
    const eobjparse::sections::ModuleRecords* moduleRecords = modules ? &*modules : nullptr;
    if (!SelectTargetDeclarations(line, *loaded, info, resource ? *resource : emptyResource,
                                  packages, conditions, attributes, moduleRecords)) return 1;
    // --merge-modules：模块声明/资源合并后的模型；模块代码的新 id 走 ExternalDeclarations，
    // 与未合并模型的 0x0C 区间同一口径（实现在 .ec 里，不算本工程死代码）。
    std::optional<MergedProgram> merged;
    if (line.mergeModules) {
        merged = LoadMergedProgram(*loaded, line.source, password, resource ? &*resource : nullptr,
            info && info->target == eobjparse::sections::CompileTarget::UniversalApp ? nullptr : &conditions,
            nullptr, line.modulePasswords);
        if (!merged)
            return 1;
    }
    const eobjparse::sections::ProgramResource* resourceModel =
        merged ? &merged->project.resource : resource ? &*resource : nullptr;
    auto& model = merged ? merged->project.model : loaded->model;
    if (!PreparePending(model, resourceModel ? *resourceModel : emptyResource, loaded->charset, line, merged, info))
        return 1;

    const auto classes = easyc::program::ClassModel::Build(model, loaded->charset);
    easyc::project::ExternalDeclarations external;
    if (merged) {
        external.handlers = &merged->project.importedHandlerIds;
        external.assemblies = &merged->project.importedAssemblyIds;
        std::cout << "模型: 合并（导入声明 " << merged->project.importedDeclarations
                  << " 条 / 保留签名 " << merged->project.preservedSignatures << " 条）\n";
    }
    const auto reach = easyc::project::AnalyzeReachability(
        model, classes, loaded->charset, info, resourceModel, merged ? nullptr : moduleRecords,
        merged ? &external : nullptr);

    if (line.verbose) {
        std::cout << "类模型: " << classes.Classes().size() << " 个\n";
        for (const auto& classInfo : classes.Classes()) {
            std::cout << "  " << Hex(classInfo.classId, 8) << " "
                      << (classInfo.name.empty() ? "(未命名)" : classInfo.name) << "  基类 "
                      << (classInfo.baseClass == 0 ? std::string("无")
                                                   : Hex(classInfo.baseClass, 8))
                      << "  链长 " << classInfo.chain.size() << "  构造 "
                      << (classInfo.initializeId ? Hex(classInfo.initializeId, 8)
                                                 : std::string("无"))
                      << "  析构 "
                      << (classInfo.destroyId ? Hex(classInfo.destroyId, 8) : std::string("无"))
                      << '\n';
            for (const auto& method : classInfo.methods)
                std::cout << "    方法 " << easyc::text::PadRight(method.name, 24) << Hex(method.handlerId, 8)
                          << '\n';
        }
    }

    std::cout << "编译目标: "
              << (info ? eobjparse::sections::CompileTargetName(info->target) : "未知（无系统信息段）")
              << '\n';
    const auto entry = easyc::project::ResolveEntry(model, info, resourceModel);
    if (entry) {
        std::cout << "入口: " << easyc::project::EntryKindName(entry->kind) << " 「"
                  << entry->name << "」 " << Hex(entry->id, 8) << '\n';
    } else {
        std::cout << "入口: 未解析（" << entry.error().message << "）\n";
    }
    std::cout << "可达性: 根 " << reach.roots.size() << " / 可达 " << reach.reachable.size()
              << " / 未达 " << reach.unreachable.size() << " / 边 " << reach.edges;
    if (reach.externalHandlers != 0)
        std::cout << " / 模块导入声明 " << reach.externalHandlers;
    if (reach.moduleTarget)
        std::cout << "（易模块目标：不做死代码判定，全部按可达处理）";
    else if (reach.allReachable && !reach.degraded)
        std::cout << "（全部按可达处理）";
    if (reach.degraded)
        std::cout << "（入口/事件/语句流不完整：已保守放行）";
    std::cout << '\n';

    const std::size_t limit = line.verbose ? reach.unreachable.size()
                                           : std::min<std::size_t>(reach.unreachable.size(), 20);
    for (std::size_t i = 0; i < limit; ++i) {
        const auto* handler = model.FindHandler(reach.unreachable[i]);
        std::cout << "  未达 " << Hex(reach.unreachable[i], 8) << " "
                  << (handler ? handler->name : "(未知子程序)") << '\n';
    }
    if (limit < reach.unreachable.size())
        std::cout << "  …（其余未达 " << reach.unreachable.size() - limit << " 个用 -v 查看）\n";
    return 0;
}

int CommandMerge(const CommandLine& line) {
    std::string password = line.password;
    auto loaded = LoadProgram(line, password);
    if (!loaded)
        return 1;
    const auto resource = eobjparse::sections::ReadProgramResource(loaded->archive, loaded->charset);
    const eobjparse::sections::ProgramResource* resourceModel = resource ? &*resource : nullptr;
    auto records = eobjparse::sections::ReadProjectModules(loaded->archive, loaded->charset, loaded->model);
    if (!records) {
        std::cerr << "error: " << records.error().ToString() << '\n';
        return 1;
    }
    const auto projectDirectory =
        std::filesystem::path(easyc::text::Utf8ToWide(line.source)).parent_path();
    auto modules = easyc::project::LoadModules(*records, projectDirectory, loaded->charset,
                                               password, line.modulePasswords);
    const auto report = easyc::project::AnalyzeModuleMerge(
        loaded->model, resourceModel, *records, modules, loaded->charset);

    bool missing = false;
    for (const auto& module : modules.modules) {
        if (module.loaded)
            continue;
        missing = true;
        std::cerr << "error: " << module.error.ToString() << '\n';
    }
    for (const auto& diagnostic : report.diagnostics)
        std::cerr << "warning: " << diagnostic.ToString() << '\n';

    std::size_t matched = 0;
    std::size_t unmatched = 0;
    std::size_t ambiguous = 0;
    std::size_t mismatches = 0;
    for (const auto& module : report.modules) {
        matched += module.Matched();
        unmatched += module.Unmatched();
        ambiguous += module.Ambiguous();
        mismatches += module.SignatureMismatches();
    }
    std::cout << "易模块: " << report.modules.size() << " 个    宿主签名声明 "
              << report.hostSignatures << " 条    绑定 " << matched << " / 未绑定 " << unmatched
              << " / 歧义 " << ambiguous << " / 签名不同 " << mismatches;
    if (report.unclaimed != 0)
        std::cout << "    模块缺失未合并 " << report.unclaimed;
    std::cout << '\n';
    for (const auto& module : report.modules) {
        std::cout << "  " << easyc::text::PadRight(module.name, 22)
                  << (module.loaded ? "已加载" : "缺失  ") << "  宿主签名 "
                  << module.hostSignatures << " / 模块声明 " << module.moduleDeclarations
                  << "  绑定 " << module.Matched() << " / 未绑定 " << module.Unmatched()
                  << " / 歧义 " << module.Ambiguous() << " / 签名不同 "
                  << module.SignatureMismatches() << '\n';
        if (!module.loaded && !module.error.message.empty())
            std::cout << "    " << module.error.ToString() << '\n';
        if (!line.verbose)
            continue;
        // 按类别统计：宿主签名数 / 绑定 / 未绑定 / 歧义 / 签名不同。
        struct KindStats {
            std::size_t host = 0;
            std::size_t matched = 0;
            std::size_t unmatched = 0;
            std::size_t ambiguous = 0;
            std::size_t mismatched = 0;
            std::size_t containers = 0;
        };
        std::map<easyc::project::ModuleDeclKind, KindStats> kindStats;
        for (const auto& alias : module.aliases) {
            KindStats& entry = kindStats[alias.kind];
            ++entry.host;
            if (alias.moduleId != 0)
                ++entry.matched;
            if (alias.container)
                ++entry.containers;
            if (alias.ambiguous)
                ++entry.ambiguous;
            if (alias.signatureMismatch)
                ++entry.mismatched;
            if (alias.moduleId == 0 && !alias.ambiguous && !alias.container)
                ++entry.unmatched;
        }
        for (const auto& [kind, entry] : kindStats) {
            std::cout << "    " << easyc::text::PadRight(easyc::project::ModuleDeclKindName(kind), 12)
                      << "宿主 " << entry.host << " / 绑定 " << entry.matched;
            if (entry.containers != 0)
                std::cout << " / 过程容器 " << entry.containers;
            std::cout << " / 未绑定 " << entry.unmatched << " / 歧义 " << entry.ambiguous
                      << " / 签名不同 " << entry.mismatched << '\n';
        }
        for (const auto& alias : module.aliases) {
            if (alias.moduleId != 0 && !alias.ambiguous && !alias.signatureMismatch)
                continue;
            std::cout << "    " << easyc::project::ModuleDeclKindName(alias.kind) << " "
                      << easyc::text::PadRight(alias.name.empty() ? "(未命名)" : alias.name, 24)
                      << Hex(alias.hostId, 8) << " → "
                      << (alias.moduleId ? Hex(alias.moduleId, 8) : std::string("未绑定"))
                      << (alias.ambiguous ? "  歧义" : "")
                      << (alias.signatureMismatch ? "  签名不同" : "");
            if (!alias.detail.empty())
                std::cout << "：" << alias.detail;
            std::cout << '\n';
        }
    }
    // 第二步：合并成可直接使用（检查/IR/可达性）的模型，并跑一遍语义自检。
    if (!missing) {
        auto merged = easyc::project::MergeModules(loaded->model, *records, std::move(modules),
                                                   resourceModel, loaded->charset, report,
                                                   loaded->savedNames ? &*loaded->savedNames : nullptr);
        std::cout << "合并后模型: 程序集 " << merged.model.assemblies.size() << " / 子程序 "
                  << merged.model.handlers.size() << " / 类型 " << merged.model.dataTypes.size()
                  << " / 全局 " << merged.model.globals.size() << " / Dll "
                  << merged.model.dllCommands.size() << "    导入声明 "
                  << merged.importedDeclarations << " / 摘除签名 " << merged.removedSignatures
                  << " / 保留签名 " << merged.preservedSignatures << " / 注入 _自身 "
                  << merged.injectedThis << '\n';
        std::cout << "合并后资源: 窗体 " << merged.resource.forms.size() << " / 组件 "
                  << merged.resource.TotalUnits() << " / 菜单记录 "
                  << merged.resource.TotalMenus() << " / 常量 "
                  << merged.resource.constants.size() << "    模块窗体 "
                  << merged.importedForms << " / 模块组件 " << merged.importedUnits
                  << " / 模块常量 " << merged.importedConstants << " / 常量改名 "
                  << merged.mergedConstants << '\n';
        for (const auto& diagnostic : merged.diagnostics)
            std::cerr << "warning: " << diagnostic.ToString() << '\n';
        const auto mergeTarget = easyc::config::TargetSpec::FromCommandLine(line);
        const auto semantics = easyc::semantics::CheckProgram(
            merged.model, loaded->charset, &merged.resource, &merged.savedNames, nullptr, nullptr,
            nullptr, {}, {}, nullptr, {}, nullptr, false, mergeTarget.is64Bit(), nullptr, line.options.checkDeadLoop);
        auto errors = semantics.OfSeverity(easyc::Severity::Error);
        auto warnings = semantics.OfSeverity(easyc::Severity::Warning);
        const auto errorCount = static_cast<std::size_t>(std::ranges::distance(errors));
        std::cout << "合并后语义: 语句 " << semantics.statements << " / 未解析引用 "
                  << semantics.unresolvedReferences << " / 错误 "
                  << errorCount << " / 警告 " << std::ranges::distance(warnings)
                  << '\n';
        PrintCheckWarnings(semantics, line);
        if (!semantics.ok()) {
            const std::size_t limit =
                line.verbose ? errorCount
                             : std::min<std::size_t>(errorCount, 10);
            for (const auto& error : errors | std::views::take(limit))
                std::cerr << "  合并后: " << error.ToString() << '\n';
            if (limit < errorCount)
                std::cerr << "  …（其余 " << errorCount - limit
                          << " 条用 -v 查看）\n";
        }
        if (!missing && !semantics.ok())
            return 1;
    }
    return missing ? 1 : 0;
}

int CommandScan(const CommandLine& line) {
    std::string password = line.password;
    auto archive = LoadArchiveWithPassword(line, password);
    if (!archive) {
        std::cerr << "error: " << archive.error().ToString() << '\n';
        return 1;
    }
    auto systemInfo = eobjparse::sections::ReadSystemInfo(*archive);
    const Charset charset = systemInfo ? systemInfo->charset : Charset::Gbk;
    auto model = eobjparse::sections::ReadProgram(*archive, charset);
    if (!model) {
        std::cerr << "error: " << model.error().ToString() << '\n';
        return 1;
    }

    std::size_t decoded = 0;
    std::size_t failed = 0;
    std::size_t statements = 0;
    for (const auto& handler : model->handlers) {
        auto result = easyc::program::DecodeHandlerStatements(handler, charset);
        if (!result) {
            ++failed;
            if (line.verbose) {
                std::cout << "  失败 " << Hex(handler.id, 8) << "  "
                          << easyc::text::PadRight(handler.name, 28) << " 语句流 "
                          << handler.code.statements.size() << " 字节  " << result.error().message
                          << '\n';
            }
            continue;
        }
        ++decoded;
        statements += result->size();
    }
    std::cout << "子程序 " << model->handlers.size() << " 个：解码成功 " << decoded
              << "，失败 " << failed << "；语句共 " << statements << " 条\n";
    return failed == 0 ? 0 : 1;
}

int CommandSourceExport(const CommandLine& line, Command cmd) {
    std::string password = line.password;
    if (easyc::project::IsEzProjectInput(PathFromUtf8(line.source))) {
        easyc::project::EzLoadOptions ezOpts;
        if (!line.toolchain.empty()) {
            ezOpts.supportLibraryDir =
                easyc::text::WideToUtf8(easyc::codegen::SupportLibraryDirectory(line).wstring());
        }
        ezOpts.modulePassword = password;
        ezOpts.modulePasswords = line.modulePasswords;
        easyc::project::LoadedEzProject loadedEz;
        if (!easyc::project::LoadEzProject(PathFromUtf8(line.source), loadedEz, ezOpts)) {
            PrintEzLoadDiagnostics(loadedEz.diagnostics, line.ErrorLimit());
            return 1;
        }
        easyc::cli::ExportProjectView view;
        view.sourcePath = AbsoluteSourcePath(line.source);
        view.charset = loadedEz.project.system.charset;
        view.systemInfo = &loadedEz.project.system;
        view.userInfo = &loadedEz.project.user;
        view.model = &loadedEz.project.program;
        view.resource = &loadedEz.project.resource;
        view.savedNames = &loadedEz.project.names;
        view.modules = &loadedEz.project.modules;
        switch (cmd) {
            case Command::Outline:
                return easyc::cli::RunOutlineCommand(line, view);
            case Command::Source:
                return easyc::cli::RunSourceCommand(line, view);
            case Command::Search:
                return easyc::cli::RunSearchCommand(line, view);
            default:
                return 2;
        }
    }
    auto loaded = LoadProgram(line, password);
    if (!loaded)
        return 1;
    std::optional<MergedProgram> merged;
    if (line.mergeModules) {
        merged = LoadMergedProgram(*loaded, line.source, password, nullptr, nullptr, nullptr, line.modulePasswords);
        if (!merged)
            return 1;
    }
    const auto systemInfo = eobjparse::sections::ReadSystemInfo(loaded->archive);
    const auto userInfo = eobjparse::sections::ReadUserInfo(loaded->archive, loaded->charset);
    const auto resource = eobjparse::sections::ReadProgramResource(loaded->archive, loaded->charset);
    const auto modules = eobjparse::sections::ReadProjectModules(loaded->archive, loaded->charset, loaded->model);

    easyc::cli::ExportProjectView view;
    view.sourcePath = AbsoluteSourcePath(line.source);
    view.charset = loaded->charset;
    view.systemInfo = systemInfo ? &*systemInfo : nullptr;
    view.userInfo = userInfo ? &*userInfo : nullptr;
    view.model = merged ? &merged->project.model : &loaded->model;
    view.resource = merged ? &merged->project.resource : (resource ? &*resource : nullptr);
    view.savedNames = merged ? &merged->project.savedNames
                             : (loaded->savedNames ? &*loaded->savedNames : nullptr);
    view.modules = modules ? &*modules : nullptr;

    switch (cmd) {
        case Command::Outline:
            return easyc::cli::RunOutlineCommand(line, view);
        case Command::Source:
            return easyc::cli::RunSourceCommand(line, view);
        case Command::Search:
            return easyc::cli::RunSearchCommand(line, view);
        default:
            return 2;
    }
}

int CommandExportEz(const CommandLine& line) {
    std::string password = line.password;
    auto archive = LoadArchiveWithPassword(line, password);
    if (!archive) {
        std::cerr << "error: " << archive.error().ToString() << '\n';
        return 1;
    }
    if (ReportArchiveChecksums(*archive) && line.options.strictArchive)
        return 1;
    auto project = eobjparse::ReadProject(*archive);
    if (!project) {
        std::cerr << "error: " << project.error().ToString() << '\n';
        return 1;
    }

    easyc::program::ProgramModel modelView(project->program);
    easyc::cli::ExportProjectView view;
    view.sourcePath = AbsoluteSourcePath(line.source);
    view.charset = project->Charset();
    view.systemInfo = project->hasSystemInfo ? &project->systemInfo : nullptr;
    view.userInfo = project->hasUserInfo ? &project->userInfo : nullptr;
    view.model = &modelView;
    view.resource = project->resource.present ? &project->resource : nullptr;
    view.savedNames = &project->lostProgram;
    view.modules = &project->moduleRecords;

    const std::filesystem::path outPath = PathFromUtf8(line.output);
    std::string err;
    // Supports either a co-located *.eproj path (<stem>.eproj + <stem>.src/)
    // or a project directory (<project>.eproj + src/).
    if (!easyc::cli::ExportProjectToEzDirectory(*project, view, outPath, line.toolchain, &err)) {
        std::cerr << "error: " << (err.empty() ? "导出 e26 工程失败" : err) << '\n';
        return 1;
    }
    std::cout << line.output << '\n';
    return 0;
}

int CommandDoctor(const CommandLine& line) {
    namespace fs = std::filesystem;
    std::string homeSource;
    std::string homeUtf8 = line.toolchain;
    if (!homeUtf8.empty()) {
        homeSource = "命令行 --toolchain";
    } else {
        homeUtf8 = easyc::config::ResolveHomeDir(&homeSource);
    }
    std::string libSource;
    std::string libUtf8 = line.toolchain.empty()
        ? easyc::config::ResolveSupportLibraryDir(&libSource, true)
        : easyc::text::WideToUtf8(
              edk::pkg::find_fne_in_root(PathFromUtf8(line.toolchain) / "libs", "ert.fne", "win32")
                      .empty()
                  ? (PathFromUtf8(line.toolchain) / "libs").wstring()
                  : (PathFromUtf8(line.toolchain) / "libs").wstring());
    if (!line.toolchain.empty()) libSource = "命令行 --toolchain";

    const fs::path root = homeUtf8.empty() ? fs::path{} : PathFromUtf8(homeUtf8);
    const fs::path ertFne = root.empty() ? fs::path{}
        : edk::pkg::find_fne_in_root(PathFromUtf8(libUtf8), "ert.fne", "win32");

    std::cout << "OpenEasy / easycl " << easyc::kVersion << " 工具链自检 (doctor)\n";
    std::cout << "  安装根目录 : " << (homeUtf8.empty() ? "<未定位>" : homeUtf8)
              << (homeSource.empty() ? "" : "  [" + homeSource + "]") << '\n';
    std::cout << "  支持库目录 : " << (libUtf8.empty() ? "<未找到>" : libUtf8)
              << (libSource.empty() ? "" : "  [" + libSource + "]") << '\n';
    std::cout << "  核心运行时 : " << (!ertFne.empty() ? "OK  " + easyc::text::WideToUtf8(ertFne.wstring()) : "MISSING (缺少 ert.fne)") << '\n';

    bool coreReady = !ertFne.empty();
#if defined(_WIN32)
    namespace dp = openeasy::desktop_paths;
    namespace ap = openeasy::android_paths;
    wchar_t selfBuf[32768] = {};
    const DWORD selfLen = ::GetModuleFileNameW(nullptr, selfBuf, static_cast<DWORD>(std::size(selfBuf)));
    const fs::path selfDir = (selfLen > 0 && selfLen < std::size(selfBuf)) ? fs::path(selfBuf).parent_path() : fs::path{};

    std::cout << "  便携模式   : " << (dp::is_portable_root(root) ? "开启 (锁定当前目录)" : "关闭") << '\n';

    const auto clang = dp::find_clang(root, selfDir);
    const auto lldLink = dp::find_lld_link(root, clang.exe, selfDir);
    const auto lldElf = dp::find_lld_elf(root, clang.exe, selfDir);
    const auto msvc86 = dp::find_msvc(root, false, lldLink.exe);
    const auto msvc64 = dp::find_msvc(root, true, lldLink.exe);
    const auto sdk86 = dp::find_windows_sdk(root, false);
    const auto sdk64 = dp::find_windows_sdk(root, true);
    const auto linuxSysroot = edk::pkg::find_sysroot_dir(root, "linux-x64-glibc");
    const bool linuxReady = !edk::pkg::find_static_lib(root, "ert", "linux-x64-glibc", false).empty() &&
                            dp::contains_all(linuxSysroot, {L"libc.so", L"libc.so.6", L"Scrt1.o", L"crti.o"});
    const auto gitExe = dp::find_git(root);
    const auto jdk = ap::jdk_home();
    const auto androidSdk = ap::sdk_home();
    bool ndkForced = false;
    const auto androidNdk = ap::ndk_home(root, androidSdk, ndkForced);
    const bool androidNdkReady = ap::complete_ndk(androidNdk, true, true, false);

    if (!clang.exe.empty()) {
        std::cout << "  Clang      : OK  " << easyc::text::WideToUtf8(clang.exe.wstring());
        if (clang.majorVersion > 0) std::cout << " (LLVM " << clang.majorVersion << ")";
        std::cout << '\n';
    } else {
        std::cout << "  Clang      : MISSING (需要 LLVM 15+)\n";
        coreReady = false;
    }
    for (const auto& skip : clang.skipped)
        std::cout << "    [提示] 已跳过不兼容版本: " << easyc::text::WideToUtf8(skip) << '\n';

    std::cout << "  LLD (Win)  : " << (!lldLink.exe.empty() ? "OK  " + easyc::text::WideToUtf8(lldLink.exe.wstring()) : "MISSING (缺少 lld-link.exe)") << '\n';
    if (lldLink.exe.empty()) coreReady = false;
    std::cout << "  LLD (Linux): " << (!lldElf.exe.empty() ? "OK  " + easyc::text::WideToUtf8(lldElf.exe.wstring()) : "MISSING (缺少 ld.lld.exe)") << '\n';

    auto fmtMsvc = [](const dp::MsvcProbe& m) -> std::string {
        if (m.libDir.empty()) return "MISSING (仅静态编译需要)";
        return "OK  " + easyc::text::WideToUtf8(m.libDir.wstring()) + " (" + easyc::text::WideToUtf8(m.version) + ")";
    };
    auto fmtSdk = [](const dp::WinSdkProbe& s) -> std::string {
        if (s.umLibDir.empty()) return "MISSING (仅静态编译需要)";
        return "OK  " + easyc::text::WideToUtf8(s.umLibDir.wstring()) + " (" + easyc::text::WideToUtf8(s.version) + ")";
    };
    std::cout << "  MSVC x86   : " << fmtMsvc(msvc86) << '\n';
    std::cout << "  MSVC x64   : " << fmtMsvc(msvc64) << '\n';
    std::cout << "  WinSDK x86 : " << fmtSdk(sdk86) << '\n';
    std::cout << "  WinSDK x64 : " << fmtSdk(sdk64) << '\n';
    std::cout << "  Linux x64  : " << (linuxReady ? "OK  " + easyc::text::WideToUtf8(linuxSysroot.wstring()) : "MISSING (缺少 sysroot 或 Linux ert 静态库)") << '\n';
    std::cout << "  Android JDK: " << (!jdk.empty() ? "OK  " + easyc::text::WideToUtf8(jdk.wstring()) : "MISSING (仅 Android 需要)") << '\n';
    std::cout << "  Android NDK: " << (androidNdkReady ? "OK  " + easyc::text::WideToUtf8(androidNdk.wstring()) : "MISSING (仅 Android 需要)") << '\n';
    std::cout << "  Git        : " << (!gitExe.empty() ? "OK  " + easyc::text::WideToUtf8(gitExe.wstring()) : "MISSING (可选)") << '\n';
#endif
    return coreReady ? 0 : 1;
}

int Run(const std::vector<std::string>& args) {
    EnableUtf8Console();
    auto parsed = easyc::config::ParseCommandLine(args);
    if (!parsed) {
        std::cerr << "error: " << parsed.error().ToString() << "\n\n"
                  << easyc::config::UsageText();
        return 2;
    }
    const CommandLine& line = *parsed;
    switch (line.command) {
        case Command::Help:
            std::cout << easyc::config::UsageText(line.commandText);
            return 0;
        case Command::None:
            std::cout << easyc::config::UsageText();
            return 2;
        case Command::Version:
            std::cout << "easycl " << easyc::kVersion << '\n';
            return 0;
        case Command::Doctor:
            return CommandDoctor(line);
        case Command::Mcp:
            return easyc::cli::RunMcpServer(line.toolchain);
        case Command::Dump:
            easyc::SetGlobalOptions(line.options);
            return CommandDump(line);
        case Command::Check:
            easyc::SetGlobalOptions(line.options);
            return CommandCheck(line);
        case Command::Info:
            easyc::SetGlobalOptions(line.options);
            return CommandInfo(line);
        case Command::Ast:
            easyc::SetGlobalOptions(line.options);
            return CommandAst(line);
        case Command::Scan:
            easyc::SetGlobalOptions(line.options);
            return CommandScan(line);
        case Command::Refs:
            easyc::SetGlobalOptions(line.options);
            return CommandRefs(line);
        case Command::Compile:
            easyc::SetGlobalOptions(line.options);
            return CommandCompile(line);
        case Command::Ir:
            easyc::SetGlobalOptions(line.options);
            std::cerr << "error: ir 命令已移除（当前仅使用 codegen 后端）\n";
            return 1;
        case Command::Reach:
            easyc::SetGlobalOptions(line.options);
            return CommandReach(line);
        case Command::Merge:
            easyc::SetGlobalOptions(line.options);
            return CommandMerge(line);
        case Command::Outline:
        case Command::Source:
        case Command::Search:
            easyc::SetGlobalOptions(line.options);
            return CommandSourceExport(line, line.command);
        case Command::ExportEz:
            easyc::SetGlobalOptions(line.options);
            return CommandExportEz(line);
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
