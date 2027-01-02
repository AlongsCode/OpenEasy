#include "eobjparse/sections/compile_conditions.hpp"

#include "eobjparse/binary_io.hpp"
#include <map>
#include <set>

namespace eobjparse::sections {

namespace {

std::size_t SkipAsciiSpace(std::string_view s, std::size_t pos) noexcept {
    while (pos < s.size() && static_cast<u8>(s[pos]) <= 0x20u)
        ++pos;
    return pos;
}

std::optional<Diagnostic> ReadTextArray(ByteReader& r, text::Charset charset,
                                        std::vector<std::string>& out,
                                        std::string_view what) {
    u32 count = 0;
    if (!r.Count(count) || count > r.Remaining() / 4u)
        return MakeError("Q0002", "编译条件信息段：" + std::string(what) + "条数不合法");
    out.resize(count);
    for (u32 i = 0; i < count; ++i) {
        if (!r.Text(out[i], charset)) {
            return MakeError("Q0003", "编译条件信息段：" + std::string(what) + "第 " +
                                          std::to_string(i + 1) + " 项越界");
        }
    }
    return std::nullopt;
}

} // namespace

std::span<const BuiltinMacro> BuiltinCompileMacros() noexcept {
    static constexpr BuiltinMacro macros[] = {
        {"WINDOWS", "Windows 目标（x86 和 x64）", [](MacroTarget t) { return t.windows(); }},
        {"LINUX", "Linux 目标", [](MacroTarget t) { return !t.android() && t.linuxX64; }},
        {"ANDROID", "Android 目标", [](MacroTarget t) { return t.android(); }},
        {"ARM64", "ARM 64 位目标", [](MacroTarget t) { return t.androidArm64; }},
        {"ARMV7A", "ARMv7a 32 位目标", [](MacroTarget t) { return t.androidArmv7a; }},
        {"X86", "x86 目标", [](MacroTarget t) { return t.x86(); }},
        {"X64", "x64 目标", [](MacroTarget t) { return t.x64(); }},
        {"32位", "32 位目标", [](MacroTarget t) { return t.is32Bit(); }},
        {"64位", "64 位目标", [](MacroTarget t) { return !t.is32Bit(); }},
        {"调试版", "调试构建", [](MacroTarget t) { return t.debug; }},
        {"发布版", "发布构建", [](MacroTarget t) { return !t.debug; }},
        {"静态编译", "静态链接", [](MacroTarget t) { return t.staticLink; }},
        {"动态编译", "动态链接", [](MacroTarget t) { return !t.staticLink; }},
        {"WIN32", "Windows x86", [](MacroTarget t) { return t.x86(); }},
        {"WIN64", "Windows x64", [](MacroTarget t) { return t.windows() && t.windowsX64; }},
        {"_WIN32", "Windows（含 x64）", [](MacroTarget t) { return t.windows(); }},
        {"_WIN64", "Windows x64", [](MacroTarget t) { return t.windows() && t.windowsX64; }},
        {"_DEBUG", "调试版的兼容名称", [](MacroTarget t) { return t.debug; }},
        {"_调试", "调试版的兼容名称", [](MacroTarget t) { return t.debug; }},
    };
    return macros;
}

bool IsEnableCondition(std::string_view name) noexcept {
    return name == "启用条件" || text::CaseInsensitiveEqualUtf8(name, "cfg");
}

bool CompileConditions::ShadowsBuiltin(const BuiltinMacro& macro) const noexcept {
    for (const auto& scheme : macros)
        if (MatchCompileConditionToken(scheme, macro.name, false)) return true;
    return false;
}

bool CompileConditions::IsDefined(std::string_view name, bool debugMode) const noexcept {
    if (target) {
        for (const auto& macro : BuiltinCompileMacros())
            if (text::CaseInsensitiveEqualUtf8(name, macro.name) && !ShadowsBuiltin(macro))
                return macro.enabled(*target);
    }
    const auto* active = ActiveMacros();
    return MatchCompileConditionToken(active ? std::string_view(*active) : std::string_view{}, name, debugMode);
}

namespace {

std::string_view TakeMacroName(std::string_view& rest) {
    const auto start = rest;
    while (!rest.empty()) {
        const auto c = static_cast<unsigned char>(rest.front());
        if (c < 128) {
            if (c != '_' && !(c >= '0' && c <= '9') && !(c >= 'A' && c <= 'Z') &&
                !(c >= 'a' && c <= 'z')) break;
        } else if (rest.starts_with("且") || rest.starts_with("或") ||
                   rest.starts_with("＝") || rest.starts_with("≠") ||
                   rest.starts_with("（") || rest.starts_with("）") ||
                   rest.starts_with("，") || rest.starts_with("“") || rest.starts_with("”") ||
                   rest.starts_with("！") || rest.starts_with("　")) {
            break;
        }
        rest.remove_prefix(1);
    }
    return start.substr(0, start.size() - rest.size());
}

template<class Value, class Lookup>
class ConditionParser {
public:
    ConditionParser(Lookup lookup, std::string_view input) : lookup_(lookup), rest_(input) {}

