---
name: algui-ui-design
description: AlGUI 全平台界面（UniversalApp）JSON 布局结构、真实组件标签与属性、CSS 样式表白名单、多页面导航与高颜值页面设计实战指南。
---

# AlGUI 全平台界面设计指南（UniversalApp）

本技能所有规则与组件字段均核实自仓库实现（`eobjparse::universal`、`algui/src/decl/{document,stylesheet,apply}.cpp`、`extras_reflect.cpp`、`thirdrt/algui` 与 `examples/全平台-日和咖啡/全平台-日和咖啡.eproj`）。所有组件名、JSON 字段、CSS 属性与导航命令均经源码核对。

---

## 一、布局 JSON 真实结构规范

全平台窗口与页面均由一对 `layout_json` + `style_css` 描述，通过 `create_page_or_form` 与 `update_universal_ui` 写入。

### 1. 顶层结构

```json
{
  "version": 1,
  "window": {
    "title": "窗口或页面标题",
    "width": 460,
    "height": 680,
    "layout": "column",
    "style": {
      "background-color": "#FFF9F0",
      "padding": "24 24 24 24",
      "gap": 16
    },
    "children": []
  }
}
```

- 顶层必填 `"version": 1` 与 `"window": { ... }`。
- `"window"` 常用字段：`title`、`width`、`height`、`layout`（`"free"` / `"column"` / `"row"` / `"grid"` / `"anchor"`）、`style`（内联 CSS 对象）、`initialPage`（仅主窗口若整窗作隐式单页宿主时可用；更推荐放显式 `page_host` 节点）、`children`。

### 2. 节点结构与属性放置规则（关键防错！）

- **结构键**（由解析器消费）：`type`、`name`（同时作为易语言组件名和 CSS `#id`，强烈建议使用有意义的中文名）、`rect`（`[x, y, w, h]`，单位 px）、`layout`（容器布局模式）、`class`（空格分隔串或字符串数组，如 `"card primary"`）、`style`（内联 CSS 对象）、`children`（子组件数组），以及 `tab` 专属 `pages`、`property_grid` 专属 `rows`。
- **组件属性直接写在节点顶层**：除上述结构键外，所有顶层键值会自动通过 `alg_widget_set_prop` 写入控件（如 `text`、`visible`、`enabled`、`align`、`valign`、`wrap`、`checked`、`value`、`min`、`max`、`items`、`selected`、`columns`、`values`、`categories`、`slices`、`src`、`initialPage`、`transition`、`duration`、`autoBack`、`cachePages`、`swipeBack`）。
- **样式与布局属性必须写在 `style` 对象或 CSS 样式表中**：包括 `gap`、`padding`、`margin`、`justify-content`、`align-items`、`align-self`、`flex-grow`、`flex-shrink`、`flex-basis`、`flex`、`flex-wrap`、`grid-columns`、`width`、`height`、`min-width`、`max-width`、`left`、`top`、`right`、`bottom`、`anchor-x`、`anchor-y`、`background-color`、`color`、`border-radius` 等。
- **严禁误区**：**不要**在节点中虚构 `"props": { ... }` 包装层，也不要把 `gap`/`padding`/`margin`/`justify-content`/`align-items`/`flex` 直接写在节点顶层（会作为未知自定义样式处理而不触发布局简写展开）。

### 3. 五种布局模式速查

| `layout` 值 | 适用场景 | 核心 `style` 属性 |
| --- | --- | --- |
| `"column"` | 纵向流式卡片/表单（最推荐） | 容器：`gap` / `row-gap`、`padding`、`justify-content`、`align-items`；子项：`flex` / `flex-grow`、`align-self`、`margin`、`width`、`height`、`min-*`/`max-*` |
| `"row"` | 横向工具栏/按钮行/指标卡行 | 容器：`gap` / `column-gap`、`padding`、`justify-content`、`align-items`、`flex-wrap`；子项同上 |
| `"grid"` | 等列卡片网格/表单栅格 | 容器：`grid-columns`、`grid-padding`、`gap` / `row-gap` / `column-gap`、`grid-row-height`；子项：`grid-col`、`grid-row`、`grid-col-span`、`grid-row-span` |
| `"anchor"` | 响应缩放的边贴合/居中画布（如 `universal_coffee.e`） | 子项：`left`、`top`、`right`、`bottom`（支持数字或 `"%"`）、`anchor-x` / `anchor-y`（`0..1`，`0.5` 表示居中）、`width`、`height`、`max-width`、`max-height` |
| `"free"` | 固定坐标绝对排布 | 完全按子项 `rect: [x, y, w, h]`（相对父容器）定位 |

