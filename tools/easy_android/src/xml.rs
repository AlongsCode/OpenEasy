use crate::util::{ToolError, ToolResult};

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum XmlNode {
    Element(XmlElement),
    Text(String),
    Comment(String),
    CData(String),
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct XmlElement {
    pub tag: String,
    pub attrs: Vec<(String, String)>,
    pub children: Vec<XmlNode>,
}

impl XmlElement {
    pub fn new(tag: impl Into<String>) -> Self {
        Self {
            tag: tag.into(),
            attrs: Vec::new(),
            children: Vec::new(),
        }
    }

    pub fn get_attr(&self, name: &str) -> Option<&str> {
        self.attrs
            .iter()
            .find(|(k, _)| k == name)
            .map(|(_, v)| v.as_str())
    }

    pub fn set_attr(&mut self, name: impl Into<String>, value: impl Into<String>) {
        let name = name.into();
        let value = value.into();
        if let Some((_, v)) = self.attrs.iter_mut().find(|(k, _)| *k == name) {
            *v = value;
        } else {
            self.attrs.push((name, value));
        }
    }

    pub fn remove_attr(&mut self, name: &str) -> Option<String> {
        if let Some(pos) = self.attrs.iter().position(|(k, _)| k == name) {
            Some(self.attrs.remove(pos).1)
        } else {
            None
        }
    }

    pub fn find_child(&self, tag: &str) -> Option<&XmlElement> {
        self.children.iter().find_map(|n| match n {
            XmlNode::Element(el) if el.tag == tag => Some(el),
            _ => None,
        })
    }

    pub fn find_child_mut(&mut self, tag: &str) -> Option<&mut XmlElement> {
        self.children.iter_mut().find_map(|n| match n {
            XmlNode::Element(el) if el.tag == tag => Some(el),
            _ => None,
        })
    }

    pub fn find_children(&self, tag: &str) -> Vec<&XmlElement> {
        self.children
            .iter()
            .filter_map(|n| match n {
                XmlNode::Element(el) if el.tag == tag => Some(el),
                _ => None,
            })
            .collect()
    }

    pub fn child_elements(&self) -> impl Iterator<Item = &XmlElement> {
        self.children.iter().filter_map(|n| match n {
            XmlNode::Element(el) => Some(el),
            _ => None,
        })
    }

    pub fn insert_child(&mut self, index: usize, child: XmlElement) {
        let idx = index.min(self.children.len());
        self.children.insert(idx, XmlNode::Element(child));
    }

    pub fn remove_child_tag(&mut self, tag: &str) -> Option<XmlElement> {
        let pos = self.children.iter().position(|n| matches!(n, XmlNode::Element(el) if el.tag == tag))?;
        match self.children.remove(pos) {
            XmlNode::Element(el) => Some(el),
            _ => None,
        }
    }

    pub fn to_xml_string(&self, include_decl: bool) -> String {
        let mut out = String::new();
        if include_decl {
            out.push_str("<?xml version=\"1.0\" encoding=\"utf-8\"?>\n");
        }
        self.write_into(&mut out);
        out
    }

    fn write_into(&self, out: &mut String) {
        out.push('<');
        out.push_str(&self.tag);
        for (k, v) in &self.attrs {
            out.push(' ');
            out.push_str(k);
            out.push_str("=\"");
            escape_attr(v, out);
            out.push('"');
        }
        if self.children.is_empty() {
            out.push_str(" />");
            return;
        }
        out.push('>');
        for child in &self.children {
            match child {
                XmlNode::Element(el) => el.write_into(out),
                XmlNode::Text(t) => escape_text(t, out),
                XmlNode::Comment(c) => {
                    out.push_str("<!--");
                    out.push_str(c);
                    out.push_str("-->");
                }
                XmlNode::CData(c) => {
                    out.push_str("<![CDATA[");
                    out.push_str(c);
                    out.push_str("]]>");
                }
            }
        }
        out.push_str("</");
        out.push_str(&self.tag);
        out.push('>');
    }
}

fn escape_attr(s: &str, out: &mut String) {
    for ch in s.chars() {
        match ch {
            '&' => out.push_str("&amp;"),
            '<' => out.push_str("&lt;"),
            '>' => out.push_str("&gt;"),
            '"' => out.push_str("&quot;"),
            '\n' => out.push_str("&#10;"),
            '\r' => out.push_str("&#13;"),
            '\t' => out.push_str("&#9;"),
            _ => out.push(ch),
        }
    }
}

fn escape_text(s: &str, out: &mut String) {
    for ch in s.chars() {
        match ch {
            '&' => out.push_str("&amp;"),
            '<' => out.push_str("&lt;"),
            '>' => out.push_str("&gt;"),
            _ => out.push(ch),
        }
    }
}

fn unescape(s: &str) -> ToolResult<String> {
    if !s.contains('&') {
        return Ok(s.to_string());
    }
    let mut out = String::with_capacity(s.len());
    let mut rest = s;
    while let Some(amp) = rest.find('&') {
        out.push_str(&rest[..amp]);
        rest = &rest[amp + 1..];
        let semi = rest
            .find(';')
            .ok_or_else(|| ToolError::msg("Unterminated XML entity"))?;
        let ent = &rest[..semi];
        rest = &rest[semi + 1..];
        match ent {
            "amp" => out.push('&'),
            "lt" => out.push('<'),
            "gt" => out.push('>'),
            "quot" => out.push('"'),
            "apos" => out.push('\''),
            _ if ent.starts_with("#x") || ent.starts_with("#X") => {
                let code = u32::from_str_radix(&ent[2..], 16)
                    .map_err(|_| ToolError::msg(format!("Invalid XML hex entity: &{ent};")))?;
                let ch = char::from_u32(code)
                    .ok_or_else(|| ToolError::msg(format!("Invalid XML codepoint: &{ent};")))?;
                out.push(ch);
            }
            _ if ent.starts_with('#') => {
                let code = ent[1..]
                    .parse::<u32>()
                    .map_err(|_| ToolError::msg(format!("Invalid XML numeric entity: &{ent};")))?;
                let ch = char::from_u32(code)
                    .ok_or_else(|| ToolError::msg(format!("Invalid XML codepoint: &{ent};")))?;
                out.push(ch);
            }
            _ => return Err(ToolError::msg(format!("Unknown XML entity: &{ent};"))),
        }
    }
    out.push_str(rest);
    Ok(out)
}

pub fn reject_doctype(raw: &[u8], label: &str) -> ToolResult<()> {
    let cleaned: Vec<u8> = raw
        .iter()
        .copied()
        .filter(|&b| b != 0)
        .map(|b| b.to_ascii_uppercase())
        .collect();
    if cleaned.windows(9).any(|w| w == b"<!DOCTYPE") {
        return Err(ToolError::msg(format!("{label}: unsupported manifest DOCTYPE")));
    }
    Ok(())
}

pub fn parse_xml_bytes(raw: &[u8], label: &str) -> ToolResult<XmlElement> {
    reject_doctype(raw, label)?;
    let text = std::str::from_utf8(raw)
        .map_err(|e| ToolError::msg(format!("{label}: invalid UTF-8 XML: {e}")))?;
    let text = text.strip_prefix('\u{feff}').unwrap_or(text);
    let mut parser = Parser { src: text, pos: 0 };
    parser.parse_document(label)
}

struct Parser<'a> {
    src: &'a str,
    pos: usize,
}

