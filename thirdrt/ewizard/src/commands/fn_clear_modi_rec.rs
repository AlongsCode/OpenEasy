//! 命令 12「清除修改记录」 (ClearModiRec)

#[edk::edk_cmd(
    name = "清除修改记录",
    eg = "ClearModiRec",
    explain = "清除先前所有修改或设置命令所记录下来的模板程序修改记录",
    symbol = "ewizard_fnClearModiRec",
    const_name = CMD
)]
pub fn implement() {
    crate::edits::clear()
}
