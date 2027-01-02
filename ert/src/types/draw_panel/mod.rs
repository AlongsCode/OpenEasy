//! 数据类型 7「画板」 (DrawPanel) — Pure-Win32 2D GDI Drawing Surface (`type_id = 7 / 0x00010008`).
//!   16 ROP2 modes, 8-direction multi-stop gradients, UTF-8 `*W` `TextOutW`

use core::ffi::{c_char, c_void};
use core::mem::{transmute, zeroed};
use core::ptr;

use edk::abi::*;

use crate::types::type_ids::OWNER_DRAW_PANEL;

#[cfg(windows)]
use crate::runtime::image;
#[cfg(windows)]
use crate::runtime::ui_common::{
    apply_control_border, apply_lang_cnv_font, create_hbitmap_premul, create_window_utf8,
    draw_image_mode, ensure_window_class_registered, fire_unit_event_full,
    handle_container_reflect, resolve_back_color, set_blob_from_prop, w32, PropReader, PropWriter,
    ScopedHBitmap, ScopedHBrush, ScopedHDC, ScopedHFont, ScopedHPen, CLR_DEFAULT, CLR_INVALID,
};
#[cfg(windows)]
use crate::runtime::ui_host;

#[cfg(windows)]
pub(crate) mod draw_common;
mod commands;
#[cfg(windows)]
mod events;
#[cfg(windows)]
mod state;
#[cfg(all(test, windows))]
mod tests;

pub(crate) use commands::*;
#[cfg(windows)]
use draw_common::{
    capture_hdc_to_bmp24, create_draw_brush, create_draw_pen, create_scaled_draw_font,
    draw_picture_handle, fill_gradient_rect, format_printable_arg, gdi, map_draw_rop,
    normalize_rect, query_picture_handle_size, set_draw_unit,
};
#[cfg(windows)]
use events::*;
#[cfg(windows)]
use state::*;