    std::expected<Value, std::string> Parse() {
        auto value = Or(0);
        Skip();
        if (!error_.empty()) return std::unexpected(error_);
        if (!rest_.empty()) return std::unexpected("无法识别的条件内容 “" + std::string(rest_) + "”");
        return value;
    }

private:
    Lookup lookup_;
    std::string_view rest_;
    std::string error_;

    void Skip() {
        for (;;) {
            rest_.remove_prefix(SkipAsciiSpace(rest_, 0));
            if (rest_.starts_with("　")) {
                rest_.remove_prefix(std::string_view("　").size());
                continue;
            }
            break;
        }
    }

    bool Take(std::string_view token) {
        Skip();
        if (!rest_.starts_with(token)) return false;
        rest_.remove_prefix(token.size());
        return true;
    }

    // 匹配前缀逻辑非：半角 '!'（排除 '!='）、全角 '！' 以及独立词元 '非'。
    // '非' 必须作为完整词元出现（后接空白/括号/感叹号等分隔符），避免误切名为“非常量”的宏标识符。
    bool TakeUnaryNot() {
        Skip();
        if (rest_.starts_with("!") && !rest_.starts_with("!=")) {
            rest_.remove_prefix(1);
            return true;
        }
        if (rest_.starts_with("！")) {
            rest_.remove_prefix(std::string_view("！").size());
            return true;
        }
        if (rest_.starts_with("非")) {
            auto probe = rest_;
            if (TakeMacroName(probe) == "非") {
                rest_ = probe;
                return true;
            }
        }
        return false;
    }

    Value Fail(const char* message) {
        if (error_.empty()) error_ = message;
        return false;
    }

    Value Or(unsigned depth) {
        auto result = And(depth);
        while (Take("或")) {
            auto rhs = And(depth);
            result = std::move(result) || std::move(rhs);
        }
        return result;
    }

    Value And(unsigned depth) {
        auto result = Compare(depth);
        while (Take("且")) {
            auto rhs = Compare(depth);
            result = std::move(result) && std::move(rhs);
        }
        return result;
    }

    Value Compare(unsigned depth) {
        const auto lhs = Unary(depth);
        if (Take("!=") || Take("≠") || Take("<>")) return lhs != Unary(depth);
        if (Take("==") || Take("=") || Take("＝")) return lhs == Unary(depth);
        return lhs;
    }

    Value Unary(unsigned depth) {
        bool negated = false;
        while (TakeUnaryNot()) {
            negated = !negated;
        }
        auto value = Atom(depth);
        return negated ? !std::move(value) : std::move(value);
    }

