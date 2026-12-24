#pragma once

#include <string>

namespace easycore_ide {

/// Open-EasyCore / Visual Studio 2026 暗色主题设计令牌（三级中性炭黑灰阶 + 克制紫强调）
inline constexpr const char* kEasyCoreDarkVars = R"CSS(
:root {
    --bg-base: #1E1E1E;
    --bg-panel: #222224;
    --bg-elevated: #2A2A2D;
    --bg-input: #2C2C30;
    --bg-hover: #36363B;
    --bg-select: #3B3360;
    --border: #38383E;
    --border-hover: #505058;
    --border-focus: #9184EE;
    --accent: #7160E8;
    --accent-bright: #9184EE;
    --accent-hover: #8273EE;
    --accent-hover-border: #A79CF5;
    --accent-pressed: #5D4DD6;
    --text: #E4E4E6;
    --text-dim: #A6A6AC;
    --text-muted: #7C7C84;
    --list-group-bg: #2A2A2E;
    --list-group-text: #E0E0E4;
    --list-header-bg: #262629;
    --list-line: #2E2E32;
    --console-bg: #1F1F21;
    --console-program: #6EE7B7;
    --console-info: #89B4FA;
    --console-warn: #F2C97D;
    --console-error: #F38BA8;
    --scroll-thumb: #606068;
    --dlg-bg: #202022;
    --dlg-card: #262629;
    --dlg-group: #242427;
    --dlg-list-bg: #1D1D1F;
    --dlg-list-line: #2A2A2E;
    --dlg-btn-bg: #303034;
    --dlg-btn-border: #46464D;
    --dlg-btn-hover: #3B3B41;
    --dlg-btn-hover-border: #5E5E68;
    --dlg-btn-press: #28282C;
    --dlg-btn-dis-bg: #28282B;
    --dlg-btn-dis-border: #36363B;
    --dlg-num-arrow-bg: #2E2E32;
    --dlg-check-border: #66666E;
    --dlg-tab-track: #202022;
    --dlg-tab-pill: #262629;
    --dlg-tab-hover: #323236;
    --dlg-tab-active-text: #F2F2F4;
    --dlg-tab-page: #262629;
    --dlg-img-bg: #1B1B1D;
    --dlg-none-a: #3A3A3E;
    --dlg-none-b: #2A2A2E;
    --dlg-prog-track: #2A2A2E;
    --dlg-prog-text: #F0F0F2;
    --dlg-circle-track: #343438;
    --tb-combo-bg: #2D2D31;
    --tb-combo-border: #3D3D43;
    --tb-combo-hover: #35353B;
    --tb-sep: #45454D;
    --tb-action-bg: #00000000;
    --tb-action-hover: #35353B;
    --tb-action-press: #2B2B30;
    --doc-nav-bg: #282829;
    --doc-nav-border: #4C4C58;
    --doc-nav-combo-bg: #00000000;
    --doc-nav-combo-hover: #323237;
    --run-accent: #73D283;
}
)CSS";

