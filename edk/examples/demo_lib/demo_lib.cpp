// ============================================================================
// demo_lib.cpp — 现代 C++20 易语言支持库完整示例（UTF-8 原生 + 双模式编译）
// 编译为 .fne（动态库）与 _static.lib（静态库）使用完全同一份源码！
// ============================================================================
#include "../../include/edk.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

// ============================================================================
// 1. 业务实现：纯 C++20 函数 & 类（完全不写 PMDATA_INF / CloneTextData！）
// ============================================================================

// [基础数值] 整数 -> 整数
std::int32_t get_square(std::int32_t x) {
    return x * x;
}

// [可空参数] std::optional<T> 自动推导为 AS_DEFAULT_VALUE_IS_EMPTY
double calc_area(double width, std::optional<double> height) {
    return width * height.value_or(1.0);
}

// [UTF-8 文本返回] std::string 自动走 NotifySys(NRS_MALLOC) 分配
std::string greet(std::string_view name) {
    return "你好，" + std::string(name) + "！😀";
}

// [变长参数] edk::variadic<double> 自动推导为 CT_ALLOW_APPEND_NEW_ARG
double sum_all(edk::variadic<double> nums) {
    double total = 0.0;
    for (std::size_t i = 0; i < nums.size(); ++i)
        total += nums[i];
    return total;
}

// [返回文本数组] std::vector<std::string> 自动推导为 CT_RETRUN_ARY_TYPE_DATA
std::vector<std::string> split_lines(std::string_view text) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start <= text.size()) {
        std::size_t pos = text.find('\n', start);
        if (pos == std::string_view::npos) pos = text.size();
        std::string_view line = text.substr(start, pos - start);
        if (!line.empty() && line.back() == '\r')
            line.remove_suffix(1);
        out.emplace_back(line);
        if (pos == text.size()) break;
        start = pos + 1;
    }
    return out;
}

// [参考传址] edk::byref<T> 自动推导为 AS_RECEIVE_VAR，文本参考自动释放旧指针
void swap_int(edk::byref<std::int32_t> a, edk::byref<std::int32_t> b) {
    const auto va = a.get();
    a.set(b.get());
    b.set(va);
}

void format_into(std::string_view prefix, edk::byref<std::string> target) {
    target.set(std::string(prefix) + ":" + target.get());
}

// [字节集] edk::bytes_view 输入 / edk::bytes 返回（自动剥离/组装 8 字节头）
edk::bytes reverse_bytes(edk::bytes_view src) {
    edk::bytes out(src.begin(), src.end());
    std::reverse(out.begin(), out.end());
    return out;
}

// [数组输入] edk::array_view<T> 自动推导为 AS_RECEIVE_ARRAY_DATA
std::int32_t sum_int_array(edk::array_view<std::int32_t> arr) {
    std::int32_t total = 0;
    for (std::size_t i = 0; i < arr.size(); ++i)
        total += arr[i];
    return total;
}

// [Win32 W-API] 直接用 edk::os::to_wide 调 W 版系统 API
std::int32_t utf8_codepoint_len(std::string_view text) {
#ifdef _WIN32
    return static_cast<std::int32_t>(edk::os::to_wide(text).size());
#else
    return static_cast<std::int32_t>(text.size());
#endif
}

// [自定义对象类] 只需要普通 C++ struct，EDK 自动托管构造/复制/析构
struct Counter {
    std::int32_t value = 0;
};

std::int32_t counter_inc(edk::self<Counter> me, std::optional<std::int32_t> step) {
    me->value += step.value_or(1);
    return me->value;
}

std::int32_t counter_get(edk::self<Counter> me) {
    return me->value;
}

void counter_reset(edk::self<Counter> me, std::optional<std::int32_t> init_val) {
    me->value = init_val.value_or(0);
}

// ============================================================================
// 2. 命令元信息绑定（编译期检查参数个数 + 自动推导类型与标志）
// ============================================================================
enum : std::int16_t {
    CAT_MATH = 1,
    CAT_TEXT = 2,
    CAT_DATA = 3,
};

EDK_CMD(demo_lib, get_square, "取平方", "返回整数的平方", CAT_MATH,
    edk::arg("数值", "待计算平方的整数"));

EDK_CMD(demo_lib, calc_area, "计算面积", "计算矩形面积", CAT_MATH,
    edk::arg("宽度", "矩形宽度"),
    edk::arg("高度", "矩形高度，省略默认为 1.0"));

EDK_CMD(demo_lib, greet, "现代问候", "返回带 Emoji 的 UTF-8 问候文本", CAT_TEXT,
    edk::arg("名字", "称呼"));

EDK_CMD(demo_lib, sum_all, "求总和", "对任意个双精度小数求和", CAT_MATH,
    edk::arg("数值", "待累加的数值，可无限追加"));

EDK_CMD(demo_lib, split_lines, "按行分割", "将文本按换行符拆分为文本数组", CAT_TEXT,
    edk::arg("源文本", "待拆分的文本"));

EDK_CMD(demo_lib, swap_int, "交换整数", "通过参考参数交换两个整数变量", CAT_DATA,
    edk::arg("变量甲", "第一个整数变量"),
    edk::arg("变量乙", "第二个整数变量"));

