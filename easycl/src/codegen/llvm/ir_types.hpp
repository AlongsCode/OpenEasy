#pragma once
#include "backend.hpp"
#include "llvm/x86_leaf_validator.hpp"
#include "edk/dynamic_runtime_abi.h"
#include "sdk/property.hpp"
#include "edk/runtime_identity.hpp"
#include "eobjparse/library_identity.hpp"
#include "easyc/codegen/compile.hpp"
#include "easyc/program/declarations.hpp"
#include "easyc/project/support_library.hpp"
#include "easyc/program/calls.hpp"
#include "easyc/semantics/preprocess.hpp"
#include "easyc/util/library_text.hpp"
#include "easyc/util/reader.hpp"
#include "easyc/program/classes.hpp"
#include "eobjparse/sections/program.hpp"
#include "eobjparse/universal_controls.hpp"
#include "easyc/program/types.hpp"
#include "eobjparse/sections/lost_program.hpp"
#include <edk/attributes.hpp>
#include <edk/reflect.hpp>
#include <bit>
#include <charconv>
#include <map>
#include <ranges>
#include <span>
#include <sstream>
#include "easyc/command/builtin.hpp"
#include "easyc/program/decode.hpp"
#include "easyc/program/model.hpp"
#include <algorithm>
#include <cmath>
#include <format>
#include <functional>
#include <limits>
#include <set>
#include <tuple>

