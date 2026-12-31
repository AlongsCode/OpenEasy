#pragma once

#include "../../branding/product.h"
#include "theme.h"
#include <algui/algui_decl.hpp>
#include <cstdio>
#include <string>

namespace easycore_ide {

/// 拼装主题 CSS 与面板 JSON 并挂载到目标容器
inline algui::DeclDoc mount_decl_panel(alg_engine engine, alg_widget slot,
                                       const char* window_json, const char* css = nullptr) {
    if (!css) css = current_theme_css();
    // 将 CSS 中的引号与换行做最小 JSON 字符串转义
    std::string escaped_css;
    escaped_css.reserve(4096);
    for (const char* p = css; p && *p; ++p) {
        switch (*p) {
            case '\\': escaped_css += "\\\\"; break;
            case '"':  escaped_css += "\\\""; break;
            case '\n': escaped_css += "\\n"; break;
            case '\r': break;
            case '\t': escaped_css += "\\t"; break;
            default:   escaped_css.push_back(*p); break;
        }
    }
    std::string full = "{\"styles\":\"";
    full += escaped_css;
    full += "\",\"window\":";
    full += window_json;
    full += "}";

    algui::DeclDoc doc = algui::DeclDoc::build(engine, slot, full.c_str());
    if (!doc.ok() || doc.warning_count() > 0) {
        const std::string_view diag = doc.diagnostics();
        std::fprintf(stderr, "[easycore_ide] decl diagnostics:\n%.*s\n",
                     static_cast<int>(diag.size()), diag.data());
    }
    return doc;
}

// ---- 左侧面板 1：程序树（搜索框 + 树） --------------------------------------
inline constexpr const char* kProgramPanelJson = R"JSON({
  "children": [
    {
      "type": "column",
      "class": "panel-padded",
      "children": [
        {
          "type": "edit_box",
          "id": "prog_search",
          "class": "search-box",
          "style": { "placeholder": "筛选程序树" }
        },
        {
          "type": "tree",
          "id": "prog_tree",
          "class": "prog-tree"
        }
      ]
    }
  ]
})JSON";

// ---- 左侧面板 2：支持库 ----------------------------------------------------
inline constexpr const char* kLibraryPanelJson = R"JSON({
  "children": [
    {
      "type": "column",
      "class": "panel-padded",
      "children": [
        {
          "type": "edit_box",
          "id": "lib_search",
          "class": "search-box",
          "style": { "placeholder": "筛选支持库 (支持拼音)" }
        },
        {
          "type": "tree",
          "id": "lib_tree",
          "class": "prog-tree"
        }
      ]
    }
  ]
})JSON";

// 左侧属性面板
inline constexpr const char* kPropertyPanelJson = R"JSON({
  "children": [
    {
      "type": "column",
      "class": "panel-padded",
      "children": [
        {
          "type": "combo_box",
          "id": "prop_target",
          "class": "ide-combo"
        },
        {
          "type": "property_grid",
          "id": "prop_grid",
          "style": { "flex": "1" },
          "selected": 0,
          "rows": [
            { "kind": "category", "name": "外观与布局" },
            { "kind": "text",  "name": "名称",     "value": "_启动窗口",  "indent": 1, "description": "窗口或组件的唯一标识符。" },
            { "kind": "text",  "name": "标题",     "value": "_启动窗口",  "indent": 1, "description": "窗口标题栏显示的文字（实时同步原生窗口）。" },
            { "kind": "int",   "name": "左边",     "value": "24",         "indent": 1, "description": "相对设计画布左边缘的 X 坐标。" },
            { "kind": "int",   "name": "顶边",     "value": "24",         "indent": 1, "description": "相对设计画布顶边缘的 Y 坐标。" },
            { "kind": "int",   "name": "宽度",     "value": "380",        "indent": 1, "description": "窗口像素宽度（支持拖动设计器右侧/右下控点实时联动）。" },
            { "kind": "int",   "name": "高度",     "value": "250",        "indent": 1, "description": "窗口像素高度（支持拖动设计器底部/右下控点实时联动）。" },
            { "kind": "enum",  "name": "边框",     "value": "普通可调边框", "options": "无边框\n普通固定边框\n普通可调边框\n对话框边框", "indent": 1, "description": "指定窗体边框样式。" },
            { "kind": "color", "name": "底色",     "color": "#F0F0F0",    "allow_default": true, "indent": 1, "description": "窗体客户区背景色。" },
            { "kind": "category", "name": "行为" },
            { "kind": "bool",  "name": "可视",     "value": "真",         "indent": 1, "description": "运行时窗口是否可见。" },
            { "kind": "bool",  "name": "总在最前", "value": "假",         "indent": 1, "description": "窗口是否置顶显示。" },
            { "kind": "bool",  "name": "显示网格", "value": "真",         "indent": 1, "description": "是否在设计画布与代码编辑器中显示网格线。" }
          ]
        },
        {
          "type": "combo_box",
          "id": "prop_event",
          "class": "ide-combo"
        }
      ]
    }
  ]
})JSON";

