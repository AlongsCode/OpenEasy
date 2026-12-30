#include "easyc/semantics/macro_plugin.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <limits>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <edk/abi.hpp>
#include "easyc/command/builtin.hpp"
#include "easyc/command/preprocess.hpp"
#include "easyc/program/types.hpp"
#include "easyc/util/reader.hpp"
#include "easyc/util/text.hpp"
#include "eobjparse/program/token.hpp"
#include "eobjparse/sections/resource.hpp"

#if defined(_WIN32)
#include <windows.h>
#endif

namespace easyc::semantics {
namespace {

namespace abi = edk::abi;
namespace fs = std::filesystem;
using eobjparse::program::Token;
using eobjparse::program::TokenByte;
using program::Argument;
using program::Statement;

constexpr u32 kMdtInt = 1u;
constexpr u32 kMdtInt64 = 2u;
constexpr u32 kMdtFloat = 3u;
constexpr u32 kMdtDouble = 4u;
constexpr u32 kMdtBool = 5u;
constexpr u32 kMdtDateTime = 6u;
constexpr u32 kMdtText = 7u;
constexpr u32 kMdtBin = 8u;
constexpr u32 kMdtCode = 9u;

constexpr u32 kMachineCodeBuiltinCommand = 656u;
constexpr std::size_t kMaxMacroPayloadBytes = 64u * 1024u * 1024u;
constexpr std::size_t kMaxMacroArrayElements = 1u * 1024u * 1024u;
constexpr std::size_t kMaxMacroTextBytes = 16u * 1024u * 1024u;

struct MacroData {
    u32 dataType = 0u;
    u32 isArray = 0u;
    u32 dataLow = 0u;
    u32 dataHigh = 0u;
};
static_assert(sizeof(MacroData) == 16u);

Diagnostic MakeError(std::string code, std::string message) {
    return Diagnostic{Severity::Error, std::move(code), std::move(message)};
}

std::string_view StripTrailingNul(std::string_view s) {
    while (!s.empty() && s.back() == '\0')
        s.remove_suffix(1);
    return s;
}

bool IsValidUtf8(std::string_view s) {
    std::size_t i = 0;
    while (i < s.size()) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80u) {
            ++i;
            continue;
        }
        std::size_t need = 0;
        u32 cp = 0;
        u32 minCp = 0;
        if ((c & 0xE0u) == 0xC0u) {
            need = 1; cp = c & 0x1Fu; minCp = 0x80u;
        } else if ((c & 0xF0u) == 0xE0u) {
            need = 2; cp = c & 0x0Fu; minCp = 0x800u;
        } else if ((c & 0xF8u) == 0xF0u) {
            need = 3; cp = c & 0x07u; minCp = 0x10000u;
        } else {
            return false;
        }
        if (i + need >= s.size())
            return false;
        for (std::size_t k = 1; k <= need; ++k) {
            const unsigned char cont = static_cast<unsigned char>(s[i + k]);
            if ((cont & 0xC0u) != 0x80u)
                return false;
            cp = (cp << 6) | (cont & 0x3Fu);
        }
        if (cp < minCp || cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu))
            return false;
        i += need + 1;
    }
    return true;
}

std::string DecodeMacroTextToUtf8(std::string_view raw) {
    if (raw.empty())
        return {};
    if (IsValidUtf8(raw))
        return std::string(raw);
    return text::DecodeToUtf8(raw, text::Charset::Gbk);
}

