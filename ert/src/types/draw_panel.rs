//! 数据类型 7「画板」 (DrawPanel) — Pure-Win32 2D GDI Drawing Surface (`type_id = 7 / 0x00010008`).
//!   16 ROP2 modes, 8-direction multi-stop gradients, UTF-8 `*W` `TextOutW`

use core::ffi::{c_char, c_void};
use core::mem::{transmute, zeroed};
use core::ptr;

use edk::abi::*;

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

// 1. Shared Pure-Win32 2D Drawing Infrastructure (`pub(crate) mod draw_common`)
//    Consumed by both `draw_panel.rs` (`[7] 画板`) and `printer.rs` (`[32] 打印机`).

#[cfg(windows)]
pub(crate) mod draw_common {
    use core::ffi::{c_char, c_void, CStr};
    use core::mem::size_of;
    use core::ptr;

    use edk::abi::*;

    use crate::runtime::datetime;
    use crate::runtime::image::{self, ImageRgba};
    use crate::runtime::ui_common::{
        create_hbitmap_premul, decode_utf8_or_gbk, w32, ScopedHBitmap, ScopedHDC,
    };
    use crate::runtime::value;

    #[allow(dead_code, non_camel_case_types, non_snake_case, clashing_extern_declarations)]
    pub(crate) mod gdi {
        use super::*;

        pub const MM_TEXT: i32 = 1;
        pub const MM_ANISOTROPIC: i32 = 8;

        pub const PS_SOLID: i32 = 0;
        pub const PS_DASH: i32 = 1;
        pub const PS_DOT: i32 = 2;
        pub const PS_DASHDOT: i32 = 3;
        pub const PS_DASHDOTDOT: i32 = 4;
        pub const PS_NULL: i32 = 5;
        pub const PS_INSIDEFRAME: i32 = 6;

        pub const BS_NULL: u32 = 1;

        pub const HS_HORIZONTAL: i32 = 0;
        pub const HS_VERTICAL: i32 = 1;
        pub const HS_FDIAGONAL: i32 = 2;
        pub const HS_BDIAGONAL: i32 = 3;
        pub const HS_CROSS: i32 = 4;
        pub const HS_DIAGCROSS: i32 = 5;

        pub const WHITE_BRUSH: i32 = 0;
        pub const BLACK_PEN: i32 = 7;

        pub const OBJ_BRUSH: u32 = 2;
        pub const OBJ_BITMAP: u32 = 7;

        pub const WINDING: i32 = 2;

        pub const NOTSRCCOPY: u32 = 0x0033_0008;
        pub const SRCINVERT: u32 = 0x0066_0046;
        pub const SRCPAINT: u32 = 0x00EE_0086;
        pub const SRCAND: u32 = 0x0088_00C6;

        pub const HORZRES: i32 = 8;
        pub const VERTRES: i32 = 10;
        pub const LOGPIXELSX: i32 = 88;
        pub const LOGPIXELSY: i32 = 90;

        pub const DI_NORMAL: u32 = 0x0003;
        pub const ERROR: i32 = 0;

        #[repr(C)]
        #[derive(Copy, Clone, Default)]
        pub struct LOGBRUSH {
            pub lbStyle: u32,
            pub lbColor: u32,
            pub lbHatch: usize,
        }

        #[repr(C)]
        #[derive(Copy, Clone)]
        pub struct BITMAP {
            pub bmType: i32,
            pub bmWidth: i32,
            pub bmHeight: i32,
            pub bmWidthBytes: i32,
            pub bmPlanes: u16,
            pub bmBitsPixel: u16,
            pub bmBits: *mut c_void,
        }

        impl Default for BITMAP {
            fn default() -> Self {
                Self {
                    bmType: 0,
                    bmWidth: 0,
                    bmHeight: 0,
                    bmWidthBytes: 0,
                    bmPlanes: 0,
                    bmBitsPixel: 0,
                    bmBits: ptr::null_mut(),
                }
            }
        }

        #[repr(C)]
        #[derive(Copy, Clone, Default)]
        pub struct TEXTMETRICW {
            pub tmHeight: i32,
            pub tmAscent: i32,
            pub tmDescent: i32,
            pub tmInternalLeading: i32,
            pub tmExternalLeading: i32,
            pub tmAveCharWidth: i32,
            pub tmMaxCharWidth: i32,
            pub tmWeight: i32,
            pub tmOverhang: i32,
            pub tmDigitizedAspectX: i32,
            pub tmDigitizedAspectY: i32,
            pub tmFirstChar: u16,
            pub tmLastChar: u16,
            pub tmDefaultChar: u16,
            pub tmBreakChar: u16,
            pub tmItalic: u8,
            pub tmUnderlined: u8,
            pub tmStruckOut: u8,
            pub tmPitchAndFamily: u8,
            pub tmCharSet: u8,
        }

        #[repr(C)]
        #[derive(Copy, Clone)]
        pub struct DOCINFOW {
            pub cbSize: i32,
            pub lpszDocName: *const u16,
            pub lpszOutput: *const u16,
            pub lpszDatatype: *const u16,
            pub fwType: u32,
        }

        #[link(name = "user32")]
        extern "system" {
            pub fn IntersectRect(
                lprc_dst: *mut w32::RECT,
                lprc_src1: *const w32::RECT,
                lprc_src2: *const w32::RECT,
            ) -> w32::BOOL;
            pub fn InvertRect(hdc: w32::HDC, lprc: *const w32::RECT) -> w32::BOOL;
            pub fn ScrollDC(
                hdc: w32::HDC,
                dx: i32,
                dy: i32,
                lprc_scroll: *const w32::RECT,
                lprc_clip: *const w32::RECT,
                hrgn_update: w32::HRGN,
                lprc_update: *mut w32::RECT,
            ) -> w32::BOOL;
            pub fn GetIconInfo(hicon: w32::HICON, piconinfo: *mut w32::ICONINFO) -> w32::BOOL;
            pub fn DrawIconEx(
                hdc: w32::HDC,
                x_left: i32,
                y_top: i32,
                hicon: w32::HICON,
                cx_width: i32,
                cy_width: i32,
                istep_if_ani_cur: u32,
                hbr_flicker_free_draw: w32::HBRUSH,
                di_flags: u32,
            ) -> w32::BOOL;
            pub fn LoadBitmapW(hinst: w32::HINSTANCE, name: *const u16) -> w32::HBITMAP;
        }

        #[link(name = "gdi32")]
        extern "system" {
            pub fn SetMapMode(hdc: w32::HDC, mode: i32) -> i32;
            pub fn GetWindowExtEx(hdc: w32::HDC, lpsize: *mut w32::SIZE) -> w32::BOOL;
            pub fn SetWindowExtEx(
                hdc: w32::HDC,
                x: i32,
                y: i32,
                lpsz: *mut w32::SIZE,
            ) -> w32::BOOL;
            pub fn GetViewportOrgEx(hdc: w32::HDC, lppoint: *mut w32::POINT) -> w32::BOOL;
            pub fn SetViewportOrgEx(
                hdc: w32::HDC,
                x: i32,
                y: i32,
                lppt: *mut w32::POINT,
            ) -> w32::BOOL;
            pub fn GetWindowOrgEx(hdc: w32::HDC, lppoint: *mut w32::POINT) -> w32::BOOL;
            pub fn SetWindowOrgEx(
                hdc: w32::HDC,
                x: i32,
                y: i32,
                lppt: *mut w32::POINT,
            ) -> w32::BOOL;
            pub fn IntersectClipRect(
                hdc: w32::HDC,
                left: i32,
                top: i32,
                right: i32,
                bottom: i32,
            ) -> i32;
            pub fn CreateCompatibleBitmap(hdc: w32::HDC, cx: i32, cy: i32) -> w32::HBITMAP;
            pub fn CreateBrushIndirect(plbrush: *const LOGBRUSH) -> w32::HBRUSH;
            pub fn CreateHatchBrush(i_hatch: i32, color: u32) -> w32::HBRUSH;
            pub fn CreatePatternBrush(hbm: w32::HBITMAP) -> w32::HBRUSH;
            pub fn GetObjectW(h: w32::HGDIOBJ, c: i32, pv: *mut c_void) -> i32;
            pub fn GetObjectType(h: w32::HGDIOBJ) -> u32;
            pub fn GetCurrentObject(hdc: w32::HDC, obj_type: u32) -> w32::HGDIOBJ;
            pub fn GetDeviceCaps(hdc: w32::HDC, index: i32) -> i32;
            pub fn SetROP2(hdc: w32::HDC, rop2: i32) -> i32;
            pub fn SetPolyFillMode(hdc: w32::HDC, mode: i32) -> i32;
            pub fn SetBrushOrgEx(
                hdc: w32::HDC,
                x: i32,
                y: i32,
                lppt: *mut w32::POINT,
            ) -> w32::BOOL;
            pub fn GdiFlush() -> w32::BOOL;
            pub fn DPtoLP(hdc: w32::HDC, lppt: *mut w32::POINT, c: i32) -> w32::BOOL;
            pub fn LPtoDP(hdc: w32::HDC, lppt: *mut w32::POINT, c: i32) -> w32::BOOL;
            pub fn GetPixel(hdc: w32::HDC, x: i32, y: i32) -> u32;
            pub fn Ellipse(
                hdc: w32::HDC,
                left: i32,
                top: i32,
                right: i32,
                bottom: i32,
            ) -> w32::BOOL;
            pub fn Arc(
                hdc: w32::HDC,
                x1: i32,
                y1: i32,
                x2: i32,
                y2: i32,
                x3: i32,
                y3: i32,
                x4: i32,
                y4: i32,
            ) -> w32::BOOL;
            pub fn Chord(
                hdc: w32::HDC,
                x1: i32,
                y1: i32,
                x2: i32,
                y2: i32,
                x3: i32,
                y3: i32,
                x4: i32,
                y4: i32,
            ) -> w32::BOOL;
            pub fn Pie(
                hdc: w32::HDC,
                left: i32,
                top: i32,
                right: i32,
                bottom: i32,
                xr1: i32,
                yr1: i32,
                xr2: i32,
                yr2: i32,
            ) -> w32::BOOL;
            pub fn Rectangle(
                hdc: w32::HDC,
                left: i32,
                top: i32,
                right: i32,
                bottom: i32,
            ) -> w32::BOOL;
            pub fn Polygon(hdc: w32::HDC, apt: *const w32::POINT, cpt: i32) -> w32::BOOL;
            pub fn GetTextMetricsW(hdc: w32::HDC, lptm: *mut TEXTMETRICW) -> w32::BOOL;
            pub fn GetTextExtentPoint32W(
                hdc: w32::HDC,
                lp_string: *const u16,
                c: i32,
                psizl: *mut w32::SIZE,
            ) -> w32::BOOL;
            pub fn TextOutW(
                hdc: w32::HDC,
                x: i32,
                y: i32,
                lp_string: *const u16,
                c: i32,
            ) -> w32::BOOL;
            pub fn CreateDCW(
                pwsz_driver: *const u16,
                pwsz_device: *const u16,
                psz_port: *const u16,
                pdm: *const c_void,
            ) -> w32::HDC;
            pub fn StartDocW(hdc: w32::HDC, lpdi: *const DOCINFOW) -> i32;
            pub fn EndDoc(hdc: w32::HDC) -> i32;
            pub fn AbortDoc(hdc: w32::HDC) -> i32;
            pub fn StartPage(hdc: w32::HDC) -> i32;
            pub fn EndPage(hdc: w32::HDC) -> i32;
        }
    }

    #[inline]
    pub(crate) fn normalize_rect(l: i32, t: i32, r: i32, b: i32) -> w32::RECT {
        w32::RECT {
            left: l.min(r),
            top: t.min(b),
            right: l.max(r),
            bottom: t.max(b),
        }
    }

    pub(crate) fn format_printable_arg(arg: &MDataInf) -> Option<String> {
        let slot = value::copy_slot(arg);
        let dt = slot.dt_data_type;
        let v = slot.value;
        unsafe {
            match dt {
                SDT_NULL => Some(String::new()),
                SDT_TEXT => {
                    if v.text_ptr.is_null() {
                        Some(String::new())
                    } else {
                        Some(decode_utf8_or_gbk(CStr::from_ptr(v.text_ptr as *const c_char).to_bytes()))
                    }
                }
                SDT_BOOL => Some(if v.bool_val != 0 {
                    "真".to_owned()
                } else {
                    "假".to_owned()
                }),
                SDT_DATE_TIME => Some(datetime::format_datetime_utf8(v.date_val, 1)),
                SDT_BYTE => Some(format!("{}", v.byte_val)),
                SDT_SHORT => Some(format!("{}", v.short_val)),
                SDT_UINT16 => Some(format!("{}", v.uint16_val)),
                SDT_INT => Some(format!("{}", v.int_val)),
                SDT_UINT32 => Some(format!("{}", v.uint_val)),
                SDT_INT64 => Some(format!("{}", v.int64_val)),
                SDT_UINT64 => Some(format!("{}", v.uint64_val)),
                SDT_INT_PTR => Some(format!("{}", v.intptr_val)),
                SDT_PTR => Some(format!("{}", v.uintptr_val)),
                SDT_FLOAT => Some(format_float_compact(v.float_val as f64, 7)),
                SDT_DOUBLE => Some(format_float_compact(v.double_val, 15)),
                _ => None,
            }
        }
    }

