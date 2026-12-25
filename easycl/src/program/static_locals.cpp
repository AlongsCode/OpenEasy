#include "easyc/program/static_locals.hpp"
#include "easyc/program/declarations.hpp"

#include <cstddef>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>

#include "easyc/program/remap.hpp"
#include "eobjparse/program/token.hpp"
#include "easyc/program/types.hpp"
#include "easyc/util/reader.hpp"

namespace easyc::program {

namespace {

// 声明记录体头部：局部/参数/全局变量共用 [u32 类型][u16 标志][1 字节]。
// 第 7 字节是维数（0 = 非数组）；
// 原版 Declarations 的判据"记录体至少 7 字节"就是这三个字段的宽度。
#pragma pack(push, 1)
struct DeclarationBodyHeader {
    u32 type;
    u16 flags;
    u8 dimensions;
};
#pragma pack(pop)
static_assert(sizeof(DeclarationBodyHeader) == sizeof(u32) + sizeof(u16) + sizeof(u8),
              "声明记录体头部必须是 类型 + 标志 + 1 字节");

constexpr std::size_t kDeclarationTypeAt = offsetof(DeclarationBodyHeader, type);
constexpr std::size_t kDeclarationFlagsAt = offsetof(DeclarationBodyHeader, flags);
constexpr u32 kMinDeclarationBodyBytes = sizeof(DeclarationBodyHeader);
constexpr u16 kStaticLocalFlag = 0x0001;  // flags bit0 = 静态局部
// 原版只归一 flags 的 low byte（body[4]）：全局清 bit0..3，局部保留 bit0 再清 bit1..3。
constexpr u16 kGlobalFlagsMask = 0xFFF0;
constexpr u16 kLocalFlagsMask = 0xFFF1;
constexpr u32 kStaticLocalIdMask = 0x0FFFFFFF;  // 原版 row.id &= 0x0fffffff

// 语句流 token 的固定宽度（tag + 负载），按负载字段的宽度算，不写裸常数。
constexpr std::size_t kTokenTagBytes = sizeof(u8);
constexpr std::size_t kNumberPayloadBytes = sizeof(u64);  // 数字/日期时间/64 位整数/库类型元素的 8 字节负载
constexpr std::size_t kNumberTokenBytes = kTokenTagBytes + kNumberPayloadBytes;
constexpr std::size_t kBooleanTokenBytes = kTokenTagBytes + sizeof(u16);  // 逻辑字面量
constexpr std::size_t kTagWithIdBytes = kTokenTagBytes + sizeof(u32);  // 引用链根 / 常量/指针/下标 / 库类型元素
constexpr std::size_t kMemberAccessBytes = kTokenTagBytes + 2 * sizeof(u32);  // 成员号 + 成员所属上下文
// 原版 Call 布局：调用前缀 8 字节（命令 id + 库号 + 标志）+ 两段 CArchive 文本。
constexpr std::size_t kCallPrefixBytes = 2 * sizeof(u32);
constexpr std::size_t kCallTextSegments = 2;
// 集合头：[N × u32 id][N × u32 记录偏移]。
constexpr std::size_t kDeclarationHeaderEntryBytes = 2 * sizeof(u32);
// 原版 StaticReferences 的嵌套上限。
constexpr u32 kMaxNestingDepth = 64;

Diagnostic Error(std::string code, std::string message) {
    return MakeError(std::move(code), std::move(message));
}

std::string HexId(u32 id) {
    char text[16] = {};
    std::snprintf(text, sizeof(text), "0x%08X", id);
    return text;
}

void WriteU16(edk::bytes& bytes, std::size_t at, u16 value) {
    for (std::size_t i = 0; i < sizeof(value); ++i)
        bytes[at + i] = static_cast<u8>((value >> (8 * i)) & 0xFFu);
}

void WriteU32(edk::bytes& bytes, std::size_t at, u32 value) {
    for (std::size_t i = 0; i < sizeof(value); ++i)
        bytes[at + i] = static_cast<u8>((value >> (8 * i)) & 0xFFu);
}

edk::bytes::view ViewOf(const edk::bytes& bytes) {
    return edk::bytes::view(bytes);
}

edk::bytes CopyBytes(edk::bytes::view view) {
    edk::bytes bytes;
    if (!view.empty())
        bytes.append(view.data(), view.size());
    return bytes;
}

// 声明集合载荷 [id×N][offset×N][记录…]，记录 = [u32 长度][体]（表 C 与局部变量集合同一格式）。
// 对应原版 Declarations（project_preparation.cpp:23-40）。
}  // namespace

void DeclarationRow::SetType(u32 type) {
    WriteU32(body, kDeclarationTypeAt, type);
}

std::expected<std::vector<DeclarationRow>, Diagnostic> ReadDeclarations(
    edk::bytes::view blob, std::size_t count, std::string_view what) {
    const std::size_t headerBytes = count * kDeclarationHeaderEntryBytes;
    if (headerBytes > blob.size())
        return std::unexpected(Error("P0070", std::string(what) + "：声明集合头超出载荷（" +
                                                 std::to_string(count) + " 条）"));
    std::vector<DeclarationRow> rows;
    rows.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        const std::string where =
            std::string(what) + "第 " + std::to_string(index + 1) + " 条：";
        const std::size_t offset = ReadU32At(blob, (count + index) * sizeof(u32));
        if (offset > blob.size() - headerBytes)
            return std::unexpected(Error("P0070", where + "记录偏移越界"));
        const std::size_t record = headerBytes + offset;
        if (record + sizeof(u32) > blob.size())
            return std::unexpected(Error("P0070", where + "记录头越界"));
        const u32 bodyBytes = ReadU32At(blob, record);
        const std::size_t bodyStart = record + sizeof(u32);
        std::size_t effectiveBodyBytes = bodyBytes;
        if (bodyBytes > blob.size() - bodyStart) {
            // 与 eobjparse::sections::DecodeVariables 对齐：兼容旧版 e.exe 写入含 4 字节前缀的总长或脏长度。
            if (blob.size() - bodyStart < kMinDeclarationBodyBytes)
                return std::unexpected(Error("P0070", where + "记录体长度不合法"));
            const u8 dim = blob[bodyStart + 6u];
            const std::size_t specSize =
                dim <= 200u ? (1u + 4u * static_cast<std::size_t>(dim)) : 5u;
            const std::size_t nameStart = bodyStart + 6u + specSize;
            if (nameStart >= blob.size())
                return std::unexpected(Error("P0070", where + "记录体长度不合法"));
            std::size_t scan = nameStart;
            while (scan < blob.size() && blob[scan] != 0)
                ++scan;
            if (scan >= blob.size())
                return std::unexpected(Error("P0070", where + "记录体长度不合法"));
            std::size_t afterName = scan + 1u;
            std::size_t bodyEndFallback = afterName;
            if (afterName < blob.size()) {
                std::size_t rscan = afterName;
                while (rscan < blob.size() && blob[rscan] != 0)
                    ++rscan;
                if (rscan < blob.size())
                    bodyEndFallback = rscan + 1u;
            }
            effectiveBodyBytes = bodyEndFallback - bodyStart;
        }
        if (effectiveBodyBytes < kMinDeclarationBodyBytes)
            return std::unexpected(Error("P0070", where + "记录体长度不合法"));
        DeclarationRow row;
        row.id = ReadU32At(blob, index * sizeof(u32));
        row.body.assign(blob.data() + bodyStart, effectiveBodyBytes);
        rows.push_back(std::move(row));
    }
    return rows;
}

