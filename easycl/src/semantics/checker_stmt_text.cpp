#include "checker_stmts_internal.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <iterator>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "easyc/program/declarations.hpp"
#include "easyc/util/reader.hpp"
#include "easyc/util/text.hpp"

namespace easyc::semantics::detail {

namespace {

// sub_4D6D89 normalizes punctuation before examining the previous token at ']'.
std::optional<std::string> NormalizeStatementText(std::string_view source) {
    std::string normalized;
    int quote_mode = 0; // 0=未引号, 1=ASCII "...", 2=中文 “...”, 3=全角 ＂...＂
    while (!source.empty() && source.front() != '\0') {
        const auto first = static_cast<unsigned char>(source[0]);
        char current = source.front();
        std::size_t width = 1;
        if (quote_mode == 0) {
            if (current == '"') {
                quote_mode = 1;
            } else if (source.starts_with("“")) {
                current = '"';
                width = 3;
                quote_mode = 2;
            } else if (source.starts_with("”")) {
                current = '"';
                width = 3;
                quote_mode = 2;
            } else if (source.starts_with("＂")) {
                current = '"';
                width = 3;
                quote_mode = 3;
            } else if (source.starts_with("　")) {
                current = ' ';
                width = 3;
            } else if (source.starts_with("‘") || source.starts_with("’")) {
                break;
            } else if (first == 0xEF && source.size() >= 3) {
                const auto second = static_cast<unsigned char>(source[1]);
                const auto third = static_cast<unsigned char>(source[2]);
                if ((second == 0xBC && third >= 0x81 && third <= 0xBF) ||
                    (second == 0xBD && third >= 0x80 && third <= 0x9E)) {
                    current = static_cast<char>(third - (second == 0xBC ? 0x60 : 0x20));
                    width = 3;
                }
            }
            if (quote_mode == 0 && current == '\'')
                break;
            if (quote_mode == 0 && current >= 'A' && current <= 'Z')
                current += 'a' - 'A';
            normalized.push_back(current);
            source.remove_prefix(width);
        } else {
            if (quote_mode == 1 && current == '"') {
                quote_mode = 0;
                normalized.push_back('"');
                source.remove_prefix(1);
            } else if (quote_mode == 2 && source.starts_with("”")) {
                quote_mode = 0;
                normalized.push_back('"');
                source.remove_prefix(3);
            } else if (quote_mode == 3 && source.starts_with("＂")) {
                quote_mode = 0;
                normalized.push_back('"');
                source.remove_prefix(3);
            } else {
                // 引号内原样保留非匹配定界符（例如 ASCII "..." 中包含中文 “ 或 ”）
                normalized.push_back(current);
                source.remove_prefix(1);
            }
        }
    }
    // An unterminated string is rejected by the original normalization pass (error 5).
    if (quote_mode != 0)
        return std::nullopt;
    return normalized;
}

enum class StatementTextError {
    None,
    UnclosedText = 5,
    MisplacedMinus,
    MisplacedLeftParen = 7,
    MisplacedRightParen,
    UnmatchedParen,
    UnclosedIndex,
    MisplacedComma,
    UnclosedBracketLiteral,
    InvalidExpression = 14,
    MisplacedOpening = 15,
    MisplacedClosing,
    UnclosedParenthesis,
    UnmatchedIndex,
    MisplacedMemberDot,
    InvalidAssignment = 20,
    InvalidRightOperand = 23,
    MissingRightOperand,
    StatementIsValue = 25,
    InvalidDate = 26,
    InvalidGrouping = 29,
    InvalidIndexExpression = 31,
    InvalidMemberExpression = 33,
    TooManyLibraryArguments = 39,
    FractionalIndex = 32,
    UnclosedConstantSet = 40,
    InvalidConstantSet = 42,
    NonPositiveIndex = 43,
    MissingSetElement = 50,
    MixedSetFamily = 51,
    MixedArrayType = 10039,
};

StatementTextError CheckLiteralIndex(std::string_view value) {
    const auto trim = [](std::string_view text) {
        const auto first = text.find_first_not_of(" \t\r\n");
        return first == std::string_view::npos ? std::string_view{} :
            text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
    };
    value = trim(value);
    while (value.size() >= 2 && value.front() == '(' && value.back() == ')')
        value = trim(value.substr(1, value.size() - 2));
    const bool negative = value.starts_with('-');
    if (negative)
        value = trim(value.substr(1));
    if (value.empty() || (value.front() != '.' && (value.front() < '0' || value.front() > '9')))
        return StatementTextError::None;
    double number = 0;
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), number);
    if (parsed.ptr != value.data() + value.size() || parsed.ec == std::errc::invalid_argument)
        return StatementTextError::None;
    if (parsed.ec == std::errc::result_out_of_range)
        number = std::strtod(std::string(value).c_str(), nullptr);
    if (negative)
        number = -number;
    if (number < -2147483648.0 || number > 2147483647.0 || std::trunc(number) != number)
        return StatementTextError::FractionalIndex;
    return number <= 0 ? StatementTextError::NonPositiveIndex : StatementTextError::None;
}