/// Open-EasyCore / Visual Studio 2026 亮色主题设计令牌（纯中性浅灰白底 + 克制紫强调）
inline constexpr const char* kEasyCoreLightVars = R"CSS(
:root {
    --bg-base: #EBEBF0;
    --bg-panel: #F5F5F8;
    --bg-elevated: #FFFFFF;
    --bg-input: #FFFFFF;
    --bg-hover: #E6E6EE;
    --bg-select: #E8E5F7;
    --border: #D2D2DC;
    --border-hover: #A6A6B4;
    --border-focus: #5649B0;
    --accent: #5649B0;
    --accent-bright: #493D9E;
    --accent-hover: #6457BF;
    --accent-hover-border: #7A6ED0;
    --accent-pressed: #433794;
    --text: #1E1E24;
    --text-dim: #5A5A66;
    --text-muted: #868694;
    --list-group-bg: #EAEAF0;
    --list-group-text: #22222A;
    --list-header-bg: #EFEFF4;
    --list-line: #E5E5EC;
    --console-bg: #FFFFFF;
    --console-program: #047857;
    --console-info: #2563EB;
    --console-warn: #B45309;
    --console-error: #DC2626;
    --scroll-thumb: #B6B6C2;
    --dlg-bg: #F3F3F7;
    --dlg-card: #FFFFFF;
    --dlg-group: #FAFAFC;
    --dlg-list-bg: #FFFFFF;
    --dlg-list-line: #E8E8EF;
    --dlg-btn-bg: #FFFFFF;
    --dlg-btn-border: #C6C6D0;
    --dlg-btn-hover: #EFEFF6;
    --dlg-btn-hover-border: #9E9EAE;
    --dlg-btn-press: #E2E2EC;
    --dlg-btn-dis-bg: #EFEFF3;
    --dlg-btn-dis-border: #DCDCE4;
    --dlg-num-arrow-bg: #F0F0F5;
    --dlg-check-border: #8E8E9C;
    --dlg-tab-track: #E8E8F0;
    --dlg-tab-pill: #FFFFFF;
    --dlg-tab-hover: #F3F3F9;
    --dlg-tab-active-text: #18181E;
    --dlg-tab-page: #FFFFFF;
    --dlg-img-bg: #E8E8EE;
    --dlg-none-a: #D8D8E0;
    --dlg-none-b: #F4F4F8;
    --dlg-prog-track: #E0E0EA;
    --dlg-prog-text: #1E1E24;
    --dlg-circle-track: #DFDFE9;
    --tb-combo-bg: #FFFFFF;
    --tb-combo-border: #CFCFD9;
    --tb-combo-hover: #EFEFF6;
    --tb-sep: #C8C8D4;
    --tb-action-bg: #00000000;
    --tb-action-hover: #E4E4EE;
    --tb-action-press: #D8D8E6;
    --doc-nav-bg: #FFFFFF;
    --doc-nav-border: #B8B8C6;
    --doc-nav-combo-bg: #00000000;
    --doc-nav-combo-hover: #EAEAF2;
    --run-accent: #16803C;
}
)CSS";

/// 所有面板与全部 40 个 JSON 对话框共享的规则集（完全由 :root 变量驱动，暗色/亮色零差异复用）
inline constexpr const char* kEasyCoreSharedRules = R"CSS(
.panel-root {
    background-color: var(--bg-panel);
    fill-parent: 1;
    gap: 0px;
}

.panel-padded {
    background-color: var(--bg-panel);
    fill-parent: 1;
    padding: 4px;
    gap: 4px;
}

.sub-toolbar {
    height: 24px;
    padding: 2px 4px;
    gap: 4px;
    align-items: center;
    background-color: var(--bg-panel);
}

.filter-bar {
    height: 28px;
    padding: 2px 6px;
    gap: 5px;
    align-items: center;
    background-color: var(--bg-panel);
    border-color: var(--border);
}

.search-box {
    height: 24px;
    search-mode: 1;
    background-color: var(--bg-input);
    border-color: var(--border);
    border-width: 1px;
    border-radius: 6px;
    color: var(--text);
    placeholder-color: var(--text-muted);
    caret-color: var(--accent-bright);
    selection-color: var(--bg-select);
    padding-x: 6px;
    padding-y: 2px;
    font-size: 12px;
}
.search-box:hover {
    border-color: var(--border-hover);
}
.search-box:focus {
    border-color: var(--border-focus);
}

.mini-btn {
    height: 24px;
    background-color: var(--bg-elevated);
    border-color: var(--border);
    border-width: 1px;
    border-radius: 4px;
    color: var(--text);
    font-size: 12px;
    padding-x: 6px;
}
.mini-btn:hover {
    background-color: var(--bg-hover);
    border-color: var(--border-hover);
}

