// EDK v2 方法绑定（0..109）
#include "common.hpp"

using mv_lib::MvHandle;

static std::string w_Ver(edk::self<MvHandle> me) {
    return me->get().Ver();
}
MV_DUAL_METHOD(0, Ver, w_Ver, "取版本号", "Ver", "返回当前机器识图支持库版本字符串。")

static std::int32_t w_SetPath(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().SetPath(p0);
}
MV_DUAL_METHOD(1, SetPath, w_SetPath, "设置全局路径", "SetPath", "设置图片、字库、截图等相对路径的默认工作目录。", edk::arg("路径", "目录或文件路径"))

static std::string w_Ocr(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, double p5) {
    return me->get().Ocr(p0, p1, p2, p3, p4, p5);
}
MV_DUAL_METHOD(2, Ocr, w_Ocr, "识别文字", "Ocr", "使用当前点阵字库识别指定区域内符合颜色描述的文本。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"), edk::arg("相似度", "匹配相似度"))

static std::int32_t w_FindStr(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5, double p6, edk::byref<std::int32_t> p7, edk::byref<std::int32_t> p8) {
    std::int32_t v7 = p7.get();
    std::int32_t v8 = p8.get();
    auto r = me->get().FindStr(p0, p1, p2, p3, p4, p5, p6, v7, v8);
    p7.set(v7);
    p8.set(v8);
    return r;
}
MV_DUAL_METHOD(3, FindStr, w_FindStr, "查找文字", "FindStr", "在指定区域内查找目标字符串，返回首次命中的索引及坐标。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("文本", "字符串内容"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"), edk::arg("相似度", "匹配相似度"), edk::arg("横坐标", "输出参数：水平坐标 X"), edk::arg("纵坐标", "输出参数：垂直坐标 Y"))

static std::int32_t w_GetResultCount(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().GetResultCount(p0);
}
MV_DUAL_METHOD(4, GetResultCount, w_GetResultCount, "取结果数量", "GetResultCount", "统计找色/多点找色/找形状扩展结果中的坐标个数。", edk::arg("文本", "字符串内容"))

static std::int32_t w_GetResultPos(edk::self<MvHandle> me, std::string_view p0, std::int32_t p1, edk::byref<std::int32_t> p2, edk::byref<std::int32_t> p3) {
    std::int32_t v2 = p2.get();
    std::int32_t v3 = p3.get();
    auto r = me->get().GetResultPos(p0, p1, v2, v3);
    p2.set(v2);
    p3.set(v3);
    return r;
}
MV_DUAL_METHOD(5, GetResultPos, w_GetResultPos, "取结果坐标", "GetResultPos", "从找色/多点找色/找形状扩展结果中按索引取出对应坐标。", edk::arg("文本", "字符串内容"), edk::arg("索引", "从 0 开始的索引编号"), edk::arg("横坐标", "输出参数：水平坐标 X"), edk::arg("纵坐标", "输出参数：垂直坐标 Y"))

static std::int32_t w_StrStr(edk::self<MvHandle> me, std::string_view p0, std::string_view p1) {
    return me->get().StrStr(p0, p1);
}
MV_DUAL_METHOD(6, StrStr, w_StrStr, "查找子文本", "StrStr", "判断源字符串中是否包含指定子串（包含返回 1，否则返回 0）。", edk::arg("源文本", "待查找源字符串"), edk::arg("文本", "字符串内容"))

static std::int32_t w_SendCommand(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().SendCommand(p0);
}
MV_DUAL_METHOD(7, SendCommand, w_SendCommand, "发送扩展指令", "SendCommand", "兼容接口：扩展内部指令入口（本版默认安全空操作返回 0）。", edk::arg("命令", "命令行或指令字符串"))

static std::int32_t w_UseDict(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().UseDict(p0);
}
MV_DUAL_METHOD(8, UseDict, w_UseDict, "切换字库", "UseDict", "设置当前生效的点阵字库编号（0~99）。", edk::arg("索引", "从 0 开始的索引编号"))

static std::string w_GetBasePath(edk::self<MvHandle> me) {
    return me->get().GetBasePath();
}
MV_DUAL_METHOD(9, GetBasePath, w_GetBasePath, "取支持库路径", "GetBasePath", "返回当前支持库模块所在的完整目录路径。")

static std::int32_t w_SetDictPwd(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().SetDictPwd(p0);
}
MV_DUAL_METHOD(10, SetDictPwd, w_SetDictPwd, "设置字库密码", "SetDictPwd", "设置读取加密字库文件时使用的解密密码。", edk::arg("密码", "加解密密码字符串"))

static std::string w_OcrInFile(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5, double p6) {
    return me->get().OcrInFile(p0, p1, p2, p3, p4, p5, p6);
}
MV_DUAL_METHOD(11, OcrInFile, w_OcrInFile, "识别图片文字", "OcrInFile", "直接对本地 BMP 图片的指定区域执行点阵 OCR 识别。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("图片列表", "BMP 图片名（多张以 | 分隔）"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"), edk::arg("相似度", "匹配相似度"))

