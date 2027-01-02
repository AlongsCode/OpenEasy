//! JSON, ErrorInfo, Timer, and compiler-intrinsic branch EDK command descriptors.
//!
//! Implementations live in `src/commands/ert_types/`.

use crate::types::json::{ANY_OPT_STATE, JSON_CMD_OS};
use crate::types::timer_obj::TIMER_CMD_OS;
use crate::types::type_ids::{OWNER_ERROR_INFO, OWNER_JSON, OWNER_TIMER_OBJ};
use edk::abi::*;
use super::ert_types_impl::{error_timer, json_access, json_object};
use super::OS_WL;

const VAR_ALL_STATE: ArgState = ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::RECEIVE_VAR.raw());

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_CTOR, entry_name: class_json_ctor, name: "构造", eg: "Json_ctor",
    explain: "初始化空 JSON 对象", owner_type: OWNER_JSON,
    state: CommandState(JSON_CMD_OS.raw() | CommandState::HIDDEN.raw() | CommandState::OBJECT_CONSTRUCT.raw()),
    ret: SDT_NULL, symbol: "krnln_fnJsonCtor", args: [], fn: json_object::ctor,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_COPY, entry_name: class_json_copy, name: "复制", eg: "Json_copy",
    explain: "写时复制 (COW) 拷贝 JSON 对象", owner_type: OWNER_JSON,
    state: CommandState(JSON_CMD_OS.raw() | CommandState::HIDDEN.raw() | CommandState::OBJECT_COPY.raw()),
    ret: SDT_NULL, symbol: "krnln_fnJsonCopy",
    args: [edk::edk_arg!("源对象", JSON_DATA_TYPE, ArgState::NONE, "被复制的源 JSON 对象")],
    fn: json_object::copy,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_DTOR, entry_name: class_json_dtor, name: "析构", eg: "Json_dtor",
    explain: "释放 JSON 对象引用", owner_type: OWNER_JSON,
    state: CommandState(JSON_CMD_OS.raw() | CommandState::HIDDEN.raw() | CommandState::OBJECT_FREE.raw()),
    ret: SDT_NULL, symbol: "krnln_fnJsonDtor", args: [], fn: json_object::dtor,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_PARSE, entry_name: class_json_parse, name: "解析", eg: "Parse",
    explain: "解析 RFC 8259 UTF-8 JSON 文本，成功返回真，失败返回假（可用 取最后错误 查看详情）",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_BOOL, symbol: "krnln_fnJsonParse",
    args: [edk::edk_arg!("JSON文本", SDT_TEXT, ArgState::NONE, "符合 RFC 8259 标准的 UTF-8 JSON 文本")],
    fn: json_object::parse_text,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_PARSE_BIN, entry_name: class_json_parse_bin, name: "解析字节集", eg: "ParseBin",
    explain: "直接解析 UTF-8 JSON 字节集，成功返回真，失败返回假",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_BOOL, symbol: "krnln_fnJsonParseBin",
    args: [edk::edk_arg!("JSON字节集", SDT_BIN, ArgState::NONE, "UTF-8 编码的 JSON 字节集（可直接传入网络收包数据）")],
    fn: json_object::parse_bin,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_TO_TEXT, entry_name: class_json_to_text, name: "到文本", eg: "ToText",
    explain: "序列化为标准 UTF-8 JSON 文本，可指定缩进空格数美化输出",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_TEXT, symbol: "krnln_fnJsonToText",
    args: [edk::edk_arg!("缩进空格数", SDT_INT, ArgState::DEFAULT_VALUE_EMPTY, "大于 0 时输出格式化缩进文本（如 2 或 4），省略或 <=0 输出紧凑格式")],
    fn: json_object::to_text,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_TO_BIN, entry_name: class_json_to_bin, name: "到字节集", eg: "ToBin",
    explain: "序列化为 UTF-8 JSON 字节集，便于直接用于网络发送",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_BIN, symbol: "krnln_fnJsonToBin",
    args: [edk::edk_arg!("缩进空格数", SDT_INT, ArgState::DEFAULT_VALUE_EMPTY, "大于 0 时输出格式化缩进文本（如 2 或 4），省略或 <=0 输出紧凑格式")],
    fn: json_object::to_bin,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_CLEAR, entry_name: class_json_clear, name: "清空", eg: "Clear",
    explain: "释放内容并重置为空值 (null)", owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_NULL,
    symbol: "krnln_fnJsonClear", args: [], fn: json_object::clear,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_GET_TYPE, entry_name: class_json_get_type, name: "取类型", eg: "GetType",
    explain: "取当前节点类型：0=空 1=逻辑 2=整数 3=正整数 4=小数 5=文本 6=字节集 7=数组 8=对象",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_INT, symbol: "krnln_fnJsonGetType",
    args: [], fn: json_object::get_type,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_GET_COUNT, entry_name: class_json_get_count, name: "取成员数", eg: "GetCount",
    explain: "对象返回键值对数量，数组返回成员数量，其余类型返回 0",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_INT, symbol: "krnln_fnJsonGetCount",
    args: [], fn: json_object::get_count,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_IS_EMPTY, entry_name: class_json_is_empty, name: "是否为空", eg: "IsEmpty",
    explain: "节点为空值 (null) 或空对象/空数组时返回真",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_BOOL, symbol: "krnln_fnJsonIsEmpty",
    args: [], fn: json_object::is_empty,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_SET, entry_name: class_json_set, name: "置", eg: "Set",
    explain: "按字面键名写入任意类型值（若当前为空自动初始化为对象），成功返回真",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_BOOL, symbol: "krnln_fnJsonSet",
    args: [
        edk::edk_arg!("键名", SDT_TEXT, ArgState::NONE, "字面键名（不做路径拆分，允许包含点号等任意字符）"),
        edk::edk_arg!("值", SDT_ALL, ANY_OPT_STATE, "任意标量、文本、字节集、嵌套 JSON 或数组；省略则写入 null"),
    ],
    fn: json_object::set_field,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_GET, entry_name: class_json_get, name: "取", eg: "Get",
    explain: "按字面键名取子 JSON 节点（不存在返回空 JSON）",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: JSON_DATA_TYPE, symbol: "krnln_fnJsonGet",
    args: [edk::edk_arg!("键名", SDT_TEXT, ArgState::NONE, "对象中的字面键名")],
    fn: json_object::get_field,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_GET_TEXT, entry_name: class_json_get_text, name: "取文本", eg: "GetText",
    explain: "按键名读取文本值（数值/逻辑值自动转换，缺失返回默认值）",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_TEXT, symbol: "krnln_fnJsonGetText",
    args: [
        edk::edk_arg!("键名", SDT_TEXT, ArgState::NONE, "对象中的字面键名"),
        edk::edk_arg!("默认值", SDT_TEXT, ArgState::DEFAULT_VALUE_EMPTY, "键不存在或无法转换时返回的默认文本，省略返回空文本"),
    ],
    fn: json_object::get_text,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_GET_INT, entry_name: class_json_get_int, name: "取整数", eg: "GetInt",
    explain: "按键名读取 32 位整数值（缺失或无法转换返回默认值）",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_INT, symbol: "krnln_fnJsonGetInt",
    args: [
        edk::edk_arg!("键名", SDT_TEXT, ArgState::NONE, "对象中的字面键名"),
        edk::edk_arg!("默认值", SDT_INT, ArgState::DEFAULT_VALUE_EMPTY, "键不存在或无法转换时返回的默认值，省略返回 0"),
    ],
    fn: json_object::get_int,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_GET_INT64, entry_name: class_json_get_int64, name: "取长整数", eg: "GetInt64",
    explain: "按键名读取 64 位长整数值（缺失或无法转换返回默认值）",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_INT64, symbol: "krnln_fnJsonGetInt64",
    args: [
        edk::edk_arg!("键名", SDT_TEXT, ArgState::NONE, "对象中的字面键名"),
        edk::edk_arg!("默认值", SDT_INT64, ArgState::DEFAULT_VALUE_EMPTY, "键不存在或无法转换时返回的默认值，省略返回 0"),
    ],
    fn: json_object::get_int64,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_GET_DOUBLE, entry_name: class_json_get_double, name: "取小数", eg: "GetDouble",
    explain: "按键名读取双精度小数值（缺失或无法转换返回默认值）",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_DOUBLE, symbol: "krnln_fnJsonGetDouble",
    args: [
        edk::edk_arg!("键名", SDT_TEXT, ArgState::NONE, "对象中的字面键名"),
        edk::edk_arg!("默认值", SDT_DOUBLE, ArgState::DEFAULT_VALUE_EMPTY, "键不存在或无法转换时返回的默认值，省略返回 0"),
    ],
    fn: json_object::get_double,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_GET_BOOL, entry_name: class_json_get_bool, name: "取逻辑值", eg: "GetBool",
    explain: "按键名读取逻辑值（缺失或无法转换返回默认值）",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_BOOL, symbol: "krnln_fnJsonGetBool",
    args: [
        edk::edk_arg!("键名", SDT_TEXT, ArgState::NONE, "对象中的字面键名"),
        edk::edk_arg!("默认值", SDT_BOOL, ArgState::DEFAULT_VALUE_EMPTY, "键不存在或无法转换时返回的默认值，省略返回假"),
    ],
    fn: json_object::get_bool,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_GET_BIN, entry_name: class_json_get_bin, name: "取字节集", eg: "GetBin",
    explain: "按键名读取字节集数据（兼容文本节点的 UTF-8 原始字节）",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_BIN, symbol: "krnln_fnJsonGetBin",
    args: [edk::edk_arg!("键名", SDT_TEXT, ArgState::NONE, "对象中的字面键名")],
    fn: json_object::get_bin,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_CONTAINS, entry_name: class_json_contains, name: "是否存在", eg: "Contains",
    explain: "判断对象中是否存在指定键名",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_BOOL, symbol: "krnln_fnJsonContains",
    args: [edk::edk_arg!("键名", SDT_TEXT, ArgState::NONE, "对象中的字面键名")],
    fn: json_object::contains,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_REMOVE, entry_name: class_json_remove, name: "删除", eg: "Remove",
    explain: "按字面键名删除对象成员，成功返回真",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_BOOL, symbol: "krnln_fnJsonRemove",
    args: [edk::edk_arg!("键名", SDT_TEXT, ArgState::NONE, "对象中的字面键名")],
    fn: json_object::remove_field,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_KEYS, entry_name: class_json_keys, name: "取所有键", eg: "Keys",
    explain: "按插入顺序返回对象全部键名的文本数组",
    owner_type: OWNER_JSON, state: CommandState(JSON_CMD_OS.raw() | CommandState::RETURN_ARRAY.raw()),
    ret: SDT_TEXT, symbol: "krnln_fnJsonKeys", args: [], fn: json_object::keys,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_MERGE, entry_name: class_json_merge, name: "合并", eg: "Merge",
    explain: "将另一 JSON 对象的全部键值对合并到当前对象",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_BOOL, symbol: "krnln_fnJsonMerge",
    args: [
        edk::edk_arg!("源对象", JSON_DATA_TYPE, ArgState::NONE, "要合并进来的 JSON 对象"),
        edk::edk_arg!("覆盖已有键", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "为真时覆盖同名键，为假时保留原有值，默认为真", 1),
    ],
    fn: json_object::merge,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_SET_ARRAY, entry_name: class_json_set_array, name: "置为空数组", eg: "SetArray",
    explain: "清空并初始化为空数组 []", owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_NULL,
    symbol: "krnln_fnJsonSetArray", args: [], fn: json_access::set_array,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_SET_OBJECT, entry_name: class_json_set_object, name: "置为空对象", eg: "SetObject",
    explain: "清空并初始化为空对象 {}", owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_NULL,
    symbol: "krnln_fnJsonSetObject", args: [], fn: json_object::set_object,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_PUSH, entry_name: class_json_push, name: "加入", eg: "Push",
    explain: "向数组尾部追加任意类型元素（若当前为空自动初始化为数组）",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_BOOL, symbol: "krnln_fnJsonPush",
    args: [edk::edk_arg!("值", SDT_ALL, ANY_OPT_STATE, "任意标量、文本、字节集、嵌套 JSON 或数组；省略则写入 null")],
    fn: json_access::push,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_AT, entry_name: class_json_at, name: "取成员", eg: "At",
    explain: "按 1 基索引（支持负数倒数）取数组成员子 JSON",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: JSON_DATA_TYPE, symbol: "krnln_fnJsonAt",
    args: [edk::edk_arg!("索引", SDT_INT, ArgState::NONE, "数组成员位置（1 基索引，支持负数如 -1 表示末尾成员）")],
    fn: json_access::at,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_SET_AT, entry_name: class_json_set_at, name: "置成员", eg: "SetAt",
    explain: "按 1 基索引（支持负数倒数）修改数组成员",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_BOOL, symbol: "krnln_fnJsonSetAt",
    args: [
        edk::edk_arg!("索引", SDT_INT, ArgState::NONE, "数组成员位置（1 基索引；修改支持负数倒数）"),
        edk::edk_arg!("值", SDT_ALL, ANY_OPT_STATE, "任意标量、文本、字节集、嵌套 JSON 或数组；省略则写入 null"),
    ],
    fn: json_access::set_at,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_INSERT_AT, entry_name: class_json_insert_at, name: "插入成员", eg: "InsertAt",
    explain: "按 1 基索引向数组指定位置插入成员",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_BOOL, symbol: "krnln_fnJsonInsertAt",
    args: [
        edk::edk_arg!("索引", SDT_INT, ArgState::NONE, "数组成员位置（1 基索引；修改支持负数倒数）"),
        edk::edk_arg!("值", SDT_ALL, ANY_OPT_STATE, "任意标量、文本、字节集、嵌套 JSON 或数组；省略则写入 null"),
    ],
    fn: json_access::insert_at,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_REMOVE_AT, entry_name: class_json_remove_at, name: "删除成员", eg: "RemoveAt",
    explain: "按 1 基索引（支持负数倒数）删除数组成员",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_BOOL, symbol: "krnln_fnJsonRemoveAt",
    args: [edk::edk_arg!("索引", SDT_INT, ArgState::NONE, "数组成员位置（1 基索引，支持负数如 -1 表示末尾成员）")],
    fn: json_access::remove_at,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_AS_INT, entry_name: class_json_as_int, name: "到整数", eg: "AsInt",
    explain: "将当前标量节点转换为 32 位整数",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_INT, symbol: "krnln_fnJsonAsInt",
    args: [edk::edk_arg!("默认值", SDT_INT, ArgState::DEFAULT_VALUE_EMPTY, "无法转换时返回的默认值，省略返回 0")],
    fn: json_access::as_int,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_AS_INT64, entry_name: class_json_as_int64, name: "到长整数", eg: "AsInt64",
    explain: "将当前标量节点转换为 64 位长整数",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_INT64, symbol: "krnln_fnJsonAsInt64",
    args: [edk::edk_arg!("默认值", SDT_INT64, ArgState::DEFAULT_VALUE_EMPTY, "无法转换时返回的默认值，省略返回 0")],
    fn: json_access::as_int64,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_AS_DOUBLE, entry_name: class_json_as_double, name: "到小数", eg: "AsDouble",
    explain: "将当前标量节点转换为双精度小数",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_DOUBLE, symbol: "krnln_fnJsonAsDouble",
    args: [edk::edk_arg!("默认值", SDT_DOUBLE, ArgState::DEFAULT_VALUE_EMPTY, "无法转换时返回的默认值，省略返回 0")],
    fn: json_access::as_double,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_AS_BOOL, entry_name: class_json_as_bool, name: "到逻辑值", eg: "AsBool",
    explain: "将当前标量节点转换为逻辑值",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_BOOL, symbol: "krnln_fnJsonAsBool",
    args: [edk::edk_arg!("默认值", SDT_BOOL, ArgState::DEFAULT_VALUE_EMPTY, "无法转换时返回的默认值，省略返回假")],
    fn: json_access::as_bool,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_AS_TEXT, entry_name: class_json_as_text, name: "到文本值", eg: "AsText",
    explain: "读取当前节点的裸文本值（字符串节点不带 JSON 引号）",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_TEXT, symbol: "krnln_fnJsonAsText",
    args: [edk::edk_arg!("默认值", SDT_TEXT, ArgState::DEFAULT_VALUE_EMPTY, "节点为 null 时返回的默认文本，省略返回空文本")],
    fn: json_access::as_text,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_GET_PATH, entry_name: class_json_get_path, name: "取路径", eg: "GetPath",
    explain: "按点号/中括号路径读取子 JSON（如 \"user.tags[1].name\"）",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: JSON_DATA_TYPE, symbol: "krnln_fnJsonGetPath",
    args: [edk::edk_arg!("路径", SDT_TEXT, ArgState::NONE, "点号与中括号路径（如 \"user.tags[1].name\"、\"a['k.1']\"，数组下标为 1 基）")],
    fn: json_access::get_path,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_SET_PATH, entry_name: class_json_set_path, name: "置路径", eg: "SetPath",
    explain: "按路径写入任意值，缺失的中间对象/数组自动创建",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_BOOL, symbol: "krnln_fnJsonSetPath",
    args: [
        edk::edk_arg!("路径", SDT_TEXT, ArgState::NONE, "点号与中括号路径（如 \"user.tags[1].name\"，不存在的中间节点会自动创建）"),
        edk::edk_arg!("值", SDT_ALL, ANY_OPT_STATE, "任意标量、文本、字节集、嵌套 JSON 或数组；省略则写入 null"),
    ],
    fn: json_access::set_path,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_REMOVE_PATH, entry_name: class_json_remove_path, name: "删路径", eg: "RemovePath",
    explain: "按路径删除目标键或数组成员",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_BOOL, symbol: "krnln_fnJsonRemovePath",
    args: [edk::edk_arg!("路径", SDT_TEXT, ArgState::NONE, "点号与中括号路径（如 \"user.tags[1].name\"、\"a['k.1']\"，数组下标为 1 基）")],
    fn: json_access::remove_path,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_EQUALS, entry_name: class_json_equals, name: "是否相等", eg: "Equals",
    explain: "对两个 JSON 进行深度值相等比较",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_BOOL, symbol: "krnln_fnJsonEquals",
    args: [edk::edk_arg!("对比对象", JSON_DATA_TYPE, ArgState::NONE, "要进行深度值比较的另一个 JSON 对象")],
    fn: json_object::equals,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_GET_LAST_ERROR, entry_name: class_json_get_last_error, name: "取最后错误", eg: "GetLastError",
    explain: "返回当前线程最近一次解析失败的详细错误信息",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_TEXT, symbol: "krnln_fnJsonGetLastError",
    args: [], fn: json_object::get_last_error,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_GET_ANY, entry_name: fn_json_get_any, name: "取值", eg: "GetAny",
    explain: "按文本键名或 1 基整数索引读取成员并按真实类型返回通用型（默认缺失返回空 JSON，严格模式可报运行时错）",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_ALL, symbol: "krnln_fnJsonGetAny",
    args: [
        edk::edk_arg!("下标", SDT_ALL, ArgState::NONE, "文本型键名（用于对象）或 1 基整数型索引（用于数组，支持负数倒数）"),
        edk::edk_arg!("严格报错", SDT_BOOL, ArgState::DEFAULT_VALUE_EMPTY, "为真时若键不存在或索引越界弹出运行时错误；省略或为假时静默返回空 JSON"),
    ],
    fn: json_access::get_any,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_SET_ANY, entry_name: class_json_set_any, name: "置值", eg: "SetAny",
    explain: "按文本键名或 1 基整数索引写入任意类型值（支持对象键与数组索引双下标）",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_BOOL, symbol: "krnln_fnJsonSetAny",
    args: [
        edk::edk_arg!("下标", SDT_ALL, ArgState::NONE, "文本型键名（用于对象）或 1 基整数型索引（用于数组，支持自动扩容或负数倒数）"),
        edk::edk_arg!("值", SDT_ALL, ANY_OPT_STATE, "任意标量、文本、字节集、嵌套 JSON 或数组；省略则写入 null"),
    ],
    fn: json_access::set_any,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_GET_CHAIN_ANY, entry_name: class_json_get_chain_any, name: "_链式取值", eg: "Json_get_chain_any",
    explain: "编译器中括号语法糖内部命令：按多级文本/整数下标严格读取并返回通用型",
    owner_type: OWNER_JSON,
    state: CommandState(JSON_CMD_OS.raw() | CommandState::HIDDEN.raw() | CommandState::ALLOW_APPEND_NEW_ARG.raw()),
    ret: SDT_ALL, symbol: "krnln_fnJsonGetChainAny",
    args: [edk::edk_arg!("下标", SDT_ALL, ArgState::NONE, "文本型键名或整数型数组索引（可追加多级下标）")],
    fn: json_access::get_chain_any,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_SET_CHAIN, entry_name: class_json_set_chain, name: "_链式置值", eg: "Json_set_chain",
    explain: "编译器中括号语法糖内部命令：按多级文本/整数下标 COW 写入任意值",
    owner_type: OWNER_JSON,
    state: CommandState(JSON_CMD_OS.raw() | CommandState::HIDDEN.raw() | CommandState::ALLOW_APPEND_NEW_ARG.raw()),
    ret: SDT_BOOL, symbol: "krnln_fnJsonSetChain",
    args: [
        edk::edk_arg!("值", SDT_ALL, ANY_OPT_STATE, "欲写入的任意类型值"),
        edk::edk_arg!("下标", SDT_ALL, ArgState::NONE, "文本型键名或整数型数组索引（可追加多级下标）"),
    ],
    fn: json_access::set_chain,
}

