#pragma once

#include "tree_icons_data.h"
#include "tree_icons_phosphor_data.h"
#include <algui/algui.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace easycore_ide {

/// 内存 16x16 透明 RGBA PNG 图标生成器
struct MiniBmp {
    static constexpr int W = 16;
    static constexpr int H = 16;
    unsigned char rgba[W * H * 4]{};

    void px(int x, int y, alg_color c) {
        if (x < 0 || x >= W || y < 0 || y >= H) return;
        const int off = (y * W + x) * 4;
        rgba[off + 0] = c.r;
        rgba[off + 1] = c.g;
        rgba[off + 2] = c.b;
        rgba[off + 3] = c.a;
    }
    void hline(int x0, int x1, int y, alg_color c) {
        for (int x = x0; x <= x1; ++x) px(x, y, c);
    }
    void vline(int x, int y0, int y1, alg_color c) {
        for (int y = y0; y <= y1; ++y) px(x, y, c);
    }
    void rect(int x0, int y0, int x1, int y1, alg_color c) {
        hline(x0, x1, y0, c); hline(x0, x1, y1, c);
        vline(x0, y0, y1, c); vline(x1, y0, y1, c);
    }
    void fill(int x0, int y0, int x1, int y1, alg_color c) {
        for (int y = y0; y <= y1; ++y) hline(x0, x1, y, c);
    }
    void blend_px(int x, int y, alg_color c, float cov) {
        if (x < 0 || x >= W || y < 0 || y >= H || cov <= 0.0f) return;
        const float sa = (static_cast<float>(c.a) / 255.0f) * std::clamp(cov, 0.0f, 1.0f);
        if (sa <= 0.001f) return;
        const int off = (y * W + x) * 4;
        const float da = static_cast<float>(rgba[off + 3]) / 255.0f;
        const float oa = sa + da * (1.0f - sa);
        if (oa <= 0.0001f) return;
        const auto mix = [&](unsigned char sc, unsigned char dc) -> unsigned char {
            const float v = (static_cast<float>(sc) * sa + static_cast<float>(dc) * da * (1.0f - sa)) / oa;
            return static_cast<unsigned char>(std::clamp(static_cast<int>(std::lround(v)), 0, 255));
        };
        rgba[off + 0] = mix(c.r, rgba[off + 0]);
        rgba[off + 1] = mix(c.g, rgba[off + 1]);
        rgba[off + 2] = mix(c.b, rgba[off + 2]);
        rgba[off + 3] = static_cast<unsigned char>(std::clamp(static_cast<int>(std::lround(oa * 255.0f)), 0, 255));
    }
    template <class Pred>
    void fill_aa(Pred&& inside, alg_color c) {
        constexpr int kSub = 4;
        constexpr float kInv = 1.0f / static_cast<float>(kSub * kSub);
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                int hits = 0;
                for (int sy = 0; sy < kSub; ++sy) {
                    const float py = static_cast<float>(y) + (static_cast<float>(sy) + 0.5f) / static_cast<float>(kSub);
                    for (int sx = 0; sx < kSub; ++sx) {
                        const float px_ = static_cast<float>(x) + (static_cast<float>(sx) + 0.5f) / static_cast<float>(kSub);
                        if (inside(px_, py)) ++hits;
                    }
                }
                if (hits > 0) blend_px(x, y, c, static_cast<float>(hits) * kInv);
            }
        }
    }
    alg_image build(alg_engine engine) const {
        auto push_be32 = [](std::vector<unsigned char>& v, uint32_t x) {
            v.push_back(static_cast<unsigned char>((x >> 24) & 0xFFu));
            v.push_back(static_cast<unsigned char>((x >> 16) & 0xFFu));
            v.push_back(static_cast<unsigned char>((x >> 8) & 0xFFu));
            v.push_back(static_cast<unsigned char>(x & 0xFFu));
        };
        auto crc32 = [](const unsigned char* p, size_t n) -> uint32_t {
            uint32_t c = 0xFFFFFFFFu;
            for (size_t i = 0; i < n; ++i) {
                c ^= p[i];
                for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
            }
            return ~c;
        };
        auto chunk = [&](std::vector<unsigned char>& out, const char tag[4],
                         const unsigned char* data, size_t len) {
            push_be32(out, static_cast<uint32_t>(len));
            const size_t start = out.size();
            out.insert(out.end(), tag, tag + 4);
            if (len > 0) out.insert(out.end(), data, data + len);
            push_be32(out, crc32(out.data() + start, 4 + len));
        };

        std::vector<unsigned char> png;
        png.reserve(1200);
        static constexpr unsigned char kSig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
        png.insert(png.end(), kSig, kSig + 8);

        std::vector<unsigned char> ihdr;
        push_be32(ihdr, W); push_be32(ihdr, H);
        ihdr.insert(ihdr.end(), {8, 6, 0, 0, 0}); // 8-bit RGBA
        chunk(png, "IHDR", ihdr.data(), ihdr.size());

        std::vector<unsigned char> raw;
        raw.reserve(static_cast<size_t>(H) * (1u + static_cast<size_t>(W) * 4u));
        for (int y = 0; y < H; ++y) {
            raw.push_back(0); // filter = None
            raw.insert(raw.end(), rgba + y * W * 4, rgba + (y + 1) * W * 4);
        }
        uint32_t s1 = 1, s2 = 0;
        for (unsigned char b : raw) { s1 = (s1 + b) % 65521u; s2 = (s2 + s1) % 65521u; }
        const uint16_t len = static_cast<uint16_t>(raw.size());
        const uint16_t nlen = static_cast<uint16_t>(~len);
        std::vector<unsigned char> z;
        z.reserve(raw.size() + 11);
        z.insert(z.end(), {0x78, 0x01, 0x01,
                           static_cast<unsigned char>(len & 0xFFu), static_cast<unsigned char>(len >> 8),
                           static_cast<unsigned char>(nlen & 0xFFu), static_cast<unsigned char>(nlen >> 8)});
        z.insert(z.end(), raw.begin(), raw.end());
        push_be32(z, (s2 << 16) | s1);
        chunk(png, "IDAT", z.data(), z.size());
        chunk(png, "IEND", nullptr, 0);
        return alg_image_load_memory(engine, png.data(), png.size());
    }
};