- `justify-content` 可选值：`"start"` | `"center"` | `"end"` | `"space-between"` | `"space-around"` | `"space-evenly"`。
- `align-items` 可选值：`"stretch"` | `"start"` | `"center"` | `"end"`；`align-self` 额外支持 `"auto"`。
- `flex-wrap` 可选值：`"nowrap"` | `"wrap"`。

---

## 二、真实组件标签表（`type` 短名）

所有短名均来自 `extras_reflect.cpp` 反射注册表（布局别名 `column`/`row`/`grid`/`anchor`/`box`/`div` 均自动归并为 `container`）。写不确定属性或事件前可用 `search_sdk` 二次确认。

### 1. 布局与容器

| `type` | 中文名 | 常用节点顶层属性 | 说明 |
| --- | --- | --- | --- |
| `container` | 容器 | `layout`、`visible`、`enabled` | 通用布局盒，配合 `layout: "column"/"row"/"grid"/"anchor"` |
| `page_host` | 页面容器 | `initialPage`、`transition`、`duration`、`autoBack`、`cachePages`、`swipeBack` | 多页面路由导航栈宿主 |
| `scroll_view` | 滚动视图 | `visible`、`enabled` | 滚动容器；在 `style` 中可配 `content-height`、`scrollbar-mode`（`0`=自动/`1`=常显/`2`=隐藏） |
| `group_box` | 分组框 | `text`、`visible` | 带标题边框的容器 |
| `splitter` | 分割条 | `visible` | 可拖拽水平/竖直分割面板容器 |
| `scrollbar` | 滚动条 | `visible` | 独立滚动条（事件：`位置被改变`） |

### 2. 基础与交互

| `type` | 中文名 | 常用节点顶层属性 | 常用中文事件名（键） |
| --- | --- | --- | --- |
| `label` | 标签 | `text`、`align`（`left`/`center`/`right`）、`valign`（`top`/`middle`/`bottom`）、`wrap` | 无 |
| `button` | 按钮 | `text`、`checked`、`enabled` | `被单击`（`click`） |
| `icon_button` | 图标按钮 | `text`、`enabled` | `被单击`（`click`） |
| `split_button` | 分体按钮 | `text`、`enabled` | `被单击`（`click`）、`下拉被单击`（`dropdown`） |
| `hyperlink` | 超链接 | `text` | `链接被点击`（`activate`） |

### 3. 输入与选择

| `type` | 中文名 | 常用节点顶层属性 | 常用中文事件名（键） |
| --- | --- | --- | --- |
| `edit_box` | 编辑框 | `text`；`style` 常用 `placeholder`、`readonly`、`password`、`multiline`、`word-wrap`、`search-mode`、`max-length` | `内容被改变`（`change`） |
| `switch` | 开关 | `checked`；`style` 可配 `thumb-color`、`switch-variant` | `状态被改变`（`change`） |
| `check_box` | 选择框 | `text`、`checked`；`style` 可配 `check-color` | `被选择`（`change`） |
| `radio` | 单选框 | `text`、`checked`、`group`（分组号） | `被选择`（`change`） |
| `combo_box` | 组合框 | `items`（数组或 `"A\|B\|C"`）、`selected`（0 基索引）、`editable` | `列表项被选择`（`change`） |
| `slider` | 滑块条 | `value`、`min`、`max`；`style` 可配 `slider-step`、`orientation`、`progress-color`、`thumb-color` | `位置被改变`（`change`） |
| `number_box` | 数字框 | `value`、`min`、`max` | `内容被改变`（`change`）、`即将增减`（`delta`） |
| `date_box` / `calendar` | 日期框 / 月历 | 日期属性（用 `search_sdk` 查精确键） | `日期被改变`（`change`）、`日期被选中`（`activate`） |
| `lunar_date_box` / `lunar_calendar` | 农历日期框 / 农历月历 | 公农历扩展属性 | `日期被改变`（`change`）、`日期被选中`（`activate`） |
| `hotkey_box` / `ip_address` / `color_picker` / `rich_text` | 热键框 / IP地址框 / 颜色选择器 / 富文本框 | 各专有属性（用 `search_sdk` 查） | `内容被改变` / `颜色被改变` / `颜色被确定` |