static std::int32_t w_Capture(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4) {
    return me->get().Capture(p0, p1, p2, p3, p4);
}
MV_DUAL_METHOD(12, Capture, w_Capture, "截图保存BMP", "Capture", "截取指定区域并保存为 24 位 BMP 文件。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("文件路径", "本地文件路径"))

static std::int32_t w_KeyPress(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().KeyPress(p0);
}
MV_DUAL_METHOD(13, KeyPress, w_KeyPress, "按键点击", "KeyPress", "按下并弹起指定虚拟键码。", edk::arg("虚拟键码", "Windows 虚拟键码 VK_*"))

static std::int32_t w_KeyDown(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().KeyDown(p0);
}
MV_DUAL_METHOD(14, KeyDown, w_KeyDown, "按键按下", "KeyDown", "按下指定虚拟键码。", edk::arg("虚拟键码", "Windows 虚拟键码 VK_*"))

static std::int32_t w_KeyUp(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().KeyUp(p0);
}
MV_DUAL_METHOD(15, KeyUp, w_KeyUp, "按键弹起", "KeyUp", "弹起指定虚拟键码。", edk::arg("虚拟键码", "Windows 虚拟键码 VK_*"))

static std::int32_t w_LeftClick(edk::self<MvHandle> me) {
    return me->get().LeftClick();
}
MV_DUAL_METHOD(16, LeftClick, w_LeftClick, "鼠标左键单击", "LeftClick", "模拟鼠标左键单击一次。")

static std::int32_t w_RightClick(edk::self<MvHandle> me) {
    return me->get().RightClick();
}
MV_DUAL_METHOD(17, RightClick, w_RightClick, "鼠标右键单击", "RightClick", "模拟鼠标右键单击一次。")

static std::int32_t w_MiddleClick(edk::self<MvHandle> me) {
    return me->get().MiddleClick();
}
MV_DUAL_METHOD(18, MiddleClick, w_MiddleClick, "鼠标中键单击", "MiddleClick", "模拟鼠标中键单击一次。")

static std::int32_t w_LeftDoubleClick(edk::self<MvHandle> me) {
    return me->get().LeftDoubleClick();
}
MV_DUAL_METHOD(19, LeftDoubleClick, w_LeftDoubleClick, "鼠标左键双击", "LeftDoubleClick", "模拟鼠标左键双击。")

static std::int32_t w_LeftDown(edk::self<MvHandle> me) {
    return me->get().LeftDown();
}
MV_DUAL_METHOD(20, LeftDown, w_LeftDown, "鼠标左键按下", "LeftDown", "按下鼠标左键。")

static std::int32_t w_LeftUp(edk::self<MvHandle> me) {
    return me->get().LeftUp();
}
MV_DUAL_METHOD(21, LeftUp, w_LeftUp, "鼠标左键弹起", "LeftUp", "弹起鼠标左键。")

static std::int32_t w_RightDown(edk::self<MvHandle> me) {
    return me->get().RightDown();
}
MV_DUAL_METHOD(22, RightDown, w_RightDown, "鼠标右键按下", "RightDown", "按下鼠标右键。")

static std::int32_t w_RightUp(edk::self<MvHandle> me) {
    return me->get().RightUp();
}
MV_DUAL_METHOD(23, RightUp, w_RightUp, "鼠标右键弹起", "RightUp", "弹起鼠标右键。")

static std::int32_t w_MoveTo(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1) {
    return me->get().MoveTo(p0, p1);
}
MV_DUAL_METHOD(24, MoveTo, w_MoveTo, "鼠标移动", "MoveTo", "移动鼠标到指定坐标（支持拟真曲线轨迹与后台消息模式）。", edk::arg("横坐标", "水平坐标 X"), edk::arg("纵坐标", "垂直坐标 Y"))

static std::int32_t w_MoveR(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1) {
    return me->get().MoveR(p0, p1);
}
MV_DUAL_METHOD(25, MoveR, w_MoveR, "鼠标相对移动", "MoveR", "相对于当前位置偏移移动鼠标。", edk::arg("水平偏移", "相对水平偏移量"), edk::arg("垂直偏移", "相对垂直偏移量"))

static std::string w_GetColor(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1) {
    return me->get().GetColor(p0, p1);
}
MV_DUAL_METHOD(26, GetColor, w_GetColor, "取像素颜色", "GetColor", "获取指定坐标像素的 6 位小写 RGB 十六进制颜色值。", edk::arg("横坐标", "水平坐标 X"), edk::arg("纵坐标", "垂直坐标 Y"))

static std::string w_GetColorBGR(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1) {
    return me->get().GetColorBGR(p0, p1);
}
MV_DUAL_METHOD(27, GetColorBGR, w_GetColorBGR, "取像素颜色BGR", "GetColorBGR", "获取指定坐标像素的 6 位小写 BGR 十六进制颜色值。", edk::arg("横坐标", "水平坐标 X"), edk::arg("纵坐标", "垂直坐标 Y"))

static std::string w_RGB2BGR(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().RGB2BGR(p0);
}
MV_DUAL_METHOD(28, RGB2BGR, w_RGB2BGR, "RGB转BGR", "RGB2BGR", "将 6 位 RGB 十六进制颜色字符串转换为 BGR 格式。", edk::arg("RGB颜色", "6 位十六进制 RGB 颜色"))

static std::string w_BGR2RGB(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().BGR2RGB(p0);
}
MV_DUAL_METHOD(29, BGR2RGB, w_BGR2RGB, "BGR转RGB", "BGR2RGB", "将 6 位 BGR 十六进制颜色字符串转换为 RGB 格式。", edk::arg("BGR颜色", "6 位十六进制 BGR 颜色"))

static std::int32_t w_UnBindWindow(edk::self<MvHandle> me) {
    return me->get().UnBindWindow();
}
MV_DUAL_METHOD(30, UnBindWindow, w_UnBindWindow, "解绑窗口", "UnBindWindow", "解除当前窗口绑定并恢复前台屏幕与输入模式。")

static std::int32_t w_CmpColor(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::string_view p2, double p3) {
    return me->get().CmpColor(p0, p1, p2, p3);
}
MV_DUAL_METHOD(31, CmpColor, w_CmpColor, "比较像素颜色", "CmpColor", "比较指定坐标颜色是否与目标颜色匹配（匹配返回 0，不匹配返回 1）。", edk::arg("横坐标", "水平坐标 X"), edk::arg("纵坐标", "垂直坐标 Y"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"), edk::arg("相似度", "匹配相似度"))

static std::int32_t w_ClientToScreen(edk::self<MvHandle> me, std::int32_t p0, edk::byref<std::int32_t> p1, edk::byref<std::int32_t> p2) {
    std::int32_t v1 = p1.get();
    std::int32_t v2 = p2.get();
    auto r = me->get().ClientToScreen(p0, v1, v2);
    p1.set(v1);
    p2.set(v2);
    return r;
}
MV_DUAL_METHOD(32, ClientToScreen, w_ClientToScreen, "客户区转屏幕坐标", "ClientToScreen", "将指定窗口客户区坐标转换为屏幕绝对坐标。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("横坐标", "输出参数：水平坐标 X"), edk::arg("纵坐标", "输出参数：垂直坐标 Y"))

static std::int32_t w_ScreenToClient(edk::self<MvHandle> me, std::int32_t p0, edk::byref<std::int32_t> p1, edk::byref<std::int32_t> p2) {
    std::int32_t v1 = p1.get();
    std::int32_t v2 = p2.get();
    auto r = me->get().ScreenToClient(p0, v1, v2);
    p1.set(v1);
    p2.set(v2);
    return r;
}
MV_DUAL_METHOD(33, ScreenToClient, w_ScreenToClient, "屏幕转客户区坐标", "ScreenToClient", "将屏幕绝对坐标转换为指定窗口客户区坐标。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("横坐标", "输出参数：水平坐标 X"), edk::arg("纵坐标", "输出参数：垂直坐标 Y"))

static std::int32_t w_ShowScrMsg(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5) {
    return me->get().ShowScrMsg(p0, p1, p2, p3, p4, p5);
}
MV_DUAL_METHOD(34, ShowScrMsg, w_ShowScrMsg, "屏幕绘制文字", "ShowScrMsg", "在屏幕指定矩形区域直接绘制提示文本。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("提示文本", "绘制显示的文本"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"))

static std::int32_t w_SetMinRowGap(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().SetMinRowGap(p0);
}
MV_DUAL_METHOD(35, SetMinRowGap, w_SetMinRowGap, "设置最小行间距", "SetMinRowGap", "设置点阵 OCR 识别时的最小行间距像素。", edk::arg("行间距", "最小行间距像素"))

static std::int32_t w_SetMinColGap(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().SetMinColGap(p0);
}
MV_DUAL_METHOD(36, SetMinColGap, w_SetMinColGap, "设置最小列间距", "SetMinColGap", "设置点阵 OCR 识别时的最小列间距像素。", edk::arg("列间距", "最小列间距像素"))

static std::int32_t w_FindColor(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, double p5, std::int32_t p6, edk::byref<std::int32_t> p7, edk::byref<std::int32_t> p8) {
    std::int32_t v7 = p7.get();
    std::int32_t v8 = p8.get();
    auto r = me->get().FindColor(p0, p1, p2, p3, p4, p5, p6, v7, v8);
    p7.set(v7);
    p8.set(v8);
    return r;
}
MV_DUAL_METHOD(37, FindColor, w_FindColor, "区域找色", "FindColor", "在指定区域按指定扫描方向查找颜色，返回是否找到及坐标（SSE2 加速）。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"), edk::arg("相似度", "匹配相似度"), edk::arg("查找方向", "扫描方向编号"), edk::arg("横坐标", "输出参数：水平坐标 X"), edk::arg("纵坐标", "输出参数：垂直坐标 Y"))

static std::string w_FindColorEx(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, double p5, std::int32_t p6) {
    return me->get().FindColorEx(p0, p1, p2, p3, p4, p5, p6);
}
MV_DUAL_METHOD(38, FindColorEx, w_FindColorEx, "区域找色全部", "FindColorEx", "查找区域内全部匹配颜色的像素坐标，返回 x列表|y列表。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"), edk::arg("相似度", "匹配相似度"), edk::arg("查找方向", "扫描方向编号"))

static std::int32_t w_SetWordLineHeight(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().SetWordLineHeight(p0);
}
MV_DUAL_METHOD(39, SetWordLineHeight, w_SetWordLineHeight, "设置词组行高", "SetWordLineHeight", "设置词组聚合时的行高阈值。", edk::arg("行高", "行高阈值像素"))

static std::int32_t w_SetWordGap(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().SetWordGap(p0);
}
MV_DUAL_METHOD(40, SetWordGap, w_SetWordGap, "设置词组字距", "SetWordGap", "设置词组聚合时的最大字间距阈值。", edk::arg("字间距", "最大字间距像素"))

static std::int32_t w_SetRowGapNoDict(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().SetRowGapNoDict(p0);
}
MV_DUAL_METHOD(41, SetRowGapNoDict, w_SetRowGapNoDict, "设置无字库行距", "SetRowGapNoDict", "设置无字库识词时的最小行间距阈值。", edk::arg("行间距", "最小行间距像素"))

static std::int32_t w_SetColGapNoDict(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().SetColGapNoDict(p0);
}
MV_DUAL_METHOD(42, SetColGapNoDict, w_SetColGapNoDict, "设置无字库列距", "SetColGapNoDict", "设置无字库识词时的最小列间距阈值。", edk::arg("列间距", "最小列间距像素"))

static std::int32_t w_SetWordLineHeightNoDict(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().SetWordLineHeightNoDict(p0);
}
MV_DUAL_METHOD(43, SetWordLineHeightNoDict, w_SetWordLineHeightNoDict, "设置无字库行高", "SetWordLineHeightNoDict", "设置无字库识词时的词组行高阈值。", edk::arg("行高", "行高阈值像素"))

static std::int32_t w_SetWordGapNoDict(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().SetWordGapNoDict(p0);
}
MV_DUAL_METHOD(44, SetWordGapNoDict, w_SetWordGapNoDict, "设置无字库字距", "SetWordGapNoDict", "设置无字库识词时的词组字间距阈值。", edk::arg("字间距", "最大字间距像素"))

static std::int32_t w_GetWordResultCount(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().GetWordResultCount(p0);
}
MV_DUAL_METHOD(45, GetWordResultCount, w_GetWordResultCount, "取词组数量", "GetWordResultCount", "统计词组识别结果中的词组总数。", edk::arg("文本", "字符串内容"))

static std::int32_t w_GetWordResultPos(edk::self<MvHandle> me, std::string_view p0, std::int32_t p1, edk::byref<std::int32_t> p2, edk::byref<std::int32_t> p3) {
    std::int32_t v2 = p2.get();
    std::int32_t v3 = p3.get();
    auto r = me->get().GetWordResultPos(p0, p1, v2, v3);
    p2.set(v2);
    p3.set(v3);
    return r;
}
MV_DUAL_METHOD(46, GetWordResultPos, w_GetWordResultPos, "取词组坐标", "GetWordResultPos", "按索引提取词组识别结果中对应词组的坐标。", edk::arg("文本", "字符串内容"), edk::arg("索引", "从 0 开始的索引编号"), edk::arg("横坐标", "输出参数：水平坐标 X"), edk::arg("纵坐标", "输出参数：垂直坐标 Y"))

static std::string w_GetWordResultStr(edk::self<MvHandle> me, std::string_view p0, std::int32_t p1) {
    return me->get().GetWordResultStr(p0, p1);
}
MV_DUAL_METHOD(47, GetWordResultStr, w_GetWordResultStr, "取词组文本", "GetWordResultStr", "按索引提取词组识别结果中对应词组的文本内容。", edk::arg("文本", "字符串内容"), edk::arg("索引", "从 0 开始的索引编号"))

static std::string w_GetWords(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, double p5) {
    return me->get().GetWords(p0, p1, p2, p3, p4, p5);
}
MV_DUAL_METHOD(48, GetWords, w_GetWords, "识别词组", "GetWords", "使用字库识别区域文本并按行高与字距聚合为词组列表。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"), edk::arg("相似度", "匹配相似度"))

static std::string w_GetWordsNoDict(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4) {
    return me->get().GetWordsNoDict(p0, p1, p2, p3, p4);
}
MV_DUAL_METHOD(49, GetWordsNoDict, w_GetWordsNoDict, "无字库识别词组区域", "GetWordsNoDict", "不依赖字库，按前景连通域分割区域中的文字块并返回坐标列表。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"))

