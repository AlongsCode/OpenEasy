// Statement lexer, precedence pass and IR emitter from open-easy-core-2026/code_editor.
#include "ecode_compile.h"
#include <stdlib.h>
#include "epl_uint_literal.h"
#include <string.h>
#include <math.h>

typedef edk::bytes Bytes;
typedef std::vector<ECodeCompileToken> Tokens;
static void Raw(Bytes &b, const void *p, size_t n) {
    b.append(p, n);
}
static void W(Bytes &b, unsigned short n) {
    Raw(b, &n, 2);
}
static void D(Bytes &b, unsigned int n) {
    Raw(b, &n, 4);
}
static void Cat(Bytes &b, const Bytes &a) {
    b.append(a);
}
static int Fail(int &error, int code) {
    error = code;
    return 0;
}
static int Letter(unsigned int c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}
static int Digit(unsigned int c) {
    return c >= '0' && c <= '9';
}
static int Upper(int c) {
    return c >= 'a' && c <= 'z' ? c - 32 : c;
}
static int WideDigit(unsigned int c) {
    return c >= 0xA3B0 && c <= 0xA3B9;
}
static int WideLetter(unsigned int c) {
    return (c >= 0xA3C1 && c <= 0xA3DA) || (c >= 0xA3E1 && c <= 0xA3FA);
}
static int KeepPair(unsigned int c) {
    unsigned int a = c >> 8, b = c & 255;
    return (a >= 0x81 && a <= 0xA0) || a >= 0xAA || c == 0xA960 ||
           (a == 0xA4 && b >= 0xA1 && b <= 0xF3) || (a == 0xA5 && b >= 0xA1 && b <= 0xF6);
}
static int Half(unsigned int c) {
    if (c == 0xA1AB)
        return '~';
    if (c == 0xA1A1)
        return ' ';
    if (c == 0xA1EE || c == 0xA1EF)
        return '*';
    if ((c >> 8) == 0xA3 && (c & 255) > 0xA0 && (c & 255) != 255)
        return c & 127;
    return 0;
}
static unsigned int Pair(const std::string &s, size_t p) {
    return p + 1 < s.size() ? ((unsigned char)s[p] << 8) | (unsigned char)s[p + 1] : 0;
}
static int Op(unsigned int k) {
    return k >= 0x112 && k <= 0x821;
}
static const unsigned short operators[16] = {274,  275,  532,  789,  1046, 1047, 1304, 1305,
                                             1306, 1307, 1308, 1309, 1310, 1567, 1824, 2081};
static const unsigned short semanticKeys[16] = {17, 18, 33770, 33771, 19,    20, 22, 21,
                                                23, 24, 25,    26,    33769, 27, 28, 30};
static int ECodeCompileIR(const Tokens &, size_t &, const ECodeCompileEnvironment &,
                          Bytes &, int &, unsigned int *resultType = nullptr);