### 4. 导航与菜单

| `type` | 中文名 | 常用节点顶层属性 | 常用中文事件名（键） |
| --- | --- | --- | --- |
| `segmented` | 分段选择器 | `items`（如 `["热饮", "标准冰", "少冰"]`）、`selected`（0 基）；`style` 可配 `segment-pill`、`segment-text-active` | `被选择`（`change`） |
| `tab` | 选项卡 | `page-titles` 或结构键 `pages`、`selected`；`style` 可配 `tab-placement`、`tab-variant`、`tab-track`、`tab-pill` | `页被切换`（`change`） |
| `accordion` / `roll_menu` | 手风琴 / 卷帘菜单 | 分组项配置 | `分组被切换` / `项目被选择` / `项目被单击` |
| `menu_bar` / `toolbar` / `status_bar` | 菜单栏 / 工具条 / 状态条 | 桌面顶栏/底栏配置 | `菜单项被选择` / `按钮被单击` / `面板被单击` |

### 5. 展示、数据与图表

| `type` | 中文名 | 常用节点顶层属性 | 常用中文事件名（键） |
| --- | --- | --- | --- |
| `progress_bar` | 进度条 | `value`（**`0.0`~`1.0` 双精度小数**，如 `0.65`）；`style` 可配 `progress-color`、`progress-text`（`1` 显示百分比） | 无 |
| `circle_progress` | 环形进度 | `value`、`range`（满值，默认 `100`）；`style` 可配 `circle-fill`、`circle-track`、`circle-text`、`circle-thickness` | 无 |
| `spinner` | 加载指示器 | `style` 可配 `spinner-color`、`spinner-running` | 无 |
| `image_view` | 图片框 | `src`（文件路径）；`style` 可配 `image-fit`、`image-bg`、`image-border` | `翻页被改变`（`change`） |
| `paint_box` | 自绘画布 | `text`（占位）；配合 `algui` 的 `画布` 对象自绘矢量/图像 | `被重绘`（`paint`）、`指针按下`、`指针移动`、`指针抬起`、`被双击` |
| `list_view` | 列表框 | `view-mode`、`columns`（列头数组或 `\|` 串）、`items`、`selected`、`show-checkbox`、`cell-mode` | `列表项被选择`（`select`）、`被双击`（`activate`）、`单元格被编辑`（`cell-edit`） |
| `tree` | 树型框 | 树节点属性 | `项目被选择`（`select`）、`项目被激活`（`activate`） |
| `line_chart` | 折线图 | `values`、`min`、`max`、`show-points`；`style` 可配 `line-color`、`line-fill`、`line-grid`、`line-width` | 无 |
| `bar_chart` | 柱状图 | `categories`、`values`、`stacked`、`depth-3d`、`show-values`、`show-legend` | 无 |
| `pie_chart` | 饼图 | `slices`、`donut-ratio`、`depth-3d`、`label-mode`、`show-legend` | 无 |
| `art_text` / `seal_stamp` | 艺术字 / 电子印章 | 矢量特效属性 | 无 |
| `slash_table` / `vector_canvas` / `sheet_tabs` / `ruler` / `matrix_picker` | 报表表格 / 矢量画布 / 工作表标签 / 刻度标尺 / 矩阵选择器 | 办公级专有属性（用 `search_sdk` 查） | `图形被改变` / `工作表被切换` / `新建工作表` / `网格被选中` |

---

## 三、CSS 样式表真实支持清单

### 1. 选择器与伪类规则

- **支持的选择器**：`*`、`type`（短名如 `button`、`edit_box`）、`#组件名`、`.类名`、复合单元素 `button.primary` / `.card.active`、逗号列表 `.a:hover, .b:hover`。
- **支持的状态伪类**（每条选择器最多 1 个）：`:root`（仅用于声明 `--变量`）、`:normal`、`:hover`、`:pressed`（等价 `:active`）、`:checked`、`:disabled`、`:focus`。
- **明确不支持（禁止使用！）**：
  - 后代/子代/相邻组合选择器（如 `.card label`、`.bar > button`）——会直接报 CSS 语法错误！请改为给目标节点直接加 `class`。
  - `@media`、`@import`、`@keyframes` 等 `@` 规则。
  - `!important`（会报警告并被剥离；层叠按特异性 `#id(100) > .class/:pseudo(10) > type(1)` + 出现顺序 + 内联 `style` 最高）。