    Value Atom(unsigned depth) {
        if (Take("(") || Take("（")) {
            if (depth >= 64) return Fail("条件括号嵌套过深");
            auto result = Or(depth + 1);
            if (!Take(")") && !Take("）")) return Fail("条件缺少右括号");
            return result;
        }
        Skip();
        const auto name = TakeMacroName(rest_);
        if (name.empty()) return Fail("请填写宏名称、真、假或括号表达式");
        if (name == "真" || name == "假") return name == "真";
        return lookup_(name);
    }
};

} // namespace

std::expected<bool, std::string> CompileConditions::Evaluate(std::string_view expression) const {
    auto lookup = [this](std::string_view name) { return IsDefined(name); };
    return ConditionParser<bool, decltype(lookup)>(lookup, expression).Parse();
}

namespace {

// Each bit is a possible target, debug/release and link mode combination.
// Project macros are free variables. A conjunction can prove incompatible
// literals even if neither variable is set by the currently selected scheme.
constexpr MacroTarget platforms[] = {
    {}, {.windowsX64 = true}, {.linuxX64 = true}, {.androidArm64 = true}, {.androidArmv7a = true}, {.androidX64 = true}};
constexpr u32 allTargets = (1u << (4 * std::size(platforms))) - 1;

struct Possibility {
    u32 targets = allTargets;
    std::map<std::string, bool> literals;

    void require(const Possibility& b) {
        targets &= b.targets;
        for (const auto& [name, expected] : b.literals) {
            const auto [it, inserted] = literals.try_emplace(name, expected);
            if (!inserted && it->second != expected) targets = 0;
        }
    }
};

struct Proof {
    Possibility yes, no;
    Proof() = default;
    Proof(bool value) { (value ? no : yes).targets = 0; }

