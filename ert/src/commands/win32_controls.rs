use crate::types::type_ids::{OWNER_COMMON_DLG, OWNER_DLG_TEMPLATE, OWNER_EDIT_BOX, OWNER_HYPER_LINKER, OWNER_LABEL, OWNER_TAB};
use crate::runtime::value;
use crate::types::dlg_template::*;
use edk::abi::*;
#[cfg(windows)]
use crate::runtime::ui_common::w32;
#[cfg(windows)]
use crate::runtime::ui_host;
#[cfg(windows)]
use crate::types::label::K_MSG_LABEL_FEEDBACK;

#[edk::edk_cmd(name = "取子夹数目", eg = "GetCount", owner_type = OWNER_TAB, symbol = "krnln_fnGetTabCount", const_name = CLASS_TAB_FN_GET_TAB_COUNT)]
pub fn class_tab_fn_get_tab_count(unit: edk::UnitRef) -> i32 { crate::types::tab::tab_get_count(unit) }

#[edk::edk_cmd(name = "取子夹名称", eg = "GetName", owner_type = OWNER_TAB, symbol = "krnln_fnGetTabName", const_name = CLASS_TAB_FN_GET_TAB_NAME)]
pub fn class_tab_fn_get_tab_name(
    unit: edk::UnitRef,
    #[arg(name = "子夹索引", explain = "1 代表子夹一，2 代表子夹二，如此类推")] arg1: i32,
) -> String {
    crate::types::tab::tab_get_name(unit, arg1)
}

#[edk::edk_cmd(
    name = "置子夹名称", eg = "SetName", owner_type = OWNER_TAB, symbol = "krnln_fnSetTabName", const_name = CLASS_TAB_FN_SET_TAB_NAME,
    explain = "置入成功返回真，否则返回假"
)]
pub fn class_tab_fn_set_tab_name(
    unit: edk::UnitRef,
    #[arg(name = "子夹索引", explain = "1 代表子夹一，2 代表子夹二，如此类推")] arg1: i32,
    #[arg(name = "欲置入的子夹名称")] arg2: &str,
) -> bool {
    crate::types::tab::tab_set_name(unit, arg1, arg2)
}

#[edk::edk_cmd(
    name = "打开", eg = "open", owner_type = OWNER_COMMON_DLG, symbol = "krnln_fnOpenDlg", const_name = CLASS_COMMON_DLG_FN_OPEN_DLG,
    explain = "打开当前类型的对话框，返回一个逻辑值。对于类型为“打开文件”、“保存文件”、“字体选择”的对话框，如果为真，表示用户已通过该对话框输入了有效数据，否则表示用户取消了该对话框，且没有输入任何有效数据。对于类型为“打开帮助”的对话框，如打开帮助成功则返回真，否则返回假"
)]
pub fn class_common_dlg_fn_open_dlg(unit: edk::UnitRef) -> bool { crate::types::common_dlg::common_dlg_open(unit) }

mod class_edit_box_fn_add_text_m {
    use super::*;
    #[cfg(windows)]
    use crate::runtime::ui_common::w32;
    #[cfg(windows)]
    use crate::runtime::ui_host;
    #[cfg(windows)]
    use crate::runtime::value;
    #[cfg(windows)]
    const EM_SCROLLCARET: u32 = 0x00B7;

    edk::edk_raw_cmd! {
        name: "加入文本",
        eg: "AddText",
        explain: "将指定文本加入到编辑框内容的尾部",
        owner_type: OWNER_EDIT_BOX,
        state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | CommandState::OS_WIN.raw()),
        symbol: "krnln_fnAddText",
        args: [
            edk::edk_arg!("欲加入文本", SDT_TEXT),
        ],
        fn: implement,
    }

    fn implement(_ret: *mut MDataInf, args: &[MDataInf]) {
        #[cfg(windows)]
        {
            if args.len() < 2 {
                return;
            }
            let hwnd = ui_host::resolve_arg_hwnd(args, 0, true);
            if hwnd.is_null() || unsafe { w32::IsWindow(hwnd) } == 0 {
                return;
            }
            for arg in &args[1..] {
                let slot = value::copy_slot(arg);
                if slot.dt_data_type != SDT_TEXT {
                    continue;
                }
                let text = value::read_text_lossy(&slot);
                let wide = edk::ui::to_wide_nul(&text);
                unsafe {
                    let len = w32::GetWindowTextLengthW(hwnd);
                    let _ = w32::SendMessageW(hwnd, w32::EM_SETSEL, len as usize, len as isize);
                    let _ = w32::SendMessageW(hwnd, EM_SCROLLCARET, 0, 0);
                    let _ = w32::SendMessageW(
                        hwnd,
                        w32::EM_REPLACESEL,
                        0,
                        wide.as_ptr() as isize,
                    );
                }
            }
        }
        #[cfg(not(windows))]
        {
        }
    }
}
pub use class_edit_box_fn_add_text_m::CMD as CLASS_EDIT_BOX_FN_ADD_TEXT;

#[edk::edk_cmd(
    name = "跳转", eg = "goto", owner_type = OWNER_HYPER_LINKER, symbol = "krnln_fnGotoInternet", const_name = CLASS_HYPER_LINKER_FN_GOTO_INTERNET,
    explain = "跳转到指定的邮件或 Internet 地址"
)]
pub fn class_hyper_linker_fn_goto_internet(unit: edk::UnitRef) { crate::types::hyper_linker::hyper_linker_goto(unit); }