impl<'a> Parser<'a> {
    fn rest(&self) -> &'a str {
        &self.src[self.pos..]
    }

    fn skip_ws(&mut self) {
        while let Some(ch) = self.rest().chars().next() {
            if matches!(ch, ' ' | '\t' | '\r' | '\n') {
                self.pos += ch.len_utf8();
            } else {
                break;
            }
        }
    }

    fn starts_with(&self, pat: &str) -> bool {
        self.rest().starts_with(pat)
    }

    fn parse_document(&mut self, label: &str) -> ToolResult<XmlElement> {
        loop {
            self.skip_ws();
            if self.starts_with("<?") {
                let end = self
                    .rest()
                    .find("?>")
                    .ok_or_else(|| ToolError::msg(format!("{label}: unterminated XML PI")))?;
                self.pos += end + 2;
            } else if self.starts_with("<!--") {
                let end = self
                    .rest()
                    .find("-->")
                    .ok_or_else(|| ToolError::msg(format!("{label}: unterminated XML comment")))?;
                self.pos += end + 3;
            } else {
                break;
            }
        }
        let root = self.parse_element(label)?;
        loop {
            self.skip_ws();
            if self.starts_with("<!--") {
                let end = self
                    .rest()
                    .find("-->")
                    .ok_or_else(|| ToolError::msg(format!("{label}: unterminated XML comment")))?;
                self.pos += end + 3;
            } else if self.starts_with("<?") {
                let end = self
                    .rest()
                    .find("?>")
                    .ok_or_else(|| ToolError::msg(format!("{label}: unterminated XML PI")))?;
                self.pos += end + 2;
            } else {
                break;
            }
        }
        if !self.rest().is_empty() {
            return Err(ToolError::msg(format!(
                "{label}: unexpected trailing content after root XML element"
            )));
        }
        Ok(root)
    }

    fn parse_name(&mut self, label: &str) -> ToolResult<String> {
        let start = self.pos;
        for ch in self.rest().chars() {
            if ch.is_alphanumeric() || matches!(ch, '_' | '-' | '.' | ':') {
                self.pos += ch.len_utf8();
            } else {
                break;
            }
        }
        if self.pos == start {
            return Err(ToolError::msg(format!(
                "{label}: expected XML identifier at byte {}",
                self.pos
            )));
        }
        Ok(self.src[start..self.pos].to_string())
    }

    fn parse_element(&mut self, label: &str) -> ToolResult<XmlElement> {
        if !self.starts_with("<") || self.starts_with("</") || self.starts_with("<!") {
            return Err(ToolError::msg(format!(
                "{label}: expected XML element at byte {}",
                self.pos
            )));
        }
        self.pos += 1;
        let tag = self.parse_name(label)?;
        let mut el = XmlElement::new(tag);
        loop {
            self.skip_ws();
            if self.starts_with("/>") {
                self.pos += 2;
                return Ok(el);
            }
            if self.starts_with(">") {
                self.pos += 1;
                break;
            }
            let attr_name = self.parse_name(label)?;
            self.skip_ws();
            if !self.starts_with("=") {
                return Err(ToolError::msg(format!(
                    "{label}: expected '=' after attribute {attr_name}"
                )));
            }
            self.pos += 1;
            self.skip_ws();
            let quote = self
                .rest()
                .chars()
                .next()
                .filter(|&c| c == '"' || c == '\'')
                .ok_or_else(|| ToolError::msg(format!("{label}: expected quote for attribute {attr_name}")))?;
            self.pos += 1;
            let val_start = self.pos;
            let end_rel = self
                .rest()
                .find(quote)
                .ok_or_else(|| ToolError::msg(format!("{label}: unterminated attribute {attr_name}")))?;
            let raw_val = &self.src[val_start..val_start + end_rel];
            self.pos = val_start + end_rel + 1;
            el.attrs.push((attr_name, unescape(raw_val)?));
        }

        loop {
            if self.rest().is_empty() {
                return Err(ToolError::msg(format!(
                    "{label}: unclosed XML tag <{}>",
                    el.tag
                )));
            }
            if self.starts_with("</") {
                self.pos += 2;
                let close_tag = self.parse_name(label)?;
                self.skip_ws();
                if !self.starts_with(">") {
                    return Err(ToolError::msg(format!(
                        "{label}: expected '>' in closing tag </{close_tag}>"
                    )));
                }
                self.pos += 1;
                if close_tag != el.tag {
                    return Err(ToolError::msg(format!(
                        "{label}: mismatched closing tag </{close_tag}> for <{}>",
                        el.tag
                    )));
                }
                return Ok(el);
            }
            if self.starts_with("<!--") {
                self.pos += 4;
                let end = self
                    .rest()
                    .find("-->")
                    .ok_or_else(|| ToolError::msg(format!("{label}: unterminated comment")))?;
                let c = self.rest()[..end].to_string();
                self.pos += end + 3;
                el.children.push(XmlNode::Comment(c));
                continue;
            }
            if self.starts_with("<![CDATA[") {
                self.pos += 9;
                let end = self
                    .rest()
                    .find("]]>")
                    .ok_or_else(|| ToolError::msg(format!("{label}: unterminated CDATA")))?;
                let c = self.rest()[..end].to_string();
                self.pos += end + 3;
                el.children.push(XmlNode::CData(c));
                continue;
            }
            if self.starts_with("<?") {
                let end = self
                    .rest()
                    .find("?>")
                    .ok_or_else(|| ToolError::msg(format!("{label}: unterminated PI")))?;
                self.pos += end + 2;
                continue;
            }
            if self.starts_with("<") {
                let child = self.parse_element(label)?;
                el.children.push(XmlNode::Element(child));
                continue;
            }
            let next_lt = self.rest().find('<').unwrap_or(self.rest().len());
            let raw_text = &self.rest()[..next_lt];
            self.pos += next_lt;
            el.children.push(XmlNode::Text(unescape(raw_text)?));
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn roundtrip_android_manifest() {
        let src = br#"<?xml version="1.0" encoding="utf-8"?>
<manifest xmlns:android="http://schemas.android.com/apk/res/android"
    package="org.alongscode.algui.demo"
    android:versionCode="1"
    android:versionName="1.0">
    <uses-sdk android:minSdkVersion="28" android:targetSdkVersion="35" />
    <application android:label="A &amp; B">
        <activity android:name=".MainActivity" />
    </application>
</manifest>"#;
        let mut root = parse_xml_bytes(src, "manifest").unwrap();
        assert_eq!(root.tag, "manifest");
        assert_eq!(root.get_attr("package"), Some("org.alongscode.algui.demo"));
        assert_eq!(
            root.find_child("application").unwrap().get_attr("android:label"),
            Some("A & B")
        );
        root.set_attr("package", "org.test.app");
        let mut perm = XmlElement::new("uses-permission");
        perm.set_attr("android:name", "android.permission.INTERNET");
        root.insert_child(0, perm);
        let serialized = root.to_xml_string(true);
        let reparsed = parse_xml_bytes(serialized.as_bytes(), "reparsed").unwrap();
        assert_eq!(reparsed.get_attr("package"), Some("org.test.app"));
        assert_eq!(reparsed.find_children("uses-permission").len(), 1);
    }

    #[test]
    fn rejects_doctype() {
        let evil = b"<?xml version=\"1.0\"?><!DOCTYPE manifest []><manifest/>";
        assert!(parse_xml_bytes(evil, "evil").is_err());
    }
}