edk::edk_raw_cmd! {
    const_name: EXECUTE_BRANCH, entry_name: execute_branch, name: "仅执行分支", eg: "ExecuteBranch",
    explain: "按从 1 开始的索引执行一个分支并返回其值。其余分支中的表达式和子程序不会执行。常量索引只生成命中的分支。",
    category: 1,
    state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | OS_WL.raw() | CommandState::OS_UNIX.raw()),
    ret: SDT_ALL, reserved: 0x003E, symbol: "krnln_ExecuteBranch",
    args: [
        edk::edk_arg!("索引值", SDT_INT, ArgState::NONE, "从 1 开始的分支编号。"),
        edk::edk_arg!("分支", SDT_ALL, ArgState::NONE, "索引命中时才求值的表达式。"),
    ],
    fn: error_timer::requires_compiler,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_FROM_STRUCT, entry_name: class_json_from_struct, name: "从结构", eg: "FromStruct",
    explain: "将自定义数据类型结构体按静态描述表与内置 JSON 属性（JSON名 / 忽略JSON / 空值省略）序列化为当前 JSON 对象",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_BOOL, symbol: "krnln_fnJsonFromStruct",
    args: [edk::edk_arg!("结构体数据", SDT_ALL, ArgState::RECEIVE_ALL_TYPE, "自定义数据类型结构体变量或表达式")],
    fn: json_access::from_struct_unsupported,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_TO_STRUCT, entry_name: fn_json_to_struct, name: "到结构", eg: "ToStruct",
    explain: "将当前 JSON 对象按静态描述表与内置 JSON 属性反序列化写入自定义数据类型结构体变量",
    owner_type: OWNER_JSON, state: JSON_CMD_OS, ret: SDT_BOOL, symbol: "krnln_fnJsonToStruct",
    args: [edk::edk_arg!("结构体变量", SDT_ALL, VAR_ALL_STATE, "用于接收反序列化结果的自定义数据类型结构体变量")],
    fn: json_access::to_struct_unsupported,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_FROM_STRUCT_DESC, entry_name: class_json_from_struct_desc, name: "_从结构描述", eg: "Json_from_struct_desc",
    explain: "编译器内部命令：按 EasyStructDesc 静态描述表序列化自定义数据类型结构体到 JSON",
    owner_type: OWNER_JSON, state: CommandState(JSON_CMD_OS.raw() | CommandState::HIDDEN.raw()), ret: SDT_BOOL,
    symbol: "krnln_fnJsonFromStructDesc",
    args: [
        edk::edk_arg!("结构描述地址", SDT_PTR, ArgState::NONE, "ReflectStructDesc 静态常量指针"),
        edk::edk_arg!("结构数据地址", SDT_PTR, ArgState::NONE, "结构体实例内存地址"),
    ],
    fn: json_access::from_struct_desc,
}

