// 验证 mvision.fne 的 EDK v2 ABI 布局、平台表、三类方法分发与基础图色/OCR 执行。
#include "../../edk/include/edk/abi.hpp"
#include "../../edk/include/edk/platform.hpp"
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

static int g_fail = 0;
#define CHECK(cond, msg) do { \
    if (!(cond)) { ++g_fail; std::printf("[FAIL] %s\n", msg); } \
} while (0)

static edk::abi::notify_ret_t WINAPI mock_notify_sys(
    edk::abi::NotifySys msg, edk::abi::notify_param_t p1, edk::abi::notify_param_t p2) {
    switch (msg) {
        case edk::abi::NotifySys::NrsMalloc:
            return reinterpret_cast<edk::abi::notify_ret_t>(std::malloc(static_cast<std::size_t>(p1)));
        case edk::abi::NotifySys::NrsMfree:
            std::free(reinterpret_cast<void*>(p1));
            return 0;
        case edk::abi::NotifySys::NrsMrealloc:
            return reinterpret_cast<edk::abi::notify_ret_t>(std::realloc(reinterpret_cast<void*>(p1), static_cast<std::size_t>(p2)));
        default:
            return 0;
    }
}

static int find_method(const edk::abi::lib_info* info, int type_idx, const char* name) {
    const auto& dt = info->m_pDataType[type_idx];
    for (int i = 0; i < dt.m_nCmdCount; ++i) {
        int cid = dt.m_pnCmdsIndex[i];
        if (std::strcmp(info->m_pBeginCmdInfo[cid].m_szName, name) == 0) return cid;
    }
    return -1;
}

