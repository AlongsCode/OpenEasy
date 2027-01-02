#include "cli_common.hpp"

#include "easyc/program/decode.hpp"
#include "easyc/program/static_locals.hpp"
#include "easyc/program/types.hpp"
#include "easyc/project/entry.hpp"
#include "easyc/project/events.hpp"
#include "easyc/project/module_loader.hpp"
#include "eobjparse/sections/aux_info3.hpp"
#include "eobjparse/sections/user_info.hpp"

#include <algorithm>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>

namespace easyc::cli {
namespace {

using easyc::project::EntryPoint;
using eobjparse::sections::SystemInfo;
using eobjparse::sections::UserInfo;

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

}  // namespace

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

}  // namespace easyc::cli
