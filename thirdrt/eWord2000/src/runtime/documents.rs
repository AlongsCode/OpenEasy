//! 「Word文档集」组件运行时状态与命令方法。

use edk::abi::*;

use crate::com::{ComDispatch, Variant};

use super::dispid;

pub struct WordDocumentsState {
    pub form_id: Dword,
    pub unit_id: Dword,
    pub hwnd: Handle,
    pub documents: Option<ComDispatch>,
    pub document: Option<ComDispatch>,
    pub page_setup: Option<ComDispatch>,
    pub selection: Option<ComDispatch>,
    pub font: Option<ComDispatch>,
}

impl WordDocumentsState {
    pub fn new(form_id: Dword, unit_id: Dword, hwnd: Handle) -> Self {
        Self {
            form_id,
            unit_id,
            hwnd,
            documents: None,
            document: None,
            page_setup: None,
            selection: None,
            font: None,
        }
    }

    pub fn clear(&mut self) {
        self.font = None;
        self.selection = None;
        self.page_setup = None;
        self.document = None;
        self.documents = None;
    }

    pub fn ensure_selection(&mut self) -> Option<ComDispatch> {
        if let Some(sel) = &self.selection {
            return Some(sel.clone());
        }
        let docs = self.documents.as_ref()?;
        let app = docs.get_disp(dispid::DOCS_PARENT)?;
        let sel = app.get_disp(dispid::APP_SELECTION)?;
        self.selection = Some(sel.clone());
        Some(sel)
    }

    pub(super) fn ensure_font(&mut self) -> Option<ComDispatch> {
        if let Some(f) = &self.font {
            return Some(f.clone());
        }
        let sel = self.ensure_selection()?;
        let f = sel.get_disp(dispid::SEL_FONT)?;
        self.font = Some(f.clone());
        Some(f)
    }

    pub(super) fn ensure_page_setup(&mut self) -> Option<ComDispatch> {
        if let Some(ps) = &self.page_setup {
            return Some(ps.clone());
        }
        let doc = self.document.as_ref()?;
        let ps = doc.get_disp(dispid::DOC_PAGE_SETUP)?;
        self.page_setup = Some(ps.clone());
        Some(ps)
    }

    pub fn set_word_app(&mut self, app_disp: &ComDispatch, auto_add_doc: bool) -> bool {
        self.clear();
        let Some(docs) = app_disp.get_disp(dispid::APP_DOCUMENTS) else {
            return false;
        };
        let doc = if auto_add_doc {
            docs.call_disp(
                dispid::DOCS_ADD,
                &[
                    Variant::missing(),
                    Variant::missing(),
                    Variant::missing(),
                    Variant::missing(),
                ],
            )
        } else {
            None
        };
        self.documents = Some(docs);
        self.document = doc;
        if auto_add_doc {
            if self.document.is_none() {
                return false;
            }
            let _ = self.ensure_selection();
        }
        true
    }

    pub fn add_document(&mut self) -> bool {
        let Some(docs) = &self.documents else {
            return false;
        };
        let Some(doc) = docs.call_disp(
            dispid::DOCS_ADD,
            &[
                Variant::missing(),
                Variant::missing(),
                Variant::missing(),
                Variant::missing(),
            ],
        ) else {
            return false;
        };
        self.page_setup = None;
        self.font = None;
        self.selection = None;
        self.document = Some(doc);
        let _ = self.ensure_selection();
        true
    }

    pub fn open(&mut self, filename: &str) -> bool {
        let Some(docs) = &self.documents else {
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
        ];
        let Some(doc) = docs.call_disp(dispid::DOCS_OPEN, &args) else {
            return false;
        };
        self.page_setup = None;
        self.font = None;
        self.selection = None;
        self.document = Some(doc);
        let _ = self.ensure_selection();
        true
    }

    pub fn close(&mut self) -> bool {
        let Some(doc) = self.document.take() else {
            return false;
        };
        self.page_setup = None;
        self.font = None;
        self.selection = None;
        doc.call_method(
            dispid::DOC_CLOSE,
            &[Variant::missing(), Variant::missing(), Variant::missing()],
        )
        .is_ok()
    }