.pill-btn {
    height: 24px;
    background-color: var(--bg-elevated);
    border-color: var(--border);
    border-width: 1px;
    border-radius: 4px;
    color: var(--text);
    font-size: 12px;
    padding-x: 7px;
}
.pill-btn:hover {
    background-color: var(--bg-hover);
    border-color: var(--border-hover);
}
.pill-btn:checked {
    background-color: var(--bg-select);
    border-color: var(--border-focus);
}

.ide-combo {
    height: 24px;
    background-color: var(--bg-input);
    border-color: var(--border);
    border-width: 1px;
    border-radius: 4px;
    padding-x: 7px;
    combo-text: var(--text);
    combo-arrow: var(--text-dim);
    combo-popup-bg: var(--bg-elevated);
    combo-popup-border: var(--border-hover);
    combo-hover-bg: var(--bg-hover);
    combo-select-bg: var(--bg-select);
    font-size: 12px;
}
.ide-combo:hover {
    background-color: var(--bg-hover);
    border-color: var(--border-hover);
}
.ide-combo:focus {
    border-color: var(--border-focus);
}

.doc-nav-root {
    fill-parent: 1;
    gap: 0px;
    align-items: stretch;
    background-color: var(--doc-nav-bg);
}

.doc-nav-bar {
    height: 21px;
    padding: 0px 4px;
    gap: 4px;
    align-items: center;
    background-color: var(--doc-nav-bg);
}

.doc-nav-combo {
    height: 18px;
    background-color: var(--doc-nav-combo-bg);
    border-color: #00000000;
    border-width: 1px;
    border-radius: 3px;
    padding-x: 8px;
    combo-text: var(--text);
    combo-arrow: var(--text-dim);
    combo-popup-bg: var(--bg-elevated);
    combo-popup-border: var(--border-hover);
    combo-hover-bg: var(--bg-hover);
    combo-select-bg: var(--bg-select);
    font-size: 12px;
}
.doc-nav-combo:hover {
    background-color: var(--doc-nav-combo-hover);
}
.doc-nav-combo:focus {
    background-color: var(--doc-nav-combo-hover);
    border-color: var(--border-focus);
}

.doc-nav-sep {
    height: 1px;
    align-self: stretch;
    background-color: var(--doc-nav-border);
}

.build-bar {
    fill-parent: 1;
    padding: 0px 5px;
    gap: 5px;
    align-items: center;
}

.build-combo {
    height: 22px;
    background-color: var(--tb-combo-bg);
    border-color: var(--tb-combo-border);
    border-width: 1px;
    border-radius: 4px;
    padding-x: 8px;
    combo-text: var(--text);
    combo-arrow: var(--text-dim);
    combo-popup-bg: var(--bg-elevated);
    combo-popup-border: var(--border-hover);
    combo-hover-bg: var(--bg-hover);
    combo-select-bg: var(--bg-select);
    font-size: 12px;
}
.build-combo:hover {
    background-color: var(--tb-combo-hover);
    border-color: var(--border-hover);
}
.build-combo:focus {
    border-color: var(--border-focus);
}

.tb-vsep {
    width: 1px;
    height: 14px;
    background-color: var(--tb-sep);
}

.tb-action-btn {
    height: 22px;
    background-color: var(--tb-action-bg);
    border-radius: 4px;
    color: var(--text);
    font-size: 12px;
    padding-x: 7px;
}
.tb-action-btn:hover {
    background-color: var(--tb-action-hover);
}
.tb-action-btn:pressed {
    background-color: var(--tb-action-press);
}

.prog-tree {
    flex: 1;
    background-color: var(--bg-panel);
    tree-row-height: 23px;
    tree-indent: 14px;
    tree-box-size: 11px;
    tree-lines: 0;
    tree-text: var(--text);
    tree-dim: var(--text-dim);
    tree-stripe: var(--bg-panel);
    tree-hover: var(--bg-hover);
    tree-select: var(--bg-select);
    tree-line-color: var(--border);
    tree-box-fg: var(--text-dim);
    tree-check-fg: var(--accent-bright);
    scrollbar-width: 5px;
    scrollbar-color: var(--scroll-thumb);
    font-size: 12px;
}

