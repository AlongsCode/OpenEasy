#include "cli_common.hpp"
#include "source_export.hpp"

#include "easyc/codegen/compile.hpp"
#include "easyc/command/builtin.hpp"
#include "easyc/program/calls.hpp"
#include "easyc/program/decode.hpp"
#include "easyc/program/names.hpp"
#include "easyc/program/statement.hpp"
#include "easyc/program/variables.hpp"
#include "easyc/project/events.hpp"
#include "eobjparse/project.hpp"
#include "eobjparse/sections/user_info.hpp"

#include <algorithm>
#include <iomanip>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>

namespace easyc::cli {
namespace {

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

std::string CommandName(u16 library, u32 command, const RenderContext& context);
std::string RenderArgument(const easyc::program::Argument& argument,
                           const RenderContext& context);

// 命令显示名：内置表覆盖核心运行时的保留命令；子程序/Dll 命令按声明名。
// 库号族的含义来自原版调用分派（0x41E344 一带）：0xFFFE = 子程序、0xFFFD = Dll 命令。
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

}  // namespace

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
        view.projectFormat = "easy";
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
    view.projectFormat = "e";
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
        std::cerr << "error: " << (err.empty() ? "导出 Easy 工程失败" : err) << '\n';
        return 1;
    }
    std::cout << line.output << '\n';
    return 0;
}

}  // namespace easyc::cli