bool IsValidDateLiteral(std::string_view text) {
    constexpr std::string_view units[] = {"年", "月", "日", "时", "分", "秒"};
    int parts[6]{};
    for (std::size_t index = 0; index < std::size(parts); ++index) {
        for (int digit = 0; digit < (index == 0 ? 4 : 2) && !text.empty() &&
             text.front() >= '0' && text.front() <= '9'; ++digit) {
            parts[index] = parts[index] * 10 + (text.front() - '0');
            text.remove_prefix(1);
        }
        if (index < 5 && !text.empty() &&
            (std::string_view("/-:.").contains(text.front()) || (index == 2 && text.front() == ' ')))
            text.remove_prefix(1);
        else if (index < 5 && text.starts_with(units[index]))
            text.remove_prefix(units[index].size());
    }
    using namespace std::chrono;
    return (text.empty() || text.starts_with(units[5])) && parts[0] >= 100 && parts[0] <= 9999 &&
        (year{parts[0]} / parts[1] / parts[2]).ok() &&
        parts[3] <= 23 && parts[4] <= 59 && parts[5] <= 59;
}

StatementTextError CheckStatementText(std::string_view rawText, bool assignmentAllowed,
                                      const Scope& scope, const ProgramModel& model,
                                      const eobjparse::sections::ProgramResource* resource, text::Charset charset,
                                      std::string& unresolvedName, unsigned& unresolvedCode,
                                      const LibraryNameLookup& findLibraryName,
                                      const LibraryCommandLookup& findLibraryCommand,
                                      std::string& emptyArgumentMessage) {
    enum class Previous {
        Start, OpenParen, OpenIndex, OpenSet, Separator, Operator, MemberDot,
        Identifier, Number, RightParen, RightIndex, ResourceName, OtherValue,
    };
    const auto normalized = NormalizeStatementText(rawText);
    if (!normalized)
        return StatementTextError::UnclosedText;
    const std::string_view source = *normalized;
    Previous previous = Previous::Start;
    bool unaryMinus = false;
    std::string delimiters;
    std::vector<bool> callParentheses;
    struct CallArguments {
        std::optional<LibraryCommandId> command;
        std::size_t argumentStart;
        std::vector<bool> emptyArguments;
    };
    std::vector<CallArguments> calls;
    std::optional<LibraryCommandId> nextCommand;
    bool groupedValue = false;
    bool voidCall = false;
    std::vector<std::size_t> indexStarts;
    auto operandError = StatementTextError::None;
    bool standaloneValue = assignmentAllowed;
    bool sawValue = false;
    auto setFamily = LiteralFamily::Unknown;
    bool hasUnresolvedSetElement = false;
    bool mixedSetType = false;
    bool mixedArrayType = false;
    const auto addSetElement = [&](LiteralFamily family) {
        if (!hasUnresolvedSetElement && setFamily != LiteralFamily::Unknown && setFamily != family) {
            if ((setFamily == LiteralFamily::Logical) != (family == LiteralFamily::Logical)) {
                if (operandError == StatementTextError::None)
                    operandError = StatementTextError::MixedSetFamily;
            } else {
                mixedSetType = true;
            }
        }
        setFamily = family;
    };
    const auto digit = [](unsigned char ch) { return ch >= '0' && ch <= '9'; };
    const auto name = [](unsigned char ch) {
        return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch == '_' || ch >= 0x80;
    };
    const auto sameName = [](std::string_view lhs, std::string_view rhs) {
        const auto fold = [](unsigned char ch) {
            return ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch;
        };
        return std::ranges::equal(lhs, rhs, {}, fold, fold);
    };
    const auto unresolved = [&](unsigned code, std::string_view token) {
        if (unresolvedCode == 0) {
            unresolvedCode = code;
            unresolvedName = token;
        }
    };
    u32 memberBase = 0;
    for (std::size_t at = 0; at < source.size();) {
        const char ch = source[at++];
        if (static_cast<unsigned char>(ch) <= ' ')
            continue;
        const bool expectOperand = previous == Previous::Start || previous == Previous::OpenParen ||
            previous == Previous::OpenIndex || previous == Previous::OpenSet ||
            previous == Previous::Separator || previous == Previous::Operator ||
            previous == Previous::MemberDot;
        const bool inSet = !delimiters.empty() && delimiters.back() == '{';
        const bool negated = unaryMinus;
        unaryMinus = false;
        if (ch == ']') {
            standaloneValue = false;
            // The operand scanner handles this position separately (error 14).
            // A closing bracket within a constant set instead takes error 42.
            if (inSet && !expectOperand)
                return StatementTextError::InvalidConstantSet;
            if (expectOperand)
                return StatementTextError::InvalidExpression;
            if (previous != Previous::Identifier && previous != Previous::RightParen &&
                previous != Previous::Number && previous != Previous::RightIndex)
                return StatementTextError::MisplacedClosing;
            if (delimiters.find('[') == std::string::npos)
                return StatementTextError::UnmatchedIndex;
            if (delimiters.back() != '[')
                return StatementTextError::UnclosedParenthesis;
            const auto start = indexStarts.back();
            indexStarts.pop_back();
            if (operandError == StatementTextError::None) {
                const auto index = source.substr(start, at - 1 - start);
                if (!unresolvedCode && index.find_first_not_of("() \t") == index.npos)
                    operandError = StatementTextError::InvalidIndexExpression;
                else
                    operandError = CheckLiteralIndex(index);
            }
            delimiters.pop_back();
            previous = Previous::RightIndex;
        } else if (expectOperand && (ch == '"' || ch == '[')) {
            // An opening '[' in operand position starts a date or subprogram literal.
            if (negated)
                return StatementTextError::MisplacedMinus;
            const auto end = source.find(ch == '"' ? '"' : ']', at);
            if (end == std::string::npos)
                return StatementTextError::UnclosedBracketLiteral;
            if (ch == '[' && operandError == StatementTextError::None &&
                !IsValidDateLiteral(source.substr(at, end - at)))
                operandError = StatementTextError::InvalidDate;
            if (inSet)
                addSetElement(ch == '[' ? LiteralFamily::Date : LiteralFamily::Text);
            sawValue = true;
            at = end + 1;
            previous = Previous::OtherValue;
        } else if (ch == '(' || ch == '[' || ch == '{') {
            if (inSet && ch != '{')
                return StatementTextError::InvalidConstantSet;
            if (ch == '{' && !expectOperand)
                return StatementTextError::None;
            if (ch == '{' && inSet && !hasUnresolvedSetElement &&
                operandError == StatementTextError::None)
                operandError = StatementTextError::InvalidConstantSet;
            if (ch == '[' || (ch == '(' && (!expectOperand || negated)))
                standaloneValue = false;
            if (ch == '(' && (previous == Previous::MemberDot ||
                              (!expectOperand && previous != Previous::Identifier)))
                return StatementTextError::MisplacedLeftParen;
            if (ch == '[' && previous != Previous::Identifier && previous != Previous::RightIndex)
                return StatementTextError::MisplacedOpening;
            delimiters.push_back(ch);
            if (ch == '(') {
                callParentheses.push_back(!expectOperand);
                if (!expectOperand) {
                    calls.push_back({nextCommand, at, {}});
                    nextCommand.reset();
                }
            }
            if (ch == '{') {
                sawValue = true;
                setFamily = LiteralFamily::Unknown;
                hasUnresolvedSetElement = false;
                mixedSetType = false;
            }
            if (ch == '[')
                indexStarts.push_back(at);
            previous = ch == '(' ? Previous::OpenParen : ch == '[' ? Previous::OpenIndex : Previous::OpenSet;
        } else if (ch == ')') {
            if (inSet)
                return StatementTextError::InvalidConstantSet;
            if (negated)
                return StatementTextError::MisplacedMinus;
            // sub_4D6D89 checks token position before either delimiter stack.
            if (expectOperand && previous != Previous::OpenParen && previous != Previous::Separator)
                return StatementTextError::MisplacedRightParen;
            if (delimiters.find('(') == std::string::npos)
                return StatementTextError::UnmatchedParen;
            if (delimiters.back() != '(')
                return StatementTextError::UnclosedIndex;
            delimiters.pop_back();
            groupedValue = !callParentheses.back();
            voidCall = false;
            memberBase = 0;
            if (callParentheses.back()) {
                auto call = std::move(calls.back());
                calls.pop_back();
                if (call.command && findLibraryCommand && operandError == StatementTextError::None) {
                    const auto [library, command] = *call.command;
                    const auto info = findLibraryCommand(library, command);
                    if (info) {
                        memberBase = info->returnType;
                        voidCall = memberBase == 0;
                    }
                    if (!call.emptyArguments.empty() || previous != Previous::OpenParen)
                        call.emptyArguments.push_back(source.substr(call.argumentStart, at - 1 - call.argumentStart)
                            .find_first_not_of("() \t") == std::string_view::npos);
                    if (info && info->argumentCount >= 0 && !unresolvedCode && emptyArgumentMessage.empty()) {
                        const auto count = static_cast<std::size_t>(info->argumentCount);
                        if (!(info->state & 0x20) && call.emptyArguments.size() > count) {
                            operandError = StatementTextError::TooManyLibraryArguments;
                        } else if (count && count == info->arguments.size() && !info->name.empty()) {
                            for (auto i = std::max(count, call.emptyArguments.size()); i-- > 0;) {
                                const auto& parameter = info->arguments[std::min(i, count - 1)];
                                if ((i >= call.emptyArguments.size() || call.emptyArguments[i]) &&
                                    !(parameter.flags & (1u << 1))) {
                                    const auto label = parameter.name.empty() ? std::to_string(i + 1) :
                                        "“" + parameter.name + "”";
                                    emptyArgumentMessage = "“" + info->name + "”库命令的参数" + label +
                                        "不能接受空数据。";
                                    break;
                                }
                            }
                        }
                    }
                }
            }
            callParentheses.pop_back();
            previous = Previous::RightParen;
        } else if (ch == '}') {
            if (!inSet)
                return StatementTextError::None;
            if (!hasUnresolvedSetElement && previous == Previous::Separator &&
                operandError == StatementTextError::None)
                operandError = StatementTextError::MissingSetElement;
            mixedArrayType |= mixedSetType && !hasUnresolvedSetElement;
            delimiters.pop_back();
            previous = Previous::OtherValue;
        } else if (ch == ',') {
            if (!inSet)
                standaloneValue = false;
            if (negated)
                return StatementTextError::MisplacedMinus;
            if (expectOperand && previous != Previous::OpenParen && previous != Previous::Separator)
                return StatementTextError::MisplacedComma;
            if (!delimiters.empty() && delimiters.back() == '(' && !calls.empty()) {
                auto& call = calls.back();
                call.emptyArguments.push_back(source.substr(call.argumentStart, at - 1 - call.argumentStart)
                    .find_first_not_of("() \t") == std::string_view::npos);
                call.argumentStart = at;
            }
            if (!delimiters.empty() && delimiters.back() == '(' && calls.empty() &&
                operandError == StatementTextError::None)
                operandError = StatementTextError::InvalidGrouping;
            if (!delimiters.empty() && delimiters.back() == '[' && !unresolvedCode &&
                operandError == StatementTextError::None)
                operandError = StatementTextError::InvalidIndexExpression;
            if (inSet && !hasUnresolvedSetElement && previous == Previous::Separator &&
                operandError == StatementTextError::None)
                operandError = StatementTextError::MissingSetElement;
            previous = Previous::Separator;
        } else if (expectOperand && (digit(ch) || ch == '.')) {
            if (previous == Previous::MemberDot && operandError == StatementTextError::None)
                operandError = StatementTextError::InvalidRightOperand;
            while (at < source.size() && (digit(source[at]) || source[at] == '.'))
                ++at;
            if (at < source.size() && (source[at] == 'e' || source[at] == 'E')) {
                ++at;
                if (at < source.size() && (source[at] == '+' || source[at] == '-'))
                    ++at;
                while (at < source.size() && digit(source[at]))
                    ++at;
            }
            if (inSet)
                addSetElement(LiteralFamily::Numeric);
            sawValue = true;
            previous = Previous::Number;
        } else if (expectOperand && (name(ch) || ch == '#' || ch == '&')) {
            const auto start = at - 1;
            while (at < source.size()) {
                if (name(source[at]) || digit(source[at])) {
                    ++at;
                } else if (at + 1 < source.size() && source[at] == ':' && source[at + 1] == ':') {
                    at += 2;
                } else {
                    break;
                }
            }
            const auto token = std::string_view(source).substr(start, at - start);
            const auto qualSplit = token.find("::");
            const auto bareToken = qualSplit == std::string_view::npos ? token : token.substr(qualSplit + 2);
            const bool logical = token == "真" || token == "假" || token == "true" || token == "false";
            const bool otherValue = ch == '#' || ch == '&' || logical;
            if (previous == Previous::MemberDot && memberBase != 0 && !otherValue) {
                const auto baseType = memberBase;
                const auto record = std::ranges::find(model.dataTypes, baseType, &program::DataType::id);
                memberBase = 0;
                const auto suffix = source.substr(at);
                const auto next = suffix.find_first_not_of(" \t");
                const bool commandCall = next != suffix.npos && suffix[next] == '(';
                const bool scalar = program::IsBuiltinType(baseType) && baseType != kAllType;
                if (scalar || (commandCall && record != model.dataTypes.end())) {
                    unresolved(commandCall ? 36 : 34, token);
                } else if (record != model.dataTypes.end() && !commandCall) {
                    if (const auto fields = program::ReadDeclarations(record->membersRaw, record->memberCount, "记录成员")) {
                        const auto field = std::ranges::find_if(*fields, [&](const auto& candidate) {
                            if (candidate.body.size() < 7 || candidate.body[6] > 200)
                                return false;
                            const auto start = 7 + 4 * static_cast<std::size_t>(candidate.body[6]);
                            if (start >= candidate.body.size())
                                return false;
                            const auto first = reinterpret_cast<const char*>(candidate.body.data() + start);
                            const std::string_view name(first, candidate.body.size() - start);
                            return sameName(text::DecodeToUtf8(name.substr(0, name.find('\0')), charset), token);
                        });
                        if (field == fields->end())
                            unresolved(34, token);
                        else if (field->body[6] == 0)
                            memberBase = ReadU32At(field->body, 0);
                    }
                }
            } else {
                memberBase = 0;
                if (previous != Previous::MemberDot && !otherValue) {
                    const auto suffix = source.substr(at);
                    const auto next = suffix.find_first_not_of(" \t");
                    if ((next != suffix.npos && suffix[next] == '(') ||
                        (next == suffix.npos && previous == Previous::Start && assignmentAllowed)) {
                        const bool declared = std::ranges::any_of(model.handlers, [&](const auto& handler) {
                            return sameName(handler.name.c_str(), bareToken);
                        }) || std::ranges::any_of(model.dllCommands, [&](const auto& dll) {
                            return sameName(dll.name.c_str(), bareToken);
                        });
                        if (!declared && findLibraryName && findLibraryName(bareToken, false, &nextCommand) == false)
                            unresolved(37, token);
                    } else if (const auto* symbol = scope.FindBySourceName(token);
                        symbol && symbol->kind != SymbolKind::Type && symbol->kind != SymbolKind::Assembly) {
                        if (!symbol->array)
                            memberBase = symbol->type;
                    } else if ((next == suffix.npos ? previous != Previous::Start : suffix[next] != '(') &&
                               token != "_自身") {
                        const bool formName = resource && std::ranges::any_of(resource->forms, [&](const auto& form) {
                            return sameName(form.name, token) ||
                                std::ranges::any_of(form.units, [&](const auto& unit) { return sameName(unit.name, token); }) ||
                                std::ranges::any_of(form.menus, [&](const auto& menu) { return sameName(menu.name, token); });
                        });
                        if (!formName)
                            unresolved(30, token);
                    }
                } else if (ch == '#' && token.size() > 1 && resource && findLibraryName &&
                           std::ranges::none_of(resource->constants, [&](const auto& constant) {
                               const auto cName = qualSplit == std::string_view::npos ? token.substr(1) : bareToken;
                               return sameName(constant.name.c_str(), cName);
                           }) && findLibraryName(qualSplit == std::string_view::npos ? token.substr(1) : bareToken, true, nullptr) == false) {
                    unresolved(55, token.substr(1));
                } else if (ch == '&' && token.size() > 1 &&
                           std::ranges::none_of(model.handlers, [&](const auto& handler) {
                               const auto sName = qualSplit == std::string_view::npos ? token.substr(1) : bareToken;
                               return sameName(handler.name.c_str(), sName);
                           })) {
                    unresolved(27, token.substr(1));
                }
            }
            if (!inSet) {
                standaloneValue &= logical;
                sawValue |= logical;
            }
            if (inSet) {
                if (logical)
                    addSetElement(LiteralFamily::Logical);
                else if (otherValue) {
                    hasUnresolvedSetElement = true;
                    standaloneValue = false;
                }
            }
            if (negated && otherValue)
                return StatementTextError::MisplacedMinus;
            if (inSet && !otherValue)
                return StatementTextError::InvalidConstantSet;
            previous = ch == '&' ? Previous::ResourceName :
                otherValue ? Previous::OtherValue : Previous::Identifier;
        } else if (expectOperand && ch == '?' && at < source.size() && source[at] == '?') {
            if (inSet)
                return StatementTextError::InvalidConstantSet;
            if (negated)
                return StatementTextError::MisplacedMinus;
            ++at;
            standaloneValue = false;
            previous = Previous::OtherValue;
        } else if (std::string_view("+-*/\\^%<>=!.|&").find(ch) != std::string_view::npos ||
                   (ch == '?' && at < source.size() && source[at] == '=')) {
            if (inSet && !expectOperand)
                return StatementTextError::InvalidConstantSet;
            if (!expectOperand)
                standaloneValue = false;
            if (expectOperand) {
                if (ch != '-')
                    return StatementTextError::InvalidExpression;
                if (negated)
                    return StatementTextError::None;
                unaryMinus = true;
            } else if (ch == '.' && previous != Previous::Identifier && previous != Previous::RightIndex &&
                       previous != Previous::RightParen && previous != Previous::ResourceName) {
                return StatementTextError::MisplacedMemberDot;
            } else if (at < source.size() &&
                       ((std::string_view("<>!=?").find(ch) != std::string_view::npos && source[at] == '=') ||
                        (ch == '<' && source[at] == '>') ||
                        ((ch == '&' || ch == '|') && source[at] == ch))) {
                ++at;
            } else if (ch == '=' && delimiters.find('(') == std::string::npos) {
                if (assignmentAllowed && ((previous != Previous::Identifier && previous != Previous::RightIndex) ||
                                          !indexStarts.empty()))
                    return StatementTextError::InvalidAssignment;
                assignmentAllowed = false;
            }
            if (ch == '.' && previous == Previous::RightParen && operandError == StatementTextError::None &&
                emptyArgumentMessage.empty() && (groupedValue || voidCall))
                operandError = groupedValue ? StatementTextError::InvalidRightOperand :
                                              StatementTextError::InvalidMemberExpression;
            if (ch == '.' && previous != Previous::Identifier && previous != Previous::RightParen)
                memberBase = 0;
            previous = ch == '.' ? Previous::MemberDot : Previous::Operator;
        } else {
            return StatementTextError::None;
        }
    }
    if (unaryMinus)
        return StatementTextError::MisplacedMinus;
    // End-of-line precedence in sub_4D6D89: constant set (40), parentheses (9), index (18).
    if (delimiters.find('{') != std::string::npos)
        return StatementTextError::UnclosedConstantSet;
    if (delimiters.find('(') != std::string::npos)
        return StatementTextError::UnmatchedParen;
    if (!delimiters.empty())
        return StatementTextError::UnmatchedIndex;
    if (previous == Previous::MemberDot)
        return StatementTextError::InvalidRightOperand;
    if (previous == Previous::Operator)
        return StatementTextError::MissingRightOperand;
    if (operandError != StatementTextError::None)
        return operandError;
    if (standaloneValue && sawValue)
        return StatementTextError::StatementIsValue;
    return mixedArrayType ? StatementTextError::MixedArrayType : StatementTextError::None;
}