bool IsValidMacroPluginName(std::string_view name) {
    if (name.empty())
        return false;
    const unsigned char first = static_cast<unsigned char>(name.front());
    if ((first >= '0' && first <= '9') || first == '.')
        return false;
    // Full-width digits '０'..'９' (U+FF10..U+FF19 -> EF BC 90..99)
    if (name.size() >= 3 &&
        static_cast<unsigned char>(name[0]) == 0xEFu &&
        static_cast<unsigned char>(name[1]) == 0xBCu &&
        static_cast<unsigned char>(name[2]) >= 0x90u &&
        static_cast<unsigned char>(name[2]) <= 0x99u)
        return false;
    for (unsigned char ch : name) {
        if (ch == '\0' || ch == '/' || ch == '\\' || ch == ':')
            return false;
        if (ch < 0x80u) {
            const bool ok = (ch == '_') ||
                            (ch >= '0' && ch <= '9') ||
                            (ch >= 'A' && ch <= 'Z') ||
                            (ch >= 'a' && ch <= 'z');
            if (!ok)
                return false;
        }
    }
    return true;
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
        return std::unexpected(MakeError(
            "10160",
            "为宏命令提供的第" + std::to_string(oneBasedIndex) + "个参数不是常量数据。"));
    };
    const auto badType = [&]() {
        return std::unexpected(MakeError(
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
    std::vector<std::vector<u8>>& arena,
    MacroData& out) {
    const text::Charset runtimeCharset = ctx.input ? ctx.input->runtimeCharset : text::Charset::Utf8;

    auto pushArena = [&](std::vector<u8> bytes) -> u32 {
        arena.push_back(std::move(bytes));
        return static_cast<u32>(reinterpret_cast<uintptr_t>(arena.back().data()));
    };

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
                std::vector<u8> blob;
                blob.reserve(4u + rawBytes.size());
                AppendU32(blob, static_cast<u32>(rawBytes.size()));
                blob.insert(blob.end(), rawBytes.begin(), rawBytes.end());
                out = {kMdtBin, 0u, pushArena(std::move(blob)), 0u};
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
                        return MakeError("10162",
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
                    return MakeError("10162",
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
                    return MakeError("10162",
                        "为宏命令提供的第" + std::to_string(oneBasedIndex) + "个参数数据类型不被支持。");
            }
        }
        out = {commonMdt, 1u, pushArena(std::move(packed)), 0u};
        return std::nullopt;
    }

    auto scalar = ExtractScalarConstant(arg, oneBasedIndex, ctx);
    if (!scalar)
        return scalar.error();

    switch (scalar->mdt) {
        case kMdtInt:
            out = {kMdtInt, 0u, static_cast<u32>(scalar->i32Val), 0u};
            return std::nullopt;
        case kMdtInt64: {
            const u64 bits = std::bit_cast<u64>(scalar->i64Val);
            out = {kMdtInt64, 0u, static_cast<u32>(bits & 0xFFFFFFFFu), static_cast<u32>(bits >> 32)};
            return std::nullopt;
        }
        case kMdtFloat:
            out = {kMdtFloat, 0u, std::bit_cast<u32>(scalar->f32Val), 0u};
            return std::nullopt;
        case kMdtDouble: {
            const u64 bits = std::bit_cast<u64>(scalar->f64Val);
            out = {kMdtDouble, 0u, static_cast<u32>(bits & 0xFFFFFFFFu), static_cast<u32>(bits >> 32)};
            return std::nullopt;
        }
        case kMdtBool:
            out = {kMdtBool, 0u, scalar->boolVal ? 1u : 0u, 0u};
            return std::nullopt;
        case kMdtDateTime: {
            const u64 bits = std::bit_cast<u64>(scalar->f64Val);
            out = {kMdtDateTime, 0u, static_cast<u32>(bits & 0xFFFFFFFFu), static_cast<u32>(bits >> 32)};
            return std::nullopt;
        }
        case kMdtText: {
            const std::string encoded = text::EncodeFromUtf8(scalar->bytes, runtimeCharset);
            std::vector<u8> buf(encoded.begin(), encoded.end());
            buf.push_back(0u);
            out = {kMdtText, 0u, pushArena(std::move(buf)), 0u};
            return std::nullopt;
        }
        case kMdtBin: {
            std::vector<u8> blob;
            blob.reserve(4u + scalar->bytes.size());
            AppendU32(blob, static_cast<u32>(scalar->bytes.size()));
            blob.insert(blob.end(), scalar->bytes.begin(), scalar->bytes.end());
            out = {kMdtBin, 0u, pushArena(std::move(blob)), 0u};
            return std::nullopt;
        }
        default:
            return MakeError("10162",
                "为宏命令提供的第" + std::to_string(oneBasedIndex) + "个参数数据类型不被支持。");
    }
}

#if defined(_WIN32)
using MacroProcessorFn = uintptr_t(__stdcall*)(const void* args, int argCount, void* outRet);

bool SafeInvokeMacroRaw(MacroProcessorFn fn,
                        const void* args,
                        int argCount,
                        void* outRet,
                        uintptr_t* rawReturn,
                        unsigned long* exceptionCode) noexcept {
#if defined(_MSC_VER)
    __try {
        *rawReturn = fn(args, argCount, outRet);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *exceptionCode = GetExceptionCode();
        return false;
    }
#else
    (void)exceptionCode;
    *rawReturn = fn(args, argCount, outRet);
    return true;
#endif
}

bool SafeCopyBytes(const void* src, void* dst, std::size_t size) noexcept {
    if (size == 0u)
        return true;
    if (reinterpret_cast<uintptr_t>(src) < 0x10000u)
        return false;
#if defined(_MSC_VER)
    __try {
        std::memcpy(dst, src, size);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    std::memcpy(dst, src, size);
    return true;
#endif
}

bool SafeScanCStringLen(const char* src, std::size_t maxLen, std::size_t* outLen) noexcept {
    if (reinterpret_cast<uintptr_t>(src) < 0x10000u)
        return false;
#if defined(_MSC_VER)
    __try {
        for (std::size_t i = 0; i < maxLen; ++i) {
            if (src[i] == '\0') {
                *outLen = i;
                return true;
            }
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    for (std::size_t i = 0; i < maxLen; ++i) {
        if (src[i] == '\0') {
            *outLen = i;
            return true;
        }
    }
    return false;
#endif
}

struct CachedPlugin {
    HMODULE module = nullptr;
    MacroProcessorFn proc = nullptr;
};

struct PluginCacheState {
    std::mutex mutex;
    std::unordered_map<std::wstring, CachedPlugin> entries;
};

PluginCacheState& MacroPluginCache() {
    static PluginCacheState state;
    return state;
}

void SafeFreeLibrary(HMODULE mod) noexcept {
    if (!mod)
        return;
#if defined(_MSC_VER)
    __try {
        ::FreeLibrary(mod);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
#else
    ::FreeLibrary(mod);
#endif
}

std::expected<MacroProcessorFn, Diagnostic> LoadMacroPlugin(
    std::string_view pluginName,
    const projection::Input* input) {
    if (!IsValidMacroPluginName(pluginName)) {
        return std::unexpected(MakeError(
            "10161",
            "无法载入宏命令中所指定名称\"" + std::string(pluginName) + "\"的编译器插件。"));
    }

    const std::wstring wideFile = text::Utf8ToWide(pluginName) + L".dll";
    std::vector<fs::path> searchDirs;
    auto pushDir = [&](const fs::path& dir) {
        if (dir.empty())
            return;
        std::error_code ec;
        const fs::path norm = dir.lexically_normal();
        for (const auto& existing : searchDirs) {
            if (_wcsicmp(existing.c_str(), norm.c_str()) == 0)
                return;
        }
        if (fs::is_directory(norm, ec))
            searchDirs.push_back(norm);
    };

    if (input) {
        for (const auto& d : input->pluginSearchDirs)
            pushDir(fs::path(text::Utf8ToWide(d)));
        if (input->pluginSearchDirs.empty() && !input->sourcePath.empty()) {
            const fs::path srcDir = fs::path(text::Utf8ToWide(input->sourcePath)).parent_path();
            if (!srcDir.empty()) {
                pushDir(srcDir / L"plugins");
                pushDir(srcDir);
            }
        }
    }
    {
        wchar_t exeBuf[4096] = {};
        const DWORD n = ::GetModuleFileNameW(nullptr, exeBuf, static_cast<DWORD>(std::size(exeBuf)));
        if (n > 0 && n < std::size(exeBuf)) {
            const fs::path exeDir = fs::path(exeBuf, exeBuf + n).parent_path();
            pushDir(exeDir / L"plugins");
            pushDir(exeDir.parent_path() / L"plugins");
        }
    }

    auto& cacheState = MacroPluginCache();
    auto& cacheMutex = cacheState.mutex;
    auto& cache = cacheState.entries;

    std::string failureDetail;
    for (const auto& dir : searchDirs) {
        std::error_code ec;
        const fs::path candidate = dir / wideFile;
        if (!fs::is_regular_file(candidate, ec))
            continue;
        fs::path absPath = fs::weakly_canonical(candidate, ec);
        if (ec || absPath.empty())
            absPath = fs::absolute(candidate, ec);
        std::wstring key = absPath.wstring();
        std::transform(key.begin(), key.end(), key.begin(), [](wchar_t ch) {
            return (ch >= L'A' && ch <= L'Z') ? static_cast<wchar_t>(ch - L'A' + L'a') : ch;
        });

        {
            std::lock_guard<std::mutex> lock(cacheMutex);
            if (const auto it = cache.find(key); it != cache.end())
                return it->second.proc;
        }

        HMODULE mod = ::LoadLibraryExW(absPath.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (!mod) {
            const DWORD err = ::GetLastError();
            if (err == ERROR_BAD_EXE_FORMAT) {
                failureDetail = "（" + text::WideToUtf8(absPath.wstring()) +
                                " 不是有效的 32 位 x86 DLL，宏插件需编译为 32 位 DLL）";
            } else {
                failureDetail = "（加载 " + text::WideToUtf8(absPath.wstring()) +
                                " 失败，系统错误码 " + std::to_string(err) + "）";
            }
            continue;
        }
        FARPROC rawProc = ::GetProcAddress(mod, "MacroProcessor");
        if (!rawProc)
            rawProc = ::GetProcAddress(mod, "_MacroProcessor@12");
        if (!rawProc) {
            failureDetail = "（" + text::WideToUtf8(absPath.wstring()) +
                            " 未导出 MacroProcessor 函数）";
            ::FreeLibrary(mod);
            continue;
        }
        const auto proc = reinterpret_cast<MacroProcessorFn>(rawProc);
        {
            std::lock_guard<std::mutex> lock(cacheMutex);
            cache.emplace(std::move(key), CachedPlugin{mod, proc});
        }
        return proc;
    }

    return std::unexpected(MakeError(
        "10161",
        "无法载入宏命令中所指定名称\"" + std::string(pluginName) + "\"的编译器插件。" + failureDetail));
}
#endif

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
        return std::unexpected(MakeError("10160", "为宏命令提供的第1个参数不是常量数据。"));
    }

    auto nameVal = ExtractScalarConstant(callArgs.front(), 1, ctx);
    if (!nameVal)
        return std::unexpected(std::move(nameVal.error()));
    if (nameVal->mdt != kMdtText) {
        return std::unexpected(MakeError("10162", "为宏命令提供的第1个参数数据类型不被支持。"));
    }
    const std::string pluginName = nameVal->bytes;

    std::vector<std::vector<u8>> arena;
    std::vector<MacroData> marshaled;
    marshaled.reserve(callArgs.size() > 1 ? callArgs.size() - 1 : 0);
    for (std::size_t i = 1; i < callArgs.size(); ++i) {
        MacroData md{};
        if (auto err = MarshalArgument(callArgs[i], i + 1, ctx, arena, md))
            return std::unexpected(std::move(*err));
        marshaled.push_back(md);
    }

#if !defined(_WIN32)
    (void)span;
    (void)allowCode;
    return std::unexpected(MakeError(
        "10161",
        "无法载入宏命令中所指定名称\"" + pluginName + "\"的编译器插件（当前宿主非 Windows 平台）。"));
#else
    auto proc = LoadMacroPlugin(pluginName, ctx.input);
    if (!proc)
        return std::unexpected(std::move(proc.error()));

    MacroData ret{};
    uintptr_t rawRet = 0;
    unsigned long sehCode = 0;
    if (!SafeInvokeMacroRaw(*proc,
                            marshaled.empty() ? nullptr : marshaled.data(),
                            static_cast<int>(marshaled.size()),
                            &ret,
                            &rawRet,
                            &sehCode)) {
        char hex[16] = {};
        std::snprintf(hex, sizeof(hex), "0x%08lX", sehCode);
        return std::unexpected(MakeError(
            "10163",
            "宏命令插件\"" + pluginName + "\"执行时发生异常(" + hex + ")。"));
    }

    if (rawRet != 0u) {
        if (rawRet < 0x10000u) {
            return std::unexpected(MakeError(
                "10163",
                "宏命令插件\"" + pluginName + "\"执行失败（返回码 " + std::to_string(rawRet) + "）。"));
        }
        std::size_t errLen = 0;
        const auto* errPtr = reinterpret_cast<const char*>(rawRet);
        if (!SafeScanCStringLen(errPtr, kMaxMacroTextBytes, &errLen)) {
            return std::unexpected(MakeError(
                "10163",
                "宏命令插件\"" + pluginName + "\"返回了无效的错误信息指针。"));
        }
        if (errLen > 0u) {
            std::string rawErr(errLen, '\0');
            if (!SafeCopyBytes(errPtr, rawErr.data(), errLen)) {
                return std::unexpected(MakeError(
                    "10163",
                    "宏命令插件\"" + pluginName + "\"返回了不可读的错误信息。"));
            }
            return std::unexpected(MakeError(
                "10163",
                "宏命令插件\"" + pluginName + "\"返回错误：" + DecodeMacroTextToUtf8(rawErr)));
        }
        // 非空指针但指向空串 "" 视为执行成功（易语言子程序返回空文本）
    }

    if (ret.dataType < kMdtInt || ret.dataType > kMdtCode) {
        return std::unexpected(MakeError(
            "10163",
            "宏命令插件\"" + pluginName + "\"返回了不受支持的数据类型(" + std::to_string(ret.dataType) + ")。"));
    }

    if (ret.dataType == kMdtCode) {
        if (ret.isArray != 0u) {
            return std::unexpected(MakeError(
                "10163",
                "宏命令插件\"" + pluginName + "\"返回的代码字节集(MDT_CODE)不能为数组。"));
        }
        if (!allowCode) {
            return std::unexpected(MakeError(
                "10163",
                "宏命令插件\"" + pluginName + "\"返回了代码字节集(MDT_CODE)，只能作为独立语句调用。"));
        }
        MacroEvalResult eval{};
        eval.isCode = true;
        if (ret.dataLow != 0u) {
            const auto* ptr = reinterpret_cast<const u8*>(static_cast<uintptr_t>(ret.dataLow));
            u32 len = 0;
            if (!SafeCopyBytes(ptr, &len, 4u) || len > kMaxMacroPayloadBytes) {
                return std::unexpected(MakeError(
                    "10163",
                    "宏命令插件\"" + pluginName + "\"返回了无效的代码字节集数据。"));
            }
            eval.codeBytes.resize(len);
            if (len > 0u && !SafeCopyBytes(ptr + 4, eval.codeBytes.data(), len)) {
                return std::unexpected(MakeError(
                    "10163",
                    "宏命令插件\"" + pluginName + "\"返回的代码字节集内存不可读。"));
            }
        }
        return eval;
    }

    MacroEvalResult eval{};
    if (ret.isArray == 0u) {
        if (ret.dataType == kMdtText) {
            std::string rawText;
            if (ret.dataLow != 0u) {
                const auto* ptr = reinterpret_cast<const char*>(static_cast<uintptr_t>(ret.dataLow));
                std::size_t len = 0;
                if (!SafeScanCStringLen(ptr, kMaxMacroTextBytes, &len)) {
                    return std::unexpected(MakeError(
                        "10163",
                        "宏命令插件\"" + pluginName + "\"返回了无效的文本指针。"));
                }
                rawText.resize(len);
                if (len > 0u && !SafeCopyBytes(ptr, rawText.data(), len)) {
                    return std::unexpected(MakeError(
                        "10163",
                        "宏命令插件\"" + pluginName + "\"返回的文本内存不可读。"));
                }
            }
            eval.valueArg = MakeScalarArg(kMdtText, 0u, 0u, rawText, span);
            return eval;
        }
        if (ret.dataType == kMdtBin) {
            std::string rawBin;
            if (ret.dataLow != 0u) {
                const auto* ptr = reinterpret_cast<const u8*>(static_cast<uintptr_t>(ret.dataLow));
                u32 len = 0;
                if (!SafeCopyBytes(ptr, &len, 4u) || len > kMaxMacroPayloadBytes) {
                    return std::unexpected(MakeError(
                        "10163",
                        "宏命令插件\"" + pluginName + "\"返回了无效的字节集数据。"));
                }
                rawBin.resize(len);
                if (len > 0u && !SafeCopyBytes(ptr + 4, rawBin.data(), len)) {
                    return std::unexpected(MakeError(
                        "10163",
                        "宏命令插件\"" + pluginName + "\"返回的字节集内存不可读。"));
                }
            }
            eval.valueArg = MakeScalarArg(kMdtBin, 0u, 0u, rawBin, span);
            return eval;
        }
        eval.valueArg = MakeScalarArg(ret.dataType, ret.dataLow, ret.dataHigh, {}, span);
        return eval;
    }

    // 数组返回值：dataLow 指向 [u32 count][count 个连续打包元素]
    Argument arr{};
    arr.kind = Argument::Kind::Other;
    arr.token = TokenByte(Token::ArrayLiteralBegin);
    arr.owner = MdtToErtType(ret.dataType);
    arr.span = span;
    if (ret.dataLow != 0u) {
        const auto* base = reinterpret_cast<const u8*>(static_cast<uintptr_t>(ret.dataLow));
        u32 count = 0;
        if (!SafeCopyBytes(base, &count, 4u) || count > kMaxMacroArrayElements) {
            return std::unexpected(MakeError(
                "10163",
                "宏命令插件\"" + pluginName + "\"返回了无效的数组成员数量。"));
        }
        arr.args.reserve(count);
        const u8* cursor = base + 4;
        for (u32 i = 0; i < count; ++i) {
            if (ret.dataType == kMdtInt || ret.dataType == kMdtFloat || ret.dataType == kMdtBool) {
                u32 w = 0;
                if (!SafeCopyBytes(cursor, &w, 4u)) {
                    return std::unexpected(MakeError(
                        "10163",
                        "宏命令插件\"" + pluginName + "\"返回的数组内存不可读。"));
                }
                cursor += 4;
                arr.args.push_back(MakeScalarArg(ret.dataType, w, 0u, {}, 0u));
            } else if (ret.dataType == kMdtInt64 || ret.dataType == kMdtDouble || ret.dataType == kMdtDateTime) {
                u32 words[2] = {};
                if (!SafeCopyBytes(cursor, words, 8u)) {
                    return std::unexpected(MakeError(
                        "10163",
                        "宏命令插件\"" + pluginName + "\"返回的数组内存不可读。"));
                }
                cursor += 8;
                arr.args.push_back(MakeScalarArg(ret.dataType, words[0], words[1], {}, 0u));
            } else if (ret.dataType == kMdtText) {
                std::size_t len = 0;
                if (!SafeScanCStringLen(reinterpret_cast<const char*>(cursor), kMaxMacroTextBytes, &len)) {
                    return std::unexpected(MakeError(
                        "10163",
                        "宏命令插件\"" + pluginName + "\"返回的文本数组内存无效。"));
                }
                std::string s(len, '\0');
                if (len > 0u && !SafeCopyBytes(cursor, s.data(), len)) {
                    return std::unexpected(MakeError(
                        "10163",
                        "宏命令插件\"" + pluginName + "\"返回的文本数组内存不可读。"));
                }
                cursor += len + 1;
                arr.args.push_back(MakeScalarArg(kMdtText, 0u, 0u, s, 0u));
            } else if (ret.dataType == kMdtBin) {
                u32 len = 0;
                if (!SafeCopyBytes(cursor, &len, 4u) || len > kMaxMacroPayloadBytes) {
                    return std::unexpected(MakeError(
                        "10163",
                        "宏命令插件\"" + pluginName + "\"返回的字节集数组成员无效。"));
                }
                std::string b(len, '\0');
                if (len > 0u && !SafeCopyBytes(cursor + 4, b.data(), len)) {
                    return std::unexpected(MakeError(
                        "10163",
                        "宏命令插件\"" + pluginName + "\"返回的字节集数组内存不可读。"));
                }
                cursor += 4u + len;
                arr.args.push_back(MakeScalarArg(kMdtBin, 0u, 0u, b, 0u));
            }
        }
    }
    eval.valueArg = std::move(arr);
    return eval;
#endif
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
#if defined(_WIN32)
    std::vector<HMODULE> modules;
    {
        auto& cacheState = MacroPluginCache();
        std::lock_guard<std::mutex> lock(cacheState.mutex);
        modules.reserve(cacheState.entries.size());
        for (const auto& [_, entry] : cacheState.entries) {
            if (entry.module)
                modules.push_back(entry.module);
        }
        cacheState.entries.clear();
    }
    for (HMODULE mod : modules)
        SafeFreeLibrary(mod);
#endif
}

}  // namespace easyc::semantics
