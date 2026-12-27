#pragma once

// 内置命令表：krnln 带编译器保留码（m_wReserved < 0x8000）的命令及 easycl 扩展。
// 编译器独立实现这些关键字的语义，元数据随编译器内置，不依赖 .fne。

#include <array>
#include <cstddef>
#include <span>
#include <string_view>

#include "easyc/types.hpp"

namespace easyc::command {

// 命令对"运行时/平台"的依赖。编译器据此在语义阶段判断目标平台是否支持，
// 运行时据此只依赖一层薄接口（见 easyc/rt/platform.hpp）。
enum class CommandNeed : u16 {
    None = 0,
    FileSystem = 1 << 0,      // 寻找文件：目录枚举与属性
    ProcessInfo = 1 << 1,     // 取程序名称：可执行文件路径
    InlineCode = 1 << 2,      // 置入代码：x86 机器码，非 x86 后端不支持
    PackageData = 1 << 3,     // 复制易包常量：读易包常量池
    Termination = 1 << 4,     // 结束：进程终止
    WideText = 1 << 5,        // 取统一文本/长度：UTF-16 数据格式
    MacroProcessor = 1 << 6,  // 宏：原版加载插件 DLL
    CompileTime = 1 << 7,     // 编译期求值，不产生运行时调用
};

[[nodiscard]] constexpr CommandNeed operator|(CommandNeed a, CommandNeed b) {
    return static_cast<CommandNeed>(static_cast<u16>(a) | static_cast<u16>(b));
}
[[nodiscard]] constexpr bool HasNeed(CommandNeed value, CommandNeed bit) {
    return (static_cast<u16>(value) & static_cast<u16>(bit)) != 0;
}

// 参数个数上限（56 条里最多 4 个：变量循环首）。
inline constexpr std::size_t kMaxParams = 4;

struct CommandParam {
    u32 type = 0;   // DATA_TYPE（系统类型 id 或库/用户类型 id）
    u16 state = 0;  // ARG_INFO._m_dwState 的低 16 位（默认值/传址/数组等标志）
};

struct CommandInfo {
    u16 command = 0;     // krnln 命令表索引
    u16 reserved = 0;    // 编译器保留码
    u32 returnType = 0;  // 返回值类型；0 = 无返回值
    CommandNeed needs = CommandNeed::None;
    bool allowAppendArgs = false;  // CMD_INFO.m_wState 位 5：允许追加参数（连续赋值/多项选择）
    u8 argCount = 0;
    std::array<CommandParam, kMaxParams> params{};
    std::string_view name;
    std::string_view english;
};

// 只有 library 0（krnln）有内置表；0xFFFF 是注释/空行特殊族，按库号查不到。
[[nodiscard]] const CommandInfo* FindBuiltinCommand(u16 library, u32 command);

[[nodiscard]] const CommandInfo* FindByReserved(u16 reserved);

[[nodiscard]] std::size_t BuiltinCommandCount();

// 编译器保留码（CommandInfo::reserved），与 src/command/builtin.cpp 一致（由 sema_tests 校验）。
enum class ReservedCode : u16 {
    If = 0x0001,          // 如果
    IfTrue = 0x0002,      // 如果真
    Switch = 0x0003,      // 判断
    While = 0x0004,       // 判断循环首
    WhileTail = 0x0005,   // 判断循环尾
    DoWhile = 0x0006,     // 循环判断首
    DoWhileTail = 0x0007, // 循环判断尾
    For = 0x0008,         // 变量循环首
    ForTail = 0x0009,     // 变量循环尾
    Counter = 0x000A,     // 计次循环首
    CounterTail = 0x000B, // 计次循环尾
    Continue = 0x000C,    // 到循环尾
    Break = 0x000D,       // 跳出循环
    Return = 0x000E,      // 返回
    End = 0x000F,         // 结束
    Negate = 0x0010,      // 负
    Multiply = 0x0011,    // 相乘
    Divide = 0x0012,      // 相除
    Add = 0x0013,         // 相加
    Subtract = 0x0014,    // 相减
    Equal = 0x0015,       // 等于
    NotEqual = 0x0016,    // 不等于
    Less = 0x0017,        // 小于
    Greater = 0x0018,     // 大于
    LessEqual = 0x0019,   // 小于或等于
    GreaterEqual = 0x001A,// 大于或等于
    And = 0x001B,         // 并且
    Or = 0x001C,          // 或者
    Not = 0x001D,         // 取反
    Assign = 0x001E,      // 赋值
    ArrayCount = 0x0021,  // 取数组成员数
    ArrayBound = 0x0022,  // 取数组下标
    ResizeArray = 0x0020, // 重定义数组
    AssignChain = 0x001F, // 连续赋值
    AppendMember = 0x0024,
    InsertMember = 0x0025,
    DeleteMember = 0x0026,
    CopyArray = 0x0023,
    ClearArray = 0x0027,
    Select = 0x0028,      // 选择
    Choose = 0x0029,      // 多项选择
    FindFile = 0x002B,    // 寻找文件
    MachineCode = 0x002D, // 置入代码
    IsMissing = 0x002A,     // 是否为空
    IsDebugVersion = 0x002C, // 是否为调试版
    CloneConstData = 0x002E, // 复制易包常量
    Hexadecimal = 0x002F,  // 十六进制
    Binary = 0x0030,       // 二进制
    GetProgramName = 0x0031, // 取程序名称
    ExchangeVariables = 0x0032,
    ForceExchangeVariables = 0x0033,
    Macro = 0x0034,
    ClassSelf = 0x0035,
    UnicodeText = 0x0036, // 取统一文本
    UnicodeTextLength = 0x0037, // 取统一文本长度
    HasConditionalMacro = 0x0038, // 条件宏是否存在
    StandardTypeSize = 0x0039, // 取数据类型标准尺寸
    GetAddress = 0x003A,
    GetDataAddress = 0x003B,
    GetSubprogramAddress = 0x003C,
    CallSubprogram = 0x003D,
    ExecuteBranch = 0x003E, // 仅执行分支
    AsyncSpawn = 0x003F,    // 异步
    Await = 0x0040,         // 等待
    AwaitAll = 0x0041,      // 等待全部
    ReturnError = 0x0042,   // 返回错误
    TryBegin = 0x0043,      // _尝试
    TryCatch = 0x0044,      // _出错
    TryEnd = 0x0045,        // _尝试结束
    ConcurrentBegin = 0x0046, // _并发
    ConcurrentEnd = 0x0047,   // _并发结束
    ReadMem = 0x0048,          // 读自内存
    GetVarAddress = 0x0049,    // 取变量地址
    GetVarDataAddress = 0x004A,// 取变量数据地址
};

[[nodiscard]] constexpr u16 ReservedValue(ReservedCode code) {
    return static_cast<u16>(code);
}

// 全表（按命令号顺序）：给"每个保留码一条"的回归测试和工具枚举用。
[[nodiscard]] std::span<const CommandInfo> BuiltinCommands();

}  // namespace easyc::command
