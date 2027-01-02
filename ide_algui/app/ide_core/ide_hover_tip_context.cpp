#include "ide_hover_tip_internal.hpp"

#include <algorithm>
#include <cctype>

namespace easycore_ide::core {

namespace {

using namespace completion_detail;
using hover_tip_detail::BasicTypeDoc;
using hover_tip_detail::FlowKeywordDoc;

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

} // namespace

namespace hover_tip_detail {

using namespace completion_detail;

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

const BasicTypeDoc* find_basic_type_doc(std::string_view name) noexcept {
    for (const auto& t : kBasicTypeDocs) {
        if (name == t.name || ascii_iequal(name, t.english)) return &t;
    }
    return nullptr;
}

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

} // namespace hover_tip_detail

} // namespace easycore_ide::core