    fn format_float_compact(val: f64, sig: usize) -> String {
        if !val.is_finite() {
            return format!("{val}");
        }
        if val == 0.0 {
            return "0".to_owned();
        }
        let s = format!("{val:.*}", sig);
        if let Some(dot) = s.find('.') {
            let trimmed = s.trim_end_matches('0');
            if trimmed.len() == dot + 1 {
                trimmed[..dot].to_owned()
            } else {
                trimmed.to_owned()
            }
        } else {
            s
        }
    }

    pub(crate) unsafe fn set_draw_unit(hdc: Handle, mut unit: i32) {
        if hdc.is_null() {
            return;
        }
        if !(0..=5).contains(&unit) {
            unit = 0;
        }
        gdi::SetMapMode(hdc, unit + 1);
        if unit == 0 {
            return;
        }
        gdi::SetMapMode(hdc, gdi::MM_ANISOTROPIC);
        let mut ext = w32::SIZE::default();
        if gdi::GetWindowExtEx(hdc, &mut ext) != 0 {
            gdi::SetWindowExtEx(hdc, ext.cx, -ext.cy, ptr::null_mut());
        }
        let mut pt = w32::POINT::default();
        if gdi::GetViewportOrgEx(hdc, &mut pt) != 0 && (pt.x != 0 || pt.y != 0) {
            gdi::SetViewportOrgEx(hdc, 0, 0, ptr::null_mut());
        }
        if gdi::GetWindowOrgEx(hdc, &mut pt) != 0 && (pt.x != 0 || pt.y != 0) {
            gdi::SetWindowOrgEx(hdc, 0, 0, ptr::null_mut());
        }
    }

    pub(crate) unsafe fn create_draw_pen(pen_style: i32, pen_width: i32, pen_color: u32) -> Handle {
        const STYLES: [i32; 7] = [
            gdi::PS_NULL,
            gdi::PS_SOLID,
            gdi::PS_DASH,
            gdi::PS_DOT,
            gdi::PS_DASHDOT,
            gdi::PS_DASHDOTDOT,
            gdi::PS_INSIDEFRAME,
        ];
        let ps = if (0..7).contains(&pen_style) {
            STYLES[pen_style as usize]
        } else {
            gdi::PS_SOLID
        };
        let w = if pen_style == 0 { 0 } else { pen_width.max(0) };
        w32::CreatePen(ps, w, pen_color & 0x00FF_FFFF)
    }

    // Exact 48 monochrome 8x8 brush bitmaps from original krnln `s_wBrhBmpData`.
    static BRUSH_PATTERNS: [[u16; 8]; 48] = [
        [0xFF, 0xFF, 0xFF, 0xDF, 0xFF, 0xFF, 0xFF, 0xFD],
        [0xEF, 0xFF, 0xFE, 0xFF, 0xEF, 0xFF, 0xFE, 0xFF],
        [0xBB, 0xFF, 0xEE, 0xFF, 0xBB, 0xFF, 0xEE, 0xFF],
        [0xEE, 0xBB, 0xEE, 0xBB, 0xEE, 0xBB, 0xEE, 0xBB],
        [0xAA, 0x77, 0xAA, 0xDD, 0xAA, 0x77, 0xAA, 0xDD],
        [0xAA, 0x55, 0xAA, 0x75, 0xAA, 0x55, 0xAA, 0x57],
        [0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA],
        [0x44, 0xAA, 0x11, 0xAA, 0x44, 0xAA, 0x11, 0xAA],
        [0x44, 0x11, 0x44, 0x11, 0x44, 0x11, 0x44, 0x11],
        [0x88, 0x00, 0x22, 0x00, 0x88, 0x00, 0x22, 0x00],
        [0x00, 0x40, 0x00, 0x04, 0x00, 0x40, 0x00, 0x04],
        [0x00, 0x00, 0x00, 0x80, 0x00, 0x00, 0x00, 0x08],
        [0xEE, 0xDD, 0xBB, 0x77, 0xEE, 0xDD, 0xBB, 0x77],
        [0xDD, 0xEE, 0x77, 0xBB, 0xDD, 0xEE, 0x77, 0xBB],
        [0xCC, 0x99, 0x33, 0x66, 0xCC, 0x99, 0x33, 0x66],
        [0xCC, 0x66, 0x33, 0x99, 0xCC, 0x66, 0x33, 0x99],
        [0x7C, 0xF8, 0xF1, 0xE3, 0xC7, 0x8F, 0x1F, 0x3E],
        [0x8F, 0xC7, 0xE3, 0xF1, 0xF8, 0x7C, 0x3E, 0x1F],
        [0xDD, 0xDD, 0xDD, 0xDD, 0xDD, 0xDD, 0xDD, 0xDD],
        [0x00, 0xFF, 0xFF, 0xFF, 0x00, 0xFF, 0xFF, 0xFF],
        [0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA],
        [0x00, 0xFF, 0x00, 0xFF, 0x00, 0xFF, 0x00, 0xFF],
        [0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99],
        [0x00, 0x00, 0xFF, 0xFF, 0x00, 0x00, 0xFF, 0xFF],
        [0xBB, 0x77, 0xFF, 0xFF, 0xFF, 0xFF, 0xEE, 0xDD],
        [0xFF, 0xFF, 0xFF, 0xFF, 0x77, 0xBB, 0xDD, 0xEE],
        [0xFF, 0xFF, 0xF0, 0xFF, 0xFF, 0xFF, 0x0F, 0xFF],
        [0x7F, 0x7F, 0x7F, 0x7F, 0xF7, 0xF7, 0xF7, 0xF7],
        [0xDF, 0xFB, 0x7F, 0xF7, 0xBF, 0xFD, 0xEF, 0xFE],
        [0x27, 0x3F, 0xF3, 0x72, 0x4E, 0xCF, 0xFC, 0xE4],
        [0x7B, 0xFC, 0xCF, 0xB7, 0x7B, 0xFC, 0xCF, 0xB7],
        [0xFF, 0xFC, 0x5B, 0xE7, 0xFF, 0xFC, 0x5B, 0xE7],
        [0x7F, 0xFE, 0xFC, 0x7B, 0xB7, 0xCF, 0xDF, 0xBF],
        [0x00, 0xEF, 0xEF, 0xEF, 0x00, 0xFE, 0xFE, 0xFE],
        [0xBB, 0xD5, 0xEE, 0x75, 0xBB, 0x57, 0xEE, 0x7D],
        [0xE1, 0xE1, 0xE1, 0xE1, 0xAA, 0x55, 0xAA, 0x55],
        [0xFB, 0xFD, 0xFF, 0xBF, 0xDF, 0xBF, 0xFF, 0xFD],
        [0xFD, 0xFF, 0xFD, 0xFF, 0x55, 0xFF, 0xFD, 0xFF],
        [0x77, 0xFF, 0xDF, 0xFF, 0x77, 0xFF, 0xFD, 0xFF],
        [0xF3, 0xED, 0xDE, 0x3F, 0xCF, 0xF7, 0xFB, 0xFB],
        [0x00, 0x99, 0x00, 0x66, 0x00, 0x99, 0x00, 0x66],
        [0x22, 0x9D, 0x3C, 0x3C, 0x22, 0xD9, 0xC1, 0xC1],
        [0xBB, 0xBB, 0x00, 0xBB, 0xBB, 0xBB, 0x00, 0xBB],
        [0xBF, 0xBF, 0xBF, 0xBF, 0x00, 0xBF, 0xBF, 0xBF],
        [0xCC, 0x33, 0x33, 0xCC, 0xCC, 0x33, 0x33, 0xCC],
        [0x87, 0x87, 0x87, 0x87, 0x78, 0x78, 0x78, 0x78],
        [0xBE, 0x7F, 0xBE, 0xDD, 0xEB, 0xF7, 0xEB, 0xDD],
        [0xC1, 0xE3, 0xF7, 0xFF, 0xF7, 0xE3, 0xC1, 0x80],
    ];

    pub(crate) unsafe fn create_draw_brush(brush_style: i32, brush_color: u32) -> Handle {
        let clr = brush_color & 0x00FF_FFFF;
        if brush_style == 0 {
            let lb = gdi::LOGBRUSH {
                lbStyle: gdi::BS_NULL,
                lbColor: 0,
                lbHatch: 0,
            };
            return gdi::CreateBrushIndirect(&lb);
        }
        if brush_style == 1 {
            return w32::CreateSolidBrush(clr);
        }
        if (2..=7).contains(&brush_style) {
            const HATCHES: [i32; 6] = [
                gdi::HS_BDIAGONAL,
                gdi::HS_CROSS,
                gdi::HS_DIAGCROSS,
                gdi::HS_FDIAGONAL,
                gdi::HS_HORIZONTAL,
                gdi::HS_VERTICAL,
            ];
            return gdi::CreateHatchBrush(HATCHES[(brush_style - 2) as usize], clr);
        }
        if (8..=55).contains(&brush_style) {
            let pat = ScopedHBitmap::new(w32::CreateBitmap(
                8,
                8,
                1,
                1,
                BRUSH_PATTERNS[(brush_style - 8) as usize].as_ptr() as *const c_void,
            ));
            if pat.is_valid() {
                return gdi::CreatePatternBrush(pat.get());
            }
        }
        w32::CreateSolidBrush(clr)
    }

    pub(crate) unsafe fn create_scaled_draw_font(
        font_bytes: &[u8],
        unit: i32,
        target_dc: Handle,
        is_printer: bool,
    ) -> Handle {
        let mut lfw: w32::LOGFONTW = core::mem::zeroed();
        if font_bytes.len() == size_of::<w32::LOGFONTA>() {
            let lfa: w32::LOGFONTA = ptr::read_unaligned(font_bytes.as_ptr() as *const w32::LOGFONTA);
            lfw.lfHeight = lfa.lfHeight;
            lfw.lfWidth = lfa.lfWidth;
            lfw.lfEscapement = lfa.lfEscapement;
            lfw.lfOrientation = lfa.lfOrientation;
            lfw.lfWeight = lfa.lfWeight;
            lfw.lfItalic = lfa.lfItalic;
            lfw.lfUnderline = lfa.lfUnderline;
            lfw.lfStrikeOut = lfa.lfStrikeOut;
            lfw.lfCharSet = w32::DEFAULT_CHARSET;
            lfw.lfOutPrecision = w32::OUT_DEFAULT_PRECIS;
            lfw.lfClipPrecision = w32::CLIP_DEFAULT_PRECIS;
            lfw.lfQuality = w32::PROOF_QUALITY;
            lfw.lfPitchAndFamily = w32::DEFAULT_PITCH;
            let face_len = lfa.lfFaceName.iter().position(|&b| b == 0).unwrap_or(32);
            let face = decode_utf8_or_gbk(&lfa.lfFaceName[..face_len]);
            let wface: Vec<u16> = face.encode_utf16().collect();
            let n = wface.len().min(31);
            lfw.lfFaceName[..n].copy_from_slice(&wface[..n]);
            lfw.lfFaceName[n] = 0;
        } else {
            let def_font = w32::GetStockObject(w32::DEFAULT_GUI_FONT);
            if gdi::GetObjectW(
                def_font,
                size_of::<w32::LOGFONTW>() as i32,
                (&mut lfw as *mut w32::LOGFONTW) as *mut c_void,
            ) == 0
            {
                return ptr::null_mut();
            }
        }

        let mut screen_dpi = 96i32;
        let scr = w32::GetDC(ptr::null_mut());
        if !scr.is_null() {
            let d = gdi::GetDeviceCaps(scr, gdi::LOGPIXELSY);
            if d > 0 {
                screen_dpi = d;
            }
            w32::ReleaseDC(ptr::null_mut(), scr);
        }

        let abs_h = (lfw.lfHeight as f64).abs();
        const UNITS_PER_INCH: [f64; 5] = [254.0, 2540.0, 100.0, 1000.0, 1440.0];

        if is_printer {
            let pts72 = abs_h * 72.0 / (screen_dpi as f64);
            if unit == 0 {
                let prt_dpi = if !target_dc.is_null() {
                    gdi::GetDeviceCaps(target_dc, gdi::LOGPIXELSY)
                } else {
                    screen_dpi
                };
                if prt_dpi > 0 {
                    lfw.lfHeight = -((pts72 * (prt_dpi as f64) / 72.0).round() as i32);
                }
            } else if (1..=5).contains(&unit) {
                lfw.lfHeight = -(((abs_h / (screen_dpi as f64)) * UNITS_PER_INCH[(unit - 1) as usize])
                    .round() as i32);
            }
        } else if (1..=5).contains(&unit) {
            lfw.lfHeight = -(((abs_h / (screen_dpi as f64)) * UNITS_PER_INCH[(unit - 1) as usize])
                .round() as i32);
        }
        w32::CreateFontIndirectW(&lfw)
    }

    #[inline]
    pub(crate) fn map_draw_rop(mode: i32) -> u32 {
        match mode {
            1 => w32::SRCCOPY,
            2 => gdi::NOTSRCCOPY,
            3 => gdi::SRCINVERT,
            4 => gdi::SRCPAINT,
            5 => gdi::SRCAND,
            _ => mode as u32,
        }
    }

