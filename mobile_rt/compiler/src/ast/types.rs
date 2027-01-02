//! Built-in Easy static types, UI widget classification, and navigation builtin predicates.

/// Easy static type names.
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum TypeName {
    Int,
    Long,
    Float,
    Double,
    String,
    Bool,
    StringList,
    IntList,
    ErrorInfo,
    Custom(String),
}

impl TypeName {
    pub fn from_zh(name: &str) -> Self {
        match name {
            "整数型" | "字节型" | "短整数型" | "短正整数型" | "无符号短整数型" | "Int" => {
                TypeName::Int
            }
            "长整数型"
            | "正整数型"
            | "无符号整数型"
            | "长正整数型"
            | "无符号长整数型"
            | "平台整数型"
            | "整数指针型"
            | "平台正整数型"
            | "无符号平台整数型"
            | "指针型"
            | "Long" => TypeName::Long,
            "小数型" | "Float" => TypeName::Float,
            "双精度小数型" | "日期时间型" | "Double" => TypeName::Double,
            "文本型" | "String" => TypeName::String,
            "逻辑型" | "Boolean" => TypeName::Bool,
            "文本列表" | "List<String>" | "MutableList<String>" => TypeName::StringList,
            "整数列表" | "List<Int>" | "MutableList<Int>" => TypeName::IntList,
            "错误信息" => TypeName::ErrorInfo,
            "JSON" => TypeName::Custom("EJson".to_string()),
            other => TypeName::Custom(other.to_string()),
        }
    }

    pub fn zh_name(&self) -> &str {
        match self {
            TypeName::Int => "整数型",
            TypeName::Long => "长整数型",
            TypeName::Float => "小数型",
            TypeName::Double => "双精度小数型",
            TypeName::String => "文本型",
            TypeName::Bool => "逻辑型",
            TypeName::StringList => "文本列表",
            TypeName::IntList => "整数列表",
            TypeName::ErrorInfo => "错误信息",
            TypeName::Custom(name) => name.as_str(),
        }
    }

    pub fn kotlin_type(&self) -> &str {
        match self {
            TypeName::Int => "Int",
            TypeName::Long => "Long",
            TypeName::Float => "Float",
            TypeName::Double => "Double",
            TypeName::String => "String",
            TypeName::Bool => "Boolean",
            TypeName::StringList => "MutableList<String>",
            TypeName::IntList => "MutableList<Int>",
            TypeName::ErrorInfo => "E错误信息",
            TypeName::Custom(name) => match name.as_str() {
                "字节集" => "ByteArray",
                "通用型" => "Any",
                other => other,
            },
        }
    }

    pub fn kotlin_type_with_dims(&self, dims: usize) -> String {
        let mut cur = self.kotlin_type().to_string();
        for _ in 0..dims {
            cur = format!("MutableList<{cur}>");
        }
        cur
    }

    pub fn arkts_type(&self) -> &str {
        match self {
            TypeName::Int | TypeName::Long | TypeName::Float | TypeName::Double => "number",
            TypeName::String => "string",
            TypeName::Bool => "boolean",
            TypeName::StringList => "string[]",
            TypeName::IntList => "number[]",
            TypeName::ErrorInfo => "E错误信息",
            TypeName::Custom(name) => match name.as_str() {
                "字节集" => "Uint8Array",
                "通用型" => "Object",
                other => other,
            },
        }
    }

    pub fn arkts_type_with_dims(&self, dims: usize) -> String {
        let mut cur = self.arkts_type().to_string();
        for _ in 0..dims {
            cur.push_str("[]");
        }
        cur
    }
}

/// Returns true if `name` is a built-in Easy system type or mobile runtime/stdlib class name.
pub fn is_builtin_or_runtime_type_name(name: &str) -> bool {
    matches!(
        name,
        "字节集"
            | "通用型"
            | "子程序指针"
            | "条件语句型"
            | "EJson"
            | "EJson值"
            | "E列表"
            | "E字典"
            | "E本地配置"
            | "E文件"
            | "E事件总线"
            | "E事件频道"
            | "E屏幕尺寸"
            | "E倾角结果"
            | "E水平仪传感器"
            | "E水平仪读数"
            | "E权限"
            | "E权限类型"
            | "E图片工具"
            | "E图片信息"
            | "E蓝牙"
            | "E蓝牙设备"
            | "EMath"
            | "EText"
            | "EBytes"
            | "EDateTime"
            | "EAsync"
            | "ESystem"
            | "MiniErtNative"
            | "MiniErtNapi"
    )
}

/// Canonicalize a declarative UI widget name to its preferred plain Chinese identifier,
/// silently mapping legacy widget aliases so existing `.ui.ez` and `.e.txt` files remain compatible.
pub fn canonical_widget_name(widget: &str) -> &str {
    const LEGACY_CARD_FULL: &str = "\u{6db2}\u{6001}\u{73bb}\u{7483}\u{5361}\u{7247}";
    const LEGACY_CARD_SHORT: &str = "\u{6db2}\u{6001}\u{73bb}\u{7483}";
    match widget {
        "毛玻璃卡片" | "半透明卡片" | "毛玻璃" | LEGACY_CARD_FULL | LEGACY_CARD_SHORT => {
            "毛玻璃卡片"
        }
        "底部毛玻璃弹窗" | "底部抽屉弹窗" | "底部玻璃弹窗" => "底部玻璃弹窗",
        "底部悬浮导航栏" | "底部导航栏" | "底部悬浮玻璃导航栏" => {
            "底部悬浮玻璃导航栏"
        }
        other => other,
    }
}

/// Returns true if `widget` is a built-in declarative container widget requiring a closing tag.
pub fn is_container_widget(widget: &str) -> bool {
    matches!(
        canonical_widget_name(widget),
        "弹性下拉刷新"
            | "滚动区域"
            | "纵向布局"
            | "横向布局"
            | "毛玻璃卡片"
            | "条件渲染"
            | "循环渲染"
            | "层叠布局"
            | "底部玻璃弹窗"
    )
}

/// Returns true if `widget` is a built-in declarative leaf widget.
pub fn is_leaf_widget(widget: &str) -> bool {
    matches!(
        canonical_widget_name(widget),
        "呼吸光晕评分"
            | "临床三色条"
            | "香槟洞察卡"
            | "主操作按钮"
            | "胶囊标签"
            | "长按确认表盘"
            | "评分环"
            | "文本"
            | "间距"
            | "底部悬浮玻璃导航栏"
            | "确认弹窗"
            | "顶部轻提示"
            | "进度条"
            | "加载等待遮罩"
            | "输入框"
            | "开关"
            | "滑块"
    )
}

/// Returns true if `widget` is an overlay widget hoisted above the root page scaffold.
pub fn is_overlay_widget(widget: &str) -> bool {
    matches!(
        canonical_widget_name(widget),
        "确认弹窗" | "底部玻璃弹窗" | "顶部轻提示" | "加载等待遮罩"
    )
}

/// Returns true if `widget` is recognized by the Easy mobile UI DSL.
pub fn is_known_widget(widget: &str) -> bool {
    is_container_widget(widget) || is_leaf_widget(widget)
}

/// Returns true if `name` is a built-in multi-page navigation command.
pub fn is_nav_builtin(name: &str) -> bool {
    matches!(
        name,
        "进入页面" | "返回上页" | "返回首页" | "取当前页面" | "取页面层数"
    )
}

/// Returns true if `name` is a 0-argument navigation builtin usable directly as a UI callback.
pub fn is_nav_callback_builtin(name: &str) -> bool {
    matches!(name, "返回上页" | "返回首页")
}
