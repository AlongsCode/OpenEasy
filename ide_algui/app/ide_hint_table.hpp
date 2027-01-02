#pragma once

// 提示面板「表格化显示」：把支持库/命令/类型/常量等纯文本提示解析成表格文档，
// 再用 AlGUI 的跨平台画布接口（alg_canvas_*）绘制（不依赖任何平台 GDI/Win32 绘制代码）。

#include <algui/algui.h>

#include "ide_core/ide_hint_doc.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace easycore_ide {

struct IdeApp;

using core::HintCell;
using core::HintRow;
using core::HintRole;
using core::HintSeg;
using core::HintTableDoc;
using core::kHintRoleCmd;
using core::kHintRoleNote;
using core::kHintRoleParam;
using core::kHintRoleRet;
using core::kHintRoleText;
using core::kHintRoleType;
using core::kHintRoleVar;

// 将纯文本提示（UTF-8）解析为表格文档（无结构化文档时的默认回退）；任何不认识的文本行都会作为整行正文保留。
HintTableDoc build_hint_table_doc(const std::string& hint_utf8);

inline constexpr uint32_t kHintTableMagic = 0x48545442u; // 'HTTB'

struct HintTableState {
    uint32_t       magic = 0;
    IdeApp*        app = nullptr;
    HintTableDoc   doc;
    std::string    source_text;
    bool           doc_dirty = true;
    float          scroll = 0.0f;
    float          content_h = 0.0f;
    float          table_w = 0.0f; // 表格实际绘制宽度（备注不铺满整行）
    bool           laid_out = false;
    float          lay_w = -1.0f;

    struct LaidCell {
        int   col = 0;
        int   span = 1;
        float x = 0.0f;
        float w = 0.0f;
    };
    struct LaidRow {
        int   seg = 0;
        int   row = 0;
        float y = 0.0f;
        float h = 0.0f;
        std::vector<LaidCell> cells;
    };
    std::vector<LaidRow> rows;

    int32_t sel_seg = -1;
    int32_t sel_row = -1;
    int32_t sel_col = -1;

    bool    sb_dragging = false;
    bool    sb_hover = false;
    float   sb_drag_offset = 0.0f;

    // 悬停浮层模式：复用同一套 HintTableDoc 绘制，自适应用户窗口大小。
    bool          overlay = false;
    bool          attribute_grid = false; // 仅命令/参数存在自定义属性时用 09 网格
    alg_window    detached = 0; // 仅主窗的测量控件持有跨界提示窗
    alg_rect      overlay_anchor{0, 0, 0, 0};
    alg_size      overlay_size{-1, -1};
};

int32_t ALG_CALL hint_table_proc(alg_widget self, int32_t event,
                                 const alg_widget_event_info* info, void* user);

// ---- IDE 侧接口 ----
void hint_table_set_source(IdeApp& app, const std::string& hint_utf8);
void hint_table_set_doc(IdeApp& app, const std::string& hint_utf8, const core::HintTableDoc& doc);
void hint_table_refresh_settings(IdeApp& app);
bool hint_table_mode_active(const IdeApp& app);
void apply_hint_view_mode(IdeApp& app, bool table_mode, bool persist);
// 悬停时以浮层形式显示与「提示」面板一致的表格（复用同一表格绘制与配色）。
void hint_table_overlay_show(IdeApp& app, const std::string& hint_utf8,
                             const core::HintTableDoc& doc, const alg_rect& anchor_rect,
                             std::string kind = {}, float editor_top = 0.0f);
void hint_table_overlay_hide(IdeApp& app);
bool hint_table_overlay_visible(const IdeApp& app);

} // namespace easycore_ide