namespace easyc::codegen::llvm_ir {
namespace {
namespace abi = ::edk::abi;
using std::string;
using std::to_string;
struct Incomplete {};
struct Writer {
    std::ostringstream out;
    unsigned next = 0;
    string debugLocSuffix;
    static bool needsDebugLoc(std::string_view s) {
        return s.starts_with("call ") || s.starts_with("ret ");
    }
    string value(const string &expr) {
        const string name = "%v" + to_string(next++);
        out << "  " << name << " = " << expr
            << (!debugLocSuffix.empty() && needsDebugLoc(expr) ? debugLocSuffix : "") << '\n';
        return name;
    }
    void line(const string &s) {
        out << "  " << s
            << (!debugLocSuffix.empty() && needsDebugLoc(s) ? debugLocSuffix : "") << '\n';
    }
};

using command::ReservedCode;
using program::Argument;
using program::Statement;
using eobjparse::program::Token;

std::optional<int> consoleInteger(const Argument &a) {
    if (a.kind == Argument::Kind::Number && a.token == TokenByte(Token::IntegerArrayIndex))
        return static_cast<int>(a.id);
    if (a.kind != Argument::Kind::Number || !a.accessors.empty() || !std::isfinite(a.number) ||
        a.number < (std::numeric_limits<int>::min)() || a.number > (std::numeric_limits<int>::max)() ||
        a.number != std::trunc(a.number) || (a.number == 0 && std::signbit(a.number)))
        return {};
    return static_cast<int>(a.number);
}

// Typed lowering for scalar methods. The target selects registers and stack slots.
struct ScalarValue {
    u32 type;
    string ir;
    bool fitsI64 = false; // Known finite and strictly below 2^63.
};

string llvmBytes(std::string_view value) {
    string result;
    for (unsigned char c : value) {
        if (c < 32 || c > 126 || c == '"' || c == '\\')
            result += std::format("\\{:02X}", c);
        else
            result += static_cast<char>(c);
    }
    return result;
}

constexpr u32 coreComObject = 0x10030, coreVariant = 0x10031;

struct FixedArray {
    u32 count = 1, bytes = 0;
};
constexpr u32 platformInt = abi::sdt_int_ptr;
constexpr u32 platformUInt = abi::sdt_ptr;
constexpr bool isSignedLongAddition(u32 left, u32 right) {
    return (left == abi::sdt_int64 && (right == abi::sdt_int || right == abi::sdt_int64)) ||
           (left == abi::sdt_int && right == abi::sdt_int64);
}
struct IrTypes {
    std::span<const abi::lib_info *const> libraries;
    config::TargetSpec target;
    bool isDynamicLink() const { return target.isDynamic(); }
    bool emitCodeViewDebug() const {
        return target.debug == config::SourceDebug::CodeView &&
               target.isDynamic() && target.isWindows();
    }
    const char *stackAlign() const { return (emitCodeViewDebug() && target.isX86()) ? "4" : "8"; }
    const char *userCallingConvention() const { return target.usesX86Stdcall() ? "x86_stdcallcc " : ""; }
    const char *callingConventionIr(edk::attrs::CallingConvention cc) const {
        if (target.isWindows() && cc == edk::attrs::CallingConvention::Vectorcall)
            return "x86_vectorcallcc ";
        if (!target.usesX86Stdcall()) return "";
        switch (cc) {
        case edk::attrs::CallingConvention::Cdecl:      return "";
        case edk::attrs::CallingConvention::Fastcall:   return "x86_fastcallcc ";
        case edk::attrs::CallingConvention::Thiscall:   return "x86_thiscallcc ";
        case edk::attrs::CallingConvention::Vectorcall: return "x86_vectorcallcc ";
        case edk::attrs::CallingConvention::Default:
        case edk::attrs::CallingConvention::Stdcall:
        default:
            return "x86_stdcallcc ";
        }
    }
    // Windows x86 下 fastcall (ECX/EDX) 与 vectorcall (ECX/EDX + XMM0..5) 需要按 MSVC ABI
    // 为对应形参/实参标注 `inreg` 属性；thiscall 由 LLVM 自动分配 ECX，x64/Linux/Android 无需标注。
    std::string decorateCallingConventionArgs(std::string_view argList,
                                              edk::attrs::CallingConvention cc) const {
        if (!target.usesX86Stdcall()) return std::string(argList);
        if (cc != edk::attrs::CallingConvention::Fastcall &&
            cc != edk::attrs::CallingConvention::Vectorcall) {
            return std::string(argList);
        }
        int gprUsed = 0;
        int xmmUsed = 0;
        auto needsInreg = [&](std::string_view ty) -> bool {
            if (ty == "ptr" || ty == "i32" || ty == "i16" || ty == "i8" || ty == "i1") {
                if (gprUsed < 2) { ++gprUsed; return true; }
                return false;
            }
            if (cc == edk::attrs::CallingConvention::Vectorcall &&
                (ty == "float" || ty == "double")) {
                if (xmmUsed < 6) { ++xmmUsed; return true; }
                return false;
            }
            return false;
        };
        std::string out;
        out.reserve(argList.size() + 32);
        int depth = 0;
        size_t start = 0;
        auto flush = [&](size_t end) {
            std::string_view item = argList.substr(start, end - start);
            while (!item.empty() && item.front() == ' ') item.remove_prefix(1);
            while (!item.empty() && item.back() == ' ') item.remove_suffix(1);
            if (item.empty()) return;
            if (!out.empty()) out += ", ";
            const size_t sp = item.find(' ');
            const std::string_view ty = (sp == std::string_view::npos) ? item : item.substr(0, sp);
            if (needsInreg(ty)) {
                out.append(ty);
                out += " inreg";
                if (sp != std::string_view::npos) out.append(item.substr(sp));
            } else {
                out.append(item);
            }
        };
        for (size_t i = 0; i < argList.size(); ++i) {
            const char ch = argList[i];
            if (ch == '(' || ch == '{' || ch == '[') ++depth;
            else if (ch == ')' || ch == '}' || ch == ']') --depth;
            else if (ch == ',' && depth == 0) {
                flush(i);
                start = i + 1;
            }
        }
        flush(argList.size());
        return out;
    }
    u32 libraryTranscodeCp(u16 library) const {
        if (!target.usesBoundaryTranscode() || library == 0 || library >= libraries.size() || !libraries[library])
            return 0u;
        const auto lang = libraries[library]->m_nLanguage;
        if (lang == abi::lang::utf8)
            return 0u;
        const unsigned cp = text::LibraryCodePage(lang);
        return (cp != 0u && cp != 65001u) ? static_cast<u32>(cp) : 0u;
    }
    static constexpr u32 boundaryEncodingCp(edk::attrs::BoundaryEncoding enc) {
        switch (enc) {
        case edk::attrs::BoundaryEncoding::Utf16: return 1200u;
        case edk::attrs::BoundaryEncoding::Gbk:   return 936u;
        case edk::attrs::BoundaryEncoding::Ansi:  return 0u;
        case edk::attrs::BoundaryEncoding::Utf8:  return 65001u;
        }
        return 65001u;
    }
    static string eventAdapterSuffix(u32 eventCp) {
        return eventCp ? std::format(".event.cp{}", eventCp) : string(".event");
    }
    const abi::lib_data_type_info *sdkTypeInfo(u32 type) const {
        const u32 lib = (type & ~0x20000000u) >> 16, idx = type & 0xffffu;
        if (!lib || lib > libraries.size() || !idx) return nullptr;
        const auto *info = libraries[lib-1];
        if (!info || !info->m_pDataType || int(idx) > info->m_nDataTypeCount) return nullptr;
        return &info->m_pDataType[idx-1];
    }
    // The numeric IDs of these two SDK types depend on which library table
    // they came from (the ERT win32 library uses 0x30030/0x30031, while the
    // legacy krnln table used 0x10030/0x10031).  Their layouts are special:
    // `对象` is an opaque { IUnknown*, data* } cell, not its two hidden
    // integer fields, and `变体型` has a native VariantStorage (16B x86 / 32B x64).
    // Scope detection strictly to krnln/win32 so third-party FNE types with
    // identical names are never hijacked, and decode m_szName using library language.
    static bool isCoreOrWin32Library(const abi::lib_info *info) {
        return info && info->m_szGuid &&
               (eobjparse::library_identity::matches(info->m_szGuid, abi::kCoreLibraryGuid) ||
                eobjparse::library_identity::matches(info->m_szGuid, abi::kWin32LibraryGuid));
    }
    bool isCoreSdkType(u32 type, u16 expectedIndex, std::string_view eg, std::string_view zh) const {
        const u32 clean = type & ~0x20000000u;
        const u32 lib = clean >> 16, idx = clean & 0xffffu;
        if (!lib || lib > libraries.size() || !idx)
            return false;
        const auto *info = libraries[lib - 1];
        if (!isCoreOrWin32Library(info))
            return false;
        if (!info->m_pDataType || int(idx) > info->m_nDataTypeCount)
            return clean == (0x10000u | expectedIndex);
        const auto *sdk = &info->m_pDataType[idx - 1];
        if (abi::HasFlag(sdk->m_dwState, abi::DataTypeState::Error))
            return false;
        if (idx == expectedIndex)
            return true;
        if (sdk->m_szEgName && std::string_view(sdk->m_szEgName) == eg)
            return true;
        if (sdk->m_szName && text::DecodeLibraryText(sdk->m_szName, info->m_nLanguage) == zh)
            return true;
        return false;
    }
    bool isCoreComObject(u32 type) const {
        return isCoreSdkType(type, static_cast<u16>(coreComObject & 0xffffu), "ComObject", "对象");
    }
    bool isCoreVariant(u32 type) const {
        return isCoreSdkType(type, static_cast<u16>(coreVariant & 0xffffu), "Variant", "变体型");
    }
    u32 resolveFontType(u32 defaultType = abi::kFontDataType) const {
        if (const auto *sdk = sdkTypeInfo(defaultType);
            sdk && !abi::HasFlag(sdk->m_dwState, abi::DataTypeState::Error) && sdk->m_nElementCount > 0)
            return defaultType;
        const u16 fontIdx = static_cast<u16>(abi::kFontDataType & 0xFFFFu);
        for (size_t i = 0; i < libraries.size(); ++i) {
            const auto *info = libraries[i];
            if (!isCoreOrWin32Library(info) || !info->m_pDataType || info->m_nDataTypeCount <= 0)
                continue;
            auto isFontDesc = [&](const abi::lib_data_type_info &dt) {
                if (abi::HasFlag(dt.m_dwState, abi::DataTypeState::Error) || dt.m_nElementCount <= 0)
                    return false;
                if (dt.m_szEgName &&
                    (std::string_view(dt.m_szEgName) == "font" || std::string_view(dt.m_szEgName) == "Font"))
                    return true;
                if (dt.m_szName && text::DecodeLibraryText(dt.m_szName, info->m_nLanguage) == "字体")
                    return true;
                return false;
            };
            if (fontIdx > 0 && int(fontIdx) <= info->m_nDataTypeCount) {
                const auto &dt = info->m_pDataType[fontIdx - 1];
                const bool unnamed = (!dt.m_szEgName || !*dt.m_szEgName) && (!dt.m_szName || !*dt.m_szName);
                if (!abi::HasFlag(dt.m_dwState, abi::DataTypeState::Error) && dt.m_nElementCount > 0 &&
                    (unnamed || isFontDesc(dt)))
                    return (static_cast<u32>(i + 1) << 16) | fontIdx;
            }
            for (int j = 0; j < info->m_nDataTypeCount; ++j) {
                if (isFontDesc(info->m_pDataType[j]))
                    return (static_cast<u32>(i + 1) << 16) | static_cast<u32>(j + 1);
            }
        }
        return defaultType;
    }
    static u32 sdkQualified(u32 type, u32 library) {
        return type && !(type >> 16) ? ((library + 1) << 16) | type : type;
    }
    u32 x86StackBytes(const program::Variable &v, bool sourceFrame = false) const {
        if (v.dimensions || (v.flags & (2 | 8))) return 4;
        const std::string_view t = scalarType(v.type);
        if (t == "%easy_any") return sourceFrame ? 4 : 12;
        return t == "double" || t == "i64" ? 8 : 4;
    }
    bool isCoreMenu(u32 type) const {
        return isCoreSdkType(type, 3u, "menu", "菜单");
    }
    bool windowUnitType(u32 type) const {
        if (type == 0x10003 || isCoreMenu(type)) return true; // 菜单 / SDK 窗口组件通用类型
        const auto *desc = sdkTypeInfo(type);
        return desc && abi::HasFlag(desc->m_dwState, abi::DataTypeState::WindowUnit);
    }
    static bool userRecord(u32 type) {
        return edk::ids::AssemblyKindOf(type) == edk::ids::AssemblyKind::Class || edk::ids::KindByte(type) == 0x41;
    }
    bool recordType(u32 type) const {
        if (userRecord(type)) return true;
        if (const auto *sdk = sdkTypeInfo(type))
            return !windowUnitType(type) &&
                   !abi::HasFlag(sdk->m_dwState, abi::DataTypeState::Enum | abi::DataTypeState::Error);
        return false;
    }

