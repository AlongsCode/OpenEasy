#include "mvision.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace mv {

namespace {

static std::vector<std::string> split_by(std::string_view s, char sep) {
    std::vector<std::string> out;
    if (s.empty()) return out;
    std::size_t pos = 0;
    while (pos <= s.size()) {
        std::size_t p = s.find(sep, pos);
        std::string_view tok = (p == std::string_view::npos) ? s.substr(pos) : s.substr(pos, p - pos);
        if (!tok.empty()) out.emplace_back(tok);
        if (p == std::string_view::npos) break;
        pos = p + 1;
    }
    return out;
}

static void draw_rect_outline(ImageBGRA& img, int x, int y, int w, int h, std::uint32_t bgr) {
    if (img.empty() || w <= 0 || h <= 0) return;
    int x0 = std::clamp(x, 0, img.width - 1);
    int y0 = std::clamp(y, 0, img.height - 1);
    int x1 = std::clamp(x + w - 1, 0, img.width - 1);
    int y1 = std::clamp(y + h - 1, 0, img.height - 1);
    for (int cx = x0; cx <= x1; ++cx) {
        img.row(y0)[cx] = bgr;
        img.row(y1)[cx] = bgr;
    }
    for (int cy = y0; cy <= y1; ++cy) {
        img.row(cy)[x0] = bgr;
        img.row(cy)[x1] = bgr;
    }
}

} // namespace

// YOLO 模型槽位管理
std::int32_t MachineVision::LoadAi(std::string_view file) {
    std::wstring wp = ResolvePath(file);
    DWORD attr = GetFileAttributesW(wp.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY)) return 0;
    ai_module_path_.assign(file);
    ai_loaded_ = true;
    return 1;
}

std::int32_t MachineVision::LoadAiMemory(std::int32_t addr, std::int32_t size) {
    if (addr == 0 || size <= 0) return 0;
    const std::uint8_t* ptr = ResolveBufferPtr(addr, static_cast<std::size_t>(size));
    if (!ptr) return 0;
    ai_loaded_ = true;
    return 1;
}

std::int32_t MachineVision::AiYoloFreeModel(std::int32_t index) {
    if (index < 0 || index >= kMaxYoloModels) return 0;
    yolo_models_[index] = YoloModelSlot{};
    return 1;
}

std::int32_t MachineVision::AiYoloSetVersion(std::string_view Ver) {
    if (Ver.empty()) return 0;
    ai_yolo_version_.assign(Ver);
    return 1;
}

std::int32_t MachineVision::AiYoloSetModel(std::int32_t index, std::string_view file, std::string_view pwd) {
    if (index < 0 || index >= kMaxYoloModels) return 0;
    std::wstring wp = ResolvePath(file);
    HANDLE hf = CreateFileW(wp.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf == INVALID_HANDLE_VALUE) return 0;
    LARGE_INTEGER li{};
    if (!GetFileSizeEx(hf, &li) || li.QuadPart <= 0 || li.QuadPart > 512LL * 1024 * 1024) {
        CloseHandle(hf); return 0;
    }
    std::vector<std::uint8_t> raw(static_cast<std::size_t>(li.QuadPart));
    DWORD rd = 0;
    BOOL ok = ::ReadFile(hf, raw.data(), static_cast<DWORD>(raw.size()), &rd, nullptr);
    CloseHandle(hf);
    if (!ok || rd != raw.size()) return 0;

    if (is_encrypted_res(raw.data(), raw.size())) {
        std::size_t off = 0, len = 0;
        if (!decrypt_res(raw, pwd, off, len)) return 0;
        raw.erase(raw.begin(), raw.begin() + static_cast<std::ptrdiff_t>(off));
        raw.resize(len);
    }

    auto& slot = yolo_models_[index];
    slot.loaded = true;
    slot.version = ai_yolo_version_;
    slot.file_path.assign(file);
    slot.raw_bytes = std::move(raw);
    return 1;
}

std::int32_t MachineVision::AiYoloSetModelMemory(std::int32_t index, std::int32_t addr, std::int32_t size, std::string_view pwd) {
    if (index < 0 || index >= kMaxYoloModels || addr == 0 || size <= 0) return 0;
    const std::uint8_t* ptr = ResolveBufferPtr(addr, static_cast<std::size_t>(size));
    if (!ptr) return 0;
    std::vector<std::uint8_t> raw(ptr, ptr + size);
    if (is_encrypted_res(raw.data(), raw.size())) {
        std::size_t off = 0, len = 0;
        if (!decrypt_res(raw, pwd, off, len)) return 0;
        raw.erase(raw.begin(), raw.begin() + static_cast<std::ptrdiff_t>(off));
        raw.resize(len);
    }
    auto& slot = yolo_models_[index];
    slot.loaded = true;
    slot.version = ai_yolo_version_;
    slot.file_path.clear();
    slot.raw_bytes = std::move(raw);
    return 1;
}

std::int32_t MachineVision::AiYoloUseModel(std::int32_t index) {
    if (index < 0 || index >= kMaxYoloModels) return 0;
    ai_cur_model_ = index;
    return 1;
}

