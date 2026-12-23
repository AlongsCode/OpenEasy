//! 数据类型 1「Excel工作簿」 (ExcelWorkbooks)

use edk::abi::*;

static CMDS_INDEX: [i32; 25] = [6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30];

static PROPERTIES: [UnitProperty; 38] = edk::edk_host_public_props![
    edk::edk_unit_prop!("内容", "Content", PropertyKind::TEXT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置当前单元格的内容。当前单元格由属性“首单元格”“尾单元格”指定。"),
    edk::edk_unit_prop!("内容格式", "SetNumberFormatLocal", PropertyKind::TEXT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置当前单元格数值内容的显示格式，具体格式请参见Excel VBA帮助文件（关键词为NumberFormatLocal）"),
    edk::edk_unit_prop!("表格名", "SheetName", PropertyKind::TEXT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置当前选定的表格的名称"),
    edk::edk_unit_prop!("表格序号", "SheetID", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置当前选定或待选定的表格的序号。第一个表格序号为1，后面依次递增。"),
    edk::edk_unit_prop!("表格数量", "SheetsCount", PropertyKind::INT, PropertyState(PropertyState::READ_ONLY.raw() | PropertyState::OS_WINDOWS.raw()), "返回工作簿中表格的数量"),
    edk::edk_unit_prop!("背景图", "BackgroundPicture", PropertyKind::TEXT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "设置背景图的图片文件名，注意：该属性为只写属性"),
    edk::edk_unit_prop!("默认宽度", "DefaultWidth", PropertyKind::DOUBLE, PropertyState(PropertyState::READ_ONLY.raw() | PropertyState::OS_WINDOWS.raw()), "返回或者设置指定工作表所有列的标准列宽（默认值）"),
    edk::edk_unit_prop!("默认高度", "DefaultHeight", PropertyKind::DOUBLE, PropertyState(PropertyState::READ_ONLY.raw() | PropertyState::OS_WINDOWS.raw()), "返回指定工作表所有列的标准高度（默认值）"),
    edk::edk_unit_prop!("首单元格", "RangeFirst", PropertyKind::TEXT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置首单元格位置，例如\"A1\"表示第一列第一行，\"B6\"表示第二列第六行。注意：如果要读、写或设置单元格，必须先设置首单元格和尾单元格的位置，且首单元格必须在尾单元格前设置。首单元格和尾单元格之间的区域组成当前设定的单元格范围，该范围将是一些后续操作的操作目标。"),
    edk::edk_unit_prop!("尾单元格", "RangeLast", PropertyKind::TEXT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置首单元格位置，例如\"A1\"表示第一列第一行，\"B6\"表示第二列第六行。注意：如果要读、写或设置单元格，必须先设置首单元格和尾单元格的位置，且首单元格必须在尾单元格前设置。首单元格和尾单元格之间的区域组成当前设定的单元格范围，该范围将是一些后续操作的操作目标。"),
    edk::edk_unit_prop!("是否缩进", "AddIndent", PropertyKind::BOOL, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置单元格是否缩进"),
    edk::edk_unit_prop!("缩进量", "IndentLevel", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置单元格的缩进量，可为从 0 至 15 的整数"),
    edk::edk_unit_prop!("水平对齐方式", "HorizontalAlignment", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置水平对齐方式，该整数为以下常量值之一：-4108、#水平居中；7、#水平跨列居中；-4117、#水平分散对齐；5、#水平填充 ；1、#水平常规对齐；-4130、#水平两端对齐；-4131 、#水平居左；-4152、#水平居右；"),
    edk::edk_unit_prop!("垂直对齐方式", "VerticalAlignment", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置水平对齐方式，该整数为以下常量值之一：-4107、#垂直靠下；-4108、#垂直居中；-4117、#垂直分散对齐；-4130、#垂直两端对齐；-4160、#垂直靠上"),
    edk::edk_unit_prop!("是否适应列宽", "ShrinkToFit", PropertyKind::BOOL, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置单元格是否自动适应列宽"),
    edk::edk_unit_prop!("是否自动换行", "WrapText", PropertyKind::BOOL, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置单元格是否自动换行"),
    edk::edk_unit_prop!("阅读顺序", "ReadingOrder", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置单元格的阅读顺序，该整数为以下常量值之一：-5002、#按内容;-5003、#从左到右;-5004、#从右到左;"),
    edk::edk_unit_prop!("列宽", "ColumnWidth", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置单元格列宽"),
    edk::edk_unit_prop!("行高", "RowHeight", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置单元格行高"),
    edk::edk_unit_prop!("字体", "FONT", PropertyKind::INT, PropertyState(PropertyState::GROUP_LINE.raw() | PropertyState::READ_ONLY.raw() | PropertyState::OS_WINDOWS.raw()), "注意：该属性不可读写"),
    edk::edk_unit_prop!("字体加粗", "Bold", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置单元格字体是否为粗"),
    edk::edk_unit_prop!("字体颜色", "RGBColor", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置单元格字体颜色"),
    edk::edk_unit_prop!("字体倾斜", "Italic", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置单元格字体是否倾斜"),
    edk::edk_unit_prop!("字体名", "FontName", PropertyKind::TEXT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置单元格字体名"),
    edk::edk_unit_prop!("字体阴影", "Shadow", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置单元格字体阴影"),
    edk::edk_unit_prop!("字体大小", "FontSize", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置单元格字体大小"),
    edk::edk_unit_prop!("字体穿透线", "Strikethrough", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置单元格字体是否使用穿透线"),
    edk::edk_unit_prop!("字体下标", "Subscript", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置单元格字体是否使用下标"),
    edk::edk_unit_prop!("字体上标", "Superscript", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置单元格字体是否使用上标"),
    edk::edk_unit_prop!("字体下标线", "Underline", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置单元格字体下标线"),
];

unsafe extern "system" fn create_unit(
    _all_data: *mut Byte,
    _all_data_size: i32,
    style: Dword,
    parent_wnd: Handle,
    id: u32,
    _menu: Handle,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    win_form_id: Dword,
    unit_id: Dword,
    _design_wnd: Handle,
    in_design_mode: Bool,
) -> HUnit {
    crate::runtime::create_unit_window(
        crate::runtime::UnitKind::ExcelWorkbooks,
        style,
        parent_wnd,
        id,
        x,
        y,
        cx,
        cy,
        win_form_id,
        unit_id,
        in_design_mode,
    )
}

unsafe extern "system" fn get_all_property_data(_h_unit: HUnit) -> Handle {
    core::ptr::null_mut()
}

unsafe extern "system" fn notify_property_changed(
    h_unit: HUnit,
    property_index: i32,
    property_value: *mut UnitPropertyValue,
    tip_text: *mut *mut core::ffi::c_char,
) -> Bool {
    if !tip_text.is_null() {
        *tip_text = core::ptr::null_mut();
    }
    let state = crate::runtime::find_state_by_hunit(h_unit);
    if state.is_null() {
        return 0;
    }
    match &mut *state {
        crate::runtime::UnitState::ExcelWorkbooks(wb) => {
            wb.set_property(property_index, property_value)
        }
        _ => 0,
    }
}

unsafe extern "system" fn get_property_data(
    h_unit: HUnit,
    property_index: i32,
    property_value: *mut UnitPropertyValue,
) -> Bool {
    let state = crate::runtime::find_state_by_hunit(h_unit);
    if state.is_null() {
        return 0;
    }
    match &*state {
        crate::runtime::UnitState::ExcelWorkbooks(wb) => {
            wb.get_property(property_index, property_value)
        }
        _ => 0,
    }
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = eexcel2000,
    eg = ExcelWorkbooks,
    |id| {
        match id {
            InterfaceId::CREATE_UNIT => Some(core::mem::transmute::<PfnCreateUnit, PfnInterface>(create_unit)),
            InterfaceId::NOTIFY_PROPERTY_CHANGED => Some(core::mem::transmute::<PfnNotifyPropertyChanged, PfnInterface>(notify_property_changed)),
            InterfaceId::GET_ALL_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetAllPropertyData, PfnInterface>(get_all_property_data)),
            InterfaceId::GET_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetPropertyData, PfnInterface>(get_property_data)),
            _ => None,
        }
    }
}

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("Excel工作簿"),
    eg_name: edk::cstr!("ExcelWorkbooks"),
    explain: edk::cstr!("本对象用来操作工作簿、行列等Excel中常见操作"),
    cmd_count: 25,
    cmds_index: CMDS_INDEX.as_ptr(),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::FUNCTION_PROVIDER.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 2002,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 38,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