- **变量与值格式**：
  - 支持 `:root { --brand: #D94819; }` 与 `var(--brand, #D94819)`。
  - 颜色：`#RGB`、`#RRGGBB`、`#RRGGBBAA`、`rgb(r,g,b)`、`rgba(r,g,b,a)`。
  - 数值与单位：纯数字（推荐，如 `font-size: 16; border-radius: 14;`）或 `px` / `ms` / `s` / `deg`，尺寸与定位支持 `%`。

### 2. 常用已登记 CSS 属性白名单

> **核心避坑**：设置背景色**必须**写 `background-color`，**不要写** `background`（`background` 不在已知属性表中，不会渲染背景色）！

- **颜色与边框**：`background-color`、`color`、`border`（简写自动展开为 `border-width` + `border-color`，如 `border: 1px solid #EADCCB;` 或 `border: none;`）、`border-width`、`border-color`、`border-radius`、`gradient-start`、`gradient-end`、`gradient-axis`、`border-glow`、`press-offset-x`、`press-offset-y`、`press-duration`。
- **字体与文本**：`font-size`、`font-weight`（如 `400` / `600` / `700`）、`font-family`、`font-italic`、`text-ellipsis`。
- **布局简写与单项**：`display`（`flex` / `grid` / `anchor` / `none`）、`flex-direction`、`justify-content`、`align-items`、`align-self`、`flex-wrap`、`flex`（支持 `1`、`none`、`auto` 或 `grow shrink basis`）、`gap`（支持 1 值或 2 值 `row-gap column-gap`）、`row-gap`、`column-gap`、`padding`（支持 1~4 值）、`margin`（支持 1~4 值）、`inset` / `left` / `top` / `right` / `bottom`、`anchor-x` / `anchor-y`、`width` / `height` / `min-width` / `max-width` / `min-height` / `max-height`、`order`、`fill-parent`、`fill-margin`。
- **高频控件专属样式**：`placeholder`、`placeholder-color`、`readonly`、`password`、`multiline`、`word-wrap`、`search-mode`、`progress-color`、`progress-text`、`circle-fill`、`circle-track`、`circle-text`、`circle-thickness`、`segment-pill`、`segment-text`、`segment-text-active`、`thumb-color`、`check-color`、`list-row-height`、`list-select-color`、`list-stripe`、`list-line-color`、`line-color`、`line-fill`、`line-grid`、`image-fit`、`content-height`、`scrollbar-mode`、`scrollbar-width`、`scrollbar-color`。
- **按钮自动态**：对 `button` / `icon_button` / `combo_box` 只写基态 `background-color` 时，引擎会自动派生 `:hover` 与 `:pressed` 明暗态；显式编写 `.primary:hover` / `.primary:pressed` 可精确掌控手感。

---

## 四、多页面导航与事件命名

### 1. 页面容器（`page_host`）与导航命令

在主窗口 JSON 中放置 `type: "page_host"` 节点，配置：
- `initialPage`：初始页名（如 `"首页"`），**严禁页面间循环设为初始页**。
- `transition`：`"slide"`（默认滑动）| `"fade"`（淡入）| `"none"`（无动效）；`duration`：毫秒（默认 `250`）。
- `autoBack`（默认 `true`）、`cachePages`（默认 `true`）、`swipeBack`（默认 `false`）。

易语言导航命令（`algui` 支持库，省略第 2 参数 `容器名` 时默认操作当前容器）：
- `进入页面 (“选购页”)` / `进入页面 (选购页)` —— 压入目标页面
- `返回上页 ()` —— 弹出当前页返回上一页
- `替换页面 (目标页)` —— 替换栈顶页面
- `重置页面 (首页)` —— 清空历史并重置到目标页
- `取当前页面 ()` / `能否返回 ()` / `取页面层数 ()`

### 2. 事件命名与读写属性

