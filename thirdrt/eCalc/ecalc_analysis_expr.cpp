#include "library.hpp"
#include "ecalc_analysis.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

namespace edk_lib::ecalc {

namespace {

enum class ExprOp : std::uint8_t {
    PushConst,
    PushX,
    Neg,
    Add,
    Sub,
    Mul,
    Div,
    Pow,
    FuncAbs,
    FuncAcos,
    FuncAsin,
    FuncAtan,
    FuncAcot,
    FuncCos,
    FuncCosh,
    FuncCot,
    FuncExp,
    FuncFloor,
    FuncMod,
    FuncLn,
    FuncLog10,
    FuncPow,
    FuncSin,
    FuncSinh,
    FuncSqrt,
    FuncTan,
    FuncTanh,
};

struct ExprInstr {
    ExprOp op = ExprOp::PushConst;
    double imm = 0.0;
};

struct ExprProgram {
    std::vector<ExprInstr> code;

    [[nodiscard]] bool eval(double x, double& out) const noexcept {
        std::array<double, 256> stk{};
        std::size_t sp = 0u;

        auto push = [&](double v) noexcept -> bool {
            if (sp >= stk.size() || !std::isfinite(v)) {
                return false;
            }
            stk[sp++] = v;
            return true;
        };

        for (const auto& ins : code) {
            switch (ins.op) {
            case ExprOp::PushConst:
                if (!push(ins.imm)) return false;
                break;
            case ExprOp::PushX:
                if (!push(x)) return false;
                break;
            case ExprOp::Neg:
                if (sp < 1u) return false;
                stk[sp - 1u] = -stk[sp - 1u];
                break;
            case ExprOp::Add:
                if (sp < 2u) return false;
                stk[sp - 2u] += stk[sp - 1u];
                --sp;
                if (!std::isfinite(stk[sp - 1u])) return false;
                break;
            case ExprOp::Sub:
                if (sp < 2u) return false;
                stk[sp - 2u] -= stk[sp - 1u];
                --sp;
                if (!std::isfinite(stk[sp - 1u])) return false;
                break;
            case ExprOp::Mul:
                if (sp < 2u) return false;
                stk[sp - 2u] *= stk[sp - 1u];
                --sp;
                if (!std::isfinite(stk[sp - 1u])) return false;
                break;
            case ExprOp::Div:
                if (sp < 2u || stk[sp - 1u] == 0.0) return false;
                stk[sp - 2u] /= stk[sp - 1u];
                --sp;
                if (!std::isfinite(stk[sp - 1u])) return false;
                break;
            case ExprOp::Pow:
            case ExprOp::FuncPow: {
                if (sp < 2u) return false;
                const double base = stk[sp - 2u];
                const double expo = stk[sp - 1u];
                const double res = std::pow(base, expo);
                if (!std::isfinite(res)) return false;
                stk[sp - 2u] = res;
                --sp;
                break;
            }
            case ExprOp::FuncAbs:
                if (sp < 1u) return false;
                stk[sp - 1u] = std::fabs(stk[sp - 1u]);
                break;
            case ExprOp::FuncAcos: {
                if (sp < 1u) return false;
                const double v = stk[sp - 1u];
                if (v < -1.0 || v > 1.0) return false;
                stk[sp - 1u] = std::acos(v);
                break;
            }
            case ExprOp::FuncAsin: {
                if (sp < 1u) return false;
                const double v = stk[sp - 1u];
                if (v < -1.0 || v > 1.0) return false;
                stk[sp - 1u] = std::asin(v);
                break;
            }
            case ExprOp::FuncAtan:
                if (sp < 1u) return false;
                stk[sp - 1u] = std::atan(stk[sp - 1u]);
                break;
            case ExprOp::FuncAcot:
                if (sp < 1u) return false;
                stk[sp - 1u] = kHalfPi - std::atan(stk[sp - 1u]);
                break;
            case ExprOp::FuncCos:
                if (sp < 1u) return false;
                stk[sp - 1u] = std::cos(stk[sp - 1u]);
                break;
            case ExprOp::FuncCosh: {
                if (sp < 1u) return false;
                const double r = std::cosh(stk[sp - 1u]);
                if (!std::isfinite(r)) return false;
                stk[sp - 1u] = r;
                break;
            }
            case ExprOp::FuncCot: {
                if (sp < 1u) return false;
                const double t = std::tan(stk[sp - 1u]);
                if (t == 0.0 || !std::isfinite(t)) return false;
                const double r = 1.0 / t;
                if (!std::isfinite(r)) return false;
                stk[sp - 1u] = r;
                break;
            }
            case ExprOp::FuncExp: {
                if (sp < 1u) return false;
                const double r = std::exp(stk[sp - 1u]);
                if (!std::isfinite(r)) return false;
                stk[sp - 1u] = r;
                break;
            }
            case ExprOp::FuncFloor:
                if (sp < 1u) return false;
                stk[sp - 1u] = std::floor(stk[sp - 1u]);
                break;
            case ExprOp::FuncMod: {
                if (sp < 2u || stk[sp - 1u] == 0.0) return false;
                const double r = std::fmod(stk[sp - 2u], stk[sp - 1u]);
                if (!std::isfinite(r)) return false;
                stk[sp - 2u] = r;
                --sp;
                break;
            }
            case ExprOp::FuncLn: {
                if (sp < 1u || !(stk[sp - 1u] > 0.0)) return false;
                stk[sp - 1u] = std::log(stk[sp - 1u]);
                break;
            }
            case ExprOp::FuncLog10: {
                if (sp < 1u || !(stk[sp - 1u] > 0.0)) return false;
                stk[sp - 1u] = std::log10(stk[sp - 1u]);
                break;
            }
            case ExprOp::FuncSin:
                if (sp < 1u) return false;
                stk[sp - 1u] = std::sin(stk[sp - 1u]);
                break;
            case ExprOp::FuncSinh: {
                if (sp < 1u) return false;
                const double r = std::sinh(stk[sp - 1u]);
                if (!std::isfinite(r)) return false;
                stk[sp - 1u] = r;
                break;
            }
            case ExprOp::FuncSqrt: {
                if (sp < 1u || stk[sp - 1u] < 0.0) return false;
                stk[sp - 1u] = std::sqrt(stk[sp - 1u]);
                break;
            }
            case ExprOp::FuncTan: {
                if (sp < 1u) return false;
                const double r = std::tan(stk[sp - 1u]);
                if (!std::isfinite(r)) return false;
                stk[sp - 1u] = r;
                break;
            }
            case ExprOp::FuncTanh:
                if (sp < 1u) return false;
                stk[sp - 1u] = std::tanh(stk[sp - 1u]);
                break;
            }
        }

        if (sp != 1u || !std::isfinite(stk[0])) {
            return false;
        }
        out = stk[0];
        return true;
    }
};

class ExprParser {
public:
    explicit ExprParser(std::string_view src) noexcept : src_(src) {}