enum class CompIcon : int32_t {
    Pointer = 0, EditBox, PictureBox, Shape, Canvas, GroupBox, Label, Button,
    CheckBox, Radio, ComboBox, ListBox, CheckList, HScroll, VScroll, Progress,
    Slider, Tab, Video, DatePicker, Calendar, DriveBox, DirBox, FileBox, ColorPicker,
    Folder, FolderOpen, CodeFile, FormFile, ConstTable, ReadyDot, EventBolt, RunPlay, BuildHammer,
    // 原创 EasyLens 16x16 暗/亮双套左侧树图标（程序树 + 支持库树 + 全部分类）
    ProgRoot, ProgAsmGroup, ProgAsm, ProgClass, ProgGlobal, ProgDataType, ProgDll,
    ProgFormGroup, ProgForm, ProgConst, ProgResGroup, ProgResPic, ProgResSnd,
    ProgModGroup, ProgModItem,
    LibRoot, LibCmdCat, LibDbCat, LibCmd, LibTypeGroup, LibTypeItem,
    LibMethod, LibProp, LibField, LibEvent, LibConstGroup, LibConstItem,
    LibCatFlow, LibCatLogic, LibCatBit, LibCatVar, LibCatArray, LibCatEnv,
    LibCatPinyin, LibCatText, LibCatBytes, LibCatConvert, LibCatTime, LibCatDisk,
    LibCatFile, LibCatSystem, LibCatMedia, LibCatDebug, LibCatNet, LibCatOther,
    Count
};

