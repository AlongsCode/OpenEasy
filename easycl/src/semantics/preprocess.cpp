#include "easyc/semantics/preprocess.hpp"
#include "easyc/semantics/macro_plugin.hpp"

#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <span>

#include "easyc/command/builtin.hpp"
#include "easyc/command/preprocess.hpp"
#include "eobjparse/program/token.hpp"
#include "easyc/program/decode.hpp"
#include "easyc/project/compile_conditions.hpp"
#include "eobjparse/sections/resource.hpp"
#include "eobjparse/sections/system_info.hpp"
#include "eobjparse/sections/user_info.hpp"
#include "easyc/util/reader.hpp"
#include "easyc/util/text.hpp"

namespace easyc::semantics {
namespace {

using command::CompilerKeyword;
using command::IsCompilerKeyword;

constexpr double kDoubleComparisonTolerance = 1e-7;
constexpr u32 kMaxFolderDepth = 16;

std::string Hex32(u32 value) {
    char buffer[9] = {};
    std::snprintf(buffer, sizeof(buffer), "%08X", value);
    return buffer;
}

Diagnostic Error(std::string code, std::string message) {
    return Diagnostic{Severity::Error, std::move(code), std::move(message)};
}

std::expected<Constant, Diagnostic> FoldProjectConstant(u32 id, const projection::Input* input,
                                                        const std::string& label) {
    if (!input || !input->resource)
        return std::unexpected(Error("E0003", label + "缺少工程常量模型"));
    const auto& constants = input->resource->constants;
    const auto found = std::ranges::find(constants, id, &eobjparse::sections::ResourceConstant::id);
    const auto name = label + "的工程常量 0x" + Hex32(id);
    if (found == constants.end())
        return std::unexpected(Error("E0001", name + "不存在"));
    ByteReader reader(found->rawValue);
    u8 tag = 0;
    if (found->kind != edk::ids::ResourceKind::Constant || !reader.U8(tag))
        return std::unexpected(Error("E0003", name + "的值尚未支持"));
    Constant value;
    if (tag == eobjparse::program::TokenByte(eobjparse::program::Token::EmptyArgument) && reader.AtEnd())
        return value;
    if (tag == eobjparse::program::TokenByte(eobjparse::program::Token::NumberLiteral)) {
        value.kind = Constant::Kind::Number;
        if (reader.F64(value.number) && reader.AtEnd())
            return value;
    } else if (tag == eobjparse::program::TokenByte(eobjparse::program::Token::TextLiteral)) {
        value.kind = Constant::Kind::Text;
        const auto charset = input->systemInfo ? input->systemInfo->charset : text::Charset::Gbk;
        if (reader.Text(value.text, charset) && reader.AtEnd() &&
            !value.text.empty() && value.text.back() == '\0')
            return value;
    } else {
        return std::unexpected(Error("E0003", name + "的值尚未支持"));
    }
    return std::unexpected(Error("E0001", name + "的值格式无效"));
}

void RewriteToNumber(program::Argument& arg, double value) {
    const auto span = arg.span;
    arg = {};
    arg.kind = program::Argument::Kind::Number;
    arg.token = eobjparse::program::TokenByte(eobjparse::program::Token::NumberLiteral);
    arg.number = value;
    arg.span = span;
}

void RewriteToBoolean(program::Argument& arg, bool value) {
    const auto span = arg.span;
    arg = {};
    arg.kind = program::Argument::Kind::Boolean;
    arg.token = eobjparse::program::TokenByte(eobjparse::program::Token::BooleanLiteral);
    arg.number = value ? 1.0 : 0.0;
    arg.span = span;
}

void RewriteToText(program::Argument& arg, std::string value) {
    value.resize(std::string_view(value.c_str()).size());
    value.push_back('\0');
    const auto span = arg.span;
    arg = {};
    arg.kind = program::Argument::Kind::Text;
    arg.token = eobjparse::program::TokenByte(eobjparse::program::Token::TextLiteral);
    arg.text = std::move(value);
    arg.span = span;
}

void FoldCompileTimeArgument(program::Argument& arg, const CompileEvalContext& ctx,
                             const std::string& label, const FoldedCallCheck& beforeRewrite) {
    for (auto& receiver : arg.receiver)
        FoldCompileTimeArgument(receiver, ctx, label, beforeRewrite);
    for (auto& child : arg.args)
        FoldCompileTimeArgument(child, ctx, label, beforeRewrite);
    for (auto& accessor : arg.accessors)
        FoldCompileTimeArgument(accessor, ctx, label, beforeRewrite);

    if (arg.kind != program::Argument::Kind::Call || !arg.receiver.empty() || !arg.accessors.empty())
        return;
    const auto* info = CompilerKeyword(arg);
    if (!info)
        return;
    const auto check = [&] { if (beforeRewrite) beforeRewrite(arg); };
    using Code = command::ReservedCode;
    using Kind = program::Argument::Kind;
    const auto code = static_cast<Code>(info->reserved);
    if (code == Code::UnicodeText || (code == Code::Add && arg.args.size() >= 2 &&
        (arg.args.front().kind == Kind::ByteSet || arg.args.front().kind == Kind::Constant ||
         arg.args.front().token == eobjparse::program::TokenByte(eobjparse::program::Token::ArrayLiteralBegin)))) {
        edk::bytes bytes;
        if (AppendConstantBytes(arg, bytes, ctx.input)) {
            check();
            const auto span = arg.span;
            arg = {};
            arg.kind = Kind::ByteSet;
            if (!bytes.empty())
                arg.text.assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
            arg.span = span;
            return;
        }
    }
    if (code >= Code::Equal && code <= Code::Not) {
        // A decisive prefix may short-circuit a condition, but is not a pure value expression.
        if ((code != Code::And && code != Code::Or) ||
            std::ranges::all_of(arg.args, [](const auto& a) { return a.kind == Kind::Boolean; })) {
            if (const auto value = FoldReleasePredicate(arg, label, ctx.input)) {
                check();
                RewriteToBoolean(arg, *value);
            }
        }
        return;
    }
    switch (code) {
        case command::ReservedCode::CloneConstData:
            if (arg.args.size() == 1) {
                check();
                const auto span = arg.span;
                auto inner = std::move(arg.args.front());
                arg = std::move(inner);
                arg.span = span;
            }
            return;
        case command::ReservedCode::IsDebugVersion:
            if (arg.args.empty()) {
                check();
                RewriteToBoolean(arg, ctx.input && ctx.input->debugBuild);
            }
            return;
        case command::ReservedCode::HasConditionalMacro:
            if (arg.args.size() == 1) {
                if (const auto text = FoldConstant(arg.args.front(), label, 0, ctx.input);
                    text && text->kind == Constant::Kind::Text) {
                    std::string_view name(text->text);
                    if (!name.empty() && name.back() == '\0')
                        name.remove_suffix(1);
                    check();
                    RewriteToBoolean(arg, HasActiveCompileMacro(ctx.input, name));
                }
            }
            return;
        case command::ReservedCode::GetProgramName:
            if (arg.args.size() == 1) {
                const auto mode = FoldConstant(arg.args.front(), "取程序名称", 0, ctx.input);
                if (!mode || mode->kind != Constant::Kind::Number || mode->number < -0x1p31 ||
                    mode->number >= 0x1p31 || std::trunc(mode->number) != mode->number)
                    return;
                std::string value;
                switch (static_cast<i32>(mode->number)) {
                    case 1:
                        if (ctx.handler)
                            value = ctx.handler->name;
                        break;
                    case 2:
                        if (ctx.assembly)
                            value = ctx.assembly->name;
                        break;
                    case 3:
                        if (ctx.input)
                            value = ctx.input->sourcePath;
                        break;
                    case 4:
                        if (ctx.input && ctx.input->userInfo)
                            value = ctx.input->userInfo->programName;
                        break;
                    case 5:
                        if (ctx.input && ctx.input->userInfo)
                            value = ctx.input->userInfo->author;
                        break;
                    case 6:
                        if (ctx.input) {
                            value = ctx.input->sourcePath.substr(ctx.input->sourcePath.find_last_of("/\\") + 1);
                            if (const auto dot = value.rfind('.'); dot != std::string::npos)
                                value.erase(dot);
                        }
                        break;
                }
                check();
                RewriteToText(arg, std::move(value));
            }
            return;
        case Code::Negate:
        case Code::Add:
        case Code::Subtract:
        case Code::Multiply:
        case Code::Divide:
        case command::ReservedCode::Hexadecimal:
        case command::ReservedCode::Binary:
        case command::ReservedCode::UnicodeTextLength:
            if (auto folded = FoldConstant(arg, label, 0, ctx.input)) {
                check();
                if (folded->kind == Constant::Kind::Number)
                    RewriteToNumber(arg, folded->number);
                else if (folded->kind == Constant::Kind::Text)
                    RewriteToText(arg, std::move(folded->text));
            }
            return;
        default:
            return;
    }
}

std::optional<Diagnostic> SelectReleaseStatements(std::vector<program::Statement>& statements,
                                                  const std::string& label,
                                                  const projection::Input* input,
                                                  std::vector<u32>* inactiveCalls = nullptr) {
    using eobjparse::program::Token;
    struct Branch {
        eobjparse::program::Token tag;
        std::optional<bool> condition;
        bool parentActive;
        bool inElse = false;
        bool switchHasRuntimeCase = false;
        bool switchMatched = false;
        bool inCase = false;
        bool caseReplacedWithDefault = false;
        program::Statement switchBegin{};
    };
    std::vector<Branch> stack;
    bool active = true;
    std::vector<program::Statement> output;
    output.reserve(statements.size());
    const auto invalid = [&] { return Error("E0001", label + "的条件分支标记未配对"); };
    for (std::size_t i = 0; i < statements.size(); ++i) {
        const auto& row = statements[i];
        const auto tag = static_cast<eobjparse::program::Token>(row.tag);
        const auto isCommand = [](const program::Statement& row, command::ReservedCode code) {
            const auto* info = CompilerKeyword(row);
            return info && info->reserved == command::ReservedValue(code);
        };
        std::optional<command::ReservedCode> emptyLoopTail;
        if (tag == eobjparse::program::Token::LoopBegin && (row.flags & 0x20u) == 0u &&
            row.receiver.kind == program::Argument::Kind::None) {
            const auto& args = row.arguments;
            using Code = command::ReservedCode;
            if (isCommand(row, Code::Counter) && !args.empty() && args.size() <= 2 &&
                FoldIntegerResult(args.front(), label, input) == 0)
                emptyLoopTail = Code::CounterTail;
            if (isCommand(row, Code::For) && (args.size() == 3 || args.size() == 4)) {
                const auto first = FoldIntegerResult(args[0], label, input);
                const auto bound = FoldIntegerResult(args[1], label, input);
                const auto step = FoldIntegerResult(args[2], label, input);
                if (first && bound && step && (*step < 0 ? *first < *bound : *first > *bound))
                    emptyLoopTail = Code::ForTail;
            }
        }
        if (emptyLoopTail) {
            std::size_t depth = 1;
            while (++i < statements.size()) {
                const auto nested = static_cast<eobjparse::program::Token>(statements[i].tag);
                if (nested == eobjparse::program::Token::LoopBegin)
                    ++depth;
                else if (nested == eobjparse::program::Token::LoopTail && --depth == 0)
                    break;
            }
            if (i == statements.size() || !isCommand(statements[i], *emptyLoopTail) ||
                statements[i - 1].tag != eobjparse::program::TokenByte(eobjparse::program::Token::LoopBodyEnd) ||
                statements[i].receiver.kind != program::Argument::Kind::None || !statements[i].arguments.empty())
                return Error("E0001", label + "的计次循环尾与循环首不匹配");
            continue;
        }
        if (active && tag == eobjparse::program::Token::CallStatement && input && !input->debugBuild &&
            input->findLibraryCommand && row.library < 0xFFFC && !CompilerKeyword(row)) {
            const auto info = input->findLibraryCommand(row.library, row.command);
            if (info && (info->state & 0x10))  // CT_DISABLED_IN_RELEASE
                continue;
        }
        if (inactiveCalls && !active && tag == eobjparse::program::Token::CallStatement)
            inactiveCalls->push_back(row.offset);
        bool keep = active;
        if (tag == eobjparse::program::Token::IfStatement || tag == eobjparse::program::Token::IfTrueStatement) {
            const auto condition = active ? ReleaseBranchCondition(row, label, input) : std::nullopt;
            stack.push_back({tag, condition, active});
            active = active && condition.value_or(true);
            keep = keep && !condition.has_value();
        } else if (tag == eobjparse::program::Token::ElseSeparator) {
            if (stack.empty() || stack.back().tag != eobjparse::program::Token::IfStatement || stack.back().inElse)
                return invalid();
            auto& branch = stack.back();
            branch.inElse = true;
            active = branch.parentActive && !branch.condition.value_or(false);
            keep = active && !branch.condition.has_value();
        } else if (tag == eobjparse::program::Token::IfBranchEnd || tag == eobjparse::program::Token::IfTrueBranchEnd) {
            const bool withElse = tag == eobjparse::program::Token::IfBranchEnd;
            if (stack.empty() || (stack.back().tag == eobjparse::program::Token::IfStatement) != withElse ||
                i + 1 == statements.size() || static_cast<eobjparse::program::Token>(statements[i + 1].tag) !=
                    (withElse ? eobjparse::program::Token::IfEnd : eobjparse::program::Token::IfTrueEnd))
                return invalid();
            active = stack.back().parentActive;
            keep = active && !stack.back().condition.has_value();
            stack.pop_back();
            if (!keep)
                ++i;
        } else if (tag == eobjparse::program::Token::SwitchBegin) {
            Branch branch{tag, std::nullopt, active};
            if (active)
                branch.switchBegin = row;
            stack.push_back(std::move(branch));
            active = false;
            keep = false;
        } else if (tag == eobjparse::program::Token::CaseStatement) {
            if (stack.empty() || stack.back().tag != eobjparse::program::Token::SwitchBegin || stack.back().inCase || stack.back().inElse)
                return invalid();
            auto& branch = stack.back();
            branch.inCase = true;
            branch.caseReplacedWithDefault = false;
            if (!branch.parentActive || branch.switchMatched) {
                branch.condition = false;
                active = false;
                keep = false;
            } else {
                branch.condition = ReleaseBranchCondition(row, label, input);
                if (!branch.condition.has_value()) {
                    if (!branch.switchHasRuntimeCase) {
                        output.push_back(std::move(branch.switchBegin));
                        branch.switchHasRuntimeCase = true;
                    }
                    active = true;
                    keep = true;
                } else if (*branch.condition) {
                    branch.switchMatched = true;
                    active = true;
                    if (branch.switchHasRuntimeCase) {
                        program::Statement def{};
                        def.tag = eobjparse::program::TokenByte(eobjparse::program::Token::DefaultSeparator);
                        def.offset = row.offset;
                        output.push_back(std::move(def));
                        branch.caseReplacedWithDefault = true;
                    }
                    keep = false;
                } else {
                    active = false;
                    keep = false;
                }
            }
        } else if (tag == eobjparse::program::Token::CaseBranchEnd) {
            if (stack.empty() || stack.back().tag != eobjparse::program::Token::SwitchBegin || !stack.back().inCase)
                return invalid();
            auto& branch = stack.back();
            branch.inCase = false;
            keep = branch.parentActive && !branch.condition.has_value();
            active = false;
        } else if (tag == eobjparse::program::Token::DefaultSeparator) {
            if (stack.empty() || stack.back().tag != eobjparse::program::Token::SwitchBegin || stack.back().inCase || stack.back().inElse)
                return invalid();
            auto& branch = stack.back();
            branch.inElse = true;
            active = branch.parentActive && !branch.switchMatched;
            keep = active && branch.switchHasRuntimeCase;
        } else if (tag == eobjparse::program::Token::DefaultBranchEnd) {
            if (stack.empty() || stack.back().tag != eobjparse::program::Token::SwitchBegin || !stack.back().inElse ||
                i + 1 == statements.size() || static_cast<eobjparse::program::Token>(statements[i + 1].tag) != eobjparse::program::Token::SwitchEnd)
                return invalid();
            const auto& branch = stack.back();
            active = branch.parentActive;
            keep = active && branch.switchHasRuntimeCase;
            stack.pop_back();
            if (!keep)
                ++i;
        }
        if (keep)
            output.push_back(std::move(statements[i]));
    }
    if (!stack.empty())
        return invalid();
    statements = std::move(output);
    return std::nullopt;
}

}  // namespace

u32 TruncateToInt32(double value) {
    // Native_52DAD0 uses FISTP qword, then its caller keeps EAX.
    // The x87 indefinite qword also has a zero low word.
    if (!(value >= -0x1p63 && value < 0x1p63))
        return 0;
    return static_cast<u32>(static_cast<i64>(value));
}

edk::bytes EncodeUnicodeTextBytes(std::string_view utf8, bool wide, bool terminated) {
    edk::bytes out;
    if (!utf8.empty()) {
        if (!wide) {
            out.append(reinterpret_cast<const u8*>(utf8.data()), utf8.size());
        } else {
            for (std::size_t i = 0; i < utf8.size();) {
                const u8 b0 = static_cast<u8>(utf8[i]);
                u32 cp = 0;
                if (b0 < 0x80) {
                    cp = b0;
                    ++i;
                } else if ((b0 & 0xE0) == 0xC0 && i + 1 < utf8.size()) {
                    cp = ((u32{b0} & 0x1Fu) << 6) | (static_cast<u8>(utf8[i + 1]) & 0x3Fu);
                    i += 2;
                } else if ((b0 & 0xF0) == 0xE0 && i + 2 < utf8.size()) {
                    cp = ((u32{b0} & 0x0Fu) << 12) |
                         ((static_cast<u8>(utf8[i + 1]) & 0x3Fu) << 6) |
                         (static_cast<u8>(utf8[i + 2]) & 0x3Fu);
                    i += 3;
                } else if ((b0 & 0xF8) == 0xF0 && i + 3 < utf8.size()) {
                    cp = ((u32{b0} & 0x07u) << 18) |
                         ((static_cast<u8>(utf8[i + 1]) & 0x3Fu) << 12) |
                         ((static_cast<u8>(utf8[i + 2]) & 0x3Fu) << 6) |
                         (static_cast<u8>(utf8[i + 3]) & 0x3Fu);
                    i += 4;
                } else {
                    cp = b0;
                    ++i;
                }
                const auto pushUnit = [&](u16 unit) {
                    out.push_back(static_cast<u8>(unit & 0xFFu));
                    out.push_back(static_cast<u8>(unit >> 8));
                };
                if (cp <= 0xFFFFu) {
                    pushUnit(static_cast<u16>(cp));
                } else if (cp <= 0x10FFFFu) {
                    cp -= 0x10000u;
                    pushUnit(static_cast<u16>(0xD800u + (cp >> 10)));
                    pushUnit(static_cast<u16>(0xDC00u + (cp & 0x3FFu)));
                }
            }
        }
    }
    if (terminated) {
        out.push_back(0);
        if (wide)
            out.push_back(0);
    }
    return out;
}

bool HasActiveCompileMacro(const projection::Input* input, std::string_view name) {
    if (!input) return false;
    while (!name.empty() && static_cast<unsigned char>(name.front()) <= 0x20) name.remove_prefix(1);
    while (!name.empty() && static_cast<unsigned char>(name.back()) <= 0x20) name.remove_suffix(1);
    if (input->compileConditions)
        return input->compileConditions->IsDefined(name, input->debugBuild);
    return eobjparse::sections::MatchCompileConditionToken({}, name, input->debugBuild);
}

std::expected<Constant, Diagnostic> FoldConstant(const program::Argument& argument,
                                                 const std::string& label, u32 depth,
                                                 const projection::Input* input) {
    if (depth > kMaxFolderDepth)
        return std::unexpected(Error("E0001", label + "的表达式嵌套过深（> " +
                                                 std::to_string(kMaxFolderDepth) + " 层）"));
    switch (argument.kind) {
        case program::Argument::Kind::Number: {
            Constant constant;
            constant.kind = Constant::Kind::Number;
            constant.number = argument.number;
            return constant;
        }
        case program::Argument::Kind::Text: {
            Constant constant;
            constant.kind = Constant::Kind::Text;
            constant.text = argument.text;
            return constant;
        }
        case program::Argument::Kind::Constant: {
            if (argument.token == eobjparse::program::TokenByte(eobjparse::program::Token::ProjectConstant))
                return FoldProjectConstant(argument.id, input, label);
            const auto library = static_cast<u16>(argument.id);
            const auto ordinal = static_cast<u16>(argument.id >> 16);
            if (input && library && ordinal && argument.token == eobjparse::program::TokenByte(eobjparse::program::Token::LibraryConstant)) {
                const auto slot = static_cast<u16>(library - 1);
                if (input->findLibraryConstant) {
                    if (const auto value = input->findLibraryConstant(slot, ordinal)) {
                        if (const auto* literal = std::get_if<std::string>(&*value))
                            return Constant{Constant::Kind::Text, 0, *literal + '\0'};
                        if (const auto* number = std::get_if<double>(&*value))
                            return Constant{Constant::Kind::Number, *number, {}};
                    }
                }
                if (input->findNumericConstant)
                    if (const auto number = input->findNumericConstant(slot, ordinal))
                        return Constant{Constant::Kind::Number, *number, {}};
            }
            return std::unexpected(Error("E0003", label + "的库常量无法折叠"));
        }
        case program::Argument::Kind::Empty:
            return Constant{};
        case program::Argument::Kind::Call:
            break;
        default:
            return std::unexpected(
                Error("E0003", label + "的表达式还不是常量（参数种类 " +
                                   std::to_string(static_cast<int>(argument.kind)) +
                                   "）：常量折叠只覆盖字面量与内置算术"));
    }

    const command::CommandInfo* info = CompilerKeyword(argument);
    if (info == nullptr || !argument.receiver.empty() || !argument.accessors.empty())
        return std::unexpected(Error("E0003", label + "的嵌套调用不是内置命令（库 " +
                                                 std::to_string(argument.library) + "，命令 " +
                                                 std::to_string(argument.command) + "）"));
    const auto reserved = static_cast<command::ReservedCode>(info->reserved);
    if (reserved == command::ReservedCode::CloneConstData && argument.args.size() == 1)
        return FoldConstant(argument.args[0], label, depth + 1, input);
    if (reserved == command::ReservedCode::UnicodeTextLength &&
        !argument.args.empty() && argument.args.size() <= 2) {
        auto text = FoldConstant(argument.args[0], label, depth + 1, input);
        if (!text || text->kind != Constant::Kind::Text)
            return std::unexpected(Error("10167", label + "：\"取统一文本长度\"命令只接受文本常量参数。"));
        bool wide = true;
        if (argument.args.size() >= 2 && argument.args[1].kind != program::Argument::Kind::None &&
            argument.args[1].kind != program::Argument::Kind::Empty) {
            const auto flag = FoldReleasePredicate(argument.args[1], label, input, depth + 1);
            if (!flag) return std::unexpected(Error("10167", label + "：编码选项需要逻辑常量"));
            wide = *flag;
        }
        std::string_view view(text->text);
        if (!view.empty() && view.back() == '\0')
            view.remove_suffix(1);
        const auto bytes = EncodeUnicodeTextBytes(view, wide, false);
        std::size_t length = 0;
        if (wide) {
            for (std::size_t i = 0; i + 1 < bytes.size(); i += 2) {
                if (bytes[i] == 0 && bytes[i + 1] == 0)
                    break;
                ++length;
            }
        } else {
            for (std::size_t i = 0; i < bytes.size() && bytes[i] != 0; ++i)
                ++length;
        }
        return Constant{Constant::Kind::Number, static_cast<double>(length), {}};
    }
    if (reserved == command::ReservedCode::GetProgramName)
        return std::unexpected(Error("10155", label + "：\"取程序名称\"命令只接受整数常量参数。"));
    if ((reserved == command::ReservedCode::Hexadecimal ||
         reserved == command::ReservedCode::Binary) && argument.args.size() == 1) {
        auto operand = FoldConstant(argument.args.front(), label, depth + 1, input);
        if (!operand)
            return std::unexpected(std::move(operand.error()));
        const bool hex = reserved == command::ReservedCode::Hexadecimal;
        const std::string name = "\"" + std::string(info->name) + "\"";
        if (operand->kind != Constant::Kind::Text)
            return std::unexpected(Error(hex ? "10151" : "10153",
                label + "：" + name + "命令只接受文本常量参数。"));
        const std::string_view digits(operand->text.c_str());
        u32 bits = 0;
        const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), bits, hex ? 16 : 2);
        if (digits.size() > (hex ? 8u : 32u) || parsed.ec != std::errc{} ||
            parsed.ptr != digits.data() + digits.size())
            return std::unexpected(Error(hex ? "10152" : "10154", label + "：为" + name +
                "命令所提供的\"" + std::string(digits) + "\"文本常量参数无效。"));
        return Constant{Constant::Kind::Number, static_cast<double>(std::bit_cast<i32>(bits)), {}};
    }
    const bool binary = reserved == command::ReservedCode::Add ||
                        reserved == command::ReservedCode::Subtract ||
                        reserved == command::ReservedCode::Multiply ||
                        reserved == command::ReservedCode::Divide;
    const bool unary = reserved == command::ReservedCode::Negate;
    if (!binary && !unary)
        return std::unexpected(Error("E0003", label + "的内置命令「" + std::string(info->name) +
                                                 "」还没有常量折叠规则"));
    const std::size_t minimum = binary ? 2u : 1u;
    const bool variadic = binary && info->allowAppendArgs;
    if (argument.args.size() < minimum || (!variadic && argument.args.size() != minimum))
        return std::unexpected(Error("E0001", label + "的内置命令「" + std::string(info->name) +
                                                 "」参数个数不符"));
    std::vector<Constant> values;
    for (const program::Argument& child : argument.args) {
        auto folded = FoldConstant(child, label, depth + 1, input);
        if (!folded)
            return std::unexpected(folded.error());
        values.push_back(std::move(*folded));
    }
    if (reserved == command::ReservedCode::Add && std::ranges::all_of(values, [](const Constant& value) {
            return value.kind == Constant::Kind::Text;
        })) {
        Constant result{Constant::Kind::Text};
        for (const auto& value : values)
            result.text.append(value.text.c_str());
        result.text.push_back('\0');
        return result;
    }
    if (!std::ranges::all_of(values, [](const Constant& value) {
            return value.kind == Constant::Kind::Number;
        }))
        return std::unexpected(
            Error("E0003", label + "的内置命令「" + std::string(info->name) +
                               "」的参数不是数值常量：运算符重载/类型转换还没实现"));
    Constant result;
    result.kind = Constant::Kind::Number;
    if (unary) {
        result.number = -values[0].number;
        return result;
    }
    const double left = values[0].number;
    switch (reserved) {
        case command::ReservedCode::Add:
            result.number = left;
            for (const auto& operand : std::span(values).subspan(1))
                result.number += operand.number;
            break;
        case command::ReservedCode::Subtract:
            result.number = left;
            for (const auto& operand : std::span(values).subspan(1))
                result.number -= operand.number;
            break;
        case command::ReservedCode::Multiply:
            result.number = left;
            for (const auto& operand : std::span(values).subspan(1))
                result.number *= operand.number;
            break;
        case command::ReservedCode::Divide:
            result.number = left;
            for (const auto& operand : std::span(values).subspan(1)) {
                if (operand.number == 0.0)
                    return std::unexpected(Error("10069", label + "：除数不能为零"));
                result.number /= operand.number;
            }
            break;
        default:
            return std::unexpected(Error("E0003", label + "的内置命令还没有常量折叠规则"));
    }
    return result;
}