    #[inline]
    fn sample_gradient_color(pos: i32, extent: i32, colors: &[u32]) -> (u8, u8, u8) {
        if colors.is_empty() {
            return (0, 0, 0);
        }
        let rgb = |c: u32| -> (u8, u8, u8) {
            (
                (c & 0xFF) as u8,
                ((c >> 8) & 0xFF) as u8,
                ((c >> 16) & 0xFF) as u8,
            )
        };
        if colors.len() == 1 || extent <= 0 || pos <= 0 {
            return rgb(colors[0]);
        }
        let segs = (colors.len() - 1) as i32;
        let scaled = ((pos as f64) * (segs as f64)) / (extent as f64);
        let seg = scaled as i32;
        if seg >= segs {
            return rgb(colors[colors.len() - 1]);
        }
        let frac = (scaled - (seg as f64)).clamp(0.0, 1.0);
        let (r0, g0, b0) = rgb(colors[seg as usize]);
        let (r1, g1, b1) = rgb(colors[(seg + 1) as usize]);
        let lerp = |a: u8, b: u8| -> u8 {
            ((a as i32) + (((b as i32) - (a as i32)) as f64 * frac) as i32).clamp(0, 255) as u8
        };
        (lerp(r0, r1), lerp(g0, g1), lerp(b0, b1))
    }

    pub(crate) unsafe fn fill_gradient_rect(
        hdc: Handle,
        bounds: w32::RECT,
        clip: Option<w32::RECT>,
        mode: i32,
        colors: &[u32],
        rop: u32,
    ) -> bool {
        if hdc.is_null() || colors.len() < 2 {
            return false;
        }
        if bounds.right <= bounds.left || bounds.bottom <= bounds.top {
            return false;
        }
        let mode = mode.clamp(1, 8);
        let mut area = bounds;
        if let Some(c) = clip {
            if gdi::IntersectRect(&mut area, &bounds, &c) == 0 {
                return true;
            }
        }
        let total_w = bounds.right - bounds.left;
        let total_h = bounds.bottom - bounds.top;
        let draw_w = area.right - area.left;
        let draw_h = area.bottom - area.top;
        if draw_w <= 0 || draw_h <= 0 {
            return false;
        }

        const TILE: i32 = 256;
        let off_x0 = area.left - bounds.left;
        let off_y0 = area.top - bounds.top;

        let mem_dc = ScopedHDC::new(w32::CreateCompatibleDC(hdc));
        if !mem_dc.is_valid() {
            return false;
        }

        let mut ty = 0i32;
        while ty < draw_h {
            let th = TILE.min(draw_h - ty);
            let mut tx = 0i32;
            while tx < draw_w {
                let tw = TILE.min(draw_w - tx);
                let bmi = w32::BITMAPINFO {
                    bmiHeader: w32::BITMAPINFOHEADER {
                        biSize: size_of::<w32::BITMAPINFOHEADER>() as u32,
                        biWidth: tw,
                        biHeight: -th,
                        biPlanes: 1,
                        biBitCount: 32,
                        biCompression: w32::BI_RGB,
                        ..Default::default()
                    },
                    bmiColors: [w32::RGBQUAD::default()],
                };
                let mut bits: *mut c_void = ptr::null_mut();
                let dib = ScopedHBitmap::new(w32::CreateDIBSection(
                    hdc,
                    &bmi,
                    w32::DIB_RGB_COLORS,
                    &mut bits,
                    ptr::null_mut(),
                    0,
                ));
                if !dib.is_valid() || bits.is_null() {
                    return false;
                }
                let px = core::slice::from_raw_parts_mut(
                    bits as *mut u32,
                    (tw as usize) * (th as usize),
                );
                let gx0 = off_x0 + tx;
                let gy0 = off_y0 + ty;

                if mode == 1 || mode == 5 {
                    for y in 0..th {
                        let pos = if mode == 1 {
                            gy0 + y
                        } else {
                            total_h - 1 - (gy0 + y)
                        };
                        let (r, g, b) = sample_gradient_color(pos, total_h, colors);
                        let v = (b as u32) | ((g as u32) << 8) | ((r as u32) << 16) | 0xFF00_0000;
                        let start = (y as usize) * (tw as usize);
                        px[start..start + (tw as usize)].fill(v);
                    }
                } else if mode == 2 || mode == 6 {
                    let mut row_vals = vec![0u32; tw as usize];
                    for x in 0..tw {
                        let pos = if mode == 2 {
                            gx0 + x
                        } else {
                            total_w - 1 - (gx0 + x)
                        };
                        let (r, g, b) = sample_gradient_color(pos, total_w, colors);
                        row_vals[x as usize] =
                            (b as u32) | ((g as u32) << 8) | ((r as u32) << 16) | 0xFF00_0000;
                    }
                    for y in 0..th {
                        let start = (y as usize) * (tw as usize);
                        px[start..start + (tw as usize)].copy_from_slice(&row_vals);
                    }
                } else {
                    let extent = 2 * total_w.min(total_h);
                    let rev_x = mode == 4 || mode == 7;
                    let rev_y = mode == 7 || mode == 8;
                    for y in 0..th {
                        let sy = if rev_y {
                            total_h - 1 - (gy0 + y)
                        } else {
                            gy0 + y
                        };
                        let start = (y as usize) * (tw as usize);
                        for x in 0..tw {
                            let sx = if rev_x {
                                total_w - 1 - (gx0 + x)
                            } else {
                                gx0 + x
                            };
                            let (r, g, b) = sample_gradient_color(sx + sy, extent, colors);
                            px[start + (x as usize)] =
                                (b as u32) | ((g as u32) << 8) | ((r as u32) << 16) | 0xFF00_0000;
                        }
                    }
                }

                let old = w32::SelectObject(mem_dc.get(), dib.get());
                w32::BitBlt(hdc, area.left + tx, area.top + ty, tw, th, mem_dc.get(), 0, 0, rop);
                w32::SelectObject(mem_dc.get(), old);
                tx += TILE;
            }
            ty += TILE;
        }
        true
    }

    pub(crate) unsafe fn query_picture_handle_size(handle: usize) -> Option<(i32, i32)> {
        if handle == 0 {
            return None;
        }
        // 1. Check ert's `载入图片` picture registry first.
        if handle <= i32::MAX as usize {
            if let Some(img) = image::get_picture(handle as i32) {
                if img.width > 0 && img.height > 0 {
                    return Some((img.width as i32, img.height as i32));
                }
            }
        }
        // 2. Fallback: raw Win32 HBITMAP / HICON handle.
        let gdi_obj = handle as Handle;
        if gdi::GetObjectType(gdi_obj) == gdi::OBJ_BITMAP {
            let mut bm = gdi::BITMAP::default();
            if gdi::GetObjectW(
                gdi_obj,
                size_of::<gdi::BITMAP>() as i32,
                (&mut bm as *mut gdi::BITMAP) as *mut c_void,
            ) == size_of::<gdi::BITMAP>() as i32
                && bm.bmWidth > 0
                && bm.bmHeight > 0
            {
                return Some((bm.bmWidth, bm.bmHeight));
            }
        }
        let mut ii = w32::ICONINFO {
            fIcon: 0,
            xHotspot: 0,
            yHotspot: 0,
            hbmMask: ptr::null_mut(),
            hbmColor: ptr::null_mut(),
        };
        if gdi::GetIconInfo(gdi_obj, &mut ii) != 0 {
            let probe = if !ii.hbmColor.is_null() {
                ii.hbmColor
            } else {
                ii.hbmMask
            };
            let mut res = None;
            if !probe.is_null() {
                let mut bm = gdi::BITMAP::default();
                if gdi::GetObjectW(
                    probe,
                    size_of::<gdi::BITMAP>() as i32,
                    (&mut bm as *mut gdi::BITMAP) as *mut c_void,
                ) == size_of::<gdi::BITMAP>() as i32
                    && bm.bmWidth > 0
                    && bm.bmHeight > 0
                {
                    let h = if !ii.hbmColor.is_null() {
                        bm.bmHeight
                    } else {
                        bm.bmHeight / 2
                    };
                    if h > 0 {
                        res = Some((bm.bmWidth, h));
                    }
                }
            }
            if !ii.hbmColor.is_null() {
                w32::DeleteObject(ii.hbmColor);
            }
            if !ii.hbmMask.is_null() {
                w32::DeleteObject(ii.hbmMask);
            }
            return res;
        }
        None
    }

    #[allow(clippy::too_many_arguments)]
    unsafe fn transparent_color_key_blit(
        dst: Handle,
        dx: i32,
        dy: i32,
        dw: i32,
        dh: i32,
        src: Handle,
        sw: i32,
        sh: i32,
        key: u32,
    ) {
        let scaled_bmp = ScopedHBitmap::new(gdi::CreateCompatibleBitmap(dst, dw, dh));
        let scaled_dc = ScopedHDC::new(w32::CreateCompatibleDC(dst));
        if !scaled_bmp.is_valid() || !scaled_dc.is_valid() {
            w32::StretchBlt(dst, dx, dy, dw, dh, src, 0, 0, sw, sh, w32::SRCCOPY);
            return;
        }
        let old_scaled = w32::SelectObject(scaled_dc.get(), scaled_bmp.get());
        w32::SetStretchBltMode(scaled_dc.get(), w32::COLORONCOLOR);
        w32::StretchBlt(scaled_dc.get(), 0, 0, dw, dh, src, 0, 0, sw, sh, w32::SRCCOPY);

        let mask_bmp = ScopedHBitmap::new(w32::CreateBitmap(dw, dh, 1, 1, ptr::null()));
        let fg_bmp = ScopedHBitmap::new(gdi::CreateCompatibleBitmap(dst, dw, dh));
        let mask_dc = ScopedHDC::new(w32::CreateCompatibleDC(dst));
        let fg_dc = ScopedHDC::new(w32::CreateCompatibleDC(dst));

        if mask_bmp.is_valid() && fg_bmp.is_valid() && mask_dc.is_valid() && fg_dc.is_valid() {
            let old_mask = w32::SelectObject(mask_dc.get(), mask_bmp.get());
            let old_fg = w32::SelectObject(fg_dc.get(), fg_bmp.get());

            w32::SetBkColor(scaled_dc.get(), key & 0x00FF_FFFF);
            w32::BitBlt(mask_dc.get(), 0, 0, dw, dh, scaled_dc.get(), 0, 0, w32::SRCCOPY);

            w32::BitBlt(fg_dc.get(), 0, 0, dw, dh, scaled_dc.get(), 0, 0, w32::SRCCOPY);
            w32::SetTextColor(fg_dc.get(), 0x0000_0000);
            w32::SetBkColor(fg_dc.get(), 0x00FF_FFFF);
            w32::BitBlt(fg_dc.get(), 0, 0, dw, dh, mask_dc.get(), 0, 0, 0x0022_0326); // DSna

            let saved = w32::SaveDC(dst);
            w32::SetTextColor(dst, 0x0000_0000);
            w32::SetBkColor(dst, 0x00FF_FFFF);
            w32::BitBlt(dst, dx, dy, dw, dh, mask_dc.get(), 0, 0, gdi::SRCAND);
            w32::BitBlt(dst, dx, dy, dw, dh, fg_dc.get(), 0, 0, gdi::SRCPAINT);
            if saved != 0 {
                w32::RestoreDC(dst, saved);
            }

            w32::SelectObject(fg_dc.get(), old_fg);
            w32::SelectObject(mask_dc.get(), old_mask);
        } else {
            w32::BitBlt(dst, dx, dy, dw, dh, scaled_dc.get(), 0, 0, w32::SRCCOPY);
        }
        w32::SelectObject(scaled_dc.get(), old_scaled);
    }

    #[allow(clippy::too_many_arguments)]
    unsafe fn blit_hbitmap(
        hdc: Handle,
        hbmp: Handle,
        bw: i32,
        bh: i32,
        has_alpha: bool,
        x: i32,
        y: i32,
        dst_w: i32,
        dst_h: i32,
        draw_mode: i32,
        allow_alpha: bool,
    ) -> bool {
        let w = if dst_w >= 0 { dst_w } else { bw };
        let h = if dst_h >= 0 { dst_h } else { bh };
        if w <= 0 || h <= 0 {
            return false;
        }
        let src_dc = ScopedHDC::new(w32::CreateCompatibleDC(hdc));
        if !src_dc.is_valid() {
            return false;
        }
        let old_src = w32::SelectObject(src_dc.get(), hbmp);
        if draw_mode < 0 {
            let key = (-draw_mode) as u32 & 0x00FF_FFFF;
            transparent_color_key_blit(hdc, x, y, w, h, src_dc.get(), bw, bh, key);
        } else if allow_alpha && draw_mode == 1 && has_alpha {
            if !w32::gdi_alpha_blend(hdc, x, y, w, h, src_dc.get(), 0, 0, bw, bh, 255) {
                w32::StretchBlt(hdc, x, y, w, h, src_dc.get(), 0, 0, bw, bh, w32::SRCCOPY);
            }
        } else {
            let rop = map_draw_rop(draw_mode);
            w32::SetStretchBltMode(hdc, w32::COLORONCOLOR);
            if w == bw && h == bh {
                w32::BitBlt(hdc, x, y, w, h, src_dc.get(), 0, 0, rop);
            } else {
                w32::StretchBlt(hdc, x, y, w, h, src_dc.get(), 0, 0, bw, bh, rop);
            }
        }
        w32::SelectObject(src_dc.get(), old_src);
        true
    }