    const char *scalarType(u32 type) const {
        switch (type) {
        case 0: return "void";
        case abi::sdt_all: return "%easy_any";
        case platformInt:
        case platformUInt: return target.is64Bit() ? "i64" : "i32";
        case abi::sdt_byte: return "i8";
        case abi::sdt_uint16:
        case abi::sdt_short: return "i16";
        case abi::sdt_sub_ptr:
        case abi::sdt_text:
        case abi::sdt_bin: return "ptr";
        case abi::sdt_bool:
        case abi::sdt_uint32:
        case abi::sdt_int: return "i32";
        case abi::sdt_uint64:
        case abi::sdt_int64:
            return "i64";
        case abi::sdt_float: return "float";
        case abi::sdt_date_time:
        case abi::sdt_double: return "double";
        default:
            if (windowUnitType(type)) return "i64";
            if (const auto *sdk = sdkTypeInfo(type); sdk && abi::HasFlag(sdk->m_dwState, abi::DataTypeState::Enum))
                return "i32";
            if (recordType(type))
                return "ptr";
            throw Incomplete{};
        }
    }

    // On Win32 x86, Easy user/class methods match original e.exe's register return ABI:
    // float (小数型) returns in EAX (i32) and double/DateTime (双精度小数型/日期时间型)
    // return in EDX:EAX (i64), never pushing onto the 8-deep x87 FPU stack.
    // On x64/ARM64 (targetX64 == true), scalarType is used directly (XMM0/D0).
    bool x86RegisterFloatReturn(u32 type) const {
        return target.usesX86RegFloatReturn() && (type == abi::sdt_float || type == abi::sdt_double || type == abi::sdt_date_time);
    }
    const char *userReturnType(u32 type) const {
        if (target.usesX86RegFloatReturn()) {
            if (type == abi::sdt_float) return "i32";
            if (type == abi::sdt_double || type == abi::sdt_date_time) return "i64";
        }
        return scalarType(type);
    }