static std::int32_t w_SetShowErrorMsg(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().SetShowErrorMsg(p0);
}
MV_DUAL_METHOD(50, SetShowErrorMsg, w_SetShowErrorMsg, "设置错误弹窗", "SetShowErrorMsg", "控制内部出错时是否弹出提示框（0 关闭，1 开启）。", edk::arg("显示开关", "0 关闭，1 开启"))

static std::int32_t w_GetClientSize(edk::self<MvHandle> me, std::int32_t p0, edk::byref<std::int32_t> p1, edk::byref<std::int32_t> p2) {
    std::int32_t v1 = p1.get();
    std::int32_t v2 = p2.get();
    auto r = me->get().GetClientSize(p0, v1, v2);
    p1.set(v1);
    p2.set(v2);
    return r;
}
MV_DUAL_METHOD(51, GetClientSize, w_GetClientSize, "取窗口客户区尺寸", "GetClientSize", "获取指定窗口客户区的宽度和高度。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("宽度", "输出参数：宽度（像素）"), edk::arg("高度", "输出参数：高度（像素）"))

static std::int32_t w_MoveWindow(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2) {
    return me->get().MoveWindow(p0, p1, p2);
}
MV_DUAL_METHOD(52, MoveWindow, w_MoveWindow, "移动窗口", "MoveWindow", "将指定窗口移动到目标屏幕坐标。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("横坐标", "水平坐标 X"), edk::arg("纵坐标", "垂直坐标 Y"))

static std::string w_GetColorHSV(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1) {
    return me->get().GetColorHSV(p0, p1);
}
MV_DUAL_METHOD(53, GetColorHSV, w_GetColorHSV, "取像素颜色HSV", "GetColorHSV", "获取指定坐标像素的 HSV 颜色值（格式 H.S.V，越界返回 0.0.0）。", edk::arg("横坐标", "水平坐标 X"), edk::arg("纵坐标", "垂直坐标 Y"))

static std::string w_GetAveRGB(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3) {
    return me->get().GetAveRGB(p0, p1, p2, p3);
}
MV_DUAL_METHOD(54, GetAveRGB, w_GetAveRGB, "取区域平均RGB", "GetAveRGB", "计算指定矩形区域内全部像素的平均 RGB 颜色。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"))

static std::string w_GetAveHSV(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3) {
    return me->get().GetAveHSV(p0, p1, p2, p3);
}
MV_DUAL_METHOD(55, GetAveHSV, w_GetAveHSV, "取区域平均HSV", "GetAveHSV", "计算指定矩形区域内逐像素 HSV 的平均值。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"))