    #[allow(clippy::too_many_arguments)]
    pub(crate) unsafe fn draw_picture_handle(
        hdc: Handle,
        handle: usize,
        x: i32,
        y: i32,
        dst_w: i32,
        dst_h: i32,
        draw_mode: i32,
        allow_alpha: bool,
    ) -> bool {
        if hdc.is_null() || handle == 0 {
            return false;
        }
        // 1. Check ert's `载入图片` picture registry first.
        if handle <= i32::MAX as usize {
            if let Some(img) = image::get_picture(handle as i32) {
                if img.width > 0 && img.height > 0 {
                    let hb = ScopedHBitmap::new(create_hbitmap_premul(&img));
                    if hb.is_valid() {
                        return blit_hbitmap(
                            hdc,
                            hb.get(),
                            img.width as i32,
                            img.height as i32,
                            img.has_alpha,
                            x,
                            y,
                            dst_w,
                            dst_h,
                            draw_mode,
                            allow_alpha,
                        );
                    }
                }
                return false;
            }
        }
        // 2. Fallback: raw Win32 HBITMAP / HICON.
        let gdi_obj = handle as Handle;
        if gdi::GetObjectType(gdi_obj) == gdi::OBJ_BITMAP {
            let mut bm = gdi::BITMAP::default();
            if gdi::GetObjectW(
                gdi_obj,
                size_of::<gdi::BITMAP>() as i32,
                (&mut bm as *mut gdi::BITMAP) as *mut c_void,
            ) != size_of::<gdi::BITMAP>() as i32
                || bm.bmWidth <= 0
                || bm.bmHeight <= 0
            {
                return false;
            }
            let mut has_alpha = false;
            if allow_alpha && draw_mode == 1 && bm.bmBitsPixel == 32 && !bm.bmBits.is_null() {
                let count = (bm.bmWidth as usize) * (bm.bmHeight as usize);
                let bytes = core::slice::from_raw_parts(bm.bmBits as *const u8, count * 4);
                let mut any_nz = false;
                let mut any_non_opaque = false;
                for px in bytes.chunks_exact(4) {
                    if px[3] != 0 {
                        any_nz = true;
                    }
                    if px[3] != 255 {
                        any_non_opaque = true;
                    }
                    if any_nz && any_non_opaque {
                        break;
                    }
                }
                has_alpha = any_nz && any_non_opaque;
            }
            return blit_hbitmap(
                hdc,
                gdi_obj,
                bm.bmWidth,
                bm.bmHeight,
                has_alpha,
                x,
                y,
                dst_w,
                dst_h,
                draw_mode,
                allow_alpha,
            );
        }
        if let Some((iw, ih)) = query_picture_handle_size(handle) {
            let w = if dst_w >= 0 { dst_w } else { iw };
            let h = if dst_h >= 0 { dst_h } else { ih };
            return gdi::DrawIconEx(hdc, x, y, gdi_obj, w, h, 0, ptr::null_mut(), gdi::DI_NORMAL)
                != 0;
        }
        false
    }

    pub(crate) unsafe fn capture_hdc_to_bmp24(
        src_dc: Handle,
        src_w: i32,
        src_h: i32,
        req_w: i32,
        req_h: i32,
    ) -> Vec<u8> {
        if src_dc.is_null() || src_w <= 0 || src_h <= 0 {
            return Vec::new();
        }
        let out_w = if req_w < 0 {
            w32::MulDiv(src_w, (-req_w).max(10), 100)
        } else if req_w > 0 {
            req_w
        } else {
            src_w
        };
        let out_h = if req_h < 0 {
            w32::MulDiv(src_h, (-req_h).max(10), 100)
        } else if req_h > 0 {
            req_h
        } else {
            src_h
        };
        if out_w <= 0 || out_h <= 0 {
            return Vec::new();
        }

        let bmi = w32::BITMAPINFO {
            bmiHeader: w32::BITMAPINFOHEADER {
                biSize: size_of::<w32::BITMAPINFOHEADER>() as u32,
                biWidth: out_w,
                biHeight: -out_h,
                biPlanes: 1,
                biBitCount: 32,
                biCompression: w32::BI_RGB,
                ..Default::default()
            },
            bmiColors: [w32::RGBQUAD::default()],
        };
        let mut bits: *mut c_void = ptr::null_mut();
        let dib = ScopedHBitmap::new(w32::CreateDIBSection(
            src_dc,
            &bmi,
            w32::DIB_RGB_COLORS,
            &mut bits,
            ptr::null_mut(),
            0,
        ));
        let mem_dc = ScopedHDC::new(w32::CreateCompatibleDC(src_dc));
        if !dib.is_valid() || bits.is_null() || !mem_dc.is_valid() {
            return Vec::new();
        }
        let old = w32::SelectObject(mem_dc.get(), dib.get());
        w32::SetStretchBltMode(mem_dc.get(), w32::HALFTONE);
        gdi::SetBrushOrgEx(mem_dc.get(), 0, 0, ptr::null_mut());
        if out_w == src_w && out_h == src_h {
            w32::BitBlt(mem_dc.get(), 0, 0, out_w, out_h, src_dc, 0, 0, w32::SRCCOPY);
        } else {
            w32::StretchBlt(
                mem_dc.get(),
                0,
                0,
                out_w,
                out_h,
                src_dc,
                0,
                0,
                src_w,
                src_h,
                w32::SRCCOPY,
            );
        }
        gdi::GdiFlush();
        w32::SelectObject(mem_dc.get(), old);

        let px_count = (out_w as usize) * (out_h as usize);
        let bgra = core::slice::from_raw_parts(bits as *const u8, px_count * 4);
        let mut rgba = vec![0u8; px_count * 4];
        for (src, dst) in bgra.chunks_exact(4).zip(rgba.chunks_exact_mut(4)) {
            dst[0] = src[2];
            dst[1] = src[1];
            dst[2] = src[0];
            dst[3] = 255;
        }
        let img = ImageRgba {
            rgba,
            width: out_w as u32,
            height: out_h as u32,
            format: image::ImageFormat::Bmp,
            has_alpha: false,
            hotspot_x: 0,
            hotspot_y: 0,
        };
        image::encode_bmp24(&img, 255, 255, 255)
    }

    /// Paints a 24×24 non-visual function-provider icon in design mode (e.g. `打印机` bmp 1035).
    pub(crate) unsafe fn paint_non_visual_design_icon(hwnd: Handle, hdc: Handle, bmp_id: u32) {
        if hwnd.is_null() || hdc.is_null() {
            return;
        }
        let mut rc = w32::RECT::default();
        w32::GetClientRect(hwnd, &mut rc);
        let bg = w32::GetSysColorBrush(w32::COLOR_BTNFACE);
        w32::FillRect(hdc, &rc, bg);
        w32::DrawEdge(hdc, &mut rc, w32::EDGE_RAISED, w32::BF_RECT);
        if bmp_id != 0 {
            let hbmp = ScopedHBitmap::new(gdi::LoadBitmapW(
                crate::runtime::ui_common::current_hmodule(),
                (bmp_id as usize) as *const u16,
            ));
            if hbmp.is_valid() {
                let mut bm = gdi::BITMAP::default();
                if gdi::GetObjectW(
                    hbmp.get(),
                    size_of::<gdi::BITMAP>() as i32,
                    (&mut bm as *mut gdi::BITMAP) as *mut c_void,
                ) == size_of::<gdi::BITMAP>() as i32
                {
                    let mem = ScopedHDC::new(w32::CreateCompatibleDC(hdc));
                    if mem.is_valid() {
                        let old = w32::SelectObject(mem.get(), hbmp.get());
                        let dx = ((rc.right - rc.left) - bm.bmWidth) / 2;
                        let dy = ((rc.bottom - rc.top) - bm.bmHeight) / 2;
                        w32::BitBlt(hdc, dx, dy, bm.bmWidth, bm.bmHeight, mem.get(), 0, 0, w32::SRCCOPY);
                        w32::SelectObject(mem.get(), old);
                    }
                }
            }
        }
    }
}

#[cfg(windows)]
use draw_common::{
    capture_hdc_to_bmp24, create_draw_brush, create_draw_pen, create_scaled_draw_font,
    draw_picture_handle, fill_gradient_rect, format_printable_arg, gdi, map_draw_rop,
    normalize_rect, query_picture_handle_size, set_draw_unit,
};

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

// 3. Pure-Rust `DrawPanelState`, Offscreen Backing, & Painting

#[cfg(windows)]
fn ensure_drawpanel_class() -> bool {
    let cls_style = w32::CS_HREDRAW | w32::CS_VREDRAW | w32::CS_DBLCLKS;
    let null_brush = unsafe { w32::GetStockObject(w32::NULL_BRUSH) };
    ensure_window_class_registered("_EL_DrawPanel", cls_style, null_brush)
}

#[cfg(windows)]
struct BorrowedOrWindowDC {
    hwnd: Handle,
    acquired: bool,
    dc: Handle,
    saved: i32,
}

#[cfg(windows)]
impl BorrowedOrWindowDC {
    unsafe fn new(hwnd: Handle, preferred: Handle) -> Self {
        let acquired = preferred.is_null();
        let dc = if !preferred.is_null() {
            preferred
        } else if !hwnd.is_null() {
            w32::GetDC(hwnd)
        } else {
            ptr::null_mut()
        };
        let saved = if !dc.is_null() { w32::SaveDC(dc) } else { 0 };
        Self {
            hwnd,
            acquired,
            dc,
            saved,
        }
    }

    #[inline]
    fn get(&self) -> Handle {
        if self.saved != 0 {
            self.dc
        } else {
            ptr::null_mut()
        }
    }
}

#[cfg(windows)]
impl Drop for BorrowedOrWindowDC {
    fn drop(&mut self) {
        unsafe {
            if self.saved != 0 && !self.dc.is_null() {
                w32::RestoreDC(self.dc, self.saved);
            }
            if self.acquired && !self.dc.is_null() && !self.hwnd.is_null() {
                w32::ReleaseDC(self.hwnd, self.dc);
            }
        }
    }
}

#[cfg(windows)]
struct DrawPanelState {
    hwnd: Handle,
    form_id: u32,
    unit_id: u32,
    in_design_mode: bool,
    props: DrawPanelProps,
    write_x: i32, // device pixels
    write_y: i32, // device pixels
    active_draw_dc: Handle,

    backing_dc: ScopedHDC,
    backing_bmp: ScopedHBitmap,
    backing_old_bmp: Handle,
    backing_w: i32,
    backing_h: i32,

    bg_pic_bmp: ScopedHBitmap,
    bg_pic_w: i32,
    bg_pic_h: i32,
    bg_pic_alpha: bool,
    bg_pic_decoded: bool,

    pen_handle: ScopedHPen,
    brush_handle: ScopedHBrush,
    font_handle: ScopedHFont,
}

#[cfg(windows)]
impl Drop for DrawPanelState {
    fn drop(&mut self) {
        self.drop_backing();
    }
}

#[cfg(windows)]
impl DrawPanelState {
    fn new(props: DrawPanelProps, form_id: u32, unit_id: u32, in_design_mode: bool) -> Self {
        Self {
            hwnd: ptr::null_mut(),
            form_id,
            unit_id,
            in_design_mode,
            props,
            write_x: 0,
            write_y: 0,
            active_draw_dc: ptr::null_mut(),
            backing_dc: ScopedHDC::default(),
            backing_bmp: ScopedHBitmap::default(),
            backing_old_bmp: ptr::null_mut(),
            backing_w: 0,
            backing_h: 0,
            bg_pic_bmp: ScopedHBitmap::default(),
            bg_pic_w: 0,
            bg_pic_h: 0,
            bg_pic_alpha: false,
            bg_pic_decoded: false,
            pen_handle: ScopedHPen::default(),
            brush_handle: ScopedHBrush::default(),
            font_handle: ScopedHFont::default(),
        }
    }

    fn drop_backing(&mut self) {
        if self.backing_dc.is_valid() && !self.backing_old_bmp.is_null() {
            unsafe {
                w32::SelectObject(self.backing_dc.get(), self.backing_old_bmp);
            }
            self.backing_old_bmp = ptr::null_mut();
        }
        self.backing_dc.reset(ptr::null_mut());
        self.backing_bmp.reset(ptr::null_mut());
        self.backing_w = 0;
        self.backing_h = 0;
    }

    fn drop_bg_pic(&mut self) {
        self.bg_pic_bmp.reset(ptr::null_mut());
        self.bg_pic_w = 0;
        self.bg_pic_h = 0;
        self.bg_pic_alpha = false;
        self.bg_pic_decoded = false;
    }

    fn ensure_bg_pic_decoded(&mut self) {
        if self.bg_pic_decoded {
            return;
        }
        self.bg_pic_decoded = true;
        if self.props.pic.is_empty() {
            return;
        }
        if let Some(img) = image::decode(&self.props.pic, 32) {
            if !img.is_empty() {
                let hb = create_hbitmap_premul(&img);
                if !hb.is_null() {
                    self.bg_pic_bmp.reset(hb);
                    self.bg_pic_w = img.width as i32;
                    self.bg_pic_h = img.height as i32;
                    self.bg_pic_alpha = img.has_alpha;
                }
            }
        }
    }

    unsafe fn recreate_pen(&mut self) {
        if self.in_design_mode {
            return;
        }
        self.pen_handle.reset(create_draw_pen(
            self.props.pen_style,
            self.props.pen_width,
            self.props.pen_color,
        ));
    }

    unsafe fn recreate_brush(&mut self) {
        if self.in_design_mode {
            return;
        }
        self.brush_handle
            .reset(create_draw_brush(self.props.brush_style, self.props.brush_color));
    }

    unsafe fn recreate_font(&mut self) {
        if self.in_design_mode {
            return;
        }
        self.font_handle.reset(create_scaled_draw_font(
            &self.props.font,
            self.props.unit,
            ptr::null_mut(),
            false,
        ));
    }