edk::edk_raw_cmd! {
    const_name: CLASS_JSON_TO_STRUCT_DESC, entry_name: class_json_to_struct_desc, name: "_到结构描述", eg: "Json_to_struct_desc",
    explain: "编译器内部命令：按 EasyStructDesc 静态描述表从 JSON 反序列化写入自定义数据类型结构体",
    owner_type: OWNER_JSON, state: CommandState(JSON_CMD_OS.raw() | CommandState::HIDDEN.raw()), ret: SDT_BOOL,
    symbol: "krnln_fnJsonToStructDesc",
    args: [
        edk::edk_arg!("结构描述地址", SDT_PTR, ArgState::NONE, "ReflectStructDesc 静态常量指针"),
        edk::edk_arg!("结构数据地址", SDT_PTR, ArgState::NONE, "结构体实例内存地址"),
    ],
    fn: json_access::to_struct_desc,
}

edk::edk_raw_cmd! {
    const_name: CLASS_ERROR_INFO_IS_ERROR, entry_name: class_error_info_is_error, name: "是否出错", eg: "IsError",
    explain: "判断当前错误信息是否表示已发生错误（错误代码非 0 时返回真）。",
    owner_type: OWNER_ERROR_INFO, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), ret: SDT_BOOL,
    symbol: "krnln_fnErrorInfoIsError", args: [], fn: error_timer::error_info_is_error,
}

