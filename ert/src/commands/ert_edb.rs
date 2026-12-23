use crate::runtime::{datetime, edb, value};
use edk::abi::*;
use super::OS_WL;

#[edk::edk_cmd(
    name = "是否支持多用户", eg = "MutiUser", category = 19, state = OS_WL, symbol = "krnln_fnMutiUser", const_name = FN_MUTI_USER,
    explain = "检查本支持库所提供的数据库功能是否支持多用户同时对数据库操作。如果支持，返回真，否则返回假"
)]
pub fn fn_muti_user() -> bool { true }

#[edk::edk_cmd(
    name = "取错误码", eg = "GetErrCode", category = 19, state = OS_WL, symbol = "krnln_fnGetErrCode", const_name = FN_GET_ERR_CODE,
    explain = "如果执行某数据库命令失败，在其后执行本命令可以取回非 0 的数据库错误码值。如果该数据库命令执行成功，执行本命令将返回 0 "
)]
pub fn fn_get_err_code() -> i32 { edb::with_workspace(|ws| ws.last_error()) }

#[edk::edk_cmd(
    name = "取错误信息", eg = "GetErrMsg", category = 19, state = OS_WL, symbol = "krnln_fnGetErrMsg", const_name = FN_GET_ERR_MSG,
    explain = "如果执行某数据库命令失败，在其后执行本命令可以取回错误信息文本。如果该数据库命令执行成功，执行本命令将返回空文本"
)]
pub fn fn_get_err_msg() -> String { edb::with_workspace(|ws| edb::get_error_message(ws.last_error()).to_owned()) }

mod fn_create_m {
    use super::*;
    use core::ffi::{c_char, CStr};
    use core::ptr;
    use crate::runtime::{edb, value};
    edk::edk_raw_cmd! {
        name: "创建",
        eg: "create",
        explain: "创建指定的数据库文件，如果该数据库文件存在，将被覆盖。成功返回真，失败返回假",
        category: 19,
        state: OS_WL,
        ret: SDT_BOOL,
        symbol: "krnln_fnCreate",
        args: [
            edk::edk_arg!("欲创建数据库的文件名", SDT_TEXT),
            edk::edk_arg!("字段信息表", 0x00010022u32, ArgState::RECEIVE_ARRAY_DATA, "参数数组值中顺序指定本数据库中所有字段的信息"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        value::write_bool(ret, false);
        if args.len() < 2 {
            edb::with_workspace(|ws| ws.set_error(-16));
            return;
        }
        let path = value::arg_text(args, 0);
        let ary_ptr = value::read_array_data_ptr(&args[1]);
        if path.is_empty() || ary_ptr.is_null() {
            edb::with_workspace(|ws| ws.set_error(-16));
            return;
        }

        #[repr(C)]
        struct EFieldStruct {
            name: *const c_char,
            field_type: i32,
            width: i32,
        }

        let mut defs = Vec::new();
        unsafe {
            let Some(hdr) = value::parse_array_header(ary_ptr) else {
                edb::with_workspace(|ws| ws.set_error(-16));
                return;
            };
            let elems = hdr.data_ptr as *const *const EFieldStruct;
            defs.reserve(hdr.total_elems);
            for i in 0..hdr.total_elems {
                let e = ptr::read_unaligned(elems.add(i));
                if e.is_null() {
                    defs.push(edb::CreateFieldInf {
                        name: String::new(),
                        field_type: 0,
                        width: 0,
                    });
                } else {
                    let ef = ptr::read_unaligned(e);
                    let name = if ef.name.is_null() {
                        String::new()
                    } else {
                        CStr::from_ptr(ef.name).to_string_lossy().into_owned()
                    };
                    defs.push(edb::CreateFieldInf {
                        name,
                        field_type: ef.field_type,
                        width: ef.width,
                    });
                }
            }
        }

        let err = edb::Database::create(path, &defs);
        edb::with_workspace(|ws| ws.set_error(err));
        value::write_bool(ret, err == 0);
    }
}
pub use fn_create_m::CMD as FN_CREATE;

edk::edk_raw_cmd! {
    const_name: FN_USE, entry_name: fn_use, name: "打开", eg: "use",
    explain: "打开指定的数据库文件。成功返回真，并自动将当前数据库设置为此数据库，失败返回假",
    category: 19, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw()), ret: SDT_BOOL,
    reserved: 33773, symbol: "krnln_fnUse",
    args: [
        edk::edk_arg!("数据库文件名", SDT_TEXT),
        edk::edk_arg!("在程序中使用的别名", SDT_TEXT, ArgState::OPTIONAL, "别名为在后面的程序中引用本数据库时可使用的另一个名称。欲引用一个已经被打开的数据库可以使用该数据库本身的名称（数据库名称为数据库文件名的无路径和后缀部分。譬如 c:\\my documents\\gz.edb ，其数据库名称为 gz ），也可以使用在此处所指定的别名。别名主要用作避开重复的数据库名称或者简化对长数据库名的引用。数据库名称与别名皆不区分大小写，在查找数据库时，系统将优先查找别名。如果本参数被省略，默认为没有别名"),
        edk::edk_arg!("是否只读", SDT_BOOL, ArgState::OPTIONAL, "参数值说明是否仅对数据库进行读操作，如果省略本参数，默认为假"),
        edk::edk_arg!("共享方式", SDT_INT, ArgState::OPTIONAL, "参数值指定在多用户环境中限制其它用户操作此数据库的方式。如果省略本参数，默认为“#无限制”。方式值可以为以下常量之一：\r\n  1、#无限制：允许其它用户任意操作此数据库；\r\n  2、#禁止读：禁止其它用户读此数据库；\r\n  3、#禁止写：禁止其它用户写此数据库；\r\n  4、#禁止读写：独占使用此数据库，禁止其它用户的任何操作"),
        edk::edk_arg!("保留参数1", SDT_TEXT, ArgState::OPTIONAL, "本参数仅用作保留参数位置"),
        edk::edk_arg!("数据库密码", SDT_TEXT, ArgState::OPTIONAL, "本参数提供访问数据库时所需要的密码，如果该数据库没有被加密，请提供空文本。注意“?”（即单个问号）是一个特殊的密码文本，它要求系统当发现所欲打开的数据库具有密码保护时，自动弹出一个密码输入框提示用户输入正确的密码。如果用户在该输入框中取消输入或连续三次输入了错误密码，打开命令将失败，且执行“取错误码”命令将返回-78。如果本参数被省略，默认为空文本"),
        edk::edk_arg!("索引文件表", SDT_TEXT, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_ALL_TYPE.raw()), "本参数的各参数值顺序指定本数据库的所有索引文件，它们将被同步打开，以便得到及时更新"),
    ],
    body: |ret, args| { edb::run_use_or_ruse(ret, args, false); },
}

edk::edk_raw_cmd! {
    const_name: FN_R_USE, entry_name: fn_r_use, name: "替换打开", eg: "ruse",
    explain: "打开指定的数据库文件。成功返回真，并自动关闭当前数据库后将当前数据库设置为此数据库，失败返回假",
    category: 19, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw()), ret: SDT_BOOL,
    reserved: 33774, symbol: "krnln_fnRUse",
    args: [
        edk::edk_arg!("数据库文件名", SDT_TEXT),
        edk::edk_arg!("在程序中使用的别名", SDT_TEXT, ArgState::OPTIONAL, "别名为在后面的程序中引用本数据库时可使用的另一个名称。欲引用一个已经被打开的数据库可以使用该数据库本身的名称（数据库名称为数据库文件名的无路径和后缀部分。譬如 c:\\my documents\\gz.edb ，其数据库名称为 gz ），也可以使用在此处所指定的别名。别名主要用作避开重复的数据库名称或者简化对长数据库名的引用。数据库名称与别名皆不区分大小写，在查找数据库时，系统将优先查找别名。如果本参数被省略，默认为没有别名"),
        edk::edk_arg!("是否只读", SDT_BOOL, ArgState::OPTIONAL, "参数值说明是否仅对数据库进行读操作，如果省略本参数，默认为假"),
        edk::edk_arg!("共享方式", SDT_INT, ArgState::OPTIONAL, "参数值指定在多用户环境中限制其它用户操作此数据库的方式。如果省略本参数，默认为“#无限制”。方式值可以为以下常量之一：\r\n  1、#无限制：允许其它用户任意操作此数据库；\r\n  2、#禁止读：禁止其它用户读此数据库；\r\n  3、#禁止写：禁止其它用户写此数据库；\r\n  4、#禁止读写：独占使用此数据库，禁止其它用户的任何操作"),
        edk::edk_arg!("保留参数1", SDT_TEXT, ArgState::OPTIONAL, "本参数仅用作保留参数位置"),
        edk::edk_arg!("数据库密码", SDT_TEXT, ArgState::OPTIONAL, "本参数提供访问数据库时所需要的密码，如果该数据库没有被加密，请提供空文本。注意“?”（即单个问号）是一个特殊的密码文本，它要求系统当发现所欲打开的数据库具有密码保护时，自动弹出一个密码输入框提示用户输入正确的密码。如果用户在该输入框中取消输入或连续三次输入了错误密码，打开命令将失败，且执行“取错误码”命令将返回-78。如果本参数被省略，默认为空文本"),
        edk::edk_arg!("索引文件表", SDT_TEXT, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_ALL_TYPE.raw()), "本参数的各参数值顺序指定本数据库的所有索引文件，它们将被同步打开，以便得到及时更新"),
    ],
    body: |ret, args| { edb::run_use_or_ruse(ret, args, true); },
}

