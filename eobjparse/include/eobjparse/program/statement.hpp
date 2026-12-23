#pragma once

// 子程序二进制语句流（blob[5]）、块嵌套配对表（blob[1]）与 3 张依赖引用表
// （blob[2] 调用引用表、blob[3] 变量引用表、blob[4] 常量引用表）的跨平台结构化解码、
// 编码与 5 表重建接口（零 Win32 依赖）。
//
// 语句流二进制格式（已对照原版 e.exe:0x4EBB20 / 0x4EBD60 / 0x4EBCF0 / 0x4EBE10 核实）：
//   调用类语句 = tag(1) + CallPrefix(12) + 第一段文本 + [u32 第二段长度 + 第二段文本]
//                + 目标位（0x36 无接收者，或 0x38..0x37 引用链）+ 参数列表（以 0x01 结束）
//   引用链     = 0x38 + u32 声明 ID + 修饰* + 0x37
//                修饰包括：0x39 + u32 成员号 + u32 所属类型（成员/属性访问）
//                          0x3A + 下标表达式（0x3B + u32 常量下标 / 0x38 引用链 / 0x21 嵌套调用）
//                          调用结果作链根：0x38 + u32 0x0500FFFE + 0x3A + 0x21 + 调用体
//   参数位置的变量引用外层多包一层 0x1D（紧跟 0x38 起的引用链）。

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "eobjparse/program/handler_blocks.hpp"
#include "eobjparse/program/token.hpp"
#include "eobjparse/text.hpp"
#include "eobjparse/types.hpp"

namespace eobjparse::program {

// 调用语句固定前缀（紧跟语句/表达式 tag 之后，固定 12 字节）。
#pragma pack(push, 1)
struct CallPrefix {
    u32 command;         // +0 命令号（用户子程序/DLL 命令时为声明 ID；支持库命令时为命令索引）
    u16 library;         // +4 库槽号（0xFFFC..0xFFFF 为特殊族，见 CallLibrary）
    u16 flags;           // +6 标志位（bit0=展开子行索引，bit3=计数注释/缩略程序块，bit5=已屏蔽/注释，bit6=待预编译文本）
    u32 firstTextBytes;  // +8 第一段文本的字节长度
};
#pragma pack(pop)

static_assert(sizeof(CallPrefix) == kCallPrefixSize);
static_assert(kCallCommandOffset == kCallTagSize + offsetof(CallPrefix, command));
static_assert(kCallLibraryOffset == kCallTagSize + offsetof(CallPrefix, library));
static_assert(kCallFlagsOffset == kCallTagSize + offsetof(CallPrefix, flags));
static_assert(kCallFirstTextLenOffset == kCallTagSize + offsetof(CallPrefix, firstTextBytes));
static_assert(kCallFirstTextDataOffset == kCallTagSize + sizeof(CallPrefix));
static_assert(kCallPrefixLibraryOffset == offsetof(CallPrefix, library));
static_assert(kCallPrefixFlagsOffset == offsetof(CallPrefix, flags));
static_assert(kCallPrefixTextLenOffset == offsetof(CallPrefix, firstTextBytes));
static_assert(kCallPrefixSecondLenBase == sizeof(CallPrefix));
static_assert(kCallPrefixTargetBase == sizeof(CallPrefix) + sizeof(u32));
static_assert(kCallFixedHeaderBytes == kCallTagSize + sizeof(CallPrefix) + sizeof(u32));

// 表达式 / 参数 / 引用链节点。
// 引用链按“根 + 访问器列表（accessors）”表达：
//   根为 Kind::Variable（变量/组件）或 Kind::Call（调用结果占位根 0x0500FFFE 展开）；
//   accessors 按出现顺序存放 Kind::Member（成员/属性）或 Kind::Index（数组下标）。
struct Argument {
    enum class Kind {
        None,       // 无目标（调用语句无接收者）
        Empty,      // 空参数（0x16，或 19 字节 0x21 空调用占位）
        Number,     // 数值字面量（0x17）或整数常量下标（0x3B）
        Boolean,    // 逻辑型字面量（0x18）
        Text,       // 文本型字面量（0x1A）
        DateTime,   // 日期时间型字面量（0x19）
        UInt64,     // 64 位无符号整数字面量（0x24）
        Constant,   // 工程常量（0x1B）/ 库常量（0x1C）/ 子程序指针（0x1E）
        Variable,   // 引用链根（id = 声明 ID），accessors 为后续访问链
        Member,     // 引用链成员/属性访问（id = 成员号，owner = 所属类型 ID）
        Index,      // 引用链数组下标访问（args[0] 为下标表达式）
        Call,       // 嵌套调用表达式（0x21 / 0x22）
        Other,      // 数组字面量（0x1F..0x20）、SDK 类型元素（0x23）或未识别令牌
        ByteSet,    // 展开后的字节集字面量（text 保存精确原始字节，允许内嵌 NUL）
    };