static std::int32_t w_GetForegroundWindow(edk::self<MvHandle> me) {
    return me->get().GetForegroundWindow();
}
MV_DUAL_METHOD(56, GetForegroundWindow, w_GetForegroundWindow, "取前台窗口", "GetForegroundWindow", "返回当前处于前台激活状态的窗口句柄。")

static std::int32_t w_GetForegroundFocus(edk::self<MvHandle> me) {
    return me->get().GetForegroundFocus();
}
MV_DUAL_METHOD(57, GetForegroundFocus, w_GetForegroundFocus, "取前台焦点窗口", "GetForegroundFocus", "返回当前前台线程拥有输入焦点的控件窗口句柄。")

static std::int32_t w_GetMousePointWindow(edk::self<MvHandle> me) {
    return me->get().GetMousePointWindow();
}
MV_DUAL_METHOD(58, GetMousePointWindow, w_GetMousePointWindow, "取鼠标指向窗口", "GetMousePointWindow", "返回当前鼠标指针正下方的窗口句柄。")

static std::int32_t w_GetPointWindow(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1) {
    return me->get().GetPointWindow(p0, p1);
}
MV_DUAL_METHOD(59, GetPointWindow, w_GetPointWindow, "取坐标处窗口", "GetPointWindow", "返回指定屏幕坐标正下方的窗口句柄。", edk::arg("横坐标", "水平坐标 X"), edk::arg("纵坐标", "垂直坐标 Y"))