    unsafe fn clear_panel_pixels(&mut self, hdc: Handle, pixels: w32::RECT) {
        if hdc.is_null() || self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return;
        }
        let mut client = w32::RECT::default();
        w32::GetClientRect(self.hwnd, &mut client);
        let mut dirty = w32::RECT::default();
        if gdi::IntersectRect(&mut dirty, &client, &pixels) == 0 {
            return;
        }
        let saved = w32::SaveDC(hdc);
        if saved == 0 {
            return;
        }
        gdi::SetMapMode(hdc, gdi::MM_TEXT);
        gdi::IntersectClipRect(hdc, dirty.left, dirty.top, dirty.right, dirty.bottom);

        let bg = resolve_back_color(self.props.back_color);
        let hbr = ScopedHBrush::new(w32::CreateSolidBrush(bg));
        if hbr.is_valid() {
            w32::FillRect(hdc, &dirty, hbr.get());
        }

        self.ensure_bg_pic_decoded();
        if self.bg_pic_bmp.is_valid() && self.bg_pic_w > 0 && self.bg_pic_h > 0 {
            let mode = match self.props.back_pic_mode {
                1 => 1,
                2 => 2,
                _ => 0,
            };
            draw_image_mode(
                hdc,
                self.bg_pic_bmp.get(),
                self.bg_pic_w,
                self.bg_pic_h,
                self.bg_pic_alpha,
                client,
                Some(dirty),
                mode,
                bg,
                false,
            );
        }
        w32::RestoreDC(hdc, saved);
    }

    unsafe fn recreate_backing(&mut self, preserve: bool) {
        if self.in_design_mode || self.props.auto_redraw == 0 {
            return;
        }
        if self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return;
        }
        let mut client = w32::RECT::default();
        w32::GetClientRect(self.hwnd, &mut client);
        let w = (client.right - client.left).max(1);
        let h = (client.bottom - client.top).max(1);

        let screen = w32::GetDC(self.hwnd);
        if screen.is_null() {
            return;
        }
        let next_dc = ScopedHDC::new(w32::CreateCompatibleDC(screen));
        let next_bmp = ScopedHBitmap::new(gdi::CreateCompatibleBitmap(screen, w, h));
        if !next_dc.is_valid() || !next_bmp.is_valid() {
            w32::ReleaseDC(self.hwnd, screen);
            return;
        }
        let next_old = w32::SelectObject(next_dc.get(), next_bmp.get());
        if next_old.is_null() || (next_old as isize) == -1 {
            w32::ReleaseDC(self.hwnd, screen);
            return;
        }

        self.clear_panel_pixels(
            next_dc.get(),
            w32::RECT {
                left: 0,
                top: 0,
                right: w,
                bottom: h,
            },
        );
        if self.backing_dc.is_valid()
            && self.backing_bmp.is_valid()
            && preserve
            && (self.props.pic.is_empty() || self.props.back_pic_mode != 2)
        {
            let cw = w.min(self.backing_w);
            let ch = h.min(self.backing_h);
            if cw > 0 && ch > 0 {
                w32::BitBlt(next_dc.get(), 0, 0, cw, ch, self.backing_dc.get(), 0, 0, w32::SRCCOPY);
            }
        }
        w32::ReleaseDC(self.hwnd, screen);

        self.drop_backing();
        self.backing_dc = next_dc;
        self.backing_bmp = next_bmp;
        self.backing_old_bmp = next_old;
        self.backing_w = w;
        self.backing_h = h;
    }

    unsafe fn prepare_dc(&self, hdc: Handle, is_text: bool) {
        if hdc.is_null() {
            return;
        }
        gdi::SetMapMode(hdc, gdi::MM_TEXT);
        set_draw_unit(hdc, self.props.unit);

        let pen = if self.pen_handle.is_valid() {
            self.pen_handle.get()
        } else {
            w32::GetStockObject(gdi::BLACK_PEN)
        };
        let brush = if self.brush_handle.is_valid() {
            self.brush_handle.get()
        } else {
            w32::GetStockObject(gdi::WHITE_BRUSH)
        };
        let font = if self.font_handle.is_valid() {
            self.font_handle.get()
        } else {
            w32::GetStockObject(w32::DEFAULT_GUI_FONT)
        };
        w32::SelectObject(hdc, pen);
        w32::SelectObject(hdc, brush);
        w32::SelectObject(hdc, font);

        let fg = if is_text {
            self.props.text_color
        } else {
            self.props.brush_color
        };
        w32::SetTextColor(hdc, fg & 0x00FF_FFFF);
        let transparent = self.props.text_back_color == CLR_DEFAULT;
        w32::SetBkMode(hdc, if transparent { w32::TRANSPARENT } else { w32::OPAQUE });
        let bk = if transparent {
            resolve_back_color(self.props.back_color)
        } else {
            self.props.text_back_color & 0x00FF_FFFF
        };
        w32::SetBkColor(hdc, bk);
        gdi::SetROP2(hdc, self.props.draw_rop2.clamp(0, 15) + 1);
        w32::SetStretchBltMode(hdc, w32::COLORONCOLOR);
        gdi::SetPolyFillMode(hdc, gdi::WINDING);
    }

    unsafe fn run_draw_op(&mut self, is_text: bool, f: impl Fn(&mut DrawPanelState, Handle, bool)) {
        if self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return;
        }
        let surface = BorrowedOrWindowDC::new(self.hwnd, self.active_draw_dc);
        let backing = if self.backing_dc.is_valid() && self.backing_bmp.is_valid() {
            self.backing_dc.get()
        } else {
            ptr::null_mut()
        };
        if !backing.is_null() && backing != surface.get() {
            let buffer = BorrowedOrWindowDC::new(self.hwnd, backing);
            if !buffer.get().is_null() {
                self.prepare_dc(buffer.get(), is_text);
                f(self, buffer.get(), surface.get().is_null());
            }
        }
        if !surface.get().is_null() {
            self.prepare_dc(surface.get(), is_text);
            f(self, surface.get(), true);
        }
    }
}

// 4. Subclass Message Handler & `ITF_*` Callbacks

