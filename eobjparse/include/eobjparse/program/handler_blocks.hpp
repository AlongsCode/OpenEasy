#pragma once

#include <cstddef>
#include <cstdint>

namespace eobjparse::program {

// 0x03 / 0x05 子程序记录内按固定磁盘顺序排列的 6 个变长二进制数据块。
enum HandlerBlockIndex : std::size_t {
    kStatementOffsets    = 0, // 每条语句行的字节偏移表（u32 数组，行号 = 下标 + 1）
    kBlocks              = 1, // 9 字节块嵌套配对表：u8 块类型 + u32 起始偏移 + u32 结束偏移
    kCallReferences      = 2, // 调用引用表（u32 语句流字节偏移数组）
    kVariableReferences  = 3, // 变量引用表（u32 语句流字节偏移数组）
    kConstantReferences  = 4, // 常量引用表（u32 语句流字节偏移数组）
    kStatements          = 5, // 编码后的语句令牌流
    kDependencyTableCount = 5,
    kHandlerBlockCount   = 6,
};

inline constexpr std::size_t kBlockPairRecordBytes = 9u;
inline constexpr std::size_t kBlockPairStartOffset = 1u;
inline constexpr std::size_t kBlockPairEndOffset   = 5u;

// 块嵌套配对表（blob[1]）中每条 9 字节记录的块类型枚举（对应原版 e.exe:0x4EBE10）。
enum class BlockKind : std::uint8_t {
    If     = 1, // 如果（0x6B）
    IfTrue = 2, // 如果真（0x6C）
    Loop   = 3, // 循环（0x70）
    Switch = 4, // 判断（0x6D）
};

// 块嵌套配对表（blob[1]）的单条结构化记录。
struct BlockPair {
    BlockKind kind = BlockKind::If;
    std::uint32_t startOffset = 0;         // 块起始语句在 statements 中的字节偏移
    std::uint32_t endOffset = 0xFFFFFFFFu; // 块结束标记在 statements 中的字节偏移（0xFFFFFFFF 表示未闭合）
};

template <class Bytes>
struct HandlerBlocks {
    Bytes statementOffsets;
    Bytes blocks;
    Bytes callReferences;
    Bytes variableReferences;
    Bytes constantReferences;
    Bytes statements;
};

} // namespace eobjparse::program
