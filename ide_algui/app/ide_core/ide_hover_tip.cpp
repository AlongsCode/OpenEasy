#include "ide_completion.hpp"
#include "ide_completion_internal.hpp"
#include "ide_lib_hint_table.hpp"
#include "ide_user_hint_table.hpp"
#include "ide_window_types.hpp"

#include "../ec_core/ec_formatter.h"
#include "edk/abi.hpp"
#include "edk/ids.hpp"

#include <algorithm>
#include <cctype>

namespace easycore_ide::core {

namespace {

using namespace completion_detail;

bool is_pure_number_literal(std::string_view sv) noexcept {
    if (sv.empty()) return false;
    bool has_digit = false;
    if (sv.size() > 2 && sv[0] == '0' && (sv[1] == 'x' || sv[1] == 'X')) {
        for (size_t i = 2; i < sv.size(); ++i) {
            const unsigned char c = static_cast<unsigned char>(sv[i]);
            if (!std::isxdigit(c)) return false;
            has_digit = true;
        }
        return has_digit;
    }
    for (char ch : sv) {
        if (ch >= '0' && ch <= '9') { has_digit = true; continue; }
        if (ch == '.' || ch == 'e' || ch == 'E' || ch == '+' || ch == '-') continue;
        return false;
    }
    return has_digit;
}

// 判断 hover_byte 是否处于字符串字面量（"..." / “...”）或行注释内部
bool is_hover_in_string_or_comment(std::string_view line, size_t hover_byte) noexcept {
    const size_t lim = std::min(hover_byte, line.size());
    QuoteScannerState qs;
    for (size_t i = 0; i < line.size(); ) {
        if (i == lim && qs.in_string()) return true;
        if (const size_t n = qs.try_consume(line, i); n > 0) {
            if (i <= lim && lim < i + n) return true;
            i += n;
            continue;
        }
        if (qs.in_string()) {
            const size_t nx = qs.in_ascii ? (i + 1) : utf8_next_cp(line, i);
            if (i <= lim && lim < nx) return true;
            i = nx;
            continue;
        }
        const unsigned char c = static_cast<unsigned char>(line[i]);
        if (c == '\'' || (c == '/' && i + 1 < line.size() && line[i + 1] == '/') ||
            line.substr(i).starts_with("‘") || line.substr(i).starts_with("’")) {
            return lim >= i;
        }
        if (i > lim) break;
        i = utf8_next_cp(line, i);
    }
    return false;
}

// 提取鼠标悬停处的符号或点成员接收者链
bool extract_hover_expr_utf8(std::string_view line, size_t hover_byte,
                             std::string& out_expr, bool& out_followed_by_paren) {
    out_expr.clear();
    out_followed_by_paren = false;
    if (line.empty() || hover_byte >= line.size()) return false;
    // 回退到有效 UTF-8 字符起点
    while (hover_byte > 0 && (static_cast<unsigned char>(line[hover_byte]) & 0xC0u) == 0x80u) {
        --hover_byte;
    }
    if (is_hover_in_string_or_comment(line, hover_byte)) return false;

    size_t probe = hover_byte;
    const char ch0 = line[probe];
    if ((ch0 == '#' || ch0 == '&') && probe + 1 < line.size() &&
        starts_with_ident_char(line.substr(probe + 1))) {
        if (ch0 == '&' && probe > 0 && line[probe - 1] == '&') return false;
        probe += 1;
    } else if (!starts_with_ident_char(line.substr(probe))) {
        return false;
    }

    // 1) 向右仅扩展到当前标识符段末尾（悬停 `按钮1.标题` 的 `按钮1` 时不吞掉 `.标题`）
    size_t seg_end = probe;
    while (seg_end < line.size() && starts_with_ident_char(line.substr(seg_end))) {
        seg_end = utf8_next_cp(line, seg_end);
    }
    // 2) 向左扩展当前标识符段起点
    size_t seg_start = probe;
    while (seg_start > 0) {
        const size_t prev = utf8_prev_cp(line, seg_start);
        if (!starts_with_ident_char(line.substr(prev, seg_start - prev))) break;
        seg_start = prev;
    }
    if (seg_end <= seg_start) return false;

    // 3) 向左检查前导 `#` / `&` 或点成员链 `接收者.成员`
    size_t expr_start = seg_start;
    if (expr_start >= 2 && line.substr(expr_start - 2, 2) == "::") {
        expr_start = find_expr_chain_start(line.substr(0, seg_end));
    } else if (line.substr(seg_end).starts_with("::")) {
        seg_end += 2;
        while (seg_end < line.size() && starts_with_ident_char(line.substr(seg_end)))
            seg_end = utf8_next_cp(line, seg_end);
    } else if (expr_start > 0 && (line[expr_start - 1] == '#' || line[expr_start - 1] == '&')) {
        if (!(line[expr_start - 1] == '&' && expr_start >= 2 && line[expr_start - 2] == '&')) {
            --expr_start;
        }
    } else {
        bool has_dot_before = false;
        size_t before_dot = expr_start;
        if (expr_start >= 1 && line[expr_start - 1] == '.') {
            has_dot_before = true;
            before_dot = expr_start - 1;
        } else if (expr_start >= 3 && line.substr(expr_start - 3, 3) == "．") {
            has_dot_before = true;
            before_dot = expr_start - 3;
        }
        if (has_dot_before && before_dot > 0) {
            const char prev_c = line[before_dot - 1];
            const bool is_receiver_dot = !is_delim_ascii(static_cast<unsigned char>(prev_c)) ||
                                         prev_c == ')' || prev_c == ']';
            if (is_receiver_dot) {
                expr_start = find_expr_chain_start(line.substr(0, seg_end));
                // 如果链头是行首 `.如果` 类前导点号，剥离它
                if (expr_start < seg_end && line[expr_start] == '.') ++expr_start;
                else if (expr_start + 3 <= seg_end && line.substr(expr_start, 3) == "．") expr_start += 3;
            }
        }
    }

    const std::string_view expr = trim_easy_ws_sv(line.substr(expr_start, seg_end - expr_start));
    if (expr.empty() || is_pure_number_literal(expr)) return false;

    // 检查标识符之后（跳过空格）是否紧跟调用括号 '(' / '（'
    size_t after = seg_end;
    while (after < line.size()) {
        if (line[after] == ' ' || line[after] == '\t') { ++after; continue; }
        if (line.substr(after).starts_with("　")) { after += 3; continue; }
        break;
    }
    if (after < line.size() && (line[after] == '(' || line.substr(after).starts_with("（"))) {
        out_followed_by_paren = true;
    }

    out_expr.assign(expr);
    return true;
}

std::string normalize_heading_key(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ) {
        const unsigned char c = static_cast<unsigned char>(raw[i]);
        if (c == ' ' || c == '\t' || c == ':' || c == '\r' || c == '\n') {
            ++i;
            continue;
        }
        if (raw.substr(i).starts_with("　") || raw.substr(i).starts_with("：")) {
            i += 3;
            continue;
        }
        const size_t nx = utf8_next_cp(raw, i);
        out.append(raw.substr(i, nx - i));
        i = nx;
    }
    return out;
}

const char* lookup_table_header_guide(std::string_view raw_heading, std::string& out_title) {
    const std::string key = normalize_heading_key(raw_heading);
    if (key.empty()) return nullptr;
    out_title = key;
    if (key == "程序集名" || key == "窗口程序集名") {
        return "当前程序集的名称；可包含程序集变量与若干子程序，程序集变量可在同程序集所有子程序中共享访问。";
    }
    if (key == "类名") {
        return "当前类模块的名称；可作为自定义对象类型在代码中声明变量，并支持继承与成员方法封装。";
    }
    if (key == "基类") {
        return "指定当前类所继承的父类名称；留空表示不继承任何基类。";
    }
    if (key == "子程序名" || key == "方法名") {
        return "子程序或类方法的标识符名称；在代码中可通过“名称 (参数...)”调用，或通过“&名称”取子程序指针。";
    }
    if (key == "返回值类型") {
        return "指定子程序或动态库命令的返回值数据类型；留空表示无返回值。";
    }
    if (key == "变量名") {
        return "变量标识符名称；在作用域内可用于存储、读取与修改数据。";
    }
    if (key == "私有成员名") {
        return "类模块的私有成员变量名，仅允许在当前类的方法内部直接访问。";
    }
    if (key == "全局变量名") {
        return "全局变量的标识符名称；可在整个工程的所有程序集与子程序中直接读写。";
    }
    if (key == "参数名") {
        return "子程序或动态库命令的形参名称；调用时按声明顺序传入对应实参。";
    }
    if (key == "类型") {
        return "指定变量、参数或成员的数据类型（如整数型、文本型、逻辑型、自定义数据类型、类或窗口组件）。";
    }
    if (key == "静态") {
        return "勾选后该局部变量在程序运行期间仅初始化一次，每次调用子程序时保留上次退出时的数值。";
    }
    if (key == "数组") {
        return "设置数组各维度上限（如“0”表示动态空数组，“10”表示一维数组，“3, 4”表示二维数组）；留空表示非数组。";
    }
    if (key == "参考") {
        return "勾选后参数按引用传递，子程序内对该参数的修改将直接写回调用方传入的变量。";
    }
    if (key == "可空") {
        return "勾选后调用方在调用该子程序时可以省略此参数（可用“是否为空”检测）。";
    }
    if (key == "公开") {
        return "勾选后在编译为易模块（.ec）或跨模块引用时，该符号对外界工程可见。";
    }
    if (key == "易包") {
        return "填写所属易包名称后，该子程序将记录到易包信息段（0x0D）作为易包接口导出；留空表示普通子程序。";
    }
    if (key == "属性名" || key == "扩展属性") {
        return "声明的扩展属性名称（如 JSON名、忽略JSON、空值省略、必填、易包、可错误、异步 等）；在非空属性格按回车可追加多条属性。";
    }
    if (key == "属性值") {
        return "当前扩展属性对应的取值（布尔属性支持 真/假 下拉补全，文本与数值属性按属性定义解释）。";
    }
    if (key == "传址") {
        return "勾选后成员或动态库参数以内存地址（指针）方式传递，常用于结构体指针与系统 API 输出缓冲区。";
    }
    if (key == "备注") {
        return "说明与注释文字，仅用于阅读与文档提示，不影响程序编译与运行。";
    }
    if (key == "动态库命令名" || key == "DLL命令名" || key == "Dll命令名" || key == "dll命令名") {
        out_title = "动态库命令名";
        return "在易语言代码中调用该外部动态库函数时使用的名称。";
    }
    if (key == "库文件名") {
        return "外部动态库文件名或路径（如 user32.dll、libc.so.6、libSystem.dylib），Windows 下可省略 .dll 后缀。";
    }
    if (key == "在库中对应命令名") {
        return "目标动态库中实际导出的函数名（区分大小写）；Windows 下以“@”开头时可按序号或 stdcall 修饰名导入。";
    }
    if (key == "数据类型名") {
        return "自定义复合数据结构（结构体）的名称；可在变量、参数与返回值类型中直接引用。";
    }
    if (key == "成员名") {
        return "自定义数据类型中的字段名称；可通过“结构体变量.成员名”语法访问。";
    }
    if (key == "常量名称") {
        return "工程常量的标识符名称；在代码中必须以“#常量名称”形式引用。";
    }
    if (key == "常量值") {
        return "常量所绑定的固定值（支持数值、文本、逻辑值、日期时间与多行长文本）。";
    }
    if (key == "图片名称" || key == "声音名称" || key == "资源名称") {
        return "嵌入工程的图片或声音资源名称；在代码中通过“#资源名称”直接作为字节集引用。";
    }
    if (key == "内容") {
        return "已嵌入工程的二进制资源内容（图片或音频数据），将随可执行文件一同编译打包。";
    }
    if (key == "保留") {
        return "易语言程序集头部的系统保留栏位。";
    }
    return nullptr;
}

struct BasicTypeDoc {
    const char* name;
    const char* english;
    const char* size_hint;
    const char* desc;
};

constexpr BasicTypeDoc kBasicTypeDocs[] = {
    {"字节型",       "Byte",     "1 字节无符号整数", "存储 0 ~ 255 之间的无符号整数值。"},
    {"短整数型",     "Short",    "2 字节有符号整数", "存储 -32,768 ~ 32,767 之间的有符号整数。"},
    {"整数型",       "Int",      "4 字节有符号整数", "存储 -2,147,483,648 ~ 2,147,483,647 之间的有符号整数，易语言最常用数值类型。"},
    {"长整数型",     "Int64",    "8 字节有符号整数", "存储 64 位有符号大整数（-9.22×10¹⁸ ~ 9.22×10¹⁸）。"},
    {"短正整数型",   "UInt16",   "2 字节无符号整数", "存储 0 ~ 65,535 之间的 16 位无符号整数（WORD）。"},
    {"正整数型",     "UInt32",   "4 字节无符号整数", "存储 0 ~ 4,294,967,295 之间的 32 位无符号整数（DWORD）。"},
    {"长正整数型",   "UInt64",   "8 字节无符号整数", "存储 0 ~ 1.84×10¹⁹ 之间的 64 位无符号大整数（QWORD）。"},
    {"平台整数型",   "IntPtr",   "平台指针宽有符号整数", "随目标架构自适应 32/64 位指针宽度的有符号整数（intptr_t）。"},
    {"平台正整数型", "UIntPtr",  "平台指针宽无符号整数", "随目标架构自适应 32/64 位指针宽度的无符号地址类型（uintptr_t）。"},
    {"小数型",       "Float",    "4 字节单精度浮点", "IEEE 754 单精度浮点数，约 7 位有效数字。"},
    {"双精度小数型", "Double",   "8 字节双精度浮点", "IEEE 754 双精度浮点数，约 15~16 位有效数字。"},
    {"逻辑型",       "Bool",     "布尔逻辑值",       "仅包含“真”或“假”两个取值，用于条件判断与循环控制。"},
    {"日期时间型",   "DateTime", "8 字节日期时间",   "表示公历年、月、日、时、分、秒，支持 [2026年12月4日] 常量写法。"},
    {"子程序指针",   "SubPtr",   "子程序入口地址",   "保存子程序的内存入口地址，可通过“&子程序名”获取并配合回调函数使用。"},
    {"文本型",       "Text",     "变长字符串",       "以空字符结尾的文本序列，支持 + 连接、引号字面量与核心文本命令操作。"},
    {"字节集",       "Bin",      "原始二进制数据",   "变长原始字节数组，常用于文件读写、图片资源、网络通信与内存操作。"},
    {"通用型",       "Any",      "通配参数类型",     "命令形参专用通配类型，可接受任意基本数据类型实参。"},
    {"条件语句型",   "Cond",     "条件表达式类型",   "仅用于流程控制命令，要求传入计算结果为逻辑型的条件表达式。"},
};

const BasicTypeDoc* find_basic_type_doc(std::string_view name) noexcept {
    for (const auto& t : kBasicTypeDocs) {
        if (name == t.name || ascii_iequal(name, t.english)) return &t;
    }
    return nullptr;
}

struct FlowKeywordDoc {
    const char* name;
    const char* english;
    const char* tag;
    const char* sig;
    const char* desc;
};

constexpr FlowKeywordDoc kFlowKeywordDocs[] = {
    {"如果",       "ife",         "流程控制",   "(条件)",                                   "双分支条件判断块：条件为真时执行真分支，否则执行“否则”分支，以“如果结束”收尾。"},
    {"如果真",     "if",          "流程控制",   "(条件)",                                   "单分支条件判断块：仅当条件为真时执行块内语句，以“如果真结束”收尾。"},
    {"条件判断",   "condswitch",  "条件编译",   "(启用条件)",                               "按顺序编译首个满足宏条件的分支。均不满足时编译条件默认分支。"},
    {"判断开始",   "switch",      "流程控制",   "(条件)",                                   "多路条件分支块源码入口：在编辑视图中与“判断”统一显示，依次测试各分支条件，均不满足时执行“默认”分支。"},
    {"判断",       "switch",      "流程控制",   "(条件)",                                   "多路条件分支块：首条开启判断块，块内后续“判断”追加分支条件，均不满足时执行“默认”分支。"},
    {"计次循环首", "counter",     "流程控制",   "(循环次数, [已循环次数记录变量])",         "按指定次数重复执行循环体，每次迭代自动递增可选计数变量（从 1 开始）。"},
    {"计次循环尾", "CounterLoop", "流程控制",   "()",                                       "配对结束“计次循环首”代码块，返回循环头判断是否继续下一次迭代。"},
    {"判断循环首", "while",       "流程控制",   "(条件)",                                   "前测条件循环：每次进入循环体前检查条件，条件为真时继续执行。"},
    {"判断循环尾", "wend",        "流程控制",   "()",                                       "配对结束“判断循环首”代码块，跳转回循环头重新测试条件。"},
    {"循环判断首", "DoWhile",     "流程控制",   "()",                                       "后测条件循环入口：先执行一次循环体，再由“循环判断尾”判断是否继续。"},
    {"循环判断尾", "loop",        "流程控制",   "(条件)",                                   "后测条件循环尾部：当条件为真时返回“循环判断首”继续循环，否则退出。"},
    {"变量循环首", "for",         "流程控制",   "(起始值, 目标值, 递增值, [循环变量])",     "步进变量循环：按固定递增值（可正可负）从起始值迭代至目标值。"},
    {"变量循环尾", "next",        "流程控制",   "()",                                       "配对结束“变量循环首”代码块，自动步进循环变量并判断边界。"},
    {"返回",       "return",      "流程控制",   "([返回值])",                               "立即退出当前子程序；若子程序声明了返回值类型，可将结果返回给调用方。"},
    {"跳出循环",   "break",       "流程控制",   "()",                                       "立即中止当前最内层循环，跳转到该循环尾之后的下一条语句。"},
    {"到循环尾",   "continue",    "流程控制",   "()",                                       "跳过当前循环体剩余语句，直接进入下一次循环条件判断或计数递增。"},
    {"结束",       "end",         "流程控制",   "()",                                       "立即结束当前易语言应用程序的运行并退出进程。"},
    {"并发",       "ConcurrentBegin", "流程控制", "([超时毫秒: 整数型])",                   "结构化并发块：块内彼此独立的调用将自动并发执行，并在“并发结束”处自动汇合全部结果；可选参数指定超时毫秒数（<= 0 不限超时）。"},
    {"并发结束",   "ConcurrentEnd",   "流程控制", "()",                                     "配对结束“并发”代码块，等待并汇合块内全部并发任务结果。"},
    {"尝试",       "TryBegin",        "流程控制", "()",                                     "结构化错误边界块：块内调用“.属性 可错误, 真”子程序失败时，自动转入配对的“出错”分支处理。"},
    {"出错",       "TryCatch",        "流程控制", "([错误: 错误信息])",                     "错误捕获分支：紧跟在“尝试”块之后，接收并处理尝试分支中抛出的错误信息。"},
    {"尝试结束",   "TryEnd",          "流程控制", "()",                                     "配对结束“尝试 ... 出错”错误处理块。"},
    {"返回错误",   "ReturnError",     "流程控制", "(错误消息: 文本型, [错误码: 整数型])",    "在标记“.属性 可错误, 真”的子程序中返回结构化错误，交由外层“尝试/出错”捕获或继续向上传播。"},
    {"异步",       "AsyncSpawn",      "流程控制", "(异步表达式)",                           "并发启动一个异步子程序或耗时调用，立即返回异步任务句柄（长整数型）。"},
    {"等待",       "Await",           "流程控制", "(异步任务)",                             "等待异步任务完成并返回其结果（在“.属性 异步, 真”子程序内非阻塞挂起协程）。"},
    {"异步延时",   "AsyncSleep",      "流程控制", "(延时毫秒: 整数型)",                     "非阻塞异步延时指定毫秒数，可在“并发”块内与其他任务并发执行。"},
    {"等待全部",   "AsyncWaitAll",    "流程控制", "(异步任务, ...)",                        "并发等待多个异步任务全部完成并返回逻辑真。"},
    {"真",         "true",        "逻辑常量",   "= 真 (逻辑型)",                            "逻辑型真值常量，表示条件成立。"},
    {"假",         "false",       "逻辑常量",   "= 假 (逻辑型)",                            "逻辑型假值常量，表示条件不成立。"},
    {"且",         "and",         "逻辑运算符", "(条件1 且 条件2) → 逻辑型",                "逻辑与运算：两侧条件同时为真时返回真，否则返回假。"},
    {"或",         "or",          "逻辑运算符", "(条件1 或 条件2) → 逻辑型",                "逻辑或运算：任意一侧条件为真时即返回真，两侧均为假时返回假。"},
    {"非",         "not",         "逻辑运算符", "非 (条件) → 逻辑型",                       "逻辑取反运算：将真转为假、假转为真。"},
};

const FlowKeywordDoc* find_flow_keyword_doc(std::string_view name) noexcept {
    for (const auto& kw : kFlowKeywordDocs) {
        if (name == kw.name || ascii_iequal(name, kw.english)) return &kw;
    }
    return nullptr;
}

std::string format_sig_params_compact(const SignatureHelpResult& sig) {
    std::string out = "(";
    for (size_t i = 0; i < sig.params.size(); ++i) {
        if (i > 0) out += ", ";
        const auto& p = sig.params[i];
        if (p.optional) out.push_back('[');
        if (!p.flags.empty()) {
            // 若已用 [...] 标示可空，避免同时打印冗余的 "可空" 字样
            std::string fl = p.flags;
            if (p.optional) {
                const size_t kp = fl.find("可空");
                if (kp != std::string::npos) {
                    fl.erase(kp, std::string_view("可空").size());
                    fl = trim_easy_ws_str(fl);
                    for (size_t sp = fl.find("  "); sp != std::string::npos; sp = fl.find("  ")) {
                        fl.erase(sp, 1);
                    }
                }
            }
            if (!fl.empty()) {
                out += fl;
                out.push_back(' ');
            }
        }
        out += p.name;
        if (!p.type_name.empty()) {
            out += ": ";
            out += p.type_name;
        }
        if (p.optional) out.push_back(']');
    }
    if (sig.variadic) {
        if (!sig.params.empty()) out += ", ";
        out += "...";
    }
    out.push_back(')');
    return out;
}

std::string format_param_docs_summary(const std::vector<SignatureParam>& params) {
    std::string out;
    size_t shown = 0;
    for (const auto& p : params) {
        if (p.remark.empty()) continue;
        if (shown >= 10) {
            out += "\n...";
            break;
        }
        if (!out.empty()) out.push_back('\n');
        out += "• ";
        out += p.name;
        out += "：";
        out += p.remark;
        ++shown;
    }
    return out;
}

std::string append_array_suffix(std::string type_name, std::string_view array_spec) {
    if (!array_spec.empty()) {
        type_name += "[";
        type_name += array_spec;
        type_name += "]";
    }
    return type_name;
}

std::string join_meta(std::string_view a, std::string_view b) {
    if (a.empty()) return std::string(b);
    if (b.empty()) return std::string(a);
    std::string out(a);
    out += "  ·  ";
    out += b;
    return out;
}

bool build_type_hover_tip(const CompletionRequest& creq,
                          const LiveSymbolIndex& live,
                          std::string_view type_name,
                          HoverTipResult& out) {
    type_name = trim_easy_ws_sv(type_name);
    if (type_name.empty()) return false;

    // 1) 基本数据类型
    if (const auto* bt = find_basic_type_doc(type_name)) {
        out.active = true;
        out.kind = CompletionKind::Type;
        out.kind_tag = "基本数据类型";
        out.title = bt->name;
        out.meta_line = join_meta(std::string("英文名: ") + bt->english, bt->size_hint);
        out.description = bt->desc;
        return true;
    }

    // 2) 实时自定义数据类型
    for (const auto& st : live.structs) {
        if (st.name != type_name) continue;
        out.active = true;
        out.kind = CompletionKind::Type;
        out.kind_tag = "自定义数据类型";
        out.title = st.name;
        out.meta_line = "成员数: " + std::to_string(st.members.size());
        std::string desc = st.remark;
        if (!st.members.empty()) {
            if (!desc.empty()) desc.push_back('\n');
            desc += "成员：";
            const size_t n = std::min<size_t>(st.members.size(), 5);
            for (size_t i = 0; i < n; ++i) {
                if (i > 0) desc += "，";
                desc += st.members[i].name;
                if (!st.members[i].type_name.empty()) {
                    desc += " (";
                    desc += append_array_suffix(st.members[i].type_name, st.members[i].array_spec);
                    desc += ")";
                }
            }
            if (st.members.size() > n) desc += " 等";
        }
        out.description = std::move(desc);
        {
            UserTypeInfo ti;
            ti.name = st.name;
            ti.remark = st.remark;
            ti.tag = "自定义数据类型";
            for (const auto& m : st.members) {
                UserTypeMember um;
                um.name = m.name;
                um.type_text = m.type_name.empty() ? std::string("—") : append_array_suffix(m.type_name, m.array_spec);
                um.remark = m.remark;
                um.is_array = !m.array_spec.empty() || ut::flags_has(m.flags, "数组");
                ti.members.push_back(std::move(um));
            }
            out.table_doc = build_user_datatype_table(ti);
        }
        return true;
    }

    // 3) 实时类模块
    for (const auto& cls : live.classes) {
        if (cls.name != type_name) continue;
        out.active = true;
        out.kind = CompletionKind::Type;
        out.kind_tag = "类模块";
        out.title = cls.name;
        std::string m1 = cls.base_class.empty() ? std::string{} : ("基类: " + cls.base_class);
        std::string m2 = "方法数: " + std::to_string(cls.methods.size());
        out.meta_line = join_meta(m1, m2);
        out.description = cls.remark.empty() ? "自定义类模块类型，可通过“对象.方法()”访问公开成员。" : cls.remark;
        return true;
    }

    // 4) 已保存工程自定义数据类型 / 类模块 / 窗体
    if (creq.project) {
        for (const auto& dt : creq.project->program.dataTypes) {
            if (dt.name != type_name) continue;
            const std::string_view mod_name = (dt.flags & 0x02u)
                ? find_module_name_for_id(*creq.project, dt.id) : std::string_view{};
            out.active = true;
            out.kind = CompletionKind::Type;
            out.kind_tag = !mod_name.empty() ? "模块数据类型" : "自定义数据类型";
            out.title = dt.name;
            out.meta_line = join_meta(
                !mod_name.empty() ? ("所属易模块: " + std::string(mod_name)) : std::string{},
                "成员数: " + std::to_string(dt.memberList.size()));
            std::string desc = dt.remark;
            if (!dt.memberList.empty()) {
                if (!desc.empty()) desc.push_back('\n');
                desc += "成员：";
                const size_t n = std::min<size_t>(dt.memberList.size(), 5);
                for (size_t i = 0; i < n; ++i) {
                    if (i > 0) desc += "，";
                    desc += dt.memberList[i].name;
                    const std::string mt = describe_type(creq.project, creq.sdk, dt.memberList[i].type);
                    if (!mt.empty()) {
                        desc += " (" + mt + ")";
                    }
                }
                if (dt.memberList.size() > n) desc += " 等";
            }
            out.description = std::move(desc);
            {
                UserTypeInfo ti;
                ti.name = dt.name;
                ti.remark = dt.remark;
                ti.tag = "自定义数据类型";
                ti.is_public = (dt.flags & 0x0001u) != 0;
                for (const auto& m : dt.memberList) {
                    UserTypeMember um;
                    um.name = m.name;
                    um.type_text = describe_type(creq.project, creq.sdk, m.type);
                    um.remark = m.remark;
                    um.is_array = !ec::core::array_dims_text(m).empty();
                    ti.members.push_back(std::move(um));
                }
                out.table_doc = build_user_datatype_table(ti);
            }
            return true;
        }
        for (const auto& a : creq.project->program.assemblies) {
            if (!a.IsClass() || a.name != type_name) continue;
            std::string_view mod_name;
            const bool is_mod_cls = is_imported_module_assembly(*creq.project, a, &mod_name);
            out.active = true;
            out.kind = CompletionKind::Type;
            out.kind_tag = (is_mod_cls && !mod_name.empty()) ? "模块类" : "类模块";
            out.title = a.name;
            size_t mcnt = 0;
            for (const auto& h : creq.project->program.handlers) {
                if (h.assembly == a.id) ++mcnt;
            }
            std::string base_str;
            if (a.baseClass != 0u && a.baseClass != 0xFFFFFFFFu) {
                const std::string bn = describe_type(creq.project, creq.sdk, a.baseClass);
                if (!bn.empty()) base_str = "基类: " + bn;
            }
            std::string mod_str = (is_mod_cls && !mod_name.empty())
                ? ("所属易模块: " + std::string(mod_name)) : std::string{};
            out.meta_line = join_meta(
                join_meta(mod_str, base_str),
                "成员: " + std::to_string(a.variableList.size()) + "  ·  方法: " + std::to_string(mcnt));
            out.description = a.remark.empty()
                ? (is_mod_cls ? "易模块公开类模块。" : "工程内定义的类模块。") : a.remark;
            return true;
        }
        for (const auto& f : visible_forms(*creq.project)) {
            if (f.name != type_name) continue;
            out.active = true;
            out.kind = CompletionKind::Member;
            out.kind_tag = "窗口对象";
            out.title = f.name;
            size_t ucnt = 0;
            for (const auto& u : f.units) {
                if (u.parent != 0u) ++ucnt;
            }
            out.meta_line = "子组件数: " + std::to_string(ucnt);
            out.description = "工程窗体对象，可通过“" + f.name + ".组件名”访问窗口内各控件。";
            return true;
        }
    }

    // 5) 支持库数据类型 / 窗口组件类型 / 枚举类型
    if (creq.sdk) {
        if (const auto* tm = find_sdk_type_for_req(creq, type_name)) {
            out.active = true;
            out.kind = CompletionKind::Type;
            out.kind_tag = tm->is_window_unit ? "窗口组件类型" : (tm->is_enum ? "枚举数据类型" : "支持库数据类型");
            out.title = tm->name;
            std::string eng = tm->english.empty() ? std::string{} : ("英文名: " + tm->english);
            std::string src = resolve_sdk_lib_display_name(creq.sdk, tm->library_slot);
            out.meta_line = join_meta(eng, src);
            std::string desc = tm->explain;
            if (desc.empty()) {
                if (tm->is_window_unit) {
                    desc = "支持库窗口组件对象类型";
                    if (!tm->properties.empty()) {
                        desc += "，包含 " + std::to_string(tm->properties.size()) + " 个属性";
                    }
                    if (!tm->method_cmd_ids.empty()) {
                        desc += "、" + std::to_string(tm->method_cmd_ids.size()) + " 个方法";
                    }
                    desc += "。";
                } else if (tm->is_enum) {
                    desc = "枚举常量集合，可通过“#" + tm->name + ".成员”引用。";
                } else {
                    desc = "支持库复合数据类型。";
                }
            }
            out.description = std::move(desc);
            return true;
        }
    }

    return false;
}

bool build_constant_hover_tip(const CompletionRequest& creq,
                              const LiveSymbolIndex& live,
                              std::string_view name_no_hash,
                              HoverTipResult& out) {
    name_no_hash = trim_easy_ws_sv(name_no_hash);
    if (name_no_hash.empty()) return false;

    // 0) 枚举常量 `#类型.成员`
    size_t dot_pos = 0, dot_len = 0;
    if (find_last_dot_utf8(name_no_hash, dot_pos, dot_len) && dot_pos > 0 && creq.sdk) {
        const std::string_view tq = name_no_hash.substr(0, dot_pos);
        const std::string_view eq = name_no_hash.substr(dot_pos + dot_len);
        if (const auto* tm = find_sdk_type_for_req(creq, tq)) {
            for (const auto& el : tm->properties) {
                if (el.name == eq || (!el.english.empty() && ascii_iequal(el.english, eq))) {
                    out.active = true;
                    out.kind = CompletionKind::Constant;
                    out.kind_tag = "枚举成员";
                    out.title = "#" + tm->name + "." + el.name;
                    out.return_type = tm->name;
                    if (!el.english.empty()) out.meta_line = "英文名: " + el.english;
                    out.description = "支持库枚举类型“" + tm->name + "”的常量成员。";
                    return true;
                }
            }
        }
    }

    // 1) 实时未保存常量/图片/声音资源
    for (const auto& c : live.constants) {
        if (c.name != name_no_hash) continue;
        out.active = true;
        out.kind = CompletionKind::Constant;
        out.kind_tag = (c.res_kind == 1u || c.res_kind == 2u) ? "资源文件" : "工程常量";
        out.title = "#" + c.name;
        const bool live_long_text = (c.res_kind == 0u) && is_constant_length_placeholder(c.value);
        if (!live_long_text && !c.value.empty()) out.signature = "= " + c.value;
        out.description = c.remark.empty()
            ? (c.res_kind == 1u ? "工程内嵌图片资源，运行时以字节集形式读取。"
                                : (c.res_kind == 2u ? "工程内嵌声音资源，运行时以字节集形式读取。"
                                                    : (live_long_text ? "" : "当前工程中定义的常量。")))
            : c.remark;
        {
            UserConstInfo ci;
            ci.name = c.name;
            ci.value = live_long_text ? std::string{} : c.value;
            ci.remark = c.remark;
            ci.tag = out.kind_tag;
            ci.is_public = c.is_public;
            ci.is_long_text = live_long_text;
            if (c.res_kind == 1u || c.res_kind == 2u) {
                ci.type_name = "字节集";
                if (c.value.ends_with("字节")) ci.length_text = c.value;
                ci.value.clear();
            }
            out.table_doc = build_user_constant_table(ci);
        }
        return true;
    }

    // 2) 已保存工程常量/资源（含已引用易模块公开常量桩）
    if (creq.project) {
        for (const auto& c : creq.project->resource.constants) {
            if (c.name != name_no_hash) continue;
            const std::string_view mod_name = c.hidden
                ? find_module_name_for_id(*creq.project, c.id) : std::string_view{};
            if (c.hidden && mod_name.empty()) continue;
            out.active = true;
            out.kind = CompletionKind::Constant;
            const bool is_pic = (c.kind == edk::ids::ResourceKind::Picture);
            const bool is_snd = (c.kind == edk::ids::ResourceKind::Sound);
            if (!mod_name.empty()) {
                out.kind_tag = (is_pic || is_snd) ? "模块资源文件" : "模块常量";
            } else {
                out.kind_tag = (is_pic || is_snd) ? "资源文件" : "工程常量";
            }
            out.title = "#" + c.name;
            const std::string val = ec::core::format_constant_display(c);
            const bool saved_long_text =
                (c.kind == edk::ids::ResourceKind::Constant) &&
                ((c.type & eobjparse::sections::kConstantLongTextFlag) != 0u ||
                 constant_text_uses_length_placeholder(c.decodedValue.text));
            if (!saved_long_text && !val.empty()) out.signature = "= " + val;
            std::string mod_meta = !mod_name.empty() ? ("所属易模块: " + std::string(mod_name)) : std::string{};
            if (is_pic || is_snd) {
                out.return_type = "字节集";
                const size_t payload_bytes = ec::core::binary_payload_size(c);
                std::string sz_meta = "资源大小: " + std::to_string(payload_bytes) + " 字节";
                out.meta_line = join_meta(mod_meta, sz_meta);
            } else {
                out.meta_line = std::move(mod_meta);
                using Kind = eobjparse::sections::ConstantValue::Kind;
                switch (c.decodedValue.kind) {
                    case Kind::Number:   out.return_type = "双精度小数型"; break;
                    case Kind::Boolean:  out.return_type = "逻辑型"; break;
                    case Kind::DateTime: out.return_type = "日期时间型"; break;
                    case Kind::Text:     out.return_type = "文本型"; break;
                    default: break;
                }
            }
            out.description = c.remark;
            {
                UserConstInfo ci;
                ci.name = c.name;
                ci.value = saved_long_text ? std::string{} : val;
                ci.remark = c.remark;
                ci.tag = out.kind_tag;
                ci.is_public = !mod_name.empty() || eobjparse::sections::IsConstantPublic(c.type);
                ci.is_long_text = saved_long_text;
                if (is_pic || is_snd) {
                    ci.type_name = "字节集";
                    ci.length_text = std::to_string(ec::core::binary_payload_size(c)) + " 字节";
                    ci.value.clear();
                }
                else if (saved_long_text) ci.type_name = "文本型";
                else if (!out.return_type.empty()) {
                    if (out.return_type == "双精度小数型" || out.return_type == "整数型") ci.type_name = "数值型";
                    else ci.type_name = out.return_type;
                }
                out.table_doc = build_user_constant_table(ci);
            }
            return true;
        }
    }

    // 3) 实载支持库常量
    if (creq.sdk) {
        if (const auto* lc = creq.sdk->find_const(name_no_hash)) {
            out.active = true;
            out.kind = CompletionKind::Constant;
            out.kind_tag = lc->library_slot == 0u ? "核心库常量" : "支持库常量";
            out.title = "#" + lc->name;
            std::string eng = lc->english.empty() ? std::string{} : ("英文名: " + lc->english);
            std::string src = resolve_sdk_lib_display_name(creq.sdk, lc->library_slot);
            out.meta_line = join_meta(eng, src);
            if (!lc->explain.empty()) {
                out.description = lc->explain;
            }
            out.table_doc = build_lib_constant_table(*lc);
            return true;
        }
    }

    // 4) 枚举类型名 `#枚举名`
    if (creq.sdk) {
        if (const auto* tm = find_sdk_type_for_req(creq, name_no_hash); tm && tm->is_enum) {
            out.active = true;
            out.kind = CompletionKind::Constant;
            out.kind_tag = "枚举类型";
            out.title = "#" + tm->name;
            if (!tm->english.empty()) out.meta_line = "英文名: " + tm->english;
            out.description = "支持库枚举常量集合，共 " + std::to_string(tm->properties.size()) + " 个枚举值。";
            return true;
        }
    }

    return false;
}

bool build_callable_hover_tip(const CompletionRequest& creq,
                              const LiveSymbolIndex& live,
                              std::string_view expr,
                              bool is_sub_ptr,
                              HoverTipResult& out,
                              const std::string& decl_attr_name = {},
                              const std::string& decl_attr_value = {},
                              const std::vector<std::string>& param_attr_names = {},
                              const std::vector<std::string>& param_attr_values = {},
                              const std::vector<std::pair<std::string, std::string>>& sub_attrs = {},
                              const std::vector<std::vector<std::pair<std::string, std::string>>>& param_attrs = {}) {
    SignatureHelpResult sig;
    if (!resolve_callee_signature_impl(creq, live, expr, sig) || !sig.active) {
        return false;
    }

    out.active = true;
    out.kind = is_sub_ptr ? CompletionKind::Keyword : CompletionKind::Command;
    out.kind_tag = is_sub_ptr ? "子程序指针" : sig.kind_tag;
    out.title = is_sub_ptr ? ("&" + sig.callee_name) : sig.callee_name;
    out.return_type = is_sub_ptr ? "子程序指针" : sig.return_type;
    out.signature = format_sig_params_compact(sig);

    // 补充来源元信息、备注与命令中文说明
    std::string meta_a;
    std::string meta_b;
    std::string desc;

    if (is_sub_ptr && !sig.return_type.empty()) {
        meta_a = "目标返回: " + sig.return_type;
    }

    // 1) 查实时子程序 / 类方法备注与归属
    bool matched_user = false;
    bool table_public = false; // 子程序/方法是否公开（提示表格「公开」列）
    for (const auto& s : live.subs) {
        if (s.name == sig.callee_name) {
            matched_user = true;
            if (s.is_public) { meta_a = join_meta(meta_a, "公开"); table_public = true; }
            if (!live.active_asm_name.empty()) meta_b = "程序集: " + live.active_asm_name;
            desc = s.remark;
            break;
        }
    }
    if (!matched_user) {
        for (const auto& cls : live.classes) {
            for (const auto& m : cls.methods) {
                if (m.name == sig.callee_name || (cls.name + "." + m.name) == sig.callee_name) {
                    matched_user = true;
                    if (m.is_public) { meta_a = join_meta(meta_a, "公开"); table_public = true; }
                    meta_b = "所属类: " + cls.name;
                    desc = m.remark;
                    break;
                }
            }
            if (matched_user) break;
        }
    }
    // 2) 查实时 DLL 命令库文件与导出函数
    if (!matched_user) {
        for (const auto& d : live.dll_cmds) {
            if (d.name == sig.callee_name || (!d.api.empty() && ascii_iequal(d.api, expr))) {
                matched_user = true;
                out.kind_tag = "动态库命令";
                if (!d.library.empty()) meta_a = "库文件: " + d.library;
                if (!d.api.empty()) meta_b = "导出函数: " + d.api;
                desc = d.remark;
                break;
            }
        }
    }
    // 3) 查已保存工程子程序与 DLL 命令
    if (!matched_user && creq.project) {
        const CallName sig_key(sig.callee_name);
        for (const auto& h : creq.project->program.handlers) {
            if (!declaration_enabled(*creq.project, h)) continue;
            if (h.name == sig_key.name ||
                (sig.callee_name.size() > h.name.size() + 1 &&
                 sig.callee_name.ends_with("." + h.name))) {
                const auto* a = creq.project->program.FindAssembly(h.assembly);
                std::string_view mod_name;
                if (is_imported_module_handler(*creq.project, h, a, &mod_name)) {
                    if (!sig_key.source.empty() && !mod_name.empty() && !ascii_iequal(sig_key.source, mod_name)) {
                        continue;
                    }
                    matched_user = true;
                    if (h.IsPublic()) { meta_a = join_meta(meta_a, "公开"); table_public = true; }
                    if (a && a->IsClass()) {
                        meta_b = join_meta("所属类: " + a->name,
                            !mod_name.empty() ? ("所属易模块: " + std::string(mod_name)) : std::string{});
                    } else if (!mod_name.empty()) {
                        meta_b = "所属易模块: " + std::string(mod_name);
                    }
                    desc = h.remark;
                    break;
                }
                if (!sig_key.source.empty() && (!a || !ascii_iequal(sig_key.source, a->name))) {
                    continue;
                }
                matched_user = true;
                if (h.IsPublic()) { meta_a = join_meta(meta_a, "公开"); table_public = true; }
                if (a) {
                    meta_b = std::string(a->IsClass() ? "所属类: " : "所属程序集: ") + a->name;
                }
                desc = h.remark;
                break;
            }
        }
        if (!matched_user) {
            for (const auto& d : creq.project->program.dllCommands) {
                if (d.name == sig_key.name || (!d.api.empty() && ascii_iequal(d.api, expr))) {
                    const std::string_view mod_name = d.IsHidden()
                        ? find_module_name_for_id(*creq.project, d.id) : std::string_view{};
                    if (!sig_key.source.empty() && (mod_name.empty() || !ascii_iequal(sig_key.source, mod_name))) {
                        continue;
                    }
                    matched_user = true;
                    out.kind_tag = !mod_name.empty() ? "模块动态库命令" : "动态库命令";
                    if (!d.library.empty()) meta_a = "库文件: " + d.library;
                    std::string api_str = !d.api.empty() ? ("导出函数: " + d.api) : std::string{};
                    meta_b = join_meta(api_str, !mod_name.empty() ? ("所属易模块: " + std::string(mod_name)) : std::string{});
                    desc = d.remark;
                    break;
                }
            }
        }
    }
    // 4) 查核心命令 / 支持库命令分类与 LIB_INFO 中文说明
    if (!matched_user) {
        if (!sig.english.empty()) meta_a = "英文名: " + sig.english;
        // 剥离对象前缀 `按钮.移动` -> `移动`
        std::string_view bare = sig.callee_name;
        const size_t dot = bare.rfind('.');
        if (dot != std::string_view::npos) bare.remove_prefix(dot + 1);

        if (!sig.library_name.empty()) {
            meta_b = sig.category_name.empty()
                ? sig.library_name
                : (sig.library_name + " -> " + sig.category_name);
        } else if (sig.kind_tag == "核心命令") {
            meta_b = "系统核心支持库";
        } else if (sig.kind_tag == "支持库命令") {
            meta_b = "扩展支持库";
        }
        if (!sig.explain.empty()) {
            desc = sig.explain;
        } else if (const auto* kw = find_flow_keyword_doc(bare)) {
            out.kind = CompletionKind::Keyword;
            out.kind_tag = kw->tag;
            desc = kw->desc;
        }
    }

    const std::string base_desc = desc; // 参数说明单独成表，不混进备注
    const std::string pdocs = format_param_docs_summary(sig.params);
    if (!pdocs.empty()) {
        if (!desc.empty()) desc.push_back('\n');
        desc += pdocs;
    }

    out.meta_line = join_meta(meta_a, meta_b);
    out.description = std::move(desc);

    // 声明表「属性名/属性值」列（来自声明行，非空才在表格里出现）
    if (!decl_attr_name.empty() || !decl_attr_value.empty()) {
        sig.attr_name = decl_attr_name;
        sig.attr_value = decl_attr_value;
    }
    // 多条子程序属性（声明行首条 + 紧随的 .属性 续行）
    if (!sub_attrs.empty()) {
        for (const auto& pr : sub_attrs) {
            if (!pr.first.empty() || !pr.second.empty()) sig.attrs.push_back(pr);
        }
        if (!sig.attrs.empty()) {
            sig.attr_name = sig.attrs[0].first;
            sig.attr_value = sig.attrs[0].second;
        }
    } else if (!sig.attr_name.empty() || !sig.attr_value.empty()) {
        sig.attrs.push_back({sig.attr_name, sig.attr_value});
    }
    // 声明表参数行的「属性名/属性值」列（按参数顺序从单元格采集）
    for (size_t i = 0; i < sig.params.size(); ++i) {
        if (i < param_attr_names.size() && sig.params[i].attr_name.empty()) sig.params[i].attr_name = param_attr_names[i];
        if (i < param_attr_values.size() && sig.params[i].attr_value.empty()) sig.params[i].attr_value = param_attr_values[i];
        if (i < param_attrs.size()) {
            std::vector<std::pair<std::string, std::string>> keep;
            for (const auto& pr : param_attrs[i]) {
                if (!pr.first.empty() || !pr.second.empty()) keep.push_back(pr);
            }
            if (!keep.empty()) {
                sig.params[i].attrs = keep;
                sig.params[i].attr_name = keep[0].first;
                sig.params[i].attr_value = keep[0].second;
            }
        }
        if (sig.params[i].attrs.empty() &&
            (!sig.params[i].attr_name.empty() || !sig.params[i].attr_value.empty())) {
            sig.params[i].attrs.push_back({sig.params[i].attr_name, sig.params[i].attr_value});
        }
    }
    // 真实结构表格文档：列按真实数据动态出现（公开/参考/可空/数组/属性名/属性值），参数取自 SignatureHelpResult，不靠解析文本
    {
        std::string owner = meta_b;
        if (owner.empty() && !sig.library_name.empty()) {
            owner = sig.category_name.empty() ? sig.library_name
                                              : (sig.library_name + "->" + sig.category_name);
        }
        if (!meta_a.empty() && meta_a != "公开") owner += owner.empty() ? meta_a : ("（" + meta_a + "）");
        out.table_doc = build_sig_hint_table(sig, owner, base_desc, table_public, creq.compact_table);
    }
    return true;
}

bool build_simple_var_hover_tip(const CompletionRequest& creq,
                                const LiveSymbolIndex& live,
                                std::string_view name,
                                HoverTipResult& out) {
    auto fill_live_var = [&](const LiveVarDecl& v, const char* tag, CompletionKind ck,
                             std::string_view scope_extra) {
        out.active = true;
        out.kind = ck;
        out.kind_tag = tag;
        out.title = v.name;
        out.return_type = append_array_suffix(v.type_name, v.array_spec);
        out.meta_line = join_meta(v.flags, scope_extra);
        out.description = v.remark;
        UserVarInfo vi;
        vi.name = v.name;
        vi.type_text = out.return_type;
        vi.remark = v.remark;
        vi.attrs = v.attrs;
        vi.tag = tag;
        vi.owner_label = std::string(scope_extra);
        vi.is_static = ut::flags_has(v.flags, "静态");
        vi.is_public = ut::flags_has(v.flags, "公开");
        vi.is_ref = ut::flags_has(v.flags, "参考");
        vi.is_optional = ut::flags_has(v.flags, "可空");
        vi.is_array = ut::flags_has(v.flags, "数组") || !v.array_spec.empty();
        vi.is_byref = ut::flags_has(v.flags, "传址");
        out.table_doc = build_user_var_table(vi);
    };

    // 1) 实时局部 / 参数 / 程序集变量
    if (live.has_active_sub) {
        for (const auto& v : live.active_locals) {
            if (v.name == name) {
                fill_live_var(v, "局部变量", CompletionKind::LocalVar,
                              creq.live_active_sub.empty() ? std::string{} : ("子程序: " + std::string(creq.live_active_sub)));
                return true;
            }
        }
        for (const auto& v : live.active_params) {
            if (v.name == name) {
                fill_live_var(v, "参数", CompletionKind::Param,
                              creq.live_active_sub.empty() ? std::string{} : ("子程序: " + std::string(creq.live_active_sub)));
                return true;
            }
        }
    }
    if (live.has_active_asm) {
        for (const auto& v : live.active_asm_vars) {
            if (v.name == name) {
                const char* tag = live.active_is_class ? "类私有成员" : "程序集变量";
                const std::string owner = live.active_asm_name.empty()
                    ? std::string{} : ((live.active_is_class ? "所属类: " : "所属程序集: ") + live.active_asm_name);
                fill_live_var(v, tag, CompletionKind::AssemblyVar, owner);
                return true;
            }
        }
    }

    // 2) 已保存工程局部 / 参数 / 程序集变量 / 当前窗口组件
    auto fill_saved_var = [&](const eobjparse::sections::Variable& v, const char* tag,
                              CompletionKind ck, std::string_view owner_label) {
        out.active = true;
        out.kind = ck;
        out.kind_tag = tag;
        out.title = v.name;
        const std::string t = describe_type(creq.project, creq.sdk, v.type);
        const std::string dims = ec::core::array_dims_text(v);
        out.return_type = append_array_suffix(t, dims);
        std::string fl;
        if (ck == CompletionKind::LocalVar && (v.flags & 0x0001u)) fl = "静态";
        if (ck == CompletionKind::Param) {
            if (v.flags & 0x0002u) fl += "参考";
            if (v.flags & 0x0004u) { if (!fl.empty()) fl += " "; fl += "可空"; }
            if (v.flags & 0x0008u) { if (!fl.empty()) fl += " "; fl += "数组"; }
        }
        if ((ck == CompletionKind::GlobalVar || ck == CompletionKind::AssemblyVar) && (v.flags & 0x0100u)) {
            fl = "公开";
        }
        out.meta_line = join_meta(fl, owner_label);
        out.description = v.remark;
        UserVarInfo vi;
        vi.name = v.name;
        vi.type_text = out.return_type;
        vi.remark = v.remark;
        vi.tag = tag;
        vi.owner_label = std::string(owner_label);
        vi.is_static = (ck == CompletionKind::LocalVar && (v.flags & 0x0001u) != 0);
        vi.is_public = ((ck == CompletionKind::GlobalVar || ck == CompletionKind::AssemblyVar) && (v.flags & 0x0100u) != 0);
        vi.is_ref = (ck == CompletionKind::Param && (v.flags & 0x0002u) != 0);
        vi.is_optional = (ck == CompletionKind::Param && (v.flags & 0x0004u) != 0);
        vi.is_array = (ck == CompletionKind::Param && (v.flags & 0x0008u) != 0) || !dims.empty();
        vi.is_byref = (ck == CompletionKind::Member && (v.flags & 0x0002u) != 0);
        out.table_doc = build_user_var_table(vi);
    };

    if (creq.handler && !live.has_active_sub) {
        for (const auto& v : creq.handler->localVariables) {
            if (v.name == name) {
                fill_saved_var(v, "局部变量", CompletionKind::LocalVar, "子程序: " + creq.handler->name);
                return true;
            }
        }
        for (const auto& v : creq.handler->argumentVariables) {
            if (v.name == name) {
                fill_saved_var(v, "参数", CompletionKind::Param, "子程序: " + creq.handler->name);
                return true;
            }
        }
    }
    if (creq.assembly && !live.has_active_asm) {
        for (const auto& v : creq.assembly->variableList) {
            if (v.name == name) {
                fill_saved_var(v, creq.assembly->IsClass() ? "类私有成员" : "程序集变量",
                               CompletionKind::AssemblyVar,
                               (creq.assembly->IsClass() ? "所属类: " : "所属程序集: ") + creq.assembly->name);
                return true;
            }
        }
    }
    if (creq.project && creq.assembly && creq.assembly->owner != 0u) {
        for (const auto& f : visible_forms(*creq.project)) {
            if (f.id != creq.assembly->owner) continue;
            for (const auto& u : f.units) {
                if (u.name == name) {
                    out.active = true;
                    out.kind = CompletionKind::Member;
                    out.kind_tag = "窗口组件";
                    out.title = u.name;
                    out.return_type = describe_type(creq.project, creq.sdk, u.dataType);
                    out.meta_line = "所属窗口: " + f.name;
                    out.description = "窗口内的可视化组件，可通过“" + u.name + ".属性名”或“" + u.name + ".方法()”操作。";
                    out.table_doc = build_user_component_table(u.name, out.return_type, f.name, out.description);
                    return true;
                }
            }
        }
    }

    // 3) 实时全局变量 -> 已保存全局变量
    for (const auto& g : live.globals) {
        if (g.name == name) {
            fill_live_var(g, "全局变量", CompletionKind::GlobalVar, "工程全局作用域");
            return true;
        }
    }
    if (creq.project) {
        for (const auto& g : creq.project->program.globals) {
            if (g.name != name) continue;
            if (g.flags & 0x0200u) {
                const std::string_view mod_name = find_module_name_for_id(*creq.project, g.id);
                if (mod_name.empty()) continue;
                fill_saved_var(g, "模块全局变量", CompletionKind::GlobalVar,
                               "所属易模块: " + std::string(mod_name));
                return true;
            }
            fill_saved_var(g, "全局变量", CompletionKind::GlobalVar, "工程全局作用域");
            return true;
        }
        // 4) 窗口对象及其他窗口的组件
        for (const auto& f : visible_forms(*creq.project)) {
            if (f.name == name) {
                return build_type_hover_tip(creq, live, name, out);
            }
            for (const auto& u : f.units) {
                if (u.name == name) {
                    out.active = true;
                    out.kind = CompletionKind::Member;
                    out.kind_tag = "窗口组件";
                    out.title = u.name;
                    out.return_type = describe_type(creq.project, creq.sdk, u.dataType);
                    out.meta_line = "所属窗口: " + f.name;
                    out.description = "窗口内的可视化组件。";
                    out.table_doc = build_user_component_table(u.name, out.return_type, f.name, out.description);
                    return true;
                }
            }
        }
    }

    return false;
}

bool build_member_hover_tip(const CompletionRequest& creq,
                            const LiveSymbolIndex& live,
                            std::string_view full_expr,
                            std::string_view recv_expr,
                            std::string_view member_name,
                            bool followed_by_paren,
                            HoverTipResult& out) {
    member_name = trim_easy_ws_sv(member_name);
    if (member_name.empty()) return false;

    // 若后接括号，优先按对象方法 / 类方法解析完整参数签名
    if (followed_by_paren && build_callable_hover_tip(creq, live, full_expr, false, out)) {
        return true;
    }

    const ResolvedType owner = resolve_receiver_expr(creq, live, recv_expr);
    if (!owner.valid()) return false;

    const std::string owner_label = !owner.display_name.empty()
        ? owner.display_name : describe_type(creq.project, creq.sdk, owner.type_id);

    // 1) 实时自定义数据类型成员
    if (owner.live_struct) {
        for (const auto& m : owner.live_struct->members) {
            if (m.name != member_name) continue;
            out.active = true;
            out.kind = CompletionKind::Member;
            out.kind_tag = "数据类型成员";
            out.title = owner.live_struct->name + "." + m.name;
            out.return_type = append_array_suffix(m.type_name, m.array_spec);
            out.meta_line = join_meta(m.flags, "所属数据类型: " + owner.live_struct->name);
            out.description = m.remark;
            {
                UserVarInfo vi;
                vi.name = m.name;
                vi.type_text = out.return_type;
                vi.remark = m.remark;
                vi.tag = "数据类型成员";
                vi.owner_label = "所属数据类型: " + owner.live_struct->name;
                vi.is_byref = ut::flags_has(m.flags, "传址");
                vi.is_array = !m.array_spec.empty() || ut::flags_has(m.flags, "数组");
                out.table_doc = build_user_var_table(vi);
            }
            return true;
        }
    }

    // 2) 已保存自定义数据类型成员
    if (creq.project && edk::ids::IsUserDataType(owner.type_id)) {
        for (const auto& dt : creq.project->program.dataTypes) {
            if (dt.id != owner.type_id) continue;
            for (const auto& m : dt.memberList) {
                if (m.name != member_name) continue;
                out.active = true;
                out.kind = CompletionKind::Member;
                out.kind_tag = "数据类型成员";
                out.title = dt.name + "." + m.name;
                out.return_type = append_array_suffix(
                    describe_type(creq.project, creq.sdk, m.type), ec::core::array_dims_text(m));
                std::string fl = (m.flags & 0x0002u) ? "传址" : "";
                out.meta_line = join_meta(fl, "所属数据类型: " + dt.name);
                out.description = m.remark;
                {
                    UserVarInfo vi;
                    vi.name = m.name;
                    vi.type_text = out.return_type;
                    vi.remark = m.remark;
                    vi.tag = "数据类型成员";
                    vi.owner_label = "所属数据类型: " + dt.name;
                    vi.is_byref = (m.flags & 0x0002u) != 0;
                    vi.is_array = !ec::core::array_dims_text(m).empty();
                    out.table_doc = build_user_var_table(vi);
                }
                return true;
            }
        }
    }

    // 3) 窗口子组件：`窗口名.按钮1`
    if (creq.project && edk::ids::AllType(owner.type_id) == edk::ids::kKindForm) {
        for (const auto& f : visible_forms(*creq.project)) {
            if (f.id != owner.type_id) continue;
            for (const auto& u : f.units) {
                if (u.parent != 0u && u.name == member_name) {
                    out.active = true;
                    out.kind = CompletionKind::Member;
                    out.kind_tag = "窗口组件";
                    out.title = f.name + "." + u.name;
                    out.return_type = describe_type(creq.project, creq.sdk, u.dataType);
                    out.meta_line = "所属窗口: " + f.name;
                    out.description = "窗口“" + f.name + "”内的可视化组件。";
                    out.table_doc = build_user_component_table(u.name, out.return_type, f.name, out.description);
                    return true;
                }
            }
        }
    }

    // 4) 支持库窗口组件属性 / 结构体元素 / 枚举值
    const uint32_t sdk_tid = (edk::ids::AllType(owner.type_id) == edk::ids::kKindForm)
        ? window_root_type(creq.sdk) : owner.type_id;
    if (creq.sdk && edk::ids::IsLibraryDataType(sdk_tid)) {
        if (const auto* prop = find_sdk_property_for_req(creq, sdk_tid, member_name)) {
            const auto* tm = creq.sdk->find_type_by_id(sdk_tid);
            if (!tm) return false;
            out.active = true;
            out.kind = tm->is_enum ? CompletionKind::Constant : CompletionKind::Member;
            out.kind_tag = sdk_property_label(*tm, *prop);
            out.title = owner_label.empty() ? prop->name : (owner_label + "." + prop->name);
            out.return_type = describe_type(creq.project, creq.sdk, prop->value_type);
            std::string eng = prop->english.empty() || prop->english == prop->name
                ? std::string{} : ("英文名: " + prop->english);
            std::string own = owner_label.empty() ? std::string{} : ("所属类型: " + owner_label);
            out.meta_line = join_meta(eng, own);
            if (!prop->explain.empty()) out.description = prop->explain;
            return true;
        }
    }

    // 5) 未带括号的方法名回退（如悬停在 `对象.方法` 的方法名上）
    return build_callable_hover_tip(creq, live, full_expr, false, out);
}

bool resolve_decl_cell_hover(const HoverTipRequest& req,
                             const CompletionRequest& creq,
                             const LiveSymbolIndex& live,
                             HoverTipResult& out) {
    auto cell_sv = [&](int idx) -> std::string_view {
        if (idx < 0 || static_cast<size_t>(idx) >= req.row_cells.size()) return {};
        return trim_easy_ws_sv(req.row_cells[static_cast<size_t>(idx)]);
    };
    const std::string_view c0 = cell_sv(0);
    const std::string_view c1 = cell_sv(1);
    const std::string_view c2 = cell_sv(2);
    const std::string_view c3 = cell_sv(3);
    const int col = req.column;

    auto show_attr_info = [&](std::string_view aname, std::string_view aval) -> bool {
        if (aname.empty()) return false;
        const std::string norm_name = eobjparse::sections::NormalizeAttributeName(aname);
        if (norm_name.empty()) return false;
        SdkAttrSchemaMeta fallback_schema;
        const SdkAttrSchemaMeta* schema = req.sdk ? req.sdk->find_attr_schema(norm_name) : nullptr;
        if (!schema) {
            if (const auto* b = edk::attrs::find_builtin_attr_schema(norm_name)) {
                fallback_schema = make_sdk_attr_schema(*b);
                schema = &fallback_schema;
            }
        }
        out.active = true;
        out.kind = CompletionKind::Constant;
        out.kind_tag = (schema && schema->origin == static_cast<uint8_t>(edk::attrs::Origin::SystemBuiltin))
            ? "系统内置属性" : "扩展属性";
        out.title = "@" + norm_name;
        if (!aval.empty()) out.signature = "= " + std::string(aval);
        if (schema) {
            out.return_type = schema->group;
            std::string meta = schema->namespace_name;
            if (!schema->alias.empty()) {
                if (!meta.empty()) meta += " · ";
                meta += schema->alias;
            }
            const std::string type_hint = format_attr_value_kind_hint(*schema, true);
            if (!type_hint.empty()) {
                if (!meta.empty()) meta += " · ";
                meta += type_hint;
            }
            if (schema->hook_cmd_slot >= 0) {
                if (!meta.empty()) meta += " · ";
                meta += "启动期自动注册 (槽位 #" + std::to_string(schema->hook_cmd_slot) + ")";
            }
            out.meta_line = std::move(meta);
            edk::attrs::AttrSchemaView view{
                schema->name, schema->alias, schema->default_value, schema->enum_options,
                schema->target_mask, schema->value_kind, schema->flags};
            const auto vr = edk::attrs::validate_attr_value(view, aval);
            if (!vr.ok) {
                out.description = "⚠ " + vr.message + (schema->doc.empty() ? "" : ("\n" + schema->doc));
            } else {
                out.description = schema->doc;
            }
        } else {
            out.description = "⚠ 未知扩展属性（未在内置或已加载支持库属性表中登记，请检查拼写；自定义属性仍保存于工程 0x12 段）。";
        }
        return true;
    };

    auto show_remark = [&](std::string_view rem) -> bool {
        if (rem.empty()) return false;
        out.active = true;
        out.is_header_guide = true;
        out.kind = CompletionKind::Keyword;
        out.kind_tag = "完整备注";
        out.title = c0.empty() ? "备注" : std::string(c0);
        out.description = std::string(rem);
        return true;
    };

    auto show_flag_guide = [&](std::string_view cell_val, std::string_view flag_label) -> bool {
        if (cell_val.empty()) return false;
        std::string title;
        if (const char* guide = lookup_table_header_guide(flag_label, title)) {
            out.active = true;
            out.is_header_guide = true;
            out.kind = CompletionKind::Keyword;
            out.kind_tag = "修饰属性";
            out.title = std::string(cell_val);
            out.description = guide;
            return true;
        }
        return false;
    };

    auto show_array_info = [&](std::string_view arr_spec) -> bool {
        if (arr_spec.empty()) return false;
        out.active = true;
        out.kind = CompletionKind::Type;
        out.kind_tag = "数组维度";
        out.title = c0.empty() ? "数组" : (std::string(c0) + "[" + std::string(arr_spec) + "]");
        out.description = (arr_spec == "0")
            ? "动态空数组（初始成员数为 0，运行时可通过“加入成员”或“重定义数组”扩充）。"
            : ("固定维界数组：维度定义 [" + std::string(arr_spec) + "]。");
        return true;
    };

    // 声明行尾部的可选 [属性名, 属性值] + 备注 列：base_rem_col 为无属性列时的备注列索引。
    auto tail_remark = [&](int base_rem_col) -> std::string_view {
        const size_t min_with_attrs = static_cast<size_t>(base_rem_col + 3);
        return req.row_cells.size() >= min_with_attrs
            ? cell_sv(base_rem_col + 2)
            : cell_sv(base_rem_col);
    };

    // 属性名/属性值点击：先取属性说明，再挂上「属性名 | 属性值」真实表格
    auto show_attr_table = [&](std::string_view aname, std::string_view aval) -> bool {
        if (aname.empty() && aval.empty()) return false;
        if (!show_attr_info(aname, aval)) {
            out.active = true;
            out.kind = CompletionKind::Constant;
            out.kind_tag = "属性";
            out.title = aname.empty() ? "属性" : ("@" + std::string(aname));
            if (!aval.empty()) out.signature = "= " + std::string(aval);
        }
        out.table_doc = build_user_attr_table(std::string(aname), std::string(aval));
        return true;
    };
    auto try_show_tail_attr_or_remark = [&](int base_rem_col) -> bool {
        const size_t min_with_attrs = static_cast<size_t>(base_rem_col + 3);
        if (req.row_cells.size() >= min_with_attrs) {
            if (col == base_rem_col || col == base_rem_col + 1) {
                return show_attr_table(cell_sv(base_rem_col), cell_sv(base_rem_col + 1));
            }
            if (col == base_rem_col + 2) {
                return show_remark(cell_sv(base_rem_col + 2));
            }
            return false;
        }
        if (col == base_rem_col) {
            return show_remark(cell_sv(base_rem_col));
        }
        return false;
    };

    switch (req.decl_kind) {
        case HoverDeclKind::Assembly: {
            const std::string_view rem = tail_remark(3);
            if (col == 0 && !c0.empty()) {
                out.active = true;
                out.kind = CompletionKind::Type;
                out.kind_tag = c0.starts_with("窗口程序集") ? "窗口程序集" : "程序集";
                out.title = std::string(c0);
                out.meta_line = "程序集变量: " + std::to_string(live.active_asm_vars.size()) +
                                "  ·  子程序: " + std::to_string(live.subs.size());
                out.description = rem.empty() ? "代码程序集模块，组织同组程序集变量与子程序。" : std::string(rem);
                return true;
            }
            return try_show_tail_attr_or_remark(3);
        }
        case HoverDeclKind::Class: {
            const std::string_view rem = tail_remark(3);
            if (col == 0 && !c0.empty()) {
                if (build_type_hover_tip(creq, live, c0, out)) return true;
                out.active = true;
                out.kind = CompletionKind::Type;
                out.kind_tag = "类模块";
                out.title = std::string(c0);
                if (!c1.empty()) out.meta_line = "基类: " + std::string(c1);
                out.description = std::string(rem);
                return true;
            }
            if (col == 1 && !c1.empty()) return build_type_hover_tip(creq, live, c1, out);
            if (col == 2) return show_flag_guide(c2, "公开");
            return try_show_tail_attr_or_remark(3);
        }
        case HoverDeclKind::Sub: {
            const std::string_view rem = tail_remark(3);
            if (col == 0 && !c0.empty()) {
                const std::string sub_attr_n = (req.row_cells.size() >= 6) ? std::string(cell_sv(3)) : std::string();
                const std::string sub_attr_v = (req.row_cells.size() >= 6) ? std::string(cell_sv(4)) : std::string();
                if (build_callable_hover_tip(creq, live, c0, false, out, sub_attr_n, sub_attr_v,
                                             req.param_attr_names, req.param_attr_values,
                                             req.sub_attrs, req.param_attrs_list)) return true;
                out.active = true;
                out.kind = CompletionKind::Command;
                out.kind_tag = "子程序";
                out.title = std::string(c0);
                out.return_type = std::string(c1);
                out.meta_line = std::string(c2);
                out.description = std::string(rem);
                {
                    // 回退：未命中实时/工程签名时，仍按声明行真实单元格（含属性名/属性值）生成表格
                    SignatureHelpResult sig;
                    sig.active = true;
                    sig.callee_name = std::string(c0);
                    sig.return_type = std::string(c1);
                    sig.attr_name = sub_attr_n;
                    sig.attr_value = sub_attr_v;
                    for (const auto& pr : req.sub_attrs) {
                        if (!pr.first.empty() || !pr.second.empty()) sig.attrs.push_back(pr);
                    }
                    if (sig.attrs.empty() && (!sig.attr_name.empty() || !sig.attr_value.empty())) {
                        sig.attrs.push_back({sig.attr_name, sig.attr_value});
                    }
                    const std::string remark_s = std::string(rem);
                    // 从已保存工程子程序补参数（按顺序附带参数属性列）
                    if (creq.project) {
                        for (const auto& h : creq.project->program.handlers) {
                            if (h.name != c0) continue;
                            for (size_t i = 0; i < h.argumentVariables.size(); ++i) {
                                const auto& v = h.argumentVariables[i];
                                SignatureParam sp;
                                sp.name = v.name;
                                sp.type_name = describe_type(creq.project, creq.sdk, v.type);
                                const std::string dims = ec::core::array_dims_text(v);
                                if (!dims.empty()) sp.type_name = append_array_suffix(sp.type_name, dims);
                                if ((v.flags & 0x0002u) != 0) sp.flags += "参考";
                                if ((v.flags & 0x0004u) != 0) { sp.optional = true; sp.flags += "可空"; }
                                if ((v.flags & 0x0008u) != 0 || !dims.empty()) sp.flags += "数组";
                                sp.remark = v.remark;
                                if (i < req.param_attr_names.size()) sp.attr_name = req.param_attr_names[i];
                                if (i < req.param_attr_values.size()) sp.attr_value = req.param_attr_values[i];
                                if (i < req.param_attrs_list.size()) {
                                    for (const auto& pr : req.param_attrs_list[i]) {
                                        if (!pr.first.empty() || !pr.second.empty()) sp.attrs.push_back(pr);
                                    }
                                    if (!sp.attrs.empty()) {
                                        sp.attr_name = sp.attrs[0].first;
                                        sp.attr_value = sp.attrs[0].second;
                                    }
                                }
                                if (sp.attrs.empty() && (!sp.attr_name.empty() || !sp.attr_value.empty())) {
                                    sp.attrs.push_back({sp.attr_name, sp.attr_value});
                                }
                                sig.params.push_back(std::move(sp));
                            }
                            break;
                        }
                    }
                    std::string owner = c2.empty() || c2 == "—" ? std::string() : ("公开");
                    if (creq.assembly) {
                        std::string a = (creq.assembly->IsClass() ? "所属类: " : "所属程序集: ") + creq.assembly->name;
                        owner = owner.empty() ? a : (a + "（" + owner + "）");
                    }
                    out.table_doc = build_sig_hint_table(sig, owner, remark_s, !c2.empty() && c2 != "—", req.compact_table);
                }
                return true;
            }
            if (col == 1 && !c1.empty()) return build_type_hover_tip(creq, live, c1, out);
            if (col == 2) return show_flag_guide(c2, "公开");
            return try_show_tail_attr_or_remark(3);
        }
        case HoverDeclKind::Param: {
            const std::string_view rem = tail_remark(3);
            if (col == 0 && !c0.empty()) {
                out.active = true;
                out.kind = CompletionKind::Param;
                out.kind_tag = "子程序参数";
                out.title = std::string(c0);
                out.return_type = std::string(c1);
                out.meta_line = std::string(c2);
                out.description = std::string(rem);
                {
                    UserVarInfo vi;
                    vi.name = std::string(c0);
                    vi.type_text = std::string(c1);
                    vi.tag = "子程序参数";
                    if (!creq.live_active_sub.empty()) vi.owner_label = "子程序: " + std::string(creq.live_active_sub);
                    else if (creq.handler) vi.owner_label = "子程序: " + creq.handler->name;
                    vi.is_ref = ut::flags_has(c2, "参考") || ut::flags_has(c2, "传址");
                    vi.is_optional = ut::flags_has(c2, "可空");
                    vi.is_array = ut::flags_has(c2, "数组");
                    vi.remark = std::string(rem);
                    if (req.row_cells.size() >= 6) {
                        vi.attr_name = std::string(cell_sv(3));
                        vi.attr_value = std::string(cell_sv(4));
                    }
                    if (!req.param_attrs_list.empty()) {
                        for (const auto& pr : req.param_attrs_list[0]) {
                            if (!pr.first.empty() || !pr.second.empty()) vi.attrs.push_back(pr);
                        }
                        if (!vi.attrs.empty()) {
                            vi.attr_name = vi.attrs[0].first;
                            vi.attr_value = vi.attrs[0].second;
                        }
                    }
                    out.table_doc = build_user_var_table(vi);
                }
                return true;
            }
            if (col == 1 && !c1.empty()) return build_type_hover_tip(creq, live, c1, out);
            if (col == 2 && !c2.empty()) {
                out.active = true;
                out.is_header_guide = true;
                out.kind = CompletionKind::Keyword;
                out.kind_tag = "参数修饰符";
                out.title = std::string(c2);
                std::string desc;
                if (c2.find("参考") != std::string_view::npos || c2.find("传址") != std::string_view::npos)
                    desc += "• 参考：按引用传递，子程序内修改会写回调用方变量。\n";
                if (c2.find("可空") != std::string_view::npos)
                    desc += "• 可空：调用时允许省略该参数。\n";
                if (c2.find("数组") != std::string_view::npos)
                    desc += "• 数组：接收同类型的数组实参。";
                while (!desc.empty() && desc.back() == '\n') desc.pop_back();
                out.description = std::move(desc);
                return !out.description.empty();
            }
            return try_show_tail_attr_or_remark(3);
        }
        case HoverDeclKind::Local:
        case HoverDeclKind::AssemblyVar:
        case HoverDeclKind::Global:
        case HoverDeclKind::Member: {
            const std::string_view rem = tail_remark(4);
            if (col == 0 && !c0.empty()) {
                out.active = true;
                out.kind = req.decl_kind == HoverDeclKind::Local ? CompletionKind::LocalVar
                         : req.decl_kind == HoverDeclKind::AssemblyVar ? CompletionKind::AssemblyVar
                         : req.decl_kind == HoverDeclKind::Global ? CompletionKind::GlobalVar
                         : CompletionKind::Member;
                out.kind_tag = req.decl_kind == HoverDeclKind::Local ? "局部变量"
                             : req.decl_kind == HoverDeclKind::AssemblyVar ? (live.active_is_class ? "类私有成员" : "程序集变量")
                             : req.decl_kind == HoverDeclKind::Global ? "全局变量"
                             : "数据类型成员";
                out.title = std::string(c0);
                out.return_type = append_array_suffix(std::string(c1), c3);
                out.meta_line = std::string(c2);
                out.description = std::string(rem);
                {
                    UserVarInfo vi;
                    vi.name = std::string(c0);
                    vi.type_text = std::string(c1);
                    vi.tag = out.kind_tag;
                    if (req.decl_kind == HoverDeclKind::Local) {
                        if (!creq.live_active_sub.empty()) vi.owner_label = "子程序: " + std::string(creq.live_active_sub);
                        else if (creq.handler) vi.owner_label = "子程序: " + creq.handler->name;
                    } else if (req.decl_kind == HoverDeclKind::AssemblyVar) {
                        if (!live.active_asm_name.empty())
                            vi.owner_label = (live.active_is_class ? "所属类: " : "所属程序集: ") + live.active_asm_name;
                        else if (creq.assembly)
                            vi.owner_label = (creq.assembly->IsClass() ? "所属类: " : "所属程序集: ") + creq.assembly->name;
                    } else if (req.decl_kind == HoverDeclKind::Global) {
                        vi.owner_label = "工程全局作用域";
                    } else {
                        vi.owner_label = "数据类型成员";
                    }
                    vi.is_static = ut::flags_has(c2, "静态");
                    vi.is_public = ut::flags_has(c2, "公开");
                    vi.is_byref = ut::flags_has(c2, "传址") || ut::flags_has(c2, "参考");
                    vi.is_array = !c3.empty() && c3 != "—" && c3 != "0";
                    vi.remark = std::string(rem);
                    if (req.row_cells.size() >= 7) {
                        vi.attr_name = std::string(cell_sv(4));
                        vi.attr_value = std::string(cell_sv(5));
                        if (!req.param_attrs_list.empty()) vi.attrs = req.param_attrs_list.front();
                    }
                    out.table_doc = build_user_var_table(vi);
                }
                return true;
            }
            if (col == 1 && !c1.empty()) return build_type_hover_tip(creq, live, c1, out);
            if (col == 2) {
                const char* flag_name = req.decl_kind == HoverDeclKind::Local ? "静态"
                                      : req.decl_kind == HoverDeclKind::Member ? "传址" : "公开";
                return show_flag_guide(c2, flag_name);
            }
            if (col == 3) return show_array_info(c3);
            return try_show_tail_attr_or_remark(4);
        }
        case HoverDeclKind::DataType: {
            if (col == 0 && !c0.empty()) {
                const bool ok = build_type_hover_tip(creq, live, c0, out);
                if (ok && !out.table_doc.segs.empty()) {
                    auto& seg0 = out.table_doc.segs[0];
                    if (seg0.rows.size() >= 2 && seg0.rows[1].cells.size() >= 3) {
                        seg0.rows[1].cells[1].text = c1.empty() ? std::string() : std::string("√");
                    }
                }
                return ok;
            }
            if (col == 1) return show_flag_guide(c1, "公开");
            return try_show_tail_attr_or_remark(2);
        }
        case HoverDeclKind::DllCmd: {
            const std::string_view rem = tail_remark(3);
            if (col == 0 && !c0.empty()) {
                if (build_callable_hover_tip(creq, live, c0, false, out)) return true;
                out.active = true;
                out.kind = CompletionKind::Command;
                out.kind_tag = "动态库命令";
                out.title = std::string(c0);
                out.return_type = std::string(c1);
                out.meta_line = std::string(c2);
                out.description = std::string(rem);
                return true;
            }
            if (col == 1 && !c1.empty()) return build_type_hover_tip(creq, live, c1, out);
            if (col == 2) return show_flag_guide(c2, "公开");
            return try_show_tail_attr_or_remark(3);
        }
        case HoverDeclKind::DllLib: {
            if (!c0.empty()) {
                out.active = true;
                out.kind = CompletionKind::Command;
                out.kind_tag = "动态库文件";
                out.title = std::string(c0);
                out.description = "运行时由此动态库加载对应的外部导出函数。";
                return true;
            }
            return false;
        }
        case HoverDeclKind::DllApi: {
            if (!c0.empty()) {
                out.active = true;
                out.kind = CompletionKind::Command;
                out.kind_tag = "动态库导出函数";
                out.title = std::string(c0);
                out.description = "目标动态库中的原生导出符号名（区分大小写）。";
                return true;
            }
            return false;
        }
        case HoverDeclKind::DllParam: {
            const std::string_view rem = tail_remark(4);
            if (col == 0 && !c0.empty()) {
                out.active = true;
                out.kind = CompletionKind::Param;
                out.kind_tag = "动态库参数";
                out.title = std::string(c0);
                out.return_type = std::string(c1);
                out.meta_line = join_meta(c2, c3);
                out.description = std::string(rem);
                return true;
            }
            if (col == 1 && !c1.empty()) return build_type_hover_tip(creq, live, c1, out);
            if (col == 2) return show_flag_guide(c2, "传址");
            if (col == 3) return show_flag_guide(c3, "数组");
            return try_show_tail_attr_or_remark(4);
        }
        case HoverDeclKind::Constant:
        case HoverDeclKind::Resource: {
            if (col == 0 && !c0.empty()) {
                if (build_constant_hover_tip(creq, live, c0, out)) return true;
                out.active = true;
                out.kind = CompletionKind::Constant;
                out.kind_tag = req.decl_kind == HoverDeclKind::Resource ? "资源文件" : "工程常量";
                out.title = "#" + std::string(c0);
                const bool decl_long_text = is_constant_length_placeholder(c1);
                if (!decl_long_text && !c1.empty()) out.signature = "= " + std::string(c1);
                out.description = std::string(c3);
                {
                    UserConstInfo ci;
                    ci.name = std::string(c0);
                    ci.value = decl_long_text ? std::string{} : std::string(c1);
                    ci.tag = out.kind_tag;
                    ci.is_public = !c2.empty() && c2 != "—";
                    ci.is_long_text = decl_long_text;
                    ci.remark = std::string(tail_remark(3));
                    out.table_doc = build_user_constant_table(ci);
                }
                return true;
            }
            if (col == 1 && !c1.empty()) {
                out.active = true;
                out.kind = CompletionKind::Constant;
                out.kind_tag = req.decl_kind == HoverDeclKind::Resource ? "资源文件" : "常量值";
                out.title = c0.empty() ? (req.decl_kind == HoverDeclKind::Resource ? "资源" : "常量")
                                       : ("#" + std::string(c0));
                if (req.decl_kind == HoverDeclKind::Resource) {
                    out.signature = "= " + std::string(c1);
                    out.meta_line = "二进制资源  ·  双击或按 Enter 打开资源属性（可预览/替换/导出）";
                    out.description = std::string(c3);
                    UserConstInfo ci;
                    ci.name = std::string(c0);
                    ci.type_name = "字节集";
                    ci.value = std::string(c1);
                    ci.remark = std::string(tail_remark(3));
                    ci.tag = "资源文件";
                    ci.is_public = !c2.empty() && c2 != "—";
                    out.table_doc = build_user_constant_table(ci);
                    return true;
                }
                size_t value_len = 0;
                const bool value_long_text = is_constant_length_placeholder(c1, &value_len);
                const std::string len_text =
                    value_long_text ? (std::to_string(value_len) + " 字节") : std::string{};
                if (value_long_text && req.project && !c0.empty()) {
                    for (const auto& rc : req.project->resource.constants) {
                        if (!rc.hidden && rc.kind == edk::ids::ResourceKind::Constant &&
                            rc.name == c0) {
                            out.description = std::string(c3);
                            UserConstInfo ci;
                            ci.name = rc.name;
                            ci.type_name = "文本型";
                            ci.remark = rc.remark;
                            ci.tag = out.kind_tag;
                            ci.is_public = eobjparse::sections::IsConstantPublic(rc.type);
                            ci.is_long_text = true;
                            ci.length_text = len_text;
                            out.table_doc = build_user_constant_table(ci);
                            return true;
                        }
                    }
                }
                if (value_long_text) {
                    out.description = std::string(c3);
                    UserConstInfo ci;
                    ci.name = std::string(c0);
                    ci.type_name = "文本型";
                    ci.remark = std::string(tail_remark(3));
                    ci.tag = out.kind_tag;
                    ci.is_public = !c2.empty() && c2 != "—";
                    ci.is_long_text = true;
                    ci.length_text = len_text;
                    out.table_doc = build_user_constant_table(ci);
                    return true;
                }
                // 普通常量值：同样绘制结构化表格（含值/长度/公开/备注）
                const eobjparse::sections::ResourceConstant* rc_match = nullptr;
                if (req.project && !c0.empty()) {
                    for (const auto& rc : req.project->resource.constants) {
                        if (!rc.hidden && rc.kind == edk::ids::ResourceKind::Constant &&
                            rc.name == c0) {
                            rc_match = &rc;
                            break;
                        }
                    }
                }
                UserConstInfo ci;
                ci.name = std::string(c0);
                ci.value = std::string(c1);
                ci.remark = std::string(tail_remark(3));
                ci.tag = out.kind_tag;
                ci.is_public = rc_match ? eobjparse::sections::IsConstantPublic(rc_match->type)
                                        : (!c2.empty() && c2 != "—");
                std::string normal_len_text;
                if (rc_match) {
                    using Kind = eobjparse::sections::ConstantValue::Kind;
                    switch (rc_match->decodedValue.kind) {
                        case Kind::Number:   ci.type_name = "数值型"; break;
                        case Kind::Boolean:  ci.type_name = "逻辑型"; break;
                        case Kind::DateTime: ci.type_name = "日期时间型"; break;
                        case Kind::Text:
                            ci.type_name = "文本型";
                            normal_len_text = std::to_string(rc_match->decodedValue.text.size()) + " 字节";
                            break;
                        default: break;
                    }
                }
                if (normal_len_text.empty()) {
                    std::string_view raw_val(c1);
                    const bool quoted = raw_val.size() >= 2 &&
                        ((raw_val.starts_with("“") && raw_val.find("”") != std::string_view::npos) ||
                         (raw_val.front() == '"' && raw_val.back() == '"'));
                    if (quoted) {
                        if (raw_val.front() == '"') raw_val = raw_val.substr(1, raw_val.size() - 2);
                        else {
                            raw_val.remove_prefix(3); // “ 3 bytes
                            raw_val.remove_suffix(3); // ” 3 bytes
                        }
                        ci.type_name = "文本型";
                        normal_len_text = std::to_string(raw_val.size()) + " 字节";
                    }
                }
                ci.length_text = normal_len_text;
                out.signature.clear();
                out.meta_line.clear();
                out.description = std::string(c3);
                out.table_doc = build_user_constant_table(ci);
                return true;
            }
            if (col == 2) return show_flag_guide(c2, "公开");
            if (col == 3) return show_remark(c3);
            return false;
        }
        case HoverDeclKind::Attribute: {
            if (req.row_cells.size() >= 5) {
                const int an_idx = static_cast<int>(req.row_cells.size()) - 3;
                const int av_idx = an_idx + 1;
                if (col == an_idx || col == av_idx) {
                    return show_attr_table(cell_sv(an_idx), cell_sv(av_idx));
                }
                return false;
            }
            return show_attr_table(c0, c1);
        }
        default:
            return false;
    }
}

} // namespace