.toolbox-list {
    flex: 1;
    background-color: var(--bg-panel);
    list-row-height: 24px;
    list-header-height: 0px;
    list-text-color: var(--text);
    list-group-bg: var(--list-group-bg);
    list-group-text-color: var(--list-group-text);
    list-header-text-color: var(--text-dim);
    list-hover-color: var(--bg-hover);
    list-select-color: var(--bg-select);
    list-cell-pad: 6px;
    list-tile-width: 64px;
    list-tile-height: 54px;
    list-icon-size: 16px;
    list-item-gap: 4px;
    scrollbar-width: 5px;
    scrollbar-color: var(--scroll-thumb);
    font-size: 12px;
}

.error-list {
    flex: 1;
    background-color: var(--bg-panel);
    list-row-height: 23px;
    list-header-height: 24px;
    list-header-color: var(--list-header-bg);
    list-header-text-color: var(--text-dim);
    list-text-color: var(--text);
    list-hover-color: var(--bg-hover);
    list-select-color: var(--bg-select);
    list-line-color: var(--list-line);
    list-sort-arrow-mode: 2;
    list-cell-pad: 8px;
    scrollbar-width: 5px;
    scrollbar-color: var(--scroll-thumb);
    font-size: 12px;
}

.ide-console {
    flex: 1;
    console-bg: var(--console-bg);
    console-gutter-width: 0px;
    console-pad-x: 8px;
    color: var(--console-program);
    console-color-info: var(--console-info);
    console-color-warn: var(--console-warn);
    console-color-error: var(--console-error);
    font-size: 12px;
}

.hint-memo {
    flex: 1;
    multiline: 1;
    word-wrap: 1;
    background-color: var(--console-bg);
    border-color: var(--console-bg);
    border-width: 0px;
    border-radius: 0px;
    color: var(--text);
    selection-color: var(--bg-select);
    caret-color: var(--accent-bright);
    padding-x: 6px;
    padding-y: 4px;
    font-size: 12px;
}

.dim-label {
    color: var(--text-dim);
    font-size: 12px;
}

.empty-hint {
    flex: 1;
    background-color: var(--bg-panel);
    color: var(--text-muted);
    font-size: 12px;
    padding: 12px;
}

/* ---- VS 2026 空工作区 / 起始页（新建对话框底板 & 关闭工程后的干净工作区） ---- */
.welcome-bg {
    fill-parent: 1;
    flex: 1;
    background-color: var(--bg-base);
    justify-content: center;
    align-items: center;
    padding: 20px;
}

.welcome-card {
    width: 800px;
    max-width: 94%;
    height: 680px;
    max-height: 94%;
    background-color: var(--bg-panel);
    border-color: var(--border);
    border-width: 1px;
    border-radius: 6px;
    padding: 20px 24px;
    gap: 12px;
}

.welcome-tpl-list {
    flex: 1;
    background-color: var(--dlg-list-bg);
    border-color: var(--border);
    border-width: 1px;
    border-radius: 4px;
    list-row-height: 25px;
    list-header-height: 0px;
    list-text-color: var(--text);
    list-hover-color: var(--bg-hover);
    list-select-color: var(--bg-select);
    list-cell-pad: 6px;
    list-tile-width: 134px;
    list-tile-height: 74px;
    list-icon-size: 22px;
    list-item-gap: 8px;
    scrollbar-width: 5px;
    scrollbar-color: var(--scroll-thumb);
    font-size: 12px;
}

.welcome-title {
    color: var(--text);
    font-size: 20px;
    font-weight: 700;
    height: 28px;
}