inline alg_image make_component_icon(alg_engine engine,
                                     CompIcon kind,
                                     bool light = false,
                                     bool phosphor_tree = false) {
    // 加载原创 EasyLens 16x16 彩色图标（默认）或可选 Phosphor 32x32 单色线框图标
    auto load_emb = [&](const unsigned char* dk, size_t dsz,
                        const unsigned char* lt, size_t lsz) -> alg_image {
        return alg_image_load_memory(engine, light ? lt : dk, light ? lsz : dsz);
    };
#define EASY_LOAD_TREE_ICON(Name) \
    return load_emb(tree_icons::k##Name##Dark, sizeof(tree_icons::k##Name##Dark), \
                    tree_icons::k##Name##Light, sizeof(tree_icons::k##Name##Light))
#define EASY_LOAD_PROG_ICON(ClassicName, PhName) \
    if (phosphor_tree) { \
        return load_emb(tree_icons_ph::k##PhName##Dark, sizeof(tree_icons_ph::k##PhName##Dark), \
                        tree_icons_ph::k##PhName##Light, sizeof(tree_icons_ph::k##PhName##Light)); \
    } \
    EASY_LOAD_TREE_ICON(ClassicName)
    switch (kind) {
        // 程序树与页签图标：默认彩色经典图标，可在系统配置中切换为 Phosphor 单色线框
        case CompIcon::Folder:        EASY_LOAD_PROG_ICON(ProgFolder,     Folder);
        case CompIcon::FolderOpen:    EASY_LOAD_PROG_ICON(ProgFolderOpen, FolderOpen);
        case CompIcon::CodeFile:      EASY_LOAD_PROG_ICON(ProgAsm,        ProgAsm);
        case CompIcon::FormFile:      EASY_LOAD_PROG_ICON(ProgForm,       ProgForm);
        case CompIcon::ConstTable:    EASY_LOAD_PROG_ICON(ProgConst,      ProgConst);
        case CompIcon::ProgRoot:      EASY_LOAD_PROG_ICON(ProgRoot,       ProgRoot);
        case CompIcon::ProgAsmGroup:  EASY_LOAD_PROG_ICON(ProgAsmGroup,   ProgAsmGroup);
        case CompIcon::ProgAsm:       EASY_LOAD_PROG_ICON(ProgAsm,        ProgAsm);
        case CompIcon::ProgClass:     EASY_LOAD_PROG_ICON(ProgClass,      ProgClass);
        case CompIcon::ProgGlobal:    EASY_LOAD_PROG_ICON(ProgGlobal,     ProgGlobal);
        case CompIcon::ProgDataType:  EASY_LOAD_PROG_ICON(ProgDataType,   ProgDataType);
        case CompIcon::ProgDll:       EASY_LOAD_PROG_ICON(ProgDll,        ProgDll);
        case CompIcon::ProgFormGroup: EASY_LOAD_PROG_ICON(ProgFormGroup,  ProgFormGroup);
        case CompIcon::ProgForm:      EASY_LOAD_PROG_ICON(ProgForm,       ProgForm);
        case CompIcon::ProgConst:     EASY_LOAD_PROG_ICON(ProgConst,      ProgConst);
        case CompIcon::ProgResGroup:  EASY_LOAD_PROG_ICON(ProgResGroup,   ProgRes);
        case CompIcon::ProgResPic:    EASY_LOAD_PROG_ICON(ProgResPic,     ProgRes);
        case CompIcon::ProgResSnd:    EASY_LOAD_PROG_ICON(ProgResSnd,     ProgRes);
        case CompIcon::ProgModGroup:  EASY_LOAD_PROG_ICON(ProgModGroup,   ProgModGroup);
        case CompIcon::ProgModItem:   EASY_LOAD_PROG_ICON(ProgModItem,    ProgModItem);
        case CompIcon::EventBolt:     EASY_LOAD_TREE_ICON(LibEvent);
        case CompIcon::LibRoot:       EASY_LOAD_TREE_ICON(LibRoot);
        case CompIcon::LibCmdCat:     EASY_LOAD_TREE_ICON(LibCmdCat);
        case CompIcon::LibDbCat:      EASY_LOAD_TREE_ICON(LibDbCat);
        case CompIcon::LibCmd:        EASY_LOAD_TREE_ICON(LibCmd);
        case CompIcon::LibTypeGroup:  EASY_LOAD_TREE_ICON(LibTypeGroup);
        case CompIcon::LibTypeItem:   EASY_LOAD_TREE_ICON(LibTypeItem);
        case CompIcon::LibMethod:     EASY_LOAD_TREE_ICON(LibMethod);
        case CompIcon::LibProp:       EASY_LOAD_TREE_ICON(LibProp);
        case CompIcon::LibField:      EASY_LOAD_TREE_ICON(LibField);
        case CompIcon::LibEvent:      EASY_LOAD_TREE_ICON(LibEvent);
        case CompIcon::LibConstGroup: EASY_LOAD_TREE_ICON(LibConstGroup);
        case CompIcon::LibConstItem:  EASY_LOAD_TREE_ICON(LibConstItem);
        case CompIcon::LibCatFlow:    EASY_LOAD_TREE_ICON(LibCatFlow);
        case CompIcon::LibCatLogic:   EASY_LOAD_TREE_ICON(LibCatLogic);
        case CompIcon::LibCatBit:     EASY_LOAD_TREE_ICON(LibCatBit);
        case CompIcon::LibCatVar:     EASY_LOAD_TREE_ICON(LibCatVar);
        case CompIcon::LibCatArray:   EASY_LOAD_TREE_ICON(LibCatArray);
        case CompIcon::LibCatEnv:     EASY_LOAD_TREE_ICON(LibCatEnv);
        case CompIcon::LibCatPinyin:  EASY_LOAD_TREE_ICON(LibCatPinyin);
        case CompIcon::LibCatText:    EASY_LOAD_TREE_ICON(LibCatText);
        case CompIcon::LibCatBytes:   EASY_LOAD_TREE_ICON(LibCatBytes);
        case CompIcon::LibCatConvert: EASY_LOAD_TREE_ICON(LibCatConvert);
        case CompIcon::LibCatTime:    EASY_LOAD_TREE_ICON(LibCatTime);
        case CompIcon::LibCatDisk:    EASY_LOAD_TREE_ICON(LibCatDisk);
        case CompIcon::LibCatFile:    EASY_LOAD_TREE_ICON(LibCatFile);
        case CompIcon::LibCatSystem:  EASY_LOAD_TREE_ICON(LibCatSystem);
        case CompIcon::LibCatMedia:   EASY_LOAD_TREE_ICON(LibCatMedia);
        case CompIcon::LibCatDebug:   EASY_LOAD_TREE_ICON(LibCatDebug);
        case CompIcon::LibCatNet:     EASY_LOAD_TREE_ICON(LibCatNet);
        case CompIcon::LibCatOther:   EASY_LOAD_TREE_ICON(LibCatOther);
        default: break;
    }
#undef EASY_LOAD_TREE_ICON
#undef EASY_LOAD_PROG_ICON

    MiniBmp b;
    // VS / iDraw 风格中性白灰线框 + 克制语义色点缀（暗色/亮色双适配，16x16 1:1 锐利像素）
    const alg_color kPri    = light ? alg_color{62, 66, 76, 255}    : alg_color{204, 208, 218, 255};
    const alg_color kHi     = light ? alg_color{28, 30, 38, 255}    : alg_color{242, 244, 248, 255};
    const alg_color kDim    = light ? alg_color{234, 236, 242, 255} : alg_color{54, 56, 64, 255};
    const alg_color kGold   = light ? alg_color{196, 138, 38, 255}  : alg_color{224, 184, 108, 255};
    const alg_color kBlue   = light ? alg_color{18, 114, 206, 255}  : alg_color{104, 178, 248, 255};
    const alg_color kGreen  = light ? alg_color{28, 146, 68, 255}   : alg_color{110, 210, 128, 255};
    const alg_color kOrange = light ? alg_color{208, 104, 34, 255}  : alg_color{234, 142, 74, 255};
    const alg_color kTeal   = light ? alg_color{22, 146, 116, 255}  : alg_color{92, 204, 174, 255};
    const alg_color kCut    = light ? alg_color{245, 245, 248, 255} : alg_color{34, 34, 36, 255};

    switch (kind) {
        case CompIcon::Pointer:
            for (int y = 2; y <= 11; ++y) b.hline(5, 5 + (y - 2) / 2 + 1, y, kHi);
            b.vline(4, 2, 12, kPri);
            b.px(8, 11, kHi); b.px(9, 12, kHi); b.px(9, 13, kPri);
            break;
        case CompIcon::EditBox:
            b.fill(1, 3, 14, 12, kDim); b.rect(1, 3, 14, 12, kPri);
            b.vline(11, 5, 10, kBlue); b.hline(10, 12, 5, kBlue); b.hline(10, 12, 10, kBlue);
            b.vline(4, 6, 10, kHi); b.vline(7, 6, 10, kHi); b.hline(4, 7, 5, kHi); b.hline(4, 7, 8, kHi);
            break;
        case CompIcon::PictureBox:
            b.fill(2, 3, 13, 12, kDim); b.rect(1, 2, 14, 13, kPri);
            b.fill(4, 4, 5, 5, kGold);
            for (int i = 0; i < 4; ++i) b.hline(3 + i, 9 - i, 11 - i, kTeal);
            b.px(5, 8, kHi); b.px(6, 7, kHi); b.px(7, 8, kHi); b.px(10, 9, kHi); b.px(11, 8, kHi); b.px(12, 9, kHi);
            break;
        case CompIcon::Shape:
            b.fill(2, 2, 9, 9, kDim); b.rect(2, 2, 9, 9, kPri);
            b.rect(7, 7, 13, 13, kBlue);
            break;
        case CompIcon::Canvas:
            b.fill(2, 2, 13, 13, kDim); b.rect(2, 2, 13, 13, kPri);
            for (int i = 0; i < 6; ++i) { b.px(5 + i, 11 - i, kBlue); b.px(6 + i, 11 - i, kHi); }
            break;
        case CompIcon::GroupBox:
            b.rect(2, 4, 13, 13, kPri);
            b.fill(4, 2, 9, 5, kCut);
            b.hline(4, 8, 4, kHi);
            break;
        case CompIcon::Label:
            // 清晰大写的无衬线 A（贴近 iDraw TreeControl 标签风格）
            b.hline(7, 8, 2, kHi);
            b.px(6, 3, kHi); b.px(9, 3, kHi);
            b.px(6, 4, kHi); b.px(9, 4, kHi);
            b.px(5, 5, kHi); b.px(10, 5, kHi);
            b.px(5, 6, kHi); b.px(10, 6, kHi);
            b.px(4, 7, kHi); b.px(11, 7, kHi);
            b.hline(4, 11, 8, kHi);
            b.px(4, 9, kHi); b.px(11, 9, kHi);
            b.px(3, 10, kHi); b.px(12, 10, kHi);
            b.px(3, 11, kHi); b.px(12, 11, kHi);
            b.hline(2, 5, 12, kPri); b.hline(10, 13, 12, kPri);
            break;
        case CompIcon::Button:
            b.fill(1, 4, 14, 11, kDim); b.rect(1, 4, 14, 11, kPri);
            b.hline(4, 11, 7, kHi); b.hline(5, 10, 8, kPri);
            break;
        case CompIcon::CheckBox:
            b.fill(3, 3, 12, 12, kDim); b.rect(2, 2, 13, 13, kPri);
            b.px(4, 8, kGreen); b.px(5, 9, kGreen); b.px(6, 10, kGreen);
            b.px(7, 9, kGreen); b.px(8, 8, kGreen); b.px(9, 7, kGreen); b.px(10, 6, kGreen); b.px(11, 5, kGreen);
            b.px(5, 8, kGreen); b.px(6, 9, kGreen); b.px(7, 8, kGreen); b.px(8, 7, kGreen); b.px(9, 6, kGreen);
            break;
        case CompIcon::Radio:
            b.rect(4, 3, 11, 12, kPri); b.rect(3, 4, 12, 11, kPri);
            b.fill(6, 6, 9, 9, kHi);
            break;
        case CompIcon::ComboBox:
            b.fill(2, 3, 13, 6, kDim); b.rect(1, 2, 14, 7, kPri); b.fill(10, 3, 13, 6, kBlue);
            b.px(11, 4, kHi); b.px(12, 4, kHi); b.px(11, 5, kHi);
            b.rect(1, 8, 14, 13, kPri); b.hline(3, 11, 10, kHi); b.hline(3, 9, 12, kPri);
            break;
        case CompIcon::ListBox:
            b.fill(2, 2, 13, 13, kDim); b.rect(2, 2, 13, 13, kPri);
            b.hline(4, 11, 5, kHi); b.hline(4, 11, 8, kPri); b.hline(4, 9, 11, kPri);
            break;
        case CompIcon::CheckList:
            b.fill(2, 2, 13, 13, kDim); b.rect(2, 2, 13, 13, kPri);
            b.rect(4, 4, 6, 6, kGreen); b.hline(8, 11, 5, kHi);
            b.rect(4, 9, 6, 11, kGreen); b.hline(8, 11, 10, kPri);
            break;
        case CompIcon::HScroll:
            b.fill(2, 6, 13, 9, kDim); b.rect(1, 5, 14, 10, kPri); b.fill(5, 6, 10, 9, kHi);
            b.px(3, 7, kHi); b.px(12, 7, kHi);
            break;
        case CompIcon::VScroll:
            b.fill(6, 2, 9, 13, kDim); b.rect(5, 1, 10, 14, kPri); b.fill(6, 5, 9, 10, kHi);
            b.px(7, 3, kHi); b.px(7, 12, kHi);
            break;
        case CompIcon::Progress:
            b.fill(2, 6, 13, 9, kDim); b.rect(1, 5, 14, 10, kPri);
            b.fill(3, 7, 5, 8, kBlue); b.fill(7, 7, 9, 8, kBlue);
            break;
        case CompIcon::Slider:
            b.hline(1, 14, 8, kPri);
            b.fill(6, 4, 9, 11, kBlue); b.rect(6, 4, 9, 11, kHi);
            break;
        case CompIcon::Tab:
            b.fill(2, 3, 7, 5, kBlue); b.rect(2, 3, 7, 6, kBlue);
            b.rect(7, 4, 12, 6, kPri);
            b.fill(2, 6, 13, 13, kDim); b.rect(2, 6, 13, 13, kPri);
            break;
        case CompIcon::Video:
            b.fill(2, 4, 13, 11, kDim); b.rect(1, 3, 14, 12, kPri);
            b.vline(6, 5, 10, kGreen); b.vline(7, 6, 9, kGreen); b.vline(8, 7, 8, kGreen);
            break;
        case CompIcon::DatePicker:
        case CompIcon::Calendar:
            b.fill(2, 6, 13, 12, kDim); b.rect(2, 3, 13, 13, kPri); b.fill(2, 3, 13, 5, kBlue);
            for (int y : {8, 11}) for (int x : {4, 7, 10}) b.px(x, y, kHi);
            b.fill(9, 10, 11, 11, kOrange);
            break;
        case CompIcon::DriveBox:
            b.fill(3, 5, 12, 10, kDim); b.rect(2, 4, 13, 11, kPri); b.hline(4, 11, 8, kPri); b.fill(10, 9, 11, 9, kGreen);
            break;
        case CompIcon::DirBox:
            b.fill(2, 3, 7, 5, kGold); b.rect(2, 5, 13, 12, kGold);
            b.fill(3, 6, 12, 11, light ? alg_color{246, 224, 168, 255} : alg_color{154, 124, 70, 255});
            break;
        case CompIcon::FileBox:
            b.fill(3, 2, 12, 13, kDim); b.rect(3, 2, 12, 13, kPri); b.hline(5, 10, 6, kHi); b.hline(5, 10, 9, kPri);
            break;
        case CompIcon::ColorPicker:
            b.fill(2, 2, 7, 7, {235, 92, 122, 255});
            b.fill(8, 2, 13, 7, {104, 198, 142, 255});
            b.fill(2, 8, 7, 13, {96, 152, 242, 255});
            b.fill(8, 8, 13, 13, {242, 198, 92, 255});
            break;
        case CompIcon::Folder:
            b.fill(2, 3, 7, 5, kGold); b.rect(2, 5, 13, 12, kGold);
            b.fill(3, 6, 12, 11, light ? alg_color{246, 224, 168, 255} : alg_color{166, 134, 78, 255});
            break;
        case CompIcon::CodeFile:
            b.fill(2, 2, 13, 13, kDim); b.rect(2, 2, 13, 13, kPri);
            b.hline(4, 10, 5, kBlue); b.hline(4, 11, 8, kHi); b.hline(4, 8, 11, kBlue);
            break;
        case CompIcon::FormFile:
            b.fill(2, 5, 13, 12, kDim); b.rect(1, 2, 14, 13, kPri); b.fill(2, 3, 13, 5, kOrange);
            b.fill(4, 8, 9, 10, kBlue);
            break;
        case CompIcon::ConstTable:
            b.fill(2, 2, 13, 13, kDim); b.rect(2, 2, 13, 13, kTeal);
            b.hline(2, 13, 6, kTeal); b.vline(7, 2, 13, kTeal);
            break;
        case CompIcon::ReadyDot:
            b.fill(4, 4, 11, 11, kTeal);
            b.px(4, 4, {0,0,0,0}); b.px(11, 4, {0,0,0,0});
            b.px(4, 11, {0,0,0,0}); b.px(11, 11, {0,0,0,0});
            break;
        case CompIcon::EventBolt:
            b.hline(7, 11, 2, kGold); b.hline(6, 10, 3, kGold); b.hline(5, 9, 4, kGold);
            b.hline(4, 8, 5, kGold); b.hline(4, 12, 6, kGold); b.hline(4, 12, 7, kGold);
            b.hline(7, 11, 8, kGold); b.hline(6, 10, 9, kGold); b.hline(5, 9, 10, kGold);
            b.hline(4, 8, 11, kGold); b.hline(4, 7, 12, kGold); b.hline(4, 6, 13, kGold);
            break;
        case CompIcon::RunPlay: {
            // Visual Studio 2026 风格抗锯齿柔绿实心运行三角（4x4 超采样）
            const alg_color kRunGreen = light ? alg_color{22, 134, 64, 255} : alg_color{115, 210, 131, 255};
            auto in_tri = [](float x, float y) -> bool {
                constexpr float x0 = 4.0f, y0 = 2.4f;
                constexpr float x1 = 4.0f, y1 = 13.6f;
                constexpr float x2 = 13.4f, y2 = 8.0f;
                auto cross = [](float ax, float ay, float bx, float by, float cx, float cy) {
                    return (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
                };
                const float c1 = cross(x0, y0, x1, y1, x, y);
                const float c2 = cross(x1, y1, x2, y2, x, y);
                const float c3 = cross(x2, y2, x0, y0, x, y);
                return (c1 <= 0.0f && c2 <= 0.0f && c3 <= 0.0f) ||
                       (c1 >= 0.0f && c2 >= 0.0f && c3 >= 0.0f);
            };
            b.fill_aa(in_tri, kRunGreen);
            break;
        }
        case CompIcon::BuildHammer: {
            // 极简 VS 风格斜向编译锤图标（抗锯齿中性银锤头 + 克制紫手柄，暗/亮色双适配）
            const alg_color kHead   = light ? alg_color{62, 62, 74, 255}   : alg_color{218, 218, 226, 255};
            const alg_color kHandle = light ? alg_color{86, 73, 176, 255}  : alg_color{154, 142, 240, 255};
            // 斜 45° 手柄（从左下 (3.1, 12.9) 到锤头连接处 (9.4, 6.6)）
            auto in_handle = [](float x, float y) -> bool {
                // 旋转到沿对角线坐标系：u 沿手柄轴向，v 垂直手柄宽度
                const float dx = x - 3.0f;
                const float dy = 13.0f - y;
                const float u = (dx + dy) * 0.70710678f;
                const float v = std::fabs(dx - dy) * 0.70710678f;
                return u >= 0.0f && u <= 9.2f && v <= 1.25f;
            };
            // 斜 45° 锤头（垂直手柄方向，位于右上角，带微收尖爪）
            auto in_head = [](float x, float y) -> bool {
                const float dx = x - 10.2f;
                const float dy = y - 5.8f;
                const float along = (dx + dy) * 0.70710678f;   // 沿锤头长度方向（右下-左上）
                const float thick = (dx - dy) * 0.70710678f;   // 沿锤头厚度方向（右上-左下）
                return along >= -4.1f && along <= 3.7f && thick >= -1.65f && thick <= 1.75f;
            };
            b.fill_aa(in_handle, kHandle);
            b.fill_aa(in_head, kHead);
            break;
        }
        default: break;
    }
    return b.build(engine);
}

} // namespace easycore_ide