    bool indirectParam(const program::Variable &v) const {
        return (v.flags & (2 | 8)) || recordType(v.type) || ownedType(v.type);
    }
    static bool ownedType(u32 type) { return type == abi::sdt_text || type == abi::sdt_bin; }
    u32 irBytes(std::string_view ir) const {
        if (ir == "ptr") return target.pointerBytes();
        if (ir == "%easy_any") return 12;
        if (ir == "i64" || ir == "double") return 8;
        if (ir == "i8") return 1;
        if (ir == "i16") return 2;
        return 4;
    }
    // Packed record members reserve a DWORD for byte/short values. A scalar
    // array instead stores adjacent elements at their natural width.
    std::string_view fieldType(const program::Variable &f) const {
        const std::string_view ir = f.dimensions ? "ptr" : scalarType(f.type);
        return ir == "i8" || ir == "i16" ? "i32" : ir;
    }
    u32 debugFlags(u32 type, bool array, bool byRef = false) const {
        namespace wire = source_debug::wire;
        u32 flags = array ? wire::Array : 0;
        if (type == abi::sdt_text) flags |= wire::Text;
        else if (type == abi::sdt_bin) flags |= wire::Binary;
        else if (userRecord(type)) flags |= wire::Complex;
        else if (type == abi::sdt_sub_ptr || type == abi::sdt_all || recordType(type) || windowUnitType(type))
            flags |= wire::Complex | wire::ReadOnly;
        // A caller may pass a constant resource to a by-reference parameter.
        if (byRef && ownedType(type) && !array) flags |= wire::ReadOnly;
        return flags;
    }
    FixedArray fixedArray(u32 type, const std::vector<u32> &shape, u32 rank) const {
        if (shape.empty() || shape.size() != rank)
            throw Incomplete{};
        const u32 width = irBytes(scalarType(type));
        FixedArray result;
        const auto header = 4 * (rank + 1);
        for (auto bound : shape) {
            if (result.count && bound > (INT_MAX - header) / width / result.count)
                throw Incomplete{};
            result.count *= bound;
        }
        result.bytes = width * result.count;
        return result;
    }

};

string scalarName(u32 id) { return std::format("easy_method_{:08X}", id); }

inline bool isAsyncHandler(const program::Handler &h, const projection::Input &input) {
    if (!input.extendedAttributes) return false;
    auto checkScope = [&](u32 ownerId) -> std::optional<bool> {
        for (const auto *ea : input.extendedAttributes->FindForTarget(h.id, ownerId)) {
            if (edk::attrs::matches_attr_name("异步", "async", ea->name))
                return edk::attrs::parse_bool_attr_value(ea->value, true);
        }
        return std::nullopt;
    };
    if (auto v = checkScope(0)) return *v;
    if (auto v = checkScope(h.assembly)) return *v;
    return false;
}

inline bool isFallibleHandler(const program::Handler &h, const projection::Input &input) {
    if (!input.extendedAttributes) return false;
    auto checkScope = [&](u32 ownerId) -> std::optional<bool> {
        for (const auto *ea : input.extendedAttributes->FindForTarget(h.id, ownerId)) {
            if (edk::attrs::matches_attr_name("可错误", "fallible", ea->name))
                return edk::attrs::parse_bool_attr_value(ea->value, true);
        }
        return std::nullopt;
    };
    if (auto v = checkScope(0)) return *v;
    if (auto v = checkScope(h.assembly)) return *v;
    return false;
}

inline edk::attrs::CallingConvention handlerCallingConventionMode(const program::Handler &h,
                                                                  const projection::Input &input) {
    if (!input.extendedAttributes) return edk::attrs::CallingConvention::Default;
    auto checkScope = [&](u32 ownerId) -> std::optional<edk::attrs::CallingConvention> {
        for (const auto *ea : input.extendedAttributes->FindForTarget(h.id, ownerId)) {
            if (edk::attrs::matches_attr_name("调用约定", "calling_convention", ea->name)) {
                if (const auto cc = edk::attrs::try_parse_calling_convention(ea->value))
                    return *cc;
            }
        }
        return std::nullopt;
    };
    if (auto v = checkScope(0)) return *v;
    if (auto v = checkScope(h.assembly)) return *v;
    return edk::attrs::CallingConvention::Default;
}

inline edk::attrs::CallingConvention dllCallingConventionMode(u32 dllId,
                                                              const projection::Input &input) {
    if (!input.extendedAttributes) return edk::attrs::CallingConvention::Default;
    for (const auto *ea : input.extendedAttributes->FindForTarget(dllId, 0u)) {
        if (ea->targetKind != eobjparse::sections::AttrTargetKind::DllCommand)
            continue;
        if (edk::attrs::matches_attr_name("调用约定", "calling_convention", ea->name)) {
            if (const auto cc = edk::attrs::try_parse_calling_convention(ea->value))
                return *cc;
        }
    }
    return edk::attrs::CallingConvention::Default;
}

inline std::optional<bool> dllStaticLinkMode(u32 dllId, const projection::Input &input) {
    if (!input.extendedAttributes) return std::nullopt;
    for (const auto *ea : input.extendedAttributes->FindForTarget(dllId, 0u)) {
        if (ea->targetKind != eobjparse::sections::AttrTargetKind::DllCommand)
            continue;
        if (edk::attrs::matches_attr_name("静态调用", "static_link", ea->name)) {
            if (const auto v = edk::attrs::try_parse_bool_attr_value(ea->value, true))
                return *v;
        }
    }
    return std::nullopt;
}

inline bool hasStaticLibrarySuffix(std::string_view libList) noexcept {
    auto trim = [](std::string_view s) {
        while (!s.empty() && static_cast<unsigned char>(s.front()) <= 0x20u) s.remove_prefix(1);
        while (!s.empty() && static_cast<unsigned char>(s.back()) <= 0x20u) s.remove_suffix(1);
        return s;
    };
    auto endsWithCI = [](std::string_view s, std::string_view suf) {
        if (s.size() < suf.size()) return false;
        return edk::attrs::ascii_iequals(s.substr(s.size() - suf.size()), suf);
    };
    std::size_t pos = 0;
    while (pos <= libList.size()) {
        const std::size_t comma = libList.find(',', pos);
        const std::string_view item = trim(
            comma == std::string_view::npos ? libList.substr(pos) : libList.substr(pos, comma - pos));
        if (endsWithCI(item, ".lib") || endsWithCI(item, ".obj") ||
            endsWithCI(item, ".a")   || endsWithCI(item, ".o"))
            return true;
        if (comma == std::string_view::npos) break;
        pos = comma + 1;
    }
    return false;
}

#include "llvm/records.inc"

struct DebugPointEmit {
    u32 handler;
    u32 sourceOffset;
    string blockLabel;
    u32 flags;
};

struct DebugEmitState {
    u32 nextMetaId = 10;
    std::vector<u32> handlers;
    std::vector<DebugPointEmit> points;
    std::vector<EncodedProgram::DebugVariableMeta> argVariables;
    std::map<u32, u32> handlerSubprogramMeta;
    std::map<u32, u32> handlerLocMeta;
    std::map<u32, u32> handlerFileMeta;
    std::map<u32, u32> handlerLine;
    std::map<string, u32> fileMeta;
    std::map<std::pair<u32, u32>, u32> lexicalBlockFileMeta;
    std::map<std::tuple<u32, u32, u32>, u32> stmtLocMeta;
    string primaryFile = "easy_program.e";
    std::vector<string> metadataDefs;
    std::set<std::pair<u32, u32>> markedBreakpoints;