std::string MachineVision::AiYoloDetectObjects(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                               double /*prob*/, double /*iou*/) {
    // TODO: 接入 ONNX Runtime 推理后端，当前仅校验已加载模型与截屏区域
    if (ai_cur_model_ < 0 || ai_cur_model_ >= kMaxYoloModels || !yolo_models_[ai_cur_model_].loaded) return {};
    ImageBGRA img; int ox = 0, oy = 0;
    if (!CaptureRegion(x1, y1, x2, y2, img, ox, oy)) return {};
    return {};
}

std::int32_t MachineVision::AiYoloDetectObjectsToDataBmp(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                                         double prob, double iou,
                                                         std::int32_t& data, std::int32_t& size, std::int32_t /*mode*/) {
    data = 0; size = 0;
    ImageBGRA img; int ox = 0, oy = 0;
    if (!CaptureRegion(x1, y1, x2, y2, img, ox, oy)) return 0;
    std::string dets = AiYoloDetectObjects(x1, y1, x2, y2, prob, iou);
    for (const auto& item : split_by(dets, '|')) {
        auto f = split_by(item, ',');
        if (f.size() == 6) {
            draw_rect_outline(img, std::atoi(f[2].c_str()) - ox, std::atoi(f[3].c_str()) - oy,
                              std::atoi(f[4].c_str()), std::atoi(f[5].c_str()), 0x0000FF00u);
        }
    }
    std::vector<std::uint8_t> bmp;
    if (!encode_bmp_24(img, bmp)) return 0;
    size = static_cast<std::int32_t>(bmp.size());
    data = RegisterOwnedBuffer(std::move(bmp));
    return data != 0 ? 1 : 0;
}

std::int32_t MachineVision::AiYoloDetectObjectsToFile(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                                      double prob, double iou, std::string_view file, std::int32_t /*mode*/) {
    ImageBGRA img; int ox = 0, oy = 0;
    if (!CaptureRegion(x1, y1, x2, y2, img, ox, oy)) return 0;
    std::string dets = AiYoloDetectObjects(x1, y1, x2, y2, prob, iou);
    for (const auto& item : split_by(dets, '|')) {
        auto f = split_by(item, ',');
        if (f.size() == 6) {
            draw_rect_outline(img, std::atoi(f[2].c_str()) - ox, std::atoi(f[3].c_str()) - oy,
                              std::atoi(f[4].c_str()), std::atoi(f[5].c_str()), 0x0000FF00u);
        }
    }
    return save_bmp_24(ResolvePath(file), img) ? 1 : 0;
}

// 按行高阈值分组冒泡排序 (y, x)
std::string MachineVision::AiYoloSortsObjects(std::string_view objects, std::int32_t height) {
    auto items = split_by(objects, '|');
    if (items.empty()) return {};
    struct ObjKey { std::size_t idx; int x; int y; };
    std::vector<ObjKey> keys;
    keys.reserve(items.size());
    for (std::size_t i = 0; i < items.size(); ++i) {
        auto fields = split_by(items[i], ',');
        if (fields.size() != 6) return {};
        keys.push_back({i, std::atoi(fields[2].c_str()), std::atoi(fields[3].c_str())});
    }
    std::size_t n = keys.size();
    for (std::size_t pass = 0; pass + 1 < n; ++pass) {
        for (std::size_t j = 0; j + 1 < n - pass; ++j) {
            const auto& a = keys[j];
            const auto& b = keys[j + 1];
            if ((a.y - b.y > height) || (b.y - a.y <= height && a.x > b.x)) {
                std::swap(keys[j], keys[j + 1]);
            }
        }
    }
    std::string out;
    for (std::size_t i = 0; i < n; ++i) {
        if (i > 0) out.push_back('|');
        out += items[keys[i].idx];
    }
    return out;
}

// 拼接每条 6 字段检测记录的类别标签
std::string MachineVision::AiYoloObjectsToString(std::string_view objects) {
    auto items = split_by(objects, '|');
    if (items.empty()) return {};
    std::string out;
    for (const auto& it : items) {
        auto fields = split_by(it, ',');
        if (fields.size() != 6) return {};
        out += fields[0];
    }
    return out;
}

// AiFindPic* 回退到 FindPicSim 百分比匹配
std::int32_t MachineVision::AiFindPic(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                      std::string_view pic_name, double sim, std::int32_t dir,
                                      std::int32_t& x, std::int32_t& y) {
    int sim_pct = std::clamp(static_cast<int>(sim * 100.0 + 0.5), 1, 100);
    return FindPicSim(x1, y1, x2, y2, pic_name, "101010", sim_pct, dir, x, y);
}

std::string MachineVision::AiFindPicEx(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                       std::string_view pic_name, double sim, std::int32_t dir) {
    int sim_pct = std::clamp(static_cast<int>(sim * 100.0 + 0.5), 1, 100);
    return FindPicSimEx(x1, y1, x2, y2, pic_name, "101010", sim_pct, dir);
}