#[edk::edk_cmd(
    name = "置当前库", eg = "select", category = 19, state = OS_WL, symbol = "krnln_fnSelect", const_name = FN_SELECT,
    explain = "本命令选择一个已经被打开的数据库为当前数据库，大部分数据库操作命令都针对当前数据库，譬如：记录指针的移动、字段的读写等等。如果指定数据库不存在或者尚未被打开，命令将返回假，否则返回真"
)]
pub fn fn_select(
    #[arg(name = "数据库别名或名称", explain = "参数值指定一个已经被打开的数据库")] arg1: &str,
) -> bool {
    edb::with_workspace(|ws| {
        let err = ws.select_db(arg1);
        ws.set_error(err);
        err == 0
    })
}

#[edk::edk_cmd(
    name = "取当前库", eg = "dbf", category = 19, state = OS_WL, symbol = "krnln_fnDbf", const_name = FN_DBF,
    explain = "返回当前数据库的别名，如不存在别名，则返回其名称。如果未设置当前数据库，将返回空文本"
)]
pub fn fn_dbf() -> String {
    edb::with_workspace(|ws| {
        ws.set_error(0);
        ws.cur_db()
            .map(|d| d.display_name().to_owned())
            .unwrap_or_default()
    })
}

#[edk::edk_cmd(
    name = "关闭", eg = "CloseDBF", category = 19, state = OS_WL, symbol = "krnln_fnCloseDBF", const_name = FN_CLOSE_DBF,
    explain = "本命令关闭已经被打开的指定数据库。如果没有提供数据库名称，默认为关闭当前数据库。如果当前数据库被关闭，当前数据库状态值将被设置为空，此时可重新使用“置当前库”命令来进行相应设置"
)]
pub fn fn_close_dbf(
    #[arg(name = "数据库别名或名称", explain = "参数值如果被省略，默认为关闭当前数据库")] arg1: Option<&str>,
) {
    edb::with_workspace(|ws| {
        ws.set_error(0);
        ws.close_db(arg1.unwrap_or(""));
    });
}

#[edk::edk_cmd(
    name = "全部关闭", eg = "CloseAll", category = 19, state = OS_WL, symbol = "krnln_fnCloseAll", const_name = FN_CLOSE_ALL,
    explain = "本命令关闭当前已经被打开的所有数据库"
)]
pub fn fn_close_all() {
    edb::with_workspace(|ws| {
        ws.set_error(0);
        ws.close_all();
    });
}

#[edk::edk_cmd(
    name = "取库文件名", eg = "GetDBF", category = 19, state = OS_WL, symbol = "krnln_fnGetDBF", const_name = FN_GET_DBF,
    explain = "返回当前数据库的全路径文件名。如果当前数据库不存在，返回空文本"
)]
pub fn fn_get_dbf() -> String {
    edb::with_workspace(|ws| {
        ws.set_error(0);
        ws.cur_db()
            .map(|d| d.file_path().to_owned())
            .unwrap_or_default()
    })
}

#[edk::edk_cmd(
    name = "是否已打开", eg = "used", category = 19, state = OS_WL, symbol = "krnln_fnUsed", const_name = FN_USED,
    explain = "如果指定数据库文件已经被打开，返回真，否则返回假"
)]
pub fn fn_used(
    #[arg(name = "欲测试的数据库文件名")] arg1: &str,
) -> bool {
    edb::with_workspace(|ws| ws.is_opened(arg1))
}

#[edk::edk_cmd(
    name = "取记录数", eg = "RecCount", category = 19, state = OS_WL, symbol = "krnln_fnRecCount", const_name = FN_REC_COUNT,
    explain = "返回当前数据库的记录数目。如果没有设置当前数据库或者失败，将返回 0 "
)]
pub fn fn_rec_count() -> i32 {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return 0;
        };
        match db.read_counts() {
            Ok((cnt, _)) => {
                ws.set_error(0);
                cnt
            }
            Err(e) => {
                ws.set_error(e);
                0
            }
        }
    })
}

#[edk::edk_cmd(
    name = "取创建时间", eg = "DateCreated", category = 19, state = OS_WL, symbol = "krnln_fnDateCreated", const_name = FN_DATE_CREATED,
    explain = "返回当前数据库被创建的时间"
)]
pub fn fn_date_created() -> edk::DateTime {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db() else {
            ws.set_error(-67);
            return edk::DateTime(datetime::MIN_OLE_DATE);
        };
        let d = db.created_date();
        ws.set_error(0);
        edk::DateTime(d)
    })
}

#[edk::edk_cmd(
    name = "取字段数", eg = "FCount", category = 19, state = OS_WL, symbol = "krnln_fnFCount", const_name = FN_F_COUNT,
    explain = "返回当前数据库中字段的数目"
)]
pub fn fn_f_count() -> i32 {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db() else {
            ws.set_error(-67);
            return 0;
        };
        let n = db.field_count() as i32;
        ws.set_error(0);
        n
    })
}

edk::edk_raw_cmd! {
    const_name: FN_GET_FIELD_NAME, entry_name: fn_get_field_name, name: "取字段名", eg: "GetFieldName",
    explain: "返回当前数据库中指定字段的名称。如果指定字段不存在，将返回空文本",
    category: 19, state: OS_WL, ret: SDT_TEXT, symbol: "krnln_fnGetFieldName",
    args: [edk::edk_arg!("字段名称或位置", SDT_ALL, ArgState::NONE, "参数值可以为一个字段名称文本或者一个字段位置数值，字段位置数值从 1 开始")],
    body: |ret, args| {
    let name = edb::with_workspace(|ws| {
            let Some(db) = ws.cur_db() else {
                ws.set_error(-67);
                return String::new();
            };
            let Some(arg0) = args.first() else {
                ws.set_error(-61);
                return String::new();
            };
            let Some(idx) = db.resolve_field(arg0) else {
                ws.set_error(-61);
                return String::new();
            };
            let Some(fi) = db.get_field(idx) else {
                ws.set_error(-61);
                return String::new();
            };
            let s = fi.name_str().to_owned();
            ws.set_error(0);
            s
        });
        value::write_text(ret, &name);
    },
}

edk::edk_raw_cmd! {
    const_name: FN_MODI_FIELD_NAME, entry_name: fn_modi_field_name, name: "改字段名", eg: "ModiFieldName",
    explain: "修改当前数据库中指定字段的名称。本命令只有当数据库的共享打开方式为“#禁止读写”时才有效。成功返回真，失败返回假",
    category: 19, state: OS_WL, ret: SDT_BOOL, symbol: "krnln_fnModiFieldName",
    args: [
        edk::edk_arg!("字段名称或位置", SDT_ALL, ArgState::NONE, "参数值可以为一个字段名称文本或者一个字段位置数值，字段位置数值从 1 开始"),
        edk::edk_arg!("字段的新名称", SDT_TEXT),
    ],
    body: |ret, args| {
    value::write_bool(ret, false);
        let new_name = value::arg_text(args, 1);
        let err = edb::with_workspace(|ws| {
            let Some(db) = ws.cur_db_mut() else {
                ws.set_error(-67);
                return -67;
            };
            let Some(arg0) = args.first() else {
                ws.set_error(-61);
                return -61;
            };
            let Some(idx) = db.resolve_field(arg0) else {
                ws.set_error(-61);
                return -61;
            };
            let st = db.modify_field_name(idx, new_name);
            ws.set_error(st);
            st
        });
        value::write_bool(ret, err == 0);
    },
}

edk::edk_raw_cmd! {
    const_name: FN_GET_FIELD_TYPE, entry_name: fn_get_field_type, name: "取字段类型", eg: "GetFieldType",
    explain: "返回当前数据库中指定字段的类型，字段类型值为以下常量值之一：\r\n1、#字节型； 2、#短整数型； 3、#整数型； 4、#长整数型； 5、#小数型； 6、#双精度小数型； 7、#逻辑型； 8、#日期时间型； 10、#文本型； 11、#字节集型； 12、#备注型。如果指定字段不存在，将返回 0 ",
    category: 19, state: OS_WL, ret: SDT_INT, symbol: "krnln_fnGetFieldType",
    args: [edk::edk_arg!("字段名称或位置", SDT_ALL, ArgState::NONE, "参数值可以为一个字段名称文本或者一个字段位置数值，字段位置数值从 1 开始")],
    body: |ret, args| {
    let ft = edb::with_workspace(|ws| {
            let Some(db) = ws.cur_db() else {
                ws.set_error(-67);
                return 0;
            };
            let Some(arg0) = args.first() else {
                ws.set_error(-61);
                return 0;
            };
            let Some(idx) = db.resolve_field(arg0) else {
                ws.set_error(-61);
                return 0;
            };
            let Some(fi) = db.get_field(idx) else {
                ws.set_error(-61);
                return 0;
            };
            let ft = fi.field_type;
            ws.set_error(0);
            ft
        });
        value::write_int(ret, ft);
    },
}

