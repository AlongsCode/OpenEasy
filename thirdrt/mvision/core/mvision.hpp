#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

// 取消与方法名冲突的 Win32 宏
#ifdef FindWindow
#undef FindWindow
#endif
#ifdef FindWindowEx
#undef FindWindowEx
#endif
#ifdef SetWindowText
#undef SetWindowText
#endif
#ifdef CopyFile
#undef CopyFile
#endif
#ifdef DeleteFile
#undef DeleteFile
#endif
#ifdef MoveFile
#undef MoveFile
#endif
#ifdef GetCommandLine
#undef GetCommandLine
#endif

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace mv {

// 32 位自顶向下 BGRA 像素缓冲（clear_alpha 后小端 u32 为 0x00RRGGBB）
struct ImageBGRA {
    int width = 0;
    int height = 0;
    int stride = 0;
    std::vector<std::uint8_t> data;

    bool empty() const noexcept { return width <= 0 || height <= 0 || data.empty(); }
    const std::uint32_t* row(int y) const noexcept {
        return reinterpret_cast<const std::uint32_t*>(data.data() + static_cast<std::size_t>(y) * stride);
    }
    std::uint32_t* row(int y) noexcept {
        return reinterpret_cast<std::uint32_t*>(data.data() + static_cast<std::size_t>(y) * stride);
    }
    void clear_alpha() noexcept;
    void to_gray_inplace() noexcept; // (85*(R+G+B))>>8
};

struct ColorItem {
    std::uint8_t r = 0, g = 0, b = 0;
    int dr = 0, dg = 0, db = 0;
    bool negate = false;
};

struct MultiColorOffset {
    int dx = 0;
    int dy = 0;
    std::vector<ColorItem> colors;
};

struct ShapeOffset {
    int dx = 0;
    int dy = 0;
    bool same = true;
};

struct DictGlyph {
    std::uint8_t cols = 0;
    std::uint8_t trimmed_h = 0;
    std::uint8_t left_extra = 0;
    std::uint8_t right_extra = 0;
    std::uint16_t total_fg = 0;
    std::uint16_t slice_fg = 0;
    std::uint8_t total_h = 0;
    std::uint8_t col_sum[3] = {};
    std::string word;
    std::string raw_line;
    std::vector<std::uint8_t> bits;
    std::vector<std::uint16_t> col_masks;
};

struct DictBank {
    std::vector<DictGlyph> glyphs;
    bool has3 = false;
    bool has2 = false;
    bool has1 = false;
    std::vector<std::vector<int>> idx3; // 12*12*12 = 1728
    std::vector<std::vector<int>> idx2; // 12*12 = 144
    std::vector<std::vector<int>> idx1; // 12

    void rebuild_index();
    void clear();
};

struct OcrHit {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    std::string word;
};

struct FoobarTextLine {
    std::string text;
    COLORREF color = RGB(0, 0, 0);
};

struct FoobarWindow {
    HWND hwnd = nullptr;
    int width = 0;
    int height = 0;
    HDC mem_dc = nullptr;
    HBITMAP bmp = nullptr;
    HFONT font = nullptr;
    bool locked = false;
    RECT text_rect{0, 0, 0, 0};
    int text_line_gap = 3;
    int text_print_dir = 0; // 0 = top-to-bottom, 1 = bottom-to-top
    std::vector<FoobarTextLine> text_lines;
    std::wstring save_file;
    bool save_enabled = false;
    std::string save_header;

    ~FoobarWindow() {
        if (font) DeleteObject(font);
        if (bmp) DeleteObject(bmp);
        if (mem_dc) DeleteDC(mem_dc);
        if (hwnd && IsWindow(hwnd)) DestroyWindow(hwnd);
    }
};

struct ExcludeRect {
    int x1 = 0, y1 = 0, x2 = 0, y2 = 0;
};

struct YoloModelSlot {
    bool loaded = false;
    std::string version = "v5-7.0";
    std::string file_path;
    std::vector<std::uint8_t> raw_bytes;
    std::vector<std::string> class_names;
};

enum class DisplayMode {
    Normal = 0,
    Gdi    = 1,
    Gdi2   = 2,
    DxSafe = 3, // PrintWindow(PW_RENDERFULLCONTENT) 非注入抓取
};

enum class InputMode {
    Normal  = 0, // 前台 SendInput
    Windows = 1, // 后台 PostMessage / SendMessage
};

std::wstring str_to_wide(std::string_view s);
std::string  wide_to_utf8(std::wstring_view w);
std::string  wide_to_gbk(std::wstring_view w);
std::string  gbk_to_utf8(std::string_view s);
std::string  utf8_to_gbk(std::string_view s);
bool         is_valid_utf8(std::string_view s);

void rgb_to_hsv_mv(int r, int g, int b, int& h, int& s, int& v) noexcept;
int  rgb_to_gray_pic(int r, int g, int b) noexcept; // (85*(r+g+b))>>8
int  rgb_to_gray_ocr(int r, int g, int b) noexcept; // (r+g+b)/3

// ROOM XOR 加密资源格式
bool is_encrypted_res(const std::uint8_t* data, std::size_t size) noexcept;
bool decrypt_res(std::vector<std::uint8_t>& buf, std::string_view pwd, std::size_t& out_offset, std::size_t& out_len);
bool encrypt_res(const std::uint8_t* data, std::size_t size, std::string_view pwd, std::vector<std::uint8_t>& out);

bool load_bmp_from_memory(const std::uint8_t* data, std::size_t size, ImageBGRA& out);
bool encode_bmp_24(const ImageBGRA& img, std::vector<std::uint8_t>& out_bmp);
bool save_bmp_24(const std::wstring& path, const ImageBGRA& img);
bool save_image_gdiplus(const std::wstring& path, const ImageBGRA& img, const wchar_t* mime, int jpg_quality = 80);

class MachineVision {
public:
    MachineVision();
    ~MachineVision();
    MachineVision(const MachineVision&) = delete;
    MachineVision& operator=(const MachineVision&) = delete;

    // ==================== 1. Meta & Configuration ====================
    std::string  Ver();
    std::int32_t GetID();
    std::int32_t GetDmCount();
    std::int32_t SetPath(std::string_view path);
    std::string  GetPath();
    std::string  GetBasePath();
    std::int32_t SetShowErrorMsg(std::int32_t show);
    std::int32_t GetLastError();
    std::int32_t SetDisplayInput(std::string_view mode);
    std::int32_t GetScreenWidth();
    std::int32_t GetScreenHeight();
    std::int32_t GetScreenDepth();
    std::int32_t SetScreen(std::int32_t width, std::int32_t height, std::int32_t depth);
    std::int32_t SetAero(std::int32_t en);
    std::int32_t GetDPI();
    std::string  GetDisplayInfo();
    std::int32_t GetFps();
    std::int32_t SetDisplayDelay(std::int32_t t);
    std::int32_t SetDisplayRefreshDelay(std::int32_t t);
    std::int32_t LockDisplay(std::int32_t lock);
    std::int32_t EnableDisplayDebug(std::int32_t enable_debug);
    std::int32_t EnableGetColorByCapture(std::int32_t en);
    std::int32_t SetExcludeRegion(std::int32_t type, std::string_view info);
    std::int32_t SetParam64ToPointer();
    std::int32_t ReleaseRef();
    std::int32_t Log(std::string_view info);

    // ==================== 2. Capture ====================
    bool         CaptureRegion(int x1, int y1, int x2, int y2, ImageBGRA& out, int& ox, int& oy);
    std::int32_t Capture(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view file);
    std::int32_t CapturePng(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view file);
    std::int32_t CaptureJpg(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view file, std::int32_t quality);
    std::int32_t CaptureGif(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view file, std::int32_t delay, std::int32_t time);
    std::int32_t CapturePre(std::string_view file);
    std::int32_t GetScreenData(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2);
    std::int32_t FreeScreenData(std::int32_t handle);
    std::int32_t GetScreenDataBmp(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::int32_t& data, std::int32_t& size);
    std::int32_t IsDisplayDead(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::int32_t t);
    std::int32_t ImageToBmp(std::string_view pic_name, std::string_view bmp_name);

    // ==================== 3. Color & Shape ====================
    std::string  GetColor(std::int32_t x, std::int32_t y);
    std::string  GetColorBGR(std::int32_t x, std::int32_t y);
    std::string  GetColorHSV(std::int32_t x, std::int32_t y);
    std::int32_t CmpColor(std::int32_t x, std::int32_t y, std::string_view color, double sim);
    std::int32_t FindColor(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view color, double sim, std::int32_t dir, std::int32_t& x, std::int32_t& y);
    std::string  FindColorE(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view color, double sim, std::int32_t dir);
    std::string  FindColorEx(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view color, double sim, std::int32_t dir);
    std::int32_t FindColorBlock(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view color, double sim, std::int32_t count, std::int32_t width, std::int32_t height, std::int32_t& x, std::int32_t& y);
    std::string  FindColorBlockEx(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view color, double sim, std::int32_t count, std::int32_t width, std::int32_t height);
    std::int32_t GetColorNum(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view color, double sim);
    std::string  GetAveRGB(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2);
    std::string  GetAveHSV(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2);
    std::int32_t FindMultiColor(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view first_color, std::string_view offset_color, double sim, std::int32_t dir, std::int32_t& x, std::int32_t& y);
    std::string  FindMultiColorE(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view first_color, std::string_view offset_color, double sim, std::int32_t dir);
    std::string  FindMultiColorEx(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view first_color, std::string_view offset_color, double sim, std::int32_t dir);
    std::int32_t FindMulColor(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view color, double sim);
    std::int32_t FindShape(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view offset_color, double sim, std::int32_t dir, std::int32_t& x, std::int32_t& y);
    std::string  FindShapeE(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view offset_color, double sim, std::int32_t dir);
    std::string  FindShapeEx(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view offset_color, double sim, std::int32_t dir);
    std::string  RGB2BGR(std::string_view rgb_color);
    std::string  BGR2RGB(std::string_view bgr_color);

    // ==================== 4. Picture Search ====================
    std::int32_t FindPic(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view pic_name, std::string_view delta_color, double sim, std::int32_t dir, std::int32_t& x, std::int32_t& y);
    std::string  FindPicE(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view pic_name, std::string_view delta_color, double sim, std::int32_t dir);
    std::string  FindPicEx(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view pic_name, std::string_view delta_color, double sim, std::int32_t dir);
    std::string  FindPicS(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view pic_name, std::string_view delta_color, double sim, std::int32_t dir, std::int32_t& x, std::int32_t& y);
    std::string  FindPicExS(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view pic_name, std::string_view delta_color, double sim, std::int32_t dir);
    std::int32_t FindPicMem(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view pic_info, std::string_view delta_color, double sim, std::int32_t dir, std::int32_t& x, std::int32_t& y);
    std::string  FindPicMemE(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view pic_info, std::string_view delta_color, double sim, std::int32_t dir);
    std::string  FindPicMemEx(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view pic_info, std::string_view delta_color, double sim, std::int32_t dir);
    std::int32_t FindPicSim(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view pic_name, std::string_view delta_color, std::int32_t sim, std::int32_t dir, std::int32_t& x, std::int32_t& y);
    std::string  FindPicSimE(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view pic_name, std::string_view delta_color, std::int32_t sim, std::int32_t dir);
    std::string  FindPicSimEx(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view pic_name, std::string_view delta_color, std::int32_t sim, std::int32_t dir);
    std::int32_t FindPicSimMem(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view pic_info, std::string_view delta_color, std::int32_t sim, std::int32_t dir, std::int32_t& x, std::int32_t& y);
    std::string  FindPicSimMemE(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view pic_info, std::string_view delta_color, std::int32_t sim, std::int32_t dir);
    std::string  FindPicSimMemEx(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view pic_info, std::string_view delta_color, std::int32_t sim, std::int32_t dir);
    std::int32_t LoadPic(std::string_view pic_name);
    std::int32_t LoadPicByte(std::int32_t addr, std::int32_t size, std::string_view name);
    std::int32_t FreePic(std::string_view pic_name);
    std::string  GetPicSize(std::string_view pic_name);
    std::string  MatchPicName(std::string_view pic_name);
    std::string  AppendPicAddr(std::string_view pic_info, std::int32_t addr, std::int32_t size);
    std::int32_t SetPicPwd(std::string_view pwd);
    std::int32_t EnablePicCache(std::int32_t en);
    std::int32_t EnableFindPicMultithread(std::int32_t en);
    std::int32_t SetFindPicMultithreadCount(std::int32_t count);
    std::int32_t SetFindPicMultithreadLimit(std::int32_t limit);

    // ==================== 5. Dict & OCR ====================
    std::int32_t SetDict(std::int32_t index, std::string_view dict_name);
    std::int32_t SetDictMem(std::int32_t index, std::int32_t addr, std::int32_t size);
    std::int32_t SetDictPwd(std::string_view pwd);
    std::int32_t SetExportDict(std::int32_t index, std::string_view dict_name);
    std::int32_t UseDict(std::int32_t index);
    std::int32_t GetNowDict();
    std::int32_t ClearDict(std::int32_t index);
    std::int32_t AddDict(std::int32_t index, std::string_view dict_info);
    std::int32_t SaveDict(std::int32_t index, std::string_view file);
    std::int32_t GetDictCount(std::int32_t index);
    std::string  GetDict(std::int32_t index, std::int32_t font_index);
    std::string  GetDictInfo(std::string_view str, std::string_view font_name, std::int32_t font_size, std::int32_t flag);
    std::string  FetchWord(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view color, std::string_view word);
    std::string  Ocr(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view color, double sim);
    std::string  OcrEx(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view color, double sim);
    std::string  OcrExOne(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view color, double sim);
    std::string  OcrInFile(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view pic_name, std::string_view color, double sim);
    std::int32_t FindStr(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view str, std::string_view color, double sim, std::int32_t& x, std::int32_t& y);
    std::string  FindStrE(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view str, std::string_view color, double sim);
    std::string  FindStrEx(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view str, std::string_view color, double sim);
    std::string  FindStrS(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view str, std::string_view color, double sim, std::int32_t& x, std::int32_t& y);
    std::string  FindStrExS(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view str, std::string_view color, double sim);
    std::int32_t FindStrFast(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view str, std::string_view color, double sim, std::int32_t& x, std::int32_t& y);
    std::string  FindStrFastE(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view str, std::string_view color, double sim);
    std::string  FindStrFastEx(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view str, std::string_view color, double sim);
    std::string  FindStrFastS(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view str, std::string_view color, double sim, std::int32_t& x, std::int32_t& y);
    std::string  FindStrFastExS(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view str, std::string_view color, double sim);
    std::int32_t FindStrWithFont(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view str, std::string_view color, double sim, std::string_view font_name, std::int32_t font_size, std::int32_t flag, std::int32_t& x, std::int32_t& y);
    std::string  FindStrWithFontE(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view str, std::string_view color, double sim, std::string_view font_name, std::int32_t font_size, std::int32_t flag);
    std::string  FindStrWithFontEx(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view str, std::string_view color, double sim, std::string_view font_name, std::int32_t font_size, std::int32_t flag);
    std::string  GetWords(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view color, double sim);
    std::string  GetWordsNoDict(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view color);
    std::int32_t GetWordResultCount(std::string_view str);
    std::int32_t GetWordResultPos(std::string_view str, std::int32_t index, std::int32_t& x, std::int32_t& y);
    std::string  GetWordResultStr(std::string_view str, std::int32_t index);
    std::int32_t SetExactOcr(std::int32_t exact_ocr);
    std::int32_t SetMinRowGap(std::int32_t row_gap);
    std::int32_t SetMinColGap(std::int32_t col_gap);
    std::int32_t SetWordLineHeight(std::int32_t line_height);
    std::int32_t SetWordGap(std::int32_t word_gap);
    std::int32_t SetRowGapNoDict(std::int32_t row_gap);
    std::int32_t SetColGapNoDict(std::int32_t col_gap);
    std::int32_t SetWordLineHeightNoDict(std::int32_t line_height);
    std::int32_t SetWordGapNoDict(std::int32_t word_gap);
    std::int32_t EnableShareDict(std::int32_t en);

    // ==================== 6. Mouse, Keyboard & IME ====================
    std::int32_t MoveTo(std::int32_t x, std::int32_t y);
    std::int32_t MoveR(std::int32_t rx, std::int32_t ry);
    std::string  MoveToEx(std::int32_t x, std::int32_t y, std::int32_t w, std::int32_t h);
    std::int32_t LeftClick();
    std::int32_t LeftDoubleClick();
    std::int32_t LeftDown();
    std::int32_t LeftUp();
    std::int32_t RightClick();
    std::int32_t RightDown();
    std::int32_t RightUp();
    std::int32_t MiddleClick();
    std::int32_t MiddleDown();
    std::int32_t MiddleUp();
    std::int32_t WheelDown();
    std::int32_t WheelUp();
    std::int32_t GetCursorPos(std::int32_t& x, std::int32_t& y);
    std::string  GetCursorShape();
    std::string  GetCursorShapeEx(std::int32_t type);
    std::string  GetCursorSpot();
    std::int32_t LockMouseRect(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2);
    std::int32_t SetMouseSpeed(std::int32_t speed);
    std::int32_t GetMouseSpeed();
    std::int32_t EnableMouseAccuracy(std::int32_t en);
    std::int32_t KeyPress(std::int32_t vk);
    std::int32_t KeyDown(std::int32_t vk);
    std::int32_t KeyUp(std::int32_t vk);
    std::int32_t KeyPressChar(std::string_view key_str);
    std::int32_t KeyDownChar(std::string_view key_str);
    std::int32_t KeyUpChar(std::string_view key_str);
    std::int32_t KeyPressStr(std::string_view key_str, std::int32_t delay);
    std::int32_t WaitKey(std::int32_t key_code, std::int32_t time_out);
    std::int32_t GetKeyState(std::int32_t vk);
    std::int32_t SetMouseDelay(std::string_view type, std::int32_t delay);
    std::int32_t SetKeypadDelay(std::string_view type, std::int32_t delay);
    std::int32_t EnableRealMouse(std::int32_t en, std::int32_t mousedelay, std::int32_t mousestep);
    std::int32_t EnableRealKeypad(std::int32_t en);
    std::int32_t SendString(std::int32_t hwnd, std::string_view str);
    std::int32_t SendString2(std::int32_t hwnd, std::string_view str);
    std::int32_t SendStringIme(std::string_view str);
    std::int32_t SendStringIme2(std::int32_t hwnd, std::string_view str, std::int32_t mode);
    std::int32_t SetSendStringDelay(std::int32_t delay);
    std::int32_t SendPaste(std::int32_t hwnd);
    std::int32_t ActiveInputMethod(std::int32_t hwnd, std::string_view id);
    std::int32_t CheckInputMethod(std::int32_t hwnd, std::string_view id);
    std::int32_t FindInputMethod(std::string_view id);
    std::int32_t EnableIme(std::int32_t en);

    // ==================== 7. Window, Non-Injection Bind & Foobar ====================
    std::int32_t BindWindow(std::int32_t hwnd, std::string_view display, std::string_view mouse, std::string_view keypad, std::int32_t mode);
    std::int32_t BindWindowEx(std::int32_t hwnd, std::string_view display, std::string_view mouse, std::string_view keypad, std::string_view public_desc, std::int32_t mode);
    std::int32_t UnBindWindow();
    std::int32_t SwitchBindWindow(std::int32_t hwnd);
    std::int32_t ForceUnBindWindow(std::int32_t hwnd);
    std::int32_t IsBind(std::int32_t hwnd);
    std::int32_t GetBindWindow();
    std::int32_t EnableBind(std::int32_t en);
    std::int32_t SetInputDm(std::int32_t input_dm, std::int32_t rx, std::int32_t ry);
    std::int32_t FindWindow(std::string_view class_name, std::string_view title_name);
    std::int32_t FindWindowEx(std::int32_t parent, std::string_view class_name, std::string_view title_name);
    std::int32_t FindWindowByProcess(std::string_view process_name, std::string_view class_name, std::string_view title_name);
    std::int32_t FindWindowByProcessId(std::int32_t process_id, std::string_view class_name, std::string_view title_name);
    std::int32_t FindWindowSuper(std::string_view spec1, std::int32_t flag1, std::int32_t type1, std::string_view spec2, std::int32_t flag2, std::int32_t type2);
    std::string  EnumWindow(std::int32_t parent, std::string_view title, std::string_view class_name, std::int32_t filter);
    std::string  EnumWindowByProcess(std::string_view process_name, std::string_view title, std::string_view class_name, std::int32_t filter);
    std::string  EnumWindowByProcessId(std::int32_t pid, std::string_view title, std::string_view class_name, std::int32_t filter);
    std::string  EnumWindowSuper(std::string_view spec1, std::int32_t flag1, std::int32_t type1, std::string_view spec2, std::int32_t flag2, std::int32_t type2, std::int32_t sort);
    std::int32_t SetEnumWindowDelay(std::int32_t delay);
    std::int32_t GetWindow(std::int32_t hwnd, std::int32_t flag);
    std::int32_t GetWindowState(std::int32_t hwnd, std::int32_t flag);
    std::int32_t GetWindowRect(std::int32_t hwnd, std::int32_t& x1, std::int32_t& y1, std::int32_t& x2, std::int32_t& y2);
    std::int32_t GetClientRect(std::int32_t hwnd, std::int32_t& x1, std::int32_t& y1, std::int32_t& x2, std::int32_t& y2);
    std::int32_t GetClientSize(std::int32_t hwnd, std::int32_t& width, std::int32_t& height);
    std::string  GetWindowTitle(std::int32_t hwnd);
    std::string  GetWindowClass(std::int32_t hwnd);
    std::int32_t GetWindowProcessId(std::int32_t hwnd);
    std::string  GetWindowProcessPath(std::int32_t hwnd);
    std::int32_t GetWindowThreadId(std::int32_t hwnd);
    std::int32_t GetForegroundWindow();
    std::int32_t GetForegroundFocus();
    std::int32_t GetMousePointWindow();
    std::int32_t GetPointWindow(std::int32_t x, std::int32_t y);
    std::int32_t GetSpecialWindow(std::int32_t flag);
    std::int32_t SetWindowState(std::int32_t hwnd, std::int32_t flag);
    std::int32_t SetWindowSize(std::int32_t hwnd, std::int32_t width, std::int32_t height);
    std::int32_t SetClientSize(std::int32_t hwnd, std::int32_t width, std::int32_t height);
    std::int32_t SetWindowText(std::int32_t hwnd, std::string_view text);
    std::int32_t SetWindowTransparent(std::int32_t hwnd, std::int32_t v);
    std::int32_t MoveWindow(std::int32_t hwnd, std::int32_t x, std::int32_t y);
    std::int32_t ClientToScreen(std::int32_t hwnd, std::int32_t& x, std::int32_t& y);
    std::int32_t ScreenToClient(std::int32_t hwnd, std::int32_t& x, std::int32_t& y);
    std::int32_t ShowTaskBarIcon(std::int32_t hwnd, std::int32_t is_show);
    std::int32_t ShowScrMsg(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view msg, std::string_view color);

    std::int32_t CreateFoobarRect(std::int32_t hwnd, std::int32_t x, std::int32_t y, std::int32_t w, std::int32_t h);
    std::int32_t CreateFoobarRoundRect(std::int32_t hwnd, std::int32_t x, std::int32_t y, std::int32_t w, std::int32_t h, std::int32_t rw, std::int32_t rh);
    std::int32_t CreateFoobarEllipse(std::int32_t hwnd, std::int32_t x, std::int32_t y, std::int32_t w, std::int32_t h);
    std::int32_t CreateFoobarCustom(std::int32_t hwnd, std::int32_t x, std::int32_t y, std::string_view pic, std::string_view trans_color, double sim);
    std::int32_t FoobarClose(std::int32_t hwnd);
    std::int32_t FoobarDrawText(std::int32_t hwnd, std::int32_t x, std::int32_t y, std::int32_t w, std::int32_t h, std::string_view text, std::string_view color, std::int32_t align);
    std::int32_t FoobarDrawPic(std::int32_t hwnd, std::int32_t x, std::int32_t y, std::string_view pic, std::string_view trans_color);
    std::int32_t FoobarDrawLine(std::int32_t hwnd, std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view color, std::int32_t style, std::int32_t width);
    std::int32_t FoobarFillRect(std::int32_t hwnd, std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view color);
    std::int32_t FoobarTextRect(std::int32_t hwnd, std::int32_t x, std::int32_t y, std::int32_t w, std::int32_t h);
    std::int32_t FoobarPrintText(std::int32_t hwnd, std::string_view text, std::string_view color);
    std::int32_t FoobarClearText(std::int32_t hwnd);
    std::int32_t FoobarTextLineGap(std::int32_t hwnd, std::int32_t gap);
    std::int32_t FoobarTextPrintDir(std::int32_t hwnd, std::int32_t dir);
    std::int32_t FoobarSetFont(std::int32_t hwnd, std::string_view font_name, std::int32_t size, std::int32_t flag);
    std::int32_t FoobarSetTrans(std::int32_t hwnd, std::int32_t trans, std::string_view color, double sim);
    std::int32_t FoobarSetSave(std::int32_t hwnd, std::string_view file, std::int32_t en, std::string_view header);
    std::int32_t FoobarStartGif(std::int32_t hwnd, std::int32_t x, std::int32_t y, std::string_view pic_name, std::int32_t repeat_limit, std::int32_t delay);
    std::int32_t FoobarStopGif(std::int32_t hwnd, std::int32_t x, std::int32_t y, std::string_view pic_name);
    std::int32_t FoobarUpdate(std::int32_t hwnd);
    std::int32_t FoobarLock(std::int32_t hwnd);
    std::int32_t FoobarUnlock(std::int32_t hwnd);

    // ==================== 8. Result / Pos / Data / String Helpers ====================
    std::int32_t GetResultCount(std::string_view str);
    std::int32_t GetResultPos(std::string_view str, std::int32_t index, std::int32_t& x, std::int32_t& y);
    std::int32_t StrStr(std::string_view s, std::string_view str);
    std::string  ExcludePos(std::string_view all_pos, std::int32_t type, std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2);
    std::string  FindNearestPos(std::string_view all_pos, std::int32_t type, std::int32_t x, std::int32_t y);
    std::string  SortPosDistance(std::string_view all_pos, std::int32_t type, std::int32_t x, std::int32_t y);
    std::string  IntToData(std::int64_t int_value, std::int32_t type);
    std::string  FloatToData(float float_value);
    std::string  DoubleToData(double double_value);
    std::string  StringToData(std::string_view string_value, std::int32_t type);
    std::int32_t Int64ToInt32(std::int64_t v);
    std::string  Hex32(std::int32_t v);
    std::string  Hex64(std::int64_t v);

    // ==================== 9. File / INI / Clipboard / Env / System / Process ====================
    std::int32_t GetTime();
    std::string  GetNetTime();
    std::string  GetNetTimeSafe();
    std::string  GetNetTimeByIp(std::string_view ip);
    std::int32_t delay(std::int32_t mis);
    std::int32_t Delays(std::int32_t min_s, std::int32_t max_s);
    std::string  GetClipboard();
    std::int32_t SetClipboard(std::string_view data);
    std::string  GetEnv(std::int32_t index, std::string_view name);
    std::int32_t SetEnv(std::int32_t index, std::string_view name, std::string_view value);
    std::int32_t DelEnv(std::int32_t index, std::string_view name);
    std::int32_t InitCri();
    std::int32_t EnterCri();
    std::int32_t LeaveCri();
    std::string  ReadFile(std::string_view file);
    std::string  ReadFileData(std::string_view file, std::int32_t start_pos, std::int32_t end_pos);
    std::int32_t WriteFile(std::string_view file, std::string_view content);
    std::int32_t IsFileExist(std::string_view file);
    std::int32_t IsFolderExist(std::string_view folder);
    std::int32_t DeleteFile(std::string_view file);
    std::int32_t CopyFile(std::string_view src_file, std::string_view dst_file, std::int32_t over);
    std::int32_t MoveFile(std::string_view src_file, std::string_view dst_file);
    std::int32_t CreateFolder(std::string_view folder_name);
    std::int32_t DeleteFolder(std::string_view folder_name);
    std::int32_t GetFileLength(std::string_view file);
    std::int32_t EncodeFile(std::string_view file, std::string_view pwd);
    std::int32_t DecodeFile(std::string_view file, std::string_view pwd);
    std::string  SelectFile();
    std::string  SelectDirectory();
    std::int32_t DownloadFile(std::string_view url, std::string_view save_file, std::int32_t timeout);
    std::string  ReadIni(std::string_view section, std::string_view key, std::string_view file);
    std::int32_t WriteIni(std::string_view section, std::string_view key, std::string_view v, std::string_view file);
    std::int32_t DeleteIni(std::string_view section, std::string_view key, std::string_view file);
    std::string  EnumIniSection(std::string_view file);
    std::string  EnumIniKey(std::string_view section, std::string_view file);
    std::string  ReadIniPwd(std::string_view section, std::string_view key, std::string_view file, std::string_view pwd);
    std::int32_t WriteIniPwd(std::string_view section, std::string_view key, std::string_view v, std::string_view file, std::string_view pwd);
    std::int32_t DeleteIniPwd(std::string_view section, std::string_view key, std::string_view file, std::string_view pwd);
    std::string  EnumIniSectionPwd(std::string_view file, std::string_view pwd);
    std::string  EnumIniKeyPwd(std::string_view section, std::string_view file, std::string_view pwd);
    std::string  Md5(std::string_view str);
    std::int32_t RunApp(std::string_view path, std::int32_t mode);
    std::string  ExecuteCmd(std::string_view cmd, std::string_view current_dir, std::int32_t time_out);
    std::int32_t Beep(std::int32_t fre, std::int32_t delay);
    std::int32_t Play(std::string_view file);
    std::int32_t Stop(std::int32_t id);
    std::string  GetDir(std::int32_t type);
    std::int32_t GetOsType();
    std::int32_t GetOsBuildNumber();
    std::int32_t Is64Bit();
    std::int32_t GetCpuType();
    std::int32_t GetCpuUsage();
    std::int32_t GetMemoryUsage();
    std::int32_t IsSurrpotVt();
    std::string  GetDiskSerial(std::int32_t index);
    std::string  GetDiskModel(std::int32_t index);
    std::string  GetDiskReversion(std::int32_t index);
    std::string  GetMac();
    std::int32_t GetLocale();
    std::int32_t SetLocale();
    std::string  GetSystemInfo(std::string_view type, std::int32_t method);
    std::int32_t CheckUAC();
    std::int32_t CheckFontSmooth();
    std::int32_t EnableFontSmooth();
    std::int32_t DisableFontSmooth();
    std::int32_t DisableScreenSave();
    std::int32_t DisablePowerSave();
    std::int32_t DisableCloseDisplayAndSleep();
    std::int32_t ExitOs(std::int32_t type);
    std::string  EnumProcess(std::string_view name);
    std::string  GetProcessInfo(std::int32_t pid);
    std::string  GetCommandLine(std::int32_t hwnd);
    std::int64_t GetModuleBaseAddr(std::int32_t hwnd, std::string_view module_name);
    std::int32_t GetModuleSize(std::int32_t hwnd, std::string_view module_name);
    std::int32_t OpenProcess(std::int32_t pid);
    std::int32_t TerminateProcess(std::int32_t pid);
    std::int32_t TerminateProcessTree(std::int32_t pid);
    std::int32_t FreeProcessMemory(std::int32_t hwnd);

    // ==================== 10. Read-Only Memory Inspection & Search ====================
    std::int32_t SetMemoryHwndAsProcessId(std::int32_t en);
    std::int32_t SetMemoryFindResultToFile(std::string_view file);
    std::int32_t SetReadDataMemoryData(std::int64_t addr, std::int32_t len);
    std::int64_t ReadInt(std::int32_t hwnd, std::string_view addr, std::int32_t type);
    float        ReadFloat(std::int32_t hwnd, std::string_view addr);
    double       ReadDouble(std::int32_t hwnd, std::string_view addr);
    std::string  ReadString(std::int32_t hwnd, std::string_view addr, std::int32_t type, std::int32_t len);
    std::string  ReadData(std::int32_t hwnd, std::string_view addr, std::int32_t len);
    std::int32_t ReadDataToBin(std::int32_t hwnd, std::string_view addr, std::int32_t len);
    std::int64_t ReadIntAddr(std::int32_t hwnd, std::int64_t addr, std::int32_t type);
    float        ReadFloatAddr(std::int32_t hwnd, std::int64_t addr);
    double       ReadDoubleAddr(std::int32_t hwnd, std::int64_t addr);
    std::string  ReadStringAddr(std::int32_t hwnd, std::int64_t addr, std::int32_t type, std::int32_t len);
    std::string  ReadDataAddr(std::int32_t hwnd, std::int64_t addr, std::int32_t len);
    std::int32_t ReadDataAddrToBin(std::int32_t hwnd, std::int64_t addr, std::int32_t len);
    std::string  FindInt(std::int32_t hwnd, std::string_view addr_range, std::int64_t int_value_min, std::int64_t int_value_max, std::int32_t type);
    std::string  FindIntEx(std::int32_t hwnd, std::string_view addr_range, std::int64_t int_value_min, std::int64_t int_value_max, std::int32_t type, std::int32_t step, std::int32_t multi_thread, std::int32_t mode);
    std::string  FindFloat(std::int32_t hwnd, std::string_view addr_range, float float_value_min, float float_value_max);
    std::string  FindFloatEx(std::int32_t hwnd, std::string_view addr_range, float float_value_min, float float_value_max, std::int32_t step, std::int32_t multi_thread, std::int32_t mode);
    std::string  FindDouble(std::int32_t hwnd, std::string_view addr_range, double double_value_min, double double_value_max);
    std::string  FindDoubleEx(std::int32_t hwnd, std::string_view addr_range, double double_value_min, double double_value_max, std::int32_t step, std::int32_t multi_thread, std::int32_t mode);
    std::string  FindString(std::int32_t hwnd, std::string_view addr_range, std::string_view string_value, std::int32_t type);
    std::string  FindStringEx(std::int32_t hwnd, std::string_view addr_range, std::string_view string_value, std::int32_t type, std::int32_t step, std::int32_t multi_thread, std::int32_t mode);
    std::string  FindData(std::int32_t hwnd, std::string_view addr_range, std::string_view data);
    std::string  FindDataEx(std::int32_t hwnd, std::string_view addr_range, std::string_view data, std::int32_t step, std::int32_t multi_thread, std::int32_t mode);
    std::string  VirtualQueryEx(std::int32_t hwnd, std::int64_t addr, std::int32_t pmbi);

    // ==================== 11. AI / YOLO Vision Interface (18 methods) ====================
    std::int32_t LoadAi(std::string_view file);
    std::int32_t LoadAiMemory(std::int32_t addr, std::int32_t size);
    std::int32_t AiYoloFreeModel(std::int32_t index);
    std::int32_t AiYoloSetVersion(std::string_view Ver);
    std::int32_t AiYoloSetModel(std::int32_t index, std::string_view file, std::string_view pwd);
    std::int32_t AiYoloSetModelMemory(std::int32_t index, std::int32_t addr, std::int32_t size, std::string_view pwd);
    std::int32_t AiYoloUseModel(std::int32_t index);
    std::string  AiYoloDetectObjects(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, double prob, double iou);
    std::int32_t AiYoloDetectObjectsToDataBmp(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, double prob, double iou, std::int32_t& data, std::int32_t& size, std::int32_t mode);
    std::int32_t AiYoloDetectObjectsToFile(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, double prob, double iou, std::string_view file, std::int32_t mode);
    std::string  AiYoloSortsObjects(std::string_view objects, std::int32_t height);
    std::string  AiYoloObjectsToString(std::string_view objects);
    std::int32_t AiFindPic(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view pic_name, double sim, std::int32_t dir, std::int32_t& x, std::int32_t& y);
    std::string  AiFindPicEx(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view pic_name, double sim, std::int32_t dir);
    std::int32_t AiFindPicMem(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view pic_info, double sim, std::int32_t dir, std::int32_t& x, std::int32_t& y);
    std::string  AiFindPicMemEx(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view pic_info, double sim, std::int32_t dir);
    std::int32_t AiEnableFindPicWindow(std::int32_t enable);

    // 授权、驱动、注入与写内存兼容空桩
    std::int32_t Reg(std::string_view code, std::string_view Ver);
    std::int32_t RegEx(std::string_view code, std::string_view Ver, std::string_view ip);
    std::int32_t RegNoMac(std::string_view code, std::string_view Ver);
    std::int32_t RegExNoMac(std::string_view code, std::string_view Ver, std::string_view ip);
    std::string  GetMachineCode();
    std::string  GetMachineCodeNoMac();
    std::int32_t DmGuard(std::int32_t en, std::string_view type);
    std::string  DmGuardParams(std::string_view cmd, std::string_view sub_cmd, std::string_view param);
    std::int32_t DmGuardExtract(std::string_view type, std::string_view path);
    std::int32_t DmGuardLoadCustom(std::string_view type, std::string_view path);
    std::int32_t UnLoadDriver();
    std::string  GetRealPath(std::string_view path);
    std::int32_t HackSpeed(double rate);
    std::int32_t SpeedNormalGraphic(std::int32_t en);
    std::int32_t SetSimMode(std::int32_t mode);
    std::int32_t AsmAdd(std::string_view asm_ins);
    std::int32_t AsmClear();
    std::int64_t AsmCall(std::int32_t hwnd, std::int32_t mode);
    std::int64_t AsmCallEx(std::int32_t hwnd, std::int32_t mode, std::string_view base_addr);
    std::int32_t AsmSetTimeout(std::int32_t time_out, std::int32_t param);
    std::int32_t SetShowAsmErrorMsg(std::int32_t show);
    std::int32_t SetAsmHwndAsProcessId(std::int32_t en);
    std::string  Assemble(std::int64_t base_addr, std::int32_t is_64bit);
    std::string  DisAssemble(std::string_view asm_code, std::int64_t base_addr, std::int32_t is_64bit);
    std::int64_t GetRemoteApiAddress(std::int32_t hwnd, std::int64_t base_addr, std::string_view fun_name);
    std::int32_t WriteInt(std::int32_t hwnd, std::string_view addr, std::int32_t type, std::int64_t v);
    std::int32_t WriteFloat(std::int32_t hwnd, std::string_view addr, float v);
    std::int32_t WriteDouble(std::int32_t hwnd, std::string_view addr, double v);
    std::int32_t WriteString(std::int32_t hwnd, std::string_view addr, std::int32_t type, std::string_view v);
    std::int32_t WriteData(std::int32_t hwnd, std::string_view addr, std::string_view data);
    std::int32_t WriteDataFromBin(std::int32_t hwnd, std::string_view addr, std::int32_t data, std::int32_t len);
    std::int32_t WriteIntAddr(std::int32_t hwnd, std::int64_t addr, std::int32_t type, std::int64_t v);
    std::int32_t WriteFloatAddr(std::int32_t hwnd, std::int64_t addr, float v);
    std::int32_t WriteDoubleAddr(std::int32_t hwnd, std::int64_t addr, double v);
    std::int32_t WriteStringAddr(std::int32_t hwnd, std::int64_t addr, std::int32_t type, std::string_view v);
    std::int32_t WriteDataAddr(std::int32_t hwnd, std::int64_t addr, std::string_view data);
    std::int32_t WriteDataAddrFromBin(std::int32_t hwnd, std::int64_t addr, std::int32_t data, std::int32_t len);
    std::int64_t VirtualAllocEx(std::int32_t hwnd, std::int64_t addr, std::int32_t size, std::int32_t type);
    std::int32_t VirtualFreeEx(std::int32_t hwnd, std::int64_t addr);
    std::int32_t VirtualProtectEx(std::int32_t hwnd, std::int64_t addr, std::int32_t size, std::int32_t type, std::int32_t old_protect);
    std::int32_t DownCpu(std::int32_t type, std::int32_t rate);
    std::int32_t SetUAC(std::int32_t uac);
    std::int32_t SetDisplayAcceler(std::int32_t level);
    std::int32_t MoveDD(std::int32_t dx, std::int32_t dy);
    std::int32_t SendCommand(std::string_view cmd);
    std::int32_t LockInput(std::int32_t lock);
    std::int32_t EnableKeypadPatch(std::int32_t en);
    std::int32_t EnableKeypadSync(std::int32_t en, std::int32_t time_out);
    std::int32_t EnableKeypadMsg(std::int32_t en);
    std::int32_t EnableMouseSync(std::int32_t en, std::int32_t time_out);
    std::int32_t EnableMouseMsg(std::int32_t en);
    std::int32_t EnableFakeActive(std::int32_t en);
    std::int32_t EnableSpeedDx(std::int32_t en);
    std::int32_t SetExitThread(std::int32_t mode);
    std::int32_t FaqCapture(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::int32_t quality, std::int32_t delay, std::int32_t time);
    std::int32_t FaqCaptureFromFile(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view file, std::int32_t quality);
    std::int32_t FaqCaptureString(std::string_view str);
    std::int32_t FaqRelease(std::int32_t handle);
    std::string  FaqSend(std::string_view server, std::int32_t handle, std::int32_t request_type, std::int32_t time_out);
    std::int32_t FaqPost(std::string_view server, std::int32_t handle, std::int32_t request_type, std::int32_t time_out);
    std::string  FaqFetch();
    std::int32_t FaqGetSize(std::int32_t handle);
    std::int32_t FaqIsPosted();
    std::int32_t FaqCancel();

    int  FindColorRef(const ImageBGRA& img, int ox, int oy, std::string_view color, double sim, int dir, int& out_x, int& out_y) const;
    std::wstring ResolvePath(std::string_view file) const;
    bool LoadPictureCached(std::string_view pic_spec, bool is_mem, ImageBGRA& out);

    // 32/64 位统一托管缓冲句柄表，避免 64 位指针截断为 int32
    std::int32_t RegisterOwnedBuffer(std::vector<std::uint8_t>&& buf);
    const std::uint8_t* ResolveBufferPtr(std::int32_t handle_or_addr, std::size_t size, std::size_t* out_avail = nullptr) const;
    bool FreeOwnedBuffer(std::int32_t handle);

private:
    static constexpr int kMaxDicts = 101; // 0..99 为用户字库，100 供 FindStrWithFont 临时使用
    static constexpr int kMaxYoloModels = 20;

    int id_ = 0;
    int show_error_msg_ = 0;
    int last_error_ = 0;
    std::string base_path_;
    std::string display_input_ = "screen";
    std::string pic_pwd_;
    std::string dict_pwd_;
    bool pic_cache_enabled_ = true;
    bool findpic_mt_enabled_ = true;
    int findpic_mt_count_ = 0;
    int findpic_mt_limit_ = 4;
    bool display_debug_ = false;
    bool get_color_by_capture_ = true;
    int display_delay_ = 0;
    int display_refresh_delay_ = 0;
    int lock_display_mode_ = 0;
    bool bind_enabled_ = true;
    int enum_window_delay_ = 0;
    bool mem_hwnd_as_pid_ = false;
    std::string mem_find_result_file_;
    std::int64_t read_data_mem_addr_ = 0;
    std::int32_t read_data_mem_len_ = 0;

    // Exclude regions
    std::vector<ExcludeRect> exclude_rects_;

    // Last capture & locked screen cache
    ImageBGRA last_capture_;
    ImageBGRA locked_frame_;
    ULONGLONG last_fps_tick_ = 0;
    int fps_frames_ = 0;
    int last_fps_ = 60;

    // Bind & input state
    HWND bind_hwnd_ = nullptr;
    DisplayMode display_mode_ = DisplayMode::Normal;
    InputMode mouse_mode_ = InputMode::Normal;
    InputMode keypad_mode_ = InputMode::Normal;
    int cur_mouse_x_ = 0;
    int cur_mouse_y_ = 0;
    bool lbtn_down_ = false;
    bool rbtn_down_ = false;
    bool mbtn_down_ = false;
    int mouse_delay_normal_ = 30;
    int mouse_delay_windows_ = 10;
    int keypad_delay_normal_ = 30;
    int keypad_delay_windows_ = 10;
    int send_string_delay_ = 0;
    int real_mouse_mode_ = 0;
    int real_mouse_delay_ = 20;
    int real_mouse_step_ = 20;
    bool real_keypad_ = false;

    // Dict & OCR state
    int now_dict_ = 0;
    bool share_dict_ = false;
    int exact_ocr_ = 0;
    int min_row_gap_ = 0;
    int min_col_gap_ = 0;
    int word_line_height_ = 11;
    int word_gap_ = 5;
    int row_gap_nodict_ = 1;
    int col_gap_nodict_ = 1;
    int word_line_height_nodict_ = 11;
    int word_gap_nodict_ = 5;
    std::vector<std::unique_ptr<DictBank>> dicts_;

    // Picture cache (both file paths and named memory pics from LoadPicByte)
    mutable std::mutex pic_mutex_;
    std::unordered_map<std::wstring, ImageBGRA> pic_cache_;

    // Owned buffers (for Win32/Win64-safe GetScreenData/GetScreenDataBmp/ReadDataToBin)
    mutable std::mutex buf_mutex_;
    std::unordered_map<std::int32_t, std::vector<std::uint8_t>> owned_bufs_;
    std::int32_t last_screen_data_handle_ = 0;
    std::int32_t last_screen_bmp_handle_ = 0;
    std::int32_t last_read_bin_handle_ = 0;
    std::int32_t next_buf_handle_ = 0x10000001;

    // Environment variables (per-slot key/value store)
    std::unordered_map<int, std::unordered_map<std::string, std::string>> env_store_;

    // Foobar windows
    std::unordered_map<HWND, std::unique_ptr<FoobarWindow>> foobars_;

    // AI / YOLO model state
    bool ai_loaded_ = false;
    std::string ai_module_path_;
    std::string ai_yolo_version_ = "v5-7.0";
    int ai_cur_model_ = 0;
    bool ai_findpic_window_ = false;
    std::vector<YoloModelSlot> yolo_models_;

    // Audio playback counter
    int next_play_id_ = 1;
    std::unordered_map<int, std::wstring> play_aliases_;

    // Internal helpers
    DictBank* GetDictBank(int index);
    const DictBank* GetDictBank(int index) const;
    bool OcrCore(int dict_idx, int x1, int y1, int x2, int y2, std::string_view color, double sim,
                 std::vector<OcrHit>& hits, int& ox, int& oy, const ImageBGRA* override_img = nullptr);
    void MouseMoveSingle(int x, int y);
    void SendMouseButton(UINT wm_msg, DWORD si_flag, bool down, int btn_kind);
    void SendKeyEvent(int vk, bool down);
    void ApplyExcludeRegions(ImageBGRA& img, int ox, int oy) const;
    std::int32_t FindStrWithFontCore(int x1, int y1, int x2, int y2, std::string_view str, std::string_view color,
                                     double sim, std::string_view font_name, int font_size, int flag,
                                     std::string& out_ex, int& out_x, int& out_y);
};

// 模型识图（Type 2）
class ModelVision {
public:
    ModelVision() : engine_(std::make_shared<MachineVision>()) {}
    explicit ModelVision(std::shared_ptr<MachineVision> eng)
        : engine_(eng ? std::move(eng) : std::make_shared<MachineVision>()) {}

    MachineVision& engine() { return *engine_; }
    const MachineVision& engine() const { return *engine_; }

    std::int32_t LoadAi(std::string_view file) { return engine_->LoadAi(file); }
    std::int32_t LoadAiMemory(std::int32_t addr, std::int32_t size) { return engine_->LoadAiMemory(addr, size); }
    std::int32_t AiYoloFreeModel(std::int32_t index) { return engine_->AiYoloFreeModel(index); }
    std::int32_t AiYoloSetVersion(std::string_view Ver) { return engine_->AiYoloSetVersion(Ver); }
    std::int32_t AiYoloSetModel(std::int32_t index, std::string_view file, std::string_view pwd) { return engine_->AiYoloSetModel(index, file, pwd); }
    std::int32_t AiYoloSetModelMemory(std::int32_t index, std::int32_t addr, std::int32_t size, std::string_view pwd) { return engine_->AiYoloSetModelMemory(index, addr, size, pwd); }
    std::int32_t AiYoloUseModel(std::int32_t index) { return engine_->AiYoloUseModel(index); }
    std::string  AiYoloDetectObjects(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, double prob, double iou) { return engine_->AiYoloDetectObjects(x1, y1, x2, y2, prob, iou); }
    std::int32_t AiYoloDetectObjectsToDataBmp(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, double prob, double iou, std::int32_t& data, std::int32_t& size, std::int32_t mode) { return engine_->AiYoloDetectObjectsToDataBmp(x1, y1, x2, y2, prob, iou, data, size, mode); }
    std::int32_t AiYoloDetectObjectsToFile(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, double prob, double iou, std::string_view file, std::int32_t mode) { return engine_->AiYoloDetectObjectsToFile(x1, y1, x2, y2, prob, iou, file, mode); }
    std::string  AiYoloSortsObjects(std::string_view objects, std::int32_t height) { return engine_->AiYoloSortsObjects(objects, height); }
    std::string  AiYoloObjectsToString(std::string_view objects) { return engine_->AiYoloObjectsToString(objects); }
    std::int32_t AiFindPic(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view pic_name, double sim, std::int32_t dir, std::int32_t& x, std::int32_t& y) { return engine_->AiFindPic(x1, y1, x2, y2, pic_name, sim, dir, x, y); }
    std::string  AiFindPicEx(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view pic_name, double sim, std::int32_t dir) { return engine_->AiFindPicEx(x1, y1, x2, y2, pic_name, sim, dir); }
    std::int32_t AiFindPicMem(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view pic_info, double sim, std::int32_t dir, std::int32_t& x, std::int32_t& y) { return engine_->AiFindPicMem(x1, y1, x2, y2, pic_info, sim, dir, x, y); }
    std::string  AiFindPicMemEx(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view pic_info, double sim, std::int32_t dir) { return engine_->AiFindPicMemEx(x1, y1, x2, y2, pic_info, sim, dir); }
    std::int32_t AiEnableFindPicWindow(std::int32_t enable) { return engine_->AiEnableFindPicWindow(enable); }
    std::int32_t SetPath(std::string_view path) { return engine_->SetPath(path); }
    std::int32_t SetDisplayInput(std::string_view mode) { return engine_->SetDisplayInput(mode); }
    std::int32_t BindWindow(std::int32_t hwnd, std::string_view display, std::string_view mouse, std::string_view keypad, std::int32_t mode) { return engine_->BindWindow(hwnd, display, mouse, keypad, mode); }
    std::int32_t UnBindWindow() { return engine_->UnBindWindow(); }

private:
    std::shared_ptr<MachineVision> engine_;
};

} // namespace mv