static void write_bmp24(const fs::path& file, int w, int h, const std::vector<std::uint8_t>& rgb) {
    const int row_stride = (w * 3 + 3) & ~3;
    const std::uint32_t img_size = static_cast<std::uint32_t>(row_stride * h);
    const std::uint32_t file_size = 54 + img_size;
    std::vector<std::uint8_t> buf(file_size, 0);
    buf[0] = 'B'; buf[1] = 'M';
    std::memcpy(buf.data() + 2, &file_size, 4);
    const std::uint32_t off = 54;
    std::memcpy(buf.data() + 10, &off, 4);
    const std::uint32_t bih = 40;
    std::memcpy(buf.data() + 14, &bih, 4);
    std::memcpy(buf.data() + 18, &w, 4);
    std::memcpy(buf.data() + 22, &h, 4);
    const std::uint16_t planes = 1, bpp = 24;
    std::memcpy(buf.data() + 26, &planes, 2);
    std::memcpy(buf.data() + 28, &bpp, 2);
    std::memcpy(buf.data() + 34, &img_size, 4);
    for (int y = 0; y < h; ++y) {
        std::uint8_t* dst = buf.data() + 54 + static_cast<std::size_t>(h - 1 - y) * row_stride;
        for (int x = 0; x < w; ++x) {
            const std::size_t si = static_cast<std::size_t>(y * w + x) * 3;
            dst[x * 3 + 0] = rgb[si + 2];
            dst[x * 3 + 1] = rgb[si + 1];
            dst[x * 3 + 2] = rgb[si + 0];
        }
    }
    std::ofstream out(file, std::ios::binary);
    out.write(reinterpret_cast<const char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
}

static void create_fixtures(const fs::path& dir) {
    fs::create_directories(dir);
    // 64x48 画布：在 (12, 8) 放置 4x4 图块（左上角 #204060 防四角同色被判全透明，其余 #E83040）
    std::vector<std::uint8_t> canvas(64 * 48 * 3, 0);
    std::vector<std::uint8_t> tpl(4 * 4 * 3, 0);
    for (int dy = 0; dy < 4; ++dy) {
        for (int dx = 0; dx < 4; ++dx) {
            std::size_t ci = static_cast<std::size_t>((8 + dy) * 64 + (12 + dx)) * 3;
            std::size_t ti = static_cast<std::size_t>(dy * 4 + dx) * 3;
            bool corner = (dx == 0 && dy == 0);
            canvas[ci + 0] = tpl[ti + 0] = corner ? 0x20 : 0xE8;
            canvas[ci + 1] = tpl[ti + 1] = corner ? 0x40 : 0x30;
            canvas[ci + 2] = tpl[ti + 2] = corner ? 0x60 : 0x40;
        }
    }
    write_bmp24(dir / "canvas.bmp", 64, 48, canvas);
    write_bmp24(dir / "tpl.bmp", 4, 4, tpl);

    // 32x16 OCR 场景：在 (6, 4) 放置 4x5 白色矩形 (#FFFFFF)
    std::vector<std::uint8_t> ocr(32 * 16 * 3, 0);
    for (int y = 4; y < 9; ++y) {
        for (int x = 6; x < 10; ++x) {
            std::size_t oi = static_cast<std::size_t>(y * 32 + x) * 3;
            ocr[oi + 0] = ocr[oi + 1] = ocr[oi + 2] = 0xFF;
        }
    }
    write_bmp24(dir / "ocr.bmp", 32, 16, ocr);
}

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8);
    wchar_t exe_buf[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe_buf, MAX_PATH);
    fs::path fne_path = (argc > 1) ? fs::path(argv[1]) : (fs::path(exe_buf).parent_path() / "mvision.fne");

    HMODULE hm = LoadLibraryW(fne_path.c_str());
    CHECK(hm != nullptr, "加载 mvision.fne 失败");
    if (!hm) return 1;

    auto get_inf = reinterpret_cast<edk::abi::pfn_get_lib_info_t>(GetProcAddress(hm, "GetNewInf"));
    CHECK(get_inf != nullptr, "缺少 GetNewInf 导出");
    if (!get_inf) return 1;

    const edk::abi::lib_info* info = get_inf();
    CHECK(info != nullptr && info->m_dwLibFormatVer == edk::abi::lib_format_ver, "EDK v2 格式版本不匹配");
    CHECK(info->m_nLanguage == edk::abi::lang::utf8 && (static_cast<std::uint32_t>(info->m_dwState) & edk::abi::os_win) != 0, "语言或平台标志错误");
    CHECK(info->m_nDataTypeCount == 3 && info->m_nCmdCount == 904 && info->m_nLibConstCount == 39, "类型/命令/常量计数异常");

    info->m_pfnNotify(edk::abi::NotifyLib::SysNotifyFunction, reinterpret_cast<edk::abi::notify_param_t>(&mock_notify_sys), 0);
    auto* ptbl = reinterpret_cast<const edk::platform::platform_support_table*>(
        info->m_pfnNotify(edk::abi::NotifyLib::NasGetPlatformTable, 0, 0));
    CHECK(ptbl != nullptr &&
          ptbl->lib_os == edk::platform::Raw(edk::platform::ExtOs::Windows) &&
          ptbl->default_cmd_os == edk::platform::Raw(edk::platform::ExtOs::Windows) &&
          ptbl->default_type_os == edk::platform::Raw(edk::platform::ExtOs::Windows),
          "platform_table 应声明仅支持 Windows");

    auto* syms = reinterpret_cast<const char* const*>(info->m_pfnNotify(edk::abi::NotifyLib::GetCmdFuncNames, 0, 0));
    auto* notify_name = reinterpret_cast<const char*>(info->m_pfnNotify(edk::abi::NotifyLib::GetNotifyLibFuncName, 0, 0));
    CHECK(syms != nullptr && syms[0] != nullptr && syms[903] != nullptr, "GetCmdFuncNames 数量不足");
    CHECK(notify_name != nullptr && std::strcmp(notify_name, "mvision_ProcessNotifyLib") == 0, "通知函数名不匹配");

    int holes = 0;
    for (int i = 0; i < info->m_nCmdCount; ++i) {
        if (!info->m_pCmdsFunc[i] || !info->m_pBeginCmdInfo[i].m_szName || !info->m_pBeginCmdInfo[i].m_szName[0]) ++holes;
    }
    CHECK(holes == 0 && info->m_pDataType[0].m_nCmdCount == 440 && info->m_pDataType[1].m_nCmdCount == 440 && info->m_pDataType[2].m_nCmdCount == 24,
          "存在空槽位或类方法数不匹配");

    const fs::path work_dir = fs::temp_directory_path() / ("mvision_verify_" + std::to_string(GetCurrentProcessId()));
    create_fixtures(work_dir);
    const auto work_u8 = work_dir.u8string();
    const std::string work_utf8(reinterpret_cast<const char*>(work_u8.data()), work_u8.size());

    auto mk_i32 = [](std::int32_t v) { edk::abi::mdata_inf a{}; a.m_int = v; a.m_dtDataType = edk::abi::sdt_int; return a; };
    auto mk_f64 = [](double v) { edk::abi::mdata_inf a{}; a.m_double = v; a.m_dtDataType = edk::abi::sdt_double; return a; };
    auto mk_txt = [](const char* s) { edk::abi::mdata_inf a{}; a.m_pText = const_cast<char*>(s); a.m_dtDataType = edk::abi::sdt_text; return a; };
    auto mk_ref_i32 = [](std::int32_t* p) { edk::abi::mdata_inf a{}; a.m_pInt = p; a.m_dtDataType = edk::abi::sdt_int | edk::abi::dt_is_var; return a; };

    auto test_mv_class = [&](int type_idx, const char* m_ver, const char* m_setpath, const char* m_setdisp,
                             const char* m_findcolor, const char* m_findpic, const char* m_findpicsim,
                             const char* m_adddict, const char* m_ocr) {
        int c_ctor = info->m_pDataType[type_idx].m_pnCmdsIndex[0];
        int c_copy = info->m_pDataType[type_idx].m_pnCmdsIndex[1];
        int c_dtor = info->m_pDataType[type_idx].m_pnCmdsIndex[2];
        int c_ver  = find_method(info, type_idx, m_ver);
        int c_sp   = find_method(info, type_idx, m_setpath);
        int c_sd   = find_method(info, type_idx, m_setdisp);
        int c_fc   = find_method(info, type_idx, m_findcolor);
        int c_fp   = find_method(info, type_idx, m_findpic);
        int c_fps  = find_method(info, type_idx, m_findpicsim);
        int c_dict = find_method(info, type_idx, m_adddict);
        int c_ocr  = find_method(info, type_idx, m_ocr);
        CHECK(c_ver >= 0 && c_sp >= 0 && c_sd >= 0 && c_fc >= 0 && c_fp >= 0 && c_fps >= 0 && c_dict >= 0 && c_ocr >= 0,
              "未找到待测方法");
        if (c_ver < 0 || c_sp < 0 || c_sd < 0 || c_fc < 0 || c_fp < 0 || c_fps < 0 || c_dict < 0 || c_ocr < 0) return;

        std::uintptr_t obj1 = 0, obj2 = 0;
        auto mk_self = [&](std::uintptr_t* p) {
            edk::abi::mdata_inf a{}; a.m_pCompoundData = p; a.m_dtDataType = edk::abi::local_type(type_idx); return a;
        };
        edk::abi::mdata_inf ret{};
        { edk::abi::mdata_inf args[1] = { mk_self(&obj1) }; info->m_pCmdsFunc[c_ctor](&ret, 1, args); }
        CHECK(obj1 != 0, "构造失败");

        {
            edk::abi::mdata_inf args[1] = { mk_self(&obj1) }; ret = {};
            info->m_pCmdsFunc[c_ver](&ret, 1, args);
            CHECK(ret.m_pText && std::strcmp(ret.m_pText, "2.0.0-mvision") == 0, "Ver 返回异常");
            std::free(ret.m_pText);
        }
        { edk::abi::mdata_inf args[2] = { mk_self(&obj1), mk_txt(work_utf8.c_str()) }; ret = {}; info->m_pCmdsFunc[c_sp](&ret, 2, args); CHECK(ret.m_int == 1, "SetPath 失败"); }
        { edk::abi::mdata_inf args[2] = { mk_self(&obj1), mk_txt("pic:canvas.bmp") }; ret = {}; info->m_pCmdsFunc[c_sd](&ret, 2, args); CHECK(ret.m_int == 1, "SetDisplayInput 失败"); }
        {
            std::int32_t fx = -1, fy = -1;
            edk::abi::mdata_inf args[10] = { mk_self(&obj1), mk_i32(0), mk_i32(0), mk_i32(64), mk_i32(48),
                mk_txt("e83040-000000"), mk_f64(1.0), mk_i32(0), mk_ref_i32(&fx), mk_ref_i32(&fy) };
            ret = {}; info->m_pCmdsFunc[c_fc](&ret, 10, args);
            CHECK(ret.m_int == 1 && fx == 13 && fy == 8, "FindColor 坐标不符");
        }
        {
            std::int32_t fx = -1, fy = -1;
            edk::abi::mdata_inf args[11] = { mk_self(&obj1), mk_i32(0), mk_i32(0), mk_i32(64), mk_i32(48),
                mk_txt("tpl.bmp"), mk_txt("000000"), mk_f64(1.0), mk_i32(0), mk_ref_i32(&fx), mk_ref_i32(&fy) };
            ret = {}; info->m_pCmdsFunc[c_fp](&ret, 11, args);
            CHECK(ret.m_int == 0 && fx == 12 && fy == 8, "FindPic 坐标不符");
        }
        {
            std::int32_t fx = -1, fy = -1;
            edk::abi::mdata_inf args[11] = { mk_self(&obj1), mk_i32(0), mk_i32(0), mk_i32(64), mk_i32(48),
                mk_txt("tpl.bmp"), mk_txt("000000"), mk_i32(95), mk_i32(0), mk_ref_i32(&fx), mk_ref_i32(&fy) };
            ret = {}; info->m_pCmdsFunc[c_fps](&ret, 11, args);
            CHECK(ret.m_int == 0 && fx == 12 && fy == 8, "FindPicSim 坐标不符");
        }
        {
            edk::abi::mdata_inf args[2] = { mk_self(&obj2), mk_self(&obj1) };
            info->m_pCmdsFunc[c_copy](&ret, 2, args);
            CHECK(obj2 != 0, "拷贝构造失败");
        }
        { edk::abi::mdata_inf args[3] = { mk_self(&obj1), mk_i32(0), mk_txt("F81F03E07C0$测试$0.0.20$5") }; ret = {}; info->m_pCmdsFunc[c_dict](&ret, 3, args); CHECK(ret.m_int == 1, "AddDict 失败"); }
        { edk::abi::mdata_inf args[2] = { mk_self(&obj2), mk_txt("pic:ocr.bmp") }; ret = {}; info->m_pCmdsFunc[c_sd](&ret, 2, args); }
        {
            edk::abi::mdata_inf args[7] = { mk_self(&obj2), mk_i32(0), mk_i32(0), mk_i32(32), mk_i32(16), mk_txt("ffffff-000000"), mk_f64(1.0) };
            ret = {}; info->m_pCmdsFunc[c_ocr](&ret, 7, args);
            std::string got = ret.m_pText ? ret.m_pText : "";
            std::free(ret.m_pText);
            CHECK(got == "测试", "Ocr 识别结果不符");
        }
        { edk::abi::mdata_inf args[1] = { mk_self(&obj1) }; info->m_pCmdsFunc[c_dtor](&ret, 1, args); }
        { edk::abi::mdata_inf args[1] = { mk_self(&obj2) }; info->m_pCmdsFunc[c_dtor](&ret, 1, args); }
        CHECK(obj1 == 0 && obj2 == 0, "析构未清零句柄");
    };

    test_mv_class(0, "取版本号", "设置全局路径", "设置图色输入源", "区域找色", "区域找图", "相似度找图", "动态追加字库条目", "识别文字");
    test_mv_class(1, "Ver", "SetPath", "SetDisplayInput", "FindColor", "FindPic", "FindPicSim", "AddDict", "Ocr");

    {
        int c_ctor = info->m_pDataType[2].m_pnCmdsIndex[0];
        int c_dtor = info->m_pDataType[2].m_pnCmdsIndex[2];
        int c_sp   = find_method(info, 2, "设置工作目录");
        int c_sd   = find_method(info, 2, "设置输入图源");
        int c_afp  = find_method(info, 2, "智能找图");
        int c_sort = find_method(info, 2, "结果按行排序");
        int c_str  = find_method(info, 2, "结果提取标签文本");
        CHECK(c_sp >= 0 && c_sd >= 0 && c_afp >= 0 && c_sort >= 0 && c_str >= 0, "模型识图方法缺失");

        std::uintptr_t slot = 0;
        auto mk_m = [&]() { edk::abi::mdata_inf a{}; a.m_pCompoundData = &slot; a.m_dtDataType = edk::abi::local_type(2); return a; };
        edk::abi::mdata_inf ret{};
        { edk::abi::mdata_inf a[1] = { mk_m() }; info->m_pCmdsFunc[c_ctor](&ret, 1, a); }
        CHECK(slot != 0, "ModelVision 构造失败");
        { edk::abi::mdata_inf a[2] = { mk_m(), mk_txt(work_utf8.c_str()) }; ret = {}; info->m_pCmdsFunc[c_sp](&ret, 2, a); CHECK(ret.m_int == 1, "ModelVision SetPath 失败"); }
        { edk::abi::mdata_inf a[2] = { mk_m(), mk_txt("pic:canvas.bmp") }; ret = {}; info->m_pCmdsFunc[c_sd](&ret, 2, a); CHECK(ret.m_int == 1, "ModelVision SetDisplayInput 失败"); }
        {
            std::int32_t fx = -1, fy = -1;
            edk::abi::mdata_inf a[10] = { mk_m(), mk_i32(0), mk_i32(0), mk_i32(64), mk_i32(48),
                mk_txt("tpl.bmp"), mk_f64(0.95), mk_i32(0), mk_ref_i32(&fx), mk_ref_i32(&fy) };
            ret = {}; info->m_pCmdsFunc[c_afp](&ret, 10, a);
            CHECK(ret.m_int == 0 && fx == 12 && fy == 8, "ModelVision AiFindPic 坐标不符");
        }
        {
            const char* yobjs = "dog,0.80,100,20,30,40|cat,0.95,10,25,30,40";
            edk::abi::mdata_inf a[3] = { mk_m(), mk_txt(yobjs), mk_i32(20) };
            ret = {}; info->m_pCmdsFunc[c_sort](&ret, 3, a);
            std::string sorted = ret.m_pText ? ret.m_pText : "";
            std::free(ret.m_pText);
            CHECK(sorted == "cat,0.95,10,25,30,40|dog,0.80,100,20,30,40", "ModelVision AiYoloSortsObjects 结果错误");

            edk::abi::mdata_inf a2[2] = { mk_m(), mk_txt(sorted.c_str()) };
            ret = {}; info->m_pCmdsFunc[c_str](&ret, 2, a2);
            std::string txt = ret.m_pText ? ret.m_pText : "";
            std::free(ret.m_pText);
            CHECK(txt == "catdog", "ModelVision AiYoloObjectsToString 结果错误");
        }
        { edk::abi::mdata_inf a[1] = { mk_m() }; info->m_pCmdsFunc[c_dtor](&ret, 1, a); }
        CHECK(slot == 0, "ModelVision 析构未清零句柄");
    }

    std::error_code ec;
    fs::remove_all(work_dir, ec);
    FreeLibrary(hm);
    std::printf("mvision_verify: %s (failures=%d)\n", g_fail == 0 ? "PASS" : "FAIL", g_fail);
    return g_fail == 0 ? 0 : 1;
}