edk::edk_raw_cmd! {
    const_name: FN_F_SIZE, entry_name: fn_f_size, name: "取字段尺寸", eg: "FSize",
    explain: "返回当前数据库中指定字段在记录中所占的尺寸。如果指定字段不存在，将返回 0 。注意：备注型和字节集型字段将返回 4 ",
    category: 19, state: OS_WL, ret: SDT_INT, symbol: "krnln_fnFSize",
    args: [edk::edk_arg!("字段名称或位置", SDT_ALL, ArgState::NONE, "参数值可以为一个字段名称文本或者一个字段位置数值，字段位置数值从 1 开始")],
    body: |ret, args| {
    let sz = edb::with_workspace(|ws| {
            let Some(db) = ws.cur_db() else {
                ws.set_error(-67);
                return 0;
            };
            let Some(arg0) = args.first() else {
                ws.set_error(-61);
                return 0;
            };
            let Some(idx) = db.resolve_field(arg0) else {
                ws.set_error(-61);
                return 0;
            };
            let Some(fi) = db.get_field(idx) else {
                ws.set_error(-61);
                return 0;
            };
            let sz = edb::edb_field_size(fi.field_type, fi.width);
            ws.set_error(0);
            sz
        });
        value::write_int(ret, sz);
    },
}

edk::edk_raw_cmd! {
    const_name: FN_CREATE_INDEX, entry_name: fn_create_index, name: "新建索引", eg: "CreateIndex",
    explain: "在当前数据库中创建并打开一个索引文件。索引的存在将降低对数据库记录的更新速度，所以除非是较大的数据库（最起码在一千条记录以上），否则一般不用使用索引。成功返回真，失败返回假",
    category: 19, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw()), ret: SDT_BOOL,
    symbol: "krnln_fnCreateIndex",
    args: [
        edk::edk_arg!("欲创建索引文件的名称", SDT_TEXT),
        edk::edk_arg!("索引类型", SDT_INT, ArgState::OPTIONAL, "参数值可以为以下常量值之一，如果被省略，默认为“#通常索引”：\r\n1、#通常索引；\r\n2、#读音索引： 在文本型索引字段中，所有汉字根据标准读音建立索引；\r\n3、#南方读音索引： 在文本型索引字段中，所有汉字根据南方读音建立索引（南方读音不区分卷舌音和平舌音）"),
        edk::edk_arg!("索引选项", SDT_INT, ArgState::OPTIONAL, "参数值可以为以下常量值之一或者之和：\r\n1、#不区分大小写：文本型索引字段中不区分英文字母的大小写；\r\n2、#忽略所有空格：文本型索引字段中忽略所有的全、半角空格。\r\n如果本参数被省略，默认为 0 "),
        edk::edk_arg!("索引块尺寸", SDT_INT, ArgState::OPTIONAL, "参数值指定索引文件记录索引项时所使用索引块的大小，以 512 字节为单位，最大值为 10 。如果本参数被省略，默认值为 1 。仅在大型数据库中需要建立大索引块的索引文件，一般情况下使用默认值即可"),
        edk::edk_arg!("被索引字段的名称", SDT_TEXT, ArgState::RECEIVE_ALL_TYPE, "本参数的各参数值顺序指定所有被索引字段的名称，支持以数组方式直接提供多个字段"),
    ],
    body: |ret, args| {
    value::write_bool(ret, false);
        if args.len() < 5 {
            edb::with_workspace(|ws| ws.set_error(-16));
            return;
        }
        let path = value::arg_text(args, 0);
        if path.is_empty() {
            edb::with_workspace(|ws| ws.set_error(-16));
            return;
        }
        let key_type = value::arg_i32(args, 1, 1);
        let key_opts = value::arg_i32(args, 2, 0) as u32;
        let page_units = value::arg_i32(args, 3, 1);
        let fields = edb::collect_text_or_array_args(args, 4);
        let err = edb::with_workspace(|ws| {
            let Some(db) = ws.cur_db_mut() else {
                ws.set_error(-67);
                return -67;
            };
            let st = db.create_and_open_index(path, &fields, key_type, key_opts, page_units);
            ws.set_error(st);
            st
        });
        value::write_bool(ret, err == 0);
    },
}

#[edk::edk_cmd(
    name = "置当前索引", eg = "SetIndexTo", category = 19, state = OS_WL, symbol = "krnln_fnSetIndexTo", const_name = FN_SET_INDEX_TO,
    explain = "为当前数据库指定当前索引，在进行索引查找时将使用当前索引。如果指定索引不存在，将返回假"
)]
pub fn fn_set_index_to(
    #[arg(name = "索引名称", explain = "索引名称为索引文件名的无后缀部分。譬如“sy.enx”索引文件，其索引名称为“sy”")] arg1: &str,
) -> bool {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return false;
        };
        let ok = db.set_current_index(arg1);
        ws.set_error(if ok { 0 } else { -68 });
        ok
    })
}

#[edk::edk_cmd(
    name = "取当前索引", eg = "ndx", category = 19, state = OS_WL, symbol = "krnln_fnNdx", const_name = FN_NDX,
    explain = "返回当前数据库的当前索引名称。如果未设置当前数据库或无当前索引，返回空文本"
)]
pub fn fn_ndx() -> String {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db() else {
            ws.set_error(-67);
            return String::new();
        };
        let n = db.current_index_name();
        ws.set_error(0);
        n
    })
}

#[edk::edk_cmd(
    name = "更新索引", eg = "reindex", category = 19, state = OS_WL, symbol = "krnln_fnReindex", const_name = FN_REINDEX,
    explain = "通过完全重建来更新当前数据库的当前索引。成功返回真，失败返回假"
)]
pub fn fn_reindex() -> bool {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return false;
        };
        let ci = db.current_index();
        let err = if ci < 0 {
            -69
        } else {
            db.recreate_index(ci as usize, false)
        };
        ws.set_error(err);
        err == 0
    })
}

#[edk::edk_cmd(
    name = "取索引数", eg = "GetIndexCount", category = 19, state = OS_WL, symbol = "krnln_fnGetIndexCount", const_name = FN_GET_INDEX_COUNT,
    explain = "返回当前数据库中已经被打开索引的数目"
)]
pub fn fn_get_index_count() -> i32 {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db() else {
            ws.set_error(-67);
            return 0;
        };
        let n = db.index_count() as i32;
        ws.set_error(0);
        n
    })
}

#[edk::edk_cmd(
    name = "取索引名", eg = "GetIndexName", category = 19, state = OS_WL, symbol = "krnln_fnGetIndexName", const_name = FN_GET_INDEX_NAME,
    explain = "返回当前数据库中指定索引的名称。如果指定位置处不存在索引，将返回空文本"
)]
pub fn fn_get_index_name(
    #[arg(name = "索引位置", explain = "参数值指定索引在当前数据库内所有被打开索引中的位置，从 1 开始")] arg1: i32,
) -> String {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db() else {
            ws.set_error(-67);
            return String::new();
        };
        let name = if arg1 <= 0 {
            String::new()
        } else {
            db.get_index_name((arg1 - 1) as usize)
        };
        ws.set_error(if name.is_empty() { -68 } else { 0 });
        name
    })
}

#[edk::edk_cmd(
    name = "取索引字段", eg = "GetIndexField", category = 19, state = OS_WL, symbol = "krnln_fnGetIndexField", const_name = FN_GET_INDEX_FIELD,
    explain = "返回当前数据库中指定索引内所有被索引字段的名称数组。如果指定位置处不存在索引，将返回空数组"
)]
pub fn fn_get_index_field(
    #[arg(name = "索引位置", explain = "参数值指定索引在当前数据库内所有被打开索引中的位置，从 1 开始")] arg1: i32,
) -> Vec<String> {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db() else {
            ws.set_error(-67);
            return Vec::new();
        };
        let fields = if arg1 <= 0 {
            Vec::new()
        } else {
            db.get_index_fields((arg1 - 1) as usize)
        };
        ws.set_error(0);
        fields
    })
}

#[edk::edk_cmd(
    name = "置加锁重试时间", eg = "SetLockTimeout", category = 19, state = OS_WL, symbol = "krnln_fnSetLockTimeout", const_name = FN_SET_LOCK_TIMEOUT,
    explain = "本命令设置对数据库进行加锁时，如果该位置已经被其他用户锁住或者正在被其他用户访问，系统反复重试加锁的时间。当你的数据库可能被多用户同时访问时，必须在程序首使用本命令设置一个合适的时间值。一般情况下，可以设置为 60 秒，或者根据所处网络的传输和通畅速度来具体设置"
)]
pub fn fn_set_lock_timeout(
    #[arg(name = "加锁重试时间", explain = "参数值可以为以下值之一：\r\n1、 大于 0 的值。用于指定具体的重试间隔时间，单位为秒；\r\n2、 0 。不重试，第一次加锁失败后立即返回错误（系统初始值）；\r\n3、 -1。一直重试，直到加锁成功。\r\n如果本参数被省略，默认值为 0 ")] arg1: Option<i32>,
) {
    edb::with_workspace(|ws| {
        let sec = arg1.unwrap_or(0);
        let ms = if sec < 0 {
            -1
        } else {
            sec.saturating_mul(1000)
        };
        ws.set_lock_timeout_ms(ms);
    });
}

#[edk::edk_cmd(
    name = "锁住数据库", eg = "LockDBF", category = 19, state = OS_WL, symbol = "krnln_fnLockDBF", const_name = FN_LOCK_DBF,
    explain = "本命令执行后独占锁住整个当前数据库，拒绝其它用户的任何访问。成功返回真，失败返回假"
)]
pub fn fn_lock_dbf() -> bool { edb::lock_current([edb::LockTarget::Database]) }