.welcome-sub {
    color: var(--text-dim);
    font-size: 12px;
    height: 18px;
}

.welcome-sec {
    color: var(--text-dim);
    font-size: 12px;
    font-weight: 600;
    height: 18px;
}

.welcome-field {
    color: var(--text);
    font-size: 12px;
    height: 20px;
}

.welcome-tpl-btn {
    height: 30px;
    padding-x: 10px;
    background-color: var(--bg-elevated);
    border-color: var(--border);
    border-width: 1px;
    border-radius: 4px;
    color: var(--text);
    font-size: 12px;
}
.welcome-tpl-btn:hover {
    background-color: var(--bg-hover);
    border-color: var(--border-focus);
}
.welcome-tpl-btn:pressed {
    background-color: var(--bg-select);
}

.welcome-hint {
    color: var(--text-muted);
    font-size: 11px;
    height: 16px;
}

/* ---- 通用模态对话框样式族（所有 dialogs/*.json 共享，一键跟随暗色/亮色主题） ---- */
.dlg-root {
    background-color: var(--dlg-bg);
    fill-parent: 1;
    padding: 14px;
    gap: 10px;
}

.dlg-body {
    flex: 1;
    gap: 10px;
}

.dlg-row {
    height: 28px;
    align-items: center;
    gap: 8px;
}

.dlg-col {
    gap: 6px;
}

.dlg-footer {
    height: 30px;
    justify-content: flex-end;
    align-items: center;
    gap: 8px;
}

.dlg-footer-split {
    height: 30px;
    align-items: center;
    gap: 8px;
}

.dlg-sep {
    height: 1px;
    background-color: var(--border);
}

.dlg-label {
    color: var(--text);
    font-size: 12px;
    height: 22px;
}

.dlg-hint {
    color: var(--text-dim);
    font-size: 12px;
    height: 20px;
}

.dlg-card {
    background-color: var(--dlg-card);
    border-color: var(--border);
    border-width: 1px;
    border-radius: 5px;
    padding: 8px 10px;
    gap: 4px;
}

.dlg-btn {
    height: 28px;
    min-width: 76px;
    padding-x: 12px;
    background-color: var(--dlg-btn-bg);
    border-color: var(--dlg-btn-border);
    border-width: 1px;
    border-radius: 4px;
    color: var(--text);
    font-size: 12px;
}
.dlg-btn:hover {
    background-color: var(--dlg-btn-hover);
    border-color: var(--dlg-btn-hover-border);
}
.dlg-btn:pressed {
    background-color: var(--dlg-btn-press);
}
.dlg-btn:disabled {
    background-color: var(--dlg-btn-dis-bg);
    border-color: var(--dlg-btn-dis-border);
    color: var(--text-muted);
}

.dlg-btn-sm {
    height: 26px;
    padding-x: 10px;
    background-color: var(--dlg-btn-bg);
    border-color: var(--dlg-btn-border);
    border-width: 1px;
    border-radius: 4px;
    color: var(--text);
    font-size: 12px;
}
.dlg-btn-sm:hover {
    background-color: var(--dlg-btn-hover);
    border-color: var(--dlg-btn-hover-border);
}

.dlg-btn-primary {
    height: 28px;
    min-width: 82px;
    padding-x: 14px;
    background-color: var(--accent);
    border-color: var(--accent-bright);
    border-width: 1px;
    border-radius: 4px;
    color: #FFFFFF;
    font-size: 12px;
}
.dlg-btn-primary:hover {
    background-color: var(--accent-hover);
    border-color: var(--accent-hover-border);
}
.dlg-btn-primary:pressed {
    background-color: var(--accent-pressed);
}

