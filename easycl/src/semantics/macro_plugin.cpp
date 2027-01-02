#include "easyc/semantics/macro_plugin.hpp"
#include "macro_plugin_internal.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <edk/abi.hpp>
#include "easyc/command/builtin.hpp"
#include "easyc/command/preprocess.hpp"
#include "easyc/program/types.hpp"
#include "easyc/util/reader.hpp"
#include "easyc/util/text.hpp"
#include "eobjparse/program/token.hpp"
#include "eobjparse/sections/resource.hpp"

namespace easyc::semantics {
namespace {

namespace abi = edk::abi;
using namespace macro_detail;
using eobjparse::program::Token;
using eobjparse::program::TokenByte;
using program::Argument;
using program::Statement;

constexpr u32 kMachineCodeBuiltinCommand = 656u;

std::string_view StripTrailingNul(std::string_view s) {
    while (!s.empty() && s.back() == '\0')
        s.remove_suffix(1);
    return s;
}

std::optional<i32> ExactInt32(double value) {
    if (!std::isfinite(value))
        return std::nullopt;
    if (value == 0.0 && std::signbit(value))
        return std::nullopt;
    if (value != std::trunc(value))
        return std::nullopt;
    if (value < static_cast<double>((std::numeric_limits<i32>::min)()) ||
        value > static_cast<double>((std::numeric_limits<i32>::max)()))
        return std::nullopt;
    return static_cast<i32>(value);
}

struct ScalarValueData {
    u32 mdt = 0u;
    i32 i32Val = 0;
    i64 i64Val = 0;
    float f32Val = 0.0f;
    double f64Val = 0.0;
    bool boolVal = false;
    std::string bytes;  // UTF-8 text (no trailing NUL) for kMdtText; raw bytes for kMdtBin
};

std::expected<ScalarValueData, Diagnostic> ExtractScalarConstant(
    const Argument& arg,
    std::size_t oneBasedIndex,
    const CompileEvalContext& ctx) {
    const auto notConst = [&]() {
        return std::unexpected(MakeMacroError(
            "10160",
            "为宏命令提供的第" + std::to_string(oneBasedIndex) + "个参数不是常量数据。"));
    };
    const auto badType = [&]() {
        return std::unexpected(MakeMacroError(
            "10162",
            "为宏命令提供的第" + std::to_string(oneBasedIndex) + "个参数数据类型不被支持。"));
    };

    if (!arg.accessors.empty() || !arg.receiver.empty())
        return notConst();

    switch (arg.kind) {
        case Argument::Kind::Text: {
            ScalarValueData out;
            out.mdt = kMdtText;
            out.bytes = std::string(StripTrailingNul(arg.text));
            return out;
        }
        case Argument::Kind::ByteSet: {
            ScalarValueData out;
            out.mdt = kMdtBin;
            out.bytes = arg.text;
            return out;
        }
        case Argument::Kind::Boolean: {
            ScalarValueData out;
            out.mdt = kMdtBool;
            out.boolVal = (arg.number != 0.0);
            return out;
        }
        case Argument::Kind::DateTime: {
            ScalarValueData out;
            out.mdt = kMdtDateTime;
            out.f64Val = arg.number;
            return out;
        }
        case Argument::Kind::UInt64: {
            ScalarValueData out;
            out.mdt = kMdtInt64;
            out.i64Val = std::bit_cast<i64>(arg.integer);
            return out;
        }
        case Argument::Kind::Number: {
            ScalarValueData out;
            if (arg.owner == abi::sdt_float) {
                out.mdt = kMdtFloat;
                out.f32Val = static_cast<float>(arg.number);
                return out;
            }
            if (arg.owner == abi::sdt_double) {
                out.mdt = kMdtDouble;
                out.f64Val = arg.number;
                return out;
            }
            if (arg.token == TokenByte(Token::IntegerArrayIndex)) {
                out.mdt = kMdtInt;
                out.i32Val = static_cast<i32>(arg.id);
                return out;
            }
            if (const auto iv = ExactInt32(arg.number)) {
                out.mdt = kMdtInt;
                out.i32Val = *iv;
            } else {
                out.mdt = kMdtDouble;
                out.f64Val = arg.number;
            }
            return out;
        }
        case Argument::Kind::Constant: {
            if (arg.token == TokenByte(Token::SubprogramAddress))
                return badType();
            if (arg.token == TokenByte(Token::ProjectConstant) && ctx.input && ctx.input->resource) {
                const auto& constants = ctx.input->resource->constants;
                const auto it = std::ranges::find(constants, arg.id, &eobjparse::sections::ResourceConstant::id);
                if (it != constants.end()) {
                    if (it->kind != edk::ids::ResourceKind::Constant) {
                        ByteReader reader(it->rawValue);
                        edk::bytes payload;
                        if (!reader.Blob(payload) || !reader.AtEnd())
                            return badType();
                        ScalarValueData out;
                        out.mdt = kMdtBin;
                        out.bytes.assign(reinterpret_cast<const char*>(payload.data()), payload.size());
                        return out;
                    }
                    if (it->decodedValue.kind == eobjparse::sections::ConstantValue::Kind::UInt64) {
                        ScalarValueData out;
                        out.mdt = kMdtInt64;
                        out.i64Val = std::bit_cast<i64>(it->decodedValue.uint64Value);
                        return out;
                    }
                    ByteReader reader(it->rawValue);
                    u8 tag = 0;
                    if (reader.U8(tag)) {
                        u16 logical = 0;
                        double dt = 0.0;
                        if (tag == TokenByte(Token::BooleanLiteral) && reader.U16(logical) && reader.AtEnd()) {
                            ScalarValueData out;
                            out.mdt = kMdtBool;
                            out.boolVal = (logical != 0u);
                            return out;
                        }
                        if (tag == TokenByte(Token::DateTimeLiteral) && reader.F64(dt) && reader.AtEnd()) {
                            ScalarValueData out;
                            out.mdt = kMdtDateTime;
                            out.f64Val = dt;
                            return out;
                        }
                    }
                }
            }
            if (arg.token == TokenByte(Token::LibraryConstant) && ctx.input && ctx.input->findLibraryConstant) {
                const u16 libSlot = static_cast<u16>((arg.id & 0xFFFFu) > 0u ? ((arg.id & 0xFFFFu) - 1u) : 0xFFFFu);
                const u16 ordinal = static_cast<u16>((arg.id >> 16) & 0xFFFFu);
                if (libSlot != 0xFFFFu) {
                    if (const auto lv = ctx.input->findLibraryConstant(libSlot, ordinal)) {
                        ScalarValueData out;
                        if (const auto* b = std::get_if<bool>(&*lv)) {
                            out.mdt = kMdtBool;
                            out.boolVal = *b;
                            return out;
                        }
                        if (const auto* num = std::get_if<double>(&*lv)) {
                            if (const auto iv = ExactInt32(*num)) {
                                out.mdt = kMdtInt;
                                out.i32Val = *iv;
                            } else {
                                out.mdt = kMdtDouble;
                                out.f64Val = *num;
                            }
                            return out;
                        }
                        if (const auto* s = std::get_if<std::string>(&*lv)) {
                            out.mdt = kMdtText;
                            out.bytes = std::string(StripTrailingNul(*s));
                            return out;
                        }
                    }
                }
            }
            const auto folded = FoldConstant(arg, std::string(ctx.label), 0, ctx.input);
            if (!folded)
                return notConst();
            if (folded->kind == Constant::Kind::Text) {
                ScalarValueData out;
                out.mdt = kMdtText;
                out.bytes = std::string(StripTrailingNul(folded->text));
                return out;
            }
            if (folded->kind == Constant::Kind::Number) {
                ScalarValueData out;
                if (const auto iv = ExactInt32(folded->number)) {
                    out.mdt = kMdtInt;
                    out.i32Val = *iv;
                } else {
                    out.mdt = kMdtDouble;
                    out.f64Val = folded->number;
                }
                return out;
            }
            return notConst();
        }
        case Argument::Kind::Other: {
            if (arg.token == TokenByte(Token::SdkTypeElement) && ctx.input && ctx.input->findEnumElement) {
                const u32 clean = arg.owner & ~0x20000000u;
                const u16 libSlot = static_cast<u16>((clean >> 16) > 0u ? ((clean >> 16) - 1u) : 0xFFFFu);
                const u16 typeOrd = static_cast<u16>(clean & 0xFFFFu);
                if (libSlot != 0xFFFFu && typeOrd > 0u) {
                    if (const auto val = ctx.input->findEnumElement(libSlot, typeOrd, arg.id)) {
                        ScalarValueData out;
                        out.mdt = kMdtInt;
                        out.i32Val = *val;
                        return out;
                    }
                }
            }
            return notConst();
        }
        case Argument::Kind::Call: {
            if (const auto* info = command::CompilerKeyword(arg)) {
                if (info->reserved == command::ReservedValue(command::ReservedCode::Negate) &&
                    arg.args.size() == 1 && arg.args.front().kind == Argument::Kind::UInt64) {
                    const u64 mag = arg.args.front().integer;
                    if (mag <= (u64{1} << 63)) {
                        ScalarValueData out;
                        out.mdt = kMdtInt64;
                        out.i64Val = (mag == (u64{1} << 63))
                            ? (std::numeric_limits<i64>::min)()
                            : -static_cast<i64>(mag);
                        return out;
                    }
                }
                if (info->reserved == command::ReservedValue(command::ReservedCode::Add) ||
                    info->reserved == command::ReservedValue(command::ReservedCode::UnicodeText)) {
                    edk::bytes rawBytes;
                    if (AppendConstantBytes(arg, rawBytes, ctx.input)) {
                        ScalarValueData out;
                        out.mdt = kMdtBin;
                        out.bytes.assign(reinterpret_cast<const char*>(rawBytes.data()), rawBytes.size());
                        return out;
                    }
                }
            }
            const auto folded = FoldConstant(arg, std::string(ctx.label), 0, ctx.input);
            if (!folded)
                return notConst();
            if (folded->kind == Constant::Kind::Text) {
                ScalarValueData out;
                out.mdt = kMdtText;
                out.bytes = std::string(StripTrailingNul(folded->text));
                return out;
            }
            if (folded->kind == Constant::Kind::Number) {
                ScalarValueData out;
                if (const auto iv = ExactInt32(folded->number)) {
                    out.mdt = kMdtInt;
                    out.i32Val = *iv;
                } else {
                    out.mdt = kMdtDouble;
                    out.f64Val = folded->number;
                }
                return out;
            }
            return notConst();
        }
        case Argument::Kind::Variable:
        case Argument::Kind::Empty:
        case Argument::Kind::None:
        default:
            return notConst();
    }
}

void AppendU32(std::vector<u8>& buf, u32 v) {
    u8 raw[4];
    std::memcpy(raw, &v, 4);
    buf.insert(buf.end(), raw, raw + 4);
}

void AppendU64(std::vector<u8>& buf, u64 v) {
    u8 raw[8];
    std::memcpy(raw, &v, 8);
    buf.insert(buf.end(), raw, raw + 8);
}

bool IsNumericMdt(u32 mdt) {
    return mdt == kMdtInt || mdt == kMdtInt64 || mdt == kMdtFloat || mdt == kMdtDouble;
}

double ScalarToDouble(const ScalarValueData& v) {
    switch (v.mdt) {
        case kMdtInt:    return static_cast<double>(v.i32Val);
        case kMdtInt64:  return static_cast<double>(v.i64Val);
        case kMdtFloat:  return static_cast<double>(v.f32Val);
        case kMdtDouble: return v.f64Val;
        default:         return 0.0;
    }
}

i64 ScalarToInt64(const ScalarValueData& v) {
    switch (v.mdt) {
        case kMdtInt:   return static_cast<i64>(v.i32Val);
        case kMdtInt64: return v.i64Val;
        default:        return static_cast<i64>(ScalarToDouble(v));
    }
}

u32 ErtTypeToMdt(u32 ertType) {
    switch (ertType) {
        case abi::sdt_byte:
        case abi::sdt_short:
        case abi::sdt_int:       return kMdtInt;
        case abi::sdt_int64:     return kMdtInt64;
        case abi::sdt_float:     return kMdtFloat;
        case abi::sdt_double:    return kMdtDouble;
        case abi::sdt_bool:      return kMdtBool;
        case abi::sdt_date_time: return kMdtDateTime;
        case abi::sdt_text:      return kMdtText;
        case abi::sdt_bin:       return kMdtBin;
        default:                 return 0u;
    }
}

u32 MdtToErtType(u32 mdt) {
    switch (mdt) {
        case kMdtInt:      return abi::sdt_int;
        case kMdtInt64:    return abi::sdt_int64;
        case kMdtFloat:    return abi::sdt_float;
        case kMdtDouble:   return abi::sdt_double;
        case kMdtBool:     return abi::sdt_bool;
        case kMdtDateTime: return abi::sdt_date_time;
        case kMdtText:     return abi::sdt_text;
        case kMdtBin:      return abi::sdt_bin;
        default:           return 0u;
    }
}

std::optional<Diagnostic> MarshalArgument(
    const Argument& arg,
    std::size_t oneBasedIndex,
    const CompileEvalContext& ctx,
    WireArg& out) {
    const text::Charset runtimeCharset = ctx.input ? ctx.input->runtimeCharset : text::Charset::Utf8;
    out = WireArg{};

    if (arg.token == TokenByte(Token::ArrayLiteralBegin) && arg.accessors.empty() && arg.receiver.empty()) {
        // 原版语义：全为 0..255 字节的常数集 `{ 1, 2 }`（以及未带非字节类型标记的空 `{}`）
        // 属于 SDT_BYTE 数组，封送给宏插件时转换为非数组 MDT_BIN (8)。
        const bool explicitlyTypedNonByte = (arg.owner != 0u && arg.owner != abi::sdt_byte);
        if (!explicitlyTypedNonByte) {
            bool allBytes = true;
            std::vector<u8> rawBytes;
            rawBytes.reserve(arg.args.size());
            for (const auto& item : arg.args) {
                auto elem = ExtractScalarConstant(item, oneBasedIndex, ctx);
                if (!elem)
                    return elem.error();
                if (elem->mdt == kMdtInt && elem->i32Val >= 0 && elem->i32Val <= 255) {
                    rawBytes.push_back(static_cast<u8>(elem->i32Val));
                } else {
                    allBytes = false;
                    break;
                }
            }
            if (allBytes) {
                out.mdt = kMdtBin;
                out.isArray = false;
                out.bytes = std::move(rawBytes);
                return std::nullopt;
            }
        }

        std::vector<ScalarValueData> elems;
        elems.reserve(arg.args.size());
        u32 commonMdt = arg.owner ? ErtTypeToMdt(arg.owner) : 0u;
        for (const auto& item : arg.args) {
            // 支持嵌套字节集元素 `{ { 1, 2 }, { 3 } }`
            if (item.token == TokenByte(Token::ArrayLiteralBegin) && item.accessors.empty() && item.receiver.empty()) {
                std::vector<u8> rawBytes;
                for (const auto& b : item.args) {
                    auto be = ExtractScalarConstant(b, oneBasedIndex, ctx);
                    if (!be) return be.error();
                    if (be->mdt != kMdtInt || be->i32Val < 0 || be->i32Val > 255) {
                        return MakeMacroError("10162",
                            "为宏命令提供的第" + std::to_string(oneBasedIndex) + "个参数数据类型不被支持。");
                    }
                    rawBytes.push_back(static_cast<u8>(be->i32Val));
                }
                ScalarValueData sv;
                sv.mdt = kMdtBin;
                sv.bytes.assign(reinterpret_cast<const char*>(rawBytes.data()), rawBytes.size());
                elems.push_back(std::move(sv));
            } else {
                auto elem = ExtractScalarConstant(item, oneBasedIndex, ctx);
                if (!elem)
                    return elem.error();
                elems.push_back(std::move(*elem));
            }
            const u32 m = elems.back().mdt;
            if (commonMdt == 0u) {
                commonMdt = m;
            } else if (commonMdt != m) {
                if (IsNumericMdt(commonMdt) && IsNumericMdt(m)) {
                    if (commonMdt == kMdtDouble || m == kMdtDouble)
                        commonMdt = kMdtDouble;
                    else if (commonMdt == kMdtFloat || m == kMdtFloat)
                        commonMdt = (commonMdt == kMdtInt64 || m == kMdtInt64) ? kMdtDouble : kMdtFloat;
                    else if (commonMdt == kMdtInt64 || m == kMdtInt64)
                        commonMdt = kMdtInt64;
                } else {
                    return MakeMacroError("10162",
                        "为宏命令提供的第" + std::to_string(oneBasedIndex) + "个参数数据类型不被支持。");
                }
            }
        }
        if (commonMdt == 0u)
            commonMdt = kMdtInt;

        std::vector<u8> packed;
        AppendU32(packed, static_cast<u32>(elems.size()));
        for (const auto& elem : elems) {
            switch (commonMdt) {
                case kMdtInt:
                    AppendU32(packed, static_cast<u32>(elem.i32Val));
                    break;
                case kMdtInt64:
                    AppendU64(packed, std::bit_cast<u64>(ScalarToInt64(elem)));
                    break;
                case kMdtFloat:
                    AppendU32(packed, std::bit_cast<u32>(static_cast<float>(ScalarToDouble(elem))));
                    break;
                case kMdtDouble:
                    AppendU64(packed, std::bit_cast<u64>(ScalarToDouble(elem)));
                    break;
                case kMdtBool:
                    AppendU32(packed, elem.boolVal ? 1u : 0u);
                    break;
                case kMdtDateTime:
                    AppendU64(packed, std::bit_cast<u64>(elem.f64Val));
                    break;
                case kMdtText: {
                    const std::string encoded = text::EncodeFromUtf8(elem.bytes, runtimeCharset);
                    packed.insert(packed.end(), encoded.begin(), encoded.end());
                    packed.push_back(0u);
                    break;
                }
                case kMdtBin: {
                    AppendU32(packed, static_cast<u32>(elem.bytes.size()));
                    packed.insert(packed.end(), elem.bytes.begin(), elem.bytes.end());
                    break;
                }
                default:
                    return MakeMacroError("10162",
                        "为宏命令提供的第" + std::to_string(oneBasedIndex) + "个参数数据类型不被支持。");
            }
        }
        out.mdt = commonMdt;
        out.isArray = true;
        out.bytes = std::move(packed);
        return std::nullopt;
    }

    auto scalar = ExtractScalarConstant(arg, oneBasedIndex, ctx);
    if (!scalar)
        return scalar.error();

    out.mdt = scalar->mdt;
    out.isArray = false;
    switch (scalar->mdt) {
        case kMdtInt:
            out.low = static_cast<u32>(scalar->i32Val);
            return std::nullopt;
        case kMdtInt64: {
            const u64 bits = std::bit_cast<u64>(scalar->i64Val);
            out.low = static_cast<u32>(bits & 0xFFFFFFFFu);
            out.high = static_cast<u32>(bits >> 32);
            return std::nullopt;
        }
        case kMdtFloat:
            out.low = std::bit_cast<u32>(scalar->f32Val);
            return std::nullopt;
        case kMdtDouble: {
            const u64 bits = std::bit_cast<u64>(scalar->f64Val);
            out.low = static_cast<u32>(bits & 0xFFFFFFFFu);
            out.high = static_cast<u32>(bits >> 32);
            return std::nullopt;
        }
        case kMdtBool:
            out.low = scalar->boolVal ? 1u : 0u;
            return std::nullopt;
        case kMdtDateTime: {
            const u64 bits = std::bit_cast<u64>(scalar->f64Val);
            out.low = static_cast<u32>(bits & 0xFFFFFFFFu);
            out.high = static_cast<u32>(bits >> 32);
            return std::nullopt;
        }
        case kMdtText: {
            const std::string encoded = text::EncodeFromUtf8(scalar->bytes, runtimeCharset);
            out.bytes.assign(encoded.begin(), encoded.end());
            return std::nullopt;
        }
        case kMdtBin: {
            out.bytes.assign(scalar->bytes.begin(), scalar->bytes.end());
            return std::nullopt;
        }
        default:
            return MakeMacroError("10162",
                "为宏命令提供的第" + std::to_string(oneBasedIndex) + "个参数数据类型不被支持。");
    }
}

Argument MakeScalarArg(u32 mdt, u32 low, u32 high, std::string_view textOrBin, u32 span) {
    Argument out{};
    out.span = span;
    switch (mdt) {
        case kMdtInt:
            out.kind = Argument::Kind::Number;
            out.token = TokenByte(Token::NumberLiteral);
            out.number = static_cast<double>(static_cast<i32>(low));
            return out;
        case kMdtInt64:
            out.kind = Argument::Kind::UInt64;
            out.token = TokenByte(Token::UInt64Literal);
            out.integer = (static_cast<u64>(high) << 32) | static_cast<u64>(low);
            out.owner = abi::sdt_int64;
            return out;
        case kMdtFloat:
            out.kind = Argument::Kind::Number;
            out.token = TokenByte(Token::NumberLiteral);
            out.number = static_cast<double>(std::bit_cast<float>(low));
            out.owner = abi::sdt_float;
            return out;
        case kMdtDouble: {
            const u64 bits = (static_cast<u64>(high) << 32) | static_cast<u64>(low);
            out.kind = Argument::Kind::Number;
            out.token = TokenByte(Token::NumberLiteral);
            out.number = std::bit_cast<double>(bits);
            out.owner = abi::sdt_double;
            return out;
        }
        case kMdtBool:
            out.kind = Argument::Kind::Boolean;
            out.token = TokenByte(Token::BooleanLiteral);
            out.number = (low != 0u) ? 1.0 : 0.0;
            return out;
        case kMdtDateTime: {
            const u64 bits = (static_cast<u64>(high) << 32) | static_cast<u64>(low);
            out.kind = Argument::Kind::DateTime;
            out.token = TokenByte(Token::DateTimeLiteral);
            out.number = std::bit_cast<double>(bits);
            return out;
        }
        case kMdtText:
            out.kind = Argument::Kind::Text;
            out.token = TokenByte(Token::TextLiteral);
            out.text = DecodeMacroTextToUtf8(textOrBin);
            out.text.resize(std::string_view(out.text.c_str()).size());
            out.text.push_back('\0');
            return out;
        case kMdtBin:
            out.kind = Argument::Kind::ByteSet;
            out.text.assign(textOrBin.data(), textOrBin.size());
            return out;
        default:
            return out;
    }
}

struct MacroEvalResult {
    bool isCode = false;
    std::string codeBytes;
    Argument valueArg{};
};

std::expected<MacroEvalResult, Diagnostic> EvaluateMacroCall(
    std::span<const Argument> callArgs,
    u32 span,
    bool allowCode,
    const CompileEvalContext& ctx) {
    if (callArgs.empty()) {
        return std::unexpected(MakeMacroError("10160", "为宏命令提供的第1个参数不是常量数据。"));
    }

    auto nameVal = ExtractScalarConstant(callArgs.front(), 1, ctx);
    if (!nameVal)
        return std::unexpected(std::move(nameVal.error()));
    if (nameVal->mdt != kMdtText) {
        return std::unexpected(MakeMacroError("10162", "为宏命令提供的第1个参数数据类型不被支持。"));
    }
    const std::string pluginName = nameVal->bytes;

    std::vector<WireArg> marshaled;
    marshaled.reserve(callArgs.size() > 1 ? callArgs.size() - 1 : 0);
    for (std::size_t i = 1; i < callArgs.size(); ++i) {
        WireArg wa{};
        if (auto err = MarshalArgument(callArgs[i], i + 1, ctx, wa))
            return std::unexpected(std::move(*err));
        marshaled.push_back(std::move(wa));
    }

    auto wire = InvokeMacroHost32(pluginName, allowCode, marshaled, ctx.input);
    if (!wire)
        return std::unexpected(std::move(wire.error()));

    if (wire->mdt < kMdtInt || wire->mdt > kMdtCode) {
        return std::unexpected(MakeMacroError(
            "10163",
            "宏命令插件\"" + pluginName + "\"返回了不受支持的数据类型(" + std::to_string(wire->mdt) + ")。"));
    }

    if (wire->mdt == kMdtCode) {
        if (wire->isArray) {
            return std::unexpected(MakeMacroError(
                "10163",
                "宏命令插件\"" + pluginName + "\"返回的代码字节集(MDT_CODE)不能为数组。"));
        }
        if (!allowCode) {
            return std::unexpected(MakeMacroError(
                "10163",
                "宏命令插件\"" + pluginName + "\"返回了代码字节集(MDT_CODE)，只能作为独立语句调用。"));
        }
        MacroEvalResult eval{};
        eval.isCode = true;
        eval.codeBytes = std::move(wire->bytes);
        return eval;
    }

    MacroEvalResult eval{};
    if (!wire->isArray) {
        eval.valueArg = MakeScalarArg(wire->mdt, wire->low, wire->high, wire->bytes, span);
        return eval;
    }

    Argument arr{};
    arr.kind = Argument::Kind::Other;
    arr.token = TokenByte(Token::ArrayLiteralBegin);
    arr.owner = MdtToErtType(wire->mdt);
    arr.span = span;
    arr.args.reserve(wire->arrayElements.size());
    for (const auto& elem : wire->arrayElements) {
        arr.args.push_back(MakeScalarArg(wire->mdt, elem.low, elem.high, elem.bytes, 0u));
    }
    eval.valueArg = std::move(arr);
    return eval;
}

std::optional<Diagnostic> ExpandMacroArgument(
    Argument& arg,
    const CompileEvalContext& ctx,
    bool& expanded) {
    for (auto& receiver : arg.receiver) {
        if (auto err = ExpandMacroArgument(receiver, ctx, expanded))
            return err;
    }
    for (auto& child : arg.args) {
        if (auto err = ExpandMacroArgument(child, ctx, expanded))
            return err;
    }
    for (auto& accessor : arg.accessors) {
        if (auto err = ExpandMacroArgument(accessor, ctx, expanded))
            return err;
    }

    if (arg.kind != Argument::Kind::Call || !arg.receiver.empty() || !arg.accessors.empty())
        return std::nullopt;
    const auto* info = command::CompilerKeyword(arg);
    if (!info || info->reserved != command::ReservedValue(command::ReservedCode::Macro))
        return std::nullopt;

    auto res = EvaluateMacroCall(arg.args, arg.span, /*allowCode=*/false, ctx);
    if (!res)
        return res.error();
    arg = std::move(res->valueArg);
    expanded = true;
    return std::nullopt;
}

}  // namespace

std::optional<Diagnostic> ExpandMacroStatements(
    std::vector<Statement>& statements,
    const CompileEvalContext& context,
    bool* anyExpanded) {
    bool expanded = false;
    for (auto& statement : statements) {
        if ((statement.flags & 0x20u) != 0u)
            continue;
        if (auto err = ExpandMacroArgument(statement.receiver, context, expanded))
            return err;
        for (auto& arg : statement.arguments) {
            if (auto err = ExpandMacroArgument(arg, context, expanded))
                return err;
        }
        if (statement.hasCall && statement.receiver.kind == Argument::Kind::None) {
            const auto* info = command::CompilerKeyword(statement);
            if (info && info->reserved == command::ReservedValue(command::ReservedCode::Macro)) {
                auto res = EvaluateMacroCall(statement.arguments, 0u, /*allowCode=*/true, context);
                if (!res)
                    return res.error();
                if (res->isCode) {
                    Argument codeArg{};
                    codeArg.kind = Argument::Kind::ByteSet;
                    codeArg.text = std::move(res->codeBytes);
                    statement.library = 0u;
                    statement.command = kMachineCodeBuiltinCommand;
                    statement.sdkReserved = command::ReservedValue(command::ReservedCode::MachineCode);
                    statement.arguments.clear();
                    statement.arguments.push_back(std::move(codeArg));
                } else {
                    // 独立语句位置返回常规数据（非 MDT_CODE）：编译期已完成执行，语句体置空。
                    statement.hasCall = false;
                    statement.library = 0xFFFFu;
                    statement.command = 0u;
                    statement.sdkReserved.reset();
                    statement.arguments.clear();
                }
                expanded = true;
            }
        }
    }
    if (anyExpanded)
        *anyExpanded = expanded;
    return std::nullopt;
}

void UnloadMacroPlugins() noexcept {
    macro_detail::ShutdownMacroHost32();
}

}  // namespace easyc::semantics