#[edk::edk_cmd(
    name = "解锁数据库", eg = "UnlockDBF", category = 19, state = OS_WL, symbol = "krnln_fnUnlockDBF", const_name = FN_UNLOCK_DBF,
    explain = "本命令解除“锁住数据库”命令对当前数据库加的锁。成功返回真，失败返回假"
)]
pub fn fn_unlock_dbf() -> bool {
    edb::with_workspace(|ws| {
        let err = ws.cur_db_mut().map(|db| db.unlock(edb::LockTarget::Database)).unwrap_or(-67);
        ws.set_error(err);
        err == 0
    })
}

#[edk::edk_cmd(
    name = "锁住增删", eg = "LockCount", category = 19, state = OS_WL, symbol = "krnln_fnLockCount", const_name = FN_LOCK_COUNT,
    explain = "本命令执行后独占锁住对当前数据库的增删操作，其它用户可以读写已存在的任何记录，但是不能对数据库记录进行增删。也就是说：不能执行改变数据库记录数目的任何操作。注意：由于“删除”命令仅在记录上加上删除标志，并不实际删除记录，所以不在被加锁的范围内。成功返回真，失败返回假"
)]
pub fn fn_lock_count() -> bool { edb::lock_current([edb::LockTarget::RecordCount]) }

#[edk::edk_cmd(
    name = "解增删锁", eg = "UnlockCount", category = 19, state = OS_WL, symbol = "krnln_fnUnlockCount", const_name = FN_UNLOCK_COUNT,
    explain = "本命令解除“锁住增删”命令对当前数据库加的锁。成功返回真，失败返回假"
)]
pub fn fn_unlock_count() -> bool {
    edb::with_workspace(|ws| {
        let err = ws.cur_db_mut().map(|db| db.unlock(edb::LockTarget::RecordCount)).unwrap_or(-67);
        ws.set_error(err);
        err == 0
    })
}

#[edk::edk_cmd(
    name = "锁住记录", eg = "LockRec", category = 19, state = OS_WL, symbol = "krnln_fnLockRec", const_name = FN_LOCK_REC,
    explain = "本命令执行后可以锁住指定的一个或多个记录。成功返回真，失败返回假"
)]
pub fn fn_lock_rec(
    #[arg(name = "记录号", explain = "参数值指定的记录号从 1 开始")] arg1: edk::Variadic<'_, i32>,
) -> bool {
    edb::lock_current(arg1.iter().map(edb::LockTarget::Record))
}

#[edk::edk_cmd(
    name = "解锁记录", eg = "UnlockRec", category = 19, state = OS_WL, symbol = "krnln_fnUnlockRec", const_name = FN_UNLOCK_REC,
    explain = "本命令解除“锁住记录”命令对记录所加的锁。成功返回真，失败返回假"
)]
pub fn fn_unlock_rec(
    #[arg(name = "记录号", explain = "参数值指定的记录号从 1 开始")] arg1: edk::Variadic<'_, i32>,
) -> bool {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return false;
        };
        for rec_1based in arg1.iter() {
            let err = db.unlock(edb::LockTarget::Record(rec_1based));
            if err != 0 {
                ws.set_error(err);
                return false;
            }
        }
        ws.set_error(0);
        true
    })
}

#[edk::edk_cmd(
    name = "全部解锁", eg = "UnlockAll", category = 19, state = OS_WL, symbol = "krnln_fnUnlockAll", const_name = FN_UNLOCK_ALL,
    explain = "本命令解除由“锁住数据库”、“锁住增删”、“锁住记录”等命令对当前数据库加上的所有锁。成功返回真，失败返回假"
)]
pub fn fn_unlock_all() -> bool {
    edb::with_workspace(|ws| {
        let err = ws.cur_db_mut().map(|db| db.unlock_all()).unwrap_or(-67);
        ws.set_error(err);
        err == 0
    })
}

edk::edk_raw_cmd! {
    const_name: FN_AVG, entry_name: fn_avg, name: "取平均值", eg: "avg",
    explain: "本命令根据当前数据库计算并返回某数值型表达式的平均值，命令执行后当前记录指针保持不变",
    category: 19, state: OS_WL, ret: SDT_DOUBLE, symbol: "krnln_fnAvg",
    args: [
        edk::edk_arg!("计算表达式", SDT_STATEMENT, ArgState::NONE, "本参数所指定的表达式内必须使用了当前数据库的字段"),
        edk::edk_arg!("记录条件", SDT_STATEMENT, ArgState::OPTIONAL, "如果本参数被省略，默认为当前数据库中的所有记录，否则将仅限于满足此条件的记录"),
    ],
    body: |ret, args| { edb::run_aggregate(edb::AggMode::Avg, ret, args); },
}

edk::edk_raw_cmd! {
    const_name: FN_SUM, entry_name: fn_sum, name: "求和", eg: "sum",
    explain: "本命令根据当前数据库计算并返回某数值型表达式的和，命令执行后当前记录指针保持不变",
    category: 19, state: OS_WL, ret: SDT_DOUBLE, symbol: "krnln_fnSum",
    args: [
        edk::edk_arg!("计算表达式", SDT_STATEMENT, ArgState::NONE, "本参数所指定的表达式内必须使用了当前数据库的字段"),
        edk::edk_arg!("记录条件", SDT_STATEMENT, ArgState::OPTIONAL, "如果本参数被省略，默认为当前数据库中的所有记录，否则将仅限于满足此条件的记录"),
    ],
    body: |ret, args| { edb::run_aggregate(edb::AggMode::Sum, ret, args); },
}

edk::edk_raw_cmd! {
    const_name: FN_MAX, entry_name: fn_max, name: "取最大值", eg: "max",
    explain: "本命令根据当前数据库计算并返回某数值型表达式的最大值，当前记录指针被移动到具有最大值的记录",
    category: 19, state: OS_WL, ret: SDT_DOUBLE, symbol: "krnln_fnMax",
    args: [
        edk::edk_arg!("计算表达式", SDT_STATEMENT, ArgState::NONE, "本参数所指定的表达式内必须使用了当前数据库的字段"),
        edk::edk_arg!("记录条件", SDT_STATEMENT, ArgState::OPTIONAL, "如果本参数被省略，默认为当前数据库中的所有记录，否则将仅限于满足此条件的记录"),
    ],
    body: |ret, args| { edb::run_aggregate(edb::AggMode::Max, ret, args); },
}

edk::edk_raw_cmd! {
    const_name: FN_MIN, entry_name: fn_min, name: "取最小值", eg: "min",
    explain: "本命令根据当前数据库计算并返回某数值型表达式的最小值，当前记录指针被移动到具有最小值的记录",
    category: 19, state: OS_WL, ret: SDT_DOUBLE, symbol: "krnln_fnMin",
    args: [
        edk::edk_arg!("计算表达式", SDT_STATEMENT, ArgState::NONE, "本参数所指定的表达式内必须使用了当前数据库的字段"),
        edk::edk_arg!("记录条件", SDT_STATEMENT, ArgState::OPTIONAL, "如果本参数被省略，默认为当前数据库中的所有记录，否则将仅限于满足此条件的记录"),
    ],
    body: |ret, args| { edb::run_aggregate(edb::AggMode::Min, ret, args); },
}

edk::edk_raw_cmd! {
    const_name: FN_MAX_TIME, entry_name: fn_max_time, name: "取最大时间", eg: "MaxTime",
    explain: "本命令根据当前数据库计算并返回某日期时间型表达式的最大值，当前记录指针被移动到具有最大值的记录",
    category: 19, state: OS_WL, ret: SDT_DATE_TIME, symbol: "krnln_fnMaxTime",
    args: [
        edk::edk_arg!("计算表达式", SDT_STATEMENT, ArgState::NONE, "本参数所指定的表达式内必须使用了当前数据库的字段"),
        edk::edk_arg!("记录条件", SDT_STATEMENT, ArgState::OPTIONAL, "如果本参数被省略，默认为当前数据库中的所有记录，否则将仅限于满足此条件的记录"),
    ],
    body: |ret, args| { edb::run_aggregate(edb::AggMode::MaxTime, ret, args); },
}

edk::edk_raw_cmd! {
    const_name: FN_MIN_TIME, entry_name: fn_min_time, name: "取最小时间", eg: "MinTime",
    explain: "本命令根据当前数据库计算并返回某日期时间型表达式的最小值，当前记录指针被移动到具有最小值的记录",
    category: 19, state: OS_WL, ret: SDT_DATE_TIME, symbol: "krnln_fnMinTime",
    args: [
        edk::edk_arg!("计算表达式", SDT_STATEMENT, ArgState::NONE, "本参数所指定的表达式内必须使用了当前数据库的字段"),
        edk::edk_arg!("记录条件", SDT_STATEMENT, ArgState::OPTIONAL, "如果本参数被省略，默认为当前数据库中的所有记录，否则将仅限于满足此条件的记录"),
    ],
    body: |ret, args| { edb::run_aggregate(edb::AggMode::MinTime, ret, args); },
}