// 对应原版 DeclarationBlob（project_preparation.cpp:41-51）：[ids][offsets][记录]。
edk::bytes BuildDeclarationBlob(const std::vector<DeclarationRow>& rows) {
    edk::bytes blob;
    blob.resize(rows.size() * kDeclarationHeaderEntryBytes);  // 新增部分为 0
    std::size_t recordOffset = 0;
    for (std::size_t index = 0; index < rows.size(); ++index) {
        WriteU32(blob, index * sizeof(u32), rows[index].id);
        WriteU32(blob, (rows.size() + index) * sizeof(u32),
                 static_cast<u32>(recordOffset));
        const std::size_t lengthAt = blob.size();
        blob.resize(lengthAt + sizeof(u32));
        WriteU32(blob, lengthAt, static_cast<u32>(rows[index].body.size()));
        blob.append(rows[index].body);
        recordOffset += sizeof(u32) + rows[index].body.size();
    }
    return blob;
}

namespace {

struct NormalizedDeclaration {
    u32 type = 0;
    u16 flags = 0;
};

// 原版 PrepareStaticLocals 第 1 步：缺类型补 SDT_INT，标志按全局/局部掩码归一。
// body 长度已由 ReadDeclarations 保证 ≥ 7 字节。
NormalizedDeclaration NormalizeDeclaration(DeclarationRow& row, u16 flagsMask) {
    const edk::bytes::view body = ViewOf(row.body);
    NormalizedDeclaration normalized;
    normalized.type = ReadU32At(body, kDeclarationTypeAt);
    if (normalized.type == 0) {
        normalized.type = TypeId(BuiltinType::Int);
        row.SetType(normalized.type);
    }
    normalized.flags = static_cast<u16>(ReadU16At(body, kDeclarationFlagsAt) & flagsMask);
    WriteU16(row.body, kDeclarationFlagsAt, normalized.flags);
    return normalized;
}

// 语句流里的引用改写（原版 project_preparation.cpp:130-224 的 StaticReferences）。
//
// 静态局部变量在语句流里表现为 0x38 引用链：[0x38][u32 声明 id][修饰…][0x37]。
// 只有调用/分支/循环类语句带"调用前缀 + 目标位 + 参数表"，所以只从这些语句的偏移出发，
// 按同样的布局推进，把遇到的所有 0x38 引用里的声明 id 换成映射后的 id。
// 只改语句流（blobs[5]）本身；偏移表/引用表原版不动。
class ReferenceRewriter {
public:
    ReferenceRewriter(edk::bytes& code, const IdMap& mapping, bool module = false, bool imported = false,
                      bool inClass = false)
        : code_(code),
          view_(code.data(), code.size()),
          mapping_(mapping),
          module_(module),
          imported_(imported),
          inClass_(inClass) {}