std::optional<i32> FoldInt32(const program::Argument& argument,
                             const std::string& label, const projection::Input* input) {
    const auto value = FoldConstant(argument, label, 0, input);
    if (!value || value->kind != Constant::Kind::Number || !std::isfinite(value->number) ||
        value->number < -2147483648.0 || value->number >= 2147483648.0 ||
        std::trunc(value->number) != value->number)
        return std::nullopt;
    return static_cast<i32>(value->number);
}

std::optional<i32> FoldIntegerResult(const program::Argument& argument,
                                     const std::string& label, const projection::Input* input) {
    if (argument.kind == program::Argument::Kind::UInt64)
        return std::bit_cast<i32>(static_cast<u32>(argument.integer));
    const auto value = FoldConstant(argument, label, 0, input);
    if (!value || value->kind != Constant::Kind::Number)
        return std::nullopt;
    return std::bit_cast<i32>(TruncateToInt32(value->number));
}

std::optional<bool> FoldReleasePredicate(const program::Argument& condition, const std::string& label,
                                         const projection::Input* input, unsigned depth) {
    using Kind = program::Argument::Kind;
    if (depth > kMaxFolderDepth)
        return std::nullopt;
    if (condition.kind == Kind::Boolean)
        return condition.number != 0;
    if (condition.kind != Kind::Call || !condition.receiver.empty() || !condition.accessors.empty())
        return std::nullopt;
    const auto* predicate = CompilerKeyword(condition);
    if (!predicate)
        return std::nullopt;
    using Code = command::ReservedCode;
    const auto operation = static_cast<Code>(predicate->reserved);
    if (operation == Code::IsDebugVersion && condition.args.empty())
        return input && input->debugBuild;
    if (operation == Code::HasConditionalMacro && condition.args.size() == 1) {
        const auto text = FoldConstant(condition.args.front(), label, depth + 1, input);
        if (!text || text->kind != Constant::Kind::Text)
            return std::nullopt;
        std::string_view name(text->text);
        if (!name.empty() && name.back() == '\0')
            name.remove_suffix(1);
        return HasActiveCompileMacro(input, name);
    }
    if (operation == Code::Not && condition.args.size() == 1) {
        const auto operand = FoldReleasePredicate(condition.args.front(), label, input, depth + 1);
        return operand ? std::optional{!*operand} : std::nullopt;
    }
    if ((operation == Code::And || operation == Code::Or) && condition.args.size() >= 2) {
        const bool stop = operation == Code::Or;
        for (const auto& operand : condition.args) {
            const auto value = FoldReleasePredicate(operand, label, input, depth + 1);
            if (!value)
                return std::nullopt;
            if (*value == stop)
                return stop;
        }
        return !stop;
    }
    if (operation < Code::Equal || operation > Code::GreaterEqual || condition.args.size() != 2)
        return std::nullopt;
    if (operation == Code::Equal || operation == Code::NotEqual) {
        const auto left = FoldReleasePredicate(condition.args[0], label, input, depth + 1);
        if (left) {
            if (const auto right = FoldReleasePredicate(condition.args[1], label, input, depth + 1))
                return operation == Code::Equal ? *left == *right : *left != *right;
        }
    }
    const auto left = FoldInt32(condition.args[0], label, input);
    const auto right = FoldInt32(condition.args[1], label, input);
    if (left && right) {
        switch (operation) {
            case Code::Equal:        return *left == *right;
            case Code::NotEqual:     return *left != *right;
            case Code::Less:         return *left < *right;
            case Code::Greater:      return *left > *right;
            case Code::LessEqual:    return *left <= *right;
            case Code::GreaterEqual: return *left >= *right;
            default:                 return std::nullopt;
        }
    }
    if (condition.args[0].kind == Kind::DateTime && condition.args[1].kind == Kind::DateTime) {
        const auto clampDate = [](double value) {
            constexpr double kUpper = std::bit_cast<double>(0x4146924080000000ull);
            constexpr double kLower = std::bit_cast<double>(0xC124103400000000ull);
            if (std::isnan(value) || value > kUpper)
                return kUpper;
            return value < kLower ? kLower : value;
        };
        const auto orderDate = [](double value) {
            if (value < 0.0) {
                const double integral = std::ceil(value);
                return integral - (value - integral);
            }
            return value;
        };
        const double x = clampDate(condition.args[0].number);
        const double y = clampDate(condition.args[1].number);
        const double ox = orderDate(x);
        const double oy = orderDate(y);
        switch (operation) {
            case Code::Equal:        return x == y;
            case Code::NotEqual:     return x != y;
            case Code::Less:         return ox < oy;
            case Code::Greater:      return ox > oy;
            case Code::LessEqual:    return !(ox > oy);
            case Code::GreaterEqual: return !(ox < oy);
            default:                 return std::nullopt;
        }
    }
    const auto leftConst = FoldConstant(condition.args[0], label, 0, input);
    const auto rightConst = FoldConstant(condition.args[1], label, 0, input);
    if (!leftConst || !rightConst || leftConst->kind != rightConst->kind)
        return std::nullopt;
    if (leftConst->kind == Constant::Kind::Number) {
        const double diff = leftConst->number - rightConst->number;
        const double absDiff = std::fabs(diff);
        const bool unordered = std::isnan(diff);
        switch (operation) {
            case Code::Equal:        return unordered || absDiff < kDoubleComparisonTolerance;
            case Code::NotEqual:     return !unordered && !(absDiff < kDoubleComparisonTolerance);
            case Code::Less:         return unordered || diff < -kDoubleComparisonTolerance;
            case Code::Greater:      return !unordered && diff > kDoubleComparisonTolerance;
            case Code::LessEqual:    return unordered || diff <= kDoubleComparisonTolerance;
            case Code::GreaterEqual: return !unordered && diff >= -kDoubleComparisonTolerance;
            default:                 return std::nullopt;
        }
    }
    if (leftConst->kind == Constant::Kind::Text) {
        auto encodeGbk = [](const std::string& value) -> std::optional<std::string> {
            std::string_view literal(value);
            if (!literal.empty() && literal.back() == '\0')
                literal.remove_suffix(1);
            auto encoded = text::Utf8ToGbk(literal);
            if (text::DecodeToUtf8(encoded, text::Charset::Gbk) != literal)
                return std::nullopt;
            return encoded;
        };
        const auto leftEncoded = encodeGbk(leftConst->text);
        const auto rightEncoded = encodeGbk(rightConst->text);
        if (!leftEncoded || !rightEncoded)
            return std::nullopt;
        const int cmp = std::strcmp(leftEncoded->c_str(), rightEncoded->c_str());
        switch (operation) {
            case Code::Equal:        return cmp == 0;
            case Code::NotEqual:     return cmp != 0;
            case Code::Less:         return cmp < 0;
            case Code::Greater:      return cmp > 0;
            case Code::LessEqual:    return cmp <= 0;
            case Code::GreaterEqual: return cmp >= 0;
            default:                 return std::nullopt;
        }
    }
    return std::nullopt;
}