edk::edk_raw_cmd! {
    const_name: FN_COUNT, entry_name: fn_count, name: "计算数目", eg: "count",
    explain: "本命令返回当前数据库中指定范围记录的数目。命令执行后当前记录指针保持不变",
    category: 19, state: OS_WL, ret: SDT_INT, symbol: "krnln_fnCount",
    args: [edk::edk_arg!("记录条件", SDT_STATEMENT, ArgState::OPTIONAL, "如果本参数被省略，默认为当前数据库中的所有记录，否则将仅限于满足此条件的记录")],
    body: |ret, args| { edb::run_count(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: FN_COPY_STRUCT_TO, entry_name: fn_copy_struct_to, name: "复制结构", eg: "CopyStructTo",
    explain: "复制当前数据库的结构到另外一个数据库。命令执行后当前记录指针保持不变。成功返回真，失败返回假",
    category: 19, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw()), ret: SDT_BOOL,
    symbol: "krnln_fnCopyStructTo",
    args: [
        edk::edk_arg!("数据库文件名", SDT_TEXT, ArgState::NONE, "本参数指定欲复制到的数据库文件，该数据库必须不存在或者尚未被打开。如果已经存在，将会被覆盖"),
        edk::edk_arg!("字段范围", SDT_TEXT, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_ALL_TYPE.raw()), "本参数的各参数值顺序指定所有欲复制字段的名称。如果被省略，默认为所有字段"),
    ],
    body: |ret, args| { edb::run_copy_struct_to(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: FN_COPY_TO, entry_name: fn_copy_to, name: "复制记录", eg: "CopyTo",
    explain: "复制当前数据库的记录到另外一个数据库。命令执行后当前记录指针保持不变。成功返回真，失败返回假",
    category: 19, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw()), ret: SDT_BOOL,
    symbol: "krnln_fnCopyTo",
    args: [
        edk::edk_arg!("数据库文件名", SDT_TEXT, ArgState::NONE, "本参数指定欲复制到的数据库文件，该数据库必须不存在或者尚未被打开。如果已经存在，将会被覆盖"),
        edk::edk_arg!("记录条件", SDT_STATEMENT, ArgState::OPTIONAL, "如果本参数被省略，默认为当前数据库中的所有记录，否则将仅限于满足此条件的记录"),
        edk::edk_arg!("字段范围", SDT_TEXT, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_ALL_TYPE.raw()), "本参数的各参数值顺序指定所有欲复制字段的名称。如果被省略，默认为所有字段"),
    ],
    body: |ret, args| { edb::run_copy_to(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: FN_CALC_SORT, entry_name: fn_calc_sort, name: "计算排序", eg: "csort",
    explain: "根据指定数值表达式的计算值排序复制当前数据库的记录到另外一个数据库。命令执行后当前记录指针保持不变。成功返回真，失败返回假",
    category: 19, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw()), ret: SDT_BOOL,
    symbol: "krnln_fnCalcSort",
    args: [
        edk::edk_arg!("数据库文件名", SDT_TEXT, ArgState::NONE, "本参数指定欲复制到的数据库文件，该数据库必须不存在或者尚未被打开。如果已经存在，将会被覆盖"),
        edk::edk_arg!("排序表达式", SDT_STATEMENT, ArgState::NONE, "本参数所指定的表达式内必须使用了当前数据库的字段，表达式所返回数据的类型必须为数值型"),
        edk::edk_arg!("排序方向", SDT_BOOL, ArgState::OPTIONAL, "本参数的值如果为真或者被省略，将按照从小到大的顺序排序，否则为从大到小"),
        edk::edk_arg!("记录条件", SDT_STATEMENT, ArgState::OPTIONAL, "如果本参数被省略，默认为当前数据库中的所有记录，否则将仅限于满足此条件的记录"),
        edk::edk_arg!("字段范围", SDT_TEXT, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_ALL_TYPE.raw()), "本参数的各参数值顺序指定所有欲复制字段的名称。如果被省略，默认为所有字段"),
    ],
    body: |ret, args| { edb::run_calc_sort(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: FN_SORT, entry_name: fn_sort, name: "排序", eg: "sort",
    explain: "根据指定字段排序复制当前数据库的记录到另外一个数据库。命令执行后当前记录指针保持不变。成功返回真，失败返回假",
    category: 19, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw()), ret: SDT_BOOL,
    symbol: "krnln_fnSort",
    args: [
        edk::edk_arg!("数据库文件名", SDT_TEXT, ArgState::NONE, "本参数指定欲复制到的数据库文件，该数据库必须不存在或者尚未被打开。如果已经存在，将会被覆盖"),
        edk::edk_arg!("排序字段", SDT_TEXT, ArgState::RECEIVE_ALL_TYPE, "本参数的数据可以为字段名文本或者字段名文本数组（用作同时指定多个字段）"),
        edk::edk_arg!("排序方向", SDT_BOOL, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_ALL_TYPE.raw()), "本参数的数据可以为一个逻辑值或者逻辑值数组（用作同时为多个字段指定排序方向）。如果逻辑值为真，对应字段将按照从小到大的顺序排序，否则为从大到小。如果本参数被省略，默认为全部按照从小到大的顺序排序"),
        edk::edk_arg!("记录条件", SDT_STATEMENT, ArgState::OPTIONAL, "如果本参数被省略，默认为当前数据库中的所有记录，否则将仅限于满足此条件的记录"),
        edk::edk_arg!("字段范围", SDT_TEXT, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_ALL_TYPE.raw()), "本参数的各参数值顺序指定所有欲复制字段的名称。如果被省略，默认为所有字段"),
    ],
    body: |ret, args| { edb::run_sort(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: FN_TOTAL, entry_name: fn_total, name: "分类计算", eg: "total",
    explain: "对当前数据库进行分类计算，将结果输出到另外一个数据库。注意所有的备注或字节集字段内容将不会被输出到目的数据库中。 命令执行后当前记录指针保持不变。成功返回真，失败返回假",
    category: 19, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw()), ret: SDT_BOOL,
    symbol: "krnln_fnTotal",
    args: [
        edk::edk_arg!("数据库文件名", SDT_TEXT, ArgState::NONE, "本参数指定欲复制到的数据库文件，该数据库必须不存在或者尚未被打开。如果已经存在，将会被覆盖"),
        edk::edk_arg!("分类字段", SDT_TEXT, ArgState::RECEIVE_ALL_TYPE, "本参数的数据可以为字段名文本或者字段名文本数组（用作同时指定多个字段）"),
        edk::edk_arg!("计算方法", SDT_INT, ArgState::OPTIONAL, "参数值可以为以下常量之一： 1、#取平均值； 2、#求和； 3、#取最大值； 4、#取最小值。 如果本参数被省略，默认为“#求和”"),
        edk::edk_arg!("记录条件", SDT_STATEMENT, ArgState::OPTIONAL, "如果本参数被省略，默认为当前数据库中的所有记录，否则将仅限于满足此条件的记录"),
        edk::edk_arg!("字段范围", SDT_TEXT, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_ALL_TYPE.raw()), "本参数的各参数值顺序指定所有欲复制字段的名称。如果被省略，默认为所有字段"),
    ],
    body: |ret, args| { edb::run_total(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: FN_APPEND_FROM, entry_name: fn_append_from, name: "添加", eg: "AppendFrom",
    explain: "将指定数据库中的记录添加到当前数据库。命令执行后当前记录指针保持不变。成功返回真，失败返回假",
    category: 19, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw()), ret: SDT_BOOL,
    symbol: "krnln_fnAppendFrom",
    args: [
        edk::edk_arg!("数据库别名或名称", SDT_TEXT, ArgState::NONE, "本参数指定一个已打开数据库，命令将从该数据库中获取欲添加的记录数据"),
        edk::edk_arg!("记录条件", SDT_STATEMENT, ArgState::OPTIONAL, "如果本参数被省略，默认为添加指定数据库中的所有记录，否则仅添加指定数据库中满足此条件的记录"),
        edk::edk_arg!("字段范围", SDT_TEXT, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_ALL_TYPE.raw()), "本参数的各参数值顺序指定所有欲添加字段的名称。如果被省略，默认添加所有同名字段"),
    ],
    body: |ret, args| { edb::run_append_from(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: FN_APPEND, entry_name: fn_append, name: "加记录", eg: "Append",
    explain: "本命令在当前数据库的尾部添加一条记录，并将当前记录指针移动到该记录处。成功返回真，失败返回假",
    category: 19, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw()), ret: SDT_BOOL,
    symbol: "krnln_fnAppend",
    args: [edk::edk_arg!("记录数据", SDT_ALL, ArgState::OPTIONAL, "本参数的每一个参数值用作为记录中对应位置处的一个字段提供数据。如果某参数值被省略，则对应位置处字段的内容被设置为初始值")],
    body: |ret, args| {
    value::write_bool(ret, false);
        let err = edb::with_workspace(|ws| {
            let Some(db) = ws.cur_db_mut() else {
                ws.set_error(-67);
                return -67;
            };
            let st = db.append_blank();
            if st != 0 {
                ws.set_error(st);
                return st;
            }
            let n = args.len().min(db.field_count());
            for (i, arg) in args.iter().enumerate().take(n) {
                if value::arg_type(arg) == SDT_NULL {
                    continue;
                }
                let st = edb::write_mdata_to_field(db, i, arg);
                if st != 0 {
                    ws.set_error(st);
                    return st;
                }
            }
            ws.set_error(0);
            0
        });
        value::write_bool(ret, err == 0);
    },
}