- **窗口生命周期事件**（在窗口程序集）：`_主界面_创建完毕`、`_主界面_可否被关闭`（返回 `逻辑型`，返回 `假` 阻止关闭）。
- **页面生命周期事件**（在页面程序集）：`_<页名>_创建完毕`、`_<页名>_即将显示`、`_<页名>_显示完毕`、`_<页名>_可否离开`（返回 `逻辑型`，返回 `假` 阻止离开）、`_<页名>_即将销毁`。
- **组件事件**：`_<组件名>_<中文事件名>`，一律建议通过 `bind_event` 工具生成准确签名（如 `_去打卡_被单击`、`_温度选择_被选择`、`_提醒开关_状态被改变`）。
- **代码读写组件**：同窗口/同页面内直接用 `<组件名>.<属性>`（如 `杯数标签.标题 ＝ 到文本 (今日杯数)`、`减一按钮.可用 ＝ 今日杯数 ＞ 0`）；动态样式用 `置界面样式 (“主卡”, “background-color”, “#FFF3E0”)` 或 `重设界面样式表 (新CSS)` 实现一键换肤。

---

## 五、实战最小范例：日喝咖啡 · 每日打卡点单页

以下 JSON、CSS 与易语言源码均仅使用已核实的 AlGUI 真实字段与易语言 2.0 语法，可直接通过 `update_universal_ui`、`bind_event`、`edit_assembly` 写入工程并通过 `check_project` 零错误编译。

### 1. 布局 JSON（`layout_json`）

```json
{
  "version": 1,
  "window": {
    "title": "日喝咖啡 · 每日打卡",
    "width": 440,
    "height": 640,
    "layout": "column",
    "style": {
      "background-color": "#FFF9F0",
      "padding": "24 24 24 24",
      "gap": 16
    },
    "children": [
      {
        "type": "container",
        "name": "顶栏",
        "rect": [0, 0, 392, 40],
        "layout": "row",
        "style": {
          "height": 40,
          "justify-content": "space-between",
          "align-items": "center"
        },
        "children": [
          {
            "type": "label",
            "name": "品牌标题",
            "rect": [0, 0, 220, 36],
            "text": "日喝咖啡  ·  打卡",
            "class": "brand"
          },
          {
            "type": "label",
            "name": "状态徽章",
            "rect": [0, 0, 96, 28],
            "text": "营业中",
            "align": "center",
            "valign": "middle",
            "class": "badge"
          }
        ]
      },
      {
        "type": "container",
        "name": "主卡",
        "rect": [0, 0, 392, 320],
        "layout": "column",
        "class": "card",
        "style": {
          "padding": "20 20 20 20",
          "gap": 14
        },
        "children": [
          {
            "type": "label",
            "name": "今日品名",
            "rect": [0, 0, 352, 34],
            "text": "海盐焦糖拿铁",
            "class": "heading"
          },
          {
            "type": "label",
            "name": "今日风味",
            "rect": [0, 0, 352, 24],
            "text": "双份浓缩 · 焦糖海盐奶泡 · ¥28/杯",
            "class": "muted"
          },
          {
            "type": "segmented",
            "name": "温度选择",
            "rect": [0, 0, 352, 36],
            "items": ["热饮", "标准冰", "少冰"],
            "selected": 0,
            "class": "seg"
          },
          {
            "type": "container",
            "name": "杯数行",
            "rect": [0, 0, 352, 44],
            "layout": "row",
            "style": {
              "height": 44,
              "justify-content": "space-between",
              "align-items": "center"
            },
            "children": [
              {
                "type": "label",
                "name": "杯数提示",
                "rect": [0, 0, 140, 32],
                "text": "今日已喝 1 杯",
                "class": "sub"
              },
              {
                "type": "container",
                "name": "步进组",
                "rect": [0, 0, 140, 40],
                "layout": "row",
                "style": {
                  "gap": 10,
                  "align-items": "center"
                },
                "children": [
                  {
                    "type": "button",
                    "name": "减少杯数",
                    "rect": [0, 0, 44, 40],
                    "text": "－",
                    "class": "step"
                  },
                  {
                    "type": "button",
                    "name": "增加杯数",
                    "rect": [0, 0, 44, 40],
                    "text": "＋",
                    "class": "step"
                  }
                ]
              }
            ]
          },
          {
            "type": "progress_bar",
            "name": "目标进度",
            "rect": [0, 0, 352, 18],
            "value": 0.33,
            "class": "goal-bar"
          },
          {
            "type": "container",
            "name": "提醒行",
            "rect": [0, 0, 352, 34],
            "layout": "row",
            "style": {
              "height": 34,
              "justify-content": "space-between",
              "align-items": "center"
            },
            "children": [
              {
                "type": "label",
                "name": "提醒说明",
                "rect": [0, 0, 220, 28],
                "text": "控制咖啡因上限（3 杯/日）",
                "class": "muted"
              },
              {
                "type": "switch",
                "name": "上限开关",
                "rect": [0, 0, 54, 28],
                "checked": true
              }
            ]
          }
        ]
      },
      {
        "type": "button",
        "name": "打卡下单",
        "rect": [0, 0, 392, 52],
        "text": "记一杯  ·  ¥ 28",
        "class": "primary"
      },
      {
        "type": "label",
        "name": "底部摘要",
        "rect": [0, 0, 392, 26],
        "text": "当前规格：热饮 · 距离今日目标还差 2 杯",
        "align": "center",
        "class": "muted"
      }
    ]
  }
}
```