edk::edk_raw_cmd! {
    const_name: CLASS_ERROR_INFO_TO_TEXT, entry_name: class_error_info_to_text, name: "到文本", eg: "ToText",
    explain: "将错误信息格式化为易读文本，例如 “[404] 用户不存在”。无错误时返回空文本。",
    owner_type: OWNER_ERROR_INFO, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), ret: SDT_TEXT,
    symbol: "krnln_fnErrorInfoToText", args: [], fn: error_timer::error_info_to_text,
}

edk::edk_raw_cmd! {
    const_name: CLASS_TIMER_CTOR, entry_name: class_timer_ctor, name: "构造", eg: "Timer_ctor",
    explain: "初始化空定时器对象", owner_type: OWNER_TIMER_OBJ,
    state: CommandState(TIMER_CMD_OS.raw() | CommandState::HIDDEN.raw() | CommandState::OBJECT_CONSTRUCT.raw()),
    ret: SDT_NULL, symbol: "krnln_fnTimerCtor", args: [], fn: error_timer::timer_ctor,
}

edk::edk_raw_cmd! {
    const_name: CLASS_TIMER_COPY, entry_name: class_timer_copy, name: "复制", eg: "Timer_copy",
    explain: "引用计数共享拷贝定时器对象句柄", owner_type: OWNER_TIMER_OBJ,
    state: CommandState(TIMER_CMD_OS.raw() | CommandState::HIDDEN.raw() | CommandState::OBJECT_COPY.raw()),
    ret: SDT_NULL, symbol: "krnln_fnTimerCopy",
    args: [edk::edk_arg!("源对象", TIMER_DATA_TYPE, ArgState::NONE, "被复制的源定时器对象")],
    fn: error_timer::timer_copy,
}

