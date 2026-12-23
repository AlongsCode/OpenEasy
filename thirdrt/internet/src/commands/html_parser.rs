//! `网页解析器` 类方法（槽位 206..=217）。


fn ensure_html(self_arg: &edk::abi::MDataInf) -> std::sync::Arc<crate::html_parser::HtmlParserInner> {
    crate::runtime::ensure_arc_slot(self_arg, || crate::html_parser::HtmlParserInner::new())
}

crate::define_arc_lifecycle! {
    ty: crate::html_parser::HtmlParserInner,
    init: crate::html_parser::HtmlParserInner::new(),
    ctor: ("_网页解析器构造", "HtmlParserCtor", "构造 网页解析器 对象。", "internet_fnHtmlCtor"),
    dtor: ("_网页解析器析构", "HtmlParserDtor", "析构 网页解析器 对象。", "internet_fnHtmlDtor"),
    copy: ("_网页解析器拷贝", "HtmlParserCopy", "拷贝 网页解析器 对象引用。", "internet_fnHtmlCopy", [edk::edk_arg!("源对象", SDT_ALL, ArgState::NONE, "源 网页解析器")]),
}

pub mod parse {
    use edk::abi::*;
    use super::ensure_html;
    use crate::runtime::{read_text, write_bool};

    edk::edk_raw_cmd! {
        name: "解析",
        eg: "Parse",
        explain: "载入 HTML5 文档文本并准备 CSS3 选择器查询。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_BOOL,
        symbol: "internet_fnHtmlParse",
        args: [edk::edk_arg!("HTML文本", SDT_TEXT, ArgState::NONE, "完整网页或 HTML 片段")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let Some(s) = args.first() else {
            write_bool(ret, false);
            return;
        };
        ensure_html(s).parse(&read_text(args, 1));
        write_bool(ret, true);
    }
}

pub mod select_text {
    use edk::abi::*;
    use super::ensure_html;
    use crate::runtime::{read_text, write_text};

    edk::edk_raw_cmd! {
        name: "选择首文本",
        eg: "SelectText",
        explain: "使用 CSS3 选择器提取首个匹配元素的纯文本内容（自动裁剪首尾空白）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHtmlSelectText",
        args: [edk::edk_arg!("CSS选择器", SDT_TEXT, ArgState::NONE, "如 h1.title、div#main > p")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let out = args
            .first()
            .map(|s| ensure_html(s).select_text(&read_text(args, 1)))
            .unwrap_or_default();
        write_text(ret, &out);
    }
}

pub mod select_all_text_json {
    use edk::abi::*;
    use super::ensure_html;
    use crate::runtime::{read_text, write_json_from_str};

    edk::edk_raw_cmd! {
        name: "选择全部文本JSON",
        eg: "SelectAllTextJson",
        explain: "使用 CSS3 选择器提取全部匹配元素的纯文本列表，返回原生 JSON 数组。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: JSON_DATA_TYPE,
        symbol: "internet_fnHtmlSelectAllTextJson",
        args: [edk::edk_arg!("CSS选择器", SDT_TEXT, ArgState::NONE, "如 ul.items > li")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let j = args
            .first()
            .map(|s| ensure_html(s).select_all_text_json(&read_text(args, 1)))
            .unwrap_or_else(|| "[]".to_string());
        write_json_from_str(ret, &j);
    }
}

pub mod select_attr {
    use edk::abi::*;
    use super::ensure_html;
    use crate::runtime::{read_text, write_text};