#[edk::edk_cmd(
    name = "调用反馈事件", eg = "SendLabelMsg", owner_type = OWNER_LABEL, level = secondary, symbol = "krnln_fnSendLabelMsg", const_name = CLASS_LABEL_FN_SEND_LABEL_MSG,
    explain = "产生标签的反馈事件，以调用此标签的“反馈事件”用户事件处理子程序，可以用作在多线程处理中将控制权转移到程序主线程上去执行。返回用户事件处理子程序所返回的值，如果没有相应的事件处理子程序或采用投递方式传递事件消息，将返回零"
)]
pub fn class_label_fn_send_label_msg(
    unit: edk::UnitRef,
    #[arg(name = "参数一", explain = "为反馈事件所携带的第一个参数，如果被省略，默认值为零")] arg1: Option<i32>,
    #[arg(name = "参数二", explain = "为反馈事件所携带的第二个参数，如果被省略，默认值为零")] arg2: Option<i32>,
    #[arg(name = "事件传递方式", explain = "为真则采用发送方式传递事件消息，此时本命令将一直等待到“反馈事件”用户事件处理子程序处理完毕后才返回，为假则采用投递方式传递事件消息，此时本命令将直接返回且不等待用户事件处理子程序处理完毕（用户事件处理子程序将在空闲时被调用）。如果本参数被省略，默认采用发送方式传递事件")] arg3: Option<bool>,
) -> i32 {
    #[cfg(windows)]
    {
        let hwnd = ui_host::resolve_unit_hwnd(unit.form_id, unit.unit_id, true);
        if hwnd.is_null() || unsafe { w32::IsWindow(hwnd) } == 0 {
            return 0;
        }
        let wp = (arg1.unwrap_or(0) as isize) as usize;
        let lp = arg2.unwrap_or(0) as isize;
        let sync_send = arg3.unwrap_or(true);
        unsafe {
            if sync_send {
                w32::SendMessageW(hwnd, K_MSG_LABEL_FEEDBACK, wp, lp) as i32
            } else {
                let _ = w32::PostMessageW(hwnd, K_MSG_LABEL_FEEDBACK, wp, lp);
                0
            }
        }
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, arg1, arg2, arg3);
        0
    }
}