std::int32_t MachineVision::AiFindPicMem(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                         std::string_view pic_info, double sim, std::int32_t dir,
                                         std::int32_t& x, std::int32_t& y) {
    int sim_pct = std::clamp(static_cast<int>(sim * 100.0 + 0.5), 1, 100);
    return FindPicSimMem(x1, y1, x2, y2, pic_info, "101010", sim_pct, dir, x, y);
}

std::string MachineVision::AiFindPicMemEx(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                          std::string_view pic_info, double sim, std::int32_t dir) {
    int sim_pct = std::clamp(static_cast<int>(sim * 100.0 + 0.5), 1, 100);
    return FindPicSimMemEx(x1, y1, x2, y2, pic_info, "101010", sim_pct, dir);
}

std::int32_t MachineVision::AiEnableFindPicWindow(std::int32_t enable) {
    ai_findpic_window_ = (enable != 0);
    return 1;
}

// ==================== ModelVision 转发实现 ====================
ModelVision::ModelVision() : engine_(std::make_shared<MachineVision>()) {}

ModelVision::ModelVision(std::shared_ptr<MachineVision> eng)
    : engine_(eng ? std::move(eng) : std::make_shared<MachineVision>()) {}

MachineVision& ModelVision::engine() { return *engine_; }

const MachineVision& ModelVision::engine() const { return *engine_; }

std::int32_t ModelVision::LoadAi(std::string_view file) { return engine_->LoadAi(file); }

std::int32_t ModelVision::LoadAiMemory(std::int32_t addr, std::int32_t size) {
    return engine_->LoadAiMemory(addr, size);
}

std::int32_t ModelVision::AiYoloFreeModel(std::int32_t index) {
    return engine_->AiYoloFreeModel(index);
}

std::int32_t ModelVision::AiYoloSetVersion(std::string_view Ver) {
    return engine_->AiYoloSetVersion(Ver);
}

std::int32_t ModelVision::AiYoloSetModel(std::int32_t index, std::string_view file, std::string_view pwd) {
    return engine_->AiYoloSetModel(index, file, pwd);
}

std::int32_t ModelVision::AiYoloSetModelMemory(
    std::int32_t index, std::int32_t addr, std::int32_t size, std::string_view pwd) {
    return engine_->AiYoloSetModelMemory(index, addr, size, pwd);
}

std::int32_t ModelVision::AiYoloUseModel(std::int32_t index) {
    return engine_->AiYoloUseModel(index);
}

std::string ModelVision::AiYoloDetectObjects(
    std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, double prob, double iou) {
    return engine_->AiYoloDetectObjects(x1, y1, x2, y2, prob, iou);
}

std::int32_t ModelVision::AiYoloDetectObjectsToDataBmp(
    std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
    double prob, double iou, std::int32_t& data, std::int32_t& size, std::int32_t mode) {
    return engine_->AiYoloDetectObjectsToDataBmp(x1, y1, x2, y2, prob, iou, data, size, mode);
}

std::int32_t ModelVision::AiYoloDetectObjectsToFile(
    std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
    double prob, double iou, std::string_view file, std::int32_t mode) {
    return engine_->AiYoloDetectObjectsToFile(x1, y1, x2, y2, prob, iou, file, mode);
}

std::string ModelVision::AiYoloSortsObjects(std::string_view objects, std::int32_t height) {
    return engine_->AiYoloSortsObjects(objects, height);
}

std::string ModelVision::AiYoloObjectsToString(std::string_view objects) {
    return engine_->AiYoloObjectsToString(objects);
}

std::int32_t ModelVision::AiFindPic(
    std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
    std::string_view pic_name, double sim, std::int32_t dir, std::int32_t& x, std::int32_t& y) {
    return engine_->AiFindPic(x1, y1, x2, y2, pic_name, sim, dir, x, y);
}

std::string ModelVision::AiFindPicEx(
    std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
    std::string_view pic_name, double sim, std::int32_t dir) {
    return engine_->AiFindPicEx(x1, y1, x2, y2, pic_name, sim, dir);
}

std::int32_t ModelVision::AiFindPicMem(
    std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
    std::string_view pic_info, double sim, std::int32_t dir, std::int32_t& x, std::int32_t& y) {
    return engine_->AiFindPicMem(x1, y1, x2, y2, pic_info, sim, dir, x, y);
}

std::string ModelVision::AiFindPicMemEx(
    std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
    std::string_view pic_info, double sim, std::int32_t dir) {
    return engine_->AiFindPicMemEx(x1, y1, x2, y2, pic_info, sim, dir);
}

std::int32_t ModelVision::AiEnableFindPicWindow(std::int32_t enable) {
    return engine_->AiEnableFindPicWindow(enable);
}

std::int32_t ModelVision::SetPath(std::string_view path) { return engine_->SetPath(path); }

std::int32_t ModelVision::SetDisplayInput(std::string_view mode) {
    return engine_->SetDisplayInput(mode);
}

std::int32_t ModelVision::BindWindow(
    std::int32_t hwnd, std::string_view display, std::string_view mouse,
    std::string_view keypad, std::int32_t mode) {
    return engine_->BindWindow(hwnd, display, mouse, keypad, mode);
}

std::int32_t ModelVision::UnBindWindow() { return engine_->UnBindWindow(); }

} // namespace mv