// ---- 右侧面板：窗口组件箱（搜索 + 视图模式切换 + 超级列表框多视图模式） ------
inline constexpr const char* kToolboxPanelJson = R"JSON({
  "children": [
    {
      "type": "column",
      "class": "panel-padded",
      "children": [
        {
          "type": "row",
          "style": { "height": "24px", "gap": "4px", "align-items": "center" },
          "children": [
            {
              "type": "edit_box",
              "id": "tb_search",
              "class": "search-box",
              "style": { "flex": "1", "placeholder": "搜索工具箱" }
            },
            {
              "type": "button",
              "id": "btn_tb_mode",
              "class": "mini-btn",
              "text": "⊞ 列表",
              "command": "toolbox.cycle_mode",
              "style": { "width": "52px", "height": "24px" }
            }
          ]
        },
        {
          "type": "list_view",
          "id": "tb_list",
          "class": "toolbox-list"
        }
      ]
    }
  ]
})JSON";

// ---- 底部面板 0：提示（对齐原版 e.exe / MFC 状态夹「提示」页，显示支持库命令/类型/属性/事件/常量完整说明）
inline constexpr const char* kHintPanelJson = R"JSON({
  "children": [
    {
      "type": "column",
      "id": "hint_root",
      "class": "panel-root",
      "children": [
        {
          "type": "edit_box",
          "id": "hint_memo",
          "class": "hint-memo",
          "text": "    提示：点击左侧「支持库」树中的任意支持库、命令、数据类型、成员方法、成员属性、组件事件或库常量，即可在此查看完整调用格式、参数说明与操作系统需求。",
          "style": { "readonly": "1" }
        }
      ]
    }
  ]
})JSON";

// ---- 底部面板 1：错误列表（筛选条 + 复制/清空 + 5 列超级列表框） ---------------
inline constexpr const char* kErrorListPanelJson = R"JSON({
  "children": [
    {
      "type": "column",
      "class": "panel-root",
      "children": [
        {
          "type": "row",
          "class": "filter-bar",
          "children": [
            { "type": "combo_box", "id": "err_scope", "class": "ide-combo", "style": { "width": "116px" } },
            { "type": "button", "id": "btn_err_e", "class": "pill-btn", "text": "● 错误 0", "command": "err.toggle_e", "style": { "width": "76px" } },
            { "type": "button", "id": "btn_err_w", "class": "pill-btn", "text": "▲ 警告 0", "command": "err.toggle_w", "style": { "width": "76px" } },
            { "type": "button", "id": "btn_err_m", "class": "pill-btn", "text": "ⓘ 消息 0", "command": "err.toggle_m", "style": { "width": "76px" } },
            { "type": "combo_box", "id": "err_source", "class": "ide-combo", "style": { "width": "140px" } },
            { "type": "box", "style": { "flex": "1" } },
            { "type": "edit_box", "id": "err_search", "class": "search-box", "style": { "width": "176px", "placeholder": "搜索错误列表" } },
            { "type": "button", "id": "btn_err_copy", "class": "mini-btn", "text": "复制", "command": "err.copy", "style": { "width": "44px" } },
            { "type": "button", "id": "btn_err_clear", "class": "mini-btn", "text": "清空", "command": "err.clear", "style": { "width": "44px" } }
          ]
        },
        {
          "type": "list_view",
          "id": "err_list",
          "class": "error-list"
        }
      ]
    }
  ]
})JSON";

