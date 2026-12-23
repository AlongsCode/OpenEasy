#include "ide_core/ide_color_share.hpp"
#include "ide_core/ide_project_store.hpp"

#include <yyjson.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>

namespace easycore_ide::core {
namespace {
namespace fs = std::filesystem;
constexpr size_t max_json = 64 * 1024;
constexpr char format[] = "OpenEasy.CodeTheme";

std::expected<std::string, std::string> read_limited(const std::string& path) {
    const auto file = utf8_to_fs_path(path);
    std::error_code ec;
    if (!fs::is_regular_file(file, ec)) return std::unexpected("找不到文件，请检查路径。");
    std::ifstream in(file, std::ios::binary | std::ios::ate);
    const auto length = static_cast<std::streamoff>(in.tellg());
    if (length <= 0) return std::unexpected("文件为空或无法读取。");
    if (static_cast<uint64_t>(length) > max_json)
        return std::unexpected("请选择不含图片的配色 JSON，文件大小上限为 64 KiB。");
    std::string result(static_cast<size_t>(length), '\0');
    if (!in.seekg(0).read(result.data(), length)) return std::unexpected("读取文件失败。");
    return result;
}

std::expected<void, std::string> write_file(const fs::path& path, std::string_view data) {
    auto tmp = path;
    tmp += ".tmp-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    std::ofstream out(tmp, std::ios::binary | std::ios::noreplace);
    if (!out) return std::unexpected("无法写入文件，请检查目录权限。");
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    out.close();
    std::error_code ec;
    if (out) fs::rename(tmp, path, ec);
    if (!out || ec) {
        fs::remove(tmp, ec);
        return std::unexpected("保存失败，请检查文件权限和可用空间。");
    }
    return {};
}

std::string_view string_field(yyjson_val* obj, const char* key) {
    auto* v = yyjson_obj_get(obj, key);
    if (!yyjson_is_str(v)) return {};
    return {yyjson_get_str(v), yyjson_get_len(v)};
}

bool valid_name(std::string_view name) {
    return !name.empty() && name.size() <= 512 &&
        std::none_of(name.begin(), name.end(), [](unsigned char c) { return c < 32 || c == 127; });
}

} // namespace

std::expected<void, std::string> export_code_theme(const std::string& path, const IdeCodeProfile& p) {
    if (!valid_name(p.name) || !is_ide_code_scheme(p.base)) return std::unexpected("请检查配色方案名称和基础方案。");
    const auto target = utf8_to_fs_path(path);
    std::error_code ec;
    if (fs::equivalent(target, utf8_to_fs_path(resolve_ide_settings_path()), ec))
        return std::unexpected("请另选文件，不能覆盖 IDE 的配置文件。");
    std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)> doc(yyjson_mut_doc_new(nullptr), yyjson_mut_doc_free);
    auto* d = doc.get();
    auto* root = yyjson_mut_obj(d);
    yyjson_mut_doc_set_root(d, root);
    yyjson_mut_obj_add_str(d, root, "format", format);
    yyjson_mut_obj_add_int(d, root, "version", 1);
    yyjson_mut_obj_add_str(d, root, "name", p.name.c_str());
    yyjson_mut_obj_add_str(d, root, "base", p.base.c_str());
    auto* colors = yyjson_mut_obj_add_obj(d, root, "colors");
    const auto defaults = preset_ide_code_colors(p.base, p.base == "classic_light");
    for (const auto& field : kIdeCodeColorFields) {
        const auto& value = p.colors.*field.member;
        const auto& hex = value.empty() ? defaults.*field.member : value;
        uint8_t r, g, b, a;
        if (!parse_ide_hex_color(hex, r, g, b, a)) return std::unexpected("存在无效的颜色值。");
        yyjson_mut_obj_add_str(d, colors, field.key, hex.c_str());
    }
    auto* bg = yyjson_mut_obj_add_obj(d, root, "backdrop");
    yyjson_mut_obj_add_int(d, bg, "mode", p.backdrop.mode);
    yyjson_mut_obj_add_int(d, bg, "opacity", p.backdrop.opacity);
    size_t size = 0;
    std::unique_ptr<char, decltype(&std::free)> json(
        yyjson_mut_write(d, YYJSON_WRITE_PRETTY_TWO_SPACES, &size), std::free);
    if (!json) return std::unexpected("无法生成配色文件。");
    return write_file(target, {json.get(), size});
}

std::expected<IdeCodeProfile, std::string> import_code_theme(
    const std::string& path, std::span<const std::string> existing_names) {
    auto data = read_limited(path);
    if (!data) return std::unexpected(data.error());
    std::string_view json = *data;
    if (json.starts_with("\xEF\xBB\xBF")) json.remove_prefix(3);
    std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> doc(
        yyjson_read(json.data(), json.size(), 0), yyjson_doc_free);
    if (!doc) return std::unexpected("无法解析 JSON，请检查文件内容。");
    auto* root = yyjson_doc_get_root(doc.get());
    if (string_field(root, "format") != format) return std::unexpected("请选择 OpenEasy 配色方案 JSON。");
    if (yyjson_get_uint(yyjson_obj_get(root, "version")) != 1) return std::unexpected("不支持该配色文件版本。");
    const auto name = string_field(root, "name");
    const auto base = string_field(root, "base");
    if (!valid_name(name) || name.front() == ' ' || name.back() == ' ' || !is_ide_code_scheme(base))
        return std::unexpected("方案名称或基础方案无效。");
    IdeCodeProfile p;
    p.base = base;
    p.name = name;
    for (int n = 2; std::find(existing_names.begin(), existing_names.end(), p.name) != existing_names.end(); ++n)
        p.name = std::string(name) + " (" + std::to_string(n) + ")";
    if (!valid_name(p.name)) return std::unexpected("同名方案过长，请先缩短名称。");
    auto* colors = yyjson_obj_get(root, "colors");
    p.colors = preset_ide_code_colors(p.base, p.base == "classic_light");
    bool any = false;
    for (const auto& field : kIdeCodeColorFields) {
        if (!yyjson_obj_get(colors, field.key)) continue;
        uint8_t r, g, b, a;
        if (!parse_ide_hex_color(string_field(colors, field.key), r, g, b, a))
            return std::unexpected(std::string(field.label) + "颜色无效。");
        p.colors.*field.member = format_ide_hex_color(r, g, b, a);
        any = true;
    }
    if (!any) return std::unexpected("文件中没有有效的配色项。");
    auto* bg = yyjson_obj_get(root, "backdrop");
    if (!bg) return p;
    if (!yyjson_is_obj(bg) || yyjson_obj_get(bg, "path") || yyjson_obj_get(bg, "imageBase64"))
        return std::unexpected("请使用不包含图片及本机路径的配色 JSON。");
    auto read_option = [&](const char* key, int& out, int upper) {
        auto* v = yyjson_obj_get(bg, key);
        if (!v) return true;
        if (!yyjson_is_uint(v) || yyjson_get_uint(v) > static_cast<uint64_t>(upper)) return false;
        out = static_cast<int>(yyjson_get_uint(v));
        return true;
    };
    if (!read_option("mode", p.backdrop.mode, 3) || !read_option("opacity", p.backdrop.opacity, 100))
        return std::unexpected("背景图显示方式或不透明度无效。");
    return p;
}

} // namespace easycore_ide::core
