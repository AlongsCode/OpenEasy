// types/log_level.cpp — 独立枚举类型文件
#include "../common.hpp"

inline constexpr std::array kLogItems = {
    edk::enum_item("调试", "Debug", 0, "调试日志"),
    edk::enum_item("信息", "Info",  1, "信息日志"),
    edk::enum_item("错误", "Error", 2, "错误日志"),
};

EDK_DEFINE_ENUM(modlib, TYPE_LOG_LVL, "日志级别", "LogLevel", "枚举示例", kLogItems);
