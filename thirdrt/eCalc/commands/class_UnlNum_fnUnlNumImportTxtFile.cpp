#include "../library.hpp"
#include "../ecalc_unlnum.hpp"

// 命令 65「导入文本文件」
// 所属类 edk_lib::ecalc::UnlNum

namespace {
bool implement(
    edk::self<ecalc::UnlNum> self,
    std::string_view file_path,
    std::optional<bool> ignore_illegal) {
    auto* u = ecalc::self_ensure(self);
    if (!u) {
        return false;
    }
    return u->import_txt_file(file_path, ignore_illegal.value_or(true));
}
} // namespace

EDK_DEFINE_NAMED_CMD(eCalc, 65, ecalc_fnUnlNumImportTxtFile, implement,
    (edk::command_desc{"导入文本文件", "ImportTxtFile",
        "导入存储数字的文本文件，该文本文件必须仅为存储数字的格式，否则本方法将失败，并返回假，本方法成功返回真，本对象以前存储的数据将被舍弃", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("文本文件名", "以数字为内容的文本文件名，例如：\"c:\\1.txt\""),
    edk::arg("忽略非法字符", "如果本参数为真，那么无论文本文件中有多少个非法字符都将被忽略；如果本参数为假，只要文本文件中有非法字符，本方法将失败，并返回假。合法法字符包括'0' ~ '9'的数字和'.'号和'-'号，除此之外都为非法字符。注意，以下情况不论本参数是否为真都将视为非法字符，并导致本方法失败：'.'号和'-'号在文本中出现一次以上，并且出现在非法的字符位上，例如以下文本都是非法的：0.0.1；-3212.-33；421...00；000.3123；-00.33", abi::Raw(abi::ArgState::None), 1))