std::optional<bool> ReleaseBranchCondition(const program::Statement& statement,
                                           const std::string& label, const projection::Input* input) {
    using Kind = program::Argument::Kind;
    const auto tag = static_cast<eobjparse::program::Token>(statement.tag);
    if ((tag != eobjparse::program::Token::IfStatement && tag != eobjparse::program::Token::IfTrueStatement &&
         tag != eobjparse::program::Token::CaseStatement) ||
        (statement.flags & 0x20u) != 0u ||
        statement.receiver.kind != Kind::None || statement.arguments.size() != 1)
        return std::nullopt;
    const auto* command = CompilerKeyword(statement);
    const auto expected = tag == eobjparse::program::Token::IfStatement ? command::ReservedCode::If :
        tag == eobjparse::program::Token::CaseStatement ? command::ReservedCode::Switch : command::ReservedCode::IfTrue;
    if (!command || command->reserved != command::ReservedValue(expected))
        return std::nullopt;
    return FoldReleasePredicate(statement.arguments.front(), label, input);
}

bool AppendConstantBytes(const program::Argument& literal, edk::bytes& payload,
                                        const projection::Input* input, unsigned depth) {
    using Kind = program::Argument::Kind;
    if (literal.kind == Kind::ByteSet) {
        if (!literal.text.empty())
            payload.append(reinterpret_cast<const u8*>(literal.text.data()), literal.text.size());
        return true;
    }
    if (depth > kMaxFolderDepth)
        return false;
    if (literal.token == eobjparse::program::TokenByte(eobjparse::program::Token::ProjectConstant) && input && input->resource) {
        const auto& resources = input->resource->constants;
        const auto record = std::ranges::find(resources, literal.id, &eobjparse::sections::ResourceConstant::id);
        if (record == resources.end() || record->kind == edk::ids::ResourceKind::Constant)
            return false;
        ByteReader reader(record->rawValue);
        edk::bytes bytes;
        if (!reader.Blob(bytes) || !reader.AtEnd())
            return false;
        payload.append(bytes);
        return true;
    }
    if (literal.token == eobjparse::program::TokenByte(eobjparse::program::Token::ArrayLiteralBegin)) {
        for (const auto& element : literal.args) {
            if (element.kind != Kind::Number || element.number < 0 || element.number > 255 ||
                element.number != std::trunc(element.number))
                return false;
            payload.push_back(static_cast<u8>(element.number));
        }
        return true;
    }
    if (literal.kind != Kind::Call || !literal.receiver.empty() || !literal.accessors.empty())
        return false;
    const auto* command = command::CompilerKeyword(literal);
    if (command && command->reserved == command::ReservedValue(command::ReservedCode::UnicodeText) &&
        !literal.args.empty() && literal.args.size() <= 3) {
        auto text = FoldConstant(literal.args[0], "取统一文本", depth + 1, input);
        if (!text || text->kind != Constant::Kind::Text)
            return false;
        bool wide = true;
        bool terminated = true;
        if (literal.args.size() >= 2 && literal.args[1].kind != Kind::None && literal.args[1].kind != Kind::Empty) {
            const auto flag = FoldReleasePredicate(literal.args[1], "取统一文本", input, depth + 1);
            if (!flag) return false;
            wide = *flag;
        }
        if (literal.args.size() >= 3 && literal.args[2].kind != Kind::None && literal.args[2].kind != Kind::Empty) {
            const auto flag = FoldReleasePredicate(literal.args[2], "取统一文本", input, depth + 1);
            if (!flag) return false;
            terminated = *flag;
        }
        std::string_view view(text->text);
        if (!view.empty() && view.back() == '\0')
            view.remove_suffix(1);
        payload.append(EncodeUnicodeTextBytes(view, wide, terminated));
        return true;
    }
    return literal.args.size() >= 2 &&
        command && command->reserved == command::ReservedValue(command::ReservedCode::Add) &&
        std::ranges::all_of(literal.args, [&](const auto& child) {
            return AppendConstantBytes(child, payload, input, depth + 1);
        });
}