edk::edk_raw_cmd! {
    const_name: CLASS_TIMER_DTOR, entry_name: class_timer_dtor, name: "析构", eg: "Timer_dtor",
    explain: "释放定时器对象并在最后一个引用销毁时自动停止计时", owner_type: OWNER_TIMER_OBJ,
    state: CommandState(TIMER_CMD_OS.raw() | CommandState::HIDDEN.raw() | CommandState::OBJECT_FREE.raw()),
    ret: SDT_NULL, symbol: "krnln_fnTimerDtor", args: [], fn: error_timer::timer_dtor,
}

edk::edk_raw_cmd! {
    const_name: CLASS_TIMER_START, entry_name: class_timer_start, name: "启动", eg: "Start",
    explain: "以指定间隔毫秒数周期性启动定时器，并在每次到达周期时调用无参回调子程序。全平台界面程序中默认在 UI 线程安全触发，可直接修改界面组件。",
    owner_type: OWNER_TIMER_OBJ, state: TIMER_CMD_OS, ret: SDT_BOOL, symbol: "krnln_fnTimerStart",
    args: [
        edk::edk_arg!("周期毫秒", SDT_INT, ArgState::NONE, "触发间隔（毫秒），须大于 0。"),
        edk::edk_arg!("回调子程序", SDT_SUB_PTR, ArgState::NONE, "到期时执行的无参子程序指针，例如 &刷新状态。"),
        edk::edk_arg!("后台线程", SDT_BOOL, ArgState::DEFAULT_VALUE_EMPTY, "可空。为真时强制在后台线程触发；默认为假（全平台界面程序自动切 UI 线程，控制台/服务程序在后台线程触发）。"),
    ],
    fn: error_timer::timer_start,
}