const char* StatementTextMessage(StatementTextError error) {
    switch (error) {
        case StatementTextError::UnclosedText: return "文本串缺少双引号或者回双引号。";
        case StatementTextError::MisplacedMinus: return "负号处于错误位置。";
        case StatementTextError::MisplacedLeftParen: return "左括号处于错误位置。";
        case StatementTextError::MisplacedRightParen: return "右括号处于错误位置。";
        case StatementTextError::UnmatchedParen: return "括号符不匹配。";
        case StatementTextError::UnclosedIndex: return "括号表达式中存在多余的中括号符。";
        case StatementTextError::MisplacedComma: return "逗号（参数分隔符）处于错误位置。";
        case StatementTextError::UnclosedBracketLiteral: return "日期时间串或者子程序名称串缺少结束符。";
        case StatementTextError::InvalidExpression: return "存在无效的字符、名称、运算符或表达式。";
        case StatementTextError::MisplacedOpening: return "左中括号处于错误位置。";
        case StatementTextError::MisplacedClosing: return "右中括号处于错误位置。";
        case StatementTextError::UnclosedParenthesis: return "中括号表达式中存在多余的括号符。";
        case StatementTextError::UnmatchedIndex: return "中括号符不匹配。";
        case StatementTextError::MisplacedMemberDot: return "句点（对象成员引用符）处于错误位置。";
        case StatementTextError::InvalidRightOperand: return "运算符的右侧运算数据非法。";
        case StatementTextError::MissingRightOperand: return "运算符无右侧运算数据。";
        case StatementTextError::InvalidAssignment: return "存在错误的赋值表达式。";
        case StatementTextError::StatementIsValue: return "不能为参数数据，必须为命令。";
        case StatementTextError::InvalidDate: return "日期时间数据格式错误。";
        case StatementTextError::TooManyLibraryArguments: return "为某支持库命令提供了过多的参数。";
        case StatementTextError::InvalidGrouping: return "存在错误的括号表达式。";
        case StatementTextError::InvalidIndexExpression: return "存在错误的数组成员指定表达式。";
        case StatementTextError::InvalidMemberExpression: return "错误的对象成员访问表达式。";
        case StatementTextError::FractionalIndex: return "指定数组成员时不能使用小数。";
        case StatementTextError::NonPositiveIndex: return "引用数组组件时必须从1开始。";
        case StatementTextError::UnclosedConstantSet: return "常数集定义串缺少结束符。";
        case StatementTextError::MissingSetElement: return "常数集中存在未定义的成员。";
        case StatementTextError::MixedSetFamily:
        case StatementTextError::MixedArrayType: return "常数集中存在不同数据类型的成员。";
        case StatementTextError::InvalidConstantSet: return "常数集定义串格式错误。";
        case StatementTextError::None: return "";
    }
    return "";
}

}  // namespace