    static std::pair<string, string> splitFilePath(const string &path) {
        if (path.empty()) return {"easy_program.e", "."};
        const size_t sep = path.find_last_of("/\\");
        if (sep == string::npos) return {path, "."};
        string file = path.substr(sep + 1);
        string dir = path.substr(0, sep);
        if (file.empty()) return {path, "."};
        if (dir.empty()) dir = "/";
        else if (dir.size() == 2 && dir[1] == ':') dir.push_back(path[sep]);
        return {std::move(file), std::move(dir)};
    }

    static string formatDiFile(u32 metaId, const string &path) {
        const auto [file, dir] = splitFilePath(path);
        return std::format("!{} = !DIFile(filename: \"{}\", directory: \"{}\")",
                           metaId, llvmBytes(file), llvmBytes(dir));
    }

    void initFromSourceMap(const program::SourceMap *sourceMap, u32 mainHandlerId = 0) {
        if (!sourceMap) return;
        std::set<string> uniqueFiles;
        for (const auto &[_, loc] : sourceMap->declarations)
            if (loc.valid()) uniqueFiles.insert(loc.file);
        for (const auto &[_, loc] : sourceMap->statements)
            if (loc.valid()) uniqueFiles.insert(loc.file);
        if (uniqueFiles.empty()) return;
        string chosen = *uniqueFiles.begin();
        if (mainHandlerId) {
            if (const auto *mainLoc = sourceMap->findHandlerLocation(mainHandlerId)) {
                if (uniqueFiles.contains(mainLoc->file))
                    chosen = mainLoc->file;
            }
        }
        primaryFile = chosen;
        fileMeta.emplace(primaryFile, 1u);
        for (const auto &f : uniqueFiles) {
            if (f != primaryFile)
                (void)ensureFile(f);
        }
    }