    std::expected<void, Diagnostic> RewriteStream() {
        // Compiled EC handlers can omit the line table but keep the entire token stream.
        for (std::size_t at = 0; at < view_.size();) {
            const u8 tag = view_[at++];
            if (StartsCallLayout(tag) || tag == eobjparse::program::TokenByte(eobjparse::program::Token::CallExpression)) {
                if (!ParseCall(at, 0, at))
                    return std::unexpected(std::move(error_));
            }
        }
        return {};
    }

    std::expected<void, Diagnostic> Rewrite(edk::bytes::view statementOffsets) {
        for (std::size_t at = 0; at + sizeof(u32) <= statementOffsets.size();
             at += sizeof(u32)) {
            const std::size_t statement = ReadU32At(statementOffsets, at);
            u8 tag = 0;
            if (!Byte(statement, tag))
                return std::unexpected(std::move(error_));
            if (!StartsCallLayout(tag))
                continue;
            std::size_t next = 0;
            if (!ParseCall(statement + 1, 0, next))
                return std::unexpected(std::move(error_));
        }
        return {};
    }

private:
    bool Raise(std::string message, std::size_t at) {
        error_ = Error("P0071", "语句流引用改写失败：" + std::move(message) +
                                    "（偏移 " + std::to_string(at) + "）");
        return false;
    }

    bool Need(std::size_t at, std::size_t bytes) {
        if (at > view_.size() || bytes > view_.size() - at)
            return Raise("越界", at);
        return true;
    }

    bool Byte(std::size_t at, u8& value) {
        if (!Need(at, 1))
            return false;
        value = view_[at];
        return true;
    }

    bool Word(std::size_t at, u32& value) {
        if (!Need(at, sizeof(u32)))
            return false;
        value = ReadU32At(view_, at);
        return true;
    }

    bool PatchWord(std::size_t at, u32 value) {
        if (!Need(at, sizeof(u32)))
            return false;
        WriteU32(code_, at, value);
        return true;
    }

    // 原版只从这 6 种语句 tag 出发（语句后面跟"调用前缀 + 目标位 + 参数"）。
    static bool StartsCallLayout(u8 tag) {
        switch (static_cast<eobjparse::program::Token>(tag)) {
            case eobjparse::program::Token::CallStatement:
            case eobjparse::program::Token::IfStatement:
            case eobjparse::program::Token::IfTrueStatement:
            case eobjparse::program::Token::CaseStatement:
            case eobjparse::program::Token::LoopBegin:
            case eobjparse::program::Token::LoopTail:
                return true;
            default:
                return false;
        }
    }