#[edk::edk_cmd(
    name = "加空记录", eg = "AppendBlank", category = 19, state = OS_WL, symbol = "krnln_fnAppendBlank", const_name = FN_APPEND_BLANK,
    explain = "本命令在当前数据库的尾部添加一条空记录，并将当前记录指针移动到该记录上。成功返回真，失败返回假"
)]
pub fn fn_append_blank() -> bool {
    edb::with_workspace(|ws| {
        let err = ws.cur_db_mut().map(|db| db.append_blank()).unwrap_or(-67);
        ws.set_error(err);
        err == 0
    })
}

edk::edk_raw_cmd! {
    const_name: FN_REPLACE, entry_name: fn_replace, name: "替换", eg: "replace",
    explain: "本命令替换当前数据库中的记录数据，当前记录指针保持不变。成功返回真，失败返回假",
    category: 19, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw()), ret: SDT_BOOL,
    reserved: 33772, symbol: "krnln_fnReplace",
    args: [
        edk::edk_arg!("替换范围", SDT_STATEMENT, ArgState::OPTIONAL, "如果本参数被省略，默认为替换当前记录数据，否则替换所有满足此条件记录的数据。如果欲在所有记录内进行替换，请直接将逻辑值“真”赋予本参数"),
        edk::edk_arg!("字段名称或替换数据", SDT_ALL, ArgState::NONE, "本参数的每一对参数值顺序指定欲被替换字段的名称及其相应的替换值。替换值的数据类型必须与所对应字段的数据类型一致或可互相转换，否则命令会失败"),
    ],
    body: |ret, args| { edb::run_replace(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: FN_MODIFY, entry_name: fn_modify, name: "修改", eg: "modify",
    explain: "本命令一次性修改当前数据库中当前记录内多个字段的内容，当前记录指针保持不变。成功返回真，失败返回假",
    category: 19, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw()), ret: SDT_BOOL,
    symbol: "krnln_fnModify",
    args: [edk::edk_arg!("修改数据", SDT_ALL, ArgState::OPTIONAL, "本参数的每一个参数值用作替换当前记录中对应位置处的一个字段。如果某参数值被省略，则对应位置处字段的内容将保持不变")],
    body: |ret, args| {
    value::write_bool(ret, false);
        let err = edb::with_workspace(|ws| {
            let Some(db) = ws.cur_db_mut() else {
                ws.set_error(-67);
                return -67;
            };
            let n = args.len().min(db.field_count());
            for (i, arg) in args.iter().enumerate().take(n) {
                if value::arg_type(arg) == SDT_NULL {
                    continue;
                }
                let st = edb::write_mdata_to_field(db, i, arg);
                if st != 0 {
                    ws.set_error(st);
                    return st;
                }
            }
            ws.set_error(0);
            0
        });
        value::write_bool(ret, err == 0);
    },
}

edk::edk_raw_cmd! {
    const_name: FN_DELETE, entry_name: fn_delete, name: "删除", eg: "delete",
    explain: "标记删除当前数据库中的当前记录或者指定范围内的记录，当前记录指针位置保持不变。注意：此命令并不实际删除记录，仅仅只加上删除标记，记录依旧存在并可以读写。成功返回真，失败返回假",
    category: 19, state: OS_WL, ret: SDT_BOOL, symbol: "krnln_fnDelete",
    args: [edk::edk_arg!("记录范围", SDT_STATEMENT, ArgState::OPTIONAL, "如果本参数被省略，默认为删除或恢复删除当前记录，否则删除或恢复删除所有满足此条件的记录。如果欲删除或恢复删除全部记录，请直接将逻辑值“真”赋予本参数")],
    body: |ret, args| { edb::run_delete_or_recall(ret, args, true); },
}

#[edk::edk_cmd(
    name = "是否已删除", eg = "IsDeleted", category = 19, state = OS_WL, symbol = "krnln_fnIsDeleted", const_name = FN_IS_DELETED,
    explain = "如果当前数据库的当前记录已经被“删除”命令加上删除标记，返回真，否则返回假"
)]
pub fn fn_is_deleted() -> bool {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return false;
        };
        match db.is_deleted() {
            Ok(del) => {
                ws.set_error(0);
                del
            }
            Err(e) => {
                ws.set_error(e);
                false
            }
        }
    })
}

edk::edk_raw_cmd! {
    const_name: FN_RECALL, entry_name: fn_recall, name: "恢复删除", eg: "recall",
    explain: "去掉当前数据库中当前记录或者指定范围内记录的删除标记，当前记录指针位置保持不变。成功返回真，失败返回假",
    category: 19, state: OS_WL, ret: SDT_BOOL, symbol: "krnln_fnRecall",
    args: [edk::edk_arg!("记录范围", SDT_STATEMENT, ArgState::OPTIONAL, "如果本参数被省略，默认为删除或恢复删除当前记录，否则删除或恢复删除所有满足此条件的记录。如果欲删除或恢复删除全部记录，请直接将逻辑值“真”赋予本参数")],
    body: |ret, args| { edb::run_delete_or_recall(ret, args, false); },
}

#[edk::edk_cmd(
    name = "彻底删除", eg = "pack", category = 19, state = OS_WL, symbol = "krnln_fnPack", const_name = FN_PACK,
    explain = "将当前数据库中所有被加上删除标记的记录从数据库中彻底清除，当前记录指针位置将被移动到数据库首记录。记录被彻底删除后将不复存在，并且无法恢复。注意执行本命令将重组数据库记录，因此速度比较慢。成功返回真，失败返回假"
)]
pub fn fn_pack() -> bool {
    edb::with_workspace(|ws| {
        let err = ws.cur_db_mut().map(|db| db.pack()).unwrap_or(-67);
        ws.set_error(err);
        err == 0
    })
}

#[edk::edk_cmd(
    name = "清空", eg = "zap", category = 19, state = OS_WL, symbol = "krnln_fnZap", const_name = FN_ZAP,
    explain = "彻底清除当前数据库中的所有记录。成功返回真，失败返回假"
)]
pub fn fn_zap() -> bool {
    edb::with_workspace(|ws| {
        let err = ws.cur_db_mut().map(|db| db.zap()).unwrap_or(-67);
        ws.set_error(err);
        err == 0
    })
}

edk::edk_raw_cmd! {
    const_name: FN_RD, entry_name: fn_rd, name: "读", eg: "r",
    explain: "返回当前数据库中当前记录处指定字段的数据内容，所返回数据的类型等同于字段的类型。如果指定字段不存在，将产生运行时错误。执行本命令后使用“取错误码”命令可以判断是否读入成功",
    category: 19, state: OS_WL, ret: SDT_ALL, symbol: "krnln_fnRd",
    args: [edk::edk_arg!("字段名称或位置", SDT_ALL, ArgState::NONE, "参数值可以为一个字段名称文本或者一个字段位置数值，字段位置数值从 1 开始")],
    body: |ret, args| {
    value::write_null(ret);
        edb::with_workspace(|ws| {
            let Some(db) = ws.cur_db_mut() else {
                ws.set_error(-67);
                return;
            };
            let Some(arg0) = args.first() else {
                ws.set_error(-61);
                return;
            };
            let Some(fidx) = db.resolve_field(arg0) else {
                ws.set_error(-61);
                return;
            };
            let err = edb::read_field_to_mdata(db, fidx, ret);
            ws.set_error(err);
        });
    },
}

edk::edk_raw_cmd! {
    const_name: FN_WRT, entry_name: fn_wrt, name: "写", eg: "w",
    explain: "将数据写入到当前数据库中当前记录处的指定字段内。成功返回真，失败返回假",
    category: 19, state: OS_WL, ret: SDT_BOOL, symbol: "krnln_fnWrt",
    args: [
        edk::edk_arg!("字段名称或位置", SDT_ALL, ArgState::NONE, "参数值可以为一个字段名称文本或者一个字段位置数值，字段位置数值从 1 开始"),
        edk::edk_arg!("欲写入数据", SDT_ALL, ArgState::OPTIONAL, "本参数数据的类型必须与所对应字段的数据类型一致或可互相转换。如果本参数被省略，则初始化对应字段中的内容，具体为：数值字段被初始化为零，逻辑字段被初始化为假，日期字段被初始化为 1899 年 12 月 30 日，文本及备注字段被初始化为空文本（“”），字节集字段被初始化为空字节集"),
    ],
    body: |ret, args| {
    value::write_bool(ret, false);
        let err = edb::with_workspace(|ws| {
            let Some(db) = ws.cur_db_mut() else {
                ws.set_error(-67);
                return -67;
            };
            let Some(arg0) = args.first() else {
                ws.set_error(-61);
                return -61;
            };
            let Some(fidx) = db.resolve_field(arg0) else {
                ws.set_error(-61);
                return -61;
            };
            let null_val = MDataInf::zeroed();
            let val = args.get(1).unwrap_or(&null_val);
            let st = edb::write_mdata_to_field(db, fidx, val);
            ws.set_error(st);
            st
        });
        value::write_bool(ret, err == 0);
    },
}

