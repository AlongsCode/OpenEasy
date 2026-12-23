#pragma once

#include "easyc/util/text.hpp"
#include <format>

namespace easyc::codegen::dll_export {

// PE 按字节查找导出名。UTF-8 工程保留原名，旧工程沿用 GBK 导出约定。
inline std::string NameBytes(std::string_view utf8Name, text::Charset charset) {
    return charset == text::Charset::Utf8 ? std::string(utf8Name) : text::Utf8ToGbk(utf8Name);
}

inline std::string MethodName(std::string_view methodName, std::string_view className,
                              text::Charset charset) {
    if (className.empty()) return NameBytes(methodName, charset);
    return NameBytes(std::format("_{}_{}", className, methodName), charset);
}

// 易包 (.epk) 内部导出符号名：纯 ASCII 十六进制编码的 UTF-8 名字，
// 跨 GBK / UTF-8 工程、x86 / x64 及 Windows / Linux 零转码歧义。
// 普通子程序：__easy_epk_<hex(name)>
// 公开类方法：__easy_epk_cls_<hex(className)>_<hex(name)>
inline std::string EpkSymbolName(std::string_view utf8Name, std::string_view utf8ClassName = {}) {
    static constexpr char kHex[] = "0123456789abcdef";
    auto appendHex = [](std::string& dst, std::string_view text) {
        for (unsigned char ch : text) {
            dst.push_back(kHex[ch >> 4]);
            dst.push_back(kHex[ch & 0x0Fu]);
        }
    };
    std::string out;
    if (utf8ClassName.empty()) {
        out.reserve(11 + utf8Name.size() * 2);
        out += "__easy_epk_";
        appendHex(out, utf8Name);
    } else {
        out.reserve(16 + utf8ClassName.size() * 2 + utf8Name.size() * 2);
        out += "__easy_epk_cls_";
        appendHex(out, utf8ClassName);
        out.push_back('_');
        appendHex(out, utf8Name);
    }
    return out;
}

} // namespace easyc::codegen::dll_export