    pub fn save_as(&self, filename: &str) {
        if let Some(doc) = &self.document {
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
            ];
            let _ = doc.call_method(dispid::DOC_SAVE_AS, &args);
        }
    }

    pub fn run_macro(&self, macro_name: &str, extra_args: &[Variant]) -> bool {
        let app = self
            .document
            .as_ref()
            .and_then(|d| d.get_disp(dispid::DOC_APPLICATION))
            .or_else(|| {
                self.documents
                    .as_ref()
                    .and_then(|ds| ds.get_disp(dispid::DOCS_PARENT))
            });
        let Some(app) = app else {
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
        if let Some(doc) = &self.document {
            let _ = doc.call_method(dispid::DOC_PRINT_PREVIEW, &[]);
        }
    }

    pub fn close_print_preview(&self) {
        if let Some(doc) = &self.document {
            let _ = doc.call_method(dispid::DOC_CLOSE_PRINT_PREVIEW, &[]);
        }
    }

    pub fn activate_doc(&self) {
        if let Some(doc) = &self.document {
            let _ = doc.call_method(dispid::DOC_ACTIVATE, &[]);
        }
    }

    #[allow(clippy::too_many_arguments)]
    pub fn print_out(
        &self,
        background: bool,
        append: bool,
        range: i32,
        output_file_name: &str,
        from: &str,
        to: &str,
        item: i32,
        copies: i32,
        pages: &str,
        page_type: i32,
        print_to_file: bool,
        collate: bool,
        zoom_col: i32,
        zoom_row: i32,
        zoom_width: i32,
        zoom_height: i32,
    ) {
        let Some(doc) = &self.document else {
            return;
        };
        let opt_str = |s: &str| {
            if s.is_empty() {
                Variant::missing()
            } else {
                Variant::from_str(s)
            }
        };
        let args = [
            Variant::from_bool(background),
            Variant::from_bool(append),
            Variant::from_i32(range),
            opt_str(output_file_name),
            opt_str(from),
            opt_str(to),
            Variant::from_i32(item),
            Variant::from_i32(copies.max(1)),
            opt_str(pages),
            Variant::from_i32(page_type),
            Variant::from_bool(print_to_file),
            Variant::from_bool(collate),
            Variant::missing(), // ActivePrinterMacGX
            Variant::missing(), // ManualDuplexPrint
            Variant::from_i32(zoom_col),
            Variant::from_i32(zoom_row),
            Variant::from_i32(zoom_width),
            Variant::from_i32(zoom_height),
        ];
        let _ = doc.call_method(dispid::DOC_PRINT_OUT, &args);
    }

    pub fn keyboard_input(&mut self, kind: i32, text: &str) {
        let Some(sel) = self.ensure_selection() else {
            return;
        };
        match kind {
            0 => {
                let _ = sel.call_method(dispid::SEL_TYPE_TEXT, &[Variant::from_str(text)]);
            }
            1 => {
                let _ = sel.call_method(dispid::SEL_TYPE_PARAGRAPH, &[]);
            }
            2 => {
                let _ = sel.call_method(dispid::SEL_TYPE_BACKSPACE, &[]);
            }
            _ => {}
        }
    }

    pub fn select_all(&mut self) {
        let Some(sel) = self.ensure_selection() else {
            return;
        };
        let _ = sel.put_prop(dispid::SEL_START, Variant::from_i32(0));
        let len = sel.get_i32(dispid::SEL_STORY_LENGTH);
        let _ = sel.put_prop(dispid::SEL_END, Variant::from_i32(len));
    }

    pub fn go_to(&mut self, what: i32, which: i32, count: i32, name: &str) {
        let Some(sel) = self.ensure_selection() else {
            return;
        };
        let v_name = if name.is_empty() {
            Variant::missing()
        } else {
            Variant::from_str(name)
        };
        let _ = sel.call_method(
            dispid::SEL_GOTO,
            &[
                Variant::from_i32(what),
                Variant::from_i32(which),
                Variant::from_i32(count),
                v_name,
            ],
        );
    }

    pub fn move_selection(&mut self, dir_dispid: crate::com::DISPID, unit: i32, count: i32, extend: i32) {
        let Some(sel) = self.ensure_selection() else {
            return;
        };
        let _ = sel.call_method(
            dir_dispid,
            &[
                Variant::from_i32(unit),
                Variant::from_i32(count),
                Variant::from_i32(extend),
            ],
        );
    }
}
