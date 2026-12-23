use crate::client::*;
use edk::{abi::*, host};
use mailparse::{DispositionType, MailHeaderMap, ParsedMail};
use std::{
    ffi::{c_char, c_void, CStr},
    ptr,
};
type Text = *mut c_char;
type Ptr = *mut c_void;
#[repr(C, packed)]
#[derive(Clone, Copy, Default)]
struct Attachment {
    size: i32,
    kind: Text,
    filename: Text,
    encoding: Text,
    bytes: *mut u8,
    inline: i32,
    name: Text,
}
#[repr(C, packed)]
#[derive(Clone, Copy, Default)]
struct Mail {
    from: Text,
    subject: Text,
    date: f64,
    size: i32,
    content: Text,
    count: i32,
    attachments: Ptr,
    sender: Text,
    reply: Text,
    raw: Text,
    html: Text,
}
unsafe fn boxed<T>(v: T) -> *mut T {
    let p = host::alloc(size_of::<T>()).cast::<T>();
    if !p.is_null() {
        p.write_unaligned(v)
    }
    p
}
pub unsafe fn text(p: Text) -> String {
    if p.is_null() {
        String::new()
    } else {
        CStr::from_ptr(p).to_string_lossy().into_owned()
    }
}
unsafe fn copy(p: Text) -> Text {
    host::clone_text(&text(p))
}
unsafe fn parts(a: Ptr) -> Vec<*mut Attachment> {
    if a.is_null() {
        return vec![];
    }
    let n = a.cast::<i32>().add(1).read_unaligned().max(0) as usize;
    let p = a.cast::<u8>().add(8).cast::<*mut Attachment>();
    (0..n)
        .map(|i| p.add(i).read_unaligned())
        .filter(|x| !x.is_null())
        .collect()
}
unsafe fn duplicate(a: Ptr) -> Ptr {
    let mut v = Vec::new();
    for p in parts(a) {
        let x = p.read_unaligned();
        v.push(boxed(Attachment {
            kind: copy(x.kind),
            filename: copy(x.filename),
            encoding: copy(x.encoding),
            name: copy(x.name),
            bytes: host::clone_bin(edk::marshal::bin_to_slice(x.bytes)),
            ..x
        }));
    }
    host::clone_array(&v)
}
impl Mail {
    unsafe fn destroy(self) {
        for p in [
            self.from,
            self.subject,
            self.content,
            self.sender,
            self.reply,
            self.raw,
            self.html,
        ] {
            host::free(p.cast())
        }
        for p in parts(self.attachments) {
            let a = p.read_unaligned();
            for s in [a.kind, a.filename, a.encoding, a.name] {
                host::free(s.cast())
            }
            host::free(a.bytes.cast());
            host::free(p.cast());
        }
        host::free(self.attachments)
    }
    unsafe fn dup(self) -> Self {
        Self {
            from: copy(self.from),
            subject: copy(self.subject),
            content: copy(self.content),
            sender: copy(self.sender),
            reply: copy(self.reply),
            raw: copy(self.raw),
            html: copy(self.html),
            attachments: duplicate(self.attachments),
            ..self
        }
    }
}
fn header(m: &ParsedMail, k: &str) -> String {
    m.headers.get_first_value(k).unwrap_or_default()
}
fn address(m: &ParsedMail, k: &str) -> (String, String) {
    let Some(h) = m.headers.get_first_header(k) else {
        return Default::default();
    };
    if let Ok(list) = mailparse::addrparse_header(h) {
        if let Some(mailparse::MailAddr::Single(a)) = list.first() {
            return (a.addr.clone(), a.display_name.clone().unwrap_or_default());
        }
    }
    (h.get_value(), String::new())
}
#[derive(Default)]
struct Body {
    plain: String,
    html: String,
    files: Vec<*mut Attachment>,
}
fn walk(m: &ParsedMail, out: &mut Body) {
    if !m.subparts.is_empty() {
        for p in &m.subparts {
            walk(p, out)
        }
        return;
    }
    let disp = m.get_content_disposition();
    let kind = m.ctype.mimetype.as_str();
    let name = m.ctype.params.get("name").cloned().unwrap_or_default();
    let filename = disp
        .params
        .get("filename")
        .cloned()
        .unwrap_or_else(|| name.clone());
    if filename.is_empty()
        && disp.disposition != DispositionType::Attachment
        && matches!(kind, "text/plain" | "text/html")
    {
        if let Ok(s) = m.get_body() {
            (if kind == "text/html" {
                &mut out.html
            } else {
                &mut out.plain
            })
            .push_str(&s)
        }
        return;
    }
    let bytes = m.get_body_raw().unwrap_or_default();
    let id = header(m, "Content-ID");
    let a = Attachment {
        size: bytes.len() as i32,
        kind: host::clone_text(kind),
        filename: host::clone_text(&filename),
        encoding: host::clone_text(&header(m, "Content-Transfer-Encoding")),
        bytes: host::clone_bin(&bytes),
        inline: (disp.disposition == DispositionType::Inline || !id.is_empty()) as i32,
        name: host::clone_text(if name.is_empty() {
            id.trim_matches(['<', '>'])
        } else {
            &name
        }),
    };
    out.files.push(unsafe { boxed(a) });
}
fn parse(bytes: &[u8]) -> Result<Mail> {
    let m = mailparse::parse_mail(bytes).map_err(error)?;
    let mut b = Body::default();
    walk(&m, &mut b);
    let (from, sender) = address(&m, "From");
    let date = mailparse::dateparse(&header(&m, "Date"))
        .map(|t| t as f64 / 86400. + 25569.)
        .unwrap_or(0.);
    Ok(Mail {
        from: host::clone_text(&from),
        subject: host::clone_text(&header(&m, "Subject")),
        date,
        size: bytes.len() as i32,
        content: host::clone_text(&b.plain),
        count: b.files.len() as i32,
        attachments: host::clone_array(&b.files),
        sender: host::clone_text(&sender),
        reply: host::clone_text(&address(&m, "Reply-To").0),
        raw: host::clone_text(&String::from_utf8_lossy(bytes)),
        html: host::clone_text(&b.html),
    })
}
unsafe fn data(a: MDataInf) -> Ptr {
    if a.dt_data_type & DT_IS_VAR != 0 {
        let p = a.value.pp_compound_data;
        if p.is_null() {
            return ptr::null_mut();
        }
        return p.read_unaligned();
    }
    a.value.compound_data
}
pub unsafe fn method(op: usize, out: &mut MDataInf, a: &[MDataInf]) {
    let Some(first) = a.first() else { return };
    let raw = data(*first);
    if raw.is_null() {
        return;
    }
    if matches!(op, 16..=20 | 27 | 28) {
        let v = raw.cast::<Attachment>().read_unaligned();
        match op {
            16 => out.value.int_val = v.size,
            20 => out.value.bin_ptr = host::clone_bin(edk::marshal::bin_to_slice(v.bytes)),
            27 => out.value.bool_val = v.inline,
            _ => {
                out.value.text_ptr = copy(match op {
                    17 => v.kind,
                    18 => v.filename,
                    19 => v.encoding,
                    _ => v.name,
                })
            }
        }
        return;
    }
    let p = raw.cast::<Mail>();
    if op == 0 {
        p.write_unaligned(Mail::default());
        return;
    }
    if op == 1 {
        if let Some(x) = a.get(1) {
            let src = data(*x).cast::<Mail>();
            if !src.is_null() && src != p {
                p.write_unaligned(src.read_unaligned().dup())
            }
        }
        return;
    }
    let v = p.read_unaligned();
    match op {
        2 => {
            p.write_unaligned(Mail::default());
            v.destroy()
        }
        5 => out.value.date_val = v.date,
        6 => out.value.int_val = v.size,
        8 => out.value.int_val = v.count,
        9 => out.value.ary_data = duplicate(v.attachments),
        _ => {
            out.value.text_ptr = copy(match op {
                3 => v.from,
                4 => v.subject,
                7 => v.content,
                21 => v.sender,
                22 => v.reply,
                23 => v.raw,
                _ => v.html,
            })
        }
    }
}
pub fn receive(id: i32, lines: Option<i32>) -> Ptr {
    let m = run(|| {
        if id <= 0 || lines.is_some_and(|n| n < 0) {
            return Err(error("序号或行数错误"));
        }
        let payload = with(|s| {
            if let Some(n) = lines {
                s.cmd(&format!("TOP {id} {n}"), true, 9, id)
            } else {
                s.cmd(&format!("RETR {id}"), true, 3, id)
            }
        })?;
        parse(&payload)
    })
    .unwrap_or_default();
    unsafe { boxed(m).cast() }
}