EDK_CMD(demo_lib, format_into, "前缀写入", "向参考文本变量添加前缀", CAT_TEXT,
    edk::arg("前缀", "要拼接的前缀"),
    edk::arg("目标文本", "会被就地修改的文本变量"));

EDK_CMD(demo_lib, reverse_bytes, "反转字节集", "将字节集按字节逆序返回", CAT_DATA,
    edk::arg("源字节集", "待反转的数据"));

EDK_CMD(demo_lib, sum_int_array, "整数数组求和", "计算整数数组全部元素之和", CAT_MATH,
    edk::arg("整数数组", "传入整个整数数组"));

EDK_CMD(demo_lib, utf8_codepoint_len, "取宽字符长度", "按 UTF-16 码元统计文本长度", CAT_TEXT,
    edk::arg("文本", "UTF-8 或 GBK 文本"));

// 绑定自定义对象 `计数器`（数据类型索引 0）的生命周期与成员方法
EDK_CLASS_LIFECYCLE(demo_lib, counter, Counter, /*local_type_index=*/0);

EDK_METHOD(demo_lib, counter_inc, "递增", "将计数器增加指定步长并返回新值",
    edk::arg("步长", "省略默认加 1"));

EDK_METHOD(demo_lib, counter_get, "取值", "读取当前计数");

EDK_METHOD(demo_lib, counter_reset, "重置", "重置计数器到指定初值",
    edk::arg("初值", "省略默认归 0"));

// ============================================================================
// 3. 统一“只追加”清单（行序 = 永久 ABI 索引；编译期去重 + 零运行时开销）
// ============================================================================
inline constexpr auto kCategories = edk::categories("数学运算", "文本工具", "数据与字节");

inline constexpr auto kCmdTable = edk::cmd_table(
    EDK_SLOT(demo_lib, get_square),         // [0]
    EDK_SLOT(demo_lib, calc_area),          // [1]
    EDK_SLOT(demo_lib, greet),              // [2]
    EDK_SLOT(demo_lib, sum_all),            // [3]
    EDK_SLOT(demo_lib, split_lines),        // [4]
    EDK_SLOT(demo_lib, swap_int),           // [5]
    EDK_SLOT(demo_lib, format_into),        // [6]
    EDK_SLOT(demo_lib, reverse_bytes),      // [7]
    EDK_SLOT(demo_lib, sum_int_array),      // [8]
    EDK_SLOT(demo_lib, utf8_codepoint_len), // [9]
    EDK_CLASS_SLOTS(demo_lib, counter),     // [10..12] 构造/复制/析构
    EDK_SLOT(demo_lib, counter_inc),        // [13]
    EDK_SLOT(demo_lib, counter_get),        // [14]
    EDK_SLOT(demo_lib, counter_reset)       // [15]
);

// 成员方法索引由编译期按符号名反查
inline constexpr auto kCounterMethods = kCmdTable.indices_of(
    EDK_SYM(demo_lib, counter_ctor),
    EDK_SYM(demo_lib, counter_copy),
    EDK_SYM(demo_lib, counter_dtor),
    EDK_SYM(demo_lib, counter_inc),
    EDK_SYM(demo_lib, counter_get),
    EDK_SYM(demo_lib, counter_reset)
);

// 枚举类型定义
inline constexpr std::array kLogLevelItems = {
    edk::enum_item("调试", "Debug", 0, "调试级别日志"),
    edk::enum_item("信息", "Info",  1, "常规信息日志"),
    edk::enum_item("警告", "Warn",  2, "警告级别日志"),
    edk::enum_item("错误", "Error", 3, "错误级别日志"),
};

// 数据类型表（索引 0 = 计数器，索引 1 = 日志级别）
inline constexpr std::array kDataTypes = {
    edk::class_type("计数器", "Counter", "基于现代 EDK 的自动托管对象示例", kCounterMethods),
    edk::enum_type("日志级别", "LogLevel", "枚举数据类型示例", kLogLevelItems),
};

// 常量表
inline constexpr std::array kConstants = {
    edk::const_num("现代圆周率", "EDK_PI", 3.141592653589793, "双精度圆周率常量"),
    edk::const_bool("启用UTF8", "EDK_UTF8", true, "标识本库原生采用 UTF-8"),
    edk::const_text("库标语", "EDK_SLOGAN", "现代 C++20 零样板支持库🚀", "文本常量示例"),
};

// 库元信息
inline constexpr edk::library_meta kLibMeta = {
    .name      = "现代EDK示例库",
    .guid      = "{9F6E3B21-4C12-4D7A-9B0E-2026EDKDEMO1}",
    .explain   = "展示 C++20 现代单头文件 EDK：零样板、UTF-8 原生、动态 .fne 与静态 _static.lib 同源编译。",
    .language  = edk::lang::utf8,
    .major_ver = 1,
    .minor_ver = 0,
    .build_num = 1,
    .author    = "OpenEasyCore",
};

// 一行导出：自动生成 GetNewInf + demo_lib_ProcessNotifyLib（含静态链接三协议）
EDK_EXPORT_LIBRARY(demo_lib, kLibMeta, kCategories, kCmdTable, kDataTypes, kConstants, nullptr)