### 2. 样式表 CSS（`style_css`）

```css
:root {
  --ink: #38261E;
  --muted: #735849;
  --accent: #D94819;
  --accent-hover: #BF3812;
  --accent-press: #A73111;
  --card-bg: #FFFFFF;
  --line: #EADCCB;
}

.brand { color: var(--ink); font-size: 20; font-weight: 700; }
.heading { color: var(--ink); font-size: 24; font-weight: 700; }
.sub { color: var(--ink); font-size: 16; font-weight: 600; }
.muted { color: var(--muted); font-size: 14; }
.badge { background-color: #E7F3E4; color: #3A6032; border-radius: 14; font-size: 13; font-weight: 600; }
.card { background-color: var(--card-bg); border: 1px solid var(--line); border-radius: 18; }
.seg { background-color: #F6E8D7; segment-pill: #D94819; segment-text: #59321F; segment-text-active: #FFFFFF; border-radius: 12; }
.step { background-color: #F6E8D7; color: #502F22; border-radius: 12; font-size: 18; font-weight: 700; }
.step:hover { background-color: #F2D7B8; }
.goal-bar { background-color: #F4E7D8; progress-color: var(--accent); border-radius: 9; progress-text: 1; }
.primary { background-color: var(--accent); color: #FFFFFF; border-radius: 14; font-size: 17; font-weight: 700; }
.primary:hover { background-color: var(--accent-hover); }
.primary:pressed { background-color: var(--accent-press); }
```

### 3. 配套易语言 2.0 事件代码（`窗口程序集_主界面`）

```e
.版本 2

.程序集 窗口程序集_主界面
.程序集变量 今日杯数, 整数型
.程序集变量 当前规格, 文本型

.子程序 _主界面_创建完毕
今日杯数 ＝ 1
当前规格 ＝ “热饮”
刷新界面 ()

.子程序 刷新界面
.局部变量 进度, 双精度小数型
.局部变量 剩余, 整数型

杯数提示.标题 ＝ “今日已喝 ” ＋ 到文本 (今日杯数) ＋ “ 杯”
减少杯数.可用 ＝ 今日杯数 ＞ 0
如果 (上限开关.选中)
    增加杯数.可用 ＝ 今日杯数 ＜ 3
否则
    增加杯数.可用 ＝ 今日杯数 ＜ 9
如果结束
进度 ＝ 今日杯数 ÷ 3
如果真 (进度 ＞ 1)
    进度 ＝ 1
如果真结束
目标进度.当前值 ＝ 进度
打卡下单.标题 ＝ “记一杯  ·  ¥ ” ＋ 到文本 (今日杯数 × 28)
剩余 ＝ 3 － 今日杯数
如果 (剩余 ＞ 0)
    底部摘要.标题 ＝ “当前规格：” ＋ 当前规格 ＋ “ · 距离今日目标还差 ” ＋ 到文本 (剩余) ＋ “ 杯”
否则
    底部摘要.标题 ＝ “当前规格：” ＋ 当前规格 ＋ “ · 今日咖啡目标已达成”
如果结束

.子程序 _减少杯数_被单击
如果真 (今日杯数 ＞ 0)
    今日杯数 ＝ 今日杯数 － 1
    刷新界面 ()
如果真结束

.子程序 _增加杯数_被单击
今日杯数 ＝ 今日杯数 ＋ 1
刷新界面 ()

.子程序 _温度选择_被选择
.参数 索引, 整数型
判断开始 (索引 ＝ 0)
    当前规格 ＝ “热饮”
判断 (索引 ＝ 1)
    当前规格 ＝ “标准冰”
默认
    当前规格 ＝ “少冰”
判断结束
刷新界面 ()

.子程序 _上限开关_状态被改变
.参数 是否开启, 逻辑型
如果真 (是否开启 且 今日杯数 ＞ 3)
    今日杯数 ＝ 3
如果真结束
刷新界面 ()

.子程序 _打卡下单_被单击
信息框 (“已记录 ” ＋ 到文本 (今日杯数) ＋ “ 杯” ＋ 当前规格 ＋ “海盐焦糖拿铁！”, 0, “日喝咖啡”, )
```