    [[nodiscard]] bool IsAbsent() const noexcept;

    Kind kind = Kind::Other;
    u8 token = 0;       // 原始令牌字节（用于区分 0x1B 工程常量 / 0x1C 库常量 / 0x1E 子程序指针等）
    std::string text;   // 格式化显示文本或解码后的 UTF-8 文本值
    double number = 0.0; // Number/DateTime 保存原始 8 字节 double 位值；Boolean 为 0.0/1.0
    u32 id = 0;         // 变量/常量/子程序声明 ID，或 Member 的成员号
    u32 owner = 0;      // Member 或 0x23 SDK 类型元素的所属类型 ID
    u32 command = 0;    // 嵌套调用的命令号或子程序/DLL 声明 ID
    u16 library = 0;    // 嵌套调用的库槽号
    u32 span = 0;       // 在语句流中占用的字节数
    std::vector<Argument> args;       // Call 的实参列表；Index 的下标表达式；数组字面量元素
    std::vector<Argument> accessors;  // Variable / Call 链根之后的成员与下标访问器序列
    std::vector<Argument> receiver;   // 嵌套 Call 的接收者（0 或 1 项，即 `对象.方法(...)` 的对象）
    u32 callOffset = 0;               // 嵌套 Call 在语句流中的字节偏移
    u64 integer = 0;                  // UInt64 字面量的原始 64 位整数值
    u16 callFlags = 0;                // 嵌套 Call 的 CallPrefix::flags
    std::optional<u16> sdkReserved;   // 供上层语义/降级阶段绑定的保留字段
};

// 单条解码后的语句记录。
struct Statement {
    void RebaseOffsets(u32 base) noexcept;

