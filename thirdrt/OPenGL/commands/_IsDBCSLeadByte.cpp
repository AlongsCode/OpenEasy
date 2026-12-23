#include "../library.hpp"

// 命令 81「是否为双字节字符」

namespace {
    bool implement(std::string_view 欲检查文本, std::int32_t 欲检查的字符位置) {
        return 欲检查的字符位置 >= 0 && size_t(欲检查的字符位置) < 欲检查文本.size() && IsDBCSLeadByteEx(936, static_cast<BYTE>(欲检查文本[欲检查的字符位置]));
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 81, opengl__IsDBCSLeadByte, implement,
    (edk::command_desc{"是否为双字节字符", "IsDBCSLeadByte",
        "如果为双字节返回真，否则返回假。如果指定位置超出文本长度，返回0。", 10}),
    edk::arg("欲检查文本", nullptr),
    edk::arg("欲检查的字符位置", "0为首位置，1为第2个位置，如此类推，必须是大于0。"))
