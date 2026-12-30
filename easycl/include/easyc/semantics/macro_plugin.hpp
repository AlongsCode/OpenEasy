#pragma once

#include <optional>
#include <vector>

#include "easyc/diagnostic.hpp"
#include "easyc/program/statement.hpp"
#include "easyc/semantics/preprocess.hpp"

namespace easyc::semantics {

// 编译期展开语句流中的 `宏("插件名", ...)` 编译器插件调用：
// - 按标准 16 字节 MACRO_DATA ABI 封送常量实参，调用 32 位 plugins\<名>.dll!MacroProcessor；
// - 将返回的标量/数组（MDT_INT..MDT_BIN）原地折叠为类型精确的字面量 AST 节点；
// - 将独立语句位置返回的 MDT_CODE 展开为 `置入代码` 语句；
// - 失败时返回 10160/10161/10162/10163 诊断。
[[nodiscard]] std::optional<Diagnostic> ExpandMacroStatements(
    std::vector<program::Statement>& statements,
    const CompileEvalContext& context,
    bool* anyExpanded = nullptr);

// 卸载当前进程内已加载并缓存的宏插件 DLL（应在编译会话结束时、进程退出前调用，
// 避免 DLL_PROCESS_DETACH 在 LdrShutdownProcess 阶段运行以及文件句柄长时间占用）。
void UnloadMacroPlugins() noexcept;

}  // namespace easyc::semantics