edk::edk_raw_cmd! {
    const_name: CLASS_TIMER_START_ONCE, entry_name: class_timer_start_once, name: "单次启动", eg: "StartOnce",
    explain: "延时指定毫秒数后仅执行一次无参回调子程序，执行完毕自动停止（适合防抖、延迟提示等场景）。",
    owner_type: OWNER_TIMER_OBJ, state: TIMER_CMD_OS, ret: SDT_BOOL, symbol: "krnln_fnTimerStartOnce",
    args: [
        edk::edk_arg!("延时毫秒", SDT_INT, ArgState::NONE, "延迟触发时间（毫秒），须大于 0。"),
        edk::edk_arg!("回调子程序", SDT_SUB_PTR, ArgState::NONE, "到期时执行的无参子程序指针，例如 &隐藏提示。"),
        edk::edk_arg!("后台线程", SDT_BOOL, ArgState::DEFAULT_VALUE_EMPTY, "可空。为真时强制在后台线程触发；默认为假（全平台界面程序自动切 UI 线程，控制台/服务程序在后台线程触发）。"),
    ],
    fn: error_timer::timer_start_once,
}

edk::edk_raw_cmd! {
    const_name: CLASS_TIMER_STOP, entry_name: class_timer_stop, name: "停止", eg: "Stop",
    explain: "立即停止当前定时器，并取消所有尚未触发的待执行回调。",
    owner_type: OWNER_TIMER_OBJ, state: TIMER_CMD_OS, ret: SDT_BOOL, symbol: "krnln_fnTimerStop",
    args: [], fn: error_timer::timer_stop,
}