static std::string w_EnumWindow(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, std::string_view p2, std::int32_t p3) {
    return me->get().EnumWindow(p0, p1, p2, p3);
}
MV_DUAL_METHOD(60, EnumWindow, w_EnumWindow, "枚举窗口", "EnumWindow", "按父窗口、标题、类名与过滤条件枚举匹配窗口句柄列表。", edk::arg("父窗口句柄", "父窗口句柄（0 表示桌面顶层）"), edk::arg("窗口标题", "窗口标题（支持模糊匹配，空为不限）"), edk::arg("窗口类名", "窗口类名（支持模糊匹配，空为不限）"), edk::arg("过滤标志", "窗口过滤位掩码（1标题 2类名 4顶层 8无主 16可见）"))

static std::int32_t w_GetWindowState(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1) {
    return me->get().GetWindowState(p0, p1);
}
MV_DUAL_METHOD(61, GetWindowState, w_GetWindowState, "取窗口状态", "GetWindowState", "查询窗口存在性、激活、可见、最小化、最大化、置顶、无响应等状态。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("标志", "操作或状态标志编号"))

static std::int32_t w_GetWindow(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1) {
    return me->get().GetWindow(p0, p1);
}
MV_DUAL_METHOD(62, GetWindow, w_GetWindow, "取关联窗口", "GetWindow", "按关系标志获取父窗口、子窗口、兄弟窗口、所有者或顶层窗口。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("标志", "操作或状态标志编号"))

static std::int32_t w_GetSpecialWindow(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().GetSpecialWindow(p0);
}
MV_DUAL_METHOD(63, GetSpecialWindow, w_GetSpecialWindow, "取系统特殊窗口", "GetSpecialWindow", "获取桌面窗口(0)或系统任务栏窗口(1)的句柄。", edk::arg("标志", "操作或状态标志编号"))

static std::int32_t w_SetWindowText(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1) {
    return me->get().SetWindowText(p0, p1);
}
MV_DUAL_METHOD(64, SetWindowText, w_SetWindowText, "设置窗口标题", "SetWindowText", "修改指定窗口的标题文本。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("文本", "文本内容"))

static std::int32_t w_SetWindowSize(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2) {
    return me->get().SetWindowSize(p0, p1, p2);
}
MV_DUAL_METHOD(65, SetWindowSize, w_SetWindowSize, "设置窗口尺寸", "SetWindowSize", "修改指定窗口的外框宽度和高度。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("宽度", "宽度（像素）"), edk::arg("高度", "高度（像素）"))

static std::int32_t w_GetWindowRect(edk::self<MvHandle> me, std::int32_t p0, edk::byref<std::int32_t> p1, edk::byref<std::int32_t> p2, edk::byref<std::int32_t> p3, edk::byref<std::int32_t> p4) {
    std::int32_t v1 = p1.get();
    std::int32_t v2 = p2.get();
    std::int32_t v3 = p3.get();
    std::int32_t v4 = p4.get();
    auto r = me->get().GetWindowRect(p0, v1, v2, v3, v4);
    p1.set(v1);
    p2.set(v2);
    p3.set(v3);
    p4.set(v4);
    return r;
}
MV_DUAL_METHOD(66, GetWindowRect, w_GetWindowRect, "取窗口矩形", "GetWindowRect", "获取指定窗口在屏幕坐标系下的外框矩形区域。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("左上X", "输出参数：区域左上角横坐标"), edk::arg("左上Y", "输出参数：区域左上角纵坐标"), edk::arg("右下X", "输出参数：区域右下角横坐标（不含）"), edk::arg("右下Y", "输出参数：区域右下角纵坐标（不含）"))

static std::string w_GetWindowTitle(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().GetWindowTitle(p0);
}
MV_DUAL_METHOD(67, GetWindowTitle, w_GetWindowTitle, "取窗口标题", "GetWindowTitle", "获取指定窗口的标题文本。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"))

static std::string w_GetWindowClass(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().GetWindowClass(p0);
}
MV_DUAL_METHOD(68, GetWindowClass, w_GetWindowClass, "取窗口类名", "GetWindowClass", "获取指定窗口的 Win32 窗口类名。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"))

static std::int32_t w_SetWindowState(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1) {
    return me->get().SetWindowState(p0, p1);
}
MV_DUAL_METHOD(69, SetWindowState, w_SetWindowState, "设置窗口状态", "SetWindowState", "控制窗口关闭、激活、最小化、最大化、隐藏、显示、置顶或禁用。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("标志", "操作或状态标志编号"))

static std::int32_t w_CreateFoobarRect(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::int32_t p4) {
    return me->get().CreateFoobarRect(p0, p1, p2, p3, p4);
}
MV_DUAL_METHOD(70, CreateFoobarRect, w_CreateFoobarRect, "创建矩形叠加层", "CreateFoobarRect", "创建矩形无边框置顶透明绘制叠加窗口，返回窗口句柄。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("横坐标", "水平坐标 X"), edk::arg("纵坐标", "垂直坐标 Y"), edk::arg("宽度", "宽度（像素）"), edk::arg("高度", "高度（像素）"))

static std::int32_t w_CreateFoobarRoundRect(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::int32_t p4, std::int32_t p5, std::int32_t p6) {
    return me->get().CreateFoobarRoundRect(p0, p1, p2, p3, p4, p5, p6);
}
MV_DUAL_METHOD(71, CreateFoobarRoundRect, w_CreateFoobarRoundRect, "创建圆角叠加层", "CreateFoobarRoundRect", "创建圆角矩形绘制叠加窗口，返回窗口句柄。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("横坐标", "水平坐标 X"), edk::arg("纵坐标", "垂直坐标 Y"), edk::arg("宽度", "宽度（像素）"), edk::arg("高度", "高度（像素）"), edk::arg("圆角宽", "圆角椭圆宽度"), edk::arg("圆角高", "圆角椭圆高度"))

static std::int32_t w_CreateFoobarEllipse(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::int32_t p4) {
    return me->get().CreateFoobarEllipse(p0, p1, p2, p3, p4);
}
MV_DUAL_METHOD(72, CreateFoobarEllipse, w_CreateFoobarEllipse, "创建椭圆叠加层", "CreateFoobarEllipse", "创建椭圆形绘制叠加窗口，返回窗口句柄。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("横坐标", "水平坐标 X"), edk::arg("纵坐标", "垂直坐标 Y"), edk::arg("宽度", "宽度（像素）"), edk::arg("高度", "高度（像素）"))

static std::int32_t w_CreateFoobarCustom(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::string_view p3, std::string_view p4, double p5) {
    return me->get().CreateFoobarCustom(p0, p1, p2, p3, p4, p5);
}
MV_DUAL_METHOD(73, CreateFoobarCustom, w_CreateFoobarCustom, "创建异形图片叠加层", "CreateFoobarCustom", "依据图片和透明色创建自定义外形绘制叠加窗口。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("横坐标", "水平坐标 X"), edk::arg("纵坐标", "垂直坐标 Y"), edk::arg("图片文件", "BMP 图片路径"), edk::arg("透明色", "透明键颜色（6 位十六进制 RGB）"), edk::arg("相似度", "匹配相似度"))

static std::int32_t w_FoobarFillRect(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::int32_t p4, std::string_view p5) {
    return me->get().FoobarFillRect(p0, p1, p2, p3, p4, p5);
}
MV_DUAL_METHOD(74, FoobarFillRect, w_FoobarFillRect, "叠加层填充矩形", "FoobarFillRect", "在叠加层画布上用指定颜色填充矩形。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"))

static std::int32_t w_FoobarDrawText(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::int32_t p4, std::string_view p5, std::string_view p6, std::int32_t p7) {
    return me->get().FoobarDrawText(p0, p1, p2, p3, p4, p5, p6, p7);
}
MV_DUAL_METHOD(75, FoobarDrawText, w_FoobarDrawText, "叠加层绘制文字", "FoobarDrawText", "在叠加层指定矩形区域内按对齐方式绘制文本。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("横坐标", "水平坐标 X"), edk::arg("纵坐标", "垂直坐标 Y"), edk::arg("宽度", "宽度（像素）"), edk::arg("高度", "高度（像素）"), edk::arg("文本", "文本内容"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"), edk::arg("对齐方式", "0 左对齐，1 居中，2 右对齐"))

static std::int32_t w_FoobarDrawPic(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::string_view p3, std::string_view p4) {
    return me->get().FoobarDrawPic(p0, p1, p2, p3, p4);
}
MV_DUAL_METHOD(76, FoobarDrawPic, w_FoobarDrawPic, "叠加层绘制图片", "FoobarDrawPic", "在叠加层指定坐标位置绘制 BMP 图片。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("横坐标", "水平坐标 X"), edk::arg("纵坐标", "垂直坐标 Y"), edk::arg("图片文件", "BMP 图片路径"), edk::arg("透明色", "透明键颜色（6 位十六进制 RGB）"))

static std::int32_t w_FoobarUpdate(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().FoobarUpdate(p0);
}
MV_DUAL_METHOD(77, FoobarUpdate, w_FoobarUpdate, "刷新叠加层", "FoobarUpdate", "将叠加层后台画布内容刷新显示到屏幕上。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"))

static std::int32_t w_FoobarLock(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().FoobarLock(p0);
}
MV_DUAL_METHOD(78, FoobarLock, w_FoobarLock, "锁定叠加层鼠标穿透", "FoobarLock", "锁定叠加层窗口使其穿透鼠标点击且不可拖动。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"))

static std::int32_t w_FoobarUnlock(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().FoobarUnlock(p0);
}
MV_DUAL_METHOD(79, FoobarUnlock, w_FoobarUnlock, "解锁叠加层拖动", "FoobarUnlock", "解锁叠加层窗口允许鼠标拖动移动。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"))

static std::int32_t w_FoobarSetFont(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, std::int32_t p2, std::int32_t p3) {
    return me->get().FoobarSetFont(p0, p1, p2, p3);
}
MV_DUAL_METHOD(80, FoobarSetFont, w_FoobarSetFont, "叠加层设置字体", "FoobarSetFont", "设置叠加层后续绘制文本使用的字体名称、字号与样式。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("字体名称", "系统字体名称（如 宋体）"), edk::arg("大小", "数据字节长度"), edk::arg("标志", "操作或状态标志编号"))

static std::int32_t w_FoobarTextRect(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::int32_t p4) {
    return me->get().FoobarTextRect(p0, p1, p2, p3, p4);
}
MV_DUAL_METHOD(81, FoobarTextRect, w_FoobarTextRect, "叠加层设置输出区域", "FoobarTextRect", "设置叠加层滚动打印文本的矩形边界。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("横坐标", "水平坐标 X"), edk::arg("纵坐标", "垂直坐标 Y"), edk::arg("宽度", "宽度（像素）"), edk::arg("高度", "高度（像素）"))

static std::int32_t w_FoobarPrintText(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, std::string_view p2) {
    return me->get().FoobarPrintText(p0, p1, p2);
}
MV_DUAL_METHOD(82, FoobarPrintText, w_FoobarPrintText, "叠加层打印日志行", "FoobarPrintText", "向叠加层输出区追加一行带颜色的文本并刷新显示。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("文本", "文本内容"), edk::arg("颜色描述", "颜色字符串（支持 RRGGBB-DRDGDB、多色 | 分隔、@ 反色等）"))

static std::int32_t w_FoobarClearText(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().FoobarClearText(p0);
}
MV_DUAL_METHOD(83, FoobarClearText, w_FoobarClearText, "清空叠加层内容", "FoobarClearText", "清空叠加层画布与已打印文本记录。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"))

static std::int32_t w_FoobarTextLineGap(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1) {
    return me->get().FoobarTextLineGap(p0, p1);
}
MV_DUAL_METHOD(84, FoobarTextLineGap, w_FoobarTextLineGap, "叠加层设置行间距", "FoobarTextLineGap", "设置叠加层滚动打印文本时的行间距像素。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("间距", "行间距像素"))

static std::int32_t w_Play(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().Play(p0);
}
MV_DUAL_METHOD(85, Play, w_Play, "播放音频", "Play", "异步播放指定音频文件（WAV/MP3），返回播放句柄。", edk::arg("文件路径", "本地文件路径"))

static std::int32_t w_FaqCapture(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::int32_t p4, std::int32_t p5, std::int32_t p6) {
    return me->get().FaqCapture(p0, p1, p2, p3, p4, p5, p6);
}
MV_DUAL_METHOD(86, FaqCapture, w_FaqCapture, "兼容采集动态截图", "FaqCapture", "兼容接口：旧版答题截图采集（本版安全空操作返回 0）。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("质量", "图片压缩质量（1~100）"), edk::arg("延时毫秒", "延迟或间隔毫秒数"), edk::arg("持续时间", "总时长（毫秒）"))

static std::int32_t w_FaqRelease(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().FaqRelease(p0);
}
MV_DUAL_METHOD(87, FaqRelease, w_FaqRelease, "兼容释放采集句柄", "FaqRelease", "兼容接口：释放旧版答题采集句柄（本版安全空操作返回 0）。", edk::arg("句柄", "资源或缓冲句柄"))

static std::string w_FaqSend(edk::self<MvHandle> me, std::string_view p0, std::int32_t p1, std::int32_t p2, std::int32_t p3) {
    return me->get().FaqSend(p0, p1, p2, p3);
}
MV_DUAL_METHOD(88, FaqSend, w_FaqSend, "兼容发送采集数据", "FaqSend", "兼容接口：发送旧版答题采集包（本版安全空操作返回空文本）。", edk::arg("服务地址", "兼容占位参数"), edk::arg("句柄", "资源或缓冲句柄"), edk::arg("请求类型", "兼容占位参数"), edk::arg("超时毫秒", "超时时间（毫秒，0 为无限）"))

static std::int32_t w_Beep(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1) {
    return me->get().Beep(p0, p1);
}
MV_DUAL_METHOD(89, Beep, w_Beep, "蜂鸣提示音", "Beep", "通过系统扬声器发出指定频率和时长的提示音。", edk::arg("频率", "蜂鸣频率（Hz，37~32767）"), edk::arg("延时毫秒", "延迟或间隔毫秒数"))

static std::int32_t w_FoobarClose(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().FoobarClose(p0);
}
MV_DUAL_METHOD(90, FoobarClose, w_FoobarClose, "关闭叠加层", "FoobarClose", "销毁指定的叠加层窗口并释放其绘图资源。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"))

static std::int32_t w_MoveDD(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1) {
    return me->get().MoveDD(p0, p1);
}
MV_DUAL_METHOD(91, MoveDD, w_MoveDD, "驱动相对移动兼容", "MoveDD", "相对移动鼠标光标指定偏移量。", edk::arg("水平偏移", "水平位移量"), edk::arg("垂直偏移", "垂直位移量"))

static std::int32_t w_FaqGetSize(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().FaqGetSize(p0);
}
MV_DUAL_METHOD(92, FaqGetSize, w_FaqGetSize, "兼容取采集大小", "FaqGetSize", "兼容接口：查询旧版答题采集缓冲区大小（本版返回 0）。", edk::arg("句柄", "资源或缓冲句柄"))

static std::int32_t w_LoadPic(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().LoadPic(p0);
}
MV_DUAL_METHOD(93, LoadPic, w_LoadPic, "预加载图片缓存", "LoadPic", "将指定 BMP 图片（支持 | 分隔多图）预加载至内存缓存。", edk::arg("图片列表", "BMP 图片名（多张以 | 分隔）"))

static std::int32_t w_FreePic(edk::self<MvHandle> me, std::string_view p0) {
    return me->get().FreePic(p0);
}
MV_DUAL_METHOD(94, FreePic, w_FreePic, "释放图片缓存", "FreePic", "从内存缓存中释放指定图片或全部缓存图片。", edk::arg("图片列表", "BMP 图片名（多张以 | 分隔）"))

static std::int32_t w_GetScreenData(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3) {
    return me->get().GetScreenData(p0, p1, p2, p3);
}
MV_DUAL_METHOD(95, GetScreenData, w_GetScreenData, "获取区域像素数据", "GetScreenData", "截取区域 32 位 BGRA 像素缓冲并返回缓冲句柄/地址。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"))

static std::int32_t w_FreeScreenData(edk::self<MvHandle> me, std::int32_t p0) {
    return me->get().FreeScreenData(p0);
}
MV_DUAL_METHOD(96, FreeScreenData, w_FreeScreenData, "释放像素数据缓冲", "FreeScreenData", "释放由获取区域像素数据或 BMP 数据分配的内存缓冲。", edk::arg("句柄", "资源或缓冲句柄"))

static std::int32_t w_WheelUp(edk::self<MvHandle> me) {
    return me->get().WheelUp();
}
MV_DUAL_METHOD(97, WheelUp, w_WheelUp, "鼠标滚轮上滚", "WheelUp", "模拟鼠标滚轮向上滚动一格。")

static std::int32_t w_WheelDown(edk::self<MvHandle> me) {
    return me->get().WheelDown();
}
MV_DUAL_METHOD(98, WheelDown, w_WheelDown, "鼠标滚轮下滚", "WheelDown", "模拟鼠标滚轮向下滚动一格。")

static std::int32_t w_SetMouseDelay(edk::self<MvHandle> me, std::string_view p0, std::int32_t p1) {
    return me->get().SetMouseDelay(p0, p1);
}
MV_DUAL_METHOD(99, SetMouseDelay, w_SetMouseDelay, "设置鼠标延时", "SetMouseDelay", "设置鼠标按下到弹起之间的默认间隔毫秒数。", edk::arg("类型", "模式或数据类型编号"), edk::arg("延时毫秒", "延迟或间隔毫秒数"))

static std::int32_t w_SetKeypadDelay(edk::self<MvHandle> me, std::string_view p0, std::int32_t p1) {
    return me->get().SetKeypadDelay(p0, p1);
}
MV_DUAL_METHOD(100, SetKeypadDelay, w_SetKeypadDelay, "设置键盘延时", "SetKeypadDelay", "设置键盘按下到弹起之间的默认间隔毫秒数。", edk::arg("类型", "模式或数据类型编号"), edk::arg("延时毫秒", "延迟或间隔毫秒数"))

static std::string w_GetEnv(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1) {
    return me->get().GetEnv(p0, p1);
}
MV_DUAL_METHOD(101, GetEnv, w_GetEnv, "读环境变量槽", "GetEnv", "按编号与键名读取当前对象内保存的键值数据。", edk::arg("索引", "从 0 开始的索引编号"), edk::arg("名称", "名称标识"))

static std::int32_t w_SetEnv(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1, std::string_view p2) {
    return me->get().SetEnv(p0, p1, p2);
}
MV_DUAL_METHOD(102, SetEnv, w_SetEnv, "写环境变量槽", "SetEnv", "按编号与键名写入当前对象内的键值数据。", edk::arg("索引", "从 0 开始的索引编号"), edk::arg("名称", "名称标识"), edk::arg("值", "待写入的配置值"))

static std::int32_t w_SendString(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1) {
    return me->get().SendString(p0, p1);
}
MV_DUAL_METHOD(103, SendString, w_SendString, "同步发送文本", "SendString", "使用 SendMessage WM_CHAR 向目标窗口同步发送字符串。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("文本", "字符串内容"))

static std::int32_t w_DelEnv(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1) {
    return me->get().DelEnv(p0, p1);
}
MV_DUAL_METHOD(104, DelEnv, w_DelEnv, "删环境变量槽", "DelEnv", "按编号与键名删除当前对象内保存的键值项。", edk::arg("索引", "从 0 开始的索引编号"), edk::arg("名称", "名称标识"))

static std::string w_GetPath(edk::self<MvHandle> me) {
    return me->get().GetPath();
}
MV_DUAL_METHOD(105, GetPath, w_GetPath, "取全局路径", "GetPath", "返回当前设置的全局工作目录路径。")

static std::int32_t w_SetDict(edk::self<MvHandle> me, std::int32_t p0, std::string_view p1) {
    return me->get().SetDict(p0, p1);
}
MV_DUAL_METHOD(106, SetDict, w_SetDict, "加载字库文件", "SetDict", "从磁盘加载点阵字库文件到指定编号槽位（支持明文 UTF-8/GBK 及加密字库）。", edk::arg("索引", "从 0 开始的索引编号"), edk::arg("字库文件", "点阵字库文件路径"))

static std::int32_t w_FindPic(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5, double p6, std::int32_t p7, edk::byref<std::int32_t> p8, edk::byref<std::int32_t> p9) {
    std::int32_t v8 = p8.get();
    std::int32_t v9 = p9.get();
    auto r = me->get().FindPic(p0, p1, p2, p3, p4, p5, p6, p7, v8, v9);
    p8.set(v8);
    p9.set(v9);
    return r;
}
MV_DUAL_METHOD(107, FindPic, w_FindPic, "区域找图", "FindPic", "在指定区域内查找一张或多张 BMP 图片（支持 4 角透明、2 位灰度与 SSE2 加速）。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("图片列表", "BMP 图片名（多张以 | 分隔）"), edk::arg("偏色容差", "6 位偏色值或 2 位灰度偏色值"), edk::arg("相似度", "匹配相似度"), edk::arg("查找方向", "扫描方向编号"), edk::arg("横坐标", "输出参数：水平坐标 X"), edk::arg("纵坐标", "输出参数：垂直坐标 Y"))

static std::string w_FindPicEx(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2, std::int32_t p3, std::string_view p4, std::string_view p5, double p6, std::int32_t p7) {
    return me->get().FindPicEx(p0, p1, p2, p3, p4, p5, p6, p7);
}
MV_DUAL_METHOD(108, FindPicEx, w_FindPicEx, "区域找图全部", "FindPicEx", "查找区域内全部匹配图片的位置，返回 序号,x,y|...。", edk::arg("左上X", "区域左上角横坐标"), edk::arg("左上Y", "区域左上角纵坐标"), edk::arg("右下X", "区域右下角横坐标（不含）"), edk::arg("右下Y", "区域右下角纵坐标（不含）"), edk::arg("图片列表", "BMP 图片名（多张以 | 分隔）"), edk::arg("偏色容差", "6 位偏色值或 2 位灰度偏色值"), edk::arg("相似度", "匹配相似度"), edk::arg("查找方向", "扫描方向编号"))

static std::int32_t w_SetClientSize(edk::self<MvHandle> me, std::int32_t p0, std::int32_t p1, std::int32_t p2) {
    return me->get().SetClientSize(p0, p1, p2);
}
MV_DUAL_METHOD(109, SetClientSize, w_SetClientSize, "设置窗口客户区尺寸", "SetClientSize", "调整窗口外框使客户区精确达到指定宽高。", edk::arg("窗口句柄", "目标窗口句柄（整数型）"), edk::arg("宽度", "宽度（像素）"), edk::arg("高度", "高度（像素）"))