    Proof inverted() const { auto copy = *this; std::swap(copy.yes, copy.no); return copy; }
    Proof operator!() const { return inverted(); }
    Proof operator==(const Proof& b) const {
        if (!b.no.targets) return *this;
        if (!b.yes.targets) return inverted();
        if (!no.targets) return b;
        if (!yes.targets) return b.inverted();
        Proof r;
        r.yes.targets = (yes.targets & b.yes.targets) | (no.targets & b.no.targets);
        r.no.targets = (yes.targets & b.no.targets) | (no.targets & b.yes.targets);
        return r;
    }
    Proof operator!=(const Proof& b) const { return (*this == b).inverted(); }
    friend Proof operator&&(Proof a, const Proof& b) {
        a.yes.require(b.yes);
        a.no.targets |= b.no.targets;
        a.no.literals.clear();
        return a;
    }
    friend Proof operator||(Proof a, const Proof& b) {
        a.no.require(b.no);
        a.yes.targets |= b.yes.targets;
        a.yes.literals.clear();
        return a;
    }
};

Proof TargetValues(const BuiltinMacro& builtin) {
    Proof result;
    result.yes.targets = 0;
    u32 bit = 1;
    for (auto target : platforms) {
        for (int mode = 0; mode < 4; ++mode, bit <<= 1) {
            target.debug = (mode & 1) != 0;
            target.staticLink = (mode & 2) != 0;
            if (builtin.enabled(target)) result.yes.targets |= bit;
        }
    }
    result.no.targets = allTargets ^ result.yes.targets;
    return result;
}

} // namespace

std::vector<ConditionWarning> CompileConditions::Warnings(std::span<const std::string_view> expressions) const {
    using Kind = ConditionWarning::Kind;
    std::vector<ConditionWarning> warnings;
    Possibility enabled;
    for (std::size_t i = 0; i < expressions.size(); ++i) {
        const auto expr = expressions[i];
        std::set<std::string> reported;
        auto lookup = [&](std::string_view name) {
            for (const auto& builtin : BuiltinCompileMacros()) {
                if (text::CaseInsensitiveEqualUtf8(name, builtin.name) && !ShadowsBuiltin(builtin))
                    return TargetValues(builtin);
            }
            std::string key(name);
            for (auto& c : key)
                if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            bool known = false;
            for (const auto& scheme : macros) {
                if (MacroListContains(scheme, name)) { known = true; break; }
            }
            if (!known && reported.insert(key).second)
                warnings.push_back({Kind::UndefinedMacro, i, static_cast<std::size_t>(name.data() - expr.data()),
                                    std::string(name)});
            Proof value;
            value.yes.literals.emplace(key, true);
            value.no.literals.emplace(key, false);
            return value;
        };
        const auto before = warnings.size();
        const auto parsed = ConditionParser<Proof, decltype(lookup)>(lookup, expr).Parse();
        if (!parsed) {
            warnings.resize(before); // 语法错误交给 Evaluate 处理
            continue;
        }
        if (!enabled.targets) continue;
        enabled.require(parsed->yes);
        if (!enabled.targets)
            warnings.push_back({Kind::Contradiction, i, 0, {}});
    }
    return warnings;
}

bool MatchCompileConditionToken(std::string_view activeMacrosUtf8,
                                std::string_view tokenUtf8,
                                bool debugMode) noexcept {
    if (tokenUtf8.empty())
        return false;
    // 内置调试编译条件标记："_DEBUG"（ASCII 不区分大小写）或 "_调试"。
    if (text::CaseInsensitiveEqualUtf8(tokenUtf8, "_DEBUG") || tokenUtf8 == "_调试")
        return debugMode;
    return MacroListContains(activeMacrosUtf8, tokenUtf8);
}

bool MacroListContains(std::string_view activeMacrosUtf8, std::string_view tokenUtf8) noexcept {
    if (activeMacrosUtf8.empty() || tokenUtf8.empty()) return false;
    std::size_t pos = 0;
    for (;;) {
        pos = SkipAsciiSpace(activeMacrosUtf8, pos);
        const std::size_t comma = activeMacrosUtf8.find(',', pos);
        auto item = activeMacrosUtf8.substr(pos, comma - pos);
        while (!item.empty() && static_cast<u8>(item.back()) <= 0x20u) item.remove_suffix(1);
        if (text::CaseInsensitiveEqualUtf8(item, tokenUtf8))
            return true;
        if (comma == std::string_view::npos) return false;
        pos = comma + 1u;
    }
}

namespace {

// 旧备注每个括号内为“或”，连续括号为“且”。读取和升级复用同一套分组规则。
enum class PrefixResult { Complete, Excluded, Malformed };

template<class Accept>
PrefixResult ScanLegacy(std::string_view text, std::size_t& bodyOffset, Accept accept) {
    std::size_t pos = 0;
    for (;;) {
        auto next = SkipAsciiSpace(text, pos);
        bodyOffset = pos ? next : 0;
        if (next >= text.size() || text[next] != '$') return PrefixResult::Complete;
        next = SkipAsciiSpace(text, next + 1);
        if (next >= text.size() || text[next] != '(') return PrefixResult::Complete;
        const auto close = text.find(')', next + 1);
        if (close == text.npos) return PrefixResult::Malformed;
        bool matched = false;
        pos = next + 1;
        for (;;) {
            const auto begin = SkipAsciiSpace(text, pos);
            const auto end = text.substr(begin, close - begin).find(',');
            const auto token = text.substr(begin, end == text.npos ? close - begin : end);
            const bool negative = token.starts_with('!');
            if (!matched) matched = accept(token.substr(negative ? 1 : 0), negative, end == text.npos);
            if (end == text.npos) break;
            pos = begin + end + 1;
        }
        if (!matched) return PrefixResult::Excluded;
        pos = close + 1;
    }
}

} // namespace

bool CompileConditions::MentionsKnownLegacyMacro(std::string_view remarkUtf8) const noexcept {
    bool known = false;
    std::size_t offset = 0;
    const auto result = ScanLegacy(remarkUtf8, offset, [&](std::string_view name, bool, bool last) {
        while (!name.empty() && static_cast<u8>(name.back()) <= 0x20u)
            name.remove_suffix(1);
        if (!known && !name.empty()) {
            if (text::CaseInsensitiveEqualUtf8(name, "_DEBUG") || name == "_调试") {
                known = true;
            } else {
                for (const auto& builtin : BuiltinCompileMacros()) {
                    if (text::CaseInsensitiveEqualUtf8(name, builtin.name)) {
                        known = true;
                        break;
                    }
                }
                if (!known) {
                    for (const auto& scheme : macros) {
                        if (MacroListContains(scheme, name)) {
                            known = true;
                            break;
                        }
                    }
                }
            }
        }
        return last;
    });
    return result == PrefixResult::Complete && known;
}

bool CompileConditions::IncludesRemark(std::string_view remarkUtf8, bool debugMode,
                                       std::string* remainder) const {
    std::size_t offset = 0;
    const auto result = ScanLegacy(remarkUtf8, offset, [&](std::string_view name, bool negative, bool) {
        return IsDefined(name, debugMode) != negative;
    });
    if (remainder)
        remainder->assign(result == PrefixResult::Excluded ? remarkUtf8 : remarkUtf8.substr(offset));
    return result != PrefixResult::Excluded;
}

std::optional<LegacyConditionPrefix> CompileConditions::ParseLegacyPrefix(std::string_view remark) const {
    LegacyConditionPrefix prefix;
    std::string expression;
    bool valid = true;
    const auto result = ScanLegacy(remark, prefix.bodyOffset, [&](std::string_view name, bool negative, bool last) {
        auto rest = name;
        if (TakeMacroName(rest).empty() || !rest.empty() || name == "真" || name == "假") valid = false;
        if (text::CaseInsensitiveEqualUtf8(name, "_DEBUG") || name == "_调试") {
            // 有旧的自定义“调试版”时不能让它接管原有调试条件。
            bool collision = false;
            for (const auto& list : macros) collision |= MacroListContains(list, "调试版");
            name = collision ? "_DEBUG" : "调试版";
        }
        if (!expression.empty()) expression += " 或 ";
        expression += name;
        expression += negative ? "=假" : "=真";
        if (last) {
            prefix.expressions.push_back(std::move(expression));
            expression.clear();
        }
        return last;
    });
    if (!valid || result != PrefixResult::Complete || prefix.expressions.empty()) return std::nullopt;
    return prefix;
}

std::expected<CompileConditions, Diagnostic> ReadCompileConditions(
    std::span<const u8> data, text::Charset charset) {
    CompileConditions out;
    out.present = true;

    ByteReader r(data);
    if (!r.I32(out.activeIndex))
        return std::unexpected(MakeError("Q0001", "编译条件信息段：激活索引读失败"));
    if (auto err = ReadTextArray(r, charset, out.labels, "标签"))
        return std::unexpected(std::move(*err));
    if (auto err = ReadTextArray(r, charset, out.macros, "宏"))
        return std::unexpected(std::move(*err));
    if (out.labels.size() != out.macros.size()) {
        return std::unexpected(MakeError(
            "Q0004", "编译条件信息段：标签 " + std::to_string(out.labels.size()) +
                         " 项与宏 " + std::to_string(out.macros.size()) + " 项数量不一致"));
    }
    if (!r.AtEnd()) {
        const auto rest = r.Rest();
        out.extraTrailing.assign(rest.data(), rest.size());
    }
    return out;
}

std::expected<CompileConditions, Diagnostic> ReadCompileConditions(
    const archive::Archive& archive, text::Charset charset) {
    const auto* sec = archive.Find(archive::SectionKind::CompileCondition);
    if (!sec)
        return CompileConditions{};
    return ReadCompileConditions(std::span<const u8>(sec->data.data(), sec->data.size()), charset);
}

bytes WriteCompileConditions(const CompileConditions& conditions, text::Charset charset) {
    ByteWriter w;
    w.I32(conditions.activeIndex);
    w.StringArray(conditions.labels, charset);
    w.StringArray(conditions.macros, charset);
    if (!conditions.extraTrailing.empty())
        w.Raw(conditions.extraTrailing);
    return std::move(w.buffer);
}

} // namespace eobjparse::sections