// ---- 底部面板 2：输出控制台 ------------------------------------------------
inline constexpr const char* kOutputPanelJson = R"JSON({
  "children": [
    {
      "type": "column",
      "class": "panel-root",
      "children": [
        {
          "type": "row",
          "class": "filter-bar",
          "children": [
            { "type": "label", "class": "dim-label", "text": "显示输出来源:", "style": { "width": "86px", "height": "24px" } },
            { "type": "combo_box", "id": "out_source", "class": "ide-combo", "style": { "width": "140px" } },
            { "type": "button", "id": "btn_out_copy", "class": "mini-btn", "text": "复制选中", "command": "out.copy", "style": { "width": "64px" } },
            { "type": "button", "id": "btn_out_copy_all", "class": "mini-btn", "text": "复制全部", "command": "out.copy_all", "style": { "width": "64px" } },
            { "type": "button", "id": "btn_out_clear", "class": "mini-btn", "text": "清空输出", "command": "out.clear", "style": { "width": "64px" } },
            { "type": "check_box", "id": "out_auto_clear", "class": "dlg-check", "checked": true, "text": "运行前自动清空", "style": { "width": "118px", "height": "24px" } }
          ]
        },
        {
          "type": "console",
          "id": "out_console",
          "class": "ide-console"
        }
      ]
    }
  ]
})JSON";

// ---- 底部面板 3：查找符号结果（专用导航/复制/清空条 + 3 列结果表） ------------
inline constexpr const char* kSearchResultsPanelJson = R"JSON({
  "children": [
    {
      "type": "column",
      "class": "panel-root",
      "children": [
        {
          "type": "row",
          "class": "filter-bar",
          "children": [
            { "type": "label", "id": "sym_summary", "class": "dim-label", "text": "查找结果: 0 处", "style": { "flex": "1", "height": "24px" } },
            { "type": "button", "id": "btn_sym_prev", "class": "mini-btn", "text": "上一条", "command": "sym.prev", "style": { "width": "54px" } },
            { "type": "button", "id": "btn_sym_next", "class": "mini-btn", "text": "下一条", "command": "sym.next", "style": { "width": "54px" } },
            { "type": "button", "id": "btn_sym_find", "class": "mini-btn", "text": "搜寻...", "command": "sym.find", "style": { "width": "54px" } },
            { "type": "button", "id": "btn_sym_copy", "class": "mini-btn", "text": "复制", "command": "sym.copy", "style": { "width": "44px" } },
            { "type": "button", "id": "btn_sym_clear", "class": "mini-btn", "text": "清空", "command": "sym.clear", "style": { "width": "44px" } }
          ]
        },
        {
          "type": "list_view",
          "id": "watch_list",
          "class": "error-list"
        }
      ]
    }
  ]
})JSON";

// ---- 底部面板：调用栈 -------------------------------------------------
inline constexpr const char* kDebugStackPanelJson = R"JSON({
  "children": [
    {
      "type": "column",
      "class": "panel-root",
      "children": [
        {
          "type": "row",
          "class": "filter-bar",
          "children": [
            { "type": "label", "class": "dim-label", "text": "线程", "style": { "width": "32px", "height": "24px" } },
            { "type": "combo_box", "id": "stk_thread", "class": "ide-combo", "style": { "width": "316px" } },
            { "type": "label", "id": "stk_hint", "class": "dim-label", "style": { "flex": "1", "height": "24px" } },
            { "type": "button", "id": "stk_back", "class": "mini-btn", "text": "返回暂停处", "command": "stack.back", "style": { "width": "82px" } }
          ]
        },
        {
          "type": "list_view",
          "id": "stk_list",
          "class": "error-list"
        }
      ]
    }
  ]
})JSON";

inline constexpr const char* kDebugVariablesPanelJson = R"JSON({
  "children": [
    {
      "type": "column",
      "class": "panel-root",
      "children": [
        {
          "type": "row",
          "class": "filter-bar",
          "children": [
            { "type": "label", "id": "var_path", "class": "dim-label", "style": { "flex": "1", "height": "24px" } },
            { "type": "button", "id": "var_action", "class": "mini-btn", "text": "修改值…", "command": "var.action", "style": { "width": "70px" } },
            { "type": "button", "id": "var_watch", "class": "mini-btn", "text": "添加监视", "command": "var.watch", "style": { "width": "74px" } }
          ]
        },
        { "type": "list_view", "id": "var_list", "class": "error-list" }
      ]
    }
  ]
})JSON";

