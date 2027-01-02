use crate::types::type_ids::{DTP_COM_OBJECT, DTP_FONT, DTP_VARIANT, OWNER_COM_OBJECT, OWNER_VARIANT, OWNER_VARIANT_TYPE};
use edk::abi::*;

edk::edk_raw_cmd! {
    const_name: CLASS_COM_OBJECT_FN_OBJ_COPY, entry_name: class_com_object_fn_obj_copy, name: "复制", eg: "Copy",
    explain: "将另一对象的内容复制到本对象，在复制前本对象必须为空",
    owner_type: OWNER_COM_OBJECT,
    state: CommandState(CommandState::HIDDEN.raw() | CommandState::OBJECT_COPY.raw() | CommandState::OS_WIN.raw()),
    symbol: "krnln_fnObjCopy",
    args: [edk::edk_arg!("欲复制的对象", DTP_COM_OBJECT, ArgState::NONE, "本参数指定欲被复制的对象")],
    body: |ret, args| { crate::types::com_object::com_copy(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_COM_OBJECT_FN_OBJ_CREATE_OBJECT, entry_name: class_com_object_fn_obj_create_object, name: "创建",
    eg: "CreateObject",
    explain: "创建指定类型的 COM 对象，本对象中的原有内容将被释放。成功返回真，否则返回假",
    owner_type: OWNER_COM_OBJECT, ret: SDT_BOOL, symbol: "krnln_fnObjCreateObject",
    args: [
        edk::edk_arg!("对象类型", SDT_TEXT, ArgState::NONE, "本参数指定对象的类型文本，譬如“Word.Application”、“Excel.Application”、“{000209FF-0000-0000-C000-000000000046}”等均可"),
        edk::edk_arg!("类型库文件名", SDT_TEXT, ArgState::OPTIONAL, "如果需要通过类型库才能访问指定对象，可在本参数中提供其类型库或类型库数据所在文件名。注意如果没有提供文件路径，且在当前目录下无法找到该文件，系统将自动进行搜索。如果省略本参数，默认为不需要类型库文件"),
    ],
    body: |ret, args| { crate::types::com_object::com_create_object(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_COM_OBJECT_FN_OBJ_GET_OBJECT, entry_name: class_com_object_fn_obj_get_object, name: "获取",
    eg: "GetObject",
    explain: "获取当前操作系统中已经存在的指定类型 COM 对象，本对象中的原有内容将被释放。成功返回真，否则返回假",
    owner_type: OWNER_COM_OBJECT, ret: SDT_BOOL, symbol: "krnln_fnObjGetObject",
    args: [edk::edk_arg!("对象类型", SDT_TEXT, ArgState::NONE, "本参数指定对象的类型文本，譬如“Word.Application”、“Excel.Application”、“{000209FF-0000-0000-C000-000000000046}”等均可")],
    body: |ret, args| { crate::types::com_object::com_get_object(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_COM_OBJECT_FN_OBJ_CLEAR, entry_name: class_com_object_fn_obj_clear, name: "清除", eg: "Clear",
    explain: "将本对象的内容释放并清空。如果不调用本方法，则对象在退出其作用区域时会自动被释放。例如：假设对象存在于子程序局部变量中，当子程序调用退出时，该对象会被自动释放",
    owner_type: OWNER_COM_OBJECT, state: CommandState(CommandState::OBJECT_FREE.raw() | CommandState::OS_WIN.raw()),
    symbol: "krnln_fnObjClear",
    body: |ret, args| { crate::types::com_object::com_clear(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_COM_OBJECT_FN_OBJ_IS_EMPTY, entry_name: class_com_object_fn_obj_is_empty, name: "是否为空",
    eg: "IsEmpty",
    explain: "如果本对象的内容为空，返回真，否则返回假",
    owner_type: OWNER_COM_OBJECT, ret: SDT_BOOL, symbol: "krnln_fnObjIsEmpty",
    body: |ret, args| { crate::types::com_object::com_is_empty(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_COM_OBJECT_FN_OBJ_IS_EQUAL, entry_name: class_com_object_fn_obj_is_equal, name: "是否相等",
    eg: "IsEqual",
    explain: "如果本对象的内容与指定对象的内容相等，返回真，否则返回假",
    owner_type: OWNER_COM_OBJECT, ret: SDT_BOOL, symbol: "krnln_fnObjIsEqual",
    args: [edk::edk_arg!("欲检查的对象", DTP_COM_OBJECT, ArgState::NONE, "本参数指定欲检查其内容是否相等的对象")],
    body: |ret, args| { crate::types::com_object::com_is_equal(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_COM_OBJECT_FN_OBJ_GET_TEXT_PROPERTY, entry_name: class_com_object_fn_obj_get_text_property,
    name: "读文本属性", eg: "GetTextProperty",
    explain: "读取并返回本对象的指定文本类型属性值，如果失败将返回空文本，且紧跟其后执行“取错误”方法将返回非空文本",
    owner_type: OWNER_COM_OBJECT, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | CommandState::OS_WIN.raw()),
    ret: SDT_TEXT, symbol: "krnln_fnObjGetTextProperty",
    args: [
        edk::edk_arg!("属性名称", SDT_TEXT),
        edk::edk_arg!("参数数据", SDT_ALL, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_VAR_OR_OTHER.raw()), "本参数及本参数后的所有扩展参数提供读写属性所需要的所有数据。如果读写该属性不需要任何参数，请保持本参数为空"),
    ],
    body: |ret, args| { crate::types::com_object::run_com(ret, args, SDT_TEXT, 1); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_COM_OBJECT_FN_OBJ_GET_NUM_PROPERTY, entry_name: class_com_object_fn_obj_get_num_property,
    name: "读数值属性", eg: "GetNumProperty",
    explain: "读取并返回本对象的指定数值类型属性值，如果失败将返回数值0，且紧跟其后执行“取错误”方法将返回非空文本",
    owner_type: OWNER_COM_OBJECT, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | CommandState::OS_WIN.raw()),
    ret: SDT_DOUBLE, symbol: "krnln_fnObjGetNumProperty",
    args: [
        edk::edk_arg!("属性名称", SDT_TEXT),
        edk::edk_arg!("参数数据", SDT_ALL, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_VAR_OR_OTHER.raw()), "本参数及本参数后的所有扩展参数提供读写属性所需要的所有数据。如果读写该属性不需要任何参数，请保持本参数为空"),
    ],
    body: |ret, args| { crate::types::com_object::run_com(ret, args, SDT_DOUBLE, 1); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_COM_OBJECT_FN_OBJ_GET_BOOL_PROPERTY, entry_name: class_com_object_fn_obj_get_bool_property,
    name: "读逻辑属性", eg: "GetBoolProperty",
    explain: "读取并返回本对象的指定逻辑型属性值，如果失败将返回假，且紧跟其后执行“取错误”方法将返回非空文本",
    owner_type: OWNER_COM_OBJECT, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | CommandState::OS_WIN.raw()),
    ret: SDT_BOOL, symbol: "krnln_fnObjGetBoolProperty",
    args: [
        edk::edk_arg!("属性名称", SDT_TEXT),
        edk::edk_arg!("参数数据", SDT_ALL, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_VAR_OR_OTHER.raw()), "本参数及本参数后的所有扩展参数提供读写属性所需要的所有数据。如果读写该属性不需要任何参数，请保持本参数为空"),
    ],
    body: |ret, args| { crate::types::com_object::run_com(ret, args, SDT_BOOL, 1); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_COM_OBJECT_FN_OBJ_GET_DATE_PROPERTY, entry_name: class_com_object_fn_obj_get_date_property,
    name: "读日期属性", eg: "GetDateProperty",
    explain: "读取并返回本对象的指定日期时间型属性值，如果失败将返回100年1月1日，且紧跟其后执行“取错误”方法将返回非空文本",
    owner_type: OWNER_COM_OBJECT, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | CommandState::OS_WIN.raw()),
    ret: SDT_DATE_TIME, symbol: "krnln_fnObjGetDateProperty",
    args: [
        edk::edk_arg!("属性名称", SDT_TEXT),
        edk::edk_arg!("参数数据", SDT_ALL, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_VAR_OR_OTHER.raw()), "本参数及本参数后的所有扩展参数提供读写属性所需要的所有数据。如果读写该属性不需要任何参数，请保持本参数为空"),
    ],
    body: |ret, args| { crate::types::com_object::run_com(ret, args, SDT_DATE_TIME, 1); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_COM_OBJECT_FN_OBJ_GET_OBJECT_PROPERTY, entry_name: class_com_object_fn_obj_get_object_property,
    name: "读对象型属性", eg: "GetObjectProperty",
    explain: "读取并返回本对象的指定对象属性值，如果失败将返回内容为空的对象，且紧跟其后执行“取错误”方法将返回非空文本",
    owner_type: OWNER_COM_OBJECT, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | CommandState::OS_WIN.raw()),
    ret: DTP_COM_OBJECT, symbol: "krnln_fnObjGetObjectProperty",
    args: [
        edk::edk_arg!("属性名称", SDT_TEXT),
        edk::edk_arg!("参数数据", SDT_ALL, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_VAR_OR_OTHER.raw()), "本参数及本参数后的所有扩展参数提供读写属性所需要的所有数据。如果读写该属性不需要任何参数，请保持本参数为空"),
    ],
    body: |ret, args| { crate::types::com_object::run_com(ret, args, DTP_COM_OBJECT, 1); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_COM_OBJECT_FN_OBJ_GET_PROPERTY, entry_name: class_com_object_fn_obj_get_property, name: "读属性",
    eg: "GetProperty",
    explain: "读取并返回本对象的指定属性值，本方法可以用作读取任意类型的属性。如果失败将返回类型值为空的变体型对象，且紧跟其后执行“取错误”方法将返回非空文本，否则将返回包含对应数据类型数据的变体型对象",
    owner_type: OWNER_COM_OBJECT, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | CommandState::OS_WIN.raw()),
    ret: DTP_VARIANT, symbol: "krnln_fnObjGetProperty",
    args: [
        edk::edk_arg!("属性名称", SDT_TEXT),
        edk::edk_arg!("参数数据", SDT_ALL, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_VAR_OR_OTHER.raw()), "本参数及本参数后的所有扩展参数提供读写属性所需要的所有数据。如果读写该属性不需要任何参数，请保持本参数为空"),
    ],
    body: |ret, args| { crate::types::com_object::run_com(ret, args, DTP_VARIANT, 1); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_COM_OBJECT_FN_OBJ_SET_PROPERTY, entry_name: class_com_object_fn_obj_set_property, name: "写属性",
    eg: "SetProperty",
    explain: "设置本对象指定属性的值，如果失败，返回假，并且紧跟其后执行“取错误”方法将返回非空文本",
    owner_type: OWNER_COM_OBJECT, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | CommandState::OS_WIN.raw()),
    ret: SDT_BOOL, symbol: "krnln_fnObjSetProperty",
    args: [
        edk::edk_arg!("属性名称", SDT_TEXT),
        edk::edk_arg!("参数数据", SDT_ALL, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_VAR_OR_OTHER.raw()), "本参数及本参数后的所有扩展参数提供读写属性所需要的所有数据。如果读写该属性不需要任何参数，请保持本参数为空"),
    ],
    body: |ret, args| { crate::types::com_object::run_com(ret, args, SDT_BOOL, 2); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_COM_OBJECT_FN_OBJ_RUN_METHOD, entry_name: class_com_object_fn_obj_run_method, name: "方法",
    eg: "RunMethod",
    explain: "执行本对象的指定方法并忽略其返回值，如果失败，紧跟其后执行“取错误”方法将返回非空文本",
    owner_type: OWNER_COM_OBJECT, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | CommandState::OS_WIN.raw()),
    symbol: "krnln_fnObjRunMethod",
    args: [
        edk::edk_arg!("方法名称", SDT_TEXT, ArgState::NONE, "本参数提供欲调用方法的名称"),
        edk::edk_arg!("参数数据", SDT_ALL, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_VAR_OR_OTHER.raw()), "本参数及本参数后的所有扩展参数提供调用方法所需要的所有数据。如果该方法不需要任何参数，请保持本参数为空"),
    ],
    body: |ret, args| { crate::types::com_object::run_com(ret, args, SDT_NULL, 3); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_COM_OBJECT_FN_RUN_VARIANT_METHOD, entry_name: class_com_object_fn_run_variant_method,
    name: "通用方法", eg: "RunVariantMethod",
    explain: "执行本对象的指定方法并返回一个变体型对象值，该对象内记录该方法的返回数据。本命令可以用作执行返回任何数据类型数据的方法，如果该方法没有返回数据，所返回变体型对象的类型值将为空。如果失败，将返回一个类型值为空的变体型对象，且紧跟其后执行“取错误”方法将返回非空文本",
    owner_type: OWNER_COM_OBJECT, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | CommandState::OS_WIN.raw()),
    ret: DTP_VARIANT, symbol: "krnln_fnRunVariantMethod",
    args: [
        edk::edk_arg!("方法名称", SDT_TEXT, ArgState::NONE, "本参数提供欲调用方法的名称"),
        edk::edk_arg!("参数数据", SDT_ALL, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_VAR_OR_OTHER.raw()), "本参数及本参数后的所有扩展参数提供调用方法所需要的所有数据。如果该方法不需要任何参数，请保持本参数为空"),
    ],
    body: |ret, args| { crate::types::com_object::run_com(ret, args, DTP_VARIANT, 3); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_COM_OBJECT_FN_OBJ_RUN_TEXT_METHOD, entry_name: class_com_object_fn_obj_run_text_method,
    name: "文本方法", eg: "RunTextMethod",
    explain: "执行本对象返回文本类型数据的方法，如果失败将返回空文本，且紧跟其后执行“取错误”方法将返回非空文本",
    owner_type: OWNER_COM_OBJECT, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | CommandState::OS_WIN.raw()),
    ret: SDT_TEXT, symbol: "krnln_fnObjRunTextMethod",
    args: [
        edk::edk_arg!("方法名称", SDT_TEXT, ArgState::NONE, "本参数提供欲调用方法的名称"),
        edk::edk_arg!("参数数据", SDT_ALL, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_VAR_OR_OTHER.raw()), "本参数及本参数后的所有扩展参数提供调用方法所需要的所有数据。如果该方法不需要任何参数，请保持本参数为空"),
    ],
    body: |ret, args| { crate::types::com_object::run_com(ret, args, SDT_TEXT, 3); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_COM_OBJECT_FN_OBJ_RUN_NUM_METHOD, entry_name: class_com_object_fn_obj_run_num_method,
    name: "数值方法", eg: "RunNumMethod",
    explain: "执行本对象返回数值类型数据的方法，如果失败将返回数值0，且紧跟其后执行“取错误”方法将返回非空文本",
    owner_type: OWNER_COM_OBJECT, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | CommandState::OS_WIN.raw()),
    ret: SDT_DOUBLE, symbol: "krnln_fnObjRunNumMethod",
    args: [
        edk::edk_arg!("方法名称", SDT_TEXT, ArgState::NONE, "本参数提供欲调用方法的名称"),
        edk::edk_arg!("参数数据", SDT_ALL, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_VAR_OR_OTHER.raw()), "本参数及本参数后的所有扩展参数提供调用方法所需要的所有数据。如果该方法不需要任何参数，请保持本参数为空"),
    ],
    body: |ret, args| { crate::types::com_object::run_com(ret, args, SDT_DOUBLE, 3); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_COM_OBJECT_FN_OBJ_RUN_BOOL_METHOD, entry_name: class_com_object_fn_obj_run_bool_method,
    name: "逻辑方法", eg: "RunBoolMethod",
    explain: "执行本对象返回逻辑型数据的方法，如果失败将返回假，且紧跟其后执行“取错误”方法将返回非空文本",
    owner_type: OWNER_COM_OBJECT, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | CommandState::OS_WIN.raw()),
    ret: SDT_BOOL, symbol: "krnln_fnObjRunBoolMethod",
    args: [
        edk::edk_arg!("方法名称", SDT_TEXT, ArgState::NONE, "本参数提供欲调用方法的名称"),
        edk::edk_arg!("参数数据", SDT_ALL, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_VAR_OR_OTHER.raw()), "本参数及本参数后的所有扩展参数提供调用方法所需要的所有数据。如果该方法不需要任何参数，请保持本参数为空"),
    ],
    body: |ret, args| { crate::types::com_object::run_com(ret, args, SDT_BOOL, 3); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_COM_OBJECT_FN_OBJ_RUN_DATE_METHOD, entry_name: class_com_object_fn_obj_run_date_method,
    name: "日期方法", eg: "RunDateMethod",
    explain: "执行本对象返回日期时间型数据的方法，如果失败将返回100年1月1日，且紧跟其后执行“取错误”方法将返回非空文本",
    owner_type: OWNER_COM_OBJECT, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | CommandState::OS_WIN.raw()),
    ret: SDT_DATE_TIME, symbol: "krnln_fnObjRunDateMethod",
    args: [
        edk::edk_arg!("方法名称", SDT_TEXT, ArgState::NONE, "本参数提供欲调用方法的名称"),
        edk::edk_arg!("参数数据", SDT_ALL, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_VAR_OR_OTHER.raw()), "本参数及本参数后的所有扩展参数提供调用方法所需要的所有数据。如果该方法不需要任何参数，请保持本参数为空"),
    ],
    body: |ret, args| { crate::types::com_object::run_com(ret, args, SDT_DATE_TIME, 3); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_COM_OBJECT_FN_OBJ_RUN_OBJECT_METHOD, entry_name: class_com_object_fn_obj_run_object_method,
    name: "对象型方法", eg: "RunObjectMethod",
    explain: "执行本对象返回对象型数据的方法，如果失败将返回内容为空的对象，且紧跟其后执行“取错误”方法将返回非空文本",
    owner_type: OWNER_COM_OBJECT, state: CommandState(CommandState::ALLOW_APPEND_NEW_ARG.raw() | CommandState::OS_WIN.raw()),
    ret: DTP_COM_OBJECT, symbol: "krnln_fnObjRunObjectMethod",
    args: [
        edk::edk_arg!("方法名称", SDT_TEXT, ArgState::NONE, "本参数提供欲调用方法的名称"),
        edk::edk_arg!("参数数据", SDT_ALL, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_VAR_OR_OTHER.raw()), "本参数及本参数后的所有扩展参数提供调用方法所需要的所有数据。如果该方法不需要任何参数，请保持本参数为空"),
    ],
    body: |ret, args| { crate::types::com_object::run_com(ret, args, DTP_COM_OBJECT, 3); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_COM_OBJECT_FN_OBJ_CREATE_PIC_DISP_OBJ, entry_name: class_com_object_fn_obj_create_pic_disp_obj,
    name: "创建图片对象", eg: "CreatePicDispObj",
    explain: "为指定图片数据创建对应的 COM 图片对象，本对象中的原有内容将被释放。成功返回真，否则返回假",
    owner_type: OWNER_COM_OBJECT, ret: SDT_BOOL, symbol: "krnln_fnObjCreatePicDispObj",
    args: [edk::edk_arg!("图片数据", SDT_BIN, ArgState::NONE, "本参数提供欲用作创建图片对象的图片数据")],
    body: |ret, args| { crate::types::com_object::com_create_pic_disp_obj(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_COM_OBJECT_FN_OBJ_CREATE_FONT_DISP_OBJ,
    entry_name: class_com_object_fn_obj_create_font_disp_obj, name: "创建字体对象", eg: "CreateFontDispObj",
    explain: "为指定字体数据创建对应的 COM 字体对象，本对象中的原有内容将被释放。成功返回真，否则返回假",
    owner_type: OWNER_COM_OBJECT, ret: SDT_BOOL, symbol: "krnln_fnObjCreateFontDispObj",
    args: [edk::edk_arg!("字体数据", DTP_FONT, ArgState::NONE, "本参数提供欲用作创建字体对象的字体数据")],
    body: |ret, args| { crate::types::com_object::com_create_font_disp_obj(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_COM_OBJECT_FN_OBJ_GET_PIC, entry_name: class_com_object_fn_obj_get_pic, name: "取回图片",
    eg: "GetPic",
    explain: "如果本对象为 COM 图片对象，则取回其具体图片数据。成功返回图片数据字节集，失败返回空字节集",
    owner_type: OWNER_COM_OBJECT, ret: SDT_BIN, symbol: "krnln_fnObjGetPic",
    body: |ret, args| { crate::types::com_object::com_get_pic(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_COM_OBJECT_FN_OBJ_GET_FONT, entry_name: class_com_object_fn_obj_get_font, name: "取回字体",
    eg: "GetFont",
    explain: "如果本对象为 COM 字体对象，则取回其具体字体数据。如果失败，紧跟其后执行“取错误”方法将返回非空文本",
    owner_type: OWNER_COM_OBJECT, ret: DTP_FONT, symbol: "krnln_fnObjGetFont",
    body: |ret, args| { crate::types::com_object::com_get_font(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_COM_OBJECT_FN_GET_ERROR_TEXT, entry_name: class_com_object_fn_get_error_text, name: "取错误",
    eg: "GetErrorText",
    explain: "当读写对象属性、执行对象方法或取回字体时，紧跟该语句后执行本方法可以检查其是否执行成功。如果成功，本命令将返回空文本，如果失败，本命令将返回一个描述具体错误信息的非空文本",
    owner_type: OWNER_COM_OBJECT, ret: SDT_TEXT, symbol: "krnln_fnGetErrorText",
    body: |ret, args| { crate::types::com_object::com_get_error_text(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_COM_OBJECT_FN_VIEW_OBJ_INF, entry_name: class_com_object_fn_view_obj_inf, name: "查看",
    eg: "ViewObjInf",
    explain: "通过对话框的方式查看本对象的调用格式信息，便于编写相关程序",
    owner_type: OWNER_COM_OBJECT, state: CommandState(CommandState::DISABLED_IN_RELEASE.raw() | CommandState::OS_WIN.raw()),
    symbol: "krnln_fnViewObjInf",
    body: |ret, args| { crate::types::com_object::com_view_obj_inf(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_VARIANT_FN_VARIANT_COPY, entry_name: class_variant_fn_variant_copy, name: "复制", eg: "Copy",
    explain: "将另一变体型对象的内容复制到本对象，在复制前本对象必须为空",
    owner_type: OWNER_VARIANT,
    state: CommandState(CommandState::HIDDEN.raw() | CommandState::OBJECT_COPY.raw() | CommandState::OS_WIN.raw()),
    symbol: "krnln_fnVariantCopy",
    args: [edk::edk_arg!("欲复制的对象", DTP_VARIANT, ArgState::NONE, "本参数指定欲被复制的对象")],
    body: |ret, args| { crate::types::variant::variant_copy(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_VARIANT_FN_VARIANT_CLEAR, entry_name: class_variant_fn_variant_clear, name: "清除", eg: "Clear",
    explain: "将本对象的内容释放并清空。如果不调用本方法，则对象在退出其作用区域时会自动被释放。例如：假设对象存在于子程序局部变量中，当子程序调用退出时，该对象会被自动释放",
    owner_type: OWNER_VARIANT, state: CommandState(CommandState::OBJECT_FREE.raw() | CommandState::OS_WIN.raw()),
    symbol: "krnln_fnVariantClear",
    body: |ret, args| { crate::types::variant::variant_clear(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_VARIANT_FN_VARIANT_GET_TYPE, entry_name: class_variant_fn_variant_get_type, name: "取类型",
    eg: "GetType",
    explain: "取回当前变体型对象的数据类型",
    owner_type: OWNER_VARIANT, ret: local_type(OWNER_VARIANT_TYPE as u16), symbol: "krnln_fnVariantGetType",
    body: |ret, args| { crate::types::variant::variant_get_type(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_VARIANT_FN_VARIANT_GET_COUNT, entry_name: class_variant_fn_variant_get_count, name: "取数组成员数",
    eg: "GetElementCount",
    explain: "如果本对象中存放的是数组数据，执行本方法将返回其成员数目，如果不是数组数据，执行本方法将返回 -1 ",
    owner_type: OWNER_VARIANT, ret: SDT_INT, symbol: "krnln_fnVariantGetCount",
    body: |ret, args| { crate::types::variant::variant_get_count(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_VARIANT_FN_VARIANT_GET_TEXT, entry_name: class_variant_fn_variant_get_text, name: "取文本",
    eg: "GetText",
    explain: "返回本对象中或本对象数组成员中的文本数据，如果当前数据的数据类型不为文本型，将自动进行转换，如果转换失败将返回空文本",
    owner_type: OWNER_VARIANT, ret: SDT_TEXT, symbol: "krnln_fnVariantGetText",
    args: [edk::edk_arg!("成员索引", SDT_INT, ArgState::OPTIONAL, "如果当前对象内为数组型数据，且欲对数组内的某个成员进行操作，则可以在此参数中指定其引用索引值，该索引值从 1 开始。除开上述情况外，请省略本参数")],
    body: |ret, args| { crate::types::variant::variant_get_text(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_VARIANT_FN_VARIANT_GET_NUM, entry_name: class_variant_fn_variant_get_num, name: "取数值",
    eg: "GetNum",
    explain: "返回本对象中或本对象数组成员中的数值数据，如果当前数据的数据类型不为数值或错误值型，将自动进行转换，如果转换失败将返回 0 ",
    owner_type: OWNER_VARIANT, ret: SDT_DOUBLE, symbol: "krnln_fnVariantGetNum",
    args: [edk::edk_arg!("成员索引", SDT_INT, ArgState::OPTIONAL, "如果当前对象内为数组型数据，且欲对数组内的某个成员进行操作，则可以在此参数中指定其引用索引值，该索引值从 1 开始。除开上述情况外，请省略本参数")],
    body: |ret, args| { crate::types::variant::variant_get_num(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_VARIANT_FN_VARIANT_GET_BOOL, entry_name: class_variant_fn_variant_get_bool, name: "取逻辑值",
    eg: "GetBool",
    explain: "返回本对象中或本对象数组成员中的逻辑值数据，如果当前数据的数据类型不为逻辑型，将自动进行转换，如果转换失败将返回假",
    owner_type: OWNER_VARIANT, ret: SDT_BOOL, symbol: "krnln_fnVariantGetBool",
    args: [edk::edk_arg!("成员索引", SDT_INT, ArgState::OPTIONAL, "如果当前对象内为数组型数据，且欲对数组内的某个成员进行操作，则可以在此参数中指定其引用索引值，该索引值从 1 开始。除开上述情况外，请省略本参数")],
    body: |ret, args| { crate::types::variant::variant_get_bool(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_VARIANT_FN_VARIANT_GET_DATE, entry_name: class_variant_fn_variant_get_date, name: "取日期",
    eg: "GetDateTime",
    explain: "返回本对象中或本对象数组成员中的日期时间值数据，如果当前数据的数据类型不为日期时间型，将自动进行转换，如果转换失败将返回100年1月1日",
    owner_type: OWNER_VARIANT, ret: SDT_DATE_TIME, symbol: "krnln_fnVariantGetDate",
    args: [edk::edk_arg!("成员索引", SDT_INT, ArgState::OPTIONAL, "如果当前对象内为数组型数据，且欲对数组内的某个成员进行操作，则可以在此参数中指定其引用索引值，该索引值从 1 开始。除开上述情况外，请省略本参数")],
    body: |ret, args| { crate::types::variant::variant_get_date(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_VARIANT_FN_VARIANT_GET_OBJECT, entry_name: class_variant_fn_variant_get_object, name: "取对象",
    eg: "GetObject",
    explain: "返回本对象中或本对象数组成员中的COM对象型数据，如果当前数据的数据类型不为COM对象型，将返回空COM对象",
    owner_type: OWNER_VARIANT, ret: DTP_COM_OBJECT, symbol: "krnln_fnVariantGetObject",
    args: [edk::edk_arg!("成员索引", SDT_INT, ArgState::OPTIONAL, "如果当前对象内为数组型数据，且欲对数组内的某个成员进行操作，则可以在此参数中指定其引用索引值，该索引值从 1 开始。除开上述情况外，请省略本参数")],
    body: |ret, args| { crate::types::variant::variant_get_object(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_VARIANT_FN_VARIANT_GET_VARIANT, entry_name: class_variant_fn_variant_get_variant, name: "取变体型",
    eg: "GetVariant",
    explain: "返回本对象中或本对象数组成员中的变体型数据类型数据，如果当前数据的数据类型不为变体型，将自动进行转换",
    owner_type: OWNER_VARIANT, ret: DTP_VARIANT, symbol: "krnln_fnVariantGetVariant",
    args: [edk::edk_arg!("成员索引", SDT_INT, ArgState::OPTIONAL, "如果当前对象内为数组型数据，且欲对数组内的某个成员进行操作，则可以在此参数中指定其引用索引值，该索引值从 1 开始。除开上述情况外，请省略本参数")],
    body: |ret, args| { crate::types::variant::variant_get_variant(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_VARIANT_FN_VARIANT_SET, entry_name: class_variant_fn_variant_set, name: "赋值", eg: "set",
    explain: "设置本对象的内容，成功返回真，失败返回假",
    owner_type: OWNER_VARIANT, ret: SDT_BOOL, symbol: "krnln_fnVariantSet",
    args: [
        edk::edk_arg!("欲写入数据", SDT_ALL, ArgState(ArgState::OPTIONAL.raw() | ArgState::RECEIVE_ALL_TYPE.raw()), "参数值可以为文本、数值、逻辑值、日期时间值、COM对象型数据类型或者这些数据类型及“变体型”数据类型本身的数组形式。如果本参数被省略，则将对象清空"),
        edk::edk_arg!("成员索引", SDT_INT, ArgState::OPTIONAL, "如果当前对象内为数组型数据，且欲对数组内的某个成员进行操作，则可以在此参数中指定其引用索引值，该索引值从 1 开始。除开上述情况外，请省略本参数"),
    ],
    body: |ret, args| { crate::types::variant::variant_set(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_VARIANT_FN_VARIANT_CREATE_ARRAY, entry_name: class_variant_fn_variant_create_array,
    name: "创建数组", eg: "CreateArray",
    explain: "创建指定类型和指定成员数的空白数组，对象中的原有内容将被清空，成功返回真，失败返回假",
    owner_type: OWNER_VARIANT, ret: SDT_BOOL, symbol: "krnln_fnVariantCreateArray",
    args: [
        edk::edk_arg!("成员类型", SDT_INT, ArgState::NONE, "指定所创建数组成员的数据类型，为以下数值之一： 1: 字节型； 2: 短整数型； 3: 整数型； 4: 小数型； 5: 双精度小数型； 6: 文本型； 7: 逻辑型； 8: 日期型； 9: 对象型； 10: 变体型"),
        edk::edk_arg!("成员数目", SDT_INT, ArgState::NONE, "指定所创建数组成员的数目"),
    ],
    body: |ret, args| { crate::types::variant::variant_create_array(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_COM_OBJECT_FN_QUERY_INTERFACE, entry_name: class_com_object_fn_query_interface, name: "取接口",
    eg: "QueryInterface",
    explain: "获取指定对象或者OCX窗口组件中的指定接口，本对象中的原有内容将被释放。成功返回真，失败返回假",
    owner_type: OWNER_COM_OBJECT, ret: SDT_BOOL, symbol: "krnln_fnQueryInterface",
    args: [
        edk::edk_arg!("对象或窗口组件", SDT_ALL, ArgState::NONE, "本参数提供欲获取其接口对象的对象数据，其数据类型为以下之一：1、COM包装库封装出来的对象型数据类型； 2、核心支持库中的“对象”数据类型(即本数据类型)； 3、COM包装库封装出来的OCX窗口组件数据类型"),
        edk::edk_arg!("接口标志符", SDT_TEXT, ArgState::OPTIONAL, "可以在本参数中指定欲获取接口的具体名称或其全球唯一标志符(GUID)，如“IDataSourceControl”、{B62EE548-2B65-43BE-9F39-E2B71742578A}等。如果本参数被省略，则默认取出对象的基本接口"),
    ],
    body: |ret, args| { crate::types::com_object::com_query_interface(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_VARIANT_FN_SET_VARIANT_TYPE, entry_name: class_variant_fn_set_variant_type, name: "置类型",
    eg: "SetType",
    explain: "清除当前变体型对象中的原有内容，并改变它的数据类型，成功返回真，失败返回假",
    owner_type: OWNER_VARIANT, ret: SDT_BOOL, symbol: "krnln_fnSetVariantType",
    args: [edk::edk_arg!("欲设置的类型", local_type(OWNER_VARIANT_TYPE as u16), ArgState::NONE, "参数值提供欲设置的变体类型")],
    body: |ret, args| { crate::types::variant::variant_set_type(ret, args); },
}

edk::edk_raw_cmd! {
    const_name: CLASS_VARIANT_FN_VARIANT_GET_BIN, entry_name: class_variant_fn_variant_get_bin, name: "取字节集",
    eg: "GetBin",
    explain: "返回本对象中或本对象数组成员中的字节集数据，如果当前数据的数据类型不为字节集型，将自动进行转换，如果转换失败将返回空字节集",
    owner_type: OWNER_VARIANT, ret: SDT_BIN, symbol: "krnln_fnVariantGetBin",
    args: [edk::edk_arg!("成员索引", SDT_INT, ArgState::OPTIONAL, "如果当前对象内为数组型数据，且欲对数组内的某个成员进行操作，则可以在此参数中指定其引用索引值，该索引值从 1 开始。除开上述情况外，请省略本参数")],
    body: |ret, args| { crate::types::variant::variant_get_bin(ret, args); },
}