edk::edk_raw_cmd! {
    const_name: CLASS_DLG_TPL_CTOR, entry_name: class_dlg_tpl_ctor, name: "构造", eg: "DlgTpl_ctor",
    explain: "初始化空对话框模板对象",
    owner_type: OWNER_DLG_TEMPLATE,
    state: CommandState(DLG_TPL_CMD_OS.raw() | CommandState::HIDDEN.raw() | CommandState::OBJECT_CONSTRUCT.raw()),
    ret: SDT_NULL, symbol: "krnln_fnDlgTplCtor",
    args: [],
    body: |_ret, args| {
        if let Some(a0) = args.first() {
            unsafe {
                let slot = extract_slot(a0);
                if !slot.is_null() { *slot = 0; }
            }
        }
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DLG_TPL_COPY, entry_name: class_dlg_tpl_copy, name: "复制", eg: "DlgTpl_copy",
    explain: "引用计数共享拷贝对话框模板对象",
    owner_type: OWNER_DLG_TEMPLATE,
    state: CommandState(DLG_TPL_CMD_OS.raw() | CommandState::HIDDEN.raw() | CommandState::OBJECT_COPY.raw()),
    ret: SDT_NULL, symbol: "krnln_fnDlgTplCopy",
    args: [edk::edk_arg!("源对象", DLG_TPL_DATA_TYPE, ArgState::NONE, "被复制的源对话框模板对象")],
    body: |_ret, args| {
        if args.len() >= 2 {
            unsafe {
                let dst = extract_slot(&args[0]);
                let src = extract_handle(&args[1]);
                if !dst.is_null() { *dst = obj_retain(src); }
            }
        }
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DLG_TPL_DTOR, entry_name: class_dlg_tpl_dtor, name: "析构", eg: "DlgTpl_dtor",
    explain: "释放对话框模板对象内存",
    owner_type: OWNER_DLG_TEMPLATE,
    state: CommandState(DLG_TPL_CMD_OS.raw() | CommandState::HIDDEN.raw() | CommandState::OBJECT_FREE.raw()),
    ret: SDT_NULL, symbol: "krnln_fnDlgTplDtor",
    args: [],
    body: |_ret, args| {
        if let Some(a0) = args.first() {
            unsafe {
                let slot = extract_slot(a0);
                if !slot.is_null() {
                    let h = *slot;
                    *slot = 0;
                    obj_release(h);
                }
            }
        }
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DLG_TPL_INIT, entry_name: class_dlg_tpl_init, name: "初始化", eg: "Init",
    explain: "初始化 Win32 内存对话框模板（DLU 坐标，默认 宋体 9pt 居中模态框）",
    owner_type: OWNER_DLG_TEMPLATE, state: CommandState(DLG_TPL_CMD_OS.raw()), ret: SDT_BOOL, symbol: "krnln_fnDlgTplInit",
    args: [
        edk::edk_arg!("标题", SDT_TEXT, ArgState::NONE, "对话框标题栏文本"),
        edk::edk_arg!("宽度", SDT_INT, ArgState::NONE, "对话框客户区宽度（DLU 对话框单位）"),
        edk::edk_arg!("高度", SDT_INT, ArgState::NONE, "对话框客户区高度（DLU 对话框单位）"),
        edk::edk_arg!("字体名", SDT_TEXT, ArgState::OPTIONAL, "对话框字体名称，省略默认为“宋体”"),
        edk::edk_arg!("字号", SDT_INT, ArgState::OPTIONAL, "对话框字号（磅），省略默认为 9"),
        edk::edk_arg!("样式", SDT_INT, ArgState::OPTIONAL, "Win32 窗口样式，省略默认 WS_POPUP|WS_CAPTION|WS_SYSMENU|DS_MODALFRAME|DS_CENTER|DS_SETFONT"),
        edk::edk_arg!("扩展样式", SDT_INT, ArgState::OPTIONAL, "Win32 扩展窗口样式，省略默认为 0"),
    ],
    body: |ret, args| {
        value::write_bool(ret, op_init(args));
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DLG_TPL_LOAD_BIN, entry_name: class_dlg_tpl_load_bin, name: "从字节集载入", eg: "LoadFromBin",
    explain: "直接载入标准 Win32 DLGTEMPLATE 或 DLGTEMPLATEEX 二进制模板字节集",
    owner_type: OWNER_DLG_TEMPLATE, state: CommandState(DLG_TPL_CMD_OS.raw()), ret: SDT_BOOL, symbol: "krnln_fnDlgTplLoadBin",
    args: [edk::edk_arg!("模板字节集", SDT_BIN, ArgState::NONE, "标准 Win32 对话框资源二进制数据")],
    body: |ret, args| {
        value::write_bool(ret, op_load_bin(args));
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DLG_TPL_TO_BIN, entry_name: class_dlg_tpl_to_bin, name: "导出字节集", eg: "ToBin",
    explain: "导出按 DWORD 对齐的标准 Win32 DLGTEMPLATE 内存字节集",
    owner_type: OWNER_DLG_TEMPLATE, state: CommandState(DLG_TPL_CMD_OS.raw()), ret: SDT_BIN, symbol: "krnln_fnDlgTplToBin",
    args: [],
    body: |ret, args| {
        let bin = op_to_bin(args); value::write_bytes(ret, &bin);
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DLG_TPL_ADD_CONTROL, entry_name: class_dlg_tpl_add_control, name: "加入控件", eg: "AddControl",
    explain: "向对话框模板添加一个任意 Win32 类名的子控件（DLU 坐标）",
    owner_type: OWNER_DLG_TEMPLATE, state: CommandState(DLG_TPL_CMD_OS.raw()), ret: SDT_BOOL, symbol: "krnln_fnDlgTplAddControl",
    args: [
        edk::edk_arg!("控件ID", SDT_INT, ArgState::NONE, "子控件 ID（1=确认，2=取消，其它自定义）"),
        edk::edk_arg!("类名", SDT_TEXT, ArgState::NONE, "Win32 控件类名（如 Button / Edit / Static / ListBox / ComboBox / SysListView32）"),
        edk::edk_arg!("标题", SDT_TEXT, ArgState::NONE, "控件初始文本或标题"),
        edk::edk_arg!("左边", SDT_INT, ArgState::NONE, "控件左边位置（DLU）"),
        edk::edk_arg!("顶边", SDT_INT, ArgState::NONE, "控件顶边位置（DLU）"),
        edk::edk_arg!("宽度", SDT_INT, ArgState::NONE, "控件宽度（DLU）"),
        edk::edk_arg!("高度", SDT_INT, ArgState::NONE, "控件高度（DLU）"),
        edk::edk_arg!("样式", SDT_INT, ArgState::OPTIONAL, "控件样式，省略默认 WS_CHILD|WS_VISIBLE"),
        edk::edk_arg!("扩展样式", SDT_INT, ArgState::OPTIONAL, "控件扩展样式，省略默认为 0"),
    ],
    body: |ret, args| {
        value::write_bool(ret, op_add_control(args));
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DLG_TPL_ADD_STATIC, entry_name: class_dlg_tpl_add_static, name: "加入标签", eg: "AddStatic",
    explain: "向对话框模板添加一个静态文本标签（Static，DLU 坐标）",
    owner_type: OWNER_DLG_TEMPLATE, state: CommandState(DLG_TPL_CMD_OS.raw()), ret: SDT_BOOL, symbol: "krnln_fnDlgTplAddStatic",
    args: [
        edk::edk_arg!("控件ID", SDT_INT, ArgState::NONE, "控件 ID（无需单独访问可传 -1）"),
        edk::edk_arg!("标题", SDT_TEXT, ArgState::NONE, "标签显示文本"),
        edk::edk_arg!("左边", SDT_INT, ArgState::NONE, "左边位置（DLU）"),
        edk::edk_arg!("顶边", SDT_INT, ArgState::NONE, "顶边位置（DLU）"),
        edk::edk_arg!("宽度", SDT_INT, ArgState::NONE, "宽度（DLU）"),
        edk::edk_arg!("高度", SDT_INT, ArgState::NONE, "高度（DLU）"),
        edk::edk_arg!("附加样式", SDT_INT, ArgState::OPTIONAL, "附加 Static 样式，省略默认为 0"),
    ],
    body: |ret, args| {
        value::write_bool(ret, op_add_static(args));
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DLG_TPL_ADD_EDIT, entry_name: class_dlg_tpl_add_edit, name: "加入编辑框", eg: "AddEdit",
    explain: "向对话框模板添加一个编辑框（Edit，DLU 坐标）",
    owner_type: OWNER_DLG_TEMPLATE, state: CommandState(DLG_TPL_CMD_OS.raw()), ret: SDT_BOOL, symbol: "krnln_fnDlgTplAddEdit",
    args: [
        edk::edk_arg!("控件ID", SDT_INT, ArgState::NONE, "控件 ID"),
        edk::edk_arg!("初始文本", SDT_TEXT, ArgState::NONE, "编辑框初始内容"),
        edk::edk_arg!("左边", SDT_INT, ArgState::NONE, "左边位置（DLU）"),
        edk::edk_arg!("顶边", SDT_INT, ArgState::NONE, "顶边位置（DLU）"),
        edk::edk_arg!("宽度", SDT_INT, ArgState::NONE, "宽度（DLU）"),
        edk::edk_arg!("高度", SDT_INT, ArgState::NONE, "高度（DLU）"),
        edk::edk_arg!("多行", SDT_BOOL, ArgState::OPTIONAL, "是否多行并带纵向滚动条，省略默认为假"),
        edk::edk_arg!("只读", SDT_BOOL, ArgState::OPTIONAL, "是否只读（经典系统灰底），省略默认为假"),
        edk::edk_arg!("附加样式", SDT_INT, ArgState::OPTIONAL, "附加 Edit 样式（如密码框 ES_PASSWORD=32），省略默认为 0"),
    ],
    body: |ret, args| {
        value::write_bool(ret, op_add_edit(args));
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DLG_TPL_ADD_BUTTON, entry_name: class_dlg_tpl_add_button, name: "加入按钮", eg: "AddButton",
    explain: "向对话框模板添加一个按钮（Button，支持 & 快捷键助记符，DLU 坐标）",
    owner_type: OWNER_DLG_TEMPLATE, state: CommandState(DLG_TPL_CMD_OS.raw()), ret: SDT_BOOL, symbol: "krnln_fnDlgTplAddButton",
    args: [
        edk::edk_arg!("控件ID", SDT_INT, ArgState::NONE, "控件 ID（1=确认，2=取消）"),
        edk::edk_arg!("标题", SDT_TEXT, ArgState::NONE, "按钮文本（如 确认(&O)）"),
        edk::edk_arg!("左边", SDT_INT, ArgState::NONE, "左边位置（DLU）"),
        edk::edk_arg!("顶边", SDT_INT, ArgState::NONE, "顶边位置（DLU）"),
        edk::edk_arg!("宽度", SDT_INT, ArgState::NONE, "宽度（DLU）"),
        edk::edk_arg!("高度", SDT_INT, ArgState::NONE, "高度（DLU）"),
        edk::edk_arg!("默认按钮", SDT_BOOL, ArgState::OPTIONAL, "是否为回车默认按钮（BS_DEFPUSHBUTTON），省略默认为假"),
        edk::edk_arg!("附加样式", SDT_INT, ArgState::OPTIONAL, "附加 Button 样式，省略默认为 0"),
    ],
    body: |ret, args| {
        value::write_bool(ret, op_add_button(args));
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DLG_TPL_ADD_CHECKBOX, entry_name: class_dlg_tpl_add_checkbox, name: "加入选择框", eg: "AddCheckBox",
    explain: "向对话框模板添加一个自动复选框（BS_AUTOCHECKBOX，DLU 坐标）",
    owner_type: OWNER_DLG_TEMPLATE, state: CommandState(DLG_TPL_CMD_OS.raw()), ret: SDT_BOOL, symbol: "krnln_fnDlgTplAddCheckBox",
    args: [
        edk::edk_arg!("控件ID", SDT_INT, ArgState::NONE, "控件 ID"),
        edk::edk_arg!("标题", SDT_TEXT, ArgState::NONE, "选择框文本"),
        edk::edk_arg!("左边", SDT_INT, ArgState::NONE, "左边位置（DLU）"),
        edk::edk_arg!("顶边", SDT_INT, ArgState::NONE, "顶边位置（DLU）"),
        edk::edk_arg!("宽度", SDT_INT, ArgState::NONE, "宽度（DLU）"),
        edk::edk_arg!("高度", SDT_INT, ArgState::NONE, "高度（DLU）"),
        edk::edk_arg!("附加样式", SDT_INT, ArgState::OPTIONAL, "附加样式，省略默认为 0"),
    ],
    body: |ret, args| {
        value::write_bool(ret, op_add_checkbox(args));
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DLG_TPL_ADD_LISTBOX, entry_name: class_dlg_tpl_add_listbox, name: "加入列表框", eg: "AddListBox",
    explain: "向对话框模板添加一个标准列表框（ListBox，DLU 坐标）",
    owner_type: OWNER_DLG_TEMPLATE, state: CommandState(DLG_TPL_CMD_OS.raw()), ret: SDT_BOOL, symbol: "krnln_fnDlgTplAddListBox",
    args: [
        edk::edk_arg!("控件ID", SDT_INT, ArgState::NONE, "控件 ID"),
        edk::edk_arg!("左边", SDT_INT, ArgState::NONE, "左边位置（DLU）"),
        edk::edk_arg!("顶边", SDT_INT, ArgState::NONE, "顶边位置（DLU）"),
        edk::edk_arg!("宽度", SDT_INT, ArgState::NONE, "宽度（DLU）"),
        edk::edk_arg!("高度", SDT_INT, ArgState::NONE, "高度（DLU）"),
        edk::edk_arg!("附加样式", SDT_INT, ArgState::OPTIONAL, "附加 ListBox 样式，省略默认为 0"),
    ],
    body: |ret, args| {
        value::write_bool(ret, op_add_listbox(args));
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DLG_TPL_ADD_CHECK_LISTBOX, entry_name: class_dlg_tpl_add_check_listbox, name: "加入勾选列表框",
    eg: "AddCheckListBox",
    explain: "向对话框模板添加一个内置自绘勾选列表框（复刻 MFC CCheckListBox，点击/空格/双击切换，变更时发送 HIWORD(wParam)=32769 通知）",
    owner_type: OWNER_DLG_TEMPLATE, state: CommandState(DLG_TPL_CMD_OS.raw()), ret: SDT_BOOL, symbol: "krnln_fnDlgTplAddCheckListBox",
    args: [
        edk::edk_arg!("控件ID", SDT_INT, ArgState::NONE, "控件 ID"),
        edk::edk_arg!("左边", SDT_INT, ArgState::NONE, "左边位置（DLU）"),
        edk::edk_arg!("顶边", SDT_INT, ArgState::NONE, "顶边位置（DLU）"),
        edk::edk_arg!("宽度", SDT_INT, ArgState::NONE, "宽度（DLU）"),
        edk::edk_arg!("高度", SDT_INT, ArgState::NONE, "高度（DLU）"),
        edk::edk_arg!("附加样式", SDT_INT, ArgState::OPTIONAL, "附加 ListBox 样式，省略默认为 0"),
    ],
    body: |ret, args| {
        value::write_bool(ret, op_add_check_listbox(args));
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DLG_TPL_ADD_COMBOBOX, entry_name: class_dlg_tpl_add_combobox, name: "加入组合框", eg: "AddComboBox",
    explain: "向对话框模板添加一个下拉组合框（ComboBox，DLU 坐标）",
    owner_type: OWNER_DLG_TEMPLATE, state: CommandState(DLG_TPL_CMD_OS.raw()), ret: SDT_BOOL, symbol: "krnln_fnDlgTplAddComboBox",
    args: [
        edk::edk_arg!("控件ID", SDT_INT, ArgState::NONE, "控件 ID"),
        edk::edk_arg!("左边", SDT_INT, ArgState::NONE, "左边位置（DLU）"),
        edk::edk_arg!("顶边", SDT_INT, ArgState::NONE, "顶边位置（DLU）"),
        edk::edk_arg!("宽度", SDT_INT, ArgState::NONE, "宽度（DLU）"),
        edk::edk_arg!("高度", SDT_INT, ArgState::NONE, "下拉展开总高度（DLU）"),
        edk::edk_arg!("仅选择", SDT_BOOL, ArgState::OPTIONAL, "真=仅允许下拉选择(CBS_DROPDOWNLIST)，假=允许编辑，省略默认为真"),
        edk::edk_arg!("附加样式", SDT_INT, ArgState::OPTIONAL, "附加 ComboBox 样式，省略默认为 0"),
    ],
    body: |ret, args| {
        value::write_bool(ret, op_add_combobox(args));
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DLG_TPL_ATTACH_CHECK_LIST, entry_name: class_dlg_tpl_attach_check_list, name: "注册勾选列表",
    eg: "AttachCheckList",
    explain: "为通过“从字节集载入”加载的模板中指定 OwnerDraw ListBox 控件 ID 启用内置勾选框自绘与交互",
    owner_type: OWNER_DLG_TEMPLATE, state: CommandState(DLG_TPL_CMD_OS.raw()), ret: SDT_BOOL, symbol: "krnln_fnDlgTplAttachCheckList",
    args: [edk::edk_arg!("控件ID", SDT_INT, ArgState::NONE, "待接管勾选绘制的列表框控件 ID")],
    body: |ret, args| {
        value::write_bool(ret, op_attach_check_list(args));
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DLG_TPL_DO_MODAL, entry_name: class_dlg_tpl_do_modal, name: "弹出模态", eg: "DoModal",
    explain: "调用 DialogBoxIndirectParamW 弹出原生模态对话框，返回“结束对话框”指定的整数值（取消或 Esc 返回 2）",
    owner_type: OWNER_DLG_TEMPLATE, state: CommandState(DLG_TPL_CMD_OS.raw()), ret: SDT_INT, symbol: "krnln_fnDlgTplDoModal",
    args: [
        edk::edk_arg!("父窗口", SDT_ALL, ArgState::OPTIONAL, "父窗口对象或窗口句柄，省略默认当前活动窗口"),
        edk::edk_arg!("消息回调", SDT_ALL, ArgState::OPTIONAL, "对话框消息回调子程序指针（签名：对话框句柄:指针型, 消息:整数型, 参数一:指针型, 参数二:指针型, 用户参数:指针型 -> 整数型）"),
        edk::edk_arg!("用户参数", SDT_ALL, ArgState::OPTIONAL, "原样传递给消息回调的自定义用户参数"),
    ],
    body: |ret, args| {
        value::write_int(ret, do_modal(args));
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DLG_TPL_CREATE_MODELESS, entry_name: class_dlg_tpl_create_modeless, name: "创建非模态",
    eg: "CreateModeless",
    explain: "调用 CreateDialogIndirectParamW 创建并显示原生非模态对话框，成功返回对话框窗口句柄",
    owner_type: OWNER_DLG_TEMPLATE, state: CommandState(DLG_TPL_CMD_OS.raw()), ret: SDT_PTR, symbol: "krnln_fnDlgTplCreateModeless",
    args: [
        edk::edk_arg!("父窗口", SDT_ALL, ArgState::OPTIONAL, "父窗口对象或窗口句柄，省略默认当前活动窗口"),
        edk::edk_arg!("消息回调", SDT_ALL, ArgState::OPTIONAL, "对话框消息回调子程序指针"),
        edk::edk_arg!("用户参数", SDT_ALL, ArgState::OPTIONAL, "原样传递给消息回调的自定义用户参数"),
    ],
    body: |ret, args| {
        value::write_uintptr(ret, create_modeless(args));
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DLG_TPL_GET_ITEM, entry_name: class_dlg_tpl_get_item, name: "取控件句柄", eg: "GetDlgItem",
    explain: "按控件 ID 获取对话框中子控件的 Win32 窗口句柄（GetDlgItem）",
    owner_type: OWNER_DLG_TEMPLATE, state: CommandState(DLG_TPL_CMD_OS.raw()), ret: SDT_PTR, symbol: "krnln_fnDlgTplGetItem",
    args: [
        edk::edk_arg!("对话框句柄", SDT_PTR, ArgState::NONE, "回调函数收到的对话框句柄"),
        edk::edk_arg!("控件ID", SDT_INT, ArgState::NONE, "子控件 ID"),
    ],
    body: |ret, args| {
        let h = unsafe { arg_ptr_usize(args.get(1)) };
        let id = value::arg_i32(args, 2, 0);
        value::write_uintptr(ret, get_item(h, id));
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DLG_TPL_GET_ITEM_TEXT, entry_name: class_dlg_tpl_get_item_text, name: "取控件文本",
    eg: "GetDlgItemText",
    explain: "按控件 ID 读取对话框子控件的 UTF-8 文本（GetDlgItemTextW）",
    owner_type: OWNER_DLG_TEMPLATE, state: CommandState(DLG_TPL_CMD_OS.raw()), ret: SDT_TEXT, symbol: "krnln_fnDlgTplGetItemText",
    args: [
        edk::edk_arg!("对话框句柄", SDT_PTR, ArgState::NONE, "回调函数收到的对话框句柄"),
        edk::edk_arg!("控件ID", SDT_INT, ArgState::NONE, "子控件 ID"),
    ],
    body: |ret, args| {
        let h = unsafe { arg_ptr_usize(args.get(1)) };
        let id = value::arg_i32(args, 2, 0);
        let s = get_item_text(h, id);
        value::write_text(ret, &s);
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DLG_TPL_SET_ITEM_TEXT, entry_name: class_dlg_tpl_set_item_text, name: "置控件文本",
    eg: "SetDlgItemText",
    explain: "按控件 ID 设置对话框子控件的 UTF-8 文本（SetDlgItemTextW）",
    owner_type: OWNER_DLG_TEMPLATE, state: CommandState(DLG_TPL_CMD_OS.raw()), ret: SDT_BOOL, symbol: "krnln_fnDlgTplSetItemText",
    args: [
        edk::edk_arg!("对话框句柄", SDT_PTR, ArgState::NONE, "回调函数收到的对话框句柄"),
        edk::edk_arg!("控件ID", SDT_INT, ArgState::NONE, "子控件 ID"),
        edk::edk_arg!("文本", SDT_TEXT, ArgState::NONE, "欲写入的文本内容"),
    ],
    body: |ret, args| {
        let h = unsafe { arg_ptr_usize(args.get(1)) };
        let id = value::arg_i32(args, 2, 0);
        let txt = value::arg_text(args, 3);
        value::write_bool(ret, set_item_text(h, id, txt));
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DLG_TPL_END_DIALOG, entry_name: class_dlg_tpl_end_dialog, name: "结束对话框", eg: "EndDialog",
    explain: "关闭模态或非模态对话框并返回结果码（EndDialog / DestroyWindow）",
    owner_type: OWNER_DLG_TEMPLATE, state: CommandState(DLG_TPL_CMD_OS.raw()), ret: SDT_BOOL, symbol: "krnln_fnDlgTplEndDialog",
    args: [
        edk::edk_arg!("对话框句柄", SDT_PTR, ArgState::NONE, "回调函数收到的对话框句柄"),
        edk::edk_arg!("返回值", SDT_INT, ArgState::OPTIONAL, "模态对话框返回值（如 1=确认、2=取消），省略默认为 0"),
    ],
    body: |ret, args| {
        let h = unsafe { arg_ptr_usize(args.get(1)) };
        let code = value::arg_i32(args, 2, 0);
        value::write_bool(ret, end_dialog_hwnd(h as *mut core::ffi::c_void, code));
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DLG_TPL_CHK_CLEAR, entry_name: class_dlg_tpl_chk_clear, name: "勾选列表_清空", eg: "CheckListClear",
    explain: "清空指定勾选列表框中的所有表项与勾选状态",
    owner_type: OWNER_DLG_TEMPLATE, state: CommandState(DLG_TPL_CMD_OS.raw()), ret: SDT_NULL, symbol: "krnln_fnDlgTplChkClear",
    args: [
        edk::edk_arg!("对话框句柄", SDT_PTR, ArgState::NONE, "对话框句柄"),
        edk::edk_arg!("控件ID", SDT_INT, ArgState::NONE, "勾选列表框控件 ID"),
    ],
    body: |_ret, args| {
        let h = unsafe { arg_ptr_usize(args.get(1)) };
        let id = value::arg_i32(args, 2, 0);
        chk_clear(h, id);
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DLG_TPL_CHK_ADD, entry_name: class_dlg_tpl_chk_add, name: "勾选列表_加入项目", eg: "CheckListAdd",
    explain: "向勾选列表框尾部加入一项，返回 0 起始的行索引",
    owner_type: OWNER_DLG_TEMPLATE, state: CommandState(DLG_TPL_CMD_OS.raw()), ret: SDT_INT, symbol: "krnln_fnDlgTplChkAdd",
    args: [
        edk::edk_arg!("对话框句柄", SDT_PTR, ArgState::NONE, "对话框句柄"),
        edk::edk_arg!("控件ID", SDT_INT, ArgState::NONE, "勾选列表框控件 ID"),
        edk::edk_arg!("文本", SDT_TEXT, ArgState::NONE, "表项显示文本"),
        edk::edk_arg!("项目数值", SDT_INT, ArgState::OPTIONAL, "关联整数数据，省略默认为 0"),
        edk::edk_arg!("已选中", SDT_BOOL, ArgState::OPTIONAL, "初始是否勾选，省略默认为假"),
        edk::edk_arg!("允许操作", SDT_BOOL, ArgState::OPTIONAL, "是否允许用户切换勾选（假=灰显锁定），省略默认为真"),
    ],
    body: |ret, args| {
        let h = unsafe { arg_ptr_usize(args.get(1)) };
        let id = value::arg_i32(args, 2, 0);
        let txt = value::arg_text(args, 3);
        let data = value::arg_i32(args, 4, 0);
        let chk = value::arg_bool(args, 5, false);
        let en = value::arg_bool(args, 6, true);
        value::write_int(ret, chk_add(h, id, txt, data, chk, en));
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DLG_TPL_CHK_COUNT, entry_name: class_dlg_tpl_chk_count, name: "勾选列表_取项目数", eg: "CheckListCount",
    explain: "取勾选列表框当前表项总数",
    owner_type: OWNER_DLG_TEMPLATE, state: CommandState(DLG_TPL_CMD_OS.raw()), ret: SDT_INT, symbol: "krnln_fnDlgTplChkCount",
    args: [
        edk::edk_arg!("对话框句柄", SDT_PTR, ArgState::NONE, "对话框句柄"),
        edk::edk_arg!("控件ID", SDT_INT, ArgState::NONE, "勾选列表框控件 ID"),
    ],
    body: |ret, args| {
        let h = unsafe { arg_ptr_usize(args.get(1)) };
        let id = value::arg_i32(args, 2, 0);
        value::write_int(ret, chk_count(h, id));
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DLG_TPL_CHK_GET_CUR_SEL, entry_name: class_dlg_tpl_chk_get_cur_sel, name: "勾选列表_取现行选中",
    eg: "CheckListGetCurSel",
    explain: "取勾选列表框当前高亮焦点行索引（0 起始，无选中返回 -1）",
    owner_type: OWNER_DLG_TEMPLATE, state: CommandState(DLG_TPL_CMD_OS.raw()), ret: SDT_INT, symbol: "krnln_fnDlgTplChkGetCurSel",
    args: [
        edk::edk_arg!("对话框句柄", SDT_PTR, ArgState::NONE, "对话框句柄"),
        edk::edk_arg!("控件ID", SDT_INT, ArgState::NONE, "勾选列表框控件 ID"),
    ],
    body: |ret, args| {
        let h = unsafe { arg_ptr_usize(args.get(1)) };
        let id = value::arg_i32(args, 2, 0);
        value::write_int(ret, chk_get_cur_sel(h, id));
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DLG_TPL_CHK_SET_CUR_SEL, entry_name: class_dlg_tpl_chk_set_cur_sel, name: "勾选列表_置现行选中",
    eg: "CheckListSetCurSel",
    explain: "设置勾选列表框当前高亮焦点行索引",
    owner_type: OWNER_DLG_TEMPLATE, state: CommandState(DLG_TPL_CMD_OS.raw()), ret: SDT_BOOL, symbol: "krnln_fnDlgTplChkSetCurSel",
    args: [
        edk::edk_arg!("对话框句柄", SDT_PTR, ArgState::NONE, "对话框句柄"),
        edk::edk_arg!("控件ID", SDT_INT, ArgState::NONE, "勾选列表框控件 ID"),
        edk::edk_arg!("项目索引", SDT_INT, ArgState::NONE, "0 起始行索引（-1 取消选中）"),
    ],
    body: |ret, args| {
        let h = unsafe { arg_ptr_usize(args.get(1)) };
        let id = value::arg_i32(args, 2, 0);
        let idx = value::arg_i32(args, 3, -1);
        value::write_bool(ret, chk_set_cur_sel(h, id, idx));
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DLG_TPL_CHK_GET_DATA, entry_name: class_dlg_tpl_chk_get_data, name: "勾选列表_取项目数值",
    eg: "CheckListGetData",
    explain: "取勾选列表框指定行关联的整数项目数值",
    owner_type: OWNER_DLG_TEMPLATE, state: CommandState(DLG_TPL_CMD_OS.raw()), ret: SDT_INT, symbol: "krnln_fnDlgTplChkGetData",
    args: [
        edk::edk_arg!("对话框句柄", SDT_PTR, ArgState::NONE, "对话框句柄"),
        edk::edk_arg!("控件ID", SDT_INT, ArgState::NONE, "勾选列表框控件 ID"),
        edk::edk_arg!("项目索引", SDT_INT, ArgState::NONE, "0 起始行索引"),
    ],
    body: |ret, args| {
        let h = unsafe { arg_ptr_usize(args.get(1)) };
        let id = value::arg_i32(args, 2, 0);
        let idx = value::arg_i32(args, 3, -1);
        value::write_int(ret, chk_get_data(h, id, idx));
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DLG_TPL_CHK_IS_CHECKED, entry_name: class_dlg_tpl_chk_is_checked, name: "勾选列表_是否被选中",
    eg: "CheckListIsChecked",
    explain: "判断勾选列表框指定行复选框是否处于勾选状态",
    owner_type: OWNER_DLG_TEMPLATE, state: CommandState(DLG_TPL_CMD_OS.raw()), ret: SDT_BOOL, symbol: "krnln_fnDlgTplChkIsChecked",
    args: [
        edk::edk_arg!("对话框句柄", SDT_PTR, ArgState::NONE, "对话框句柄"),
        edk::edk_arg!("控件ID", SDT_INT, ArgState::NONE, "勾选列表框控件 ID"),
        edk::edk_arg!("项目索引", SDT_INT, ArgState::NONE, "0 起始行索引"),
    ],
    body: |ret, args| {
        let h = unsafe { arg_ptr_usize(args.get(1)) };
        let id = value::arg_i32(args, 2, 0);
        let idx = value::arg_i32(args, 3, -1);
        value::write_bool(ret, chk_is_checked(h, id, idx));
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DLG_TPL_CHK_SET_CHECKED, entry_name: class_dlg_tpl_chk_set_checked, name: "勾选列表_置选中",
    eg: "CheckListSetChecked",
    explain: "设置勾选列表框指定行的复选框勾选状态",
    owner_type: OWNER_DLG_TEMPLATE, state: CommandState(DLG_TPL_CMD_OS.raw()), ret: SDT_BOOL, symbol: "krnln_fnDlgTplChkSetChecked",
    args: [
        edk::edk_arg!("对话框句柄", SDT_PTR, ArgState::NONE, "对话框句柄"),
        edk::edk_arg!("控件ID", SDT_INT, ArgState::NONE, "勾选列表框控件 ID"),
        edk::edk_arg!("项目索引", SDT_INT, ArgState::NONE, "0 起始行索引"),
        edk::edk_arg!("是否选中", SDT_BOOL, ArgState::NONE, "真=勾选，假=取消勾选"),
    ],
    body: |ret, args| {
        let h = unsafe { arg_ptr_usize(args.get(1)) };
        let id = value::arg_i32(args, 2, 0);
        let idx = value::arg_i32(args, 3, -1);
        let chk = value::arg_bool(args, 4, false);
        value::write_bool(ret, chk_set_checked(h, id, idx, chk));
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_DLG_TPL_CHK_SET_ENABLED, entry_name: class_dlg_tpl_chk_set_enabled, name: "勾选列表_置允许",
    eg: "CheckListSetEnabled",
    explain: "允许或禁止用户切换指定行的勾选状态（假=灰显锁定）",
    owner_type: OWNER_DLG_TEMPLATE, state: CommandState(DLG_TPL_CMD_OS.raw()), ret: SDT_BOOL, symbol: "krnln_fnDlgTplChkSetEnabled",
    args: [
        edk::edk_arg!("对话框句柄", SDT_PTR, ArgState::NONE, "对话框句柄"),
        edk::edk_arg!("控件ID", SDT_INT, ArgState::NONE, "勾选列表框控件 ID"),
        edk::edk_arg!("项目索引", SDT_INT, ArgState::NONE, "0 起始行索引"),
        edk::edk_arg!("是否允许", SDT_BOOL, ArgState::NONE, "真=允许切换，假=灰显锁定"),
    ],
    body: |ret, args| {
        let h = unsafe { arg_ptr_usize(args.get(1)) };
        let id = value::arg_i32(args, 2, 0);
        let idx = value::arg_i32(args, 3, -1);
        let en = value::arg_bool(args, 4, true);
        value::write_bool(ret, chk_set_enabled(h, id, idx, en));
    },
}