.dlg-input {
    height: 26px;
    background-color: var(--bg-input);
    border-color: var(--border);
    border-width: 1px;
    border-radius: 4px;
    color: var(--text);
    placeholder-color: var(--text-muted);
    caret-color: var(--accent-bright);
    selection-color: var(--bg-select);
    padding-x: 8px;
    font-size: 12px;
}
.dlg-input:hover {
    border-color: var(--border-hover);
}
.dlg-input:focus {
    border-color: var(--border-focus);
}

.dlg-memo {
    flex: 1;
    multiline: 1;
    word-wrap: 1;
    background-color: var(--bg-input);
    border-color: var(--border);
    border-width: 1px;
    border-radius: 4px;
    color: var(--text);
    placeholder-color: var(--text-muted);
    caret-color: var(--accent-bright);
    selection-color: var(--bg-select);
    padding-x: 8px;
    padding-y: 6px;
    font-size: 12px;
}
.dlg-memo:focus {
    border-color: var(--border-focus);
}

.dlg-combo {
    height: 26px;
    background-color: var(--bg-input);
    border-color: var(--border);
    border-width: 1px;
    border-radius: 4px;
    padding-x: 8px;
    combo-text: var(--text);
    combo-arrow: var(--text-dim);
    combo-popup-bg: var(--bg-elevated);
    combo-popup-border: var(--border-hover);
    combo-hover-bg: var(--bg-hover);
    combo-select-bg: var(--bg-select);
    font-size: 12px;
}
.dlg-combo:hover {
    background-color: var(--bg-hover);
    border-color: var(--border-hover);
}
.dlg-combo:focus {
    border-color: var(--border-focus);
}

.dlg-num {
    height: 26px;
    background-color: var(--bg-input);
    border-color: var(--border);
    border-width: 1px;
    border-radius: 4px;
    color: var(--text);
    caret-color: var(--accent-bright);
    selection-color: var(--bg-select);
    number-arrow-w: 18px;
    number-arrow-bg: var(--dlg-num-arrow-bg);
    number-arrow-fg: var(--text-dim);
    font-size: 12px;
}

.dlg-check {
    height: 24px;
    color: var(--text);
    border-color: var(--dlg-check-border);
    border-width: 1.5px;
    border-radius: 3px;
    indicator-size: 15px;
    check-color: #FFFFFF;
    font-size: 12px;
}
.dlg-check:checked {
    background-color: var(--accent);
    border-color: var(--accent-bright);
}
.dlg-check:hover {
    border-color: var(--accent-bright);
}

.dlg-radio {
    height: 24px;
    color: var(--text);
    border-color: var(--dlg-check-border);
    border-width: 1.5px;
    indicator-size: 15px;
    check-color: #FFFFFF;
    font-size: 12px;
}
.dlg-radio:checked {
    background-color: var(--accent);
    border-color: var(--accent-bright);
    check-color: #FFFFFF;
}
.dlg-radio:hover {
    border-color: var(--accent-bright);
}

.dlg-group {
    background-color: var(--dlg-group);
    border-color: var(--border);
    border-width: 1px;
    border-radius: 5px;
    color: var(--text-dim);
    padding-x: 10px;
    font-size: 12px;
}

.dlg-group-inner {
    fill-parent: 1;
    padding: 16px 12px 10px 12px;
    gap: 6px;
}

.dlg-tab {
    flex: 1;
    tab-height: 28px;
    tab-min-width: 78px;
    tab-pad-x: 12px;
    tab-gap: 2px;
    tab-variant: 1;
    tab-frame-border: 1px;
    tab-track: var(--dlg-tab-track);
    tab-pill: var(--dlg-tab-pill);
    tab-hover: var(--dlg-tab-hover);
    tab-text: var(--text-dim);
    tab-text-active: var(--dlg-tab-active-text);
    tab-page-bg: var(--dlg-tab-page);
    tab-line: var(--border);
    tab-accent: var(--accent-bright);
    font-size: 12px;
}

.dlg-tab-page {
    fill-parent: 1;
    background-color: var(--dlg-tab-page);
    padding: 12px;
    gap: 8px;
}