void ExpandCompileTimeExpressions(program::Statement& statement, const CompileEvalContext& context,
                                  const FoldedCallCheck& beforeRewrite) {
    const std::string label(context.label);
    FoldCompileTimeArgument(statement.receiver, context, label, beforeRewrite);
    for (auto& arg : statement.arguments)
        FoldCompileTimeArgument(arg, context, label, beforeRewrite);
}

std::vector<u32> InactiveConditionalCalls(const program::Handler& handler, text::Charset charset,
                                          const CompileEvalContext& context) {
    // The checker's source-line view omits branch separators. Use the emission view
    // to identify inactive offsets, keeping the original rows for name diagnostics.
    const auto* idMap = (context.input && context.input->program)
        ? context.input->program->FindHandlerIdMap(handler.id) : nullptr;
    auto rows = program::DecodeHandlerForEmission(handler, charset, idMap);
    if (!rows) return {};
    if (context.input)
        command::BindCompilerKeywords(*rows, context.input->findLibraryCommand);
    for (auto& row : *rows) {
        const auto tag = static_cast<eobjparse::program::Token>(row.tag);
        if (tag == eobjparse::program::Token::IfStatement || tag == eobjparse::program::Token::IfTrueStatement ||
            tag == eobjparse::program::Token::CaseStatement)
            ExpandCompileTimeExpressions(row, context);
    }
    std::vector<u32> offsets;
    if (SelectReleaseStatements(*rows, std::string(context.label), context.input, &offsets))
        return {};
    return offsets;
}

std::optional<Diagnostic> PreprocessHandlerStatements(std::vector<program::Statement>& statements,
                                                      const CompileEvalContext& context) {
    const std::string label(context.label);
    for (auto& statement : statements)
        ExpandCompileTimeExpressions(statement, context);
    if (auto err = SelectReleaseStatements(statements, label, context.input))
        return err;
    if (context.evaluateMacros) {
        bool anyExpanded = false;
        if (auto err = ExpandMacroStatements(statements, context, &anyExpanded))
            return err;
        if (anyExpanded) {
            for (auto& statement : statements)
                ExpandCompileTimeExpressions(statement, context);
            if (auto err = SelectReleaseStatements(statements, label, context.input))
                return err;
        }
    }
    return std::nullopt;
}

}  // namespace easyc::semantics
