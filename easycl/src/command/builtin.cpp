// 由 tools/dump_reserved.py + tools/gen_command_table.py 从 krnln.fne 5.7.64 生成。
// 只包含带编译器保留码的命令，末尾追加 easycl 扩展。
#include "easyc/command/builtin.hpp"

namespace easyc::command {

namespace {

constexpr CommandInfo kCommands[] = {
    {0, 0x0001, 0x00000000u, CommandNeed::None, false, 1, {{{0x80000002u, 0x0000u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "如果", "ife"},
    {1, 0x0002, 0x00000000u, CommandNeed::None, false, 1, {{{0x80000002u, 0x0000u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "如果真", "if"},
    {2, 0x0003, 0x00000000u, CommandNeed::None, false, 1, {{{0x80000002u, 0x0000u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "判断", "switch"},
    {3, 0x0004, 0x00000000u, CommandNeed::None, false, 1, {{{0x80000002u, 0x0000u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "判断循环首", "while"},
    {4, 0x0005, 0x00000000u, CommandNeed::None, false, 0, {{{0u, 0u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "判断循环尾", "wend"},
    {5, 0x0006, 0x00000000u, CommandNeed::None, false, 0, {{{0u, 0u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "循环判断首", "DoWhile"},
    {6, 0x0007, 0x00000000u, CommandNeed::None, false, 1, {{{0x80000002u, 0x0000u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "循环判断尾", "loop"},
    {7, 0x000A, 0x00000000u, CommandNeed::None, false, 2, {{{0x80000301u, 0x0000u}, {0x80000301u, 0x0006u}, {0u, 0u}, {0u, 0u}}}, "计次循环首", "counter"},
    {8, 0x000B, 0x00000000u, CommandNeed::None, false, 0, {{{0u, 0u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "计次循环尾", "CounterLoop"},
    {9, 0x0008, 0x00000000u, CommandNeed::None, false, 4, {{{0x80000301u, 0x0001u}, {0x80000301u, 0x0000u}, {0x80000301u, 0x0001u}, {0x80000301u, 0x0006u}}}, "变量循环首", "for"},
    {10, 0x0009, 0x00000000u, CommandNeed::None, false, 0, {{{0u, 0u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "变量循环尾", "next"},
    {11, 0x000C, 0x00000000u, CommandNeed::None, false, 0, {{{0u, 0u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "到循环尾", "continue"},
    {12, 0x000D, 0x00000000u, CommandNeed::None, false, 0, {{{0u, 0u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "跳出循环", "break"},
    {13, 0x000E, 0x00000000u, CommandNeed::None, false, 1, {{{0x80000000u, 0x0002u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "返回", "return"},
    {14, 0x000F, 0x00000000u, CommandNeed::Termination, false, 0, {{{0u, 0u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "结束", "end"},
    {15, 0x0011, 0x80000601u, CommandNeed::None, true, 2, {{{0x80000601u, 0x0000u}, {0x80000601u, 0x0000u}, {0u, 0u}, {0u, 0u}}}, "相乘", "mul"},
    {16, 0x0012, 0x80000601u, CommandNeed::None, true, 2, {{{0x80000601u, 0x0000u}, {0x80000601u, 0x0000u}, {0u, 0u}, {0u, 0u}}}, "相除", "div"},
    {19, 0x0013, 0x80000000u, CommandNeed::None, true, 2, {{{0x80000000u, 0x0000u}, {0x80000000u, 0x0000u}, {0u, 0u}, {0u, 0u}}}, "相加", "add"},
    {20, 0x0014, 0x80000601u, CommandNeed::None, true, 2, {{{0x80000601u, 0x0000u}, {0x80000601u, 0x0000u}, {0u, 0u}, {0u, 0u}}}, "相减", "sub"},
    {21, 0x0010, 0x80000601u, CommandNeed::None, false, 1, {{{0x80000601u, 0x0000u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "负", "neg"},
    {38, 0x0015, 0x80000002u, CommandNeed::None, false, 2, {{{0x80000000u, 0x0000u}, {0x80000000u, 0x0000u}, {0u, 0u}, {0u, 0u}}}, "等于", ""},
    {39, 0x0016, 0x80000002u, CommandNeed::None, false, 2, {{{0x80000000u, 0x0000u}, {0x80000000u, 0x0000u}, {0u, 0u}, {0u, 0u}}}, "不等于", ""},
    {40, 0x0017, 0x80000002u, CommandNeed::None, false, 2, {{{0x80000000u, 0x0000u}, {0x80000000u, 0x0000u}, {0u, 0u}, {0u, 0u}}}, "小于", ""},
    {41, 0x0018, 0x80000002u, CommandNeed::None, false, 2, {{{0x80000000u, 0x0000u}, {0x80000000u, 0x0000u}, {0u, 0u}, {0u, 0u}}}, "大于", ""},
    {42, 0x0019, 0x80000002u, CommandNeed::None, false, 2, {{{0x80000000u, 0x0000u}, {0x80000000u, 0x0000u}, {0u, 0u}, {0u, 0u}}}, "小于或等于", ""},
    {43, 0x001A, 0x80000002u, CommandNeed::None, false, 2, {{{0x80000000u, 0x0000u}, {0x80000000u, 0x0000u}, {0u, 0u}, {0u, 0u}}}, "大于或等于", ""},
    {45, 0x001B, 0x80000002u, CommandNeed::None, true, 2, {{{0x80000002u, 0x0000u}, {0x80000002u, 0x0000u}, {0u, 0u}, {0u, 0u}}}, "并且", "and"},
    {46, 0x001C, 0x80000002u, CommandNeed::None, true, 2, {{{0x80000002u, 0x0000u}, {0x80000002u, 0x0000u}, {0u, 0u}, {0u, 0u}}}, "或者", "or"},
    {47, 0x001D, 0x80000002u, CommandNeed::None, false, 1, {{{0x80000002u, 0x0000u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "取反", "not"},
    {52, 0x001E, 0x00000000u, CommandNeed::None, false, 2, {{{0x80000000u, 0x0010u}, {0x80000000u, 0x0040u}, {0u, 0u}, {0u, 0u}}}, "赋值", "set"},
    {53, 0x001F, 0x00000000u, CommandNeed::None, true, 2, {{{0x80000000u, 0x0040u}, {0x80000000u, 0x0010u}, {0u, 0u}, {0u, 0u}}}, "连续赋值", "store"},
    {55, 0x0020, 0x00000000u, CommandNeed::None, true, 3, {{{0x80000000u, 0x0008u}, {0x80000002u, 0x0001u}, {0x80000301u, 0x0000u}, {0u, 0u}}}, "重定义数组", "ReDim"},
    {56, 0x0021, 0x80000301u, CommandNeed::None, false, 1, {{{0x80000000u, 0x0010u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "取数组成员数", "GetAryElementCount"},
    {57, 0x0022, 0x80000301u, CommandNeed::None, false, 2, {{{0x80000000u, 0x0010u}, {0x80000301u, 0x0002u}, {0u, 0u}, {0u, 0u}}}, "取数组下标", "UBound"},
    {58, 0x0023, 0x00000000u, CommandNeed::None, false, 2, {{{0x80000000u, 0x0008u}, {0x80000000u, 0x0020u}, {0u, 0u}, {0u, 0u}}}, "复制数组", "CopyAry"},
    {59, 0x0024, 0x00000000u, CommandNeed::None, false, 2, {{{0x00000000u, 0x0000u}, {0x00000000u, 0x0000u}, {0u, 0u}, {0u, 0u}}}, "加入成员", "AddElement"},
    {60, 0x0025, 0x00000000u, CommandNeed::None, false, 3, {{{0x00000000u, 0x0000u}, {0x00000000u, 0x0000u}, {0x00000000u, 0x0000u}, {0u, 0u}}}, "插入成员", "InsElement"},
    {61, 0x0026, 0x80000301u, CommandNeed::None, false, 3, {{{0x00000000u, 0x0000u}, {0x00000000u, 0x0000u}, {0x00000000u, 0x0000u}, {0u, 0u}}}, "删除成员", "RemoveElement"},
    {62, 0x0027, 0x00000000u, CommandNeed::None, false, 1, {{{0x00000000u, 0x0000u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "清除数组", "RemoveAll"},
    {148, 0x002B, 0x80000004u, CommandNeed::FileSystem, false, 2, {{{0x80000004u, 0x0002u}, {0x80000301u, 0x0002u}, {0u, 0u}, {0u, 0u}}}, "寻找文件", "dir"},
    {201, 0x0028, 0x80000000u, CommandNeed::None, false, 3, {{{0x80000002u, 0x0000u}, {0x80000000u, 0x0000u}, {0x80000000u, 0x0000u}, {0u, 0u}}}, "选择", "iif"},
    {202, 0x0029, 0x80000000u, CommandNeed::None, true, 2, {{{0x80000301u, 0x0000u}, {0x80000000u, 0x0000u}, {0u, 0u}, {0u, 0u}}}, "多项选择", "choose"},
    {203, 0x002A, 0x80000002u, CommandNeed::None, false, 1, {{{0x80000000u, 0x0010u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "是否为空", "IsMissing"},
    {417, 0x002C, 0x80000002u, CommandNeed::CompileTime, false, 0, {{{0u, 0u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "是否为调试版", "IsDebugVer"},
    {656, 0x002D, 0x00000000u, CommandNeed::InlineCode, false, 1, {{{0x00000000u, 0x0000u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "置入代码", "MachineCode"},
    {662, 0x002E, 0x80000000u, CommandNeed::PackageData, false, 1, {{{0x00000000u, 0x0000u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "复制易包常量", "CloneConstData"},
    {666, 0x002F, 0x80000301u, CommandNeed::CompileTime, false, 1, {{{0x00000000u, 0x0000u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "十六进制", "hex"},
    {667, 0x0030, 0x80000301u, CommandNeed::CompileTime, false, 1, {{{0x00000000u, 0x0000u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "二进制", "binary"},
    {668, 0x0031, 0x80000004u, CommandNeed::ProcessInfo, false, 1, {{{0x00000000u, 0x0000u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "取程序名称", "GetAppName"},
    {669, 0x0032, 0x00000000u, CommandNeed::None, false, 2, {{{0x00000000u, 0x0000u}, {0x00000000u, 0x0000u}, {0u, 0u}, {0u, 0u}}}, "交换变量", "XchgVar"},
    {670, 0x0033, 0x00000000u, CommandNeed::None, false, 2, {{{0x00000000u, 0x0000u}, {0x00000000u, 0x0000u}, {0u, 0u}, {0u, 0u}}}, "强制交换变量", "ForceXchgVar"},
    {672, 0x0034, 0x80000000u, CommandNeed::MacroProcessor, true, 2, {{{0x00000000u, 0x0000u}, {0x00000000u, 0x0000u}, {0u, 0u}, {0u, 0u}}}, "宏", "Macro"},
    {673, 0x0035, 0x80000301u, CommandNeed::None, false, 0, {{{0u, 0u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "类自身", "this"},
    {676, 0x0036, 0x80000005u, CommandNeed::WideText, false, 3, {{{0x00000000u, 0x0000u}, {0x00000000u, 0x0000u}, {0x00000000u, 0x0000u}, {0u, 0u}}}, "取统一文本", "GetUTextBin"},
    {677, 0x0037, 0x80000301u, CommandNeed::WideText, false, 2, {{{0x00000000u, 0x0000u}, {0x00000000u, 0x0000u}, {0u, 0u}, {0u, 0u}}}, "取统一文本长度", "GetUTextLength"},
    {685, 0x0038, 0x80000002u, CommandNeed::CompileTime, false, 1, {{{0x00000000u, 0x0000u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "条件宏是否存在", "IsCondMacroDefined"},
    {688, ReservedValue(ReservedCode::StandardTypeSize), 0x80000301u, CommandNeed::CompileTime, false, 1, {{{0x80000000u, 0u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "取数据类型标准尺寸", "StandardTypeSize"},
    {689, ReservedValue(ReservedCode::GetAddress), 0x80000B01u, CommandNeed::None, false, 1, {{{0x80000000u, 0u}, {0u, 0u}, {0u, 0u}}}, "取地址", "GetAddress"},
    {690, ReservedValue(ReservedCode::GetDataAddress), 0x80000B01u, CommandNeed::None, false, 1, {{{0x80000000u, 0u}, {0u, 0u}, {0u, 0u}}}, "取数据地址", "GetDataAddress"},
    {691, ReservedValue(ReservedCode::GetSubprogramAddress), 0x80000B01u, CommandNeed::None, false, 1, {{{0x80000006u, 0u}, {0u, 0u}, {0u, 0u}}}, "取子程序地址", "GetSubprogramAddress"},
    {692, ReservedValue(ReservedCode::CallSubprogram), 0x80000002u, CommandNeed::None, true, 4, {{{0x80000000u, 0u}, {0x80000000u, 2u}, {0x80000000u, 6u}, {0x80000000u, 2u}}}, "调用子程序", "CallSubprogram"},
    {738, ReservedValue(ReservedCode::ExecuteBranch), 0x80000000u, CommandNeed::None, true, 2, {{{0x80000301u, 0u}, {0x80000000u, 0u}, {0u, 0u}}}, "仅执行分支", "ExecuteBranch"},
    {745, ReservedValue(ReservedCode::AsyncSpawn), 0x80000401u, CommandNeed::None, false, 1, {{{0x80000000u, 0u}, {0u, 0u}, {0u, 0u}}}, "异步", "AsyncSpawn"},
    {746, ReservedValue(ReservedCode::Await), 0x80000000u, CommandNeed::None, false, 1, {{{0x80000000u, 0u}, {0u, 0u}, {0u, 0u}}}, "等待", "Await"},
    {748, ReservedValue(ReservedCode::AwaitAll), 0x80000002u, CommandNeed::None, true, 1, {{{0x80000401u, 0u}, {0u, 0u}, {0u, 0u}}}, "等待全部", "AsyncWaitAll"},
    {752, ReservedValue(ReservedCode::ReturnError), 0x00000000u, CommandNeed::None, false, 2, {{{0x80000004u, 0u}, {0x80000301u, 0x0002u}, {0u, 0u}, {0u, 0u}}}, "返回错误", "ReturnError"},
    {753, ReservedValue(ReservedCode::TryBegin), 0x00000000u, CommandNeed::None, false, 0, {{{0u, 0u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "尝试", "TryBegin"},
    {754, ReservedValue(ReservedCode::TryCatch), 0x00000000u, CommandNeed::None, false, 1, {{{0x00010035u, 0x0006u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "出错", "TryCatch"},
    {755, ReservedValue(ReservedCode::TryEnd), 0x00000000u, CommandNeed::None, false, 0, {{{0u, 0u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "_尝试结束", "TryEnd"},
    {756, ReservedValue(ReservedCode::ConcurrentBegin), 0x00000000u, CommandNeed::None, false, 1, {{{0x80000301u, 0x0002u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "并发", "ConcurrentBegin"},
    {757, ReservedValue(ReservedCode::ConcurrentEnd), 0x00000000u, CommandNeed::None, false, 0, {{{0u, 0u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "_并发结束", "ConcurrentEnd"},
    {807, ReservedValue(ReservedCode::ReadMem), 0x80000002u, CommandNeed::None, false, 3, {{{0x80000A01u, 0x0000u}, {0x80000000u, 0x0010u}, {0x80000301u, 0x0002u}, {0u, 0u}}}, "读自内存", "ReadMem"},
    {809, ReservedValue(ReservedCode::GetVarAddress), 0x80000B01u, CommandNeed::None, false, 1, {{{0x80000000u, 0u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "取变量地址", "GetVarAddress"},
    {810, ReservedValue(ReservedCode::GetVarDataAddress), 0x80000B01u, CommandNeed::None, false, 1, {{{0x80000000u, 0u}, {0u, 0u}, {0u, 0u}, {0u, 0u}}}, "取变量数据地址", "GetVarDataAddr"},
};

}  // namespace

const CommandInfo* FindBuiltinCommand(u16 library, u32 command) {
    // library 0 就是 krnln；0xFFFF 是注释/空行特殊族，不是命令。
    if (library != 0)
        return nullptr;
    for (const auto& info : kCommands)
        if (info.command == command)
            return &info;
    return nullptr;
}

const CommandInfo* FindByReserved(u16 reserved) {
    for (const auto& info : kCommands)
        if (info.reserved == reserved)
            return &info;
    return nullptr;
}

std::size_t BuiltinCommandCount() {
    return sizeof(kCommands) / sizeof(kCommands[0]);
}

std::span<const CommandInfo> BuiltinCommands() { return kCommands; }

}  // namespace easyc::command