edk::edk_raw_cmd! {
    const_name: FN_READ_FIELD, entry_name: fn_read_field, name: "读字段", eg: "ReadField",
    explain: "返回指定数据库中当前记录处指定字段的数据内容，所返回数据的类型等同于字段的类型。如果指定字段不存在，将产生运行时错误。本命令与“读”命令的不同之处为本命令可以从非当前数据库中读取字段。执行本命令后使用“取错误码”命令可以判断是否读入成功",
    category: 19, state: OS_WL, ret: SDT_ALL, symbol: "krnln_fnReadField",
    args: [
        edk::edk_arg!("字段名称或位置", SDT_ALL, ArgState::NONE, "参数值可以为一个字段名称文本或者一个字段位置数值，字段位置数值从 1 开始"),
        edk::edk_arg!("数据库别名或名称", SDT_TEXT, ArgState::OPTIONAL, "参数值指定一个已经被打开的数据库，该数据库内包含所欲读取的字段。如果被省略，默认为当前数据库"),
    ],
    body: |ret, args| {
    value::write_null(ret);
        let db_name = value::arg_text(args, 1);
        edb::with_workspace(|ws| {
            let db = if !db_name.is_empty() {
                ws.find_db_mut(db_name)
            } else {
                ws.cur_db_mut()
            };
            let Some(db) = db else {
                ws.set_error(if !db_name.is_empty() { -66 } else { -67 });
                return;
            };
            let Some(arg0) = args.first() else {
                ws.set_error(-61);
                return;
            };
            let Some(fidx) = db.resolve_field(arg0) else {
                ws.set_error(-61);
                return;
            };
            let err = edb::read_field_to_mdata(db, fidx, ret);
            ws.set_error(err);
        });
    },
}

edk::edk_raw_cmd! {
    const_name: FN_WRITE_FIELD, entry_name: fn_write_field, name: "写字段", eg: "WriteField",
    explain: "将数据写入到指定数据库中当前记录处的指定字段内。成功返回真，失败返回假。本命令与“写”命令的不同之处为本命令可以写入非当前数据库中的字段",
    category: 19, state: OS_WL, ret: SDT_BOOL, symbol: "krnln_fnWriteField",
    args: [
        edk::edk_arg!("字段名称或位置", SDT_ALL, ArgState::NONE, "参数值可以为一个字段名称文本或者一个字段位置数值，字段位置数值从 1 开始"),
        edk::edk_arg!("数据库别名或名称", SDT_TEXT, ArgState::OPTIONAL, "参数值指定一个已经被打开的数据库，该数据库内包含所欲写入的字段。如果被省略，默认为当前数据库"),
        edk::edk_arg!("欲写入数据", SDT_ALL, ArgState::OPTIONAL, "本参数数据的类型必须与所对应字段的数据类型一致或可互相转换。如果本参数被省略，则初始化对应字段中的内容，具体为：数值字段被初始化为零，逻辑字段被初始化为假，日期字段被初始化为 1899 年 12 月 30 日，文本及备注字段被初始化为空文本（“”），字节集字段被初始化为空字节集"),
    ],
    body: |ret, args| {
    value::write_bool(ret, false);
        let db_name = value::arg_text(args, 1);
        let err = edb::with_workspace(|ws| {
            let db = if !db_name.is_empty() {
                ws.find_db_mut(db_name)
            } else {
                ws.cur_db_mut()
            };
            let Some(db) = db else {
                let e = if !db_name.is_empty() { -66 } else { -67 };
                ws.set_error(e);
                return e;
            };
            let Some(arg0) = args.first() else {
                ws.set_error(-61);
                return -61;
            };
            let Some(fidx) = db.resolve_field(arg0) else {
                ws.set_error(-61);
                return -61;
            };
            let null_val = MDataInf::zeroed();
            let val = args.get(2).unwrap_or(&null_val);
            let st = edb::write_mdata_to_field(db, fidx, val);
            ws.set_error(st);
            st
        });
        value::write_bool(ret, err == 0);
    },
}

edk::edk_raw_cmd! {
    const_name: FN_APPEND_BIN, entry_name: fn_append_bin, name: "附加字节集", eg: "AppendBin",
    explain: "将字节集数据添加到当前记录处指定字节集型字段的尾部。成功返回真，失败返回假",
    category: 19, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw()), ret: SDT_BOOL,
    symbol: "krnln_fnAppendBin",
    args: [
        edk::edk_arg!("字段名称或位置", SDT_ALL, ArgState::NONE, "参数值可以为一个字段名称文本或者一个字段位置数值，字段位置数值从 1 开始"),
        edk::edk_arg!("欲添加的字节集数据", SDT_BIN),
    ],
    body: |ret, args| {
    value::write_bool(ret, false);
        let err = edb::with_workspace(|ws| {
            let Some(db) = ws.cur_db_mut() else {
                ws.set_error(-67);
                return -67;
            };
            let Some(arg0) = args.first() else {
                ws.set_error(-61);
                return -61;
            };
            let Some(fidx) = db.resolve_field(arg0) else {
                ws.set_error(-61);
                return -61;
            };
            for chunk in args.iter().skip(1) {
                let bytes = unsafe { value::read_bytes(chunk) };
                let st = db.append_memo_or_bin(fidx, bytes, false);
                if st != 0 {
                    ws.set_error(st);
                    return st;
                }
            }
            ws.set_error(0);
            0
        });
        value::write_bool(ret, err == 0);
    },
}

edk::edk_raw_cmd! {
    const_name: FN_APPEND_MEMO, entry_name: fn_append_memo, name: "附加备注", eg: "AppendMemo",
    explain: "将文本数据添加到当前记录处指定备注型字段的尾部。成功返回真，失败返回假",
    category: 19, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw()), ret: SDT_BOOL,
    symbol: "krnln_fnAppendMemo",
    args: [
        edk::edk_arg!("字段名称或位置", SDT_ALL, ArgState::NONE, "参数值可以为一个字段名称文本或者一个字段位置数值，字段位置数值从 1 开始"),
        edk::edk_arg!("欲添加的文本数据", SDT_TEXT),
    ],
    body: |ret, args| {
    value::write_bool(ret, false);
        let err = edb::with_workspace(|ws| {
            let Some(db) = ws.cur_db_mut() else {
                ws.set_error(-67);
                return -67;
            };
            let Some(arg0) = args.first() else {
                ws.set_error(-61);
                return -61;
            };
            let Some(fidx) = db.resolve_field(arg0) else {
                ws.set_error(-61);
                return -61;
            };
            for chunk in args.iter().skip(1) {
                let text = unsafe { value::read_text(chunk) };
                let st = db.append_memo_or_bin(fidx, text.as_bytes(), true);
                if st != 0 {
                    ws.set_error(st);
                    return st;
                }
            }
            ws.set_error(0);
            0
        });
        value::write_bool(ret, err == 0);
    },
}

edk::edk_raw_cmd! {
    const_name: FN_SEEK, entry_name: fn_seek, name: "索引查找", eg: "seek",
    explain: "本命令在当前数据库中使用其当前索引来快速寻找某一记录，寻找从当前记录位置（包括当前记录）处开始。注意为命令所提供的欲搜寻值参数的数目必须与被索引字段的数目一致。如成功找到返回真，并且将当前记录指针移至所找到的记录。如出错或未找到则返回假，当前记录指针位置保持不变",
    category: 19, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw()), ret: SDT_BOOL,
    symbol: "krnln_fnSeek",
    args: [edk::edk_arg!("欲搜寻值", SDT_ALL, ArgState::NONE, "本参数数据的类型必须与索引字段表中对应位置处字段的类型一致")],
    body: |ret, args| {
    value::write_bool(ret, false);
        let err = edb::with_workspace(|ws| {
            let Some(db) = ws.cur_db_mut() else {
                ws.set_error(-67);
                return -67;
            };
            let Some(desc) = db.cur_index_desc().cloned() else {
                ws.set_error(-69);
                return -69;
            };
            if args.len() != desc.field_count as usize {
                ws.set_error(-73);
                return -73;
            }
            let mut kbuf = Vec::with_capacity(desc.key_bytes as usize);
            for (i, arg) in args.iter().enumerate() {
                let Some(fi) = db.get_field(desc.field_indexes[i] as usize) else {
                    ws.set_error(-73);
                    return -73;
                };
                if !edb::encode_key_arg(fi, arg, &mut kbuf) {
                    ws.set_error(-73);
                    return -73;
                }
            }
            let st = db.seek_current_index(&kbuf);
            ws.set_error(st);
            st
        });
        value::write_bool(ret, err == 0);
    },
}

edk::edk_raw_cmd! {
    const_name: FN_LOCATE, entry_name: fn_locate, name: "查找", eg: "locate",
    explain: "本命令从当前数据库中当前记录位置处（包括当前记录）开始寻找符合给定条件的记录。如成功找到返回真，并且将当前记录指针移至所找到的记录。如出错或未找到则返回假，当前记录指针位置保持不变",
    category: 19, state: OS_WL, ret: SDT_BOOL, symbol: "krnln_fnLocate",
    args: [edk::edk_arg!("查找条件", SDT_STATEMENT, ArgState::NONE, "参数值指定欲查找记录应该满足的条件")],
    body: |ret, args| { edb::run_locate(ret, args); },
}

#[edk::edk_cmd(
    name = "到首记录", eg = "GoTop", category = 19, state = OS_WL, symbol = "krnln_fnGoTop", const_name = FN_GO_TOP,
    explain = "将当前数据库中当前记录指针移动到数据库的第一条记录上"
)]
pub fn fn_go_top() {
    edb::with_workspace(|ws| {
        if let Some(db) = ws.cur_db_mut() {
            db.go_top();
            ws.set_error(0);
        } else {
            ws.set_error(-67);
        }
    });
}