bool CheckSavedStatementText(const Statement& statement,
                             const Scope& scope,
                             const ProgramModel& model,
                             const eobjparse::sections::ProgramResource* resource,
                             text::Charset charset,
                             const LibraryNameLookup& findLibraryName,
                             const LibraryCommandLookup& findLibraryCommand,
                             const std::string& where,
                             CheckResult& result) {
    std::string unresolvedName;
    unsigned unresolvedCode = 0;
    std::string emptyArgumentMessage;
    const auto syntax = CheckStatementText(statement.firstText, statement.tag == 0x6A,
                                           scope, model, resource, charset, unresolvedName, unresolvedCode,
                                           findLibraryName, findLibraryCommand, emptyArgumentMessage);
    if (syntax != StatementTextError::None) {
        result.diagnostics.push_back(Error(std::to_string(static_cast<unsigned>(syntax)), where,
            std::string("预处理：") + StatementTextMessage(syntax)));
        return true;
    }
    if (!emptyArgumentMessage.empty()) {
        result.diagnostics.push_back(Error("10048", where, emptyArgumentMessage));
        return true;
    }
    if (unresolvedCode != 0) {
        // 错误码 27/30/34/36/55 的映射原版就这么乱编，别整理。
        const char* category = unresolvedCode == 27 ? "子程序" : unresolvedCode == 30 ? "变量" :
            unresolvedCode == 34 ? "对象成员" : unresolvedCode == 36 ? "对象成员命令" :
            unresolvedCode == 55 ? "常量" : "命令／子程序／Dll命令调用";
        const char* hint = unresolvedCode == 27 ? "（请检查子程序名称或所属程序集）" :
            unresolvedCode == 30 ? "（请检查变量是否已声明、作用域是否正确或拼写有误）" :
            unresolvedCode == 34 ? "（请检查数据类型成员名或组件属性名）" :
            unresolvedCode == 36 ? "（请检查对象类型或支持库）" :
            unresolvedCode == 55 ? "（请检查常量表、资源表或支持库引用）" :
            "（请检查拼写或所需支持库/模块引用）";
        result.diagnostics.push_back(Error(std::to_string(unresolvedCode), where,
            std::string("找不到指定的") + category + "名称“" + unresolvedName + "”" + hint + "。"));
        return true;
    }
    return false;
}

}  // namespace easyc::semantics::detail