// ---- 底部面板：监视（添加/删除/清空条 + 实时表达式求值表） --------------------
inline constexpr const char* kDebugWatchPanelJson = R"JSON({
  "children": [
    {
      "type": "column",
      "class": "panel-root",
      "children": [
        {
          "type": "row",
          "class": "filter-bar",
          "children": [
            { "type": "label", "id": "wat_summary", "class": "dim-label", "text": "监视表达式: 0 项", "style": { "flex": "1", "height": "24px" } },
            { "type": "button", "id": "btn_wat_add", "class": "mini-btn", "text": "添加监视...", "command": "wat.add", "style": { "width": "74px" } },
            { "type": "button", "id": "btn_wat_del", "class": "mini-btn", "text": "删除", "command": "wat.del", "style": { "width": "44px" } },
            { "type": "button", "id": "btn_wat_clear", "class": "mini-btn", "text": "清空", "command": "wat.clear", "style": { "width": "44px" } }
          ]
        },
        {
          "type": "list_view",
          "id": "watch_list",
          "class": "error-list"
        }
      ]
    }
  ]
})JSON";

// ---- 底部面板：诊断监控（#179 风格真实进程 CPU 占用与内存实时波动曲线） ------
inline constexpr const char* kDebugTelemetryPanelJson = R"JSON({
  "children": [
    {
      "type": "column",
      "id": "tel_root",
      "class": "panel-root",
      "children": [
        {
          "type": "row",
          "class": "filter-bar",
          "children": [
            { "type": "label", "id": "tel_summary", "class": "dim-label", "text": "诊断监控 · 待机 (启动调试 F5 后自动采集目标进程 CPU 与内存)", "style": { "flex": "1", "height": "24px" } },
            { "type": "button", "id": "btn_tel_clear", "class": "mini-btn", "text": "清空", "command": "tel.clear", "style": { "width": "44px" } }
          ]
        }
      ]
    }
  ]
})JSON";

// ---- MDI 文档内嵌导航条（贴紧页签下方、50/50 全宽平分：对象/程序集下拉 + 子程序/事件快速定位） ----
inline constexpr const char* kLocateBarJson = R"JSON({
  "children": [
    {
      "type": "column",
      "class": "doc-nav-root",
      "children": [
        {
          "type": "row",
          "class": "doc-nav-bar",
          "children": [
            { "type": "combo_box", "id": "loc_obj", "class": "doc-nav-combo", "style": { "flex": "1" } },
            { "type": "box",       "class": "tb-vsep" },
            { "type": "combo_box", "id": "loc_sub", "class": "doc-nav-combo", "style": { "flex": "1" } }
          ]
        }
      ]
    }
  ]
})JSON";

// ---- 顶部停靠工具条 4：VS 2026 风格快速构建配置与跨平台架构选择（微胶囊下拉 + 透明图标文字按钮） ----
inline constexpr const char* kBuildBarJson = R"JSON({
  "children": [
    {
      "type": "row",
      "class": "build-bar",
      "children": [
        { "type": "combo_box",   "id": "build_cfg",  "class": "build-combo",   "style": { "width": "86px" } },
        { "type": "combo_box",   "id": "build_arch", "class": "build-combo",   "style": { "width": "132px" } },
        { "type": "icon_button", "id": "build_run",  "class": "tb-action-btn", "text": "本地调试", "style": { "width": "84px" } },
        { "type": "box",         "class": "tb-vsep" },
        { "type": "icon_button", "id": "build_comp", "class": "tb-action-btn", "text": "编译",     "style": { "width": "60px" } }
      ]
    }
  ]
})JSON";