#[edk::edk_cmd(
    name = "到尾记录", eg = "GoBottom", category = 19, state = OS_WL, symbol = "krnln_fnGoBottom", const_name = FN_GO_BOTTOM,
    explain = "将当前数据库中当前记录指针移动到数据库的最后一条记录上。成功返回真，失败返回假"
)]
pub fn fn_go_bottom() -> bool {
    edb::with_workspace(|ws| {
        let err = ws.cur_db_mut().map(|db| db.go_bottom()).unwrap_or(-67);
        ws.set_error(err);
        err == 0
    })
}

#[edk::edk_cmd(
    name = "跳过", eg = "skip", category = 19, state = OS_WL, symbol = "krnln_fnSkip", const_name = FN_SKIP,
    explain = "将当前数据库中当前记录指针向前或者向后移动数条记录。成功返回真，失败返回假"
)]
pub fn fn_skip(
    #[arg(name = "欲跳过的记录数", explain = "参数值如果为负数，则向前移动，否则向后移动。如果本参数被省略，默认值为 1 ，即向后移动一条记录")] arg1: Option<i32>,
) -> bool {
    edb::with_workspace(|ws| {
        let delta = arg1.unwrap_or(1);
        let err = ws.cur_db_mut().map(|db| db.skip(delta)).unwrap_or(-67);
        ws.set_error(err);
        err == 0
    })
}

#[edk::edk_cmd(
    name = "取记录号", eg = "RecNO", category = 19, state = OS_WL, symbol = "krnln_fnRecNO", const_name = FN_REC_NO,
    explain = "返回当前数据库中当前记录指针所指向记录的记录号。如果当前记录指针在首记录前，返回 0 ；如果在尾记录后，返回值为记录总数加一"
)]
pub fn fn_rec_no() -> i32 {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return 0;
        };
        let cnt = db.record_count();
        let cur = db.current_record();
        ws.set_error(0);
        if cnt == 0 || cur < 0 {
            0
        } else if cur >= cnt {
            cnt + 1
        } else {
            cur + 1
        }
    })
}

#[edk::edk_cmd(
    name = "跳到", eg = "goto", category = 19, state = OS_WL, symbol = "krnln_fnGoto", const_name = FN_GOTO,
    explain = "改变当前数据库中的当前记录指针到指定的记录号。如果所欲跳到记录超出了数据库的首尾边界，将自动停留在对应边界记录处。成功返回真，失败返回假"
)]
pub fn fn_goto(
    #[arg(name = "欲跳到的记录号", explain = "参数值所指定的记录号从 1 开始，即首记录的记录号为 1 ，依此类推")] arg1: i32,
) -> bool {
    edb::with_workspace(|ws| {
        let err = ws
            .cur_db_mut()
            .map(|db| db.goto_rec(arg1 - 1))
            .unwrap_or(-67);
        ws.set_error(err);
        err == 0
    })
}

#[edk::edk_cmd(
    name = "取标签", eg = "GetBookmark", category = 19, state = OS_WL, symbol = "krnln_fnGetBookmark", const_name = FN_GET_BOOKMARK,
    explain = "在数据库的存在期间，同一数据库内任何时候任何一条记录（包括已经被实际删除的记录）都有一个唯一的非 0 正整数标签值，使用本命令可以取回当前数据库当前记录的这一标签值。此标签值可以用来在记录间跳转或者在多用户环境中查看记录是否已经被其它用户实际删除。如果命令执行失败，将返回 0 "
)]
pub fn fn_get_bookmark() -> i32 {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return 0;
        };
        match db.read_bookmark() {
            Ok(bm) => {
                ws.set_error(0);
                bm
            }
            Err(e) => {
                ws.set_error(e);
                0
            }
        }
    })
}

#[edk::edk_cmd(
    name = "记录是否存在", eg = "IsRecExist", category = 19, state = OS_WL, symbol = "krnln_fnIsRecExist", const_name = FN_IS_REC_EXIST,
    explain = "如果当前数据库中存在具有指定标签值的记录，命令返回真，否则返回假。本命令可以用作在多用户环境中检查某记录是否被其它用户实际删除"
)]
pub fn fn_is_rec_exist(
    #[arg(name = "记录的标签值")] arg1: i32,
) -> bool {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return false;
        };
        let found = db.find_bookmark(arg1).is_some();
        ws.set_error(0);
        found
    })
}

#[edk::edk_cmd(
    name = "标签跳转", eg = "GotoBookmark", category = 19, state = OS_WL, symbol = "krnln_fnGotoBookmark", const_name = FN_GOTO_BOOKMARK,
    explain = "使用本命令可以改变当前数据库中的当前记录指针到具有指定标签的记录。如成功找到返回真，并且将当前记录指针移至该记录。如出错或未找到则返回假，当前记录指针位置保持不变"
)]
pub fn fn_goto_bookmark(
    #[arg(name = "记录的标签值")] arg1: i32,
) -> bool {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return false;
        };
        if let Some(rec) = db.find_bookmark(arg1) {
            db.set_current_record(rec);
            ws.set_error(0);
            true
        } else {
            ws.set_error(-70);
            false
        }
    })
}

#[edk::edk_cmd(
    name = "首记录前", eg = "bof", category = 19, state = OS_WL, symbol = "krnln_fnBof", const_name = FN_BOF,
    explain = "如果当前数据库的当前记录指针已在首记录的前面，返回真，否则返回假"
)]
pub fn fn_bof() -> bool {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return true;
        };
        let v = db.is_bof();
        ws.set_error(0);
        v
    })
}

#[edk::edk_cmd(
    name = "尾记录后", eg = "eof", category = 19, state = OS_WL, symbol = "krnln_fnEof", const_name = FN_EOF,
    explain = "如果当前数据库的当前记录指针已在尾记录的后面，返回真，否则返回假"
)]
pub fn fn_eof() -> bool {
    edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db_mut() else {
            ws.set_error(-67);
            return true;
        };
        let v = db.is_eof();
        ws.set_error(0);
        v
    })
}

#[edk::edk_cmd(
    name = "写出缓存", eg = "flush", category = 19, state = OS_WL, symbol = "krnln_fnFlush", const_name = FN_FLUSH,
    explain = "为了加快对数据库数据的存取速度，对数据库所进行的写操作将首先被保存在写缓存区内，等候一段时间后才会被自动写入到数据库文件中。使用本命令可以将当前数据库停留在写缓存区内的数据立即写入数据库磁盘文件中，以确保对当前数据库进行的所有写操作都真实地反映到了数据库文件中。一般情况下无需使用本命令"
)]
pub fn fn_flush() {
    edb::with_workspace(|ws| {
        ws.set_error(0);
        if let Some(db) = ws.cur_db_mut() {
            db.flush();
        }
    });
}

#[edk::edk_cmd(
    name = "写出所有缓存", eg = "FlushAll", category = 19, state = OS_WL, symbol = "krnln_fnFlushAll", const_name = FN_FLUSH_ALL,
    explain = "将所有数据库停留在写缓存区内的数据都立即写入到对应的数据库磁盘文件中。一般情况下无需使用本命令"
)]
pub fn fn_flush_all() {
    edb::with_workspace(|ws| {
        ws.set_error(0);
        ws.flush_all();
    });
}

#[edk::edk_cmd(
    name = "是否已加密", eg = "IsEncrypted", category = 19, state = OS_WL, symbol = "krnln_fnIsEncrypted", const_name = FN_IS_ENCRYPTED,
    explain = "如果需要提供密码才能访问指定的数据库文件（即已经被加密），返回真，否则返回假"
)]
pub fn fn_is_encrypted(
    #[arg(name = "数据库文件名")] arg1: &str,
) -> bool {
    edb::with_workspace(|ws| ws.is_file_encrypted(arg1))
}

#[edk::edk_cmd(
    name = "置数据库密码", eg = "SetPassword", category = 19, state = OS_WL, symbol = "krnln_fnSetPassword", const_name = FN_SET_PASSWORD,
    explain = "本命令用作设置或修改当前数据库的访问密码，注意数据库文件必须可写。成功返回真，失败返回假"
)]
pub fn fn_set_password(
    #[arg(name = "新密码文本", explain = "建议密码长度最少为6个字符以上，并且最好混合使用汉字、字母、数字、符号，以保证密码本身的安全性。注意不能为“?”（即单个问号），此密码文本被保留用作其他用途。如果为空文本，表示无密码。如果本参数被省略，则默认为空文本")] arg1: Option<&str>,
) -> bool {
    edb::with_workspace(|ws| {
        let pwd = arg1.unwrap_or("");
        let err = ws.cur_db_mut().map(|db| db.set_password(pwd)).unwrap_or(-67);
        ws.set_error(err);
        err == 0
    })
}

#[edk::edk_cmd(
    name = "复制密码", eg = "CopyPassword", category = 19, state = OS_WL, symbol = "krnln_fnCopyPassword", const_name = FN_COPY_PASSWORD,
    explain = "本命令可以将当前数据库的访问密码设置为等同于其他已打开数据库，注意数据库文件必须可写。成功返回真，失败返回假"
)]
pub fn fn_copy_password(
    #[arg(name = "数据库别名或名称", explain = "参数值指定一个已经被打开的数据库")] arg1: &str,
) -> bool {
    edb::with_workspace(|ws| {
        let err = ws.copy_password_from_name(arg1);
        ws.set_error(err);
        err == 0
    })
}