    // 目标位：0x36 = 无目标（1 字节）；0x38 = 引用链 [u32 声明 id] + 修饰 + 0x37。
    bool ParseTarget(std::size_t at, u32 depth, std::size_t& next) {
        if (depth > kMaxNestingDepth)
            return Raise("引用链嵌套过深", at);
        u8 tag = 0;
        if (!Byte(at, tag))
            return false;
        if (tag == eobjparse::program::TokenByte(eobjparse::program::Token::NoCallTarget)) {
            next = at + 1;
            return true;
        }
        if (tag != eobjparse::program::TokenByte(eobjparse::program::Token::ReferenceBegin))
            return Raise("引用链不是 0x38", at);
        u32 id = 0;
        if (!Word(at + 1, id) || !PatchWord(at + 1, mapping_.Apply(id)))
            return false;
        at += kTagWithIdBytes;  // 0x38 + u32 声明 id
        for (;;) {
            if (!Byte(at, tag))
                return false;
            if (tag == eobjparse::program::TokenByte(eobjparse::program::Token::ReferenceEnd)) {
                next = at + 1;
                return true;
            }
            if (tag == eobjparse::program::TokenByte(eobjparse::program::Token::CallExpression) ||
                tag == eobjparse::program::TokenByte(eobjparse::program::Token::CallExpressionVariant)) {
                if (!ParseCall(at + 1, depth + 1, at))
                    return false;
            } else if (tag == eobjparse::program::TokenByte(eobjparse::program::Token::ReferenceBegin)) {
                if (!ParseTarget(at, depth + 1, at))
                    return false;
            } else if (tag == eobjparse::program::TokenByte(eobjparse::program::Token::MemberAccess) ||
                       tag == eobjparse::program::TokenByte(eobjparse::program::Token::IntegerArrayIndex)) {
                const std::size_t bytes = tag == eobjparse::program::TokenByte(eobjparse::program::Token::MemberAccess)
                                              ? kMemberAccessBytes
                                              : kTagWithIdBytes;
                if (!Need(at, bytes))
                    return false;
                if (module_ && tag == eobjparse::program::TokenByte(eobjparse::program::Token::MemberAccess)) {
                    WriteU32(code_, at + 1, mapping_.Apply(ReadU32At(view_, at + 1)));
                    WriteU32(code_, at + 5, mapping_.Type(ReadU32At(view_, at + 5)));
                }
                at += bytes;
            } else if ((tag >= eobjparse::program::TokenByte(eobjparse::program::Token::CallExpressionVariant) &&
                        tag <= eobjparse::program::TokenByte(eobjparse::program::Token::NoCallTarget)) ||
                       tag == eobjparse::program::TokenByte(eobjparse::program::Token::ArrayIndexBegin)) {
                ++at;
            } else {
                return Raise("未知的引用链修饰", at);
            }
        }
    }

    // 表达式 token：变量引用、嵌套调用、数组字面量、字面量（按固定宽度跳过）。
    bool ParseExpression(std::size_t at, u32 depth, std::size_t& next) {
        if (depth > kMaxNestingDepth)
            return Raise("表达式嵌套过深", at);
        u8 tag = 0;
        if (!Byte(at, tag))
            return false;
        if (tag == eobjparse::program::TokenByte(eobjparse::program::Token::VariableReference))
            return ParseTarget(at + 1, depth + 1, next);
        if (tag == eobjparse::program::TokenByte(eobjparse::program::Token::CallExpression) ||
            tag == eobjparse::program::TokenByte(eobjparse::program::Token::CallExpressionVariant))
            return ParseCall(at + 1, depth + 1, next);
        if (tag == eobjparse::program::TokenByte(eobjparse::program::Token::ArrayLiteralBegin)) {
            std::size_t cursor = at + 1;
            for (;;) {
                u8 elementTag = 0;
                if (!Byte(cursor, elementTag))
                    return false;
                if (elementTag == eobjparse::program::TokenByte(eobjparse::program::Token::ArrayLiteralEnd)) {
                    next = cursor + 1;
                    return true;
                }
                if (!ParseExpression(cursor, depth + 1, cursor))
                    return false;
            }
        }
        std::size_t bytes = kTokenTagBytes;  // 原版默认：未知 token 按单字节跳过
        if (tag == eobjparse::program::TokenByte(eobjparse::program::Token::TextLiteral)) {
            u32 textBytes = 0;
            if (!Word(at + 1, textBytes) || !Need(at + 5, textBytes))
                return false;
            bytes = kTokenTagBytes + sizeof(u32) + textBytes;
        } else if (tag == eobjparse::program::TokenByte(eobjparse::program::Token::NumberLiteral) ||
                   tag == eobjparse::program::TokenByte(eobjparse::program::Token::UInt64Literal) ||
                   tag == eobjparse::program::TokenByte(eobjparse::program::Token::DateTimeLiteral) ||
                   tag == eobjparse::program::TokenByte(eobjparse::program::Token::SdkTypeElement)) {
            bytes = kNumberTokenBytes;
        } else if (tag == eobjparse::program::TokenByte(eobjparse::program::Token::BooleanLiteral)) {
            bytes = kBooleanTokenBytes;
        } else if (tag >= eobjparse::program::TokenByte(eobjparse::program::Token::ProjectConstant) &&
                   tag <= eobjparse::program::TokenByte(eobjparse::program::Token::SubprogramAddress)) {
            bytes = kTagWithIdBytes;  // 0x1B/0x1C/0x1E；0x1D（变量引用）已在上面返回
        }
        if (!Need(at, bytes))
            return false;
        if (module_) {
            if (tag == eobjparse::program::TokenByte(eobjparse::program::Token::ProjectConstant) || tag == eobjparse::program::TokenByte(eobjparse::program::Token::SubprogramAddress))
                WriteU32(code_, at + 1, mapping_.Apply(ReadU32At(view_, at + 1)));
            if (tag == eobjparse::program::TokenByte(eobjparse::program::Token::SdkTypeElement))
                WriteU32(code_, at + 1, mapping_.Type(ReadU32At(view_, at + 1)));
            if (tag == eobjparse::program::TokenByte(eobjparse::program::Token::LibraryConstant)) {
                const auto slot = ReadU16At(view_, at + 1);
                if (slot)
                    WriteU16(code_, at + 1, mapping_.Library(slot - 1) + 1);
            }
        }
        next = at + bytes;
        return true;
    }

