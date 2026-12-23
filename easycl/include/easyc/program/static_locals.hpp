#pragma once

// 静态局部变量迁移（e.exe 45A280）：类型 0 补 SDT_INT，全局 flags&=0xF0、局部 flags&=0xF1；
// 将 flags bit0 置位的局部去高 4 位作用域插到全局表最前，并重写语句流引用与声明 blob。

#include <cstddef>
#include <expected>
#include <vector>

#include "easyc/diagnostic.hpp"
#include "easyc/program/model.hpp"
#include <edk/bytes.hpp>

namespace easyc::program {

[[nodiscard]] std::expected<void, Diagnostic> MaterializeHandlerReferences(
    Handler& handler, std::shared_ptr<const IdMap>& idMap, bool imported);
[[nodiscard]] std::expected<void, Diagnostic> MaterializeHandlerReferences(
    ProgramModel& model, Handler& handler, bool imported);

struct StaticLocalsStats {
    std::size_t globalsBefore = 0;
    std::size_t globalsAfter = 0;
    std::size_t movedLocals = 0;        // 搬到全局变量集合的静态局部变量数
    std::size_t rewrittenHandlers = 0;  // 语句流引用被改写的子程序数

    [[nodiscard]] bool Changed() const { return movedLocals != 0; }
};

struct StaticLocalsMigration {
    ProgramModel program;
    StaticLocalsStats stats;
};

// 输入模型的声明集合与已解码记录必须一一对应，否则返回 P0070（不猜测性迁移）；
// 语句流里的引用链解析失败返回 P0071。
[[nodiscard]] std::expected<StaticLocalsMigration, Diagnostic> PrepareStaticLocals(
    const ProgramModel& model);

}  // namespace easyc::program