HoverTipResult resolve_ide_hover_tip(const HoverTipRequest& req) {
    HoverTipResult out;

    // A) 声明表表头说明
    if (req.on_heading) {
        std::string title;
        if (const char* guide = lookup_table_header_guide(req.heading_utf8, title)) {
            out.active = true;
            out.is_header_guide = true;
            out.kind = CompletionKind::Keyword;
            out.kind_tag = "表头说明";
            out.title = std::move(title);
            out.description = guide;
        }
        return out;
    }

    CompletionRequest creq;
    creq.project = req.project;
    creq.assembly = req.assembly;
    creq.handler = req.handler;
    creq.sdk = req.sdk;
    creq.live_active_source = req.live_active_source;
    creq.live_active_sub = req.live_active_sub;
    creq.live_extra_sources = req.live_extra_sources;
    creq.compact_table = req.compact_table;
    const LiveSymbolIndex live = build_live_index(creq);

    // B) 声明表数据单元格悬停（程序集/类/子程序/参数/变量/数据类型/DLL/常量/资源）
    if (req.decl_kind != HoverDeclKind::None) {
        (void)resolve_decl_cell_hover(req, creq, live, out);
        return out;
    }

    // C) 代码语句行表达式悬停
    std::string expr;
    bool followed_by_paren = false;
    if (!extract_hover_expr_utf8(req.line_utf8, req.hover_byte, expr, followed_by_paren)) {
        return out;
    }
    out.expr_matched = expr;

    // C1) `#常量` / `#枚举.成员` / `#资源`
    if (expr.front() == '#') {
        if (build_constant_hover_tip(creq, live, std::string_view(expr).substr(1), out)) {
            return out;
        }
        out.expr_matched.clear();
        return out;
    }

    // 流控命令也优先使用 SDK 的结构化参数，找不到才用关键字说明。
    if (req.compact_table && followed_by_paren && find_flow_keyword_doc(expr) &&
        build_callable_hover_tip(creq, live, expr, false, out)) return out;

    // C2) `&子程序` 子程序指针
    if (expr.front() == '&') {
        if (build_callable_hover_tip(creq, live, std::string_view(expr).substr(1), true, out)) {
            return out;
        }
        out.expr_matched.clear();
        return out;
    }

    // C3) 点成员链 `接收者.成员` / `窗口.组件.属性` / `对象.方法`
    size_t dot_pos = 0, dot_len = 0;
    if (completion_detail::find_last_dot_utf8(expr, dot_pos, dot_len) && dot_pos > 0) {
        const std::string_view recv_expr(expr.data(), dot_pos);
        const std::string_view member_name(expr.data() + dot_pos + dot_len,
                                           expr.size() - dot_pos - dot_len);
        if (build_member_hover_tip(creq, live, expr, recv_expr, member_name, followed_by_paren, out)) {
            return out;
        }
        out.expr_matched.clear();
        return out;
    }

    // C4) 简单标识符：
    //   - 若后接括号 `foo(...)`：优先按命令/子程序/DLL/流程关键字解析，失败再回退变量/类型
    //   - 若无括号 `x`：优先按局部/参数/程序集/组件/全局变量解析，再查流程/逻辑常量、无参命令、数据类型
    if (followed_by_paren) {
        if (const auto* kw = find_flow_keyword_doc(expr)) {
            out.active = true;
            out.kind = CompletionKind::Keyword;
            out.kind_tag = kw->tag;
            out.title = kw->name;
            out.signature = kw->sig;
            out.meta_line = std::string("英文名: ") + kw->english;
            out.description = kw->desc;
            return out;
        }
        if (build_callable_hover_tip(creq, live, expr, false, out, {}, {}, req.param_attr_names, req.param_attr_values, req.sub_attrs, req.param_attrs_list)) return out;
        if (build_simple_var_hover_tip(creq, live, expr, out)) return out;
        if (build_type_hover_tip(creq, live, expr, out)) return out;
    } else {
        if (build_simple_var_hover_tip(creq, live, expr, out)) return out;
        if (const auto* kw = find_flow_keyword_doc(expr)) {
            out.active = true;
            out.kind = CompletionKind::Keyword;
            out.kind_tag = kw->tag;
            out.title = kw->name;
            out.signature = kw->sig;
            out.meta_line = std::string("英文名: ") + kw->english;
            out.description = kw->desc;
            return out;
        }
        if (build_callable_hover_tip(creq, live, expr, false, out, {}, {}, req.param_attr_names, req.param_attr_values, req.sub_attrs, req.param_attrs_list)) return out;
        if (build_type_hover_tip(creq, live, expr, out)) return out;
    }

    out.expr_matched.clear();
    return out;
}

} // namespace easycore_ide::core
