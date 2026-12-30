#pragma once

// 编译选项：只来自命令行，不读注册表、不读 IDE 配置。
//
// 设计约束：
//   * 选项是"调用编译器时传入的参数"，由调用方（IDE / 构建脚本 / CI）决定；
//   * argv 只在进程启动时解析一次（command_line.hpp 用 cxxopts 做解析），结果作为
//     不可变对象供各阶段读取；
//   * IDE 和 CLI 共用入口偏好和原生代码生成设置。

namespace easyc {

struct CompileOptions {
    unsigned entryPreference = 1; // 1 prefers the startup form, 2 the startup procedure.
    unsigned noiseLevel = 0;
    // 语义/安全检查，默认全开（与原版默认一致：DLL 栈检查=开、传址检查=开、边界检查=生成、死循环检查=开）。
    bool dllStackCheck = true;
    bool checkByRef = true;
    bool boundsCheck = true;
    bool checkDeadLoop = true;

    // 归档严格度：校验和必须通过；关闭后只报告不拒绝（用于抢救畸形语料）。
    bool strictArchive = true;
    // Windows PE 链接默认开启 DEP/NX（显著降低杀软误报）；旧易语言模块若通过
    // CallWindowProcA 直接执行字节集机器码（如 Bzw/精易等），可传 --no-nxcompat 兼容。
    bool nxCompat = true;
};

// 进程级只读选项：main 里设置一次，其余模块只读访问。
// 返回 false 表示已经设置过（重复设置会被拒绝，避免"到底用了哪套值"）。
bool SetGlobalOptions(CompileOptions options);
[[nodiscard]] const CompileOptions& GlobalOptions();

}  // namespace easyc