    edk::edk_raw_cmd! {
        name: "选择属性",
        eg: "SelectAttr",
        explain: "使用 CSS3 选择器提取首个匹配元素的指定 HTML 属性值（如 href、src、data-id）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHtmlSelectAttr",
        args: [
            edk::edk_arg!("CSS选择器", SDT_TEXT, ArgState::NONE, "CSS 选择器"),
            edk::edk_arg!("属性名", SDT_TEXT, ArgState::NONE, "HTML 属性名"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let out = args
            .first()
            .map(|s| ensure_html(s).select_attr(&read_text(args, 1), &read_text(args, 2)))
            .unwrap_or_default();
        write_text(ret, &out);
    }
}

pub mod select_all_attr_json {
    use edk::abi::*;
    use super::ensure_html;
    use crate::runtime::{read_text, write_json_from_str};

    edk::edk_raw_cmd! {
        name: "选择全部属性JSON",
        eg: "SelectAllAttrJson",
        explain: "提取所有匹配元素的指定 HTML 属性值列表，返回原生 JSON 数组。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: JSON_DATA_TYPE,
        symbol: "internet_fnHtmlSelectAllAttrJson",
        args: [
            edk::edk_arg!("CSS选择器", SDT_TEXT, ArgState::NONE, "CSS 选择器"),
            edk::edk_arg!("属性名", SDT_TEXT, ArgState::NONE, "HTML 属性名"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let j = args
            .first()
            .map(|s| ensure_html(s).select_all_attr_json(&read_text(args, 1), &read_text(args, 2)))
            .unwrap_or_else(|| "[]".to_string());
        write_json_from_str(ret, &j);
    }
}

pub mod select_html {
    use edk::abi::*;
    use super::ensure_html;
    use crate::runtime::{read_text, write_text};

    edk::edk_raw_cmd! {
        name: "选择HTML",
        eg: "SelectHtml",
        explain: "返回首个匹配元素的完整外部 HTML（outerHTML）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHtmlSelectHtml",
        args: [edk::edk_arg!("CSS选择器", SDT_TEXT, ArgState::NONE, "CSS 选择器")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let out = args
            .first()
            .map(|s| ensure_html(s).select_html(&read_text(args, 1)))
            .unwrap_or_default();
        write_text(ret, &out);
    }
}

pub mod select_inner_html {
    use edk::abi::*;
    use super::ensure_html;
    use crate::runtime::{read_text, write_text};

    edk::edk_raw_cmd! {
        name: "选择内部HTML",
        eg: "SelectInnerHtml",
        explain: "返回首个匹配元素的内部 HTML（innerHTML）。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_TEXT,
        symbol: "internet_fnHtmlSelectInnerHtml",
        args: [edk::edk_arg!("CSS选择器", SDT_TEXT, ArgState::NONE, "CSS 选择器")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let out = args
            .first()
            .map(|s| ensure_html(s).select_inner_html(&read_text(args, 1)))
            .unwrap_or_default();
        write_text(ret, &out);
    }
}

pub mod select_count {
    use edk::abi::*;
    use super::ensure_html;
    use crate::runtime::{read_text, write_i32};

    edk::edk_raw_cmd! {
        name: "匹配数量",
        eg: "SelectCount",
        explain: "返回 CSS3 选择器命中的 DOM 元素总数。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: SDT_INT,
        symbol: "internet_fnHtmlSelectCount",
        args: [edk::edk_arg!("CSS选择器", SDT_TEXT, ArgState::NONE, "CSS 选择器")],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let n = args
            .first()
            .map(|s| ensure_html(s).select_count(&read_text(args, 1)))
            .unwrap_or(0);
        write_i32(ret, n);
    }
}

pub mod regex_extract_json {
    use edk::abi::*;
    use super::ensure_html;
    use crate::runtime::{read_text, read_text_opt, write_json_from_str};

    edk::edk_raw_cmd! {
        name: "正则提取JSON",
        eg: "RegexExtractJson",
        explain: "使用高性能 Rust 正则引擎提取全部匹配项（含捕获组），返回原生 JSON 数组。",
        category: -1,
        state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
        ret: JSON_DATA_TYPE,
        symbol: "internet_fnHtmlRegexExtractJson",
        args: [
            edk::edk_arg!("正则表达式", SDT_TEXT, ArgState::NONE, "标准正则表达式（如 href=\"([^\"]+)\"）"),
            edk::edk_arg!("目标文本", SDT_TEXT, ArgState::OPTIONAL, "可选：留空则直接对已解析的 HTML 文档匹配"),
        ],
        fn: implement,
    }

    fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
        let pat = read_text(args, 1);
        let opt = read_text_opt(args, 2);
        let j = args
            .first()
            .map(|s| ensure_html(s).regex_extract_json(&pat, opt.as_deref()))
            .unwrap_or_else(|| "[]".to_string());
        write_json_from_str(ret, &j);
    }
}