---

## 六、设计美学与交付自检

1. **视觉层次**：主背景与卡片保持微弱色阶对比（如 `#FFF9F0` 衬 `#FFFFFF` + `1px solid #EADCCB`），标题/正文/次要说明形成清晰字号与字重梯度（24/16/14），全页主色克制在 1 个高辨识强调色。
2. **留白与圆角**：容器默认给 `padding`（16~24）与 `gap`（10~16），卡片圆角 14~18、按钮 10~14，避免贴边拥挤。
3. **布局优先**：优先使用 `column` / `row` / `grid` / `anchor` 响应式布局，避免纯 `free` 硬编码导致窗口缩放或手机屏错位。
4. **交付前检查**：调用 `check_project` 确认 **0 错误**；若宿主支持，调用 `capture_designer_preview` 目视确认无文字截断或控件重叠。

---

## 七、Easy 文本工程（`.eproj`）、`.ui.ez ⇄ .ui.json` JSONC 与 `lib.meta.json`

1. **工程格式识别**：调用 `get_project_overview` 可读取 `"projectFormat": "easy" | "e"`。现代易语言文本工程（清单固定写入 `"standard": "easy"`，静默兼容历史 `"e26"`）以 `<项目名>.eproj` 为单工程清单入口（只记录静态引用分析得出的真实依赖，并支持可选的 `"sourceDir"`、`"formsDir"`、`"assetsDir"` 字段，默认分别为 `"src"`、`"forms"`、`"assets"`），配合 `.easy/<name>.workspace.json`（按工程名隔离记录个人 IDE 勾选的支持库与打开标签页）以及源码、窗体与资源文件（`*.ez` / `*.cls.ez` / `*.win.ez` / `*.global.ez` / `*.type.ez` / `*.const.ez` / `*.extern.ez`）。原地迁移旧 `.e` 工程时，可在 `<name>.e` 同目录并存 `<name>.eproj` + `<name>.src/`（目录字段指向 `<name>.src` 与 `<name>.src/assets`）。
2. **宽松 JSONC 与 `.ui.ez` 双向互通**：
   - `update_universal_ui` 与 `easy_lang` 均以宽松 **JSONC** 模式解析布局（允许 `//`、`/* ... */` 注释与尾随逗号），无需担心注释或尾逗号导致校验失败。
   - 在文本工程中，全平台窗口/页面的布局与 CSS 样式会合并导出为 `<sourceDir>/<窗口名>.ui.ez`（默认 `src/<窗口名>.ui.ez`，`backend: "algui"`，`kind: "algui_window" | "algui_page"`，`@样式:` 内嵌 CSS），不再向 `consts.const.ez` 写入隐藏的 `<窗口名>布局`/`<窗口名>样式` 常量；打开工程时自动通过 `eui_to_json` 还原到设计器与代码表中。
3. **离线 `lib.meta.json` 元数据**：跨平台支持库（如 `algui`、`internet` 等）通过 `lib.meta.json` v2 离线声明组件、属性、事件、扩展属性 Schema 与 64 位 `ExtOs` 平台掩码，并在启用对应支持库时向「插入 → [支持库名]」注册 Tier 1 声明式模板。