.dlg-tree {
    flex: 1;
    background-color: var(--dlg-list-bg);
    border-color: var(--border);
    border-width: 1px;
    border-radius: 4px;
    tree-row-height: 25px;
    tree-indent: 16px;
    tree-lines: 0;
    tree-text: var(--text);
    tree-dim: var(--text-dim);
    tree-stripe: var(--dlg-list-bg);
    tree-hover: var(--bg-hover);
    tree-select: var(--bg-select);
    tree-line-color: var(--border);
    tree-box-fg: var(--text-dim);
    tree-check-fg: var(--accent-bright);
    scrollbar-width: 5px;
    scrollbar-color: var(--scroll-thumb);
    font-size: 12px;
}

.dlg-list {
    flex: 1;
    background-color: var(--dlg-list-bg);
    border-color: var(--border);
    border-width: 1px;
    border-radius: 4px;
    list-row-height: 25px;
    list-header-height: 24px;
    list-header-color: var(--list-header-bg);
    list-header-text-color: var(--text-dim);
    list-text-color: var(--text);
    list-hover-color: var(--bg-hover);
    list-select-color: var(--bg-select);
    list-line-color: var(--dlg-list-line);
    list-cell-pad: 8px;
    list-tile-width: 96px;
    list-tile-height: 68px;
    list-icon-size: 20px;
    list-item-gap: 6px;
    scrollbar-width: 5px;
    scrollbar-color: var(--scroll-thumb);
    font-size: 12px;
}

.dlg-list-plain {
    flex: 1;
    background-color: var(--dlg-list-bg);
    border-color: var(--border);
    border-width: 1px;
    border-radius: 4px;
    list-row-height: 25px;
    list-header-height: 0px;
    list-text-color: var(--text);
    list-hover-color: var(--bg-hover);
    list-select-color: var(--bg-select);
    list-cell-pad: 8px;
    list-tile-width: 96px;
    list-tile-height: 68px;
    list-icon-size: 20px;
    list-item-gap: 6px;
    scrollbar-width: 5px;
    scrollbar-color: var(--scroll-thumb);
    font-size: 12px;
}

.dlg-img {
    flex: 1;
    image-fit: 1;
    image-bg: var(--dlg-img-bg);
    image-border: var(--border);
    image-mark: var(--text-muted);
    image-mark-on: var(--accent-bright);
    border-radius: 4px;
}

.dlg-color {
    height: 26px;
    background-color: var(--bg-input);
    colorpicker-border: var(--border-hover);
    colorpicker-inset: 4px;
    colorpicker-none-a: var(--dlg-none-a);
    colorpicker-none-b: var(--dlg-none-b);
    border-radius: 4px;
}

.dlg-progress {
    height: 18px;
    background-color: var(--dlg-prog-track);
    border-color: var(--border);
    border-width: 1px;
    border-radius: 4px;
    progress-color: var(--accent);
    progress-text: 1;
    color: var(--dlg-prog-text);
    font-size: 11px;
}

.dlg-circle {
    circle-thickness: 5px;
    circle-track: var(--dlg-circle-track);
    circle-fill: var(--accent-bright);
    circle-text: var(--text);
    circle-text-size: 12px;
}
)CSS";

/// 当前活跃主题模式（供全部面板与独立模态对话框自动同步）
inline bool& active_light_theme() {
    static bool s_light = false;
    return s_light;
}

/// 拼装暗色或亮色完整 CSS 文本
inline const std::string& easycore_theme_css(bool light) {
    static const std::string kDark  = std::string(kEasyCoreDarkVars) + kEasyCoreSharedRules;
    static const std::string kLight = std::string(kEasyCoreLightVars) + kEasyCoreSharedRules;
    return light ? kLight : kDark;
}

inline const char* current_theme_css() {
    return easycore_theme_css(active_light_theme()).c_str();
}

} // namespace easycore_ide