// ---- 中央空工作区：VS 2026 风格起始页（启动无工程 / 关闭工程后展示） --------
inline constexpr const char* kWelcomePanelJson = R"JSON({
  "children": [
    {
      "type": "column",
      "class": "welcome-bg",
      "children": [
        {
          "type": "column",
          "class": "welcome-card",
          "children": [
            { "type": "label", "class": "welcome-title", "text": ")JSON" OE_PRODUCT R"JSON(", "style": { "height": "26px" } },
            {
              "type": "row",
              "style": { "flex-grow": "2", "flex-shrink": "1", "flex-basis": "224px", "min-height": "92px", "gap": "10px" },
              "children": [
                {
                  "type": "column",
                  "style": { "width": "176px", "gap": "4px" },
                  "children": [
                    { "type": "label", "class": "welcome-field", "text": "程序分类：" },
                    { "type": "tree", "id": "welcome_cat_tree", "class": "dlg-tree", "style": { "flex": "1" } }
                  ]
                },
                {
                  "type": "column",
                  "style": { "flex": "1", "gap": "4px" },
                  "children": [
                    { "type": "label", "class": "welcome-field", "text": "新建模板：" },
                    { "type": "list_view", "id": "welcome_tpl", "class": "welcome-tpl-list", "style": { "flex": "1" } }
                  ]
                }
              ]
            },
            {
              "type": "column",
              "class": "dlg-card",
              "style": { "height": "40px", "padding": "5px 10px" },
              "children": [
                { "type": "label", "id": "welcome_tpl_desc", "class": "dlg-hint", "text": "请选择一个程序模板以创建新工程。", "wrap": true, "valign": "top", "style": { "flex": "1" } }
              ]
            },
            {
              "type": "column",
              "style": { "height": "48px", "gap": "3px" },
              "children": [
                {
                  "type": "row",
                  "style": { "height": "16px", "gap": "8px", "align-items": "center" },
                  "children": [
                    { "type": "label", "style": { "width": "64px" } },
                    { "type": "label", "id": "welcome_path_warn", "class": "welcome-hint", "text": "可选：留空直接新建内存临时工程，或选择空目录创建到磁盘", "style": { "flex": "1", "height": "16px" } }
                  ]
                },
                {
                  "type": "row",
                  "style": { "height": "29px", "gap": "8px", "align-items": "center" },
                  "children": [
                    { "type": "label", "class": "welcome-field", "text": "创建路径", "style": { "width": "64px" } },
                    { "type": "edit_box", "id": "welcome_path", "class": "dlg-input", "style": { "flex": "1", "height": "29px", "placeholder": "留空建临时工程，或选择/输入空目录，例如 D 盘 Projects/MyApp" } },
                    { "type": "button", "id": "btn_welcome_browse", "class": "welcome-tpl-btn", "text": "浏览...", "command": "welcome.browse_path", "style": { "width": "72px", "height": "29px" } }
                  ]
                }
              ]
            },
            {
              "type": "row",
              "style": { "height": "32px", "gap": "10px", "align-items": "center" },
              "children": [
                { "type": "button", "id": "btn_welcome_create", "class": "dlg-btn-primary", "text": "创建工程", "command": "welcome.create", "style": { "flex": "2", "height": "32px" } },
                { "type": "button", "id": "btn_welcome_open", "class": "welcome-tpl-btn", "text": "打开已有工程... (Ctrl+O)", "command": "welcome.open", "style": { "flex": "1", "height": "32px" } }
              ]
            },
            { "type": "box", "class": "dlg-sep" },
            { "type": "label", "class": "welcome-sec", "text": "最近打开的工程（双击打开）" },
            { "type": "list_view", "id": "welcome_recent_list", "class": "dlg-list-plain", "style": { "flex-grow": "1", "flex-shrink": "1", "flex-basis": "84px", "min-height": "34px" } },
            { "type": "label", "class": "welcome-hint", "text": "Ctrl+Shift+N 起始页  ·  Ctrl+O 打开  ·  F5 调试运行  ·  Ctrl+Shift+B 编译", "style": { "height": "16px" } }
          ]
        }
      ]
    }
  ]
})JSON";

// ---- 中央无已打开文档提示页（工程仍打开，但用户关闭了全部文档页签） ----------
inline constexpr const char* kNoDocPanelJson = R"JSON({
  "children": [
    {
      "type": "column",
      "class": "welcome-bg",
      "children": [
        {
          "type": "column",
          "class": "dlg-card",
          "style": { "width": "420px", "max-width": "92%", "height": "148px", "padding": "20px 24px", "gap": "10px", "justify-content": "center" },
          "children": [
            { "type": "label", "class": "welcome-sec", "text": "当前没有打开的文档页签" },
            { "type": "label", "class": "welcome-sub", "text": "在左侧「程序」树中双击窗口、程序集或声明表即可重新打开。" },
            {
              "type": "row",
              "style": { "height": "28px", "gap": "8px", "align-items": "center" },
              "children": [
                { "type": "button", "id": "btn_nodoc_form", "class": "dlg-btn-sm", "text": "打开设计窗", "command": "nodoc.open_form", "style": { "flex": "1" } },
                { "type": "button", "id": "btn_nodoc_code", "class": "dlg-btn-sm", "text": "打开主代码页", "command": "nodoc.open_code", "style": { "flex": "1" } }
              ]
            }
          ]
        }
      ]
    }
  ]
})JSON";

} // namespace easycore_ide
