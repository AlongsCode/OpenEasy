#include "../library.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

// 命令 84「格式化文本」

namespace {

constexpr int kMaxWidthOrPrec = 1000000;

std::int64_t argToInt64(const edk::any_arg& arg) {
    const auto* raw = arg.raw();
    if (!raw) {
        return 0;
    }
    switch (arg.type()) {
    case abi::sdt_byte:      return static_cast<std::int64_t>(raw->m_byte);
    case abi::sdt_short:     return static_cast<std::int64_t>(raw->m_short);
    case abi::sdt_uint16:    return static_cast<std::int64_t>(raw->m_uint16);
    case abi::sdt_int:       return static_cast<std::int64_t>(raw->m_int);
    case abi::sdt_uint32:    return static_cast<std::int64_t>(raw->m_uint);
    case abi::sdt_int64:     return raw->m_int64;
    case abi::sdt_uint64:    return static_cast<std::int64_t>(raw->m_uint64);
    case abi::sdt_int_ptr:   return static_cast<std::int64_t>(raw->m_intptr);
    case abi::sdt_ptr:       return static_cast<std::int64_t>(raw->m_uintptr);
    case abi::sdt_float:     return static_cast<std::int64_t>(raw->m_float);
    case abi::sdt_double:
    case abi::sdt_date_time: return static_cast<std::int64_t>(raw->m_double);
    case abi::sdt_bool:      return raw->m_bool != 0 ? 1 : 0;
    case abi::sdt_sub_ptr:   return static_cast<std::int64_t>(raw->m_dwSubCodeAdr);
    case abi::sdt_text: {
        const std::string s(arg.as_text());
        return std::strtoll(s.c_str(), nullptr, 0);
    }
    default:
        return 0;
    }
}

std::uint64_t argToUInt64(const edk::any_arg& arg) {
    const auto* raw = arg.raw();
    if (!raw) {
        return 0u;
    }
    switch (arg.type()) {
    case abi::sdt_byte:      return static_cast<std::uint64_t>(raw->m_byte);
    case abi::sdt_short:     return static_cast<std::uint64_t>(static_cast<std::uint32_t>(static_cast<std::int32_t>(raw->m_short)));
    case abi::sdt_uint16:    return static_cast<std::uint64_t>(raw->m_uint16);
    case abi::sdt_int:       return static_cast<std::uint64_t>(static_cast<std::uint32_t>(raw->m_int));
    case abi::sdt_uint32:    return static_cast<std::uint64_t>(raw->m_uint);
    case abi::sdt_int64:     return static_cast<std::uint64_t>(raw->m_int64);
    case abi::sdt_uint64:    return raw->m_uint64;
    case abi::sdt_int_ptr:   return static_cast<std::uint64_t>(static_cast<std::uintptr_t>(raw->m_intptr));
    case abi::sdt_ptr:       return static_cast<std::uint64_t>(raw->m_uintptr);
    case abi::sdt_float:     return static_cast<std::uint64_t>(static_cast<std::int64_t>(raw->m_float));
    case abi::sdt_double:
    case abi::sdt_date_time: return static_cast<std::uint64_t>(static_cast<std::int64_t>(raw->m_double));
    case abi::sdt_bool:      return raw->m_bool != 0 ? 1u : 0u;
    case abi::sdt_sub_ptr:   return static_cast<std::uint64_t>(raw->m_dwSubCodeAdr);
    case abi::sdt_text: {
        const std::string s(arg.as_text());
        return std::strtoull(s.c_str(), nullptr, 0);
    }
    default:
        return 0u;
    }
}

double argToDouble(const edk::any_arg& arg) {
    const auto* raw = arg.raw();
    if (!raw) {
        return 0.0;
    }
    switch (arg.type()) {
    case abi::sdt_byte:      return static_cast<double>(raw->m_byte);
    case abi::sdt_short:     return static_cast<double>(raw->m_short);
    case abi::sdt_uint16:    return static_cast<double>(raw->m_uint16);
    case abi::sdt_int:       return static_cast<double>(raw->m_int);
    case abi::sdt_uint32:    return static_cast<double>(raw->m_uint);
    case abi::sdt_int64:     return static_cast<double>(raw->m_int64);
    case abi::sdt_uint64:    return static_cast<double>(raw->m_uint64);
    case abi::sdt_int_ptr:   return static_cast<double>(raw->m_intptr);
    case abi::sdt_ptr:       return static_cast<double>(raw->m_uintptr);
    case abi::sdt_float:     return static_cast<double>(raw->m_float);
    case abi::sdt_double:
    case abi::sdt_date_time: return raw->m_double;
    case abi::sdt_bool:      return raw->m_bool != 0 ? 1.0 : 0.0;
    case abi::sdt_text: {
        const std::string s(arg.as_text());
        return std::strtod(s.c_str(), nullptr);
    }
    default:
        return 0.0;
    }
}

std::string argToString(const edk::any_arg& arg) {
    const auto* raw = arg.raw();
    if (!raw) {
        return {};
    }
    switch (arg.type()) {
    case abi::sdt_text:      return std::string(arg.as_text());
    case abi::sdt_bin: {
        const auto bytes = arg.as_bytes();
        return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    }
    case abi::sdt_byte:      return std::to_string(raw->m_byte);
    case abi::sdt_short:     return std::to_string(raw->m_short);
    case abi::sdt_uint16:    return std::to_string(raw->m_uint16);
    case abi::sdt_int:       return std::to_string(raw->m_int);
    case abi::sdt_uint32:    return std::to_string(raw->m_uint);
    case abi::sdt_int64:     return std::to_string(raw->m_int64);
    case abi::sdt_uint64:    return std::to_string(raw->m_uint64);
    case abi::sdt_int_ptr:   return std::to_string(raw->m_intptr);
    case abi::sdt_ptr:       return std::to_string(raw->m_uintptr);
    case abi::sdt_float: {
        char buf[64];
        const int n = std::snprintf(buf, sizeof(buf), "%g", static_cast<double>(raw->m_float));
        return n > 0 ? std::string(buf, static_cast<std::size_t>(n)) : std::string{};
    }
    case abi::sdt_double:
    case abi::sdt_date_time: {
        char buf[64];
        const int n = std::snprintf(buf, sizeof(buf), "%g", raw->m_double);
        return n > 0 ? std::string(buf, static_cast<std::size_t>(n)) : std::string{};
    }
    case abi::sdt_bool:      return raw->m_bool != 0 ? "1" : "0";
    default:
        return {};
    }
}

template <typename T>
void appendSnprintf(std::string& out, const std::string& spec, T value) {
    char stackBuf[256];
    const int needed = std::snprintf(stackBuf, sizeof(stackBuf), spec.c_str(), value);
    if (needed < 0) {
        return;
    }
    const auto len = static_cast<std::size_t>(needed);
    if (len < sizeof(stackBuf)) {
        out.append(stackBuf, len);
        return;
    }
    std::string dyn(len + 1u, '\0');
    const int written = std::snprintf(dyn.data(), dyn.size(), spec.c_str(), value);
    if (written > 0) {
        out.append(dyn.data(), static_cast<std::size_t>(written));
    }
}

std::string fnSPrintf(std::string_view 格式, edk::variadic<edk::any_arg> 参数) {
    if (格式.empty()) {
        return {};
    }

    std::string out;
    out.reserve(格式.size() + 32u);

    std::size_t argIdx = 0;
    const auto nextArg = [&]() -> edk::any_arg {
        if (argIdx < 参数.size()) {
            return 参数[argIdx++];
        }
        return edk::any_arg(nullptr);
    };

    const std::size_t n = 格式.size();
    std::size_t i = 0;
    while (i < n) {
        if (格式[i] != '%') {
            out.push_back(格式[i++]);
            continue;
        }

        const std::size_t specStart = i++;
        if (i >= n) {
            out.push_back('%');
            break;
        }
        if (格式[i] == '%') {
            out.push_back('%');
            ++i;
            continue;
        }

        // 1. Flags
        bool flagMinus = false;
        bool flagPlus = false;
        bool flagSpace = false;
        bool flagZero = false;
        bool flagHash = false;
        while (i < n) {
            const char c = 格式[i];
            if (c == '-') { flagMinus = true; ++i; }
            else if (c == '+') { flagPlus = true; ++i; }
            else if (c == ' ') { flagSpace = true; ++i; }
            else if (c == '0') { flagZero = true; ++i; }
            else if (c == '#') { flagHash = true; ++i; }
            else { break; }
        }

        // 2. Width
        bool hasWidth = false;
        int width = 0;
        if (i < n && 格式[i] == '*') {
            ++i;
            hasWidth = true;
            const std::int64_t w = argToInt64(nextArg());
            if (w < 0) {
                flagMinus = true;
                const std::int64_t absW = (w < -kMaxWidthOrPrec) ? kMaxWidthOrPrec : -w;
                width = static_cast<int>(absW);
            } else {
                width = static_cast<int>((std::min)(w, static_cast<std::int64_t>(kMaxWidthOrPrec)));
            }
        } else {
            while (i < n && 格式[i] >= '0' && 格式[i] <= '9') {
                hasWidth = true;
                if (width < kMaxWidthOrPrec) {
                    width = (std::min)(width * 10 + (格式[i] - '0'), kMaxWidthOrPrec);
                }
                ++i;
            }
        }

        // 3. Precision
        bool hasPrec = false;
        int prec = 0;
        if (i < n && 格式[i] == '.') {
            ++i;
            if (i < n && 格式[i] == '*') {
                ++i;
                const std::int64_t p = argToInt64(nextArg());
                if (p >= 0) {
                    hasPrec = true;
                    prec = static_cast<int>((std::min)(p, static_cast<std::int64_t>(kMaxWidthOrPrec)));
                }
            } else {
                hasPrec = true;
                while (i < n && 格式[i] >= '0' && 格式[i] <= '9') {
                    if (prec < kMaxWidthOrPrec) {
                        prec = (std::min)(prec * 10 + (格式[i] - '0'), kMaxWidthOrPrec);
                    }
                    ++i;
                }
            }
        }

        // 4. Optional length modifier (consumed & normalized for dynamic Easy Language args)
        if (i < n) {
            if (格式[i] == 'h') {
                ++i;
                if (i < n && 格式[i] == 'h') ++i;
            } else if (格式[i] == 'l') {
                ++i;
                if (i < n && 格式[i] == 'l') ++i;
            } else if (格式[i] == 'j' || 格式[i] == 'z' || 格式[i] == 't' || 格式[i] == 'L') {
                ++i;
            } else if (格式[i] == 'I') {
                if (i + 2 < n && 格式[i + 1] == '6' && 格式[i + 2] == '4') {
                    i += 3;
                } else if (i + 2 < n && 格式[i + 1] == '3' && 格式[i + 2] == '2') {
                    i += 3;
                } else {
                    ++i;
                }
            }
        }

        if (i >= n) {
            out.append(格式.substr(specStart));
            break;
        }

        const char conv = 格式[i++];
        if (flagMinus) {
            flagZero = false;
        }
        if (flagPlus) {
            flagSpace = false;
        }

        auto buildSpec = [&](bool allowSign, bool allowHash, bool allowZero, bool allowPrec,
                             std::string_view lengthMod, char finalConv) {
            std::string s;
            s.push_back('%');
            if (flagMinus) s.push_back('-');
            if (allowSign && flagPlus) s.push_back('+');
            if (allowSign && flagSpace) s.push_back(' ');
            if (allowHash && flagHash) s.push_back('#');
            if (allowZero && flagZero) s.push_back('0');
            if (hasWidth) {
                s.append(std::to_string(width));
            }
            if (allowPrec && hasPrec) {
                s.push_back('.');
                s.append(std::to_string(prec));
            }
            s.append(lengthMod);
            s.push_back(finalConv);
            return s;
        };

        switch (conv) {
        case 'd':
        case 'i': {
            const auto val = static_cast<long long>(argToInt64(nextArg()));
            const std::string spec = buildSpec(true, false, !hasPrec, true, "ll", conv);
            appendSnprintf(out, spec, val);
            break;
        }
        case 'u': {
            const auto val = static_cast<unsigned long long>(argToUInt64(nextArg()));
            const std::string spec = buildSpec(false, false, !hasPrec, true, "ll", 'u');
            appendSnprintf(out, spec, val);
            break;
        }
        case 'o':
        case 'x':
        case 'X': {
            const auto val = static_cast<unsigned long long>(argToUInt64(nextArg()));
            const std::string spec = buildSpec(false, true, !hasPrec, true, "ll", conv);
            appendSnprintf(out, spec, val);
            break;
        }
        case 'f':
        case 'F':
        case 'e':
        case 'E':
        case 'g':
        case 'G':
        case 'a':
        case 'A': {
            const double val = argToDouble(nextArg());
            const std::string spec = buildSpec(true, true, true, true, "", conv);
            appendSnprintf(out, spec, val);
            break;
        }
        case 'c': {
            const edk::any_arg arg = nextArg();
            int ch = 0;
            if (arg.type() == abi::sdt_text) {
                const auto sv = arg.as_text();
                ch = sv.empty() ? 0 : static_cast<unsigned char>(sv[0]);
            } else {
                ch = static_cast<int>(static_cast<unsigned char>(argToInt64(arg)));
            }
            const std::string spec = buildSpec(false, false, false, false, "", 'c');
            appendSnprintf(out, spec, ch);
            break;
        }
        case 's': {
            const std::string val = argToString(nextArg());
            const std::string spec = buildSpec(false, false, false, true, "", 's');
            appendSnprintf(out, spec, val.c_str());
            break;
        }
        case 'p': {
            const auto val = static_cast<std::uintptr_t>(argToUInt64(nextArg()));
            const std::string spec = buildSpec(false, false, false, false, "", 'p');
            appendSnprintf(out, spec, reinterpret_cast<const void*>(val));
            break;
        }
        default:
            out.append(格式.substr(specStart, i - specStart));
            break;
        }
    }

    return out;
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 84, eapi_fnSPrintf, fnSPrintf,
    (edk::command_desc{"格式化文本", "sprintf",
        "将一个格式化的字符串输出到一个目的字符串中。", 1,
        edk::cmd_state_os(abi::OsFlag::Windows | abi::OsFlag::Linux | abi::OsFlag::Android, abi::CommandState::AllowAppendNewArg)}),
    edk::arg("格式", "转换的格式，以百分比符号 % 开始到转换字符为止。而在转换的格式间依序包括了1. 对齐方式。默认值为向右对齐，负号表向左对齐。2. 字段宽度。为最小宽度。3. 精确度。指在小数点后的浮点数位数。4. 类型:  % - 印出百分比符号，不转换； c - 整数转成对应的 ASCII 字符； d - 整数； f - 双精度数字； o - 整数转成八进位； s - 字符串； x - 整数转成小写十六进位； X - 整数转成大写十六进位。"),
    edk::arg("参数"))
