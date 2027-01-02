#pragma once

#include "ide_app.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide {

enum class ResourcePayloadCategory : uint8_t {
    Empty = 0,
    Image,
    Audio,
    Text,
    Binary,
};

struct ResourcePayloadSummary {
    uint32_t                 res_id = 0;
    edk::ids::ResourceKind   res_kind = edk::ids::ResourceKind::Picture;
    std::string              name;
    std::string              remark;
    bool                     is_public = false;
    ResourcePayloadCategory  category = ResourcePayloadCategory::Empty;
    std::string              format_tag;
    std::string              format_detail;
    size_t                   size_bytes = 0;
    std::string              size_human;
    int32_t                  image_width = 0;
    int32_t                  image_height = 0;
    std::string              md5_hex;
    std::string              md5_prefix;
    std::vector<std::string> hex_lines;
    std::string              text_excerpt;
    std::string              action_hint;
};

/// 纯内存分析图片/声音/任意二进制资源载荷（支持图片、音频、PE/SYS/DLL、ZIP、ELF、JSON/UTF-8 等魔数识别）。
ResourcePayloadSummary inspect_binary_resource_payload(
    uint32_t res_id,
    std::string_view name,
    edk::ids::ResourceKind res_kind,
    bool is_public,
    std::string_view remark,
    std::span<const uint8_t> payload);

/// 按资源 ID 在工程中查找并分析二进制资源载荷。
bool inspect_project_resource_by_id(
    const eobjparse::Project& raw,
    uint32_t res_id,
    ResourcePayloadSummary& out_summary,
    std::span<const uint8_t>* out_payload = nullptr);

/// 生成底部「提示」面板使用的纯文本摘要与结构化 HintTableDoc 表格文档。
void build_resource_preview_hint_doc(
    const ResourcePayloadSummary& summary,
    std::string& out_plain_text,
    core::HintTableDoc& out_doc);

/// 在程序树面板底部挂载轻量资源预览条，并在主窗口根容器挂载悬停预览浮窗。
void mount_prog_tree_resource_preview(IdeApp& app);

/// 单击程序树资源节点：更新底部「提示」面板结构化摘要，并展示左侧轻量预览条（含真实图片缩略图/属性入口）。
void show_prog_tree_resource_click_preview(IdeApp& app, uint32_t res_id, bool activate_hint_tab = true);

/// 隐藏左侧程序树底部资源预览条（切到非资源节点或关闭工程时调用）。
void hide_prog_tree_resource_click_preview(IdeApp& app);

/// 隐藏程序树悬停资源预览浮窗（失焦、缩放、重建树或点击时调用）。
void hide_prog_tree_resource_hover_preview(IdeApp& app);

/// 清除已缓存的预览缩略图图像句柄（工程重新加载或资源更新时调用）。
void clear_prog_tree_resource_preview_cache(IdeApp& app);

/// 按程序树节点 ID 立即展示悬停资源预览浮窗（亦供自动化自检直接触发校验）。
bool show_prog_tree_resource_hover_preview_for_node(IdeApp& app, int32_t node_id);

bool is_prog_tree_resource_hover_preview_visible(const IdeApp& app) noexcept;
bool is_prog_tree_resource_strip_visible(const IdeApp& app) noexcept;

} // namespace easycore_ide
