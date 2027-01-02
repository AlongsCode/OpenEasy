//! 「Excel工作簿」组件运行时状态与命令方法。

use edk::abi::*;

use crate::com::{ComDispatch, Variant};

use super::dispid;

pub struct ExcelWorkbookState {
    pub form_id: Dword,
    pub unit_id: Dword,
    pub hwnd: Handle,
    pub books: Option<ComDispatch>,
    pub book: Option<ComDispatch>,
    pub sheets: Option<ComDispatch>,
    pub sheet: Option<ComDispatch>,
    pub range: Option<ComDispatch>,
    pub range_first: String,
    pub range_last: String,
}

impl ExcelWorkbookState {
    pub fn new(form_id: Dword, unit_id: Dword, hwnd: Handle) -> Self {
        Self {
            form_id,
            unit_id,
            hwnd,
            books: None,
            book: None,
            sheets: None,
            sheet: None,
            range: None,
            range_first: String::new(),
            range_last: String::new(),
        }
    }

    pub fn clear(&mut self) {
        self.range = None;
        self.sheet = None;
        self.sheets = None;
        self.book = None;
        self.books = None;
        self.range_first.clear();
        self.range_last.clear();
    }

    pub fn set_excel_app(&mut self, app_disp: &ComDispatch) -> bool {
        self.clear();
        let Some(books) = app_disp.get_disp(dispid::APP_WORKBOOKS) else {
            return false;
        };
        let added_book = books.call_disp(dispid::BOOKS_ADD, &[Variant::missing()]);
        let book = added_book.or_else(|| app_disp.get_disp(dispid::APP_APPLICATION));
        let Some(book) = book else {
            self.books = Some(books);
            return false;
        };
        let sheets = book.get_disp(dispid::BOOK_SHEETS);
        let sheet = sheets
            .as_ref()
            .and_then(|s| s.get_disp_args(dispid::SHEETS_ITEM, &[Variant::from_i32(1)]));

        self.books = Some(books);
        self.book = Some(book);
        self.sheets = sheets;
        self.sheet = sheet;
        true
    }

    pub fn open(&mut self, filename: &str) -> bool {
        let Some(books) = &self.books else {
            return false;
        };
        let args = [
            Variant::from_str(filename),
            Variant::missing(),
            Variant::missing(),
            Variant::missing(),
            Variant::missing(),
            Variant::missing(),
            Variant::missing(),
            Variant::missing(),
            Variant::missing(),
            Variant::missing(),
            Variant::missing(),
            Variant::missing(),
            Variant::missing(),
        ];
        let Some(book) = books.call_disp(dispid::BOOKS_OPEN, &args) else {
            return false;
        };
        let sheets = book.get_disp(dispid::BOOK_SHEETS);
        let sheet = sheets
            .as_ref()
            .and_then(|s| s.get_disp_args(dispid::SHEETS_ITEM, &[Variant::from_i32(1)]));
        self.range = None;
        self.book = Some(book);
        self.sheets = sheets;
        self.sheet = sheet;
        true
    }

    pub fn close(&self) {
        if let Some(books) = &self.books {
            let _ = books.call_method(dispid::BOOKS_CLOSE, &[]);
        }
    }

    pub fn save_as(&self, filename: &str) {
        let target = self.sheet.as_ref().or(self.book.as_ref());
        if let Some(disp) = target {
            let args = [
                Variant::from_str(filename),
                Variant::missing(),
                Variant::missing(),
                Variant::missing(),
                Variant::missing(),
                Variant::missing(),
                Variant::missing(),
                Variant::missing(),
                Variant::missing(),
            ];
            let _ = disp.call_method(dispid::SHEET_SAVE_AS, &args);
        }
    }

    pub fn run_macro(&self, macro_name: &str, extra_args: &[Variant]) -> bool {
        let Some(book) = &self.book else {
            return false;
        };
        let Some(app) = book.get_disp(dispid::BOOK_APPLICATION) else {
            return false;
        };
        let mut call_args = Vec::with_capacity(31);
        call_args.push(Variant::from_str(macro_name));
        for a in extra_args.iter().take(20) {
            call_args.push(a.clone());
        }
        while call_args.len() < 31 {
            call_args.push(Variant::missing());
        }
        app.call_method(dispid::APP_RUN, &call_args).is_ok()
    }

    pub fn print_preview(&self) {
        if let Some(sheets) = &self.sheets {
            let _ = sheets.call_method(dispid::SHEETS_PRINT_PREVIEW, &[Variant::missing()]);
        }
    }