static PROPERTIES: [UnitProperty; 25] = edk::edk_host_public_props![
    edk::edk_unit_prop!("边框", "border", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "无边框\0凹入式\0凸出式\0浅凹入式\0镜框式\0单线边框式\0"),
    edk::edk_unit_prop!("画板背景色", "BackColor", PropertyKind::COLOR_BACK, PropertyState::OS_WINDOWS, "注意如果“自动重画”属性为真，则不支持透明色"),
    edk::edk_unit_prop!("底图", "pic", PropertyKind::PIC, PropertyState::OS_WINDOWS, "本属性指定显示在画板背景上的图片"),
    edk::edk_unit_prop!("底图方式", "BackPicMode", PropertyKind::PICK_INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "如果设定了底图，本属性指定画板背景上底图的显示方式", "图片居左上\0图片平铺\0图片居中\0"),
    edk::edk_unit_prop!("自动重画", "AutoRedraw", PropertyKind::BOOL, PropertyState(PropertyState::GROUP_LINE.raw() | PropertyState::OS_WINDOWS.raw()), "如果本属性设置为真，系统将自动把所有在画板上进行的绘画操作的结果保存到内存中，当以后需要重画时，系统简单地把所保存的绘画结果复制到画板上，而不再产生“绘画”事件。采用本属性需要消耗一定数量的内存。另外，如果本属性为真且在底图方式为居中时调整画板尺寸，将无法保留以前的绘画数据"),
    edk::edk_unit_prop!("绘画单位", "unit", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "本属性指定绘画时所使用的单位，坐标系的 X 轴从左到右，Y 轴从上到下", "像素点\0 0.1毫米\0 0.01毫米\0 0.01英寸\0 0.001英寸\0 1/1440英寸\0"),
    edk::edk_unit_prop!("画笔类型", "PenStyle", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "空笔\0直线\0划线\0点线\0点划线\0双点划线\0内直线\0"),
    edk::edk_unit_prop!("画出方式", "DrawRop2", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "有关各种画出方式的说明为： 0、黑色：始终画出黑色；1、非或笔：或笔的相反；2、与非笔：背景色以及画笔反相二者共有颜色的组合；3、非复制笔：复制笔的相反；4、与笔非：画笔以及已有颜色反相二者共有颜色的组合；5、反转：已有颜色的反相；6、异或笔：画笔的颜色以及已有颜色的组合，只取其一；7、非与笔：与笔的相反；8、与笔：画笔和已有二者共有颜色的组合；9、非异或笔：异或笔的相反；10、无操作：原有保持不变。该设置实际上关闭画笔；11、或非笔：已有颜色与画笔颜色反相的组合；12、复制笔（缺省值）：画笔颜色；13、或笔非：画笔颜色与已有颜色的反相的组合；14、或笔：画笔颜色与已有颜色的组合；15、白色：始终画出白色", "黑色\0非或笔\0与非笔\0非复制笔\0与笔非\0反转\0异或笔\0非与笔\0与笔\0非异或笔\0无操作\0或非笔\0复制笔\0或笔非\0或笔\0白色\0"),
    edk::edk_unit_prop!("画笔粗细", "PenWidth", PropertyKind::INT, PropertyState::OS_WINDOWS, "使用现行绘画单位，如果为0，表示画笔的粗细为一个像素点。注意：当画笔类型为划线、点线、点划线、双点划线时，本属性无效，画笔宽度始终为一个像素点"),
    edk::edk_unit_prop!("画笔颜色", "PenColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("刷子类型", "BrushStyle", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "各种格式刷子将使用当前文本背景颜色作为刷子背景颜色", "空刷子\0颜色刷子\0右斜线\0直交叉线\0斜交叉线\0左斜线\0横线\0竖线\0 5%色点\0 10%色点\0 20%色点\0 25%色点\0 30%色点\0 40%色点\0 50%色点\0 60%色点\0 70%色点\0 75%色点\0 80%色点\0 90%色点\0浅色上对角线\0浅色下对角线\0深色上对角线\0深色下对角线\0宽上对角线\0宽下对角线\0浅色竖线\0浅色横线\0窄竖线\0窄横线\0深色竖线\0深色横线\0上对角虚线\0下对角虚线\0横虚线\0竖虚线\0小纸屑\0大纸屑\0之字形\0波浪线\0对角砖形\0横向砖形\0纺织物\0方格呢\0草皮\0虚格线\0点式菱形\0瓦形\0棚架\0球体\0小网格\0大网格\0小棋盘\0大棋盘\0空心菱形\0实心菱形\0"),
    edk::edk_unit_prop!("刷子颜色", "BrushColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("文本颜色", "TextColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("文本背景颜色", "TextBackColor", PropertyKind::COLOR_TRANS, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("字体", "font", PropertyKind::FONT, PropertyState(PropertyState::GROUP_LINE.raw() | PropertyState::OS_WINDOWS.raw()), ""),
    edk::edk_unit_prop!("画板宽度", "width", PropertyKind::INT, PropertyState(PropertyState::READ_ONLY.raw() | PropertyState::OS_WINDOWS.raw()), "本属性提供了目前画板的宽度，使用现行绘画单位。属性值等于“画板”窗口组件的用户区域宽度"),
    edk::edk_unit_prop!("画板高度", "height", PropertyKind::INT, PropertyState(PropertyState::READ_ONLY.raw() | PropertyState::OS_WINDOWS.raw()), "本属性提供了目前画板的高度，使用现行绘画单位。属性值等于“画板”窗口组件的用户区域高度"),
];

static EVENTS: [EventInfo2; 1] = [
    edk::edk_event2!("绘画", "当画板中的全部或一部分区域需要被重新绘制时即产生此事件。用户程序在响应此事件期间在画板上所进行的任何绘制操作均被限制在“需重画区”参数所指定的区域内", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("重画区左边", "本参数提供目前画板中需要更新的矩形区域的左边，使用现行绘画单位，用作提高绘画速度，一般情况下可以不处理", EventArgState::NONE, SDT_INT),
        edk::edk_event_arg2!("重画区上边", "本参数提供目前画板中需要更新的矩形区域的顶边，使用现行绘画单位，用作提高绘画速度，一般情况下可以不处理", EventArgState::NONE, SDT_INT),
        edk::edk_event_arg2!("重画区右边", "本参数提供目前画板中需要更新的矩形区域的右边，使用现行绘画单位，用作提高绘画速度，一般情况下可以不处理", EventArgState::NONE, SDT_INT),
        edk::edk_event_arg2!("重画区下边", "本参数提供目前画板中需要更新的矩形区域的底边，使用现行绘画单位，用作提高绘画速度，一般情况下可以不处理", EventArgState::NONE, SDT_INT),
    ], SDT_NULL),
];

#[cfg(windows)]
pub(crate) const DRAW_PANEL_KIND_TAG: u32 = 0x4B00_0007;

// 2. Binary Property Struct (`CPIDrawPanel v1` Exact Wire Layout)

#[cfg(windows)]
#[derive(Clone, Debug, PartialEq, Eq)]
struct DrawPanelProps {
    border: i32,
    back_color: u32,
    pic: Vec<u8>,
    back_pic_mode: i32,
    auto_redraw: i32,
    unit: i32,
    pen_style: i32,
    draw_rop2: i32,
    pen_width: i32,
    pen_color: u32,
    brush_style: i32,
    brush_color: u32,
    text_color: u32,
    text_back_color: u32,
    font: Vec<u8>,
}

#[cfg(windows)]
impl Default for DrawPanelProps {
    fn default() -> Self {
        Self {
            border: 0,
            back_color: CLR_DEFAULT,
            pic: Vec::new(),
            back_pic_mode: 1,
            auto_redraw: 0,
            unit: 0,
            pen_style: 1,
            draw_rop2: 12,
            pen_width: 0,
            pen_color: 0,
            brush_style: 1,
            brush_color: 0x00FF_FFFF,
            text_color: 0,
            text_back_color: CLR_DEFAULT,
            font: Vec::new(),
        }
    }
}

#[cfg(windows)]
impl DrawPanelProps {
    fn reset(&mut self) {
        *self = Self::default();
    }

    fn load(&mut self, data: *const u8, size: i32) -> bool {
        self.reset();
        if data.is_null() || size <= 0 {
            return true;
        }
        let mut rd = unsafe { PropReader::from_raw(data, size) };
        let Some(ver) = rd.read_u32() else {
            self.reset();
            return false;
        };
        if ver > 1 {
            self.reset();
            return false;
        }
        if let Some(v) = rd.read_i32() {
            self.border = v;
        }
        if let Some(v) = rd.read_u32() {
            self.back_color = v;
        }
        if let Some(v) = rd.read_i32() {
            self.back_pic_mode = v;
        }
        if let Some(v) = rd.read_i32() {
            self.auto_redraw = v;
        }
        if let Some(v) = rd.read_i32() {
            self.unit = v;
        }
        if let Some(v) = rd.read_i32() {
            self.pen_style = v;
        }
        if let Some(v) = rd.read_i32() {
            self.draw_rop2 = v;
        }
        if let Some(v) = rd.read_i32() {
            self.pen_width = v;
        }
        if let Some(v) = rd.read_u32() {
            self.pen_color = v;
        }
        if let Some(v) = rd.read_i32() {
            self.brush_style = v;
        }
        if let Some(v) = rd.read_u32() {
            self.brush_color = v;
        }
        if let Some(v) = rd.read_u32() {
            self.text_color = v;
        }
        if let Some(v) = rd.read_u32() {
            self.text_back_color = v;
        }
        if let Some(b) = rd.read_blob() {
            self.font = b;
        }
        if let Some(b) = rd.read_blob() {
            self.pic = b;
        }
        if !rd.is_ok() {
            self.reset();
            return false;
        }
        true
    }

    fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(1);
        wr.write_i32(self.border);
        wr.write_u32(self.back_color);
        wr.write_i32(self.back_pic_mode);
        wr.write_i32(self.auto_redraw);
        wr.write_i32(self.unit);
        wr.write_i32(self.pen_style);
        wr.write_i32(self.draw_rop2);
        wr.write_i32(self.pen_width);
        wr.write_u32(self.pen_color);
        wr.write_i32(self.brush_style);
        wr.write_u32(self.brush_color);
        wr.write_u32(self.text_color);
        wr.write_u32(self.text_back_color);
        wr.write_blob(&self.font);
        wr.write_blob(&self.pic);
    }
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = DrawPanel,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => {
                    Some(transmute::<PfnCreateUnit, PfnInterface>(create_draw_panel))
                }
                InterfaceId::NOTIFY_PROPERTY_CHANGED => {
                    Some(transmute::<PfnNotifyPropertyChanged, PfnInterface>(
                        notify_property_changed_draw_panel,
                    ))
                }
                InterfaceId::GET_PROPERTY_DATA => {
                    Some(transmute::<PfnGetPropertyData, PfnInterface>(
                        get_property_data_draw_panel,
                    ))
                }
                InterfaceId::GET_ALL_PROPERTY_DATA => {
                    Some(transmute::<PfnGetAllPropertyData, PfnInterface>(
                        get_all_property_data_draw_panel,
                    ))
                }
                InterfaceId::LANG_CNV => {
                    Some(transmute::<PfnLangCnv, PfnInterface>(lang_cnv_draw_panel))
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(OWNER_DRAW_PANEL);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("画板"),
    eg_name: edk::cstr!("DrawPanel"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::CONTAINER.raw() | DataTypeState::DEFAULT_NO_TAB_STOP.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 1020,
    event_count: 1,
    event_begin: EVENTS.as_ptr(),
    property_count: 25,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