    string primaryFileDef() const {
        return formatDiFile(1u, primaryFile);
    }

    u32 ensureFile(const string &path) {
        if (path.empty()) return 1u;
        if (auto it = fileMeta.find(path); it != fileMeta.end())
            return it->second;
        const u32 id = nextMetaId++;
        metadataDefs.push_back(formatDiFile(id, path));
        fileMeta.emplace(path, id);
        return id;
    }

    std::pair<u32, u32> ensureSubprogram(u32 handlerId, const string &symbolName,
                                         u32 fileMetaId = 1u, u32 line = 1u) {
        if (auto it = handlerSubprogramMeta.find(handlerId); it != handlerSubprogramMeta.end())
            return {it->second, handlerLocMeta.at(handlerId)};
        const u32 effectiveLine = line > 0 ? line : 1u;
        const u32 subId = nextMetaId++;
        const u32 locId = nextMetaId++;
        metadataDefs.push_back(std::format(
            "!{} = distinct !DISubprogram(name: \"{}\", scope: !{}, file: !{}, line: {}, type: !8, "
            "spFlags: DISPFlagDefinition, unit: !0)",
            subId, symbolName, fileMetaId, fileMetaId, effectiveLine));
        metadataDefs.push_back(std::format("!{} = !DILocation(line: {}, scope: !{})",
                                           locId, effectiveLine, subId));
        handlerSubprogramMeta.emplace(handlerId, subId);
        handlerLocMeta.emplace(handlerId, locId);
        handlerFileMeta.emplace(handlerId, fileMetaId);
        handlerLine.emplace(handlerId, effectiveLine);
        return {subId, locId};
    }