    // 调用布局：[8 字节前缀][u32 长 + 文本]×2[目标位][参数…][0x01]。
    bool ParseCall(std::size_t at, u32 depth, std::size_t& next) {
        if (depth > kMaxNestingDepth)
            return Raise("调用嵌套过深", at);
        if (!Need(at, kCallPrefixBytes))
            return false;
        if (module_) {
            const auto slot = ReadU16At(view_, at + 4);
            if (slot == 0xfffe || slot == 0xfffd) {
                WriteU32(code_, at, mapping_.Apply(ReadU32At(view_, at)));
                // 类方法内的 0xFFFE 调用 bit4 (0x10) 表示显式基类非虚调用（基类.方法），
                // 导入重定位时必须保留，否则派生类重写方法内调用基类同名方法会变成虚调用导致无限递归栈溢出。
                if (imported_ && (slot == 0xfffd || !inClass_))
                    WriteU16(code_, at + 6, ReadU16At(view_, at + 6) & ~0x10);
            } else if (slot < 0xfffc)
                WriteU16(code_, at + 4, mapping_.Library(slot));
        }
        std::size_t cursor = at + kCallPrefixBytes;
        for (std::size_t text = 0; text < kCallTextSegments; ++text) {
            u32 bytes = 0;
            if (!Word(cursor, bytes))
                return false;
            cursor += sizeof(u32);
            if (!Need(cursor, bytes))
                return false;
            cursor += bytes;
        }
        if (!ParseTarget(cursor, depth + 1, cursor))
            return false;
        for (;;) {
            u8 tag = 0;
            if (!Byte(cursor, tag))
                return false;
            if (tag == eobjparse::program::TokenByte(eobjparse::program::Token::ArgumentsEnd)) {
                next = cursor + 1;
                return true;
            }
            if (!ParseExpression(cursor, depth + 1, cursor))
                return false;
        }
    }

    edk::bytes& code_;
    edk::bytes::view view_;
    const IdMap& mapping_;
    bool module_, imported_, inClass_;
    Diagnostic error_;
};

}  // namespace

std::expected<void, Diagnostic> MaterializeHandlerReferences(
    Handler& handler, std::shared_ptr<const IdMap>& idMap, bool imported) {
    if (!idMap)
        return {};
    auto statements = CopyBytes(handler.code.statements);
    const bool inClass = edk::ids::AssemblyKindOf(handler.assembly) == edk::ids::AssemblyKind::Class;
    ReferenceRewriter rewriter(statements, *idMap, true, imported, inClass);
    auto result = rewriter.RewriteStream();
    if (result) {
        handler.code.statements = std::move(statements);
        idMap.reset();
    }
    return result;
}

std::expected<void, Diagnostic> MaterializeHandlerReferences(
    ProgramModel& model, Handler& handler, bool imported) {
    auto it = model.handlerIdMaps.find(handler.id);
    if (it == model.handlerIdMaps.end())
        return {};
    auto result = MaterializeHandlerReferences(handler, it->second, imported);
    if (result && !it->second)
        model.handlerIdMaps.erase(it);
    return result;
}