edk::edk_raw_cmd! {
    const_name: CLASS_TIMER_SET_INTERVAL, entry_name: class_timer_set_interval, name: "置周期", eg: "SetInterval",
    explain: "动态调整定时器的触发周期（毫秒）；若周期 <= 0 则停止定时器。",
    owner_type: OWNER_TIMER_OBJ, state: TIMER_CMD_OS, ret: SDT_BOOL, symbol: "krnln_fnTimerSetInterval",
    args: [edk::edk_arg!("周期毫秒", SDT_INT, ArgState::NONE, "新的触发周期（毫秒）；<= 0 表示停止。")],
    fn: error_timer::timer_set_interval,
}

edk::edk_raw_cmd! {
    const_name: CLASS_TIMER_IS_RUNNING, entry_name: class_timer_is_running, name: "是否运行", eg: "IsRunning",
    explain: "返回当前定时器是否处于运行状态。",
    owner_type: OWNER_TIMER_OBJ, state: TIMER_CMD_OS, ret: SDT_BOOL, symbol: "krnln_fnTimerIsRunning",
    args: [], fn: error_timer::timer_is_running,
}

edk::edk_raw_cmd! {
    const_name: CLASS_TIMER_GET_INTERVAL, entry_name: class_timer_get_interval, name: "取周期", eg: "GetInterval",
    explain: "返回当前定时器设置的触发周期（毫秒）；未启动或已归零返回 0。",
    owner_type: OWNER_TIMER_OBJ, state: TIMER_CMD_OS, ret: SDT_INT, symbol: "krnln_fnTimerGetInterval",
    args: [], fn: error_timer::timer_get_interval,
}