static int ResourceHalfWidth(unsigned int first, unsigned int second) {
    if (first == 0xA1) {
        if (second == 0xAB)
            return 126;
        if (second == 0xA1)
            return 32;
        if (second == 0xEE || second == 0xEF)
            return 42;
    } else if (first == 0xA3 && second > 0xA0 && second != 0xFF)
        return second & 127;
    return 0;
}
static int ResourceDateValue(const std::string &input, double *date) {
    std::string text;
    for (size_t i = 0; i < input.size(); ++i) {
        unsigned int a = (unsigned char)input[i];
        if (a & 128) {
            if (++i == input.size())
                break;
            unsigned int b = (unsigned char)input[i];
            int half = ResourceHalfWidth(a, b);
            if (half)
                text += (char)half;
            else {
                text += (char)a;
                text += (char)b;
            }
        } else
            text += (char)a;
    }
    const unsigned char *p = (const unsigned char *)text.c_str();
    int parts[6] = {0, 0, 0, 0, 0, 0};
    const unsigned int units[6] = {0xC4EA, 0xD4C2, 0xC8D5, 0xCAB1, 0xB7D6, 0xC3EB};
    for (int n = 0; n < 6; ++n) {
        for (int j = 0; j < (n == 0 ? 4 : 2) && *p >= '0' && *p <= '9'; ++j)
            parts[n] = parts[n] * 10 + *p++ - '0';
        if (n == 5)
            break;
        if (*p == '/' || *p == '-' || *p == ':' || *p == '.' || (n == 2 && *p == ' '))
            ++p;
        else if (*p && p[1] && ((p[0] << 8) | p[1]) == units[n])
            p += 2;
    }
    if (*p && (!p[1] || ((p[0] << 8) | p[1]) != units[5]))
        return 0;
    if (parts[0] < 100 || parts[0] > 9999 || parts[1] < 1 || parts[1] > 12 || parts[2] < 1 ||
        parts[2] > 31 || parts[3] > 23 || parts[4] > 59 || parts[5] > 59)
        return 0;
    static const int days[] = {0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int maxDay = days[parts[1]];
    if (parts[1] == 2 && ((parts[0] % 4 == 0 && parts[0] % 100 != 0) || parts[0] % 400 == 0))
        maxDay = 29;
    if (parts[2] > maxDay)
        return 0;
    /* Fixed5.9 500E50 -> 5238D7: preserve the original DATE arithmetic.
     * SystemTimeToVariantTime rounds the epoch fraction differently (1 ULP).
     * 5FFAF8 is retained as raw bits; Hex-Rays' short decimal also loses1 ULP. */
    static const int cumulative[] = {0, 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334, 365};
    static const unsigned int factorWords[] = {0xA0CE5129, 0x3EE845C8};
    int year = parts[0], month = parts[1];
    int leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    int daysValue =
        cumulative[month] + parts[2] + 365 * year + year / 400 + (year >> 2) - year / 100;
    if (month <= 2 && leap)
        --daysValue;
    daysValue -= 693959;
    double fraction =
        (double)(parts[5] + 60 * (parts[4] + 60 * parts[3])) * (*(const double *)factorWords);
    if (daysValue < 0)
        fraction = -fraction;
    *date = (double)daysValue + fraction;
    return 1;
}
static int ECodeResolveBoolean(const char *text, int *value, ECodePYToBool parser, int style,
                        int defaultPrefix) {
    if (!text)
        return 0;
    int prefix = (unsigned char)*text,
        explicitPrefix = prefix == 59 || prefix == 58 || prefix == 39;
    if (explicitPrefix)
        ++text;
    else
        prefix = defaultPrefix;
    if (prefix == 59 || prefix == 58) {
        if (parser && parser(prefix, text, value, style) == 1)
            return 1;
        if (explicitPrefix)
            return 0;
    }
    if (!_stricmp(text, "True") || !strcmp(text, "\xD5\xE6")) {
        *value = 1;
        return 1;
    }
    if (!_stricmp(text, "False") || !strcmp(text, "\xBC\xD9")) {
        *value = 0;
        return 1;
    }
    return 0;
}
static int Normalize(const char *source, std::string &result, std::string &comment, int &error) {
    // 500180 trims ASCII/full-width spaces at GBK character boundaries only.
    std::string input = source;
    size_t begin = 0, lastSpace = input.size();
    while (begin < input.size()) {
        if (input[begin] == ' ')
            ++begin;
        else if (Pair(input, begin) == 0xA1A1)
            begin += 2;
        else
            break;
    }
    for (size_t at = begin; at < input.size();) {
        unsigned int a = (unsigned char)input[at];
        size_t width = (a & 128) && at + 1 < input.size() ? 2 : 1;
        if (a == ' ' || Pair(input, at) == 0xA1A1) {
            if (lastSpace == input.size())
                lastSpace = at;
        } else
            lastSpace = input.size();
        at += width;
    }
    input = input.substr(begin, lastSpace - begin);
    std::string s;
    const unsigned char *p = (const unsigned char *)input.c_str();
    int quote = 0;
    while (*p) {
        unsigned int a = *p++, b = 0, c = 0;
        if (a & 128) {
            b = *p++;
            if (!b)
                break;
            c = (a << 8) | b;
        }
        if (a == '"' || c == 0xA1B0 || c == 0xA1B1) {
            s += '"';
            quote = !quote;
        } else if (c) {
            if (quote || KeepPair(c)) {
                s += (char)a;
                s += (char)b;
            } else if (c == 0xA1AE || c == 0xA1AF) {
                while (*p == 32)
                    ++p;
                comment = (const char *)p;
                break;
            } else if (c == 0xA1A1)
                s += ' ';
            else if (c == 0xA1A3)
                s += '.';
            else if (c == 0xA1C1)
                s += '*';
            else if (c == 0xA1C2)
                s += '/';
            else if (c == 0xA1D9)
                s += "<>";
            else if (c == 0xA1DC)
                s += "<=";
            else if (c == 0xA1DD)
                s += ">=";
            else if (c == 0xA1D6)
                s += "?=";
            else {
                int h = (c != 0xA3DF && !WideDigit(c) && !WideLetter(c)) ? Half(c) : 0;
                if (h)
                    s += (char)h;
                else {
                    s += (char)a;
                    s += (char)b;
                }
            }
        } else if (!quote && a == 39) {
            while (*p == 32)
                ++p;
            comment = (const char *)p;
            break;
        } else
            s += (char)(a < 32 ? 32 : a);
    }
    if (quote)
        return Fail(error, 5);
    result = "";
    int space = 0;
    for (size_t i = 0; i < s.size();) {
        unsigned int a = (unsigned char)s[i++], b = i < s.size() ? (unsigned char)s[i] : 0, c = 0;
        size_t old = result.size();
        if (a & 128) {
            c = (a << 8) | b;
            ++i;
        }
        if (a == '"')
            quote = !quote;
        else if (!quote) {
            if (c) {
                if (space && i < s.size() && s[i] == ' ') {
                    if (c == 0xC7D2)
                        result += "&&";
                    else if (c == 0xBBF2)
                        result += "||";
                }
            } else if (a == '-' && !result.empty() &&
                       (result[result.size() - 1] == '+' || result[result.size() - 1] == '-')) {
                result[result.size() - 1] = result[result.size() - 1] == '+' ? '-' : '+';
                old = result.size() + 1;
            } else if (a == '!' && b == '=') {
                result += "<>";
                ++i;
            } else if (a == '=' && b == '=') {
                result += '=';
                ++i;
            } else if (space && Upper(a) == 'O' && Upper(b) == 'R' && i + 1 < s.size() &&
                       s[i + 1] == ' ') {
                result += "||";
                ++i;
            } else if (space && i + 2 < s.size() && s[i + 2] == ' ') {
                int x = Upper(a), y = Upper(b), z = Upper((unsigned char)s[i + 1]);
                if (x == 'M' && y == 'O' && z == 'D') {
                    result += '%';
                    i += 2;
                } else if ((x == 'A' && y == 'N' && z == 'D') ||
                           (x == 'Q' && (y == 'I' || y == 'U') && z == 'E')) {
                    result += "&&";
                    i += 2;
                } else if (x == 'H' && y == 'U' && z == 'O') {
                    result += "||";
                    i += 2;
                }
            }
        }
        if (old == result.size()) {
            if (c) {
                result += (char)a;
                result += (char)b;
            } else if (quote || a != 32)
                result += (char)a;
        }
        space = !quote && a == 32;
    }
    return 1;
}
int ECodeCompileLex(const char *source, int statement, const ECodeCompileEnvironment &env,
                    Tokens &tokens, std::string &comment, int &error) {
    tokens.clear();
    comment = "";
    error = 0;
    std::string s;
    if (!Normalize(source, s, comment, error))
        return 0;
    // 归档反编译出的 JSON 对象总是用带引号的键。把键值对交回原表达式解析器，
    // 保留嵌套调用和原有字面量的顺序，普通的 {1,2} 数组仍走原语法。
    if (s.find('{') != std::string::npos && s.find(':') != std::string::npos) {
        std::vector<bool> objects;
        std::string lowered;
        const auto afterQuote = [&](size_t pos) {
            while (++pos < s.size()) {
                if (s[pos] == '"') return pos + 1;
                if (static_cast<unsigned char>(s[pos]) & 128) ++pos;
            }
            return s.size();
        };
        for (size_t i = 0; i < s.size();) {
            const char ch = s[i++];
            if (static_cast<unsigned char>(ch) & 128) {
                if (i >= s.size()) return Fail(error, 14);
                lowered += ch;
                lowered += s[i++];
            } else if (ch == '"') {
                const auto end = afterQuote(i - 1);
                lowered.append(s, i - 1, end - (i - 1));
                i = end;
                if (!objects.empty() && objects.back() && i < s.size() && s[i] == ':') {
                    lowered += ',';
                    ++i;
                }
            } else if (ch == '{') {
                const auto first = i < s.size() && s[i] == '"' ? afterQuote(i) : s.size();
                objects.push_back(first < s.size() && s[first] == ':');
                lowered += objects.back() ? "__easy_json_object(" : "{";
            } else if (ch == '}' && !objects.empty()) {
                lowered += objects.back() ? ')' : '}';
                objects.pop_back();
            } else {
                lowered += ch;
            }
        }
        s.swap(lowered);
    }
    size_t p = 0;
    int expecting = 1, arrays = 0, parens = 0, indices = 0, assignment = statement;
    std::vector<int> parenStack, indexStack;
    while (p < s.size()) {
        unsigned short prev = tokens.empty() ? 0 : tokens.back().kind, k = 0;
        std::string text;
        int negative = 0;
        unsigned int a = (unsigned char)s[p++], b = p < s.size() ? (unsigned char)s[p] : 0, c = 0;
        if (expecting) {
            if (a == '-') {
                negative = 1;
                text += '-';
                if (p == s.size())
                    return Fail(error, 6);
                a = (unsigned char)s[p++];
                b = p < s.size() ? (unsigned char)s[p] : 0;
            }
            if (a & 128) {
                if (!b)
                    return Fail(error, 14);
                c = (a << 8) | b;
                ++p;
            }
            if (a == '(') {
                if (arrays)
                    return Fail(error, 42);
                if (prev && prev != 10 && prev != 12 && prev != 16 && !Op(prev))
                    return Fail(error, 7);
                if (!indexStack.empty())
                    ++indexStack.back();
                parenStack.push_back(0);
                ++parens;
                k = 10;
            } else if (a == ')') {
                if (arrays)
                    return Fail(error, 42);
                if (negative)
                    return Fail(error, 6);
                if (prev != 10 && prev != 16)
                    return Fail(error, 8);
                if (parenStack.empty())
                    return Fail(error, 9);
                if (parenStack.back())
                    return Fail(error, 10);
                parenStack.pop_back();
                if (!indexStack.empty())
                    --indexStack.back();
                --parens;
                k = 11;
                expecting = 0;
            } else if (a == ',') {
                if (negative)
                    return Fail(error, 6);
                if (prev != 10 && prev != 16)
                    return Fail(error, 11);
                k = 16;
            } else if (a == '?' && b == '?') {
                if (arrays)
                    return Fail(error, 42);
                k = 1;
                expecting = 0;
                ++p;
            } else if ((!c && (Digit(a) || a == '.')) || WideDigit(c) || c == 0xA3AE) {
                k = 2;
                expecting = 0;
                text += (char)(c ? (b & 127) : a);
                int exponent = 0;
                while (p < s.size()) {
                    a = (unsigned char)s[p];
                    c = (a & 128) ? Pair(s, p) : 0;
                    if (c) {
                        if (exponent && (c == 0xA3AD || c == 0xA3AB))
                            exponent = 0;
                        else {
                            exponent = 0;
                            if (c == 0xA3E4 || c == 0xA3C4 || c == 0xA3E5 || c == 0xA3C5)
                                exponent = 1;
                            else if (c != 0xA3AE && !WideDigit(c))
                                break;
                        }
                        text += (char)Half(c);
                        p += 2;
                    } else {
                        if (exponent && (a == '-' || a == '+'))
                            exponent = 0;
                        else {
                            exponent = 0;
                            if (Upper(a) == 'D' || Upper(a) == 'E')
                                exponent = 1;
                            else if (a != '.' && !Digit(a))
                                break;
                        }
                        text += (char)a;
                        ++p;
                    }
                }
            } else if (a == '{') {
                if (negative)
                    return Fail(error, 6);
                k = 14;
                ++arrays;
            } else if (a == '}') {
                if (!arrays)
                    return Fail(error, 14);
                k = 15;
                --arrays;
                expecting = 0;
            } else if (a == '[' || a == '"') {
                if (negative)
                    return Fail(error, 6);
                k = a == '[' ? 3 : 5;
                int end = a == '[' ? ']' : '"', closed = 0;
                expecting = 0;
                while (p < s.size()) {
                    a = (unsigned char)s[p++];
                    if (a & 128) {
                        if (p == s.size())
                            return Fail(error, k == 3 ? 12 : 5);
                        text += (char)a;
                        text += s[p++];
                    } else if (a == (unsigned int)end) {
                        closed = 1;
                        break;
                    } else
                        text += (char)a;
                }
                if (!closed)
                    return Fail(error, k == 3 ? 12 : 5);
            } else {
                k = 9;
                expecting = 0;
                if (a == '#' || a == '&') {
                    if (negative && a != '#')
                        return Fail(error, 6);
                    k = a == '#' ? 6 : 4;
                    if (p == s.size())
                        return Fail(error, 14);
                    a = (unsigned char)s[p++];
                    c = 0;
                    if (a & 128) {
                        c = Pair(s, p - 1);
                        if (!c)
                            return Fail(error, 14);
                        b = (unsigned char)s[p++];
                    }
                }
                if (c) {
                    if (c != 0xA3DF && !WideLetter(c) && !KeepPair(c))
                        return Fail(error, 14);
                    text += (char)a;
                    text += (char)b;
                } else {
                    if (a != '_' && !Letter(a))
                        return Fail(error, 14);
                    text += (char)a;
                }
                while (p < s.size()) {
                    a = (unsigned char)s[p];
                    c = (a & 128) ? Pair(s, p) : 0;
                    if (c) {
                        if (!WideDigit(c) && !WideLetter(c) && !KeepPair(c))
                            break;
                        text += s[p++];
                        text += s[p++];
                    } else {
                        if (k == 9 && a == ':' && p + 2 < s.size() && s[p + 1] == ':') {
                            text += "::";
                            p += 2;
                            continue;
                        }
                        if (a != '_' && !Digit(a) && !Letter(a) && !(k == 6 && a == '.'))
                            break;
                        text += (char)a;
                        ++p;
                    }
                }
                if (k == 9 && p < s.size() && (s[p] == '@' || s[p] == '#' || s[p] == '!'))
                    text += s[p++];
            }
            if (k == 9) {
                int value = 0;
                if (ECodeResolveBoolean(text.c_str(), &value, env.booleanParser, env.booleanStyle,
                                        env.defaultPrefix) == 1) {
                    k = value == 1 ? 7 : 8;
                    text = "";
                    if (negative)
                        return Fail(error, 6);
                } else if (arrays)
                    return Fail(error, 42);
            }
        } else {
            if (a & 128)
                return Fail(error, 14);
            if (a == '}') {
                if (!arrays)
                    return Fail(error, 14);
                --arrays;
                k = 15;
            } else if (a == '[') {
                if (arrays)
                    return Fail(error, 42);
                expecting = 1;
                if (prev != 13 && prev != 9)
                    return Fail(error, 15);
                if (!parenStack.empty())
                    ++parenStack.back();
                indexStack.push_back(0);
                ++indices;
                k = 12;
            } else if (a == ']') {
                if (arrays)
                    return Fail(error, 42);
                if (prev != 9 && prev != 11 && prev != 2 && prev != 13)
                    return Fail(error, 16);
                if (indexStack.empty())
                    return Fail(error, 18);
                if (indexStack.back())
                    return Fail(error, 17);
                indexStack.pop_back();
                if (!parenStack.empty())
                    --parenStack.back();
                --indices;
                k = 13;
            } else if (a == ',') {
                expecting = 1;
                if (Op(prev))
                    return Fail(error, 11);
                k = 16;
            } else if (a == '.') {
                if (arrays)
                    return Fail(error, 42);
                expecting = 1;
                if (prev != 9 && prev != 13 && prev != 6 && prev != 11)
                    return Fail(error, 19);
                k = 17;
            } else if (a == '(') {
                if (arrays)
                    return Fail(error, 42);
                expecting = 1;
                if (prev != 9)
                    return Fail(error, 7);
                if (!indexStack.empty())
                    ++indexStack.back();
                parenStack.push_back(0);
                ++parens;
                k = 10;
            } else if (a == ')') {
                if (arrays)
                    return Fail(error, 42);
                if (Op(prev))
                    return Fail(error, 8);
                if (parenStack.empty())
                    return Fail(error, 9);
                if (parenStack.back())
                    return Fail(error, 10);
                parenStack.pop_back();
                if (!indexStack.empty())
                    --indexStack.back();
                --parens;
                k = 11;
            } else {
                if (arrays)
                    return Fail(error, 42);
                expecting = 1;
                if (a == '=') {
                    k = parens <= 0 && assignment ? 2081 : 1305;
                    if (parens <= 0)
                        assignment = 0;
                    if (k == 2081 && ((prev != 9 && prev != 13) || indices > 0))
                        return Fail(error, 20);
                } else if (a == '*')
                    k = 274;
                else if (a == '/')
                    k = 275;
                else if (a == '\\')
                    k = 532;
                else if (a == '%')
                    k = 789;
                else if (a == '+')
                    k = 1046;
                else if (a == '-')
                    k = 1047;
                else if (a == '<' && b == '>') {
                    k = 1304;
                    ++p;
                } else if (a == '<' && b == '=') {
                    k = 1308;
                    ++p;
                } else if (a == '>' && b == '=') {
                    k = 1309;
                    ++p;
                } else if (a == '<')
                    k = 1306;
                else if (a == '>')
                    k = 1307;
                else if (a == '?' && b == '=') {
                    k = 1310;
                    ++p;
                } else if (a == '&' && b == '&') {
                    k = 1567;
                    ++p;
                } else if (a == '|' && b == '|') {
                    k = 1824;
                    ++p;
                } else
                    return Fail(error, 14);
            }
        }
        tokens.push_back(ECodeCompileToken(k, text));
    }
    if (arrays)
        return Fail(error, 40);
    if (parens)
        return Fail(error, 9);
    if (indices)
        return Fail(error, 18);
    if (statement && !tokens.empty() && tokens[0].kind == 9) {
        size_t n = 1;
        for (; n < tokens.size(); ++n) {
            if (tokens[n].kind == 12) {
                int depth = 0;
                for (++n; n < tokens.size(); ++n) {
                    if (tokens[n].kind == 12)
                        ++depth;
                    else if (tokens[n].kind == 13) {
                        if (!depth)
                            break;
                        --depth;
                    }
                }
            } else if (tokens[n].kind != 17 && tokens[n].kind != 9)
                break;
        }
        if (n == tokens.size()) {
            tokens.push_back(ECodeCompileToken(10));
            tokens.push_back(ECodeCompileToken(11));
        }
    }
    return 1;
}
/* 4DBBxx..4DDxxx: add parentheses for each precedence group, preserving the
 * original left-to-right pass and whole member/index/call operands. */
int ECodeCompilePrecedence(Tokens &t, int &error) {
    for (int group = 1; group <= 8; ++group) {
        for (int m = 0; m < (int)t.size(); ++m) {
            unsigned int op = t[m].kind;
            if (!Op(op) || (op >> 8) != (unsigned int)group)
                continue;
            int left = m - 1;
            if (left < 0)
                return Fail(error, 21);
            unsigned int previous = t[left].kind;
            if (!(previous >= 1 && previous <= 9) && previous != 13 && previous != 11 &&
                previous != 15)
                return Fail(error, 22);
            if (previous > 8) {
                int pa = 0, ix = 0, ar = 0;
                for (; left >= 0; --left) {
                    unsigned int k = t[left].kind;
                    if (k == 10) {
                        --pa;
                        if (previous == 11 && !pa && !ix && !ar &&
                            (left == 0 || t[left - 1].kind != 9))
                            break;
                    } else if (k == 11)
                        ++pa;
                    else if (k == 12)
                        --ix;
                    else if (k == 13)
                        ++ix;
                    else if (k == 14) {
                        --ar;
                        if (previous == 15 && !pa && !ar && !ix)
                            break;
                    } else if (k == 15)
                        ++ar;
                    else if (k == 9 && !pa && !ix && !ar && (left == 0 || t[left - 1].kind != 17))
                        break;
                }
                if (left < 0)
                    return Fail(error, 22);
            }
            int right = m + 1;
            if (right >= (int)t.size())
                return Fail(error, 24);
            unsigned int next = t[right].kind;
            if (!(next >= 1 && next <= 9) && next != 14 && next != 10)
                return Fail(error, 23);
            if (next > 8) {
                int pa = 0, ix = 0, ar = 0;
                for (; right < (int)t.size(); ++right) {
                    unsigned int k = t[right].kind;
                    int last = right >= (int)t.size() - 1;
                    unsigned int after = last ? 0 : t[right + 1].kind;
                    if (k == 15) {
                        if (!--ar && !pa && !ix)
                            break;
                    } else if (k == 14)
                        ++ar;
                    else if (k == 11) {
                        if (!--pa && !ix && !ar && (last || after != 17))
                            break;
                    } else if (k == 10)
                        ++pa;
                    else if (k == 13) {
                        --ix;
                        if (!pa && !ix && !ar && (last || (after != 17 && after != 12)))
                            break;
                    } else if (k == 12)
                        ++ix;
                    else if (k == 9 && next == 9 && !pa && !ix && !ar &&
                             (last || (after != 17 && after != 10 && after != 12)))
                        break;
                }
                if (right >= (int)t.size())
                    return Fail(error, 23);
            }
            t.insert(t.begin() + right + 1, ECodeCompileToken(11));
            t.insert(t.begin() + left, ECodeCompileToken(10));
            ++m;
        }
    }
    int changed = 1;
    while (changed) {
        changed = 0;
        for (size_t n = 1; n < t.size(); ++n) {
            if (t[n].kind != 10 || !t[n].text.empty() || t[n - 1].kind != 10)
                continue;
            int depth = 0;
            for (size_t m = n + 1; m < t.size(); ++m) {
                if (t[m].kind == 10)
                    ++depth;
                else if (t[m].kind == 11) {
                    if (!depth) {
                        if (m + 1 < t.size() && t[m + 1].kind == 11) {
                            t.erase(t.begin() + m);
                            t.erase(t.begin() + n);
                            changed = 1;
                        }
                        break;
                    }
                    --depth;
                }
            }
            if (changed)
                break;
        }
    }
    return 1;
}
static void CallHeader(Bytes &out, const ECodeCompileCall &call) {
    out.push_back(0x21);
    D(out, call.command);
    W(out, call.library);
    W(out, call.flags);
    D(out, 0);
    D(out, 0);
    out.push_back(0x36);
}
static void Default(Bytes &out, const ECodeCompileCall &call, int n) {
    if (n < (int)call.defaults.size() && !call.defaults[n].empty())
        Cat(out, call.defaults[n]);
    else
        out.push_back(0x16);
}
static int Find(const ECodeCompileEnvironment &env, const char *name, int key,
                ECodeCompileCall &call, int &error) {
    int found = env.findCall ? env.findCall(env.context, name, key, call) : 0;
    if (found == 1)
        return 1;
    if (found == -1)
        return Fail(error, 0);
    if (env.errorArguments) {
        env.errorArguments->clear();
        env.errorArguments->push_back(name);
    }
    return Fail(error, key ? 60 : 37);
}
static int EmitArguments(const Tokens &t, size_t &p, const ECodeCompileEnvironment &env,
                         const ECodeCompileCall &call, const Bytes &target, Bytes &out,
                         int &error) {
    CallHeader(out, call);
    if (!target.empty()) {
        if (target[0] != 0x1D)
            return Fail(error, 33);
        out.resize(out.size() - 1);
        out.insert(out.end(), target.begin() + 1, target.end());
    }
    p += 2;
    int count = 0;
    for (;;) {
        Bytes arg;
        if (!ECodeCompileIR(t, p, env, arg, error))
            return 0;
        if (p >= t.size() || (t[p].kind != 11 && t[p].kind != 16))
            return Fail(error, 38);
        if (!arg.empty()) {
            Cat(out, arg);
            ++count;
        }
        if (t[p].kind == 11) {
            if (count > 0 && arg.empty())
                Default(out, call, count++);
            ++p;
            break;
        }
        if (arg.empty())
            Default(out, call, count++);
        ++p;
    }
    if (call.argumentCount >= 0) {
        if (!(call.state & 0x20) && count > call.argumentCount)
            return Fail(error, 39);
        while (count < call.argumentCount)
            Default(out, call, count++);
    }
    out.push_back(1);
    return 1;
}
static int Atom(const Tokens &t, size_t &p, const ECodeCompileEnvironment &env, Bytes &out,
                int &error, unsigned int *resultType = 0) {
    if (p >= t.size())
        return Fail(error, 14);
    ECodeCompileToken tok = t[p];
    unsigned int k = tok.kind;
    if (k == 1) {
        if (tok.text.empty())
            out.push_back(0x16);
        else {
            ECodeCompileCall c;
            if (!Find(env, "", 16, c, error))
                return 0;
            CallHeader(out, c);
            out.push_back(0x16);
            out.push_back(1);
        }
        ++p;
        return 1;
    }
    if (k >= 2 && k <= 8) {
        if (k == 2) {
            std::uint64_t integer = 0;
            if (EplParseWideUnsignedLiteral(tok.text, integer)) {
                out.push_back(0x24);
                Raw(out, &integer, sizeof(integer));
            } else {
                double n = atof(tok.text.c_str());
                out.push_back(0x17);
                Raw(out, &n, 8);
            }
        } else if (k == 3) {
            double date;
            if (!ResourceDateValue(tok.text, &date))
                return Fail(error, 26);
            out.push_back(0x19);
            Raw(out, &date, sizeof(date));
        } else if (k == 5) {
            out.push_back(0x1A);
            D(out, tok.text.size() + 1);
            Raw(out, tok.text.c_str(), tok.text.size() + 1);
        } else if (k == 7 || k == 8) {
            out.push_back(0x18);
            W(out, k == 7 ? 0xFFFF : 0);
        } else if (k == 6 && !tok.text.empty() && tok.text[0] == '-') {
            Bytes value;
            int resolved = env.resolve ? env.resolve(env.context, k, tok.text.c_str() + 1, value) : 0;
            if (resolved != 1)
                return Fail(error, resolved == -1 ? 0 : resolved < -1 ? -resolved : 55);
            ECodeCompileCall c;
            if (!Find(env, "", 16, c, error))
                return 0;
            CallHeader(out, c);
            Cat(out, value);
            out.push_back(1);
        } else {
            int resolved = env.resolve ? env.resolve(env.context, k, tok.text.c_str(), out) : 0;
            if (resolved != 1)
                return Fail(error, resolved == -1  ? 0
                                   : resolved < -1 ? -resolved
                                   : k == 4        ? 27
                                                   : 55);
        }
        ++p;
        return 1;
    }
    if (k == 14) {
        out.push_back(0x1F);
        ++p;
        int previous = 14, family = 0;
        for (; p < t.size();) {
            k = t[p].kind;
            if (k >= 2 && k <= 8) {
                if (previous != 14 && previous != 16)
                    return Fail(error, 42);
                if (k != 6) {
                    int boolean = k == 7 || k == 8;
                    if (family && family != (boolean ? 2 : 1))
                        return Fail(error, 51);
                    family = boolean ? 2 : 1;
                }
                if (!Atom(t, p, env, out, error))
                    return 0;
                previous = k;
            } else if (k == 16) {
                if (previous == 14 || previous == 16)
                    return Fail(error, 50);
                previous = 16;
                ++p;
            } else if (k == 15) {
                if (previous == 16)
                    return Fail(error, 50);
                out.push_back(0x20);
                ++p;
                return 1;
            } else
                return Fail(error, k == 1 ? 50 : 42);
        }
        return Fail(error, 42);
    }
    if ((k == 9 || k == 10) && !tok.text.empty() && tok.text[0] == '-') {
        Tokens positive = t;
        positive[p].text = tok.text.substr(1);
        Bytes value;
        if (!Atom(positive, p, env, value, error))
            return 0;
        ECodeCompileCall c;
        if (!Find(env, "", 16, c, error))
            return 0;
        CallHeader(out, c);
        Cat(out, value);
        out.push_back(1);
        return 1;
    }
    unsigned int valueType = 0;
    Bytes value;
    int implicitOwner = 0;
    if (k == 10) {
        ++p;
        if (!ECodeCompileIR(t, p, env, value, error, &valueType))
            return 0;
        if (p >= t.size() || t[p].kind != 11)
            return Fail(error, 29);
        ++p;
        Cat(out, value);
        if (resultType)
            *resultType = valueType;
        return 1;
    } else {
        if (k != 9)
            return Fail(error, 14);
        if (p + 1 < t.size() && t[p + 1].kind == 10) {
            ECodeCompileCall call;
            if (!Find(env, tok.text.c_str(), 0, call, error))
                return 0;
            if (!EmitArguments(t, p, env, call, Bytes(), value, error))
                return 0;
            valueType = call.resultType;
        } else {
            ECodeCompileReference reference;
            if (env.findReference) {
                int resolved = env.findReference(env.context, tok.text.c_str(), reference);
                if (!resolved && env.declareReference) {
                    size_t next = p + 1;
                    int array = next < t.size() && t[next].kind == 12, depth = 0;
                    for (; next < t.size(); ++next) {
                        if (t[next].kind == 12)
                            ++depth;
                        else if (t[next].kind == 13)
                            --depth;
                        else if (!depth)
                            break;
                    }
                    if (next >= t.size() || t[next].kind != 17)
                        resolved =
                            env.declareReference(env.context, tok.text.c_str(), array, reference);
                    if (resolved == 1) {
                        reference.operand.push_back(0x1D);
                        reference.operand.push_back(0x38);
                        D(reference.operand, reference.id);
                        reference.operand.push_back(0x37);
                    }
                }
                if (resolved == -1)
                    return Fail(error, 0);
                if (resolved != 1) {
                    if (env.errorArguments) {
                        env.errorArguments->clear();
                        env.errorArguments->push_back(tok.text);
                    }
                    return Fail(error, 30);
                }
                value = reference.operand;
                valueType = reference.type;
                implicitOwner = reference.ownerOnly;
            } else if (!env.resolve || !env.resolve(env.context, 9, tok.text.c_str(), value))
                return Fail(error, 30);
            if (!implicitOwner && (value.empty() || value.back() != 0x37))
                return Fail(error, 30);
            ++p;
        }
    }
    for (;;) {
        if (p < t.size() && t[p].kind == 12) {
            const bool isJson = (valueType == 0x00010034u);
            if (isJson && !value.empty() && value[0] == 0x21) {
                Bytes temporary;
                temporary.push_back(0x1D);
                temporary.push_back(0x38);
                D(temporary, 0x0500FFFE);
                temporary.push_back(0x3A);
                Cat(temporary, value);
                temporary.push_back(0x37);
                value.swap(temporary);
            }
            if (value.empty() || value[0] != 0x1D || value.back() != 0x37)
                return Fail(error, 31);
            value.resize(value.size() - 1);
            ++p;
            Bytes ix;
            if (!ECodeCompileIR(t, p, env, ix, error))
                return 0;
            if (ix.empty() || p >= t.size() || t[p].kind != 13)
                return Fail(error, 31);
            ++p;
            value.push_back(0x3A);
            if (ix[0] == 0x17 && ix.size() == 9) {
                double number;
                memcpy(&number, &ix[1], 8);
                if (number < -2147483648.0 || number > 2147483647.0 || floor(number) != number)
                    return Fail(error, 32);
                if (number == 0 || (!isJson && number < 0))
                    return Fail(error, 43);
                if (number > 0) {
                    value.push_back(0x3B);
                    D(value, (int)number);
                } else {
                    Cat(value, ix);
                }
            } else if (ix[0] == 0x1D)
                value.insert(value.end(), ix.begin() + 1, ix.end());
            else if (ix[0] == 0x21)
                Cat(value, ix);
            else if (isJson && (ix[0] == 0x1A || ix[0] == 0x24 || ix[0] == 0x1B || ix[0] == 0x1C))
                Cat(value, ix);
            else
                return Fail(error, 31);
            value.push_back(0x37);
            continue;
        }
        if (p >= t.size() || t[p].kind != 17)
            break;
        if (!valueType || p + 1 >= t.size() || t[p + 1].kind != 9)
            return Fail(error, 33);
        p += 1;
        std::string name = t[p].text;
        if (!value.empty() && value[0] == 0x21) {
            Bytes temporary;
            temporary.push_back(0x1D);
            temporary.push_back(0x38);
            D(temporary, 0x0500FFFE);
            temporary.push_back(0x3A);
            Cat(temporary, value);
            temporary.push_back(0x37);
            value.swap(temporary);
        }
        if (p + 1 < t.size() && t[p + 1].kind == 10) {
            ECodeCompileCall call;
            if (implicitOwner) {
                int found = env.findCall
                                ? env.findCall(env.context, name.c_str(), -(int)valueType, call)
                                : 0;
                if (found != 1)
                    return Fail(error, found == -1 ? 0 : 37);
                call.flags |= 0x10;
            } else {
                int found = env.findMemberCall
                                ? env.findMemberCall(env.context, valueType, name.c_str(), call)
                                : 0;
                if (found != 1)
                    return Fail(error, found == -1 ? 0 : 36);
            }
            Bytes next;
            if (!EmitArguments(t, p, env, call, implicitOwner ? Bytes() : value, next, error))
                return 0;
            value.swap(next);
            valueType = call.resultType;
            implicitOwner = 0;
        } else {
            if (implicitOwner || value.empty() || value[0] != 0x1D || value.back() != 0x37)
                return Fail(error, 33);
            ECodeCompileReference member;
            int found =
                env.findMember ? env.findMember(env.context, valueType, name.c_str(), member) : 0;
            if (found != 1)
                return Fail(error, found == -1 ? 0 : 34);
            value.resize(value.size() - 1);
            value.push_back(0x39);
            D(value, member.id);
            D(value, member.encodedOwnerType ? member.encodedOwnerType : valueType);
            value.push_back(0x37);
            valueType = member.type;
            ++p;
        }
    }
    if (implicitOwner)
        return Fail(error, 35);
    if (resultType)
        *resultType = valueType;
    Cat(out, value);
    return 1;
}

static int ECodeCompileIR(const Tokens &t, size_t &p, const ECodeCompileEnvironment &env, Bytes &out,
                   int &error, unsigned int *resultType) {
    if (p >= t.size() || t[p].kind == 11 || t[p].kind == 13 || t[p].kind == 16)
        return 1;
    unsigned int type = 0;
    Bytes left;
    if (!Atom(t, p, env, left, error, &type))
        return 0;
    if (resultType)
        *resultType = type;
    if (p >= t.size() || t[p].kind == 11 || t[p].kind == 13 || t[p].kind == 16) {
        Cat(out, left);
        return 1;
    }
    unsigned int op = t[p].kind;
    int i;
    for (i = 0; i < 16 && operators[i] != op; ++i) {
    }
    if (i == 16)
        return Fail(error, 14);
    ECodeCompileCall call;
    if (!Find(env, "", semanticKeys[i], call, error))
        return 0;
    Bytes header;
    CallHeader(header, call);
    int flatten = (call.state & 0x20) && left.size() >= header.size() &&
                  !memcmp(&left[0], &header[0], header.size());
    ++p;
    if (p >= t.size())
        return Fail(error, 24);
    Bytes right;
    if (!Atom(t, p, env, right, error))
        return 0;
    if (resultType)
        *resultType = call.resultType;
    if (!flatten)
        Cat(out, header);
    else
        left.resize(left.size() - 1);
    Cat(out, left);
    Cat(out, right);
    out.push_back(1);
    return 1;
}
int ECodeCompileStatement(const char *source, unsigned short flags,
                          const ECodeCompileEnvironment &env, Bytes &out, int &error,
                          const std::vector<std::string> *sourceLiterals, const std::string *sourceComment) {
    Tokens tokens;
    std::string comment;
    Bytes compiled;
    if (!ECodeCompileLex(source, 1, env, tokens, comment, error))
        return 0;
    if (sourceLiterals) {
        size_t index = 0;
        for (auto &token : tokens) {
            if (token.kind != 5) continue;
            if (index >= sourceLiterals->size()) return Fail(error, 5);
            token.text = (*sourceLiterals)[index++];
        }
        if (index != sourceLiterals->size()) return Fail(error, 5);
    }
    if (sourceComment) comment = *sourceComment;

    // Classic E-language chained assignment formatted as `a ＝ b ＝ ... ＝ rhs`
    // lowers to core `连续赋值` (syntaxKey = 31: arg0 = rhs, arg1.. = targets).
    bool compiledChainedAssign = false;
    {
        std::vector<size_t> assignOps;
        int pDepth = 0, bDepth = 0, cDepth = 0;
        for (size_t i = 0; i < tokens.size(); ++i) {
            const unsigned short tk = tokens[i].kind;
            if (tk == 10) ++pDepth;
            else if (tk == 11) --pDepth;
            else if (tk == 12) ++bDepth;
            else if (tk == 13) --bDepth;
            else if (tk == 14) ++cDepth;
            else if (tk == 15) --cDepth;
            else if (pDepth == 0 && bDepth == 0 && cDepth == 0 && (tk == 2081 || tk == 1305)) {
                assignOps.push_back(i);
            }
        }
        auto isLvalueSlice = [&](size_t begin, size_t end) -> bool {
            if (begin >= end || tokens[begin].kind != 9) return false;
            int bd = 0;
            for (size_t i = begin; i < end; ++i) {
                const unsigned short tk = tokens[i].kind;
                if (tk == 12) { ++bd; continue; }
                if (tk == 13) { if (bd <= 0) return false; --bd; continue; }
                if (bd > 0) continue;
                if (tk != 9 && tk != 17) return false;
            }
            return bd == 0 && tokens[end - 1].kind != 17;
        };
        if (assignOps.size() >= 2 && tokens[assignOps[0]].kind == 2081) {
            std::vector<Bytes> targets;
            targets.reserve(assignOps.size());
            unsigned int firstTargetType = 0;
            int probeErr = 0;
            size_t curStart = 0;
            size_t rhsStart = 0;
            for (size_t k = 0; k < assignOps.size(); ++k) {
                if (!isLvalueSlice(curStart, assignOps[k])) break;
                Tokens slice(tokens.begin() + curStart, tokens.begin() + assignOps[k]);
                size_t sc = 0;
                Bytes tb;
                unsigned int ttype = 0;
                if (!Atom(slice, sc, env, tb, probeErr, &ttype) || sc != slice.size() ||
                    tb.empty() || tb[0] != 0x1D || tb.back() != 0x37) {
                    break;
                }
                if (k == 0) {
                    firstTargetType = ttype;
                } else if (firstTargetType == 0x80000002u && ttype != 0x80000002u) {
                    // e.g. `a.加粗 ＝ b.加粗 ＝ 文本数组[3] ＝ "真"`:
                    // the non-bool lvalue starts the RHS comparison expression, not another target.
                    break;
                }
                targets.push_back(std::move(tb));
                rhsStart = assignOps[k] + 1;
                curStart = rhsStart;
            }
            // Preserve `boolVar ＝ a ＝ b` as boolean comparison assignment when there are only 2 `=` ops
            // and the leftmost target is 逻辑型 (0x80000002).
            const bool isBoolCompare = (assignOps.size() == 2 && firstTargetType == 0x80000002u);
            if (targets.size() >= 2 && rhsStart < tokens.size() && !isBoolCompare) {
                Tokens rhsTokens(tokens.begin() + rhsStart, tokens.end());
                if (!ECodeCompilePrecedence(rhsTokens, error))
                    return 0;
                size_t rc = 0;
                Bytes rhsBytes;
                if (!ECodeCompileIR(rhsTokens, rc, env, rhsBytes, error))
                    return 0;
                if (rc != rhsTokens.size()) return Fail(error, 14);
                ECodeCompileCall chainCall;
                if (!Find(env, "", 31, chainCall, error))
                    return 0;
                CallHeader(compiled, chainCall);
                Cat(compiled, rhsBytes);
                for (const auto &tb : targets) Cat(compiled, tb);
                compiled.push_back(1);
                compiledChainedAssign = true;
            }
        }
    }

    if (!compiledChainedAssign) {
        if (!ECodeCompilePrecedence(tokens, error))
            return 0;
        size_t cursor = 0;
        if (!ECodeCompileIR(tokens, cursor, env, compiled, error))
            return 0;
        if (cursor != tokens.size()) return Fail(error, 14);
    }
    if (compiled.empty()) {
        ECodeCompileCall blank;
        blank.library = 0xffff;
        blank.flags = comment.empty() ? 0 : flags & 0x8784;
        CallHeader(out, blank);
        out[0] = 0x6a;
        out.push_back(1);
        if (!comment.empty()) {
            unsigned int length = static_cast<unsigned int>(comment.size() + 1);
            memcpy(&out[13], &length, sizeof(length));
            out.insert(out.begin() + 17, comment.c_str(), comment.c_str() + length);
        }
        return 1;
    } else {
        if (compiled[0] != 0x21)
            return Fail(error, 25);
        compiled[0] = 0x6A;
        unsigned short keep = (flags & 0x8784) | (compiled[7] & 0x10);
        memcpy(&compiled[7], &keep, 2);
    }
    if (!comment.empty()) {
        unsigned int n = comment.size() + 1;
        memcpy(&compiled[13], &n, 4);
        compiled.insert(compiled.begin() + 17, (const unsigned char *)comment.c_str(),
                        (const unsigned char *)comment.c_str() + n);
    }
    out.swap(compiled);
    return 1;
}
