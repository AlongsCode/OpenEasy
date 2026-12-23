//! 数据类型 1「Word文档集」 (WordDocuments)

use edk::abi::*;

static CMDS_INDEX: [i32; 21] = [5, 6, 7, 8, 9, 10, 11, 12, 32, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24];

static PROPERTIES: [UnitProperty; 65] = edk::edk_host_public_props![
    edk::edk_unit_prop!("文档数量", "DocumentsCount", PropertyKind::INT, PropertyState(PropertyState::READ_ONLY.raw() | PropertyState::OS_WINDOWS.raw()), "文档集中文档的数量"),
    edk::edk_unit_prop!("文档索引", "DocumentsIndex", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "文档在文档集中的索引，注意：不可读，只可写"),
    edk::edk_unit_prop!("内容", "Content", PropertyKind::TEXT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "当前选定区的内容"),
    edk::edk_unit_prop!("内容总长度", "FullContentLength", PropertyKind::INT, PropertyState(PropertyState::READ_ONLY.raw() | PropertyState::OS_WINDOWS.raw()), "选定区内容的总长度"),
    edk::edk_unit_prop!("首选定", "SelectionStart", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "选定区起始字符的位置"),
    edk::edk_unit_prop!("尾选定", "SelectionEnd", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "选定区结束字符的位置"),
    edk::edk_unit_prop!("字体", "FONT", PropertyKind::INT, PropertyState(PropertyState::GROUP_LINE.raw() | PropertyState::READ_ONLY.raw() | PropertyState::OS_WINDOWS.raw()), "注意：该属性不可读写"),
    edk::edk_unit_prop!("大写格式", "AllCaps", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "如果为真，则字体设置为全部大写字母格式。返回1、#真；-1、#真；0、假；9999999、#没定义（当返回值既可为 真 也可为 假 时取该值）。该属性可设置为 真或假"),
    edk::edk_unit_prop!("字体动态效果", "Animation", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "应用于字体的动态效果，为以下 WdAnimation 常量之一：0、#无效果；1、#拉斯维加斯灯光；2、#闪烁背景；3、#火花文本；4、#黑蚂蚁；5、#红蚂蚁；6、#闪光；"),
    edk::edk_unit_prop!("字体加粗", "FontBold", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "设置字体或范围的格式为加粗格式，返回1、#真；-1、#真；0、假；9999999、#没定义（当返回值既可为 真 也可为 假 时取该值）。该属性可设置为 真或假"),
    edk::edk_unit_prop!("字体颜色", "FontColor", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "24 位RGB颜色"),
    edk::edk_unit_prop!("双删除线", "DoubleStrikeThrough", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "字体是否使用双删除线格式，返回1、#真；-1、#真；0、假；9999999、#没定义（当返回值既可为 真 也可为 假 时取该值）。该属性可设置为 真或假"),
    edk::edk_unit_prop!("着重号", "EmphasisMark", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "字符或指定的字符串的着重号。可取下列 WdEmphasisMark(参阅Word开发文档)常量之一：0、#无；1、#圆圈；2、#逗点；3、#顶圆圈；4、#底圆圈；"),
    edk::edk_unit_prop!("阳文", "Emboss", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "指定字体的格式设为阳文，返回1、#真；-1、#真；0、假；9999999、#没定义（当返回值既可为 真 也可为 假 时取该值）。该属性可设置为 真或假"),
    edk::edk_unit_prop!("阴文", "Engrave", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "字体的格式是否为阴文，返回1、#真；-1、#真；0、假；9999999、#没定义（当返回值既可为 真 也可为 假 时取该值）。该属性可设置为 真或假"),
    edk::edk_unit_prop!("字体隐藏", "Hidden", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "字体的格式是否使用隐藏文本。返回1、#真；-1、#真；0、假；9999999、#没定义（当返回值既可为 真 也可为 假 时取该值）。该属性可设置为 真或假"),
    edk::edk_unit_prop!("倾斜", "Italic", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "字体是否倾斜，返回1、#真；-1、#真；0、假；9999999、#没定义（当返回值既可为 真 也可为 假 时取该值）。该属性可设置为 真或假"),
    edk::edk_unit_prop!("最小字号", "Kerning", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "Word 根据字号调整字间距时的最小字号"),
    edk::edk_unit_prop!("字体名", "FontName", PropertyKind::TEXT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "字体的名称，例如\"宋体\""),
    edk::edk_unit_prop!("字体大小", "FontSize", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "字体的大小"),
    edk::edk_unit_prop!("东亚字体名", "NameFarEast", PropertyKind::TEXT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "一种东亚字体名称"),
    edk::edk_unit_prop!("空心", "Outline", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "字体格式是否为镂空，返回1、#真；-1、#真；0、假；9999999、#没定义（当返回值既可为 真 也可为 假 时取该值）。该属性可设置为 真或假"),
    edk::edk_unit_prop!("文字位置", "TextPosition", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置相对于基线的文字的位置（以磅为单位）。如果返回值为正数则提升文字，返回值为负数则降低文字"),
    edk::edk_unit_prop!("字体缩放比", "Scaling", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "用于字体的缩放比例。本属性水平拉长或压缩文字，根据与当前字体大小的一定比例（缩放范围从 1 到 600）进行缩放"),
    edk::edk_unit_prop!("阴影", "Shadow", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "字体格式是否带阴影，返回1、#真；-1、#真；0、假；9999999、#没定义（当返回值既可为 真 也可为 假 时取该值）。该属性可设置为 真或假"),
    edk::edk_unit_prop!("小写字母", "SmallCaps", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "字体是否为小型大写字母，返回1、#真；-1、#真；0、假；9999999、#没定义（当返回值既可为 真 也可为 假 时取该值）。该属性可设置为 真或假"),
    edk::edk_unit_prop!("字符间距", "Spacing", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "字符间距（以磅为单位）"),
    edk::edk_unit_prop!("删除线", "StrikeThrough", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "字体为是否有删除线，返回1、#真；-1、#真；0、假；9999999、#没定义（当返回值既可为 真 也可为 假 时取该值）。该属性可设置为 真或假"),
    edk::edk_unit_prop!("下标", "Subscript", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "字体是否有下标，返回1、#真；-1、#真；0、假；9999999、#没定义（当返回值既可为 真 也可为 假 时取该值）。该属性可设置为 真或假"),
    edk::edk_unit_prop!("上标", "Superscript", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "字体是否有上标。返回1、#真；-1、#真；0、假；9999999、#没定义（当返回值既可为 真 也可为 假 时取该值）。该属性可设置为 真或假"),
    edk::edk_unit_prop!("下划线", "UnderLine", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置字体或区域所设置的下划线的类型。为以下 WdUnderline 常量之一：0、#无；1、#单下划线；2、#文字线；3、#双下划线；4、#点式下划线；6、#粗下划线；7、#冲撞线；9、#点冲撞线；10、#点点冲撞线；11、#波浪线；27、#重波浪线；20、#重点线；23、#重冲撞线；25、#重冲撞点线；26、#重冲撞点点线；39、#长冲撞线；55、#重长冲撞线；43、#双波浪线；"),
    edk::edk_unit_prop!("下划线颜色", "UnderLineColor", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "下划线的 24 位RGB颜色"),
    edk::edk_unit_prop!("对齐方式", "Alignment", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置指定段落的对齐方式。可选下列 WdParagraphAlignment 常量之一：0、#居左；1、#居中；2、#居右；3、#两端对齐；4、#分散对齐；5、#两端居中对齐；7、#两端居上对齐；8、#两端居下对齐；"),
    edk::edk_unit_prop!("页面设置", "PageSetup", PropertyKind::INT, PropertyState(PropertyState::GROUP_LINE.raw() | PropertyState::READ_ONLY.raw() | PropertyState::OS_WINDOWS.raw()), "注意：该属性不可读写"),
    edk::edk_unit_prop!("下页边距", "BottomMargin", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "下页边距，即页底边与正文文本边界之间的距离（以磅为单位）"),
    edk::edk_unit_prop!("行字符数", "CharsLine", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "文档网格中每行的字符数"),
    edk::edk_unit_prop!("首页送纸盒", "FirstPageTray", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "文档首节或首页的送纸盒，为以下WdPaperTray 常量之一：0、#默认纸盒；1、#wdPrinterUpperBin；1、#wdPrinterOnlyBin；2、#wdPrinterLowerBin；3、#wdPrinterMiddleBin；4、#wdPrinterManualFeed；5、#wdPrinterEnvelopeFeed；6、#wdPrinterManualEnvelopeFeed；7、#wdPrinterAutomaticSheetFeed；8、#wdPrinterTractorFeed；9、#wdPrinterSmallFormatBin；10、#wdPrinterLargeFormatBin；11、#wdPrinterLargeCapacityBin；14、#wdPrinterPaperCassette；15、#wdPrinterFormSource；"),
    edk::edk_unit_prop!("其他页送纸盒", "OtherPageTray", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "用于文档或某节除了第一页的其他所有页的送纸盒，取值范围同上一属性\"首页送纸盒\"一样"),
    edk::edk_unit_prop!("页脚距离", "FooterDistance", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "下页边距，即页脚与页底边之间的距离（以磅为单位）"),
    edk::edk_unit_prop!("额外页边距", "Gutter", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "文档或节的每一页的额外页边距的大小（以磅为单位），以备装订需要"),
    edk::edk_unit_prop!("装订线位置", "GutterPos", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "在文档哪一侧显示装订线。为以下常量之一：0、#左边；1、#顶边；2、#右边；"),
    edk::edk_unit_prop!("装订线风格", "GutterStyle", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "是否对从右向左语言或从左向右语言使用装订线，为以下常量之一：-10、#Latin（拉丁)；2、#Bidi(印度)；"),
    edk::edk_unit_prop!("页眉距离", "HeaderDistance", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "页眉与页面顶边之间的距离（以磅为单位）"),
    edk::edk_unit_prop!("版式模式", "LayoutMode", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "当前文档的版式模式，为以下常量之一：0、#无网格；1、#指定行网格；2、#指定行网格和字符网格；3、文字对齐字符网格；"),
    edk::edk_unit_prop!("左边界距离", "LeftMargin", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "页左边与正文文本左边界之间的距离（以磅为单位）"),
    edk::edk_unit_prop!("右边界距离", "RightMargin", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "正文文字右边界与页面右边之间的距离（以磅为单位）"),
    edk::edk_unit_prop!("顶边界距离", "TopMargin", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "页上边与正文文字上边之间的距离（以磅为单位）"),
    edk::edk_unit_prop!("页行数", "LinesPage", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "文档网格中每页的行数"),
    edk::edk_unit_prop!("边距相等", "MirrorMargins", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::HIDDEN.raw() | PropertyState::OS_WINDOWS.raw()), "封面页的内部边距是否都相等，并且外部边距也相等"),
    edk::edk_unit_prop!("页面方向", "Orientation", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "页面方向，为以下常量之一：0、#横向；1、#纵向"),
    edk::edk_unit_prop!("页高", "PageHeight", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "页高（以磅为单位）"),
    edk::edk_unit_prop!("页宽", "PageWidth", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "页宽（以磅为单位）"),
    edk::edk_unit_prop!("纸张大小", "PaperSize", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "纸张大小，为以下WdPaperSize常量之一：0、#wdPaper10x14；1、#wdPaper11x17；2、#wdPaperLetter；3、#wdPaperLetterSmall；4、#wdPaperLegal；5、#wdPaperExecutive；6、#wdPaperA3；7、#wdPaperA4；8、#wdPaperA4Small；9、#wdPaperA5；10、#wdPaperB4；11、#wdPaperB5；12、#wdPaperCSheet；13、#wdPaperDSheet；14、#wdPaperESheet；15、#wdPaperFanfoldLegalGerman；16、#wdPaperFanfoldStdGerman；17、#wdPaperFanfoldUS；18、#wdPaperFolio；19、#wdPaperLedger；20、#wdPaperNote；21、#wdPaperQuarto；22、#wdPaperStatement；23、#wdPaperTabloid；24、#wdPaperEnvelope9；25、#wdPaperEnvelope10；26、#wdPaperEnvelope11；27、#wdPaperEnvelope12；28、#wdPaperEnvelope14；29、#wdPaperEnvelopeB4；30、#wdPaperEnvelopeB5；31、#wdPaperEnvelopeB6；32、#wdPaperEnvelopeC3；33、#wdPaperEnvelopeC4；34、#wdPaperEnvelopeC5；35、#wdPaperEnvelopeC6；36、#wdPaperEnvelopeC65；37、#wdPaperEnvelopeDL；38、#wdPaperEnvelopeItaly；39、#wdPaperEnvelopeMonarch；40、#wdPaperEnvelopePersonal；41、#wdPaperCustom；"),
    edk::edk_unit_prop!("阅读顺序", "SectionDirection", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "指定节的阅读顺序和对齐方式，为以下常量之一：0、#从右到走；1、#从左到右"),
    edk::edk_unit_prop!("分节符类型", "SectionStart", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "特定的 PageSetup 对象的分节符类型，为以下常量之一：0、#连续的；1、#新列；2、#新页；3、偶数页；4、奇数页；"),
    edk::edk_unit_prop!("打印两页", "TwoPagesOnOne", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "指定文档的两页是否打印在同一张纸中"),
    edk::edk_unit_prop!("垂直对齐方式", "VerticalAlignment", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "文档或节中每一页文本或表格中一个或多个单元格的垂直对齐方式，为以下常量之一：0、#顶部；1、#中间；2、#合适位置；3、#底部；"),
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
        crate::runtime::UnitKind::WordDocuments,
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
        crate::runtime::UnitState::WordDocuments(docs) => {
            docs.set_property(property_index, property_value)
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
    match &mut *state {
        crate::runtime::UnitState::WordDocuments(docs) => {
            docs.get_property(property_index, property_value)
        }
        _ => 0,
    }
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = eword2000,
    eg = WordDocuments,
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
    name: edk::cstr!("Word文档集"),
    eg_name: edk::cstr!("WordDocuments"),
    explain: edk::cstr!("本对象用来操作Word文档集、Word文档及Word选定"),
    cmd_count: 21,
    cmds_index: CMDS_INDEX.as_ptr(),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::FUNCTION_PROVIDER.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 3002,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 65,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