#[cfg(windows)]
unsafe fn drawpanel_msg_handler(
    state_raw: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> Option<isize> {
    // DrawPanel is a Container (0x80): EDK Fast Path child reflection.
    if let Some(lr) = handle_container_reflect(hwnd, msg, wparam, lparam) {
        return Some(lr);
    }
    if state_raw.is_null() {
        return None;
    }
    match msg {
        w32::WM_ERASEBKGND => Some(1),
        w32::WM_SIZE => {
            let st = &mut *(state_raw as *mut DrawPanelState);
            st.write_x = 0;
            st.write_y = 0;
            st.recreate_backing(true);
            None
        }
        w32::WM_PRINTCLIENT => {
            if wparam != 0 {
                let hdc = wparam as Handle;
                let mut rc = w32::RECT::default();
                w32::GetClientRect(hwnd, &mut rc);
                let st = &mut *(state_raw as *mut DrawPanelState);
                if st.backing_dc.is_valid() && st.backing_bmp.is_valid() {
                    w32::BitBlt(
                        hdc,
                        rc.left,
                        rc.top,
                        rc.right - rc.left,
                        rc.bottom - rc.top,
                        st.backing_dc.get(),
                        0,
                        0,
                        w32::SRCCOPY,
                    );
                } else {
                    st.clear_panel_pixels(hdc, rc);
                }
            }
            Some(0)
        }
        w32::WM_PAINT => {
            let mut ps: w32::PAINTSTRUCT = zeroed();
            let hdc = w32::BeginPaint(hwnd, &mut ps);
            if !hdc.is_null() {
                let mut dirty = w32::RECT::default();
                if w32::GetClipBox(hdc, &mut dirty) != gdi::ERROR && w32::IsRectEmpty(&dirty) == 0 {
                    let paint_event = {
                        let st = &mut *(state_raw as *mut DrawPanelState);
                        if st.backing_dc.is_valid() && st.backing_bmp.is_valid() {
                            w32::BitBlt(
                                hdc,
                                dirty.left,
                                dirty.top,
                                dirty.right - dirty.left,
                                dirty.bottom - dirty.top,
                                st.backing_dc.get(),
                                dirty.left,
                                dirty.top,
                                w32::SRCCOPY,
                            );
                            None
                        } else {
                            st.clear_panel_pixels(hdc, dirty);
                            if !st.in_design_mode && st.form_id != 0 {
                                let prev = st.active_draw_dc;
                                st.active_draw_dc = hdc;
                                Some((prev, st.form_id, st.unit_id, st.props.unit))
                            } else {
                                None
                            }
                        }
                    };
                    // Drop `&mut DrawPanelState` BEFORE invoking re-entrant `绘画` event!
                    if let Some((prev_dc, fid, uid, unit_mode)) = paint_event {
                        let saved = w32::SaveDC(hdc);
                        set_draw_unit(hdc, unit_mode);
                        let mut pts = [
                            w32::POINT {
                                x: dirty.left,
                                y: dirty.top,
                            },
                            w32::POINT {
                                x: dirty.right,
                                y: dirty.bottom,
                            },
                        ];
                        gdi::DPtoLP(hdc, pts.as_mut_ptr(), 2);
                        let _ = fire_unit_event_full(
                            fid,
                            uid,
                            0,
                            &[pts[0].x, pts[0].y, pts[1].x, pts[1].y],
                        );
                        if saved != 0 {
                            w32::RestoreDC(hdc, saved);
                        }
                        if w32::IsWindow(hwnd) != 0 && ui_host::find_hunit_by_hwnd(hwnd) != 0 {
                            (*(state_raw as *mut DrawPanelState)).active_draw_dc = prev_dc;
                        }
                    }
                }
            }
            w32::EndPaint(hwnd, &ps);
            Some(0)
        }
        _ => None,
    }
}

#[cfg(windows)]
unsafe fn drawpanel_on_nc_destroy(state_raw: *mut c_void, _hwnd: Handle) {
    if !state_raw.is_null() {
        let st = &mut *(state_raw as *mut DrawPanelState);
        st.drop_backing();
        st.hwnd = ptr::null_mut();
    }
}

#[cfg(windows)]
#[allow(clippy::too_many_arguments)]
unsafe extern "system" fn create_draw_panel(
    all_data: *mut Byte,
    all_data_size: i32,
    dw_style: Dword,
    h_parent_raw: Handle,
    u_id: u32,
    _h_menu_raw: Handle,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    win_form_id: Dword,
    unit_id: Dword,
    _h_design_raw: Handle,
    bl_in_design_mode: Bool,
) -> HUnit {
    let mut props = DrawPanelProps::default();
    if !props.load(all_data, all_data_size) {
        return 0;
    }
    let in_design = bl_in_design_mode != 0;
    if !ensure_drawpanel_class() {
        return 0;
    }
    let style = dw_style | w32::WS_CHILD | w32::WS_CLIPSIBLINGS;
    let hwnd = create_window_utf8(
        0,
        "_EL_DrawPanel",
        "",
        style,
        x,
        y,
        cx,
        cy,
        h_parent_raw,
        (u_id as usize) as Handle,
    );
    if hwnd.is_null() {
        return 0;
    }

    let mut state = Box::new(DrawPanelState::new(props, win_form_id, unit_id, in_design));
    state.hwnd = hwnd;
    apply_control_border(hwnd, state.props.border);
    state.recreate_pen();
    state.recreate_brush();
    state.recreate_font();
    if !in_design && state.props.auto_redraw != 0 {
        state.recreate_backing(false);
    }

    let hunit = ui_host::register_native_unit(
        hwnd,
        h_parent_raw,
        win_form_id,
        unit_id,
        in_design,
        DRAW_PANEL_KIND_TAG,
        state,
        Some(drawpanel_msg_handler),
        None,
        Some(drawpanel_on_nc_destroy),
    );
    if hunit == 0 {
        w32::DestroyWindow(hwnd);
        return 0;
    }
    hunit
}

#[cfg(windows)]
unsafe extern "system" fn notify_property_changed_draw_panel(
    h_unit: HUnit,
    index: i32,
    value: *mut UnitPropertyValue,
    tip: *mut *mut c_char,
) -> Bool {
    if !tip.is_null() {
        *tip = ptr::null_mut();
    }
    if value.is_null() {
        return 0;
    }
    let val = &*value;
    let _ = ui_host::with_unit_state::<DrawPanelState, ()>(h_unit, DRAW_PANEL_KIND_TAG, |st| {
        match index {
            0 => {
                let b = val.int_val.clamp(0, 5);
                if st.props.border != b {
                    st.props.border = b;
                    apply_control_border(st.hwnd, b);
                }
            }
            1 => {
                if st.props.back_color != val.color {
                    st.props.back_color = val.color;
                    st.recreate_backing(false);
                    if !st.hwnd.is_null() {
                        w32::InvalidateRect(st.hwnd, ptr::null(), 0);
                    }
                }
            }
            2 => {
                if !set_blob_from_prop(&mut st.props.pic, val) {
                    return;
                }
                st.drop_bg_pic();
                st.recreate_backing(false);
                if !st.hwnd.is_null() {
                    w32::InvalidateRect(st.hwnd, ptr::null(), 0);
                }
            }
            3 => {
                st.props.back_pic_mode = val.int_val.clamp(0, 2);
                st.recreate_backing(false);
                if !st.hwnd.is_null() {
                    w32::InvalidateRect(st.hwnd, ptr::null(), 0);
                }
            }
            4 => {
                let b = if val.bool_val != 0 { 1 } else { 0 };
                if st.props.auto_redraw != b {
                    st.props.auto_redraw = b;
                    if b != 0 {
                        st.recreate_backing(false);
                    } else {
                        st.drop_backing();
                    }
                }
            }
            5 => {
                st.props.unit = val.int_val.clamp(0, 5);
                st.recreate_font();
            }
            6 => {
                st.props.pen_style = val.int_val.clamp(0, 6);
                st.recreate_pen();
            }
            7 => {
                st.props.draw_rop2 = val.int_val.clamp(0, 15);
            }
            8 => {
                st.props.pen_width = val.int_val.max(0);
                st.recreate_pen();
            }
            9 => {
                st.props.pen_color = val.color;
                st.recreate_pen();
            }
            10 => {
                st.props.brush_style = val.int_val.clamp(0, 55);
                st.recreate_brush();
            }
            11 => {
                st.props.brush_color = val.color;
                st.recreate_brush();
            }
            12 => st.props.text_color = val.color,
            13 => st.props.text_back_color = val.color,
            14 => {
                if !set_blob_from_prop(&mut st.props.font, val) {
                    return;
                }
                st.recreate_font();
            }
            _ => {}
        }
    });
    0
}

#[cfg(windows)]
unsafe extern "system" fn get_property_data_draw_panel(
    h_unit: HUnit,
    index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    if out.is_null() {
        return 0;
    }
    let out_ref = &mut *out;
    ui_host::with_unit_state::<DrawPanelState, Bool>(h_unit, DRAW_PANEL_KIND_TAG, |st| {
        match index {
            0 => out_ref.int_val = st.props.border,
            1 => out_ref.color = st.props.back_color,
            2 => {
                out_ref.data = UnitPropertyBinary {
                    data: if st.props.pic.is_empty() {
                        ptr::null_mut()
                    } else {
                        st.props.pic.as_mut_ptr()
                    },
                    data_size: st.props.pic.len() as i32,
                };
            }
            3 => out_ref.int_val = st.props.back_pic_mode,
            4 => out_ref.bool_val = st.props.auto_redraw,
            5 => out_ref.int_val = st.props.unit,
            6 => out_ref.int_val = st.props.pen_style,
            7 => out_ref.int_val = st.props.draw_rop2,
            8 => out_ref.int_val = st.props.pen_width,
            9 => out_ref.color = st.props.pen_color,
            10 => out_ref.int_val = st.props.brush_style,
            11 => out_ref.color = st.props.brush_color,
            12 => out_ref.color = st.props.text_color,
            13 => out_ref.color = st.props.text_back_color,
            14 => {
                out_ref.data = UnitPropertyBinary {
                    data: if st.props.font.is_empty() {
                        ptr::null_mut()
                    } else {
                        st.props.font.as_mut_ptr()
                    },
                    data_size: st.props.font.len() as i32,
                };
            }
            15 | 16 => {
                let mut rc = w32::RECT::default();
                if !st.hwnd.is_null() && w32::IsWindow(st.hwnd) != 0 {
                    w32::GetClientRect(st.hwnd, &mut rc);
                }
                let mut pt = w32::POINT {
                    x: rc.right - rc.left,
                    y: rc.bottom - rc.top,
                };
                if st.props.unit != 0 && !st.hwnd.is_null() {
                    let dc = w32::GetDC(st.hwnd);
                    if !dc.is_null() {
                        let saved = w32::SaveDC(dc);
                        set_draw_unit(dc, st.props.unit);
                        gdi::DPtoLP(dc, &mut pt, 1);
                        if saved != 0 {
                            w32::RestoreDC(dc, saved);
                        }
                        w32::ReleaseDC(st.hwnd, dc);
                    }
                }
                out_ref.int_val = if index == 15 { pt.x } else { pt.y };
            }
            _ => return 0,
        }
        1
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data_draw_panel(h_unit: HUnit) -> Handle {
    ui_host::with_unit_state::<DrawPanelState, Handle>(h_unit, DRAW_PANEL_KIND_TAG, |st| {
        let mut wr = PropWriter::with_capacity(64 + st.props.font.len() + st.props.pic.len());
        st.props.save(&mut wr);
        wr.to_hglobal(None)
    })
    .unwrap_or(ptr::null_mut())
}

#[cfg(windows)]
unsafe extern "system" fn lang_cnv_draw_panel(
    all_data: *mut Byte,
    all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    param: isize,
) -> Handle {
    if all_data_size.is_null() || fn_cnv.is_none() {
        return ptr::null_mut();
    }
    let mut p = DrawPanelProps::default();
    if !p.load(all_data, *all_data_size) {
        return ptr::null_mut();
    }
    apply_lang_cnv_font(&mut p.font, fn_cnv, param);
    let mut wr = PropWriter::with_capacity(64 + p.font.len() + p.pic.len());
    p.save(&mut wr);
    wr.to_hglobal(Some(&mut *all_data_size))
}

// 5. All 28 DrawPanel Member Method Entry Helpers (`pub(crate)`)

#[cfg(windows)]
unsafe fn with_draw_panel<R>(
    unit: UnitRef,
    f: impl FnOnce(&mut DrawPanelState) -> R,
) -> Option<R> {
    let hunit = ui_host::resolve_unit_handle(unit.form_id, unit.unit_id, true);
    if hunit != 0 {
        return ui_host::with_unit_state::<DrawPanelState, R>(hunit, DRAW_PANEL_KIND_TAG, f);
    }
    #[cfg(target_pointer_width = "64")]
    let raw_hwnd = ((unit.form_id as usize) | ((unit.unit_id as usize) << 32)) as Handle;
    #[cfg(target_pointer_width = "32")]
    let raw_hwnd = (unit.form_id as usize) as Handle;
    if !raw_hwnd.is_null() && w32::IsWindow(raw_hwnd) != 0 {
        let h2 = ui_host::find_hunit_by_hwnd(raw_hwnd);
        if h2 != 0 {
            return ui_host::with_unit_state::<DrawPanelState, R>(h2, DRAW_PANEL_KIND_TAG, f);
        }
    }
    None
}

#[cfg(windows)]
unsafe fn find_draw_panel_ptr_from_args(args: &[MDataInf], idx: usize) -> *mut DrawPanelState {
    let Some(slot) = crate::runtime::value::arg_at(args, idx) else {
        return ptr::null_mut();
    };
    if slot.dt_data_type == SDT_NULL {
        return ptr::null_mut();
    }
    let hunit = if slot.dt_data_type == SDT_INT
        || slot.dt_data_type == SDT_INT_PTR
        || slot.dt_data_type == SDT_PTR
    {
        let h = if slot.dt_data_type == SDT_INT {
            (slot.value.int_val as u32) as usize as Handle
        } else {
            slot.value.uintptr_val as Handle
        };
        if !h.is_null() && w32::IsWindow(h) != 0 {
            ui_host::find_hunit_by_hwnd(h)
        } else {
            0
        }
    } else {
        let u = slot.value.unit;
        ui_host::resolve_unit_handle(u.form_id, u.unit_id, true)
    };
    if hunit == 0 {
        return ptr::null_mut();
    }
    ui_host::find_unit_state_ptr(hunit, DRAW_PANEL_KIND_TAG) as *mut DrawPanelState
}

pub(crate) fn dp_get_hdc(unit: UnitRef) -> edk::IntPtr {
    #[cfg(windows)]
    unsafe {
        edk::IntPtr(
            with_draw_panel(unit, |st| st.active_draw_dc as isize).unwrap_or(0),
        )
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        edk::IntPtr(0)
    }
}

pub(crate) fn dp_clear(
    unit: UnitRef,
    left: Option<i32>,
    top: Option<i32>,
    width: Option<i32>,
    height: Option<i32>,
) {
    #[cfg(windows)]
    unsafe {
        let _ = with_draw_panel(unit, |st| {
            st.run_draw_op(false, |s, hdc, update_write_pos| {
                let mut client_px = w32::RECT::default();
                w32::GetClientRect(s.hwnd, &mut client_px);
                let mut rc_px = client_px;
                if left.is_some() || top.is_some() || width.is_some() || height.is_some() {
                    let l_val = left.unwrap_or(0);
                    let t_val = top.unwrap_or(0);
                    let mut origin = w32::POINT { x: l_val, y: t_val };
                    gdi::LPtoDP(hdc, &mut origin, 1);
                    if left.is_some() {
                        rc_px.left = origin.x;
                    }
                    if top.is_some() {
                        rc_px.top = origin.y;
                    }
                    if let Some(w_val) = width {
                        let mut ext = w32::POINT {
                            x: l_val + w_val,
                            y: 0,
                        };
                        gdi::LPtoDP(hdc, &mut ext, 1);
                        rc_px.right = ext.x;
                    }
                    if let Some(h_val) = height {
                        let mut ext = w32::POINT {
                            x: 0,
                            y: t_val + h_val,
                        };
                        gdi::LPtoDP(hdc, &mut ext, 1);
                        rc_px.bottom = ext.y;
                    }
                    rc_px = normalize_rect(rc_px.left, rc_px.top, rc_px.right, rc_px.bottom);
                }
                gdi::SetMapMode(hdc, gdi::MM_TEXT);
                s.clear_panel_pixels(hdc, rc_px);
                if update_write_pos {
                    s.write_x = rc_px.left;
                    s.write_y = rc_px.top;
                }
            });
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, left, top, width, height);
    }
}

pub(crate) fn dp_get_pixel(unit: UnitRef, x: i32, y: i32) -> i32 {
    #[cfg(windows)]
    unsafe {
        with_draw_panel(unit, |st| {
            if st.hwnd.is_null() || w32::IsWindow(st.hwnd) == 0 {
                return -1;
            }
            let pref = if !st.active_draw_dc.is_null() {
                st.active_draw_dc
            } else if st.backing_dc.is_valid() && st.backing_bmp.is_valid() {
                st.backing_dc.get()
            } else {
                ptr::null_mut()
            };
            let surface = BorrowedOrWindowDC::new(st.hwnd, pref);
            if surface.get().is_null() {
                return -1;
            }
            set_draw_unit(surface.get(), st.props.unit);
            let clr = gdi::GetPixel(surface.get(), x, y);
            if clr == CLR_INVALID { -1 } else { clr as i32 }
        })
        .unwrap_or(-1)
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, x, y);
        -1
    }
}

pub(crate) fn dp_set_pixel(unit: UnitRef, x: i32, y: i32, color: i32) {
    #[cfg(windows)]
    unsafe {
        let _ = with_draw_panel(unit, |st| {
            st.run_draw_op(false, |_, hdc, _| {
                w32::SetPixelV(hdc, x, y, (color as u32) & 0x00FF_FFFF);
            });
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, x, y, color);
    }
}

pub(crate) fn dp_line_to(unit: UnitRef, x1: i32, y1: i32, x2: i32, y2: i32) {
    #[cfg(windows)]
    unsafe {
        let _ = with_draw_panel(unit, |st| {
            st.run_draw_op(false, |_, hdc, _| {
                w32::MoveToEx(hdc, x1, y1, ptr::null_mut());
                w32::LineTo(hdc, x2, y2);
            });
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, x1, y1, x2, y2);
    }
}

pub(crate) fn dp_ellipse(unit: UnitRef, x1: i32, y1: i32, x2: i32, y2: i32) {
    #[cfg(windows)]
    unsafe {
        let rc = normalize_rect(x1, y1, x2, y2);
        let _ = with_draw_panel(unit, |st| {
            st.run_draw_op(false, |_, hdc, _| {
                gdi::Ellipse(hdc, rc.left, rc.top, rc.right, rc.bottom);
            });
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, x1, y1, x2, y2);
    }
}

#[allow(clippy::too_many_arguments)]
pub(crate) fn dp_arc_to(
    unit: UnitRef,
    x1: i32,
    y1: i32,
    x2: i32,
    y2: i32,
    sx: i32,
    sy: i32,
    ex: i32,
    ey: i32,
) {
    #[cfg(windows)]
    unsafe {
        let rc = normalize_rect(x1, y1, x2, y2);
        let _ = with_draw_panel(unit, |st| {
            st.run_draw_op(false, |_, hdc, _| {
                gdi::Arc(hdc, rc.left, rc.top, rc.right, rc.bottom, sx, sy, ex, ey);
            });
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, x1, y1, x2, y2, sx, sy, ex, ey);
    }
}

#[allow(clippy::too_many_arguments)]
pub(crate) fn dp_chord(
    unit: UnitRef,
    x1: i32,
    y1: i32,
    x2: i32,
    y2: i32,
    sx: i32,
    sy: i32,
    ex: i32,
    ey: i32,
) {
    #[cfg(windows)]
    unsafe {
        let rc = normalize_rect(x1, y1, x2, y2);
        let _ = with_draw_panel(unit, |st| {
            st.run_draw_op(false, |_, hdc, _| {
                gdi::Chord(hdc, rc.left, rc.top, rc.right, rc.bottom, sx, sy, ex, ey);
            });
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, x1, y1, x2, y2, sx, sy, ex, ey);
    }
}

#[allow(clippy::too_many_arguments)]
pub(crate) fn dp_pie(
    unit: UnitRef,
    x1: i32,
    y1: i32,
    x2: i32,
    y2: i32,
    sx: i32,
    sy: i32,
    ex: i32,
    ey: i32,
) {
    #[cfg(windows)]
    unsafe {
        let rc = normalize_rect(x1, y1, x2, y2);
        let _ = with_draw_panel(unit, |st| {
            st.run_draw_op(false, |_, hdc, _| {
                gdi::Pie(hdc, rc.left, rc.top, rc.right, rc.bottom, sx, sy, ex, ey);
            });
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, x1, y1, x2, y2, sx, sy, ex, ey);
    }
}

pub(crate) fn dp_draw_rect(unit: UnitRef, x1: i32, y1: i32, x2: i32, y2: i32) {
    #[cfg(windows)]
    unsafe {
        let rc = normalize_rect(x1, y1, x2, y2);
        let _ = with_draw_panel(unit, |st| {
            st.run_draw_op(false, |_, hdc, _| {
                gdi::Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
            });
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, x1, y1, x2, y2);
    }
}

pub(crate) fn dp_fill_rect(unit: UnitRef, x1: i32, y1: i32, x2: i32, y2: i32) {
    #[cfg(windows)]
    unsafe {
        let mut rc = normalize_rect(x1, y1, x2, y2);
        if rc.bottom == rc.top {
            rc.bottom = rc.top + 1;
        }
        if rc.right == rc.left {
            rc.right = rc.left + 1;
        }
        let _ = with_draw_panel(unit, |st| {
            st.run_draw_op(false, |_, hdc, _| {
                let hbr = gdi::GetCurrentObject(hdc, gdi::OBJ_BRUSH);
                w32::FillRect(hdc, &rc, hbr);
            });
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, x1, y1, x2, y2);
    }
}

pub(crate) fn dp_round_rect(
    unit: UnitRef,
    x1: i32,
    y1: i32,
    x2: i32,
    y2: i32,
    rw: i32,
    rh: Option<i32>,
) {
    #[cfg(windows)]
    unsafe {
        let rc = normalize_rect(x1, y1, x2, y2);
        let rh_val = rh.unwrap_or(rw);
        let _ = with_draw_panel(unit, |st| {
            st.run_draw_op(false, |_, hdc, _| {
                w32::RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, rw, rh_val);
            });
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, x1, y1, x2, y2, rw, rh);
    }
}

pub(crate) fn dp_invert_rect(unit: UnitRef, x1: i32, y1: i32, x2: i32, y2: i32) {
    #[cfg(windows)]
    unsafe {
        let rc = normalize_rect(x1, y1, x2, y2);
        let _ = with_draw_panel(unit, |st| {
            st.run_draw_op(false, |_, hdc, _| {
                gdi::InvertRect(hdc, &rc);
            });
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, x1, y1, x2, y2);
    }
}

pub(crate) fn dp_polygon(unit: UnitRef, coords: &[i32], count_opt: Option<i32>) {
    #[cfg(windows)]
    unsafe {
        let mut n_pts = coords.len() / 2;
        if let Some(c) = count_opt {
            n_pts = if c <= 0 { 0 } else { n_pts.min(c as usize) };
        }
        if n_pts <= 1 {
            return;
        }
        let mut pts = Vec::with_capacity(n_pts);
        for i in 0..n_pts {
            pts.push(w32::POINT {
                x: coords[i * 2],
                y: coords[i * 2 + 1],
            });
        }
        let _ = with_draw_panel(unit, |st| {
            st.run_draw_op(false, |_, hdc, _| {
                gdi::Polygon(hdc, pts.as_ptr(), pts.len() as i32);
            });
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, coords, count_opt);
    }
}

#[allow(clippy::too_many_arguments)]
pub(crate) fn dp_draw_jb_rect(
    unit: UnitRef,
    left: i32,
    top: i32,
    width: i32,
    height: i32,
    dir: Option<i32>,
    first_color: i32,
    extra_colors: &[i32],
) {
    #[cfg(windows)]
    unsafe {
        let mode = dir.unwrap_or(2).clamp(1, 8);
        let mut colors = Vec::with_capacity(1 + extra_colors.len());
        colors.push((first_color as u32) & 0x00FF_FFFF);
        for &c in extra_colors {
            colors.push((c as u32) & 0x00FF_FFFF);
        }
        if colors.len() < 2 {
            return;
        }
        let _ = with_draw_panel(unit, |st| {
            st.run_draw_op(false, |s, hdc, _| {
                let mut client_px = w32::RECT::default();
                w32::GetClientRect(s.hwnd, &mut client_px);
                let mut p0 = w32::POINT { x: left, y: top };
                let mut p1 = w32::POINT {
                    x: left + width,
                    y: top + height,
                };
                gdi::LPtoDP(hdc, &mut p0, 1);
                gdi::LPtoDP(hdc, &mut p1, 1);
                gdi::SetMapMode(hdc, gdi::MM_TEXT);
                let rc = normalize_rect(p0.x, p0.y, p1.x, p1.y);
                if w32::IsRectEmpty(&rc) == 0 {
                    let _ = fill_gradient_rect(hdc, rc, Some(client_px), mode, &colors, w32::SRCCOPY);
                }
            });
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, left, top, width, height, dir, first_color, extra_colors);
    }
}

pub(crate) fn dp_set_write_pos(unit: UnitRef, x: Option<i32>, y: Option<i32>) {
    #[cfg(windows)]
    unsafe {
        let _ = with_draw_panel(unit, |st| {
            if st.hwnd.is_null() || w32::IsWindow(st.hwnd) == 0 {
                return;
            }
            let mut pt = w32::POINT {
                x: x.unwrap_or(0),
                y: y.unwrap_or(0),
            };
            let dc = w32::GetDC(st.hwnd);
            if !dc.is_null() {
                let saved = w32::SaveDC(dc);
                set_draw_unit(dc, st.props.unit);
                gdi::LPtoDP(dc, &mut pt, 1);
                if saved != 0 {
                    w32::RestoreDC(dc, saved);
                }
                w32::ReleaseDC(st.hwnd, dc);
            }
            if x.is_some() {
                st.write_x = pt.x;
            }
            if y.is_some() {
                st.write_y = pt.y;
            }
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, x, y);
    }
}

/// Shared handler for `[296] print`, `[297] sprint`, `[298] write`, `[299] say`.
/// `mode`: 0=print, 1=sprint, 2=write, 3=say.
pub(crate) fn dp_text_output_raw(args: &[MDataInf], mode: u8) {
    #[cfg(windows)]
    unsafe {
        let st_ptr = find_draw_panel_ptr_from_args(args, 0);
        if st_ptr.is_null() {
            return;
        }
        let st = &mut *st_ptr;
        let advance_line = mode == 0 || mode == 1;
        let is_sprint = mode == 1;
        let is_say = mode == 3;
        let first_idx = if is_say { 3usize } else { 1usize };

        let say_x = if is_say {
            crate::runtime::value::arg_at(args, 1).and_then(|s| {
                if s.dt_data_type != SDT_NULL && s.value.int_val != i32::MAX {
                    Some(s.value.int_val)
                } else {
                    None
                }
            })
        } else {
            None
        };
        let say_y = if is_say {
            crate::runtime::value::arg_at(args, 2).and_then(|s| {
                if s.dt_data_type != SDT_NULL && s.value.int_val != i32::MAX {
                    Some(s.value.int_val)
                } else {
                    None
                }
            })
        } else {
            None
        };

        let mut items: Vec<String> = Vec::new();
        if args.len() <= first_idx && advance_line {
            items.push(String::new());
        } else {
            for a in args.iter().skip(first_idx) {
                if let Some(text) = format_printable_arg(a) {
                    items.push(text);
                }
            }
        }

        st.run_draw_op(true, |s, hdc, update_write_pos| {
            const LINE_EXTRA_PX: i32 = 2;
            let mut client_px = w32::RECT::default();
            w32::GetClientRect(s.hwnd, &mut client_px);

            let mut pt = w32::POINT {
                x: s.write_x,
                y: s.write_y,
            };
            gdi::DPtoLP(hdc, &mut pt, 1);
            if is_say {
                if let Some(xv) = say_x {
                    pt.x = xv;
                }
                if let Some(yv) = say_y {
                    pt.y = yv;
                }
                gdi::LPtoDP(hdc, &mut pt, 1);
                gdi::DPtoLP(hdc, &mut pt, 1);
            }

            let mut area_pts = [
                w32::POINT {
                    x: client_px.left,
                    y: client_px.top,
                },
                w32::POINT {
                    x: client_px.right,
                    y: client_px.bottom,
                },
            ];
            gdi::DPtoLP(hdc, area_pts.as_mut_ptr(), 2);
            let draw_area = w32::RECT {
                left: area_pts[0].x,
                top: area_pts[0].y,
                right: area_pts[1].x,
                bottom: area_pts[1].y,
            };

            let mut extra_pts = [
                w32::POINT { x: 0, y: 0 },
                w32::POINT {
                    x: 0,
                    y: LINE_EXTRA_PX,
                },
            ];
            gdi::DPtoLP(hdc, extra_pts.as_mut_ptr(), 2);
            let extra_ly = extra_pts[1].y - extra_pts[0].y;

            let mut tm = gdi::TEXTMETRICW::default();
            if gdi::GetTextMetricsW(hdc, &mut tm) == 0 {
                return;
            }

            for text in &items {
                let bytes = text.as_bytes();
                let mut pos = 0usize;
                let mut first_iter = true;
                while pos < bytes.len() || (first_iter && advance_line) {
                    first_iter = false;
                    let mut nl = pos;
                    while nl < bytes.len() && bytes[nl] != b'\r' && bytes[nl] != b'\n' {
                        nl += 1;
                    }
                    let seg = &text[pos..nl];
                    let wseg: Vec<u16> = seg.encode_utf16().collect();
                    let mut ext = w32::SIZE {
                        cx: 0,
                        cy: tm.tmHeight,
                    };
                    if !wseg.is_empty() {
                        gdi::GetTextExtentPoint32W(hdc, wseg.as_ptr(), wseg.len() as i32, &mut ext);
                    }
                    if is_sprint && pt.y + ext.cy > draw_area.bottom {
                        let dy = pt.y + ext.cy - draw_area.bottom + extra_ly;
                        let mut exposed = w32::RECT::default();
                        if gdi::ScrollDC(
                            hdc,
                            0,
                            -dy,
                            &draw_area,
                            &draw_area,
                            ptr::null_mut(),
                            &mut exposed,
                        ) != 0
                        {
                            let mut exp_pts = [
                                w32::POINT {
                                    x: exposed.left,
                                    y: exposed.top,
                                },
                                w32::POINT {
                                    x: exposed.right,
                                    y: exposed.bottom,
                                },
                            ];
                            gdi::LPtoDP(hdc, exp_pts.as_mut_ptr(), 2);
                            s.clear_panel_pixels(
                                hdc,
                                w32::RECT {
                                    left: exp_pts[0].x,
                                    top: exp_pts[0].y,
                                    right: exp_pts[1].x,
                                    bottom: exp_pts[1].y,
                                },
                            );
                        }
                        pt.y -= dy;
                    }
                    if !wseg.is_empty() {
                        gdi::TextOutW(hdc, pt.x, pt.y, wseg.as_ptr(), wseg.len() as i32);
                    }
                    if nl < bytes.len() || advance_line {
                        pt.x = 0;
                        pt.y += ext.cy;
                        gdi::LPtoDP(hdc, &mut pt, 1);
                        pt.y += LINE_EXTRA_PX;
                        gdi::DPtoLP(hdc, &mut pt, 1);
                    } else {
                        pt.x += ext.cx;
                    }
                    if nl >= bytes.len() {
                        break;
                    }
                    pos = nl + 1;
                    if bytes[nl] == b'\r' && pos < bytes.len() && bytes[pos] == b'\n' {
                        pos += 1;
                    }
                }
            }

            if !is_say && update_write_pos {
                gdi::LPtoDP(hdc, &mut pt, 1);
                s.write_x = pt.x;
                s.write_y = pt.y;
            }
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (args, mode);
    }
}

pub(crate) fn dp_measure_text_raw(ret: *mut MDataInf, args: &[MDataInf], want_width: bool) {
    crate::runtime::value::write_int(ret, 0);
    #[cfg(windows)]
    unsafe {
        if args.len() < 2 {
            return;
        }
        let st_ptr = find_draw_panel_ptr_from_args(args, 0);
        if st_ptr.is_null() {
            return;
        }
        let st = &*st_ptr;
        if st.hwnd.is_null() || w32::IsWindow(st.hwnd) == 0 {
            return;
        }
        let Some(text) = format_printable_arg(&args[1]) else {
            return;
        };
        if text.is_empty() {
            return;
        }
        let wtext: Vec<u16> = text.encode_utf16().collect();
        if wtext.is_empty() {
            return;
        }
        let surface = BorrowedOrWindowDC::new(st.hwnd, st.active_draw_dc);
        if surface.get().is_null() {
            return;
        }
        st.prepare_dc(surface.get(), true);
        let mut sz = w32::SIZE::default();
        if gdi::GetTextExtentPoint32W(surface.get(), wtext.as_ptr(), wtext.len() as i32, &mut sz)
            != 0
        {
            crate::runtime::value::write_int(ret, if want_width { sz.cx } else { sz.cy });
        }
    }
    #[cfg(not(windows))]
    {
        let _ = (args, want_width);
    }
}

pub(crate) fn dp_draw_pic(
    unit: UnitRef,
    pic_handle: edk::IntPtr,
    left: i32,
    top: i32,
    width: Option<i32>,
    height: Option<i32>,
    draw_mode: Option<i32>,
) {
    #[cfg(windows)]
    unsafe {
        let pic = pic_handle.0 as usize;
        if pic == 0 {
            return;
        }
        let mode = draw_mode.unwrap_or(1);
        let _ = with_draw_panel(unit, |st| {
            st.run_draw_op(false, |_, hdc, _| {
                let mut origin = w32::POINT { x: left, y: top };
                let mut end_pt = w32::POINT {
                    x: left + width.unwrap_or(0),
                    y: top + height.unwrap_or(0),
                };
                gdi::LPtoDP(hdc, &mut origin, 1);
                gdi::LPtoDP(hdc, &mut end_pt, 1);
                gdi::SetMapMode(hdc, gdi::MM_TEXT);
                let dw = if width.is_some() {
                    end_pt.x - origin.x
                } else {
                    -1
                };
                let dh = if height.is_some() {
                    end_pt.y - origin.y
                } else {
                    -1
                };
                let _ = draw_picture_handle(hdc, pic, origin.x, origin.y, dw, dh, mode, true);
            });
        });
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, pic_handle, left, top, width, height, draw_mode);
    }
}

pub(crate) fn dp_measure_pic(unit: UnitRef, pic_handle: edk::IntPtr, want_width: bool) -> i32 {
    #[cfg(windows)]
    unsafe {
        let Some((w, h)) = query_picture_handle_size(pic_handle.0 as usize) else {
            return 0;
        };
        with_draw_panel(unit, |st| {
            if st.hwnd.is_null() || w32::IsWindow(st.hwnd) == 0 {
                return 0;
            }
            let mut pt = w32::POINT { x: w, y: h };
            if st.props.unit != 0 {
                let dc = w32::GetDC(st.hwnd);
                if !dc.is_null() {
                    let saved = w32::SaveDC(dc);
                    set_draw_unit(dc, st.props.unit);
                    gdi::DPtoLP(dc, &mut pt, 1);
                    if saved != 0 {
                        w32::RestoreDC(dc, saved);
                    }
                    w32::ReleaseDC(st.hwnd, dc);
                }
            }
            if want_width { pt.x } else { pt.y }
        })
        .unwrap_or(0)
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, pic_handle, want_width);
        0
    }
}

pub(crate) fn dp_copy_raw(args: &[MDataInf]) {
    #[cfg(windows)]
    unsafe {
        let src_ptr = find_draw_panel_ptr_from_args(args, 0);
        if src_ptr.is_null() {
            return;
        }
        let dst_ptr = if let Some(s) = crate::runtime::value::arg_at(args, 5) {
            if s.dt_data_type != SDT_NULL {
                find_draw_panel_ptr_from_args(args, 5)
            } else {
                src_ptr
            }
        } else {
            src_ptr
        };
        if dst_ptr.is_null() {
            return;
        }

        let src_unit = &*src_ptr;
        let dst_unit = &*dst_ptr;
        if src_unit.hwnd.is_null()
            || w32::IsWindow(src_unit.hwnd) == 0
            || dst_unit.hwnd.is_null()
            || w32::IsWindow(dst_unit.hwnd) == 0
        {
            return;
        }

        let opt_i32 = |idx: usize| -> Option<i32> {
            crate::runtime::value::arg_at(args, idx).and_then(|s| {
                if s.dt_data_type == SDT_NULL {
                    None
                } else {
                    Some(crate::runtime::value::read_i32(&s))
                }
            })
        };

        let rop = opt_i32(8).map(map_draw_rop).unwrap_or(w32::SRCCOPY);
        let dst_screen = BorrowedOrWindowDC::new(dst_unit.hwnd, dst_unit.active_draw_dc);
        if dst_screen.get().is_null() {
            return;
        }
        let dst_backing = if dst_unit.backing_dc.is_valid() && dst_unit.backing_bmp.is_valid() {
            dst_unit.backing_dc.get()
        } else {
            ptr::null_mut()
        };
        let src_backing = if src_unit.backing_dc.is_valid() && src_unit.backing_bmp.is_valid() {
            src_unit.backing_dc.get()
        } else {
            ptr::null_mut()
        };
        let src_pref = if !src_backing.is_null() {
            src_backing
        } else if core::ptr::eq(src_ptr, dst_ptr) {
            dst_screen.get()
        } else {
            src_unit.active_draw_dc
        };
        let src_dc = BorrowedOrWindowDC::new(src_unit.hwnd, src_pref);
        if src_dc.get().is_null() {
            return;
        }

        set_draw_unit(src_dc.get(), src_unit.props.unit);
        let sx_l = opt_i32(1).unwrap_or(0);
        let sy_l = opt_i32(2).unwrap_or(0);
        let w_arg = opt_i32(3);
        let h_arg = opt_i32(4);
        let mut from_pt = w32::POINT { x: sx_l, y: sy_l };
        let mut end_pt = w32::POINT {
            x: sx_l + w_arg.unwrap_or(0),
            y: sy_l + h_arg.unwrap_or(0),
        };
        gdi::LPtoDP(src_dc.get(), &mut from_pt, 1);
        gdi::LPtoDP(src_dc.get(), &mut end_pt, 1);
        gdi::SetMapMode(src_dc.get(), gdi::MM_TEXT);

        let mut src_client = w32::RECT::default();
        w32::GetClientRect(src_unit.hwnd, &mut src_client);
        let copy_w = if w_arg.is_some() {
            end_pt.x - from_pt.x
        } else {
            src_client.right - src_client.left
        };
        let copy_h = if h_arg.is_some() {
            end_pt.y - from_pt.y
        } else {
            src_client.bottom - src_client.top
        };
        if copy_w <= 0 || copy_h <= 0 {
            return;
        }

        set_draw_unit(dst_screen.get(), dst_unit.props.unit);
        let mut to_pt = w32::POINT {
            x: opt_i32(6).unwrap_or(0),
            y: opt_i32(7).unwrap_or(0),
        };
        gdi::LPtoDP(dst_screen.get(), &mut to_pt, 1);
        gdi::SetMapMode(dst_screen.get(), gdi::MM_TEXT);

        w32::BitBlt(
            dst_screen.get(),
            to_pt.x,
            to_pt.y,
            copy_w,
            copy_h,
            src_dc.get(),
            from_pt.x,
            from_pt.y,
            rop,
        );
        if !dst_backing.is_null() && dst_backing != dst_screen.get() {
            let dst_buf = BorrowedOrWindowDC::new(dst_unit.hwnd, dst_backing);
            if !dst_buf.get().is_null() {
                gdi::SetMapMode(dst_buf.get(), gdi::MM_TEXT);
                w32::BitBlt(
                    dst_buf.get(),
                    to_pt.x,
                    to_pt.y,
                    copy_w,
                    copy_h,
                    src_dc.get(),
                    from_pt.x,
                    from_pt.y,
                    rop,
                );
            }
        }
    }
    #[cfg(not(windows))]
    {
        let _ = args;
    }
}

pub(crate) fn dp_get_pic(unit: UnitRef, req_w: Option<i32>, req_h: Option<i32>) -> edk::Bytes {
    #[cfg(windows)]
    unsafe {
        let bmp = with_draw_panel(unit, |st| {
            if st.hwnd.is_null() || w32::IsWindow(st.hwnd) == 0 {
                return Vec::new();
            }
            let mut rc = w32::RECT::default();
            w32::GetClientRect(st.hwnd, &mut rc);
            let cw = rc.right - rc.left;
            let ch = rc.bottom - rc.top;
            if cw <= 0 || ch <= 0 {
                return Vec::new();
            }
            let rw = req_w.unwrap_or(0);
            let rh = req_h.unwrap_or(0);
            if st.backing_dc.is_valid() && st.backing_bmp.is_valid() {
                capture_hdc_to_bmp24(st.backing_dc.get(), cw, ch, rw, rh)
            } else {
                let wdc = w32::GetDC(st.hwnd);
                if wdc.is_null() {
                    return Vec::new();
                }
                let out = capture_hdc_to_bmp24(wdc, cw, ch, rw, rh);
                w32::ReleaseDC(st.hwnd, wdc);
                out
            }
        })
        .unwrap_or_default();
        edk::Bytes(bmp)
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, req_w, req_h);
        edk::Bytes::new()
    }
}

pub(crate) fn dp_cnv_unit(unit: UnitRef, coord: i32, mode: i32) -> i32 {
    #[cfg(windows)]
    unsafe {
        with_draw_panel(unit, |st| {
            if st.hwnd.is_null() || w32::IsWindow(st.hwnd) == 0 {
                return 0;
            }
            let mut pt = if mode == 2 || mode == 4 {
                w32::POINT { x: 0, y: coord }
            } else {
                w32::POINT { x: coord, y: 0 }
            };
            let dc = w32::GetDC(st.hwnd);
            if !dc.is_null() {
                let saved = w32::SaveDC(dc);
                set_draw_unit(dc, st.props.unit);
                if mode == 3 || mode == 4 {
                    gdi::DPtoLP(dc, &mut pt, 1);
                } else {
                    gdi::LPtoDP(dc, &mut pt, 1);
                }
                if saved != 0 {
                    w32::RestoreDC(dc, saved);
                }
                w32::ReleaseDC(st.hwnd, dc);
            }
            if mode == 2 || mode == 4 { pt.y } else { pt.x }
        })
        .unwrap_or(0)
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, coord, mode);
        0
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(7);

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

#[cfg(all(test, windows))]
mod tests {
    use super::*;
    use crate::runtime::ui_common;

    #[test]
    fn draw_panel_live_auto_redraw_primitives_gradient_pic_and_capture() {
        let _guard = crate::TEST_HOST_LOCK
            .lock()
            .unwrap_or_else(|e| e.into_inner());
        let prev_notify = edk::host::get_notify_sys();
        edk::host::set_notify_sys(None);
        unsafe {
            ensure_window_class_registered("KrnlnRsDpTestHost", 0, ptr::null_mut());
            let host = create_window_utf8(
                0,
                "KrnlnRsDpTestHost",
                "",
                w32::WS_POPUP,
                0,
                0,
                240,
                180,
                ptr::null_mut(),
                ptr::null_mut(),
            );
            assert!(!host.is_null());

            let mut init = DrawPanelProps::default();
            init.auto_redraw = 1;
            init.back_color = 0x00FF_FFFF;
            init.brush_style = 1;
            init.brush_color = 0x0000_00FF; // red
            let mut wr = PropWriter::new();
            init.save(&mut wr);
            let mut blob = wr.into_bytes();

            let fid = 0x7007u32;
            let uid = 0x0008_0001u32;
            let hunit = create_draw_panel(
                blob.as_mut_ptr(),
                blob.len() as i32,
                w32::WS_VISIBLE,
                host,
                701,
                ptr::null_mut(),
                0,
                0,
                160,
                120,
                fid,
                uid,
                ptr::null_mut(),
                0,
            );
            assert_ne!(hunit, 0);
            let hwnd = ui_host::get_hwnd_of_cwnd_object(hunit);
            assert!(!hwnd.is_null() && w32::IsWindow(hwnd) != 0);
            assert_eq!(
                w32::SendMessageW(hwnd, ui_common::WM_EDK_QUERY_REFLECT, 0, 0),
                ui_common::EDK_REFLECT_MAGIC
            );

            let uref = UnitRef {
                form_id: fid,
                unit_id: uid,
            };

            // Read-only width/height props (15/16)
            let mut out = UnitPropertyValue::zeroed();
            assert_eq!(get_property_data_draw_panel(hunit, 15, &mut out), 1);
            assert_eq!(out.int_val, 160);
            assert_eq!(get_property_data_draw_panel(hunit, 16, &mut out), 1);
            assert_eq!(out.int_val, 120);

            // SetPixel + GetPixel on backing DC
            dp_set_pixel(uref, 10, 12, 0x0012_3456);
            assert_eq!(dp_get_pixel(uref, 10, 12), 0x0012_3456);

            // Primitives + multi-stop gradient + polygon + capture BMP24
            dp_fill_rect(uref, 20, 20, 40, 40);
            assert_eq!(dp_get_pixel(uref, 25, 25), 0x0000_00FF);
            dp_line_to(uref, 0, 0, 15, 15);
            dp_ellipse(uref, 50, 10, 80, 40);
            dp_round_rect(uref, 10, 50, 60, 90, 8, None);
            dp_polygon(uref, &[70, 50, 100, 50, 85, 80], None);
            dp_draw_jb_rect(uref, 100, 10, 40, 40, Some(2), 0x0000_00FF, &[0x00FF_0000]);

            // Load image via runtime::image + measure + draw
            let captured = dp_get_pic(uref, None, None);
            assert!(captured.len() > 54 && &captured[..2] == b"BM");
            let pic_id = image::load_picture_bytes(&captured);
            assert!(pic_id > 0);
            assert_eq!(dp_measure_pic(uref, edk::IntPtr(pic_id as isize), true), 160);
            assert_eq!(dp_measure_pic(uref, edk::IntPtr(pic_id as isize), false), 120);
            dp_draw_pic(
                uref,
                edk::IntPtr(pic_id as isize),
                0,
                0,
                Some(32),
                Some(24),
                Some(1),
            );
            assert!(image::unload_picture(pic_id));

            // Unit conversion in 0.1mm mode (unit=1)
            let mut v = UnitPropertyValue::zeroed();
            v.int_val = 1;
            notify_property_changed_draw_panel(hunit, 5, &mut v, ptr::null_mut());
            let px_for_100 = dp_cnv_unit(uref, 100, 1);
            assert!(px_for_100 > 0);
            let round_back = dp_cnv_unit(uref, px_for_100, 3);
            assert!((round_back - 100).abs() <= 5);

            // Pattern brush 0..55 smoke
            for bs in [0i32, 1, 2, 7, 8, 30, 55] {
                let hbr = ScopedHBrush::new(create_draw_brush(bs, 0x0033_6699));
                assert!(hbr.is_valid(), "brush_style {bs} failed");
            }

            w32::DestroyWindow(host);
        }
        edk::host::set_notify_sys(prev_notify);
    }
}