    [[nodiscard]] bool parse(ExprProgram& out) {
        out.code.clear();
        prog_ = &out;
        pos_ = 0u;
        depth_ = 0;

        skip_ws();
        if (eof()) {
            return false;
        }
        if (!parse_add_sub()) {
            out.code.clear();
            return false;
        }
        skip_ws();
        if (!eof()) {
            out.code.clear();
            return false;
        }
        return !out.code.empty();
    }

private:
    std::string_view src_;
    std::size_t pos_ = 0u;
    int depth_ = 0;
    ExprProgram* prog_ = nullptr;

    static constexpr int kMaxRecursionDepth = 128;

    [[nodiscard]] bool eof() const noexcept {
        return pos_ >= src_.size();
    }

    [[nodiscard]] char peek(std::size_t offset = 0u) const noexcept {
        return (pos_ + offset < src_.size()) ? src_[pos_ + offset] : '\0';
    }

    void skip_ws() noexcept {
        while (!eof()) {
            const unsigned char c = static_cast<unsigned char>(src_[pos_]);
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    [[nodiscard]] static bool is_open_bracket(char c) noexcept {
        return c == '(' || c == '[' || c == '{';
    }

    [[nodiscard]] static char matching_close(char open_br) noexcept {
        switch (open_br) {
        case '(': return ')';
        case '[': return ']';
        case '{': return '}';
        default:  return '\0';
        }
    }

    [[nodiscard]] static bool is_digit(char c) noexcept {
        return c >= '0' && c <= '9';
    }

    [[nodiscard]] static bool is_alpha(char c) noexcept {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    }

    void emit(ExprOp op, double imm = 0.0) {
        prog_->code.push_back(ExprInstr{ op, imm });
    }

    // add_sub := mul_div ( ('+' | '-') mul_div )*
    [[nodiscard]] bool parse_add_sub() {
        if (!parse_mul_div(true)) {
            return false;
        }
        while (true) {
            skip_ws();
            const char c = peek();
            if (c != '+' && c != '-') {
                break;
            }
            ++pos_;
            // 禁止连续加减符号（如 x++1）。
            if (!parse_mul_div(false)) {
                return false;
            }
            emit(c == '+' ? ExprOp::Add : ExprOp::Sub);
        }
        return true;
    }

    // mul_div := unary ( ('*' | '/') unary | implicit_mul_factor )*
    [[nodiscard]] bool parse_mul_div(bool allow_unary) {
        if (!parse_unary(allow_unary)) {
            return false;
        }
        while (true) {
            skip_ws();
            const char c = peek();
            if (c == '*' || c == '/') {
                ++pos_;
                if (!parse_unary(false)) {
                    return false;
                }
                emit(c == '*' ? ExprOp::Mul : ExprOp::Div);
            } else if (is_open_bracket(c) || is_alpha(c)) {
                // 隐式乘法：如 2x、2(x+1)、2sin(x)、(x+1)(x-1)。
                if (!parse_power()) {
                    return false;
                }
                emit(ExprOp::Mul);
            } else {
                break;
            }
        }
        return true;
    }

    // unary := ('+' | '-') unary | power（标准数学优先级：-x^2 等价于 -(x^2)）
    [[nodiscard]] bool parse_unary(bool allow_unary) {
        skip_ws();
        const char c = peek();
        if (c == '+' || c == '-') {
            if (!allow_unary) {
                return false;
            }
            ++pos_;
            if (!parse_unary(false)) {
                return false;
            }
            if (c == '-') {
                emit(ExprOp::Neg);
            }
            return true;
        }
        return parse_power();
    }

    // power := primary ( '^' unary_for_pow )?（右结合：2^3^2 == 2^(3^2)，支持 x^-2）
    [[nodiscard]] bool parse_power() {
        if (!parse_primary()) {
            return false;
        }
        skip_ws();
        if (peek() == '^') {
            if (depth_ >= kMaxRecursionDepth) {
                return false;
            }
            ++pos_;
            ++depth_;
            const bool ok = parse_unary(true);
            --depth_;
            if (!ok) {
                return false;
            }
            emit(ExprOp::Pow);
        }
        return true;
    }

    [[nodiscard]] bool parse_primary() {
        skip_ws();
        if (eof()) {
            return false;
        }
        if (depth_ >= kMaxRecursionDepth) {
            return false;
        }

        const char c = peek();

        if (is_open_bracket(c)) {
            const char expected_close = matching_close(c);
            ++pos_;
            ++depth_;
            const bool ok = parse_add_sub();
            --depth_;
            if (!ok) {
                return false;
            }
            skip_ws();
            if (peek() != expected_close) {
                return false;
            }
            ++pos_;
            return true;
        }

        if (is_digit(c) || c == '.') {
            return parse_number();
        }

        if (is_alpha(c)) {
            return parse_identifier();
        }

        return false;
    }

    [[nodiscard]] bool parse_number() {
        const std::size_t start = pos_;
        bool has_digits = false;
        while (is_digit(peek())) {
            ++pos_;
            has_digits = true;
        }
        if (peek() == '.') {
            ++pos_;
            while (is_digit(peek())) {
                ++pos_;
                has_digits = true;
            }
        }
        if (!has_digits) {
            return false;
        }
        if (peek() == '.') {
            return false;
        }

        // 仅在 e/E 后紧跟可选正负号与数字时按科学计数法指数读取，避免吞掉 2exp(x) 中的 exp。
        if (peek() == 'e' || peek() == 'E') {
            std::size_t look = 1u;
            if (peek(look) == '+' || peek(look) == '-') {
                ++look;
            }
            if (is_digit(peek(look))) {
                pos_ += look;
                while (is_digit(peek())) {
                    ++pos_;
                }
            }
        }

        const char* first = src_.data() + start;
        const char* last = src_.data() + pos_;
        double val = 0.0;
        if (!parse_decimal(first, last, val)) {
            return false;
        }
        emit(ExprOp::PushConst, val);
        return true;
    }

    struct FuncEntry {
        std::string_view name;
        ExprOp op;
        int arity;
    };

    static constexpr std::array<FuncEntry, 19> kFunctions = {{
        { "abs",   ExprOp::FuncAbs,   1 },
        { "acos",  ExprOp::FuncAcos,  1 },
        { "asin",  ExprOp::FuncAsin,  1 },
        { "atan",  ExprOp::FuncAtan,  1 },
        { "acot",  ExprOp::FuncAcot,  1 },
        { "cos",   ExprOp::FuncCos,   1 },
        { "cosh",  ExprOp::FuncCosh,  1 },
        { "cot",   ExprOp::FuncCot,   1 },
        { "exp",   ExprOp::FuncExp,   1 },
        { "floor", ExprOp::FuncFloor, 1 },
        { "mod",   ExprOp::FuncMod,   2 },
        { "ln",    ExprOp::FuncLn,    1 },
        { "log",   ExprOp::FuncLog10, 1 },
        { "pow",   ExprOp::FuncPow,   2 },
        { "sin",   ExprOp::FuncSin,   1 },
        { "sinh",  ExprOp::FuncSinh,  1 },
        { "sqrt",  ExprOp::FuncSqrt,  1 },
        { "tan",   ExprOp::FuncTan,   1 },
        { "tanh",  ExprOp::FuncTanh,  1 },
    }};

    [[nodiscard]] bool parse_identifier() {
        const std::size_t start = pos_;
        while (is_alpha(peek())) {
            ++pos_;
        }
        const std::string_view ident = src_.substr(start, pos_ - start);

        if (ident == "x") {
            emit(ExprOp::PushX);
            return true;
        }

        const FuncEntry* matched = nullptr;
        for (const auto& fn : kFunctions) {
            if (fn.name == ident) {
                matched = &fn;
                break;
            }
        }
        if (!matched) {
            return false;
        }

        skip_ws();
        const char open_br = peek();
        if (!is_open_bracket(open_br)) {
            return false;
        }
        const char expected_close = matching_close(open_br);
        ++pos_;

        ++depth_;
        bool ok = parse_add_sub();
        if (ok && matched->arity == 2) {
            skip_ws();
            if (peek() != ',') {
                ok = false;
            } else {
                ++pos_;
                ok = parse_add_sub();
            }
        }
        --depth_;

        if (!ok) {
            return false;
        }

        skip_ws();
        if (peek() != expected_close) {
            return false;
        }
        ++pos_;

        emit(matched->op);
        return true;
    }
};

} // namespace

// 命令 109：编译单变量函数表达式 expr，并在区间 [lower, upper] 上按精度 eps 进行 4 阶 Romberg 龙贝格数值积分。
bool integrate_expression(
    std::string_view expr,
    double upper,
    double lower,
    double eps,
    double& out) {
    out = 0.0;
    if (expr.empty()
        || !std::isfinite(upper) || !std::isfinite(lower) || !std::isfinite(eps)) {
        return false;
    }

    ExprProgram prog;
    ExprParser parser(expr);
    if (!parser.parse(prog)) {
        return false;
    }

    if (upper == lower) {
        double fv = 0.0;
        if (!prog.eval(lower, fv)) {
            return false;
        }
        out = 0.0;
        return true;
    }

    double sign = 1.0;
    double a = lower;
    double b = upper;
    if (b < a) {
        std::swap(a, b);
        sign = -1.0;
    }

    const double tol = (eps > 1.0e-14) ? eps : 1.0e-14;

    double fa = 0.0;
    double fb = 0.0;
    if (!prog.eval(a, fa) || !prog.eval(b, fb)) {
        return false;
    }

    double h = b - a;
    double t1 = 0.5 * h * (fa + fb);
    double s1 = 0.0;
    double c1 = 0.0;
    double r1 = 0.0;
    double r2 = t1;

    constexpr int kMaxLevel = 20;
    std::size_t mid_count = 1u;

    for (int k = 1; k <= kMaxLevel; ++k) {
        double sum = 0.0;
        const double half_h = 0.5 * h;
        for (std::size_t i = 0; i < mid_count; ++i) {
            const double x = a + half_h + static_cast<double>(i) * h;
            double fx = 0.0;
            if (!prog.eval(x, fx)) {
                return false;
            }
            sum += fx;
        }

        const double t2 = 0.5 * (t1 + h * sum);
        const double s2 = t2 + (t2 - t1) * (1.0 / 3.0);

        if (k == 1) {
            t1 = t2;
            s1 = s2;
            h = half_h;
            mid_count <<= 1u;
            continue;
        }

        const double c2 = s2 + (s2 - s1) * (1.0 / 15.0);
        if (k == 2) {
            t1 = t2;
            s1 = s2;
            c1 = c2;
            h = half_h;
            mid_count <<= 1u;
            continue;
        }

        r2 = c2 + (c2 - c1) * (1.0 / 63.0);
        if (k == 3) {
            t1 = t2;
            s1 = s2;
            c1 = c2;
            r1 = r2;
            h = half_h;
            mid_count <<= 1u;
            continue;
        }

        if (!std::isfinite(r2)) {
            return false;
        }

        if (std::fabs(r2 - r1) < tol) {
            out = sign * r2;
            return true;
        }

        t1 = t2;
        s1 = s2;
        c1 = c2;
        r1 = r2;
        h = half_h;
        mid_count <<= 1u;
    }

    if (!std::isfinite(r2)) {
        return false;
    }
    out = sign * r2;
    return true;
}

} // namespace edk_lib::ecalc