    u32 offset = 0;          // 语句在 statements 流中的字节偏移
    u8 tag = 0;              // 语句起始令牌字节
    u32 span = 0;            // 语句占用的总字节数
    bool hasCall = false;    // 是否包含调用前缀（CallStatement/If/IfTrue/Case/Loop 等）
    u32 command = 0;         // 调用命令号或目标声明 ID
    u16 library = 0;         // 调用库槽号
    u16 flags = 0;           // CallPrefix::flags
    std::string firstText;   // 第一段 UTF-8 文本（如未解析文本语句）
    std::string secondText;  // 第二段 UTF-8 文本（行尾备注/注释）
    Argument receiver;       // 调用接收者（无接收者时为 Kind::None）
    std::vector<Argument> arguments;
    std::optional<u16> sdkReserved;
};

// 语句块树节点（如果/如果真/判断/循环包含子节点，其余为叶子节点）。
struct StatementNode {
    u32 statementIndex = 0;
    std::vector<StatementNode> children;
};

// 按行偏移容错解码结果（单行损坏不影响其余行）。
struct LineStatements {
    std::vector<Statement> statements;
    std::vector<Diagnostic> failures;
};

// ============================================================================
// 3 张依赖引用表（blob[2] / blob[3] / blob[4]）的结构化模型
// ============================================================================

// 调用引用表（blob[2]）的引用类型。
enum class CallReferenceKind : u8 {
    UserSubprogram    = 1, // 调用户子程序（library == 0xFFFE，command 为子程序 ID）
    DllCommand        = 2, // 调 DLL 命令（library == 0xFFFD，command 为 DLL 命令 ID）
    SubprogramAddress = 3, // 取子程序地址（token == 0x1E，紧跟 u32 子程序 ID）
    LibraryCommand    = 4, // 指向支持库/特殊调用语句（非标准但可明确识别）
    Unknown           = 0, // 偏移越界或所指字节非已知调用令牌
};

struct CallReference {
    u32 streamOffset = 0;                        // 原始存储在 blob[2] 中的 statements 字节偏移
    CallReferenceKind kind = CallReferenceKind::Unknown;
    u8 token = 0;                                // 偏移处的令牌字节（0x6A..0x71 / 0x21 / 0x22 / 0x1E）
    u16 library = 0;                             // 调用库槽号（SubprogramAddress 为 0xFFFE）
    u32 targetId = 0;                            // 目标子程序 ID / DLL 命令 ID / 命令号
    bool valid = false;                          // 偏移与结构是否有效
};

// 变量引用表（blob[3]）的引用位置类型。
enum class VariableReferenceKind : u8 {
    CallReceiver     = 1, // 指向调用语句/表达式开头，其目标位（receiver）为 0x38 引用链
    ArgumentVariable = 2, // 指向参数位变量包装令牌 0x1D，紧跟 0x38 引用链
    Unknown          = 0, // 偏移越界或所指处不含有效引用链
};

struct VariableReference {
    u32 streamOffset = 0;                        // 原始存储在 blob[3] 中的 statements 字节偏移
    u32 chainOffset = 0;                         // 引用链 0x38 在 statements 中的精确字节偏移
    VariableReferenceKind kind = VariableReferenceKind::Unknown;
    u8 token = 0;                                // streamOffset 处的令牌字节
    u32 variableId = 0;                          // 0x38 紧跟的根声明 ID（调用结果占位根时为 0x0500FFFE）
    bool isCallResultRoot = false;               // 根 ID 是否为调用结果占位根 kCallResultReferenceId
    Argument chain;                              // 完整解码后的引用链（含成员访问与数组下标）
    bool valid = false;                          // 偏移与引用链结构是否有效
};

// 常量引用表（blob[4]）的单条结构化记录。
struct ConstantReference {
    u32 streamOffset = 0; // 原始存储在 blob[4] 中的 statements 字节偏移
    u8 token = 0;         // 偏移处的令牌字节（标准为 0x1B ProjectConstant）
    u32 constantId = 0;   // 目标工程常量/图片/声音资源 ID
    bool valid = false;   // 偏移与结构是否有效
};

// 子程序全部 5 张索引与引用表的完整结构化解码汇总。
struct HandlerReferences {
    std::vector<u32> statementOffsets;           // blob[0]：行偏移表
    std::vector<BlockPair> blocks;               // blob[1]：块嵌套配对表
    std::vector<CallReference> calls;            // blob[2]：调用引用表
    std::vector<VariableReference> variables;    // blob[3]：变量引用表
    std::vector<ConstantReference> constants;    // blob[4]：常量引用表
    bool aligned = true;                         // 5 张表长度是否全部按记录字节对齐（无截断尾字节）
};

// ============================================================================
// 语句流解码与块树接口
// ============================================================================

[[nodiscard]] std::string_view BlockKindName(BlockKind kind) noexcept;

// 判断 stream[at..] 是否为 19 字节空参数调用占位：
// (0x21, command=0, library=0xFFFF, firstText=0, secondText=0, 0x36, 0x01)。
[[nodiscard]] bool IsEmptyCallPlaceholder(std::span<const u8> stream, std::size_t at) noexcept;

// 判断实参节点是否为省略/空参数（含 0x16 空参数及 19 字节 0x21 空调用占位）。
[[nodiscard]] bool IsAbsentArgument(const Argument& arg) noexcept;

// 原版 e.exe 语句标志与缩略程序块头判定（对照 0x427CB5 / 0x4EB630 / 0x427BE6）。
[[nodiscard]] constexpr bool IsFoldedBlockHeader(u8 tag, u16 library, u16 flags) noexcept {
    return tag == TokenByte(Token::CallStatement) &&
           library == CallLibrary::kPendingText &&
           (flags & 0x0008u) != 0u;
}

[[nodiscard]] constexpr bool IsMaskedStatement(u16 flags) noexcept {
    return (flags & 0x0020u) != 0u;
}

[[nodiscard]] constexpr bool IsMaskedFoldedBlockHeader(u8 tag, u16 library, u16 flags) noexcept {
    return IsFoldedBlockHeader(tag, library, flags) && IsMaskedStatement(flags);
}

[[nodiscard]] constexpr bool IsPendingStatementFlags(u16 flags) noexcept {
    return (flags & 0x0040u) != 0u;
}

// 判断 UTF-8 语句文本是否为纯空白或纯注释（去除首尾 ASCII 空白、全角空格与 BOM 后为空，
// 或以 '、’、‘ 开头）。
[[nodiscard]] bool IsPureCommentText(std::string_view utf8) noexcept;

// 返回单条编码记录的字节长度（不含计数注释尾部紧跟的折叠代码块）。
[[nodiscard]] u32 EncodedRecordSize(std::span<const u8> stream, std::size_t at) noexcept;

// 判断是否为块起始语句（如果/如果真/判断/循环）。
[[nodiscard]] bool IsBlockOpen(u8 tag) noexcept;

// 查找语句流中未列入源码行索引的语句，合法折叠块内部不计。
[[nodiscard]] std::vector<u32> FindUnindexedStatements(const HandlerBlocks<bytes>& code);

// 顺序解码语句流（保留块分隔与结束标记，整条计数注释折叠块计入该行 span）。
[[nodiscard]] std::expected<std::vector<Statement>, Diagnostic> DecodeStatements(
    std::span<const u8> stream, text::Charset charset);

// 按原版 ParseStreamStatements 规则顺序解码语句流（递归展开缩略程序块内的折叠代码）。
[[nodiscard]] std::expected<std::vector<Statement>, Diagnostic> DecodeStatementStream(
    std::span<const u8> stream, text::Charset charset);

// 按行偏移表逐行容错解码（offsets 为空时退回 DecodeStatements）。
[[nodiscard]] LineStatements DecodeStatementsByLine(
    std::span<const u8> stream, const std::vector<u32>& offsets, text::Charset charset);

// 结合行偏移表与顺序流解码，择优恢复最完整的语句列表（含折叠缩略块，对应原版编译/预览入口）。
[[nodiscard]] LineStatements DecodeHandlerCode(
    std::span<const u8> stream, const std::vector<u32>& offsets, text::Charset charset);

[[nodiscard]] LineStatements DecodeHandlerCode(
    const HandlerBlocks<bytes>& code, text::Charset charset);

// 为代码发射准备语句流：递归展开缩略程序块、剥离语句间无关字节并移除被屏蔽/注释的语句与分支。
[[nodiscard]] std::expected<std::vector<Statement>, Diagnostic> DecodeStatementsForEmission(
    std::span<const u8> stream, text::Charset charset);

// 为源码编辑器准备语句：展开缩略程序块，同时保留普通注释和被屏蔽的旧代码，
// 让用户仍能在编辑器中查看、修改后写回。
[[nodiscard]] std::expected<std::vector<Statement>, Diagnostic> DecodeStatementsForSource(
    std::span<const u8> stream, text::Charset charset);

// 按语句 tag 将扁平语句列表构造为块嵌套树（不依赖 blob[1] 配对表，可与之交叉验证）。
[[nodiscard]] std::vector<StatementNode> BuildStatementTree(const std::vector<Statement>& statements);

// 移除被屏蔽（flags bit5）的语句、计数注释块及其所属条件分支。
void RemoveCommentedStatements(std::vector<Statement>& statements, std::span<const u8> stream);

// ============================================================================
// 5 张索引与引用表的结构化解码、编码与重建接口
// ============================================================================

[[nodiscard]] std::vector<u32> DecodeStatementOffsets(std::span<const u8> blob);
[[nodiscard]] bytes EncodeStatementOffsets(const std::vector<u32>& offsets);

[[nodiscard]] std::vector<BlockPair> DecodeBlockPairs(std::span<const u8> blob);
[[nodiscard]] bytes EncodeBlockPairs(const std::vector<BlockPair>& pairs);

[[nodiscard]] std::vector<CallReference> DecodeCallReferences(
    std::span<const u8> refBlob, std::span<const u8> statements);
[[nodiscard]] bytes EncodeCallReferences(const std::vector<CallReference>& refs);

[[nodiscard]] std::vector<VariableReference> DecodeVariableReferences(
    std::span<const u8> refBlob, std::span<const u8> statements, text::Charset charset);
[[nodiscard]] bytes EncodeVariableReferences(const std::vector<VariableReference>& refs);

[[nodiscard]] std::vector<ConstantReference> DecodeConstantReferences(
    std::span<const u8> refBlob, std::span<const u8> statements);
[[nodiscard]] bytes EncodeConstantReferences(const std::vector<ConstantReference>& refs);

// 一次性解码子程序全部 5 张索引与引用表。
[[nodiscard]] HandlerReferences DecodeHandlerReferences(
    const HandlerBlocks<bytes>& code, text::Charset charset);

// 根据 code.statements 重新生成全部 5 张索引/引用表（与原版 e.exe:0x4EBE10 逻辑一致）。
[[nodiscard]] bool ReindexHandlerBlocks(HandlerBlocks<bytes>& code);

// 将子程序字节码流中的所有文本字面量（0x1A）与调用行注释（firstText/secondText）
// 从 from 字符集转码到 to 字符集，并同步更新折叠注释长度与全部 5 张索引表。
[[nodiscard]] bool TranscodeHandlerCode(
    HandlerBlocks<bytes>& code, text::Charset from, text::Charset to);

} // namespace eobjparse::program