    #[allow(clippy::too_many_arguments)]
    pub fn print_out(
        &self,
        from: i32,
        to: i32,
        copies: i32,
        preview: bool,
        active_printer: &str,
        print_to_file: bool,
        collate: bool,
        pr_to_file_name: &str,
    ) {
        let Some(sheets) = &self.sheets else {
            return;
        };
        let v_from = if from > 0 {
            Variant::from_i32(from)
        } else {
            Variant::missing()
        };
        let v_to = if to > 0 {
            Variant::from_i32(to)
        } else {
            Variant::missing()
        };
        let v_copies = Variant::from_i32(copies.max(1));
        let v_preview = Variant::from_bool(preview);
        let v_printer = if active_printer.is_empty() {
            Variant::missing()
        } else {
            Variant::from_str(active_printer)
        };
        let v_to_file = Variant::from_bool(print_to_file);
        let v_collate = Variant::from_bool(collate);
        let v_out_name = if pr_to_file_name.is_empty() {
            Variant::missing()
        } else {
            Variant::from_str(pr_to_file_name)
        };
        let _ = sheets.call_method(
            dispid::SHEETS_PRINT_OUT,
            &[
                v_from,
                v_to,
                v_copies,
                v_preview,
                v_printer,
                v_to_file,
                v_collate,
                v_out_name,
            ],
        );
    }

    pub fn activate_sheet(&self) {
        if let Some(sheet) = &self.sheet {
            let _ = sheet.call_method(dispid::SHEET_ACTIVATE, &[]);
        }
    }

    pub fn activate_book(&self) {
        if let Some(book) = &self.book {
            let _ = book.call_method(dispid::BOOK_ACTIVATE, &[]);
        }
    }

    pub fn add_sheet(&self) {
        if let Some(sheets) = &self.sheets {
            let _ = sheets.call_method(
                dispid::SHEETS_ADD,
                &[
                    Variant::missing(),
                    Variant::missing(),
                    Variant::from_i32(1),
                    Variant::missing(),
                ],
            );
        }
    }

    pub fn delete_sheet(&self) {
        if let Some(sheet) = &self.sheet {
            let _ = sheet.call_method(dispid::SHEET_DELETE, &[]);
        }
    }

    pub fn move_sheet_after(&self, target_key: Variant) {
        let (Some(sheet), Some(sheets)) = (&self.sheet, &self.sheets) else {
            return;
        };
        let Some(target) = sheets.get_disp_args(dispid::SHEETS_ITEM, &[target_key]) else {
            return;
        };
        let _ = sheet.call_method(
            dispid::SHEET_MOVE,
            &[Variant::missing(), Variant::from_dispatch(&target)],
        );
    }

    #[allow(clippy::too_many_arguments)]
    pub fn add_picture(
        &self,
        filename: &str,
        link_to_file: bool,
        save_with_doc: bool,
        left: f32,
        top: f32,
        width: f32,
        height: f32,
    ) {
        let Some(sheet) = &self.sheet else {
            return;
        };
        let Some(shapes) = sheet.get_disp(dispid::SHEET_SHAPES) else {
            return;
        };
        let _ = shapes.call_method(
            dispid::SHAPES_ADD_PICTURE,
            &[
                Variant::from_str(filename),
                Variant::from_i32(if link_to_file { -1 } else { 0 }),
                Variant::from_i32(if save_with_doc { -1 } else { 0 }),
                Variant::from_f32(left),
                Variant::from_f32(top),
                Variant::from_f32(width),
                Variant::from_f32(height),
            ],
        );
    }

    pub fn clear_range(&self) {
        if let Some(range) = &self.range {
            let _ = range.call_method(dispid::RANGE_CLEAR, &[]);
        }
    }

    pub fn merge_range(&self) {
        if let Some(range) = &self.range {
            let _ = range.call_method(dispid::RANGE_MERGE, &[Variant::missing()]);
        }
    }

    pub fn unmerge_range(&self) {
        if let Some(range) = &self.range {
            let _ = range.call_method(dispid::RANGE_UNMERGE, &[]);
        }
    }

    pub fn select_range(&self) {
        if let Some(range) = &self.range {
            let _ = range.call_method(dispid::RANGE_SELECT, &[]);
        }
    }

    pub fn auto_fit(&self) {
        if let Some(range) = &self.range {
            if let Some(cols) = range.get_disp(dispid::RANGE_COLUMNS) {
                let _ = cols.call_method(dispid::RANGE_AUTO_FIT, &[]);
            }
        }
    }

    pub fn border_around(&self, line_style: i32, weight: i32, rgb_color: i32) {
        if let Some(range) = &self.range {
            let _ = range.call_method(
                dispid::RANGE_BORDER_AROUND,
                &[
                    Variant::from_i32(line_style),
                    Variant::from_i32(weight),
                    Variant::missing(),
                    Variant::from_i32(rgb_color),
                ],
            );
        }
    }
}