edk::edk_raw_cmd! {
    const_name: FN_STOP_SCHEDULED_TASK, entry_name: fn_stop_scheduled_task, name: "停止定时任务", eg: "StopScheduledTask",
    explain: "停止指定带有 @定时执行 属性的声明式定时任务（传入 &子程序名）。",
    category: 15, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), ret: SDT_BOOL,
    symbol: "krnln_fnStopScheduledTask",
    args: [edk::edk_arg!("子程序", SDT_SUB_PTR, ArgState::NONE, "带有 @定时执行 属性的目标子程序指针，例如 &刷新状态。")],
    fn: error_timer::stop_scheduled_task,
}

edk::edk_raw_cmd! {
    const_name: FN_SET_SCHEDULED_TASK_INTERVAL, entry_name: fn_set_scheduled_task_interval,
    name: "置定时任务周期", eg: "SetScheduledTaskInterval",
    explain: "动态调整指定 @定时执行 任务的周期（毫秒）。周期 <= 0 时停止任务；任务已停止且传入正数时重新启动。",
    category: 15, state: CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), ret: SDT_BOOL,
    symbol: "krnln_fnSetScheduledTaskInterval",
    args: [
        edk::edk_arg!("子程序", SDT_SUB_PTR, ArgState::NONE, "带有 @定时执行 属性的目标子程序指针，例如 &刷新状态。"),
        edk::edk_arg!("周期毫秒", SDT_INT, ArgState::NONE, "新的间隔毫秒数；<= 0 表示停止。"),
    ],
    fn: error_timer::set_scheduled_task_interval,
}

edk::edk_raw_cmd! {
    const_name: FN_TIMER_OP, entry_name: fn_timer_op, name: "_定时运行", eg: "TimerRuntimeOp",
    explain: "内部命令：供 easycl 编译器生成的 @定时执行 启动注册逻辑调用。",
    category: 1,
    state: CommandState(
        CommandState::HIDDEN.raw()
            | CommandState::ALLOW_APPEND_NEW_ARG.raw()
            | CommandState::OS_WIN.raw()
            | CommandState::OS_LINUX.raw()
            | CommandState::OS_UNIX.raw()
    ),
    ret: SDT_INT64, symbol: "krnln_fnTimerOp",
    args: [edk::edk_arg!("操作码", SDT_INT, ArgState::NONE, "内部操作码")],
    fn: error_timer::timer_op,
}
