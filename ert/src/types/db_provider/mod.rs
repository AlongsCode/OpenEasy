//! 数据类型 43「数据库提供者」 (DBProvider, `type_id = 43 / 0x0001002C`)
//! 11 properties (8 host + 3 custom), 0 events, 0 methods.

#[cfg(windows)]
use core::mem::transmute;

use edk::abi::*;

#[cfg(windows)]
mod props;
#[cfg(windows)]
mod provider;
#[cfg(windows)]
mod unit;
#[cfg(all(test, windows))]
mod tests;

static PROPERTIES: [UnitProperty; 11] = edk::edk_host_public_props![
    edk::edk_unit_prop!("数据库文件名", "dbfile", PropertyKind::FILE_NAME, PropertyState::OS_WINDOWS, "", "请输入数据库文件的名称：\0数据库文件 (*.edb)|*.edb\0edb\00"),
    edk::edk_unit_prop!("字节集字段处理", "BinMode", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "本属性指定对字节集类型字段的处理方式", "跳过\0视为图片数据\0视为字节集数据\0"),
    edk::edk_unit_prop!("数据库密码", "Password", PropertyKind::TEXT, PropertyState::OS_WINDOWS, "本属性提供访问数据库时所需要的密码"),
];

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = DBProvider,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => {
                    Some(transmute::<PfnCreateUnit, PfnInterface>(unit::create_dbprovider))
                }
                InterfaceId::NOTIFY_PROPERTY_CHANGED => {
                    Some(transmute::<PfnNotifyPropertyChanged, PfnInterface>(
                        unit::notify_property_changed_dbprovider,
                    ))
                }
                InterfaceId::GET_ALL_PROPERTY_DATA => {
                    Some(transmute::<PfnGetAllPropertyData, PfnInterface>(
                        unit::get_all_property_data_dbprovider,
                    ))
                }
                InterfaceId::GET_PROPERTY_DATA => {
                    Some(transmute::<PfnGetPropertyData, PfnInterface>(
                        unit::get_property_data_dbprovider,
                    ))
                }
                InterfaceId::LANG_CNV => {
                    Some(transmute::<PfnLangCnv, PfnInterface>(unit::lang_cnv_dbprovider))
                }
                _ => None,
            }
        }
        #[cfg(not(windows))]
        {
            let _ = id;
            None
        }
    }
}

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(43);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("数据库提供者"),
    eg_name: edk::cstr!("DBProvider"),
    explain: edk::cstr!("数据库提供者用作为数据源提供对数据库的存取操作。它使用数据库作为数据的存储仓库，不支持以下数据操作接口：\r\n1、置行高； 2、置类型； 3、置文本色； 4、置背景色； 5、置字体名； 6、置字体尺寸； 7、置字体属性； 8、置边距； 9、置文本输入格式； 10、置对齐方式； 11、置密码方式； 12、合并； 13、分解； 14、加线条； 15、删线条； 16、初始尺寸时同时改变列数； 17、在中间插入行； 18、插入列； 19、删除列。\r\n如果想对数据进行以上操作，应该先将数据通过数据源导出到通用提供者中"),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::FUNCTION_PROVIDER.raw() | DataTypeState::OS_WIN.raw() | 0x40000u32),
    unit_bmp_id: 1146,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 11,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