std::expected<StaticLocalsMigration, Diagnostic> PrepareStaticLocals(const ProgramModel& model) {
    StaticLocalsMigration result;
    result.program = model;
    result.stats.globalsBefore = model.globals.size();

    // 1) 全局变量集合：缺类型补 SDT_INT，flags &= 0xF0。
    auto globals = ReadDeclarations(model.globalVariablesRaw, model.globals.size(), "全局变量");
    if (!globals)
        return std::unexpected(globals.error());
    std::vector<GlobalVariable> globalEntries = model.globals;
    for (std::size_t index = 0; index < globals->size(); ++index) {
        const NormalizedDeclaration normalized =
            NormalizeDeclaration((*globals)[index], kGlobalFlagsMask);
        globalEntries[index].type = normalized.type;
        globalEntries[index].flags = normalized.flags;
    }

    // 2) 逐个子程序：归一声明、搬静态局部到全局集合最前面、改写语句流引用。
    for (std::size_t handlerIndex = 0; handlerIndex < model.handlers.size(); ++handlerIndex) {
        const Handler& input = model.handlers[handlerIndex];
        auto rows = ReadDeclarations(input.localsRaw, input.localCount, "子程序局部变量");
        if (!rows)
            return std::unexpected(rows.error());
        if (rows->size() != input.localVariables.size())
            return std::unexpected(Error(
                "P0070", "子程序 " + HexId(input.id) + " 的局部变量声明集合有 " +
                              std::to_string(rows->size()) + " 条记录，但只解码出 " +
                              std::to_string(input.localVariables.size()) + " 条"));

        std::vector<DeclarationRow> keptRows;
        std::vector<Variable> keptLocals;
        IdMap mapping;
        for (std::size_t index = 0; index < rows->size(); ++index) {
            DeclarationRow row = std::move((*rows)[index]);
            Variable variable = input.localVariables[index];
            // 合并模块时类型已按程序集 ID 和支持库槽位重映射。
            row.SetType(variable.type);
            const NormalizedDeclaration normalized = NormalizeDeclaration(row, kLocalFlagsMask);
            variable.type = normalized.type;
            variable.flags = normalized.flags;
            if ((normalized.flags & kStaticLocalFlag) == 0) {
                keptLocals.push_back(std::move(variable));
                keptRows.push_back(std::move(row));
                continue;
            }
            // 静态局部：id 去掉高 4 位作用域，记录体原样搬到全局集合最前面（原版 insert(begin)）。
            mapping.Add(row.id, row.id & kStaticLocalIdMask);
            row.id &= kStaticLocalIdMask;
            GlobalVariable moved;
            moved.id = row.id;
            moved.type = normalized.type;
            moved.flags = normalized.flags;
            moved.dimensions = variable.dimensions;
            moved.arrayBounds = variable.arrayBounds;
            moved.name = std::move(variable.name);
            globals->insert(globals->begin(), std::move(row));
            globalEntries.insert(globalEntries.begin(), std::move(moved));
            ++result.stats.movedLocals;
        }

        Handler& handler = result.program.handlers[handlerIndex];
        handler.localsRaw = BuildDeclarationBlob(keptRows);
        handler.localCount = static_cast<u32>(keptRows.size());
        handler.localVariables = std::move(keptLocals);
        if (mapping.Size() != 0) {
            // 深拷贝一份语句流再改写（CopyBytes 新分配块，静态重写器读的 view_ 才不会被
            // 大块 bytes 的写时复制换掉）。
            edk::bytes statements = CopyBytes(input.code.statements);
            ReferenceRewriter rewriter(statements, mapping);
            auto rewritten = input.code.statementOffsets.empty() ? rewriter.RewriteStream()
                                                                 : rewriter.Rewrite(input.code.statementOffsets);
            if (!rewritten)
                return std::unexpected(rewritten.error());
            handler.code.statements = std::move(statements);
            ++result.stats.rewrittenHandlers;
        }
    }

    // 3) 重建全局变量集合。
    result.program.globals = std::move(globalEntries);
    result.program.storedGlobalVariableCount = static_cast<u32>(result.program.globals.size());
    result.program.globalVariablesRaw = BuildDeclarationBlob(*globals);
    result.stats.globalsAfter = result.program.globals.size();
    return result;
}

}  // namespace easyc::program