    u32 handlerFileMetaId(u32 handlerId) const {
        auto it = handlerFileMeta.find(handlerId);
        return it != handlerFileMeta.end() ? it->second : 1u;
    }

    u32 handlerStartLine(u32 handlerId) const {
        auto it = handlerLine.find(handlerId);
        return it != handlerLine.end() ? it->second : 1u;
    }

    u32 ensureLexicalBlockFile(u32 subId, u32 fileMetaId) {
        const auto key = std::pair{subId, fileMetaId};
        if (auto it = lexicalBlockFileMeta.find(key); it != lexicalBlockFileMeta.end())
            return it->second;
        const u32 id = nextMetaId++;
        metadataDefs.push_back(std::format(
            "!{} = !DILexicalBlockFile(scope: !{}, file: !{}, discriminator: 0)",
            id, subId, fileMetaId));
        lexicalBlockFileMeta.emplace(key, id);
        return id;
    }

    u32 ensureLocation(u32 scopeMetaId, u32 line, u32 col) {
        const auto key = std::tuple{scopeMetaId, line, col};
        if (auto it = stmtLocMeta.find(key); it != stmtLocMeta.end())
            return it->second;
        const u32 id = nextMetaId++;
        metadataDefs.push_back(std::format(
            "!{} = !DILocation(line: {}, column: {}, scope: !{})",
            id, line, col, scopeMetaId));
        stmtLocMeta.emplace(key, id);
        return id;
    }
};

} // namespace
} // namespace easyc::codegen::llvm_ir
